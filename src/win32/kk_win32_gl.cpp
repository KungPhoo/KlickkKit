#include "kk_win32.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <GL/gl.h>
#include <algorithm>
#include <cstdio>
#include <memory>
#include <unordered_map>
#include "unicode.h"
#include "kk_win32_gl.h"
#undef min
#undef max
#include "wgl_pixel_format.h"

namespace {
// WGL_ARB_pixel_format / WGL_ARB_create_context. Keep the public KlickKit
// headers free of GL/WGL headers and don't require a third-party loader.
constexpr int numberFormats = 0x2000;
constexpr int drawToWindow = 0x2001, supportGL = 0x2010, doubleBuffer = 0x2011;
constexpr int pixelType = 0x2013, typeRGBA = 0x202B, colorBits = 0x2014;
constexpr int depthBits = 0x2022, stencilBits = 0x2023;
constexpr int sampleBuffers = 0x2041, samples = 0x2042;
constexpr int contextMajor = 0x2091, contextMinor = 0x2092;
constexpr int profileMask = 0x9126, coreProfile = 0x00000001;
using ChooseFormat = BOOL (WINAPI*)(HDC, const int*, const FLOAT*, UINT, int*, UINT*);
using CreateContext = HGLRC (WINAPI*)(HDC, HGLRC, const int*);
using GetFormatAttrib = BOOL (WINAPI*)(HDC, int, int, UINT, const int*, int*);

template<class T> T extension(const char* name) {
    auto proc = wglGetProcAddress(name);
    auto value = reinterpret_cast<std::intptr_t>(proc);
    return value == 0 || value == 1 || value == 2 || value == 3 || value == -1
        ? nullptr : reinterpret_cast<T>(proc);
}

struct CurrentContext {
    HDC dc = wglGetCurrentDC();
    HGLRC rc = wglGetCurrentContext();
    ~CurrentContext() { wglMakeCurrent(dc, rc); }
};
struct Context {
    HWND window = nullptr;
    HDC dc = nullptr;
    HGLRC rc = nullptr;
    bool initialized = false;
    bool destroying = false;
    ~Context() {
        if (rc) {
            if (wglGetCurrentContext() == rc) wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(rc);
        }
        if (dc && window) ReleaseDC(window, dc);
    }
};
struct Bootstrap {
    Context context;
    ~Bootstrap() {
        HWND hwnd = context.window;
        if (context.rc) {
            if (wglGetCurrentContext() == context.rc) wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(context.rc);
            context.rc = nullptr;
        }
        if (context.dc && hwnd) ReleaseDC(hwnd, context.dc);
        context.dc = nullptr;
        if (hwnd) DestroyWindow(hwnd);
    }
};
std::unordered_map<KK::OpenGLView*, std::unique_ptr<Context>> contexts;
std::unordered_map<KK::OpenGLView*, std::string> errors;

PIXELFORMATDESCRIPTOR descriptor(int depth, int stencil) {
    PIXELFORMATDESCRIPTOR p {};
    p.nSize = sizeof(p);
    p.nVersion = 1;
    p.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    p.iPixelType = PFD_TYPE_RGBA;
    p.cColorBits = 32;
    p.cDepthBits = static_cast<BYTE>(depth);
    p.cStencilBits = static_cast<BYTE>(stencil);
    p.iLayerType = PFD_MAIN_PLANE;
    return p;
}
void require(bool ok, const char* text) {
    if (!ok) throw std::runtime_error(text);
}

// ARB pixel format attributes describe the actual depth/stencil bits per
// sample. The legacy PIXELFORMATDESCRIPTOR may describe only the single-
// sample buffers and is not authoritative for an MSAA format.
std::optional<KK::detail::GLPixelFormat> queryARBFormat(
        HDC dc, int index, GetFormatAttrib getAttrib) {
    if (!getAttrib || index <= 0) return std::nullopt;
    PIXELFORMATDESCRIPTOR pfd {};
    // Extended non-displayable formats can't be assigned to an HWND.
    if (!DescribePixelFormat(dc, index, sizeof(pfd), &pfd)) return std::nullopt;

    const int attrs[] {drawToWindow, supportGL, doubleBuffer, pixelType,
                       colorBits, depthBits, stencilBits};
    int values[7] {};
    if (!getAttrib(dc, index, 0, 7, attrs, values)) return std::nullopt;

    // Query multisample attributes separately: drivers that do not support
    // WGL_ARB_multisample can still provide the basic ARB format attributes.
    const int multisampleAttrs[] {sampleBuffers, samples};
    int msaa[2] {};
    int actualSamples = 0;
    if (getAttrib(dc, index, 0, 2, multisampleAttrs, msaa) && msaa[0] > 0)
        actualSamples = std::max(0, msaa[1]);
    return KK::detail::GLPixelFormat {index, values[5], values[6], actualSamples,
        values[0] != 0 && values[1] != 0 && values[2] != 0 &&
        values[3] == typeRGBA && values[4] >= 24};
}

std::optional<KK::detail::GLPixelFormat> queryLegacyFormat(HDC dc, int index) {
    PIXELFORMATDESCRIPTOR pfd {};
    if (index <= 0 || !DescribePixelFormat(dc, index, sizeof(pfd), &pfd))
        return std::nullopt;
    constexpr DWORD required = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    return KK::detail::GLPixelFormat {index, pfd.cDepthBits, pfd.cStencilBits, 0,
        (pfd.dwFlags & required) == required && pfd.iPixelType == PFD_TYPE_RGBA &&
        pfd.cColorBits >= 24};
}

std::unique_ptr<Context> create(KK::OpenGLView* view) {
    require(view->majorVersion >= 1 && view->minorVersion >= 0 &&
            view->depthBits >= 0 && view->depthBits <= 255 &&
            view->stencilBits >= 0 && view->stencilBits <= 255 && view->samples >= 0,
            "Invalid OpenGL context settings");
    CurrentContext restore;
    // WGL extensions can only be obtained with a current context. Use a
    // hidden scratch window so the real HWND's pixel format is set once.
    Bootstrap bootstrap;
    auto& tmp = bootstrap.context;
    tmp.window = CreateWindowExW(0, L"KlickKitOpenGLView", L"", WS_POPUP,
        0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(tmp.window != nullptr, "Cannot create WGL bootstrap window");
    tmp.dc = GetDC(tmp.window);
    auto p = descriptor(24, 8);
    int pf = ChoosePixelFormat(tmp.dc, &p);
    require(tmp.dc && pf && SetPixelFormat(tmp.dc, pf, &p), "Cannot set WGL bootstrap pixel format");
    tmp.rc = wglCreateContext(tmp.dc);
    require(tmp.rc && wglMakeCurrent(tmp.dc, tmp.rc), "Cannot activate WGL bootstrap context");

    auto choose = extension<ChooseFormat>("wglChoosePixelFormatARB");
    auto createContext = extension<CreateContext>("wglCreateContextAttribsARB");
    auto getAttrib = extension<GetFormatAttrib>("wglGetPixelFormatAttribivARB");

    auto result = std::make_unique<Context>();
    result->window = static_cast<HWND>(view->nativeWnd);
    result->dc = GetDC(result->window);
    require(result->dc != nullptr, "Cannot acquire OpenGL window DC");
    using KK::detail::GLPixelFormat;
    using KK::detail::meetsRequirements;
    std::optional<GLPixelFormat> selected;

    auto inspectARB = [&](int index) {
        return queryARBFormat(result->dc, index, getAttrib);
    };
    auto inspectExisting = [&](int index) {
        auto actual = inspectARB(index);
        return actual ? actual : queryLegacyFormat(result->dc, index);
    };
    auto apply = [&](int index) {
        PIXELFORMATDESCRIPTOR pfd {};
        if (!DescribePixelFormat(result->dc, index, sizeof(pfd), &pfd)) return false;
        // SetPixelFormat uses the format index; the PFD is for metafile
        // bookkeeping. Do not reject an ARB format based on its legacy fields.
        if (SetPixelFormat(result->dc, index, &pfd)) return true;
        require(GetPixelFormat(result->dc) == 0,
                "OpenGL window pixel format was set despite SetPixelFormat failure");
        return false;
    };

    if (const int existing = GetPixelFormat(result->dc)) {
        selected = inspectExisting(existing);
        require(selected && meetsRequirements(*selected, view->depthBits, view->stencilBits),
                "Existing OpenGL pixel format does not meet requested depth/stencil requirements");
    } else {
        if (choose && getAttrib) {
            int total = 0;
            const int attr = numberFormats;
            if (!getAttrib(result->dc, 1, 0, 1, &attr, &total) || total <= 0)
                total = DescribePixelFormat(result->dc, 1, 0, nullptr);
            total = std::max(1, total);
            auto candidates = [&](int count) {
                std::vector<int> attrs {drawToWindow, 1, supportGL, 1, doubleBuffer, 1,
                    pixelType, typeRGBA, colorBits, 24, depthBits, view->depthBits,
                    stencilBits, view->stencilBits};
                if (count > 0) attrs.insert(attrs.end(), {sampleBuffers, 1, samples, count});
                attrs.push_back(0);
                // Ask for all matching candidates. The best-looking candidate
                // may not be usable for this window; try the others before
                // reducing MSAA. The zero pass is filtered to non-MSAA formats.
                std::vector<int> formats(static_cast<std::size_t>(total));
                UINT found = 0;
                if (!choose(result->dc, attrs.data(), nullptr, static_cast<UINT>(formats.size()),
                            formats.data(), &found)) return std::vector<int>{};
                formats.resize(std::min(formats.size(), static_cast<std::size_t>(found)));
                return formats;
            };
            selected = KK::detail::selectWGLFormat(view->samples, view->depthBits,
                                                   view->stencilBits, candidates, inspectARB, apply);
        }

        // Old drivers (or rejected ARB formats) can still support an ordinary
        // single-sample format. Preserve the requested depth and stencil bits.
        if (!selected) {
            p = descriptor(view->depthBits, view->stencilBits);
            const int legacy = ChoosePixelFormat(result->dc, &p);
            auto format = inspectExisting(legacy);
            if (format && format->samples == 0 &&
                meetsRequirements(*format, view->depthBits, view->stencilBits) && apply(legacy))
                selected = format;
        }
        if (!selected) {
            throw std::runtime_error("No usable OpenGL pixel format (depth " +
                std::to_string(view->depthBits) + ", stencil " + std::to_string(view->stencilBits) +
                ", requested MSAA " + std::to_string(view->samples) + "; tried without MSAA as well)");
        }
    }
    KKWin32::instance()->setActualSamples(view, selected->samples);

    if (createContext) {
        std::vector<int> attrs {contextMajor, view->majorVersion, contextMinor, view->minorVersion};
        if (view->majorVersion > 3 || (view->majorVersion == 3 && view->minorVersion >= 2))
            attrs.insert(attrs.end(), {profileMask, coreProfile});
        attrs.push_back(0);
        result->rc = createContext(result->dc, nullptr, attrs.data());
    } else if (view->majorVersion < 3) {
        result->rc = wglCreateContext(result->dc);
    }
    require(result->rc != nullptr, "Requested OpenGL version is unavailable");
    require(wglMakeCurrent(result->dc, result->rc), "Cannot make OpenGL context current");
    int major = 0, minor = 0;
    const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    require(version && std::sscanf(version, "%d.%d", &major, &minor) == 2 &&
            (major > view->majorVersion || (major == view->majorVersion && minor >= view->minorVersion)),
            "Driver returned an insufficient OpenGL version");
    return result;
}
}

void* KKWin32::glProcAddress(const char* name) {
    auto proc=extension<PROC>(name);
    if (!proc) if (auto module=GetModuleHandleW(L"opengl32.dll")) proc=GetProcAddress(module,name);
    return reinterpret_cast<void*>(proc);
}

void KKWin32::makeGLCurrent(KK::OpenGLView* view) {
    if (auto error = errors.find(view); error != errors.end())
        throw std::runtime_error(error->second);
    try {
        auto it = contexts.find(view);
        if (it == contexts.end()) {
            auto context = create(view);
            it = contexts.emplace(view, std::move(context)).first;
        }
        auto& context = *it->second;
        require(wglMakeCurrent(context.dc, context.rc), "Cannot activate OpenGL context");
        if (!context.initialized) {
            context.initialized = true;
            auto init = view->onGLInit;
            if (init) init(view);
        }
    } catch (const std::exception& e) {
        errors[view] = e.what();
        throw;
    } catch (...) {
        errors[view] = "OpenGL initialization callback failed";
        throw std::runtime_error(errors[view]);
    }
}

void KKWin32::destroyGL(KK::OpenGLView* view) noexcept {
    errors.erase(view);
    auto it = contexts.find(view);
    if (it == contexts.end() || it->second->destroying) return;
    auto& state = *it->second;
    state.destroying = true;
    HDC previousDC = wglGetCurrentDC();
    HGLRC previousRC = wglGetCurrentContext();
    if (wglMakeCurrent(state.dc, state.rc) && state.initialized) {
        try {
            auto callback = view->onGLDestroy;
            if (callback) callback(view);
        } catch (...) {
            // Destructors cannot propagate user callback exceptions.
        }
    }
    const bool wasCurrent = previousRC == state.rc;
    wglMakeCurrent(nullptr, nullptr);
    contexts.erase(view);
    if (!wasCurrent && previousRC) wglMakeCurrent(previousDC, previousRC);
}

void win32PaintGL(KK::OpenGLView* view, HDC paintDC) noexcept {
    CurrentContext restore;
    try {
        KKWin32::instance()->makeGLCurrent(view);
        auto it = contexts.find(view);
        if (it == contexts.end()) return;
        auto& state = *it->second;
        RECT rect {};
        GetClientRect(state.window, &rect);
        glViewport(0, 0, rect.right, rect.bottom);
        if (view->onGLPaint) {
            auto callback = view->onGLPaint;
            callback(view);
        } else {
            glClearColor(0.13f, 0.13f, 0.13f, 1.f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        }
        // A callback might have destroyed its native view.
        it = contexts.find(view);
        if (it != contexts.end()) {
            auto& current = *it->second;
            if (wglMakeCurrent(current.dc, current.rc)) SwapBuffers(current.dc);
        }
    } catch (const std::exception& e) {
        const auto text = KK::Unicode::toU16String(e.what());
        wglMakeCurrent(nullptr, nullptr);
        RECT rect {};
        if (view->nativeWnd) GetClientRect(static_cast<HWND>(view->nativeWnd), &rect);
        FillRect(paintDC, &rect, GetSysColorBrush(COLOR_BTNFACE));
        SetBkMode(paintDC, TRANSPARENT);
        DrawTextW(paintDC, text.c_str(), -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } catch (...) {
        // Never allow an exception to cross the native window procedure.
    }
}
