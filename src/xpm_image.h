#pragma once

#include "image.h"
#include <filesystem>
#include <string>
#include <vector>

namespace KK {

// Decode XPM3 image lines (header, palette and pixel rows, without quotes).
// The pointer overload requires the number of lines declared in its header;
// nullptr selects the built-in KlickKit logo. Invalid data gives an empty Image.
Image xpmImage(const char* xpmdata[]);
Image xpmImage(const std::vector<std::string>& xpmdata);

// Encode at most 64 colors with one character per pixel. XPM has binary
// transparency: alpha < 128 becomes None, otherwise the pixel is opaque.
// An empty image gives an empty vector.
std::vector<std::string> xpmImageLines(const Image& image);

// Read quoted XPM3 strings, skipping C/C++ comments. This extracts the lines
// without decoding the image. An unreadable/malformed file gives an empty vector.
std::vector<std::string> readXpmImage(const std::filesystem::path& filename);

// Write a C-compatible XPM3 array. Returns false for an empty image or IO error.
bool writeXpmImage(const std::filesystem::path& filename, const Image& image);

} // namespace KK
