#pragma once

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace seconddesk::curtain {

enum class CurtainState {
    MonitorsNormal,
    CurtainActive
};

struct CurtainPlatform {
    std::function<bool()> activate;
    std::function<void()> restore;
};

// This mode protects an unlocked desktop session. It is not Winlogon lock
// isolation and does not replace a secure Windows lock screen.
class CurtainController {
public:
    CurtainController();
    explicit CurtainController(CurtainPlatform platform);
    ~CurtainController();
    CurtainController(const CurtainController&) = delete;
    CurtainController& operator=(const CurtainController&) = delete;

    bool start(std::uint32_t parentPid = 0);
    void stop();
    void disconnect();
    CurtainState state() const;
    static bool processAlive(std::uint32_t pid);

private:
    void watchdogLoop(std::uint32_t parentPid);

    CurtainPlatform platform_;
    mutable std::mutex mutex_;
    std::condition_variable condition_;
    CurtainState state_ = CurtainState::MonitorsNormal;
    bool stopWatchdog_ = false;
    std::thread watchdog_;
};

class CurtainGuard {
public:
    CurtainGuard(CurtainController& controller, std::uint32_t parentPid = 0);
    ~CurtainGuard();
    bool active() const;

private:
    CurtainController& controller_;
    bool active_ = false;
};

const char* curtainUsageScope();

} // namespace seconddesk::curtain
