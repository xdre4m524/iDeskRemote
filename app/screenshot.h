// Saves a captured frame as a PNG file.
#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace idesk {

// `pixels` is tightly packed BGRA8, top row first. Returns false on failure.
bool save_png(const std::wstring& path, std::uint32_t width, std::uint32_t height,
              std::span<const std::uint8_t> pixels);

// "<Pictures>\iDeskRemote", created if missing. Empty on failure.
[[nodiscard]] std::wstring screenshot_directory();

} // namespace idesk
