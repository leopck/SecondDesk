#include "win32/win32_process.h"

#include "win32/win32_util.h"

#include <cstring>

namespace seconddesk::win32 {
namespace {

HANDLE openNullHandle(DWORD access, bool inherit) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = inherit ? TRUE : FALSE;
    return CreateFileW(L"NUL", access, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
}

void closeIfValid(HANDLE& handle) {
    if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
    }
    handle = nullptr;
}

}  // namespace

HelperJob::~HelperJob() {
    stopAll();
}

bool HelperJob::ensureCreated(std::wstring& error) {
    if (job_ != nullptr) {
        return true;
    }
    HANDLE created = CreateJobObjectW(nullptr, nullptr);
    if (created == nullptr) {
        error = formatWin32Error(GetLastError());
        return false;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(created, JobObjectExtendedLimitInformation, &info, sizeof(info))) {
        error = formatWin32Error(GetLastError());
        CloseHandle(created);
        return false;
    }
    job_ = created;
    return true;
}

bool HelperJob::startHelper(const std::wstring& executable,
                            const std::vector<std::wstring>& arguments,
                            const std::wstring& workingDirectory,
                            const std::string& stdinSecretLine,
                            std::wstring& error) {
    error.clear();
    if (!fileExists(executable)) {
        error = L"Helper program is missing: " + fileNameOf(executable);
        return false;
    }
    if (!ensureCreated(error)) {
        return false;
    }

    HANDLE stdinRead = nullptr;
    HANDLE stdinWrite = nullptr;
    HANDLE nulOut = openNullHandle(GENERIC_WRITE, true);

    if (!stdinSecretLine.empty()) {
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;
        if (!CreatePipe(&stdinRead, &stdinWrite, &sa, 0)) {
            error = formatWin32Error(GetLastError());
            closeIfValid(nulOut);
            return false;
        }
        SetHandleInformation(stdinWrite, HANDLE_FLAG_INHERIT, 0);
    } else {
        stdinRead = openNullHandle(GENERIC_READ, true);
    }

    std::wstring cmdLine = quoteWindowsArgument(executable);
    if (!arguments.empty()) {
        cmdLine.push_back(L' ');
        cmdLine += joinArguments(arguments);
    }

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = stdinRead;
    startup.hStdOutput = nulOut;
    startup.hStdError = nulOut;

    PROCESS_INFORMATION proc{};
    const std::wstring workDir = workingDirectory.empty() ? directoryOf(executable) : workingDirectory;
    const DWORD flags = CREATE_NO_WINDOW | CREATE_SUSPENDED;
    const BOOL created = CreateProcessW(executable.c_str(), cmdLine.data(), nullptr, nullptr, TRUE, flags, nullptr,
                                        workDir.c_str(), &startup, &proc);

    closeIfValid(stdinRead);
    closeIfValid(nulOut);

    if (!created) {
        error = formatWin32Error(GetLastError());
        closeIfValid(stdinWrite);
        return false;
    }

    if (!AssignProcessToJobObject(job_, proc.hProcess)) {
        const DWORD err = GetLastError();
        TerminateProcess(proc.hProcess, 1);
        CloseHandle(proc.hThread);
        CloseHandle(proc.hProcess);
        closeIfValid(stdinWrite);
        error = formatWin32Error(err);
        return false;
    }

    ResumeThread(proc.hThread);
    CloseHandle(proc.hThread);

    if (stdinWrite != nullptr) {
        const std::string payload = stdinSecretLine + "\n";
        DWORD written = 0;
        WriteFile(stdinWrite, payload.data(), static_cast<DWORD>(payload.size()), &written, nullptr);
        CloseHandle(stdinWrite);
    }

    processes_.push_back(proc.hProcess);
    return true;
}

void HelperJob::stopAll() {
    if (job_ != nullptr) {
        TerminateJobObject(job_, 0);
        CloseHandle(job_);
        job_ = nullptr;
    }
    for (HANDLE proc : processes_) {
        if (proc != nullptr) {
            WaitForSingleObject(proc, 1000);
            CloseHandle(proc);
        }
    }
    processes_.clear();
}

bool HelperJob::hasRunningHelpers() const {
    for (HANDLE proc : processes_) {
        if (proc != nullptr && WaitForSingleObject(proc, 0) == WAIT_TIMEOUT) {
            return true;
        }
    }
    return false;
}

StreamProcessRunner::~StreamProcessRunner() {
    detachAndStopWatching();
}

bool StreamProcessRunner::start(const std::wstring& executable,
                                const std::vector<std::wstring>& arguments,
                                const std::wstring& workingDirectory,
                                HWND notifyHwnd,
                                UINT lineMsg,
                                UINT endedMsg,
                                std::wstring& error) {
    error.clear();
    if (running_.load()) {
        error = L"A connection is already running.";
        return false;
    }
    if (readerThread_.joinable()) {
        readerThread_.join();
    }
    if (!fileExists(executable)) {
        error = L"The streaming client could not be found. Check Settings > About & Licenses.";
        return false;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE outRead = nullptr;
    HANDLE outWrite = nullptr;
    if (!CreatePipe(&outRead, &outWrite, &sa, 0)) {
        error = formatWin32Error(GetLastError());
        return false;
    }
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    HANDLE nulIn = openNullHandle(GENERIC_READ, true);

    std::wstring cmdLine = quoteWindowsArgument(executable);
    if (!arguments.empty()) {
        cmdLine.push_back(L' ');
        cmdLine += joinArguments(arguments);
    }

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nulIn;
    startup.hStdOutput = outWrite;
    startup.hStdError = outWrite;

    PROCESS_INFORMATION proc{};
    const std::wstring workDir = workingDirectory.empty() ? directoryOf(executable) : workingDirectory;
    const BOOL ok = CreateProcessW(executable.c_str(), cmdLine.data(), nullptr, nullptr, TRUE, 0, nullptr,
                                   workDir.c_str(), &startup, &proc);

    closeIfValid(outWrite);
    closeIfValid(nulIn);

    if (!ok) {
        error = formatWin32Error(GetLastError());
        closeIfValid(outRead);
        return false;
    }

    CloseHandle(proc.hThread);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        process_ = proc.hProcess;
        stdoutRead_ = outRead;
    }
    stopWatching_.store(false);
    running_.store(true);

    readerThread_ = std::thread([this, notifyHwnd, lineMsg, endedMsg, outRead, hProc = proc.hProcess]() {
        std::string pending;
        char buffer[2048];
        for (;;) {
            DWORD bytesRead = 0;
            const BOOL readOk = ReadFile(outRead, buffer, sizeof(buffer), &bytesRead, nullptr);
            if (!readOk || bytesRead == 0) {
                break;
            }
            pending.append(buffer, bytesRead);
            for (;;) {
                const std::size_t nl = pending.find('\n');
                if (nl == std::string::npos) {
                    break;
                }
                std::string line = pending.substr(0, nl);
                pending.erase(0, nl + 1);
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (!stopWatching_.load() && notifyHwnd != nullptr &&
                    line.rfind("PRODUCTIVITY_SERVICE ", 0) == 0) {
                    auto* copy = new std::string(std::move(line));
                    if (!PostMessageW(notifyHwnd, lineMsg, 0, reinterpret_cast<LPARAM>(copy))) {
                        delete copy;
                    }
                }
            }
        }
        if (!pending.empty() && !stopWatching_.load() && notifyHwnd != nullptr &&
            pending.rfind("PRODUCTIVITY_SERVICE ", 0) == 0) {
            auto* copy = new std::string(std::move(pending));
            if (!PostMessageW(notifyHwnd, lineMsg, 0, reinterpret_cast<LPARAM>(copy))) {
                delete copy;
            }
        }

        DWORD exitCode = 0;
        if (hProc != nullptr) {
            WaitForSingleObject(hProc, INFINITE);
            GetExitCodeProcess(hProc, &exitCode);
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            closeIfValid(process_);
            closeIfValid(stdoutRead_);
        }
        running_.store(false);
        if (!stopWatching_.load() && notifyHwnd != nullptr) {
            PostMessageW(notifyHwnd, endedMsg, static_cast<WPARAM>(exitCode), 0);
        }
    });
    return true;
}

void StreamProcessRunner::stop() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (process_ != nullptr) {
        TerminateProcess(process_, 0);
    }
}

void StreamProcessRunner::detachAndStopWatching() {
    stopWatching_.store(true);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        closeIfValid(stdoutRead_);
    }
    if (readerThread_.joinable()) {
        if (running_.load()) {
            readerThread_.detach();
        } else {
            readerThread_.join();
        }
    }
}

PairProcessRunner::~PairProcessRunner() {
    cancel();
}

bool PairProcessRunner::start(const std::wstring& executable,
                              const std::vector<std::wstring>& arguments,
                              const std::wstring& workingDirectory,
                              HWND notifyHwnd,
                              UINT endedMsg,
                              std::wstring& error) {
    error.clear();
    if (running_.load()) {
        error = L"Pairing is already in progress.";
        return false;
    }
    if (waitThread_.joinable()) {
        waitThread_.join();
    }
    if (!fileExists(executable)) {
        error = L"The streaming client could not be found. Check Settings > About & Licenses.";
        return false;
    }
    std::wstring cmdLine = quoteWindowsArgument(executable);
    if (!arguments.empty()) {
        cmdLine.push_back(L' ');
        cmdLine += joinArguments(arguments);
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION proc{};
    const std::wstring workDir = workingDirectory.empty() ? directoryOf(executable) : workingDirectory;
    if (!CreateProcessW(executable.c_str(), cmdLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        workDir.c_str(), &startup, &proc)) {
        error = formatWin32Error(GetLastError());
        return false;
    }
    CloseHandle(proc.hThread);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        process_ = proc.hProcess;
    }
    cancelled_.store(false);
    running_.store(true);
    waitThread_ = std::thread([this, notifyHwnd, endedMsg, hProc = proc.hProcess]() {
        DWORD exitCode = 1;
        if (hProc != nullptr) {
            WaitForSingleObject(hProc, INFINITE);
            GetExitCodeProcess(hProc, &exitCode);
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            closeIfValid(process_);
        }
        running_.store(false);
        if (!cancelled_.load() && notifyHwnd != nullptr) {
            PostMessageW(notifyHwnd, endedMsg, static_cast<WPARAM>(exitCode), 0);
        }
    });
    return true;
}

void PairProcessRunner::cancel() {
    cancelled_.store(true);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (process_ != nullptr) {
            TerminateProcess(process_, 1);
        }
    }
    if (waitThread_.joinable()) {
        waitThread_.join();
    }
}

}  // namespace seconddesk::win32
