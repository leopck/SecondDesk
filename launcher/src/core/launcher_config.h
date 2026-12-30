#pragma once

#include "core/computer_store.h"
#include "core/hotkey_manager.h"
#include "core/profile_manager.h"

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

// Complete portable representation of launcher.ini with migration from RC6 and
// earlier RC7 files, plus resilient recovery from corrupted files.
struct LauncherConfig {
    ProfileManager profiles;
    HotkeyManager hotkeys;
    ComputerStore computers;

    DisplayMode displayMode = DisplayMode::Separate;
    bool enableSharedFolder = false;
    bool enablePrinter = false;
    bool enableMicrophone = false;

    std::string sharedFolderPath;
    std::string hostSpoolDir;
    std::string clientPath;

    bool migrated = false;
    std::vector<std::string> warnings;

    // Serializes all profiles, saved computers, shortcuts, and options into INI.
    std::string serialize() const;

    // Loads from INI text. Returns true on clean or migrated load; returns false
    // when input had corruption and resets unrecoverable sections to safe defaults
    // while recording human-readable warnings.
    bool loadFromString(std::string_view text, std::string* error = nullptr);
};

}  // namespace seconddesk::core
