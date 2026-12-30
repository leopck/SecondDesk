#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace seconddesk::win32 {

// Owns a Windows Job Object configured with JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
// so every assigned helper stops when the job is reset, closed, or if the
// launcher crashes.
class HelperJob {
public:
    HelperJob() = default;
    ~HelperJob();
    HelperJob(const HelperJob&) = delete;
    HelperJob& operator=(const HelperJob&) = delete;

    bool ensureCreated(std::wstring& error);
    bool startHelper(const std::wstring& executable,
                     const std::vector<std::wstring>& arguments,
                     const std::wstring& workingDirectory,
                     const std::string& stdinSecretLine,
                     std::wstring& error);
    void stopAll();
    bool hasRunningHelpers() const;

private:
    HANDLE job_ = nullptr;
    std::vector<HANDLE> processes_;
};

// Runs one streaming session process, captures its stdout lines (for
// PRODUCTIVITY_SERVICE updates), and notifies the UI window when it exits.
// Intentionally NOT in HelperJob so closing the launcher window keeps the
// stream alive.
class StreamProcessRunner {
public:
    StreamProcessRunner() = default;
    ~StreamProcessRunner();
    StreamProcessRunner(const StreamProcessRunner&) = delete;
    StreamProcessRunner& operator=(const StreamProcessRunner&) = delete;

    bool start(const std::wstring& executable,
               const std::vector<std::wstring>& arguments,
               const std::wstring& workingDirectory,
               HWND notifyHwnd,
               UINT lineMsg,
               UINT endedMsg,
               std::wstring& error);
    bool isRunning() const { return running_.load(); }
    // Ends the active streaming session when the user clicks Disconnect.
    void stop();
    // Detaches the watcher thread if needed on process shutdown without
    // terminating the streaming client.
    void detachAndStopWatching();

private:
    std::atomic<bool> running_{false};
    std::atomic<bool> stopWatching_{false};
    std::mutex mutex_;
    HANDLE process_ = nullptr;
    HANDLE stdoutRead_ = nullptr;
    std::thread readerThread_;
};

// Runs one pairing process (`pair <host> --pin <NNNN>`) and posts completion
// back to the UI window.
class PairProcessRunner {
public:
    PairProcessRunner() = default;
    ~PairProcessRunner();
    PairProcessRunner(const PairProcessRunner&) = delete;
    PairProcessRunner& operator=(const PairProcessRunner&) = delete;

    bool start(const std::wstring& executable,
               const std::vector<std::wstring>& arguments,
               const std::wstring& workingDirectory,
               HWND notifyHwnd,
               UINT endedMsg,
               std::wstring& error);
    bool isRunning() const { return running_.load(); }
    void cancel();

private:
    std::atomic<bool> running_{false};
    std::atomic<bool> cancelled_{false};
    std::mutex mutex_;
    HANDLE process_ = nullptr;
    std::thread waitThread_;
};

}  // namespace seconddesk::win32
