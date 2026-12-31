#ifdef KLICKKIT_ENABLE_HTML
#define NOMINMAX
#include "kk_win32.h"
#include "kk_win32_html.h"
#include "unicode.h"
#include <WebView2.h>
#include <wrl.h>
#include <shlobj.h>
#include <filesystem>
#include <unordered_map>
#include <string_view>
#include <iostream>

using namespace KK;
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {
struct State {
    HWND host = nullptr;
    HtmlView* node = nullptr;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    EventRegistrationToken starting{}, completed{}, message{}, popup{};
    bool hasStarting = false, hasCompleted = false, hasMessage = false, hasPopup = false;
    bool initializing = false, htmlInline = false;
    uint64_t revision = 0, epoch = 0, navigation = 0;
};
using S = std::shared_ptr<State>;
using Weak = std::weak_ptr<State>;
std::unordered_map<HWND, S> states;

KKWin32& backend() { return *KKWin32::instance(); }
bool active(const S& s) {
    if (!s || !s->node) return false;
    auto it = states.find(s->host);
    return it != states.end() && it->second == s;
}
S lookup(HWND hwnd) {
    auto it = states.find(hwnd);
    return it == states.end() ? S{} : it->second;
}
S lock(const Weak& weak) {
    auto s = weak.lock();
    return active(s) ? s : S{};
}
void trace(const std::string& message) {
    if (GetEnvironmentVariableW(L"KLICKKIT_HTML_TRACE", nullptr, 0))
        std::cerr << "WebView2: " << message << std::endl;
}
bool blank(const wchar_t* uri) {
    return uri && (std::wstring_view(uri) == L"about:blank" || std::wstring_view(uri).starts_with(L"about:blank#"));
}
bool inlineUri(const wchar_t* uri) {
    return blank(uri) || (uri && std::wstring_view(uri).starts_with(L"data:text/html"));
}
const char* uriKind(const wchar_t* uri) {
    return blank(uri) ? "blank" : inlineUri(uri) ? "inline data" : uri ? "other" : "null";
}
std::string failure(const char* operation, HRESULT hr) {
    return std::string(operation) + " (HRESULT " + std::to_string(long(hr)) + ")";
}
struct CoString {
    wchar_t* value = nullptr;
    ~CoString() { CoTaskMemFree(value); }
};
struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};
std::wstring userDataFolder() {
    CoString folder;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder.value)))
        throw std::runtime_error("Cannot locate LocalAppData for WebView2");
    std::wstring executable(32768, L'\0');
    auto length = GetModuleFileNameW(nullptr, executable.data(), DWORD(executable.size()));
    if (!length || length >= executable.size()) throw std::runtime_error("Cannot identify WebView2 host executable");
    executable.resize(length);
    // FNV-1a gives each executable its own writable browser profile.
    uint64_t hash = 14695981039346656037ull;
    for (auto c : executable) { hash ^= uint64_t(c); hash *= 1099511628211ull; }
    auto path = std::filesystem::path(folder.value) / L"KlickKit" / L"WebView2" / std::to_wstring(hash);
    std::filesystem::create_directories(path);
    return path.wstring();
}
void updateHost(const S& s) {
    if (!s->controller) return;
    RECT rect{};
    GetClientRect(s->host, &rect);
    s->controller->put_Bounds(rect);
    s->controller->put_IsVisible(IsWindowVisible(s->host));
    s->controller->NotifyParentWindowPositionChanged();
}
void close(const S& s) {
    s->node = nullptr;
    ++s->epoch;
    if (s->web) {
        if (s->hasStarting) s->web->remove_NavigationStarting(s->starting);
        if (s->hasCompleted) s->web->remove_NavigationCompleted(s->completed);
        if (s->hasMessage) s->web->remove_WebMessageReceived(s->message);
        if (s->hasPopup) s->web->remove_NewWindowRequested(s->popup);
    }
    if (s->controller) s->controller->Close();
    s->web.Reset();
    s->controller.Reset();
}
void loadError(const S& s, std::string error) {
    if (active(s)) backend().htmlLoadError(s->node, s->revision, std::move(error));
}
void evaluate(const S& s, const std::string& script, bool bridge = false) {
    if (!active(s) || !s->web) return;
    trace(bridge ? "install bridge" : "execute script");
    Weak weak = s;
    auto revision = s->revision, epoch = s->epoch;
    auto completion = Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
        [weak, revision, epoch, bridge](HRESULT result, LPCWSTR) -> HRESULT {
            trace(std::string(bridge ? "bridge completion: " : "script completion: ") + std::to_string(long(result)));
            auto state = lock(weak);
            if (!state || state->revision != revision || state->epoch != epoch) return S_OK;
            if (FAILED(result)) {
                if (bridge) loadError(state, failure("WebView2 message bridge failed", result));
                else backend().htmlScriptError(state->node, revision, failure("WebView2 script failed", result));
            } else if (bridge) backend().htmlLoaded(state->node, revision);
            return S_OK;
        });
    auto hr = s->web->ExecuteScript(Unicode::toU16String(script).c_str(), completion.Get());
    if (FAILED(hr)) {
        if (bridge) loadError(s, failure("WebView2 message bridge failed", hr));
        else if (active(s)) backend().htmlScriptError(s->node, revision, failure("WebView2 script failed", hr));
    }
}
void navigate(const S& s) {
    if (!active(s) || !s->web) return;
    auto request = backend().htmlRequest(s->node);
    trace(request.isUrl ? "navigate URL" : "navigate inline HTML");
    s->web->Stop();
    ++s->epoch;
    s->navigation = 0;
    s->revision = request.revision;
    s->htmlInline = !request.isUrl;
    ComPtr<ICoreWebView2Settings> settings;
    auto hr = s->web->get_Settings(&settings);
    if (SUCCEEDED(hr)) hr = settings->put_IsWebMessageEnabled(!request.isUrl);
    if (SUCCEEDED(hr)) {
        auto content = Unicode::toU16String(request.content);
        hr = request.isUrl ? s->web->Navigate(content.c_str()) : s->web->NavigateToString(content.c_str());
    }
    if (FAILED(hr)) loadError(s, failure("WebView2 navigation failed", hr));
}
HRESULT installHandlers(const S& s) {
    Weak weak = s;
    auto hr = s->web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
        [weak](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
            auto state = lock(weak);
            if (!state) return S_OK;
            CoString uri;
            args->get_Uri(&uri.value);
            UINT64 id = 0;
            args->get_NavigationId(&id);
            trace("navigation starting: " + std::to_string(id) + " uri " + uriKind(uri.value));
            if (state->navigation != id) {
                // Only the navigation started by NavigateToString is trusted,
                // not subsequent navigations initiated by the document.
                if (state->navigation) state->htmlInline = false;
                ++state->epoch;
                state->navigation = id;
                backend().htmlNavigationStarted(state->node, state->revision);
            }
            state->htmlInline = state->htmlInline && inlineUri(uri.value);
            return S_OK;
        }).Get(), &s->starting);
    if (FAILED(hr)) return hr;
    s->hasStarting = true;
    hr = s->web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
        [weak](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
            auto state = lock(weak);
            if (!state) return S_OK;
            UINT64 id = 0;
            args->get_NavigationId(&id);
            trace("navigation completed: " + std::to_string(id) + " expected " + std::to_string(state->navigation));
            if (state->navigation != id) return S_OK;
            BOOL success = FALSE;
            args->get_IsSuccess(&success);
            if (!success) {
                COREWEBVIEW2_WEB_ERROR_STATUS error{};
                args->get_WebErrorStatus(&error);
                loadError(state, "WebView2 load failed (status " + std::to_string(int(error)) + ")");
                return S_OK;
            }
            CoString uri;
            state->web->get_Source(&uri.value);
            trace(std::string("navigation source: ") + uriKind(uri.value));
            state->htmlInline = state->htmlInline && inlineUri(uri.value);
            if (state->htmlInline)
                evaluate(state, "window.klickkit = Object.freeze({postMessage: value => window.chrome.webview.postMessage(String(value))}); void 0;", true);
            else backend().htmlLoaded(state->node, state->revision);
            return S_OK;
        }).Get(), &s->completed);
    if (FAILED(hr)) return hr;
    s->hasCompleted = true;
    hr = s->web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
        [weak](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
            auto state = lock(weak);
            trace("message received");
            if (!state || !state->htmlInline) return S_OK;
            CoString uri, message;
            if (SUCCEEDED(args->get_Source(&uri.value)) && inlineUri(uri.value) &&
                SUCCEEDED(args->TryGetWebMessageAsString(&message.value)) && message.value)
                backend().htmlMessage(state->node, state->revision, Unicode::toUtf8String(message.value));
            return S_OK;
        }).Get(), &s->message);
    if (FAILED(hr)) return hr;
    s->hasMessage = true;
    hr = s->web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
        [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
            return args->put_Handled(TRUE);
        }).Get(), &s->popup);
    if (SUCCEEDED(hr)) s->hasPopup = true;
    return hr;
}
void initFailed(const S& s, std::string message) {
    if (!active(s)) return;
    trace(message);
    s->initializing = false;
    s->revision = backend().htmlRequest(s->node).revision;
    loadError(s, std::move(message));
}
void initialize(const S& s) {
    // WebView2 requires an STA. No COM or browser runtime initialization takes
    // place until an application actually creates its first HtmlView.
    trace("initializing");
    static thread_local Apartment apartment;
    if (FAILED(apartment.result)) {
        initFailed(s, failure("WebView2 needs an STA UI thread", apartment.result));
        return;
    }
    std::wstring folder;
    try { folder = userDataFolder(); }
    catch (const std::exception& e) { initFailed(s, e.what()); return; }
    s->initializing = true;
    Weak weak = s;
    auto environment = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
        [weak](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
            trace("environment completed: " + std::to_string(long(result)));
            auto state = lock(weak);
            if (!state) return S_OK;
            if (FAILED(result) || !env) {
                initFailed(state, failure("WebView2 Runtime unavailable", result));
                return S_OK;
            }
            auto completed = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [weak](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
                    trace("controller completed: " + std::to_string(long(result)));
                    auto s = lock(weak);
                    if (!s) { if (controller) controller->Close(); return S_OK; }
                    if (FAILED(result) || !controller) {
                        initFailed(s, failure("WebView2 controller creation failed", result));
                        return S_OK;
                    }
                    s->controller = controller;
                    auto hr = controller->get_CoreWebView2(&s->web);
                    if (SUCCEEDED(hr)) hr = installHandlers(s);
                    if (FAILED(hr)) {
                        auto* node = s->node;
                        close(s);
                        s->node = node;
                        s->hasStarting = s->hasCompleted = s->hasMessage = s->hasPopup = false;
                        initFailed(s, failure("WebView2 setup failed", hr));
                        return S_OK;
                    }
                    s->initializing = false;
                    updateHost(s);
                    navigate(s);
                    return S_OK;
                });
            auto hr = env->CreateCoreWebView2Controller(state->host, completed.Get());
            if (FAILED(hr)) initFailed(state, failure("WebView2 controller creation failed", hr));
            return S_OK;
        });
    auto hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, folder.c_str(), nullptr, environment.Get());
    if (FAILED(hr)) initFailed(s, failure("WebView2 Runtime unavailable; install the Microsoft Edge WebView2 Runtime", hr));
}
} // namespace

bool KKWin32::supportsHtmlView() const { return true; }
void KKWin32::navigateHtml(HtmlView* node) {
    auto hwnd = static_cast<HWND>(node->nativeWnd);
    auto s = lookup(hwnd);
    if (!s) {
        s = std::make_shared<State>();
        s->host = hwnd;
        s->node = node;
        states.emplace(hwnd, s);
    }
    if (s->web) navigate(s);
    else if (!s->initializing) initialize(s);
}
void KKWin32::executeHtmlScript(HtmlView* node, const std::string& script) {
    if (auto s = lookup(static_cast<HWND>(node->nativeWnd))) evaluate(s, script);
}
void win32HtmlHostMessage(HWND hwnd, UINT message) {
    auto s = lookup(hwnd);
    if (!s) return;
    switch (message) {
    case WM_SIZE: case WM_WINDOWPOSCHANGED: case WM_SHOWWINDOW:
        updateHost(s);
        break;
    case WM_SETFOCUS:
        if (s->controller) s->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        break;
    case WM_DESTROY: case WM_NCDESTROY:
        states.erase(hwnd);
        close(s);
        break;
    }
}
bool win32IsHtmlWindow(HWND hwnd) {
    for (; hwnd; hwnd = GetParent(hwnd))
        if (states.contains(hwnd)) return true;
    return false;
}
#endif
