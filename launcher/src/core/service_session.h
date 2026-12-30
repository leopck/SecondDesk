#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace seconddesk::core {

enum class ProductivityService {
    Drive = 0,
    Print = 1,
    Mic = 2,
    Count = 3,
};

enum class ServiceRuntimeState {
    Disabled,
    Starting,
    Ready,
    Unavailable,
};

struct ServiceStatusEntry {
    ProductivityService service = ProductivityService::Drive;
    ServiceRuntimeState state = ServiceRuntimeState::Disabled;
    std::string reason;
};

struct ParsedServiceLine {
    ProductivityService service = ProductivityService::Drive;
    bool ready = false;
    std::string reason;
};

std::string_view productivityServiceDisplayName(ProductivityService service);
std::string_view productivityServiceWireName(ProductivityService service);

// Parses one client stdout status line:
//   PRODUCTIVITY_SERVICE <drive|print|mic> <ready|unavailable> [reason]
bool parseProductivityServiceLine(std::string_view line, ParsedServiceLine& out);

// Turns low-level client reasons into plain-language text for the window.
std::string plainServiceReason(ProductivityService service, std::string_view rawReason);

// Tracks live state of Shared folder, Printer, and Microphone during a session.
class ServiceSessionTracker {
public:
    ServiceSessionTracker();

    void beginSession(bool driveEnabled, bool printEnabled, bool micEnabled);
    void endSession();
    bool active() const { return active_; }

    bool markHelperFailed(ProductivityService service, std::string_view reason);
    bool applyClientLine(std::string_view line);

    const ServiceStatusEntry& status(ProductivityService service) const;
    std::string plainSummary(ProductivityService service) const;

private:
    static std::size_t indexOf(ProductivityService service);
    bool active_ = false;
    std::array<ServiceStatusEntry, static_cast<std::size_t>(ProductivityService::Count)> entries_{};
};

// Command for the remote PC to mount the client's shared folder over the
// encrypted bulk tunnel (clipboard sync carries it over).
std::string buildRemoteShareMountCommand(std::string_view token,
                                         std::uint16_t hostDrivePort = 8090,
                                         char driveLetter = 'Z',
                                         std::string_view username = "seconddesk");

// Formats a 4-digit pairing PIN ("0000".."9999") from random bits.
std::string formatPairingPin(std::uint32_t randomValue);

// Formats random bytes as lowercase hex.
std::string formatHexToken(const std::uint8_t* bytes, std::size_t size);

// Helper process argv builders. Secrets are passed on stdin, never in argv.
std::vector<std::string> buildWebDavClientHelperArgs(std::string_view rootDir,
                                                     std::uint16_t port,
                                                     std::string_view username = "seconddesk");
std::vector<std::string> buildPrintClientHelperArgs(std::uint16_t port,
                                                    std::string_view outputDir,
                                                    bool sendToPrinter = true);
std::vector<std::string> buildMicClientHelperArgs(std::uint16_t port);
std::vector<std::string> buildPrintHostHelperArgs(std::string_view spoolDir,
                                                  std::uint16_t hostPrintPort = 9100);
std::vector<std::string> buildMicHostHelperArgs(std::uint16_t hostMicPort = 9200);

}  // namespace seconddesk::core
