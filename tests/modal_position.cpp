#include "win32/modal_position.h"
#include <cassert>
#include <iostream>

using namespace KK;

int main() {
    using detail::centeredModalPosition;

    // Primary monitor with 40-pixel bottom taskbar.
    assert(centeredModalPosition(Rect{0, 0, 1920, 1040}, Vec{600, 400}) == Vec(660, 320));
    // Secondary monitors can have either positive or negative desktop coordinates.
    assert(centeredModalPosition(Rect{1920, 0, 2560, 1400}, Vec{600, 400}) == Vec(2900, 500));
    assert(centeredModalPosition(Rect{-1280, -1024, 1280, 984}, Vec{600, 400}) == Vec(-940, -732));
    // A taskbar along the left edge, or a work area with an odd number of pixels.
    assert(centeredModalPosition(Rect{48, 0, 1872, 1080}, Vec{600, 400}) == Vec(684, 340));
    assert(centeredModalPosition(Rect{0, 0, 801, 601}, Vec{200, 200}) == Vec(300, 200));
    // A window that cannot fit is not shrunk; its top-left stays accessible.
    assert(centeredModalPosition(Rect{-1280, 40, 1280, 984}, Vec{1600, 400}) == Vec(-1280, 332));
    assert(centeredModalPosition(Rect{-1280, 40, 1280, 984}, Vec{600, 1400}) == Vec(-940, 40));
    assert(centeredModalPosition(Rect{-1280, 40, 1280, 984}, Vec{1600, 1400}) == Vec(-1280, 40));

    std::cout << "Modal position tests passed\n";
}
