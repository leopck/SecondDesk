#include "core/plugin_registry.h"

#include "core/ini.h"

#include <cctype>

namespace seconddesk::core {
namespace {

std::string lowerAscii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (char c : text) {
        result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return result;
}

std::string joinPath(const std::string& dir, const std::string& name) {
    if (dir.empty()) {
        return name;
    }
    const char last = dir.back();
    if (last == '/' || last == '\\') {
        return dir + name;
    }
#ifdef _WIN32
    return dir + "\\" + name;
#else
    return dir + "/" + name;
#endif
}

}  // namespace

std::string_view installRoleToString(InstallRole role) {
    switch (role) {
        case InstallRole::Workstation:
            return "workstation";
        case InstallRole::ClientOnly:
            return "client";
        case InstallRole::HostOnly:
            return "host";
    }
    return "workstation";
}

std::optional<InstallRole> parseInstallRole(std::string_view text) {
    const std::string value = lowerAscii(trimText(text));
    if (value == "workstation" || value == "both" || value == "client+host") {
        return InstallRole::Workstation;
    }
    if (value == "client" || value == "client-only" || value == "clientonly") {
        return InstallRole::ClientOnly;
    }
    if (value == "host" || value == "host-only" || value == "hostonly") {
        return InstallRole::HostOnly;
    }
    return std::nullopt;
}

bool roleIncludesClient(InstallRole role) {
    return role == InstallRole::Workstation || role == InstallRole::ClientOnly;
}

bool roleIncludesHost(InstallRole role) {
    return role == InstallRole::Workstation || role == InstallRole::HostOnly;
}

std::string_view roleScopeToString(RoleScope scope) {
    switch (scope) {
        case RoleScope::Client:
            return "client";
        case RoleScope::Host:
            return "host";
        case RoleScope::Both:
            return "both";
        case RoleScope::ClientOnly:
            return "client-only";
        case RoleScope::HostOnly:
            return "host-only";
    }
    return "both";
}

bool scopeAllowsRole(RoleScope scope, InstallRole role) {
    switch (scope) {
        case RoleScope::Client:
            return roleIncludesClient(role);
        case RoleScope::Host:
            return roleIncludesHost(role);
        case RoleScope::Both:
            return true;
        case RoleScope::ClientOnly:
            return role == InstallRole::ClientOnly;
        case RoleScope::HostOnly:
            return role == InstallRole::HostOnly;
    }
    return false;
}

PluginRegistry::PluginRegistry() {
    plugins_ = {
        PluginTool{
            "webdav-bridge",
            "WebDAV Drive Bridge",
            "SecondDeskWebDav.exe",
            PluginPhase::Phase2,
            RoleScope::Both,
            "Loopback WebDAV drive redirection served over 127.0.0.1 and mounted "
            "with the built-in Windows WebClient redirector.",
            "SecondDeskWebDav.exe --root <host-folder> --port 8090 --token <secret> "
            "--user seconddesk --password <secret> ; net use Z: http://127.0.0.1:8090/ "
            "/user:seconddesk <secret>",
            "User-mode loopback WebDAV only; does not use SMB port 445 and is not a "
            "native kernel filesystem.",
        },
        PluginTool{
            "print-relay",
            "PDF Print Relay",
            "SecondDeskPrintRelay.exe",
            PluginPhase::Phase2,
            RoleScope::Both,
            "Authenticated framed PDF transfer from a host spool directory to the "
            "client's default printer.",
            "Host: SecondDeskPrintRelay.exe --host --spool-dir <dir> --connect <client>:9100 "
            "--token <secret> ; Client: SecondDeskPrintRelay.exe --client --bind 127.0.0.1:9100 "
            "--token <secret> --print",
            "Transfers PDF spool files only; the host must produce PDF print output.",
        },
        PluginTool{
            "mic-bridge",
            "Microphone Bridge",
            "SecondDeskMicBridge.exe",
            PluginPhase::Phase2,
            RoleScope::Both,
            "Low-latency 48 kHz 16-bit PCM microphone transport with a bounded "
            "adaptive jitter buffer and mute control.",
            "Client: SecondDeskMicBridge.exe --client --connect <host>:9200 [--transport udp|tcp] "
            "[--mute] ; Host: SecondDeskMicBridge.exe --host --bind 127.0.0.1:9200 "
            "[--transport udp|tcp]",
            "PCM audio only. On Windows the host renders to a WASAPI playback endpoint; "
            "a virtual audio cable is needed to expose it as a microphone to apps.",
        },
        PluginTool{
            "driver-manager",
            "Signed Driver Add-On Manager",
            "SecondDeskDriverManager.exe",
            PluginPhase::Phase3,
            RoleScope::Both,
            "Verifies SHA-256 digests, enforces role direction, and launches official "
            "third-party driver installers in mere-aggregate form.",
            "SecondDeskDriverManager.exe --mere-aggregate --role <workstation|client|host> "
            "[--select <sudovda|usbipd-win|usbip-win2|winfsp>]",
            "Third-party signed drivers remain separate works under their own licenses "
            "and source offers; they are not bundled or linked into SecondDesk.",
        },
        PluginTool{
            "curtain-mode",
            "Privacy Curtain",
            "SecondDeskCurtain.exe",
            PluginPhase::Phase4,
            RoleScope::Host,
            "Blanks physical monitors with topmost curtain windows and monitor power "
            "off while virtual displays remain capturable; always restores on exit.",
            "SecondDeskCurtain.exe --parent-pid <pid>",
            "Unlocked-session curtain approximation only; NOT Winlogon lock-screen or "
            "independent-session isolation.",
        },
        PluginTool{
            "remoteapp",
            "RemoteApp Window Tracker",
            "SecondDeskRemoteApp.exe",
            PluginPhase::Phase4,
            RoleScope::Host,
            "Experimental window and owned-popup geometry tracker that emits JSON "
            "updates for window-scoped streaming.",
            "SecondDeskRemoteApp.exe [--pid PID | --title SUBSTRING | --window HANDLE]",
            "Experimental geometry tracking only; no RDP RAIL shell integration or "
            "per-window process isolation.",
        },
    };

    drivers_ = {
        DriverAddon{
            "sudovda",
            "SudoVDA / Virtual Display Driver",
            "https://github.com/SudoMaker/SudoVDA",
            "MIT and CC0, with Microsoft sample-driver terms",
            "https://github.com/SudoMaker/SudoVDA",
            RoleScope::Host,
            true,
            false,
            "Signed Windows Indirect Display Driver for host-side virtual monitors.",
        },
        DriverAddon{
            "usbipd-win",
            "usbipd-win USB/IP exporter",
            "https://github.com/dorssel/usbipd-win",
            "GNU General Public License v3.0",
            "https://github.com/dorssel/usbipd-win",
            RoleScope::ClientOnly,
            true,
            false,
            "Client-role exporter for USB devices attached to the client machine.",
        },
        DriverAddon{
            "usbip-win2",
            "usbip-win2 USB/IP VHCI importer",
            "https://github.com/vadimgrn/usbip-win2",
            "BSD 2-Clause License",
            "https://github.com/vadimgrn/usbip-win2",
            RoleScope::HostOnly,
            true,
            false,
            "Host-role VHCI driver that imports devices exported by a USB/IP server.",
        },
        DriverAddon{
            "winfsp",
            "WinFsp",
            "https://github.com/winfsp/winfsp",
            "GPLv3 with a FOSS special exception; commercial licensing available",
            "https://github.com/winfsp/winfsp",
            RoleScope::Client,
            true,
            false,
            "Optional client-side native filesystem and drive-letter backend.",
        },
    };
}

const PluginTool* PluginRegistry::findPlugin(std::string_view id) const {
    for (const PluginTool& tool : plugins_) {
        if (tool.id == id) {
            return &tool;
        }
    }
    return nullptr;
}

const DriverAddon* PluginRegistry::findDriver(std::string_view id) const {
    for (const DriverAddon& driver : drivers_) {
        if (driver.id == id) {
            return &driver;
        }
    }
    return nullptr;
}

std::vector<const PluginTool*> PluginRegistry::pluginsForRole(InstallRole role) const {
    std::vector<const PluginTool*> result;
    for (const PluginTool& tool : plugins_) {
        if (scopeAllowsRole(tool.scope, role)) {
            result.push_back(&tool);
        }
    }
    return result;
}

std::vector<const DriverAddon*> PluginRegistry::driversForRole(InstallRole role) const {
    std::vector<const DriverAddon*> result;
    for (const DriverAddon& driver : drivers_) {
        if (scopeAllowsRole(driver.scope, role)) {
            result.push_back(&driver);
        }
    }
    return result;
}

bool PluginRegistry::driverAllowedOnRole(std::string_view driverId, InstallRole role) const {
    const DriverAddon* driver = findDriver(driverId);
    return driver != nullptr && scopeAllowsRole(driver->scope, role);
}

bool PluginRegistry::buildDriverManagerArguments(InstallRole role,
                                                 const std::vector<std::string>& selectedDriverIds,
                                                 std::vector<std::string>& outArgs,
                                                 std::string* error) const {
    outArgs.clear();
    if (selectedDriverIds.size() > 1) {
        if (error != nullptr) {
            *error = "SecondDeskDriverManager accepts only one --select per invocation";
        }
        return false;
    }
    outArgs.emplace_back("--mere-aggregate");
    outArgs.emplace_back("--role");
    outArgs.emplace_back(std::string(installRoleToString(role)));
    for (const std::string& id : selectedDriverIds) {
        const DriverAddon* driver = findDriver(id);
        if (driver == nullptr) {
            if (error != nullptr) {
                *error = "unknown driver add-on '" + id + "'";
            }
            outArgs.clear();
            return false;
        }
        if (!scopeAllowsRole(driver->scope, role)) {
            if (error != nullptr) {
                *error = "driver add-on '" + id + "' is not allowed on role '" +
                         std::string(installRoleToString(role)) + "' (requires " +
                         std::string(roleScopeToString(driver->scope)) + " role)";
            }
            outArgs.clear();
            return false;
        }
        outArgs.emplace_back("--select");
        outArgs.push_back(id);
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::string PluginRegistry::driverManagerCommandLine(InstallRole role,
                                                     const std::vector<std::string>& selectedDriverIds) const {
    std::vector<std::string> args;
    std::string ignoredError;
    if (!buildDriverManagerArguments(role, selectedDriverIds, args, &ignoredError)) {
        return {};
    }
    std::string command;
    for (const std::string& arg : args) {
        if (!command.empty()) {
            command.push_back(' ');
        }
        const bool needsQuotes = arg.find(' ') != std::string::npos || arg.find('"') != std::string::npos;
        if (needsQuotes) {
            command.push_back('"');
            command += arg;
            command.push_back('"');
        } else {
            command += arg;
        }
    }
    return command;
}

bool PluginRegistry::isToolAvailable(const PluginTool& tool,
                                     const std::string& toolsDir,
                                     const std::function<bool(const std::string&)>& fileExists) {
    if (!fileExists) {
        return false;
    }
    return fileExists(joinPath(toolsDir, tool.executable));
}

}  // namespace seconddesk::core
