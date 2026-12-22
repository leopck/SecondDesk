#include "win32/win32_ui.h"
#include "win32/win32_sunshine.h"
#include "win32/win32_theme.h"

#include <objbase.h>
#include <shellapi.h>
#include <windows.h>

#include <string>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comInitialized = SUCCEEDED(comResult);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    seconddesk::win32::enableProcessDarkMode();

    int exitCode = 0;
    bool handledHelperAction = false;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != nullptr) {
        for (int i = 1; i + 1 < argc; ++i) {
            if (std::wstring(argv[i]) == L"--service-action") {
                const std::wstring action = argv[i + 1];
                std::wstring message;
                const bool ok = seconddesk::win32::Win32SunshineBackend::performServiceAction(action, message);
                MessageBoxW(nullptr, message.c_str(), L"SecondDesk Host Service",
                            MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
                exitCode = ok ? 0 : 1;
                handledHelperAction = true;
                break;
            }
        }
        LocalFree(argv);
    }
    if (!handledHelperAction) {
        exitCode = seconddesk::win32::runLauncher(instance, showCommand);
    }
    if (comInitialized) {
        CoUninitialize();
    }
    return exitCode;
}
