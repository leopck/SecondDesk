#include "webdav_core.h"
#include "webdav_server.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
using SOCKET = int;
constexpr int INVALID_SOCKET = -1;
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "CHECK failed at line " << __LINE__ << ": " #condition "\n"; \
        std::exit(1); \
    } \
} while (false)

std::string authorization() {
    return "Authorization: Basic " +
        seconddesk::webdav::base64Encode("alice:secret") + "\r\n";
}

std::string request(std::uint16_t port, const std::string& text) {
    SOCKET socketHandle = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    CHECK(socketHandle != INVALID_SOCKET);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    CHECK(connect(socketHandle, reinterpret_cast<const sockaddr*>(&address),
                  sizeof(address)) == 0);
    CHECK(send(socketHandle, text.data(), static_cast<int>(text.size()), 0) ==
          static_cast<int>(text.size()));
    std::string response;
    char buffer[4096];
    for (;;) {
#ifdef _WIN32
        const int count = recv(socketHandle, buffer, sizeof(buffer), 0);
#else
        const ssize_t count = recv(socketHandle, buffer, sizeof(buffer), 0);
#endif
        if (count <= 0) {
            break;
        }
        response.append(buffer, static_cast<std::size_t>(count));
    }
#ifdef _WIN32
    closesocket(socketHandle);
#else
    close(socketHandle);
#endif
    return response;
}

void testPathsAndAuth() {
    using seconddesk::webdav::normalizeWebDavPath;
    CHECK(normalizeWebDavPath("/").value() == "/");
    CHECK(normalizeWebDavPath("/a/b/").value() == "/a/b");
    CHECK(normalizeWebDavPath("/a%20b").value() == "/a b");
    CHECK(!normalizeWebDavPath("../etc"));
    CHECK(!normalizeWebDavPath("/../etc"));
    CHECK(!normalizeWebDavPath("/a/../../etc"));
    CHECK(!normalizeWebDavPath("/a/%2e%2e/etc"));
    CHECK(!normalizeWebDavPath("/a/%2E%2E/etc"));
    CHECK(!normalizeWebDavPath("/a/..%2fetc"));
    CHECK(!normalizeWebDavPath("/a/%5c.."));
    CHECK(!normalizeWebDavPath("/a\\..\\etc"));
    CHECK(!normalizeWebDavPath("/a/%00"));
    CHECK(!normalizeWebDavPath(std::string("/a\0b", 4)));
    CHECK(!normalizeWebDavPath("/a/%zz"));

    const std::string wire = "PUT /a HTTP/1.1\r\nHost: localhost\r\n" +
        authorization() + "Content-Length: 4\r\n\r\ndata";
    auto parsed = seconddesk::webdav::parseHttpRequest(wire);
    CHECK(parsed.status == seconddesk::webdav::HttpParseStatus::Complete);
    CHECK(parsed.request.method == "PUT");
    CHECK(parsed.request.body == "data");
    CHECK(seconddesk::webdav::verifyHttpAuth(parsed.request, "", "alice", "secret"));
    CHECK(!seconddesk::webdav::verifyHttpAuth(parsed.request, "", "alice", "wrong"));
    CHECK(!seconddesk::webdav::verifyHttpAuth(parsed.request, "token", "alice", "wrong"));

    auto bearer = parsed;
    bearer.request.headers["authorization"] = "Bearer correct";
    CHECK(seconddesk::webdav::verifyHttpAuth(bearer.request, "correct", "", ""));
    bearer.request.headers["authorization"] = "Bearer incorrect";
    CHECK(!seconddesk::webdav::verifyHttpAuth(bearer.request, "correct", "", ""));

    auto partial = seconddesk::webdav::parseHttpRequest(wire.substr(0, wire.size() - 2));
    CHECK(partial.status == seconddesk::webdav::HttpParseStatus::Incomplete);
    auto bad = seconddesk::webdav::parseHttpRequest(
        "GET / HTTP/1.1\r\nContent-Length: nope\r\n\r\n");
    CHECK(bad.status == seconddesk::webdav::HttpParseStatus::Invalid);
}

void testLiveServer() {
    const auto root = std::filesystem::temp_directory_path() /
        ("seconddesk-webdav-test-" + std::to_string(
            std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    seconddesk::webdav::WebDavServerConfig config;
    config.root = root;
    config.basicUsername = "alice";
    config.basicPassword = "secret";
    seconddesk::webdav::WebDavServer server(config);
    std::string error;
    CHECK(server.start(error));
    const std::uint16_t port = server.port();

    std::string response = request(port, "OPTIONS / HTTP/1.1\r\n" + authorization() +
        "Connection: close\r\n\r\n");
    CHECK(response.find("HTTP/1.1 200 OK") == 0);
    CHECK(response.find("DAV: 1, 2") != std::string::npos);

    response = request(port, "MKCOL /docs HTTP/1.1\r\n" + authorization() +
        "Content-Length: 0\r\n\r\n");
    CHECK(response.find("HTTP/1.1 201 Created") == 0);

    response = request(port, "PUT /docs/a.txt HTTP/1.1\r\n" + authorization() +
        "Content-Length: 11\r\n\r\nSecondDesk!");
    CHECK(response.find("HTTP/1.1 201 Created") == 0);
    CHECK(std::filesystem::exists(root / "docs" / "a.txt"));

    response = request(port, "PROPFIND /docs HTTP/1.1\r\nDepth: 1\r\n" +
        authorization() + "\r\n");
    CHECK(response.find("HTTP/1.1 207 Multi-Status") == 0);
    CHECK(response.find("<D:multistatus") != std::string::npos);
    CHECK(response.find("/docs/a.txt") != std::string::npos);
    CHECK(response.find("11</D:getcontentlength>") != std::string::npos);

    response = request(port, "GET /docs/a.txt HTTP/1.1\r\n" + authorization() + "\r\n");
    CHECK(response.find("HTTP/1.1 200 OK") == 0);
    CHECK(response.substr(response.size() - 11) == "SecondDesk!");

    response = request(port, "HEAD /docs/a.txt HTTP/1.1\r\n" + authorization() + "\r\n");
    CHECK(response.find("HTTP/1.1 200 OK") == 0);

    response = request(port, "MOVE /docs/a.txt HTTP/1.1\r\nDestination: /docs/b.txt\r\n" +
        authorization() + "\r\n");
    CHECK(response.find("HTTP/1.1 201 Created") == 0);
    CHECK(!std::filesystem::exists(root / "docs" / "a.txt"));
    CHECK(std::filesystem::exists(root / "docs" / "b.txt"));

    response = request(port, "DELETE /docs/b.txt HTTP/1.1\r\n" + authorization() + "\r\n");
    CHECK(response.find("HTTP/1.1 204 No Content") == 0);
    CHECK(!std::filesystem::exists(root / "docs" / "b.txt"));

    response = request(port, "GET / HTTP/1.1\r\nAuthorization: Basic " +
        seconddesk::webdav::base64Encode("alice:bad") + "\r\n\r\n");
    CHECK(response.find("HTTP/1.1 401 Unauthorized") == 0);
    response = request(port, "GET /%2e%2e/etc HTTP/1.1\r\n" + authorization() + "\r\n");
    CHECK(response.find("HTTP/1.1 403 Forbidden") == 0);

    server.stop();
    std::filesystem::remove_all(root);
}

} // namespace

int main() {
#ifdef _WIN32
    WSADATA data{};
    CHECK(WSAStartup(MAKEWORD(2, 2), &data) == 0);
#endif
    testPathsAndAuth();
    testLiveServer();
#ifdef _WIN32
    WSACleanup();
#endif
    std::cout << "WebDAV tests passed\n";
    return 0;
}
