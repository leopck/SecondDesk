#include "win32/win32_sunshine.h"
#include "win32/win32_tailscale.h"
#include "win32/win32_theme.h"
#include "win32/win32_ui.h"

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <windows.h>

#include <string>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comInitialized = SUCCEEDED(comResult);
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    seconddesk::win32::enableProcessDarkMode();

    int exitCode = 0;
    bool handledMode = false;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != nullptr) {
        for (int i = 1; i < argc; ++i) {
            const std::wstring arg = argv[i];
            if (arg == L"--service-action" && i + 1 < argc) {
                const std::wstring action = argv[i + 1];
                std::wstring message;
                const bool ok = seconddesk::win32::Win32SunshineBackend::performServiceAction(action, message);
                MessageBoxW(nullptr, message.c_str(), L"SecondDesk",
                            MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
                exitCode = ok ? 0 : 1;
                handledMode = true;
                break;
            }
            if (arg == L"--enable-host-sharing") {
                std::wstring overridePath;
                if (i + 2 < argc && std::wstring(argv[i + 1]) == L"--config-path") {
                    overridePath = argv[i + 2];
                }
                std::wstring message;
                const bool ok =
                    seconddesk::win32::Win32SunshineBackend::enableHostSharingAndRestart(overridePath, message);
                exitCode = ok ? 0 : 1;
                handledMode = true;
                break;
            }
            if (arg == L"--away-test" && i + 1 < argc) {
                const bool join = i + 3 < argc;
                exitCode = seconddesk::win32::runAwayTest(argv[i + 1], join ? argv[i + 2] : L"",
                                                          join ? argv[i + 3] : L"");
                handledMode = true;
                break;
            }
            if (arg == L"--ui-test") {
                if (i + 1 >= argc || std::wstring(argv[i + 1]).empty()) {
                    exitCode = 2;
                } else {
                    exitCode = seconddesk::win32::runUiTest(instance, argv[i + 1]);
                }
                handledMode = true;
                break;
            }
        }
        LocalFree(argv);
    }
    if (!handledMode) {
        exitCode = seconddesk::win32::runLauncher(instance, showCommand);
    }
    if (comInitialized) {
        CoUninitialize();
    }
    return exitCode;
}
