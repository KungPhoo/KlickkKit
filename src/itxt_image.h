#pragma once

#include "image.h"
#include <filesystem>

namespace KK {

// ITXT: uint16 big-endian width and height, then row-major RRGGBBAA pixels.
// Each byte is two uppercase hexadecimal characters. CR and LF are ignored.
// Returns an empty Image on invalid or unreadable input.
Image readItxtImage(const std::filesystem::path& filename);

// Writes the header and each pixel row on separate LF-terminated lines.
// Returns false on I/O errors or dimensions unsupported by the format/Image.
bool writeItxtImage(const std::filesystem::path& filename, const Image& image);

} // namespace KK
