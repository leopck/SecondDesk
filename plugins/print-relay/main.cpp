#include "print_relay.h"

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

void usage() {
    std::cerr << "Host: SecondDeskPrintRelay --host --spool-dir DIR --connect HOST:PORT"
                 " --token TOKEN\n"
                 "Client: SecondDeskPrintRelay --client --bind ADDRESS:PORT --token TOKEN"
                 " [--output-dir DIR | --print]\n";
}

bool endpoint(const std::string& text, std::string& host, std::uint16_t& port) {
    const std::size_t colon = text.rfind(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 == text.size()) {
        return false;
    }
    try {
        const unsigned long parsed = std::stoul(text.substr(colon + 1));
        if (parsed > 65535) {
            return false;
        }
        host = text.substr(0, colon);
        port = static_cast<std::uint16_t>(parsed);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}
} // namespace

int main(int argc, char** argv) {
    bool hostMode = false;
    bool clientMode = false;
    std::filesystem::path spoolDirectory;
    std::string connectTo;
    seconddesk::printrelay::PrintReceiverConfig config;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--host") {
            hostMode = true;
        } else if (argument == "--client") {
            clientMode = true;
        } else if (argument == "--print") {
            config.printToPrinter = true;
        } else if (i + 1 < argc) {
            const std::string value = argv[++i];
            if (argument == "--spool-dir") {
                spoolDirectory = value;
            } else if (argument == "--connect") {
                connectTo = value;
            } else if (argument == "--bind") {
                std::uint16_t port = 0;
                if (!endpoint(value, config.bindAddress, port)) {
                    usage();
                    return 2;
                }
                config.port = port;
            } else if (argument == "--token") {
                config.token = value;
            } else if (argument == "--output-dir") {
                config.outputDirectory = value;
            } else {
                usage();
                return 2;
            }
        } else {
            usage();
            return 2;
        }
    }
    std::signal(SIGINT, stopSignal);
    std::signal(SIGTERM, stopSignal);
    if (hostMode != clientMode && hostMode) {
        std::string host;
        std::uint16_t port = 0;
        if (spoolDirectory.empty() || config.token.empty() ||
            !endpoint(connectTo, host, port)) {
            usage();
            return 2;
        }
        return seconddesk::printrelay::runSpoolWatcher(spoolDirectory, host, port,
                                                       config.token, running);
    }
    if (clientMode) {
        if (config.bindAddress.empty() || config.token.empty() || config.port == 0) {
            usage();
            return 2;
        }
        seconddesk::printrelay::PrintReceiver receiver(config);
        std::string error;
        if (!receiver.start(error)) {
            std::cerr << error << '\n';
            return 1;
        }
        std::cout << "Print receiver listening on " << config.bindAddress << ':'
                  << receiver.port() << '\n';
        while (running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        receiver.stop();
        return 0;
    }
    usage();
    return 2;
}
