#include "webdav_core.h"

#include "sha256.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <limits>

namespace seconddesk::webdav {
namespace {

int fromHex(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

bool isToken(const std::string& text) {
    if (text.empty()) {
        return false;
    }
    const std::string separators = "()<>@,;:\\\"/[]?={} \t";
    return std::all_of(text.begin(), text.end(), [&](unsigned char c) {
        return c > 32U && c < 127U && separators.find(static_cast<char>(c)) ==
               std::string::npos;
    });
}

std::string trim(const std::string& text) {
    std::size_t begin = 0;
    while (begin < text.size() && (text[begin] == ' ' || text[begin] == '\t')) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t')) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool decodeContentLength(const std::string& value, std::size_t& result) {
    if (value.empty()) {
        return false;
    }
    unsigned long long parsed = 0;
    const char* begin = value.data();
    const char* end = begin + value.size();
    const auto conversion = std::from_chars(begin, end, parsed);
    if (conversion.ec != std::errc() || conversion.ptr != end ||
        parsed > std::numeric_limits<std::size_t>::max()) {
        return false;
    }
    result = static_cast<std::size_t>(parsed);
    return true;
}

} // namespace

std::optional<std::string> normalizeWebDavPath(const std::string& path) {
    if (path.empty() || path.front() != '/' ||
        path.find('\0') != std::string::npos ||
        path.find('\\') != std::string::npos) {
        return std::nullopt;
    }

    std::string decoded;
    decoded.reserve(path.size());
    for (std::size_t i = 0; i < path.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(path[i]);
        if (c < 0x20U || c == 0x7fU || c == '?' || c == '#') {
            return std::nullopt;
        }
        if (c != '%') {
            decoded.push_back(static_cast<char>(c));
            continue;
        }
        if (i + 2 >= path.size()) {
            return std::nullopt;
        }
        const int high = fromHex(path[i + 1]);
        const int low = fromHex(path[i + 2]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        c = static_cast<unsigned char>((high << 4) | low);
        i += 2;
        if (c == 0U || c < 0x20U || c == 0x7fU || c == '/' || c == '\\' ||
            c == '?' || c == '#') {
            return std::nullopt;
        }
        decoded.push_back(static_cast<char>(c));
    }

    std::string normalized = "/";
    std::size_t position = 1;
    while (position <= decoded.size()) {
        const std::size_t slash = decoded.find('/', position);
        const std::size_t end = slash == std::string::npos ? decoded.size() : slash;
        const std::string segment = decoded.substr(position, end - position);
        if (segment == "." || segment == "..") {
            return std::nullopt;
        }
        if (!segment.empty()) {
            if (normalized.size() > 1) {
                normalized.push_back('/');
            }
            normalized += segment;
        }
        if (slash == std::string::npos) {
            break;
        }
        position = slash + 1;
    }
    return normalized;
}

std::string xmlEscape(const std::string& value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (const char c : value) {
        switch (c) {
        case '&': escaped += "&amp;"; break;
        case '<': escaped += "&lt;"; break;
        case '>': escaped += "&gt;"; break;
        case '\"': escaped += "&quot;"; break;
        case '\'': escaped += "&apos;"; break;
        default: escaped.push_back(c); break;
        }
    }
    return escaped;
}

std::string uriEncodePath(const std::string& decodedPath) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string encoded;
    for (const unsigned char c : decodedPath) {
        const bool safe = std::isalnum(c) != 0 || c == '/' || c == '-' ||
                          c == '_' || c == '.' || c == '~';
        if (safe) {
            encoded.push_back(static_cast<char>(c));
        } else {
            encoded.push_back('%');
            encoded.push_back(digits[c >> 4U]);
            encoded.push_back(digits[c & 0x0fU]);
        }
    }
    return encoded;
}

std::string generatePropfindXml(const std::vector<DavEntry>& entries) {
    std::string xml = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
                      "<D:multistatus xmlns:D=\"DAV:\">";
    for (const DavEntry& entry : entries) {
        xml += "<D:response><D:href>" + xmlEscape(uriEncodePath(entry.href)) +
               "</D:href><D:propstat><D:prop><D:displayname>" +
               xmlEscape(entry.displayName) + "</D:displayname><D:resourcetype>";
        if (entry.isCollection) {
            xml += "<D:collection/>";
        }
        xml += "</D:resourcetype>";
        if (!entry.isCollection) {
            xml += "<D:getcontentlength>" + std::to_string(entry.size) +
                   "</D:getcontentlength>"
                   "<D:getcontenttype>application/octet-stream</D:getcontenttype>";
        }
        xml += "</D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat>"
               "</D:response>";
    }
    xml += "</D:multistatus>\n";
    return xml;
}

std::string HttpRequest::header(const std::string& lowerCaseName) const {
    const auto found = headers.find(lowerCaseName);
    return found == headers.end() ? std::string() : found->second;
}

HttpParseResult parseHttpRequest(const std::string& data,
                                 std::size_t maximumBodyBytes) {
    HttpParseResult result;
    const std::size_t headerEnd = data.find("\r\n\r\n");
    if (headerEnd == std::string::npos) {
        if (data.size() > 32U * 1024U || data.find('\0') != std::string::npos) {
            result.status = HttpParseStatus::Invalid;
            result.error = "The HTTP header is too large or contains a null byte";
        }
        return result;
    }
    if (headerEnd > 32U * 1024U) {
        result.status = HttpParseStatus::Invalid;
        result.error = "The HTTP header is too large";
        return result;
    }

    const std::size_t requestLineEnd = data.find("\r\n");
    if (requestLineEnd == std::string::npos || requestLineEnd > headerEnd) {
        result.status = HttpParseStatus::Invalid;
        result.error = "The request line is malformed";
        return result;
    }
    const std::string requestLine = data.substr(0, requestLineEnd);
    const std::size_t firstSpace = requestLine.find(' ');
    const std::size_t secondSpace = firstSpace == std::string::npos
        ? std::string::npos : requestLine.find(' ', firstSpace + 1);
    if (firstSpace == std::string::npos || secondSpace == std::string::npos ||
        requestLine.find(' ', secondSpace + 1) != std::string::npos) {
        result.status = HttpParseStatus::Invalid;
        result.error = "The request line is malformed";
        return result;
    }
    result.request.method = requestLine.substr(0, firstSpace);
    result.request.target = requestLine.substr(firstSpace + 1,
                                                secondSpace - firstSpace - 1);
    result.request.version = requestLine.substr(secondSpace + 1);
    if (!isToken(result.request.method) || result.request.target.empty() ||
        (result.request.version != "HTTP/1.1" &&
         result.request.version != "HTTP/1.0")) {
        result.status = HttpParseStatus::Invalid;
        result.error = "The request line is invalid";
        return result;
    }

    std::size_t position = requestLineEnd + 2;
    while (position < headerEnd) {
        const std::size_t lineEnd = data.find("\r\n", position);
        if (lineEnd == std::string::npos || lineEnd > headerEnd) {
            result.status = HttpParseStatus::Invalid;
            result.error = "A header line is malformed";
            return result;
        }
        const std::size_t colon = data.find(':', position);
        if (colon == std::string::npos || colon >= lineEnd) {
            result.status = HttpParseStatus::Invalid;
            result.error = "A header has no colon";
            return result;
        }
        const std::string name = lower(data.substr(position, colon - position));
        if (!isToken(name)) {
            result.status = HttpParseStatus::Invalid;
            result.error = "A header name is invalid";
            return result;
        }
        const std::string value = trim(data.substr(colon + 1, lineEnd - colon - 1));
        if (value.find('\0') != std::string::npos ||
            value.find('\r') != std::string::npos ||
            value.find('\n') != std::string::npos) {
            result.status = HttpParseStatus::Invalid;
            result.error = "A header value is invalid";
            return result;
        }
        if (!result.request.headers.emplace(name, value).second) {
            result.status = HttpParseStatus::Invalid;
            result.error = "Duplicate headers are not accepted";
            return result;
        }
        position = lineEnd + 2;
    }

    std::size_t contentLength = 0;
    const auto lengthHeader = result.request.headers.find("content-length");
    if (lengthHeader != result.request.headers.end() &&
        !decodeContentLength(trim(lengthHeader->second), contentLength)) {
        result.status = HttpParseStatus::Invalid;
        result.error = "Content-Length is invalid";
        return result;
    }
    if (result.request.headers.count("transfer-encoding") != 0) {
        result.status = HttpParseStatus::Invalid;
        result.error = "Transfer-Encoding is not supported";
        return result;
    }
    if (contentLength > maximumBodyBytes) {
        result.status = HttpParseStatus::Invalid;
        result.error = "The request body is too large";
        return result;
    }
    const std::size_t bodyStart = headerEnd + 4;
    if (data.size() - bodyStart < contentLength) {
        result.status = HttpParseStatus::Incomplete;
        result.request = HttpRequest{};
        return result;
    }
    result.request.body = data.substr(bodyStart, contentLength);
    result.bytesConsumed = bodyStart + contentLength;
    result.status = HttpParseStatus::Complete;
    return result;
}

std::string base64Decode(const std::string& text, bool& valid) {
    static const std::string alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    valid = false;
    if (text.empty() || text.size() % 4 != 0) {
        return {};
    }
    std::string output;
    output.reserve(text.size() / 4 * 3);
    for (std::size_t i = 0; i < text.size(); i += 4) {
        std::uint32_t bits = 0;
        unsigned padding = 0;
        for (std::size_t j = 0; j < 4; ++j) {
            const char c = text[i + j];
            bits <<= 6U;
            if (c == '=') {
                if (i + 4 != text.size() || j < 2) {
                    return {};
                }
                ++padding;
            } else {
                if (padding != 0) {
                    return {};
                }
                const std::size_t value = alphabet.find(c);
                if (value == std::string::npos) {
                    return {};
                }
                bits |= static_cast<std::uint32_t>(value);
            }
        }
        output.push_back(static_cast<char>((bits >> 16U) & 0xffU));
        if (padding < 2) {
            output.push_back(static_cast<char>((bits >> 8U) & 0xffU));
        }
        if (padding == 0) {
            output.push_back(static_cast<char>(bits & 0xffU));
        }
        if (padding > 2) {
            return {};
        }
    }
    valid = true;
    return output;
}

std::string base64Encode(const std::string& text) {
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string output;
    output.reserve((text.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < text.size(); i += 3) {
        const std::size_t remaining = text.size() - i;
        const std::uint32_t a = static_cast<unsigned char>(text[i]);
        const std::uint32_t b = remaining > 1
            ? static_cast<unsigned char>(text[i + 1]) : 0U;
        const std::uint32_t c = remaining > 2
            ? static_cast<unsigned char>(text[i + 2]) : 0U;
        const std::uint32_t bits = (a << 16U) | (b << 8U) | c;
        output.push_back(alphabet[(bits >> 18U) & 0x3fU]);
        output.push_back(alphabet[(bits >> 12U) & 0x3fU]);
        output.push_back(remaining > 1 ? alphabet[(bits >> 6U) & 0x3fU] : '=');
        output.push_back(remaining > 2 ? alphabet[bits & 0x3fU] : '=');
    }
    return output;
}

bool verifyHttpAuth(const HttpRequest& request, const std::string& bearerToken,
                    const std::string& basicUsername,
                    const std::string& basicPassword) {
    const std::string authorization = request.header("authorization");
    if (!bearerToken.empty() && authorization.size() > 7 &&
        lower(authorization.substr(0, 7)) == "bearer " &&
        constantTimeEqual(authorization.substr(7), bearerToken)) {
        return true;
    }
    if (!basicUsername.empty() && !basicPassword.empty() &&
        authorization.size() > 6 && lower(authorization.substr(0, 6)) == "basic ") {
        bool valid = false;
        const std::string decoded = base64Decode(trim(authorization.substr(6)), valid);
        if (valid) {
            const std::size_t colon = decoded.find(':');
            if (colon != std::string::npos) {
                const std::string user = decoded.substr(0, colon);
                const std::string password = decoded.substr(colon + 1);
                const bool userMatches = constantTimeEqual(user, basicUsername);
                const bool passwordMatches = constantTimeEqual(password, basicPassword);
                if (userMatches && passwordMatches) {
                    return true;
                }
            }
        }
    }
    return false;
}

} // namespace seconddesk::webdav
