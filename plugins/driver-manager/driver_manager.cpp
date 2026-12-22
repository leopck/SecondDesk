#include "driver_manager.h"

#include "sha256.h"

#include <algorithm>
#include <set>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <softpub.h>
#include <wintrust.h>
#endif

namespace seconddesk::drivers {
namespace {

bool startsWithHttps(const std::string& value) {
    return value.size() > 8 && value.compare(0, 8, "https://") == 0;
}

#ifdef _WIN32
bool verifyAuthenticode(const std::filesystem::path& installer, std::string& detail) {
    const std::wstring path = installer.wstring();
    WINTRUST_FILE_INFO fileInfo{};
    fileInfo.cbStruct = sizeof(fileInfo);
    fileInfo.pcwszFilePath = path.c_str();
    WINTRUST_DATA trustData{};
    trustData.cbStruct = sizeof(trustData);
    trustData.dwUIChoice = WTD_UI_NONE;
    trustData.fdwRevocationChecks = WTD_REVOKE_NONE;
    trustData.dwUnionChoice = WTD_CHOICE_FILE;
    trustData.pFile = &fileInfo;
    trustData.dwStateAction = WTD_STATEACTION_VERIFY;
    trustData.dwProvFlags = WTD_SAFER_FLAG;
    GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG result = WinVerifyTrust(nullptr, &policy, &trustData);
    trustData.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &policy, &trustData);
    if (result != ERROR_SUCCESS) {
        detail = "Windows Authenticode verification failed with code " +
                 std::to_string(result);
        return false;
    }
    return true;
}

std::wstring quoteArgument(const std::wstring& argument) {
    std::wstring quoted = L"\"";
    std::size_t slashes = 0;
    for (const wchar_t c : argument) {
        if (c == L'\\') {
            ++slashes;
        } else if (c == L'\"') {
            quoted.append(slashes * 2 + 1, L'\\');
            quoted.push_back(L'\"');
            slashes = 0;
        } else {
            quoted.append(slashes, L'\\');
            slashes = 0;
            quoted.push_back(c);
        }
    }
    quoted.append(slashes * 2, L'\\');
    quoted.push_back(L'\"');
    return quoted;
}
#endif

} // namespace

const std::array<DriverComponent, 4>& officialDriverCatalog() {
    static const std::array<DriverComponent, 4> catalog = {{
        {
            "sudovda", "SudoVDA / Virtual Display Driver",
            "Signed Windows Indirect Display Driver for host-side virtual monitors.",
            "https://github.com/SudoMaker/SudoVDA/releases",
            "https://github.com/SudoMaker/SudoVDA",
            "MIT and CC0, with Microsoft sample-driver terms",
            "https://github.com/SudoMaker/SudoVDA#license",
            "SudoMaker licenses its changes under MIT and CC0 or public-domain terms. "
            "The package also contains the Microsoft Indirect Display Driver sample. "
            "Read and retain the copyright and license files in the downloaded package. "
            "The installer is a separate work. It is not linked to SecondDesk."
        },
        {
            "usbipd-win", "usbipd-win USB/IP exporter",
            "Client-role exporter for USB devices attached to the client machine.",
            "https://github.com/dorssel/usbipd-win/releases/latest",
            "https://github.com/dorssel/usbipd-win",
            "GNU General Public License v3.0",
            "https://github.com/dorssel/usbipd-win/blob/master/COPYING.md",
            "usbipd-win is free software under GPLv3. Its complete corresponding source "
            "and license texts are available from the upstream source URL. This manager "
            "only launches its independently obtained installer as a mere aggregate."
        },
        {
            "usbip-win2", "usbip-win2 USB/IP VHCI importer",
            "Host-role VHCI driver that imports devices exported by a USB/IP server.",
            "https://github.com/vadimgrn/usbip-win2/releases/latest",
            "https://github.com/vadimgrn/usbip-win2",
            "BSD 2-Clause License",
            "https://github.com/vadimgrn/usbip-win2/blob/master/LICENSE.txt",
            "usbip-win2 is licensed under the BSD 2-Clause License. The binary and source "
            "notices require retention of upstream copyright conditions and the disclaimer. "
            "It remains a separate third-party work and no usbip-win2 code is linked here."
        },
        {
            "winfsp", "WinFsp",
            "Optional client-side native filesystem and drive-letter backend.",
            "https://github.com/winfsp/winfsp/releases/latest",
            "https://github.com/winfsp/winfsp",
            "GPLv3 with a FOSS special exception; commercial licensing available",
            "https://github.com/winfsp/winfsp/blob/master/License.txt",
            "WinFsp is available under GPLv3 with its special exception for Free/Libre and "
            "Open Source Software. The exception is in License.txt. Commercial licenses are "
            "also available. Review the full terms. No WinFsp library is linked or bundled."
        }
    }};
    return catalog;
}

const DriverComponent* findDriver(const std::string& id) {
    const auto& catalog = officialDriverCatalog();
    const auto found = std::find_if(catalog.begin(), catalog.end(),
                                    [&](const DriverComponent& driver) {
                                        return driver.id == id;
                                    });
    return found == catalog.end() ? nullptr : &*found;
}

bool roleAllowed(const DriverComponent& driver, InstallRole role) {
    if (driver.id == "usbipd-win") {
        return role == InstallRole::Client;
    }
    if (driver.id == "usbip-win2" || driver.id == "sudovda") {
        return role == InstallRole::Host || (driver.id == "sudovda" &&
                                             role == InstallRole::Workstation);
    }
    if (driver.id == "winfsp") {
        return role == InstallRole::Client || role == InstallRole::Workstation;
    }
    return false;
}

const char* roleName(InstallRole role) {
    switch (role) {
    case InstallRole::Workstation: return "workstation";
    case InstallRole::Client: return "client";
    case InstallRole::Host: return "host";
    }
    return "unknown";
}

bool validCatalog(const std::vector<DriverComponent>& catalog) {
    std::set<std::string> ids;
    for (const auto& driver : catalog) {
        if (driver.id.empty() || driver.displayName.empty() || driver.purpose.empty() ||
            driver.licenseName.empty() || driver.licenseNotice.empty() ||
            !startsWithHttps(driver.downloadUrl) || !startsWithHttps(driver.upstreamSourceUrl) ||
            !startsWithHttps(driver.licenseUrl) || !ids.insert(driver.id).second) {
            return false;
        }
    }
    return catalog.size() == officialDriverCatalog().size();
}

std::string licenseNotices(const DriverComponent& driver) {
    std::ostringstream notice;
    notice << driver.displayName << "\n"
           << "Purpose: " << driver.purpose << "\n"
           << "License: " << driver.licenseName << "\n"
           << "Full license: " << driver.licenseUrl << "\n"
           << "Upstream source: " << driver.upstreamSourceUrl << "\n"
           << "Official releases: " << driver.downloadUrl << "\n"
           << driver.licenseNotice << "\n";
    return notice.str();
}

std::string mereAggregateNotice() {
    return "SecondDesk Driver Manager is GPLv3 software. The optional drivers are "
           "independent third-party works. This manager neither links to nor distributes "
           "their code. It verifies and executes a separately downloaded installer. "
           "Each installer keeps its own license and source obligations. An administrator "
           "must obtain the expected SHA-256 from the official signed release channel.\n";
}

const char* installResultName(InstallResult result) {
    switch (result) {
    case InstallResult::Installed: return "installed";
    case InstallResult::RoleViolation: return "role violation";
    case InstallResult::FileError: return "file error";
    case InstallResult::DigestMismatch: return "SHA-256 mismatch";
    case InstallResult::SignatureInvalid: return "invalid signature";
    case InstallResult::LaunchFailed: return "launch failed";
    case InstallResult::InstallerFailed: return "installer failed";
    case InstallResult::UnsupportedPlatform: return "unsupported platform";
    }
    return "unknown";
}

InstallResult verifyInstallerDigest(const std::filesystem::path& installer,
                                    const std::string& expectedSha256) {
    Sha256Digest expected{};
    if (!parseSha256Hex(expectedSha256, expected)) {
        return InstallResult::DigestMismatch;
    }
    Sha256Digest actual{};
    std::string error;
    if (!sha256File(installer.string(), actual, error)) {
        return InstallResult::FileError;
    }
    return constantTimeEqual(expected.data(), actual.data(), expected.size())
        ? InstallResult::Installed : InstallResult::DigestMismatch;
}

InstallResult installDriver(const DriverComponent& driver, InstallRole role,
                            const std::filesystem::path& installer,
                            const std::string& expectedSha256,
                            unsigned long& installerExitCode,
                            std::string& detail) {
    installerExitCode = 0;
    detail.clear();
    if (!roleAllowed(driver, role)) {
        detail = driver.id + " is not allowed on the " + roleName(role) + " role";
        return InstallResult::RoleViolation;
    }
    const InstallResult digestResult = verifyInstallerDigest(installer, expectedSha256);
    if (digestResult != InstallResult::Installed) {
        detail = digestResult == InstallResult::DigestMismatch
            ? "The downloaded file does not match the expected SHA-256"
            : "The downloaded installer cannot be read";
        return digestResult;
    }
#ifdef _WIN32
    if (!verifyAuthenticode(installer, detail)) {
        return InstallResult::SignatureInvalid;
    }
    SHELLEXECUTEINFOW execute{};
    execute.cbSize = sizeof(execute);
    execute.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    execute.lpVerb = L"runas";
    execute.nShow = SW_SHOWNORMAL;
    const std::wstring path = installer.wstring();
    const std::string extension = installer.extension().string();
    std::wstring parameters;
    if (extension == ".msi" || extension == ".MSI") {
        execute.lpFile = L"msiexec.exe";
        parameters = L"/i " + quoteArgument(path) + L" /norestart";
        execute.lpParameters = parameters.c_str();
    } else {
        execute.lpFile = path.c_str();
    }
    if (!ShellExecuteExW(&execute) || execute.hProcess == nullptr) {
        detail = "Windows could not start the elevated installer";
        return InstallResult::LaunchFailed;
    }
    WaitForSingleObject(execute.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(execute.hProcess, &exitCode);
    CloseHandle(execute.hProcess);
    installerExitCode = exitCode;
    if (exitCode != 0) {
        detail = "The installer returned a nonzero exit code";
        return InstallResult::InstallerFailed;
    }
    detail = "Digest, role, and Authenticode checks passed";
    return InstallResult::Installed;
#else
    (void)installer;
    detail = "Verified the digest, but Windows is required to install this driver";
    return InstallResult::UnsupportedPlatform;
#endif
}

} // namespace seconddesk::drivers
