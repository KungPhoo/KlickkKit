#include <string>
#include <sstream>

#include "klickkit.h"
using namespace KK;



int main() {
    // Disable automatic formatting by clang-format for the dialog layout:
    // clang-format off

    KKEXTEND(Dialog, MainForm);
        KKGROUP("Tool");
        // TODO: #error make imagebutton and imagebox
            KKIMAGEBOX(red,    Image::makeUnicolor(Image::rgba(255, 64,  0), 24,24));
            KKIMAGEBOX(yellow, Image::makeUnicolor(Image::rgba(255,255,128), 24,24));
            KKIMAGEBOX(green,  Image::makeUnicolor(Image::rgba(128,255, 64), 24,24));
            KKIMAGEBOX(blue,   Image::makeUnicolor(Image::rgba( 64,128,255), 24,24));
            void doesInit()override{
                setLayoutGrid(999); // horizontal tool layout
                //red.setEnabled(false);
            }
        KKEND(tools)

        KKIMAGEBOX(canvas, Image::makeUnicolor(0x000000ff, 300,300));

        void doesInit()override{
            setLayoutGrid(1); // vertical main layout
            tools.setGrow(true, false);
            canvas.setGrow(true, true);
        }
    KKEND();
    // clang-format on


    MainForm form;
    form.showModal();
}