#include "core/hotkey_manager.h"

#include "core/ini.h"

#include <algorithm>
#include <cctype>
#include <unordered_map>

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

std::string canonicalKeyName(std::string_view rawKey) {
    const std::string trimmed = trimText(rawKey);
    if (trimmed.empty()) {
        return {};
    }
    if (trimmed.size() == 1) {
        const unsigned char uc = static_cast<unsigned char>(trimmed[0]);
        if (std::isalnum(uc) != 0) {
            return std::string(1, static_cast<char>(std::toupper(uc)));
        }
        return {};
    }
    const std::string lower = lowerAscii(trimmed);
    static const std::unordered_map<std::string, std::string> namedKeys = {
        {"space", "Space"},       {"tab", "Tab"},           {"enter", "Enter"},
        {"return", "Enter"},      {"backspace", "Backspace"}, {"esc", "Esc"},
        {"escape", "Esc"},        {"up", "Up"},             {"down", "Down"},
        {"left", "Left"},         {"right", "Right"},       {"home", "Home"},
        {"end", "End"},           {"pageup", "PageUp"},     {"pgup", "PageUp"},
        {"pagedown", "PageDown"}, {"pgdn", "PageDown"},     {"insert", "Insert"},
        {"ins", "Insert"},        {"delete", "Delete"},     {"del", "Delete"},
        {"printscreen", "PrintScreen"}, {"prtsc", "PrintScreen"}, {"pause", "Pause"},
        {"capslock", "CapsLock"}, {"numlock", "NumLock"},   {"scrolllock", "ScrollLock"},
        {"minus", "Minus"},       {"equals", "Equals"},     {"comma", "Comma"},
        {"period", "Period"},     {"slash", "Slash"},       {"backslash", "Backslash"},
        {"semicolon", "Semicolon"}, {"apostrophe", "Apostrophe"},
        {"grave", "Grave"},       {"leftbracket", "LeftBracket"},
        {"rightbracket", "RightBracket"},
    };
    const auto it = namedKeys.find(lower);
    if (it != namedKeys.end()) {
        return it->second;
    }
    if (lower.size() >= 2 && lower[0] == 'f') {
        bool allDigits = true;
        int value = 0;
        for (std::size_t i = 1; i < lower.size(); ++i) {
            const unsigned char uc = static_cast<unsigned char>(lower[i]);
            if (std::isdigit(uc) == 0) {
                allDigits = false;
                break;
            }
            value = value * 10 + (lower[i] - '0');
        }
        if (allDigits && value >= 1 && value <= 24) {
            return "F" + std::to_string(value);
        }
    }
    return {};
}

std::size_t hotkeyActionCount() {
    return static_cast<std::size_t>(HotkeyAction::Count);
}

bool isFunctionKey(std::string_view key) {
    if (key.size() < 2 || key.front() != 'F') {
        return false;
    }
    int value = 0;
    for (std::size_t i = 1; i < key.size(); ++i) {
        if (std::isdigit(static_cast<unsigned char>(key[i])) == 0) {
            return false;
        }
        value = value * 10 + (key[i] - '0');
    }
    return value >= 1 && value <= 24;
}

HotkeyPreset makePreset(const std::string& id, const std::string& name, const std::string& description,
                        const std::string& prefix) {
    struct LetterBinding {
        HotkeyAction action;
        const char* letter;
    };
    static const LetterBinding bindings[] = {
        {HotkeyAction::Quit, "Q"},
        {HotkeyAction::UngrabInput, "Z"},
        {HotkeyAction::ToggleFullScreen, "X"},
        {HotkeyAction::ToggleStatsOverlay, "S"},
        {HotkeyAction::ToggleMouseMode, "M"},
        {HotkeyAction::ToggleCursorHide, "C"},
        {HotkeyAction::ToggleMinimize, "D"},
        {HotkeyAction::PasteText, "V"},
        {HotkeyAction::TogglePointerRegionLock, "L"},
        {HotkeyAction::QuitAndExit, "E"},
        {HotkeyAction::ToggleKeyboardGrab, "K"},
        {HotkeyAction::Hud, "H"},
    };
    HotkeyPreset preset;
    preset.id = id;
    preset.name = name;
    preset.description = description;
    for (const LetterBinding& binding : bindings) {
        preset.chords.emplace_back(binding.action, prefix + binding.letter);
    }
    return preset;
}

}  // namespace

std::string_view hotkeyActionKey(HotkeyAction action) {
    switch (action) {
        case HotkeyAction::Quit:
            return "quit";
        case HotkeyAction::UngrabInput:
            return "ungrab";
        case HotkeyAction::ToggleFullScreen:
            return "fullscreen";
        case HotkeyAction::ToggleStatsOverlay:
            return "stats";
        case HotkeyAction::ToggleMouseMode:
            return "mousemode";
        case HotkeyAction::ToggleCursorHide:
            return "cursor";
        case HotkeyAction::ToggleMinimize:
            return "minimize";
        case HotkeyAction::PasteText:
            return "pastetext";
        case HotkeyAction::TogglePointerRegionLock:
            return "regionlock";
        case HotkeyAction::QuitAndExit:
            return "quitexit";
        case HotkeyAction::ToggleKeyboardGrab:
            return "keyboardgrab";
        case HotkeyAction::Hud:
            return "hud";
        case HotkeyAction::Count:
            break;
    }
    return "unknown";
}

std::string_view hotkeyActionDisplayName(HotkeyAction action) {
    switch (action) {
        case HotkeyAction::Quit:
            return "Disconnect";
        case HotkeyAction::UngrabInput:
            return "Release mouse and keyboard";
        case HotkeyAction::ToggleFullScreen:
            return "Toggle fullscreen";
        case HotkeyAction::ToggleStatsOverlay:
            return "Show connection details";
        case HotkeyAction::ToggleMouseMode:
            return "Switch between desktop and game mouse";
        case HotkeyAction::ToggleCursorHide:
            return "Show or hide mouse cursor";
        case HotkeyAction::ToggleMinimize:
            return "Minimize window";
        case HotkeyAction::PasteText:
            return "Paste clipboard text";
        case HotkeyAction::TogglePointerRegionLock:
            return "Keep mouse inside the window";
        case HotkeyAction::QuitAndExit:
            return "Disconnect and close";
        case HotkeyAction::ToggleKeyboardGrab:
            return "Send Windows shortcuts to the remote PC";
        case HotkeyAction::Hud:
            return "Show quick menu";
        case HotkeyAction::Count:
            break;
    }
    return "Unknown action";
}

std::optional<HotkeyAction> parseHotkeyActionKey(std::string_view key) {
    const std::string lower = lowerAscii(trimText(key));
    for (std::size_t i = 0; i < hotkeyActionCount(); ++i) {
        const HotkeyAction action = static_cast<HotkeyAction>(i);
        if (hotkeyActionKey(action) == lower) {
            return action;
        }
    }
    static const std::unordered_map<std::string, HotkeyAction> legacyKeys = {
        {"ungrab_input", HotkeyAction::UngrabInput},
        {"toggle_fullscreen", HotkeyAction::ToggleFullScreen},
        {"toggle_stats_overlay", HotkeyAction::ToggleStatsOverlay},
        {"toggle_mouse_mode", HotkeyAction::ToggleMouseMode},
        {"toggle_cursor_hide", HotkeyAction::ToggleCursorHide},
        {"toggle_minimize", HotkeyAction::ToggleMinimize},
        {"paste_text", HotkeyAction::PasteText},
        {"toggle_pointer_region_lock", HotkeyAction::TogglePointerRegionLock},
        {"quit_and_exit", HotkeyAction::QuitAndExit},
        {"toggle_keyboard_grab", HotkeyAction::ToggleKeyboardGrab},
    };
    const auto legacy = legacyKeys.find(lower);
    return legacy == legacyKeys.end() ? std::nullopt : std::optional<HotkeyAction>(legacy->second);
}

std::string hotkeyModifiersToString(std::uint8_t modifiers) {
    std::string result;
    auto append = [&result](const char* token) {
        if (!result.empty()) {
            result.push_back('+');
        }
        result += token;
    };
    if ((modifiers & ModCtrl) != 0) {
        append("Ctrl");
    }
    if ((modifiers & ModAlt) != 0) {
        append("Alt");
    }
    if ((modifiers & ModShift) != 0) {
        append("Shift");
    }
    if ((modifiers & ModWin) != 0) {
        append("Win");
    }
    return result;
}

bool parseHotkeyChord(std::string_view text, HotkeyChord& out, std::string* error) {
    auto fail = [error](const std::string& message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };
    const std::string trimmed = trimText(text);
    if (trimmed.empty()) {
        return fail("hotkey chord is empty");
    }

    std::uint8_t modifiers = ModNone;
    std::string key;
    bool haveKey = false;

    std::size_t start = 0;
    while (start <= trimmed.size()) {
        const std::size_t plus = trimmed.find('+', start);
        const std::size_t end = (plus == std::string::npos) ? trimmed.size() : plus;
        const std::string token = trimText(std::string_view(trimmed).substr(start, end - start));
        if (token.empty()) {
            return fail("hotkey chord contains an empty token");
        }
        const std::string lower = lowerAscii(token);
        std::uint8_t modifierBit = ModNone;
        if (lower == "ctrl" || lower == "control" || lower == "ctl") {
            modifierBit = ModCtrl;
        } else if (lower == "alt") {
            modifierBit = ModAlt;
        } else if (lower == "shift") {
            modifierBit = ModShift;
        } else if (lower == "win" || lower == "meta" || lower == "super" || lower == "cmd") {
            modifierBit = ModWin;
        }
        if (modifierBit != ModNone) {
            if ((modifiers & modifierBit) != 0) {
                return fail("duplicate modifier '" + token + "'");
            }
            modifiers = static_cast<std::uint8_t>(modifiers | modifierBit);
        } else {
            const std::string canonical = canonicalKeyName(token);
            if (canonical.empty()) {
                return fail("unknown key '" + token + "'");
            }
            if (haveKey) {
                return fail("hotkey chord has more than one non-modifier key");
            }
            key = canonical;
            haveKey = true;
        }
        if (plus == std::string::npos) {
            break;
        }
        start = plus + 1;
    }

    if (!haveKey) {
        return fail("hotkey chord is missing a key");
    }
    if (modifiers == ModNone && !isFunctionKey(key)) {
        return fail("hotkey chord must include at least one modifier, except F1-F24");
    }
    if (key == "Delete" && modifiers == static_cast<std::uint8_t>(ModCtrl | ModAlt)) {
        return fail("Ctrl+Alt+Delete is reserved by Windows");
    }

    out.modifiers = modifiers;
    out.key = key;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::string formatHotkeyChord(const HotkeyChord& chord) {
    if (!chord.valid() || (chord.modifiers == ModNone && !isFunctionKey(chord.key))) {
        return {};
    }
    const std::string modifiers = hotkeyModifiersToString(chord.modifiers);
    return modifiers.empty() ? chord.key : modifiers + "+" + chord.key;
}

std::vector<HotkeyPreset> HotkeyManager::presets() {
    return {
        makePreset("seconddesk-simple", "SecondDesk Simple (Ctrl+Alt)",
                   "Recommended SecondDesk default: two-modifier chords such as Ctrl+Alt+M.", "Ctrl+Alt+"),
        makePreset("moonlight-legacy", "Moonlight Classic (Ctrl+Alt+Shift)",
                   "Matches Moonlight's original three-modifier chords such as Ctrl+Alt+Shift+M.",
                   "Ctrl+Alt+Shift+"),
        makePreset("seconddesk-alt", "SecondDesk Single-Modifier (Alt+Key)",
                   "Smallest chords, for example Alt+M. May overlap application menu shortcuts.",
                   "Alt+"),
    };
}

std::string HotkeyManager::defaultPresetId() {
    return "seconddesk-simple";
}

HotkeyManager::HotkeyManager() {
    std::string ignoredError;
    loadPreset(defaultPresetId(), &ignoredError);
}

std::size_t HotkeyManager::indexOf(HotkeyAction action) {
    return static_cast<std::size_t>(action);
}

void HotkeyManager::applyPreset(const HotkeyPreset& preset) {
    chords_ = {};
    for (const auto& entry : preset.chords) {
        HotkeyChord chord;
        std::string ignoredError;
        if (parseHotkeyChord(entry.second, chord, &ignoredError)) {
            chords_[indexOf(entry.first)] = chord;
        }
    }
    presetId_ = preset.id;
}

bool HotkeyManager::loadPreset(std::string_view presetId, std::string* error) {
    for (const HotkeyPreset& preset : presets()) {
        if (preset.id == presetId) {
            applyPreset(preset);
            if (error != nullptr) {
                error->clear();
            }
            return true;
        }
    }
    if (error != nullptr) {
        *error = "unknown hotkey preset '" + std::string(presetId) + "'";
    }
    return false;
}

bool HotkeyManager::setChord(HotkeyAction action, std::string_view chordText, std::string* error) {
    if (action == HotkeyAction::Count) {
        if (error != nullptr) {
            *error = "invalid hotkey action";
        }
        return false;
    }
    const std::string trimmed = trimText(chordText);
    if (trimmed.empty()) {
        clearChord(action);
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    HotkeyChord parsed;
    if (!parseHotkeyChord(trimmed, parsed, error)) {
        return false;
    }
    chords_[indexOf(action)] = parsed;
    return true;
}

bool HotkeyManager::clearChord(HotkeyAction action) {
    if (action == HotkeyAction::Count) {
        return false;
    }
    chords_[indexOf(action)] = HotkeyChord{};
    return true;
}

std::optional<HotkeyChord> HotkeyManager::chord(HotkeyAction action) const {
    if (action == HotkeyAction::Count) {
        return std::nullopt;
    }
    const HotkeyChord& found = chords_[indexOf(action)];
    if (!found.valid()) {
        return std::nullopt;
    }
    return found;
}

bool HotkeyManager::isEnabled(HotkeyAction action) const {
    return chord(action).has_value();
}

std::vector<std::pair<HotkeyAction, HotkeyAction>> HotkeyManager::findConflicts() const {
    std::vector<std::pair<HotkeyAction, HotkeyAction>> conflicts;
    for (std::size_t i = 0; i < hotkeyActionCount(); ++i) {
        if (!chords_[i].valid()) {
            continue;
        }
        for (std::size_t j = i + 1; j < hotkeyActionCount(); ++j) {
            if (!chords_[j].valid()) {
                continue;
            }
            if (chords_[i] == chords_[j]) {
                conflicts.emplace_back(static_cast<HotkeyAction>(i), static_cast<HotkeyAction>(j));
            }
        }
    }
    return conflicts;
}

std::vector<std::pair<std::string, std::string>> HotkeyManager::toStreamSettings() const {
    std::vector<std::pair<std::string, std::string>> settings;
    settings.reserve(hotkeyActionCount());
    for (std::size_t i = 0; i < hotkeyActionCount(); ++i) {
        const HotkeyAction action = static_cast<HotkeyAction>(i);
        std::string value;
        if (chords_[i].valid()) {
            value = formatHotkeyChord(chords_[i]);
        }
        settings.emplace_back(std::string("hotkey_") + std::string(hotkeyActionKey(action)), value);
    }
    return settings;
}

std::string HotkeyManager::toCommandLineArgument() const {
    std::string result;
    for (std::size_t i = 0; i < hotkeyActionCount(); ++i) {
        if (i != 0) {
            result.push_back(';');
        }
        const HotkeyAction action = static_cast<HotkeyAction>(i);
        result += hotkeyActionKey(action);
        result.push_back('=');
        if (chords_[i].valid()) {
            result += formatHotkeyChord(chords_[i]);
        }
    }
    return result;
}

bool HotkeyManager::loadFromIni(std::string_view text, std::string* error) {
    IniDocument doc;
    std::string parseError;
    if (!IniDocument::parse(text, doc, parseError)) {
        if (error != nullptr) {
            *error = parseError;
        }
        return false;
    }

    HotkeyManager loaded;
    bool foundAny = false;

    // Preferred: Moonlight-compatible [streamsettings] hotkey_<action> keys.
    const IniDocument::Section* streamSettings = nullptr;
    for (const IniDocument::Section& section : doc.sections()) {
        if (section.name == "streamsettings") {
            streamSettings = &section;
            break;
        }
    }
    if (streamSettings != nullptr) {
        for (const IniDocument::Entry& entry : streamSettings->entries) {
            if (entry.key.rfind("hotkey_", 0) != 0) {
                continue;
            }
            const std::string actionName = entry.key.substr(7);
            const std::optional<HotkeyAction> action = parseHotkeyActionKey(actionName);
            if (!action.has_value()) {
                continue;
            }
            foundAny = true;
            if (!loaded.setChord(*action, entry.value, error)) {
                return false;
            }
        }
    }

    // Also accept a compact [hotkeys] section with bare action names.
    for (const IniDocument::Section& section : doc.sections()) {
        if (section.name != "hotkeys") {
            continue;
        }
        for (const IniDocument::Entry& entry : section.entries) {
            const std::optional<HotkeyAction> action = parseHotkeyActionKey(entry.key);
            if (!action.has_value()) {
                continue;
            }
            foundAny = true;
            if (!loaded.setChord(*action, entry.value, error)) {
                return false;
            }
        }
    }

    if (foundAny) {
        *this = std::move(loaded);
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

HotkeyRecordResult evaluateRecordedKey(const HotkeyManager& manager,
                                       HotkeyAction targetAction,
                                       const RecordedKeyInput& input) {
    HotkeyRecordResult result;
    std::uint8_t modifiers = ModNone;
    if (input.ctrl) {
        modifiers = static_cast<std::uint8_t>(modifiers | ModCtrl);
    }
    if (input.alt) {
        modifiers = static_cast<std::uint8_t>(modifiers | ModAlt);
    }
    if (input.shift) {
        modifiers = static_cast<std::uint8_t>(modifiers | ModShift);
    }
    if (input.win) {
        modifiers = static_cast<std::uint8_t>(modifiers | ModWin);
    }

    const std::string trimmedKey = trimText(input.keyName);
    if (trimmedKey.empty()) {
        result.complete = false;
        const std::string modText = hotkeyModifiersToString(modifiers);
        result.formatted = modText.empty() ? "Press keys..." : (modText + "+...");
        result.message = "Press a key to finish the shortcut, or Esc to cancel.";
        return result;
    }

    result.complete = true;
    const std::string modText = hotkeyModifiersToString(modifiers);
    const std::string rawChord = modText.empty() ? trimmedKey : (modText + "+" + trimmedKey);

    HotkeyChord parsed;
    std::string parseError;
    if (!parseHotkeyChord(rawChord, parsed, &parseError)) {
        result.valid = false;
        result.formatted = rawChord;
        if (parseError.find("Ctrl+Alt+Delete") != std::string::npos) {
            result.message = "Ctrl+Alt+Delete is reserved by Windows. Pick another shortcut.";
        } else if (parseError.find("at least one modifier") != std::string::npos) {
            result.message = "Add Ctrl, Alt, Shift, or Win (or use F1-F24 on its own).";
        } else {
            result.message = "That key cannot be used as a shortcut.";
        }
        return result;
    }

    result.valid = true;
    result.chord = parsed;
    result.formatted = formatHotkeyChord(parsed);

    for (std::size_t i = 0; i < hotkeyActionCount(); ++i) {
        const HotkeyAction other = static_cast<HotkeyAction>(i);
        if (other == targetAction) {
            continue;
        }
        const std::optional<HotkeyChord> existing = manager.chord(other);
        if (existing.has_value() && *existing == parsed) {
            result.conflict = true;
            result.conflictingAction = other;
            result.message = result.formatted + " is already used by '" +
                             std::string(hotkeyActionDisplayName(other)) + "'.";
            break;
        }
    }
    return result;
}

std::string virtualKeyToHotkeyName(std::uint32_t vkCode) {
    if (vkCode >= 0x41U && vkCode <= 0x5AU) {
        return std::string(1, static_cast<char>(vkCode));
    }
    if (vkCode >= 0x30U && vkCode <= 0x39U) {
        return std::string(1, static_cast<char>(vkCode));
    }
    if (vkCode >= 0x70U && vkCode <= 0x87U) {
        return "F" + std::to_string(vkCode - 0x70U + 1U);
    }
    switch (vkCode) {
        case 0x08U: return "Backspace";
        case 0x09U: return "Tab";
        case 0x0DU: return "Enter";
        case 0x13U: return "Pause";
        case 0x14U: return "CapsLock";
        case 0x1BU: return "Esc";
        case 0x20U: return "Space";
        case 0x21U: return "PageUp";
        case 0x22U: return "PageDown";
        case 0x23U: return "End";
        case 0x24U: return "Home";
        case 0x25U: return "Left";
        case 0x26U: return "Up";
        case 0x27U: return "Right";
        case 0x28U: return "Down";
        case 0x2CU: return "PrintScreen";
        case 0x2DU: return "Insert";
        case 0x2EU: return "Delete";
        case 0x90U: return "NumLock";
        case 0x91U: return "ScrollLock";
        case 0xBAU: return "Semicolon";
        case 0xBBU: return "Equals";
        case 0xBCU: return "Comma";
        case 0xBDU: return "Minus";
        case 0xBEU: return "Period";
        case 0xBFU: return "Slash";
        case 0xC0U: return "Grave";
        case 0xDBU: return "LeftBracket";
        case 0xDCU: return "Backslash";
        case 0xDDU: return "RightBracket";
        case 0xDEU: return "Apostrophe";
        default:
            return {};
    }
}

}  // namespace seconddesk::core
