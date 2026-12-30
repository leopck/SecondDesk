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
        RECT cards[5];
        RECT buttons[5];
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
    for (int i = 0; i < 5; ++i) {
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
    const std::size_t count = std::min<std::size_t>(5, plugins.size());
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
        const bool available = plugins[i].launchable && toolAvailable(app_, plugins[i]);
        EnableWindow(launchButtons_[i], available ? TRUE : FALSE);
        if (!plugins[i].launchable) {
            setButtonText(launchButtons_[i], L"Not available yet");
        } else {
            setButtonText(launchButtons_[i], available ? L"Launch" : L"Not installed");
        }
    }
}

void BridgesView::onLayout(const RECT& client) {
    const Layout layout = computeLayout(client);
    const auto& plugins = app_.state.registry.plugins();
    const std::size_t count = std::min<std::size_t>({launchButtons_.size(), plugins.size(),
                                                     static_cast<std::size_t>(5)});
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
    const std::size_t count = std::min<std::size_t>(5, plugins.size());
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

        const bool available = tool.launchable && toolAvailable(app_, tool);
        const std::wstring status = !tool.launchable ? L"Not available yet - bulk connection required"
                                                     : available ? L"Available in tools folder"
                                                                 : L"Not installed in tools folder";
        drawTextLine(dc, status,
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
    if (index >= plugins.size() || index >= 5) {
        return;
    }
    const core::PluginTool& tool = plugins[index];
    if (!tool.launchable) {
        note_ = L"Not available yet. This feature needs the bulk connection.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (!toolAvailable(app_, tool)) {
        showErrorMessage(hwnd_, L"Executable not found in the tools folder:\n" +
                                    toolExecutablePath(app_, tool));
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

    if (!launchTool(tool, {})) {
        return;
    }
}

bool BridgesView::onCommand(int id, int notifyCode, HWND control) {
    (void)notifyCode;
    (void)control;
    if (id >= kIdBridgeLaunchBase && id < kIdBridgeLaunchBase + 5) {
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
                 L"These entries only launch official installers that you download yourself. SecondDesk does "
                 L"not download or bundle USB, virtual display, or filesystem drivers. It verifies SHA-256 "
                 L"and Authenticode before running an installer as a separate work.",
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
        L"Select one add-on for its license/source notice, or open the catalog. To install, download the "
        L"official installer yourself. DriverManager only launches that file after SHA-256 and Authenticode "
        L"checks (--install-file PATH --sha256 HEX), and requests UAC only for the installer.";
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
