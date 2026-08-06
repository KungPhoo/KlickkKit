#include "kk_win32.h"
#include <Windows.h>
#include <commctrl.h>
#include <unordered_map>
#undef min
#undef max
#include <algorithm>

#if _MSC_VER
    #pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

#define ID_COMMAND_FROM_BUTTON 10121

namespace KK_WIN32 {

// KKWin32::instance()->setText(node, KKWin32::toUtf8String(wstr.c_str()));


int win32LastError() {
    LPVOID msgBuf;
    DWORD err = GetLastError();
    FormatMessage(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        NULL, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        (LPTSTR)&msgBuf, 0, NULL);
    if (err != 0) {
        printf("Error: %s\n", (char*)msgBuf);
    }
    LocalFree(msgBuf);
    return int(err);
}


// set Window rect from Node coordinates
// the Node layout engine calculates each node's coordinates
void win32SetRect(HWND hwnd) {
    Node* node = reinterpret_cast<Node*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    Rect r     = node->rect(); // client area, relative to parent window (or desktop for root window)

    if (node->is<Dialog>()) {
        if (::IsZoomed(hwnd) || ::IsIconic(hwnd)) {
            return;
        }
    }
    r = node->rectGlobal();

    Rect outer = r;
    outer += node->nativeInsets();

    RECT currentRect;
    GetWindowRect(hwnd, &currentRect); // current outer rect, global to screen

    // Check if dimensions match
    if (currentRect.left != outer.origin.x
        || currentRect.top != outer.origin.y
        || currentRect.right - currentRect.left != outer.width()
        || currentRect.bottom - currentRect.top != outer.height()) {

        HWND hwndParent = GetParent(hwnd);
        if (hwndParent == NULL) {
            hwndParent = ::GetDesktopWindow();
        }
        RECT parentRect;
        GetWindowRect(hwndParent, &parentRect); // current outer rect, global to screen

        // Convert screen coordinates to parent window coordinates
        POINT topLeft     = { outer.left(), outer.top() };
        POINT bottomRight = { outer.right(), outer.bottom() };

        // Convert from screen to client coordinates of the parent window
        ScreenToClient(hwndParent, &topLeft);
        ScreenToClient(hwndParent, &bottomRight);
        outer = Rect { topLeft.x, topLeft.y, outer.width(), outer.height() };

        MoveWindow(hwnd, outer.origin.x, outer.origin.y, outer.size.x, outer.size.y, TRUE);
        std::cout << "moveWND " << node->id() << " @" << outer.origin.x << ", " << outer.origin.y << "\n";
    }
}


void win32SetAllRects(Node* tree) {
    if (tree->nativeWnd == nullptr) {
        return;
    }
    win32SetRect((HWND)tree->nativeWnd);
    for (auto* n : tree->children()) {
        win32SetAllRects(n);
    }
}

// Find the default font size for this dialog
Vec win32FontSizeOfWindow(HWND hwnd) {
    HFONT hFont = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);

    HDC hdc   = GetDC(hwnd);
    HFONT old = nullptr;
    if (hFont) {
        old = (HFONT)SelectObject(hdc, hFont);
    }

    TEXTMETRIC tm;
    GetTextMetrics(hdc, &tm);

    if (old) {
        SelectObject(hdc, old);
    }
    ReleaseDC(hwnd, hdc);

    return Vec { tm.tmAveCharWidth, tm.tmHeight };
}


// calculate insets once after creation and keep them
void win32CalcInsets(HWND hwnd, Node* nd) {
    // calculate nd->setInsets() from client area and bounding box of the window
    RECT wr;
    RECT cr;
    GetWindowRect(hwnd, &wr);
    GetClientRect(hwnd, &cr);

    POINT p { 0, 0 };
    ClientToScreen(hwnd, &p);

    Insets in {};
    in.top    = p.y - wr.top;
    in.left   = p.x - wr.left;
    in.bottom = wr.bottom - (p.y + cr.bottom);
    in.right  = wr.right - (p.x + cr.right);


    if (nd->is<Dialog>()) {
        // add some extra padding
        Vec fontSz = win32FontSizeOfWindow(hwnd);
        in.top += fontSz.x;
        in.left += fontSz.x;
        in.bottom += fontSz.x;
        in.right += fontSz.x;
    }
    if (nd->is<Group>()) {
        // the group client == window. Set the offsets manually.
        Vec fontSz = win32FontSizeOfWindow(hwnd);
        in.top += fontSz.y + 1;
        in.left += fontSz.x;
        in.bottom += fontSz.x;
        in.right += fontSz.x;
    }

    KKWin32::instance()->setNativeInsets(nd, in);
}


LRESULT CALLBACK win32WinProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    Node* node = reinterpret_cast<Node*>(GetWindowLongPtr(hWnd, GWLP_USERDATA));

    if (node == nullptr) {
        return DefWindowProcW(hWnd, Msg, wParam, lParam);
    }

    switch (Msg) {
    case WM_MOVE:
        if (node->is<Dialog>()) {
            Vec newPos { int(LOWORD(lParam)), int(HIWORD(lParam)) };
            KKWin32::instance()->setOrigin(node->as<Dialog>(), newPos);
        }
        break;

    case WM_SIZE: {
        if (node->is<Dialog>()) {

            RECT rect { 0, 0, 0, 0 };
            ::GetWindowRect(hWnd, &rect);

            // rect.left   = 0;
            // rect.top    = 0;
            // rect.right  = 500;
            // rect.bottom = 500;

            Vec clientSize = { rect.right - rect.left, rect.bottom - rect.top };
            auto& inset    = node->nativeInsets();
            clientSize -= inset.size();

            KKWin32::instance()->setOrigin(node->as<Dialog>(), Vec { rect.left + inset.left, rect.top + inset.top });
            KKWin32::instance()->setSize(node, clientSize);


            win32SetRect(hWnd);


            node->as<Dialog>()->updateLayout();
            // ::LockWindowUpdate((HWND)node->nativeWnd);
            KKWin32::instance()->update(node, KlickKitNative::UM_Layout);
            // ::LockWindowUpdate(NULL);
        }

        break;
    }
    case WM_COMMAND: {
        HWND control = (HWND)lParam;
        if (control == NULL) {
            break;
        }
        node = reinterpret_cast<Node*>(GetWindowLongPtr(control, GWLP_USERDATA));
        if (node == nullptr) {
            break;
        }
        if (node->is<Button>()) {
            auto& cmd = node->as<Button>()->onClick;
            if (cmd) {
                cmd(node);
            }
        }
        if (node->is<Text>()) {
            const int code = HIWORD(wParam);

            if (code == EN_CHANGE) {
                // HWND child = reinterpret_cast<HWND>(lParam);
                // node       = reinterpret_cast<Node*>(GetWindowLongPtrW(child, GWLP_USERDATA));
                int len = GetWindowTextLengthW(control);
                std::wstring wstr(len, L'\0');
                GetWindowTextW(control, wstr.data(), len + 1);
                KKWin32::instance()->setText(node, KKWin32::toUtf8String(wstr.c_str()));

                auto& cmd = node->as<Text>()->onTextChange;
                if (cmd) {
                    cmd(node->as<Text>());
                }
            }
        }

    } break;
    }


    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

void win32RegisterWindowClasses() {

    static bool done = false;
    if (done) {
        return;
    }
    done = true;

    // Enables a set of common controls. listview, treeview etc.
#pragma comment(lib, "Comctl32.lib")
    INITCOMMONCONTROLSEX icex {};
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC  = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icex);

    WNDCLASSEXW wc {};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = win32WinProc;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW); // COLOR_WINDOW:white
    wc.lpszClassName = L"KlickKitDialog";
    RegisterClassExW(&wc);
    wc.lpszClassName = L"KlickKitContainer";
    RegisterClassExW(&wc);
}

HWND win32CreateWindow(Node* nd) {
    if (!nd) {
        return GetDesktopWindow();
    }

    struct WindowDesc {
        const wchar_t* className  = L"";
        const wchar_t* windowName = L"";
        DWORD style               = WS_CHILD | WS_VISIBLE;
        DWORD exStyle             = 0;
    };
    WindowDesc desc {};

    HMENU hmenu = NULL;

    if (nd == nullptr) {
        // desktop
    } else if (nd->is<Dialog>()) {
        // dialog main window
        desc = WindowDesc { L"KlickKitDialog", L"", WS_OVERLAPPEDWINDOW /*| WS_CLIPCHILDREN */, 0 };
    } else if (nd->is<Group>()) {
        // group box
        desc = WindowDesc { WC_BUTTONW, L"", WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 0 };
    } else if (nd->is<Label>()) {
        // text label (multiline)
        desc = WindowDesc { WC_STATICW, L"", WS_CHILD | WS_VISIBLE | SS_LEFT, 0 };
    } else if (nd->is<Text>()) {
        // text input. Has wnd->multiline
        DWORD style = WS_TABSTOP | WS_CHILD | WS_VISIBLE | WS_BORDER;
        if (nd->as<Text>()->multiline) {
            style |= ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL;
        } else {
            style |= ES_AUTOHSCROLL;
        }
        desc = WindowDesc { WC_EDITW, L"", style, WS_EX_CLIENTEDGE };
    } else if (nd->is<Button>()) {
        // has onClicked()
        desc = WindowDesc { WC_BUTTONW, L"", WS_TABSTOP | WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0 };
        // command id
        hmenu = (HMENU)ID_COMMAND_FROM_BUTTON;
    } else if (nd->is<Container>()) {
        // invisible container. Group etc. inherit from this!
        desc = WindowDesc { L"KlickKitContainer", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0 };
    }

    // make the dialog window the parent window. Only this way we get child window messages.
    HWND parent = NULL;
    if (nd->parent()) {
        parent = (HWND)nd->parentRoot()->nativeWnd;
    }
    HWND hwnd = CreateWindowExW(
        desc.exStyle,
        desc.className,
        desc.windowName,
        desc.style,
        0, 0, 0, 0,
        parent,
        hmenu,
        GetModuleHandleW(nullptr),
        nullptr);

    if (!hwnd) {
        win32LastError();
        return nullptr;
    }

    nd->nativeWnd = hwnd;

    // store pointer to Node
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(nd));


    static HFONT hDlgFont = NULL;
    if (hDlgFont == NULL) {

        // Source - https://stackoverflow.com/a/6057761
        // Posted by Cody Gray, modified by community. See post 'Timeline' for change history
        // Retrieved 2026-08-06, License - CC BY-SA 4.0

        // Get the system message box font
        NONCLIENTMETRICSW ncm;
        ncm.cbSize = sizeof(ncm);

        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, ncm.cbSize, &ncm, 0);
        hDlgFont = CreateFontIndirectW(&(ncm.lfMessageFont));
    }
    if (hDlgFont != NULL) {
        // Set the dialog to use the system message box font
        SendMessageW(hwnd, WM_SETFONT, (WPARAM)hDlgFont, MAKELPARAM(FALSE, 0));
    }


    win32SetRect(hwnd);
    win32CalcInsets(hwnd, nd);


    return hwnd;
}


// process message, yield to Nodes, return false when dialog was closed.
bool win32ProcessMessage(MSG& msg) {
    Node* node = reinterpret_cast<Node*>(GetWindowLongPtr(msg.hwnd, GWLP_USERDATA));
    // process message (resize widget, set text, ...)
    return true;
}

// set the native pointer to Win32 before main()
struct InitOnStart {
    InitOnStart() { native = KKWin32::instance(); }
} gInitOnstart;

KKWin32* KKWin32::instance() {
    static KKWin32 win32Instance {}; // HACK: instantiate native machine
    return &win32Instance;
}

bool KKWin32::onInit() {
    win32RegisterWindowClasses();
    return true;
}

// this is the main dialog routine. It locks until the dialog gets closed.
bool KKWin32::showDialog(Dialog* dialog) {

    auto tree = dialog->childrenTree();

    for (Node* node : tree) {
        HWND hwnd = win32CreateWindow(node);
        if (hwnd != NULL) {
            update(node, UM_Text);
        }
    }
    if (dialog->nativeWnd == nullptr) {
        return false; // creation failed
    }


    ShowWindow((HWND)dialog->nativeWnd, SW_SHOW);
    UpdateWindow((HWND)dialog->nativeWnd);


    Vec minSize = dialog->layoutMinSize();
    dialog->setSize(Vec { std::max(minSize.x, dialog->size().x), std::max(minSize.y, dialog->size().y) });
    dialog->updateLayout();


    // ::LockWindowUpdate((HWND)node->nativeWnd);
    KKWin32::instance()->update(dialog, KlickKitNative::UM_Layout);



    MSG msg {};
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return true;
}

// Update Win32 control to reflect Node data
void KKWin32::update(Node* n, KlickKitNative::UpdateMask updateWhat) {
    if (n == nullptr || n->nativeWnd == nullptr) {
        return;
    }
    HWND hwnd = (HWND)n->nativeWnd;

    switch (updateWhat) {
    case UM_Layout:
        win32SetAllRects(n);
        break;
    case UM_Size:
        ::InvalidateRect((HWND)n->parentRoot()->nativeWnd, NULL, TRUE);

        win32SetRect(hwnd);
        break;
    case UM_Text: {
        auto wcs = toU16String(n->text());
        SendMessageW(hwnd, WM_SETTEXT, NULL, LPARAM(wcs.c_str()));
        break;
    }
    case UM_Visible: {
        bool show = n->visible(true);

        if ((::IsWindowVisible(hwnd) != 0) != show) {
            ::ShowWindow(hwnd, show ? SW_SHOW : SW_HIDE);
        }
        break;
    }
    case UM_Enabled: {
        bool enable = n->enabled(true);
        if ((::IsWindowEnabled(hwnd) != 0) != enable) {
            ::EnableWindow(hwnd, enable ? TRUE : FALSE);
        }


        break;
    }
    }
}





// UTF8 <-> LPCTSTR
static char32_t parseNextUtf8(const char*& utf8) {
    char32_t codepoint = 0;
    if (static_cast<unsigned char>(static_cast<unsigned char>(*utf8)) < 0x80) {
        // 1-byte sequence (ASCII)
        codepoint = static_cast<unsigned char>(*utf8);
        ++utf8;
    } else if ((static_cast<unsigned char>(*utf8) & 0xE0) == 0xC0) {
        // 2-byte sequence
        codepoint = static_cast<unsigned char>(*utf8) & 0x1F;
        ++utf8;
        if ((static_cast<unsigned char>(*utf8) & 0xC0) != 0x80) {
            return 0;
        } // Invalid UTF-8 sequence
        codepoint = (codepoint << 6) | (static_cast<unsigned char>(*utf8) & 0x3F);
        ++utf8;
    } else if ((static_cast<unsigned char>(*utf8) & 0xF0) == 0xE0) {
        // 3-byte sequence
        codepoint = static_cast<unsigned char>(*utf8) & 0x0F;
        ++utf8;
        for (int i = 0; i < 2; ++i) {
            if ((static_cast<unsigned char>(*utf8) & 0xC0) != 0x80) {
                return 0;
            } // Invalid UTF-8 sequence
            codepoint = (codepoint << 6) | (static_cast<unsigned char>(*utf8) & 0x3F);
            ++utf8;
        }
    } else if ((static_cast<unsigned char>(*utf8) & 0xF8) == 0xF0) {
        // 4-byte sequence
        codepoint = static_cast<unsigned char>(*utf8) & 0x07;
        ++utf8;
        for (int i = 0; i < 3; ++i) {
            if ((static_cast<unsigned char>(*utf8) & 0xC0) != 0x80) {
                return 0;
            } // Invalid UTF-8 sequence
            codepoint = (codepoint << 6) | (static_cast<unsigned char>(*utf8) & 0x3F);
            ++utf8;
        }
    } else {
        if (*utf8 != '\0') {
            ++utf8;
        }
        return 0; // Invalid UTF-8 sequence
    }

    return codepoint;
}


// convert UCS-16 string to utf8 string
std::string KKWin32::toUtf8String(const wchar_t* str) {
    if (!str) {
        return std::string();
    }

    std::string utf8;
    while (*str) {
        char32_t codepoint;

        // Decode UTF-16 to codepoint
        if (*str >= 0xD800 && *str <= 0xDBFF) { // High surrogate
            char16_t high = *str++;
            if (*str >= 0xDC00 && *str <= 0xDFFF) { // Low surrogate
                char16_t low = *str++;
                codepoint    = 0x10000 + ((high - 0xD800) << 10) + (low - 0xDC00);
            } else {
                return ""; // Invalid UTF-16 sequence
            }
        } else {
            codepoint = char32_t(*str++);
        }
        // Encode codepoint to UTF-8
        if (codepoint <= 0x7F) {
            utf8.push_back(static_cast<char>(codepoint));
        } else if (codepoint <= 0x7FF) {
            utf8.push_back(0xC0 | ((codepoint >> 6) & 0x1F));
            utf8.push_back(0x80 | (codepoint & 0x3F));
        } else if (codepoint <= 0xFFFF) {
            utf8.push_back(0xE0 | ((codepoint >> 12) & 0x0F));
            utf8.push_back(0x80 | ((codepoint >> 6) & 0x3F));
            utf8.push_back(0x80 | (codepoint & 0x3F));
        } else if (codepoint <= 0x10FFFF) {
            utf8.push_back(0xF0 | ((codepoint >> 18) & 0x07));
            utf8.push_back(0x80 | ((codepoint >> 12) & 0x3F));
            utf8.push_back(0x80 | ((codepoint >> 6) & 0x3F));
            utf8.push_back(0x80 | (codepoint & 0x3F));
        }
    }
    return utf8;
}

// convert utf8 string to UCS-16 string
std::wstring KKWin32::toU16String(const char* utf8String) {
    std::wstring result;
    size_t len = strlen(utf8String);
    if (result.capacity() < len) {
        result.reserve(len);
    }

    while (*utf8String != 0) {
        char32_t codepoint = parseNextUtf8(utf8String);
        if (codepoint == 0) {
            codepoint = U'?';
        }

        if (codepoint <= 0xFFFF) {
            // Directly store BMP characters
            result.push_back(static_cast<char16_t>(codepoint));
        } else if (codepoint <= 0x10FFFF) {
            // Convert to surrogate pair
            codepoint -= 0x10000;
            result.push_back(static_cast<char16_t>((codepoint >> 10) + 0xD800)); // High surrogate
            result.push_back(static_cast<char16_t>((codepoint & 0x3FF) + 0xDC00)); // Low surrogate
        } else {
            codepoint = U'?';
        }
    }
    return result;
}
};
