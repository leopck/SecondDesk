#include "win32/win32_theme.h"

#include <dwmapi.h>

#include <cstring>
#include <map>

namespace seconddesk::win32 {
namespace {

HFONT createFont(const wchar_t* face, int pixelHeight, int weight) {
    return CreateFontW(-pixelHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

}  // namespace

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
    destroyFont(mono_);
}

void FontSet::create(UINT dpi) {
    destroy();
    title_ = createFont(L"Segoe UI", scale(26, dpi), FW_BOLD);
    heading_ = createFont(L"Segoe UI", scale(18, dpi), FW_SEMIBOLD);
    body_ = createFont(L"Segoe UI", scale(15, dpi), FW_NORMAL);
    bodyBold_ = createFont(L"Segoe UI", scale(15, dpi), FW_SEMIBOLD);
    small_ = createFont(L"Segoe UI", scale(13, dpi), FW_NORMAL);
    mono_ = createFont(L"Consolas", scale(13, dpi), FW_NORMAL);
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
        case FontRole::Mono:
            return mono_ != nullptr ? mono_ : small_;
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
        // 2 == ForceDark in the undocumented PreferredAppMode enum.
        setPreferredAppMode(2);
    }
    if (flushMenuThemes != nullptr) {
        flushMenuThemes();
    }
}

bool enableWindowDarkMode(HWND hwnd) {
    if (hwnd == nullptr) {
        return false;
    }
    BOOL enabled = TRUE;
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

void drawTextLine(HDC dc, const std::wstring& text, const RECT& rect, COLORREF color, HFONT font, UINT format) {
    if (dc == nullptr || text.empty() || font == nullptr) {
        return;
    }
    RECT bounds = rect;
    HGDIOBJ oldFont = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &bounds, format | DT_NOPREFIX);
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
