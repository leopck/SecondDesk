#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace seconddesk::mic {

using SocketHandle = std::uintptr_t;
constexpr SocketHandle kInvalidSocket = static_cast<SocketHandle>(-1);
constexpr std::uint32_t kSampleRate = 48000;
constexpr std::size_t kMaximumSamplesPerPacket = 960;
constexpr std::size_t kMicHeaderBytes = 20;

struct AudioPacket {
    std::uint64_t sequence = 0;
    std::vector<std::int16_t> samples;
    bool muted = false;
};

struct JitterStats {
    std::uint64_t duplicates = 0;
    std::uint64_t stale = 0;
    std::uint64_t queueDrops = 0;
    std::uint64_t concealedFrames = 0;
};

class JitterBuffer {
public:
    explicit JitterBuffer(std::size_t capacityFrames = 12,
                          std::size_t initialTargetFrames = 1);

    bool push(const AudioPacket& packet);
    std::vector<std::int16_t> pop();
    void setMuted(bool muted);
    bool muted() const;
    std::size_t size() const;
    std::size_t targetFrames() const;
    JitterStats stats() const;
    void reset();

private:
    std::size_t capacity_;
    std::size_t minimumTarget_;
    std::size_t target_;
    std::map<std::uint64_t, AudioPacket> packets_;
    std::uint64_t nextSequence_ = 0;
    bool hasSequence_ = false;
    std::size_t lastFrameSamples_ = 480;
    std::size_t cleanFrames_ = 0;
    bool muted_ = false;
    JitterStats stats_;
};

std::vector<std::uint8_t> encodeMicDatagram(const AudioPacket& packet);
bool decodeMicDatagram(const std::uint8_t* data, std::size_t size,
                       AudioPacket& packet);
bool encodeMicTcpFrame(const AudioPacket& packet,
                       std::vector<std::uint8_t>& output);

SocketHandle connectMicSender(const std::string& host, std::uint16_t port,
                              bool tcp, std::string& error);
SocketHandle bindMicReceiver(const std::string& address, std::uint16_t port,
                             bool tcp, std::string& error);
SocketHandle acceptMicReceiver(SocketHandle listener);
std::uint16_t micSocketPort(SocketHandle socket);
bool sendMicFrame(SocketHandle socket, const AudioPacket& packet, bool tcp,
                  std::string& error);
bool receiveMicFrame(SocketHandle socket, bool tcp, AudioPacket& packet);
void closeMicSocket(SocketHandle socket);

int runWasapiClient(const std::string& host, std::uint16_t port, bool tcp,
                    bool muted, const std::atomic<bool>& stop,
                    bool waitConnect = false);
int runWasapiHost(const std::string& address, std::uint16_t port, bool tcp,
                  const std::atomic<bool>& stop);

} // namespace seconddesk::mic
