#include "mic_bridge.h"

#include <atomic>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <string>

#ifdef _WIN32
#include <winsock2.h>
#include <objbase.h>
#endif

namespace {
std::atomic<bool> stopping{false};
void stopSignal(int) { stopping = true; }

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

int usage() {
    std::cerr << "SecondDeskMicBridge --client --connect HOST:PORT [--wait]\n"
                 "SecondDeskMicBridge --host --bind ADDRESS:PORT\n"
                 "The client sends the default microphone. The host plays it on the default"
                 " playback device,\nwhich should be a virtual audio cable. The connection is"
                 " not encrypted: use 127.0.0.1 and\nlet the streaming session carry it.\n";
    return 2;
}

int run(bool client, const std::string& address, std::uint16_t port, bool wait) {
    using namespace seconddesk::mic;
    if (client) {
        return runSender(address, port, wait, openDefaultMicrophone, stopping);
    }
    std::string error;
    const SocketHandle listener = listenMic(address, port, error);
    if (listener == kInvalidSocket) {
        std::cerr << error << '\n';
        return 1;
    }
    std::cout << "Waiting for a microphone on " << address << ':' << port << '\n'
              << std::flush;
    const int result = runReceiver(listener, openDefaultSpeaker, stopping);
    closeMicSocket(listener);
    return result;
}
}  // namespace

int main(int argc, char** argv) {
    bool client = false;
    bool host = false;
    bool wait = false;
    std::string text;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--client") {
            client = true;
        } else if (argument == "--host") {
            host = true;
        } else if (argument == "--wait") {
            wait = true;
        } else if (i + 1 < argc && (argument == "--connect" || argument == "--bind")) {
            text = argv[++i];
        } else {
            return usage();
        }
    }
    std::string address;
    std::uint16_t port = 0;
    if (client == host || !endpoint(text, address, port)) {
        return usage();
    }
    std::signal(SIGINT, stopSignal);
    std::signal(SIGTERM, stopSignal);
#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        std::cerr << "Windows networking did not start\n";
        return 1;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        std::cerr << "Windows audio did not start\n";
        WSACleanup();
        return 1;
    }
#endif
    const int result = run(client, address, port, wait);
#ifdef _WIN32
    CoUninitialize();
    WSACleanup();
#endif
    return result;
}
