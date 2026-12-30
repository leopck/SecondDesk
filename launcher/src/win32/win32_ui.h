#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <string>

namespace seconddesk::win32 {

// Runs the unprivileged Win32 SecondDesk launcher message loop.
int runLauncher(HINSTANCE instance, int showCommand);

// Runs automated UI verification in dark and light themes at 100% and 150%
// scale using sample data, writes PNG screenshots to outputDir, checks for
// overlapping or cut-off controls, presses every navigation button, and never
// starts engines or modifies user settings. Returns 0 on success, nonzero on
// failure.
int runUiTest(HINSTANCE instance, const std::wstring& outputDir);

}  // namespace seconddesk::win32
