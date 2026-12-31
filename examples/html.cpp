#include "klickkit.h"

using namespace KK;

KKEXTEND(Dialog, HtmlDemo)
    KKCONTAINER()
        KKTEXT(address, "https://example.com")
        KKBUTTON(open, "Open URL")
        KKBUTTON(local, "Local HTML")
        KKBUTTON(markdown, "Markdown")
        KKBUTTON(update, "Run JavaScript")
    KKEND(commands)
    KKHTML(web)
    KKLABEL(status, "Loading...")

    void loadLocal() {
        web.setHtml(R"HTML(<!doctype html>
<meta charset="utf-8">
<style>
body { font: 16px system-ui, sans-serif; margin: 2rem; }
button, input { font: inherit; padding: .5rem; }
</style>
<h1>KlickKit HtmlView</h1>
<p id="info">This content is rendered by the native web engine.</p>
<input id="name" value="Hello KlickKit">
<button onclick="klickkit.postMessage(document.getElementById('name').value)">Send to C++</button>
)HTML");
    }
    void loadMarkdown() {
        web.setMarkdown(R"MD(# KlickKit Markdown

Render **CommonMark** using *Markus* and the native browser engine.

- Headings, paragraphs and lists
- [Links](https://commonmark.org/) and images
- Blockquotes and fenced code

> Markdown is converted to HTML directly in C++.

```cpp
web.setMarkdown("# Hello, KlickKit!");
```
)MD");
    }
    void doesInit() override {
        setText("HTML view");
        setLayoutGrid(1);
        setSize({840, 540});
        commands.setLayoutGrid(5);
        commands.address.setGrow(true, false);
        status.setGrow(true, false);
        web.onReady = [this](HtmlView*) { status.setText("Page ready"); };
        web.onError = [this](HtmlView*, std::string error) { status.setText(error); };
        web.onMessage = [this](HtmlView*, std::string value) { status.setText("HTML says: " + value); };
        commands.open.onClick = [this](Node*) {
            status.setText("Loading...");
            web.setUrl(commands.address.text());
        };
        commands.local.onClick = [this](Node*) { loadLocal(); };
        commands.markdown.onClick = [this](Node*) { loadMarkdown(); };
        commands.update.onClick = [this](Node*) {
            if (web.ready())
                web.executeJavaScript("document.getElementById('info')?.replaceChildren('Updated from C++');");
        };
        loadLocal();
    }
KKEND()

int main() {
    HtmlDemo demo;
    demo.showModal();
}
