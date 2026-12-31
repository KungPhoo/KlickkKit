#include "klickkit_native.h"
#include <cassert>
#include <iostream>

using namespace KK;

struct Backend : KlickKitNative {
    HtmlRequest request;
    std::vector<std::string> scripts;
    bool supported = true;
    Vec fontSize() override { return {8, 16}; }
    bool createNode(Node* n) override { n->nativeWnd = n; return true; }
    bool destroyNode(Node* n) override { n->nativeWnd = nullptr; return true; }
    Node* showDialog(Dialog* d, bool) override { d->setVisible(true); return nullptr; }
    void closeDialog(Dialog*) override {}
    void update(Node*, UpdateMask) override {}
    void invalidate(NativeView*) override {}
    void captureMouse(NativeView*) override {}
    void releaseMouse(NativeView*) override {}
    void focus(Node*) override {}
    bool supportsHtmlView() const override { return supported; }
    void navigateHtml(HtmlView* view) override {
        request = htmlRequest(view);
        htmlNavigationStarted(view, request.revision);
    }
    void executeHtmlScript(HtmlView*, const std::string& script) override { scripts.push_back(script); }
};

bool KK::InitNativeBackend() {
    static Backend backend;
    native = &backend;
    return true;
}

KKEXTEND(Dialog, TestDialog)
    KKHTML(web)
    void doesInit() override {
        web.setMarkdown("# first");
        web.executeJavaScript("first()");
    }
KKEND()

int main() {
    TestDialog dialog;
    dialog.show();
    auto& host = *static_cast<Backend*>(native);
    auto& web = dialog.web;
    assert(host.request.content.starts_with("<!doctype html>"));
    assert(host.request.content.find("<meta charset=\"utf-8\">") != std::string::npos);
    assert(host.request.content.find("<h1>first</h1>") != std::string::npos);
    assert(host.request.content.ends_with("</body></html>"));
    assert(!host.request.isUrl && !web.ready());
    auto first = host.request.revision;
    int ready = 0, messages = 0, errors = 0;
    web.onReady = [&](HtmlView* v) {
        assert(v->ready());
        ++ready;
        if (ready == 1) assert(host.scripts == std::vector<std::string>{"first()"});
    };
    web.onMessage = [&](HtmlView*, std::string value) { assert(value == "hello"); ++messages; };
    web.onError = [&](HtmlView*, std::string) { ++errors; };
    host.htmlMessage(&web, first, "hello");
    assert(messages == 0);
    host.htmlLoaded(&web, first);
    assert(ready == 1);
    host.htmlMessage(&web, first, "hello");
    assert(messages == 1);
    web.setEnabled(false);
    host.htmlMessage(&web, first, "hello");
    assert(messages == 1);
    web.setEnabled(true);
    web.setVisible(false);
    host.htmlMessage(&web, first, "hello");
    assert(messages == 1);
    web.setVisible(true);
    web.executeJavaScript("now()");
    assert(host.scripts.back() == "now()");
    web.setHtml("superseded");
    auto second = host.request.revision;
    web.executeJavaScript("never()");
    web.setUrl("https://example.com");
    auto third = host.request.revision;
    assert(host.request.isUrl);
    host.htmlLoaded(&web, second);
    assert(!web.ready());
    host.htmlLoaded(&web, third);
    assert(ready == 2 && host.scripts.size() == 2);
    host.htmlMessage(&web, third, "hello");
    assert(messages == 1);
    web.setHtml("error");
    auto fourth = host.request.revision;
    web.executeJavaScript("discard()");
    host.htmlLoadError(&web, fourth, "failed");
    assert(errors == 1 && !web.ready() && web.error() == "failed");
    web.setMarkdown("**recovery**");
    auto fifth = host.request.revision;
    assert(host.request.content.find("<strong>recovery</strong>") != std::string::npos);
    assert(!web.ready());
    web.executeJavaScript("recovered()");
    host.htmlLoaded(&web, fifth);
    assert(ready == 3 && web.error().empty() && host.scripts.back() == "recovered()");
    host.htmlScriptError(&web, fifth, "script failed");
    assert(errors == 2 && web.ready() && !web.error().empty());
    host.supported = false;
    bool failed = false;
    try { TestDialog disabled; }
    catch (const std::runtime_error&) { failed = true; }
    assert(failed);
    std::cout << "HtmlView model tests passed\n";
}
