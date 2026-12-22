#include "driver_manager.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {
void usage() {
    std::cerr << "SecondDeskDriverManager --mere-aggregate --role workstation|client|host"
                 " [--select sudovda|usbipd-win|usbip-win2|winfsp]"
                 " [--install-file PATH --sha256 HEX]\n";
}

void printDriver(const seconddesk::drivers::DriverComponent& driver) {
    using seconddesk::drivers::InstallRole;
    std::cout << "ID: " << driver.id << '\n' << seconddesk::drivers::licenseNotices(driver)
              << "Allowed roles:";
    for (const InstallRole role : {InstallRole::Client, InstallRole::Host,
                                   InstallRole::Workstation}) {
        if (seconddesk::drivers::roleAllowed(driver, role)) {
            std::cout << ' ' << seconddesk::drivers::roleName(role);
        }
    }
    std::cout << "\n---\n";
}
}

int main(int argc, char** argv) {
    bool aggregate = false;
    bool roleSet = false;
    seconddesk::drivers::InstallRole role = seconddesk::drivers::InstallRole::Workstation;
    std::string selected;
    std::filesystem::path installer;
    std::string digest;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--mere-aggregate") {
            aggregate = true;
        } else if (i + 1 < argc) {
            const std::string value = argv[++i];
            if (argument == "--role") {
                roleSet = true;
                if (value == "client") {
                    role = seconddesk::drivers::InstallRole::Client;
                } else if (value == "host") {
                    role = seconddesk::drivers::InstallRole::Host;
                } else if (value == "workstation") {
                    role = seconddesk::drivers::InstallRole::Workstation;
                } else {
                    usage();
                    return 2;
                }
            } else if (argument == "--select") {
                selected = value;
            } else if (argument == "--install-file") {
                installer = value;
            } else if (argument == "--sha256") {
                digest = value;
            } else {
                usage();
                return 2;
            }
        } else {
            usage();
            return 2;
        }
    }
    if (!aggregate || !roleSet) {
        usage();
        return 2;
    }
    const auto* driver = selected.empty() ? nullptr : seconddesk::drivers::findDriver(selected);
    if (!selected.empty() && driver == nullptr) {
        std::cerr << "Unknown driver ID: " << selected << '\n';
        return 2;
    }
    std::cout << seconddesk::drivers::mereAggregateNotice();
    if (driver != nullptr) {
        printDriver(*driver);
    } else {
        for (const auto& item : seconddesk::drivers::officialDriverCatalog()) {
            printDriver(item);
        }
    }
    if (installer.empty() && digest.empty()) {
        return 0;
    }
    if (driver == nullptr || installer.empty() || digest.empty()) {
        usage();
        return 2;
    }
    unsigned long exitCode = 0;
    std::string detail;
    const auto result = seconddesk::drivers::installDriver(*driver, role, installer,
                                                           digest, exitCode, detail);
    std::cout << "Result: " << seconddesk::drivers::installResultName(result) << '\n'
              << detail << '\n';
    if (result == seconddesk::drivers::InstallResult::Installed) {
        return 0;
    }
    if (result == seconddesk::drivers::InstallResult::InstallerFailed &&
        exitCode <= 255) {
        return static_cast<int>(exitCode);
    }
    return 1;
}
