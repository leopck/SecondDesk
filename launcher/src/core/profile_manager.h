#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace seconddesk::core {

// Video codec preference, matching Moonlight's VideoCodecConfig ordering.
enum class VideoCodec : int {
    Auto = 0,
    ForceH264 = 1,
    ForceHevc = 2,
    ForceAv1 = 4,
};

// Audio channel layout, matching Moonlight's AudioConfig ordering.
enum class AudioConfig : int {
    Stereo = 0,
    Surround51 = 1,
    Surround71 = 2,
};

// Client window mode, matching Moonlight's WindowMode ordering.
enum class WindowMode : int {
    Fullscreen = 0,
    FullscreenDesktop = 1,
    Windowed = 2,
};

// System-key capture mode, matching Moonlight's CaptureSysKeysMode ordering.
enum class CaptureSysKeysMode : int {
    Off = 0,
    Fullscreen = 1,
    Always = 2,
};

// Display layout passed to --displays one|combined|separate.
enum class DisplayMode : int {
    Separate = 0,  // All my monitors (one window per remote monitor)
    Combined = 1,  // One big desktop (all remote monitors in one frame)
    One = 2,       // One monitor
};

struct StreamServiceOptions {
    bool drive = false;
    std::uint16_t drivePort = 8090;
    bool print = false;
    std::uint16_t printPort = 9100;
    bool mic = false;
    std::uint16_t micPort = 9200;
};

struct StreamCommandOptions {
    std::string host;
    std::string appName = "Desktop";
    DisplayMode displayMode = DisplayMode::Separate;
    std::string hotkeys;
    StreamServiceOptions services;
};

struct StreamProfile {
    std::string id;
    std::string name;
    std::string description;

    // Moonlight-compatible [streamsettings] values.
    int width = 1920;
    int height = 1080;
    int fps = 60;
    int bitrateKbps = 20000;
    bool unlockBitrate = false;
    bool enableYuv444 = false;
    bool enableHdr = false;
    bool enableVsync = true;
    bool framePacing = false;
    bool gameOptimizations = true;
    VideoCodec videoCodec = VideoCodec::Auto;
    AudioConfig audioConfig = AudioConfig::Stereo;
    WindowMode windowMode = WindowMode::FullscreenDesktop;
    bool absoluteMouseMode = false;
    bool gamepadMouse = true;
    bool swapMouseButtons = false;
    bool swapFaceButtons = false;
    bool reverseScrollDirection = false;
    bool muteOnFocusLoss = false;
    CaptureSysKeysMode captureSysKeysMode = CaptureSysKeysMode::Fullscreen;

    // Productivity features and matching Sunshine host settings.
    bool shareClipboard = true;
    bool spanAllDisplays = false;
    DisplayMode displayMode = DisplayMode::One;
    bool adaptiveBitrate = true;
    bool staticScreenRefinement = true;
};

// Built-in profile identifiers and display names.
inline constexpr const char* kProductivityProfileId = "productivity-444";
inline constexpr const char* kProductivityProfileName = "Productivity 4:4:4";
inline constexpr const char* kGamingProfileId = "gaming-low-latency";
inline constexpr const char* kGamingProfileName = "Gaming Low-Latency";
inline constexpr const char* kCustomProfileId = "custom";

std::string_view videoCodecToString(VideoCodec codec);
bool parseVideoCodec(std::string_view text, VideoCodec& out);
std::string_view audioConfigToString(AudioConfig config);
bool parseAudioConfig(std::string_view text, AudioConfig& out);
std::string_view windowModeToString(WindowMode mode);
bool parseWindowMode(std::string_view text, WindowMode& out);
std::string_view captureSysKeysToString(CaptureSysKeysMode mode);
bool parseCaptureSysKeys(std::string_view text, CaptureSysKeysMode& out);
std::string_view displayModeToString(DisplayMode mode);
std::string_view displayModeDisplayName(DisplayMode mode);
bool parseDisplayMode(std::string_view text, DisplayMode& out);

// Plain-word summary shown beside the Quality selector. Avoids showing a single
// fixed resolution when every remote monitor streams at its own size.
std::string formatQualitySummary(const StreamProfile& profile, DisplayMode displayMode);

// Builds the value for --services from only the enabled service switches.
// Returns empty string when no service is enabled.
std::string formatServicesArgument(const StreamServiceOptions& services);

// Builds the full stream command line arguments including profile flags,
// --displays, optional --hotkeys, and optional --services.
std::vector<std::string> buildStreamCommandArguments(
    const StreamProfile& profile,
    const StreamCommandOptions& options);

// Builds the pair command line arguments ("pair <host> [--pin <NNNN>]").
std::vector<std::string> buildPairCommandArguments(
    std::string_view host,
    std::string_view pin);

class ProfileManager {
public:
    // Starts with the two built-in profiles:
    //   - "Productivity 4:4:4"  (4:4:4, clipboard, combined displays)
    //   - "Gaming Low-Latency"  (4:2:0, frame pacing, game optimizations)
    ProfileManager();

    static std::vector<StreamProfile> defaultProfiles();
    static bool validateProfile(const StreamProfile& profile, std::string& error);

    const std::vector<StreamProfile>& profiles() const { return profiles_; }
    const StreamProfile* find(std::string_view id) const;
    const StreamProfile* activeProfile() const;
    const std::string& activeProfileId() const { return activeProfileId_; }

    bool addOrUpdate(StreamProfile profile, std::string* error = nullptr);
    bool remove(std::string_view id);
    bool setActiveProfile(std::string_view id);
    void resetToDefaults();

    // Serializes all profiles and the active selection into an INI document.
    std::string serialize() const;

    // Replaces this manager's contents from serialized INI text.
    bool loadFromString(std::string_view text, std::string* error = nullptr);

    // Deterministic [streamsettings] key/value pairs compatible with
    // Moonlight's QSettings keys.
    static std::vector<std::pair<std::string, std::string>> toMoonlightSettings(const StreamProfile& profile);

    // Matching Sunshine host configuration keys.
    static std::vector<std::pair<std::string, std::string>> toSunshineSettings(const StreamProfile& profile);

    // Arguments (after the executable name) for Moonlight's CLI:
    //   Moonlight.exe stream <host> <app> [profile options...]
    static std::vector<std::string> toMoonlightCliArguments(
        const StreamProfile& profile,
        std::string_view host,
        std::string_view appName = "Desktop");

private:
    explicit ProfileManager(bool withDefaults);
    StreamProfile* findMutable(std::string_view id);

    std::vector<StreamProfile> profiles_;
    std::string activeProfileId_;
};

}  // namespace seconddesk::core
