#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace seconddesk::core {

// Cross-platform mirror of the Windows SCM SERVICE_STATUS dwCurrentState values.
enum class ServiceState {
    Unknown = 0,
    NotFound,
    Stopped,
    StartPending,
    StopPending,
    Running,
    ContinuePending,
    PausePending,
    Paused,
};

std::string_view serviceStateToString(ServiceState state);
ServiceState parseScmServiceState(std::uint32_t win32State);

enum class SunshineHealth {
    Unknown,
    Ready,
    ServiceDown,
    WebUiUnreachable,
};

std::string_view sunshineHealthToString(SunshineHealth health);

struct SunshineStatus {
    ServiceState service = ServiceState::Unknown;
    bool httpsReachable = false;
    std::string version;
    std::string detail;
    SunshineHealth health = SunshineHealth::Unknown;

    std::string summary() const;
    std::string plainSummary() const;
    bool isRunningOrStarting() const {
        return service == ServiceState::Running || service == ServiceState::StartPending ||
               service == ServiceState::ContinuePending;
    }
};

struct ServiceOperationResult {
    bool ok = false;
    bool elevationRequired = false;
    std::string message;
};

// Platform backend implemented by the Windows SCM/HTTPS code (and fakes in
// tests). The launcher itself always stays in the unprivileged user session;
// the service runs isolated as LocalSystem.
class SunshineServiceBackend {
public:
    virtual ~SunshineServiceBackend() = default;

    virtual SunshineStatus queryService() = 0;
    virtual ServiceOperationResult start() = 0;
    virtual ServiceOperationResult stop() = 0;
    virtual ServiceOperationResult restart() = 0;
    virtual std::string webUiUrl() const = 0;
    virtual bool openWebUi(std::string* error = nullptr) = 0;
    virtual bool openPinPage(std::string* error = nullptr) { return openWebUi(error); }
};

class LocalHttpsProbe {
public:
    struct Result {
        bool reachable = false;
        int statusCode = 0;
        std::string version;
        std::string error;
    };

    virtual ~LocalHttpsProbe() = default;
    virtual Result probe(const std::string& url, int timeoutMs) = 0;
};

class SunshineStatusController {
public:
    SunshineStatusController(SunshineServiceBackend& backend, LocalHttpsProbe& probe);

    // Queries the SCM-backed service state and, when running, probes the
    // local Sunshine HTTPS endpoint.
    SunshineStatus refresh();

    ServiceOperationResult startHost();
    ServiceOperationResult stopHost();
    ServiceOperationResult restartHost();
    bool openWebUi(std::string* error = nullptr);
    bool openPinPage(std::string* error = nullptr);

    const SunshineStatus& lastStatus() const { return lastStatus_; }

    static SunshineHealth deriveHealth(ServiceState service, bool httpsReachable);
    static std::string defaultWebUiUrl(int port = 47990);
    static std::string defaultPinPageUrl(int port = 47990);

private:
    SunshineServiceBackend& backend_;
    LocalHttpsProbe& probe_;
    SunshineStatus lastStatus_;
};

}  // namespace seconddesk::core
