#include "curtain.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cwctype>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#endif

namespace seconddesk::curtain {
namespace {

#ifdef _WIN32
class NativeCurtain {
public:
    bool activate() {
        restore();
        std::unique_lock<std::mutex> lock(mutex_);
        stopping_ = false;
        ready_ = false;
        succeeded_ = false;
        thread_ = std::thread(&NativeCurtain::run, this);
        condition_.wait(lock, [&] { return ready_; });
        return succeeded_;
    }

    void restore() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
            if (thread_.joinable()) {
                PostThreadMessageW(threadId_, wmRestore(), 0, 0);
            }
        }
        if (thread_.joinable()) {
            thread_.join();
        }
    }

private:
    static UINT wmRestore() { static const UINT value = WM_APP + 83; return value; }

    static std::wstring upper(std::wstring value) {
        std::transform(value.begin(), value.end(), value.begin(), [](wchar_t c) {
            return static_cast<wchar_t>(std::towupper(c));
        });
        return value;
    }

    static bool virtualMonitor(HMONITOR monitor) {
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(monitor, &info)) {
            return false;
        }
        DISPLAY_DEVICEW device{};
        device.cb = sizeof(device);
        if (!EnumDisplayDevicesW(info.szDevice, 0, &device, 0)) {
            return false;
        }
        const std::wstring identity = upper(std::wstring(device.DeviceID) + L" " +
                                            device.DeviceString + L" " + info.szDevice);
        return identity.find(L"ROOT\\") != std::wstring::npos ||
               identity.find(L"IDDCX") != std::wstring::npos ||
               identity.find(L"SUDOVDA") != std::wstring::npos ||
               identity.find(L"VIRTUAL DISPLAY") != std::wstring::npos;
    }

    static BOOL CALLBACK monitorCallback(HMONITOR monitor, HDC, LPRECT rect,
                                         LPARAM context) {
        auto& monitors = *reinterpret_cast<std::vector<std::pair<RECT, bool>>*>(context);
        monitors.emplace_back(*rect, virtualMonitor(monitor));
        return TRUE;
    }

    static LRESULT CALLBACK windowProcedure(HWND window, UINT message,
                                            WPARAM wparam, LPARAM lparam) {
        if (message == WM_CLOSE) {
            return 0;
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }

    void run() {
        threadId_ = GetCurrentThreadId();
        MSG message{};
        PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
        const wchar_t* className = L"SecondDeskPrivacyCurtain";
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = windowProcedure;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        windowClass.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        windowClass.lpszClassName = className;
        RegisterClassW(&windowClass);

        std::vector<std::pair<RECT, bool>> monitors;
        EnumDisplayMonitors(nullptr, nullptr, monitorCallback,
                            reinterpret_cast<LPARAM>(&monitors));
        bool success = true;
        for (const auto& monitor : monitors) {
            if (monitor.second) {
                continue;
            }
            const RECT& rect = monitor.first;
            HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                className, L"", WS_POPUP | WS_VISIBLE, rect.left, rect.top,
                rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr,
                GetModuleHandleW(nullptr), nullptr);
            if (window == nullptr) {
                success = false;
            } else {
                windows_.push_back(window);
            }
        }
        SendMessageTimeoutW(HWND_BROADCAST, WM_SYSCOMMAND, SC_MONITORPOWER, 2,
                            SMTO_ABORTIFHUNG, 1000, nullptr);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            succeeded_ = success;
            ready_ = true;
            condition_.notify_all();
        }
        while (!stopping_) {
            const BOOL result = GetMessageW(&message, nullptr, 0, 0);
            if (result <= 0) {
                break;
            }
            if (message.message == wmRestore()) {
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        for (HWND window : windows_) {
            DestroyWindow(window);
        }
        windows_.clear();
        SendMessageTimeoutW(HWND_BROADCAST, WM_SYSCOMMAND, SC_MONITORPOWER, -1,
                            SMTO_ABORTIFHUNG, 1000, nullptr);
    }

    std::mutex mutex_;
    std::condition_variable condition_;
    std::thread thread_;
    DWORD threadId_ = 0;
    std::vector<HWND> windows_;
    std::atomic<bool> stopping_{false};
    bool ready_ = false;
    bool succeeded_ = false;
};

NativeCurtain& nativeCurtain() {
    static NativeCurtain instance;
    return instance;
}
#endif

CurtainPlatform nativePlatform() {
#ifdef _WIN32
    return {[] { return nativeCurtain().activate(); },
            [] { nativeCurtain().restore(); }};
#else
    // Core-only platforms perform no display operation. State transitions are
    // still exercised by the cross-platform test runner.
    return {[] { return true; }, [] {}};
#endif
}

} // namespace

CurtainController::CurtainController() : CurtainController(nativePlatform()) {}
CurtainController::CurtainController(CurtainPlatform platform)
    : platform_(std::move(platform)) {}

CurtainController::~CurtainController() { stop(); }

bool CurtainController::start(std::uint32_t parentPid) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (state_ == CurtainState::CurtainActive) {
            return true;
        }
        if (!platform_.activate || !platform_.restore) {
            return false;
        }
        state_ = CurtainState::CurtainActive;
        if (!platform_.activate()) {
            platform_.restore();
            state_ = CurtainState::MonitorsNormal;
            return false;
        }
    }
    if (watchdog_.joinable()) {
        watchdog_.join();
    }
    if (parentPid != 0) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopWatchdog_ = false;
        }
        watchdog_ = std::thread(&CurtainController::watchdogLoop, this, parentPid);
    }
    return true;
}

void CurtainController::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopWatchdog_ = true;
        condition_.notify_all();
        if (state_ == CurtainState::CurtainActive) {
            state_ = CurtainState::MonitorsNormal;
            platform_.restore();
        }
    }
    if (watchdog_.joinable() && watchdog_.get_id() != std::this_thread::get_id()) {
        watchdog_.join();
    }
}

void CurtainController::disconnect() { stop(); }

CurtainState CurtainController::state() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

void CurtainController::watchdogLoop(std::uint32_t parentPid) {
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (condition_.wait_for(lock, std::chrono::milliseconds(200),
                                    [&] { return stopWatchdog_; })) {
                return;
            }
        }
        if (!processAlive(parentPid)) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (state_ == CurtainState::CurtainActive) {
                state_ = CurtainState::MonitorsNormal;
                platform_.restore();
            }
            stopWatchdog_ = true;
            return;
        }
    }
}

bool CurtainController::processAlive(std::uint32_t pid) {
    if (pid == 0) {
        return false;
    }
#ifdef _WIN32
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION,
                                 FALSE, pid);
    if (process == nullptr) {
        return false;
    }
    const DWORD result = WaitForSingleObject(process, 0);
    CloseHandle(process);
    return result == WAIT_TIMEOUT;
#else
    if (kill(static_cast<int>(pid), 0) == 0) {
        return true;
    }
    return errno == EPERM;
#endif
}

CurtainGuard::CurtainGuard(CurtainController& controller, std::uint32_t parentPid)
    : controller_(controller), active_(controller.start(parentPid)) {}

CurtainGuard::~CurtainGuard() {
    if (active_) {
        controller_.stop();
    }
}

bool CurtainGuard::active() const { return active_; }

const char* curtainUsageScope() {
    return "Privacy curtain for an unlocked user session only. This is not Winlogon "
           "lock isolation. Always stop other privacy-sensitive desktop access before "
           "relying on a black window or monitor blanking.";
}

} // namespace seconddesk::curtain
