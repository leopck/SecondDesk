#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <string>
#include <vector>

namespace seconddesk {

using Sha256Digest = std::array<std::uint8_t, 32>;

class Sha256 {
public:
    Sha256();
    void update(const std::uint8_t* data, std::size_t size);
    void update(const std::vector<std::uint8_t>& data);
    Sha256Digest finish();

private:
    void transform(const std::uint8_t* block);

    std::array<std::uint32_t, 8> state_{};
    std::array<std::uint8_t, 64> buffer_{};
    std::size_t buffered_ = 0;
    std::uint64_t totalBytes_ = 0;
    bool finished_ = false;
};

Sha256Digest sha256(const std::uint8_t* data, std::size_t size);
Sha256Digest sha256(const std::vector<std::uint8_t>& data);
std::string sha256Hex(const std::uint8_t* data, std::size_t size);
std::string sha256Hex(const std::vector<std::uint8_t>& data);
bool sha256File(const std::string& path, Sha256Digest& digest, std::string& error);
std::string digestHex(const Sha256Digest& digest);
bool constantTimeEqual(const std::uint8_t* left, const std::uint8_t* right,
                       std::size_t size);
bool constantTimeEqual(const std::string& left, const std::string& right);
bool parseSha256Hex(const std::string& text, Sha256Digest& digest);

} // namespace seconddesk
