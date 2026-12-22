#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace seconddesk::drivers {

enum class InstallRole {
    Workstation,
    Client,
    Host
};

struct DriverComponent {
    std::string id;
    std::string displayName;
    std::string purpose;
    std::string downloadUrl;
    std::string upstreamSourceUrl;
    std::string licenseName;
    std::string licenseUrl;
    std::string licenseNotice;
};

const std::array<DriverComponent, 4>& officialDriverCatalog();
const DriverComponent* findDriver(const std::string& id);
bool roleAllowed(const DriverComponent& driver, InstallRole role);
const char* roleName(InstallRole role);
bool validCatalog(const std::vector<DriverComponent>& catalog);
std::string licenseNotices(const DriverComponent& driver);
std::string mereAggregateNotice();

// The installer is never run unless digest verification and role checks pass.
enum class InstallResult {
    Installed,
    RoleViolation,
    FileError,
    DigestMismatch,
    SignatureInvalid,
    LaunchFailed,
    InstallerFailed,
    UnsupportedPlatform
};

const char* installResultName(InstallResult result);
InstallResult verifyInstallerDigest(const std::filesystem::path& installer,
                                    const std::string& expectedSha256);
InstallResult installDriver(const DriverComponent& driver, InstallRole role,
                            const std::filesystem::path& installer,
                            const std::string& expectedSha256,
                            unsigned long& installerExitCode,
                            std::string& detail);

} // namespace seconddesk::drivers
