#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace seconddesk::printrelay {

using SocketHandle = std::uintptr_t;
constexpr SocketHandle kInvalidSocket = static_cast<SocketHandle>(-1);
constexpr std::uint64_t kMaximumPdfBytes = 64U * 1024U * 1024U;
constexpr std::size_t kProtocolHeaderBytes = 52;

std::vector<std::uint8_t> encodePdfFrame(const std::string& token,
                                         const std::vector<std::uint8_t>& pdf,
                                         const std::array<std::uint8_t, 32>& digest);
SocketHandle connectRelay(const std::string& host, std::uint16_t port,
                          std::string& error);
bool sendAll(SocketHandle socket, const void* data, std::size_t size,
             std::string& error);
void closeRelaySocket(SocketHandle socket);
bool sendPdf(SocketHandle socket, const std::string& token,
             const std::vector<std::uint8_t>& pdf, std::string& error);
bool sendPdfFile(const std::string& host, std::uint16_t port,
                 const std::string& token, const std::filesystem::path& file,
                 std::string& error);

enum class ReceiveStatus {
    None,
    Received,
    IoError,
    BadMagic,
    BadToken,
    TokenTooLong,
    TooLarge,
    NotPdf,
    DigestMismatch,
    SaveFailed,
    PrintFailed
};

const char* receiveStatusName(ReceiveStatus status);

struct PrintReceiverConfig {
    std::string bindAddress = "127.0.0.1";
    std::uint16_t port = 0;
    std::string token;
    std::filesystem::path outputDirectory;
    bool printToPrinter = false;
};

class PrintReceiver {
public:
    explicit PrintReceiver(PrintReceiverConfig config);
    ~PrintReceiver();
    PrintReceiver(const PrintReceiver&) = delete;
    PrintReceiver& operator=(const PrintReceiver&) = delete;

    bool start(std::string& error);
    void stop();
    std::uint16_t port() const;
    std::size_t processedCount() const;
    ReceiveStatus lastStatus() const;
    std::string lastError() const;
    bool waitForProcessed(std::size_t count, std::chrono::milliseconds timeout);

private:
    void acceptLoop();
    ReceiveStatus receiveJob(SocketHandle socket, std::string& error);
    void setResult(ReceiveStatus status, const std::string& error = {});

    PrintReceiverConfig config_;
    std::atomic<bool> stopping_{false};
    std::atomic<SocketHandle> listener_{kInvalidSocket};
    std::uint16_t boundPort_ = 0;
    std::thread thread_;
    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::size_t processedCount_ = 0;
    ReceiveStatus lastStatus_ = ReceiveStatus::None;
    std::string lastError_;
    std::uint64_t fileCounter_ = 0;
};

// Sends each finished PDF in the folder until stop is set, and deletes it only after
// the other PC confirmed it.
int runSpoolWatcher(const std::filesystem::path& spoolDirectory,
                    const std::string& host, std::uint16_t port,
                    const std::string& token, const std::atomic<bool>& stop);

} // namespace seconddesk::printrelay
