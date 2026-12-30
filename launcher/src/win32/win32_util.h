#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace seconddesk::win32 {

std::wstring widen(std::string_view utf8);
std::string narrow(std::wstring_view wide);

std::wstring joinPath(const std::wstring& base, const std::wstring& leaf);
std::wstring directoryOf(const std::wstring& path);
std::wstring fileNameOf(const std::wstring& path);
bool fileExists(const std::wstring& path);
bool directoryExists(const std::wstring& path);
bool ensureDirectory(const std::wstring& path);

bool readUtf8File(const std::wstring& path, std::string& out);
bool writeUtf8File(const std::wstring& path, std::string_view data);
bool writeBinaryFile(const std::wstring& path, const std::uint8_t* data, std::size_t size);

std::wstring getEnvVar(const wchar_t* name);
std::wstring getLocalAppDataDir();
std::wstring getUserProfileDir();
std::wstring getProgramFilesDir();
std::wstring selfExecutablePath();
std::wstring formatWin32Error(DWORD code);
std::string currentTimestampText();

bool generateRandomBytes(std::uint8_t* out, std::size_t size);
bool copyTextToClipboard(HWND owner, const std::wstring& text);
bool readTextFromClipboard(HWND owner, std::wstring& out);
std::wstring pickFolderDialog(HWND owner, const wchar_t* title, const std::wstring& initialFolder = {});

std::wstring quoteWindowsArgument(const std::wstring& argument);
std::wstring joinArguments(const std::vector<std::wstring>& arguments);
bool launchProcess(const std::wstring& executable,
                   const std::wstring& arguments,
                   const std::wstring& workingDirectory,
                   std::wstring& error);
bool launchElevated(const std::wstring& executable,
                    const std::wstring& arguments,
                    std::wstring& error);

}  // namespace seconddesk::win32
