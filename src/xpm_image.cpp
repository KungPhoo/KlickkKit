#include "xpm_image.h"
#include <string>
#include <vector>
#include <sstream>
#include <iostream>
#include <unordered_map>
#include <algorithm>
#include <cctype>

class XpmImage {
private:
    const char** data                = nullptr;
    static const size_t maxImageSize = 1024;
    std::unordered_map<uint32_t, uint32_t> colors; // [hash] = 0xBBGGRRAA


    struct Header {
        int width = 0, height = 0, colors = 0, chars_per_pixel = 1;
        void parse(const std::string& str) {
            *this = {};
            std::istringstream iss(str);
            iss >> width >> height >> colors >> chars_per_pixel;
        }

        bool isValid() const {
            if (width <= 0 || width >= maxImageSize
                || height <= 0 || height >= maxImageSize
                || colors > 256
                || chars_per_pixel < 1 || chars_per_pixel > 2) {
                return false;
            }
            return true;
        }
    };
    Header header {};

    static const char* safeString(const char* s) {
        if (s == nullptr) {
            return "";
        }

        const size_t maxLen = maxImageSize * 4 + 2;
        size_t n            = 0;
        while (n < maxLen && s[n] != '\0') {
            ++n;
        }
        if (n >= maxLen) {
            s = "";
        }
        return s;
    }
    const char* pixelsAt(const char* row, size_t x) const {
        // forward to this characters, but don't exceed the end of the string
        x *= header.chars_per_pixel;
        while (x > 0 && x < maxImageSize) {
            --x;
            if (*row != '\0') {
                ++row;
            }
        }
        return row;
    }

    uint32_t colorHash(const char* pc) {
        if (pc == nullptr || *pc == '\0') {
            return uint32_t(-1);
        }
        uint32_t i = *pc;
        if (header.chars_per_pixel > 1 && pc[1] != '\0') {
            i += (pc[1] << 8);
        }
        return i;
    }



    bool strIcmpEquals(const std::string& a, const std::string& b) {
        if (a.length() != b.length()) {
            return false;
        }
        if (a.empty() || b.empty()) {
            return a.empty() && b.empty();
        }
        struct IsNoCaseEqual {
            bool operator()(int c1, int c2) const {
                return std::toupper(c1) == std::toupper(c2);
            }
        };
        return std::equal(a.begin(), a.end(), b.begin(), IsNoCaseEqual());
    }


    uint32_t parseColorName(const std::string& name) {
        uint32_t r = 0, g = 0, b = 0, a = 0, i = 0;
        if (name.starts_with('#')) {
            char* end = nullptr;
            i         = uint32_t(strtol(name.c_str() + 1, &end, 16));
            i |= 0xff000000; // full alpha
        } else {
            static std::unordered_map<std::string, uint32_t> x11names = {
                // 0xAARRGGBB
                {   "none", 0x00000000 },
                {  "white", 0xffffffff },
                {  "black", 0xff000000 },
                {   "gray", 0xffbebebe },
                {   "navy", 0xff000080 },
                {   "blue", 0xff0000ff },
                {   "cyan", 0xff00ffff },
                {  "green", 0xff00ff00 },
                { "yellow", 0xffffff00 },
                {   "gold", 0xffffd700 },
                { "orange", 0xffffa500 },
                {    "red", 0xffff0000 },
                {   "pink", 0xfffcc0cb },
                { "purple", 0xffa020f0 }
                // https://en.wikipedia.org/wiki/X11_color_names
            };
            for (auto pair : x11names) {
                if (strIcmpEquals(name, pair.first)) {
                    i = pair.second;
                    break;
                }
            }
        }
        a = (i & 0xff000000) >> 24;
        r = (i & 0xff0000) >> 16;
        g = (i & 0x00ff00) >> 8;
        b = i & 0x0000ff;
        return KK::Image::rgba(int(r), int(g), int(b), int(a));
    }


    bool parseColors() {
        colors.clear();

        for (int i = 1; i <= header.colors; ++i) {
            std::istringstream iss(safeString(data[i]));
            std::string code, type, color;
            iss >> code >> type >> color;
            if (color.empty()) { // skipped the space character
                color = type;
                type  = code;
                code  = " ";
            }

            if (type == "c") {
                uint32_t hash = colorHash(code.c_str());
                colors[hash]  = parseColorName(color);
            } else {
                return false;
            }
        }
        return true;
    }

    std::vector<uint32_t> parsePixels() {
        std::vector<uint32_t> pixels(header.width * header.height);

        for (size_t y = 0; y < header.height; ++y) {
            const char* row = safeString(data[1 + header.colors + y]);
            for (size_t x = 0; x < header.width; ++x) {
                uint32_t paletteHash = colorHash(pixelsAt(row, x));
                uint32_t bgra        = 0;
                auto mapped          = colors.find(paletteHash);
                if (mapped != colors.end()) {
                    bgra = mapped->second;
                }
                pixels.at(x + y * header.width) = bgra;
            }
        }
        return pixels;
    }

public:
    KK::Image parse(const char* xpmdata[]) {
        data = xpmdata;
        colors.clear();
        if (data == nullptr) {
            return {};
        }
        header.parse(safeString(data[0]));

        if (!header.isValid() || !parseColors()) {
            return {};
        }



        KK::Image img {};
        auto pixels = parsePixels();
        if (pixels.size() == header.width * header.height) {
            img.setPixels(&pixels[0], header.width, header.height);
        }
        return img;
    }
};

KK::Image KK::xpmImage(const char* xpmdata[]) {

    static const char* klickKitLogo[] = {
        // header
        "16 16 6 1", // width  height  number_of_colors  characters_per_pixel
        // color palette
        "  c None",
        ". c #606060",
        "# c black  ",
        "C c #a9ff9d",
        "Y c #ffff80",
        "W c white",
        // pixel data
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
        "                "
    };

    XpmImage img {};
    if (xpmdata == nullptr) {
        xpmdata = klickKitLogo;
    }
    return img.parse(xpmdata);
}
