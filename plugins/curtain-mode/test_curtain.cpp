#include "curtain.h"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "CHECK failed at line " << __LINE__ << ": " #condition "\n"; \
        std::exit(1); \
    } \
} while (false)

std::uint32_t deadProcess() {
#ifdef _WIN32
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    std::wstring command = L"cmd.exe /d /c exit 0";
    CHECK(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE,
                         CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process));
    WaitForSingleObject(process.hProcess, 5000);
    const std::uint32_t pid = process.dwProcessId;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return pid;
#else
    const pid_t child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        _exit(0);
    }
    int status = 0;
    CHECK(waitpid(child, &status, 0) == child);
    return static_cast<std::uint32_t>(child);
#endif
}

struct Effects {
    int activations = 0;
    int restorations = 0;
};

seconddesk::curtain::CurtainPlatform platform(Effects& effects) {
    return {[&effects] { ++effects.activations; return true; },
            [&effects] { ++effects.restorations; }};
}
}

int main() {
    using seconddesk::curtain::CurtainController;
    using seconddesk::curtain::CurtainState;
    Effects normal;
    CurtainController controller(platform(normal));
    CHECK(controller.state() == CurtainState::MonitorsNormal);
    CHECK(controller.start());
    CHECK(controller.state() == CurtainState::CurtainActive);
    CHECK(normal.activations == 1);
    controller.stop();
    CHECK(controller.state() == CurtainState::MonitorsNormal);
    CHECK(normal.restorations == 1);
    controller.stop();
    CHECK(normal.restorations == 1);

    Effects disconnected;
    CurtainController disconnectController(platform(disconnected));
    CHECK(disconnectController.start());
    disconnectController.disconnect();
    CHECK(disconnectController.state() == CurtainState::MonitorsNormal);
    CHECK(disconnected.restorations == 1);

    Effects scoped;
    {
        seconddesk::curtain::CurtainController scopedController(platform(scoped));
        seconddesk::curtain::CurtainGuard guard(scopedController);
        CHECK(guard.active());
        CHECK(scopedController.state() == CurtainState::CurtainActive);
    }
    CHECK(scoped.restorations == 1);

    Effects crashed;
    CurtainController watchdogController(platform(crashed));
    const std::uint32_t parent = deadProcess();
    CHECK(watchdogController.start(parent));
    for (int i = 0; i < 30 &&
         watchdogController.state() == CurtainState::CurtainActive; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(watchdogController.state() == CurtainState::MonitorsNormal);
    CHECK(crashed.restorations == 1);
    watchdogController.stop();
    CHECK(crashed.restorations == 1);

    Effects failed;
    seconddesk::curtain::CurtainPlatform failing = platform(failed);
    failing.activate = [&failed] { ++failed.activations; return false; };
    CurtainController failingController(failing);
    CHECK(!failingController.start());
    CHECK(failingController.state() == CurtainState::MonitorsNormal);
    CHECK(failed.restorations == 1);
    CHECK(std::string(seconddesk::curtain::curtainUsageScope()).find("not Winlogon") !=
          std::string::npos);
    std::cout << "Curtain tests passed\n";
    return 0;
}
