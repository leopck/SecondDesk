#include "core/hotkey_manager.h"
#include "core/ini.h"
#include "core/plugin_registry.h"
#include "core/profile_manager.h"
#include "core/sunshine_controller.h"

#include <cstdio>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

int g_checks = 0;
int g_failures = 0;

std::string toText(const std::string& value) {
    return value;
}

std::string toText(std::string_view value) {
    return std::string(value);
}

template <typename T>
std::string toText(const T& value) {
    std::ostringstream stream;
    stream << value;
    return stream.str();
}

template <typename A, typename B>
void checkEqual(const A& actual, const B& expected, const char* expression, const char* file, int line) {
    ++g_checks;
    if (!(actual == expected)) {
        ++g_failures;
        std::cerr << "FAIL " << file << ":" << line << ": " << expression << "\n"
                  << "  actual:   " << toText(actual) << "\n"
                  << "  expected: " << toText(expected) << "\n";
    }
}

void checkTrue(bool condition, const char* expression, const char* file, int line) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::cerr << "FAIL " << file << ":" << line << ": " << expression << "\n";
    }
}

#define CHECK_EQ(actual, expected) checkEqual((actual), (expected), #actual " == " #expected, __FILE__, __LINE__)
#define CHECK_TRUE(expr) checkTrue(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

using namespace seconddesk::core;

void testIniDocument() {
    IniDocument doc;
    doc.set("streamsettings", "width", "1920");
    doc.set("streamsettings", "shareclipboard", "true");
    doc.set("launcher", "active_profile", "productivity-444");
    CHECK_TRUE(doc.has("streamsettings", "width"));
    CHECK_TRUE(!doc.has("streamsettings", "height"));
    CHECK_EQ(doc.getOr("streamsettings", "width", "0"), std::string("1920"));
    CHECK_EQ(doc.getOr("streamsettings", "height", "1080"), std::string("1080"));

    doc.set("streamsettings", "width", "2560");
    CHECK_EQ(doc.getOr("streamsettings", "width", ""), std::string("2560"));
    CHECK_EQ(doc.sections().size(), static_cast<std::size_t>(2));

    CHECK_TRUE(doc.remove("streamsettings", "shareclipboard"));
    CHECK_TRUE(!doc.remove("streamsettings", "shareclipboard"));

    const std::string serialized = doc.serialize();
    IniDocument parsed;
    std::string error;
    CHECK_TRUE(IniDocument::parse(serialized, parsed, error));
    CHECK_EQ(error, std::string());
    CHECK_EQ(parsed.getOr("streamsettings", "width", ""), std::string("2560"));
    CHECK_EQ(parsed.getOr("launcher", "active_profile", ""), std::string("productivity-444"));

    // Comments, CRLF, BOM, and values containing '='.
    const std::string withBom = std::string("\xEF\xBB\xBF") +
                                "# comment\r\n; another comment\r\n\r\n[section]\r\nkey=value=with=equals\r\n";
    IniDocument parsedBom;
    CHECK_TRUE(IniDocument::parse(withBom, parsedBom, error));
    CHECK_EQ(parsedBom.getOr("section", "key", ""), std::string("value=with=equals"));

    // Top-level keys before any section.
    IniDocument topLevel;
    CHECK_TRUE(IniDocument::parse("standalone=1\n[section]\na=b\n", topLevel, error));
    CHECK_EQ(topLevel.getOr("", "standalone", ""), std::string("1"));

    IniDocument bad;
    CHECK_TRUE(!IniDocument::parse("not a key value pair\n", bad, error));
    CHECK_TRUE(!error.empty());
    CHECK_TRUE(!IniDocument::parse("[broken\nkey=value\n", bad, error));
    CHECK_TRUE(!IniDocument::parse("[ok]\n=value\n", bad, error));

    bool flag = false;
    CHECK_TRUE(parseBoolText("YES", flag));
    CHECK_TRUE(flag);
    CHECK_TRUE(parseBoolText(" off ", flag));
    CHECK_TRUE(!flag);
    CHECK_TRUE(!parseBoolText("maybe", flag));
}

void testProfileManager() {
    ProfileManager manager;
    CHECK_EQ(manager.profiles().size(), static_cast<std::size_t>(2));
    CHECK_EQ(manager.activeProfileId(), std::string(kProductivityProfileId));

    const StreamProfile* productivity = manager.find(kProductivityProfileId);
    const StreamProfile* gaming = manager.find(kGamingProfileId);
    CHECK_TRUE(productivity != nullptr);
    CHECK_TRUE(gaming != nullptr);
    if (productivity != nullptr && gaming != nullptr) {
        CHECK_TRUE(productivity->enableYuv444);
        CHECK_TRUE(productivity->shareClipboard);
        CHECK_TRUE(productivity->spanAllDisplays);
        CHECK_TRUE(productivity->staticScreenRefinement);
        CHECK_EQ(productivity->name, std::string(kProductivityProfileName));
        CHECK_TRUE(!gaming->enableYuv444);
        CHECK_TRUE(gaming->framePacing);
        CHECK_TRUE(gaming->gameOptimizations);
        CHECK_TRUE(!gaming->shareClipboard);
        CHECK_TRUE(!gaming->spanAllDisplays);
        CHECK_TRUE(!gaming->staticScreenRefinement);
        CHECK_EQ(gaming->name, std::string(kGamingProfileName));
    }

    std::string error;
    for (const StreamProfile& profile : manager.profiles()) {
        CHECK_TRUE(ProfileManager::validateProfile(profile, error));
        CHECK_EQ(error, std::string());
    }

    // Serialize and reload.
    const std::string serialized = manager.serialize();
    ProfileManager reloaded;
    CHECK_TRUE(reloaded.loadFromString(serialized, &error));
    CHECK_EQ(reloaded.profiles().size(), static_cast<std::size_t>(2));
    CHECK_EQ(reloaded.activeProfileId(), std::string(kProductivityProfileId));
    const StreamProfile* reloadedProductivity = reloaded.find(kProductivityProfileId);
    CHECK_TRUE(reloadedProductivity != nullptr);
    if (reloadedProductivity != nullptr && productivity != nullptr) {
        CHECK_EQ(reloadedProductivity->width, productivity->width);
        CHECK_EQ(reloadedProductivity->height, productivity->height);
        CHECK_EQ(reloadedProductivity->bitrateKbps, productivity->bitrateKbps);
        CHECK_EQ(reloadedProductivity->enableYuv444, productivity->enableYuv444);
        CHECK_EQ(reloadedProductivity->shareClipboard, productivity->shareClipboard);
        CHECK_EQ(reloadedProductivity->spanAllDisplays, productivity->spanAllDisplays);
        CHECK_EQ(reloadedProductivity->description, productivity->description);
    }

    // Custom profile update, active selection, and removal.
    StreamProfile custom;
    custom.id = "custom-1080p";
    custom.name = "Custom 1080p";
    custom.description = "Test profile";
    custom.width = 1920;
    custom.height = 1080;
    custom.fps = 120;
    custom.bitrateKbps = 30000;
    custom.videoCodec = VideoCodec::ForceHevc;
    custom.audioConfig = AudioConfig::Surround51;
    custom.windowMode = WindowMode::Windowed;
    custom.captureSysKeysMode = CaptureSysKeysMode::Off;
    CHECK_TRUE(manager.addOrUpdate(custom, &error));
    CHECK_EQ(manager.profiles().size(), static_cast<std::size_t>(3));
    CHECK_TRUE(manager.setActiveProfile("custom-1080p"));
    CHECK_EQ(manager.activeProfileId(), std::string("custom-1080p"));
    CHECK_TRUE(manager.activeProfile() != nullptr);
    CHECK_TRUE(!manager.setActiveProfile("does-not-exist"));

    custom.name = "Custom 1080p Updated";
    CHECK_TRUE(manager.addOrUpdate(custom, &error));
    CHECK_EQ(manager.profiles().size(), static_cast<std::size_t>(3));
    CHECK_EQ(manager.find("custom-1080p")->name, std::string("Custom 1080p Updated"));

    const std::string customSerialized = manager.serialize();
    ProfileManager customReloaded;
    CHECK_TRUE(customReloaded.loadFromString(customSerialized, &error));
    CHECK_EQ(customReloaded.activeProfileId(), std::string("custom-1080p"));
    const StreamProfile* customBack = customReloaded.find("custom-1080p");
    CHECK_TRUE(customBack != nullptr);
    if (customBack != nullptr) {
        CHECK_EQ(customBack->fps, 120);
        CHECK_EQ(static_cast<int>(customBack->videoCodec), static_cast<int>(VideoCodec::ForceHevc));
        CHECK_EQ(static_cast<int>(customBack->audioConfig), static_cast<int>(AudioConfig::Surround51));
        CHECK_EQ(static_cast<int>(customBack->windowMode), static_cast<int>(WindowMode::Windowed));
        CHECK_EQ(static_cast<int>(customBack->captureSysKeysMode),
                 static_cast<int>(CaptureSysKeysMode::Off));
    }

    CHECK_TRUE(manager.remove("custom-1080p"));
    CHECK_EQ(manager.activeProfileId(), std::string(kProductivityProfileId));
    CHECK_TRUE(manager.remove(kGamingProfileId));
    CHECK_EQ(manager.profiles().size(), static_cast<std::size_t>(1));
    CHECK_TRUE(!manager.remove(kProductivityProfileId));

    // Validation rejections.
    StreamProfile invalid = custom;
    invalid.id = "bad id with spaces";
    CHECK_TRUE(!ProfileManager::validateProfile(invalid, error));
    invalid = custom;
    invalid.width = 100;
    CHECK_TRUE(!ProfileManager::validateProfile(invalid, error));
    invalid = custom;
    invalid.fps = 0;
    CHECK_TRUE(!ProfileManager::validateProfile(invalid, error));
    invalid = custom;
    invalid.bitrateKbps = 100;
    CHECK_TRUE(!ProfileManager::validateProfile(invalid, error));
    invalid = custom;
    invalid.name = "   ";
    CHECK_TRUE(!ProfileManager::validateProfile(invalid, error));

    // Invalid reload inputs.
    ProfileManager rejected;
    CHECK_TRUE(!rejected.loadFromString("[launcher]\nactive_profile=missing\n", &error));
    CHECK_TRUE(!rejected.loadFromString(
        "[launcher]\nactive_profile=p1\n[profile p1]\nname=P1\nwidth=abc\n", &error));
    CHECK_TRUE(!rejected.loadFromString(
        "[launcher]\nactive_profile=p1\n[profile p1]\nname=P1\nyuv444=maybe\n", &error));
    CHECK_TRUE(!rejected.loadFromString("# empty\n", &error));

    // Moonlight and Sunshine setting maps (query fresh defaults; earlier mutations reallocated/removed).
    ProfileManager defaultsForExport;
    productivity = defaultsForExport.find(kProductivityProfileId);
    gaming = defaultsForExport.find(kGamingProfileId);
    if (productivity != nullptr) {
        const auto moonlight = ProfileManager::toMoonlightSettings(*productivity);
        bool hasWidth = false;
        bool hasYuv444 = false;
        bool hasShareClipboard = false;
        bool hasSpanDisplays = false;
        for (const auto& entry : moonlight) {
            if (entry.first == "width" && entry.second == "2560") {
                hasWidth = true;
            }
            if (entry.first == "yuv444" && entry.second == "true") {
                hasYuv444 = true;
            }
            if (entry.first == "shareclipboard" && entry.second == "true") {
                hasShareClipboard = true;
            }
            if (entry.first == "spanalldisplays" && entry.second == "true") {
                hasSpanDisplays = true;
            }
        }
        CHECK_TRUE(hasWidth);
        CHECK_TRUE(hasYuv444);
        CHECK_TRUE(hasShareClipboard);
        CHECK_TRUE(hasSpanDisplays);

        const auto sunshine = ProfileManager::toSunshineSettings(*productivity);
        CHECK_EQ(sunshine.size(), static_cast<std::size_t>(3));
        CHECK_EQ(sunshine[0].first, std::string("clipboard_sync"));
        CHECK_EQ(sunshine[0].second, std::string("true"));
        CHECK_EQ(sunshine[1].first, std::string("adaptive_bitrate"));
        CHECK_EQ(sunshine[2].first, std::string("static_screen_refinement"));

        const std::vector<std::string> cli =
            ProfileManager::toMoonlightCliArguments(*productivity, "192.168.1.20");
        CHECK_EQ(cli.size(), static_cast<std::size_t>(22));
        CHECK_EQ(cli[0], std::string("stream"));
        CHECK_EQ(cli[1], std::string("192.168.1.20"));
        CHECK_EQ(cli[2], std::string("Desktop"));
        CHECK_EQ(cli[3], std::string("--resolution"));
        CHECK_EQ(cli[4], std::string("2560x1440"));
        CHECK_EQ(cli[6], std::string("60"));
        CHECK_EQ(cli[8], std::string("50000"));
        CHECK_EQ(cli[9], std::string("--yuv444"));
        CHECK_EQ(cli[10], std::string("--no-hdr"));
        CHECK_EQ(cli[11], std::string("--vsync"));
        CHECK_EQ(cli[13], std::string("--no-game-optimization"));
        CHECK_EQ(cli[14], std::string("--display-mode"));
        CHECK_EQ(cli[15], std::string("borderless"));
        CHECK_EQ(cli[16], std::string("--audio-config"));
        CHECK_EQ(cli[17], std::string("stereo"));
        CHECK_EQ(cli[18], std::string("--capture-system-keys"));
        CHECK_EQ(cli[19], std::string("fullscreen"));
        CHECK_EQ(cli[20], std::string("--video-codec"));
        CHECK_EQ(cli[21], std::string("auto"));
    }
    if (gaming != nullptr) {
        const std::vector<std::string> cli =
            ProfileManager::toMoonlightCliArguments(*gaming, "host.local");
        CHECK_TRUE(cli[9] == "--no-yuv444");
        CHECK_TRUE(cli[11] == "--no-vsync");
        CHECK_TRUE(cli[12] == "--frame-pacing");
        CHECK_TRUE(cli[13] == "--game-optimization");
        CHECK_TRUE(cli[15] == "fullscreen");
        CHECK_TRUE(cli[19] == "always");
    }
}

void testHotkeyManager() {
    CHECK_EQ(kHotkeyActionCount, static_cast<std::size_t>(12));
    CHECK_EQ(hotkeyActionKey(HotkeyAction::Hud), std::string_view("hud"));
    HotkeyManager manager;
    CHECK_EQ(manager.presetId(), std::string("seconddesk-simple"));
    CHECK_TRUE(manager.chord(HotkeyAction::ToggleMouseMode).has_value());
    CHECK_EQ(formatHotkeyChord(*manager.chord(HotkeyAction::ToggleMouseMode)),
             std::string("Ctrl+Alt+M"));
    CHECK_EQ(manager.findConflicts().size(), static_cast<std::size_t>(0));

    std::string error;
    CHECK_TRUE(manager.loadPreset("moonlight-legacy", &error));
    CHECK_EQ(formatHotkeyChord(*manager.chord(HotkeyAction::ToggleMouseMode)),
             std::string("Ctrl+Alt+Shift+M"));
    CHECK_EQ(formatHotkeyChord(*manager.chord(HotkeyAction::Quit)),
             std::string("Ctrl+Alt+Shift+Q"));
    CHECK_EQ(formatHotkeyChord(*manager.chord(HotkeyAction::QuitAndExit)),
             std::string("Ctrl+Alt+Shift+E"));
    CHECK_EQ(formatHotkeyChord(*manager.chord(HotkeyAction::ToggleKeyboardGrab)),
             std::string("Ctrl+Alt+Shift+K"));
    CHECK_EQ(formatHotkeyChord(*manager.chord(HotkeyAction::Hud)),
             std::string("Ctrl+Alt+Shift+H"));

    CHECK_TRUE(manager.loadPreset("seconddesk-alt", &error));
    CHECK_EQ(formatHotkeyChord(*manager.chord(HotkeyAction::PasteText)), std::string("Alt+V"));
    CHECK_TRUE(!manager.loadPreset("no-such-preset", &error));
    CHECK_TRUE(!error.empty());

    // Chord parser/serializer normalization and validation.
    HotkeyChord chord;
    CHECK_TRUE(parseHotkeyChord("shift + ctrl + m", chord, &error));
    CHECK_EQ(formatHotkeyChord(chord), std::string("Ctrl+Shift+M"));
    CHECK_EQ(chord.modifiers, static_cast<std::uint8_t>(ModCtrl | ModShift));
    CHECK_EQ(chord.key, std::string("M"));

    CHECK_TRUE(parseHotkeyChord("ALT+F2", chord, &error));
    CHECK_EQ(formatHotkeyChord(chord), std::string("Alt+F2"));
    CHECK_TRUE(parseHotkeyChord("Control+Meta+Space", chord, &error));
    CHECK_EQ(formatHotkeyChord(chord), std::string("Ctrl+Win+Space"));
    CHECK_TRUE(parseHotkeyChord("Win+Shift+PageDown", chord, &error));
    CHECK_EQ(formatHotkeyChord(chord), std::string("Shift+Win+PageDown"));
    CHECK_TRUE(parseHotkeyChord("Ctrl+Alt+7", chord, &error));
    CHECK_EQ(formatHotkeyChord(chord), std::string("Ctrl+Alt+7"));
    CHECK_TRUE(parseHotkeyChord("Ctrl+Alt+F12", chord, &error));
    CHECK_EQ(formatHotkeyChord(chord), std::string("Ctrl+Alt+F12"));
    CHECK_TRUE(parseHotkeyChord("F9", chord, &error));
    CHECK_EQ(formatHotkeyChord(chord), std::string("F9"));
    CHECK_TRUE(parseHotkeyChord("f24", chord, &error));
    CHECK_EQ(formatHotkeyChord(chord), std::string("F24"));

    CHECK_TRUE(!parseHotkeyChord("", chord, &error));
    CHECK_TRUE(!parseHotkeyChord("M", chord, &error));
    CHECK_TRUE(!parseHotkeyChord("Ctrl+Alt", chord, &error));
    CHECK_TRUE(!parseHotkeyChord("Ctrl+Control+M", chord, &error));
    CHECK_TRUE(!parseHotkeyChord("Ctrl+A+B", chord, &error));
    CHECK_TRUE(!parseHotkeyChord("Ctrl+Alt+NotAKey", chord, &error));
    CHECK_TRUE(!parseHotkeyChord("Ctrl++M", chord, &error));
    CHECK_TRUE(!parseHotkeyChord("Ctrl+Alt+Delete", chord, &error));
    CHECK_TRUE(!parseHotkeyChord("Ctrl+Alt+F25", chord, &error));
    CHECK_TRUE(!parseHotkeyChord("F25", chord, &error));

    // Customization, conflicts, and clear.
    CHECK_TRUE(manager.setChord(HotkeyAction::UngrabInput, "Alt+M", &error));
    CHECK_EQ(manager.findConflicts().size(), static_cast<std::size_t>(1));
    CHECK_TRUE(manager.findConflicts()[0].first == HotkeyAction::ToggleMouseMode ||
               manager.findConflicts()[0].second == HotkeyAction::ToggleMouseMode);
    CHECK_TRUE(manager.setChord(HotkeyAction::UngrabInput, "Alt+F2", &error));
    CHECK_EQ(manager.findConflicts().size(), static_cast<std::size_t>(0));
    CHECK_TRUE(manager.clearChord(HotkeyAction::ToggleStatsOverlay));
    CHECK_TRUE(!manager.isEnabled(HotkeyAction::ToggleStatsOverlay));
    CHECK_TRUE(!manager.setChord(HotkeyAction::Quit, "NotAChord", &error));

    // Launcher settings round-trip including cleared actions.
    std::string ini = "[streamsettings]\n";
    for (const auto& entry : manager.toStreamSettings()) {
        ini += entry.first + "=" + entry.second + "\n";
    }
    CHECK_TRUE(ini.find("hotkey_mousemode=Alt+M") != std::string::npos);
    CHECK_TRUE(ini.find("hotkey_ungrab=Alt+F2") != std::string::npos);
    CHECK_TRUE(ini.find("hotkey_stats=") != std::string::npos);
    CHECK_EQ(manager.toCommandLineArgument(),
             std::string("quit=Alt+Q;ungrab=Alt+F2;fullscreen=Alt+X;stats=;mousemode=Alt+M;cursor=Alt+C;"
                         "minimize=Alt+D;pastetext=Alt+V;regionlock=Alt+L;quitexit=Alt+E;keyboardgrab=Alt+K;"
                         "hud=Alt+H"));

    HotkeyManager reloaded;
    CHECK_TRUE(reloaded.loadFromIni(ini, &error));
    CHECK_EQ(formatHotkeyChord(*reloaded.chord(HotkeyAction::ToggleMouseMode)), std::string("Alt+M"));
    CHECK_EQ(formatHotkeyChord(*reloaded.chord(HotkeyAction::UngrabInput)), std::string("Alt+F2"));
    CHECK_TRUE(!reloaded.isEnabled(HotkeyAction::ToggleStatsOverlay));

    // Compact [hotkeys] syntax and malformed input.
    HotkeyManager compact;
    CHECK_TRUE(compact.loadFromIni("[hotkeys]\nquit=Ctrl+Alt+Q\npastetext=Alt+V\n", &error));
    CHECK_EQ(formatHotkeyChord(*compact.chord(HotkeyAction::Quit)), std::string("Ctrl+Alt+Q"));
    CHECK_EQ(formatHotkeyChord(*compact.chord(HotkeyAction::PasteText)), std::string("Alt+V"));
    CHECK_EQ(formatHotkeyChord(*compact.chord(HotkeyAction::ToggleMouseMode)), std::string("Ctrl+Alt+M"));

    // RC6 action names load correctly and only contract names are saved.
    HotkeyManager migrated;
    CHECK_TRUE(migrated.loadFromIni(
        "[streamsettings]\nhotkey_toggle_mouse_mode=Alt+M\nhotkey_ungrab_input=Alt+F2\n", &error));
    std::string migratedText;
    for (const auto& entry : migrated.toStreamSettings()) {
        migratedText += entry.first + "=" + entry.second + "\n";
    }
    CHECK_TRUE(migratedText.find("hotkey_mousemode=Alt+M") != std::string::npos);
    CHECK_TRUE(migratedText.find("hotkey_ungrab=Alt+F2") != std::string::npos);
    CHECK_TRUE(migratedText.find("hotkey_toggle_mouse_mode") == std::string::npos);
    CHECK_TRUE(migratedText.find("hotkey_ungrab_input") == std::string::npos);

    HotkeyManager bad;
    CHECK_TRUE(!bad.loadFromIni("[streamsettings]\nhotkey_quit=NoModifier\n", &error));
    CHECK_TRUE(!error.empty());
    CHECK_TRUE(!bad.loadFromIni("not ini", &error));

    // Unknown hotkey action ids are ignored for forward compatibility.
    HotkeyManager future;
    CHECK_TRUE(future.loadFromIni("[hotkeys]\nfuture_action=Ctrl+Alt+F9\n", &error));
}

class FakeSunshineBackend final : public SunshineServiceBackend {
public:
    SunshineStatus state;
    ServiceOperationResult nextStart;
    ServiceOperationResult nextStop;
    ServiceOperationResult nextRestart;
    int startCalls = 0;
    int stopCalls = 0;
    int restartCalls = 0;
    int openCalls = 0;
    std::string url = "https://127.0.0.1:47990";

    SunshineStatus queryService() override {
        return state;
    }
    ServiceOperationResult start() override {
        ++startCalls;
        return nextStart;
    }
    ServiceOperationResult stop() override {
        ++stopCalls;
        return nextStop;
    }
    ServiceOperationResult restart() override {
        ++restartCalls;
        return nextRestart;
    }
    std::string webUiUrl() const override {
        return url;
    }
    bool openWebUi(std::string* error) override {
        ++openCalls;
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
};

class FakeHttpsProbe final : public LocalHttpsProbe {
public:
    Result result;
    int calls = 0;
    std::string lastUrl;
    int lastTimeoutMs = 0;

    Result probe(const std::string& url, int timeoutMs) override {
        ++calls;
        lastUrl = url;
        lastTimeoutMs = timeoutMs;
        return result;
    }
};

void testSunshineController() {
    CHECK_EQ(SunshineStatusController::defaultWebUiUrl(), std::string("https://127.0.0.1:47990"));
    CHECK_EQ(SunshineStatusController::defaultWebUiUrl(8080), std::string("https://127.0.0.1:8080"));
    CHECK_EQ(SunshineStatusController::defaultWebUiUrl(-1), std::string("https://127.0.0.1:47990"));

    CHECK_TRUE(parseScmServiceState(1) == ServiceState::Stopped);
    CHECK_TRUE(parseScmServiceState(2) == ServiceState::StartPending);
    CHECK_TRUE(parseScmServiceState(3) == ServiceState::StopPending);
    CHECK_TRUE(parseScmServiceState(4) == ServiceState::Running);
    CHECK_TRUE(parseScmServiceState(5) == ServiceState::ContinuePending);
    CHECK_TRUE(parseScmServiceState(6) == ServiceState::PausePending);
    CHECK_TRUE(parseScmServiceState(7) == ServiceState::Paused);
    CHECK_TRUE(parseScmServiceState(0) == ServiceState::Unknown);
    CHECK_TRUE(parseScmServiceState(99) == ServiceState::Unknown);
    CHECK_EQ(serviceStateToString(ServiceState::Running), std::string_view("running"));
    CHECK_EQ(serviceStateToString(ServiceState::NotFound), std::string_view("not_installed"));

    CHECK_TRUE(SunshineStatusController::deriveHealth(ServiceState::Running, true) == SunshineHealth::Ready);
    CHECK_TRUE(SunshineStatusController::deriveHealth(ServiceState::Running, false) ==
               SunshineHealth::WebUiUnreachable);
    CHECK_TRUE(SunshineStatusController::deriveHealth(ServiceState::Stopped, true) ==
               SunshineHealth::ServiceDown);
    CHECK_TRUE(SunshineStatusController::deriveHealth(ServiceState::NotFound, false) ==
               SunshineHealth::ServiceDown);
    CHECK_TRUE(SunshineStatusController::deriveHealth(ServiceState::StartPending, true) ==
               SunshineHealth::Unknown);

    FakeSunshineBackend backend;
    FakeHttpsProbe probe;
    SunshineStatusController controller(backend, probe);

    // Stopped service: no HTTPS probe.
    backend.state.service = ServiceState::Stopped;
    SunshineStatus status = controller.refresh();
    CHECK_TRUE(status.health == SunshineHealth::ServiceDown);
    CHECK_EQ(probe.calls, 0);
    CHECK_EQ(status.summary(), std::string("Host service stopped"));

    // Not installed.
    backend.state.service = ServiceState::NotFound;
    status = controller.refresh();
    CHECK_EQ(status.summary(), std::string("Host service not installed"));

    // Running and reachable.
    backend.state.service = ServiceState::Running;
    probe.result.reachable = true;
    probe.result.statusCode = 200;
    probe.result.version = "Sunshine productivity-test";
    status = controller.refresh();
    CHECK_EQ(probe.calls, 1);
    CHECK_EQ(probe.lastUrl, std::string("https://127.0.0.1:47990"));
    CHECK_TRUE(probe.lastTimeoutMs > 0);
    CHECK_TRUE(status.httpsReachable);
    CHECK_TRUE(status.health == SunshineHealth::Ready);
    CHECK_TRUE(status.summary().find("ready") != std::string::npos);
    CHECK_TRUE(status.summary().find("productivity-test") != std::string::npos);

    // Running but unreachable.
    probe.result = LocalHttpsProbe::Result{};
    probe.result.reachable = false;
    probe.result.error = "connection refused";
    status = controller.refresh();
    CHECK_EQ(probe.calls, 2);
    CHECK_TRUE(status.health == SunshineHealth::WebUiUnreachable);
    CHECK_TRUE(status.summary().find("not reachable") != std::string::npos);

    // Operations propagate results and refresh status.
    backend.state.service = ServiceState::Stopped;
    backend.nextStart.ok = true;
    backend.nextStart.elevationRequired = true;
    backend.nextStart.message = "elevation required";
    ServiceOperationResult startResult = controller.startHost();
    CHECK_EQ(backend.startCalls, 1);
    CHECK_TRUE(startResult.ok);
    CHECK_TRUE(startResult.elevationRequired);
    CHECK_EQ(startResult.message, std::string("elevation required"));
    CHECK_TRUE(controller.lastStatus().health == SunshineHealth::ServiceDown);

    backend.nextStop.ok = false;
    backend.nextStop.message = "denied";
    ServiceOperationResult stopResult = controller.stopHost();
    CHECK_EQ(backend.stopCalls, 1);
    CHECK_TRUE(!stopResult.ok);
    CHECK_EQ(stopResult.message, std::string("denied"));

    backend.nextRestart.ok = true;
    ServiceOperationResult restartResult = controller.restartHost();
    CHECK_EQ(backend.restartCalls, 1);
    CHECK_TRUE(restartResult.ok);

    std::string error;
    CHECK_TRUE(controller.openWebUi(&error));
    CHECK_EQ(backend.openCalls, 1);
    CHECK_EQ(error, std::string());
}

void testPluginRegistry() {
    PluginRegistry registry;
    CHECK_EQ(registry.plugins().size(), static_cast<std::size_t>(5));
    CHECK_EQ(registry.drivers().size(), static_cast<std::size_t>(4));

    // Unique ids and non-empty metadata.
    for (std::size_t i = 0; i < registry.plugins().size(); ++i) {
        const PluginTool& tool = registry.plugins()[i];
        CHECK_TRUE(!tool.id.empty());
        CHECK_TRUE(!tool.displayName.empty());
        CHECK_TRUE(!tool.executable.empty());
        CHECK_TRUE(!tool.summary.empty());
        CHECK_TRUE(!tool.usage.empty());
        CHECK_TRUE(!tool.limitation.empty());
        CHECK_TRUE(tool.executable.find(".exe") != std::string::npos);
        for (std::size_t j = i + 1; j < registry.plugins().size(); ++j) {
            CHECK_TRUE(tool.id != registry.plugins()[j].id);
        }
    }
    for (std::size_t i = 0; i < registry.drivers().size(); ++i) {
        const DriverAddon& driver = registry.drivers()[i];
        CHECK_TRUE(!driver.id.empty());
        CHECK_TRUE(!driver.displayName.empty());
        CHECK_TRUE(driver.upstreamUrl.rfind("https://github.com/", 0) == 0);
        CHECK_TRUE(!driver.licenseName.empty());
        CHECK_TRUE(!driver.sourceUrl.empty());
        CHECK_TRUE(!driver.bundled);
        CHECK_TRUE(!driver.summary.empty());
        for (std::size_t j = i + 1; j < registry.drivers().size(); ++j) {
            CHECK_TRUE(driver.id != registry.drivers()[j].id);
        }
    }

    // Phases 2, 3, and 4 are represented.
    bool hasPhase2 = false;
    bool hasPhase3 = false;
    bool hasPhase4 = false;
    for (const PluginTool& tool : registry.plugins()) {
        hasPhase2 = hasPhase2 || tool.phase == PluginPhase::Phase2;
        hasPhase3 = hasPhase3 || tool.phase == PluginPhase::Phase3;
        hasPhase4 = hasPhase4 || tool.phase == PluginPhase::Phase4;
    }
    CHECK_TRUE(hasPhase2);
    CHECK_TRUE(hasPhase3);
    CHECK_TRUE(hasPhase4);

    CHECK_TRUE(registry.findPlugin("webdav-bridge") != nullptr);
    CHECK_TRUE(registry.findPlugin("print-relay") != nullptr);
    CHECK_TRUE(registry.findPlugin("mic-bridge") != nullptr);
    CHECK_TRUE(registry.findPlugin("driver-manager") != nullptr);
    CHECK_TRUE(registry.findPlugin("curtain-mode") != nullptr);
    CHECK_TRUE(registry.findPlugin("remoteapp") == nullptr);
    CHECK_TRUE(!registry.findPlugin("webdav-bridge")->launchable);
    CHECK_TRUE(!registry.findPlugin("print-relay")->launchable);
    CHECK_TRUE(!registry.findPlugin("mic-bridge")->launchable);
    CHECK_TRUE(registry.findPlugin("driver-manager")->launchable);
    CHECK_TRUE(registry.findPlugin("curtain-mode")->launchable);
    CHECK_TRUE(registry.findPlugin("missing") == nullptr);
    CHECK_TRUE(registry.findDriver("usbipd-win") != nullptr);
    CHECK_TRUE(registry.findDriver("usbip-win2") != nullptr);
    CHECK_TRUE(registry.findDriver("sudovda") != nullptr);
    CHECK_TRUE(registry.findDriver("winfsp") != nullptr);
    CHECK_TRUE(registry.findDriver("missing") == nullptr);

    // Role rules and USB/IP direction enforcement.
    CHECK_TRUE(roleIncludesClient(InstallRole::Workstation));
    CHECK_TRUE(roleIncludesHost(InstallRole::Workstation));
    CHECK_TRUE(roleIncludesClient(InstallRole::ClientOnly));
    CHECK_TRUE(!roleIncludesHost(InstallRole::ClientOnly));
    CHECK_TRUE(!roleIncludesClient(InstallRole::HostOnly));
    CHECK_TRUE(roleIncludesHost(InstallRole::HostOnly));

    // DriverManager allow matrix (client / host / workstation):
    //   sudovda      no / yes / yes
    //   usbipd-win   yes / no / no
    //   usbip-win2   no / yes / no
    //   winfsp       yes / no / yes
    CHECK_TRUE(!registry.driverAllowedOnRole("sudovda", InstallRole::ClientOnly));
    CHECK_TRUE(registry.driverAllowedOnRole("sudovda", InstallRole::HostOnly));
    CHECK_TRUE(registry.driverAllowedOnRole("sudovda", InstallRole::Workstation));
    CHECK_TRUE(registry.driverAllowedOnRole("usbipd-win", InstallRole::ClientOnly));
    CHECK_TRUE(!registry.driverAllowedOnRole("usbipd-win", InstallRole::HostOnly));
    CHECK_TRUE(!registry.driverAllowedOnRole("usbipd-win", InstallRole::Workstation));
    CHECK_TRUE(!registry.driverAllowedOnRole("usbip-win2", InstallRole::ClientOnly));
    CHECK_TRUE(registry.driverAllowedOnRole("usbip-win2", InstallRole::HostOnly));
    CHECK_TRUE(!registry.driverAllowedOnRole("usbip-win2", InstallRole::Workstation));
    CHECK_TRUE(registry.driverAllowedOnRole("winfsp", InstallRole::ClientOnly));
    CHECK_TRUE(!registry.driverAllowedOnRole("winfsp", InstallRole::HostOnly));
    CHECK_TRUE(registry.driverAllowedOnRole("winfsp", InstallRole::Workstation));
    CHECK_TRUE(!registry.driverAllowedOnRole("unknown", InstallRole::Workstation));

    CHECK_EQ(registry.driversForRole(InstallRole::ClientOnly).size(), static_cast<std::size_t>(2));
    CHECK_EQ(registry.driversForRole(InstallRole::HostOnly).size(), static_cast<std::size_t>(2));
    CHECK_EQ(registry.driversForRole(InstallRole::Workstation).size(), static_cast<std::size_t>(2));
    CHECK_TRUE(registry.pluginsForRole(InstallRole::HostOnly).size() ==
               registry.plugins().size());
    CHECK_TRUE(registry.pluginsForRole(InstallRole::ClientOnly).size() <
               registry.plugins().size());

    // Role parsing.
    CHECK_TRUE(parseInstallRole("workstation") == InstallRole::Workstation);
    CHECK_TRUE(parseInstallRole("CLIENT") == InstallRole::ClientOnly);
    CHECK_TRUE(parseInstallRole("host-only") == InstallRole::HostOnly);
    CHECK_TRUE(!parseInstallRole("bogus").has_value());
    CHECK_EQ(installRoleToString(InstallRole::ClientOnly), std::string_view("client"));

    // Driver manager command line construction.
    std::vector<std::string> args;
    std::string error;
    // SecondDeskDriverManager accepts one --select per invocation.
    CHECK_TRUE(!registry.buildDriverManagerArguments(
        InstallRole::Workstation, {"sudovda", "winfsp"}, args, &error));
    CHECK_TRUE(!error.empty());
    CHECK_TRUE(args.empty());
    CHECK_TRUE(registry.buildDriverManagerArguments(
        InstallRole::Workstation, {"sudovda"}, args, &error));
    CHECK_EQ(args.size(), static_cast<std::size_t>(5));
    CHECK_EQ(args[0], std::string("--mere-aggregate"));
    CHECK_EQ(args[1], std::string("--role"));
    CHECK_EQ(args[2], std::string("workstation"));
    CHECK_EQ(args[3], std::string("--select"));
    CHECK_EQ(args[4], std::string("sudovda"));
    CHECK_TRUE(registry.buildDriverManagerArguments(
        InstallRole::Workstation, {"winfsp"}, args, &error));
    CHECK_EQ(args.size(), static_cast<std::size_t>(5));
    CHECK_EQ(args[4], std::string("winfsp"));

    // USB/IP direction is strict: USB add-ons require Client Only / Host Only.
    CHECK_TRUE(!registry.buildDriverManagerArguments(
        InstallRole::HostOnly, {"usbipd-win"}, args, &error));
    CHECK_TRUE(!error.empty());
    CHECK_TRUE(args.empty());
    CHECK_TRUE(!registry.buildDriverManagerArguments(
        InstallRole::ClientOnly, {"usbip-win2"}, args, &error));
    CHECK_TRUE(!registry.buildDriverManagerArguments(
        InstallRole::Workstation, {"usbipd-win"}, args, &error));
    CHECK_TRUE(!registry.buildDriverManagerArguments(
        InstallRole::Workstation, {"usbip-win2"}, args, &error));
    CHECK_TRUE(!registry.buildDriverManagerArguments(
        InstallRole::ClientOnly, {"sudovda"}, args, &error));
    CHECK_TRUE(!registry.buildDriverManagerArguments(
        InstallRole::HostOnly, {"winfsp"}, args, &error));
    CHECK_TRUE(!registry.buildDriverManagerArguments(
        InstallRole::Workstation, {"no-such-driver"}, args, &error));
    CHECK_TRUE(registry.buildDriverManagerArguments(InstallRole::ClientOnly, {}, args, &error));
    CHECK_EQ(args.size(), static_cast<std::size_t>(3));
    CHECK_TRUE(registry.buildDriverManagerArguments(
        InstallRole::ClientOnly, {"usbipd-win"}, args, &error));
    CHECK_EQ(args.size(), static_cast<std::size_t>(5));
    CHECK_TRUE(registry.buildDriverManagerArguments(
        InstallRole::HostOnly, {"usbip-win2"}, args, &error));
    CHECK_EQ(args.size(), static_cast<std::size_t>(5));
    CHECK_EQ(registry.driverManagerCommandLine(InstallRole::ClientOnly, {"usbipd-win"}),
             std::string("--mere-aggregate --role client --select usbipd-win"));
    CHECK_EQ(registry.driverManagerCommandLine(InstallRole::HostOnly, {"usbipd-win"}),
             std::string());
    CHECK_EQ(registry.driverManagerCommandLine(InstallRole::Workstation, {"sudovda"}),
             std::string("--mere-aggregate --role workstation --select sudovda"));

    // Tool availability check.
    std::string queriedPath;
    auto exists = [&queriedPath](const std::string& path) {
        queriedPath = path;
        return path.find("SecondDeskWebDav.exe") != std::string::npos;
    };
    const PluginTool* webdav = registry.findPlugin("webdav-bridge");
    CHECK_TRUE(webdav != nullptr);
    if (webdav != nullptr) {
        CHECK_TRUE(PluginRegistry::isToolAvailable(*webdav, "C:/Program Files/SecondDesk/tools", exists));
        CHECK_TRUE(queriedPath.find("SecondDeskWebDav.exe") != std::string::npos);
    }
    const PluginTool* printRelay = registry.findPlugin("print-relay");
    CHECK_TRUE(printRelay != nullptr);
    if (printRelay != nullptr) {
        CHECK_TRUE(!PluginRegistry::isToolAvailable(*printRelay, "C:/Program Files/SecondDesk/tools", exists));
    }
    if (webdav != nullptr) {
        CHECK_TRUE(!PluginRegistry::isToolAvailable(*webdav, "dir", {}));
    }
}

}  // namespace

int main() {
    try {
        testIniDocument();
        testProfileManager();
        testHotkeyManager();
        testSunshineController();
        testPluginRegistry();
    } catch (const std::exception& exception) {
        std::cerr << "Unhandled exception: " << exception.what() << "\n";
        return 1;
    } catch (...) {
        std::cerr << "Unhandled unknown exception\n";
        return 1;
    }

    if (g_failures != 0) {
        std::cerr << g_failures << " of " << g_checks << " checks failed\n";
        return 1;
    }
    std::cout << "All " << g_checks << " launcher core checks passed\n";
    return 0;
}
