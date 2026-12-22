#include "win32/win32_ui_internal.h"

#include <shellapi.h>

#include <algorithm>
#include <string>
#include <vector>

namespace seconddesk::win32 {
namespace {

using core::kHotkeyActionCount;

std::wstring onOff(bool value) {
    return value ? L"On" : L"Off";
}

std::wstring profileSummaryLine(const core::StreamProfile& profile) {
    return L"Current: " + std::to_wstring(profile.width) + L"x" + std::to_wstring(profile.height) + L" @ " +
           std::to_wstring(profile.fps) + L" fps, " + std::to_wstring(profile.bitrateKbps) +
           L" kbps, 4:4:4 " + onOff(profile.enableYuv444) + L", clipboard " + onOff(profile.shareClipboard) +
           L", all displays " + onOff(profile.spanAllDisplays) + L", AIMD " + onOff(profile.adaptiveBitrate) +
           L", refinement " + onOff(profile.staticScreenRefinement);
}

// ---------------------------------------------------------------------------
// Connect view
// ---------------------------------------------------------------------------

class ConnectView final : public View {
public:
    explicit ConnectView(AppContext& app) : View(app) {}

protected:
    void onCreate() override;
    void onPaint(HDC dc, const RECT& client) override;
    void onLayout(const RECT& client) override;
    bool onCommand(int id, int notifyCode, HWND control) override;
    void onActivated() override;
    void onStateChanged() override;

private:
    struct Layout {
        RECT heading;
        RECT subtitle;
        RECT hostLabel;
        RECT hostEdit;
        RECT hostBrowse;
        RECT launch;
        RECT pair;
        RECT quick;
        RECT write;
        RECT profileLabel;
        RECT profileCard;
        RECT moonlightLabel;
        RECT moonlightPath;
        RECT note;
        RECT footer;
        int pillsTop = 0;
        int pillsHeight = 0;
        int pillsGap = 0;
    };

    Layout computeLayout(const RECT& client) const;
    void rebuildProfileButtons();
    void refreshProfileButtons();
    void syncHostFromEdit();
    bool requireHost(std::wstring& host);
    void launchMoonlightClient(const std::wstring& extraArguments, const std::wstring& status);

    HWND hostEdit_ = nullptr;
    HWND browseButton_ = nullptr;
    HWND launchButton_ = nullptr;
    HWND pairButton_ = nullptr;
    HWND quickButton_ = nullptr;
    HWND writeButton_ = nullptr;
    std::vector<HWND> profileButtons_;
    std::wstring note_;
};

ConnectView::Layout ConnectView::computeLayout(const RECT& client) const {
    const UINT dpi = app_.dpi;
    auto S = [dpi](int value) { return scale(value, dpi); };
    const int pad = S(20);
    const int right = static_cast<int>(client.right);
    Layout layout;
    layout.heading = RECT{pad, S(10), right - pad, S(40)};
    layout.subtitle = RECT{pad, S(42), right - pad, S(64)};
    layout.hostLabel = RECT{pad, S(84), right - pad, S(102)};
    layout.hostEdit = RECT{pad, S(104), pad + S(340), S(134)};
    layout.hostBrowse = RECT{pad + S(352), S(104), pad + S(472), S(134)};
    layout.launch = RECT{pad, S(148), pad + S(150), S(182)};
    layout.pair = RECT{pad + S(160), S(148), pad + S(290), S(182)};
    layout.quick = RECT{pad + S(300), S(148), pad + S(470), S(182)};
    layout.write = RECT{pad + S(480), S(148), pad + S(670), S(182)};
    layout.profileLabel = RECT{pad, S(198), right - pad, S(216)};
    layout.pillsTop = S(220);
    layout.pillsHeight = S(30);
    layout.pillsGap = S(8);
    layout.profileCard = RECT{pad, S(260), std::min(right - pad, pad + S(860)), S(394)};
    layout.moonlightLabel = RECT{pad, S(404), right - pad, S(422)};
    layout.moonlightPath = RECT{pad, S(424), right - pad, S(450)};
    layout.note = RECT{pad, S(460), right - pad, S(518)};
    layout.footer = RECT{pad, S(526), right - pad, S(578)};
    return layout;
}

void ConnectView::onCreate() {
    hostEdit_ = createEdit(hwnd_, kIdConnectHostEdit, app_.fonts.get(FontRole::Body), app_.state.lastHost);
    browseButton_ = createCustomButton(hwnd_, kIdConnectBrowse, L"Browse Moonlight...", ButtonKind::Ghost, false,
                                       theme::kBackground);
    launchButton_ = createCustomButton(hwnd_, kIdConnectLaunch, L"Launch Moonlight", ButtonKind::Primary, false,
                                       theme::kBackground);
    pairButton_ = createCustomButton(hwnd_, kIdConnectPair, L"Pair with Host", ButtonKind::Secondary, false,
                                     theme::kBackground);
    quickButton_ = createCustomButton(hwnd_, kIdConnectQuickStream, L"Quick Stream Desktop", ButtonKind::Secondary,
                                      false, theme::kBackground);
    writeButton_ = createCustomButton(hwnd_, kIdConnectWriteConfig, L"Write Moonlight Config",
                                      ButtonKind::Secondary, false, theme::kBackground);
    rebuildProfileButtons();
    note_ = L"Tip: Pair once from Moonlight, then use Quick Stream Desktop for one-click sessions with the active "
            L"profile applied as Moonlight CLI flags.";
}

void ConnectView::rebuildProfileButtons() {
    for (HWND button : profileButtons_) {
        if (button != nullptr) {
            DestroyWindow(button);
        }
    }
    profileButtons_.clear();
    if (hwnd_ == nullptr) {
        return;
    }
    const auto& profiles = app_.state.profiles.profiles();
    const int count = std::min<int>(4, static_cast<int>(profiles.size()));
    for (int i = 0; i < count; ++i) {
        const core::StreamProfile& profile = profiles[static_cast<std::size_t>(i)];
        HWND button = createCustomButton(hwnd_, kIdConnectProfileBase + i, widen(profile.name), ButtonKind::Pill,
                                         true, theme::kBackground);
        setButtonChecked(button, profile.id == app_.state.profiles.activeProfileId());
        profileButtons_.push_back(button);
    }
}

void ConnectView::refreshProfileButtons() {
    const auto& profiles = app_.state.profiles.profiles();
    if (profileButtons_.size() != std::min<std::size_t>(4, profiles.size())) {
        rebuildProfileButtons();
        return;
    }
    for (std::size_t i = 0; i < profileButtons_.size(); ++i) {
        setButtonText(profileButtons_[i], widen(profiles[i].name));
        setButtonChecked(profileButtons_[i], profiles[i].id == app_.state.profiles.activeProfileId());
    }
}

void ConnectView::onLayout(const RECT& client) {
    const Layout layout = computeLayout(client);
    moveControl(hostEdit_, layout.hostEdit);
    moveControl(browseButton_, layout.hostBrowse);
    moveControl(launchButton_, layout.launch);
    moveControl(pairButton_, layout.pair);
    moveControl(quickButton_, layout.quick);
    moveControl(writeButton_, layout.write);
    const int pillWidth = scale(210, app_.dpi);
    for (std::size_t i = 0; i < profileButtons_.size(); ++i) {
        const int x = static_cast<int>(layout.hostEdit.left) +
                      static_cast<int>(i) * (pillWidth + layout.pillsGap);
        moveControl(profileButtons_[i],
                    RECT{x, layout.pillsTop, x + pillWidth, layout.pillsTop + layout.pillsHeight});
    }
}

void ConnectView::onPaint(HDC dc, const RECT& client) {
    const Layout layout = computeLayout(client);
    const UINT dpi = app_.dpi;
    drawTextLine(dc, L"Connect", layout.heading, theme::kText, app_.fonts.get(FontRole::Heading),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, L"Launch the Moonlight client with your active SecondDesk profile.",
                 layout.subtitle, theme::kTextMuted, app_.fonts.get(FontRole::Body),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    drawTextLine(dc, L"Host address, IP, or UUID", layout.hostLabel, theme::kTextMuted,
                 app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, L"Active profile", layout.profileLabel, theme::kTextMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    const core::StreamProfile* profile = app_.state.profiles.activeProfile();
    fillRoundedRect(dc, layout.profileCard, scale(10, dpi), theme::kPanel, theme::kBorder, 1);
    if (profile != nullptr) {
        const int left = layout.profileCard.left + scale(16, dpi);
        const int right = layout.profileCard.right - scale(16, dpi);
        drawTextLine(dc, widen(profile->name),
                     RECT{left, layout.profileCard.top + scale(8, dpi), right, layout.profileCard.top + scale(32, dpi)},
                     theme::kText, app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        drawTextLine(dc, widen(profile->description),
                     RECT{left, layout.profileCard.top + scale(32, dpi), right,
                          layout.profileCard.top + scale(52, dpi)},
                     theme::kTextMuted, app_.fonts.get(FontRole::Small),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        std::wstring codec = widen(std::string(core::videoCodecToString(profile->videoCodec)));
        std::wstring windowMode = widen(std::string(core::windowModeToString(profile->windowMode)));
        std::wstring keys = widen(std::string(core::captureSysKeysToString(profile->captureSysKeysMode)));
        const std::wstring line1 = std::to_wstring(profile->width) + L"x" + std::to_wstring(profile->height) +
                                   L" @ " + std::to_wstring(profile->fps) + L" fps - " +
                                   std::to_wstring(profile->bitrateKbps) + L" kbps - codec " + codec +
                                   L" - window " + windowMode;
        const std::wstring line2 = L"4:4:4: " + onOff(profile->enableYuv444) + L"   HDR: " +
                                   onOff(profile->enableHdr) + L"   V-Sync: " + onOff(profile->enableVsync) +
                                   L"   Frame pacing: " + onOff(profile->framePacing) +
                                   L"   Game optimizations: " + onOff(profile->gameOptimizations);
        const std::wstring line3 = L"Clipboard: " + onOff(profile->shareClipboard) + L"   All displays: " +
                                   onOff(profile->spanAllDisplays) + L"   Adaptive bitrate: " +
                                   onOff(profile->adaptiveBitrate) + L"   Static refinement: " +
                                   onOff(profile->staticScreenRefinement);
        const std::wstring line4 = L"Capture system keys: " + keys + L"   Absolute mouse: " +
                                   onOff(profile->absoluteMouseMode);
        const int y = layout.profileCard.top + scale(54, dpi);
        const int lineHeight = scale(19, dpi);
        drawTextLine(dc, line1, RECT{left, y, right, y + lineHeight}, theme::kText,
                     app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        drawTextLine(dc, line2, RECT{left, y + lineHeight, right, y + 2 * lineHeight}, theme::kTextMuted,
                     app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        drawTextLine(dc, line3, RECT{left, y + 2 * lineHeight, right, y + 3 * lineHeight}, theme::kTextMuted,
                     app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        drawTextLine(dc, line4, RECT{left, y + 3 * lineHeight, right, y + 4 * lineHeight}, theme::kTextMuted,
                     app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    drawTextLine(dc, L"Moonlight client executable", layout.moonlightLabel, theme::kTextMuted,
                 app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    const std::wstring moonlightExe = app_.moonlightExecutable();
    if (moonlightExe.empty()) {
        drawTextLine(dc, L"Not found. Place Moonlight.exe in the client folder or click Browse Moonlight...",
                     layout.moonlightPath, theme::kWarning, app_.fonts.get(FontRole::Small),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else {
        drawTextLine(dc, moonlightExe, layout.moonlightPath, theme::kText, app_.fonts.get(FontRole::Small),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    if (!note_.empty()) {
        drawWrappedText(dc, note_, layout.note.left, layout.note.top, layout.note.right - layout.note.left,
                        theme::kTextMuted, app_.fonts.get(FontRole::Small));
    }
    const std::wstring footer =
        L"The host runs isolated as the LocalSystem service SunshineService; this launcher and Moonlight stay "
        L"unprivileged. Settings are stored in %LOCALAPPDATA%\\SecondDesk\\launcher.ini.";
    drawWrappedText(dc, footer, layout.footer.left, layout.footer.top, layout.footer.right - layout.footer.left,
                    theme::kTextDim, app_.fonts.get(FontRole::Small));
}

void ConnectView::syncHostFromEdit() {
    app_.state.lastHost = trimWideText(getEditText(hostEdit_));
}

bool ConnectView::requireHost(std::wstring& host) {
    syncHostFromEdit();
    host = app_.state.lastHost;
    if (host.empty()) {
        showErrorMessage(hwnd_, L"Enter a host address, IP, or UUID first.");
        return false;
    }
    return true;
}

void ConnectView::launchMoonlightClient(const std::wstring& extraArguments, const std::wstring& status) {
    const std::wstring executable = app_.moonlightExecutable();
    if (executable.empty()) {
        showErrorMessage(hwnd_,
                         L"Moonlight.exe was not found. Install the Client component or use Browse Moonlight... "
                         L"to select it.");
        return;
    }
    std::wstring error;
    if (!launchProcess(executable, extraArguments, directoryOf(executable), error)) {
        showErrorMessage(hwnd_, L"Could not launch Moonlight:\n" + error);
        return;
    }
    note_ = status;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool ConnectView::onCommand(int id, int notifyCode, HWND control) {
    (void)control;
    if (id == kIdConnectHostEdit) {
        if (notifyCode == EN_CHANGE) {
            syncHostFromEdit();
        }
        return true;
    }
    if (id >= kIdConnectProfileBase && id < kIdConnectProfileBase + 4) {
        const int index = id - kIdConnectProfileBase;
        const auto& profiles = app_.state.profiles.profiles();
        if (index >= 0 && index < static_cast<int>(profiles.size())) {
            const core::StreamProfile& profile = profiles[static_cast<std::size_t>(index)];
            app_.state.profiles.setActiveProfile(profile.id);
            app_.saveState();
            app_.notifyStateChanged();
            note_ = L"Active profile: " + widen(profile.name);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return true;
    }
    switch (id) {
        case kIdConnectBrowse: {
            const std::wstring path =
                pickFileDialog(hwnd_, L"Select Moonlight.exe",
                               L"Moonlight client (Moonlight.exe)\0Moonlight.exe\0Executables (*.exe)\0*.exe\0\0");
            if (!path.empty()) {
                app_.state.moonlightPath = path;
                app_.saveState();
                note_ = L"Moonlight executable set to " + path;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return true;
        }
        case kIdConnectLaunch: {
            syncHostFromEdit();
            app_.saveState();
            launchMoonlightClient(L"", L"Launched Moonlight.");
            return true;
        }
        case kIdConnectPair: {
            std::wstring host;
            if (!requireHost(host)) {
                return true;
            }
            app_.saveState();
            launchMoonlightClient(joinArguments({L"pair", host}), L"Launched Moonlight pairing for " + host + L".");
            return true;
        }
        case kIdConnectQuickStream: {
            std::wstring host;
            if (!requireHost(host)) {
                return true;
            }
            const core::StreamProfile* profile = app_.state.profiles.activeProfile();
            if (profile == nullptr) {
                showErrorMessage(hwnd_, L"No active stream profile.");
                return true;
            }
            const std::vector<std::string> rawArgs =
                core::ProfileManager::toMoonlightCliArguments(*profile, narrow(host));
            std::vector<std::wstring> wideArgs;
            wideArgs.reserve(rawArgs.size());
            for (const std::string& arg : rawArgs) {
                wideArgs.push_back(widen(arg));
            }
            app_.saveState();
            launchMoonlightClient(joinArguments(wideArgs),
                                  L"Launched quick stream to " + host + L" using " + widen(profile->name) + L".");
            return true;
        }
        case kIdConnectWriteConfig: {
            const core::StreamProfile* profile = app_.state.profiles.activeProfile();
            if (profile == nullptr) {
                showErrorMessage(hwnd_, L"No active stream profile.");
                return true;
            }
            const std::string ini = core::ProfileManager::toMoonlightIni(
                *profile, app_.state.hotkeys.toStreamSettings());
            const std::wstring path = app_.moonlightConfigPath();
            if (!ensureDirectory(app_.state.configDir) || !writeUtf8File(path, ini)) {
                showErrorMessage(hwnd_, L"Could not write Moonlight config to:\n" + path);
                return true;
            }
            note_ = L"Wrote Moonlight [streamsettings] INI to " + path;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
        default:
            return false;
    }
}

void ConnectView::onActivated() {
    refreshProfileButtons();
    if (hostEdit_ != nullptr) {
        setEditText(hostEdit_, app_.state.lastHost);
    }
}

void ConnectView::onStateChanged() {
    refreshProfileButtons();
}

// ---------------------------------------------------------------------------
// Host Service view
// ---------------------------------------------------------------------------

class HostServiceView final : public View {
public:
    explicit HostServiceView(AppContext& app) : View(app) {}

protected:
    void onCreate() override;
    void onPaint(HDC dc, const RECT& client) override;
    void onLayout(const RECT& client) override;
    bool onCommand(int id, int notifyCode, HWND control) override;
    void onStatusUpdated() override;
    void onActivated() override;

private:
    struct Layout {
        RECT heading;
        RECT subtitle;
        RECT card;
        RECT start;
        RECT stop;
        RECT restart;
        RECT openWeb;
        RECT openConfig;
        RECT refresh;
        RECT note;
        RECT status;
        RECT footer;
    };

    Layout computeLayout(const RECT& client) const;
    void handleOperation(const core::ServiceOperationResult& result, const wchar_t* action);

    HWND startButton_ = nullptr;
    HWND stopButton_ = nullptr;
    HWND restartButton_ = nullptr;
    HWND openWebButton_ = nullptr;
    HWND openConfigButton_ = nullptr;
    HWND refreshButton_ = nullptr;
    std::wstring statusMessage_;
};

HostServiceView::Layout HostServiceView::computeLayout(const RECT& client) const {
    const UINT dpi = app_.dpi;
    auto S = [dpi](int value) { return scale(value, dpi); };
    const int pad = S(20);
    const int right = static_cast<int>(client.right);
    Layout layout;
    layout.heading = RECT{pad, S(10), right - pad, S(40)};
    layout.subtitle = RECT{pad, S(42), right - pad, S(86)};
    layout.card = RECT{pad, S(92), right - pad, S(256)};
    const int buttonY = S(268);
    const int buttonH = S(34);
    int x = pad;
    auto next = [&x, buttonY, buttonH, dpi](int width) {
        RECT rect{x, buttonY, x + scale(width, dpi), buttonY + buttonH};
        x = rect.right + scale(8, dpi);
        return rect;
    };
    layout.start = next(108);
    layout.stop = next(98);
    layout.restart = next(120);
    layout.openWeb = next(148);
    layout.openConfig = next(156);
    layout.refresh = next(92);
    layout.note = RECT{pad, S(318), right - pad, S(430)};
    layout.status = RECT{pad, S(440), right - pad, S(482)};
    layout.footer = RECT{pad, S(494), right - pad, S(560)};
    return layout;
}

void HostServiceView::onCreate() {
    startButton_ = createCustomButton(hwnd_, kIdHostStart, L"Start Host", ButtonKind::Primary, false,
                                      theme::kBackground);
    stopButton_ = createCustomButton(hwnd_, kIdHostStop, L"Stop Host", ButtonKind::Secondary, false,
                                     theme::kBackground);
    restartButton_ = createCustomButton(hwnd_, kIdHostRestart, L"Restart Host", ButtonKind::Secondary, false,
                                        theme::kBackground);
    openWebButton_ = createCustomButton(hwnd_, kIdHostOpenWeb, L"Open Host Web UI", ButtonKind::Secondary, false,
                                        theme::kBackground);
    openConfigButton_ = createCustomButton(hwnd_, kIdHostOpenConfig, L"Open Config Folder", ButtonKind::Ghost, false,
                                           theme::kBackground);
    refreshButton_ = createCustomButton(hwnd_, kIdHostRefresh, L"Refresh", ButtonKind::Ghost, false,
                                        theme::kBackground);
}

void HostServiceView::onLayout(const RECT& client) {
    const Layout layout = computeLayout(client);
    auto place = [](HWND hwnd, const RECT& rect) { moveControl(hwnd, rect); };
    place(startButton_, layout.start);
    place(stopButton_, layout.stop);
    place(restartButton_, layout.restart);
    place(openWebButton_, layout.openWeb);
    place(openConfigButton_, layout.openConfig);
    place(refreshButton_, layout.refresh);
}

void HostServiceView::onPaint(HDC dc, const RECT& client) {
    const Layout layout = computeLayout(client);
    const UINT dpi = app_.dpi;
    drawTextLine(dc, L"Host Service", layout.heading, theme::kText, app_.fonts.get(FontRole::Heading),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawWrappedText(dc,
                    L"Sunshine runs isolated as the LocalSystem service \"SunshineService\" so it can capture UAC "
                    L"prompts and the lock screen. This launcher stays unprivileged and reads state from the "
                    L"Service Control Manager and https://127.0.0.1:47990.",
                    layout.subtitle.left, layout.subtitle.top, layout.subtitle.right - layout.subtitle.left,
                    theme::kTextMuted, app_.fonts.get(FontRole::Small));

    const core::SunshineStatus status =
        app_.controller ? app_.controller->lastStatus() : core::SunshineStatus{};
    fillRoundedRect(dc, layout.card, scale(10, dpi), theme::kPanel, theme::kBorder, 1);

    COLORREF dotColor = theme::kTextDim;
    std::wstring stateText = L"Unknown";
    switch (status.service) {
        case core::ServiceState::Running:
            if (status.health == core::SunshineHealth::Ready) {
                dotColor = theme::kSuccess;
                stateText = L"Running - ready";
            } else {
                dotColor = theme::kWarning;
                stateText = L"Running - local HTTPS pending";
            }
            break;
        case core::ServiceState::Stopped:
            dotColor = theme::kWarning;
            stateText = L"Stopped";
            break;
        case core::ServiceState::NotFound:
            dotColor = theme::kDanger;
            stateText = L"Not installed";
            break;
        case core::ServiceState::StartPending:
        case core::ServiceState::ContinuePending:
            dotColor = theme::kWarning;
            stateText = L"Starting";
            break;
        case core::ServiceState::StopPending:
            dotColor = theme::kWarning;
            stateText = L"Stopping";
            break;
        case core::ServiceState::Paused:
        case core::ServiceState::PausePending:
            dotColor = theme::kWarning;
            stateText = L"Paused";
            break;
        case core::ServiceState::Unknown:
        default:
            dotColor = theme::kTextDim;
            stateText = L"Unknown";
            break;
    }

    const int dotSize = scale(16, dpi);
    RECT dotRect{layout.card.left + scale(18, dpi), layout.card.top + scale(18, dpi),
                 layout.card.left + scale(18, dpi) + dotSize, layout.card.top + scale(18, dpi) + dotSize};
    fillRoundedRect(dc, dotRect, dotSize / 2, dotColor, dotColor, 0);
    const int textLeft = dotRect.right + scale(12, dpi);
    const int textRight = layout.card.right - scale(18, dpi);
    drawTextLine(dc, stateText,
                 RECT{textLeft, layout.card.top + scale(10, dpi), textRight, layout.card.top + scale(40, dpi)},
                 theme::kText, app_.fonts.get(FontRole::Heading), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, widen(status.summary()),
                 RECT{textLeft, layout.card.top + scale(40, dpi), textRight, layout.card.top + scale(62, dpi)},
                 theme::kTextMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    const int lineStart = layout.card.top + scale(72, dpi);
    const int lineHeight = scale(22, dpi);
    int line = 0;
    auto drawCardLine = [&](const std::wstring& text, COLORREF color) {
        const int y = lineStart + line * lineHeight;
        drawTextLine(dc, text,
                     RECT{layout.card.left + scale(18, dpi), y, layout.card.right - scale(18, dpi),
                          std::min(y + lineHeight, static_cast<int>(layout.card.bottom) - scale(6, dpi))},
                     color, app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        ++line;
    };
    drawCardLine(L"Service: SunshineService (LocalSystem)", theme::kText);
    drawCardLine(std::wstring(L"Local HTTPS: https://127.0.0.1:47990 - ") +
                     (status.httpsReachable ? L"reachable" : L"not reachable"),
                 status.httpsReachable ? theme::kSuccess : theme::kTextMuted);
    if (!status.version.empty()) {
        drawCardLine(L"Version: " + widen(status.version), theme::kTextMuted);
    }
    if (!status.detail.empty()) {
        drawCardLine(L"Detail: " + widen(status.detail), theme::kWarning);
    }

    const std::wstring note =
        L"Service control uses the Windows Service Control Manager. If your account lacks service permissions, "
        L"Windows asks for UAC consent for a narrow elevated helper (--service-action). The GUI never runs as "
        L"SYSTEM. If the host service is not installed, run the unified installer and choose Workstation or "
        L"Host Only.";
    drawWrappedText(dc, note, layout.note.left, layout.note.top, layout.note.right - layout.note.left,
                    theme::kTextMuted, app_.fonts.get(FontRole::Small));
    if (!statusMessage_.empty()) {
        drawWrappedText(dc, statusMessage_, layout.status.left, layout.status.top,
                        layout.status.right - layout.status.left, theme::kAccent,
                        app_.fonts.get(FontRole::Small));
    }
    const std::wstring footer =
        L"Sunshine config directory: %ProgramFiles%\\Sunshine\\config (protected by Windows; opened read-only "
        L"from this launcher). Host logs and config stay under the Sunshine installation.";
    drawWrappedText(dc, footer, layout.footer.left, layout.footer.top, layout.footer.right - layout.footer.left,
                    theme::kTextDim, app_.fonts.get(FontRole::Small));
}

void HostServiceView::handleOperation(const core::ServiceOperationResult& result, const wchar_t* action) {
    if (result.elevationRequired) {
        const int answer = MessageBoxW(
            hwnd_,
            L"Windows requires administrator approval to control the isolated SunshineService (LocalSystem).\n\n"
            L"Relaunch a narrow elevated helper for this action? The launcher GUI itself stays unprivileged.",
            L"SecondDesk Host Service", MB_YESNO | MB_ICONQUESTION);
        if (answer == IDYES) {
            const std::wstring arguments = std::wstring(L"--service-action ") + action;
            std::wstring error;
            if (!launchElevated(selfExecutablePath(), arguments, error)) {
                showErrorMessage(hwnd_, L"Could not launch the elevated helper:\n" + error);
                statusMessage_ = L"Administrator approval was cancelled or failed.";
            } else {
                statusMessage_ = L"Elevated service action requested. Status refreshes automatically.";
            }
        } else {
            statusMessage_ = L"Administrator approval was cancelled.";
        }
    } else if (!result.ok) {
        showErrorMessage(hwnd_, widen(result.message));
        statusMessage_ = widen(result.message);
    } else {
        statusMessage_ = widen(result.message);
    }
    app_.notifyStatusChanged();
}

bool HostServiceView::onCommand(int id, int notifyCode, HWND control) {
    (void)notifyCode;
    (void)control;
    switch (id) {
        case kIdHostStart:
            if (app_.controller) {
                handleOperation(app_.controller->startHost(), L"start");
            }
            return true;
        case kIdHostStop:
            if (app_.controller) {
                handleOperation(app_.controller->stopHost(), L"stop");
            }
            return true;
        case kIdHostRestart:
            if (app_.controller) {
                handleOperation(app_.controller->restartHost(), L"restart");
            }
            return true;
        case kIdHostOpenWeb:
            if (app_.controller) {
                std::string error;
                if (!app_.controller->openWebUi(&error)) {
                    showErrorMessage(hwnd_, L"Could not open the host Web UI:\n" + widen(error));
                } else {
                    statusMessage_ = L"Opened https://127.0.0.1:47990 in your default browser.";
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
            }
            return true;
        case kIdHostOpenConfig: {
            std::wstring path = joinPath(getProgramFilesDir(), L"Sunshine\\config");
            if (!directoryExists(path)) {
                path = joinPath(app_.state.appDir, L"host\\sunshine\\config");
            }
            if (!directoryExists(path)) {
                showInfoMessage(hwnd_,
                                L"Sunshine config folder was not found.\nExpected: " +
                                    joinPath(getProgramFilesDir(), L"Sunshine\\config"));
                return true;
            }
            const HINSTANCE result = ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            if (reinterpret_cast<INT_PTR>(result) <= 32) {
                showErrorMessage(hwnd_, L"Could not open the config folder:\n" + path);
            } else {
                statusMessage_ = L"Opened " + path;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return true;
        }
        case kIdHostRefresh:
            app_.notifyStatusChanged();
            statusMessage_ = L"Status refreshed.";
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        default:
            return false;
    }
}

void HostServiceView::onStatusUpdated() {
    // Status text is read directly from the controller during WM_PAINT.
}

void HostServiceView::onActivated() {
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ---------------------------------------------------------------------------
// Profiles & Hotkeys view
// ---------------------------------------------------------------------------

constexpr int kFlagCount = 9;
constexpr int kMaxProfilesInUi = 4;

enum FlagIndex {
    kFlagYuv444 = 0,
    kFlagHdr,
    kFlagVsync,
    kFlagFramePacing,
    kFlagGameOptimizations,
    kFlagShareClipboard,
    kFlagSpanDisplays,
    kFlagAdaptiveBitrate,
    kFlagStaticRefinement,
};

const wchar_t* const kFlagLabels[kFlagCount] = {
    L"YUV 4:4:4 chroma",
    L"HDR",
    L"V-Sync",
    L"Frame pacing",
    L"Game optimizations",
    L"Share clipboard",
    L"Span all host displays",
    L"Adaptive bitrate (AIMD)",
    L"Static-screen refinement",
};

bool flagValue(const core::StreamProfile& profile, int index) {
    switch (index) {
        case kFlagYuv444:
            return profile.enableYuv444;
        case kFlagHdr:
            return profile.enableHdr;
        case kFlagVsync:
            return profile.enableVsync;
        case kFlagFramePacing:
            return profile.framePacing;
        case kFlagGameOptimizations:
            return profile.gameOptimizations;
        case kFlagShareClipboard:
            return profile.shareClipboard;
        case kFlagSpanDisplays:
            return profile.spanAllDisplays;
        case kFlagAdaptiveBitrate:
            return profile.adaptiveBitrate;
        case kFlagStaticRefinement:
            return profile.staticScreenRefinement;
        default:
            return false;
    }
}

void setFlagValue(core::StreamProfile& profile, int index, bool value) {
    switch (index) {
        case kFlagYuv444:
            profile.enableYuv444 = value;
            break;
        case kFlagHdr:
            profile.enableHdr = value;
            break;
        case kFlagVsync:
            profile.enableVsync = value;
            break;
        case kFlagFramePacing:
            profile.framePacing = value;
            break;
        case kFlagGameOptimizations:
            profile.gameOptimizations = value;
            break;
        case kFlagShareClipboard:
            profile.shareClipboard = value;
            break;
        case kFlagSpanDisplays:
            profile.spanAllDisplays = value;
            break;
        case kFlagAdaptiveBitrate:
            profile.adaptiveBitrate = value;
            break;
        case kFlagStaticRefinement:
            profile.staticScreenRefinement = value;
            break;
        default:
            break;
    }
}

std::wstring presetShortLabel(const std::string& presetId) {
    if (presetId == "seconddesk-simple") {
        return L"Simple (Ctrl+Alt)";
    }
    if (presetId == "moonlight-legacy") {
        return L"Classic (3 mods)";
    }
    if (presetId == "seconddesk-alt") {
        return L"Alt+Key";
    }
    return widen(presetId);
}

class ProfilesView final : public View {
public:
    explicit ProfilesView(AppContext& app) : View(app) {}

protected:
    void onCreate() override;
    void onPaint(HDC dc, const RECT& client) override;
    void onLayout(const RECT& client) override;
    bool onCommand(int id, int notifyCode, HWND control) override;
    void onActivated() override;
    void onStateChanged() override;

private:
    struct Layout {
        RECT heading;
        RECT subtitle;
        RECT leftTitle;
        RECT profileRects[kMaxProfilesInUi];
        RECT widthLabel;
        RECT heightLabel;
        RECT fpsLabel;
        RECT bitrateLabel;
        RECT widthEdit;
        RECT heightEdit;
        RECT fpsEdit;
        RECT bitrateEdit;
        RECT flagRects[kFlagCount];
        RECT save;
        RECT reset;
        RECT profileStatus;
        RECT profileDesc;
        RECT presetTitle;
        RECT presetRects[3];
        RECT presetDesc;
        RECT actionTitle;
        RECT actionRects[kHotkeyActionCount];
        RECT chordLabel;
        RECT chordEdit;
        RECT applyChord;
        RECT clearChord;
        RECT resetPreset;
        RECT writeIni;
        RECT hotkeyStatus;
    };

    Layout computeLayout(const RECT& client) const;
    void rebuildProfileButtons();
    void loadProfileFields();
    void updateHotkeyUi();
    void saveProfileFromFields();
    void writeMoonlightIni();

    HWND widthEdit_ = nullptr;
    HWND heightEdit_ = nullptr;
    HWND fpsEdit_ = nullptr;
    HWND bitrateEdit_ = nullptr;
    HWND flagButtons_[kFlagCount] = {};
    HWND saveButton_ = nullptr;
    HWND resetButton_ = nullptr;
    std::vector<HWND> profileButtons_;
    HWND presetButtons_[3] = {};
    HWND actionButtons_[kHotkeyActionCount] = {};
    HWND chordEdit_ = nullptr;
    HWND applyChordButton_ = nullptr;
    HWND clearChordButton_ = nullptr;
    HWND resetPresetButton_ = nullptr;
    HWND writeIniButton_ = nullptr;
    int selectedAction_ = 0;
    std::wstring profileStatus_;
    std::wstring hotkeyStatus_;
};

ProfilesView::Layout ProfilesView::computeLayout(const RECT& client) const {
    const UINT dpi = app_.dpi;
    auto S = [dpi](int value) { return scale(value, dpi); };
    Layout layout{};
    const int pad = S(20);
    const int contentWidth = std::max(1, static_cast<int>(client.right) - pad * 2);
    const int columnGap = S(18);
    const int leftX = pad;
    const int leftWidth = (contentWidth - columnGap) / 2;
    const int rightX = leftX + leftWidth + columnGap;
    const int rightWidth = contentWidth - leftWidth - columnGap;

    int y = S(8);
    layout.heading = RECT{pad, y, client.right - pad, y + S(28)};
    y += S(30);
    layout.subtitle = RECT{pad, y, client.right - pad, y + S(18)};
    y += S(26);
    const int columnTop = y;

    // Left column: stream profile.
    layout.leftTitle = RECT{leftX, columnTop, leftX + leftWidth, columnTop + S(18)};
    const int pillsTop = columnTop + S(22);
    const int pillHeight = S(28);
    const int pillGap = S(8);
    const int pillWidth = (leftWidth - pillGap) / 2;
    for (int i = 0; i < kMaxProfilesInUi; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        const int x = leftX + col * (pillWidth + pillGap);
        const int yy = pillsTop + row * (pillHeight + S(4));
        layout.profileRects[i] = RECT{x, yy, x + pillWidth, yy + pillHeight};
    }
    const int fieldsTop = pillsTop + 2 * (pillHeight + S(4)) + S(8);
    const int labelHeight = S(16);
    layout.widthLabel = RECT{leftX, fieldsTop, leftX + leftWidth, fieldsTop + labelHeight};
    const int editY = fieldsTop + S(18);
    const int editHeight = S(26);
    const int fieldGap = S(8);
    const int fieldWidth = (leftWidth - fieldGap * 3) / 4;
    layout.widthEdit = RECT{leftX, editY, leftX + fieldWidth, editY + editHeight};
    layout.heightEdit = RECT{layout.widthEdit.right + fieldGap, editY,
                             layout.widthEdit.right + fieldGap + fieldWidth, editY + editHeight};
    layout.fpsEdit = RECT{layout.heightEdit.right + fieldGap, editY,
                          layout.heightEdit.right + fieldGap + fieldWidth, editY + editHeight};
    layout.bitrateEdit = RECT{layout.fpsEdit.right + fieldGap, editY, leftX + leftWidth, editY + editHeight};
    layout.heightLabel = RECT{layout.heightEdit.left, fieldsTop, layout.heightEdit.right, fieldsTop + labelHeight};
    layout.fpsLabel = RECT{layout.fpsEdit.left, fieldsTop, layout.fpsEdit.right, fieldsTop + labelHeight};
    layout.bitrateLabel = RECT{layout.bitrateEdit.left, fieldsTop, layout.bitrateEdit.right,
                               fieldsTop + labelHeight};

    const int flagsTop = editY + editHeight + S(10);
    const int flagColumnWidth = (leftWidth - S(8)) / 2;
    const int flagRowHeight = S(25);
    for (int i = 0; i < kFlagCount; ++i) {
        const int col = i < 5 ? 0 : 1;
        const int row = i < 5 ? i : i - 5;
        const int x = leftX + col * (flagColumnWidth + S(8));
        const int yy = flagsTop + row * (flagRowHeight + S(2));
        layout.flagRects[i] = RECT{x, yy, x + flagColumnWidth, yy + flagRowHeight};
    }
    const int actionsY = flagsTop + 5 * (flagRowHeight + S(2)) + S(8);
    layout.save = RECT{leftX, actionsY, leftX + S(112), actionsY + S(30)};
    layout.reset = RECT{layout.save.right + S(8), actionsY, layout.save.right + S(8) + S(130), actionsY + S(30)};
    layout.profileStatus = RECT{leftX, actionsY + S(38), leftX + leftWidth, actionsY + S(70)};
    layout.profileDesc = RECT{leftX, actionsY + S(74), leftX + leftWidth, actionsY + S(136)};

    // Right column: hotkeys.
    layout.presetTitle = RECT{rightX, columnTop, rightX + rightWidth, columnTop + S(18)};
    const int presetTop = columnTop + S(22);
    const int presetHeight = S(28);
    const int presetGap = S(6);
    const int presetWidth = (rightWidth - presetGap * 2) / 3;
    for (int i = 0; i < 3; ++i) {
        const int x = rightX + i * (presetWidth + presetGap);
        layout.presetRects[i] = RECT{x, presetTop, x + presetWidth, presetTop + presetHeight};
    }
    const int presetDescY = presetTop + presetHeight + S(6);
    layout.presetDesc = RECT{rightX, presetDescY, rightX + rightWidth, presetDescY + S(28)};
    const int actionTitleY = presetDescY + S(32);
    layout.actionTitle = RECT{rightX, actionTitleY, rightX + rightWidth, actionTitleY + S(16)};
    const int actionTop = actionTitleY + S(19);
    const int actionHeight = S(22);
    const int actionGap = S(2);
    for (std::size_t i = 0; i < kHotkeyActionCount; ++i) {
        const int yy = actionTop + static_cast<int>(i) * (actionHeight + actionGap);
        layout.actionRects[i] = RECT{rightX, yy, rightX + rightWidth, yy + actionHeight};
    }
    const int chordLabelY = actionTop + static_cast<int>(kHotkeyActionCount) * (actionHeight + actionGap) + S(4);
    layout.chordLabel = RECT{rightX, chordLabelY, rightX + rightWidth, chordLabelY + S(16)};
    const int chordY = chordLabelY + S(18);
    layout.chordEdit = RECT{rightX, chordY, rightX + S(150), chordY + S(26)};
    layout.applyChord = RECT{layout.chordEdit.right + S(6), chordY, layout.chordEdit.right + S(6) + S(98),
                             chordY + S(26)};
    layout.clearChord = RECT{layout.applyChord.right + S(6), chordY, layout.applyChord.right + S(6) + S(78),
                             chordY + S(26)};
    const int bottomRowY = chordY + S(32);
    layout.resetPreset = RECT{rightX, bottomRowY, rightX + S(122), bottomRowY + S(28)};
    layout.writeIni = RECT{layout.resetPreset.right + S(8), bottomRowY, layout.resetPreset.right + S(8) + S(178),
                           bottomRowY + S(28)};
    const int hotkeyStatusY = bottomRowY + S(34);
    layout.hotkeyStatus = RECT{rightX, hotkeyStatusY, rightX + rightWidth, hotkeyStatusY + S(46)};
    return layout;
}

void ProfilesView::onCreate() {
    widthEdit_ = createEdit(hwnd_, kIdWidthEdit, app_.fonts.get(FontRole::Body));
    heightEdit_ = createEdit(hwnd_, kIdHeightEdit, app_.fonts.get(FontRole::Body));
    fpsEdit_ = createEdit(hwnd_, kIdFpsEdit, app_.fonts.get(FontRole::Body));
    bitrateEdit_ = createEdit(hwnd_, kIdBitrateEdit, app_.fonts.get(FontRole::Body));
    for (int i = 0; i < kFlagCount; ++i) {
        flagButtons_[i] = createCustomButton(hwnd_, kIdFlagBase + i, kFlagLabels[i], ButtonKind::Checkbox, true,
                                             theme::kBackground);
    }
    saveButton_ = createCustomButton(hwnd_, kIdProfileSave, L"Save Profile", ButtonKind::Primary, false,
                                     theme::kBackground);
    resetButton_ = createCustomButton(hwnd_, kIdProfileReset, L"Reset Defaults", ButtonKind::Secondary, false,
                                      theme::kBackground);

    const std::vector<core::HotkeyPreset> presets = core::HotkeyManager::presets();
    for (int i = 0; i < 3; ++i) {
        const std::string id = i < static_cast<int>(presets.size()) ? presets[static_cast<std::size_t>(i)].id : "";
        presetButtons_[i] = createCustomButton(hwnd_, kIdPresetBase + i, presetShortLabel(id), ButtonKind::Pill,
                                               true, theme::kBackground);
    }
    for (std::size_t i = 0; i < kHotkeyActionCount; ++i) {
        const core::HotkeyAction action = static_cast<core::HotkeyAction>(i);
        actionButtons_[i] = createCustomButton(hwnd_, kIdActionBase + static_cast<int>(i),
                                               widen(std::string(core::hotkeyActionDisplayName(action))),
                                               ButtonKind::Row, true, theme::kBackground);
    }
    chordEdit_ = createEdit(hwnd_, kIdChordEdit, app_.fonts.get(FontRole::Mono));
    applyChordButton_ = createCustomButton(hwnd_, kIdChordApply, L"Apply Chord", ButtonKind::Primary, false,
                                           theme::kBackground);
    clearChordButton_ = createCustomButton(hwnd_, kIdChordClear, L"Clear", ButtonKind::Secondary, false,
                                           theme::kBackground);
    resetPresetButton_ = createCustomButton(hwnd_, kIdChordResetPreset, L"Reset Preset", ButtonKind::Secondary,
                                            false, theme::kBackground);
    writeIniButton_ = createCustomButton(hwnd_, kIdWriteHotkeyIni, L"Write Moonlight INI", ButtonKind::Secondary,
                                         false, theme::kBackground);

    rebuildProfileButtons();
    loadProfileFields();
    updateHotkeyUi();
}

void ProfilesView::rebuildProfileButtons() {
    for (HWND button : profileButtons_) {
        if (button != nullptr) {
            DestroyWindow(button);
        }
    }
    profileButtons_.clear();
    if (hwnd_ == nullptr) {
        return;
    }
    const auto& profiles = app_.state.profiles.profiles();
    const int count = std::min<int>(kMaxProfilesInUi, static_cast<int>(profiles.size()));
    for (int i = 0; i < count; ++i) {
        const core::StreamProfile& profile = profiles[static_cast<std::size_t>(i)];
        HWND button = createCustomButton(hwnd_, kIdProfileBase + i, widen(profile.name), ButtonKind::Pill, true,
                                         theme::kBackground);
        setButtonChecked(button, profile.id == app_.state.profiles.activeProfileId());
        profileButtons_.push_back(button);
    }
}

void ProfilesView::loadProfileFields() {
    const core::StreamProfile* profile = app_.state.profiles.activeProfile();
    if (profile == nullptr) {
        return;
    }
    setEditText(widthEdit_, std::to_wstring(profile->width));
    setEditText(heightEdit_, std::to_wstring(profile->height));
    setEditText(fpsEdit_, std::to_wstring(profile->fps));
    setEditText(bitrateEdit_, std::to_wstring(profile->bitrateKbps));
    for (int i = 0; i < kFlagCount; ++i) {
        setButtonChecked(flagButtons_[i], flagValue(*profile, i));
    }
    const int count = std::min<int>(kMaxProfilesInUi, static_cast<int>(app_.state.profiles.profiles().size()));
    for (int i = 0; i < count; ++i) {
        setButtonChecked(profileButtons_[static_cast<std::size_t>(i)],
                         app_.state.profiles.profiles()[static_cast<std::size_t>(i)].id ==
                             app_.state.profiles.activeProfileId());
    }
}

void ProfilesView::updateHotkeyUi() {
    std::vector<core::HotkeyAction> conflicted;
    const auto conflicts = app_.state.hotkeys.findConflicts();
    for (const auto& pair : conflicts) {
        conflicted.push_back(pair.first);
        conflicted.push_back(pair.second);
    }
    for (std::size_t i = 0; i < kHotkeyActionCount; ++i) {
        const core::HotkeyAction action = static_cast<core::HotkeyAction>(i);
        const std::optional<core::HotkeyChord> chord = app_.state.hotkeys.chord(action);
        std::wstring text = widen(std::string(core::hotkeyActionDisplayName(action))) + L" - ";
        if (chord.has_value()) {
            text += widen(core::formatHotkeyChord(*chord));
        } else {
            text += L"Disabled";
        }
        if (std::find(conflicted.begin(), conflicted.end(), action) != conflicted.end()) {
            text += L" (!)";
        }
        setButtonText(actionButtons_[i], text);
        setButtonChecked(actionButtons_[i], static_cast<int>(i) == selectedAction_);
    }
    const std::vector<core::HotkeyPreset> presets = core::HotkeyManager::presets();
    for (std::size_t i = 0; i < 3; ++i) {
        const bool selected =
            i < presets.size() && presets[i].id == app_.state.hotkeys.presetId();
        setButtonChecked(presetButtons_[i], selected);
    }
    if (selectedAction_ >= 0 && selectedAction_ < static_cast<int>(kHotkeyActionCount)) {
        const core::HotkeyAction action = static_cast<core::HotkeyAction>(selectedAction_);
        const std::optional<core::HotkeyChord> chord = app_.state.hotkeys.chord(action);
        setEditText(chordEdit_, chord.has_value() ? widen(core::formatHotkeyChord(*chord)) : std::wstring());
    }
}

void ProfilesView::onLayout(const RECT& client) {
    const Layout layout = computeLayout(client);
    auto place = [](HWND hwnd, const RECT& rect) { moveControl(hwnd, rect); };
    for (std::size_t i = 0; i < profileButtons_.size() && i < kMaxProfilesInUi; ++i) {
        place(profileButtons_[i], layout.profileRects[i]);
    }
    place(widthEdit_, layout.widthEdit);
    place(heightEdit_, layout.heightEdit);
    place(fpsEdit_, layout.fpsEdit);
    place(bitrateEdit_, layout.bitrateEdit);
    for (int i = 0; i < kFlagCount; ++i) {
        place(flagButtons_[i], layout.flagRects[i]);
    }
    place(saveButton_, layout.save);
    place(resetButton_, layout.reset);
    for (int i = 0; i < 3; ++i) {
        place(presetButtons_[i], layout.presetRects[i]);
    }
    for (std::size_t i = 0; i < kHotkeyActionCount; ++i) {
        place(actionButtons_[i], layout.actionRects[i]);
    }
    place(chordEdit_, layout.chordEdit);
    place(applyChordButton_, layout.applyChord);
    place(clearChordButton_, layout.clearChord);
    place(resetPresetButton_, layout.resetPreset);
    place(writeIniButton_, layout.writeIni);
}

void ProfilesView::onPaint(HDC dc, const RECT& client) {
    const Layout layout = computeLayout(client);
    drawTextLine(dc, L"Profiles & Hotkeys", layout.heading, theme::kText, app_.fonts.get(FontRole::Heading),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc,
                 L"Edit the active profile and customize hotkeys. Keys match Moonlight's [streamsettings] INI format.",
                 layout.subtitle, theme::kTextMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    drawTextLine(dc, L"Stream profiles", layout.leftTitle, theme::kText, app_.fonts.get(FontRole::BodyBold),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, L"Width", layout.widthLabel, theme::kTextMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, L"Height", layout.heightLabel, theme::kTextMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, L"FPS", layout.fpsLabel, theme::kTextMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, L"Bitrate (kbps)", layout.bitrateLabel, theme::kTextMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    const core::StreamProfile* active = app_.state.profiles.activeProfile();
    if (active != nullptr) {
        const std::wstring description = widen(active->description) + L"\n" + profileSummaryLine(*active);
        drawWrappedText(dc, description, layout.profileDesc.left, layout.profileDesc.top,
                        layout.profileDesc.right - layout.profileDesc.left, theme::kTextDim,
                        app_.fonts.get(FontRole::Small));
    }
    if (!profileStatus_.empty()) {
        drawWrappedText(dc, profileStatus_, layout.profileStatus.left, layout.profileStatus.top,
                        layout.profileStatus.right - layout.profileStatus.left, theme::kAccent,
                        app_.fonts.get(FontRole::Small));
    }

    drawTextLine(dc, L"Hotkey preset", layout.presetTitle, theme::kText, app_.fonts.get(FontRole::BodyBold),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    const std::vector<core::HotkeyPreset> presets = core::HotkeyManager::presets();
    for (const core::HotkeyPreset& preset : presets) {
        if (preset.id == app_.state.hotkeys.presetId()) {
            drawWrappedText(dc, widen(preset.description), layout.presetDesc.left, layout.presetDesc.top,
                            layout.presetDesc.right - layout.presetDesc.left, theme::kTextMuted,
                            app_.fonts.get(FontRole::Small));
            break;
        }
    }
    drawTextLine(dc, L"Actions (select one, then edit chord)", layout.actionTitle, theme::kText,
                 app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, L"Chord (example: Ctrl+Alt+M; empty disables)", layout.chordLabel, theme::kTextMuted,
                 app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (!hotkeyStatus_.empty()) {
        drawWrappedText(dc, hotkeyStatus_, layout.hotkeyStatus.left, layout.hotkeyStatus.top,
                        layout.hotkeyStatus.right - layout.hotkeyStatus.left, theme::kAccent,
                        app_.fonts.get(FontRole::Small));
    }
}

void ProfilesView::saveProfileFromFields() {
    const core::StreamProfile* active = app_.state.profiles.activeProfile();
    if (active == nullptr) {
        profileStatus_ = L"No active profile.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    long width = 0;
    long height = 0;
    long fps = 0;
    long bitrate = 0;
    if (!parseLongText(getEditText(widthEdit_), width) || !parseLongText(getEditText(heightEdit_), height) ||
        !parseLongText(getEditText(fpsEdit_), fps) || !parseLongText(getEditText(bitrateEdit_), bitrate)) {
        profileStatus_ = L"Enter valid integers for width, height, fps, and bitrate.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (width < 640 || width > 7680 || height < 480 || height > 4320 || fps < 10 || fps > 240 ||
        bitrate < 500 || bitrate > 500000) {
        profileStatus_ =
            L"Out of range: width 640-7680, height 480-4320, fps 10-240, bitrate 500-500000 kbps.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    core::StreamProfile updated = *active;
    updated.width = static_cast<int>(width);
    updated.height = static_cast<int>(height);
    updated.fps = static_cast<int>(fps);
    updated.bitrateKbps = static_cast<int>(bitrate);
    for (int i = 0; i < kFlagCount; ++i) {
        setFlagValue(updated, i, isButtonChecked(flagButtons_[i]));
    }
    std::string error;
    if (!app_.state.profiles.addOrUpdate(updated, &error)) {
        profileStatus_ = L"Invalid profile: " + widen(error);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    app_.saveState();
    app_.notifyStateChanged();
    loadProfileFields();
    profileStatus_ = L"Profile saved: " + widen(updated.name);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ProfilesView::writeMoonlightIni() {
    const core::StreamProfile* active = app_.state.profiles.activeProfile();
    if (active == nullptr) {
        hotkeyStatus_ = L"No active profile.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const std::string ini =
        core::ProfileManager::toMoonlightIni(*active, app_.state.hotkeys.toStreamSettings());
    const std::wstring path = app_.moonlightConfigPath();
    if (!ensureDirectory(app_.state.configDir) || !writeUtf8File(path, ini)) {
        hotkeyStatus_ = L"Failed to write " + path;
    } else {
        hotkeyStatus_ = L"Wrote Moonlight [streamsettings] INI to " + path;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool ProfilesView::onCommand(int id, int notifyCode, HWND control) {
    (void)notifyCode;
    (void)control;
    if (id >= kIdProfileBase && id < kIdProfileBase + kMaxProfilesInUi) {
        const int index = id - kIdProfileBase;
        const auto& profiles = app_.state.profiles.profiles();
        if (index >= 0 && index < static_cast<int>(profiles.size())) {
            const core::StreamProfile& profile = profiles[static_cast<std::size_t>(index)];
            app_.state.profiles.setActiveProfile(profile.id);
            loadProfileFields();
            app_.saveState();
            app_.notifyStateChanged();
            profileStatus_ = L"Active profile: " + widen(profile.name);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return true;
    }
    if (id >= kIdPresetBase && id < kIdPresetBase + 3) {
        const int index = id - kIdPresetBase;
        const std::vector<core::HotkeyPreset> presets = core::HotkeyManager::presets();
        if (index >= 0 && index < static_cast<int>(presets.size())) {
            std::string error;
            if (!app_.state.hotkeys.loadPreset(presets[static_cast<std::size_t>(index)].id, &error)) {
                hotkeyStatus_ = L"Could not load preset: " + widen(error);
            } else {
                updateHotkeyUi();
                app_.saveState();
                app_.notifyStateChanged();
                hotkeyStatus_ = L"Preset loaded: " + widen(presets[static_cast<std::size_t>(index)].name);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return true;
    }
    if (id >= kIdActionBase && id < kIdActionBase + static_cast<int>(kHotkeyActionCount)) {
        selectedAction_ = id - kIdActionBase;
        updateHotkeyUi();
        hotkeyStatus_.clear();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    switch (id) {
        case kIdProfileSave:
            saveProfileFromFields();
            return true;
        case kIdProfileReset:
            app_.state.profiles.resetToDefaults();
            rebuildProfileButtons();
            loadProfileFields();
            app_.saveState();
            app_.notifyStateChanged();
            profileStatus_ = L"Built-in profiles restored.";
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        case kIdChordApply: {
            if (selectedAction_ < 0 || selectedAction_ >= static_cast<int>(kHotkeyActionCount)) {
                return true;
            }
            const core::HotkeyAction action = static_cast<core::HotkeyAction>(selectedAction_);
            const std::wstring text = getEditText(chordEdit_);
            std::string error;
            if (!app_.state.hotkeys.setChord(action, narrow(text), &error)) {
                hotkeyStatus_ = L"Invalid chord: " + widen(error);
            } else {
                updateHotkeyUi();
                app_.saveState();
                app_.notifyStateChanged();
                const auto conflicts = app_.state.hotkeys.findConflicts();
                if (!conflicts.empty()) {
                    hotkeyStatus_ = L"Warning: " + std::to_wstring(conflicts.size()) +
                                    L" duplicate chord pair(s). Resolve conflicts before streaming.";
                } else if (trimWideText(text).empty()) {
                    hotkeyStatus_ = L"Action disabled.";
                } else {
                    hotkeyStatus_ = L"Chord updated.";
                }
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
        case kIdChordClear: {
            if (selectedAction_ >= 0 && selectedAction_ < static_cast<int>(kHotkeyActionCount)) {
                app_.state.hotkeys.clearChord(static_cast<core::HotkeyAction>(selectedAction_));
                updateHotkeyUi();
                app_.saveState();
                app_.notifyStateChanged();
                hotkeyStatus_ = L"Action disabled.";
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return true;
        }
        case kIdChordResetPreset: {
            std::string error;
            const std::string current = app_.state.hotkeys.presetId();
            if (!app_.state.hotkeys.loadPreset(current, &error)) {
                app_.state.hotkeys.loadPreset(core::HotkeyManager::defaultPresetId(), &error);
            }
            updateHotkeyUi();
            app_.saveState();
            app_.notifyStateChanged();
            hotkeyStatus_ = L"Preset reset.";
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
        case kIdWriteHotkeyIni:
            writeMoonlightIni();
            return true;
        default:
            return false;
    }
}

void ProfilesView::onActivated() {
    loadProfileFields();
    updateHotkeyUi();
}

void ProfilesView::onStateChanged() {
    rebuildProfileButtons();
    loadProfileFields();
    updateHotkeyUi();
}

}  // namespace

std::unique_ptr<View> createConnectView(AppContext& app) {
    return std::make_unique<ConnectView>(app);
}

std::unique_ptr<View> createHostServiceView(AppContext& app) {
    return std::make_unique<HostServiceView>(app);
}

std::unique_ptr<View> createProfilesView(AppContext& app) {
    return std::make_unique<ProfilesView>(app);
}

}  // namespace seconddesk::win32
