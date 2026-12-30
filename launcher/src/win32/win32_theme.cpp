#include "win32/win32_theme.h"

#include "win32/win32_util.h"

#include <dwmapi.h>

#include <algorithm>
#include <cstring>
#include <map>

namespace seconddesk::win32 {
namespace {

bool g_darkTheme = true;
std::vector<core::UiTextFitCheck>* g_textFitSink = nullptr;

HFONT createFont(const wchar_t* face, int pixelHeight, int weight) {
    return CreateFontW(-pixelHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

}  // namespace

const ThemePalette& darkPalette() {
    static const ThemePalette kDark = [] {
        ThemePalette p;
        p.dark = true;
        p.background = RGB(16, 19, 25);
        p.sidebar = RGB(22, 26, 35);
        p.panel = RGB(26, 31, 42);
        p.panelElevated = RGB(34, 40, 54);
        p.panelHover = RGB(44, 52, 70);
        p.input = RGB(18, 22, 30);
        p.border = RGB(52, 60, 79);
        p.borderStrong = RGB(84, 96, 124);
        p.text = RGB(240, 243, 249);
        p.textMuted = RGB(166, 176, 198);
        p.textDim = RGB(122, 134, 158);
        p.accent = RGB(59, 130, 246);
        p.accentHover = RGB(88, 152, 252);
        p.accentPressed = RGB(37, 99, 235);
        p.accentSoft = RGB(28, 49, 86);
        p.accentText = RGB(255, 255, 255);
        p.success = RGB(52, 211, 153);
        p.successSoft = RGB(21, 56, 46);
        p.warning = RGB(251, 191, 36);
        p.warningSoft = RGB(66, 51, 20);
        p.danger = RGB(239, 68, 68);
        p.dangerHover = RGB(248, 113, 113);
        p.dangerPressed = RGB(185, 28, 28);
        p.dangerSoft = RGB(68, 28, 34);
        p.focusRing = RGB(147, 197, 253);
        return p;
    }();
    return kDark;
}

const ThemePalette& lightPalette() {
    static const ThemePalette kLight = [] {
        ThemePalette p;
        p.dark = false;
        p.background = RGB(246, 248, 251);
        p.sidebar = RGB(236, 240, 246);
        p.panel = RGB(255, 255, 255);
        p.panelElevated = RGB(243, 246, 251);
        p.panelHover = RGB(230, 236, 246);
        p.input = RGB(255, 255, 255);
        p.border = RGB(207, 215, 228);
        p.borderStrong = RGB(154, 167, 189);
        p.text = RGB(20, 25, 35);
        p.textMuted = RGB(75, 85, 105);
        p.textDim = RGB(108, 119, 140);
        p.accent = RGB(29, 99, 232);
        p.accentHover = RGB(47, 116, 245);
        p.accentPressed = RGB(21, 78, 196);
        p.accentSoft = RGB(219, 234, 254);
        p.accentText = RGB(255, 255, 255);
        p.success = RGB(16, 138, 86);
        p.successSoft = RGB(220, 252, 231);
        p.warning = RGB(180, 114, 10);
        p.warningSoft = RGB(254, 243, 199);
        p.danger = RGB(200, 36, 42);
        p.dangerHover = RGB(220, 56, 62);
        p.dangerPressed = RGB(160, 24, 30);
        p.dangerSoft = RGB(254, 226, 226);
        p.focusRing = RGB(29, 99, 232);
        return p;
    }();
    return kLight;
}

const ThemePalette& activePalette() {
    return g_darkTheme ? darkPalette() : lightPalette();
}

bool isDarkTheme() {
    return g_darkTheme;
}

void setActiveTheme(bool dark) {
    g_darkTheme = dark;
}

bool detectWindowsDarkTheme() {
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LONG status = RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",
        RRF_RT_REG_DWORD,
        nullptr,
        &value,
        &size);
    if (status == ERROR_SUCCESS) {
        return value == 0;
    }
    return true;
}

FontSet::~FontSet() {
    destroy();
}

void FontSet::destroy() {
    auto destroyFont = [](HFONT& font) {
        if (font != nullptr) {
            DeleteObject(font);
            font = nullptr;
        }
    };
    destroyFont(title_);
    destroyFont(heading_);
    destroyFont(body_);
    destroyFont(bodyBold_);
    destroyFont(small_);
    destroyFont(smallBold_);
    destroyFont(mono_);
    destroyFont(pinLarge_);
}

void FontSet::create(UINT dpi) {
    destroy();
    title_ = createFont(L"Segoe UI", scale(22, dpi), FW_BOLD);
    heading_ = createFont(L"Segoe UI", scale(20, dpi), FW_SEMIBOLD);
    body_ = createFont(L"Segoe UI", scale(14, dpi), FW_NORMAL);
    bodyBold_ = createFont(L"Segoe UI", scale(14, dpi), FW_SEMIBOLD);
    small_ = createFont(L"Segoe UI", scale(12, dpi), FW_NORMAL);
    smallBold_ = createFont(L"Segoe UI", scale(12, dpi), FW_SEMIBOLD);
    mono_ = createFont(L"Consolas", scale(13, dpi), FW_NORMAL);
    pinLarge_ = createFont(L"Consolas", scale(34, dpi), FW_BOLD);
}

HFONT FontSet::get(FontRole role) const {
    switch (role) {
        case FontRole::Title:
            return title_ != nullptr ? title_ : body_;
        case FontRole::Heading:
            return heading_ != nullptr ? heading_ : bodyBold_;
        case FontRole::Body:
            return body_ != nullptr ? body_ : small_;
        case FontRole::BodyBold:
            return bodyBold_ != nullptr ? bodyBold_ : body_;
        case FontRole::Small:
            return small_ != nullptr ? small_ : body_;
        case FontRole::SmallBold:
            return smallBold_ != nullptr ? smallBold_ : bodyBold_;
        case FontRole::Mono:
            return mono_ != nullptr ? mono_ : small_;
        case FontRole::PinLarge:
            return pinLarge_ != nullptr ? pinLarge_ : title_;
    }
    return body_;
}

HBRUSH brush(COLORREF color) {
    static std::map<COLORREF, HBRUSH> brushes;
    auto it = brushes.find(color);
    if (it != brushes.end()) {
        return it->second;
    }
    HBRUSH created = CreateSolidBrush(color);
    brushes.emplace(color, created);
    return created;
}

int scale(int value, UINT dpi) {
    if (dpi == 0) {
        dpi = 96;
    }
    return MulDiv(value, static_cast<int>(dpi), 96);
}

UINT windowDpi(HWND hwnd) {
    UINT dpi = 0;
    if (hwnd != nullptr) {
        dpi = GetDpiForWindow(hwnd);
    }
    if (dpi == 0) {
        HDC dc = GetDC(hwnd);
        if (dc != nullptr) {
            dpi = static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX));
            ReleaseDC(hwnd, dc);
        }
    }
    return dpi == 0 ? 96 : dpi;
}

void enableProcessDarkMode() {
    HMODULE module = GetModuleHandleW(L"uxtheme.dll");
    if (module == nullptr) {
        module = LoadLibraryW(L"uxtheme.dll");
    }
    if (module == nullptr) {
        return;
    }
    using SetPreferredAppModeFn = int(WINAPI*)(int);
    using FlushMenuThemesFn = void(WINAPI*)();
    SetPreferredAppModeFn setPreferredAppMode = nullptr;
    FlushMenuThemesFn flushMenuThemes = nullptr;
    FARPROC setPreferredProc = GetProcAddress(module, MAKEINTRESOURCEA(135));
    FARPROC flushProc = GetProcAddress(module, MAKEINTRESOURCEA(136));
    static_assert(sizeof(setPreferredAppMode) == sizeof(setPreferredProc), "FARPROC size mismatch");
    static_assert(sizeof(flushMenuThemes) == sizeof(flushProc), "FARPROC size mismatch");
    if (setPreferredProc != nullptr) {
        std::memcpy(&setPreferredAppMode, &setPreferredProc, sizeof(setPreferredAppMode));
    }
    if (flushProc != nullptr) {
        std::memcpy(&flushMenuThemes, &flushProc, sizeof(flushMenuThemes));
    }
    if (setPreferredAppMode != nullptr) {
        // 1 == AllowDark (follows Windows light/dark theme).
        setPreferredAppMode(1);
    }
    if (flushMenuThemes != nullptr) {
        flushMenuThemes();
    }
}

bool setWindowDarkMode(HWND hwnd, bool dark) {
    if (hwnd == nullptr) {
        return false;
    }
    BOOL enabled = dark ? TRUE : FALSE;
    constexpr DWORD kUseImmersiveDarkMode = 20;
    constexpr DWORD kUseImmersiveDarkModeLegacy = 19;
    HRESULT result = DwmSetWindowAttribute(hwnd, kUseImmersiveDarkMode, &enabled, sizeof(enabled));
    if (FAILED(result)) {
        result = DwmSetWindowAttribute(hwnd, kUseImmersiveDarkModeLegacy, &enabled, sizeof(enabled));
    }
    return SUCCEEDED(result);
}

void fillRoundedRect(HDC dc, const RECT& rect, int radius, COLORREF fill, COLORREF border, int borderWidth) {
    if (dc == nullptr) {
        return;
    }
    HGDIOBJ oldBrush = SelectObject(dc, fill == CLR_NONE ? GetStockObject(NULL_BRUSH) : brush(fill));
    HPEN pen = nullptr;
    HGDIOBJ oldPen = nullptr;
    if (borderWidth > 0 && border != CLR_NONE) {
        pen = CreatePen(PS_SOLID, borderWidth, border);
        oldPen = SelectObject(dc, pen);
    } else {
        oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    }
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    if (pen != nullptr) {
        DeleteObject(pen);
    }
}

void setTextFitAuditSink(std::vector<core::UiTextFitCheck>* sink) {
    g_textFitSink = sink;
}

void drawTextLine(HDC dc, const std::wstring& text, const RECT& rect, COLORREF color, HFONT font, UINT format) {
    if (dc == nullptr || text.empty() || font == nullptr) {
        return;
    }
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    if (g_textFitSink != nullptr) {
        RECT measured{0, 0, 0, 0};
        DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &measured,
                  DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        core::UiTextFitCheck item;
        item.kind = "label";
        item.text = narrow(text);
        item.measuredWidth = static_cast<int>(measured.right - measured.left);
        item.measuredHeight = static_cast<int>(measured.bottom - measured.top);
        item.availableWidth = static_cast<int>(rect.right - rect.left);
        item.availableHeight = static_cast<int>(rect.bottom - rect.top);
        g_textFitSink->push_back(std::move(item));
    }
    RECT bounds = rect;
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &bounds, format | DT_NOPREFIX);
    SelectObject(dc, oldFont);
}

void drawWrappedTextInRect(HDC dc,
                           const std::wstring& text,
                           const RECT& rect,
                           COLORREF color,
                           HFONT font,
                           bool verticalCenter) {
    if (dc == nullptr || text.empty() || font == nullptr || rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }
    const int availW = static_cast<int>(rect.right - rect.left);
    const int availH = static_cast<int>(rect.bottom - rect.top);
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);

    RECT measured{0, 0, availW, 0};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &measured,
              DT_LEFT | DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
    const int measuredW = static_cast<int>(measured.right - measured.left);
    const int measuredH = static_cast<int>(measured.bottom - measured.top);

    if (g_textFitSink != nullptr) {
        core::UiTextFitCheck item;
        item.kind = "label";
        item.text = narrow(text);
        item.measuredWidth = measuredW;
        item.measuredHeight = measuredH;
        item.availableWidth = availW;
        item.availableHeight = availH;
        g_textFitSink->push_back(std::move(item));
    }

    RECT drawRect = rect;
    if (verticalCenter && measuredH < availH) {
        drawRect.top = rect.top + (availH - measuredH) / 2;
        drawRect.bottom = drawRect.top + measuredH;
    }
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &drawRect,
              DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, oldFont);
}

RECT drawWrappedText(HDC dc,
                     const std::wstring& text,
                     int x,
                     int y,
                     int width,
                     COLORREF color,
                     HFONT font,
                     UINT format) {
    RECT bounds{x, y, x + width, y};
    if (dc == nullptr || text.empty() || font == nullptr || width <= 0) {
        return bounds;
    }
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &bounds, format | DT_CALCRECT | DT_NOPREFIX);
    const int height = bounds.bottom - bounds.top;
    bounds = RECT{x, y, x + width, y + height};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &bounds, format | DT_NOPREFIX);
    SelectObject(dc, oldFont);
    bounds.left = x;
    bounds.top = y;
    bounds.right = x + width;
    bounds.bottom = y + height;
    return bounds;
}

}  // namespace seconddesk::win32
