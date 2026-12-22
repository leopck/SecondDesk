#include "webdav_server.h"

#include "webdav_core.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
using SOCKET = int;
constexpr int INVALID_SOCKET = -1;
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace seconddesk::webdav {
namespace {

using SocketHandle = std::uintptr_t;
constexpr SocketHandle kInvalidSocket = static_cast<SocketHandle>(-1);

std::string socketError() {
#ifdef _WIN32
    return "Winsock error " + std::to_string(WSAGetLastError());
#else
    return std::strerror(errno);
#endif
}

void closeSocket(SocketHandle socket) {
    if (socket == kInvalidSocket) {
        return;
    }
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(socket));
#else
    close(static_cast<int>(socket));
#endif
}

void shutdownSocket(SocketHandle socket) {
#ifdef _WIN32
    shutdown(static_cast<SOCKET>(socket), SD_BOTH);
#else
    shutdown(static_cast<int>(socket), SHUT_RDWR);
#endif
}

bool sendAll(SocketHandle socket, const char* data, std::size_t size) {
    while (size != 0) {
#ifdef _WIN32
        const int chunk = static_cast<int>(std::min<std::size_t>(size, 1024 * 1024));
        const int sent = send(static_cast<SOCKET>(socket), data, chunk, 0);
#else
        const ssize_t sent = send(static_cast<int>(socket), data, size, MSG_NOSIGNAL);
#endif
        if (sent <= 0) {
            return false;
        }
        data += sent;
        size -= static_cast<std::size_t>(sent);
    }
    return true;
}

std::string reasonPhrase(int status) {
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 207: return "Multi-Status";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 412: return "Precondition Failed";
    case 413: return "Payload Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 507: return "Insufficient Storage";
    default: return "Error";
    }
}

std::string makeResponse(int status, const std::string& body,
                         const std::string& contentType = "text/plain; charset=utf-8",
                         const std::vector<std::pair<std::string, std::string>>& extra = {},
                         bool headOnly = false,
                         std::optional<std::uintmax_t> contentLength = std::nullopt) {
    std::ostringstream response;
    response << "HTTP/1.1 " << status << ' ' << reasonPhrase(status) << "\r\n"
             << "Content-Length: " << contentLength.value_or(body.size()) << "\r\n"
             << "Content-Type: " << contentType << "\r\n"
             << "X-Content-Type-Options: nosniff\r\n"
             << "Connection: close\r\n";
    for (const auto& header : extra) {
        response << header.first << ": " << header.second << "\r\n";
    }
    response << "\r\n";
    if (!headOnly) {
        response << body;
    }
    return response.str();
}

std::string destinationPath(const std::string& destination) {
    if (destination.empty()) {
        return {};
    }
    if (destination.front() == '/') {
        return destination;
    }
    const std::string schemeEnd = "://";
    const std::size_t scheme = destination.find(schemeEnd);
    if (scheme == std::string::npos) {
        return {};
    }
    const std::size_t path = destination.find('/', scheme + schemeEnd.size());
    return path == std::string::npos ? "/" : destination.substr(path);
}

bool isInside(const std::filesystem::path& root, const std::filesystem::path& path) {
    auto rootPart = root.begin();
    auto pathPart = path.begin();
    for (; rootPart != root.end(); ++rootPart, ++pathPart) {
        if (pathPart == path.end() || *rootPart != *pathPart) {
            return false;
        }
    }
    return true;
}

std::filesystem::path relativePath(const std::string& normalized) {
    std::filesystem::path result;
    std::size_t position = 1;
    while (position < normalized.size()) {
        const std::size_t slash = normalized.find('/', position);
        result /= normalized.substr(position, slash == std::string::npos
            ? std::string::npos : slash - position);
        if (slash == std::string::npos) {
            break;
        }
        position = slash + 1;
    }
    return result;
}

} // namespace

WebDavServer::WebDavServer(WebDavServerConfig config) : config_(std::move(config)) {}
WebDavServer::~WebDavServer() { stop(); }

bool WebDavServer::start(std::string& error) {
    if (acceptThread_.joinable()) {
        error = "The WebDAV server is already running";
        return false;
    }
    if ((config_.bearerToken.empty() && config_.basicUsername.empty()) ||
        (!config_.basicUsername.empty() && config_.basicPassword.empty())) {
        error = "Configure a bearer token or a Basic username and password";
        return false;
    }
    std::error_code filesystemError;
    canonicalRoot_ = std::filesystem::weakly_canonical(config_.root, filesystemError);
    if (filesystemError || !std::filesystem::is_directory(canonicalRoot_)) {
        error = "The WebDAV root is not a directory";
        return false;
    }

#ifdef _WIN32
    WSADATA data{};
    const int wsaResult = WSAStartup(MAKEWORD(2, 2), &data);
    if (wsaResult != 0) {
        error = "WSAStartup failed with " + std::to_string(wsaResult);
        return false;
    }
#endif
    const SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET) {
        error = socketError();
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }
    listener_ = static_cast<SocketHandle>(listener);
    int reuse = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR,
               reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(config_.port);
    if (bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 ||
        listen(listener, 16) != 0) {
        error = socketError();
        closeSocket(listener_);
        listener_ = kInvalidSocket;
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }
    sockaddr_in bound{};
#ifdef _WIN32
    int boundSize = sizeof(bound);
#else
    socklen_t boundSize = sizeof(bound);
#endif
    if (getsockname(listener, reinterpret_cast<sockaddr*>(&bound), &boundSize) != 0) {
        error = socketError();
        closeSocket(listener_);
        listener_ = kInvalidSocket;
#ifdef _WIN32
        WSACleanup();
#endif
        return false;
    }
    boundPort_ = ntohs(bound.sin_port);
    stopping_ = false;
    acceptThread_ = std::thread(&WebDavServer::acceptLoop, this);
    error.clear();
    return true;
}

void WebDavServer::stop() {
    stopping_ = true;
    if (listener_ != kInvalidSocket) {
        const SOCKET wake = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (wake != INVALID_SOCKET) {
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            address.sin_port = htons(boundPort_);
            connect(wake, reinterpret_cast<const sockaddr*>(&address), sizeof(address));
            closeSocket(static_cast<SocketHandle>(wake));
        }
        shutdownSocket(listener_);
        closeSocket(listener_);
        listener_ = kInvalidSocket;
    }
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        for (const SocketHandle client : clients_) {
            shutdownSocket(client);
        }
    }
    if (acceptThread_.joinable()) {
        acceptThread_.join();
    }
    for (std::thread& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
    workers_.clear();
#ifdef _WIN32
    if (boundPort_ != 0) {
        WSACleanup();
        boundPort_ = 0;
    }
#endif
}

std::uint16_t WebDavServer::port() const { return boundPort_; }

void WebDavServer::acceptLoop() {
    while (!stopping_) {
        const SOCKET client = accept(static_cast<SOCKET>(listener_), nullptr, nullptr);
        if (client == INVALID_SOCKET) {
            break;
        }
        const SocketHandle handle = static_cast<SocketHandle>(client);
        if (stopping_) {
            closeSocket(handle);
            break;
        }
        {
            std::lock_guard<std::mutex> lock(clientsMutex_);
            clients_.insert(handle);
        }
        workers_.emplace_back(&WebDavServer::handleClient, this, handle);
    }
}

void WebDavServer::closeClient(SocketHandle client) {
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        clients_.erase(client);
    }
    shutdownSocket(client);
    closeSocket(client);
}

void WebDavServer::handleClient(SocketHandle client) {
    std::string buffer;
    std::array<char, 16384> received{};
    while (!stopping_) {
        HttpParseResult parsed = parseHttpRequest(buffer, config_.maximumUploadBytes);
        if (parsed.status == HttpParseStatus::Invalid) {
            const int status = parsed.error == "The request body is too large" ? 413 : 400;
            const std::string response = makeResponse(status, parsed.error + "\n");
            sendAll(client, response.data(), response.size());
            break;
        }
        if (parsed.status == HttpParseStatus::Complete) {
            bool close = true;
            const HttpRequest& request = parsed.request;
            auto sendSimple = [&](int status, const std::string& body,
                                  const std::vector<std::pair<std::string, std::string>>& extra = {}) {
                const std::string response = makeResponse(status, body,
                    "text/plain; charset=utf-8", extra, request.method == "HEAD");
                sendAll(client, response.data(), response.size());
            };

            if (!verifyHttpAuth(request, config_.bearerToken, config_.basicUsername,
                                config_.basicPassword)) {
                sendSimple(401, "Authentication required\n",
                           {{"WWW-Authenticate", "Basic realm=\"SecondDesk\", charset=\"UTF-8\""}});
            } else if (request.method == "OPTIONS") {
                sendSimple(200, "", {{"Allow", "OPTIONS, PROPFIND, GET, HEAD, PUT, MKCOL, DELETE, MOVE"},
                                     {"DAV", "1, 2"}, {"MS-Author-Via", "DAV"}});
            } else {
                const auto normalized = normalizeWebDavPath(request.target);
                if (!normalized) {
                    sendSimple(403, "The path is outside the WebDAV root\n");
                } else {
                    std::error_code ec;
                    const std::filesystem::path path = std::filesystem::weakly_canonical(
                        canonicalRoot_ / relativePath(*normalized), ec);
                    const bool safe = !ec && isInside(canonicalRoot_, path);
                    ec.clear();
                    if (!safe) {
                        sendSimple(403, "The path is outside the WebDAV root\n");
                    } else if (request.method == "PROPFIND") {
                        const std::string depth = request.header("depth");
                        if (!depth.empty() && depth != "0" && depth != "1") {
                            sendSimple(403, "Only Depth 0 and Depth 1 are supported\n");
                        } else if (!std::filesystem::exists(path, ec)) {
                            sendSimple(404, "Resource not found\n");
                        } else {
                            std::vector<DavEntry> entries;
                            const bool collection = std::filesystem::is_directory(path, ec);
                            const std::string name = *normalized == "/" ? "/" : path.filename().string();
                            entries.push_back({*normalized, name, collection,
                                collection ? 0U : std::filesystem::file_size(path, ec)});
                            if (collection && depth == "1") {
                                for (std::filesystem::directory_iterator item(path, ec), end;
                                     !ec && item != end; item.increment(ec)) {
                                    const std::string childName = item->path().filename().string();
                                    const bool childCollection = item->is_directory(ec);
                                    entries.push_back({*normalized == "/" ? "/" + childName
                                                            : *normalized + "/" + childName,
                                        childName, childCollection,
                                        childCollection ? 0U : item->file_size(ec)});
                                }
                            }
                            const std::string xml = generatePropfindXml(entries);
                            const std::string response = makeResponse(207, xml,
                                "application/xml; charset=utf-8");
                            sendAll(client, response.data(), response.size());
                        }
                    } else if (request.method == "GET" || request.method == "HEAD") {
                        if (!std::filesystem::is_regular_file(path, ec)) {
                            sendSimple(404, "Resource not found\n");
                        } else {
                            if (request.method == "HEAD") {
                                const std::uintmax_t size = std::filesystem::file_size(path, ec);
                                const std::string response = makeResponse(200, "",
                                    "application/octet-stream", {}, true,
                                    ec ? std::nullopt : std::optional<std::uintmax_t>(size));
                                sendAll(client, response.data(), response.size());
                            } else {
                                std::ifstream input(path, std::ios::binary);
                                if (!input) {
                                    sendSimple(500, "Cannot open resource\n");
                                } else {
                                    std::ostringstream body;
                                    body << input.rdbuf();
                                    sendSimple(200, body.str());
                                }
                            }
                        }
                    } else if (request.method == "PUT") {
                        if (request.body.size() > config_.maximumUploadBytes ||
                            !std::filesystem::is_directory(path.parent_path(), ec)) {
                            sendSimple(409, "The parent collection does not exist\n");
                        } else {
                            std::ofstream output(path, std::ios::binary | std::ios::trunc);
                            output.write(request.body.data(),
                                         static_cast<std::streamsize>(request.body.size()));
                            if (!output) {
                                sendSimple(507, "Cannot store the upload\n");
                            } else {
                                sendSimple(201, "");
                            }
                        }
                    } else if (request.method == "MKCOL") {
                        if (!request.body.empty()) {
                            sendSimple(400, "MKCOL does not accept a body\n");
                        } else if (std::filesystem::exists(path, ec)) {
                            sendSimple(405, "The resource already exists\n");
                        } else if (std::filesystem::create_directory(path, ec)) {
                            sendSimple(201, "");
                        } else {
                            sendSimple(409, "Cannot create the collection\n");
                        }
                    } else if (request.method == "DELETE") {
                        if (*normalized == "/") {
                            sendSimple(403, "The server root cannot be deleted\n");
                        } else if (std::filesystem::remove_all(path, ec) == 0 || ec) {
                            sendSimple(404, "Resource not found\n");
                        } else {
                            sendSimple(204, "");
                        }
                    } else if (request.method == "MOVE") {
                        const auto destination = normalizeWebDavPath(
                            destinationPath(request.header("destination")));
                        if (!destination || *destination == "/" || *normalized == "/") {
                            sendSimple(403, "The MOVE destination is invalid\n");
                        } else {
                            std::error_code targetError;
                            const std::filesystem::path target = std::filesystem::weakly_canonical(
                                canonicalRoot_ / relativePath(*destination), targetError);
                            const std::string overwrite = request.header("overwrite");
                            if (targetError || !isInside(canonicalRoot_, target) ||
                                (overwrite == "F" && std::filesystem::exists(target, ec))) {
                                sendSimple(412, "The destination exists or is invalid\n");
                            } else if (!std::filesystem::is_directory(target.parent_path(), ec)) {
                                sendSimple(409, "The destination collection does not exist\n");
                            } else {
                                if (overwrite != "F") {
                                    std::filesystem::remove_all(target, ec);
                                    ec.clear();
                                }
                                std::filesystem::rename(path, target, ec);
                                sendSimple(ec ? 409 : 201,
                                           ec ? "MOVE failed\n" : "");
                            }
                        }
                    } else {
                        sendSimple(501, "Method not implemented\n");
                    }
                }
            }
            buffer.erase(0, parsed.bytesConsumed);
            if (close || request.header("connection") == "close") {
                break;
            }
            continue;
        }

#ifdef _WIN32
        const int count = recv(static_cast<SOCKET>(client), received.data(),
                               static_cast<int>(received.size()), 0);
#else
        const ssize_t count = recv(static_cast<int>(client), received.data(),
                                   received.size(), 0);
#endif
        if (count <= 0) {
            break;
        }
        buffer.append(received.data(), static_cast<std::size_t>(count));
        if (buffer.size() > config_.maximumUploadBytes + 32U * 1024U) {
            break;
        }
    }
    closeClient(client);
}

} // namespace seconddesk::webdav
