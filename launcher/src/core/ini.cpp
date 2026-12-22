#include "core/ini.h"

#include <algorithm>
#include <cctype>

namespace seconddesk::core {
namespace {

bool isSpace(char c) {
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

std::string sanitizeLineValue(std::string_view text) {
    std::string result = trimText(text);
    for (char& c : result) {
        if (c == '\r' || c == '\n') {
            c = ' ';
        }
    }
    return result;
}

std::string lowerAscii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (char c : text) {
        result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return result;
}

}  // namespace

std::string trimText(std::string_view text) {
    std::size_t begin = 0;
    while (begin < text.size() && isSpace(text[begin])) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin && isSpace(text[end - 1])) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

bool parseBoolText(std::string_view text, bool& out) {
    const std::string value = lowerAscii(trimText(text));
    if (value == "true" || value == "1" || value == "yes" || value == "on") {
        out = true;
        return true;
    }
    if (value == "false" || value == "0" || value == "no" || value == "off") {
        out = false;
        return true;
    }
    return false;
}

IniDocument::Section* IniDocument::findSection(std::string_view name) {
    for (Section& section : sections_) {
        if (section.name == name) {
            return &section;
        }
    }
    return nullptr;
}

const IniDocument::Section* IniDocument::findSection(std::string_view name) const {
    for (const Section& section : sections_) {
        if (section.name == name) {
            return &section;
        }
    }
    return nullptr;
}

void IniDocument::set(std::string_view section, std::string_view key, std::string_view value) {
    const std::string cleanKey = sanitizeLineValue(key);
    if (cleanKey.empty()) {
        return;
    }
    Section* target = findSection(section);
    if (target == nullptr) {
        sections_.push_back(Section{std::string(section), {}});
        target = &sections_.back();
    }
    const std::string cleanValue = sanitizeLineValue(value);
    for (Entry& entry : target->entries) {
        if (entry.key == cleanKey) {
            entry.value = cleanValue;
            return;
        }
    }
    target->entries.push_back(Entry{cleanKey, cleanValue});
}

bool IniDocument::has(std::string_view section, std::string_view key) const {
    const Section* target = findSection(section);
    if (target == nullptr) {
        return false;
    }
    for (const Entry& entry : target->entries) {
        if (entry.key == key) {
            return true;
        }
    }
    return false;
}

std::optional<std::string> IniDocument::get(std::string_view section, std::string_view key) const {
    const Section* target = findSection(section);
    if (target == nullptr) {
        return std::nullopt;
    }
    for (const Entry& entry : target->entries) {
        if (entry.key == key) {
            return entry.value;
        }
    }
    return std::nullopt;
}

std::string IniDocument::getOr(std::string_view section, std::string_view key, std::string_view fallback) const {
    const std::optional<std::string> value = get(section, key);
    return value.has_value() ? *value : std::string(fallback);
}

bool IniDocument::remove(std::string_view section, std::string_view key) {
    Section* target = findSection(section);
    if (target == nullptr) {
        return false;
    }
    for (auto it = target->entries.begin(); it != target->entries.end(); ++it) {
        if (it->key == key) {
            target->entries.erase(it);
            return true;
        }
    }
    return false;
}

std::string IniDocument::serialize() const {
    std::string output;
    bool firstSection = true;
    for (const Section& section : sections_) {
        if (section.name.empty() && section.entries.empty()) {
            continue;
        }
        if (!firstSection) {
            output.push_back('\n');
        }
        firstSection = false;
        if (!section.name.empty()) {
            output += '[';
            output += section.name;
            output += "]\n";
        }
        for (const Entry& entry : section.entries) {
            output += entry.key;
            output.push_back('=');
            output += entry.value;
            output.push_back('\n');
        }
    }
    return output;
}

bool IniDocument::parse(std::string_view text, IniDocument& out, std::string& error) {
    out = IniDocument{};
    error.clear();

    // Strip a UTF-8 BOM when present.
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        text.remove_prefix(3);
    }

    std::string currentSection;
    std::size_t lineNumber = 0;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t next = text.find('\n', pos);
        const std::size_t lineEnd = (next == std::string_view::npos) ? text.size() : next;
        std::string_view line = text.substr(pos, lineEnd - pos);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        ++lineNumber;
        const std::string trimmed = trimText(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') {
            if (next == std::string_view::npos) {
                break;
            }
            pos = next + 1;
            continue;
        }
        if (trimmed.front() == '[') {
            if (trimmed.back() != ']' || trimmed.size() < 3) {
                error = "line " + std::to_string(lineNumber) + ": malformed section header";
                return false;
            }
            currentSection = trimText(std::string_view(trimmed).substr(1, trimmed.size() - 2));
            if (currentSection.empty()) {
                error = "line " + std::to_string(lineNumber) + ": empty section name";
                return false;
            }
            if (out.findSection(currentSection) == nullptr) {
                out.sections_.push_back(Section{currentSection, {}});
            }
        } else {
            const std::size_t equals = trimmed.find('=');
            if (equals == std::string::npos) {
                error = "line " + std::to_string(lineNumber) + ": expected key=value";
                return false;
            }
            const std::string key = trimText(std::string_view(trimmed).substr(0, equals));
            if (key.empty()) {
                error = "line " + std::to_string(lineNumber) + ": empty key";
                return false;
            }
            const std::string value = trimText(std::string_view(trimmed).substr(equals + 1));
            out.set(currentSection, key, value);
        }
        if (next == std::string_view::npos) {
            break;
        }
        pos = next + 1;
    }
    return true;
}

}  // namespace seconddesk::core
