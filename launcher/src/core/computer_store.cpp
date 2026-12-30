#include "core/computer_store.h"

#include <algorithm>
#include <cctype>

namespace seconddesk::core {
namespace {

bool hasControlChar(std::string_view text) {
    for (const char c : text) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20U || u == 0x7FU) {
            return true;
        }
    }
    return false;
}

bool validId(std::string_view id) {
    if (id.empty()) {
        return false;
    }
    for (const char c : id) {
        const unsigned char u = static_cast<unsigned char>(c);
        const bool ok = std::isalnum(u) != 0 || c == '-' || c == '_';
        if (!ok) {
            return false;
        }
    }
    return true;
}

std::string lowerAscii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

}  // namespace

const SavedComputer* ComputerStore::find(std::string_view id) const {
    for (const SavedComputer& pc : computers_) {
        if (pc.id == id) {
            return &pc;
        }
    }
    return nullptr;
}

SavedComputer* ComputerStore::findMutable(std::string_view id) {
    for (SavedComputer& pc : computers_) {
        if (pc.id == id) {
            return &pc;
        }
    }
    return nullptr;
}

const SavedComputer* ComputerStore::findByAddress(std::string_view address) const {
    const std::string needle = lowerAscii(trimText(address));
    if (needle.empty()) {
        return nullptr;
    }
    for (const SavedComputer& pc : computers_) {
        if (lowerAscii(pc.address) == needle) {
            return &pc;
        }
    }
    return nullptr;
}

const SavedComputer* ComputerStore::selected() const {
    if (selectedId_.empty()) {
        return computers_.empty() ? nullptr : &computers_.front();
    }
    const SavedComputer* found = find(selectedId_);
    return found != nullptr ? found : (computers_.empty() ? nullptr : &computers_.front());
}

bool ComputerStore::select(std::string_view id) {
    if (find(id) == nullptr) {
        return false;
    }
    selectedId_ = std::string(id);
    return true;
}

std::string ComputerStore::allocateId() const {
    for (std::size_t n = 1; n < 100000; ++n) {
        const std::string candidate = "pc-" + std::to_string(n);
        if (find(candidate) == nullptr) {
            return candidate;
        }
    }
    return "pc-extra";
}

bool ComputerStore::add(std::string_view name,
                        std::string_view address,
                        std::string* outId,
                        std::string* error) {
    const std::string trimmedAddress = trimText(address);
    if (trimmedAddress.empty()) {
        if (error != nullptr) {
            *error = "Enter a computer address or name.";
        }
        return false;
    }
    if (hasControlChar(trimmedAddress)) {
        if (error != nullptr) {
            *error = "Computer address contains an invalid character.";
        }
        return false;
    }
    std::string trimmedName = trimText(name);
    if (trimmedName.empty()) {
        trimmedName = trimmedAddress;
    }
    if (hasControlChar(trimmedName)) {
        if (error != nullptr) {
            *error = "Computer name contains an invalid character.";
        }
        return false;
    }
    if (findByAddress(trimmedAddress) != nullptr) {
        if (error != nullptr) {
            *error = "A computer with that address is already saved.";
        }
        return false;
    }

    SavedComputer entry;
    entry.id = allocateId();
    entry.name = trimmedName;
    entry.address = trimmedAddress;
    computers_.push_back(entry);
    selectedId_ = entry.id;
    if (outId != nullptr) {
        *outId = entry.id;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool ComputerStore::rename(std::string_view id, std::string_view newName, std::string* error) {
    SavedComputer* target = findMutable(id);
    if (target == nullptr) {
        if (error != nullptr) {
            *error = "Computer not found.";
        }
        return false;
    }
    const std::string trimmed = trimText(newName);
    if (trimmed.empty()) {
        if (error != nullptr) {
            *error = "Enter a name for the computer.";
        }
        return false;
    }
    if (hasControlChar(trimmed)) {
        if (error != nullptr) {
            *error = "Computer name contains an invalid character.";
        }
        return false;
    }
    target->name = trimmed;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool ComputerStore::updateAddress(std::string_view id, std::string_view newAddress, std::string* error) {
    SavedComputer* target = findMutable(id);
    if (target == nullptr) {
        if (error != nullptr) {
            *error = "Computer not found.";
        }
        return false;
    }
    const std::string trimmed = trimText(newAddress);
    if (trimmed.empty() || hasControlChar(trimmed)) {
        if (error != nullptr) {
            *error = "Enter a valid computer address.";
        }
        return false;
    }
    const SavedComputer* existing = findByAddress(trimmed);
    if (existing != nullptr && existing->id != target->id) {
        if (error != nullptr) {
            *error = "Another saved computer already uses that address.";
        }
        return false;
    }
    target->address = trimmed;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool ComputerStore::remove(std::string_view id) {
    for (auto it = computers_.begin(); it != computers_.end(); ++it) {
        if (it->id == id) {
            computers_.erase(it);
            if (selectedId_ == id) {
                selectedId_ = computers_.empty() ? std::string() : computers_.front().id;
            }
            return true;
        }
    }
    return false;
}

bool ComputerStore::markPaired(std::string_view id, bool paired) {
    SavedComputer* target = findMutable(id);
    if (target == nullptr) {
        return false;
    }
    target->paired = paired;
    return true;
}

bool ComputerStore::markUsed(std::string_view id, std::string_view timestamp) {
    SavedComputer* target = findMutable(id);
    if (target == nullptr) {
        return false;
    }
    target->lastUsed = trimText(timestamp);
    return true;
}

void ComputerStore::clear() {
    computers_.clear();
    selectedId_.clear();
}

void ComputerStore::writeToIni(IniDocument& doc) const {
    if (!selectedId_.empty()) {
        doc.set("launcher", "selected_computer", selectedId_);
    }
    if (const SavedComputer* sel = selected(); sel != nullptr) {
        doc.set("launcher", "last_host", sel->address);
    }
    for (const SavedComputer& pc : computers_) {
        const std::string section = "computer " + pc.id;
        doc.set(section, "name", pc.name);
        doc.set(section, "address", pc.address);
        doc.set(section, "last_used", pc.lastUsed);
        doc.set(section, "paired", pc.paired ? "true" : "false");
    }
}

bool ComputerStore::loadFromIni(const IniDocument& doc,
                                bool* migratedFromLastHost,
                                std::vector<std::string>* warnings) {
    if (migratedFromLastHost != nullptr) {
        *migratedFromLastHost = false;
    }
    ComputerStore loaded;
    bool sawComputerSection = false;
    for (const IniDocument::Section& section : doc.sections()) {
        if (section.name.rfind("computer ", 0) != 0) {
            continue;
        }
        sawComputerSection = true;
        const std::string id = trimText(std::string_view(section.name).substr(9));
        if (!validId(id) || loaded.find(id) != nullptr) {
            if (warnings != nullptr) {
                warnings->push_back("Skipped an invalid or duplicate saved computer entry.");
            }
            continue;
        }
        const std::string address = trimText(doc.getOr(section.name, "address", ""));
        if (address.empty() || hasControlChar(address)) {
            if (warnings != nullptr) {
                warnings->push_back("Skipped a saved computer with an empty or invalid address.");
            }
            continue;
        }
        std::string name = trimText(doc.getOr(section.name, "name", address));
        if (name.empty() || hasControlChar(name)) {
            name = address;
        }
        bool paired = false;
        if (const auto rawPaired = doc.get(section.name, "paired"); rawPaired.has_value()) {
            if (!parseBoolText(*rawPaired, paired)) {
                paired = false;
                if (warnings != nullptr) {
                    warnings->push_back("Ignored an invalid paired flag for '" + name + "'.");
                }
            }
        }
        SavedComputer entry;
        entry.id = id;
        entry.name = name;
        entry.address = address;
        entry.lastUsed = trimText(doc.getOr(section.name, "last_used", ""));
        entry.paired = paired;
        loaded.computers_.push_back(std::move(entry));
    }

    if (!sawComputerSection) {
        const std::string legacyHost = trimText(doc.getOr("launcher", "last_host", ""));
        if (!legacyHost.empty() && !hasControlChar(legacyHost)) {
            std::string ignoredError;
            if (loaded.add(legacyHost, legacyHost, nullptr, &ignoredError)) {
                if (migratedFromLastHost != nullptr) {
                    *migratedFromLastHost = true;
                }
            }
        }
    }

    const std::string savedSelected = trimText(doc.getOr("launcher", "selected_computer", ""));
    if (!savedSelected.empty() && loaded.find(savedSelected) != nullptr) {
        loaded.selectedId_ = savedSelected;
    } else if (!loaded.computers_.empty()) {
        loaded.selectedId_ = loaded.computers_.front().id;
    }

    *this = std::move(loaded);
    return true;
}

}  // namespace seconddesk::core
