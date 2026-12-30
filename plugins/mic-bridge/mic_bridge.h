#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// Microphone audio: 48 kHz, 16-bit, one channel, over a loopback TCP connection
// that the streaming programs carry to the other PC inside the encrypted session.
namespace seconddesk::mic {

using SocketHandle = std::uintptr_t;
constexpr SocketHandle kInvalidSocket = static_cast<SocketHandle>(-1);
constexpr std::uint32_t kSampleRate = 48000;
constexpr std::size_t kFrameSamples = 480;  // 10 ms
constexpr std::size_t kMaximumFrameSamples = 960;

// Frame: 'S' 'D' 'M' '1', sample count (16-bit little endian), samples.
std::vector<std::uint8_t> encodeFrame(const std::int16_t* samples, std::size_t count);

// Splits a TCP byte stream into frames, however the bytes are divided.
class FrameParser {
public:
    // Appends complete frames to samples. Returns false for data that is not ours.
    bool receive(const std::uint8_t* data, std::size_t size,
                 std::vector<std::int16_t>& samples);

private:
    std::vector<std::uint8_t> pending_;
};

// Holds a little audio so that uneven arrival does not cause gaps.
// It plays silence until targetSamples have arrived, and again after it runs dry.
// When more than maximumSamples wait (after a network stall), it skips ahead, so
// the delay cannot grow.
class PlayoutBuffer {
public:
    explicit PlayoutBuffer(std::size_t targetSamples = 3 * kFrameSamples,
                           std::size_t maximumSamples = 15 * kFrameSamples);

    void push(const std::vector<std::int16_t>& samples);
    void pop(std::int16_t* output, std::size_t count);
    std::size_t size() const { return samples_.size(); }

private:
    std::size_t target_;
    std::size_t maximum_;
    std::deque<std::int16_t> samples_;
    bool playing_ = false;
};

class AudioSource {
public:
    virtual ~AudioSource() = default;
    // Appends captured samples, or nothing when none are ready.
    // Returns false when the device failed or was removed.
    virtual bool read(std::vector<std::int16_t>& samples) = 0;
};

class AudioSink {
public:
    virtual ~AudioSink() = default;
    // Reports how many samples the device wants now. Returns false on failure.
    virtual bool wanted(std::size_t& count) = 0;
    virtual bool write(const std::int16_t* samples, std::size_t count) = 0;
};

using SourceFactory = std::function<std::unique_ptr<AudioSource>()>;
using SinkFactory = std::function<std::unique_ptr<AudioSink>()>;

SocketHandle connectMic(const std::string& host, std::uint16_t port, std::string& error);
SocketHandle listenMic(const std::string& address, std::uint16_t port, std::string& error);
std::uint16_t micSocketPort(SocketHandle socket);
void closeMicSocket(SocketHandle socket);

// Sends the microphone until stop is set. The microphone is open only while
// connected. With wait, a refused or lost connection is tried again.
int runSender(const std::string& host, std::uint16_t port, bool wait,
              const SourceFactory& openSource, const std::atomic<bool>& stop);

// Plays one sender at a time until stop is set, and accepts the next one after it.
int runReceiver(SocketHandle listener, const SinkFactory& openSink,
                const std::atomic<bool>& stop);

// Default Windows devices. Both return nullptr when there is no usable device.
std::unique_ptr<AudioSource> openDefaultMicrophone();
std::unique_ptr<AudioSink> openDefaultSpeaker();

}  // namespace seconddesk::mic
