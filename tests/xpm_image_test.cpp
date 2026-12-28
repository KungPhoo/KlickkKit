#include "xpm_image.h"
#include <cassert>
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>

using namespace KK;

namespace {

void checkImage(const Image& actual, const Image& expected) {
    assert(actual.size() == expected.size());
    assert(actual.pixels() == expected.pixels());
}

int paletteSize(const std::vector<std::string>& lines) {
    int width = 0, height = 0, colors = 0, cpp = 0;
    assert(!lines.empty());
    std::istringstream input(lines.front());
    input >> width >> height >> colors >> cpp;
    assert(input && width > 0 && height > 0 && colors > 0 && cpp == 1);
    assert(lines.size() == size_t(1 + colors + height));
    for (int y = 0; y < height; ++y)
        assert(lines[1 + colors + y].size() == size_t(width));
    return colors;
}

void testDecode() {
    std::vector<std::string> lines {
        "3 2 3 2",
        "   c None",
        "a  m black c #f00",
        " b c Light Gray",
        std::string("a ") + " b" + "  ",
        std::string("  ") + "a " + " b"
    };
    auto image = xpmImage(lines);
    assert(image.size() == Vec(3, 2));
    assert(image.getPixel(0, 0) == Image::rgba(255, 0, 0));
    assert(image.getPixel(1, 0) == Image::rgba(211, 211, 211));
    assert(image.getPixel(2, 0) == 0);
    assert(image.getPixel(0, 1) == 0);
    assert(image.getPixel(1, 1) == Image::rgba(255, 0, 0));
    assert(image.getPixel(2, 1) == Image::rgba(211, 211, 211));

    const char* legacy[] = {"2 1 2 1", "  c None", "x c #123456", " x"};
    auto old = xpmImage(legacy);
    assert(old.size() == Vec(2, 1) && old.getPixel(0, 0) == 0);
    assert(old.getPixel(1, 0) == Image::rgba(0x12, 0x34, 0x56));
    assert(xpmImage(nullptr).size() == Vec(16, 16));

    // No implicit 1024-pixel limit, including multi-character codes.
    std::string longRow;
    for (int i = 0; i < 1200; ++i) longRow += "ab";
    auto wide = xpmImage(std::vector<std::string>{"1200 1 1 2", "ab c #ffff00008080", longRow});
    assert(wide.size() == Vec(1200, 1));
    assert(wide.getPixel(1199, 0) == Image::rgba(255, 0, 128));

    // The checked overload cannot read beyond a truncated array.
    for (const auto& invalid : std::vector<std::vector<std::string>>{
             {}, {"0 1 1 1", "a c #fff", "a"}, {"1 2 1 1", "a c #fff", "a"},
             {"2 1 1 1", "a c #fff", "a"}, {"1 1 1 1", "a c #ggg", "a"},
             {"1 1 2 1", "a c red", "a c blue", "a"}, {"1 1 1 1", "a c red", "b"},
             {"2147483647 2 1 1", "a c red", "a"}}) {
        assert(xpmImage(invalid).pixels().empty());
    }
}

void testEncode() {
    auto image = Image::makeUnicolor(0, 4, 2);
    image.setPixel({0, 0}, Image::rgba(18, 52, 86));
    image.setPixel({1, 0}, Image::rgba(170, 187, 204, 127));
    image.setPixel({2, 0}, Image::rgba(170, 187, 204, 128));
    image.setPixel({3, 0}, Image::rgba(170, 187, 204));
    image.setPixel({0, 1}, Image::rgba(255, 255, 255));
    image.setPixel({1, 1}, Image::rgba(0, 0, 0));
    const auto lines = xpmImageLines(image);
    assert(paletteSize(lines) == 5); // four opaque colors, one transparent.
    auto expected = image;
    expected.setPixel({1, 0}, 0);
    expected.setPixel({2, 0}, Image::rgba(170, 187, 204));
    checkImage(xpmImage(lines), expected);

    auto clear = Image::makeUnicolor(0, 3, 2);
    assert(paletteSize(xpmImageLines(clear)) == 1);
    checkImage(xpmImage(xpmImageLines(clear)), clear);
    assert(xpmImageLines(Image{}).empty());

    // Exactly 64 opaque colors must remain lossless.
    auto full = Image::makeUnicolor(0, 64, 1);
    for (int x = 0; x < 64; ++x)
        full.setPixel({x, 0}, Image::rgba(x * 4, 255 - x * 4, x));
    auto fullLines = xpmImageLines(full);
    assert(paletteSize(fullLines) == 64);
    checkImage(xpmImage(fullLines), full);

    // 64 opaque colors plus transparency are reduced to 63 + None.
    auto withAlpha = Image::makeUnicolor(0, 65, 1);
    for (int x = 0; x < 64; ++x)
        withAlpha.setPixel({x, 0}, full.getPixel(x, 0));
    auto reduced = xpmImageLines(withAlpha);
    assert(paletteSize(reduced) == 64);
    auto decoded = xpmImage(reduced);
    assert(decoded.size() == withAlpha.size() && decoded.getPixel(64, 0) == 0);

    auto gradient = Image::makeUnicolor(0, 64, 64);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            gradient.setPixel({x, y}, Image::rgba(x * 4, y * 4, (x + y) * 2, x == 0 ? 0 : 255));
    auto quantized = xpmImageLines(gradient);
    assert(paletteSize(quantized) == 64);
    assert(quantized == xpmImageLines(gradient)); // deterministic palette and indices
    auto roundTrip = xpmImage(quantized);
    assert(roundTrip.size() == gradient.size());
    std::set<uint32_t> used(roundTrip.pixels().begin(), roundTrip.pixels().end());
    assert(used.size() <= 64 && used.size() > 32);
    for (int y = 0; y < gradient.height(); ++y)
        for (int x = 0; x < gradient.width(); ++x)
            assert(Image::alpha(roundTrip.getPixel(x, y)) == (x == 0 ? 0 : 255));
}

struct Scratch {
    std::filesystem::path directory;
    Scratch() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        directory = std::filesystem::temp_directory_path() / ("klickkit-xpm-" + std::to_string(stamp));
        std::filesystem::create_directory(directory);
    }
    ~Scratch() {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }
};

void testFiles() {
    Scratch scratch;
    const auto path = scratch.directory / "image.xpm";
    auto image = Image::makeUnicolor(Image::rgba(1, 2, 3), 5, 3);
    image.setPixel({1, 1}, 0);
    assert(writeXpmImage(path, image));
    std::ifstream saved(path);
    std::string marker;
    std::getline(saved, marker);
    assert(marker == "/* XPM */");
    assert(readXpmImage(path) == xpmImageLines(image));
    checkImage(xpmImage(readXpmImage(path)), image);

    // Simple C/XPM3 reader: comments can contain quotes, and strings
    // can contain whitespace, comment markers, and escaped characters.
    const auto comments = scratch.directory / "comments.xpm";
    {
        std::ofstream file(comments, std::ios::binary);
        file << R"XPM(/* XPM */
/* "not a line"
   still ignored "quotation" */
static const char *test[] = {
"5 1 5 1", // "ignored"
"  c None",
"/ c #ff0000", /* "ignored" */ "* c #00ff00",
"\\ c #0000ff",
"\" c #ffffff",
" /*\\\"" /* actual pixels: space, slash, star, backslash, quote */
};
)XPM";
    }
    auto lines = readXpmImage(comments);
    assert(lines.size() == 7);
    assert(lines.back() == std::string(" /*\\\""));
    auto read = xpmImage(lines);
    assert(read.size() == Vec(5, 1));
    assert(read.getPixel(0, 0) == 0);
    assert(read.getPixel(1, 0) == Image::rgba(255, 0, 0));
    assert(read.getPixel(2, 0) == Image::rgba(0, 255, 0));
    assert(read.getPixel(3, 0) == Image::rgba(0, 0, 255));
    assert(read.getPixel(4, 0) == Image::rgba(255, 255, 255));

    const auto invalid = scratch.directory / "invalid.xpm";
    {
        std::ofstream file(invalid);
        file << "/* \"unclosed comment";
    }
    assert(readXpmImage(invalid).empty());
    {
        std::ofstream file(invalid);
        file << "\"unclosed string";
    }
    assert(readXpmImage(invalid).empty());
    assert(readXpmImage(scratch.directory / "missing.xpm").empty());
    assert(!writeXpmImage(path, Image{}));
    checkImage(xpmImage(readXpmImage(path)), image); // invalid export didn't truncate the file
    assert(!writeXpmImage(scratch.directory / "missing" / "test.xpm", image));
}

} // namespace

int main() {
    testDecode();
    testEncode();
    testFiles();
    std::cout << "XPM image tests passed\n";
}
