#include "xpm_image.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <string_view>
#include <unordered_map>

namespace KK {
namespace {

struct Header {
    int width = 0, height = 0, colors = 0, cpp = 0;

    static std::optional<Header> parse(const std::string& line) {
        Header header;
        std::istringstream input(line);
        if (!(input >> header.width >> header.height >> header.colors >> header.cpp) ||
            header.width <= 0 || header.height <= 0 || header.colors <= 0 || header.cpp <= 0 ||
            header.height > std::numeric_limits<int>::max() / header.width ||
            size_t(header.width) > std::numeric_limits<size_t>::max() / size_t(header.cpp))
            return std::nullopt;
        return header;
    }

    size_t lineCount() const { return 1 + size_t(colors) + size_t(height); }
    size_t rowLength() const { return size_t(width) * size_t(cpp); }
};

std::optional<uint32_t> parseColorName(std::string name) {
    // Normalize the existing small set of X11 color names.
    std::erase_if(name, [](unsigned char ch) { return std::isspace(ch); });
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char ch) { return char(std::tolower(ch)); });
    if (name.empty()) return std::nullopt;
    if (name[0] == '#') {
        // X11 supports one to four hexadecimal digits per RGB component.
        const size_t digits = (name.size() - 1) / 3;
        if (digits < 1 || digits > 4 || name.size() != 1 + digits * 3)
            return std::nullopt;
        std::array<int, 3> rgb{};
        const unsigned maximum = (1u << (4 * digits)) - 1;
        for (size_t channel = 0; channel < rgb.size(); ++channel) {
            unsigned value = 0;
            const char* begin = name.data() + 1 + channel * digits;
            const auto [end, error] = std::from_chars(begin, begin + digits, value, 16);
            if (error != std::errc{} || end != begin + digits) return std::nullopt;
            rgb[channel] = int((value * 255 + maximum / 2) / maximum);
        }
        return Image::rgba(rgb[0], rgb[1], rgb[2]);
    }
    static const std::unordered_map<std::string, uint32_t> names {
        {"none", 0},
        {"white", Image::rgba(255, 255, 255)},
        {"black", Image::rgba(0, 0, 0)},
        {"gray", Image::rgba(190, 190, 190)},
        {"grey", Image::rgba(190, 190, 190)},
        {"lightgray", Image::rgba(211, 211, 211)},
        {"lightgrey", Image::rgba(211, 211, 211)},
        {"darkgray", Image::rgba(169, 169, 169)},
        {"darkgrey", Image::rgba(169, 169, 169)},
        {"navy", Image::rgba(0, 0, 128)},
        {"blue", Image::rgba(0, 0, 255)},
        {"cyan", Image::rgba(0, 255, 255)},
        {"green", Image::rgba(0, 255, 0)},
        {"yellow", Image::rgba(255, 255, 0)},
        {"gold", Image::rgba(255, 215, 0)},
        {"orange", Image::rgba(255, 165, 0)},
        {"red", Image::rgba(255, 0, 0)},
        {"pink", Image::rgba(252, 192, 203)},
        {"purple", Image::rgba(160, 32, 240)},
        {"magenta", Image::rgba(255, 0, 255)}
    };
    auto it = names.find(name);
    if (it != names.end()) return it->second;
    return std::nullopt;
}

bool isPaletteKey(std::string_view word) {
    return word == "s" || word == "m" || word == "g4" || word == "g" || word == "c";
}

std::optional<uint32_t> parsePaletteColor(std::string_view fields) {
    std::istringstream input{std::string(fields)};
    std::vector<std::string> words;
    for (std::string word; input >> word;) words.push_back(std::move(word));
    // Prefer the color display entry; fall back to grayscale or monochrome.
    for (std::string_view key : {"c", "g", "g4", "m"}) {
        auto it = std::find(words.begin(), words.end(), key);
        if (it == words.end()) continue;
        std::string name;
        for (++it; it != words.end() && !isPaletteKey(*it); ++it) {
            if (!name.empty()) name += ' ';
            name += *it;
        }
        return parseColorName(std::move(name));
    }
    return std::nullopt;
}

const std::vector<std::string>& klickKitLogo() {
    // The header declares 16 rows, including the transparent bottom padding.
    static const std::vector<std::string> logo {
        "16 16 6 1",
        "  c None",
        ". c #606060",
        "# c black  ",
        "C c #a9ff9d",
        "Y c #ffff80",
        "W c white",
        "                ",
        " ############## ",
        " #............#.",
        " #.WW..WW..WW.#.",
        " #WWWWWWWWWWWW#.",
        " #............#.",
        " #.CC..CC..YY.#.",
        " #CCCCCCCCYYYY#.",
        " #CCCCCCCCYYYY#.",
        " #CCCCCCCCYYYY#.",
        " #............#.",
        " ##############.",
        "  ..............",
        "                ",
        "                ",
        "                "
    };
    return logo;
}

constexpr std::string_view symbols = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz+_";
static_assert(symbols.size() == 64);

uint32_t xpmColor(uint32_t color) {
    // XPM3 has only fully transparent or fully opaque pixels.
    return Image::alpha(color) < 128 ? 0u : (color | 0xffu);
}

struct Sample {
    uint32_t color;
    size_t count;
};

int channelValue(uint32_t color, int channel) {
    if (channel == 0) return Image::red(color);
    if (channel == 1) return Image::green(color);
    return Image::blue(color);
}

struct Box {
    size_t begin, end;
    size_t count = 0;
    int channel = 0, range = 0;
};

Box measureBox(const std::vector<Sample>& samples, size_t begin, size_t end) {
    Box box{begin, end};
    std::array<int, 3> low{255, 255, 255}, high{0, 0, 0};
    for (size_t i = begin; i < end; ++i) {
        box.count += samples[i].count;
        for (int channel = 0; channel < 3; ++channel) {
            const int value = channelValue(samples[i].color, channel);
            low[channel] = std::min(low[channel], value);
            high[channel] = std::max(high[channel], value);
        }
    }
    for (int channel = 0; channel < 3; ++channel) {
        if (high[channel] - low[channel] > box.range) {
            box.channel = channel;
            box.range = high[channel] - low[channel];
        }
    }
    return box;
}

std::vector<Box> reducePalette(std::vector<Sample>& samples, size_t limit) {
    std::vector<Box> boxes;
    if (samples.size() <= limit) {
        // No quantization needed: keep every original opaque RGB color.
        for (size_t i = 0; i < samples.size(); ++i)
            boxes.push_back(measureBox(samples, i, i + 1));
        return boxes;
    }

    // Weighted median cut: split the box with the greatest channel range
    // at its population median, then average the pixels in each final box.
    boxes.push_back(measureBox(samples, 0, samples.size()));
    while (boxes.size() < limit) {
        auto best = std::max_element(boxes.begin(), boxes.end(), [](const Box& a, const Box& b) {
            if (a.range != b.range) return a.range < b.range;
            return a.count < b.count;
        });
        if (best->end - best->begin < 2) break;
        const Box box = *best;
        std::sort(samples.begin() + box.begin, samples.begin() + box.end,
                  [channel = box.channel](const Sample& a, const Sample& b) {
                      const int ac = channelValue(a.color, channel), bc = channelValue(b.color, channel);
                      return ac != bc ? ac < bc : a.color < b.color;
                  });
        size_t split = box.begin, population = 0;
        while (split + 1 < box.end) {
            population += samples[split++].count;
            if (population >= (box.count + 1) / 2) break;
        }
        *best = measureBox(samples, box.begin, split);
        boxes.push_back(measureBox(samples, split, box.end));
    }
    return boxes;
}

uint32_t averageColor(const std::vector<Sample>& samples, const Box& box) {
    std::array<uint64_t, 3> sum{};
    for (size_t i = box.begin; i < box.end; ++i)
        for (int channel = 0; channel < 3; ++channel)
            sum[channel] += uint64_t(channelValue(samples[i].color, channel)) * samples[i].count;
    auto average = [&](int channel) { return int((sum[channel] + box.count / 2) / box.count); };
    return Image::rgba(average(0), average(1), average(2));
}

std::string colorText(uint32_t color) {
    if (Image::alpha(color) == 0) return "None";
    constexpr char hex[] = "0123456789abcdef";
    std::string text = "#";
    for (int channel = 0; channel < 3; ++channel) {
        const int value = channelValue(color, channel);
        text += hex[value / 16];
        text += hex[value % 16];
    }
    return text;
}

} // namespace

Image xpmImage(const std::vector<std::string>& lines) {
    if (lines.empty()) return {};
    const auto header = Header::parse(lines.front());
    if (!header || lines.size() < header->lineCount()) return {};

    std::unordered_map<std::string_view, uint32_t> palette;
    for (int i = 0; i < header->colors; ++i) {
        const std::string_view line = lines[1 + size_t(i)];
        if (line.size() <= size_t(header->cpp)) return {};
        const auto color = parsePaletteColor(line.substr(header->cpp));
        if (!color || !palette.emplace(line.substr(0, header->cpp), *color).second) return {};
    }

    // Validate row lengths before allocating the pixel buffer.
    const size_t firstRow = 1 + size_t(header->colors);
    for (int y = 0; y < header->height; ++y)
        if (lines[firstRow + y].size() < header->rowLength()) return {};

    std::vector<uint32_t> pixels;
    pixels.reserve(size_t(header->width) * header->height);
    for (int y = 0; y < header->height; ++y) {
        const std::string_view row = lines[firstRow + y];
        for (int x = 0; x < header->width; ++x) {
            const auto found = palette.find(row.substr(size_t(x) * header->cpp, header->cpp));
            if (found == palette.end()) return {};
            pixels.push_back(found->second);
        }
    }
    Image image;
    image.setPixels(pixels.data(), header->width, header->height);
    return image;
}

Image xpmImage(const char* xpmdata[]) {
    if (!xpmdata) return xpmImage(klickKitLogo());
    if (!xpmdata[0]) return {};
    const auto header = Header::parse(xpmdata[0]);
    if (!header) return {};

    // This legacy interface has no array length; the caller must supply
    // all lines declared by the header. Prefer the checked vector overload.
    std::vector<std::string> lines;
    for (size_t i = 0; i < header->lineCount(); ++i) {
        if (!xpmdata[i]) return {};
        lines.emplace_back(xpmdata[i]);
    }
    return xpmImage(lines);
}

std::vector<std::string> xpmImageLines(const Image& image) {
    if (image.width() <= 0 || image.height() <= 0 || image.pixels().empty()) return {};

    bool transparent = false;
    std::unordered_map<uint32_t, size_t> histogram;
    for (auto pixel : image.pixels()) {
        const auto color = xpmColor(pixel);
        if (color == 0) transparent = true;
        else ++histogram[color];
    }
    std::vector<Sample> samples;
    samples.reserve(histogram.size());
    for (const auto& [color, count] : histogram) samples.push_back({color, count});
    // Make the result deterministic, regardless of unordered_map iteration.
    std::sort(samples.begin(), samples.end(), [](const Sample& a, const Sample& b) {
        return a.color < b.color;
    });
    const auto boxes = reducePalette(samples, symbols.size() - size_t(transparent));

    std::vector<std::string> lines;
    lines.reserve(1 + boxes.size() + size_t(transparent) + size_t(image.height()));
    lines.push_back(std::to_string(image.width()) + " " + std::to_string(image.height()) + " " +
                    std::to_string(boxes.size() + size_t(transparent)) + " 1");

    std::unordered_map<uint32_t, char> codes;
    auto addColor = [&](uint32_t color) {
        const char symbol = symbols[lines.size() - 1];
        lines.push_back(std::string(1, symbol) + " c " + colorText(color));
        return symbol;
    };
    if (transparent) codes.emplace(0, addColor(0));
    for (const auto& box : boxes) {
        const char symbol = addColor(averageColor(samples, box));
        for (size_t i = box.begin; i < box.end; ++i)
            codes.emplace(samples[i].color, symbol);
    }

    for (int y = 0; y < image.height(); ++y) {
        std::string row;
        row.reserve(image.width());
        for (int x = 0; x < image.width(); ++x)
            row += codes.at(xpmColor(image.getPixel(x, y)));
        lines.push_back(std::move(row));
    }
    return lines;
}

std::vector<std::string> readXpmImage(const std::filesystem::path& filename) {
    std::ifstream file(filename, std::ios::binary);
    if (!file) return {};
    std::vector<std::string> lines;

    // XPM3 is a C array of quoted strings. Ignore everything else,
    // including comments, without treating comment markers inside a string
    // as comments. Keep leading/trailing spaces in the actual image data.
    for (char ch; file.get(ch);) {
        if (ch == '/' && file.peek() == '/') {
            file.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        } else if (ch == '/' && file.peek() == '*') {
            file.get();
            bool closed = false;
            while (file.get(ch)) {
                if (ch == '*' && file.peek() == '/') {
                    file.get();
                    closed = true;
                    break;
                }
            }
            if (!closed) return {};
        } else if (ch == '"') {
            std::string line;
            bool closed = false;
            while (file.get(ch)) {
                if (ch == '"') {
                    closed = true;
                    break;
                }
                if (ch == '\r' || ch == '\n') return {};
                if (ch == '\\') {
                    // The printable XPM character codes may include a quote
                    // or backslash escaped in the surrounding C string.
                    if (!file.get(ch) || (ch != '\\' && ch != '"' && ch != '\'' && ch != '?'))
                        return {};
                }
                line += ch;
            }
            if (!closed) return {};
            lines.push_back(std::move(line));
        }
    }
    return file.bad() ? std::vector<std::string>{} : lines;
}

bool writeXpmImage(const std::filesystem::path& filename, const Image& image) {
    const auto lines = xpmImageLines(image);
    if (lines.empty()) return false;
    std::ofstream file(filename, std::ios::binary);
    if (!file) return false;

    file << "/* XPM */\nstatic const char *xpm_image[] = {\n";
    for (size_t i = 0; i < lines.size(); ++i)
        file << '"' << lines[i] << '"' << (i + 1 == lines.size() ? "\n" : ",\n");
    file << "};\n";
    file.close();
    return bool(file);
}

} // namespace KK
