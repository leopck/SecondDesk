#include "mic_bridge.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <iostream>
#include <thread>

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
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace seconddesk::mic {
namespace {

constexpr std::array<std::uint8_t, 4> kMagic = {'S', 'D', 'M', '1'};
constexpr std::size_t kHeaderBytes = kMagic.size() + 2;

std::string socketError() {
#ifdef _WIN32
    return "Winsock error " + std::to_string(WSAGetLastError());
#else
    return std::strerror(errno);
#endif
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

// Returns true when the socket has data, a new connection, or has ended.
bool waitReadable(SocketHandle socket, int milliseconds) {
#ifdef _WIN32
    WSAPOLLFD item{static_cast<SOCKET>(socket), POLLRDNORM, 0};
    return WSAPoll(&item, 1, milliseconds) > 0;
#else
    pollfd item{static_cast<int>(socket), POLLIN, 0};
    return poll(&item, 1, milliseconds) > 0;
#endif
}

SocketHandle openSocket(const std::string& host, std::uint16_t port, bool bindMode,
                        std::string& error) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    if (bindMode) {
        hints.ai_flags = AI_PASSIVE;
    }
    addrinfo* address = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &address) != 0 ||
        address == nullptr) {
        error = "Cannot resolve the microphone endpoint";
        return kInvalidSocket;
    }
    const SOCKET handle = socket(address->ai_family, address->ai_socktype,
                                 address->ai_protocol);
    if (handle == INVALID_SOCKET) {
        error = socketError();
        freeaddrinfo(address);
        return kInvalidSocket;
    }
    const int enabled = 1;
#ifndef _WIN32
    if (bindMode) {
        setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled));
    }
#endif
    setsockopt(handle, IPPROTO_TCP, TCP_NODELAY,
               reinterpret_cast<const char*>(&enabled), sizeof(enabled));
#ifdef _WIN32
    const int length = static_cast<int>(address->ai_addrlen);
#else
    const socklen_t length = address->ai_addrlen;
#endif
    const int result = bindMode ? bind(handle, address->ai_addr, length)
                                : connect(handle, address->ai_addr, length);
    freeaddrinfo(address);
    if (result != 0 || (bindMode && listen(handle, 4) != 0)) {
        error = socketError();
        closeMicSocket(static_cast<SocketHandle>(handle));
        return kInvalidSocket;
    }
    return static_cast<SocketHandle>(handle);
}

// Sleeps in short steps so that stopping stays quick.
void pause(int milliseconds, const std::atomic<bool>& stop) {
    for (int waited = 0; waited < milliseconds && !stop; waited += 20) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

// Returns when the connection ends or stop is set.
void sendMicrophone(SocketHandle socket, const SourceFactory& openSource,
                    const std::atomic<bool>& stop) {
    std::unique_ptr<AudioSource> source;
    std::vector<std::int16_t> samples;
    bool reported = false;
    while (!stop) {
        if (!source) {
            source = openSource();
            if (!source) {
                if (!reported) {
                    std::cerr << "No microphone is available\n";
                    reported = true;
                }
                // The other side never sends, so readable means that it ended.
                if (waitReadable(socket, 1000)) {
                    return;
                }
                continue;
            }
            reported = false;
            samples.clear();
        }
        const std::size_t before = samples.size();
        if (!source->read(samples)) {
            // The device was unplugged or changed. Open the new default device.
            source.reset();
            pause(200, stop);
            continue;
        }
        if (samples.size() == before) {
            if (waitReadable(socket, 2)) {
                return;
            }
            continue;
        }
        std::size_t sent = 0;
        while (samples.size() - sent >= kFrameSamples) {
            const auto frame = encodeFrame(samples.data() + sent, kFrameSamples);
            if (!sendAll(socket, frame.data(), frame.size())) {
                return;
            }
            sent += kFrameSamples;
        }
        samples.erase(samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(sent));
    }
}

// Returns when the connection ends, the device fails, or stop is set.
void playSender(SocketHandle socket, AudioSink& sink, const std::atomic<bool>& stop) {
    FrameParser parser;
    PlayoutBuffer playout;
    std::array<std::uint8_t, 16 * 1024> bytes{};
    std::vector<std::int16_t> samples;
    while (!stop) {
        if (waitReadable(socket, 2)) {
#ifdef _WIN32
            const int count = recv(static_cast<SOCKET>(socket),
                reinterpret_cast<char*>(bytes.data()), static_cast<int>(bytes.size()), 0);
#else
            const ssize_t count = recv(static_cast<int>(socket), bytes.data(), bytes.size(), 0);
#endif
            if (count <= 0) {
                return;
            }
            samples.clear();
            if (!parser.receive(bytes.data(), static_cast<std::size_t>(count), samples)) {
                std::cerr << "The microphone connection sent invalid data\n";
                return;
            }
            playout.push(samples);
        }
        std::size_t wanted = 0;
        if (!sink.wanted(wanted)) {
            return;
        }
        if (wanted != 0) {
            samples.resize(wanted);
            playout.pop(samples.data(), wanted);
            if (!sink.write(samples.data(), wanted)) {
                return;
            }
        }
    }
}

}  // namespace

std::vector<std::uint8_t> encodeFrame(const std::int16_t* samples, std::size_t count) {
    std::vector<std::uint8_t> output;
    if (count == 0 || count > kMaximumFrameSamples) {
        return output;
    }
    output.reserve(kHeaderBytes + count * 2);
    output.insert(output.end(), kMagic.begin(), kMagic.end());
    output.push_back(static_cast<std::uint8_t>(count & 0xffU));
    output.push_back(static_cast<std::uint8_t>(count >> 8U));
    for (std::size_t i = 0; i < count; ++i) {
        const auto bits = static_cast<std::uint16_t>(samples[i]);
        output.push_back(static_cast<std::uint8_t>(bits & 0xffU));
        output.push_back(static_cast<std::uint8_t>(bits >> 8U));
    }
    return output;
}

bool FrameParser::receive(const std::uint8_t* data, std::size_t size,
                          std::vector<std::int16_t>& samples) {
    pending_.insert(pending_.end(), data, data + size);
    std::size_t used = 0;
    while (pending_.size() - used >= kHeaderBytes) {
        const std::uint8_t* frame = pending_.data() + used;
        const std::size_t count = static_cast<std::size_t>(frame[4]) |
                                  (static_cast<std::size_t>(frame[5]) << 8U);
        if (!std::equal(kMagic.begin(), kMagic.end(), frame) || count == 0 ||
            count > kMaximumFrameSamples) {
            return false;
        }
        if (pending_.size() - used < kHeaderBytes + count * 2) {
            break;
        }
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint8_t* sample = frame + kHeaderBytes + i * 2;
            samples.push_back(static_cast<std::int16_t>(static_cast<std::uint16_t>(
                sample[0] | (sample[1] << 8U))));
        }
        used += kHeaderBytes + count * 2;
    }
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(used));
    return true;
}

PlayoutBuffer::PlayoutBuffer(std::size_t targetSamples, std::size_t maximumSamples)
    : target_(targetSamples), maximum_((std::max)(targetSamples, maximumSamples)) {}

void PlayoutBuffer::push(const std::vector<std::int16_t>& samples) {
    samples_.insert(samples_.end(), samples.begin(), samples.end());
    if (samples_.size() > maximum_) {
        samples_.erase(samples_.begin(),
                       samples_.end() - static_cast<std::ptrdiff_t>(target_));
    }
}

void PlayoutBuffer::pop(std::int16_t* output, std::size_t count) {
    if (!playing_ && samples_.size() >= target_) {
        playing_ = true;
    }
    const std::size_t available = playing_ ? (std::min)(count, samples_.size()) : 0;
    const auto end = samples_.begin() + static_cast<std::ptrdiff_t>(available);
    std::copy(samples_.begin(), end, output);
    samples_.erase(samples_.begin(), end);
    std::fill(output + available, output + count, std::int16_t{0});
    if (available < count) {
        playing_ = false;
    }
}

SocketHandle connectMic(const std::string& host, std::uint16_t port, std::string& error) {
    return openSocket(host, port, false, error);
}

SocketHandle listenMic(const std::string& address, std::uint16_t port, std::string& error) {
    return openSocket(address, port, true, error);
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

int runSender(const std::string& host, std::uint16_t port, bool wait,
              const SourceFactory& openSource, const std::atomic<bool>& stop) {
    while (!stop) {
        std::string error;
        const SocketHandle socket = connectMic(host, port, error);
        if (socket != kInvalidSocket) {
            sendMicrophone(socket, openSource, stop);
            closeMicSocket(socket);
        }
        else if (!wait) {
            std::cerr << error << '\n';
            return 1;
        }
        if (!wait) {
            return 0;
        }
        pause(250, stop);
    }
    return 0;
}

int runReceiver(SocketHandle listener, const SinkFactory& openSink,
                const std::atomic<bool>& stop) {
    while (!stop) {
        if (!waitReadable(listener, 100)) {
            continue;
        }
        const SOCKET sender = accept(static_cast<SOCKET>(listener), nullptr, nullptr);
        if (sender == INVALID_SOCKET) {
            pause(100, stop);
            continue;
        }
        const auto sink = openSink();
        if (sink) {
            playSender(static_cast<SocketHandle>(sender), *sink, stop);
        }
        else {
            std::cerr << "No playback device is available\n";
        }
        // Closing makes the sender connect again, for example after a device change.
        closeMicSocket(static_cast<SocketHandle>(sender));
    }
    return 0;
}

#ifdef _WIN32
namespace {

template<typename T>
class ComPointer {
public:
    ComPointer() = default;
    ComPointer(const ComPointer&) = delete;
    ComPointer& operator=(const ComPointer&) = delete;
    ~ComPointer() {
        if (value_ != nullptr) {
            value_->Release();
        }
    }
    T* operator->() const { return value_; }
    T* get() const { return value_; }
    void** output() { return reinterpret_cast<void**>(&value_); }

private:
    T* value_ = nullptr;
};

bool startClient(EDataFlow flow, ComPointer<IAudioClient>& client, REFIID service,
                 void** serviceOutput) {
    ComPointer<IMMDeviceEnumerator> enumerator;
    ComPointer<IMMDevice> device;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator), enumerator.output())) ||
        FAILED(enumerator->GetDefaultAudioEndpoint(
            flow, eConsole, reinterpret_cast<IMMDevice**>(device.output()))) ||
        FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                client.output()))) {
        return false;
    }
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = kSampleRate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 2;
    format.nAvgBytesPerSec = kSampleRate * 2;
    constexpr REFERENCE_TIME kDeviceBuffer = 1000000;  // 100 ms, in 100 ns units
    const HRESULT result = client->Initialize(
        AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        kDeviceBuffer, 0, &format, nullptr);
    return SUCCEEDED(result) && SUCCEEDED(client->GetService(service, serviceOutput)) &&
           SUCCEEDED(client->Start());
}

class WasapiMicrophone final : public AudioSource {
public:
    bool open() {
        return startClient(eCapture, client_, __uuidof(IAudioCaptureClient),
                           capture_.output());
    }

    bool read(std::vector<std::int16_t>& samples) override {
        for (;;) {
            UINT32 frames = 0;
            if (FAILED(capture_->GetNextPacketSize(&frames))) {
                return false;
            }
            if (frames == 0) {
                return true;
            }
            BYTE* data = nullptr;
            DWORD flags = 0;
            if (FAILED(capture_->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) {
                return false;
            }
            if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0) {
                samples.insert(samples.end(), frames, std::int16_t{0});
            }
            else {
                const auto* pcm = reinterpret_cast<const std::int16_t*>(data);
                samples.insert(samples.end(), pcm, pcm + frames);
            }
            if (FAILED(capture_->ReleaseBuffer(frames))) {
                return false;
            }
        }
    }

private:
    ComPointer<IAudioClient> client_;
    ComPointer<IAudioCaptureClient> capture_;
};

class WasapiSpeaker final : public AudioSink {
public:
    bool open() {
        return startClient(eRender, client_, __uuidof(IAudioRenderClient),
                           render_.output()) &&
               SUCCEEDED(client_->GetBufferSize(&capacity_));
    }

    bool wanted(std::size_t& count) override {
        UINT32 queued = 0;
        if (FAILED(client_->GetCurrentPadding(&queued))) {
            return false;
        }
        // Keep 20 ms in the device: enough for a late wake-up, little added delay.
        const UINT32 target = (std::min)(capacity_, static_cast<UINT32>(2 * kFrameSamples));
        count = queued < target ? target - queued : 0;
        return true;
    }

    bool write(const std::int16_t* samples, std::size_t count) override {
        BYTE* data = nullptr;
        const auto frames = static_cast<UINT32>(count);
        if (FAILED(render_->GetBuffer(frames, &data))) {
            return false;
        }
        std::memcpy(data, samples, count * sizeof(std::int16_t));
        return SUCCEEDED(render_->ReleaseBuffer(frames, 0));
    }

private:
    ComPointer<IAudioClient> client_;
    ComPointer<IAudioRenderClient> render_;
    UINT32 capacity_ = 0;
};

}  // namespace

std::unique_ptr<AudioSource> openDefaultMicrophone() {
    auto microphone = std::make_unique<WasapiMicrophone>();
    if (!microphone->open()) {
        return nullptr;
    }
    return microphone;
}

std::unique_ptr<AudioSink> openDefaultSpeaker() {
    auto speaker = std::make_unique<WasapiSpeaker>();
    if (!speaker->open()) {
        return nullptr;
    }
    return speaker;
}

#else

std::unique_ptr<AudioSource> openDefaultMicrophone() { return nullptr; }
std::unique_ptr<AudioSink> openDefaultSpeaker() { return nullptr; }

#endif

}  // namespace seconddesk::mic
