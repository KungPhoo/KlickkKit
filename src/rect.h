#pragma once
#include "insets.h"

namespace KK {
// == RECT ==
struct Rect {
    Vec origin {};
    Vec size {};

    int width() const { return size.x; }
    int height() const { return size.y; }

    int left() const { return origin.x; }
    int top() const { return origin.y; }
    int right() const { return origin.x + size.x; }
    int bottom() const { return origin.y + size.y; }

    Rect() noexcept = default;
    Rect(int x, int y, int w, int h) noexcept
        : origin { x, y }
        , size { w, h } {
    }
    Rect(const Vec& org, const Vec& sz) noexcept
        : origin { org }
        , size { sz } {
    }
    Rect(const Rect&) noexcept            = default;
    Rect(Rect&&) noexcept                 = default;
    Rect& operator=(const Rect&) noexcept = default;
    Rect& operator=(Rect&&) noexcept      = default;
    bool operator==(const Rect& r) const { return origin == r.origin && size == r.size; }
    bool operator!=(const Rect& r) const { return origin != r.origin || size != r.size; }

    void operator+=(const Vec& oth) {
        origin += oth;
    }
    void operator-=(const Vec& oth) {
        origin -= oth;
    }
    void operator+=(const Insets& oth) {
        origin -= oth.topLeft();
        size += oth.topLeft();
        size += oth.bottomRight();
    }
    void operator-=(const Insets& oth) {
        origin += oth.topLeft();
        size -= oth.topLeft();
        size -= oth.bottomRight();
    }
};
inline Rect operator+(const Rect& r, const Insets& oth) {
    Rect ret(r);
    ret += oth;
    return ret;
}

};