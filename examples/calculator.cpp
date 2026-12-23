#include <string>
#include <sstream>

#include "klickkit.h"
using namespace KK;

// A simple RPN calculator app
// It generated a list for the stack,
// an input edit text field
// and a grid of buttons.
// +----------------------------+
// | +------------------------+ |
// | | display                | |  <- List
// | |                        | |
// | +------------------------+ |
// | +------------------------+ |
// | | edit                   | |  <- Text
// | +------------------------+ |
// | +-GROUP------------------+ |  <- Group
// | |+---+ +---+ +---+ +---+ | |
// | ||ENT| |+/-| | E | | <-| | |  <- Buttons
// | |+---+ +---+ +---+ +---+ | |
// | |+---+ +---+ +---+ +---+ | |
// | || 7 | | 8 | | 9 | | : | | |
// | |+---+ +---+ +---+ +---+ | |
// | |+---+ +---+ +---+ +---+ | |
// | || 4 | | 5 | | 6 | | x | | |
// | |+---+ +---+ +---+ +---+ | |
// | |+---+ +---+ +---+ +---+ | |
// | || 1 | | 2 | | 3 | | - | | |
// | |+---+ +---+ +---+ +---+ | |
// | |+---+ +---+ +---+ +---+ | |
// | || 0 | | . | |Clr| | + | | |
// | |+---+ +---+ +---+ +---+ | |
// | +------------------------+ |
// +----------------------------+
//
// - type on the keyboard or press the buttons to type in the text field
// - press Enter or the ENT button to push the text to the bottom of the stack
// - press Enter with an empty text to duplicate the bottom stack item
// - press an operator to pop 2 items from the stack, perform the operation
//   and push the result back to the stack


int main() {

    // Disable automatic formatting by clang-format for the dialog layout:
    // clang-format off

    // Create a class "CalculatorDialog", derived from KK::Dialog
    KKEXTEND(Dialog, CalculatorDialog)

        KKLIST(display);
        KKTEXT(edit);

        KKGROUP("Simple RPN Calculator");
            // doesInit gets called, once the group's native widget is created
            void doesInit() override {

                // set the layout to have 4 children pre row
                setLayoutGrid(4);

                // for each child (the buttons) set the size to the minimum size of a button
                for (auto& c : children()) {
                    c->setSize(c->minSize());
                    c->setGrow(true, false);
                }
            }

            // Now create child nodes (buttons) in the group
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

        // and the group and create a member variable
        KKEND(keys);


        // --- some member functions in the CalculatorDialog class ---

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


    CalculatorDialog dlg;
    dlg.showModal();

    printf("end of program\n");

    return 0;
}
