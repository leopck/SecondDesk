#include "mic_bridge.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#endif

namespace {
#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "CHECK failed at line " << __LINE__ << ": " #condition "\n"; \
        std::exit(1); \
    } \
} while (false)

using namespace seconddesk::mic;
using namespace std::chrono_literals;

// Never zero, so that inserted silence is easy to recognize.
std::int16_t sampleAt(std::size_t index) {
    return static_cast<std::int16_t>(index % 30000 + 1);
}

std::vector<std::int16_t> ramp(std::size_t first, std::size_t count) {
    std::vector<std::int16_t> result(count);
    for (std::size_t i = 0; i < count; ++i) {
        result[i] = sampleAt(first + i);
    }
    return result;
}

bool silent(const std::vector<std::int16_t>& samples) {
    return std::all_of(samples.begin(), samples.end(), [](std::int16_t s) { return s == 0; });
}

void testFramesSurviveAnySplit() {
    const std::vector<std::int16_t> samples = {0, 1, -1, 32767, -32768, 257};
    const auto one = encodeFrame(samples.data(), samples.size());
    std::vector<std::uint8_t> stream;
    for (int i = 0; i < 3; ++i) {
        stream.insert(stream.end(), one.begin(), one.end());
    }
    for (std::size_t step = 1; step <= stream.size(); ++step) {
        FrameParser parser;
        std::vector<std::int16_t> output;
        for (std::size_t at = 0; at < stream.size(); at += step) {
            CHECK(parser.receive(stream.data() + at, (std::min)(step, stream.size() - at),
                                 output));
        }
        CHECK(output.size() == samples.size() * 3);
        CHECK(std::equal(samples.begin(), samples.end(), output.end() - 6));
    }
    auto bad = one;
    bad[0] ^= 1U;
    std::vector<std::int16_t> output;
    CHECK(!FrameParser().receive(bad.data(), bad.size(), output));
    bad = one;
    bad[5] = 0xff;
    CHECK(!FrameParser().receive(bad.data(), bad.size(), output));
    CHECK(encodeFrame(samples.data(), 0).empty());
}

void testPlayoutRecoversAfterGapAndStall() {
    PlayoutBuffer buffer(100, 500);
    std::vector<std::int16_t> output(50);
    buffer.push(ramp(0, 60));
    buffer.pop(output.data(), 50);
    CHECK(silent(output));  // Still filling.
    buffer.push(ramp(60, 40));
    buffer.pop(output.data(), 50);
    CHECK(output == ramp(0, 50));
    buffer.pop(output.data(), 50);
    CHECK(output == ramp(50, 50));

    // A long gap plays silence, and sound returns by itself afterwards.
    for (int i = 0; i < 100; ++i) {
        buffer.pop(output.data(), 50);
        CHECK(silent(output));
    }
    buffer.push(ramp(100, 100));
    buffer.pop(output.data(), 50);
    CHECK(output == ramp(100, 50));

    // After a stall everything arrives at once. Skip ahead instead of lagging behind.
    buffer.push(ramp(200, 5000));
    CHECK(buffer.size() == 100);
    buffer.pop(output.data(), 50);
    CHECK(output == ramp(5100, 50));
}

class RampSource final : public AudioSource {
public:
    explicit RampSource(std::atomic<std::size_t>& next) : next_(next) {}
    bool read(std::vector<std::int16_t>& samples) override {
        if (++reads_ % 2 == 0) {
            std::this_thread::sleep_for(1ms);
            return true;
        }
        const auto chunk = ramp(next_, 441);  // Devices do not deliver our frame size.
        next_ += chunk.size();
        samples.insert(samples.end(), chunk.begin(), chunk.end());
        return true;
    }

private:
    std::atomic<std::size_t>& next_;
    int reads_ = 0;
};

struct Played {
    std::mutex mutex;
    std::vector<std::int16_t> samples;
    int opened = 0;

    std::size_t count() {
        std::lock_guard<std::mutex> lock(mutex);
        return samples.size();
    }
};

class RecordingSink final : public AudioSink {
public:
    RecordingSink(Played& played, bool fails) : played_(played), fails_(fails) {}
    bool wanted(std::size_t& count) override {
        count = 480;
        return !fails_ || ++calls_ < 50;
    }
    bool write(const std::int16_t* samples, std::size_t count) override {
        std::lock_guard<std::mutex> lock(played_.mutex);
        for (std::size_t i = 0; i < count; ++i) {
            if (samples[i] != 0) {
                played_.samples.push_back(samples[i]);
            }
        }
        return true;
    }

private:
    Played& played_;
    bool fails_;
    int calls_ = 0;
};

bool waitFor(const std::function<bool()>& done) {
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (std::chrono::steady_clock::now() < deadline) {
        if (done()) {
            return true;
        }
        std::this_thread::sleep_for(2ms);
    }
    return done();
}

// Sender and receiver run exactly as in the programs, with test devices.
void testSoundReturnsAfterReconnectAndDeviceFailure() {
    std::string error;
    const SocketHandle listener = listenMic("127.0.0.1", 0, error);
    CHECK(listener != kInvalidSocket);
    const std::uint16_t port = micSocketPort(listener);
    std::atomic<bool> stopReceiver{false};
    std::atomic<bool> stopSender{false};
    std::atomic<std::size_t> next{0};
    std::atomic<int> sourceOpens{0};
    Played played;
    std::thread receiver([&] {
        runReceiver(listener, [&] {
            std::lock_guard<std::mutex> lock(played.mutex);
            // The first playback device fails while in use, as when it is unplugged.
            return std::make_unique<RecordingSink>(played, ++played.opened == 1);
        }, stopReceiver);
    });
    std::thread sender([&] {
        runSender("127.0.0.1", port, true, [&]() -> std::unique_ptr<AudioSource> {
            if (++sourceOpens == 1) {
                return nullptr;  // No microphone at first.
            }
            return std::make_unique<RampSource>(next);
        }, stopSender);
    });
    CHECK(waitFor([&] {
        std::lock_guard<std::mutex> lock(played.mutex);
        return played.opened >= 2;
    }));
    const std::size_t before = played.count();
    CHECK(waitFor([&] { return played.count() >= before + 48000; }));

    // A new sender process takes over after the old one ended.
    stopSender = true;
    sender.join();
    std::atomic<bool> stopSecond{false};
    const std::size_t atRestart = played.count();
    std::thread second([&] {
        runSender("127.0.0.1", port, true,
                  [&] { return std::make_unique<RampSource>(next); }, stopSecond);
    });
    CHECK(waitFor([&] { return played.count() >= atRestart + 48000; }));
    stopSecond = true;
    second.join();
    stopReceiver = true;
    receiver.join();
    closeMicSocket(listener);

    // Nearly every sample must directly follow the one before it. Only skipped audio
    // after a reconnect or a stall may break the order.
    std::size_t breaks = 0;
    for (std::size_t i = 1; i < played.samples.size(); ++i) {
        const int step = played.samples[i] - played.samples[i - 1];
        breaks += step != 1 && step != -29999 ? 1 : 0;
    }
    CHECK(breaks * 400 < played.samples.size());
}

void testSenderWithoutWaitReportsRefusal() {
    std::string error;
    const SocketHandle listener = listenMic("127.0.0.1", 0, error);
    const std::uint16_t port = micSocketPort(listener);
    closeMicSocket(listener);
    const std::atomic<bool> stop{false};
    CHECK(runSender("127.0.0.1", port, false, [] { return nullptr; }, stop) == 1);
}
}  // namespace

int main() {
#ifdef _WIN32
    WSADATA data{};
    CHECK(WSAStartup(MAKEWORD(2, 2), &data) == 0);
#endif
    testFramesSurviveAnySplit();
    testPlayoutRecoversAfterGapAndStall();
    testSoundReturnsAfterReconnectAndDeviceFailure();
    testSenderWithoutWaitReportsRefusal();
#ifdef _WIN32
    WSACleanup();
#endif
    std::cout << "Microphone bridge tests passed\n";
    return 0;
}
