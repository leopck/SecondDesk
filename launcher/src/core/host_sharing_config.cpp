#include "core/host_sharing_config.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace seconddesk::core {
namespace {

bool isSpaceOrTab(char c) {
    return c == ' ' || c == '\t';
}

bool isEndline(char c) {
    return c == '\r' || c == '\n';
}

std::string_view trimSpaces(std::string_view s) {
    while (!s.empty() && isSpaceOrTab(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && isSpaceOrTab(s.back())) {
        s.remove_suffix(1);
    }
    return s;
}

// Matches Sunshine's config::bool_f / is_explicitly_enabled in SS/src/config.cpp.
bool parseSunshineBool(std::string_view raw) {
    const std::string_view trimmed = trimSpaces(raw);
    if (trimmed.empty()) {
        return false;
    }
    if (trimmed.find('1') != std::string_view::npos) {
        return true;
    }
    std::string lower(trimmed);
    for (char& c : lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return lower == "true" || lower == "yes" || lower == "enable" ||
           lower == "enabled" || lower == "on" || lower == "1";
}

std::size_t skipBracketList(std::string_view text, std::size_t pos) {
    int depth = 1;
    while (pos < text.size() && depth > 0) {
        if (text[pos] == '[') {
            ++depth;
        } else if (text[pos] == ']') {
            --depth;
        }
        ++pos;
    }
    return pos;
}

bool detectCrLf(std::string_view content) {
    const std::size_t lf = content.find('\n');
    return lf != std::string_view::npos && lf > 0 && content[lf - 1] == '\r';
}

}  // namespace

HostSharingState parseHostSharingConfig(std::string_view content) {
    HostSharingState state;
    std::size_t pos = 0;
    // Tolerate UTF-8 BOM at the start of the file.
    if (content.size() >= 3 &&
        static_cast<unsigned char>(content[0]) == 0xEFU &&
        static_cast<unsigned char>(content[1]) == 0xBBU &&
        static_cast<unsigned char>(content[2]) == 0xBFU) {
        pos = 3;
    }

    while (pos < content.size()) {
        while (pos < content.size() && (isSpaceOrTab(content[pos]) || isEndline(content[pos]))) {
            ++pos;
        }
        if (pos >= content.size()) {
            break;
        }
        std::size_t lineEnd = pos;
        while (lineEnd < content.size() && !isEndline(content[lineEnd])) {
            ++lineEnd;
        }
        const std::string_view line = content.substr(pos, lineEnd - pos);
        const std::size_t hash = line.find('#');
        const std::string_view effective = trimSpaces(hash == std::string_view::npos ? line : line.substr(0, hash));
        const std::size_t eq = effective.find('=');

        std::size_t nextPos = lineEnd;
        if (eq != std::string_view::npos && eq > 0) {
            const std::string_view key = trimSpaces(effective.substr(0, eq));
            const std::string_view val = trimSpaces(effective.substr(eq + 1));

            // Advance past multi-line [...] values so lines inside a list are never misread as keys.
            if (!val.empty() && val.front() == '[') {
                const std::size_t valOffsetInLine = line.find('[');
                if (valOffsetInLine != std::string_view::npos) {
                    nextPos = skipBracketList(content, pos + valOffsetInLine + 1);
                }
            }

            if (!val.empty()) {
                // First occurrence wins, matching Sunshine's vars.try_emplace.
                if (key == "productivity_drive" && !state.drive.has_value()) {
                    state.drive = parseSunshineBool(val);
                } else if (key == "productivity_print" && !state.print.has_value()) {
                    state.print = parseSunshineBool(val);
                } else if (key == "productivity_mic" && !state.mic.has_value()) {
                    state.mic = parseSunshineBool(val);
                }
            }
        }

        pos = nextPos;
        if (pos < content.size()) {
            if (content[pos] == '\r' && pos + 1 < content.size() && content[pos + 1] == '\n') {
                pos += 2;
            } else if (isEndline(content[pos])) {
                ++pos;
            }
        }
    }

    return state;
}

std::string enableHostSharingIfMissing(std::string_view content, bool* changed) {
    const HostSharingState existing = parseHostSharingConfig(content);
    std::vector<const char*> missing;
    if (!existing.drive.has_value()) {
        missing.push_back("productivity_drive");
    }
    if (!existing.print.has_value()) {
        missing.push_back("productivity_print");
    }
    if (!existing.mic.has_value()) {
        missing.push_back("productivity_mic");
    }
    if (missing.empty()) {
        if (changed != nullptr) {
            *changed = false;
        }
        return std::string(content);
    }

    const std::string nl = detectCrLf(content) ? "\r\n" : "\n";
    std::string out(content);
    if (!out.empty() && out.back() != '\n' && out.back() != '\r') {
        out += nl;
    } else if (!out.empty() && out.back() == '\r') {
        out.push_back('\n');
    }
    for (const char* key : missing) {
        out += key;
        out += " = enabled";
        out += nl;
    }
    if (changed != nullptr) {
        *changed = true;
    }
    return out;
}

std::string plainHostSharingSummary(const HostSharingState& state) {
    if (state.allEnabled()) {
        return "Sharing from approved devices: Allowed (folder, printer, microphone)";
    }
    if (!state.anyEnabled()) {
        return "Sharing from approved devices: Off";
    }
    std::string parts;
    auto add = [&parts](const char* name) {
        if (!parts.empty()) {
            parts += ", ";
        }
        parts += name;
    };
    if (state.drive.value_or(false)) {
        add("folder");
    }
    if (state.print.value_or(false)) {
        add("printer");
    }
    if (state.mic.value_or(false)) {
        add("microphone");
    }
    return "Sharing from approved devices: Allowed (" + parts + ")";
}

}  // namespace seconddesk::core
