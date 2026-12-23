#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include "rect.h"

namespace KK {

// == IMAGE ==
struct Image {
    void clear();
    void setPixels(uint32_t* dataBGRA, int width, int height);
    const std::vector<uint32_t>& pixels() const { return m_pixels; }
    int width() const { return int(m_width); }
    int height() const {
        if (m_width == 0) {
            return 0;
        }
        return int(m_pixels.size()) / m_width;
    }
    Vec size() const {
        return { width(), height() };
    }

    uint32_t getPixel(int x, int y) const;

    Image scaled(int newWidth, int newHeight) const;

    // -- static functions --
    static Image makeUnicolor(uint32_t colorBGRA, int imgWidth = 16, int imgHeight = 16) {
        Image img;
        img.m_width = imgWidth;
        img.m_pixels.resize(imgWidth * imgHeight, colorBGRA /* only for new added elements*/);
        return img;
    }

    Image& setPixel(Vec pos, uint32_t c) {
        if (pos.x < 0 || pos.y < 0 || pos.x >= m_width || pos.y >= height()) {
            return *this;
        }
        m_pixels[pos.x + pos.y * m_width] = c;
        return *this;
    }
    Image& fillRect(Rect r, uint32_t color);
    Image& print(Vec pos, const std::string& text, uint32_t color = 0xffffffff, uint32_t background = 0x00000000);

    static uint32_t rgba(int r, int g, int b, int a = 255) {
        uint32_t c = (a & 0xff) + ((r & 0xff) << 8) + ((g & 0xff) << 16) + ((b & 0xff) << 24);
        return c;
    }
    static int red(uint32_t colorBGRA) {
        return (colorBGRA >> 8) & 0x000000ff;
    }
    static int green(uint32_t colorBGRA) {
        return (colorBGRA >> 16) & 0x000000ff;
    }
    static int blue(uint32_t colorBGRA) {
        return (colorBGRA >> 24) & 0x000000ff;
    }
    static int alpha(uint32_t colorBGRA) {
        return colorBGRA & 0x000000ff;
    }


private:
    std::vector<uint32_t> m_pixels; // 0xBBGGRRAA format
    int m_width = 0;
};


};