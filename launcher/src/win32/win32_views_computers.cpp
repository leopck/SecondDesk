#include "win32/win32_ui_internal.h"

#include <algorithm>
#include <array>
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

std::string generateRandomHexToken(std::size_t numBytes) {
    std::vector<std::uint8_t> bytes(numBytes, 0);
    if (!generateRandomBytes(bytes.data(), bytes.size())) {
        // Fallback entropy only if BCrypt fails unexpectedly.
        const ULONGLONG ticks = GetTickCount64();
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            bytes[i] = static_cast<std::uint8_t>((ticks >> ((i % 8U) * 8U)) ^ (i * 73U + 19U));
        }
    }
    return core::formatHexToken(bytes.data(), bytes.size());
}

std::string generateRandomPin() {
    std::uint32_t value = 0;
    if (!generateRandomBytes(reinterpret_cast<std::uint8_t*>(&value), sizeof(value))) {
        value = static_cast<std::uint32_t>(GetTickCount64());
    }
    return core::formatPairingPin(value);
}

enum class InlineFormMode {
    None,
    Add,
    Rename,
};

struct CardButtons {
    HWND connectBtn = nullptr;
    HWND pairBtn = nullptr;
    HWND renameBtn = nullptr;
    HWND removeBtn = nullptr;
};

class ComputersView final : public View {
public:
    explicit ComputersView(AppContext& app) : View(app) {}

protected:
    void onCreate() override;
    void onPaint(HDC dc, const RECT& client) override;
    void onLayout(const RECT& client) override;
    bool onCommand(int id, int notifyCode, HWND control) override;
    void onActivated() override;
    void onStateChanged() override;
    void onSessionChanged() override;
    void onThemeChanged() override;
    void onDpiChanged() override;

private:
    struct Layout {
        RECT heading;
        RECT prevPage;
        RECT nextPage;
        RECT addBtn;
        RECT formPanel;
        RECT nameEdit;
        RECT addrEdit;
        RECT formSave;
        RECT formCancel;
        RECT pairPanel;
        RECT pairCancel;
        int cardsTop = 0;
        int cardsBottom = 0;
        int cardHeight = 0;
        int cardGap = 0;
        int cardSlots = 0;
        int pad = 0;
        int contentRight = 0;
        RECT optionsPanel;
        RECT dispLabel;
        RECT dispSep;
        RECT dispComb;
        RECT dispOne;
        RECT qualLabel;
        RECT qualWork;
        RECT qualGame;
        RECT qualCustom;
        RECT qualSummary;
        RECT svcLabel;
        RECT svcDrive;
        RECT svcPrint;
        RECT svcMic;
        RECT sessionPanel;
        RECT copyMountBtn;
        RECT copyPrintBtn;
    };

    Layout computeLayout(const RECT& client) const;
    int totalPages(int slots) const;
    void clampPage(int slots);
    void syncControls();
    void openAddForm();
    void openRenameForm(const std::string& computerId);
    void closeForm();
    void submitForm();
    void startPairing(const core::SavedComputer& pc);
    void startConnection(const core::SavedComputer& pc);
    void stopConnection();
    void selectQualityProfile(std::string_view profileId);
    std::wstring activeQualitySummary() const;

    HWND addBtn_ = nullptr;
    HWND prevPageBtn_ = nullptr;
    HWND nextPageBtn_ = nullptr;
    HWND nameEdit_ = nullptr;
    HWND addrEdit_ = nullptr;
    HWND formSaveBtn_ = nullptr;
    HWND formCancelBtn_ = nullptr;
    HWND pairCancelBtn_ = nullptr;

    std::array<CardButtons, kMaxVisibleCards> cardButtons_{};

    HWND dispSepBtn_ = nullptr;
    HWND dispCombBtn_ = nullptr;
    HWND dispOneBtn_ = nullptr;
    HWND qualWorkBtn_ = nullptr;
    HWND qualGameBtn_ = nullptr;
    HWND qualCustomBtn_ = nullptr;
    HWND svcDriveBtn_ = nullptr;
    HWND svcPrintBtn_ = nullptr;
    HWND svcMicBtn_ = nullptr;

    HWND copyMountBtn_ = nullptr;
    HWND copyPrintBtn_ = nullptr;

    InlineFormMode formMode_ = InlineFormMode::None;
    std::string editingComputerId_;
    int page_ = 0;
    std::wstring errorMessage_;
    std::wstring infoMessage_;
};

ComputersView::Layout ComputersView::computeLayout(const RECT& client) const {
    const UINT dpi = app_.dpi;
    auto S = [dpi](int v) { return scale(v, dpi); };
    const int pad = S(24);
    const int right = std::max(pad + S(680), static_cast<int>(client.right) - pad);
    const int bottom = std::max(S(560), static_cast<int>(client.bottom) - S(16));

    Layout l{};
    l.pad = pad;
    l.contentRight = right;
    const int addW = measureButtonWidth(addBtn_, dpi, 136);
    const int nextW = measureButtonWidth(nextPageBtn_, dpi, 56);
    const int prevW = measureButtonWidth(prevPageBtn_, dpi, 56);
    l.addBtn = RECT{right - addW, S(14), right, S(46)};
    l.nextPage = RECT{l.addBtn.left - S(8) - nextW, S(14), l.addBtn.left - S(8), S(46)};
    l.prevPage = RECT{l.nextPage.left - S(8) - prevW, S(14), l.nextPage.left - S(8), S(46)};
    l.heading = RECT{pad, S(14), l.prevPage.left - S(12), S(46)};

    l.formPanel = RECT{pad, S(56), right, S(104)};
    const int cancelW = measureButtonWidth(formCancelBtn_, dpi, 76);
    const int saveW = measureButtonWidth(formSaveBtn_, dpi, 76);
    l.formCancel = RECT{right - S(12) - cancelW, S(64), right - S(12), S(96)};
    l.formSave = RECT{l.formCancel.left - S(8) - saveW, S(64), l.formCancel.left - S(8), S(96)};
    if (formMode_ == InlineFormMode::Rename) {
        l.nameEdit = RECT{pad + S(12), S(66), l.formSave.left - S(12), S(94)};
        l.addrEdit = RECT{0, 0, 0, 0};
    } else {
        const int editSpace = std::max(S(240), static_cast<int>(l.formSave.left) - (pad + S(12)) - S(20));
        const int half = editSpace / 2;
        l.nameEdit = RECT{pad + S(12), S(66), pad + S(12) + half, S(94)};
        l.addrEdit = RECT{l.nameEdit.right + S(10), S(66), l.formSave.left - S(10), S(94)};
    }

    l.pairPanel = RECT{pad, S(56), right, S(136)};
    const int pairCancelW = measureButtonWidth(pairCancelBtn_, dpi, 124);
    l.pairCancel = RECT{right - S(14) - pairCancelW, S(78), right - S(14), S(112)};

    const int sessionHeight = S(146);
    const int optionsHeight = S(146);
    l.sessionPanel = RECT{pad, bottom - sessionHeight, right, bottom};
    l.optionsPanel = RECT{pad, l.sessionPanel.top - S(12) - optionsHeight, right, l.sessionPanel.top - S(12)};

    l.cardsTop = formMode_ != InlineFormMode::None ? (l.formPanel.bottom + S(10))
                 : app_.pairing.running             ? (l.pairPanel.bottom + S(10))
                                                    : S(56);
    l.cardsBottom = l.optionsPanel.top - S(12);
    l.cardGap = S(10);
    l.cardHeight = S(70);
    const int avail = std::max(0, l.cardsBottom - l.cardsTop);
    int slots = 0;
    while (slots < kMaxVisibleCards &&
           (slots + 1) * l.cardHeight + slots * l.cardGap <= avail) {
        ++slots;
    }
    l.cardSlots = std::max(1, slots);

    // Compact options row inside l.optionsPanel (all rows share one label column)
    const int optLeft = l.optionsPanel.left + S(16);
    const int labelColRight = optLeft + S(146);
    const int ctrlLeft = labelColRight + S(10);
    const int row1Top = l.optionsPanel.top + S(14);
    const int row2Top = row1Top + S(42);
    const int row3Top = row2Top + S(42);
    const int pillH = S(32);

    const int dispSepW = measureButtonWidth(dispSepBtn_, dpi, 128);
    const int dispCombW = measureButtonWidth(dispCombBtn_, dpi, 128);
    const int dispOneW = measureButtonWidth(dispOneBtn_, dpi, 104);
    l.dispLabel = RECT{optLeft, row1Top, labelColRight, row1Top + pillH};
    l.dispSep = RECT{ctrlLeft, row1Top, ctrlLeft + dispSepW, row1Top + pillH};
    l.dispComb = RECT{l.dispSep.right + S(8), row1Top, l.dispSep.right + S(8) + dispCombW, row1Top + pillH};
    l.dispOne = RECT{l.dispComb.right + S(8), row1Top, l.dispComb.right + S(8) + dispOneW, row1Top + pillH};

    const int qualWorkW = measureButtonWidth(qualWorkBtn_, dpi, 68);
    const int qualGameW = measureButtonWidth(qualGameBtn_, dpi, 68);
    const int qualCustomW = measureButtonWidth(qualCustomBtn_, dpi, 76);
    l.qualLabel = RECT{optLeft, row2Top, labelColRight, row2Top + pillH};
    l.qualWork = RECT{ctrlLeft, row2Top, ctrlLeft + qualWorkW, row2Top + pillH};
    l.qualGame = RECT{l.qualWork.right + S(8), row2Top, l.qualWork.right + S(8) + qualGameW, row2Top + pillH};
    l.qualCustom = RECT{l.qualGame.right + S(8), row2Top, l.qualGame.right + S(8) + qualCustomW, row2Top + pillH};
    l.qualSummary = RECT{l.qualCustom.right + S(14), row2Top, l.optionsPanel.right - S(14), row2Top + pillH};

    const int svcDriveW = measureButtonWidth(svcDriveBtn_, dpi, 130);
    const int svcPrintW = measureButtonWidth(svcPrintBtn_, dpi, 100);
    const int svcMicW = measureButtonWidth(svcMicBtn_, dpi, 124);
    l.svcLabel = RECT{optLeft, row3Top, labelColRight, row3Top + pillH};
    l.svcDrive = RECT{ctrlLeft, row3Top, ctrlLeft + svcDriveW, row3Top + pillH};
    l.svcPrint = RECT{l.svcDrive.right + S(10), row3Top, l.svcDrive.right + S(10) + svcPrintW, row3Top + pillH};
    l.svcMic = RECT{l.svcPrint.right + S(10), row3Top, l.svcPrint.right + S(10) + svcMicW, row3Top + pillH};

    // Session panel action buttons (bottom right, measured from text)
    const int btnY = l.sessionPanel.bottom - S(42);
    const int copyMountW = measureButtonWidth(copyMountBtn_, dpi, 176);
    const int copyPrintW = measureButtonWidth(copyPrintBtn_, dpi, 146);
    l.copyMountBtn = RECT{l.sessionPanel.right - S(14) - copyMountW, btnY, l.sessionPanel.right - S(14), btnY + S(32)};
    l.copyPrintBtn = RECT{l.copyMountBtn.left - S(10) - copyPrintW, btnY, l.copyMountBtn.left - S(10), btnY + S(32)};

    return l;
}

int ComputersView::totalPages(int slots) const {
    const int count = static_cast<int>(app_.state.config.computers.computers().size());
    if (count <= 0 || slots <= 0) {
        return 1;
    }
    return (count + slots - 1) / slots;
}

void ComputersView::clampPage(int slots) {
    const int pages = totalPages(slots);
    if (page_ < 0) {
        page_ = 0;
    }
    if (page_ >= pages) {
        page_ = pages - 1;
    }
}

void ComputersView::onCreate() {
    addBtn_ = createButton(hwnd_, kIdCompAdd, L"+ Add computer", ButtonKind::Primary, false, SurfaceBg::Page);
    prevPageBtn_ = createButton(hwnd_, kIdCompPagePrev, L"Prev", ButtonKind::Ghost, false, SurfaceBg::Page);
    nextPageBtn_ = createButton(hwnd_, kIdCompPageNext, L"Next", ButtonKind::Ghost, false, SurfaceBg::Page);

    nameEdit_ = createEdit(hwnd_, kIdCompNameEdit, app_.fonts.get(FontRole::Body));
    addrEdit_ = createEdit(hwnd_, kIdCompAddrEdit, app_.fonts.get(FontRole::Body));
    formSaveBtn_ = createButton(hwnd_, kIdCompFormSave, L"Save", ButtonKind::Primary, false, SurfaceBg::Panel);
    formCancelBtn_ = createButton(hwnd_, kIdCompFormCancel, L"Cancel", ButtonKind::Secondary, false, SurfaceBg::Panel);
    pairCancelBtn_ = createButton(hwnd_, kIdCompCancelPair, L"Cancel pairing", ButtonKind::Secondary, false,
                                  SurfaceBg::AccentSoft);

    for (int i = 0; i < kMaxVisibleCards; ++i) {
        cardButtons_[static_cast<std::size_t>(i)].connectBtn =
            createButton(hwnd_, kIdCompCardConnectBase + i, L"Connect", ButtonKind::Primary);
        cardButtons_[static_cast<std::size_t>(i)].pairBtn =
            createButton(hwnd_, kIdCompCardPairBase + i, L"Pair", ButtonKind::Secondary);
        cardButtons_[static_cast<std::size_t>(i)].renameBtn =
            createButton(hwnd_, kIdCompCardRenameBase + i, L"Rename", ButtonKind::Ghost);
        cardButtons_[static_cast<std::size_t>(i)].removeBtn =
            createButton(hwnd_, kIdCompCardRemoveBase + i, L"Remove", ButtonKind::Ghost);
    }

    dispSepBtn_ = createButton(hwnd_, kIdOptDispSeparate, L"All my monitors", ButtonKind::Pill, true);
    dispCombBtn_ = createButton(hwnd_, kIdOptDispCombined, L"One big desktop", ButtonKind::Pill, true);
    dispOneBtn_ = createButton(hwnd_, kIdOptDispOne, L"One monitor", ButtonKind::Pill, true);

    qualWorkBtn_ = createButton(hwnd_, kIdOptQualWork, L"Work", ButtonKind::Pill, true);
    qualGameBtn_ = createButton(hwnd_, kIdOptQualGame, L"Game", ButtonKind::Pill, true);
    qualCustomBtn_ = createButton(hwnd_, kIdOptQualCustom, L"Custom", ButtonKind::Pill, true);

    svcDriveBtn_ = createButton(hwnd_, kIdOptSvcDrive, L"Shared folder", ButtonKind::Switch, true);
    svcPrintBtn_ = createButton(hwnd_, kIdOptSvcPrint, L"Printer", ButtonKind::Switch, true);
    svcMicBtn_ = createButton(hwnd_, kIdOptSvcMic, L"Microphone", ButtonKind::Switch, true);

    copyMountBtn_ = createButton(hwnd_, kIdCompCopyMount, L"Copy connect command", ButtonKind::Secondary);
    copyPrintBtn_ = createButton(hwnd_, kIdCompCopyPrintToken, L"Copy printer code", ButtonKind::Secondary);

    if (!app_.state.loadWarning.empty()) {
        errorMessage_ = app_.state.loadWarning;
    }
    syncControls();
}

void ComputersView::syncControls() {
    const auto& cfg = app_.state.config;
    setButtonChecked(dispSepBtn_, cfg.displayMode == core::DisplayMode::Separate);
    setButtonChecked(dispCombBtn_, cfg.displayMode == core::DisplayMode::Combined);
    setButtonChecked(dispOneBtn_, cfg.displayMode == core::DisplayMode::One);

    const std::string& activeId = cfg.profiles.activeProfileId();
    setButtonChecked(qualWorkBtn_, activeId == core::kProductivityProfileId);
    setButtonChecked(qualGameBtn_, activeId == core::kGamingProfileId);
    setButtonChecked(qualCustomBtn_,
                     activeId != core::kProductivityProfileId && activeId != core::kGamingProfileId);

    setButtonChecked(svcDriveBtn_, cfg.enableSharedFolder);
    setButtonChecked(svcPrintBtn_, cfg.enablePrinter);
    setButtonChecked(svcMicBtn_, cfg.enableMicrophone);

    const bool showMountCopy =
        app_.session.running && !app_.session.driveToken.empty() &&
        app_.session.tracker.status(core::ProductivityService::Drive).state != core::ServiceRuntimeState::Disabled;
    const bool showPrintCopy =
        app_.session.running && !app_.session.printToken.empty() &&
        app_.session.tracker.status(core::ProductivityService::Print).state != core::ServiceRuntimeState::Disabled;
    showControl(copyMountBtn_, showMountCopy);
    showControl(copyPrintBtn_, showPrintCopy);

    const bool showForm = formMode_ != InlineFormMode::None;
    showControl(nameEdit_, showForm);
    showControl(addrEdit_, formMode_ == InlineFormMode::Add);
    showControl(formSaveBtn_, showForm);
    showControl(formCancelBtn_, showForm);
    showControl(pairCancelBtn_, app_.pairing.running && !showForm);
}

void ComputersView::onLayout(const RECT& client) {
    const Layout l = computeLayout(client);
    clampPage(l.cardSlots);

    moveControl(addBtn_, l.addBtn);
    const int pages = totalPages(l.cardSlots);
    showControl(prevPageBtn_, pages > 1);
    showControl(nextPageBtn_, pages > 1);
    EnableWindow(prevPageBtn_, page_ > 0 ? TRUE : FALSE);
    EnableWindow(nextPageBtn_, page_ + 1 < pages ? TRUE : FALSE);
    moveControl(prevPageBtn_, l.prevPage);
    moveControl(nextPageBtn_, l.nextPage);

    moveControl(nameEdit_, l.nameEdit);
    moveControl(addrEdit_, l.addrEdit);
    moveControl(formSaveBtn_, l.formSave);
    moveControl(formCancelBtn_, l.formCancel);
    moveControl(pairCancelBtn_, l.pairCancel);

    const UINT dpi = app_.dpi;
    auto S = [dpi](int v) { return scale(v, dpi); };
    const auto& pcs = app_.state.config.computers.computers();
    const int startIndex = page_ * l.cardSlots;

    // First configure button labels/kinds/enabled states so measured widths are exact.
    int uniformPrimaryW = S(104);
    int uniformRenameW = S(74);
    int uniformRemoveW = S(74);
    for (int i = 0; i < kMaxVisibleCards; ++i) {
        const auto& btns = cardButtons_[static_cast<std::size_t>(i)];
        const int idx = startIndex + i;
        if (i >= l.cardSlots || idx >= static_cast<int>(pcs.size())) {
            continue;
        }
        const core::SavedComputer& pc = pcs[static_cast<std::size_t>(idx)];
        const bool isConnected = app_.session.running && app_.session.computerId == pc.id;
        if (!pc.paired) {
            setButtonText(btns.pairBtn, L"Pair");
            setButtonKind(btns.pairBtn, ButtonKind::Primary);
            EnableWindow(btns.pairBtn, app_.pairing.running ? FALSE : TRUE);
            uniformPrimaryW = std::max(uniformPrimaryW, measureButtonWidth(btns.pairBtn, dpi, 104));
        } else if (isConnected) {
            setButtonText(btns.connectBtn, L"Disconnect");
            setButtonKind(btns.connectBtn, ButtonKind::Danger);
            EnableWindow(btns.connectBtn, TRUE);
            uniformPrimaryW = std::max(uniformPrimaryW, measureButtonWidth(btns.connectBtn, dpi, 104));
        } else {
            setButtonText(btns.connectBtn, L"Connect");
            setButtonKind(btns.connectBtn, ButtonKind::Primary);
            EnableWindow(btns.connectBtn, app_.session.running ? FALSE : TRUE);
            uniformPrimaryW = std::max(uniformPrimaryW, measureButtonWidth(btns.connectBtn, dpi, 104));
        }
        uniformRenameW = std::max(uniformRenameW, measureButtonWidth(btns.renameBtn, dpi, 70));
        uniformRemoveW = std::max(uniformRemoveW, measureButtonWidth(btns.removeBtn, dpi, 70));
    }

    for (int i = 0; i < kMaxVisibleCards; ++i) {
        const auto& btns = cardButtons_[static_cast<std::size_t>(i)];
        const int idx = startIndex + i;
        if (i >= l.cardSlots || idx >= static_cast<int>(pcs.size())) {
            showControl(btns.connectBtn, false);
            showControl(btns.pairBtn, false);
            showControl(btns.renameBtn, false);
            showControl(btns.removeBtn, false);
            continue;
        }
        const core::SavedComputer& pc = pcs[static_cast<std::size_t>(idx)];
        const int top = l.cardsTop + i * (l.cardHeight + l.cardGap);
        const int btnTop = top + (l.cardHeight - S(34)) / 2;
        const int btnBottom = btnTop + S(34);
        const int gap = S(8);

        int cursor = l.contentRight - S(14);
        const RECT removeRect{cursor - uniformRemoveW, btnTop, cursor, btnBottom};
        cursor = removeRect.left - gap;
        const RECT renameRect{cursor - uniformRenameW, btnTop, cursor, btnBottom};
        cursor = renameRect.left - gap;
        const RECT primaryRect{cursor - uniformPrimaryW, btnTop, cursor, btnBottom};

        if (!pc.paired) {
            // Unpaired: Pair is the primary action; Connect is hidden.
            showControl(btns.connectBtn, false);
            moveControl(btns.pairBtn, primaryRect);
            showControl(btns.pairBtn, true);
        } else {
            showControl(btns.pairBtn, false);
            moveControl(btns.connectBtn, primaryRect);
            showControl(btns.connectBtn, true);
        }
        moveControl(btns.renameBtn, renameRect);
        showControl(btns.renameBtn, true);
        moveControl(btns.removeBtn, removeRect);
        showControl(btns.removeBtn, true);
    }

    moveControl(dispSepBtn_, l.dispSep);
    moveControl(dispCombBtn_, l.dispComb);
    moveControl(dispOneBtn_, l.dispOne);
    moveControl(qualWorkBtn_, l.qualWork);
    moveControl(qualGameBtn_, l.qualGame);
    moveControl(qualCustomBtn_, l.qualCustom);
    moveControl(svcDriveBtn_, l.svcDrive);
    moveControl(svcPrintBtn_, l.svcPrint);
    moveControl(svcMicBtn_, l.svcMic);

    moveControl(copyMountBtn_, l.copyMountBtn);
    moveControl(copyPrintBtn_, l.copyPrintBtn);
    syncControls();
}

std::wstring ComputersView::activeQualitySummary() const {
    const core::StreamProfile* profile = app_.state.config.profiles.activeProfile();
    if (profile == nullptr) {
        return {};
    }
    return widen(core::formatQualitySummary(*profile, app_.state.config.displayMode));
}

void ComputersView::onPaint(HDC dc, const RECT& client) {
    const Layout l = computeLayout(client);
    const ThemePalette& pal = activePalette();
    const UINT dpi = app_.dpi;
    auto S = [dpi](int v) { return scale(v, dpi); };

    drawTextLine(dc, L"Computers", l.heading, pal.text, app_.fonts.get(FontRole::Heading),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Inline Add / Rename bar
    if (formMode_ != InlineFormMode::None) {
        fillRoundedRect(dc, l.formPanel, S(10), pal.panel, pal.accent, 1);
        const std::wstring hint = formMode_ == InlineFormMode::Add
                                      ? L"Enter computer name (left) and address or IP (right)"
                                      : L"Enter a new name for this computer";
        RECT hintRect{l.formPanel.left + S(12), l.formPanel.top + S(2), l.formSave.left - S(8),
                      l.formPanel.top + S(16)};
        drawTextLine(dc, hint, hintRect, pal.textDim, app_.fonts.get(FontRole::Small),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else if (app_.pairing.running) {
        fillRoundedRect(dc, l.pairPanel, S(10), pal.accentSoft, pal.accent, 1);
        const int left = l.pairPanel.left + S(18);
        const std::wstring title =
            app_.pairing.checking
                ? L"Checking the pairing with " + widen(app_.pairing.computerName) + L"..."
                : L"Enter this PIN on " + widen(app_.pairing.computerName) +
                      L", then click OK in the Moonlight window:";
        drawTextLine(dc, title, RECT{left, l.pairPanel.top + S(10), l.pairCancel.left - S(16), l.pairPanel.top + S(32)},
                     pal.text, app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        std::wstring spacedPin;
        for (std::size_t i = 0; i < app_.pairing.pin.size(); ++i) {
            if (i != 0) spacedPin.push_back(L' ');
            spacedPin.push_back(static_cast<wchar_t>(app_.pairing.pin[i]));
        }
        drawTextLine(dc, spacedPin,
                     RECT{left, l.pairPanel.top + S(32), l.pairCancel.left - S(16), l.pairPanel.bottom - S(8)},
                     pal.text, app_.fonts.get(FontRole::PinLarge), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    // Saved computer cards
    const auto& pcs = app_.state.config.computers.computers();
    if (pcs.empty()) {
        RECT emptyCard{l.pad, l.cardsTop, l.contentRight, std::min(l.cardsBottom, l.cardsTop + S(110))};
        fillRoundedRect(dc, emptyCard, S(10), pal.panel, pal.border, 1);
        drawTextLine(dc, L"No computers saved yet",
                     RECT{emptyCard.left + S(20), emptyCard.top + S(22), emptyCard.right - S(20),
                          emptyCard.top + S(48)},
                     pal.text, app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        drawTextLine(dc, L"Click '+ Add computer' above, enter its address, pair once, and connect.",
                     RECT{emptyCard.left + S(20), emptyCard.top + S(52), emptyCard.right - S(20),
                          emptyCard.top + S(80)},
                     pal.textMuted, app_.fonts.get(FontRole::Body),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else {
        const int startIndex = page_ * l.cardSlots;
        for (int i = 0; i < l.cardSlots; ++i) {
            const int idx = startIndex + i;
            if (idx >= static_cast<int>(pcs.size())) {
                break;
            }
            const core::SavedComputer& pc = pcs[static_cast<std::size_t>(idx)];
            const int top = l.cardsTop + i * (l.cardHeight + l.cardGap);
            const RECT card{l.pad, top, l.contentRight, top + l.cardHeight};
            const bool isConnected = app_.session.running && app_.session.computerId == pc.id;
            fillRoundedRect(dc, card, S(10), pal.panel, isConnected ? pal.success : pal.border, 1);

            const int textLeft = card.left + S(16);
            const int textRight = card.right - S(316);
            const std::wstring badge = isConnected ? L"  ·  Connected"
                                       : pc.paired ? L"  ·  Paired"
                                                   : L"  ·  Pair to connect";
            drawTextLine(dc, widen(pc.name) + badge,
                         RECT{textLeft, top + S(12), textRight, top + S(36)},
                         pal.text, app_.fonts.get(FontRole::BodyBold),
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            std::wstring subLine;
            if (app_.session.running && !isConnected && pc.paired) {
                subLine = widen(pc.address) + L"   ·   Disconnect from " + widen(app_.session.computerName) + L" first";
            } else if (!pc.paired) {
                subLine = widen(pc.address) + L"   ·   Not paired yet";
            } else {
                const std::wstring lastUsed =
                    pc.lastUsed.empty() ? L"Never connected" : (L"Last used: " + widen(pc.lastUsed));
                subLine = widen(pc.address) + L"   ·   " + lastUsed;
            }
            drawTextLine(dc, subLine,
                         RECT{textLeft, top + S(38), textRight, top + S(58)},
                         pal.textMuted, app_.fonts.get(FontRole::Small),
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    // Compact options panel
    fillRoundedRect(dc, l.optionsPanel, S(10), pal.panel, pal.border, 1);
    drawTextLine(dc, L"Displays", l.dispLabel, pal.textMuted, app_.fonts.get(FontRole::SmallBold),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, L"Quality", l.qualLabel, pal.textMuted, app_.fonts.get(FontRole::SmallBold),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    drawTextLine(dc, activeQualitySummary(), l.qualSummary, pal.textDim, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    drawTextLine(dc, L"Share with remote PC", l.svcLabel, pal.textMuted, app_.fonts.get(FontRole::SmallBold),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Live session & inline error panel
    const COLORREF sessionBorder = !errorMessage_.empty() ? pal.danger
                                   : app_.session.running ? pal.accent
                                                          : pal.border;
    const COLORREF sessionFill = !errorMessage_.empty() ? pal.dangerSoft : pal.panel;
    fillRoundedRect(dc, l.sessionPanel, S(10), sessionFill, sessionBorder, 1);

    const int sx = l.sessionPanel.left + S(16);
    const int sr = l.sessionPanel.right - S(16);
    int sy = l.sessionPanel.top + S(12);

    if (!errorMessage_.empty()) {
        drawTextLine(dc, L"Problem: " + errorMessage_, RECT{sx, sy, sr, sy + S(24)}, pal.danger,
                     app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        sy += S(26);
    } else if (app_.session.running) {
        drawTextLine(dc, L"Connected to " + widen(app_.session.computerName),
                     RECT{sx, sy, sr, sy + S(24)}, pal.text, app_.fonts.get(FontRole::BodyBold),
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        sy += S(24);
    } else {
        drawTextLine(dc, L"Ready to connect", RECT{sx, sy, sr, sy + S(24)}, pal.text,
                     app_.fonts.get(FontRole::BodyBold), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        sy += S(26);
    }

    if (app_.session.running) {
        const core::ProductivityService services[3] = {
            core::ProductivityService::Drive,
            core::ProductivityService::Print,
            core::ProductivityService::Mic,
        };
        bool anyEnabled = false;
        for (const core::ProductivityService svc : services) {
            const auto& entry = app_.session.tracker.status(svc);
            if (entry.state == core::ServiceRuntimeState::Disabled) {
                continue;
            }
            anyEnabled = true;
            const COLORREF color = entry.state == core::ServiceRuntimeState::Ready       ? pal.success
                                   : entry.state == core::ServiceRuntimeState::Starting  ? pal.textMuted
                                                                                         : pal.warning;
            drawTextLine(dc, widen(app_.session.tracker.plainSummary(svc)),
                         RECT{sx, sy, l.copyPrintBtn.left - S(10), sy + S(20)},
                         color, app_.fonts.get(FontRole::Small),
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            sy += S(21);
        }
        if (!anyEnabled) {
            drawTextLine(dc, L"Closing this window keeps your remote desktop open.",
                         RECT{sx, sy, sr, sy + S(22)}, pal.textMuted, app_.fonts.get(FontRole::Small),
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        if (!infoMessage_.empty()) {
            drawTextLine(dc, infoMessage_,
                         RECT{sx, l.sessionPanel.bottom - S(34), l.copyPrintBtn.left - S(10),
                              l.sessionPanel.bottom - S(10)},
                         pal.accent, app_.fonts.get(FontRole::SmallBold),
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    } else {
        const std::wstring tip = !infoMessage_.empty()
                                     ? infoMessage_
                                     : L"Pick a display layout and any sharing switches above, then click Connect.";
        drawWrappedText(dc, tip, sx, sy, sr - sx, pal.textMuted, app_.fonts.get(FontRole::Body));
    }
}

void ComputersView::openAddForm() {
    formMode_ = InlineFormMode::Add;
    editingComputerId_.clear();
    setEditText(nameEdit_, L"");
    setEditText(addrEdit_, L"");
    errorMessage_.clear();
    relayout();
    InvalidateRect(hwnd_, nullptr, FALSE);
    SetFocus(nameEdit_);
}

void ComputersView::openRenameForm(const std::string& computerId) {
    const core::SavedComputer* pc = app_.state.config.computers.find(computerId);
    if (pc == nullptr) {
        return;
    }
    formMode_ = InlineFormMode::Rename;
    editingComputerId_ = computerId;
    setEditText(nameEdit_, widen(pc->name));
    errorMessage_.clear();
    relayout();
    InvalidateRect(hwnd_, nullptr, FALSE);
    SetFocus(nameEdit_);
}

void ComputersView::closeForm() {
    formMode_ = InlineFormMode::None;
    editingComputerId_.clear();
    relayout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ComputersView::submitForm() {
    std::string err;
    if (formMode_ == InlineFormMode::Add) {
        const std::string name = narrow(getEditText(nameEdit_));
        const std::string addr = narrow(getEditText(addrEdit_));
        if (!app_.state.config.computers.add(name, addr, nullptr, &err)) {
            errorMessage_ = widen(err);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        errorMessage_.clear();
        infoMessage_ = L"Computer saved.";
        app_.saveState();
        closeForm();
        app_.notifyStateChanged();
    } else if (formMode_ == InlineFormMode::Rename) {
        const std::string newName = narrow(getEditText(nameEdit_));
        if (!app_.state.config.computers.rename(editingComputerId_, newName, &err)) {
            errorMessage_ = widen(err);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        errorMessage_.clear();
        infoMessage_ = L"Computer renamed.";
        app_.saveState();
        closeForm();
        app_.notifyStateChanged();
    }
}

void ComputersView::startPairing(const core::SavedComputer& pc) {
    if (app_.uiTestMode) {
        return;
    }
    const std::wstring exe = app_.clientExecutable();
    if (exe.empty()) {
        errorMessage_ = L"The streaming client is missing. Check Settings > About & Licenses.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const std::string pin = generateRandomPin();
    const auto args = widenArgs(core::buildPairCommandArguments(pc.address, pin));
    std::wstring launchErr;
    if (!app_.pairing.runner.start(exe, args, directoryOf(exe), app_.mainWindow, kMsgPairEnded, launchErr)) {
        errorMessage_ = L"Could not start pairing: " + launchErr;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    app_.pairing.running = true;
    app_.pairing.computerId = pc.id;
    app_.pairing.computerName = pc.name;
    app_.pairing.pin = pin;
    errorMessage_.clear();
    infoMessage_.clear();
    closeForm();
    app_.notifySessionChanged();
}

void ComputersView::startConnection(const core::SavedComputer& pc) {
    if (app_.uiTestMode) {
        return;
    }
    if (app_.session.running) {
        errorMessage_ = L"A connection is already open. Close it before starting another.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const core::StreamProfile* profile = app_.state.config.profiles.activeProfile();
    if (profile == nullptr) {
        errorMessage_ = L"No quality setting is selected.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    const std::wstring exe = app_.clientExecutable();
    if (exe.empty()) {
        errorMessage_ = L"The streaming client is missing. Check Settings > About & Licenses.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    auto& cfg = app_.state.config;
    const bool wantDrive = cfg.enableSharedFolder;
    const bool wantPrint = cfg.enablePrinter;
    const bool wantMic = cfg.enableMicrophone;

    app_.session.helpers.stopAll();
    app_.session.driveToken.clear();
    app_.session.printToken.clear();
    app_.session.tracker.beginSession(wantDrive, wantPrint, wantMic);

    core::StreamServiceOptions svcOpts;
    constexpr std::uint16_t kDrivePort = 8090;
    constexpr std::uint16_t kPrintPort = 9100;
    constexpr std::uint16_t kMicPort = 9200;

    if (wantDrive) {
        std::wstring folder = widen(cfg.sharedFolderPath);
        if (folder.empty()) {
            folder = app_.defaultSharedFolder();
        }
        ensureDirectory(folder);
        const std::string token = generateRandomHexToken(16);
        const std::wstring helperExe = joinPath(app_.state.toolsDir, L"SecondDeskWebDav.exe");
        const auto helperArgs = widenArgs(core::buildWebDavClientHelperArgs(narrow(folder), kDrivePort));
        std::wstring err;
        if (app_.session.helpers.startHelper(helperExe, helperArgs, app_.state.toolsDir, token, err)) {
            app_.session.driveToken = token;
            svcOpts.drive = true;
            svcOpts.drivePort = kDrivePort;
        } else {
            app_.session.tracker.markHelperFailed(core::ProductivityService::Drive, narrow(err));
        }
    }

    if (wantPrint) {
        const std::wstring printDir = joinPath(app_.state.configDir, L"print-jobs");
        ensureDirectory(printDir);
        const std::string token = generateRandomHexToken(16);
        const std::wstring helperExe = joinPath(app_.state.toolsDir, L"SecondDeskPrintRelay.exe");
        const auto helperArgs = widenArgs(core::buildPrintClientHelperArgs(kPrintPort, narrow(printDir), true));
        std::wstring err;
        if (app_.session.helpers.startHelper(helperExe, helperArgs, app_.state.toolsDir, token, err)) {
            app_.session.printToken = token;
            svcOpts.print = true;
            svcOpts.printPort = kPrintPort;
        } else {
            app_.session.tracker.markHelperFailed(core::ProductivityService::Print, narrow(err));
        }
    }

    if (wantMic) {
        const std::wstring helperExe = joinPath(app_.state.toolsDir, L"SecondDeskMicBridge.exe");
        const auto helperArgs = widenArgs(core::buildMicClientHelperArgs(kMicPort));
        std::wstring err;
        if (app_.session.helpers.startHelper(helperExe, helperArgs, app_.state.toolsDir, {}, err)) {
            svcOpts.mic = true;
            svcOpts.micPort = kMicPort;
        } else {
            app_.session.tracker.markHelperFailed(core::ProductivityService::Mic, narrow(err));
        }
    }

    core::StreamCommandOptions cmdOpts;
    cmdOpts.host = pc.address;
    cmdOpts.appName = "Desktop";
    cmdOpts.displayMode = cfg.displayMode;
    cmdOpts.hotkeys = cfg.hotkeys.toCommandLineArgument();
    cmdOpts.services = svcOpts;

    const auto cliArgs = widenArgs(core::buildStreamCommandArguments(*profile, cmdOpts));
    std::wstring launchErr;
    if (!app_.session.client.start(exe, cliArgs, directoryOf(exe), app_.mainWindow, kMsgServiceLine,
                                   kMsgStreamEnded, launchErr)) {
        app_.session.helpers.stopAll();
        app_.session.tracker.endSession();
        errorMessage_ = L"Could not start connection: " + launchErr;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    app_.session.running = true;
    app_.session.computerId = pc.id;
    app_.session.computerName = pc.name;
    app_.state.config.computers.select(pc.id);
    app_.state.config.computers.markUsed(pc.id, currentTimestampText());
    app_.saveState();
    errorMessage_.clear();
    infoMessage_.clear();
    app_.notifySessionChanged();
}

void ComputersView::stopConnection() {
    if (app_.uiTestMode || !app_.session.running) {
        return;
    }
    app_.session.client.stop();
    infoMessage_ = L"Disconnecting...";
    errorMessage_.clear();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ComputersView::selectQualityProfile(std::string_view profileId) {
    auto& profiles = app_.state.config.profiles;
    if (profileId == core::kCustomProfileId && profiles.find(core::kCustomProfileId) == nullptr) {
        // Create Custom starting from the active profile (or Work).
        const core::StreamProfile* base = profiles.activeProfile();
        core::StreamProfile custom = base != nullptr ? *base : core::ProfileManager::defaultProfiles().front();
        custom.id = core::kCustomProfileId;
        custom.name = "Custom";
        custom.description = "Your custom quality settings.";
        profiles.addOrUpdate(custom, nullptr);
    }
    profiles.setActiveProfile(profileId);
    app_.saveState();
    app_.notifyStateChanged();
}

bool ComputersView::onCommand(int id, int notifyCode, HWND) {
    if (notifyCode != BN_CLICKED) {
        return false;
    }
    if (id == kIdCompAdd) {
        openAddForm();
        return true;
    }
    if (id == kIdCompPagePrev) {
        if (page_ > 0) {
            --page_;
            relayout();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return true;
    }
    if (id == kIdCompPageNext) {
        ++page_;
        relayout();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id == kIdCompFormSave) {
        submitForm();
        return true;
    }
    if (id == kIdCompFormCancel) {
        closeForm();
        return true;
    }
    if (id == kIdCompCancelPair) {
        app_.pairing.runner.cancel();
        app_.pairing.running = false;
        app_.pairing.checking = false;
        app_.pairing.pin.clear();
        infoMessage_ = L"Pairing cancelled.";
        app_.notifySessionChanged();
        return true;
    }
    if (id == kIdOptDispSeparate) {
        app_.state.config.displayMode = core::DisplayMode::Separate;
        app_.saveState();
        syncControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id == kIdOptDispCombined) {
        app_.state.config.displayMode = core::DisplayMode::Combined;
        app_.saveState();
        syncControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id == kIdOptDispOne) {
        app_.state.config.displayMode = core::DisplayMode::One;
        app_.saveState();
        syncControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id == kIdOptQualWork) {
        selectQualityProfile(core::kProductivityProfileId);
        return true;
    }
    if (id == kIdOptQualGame) {
        selectQualityProfile(core::kGamingProfileId);
        return true;
    }
    if (id == kIdOptQualCustom) {
        selectQualityProfile(core::kCustomProfileId);
        return true;
    }
    if (id == kIdOptSvcDrive) {
        app_.state.config.enableSharedFolder = !app_.state.config.enableSharedFolder;
        app_.saveState();
        syncControls();
        return true;
    }
    if (id == kIdOptSvcPrint) {
        app_.state.config.enablePrinter = !app_.state.config.enablePrinter;
        app_.saveState();
        syncControls();
        return true;
    }
    if (id == kIdOptSvcMic) {
        app_.state.config.enableMicrophone = !app_.state.config.enableMicrophone;
        app_.saveState();
        syncControls();
        return true;
    }
    if (id == kIdCompCopyMount) {
        const std::string cmd =
            core::buildRemoteShareMountCommand(app_.session.driveToken, app_.session.hostDrivePort, 'Z');
        if (copyTextToClipboard(hwnd_, widen(cmd))) {
            infoMessage_ = L"Copied! Paste in a Command Prompt on the remote PC.";
            errorMessage_.clear();
        } else {
            errorMessage_ = L"Could not copy to the clipboard.";
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }
    if (id == kIdCompCopyPrintToken) {
        if (copyTextToClipboard(hwnd_, widen(app_.session.printToken))) {
            infoMessage_ = L"Copied printer code! Paste it in 'This PC' on the remote computer.";
            errorMessage_.clear();
        } else {
            errorMessage_ = L"Could not copy to the clipboard.";
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return true;
    }

    // Per-card actions
    RECT client{};
    GetClientRect(hwnd_, &client);
    const Layout l = computeLayout(client);
    const int startIndex = page_ * l.cardSlots;
    const auto& pcs = app_.state.config.computers.computers();

    auto cardTarget = [&](int baseId) -> const core::SavedComputer* {
        const int slot = id - baseId;
        if (slot < 0 || slot >= l.cardSlots) {
            return nullptr;
        }
        const int idx = startIndex + slot;
        if (idx < 0 || idx >= static_cast<int>(pcs.size())) {
            return nullptr;
        }
        return &pcs[static_cast<std::size_t>(idx)];
    };

    if (id >= kIdCompCardConnectBase && id < kIdCompCardConnectBase + kMaxVisibleCards) {
        if (const core::SavedComputer* pc = cardTarget(kIdCompCardConnectBase); pc != nullptr) {
            if (app_.session.running && app_.session.computerId == pc->id) {
                stopConnection();
            } else if (!app_.session.running && pc->paired) {
                startConnection(*pc);
            }
        }
        return true;
    }
    if (id >= kIdCompCardPairBase && id < kIdCompCardPairBase + kMaxVisibleCards) {
        if (const core::SavedComputer* pc = cardTarget(kIdCompCardPairBase); pc != nullptr) {
            startPairing(*pc);
        }
        return true;
    }
    if (id >= kIdCompCardRenameBase && id < kIdCompCardRenameBase + kMaxVisibleCards) {
        if (const core::SavedComputer* pc = cardTarget(kIdCompCardRenameBase); pc != nullptr) {
            openRenameForm(pc->id);
        }
        return true;
    }
    if (id >= kIdCompCardRemoveBase && id < kIdCompCardRemoveBase + kMaxVisibleCards) {
        if (const core::SavedComputer* pc = cardTarget(kIdCompCardRemoveBase); pc != nullptr) {
            const std::string removedId = pc->id;
            app_.state.config.computers.remove(removedId);
            app_.saveState();
            errorMessage_.clear();
            infoMessage_ = L"Computer removed.";
            app_.notifyStateChanged();
        }
        return true;
    }

    return false;
}

void ComputersView::onActivated() {
    syncControls();
}

void ComputersView::onStateChanged() {
    syncControls();
}

void ComputersView::onSessionChanged() {
    if (!app_.pairing.problem.empty()) {
        errorMessage_ = std::move(app_.pairing.problem);
        app_.pairing.problem.clear();
    }
    relayout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void ComputersView::onThemeChanged() {
    const bool dark = isDarkTheme();
    applyEditThemeAndFont(nameEdit_, app_.fonts.get(FontRole::Body), dark);
    applyEditThemeAndFont(addrEdit_, app_.fonts.get(FontRole::Body), dark);
}

void ComputersView::onDpiChanged() {
    const bool dark = isDarkTheme();
    applyEditThemeAndFont(nameEdit_, app_.fonts.get(FontRole::Body), dark);
    applyEditThemeAndFont(addrEdit_, app_.fonts.get(FontRole::Body), dark);
}

}  // namespace

std::unique_ptr<View> createComputersView(AppContext& app) {
    return std::make_unique<ComputersView>(app);
}

}  // namespace seconddesk::win32
