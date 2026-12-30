#include "mic_bridge.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <iostream>
#include <limits>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <windows.h>
#else
using SOCKET = int;
constexpr int INVALID_SOCKET = -1;
#include <arpa/inet.h>
#include <cerrno>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace seconddesk::mic {
namespace {

constexpr std::array<std::uint8_t, 8> kMagic = {'S', 'D', 'M', 'I', 'C', 'P', 'C', 'M'};
constexpr std::uint16_t kMuteFlag = 1;

void put16(std::vector<std::uint8_t>& output, std::uint16_t value) {
    output.push_back(static_cast<std::uint8_t>(value >> 8U));
    output.push_back(static_cast<std::uint8_t>(value));
}

void put32(std::vector<std::uint8_t>& output, std::uint32_t value) {
    output.push_back(static_cast<std::uint8_t>(value >> 24U));
    output.push_back(static_cast<std::uint8_t>(value >> 16U));
    output.push_back(static_cast<std::uint8_t>(value >> 8U));
    output.push_back(static_cast<std::uint8_t>(value));
}

void put64(std::vector<std::uint8_t>& output, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) {
        output.push_back(static_cast<std::uint8_t>(value >> (56U - 8U * i)));
    }
}

std::uint16_t get16(const std::uint8_t* input) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(input[0]) << 8U) |
                                      input[1]);
}

std::uint32_t get32(const std::uint8_t* input) {
    return (static_cast<std::uint32_t>(input[0]) << 24U) |
           (static_cast<std::uint32_t>(input[1]) << 16U) |
           (static_cast<std::uint32_t>(input[2]) << 8U) |
           input[3];
}

std::uint64_t get64(const std::uint8_t* input) {
    std::uint64_t result = 0;
    for (unsigned i = 0; i < 8; ++i) {
        result = (result << 8U) | input[i];
    }
    return result;
}

bool receiveAll(SocketHandle socket, std::uint8_t* output, std::size_t size) {
    while (size != 0) {
#ifdef _WIN32
        const int count = recv(static_cast<SOCKET>(socket),
            reinterpret_cast<char*>(output), static_cast<int>(size), 0);
#else
        const ssize_t count = recv(static_cast<int>(socket), output, size, 0);
#endif
        if (count <= 0) {
            return false;
        }
        output += count;
        size -= static_cast<std::size_t>(count);
    }
    return true;
}

bool sendAll(SocketHandle socket, const std::uint8_t* data, std::size_t size) {
    while (size != 0) {
#ifdef _WIN32
        const int count = send(static_cast<SOCKET>(socket),
            reinterpret_cast<const char*>(data), static_cast<int>(size), 0);
#else
        const ssize_t count = send(static_cast<int>(socket), data, size, MSG_NOSIGNAL);
#endif
        if (count <= 0) {
            return false;
        }
        data += count;
        size -= static_cast<std::size_t>(count);
    }
    return true;
}

std::string socketError() {
#ifdef _WIN32
    return "Winsock error " + std::to_string(WSAGetLastError());
#else
    return std::strerror(errno);
#endif
}

SocketHandle addressSocket(const std::string& host, std::uint16_t port, bool tcp,
                           bool bindMode, std::string& error) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = tcp ? SOCK_STREAM : SOCK_DGRAM;
    hints.ai_protocol = tcp ? IPPROTO_TCP : IPPROTO_UDP;
    if (bindMode) {
        hints.ai_flags = AI_PASSIVE;
    }
    addrinfo* address = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &address) != 0 ||
        address == nullptr) {
        error = "Cannot resolve the microphone endpoint";
        return kInvalidSocket;
    }
    const SOCKET socketHandle = socket(address->ai_family, address->ai_socktype,
                                       address->ai_protocol);
    if (socketHandle == INVALID_SOCKET) {
        error = socketError();
        freeaddrinfo(address);
        return kInvalidSocket;
    }
    const auto nativeAddressLength =
#ifdef _WIN32
        static_cast<int>(address->ai_addrlen);
#else
        address->ai_addrlen;
#endif
    const int result = bindMode
        ? bind(socketHandle, address->ai_addr, nativeAddressLength)
        : connect(socketHandle, address->ai_addr, nativeAddressLength);
    freeaddrinfo(address);
    if (result != 0 || (bindMode && tcp && listen(socketHandle, 4) != 0)) {
        error = socketError();
        closeMicSocket(static_cast<SocketHandle>(socketHandle));
        return kInvalidSocket;
    }
    return static_cast<SocketHandle>(socketHandle);
}

} // namespace

JitterBuffer::JitterBuffer(std::size_t capacityFrames,
                           std::size_t initialTargetFrames)
    : capacity_(std::max<std::size_t>(1, capacityFrames)),
      minimumTarget_(std::max<std::size_t>(1, initialTargetFrames)),
      target_(std::min<std::size_t>(minimumTarget_, capacity_ / 2 + 1)) {}

bool JitterBuffer::push(const AudioPacket& packet) {
    if (packet.samples.empty() || packet.samples.size() > kMaximumSamplesPerPacket) {
        return false;
    }
    if (hasSequence_ && packet.sequence < nextSequence_) {
        ++stats_.stale;
        if (target_ < capacity_ / 2 + 1) {
            ++target_;
        }
        return false;
    }
    if (packets_.count(packet.sequence) != 0 ||
        (hasSequence_ && packet.sequence == nextSequence_ && !packets_.empty())) {
        ++stats_.duplicates;
        return false;
    }
    if (packets_.size() >= capacity_) {
        auto newest = std::prev(packets_.end());
        if (packet.sequence >= newest->first) {
            ++stats_.queueDrops;
            return false;
        }
        packets_.erase(newest);
        ++stats_.queueDrops;
    }
    if (!packets_.empty() && packet.sequence < packets_.rbegin()->first &&
        target_ < capacity_ / 2 + 1) {
        ++target_;
        cleanFrames_ = 0;
    }
    lastFrameSamples_ = packet.samples.size();
    packets_.emplace(packet.sequence, packet);
    return true;
}

std::vector<std::int16_t> JitterBuffer::pop() {
    const auto silence = [&] { return std::vector<std::int16_t>(lastFrameSamples_, 0); };
    if (muted_) {
        if (!packets_.empty()) {
            const auto first = packets_.begin();
            if (!hasSequence_) {
                hasSequence_ = true;
                nextSequence_ = first->first;
            } else {
                nextSequence_ = first->first + 1;
            }
            lastFrameSamples_ = first->second.samples.size();
            packets_.erase(first);
        } else if (hasSequence_) {
            ++nextSequence_;
        }
        return silence();
    }
    if (!hasSequence_ && packets_.size() < target_) {
        return silence();
    }
    if (!hasSequence_ && !packets_.empty()) {
        nextSequence_ = packets_.begin()->first;
        hasSequence_ = true;
    }
    if (!hasSequence_) {
        return silence();
    }
    const auto found = packets_.find(nextSequence_);
    if (found == packets_.end()) {
        ++nextSequence_;
        ++stats_.concealedFrames;
        cleanFrames_ = 0;
        if (target_ < capacity_ / 2 + 1) {
            ++target_;
        }
        return silence();
    }

    std::vector<std::int16_t> output = found->second.muted
        ? std::vector<std::int16_t>(found->second.samples.size(), 0)
        : found->second.samples;
    lastFrameSamples_ = found->second.samples.size();
    packets_.erase(found);
    ++nextSequence_;
    if (++cleanFrames_ >= 250 && target_ > minimumTarget_) {
        --target_;
        cleanFrames_ = 0;
    }
    return output;
}

void JitterBuffer::setMuted(bool muted) { muted_ = muted; }
bool JitterBuffer::muted() const { return muted_; }
std::size_t JitterBuffer::size() const { return packets_.size(); }
std::size_t JitterBuffer::targetFrames() const { return target_; }
JitterStats JitterBuffer::stats() const { return stats_; }

void JitterBuffer::reset() {
    packets_.clear();
    nextSequence_ = 0;
    hasSequence_ = false;
    target_ = minimumTarget_;
    cleanFrames_ = 0;
}

std::vector<std::uint8_t> encodeMicDatagram(const AudioPacket& packet) {
    std::vector<std::uint8_t> output;
    output.reserve(kMicHeaderBytes + packet.samples.size() * 2);
    output.insert(output.end(), kMagic.begin(), kMagic.end());
    put64(output, packet.sequence);
    put16(output, packet.muted ? kMuteFlag : 0);
    put16(output, static_cast<std::uint16_t>(packet.samples.size()));
    for (const std::int16_t sample : packet.samples) {
        const std::uint16_t bits = static_cast<std::uint16_t>(sample);
        output.push_back(static_cast<std::uint8_t>(bits));
        output.push_back(static_cast<std::uint8_t>(bits >> 8U));
    }
    return output;
}

bool decodeMicDatagram(const std::uint8_t* data, std::size_t size,
                       AudioPacket& packet) {
    if (data == nullptr || size < kMicHeaderBytes ||
        !std::equal(kMagic.begin(), kMagic.end(), data)) {
        return false;
    }
    const std::uint16_t count = get16(data + 18);
    if (count == 0 || count > kMaximumSamplesPerPacket ||
        size != kMicHeaderBytes + static_cast<std::size_t>(count) * 2 ||
        get16(data + 16) > kMuteFlag) {
        return false;
    }
    AudioPacket decoded;
    decoded.sequence = get64(data + 8);
    decoded.muted = (get16(data + 16) & kMuteFlag) != 0;
    decoded.samples.reserve(count);
    for (std::uint16_t i = 0; i < count; ++i) {
        const std::size_t offset = kMicHeaderBytes + static_cast<std::size_t>(i) * 2;
        const std::uint16_t bits = static_cast<std::uint16_t>(data[offset]) |
            (static_cast<std::uint16_t>(data[offset + 1]) << 8U);
        decoded.samples.push_back(static_cast<std::int16_t>(bits));
    }
    packet = std::move(decoded);
    return true;
}

bool encodeMicTcpFrame(const AudioPacket& packet,
                       std::vector<std::uint8_t>& output) {
    if (packet.samples.empty() || packet.samples.size() > kMaximumSamplesPerPacket) {
        return false;
    }
    output.clear();
    put32(output, static_cast<std::uint32_t>(kMicHeaderBytes + packet.samples.size() * 2));
    const auto datagram = encodeMicDatagram(packet);
    output.insert(output.end(), datagram.begin(), datagram.end());
    return true;
}

SocketHandle connectMicSender(const std::string& host, std::uint16_t port,
                              bool tcp, std::string& error) {
    return addressSocket(host, port, tcp, false, error);
}

SocketHandle bindMicReceiver(const std::string& address, std::uint16_t port,
                             bool tcp, std::string& error) {
    return addressSocket(address, port, tcp, true, error);
}

SocketHandle acceptMicReceiver(SocketHandle listener) {
    const SOCKET socketHandle = accept(static_cast<SOCKET>(listener), nullptr, nullptr);
    return socketHandle == INVALID_SOCKET ? kInvalidSocket
                                         : static_cast<SocketHandle>(socketHandle);
}

std::uint16_t micSocketPort(SocketHandle socket) {
    sockaddr_in address{};
#ifdef _WIN32
    int size = sizeof(address);
#else
    socklen_t size = sizeof(address);
#endif
    if (getsockname(static_cast<SOCKET>(socket), reinterpret_cast<sockaddr*>(&address),
                    &size) != 0) {
        return 0;
    }
    return ntohs(address.sin_port);
}

bool sendMicFrame(SocketHandle socket, const AudioPacket& packet, bool tcp,
                  std::string& error) {
    std::vector<std::uint8_t> bytes;
    if (tcp) {
        if (!encodeMicTcpFrame(packet, bytes)) {
            error = "The audio packet has an invalid sample count";
            return false;
        }
    } else {
        if (packet.samples.empty() || packet.samples.size() > kMaximumSamplesPerPacket) {
            error = "The audio packet has an invalid sample count";
            return false;
        }
        bytes = encodeMicDatagram(packet);
    }
    if (!sendAll(socket, bytes.data(), bytes.size())) {
        error = socketError();
        return false;
    }
    return true;
}

bool receiveMicFrame(SocketHandle socket, bool tcp, AudioPacket& packet) {
    std::array<std::uint8_t, kMicHeaderBytes + kMaximumSamplesPerPacket * 2 + 4> buffer{};
    std::size_t size = 0;
    if (tcp) {
        std::array<std::uint8_t, 4> prefix{};
        if (!receiveAll(socket, prefix.data(), prefix.size())) {
            return false;
        }
        size = get32(prefix.data());
        if (size < kMicHeaderBytes + 2 || size > buffer.size() - 4) {
            return false;
        }
        if (!receiveAll(socket, buffer.data(), size)) {
            return false;
        }
    } else {
#ifdef _WIN32
        const int count = recv(static_cast<SOCKET>(socket),
            reinterpret_cast<char*>(buffer.data()), static_cast<int>(buffer.size()), 0);
#else
        const ssize_t count = recv(static_cast<int>(socket), buffer.data(), buffer.size(), 0);
#endif
        if (count <= 0) {
            return false;
        }
        size = static_cast<std::size_t>(count);
    }
    return decodeMicDatagram(buffer.data(), size, packet);
}

void closeMicSocket(SocketHandle socket) {
    if (socket == kInvalidSocket) {
        return;
    }
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(socket));
#else
    close(static_cast<int>(socket));
#endif
}

#ifdef _WIN32
namespace {

template<typename T>
void releaseCom(T*& value) {
    if (value != nullptr) {
        value->Release();
        value = nullptr;
    }
}

void setReceiveTimeout(SocketHandle socket, DWORD milliseconds) {
    setsockopt(static_cast<SOCKET>(socket), SOL_SOCKET, SO_RCVTIMEO,
               reinterpret_cast<const char*>(&milliseconds), sizeof(milliseconds));
}

bool makeDeviceClient(EDataFlow flow, IAudioClient** client) {
    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    HRESULT result = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
        __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
    if (SUCCEEDED(result)) {
        result = enumerator->GetDefaultAudioEndpoint(flow, eConsole, &device);
    }
    if (SUCCEEDED(result)) {
        result = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                  reinterpret_cast<void**>(client));
    }
    releaseCom(device);
    releaseCom(enumerator);
    return SUCCEEDED(result);
}

WAVEFORMATEX pcmFormat() {
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = kSampleRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = format.nChannels * format.wBitsPerSample / 8;
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    format.cbSize = 0;
    return format;
}

} // namespace

int runWasapiClient(const std::string& host, std::uint16_t port, bool tcp,
                    bool muted, const std::atomic<bool>& stop,
                    bool waitConnect) {
    WSADATA wsaData{};
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "WSAStartup failed\n";
        return 1;
    }
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(result)) {
        WSACleanup();
        return 1;
    }
    std::string error;
    SocketHandle socket = kInvalidSocket;
    for (;;) {
        socket = connectMicSender(host, port, tcp, error);
        if (socket != kInvalidSocket || !waitConnect || !tcp || stop) {
            break;
        }
        Sleep(250);
    }
    if (socket == kInvalidSocket) {
        if (!stop) {
            std::cerr << error << '\n';
        }
        CoUninitialize();
        WSACleanup();
        return stop ? 0 : 1;
    }
    IAudioClient* audio = nullptr;
    IAudioCaptureClient* capture = nullptr;
    if (!makeDeviceClient(eCapture, &audio)) {
        std::cerr << "No default capture endpoint is available\n";
    }
    WAVEFORMATEX format = pcmFormat();
    if (audio != nullptr) {
        result = audio->Initialize(AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
            200000, 0, &format, nullptr);
    }
    if (audio != nullptr && SUCCEEDED(result)) {
        result = audio->GetService(__uuidof(IAudioCaptureClient),
                                   reinterpret_cast<void**>(&capture));
    }
    if (capture == nullptr || FAILED(result) || FAILED(audio->Start())) {
        std::cerr << "Cannot start 48 kHz, 16-bit PCM capture\n";
        releaseCom(capture);
        releaseCom(audio);
        closeMicSocket(socket);
        CoUninitialize();
        WSACleanup();
        return 1;
    }
    std::uint64_t sequence = 0;
    std::vector<std::int16_t> remaining;
    bool disconnected = false;
    while (!stop && !disconnected) {
        UINT32 frames = 0;
        capture->GetNextPacketSize(&frames);
        if (frames == 0) {
            Sleep(2);
            continue;
        }
        BYTE* data = nullptr;
        DWORD flags = 0;
        UINT64 position = 0;
        if (FAILED(capture->GetBuffer(&data, &frames, &flags, &position, nullptr))) {
            continue;
        }
        remaining.insert(remaining.end(), reinterpret_cast<const std::int16_t*>(data),
                         reinterpret_cast<const std::int16_t*>(data) + frames);
        if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0) {
            std::fill(remaining.end() - static_cast<std::ptrdiff_t>(frames),
                      remaining.end(), std::int16_t{0});
        }
        capture->ReleaseBuffer(frames);
        while (remaining.size() >= 480) {
            AudioPacket packet;
            packet.sequence = sequence++;
            packet.muted = muted;
            packet.samples.assign(remaining.begin(), remaining.begin() + 480);
            remaining.erase(remaining.begin(), remaining.begin() + 480);
            if (!sendMicFrame(socket, packet, tcp, error)) {
                std::cerr << error << '\n';
                disconnected = true;
                break;
            }
        }
    }
    audio->Stop();
    releaseCom(capture);
    releaseCom(audio);
    closeMicSocket(socket);
    CoUninitialize();
    WSACleanup();
    return 0;
}

int runWasapiHost(const std::string& address, std::uint16_t port, bool tcp,
                  const std::atomic<bool>& stop) {
    // Point the default render endpoint at a virtual-cable input to expose a
    // virtual microphone. WASAPI itself cannot create a microphone endpoint.
    WSADATA wsaData{};
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        return 1;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        WSACleanup();
        return 1;
    }
    std::string error;
    SocketHandle socket = bindMicReceiver(address, port, tcp, error);
    if (socket == kInvalidSocket) {
        std::cerr << error << '\n';
        CoUninitialize();
        WSACleanup();
        return 1;
    }
    if (tcp) {
        const SocketHandle firstClient = acceptMicReceiver(socket);
        closeMicSocket(socket);
        socket = firstClient;
        if (socket == kInvalidSocket) {
            CoUninitialize();
            WSACleanup();
            return 1;
        }
    }
    setReceiveTimeout(socket, 5);
    IAudioClient* audio = nullptr;
    IAudioRenderClient* render = nullptr;
    makeDeviceClient(eRender, &audio);
    WAVEFORMATEX format = pcmFormat();
    HRESULT result = audio == nullptr ? E_FAIL : audio->Initialize(
        AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        200000, 0, &format, nullptr);
    if (audio != nullptr && SUCCEEDED(result)) {
        result = audio->GetService(__uuidof(IAudioRenderClient),
                                   reinterpret_cast<void**>(&render));
        if (SUCCEEDED(result)) {
            result = audio->Start();
        }
    }
    if (render == nullptr || FAILED(result)) {
        std::cerr << "Cannot start 48 kHz, 16-bit PCM rendering\n";
        releaseCom(render);
        releaseCom(audio);
        closeMicSocket(socket);
        CoUninitialize();
        WSACleanup();
        return 1;
    }
    JitterBuffer jitter(12, 2);
    while (!stop) {
        AudioPacket packet;
        if (receiveMicFrame(socket, tcp, packet)) {
            jitter.push(packet);
        }
        UINT32 padding = 0;
        if (FAILED(audio->GetCurrentPadding(&padding))) {
            continue;
        }
        const UINT32 capacity = 480;
        if (padding >= capacity) {
            Sleep(2);
            continue;
        }
        const UINT32 frames = capacity - padding;
        BYTE* data = nullptr;
        if (FAILED(render->GetBuffer(frames, &data))) {
            continue;
        }
        std::vector<std::int16_t> samples;
        samples.reserve(frames);
        while (samples.size() < frames) {
            auto chunk = jitter.pop();
            samples.insert(samples.end(), chunk.begin(), chunk.end());
        }
        std::memcpy(data, samples.data(), static_cast<std::size_t>(frames) * 2);
        render->ReleaseBuffer(frames, 0);
    }
    audio->Stop();
    releaseCom(render);
    releaseCom(audio);
    closeMicSocket(socket);
    CoUninitialize();
    WSACleanup();
    return 0;
}

#else

int runWasapiClient(const std::string&, std::uint16_t, bool, bool,
                    const std::atomic<bool>&, bool) {
    std::cerr << "WASAPI capture requires Windows\n";
    return 1;
}

int runWasapiHost(const std::string&, std::uint16_t, bool,
                  const std::atomic<bool>&) {
    std::cerr << "WASAPI rendering requires Windows\n";
    return 1;
}

#endif

} // namespace seconddesk::mic
