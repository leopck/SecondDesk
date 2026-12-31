#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "core/computer_store.h"
#include "core/host_sharing_config.h"
#include "core/hotkey_manager.h"
#include "core/launcher_config.h"
#include "core/profile_manager.h"
#include "core/service_session.h"
#include "core/sunshine_controller.h"
#include "win32/win32_process.h"
#include "win32/win32_sunshine.h"
#include "win32/win32_theme.h"
#include "win32/win32_util.h"

#include <windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace seconddesk::win32 {

// ---------------------------------------------------------------------------
// Control IDs (strictly disjoint per parent window, checked by static_assert)
// ---------------------------------------------------------------------------

// Main window navigation (3 places)
inline constexpr int kIdNavBase = 100;
inline constexpr int kNavCount = 3;
inline constexpr int kNavComputers = 0;
inline constexpr int kNavThisPc = 1;
inline constexpr int kNavSettings = 2;

// Computers view (200..299)
inline constexpr int kIdCompAdd = 200;
inline constexpr int kIdCompPagePrev = 201;
inline constexpr int kIdCompPageNext = 202;
inline constexpr int kIdCompNameEdit = 203;
inline constexpr int kIdCompAddrEdit = 204;
inline constexpr int kIdCompFormSave = 205;
inline constexpr int kIdCompFormCancel = 206;
inline constexpr int kIdCompCancelPair = 207;

inline constexpr int kMaxVisibleCards = 3;
inline constexpr int kIdCompCardConnectBase = 210;  // 210..212
inline constexpr int kIdCompCardPairBase = 215;     // 215..217
inline constexpr int kIdCompCardRenameBase = 220;   // 220..222
inline constexpr int kIdCompCardRemoveBase = 225;   // 225..227

inline constexpr int kIdOptDispSeparate = 240;
inline constexpr int kIdOptDispCombined = 241;
inline constexpr int kIdOptDispOne = 242;
inline constexpr int kIdOptQualWork = 243;
inline constexpr int kIdOptQualGame = 244;
inline constexpr int kIdOptQualCustom = 245;
inline constexpr int kIdOptSvcDrive = 246;
inline constexpr int kIdOptSvcPrint = 247;
inline constexpr int kIdOptSvcMic = 248;
inline constexpr int kIdCompCopyMount = 250;
inline constexpr int kIdCompCopyPrintToken = 251;

static_assert(kIdCompCardConnectBase + kMaxVisibleCards <= kIdCompCardPairBase, "connect/pair id overlap");
static_assert(kIdCompCardPairBase + kMaxVisibleCards <= kIdCompCardRenameBase, "pair/rename id overlap");
static_assert(kIdCompCardRenameBase + kMaxVisibleCards <= kIdCompCardRemoveBase, "rename/remove id overlap");
static_assert(kIdCompCardRemoveBase + kMaxVisibleCards <= kIdOptDispSeparate, "card/option id overlap");

// This PC view (300..349)
inline constexpr int kIdHostToggle = 300;
inline constexpr int kIdHostRefresh = 301;
inline constexpr int kIdHostApproveDevice = 302;
inline constexpr int kIdHostPrintTokenEdit = 303;
inline constexpr int kIdHostPrintSpoolBtn = 304;
inline constexpr int kIdHostPrintToggle = 305;
inline constexpr int kIdHostMicToggle = 306;
inline constexpr int kIdHostPrintPaste = 307;
inline constexpr int kIdHostTabConnections = 310;
inline constexpr int kIdHostTabAway = 311;
inline constexpr int kIdAwayCopyAddress = 312;
inline constexpr int kIdAwayRefresh = 313;
inline constexpr int kIdAwayServerEdit = 314;
inline constexpr int kIdAwayKeyEdit = 315;
inline constexpr int kIdAwayJoin = 316;
inline constexpr int kIdAwayGuide = 317;
inline constexpr int kIdAwayGetTailscale = 318;

// Settings view (400..499)
inline constexpr int kIdSetTabShortcuts = 400;
inline constexpr int kIdSetTabQuality = 401;
inline constexpr int kIdSetTabFolder = 402;
inline constexpr int kIdSetTabAbout = 403;

inline constexpr int kIdSetPresetSimple = 410;
inline constexpr int kIdSetPresetClassic = 411;
inline constexpr int kIdSetPresetAlt = 412;

inline constexpr int kIdSetQualWork = 415;
inline constexpr int kIdSetQualGame = 416;
inline constexpr int kIdSetQualCustom = 417;
inline constexpr int kIdSetWidthEdit = 418;
inline constexpr int kIdSetHeightEdit = 419;
inline constexpr int kIdSetFpsEdit = 420;
inline constexpr int kIdSetBitrateEdit = 421;
inline constexpr int kIdSetFlagYuv444 = 422;
inline constexpr int kIdSetFlagHdr = 423;
inline constexpr int kIdSetFlagVsync = 424;
inline constexpr int kIdSetFlagPacing = 425;
inline constexpr int kIdSetFlagClipboard = 426;
inline constexpr int kIdSetFlagGameOpts = 427;
inline constexpr int kIdSetQualSave = 428;
inline constexpr int kIdSetQualReset = 429;

inline constexpr int kIdSetFolderEdit = 430;
inline constexpr int kIdSetFolderBrowse = 431;
inline constexpr int kIdSetFolderOpen = 432;

inline constexpr int kIdSetOpenLicense = 433;
inline constexpr int kIdSetOpenCredits = 434;
inline constexpr int kIdSetOpenDrivers = 435;
inline constexpr int kIdSetOpenCurtain = 436;
inline constexpr int kIdSetClientEdit = 437;
inline constexpr int kIdSetClientBrowse = 438;

inline constexpr int kIdSetHotkeyBtnBase = 445;    // 445..456 (12 actions)
inline constexpr int kIdSetHotkeyClearBase = 465;  // 465..476 (12 actions)

static_assert(kIdSetClientBrowse < kIdSetHotkeyBtnBase, "settings/hotkey btn id overlap");
static_assert(kIdSetHotkeyBtnBase + static_cast<int>(core::kHotkeyActionCount) <= kIdSetHotkeyClearBase,
              "hotkey btn/clear id overlap");
static_assert(kIdSetHotkeyClearBase + static_cast<int>(core::kHotkeyActionCount) <= 500,
              "hotkey clear id overflow");

// Custom window messages
inline constexpr UINT kMsgRefreshStatus = WM_APP + 1;
inline constexpr UINT kMsgServiceLine = WM_APP + 2;
inline constexpr UINT kMsgStreamEnded = WM_APP + 3;
inline constexpr UINT kMsgPairEnded = WM_APP + 4;
inline constexpr UINT kMsgAwayUpdated = WM_APP + 5;

// Logical design size (scaled by DPI)
inline constexpr int kLogicalWindowWidth = 1020;
inline constexpr int kLogicalWindowHeight = 700;
inline constexpr int kLogicalSidebarWidth = 190;
inline constexpr int kLogicalHeaderHeight = 58;

enum class ButtonKind {
    Primary,
    Secondary,
    Danger,
    Ghost,
    Nav,
    Pill,
    Switch,
    Checkbox,
    KeyRecord,
};

// Surface behind a rounded button so outer corner pixels always match the host
// surface in both light and dark themes.
enum class SurfaceBg {
    Page,
    Panel,
    Sidebar,
    AccentSoft,
};

struct LauncherState {
    core::LauncherConfig config;
    core::InstallRole role = core::InstallRole::Workstation;
    std::wstring appDir;
    std::wstring toolsDir;
    std::wstring clientDir;
    std::wstring licensesDir;
    std::wstring configDir;
    std::wstring configFile;
    std::wstring loadWarning;
};

struct ActiveSessionState {
    bool running = false;
    std::string computerId;
    std::string computerName;
    std::string driveToken;
    std::string printToken;
    std::uint16_t hostDrivePort = 8090;
    core::ServiceSessionTracker tracker;
    HelperJob helpers;
    StreamProcessRunner client;
};

struct ActivePairingState {
    bool running = false;
    std::string computerId;
    std::string computerName;
    std::string pin;
    bool checking = false;   // Pairing ended; asking the other PC whether it accepted us.
    std::wstring problem;    // Shown once on the Computers page.
    PairProcessRunner runner;
};

struct HostHelpersState {
    HelperJob printJob;
    HelperJob micJob;
    bool printRunning = false;
    bool micRunning = false;
};

struct AppContext {
    HINSTANCE instance = nullptr;
    bool uiTestMode = false;
    bool closingHiddenForStream = false;
    LauncherState state;
    ActiveSessionState session;
    ActivePairingState pairing;
    HostHelpersState hostHelpers;
    FontSet fonts;
    UINT dpi = 96;
    Win32SunshineBackend backend;
    WinHttpHttpsProbe probe;
    std::unique_ptr<core::SunshineStatusController> controller;
    core::SunshineStatus testHostStatus;
    std::optional<core::HostSharingState> hostSharing;
    HWND mainWindow = nullptr;
    std::function<void()> onStateChanged;
    std::function<void()> onStatusChanged;
    std::function<void()> onSessionChanged;

    AppContext();
    bool saveState() const;
    void notifyStateChanged() const;
    void notifyStatusChanged() const;
    void notifySessionChanged() const;
    void refreshHostStatus();
    core::SunshineStatus currentHostStatus() const;
    std::wstring clientExecutable() const;
    std::wstring defaultSharedFolder() const;
    std::wstring defaultHostSpoolFolder() const;
};

// Standard BUTTON + BS_OWNERDRAW helpers (real BUTTON role & text for screen readers).
void moveControl(HWND control, const RECT& rect);
void showControl(HWND control, bool visible);
HWND createButton(HWND parent,
                  int id,
                  const std::wstring& text,
                  ButtonKind kind,
                  bool checkable = false,
                  SurfaceBg surface = SurfaceBg::Panel);
void setButtonChecked(HWND button, bool checked);
bool isButtonChecked(HWND button);
void setButtonText(HWND button, const std::wstring& text);
void setButtonKind(HWND button, ButtonKind kind);
void setButtonSurface(HWND button, SurfaceBg surface);
int measureButtonWidth(HWND button, UINT dpi, int minLogicalWidth = 0);
bool measureButtonTextFit(HWND button, UINT dpi, core::UiTextFitCheck& out);
void drawOwnerButton(const DRAWITEMSTRUCT& dis, UINT dpi);

HWND createEdit(HWND parent, int id, HFONT font, const std::wstring& text = {});
void applyEditThemeAndFont(HWND edit, HFONT font, bool dark);
std::wstring getEditText(HWND edit);
void setEditText(HWND edit, const std::wstring& text);
bool parseLongText(const std::wstring& text, long& out);
std::wstring trimWideText(const std::wstring& text);

std::wstring pickFileDialog(HWND owner, const wchar_t* title, const wchar_t* filter);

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
    void notifySessionChanged();
    void notifyThemeChanged();
    void notifyDpiChanged();
    virtual bool isRecordingShortcut() const { return false; }
    virtual bool handleShortcutKeyDown(WPARAM, LPARAM) { return false; }
    virtual void selectSubTabForTest(int) {}
    virtual int subTabCountForTest() const { return 1; }
    virtual std::wstring subTabNameForTest(int) const { return {}; }
    LRESULT handleMessage(UINT msg, WPARAM wp, LPARAM lp);

protected:
    virtual void onCreate() = 0;
    virtual void onPaint(HDC dc, const RECT& client) = 0;
    virtual void onLayout(const RECT& client) = 0;
    virtual bool onCommand(int id, int notifyCode, HWND control) = 0;
    virtual void onActivated() {}
    virtual void onStatusUpdated() {}
    virtual void onStateChanged() {}
    virtual void onSessionChanged() {}
    virtual void onThemeChanged() {}
    virtual void onDpiChanged() {}

    AppContext& app_;
    HWND hwnd_ = nullptr;
};

std::unique_ptr<View> createComputersView(AppContext& app);
std::unique_ptr<View> createThisPcView(AppContext& app);
std::unique_ptr<View> createSettingsView(AppContext& app);

struct UiTestCallbacks {
    HWND mainHwnd = nullptr;
    std::vector<HWND> navButtons;
    std::function<int()> activeViewIndex;
    std::function<View*()> activeView;
    std::function<void(bool dark, UINT dpi, int w, int h)> applyThemeAndScale;
};

int executeUiTestSuite(const UiTestCallbacks& cb, const std::wstring& outputDir);

}  // namespace seconddesk::win32
