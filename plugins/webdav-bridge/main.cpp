#include "webdav_server.h"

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

bool readSecretLine(std::string& out) {
    if (!std::getline(std::cin, out)) {
        return false;
    }
    while (!out.empty() && (out.back() == '\r' || out.back() == '\n')) {
        out.pop_back();
    }
    return !out.empty();
}

void usage() {
    std::cerr << "SecondDeskWebDav --root DIR (--token TOKEN | --token-stdin |"
                 " --user USER (--password PASS | --password-stdin)) [--port PORT]\n"
                 "The server listens only on 127.0.0.1. Use an SSH or SecondDesk tunnel"
                 " for remote access.\n";
}
} // namespace

int main(int argc, char** argv) {
    seconddesk::webdav::WebDavServerConfig config;
    bool tokenFromStdin = false;
    bool passwordFromStdin = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--token-stdin") {
            tokenFromStdin = true;
            continue;
        }
        if (argument == "--password-stdin") {
            passwordFromStdin = true;
            continue;
        }
        if (i + 1 >= argc) {
            usage();
            return 2;
        }
        const std::string value = argv[++i];
        if (argument == "--root") {
            config.root = value;
        } else if (argument == "--token") {
            config.bearerToken = value;
        } else if (argument == "--user") {
            config.basicUsername = value;
        } else if (argument == "--password") {
            config.basicPassword = value;
        } else if (argument == "--port") {
            try {
                const unsigned long port = std::stoul(value);
                if (port > 65535) {
                    throw std::out_of_range("port");
                }
                config.port = static_cast<std::uint16_t>(port);
            } catch (const std::exception&) {
                usage();
                return 2;
            }
        } else {
            usage();
            return 2;
        }
    }
    if (tokenFromStdin && passwordFromStdin) {
        usage();
        return 2;
    }
    if (tokenFromStdin && !readSecretLine(config.bearerToken)) {
        std::cerr << "Failed to read token from stdin\n";
        return 2;
    }
    if (passwordFromStdin && !readSecretLine(config.basicPassword)) {
        std::cerr << "Failed to read password from stdin\n";
        return 2;
    }
    if (config.root.empty()) {
        usage();
        return 2;
    }

    std::string error;
    std::error_code shareError;
    std::filesystem::create_directories(config.root / "share", shareError);
    if (shareError) {
        std::cerr << "Cannot create the share mount directory\n";
        return 1;
    }
    seconddesk::webdav::WebDavServer server(config);
    if (!server.start(error)) {
        std::cerr << error << '\n';
        return 1;
    }
    std::cout << "WebDAV root: http://127.0.0.1:" << server.port() << "/\n"
              << "Windows mount: net use Z: http://127.0.0.1:" << server.port()
              << "/share\n"
              << "The /share directory is ready for the Windows WebClient mount.\n"
              << std::flush;
    std::signal(SIGINT, stopSignal);
    std::signal(SIGTERM, stopSignal);
    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    server.stop();
    return 0;
}
