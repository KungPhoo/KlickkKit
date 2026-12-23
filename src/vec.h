#pragma once
#include <algorithm>
#include <cstdlib>
namespace KK {
// == VEC ==
// a class representing a point, size or 2D vector
struct Vec {
    int x = 0, y = 0;
    Vec() noexcept
        : x(0)
        , y(0) { }
    Vec(int vx, int vy) noexcept {
        x = vx;
        y = vy;
    }
    Vec(const Vec&) noexcept            = default;
    Vec(Vec&&) noexcept                 = default;
    Vec& operator=(const Vec&) noexcept = default;
    Vec& operator=(Vec&&) noexcept      = default;

    void operator+=(const Vec& oth) {
        x += oth.x;
        y += oth.y;
    }
    void operator-=(const Vec& oth) {
        x -= oth.x;
        y -= oth.y;
    }
    void operator*=(int n) {
        x *= n;
        y *= n;
    }
    void operator*=(const Vec v) {
        x *= v.x;
        y *= v.y;
    }
    Vec abs() const { return Vec(std::abs(x), std::abs(y)); }
    bool isNull() const { return x == 0 && y == 0; }
    bool operator==(const Vec& v) const { return x == v.x && y == v.y; }
    bool operator!=(const Vec& v) const { return x != v.x || y != v.y; }
    Vec& maxOf(const Vec& v) {
        x = std::max(x, v.x);
        y = std::max(y, v.y);
        return *this;
    }

    void snapToGrid(const Vec& grid) {
        if (grid.x != 0) {
            int n = (x + grid.x / 2) / grid.x;
            x     = n * grid.x;
        }
        if (grid.y != 0) {
            int n = (y + grid.y / 2) / grid.y;
            y     = n * grid.y;
        }
    }
};
inline Vec operator+(const Vec& a, const Vec& b) {
    Vec c(a);
    c += b;
    return c;
}
inline Vec operator-(const Vec& a, const Vec& b) {
    Vec c(a);
    c -= b;
    return c;
}
inline Vec operator*(int n, const Vec& b) {
    return Vec { n * b.x, n * b.y };
}
inline Vec operator*(const Vec& b, int n) {
    return Vec { n * b.x, n * b.y };
}
inline Vec operator*(const Vec& a, const Vec& b) {
    return Vec { a.x * b.x, a.y * b.y };
}
inline Vec operator/(const Vec& b, int n) {
    if (n == 0) {
        return b;
    }
    return Vec { b.x / n, b.y / n };
}


};