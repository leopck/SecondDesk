#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "core/away_access.h"

#include <windows.h>

#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace seconddesk::win32 {

struct CapturedProcess {
    bool started = false;
    bool timedOut = false;
    DWORD exitCode = 0;
    std::string output;  // stdout, plus stderr when asked for
};

// Runs a console program without a window. Stops it on timeout or when
// stopEvent is set.
CapturedProcess runCaptured(const std::wstring& executable,
                            const std::vector<std::wstring>& arguments,
                            bool includeStderr,
                            DWORD timeoutMs,
                            HANDLE stopEvent);

// Asks the installed Tailscale app for its state, and joins the home server,
// on a worker thread. Posts notifyMsg to the window after each change. All
// public functions are for the UI thread.
class TailscaleMonitor {
public:
    TailscaleMonitor();
    ~TailscaleMonitor();
    TailscaleMonitor(const TailscaleMonitor&) = delete;
    TailscaleMonitor& operator=(const TailscaleMonitor&) = delete;

    static std::wstring findCli();

    // Does nothing while an earlier request is still running.
    void refresh(HWND notifyHwnd, UINT notifyMsg);
    // Runs after a status check that is still running.
    void join(const std::string& serverAddress, const std::string& key, HWND notifyHwnd, UINT notifyMsg);

    struct Snapshot {
        bool checked = false;
        bool joining = false;
        bool installed = false;
        std::optional<core::TailscaleStatus> status;
        std::string joinError;
    };
    Snapshot snapshot() const;
    bool busy() const;

private:
    void run(HWND notifyHwnd, UINT notifyMsg, std::function<void()> work);
    void readStatus();
    void joinServer(const std::string& serverAddress, const std::string& key);

    HANDLE stopEvent_ = nullptr;
    std::thread worker_;
    mutable std::mutex mutex_;
    bool busy_ = false;
    std::function<void()> next_;
    Snapshot snapshot_;
};

// Runs the same code as the Away from home tab without a window, for the
// Windows test in CI. Joins when server is given. Writes key=value lines.
int runAwayTest(const std::wstring& outputFile, const std::wstring& server, const std::wstring& key);

}  // namespace seconddesk::win32
