#include "klickkit.h"
#include <cstdlib>
#include <iostream>

using namespace KK;

static void check(bool result, const char* message) {
    if (!result) {
        std::cerr << "HtmlView smoke test: " << message << '\n';
        std::abort();
    }
}

KKEXTEND(Dialog, HtmlSmoke)
    KKHTML(web)
    int loads = 0, messages = 0;
    void doesInit() override {
        setLayoutGrid(1);
        setSize({420, 300});
        web.onError = [](HtmlView*, std::string error) {
            std::cerr << "HtmlView error: " << error << '\n';
            std::abort();
        };
        web.onReady = [this](HtmlView* view) {
            check(view->ready(), "ready flag");
            ++loads;
            if (loads == 2)
                view->executeJavaScript("klickkit.postMessage(document.body.textContent)");
        };
        web.onMessage = [this](HtmlView* view, std::string message) {
            ++messages;
            if (messages == 1) {
                check(message == "first \xE2\x9C\x93" && loads == 1, "queued script and UTF-8 message");
                view->setHtml("<!doctype html><meta charset='utf-8'><body>second</body>");
            } else {
                check(message == "second" && loads == 2, "second navigation and message");
                close();
            }
        };
        web.setHtml("<!doctype html><meta charset='utf-8'><body>first \xE2\x9C\x93</body>");
        web.executeJavaScript("klickkit.postMessage(document.body.textContent)");
    }
KKEND()

int main() {
    HtmlSmoke dialog;
    dialog.showModal();
    check(dialog.loads == 2 && dialog.messages == 2, "both documents completed");
    std::cout << "HtmlView native smoke test passed\n";
}
