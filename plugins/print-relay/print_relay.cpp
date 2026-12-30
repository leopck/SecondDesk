#include "print_relay.h"

#include "sha256.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <shellapi.h>
#else
using SOCKET = int;
constexpr int INVALID_SOCKET = -1;
#include <arpa/inet.h>
#include <cerrno>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace seconddesk::printrelay {
namespace {

constexpr std::array<std::uint8_t, 8> kMagic = {'S', 'D', 'P', 'D', 'F', '0', '1', 0};
constexpr std::size_t kMaximumTokenBytes = 4096;
constexpr int kAnswerTimeoutSeconds = 60;
constexpr std::chrono::seconds kRetryDelay{5};

std::string socketError() {
#ifdef _WIN32
    return "Winsock error " + std::to_string(WSAGetLastError());
#else
    return std::strerror(errno);
#endif
}

bool receiveAll(SocketHandle socket, std::uint8_t* data, std::size_t size) {
    while (size != 0) {
#ifdef _WIN32
        const int chunk = static_cast<int>(std::min<std::size_t>(size, 1024 * 1024));
        const int count = recv(static_cast<SOCKET>(socket),
                               reinterpret_cast<char*>(data), chunk, 0);
#else
        const ssize_t count = recv(static_cast<int>(socket), data, size, 0);
#endif
        if (count <= 0) {
            return false;
        }
        data += count;
        size -= static_cast<std::size_t>(count);
    }
    return true;
}

void setReceiveTimeout(SocketHandle socket, int seconds) {
#ifdef _WIN32
    const DWORD timeout = static_cast<DWORD>(seconds) * 1000;
    setsockopt(static_cast<SOCKET>(socket), SOL_SOCKET, SO_RCVTIMEO,
               reinterpret_cast<const char*>(&timeout), sizeof(timeout));
#else
    const timeval timeout{seconds, 0};
    setsockopt(static_cast<int>(socket), SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif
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

std::uint32_t get32(const std::uint8_t* input) {
    return (static_cast<std::uint32_t>(input[0]) << 24U) |
           (static_cast<std::uint32_t>(input[1]) << 16U) |
           (static_cast<std::uint32_t>(input[2]) << 8U) |
           static_cast<std::uint32_t>(input[3]);
}

std::uint64_t get64(const std::uint8_t* input) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) {
        value = (value << 8U) | input[i];
    }
    return value;
}

} // namespace

std::vector<std::uint8_t> encodePdfFrame(
    const std::string& token, const std::vector<std::uint8_t>& pdf,
    const std::array<std::uint8_t, 32>& digest) {
    std::vector<std::uint8_t> frame;
    frame.reserve(kProtocolHeaderBytes + token.size() + pdf.size());
    frame.insert(frame.end(), kMagic.begin(), kMagic.end());
    put32(frame, static_cast<std::uint32_t>(token.size()));
    put64(frame, static_cast<std::uint64_t>(pdf.size()));
    frame.insert(frame.end(), digest.begin(), digest.end());
    frame.insert(frame.end(), token.begin(), token.end());
    frame.insert(frame.end(), pdf.begin(), pdf.end());
    return frame;
}

SocketHandle connectRelay(const std::string& host, std::uint16_t port,
                          std::string& error) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* addresses = nullptr;
    const std::string service = std::to_string(port);
    if (getaddrinfo(host.c_str(), service.c_str(), &hints, &addresses) != 0) {
        error = "Cannot resolve the print receiver address";
        return kInvalidSocket;
    }
    SocketHandle result = kInvalidSocket;
    for (addrinfo* current = addresses; current != nullptr; current = current->ai_next) {
        const SOCKET socketHandle = socket(current->ai_family, current->ai_socktype,
                                           current->ai_protocol);
        if (socketHandle == INVALID_SOCKET) {
            continue;
        }
        if (connect(socketHandle, current->ai_addr,
#ifdef _WIN32
                    static_cast<int>(current->ai_addrlen)
#else
                    current->ai_addrlen
#endif
                    ) == 0) {
            result = static_cast<SocketHandle>(socketHandle);
            break;
        }
        closeRelaySocket(static_cast<SocketHandle>(socketHandle));
    }
    freeaddrinfo(addresses);
    if (result == kInvalidSocket) {
        error = socketError();
    }
    return result;
}

bool sendAll(SocketHandle socket, const void* data, std::size_t size,
             std::string& error) {
    const char* bytes = static_cast<const char*>(data);
    while (size != 0) {
#ifdef _WIN32
        const int chunk = static_cast<int>(std::min<std::size_t>(size, 1024 * 1024));
        const int count = send(static_cast<SOCKET>(socket), bytes, chunk, 0);
#else
        const ssize_t count = send(static_cast<int>(socket), bytes, size, MSG_NOSIGNAL);
#endif
        if (count <= 0) {
            error = socketError();
            return false;
        }
        bytes += count;
        size -= static_cast<std::size_t>(count);
    }
    return true;
}

void closeRelaySocket(SocketHandle socket) {
    if (socket == kInvalidSocket) {
        return;
    }
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(socket));
#else
    close(static_cast<int>(socket));
#endif
}

bool sendPdf(SocketHandle socket, const std::string& token,
             const std::vector<std::uint8_t>& pdf, std::string& error) {
    if (token.empty() || token.size() > kMaximumTokenBytes) {
        error = "The print relay token is empty or too long";
        return false;
    }
    if (pdf.size() < 5 || std::memcmp(pdf.data(), "%PDF-", 5) != 0) {
        error = "The spool file has no PDF header";
        return false;
    }
    if (pdf.size() > kMaximumPdfBytes) {
        error = "The PDF exceeds the 64 MiB limit";
        return false;
    }
    const auto frame = encodePdfFrame(token, pdf, sha256(pdf));
    return sendAll(socket, frame.data(), frame.size(), error);
}

bool sendPdfFile(const std::string& host, std::uint16_t port,
                 const std::string& token, const std::filesystem::path& file,
                 std::string& error) {
    error.clear();
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(file, ec);
    if (ec || size > kMaximumPdfBytes) {
        error = "The spool file is unreadable or exceeds the 64 MiB limit";
        return false;
    }
    std::ifstream input(file, std::ios::binary);
    std::vector<std::uint8_t> pdf(static_cast<std::size_t>(size));
    if (!input.read(reinterpret_cast<char*>(pdf.data()),
                    static_cast<std::streamsize>(pdf.size()))) {
        error = "Cannot read the complete spool file";
        return false;
    }
#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        error = "WSAStartup failed";
        return false;
    }
#endif
    bool received = false;
    const SocketHandle socket = connectRelay(host, port, error);
    if (socket == kInvalidSocket) {
        error = "Cannot connect to the print receiver: " + error;
    } else {
        if (sendPdf(socket, token, pdf, error)) {
            // Only the receiver knows whether the job was accepted.
            setReceiveTimeout(socket, kAnswerTimeoutSeconds);
            std::uint8_t answer = 0;
            if (!receiveAll(socket, &answer, 1)) {
                error = "The other PC did not confirm the print job";
            } else if (answer != static_cast<std::uint8_t>(ReceiveStatus::Received)) {
                error = std::string("The other PC refused the print job: ") +
                        receiveStatusName(static_cast<ReceiveStatus>(answer));
            } else {
                received = true;
            }
        }
        closeRelaySocket(socket);
    }
#ifdef _WIN32
    WSACleanup();
#endif
    return received;
}

const char* receiveStatusName(ReceiveStatus status) {
    switch (status) {
    case ReceiveStatus::None: return "none";
    case ReceiveStatus::Received: return "received";
    case ReceiveStatus::IoError: return "I/O error";
    case ReceiveStatus::BadMagic: return "bad magic";
    case ReceiveStatus::BadToken: return "bad token";
    case ReceiveStatus::TokenTooLong: return "token too long";
    case ReceiveStatus::TooLarge: return "PDF too large";
    case ReceiveStatus::NotPdf: return "not PDF";
    case ReceiveStatus::DigestMismatch: return "digest mismatch";
    case ReceiveStatus::SaveFailed: return "save failed";
    case ReceiveStatus::PrintFailed: return "print failed";
    }
    return "unknown";
}

PrintReceiver::PrintReceiver(PrintReceiverConfig config) : config_(std::move(config)) {}
PrintReceiver::~PrintReceiver() { stop(); }

bool PrintReceiver::start(std::string& error) {
    if (thread_.joinable()) {
        error = "The print receiver is already running";
        return false;
    }
    if (config_.token.empty() || config_.token.size() > kMaximumTokenBytes) {
        error = "Configure a token of 1 to 4096 bytes";
        return false;
    }
    if (config_.outputDirectory.empty()) {
        config_.outputDirectory = std::filesystem::temp_directory_path();
    }
    std::error_code ec;
    std::filesystem::create_directories(config_.outputDirectory, ec);
    if (ec || !std::filesystem::is_directory(config_.outputDirectory)) {
        error = "Cannot create the print output directory";
        return false;
    }
#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        error = "WSAStartup failed";
        return false;
    }
#endif
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    hints.ai_flags = AI_PASSIVE;
    addrinfo* address = nullptr;
    if (getaddrinfo(config_.bindAddress.c_str(), std::to_string(config_.port).c_str(),
                    &hints, &address) != 0 || address == nullptr) {
        error = "Cannot resolve the print bind address";
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }
    const SOCKET listener = socket(address->ai_family, address->ai_socktype,
                                   address->ai_protocol);
    if (listener == INVALID_SOCKET || bind(listener, address->ai_addr,
#ifdef _WIN32
            static_cast<int>(address->ai_addrlen)
#else
            address->ai_addrlen
#endif
            ) != 0 || listen(listener, 8) != 0) {
        error = socketError();
        if (listener != INVALID_SOCKET) {
            closeRelaySocket(static_cast<SocketHandle>(listener));
        }
        freeaddrinfo(address);
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }
    freeaddrinfo(address);
    listener_ = static_cast<SocketHandle>(listener);
    sockaddr_in bound{};
#ifdef _WIN32
    int boundSize = sizeof(bound);
#else
    socklen_t boundSize = sizeof(bound);
#endif
    if (getsockname(listener, reinterpret_cast<sockaddr*>(&bound), &boundSize) != 0) {
        error = socketError();
        stop();
        return false;
    }
    boundPort_ = ntohs(bound.sin_port);
    stopping_ = false;
    thread_ = std::thread(&PrintReceiver::acceptLoop, this);
    error.clear();
    return true;
}

void PrintReceiver::stop() {
    stopping_ = true;
    const SocketHandle listener = listener_.exchange(kInvalidSocket);
    if (listener != kInvalidSocket) {
#ifdef _WIN32
        shutdown(static_cast<SOCKET>(listener), SD_BOTH);
#else
        shutdown(static_cast<int>(listener), SHUT_RDWR);
#endif
        closeRelaySocket(listener);
    }
    if (thread_.joinable()) {
        thread_.join();
    }
#ifdef _WIN32
    if (boundPort_ != 0) {
        WSACleanup();
        boundPort_ = 0;
    }
#endif
}

std::uint16_t PrintReceiver::port() const { return boundPort_; }

std::size_t PrintReceiver::processedCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return processedCount_;
}

ReceiveStatus PrintReceiver::lastStatus() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lastStatus_;
}

std::string PrintReceiver::lastError() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lastError_;
}

bool PrintReceiver::waitForProcessed(std::size_t count,
                                     std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex_);
    return condition_.wait_for(lock, timeout, [&] { return processedCount_ >= count; });
}

void PrintReceiver::setResult(ReceiveStatus status, const std::string& error) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        lastStatus_ = status;
        lastError_ = error;
        ++processedCount_;
    }
    condition_.notify_all();
}

void PrintReceiver::acceptLoop() {
    while (!stopping_) {
        const SOCKET client = accept(static_cast<SOCKET>(listener_), nullptr, nullptr);
        if (client == INVALID_SOCKET) {
            break;
        }
        const SocketHandle socket = static_cast<SocketHandle>(client);
        // One silent sender must not block later print jobs.
        setReceiveTimeout(socket, kAnswerTimeoutSeconds);
        std::string error;
        const ReceiveStatus status = receiveJob(socket, error);
        const auto answer = static_cast<std::uint8_t>(status);
        std::string ignored;
        sendAll(socket, &answer, 1, ignored);
        closeRelaySocket(socket);
        if (!stopping_) {
            if (status != ReceiveStatus::Received) {
                std::cerr << "Print job failed: " << error << '\n';
            }
            setResult(status, error);
        }
    }
}

ReceiveStatus PrintReceiver::receiveJob(SocketHandle socket, std::string& error) {
    std::array<std::uint8_t, kProtocolHeaderBytes> header{};
    if (!receiveAll(socket, header.data(), header.size())) {
        error = "Incomplete frame header";
        return ReceiveStatus::IoError;
    }
    if (!std::equal(kMagic.begin(), kMagic.end(), header.begin())) {
        error = "The PDF frame magic does not match";
        return ReceiveStatus::BadMagic;
    }
    const std::uint32_t tokenSize = get32(header.data() + 8);
    const std::uint64_t pdfSize = get64(header.data() + 12);
    if (tokenSize == 0 || tokenSize > kMaximumTokenBytes) {
        error = "The token length is invalid";
        return ReceiveStatus::TokenTooLong;
    }
    if (pdfSize > kMaximumPdfBytes || pdfSize > SIZE_MAX) {
        error = "The PDF exceeds the 64 MiB limit";
        return ReceiveStatus::TooLarge;
    }
    std::string token(tokenSize, '\0');
    std::vector<std::uint8_t> pdf(static_cast<std::size_t>(pdfSize));
    if (!receiveAll(socket, reinterpret_cast<std::uint8_t*>(token.data()), token.size()) ||
        !receiveAll(socket, pdf.data(), pdf.size())) {
        error = "Incomplete token or PDF payload";
        return ReceiveStatus::IoError;
    }
    if (!constantTimeEqual(token, config_.token)) {
        error = "The printer code is wrong";
        return ReceiveStatus::BadToken;
    }
    if (pdf.size() < 5 || std::memcmp(pdf.data(), "%PDF-", 5) != 0) {
        error = "The payload has no PDF header";
        return ReceiveStatus::NotPdf;
    }
    Sha256Digest expected{};
    std::copy_n(header.begin() + 20, expected.size(), expected.begin());
    const Sha256Digest actual = sha256(pdf);
    if (!constantTimeEqual(expected.data(), actual.data(), expected.size())) {
        error = "The PDF SHA-256 does not match";
        return ReceiveStatus::DigestMismatch;
    }

    ++fileCounter_;
    const std::filesystem::path output = config_.outputDirectory /
        ("SecondDesk-" + std::to_string(std::chrono::steady_clock::now()
            .time_since_epoch().count()) + "-" + std::to_string(fileCounter_) + ".pdf");
    std::ofstream file(output, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(pdf.data()),
               static_cast<std::streamsize>(pdf.size()));
    file.close();
    if (!file) {
        error = "Cannot save the received PDF";
        return ReceiveStatus::SaveFailed;
    }
    if (config_.printToPrinter) {
#ifdef _WIN32
        const HINSTANCE printResult = ShellExecuteW(nullptr, L"print", output.c_str(),
            nullptr, output.parent_path().c_str(), SW_HIDE);
        if (reinterpret_cast<std::intptr_t>(printResult) <= 32) {
            // The other PC keeps the document and tries again.
            std::error_code ignored;
            std::filesystem::remove(output, ignored);
            error = "No program on this PC can print PDF files";
            return ReceiveStatus::PrintFailed;
        }
#else
        error = "Printing is available only on Windows";
        return ReceiveStatus::PrintFailed;
#endif
    }
    return ReceiveStatus::Received;
}

int runSpoolWatcher(const std::filesystem::path& spoolDirectory,
                    const std::string& host, std::uint16_t port,
                    const std::string& token, const std::atomic<bool>& stop) {
    struct State {
        std::uintmax_t size = 0;
        std::filesystem::file_time_type modified;
        unsigned stablePasses = 0;
        std::chrono::steady_clock::time_point retryAt{};
        std::string lastError;
    };
    std::map<std::filesystem::path, State> states;
    std::error_code ec;
    std::filesystem::create_directories(spoolDirectory, ec);
    if (ec) {
        std::cerr << "Cannot create the spool directory\n";
        return 1;
    }
    while (!stop) {
        for (std::filesystem::directory_iterator item(spoolDirectory, ec), end;
             !ec && item != end; item.increment(ec)) {
            // string() throws on Windows for names outside the system code page.
            std::string extension = item->path().extension().u8string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!item->is_regular_file(ec) || extension != ".pdf") {
                continue;
            }
            State next;
            next.size = item->file_size(ec);
            if (ec) {
                ec.clear();
                continue;
            }
            next.modified = item->last_write_time(ec);
            if (ec) {
                ec.clear();
                continue;
            }
            auto previous = states.find(item->path());
            if (previous != states.end() && previous->second.size == next.size &&
                previous->second.modified == next.modified) {
                next = previous->second;
                ++next.stablePasses;
            }
            states[item->path()] = next;
            if (next.stablePasses < 1 || std::chrono::steady_clock::now() < next.retryAt) {
                continue;
            }
            std::string error;
            if (sendPdfFile(host, port, token, item->path(), error)) {
                std::cout << "Printed " << item->path().filename().u8string() << '\n'
                          << std::flush;
                std::filesystem::remove(item->path(), ec);
                states.erase(item->path());
                if (ec) {
                    std::cerr << "Sent but could not remove " << item->path() << '\n';
                    ec.clear();
                }
            } else {
                // Keep the document and try again, for example after a reconnect.
                State& state = states[item->path()];
                state.retryAt = std::chrono::steady_clock::now() + kRetryDelay;
                if (state.lastError != error) {
                    std::cerr << item->path().filename().u8string() << ": " << error << '\n';
                    state.lastError = error;
                }
            }
        }
        if (ec) {
            std::cerr << "Cannot read the spool directory\n";
            ec.clear();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    return 0;
}

} // namespace seconddesk::printrelay
