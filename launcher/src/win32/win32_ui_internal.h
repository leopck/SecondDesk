#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "core/hotkey_manager.h"
#include "core/ini.h"
#include "core/plugin_registry.h"
#include "core/profile_manager.h"
#include "core/sunshine_controller.h"
#include "win32/win32_sunshine.h"
#include "win32/win32_theme.h"
#include "win32/win32_util.h"

#include <windows.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace seconddesk::win32 {

// Control IDs (unique within each parent window).
inline constexpr int kIdNavBase = 100;
inline constexpr int kNavCount = 5;

inline constexpr int kIdConnectHostEdit = 200;
inline constexpr int kIdConnectProfileBase = 210;
inline constexpr int kIdConnectBrowse = 220;
inline constexpr int kIdConnectLaunch = 221;
inline constexpr int kIdConnectPair = 222;
inline constexpr int kIdConnectQuickStream = 223;

inline constexpr int kIdHostStart = 300;
inline constexpr int kIdHostStop = 301;
inline constexpr int kIdHostRestart = 302;
inline constexpr int kIdHostOpenWeb = 303;
inline constexpr int kIdHostOpenConfig = 304;
inline constexpr int kIdHostRefresh = 305;

inline constexpr int kIdProfileBase = 400;
inline constexpr int kIdWidthEdit = 410;
inline constexpr int kIdHeightEdit = 411;
inline constexpr int kIdFpsEdit = 412;
inline constexpr int kIdBitrateEdit = 413;
inline constexpr int kIdFlagBase = 420;
inline constexpr int kIdProfileSave = 430;
inline constexpr int kIdProfileReset = 431;
inline constexpr int kIdPresetBase = 440;
inline constexpr int kIdChordEdit = 460;
inline constexpr int kIdChordApply = 461;
inline constexpr int kIdChordClear = 462;
inline constexpr int kIdChordResetPreset = 463;
// One id per hotkey action. This once overlapped kIdChordEdit: filling the
// edit box looked like an action click, which refilled it until the stack
// overflowed at startup. Keep it last in this window's range.
inline constexpr int kIdActionBase = 470;

inline constexpr int kIdBridgeLaunchBase = 500;
static_assert(kIdActionBase > kIdChordResetPreset &&
                  kIdActionBase + static_cast<int>(core::kHotkeyActionCount) <= kIdBridgeLaunchBase,
              "hotkey action ids overlap other controls");

inline constexpr int kIdDriverCheckBase = 600;
inline constexpr int kIdDriverOpenManager = 610;
inline constexpr int kIdDriverInstallSelected = 611;

inline constexpr UINT kMsgRefreshStatus = WM_APP + 1;

struct LauncherState {
    core::ProfileManager profiles;
    core::HotkeyManager hotkeys;
    core::PluginRegistry registry;
    core::InstallRole role = core::InstallRole::Workstation;
    std::wstring appDir;
    std::wstring toolsDir;
    std::wstring clientDir;
    std::wstring configDir;
    std::wstring configFile;
    std::wstring lastHost = L"127.0.0.1";
    std::wstring moonlightPath;
};

struct AppContext {
    HINSTANCE instance = nullptr;
    LauncherState state;
    FontSet fonts;
    UINT dpi = 96;
    Win32SunshineBackend backend;
    WinHttpHttpsProbe probe;
    std::unique_ptr<core::SunshineStatusController> controller;
    HWND mainWindow = nullptr;
    std::function<void()> onStateChanged;
    std::function<void()> onStatusChanged;

    AppContext();
    bool saveState() const;
    void notifyStateChanged() const;
    void notifyStatusChanged() const;
    void refreshHostStatus();
    std::wstring moonlightExecutable() const;
};

enum class ButtonKind {
    Primary,
    Secondary,
    Danger,
    Ghost,
    Nav,
    Pill,
    Checkbox,
    Row,
};

void moveControl(HWND control, const RECT& rect);
HWND createCustomButton(HWND parent, int id, const std::wstring& text, ButtonKind kind, bool checkable,
                        COLORREF parentBg);
void setButtonChecked(HWND button, bool checked);
bool isButtonChecked(HWND button);
void setButtonText(HWND button, const std::wstring& text);
void setButtonKind(HWND button, ButtonKind kind);

HWND createEdit(HWND parent, int id, HFONT font, const std::wstring& text = {});
std::wstring getEditText(HWND edit);
void setEditText(HWND edit, const std::wstring& text);
bool parseLongText(const std::wstring& text, long& out);
std::wstring trimWideText(const std::wstring& text);

std::wstring pickFileDialog(HWND owner, const wchar_t* title, const wchar_t* filter);
void showInfoMessage(HWND owner, const std::wstring& text, const std::wstring& title = L"SecondDesk");
void showErrorMessage(HWND owner, const std::wstring& text, const std::wstring& title = L"SecondDesk");
std::wstring installRoleDisplayName(core::InstallRole role);
std::wstring scopeDisplayName(core::RoleScope scope);
std::wstring pluginPhaseDisplayName(core::PluginPhase phase);

class View {
public:
    explicit View(AppContext& app) : app_(app) {}
    virtual ~View() = default;
    View(const View&) = delete;
    View& operator=(const View&) = delete;

    bool create(HWND parent, HINSTANCE instance);
    HWND hwnd() const { return hwnd_; }
    void show(bool visible);
    void relayout();
    void notifyActivated();
    void notifyStatusUpdated();
    void notifyStateChanged();
    LRESULT handleMessage(UINT msg, WPARAM wp, LPARAM lp);

protected:
    virtual void onCreate() = 0;
    virtual void onPaint(HDC dc, const RECT& client) = 0;
    virtual void onLayout(const RECT& client) = 0;
    virtual bool onCommand(int id, int notifyCode, HWND control) = 0;
    virtual void onActivated() {}
    virtual void onStatusUpdated() {}
    virtual void onStateChanged() {}

    AppContext& app_;
    HWND hwnd_ = nullptr;
};

std::unique_ptr<View> createConnectView(AppContext& app);
std::unique_ptr<View> createHostServiceView(AppContext& app);
std::unique_ptr<View> createProfilesView(AppContext& app);
std::unique_ptr<View> createBridgesView(AppContext& app);
std::unique_ptr<View> createDriversView(AppContext& app);

}  // namespace seconddesk::win32
