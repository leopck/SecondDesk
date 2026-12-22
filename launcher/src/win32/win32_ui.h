#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

namespace seconddesk::win32 {

// Runs the unprivileged Win32 SecondDesk launcher message loop and returns its
// exit code.
int runLauncher(HINSTANCE instance, int showCommand);

}  // namespace seconddesk::win32
