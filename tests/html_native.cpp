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
    KKNATIVEVIEW(watchdog)
    int loads = 0, messages = 0, ticks = 0;
    void doesInit() override {
        setLayoutGrid(1);
        setSize({420, 300});
        watchdog.setSize({1, 1});
        watchdog.setMinSize({1, 1});
        watchdog.setGrow(false, false);
        watchdog.onTimer = [this](NativeView*) {
            if (++ticks >= 30) {
                std::cerr << "HtmlView timed out: loads=" << loads << ", messages=" << messages
                          << ", ready=" << web.ready() << ", error=" << web.error() << std::endl;
                std::abort();
            }
        };
        watchdog.setTimerInterval(1000);
        web.onError = [](HtmlView*, std::string error) {
            std::cerr << "HtmlView error: " << error << '\n';
            std::abort();
        };
        web.onReady = [this](HtmlView* view) {
            check(view->ready(), "ready flag");
            ++loads;
            std::cerr << "HtmlView ready: " << loads << std::endl;
            if (loads == 2)
                view->executeJavaScript("klickkit.postMessage(document.querySelector('h2').textContent + '|' + document.querySelector('strong').textContent + '|' + document.querySelector('em').textContent)");
        };
        web.onMessage = [this](HtmlView* view, std::string message) {
            ++messages;
            std::cerr << "HtmlView message: " << messages << std::endl;
            if (messages == 1) {
                check(message == "first \xE2\x9C\x93" && loads == 1, "queued script and UTF-8 message");
                view->setMarkdown("## second\n\n**bold** and *italic*.");
            } else {
                check(message == "second|bold|italic" && loads == 2, "Markdown DOM and second navigation");
                close();
            }
        };
        web.setHtml("<!doctype html><meta charset='utf-8'><body>first \xE2\x9C\x93</body>");
        web.executeJavaScript("klickkit.postMessage(document.body.textContent)");
    }
KKEND()

int main() {
    std::cerr << "Creating HtmlView test dialog" << std::endl;
    HtmlSmoke dialog;
    std::cerr << "Showing HtmlView test dialog" << std::endl;
    dialog.showModal();
    check(dialog.loads == 2 && dialog.messages == 2, "both documents completed");
    std::cout << "HtmlView native smoke test passed\n";
}
