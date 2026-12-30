#include "core/sunshine_controller.h"

namespace seconddesk::core {
namespace {

constexpr std::uint32_t kScmStopped = 1;
constexpr std::uint32_t kScmStartPending = 2;
constexpr std::uint32_t kScmStopPending = 3;
constexpr std::uint32_t kScmRunning = 4;
constexpr std::uint32_t kScmContinuePending = 5;
constexpr std::uint32_t kScmPausePending = 6;
constexpr std::uint32_t kScmPaused = 7;

}  // namespace

std::string_view serviceStateToString(ServiceState state) {
    switch (state) {
        case ServiceState::Unknown:
            return "unknown";
        case ServiceState::NotFound:
            return "not_installed";
        case ServiceState::Stopped:
            return "stopped";
        case ServiceState::StartPending:
            return "start_pending";
        case ServiceState::StopPending:
            return "stop_pending";
        case ServiceState::Running:
            return "running";
        case ServiceState::ContinuePending:
            return "continue_pending";
        case ServiceState::PausePending:
            return "pause_pending";
        case ServiceState::Paused:
            return "paused";
    }
    return "unknown";
}

ServiceState parseScmServiceState(std::uint32_t win32State) {
    switch (win32State) {
        case kScmStopped:
            return ServiceState::Stopped;
        case kScmStartPending:
            return ServiceState::StartPending;
        case kScmStopPending:
            return ServiceState::StopPending;
        case kScmRunning:
            return ServiceState::Running;
        case kScmContinuePending:
            return ServiceState::ContinuePending;
        case kScmPausePending:
            return ServiceState::PausePending;
        case kScmPaused:
            return ServiceState::Paused;
        default:
            return ServiceState::Unknown;
    }
}

std::string_view sunshineHealthToString(SunshineHealth health) {
    switch (health) {
        case SunshineHealth::Unknown:
            return "unknown";
        case SunshineHealth::Ready:
            return "ready";
        case SunshineHealth::ServiceDown:
            return "service_down";
        case SunshineHealth::WebUiUnreachable:
            return "web_ui_unreachable";
    }
    return "unknown";
}

std::string SunshineStatus::summary() const {
    std::string text;
    switch (health) {
        case SunshineHealth::Ready:
            text = "Host service running; local HTTPS ready";
            if (!version.empty()) {
                text += " (" + version + ")";
            }
            break;
        case SunshineHealth::WebUiUnreachable:
            text = "Host service running; local HTTPS not reachable yet";
            break;
        case SunshineHealth::ServiceDown:
            text = service == ServiceState::NotFound ? "Host service not installed"
                                                     : "Host service stopped";
            break;
        case SunshineHealth::Unknown:
        default:
            switch (service) {
                case ServiceState::StartPending:
                case ServiceState::ContinuePending:
                    text = "Host service starting";
                    break;
                case ServiceState::StopPending:
                    text = "Host service stopping";
                    break;
                case ServiceState::Paused:
                case ServiceState::PausePending:
                    text = "Host service paused";
                    break;
                default:
                    text = "Host service status unavailable";
                    break;
            }
            break;
    }
    if (!detail.empty()) {
        text += " (" + detail + ")";
    }
    return text;
}

std::string SunshineStatus::plainSummary() const {
    switch (health) {
        case SunshineHealth::Ready:
            return "Ready for connections from other devices.";
        case SunshineHealth::WebUiUnreachable:
            return "Starting up. Wait a few seconds, then try again.";
        case SunshineHealth::ServiceDown:
            if (service == ServiceState::NotFound) {
                return "Not set up to accept connections. Re-run the installer and choose Workstation or Host.";
            }
            return "Connections to this PC are turned off.";
        case SunshineHealth::Unknown:
        default:
            switch (service) {
                case ServiceState::StartPending:
                case ServiceState::ContinuePending:
                    return "Turning connections on...";
                case ServiceState::StopPending:
                    return "Turning connections off...";
                case ServiceState::Paused:
                case ServiceState::PausePending:
                    return "Connections are paused.";
                default:
                    return "Could not check connection status.";
            }
    }
}

SunshineHealth SunshineStatusController::deriveHealth(ServiceState service, bool httpsReachable) {
    if (service == ServiceState::Running) {
        return httpsReachable ? SunshineHealth::Ready : SunshineHealth::WebUiUnreachable;
    }
    if (service == ServiceState::Stopped || service == ServiceState::NotFound) {
        return SunshineHealth::ServiceDown;
    }
    return SunshineHealth::Unknown;
}

std::string SunshineStatusController::defaultWebUiUrl(int port) {
    if (port <= 0 || port > 65535) {
        port = 47990;
    }
    return "https://127.0.0.1:" + std::to_string(port);
}

std::string SunshineStatusController::defaultPinPageUrl(int port) {
    return defaultWebUiUrl(port) + "/pin";
}

SunshineStatusController::SunshineStatusController(SunshineServiceBackend& backend, LocalHttpsProbe& probe)
    : backend_(backend), probe_(probe) {}

SunshineStatus SunshineStatusController::refresh() {
    SunshineStatus status = backend_.queryService();
    if (status.service == ServiceState::Running) {
        const LocalHttpsProbe::Result probeResult = probe_.probe(backend_.webUiUrl(), 1500);
        status.httpsReachable = probeResult.reachable;
        if (!probeResult.version.empty()) {
            status.version = probeResult.version;
        }
        if (!probeResult.reachable && status.detail.empty() && !probeResult.error.empty()) {
            status.detail = probeResult.error;
        }
    } else {
        status.httpsReachable = false;
    }
    status.health = deriveHealth(status.service, status.httpsReachable);
    lastStatus_ = status;
    return lastStatus_;
}

ServiceOperationResult SunshineStatusController::startHost() {
    const ServiceOperationResult result = backend_.start();
    lastStatus_ = refresh();
    return result;
}

ServiceOperationResult SunshineStatusController::stopHost() {
    const ServiceOperationResult result = backend_.stop();
    lastStatus_ = refresh();
    return result;
}

ServiceOperationResult SunshineStatusController::restartHost() {
    const ServiceOperationResult result = backend_.restart();
    lastStatus_ = refresh();
    return result;
}

bool SunshineStatusController::openWebUi(std::string* error) {
    return backend_.openWebUi(error);
}

bool SunshineStatusController::openPinPage(std::string* error) {
    return backend_.openPinPage(error);
}

}  // namespace seconddesk::core
