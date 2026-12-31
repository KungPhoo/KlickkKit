#include "klickkit_extra.h"
#include <cassert>
#include <iostream>

using namespace KK;

// Markdown conversion is independent of the GUI backend.
bool KK::InitNativeBackend() {
    assert(false && "Markdown conversion must not initialize a GUI");
    return false;
}

int main() {
    assert(markdownToHtml("").empty());
    assert(markdownToHtml("# Title\n\n**bold** and *italic*.") ==
           "<h1>Title</h1>\n<p><strong>bold</strong> and <em>italic</em>.</p>\n");
    assert(markdownToHtml("- One\n- Two\n") ==
           "<ul>\n<li>One</li>\n<li>Two</li>\n</ul>\n");
    assert(markdownToHtml("> Quote\n") ==
           "<blockquote>\n<p>Quote</p>\n</blockquote>\n");
    assert(markdownToHtml("```cpp\nif (a < b) {}\n```\n") ==
           "<pre><code class=\"language-cpp\">if (a &lt; b) {}\n</code></pre>\n");
    assert(markdownToHtml("[Link][ref]\n\n[ref]: https://example.com \"Title\"\n") ==
           "<p><a href=\"https://example.com\" title=\"Title\">Link</a></p>\n");
    assert(markdownToHtml("![Alt](image.png)") ==
           "<p><img src=\"image.png\" alt=\"Alt\" /></p>\n");
    assert(markdownToHtml("A & B\r\n\r\nC") ==
           "<p>A &amp; B</p>\n<p>C</p>\n");
    // UTF-8 bytes rather than a source-code-page-dependent literal.
    const std::string utf8 = "Gr\xC3\xBC\xC3\x9F" "e \xE2\x9C\x93";
    assert(markdownToHtml(utf8) == "<p>" + utf8 + "</p>\n");
    // CommonMark permits raw HTML. Document the trust boundary in tests too.
    assert(markdownToHtml("<div>raw</div>\n") == "<div>raw</div>\n");
    std::cout << "Markdown conversion tests passed\n";
}
