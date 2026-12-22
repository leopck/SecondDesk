#include "driver_manager.h"
#include "sha256.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {
#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "CHECK failed at line " << __LINE__ << ": " #condition "\n"; \
        std::exit(1); \
    } \
} while (false)
}

int main() {
    using namespace seconddesk::drivers;
    const auto& catalog = officialDriverCatalog();
    CHECK(catalog.size() == 4);
    CHECK(validCatalog(std::vector<DriverComponent>(catalog.begin(), catalog.end())));
    CHECK(findDriver("sudovda") != nullptr);
    CHECK(findDriver("usbipd-win") != nullptr);
    CHECK(findDriver("usbip-win2") != nullptr);
    CHECK(findDriver("winfsp") != nullptr);
    CHECK(findDriver("unknown") == nullptr);

    for (const auto& driver : catalog) {
        const std::string notice = licenseNotices(driver);
        CHECK(notice.find(driver.licenseName) != std::string::npos);
        CHECK(notice.find(driver.upstreamSourceUrl) != std::string::npos);
        CHECK(notice.find(driver.licenseUrl) != std::string::npos);
        CHECK(notice.find("https://") != std::string::npos);
    }
    CHECK(mereAggregateNotice().find("independent third-party works") != std::string::npos);
    CHECK(mereAggregateNotice().find("SHA-256") != std::string::npos);

    CHECK(roleAllowed(*findDriver("sudovda"), InstallRole::Host));
    CHECK(roleAllowed(*findDriver("sudovda"), InstallRole::Workstation));
    CHECK(!roleAllowed(*findDriver("sudovda"), InstallRole::Client));
    CHECK(roleAllowed(*findDriver("usbipd-win"), InstallRole::Client));
    CHECK(!roleAllowed(*findDriver("usbipd-win"), InstallRole::Host));
    CHECK(!roleAllowed(*findDriver("usbipd-win"), InstallRole::Workstation));
    CHECK(roleAllowed(*findDriver("usbip-win2"), InstallRole::Host));
    CHECK(!roleAllowed(*findDriver("usbip-win2"), InstallRole::Client));
    CHECK(!roleAllowed(*findDriver("usbip-win2"), InstallRole::Workstation));
    CHECK(roleAllowed(*findDriver("winfsp"), InstallRole::Client));
    CHECK(roleAllowed(*findDriver("winfsp"), InstallRole::Workstation));
    CHECK(!roleAllowed(*findDriver("winfsp"), InstallRole::Host));

    const auto file = std::filesystem::temp_directory_path() /
        ("seconddesk-driver-test-" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()) + ".bin");
    const std::string contents = "signed test payload";
    {
        std::ofstream output(file, std::ios::binary);
        output << contents;
    }
    const std::string digest = seconddesk::sha256Hex(
        reinterpret_cast<const std::uint8_t*>(contents.data()), contents.size());
    CHECK(verifyInstallerDigest(file, digest) == InstallResult::Installed);
    std::string wrongDigest = digest;
    wrongDigest[0] = wrongDigest[0] == '0' ? '1' : '0';
    CHECK(verifyInstallerDigest(file, wrongDigest) == InstallResult::DigestMismatch);
    CHECK(verifyInstallerDigest(file, "not-a-digest") == InstallResult::DigestMismatch);

    unsigned long installerExit = 999;
    std::string detail;
    CHECK(installDriver(*findDriver("usbipd-win"), InstallRole::Host, file, digest,
                        installerExit, detail) == InstallResult::RoleViolation);
    CHECK(installDriver(*findDriver("usbip-win2"), InstallRole::Client, file, digest,
                        installerExit, detail) == InstallResult::RoleViolation);
    CHECK(installDriver(*findDriver("usbipd-win"), InstallRole::Client, file, wrongDigest,
                        installerExit, detail) == InstallResult::DigestMismatch);
    CHECK(installerExit == 0);
    std::filesystem::remove(file);
    CHECK(verifyInstallerDigest(file, digest) == InstallResult::FileError);
    CHECK(seconddesk::sha256Hex(reinterpret_cast<const std::uint8_t*>("abc"), 3) ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    auto damaged = std::vector<DriverComponent>(catalog.begin(), catalog.end());
    damaged[0].licenseUrl.clear();
    CHECK(!validCatalog(damaged));
    damaged = std::vector<DriverComponent>(catalog.begin(), catalog.end());
    damaged[1].id = damaged[0].id;
    CHECK(!validCatalog(damaged));
    std::cout << "Driver manager tests passed\n";
    return 0;
}
