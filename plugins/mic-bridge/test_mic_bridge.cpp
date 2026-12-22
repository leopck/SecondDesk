#include "mic_bridge.h"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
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

seconddesk::mic::AudioPacket packet(std::uint64_t sequence, std::int16_t value) {
    seconddesk::mic::AudioPacket result;
    result.sequence = sequence;
    result.samples.assign(480, 0);
    result.samples[0] = value;
    result.samples[1] = static_cast<std::int16_t>(-value);
    return result;
}

void testJitter() {
    seconddesk::mic::JitterBuffer jitter(8, 1);
    CHECK(jitter.push(packet(1, 2)));
    CHECK(jitter.push(packet(0, 1)));
    CHECK(!jitter.push(packet(0, 1)));
    CHECK(jitter.stats().duplicates == 1);
    CHECK(jitter.pop()[0] == 1);
    CHECK(!jitter.push(packet(0, 1)));
    CHECK(jitter.stats().stale == 1);
    CHECK(jitter.pop()[0] == 2);

    seconddesk::mic::JitterBuffer lossy(8, 1);
    CHECK(lossy.push(packet(10, 10)));
    CHECK(lossy.pop()[0] == 10);
    CHECK(lossy.push(packet(12, 12)));
    const auto concealed = lossy.pop();
    CHECK(concealed.size() == 480);
    CHECK(std::all_of(concealed.begin(), concealed.end(),
                      [](std::int16_t sample) { return sample == 0; }));
    CHECK(lossy.stats().concealedFrames == 1);
    CHECK(lossy.pop()[0] == 12);

    seconddesk::mic::JitterBuffer muted(4, 1);
    auto mutedPacket = packet(1, 100);
    mutedPacket.muted = true;
    CHECK(muted.push(mutedPacket));
    const auto output = muted.pop();
    CHECK(std::all_of(output.begin(), output.end(),
                      [](std::int16_t sample) { return sample == 0; }));
    muted.setMuted(true);
    CHECK(muted.muted());
    CHECK(muted.push(packet(2, 200)));
    CHECK(muted.pop()[0] == 0);

    seconddesk::mic::JitterBuffer bounded(2, 1);
    CHECK(bounded.push(packet(1, 1)));
    CHECK(bounded.push(packet(2, 2)));
    CHECK(!bounded.push(packet(3, 3)));
    CHECK(bounded.stats().queueDrops == 1);
}

void testTransport() {
    auto original = packet(42, 1234);
    const auto bytes = seconddesk::mic::encodeMicDatagram(original);
    seconddesk::mic::AudioPacket decoded;
    CHECK(seconddesk::mic::decodeMicDatagram(bytes.data(), bytes.size(), decoded));
    CHECK(decoded.sequence == 42);
    CHECK(decoded.samples == original.samples);
    auto bad = bytes;
    bad[0] ^= 1U;
    CHECK(!seconddesk::mic::decodeMicDatagram(bad.data(), bad.size(), decoded));
    CHECK(!seconddesk::mic::decodeMicDatagram(bytes.data(), bytes.size() - 1, decoded));

    std::string error;
    auto receiver = seconddesk::mic::bindMicReceiver("127.0.0.1", 0, false, error);
    CHECK(receiver != seconddesk::mic::kInvalidSocket);
    const std::uint16_t port = seconddesk::mic::micSocketPort(receiver);
    CHECK(port != 0);
    auto sender = seconddesk::mic::connectMicSender("127.0.0.1", port, false, error);
    CHECK(sender != seconddesk::mic::kInvalidSocket);
    original.sequence = 99;
    original.muted = true;
    CHECK(seconddesk::mic::sendMicFrame(sender, original, false, error));
    CHECK(seconddesk::mic::receiveMicFrame(receiver, false, decoded));
    CHECK(decoded.sequence == 99);
    CHECK(decoded.muted);
    CHECK(decoded.samples == original.samples);
    seconddesk::mic::closeMicSocket(sender);
    seconddesk::mic::closeMicSocket(receiver);

    std::vector<std::uint8_t> tcpFrame;
    CHECK(seconddesk::mic::encodeMicTcpFrame(original, tcpFrame));
    CHECK(seconddesk::mic::decodeMicDatagram(tcpFrame.data() + 4, tcpFrame.size() - 4,
                                             decoded));
    CHECK(decoded.sequence == original.sequence);
}
}

int main() {
#ifdef _WIN32
    WSADATA data{};
    CHECK(WSAStartup(MAKEWORD(2, 2), &data) == 0);
#endif
    testJitter();
    testTransport();
#ifdef _WIN32
    WSACleanup();
#endif
    std::cout << "Microphone bridge tests passed\n";
    return 0;
}
