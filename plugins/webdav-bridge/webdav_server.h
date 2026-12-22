#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace seconddesk::webdav {

struct WebDavServerConfig {
    std::filesystem::path root;
    std::string bearerToken;
    std::string basicUsername;
    std::string basicPassword;
    std::uint16_t port = 0;
    std::size_t maximumUploadBytes = 64U * 1024U * 1024U;
};

class WebDavServer {
public:
    explicit WebDavServer(WebDavServerConfig config);
    ~WebDavServer();

    WebDavServer(const WebDavServer&) = delete;
    WebDavServer& operator=(const WebDavServer&) = delete;

    bool start(std::string& error);
    void stop();
    std::uint16_t port() const;

private:
    void acceptLoop();
    void handleClient(std::uintptr_t client);
    void closeClient(std::uintptr_t client);

    WebDavServerConfig config_;
    std::filesystem::path canonicalRoot_;
    std::atomic<bool> stopping_{false};
    std::uintptr_t listener_ = static_cast<std::uintptr_t>(-1);
    std::uint16_t boundPort_ = 0;
    std::thread acceptThread_;
    std::vector<std::thread> workers_;
    std::mutex clientsMutex_;
    std::set<std::uintptr_t> clients_;
};

} // namespace seconddesk::webdav
