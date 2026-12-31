#include "klickkit_native.h"

namespace KK {

HtmlView::HtmlView(std::string id) : Node(std::move(id)) {
    m_rect.size = Tool::klickSize() * Vec {40, 16};
    m_minSize = Tool::klickSize() * Vec {8, 4};
    m_style.dynamicWidth = m_style.dynamicHeight = true;
}

HtmlView::~HtmlView() {
    m_lifetime.reset();
    // Invalidate native event handlers while the HtmlView is still alive.
    if (nativeWnd) native->destroyNode(this);
}

bool HtmlView::createNative() {
    if (!native->supportsHtmlView())
        throw std::runtime_error("HtmlView requires KLICKKIT_ENABLE_HTML=ON and an HTML-capable backend");
    if (!Node::createNative()) return false;
    m_started = true;
    native->navigateHtml(this);
    return true;
}

void HtmlView::navigate(std::string content, bool isUrl) {
    if (content.find('\0') != std::string::npos || (isUrl && content.empty()))
        throw std::invalid_argument("Invalid HtmlView document");
    m_content = std::move(content);
    m_isUrl = isUrl;
    ++m_revision;
    m_ready = false;
    m_error.clear();
    // A queued script belongs to the page for which it was requested, not
    // to whatever document the user happens to navigate to later.
    m_pendingScripts.clear();
    if (m_started && nativeWnd) native->navigateHtml(this);
}

void HtmlView::setHtml(const std::string& html) { navigate(html, false); }
void HtmlView::setUrl(const std::string& url) { navigate(url, true); }

void HtmlView::executeJavaScript(const std::string& script) {
    if (script.find('\0') != std::string::npos)
        throw std::invalid_argument("JavaScript must not contain embedded NULs");
    if (!m_ready || !nativeWnd) {
        if (!m_error.empty() && !m_ready)
            throw std::logic_error("HtmlView load failed; load a new document before executing JavaScript");
        m_pendingScripts.push_back(script);
    } else {
        native->executeHtmlScript(this, script);
    }
}

KlickKitNative::HtmlRequest KlickKitNative::htmlRequest(const HtmlView* view) const {
    return {view->m_content, view->m_isUrl, view->m_revision};
}

void KlickKitNative::htmlNavigationStarted(HtmlView* view, uint64_t revision) {
    if (view->m_revision != revision || !view->nativeWnd) return;
    if (view->m_ready) view->m_pendingScripts.clear();
    view->m_ready = false;
    view->m_error.clear();
}

void KlickKitNative::htmlLoaded(HtmlView* view, uint64_t revision) {
    if (view->m_revision != revision || !view->nativeWnd || view->m_ready) return;
    view->m_ready = true;
    view->m_error.clear();
    auto lifetime = std::weak_ptr<int>(view->m_lifetime);
    auto scripts = std::exchange(view->m_pendingScripts, {});
    for (const auto& script : scripts) {
        if (lifetime.expired() || !view->nativeWnd || view->m_revision != revision || !view->m_ready) return;
        executeHtmlScript(view, script);
    }
    if (lifetime.expired() || !view->nativeWnd || view->m_revision != revision || !view->m_ready) return;
    if (auto callback = view->onReady) callback(view);
}

void KlickKitNative::htmlLoadError(HtmlView* view, uint64_t revision, std::string error) {
    if (view->m_revision != revision || !view->nativeWnd) return;
    view->m_ready = false;
    view->m_pendingScripts.clear();
    view->m_error = error;
    if (auto callback = view->onError) callback(view, std::move(error));
}

void KlickKitNative::htmlScriptError(HtmlView* view, uint64_t revision, std::string error) {
    if (view->m_revision != revision || !view->nativeWnd) return;
    view->m_error = error;
    if (auto callback = view->onError) callback(view, std::move(error));
}

void KlickKitNative::htmlMessage(HtmlView* view, uint64_t revision, std::string message) {
    // The bridge is for the application's own trusted inline HTML, never
    // for a URL loaded from outside the application.
    if (view->m_revision != revision || !view->nativeWnd || !view->m_ready ||
        view->m_isUrl || !view->enabled() || !view->visible()) return;
    if (auto callback = view->onMessage) callback(view, std::move(message));
}

} // namespace KK
