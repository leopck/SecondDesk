#include "core/profile_manager.h"

#include "core/ini.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <sstream>

namespace seconddesk::core {
namespace {

bool parseStrictInt(std::string_view text, int& out) {
    const std::string value = trimText(text);
    if (value.empty()) {
        return false;
    }
    std::size_t index = 0;
    bool negative = false;
    if (value[index] == '-' || value[index] == '+') {
        negative = value[index] == '-';
        ++index;
    }
    if (index >= value.size()) {
        return false;
    }
    long long accumulator = 0;
    for (; index < value.size(); ++index) {
        const char c = value[index];
        if (c < '0' || c > '9') {
            return false;
        }
        accumulator = accumulator * 10 + (c - '0');
        if (accumulator > static_cast<long long>(std::numeric_limits<int>::max()) + 1) {
            return false;
        }
    }
    if (negative) {
        accumulator = -accumulator;
    }
    if (accumulator < std::numeric_limits<int>::min() || accumulator > std::numeric_limits<int>::max()) {
        return false;
    }
    out = static_cast<int>(accumulator);
    return true;
}

bool isValidProfileId(std::string_view id) {
    if (id.empty() || id.size() > 64) {
        return false;
    }
    for (char c : id) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (!(std::isalnum(uc) != 0 || c == '-' || c == '_' || c == '.')) {
            return false;
        }
    }
    return true;
}

std::string boolString(bool value) {
    return value ? "true" : "false";
}

bool readBoolField(const IniDocument& doc, std::string_view section, std::string_view key, bool& target,
                   std::string& error) {
    const std::optional<std::string> raw = doc.get(section, key);
    if (!raw.has_value()) {
        return true;
    }
    bool parsed = false;
    if (!parseBoolText(*raw, parsed)) {
        error = "invalid boolean for key '" + std::string(key) + "': " + *raw;
        return false;
    }
    target = parsed;
    return true;
}

bool readIntField(const IniDocument& doc, std::string_view section, std::string_view key, int& target,
                  std::string& error) {
    const std::optional<std::string> raw = doc.get(section, key);
    if (!raw.has_value()) {
        return true;
    }
    int parsed = 0;
    if (!parseStrictInt(*raw, parsed)) {
        error = "invalid integer for key '" + std::string(key) + "': " + *raw;
        return false;
    }
    target = parsed;
    return true;
}

std::string profileSectionName(std::string_view id) {
    return "profile " + std::string(id);
}

}  // namespace

std::string_view videoCodecToString(VideoCodec codec) {
    switch (codec) {
        case VideoCodec::Auto:
            return "auto";
        case VideoCodec::ForceH264:
            return "h264";
        case VideoCodec::ForceHevc:
            return "hevc";
        case VideoCodec::ForceAv1:
            return "av1";
    }
    return "auto";
}

bool parseVideoCodec(std::string_view text, VideoCodec& out) {
    const std::string value = trimText(text);
    if (value == "auto" || value == "0") {
        out = VideoCodec::Auto;
        return true;
    }
    if (value == "h264" || value == "1") {
        out = VideoCodec::ForceH264;
        return true;
    }
    if (value == "hevc" || value == "2") {
        out = VideoCodec::ForceHevc;
        return true;
    }
    if (value == "av1" || value == "4") {
        out = VideoCodec::ForceAv1;
        return true;
    }
    return false;
}

std::string_view audioConfigToString(AudioConfig config) {
    switch (config) {
        case AudioConfig::Stereo:
            return "stereo";
        case AudioConfig::Surround51:
            return "5.1";
        case AudioConfig::Surround71:
            return "7.1";
    }
    return "stereo";
}

bool parseAudioConfig(std::string_view text, AudioConfig& out) {
    const std::string value = trimText(text);
    if (value == "stereo" || value == "0") {
        out = AudioConfig::Stereo;
        return true;
    }
    if (value == "5.1" || value == "surround51" || value == "1") {
        out = AudioConfig::Surround51;
        return true;
    }
    if (value == "7.1" || value == "surround71" || value == "2") {
        out = AudioConfig::Surround71;
        return true;
    }
    return false;
}

std::string_view windowModeToString(WindowMode mode) {
    switch (mode) {
        case WindowMode::Fullscreen:
            return "fullscreen";
        case WindowMode::FullscreenDesktop:
            return "fullscreen_desktop";
        case WindowMode::Windowed:
            return "windowed";
    }
    return "fullscreen_desktop";
}

bool parseWindowMode(std::string_view text, WindowMode& out) {
    const std::string value = trimText(text);
    if (value == "fullscreen" || value == "0") {
        out = WindowMode::Fullscreen;
        return true;
    }
    if (value == "fullscreen_desktop" || value == "1") {
        out = WindowMode::FullscreenDesktop;
        return true;
    }
    if (value == "windowed" || value == "2") {
        out = WindowMode::Windowed;
        return true;
    }
    return false;
}

std::string_view captureSysKeysToString(CaptureSysKeysMode mode) {
    switch (mode) {
        case CaptureSysKeysMode::Off:
            return "off";
        case CaptureSysKeysMode::Fullscreen:
            return "fullscreen";
        case CaptureSysKeysMode::Always:
            return "always";
    }
    return "fullscreen";
}

std::string_view displayModeToString(DisplayMode mode) {
    switch (mode) {
        case DisplayMode::Separate:
            return "separate";
        case DisplayMode::Combined:
            return "combined";
        case DisplayMode::One:
            return "one";
    }
    return "separate";
}

std::string_view displayModeDisplayName(DisplayMode mode) {
    switch (mode) {
        case DisplayMode::Separate:
            return "All my monitors";
        case DisplayMode::Combined:
            return "One big desktop";
        case DisplayMode::One:
            return "One monitor";
    }
    return "All my monitors";
}

bool parseDisplayMode(std::string_view text, DisplayMode& out) {
    std::string value = trimText(text);
    for (char& c : value) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (value == "separate" || value == "all") {
        out = DisplayMode::Separate;
        return true;
    }
    if (value == "combined") {
        out = DisplayMode::Combined;
        return true;
    }
    if (value == "one" || value == "single") {
        out = DisplayMode::One;
        return true;
    }
    return false;
}

std::string formatQualitySummary(const StreamProfile& profile, DisplayMode displayMode) {
    std::string sizePart;
    switch (displayMode) {
        case DisplayMode::Separate:
            sizePart = "Each monitor's own size";
            break;
        case DisplayMode::Combined:
            sizePart = "Remote desktop size";
            break;
        case DisplayMode::One:
            sizePart = std::to_string(profile.width) + "x" + std::to_string(profile.height);
            break;
    }
    const int mbps = std::max(1, (profile.bitrateKbps + 500) / 1000);
    std::string summary = sizePart + "  ·  " + std::to_string(profile.fps) + " fps  ·  " +
                          std::to_string(mbps) + " Mbps";
    if (profile.enableYuv444) {
        summary += "  ·  Sharp text";
    }
    return summary;
}

bool parseCaptureSysKeys(std::string_view text, CaptureSysKeysMode& out) {
    const std::string value = trimText(text);
    if (value == "off" || value == "0") {
        out = CaptureSysKeysMode::Off;
        return true;
    }
    if (value == "fullscreen" || value == "1") {
        out = CaptureSysKeysMode::Fullscreen;
        return true;
    }
    if (value == "always" || value == "2") {
        out = CaptureSysKeysMode::Always;
        return true;
    }
    return false;
}

std::vector<StreamProfile> ProfileManager::defaultProfiles() {
    StreamProfile productivity;
    productivity.id = kProductivityProfileId;
    productivity.name = kProductivityProfileName;
    productivity.description =
        "Crisp 4:4:4 text, shared clipboard, all host displays, AIMD bitrate and static-screen refinement.";
    productivity.width = 2560;
    productivity.height = 1440;
    productivity.fps = 60;
    productivity.bitrateKbps = 50000;
    productivity.unlockBitrate = false;
    productivity.enableYuv444 = true;
    productivity.enableHdr = false;
    productivity.enableVsync = true;
    productivity.framePacing = false;
    productivity.gameOptimizations = false;
    productivity.videoCodec = VideoCodec::Auto;
    productivity.audioConfig = AudioConfig::Stereo;
    productivity.windowMode = WindowMode::FullscreenDesktop;
    productivity.absoluteMouseMode = true;
    productivity.gamepadMouse = true;
    productivity.captureSysKeysMode = CaptureSysKeysMode::Fullscreen;
    productivity.shareClipboard = true;
    productivity.spanAllDisplays = true;
    productivity.displayMode = DisplayMode::Separate;
    productivity.adaptiveBitrate = true;
    productivity.staticScreenRefinement = true;

    StreamProfile gaming;
    gaming.id = kGamingProfileId;
    gaming.name = kGamingProfileName;
    gaming.description =
        "Low-latency 4:2:0 video, frame pacing, game optimizations, single display.";
    gaming.width = 1920;
    gaming.height = 1080;
    gaming.fps = 60;
    gaming.bitrateKbps = 25000;
    gaming.unlockBitrate = false;
    gaming.enableYuv444 = false;
    gaming.enableHdr = false;
    gaming.enableVsync = false;
    gaming.framePacing = true;
    gaming.gameOptimizations = true;
    gaming.videoCodec = VideoCodec::Auto;
    gaming.audioConfig = AudioConfig::Stereo;
    gaming.windowMode = WindowMode::Fullscreen;
    gaming.absoluteMouseMode = false;
    gaming.gamepadMouse = true;
    gaming.captureSysKeysMode = CaptureSysKeysMode::Always;
    gaming.shareClipboard = true;
    gaming.spanAllDisplays = false;
    gaming.displayMode = DisplayMode::One;
    gaming.adaptiveBitrate = true;
    gaming.staticScreenRefinement = false;

    return {productivity, gaming};
}

bool ProfileManager::validateProfile(const StreamProfile& profile, std::string& error) {
    error.clear();
    if (!isValidProfileId(profile.id)) {
        error = "profile id must be 1-64 alphanumeric, '-', '_', or '.' characters";
        return false;
    }
    if (trimText(profile.name).empty()) {
        error = "profile name must not be empty";
        return false;
    }
    if (profile.width < 640 || profile.width > 7680) {
        error = "width must be between 640 and 7680";
        return false;
    }
    if (profile.height < 480 || profile.height > 4320) {
        error = "height must be between 480 and 4320";
        return false;
    }
    if (profile.fps < 10 || profile.fps > 240) {
        error = "fps must be between 10 and 240";
        return false;
    }
    if (profile.bitrateKbps < 500 || profile.bitrateKbps > 500000) {
        error = "bitrate must be between 500 and 500000 kbps";
        return false;
    }
    switch (profile.videoCodec) {
        case VideoCodec::Auto:
        case VideoCodec::ForceH264:
        case VideoCodec::ForceHevc:
        case VideoCodec::ForceAv1:
            break;
        default:
            error = "invalid video codec";
            return false;
    }
    switch (profile.audioConfig) {
        case AudioConfig::Stereo:
        case AudioConfig::Surround51:
        case AudioConfig::Surround71:
            break;
        default:
            error = "invalid audio configuration";
            return false;
    }
    switch (profile.windowMode) {
        case WindowMode::Fullscreen:
        case WindowMode::FullscreenDesktop:
        case WindowMode::Windowed:
            break;
        default:
            error = "invalid window mode";
            return false;
    }
    switch (profile.captureSysKeysMode) {
        case CaptureSysKeysMode::Off:
        case CaptureSysKeysMode::Fullscreen:
        case CaptureSysKeysMode::Always:
            break;
        default:
            error = "invalid capture system keys mode";
            return false;
    }
    return true;
}

ProfileManager::ProfileManager() : ProfileManager(true) {}

ProfileManager::ProfileManager(bool withDefaults) {
    if (withDefaults) {
        resetToDefaults();
    }
}

void ProfileManager::resetToDefaults() {
    profiles_ = defaultProfiles();
    activeProfileId_ = profiles_.front().id;
}

const StreamProfile* ProfileManager::find(std::string_view id) const {
    for (const StreamProfile& profile : profiles_) {
        if (profile.id == id) {
            return &profile;
        }
    }
    return nullptr;
}

StreamProfile* ProfileManager::findMutable(std::string_view id) {
    for (StreamProfile& profile : profiles_) {
        if (profile.id == id) {
            return &profile;
        }
    }
    return nullptr;
}

const StreamProfile* ProfileManager::activeProfile() const {
    const StreamProfile* profile = find(activeProfileId_);
    if (profile != nullptr) {
        return profile;
    }
    return profiles_.empty() ? nullptr : &profiles_.front();
}

bool ProfileManager::addOrUpdate(StreamProfile profile, std::string* error) {
    std::string validationError;
    if (!validateProfile(profile, validationError)) {
        if (error != nullptr) {
            *error = validationError;
        }
        return false;
    }
    if (StreamProfile* existing = findMutable(profile.id)) {
        *existing = std::move(profile);
    } else {
        profiles_.push_back(std::move(profile));
    }
    if (activeProfileId_.empty()) {
        activeProfileId_ = profiles_.front().id;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool ProfileManager::remove(std::string_view id) {
    if (profiles_.size() <= 1) {
        return false;
    }
    for (auto it = profiles_.begin(); it != profiles_.end(); ++it) {
        if (it->id == id) {
            profiles_.erase(it);
            if (activeProfileId_ == id) {
                activeProfileId_ = profiles_.front().id;
            }
            return true;
        }
    }
    return false;
}

bool ProfileManager::setActiveProfile(std::string_view id) {
    if (find(id) == nullptr) {
        return false;
    }
    activeProfileId_ = std::string(id);
    return true;
}

std::string ProfileManager::serialize() const {
    IniDocument doc;
    doc.set("launcher", "active_profile", activeProfileId_);
    for (const StreamProfile& profile : profiles_) {
        const std::string section = profileSectionName(profile.id);
        doc.set(section, "name", profile.name);
        doc.set(section, "description", profile.description);
        doc.set(section, "width", std::to_string(profile.width));
        doc.set(section, "height", std::to_string(profile.height));
        doc.set(section, "fps", std::to_string(profile.fps));
        doc.set(section, "bitrate", std::to_string(profile.bitrateKbps));
        doc.set(section, "unlockbitrate", boolString(profile.unlockBitrate));
        doc.set(section, "yuv444", boolString(profile.enableYuv444));
        doc.set(section, "hdr", boolString(profile.enableHdr));
        doc.set(section, "vsync", boolString(profile.enableVsync));
        doc.set(section, "framepacing", boolString(profile.framePacing));
        doc.set(section, "gameopts", boolString(profile.gameOptimizations));
        doc.set(section, "videocfg", videoCodecToString(profile.videoCodec));
        doc.set(section, "audiocfg", audioConfigToString(profile.audioConfig));
        doc.set(section, "windowmode", windowModeToString(profile.windowMode));
        doc.set(section, "mouseacceleration", boolString(profile.absoluteMouseMode));
        doc.set(section, "gamepadmouse", boolString(profile.gamepadMouse));
        doc.set(section, "swapmousebuttons", boolString(profile.swapMouseButtons));
        doc.set(section, "swapfacebuttons", boolString(profile.swapFaceButtons));
        doc.set(section, "reversescroll", boolString(profile.reverseScrollDirection));
        doc.set(section, "muteonfocusloss", boolString(profile.muteOnFocusLoss));
        doc.set(section, "capturesyskeys", captureSysKeysToString(profile.captureSysKeysMode));
        doc.set(section, "spanalldisplays", boolString(profile.spanAllDisplays));
        doc.set(section, "displaymode", displayModeToString(profile.displayMode));
        doc.set(section, "shareclipboard", boolString(profile.shareClipboard));
        doc.set(section, "adaptive_bitrate", boolString(profile.adaptiveBitrate));
        doc.set(section, "static_screen_refinement", boolString(profile.staticScreenRefinement));
    }
    return doc.serialize();
}

bool ProfileManager::loadFromString(std::string_view text, std::string* error) {
    IniDocument doc;
    std::string parseError;
    if (!IniDocument::parse(text, doc, parseError)) {
        if (error != nullptr) {
            *error = parseError;
        }
        return false;
    }

    ProfileManager parsed(false);
    std::string active = doc.getOr("launcher", "active_profile", "");
    for (const IniDocument::Section& section : doc.sections()) {
        if (section.name.rfind("profile ", 0) != 0) {
            continue;
        }
        const std::string id = trimText(std::string_view(section.name).substr(8));
        StreamProfile profile;
        profile.id = id;
        profile.name = doc.getOr(section.name, "name", id);
        profile.description = doc.getOr(section.name, "description", "");

        std::string fieldError;
        bool ok = true;
        ok = ok && readIntField(doc, section.name, "width", profile.width, fieldError);
        ok = ok && readIntField(doc, section.name, "height", profile.height, fieldError);
        ok = ok && readIntField(doc, section.name, "fps", profile.fps, fieldError);
        ok = ok && readIntField(doc, section.name, "bitrate", profile.bitrateKbps, fieldError);
        ok = ok && readBoolField(doc, section.name, "unlockbitrate", profile.unlockBitrate, fieldError);
        ok = ok && readBoolField(doc, section.name, "yuv444", profile.enableYuv444, fieldError);
        ok = ok && readBoolField(doc, section.name, "hdr", profile.enableHdr, fieldError);
        ok = ok && readBoolField(doc, section.name, "vsync", profile.enableVsync, fieldError);
        ok = ok && readBoolField(doc, section.name, "framepacing", profile.framePacing, fieldError);
        ok = ok && readBoolField(doc, section.name, "gameopts", profile.gameOptimizations, fieldError);
        ok = ok && readBoolField(doc, section.name, "mouseacceleration", profile.absoluteMouseMode, fieldError);
        ok = ok && readBoolField(doc, section.name, "gamepadmouse", profile.gamepadMouse, fieldError);
        ok = ok && readBoolField(doc, section.name, "swapmousebuttons", profile.swapMouseButtons, fieldError);
        ok = ok && readBoolField(doc, section.name, "swapfacebuttons", profile.swapFaceButtons, fieldError);
        ok = ok && readBoolField(doc, section.name, "reversescroll", profile.reverseScrollDirection, fieldError);
        ok = ok && readBoolField(doc, section.name, "muteonfocusloss", profile.muteOnFocusLoss, fieldError);
        ok = ok && readBoolField(doc, section.name, "spanalldisplays", profile.spanAllDisplays, fieldError);
        ok = ok && readBoolField(doc, section.name, "shareclipboard", profile.shareClipboard, fieldError);
        ok = ok && readBoolField(doc, section.name, "adaptive_bitrate", profile.adaptiveBitrate, fieldError);
        ok = ok && readBoolField(doc, section.name, "static_screen_refinement", profile.staticScreenRefinement,
                                 fieldError);
        if (!ok) {
            if (error != nullptr) {
                *error = "profile '" + id + "': " + fieldError;
            }
            return false;
        }
        if (const std::optional<std::string> raw = doc.get(section.name, "videocfg"); raw.has_value()) {
            if (!parseVideoCodec(*raw, profile.videoCodec)) {
                if (error != nullptr) {
                    *error = "profile '" + id + "': invalid videocfg: " + *raw;
                }
                return false;
            }
        }
        if (const std::optional<std::string> raw = doc.get(section.name, "audiocfg"); raw.has_value()) {
            if (!parseAudioConfig(*raw, profile.audioConfig)) {
                if (error != nullptr) {
                    *error = "profile '" + id + "': invalid audiocfg: " + *raw;
                }
                return false;
            }
        }
        if (const std::optional<std::string> raw = doc.get(section.name, "windowmode"); raw.has_value()) {
            if (!parseWindowMode(*raw, profile.windowMode)) {
                if (error != nullptr) {
                    *error = "profile '" + id + "': invalid windowmode: " + *raw;
                }
                return false;
            }
        }
        if (const std::optional<std::string> raw = doc.get(section.name, "capturesyskeys"); raw.has_value()) {
            if (!parseCaptureSysKeys(*raw, profile.captureSysKeysMode)) {
                if (error != nullptr) {
                    *error = "profile '" + id + "': invalid capturesyskeys: " + *raw;
                }
                return false;
            }
        }
        if (const std::optional<std::string> raw = doc.get(section.name, "displaymode"); raw.has_value()) {
            if (!parseDisplayMode(*raw, profile.displayMode)) {
                if (error != nullptr) {
                    *error = "profile '" + id + "': invalid displaymode: " + *raw;
                }
                return false;
            }
        } else if (doc.has(section.name, "spanalldisplays")) {
            profile.displayMode = profile.spanAllDisplays ? DisplayMode::Combined : DisplayMode::One;
        }
        std::string validationError;
        if (!validateProfile(profile, validationError)) {
            if (error != nullptr) {
                *error = "profile '" + id + "': " + validationError;
            }
            return false;
        }
        if (parsed.find(profile.id) != nullptr) {
            if (error != nullptr) {
                *error = "duplicate profile id '" + profile.id + "'";
            }
            return false;
        }
        parsed.profiles_.push_back(std::move(profile));
    }
    if (parsed.profiles_.empty()) {
        if (error != nullptr) {
            *error = "no profiles found";
        }
        return false;
    }
    if (!active.empty()) {
        if (parsed.find(active) == nullptr) {
            if (error != nullptr) {
                *error = "active_profile references unknown profile '" + active + "'";
            }
            return false;
        }
        parsed.activeProfileId_ = active;
    } else {
        parsed.activeProfileId_ = parsed.profiles_.front().id;
    }
    *this = std::move(parsed);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::vector<std::pair<std::string, std::string>> ProfileManager::toMoonlightSettings(const StreamProfile& profile) {
    std::vector<std::pair<std::string, std::string>> settings;
    settings.emplace_back("width", std::to_string(profile.width));
    settings.emplace_back("height", std::to_string(profile.height));
    settings.emplace_back("fps", std::to_string(profile.fps));
    settings.emplace_back("bitrate", std::to_string(profile.bitrateKbps));
    settings.emplace_back("unlockbitrate", boolString(profile.unlockBitrate));
    settings.emplace_back("yuv444", boolString(profile.enableYuv444));
    settings.emplace_back("hdr", boolString(profile.enableHdr));
    settings.emplace_back("vsync", boolString(profile.enableVsync));
    settings.emplace_back("framepacing", boolString(profile.framePacing));
    settings.emplace_back("gameopts", boolString(profile.gameOptimizations));
    settings.emplace_back("videocfg", std::string(videoCodecToString(profile.videoCodec)));
    settings.emplace_back("audiocfg", std::string(audioConfigToString(profile.audioConfig)));
    settings.emplace_back("windowmode", std::string(windowModeToString(profile.windowMode)));
    settings.emplace_back("mouseacceleration", boolString(profile.absoluteMouseMode));
    settings.emplace_back("gamepadmouse", boolString(profile.gamepadMouse));
    settings.emplace_back("swapmousebuttons", boolString(profile.swapMouseButtons));
    settings.emplace_back("swapfacebuttons", boolString(profile.swapFaceButtons));
    settings.emplace_back("reversescroll", boolString(profile.reverseScrollDirection));
    settings.emplace_back("muteonfocusloss", boolString(profile.muteOnFocusLoss));
    settings.emplace_back("capturesyskeys", std::string(captureSysKeysToString(profile.captureSysKeysMode)));
    settings.emplace_back("spanalldisplays", boolString(profile.spanAllDisplays));
    settings.emplace_back("shareclipboard", boolString(profile.shareClipboard));
    return settings;
}

std::vector<std::pair<std::string, std::string>> ProfileManager::toSunshineSettings(const StreamProfile& profile) {
    return {
        {"clipboard_sync", boolString(profile.shareClipboard)},
        {"adaptive_bitrate", boolString(profile.adaptiveBitrate)},
        {"static_screen_refinement", boolString(profile.staticScreenRefinement)},
    };
}

std::vector<std::string> ProfileManager::toMoonlightCliArguments(
    const StreamProfile& profile,
    std::string_view host,
    std::string_view appName) {
    std::vector<std::string> args;
    args.emplace_back("stream");
    args.emplace_back(std::string(host));
    args.emplace_back(std::string(appName));
    args.emplace_back("--resolution");
    args.emplace_back(std::to_string(profile.width) + "x" + std::to_string(profile.height));
    args.emplace_back("--fps");
    args.emplace_back(std::to_string(profile.fps));
    args.emplace_back("--bitrate");
    args.emplace_back(std::to_string(profile.bitrateKbps));
    args.emplace_back(profile.enableYuv444 ? "--yuv444" : "--no-yuv444");
    args.emplace_back(profile.enableHdr ? "--hdr" : "--no-hdr");
    args.emplace_back(profile.enableVsync ? "--vsync" : "--no-vsync");
    args.emplace_back(profile.framePacing ? "--frame-pacing" : "--no-frame-pacing");
    args.emplace_back(profile.gameOptimizations ? "--game-optimization" : "--no-game-optimization");
    args.emplace_back("--display-mode");
    switch (profile.windowMode) {
        case WindowMode::Fullscreen:
            args.emplace_back("fullscreen");
            break;
        case WindowMode::FullscreenDesktop:
            args.emplace_back("borderless");
            break;
        case WindowMode::Windowed:
            args.emplace_back("windowed");
            break;
    }
    args.emplace_back("--audio-config");
    switch (profile.audioConfig) {
        case AudioConfig::Stereo:
            args.emplace_back("stereo");
            break;
        case AudioConfig::Surround51:
            args.emplace_back("5.1-surround");
            break;
        case AudioConfig::Surround71:
            args.emplace_back("7.1-surround");
            break;
    }
    args.emplace_back("--capture-system-keys");
    switch (profile.captureSysKeysMode) {
        case CaptureSysKeysMode::Off:
            args.emplace_back("never");
            break;
        case CaptureSysKeysMode::Fullscreen:
            args.emplace_back("fullscreen");
            break;
        case CaptureSysKeysMode::Always:
            args.emplace_back("always");
            break;
    }
    args.emplace_back("--video-codec");
    switch (profile.videoCodec) {
        case VideoCodec::Auto:
            args.emplace_back("auto");
            break;
        case VideoCodec::ForceH264:
            args.emplace_back("H.264");
            break;
        case VideoCodec::ForceHevc:
            args.emplace_back("HEVC");
            break;
        case VideoCodec::ForceAv1:
            args.emplace_back("AV1");
            break;
    }
    // State these always. Otherwise Moonlight uses its own saved settings, where the
    // clipboard and the desktop mouse are off by default.
    args.emplace_back(profile.shareClipboard ? "--clipboard" : "--no-clipboard");
    args.emplace_back(profile.absoluteMouseMode ? "--absolute-mouse" : "--no-absolute-mouse");
    if (profile.swapMouseButtons) {
        args.emplace_back("--mouse-buttons-swap");
    }
    if (profile.reverseScrollDirection) {
        args.emplace_back("--reverse-scroll-direction");
    }
    if (profile.swapFaceButtons) {
        args.emplace_back("--swap-gamepad-buttons");
    }
    if (profile.muteOnFocusLoss) {
        args.emplace_back("--mute-on-focus-loss");
    }
    return args;
}

std::string formatServicesArgument(const StreamServiceOptions& services) {
    std::string result;
    auto append = [&result](const char* name, std::uint16_t port) {
        if (port == 0) {
            return;
        }
        if (!result.empty()) {
            result.push_back(';');
        }
        result += name;
        result.push_back('=');
        result += std::to_string(port);
    };
    if (services.drive) {
        append("drive", services.drivePort);
    }
    if (services.print) {
        append("print", services.printPort);
    }
    if (services.mic) {
        append("mic", services.micPort);
    }
    return result;
}

std::vector<std::string> buildStreamCommandArguments(
    const StreamProfile& profile,
    const StreamCommandOptions& options) {
    std::vector<std::string> args = ProfileManager::toMoonlightCliArguments(
        profile, options.host, options.appName.empty() ? std::string_view("Desktop") : std::string_view(options.appName));
    args.emplace_back("--displays");
    args.emplace_back(std::string(displayModeToString(options.displayMode)));
    if (!options.hotkeys.empty()) {
        args.emplace_back("--hotkeys");
        args.emplace_back(options.hotkeys);
    }
    const std::string servicesArg = formatServicesArgument(options.services);
    if (!servicesArg.empty()) {
        args.emplace_back("--services");
        args.emplace_back(servicesArg);
    }
    return args;
}

std::vector<std::string> buildPairCommandArguments(
    std::string_view host,
    std::string_view pin) {
    std::vector<std::string> args;
    args.emplace_back("pair");
    args.emplace_back(std::string(host));
    if (!pin.empty()) {
        args.emplace_back("--pin");
        args.emplace_back(std::string(pin));
    }
    return args;
}

}  // namespace seconddesk::core
