#include "win32/win32_util.h"

#include <bcrypt.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace seconddesk::win32 {
namespace {

class HandleGuard {
public:
    explicit HandleGuard(HANDLE handle = INVALID_HANDLE_VALUE) : handle_(handle) {}
    ~HandleGuard() {
        if (valid()) {
            CloseHandle(handle_);
        }
    }
    HandleGuard(const HandleGuard&) = delete;
    HandleGuard& operator=(const HandleGuard&) = delete;

    bool valid() const { return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE; }
    HANDLE get() const { return handle_; }
    HANDLE* address() { return &handle_; }

private:
    HANDLE handle_;
};

std::wstring trimWhitespace(std::wstring text) {
    std::size_t begin = 0;
    while (begin < text.size()) {
        const wchar_t c = text[begin];
        if (c != L' ' && c != L'\t' && c != L'\r' && c != L'\n') {
            break;
        }
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin) {
        const wchar_t c = text[end - 1];
        if (c != L' ' && c != L'\t' && c != L'\r' && c != L'\n') {
            break;
        }
        --end;
    }
    return text.substr(begin, end - begin);
}

}  // namespace

std::wstring widen(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    UINT flags = MB_ERR_INVALID_CHARS;
    int length = MultiByteToWideChar(CP_UTF8, flags, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (length <= 0) {
        flags = 0;
        length = MultiByteToWideChar(CP_UTF8, flags, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    }
    if (length <= 0) {
        return {};
    }
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, flags, utf8.data(), static_cast<int>(utf8.size()), result.data(), length);
    return result;
}

std::string narrow(std::wstring_view wide) {
    if (wide.empty()) {
        return {};
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0,
                                           nullptr, nullptr);
    if (length <= 0) {
        return {};
    }
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), result.data(), length, nullptr,
                        nullptr);
    return result;
}

std::wstring joinPath(const std::wstring& base, const std::wstring& leaf) {
    if (base.empty()) {
        return leaf;
    }
    if (leaf.empty()) {
        return base;
    }
    std::wstring result = base;
    if (result.back() != L'\\' && result.back() != L'/') {
        result.push_back(L'\\');
    }
    if (leaf.front() == L'\\' || leaf.front() == L'/') {
        result.append(leaf.begin() + 1, leaf.end());
    } else {
        result.append(leaf);
    }
    return result;
}

std::wstring directoryOf(const std::wstring& path) {
    if (path.empty()) {
        return {};
    }
    const std::size_t separator = path.find_last_of(L"\\/");
    if (separator == std::wstring::npos) {
        return L".";
    }
    if (separator == 0) {
        return path.substr(0, 1);
    }
    if (separator == 2 && path[1] == L':') {
        return path.substr(0, 3);
    }
    return path.substr(0, separator);
}

std::wstring fileNameOf(const std::wstring& path) {
    const std::size_t separator = path.find_last_of(L"\\/");
    if (separator == std::wstring::npos) {
        return path;
    }
    return path.substr(separator + 1);
}

bool fileExists(const std::wstring& path) {
    if (path.empty()) {
        return false;
    }
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool directoryExists(const std::wstring& path) {
    if (path.empty()) {
        return false;
    }
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool ensureDirectory(const std::wstring& path) {
    if (path.empty()) {
        return false;
    }
    if (directoryExists(path)) {
        return true;
    }
    std::wstring current;
    current.reserve(path.size());
    for (std::size_t i = 0; i < path.size(); ++i) {
        const wchar_t c = path[i];
        current.push_back(c);
        if ((c == L'\\' || c == L'/') && current.size() > 3) {
            CreateDirectoryW(current.c_str(), nullptr);
        }
    }
    CreateDirectoryW(path.c_str(), nullptr);
    return directoryExists(path);
}

bool readUtf8File(const std::wstring& path, std::string& out) {
    out.clear();
    HandleGuard file(CreateFileW(path.c_str(), GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.valid()) {
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.get(), &size) || size.QuadPart < 0 || size.QuadPart > 16 * 1024 * 1024) {
        return false;
    }
    out.resize(static_cast<std::size_t>(size.QuadPart));
    std::size_t offset = 0;
    while (offset < out.size()) {
        DWORD read = 0;
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(out.size() - offset, 1024 * 1024));
        if (!ReadFile(file.get(), out.data() + offset, chunk, &read, nullptr)) {
            out.clear();
            return false;
        }
        if (read == 0) {
            break;
        }
        offset += read;
    }
    out.resize(offset);
    if (out.size() >= 3 && static_cast<unsigned char>(out[0]) == 0xEF &&
        static_cast<unsigned char>(out[1]) == 0xBB && static_cast<unsigned char>(out[2]) == 0xBF) {
        out.erase(0, 3);
    }
    return true;
}

bool writeBinaryFile(const std::wstring& path, const std::uint8_t* data, std::size_t size) {
    HandleGuard file(CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                                 nullptr));
    if (!file.valid()) {
        return false;
    }
    std::size_t offset = 0;
    while (offset < size) {
        DWORD written = 0;
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(size - offset, 1024 * 1024));
        if (!WriteFile(file.get(), data + offset, chunk, &written, nullptr) || written == 0) {
            return false;
        }
        offset += written;
    }
    FlushFileBuffers(file.get());
    return true;
}

bool writeUtf8File(const std::wstring& path, std::string_view data) {
    return writeBinaryFile(path, reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
}

std::wstring getEnvVar(const wchar_t* name) {
    if (name == nullptr || *name == L'\0') {
        return {};
    }
    const DWORD required = GetEnvironmentVariableW(name, nullptr, 0);
    if (required == 0) {
        return {};
    }
    std::wstring value(static_cast<std::size_t>(required), L'\0');
    const DWORD written = GetEnvironmentVariableW(name, value.data(), required);
    if (written == 0 || written >= required) {
        return {};
    }
    value.resize(written);
    return value;
}

std::wstring getLocalAppDataDir() {
    const std::wstring value = getEnvVar(L"LOCALAPPDATA");
    return value.empty() ? std::wstring(L".") : value;
}

std::wstring getUserProfileDir() {
    const std::wstring value = getEnvVar(L"USERPROFILE");
    return value.empty() ? getLocalAppDataDir() : value;
}

std::wstring getProgramFilesDir() {
    const std::wstring value = getEnvVar(L"ProgramFiles");
    return value.empty() ? std::wstring(L"C:\\Program Files") : value;
}

std::wstring selfExecutablePath() {
    std::wstring buffer(MAX_PATH, L'\0');
    for (int attempt = 0; attempt < 2; ++attempt) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return {};
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            return buffer;
        }
        buffer.resize(buffer.size() * 2);
    }
    return {};
}

std::wstring formatWin32Error(DWORD code) {
    wchar_t* message = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD length = FormatMessageW(flags, nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                                        reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    std::wstring result;
    if (length != 0 && message != nullptr) {
        result = trimWhitespace(std::wstring(message, length));
    }
    if (message != nullptr) {
        LocalFree(message);
    }
    if (result.empty()) {
        result = L"Windows error " + std::to_wstring(code);
    }
    return result;
}

std::wstring quoteWindowsArgument(const std::wstring& argument) {
    if (argument.empty()) {
        return L"\"\"";
    }
    if (argument.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        return argument;
    }
    std::wstring result;
    result.reserve(argument.size() + 8);
    result.push_back(L'"');
    std::size_t backslashes = 0;
    for (const wchar_t c : argument) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            result.append(backslashes * 2 + 1, L'\\');
            result.push_back(L'"');
            backslashes = 0;
        } else {
            if (backslashes > 0) {
                result.append(backslashes, L'\\');
                backslashes = 0;
            }
            result.push_back(c);
        }
    }
    if (backslashes > 0) {
        result.append(backslashes * 2, L'\\');
    }
    result.push_back(L'"');
    return result;
}

std::wstring joinArguments(const std::vector<std::wstring>& arguments) {
    std::wstring result;
    for (const std::wstring& argument : arguments) {
        if (!result.empty()) {
            result.push_back(L' ');
        }
        result += quoteWindowsArgument(argument);
    }
    return result;
}

bool launchProcess(const std::wstring& executable,
                   const std::wstring& arguments,
                   const std::wstring& workingDirectory,
                   std::wstring& error) {
    error.clear();
    if (!fileExists(executable)) {
        error = L"Executable not found: " + executable;
        return false;
    }
    std::wstring commandLine = quoteWindowsArgument(executable);
    if (!arguments.empty()) {
        commandLine.push_back(L' ');
        commandLine += arguments;
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    std::wstring workDir = workingDirectory.empty() ? directoryOf(executable) : workingDirectory;
    const BOOL ok = CreateProcessW(executable.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                                   workDir.c_str(), &startup, &process);
    if (!ok) {
        error = formatWin32Error(GetLastError());
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

bool launchElevated(const std::wstring& executable, const std::wstring& arguments, std::wstring& error) {
    error.clear();
    if (!fileExists(executable)) {
        error = L"Executable not found: " + executable;
        return false;
    }
    const std::wstring workDir = directoryOf(executable);
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    info.hwnd = nullptr;
    info.lpVerb = L"runas";
    info.lpFile = executable.c_str();
    info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
    info.lpDirectory = workDir.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info)) {
        const DWORD code = GetLastError();
        if (code == ERROR_CANCELLED) {
            error = L"Administrator approval was cancelled.";
        } else {
            error = formatWin32Error(code);
        }
        return false;
    }
    if (info.hProcess != nullptr) {
        CloseHandle(info.hProcess);
    }
    return true;
}

std::string currentTimestampText() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[32] = {};
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u",
                  static_cast<unsigned>(st.wYear),
                  static_cast<unsigned>(st.wMonth),
                  static_cast<unsigned>(st.wDay),
                  static_cast<unsigned>(st.wHour),
                  static_cast<unsigned>(st.wMinute));
    return std::string(buf);
}

bool generateRandomBytes(std::uint8_t* out, std::size_t size) {
    if (out == nullptr || size == 0) {
        return false;
    }
    const NTSTATUS status =
        BCryptGenRandom(nullptr, out, static_cast<ULONG>(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    return status >= 0;
}

bool copyTextToClipboard(HWND owner, const std::wstring& text) {
    if (!OpenClipboard(owner)) {
        return false;
    }
    EmptyClipboard();
    const std::size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem == nullptr) {
        CloseClipboard();
        return false;
    }
    void* locked = GlobalLock(mem);
    if (locked == nullptr) {
        GlobalFree(mem);
        CloseClipboard();
        return false;
    }
    std::memcpy(locked, text.c_str(), bytes);
    GlobalUnlock(mem);
    if (SetClipboardData(CF_UNICODETEXT, mem) == nullptr) {
        GlobalFree(mem);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

bool readTextFromClipboard(HWND owner, std::wstring& out) {
    out.clear();
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        return false;
    }
    if (!OpenClipboard(owner)) {
        return false;
    }
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    bool ok = false;
    if (data != nullptr) {
        const auto* locked = static_cast<const wchar_t*>(GlobalLock(data));
        if (locked != nullptr) {
            out = locked;
            GlobalUnlock(data);
            ok = !out.empty();
        }
    }
    CloseClipboard();
    return ok;
}

std::wstring pickFolderDialog(HWND owner, const wchar_t* title, const std::wstring& initialFolder) {
    IFileOpenDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog));
    if (FAILED(hr) || dialog == nullptr) {
        return {};
    }
    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    }
    if (title != nullptr) {
        dialog->SetTitle(title);
    }
    if (!initialFolder.empty() && directoryExists(initialFolder)) {
        IShellItem* startItem = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(initialFolder.c_str(), nullptr, IID_PPV_ARGS(&startItem))) &&
            startItem != nullptr) {
            dialog->SetFolder(startItem);
            startItem->Release();
        }
    }
    std::wstring selected;
    if (SUCCEEDED(dialog->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item)) && item != nullptr) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path != nullptr) {
                selected = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dialog->Release();
    return selected;
}

}  // namespace seconddesk::win32
