#include "core/launcher_config.h"

#include "core/ini.h"

#include <cctype>

namespace seconddesk::core {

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
    std::string value = trimText(text);
    for (char& c : value) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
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
namespace {

bool hasNullByte(std::string_view text) {
    return text.find('\0') != std::string_view::npos;
}

bool hasLegacyHotkeyKeys(const IniDocument& doc) {
    for (const IniDocument::Section& section : doc.sections()) {
        if (section.name != "streamsettings") {
            continue;
        }
        for (const IniDocument::Entry& entry : section.entries) {
            if (entry.key.rfind("hotkey_", 0) != 0) {
                continue;
            }
            const std::string suffix = entry.key.substr(7);
            const std::optional<HotkeyAction> action = parseHotkeyActionKey(suffix);
            if (action.has_value() && hotkeyActionKey(*action) != suffix) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

std::string LauncherConfig::serialize() const {
    IniDocument doc;
    std::string ignoredError;
    if (!IniDocument::parse(profiles.serialize(), doc, ignoredError)) {
        return {};
    }

    doc.set("launcher", "config_version", "2");
    doc.set("launcher", "display_mode", displayModeToString(displayMode));
    doc.set("launcher", "service_drive", enableSharedFolder ? "true" : "false");
    doc.set("launcher", "service_print", enablePrinter ? "true" : "false");
    doc.set("launcher", "service_mic", enableMicrophone ? "true" : "false");
    if (!sharedFolderPath.empty()) {
        doc.set("launcher", "shared_folder", sharedFolderPath);
    }
    if (!hostSpoolDir.empty()) {
        doc.set("launcher", "host_spool_dir", hostSpoolDir);
    }
    if (!clientPath.empty()) {
        doc.set("launcher", "moonlight_path", clientPath);
    }

    computers.writeToIni(doc);

    for (const auto& entry : hotkeys.toStreamSettings()) {
        doc.set("streamsettings", entry.first, entry.second);
    }

    return doc.serialize();
}

bool LauncherConfig::loadFromString(std::string_view text, std::string* error) {
    LauncherConfig loaded;
    if (hasNullByte(text)) {
        loaded.warnings.push_back("Settings file contained binary data and was reset to defaults.");
        *this = std::move(loaded);
        if (error != nullptr) {
            *error = warnings.front();
        }
        return false;
    }

    IniDocument doc;
    std::string parseError;
    if (!IniDocument::parse(text, doc, parseError)) {
        loaded.warnings.push_back("Settings file was unreadable and was reset to defaults (" + parseError + ").");
        *this = std::move(loaded);
        if (error != nullptr) {
            *error = warnings.front();
        }
        return false;
    }

    bool clean = true;
    const std::string version = trimText(doc.getOr("launcher", "config_version", ""));
    if (version != "2") {
        loaded.migrated = true;
    }

    // Profiles: if any [profile ...] section exists, load via ProfileManager.
    bool hasProfileSection = false;
    for (const IniDocument::Section& section : doc.sections()) {
        if (section.name.rfind("profile ", 0) == 0) {
            hasProfileSection = true;
            break;
        }
    }
    if (hasProfileSection) {
        std::string profileError;
        if (!loaded.profiles.loadFromString(text, &profileError)) {
            clean = false;
            loaded.warnings.push_back("Saved quality profiles could not be read (" + profileError +
                                      "); defaults were restored.");
            loaded.profiles.resetToDefaults();
        }
    }

    // Shortcuts (migrates RC6 legacy hotkey_* names automatically).
    if (hasLegacyHotkeyKeys(doc)) {
        loaded.migrated = true;
    }
    std::string hotkeyError;
    if (!loaded.hotkeys.loadFromIni(text, &hotkeyError)) {
        clean = false;
        loaded.warnings.push_back("Saved shortcuts contained an invalid entry (" + hotkeyError +
                                  "); Simple defaults were restored.");
        loaded.hotkeys = HotkeyManager{};
    }

    // Saved computers (migrates legacy [launcher] last_host when no [computer ...] sections exist).
    bool migratedHost = false;
    std::vector<std::string> computerWarnings;
    loaded.computers.loadFromIni(doc, &migratedHost, &computerWarnings);
    if (migratedHost) {
        loaded.migrated = true;
    }
    if (!computerWarnings.empty()) {
        clean = false;
        loaded.warnings.insert(loaded.warnings.end(), computerWarnings.begin(), computerWarnings.end());
    }

    // Display mode: prefer explicit [launcher] display_mode; otherwise migrate
    // from the active profile's spanalldisplays/displaymode.
    if (const auto rawDisplay = doc.get("launcher", "display_mode"); rawDisplay.has_value()) {
        DisplayMode parsedMode = DisplayMode::Separate;
        if (parseDisplayMode(*rawDisplay, parsedMode)) {
            loaded.displayMode = parsedMode;
        } else {
            clean = false;
            loaded.warnings.push_back("Ignored invalid display mode '" + *rawDisplay + "'.");
            loaded.displayMode = DisplayMode::Separate;
        }
    } else if (const StreamProfile* active = loaded.profiles.activeProfile(); active != nullptr) {
        if (hasProfileSection) {
            loaded.displayMode = active->displayMode;
            loaded.migrated = true;
        } else {
            loaded.displayMode = DisplayMode::Separate;
        }
    }

    // Service switches.
    auto readSwitch = [&](std::string_view key, bool& out) {
        if (const auto raw = doc.get("launcher", key); raw.has_value()) {
            bool parsed = false;
            if (parseBoolText(*raw, parsed)) {
                out = parsed;
            } else {
                clean = false;
                loaded.warnings.push_back("Ignored invalid switch value for '" + std::string(key) + "'.");
                out = false;
            }
        }
    };
    readSwitch("service_drive", loaded.enableSharedFolder);
    readSwitch("service_print", loaded.enablePrinter);
    readSwitch("service_mic", loaded.enableMicrophone);

    loaded.sharedFolderPath = trimText(doc.getOr("launcher", "shared_folder", ""));
    loaded.hostSpoolDir = trimText(doc.getOr("launcher", "host_spool_dir", ""));
    loaded.clientPath = trimText(doc.getOr("launcher", "moonlight_path", ""));

    *this = std::move(loaded);
    if (error != nullptr) {
        error->clear();
        if (!clean && !warnings.empty()) {
            *error = warnings.front();
        }
    }
    return clean;
}

}  // namespace seconddesk::core
