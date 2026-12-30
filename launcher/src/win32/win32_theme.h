#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "core/ui_layout_check.h"

#include <windows.h>

#include <string>
#include <vector>

namespace seconddesk::win32 {

struct ThemePalette {
    bool dark = true;
    COLORREF background = 0;
    COLORREF sidebar = 0;
    COLORREF panel = 0;
    COLORREF panelElevated = 0;
    COLORREF panelHover = 0;
    COLORREF input = 0;
    COLORREF border = 0;
    COLORREF borderStrong = 0;
    COLORREF text = 0;
    COLORREF textMuted = 0;
    COLORREF textDim = 0;
    COLORREF accent = 0;
    COLORREF accentHover = 0;
    COLORREF accentPressed = 0;
    COLORREF accentSoft = 0;
    COLORREF accentText = 0;
    COLORREF success = 0;
    COLORREF successSoft = 0;
    COLORREF warning = 0;
    COLORREF warningSoft = 0;
    COLORREF danger = 0;
    COLORREF dangerHover = 0;
    COLORREF dangerPressed = 0;
    COLORREF dangerSoft = 0;
    COLORREF focusRing = 0;
};

const ThemePalette& darkPalette();
const ThemePalette& lightPalette();
const ThemePalette& activePalette();
bool isDarkTheme();
void setActiveTheme(bool dark);
bool detectWindowsDarkTheme();

enum class FontRole {
    Title,
    Heading,
    Body,
    BodyBold,
    Small,
    SmallBold,
    Mono,
    PinLarge,
};

class FontSet {
public:
    FontSet() = default;
    ~FontSet();
    FontSet(const FontSet&) = delete;
    FontSet& operator=(const FontSet&) = delete;

    void create(UINT dpi);
    void destroy();
    HFONT get(FontRole role) const;

private:
    HFONT title_ = nullptr;
    HFONT heading_ = nullptr;
    HFONT body_ = nullptr;
    HFONT bodyBold_ = nullptr;
    HFONT small_ = nullptr;
    HFONT smallBold_ = nullptr;
    HFONT mono_ = nullptr;
    HFONT pinLarge_ = nullptr;
};

HBRUSH brush(COLORREF color);
int scale(int value, UINT dpi);
UINT windowDpi(HWND hwnd);
void enableProcessDarkMode();
bool setWindowDarkMode(HWND hwnd, bool dark);

void fillRoundedRect(HDC dc, const RECT& rect, int radius, COLORREF fill, COLORREF border, int borderWidth = 1);
void drawTextLine(HDC dc, const std::wstring& text, const RECT& rect, COLORREF color, HFONT font, UINT format);
void drawWrappedTextInRect(HDC dc,
                           const std::wstring& text,
                           const RECT& rect,
                           COLORREF color,
                           HFONT font,
                           bool verticalCenter = false);
RECT drawWrappedText(HDC dc,
                     const std::wstring& text,
                     int x,
                     int y,
                     int width,
                     COLORREF color,
                     HFONT font,
                     UINT format = DT_LEFT | DT_WORDBREAK);

// Active only during --ui-test to verify every painted label fits its rect.
void setTextFitAuditSink(std::vector<core::UiTextFitCheck>* sink);

}  // namespace seconddesk::win32
