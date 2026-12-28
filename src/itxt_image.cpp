#include "itxt_image.h"
#include <fstream>
#include <limits>

namespace KK {
namespace {

bool isLineBreak(char c) {
    return c == '\r' || c == '\n';
}

int readHexDigit(std::istream& file) {
    for (char c; file.get(c);) {
        if (isLineBreak(c))
            continue;
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        break;
    }
    return -1;
}

bool readByte(std::istream& file, int& value) {
    const int high = readHexDigit(file);
    const int low  = readHexDigit(file);
    if (high < 0 || low < 0)
        return false;
    value = high * 16 + low;
    return true;
}

bool readDimension(std::istream& file, int& value) {
    int high, low;
    if (!readByte(file, high) || !readByte(file, low))
        return false;
    value = high * 256 + low;
    return true;
}

void writeByte(std::ostream& file, int value) {
    constexpr char hex[] = "0123456789ABCDEF";
    file.put(hex[value >> 4]);
    file.put(hex[value & 15]);
}

void writeDimension(std::ostream& file, int value) {
    writeByte(file, value >> 8);
    writeByte(file, value & 255);
}

bool validDimensions(int width, int height) {
    // Image stores its dimensions and computes pixel counts using int.
    return width > 0 && height > 0 && width <= 65535 && height <= 65535
        && width <= std::numeric_limits<int>::max() / height;
}

} // namespace

Image readItxtImage(const std::filesystem::path& filename) {
    std::ifstream file(filename, std::ios::binary);
    int width, height;
    if (!file || !readDimension(file, width) || !readDimension(file, height)
        || !validDimensions(width, height))
        return {};

    // Grow only as actual pixel data is read, so a truncated file with a large
    // declared size cannot cause an enormous up-front allocation.
    std::vector<uint32_t> pixels;
    const int count = width * height;
    for (int i = 0; i < count; ++i) {
        int r, g, b, a;
        if (!readByte(file, r) || !readByte(file, g)
            || !readByte(file, b) || !readByte(file, a))
            return {};
        pixels.push_back(Image::rgba(r, g, b, a));
    }

    // Reject extra bytes, incomplete pixels and any non-CR/LF trailing text.
    for (char c; file.get(c);) {
        if (!isLineBreak(c))
            return {};
    }
    if (file.bad() || !file.eof())
        return {};

    Image image;
    image.setPixels(pixels.data(), width, height);
    return image;
}

bool writeItxtImage(const std::filesystem::path& filename, const Image& image) {
    const int width = image.width(), height = image.height();
    if (!validDimensions(width, height)
        || image.pixels().size() != size_t(width) * height)
        return false;

    std::ofstream file(filename, std::ios::binary);
    if (!file)
        return false;

    writeDimension(file, width);
    writeDimension(file, height);
    file.put('\n');

    for (int y = 0; y < height && file; ++y) {
        for (int x = 0; x < width; ++x) {
            const uint32_t color = image.getPixel(x, y);
            // Big-endian RGBA (RRGGBBAA), independent of native pixel storage.
            writeByte(file, Image::red(color));
            writeByte(file, Image::green(color));
            writeByte(file, Image::blue(color));
            writeByte(file, Image::alpha(color));
        }
        file.put('\n');
    }

    file.close();
    return bool(file);
}

} // namespace KK
