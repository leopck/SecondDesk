#include "core/service_session.h"

#include "core/ini.h"

#include <cctype>
#include <cstdio>

namespace seconddesk::core {
namespace {

std::string lowerAscii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool parseServiceName(std::string_view token, ProductivityService& out) {
    if (token == "drive") {
        out = ProductivityService::Drive;
        return true;
    }
    if (token == "print") {
        out = ProductivityService::Print;
        return true;
    }
    if (token == "mic") {
        out = ProductivityService::Mic;
        return true;
    }
    return false;
}

}  // namespace

std::string_view productivityServiceDisplayName(ProductivityService service) {
    switch (service) {
        case ProductivityService::Drive:
            return "Shared folder";
        case ProductivityService::Print:
            return "Printer";
        case ProductivityService::Mic:
            return "Microphone";
        case ProductivityService::Count:
            break;
    }
    return "Service";
}

std::string_view productivityServiceWireName(ProductivityService service) {
    switch (service) {
        case ProductivityService::Drive:
            return "drive";
        case ProductivityService::Print:
            return "print";
        case ProductivityService::Mic:
            return "mic";
        case ProductivityService::Count:
            break;
    }
    return "";
}

bool parseProductivityServiceLine(std::string_view line, ParsedServiceLine& out) {
    const std::string trimmed = trimText(line);
    constexpr std::string_view kPrefix = "PRODUCTIVITY_SERVICE ";
    if (trimmed.rfind(kPrefix, 0) != 0) {
        return false;
    }
    std::string_view rest = std::string_view(trimmed).substr(kPrefix.size());
    while (!rest.empty() && rest.front() == ' ') {
        rest.remove_prefix(1);
    }
    const std::size_t firstSpace = rest.find(' ');
    if (firstSpace == std::string_view::npos) {
        return false;
    }
    const std::string_view nameToken = rest.substr(0, firstSpace);
    ProductivityService service = ProductivityService::Drive;
    if (!parseServiceName(nameToken, service)) {
        return false;
    }
    rest.remove_prefix(firstSpace);
    while (!rest.empty() && rest.front() == ' ') {
        rest.remove_prefix(1);
    }
    const std::size_t secondSpace = rest.find(' ');
    const std::string_view stateToken = secondSpace == std::string_view::npos ? rest : rest.substr(0, secondSpace);
    std::string reason;
    if (secondSpace != std::string_view::npos) {
        reason = trimText(rest.substr(secondSpace + 1));
    }
    if (stateToken == "ready") {
        out.service = service;
        out.ready = true;
        out.reason = reason;
        return true;
    }
    if (stateToken == "unavailable") {
        out.service = service;
        out.ready = false;
        out.reason = reason;
        return true;
    }
    return false;
}

std::string plainServiceReason(ProductivityService, std::string_view rawReason) {
    const std::string lower = lowerAscii(trimText(rawReason));
    if (lower.empty()) {
        return "Not available on the other PC.";
    }
    if (lower.find("host-disabled") != std::string::npos ||
        lower.find("host disabled") != std::string::npos ||
        lower.find("rejected") != std::string::npos ||
        lower.find("disabled") != std::string::npos) {
        return "The other PC does not allow this. Run the SecondDesk setup there and turn on sharing.";
    }
    if (lower.find("host unsupported") != std::string::npos ||
        lower.find("host-unsupported") != std::string::npos) {
        return "The other PC needs a newer version of SecondDesk.";
    }
    if (lower.find("port busy") != std::string::npos ||
        lower.find("port-busy") != std::string::npos) {
        return "Another program on this PC is already using that port.";
    }
    if (lower.find("connection lost") != std::string::npos ||
        lower.find("connection-lost") != std::string::npos) {
        return "Connection was interrupted; retrying automatically.";
    }
    return trimText(rawReason);
}

ServiceSessionTracker::ServiceSessionTracker() {
    endSession();
}

std::size_t ServiceSessionTracker::indexOf(ProductivityService service) {
    return static_cast<std::size_t>(service);
}

void ServiceSessionTracker::beginSession(bool driveEnabled, bool printEnabled, bool micEnabled) {
    active_ = true;
    const bool enabled[3] = {driveEnabled, printEnabled, micEnabled};
    for (std::size_t i = 0; i < 3; ++i) {
        entries_[i].service = static_cast<ProductivityService>(i);
        entries_[i].state = enabled[i] ? ServiceRuntimeState::Starting : ServiceRuntimeState::Disabled;
        entries_[i].reason.clear();
    }
}

void ServiceSessionTracker::endSession() {
    active_ = false;
    for (std::size_t i = 0; i < 3; ++i) {
        entries_[i].service = static_cast<ProductivityService>(i);
        entries_[i].state = ServiceRuntimeState::Disabled;
        entries_[i].reason.clear();
    }
}

bool ServiceSessionTracker::markHelperFailed(ProductivityService service, std::string_view reason) {
    if (service == ProductivityService::Count) {
        return false;
    }
    ServiceStatusEntry& entry = entries_[indexOf(service)];
    entry.state = ServiceRuntimeState::Unavailable;
    entry.reason = trimText(reason);
    if (entry.reason.empty()) {
        entry.reason = "Could not start the local helper.";
    }
    return true;
}

bool ServiceSessionTracker::applyClientLine(std::string_view line) {
    ParsedServiceLine parsed;
    if (!parseProductivityServiceLine(line, parsed)) {
        return false;
    }
    ServiceStatusEntry& entry = entries_[indexOf(parsed.service)];
    if (entry.state == ServiceRuntimeState::Disabled) {
        return true;
    }
    if (parsed.ready) {
        entry.state = ServiceRuntimeState::Ready;
        entry.reason.clear();
    } else {
        entry.state = ServiceRuntimeState::Unavailable;
        entry.reason = plainServiceReason(parsed.service, parsed.reason);
    }
    return true;
}

const ServiceStatusEntry& ServiceSessionTracker::status(ProductivityService service) const {
    return entries_[indexOf(service)];
}

std::string ServiceSessionTracker::plainSummary(ProductivityService service) const {
    const ServiceStatusEntry& entry = status(service);
    const std::string name(productivityServiceDisplayName(service));
    switch (entry.state) {
        case ServiceRuntimeState::Disabled:
            return name + ": Off";
        case ServiceRuntimeState::Starting:
            return name + ": Starting...";
        case ServiceRuntimeState::Ready:
            return name + ": Ready";
        case ServiceRuntimeState::Unavailable:
            return entry.reason.empty() ? (name + ": Not ready") : (name + ": " + entry.reason);
    }
    return name;
}

std::string buildRemoteShareMountCommand(std::string_view token,
                                         std::uint16_t hostDrivePort,
                                         char driveLetter,
                                         std::string_view username) {
    if (hostDrivePort == 0) {
        hostDrivePort = 8090;
    }
    const char letter = std::isalpha(static_cast<unsigned char>(driveLetter)) != 0
                            ? static_cast<char>(std::toupper(static_cast<unsigned char>(driveLetter)))
                            : 'Z';
    const std::string user = username.empty() ? std::string("seconddesk") : std::string(username);
    std::string cmd = "net use ";
    cmd.push_back(letter);
    cmd += ": http://127.0.0.1:" + std::to_string(hostDrivePort) + "/share /user:" + user;
    if (!token.empty()) {
        cmd.push_back(' ');
        cmd.append(token.data(), token.size());
    }
    return cmd;
}

std::string formatPairingPin(std::uint32_t randomValue) {
    char buf[8] = {};
    std::snprintf(buf, sizeof(buf), "%04u", static_cast<unsigned>(randomValue % 10000U));
    return std::string(buf);
}

std::string formatHexToken(const std::uint8_t* bytes, std::size_t size) {
    static constexpr char kHex[] = "0123456789abcdef";
    if (bytes == nullptr || size == 0) {
        return {};
    }
    std::string out;
    out.reserve(size * 2);
    for (std::size_t i = 0; i < size; ++i) {
        out.push_back(kHex[(bytes[i] >> 4U) & 0x0FU]);
        out.push_back(kHex[bytes[i] & 0x0FU]);
    }
    return out;
}

std::vector<std::string> buildWebDavClientHelperArgs(std::string_view rootDir,
                                                     std::uint16_t port,
                                                     std::string_view username) {
    const std::string user = username.empty() ? std::string("seconddesk") : std::string(username);
    return {
        "--root",
        std::string(rootDir),
        "--user",
        user,
        "--password-stdin",
        "--port",
        std::to_string(port),
    };
}

std::vector<std::string> buildPrintClientHelperArgs(std::uint16_t port,
                                                    std::string_view outputDir,
                                                    bool sendToPrinter) {
    std::vector<std::string> args = {
        "--client",
        "--bind",
        "127.0.0.1:" + std::to_string(port),
        "--token-stdin",
    };
    if (!outputDir.empty()) {
        args.emplace_back("--output-dir");
        args.emplace_back(outputDir);
    }
    if (sendToPrinter) {
        args.emplace_back("--print");
    }
    return args;
}

std::vector<std::string> buildMicClientHelperArgs(std::uint16_t port) {
    return {
        "--client",
        "--connect",
        "127.0.0.1:" + std::to_string(port),
        "--transport",
        "tcp",
        "--wait",
    };
}

std::vector<std::string> buildPrintHostHelperArgs(std::string_view spoolDir, std::uint16_t hostPrintPort) {
    if (hostPrintPort == 0) {
        hostPrintPort = 9100;
    }
    return {
        "--host",
        "--spool-dir",
        std::string(spoolDir),
        "--connect",
        "127.0.0.1:" + std::to_string(hostPrintPort),
        "--token-stdin",
    };
}

std::vector<std::string> buildMicHostHelperArgs(std::uint16_t hostMicPort) {
    if (hostMicPort == 0) {
        hostMicPort = 9200;
    }
    return {
        "--host",
        "--bind",
        "127.0.0.1:" + std::to_string(hostMicPort),
        "--transport",
        "tcp",
    };
}

}  // namespace seconddesk::core
