#include "image.h"
#include <unordered_map>

void KK::Image::clear() {
    m_pixels.clear();
    m_width = 0;
}

void KK::Image::setPixels(uint32_t* dataBGRA, int width, int height) {
    m_width = width;
    m_pixels.resize(width * height);
    for (size_t y = 0; y < height; ++y) {
        for (size_t x = 0; x < width; ++x) {
            size_t index    = x + y * width;
            m_pixels[index] = dataBGRA[index];
        }
    }
}

uint32_t KK::Image::getPixel(int x, int y) const {
    if (x < 0 || y < 0 || x >= m_width || y >= height()) {
        return 0x00000000;
    }
    return m_pixels[x + y * m_width];
}

KK::Image KK::Image::scaled(int newWidth, int newHeight) const {
    std::vector<uint32_t> px(newWidth * newHeight);
    int h = height();
    for (int y = 0; y < newHeight; ++y) {
        for (int x = 0; x < newWidth; ++x) {
            px[x + y * newWidth] = getPixel((x * m_width) / newWidth, (y * h) / newHeight);
        }
    }
    Image img {};
    if (newWidth > 0 && newHeight > 0) {
        img.setPixels(&px[0], newWidth, newHeight);
    }
    return img;
}

KK::Image& KK::Image::fillRect(Rect r, uint32_t color) {
    for (int y = r.top(); y <= r.bottom(); ++y) {
        for (int x = r.left(); x <= r.right(); ++x) {
            setPixel(Vec { x, y }, color);
        }
    }
    return *this;
}

KK::Image& KK::Image::print(Vec pos, const std::string& text, uint32_t color, uint32_t background) {
    static std::unordered_map<char32_t, uint64_t> chars = {
        { 0x00021, 0x0808080800000800 }, // EXCLAMATION MARK
        { 0x00022, 0x2424240000000000 }, // QUOTATION MARK
        { 0x00023, 0x24247e247e242400 }, // NUMBER SIGN
        { 0x00024, 0x081e281c0a3c0800 }, // DOLLAR SIGN
        { 0x00025, 0x0062640810264600 }, // PERCENT SIGN
        { 0x00026, 0x304848304a443a00 }, // AMPERSAND
        { 0x00027, 0x0808080000000000 }, // APOSTROPHE
        { 0x00028, 0x0408101010080400 }, // LEFT PARENTHESIS
        { 0x00029, 0x2010080808102000 }, // RIGHT PARENTHESIS
        { 0x0002A, 0x082a1c3e1c2a0800 }, // ASTERISK
        { 0x0002B, 0x0008083e08080000 }, // PLUS SIGN
        { 0x0002C, 0x0000000000101020 }, // COMMA
        { 0x0002D, 0x0000007e00000000 }, // HYPHEN-MINUS
        { 0x0002E, 0x0000000000181800 }, // FULL STOP
        { 0x0002F, 0x0002040810204000 }, // SOLIDUS
        { 0x00030, 0x3c42465a62423c00 }, // DIGIT ZERO
        { 0x00031, 0x0818280808083e00 }, // DIGIT ONE
        { 0x00032, 0x3c42020c30407e00 }, // DIGIT TWO
        { 0x00033, 0x3c42021c02423c00 }, // DIGIT THREE
        { 0x00034, 0x040c14247e040400 }, // DIGIT FOUR
        { 0x00035, 0x7e407c0202423c00 }, // DIGIT FIVE
        { 0x00036, 0x1c20407c42423c00 }, // DIGIT SIX
        { 0x00037, 0x7e02040810101000 }, // DIGIT SEVEN
        { 0x00038, 0x3c42423c42423c00 }, // DIGIT EIGHT
        { 0x00039, 0x3c42423e02043800 }, // DIGIT NINE
        { 0x0003A, 0x0000080000080000 }, // COLON
        { 0x0003B, 0x0000080000080810 }, // SEMICOLON
        { 0x0003C, 0x0e18306030180e00 }, // LESS-THAN SIGN
        { 0x0003D, 0x00007e007e000000 }, // EQUALS SIGN
        { 0x0003E, 0x70180c060c187000 }, // GREATER-THAN SIGN
        { 0x0003F, 0x3c42020c10001000 }, // QUESTION MARK
        { 0x00040, 0x1c224a564c201e00 }, // COMMERCIAL AT
        { 0x00041, 0x1824427e42424200 }, // LATIN CAPITAL LETTER A
        { 0x00042, 0x7c22223c22227c00 }, // LATIN CAPITAL LETTER B
        { 0x00043, 0x1c22404040221c00 }, // LATIN CAPITAL LETTER C
        { 0x00044, 0x7824222222247800 }, // LATIN CAPITAL LETTER D
        { 0x00045, 0x7e40407840407e00 }, // LATIN CAPITAL LETTER E
        { 0x00046, 0x7e40407840404000 }, // LATIN CAPITAL LETTER F
        { 0x00047, 0x1c22404e42221c00 }, // LATIN CAPITAL LETTER G
        { 0x00048, 0x4242427e42424200 }, // LATIN CAPITAL LETTER H
        { 0x00049, 0x1c08080808081c00 }, // LATIN CAPITAL LETTER I
        { 0x0004A, 0x0e04040404443800 }, // LATIN CAPITAL LETTER J
        { 0x0004B, 0x4244487048444200 }, // LATIN CAPITAL LETTER K
        { 0x0004C, 0x4040404040407e00 }, // LATIN CAPITAL LETTER L
        { 0x0004D, 0x42665a5a42424200 }, // LATIN CAPITAL LETTER M
        { 0x0004E, 0x4262524a46424200 }, // LATIN CAPITAL LETTER N
        { 0x0004F, 0x1824424242241800 }, // LATIN CAPITAL LETTER O
        { 0x00050, 0x7c42427c40404000 }, // LATIN CAPITAL LETTER P
        { 0x00051, 0x182442424a241a00 }, // LATIN CAPITAL LETTER Q
        { 0x00052, 0x7c42427c48444200 }, // LATIN CAPITAL LETTER R
        { 0x00053, 0x3c42403c02423c00 }, // LATIN CAPITAL LETTER S
        { 0x00054, 0x3e08080808080800 }, // LATIN CAPITAL LETTER T
        { 0x00055, 0x4242424242423c00 }, // LATIN CAPITAL LETTER U
        { 0x00056, 0x4242422424181800 }, // LATIN CAPITAL LETTER V
        { 0x00057, 0x4242425a5a664200 }, // LATIN CAPITAL LETTER W
        { 0x00058, 0x4242241824424200 }, // LATIN CAPITAL LETTER X
        { 0x00059, 0x2222221c08080800 }, // LATIN CAPITAL LETTER Y
        { 0x0005A, 0x7e02041820407e00 }, // LATIN CAPITAL LETTER Z
        { 0x0005B, 0x3c30303030303c00 }, // LEFT SQUARE BRACKET
        { 0x0005C, 0x00c06030180c0600 }, // REVERSE SOLIDUS
        { 0x0005D, 0x3c0c0c0c0c0c3c00 }, // RIGHT SQUARE BRACKET
        { 0x0005E, 0x081c362200000000 }, // CIRCUMFLEX ACCENT
        { 0x0005F, 0x000000000000ff00 }, // LOW LINE
        { 0x00060, 0x2010080000000000 }, // GRAVE ACCENT
        { 0x00061, 0x000038043c443a00 }, // LATIN SMALL LETTER A
        { 0x00062, 0x40405c6242625c00 }, // LATIN SMALL LETTER B
        { 0x00063, 0x00003c4240423c00 }, // LATIN SMALL LETTER C
        { 0x00064, 0x02023a4642463a00 }, // LATIN SMALL LETTER D
        { 0x00065, 0x00003c427e403c00 }, // LATIN SMALL LETTER E
        { 0x00066, 0x0c12107c10101000 }, // LATIN SMALL LETTER F
        { 0x00067, 0x00003a46463a023c }, // LATIN SMALL LETTER G
        { 0x00068, 0x40405c6242424200 }, // LATIN SMALL LETTER H
        { 0x00069, 0x0800180808081c00 }, // LATIN SMALL LETTER I
        { 0x0006A, 0x04000c0404044438 }, // LATIN SMALL LETTER J
        { 0x0006B, 0x4040444850684400 }, // LATIN SMALL LETTER K
        { 0x0006C, 0x3010101010103800 }, // LATIN SMALL LETTER L
        { 0x0006D, 0x00007e4949494900 }, // LATIN SMALL LETTER M
        { 0x0006E, 0x00005c6242424200 }, // LATIN SMALL LETTER N
        { 0x0006F, 0x00003c4242423c00 }, // LATIN SMALL LETTER O
        { 0x00070, 0x00005c62625c4040 }, // LATIN SMALL LETTER P
        { 0x00071, 0x00003a46463a0202 }, // LATIN SMALL LETTER Q
        { 0x00072, 0x00005c6240404000 }, // LATIN SMALL LETTER R
        { 0x00073, 0x00003e403c027c00 }, // LATIN SMALL LETTER S
        { 0x00074, 0x10107e1010120c00 }, // LATIN SMALL LETTER T
        { 0x00075, 0x0000424242463a00 }, // LATIN SMALL LETTER U
        { 0x00076, 0x0000424242241800 }, // LATIN SMALL LETTER V
        { 0x00077, 0x0000414949493600 }, // LATIN SMALL LETTER W
        { 0x00078, 0x0000422418244200 }, // LATIN SMALL LETTER X
        { 0x00079, 0x00004242463a027c }, // LATIN SMALL LETTER Y
        { 0x0007A, 0x00007e0418207e00 }, // LATIN SMALL LETTER Z
        { 0x0007B, 0x1e10106010101e00 }, // LEFT CURLY BRACKET
        { 0x0007C, 0x1010101010101000 }, // VERTICAL LINE
        { 0x0007D, 0x7808080608087800 }, // RIGHT CURLY BRACKET
        { 0x0007E, 0x0000225a44000000 }, // TILDE
        {       0,                  0 }
    };

    if (alpha(background) != 0) {
        fillRect(Rect { pos.x, pos.y, int(text.length()) * 8, 8 }, background);
    }

    int x0 = pos.x;
    for (size_t i = 0; i < text.length(); ++i) {
        const char32_t c = char32_t(text.at(i));
        if (c == 0x0a /*newline*/) {
            pos.x = x0;
            pos.y += 8;
            continue;
        }

        bool invert = false;
        auto fnd    = chars.find(c);
        if (fnd == chars.end()) {
            fnd    = chars.find(U'?');
            invert = true;
        }
        const uint64_t bits = invert ? (~fnd->second) : fnd->second;
        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 8; ++x) {
                static const uint64_t one = 1;
                const uint64_t row        = ((bits >> ((8 - y) * 8)) & 0xff);
                if (row & (one << (7 - x))) {
                    setPixel(pos + Vec { x, y }, color);
                }
            }
        }
        pos.x += 8;
    }
    return *this;
}
