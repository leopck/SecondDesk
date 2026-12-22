#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace seconddesk::core {

// Matches Moonlight's special KeyCombo actions.
enum class HotkeyAction {
    Quit = 0,
    UngrabInput,
    ToggleFullScreen,
    ToggleStatsOverlay,
    ToggleMouseMode,
    ToggleCursorHide,
    ToggleMinimize,
    PasteText,
    TogglePointerRegionLock,
    QuitAndExit,
    ToggleKeyboardGrab,
    Count,
};

inline constexpr std::size_t kHotkeyActionCount = static_cast<std::size_t>(HotkeyAction::Count);

enum HotkeyModifier : std::uint8_t {
    ModNone = 0,
    ModCtrl = 1u << 0,
    ModAlt = 1u << 1,
    ModShift = 1u << 2,
    ModWin = 1u << 3,
};

struct HotkeyChord {
    std::uint8_t modifiers = ModNone;
    std::string key;

    bool valid() const { return !key.empty(); }
    bool operator==(const HotkeyChord& other) const {
        return modifiers == other.modifiers && key == other.key;
    }
    bool operator!=(const HotkeyChord& other) const { return !(*this == other); }
};

std::string_view hotkeyActionKey(HotkeyAction action);
std::string_view hotkeyActionDisplayName(HotkeyAction action);
std::optional<HotkeyAction> parseHotkeyActionKey(std::string_view key);
std::string hotkeyModifiersToString(std::uint8_t modifiers);

// Parses canonical Moonlight-style chords such as:
//   "Ctrl+Alt+Shift+M", "Ctrl+Alt+M", "Alt+F2", "Shift+Win+S"
// At least one modifier is required. Modifier order is normalized to
// Ctrl+Alt+Shift+Win. The Windows secure-attention sequence
// (Ctrl+Alt+Delete) and unknown keys are rejected.
bool parseHotkeyChord(std::string_view text, HotkeyChord& out, std::string* error = nullptr);
std::string formatHotkeyChord(const HotkeyChord& chord);

struct HotkeyPreset {
    std::string id;
    std::string name;
    std::string description;
    std::vector<std::pair<HotkeyAction, std::string>> chords;
};

class HotkeyManager {
public:
    // Defaults to the "SecondDesk Simple" preset (Ctrl+Alt+<key>).
    HotkeyManager();

    static std::vector<HotkeyPreset> presets();
    static std::string defaultPresetId();

    bool loadPreset(std::string_view presetId, std::string* error = nullptr);
    const std::string& presetId() const { return presetId_; }

    bool setChord(HotkeyAction action, std::string_view chordText, std::string* error = nullptr);
    bool clearChord(HotkeyAction action);
    std::optional<HotkeyChord> chord(HotkeyAction action) const;
    bool isEnabled(HotkeyAction action) const;
    std::vector<std::pair<HotkeyAction, HotkeyAction>> findConflicts() const;

    // Serializes hotkeys using Moonlight QSettings-compatible INI syntax:
    //   [streamsettings]
    //   hotkey_quit=Ctrl+Alt+Q
    //   hotkey_ungrab_input=Ctrl+Alt+Z
    // Disabled actions are written with an empty value.
    std::string toIni() const;
    std::vector<std::pair<std::string, std::string>> toStreamSettings() const;

    // Reads hotkey_<action> keys from [streamsettings] and/or <action> keys
    // from [hotkeys]. Missing hotkey keys retain defaults; empty values
    // disable the action.
    bool loadFromIni(std::string_view text, std::string* error = nullptr);

private:
    static std::size_t indexOf(HotkeyAction action);
    void applyPreset(const HotkeyPreset& preset);

    std::array<HotkeyChord, kHotkeyActionCount> chords_{};
    std::string presetId_;
};

}  // namespace seconddesk::core
