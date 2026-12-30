#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "core/host_sharing_config.h"
#include "core/sunshine_controller.h"

#include <windows.h>

#include <optional>
#include <string>

namespace seconddesk::win32 {

class Win32SunshineBackend final : public core::SunshineServiceBackend {
public:
    Win32SunshineBackend() = default;

    core::SunshineStatus queryService() override;
    core::ServiceOperationResult start() override;
    core::ServiceOperationResult stop() override;
    core::ServiceOperationResult restart() override;
    std::string webUiUrl() const override;
    bool openWebUi(std::string* error = nullptr) override;
    bool openPinPage(std::string* error = nullptr) override;

    static constexpr const wchar_t* kServiceName = L"SunshineService";
    static bool performServiceAction(const std::wstring& action, std::wstring& message);
    static std::wstring resolveHostConfigPath();
    static std::optional<core::HostSharingState> tryReadHostSharingState();
    static bool enableHostSharingAndRestart(const std::wstring& overrideConfigPath, std::wstring& message);
};

class WinHttpHttpsProbe final : public core::LocalHttpsProbe {
public:
    Result probe(const std::string& url, int timeoutMs) override;
};

}  // namespace seconddesk::win32
