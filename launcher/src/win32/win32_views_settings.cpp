#include "win32/win32_ui_internal.h"

#include <shellapi.h>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <vector>

namespace seconddesk::win32 {
namespace {

enum SettingsSubTab {
    kTabShortcuts = 0,
    kTabQuality = 1,
    kTabFolder = 2,
    kTabAbout = 3,
    kTabCount = 4,
};

bool isModifierVk(WPARAM vk) {
    return vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_CONTROL || vk == VK_LCONTROL ||
           vk == VK_RCONTROL || vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU || vk == VK_LWIN ||
           vk == VK_RWIN;
}

class SettingsView final : public View {
public:
    explicit SettingsView(AppContext& app) : View(app) {}

    bool isRecordingShortcut() const override { return recordingAction_.has_value(); }
    bool handleShortcutKeyDown(WPARAM vk, LPARAM lp) override;
    void selectSubTabForTest(int index) override;
    int subTabCountForTest() const override { return kTabCount; }
    std::wstring subTabNameForTest(int index) const override;

protected:
    void onCreate() override;
    void onPaint(HDC dc, const RECT& client) override;
    void onLayout(const RECT& client) override;
    bool onCommand(int id, int notifyCode, HWND control) override;
    void onActivated() override;
    void onStateChanged() override;
    void onThemeChanged() override;
    void onDpiChanged() override;

private:
    struct Layout {
        RECT heading;
        std::array<RECT, kTabCount> tabs;

        // Shortcuts tab
        RECT presetLabel;
        RECT presetSimple;
        RECT presetClassic;
        RECT presetAlt;
        std::array<RECT, core::kHotkeyActionCount> hotkeyLabel;
        std::array<RECT, core::kHotkeyActionCount> hotkeyBtn;
        std::array<RECT, core::kHotkeyActionCount> hotkeyClear;
        RECT hotkeyBanner;

        // Quality tab
        RECT qualWork;
        RECT qualGame;
        RECT qualCustom;
        RECT qualCard;
        RECT widthEdit;
        RECT heightEdit;
        RECT fpsEdit;
        RECT bitrateEdit;
        std::array<RECT, 6> qualFlags;
        RECT qualSave;
        RECT qualReset;
        RECT qualBanner;

        // Shared folder tab
        RECT folderCard;
        RECT folderEdit;
        RECT folderBrowse;
        RECT folderOpen;
        RECT folderHelpCard;

        // About tab
        RECT aboutCard;
        RECT openLicense;
        RECT openCredits;
        RECT openDrivers;
        RECT openCurtain;
        RECT advancedCard;
        RECT clientEdit;
        RECT clientBrowse;
    };

    Layout computeLayout(const RECT& client) const;
    void selectSubTab(int index);
    void syncAllControls();
    void loadActiveProfileIntoFields();
    void saveQualityFields();
    void openLocalFile(const std::wstring& path, const std::wstring& label);

    int activeTab_ = kTabShortcuts;
    std::optional<core::HotkeyAction> recordingAction_;
    std::wstring recordingPreview_;
    std::wstring hotkeyStatus_;
    bool hotkeyStatusIsError_ = false;
    std::wstring qualityStatus_;
    bool qualityStatusIsError_ = false;
    std::wstring folderStatus_;
    bool folderStatusIsError_ = false;
    std::wstring aboutStatus_;
    bool aboutStatusIsError_ = false;

    std::array<HWND, kTabCount> tabBtns_{};

    // Shortcuts controls
    HWND presetSimpleBtn_ = nullptr;
    HWND presetClassicBtn_ = nullptr;
    HWND presetAltBtn_ = nullptr;
    std::array<HWND, core::kHotkeyActionCount> hotkeyBtns_{};
    std::array<HWND, core::kHotkeyActionCount> hotkeyClearBtns_{};

    // Quality controls
    HWND qualWorkBtn_ = nullptr;
    HWND qualGameBtn_ = nullptr;
    HWND qualCustomBtn_ = nullptr;
    HWND widthEdit_ = nullptr;
    HWND heightEdit_ = nullptr;
    HWND fpsEdit_ = nullptr;
    HWND bitrateEdit_ = nullptr;
    std::array<HWND, 6> qualFlagBtns_{};
    HWND qualSaveBtn_ = nullptr;
    HWND qualResetBtn_ = nullptr;

    // Shared folder controls
    HWND folderEdit_ = nullptr;
    HWND folderBrowseBtn_ = nullptr;
    HWND folderOpenBtn_ = nullptr;

    // About & advanced controls
    HWND openLicenseBtn_ = nullptr;
    HWND openCreditsBtn_ = nullptr;
    HWND openDriversBtn_ = nullptr;
    HWND openCurtainBtn_ = nullptr;
    HWND clientEdit_ = nullptr;
    HWND clientBrowseBtn_ = nullptr;
};

SettingsView::Layout SettingsView::computeLayout(const RECT& client) const {
    const UINT dpi = app_.dpi;
    auto S = [dpi](int v) { return scale(v, dpi); };
    const int pad = S(24);
    const int right = std::max(pad + S(680), static_cast<int>(client.right) - pad);

    Layout l{};
    l.heading = RECT{pad, S(14), right, S(42)};

    const int tabY = S(54);
    const int tabH = S(32);
    int tx = pad;
    for (int i = 0; i < kTabCount; ++i) {
        const int tw = measureButtonWidth(tabBtns_[static_cast<std::size_t>(i)], dpi, 84);
        l.tabs[static_cast<std::size_t>(i)] = RECT{tx, tabY, tx + tw, tabY + tabH};
        tx += tw + S(8);
    }

    // Sub-tab 0: Shortcuts
    const int presetY = S(100);
    const int presetSimpleW = measureButtonWidth(presetSimpleBtn_, dpi, 132);
    const int presetClassicW = measureButtonWidth(presetClassicBtn_, dpi, 162);
    const int presetAltW = measureButtonWidth(presetAltBtn_, dpi, 96);
    l.presetLabel = RECT{pad, presetY, pad + S(56), presetY + S(32)};
    l.presetSimple = RECT{l.presetLabel.right + S(8), presetY, l.presetLabel.right + S(8) + presetSimpleW,
                          presetY + S(32)};
    l.presetClassic = RECT{l.presetSimple.right + S(8), presetY, l.presetSimple.right + S(8) + presetClassicW,
                           presetY + S(32)};
    l.presetAlt = RECT{l.presetClassic.right + S(8), presetY, l.presetClassic.right + S(8) + presetAltW,
                       presetY + S(32)};

    const int colGap = S(16);
    const int colW = (right - pad - colGap) / 2;
    const int gridTop = S(146);
    const int rowH = S(54);
    const int rowGap = S(6);

    int clearW = S(54);
    int keyBtnW = S(116);
    for (std::size_t i = 0; i < core::kHotkeyActionCount; ++i) {
        clearW = std::max(clearW, measureButtonWidth(hotkeyClearBtns_[i], dpi, 52));
        keyBtnW = std::max(keyBtnW, measureButtonWidth(hotkeyBtns_[i], dpi, 114));
    }
    keyBtnW = std::min(keyBtnW, S(156));

    for (std::size_t i = 0; i < core::kHotkeyActionCount; ++i) {
        const int col = static_cast<int>(i / 6);
        const int row = static_cast<int>(i % 6);
        const int cx = pad + col * (colW + colGap);
        const int cy = gridTop + row * (rowH + rowGap);
        const int btnTop = cy + S(10);
        const int btnBottom = btnTop + S(34);
        const int clearLeft = cx + colW - clearW - S(8);
        const int keyLeft = clearLeft - S(6) - keyBtnW;

        l.hotkeyLabel[i] = RECT{cx + S(10), cy + S(4), keyLeft - S(8), cy + rowH - S(4)};
        l.hotkeyBtn[i] = RECT{keyLeft, btnTop, keyLeft + keyBtnW, btnBottom};
        l.hotkeyClear[i] = RECT{clearLeft, btnTop, clearLeft + clearW, btnBottom};
    }
    l.hotkeyBanner = RECT{pad, gridTop + 6 * (rowH + rowGap) + S(10), right, S(616)};

    // Sub-tab 1: Quality
    const int qTop = S(100);
    const int qualWorkW = measureButtonWidth(qualWorkBtn_, dpi, 76);
    const int qualGameW = measureButtonWidth(qualGameBtn_, dpi, 76);
    const int qualCustomW = measureButtonWidth(qualCustomBtn_, dpi, 84);
    l.qualWork = RECT{pad, qTop, pad + qualWorkW, qTop + S(32)};
    l.qualGame = RECT{l.qualWork.right + S(8), qTop, l.qualWork.right + S(8) + qualGameW, qTop + S(32)};
    l.qualCustom = RECT{l.qualGame.right + S(8), qTop, l.qualGame.right + S(8) + qualCustomW, qTop + S(32)};

    l.qualCard = RECT{pad, S(144), right, S(506)};
    const int qx = l.qualCard.left + S(18);
    const int fieldW = S(210);
    const int fieldCol2 = qx + fieldW + S(44);
    l.widthEdit = RECT{qx, S(184), qx + fieldW, S(214)};
    l.heightEdit = RECT{fieldCol2, S(184), fieldCol2 + fieldW, S(214)};
    l.fpsEdit = RECT{qx, S(248), qx + fieldW, S(278)};
    l.bitrateEdit = RECT{fieldCol2, S(248), fieldCol2 + fieldW, S(278)};

    const int flagW = (l.qualCard.right - l.qualCard.left - S(52)) / 2;
    const int flagTop = S(304);
    const int flagH = S(34);
    const int flagGapY = S(8);
    for (int i = 0; i < 6; ++i) {
        const int col = i % 2;
        const int row = i / 2;
        const int fx = qx + col * (flagW + S(16));
        const int fy = flagTop + row * (flagH + flagGapY);
        l.qualFlags[static_cast<std::size_t>(i)] = RECT{fx, fy, fx + flagW, fy + flagH};
    }

    const int qualSaveW = measureButtonWidth(qualSaveBtn_, dpi, 128);
    const int qualResetW = measureButtonWidth(qualResetBtn_, dpi, 128);
    l.qualSave = RECT{qx, S(454), qx + qualSaveW, S(488)};
    l.qualReset = RECT{l.qualSave.right + S(10), S(454), l.qualSave.right + S(10) + qualResetW, S(488)};
    l.qualBanner = RECT{pad, S(520), right, S(580)};

    // Sub-tab 2: Shared folder
    l.folderCard = RECT{pad, S(102), right, S(220)};
    const int folderOpenW = measureButtonWidth(folderOpenBtn_, dpi, 112);
    const int folderBrowseW = measureButtonWidth(folderBrowseBtn_, dpi, 130);
    l.folderOpen = RECT{right - S(16) - folderOpenW, S(162), right - S(16), S(194)};
    l.folderBrowse = RECT{l.folderOpen.left - S(10) - folderBrowseW, S(162), l.folderOpen.left - S(10), S(194)};
    l.folderEdit = RECT{pad + S(16), S(162), l.folderBrowse.left - S(10), S(194)};
    l.folderHelpCard = RECT{pad, S(236), right, S(464)};

    // Sub-tab 3: About & Licenses
    l.aboutCard = RECT{pad, S(102), right, S(314)};
    const int abY = S(264);
    const int licW = measureButtonWidth(openLicenseBtn_, dpi, 124);
    const int credW = measureButtonWidth(openCreditsBtn_, dpi, 124);
    const int drvW = measureButtonWidth(openDriversBtn_, dpi, 144);
    const int curtW = measureButtonWidth(openCurtainBtn_, dpi, 144);
    l.openLicense = RECT{pad + S(16), abY, pad + S(16) + licW, abY + S(34)};
    l.openCredits = RECT{l.openLicense.right + S(10), abY, l.openLicense.right + S(10) + credW, abY + S(34)};
    l.openDrivers = RECT{l.openCredits.right + S(10), abY, l.openCredits.right + S(10) + drvW, abY + S(34)};
    l.openCurtain = RECT{l.openDrivers.right + S(10), abY, l.openDrivers.right + S(10) + curtW, abY + S(34)};

    l.advancedCard = RECT{pad, S(330), right, S(486)};
    const int browseW = measureButtonWidth(clientBrowseBtn_, dpi, 108);
    l.clientBrowse = RECT{right - S(16) - browseW, S(416), right - S(16), S(448)};
    l.clientEdit = RECT{pad + S(16), S(416), l.clientBrowse.left - S(10), S(448)};

    return l;
}

void SettingsView::onCreate() {
    tabBtns_[kTabShortcuts] =
        createButton(hwnd_, kIdSetTabShortcuts, L"Shortcuts", ButtonKind::Pill, true, SurfaceBg::Page);
    tabBtns_[kTabQuality] =
        createButton(hwnd_, kIdSetTabQuality, L"Quality", ButtonKind::Pill, true, SurfaceBg::Page);
    tabBtns_[kTabFolder] =
        createButton(hwnd_, kIdSetTabFolder, L"Shared folder", ButtonKind::Pill, true, SurfaceBg::Page);
    tabBtns_[kTabAbout] =
        createButton(hwnd_, kIdSetTabAbout, L"About & Licenses", ButtonKind::Pill, true, SurfaceBg::Page);

    presetSimpleBtn_ =
        createButton(hwnd_, kIdSetPresetSimple, L"Simple (Ctrl+Alt)", ButtonKind::Pill, true, SurfaceBg::Page);
    presetClassicBtn_ =
        createButton(hwnd_, kIdSetPresetClassic, L"Classic (Ctrl+Alt+Shift)", ButtonKind::Pill, true, SurfaceBg::Page);
    presetAltBtn_ =
        createButton(hwnd_, kIdSetPresetAlt, L"Single key (Alt)", ButtonKind::Pill, true, SurfaceBg::Page);

    for (std::size_t i = 0; i < core::kHotkeyActionCount; ++i) {
        hotkeyBtns_[i] = createButton(hwnd_, kIdSetHotkeyBtnBase + static_cast<int>(i), L"Off",
                                      ButtonKind::KeyRecord, false, SurfaceBg::Panel);
        hotkeyClearBtns_[i] = createButton(hwnd_, kIdSetHotkeyClearBase + static_cast<int>(i), L"Clear",
                                           ButtonKind::Ghost, false, SurfaceBg::Panel);
    }

    qualWorkBtn_ = createButton(hwnd_, kIdSetQualWork, L"Work", ButtonKind::Pill, true, SurfaceBg::Page);
    qualGameBtn_ = createButton(hwnd_, kIdSetQualGame, L"Game", ButtonKind::Pill, true, SurfaceBg::Page);
    qualCustomBtn_ = createButton(hwnd_, kIdSetQualCustom, L"Custom", ButtonKind::Pill, true, SurfaceBg::Page);

    HFONT bodyFont = app_.fonts.get(FontRole::Body);
    widthEdit_ = createEdit(hwnd_, kIdSetWidthEdit, bodyFont);
    heightEdit_ = createEdit(hwnd_, kIdSetHeightEdit, bodyFont);
    fpsEdit_ = createEdit(hwnd_, kIdSetFpsEdit, bodyFont);
    bitrateEdit_ = createEdit(hwnd_, kIdSetBitrateEdit, bodyFont);

    static const wchar_t* kFlagLabels[6] = {
        L"Sharp text (4:4:4 color)",
        L"HDR video",
        L"V-Sync (prevents screen tearing)",
        L"Frame pacing (smooths micro-stutter)",
        L"Share clipboard",
        L"Game optimizations",
    };
    static const int kFlagIds[6] = {
        kIdSetFlagYuv444, kIdSetFlagHdr, kIdSetFlagVsync,
        kIdSetFlagPacing, kIdSetFlagClipboard, kIdSetFlagGameOpts,
    };
    for (int i = 0; i < 6; ++i) {
        qualFlagBtns_[static_cast<std::size_t>(i)] =
            createButton(hwnd_, kFlagIds[i], kFlagLabels[i], ButtonKind::Checkbox, true);
    }
    qualSaveBtn_ = createButton(hwnd_, kIdSetQualSave, L"Save quality", ButtonKind::Primary);
    qualResetBtn_ = createButton(hwnd_, kIdSetQualReset, L"Reset defaults", ButtonKind::Secondary);

    folderEdit_ = createEdit(hwnd_, kIdSetFolderEdit, bodyFont);
    folderBrowseBtn_ = createButton(hwnd_, kIdSetFolderBrowse, L"Choose folder...", ButtonKind::Primary);
    folderOpenBtn_ = createButton(hwnd_, kIdSetFolderOpen, L"Open folder", ButtonKind::Secondary);

    openLicenseBtn_ = createButton(hwnd_, kIdSetOpenLicense, L"Open License", ButtonKind::Secondary);
    openCreditsBtn_ = createButton(hwnd_, kIdSetOpenCredits, L"Open Credits", ButtonKind::Secondary);
    openDriversBtn_ = createButton(hwnd_, kIdSetOpenDrivers, L"Optional drivers...", ButtonKind::Secondary);
    openCurtainBtn_ = createButton(hwnd_, kIdSetOpenCurtain, L"Privacy curtain...", ButtonKind::Secondary);
    clientEdit_ = createEdit(hwnd_, kIdSetClientEdit, bodyFont);
    clientBrowseBtn_ = createButton(hwnd_, kIdSetClientBrowse, L"Browse...", ButtonKind::Secondary);

    hotkeyStatus_ = L"Click any shortcut, then press the keys you want. Press Esc to cancel.";
    loadActiveProfileIntoFields();
    syncAllControls();
}

void SettingsView::selectSubTab(int index) {
    if (index < 0 || index >= kTabCount) {
        return;
    }
    recordingAction_.reset();
    recordingPreview_.clear();
    activeTab_ = index;
    syncAllControls();
    relayout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsView::selectSubTabForTest(int index) {
    selectSubTab(index);
}

std::wstring SettingsView::subTabNameForTest(int index) const {
    switch (index) {
        case kTabShortcuts: return L"shortcuts";
        case kTabQuality: return L"quality";
        case kTabFolder: return L"folder";
        case kTabAbout: return L"about";
        default: return L"tab";
    }
}

void SettingsView::loadActiveProfileIntoFields() {
    const core::StreamProfile* profile = app_.state.config.profiles.activeProfile();
    if (profile == nullptr) {
        return;
    }
    setEditText(widthEdit_, std::to_wstring(profile->width));
    setEditText(heightEdit_, std::to_wstring(profile->height));
    setEditText(fpsEdit_, std::to_wstring(profile->fps));
    setEditText(bitrateEdit_, std::to_wstring(profile->bitrateKbps));
    setButtonChecked(qualFlagBtns_[0], profile->enableYuv444);
    setButtonChecked(qualFlagBtns_[1], profile->enableHdr);
    setButtonChecked(qualFlagBtns_[2], profile->enableVsync);
    setButtonChecked(qualFlagBtns_[3], profile->framePacing);
    setButtonChecked(qualFlagBtns_[4], profile->shareClipboard);
    setButtonChecked(qualFlagBtns_[5], profile->gameOptimizations);
}

void SettingsView::syncAllControls() {
    for (int i = 0; i < kTabCount; ++i) {
        setButtonChecked(tabBtns_[static_cast<std::size_t>(i)], i == activeTab_);
    }

    const bool showShortcuts = activeTab_ == kTabShortcuts;
    const bool showQuality = activeTab_ == kTabQuality;
    const bool showFolder = activeTab_ == kTabFolder;
    const bool showAbout = activeTab_ == kTabAbout;

    // Shortcuts visibility & text
    showControl(presetSimpleBtn_, showShortcuts);
    showControl(presetClassicBtn_, showShortcuts);
    showControl(presetAltBtn_, showShortcuts);
    const std::string& preset = app_.state.config.hotkeys.presetId();
    setButtonChecked(presetSimpleBtn_, preset == "seconddesk-simple");
    setButtonChecked(presetClassicBtn_, preset == "moonlight-legacy");
    setButtonChecked(presetAltBtn_, preset == "seconddesk-alt");

    for (std::size_t i = 0; i < core::kHotkeyActionCount; ++i) {
        const core::HotkeyAction action = static_cast<core::HotkeyAction>(i);
        showControl(hotkeyBtns_[i], showShortcuts);
        showControl(hotkeyClearBtns_[i], showShortcuts);
        const bool recordingThis = recordingAction_.has_value() && *recordingAction_ == action;
        setButtonChecked(hotkeyBtns_[i], recordingThis);
        if (recordingThis) {
            setButtonText(hotkeyBtns_[i], recordingPreview_.empty() ? L"Press keys..." : recordingPreview_);
        } else {
            const auto chord = app_.state.config.hotkeys.chord(action);
            setButtonText(hotkeyBtns_[i], chord.has_value() ? widen(core::formatHotkeyChord(*chord)) : L"Off");
        }
    }

    // Quality visibility
    showControl(qualWorkBtn_, showQuality);
    showControl(qualGameBtn_, showQuality);
    showControl(qualCustomBtn_, showQuality);
    const std::string& activeId = app_.state.config.profiles.activeProfileId();
    setButtonChecked(qualWorkBtn_, activeId == core::kProductivityProfileId);
    setButtonChecked(qualGameBtn_, activeId == core::kGamingProfileId);
    setButtonChecked(qualCustomBtn_,
                     activeId != core::kProductivityProfileId && activeId != core::kGamingProfileId);
    showControl(widthEdit_, showQuality);
    showControl(heightEdit_, showQuality);
    showControl(fpsEdit_, showQuality);
    showControl(bitrateEdit_, showQuality);
    for (HWND flag : qualFlagBtns_) {
        showControl(flag, showQuality);
    }
    showControl(qualSaveBtn_, showQuality);
    showControl(qualResetBtn_, showQuality);

    // Shared folder visibility
    showControl(folderEdit_, showFolder);
    showControl(folderBrowseBtn_, showFolder);
    showControl(folderOpenBtn_, showFolder);
    if (showFolder) {
        std::wstring folder = widen(app_.state.config.sharedFolderPath);
        if (folder.empty()) {
            folder = app_.defaultSharedFolder();
        }
        if (getEditText(folderEdit_) != folder) {
            setEditText(folderEdit_, folder);
        }
    }

    // About visibility
    showControl(openLicenseBtn_, showAbout);
    showControl(openCreditsBtn_, showAbout);
    showControl(openDriversBtn_, showAbout);
    showControl(openCurtainBtn_, showAbout);
    showControl(clientEdit_, showAbout);
    showControl(clientBrowseBtn_, showAbout);
    if (showAbout) {
        std::wstring path = widen(app_.state.config.clientPath);
        if (path.empty()) {
            path = app_.clientExecutable();
        }
        if (getEditText(clientEdit_) != path) {
            setEditText(clientEdit_, path);
        }
    }
}

void SettingsView::onLayout(const RECT& client) {
    syncAllControls();
    const Layout l = computeLayout(client);
    for (int i = 0; i < kTabCount; ++i) {
        moveControl(tabBtns_[static_cast<std::size_t>(i)], l.tabs[static_cast<std::size_t>(i)]);
    }

    moveControl(presetSimpleBtn_, l.presetSimple);
    moveControl(presetClassicBtn_, l.presetClassic);
    moveControl(presetAltBtn_, l.presetAlt);
    for (std::size_t i = 0; i < core::kHotkeyActionCount; ++i) {
        moveControl(hotkeyBtns_[i], l.hotkeyBtn[i]);
        moveControl(hotkeyClearBtns_[i], l.hotkeyClear[i]);
    }

    moveControl(qualWorkBtn_, l.qualWork);
    moveControl(qualGameBtn_, l.qualGame);
    moveControl(qualCustomBtn_, l.qualCustom);
    moveControl(widthEdit_, l.widthEdit);
    moveControl(heightEdit_, l.heightEdit);
    moveControl(fpsEdit_, l.fpsEdit);
    moveControl(bitrateEdit_, l.bitrateEdit);
    for (int i = 0; i < 6; ++i) {
        moveControl(qualFlagBtns_[static_cast<std::size_t>(i)], l.qualFlags[static_cast<std::size_t>(i)]);
    }
    moveControl(qualSaveBtn_, l.qualSave);
    moveControl(qualResetBtn_, l.qualReset);

    moveControl(folderEdit_, l.folderEdit);
    moveControl(folderBrowseBtn_, l.folderBrowse);
    moveControl(folderOpenBtn_, l.folderOpen);

    moveControl(openLicenseBtn_, l.openLicense);
    moveControl(openCreditsBtn_, l.openCredits);
    moveControl(openDriversBtn_, l.openDrivers);
    moveControl(openCurtainBtn_, l.openCurtain);
    moveControl(clientEdit_, l.clientEdit);
    moveControl(clientBrowseBtn_, l.clientBrowse);
}

void SettingsView::onPaint(HDC dc, const RECT& client) {
    const Layout l = computeLayout(client);
    const ThemePalette& pal = activePalette();
    const UINT dpi = app_.dpi;
    auto S = [dpi](int v) { return scale(v, dpi); };

    drawTextLine(dc, L"Settings", l.heading, pal.text, app_.fonts.get(FontRole::Heading),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    if (activeTab_ == kTabShortcuts) {
        drawTextLine(dc, L"Preset", l.presetLabel, pal.textMuted, app_.fonts.get(FontRole::SmallBold),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        for (std::size_t i = 0; i < core::kHotkeyActionCount; ++i) {
            const core::HotkeyAction action = static_cast<core::HotkeyAction>(i);
            const RECT rowBox{l.hotkeyLabel[i].left - S(10), l.hotkeyLabel[i].top - S(4),
                              l.hotkeyClear[i].right + S(8), l.hotkeyLabel[i].bottom + S(4)};
            const bool recordingThis = recordingAction_.has_value() && *recordingAction_ == action;
            fillRoundedRect(dc, rowBox, S(8), pal.panel, recordingThis ? pal.accent : pal.border, 1);
            drawWrappedTextInRect(dc, widen(core::hotkeyActionDisplayName(action)), l.hotkeyLabel[i], pal.text,
                                  app_.fonts.get(FontRole::Small), true);
        }

        const auto conflicts = app_.state.config.hotkeys.findConflicts();
        const bool hasErr = hotkeyStatusIsError_ || !conflicts.empty();
        fillRoundedRect(dc, l.hotkeyBanner, S(8), hasErr ? pal.dangerSoft : pal.panel,
                        hasErr ? pal.danger : pal.border, 1);
        std::wstring msg = hotkeyStatus_;
        if (!conflicts.empty() && !hotkeyStatusIsError_) {
            msg = L"Shortcut conflict: '" + widen(core::hotkeyActionDisplayName(conflicts[0].first)) +
                  L"' and '" + widen(core::hotkeyActionDisplayName(conflicts[0].second)) +
                  L"' use the same keys.";
        }
        drawTextLine(dc, msg,
                     RECT{l.hotkeyBanner.left + S(14), l.hotkeyBanner.top + S(6),
                          l.hotkeyBanner.right - S(14), l.hotkeyBanner.bottom - S(6)},
                     hasErr ? pal.danger : pal.textMuted, app_.fonts.get(FontRole::Body),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else if (activeTab_ == kTabQuality) {
        fillRoundedRect(dc, l.qualCard, S(10), pal.panel, pal.border, 1);
        drawTextLine(dc, L"Width (pixels)",
                     RECT{l.widthEdit.left, l.widthEdit.top - S(24), l.widthEdit.right, l.widthEdit.top - S(2)},
                     pal.textMuted, app_.fonts.get(FontRole::SmallBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        drawTextLine(dc, L"Height (pixels)",
                     RECT{l.heightEdit.left, l.heightEdit.top - S(24), l.heightEdit.right, l.heightEdit.top - S(2)},
                     pal.textMuted, app_.fonts.get(FontRole::SmallBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        drawTextLine(dc, L"Frames per second",
                     RECT{l.fpsEdit.left, l.fpsEdit.top - S(24), l.fpsEdit.right, l.fpsEdit.top - S(2)},
                     pal.textMuted, app_.fonts.get(FontRole::SmallBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        drawTextLine(dc, L"Bitrate (kbps)",
                     RECT{l.bitrateEdit.left, l.bitrateEdit.top - S(24), l.bitrateEdit.right, l.bitrateEdit.top - S(2)},
                     pal.textMuted, app_.fonts.get(FontRole::SmallBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (!qualityStatus_.empty()) {
            fillRoundedRect(dc, l.qualBanner, S(8), qualityStatusIsError_ ? pal.dangerSoft : pal.panel,
                            qualityStatusIsError_ ? pal.danger : pal.success, 1);
            drawTextLine(dc, qualityStatus_,
                         RECT{l.qualBanner.left + S(14), l.qualBanner.top + S(6),
                              l.qualBanner.right - S(14), l.qualBanner.bottom - S(6)},
                         qualityStatusIsError_ ? pal.danger : pal.success, app_.fonts.get(FontRole::Body),
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    } else if (activeTab_ == kTabFolder) {
        fillRoundedRect(dc, l.folderCard, S(10), pal.panel, folderStatusIsError_ ? pal.danger : pal.border, 1);
        drawTextLine(dc, L"Folder on this PC to share with remote computers",
                     RECT{l.folderCard.left + S(16), l.folderCard.top + S(16), l.folderCard.right - S(16),
                          l.folderCard.top + S(40)},
                     pal.text, app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        drawTextLine(dc, L"Files inside this folder's 'share' subfolder are available when Shared folder is on.",
                     RECT{l.folderCard.left + S(16), l.folderCard.top + S(38), l.folderCard.right - S(16),
                          l.folderCard.top + S(58)},
                     pal.textMuted, app_.fonts.get(FontRole::Small),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        fillRoundedRect(dc, l.folderHelpCard, S(10), pal.panel, pal.border, 1);
        drawTextLine(dc, L"How to connect the shared folder on the remote PC",
                     RECT{l.folderHelpCard.left + S(16), l.folderHelpCard.top + S(16),
                          l.folderHelpCard.right - S(16), l.folderHelpCard.top + S(40)},
                     pal.text, app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        const std::wstring helpText =
            L"1. Turn on Shared folder in Computers before clicking Connect.\n"
            L"2. After connecting, click 'Copy connect command'. Clipboard sync carries it to the remote PC.\n"
            L"3. Paste and run that command in a Command Prompt on the remote PC to mount it as drive Z:.\n\n"
            L"Note: Windows requires BasicAuthLevel=2 to mount local HTTP folders. You can enable this "
            L"option safely in the SecondDesk installer on the remote PC (uninstalling restores the old value).";
        drawWrappedTextInRect(dc, helpText,
                              RECT{l.folderHelpCard.left + S(16), l.folderHelpCard.top + S(48),
                                   l.folderHelpCard.right - S(16), l.folderHelpCard.bottom - S(12)},
                              pal.textMuted, app_.fonts.get(FontRole::Body), false);

        if (!folderStatus_.empty()) {
            drawTextLine(dc, folderStatus_,
                         RECT{l.folderCard.left + S(16), l.folderHelpCard.bottom + S(12), l.folderCard.right,
                              l.folderHelpCard.bottom + S(38)},
                         folderStatusIsError_ ? pal.danger : pal.success, app_.fonts.get(FontRole::Body),
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    } else if (activeTab_ == kTabAbout) {
        fillRoundedRect(dc, l.aboutCard, S(10), pal.panel, pal.border, 1);
        const int ax = l.aboutCard.left + S(16);
        const int ar = l.aboutCard.right - S(16);
        drawTextLine(dc, L"SecondDesk 0.2.0", RECT{ax, l.aboutCard.top + S(16), ar, l.aboutCard.top + S(44)},
                     pal.text, app_.fonts.get(FontRole::Heading), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        const std::wstring aboutBody =
            L"SecondDesk is free software under the GNU General Public License v3 (GPLv3).\n"
            L"It packages thin forks of Moonlight (streaming client) and Sunshine (host service), "
            L"and is not affiliated with or endorsed by LizardByte or the Moonlight Game Streaming Project.\n"
            L"Corresponding source: https://github.com/leopck/SecondDesk";
        drawWrappedTextInRect(dc, aboutBody,
                              RECT{ax, l.aboutCard.top + S(52), ar, l.openLicense.top - S(12)},
                              pal.textMuted, app_.fonts.get(FontRole::Body), false);

        fillRoundedRect(dc, l.advancedCard, S(10), pal.panel, aboutStatusIsError_ ? pal.danger : pal.border, 1);
        drawTextLine(dc, L"Advanced",
                     RECT{ax, l.advancedCard.top + S(14), ar, l.advancedCard.top + S(38)},
                     pal.text, app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        drawTextLine(dc, L"Streaming client executable (leave default unless testing a custom build):",
                     RECT{ax, l.advancedCard.top + S(42), ar, l.advancedCard.top + S(64)},
                     pal.textMuted, app_.fonts.get(FontRole::Small),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (!aboutStatus_.empty()) {
            drawTextLine(dc, aboutStatus_,
                         RECT{ax, l.advancedCard.bottom + S(10), ar, l.advancedCard.bottom + S(36)},
                         aboutStatusIsError_ ? pal.danger : pal.success, app_.fonts.get(FontRole::Body),
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }
}

bool SettingsView::handleShortcutKeyDown(WPARAM vk, LPARAM) {
    if (!recordingAction_.has_value()) {
        return false;
    }
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool win = ((GetKeyState(VK_LWIN) & 0x8000) != 0) || ((GetKeyState(VK_RWIN) & 0x8000) != 0);

    if (vk == VK_ESCAPE && !ctrl && !alt && !shift && !win) {
        recordingAction_.reset();
        recordingPreview_.clear();
        hotkeyStatus_ = L"Shortcut recording cancelled.";
        hotkeyStatusIsError_ = false;
        syncAllControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }

    core::RecordedKeyInput input;
    input.ctrl = ctrl;
    input.alt = alt;
    input.shift = shift;
    input.win = win;
    if (!isModifierVk(vk)) {
        input.keyName = core::virtualKeyToHotkeyName(static_cast<std::uint32_t>(vk));
        if (input.keyName.empty()) {
            hotkeyStatus_ = L"That key cannot be used as a shortcut. Try a letter, number, or F1-F24.";
            hotkeyStatusIsError_ = true;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return true;
        }
    }

    const core::HotkeyRecordResult res =
        core::evaluateRecordedKey(app_.state.config.hotkeys, *recordingAction_, input);
    if (!res.complete) {
        recordingPreview_ = widen(res.formatted);
        hotkeyStatus_ = widen(res.message);
        hotkeyStatusIsError_ = false;
        syncAllControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }

    if (!res.valid) {
        hotkeyStatus_ = widen(res.message);
        hotkeyStatusIsError_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }

    if (res.conflict) {
        hotkeyStatus_ = widen(res.message);
        hotkeyStatusIsError_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }

    std::string err;
    if (app_.state.config.hotkeys.setChord(*recordingAction_, res.formatted, &err)) {
        hotkeyStatus_ = L"Saved " + widen(res.formatted) + L" for '" +
                        widen(core::hotkeyActionDisplayName(*recordingAction_)) + L"'.";
        hotkeyStatusIsError_ = false;
        recordingAction_.reset();
        recordingPreview_.clear();
        app_.saveState();
        syncAllControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else {
        hotkeyStatus_ = widen(err);
        hotkeyStatusIsError_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    return true;
}

void SettingsView::saveQualityFields() {
    const core::StreamProfile* active = app_.state.config.profiles.activeProfile();
    if (active == nullptr) {
        return;
    }
    long w = 0;
    long h = 0;
    long fps = 0;
    long bitrate = 0;
    if (!parseLongText(getEditText(widthEdit_), w) || !parseLongText(getEditText(heightEdit_), h) ||
        !parseLongText(getEditText(fpsEdit_), fps) || !parseLongText(getEditText(bitrateEdit_), bitrate)) {
        qualityStatus_ = L"Enter whole numbers for width, height, frames per second, and bitrate.";
        qualityStatusIsError_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    core::StreamProfile updated = *active;
    updated.width = static_cast<int>(w);
    updated.height = static_cast<int>(h);
    updated.fps = static_cast<int>(fps);
    updated.bitrateKbps = static_cast<int>(bitrate);
    updated.enableYuv444 = isButtonChecked(qualFlagBtns_[0]);
    updated.enableHdr = isButtonChecked(qualFlagBtns_[1]);
    updated.enableVsync = isButtonChecked(qualFlagBtns_[2]);
    updated.framePacing = isButtonChecked(qualFlagBtns_[3]);
    updated.shareClipboard = isButtonChecked(qualFlagBtns_[4]);
    updated.gameOptimizations = isButtonChecked(qualFlagBtns_[5]);

    std::string err;
    if (!app_.state.config.profiles.addOrUpdate(updated, &err)) {
        qualityStatus_ = L"Could not save quality: " + widen(err);
        qualityStatusIsError_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    app_.saveState();
    qualityStatus_ = L"Quality settings saved.";
    qualityStatusIsError_ = false;
    app_.notifyStateChanged();
}

void SettingsView::openLocalFile(const std::wstring& path, const std::wstring& label) {
    if (app_.uiTestMode) {
        return;
    }
    if (!fileExists(path) && !directoryExists(path)) {
        aboutStatus_ = label + L" was not found at " + path;
        aboutStatusIsError_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const HINSTANCE res = ShellExecuteW(hwnd_, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(res) <= 32) {
        aboutStatus_ = L"Could not open " + label + L".";
        aboutStatusIsError_ = true;
    } else {
        aboutStatus_.clear();
        aboutStatusIsError_ = false;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool SettingsView::onCommand(int id, int notifyCode, HWND) {
    if (notifyCode != BN_CLICKED) {
        return false;
    }
    if (id >= kIdSetTabShortcuts && id <= kIdSetTabAbout) {
        selectSubTab(id - kIdSetTabShortcuts);
        return true;
    }
    if (id == kIdSetPresetSimple || id == kIdSetPresetClassic || id == kIdSetPresetAlt) {
        const char* presetId = id == kIdSetPresetSimple   ? "seconddesk-simple"
                               : id == kIdSetPresetClassic ? "moonlight-legacy"
                                                           : "seconddesk-alt";
        recordingAction_.reset();
        recordingPreview_.clear();
        app_.state.config.hotkeys.loadPreset(presetId, nullptr);
        app_.saveState();
        hotkeyStatus_ = L"Preset applied.";
        hotkeyStatusIsError_ = false;
        syncAllControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id >= kIdSetHotkeyBtnBase && id < kIdSetHotkeyBtnBase + static_cast<int>(core::kHotkeyActionCount)) {
        const auto action = static_cast<core::HotkeyAction>(id - kIdSetHotkeyBtnBase);
        if (recordingAction_.has_value() && *recordingAction_ == action) {
            recordingAction_.reset();
            recordingPreview_.clear();
            hotkeyStatus_ = L"Shortcut recording cancelled.";
        } else {
            recordingAction_ = action;
            recordingPreview_.clear();
            hotkeyStatus_ = L"Press the keys for '" + widen(core::hotkeyActionDisplayName(action)) +
                            L"', or Esc to cancel.";
        }
        hotkeyStatusIsError_ = false;
        syncAllControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id >= kIdSetHotkeyClearBase && id < kIdSetHotkeyClearBase + static_cast<int>(core::kHotkeyActionCount)) {
        const auto action = static_cast<core::HotkeyAction>(id - kIdSetHotkeyClearBase);
        recordingAction_.reset();
        recordingPreview_.clear();
        app_.state.config.hotkeys.clearChord(action);
        app_.saveState();
        hotkeyStatus_ = L"Disabled shortcut for '" + widen(core::hotkeyActionDisplayName(action)) + L"'.";
        hotkeyStatusIsError_ = false;
        syncAllControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id == kIdSetQualWork || id == kIdSetQualGame || id == kIdSetQualCustom) {
        const char* targetId = id == kIdSetQualWork ? core::kProductivityProfileId
                               : id == kIdSetQualGame ? core::kGamingProfileId
                                                      : core::kCustomProfileId;
        auto& profiles = app_.state.config.profiles;
        if (id == kIdSetQualCustom && profiles.find(core::kCustomProfileId) == nullptr) {
            const core::StreamProfile* base = profiles.activeProfile();
            core::StreamProfile custom = base != nullptr ? *base : core::ProfileManager::defaultProfiles().front();
            custom.id = core::kCustomProfileId;
            custom.name = "Custom";
            custom.description = "Your custom quality settings.";
            profiles.addOrUpdate(custom, nullptr);
        }
        profiles.setActiveProfile(targetId);
        app_.saveState();
        loadActiveProfileIntoFields();
        qualityStatus_.clear();
        app_.notifyStateChanged();
        return true;
    }
    if (id >= kIdSetFlagYuv444 && id <= kIdSetFlagGameOpts) {
        const std::size_t idx = static_cast<std::size_t>(id - kIdSetFlagYuv444);
        setButtonChecked(qualFlagBtns_[idx], !isButtonChecked(qualFlagBtns_[idx]));
        return true;
    }
    if (id == kIdSetQualSave) {
        saveQualityFields();
        return true;
    }
    if (id == kIdSetQualReset) {
        app_.state.config.profiles.resetToDefaults();
        app_.saveState();
        loadActiveProfileIntoFields();
        qualityStatus_ = L"Quality settings reset to defaults.";
        qualityStatusIsError_ = false;
        app_.notifyStateChanged();
        return true;
    }
    if (id == kIdSetFolderBrowse) {
        if (app_.uiTestMode) {
            return true;
        }
        std::wstring current = getEditText(folderEdit_);
        if (current.empty()) {
            current = app_.defaultSharedFolder();
        }
        const std::wstring chosen = pickFolderDialog(hwnd_, L"Choose shared folder", current);
        if (!chosen.empty()) {
            app_.state.config.sharedFolderPath = narrow(chosen);
            setEditText(folderEdit_, chosen);
            app_.saveState();
            folderStatus_ = L"Shared folder updated.";
            folderStatusIsError_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return true;
    }
    if (id == kIdSetFolderOpen) {
        if (app_.uiTestMode) {
            return true;
        }
        std::wstring folder = trimWideText(getEditText(folderEdit_));
        if (folder.empty()) {
            folder = app_.defaultSharedFolder();
        }
        ensureDirectory(folder);
        const HINSTANCE res = ShellExecuteW(hwnd_, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(res) <= 32) {
            folderStatus_ = L"Could not open that folder.";
            folderStatusIsError_ = true;
        } else {
            folderStatus_.clear();
            folderStatusIsError_ = false;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id == kIdSetOpenLicense) {
        openLocalFile(joinPath(app_.state.licensesDir, L"LICENSE"), L"LICENSE");
        return true;
    }
    if (id == kIdSetOpenCredits) {
        openLocalFile(joinPath(app_.state.licensesDir, L"CREDITS.md"), L"CREDITS.md");
        return true;
    }
    if (id == kIdSetOpenDrivers) {
        if (app_.uiTestMode) {
            return true;
        }
        const std::wstring exe = joinPath(app_.state.toolsDir, L"SecondDeskDriverManager.exe");
        const std::wstring args = L"--mere-aggregate --role " +
                                  widen(core::installRoleToString(app_.state.role));
        std::wstring err;
        if (!launchProcess(exe, args, app_.state.toolsDir, err)) {
            aboutStatus_ = L"Could not open optional driver tool: " + err;
            aboutStatusIsError_ = true;
        } else {
            aboutStatus_.clear();
            aboutStatusIsError_ = false;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id == kIdSetOpenCurtain) {
        if (app_.uiTestMode) {
            return true;
        }
        const std::wstring exe = joinPath(app_.state.toolsDir, L"SecondDeskCurtain.exe");
        std::wstring err;
        if (!launchProcess(exe, L"", app_.state.toolsDir, err)) {
            aboutStatus_ = L"Could not start privacy curtain: " + err;
            aboutStatusIsError_ = true;
        } else {
            aboutStatus_.clear();
            aboutStatusIsError_ = false;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id == kIdSetClientBrowse) {
        if (app_.uiTestMode) {
            return true;
        }
        const std::wstring chosen =
            pickFileDialog(hwnd_, L"Select streaming client", L"Programs (*.exe)\0*.exe\0All files (*.*)\0*.*\0");
        if (!chosen.empty()) {
            app_.state.config.clientPath = narrow(chosen);
            setEditText(clientEdit_, chosen);
            app_.saveState();
            aboutStatus_ = L"Client path saved.";
            aboutStatusIsError_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return true;
    }
    return false;
}

void SettingsView::onActivated() {
    loadActiveProfileIntoFields();
    syncAllControls();
}

void SettingsView::onStateChanged() {
    loadActiveProfileIntoFields();
    syncAllControls();
}

void SettingsView::onThemeChanged() {
    const bool dark = isDarkTheme();
    HFONT body = app_.fonts.get(FontRole::Body);
    applyEditThemeAndFont(widthEdit_, body, dark);
    applyEditThemeAndFont(heightEdit_, body, dark);
    applyEditThemeAndFont(fpsEdit_, body, dark);
    applyEditThemeAndFont(bitrateEdit_, body, dark);
    applyEditThemeAndFont(folderEdit_, body, dark);
    applyEditThemeAndFont(clientEdit_, body, dark);
}

void SettingsView::onDpiChanged() {
    onThemeChanged();
}

}  // namespace

std::unique_ptr<View> createSettingsView(AppContext& app) {
    return std::make_unique<SettingsView>(app);
}

}  // namespace seconddesk::win32
