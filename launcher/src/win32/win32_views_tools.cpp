#include "win32/win32_ui_internal.h"

#include <algorithm>
#include <string>
#include <vector>

namespace seconddesk::win32 {
namespace {

bool toolAvailable(const AppContext& app, const core::PluginTool& tool) {
    const std::string toolsDir = narrow(app.state.toolsDir);
    return core::PluginRegistry::isToolAvailable(
        tool, toolsDir, [](const std::string& path) { return fileExists(widen(path)); });
}

std::wstring toolExecutablePath(const AppContext& app, const core::PluginTool& tool) {
    return joinPath(app.state.toolsDir, widen(tool.executable));
}

// ---------------------------------------------------------------------------
// mstsc Bridges view (Phase 2-4 plugin tools)
// ---------------------------------------------------------------------------

class BridgesView final : public View {
public:
    explicit BridgesView(AppContext& app) : View(app) {}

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
        RECT cards[6];
        RECT buttons[6];
    };

    Layout computeLayout(const RECT& client) const;
    void refreshButtons();
    void launchBridge(std::size_t index);
    bool launchTool(const core::PluginTool& tool, const std::vector<std::wstring>& arguments);

    std::vector<HWND> launchButtons_;
    std::wstring note_;
};

BridgesView::Layout BridgesView::computeLayout(const RECT& client) const {
    const UINT dpi = app_.dpi;
    auto S = [dpi](int value) { return scale(value, dpi); };
    Layout layout{};
    const int pad = S(16);
    layout.heading = RECT{pad, S(6), client.right - pad, S(34)};
    layout.subtitle = RECT{pad, S(34), client.right - pad, S(72)};
    const int top = S(78);
    const int gap = S(10);
    const int clientWidth = static_cast<int>(client.right);
    const int clientHeight = static_cast<int>(client.bottom);
    const int cardWidth = std::max(1, (clientWidth - pad * 2 - gap) / 2);
    const int available = std::max(1, clientHeight - top - pad);
    const int cardHeight = std::max(S(140), (available - gap * 2) / 3);
    for (int i = 0; i < 6; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        const int x = pad + col * (cardWidth + gap);
        const int y = top + row * (cardHeight + gap);
        layout.cards[i] = RECT{x, y, x + cardWidth, y + cardHeight};
        layout.buttons[i] = RECT{x + cardWidth - S(104), y + cardHeight - S(36), x + cardWidth - S(12),
                                 y + cardHeight - S(8)};
    }
    return layout;
}

void BridgesView::onCreate() {
    const auto& plugins = app_.state.registry.plugins();
    const std::size_t count = std::min<std::size_t>(6, plugins.size());
    for (std::size_t i = 0; i < count; ++i) {
        HWND button = createCustomButton(hwnd_, kIdBridgeLaunchBase + static_cast<int>(i), L"Launch",
                                         ButtonKind::Secondary, false, theme::kPanel);
        launchButtons_.push_back(button);
    }
    refreshButtons();
}

void BridgesView::refreshButtons() {
    const auto& plugins = app_.state.registry.plugins();
    for (std::size_t i = 0; i < launchButtons_.size() && i < plugins.size(); ++i) {
        const bool available = toolAvailable(app_, plugins[i]);
        EnableWindow(launchButtons_[i], available ? TRUE : FALSE);
        setButtonText(launchButtons_[i], available ? L"Launch" : L"Not installed");
    }
}

void BridgesView::onLayout(const RECT& client) {
    const Layout layout = computeLayout(client);
    const auto& plugins = app_.state.registry.plugins();
    const std::size_t count = std::min<std::size_t>({launchButtons_.size(), plugins.size(),
                                                     static_cast<std::size_t>(6)});
    for (std::size_t i = 0; i < count; ++i) {
        moveControl(launchButtons_[i], layout.buttons[i]);
    }
}

void BridgesView::onPaint(HDC dc, const RECT& client) {
    const Layout layout = computeLayout(client);
    const UINT dpi = app_.dpi;
    drawTextLine(dc, L"mstsc Bridges", layout.heading, theme::kText, app_.fonts.get(FontRole::Heading),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (note_.empty()) {
        drawTextLine(dc,
                     L"Phase 2-4 user-mode parity tools. Helpers run in your user session, not as LocalSystem. "
                     L"Install or stage executables under the tools folder next to SecondDeskLauncher.exe.",
                     layout.subtitle, theme::kTextMuted, app_.fonts.get(FontRole::Small),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else {
        drawTextLine(dc, note_, layout.subtitle, theme::kAccent, app_.fonts.get(FontRole::Small),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    const auto& plugins = app_.state.registry.plugins();
    const std::size_t count = std::min<std::size_t>(6, plugins.size());
    for (std::size_t i = 0; i < count; ++i) {
        const core::PluginTool& tool = plugins[i];
        const RECT& card = layout.cards[i];
        fillRoundedRect(dc, card, scale(10, dpi), theme::kPanel, theme::kBorder, 1);
        const int left = static_cast<int>(card.left) + scale(14, dpi);
        const int right = static_cast<int>(card.right) - scale(14, dpi);
        const int top = static_cast<int>(card.top);
        const int bottom = static_cast<int>(card.bottom);

        drawTextLine(dc, widen(tool.displayName),
                     RECT{left, top + scale(8, dpi), right - scale(110, dpi), top + scale(28, dpi)}, theme::kText,
                     app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        const std::wstring badge =
            pluginPhaseDisplayName(tool.phase) + L" - " + scopeDisplayName(tool.scope);
        drawTextLine(dc, badge,
                     RECT{right - scale(112, dpi), top + scale(8, dpi), right, top + scale(28, dpi)},
                     theme::kAccent, app_.fonts.get(FontRole::Small),
                     DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        drawTextLine(dc, widen(tool.summary),
                     RECT{left, top + scale(30, dpi), right, top + scale(68, dpi)}, theme::kTextMuted,
                     app_.fonts.get(FontRole::Small), DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS);
        drawTextLine(dc, widen(tool.usage),
                     RECT{left, top + scale(70, dpi), right, top + scale(88, dpi)}, theme::kTextDim,
                     app_.fonts.get(FontRole::Mono),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        drawTextLine(dc, widen(tool.limitation),
                     RECT{left, top + scale(90, dpi), right, std::max(top + scale(94, dpi), bottom - scale(36, dpi))},
                     theme::kWarning, app_.fonts.get(FontRole::Small),
                     DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS);

        const bool available = toolAvailable(app_, tool);
        drawTextLine(dc, available ? L"Available in tools folder" : L"Not installed in tools folder",
                     RECT{left, bottom - scale(30, dpi), right - scale(110, dpi), bottom - scale(8, dpi)},
                     available ? theme::kSuccess : theme::kWarning, app_.fonts.get(FontRole::Small),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
}

void BridgesView::onActivated() {
    refreshButtons();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void BridgesView::onStateChanged() {
    refreshButtons();
}

bool BridgesView::launchTool(const core::PluginTool& tool, const std::vector<std::wstring>& arguments) {
    const std::wstring executable = toolExecutablePath(app_, tool);
    std::wstring error;
    if (!launchProcess(executable, joinArguments(arguments), app_.state.toolsDir, error)) {
        showErrorMessage(hwnd_, L"Could not launch " + widen(tool.displayName) + L":\n" + error);
        return false;
    }
    return true;
}

void BridgesView::launchBridge(std::size_t index) {
    const auto& plugins = app_.state.registry.plugins();
    if (index >= plugins.size() || index >= 6) {
        return;
    }
    const core::PluginTool& tool = plugins[index];
    if (!toolAvailable(app_, tool)) {
        showErrorMessage(hwnd_, L"Executable not found in the tools folder:\n" +
                                    toolExecutablePath(app_, tool));
        return;
    }
    if (tool.id == "webdav-bridge") {
        const std::wstring token = app_.bridgeToken();
        if (token.empty()) {
            showErrorMessage(hwnd_, L"Could not generate a random loopback authentication token.");
            return;
        }
        const std::wstring folder = pickFolderDialog(hwnd_, L"Select the folder to expose over loopback WebDAV");
        if (folder.empty()) {
            return;
        }
        if (!launchTool(tool, {L"--root", folder, L"--port", L"8090", L"--token", token, L"--user", L"seconddesk",
                               L"--password", token})) {
            return;
        }
        showInfoMessage(hwnd_,
                        L"Loopback WebDAV bridge started.\n\nURL: http://127.0.0.1:8090/\nUser: seconddesk\n"
                        L"Token / password: " + token +
                            L"\n\nMount it with the built-in Windows WebClient redirector:\n"
                            L"  net use Z: http://127.0.0.1:8090/ /user:seconddesk " + token +
                            L"\n\nHTTP WebClient may require BasicAuthLevel=2 under "
                            L"HKLM\\SYSTEM\\CurrentControlSet\\Services\\WebClient\\Parameters.\n\n"
                            L"Close the helper console to stop sharing. User-mode WebDAV is not a kernel "
                            L"filesystem and does not use SMB port 445.");
        note_ = L"WebDAV bridge started on port 8090 for " + folder;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (tool.id == "print-relay") {
        const std::wstring token = app_.bridgeToken();
        if (token.empty()) {
            showErrorMessage(hwnd_, L"Could not generate a random print relay token.");
            return;
        }
        const int mode = MessageBoxW(hwnd_,
                                     L"Run the PDF print relay as:\n\n"
                                     L"Yes = Host (watch a spool folder and send to a client)\n"
                                     L"No = Client (receive PDFs and print locally)",
                                     L"SecondDesk Print Relay", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (mode == IDCANCEL || mode == 0) {
            return;
        }
        if (mode == IDYES) {
            const std::wstring folder = pickFolderDialog(hwnd_, L"Select the host PDF spool folder");
            if (folder.empty()) {
                return;
            }
            std::wstring endpoint = L"127.0.0.1:9100";
            if (!promptTextDialog(hwnd_, L"SecondDesk Print Relay",
                                  L"Client receiver address (host:port)", L"127.0.0.1:9100", endpoint)) {
                return;
            }
            if (endpoint.find(L':') == std::wstring::npos) {
                showErrorMessage(hwnd_, L"Enter the client receiver as host:port, for example 192.168.1.20:9100.");
                return;
            }
            if (!launchTool(tool, {L"--host", L"--spool-dir", folder, L"--connect", endpoint, L"--token", token})) {
                return;
            }
            showInfoMessage(hwnd_, L"Print relay host watcher started.\n\nSpool folder: " + folder +
                                       L"\nClient endpoint: " + endpoint + L"\nToken: " + token +
                                       L"\n\nStart the client receiver with the same token:\n"
                                       L"  SecondDeskPrintRelay.exe --client --bind 0.0.0.0:9100 --token " +
                                       token + L" --print");
            note_ = L"Print relay host watching " + folder + L" -> " + endpoint;
        } else {
            std::wstring bindAddress = L"127.0.0.1:9100";
            if (!promptTextDialog(hwnd_, L"SecondDesk Print Relay",
                                  L"Client bind address (address:port; use 0.0.0.0:9100 for LAN clients)",
                                  L"127.0.0.1:9100", bindAddress)) {
                return;
            }
            if (bindAddress.find(L':') == std::wstring::npos) {
                showErrorMessage(hwnd_, L"Enter a bind address as address:port, for example 0.0.0.0:9100.");
                return;
            }
            if (!launchTool(tool, {L"--client", L"--bind", bindAddress, L"--token", token, L"--print"})) {
                return;
            }
            showInfoMessage(hwnd_, L"Print relay client receiver started on " + bindAddress + L".\n\nToken: " +
                                       token +
                                       L"\n\nReceived PDFs are sent to the Windows print handler for the default "
                                       L"printer.");
            note_ = L"Print relay client listening on " + bindAddress;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (tool.id == "mic-bridge") {
        const int mode = MessageBoxW(hwnd_,
                                     L"Run the microphone bridge as:\n\n"
                                     L"Yes = Client (capture this PC's microphone and send)\n"
                                     L"No = Host (receive and render to a WASAPI output device)",
                                     L"SecondDesk Microphone Bridge", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (mode == IDCANCEL || mode == 0) {
            return;
        }
        if (mode == IDYES) {
            std::wstring endpoint = L"127.0.0.1:9200";
            if (!promptTextDialog(hwnd_, L"SecondDesk Microphone Bridge",
                                  L"Host address (host:port)", L"127.0.0.1:9200", endpoint)) {
                return;
            }
            if (endpoint.find(L':') == std::wstring::npos) {
                showErrorMessage(hwnd_, L"Enter the host endpoint as host:port, for example 192.168.1.20:9200.");
                return;
            }
            if (!launchTool(tool, {L"--client", L"--connect", endpoint})) {
                return;
            }
            showInfoMessage(hwnd_,
                            L"Microphone bridge client started toward " + endpoint +
                                L" using UDP.\n\n"
                                L"Run the host side on the remote PC. The host renders 48 kHz 16-bit PCM to a "
                                L"WASAPI output endpoint; use a virtual audio cable if applications must see it as "
                                L"a microphone. Pass --transport tcp or --mute on the command line for those "
                                L"options.");
            note_ = L"Microphone bridge client -> " + endpoint;
        } else {
            std::wstring bindAddress = L"127.0.0.1:9200";
            if (!promptTextDialog(hwnd_, L"SecondDesk Microphone Bridge",
                                  L"Host bind address (address:port; use 0.0.0.0:9200 for LAN clients)",
                                  L"127.0.0.1:9200", bindAddress)) {
                return;
            }
            if (bindAddress.find(L':') == std::wstring::npos) {
                showErrorMessage(hwnd_, L"Enter a bind address as address:port, for example 0.0.0.0:9200.");
                return;
            }
            if (!launchTool(tool, {L"--host", L"--bind", bindAddress})) {
                return;
            }
            showInfoMessage(hwnd_,
                            L"Microphone bridge host started on " + bindAddress +
                                L" using UDP.\n\n"
                                L"48 kHz 16-bit PCM is rendered to the default WASAPI output endpoint. Use a "
                                L"virtual audio cable to expose it to applications as a microphone. Pass "
                                L"--transport tcp on the command line to use TCP.");
            note_ = L"Microphone bridge host listening on " + bindAddress;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (tool.id == "driver-manager") {
        std::vector<std::string> raw;
        std::string error;
        if (!app_.state.registry.buildDriverManagerArguments(app_.state.role, {}, raw, &error)) {
            showErrorMessage(hwnd_, L"Could not build Driver Manager arguments:\n" + widen(error));
            return;
        }
        std::vector<std::wstring> arguments;
        arguments.reserve(raw.size());
        for (const std::string& arg : raw) {
            arguments.push_back(widen(arg));
        }
        if (!launchTool(tool, arguments)) {
            return;
        }
        note_ = L"Driver Manager catalog opened in mere-aggregate mode";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (tool.id == "curtain-mode") {
        const std::wstring parentPid = std::to_wstring(GetCurrentProcessId());
        if (!launchTool(tool, {L"--parent-pid", parentPid})) {
            return;
        }
        showInfoMessage(hwnd_,
                        L"Privacy Curtain helper started.\n\n"
                        L"Physical monitors are covered and blanked while virtual displays stay capturable. "
                        L"Restore happens on helper exit, disconnect, or if this launcher process exits (watchdog).\n\n"
                        L"Limit: this is unlocked-session curtain mode, NOT Winlogon lock isolation.");
        note_ = L"Privacy Curtain helper started";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (tool.id == "remoteapp") {
        std::wstring titleSelector;
        if (!promptTextDialog(hwnd_, L"SecondDesk RemoteApp Tracker",
                              L"Window title substring (leave empty for the foreground window; CLI also accepts "
                              L"--pid PID or --window HANDLE)",
                              L"", titleSelector)) {
            return;
        }
        std::vector<std::wstring> arguments;
        if (!trimWideText(titleSelector).empty()) {
            arguments.push_back(L"--title");
            arguments.push_back(trimWideText(titleSelector));
        }
        if (!launchTool(tool, arguments)) {
            return;
        }
        showInfoMessage(hwnd_,
                        L"Experimental RemoteApp window tracker started.\n\n"
                        L"It tracks one root window plus owned popups and emits JSON geometry updates for "
                        L"window-scoped streaming.\n\n"
                        L"Limit: experimental geometry tracking only; no RDP RAIL shell integration or process "
                        L"isolation.");
        note_ = L"RemoteApp window tracker started";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (!launchTool(tool, {})) {
        return;
    }
}

bool BridgesView::onCommand(int id, int notifyCode, HWND control) {
    (void)notifyCode;
    (void)control;
    if (id >= kIdBridgeLaunchBase && id < kIdBridgeLaunchBase + 6) {
        launchBridge(static_cast<std::size_t>(id - kIdBridgeLaunchBase));
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Driver Add-Ons view
// ---------------------------------------------------------------------------

class DriversView final : public View {
public:
    explicit DriversView(AppContext& app) : View(app) {}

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
        RECT roleBanner;
        RECT driverCards[4];
        RECT checkboxes[4];
        RECT openManager;
        RECT installSelected;
        RECT note;
        RECT status;
    };

    Layout computeLayout(const RECT& client) const;
    void updateDriverControls();
    bool driverAvailableOnRole(std::size_t index) const;
    core::PluginTool driverManagerTool() const;

    std::vector<HWND> checkButtons_;
    HWND openManagerButton_ = nullptr;
    HWND installSelectedButton_ = nullptr;
    std::wstring statusMessage_;
};

DriversView::Layout DriversView::computeLayout(const RECT& client) const {
    const UINT dpi = app_.dpi;
    auto S = [dpi](int value) { return scale(value, dpi); };
    Layout layout{};
    const int pad = S(20);
    const int right = static_cast<int>(client.right) - pad;
    layout.heading = RECT{pad, S(8), right, S(36)};
    layout.subtitle = RECT{pad, S(36), right, S(88)};
    layout.roleBanner = RECT{pad, S(90), right, S(138)};
    const int cardsTop = S(146);
    const int cardHeight = S(64);
    const int cardGap = S(6);
    for (int i = 0; i < 4; ++i) {
        const int y = cardsTop + i * (cardHeight + cardGap);
        layout.driverCards[i] = RECT{pad, y, right, y + cardHeight};
        layout.checkboxes[i] = RECT{pad + S(12), y + S(4), pad + S(300), y + S(28)};
    }
    const int buttonsY = cardsTop + 4 * (cardHeight + cardGap) + S(6);
    layout.openManager = RECT{pad, buttonsY, pad + S(230), buttonsY + S(32)};
    layout.installSelected = RECT{layout.openManager.right + S(8), buttonsY,
                                  layout.openManager.right + S(8) + S(240), buttonsY + S(32)};
    layout.status = RECT{pad, buttonsY + S(40), right, buttonsY + S(70)};
    layout.note = RECT{pad, buttonsY + S(76), right, buttonsY + S(140)};
    return layout;
}

void DriversView::onCreate() {
    const auto& drivers = app_.state.registry.drivers();
    const std::size_t count = std::min<std::size_t>(4, drivers.size());
    for (std::size_t i = 0; i < count; ++i) {
        HWND button = createCustomButton(hwnd_, kIdDriverCheckBase + static_cast<int>(i),
                                         widen(drivers[i].displayName), ButtonKind::Checkbox, true, theme::kPanel);
        checkButtons_.push_back(button);
    }
    openManagerButton_ = createCustomButton(hwnd_, kIdDriverOpenManager, L"Open Driver Manager (Catalog)",
                                            ButtonKind::Secondary, false, theme::kBackground);
    installSelectedButton_ = createCustomButton(hwnd_, kIdDriverInstallSelected, L"Show Selected Notices",
                                                ButtonKind::Primary, false, theme::kBackground);
    updateDriverControls();
}

core::PluginTool DriversView::driverManagerTool() const {
    if (const core::PluginTool* existing = app_.state.registry.findPlugin("driver-manager")) {
        return *existing;
    }
    core::PluginTool tool;
    tool.id = "driver-manager";
    tool.displayName = "Signed Driver Add-On Manager";
    tool.executable = "SecondDeskDriverManager.exe";
    return tool;
}

bool DriversView::driverAvailableOnRole(std::size_t index) const {
    const auto& drivers = app_.state.registry.drivers();
    if (index >= drivers.size()) {
        return false;
    }
    return app_.state.registry.driverAllowedOnRole(drivers[index].id, app_.state.role);
}

void DriversView::updateDriverControls() {
    const auto& drivers = app_.state.registry.drivers();
    const std::wstring managerPath = toolExecutablePath(app_, driverManagerTool());
    const bool managerAvailable = fileExists(managerPath);
    bool anySelected = false;
    for (std::size_t i = 0; i < checkButtons_.size() && i < drivers.size(); ++i) {
        const bool allowed = driverAvailableOnRole(i);
        const bool usable = allowed && managerAvailable;
        if (!usable) {
            setButtonChecked(checkButtons_[i], false);
        }
        EnableWindow(checkButtons_[i], usable ? TRUE : FALSE);
        if (usable && isButtonChecked(checkButtons_[i])) {
            anySelected = true;
        }
    }
    EnableWindow(openManagerButton_, managerAvailable ? TRUE : FALSE);
    EnableWindow(installSelectedButton_, (managerAvailable && anySelected) ? TRUE : FALSE);
}

void DriversView::onLayout(const RECT& client) {
    const Layout layout = computeLayout(client);
    for (std::size_t i = 0; i < checkButtons_.size() && i < 4; ++i) {
        moveControl(checkButtons_[i], layout.checkboxes[i]);
    }
    auto place = [](HWND hwnd, const RECT& rect) { moveControl(hwnd, rect); };
    place(openManagerButton_, layout.openManager);
    place(installSelectedButton_, layout.installSelected);
}

void DriversView::onPaint(HDC dc, const RECT& client) {
    const Layout layout = computeLayout(client);
    const UINT dpi = app_.dpi;
    drawTextLine(dc, L"Driver Add-Ons", layout.heading, theme::kText, app_.fonts.get(FontRole::Heading),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc,
                 L"Optional Phase 3 signed third-party driver add-ons. SecondDesk verifies SHA-256 digests, "
                 L"enforces role direction, and runs official installers only as separate works (GPLv3 mere "
                 L"aggregate). It does not bundle, link, or relicense third-party drivers.",
                 layout.subtitle, theme::kTextMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS);

    fillRoundedRect(dc, layout.roleBanner, scale(10, dpi), theme::kPanel, theme::kBorder, 1);
    drawTextLine(dc, L"Installation role: " + installRoleDisplayName(app_.state.role),
                 RECT{layout.roleBanner.left + scale(14, dpi), layout.roleBanner.top + scale(6, dpi),
                      layout.roleBanner.right - scale(14, dpi), layout.roleBanner.top + scale(26, dpi)},
                 theme::kText, app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc,
                 L"USB/IP exporter (usbipd-win) requires Client Only; importer (usbip-win2) requires Host Only. "
                 L"SudoVDA allows Host Only or Workstation; WinFsp allows Client Only or Workstation.",
                 RECT{layout.roleBanner.left + scale(14, dpi), layout.roleBanner.top + scale(26, dpi),
                      layout.roleBanner.right - scale(14, dpi), layout.roleBanner.bottom - scale(6, dpi)},
                 theme::kTextMuted, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    const auto& drivers = app_.state.registry.drivers();
    const std::size_t count = std::min<std::size_t>(4, drivers.size());
    for (std::size_t i = 0; i < count; ++i) {
        const core::DriverAddon& driver = drivers[i];
        const RECT& card = layout.driverCards[i];
        const bool allowed = driverAvailableOnRole(i);
        fillRoundedRect(dc, card, scale(8, dpi), theme::kPanel, theme::kBorder, 1);
        const int left = card.left + scale(14, dpi);
        const int right = card.right - scale(14, dpi);
        const std::wstring scope = scopeDisplayName(driver.scope);
        drawTextLine(dc, allowed ? scope : scope + L" - not available on this role",
                     RECT{right - scale(240, dpi), card.top + scale(3, dpi), right, card.top + scale(21, dpi)},
                     allowed ? theme::kAccent : theme::kWarning, app_.fonts.get(FontRole::Small),
                     DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        drawTextLine(dc, widen(driver.summary),
                     RECT{left, card.top + scale(29, dpi), right, card.top + scale(45, dpi)}, theme::kTextMuted,
                     app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        const std::wstring meta = L"License: " + widen(driver.licenseName) + L"   Upstream: " +
                                  widen(driver.upstreamUrl);
        drawTextLine(dc, meta,
                     RECT{left, card.top + scale(45, dpi), right, card.top + scale(61, dpi)}, theme::kTextDim,
                     app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    if (!statusMessage_.empty()) {
        drawWrappedText(dc, statusMessage_, layout.status.left, layout.status.top,
                        layout.status.right - layout.status.left, theme::kAccent,
                        app_.fonts.get(FontRole::Small));
    } else if (!fileExists(toolExecutablePath(app_, driverManagerTool()))) {
        drawWrappedText(dc, L"SecondDeskDriverManager.exe is not installed in the tools folder.",
                        layout.status.left, layout.status.top, layout.status.right - layout.status.left,
                        theme::kWarning, app_.fonts.get(FontRole::Small));
    }
    const std::wstring note =
        L"Select one add-on for its license/source notice, or open the catalog. DriverManager runs unprivileged "
        L"for notices; it verifies SHA-256 plus Authenticode and requests UAC only when running a separately "
        L"downloaded official installer (--install-file PATH --sha256 HEX).";
    drawWrappedText(dc, note, layout.note.left, layout.note.top, layout.note.right - layout.note.left,
                    theme::kTextDim, app_.fonts.get(FontRole::Small));
}

bool DriversView::onCommand(int id, int notifyCode, HWND control) {
    (void)notifyCode;
    (void)control;
    if (id >= kIdDriverCheckBase && id < kIdDriverCheckBase + 4) {
        const int clickedIndex = id - kIdDriverCheckBase;
        if (clickedIndex >= 0 && clickedIndex < static_cast<int>(checkButtons_.size()) &&
            isButtonChecked(checkButtons_[static_cast<std::size_t>(clickedIndex)])) {
            // SecondDeskDriverManager accepts one --select per invocation, so
            // the notice selector behaves as a single-choice list.
            for (int i = 0; i < static_cast<int>(checkButtons_.size()); ++i) {
                if (i != clickedIndex) {
                    setButtonChecked(checkButtons_[static_cast<std::size_t>(i)], false);
                }
            }
        }
        updateDriverControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id == kIdDriverOpenManager) {
        const core::PluginTool tool = driverManagerTool();
        const std::wstring executable = toolExecutablePath(app_, tool);
        if (!fileExists(executable)) {
            showErrorMessage(hwnd_, L"SecondDeskDriverManager.exe was not found in the tools folder:\n" +
                                        executable);
            return true;
        }
        std::vector<std::string> rawArgs;
        std::string error;
        if (!app_.state.registry.buildDriverManagerArguments(app_.state.role, {}, rawArgs, &error)) {
            showErrorMessage(hwnd_, L"Could not build Driver Manager arguments:\n" + widen(error));
            return true;
        }
        std::vector<std::wstring> wideArgs;
        for (const std::string& arg : rawArgs) {
            wideArgs.push_back(widen(arg));
        }
        std::wstring launchError;
        if (!launchProcess(executable, joinArguments(wideArgs), app_.state.toolsDir, launchError)) {
            showErrorMessage(hwnd_, L"Could not launch SecondDeskDriverManager:\n" + launchError);
            return true;
        }
        statusMessage_ = L"Opened SecondDeskDriverManager catalog in mere-aggregate mode.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id == kIdDriverInstallSelected) {
        const auto& drivers = app_.state.registry.drivers();
        std::vector<std::string> selected;
        for (std::size_t i = 0; i < checkButtons_.size() && i < drivers.size(); ++i) {
            if (driverAvailableOnRole(i) && isButtonChecked(checkButtons_[i])) {
                selected.push_back(drivers[i].id);
            }
        }
        if (selected.empty()) {
            showErrorMessage(hwnd_, L"Select at least one driver add-on that is allowed on this role.");
            return true;
        }
        std::vector<std::string> rawArgs;
        std::string error;
        if (!app_.state.registry.buildDriverManagerArguments(app_.state.role, selected, rawArgs, &error)) {
            showErrorMessage(hwnd_, L"Invalid driver selection:\n" + widen(error));
            return true;
        }
        const core::PluginTool tool = driverManagerTool();
        const std::wstring executable = toolExecutablePath(app_, tool);
        std::vector<std::wstring> wideArgs;
        for (const std::string& arg : rawArgs) {
            wideArgs.push_back(widen(arg));
        }
        std::wstring launchError;
        if (!launchProcess(executable, joinArguments(wideArgs), app_.state.toolsDir, launchError)) {
            showErrorMessage(hwnd_, L"Could not launch SecondDeskDriverManager:\n" + launchError);
            return true;
        }
        statusMessage_ = L"Opened SecondDeskDriverManager for the selected add-on in mere-aggregate mode. "
                         L"Obtain the official installer and its SHA-256 from the upstream release, then use "
                         L"--install-file PATH --sha256 HEX.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    return false;
}

void DriversView::onActivated() {
    updateDriverControls();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void DriversView::onStateChanged() {
    updateDriverControls();
}

}  // namespace

std::unique_ptr<View> createBridgesView(AppContext& app) {
    return std::make_unique<BridgesView>(app);
}

std::unique_ptr<View> createDriversView(AppContext& app) {
    return std::make_unique<DriversView>(app);
}

}  // namespace seconddesk::win32
