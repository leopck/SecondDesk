#pragma once

#include "core/ini.h"

#include <string>
#include <string_view>
#include <vector>

namespace seconddesk::core {

struct SavedComputer {
    std::string id;
    std::string name;
    std::string address;
    std::string lastUsed;
    bool paired = false;
};

// Manages the user's saved remote computers in pure C++17 (no platform headers).
class ComputerStore {
public:
    const std::vector<SavedComputer>& computers() const { return computers_; }
    const SavedComputer* find(std::string_view id) const;
    const SavedComputer* findByAddress(std::string_view address) const;
    const SavedComputer* selected() const;
    const std::string& selectedId() const { return selectedId_; }

    bool select(std::string_view id);
    bool add(std::string_view name,
             std::string_view address,
             std::string* outId = nullptr,
             std::string* error = nullptr);
    bool rename(std::string_view id, std::string_view newName, std::string* error = nullptr);
    bool updateAddress(std::string_view id, std::string_view newAddress, std::string* error = nullptr);
    bool remove(std::string_view id);
    bool markPaired(std::string_view id, bool paired);
    bool markUsed(std::string_view id, std::string_view timestamp);
    void clear();

    void writeToIni(IniDocument& doc) const;
    // Loads [computer <id>] sections and [launcher] selected_computer.
    // Migrates [launcher] last_host when no [computer ...] section exists.
    bool loadFromIni(const IniDocument& doc,
                     bool* migratedFromLastHost = nullptr,
                     std::vector<std::string>* warnings = nullptr);

private:
    SavedComputer* findMutable(std::string_view id);
    std::string allocateId() const;

    std::vector<SavedComputer> computers_;
    std::string selectedId_;
};

}  // namespace seconddesk::core
