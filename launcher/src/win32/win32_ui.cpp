#include "win32/win32_ui.h"
#include "win32/win32_ui_internal.h"

#include <commctrl.h>
#include <commdlg.h>
#include <uxtheme.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cwctype>

namespace seconddesk::win32 {
namespace {

constexpr wchar_t kMainClassName[] = L"SecondDeskMainWindow";
constexpr wchar_t kViewClassName[] = L"SecondDeskView";
constexpr UINT_PTR kButtonSubclassId = 1;

struct OwnerButtonData {
    ButtonKind kind = ButtonKind::Secondary;
    SurfaceBg surface = SurfaceBg::Panel;
    bool checkable = false;
    bool checked = false;
    bool hot = false;
    bool tracking = false;
    HFONT font = nullptr;
    UINT fontDpi = 0;
};

COLORREF resolveSurface(SurfaceBg surface, const ThemePalette& pal) {
    switch (surface) {
        case SurfaceBg::Page:
            return pal.background;
        case SurfaceBg::Panel:
            return pal.panel;
        case SurfaceBg::Sidebar:
            return pal.sidebar;
        case SurfaceBg::AccentSoft:
            return pal.accentSoft;
    }
    return pal.panel;
}

RECT computeButtonTextRect(const RECT& rc, ButtonKind kind, UINT dpi) {
    RECT textRect = rc;
    switch (kind) {
        case ButtonKind::Switch:
            // trackLeft (10) + trackW (34) + gap (10) = 54 left; 10 right.
            textRect.left = rc.left + scale(54, dpi);
            textRect.right = rc.right - scale(10, dpi);
            break;
        case ButtonKind::Checkbox:
            // boxLeft (6) + box (18) + gap (10) = 34 left; 8 right.
            textRect.left = rc.left + scale(34, dpi);
            textRect.right = rc.right - scale(8, dpi);
            break;
        case ButtonKind::Nav:
            textRect.left = rc.left + scale(18, dpi);
            textRect.right = rc.right - scale(8, dpi);
            break;
        default:
            textRect.left = rc.left + scale(10, dpi);
            textRect.right = rc.right - scale(10, dpi);
            break;
    }
    return textRect;
}

int buttonChromeWidth(ButtonKind kind, UINT dpi) {
    switch (kind) {
        case ButtonKind::Switch:
            return scale(54 + 10, dpi);
        case ButtonKind::Checkbox:
            return scale(34 + 8, dpi);
        case ButtonKind::Nav:
            return scale(18 + 8, dpi);
        default:
            return scale(24, dpi);
    }
}

LRESULT CALLBACK ownerButtonSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                         UINT_PTR subclassId, DWORD_PTR refData) {
    auto* data = reinterpret_cast<OwnerButtonData*>(refData);
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE:
            if (data != nullptr) {
                if (!data->tracking) {
                    TRACKMOUSEEVENT track{};
                    track.cbSize = sizeof(track);
                    track.dwFlags = TME_LEAVE;
                    track.hwndTrack = hwnd;
                    TrackMouseEvent(&track);
                    data->tracking = true;
                }
                if (!data->hot) {
                    data->hot = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            break;
        case WM_MOUSELEAVE:
            if (data != nullptr) {
                data->tracking = false;
                if (data->hot) {
                    data->hot = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            break;
        case WM_NCDESTROY:
            if (data != nullptr) {
                if (data->font != nullptr) {
                    DeleteObject(data->font);
                }
                delete data;
            }
            RemoveWindowSubclass(hwnd, ownerButtonSubclassProc, subclassId);
            break;
        default:
            break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

OwnerButtonData* fetchButtonData(HWND hwnd) {
    if (hwnd == nullptr) {
        return nullptr;
    }
    DWORD_PTR ref = 0;
    if (!GetWindowSubclass(hwnd, ownerButtonSubclassProc, kButtonSubclassId, &ref)) {
        return nullptr;
    }
    return reinterpret_cast<OwnerButtonData*>(ref);
}

void ensureButtonFont(OwnerButtonData& data, UINT dpi) {
    if (data.font != nullptr && data.fontDpi == dpi) {
        return;
    }
    if (data.font != nullptr) {
        DeleteObject(data.font);
        data.font = nullptr;
    }
    int px = 14;
    int weight = FW_SEMIBOLD;
    const wchar_t* face = L"Segoe UI";
    switch (data.kind) {
        case ButtonKind::Primary:
        case ButtonKind::Secondary:
        case ButtonKind::Danger:
        case ButtonKind::Nav:
            px = 14;
            weight = FW_SEMIBOLD;
            break;
        case ButtonKind::Ghost:
            px = 13;
            weight = FW_NORMAL;
            break;
        case ButtonKind::Pill:
        case ButtonKind::Switch:
            px = 13;
            weight = FW_SEMIBOLD;
            break;
        case ButtonKind::Checkbox:
            px = 13;
            weight = FW_NORMAL;
            break;
        case ButtonKind::KeyRecord:
            px = 13;
            weight = FW_SEMIBOLD;
            face = L"Consolas";
            break;
    }
    data.font = CreateFontW(-scale(px, dpi), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, face);
    data.fontDpi = dpi;
}

LRESULT CALLBACK viewWindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
        auto* view = static_cast<View*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(view));
        return view->handleMessage(WM_NCCREATE, reinterpret_cast<WPARAM>(hwnd), lp);
    }
    auto* view = reinterpret_cast<View*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (view != nullptr) {
        return view->handleMessage(msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void registerViewClass(HINSTANCE instance) {
    WNDCLASSEXW viewClass{};
    viewClass.cbSize = sizeof(viewClass);
    viewClass.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    viewClass.lpfnWndProc = viewWindowProc;
    viewClass.hInstance = instance;
    viewClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    viewClass.lpszClassName = kViewClassName;
    RegisterClassExW(&viewClass);
}

}  // namespace

AppContext::AppContext() : controller(std::make_unique<core::SunshineStatusController>(backend, probe)) {}

bool AppContext::saveState() const {
    if (uiTestMode) {
        return true;
    }
    if (!ensureDirectory(state.configDir)) {
        return false;
    }
    return writeUtf8File(state.configFile, state.config.serialize());
}

void AppContext::notifyStateChanged() const {
    if (onStateChanged) {
        onStateChanged();
    }
}

void AppContext::notifyStatusChanged() const {
    if (onStatusChanged) {
        onStatusChanged();
    }
}

void AppContext::notifySessionChanged() const {
    if (onSessionChanged) {
        onSessionChanged();
    }
}

void AppContext::refreshHostStatus() {
    if (uiTestMode) {
        return;
    }
    if (controller) {
        controller->refresh();
    }
    hostSharing = Win32SunshineBackend::tryReadHostSharingState();
}

core::SunshineStatus AppContext::currentHostStatus() const {
    if (uiTestMode) {
        return testHostStatus;
    }
    return controller ? controller->lastStatus() : core::SunshineStatus{};
}

std::wstring AppContext::clientExecutable() const {
    const auto exists = [](const std::wstring& path) { return !path.empty() && fileExists(path); };
    const std::wstring custom = widen(state.config.clientPath);
    if (exists(custom)) {
        return custom;
    }
    const std::wstring candidates[] = {
        joinPath(state.clientDir, L"Moonlight.exe"),
        joinPath(state.appDir, L"Moonlight.exe"),
        joinPath(state.appDir, L"client\\Moonlight.exe"),
    };
    for (const std::wstring& candidate : candidates) {
        if (exists(candidate)) {
            return candidate;
        }
    }
    wchar_t buffer[MAX_PATH] = {};
    const DWORD length = SearchPathW(nullptr, L"Moonlight.exe", nullptr, MAX_PATH, buffer, nullptr);
    if (length > 0 && length < MAX_PATH) {
        return std::wstring(buffer, length);
    }
    return {};
}

std::wstring AppContext::defaultSharedFolder() const {
    return joinPath(getUserProfileDir(), L"Documents\\SecondDesk Share");
}

std::wstring AppContext::defaultHostSpoolFolder() const {
    return joinPath(state.configDir, L"remote-print-spool");
}

void moveControl(HWND control, const RECT& rect) {
    if (control == nullptr) {
        return;
    }
    MoveWindow(control, static_cast<int>(rect.left), static_cast<int>(rect.top),
               static_cast<int>(rect.right - rect.left), static_cast<int>(rect.bottom - rect.top), TRUE);
}

void showControl(HWND control, bool visible) {
    if (control != nullptr) {
        ShowWindow(control, visible ? SW_SHOW : SW_HIDE);
    }
}

HWND createButton(HWND parent,
                  int id,
                  const std::wstring& text,
                  ButtonKind kind,
                  bool checkable,
                  SurfaceBg surface) {
    const DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW;
    HWND button = CreateWindowExW(0, L"BUTTON", text.c_str(), style, 0, 0, 100, 32, parent,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                  GetModuleHandleW(nullptr), nullptr);
    if (button == nullptr) {
        return nullptr;
    }
    auto* data = new OwnerButtonData();
    data->kind = kind;
    data->surface = (kind == ButtonKind::Nav) ? SurfaceBg::Sidebar : surface;
    data->checkable = checkable;
    SetWindowSubclass(button, ownerButtonSubclassProc, kButtonSubclassId, reinterpret_cast<DWORD_PTR>(data));
    return button;
}

void setButtonChecked(HWND button, bool checked) {
    if (auto* data = fetchButtonData(button); data != nullptr && data->checked != checked) {
        data->checked = checked;
        InvalidateRect(button, nullptr, FALSE);
    }
}

bool isButtonChecked(HWND button) {
    const auto* data = fetchButtonData(button);
    return data != nullptr && data->checked;
}

void setButtonText(HWND button, const std::wstring& text) {
    if (button == nullptr) {
        return;
    }
    if (getEditText(button) != text) {
        SetWindowTextW(button, text.c_str());
        InvalidateRect(button, nullptr, FALSE);
    }
}

void setButtonKind(HWND button, ButtonKind kind) {
    if (auto* data = fetchButtonData(button); data != nullptr && data->kind != kind) {
        data->kind = kind;
        data->fontDpi = 0;  // re-create font if kind changes font metrics
        InvalidateRect(button, nullptr, FALSE);
    }
}

void setButtonSurface(HWND button, SurfaceBg surface) {
    if (auto* data = fetchButtonData(button); data != nullptr && data->surface != surface) {
        data->surface = surface;
        InvalidateRect(button, nullptr, FALSE);
    }
}

int measureButtonWidth(HWND button, UINT dpi, int minLogicalWidth) {
    const int minPx = scale(minLogicalWidth, dpi);
    OwnerButtonData* data = fetchButtonData(button);
    if (data == nullptr) {
        return std::max(minPx, scale(80, dpi));
    }
    ensureButtonFont(*data, dpi);
    const std::wstring text = getEditText(button);
    int textW = 0;
    if (!text.empty()) {
        HDC dc = GetDC(button);
        if (dc != nullptr) {
            HGDIOBJ oldFont = SelectObject(dc, data->font);
            RECT r{0, 0, 0, 0};
            DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &r,
                      DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            textW = static_cast<int>(r.right - r.left);
            SelectObject(dc, oldFont);
            ReleaseDC(button, dc);
        }
    }
    const int needed = textW + buttonChromeWidth(data->kind, dpi) + scale(10, dpi);
    return std::max(minPx, needed);
}

bool measureButtonTextFit(HWND button, UINT dpi, core::UiTextFitCheck& out) {
    OwnerButtonData* data = fetchButtonData(button);
    if (data == nullptr) {
        return true;
    }
    ensureButtonFont(*data, dpi);
    RECT rc{};
    GetClientRect(button, &rc);
    const RECT textRect = computeButtonTextRect(rc, data->kind, dpi);
    const std::wstring text = getEditText(button);
    out.kind = "button";
    out.text = narrow(text);
    out.availableWidth = std::max(0, static_cast<int>(textRect.right - textRect.left));
    out.availableHeight = std::max(0, static_cast<int>(textRect.bottom - textRect.top));
    out.measuredWidth = 0;
    out.measuredHeight = 0;
    if (text.empty()) {
        return true;
    }
    HDC dc = GetDC(button);
    if (dc != nullptr) {
        HGDIOBJ oldFont = SelectObject(dc, data->font);
        RECT measured{0, 0, 0, 0};
        DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &measured,
                  DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        out.measuredWidth = static_cast<int>(measured.right - measured.left);
        out.measuredHeight = static_cast<int>(measured.bottom - measured.top);
        SelectObject(dc, oldFont);
        ReleaseDC(button, dc);
    }
    return out.measuredWidth <= out.availableWidth && out.measuredHeight <= out.availableHeight;
}

void drawOwnerButton(const DRAWITEMSTRUCT& dis, UINT dpi) {
    HWND hwnd = dis.hwndItem;
    HDC dc = dis.hDC;
    RECT rc = dis.rcItem;
    if (hwnd == nullptr || dc == nullptr || rc.right <= rc.left || rc.bottom <= rc.top) {
        return;
    }
    OwnerButtonData* data = fetchButtonData(hwnd);
    if (data == nullptr) {
        return;
    }
    ensureButtonFont(*data, dpi);
    const ThemePalette& pal = activePalette();
    const bool enabled = (dis.itemState & ODS_DISABLED) == 0;
    const bool pressed = (dis.itemState & ODS_SELECTED) != 0 && enabled;
    const bool focused = (dis.itemState & ODS_FOCUS) != 0;
    const bool hot = data->hot && enabled;
    const std::wstring text = getEditText(hwnd);

    const COLORREF parentBg = resolveSurface(data->surface, pal);
    FillRect(dc, &rc, brush(parentBg));

    COLORREF fill = pal.panelElevated;
    COLORREF border = pal.border;
    COLORREF textColor = pal.text;
    int borderWidth = 1;
    int radius = scale(8, dpi);
    UINT textFormat = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    RECT textRect = computeButtonTextRect(rc, data->kind, dpi);

    switch (data->kind) {
        case ButtonKind::Primary:
            fill = !enabled ? pal.panelElevated : pressed ? pal.accentPressed : hot ? pal.accentHover : pal.accent;
            border = fill;
            textColor = enabled ? pal.accentText : pal.textDim;
            break;
        case ButtonKind::Secondary:
            fill = !enabled ? pal.panel : pressed ? pal.panel : hot ? pal.panelHover : pal.panelElevated;
            border = hot ? pal.borderStrong : pal.border;
            textColor = enabled ? pal.text : pal.textDim;
            break;
        case ButtonKind::Danger:
            fill = !enabled ? pal.panel : pressed ? pal.dangerPressed : hot ? pal.dangerHover : pal.danger;
            border = fill;
            textColor = enabled ? pal.accentText : pal.textDim;
            break;
        case ButtonKind::Ghost:
            fill = hot ? pal.panelHover : parentBg;
            border = hot ? pal.border : CLR_NONE;
            borderWidth = hot ? 1 : 0;
            textColor = enabled ? (hot ? pal.text : pal.textMuted) : pal.textDim;
            break;
        case ButtonKind::Nav:
            fill = data->checked ? pal.panel : (hot ? pal.panelHover : pal.sidebar);
            border = data->checked ? pal.border : CLR_NONE;
            borderWidth = data->checked ? 1 : 0;
            textColor = data->checked ? pal.text : (hot ? pal.text : pal.textMuted);
            textFormat = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
            break;
        case ButtonKind::Pill:
            radius = (rc.bottom - rc.top) / 2;
            fill = data->checked ? pal.accent : (hot ? pal.panelHover : pal.panelElevated);
            border = data->checked ? pal.accent : pal.border;
            textColor = data->checked ? pal.accentText : (enabled ? pal.text : pal.textDim);
            break;
        case ButtonKind::KeyRecord:
            fill = data->checked ? pal.accentSoft : (hot ? pal.panelHover : pal.input);
            border = data->checked ? pal.accent : (hot ? pal.borderStrong : pal.border);
            textColor = data->checked ? pal.accent : (enabled ? pal.text : pal.textDim);
            break;
        case ButtonKind::Switch: {
            fill = hot ? pal.panelHover : pal.panelElevated;
            border = data->checked ? pal.accent : pal.border;
            fillRoundedRect(dc, rc, radius, fill, border, 1);

            const int trackW = scale(34, dpi);
            const int trackH = scale(18, dpi);
            const int trackLeft = rc.left + scale(10, dpi);
            const int trackTop = (rc.top + rc.bottom - trackH) / 2;
            RECT track{trackLeft, trackTop, trackLeft + trackW, trackTop + trackH};
            const COLORREF trackFill = data->checked ? pal.accent : pal.borderStrong;
            fillRoundedRect(dc, track, trackH / 2, trackFill, trackFill, 0);

            const int knob = trackH - scale(4, dpi);
            const int knobX = data->checked ? (track.right - knob - scale(2, dpi)) : (track.left + scale(2, dpi));
            const int knobY = track.top + scale(2, dpi);
            RECT knobRect{knobX, knobY, knobX + knob, knobY + knob};
            fillRoundedRect(dc, knobRect, knob / 2, RGB(255, 255, 255), RGB(255, 255, 255), 0);

            textFormat = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
            drawTextLine(dc, text, textRect, enabled ? pal.text : pal.textDim, data->font, textFormat);
            if (focused) {
                RECT f = rc;
                InflateRect(&f, -scale(2, dpi), -scale(2, dpi));
                fillRoundedRect(dc, f, std::max(2, radius - scale(2, dpi)), CLR_NONE, pal.focusRing, 2);
            }
            return;
        }
        case ButtonKind::Checkbox: {
            fillRoundedRect(dc, rc, scale(6, dpi), hot ? pal.panelHover : pal.panel, CLR_NONE, 0);
            const int box = scale(18, dpi);
            const int bx = rc.left + scale(6, dpi);
            const int by = (rc.top + rc.bottom - box) / 2;
            RECT boxRect{bx, by, bx + box, by + box};
            fillRoundedRect(dc, boxRect, scale(4, dpi), data->checked ? pal.accent : pal.input,
                            data->checked ? pal.accent : pal.borderStrong, 1);
            if (data->checked) {
                HPEN pen = CreatePen(PS_SOLID, std::max(1, scale(2, dpi)), pal.accentText);
                HGDIOBJ oldPen = SelectObject(dc, pen);
                MoveToEx(dc, bx + scale(4, dpi), by + box / 2, nullptr);
                LineTo(dc, bx + box / 2 - scale(1, dpi), by + box - scale(5, dpi));
                LineTo(dc, bx + box - scale(4, dpi), by + scale(5, dpi));
                SelectObject(dc, oldPen);
                DeleteObject(pen);
            }
            textFormat = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
            drawTextLine(dc, text, textRect, enabled ? pal.text : pal.textDim, data->font, textFormat);
            if (focused) {
                RECT f = rc;
                InflateRect(&f, -scale(1, dpi), -scale(1, dpi));
                fillRoundedRect(dc, f, scale(6, dpi), CLR_NONE, pal.focusRing, 2);
            }
            return;
        }
    }

    fillRoundedRect(dc, rc, radius, fill, border, borderWidth);
    if (data->kind == ButtonKind::Nav && data->checked) {
        RECT bar{rc.left + scale(3, dpi), rc.top + scale(8, dpi), rc.left + scale(6, dpi),
                 rc.bottom - scale(8, dpi)};
        fillRoundedRect(dc, bar, scale(2, dpi), pal.accent, CLR_NONE, 0);
    }
    drawTextLine(dc, text, textRect, textColor, data->font, textFormat);
    if (focused) {
        RECT f = rc;
        InflateRect(&f, -scale(2, dpi), -scale(2, dpi));
        fillRoundedRect(dc, f, std::max(2, radius - scale(2, dpi)), CLR_NONE, pal.focusRing, 2);
    }
}

HWND createEdit(HWND parent, int id, HFONT font, const std::wstring& text) {
    HWND edit = CreateWindowExW(0, L"EDIT", text.c_str(),
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, 0, 0, 100, 28,
                                parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                GetModuleHandleW(nullptr), nullptr);
    if (edit != nullptr) {
        applyEditThemeAndFont(edit, font, isDarkTheme());
    }
    return edit;
}

void applyEditThemeAndFont(HWND edit, HFONT font, bool dark) {
    if (edit == nullptr) {
        return;
    }
    if (font != nullptr) {
        SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }
    SetWindowTheme(edit, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    InvalidateRect(edit, nullptr, TRUE);
}

std::wstring getEditText(HWND edit) {
    if (edit == nullptr) {
        return {};
    }
    const int length = GetWindowTextLengthW(edit);
    if (length <= 0) {
        return {};
    }
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(edit, text.data(), length + 1);
    text.resize(copied > 0 ? static_cast<std::size_t>(copied) : 0);
    return text;
}

void setEditText(HWND edit, const std::wstring& text) {
    if (edit != nullptr) {
        SetWindowTextW(edit, text.c_str());
    }
}

std::wstring trimWideText(const std::wstring& text) {
    std::size_t begin = 0;
    while (begin < text.size() && std::iswspace(text[begin]) != 0) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin && std::iswspace(text[end - 1]) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

bool parseLongText(const std::wstring& text, long& out) {
    const std::wstring trimmed = trimWideText(text);
    if (trimmed.empty()) {
        return false;
    }
    errno = 0;
    wchar_t* end = nullptr;
    const long value = std::wcstol(trimmed.c_str(), &end, 10);
    if (end == trimmed.c_str() || *end != L'\0' || errno == ERANGE) {
        return false;
    }
    out = value;
    return true;
}

std::wstring pickFileDialog(HWND owner, const wchar_t* title, const wchar_t* filter) {
    wchar_t buffer[MAX_PATH * 2] = {};
    OPENFILENAMEW info{};
    info.lStructSize = sizeof(info);
    info.hwndOwner = owner;
    info.lpstrFilter = filter;
    info.lpstrFile = buffer;
    info.nMaxFile = static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]));
    info.lpstrTitle = title;
    info.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&info)) {
        return {};
    }
    return std::wstring(buffer);
}

bool View::create(HWND parent, HINSTANCE instance) {
    hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, kViewClassName, L"",
                            WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 100, 100,
                            parent, nullptr, instance, this);
    return hwnd_ != nullptr;
}

void View::show(bool visible) {
    if (hwnd_ != nullptr) {
        ShowWindow(hwnd_, visible ? SW_SHOW : SW_HIDE);
    }
}

void View::relayout() {
    if (hwnd_ == nullptr) {
        return;
    }
    RECT client{};
    GetClientRect(hwnd_, &client);
    onLayout(client);
}

void View::notifyActivated() {
    onActivated();
    relayout();
    if (hwnd_ != nullptr) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void View::notifyStatusUpdated() {
    onStatusUpdated();
    if (hwnd_ != nullptr) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void View::notifyStateChanged() {
    onStateChanged();
    relayout();
    if (hwnd_ != nullptr) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void View::notifySessionChanged() {
    onSessionChanged();
    if (hwnd_ != nullptr) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void View::notifyThemeChanged() {
    onThemeChanged();
    if (hwnd_ != nullptr) {
        InvalidateRect(hwnd_, nullptr, TRUE);
    }
}

void View::notifyDpiChanged() {
    onDpiChanged();
    relayout();
    if (hwnd_ != nullptr) {
        InvalidateRect(hwnd_, nullptr, TRUE);
    }
}

LRESULT View::handleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCCREATE:
            hwnd_ = wp != 0 ? reinterpret_cast<HWND>(wp) : nullptr;
            return TRUE;
        case WM_CREATE:
            onCreate();
            return 0;
        case WM_NCDESTROY: {
            HWND hwnd = hwnd_;
            hwnd_ = nullptr;
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            onLayout(RECT{0, 0, LOWORD(lp), HIWORD(lp)});
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_PRINTCLIENT: {
            HDC target = reinterpret_cast<HDC>(wp);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            if (target != nullptr && rc.right > 0 && rc.bottom > 0) {
                FillRect(target, &rc, brush(activePalette().background));
                onPaint(target, rc);
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC target = BeginPaint(hwnd_, &ps);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            if (rc.right > 0 && rc.bottom > 0) {
                HDC memory = CreateCompatibleDC(target);
                HBITMAP bitmap = CreateCompatibleBitmap(target, rc.right, rc.bottom);
                HGDIOBJ oldBitmap = SelectObject(memory, bitmap);
                FillRect(memory, &rc, brush(activePalette().background));
                onPaint(memory, rc);
                BitBlt(target, 0, 0, rc.right, rc.bottom, memory, 0, 0, SRCCOPY);
                SelectObject(memory, oldBitmap);
                DeleteObject(bitmap);
                DeleteDC(memory);
            }
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_DRAWITEM: {
            const auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
            if (dis != nullptr && dis->CtlType == ODT_BUTTON) {
                drawOwnerButton(*dis, app_.dpi);
                return TRUE;
            }
            break;
        }
        case WM_COMMAND:
            if (onCommand(LOWORD(wp), HIWORD(wp), reinterpret_cast<HWND>(lp))) {
                return 0;
            }
            break;
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wp);
            const ThemePalette& pal = activePalette();
            SetTextColor(dc, pal.text);
            SetBkColor(dc, pal.input);
            return reinterpret_cast<LRESULT>(brush(pal.input));
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

// ---------------------------------------------------------------------------
// Main Window (exposed internally via SecondDeskMainWindow for runUiTest too)
// ---------------------------------------------------------------------------

class SecondDeskMainWindow {
public:
    explicit SecondDeskMainWindow(AppContext& app) : app_(app) {}

    bool create(HINSTANCE instance, int showCommand);
    HWND hwnd() const { return hwnd_; }
    int activeViewIndex() const { return activeView_; }
    View* activeView() const {
        return (activeView_ >= 0 && activeView_ < static_cast<int>(views_.size()))
                   ? views_[static_cast<std::size_t>(activeView_)].get()
                   : nullptr;
    }
    const std::vector<HWND>& navButtons() const { return navButtons_; }
    void applyThemeAndScale(bool dark, UINT dpi, int clientWidth, int clientHeight);
    void selectView(int index);
    LRESULT handleMessage(UINT msg, WPARAM wp, LPARAM lp);

private:
    friend LRESULT CALLBACK mainWindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    void layoutChildren();
    void refreshAllViews();
    void refreshStatus();
    void refreshSession();
    void paint(HDC dc, const RECT& client);

    AppContext& app_;
    HWND hwnd_ = nullptr;
    std::vector<std::unique_ptr<View>> views_;
    std::vector<HWND> navButtons_;
    int activeView_ = 0;
};

LRESULT CALLBACK mainWindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
        auto* self = static_cast<SecondDeskMainWindow*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    }
    auto* self = reinterpret_cast<SecondDeskMainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self != nullptr) {
        return self->handleMessage(msg, wp, lp);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool SecondDeskMainWindow::create(HINSTANCE instance, int showCommand) {
    registerViewClass(instance);

    WNDCLASSEXW mainClass{};
    mainClass.cbSize = sizeof(mainClass);
    mainClass.style = CS_HREDRAW | CS_VREDRAW;
    mainClass.lpfnWndProc = mainWindowProc;
    mainClass.hInstance = instance;
    mainClass.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    mainClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    mainClass.lpszClassName = kMainClassName;
    RegisterClassExW(&mainClass);

    RECT desired{0, 0, scale(kLogicalWindowWidth, app_.dpi), scale(kLogicalWindowHeight, app_.dpi)};
    const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    AdjustWindowRectEx(&desired, style, FALSE, 0);
    const int width = desired.right - desired.left;
    const int height = desired.bottom - desired.top;

    hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, kMainClassName, L"SecondDesk", style, CW_USEDEFAULT,
                            CW_USEDEFAULT, width, height, nullptr, nullptr, instance, this);
    if (hwnd_ == nullptr) {
        return false;
    }
    if (!app_.uiTestMode) {
        RECT windowRect{};
        GetWindowRect(hwnd_, &windowRect);
        const int ww = windowRect.right - windowRect.left;
        const int wh = windowRect.bottom - windowRect.top;
        const int sw = GetSystemMetrics(SM_CXSCREEN);
        const int sh = GetSystemMetrics(SM_CYSCREEN);
        SetWindowPos(hwnd_, nullptr, std::max(0, (sw - ww) / 2), std::max(0, (sh - wh) / 2), 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER);
    }
    ShowWindow(hwnd_, showCommand);
    UpdateWindow(hwnd_);
    return true;
}

void SecondDeskMainWindow::applyThemeAndScale(bool dark, UINT dpi, int clientWidth, int clientHeight) {
    setActiveTheme(dark);
    app_.dpi = dpi;
    app_.fonts.create(dpi);
    setWindowDarkMode(hwnd_, dark);

    RECT desired{0, 0, clientWidth, clientHeight};
    AdjustWindowRectEx(&desired, static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE)), FALSE, 0);
    SetWindowPos(hwnd_, nullptr, 0, 0, desired.right - desired.left, desired.bottom - desired.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

    layoutChildren();
    for (const auto& view : views_) {
        view->notifyThemeChanged();
        view->notifyDpiChanged();
    }
    for (HWND nav : navButtons_) {
        InvalidateRect(nav, nullptr, TRUE);
    }
    InvalidateRect(hwnd_, nullptr, TRUE);
    UpdateWindow(hwnd_);
}

LRESULT SecondDeskMainWindow::handleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCCREATE:
            return TRUE;
        case WM_CREATE: {
            app_.mainWindow = hwnd_;
            setWindowDarkMode(hwnd_, isDarkTheme());
            static const wchar_t* kLabels[kNavCount] = {L"Computers", L"This PC", L"Settings"};
            for (int i = 0; i < kNavCount; ++i) {
                navButtons_.push_back(
                    createButton(hwnd_, kIdNavBase + i, kLabels[i], ButtonKind::Nav, true, SurfaceBg::Sidebar));
            }
            views_.push_back(createComputersView(app_));
            views_.push_back(createThisPcView(app_));
            views_.push_back(createSettingsView(app_));
            for (const auto& view : views_) {
                view->create(hwnd_, app_.instance);
            }
            app_.onStateChanged = [this]() { refreshAllViews(); };
            app_.onStatusChanged = [this]() { refreshStatus(); };
            app_.onSessionChanged = [this]() { refreshSession(); };
            selectView(kNavComputers);
            layoutChildren();
            if (!app_.uiTestMode) {
                SetTimer(hwnd_, 1, 4000, nullptr);
                PostMessageW(hwnd_, kMsgRefreshStatus, 0, 0);
            }
            return 0;
        }
        case WM_SIZE:
            layoutChildren();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lp);
            if (app_.uiTestMode) {
                info->ptMinTrackSize.x = 600;
                info->ptMinTrackSize.y = 400;
                info->ptMaxTrackSize.x = 3200;
                info->ptMaxTrackSize.y = 2400;
            } else {
                info->ptMinTrackSize.x = scale(940, app_.dpi);
                info->ptMinTrackSize.y = scale(640, app_.dpi);
            }
            return 0;
        }
        case WM_DPICHANGED: {
            if (app_.uiTestMode) {
                return 0;
            }
            const UINT newDpi = HIWORD(wp);
            if (newDpi != 0) {
                app_.dpi = newDpi;
                app_.fonts.create(newDpi);
            }
            const auto* suggested = reinterpret_cast<const RECT*>(lp);
            if (suggested != nullptr) {
                SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left, suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            layoutChildren();
            for (const auto& view : views_) {
                view->notifyDpiChanged();
            }
            InvalidateRect(hwnd_, nullptr, TRUE);
            return 0;
        }
        case WM_SETTINGCHANGE: {
            if (!app_.uiTestMode) {
                const bool dark = detectWindowsDarkTheme();
                if (dark != isDarkTheme()) {
                    setActiveTheme(dark);
                    setWindowDarkMode(hwnd_, dark);
                    for (const auto& view : views_) {
                        view->notifyThemeChanged();
                    }
                    InvalidateRect(hwnd_, nullptr, TRUE);
                }
            }
            return 0;
        }
        case WM_DRAWITEM: {
            const auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
            if (dis != nullptr && dis->CtlType == ODT_BUTTON) {
                drawOwnerButton(*dis, app_.dpi);
                return TRUE;
            }
            break;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PRINTCLIENT: {
            HDC dc = reinterpret_cast<HDC>(wp);
            RECT client{};
            GetClientRect(hwnd_, &client);
            if (dc != nullptr) {
                paint(dc, client);
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd_, &ps);
            RECT client{};
            GetClientRect(hwnd_, &client);
            paint(dc, client);
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_COMMAND: {
            const int id = LOWORD(wp);
            if (id >= kIdNavBase && id < kIdNavBase + kNavCount) {
                selectView(id - kIdNavBase);
                return 0;
            }
            return 0;
        }
        case WM_TIMER:
            if (wp == 1 && !app_.uiTestMode) {
                refreshStatus();
            }
            return 0;
        case kMsgRefreshStatus:
            refreshStatus();
            return 0;
        case kMsgAwayUpdated:
            for (const auto& view : views_) {
                view->notifyStatusUpdated();
            }
            return 0;
        case kMsgServiceLine: {
            std::unique_ptr<std::string> line(reinterpret_cast<std::string*>(lp));
            if (line && app_.session.tracker.applyClientLine(*line)) {
                refreshSession();
            }
            return 0;
        }
        case kMsgStreamEnded: {
            app_.session.helpers.stopAll();
            app_.session.running = false;
            app_.session.driveToken.clear();
            app_.session.printToken.clear();
            app_.session.tracker.endSession();
            if (app_.closingHiddenForStream) {
                DestroyWindow(hwnd_);
            } else {
                refreshSession();
            }
            return 0;
        }
        case kMsgPairEnded: {
            // Moonlight ends the same way after success, a wrong PIN, and Cancel. Listing
            // the apps works only when the other PC accepted this one.
            if (wp == 0 && !app_.pairing.checking) {
                const core::SavedComputer* pc =
                    app_.state.config.computers.find(app_.pairing.computerId);
                const std::wstring exe = app_.clientExecutable();
                std::wstring error;
                if (pc != nullptr && !exe.empty() &&
                    app_.pairing.runner.start(exe, {L"list", widen(pc->address)}, directoryOf(exe),
                                              hwnd_, kMsgPairEnded, error)) {
                    app_.pairing.checking = true;
                    refreshSession();
                    return 0;
                }
            }
            if (wp == 0 && app_.pairing.checking) {
                app_.state.config.computers.markPaired(app_.pairing.computerId, true);
                app_.saveState();
            } else {
                app_.pairing.problem = L"Pairing was not completed. Click Pair to try again.";
            }
            app_.pairing.checking = false;
            app_.pairing.running = false;
            app_.pairing.pin.clear();
            refreshAllViews();
            refreshSession();
            return 0;
        }
        case WM_CLOSE:
            app_.saveState();
            // Closing the window during a stream asks nothing and keeps the stream
            // (and its helpers) alive until the stream exits.
            if (!app_.uiTestMode && app_.session.running) {
                app_.closingHiddenForStream = true;
                ShowWindow(hwnd_, SW_HIDE);
                return 0;
            }
            DestroyWindow(hwnd_);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd_, 1);
            app_.pairing.runner.cancel();
            app_.session.helpers.stopAll();
            app_.hostHelpers.printJob.stopAll();
            app_.hostHelpers.micJob.stopAll();
            if (!app_.uiTestMode) {
                PostQuitMessage(0);
            }
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            return DefWindowProcW(hwnd_, msg, wp, lp);
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

void SecondDeskMainWindow::layoutChildren() {
    if (hwnd_ == nullptr) {
        return;
    }
    RECT client{};
    GetClientRect(hwnd_, &client);
    const UINT dpi = app_.dpi;
    const int headerHeight = scale(kLogicalHeaderHeight, dpi);
    const int sidebarWidth = scale(kLogicalSidebarWidth, dpi);
    const int navLeft = scale(12, dpi);
    const int navWidth = std::max(1, sidebarWidth - navLeft * 2);
    const int navTop = headerHeight + scale(16, dpi);
    const int navHeight = scale(40, dpi);
    const int navGap = scale(8, dpi);

    for (std::size_t i = 0; i < navButtons_.size(); ++i) {
        MoveWindow(navButtons_[i], navLeft, navTop + static_cast<int>(i) * (navHeight + navGap),
                   navWidth, navHeight, TRUE);
    }

    const int contentW = std::max(1, static_cast<int>(client.right) - sidebarWidth);
    const int contentH = std::max(1, static_cast<int>(client.bottom) - headerHeight);
    for (const auto& view : views_) {
        if (view->hwnd() != nullptr) {
            MoveWindow(view->hwnd(), sidebarWidth, headerHeight, contentW, contentH, TRUE);
        }
    }
}

void SecondDeskMainWindow::selectView(int index) {
    if (index < 0 || index >= static_cast<int>(views_.size())) {
        return;
    }
    activeView_ = index;
    for (int i = 0; i < static_cast<int>(views_.size()); ++i) {
        views_[static_cast<std::size_t>(i)]->show(i == index);
    }
    for (int i = 0; i < static_cast<int>(navButtons_.size()); ++i) {
        setButtonChecked(navButtons_[static_cast<std::size_t>(i)], i == index);
    }
    views_[static_cast<std::size_t>(index)]->notifyActivated();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SecondDeskMainWindow::refreshAllViews() {
    for (const auto& view : views_) {
        view->notifyStateChanged();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SecondDeskMainWindow::refreshStatus() {
    app_.refreshHostStatus();
    for (const auto& view : views_) {
        view->notifyStatusUpdated();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SecondDeskMainWindow::refreshSession() {
    for (const auto& view : views_) {
        view->notifySessionChanged();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SecondDeskMainWindow::paint(HDC dc, const RECT& client) {
    const UINT dpi = app_.dpi;
    const ThemePalette& pal = activePalette();
    const int headerHeight = scale(kLogicalHeaderHeight, dpi);
    const int sidebarWidth = scale(kLogicalSidebarWidth, dpi);

    FillRect(dc, &client, brush(pal.background));
    RECT sidebar{0, 0, sidebarWidth, client.bottom};
    FillRect(dc, &sidebar, brush(pal.sidebar));
    RECT header{0, 0, client.right, headerHeight};
    FillRect(dc, &header, brush(pal.sidebar));

    HPEN pen = CreatePen(PS_SOLID, 1, pal.border);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    MoveToEx(dc, sidebarWidth - 1, 0, nullptr);
    LineTo(dc, sidebarWidth - 1, client.bottom);
    MoveToEx(dc, sidebarWidth, headerHeight - 1, nullptr);
    LineTo(dc, client.right, headerHeight - 1);
    SelectObject(dc, oldPen);
    DeleteObject(pen);

    RECT brandRect{scale(18, dpi), scale(10, dpi), sidebarWidth - scale(10, dpi), scale(48, dpi)};
    drawTextLine(dc, L"SecondDesk", brandRect, pal.text, app_.fonts.get(FontRole::Title),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    RECT versionRect{scale(18, dpi), client.bottom - scale(34, dpi), sidebarWidth - scale(10, dpi),
                     client.bottom - scale(12, dpi)};
    drawTextLine(dc, L"SecondDesk 0.2", versionRect, pal.textDim, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Header: plain status pill (no engine names)
    const core::SunshineStatus hostStatus = app_.currentHostStatus();
    COLORREF dotColor = pal.textDim;
    std::wstring statusLabel;
    if (app_.session.running) {
        dotColor = pal.success;
        statusLabel = L"Connected to " + widen(app_.session.computerName);
    } else if (hostStatus.health == core::SunshineHealth::Ready) {
        dotColor = pal.success;
        statusLabel = L"This PC: Ready for connections";
    } else if (hostStatus.health == core::SunshineHealth::WebUiUnreachable ||
               hostStatus.service == core::ServiceState::StartPending) {
        dotColor = pal.warning;
        statusLabel = L"This PC: Starting up";
    } else if (hostStatus.service == core::ServiceState::NotFound) {
        dotColor = pal.textDim;
        statusLabel = L"Connect mode";
    } else {
        dotColor = pal.textDim;
        statusLabel = L"This PC: Connections off";
    }

    HFONT smallFont = app_.fonts.get(FontRole::SmallBold);
    RECT statusRect{sidebarWidth + scale(24, dpi), scale(14, dpi), client.right - scale(24, dpi),
                    headerHeight - scale(14, dpi)};
    HGDIOBJ oldFont = SelectObject(dc, smallFont);
    RECT measure{0, 0, 0, 0};
    DrawTextW(dc, statusLabel.c_str(), static_cast<int>(statusLabel.size()), &measure,
              DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, oldFont);

    const int textW = measure.right - measure.left;
    const int textRight = statusRect.right;
    const int textLeft = std::max(static_cast<int>(statusRect.left) + scale(20, dpi), textRight - textW);
    drawTextLine(dc, statusLabel, RECT{textLeft, statusRect.top, textRight, statusRect.bottom},
                 pal.textMuted, smallFont, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    const int dotSize = scale(10, dpi);
    const int dotY = (statusRect.top + statusRect.bottom - dotSize) / 2;
    RECT dot{textLeft - scale(16, dpi), dotY, textLeft - scale(16, dpi) + dotSize, dotY + dotSize};
    fillRoundedRect(dc, dot, dotSize / 2, dotColor, dotColor, 0);
}

namespace {

void loadState(AppContext& app) {
    LauncherState& state = app.state;
    state.appDir = directoryOf(selfExecutablePath());
    state.toolsDir = joinPath(state.appDir, L"tools");
    state.clientDir = joinPath(state.appDir, L"client");
    state.licensesDir = joinPath(state.appDir, L"licenses");
    state.configDir = joinPath(getLocalAppDataDir(), L"SecondDesk");
    state.configFile = joinPath(state.configDir, L"launcher.ini");

    bool roleResolved = false;
    wchar_t roleBuffer[64] = {};
    DWORD roleSize = sizeof(roleBuffer);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\SecondDesk", L"Role", RRF_RT_REG_SZ, nullptr, roleBuffer,
                     &roleSize) == ERROR_SUCCESS) {
        if (const auto parsed = core::parseInstallRole(narrow(roleBuffer)); parsed.has_value()) {
            state.role = *parsed;
            roleResolved = true;
        }
    }
    if (!roleResolved) {
        const bool hasClient = fileExists(joinPath(state.clientDir, L"Moonlight.exe")) ||
                               fileExists(joinPath(state.appDir, L"Moonlight.exe"));
        const bool hasHost = fileExists(joinPath(getProgramFilesDir(), L"Sunshine\\sunshine.exe")) ||
                             fileExists(joinPath(state.appDir, L"host\\sunshine\\sunshine.exe"));
        if (hasClient && !hasHost) {
            state.role = core::InstallRole::ClientOnly;
        } else if (hasHost && !hasClient) {
            state.role = core::InstallRole::HostOnly;
        } else {
            state.role = core::InstallRole::Workstation;
        }
    }

    std::string text;
    if (!readUtf8File(state.configFile, text)) {
        return;
    }
    std::string loadErr;
    if (!state.config.loadFromString(text, &loadErr)) {
        state.loadWarning = widen(loadErr);
    }
    if (state.config.migrated) {
        app.saveState();
    }
}

}  // namespace


int runLauncher(HINSTANCE instance, int showCommand) {
    AppContext app;
    app.instance = instance;
    setActiveTheme(detectWindowsDarkTheme());
    UINT dpi = GetDpiForSystem();
    if (dpi == 0) {
        dpi = 96;
    }
    app.dpi = dpi;
    app.fonts.create(dpi);
    loadState(app);

    SecondDeskMainWindow mainWindow(app);
    if (!mainWindow.create(instance, showCommand)) {
        return 1;
    }

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if ((message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN) &&
            mainWindow.activeView() != nullptr && mainWindow.activeView()->isRecordingShortcut()) {
            if (mainWindow.activeView()->handleShortcutKeyDown(message.wParam, message.lParam)) {
                continue;
            }
        }
        if (IsDialogMessageW(mainWindow.hwnd(), &message)) {
            continue;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}

int runUiTest(HINSTANCE instance, const std::wstring& outputDir) {
    AppContext app;
    app.instance = instance;
    app.uiTestMode = true;
    app.dpi = 96;
    setActiveTheme(true);
    app.fonts.create(app.dpi);

    // Deterministic sample data; NEVER reads or writes user launcher.ini.
    app.state.appDir = directoryOf(selfExecutablePath());
    app.state.toolsDir = joinPath(app.state.appDir, L"tools");
    app.state.clientDir = joinPath(app.state.appDir, L"client");
    app.state.licensesDir = joinPath(app.state.appDir, L"licenses");
    app.state.config.sharedFolderPath = "C:\\Users\\Demo\\Documents\\SecondDesk Share";
    app.state.config.hostSpoolDir = "C:\\Users\\Demo\\AppData\\Local\\SecondDesk\\remote-print-spool";
    app.state.config.displayMode = core::DisplayMode::Separate;
    app.state.config.enableSharedFolder = true;
    app.state.config.enablePrinter = true;
    app.state.config.enableMicrophone = false;

    std::string id1;
    std::string id2;
    std::string id3;
    app.state.config.computers.add("Office Desktop", "192.168.1.40", &id1, nullptr);
    app.state.config.computers.markPaired(id1, true);
    app.state.config.computers.markUsed(id1, "2026-12-30 09:40");
    app.state.config.computers.add("Studio Workstation", "192.168.1.85", &id2, nullptr);
    app.state.config.computers.markPaired(id2, false);
    app.state.config.computers.add("Home Server", "home-pc.local", &id3, nullptr);
    app.state.config.computers.markPaired(id3, true);
    app.state.config.computers.markUsed(id3, "2026-12-29 18:10");

    app.session.running = true;
    app.session.computerId = id1;
    app.session.computerName = "Office Desktop";
    app.session.driveToken = "sample-drive-token-0123456789abcdef";
    app.session.printToken = "sample-print-token-fedcba9876543210";
    app.session.tracker.beginSession(true, true, false);
    app.session.tracker.applyClientLine("PRODUCTIVITY_SERVICE drive ready");
    app.session.tracker.applyClientLine("PRODUCTIVITY_SERVICE print ready");

    app.testHostStatus.service = core::ServiceState::Running;
    app.testHostStatus.httpsReachable = true;
    app.testHostStatus.health = core::SunshineHealth::Ready;
    core::HostSharingState sampleSharing;
    sampleSharing.drive = true;
    sampleSharing.print = true;
    sampleSharing.mic = true;
    app.hostSharing = sampleSharing;
    app.hostHelpers.printRunning = false;
    app.hostHelpers.micRunning = false;

    SecondDeskMainWindow mainWindow(app);
    if (!mainWindow.create(instance, SW_SHOWNOACTIVATE)) {
        return 1;
    }
    UiTestCallbacks cb;
    cb.mainHwnd = mainWindow.hwnd();
    cb.navButtons = mainWindow.navButtons();
    cb.activeViewIndex = [&mainWindow]() { return mainWindow.activeViewIndex(); };
    cb.activeView = [&mainWindow]() { return mainWindow.activeView(); };
    cb.applyThemeAndScale = [&mainWindow](bool dark, UINT dpi, int w, int h) {
        mainWindow.applyThemeAndScale(dark, dpi, w, h);
    };
    const int result = executeUiTestSuite(cb, outputDir);
    DestroyWindow(mainWindow.hwnd());
    return result;
}

}  // namespace seconddesk::win32
