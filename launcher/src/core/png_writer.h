#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace seconddesk::core {

// Encodes top-down 24-bit RGB pixels (width * height * 3 bytes) as a valid
// PNG byte stream with zero external dependencies.
bool encodeRgbPng(std::uint32_t width,
                  std::uint32_t height,
                  const std::uint8_t* rgbPixels,
                  std::size_t rgbByteCount,
                  std::vector<std::uint8_t>& outPng);

}  // namespace seconddesk::core
