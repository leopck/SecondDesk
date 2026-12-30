#include "mic_bridge.h"

#include <atomic>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <string>

namespace {
std::atomic<bool> running{true};
void stopSignal(int) { running = false; }

bool endpoint(const std::string& text, std::string& host, std::uint16_t& port) {
    const std::size_t colon = text.rfind(':');
    if (colon == std::string::npos || colon == 0) {
        return false;
    }
    try {
        const unsigned long parsed = std::stoul(text.substr(colon + 1));
        if (parsed == 0 || parsed > 65535) {
            return false;
        }
        host = text.substr(0, colon);
        port = static_cast<std::uint16_t>(parsed);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

void usage() {
    std::cerr << "SecondDeskMicBridge --client --connect HOST:PORT"
                 " [--transport udp|tcp] [--mute] [--wait]\n"
                 "SecondDeskMicBridge --host --bind ADDRESS:PORT [--transport udp|tcp]\n"
                 "The client captures the default microphone. The host renders to the default"
                 " virtual-cable endpoint.\n";
}
}

int main(int argc, char** argv) {
    bool client = false;
    bool hostMode = false;
    bool tcp = false;
    bool muted = false;
    bool waitConnect = false;
    std::string endpointText;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--client") {
            client = true;
        } else if (argument == "--host") {
            hostMode = true;
        } else if (argument == "--mute") {
            muted = true;
        } else if (argument == "--wait") {
            waitConnect = true;
        } else if (i + 1 < argc && (argument == "--connect" || argument == "--bind")) {
            endpointText = argv[++i];
        } else if (i + 1 < argc && argument == "--transport") {
            const std::string transport = argv[++i];
            if (transport == "tcp") {
                tcp = true;
            } else if (transport == "udp") {
                tcp = false;
            } else {
                usage();
                return 2;
            }
        } else {
            usage();
            return 2;
        }
    }
    if (client == hostMode) {
        usage();
        return 2;
    }
    std::string address;
    std::uint16_t port = 0;
    if (!endpoint(endpointText, address, port)) {
        usage();
        return 2;
    }
    std::signal(SIGINT, stopSignal);
    std::signal(SIGTERM, stopSignal);
    if (client) {
        return seconddesk::mic::runWasapiClient(address, port, tcp, muted, running, waitConnect);
    }
    return seconddesk::mic::runWasapiHost(address, port, tcp, running);
}
