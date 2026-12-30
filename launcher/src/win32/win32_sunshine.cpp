#include "win32/win32_sunshine.h"

#include "win32/win32_theme.h"
#include "win32/win32_util.h"

#include <shellapi.h>
#include <winhttp.h>

#include <algorithm>
#include <cwctype>

namespace seconddesk::win32 {
namespace {

core::ServiceOperationResult failureForError(DWORD error, const wchar_t* verb) {
    core::ServiceOperationResult result;
    result.ok = false;
    if (error == ERROR_SERVICE_DOES_NOT_EXIST) {
        result.elevationRequired = false;
        result.message = "This PC is not set up to accept connections yet. Re-run the installer and choose Workstation or Host.";
    } else if (error == ERROR_ACCESS_DENIED) {
        result.elevationRequired = true;
        result.message = "Administrator permission is needed to ";
        result.message += narrow(verb);
        result.message += " connections to this PC.";
    } else {
        result.elevationRequired = false;
        result.message = narrow(formatWin32Error(error));
    }
    return result;
}

class ServiceHandle {
public:
    ServiceHandle(SC_HANDLE handle, bool close) : handle_(handle), close_(close) {}
    ~ServiceHandle() {
        if (handle_ != nullptr && close_) {
            CloseServiceHandle(handle_);
        }
    }
    ServiceHandle(const ServiceHandle&) = delete;
    ServiceHandle& operator=(const ServiceHandle&) = delete;
    SC_HANDLE get() const { return handle_; }

private:
    SC_HANDLE handle_;
    bool close_;
};

class InternetHandle {
public:
    explicit InternetHandle(HINTERNET handle = nullptr) : handle_(handle) {}
    ~InternetHandle() {
        if (handle_ != nullptr) {
            WinHttpCloseHandle(handle_);
        }
    }
    InternetHandle(const InternetHandle&) = delete;
    InternetHandle& operator=(const InternetHandle&) = delete;
    HINTERNET get() const { return handle_; }
    explicit operator bool() const { return handle_ != nullptr; }

private:
    HINTERNET handle_;
};

std::wstring trimWide(std::wstring text) {
    while (!text.empty()) {
        const wchar_t c = text.back();
        if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == L'.') {
            text.pop_back();
        } else {
            break;
        }
    }
    return text;
}

std::string winHttpErrorText(DWORD code) {
    HMODULE module = GetModuleHandleW(L"winhttp.dll");
    wchar_t* buffer = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD length = FormatMessageW(flags, module, code, 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::string result;
    if (length != 0 && buffer != nullptr) {
        result = narrow(trimWide(std::wstring(buffer, length)));
    }
    if (buffer != nullptr) {
        LocalFree(buffer);
    }
    if (result.empty()) {
        result = narrow(formatWin32Error(code));
    }
    return result;
}

}  // namespace

core::SunshineStatus Win32SunshineBackend::queryService() {
    core::SunshineStatus status;
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (scm == nullptr) {
        status.service = core::ServiceState::Unknown;
        status.detail = narrow(formatWin32Error(GetLastError()));
        return status;
    }
    ServiceHandle scmGuard(scm, true);
    SC_HANDLE service = OpenServiceW(scm, kServiceName, SERVICE_QUERY_STATUS);
    if (service == nullptr) {
        const DWORD error = GetLastError();
        if (error == ERROR_SERVICE_DOES_NOT_EXIST) {
            status.service = core::ServiceState::NotFound;
            status.detail = "Not installed";
        } else {
            status.service = core::ServiceState::Unknown;
            status.detail = narrow(formatWin32Error(error));
        }
        return status;
    }
    ServiceHandle serviceGuard(service, true);
    SERVICE_STATUS serviceStatus{};
    if (!QueryServiceStatus(service, &serviceStatus)) {
        status.service = core::ServiceState::Unknown;
        status.detail = narrow(formatWin32Error(GetLastError()));
        return status;
    }
    status.service = core::parseScmServiceState(serviceStatus.dwCurrentState);
    return status;
}

core::ServiceOperationResult Win32SunshineBackend::start() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (scm == nullptr) {
        return failureForError(GetLastError(), L"start");
    }
    ServiceHandle scmGuard(scm, true);
    SC_HANDLE service = OpenServiceW(scm, kServiceName, SERVICE_START | SERVICE_QUERY_STATUS);
    if (service == nullptr) {
        return failureForError(GetLastError(), L"start");
    }
    ServiceHandle serviceGuard(service, true);
    core::ServiceOperationResult result;
    if (!StartServiceW(service, 0, nullptr)) {
        const DWORD error = GetLastError();
        if (error == ERROR_SERVICE_ALREADY_RUNNING) {
            result.ok = true;
            result.message = "Connections to this PC are already on.";
        } else {
            return failureForError(error, L"start");
        }
    } else {
        result.ok = true;
        result.message = "Turning connections on.";
    }
    return result;
}

core::ServiceOperationResult Win32SunshineBackend::stop() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (scm == nullptr) {
        return failureForError(GetLastError(), L"stop");
    }
    ServiceHandle scmGuard(scm, true);
    SC_HANDLE service = OpenServiceW(scm, kServiceName, SERVICE_STOP | SERVICE_QUERY_STATUS);
    if (service == nullptr) {
        return failureForError(GetLastError(), L"stop");
    }
    ServiceHandle serviceGuard(service, true);
    SERVICE_STATUS serviceStatus{};
    core::ServiceOperationResult result;
    if (!ControlService(service, SERVICE_CONTROL_STOP, &serviceStatus)) {
        const DWORD error = GetLastError();
        if (error == ERROR_SERVICE_NOT_ACTIVE) {
            result.ok = true;
            result.message = "Connections to this PC are already off.";
        } else {
            return failureForError(error, L"stop");
        }
    } else {
        result.ok = true;
        result.message = "Turning connections off.";
    }
    return result;
}

core::ServiceOperationResult Win32SunshineBackend::restart() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (scm == nullptr) {
        return failureForError(GetLastError(), L"restart");
    }
    ServiceHandle scmGuard(scm, true);
    SC_HANDLE service = OpenServiceW(scm, kServiceName, SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS);
    if (service == nullptr) {
        return failureForError(GetLastError(), L"restart");
    }
    ServiceHandle serviceGuard(service, true);

    SERVICE_STATUS serviceStatus{};
    if (!QueryServiceStatus(service, &serviceStatus)) {
        return failureForError(GetLastError(), L"restart");
    }
    // Wait briefly if the service is still finishing startup (e.g., right after MSI install).
    for (int wait = 0; wait < 25 && serviceStatus.dwCurrentState == SERVICE_START_PENDING; ++wait) {
        Sleep(200);
        if (!QueryServiceStatus(service, &serviceStatus)) {
            break;
        }
    }
    const core::ServiceState state = core::parseScmServiceState(serviceStatus.dwCurrentState);
    if (state != core::ServiceState::Stopped && state != core::ServiceState::StopPending &&
        state != core::ServiceState::Unknown && state != core::ServiceState::NotFound) {
        if (!ControlService(service, SERVICE_CONTROL_STOP, &serviceStatus)) {
            const DWORD error = GetLastError();
            if (error != ERROR_SERVICE_NOT_ACTIVE && error != ERROR_SERVICE_CANNOT_ACCEPT_CTRL) {
                return failureForError(error, L"restart");
            }
        }
    }
    if (state != core::ServiceState::Stopped) {
        bool stopped = false;
        for (int attempt = 0; attempt < 75; ++attempt) {
            SERVICE_STATUS poll{};
            if (!QueryServiceStatus(service, &poll)) {
                break;
            }
            if (poll.dwCurrentState == SERVICE_STOPPED) {
                stopped = true;
                break;
            }
            if (poll.dwCurrentState == SERVICE_RUNNING && attempt == 5) {
                ControlService(service, SERVICE_CONTROL_STOP, &poll);
            }
            Sleep(200);
        }
        if (!stopped) {
            core::ServiceOperationResult result;
            result.ok = false;
            result.message = "Timed out waiting for the host service to stop.";
            return result;
        }
    }

    core::ServiceOperationResult result;
    if (!StartServiceW(service, 0, nullptr)) {
        const DWORD error = GetLastError();
        if (error == ERROR_SERVICE_ALREADY_RUNNING) {
            result.ok = true;
            result.message = "Host service is already running.";
        } else {
            return failureForError(error, L"restart");
        }
    } else {
        result.ok = true;
        result.message = "Restart requested for SunshineService.";
    }
    return result;
}

std::string Win32SunshineBackend::webUiUrl() const {
    return core::SunshineStatusController::defaultWebUiUrl();
}

bool Win32SunshineBackend::openWebUi(std::string* error) {
    const std::wstring url = widen(webUiUrl());
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        if (error != nullptr) {
            *error = narrow(formatWin32Error(static_cast<DWORD>(reinterpret_cast<INT_PTR>(result))));
        }
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Win32SunshineBackend::openPinPage(std::string* error) {
    const std::wstring url = widen(core::SunshineStatusController::defaultPinPageUrl());
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        if (error != nullptr) {
            *error = narrow(formatWin32Error(static_cast<DWORD>(reinterpret_cast<INT_PTR>(result))));
        }
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Win32SunshineBackend::performServiceAction(const std::wstring& action, std::wstring& message) {
    Win32SunshineBackend backend;
    core::ServiceOperationResult result;
    if (action == L"start") {
        result = backend.start();
    } else if (action == L"stop") {
        result = backend.stop();
    } else if (action == L"restart") {
        result = backend.restart();
    } else {
        message = L"Unknown service action: " + action;
        return false;
    }
    message = widen(result.message);
    return result.ok;
}

namespace {

bool equalsIgnoreCase(const std::wstring& a, const wchar_t* b) {
    if (b == nullptr) {
        return false;
    }
    const std::wstring bs(b);
    if (a.size() != bs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::towlower(a[i]) != std::towlower(bs[i])) {
            return false;
        }
    }
    return true;
}

std::wstring extractImageExecutable(const std::wstring& imagePath) {
    std::wstring trimmed = imagePath;
    while (!trimmed.empty() && std::iswspace(trimmed.front()) != 0) {
        trimmed.erase(trimmed.begin());
    }
    if (trimmed.empty()) {
        return {};
    }
    if (trimmed.front() == L'"') {
        const std::size_t endQuote = trimmed.find(L'"', 1);
        if (endQuote != std::wstring::npos) {
            return trimmed.substr(1, endQuote - 1);
        }
        return trimmed.substr(1);
    }
    const std::size_t exePos = trimmed.find(L".exe");
    if (exePos != std::wstring::npos) {
        return trimmed.substr(0, exePos + 4);
    }
    const std::size_t space = trimmed.find(L' ');
    return space == std::wstring::npos ? trimmed : trimmed.substr(0, space);
}

bool readRawFileBytes(const std::wstring& path, std::string& out) {
    out.clear();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > 16 * 1024 * 1024) {
        CloseHandle(file);
        return false;
    }
    out.resize(static_cast<std::size_t>(size.QuadPart));
    std::size_t offset = 0;
    while (offset < out.size()) {
        DWORD read = 0;
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(out.size() - offset, 1024 * 1024));
        if (!ReadFile(file, out.data() + offset, chunk, &read, nullptr)) {
            CloseHandle(file);
            out.clear();
            return false;
        }
        if (read == 0) {
            break;
        }
        offset += read;
    }
    CloseHandle(file);
    out.resize(offset);
    return true;
}

}  // namespace

std::wstring Win32SunshineBackend::resolveHostConfigPath() {
    wchar_t imageBuf[1024] = {};
    DWORD imageSize = sizeof(imageBuf);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\SunshineService",
                     L"ImagePath", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, imageBuf,
                     &imageSize) == ERROR_SUCCESS) {
        const std::wstring exePath = extractImageExecutable(imageBuf);
        if (!exePath.empty()) {
            std::wstring dir = directoryOf(exePath);
            if (equalsIgnoreCase(fileNameOf(dir), L"tools")) {
                dir = directoryOf(dir);
            }
            if (!dir.empty()) {
                return joinPath(dir, L"config\\sunshine.conf");
            }
        }
    }
    return joinPath(getProgramFilesDir(), L"Sunshine\\config\\sunshine.conf");
}

std::optional<core::HostSharingState> Win32SunshineBackend::tryReadHostSharingState() {
    std::string text;
    if (!readUtf8File(resolveHostConfigPath(), text)) {
        return std::nullopt;
    }
    return core::parseHostSharingConfig(text);
}

bool Win32SunshineBackend::enableHostSharingAndRestart(const std::wstring& overrideConfigPath,
                                                       std::wstring& message) {
    const std::wstring configPath =
        overrideConfigPath.empty() ? resolveHostConfigPath() : overrideConfigPath;
    const std::wstring configDir = directoryOf(configPath);
    if (!ensureDirectory(configDir)) {
        message = L"Could not create host configuration folder: " + configDir;
        return false;
    }

    std::string existing;
    if (fileExists(configPath) && !readRawFileBytes(configPath, existing)) {
        message = L"Could not read host configuration file: " + configPath;
        return false;
    }

    bool changed = false;
    const std::string updated = core::enableHostSharingIfMissing(existing, &changed);
    if (changed) {
        if (!writeUtf8File(configPath, updated)) {
            message = L"Could not write host configuration file: " + configPath;
            return false;
        }
    }

    if (changed && overrideConfigPath.empty()) {
        Win32SunshineBackend backend;
        const core::ServiceOperationResult restartResult = backend.restart();
        if (!restartResult.ok) {
            message = widen(restartResult.message);
            return false;
        }
    }

    message = changed ? L"Host sharing settings updated." : L"Host sharing settings already configured.";
    return true;
}

core::LocalHttpsProbe::Result WinHttpHttpsProbe::probe(const std::string& url, int timeoutMs) {
    core::LocalHttpsProbe::Result result;
    if (url.rfind("https://127.0.0.1:", 0) != 0 && url.rfind("https://localhost:", 0) != 0) {
        result.error = "only loopback HTTPS URLs are probed";
        return result;
    }
    const std::wstring urlWide = widen(url);
    if (urlWide.empty()) {
        result.error = "invalid HTTPS URL";
        return result;
    }

    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    wchar_t hostName[256] = {};
    wchar_t urlPath[1024] = {};
    components.lpszHostName = hostName;
    components.dwHostNameLength = static_cast<DWORD>(sizeof(hostName) / sizeof(hostName[0]));
    components.lpszUrlPath = urlPath;
    components.dwUrlPathLength = static_cast<DWORD>(sizeof(urlPath) / sizeof(urlPath[0]));
    if (!WinHttpCrackUrl(urlWide.c_str(), static_cast<DWORD>(urlWide.size()), 0, &components) ||
        components.nScheme != INTERNET_SCHEME_HTTPS || components.dwHostNameLength == 0) {
        result.error = "invalid loopback HTTPS URL";
        return result;
    }

    const int effectiveTimeout = std::max(timeoutMs, 100);
    InternetHandle session(WinHttpOpen(L"SecondDeskLauncher/0.2", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        result.error = winHttpErrorText(GetLastError());
        return result;
    }
    WinHttpSetTimeouts(session.get(), effectiveTimeout, effectiveTimeout, effectiveTimeout, effectiveTimeout);

    InternetHandle connection(WinHttpConnect(session.get(), hostName, components.nPort, 0));
    if (!connection) {
        result.error = winHttpErrorText(GetLastError());
        return result;
    }

    const wchar_t* requestPath = urlPath[0] != L'\0' ? urlPath : L"/";
    InternetHandle request(WinHttpOpenRequest(connection.get(), L"GET", requestPath, nullptr, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!request) {
        result.error = winHttpErrorText(GetLastError());
        return result;
    }

    DWORD securityFlags = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                          SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
    WinHttpSetOption(request.get(), WINHTTP_OPTION_SECURITY_FLAGS, &securityFlags, sizeof(securityFlags));

    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        result.error = winHttpErrorText(GetLastError());
        return result;
    }
    if (!WinHttpReceiveResponse(request.get(), nullptr)) {
        result.error = winHttpErrorText(GetLastError());
        return result;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
        result.reachable = true;
        result.statusCode = static_cast<int>(statusCode);
    } else {
        result.error = winHttpErrorText(GetLastError());
    }
    return result;
}

}  // namespace seconddesk::win32
