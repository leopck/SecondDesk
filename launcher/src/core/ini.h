#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace seconddesk::core {

// Minimal ordered INI document used by the launcher core for profile,
// hotkey, and Moonlight-compatible settings serialization. It is pure C++17
// and has no platform dependencies.
class IniDocument {
public:
    struct Entry {
        std::string key;
        std::string value;
    };

    struct Section {
        std::string name;
        std::vector<Entry> entries;
    };

    void set(std::string_view section, std::string_view key, std::string_view value);
    bool has(std::string_view section, std::string_view key) const;
    std::optional<std::string> get(std::string_view section, std::string_view key) const;
    std::string getOr(std::string_view section, std::string_view key, std::string_view fallback) const;
    bool remove(std::string_view section, std::string_view key);
    const std::vector<Section>& sections() const { return sections_; }

    std::string serialize() const;

    // Parses text into an empty document. Returns false and fills error on
    // malformed input (missing '=', bad section header, or empty key). Lines
    // starting with '#' or ';' are comments. Key/value pairs before the first
    // [section] header live in the unnamed top-level section "".
    static bool parse(std::string_view text, IniDocument& out, std::string& error);

private:
    Section* findSection(std::string_view name);
    const Section* findSection(std::string_view name) const;

    std::vector<Section> sections_;
};

std::string trimText(std::string_view text);
bool parseBoolText(std::string_view text, bool& out);

}  // namespace seconddesk::core
