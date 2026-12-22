#include "curtain.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>

namespace {
std::atomic<bool> running{true};
void stopSignal(int) { running = false; }
}

int main(int argc, char** argv) {
    std::uint32_t parentPid = 0;
    if (argc == 3 && std::string(argv[1]) == "--parent-pid") {
        try {
            const unsigned long pid = std::stoul(argv[2]);
            if (pid == 0 || pid > UINT32_MAX) {
                return 2;
            }
            parentPid = static_cast<std::uint32_t>(pid);
        } catch (const std::exception&) {
            return 2;
        }
    } else if (argc != 1) {
        std::cerr << "Usage: SecondDeskCurtain [--parent-pid PID]\n";
        return 2;
    }
    std::cout << seconddesk::curtain::curtainUsageScope() << '\n';
    seconddesk::curtain::CurtainController controller;
    seconddesk::curtain::CurtainGuard guard(controller, parentPid);
    if (!guard.active()) {
        std::cerr << "Cannot activate the privacy curtain\n";
        return 1;
    }
    std::cout << "Curtain active. Physical monitors will be restored on every exit path.\n";
    std::signal(SIGINT, stopSignal);
    std::signal(SIGTERM, stopSignal);
    while (running && controller.state() == seconddesk::curtain::CurtainState::CurtainActive) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    controller.stop();
    return 0;
}
