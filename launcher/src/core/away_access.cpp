#include "core/away_access.h"

#include <cctype>
#include <cstdint>
#include <functional>

namespace seconddesk::core {
namespace {

// Walks JSON without building a tree. Values the caller does not want are skipped.
class JsonReader {
public:
    explicit JsonReader(std::string_view text) : text_(text) {}

    bool object(const std::function<bool(const std::string& key)>& member) {
        if (!enter('{')) {
            return false;
        }
        bool ok = true;
        if (!take('}')) {
            do {
                std::string key;
                ok = string(key) && take(':') && member(key);
            } while (ok && take(','));
            ok = ok && take('}');
        }
        --depth_;
        return ok;
    }

    bool array(const std::function<bool()>& element) {
        if (!enter('[')) {
            return false;
        }
        bool ok = true;
        if (!take(']')) {
            do {
                ok = element();
            } while (ok && take(','));
            ok = ok && take(']');
        }
        --depth_;
        return ok;
    }

    bool string(std::string& out) {
        out.clear();
        if (!take('"')) {
            return false;
        }
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') {
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20) {
                return false;
            }
            if (c != '\\') {
                out.push_back(c);
            } else if (!escape(out)) {
                return false;
            }
        }
        return false;
    }

    // A value of another type counts as absent, so that a changed field in a
    // newer Tailscale does not hide the rest.
    bool stringOrSkip(std::string& out) { return peek() == '"' ? string(out) : skip(); }

    bool boolOrSkip(bool& out) {
        if (word("true")) {
            out = true;
            return true;
        }
        if (word("false")) {
            out = false;
            return true;
        }
        return skip();
    }

    bool skip() {
        switch (peek()) {
            case '{': return object([this](const std::string&) { return skip(); });
            case '[': return array([this]() { return skip(); });
            case '"': {
                std::string ignored;
                return string(ignored);
            }
            default: break;
        }
        if (word("true") || word("false") || word("null")) {
            return true;
        }
        const std::size_t start = pos_;
        while (pos_ < text_.size() && (std::isdigit(static_cast<unsigned char>(text_[pos_])) != 0 ||
                                       std::string_view("+-.eE").find(text_[pos_]) != std::string_view::npos)) {
            ++pos_;
        }
        return pos_ != start;
    }

    char peek() {
        while (pos_ < text_.size() && std::string_view(" \t\r\n").find(text_[pos_]) != std::string_view::npos) {
            ++pos_;
        }
        return pos_ < text_.size() ? text_[pos_] : '\0';
    }

    bool atEnd() { return peek() == '\0' && pos_ >= text_.size(); }

private:
    static constexpr int kMaxDepth = 32;

    bool take(char wanted) {
        if (peek() != wanted) {
            return false;
        }
        ++pos_;
        return true;
    }

    bool enter(char bracket) {
        if (depth_ >= kMaxDepth || !take(bracket)) {
            return false;
        }
        ++depth_;
        return true;
    }

    bool word(std::string_view wanted) {
        peek();
        if (text_.substr(pos_, wanted.size()) != wanted) {
            return false;
        }
        pos_ += wanted.size();
        return true;
    }

    bool escape(std::string& out) {
        if (pos_ >= text_.size()) {
            return false;
        }
        const char c = text_[pos_++];
        switch (c) {
            case '"':
            case '\\':
            case '/': out.push_back(c); return true;
            case 'b': out.push_back('\b'); return true;
            case 'f': out.push_back('\f'); return true;
            case 'n': out.push_back('\n'); return true;
            case 'r': out.push_back('\r'); return true;
            case 't': out.push_back('\t'); return true;
            case 'u': break;
            default: return false;
        }
        std::uint32_t code = 0;
        for (int i = 0; i < 4; ++i) {
            if (pos_ >= text_.size() || std::isxdigit(static_cast<unsigned char>(text_[pos_])) == 0) {
                return false;
            }
            const char digit = static_cast<char>(std::tolower(static_cast<unsigned char>(text_[pos_++])));
            code = code * 16 + static_cast<std::uint32_t>(digit <= '9' ? digit - '0' : digit - 'a' + 10);
        }
        // Go escapes only <, >, & and separators; names and addresses are ASCII.
        out.push_back(code < 0x80 ? static_cast<char>(code) : '?');
        return true;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    int depth_ = 0;
};

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

std::string lowered(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool isNameChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '.';
}

}  // namespace

bool parseTailscaleStatus(std::string_view json, TailscaleStatus& out) {
    TailscaleStatus status;
    std::string dnsName;
    bool namesEnabled = false;
    JsonReader reader(json);

    const bool ok = reader.object([&](const std::string& key) {
        if (key == "BackendState") {
            return reader.stringOrSkip(status.backendState);
        }
        if (key == "CurrentTailnet" && reader.peek() == '{') {
            return reader.object([&](const std::string& field) {
                return field == "MagicDNSEnabled" ? reader.boolOrSkip(namesEnabled) : reader.skip();
            });
        }
        if (key == "Self" && reader.peek() == '{') {
            return reader.object([&](const std::string& field) {
                if (field == "DNSName") {
                    return reader.stringOrSkip(dnsName);
                }
                if (field == "Online") {
                    return reader.boolOrSkip(status.online);
                }
                if (field == "TailscaleIPs" && reader.peek() == '[') {
                    return reader.array([&]() {
                        std::string address;
                        if (!reader.stringOrSkip(address)) {
                            return false;
                        }
                        if (status.ipv4.empty() && address.find('.') != std::string::npos &&
                            address.find(':') == std::string::npos) {
                            status.ipv4 = address;
                        }
                        return true;
                    });
                }
                return reader.skip();
            });
        }
        return reader.skip();
    });
    if (!ok || !reader.atEnd() || status.backendState.empty()) {
        return false;
    }

    if (namesEnabled) {
        if (!dnsName.empty() && dnsName.back() == '.') {
            dnsName.pop_back();
        }
        status.deviceName = dnsName;
    }
    out = status;
    return true;
}

AwaySummary summarizeAwayAccess(bool installed, const TailscaleStatus* status, bool hostReady) {
    AwaySummary s;
    if (!installed) {
        s.state = AwayState::NotInstalled;
        s.title = "Tailscale is not installed on this PC.";
        s.hint = "Install it with the button below, then come back here.";
        return s;
    }
    if (status == nullptr) {
        s.state = AwayState::NotAnswering;
        s.title = "Tailscale is installed but does not answer.";
        s.hint = "Start Tailscale from the Start menu, then check again.";
        return s;
    }

    const std::string& state = status->backendState;
    if (state == "NeedsMachineAuth") {
        s.state = AwayState::WaitingForApproval;
        s.title = "This PC is waiting for approval on your server.";
        s.hint = "Approve it on the server, then check again.";
        return s;
    }
    if (state == "Stopped") {
        s.state = AwayState::TurnedOff;
        s.title = "Tailscale is turned off.";
        s.hint = "Click the Tailscale icon next to the clock and choose Connect.";
        return s;
    }
    // Tailscale reports NoState for a moment after it starts, also when this PC
    // belongs to a network. It is not a sign that the PC is free to join another.
    if (state == "Starting" || state == "NoState") {
        s.state = AwayState::Starting;
        s.title = "Tailscale is connecting...";
        s.hint = "This usually takes a few seconds.";
        return s;
    }
    if (state != "Running") {
        s.state = AwayState::SignedOut;
        s.title = "This PC has not joined your home server yet.";
        s.hint = "Enter the address and one-time key that your server printed.";
        s.canJoin = true;
        return s;
    }

    s.address = status->ipv4.empty() ? status->deviceName : status->ipv4;
    if (!hostReady) {
        s.state = AwayState::HostOff;
        s.title = "This PC does not accept connections right now.";
        s.hint = "Open the Connections tab and turn on Allow connections to this PC.";
    } else if (!status->online) {
        s.state = AwayState::ServerOffline;
        s.title = "Your home server does not answer.";
        s.hint = "Check that the server is on and has internet. New connections may fail until then.";
    } else {
        s.state = AwayState::Ready;
        s.title = "This PC is ready for access from outside.";
        s.hint = "On your phone, turn on Tailscale and add this computer:";
    }
    return s;
}

bool normalizeServerAddress(std::string_view input, std::string& address, std::string& error) {
    std::string host = lowered(trimmed(input));
    if (host.rfind("http://", 0) == 0) {
        error = "The address must start with https://, because the key would travel unprotected.";
        return false;
    }
    if (host.rfind("https://", 0) == 0) {
        host.erase(0, 8);
    }
    if (!host.empty() && host.back() == '/') {
        host.pop_back();
    }

    std::string port;
    if (const std::size_t colon = host.find(':'); colon != std::string::npos) {
        port = host.substr(colon + 1);
        host.resize(colon);
        int number = 0;
        bool digits = !port.empty() && port.size() <= 5;
        for (const char c : port) {
            digits = digits && std::isdigit(static_cast<unsigned char>(c)) != 0;
            number = digits ? number * 10 + (c - '0') : 0;
        }
        if (!digits || number < 1 || number > 65535) {
            error = "The port in the server address is not valid.";
            return false;
        }
    }

    bool valid = !host.empty() && host.size() <= 253 && host.find('.') != std::string::npos &&
                 host.find("..") == std::string::npos;
    for (const char c : host) {
        valid = valid && isNameChar(c);
    }
    if (!valid || !std::isalnum(static_cast<unsigned char>(host.front())) ||
        !std::isalnum(static_cast<unsigned char>(host.back()))) {
        error = "Enter your server address, for example desk.example.com.";
        return false;
    }
    address = "https://" + host + (port.empty() || port == "443" ? "" : ":" + port);
    error.clear();
    return true;
}

bool validateJoinKey(std::string_view input, std::string& key, std::string& error) {
    // Headscale v0.29: hskey-auth-<12 characters>-<64 characters>
    constexpr std::string_view kPrefix = "hskey-auth-";
    constexpr std::size_t kSeparator = kPrefix.size() + 12;
    const std::string_view text = trimmed(input);
    bool valid = text.size() == kSeparator + 1 + 64 && text.substr(0, kPrefix.size()) == kPrefix &&
                 text[kSeparator] == '-';
    for (const char c : text) {
        valid = valid && (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_');
    }
    if (!valid) {
        error = text.empty() ? "Enter the one-time key that your server printed."
                             : "This is not a complete key. Copy the whole key from your server.";
        return false;
    }
    key = std::string(text);
    error.clear();
    return true;
}

std::vector<std::string> buildTailscaleJoinArgs(std::string_view serverAddress, std::string_view keyFile) {
    return {
        "up",
        "--login-server=" + std::string(serverAddress),
        "--auth-key=file:" + std::string(keyFile),
        // Keeps the PC reachable after Windows restarts and nobody has signed in.
        "--unattended",
        "--accept-dns=true",
        "--accept-routes=false",
        // Settings left over from an earlier sign-in would otherwise stop the command.
        "--reset",
        "--timeout=30s",
    };
}

std::string plainJoinError(std::string_view output, bool timedOut) {
    const std::string text = lowered(output);
    const auto has = [&text](std::string_view part) { return text.find(part) != std::string::npos; };
    if (has("certificate") || has("x509")) {
        return "The server's security certificate is not valid. Check the address and the server.";
    }
    if (has("expired")) {
        return "This key has expired. Make a new one on your server.";
    }
    if (has("already used") || has("already been used")) {
        return "This key was already used. Make a new one on your server.";
    }
    if (has("auth key")) {
        return "Your server did not accept this key. Make a new one and try again.";
    }
    if (has("access denied") || has("access is denied")) {
        return "Windows did not allow this. Another user of this PC may be signed in to Tailscale.";
    }
    if (timedOut || has("timeout")) {
        return "Your server did not answer. Check the address and that the server is on.";
    }
    return "Tailscale could not join your server. Check the address and the key.";
}

}  // namespace seconddesk::core
