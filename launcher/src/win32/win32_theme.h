#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <string>

namespace seconddesk::win32 {

namespace theme {
inline constexpr COLORREF kBackground = RGB(15, 17, 23);
inline constexpr COLORREF kSidebar = RGB(20, 23, 31);
inline constexpr COLORREF kPanel = RGB(24, 28, 38);
inline constexpr COLORREF kPanelElevated = RGB(31, 36, 49);
inline constexpr COLORREF kPanelHover = RGB(39, 45, 61);
inline constexpr COLORREF kInput = RGB(18, 21, 29);
inline constexpr COLORREF kBorder = RGB(48, 55, 72);
inline constexpr COLORREF kBorderStrong = RGB(72, 83, 108);
inline constexpr COLORREF kText = RGB(236, 239, 246);
inline constexpr COLORREF kTextMuted = RGB(152, 162, 184);
inline constexpr COLORREF kTextDim = RGB(108, 118, 140);
inline constexpr COLORREF kAccent = RGB(68, 138, 255);
inline constexpr COLORREF kAccentHover = RGB(100, 160, 255);
inline constexpr COLORREF kAccentPressed = RGB(48, 112, 226);
inline constexpr COLORREF kAccentSoft = RGB(31, 50, 82);
inline constexpr COLORREF kSuccess = RGB(64, 198, 140);
inline constexpr COLORREF kWarning = RGB(244, 178, 80);
inline constexpr COLORREF kDanger = RGB(232, 96, 102);
}  // namespace theme

enum class FontRole {
    Title,
    Heading,
    Body,
    BodyBold,
    Small,
    Mono,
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
    HFONT mono_ = nullptr;
};

HBRUSH brush(COLORREF color);
int scale(int value, UINT dpi);
UINT windowDpi(HWND hwnd);
void enableProcessDarkMode();
bool enableWindowDarkMode(HWND hwnd);

void fillRoundedRect(HDC dc, const RECT& rect, int radius, COLORREF fill, COLORREF border, int borderWidth = 1);
void drawTextLine(HDC dc, const std::wstring& text, const RECT& rect, COLORREF color, HFONT font, UINT format);
RECT drawWrappedText(HDC dc,
                     const std::wstring& text,
                     int x,
                     int y,
                     int width,
                     COLORREF color,
                     HFONT font,
                     UINT format = DT_LEFT | DT_WORDBREAK);

}  // namespace seconddesk::win32
