#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace seconddesk::core {

enum class InstallRole {
    Workstation,
    ClientOnly,
    HostOnly,
};

std::string_view installRoleToString(InstallRole role);
std::optional<InstallRole> parseInstallRole(std::string_view text);
bool roleIncludesClient(InstallRole role);
bool roleIncludesHost(InstallRole role);

enum class RoleScope {
    Client,        // Client Only or Workstation
    Host,          // Host Only or Workstation
    Both,          // every role
    ClientOnly,    // Client Only only (for example usbipd-win)
    HostOnly,      // Host Only only (for example usbip-win2)
};

std::string_view roleScopeToString(RoleScope scope);
bool scopeAllowsRole(RoleScope scope, InstallRole role);

enum class PluginPhase {
    Phase2 = 2,
    Phase3 = 3,
    Phase4 = 4,
};

struct PluginTool {
    std::string id;
    std::string displayName;
    std::string executable;
    PluginPhase phase = PluginPhase::Phase2;
    RoleScope scope = RoleScope::Both;
    std::string summary;
    std::string usage;
    std::string limitation;
    bool launchable = true;
};

struct DriverAddon {
    std::string id;
    std::string displayName;
    std::string upstreamUrl;
    std::string licenseName;
    std::string sourceUrl;
    RoleScope scope = RoleScope::Both;
    bool requiresAdmin = true;
    bool bundled = false;
    std::string summary;
};

// Static catalog of SecondDesk Phase 2-4 tools and optional Phase 3 signed
// driver add-ons. The catalog is pure data and cross-platform testable.
class PluginRegistry {
public:
    PluginRegistry();

    const std::vector<PluginTool>& plugins() const { return plugins_; }
    const std::vector<DriverAddon>& drivers() const { return drivers_; }

    const PluginTool* findPlugin(std::string_view id) const;
    const DriverAddon* findDriver(std::string_view id) const;

    std::vector<const PluginTool*> pluginsForRole(InstallRole role) const;
    std::vector<const DriverAddon*> driversForRole(InstallRole role) const;
    bool driverAllowedOnRole(std::string_view driverId, InstallRole role) const;

    // Builds the command line arguments for SecondDeskDriverManager.exe in
    // mere-aggregate mode:
    //   --mere-aggregate --role <workstation|client|host> [--select <id>]
    // SecondDeskDriverManager accepts one --select per invocation; callers
    // that need several add-ons invoke it once per add-on. Returns false if a
    // selected id is unknown, duplicated, multiple ids are given, or the id
    // is not allowed on the role.
    bool buildDriverManagerArguments(InstallRole role,
                                     const std::vector<std::string>& selectedDriverIds,
                                     std::vector<std::string>& outArgs,
                                     std::string* error = nullptr) const;
    std::string driverManagerCommandLine(InstallRole role,
                                         const std::vector<std::string>& selectedDriverIds) const;

    static bool isToolAvailable(const PluginTool& tool,
                                const std::string& toolsDir,
                                const std::function<bool(const std::string&)>& fileExists);

private:
    std::vector<PluginTool> plugins_;
    std::vector<DriverAddon> drivers_;
};

}  // namespace seconddesk::core
