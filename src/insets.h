#pragma once
#include "vec.h"

namespace KK {
// == INSETS ==
struct Insets {
    int top    = 0;
    int left   = 0;
    int bottom = 0;
    int right  = 0;
    Vec topLeft() const {
        return Vec { left, top };
    }
    Vec bottomRight() const {
        return Vec { right, bottom };
    }
    Vec size() const {
        return Vec { left + right, top + bottom };
    }
};
};