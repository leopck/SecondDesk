#include "win32/win32_ui.h"
#include "win32/win32_ui_internal.h"

#include <commdlg.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <uxtheme.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cwctype>

namespace seconddesk::win32 {
namespace {

constexpr wchar_t kMainClassName[] = L"SecondDeskMainWindow";
constexpr wchar_t kViewClassName[] = L"SecondDeskView";
constexpr wchar_t kButtonClassName[] = L"SecondDeskButton";
constexpr wchar_t kPromptClassName[] = L"SecondDeskPromptWindow";
constexpr int kPromptEditId = 701;
constexpr int kPromptOkId = 702;
constexpr int kPromptCancelId = 703;

struct ButtonState {
    ButtonKind kind = ButtonKind::Secondary;
    bool checkable = false;
    bool checked = false;
    bool hot = false;
    bool pressed = false;
    bool tracking = false;
    COLORREF parentBg = theme::kBackground;
    std::wstring text;
    HFONT font = nullptr;
    UINT fontDpi = 0;
};

void ensureButtonFont(HWND hwnd, ButtonState& state) {
    const UINT dpi = windowDpi(hwnd);
    if (state.font != nullptr && state.fontDpi == dpi) {
        return;
    }
    if (state.font != nullptr) {
        DeleteObject(state.font);
        state.font = nullptr;
    }
    int pixelHeight = 15;
    int weight = FW_NORMAL;
    switch (state.kind) {
        case ButtonKind::Primary:
        case ButtonKind::Secondary:
        case ButtonKind::Danger:
            pixelHeight = 15;
            weight = FW_SEMIBOLD;
            break;
        case ButtonKind::Ghost:
            pixelHeight = 14;
            weight = FW_NORMAL;
            break;
        case ButtonKind::Nav:
            pixelHeight = 15;
            weight = FW_SEMIBOLD;
            break;
        case ButtonKind::Pill:
            pixelHeight = 13;
            weight = FW_SEMIBOLD;
            break;
        case ButtonKind::Checkbox:
            pixelHeight = 14;
            weight = FW_NORMAL;
            break;
        case ButtonKind::Row:
            pixelHeight = 13;
            weight = FW_NORMAL;
            break;
    }
    state.font = CreateFontW(-scale(pixelHeight, dpi), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    state.fontDpi = dpi;
}

void performButtonClick(HWND hwnd, ButtonState& state) {
    if (state.checkable) {
        state.checked = !state.checked;
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    PostMessageW(GetParent(hwnd), WM_COMMAND,
                 MAKEWPARAM(GetDlgCtrlID(hwnd), BN_CLICKED), reinterpret_cast<LPARAM>(hwnd));
}

void paintButton(HWND hwnd, HDC dc, ButtonState& state) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        return;
    }
    ensureButtonFont(hwnd, state);
    const UINT dpi = windowDpi(hwnd);
    const bool enabled = IsWindowEnabled(hwnd) != FALSE;
    const bool focused = GetFocus() == hwnd;
    const bool hot = state.hot && enabled;
    const bool pressed = state.pressed && enabled;

    FillRect(dc, &rc, brush(state.parentBg));

    COLORREF fill = state.parentBg;
    COLORREF border = CLR_NONE;
    COLORREF textColor = theme::kText;
    int borderWidth = 0;
    int radius = scale(8, dpi);
    UINT textFormat = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    RECT textRect = rc;
    InflateRect(&textRect, -scale(8, dpi), 0);

    switch (state.kind) {
        case ButtonKind::Primary:
            fill = !enabled ? theme::kPanel : pressed ? theme::kAccentPressed : hot ? theme::kAccentHover : theme::kAccent;
            border = fill;
            borderWidth = 1;
            textColor = enabled ? RGB(255, 255, 255) : theme::kTextDim;
            break;
        case ButtonKind::Secondary:
            fill = !enabled ? theme::kPanel : pressed ? theme::kPanel : hot ? theme::kPanelHover : theme::kPanelElevated;
            border = hot ? theme::kBorderStrong : theme::kBorder;
            borderWidth = 1;
            textColor = enabled ? theme::kText : theme::kTextDim;
            break;
        case ButtonKind::Danger:
            fill = !enabled ? theme::kPanel
                            : pressed ? RGB(150, 60, 66) : hot ? RGB(160, 64, 70) : RGB(120, 48, 54);
            border = theme::kDanger;
            borderWidth = 1;
            textColor = enabled ? RGB(255, 255, 255) : theme::kTextDim;
            break;
        case ButtonKind::Ghost:
            fill = hot ? theme::kPanelElevated : state.parentBg;
            border = CLR_NONE;
            textColor = enabled ? (hot ? theme::kText : theme::kTextMuted) : theme::kTextDim;
            break;
        case ButtonKind::Nav:
            fill = state.checked ? theme::kPanelElevated : (hot ? RGB(27, 31, 43) : theme::kSidebar);
            border = CLR_NONE;
            textColor = state.checked ? theme::kText : (hot ? theme::kText : theme::kTextMuted);
            textFormat = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
            textRect.left += scale(8, dpi);
            break;
        case ButtonKind::Pill:
            radius = rc.bottom / 2;
            fill = state.checked ? theme::kAccent : (hot ? theme::kPanelHover : theme::kPanelElevated);
            border = state.checked ? theme::kAccent : theme::kBorder;
            borderWidth = 1;
            textColor = state.checked ? RGB(255, 255, 255) : (enabled ? theme::kText : theme::kTextDim);
            break;
        case ButtonKind::Checkbox: {
            const int boxSize = scale(18, dpi);
            const int boxLeft = rc.left + scale(10, dpi);
            const int boxTop = (rc.top + rc.bottom - boxSize) / 2;
            RECT box{boxLeft, boxTop, boxLeft + boxSize, boxTop + boxSize};
            const COLORREF boxFill = state.checked ? theme::kAccent : theme::kInput;
            const COLORREF boxBorder = state.checked ? theme::kAccent : (hot ? theme::kBorderStrong : theme::kBorder);
            fillRoundedRect(dc, box, scale(4, dpi), boxFill, boxBorder, 1);
            if (state.checked) {
                HPEN pen = CreatePen(PS_SOLID, std::max(1, scale(2, dpi)), RGB(255, 255, 255));
                HGDIOBJ oldPen = SelectObject(dc, pen);
                const int midX = (box.left + box.right) / 2;
                MoveToEx(dc, box.left + scale(4, dpi), boxTop + boxSize / 2, nullptr);
                LineTo(dc, midX - scale(1, dpi), box.bottom - scale(5, dpi));
                LineTo(dc, box.right - scale(4, dpi), box.top + scale(5, dpi));
                SelectObject(dc, oldPen);
                DeleteObject(pen);
            }
            textRect.left = box.right + scale(10, dpi);
            textRect.right -= scale(6, dpi);
            textFormat = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
            textColor = enabled ? theme::kText : theme::kTextDim;
            drawTextLine(dc, state.text, textRect, textColor, state.font, textFormat);
            if (focused) {
                RECT focus = rc;
                InflateRect(&focus, -scale(2, dpi), -scale(2, dpi));
                DrawFocusRect(dc, &focus);
            }
            return;
        }
        case ButtonKind::Row:
            fill = state.checked ? theme::kAccentSoft : (hot ? theme::kPanelElevated : state.parentBg);
            border = state.checked ? theme::kAccent : (hot ? theme::kBorder : CLR_NONE);
            borderWidth = state.checked || hot ? 1 : 0;
            radius = scale(6, dpi);
            textColor = enabled ? theme::kText : theme::kTextDim;
            textFormat = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
            textRect.left += scale(8, dpi);
            textRect.right -= scale(6, dpi);
            break;
    }

    if (state.kind == ButtonKind::Nav && state.checked) {
        RECT bar{rc.left, rc.top + scale(9, dpi), rc.left + scale(3, dpi), rc.bottom - scale(9, dpi)};
        fillRoundedRect(dc, bar, scale(2, dpi), theme::kAccent, CLR_NONE, 0);
    }
    fillRoundedRect(dc, rc, radius, fill, border, borderWidth);
    drawTextLine(dc, state.text, textRect, textColor, state.font, textFormat);
    if (focused && state.kind != ButtonKind::Checkbox) {
        RECT focus = rc;
        InflateRect(&focus, -scale(3, dpi), -scale(3, dpi));
        DrawFocusRect(dc, &focus);
    }
}

LRESULT CALLBACK buttonWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    ButtonState* state = reinterpret_cast<ButtonState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
        state = static_cast<ButtonState*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        return TRUE;
    }
    if (state == nullptr) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    switch (msg) {
        case WM_NCDESTROY:
            if (state->font != nullptr) {
                DeleteObject(state->font);
            }
            delete state;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            paintButton(hwnd, dc, *state);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (!state->tracking) {
                TRACKMOUSEEVENT track{};
                track.cbSize = sizeof(track);
                track.dwFlags = TME_LEAVE;
                track.hwndTrack = hwnd;
                TrackMouseEvent(&track);
                state->tracking = true;
            }
            if (!state->hot) {
                state->hot = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSELEAVE:
            state->tracking = false;
            if (state->hot) {
                state->hot = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (!IsWindowEnabled(hwnd)) {
                return 0;
            }
            SetFocus(hwnd);
            state->pressed = true;
            state->hot = true;
            SetCapture(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP:
            if (state->pressed) {
                state->pressed = false;
                if (GetCapture() == hwnd) {
                    ReleaseCapture();
                }
                POINT pt{};
                pt.x = static_cast<short>(LOWORD(lp));
                pt.y = static_cast<short>(HIWORD(lp));
                RECT rc{};
                GetClientRect(hwnd, &rc);
                InvalidateRect(hwnd, nullptr, FALSE);
                if (PtInRect(&rc, pt)) {
                    performButtonClick(hwnd, *state);
                }
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (state->pressed) {
                state->pressed = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_KEYDOWN:
            if ((wp == VK_SPACE || wp == VK_RETURN) && (lp & (1 << 30)) == 0 && IsWindowEnabled(hwnd)) {
                performButtonClick(hwnd, *state);
                return 0;
            }
            return 0;
        case WM_GETDLGCODE:
            return DLGC_BUTTON;
        case WM_ENABLE:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_SETTEXT:
            state->text = lp != 0 ? std::wstring(reinterpret_cast<const wchar_t*>(lp)) : std::wstring();
            InvalidateRect(hwnd, nullptr, FALSE);
            return TRUE;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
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

struct PromptState {
    HWND hwnd = nullptr;
    HWND owner = nullptr;
    HWND edit = nullptr;
    HWND ok = nullptr;
    HWND cancel = nullptr;
    HFONT font = nullptr;
    WNDPROC oldEditProc = nullptr;
    std::wstring prompt;
    std::wstring text;
    bool accepted = false;
    bool done = false;
    UINT dpi = 96;
};

void layoutPrompt(PromptState& state) {
    if (state.hwnd == nullptr) {
        return;
    }
    RECT client{};
    GetClientRect(state.hwnd, &client);
    const UINT dpi = state.dpi;
    const int margin = scale(18, dpi);
    const int buttonHeight = scale(30, dpi);
    const int buttonWidth = scale(92, dpi);
    const int editTop = margin + scale(48, dpi);
    const int editHeight = scale(30, dpi);
    if (state.edit != nullptr) {
        MoveWindow(state.edit, margin, editTop, std::max(1, static_cast<int>(client.right) - margin * 2), editHeight,
                   TRUE);
    }
    const int buttonTop = std::max(editTop + editHeight + scale(14, dpi),
                                   static_cast<int>(client.bottom) - margin - buttonHeight);
    if (state.ok != nullptr) {
        MoveWindow(state.ok, std::max(margin, static_cast<int>(client.right) - margin - buttonWidth), buttonTop,
                   buttonWidth, buttonHeight, TRUE);
    }
    if (state.cancel != nullptr) {
        MoveWindow(state.cancel,
                   std::max(margin, static_cast<int>(client.right) - margin - buttonWidth * 2 - scale(8, dpi)),
                   buttonTop, buttonWidth, buttonHeight, TRUE);
    }
}

LRESULT CALLBACK promptEditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    const HWND parent = GetParent(hwnd);
    auto* state = reinterpret_cast<PromptState*>(GetWindowLongPtrW(parent, GWLP_USERDATA));
    if (state != nullptr) {
        if (msg == WM_KEYDOWN && wp == VK_RETURN) {
            PostMessageW(parent, WM_COMMAND, MAKEWPARAM(kPromptOkId, BN_CLICKED), 0);
            return 0;
        }
        if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
            PostMessageW(parent, WM_COMMAND, MAKEWPARAM(kPromptCancelId, BN_CLICKED), 0);
            return 0;
        }
        if (msg == WM_CHAR && (wp == L'\r' || wp == L'\n' || wp == 27)) {
            return 0;
        }
        if (state->oldEditProc != nullptr) {
            return CallWindowProcW(state->oldEditProc, hwnd, msg, wp, lp);
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK promptWindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
        auto* state = static_cast<PromptState*>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        state->hwnd = hwnd;
        return TRUE;
    }
    auto* state = reinterpret_cast<PromptState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (state == nullptr) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    switch (msg) {
        case WM_CREATE:
            state->edit = createEdit(hwnd, kPromptEditId, state->font, state->text);
            if (state->edit != nullptr) {
                state->oldEditProc = reinterpret_cast<WNDPROC>(
                    SetWindowLongPtrW(state->edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(promptEditProc)));
            }
            state->ok = createCustomButton(hwnd, kPromptOkId, L"OK", ButtonKind::Primary, false, theme::kBackground);
            state->cancel =
                createCustomButton(hwnd, kPromptCancelId, L"Cancel", ButtonKind::Secondary, false, theme::kBackground);
            layoutPrompt(*state);
            return 0;
        case WM_SIZE:
            layoutPrompt(*state);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            RECT client{};
            GetClientRect(hwnd, &client);
            FillRect(dc, &client, brush(theme::kBackground));
            const int margin = scale(18, state->dpi);
            RECT promptRect{margin, margin, std::max(margin + 1, static_cast<int>(client.right) - margin),
                            margin + scale(44, state->dpi)};
            drawTextLine(dc, state->prompt, promptRect, theme::kText, state->font,
                         DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, theme::kText);
            SetBkColor(dc, theme::kInput);
            return reinterpret_cast<LRESULT>(brush(theme::kInput));
        }
        case WM_COMMAND:
            if (LOWORD(wp) == kPromptOkId) {
                state->text = getEditText(state->edit);
                state->accepted = true;
                state->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (LOWORD(wp) == kPromptCancelId) {
                state->accepted = false;
                state->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            return 0;
        case WM_CLOSE:
            state->accepted = false;
            state->done = true;
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            return DefWindowProcW(hwnd, msg, wp, lp);
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

void registerWindowClasses(HINSTANCE instance) {
    WNDCLASSEXW buttonClass{};
    buttonClass.cbSize = sizeof(buttonClass);
    buttonClass.style = CS_HREDRAW | CS_VREDRAW;
    buttonClass.lpfnWndProc = buttonWndProc;
    buttonClass.hInstance = instance;
    buttonClass.hCursor = LoadCursorW(nullptr, IDC_HAND);
    buttonClass.lpszClassName = kButtonClassName;
    RegisterClassExW(&buttonClass);

    WNDCLASSEXW viewClass{};
    viewClass.cbSize = sizeof(viewClass);
    viewClass.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    viewClass.lpfnWndProc = viewWindowProc;
    viewClass.hInstance = instance;
    viewClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    viewClass.lpszClassName = kViewClassName;
    RegisterClassExW(&viewClass);

    WNDCLASSEXW promptClass{};
    promptClass.cbSize = sizeof(promptClass);
    promptClass.style = CS_HREDRAW | CS_VREDRAW;
    promptClass.lpfnWndProc = promptWindowProc;
    promptClass.hInstance = instance;
    promptClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    promptClass.lpszClassName = kPromptClassName;
    RegisterClassExW(&promptClass);
}

}  // namespace

AppContext::AppContext() : controller(std::make_unique<core::SunshineStatusController>(backend, probe)) {}

bool AppContext::saveState() const {
    core::IniDocument doc;
    std::string parseError;
    if (!core::IniDocument::parse(state.profiles.serialize(), doc, parseError)) {
        return false;
    }
    doc.set("launcher", "last_host", narrow(state.lastHost));
    doc.set("launcher", "moonlight_path", narrow(state.moonlightPath));
    for (const auto& entry : state.hotkeys.toStreamSettings()) {
        doc.set("streamsettings", entry.first, entry.second);
    }
    if (!ensureDirectory(state.configDir)) {
        return false;
    }
    return writeUtf8File(state.configFile, doc.serialize());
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

void AppContext::refreshHostStatus() {
    if (controller) {
        controller->refresh();
    }
}

std::wstring AppContext::moonlightExecutable() const {
    const auto exists = [](const std::wstring& path) { return !path.empty() && fileExists(path); };
    if (exists(state.moonlightPath)) {
        return state.moonlightPath;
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

std::wstring AppContext::moonlightConfigPath() const {
    return joinPath(state.configDir, L"moonlight-streamsettings.ini");
}

std::wstring AppContext::bridgeToken() const {
    return generateRandomToken(16);
}

void moveControl(HWND control, const RECT& rect) {
    if (control == nullptr) {
        return;
    }
    MoveWindow(control, static_cast<int>(rect.left), static_cast<int>(rect.top),
               static_cast<int>(rect.right - rect.left), static_cast<int>(rect.bottom - rect.top), TRUE);
}

HWND createCustomButton(HWND parent, int id, const std::wstring& text, ButtonKind kind, bool checkable,
                        COLORREF parentBg) {
    auto* state = new ButtonState();
    state->kind = kind;
    state->checkable = checkable;
    state->parentBg = parentBg;
    state->text = text;
    const DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP;
    HWND button = CreateWindowExW(0, kButtonClassName, text.c_str(), style, 0, 0, 100, 28, parent,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                  GetModuleHandleW(nullptr), state);
    if (button == nullptr) {
        delete state;
    }
    return button;
}

void setButtonChecked(HWND button, bool checked) {
    if (button == nullptr) {
        return;
    }
    auto* state = reinterpret_cast<ButtonState*>(GetWindowLongPtrW(button, GWLP_USERDATA));
    if (state != nullptr && state->checked != checked) {
        state->checked = checked;
        InvalidateRect(button, nullptr, FALSE);
    }
}

bool isButtonChecked(HWND button) {
    if (button == nullptr) {
        return false;
    }
    auto* state = reinterpret_cast<ButtonState*>(GetWindowLongPtrW(button, GWLP_USERDATA));
    return state != nullptr && state->checked;
}

void setButtonText(HWND button, const std::wstring& text) {
    if (button == nullptr) {
        return;
    }
    auto* state = reinterpret_cast<ButtonState*>(GetWindowLongPtrW(button, GWLP_USERDATA));
    if (state != nullptr && state->text != text) {
        state->text = text;
        InvalidateRect(button, nullptr, FALSE);
    }
}

void setButtonKind(HWND button, ButtonKind kind) {
    if (button == nullptr) {
        return;
    }
    auto* state = reinterpret_cast<ButtonState*>(GetWindowLongPtrW(button, GWLP_USERDATA));
    if (state != nullptr && state->kind != kind) {
        state->kind = kind;
        InvalidateRect(button, nullptr, FALSE);
    }
}

HWND createEdit(HWND parent, int id, HFONT font, const std::wstring& text) {
    HWND edit = CreateWindowExW(0, L"EDIT", text.c_str(),
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, 0, 0, 100, 28,
                                parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                GetModuleHandleW(nullptr), nullptr);
    if (edit != nullptr) {
        SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        SetWindowTheme(edit, L"DarkMode_Explorer", nullptr);
    }
    return edit;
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

std::wstring pickFolderDialog(HWND owner, const wchar_t* title) {
    BROWSEINFOW info{};
    info.hwndOwner = owner;
    info.lpszTitle = title;
    info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE item = SHBrowseForFolderW(&info);
    if (item == nullptr) {
        return {};
    }
    wchar_t path[MAX_PATH] = {};
    const bool ok = SHGetPathFromIDListW(item, path) != FALSE;
    CoTaskMemFree(item);
    return ok ? std::wstring(path) : std::wstring();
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

bool promptTextDialog(HWND owner, const std::wstring& title, const std::wstring& prompt,
                      const std::wstring& initial, std::wstring& out) {
    out.clear();
    PromptState state;
    state.owner = owner;
    state.prompt = prompt;
    state.text = initial;
    state.dpi = owner != nullptr ? windowDpi(owner) : 96;
    state.font = CreateFontW(-scale(15, state.dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    const DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    RECT adjusted{0, 0, scale(480, state.dpi), scale(205, state.dpi)};
    AdjustWindowRectEx(&adjusted, style, FALSE, exStyle);
    const int width = adjusted.right - adjusted.left;
    const int height = adjusted.bottom - adjusted.top;
    int x = CW_USEDEFAULT;
    int y = CW_USEDEFAULT;
    if (owner != nullptr) {
        RECT ownerRect{};
        GetWindowRect(owner, &ownerRect);
        x = ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2;
        y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - height) / 2;
    }
    HWND hwnd = CreateWindowExW(exStyle, kPromptClassName, title.c_str(), style, x, y, width, height, owner, nullptr,
                                GetModuleHandleW(nullptr), &state);
    if (hwnd == nullptr) {
        if (state.font != nullptr) {
            DeleteObject(state.font);
        }
        return false;
    }
    enableWindowDarkMode(hwnd);
    if (owner != nullptr) {
        EnableWindow(owner, FALSE);
    }
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    if (state.edit != nullptr) {
        SetFocus(state.edit);
        SendMessageW(state.edit, EM_SETSEL, 0, -1);
    }
    MSG message{};
    while (!state.done && GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (owner != nullptr) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    if (state.font != nullptr) {
        DeleteObject(state.font);
    }
    if (state.accepted) {
        out = state.text;
    }
    return state.accepted;
}

void showInfoMessage(HWND owner, const std::wstring& text, const std::wstring& title) {
    MessageBoxW(owner, text.c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION);
}

void showErrorMessage(HWND owner, const std::wstring& text, const std::wstring& title) {
    MessageBoxW(owner, text.c_str(), title.c_str(), MB_OK | MB_ICONERROR);
}

std::wstring installRoleDisplayName(core::InstallRole role) {
    switch (role) {
        case core::InstallRole::Workstation:
            return L"Workstation (Client + Host)";
        case core::InstallRole::ClientOnly:
            return L"Client Only";
        case core::InstallRole::HostOnly:
            return L"Host Only";
    }
    return L"Workstation (Client + Host)";
}

std::wstring scopeDisplayName(core::RoleScope scope) {
    switch (scope) {
        case core::RoleScope::Client:
            return L"Client or Workstation";
        case core::RoleScope::Host:
            return L"Host or Workstation";
        case core::RoleScope::Both:
            return L"Client + Host";
        case core::RoleScope::ClientOnly:
            return L"Client Only";
        case core::RoleScope::HostOnly:
            return L"Host Only";
    }
    return L"Client + Host";
}

std::wstring pluginPhaseDisplayName(core::PluginPhase phase) {
    switch (phase) {
        case core::PluginPhase::Phase2:
            return L"Phase 2";
        case core::PluginPhase::Phase3:
            return L"Phase 3";
        case core::PluginPhase::Phase4:
            return L"Phase 4";
    }
    return L"Phase";
}

bool View::create(HWND parent, HINSTANCE instance) {
    hwnd_ = CreateWindowExW(0, kViewClassName, L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 100, 100,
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
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC target = BeginPaint(hwnd_, &ps);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            if (rc.right > 0 && rc.bottom > 0) {
                HDC memory = CreateCompatibleDC(target);
                HBITMAP bitmap = CreateCompatibleBitmap(target, rc.right, rc.bottom);
                HGDIOBJ oldBitmap = SelectObject(memory, bitmap);
                FillRect(memory, &rc, brush(theme::kBackground));
                onPaint(memory, rc);
                BitBlt(target, 0, 0, rc.right, rc.bottom, memory, 0, 0, SRCCOPY);
                SelectObject(memory, oldBitmap);
                DeleteObject(bitmap);
                DeleteDC(memory);
            }
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_COMMAND:
            if (onCommand(LOWORD(wp), HIWORD(wp), reinterpret_cast<HWND>(lp))) {
                return 0;
            }
            break;
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, theme::kText);
            SetBkColor(dc, theme::kInput);
            return reinterpret_cast<LRESULT>(brush(theme::kInput));
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

namespace {

class SecondDeskMainWindow {
public:
    explicit SecondDeskMainWindow(AppContext& app) : app_(app) {}

    bool create(HINSTANCE instance, int showCommand);
    LRESULT handleMessage(UINT msg, WPARAM wp, LPARAM lp);

private:
    friend LRESULT CALLBACK mainWindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    void layoutChildren();
    void selectView(int index);
    void refreshAllViews();
    void refreshStatus();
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
    WNDCLASSEXW mainClass{};
    mainClass.cbSize = sizeof(mainClass);
    mainClass.style = CS_HREDRAW | CS_VREDRAW;
    mainClass.lpfnWndProc = mainWindowProc;
    mainClass.hInstance = instance;
    mainClass.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    mainClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    mainClass.lpszClassName = kMainClassName;
    RegisterClassExW(&mainClass);

    const int width = scale(1180, app_.dpi);
    const int height = scale(800, app_.dpi);
    hwnd_ = CreateWindowExW(0, kMainClassName, L"SecondDesk", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                            CW_USEDEFAULT, width, height, nullptr, nullptr, instance, this);
    if (hwnd_ == nullptr) {
        return false;
    }
    RECT windowRect{};
    GetWindowRect(hwnd_, &windowRect);
    const int windowWidth = windowRect.right - windowRect.left;
    const int windowHeight = windowRect.bottom - windowRect.top;
    const int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    const int screenHeight = GetSystemMetrics(SM_CYSCREEN);
    SetWindowPos(hwnd_, nullptr, std::max(0, (screenWidth - windowWidth) / 2),
                 std::max(0, (screenHeight - windowHeight) / 2), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(hwnd_, showCommand);
    UpdateWindow(hwnd_);
    return true;
}

LRESULT SecondDeskMainWindow::handleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCCREATE:
            return TRUE;
        case WM_CREATE: {
            app_.mainWindow = hwnd_;
            enableWindowDarkMode(hwnd_);
            for (int i = 0; i < kNavCount; ++i) {
                static const wchar_t* labels[kNavCount] = {
                    L"Connect",
                    L"Host Service",
                    L"Profiles & Hotkeys",
                    L"mstsc Bridges",
                    L"Driver Add-Ons",
                };
                HWND button = createCustomButton(hwnd_, kIdNavBase + i, labels[i], ButtonKind::Nav, true,
                                                 theme::kSidebar);
                navButtons_.push_back(button);
            }
            views_.push_back(createConnectView(app_));
            views_.push_back(createHostServiceView(app_));
            views_.push_back(createProfilesView(app_));
            views_.push_back(createBridgesView(app_));
            views_.push_back(createDriversView(app_));
            for (const auto& view : views_) {
                view->create(hwnd_, app_.instance);
            }
            app_.onStateChanged = [this]() { refreshAllViews(); };
            app_.onStatusChanged = [this]() { refreshStatus(); };
            selectView(0);
            layoutChildren();
            SetTimer(hwnd_, 1, 4000, nullptr);
            PostMessageW(hwnd_, kMsgRefreshStatus, 0, 0);
            return 0;
        }
        case WM_SIZE:
            layoutChildren();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lp);
            const UINT dpi = app_.dpi;
            info->ptMinTrackSize.x = scale(1060, dpi);
            info->ptMinTrackSize.y = scale(700, dpi);
            return 0;
        }
        case WM_DPICHANGED: {
            const UINT newDpi = HIWORD(wp);
            if (newDpi != 0) {
                app_.dpi = newDpi;
                app_.fonts.create(newDpi);
            }
            const auto* suggested = reinterpret_cast<const RECT*>(lp);
            if (suggested != nullptr) {
                SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                             suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            }
            layoutChildren();
            for (const auto& view : views_) {
                view->relayout();
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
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
            if (wp == 1) {
                refreshStatus();
            }
            return 0;
        case kMsgRefreshStatus:
            refreshStatus();
            return 0;
        case WM_CLOSE:
            app_.saveState();
            DestroyWindow(hwnd_);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd_, 1);
            PostQuitMessage(0);
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            return DefWindowProcW(hwnd_, msg, wp, lp);
        default:
            return DefWindowProcW(hwnd_, msg, wp, lp);
    }
}

void SecondDeskMainWindow::layoutChildren() {
    if (hwnd_ == nullptr) {
        return;
    }
    RECT client{};
    GetClientRect(hwnd_, &client);
    const UINT dpi = app_.dpi;
    const int headerHeight = scale(68, dpi);
    const int sidebarWidth = scale(210, dpi);
    const int navLeft = scale(12, dpi);
    const int navWidth = std::max(1, sidebarWidth - navLeft * 2);
    const int navTopStart = headerHeight + scale(16, dpi);
    const int navHeight = scale(40, dpi);
    const int navGap = scale(8, dpi);
    for (std::size_t i = 0; i < navButtons_.size(); ++i) {
        MoveWindow(navButtons_[i], navLeft, navTopStart + static_cast<int>(i) * (navHeight + navGap), navWidth,
                   navHeight, TRUE);
    }
    const int contentLeft = sidebarWidth;
    const int contentTop = headerHeight;
    const int clientWidth = static_cast<int>(client.right);
    const int clientHeight = static_cast<int>(client.bottom);
    const int contentWidth = std::max(1, clientWidth - contentLeft);
    const int contentHeight = std::max(1, clientHeight - contentTop);
    for (const auto& view : views_) {
        if (view->hwnd() != nullptr) {
            MoveWindow(view->hwnd(), contentLeft, contentTop, contentWidth, contentHeight, TRUE);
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

void SecondDeskMainWindow::paint(HDC dc, const RECT& client) {
    const UINT dpi = app_.dpi;
    const int headerHeight = scale(68, dpi);
    const int sidebarWidth = scale(210, dpi);

    FillRect(dc, &client, brush(theme::kBackground));
    RECT sidebar{0, 0, sidebarWidth, client.bottom};
    FillRect(dc, &sidebar, brush(theme::kSidebar));
    RECT header{0, 0, client.right, headerHeight};
    FillRect(dc, &header, brush(theme::kSidebar));

    HPEN dividerPen = CreatePen(PS_SOLID, 1, theme::kBorder);
    HGDIOBJ oldPen = SelectObject(dc, dividerPen);
    MoveToEx(dc, sidebarWidth, 0, nullptr);
    LineTo(dc, sidebarWidth, client.bottom);
    MoveToEx(dc, sidebarWidth, headerHeight, nullptr);
    LineTo(dc, client.right, headerHeight);
    SelectObject(dc, oldPen);
    DeleteObject(dividerPen);

    RECT titleRect{scale(20, dpi), scale(8, dpi), sidebarWidth - scale(12, dpi), scale(42, dpi)};
    drawTextLine(dc, L"SecondDesk", titleRect, theme::kText, app_.fonts.get(FontRole::Title),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    RECT subtitleRect{scale(20, dpi), scale(42, dpi), sidebarWidth - scale(12, dpi), scale(62, dpi)};
    drawTextLine(dc, L"Productivity & gaming remote desktop", subtitleRect, theme::kTextMuted,
                 app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    RECT footer1{scale(16, dpi), client.bottom - scale(58, dpi), sidebarWidth - scale(10, dpi),
                 client.bottom - scale(38, dpi)};
    drawTextLine(dc, L"Based on Sunshine + Moonlight", footer1, theme::kTextDim, app_.fonts.get(FontRole::Small),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    RECT footer2{scale(16, dpi), client.bottom - scale(38, dpi), sidebarWidth - scale(10, dpi),
                 client.bottom - scale(18, dpi)};
    drawTextLine(dc, L"GPLv3 - source at leopck/SecondDesk", footer2, theme::kTextDim,
                 app_.fonts.get(FontRole::Small), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    const core::StreamProfile* profile = app_.state.profiles.activeProfile();
    const std::wstring profileName = profile != nullptr ? widen(profile->name) : std::wstring(L"No profile");
    const core::SunshineStatus status =
        app_.controller ? app_.controller->lastStatus() : core::SunshineStatus{};
    COLORREF dotColor = theme::kTextDim;
    switch (status.health) {
        case core::SunshineHealth::Ready:
            dotColor = theme::kSuccess;
            break;
        case core::SunshineHealth::WebUiUnreachable:
            dotColor = theme::kWarning;
            break;
        case core::SunshineHealth::ServiceDown:
            dotColor = status.service == core::ServiceState::NotFound ? theme::kTextDim : theme::kWarning;
            break;
        case core::SunshineHealth::Unknown:
        default:
            dotColor = theme::kTextDim;
            break;
    }
    std::wstring statusText = L"Profile: " + profileName + L"   |   " + widen(status.summary());
    HFONT smallFont = app_.fonts.get(FontRole::Small);
    HGDIOBJ oldFont = SelectObject(dc, smallFont);
    SetBkMode(dc, TRANSPARENT);
    RECT measure{0, 0, 0, 0};
    DrawTextW(dc, statusText.c_str(), static_cast<int>(statusText.size()), &measure,
              DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, oldFont);
    const int textWidth = measure.right - measure.left;
    const int textRight = client.right - scale(22, dpi);
    const int textLeft = std::max(sidebarWidth + scale(16, dpi), textRight - textWidth);
    RECT statusRect{textLeft, scale(10, dpi), textRight, scale(42, dpi)};
    drawTextLine(dc, statusText, statusRect, theme::kTextMuted, smallFont,
                 DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    const int dotSize = scale(10, dpi);
    RECT dotRect{textLeft - scale(16, dpi), (scale(10, dpi) + scale(42, dpi) - dotSize) / 2,
                 textLeft - scale(16, dpi) + dotSize, (scale(10, dpi) + scale(42, dpi) + dotSize) / 2};
    fillRoundedRect(dc, dotRect, dotSize / 2, dotColor, dotColor, 0);

    RECT roleRect{sidebarWidth + scale(16, dpi), scale(38, dpi), client.right - scale(20, dpi), scale(62, dpi)};
    const std::wstring roleText = L"Install role: " + widen(std::string(core::installRoleToString(app_.state.role))) +
                                  L"   |   Host service: SunshineService (LocalSystem)";
    drawTextLine(dc, roleText, roleRect, theme::kTextDim, smallFont,
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

void loadState(AppContext& app) {
    LauncherState& state = app.state;
    state.appDir = directoryOf(selfExecutablePath());
    state.toolsDir = joinPath(state.appDir, L"tools");
    state.clientDir = joinPath(state.appDir, L"client");
    state.configDir = joinPath(getLocalAppDataDir(), L"SecondDesk");
    state.configFile = joinPath(state.configDir, L"launcher.ini");

    // Detect installation role from the installer registry value, falling back
    // to inspecting installed components.
    bool roleResolved = false;
    wchar_t roleBuffer[64] = {};
    DWORD roleSize = sizeof(roleBuffer);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\SecondDesk", L"Role", RRF_RT_REG_SZ, nullptr, roleBuffer,
                     &roleSize) == ERROR_SUCCESS) {
        const std::optional<core::InstallRole> parsed = core::parseInstallRole(narrow(roleBuffer));
        if (parsed.has_value()) {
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
    core::IniDocument doc;
    std::string error;
    if (!core::IniDocument::parse(text, doc, error)) {
        return;
    }
    state.profiles.loadFromString(text, nullptr);
    state.hotkeys.loadFromIni(text, nullptr);
    const std::string host = doc.getOr("launcher", "last_host", "127.0.0.1");
    const std::wstring wideHost = widen(host);
    state.lastHost = wideHost.empty() ? std::wstring(L"127.0.0.1") : wideHost;
    state.moonlightPath = widen(doc.getOr("launcher", "moonlight_path", ""));
}

}  // namespace

int runLauncher(HINSTANCE instance, int showCommand) {
    AppContext app;
    app.instance = instance;
    UINT dpi = GetDpiForSystem();
    if (dpi == 0) {
        dpi = 96;
    }
    app.dpi = dpi;
    app.fonts.create(dpi);
    loadState(app);
    registerWindowClasses(instance);
    SecondDeskMainWindow mainWindow(app);
    if (!mainWindow.create(instance, showCommand)) {
        return 1;
    }
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}

}  // namespace seconddesk::win32
