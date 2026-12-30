#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace seconddesk::core {

// Parsed values of Sunshine's three productivity sharing flags from sunshine.conf.
// std::nullopt means the key was not explicitly present in the file.
struct HostSharingState {
    std::optional<bool> drive;
    std::optional<bool> print;
    std::optional<bool> mic;

    bool allEnabled() const {
        return drive.value_or(false) && print.value_or(false) && mic.value_or(false);
    }
    bool anyEnabled() const {
        return drive.value_or(false) || print.value_or(false) || mic.value_or(false);
    }
};

// Parses productivity_drive, productivity_print, and productivity_mic using the
// same line, comment, list, and boolean rules as Sunshine's config.cpp.
HostSharingState parseHostSharingConfig(std::string_view content);

// Appends "productivity_drive = enabled", "productivity_print = enabled", and
// "productivity_mic = enabled" ONLY for keys not already explicitly set in
// content. Preserves all existing lines, comments, line endings, and explicit
// user values (including disabled) byte-for-byte in UTF-8.
std::string enableHostSharingIfMissing(std::string_view content, bool* changed = nullptr);

// Plain-language summary for the This PC view.
std::string plainHostSharingSummary(const HostSharingState& state);

}  // namespace seconddesk::core
