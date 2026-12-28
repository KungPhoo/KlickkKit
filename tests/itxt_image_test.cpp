#include "itxt_image.h"
#include <cassert>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace KK;

namespace {

struct Scratch {
    std::filesystem::path directory;
    Scratch() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory = std::filesystem::temp_directory_path() / ("klickkit-itxt-" + std::to_string(stamp));
        std::filesystem::create_directory(directory);
    }
    ~Scratch() {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }
};

std::string readText(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
}

void writeText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary);
    file << text;
    file.close();
    assert(file);
}

void checkImage(const Image& actual, const Image& expected) {
    assert(actual.size() == expected.size());
    assert(actual.pixels() == expected.pixels());
}

void testRoundTrip(const std::filesystem::path& path) {
    auto image = Image::makeUnicolor(0, 2, 2);
    image.setPixel({0, 0}, Image::rgba(255, 0, 0));
    image.setPixel({1, 0}, Image::rgba(0, 255, 0, 128));
    image.setPixel({0, 1}, Image::rgba(0, 0, 255, 1));
    image.setPixel({1, 1}, Image::rgba(18, 52, 86, 0));
    assert(writeItxtImage(path, image));
    assert(readText(path) == "00020002\nFF0000FF00FF0080\n0000FF0112345600\n");
    checkImage(readItxtImage(path), image);

    // Every possible channel value, and non-trivial high dimension bytes.
    auto wide = Image::makeUnicolor(0, 258, 3);
    for (int y = 0; y < wide.height(); ++y)
        for (int x = 0; x < wide.width(); ++x)
            wide.setPixel({x, y}, Image::rgba(x % 256, (x + 101 * y) % 256, 255 - x % 256, (x + y) % 256));
    assert(writeItxtImage(path, wide));
    assert(readText(path).starts_with("01020003\n"));
    checkImage(readItxtImage(path), wide);
    // This old little-endian header has the wrong pixel count when read as big-endian.
    writeText(path, "02010300" + readText(path).substr(8));
    assert(readItxtImage(path).pixels().empty());

    auto tall = Image::makeUnicolor(Image::rgba(1, 2, 3, 4), 1, 513);
    assert(writeItxtImage(path, tall));
    assert(readText(path).starts_with("00010201\n"));
    checkImage(readItxtImage(path), tall);

    auto maximumWidth = Image::makeUnicolor(Image::rgba(10, 11, 12, 13), 65535, 1);
    assert(writeItxtImage(path, maximumWidth));
    assert(readText(path).starts_with("FFFF0001\n"));
    checkImage(readItxtImage(path), maximumWidth);
}

void testFormatting(const std::filesystem::path& path) {
    auto image = Image::makeUnicolor(Image::rgba(0x12, 0x34, 0xAB, 0xCD), 1, 1);
    const std::string compact = "000100011234ABCD";
    writeText(path, compact);
    checkImage(readItxtImage(path), image);

    // CR/LF allowed even between each pair of hex digits.
    std::string wrapped = "\r\n";
    for (size_t i = 0; i < compact.size(); ++i) {
        wrapped += compact[i];
        wrapped += i % 3 == 0 ? "\r\n" : i % 3 == 1 ? "\r" : "\n";
    }
    writeText(path, wrapped);
    checkImage(readItxtImage(path), image);
}

void testInvalid(const std::filesystem::path& path) {
    for (const std::string& text : std::vector<std::string>{
             "", "\r\n", "0001000", "00000001", "00010000",
             "00010001", "000100011234ABC", "000100011234ABCD0",
             "000100011234ABCD00", "000100011234AbCD",
             "000100011234GB CD", "0001 00011234ABCD",
             "000100011234ABCD ", "000100011234ABCD\n# comment",
             "FFFF0001", "FFFFFFFF", "7FFF7FFF", "010001001234ABCD"}) {
        writeText(path, text);
        assert(readItxtImage(path).pixels().empty());
    }

    auto image = Image::makeUnicolor(Image::rgba(1, 2, 3, 4), 1, 1);
    assert(writeItxtImage(path, image));
    const auto original = readText(path);
    assert(!writeItxtImage(path, Image{}));
    assert(!writeItxtImage(path, Image::makeUnicolor(0, 65536, 1)));
    assert(!writeItxtImage(path, Image::makeUnicolor(0, 1, 65536)));
    assert(readText(path) == original);
    assert(readItxtImage(path.parent_path() / "missing.itxt").pixels().empty());
    assert(!writeItxtImage(path.parent_path() / "missing" / "test.itxt", image));
}

} // namespace

int main() {
    Scratch scratch;
    const auto path = scratch.directory / "image.itxt";
    testRoundTrip(path);
    testFormatting(path);
    testInvalid(path);
    std::cout << "ITXT image tests passed\n";
}
