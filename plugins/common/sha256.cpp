#include "sha256.h"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace seconddesk {
namespace {

constexpr std::array<std::uint32_t, 64> kRoundConstants = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
    0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
    0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
    0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
    0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
    0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

constexpr std::uint32_t rotateRight(std::uint32_t value, unsigned count) {
    return (value >> count) | (value << (32U - count));
}

int hexDigit(char c) {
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

} // namespace

Sha256::Sha256()
    : state_{0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
             0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U} {}

void Sha256::update(const std::uint8_t* data, std::size_t size) {
    if (finished_) {
        throw std::logic_error("SHA-256 context is already finished");
    }
    if (size != 0 && data == nullptr) {
        throw std::invalid_argument("SHA-256 data is null");
    }
    totalBytes_ += static_cast<std::uint64_t>(size);
    while (size != 0) {
        const std::size_t count = std::min(size, buffer_.size() - buffered_);
        std::copy(data, data + count, buffer_.begin() +
                  static_cast<std::ptrdiff_t>(buffered_));
        buffered_ += count;
        data += count;
        size -= count;
        if (buffered_ == buffer_.size()) {
            transform(buffer_.data());
            buffered_ = 0;
        }
    }
}

void Sha256::update(const std::vector<std::uint8_t>& data) {
    update(data.data(), data.size());
}

Sha256Digest Sha256::finish() {
    if (finished_) {
        throw std::logic_error("SHA-256 context is already finished");
    }
    const std::uint64_t totalBits = totalBytes_ * 8U;
    buffer_[buffered_++] = 0x80U;
    if (buffered_ > 56) {
        std::fill(buffer_.begin() + static_cast<std::ptrdiff_t>(buffered_),
                  buffer_.end(), std::uint8_t{0});
        transform(buffer_.data());
        buffered_ = 0;
    }
    std::fill(buffer_.begin() + static_cast<std::ptrdiff_t>(buffered_),
              buffer_.begin() + 56, std::uint8_t{0});
    for (unsigned i = 0; i < 8; ++i) {
        buffer_[56 + i] = static_cast<std::uint8_t>(totalBits >> (56U - 8U * i));
    }
    transform(buffer_.data());
    finished_ = true;

    Sha256Digest digest{};
    for (std::size_t i = 0; i < state_.size(); ++i) {
        digest[i * 4] = static_cast<std::uint8_t>(state_[i] >> 24U);
        digest[i * 4 + 1] = static_cast<std::uint8_t>(state_[i] >> 16U);
        digest[i * 4 + 2] = static_cast<std::uint8_t>(state_[i] >> 8U);
        digest[i * 4 + 3] = static_cast<std::uint8_t>(state_[i]);
    }
    return digest;
}

void Sha256::transform(const std::uint8_t* block) {
    std::array<std::uint32_t, 64> words{};
    for (std::size_t i = 0; i < 16; ++i) {
        words[i] = (static_cast<std::uint32_t>(block[i * 4]) << 24U) |
                   (static_cast<std::uint32_t>(block[i * 4 + 1]) << 16U) |
                   (static_cast<std::uint32_t>(block[i * 4 + 2]) << 8U) |
                   static_cast<std::uint32_t>(block[i * 4 + 3]);
    }
    for (std::size_t i = 16; i < words.size(); ++i) {
        const std::uint32_t s0 = rotateRight(words[i - 15], 7) ^
                                 rotateRight(words[i - 15], 18) ^
                                 (words[i - 15] >> 3U);
        const std::uint32_t s1 = rotateRight(words[i - 2], 17) ^
                                 rotateRight(words[i - 2], 19) ^
                                 (words[i - 2] >> 10U);
        words[i] = words[i - 16] + s0 + words[i - 7] + s1;
    }

    std::uint32_t a = state_[0];
    std::uint32_t b = state_[1];
    std::uint32_t c = state_[2];
    std::uint32_t d = state_[3];
    std::uint32_t e = state_[4];
    std::uint32_t f = state_[5];
    std::uint32_t g = state_[6];
    std::uint32_t h = state_[7];
    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::uint32_t sum1 = rotateRight(e, 6) ^ rotateRight(e, 11) ^
                                   rotateRight(e, 25);
        const std::uint32_t choose = (e & f) ^ ((~e) & g);
        const std::uint32_t temp1 = h + sum1 + choose + kRoundConstants[i] +
                                    words[i];
        const std::uint32_t sum0 = rotateRight(a, 2) ^ rotateRight(a, 13) ^
                                   rotateRight(a, 22);
        const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t temp2 = sum0 + majority;
        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }
    state_[0] += a;
    state_[1] += b;
    state_[2] += c;
    state_[3] += d;
    state_[4] += e;
    state_[5] += f;
    state_[6] += g;
    state_[7] += h;
}

Sha256Digest sha256(const std::uint8_t* data, std::size_t size) {
    Sha256 hash;
    hash.update(data, size);
    return hash.finish();
}

Sha256Digest sha256(const std::vector<std::uint8_t>& data) {
    return sha256(data.data(), data.size());
}

std::string digestHex(const Sha256Digest& digest) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (const std::uint8_t byte : digest) {
        out << std::setw(2) << static_cast<unsigned>(byte);
    }
    return out.str();
}

std::string sha256Hex(const std::uint8_t* data, std::size_t size) {
    return digestHex(sha256(data, size));
}

std::string sha256Hex(const std::vector<std::uint8_t>& data) {
    return sha256Hex(data.data(), data.size());
}

bool sha256File(const std::string& path, Sha256Digest& digest, std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "Cannot open the installer: " + path;
        return false;
    }
    Sha256 hash;
    std::array<char, 64 * 1024> buffer{};
    while (input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize count = input.gcount();
        if (count > 0) {
            hash.update(reinterpret_cast<const std::uint8_t*>(buffer.data()),
                        static_cast<std::size_t>(count));
        }
    }
    if (!input.eof()) {
        error = "Cannot read the complete installer: " + path;
        return false;
    }
    digest = hash.finish();
    error.clear();
    return true;
}

bool constantTimeEqual(const std::uint8_t* left, const std::uint8_t* right,
                       std::size_t size) {
    if (size != 0 && (left == nullptr || right == nullptr)) {
        return false;
    }
    std::uint8_t difference = 0;
    for (std::size_t i = 0; i < size; ++i) {
        difference = static_cast<std::uint8_t>(difference | (left[i] ^ right[i]));
    }
    return difference == 0;
}

bool constantTimeEqual(const std::string& left, const std::string& right) {
    const std::size_t size = std::max(left.size(), right.size());
    std::size_t difference = left.size() ^ right.size();
    for (std::size_t i = 0; i < size; ++i) {
        const unsigned char a = i < left.size()
            ? static_cast<unsigned char>(left[i]) : 0U;
        const unsigned char b = i < right.size()
            ? static_cast<unsigned char>(right[i]) : 0U;
        difference |= static_cast<std::size_t>(a ^ b);
    }
    return difference == 0;
}

bool parseSha256Hex(const std::string& text, Sha256Digest& digest) {
    if (text.size() != digest.size() * 2) {
        return false;
    }
    for (std::size_t i = 0; i < digest.size(); ++i) {
        const int high = hexDigit(text[i * 2]);
        const int low = hexDigit(text[i * 2 + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        digest[i] = static_cast<std::uint8_t>((high << 4) | low);
    }
    return true;
}

} // namespace seconddesk
