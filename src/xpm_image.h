#pragma once

#include "image.h"


// Image loader for the XPM3 (file) format, read from a memory structure
#if 0
static void howToUse(){
    static const char* xpmImageData[] = {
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
    myImage = xpmImage(xpmImageData).scaled(64, 64);
}
#endif


namespace KK {
Image xpmImage(const char* xpmdata[]);
};
