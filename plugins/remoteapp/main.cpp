#include "remoteapp.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {
std::atomic<bool> running{true};
#ifdef _WIN32
void stopSignal(int) { running = false; }
#endif

void usage() {
    std::cerr << "SecondDeskRemoteApp [--pid PID | --title SUBSTRING |"
                 " --window DECIMAL_HANDLE]\n"
                 "With no selector, the current foreground window is tracked.\n";
}

#ifdef _WIN32
struct Selection {
    DWORD pid = 0;
    std::wstring title;
    HWND result = nullptr;
};

BOOL CALLBACK selectWindow(HWND window, LPARAM parameter) {
    auto& selection = *reinterpret_cast<Selection*>(parameter);
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER) != nullptr) {
        return TRUE;
    }
    if (selection.pid != 0) {
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        if (pid == selection.pid) {
            selection.result = window;
            return FALSE;
        }
    } else {
        const int length = GetWindowTextLengthW(window);
        std::wstring title(static_cast<std::size_t>(length) + 1, L'\0');
        GetWindowTextW(window, title.data(), length + 1);
        if (title.find(selection.title) != std::wstring::npos) {
            selection.result = window;
            return FALSE;
        }
    }
    return TRUE;
}

std::wstring wide(const std::string& text) {
    const int count = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    std::wstring result(static_cast<std::size_t>(std::max(count - 1, 0)), L'\0');
    if (!result.empty()) {
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, result.data(), count);
    }
    return result;
}
#endif
}

int main(int argc, char** argv) {
    std::string option;
    std::string value;
    if (argc == 3) {
        option = argv[1];
        value = argv[2];
    } else if (argc != 1) {
        usage();
        return 2;
    }
#ifdef _WIN32
    HWND selected = nullptr;
    if (option.empty()) {
        selected = GetForegroundWindow();
    } else if (option == "--window") {
        try {
            selected = reinterpret_cast<HWND>(
                static_cast<seconddesk::remoteapp::WindowHandle>(std::stoull(value)));
        } catch (const std::exception&) {
            usage();
            return 2;
        }
    } else if (option == "--pid" || option == "--title") {
        Selection selection;
        if (option == "--pid") {
            try {
                selection.pid = static_cast<DWORD>(std::stoul(value));
            } catch (const std::exception&) {
                usage();
                return 2;
            }
        } else {
            selection.title = wide(value);
        }
        EnumWindows(selectWindow, reinterpret_cast<LPARAM>(&selection));
        selected = selection.result;
    } else {
        usage();
        return 2;
    }
    if (selected == nullptr || !IsWindow(selected)) {
        std::cerr << "No matching top-level window was found\n";
        return 1;
    }
    std::cout << seconddesk::remoteapp::remoteAppIsolationLimits() << '\n';
    seconddesk::remoteapp::RemoteAppWatcher watcher(
        reinterpret_cast<seconddesk::remoteapp::WindowHandle>(selected),
        [](const std::string& update) { std::cout << update << std::endl; });
    std::string error;
    if (!watcher.start(error)) {
        std::cerr << error << '\n';
        return 1;
    }
    std::signal(SIGINT, stopSignal);
    std::signal(SIGTERM, stopSignal);
    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    watcher.stop();
    return 0;
#else
    (void)option;
    (void)value;
    std::cout << seconddesk::remoteapp::remoteAppIsolationLimits() << '\n';
    std::cerr << "Live EnumWindows and SetWinEventHook tracking requires Windows\n";
    return 1;
#endif
}
