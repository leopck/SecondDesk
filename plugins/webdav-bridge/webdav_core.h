#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace seconddesk::webdav {

// The decoded path starts at the server root. Dot segments, separators hidden
// behind percent encoding, backslashes, controls, and null bytes are invalid.
std::optional<std::string> normalizeWebDavPath(const std::string& path);

struct DavEntry {
    std::string href;
    std::string displayName;
    bool isCollection = false;
    std::uintmax_t size = 0;
};

std::string xmlEscape(const std::string& value);
std::string uriEncodePath(const std::string& decodedPath);
std::string generatePropfindXml(const std::vector<DavEntry>& entries);

struct HttpRequest {
    std::string method;
    std::string target;
    std::string version;
    std::map<std::string, std::string> headers;
    std::string body;

    std::string header(const std::string& lowerCaseName) const;
};

enum class HttpParseStatus {
    Incomplete,
    Complete,
    Invalid
};

struct HttpParseResult {
    HttpParseStatus status = HttpParseStatus::Incomplete;
    HttpRequest request;
    std::size_t bytesConsumed = 0;
    std::string error;
};

HttpParseResult parseHttpRequest(const std::string& data,
                                 std::size_t maximumBodyBytes = 64U * 1024U * 1024U);
bool verifyHttpAuth(const HttpRequest& request, const std::string& bearerToken,
                    const std::string& basicUsername,
                    const std::string& basicPassword);
std::string base64Decode(const std::string& text, bool& valid);
std::string base64Encode(const std::string& text);

} // namespace seconddesk::webdav
