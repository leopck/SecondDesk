#include "win32/win32_ui_internal.h"

#include <algorithm>
#include <string>
#include <vector>

namespace seconddesk::win32 {
namespace {

std::vector<std::wstring> widenArgs(const std::vector<std::string>& args) {
    std::vector<std::wstring> out;
    out.reserve(args.size());
    for (const std::string& arg : args) {
        out.push_back(widen(arg));
    }
    return out;
}

class ThisPcView final : public View {
public:
    explicit ThisPcView(AppContext& app) : View(app) {}

protected:
    void onCreate() override;
    void onPaint(HDC dc, const RECT& client) override;
    void onLayout(const RECT& client) override;
    bool onCommand(int id, int notifyCode, HWND control) override;
    void onActivated() override;
    void onStatusUpdated() override;
    void onThemeChanged() override;
    void onDpiChanged() override;

private:
    struct Layout {
        RECT heading;
        RECT subtitle;
        RECT hostCard;
        RECT hostToggle;
        RECT hostRefresh;
        RECT approveCard;
        RECT approveBtn;
        RECT helpersCard;
        RECT printTokenEdit;
        RECT printSpoolBtn;
        RECT printToggleBtn;
        RECT micToggleBtn;
    };

    Layout computeLayout(const RECT& client) const;
    void syncButtons();
    void toggleHostConnections();
    void approveNewDevice();
    void togglePrintHelper();
    void toggleMicHelper();

    HWND hostToggleBtn_ = nullptr;
    HWND hostRefreshBtn_ = nullptr;
    HWND approveBtn_ = nullptr;
    HWND printTokenEdit_ = nullptr;
    HWND printSpoolBtn_ = nullptr;
    HWND printToggleBtn_ = nullptr;
    HWND micToggleBtn_ = nullptr;

    std::wstring hostError_;
    std::wstring approveError_;
    std::wstring printError_;
    std::wstring micError_;
};

ThisPcView::Layout ThisPcView::computeLayout(const RECT& client) const {
    const UINT dpi = app_.dpi;
    auto S = [dpi](int v) { return scale(v, dpi); };
    const int pad = S(24);
    const int right = std::max(pad + S(680), static_cast<int>(client.right) - pad);

    Layout l{};
    l.heading = RECT{pad, S(14), right, S(44)};
    l.subtitle = RECT{pad, S(44), right, S(64)};

    l.hostCard = RECT{pad, S(74), right, S(218)};
    l.hostToggle = RECT{pad + S(16), S(92), pad + S(356), S(132)};
    l.hostRefresh = RECT{right - S(104), S(94), right - S(16), S(128)};

    l.approveCard = RECT{pad, S(232), right, S(348)};
    l.approveBtn = RECT{pad + S(16), S(298), pad + S(236), S(334)};

    l.helpersCard = RECT{pad, S(362), right, S(620)};
    l.printTokenEdit = RECT{pad + S(16), S(452), pad + S(286), S(482)};
    l.printSpoolBtn = RECT{l.printTokenEdit.right + S(10), S(452), l.printTokenEdit.right + S(150), S(482)};
    l.printToggleBtn = RECT{l.printSpoolBtn.right + S(10), S(452), l.printSpoolBtn.right + S(196), S(482)};

    l.micToggleBtn = RECT{pad + S(16), S(556), pad + S(226), S(590)};
    return l;
}

void ThisPcView::onCreate() {
    hostToggleBtn_ = createButton(hwnd_, kIdHostToggle, L"Allow connections to this PC", ButtonKind::Switch, true);
    hostRefreshBtn_ = createButton(hwnd_, kIdHostRefresh, L"Refresh", ButtonKind::Ghost);
    approveBtn_ = createButton(hwnd_, kIdHostApproveDevice, L"Approve a new device", ButtonKind::Primary);
    printTokenEdit_ = createEdit(hwnd_, kIdHostPrintTokenEdit, app_.fonts.get(FontRole::Body));
    printSpoolBtn_ = createButton(hwnd_, kIdHostPrintSpoolBtn, L"Spool folder...", ButtonKind::Secondary);
    printToggleBtn_ = createButton(hwnd_, kIdHostPrintToggle, L"Start printer helper", ButtonKind::Secondary);
    micToggleBtn_ = createButton(hwnd_, kIdHostMicToggle, L"Start microphone helper", ButtonKind::Secondary);
    syncButtons();
}

void ThisPcView::syncButtons() {
    const core::SunshineStatus status = app_.currentHostStatus();
    const bool on = status.isRunningOrStarting();
    const bool installed = status.service != core::ServiceState::NotFound;

    setButtonChecked(hostToggleBtn_, on);
    setButtonText(hostToggleBtn_, on ? L"Allow connections to this PC: On" : L"Allow connections to this PC: Off");
    EnableWindow(hostToggleBtn_, installed ? TRUE : FALSE);
    EnableWindow(approveBtn_, status.health == core::SunshineHealth::Ready ? TRUE : FALSE);

    const bool printLive = app_.hostHelpers.printRunning &&
                           (app_.uiTestMode || app_.hostHelpers.printJob.hasRunningHelpers());
    const bool micLive = app_.hostHelpers.micRunning &&
                         (app_.uiTestMode || app_.hostHelpers.micJob.hasRunningHelpers());
    if (!app_.uiTestMode) {
        app_.hostHelpers.printRunning = printLive;
        app_.hostHelpers.micRunning = micLive;
    }

    setButtonText(printToggleBtn_, printLive ? L"Stop printer helper" : L"Start printer helper");
    setButtonKind(printToggleBtn_, printLive ? ButtonKind::Danger : ButtonKind::Secondary);
    setButtonText(micToggleBtn_, micLive ? L"Stop microphone helper" : L"Start microphone helper");
    setButtonKind(micToggleBtn_, micLive ? ButtonKind::Danger : ButtonKind::Secondary);
}

void ThisPcView::onLayout(const RECT& client) {
    const Layout l = computeLayout(client);
    moveControl(hostToggleBtn_, l.hostToggle);
    moveControl(hostRefreshBtn_, l.hostRefresh);
    moveControl(approveBtn_, l.approveBtn);
    moveControl(printTokenEdit_, l.printTokenEdit);
    moveControl(printSpoolBtn_, l.printSpoolBtn);
    moveControl(printToggleBtn_, l.printToggleBtn);
    moveControl(micToggleBtn_, l.micToggleBtn);
    syncButtons();
}

void ThisPcView::onPaint(HDC dc, const RECT& client) {
    const Layout l = computeLayout(client);
    const ThemePalette& pal = activePalette();
    const UINT dpi = app_.dpi;
    auto S = [dpi](int v) { return scale(v, dpi); };

    drawTextLine(dc, L"This PC", l.heading, pal.text, app_.fonts.get(FontRole::Heading),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, L"Let your other devices connect to this computer.",
                 l.subtitle, pal.textMuted, app_.fonts.get(FontRole::Body),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Card 1: Allow connections
    const core::SunshineStatus status = app_.currentHostStatus();
    fillRoundedRect(dc, l.hostCard, S(10), pal.panel, !hostError_.empty() ? pal.danger : pal.border, 1);

    COLORREF dotColor = pal.textDim;
    if (status.health == core::SunshineHealth::Ready) {
        dotColor = pal.success;
    } else if (status.health == core::SunshineHealth::WebUiUnreachable ||
               status.service == core::ServiceState::StartPending ||
               status.service == core::ServiceState::StopPending) {
        dotColor = pal.warning;
    }

    const int statusY = l.hostToggle.bottom + S(14);
    const int dotSize = S(10);
    RECT dot{l.hostCard.left + S(18), statusY + S(6), l.hostCard.left + S(18) + dotSize, statusY + S(6) + dotSize};
    fillRoundedRect(dc, dot, dotSize / 2, dotColor, dotColor, 0);
    drawTextLine(dc, widen(status.plainSummary()),
                 RECT{dot.right + S(10), statusY, l.hostCard.right - S(16), statusY + S(24)},
                 pal.text, app_.fonts.get(FontRole::Body),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    if (!hostError_.empty()) {
        drawTextLine(dc, hostError_,
                     RECT{l.hostCard.left + S(18), statusY + S(28), l.hostCard.right - S(16),
                          l.hostCard.bottom - S(10)},
                     pal.danger, app_.fonts.get(FontRole::SmallBold),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    // Card 2: Approve a new device
    fillRoundedRect(dc, l.approveCard, S(10), pal.panel, !approveError_.empty() ? pal.danger : pal.border, 1);
    drawTextLine(dc, L"Approve a new device",
                 RECT{l.approveCard.left + S(16), l.approveCard.top + S(14), l.approveCard.right - S(16),
                      l.approveCard.top + S(38)},
                 pal.text, app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, L"When another PC asks to pair, click below and enter the 4-digit PIN shown on that PC.",
                 RECT{l.approveCard.left + S(16), l.approveCard.top + S(38), l.approveCard.right - S(16),
                      l.approveCard.top + S(62)},
                 pal.textMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (!approveError_.empty()) {
        drawTextLine(dc, approveError_,
                     RECT{l.approveBtn.right + S(16), l.approveBtn.top, l.approveCard.right - S(16),
                          l.approveBtn.bottom},
                     pal.danger, app_.fonts.get(FontRole::SmallBold),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    // Card 3: Remote helpers (when this PC is the remote computer)
    fillRoundedRect(dc, l.helpersCard, S(10), pal.panel, pal.border, 1);
    const int hx = l.helpersCard.left + S(16);
    const int hr = l.helpersCard.right - S(16);
    drawTextLine(dc, L"When someone connects to this PC",
                 RECT{hx, l.helpersCard.top + S(14), hr, l.helpersCard.top + S(38)},
                 pal.text, app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, L"Start these helpers here when you want to print to your other PC or use its microphone.",
                 RECT{hx, l.helpersCard.top + S(38), hr, l.helpersCard.top + S(58)},
                 pal.textMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Printer helper section
    const std::wstring printState = app_.hostHelpers.printRunning ? L"Running" : L"Stopped";
    drawTextLine(dc, L"Printer helper  ·  " + printState + L"   (paste the printer code from the connecting PC)",
                 RECT{hx, l.printTokenEdit.top - S(22), hr, l.printTokenEdit.top - S(2)},
                 pal.text, app_.fonts.get(FontRole::SmallBold),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    std::wstring spoolPath = widen(app_.state.config.hostSpoolDir);
    if (spoolPath.empty()) {
        spoolPath = app_.defaultHostSpoolFolder();
    }
    const std::wstring printNote =
        !printError_.empty()
            ? printError_
            : (L"Save PDFs into " + spoolPath + L" to send them to the other PC's printer.");
    drawTextLine(dc, printNote,
                 RECT{hx, l.printTokenEdit.bottom + S(6), hr, l.printTokenEdit.bottom + S(28)},
                 !printError_.empty() ? pal.danger : pal.textMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Microphone helper section
    const std::wstring micState = app_.hostHelpers.micRunning ? L"Running" : L"Stopped";
    drawTextLine(dc, L"Microphone helper  ·  " + micState,
                 RECT{hx, l.micToggleBtn.top - S(24), hr, l.micToggleBtn.top - S(4)},
                 pal.text, app_.fonts.get(FontRole::SmallBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    const std::wstring micNote =
        !micError_.empty()
            ? micError_
            : L"Still required: install a virtual audio cable (such as VB-Cable) and set its input as the default playback device on this PC so apps can hear your remote microphone.";
    drawWrappedText(dc, micNote, l.micToggleBtn.right + S(16), l.micToggleBtn.top - S(4),
                    std::max(S(100), hr - static_cast<int>(l.micToggleBtn.right) - S(16)),
                    !micError_.empty() ? pal.danger : pal.textMuted, app_.fonts.get(FontRole::Small));
}

void ThisPcView::toggleHostConnections() {
    if (app_.uiTestMode) {
        return;
    }
    hostError_.clear();
    if (!app_.controller) {
        hostError_ = L"Connection status controller is unavailable.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const bool turnOff = app_.currentHostStatus().isRunningOrStarting();
    const core::ServiceOperationResult result =
        turnOff ? app_.controller->stopHost() : app_.controller->startHost();
    if (result.ok) {
        app_.notifyStatusChanged();
        return;
    }
    if (result.elevationRequired) {
        const std::wstring action = turnOff ? L"stop" : L"start";
        std::wstring elevErr;
        if (!launchElevated(selfExecutablePath(), L"--service-action " + action, elevErr)) {
            hostError_ = elevErr;
        }
        PostMessageW(app_.mainWindow, kMsgRefreshStatus, 0, 0);
    } else {
        hostError_ = widen(result.message);
    }
    app_.notifyStatusChanged();
}

void ThisPcView::approveNewDevice() {
    if (app_.uiTestMode) {
        return;
    }
    approveError_.clear();
    if (!app_.controller) {
        return;
    }
    std::string err;
    if (!app_.controller->openPinPage(&err)) {
        approveError_ = L"Could not open the approval page: " + widen(err);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ThisPcView::togglePrintHelper() {
    if (app_.uiTestMode) {
        return;
    }
    printError_.clear();
    if (app_.hostHelpers.printRunning) {
        app_.hostHelpers.printJob.stopAll();
        app_.hostHelpers.printRunning = false;
        syncButtons();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const std::string token = narrow(trimWideText(getEditText(printTokenEdit_)));
    if (token.empty()) {
        printError_ = L"Paste the printer code from the connecting computer first.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    std::wstring spoolDir = widen(app_.state.config.hostSpoolDir);
    if (spoolDir.empty()) {
        spoolDir = app_.defaultHostSpoolFolder();
    }
    ensureDirectory(spoolDir);
    const std::wstring exe = joinPath(app_.state.toolsDir, L"SecondDeskPrintRelay.exe");
    const auto args = widenArgs(core::buildPrintHostHelperArgs(narrow(spoolDir), 9100));
    std::wstring err;
    if (!app_.hostHelpers.printJob.startHelper(exe, args, app_.state.toolsDir, token, err)) {
        printError_ = L"Could not start printer helper: " + err;
    } else {
        app_.hostHelpers.printRunning = true;
    }
    syncButtons();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ThisPcView::toggleMicHelper() {
    if (app_.uiTestMode) {
        return;
    }
    micError_.clear();
    if (app_.hostHelpers.micRunning) {
        app_.hostHelpers.micJob.stopAll();
        app_.hostHelpers.micRunning = false;
        syncButtons();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const std::wstring exe = joinPath(app_.state.toolsDir, L"SecondDeskMicBridge.exe");
    const auto args = widenArgs(core::buildMicHostHelperArgs(9200));
    std::wstring err;
    if (!app_.hostHelpers.micJob.startHelper(exe, args, app_.state.toolsDir, {}, err)) {
        micError_ = L"Could not start microphone helper: " + err;
    } else {
        app_.hostHelpers.micRunning = true;
    }
    syncButtons();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool ThisPcView::onCommand(int id, int notifyCode, HWND) {
    if (notifyCode != BN_CLICKED) {
        return false;
    }
    switch (id) {
        case kIdHostToggle:
            toggleHostConnections();
            return true;
        case kIdHostRefresh:
            hostError_.clear();
            app_.notifyStatusChanged();
            return true;
        case kIdHostApproveDevice:
            approveNewDevice();
            return true;
        case kIdHostPrintSpoolBtn: {
            std::wstring current = widen(app_.state.config.hostSpoolDir);
            if (current.empty()) {
                current = app_.defaultHostSpoolFolder();
            }
            const std::wstring chosen = pickFolderDialog(hwnd_, L"Choose printer spool folder", current);
            if (!chosen.empty()) {
                app_.state.config.hostSpoolDir = narrow(chosen);
                app_.saveState();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return true;
        }
        case kIdHostPrintToggle:
            togglePrintHelper();
            return true;
        case kIdHostMicToggle:
            toggleMicHelper();
            return true;
        default:
            return false;
    }
}

void ThisPcView::onActivated() {
    syncButtons();
}

void ThisPcView::onStatusUpdated() {
    syncButtons();
}

void ThisPcView::onThemeChanged() {
    applyEditThemeAndFont(printTokenEdit_, app_.fonts.get(FontRole::Body), isDarkTheme());
}

void ThisPcView::onDpiChanged() {
    applyEditThemeAndFont(printTokenEdit_, app_.fonts.get(FontRole::Body), isDarkTheme());
}

}  // namespace

std::unique_ptr<View> createThisPcView(AppContext& app) {
    return std::make_unique<ThisPcView>(app);
}

}  // namespace seconddesk::win32
