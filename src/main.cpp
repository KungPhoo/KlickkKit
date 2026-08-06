#include "klickkit.h"
// dialog definition and implementation:



using namespace KK;
int main() {

#define _

    // ---------------------------
    // MyDialog
    KKDIALOG(MyDialog, "Dialog")

    _ _ KKGROUP("Text Inputs")
        _ _ KKLABEL(label1, "Label");
    _ _ _ _ KKTEXT(text1, "Hello World 1");
    _ _ _ _ KKTEXT(text2, "Hello World 2");
    _ _ _ _ KKTEXT(text3, "Hello World 3");

    _ _ KKEND(group1);


    _ _ KKGROUP("Buttons")
        _ _ KKLABEL(label3, "Label\nWith Newline");
    _ _ _ _ KKBUTTON(button1, "Visible");
    _ _ _ _ KKBUTTON(button2, "Enabled");
    _ _ KKEND(group2);

    void onInitDialog() override {
        group2.button1.onClick = [&](Node* bt) {
            group1.setVisible(!group1.visible());
        };
        group2.button2.onClick = [&](Node* bt) {
            group1.setEnabled(!group1.enabled());
        };

        group1.text1.onTextChange = [&](Text* tx) {
            group1.text2.setText("You typed: " + tx->text());
        };
    }

    KKEND(myDialog);
    // ---------------------------



    // myDialog.text1.setText("test");

    // myDialog.text1.setGrow(true, true);


    // myDialog.group1.label1.setText("Label1");

    myDialog.group1.setLayoutGrid(2);

    myDialog.dumpTree();


    myDialog.show();

    return 0;
}
