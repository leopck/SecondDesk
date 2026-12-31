#include "win32/win32_tailscale.h"

#include "win32/win32_util.h"

#include <cstdint>
#include <utility>

namespace seconddesk::win32 {
namespace {

constexpr DWORD kStatusTimeoutMs = 5000;
constexpr DWORD kJoinTimeoutMs = 40000;  // Tailscale itself gives up after 30 s.
constexpr std::size_t kMaxOutputBytes = 1024 * 1024;

// Holds the one-time key for the time Tailscale needs to read it. The temp
// folder belongs to the user, and the file is gone when this object is.
class KeyFile {
public:
    explicit KeyFile(const std::string& key) {
        wchar_t folder[MAX_PATH + 1] = {};
        std::uint8_t random[16] = {};
        const DWORD length = GetTempPathW(MAX_PATH + 1, folder);
        if (length == 0 || length > MAX_PATH || !generateRandomBytes(random, sizeof(random))) {
            return;
        }
        std::wstring name = L"seconddesk-";
        for (const std::uint8_t byte : random) {
            name += L"0123456789abcdef"[byte >> 4];
            name += L"0123456789abcdef"[byte & 15];
        }
        path_ = joinPath(folder, name);
        const HANDLE file = CreateFileW(path_.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                        FILE_ATTRIBUTE_TEMPORARY, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            path_.clear();
            return;
        }
        DWORD written = 0;
        ok_ = WriteFile(file, key.data(), static_cast<DWORD>(key.size()), &written, nullptr) != FALSE &&
              written == key.size();
        CloseHandle(file);
    }
    ~KeyFile() {
        if (!path_.empty()) {
            DeleteFileW(path_.c_str());
        }
    }
    KeyFile(const KeyFile&) = delete;
    KeyFile& operator=(const KeyFile&) = delete;

    bool ok() const { return ok_; }
    const std::wstring& path() const { return path_; }

private:
    std::wstring path_;
    bool ok_ = false;
};

void readAvailable(HANDLE pipe, std::string& out) {
    char buffer[4096];
    DWORD available = 0;
    while (PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) && available != 0) {
        DWORD read = 0;
        if (!ReadFile(pipe, buffer, available < sizeof(buffer) ? available : sizeof(buffer), &read, nullptr) ||
            read == 0) {
            return;
        }
        if (out.size() < kMaxOutputBytes) {
            out.append(buffer, read);
        }
    }
}

}  // namespace

CapturedProcess runCaptured(const std::wstring& executable,
                            const std::vector<std::wstring>& arguments,
                            bool includeStderr,
                            DWORD timeoutMs,
                            HANDLE stopEvent) {
    CapturedProcess result;
    SECURITY_ATTRIBUTES inherit{};
    inherit.nLength = sizeof(inherit);
    inherit.bInheritHandle = TRUE;
    HANDLE readEnd = nullptr;
    HANDLE writeEnd = nullptr;
    if (!CreatePipe(&readEnd, &writeEnd, &inherit, 0)) {
        return result;
    }
    SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);
    const HANDLE nothing = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       &inherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nothing;
    startup.hStdOutput = writeEnd;
    startup.hStdError = includeStderr ? writeEnd : nothing;
    PROCESS_INFORMATION process{};
    std::wstring commandLine = quoteWindowsArgument(executable) + L" " + joinArguments(arguments);
    result.started = CreateProcessW(executable.c_str(), commandLine.data(), nullptr, nullptr, TRUE,
                                    CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE;
    CloseHandle(writeEnd);
    if (nothing != INVALID_HANDLE_VALUE) {
        CloseHandle(nothing);
    }

    if (result.started) {
        const ULONGLONG deadline = GetTickCount64() + timeoutMs;
        const HANDLE waits[2] = {process.hProcess, stopEvent};
        const DWORD count = stopEvent != nullptr ? 2 : 1;
        // Waiting for the exit, not for the end of the pipe: another program
        // started at the same moment may have inherited the write end.
        for (;;) {
            const DWORD waited = WaitForMultipleObjects(count, waits, FALSE, 50);
            readAvailable(readEnd, result.output);
            if (waited == WAIT_OBJECT_0) {
                break;
            }
            if (waited != WAIT_TIMEOUT || GetTickCount64() >= deadline) {
                result.timedOut = true;
                TerminateProcess(process.hProcess, 1);
                WaitForSingleObject(process.hProcess, 2000);
                break;
            }
        }
        GetExitCodeProcess(process.hProcess, &result.exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    CloseHandle(readEnd);
    return result;
}

TailscaleMonitor::TailscaleMonitor() : stopEvent_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}

TailscaleMonitor::~TailscaleMonitor() {
    SetEvent(stopEvent_);
    if (worker_.joinable()) {
        worker_.join();
    }
    CloseHandle(stopEvent_);
}

std::wstring TailscaleMonitor::findCli() {
    const std::wstring path = joinPath(joinPath(getProgramFilesDir(), L"Tailscale"), L"tailscale.exe");
    return fileExists(path) ? path : std::wstring{};
}

void TailscaleMonitor::run(HWND notifyHwnd, UINT notifyMsg, std::function<void()> work) {
    if (worker_.joinable()) {
        worker_.join();  // It has set busy_ to false, so it is about to end.
    }
    busy_ = true;
    worker_ = std::thread([this, notifyHwnd, notifyMsg, work = std::move(work)]() mutable {
        while (work) {
            work();
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                work = std::exchange(next_, nullptr);
                busy_ = static_cast<bool>(work);
            }
            PostMessageW(notifyHwnd, notifyMsg, 0, 0);
        }
    });
}

void TailscaleMonitor::readStatus() {
    const std::wstring cli = findCli();
    std::optional<core::TailscaleStatus> status;
    if (!cli.empty()) {
        const CapturedProcess result =
            runCaptured(cli, {L"status", L"--json", L"--peers=false"}, false, kStatusTimeoutMs, stopEvent_);
        core::TailscaleStatus parsed;
        if (result.started && !result.timedOut && core::parseTailscaleStatus(result.output, parsed)) {
            status = parsed;
        }
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    snapshot_.checked = true;
    snapshot_.installed = !cli.empty();
    snapshot_.status = status;
}

void TailscaleMonitor::refresh(HWND notifyHwnd, UINT notifyMsg) {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (busy_) {
            return;
        }
    }
    run(notifyHwnd, notifyMsg, [this]() { readStatus(); });
}

void TailscaleMonitor::join(const std::string& serverAddress,
                            const std::string& key,
                            HWND notifyHwnd,
                            UINT notifyMsg) {
    std::function<void()> work = [this, serverAddress, key]() { joinServer(serverAddress, key); };
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (snapshot_.joining) {
            return;
        }
        snapshot_.joining = true;
        snapshot_.joinError.clear();
        if (busy_) {
            next_ = std::move(work);
            return;
        }
    }
    run(notifyHwnd, notifyMsg, std::move(work));
}

void TailscaleMonitor::joinServer(const std::string& serverAddress, const std::string& key) {
    // Tailscale may have been signed in since the window last asked. Joining
    // now would take this PC off that other network.
    readStatus();
    std::string error;
    const Snapshot now = snapshot();
    if (!core::summarizeAwayAccess(now.installed, now.status ? &*now.status : nullptr, true).canJoin) {
        error = "Tailscale is already in use on this PC. Sign out in Tailscale first.";
    } else {
        const KeyFile keyFile(key);
        if (!keyFile.ok()) {
            error = "Could not write to the Windows temp folder.";
        } else {
            std::vector<std::wstring> arguments;
            for (const std::string& argument :
                 core::buildTailscaleJoinArgs(serverAddress, narrow(keyFile.path()))) {
                arguments.push_back(widen(argument));
            }
            const CapturedProcess result = runCaptured(findCli(), arguments, true, kJoinTimeoutMs, stopEvent_);
            if (!result.started || result.timedOut || result.exitCode != 0) {
                error = core::plainJoinError(result.output, result.timedOut);
            }
        }
    }
    readStatus();
    const std::lock_guard<std::mutex> lock(mutex_);
    snapshot_.joining = false;
    snapshot_.joinError = error;
}

TailscaleMonitor::Snapshot TailscaleMonitor::snapshot() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
}

bool TailscaleMonitor::busy() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return busy_;
}

int runAwayTest(const std::wstring& outputFile, const std::wstring& server, const std::wstring& key) {
    TailscaleMonitor monitor;
    std::string error;
    monitor.refresh(nullptr, WM_NULL);
    if (!server.empty()) {
        std::string address;
        std::string joinKey;
        if (core::normalizeServerAddress(narrow(server), address, error) &&
            core::validateJoinKey(narrow(key), joinKey, error)) {
            // Right after refresh() on purpose: the request has to wait its turn.
            monitor.join(address, joinKey, nullptr, WM_NULL);
        }
    }
    while (monitor.busy()) {
        Sleep(50);
    }
    const TailscaleMonitor::Snapshot s = monitor.snapshot();
    const core::AwaySummary summary = core::summarizeAwayAccess(s.installed, s.status ? &*s.status : nullptr, true);
    const std::string text = "state=" + (s.status ? s.status->backendState : std::string("none")) +
                             "\ntitle=" + summary.title + "\naddress=" + summary.address +
                             "\nname=" + (s.status ? s.status->deviceName : std::string()) +
                             "\nerror=" + (error.empty() ? s.joinError : error) + "\n";
    return writeUtf8File(outputFile, text) ? 0 : 1;
}

}  // namespace seconddesk::win32
