#include "core/png_writer.h"

#include <algorithm>
#include <array>

namespace seconddesk::core {
namespace {

void appendBe32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
}

void appendLe16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

std::uint32_t crc32Bytes(const std::uint8_t* data, std::size_t size) {
    static const std::array<std::uint32_t, 256> kTable = [] {
        std::array<std::uint32_t, 256> table{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int bit = 0; bit < 8; ++bit) {
                c = (c & 1U) != 0 ? (0xEDB88320U ^ (c >> 1U)) : (c >> 1U);
            }
            table[i] = c;
        }
        return table;
    }();
    std::uint32_t crc = 0xFFFFFFFFU;
    for (std::size_t i = 0; i < size; ++i) {
        crc = kTable[(crc ^ data[i]) & 0xFFU] ^ (crc >> 8U);
    }
    return crc ^ 0xFFFFFFFFU;
}

std::uint32_t adler32Bytes(const std::uint8_t* data, std::size_t size) {
    constexpr std::uint32_t kMod = 65521U;
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (std::size_t i = 0; i < size; ++i) {
        a = (a + data[i]) % kMod;
        b = (b + a) % kMod;
    }
    return (b << 16U) | a;
}

void appendChunk(std::vector<std::uint8_t>& out,
                 const char type[4],
                 const std::uint8_t* payload,
                 std::size_t payloadSize) {
    appendBe32(out, static_cast<std::uint32_t>(payloadSize));
    const std::size_t crcStart = out.size();
    out.insert(out.end(), reinterpret_cast<const std::uint8_t*>(type),
               reinterpret_cast<const std::uint8_t*>(type) + 4);
    if (payloadSize > 0 && payload != nullptr) {
        out.insert(out.end(), payload, payload + payloadSize);
    }
    const std::uint32_t crc = crc32Bytes(out.data() + crcStart, out.size() - crcStart);
    appendBe32(out, crc);
}

}  // namespace

bool encodeRgbPng(std::uint32_t width,
                  std::uint32_t height,
                  const std::uint8_t* rgbPixels,
                  std::size_t rgbByteCount,
                  std::vector<std::uint8_t>& outPng) {
    outPng.clear();
    if (width == 0 || height == 0 || rgbPixels == nullptr) {
        return false;
    }
    const std::uint64_t expectedPixels =
        static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height) * 3ULL;
    if (expectedPixels != rgbByteCount || expectedPixels > 256ULL * 1024ULL * 1024ULL) {
        return false;
    }

    const std::size_t rowBytes = static_cast<std::size_t>(width) * 3U;
    const std::size_t rawSize = static_cast<std::size_t>(height) * (1U + rowBytes);
    std::vector<std::uint8_t> raw;
    raw.reserve(rawSize);
    for (std::uint32_t y = 0; y < height; ++y) {
        raw.push_back(0);  // Filter type 0 (None).
        const std::uint8_t* row = rgbPixels + static_cast<std::size_t>(y) * rowBytes;
        raw.insert(raw.end(), row, row + rowBytes);
    }

    // Wrap raw scanlines in a valid zlib stream using uncompressed DEFLATE blocks.
    std::vector<std::uint8_t> zlib;
    zlib.reserve(raw.size() + (raw.size() / 65535U + 2U) * 5U + 6U);
    zlib.push_back(0x78U);  // CMF: deflate, 32 KiB window
    zlib.push_back(0x01U);  // FLG: FCHECK makes (CMF*256+FLG)%31 == 0
    std::size_t offset = 0;
    while (offset < raw.size()) {
        const std::size_t remaining = raw.size() - offset;
        const std::uint16_t chunk = static_cast<std::uint16_t>(std::min<std::size_t>(remaining, 65535U));
        const bool finalBlock = (offset + chunk) == raw.size();
        zlib.push_back(finalBlock ? 0x01U : 0x00U);  // BFINAL + BTYPE=00 (stored)
        appendLe16(zlib, chunk);
        appendLe16(zlib, static_cast<std::uint16_t>(~chunk));
        zlib.insert(zlib.end(), raw.data() + offset, raw.data() + offset + chunk);
        offset += chunk;
    }
    appendBe32(zlib, adler32Bytes(raw.data(), raw.size()));

    static constexpr std::uint8_t kSignature[8] = {0x89U, 'P', 'N', 'G', 0x0DU, 0x0AU, 0x1AU, 0x0AU};
    outPng.reserve(8 + 25 + 12 + zlib.size() + 12);
    outPng.insert(outPng.end(), kSignature, kSignature + 8);

    std::vector<std::uint8_t> ihdr;
    ihdr.reserve(13);
    appendBe32(ihdr, width);
    appendBe32(ihdr, height);
    ihdr.push_back(8);  // bit depth
    ihdr.push_back(2);  // color type: truecolor RGB
    ihdr.push_back(0);  // compression
    ihdr.push_back(0);  // filter
    ihdr.push_back(0);  // interlace
    appendChunk(outPng, "IHDR", ihdr.data(), ihdr.size());
    appendChunk(outPng, "IDAT", zlib.data(), zlib.size());
    appendChunk(outPng, "IEND", nullptr, 0);
    return true;
}

}  // namespace seconddesk::core
