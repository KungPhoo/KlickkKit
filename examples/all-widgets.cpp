#include "klickkit.h"
// dialog definition and implementation:
#include <string>
#include <sstream>

using namespace KK;

Image myImage;

int main() {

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
        "                ",
        "                ",
        "                "
    };
    myImage = xpmImage(xpmImageData).scaled(64, 64);


    // KKBEGINCONTAINER(Container, MyTab, "Tab")
    // KKBEGINCONTAINER(Container, TopBar, "top")
    // std::vector<Button> m_buttons;
    //
    // KKEND(topBar);
    // KKBEGINCONTAINER(Container, MainArea, "main")
    //
    // KKEND(mainArea);
    // void setTabs(std::vector<Node*> & tabs) {
    //     m_children.clear();
    //     m_children.push_back(&m_tabArea);
    //     m_children.push_back(&m_contentArea);
    //
    //
    //     m_children = tabs;
    //     setSize(size()); // force layout
    // }
    // KKEND()


    // clang-format off
    KKEXTEND(Dialog, CalculatorDialog)

        KKLIST(display);
        KKTEXT(edit);

        KKGROUP("Simple RPN Calculator");
            void doesInit() override {
                setLayoutGrid(4); // grid of 4
                for (auto& c : children()) {
                    c->setSize(c->minSize());
                    c->setGrow(true, false);
                }
            }

            KKBUTTON(btEnter, "ENT");
            KKBUTTON(btNeg, "+/-");
            KKBUTTON(btExp, "E");
            KKBUTTON(btDel, "<-");
        
            KKBUTTON(bt7, "7");
            KKBUTTON(bt8, "8");
            KKBUTTON(bt9, "9");
            KKBUTTON(btDiv, ":");
        
            KKBUTTON(bt4, "4");
            KKBUTTON(bt5, "5");
            KKBUTTON(bt6, "6");
            KKBUTTON(btMul, "x");
        
            KKBUTTON(bt1, "1");
            KKBUTTON(bt2, "2");
            KKBUTTON(bt3, "3");
            KKBUTTON(btSub, "-");
        
            KKBUTTON(bt0, "0");
            KKBUTTON(btDot, ".");
            KKBUTTON(btClr, "Clr");
            KKBUTTON(btAdd, "+");

        KKEND(keys);

        // type to input edit field
        void type(std::string text) {
            if (text == "\n" || text == "\r" || text == "\r\n") {
                enter();
                return;
            }
            if (text == "+") {
                add(); // or keys.btAdd.onClick(&keys.btAdd);
                return;
            }
            if (text == "-") {
                sub();
                return;
            }
            if (text == "*") {
                mul();
                return;
            }
            if (text == "/") {
                div();
                return;
            }
            if (text == ",") {
                text = "."; // German numpad
            }
            edit.setText(edit.text() + text);
        }

        // press enter key
        void enter() {
            if (edit.text().empty()) {
                double d = pop();
                push(d);
                push(d); // duplicate
            } else {
                push(atof(edit.text().c_str()));
            }
            edit.setText("");
        }

        // pop number from stack
        double pop() {
            if (!edit.text().empty()) {
                enter();
            }
            if (display.items().empty()) {
                return 0.0;
            }
            auto stack = display.items();
            double d   = atof(stack.back().c_str());
            stack.pop_back();
            display.setItems(stack);
            return d;
        }

        // push number to stack
        void push(double n) {
            std::stringstream ss;
            ss << n;
            auto stack = display.items();
            stack.push_back(ss.str());
            display.setItems(stack);
        }

        // math operations
        void add() { push(pop() + pop()); };
        void sub() { push(-(pop() - pop())); };
        void mul() { push(pop() * pop()); };
        void div() {
            double d = pop();
            push(pop() / d);
        };

        // Dialog does init
        void doesInit() override {
            setLayoutGrid(1); // vertical layout
            display.setGrow(true, true);
            edit.setGrow(true, false);
            edit.setEnabled(false); // the input handles the keybard inut and we do - so that would be twice

            keys.bt0.onClick   = [&](Node* n) { type(n->text()); };
            keys.bt1.onClick   = [&](Node* n) { type(n->text()); };
            keys.bt2.onClick   = [&](Node* n) { type(n->text()); };
            keys.bt3.onClick   = [&](Node* n) { type(n->text()); };
            keys.bt4.onClick   = [&](Node* n) { type(n->text()); };
            keys.bt5.onClick   = [&](Node* n) { type(n->text()); };
            keys.bt6.onClick   = [&](Node* n) { type(n->text()); };
            keys.bt7.onClick   = [&](Node* n) { type(n->text()); };
            keys.bt8.onClick   = [&](Node* n) { type(n->text()); };
            keys.bt9.onClick   = [&](Node* n) { type(n->text()); };
            keys.btDot.onClick = [&](Node* n) { type(n->text()); };
            keys.btExp.onClick = [&](Node* n) { type(n->text()); };

            keys.btEnter.onClick = [&](Node*) { enter(); };
            keys.btNeg.onClick   = [&](Node*) { push(-pop()); };
            keys.btClr.onClick   = [&](Node* n) { edit.setText(""); display.setItems({}); };
            keys.btDel.onClick   = [&](Node* n) { std::string tx(edit.text()); if(!tx.empty()){tx.pop_back(); edit.setText(tx);} };


            keys.btAdd.onClick = [&](Node* n) { add(); };
            keys.btSub.onClick = [&](Node* n) { sub(); };
            keys.btMul.onClick = [&](Node* n) { mul(); };
            keys.btDiv.onClick = [&](Node* n) { div(); };


            this->onKeyInput = [&](Node* n, Node::KeyInput* k) {
                if (k->pressed) {
                    type(k->text);
                }
            };
        }

    KKEND();
    // clang-format on




    // clang-format off
    KKEXTEND(Group, MySpinner)
        KKCONTAINER()
            KKTEXT(text);
            KKCONTAINER()
                KKBUTTON(btSub, "-");
                KKBUTTON(btAdd, "+");
            KKEND(buttons)
        KKEND(frame)

        void doesInit() override {
            Vec size = KK::native->fontSize();

            frame.text.setSize(size * Vec(6,1));
            frame.buttons.btSub.setSize(size * Vec{2,1} );
            frame.buttons.btAdd.setSize(size * Vec{2,1} );


            frame.setLayoutGrid(999); // H-layout
            frame.buttons.setLayoutGrid(1); // V-layout

            // this->setGrow(true, false);
            // frame.text.setGrow(true, false);
            frame.buttons.btSub.setGrow(false, false);
            frame.buttons.btAdd.setGrow(false, false);
            // frame.btSub.setSize(KK::Tool::klickSize());
            // frame.btAdd.setSize(KK::Tool::klickSize()*3);
            //#error fails when size is set
            frame.buttons.btSub.onClick=[&](Node*){ addNumber(-1); };
            frame.buttons.btAdd.onClick=[&](Node*){ addNumber(1); };
        }

        void addNumber(int add){
            int i = atoi(frame.text.text().c_str()) + add;
            // int i = std::stoi(frame.text.text()) + add;
            frame.text.setText(std::to_string(i));
        }



    KKEND();
    // clang-format on



    // ---------------------------
    // clang-format off

    KKEXTEND(Bubble, MyBubble)
        KKBUTTON(btOne, "Button!")
    KKEND()


    // MyDialog
    KKEXTEND(Dialog, MyDialog)
        // Menu


        KKGROUP("Text Inputs")
        KKLABEL(label1, "Label")
            KKTEXT(text1, "Hello World 1")
            KKTEXT(text2, "Hello World 2")
            KKTEXT(text3, "Hello World 3")
            KKLIST(list1, { "zero", "one", "two" }, 1)
            KKCOMBOBOX(combo1, { "zero", "one", "two" }, 1)
            // KKIMAGEBOX(image1, myImage);
        KKEND(group1)
        
        KKGROUP("Buttons")
            KKLABEL(label3, "Label\nWith Newline")
            KKBUTTON(button1, "Visible")
            KKBUTTON(button2, "Enabled")
            // 
            KKIMAGEBOX(image, 
            Image::makeUnicolor(Image::rgba(128,128,96)
            , 64,64)
            .setPixel({0,0},0xffffffff)
            .setPixel({63,63},0xffffffff)
            .print({1,16}, "KlickKit\nImageBox\n0123äöü")
            )

             MySpinner spinner{};

            KKGROUP("Inner")
                KKTEXT(text)
                KKBUTTON(btPush, "Push")
                KKBUTTON(btPop, "Pop")
            KKEND(inner)


        KKEND(group2)
        
        
        KKGROUP("Stack")
            KKBUTTON(btPush, "Push")
            KKBUTTON(btPop, "Pop")
            KKNODESTACK(nsItems)
        KKEND(grStack)

        KKGROUP("Menu")
            KKBUTTON(btShowMenu, "Menu")
            KKBUTTON(btCalculator, "Calc")
        KKEND(grMenu)

    void doesInit() override {
        setText("My Dialog Caption");

        group2.inner.setLayoutGrid(9);


        group2.button1.onClick = [&](Node* bt) {
            group1.setVisible(!group1.visible());
        };
        group2.button2.onClick = [&](Node* bt) {
            group1.setEnabled(!group1.enabled());
        };

        group1.text1.onChange = [&](Text* tx) {
            group1.text2.setText("You typed: " + tx->text());
        };

        group1.combo1.onChange = [&](List* lst) {
            group1.text3.setText("Combo sel: " + group1.combo1.items().at(group1.combo1.selection()));

            group1.list1.setSelection(group1.combo1.selection());
        };


        grStack.setLayoutGrid(1); // vertical layout

        grStack.btPush.onClick = [&](Node*) {
            grStack.nsItems.pushNode<KK::Text>(KK::Tool::uniqueId());
        };
        grStack.btPop.onClick = [&](Node*) {
            grStack.nsItems.popNode();
        };



        

        // group2.image.onClick = [&](Node* nd){
        //     auto* img = nd->as<ImageBox>();
        //     img->setImage(
        //         Image::makeUnicolor(
        //             Image::rgba(rand()&0xff, rand()&0xff, rand()&0xff)
        //             , img->image().width(), img->image().height()
        //         )
        //     );
        // };


        group2.image.onMouseInput = [&](Node* n, Node::MouseInput* mi){
            if (mi->action == MouseInput::Action::Cancel || mi->action == MouseInput::Action::Wheel) return;
            Image img = n->as<ImageBox>()->image();
            static std::vector<uint32_t> palette = {
                0x000000ff,
                0xff0000ff,
                0x00ff00ff,
                0xffff00ff,
                0x0000ffff,
                0xff00ffff,
                0x00ffffff,
                0xffffffff,
            };
            
            for(int x=-3; x<3; ++x){for(int y=-3; y<3; ++y){
                img.setPixel(mi->position + Vec{x,y}, palette[mi->buttonBits & 0x07]);
            }}
            n->as<ImageBox>()->setImage(img);
        };



        grMenu.btShowMenu.onClick = [&](Node* nd){
            MyBubble bubble;
            bubble.showModal();
        };

        grMenu.btCalculator.onClick = [&](Node*){
            CalculatorDialog dlg;
            dlg.showModal();
        };
    }

    bool doesClose()override{
        MessageDialog dlg;
        dlg.buttons = MessageDialog::MD_YESNO;
        dlg.message = "Really want to quit";
        Node* result = dlg.showModal();
        return result == &dlg.bottomRow.buttonYes;
    }

    KKEND(myDialog)




    // clang-format on
    // ---------------------------

    // myDialog.text1.setText("test");

    // myDialog.text1.setGrow(true, true);


    // myDialog.group1.label1.setText("Label1");

    myDialog.group1.setLayoutGrid(2);

    myDialog.dumpTree();


    myDialog.showModal();

    printf("end of program\n");

    return 0;
}
