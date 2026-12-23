#include "kk_win32.h"

#ifndef _UNICODE
    #define _UNICODE // win32 Unicode - just to be sure
#endif
#ifndef UNICODE
    #define UNICODE
#endif

#include <Windows.h>
#include <WinUser.h>
// #include <Windowsx.h>

#include <commctrl.h>
#include <unordered_map>
#include <set>
#undef min
#undef max
#include <algorithm>

#include "unicode.h"

#if _MSC_VER
    #pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

#define ID_COMMAND_FROM_BUTTON 10121

// KKWin32::instance()->setText(node, KKWin32::toUtf8String(wstr.c_str()));

// win32 forward declarations
int win32LastError();
LRESULT CALLBACK win32WinProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
void win32RegisterWindowClasses();
HWND win32CreateWindow(Node* nd);
void win32SetRect(HWND hwnd);
void win32SetAllRects(Node* tree);
Vec win32FontSizeOfWindow(HWND hwnd);
Insets win32CalcClientInsets(HWND hwnd);
void win32CalcInsets(HWND hwnd, Node* nd);


LPCWSTR win32MessageStringW(UINT wm);
int win32LastError();



static HFONT win32GetDefaultFont() {
    static HFONT hDlgFont = NULL;
    if (hDlgFont == NULL) {
        // Get the system message box font
        NONCLIENTMETRICSW ncm { };
        ncm.cbSize = sizeof(ncm);

        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, ncm.cbSize, &ncm, 0);

        hDlgFont = CreateFontIndirectW(&ncm.lfMessageFont);
    }
    return hDlgFont;
}


// hack - the built-in group does not function as a parent window. We have to use our own and draw it manually.
static void win32PaintGroup(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);

    RECT rc;
    GetClientRect(hwnd, &rc);

    HFONT font    = win32GetDefaultFont(); // (HFONT) SendMessageW(hwnd, WM_GETFONT, 0, 0);
    HFONT oldFont = nullptr;
    if (font) {
        oldFont = (HFONT)SelectObject(hdc, font);
    }

    // Background
    FillRect(hdc, &rc, GetSysColorBrush(COLOR_BTNFACE));

    // Title
    wchar_t text[256];
    GetWindowTextW(hwnd, text, 256);
    text[255] = L'\0';

    SIZE sz { };
    GetTextExtentPoint32W(hdc, text, (int)wcslen(text), &sz);

    // Group box frame, with gap for the caption
    RECT frame = rc;
    frame.top += sz.cy / 2;

    DrawEdge(
        hdc,
        &frame,
        EDGE_ETCHED,
        BF_RECT);

    // Cover the frame behind the caption
    RECT rcaption = {
        8,
        0,
        8 + sz.cx + 6,
        sz.cy
    };

    FillRect(hdc, &rcaption, GetSysColorBrush(COLOR_BTNFACE));

    // Caption
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, GetSysColor(COLOR_BTNTEXT));

    DrawTextW(
        hdc,
        text,
        -1,
        &rcaption,
        DT_LEFT | DT_TOP | DT_SINGLELINE);
    if (oldFont) {
        SelectObject(hdc, oldFont);
    }
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK win32WinProc(HWND hwnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    Node* node = reinterpret_cast<Node*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    std::wstring nodeIdStringW;
    if (node) {
        nodeIdStringW = Unicode::toU16String(node->id());
    }
    // wprintf(L"%-16s %-16s %.8X %.8X\n", win32MessageStringW(Msg), nodeIdStringW.c_str(), int(wParam), int(lParam));

    if (node == nullptr) {
        return DefWindowProcW(hwnd, Msg, wParam, lParam);
    }

    // == mouse message ==
    auto mouseMsg = [&](int button, int wx, int wy) {
        POINT pt { };
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);

        HWND hwndKid = ChildWindowFromPoint(hwnd, pt);
        if (hwndKid == NULL) {
            return;
        }
        Node* kid = reinterpret_cast<Node*>(GetWindowLongPtr(hwndKid, GWLP_USERDATA));
        if (kid == nullptr) {
            return;
        }
        // to kid's client coordinates
        ClientToScreen(hwnd, &pt);
        ScreenToClient(hwndKid, &pt);

        // onMouseInput
        Node* inputKid = kid;
        while (inputKid != nullptr && !inputKid->onMouseInput) {
            inputKid = inputKid->parent();
        }
        if (inputKid != nullptr && inputKid->onMouseInput) {
            Node::MouseInput m { };

            auto mouseButton = [](int iButton) -> int {
                int q = VK_LBUTTON;
                switch (iButton) {
                case 2: q = VK_RBUTTON; break;
                case 3: q = VK_MBUTTON; break;
                }
                if (GetKeyState(q) & 0x80) {
                    return 1 << (iButton - 1);
                }
                return 0;
            };

            m.buttonBits = mouseButton(1) | mouseButton(2) | mouseButton(3);
            m.position   = { pt.x, pt.y };
            m.wheelDelta = { wx, wy }; // WHEEL_DELTA=120 per "click". Lower for smooth wheels.
            inputKid->onMouseInput(kid, &m);
        }
        // onClick
        if (button == -1 && kid->is<ImageBox>()) {
            ImageBox* ib = kid->as<ImageBox>();
            if (ib->onClick) {
                ib->onClick(kid);
            }
        }
    };


    // message handling (most of them are sent to the dialog - not the children
    switch (Msg) {
    case WM_MOVE:
        if (node->is<Dialog>()) {
            // for non-child windows, this is screen coordinates
            // Vec newPos { short(LOWORD(lParam)), short(HIWORD(lParam)) };
            RECT winR;
            GetWindowRect(hwnd, &winR);
            Vec newPos { winR.left + node->nativeInsets().left, winR.top + node->nativeInsets().top };
            KKWin32::instance()->setOrigin(node->as<Dialog>(), newPos);
        }
        break;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* pM = reinterpret_cast<MINMAXINFO*>(lParam);
        // pM->ptMax... contain the "want to have" coordinates, which we could, but don't limit here.

        // limit minimum size
        Vec minSz = node->layoutMinSize();
        // Vec minSz = node->minSize();
        minSz += node->nativeInsets().size();
        pM->ptMinTrackSize.x = minSz.x;
        pM->ptMinTrackSize.y = minSz.y;
        break;
    }
    case WM_SIZE: {
        if (node->is<Dialog>()) {

            RECT rect { 0, 0, 0, 0 };
            ::GetWindowRect(hwnd, &rect);

            Vec clientSize = { rect.right - rect.left, rect.bottom - rect.top };
            auto& inset    = node->nativeInsets();
            clientSize -= inset.size();

            if (clientSize != node->rect().size) {
                KKWin32::instance()->setOrigin(node->as<Dialog>(), Vec { rect.left + inset.left, rect.top + inset.top });
                KKWin32::instance()->setSize(node, clientSize);

                win32SetRect(hwnd);

                node->as<Dialog>()->updateLayout();
                KKWin32::instance()->update(node, KlickKitNative::UM_Layout);
            }
        }
        if (node->onResize) {
            node->onResize(node);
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
        } else if (node->is<Text>()) {
            const int code = HIWORD(wParam);

            if (code == EN_CHANGE) {
                // HWND child = reinterpret_cast<HWND>(lParam);
                // node       = reinterpret_cast<Node*>(GetWindowLongPtrW(child, GWLP_USERDATA));
                int len = GetWindowTextLengthW(control);
                std::wstring wstr(len, L'\0');
                GetWindowTextW(control, wstr.data(), len + 1);
                KKWin32::instance()->setText(node, Unicode::toUtf8String(wstr.c_str()));

                auto& cmd = node->as<Text>()->onChange;
                if (cmd) {
                    cmd(node->as<Text>());
                }
            }
        } else if (node->is<ComboBox>()) {
            const int code = HIWORD(wParam);

            if (code == CBN_SELCHANGE) {
                int index = (int)SendMessageW((HWND)lParam, (UINT)CB_GETCURSEL, (WPARAM)0, (LPARAM)0);
                KKWin32::instance()->setSelection(node->as<List>(), index);
                auto& cmd = node->as<List>()->onChange;
                if (cmd) {
                    cmd(node->as<List>());
                }
            }
        } else if (node->is<List>()) {
            const int code = HIWORD(wParam);

            if (code == LBN_SELCHANGE) {
                int index = (int)SendMessageW((HWND)lParam, (UINT)LB_GETCURSEL, (WPARAM)0, (LPARAM)0);
                KKWin32::instance()->setSelection(node->as<List>(), index);
                auto& cmd = node->as<List>()->onChange;
                if (cmd) {
                    cmd(node->as<List>());
                }
            }
        }
        break;
    }
    case WM_CLOSE: { // DefWindowProcW calls DestroyWindow
        if (node->is<Dialog>()) {
            if (node->as<Dialog>()->doesClose()) {
                DestroyWindow(hwnd);
            }
        }
        break;
    }

    case WM_DESTROY:
        return DefWindowProcW(hwnd, Msg, wParam, lParam);
        break;

    case WM_ACTIVATE:
        // Handle activation/deactivation
        if (LOWORD(wParam) == WA_INACTIVE) {
            if (node->is<Bubble>()) {
                // node->as<Dialog>->close();
                PostMessage(hwnd, WM_CLOSE, 0, 0);
            }
        }
        break;

    case WM_MOUSEMOVE:   mouseMsg(0, 0, 0); break;
    case WM_LBUTTONDOWN: mouseMsg(1, 0, 0); break;
    case WM_LBUTTONUP:   mouseMsg(-1, 0, 0); break;
    case WM_RBUTTONDOWN: mouseMsg(2, 0, 0); break;
    case WM_RBUTTONUP:   mouseMsg(-2, 0, 0); break;
    case WM_MBUTTONDOWN: mouseMsg(3, 0, 0); break;
    case WM_MBUTTONUP:   mouseMsg(-4, 0, 0); break;
    case WM_MOUSEWHEEL:  mouseMsg(0, 0, GET_WHEEL_DELTA_WPARAM(wParam)); break;
    case WM_MOUSEHWHEEL: mouseMsg(0, GET_WHEEL_DELTA_WPARAM(wParam), 0); break;


    case WM_PAINT:
        if (node->is<Group>()) {
            win32PaintGroup(hwnd);
            return 0;
        } else {
            return DefWindowProcW(hwnd, Msg, wParam, lParam);
        }



    default:
        return DefWindowProcW(hwnd, Msg, wParam, lParam);
        break;
    }

    return 0; // I handled this function
}

static void win32RegisterWindowClasses() {

    static bool done = false;
    if (done) {
        return;
    }
    done = true;

    // Enables a set of common controls. listview, treeview etc.
#pragma comment(lib, "Comctl32.lib")
    INITCOMMONCONTROLSEX icex { };
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC  = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icex);

    WNDCLASSEXW wc { };
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = win32WinProc;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW); // COLOR_WINDOW:white
    wc.lpszClassName = L"KlickKitDialog";
    RegisterClassExW(&wc);

    wc.lpszClassName = L"KlickKitBubble";
    RegisterClassExW(&wc);

    wc.lpszClassName = L"KlickKitContainer";
    // wc.hCursor       = LoadCursor(nullptr, IDC_HAND);
    // wc.hbrBackground = (HBRUSH)(COLOR_BTNHILIGHT); // COLOR_WINDOW:white
    RegisterClassExW(&wc);

    // the original groupbox is not a container Window. It's a button and should be placed side-by-side
    // with children. So we create our own container.
    wc.lpszClassName = L"KlickKitGroup";
    // wc.hbrBackground = (HBRUSH)(COLOR_WINDOWFRAME); // COLOR_WINDOW:white
    RegisterClassExW(&wc);
}



static HWND win32CreateWindow(Node* nd) {
    if (!nd) {
        return GetDesktopWindow();
    }

    struct WindowDesc {
        const wchar_t* className  = L"";
        const wchar_t* windowName = L"";
        DWORD style               = WS_CHILD;
        DWORD exStyle             = 0;
    };
    WindowDesc desc { };

    HMENU hmenu = NULL;

    // don't add WS_VISIBLE

    if (nd == nullptr) {
        // desktop
    } else if (nd->is<Bubble>()) {
        // menu like bubble window
        desc = WindowDesc { L"KlickKitBubble", L"", WS_POPUPWINDOW /*| WS_CLIPCHILDREN */, 0 };
    } else if (nd->is<Dialog>()) {
        // dialog main window
        desc = WindowDesc { L"KlickKitDialog", L"", WS_OVERLAPPEDWINDOW /*| WS_CLIPCHILDREN */, 0 };
    } else if (nd->is<Group>()) {
        // group box
        // desc = WindowDesc { WC_BUTTONW, L"", WS_CHILD | BS_GROUPBOX | WS_CLIPCHILDREN, 0 };
        desc = WindowDesc { L"KlickKitGroup", L"", WS_CHILD | WS_CLIPCHILDREN, 0 };
    } else if (nd->is<Label>()) {
        // text label (multiline)
        desc = WindowDesc { WC_STATICW, L"", WS_CHILD | SS_LEFT, 0 };
    } else if (nd->is<Text>()) {
        // text input. Has wnd->multiline
        DWORD style = WS_TABSTOP | WS_CHILD; // | WS_BORDER;
        if (nd->as<Text>()->multiline) {
            style |= ES_MULTILINE | ES_AUTOHSCROLL | ES_AUTOVSCROLL | WS_HSCROLL | WS_VSCROLL;
        } else {
            style |= ES_AUTOHSCROLL;
        }
        desc = WindowDesc { WC_EDITW, L"", style, 0 | WS_EX_CLIENTEDGE /* */ };
    } else if (nd->is<ComboBox>()) {
        // combo box
        desc = WindowDesc { WC_COMBOBOXW, L"", CBS_HASSTRINGS | CBS_DROPDOWNLIST | WS_CHILD | WS_OVERLAPPED, 0 };
    } else if (nd->is<List>()) {
        // list box
        desc = WindowDesc { WC_LISTBOXW, L"", LBS_HASSTRINGS | WS_VSCROLL | WS_CHILD | WS_OVERLAPPED, 0 };
    } else if (nd->is<ImageBox>()) {
        // bitmap label
        desc = WindowDesc { WC_STATICW, L"", WS_CHILD | SS_BITMAP | SS_REALSIZEIMAGE, 0 };

        // // bitmap image button (does not get WM_MOUSExxx messages)
        // desc = WindowDesc { WC_BUTTONW, L"", WS_TABSTOP | WS_CHILD  | BS_PUSHBUTTON | BS_BITMAP, 0 };
        // // command id
        // hmenu = (HMENU)ID_COMMAND_FROM_BUTTON;
    } else if (nd->is<Button>()) {
        // has onClicked()
        desc = WindowDesc { WC_BUTTONW, L"", WS_TABSTOP | WS_CHILD | BS_PUSHBUTTON, 0 };
        // command id
        hmenu = (HMENU)ID_COMMAND_FROM_BUTTON;
    } else if (nd->is<Container>()) {
        // invisible container. Group etc. inherit from this!
        desc = WindowDesc { L"KlickKitContainer", L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0 };
    } else {

        throw std::exception("Widget type is unknown");
    }

    if (nd->style().visible) {
        desc.style |= WS_VISIBLE;

        // TODO: DEBUG
        // desc.style |= WS_BORDER;
    }
    if (!nd->style().enabled) {
        desc.style |= WS_DISABLED;
    }

    // make the dialog window the parent window. Only this way we get child window messages.
    HWND parent = NULL;
    if (nd->parent()) {
        parent = (HWND)nd->parent()->nativeWnd;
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




    // store pointers between node and HWND
    nd->nativeWnd = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(nd));

    // SetWindowLongW(hwnd, -4 /*GWL_WNDPROC*/, reinterpret_cast<LONG_PTR>(win32WinProc));

    // put new child window to the top of the parent stack
    if (parent != NULL) {
        SetWindowPos(
            hwnd,
            HWND_TOP,
            0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE);
    }


    HFONT hDlgFont = win32GetDefaultFont();
    if (hDlgFont == NULL) {
        // Get the system message box font
        NONCLIENTMETRICSW ncm { };
        ncm.cbSize = sizeof(ncm);

        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, ncm.cbSize, &ncm, 0);

        hDlgFont = CreateFontIndirectW(&ncm.lfMessageFont);
    }
    if (hDlgFont != NULL) {
        // Set the dialog to use the system message box font
        SendMessageW(hwnd, WM_SETFONT, (WPARAM)hDlgFont, MAKELPARAM(FALSE, 0));
    }

    MoveWindow(hwnd, nd->rect().left(), nd->rect().top(), 100, 100, FALSE); // give it a size to get the insets
    win32CalcInsets(hwnd, nd);
    win32SetRect(hwnd);

    return hwnd;
}


static void win32CopyRect(const Rect& src, RECT* dst) {
    dst->left   = src.left();
    dst->top    = src.top();
    dst->right  = src.right();
    dst->bottom = src.bottom();
}
static void win32CopyRect(const RECT* src, Rect& dst) {
    dst.origin = { src->left, src->top };
    dst.size   = { src->right - src->left, src->bottom - src->top };
}

// MoveWindow to outer rectangle in screen coordinates
static void win32MoveWindow(Node* node, Rect outer) {
    HWND hwnd = (HWND)node->nativeWnd;
    // check if no move is required
    RECT windowRect;
    GetWindowRect(hwnd, &windowRect);
    Rect windowRectR;
    win32CopyRect(&windowRect, windowRectR);
    if (windowRectR == outer) {
        return;
    }

    // MoveWindow for child windows is relative to the parent's client area
    HWND hwndParent = GetParent(hwnd);
    if (hwndParent != NULL) {
        POINT parentScreen { 0, 0 };
        ClientToScreen(hwndParent, &parentScreen);
        outer -= Vec { parentScreen.x, parentScreen.y };
    } else {
        // DIALOG_INSET_HACK_SEE_ALSO_HERE
        Vec fontSz = win32FontSizeOfWindow(hwnd);
        outer += Vec { fontSz.x, fontSz.y + 1 };
    }


    MoveWindow(hwnd,
               outer.left(),
               outer.top(),
               outer.width(),
               outer.height(),
               FALSE /* no paint */);
}

// set Window rect from Node coordinates
// the Node layout engine calculates each node's coordinates
static void win32SetRect(HWND hwnd) {
    Node* node = reinterpret_cast<Node*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));

    if (node->is<Dialog>()) {
        if (::IsZoomed(hwnd) || ::IsIconic(hwnd)) {
            return;
        }
    }

    Rect inner = node->rectGlobal(); // client rect, global to screen
    Rect outer = inner;

    // TODO: when you setSize() in doesInit(), this is called for the whole layout repeatedly.
    if (node->is<ImageBox>()) {
        int pause = 1;
        // #error why repeated call?
    }

    // add insets
    outer += node->nativeInsets();
    win32MoveWindow(node, outer);
    return;
}


static void win32SetAllRects(Node* tree) {
    if (tree->nativeWnd == nullptr) {
        return;
    }

    HWND hwnd = (HWND)tree->nativeWnd;
    win32SetRect(hwnd);
    for (auto* n : tree->children()) {
        win32SetAllRects(n);
    }
}

// Find the default font size for this dialog
static Vec win32FontSizeOfWindow(HWND hwnd) {
    static Vec sz { };
    if (sz.y == 0) {

        HFONT hFont = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);

        HDC hdc   = GetDC(hwnd);
        HFONT old = nullptr;
        if (hFont) {
            old = (HFONT)SelectObject(hdc, hFont);
        }

        TEXTMETRICW tm;
        GetTextMetricsW(hdc, &tm);

        if (old) {
            SelectObject(hdc, old);
        }
        ReleaseDC(hwnd, hdc);
        sz = Vec { tm.tmAveCharWidth, tm.tmHeight };
    }
    return sz;
}


// calculate insets from GetWindowRect and GetClientRect
static Insets win32CalcClientInsets(HWND hwnd) {
    RECT wr;
    RECT cr;
    GetWindowRect(hwnd, &wr);
    GetClientRect(hwnd, &cr);

    POINT p { 0, 0 };
    ClientToScreen(hwnd, &p);
    OffsetRect(&cr, p.x, p.y); // client to screen

    Insets in { };
    in.top    = cr.top - wr.top;
    in.left   = cr.left - wr.left;
    in.bottom = wr.right - cr.right;
    in.right  = wr.bottom - cr.bottom;
    return in;
}


// calculate insets once after creation and keep them
static void win32CalcInsets(HWND hwnd, Node* nd) {
    Insets in = win32CalcClientInsets(hwnd);
    if (nd->is<Dialog>()) {
        // TODO: must consider this in WM_MOVE and
        // add some extra padding
        Vec fontSz = win32FontSizeOfWindow(hwnd);
        in.top += fontSz.x;
        in.left += fontSz.x;
        in.bottom += fontSz.x + 1;
        in.right += fontSz.x + 1;
    } else if (nd->is<Group>()) {
        // the group client == window. Set the offsets manually.
        Vec fontSz = win32FontSizeOfWindow(hwnd);
        // DIALOG_INSET_HACK_SEE_ALSO_HERE
        in.top += fontSz.y + 1;
        in.left += fontSz.x;
        in.bottom += fontSz.x;
        in.right += fontSz.x;
    } else if (nd->is<ImageBox>()) {
        // windows draws the image on top of the button
        // with transparency. Nice.
        // However, the outer button box is the image box.
        // adding a few pixels allows to see the actual button (hover etc.)
        // around the image.
        in.top += 4;
        in.left += 4;
        in.bottom += 4;
        in.right += 4;
    } else if (nd->is<Button>()) {
        in.top += 4;
        in.left += 4;
        in.bottom += 4;
        in.right += 4;
    } else if (nd->is<Text>()) {
        in.bottom += 2;
    }

    KKWin32::instance()->setNativeInsets(nd, in);
}



KKWin32* KKWin32::instance() {
    static KKWin32 win32Instance { }; // HACK: instantiate native machine
    return &win32Instance;
}

bool KKWin32::init() {
    win32RegisterWindowClasses();
    return true;
}

Vec KKWin32::fontSize() {

    static Vec sz { };
    if (sz.y == 0) {
        sz = { 8, 16 };
        // Get the system message box font
        NONCLIENTMETRICSW ncm;
        ncm.cbSize = sizeof(ncm);
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, ncm.cbSize, &ncm, 0);
        LOGFONTW& logfont = ncm.lfMessageFont; // lfHeight=-12, lfWidth=0, SegoeUI


        // Create a temporary device context
        HDC hdc = CreateCompatibleDC(NULL);
        if (!hdc) {
            return sz;
        }

        // Select the font into the DC
        HFONT hFont = CreateFontIndirectW(&logfont);
        if (!hFont) {
            DeleteDC(hdc);
            return sz;
        }

        HGDIOBJ oldFont = SelectObject(hdc, hFont);


        // RECT rect { 0, 0, 0, 0 };
        // if (::DrawTextW(hdc, L"WWWWW+-_,^", 10, &rect, DT_TOP | DT_LEFT | DT_NOCLIP | DT_CALCRECT) != 0) {
        //     sz = Vec { (rect.right + 9) / 10, rect.bottom };
        // }

        // // Get the text metrics
        // TEXTMETRICW tm {};
        // // tm.tmHeight=15;
        // // tm.tmAveCharWidth = 6 - ca. size of a numeric figure
        // // tm.tmMaxCharWidth = 31
        // BOOL result = GetTextMetricsW(hdc, &tm);
        // if (result) {
        //     sz = { tm.tmAveCharWidth, tm.tmHeight };
        // }

        // 8x16
        long dlgBase = GetDialogBaseUnits();
        long dlgX    = dlgBase & 0xffff;
        long dlgY    = dlgBase >> 16;
        sz           = Vec { int(dlgX), int(dlgY) };

        // Clean up
        SelectObject(hdc, oldFont); // Restore original font
        DeleteObject(hFont); // Delete the font
        DeleteDC(hdc); // Delete the DC
    }
    return sz;
}

bool KKWin32::createNode(Node* n) {
    win32CreateWindow(n);
    if (n->nativeWnd == nullptr) {
        return false;
    }
    return true;
}

bool KKWin32::destroyNode(Node* n) {
    if (n->nativeWnd) {
        ::DestroyWindow((HWND)n->nativeWnd);
        n->nativeWnd = nullptr;
        return true;
    }
    return false;
}


static void win32KeyDownMessage(MSG* pMsg) {
    if (pMsg->message == WM_KEYDOWN || pMsg->message == WM_KEYUP) {
        Node* node = reinterpret_cast<Node*>(GetWindowLongPtr(pMsg->hwnd, GWLP_USERDATA));

        if (node == nullptr) {
            return;
        }

        Node* inputKid = node;
        while (inputKid != nullptr && !inputKid->onKeyInput) {
            inputKid = inputKid->parent();
        }
        if (inputKid != nullptr && inputKid->onKeyInput) {
            const WPARAM wParam = pMsg->wParam;
            const LPARAM lParam = pMsg->lParam;
            // lParam mask: 0xeessrrrr ee: transition & previous state, ss: scancode, rrrr: repeat count
            const UINT keyboardScanCode = UINT((lParam >> 16) & 0x00ff); // bits 12-23 scancode, 24 extended key
            const UINT virtualKey       = UINT(wParam);

            BYTE keyboardState[256];
            GetKeyboardState(keyboardState);
            wchar_t unicodeBuffer[8] = { };
            const int len            = ::ToUnicode(virtualKey, keyboardScanCode, keyboardState, &unicodeBuffer[0], 8, 0);
            Node::KeyInput k { };

            k.pressed = (pMsg->message == WM_KEYDOWN);

            k.scancode  = uint32_t(keyboardScanCode);
            k.holdLCtrl = (keyboardState[VK_LCONTROL] & 0x80) != 0;
            k.holdRCtrl = (keyboardState[VK_RCONTROL] & 0x80) != 0;

            k.holdLShift = (keyboardState[VK_LSHIFT] & 0x80) != 0;
            k.holdRShift = (keyboardState[VK_RSHIFT] & 0x80) != 0;


            k.holdAlt = (keyboardState[VK_LMENU] & 0x80) != 0;
            // On Windows, AltGr is normally Right Alt (Ctrl + Alt).
            k.holdAltGr = (keyboardState[VK_RMENU] & 0x80) != 0;


            k.text = KK::Unicode::toUtf8String(unicodeBuffer);

            int numberOfClicks = int(lParam & 0x00ff); // to be safe, limit to 255 repeats.
            for (int i = 0; i < numberOfClicks; ++i) {
                inputKid->onKeyInput(node, &k);
            }
        }
    }
}

static void win32MessageLoop(HWND wndToWatch) {
    if (wndToWatch == NULL) {
        return;
    }
    static std::set<HWND> watchedWnds;
    watchedWnds.insert(wndToWatch);

    static bool running = false;
    if (running) {
        return;
    }

    running = true;

    MSG msg { };
    while (GetMessageW(&msg, NULL, 0, 0)) {
        // remove closed windows, quit loop when nothing is left to watch
        if (std::erase_if(watchedWnds, [](HWND hwnd) { return !IsWindow(hwnd); }) > 0) {
            if (watchedWnds.empty()) {
                break;
            }
        }

        win32KeyDownMessage(&msg);

        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    running = false;
}

static void win32MessageLoopModal(HWND wndToWatch) {
    if (wndToWatch == NULL) {
        return;
    }
    MSG msg { };
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (!IsWindow(wndToWatch)) {
            break;
        }

        win32KeyDownMessage(&msg);

        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}


Node* KKWin32::showDialog(Dialog* dialog, bool waitForClose) {

    auto tree = dialog->childrenTree();

    for (Node* node : tree) {
        HWND hwnd = (HWND)node->nativeWnd;
        // HWND hwnd = win32CreateWindow(node);
        if (hwnd != NULL) {
            if (node->is<List>()) {
                update(node, UM_Items);
                update(node, UM_Selection);
            }
            if (node->is<ImageBox>()) {
                update(node, UM_Image);
            } else {
                update(node, UM_Text);
            }
        }
    }
    if (dialog->nativeWnd == nullptr) {
        return nullptr; // creation failed
    }

    HWND dialogWnd = (HWND)dialog->nativeWnd;
    dialog->setVisible(true);
    UpdateWindow(dialogWnd);
    SetActiveWindow(dialogWnd);
    SetFocus(dialogWnd);


    Vec minSize = dialog->layoutMinSize();
    dialog->setMinSize(minSize);
    dialog->setSize(Vec { std::max(minSize.x, dialog->size().x), std::max(minSize.y, dialog->size().y) });
    dialog->updateLayout();


    KKWin32::instance()->update(dialog, KlickKitNative::UM_Layout);

    // run message loop,m if it's not running, yet
    if (waitForClose) {
        std::vector<Dialog*> frozenDialogs;

        if (!dialog->is<Bubble>()) {
            frozenDialogs = Node::allNodesOfType<Dialog>();
        }
        std::erase_if(frozenDialogs, [dialog](Dialog* d) { return !d->enabled() || d == dialog; });

        for (Dialog* d : frozenDialogs) {
            d->setEnabled(false);
        }
        win32MessageLoopModal(dialogWnd);
        for (Dialog* d : frozenDialogs) {
            d->setEnabled(true);
        }
    } else {
        win32MessageLoop(dialogWnd);
    }
    return dialog->result;
}

void KKWin32::closeDialog(Dialog* dialog) {
    if (dialog == nullptr) {
        return;
    }
    HWND hwnd = (HWND)dialog->nativeWnd;
    if (hwnd == NULL || !IsWindow(hwnd)) {
        return;
    }
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
}


static HBITMAP win32CreateBitmapFromImage(const Image& image) {
    HBITMAP hBitmap = NULL;
    // Create a bitmap from the image data
    int width  = image.width();
    int height = image.height();
    if (width > 0) {
        // Create a DIB section
        BITMAPINFOHEADER bi = { 0 };
        bi.biSize           = sizeof(BITMAPINFOHEADER);
        bi.biWidth          = width;
        bi.biHeight         = -height; // Negative for top-down DIB
        bi.biPlanes         = 1;
        bi.biBitCount       = 32;
        bi.biCompression    = BI_RGB;

        std::vector<uint8_t> bgra(width * height * 4);
        for (size_t n = 0; n < width * height; ++n) {
            uint32_t c      = image.pixels()[n];
            bgra[n * 4 + 0] = Image::blue(c);
            bgra[n * 4 + 1] = Image::green(c);
            bgra[n * 4 + 2] = Image::red(c);
            bgra[n * 4 + 3] = Image::alpha(c);
        }

        // Create device context and bitmap
        HDC hdc = GetDC(NULL);
        hBitmap = CreateDIBitmap(hdc, &bi, CBM_INIT,
                                 (LPVOID)bgra.data(),
                                 (BITMAPINFO*)&bi, DIB_RGB_COLORS);
        ReleaseDC(NULL, hdc);
    }
    return hBitmap;
}

static HICON win32CreateIconFromImage(const Image& image, bool isSmallIcon) {
    HBITMAP hBitmap = win32CreateBitmapFromImage(image);
    // Create icon from bitmap
    ICONINFO iconInfo = { 0 };
    iconInfo.fIcon    = !isSmallIcon; // true for big icon, false for small
    iconInfo.hbmMask  = hBitmap;
    iconInfo.hbmColor = hBitmap;

    HICON hIcon = CreateIconIndirect(&iconInfo);

    if (hBitmap != NULL) {
        ::DeleteObject(hBitmap);
    }
    return hIcon;
}

// Update Win32 control to reflect Node data
void KKWin32::update(Node* n, KlickKitNative::UpdateMask updateWhat) {
    if (n == nullptr || n->nativeWnd == nullptr) {
        return;
    }
    HWND hwnd = (HWND)n->nativeWnd;

    switch (updateWhat) {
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
    case UM_Layout:
        win32SetAllRects(n);

        // ::InvalidateRect((HWND)n->parentRoot()->nativeWnd, NULL, TRUE);
        RedrawWindow(
            (HWND)n->parentRoot()->nativeWnd,
            nullptr,
            nullptr,
            RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);

        if (n->is<Dialog>()) {
            system("cls"); // TODO
            n->dumpTree();
        }
        break;
    case UM_Size:
        win32SetRect(hwnd);
        break;
    case UM_Text: {
        auto wcs = Unicode::toU16String(n->text());
        SendMessageW(hwnd, WM_SETTEXT, NULL, LPARAM(wcs.c_str()));
        break;
    }
    case UM_Image: {
        if (!n->is<ImageBox>()) {
            throw std::exception("Can only set the image of an ImageBox");
        }

        // Delete old bitmap
        HBITMAP hOldBitmap = (HBITMAP)SendMessageW(hwnd, BM_GETIMAGE, IMAGE_BITMAP, 0);
        DeleteObject(hOldBitmap);
        const Image& image = n->as<ImageBox>()->image();
        HBITMAP hBitmap    = win32CreateBitmapFromImage(image);
        if (hBitmap) {
            // Set the bitmap to the static control
            HBITMAP hOldBitmap = (HBITMAP)SendMessageW(hwnd, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)hBitmap);

            // button
            // HBITMAP hOldBitmap = (HBITMAP)SendMessageW(hwnd, BM_SETIMAGE, IMAGE_BITMAP, (LPARAM)hBitmap);
            DeleteObject(hOldBitmap);
        }
        break;
    }

    case UM_Icon: {
        if (!n->is<Dialog>()) {
            throw std::exception("Can only set the icon of a Dialog");
        }
        auto& image = n->as<Dialog>()->icon();
        HICON hIcon = win32CreateIconFromImage(image.scaled(16, 16), true);
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
        if (hIcon != NULL) {
            ::DeleteObject(hIcon);
        }
        hIcon = win32CreateIconFromImage(image.scaled(32, 32), false);
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
        if (hIcon != NULL) {
            ::DeleteObject(hIcon);
        }
        break;
    }

    case UM_Items: {
        // SendMessage(hwnd, LB_SETITEMDATA, pos, (LPARAM)index); // store index as data
        // int lbItem = (int)SendMessage(hwnd, LB_GETCURSEL, 0, 0); // selection index of sorted list
        // int i = (int)SendMessage(hwnd, LB_GETITEMDATA, lbItem, 0); // index in items list
        if (n->is<ComboBox>()) {
            SendMessageW(hwnd, CB_RESETCONTENT, 0, 0);
            int index = -1;
            for (auto& text : n->as<List>()->items()) {
                ++index;
                auto wcs = Unicode::toU16String(text);
                int pos  = (int)SendMessageW(hwnd, CB_ADDSTRING, 0, LPARAM(wcs.c_str()));
            }
            SendMessageW(hwnd, CB_SETCURSEL, WPARAM(n->as<List>()->selection()), 0);
        } else if (n->is<List>()) {
            SendMessageW(hwnd, LB_RESETCONTENT, 0, 0);
            int index = -1;
            for (auto& text : n->as<List>()->items()) {
                ++index;
                std::wstring wcs = Unicode::toU16String(text);
                int pos          = (int)SendMessageW(hwnd, LB_ADDSTRING, 0, LPARAM(wcs.c_str()));
            }
            SendMessageW(hwnd, LB_SETCURSEL, WPARAM(n->as<List>()->selection()), 0);
        }
        break;
    }
    case UM_Selection: {
        if (n->is<ComboBox>()) {
            SendMessageW(hwnd, CB_SETCURSEL, WPARAM(n->as<List>()->selection()), 0);
        } else if (n->is<List>()) {
            SendMessageW(hwnd, LB_SETCURSEL, WPARAM(n->as<List>()->selection()), 0);
        }
        break;
    }
    }
}




// == DEBUG HELPERS ==
static int win32LastError() {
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


static LPCWSTR win32MessageStringW(UINT wm) {
    static std::unordered_map<UINT, LPCWSTR> strings = {
        {    0,                   L"WM_NULL" },
        {    1,                 L"WM_CREATE" },
        {    2,                L"WM_DESTROY" },
        {    3,                   L"WM_MOVE" },
        {    5,                   L"WM_SIZE" },
        {    6,               L"WM_ACTIVATE" },
        {    7,               L"WM_SETFOCUS" },
        {    8,              L"WM_KILLFOCUS" },
        {   10,                 L"WM_ENABLE" },
        {   11,              L"WM_SETREDRAW" },
        {   12,                L"WM_SETTEXT" },
        {   13,                L"WM_GETTEXT" },
        {   14,          L"WM_GETTEXTLENGTH" },
        {   15,                  L"WM_PAINT" },
        {   16,                  L"WM_CLOSE" },
        {   17,        L"WM_QUERYENDSESSION" },
        {   18,                   L"WM_QUIT" },
        {   19,              L"WM_QUERYOPEN" },
        {   20,             L"WM_ERASEBKGND" },
        {   21,         L"WM_SYSCOLORCHANGE" },
        {   22,             L"WM_ENDSESSION" },
        {   24,             L"WM_SHOWWINDOW" },
        {   25,               L"WM_CTLCOLOR" },
        {   26,           L"WM_WININICHANGE" },
        {   27,          L"WM_DEVMODECHANGE" },
        {   28,            L"WM_ACTIVATEAPP" },
        {   29,             L"WM_FONTCHANGE" },
        {   30,             L"WM_TIMECHANGE" },
        {   31,             L"WM_CANCELMODE" },
        {   32,              L"WM_SETCURSOR" },
        {   33,          L"WM_MOUSEACTIVATE" },
        {   34,          L"WM_CHILDACTIVATE" },
        {   35,              L"WM_QUEUESYNC" },
        {   36,          L"WM_GETMINMAXINFO" },
        {   38,              L"WM_PAINTICON" },
        {   39,         L"WM_ICONERASEBKGND" },
        {   40,             L"WM_NEXTDLGCTL" },
        {   42,          L"WM_SPOOLERSTATUS" },
        {   43,               L"WM_DRAWITEM" },
        {   44,            L"WM_MEASUREITEM" },
        {   45,             L"WM_DELETEITEM" },
        {   46,             L"WM_VKEYTOITEM" },
        {   47,             L"WM_CHARTOITEM" },
        {   48,                L"WM_SETFONT" },
        {   49,                L"WM_GETFONT" },
        {   50,              L"WM_SETHOTKEY" },
        {   51,              L"WM_GETHOTKEY" },
        {   55,          L"WM_QUERYDRAGICON" },
        {   57,            L"WM_COMPAREITEM" },
        {   61,              L"WM_GETOBJECT" },
        {   65,             L"WM_COMPACTING" },
        {   68,             L"WM_COMMNOTIFY" },
        {   70,      L"WM_WINDOWPOSCHANGING" },
        {   71,       L"WM_WINDOWPOSCHANGED" },
        {   72,                  L"WM_POWER" },
        {   73,         L"WM_COPYGLOBALDATA" },
        {   74,               L"WM_COPYDATA" },
        {   75,          L"WM_CANCELJOURNAL" },
        {   78,                 L"WM_NOTIFY" },
        {   80, L"WM_INPUTLANGCHANGEREQUEST" },
        {   81,        L"WM_INPUTLANGCHANGE" },
        {   82,                  L"WM_TCARD" },
        {   83,                   L"WM_HELP" },
        {   84,            L"WM_USERCHANGED" },
        {   85,           L"WM_NOTIFYFORMAT" },
        {  123,            L"WM_CONTEXTMENU" },
        {  124,          L"WM_STYLECHANGING" },
        {  125,           L"WM_STYLECHANGED" },
        {  126,          L"WM_DISPLAYCHANGE" },
        {  127,                L"WM_GETICON" },
        {  128,                L"WM_SETICON" },
        {  129,               L"WM_NCCREATE" },
        {  130,              L"WM_NCDESTROY" },
        {  131,             L"WM_NCCALCSIZE" },
        {  132,              L"WM_NCHITTEST" },
        {  133,                L"WM_NCPAINT" },
        {  134,             L"WM_NCACTIVATE" },
        {  135,             L"WM_GETDLGCODE" },
        {  136,              L"WM_SYNCPAINT" },
        {  160,            L"WM_NCMOUSEMOVE" },
        {  161,          L"WM_NCLBUTTONDOWN" },
        {  162,            L"WM_NCLBUTTONUP" },
        {  163,        L"WM_NCLBUTTONDBLCLK" },
        {  164,          L"WM_NCRBUTTONDOWN" },
        {  165,            L"WM_NCRBUTTONUP" },
        {  166,        L"WM_NCRBUTTONDBLCLK" },
        {  167,          L"WM_NCMBUTTONDOWN" },
        {  168,            L"WM_NCMBUTTONUP" },
        {  169,        L"WM_NCMBUTTONDBLCLK" },
        {  171,          L"WM_NCXBUTTONDOWN" },
        {  172,            L"WM_NCXBUTTONUP" },
        {  173,        L"WM_NCXBUTTONDBLCLK" },
        {  176,                 L"EM_GETSEL" },
        {  177,                 L"EM_SETSEL" },
        {  178,                L"EM_GETRECT" },
        {  179,                L"EM_SETRECT" },
        {  180,              L"EM_SETRECTNP" },
        {  181,                 L"EM_SCROLL" },
        {  182,             L"EM_LINESCROLL" },
        {  183,            L"EM_SCROLLCARET" },
        {  185,              L"EM_GETMODIFY" },
        {  187,              L"EM_SETMODIFY" },
        {  188,           L"EM_GETLINECOUNT" },
        {  189,              L"EM_LINEINDEX" },
        {  190,              L"EM_SETHANDLE" },
        {  191,              L"EM_GETHANDLE" },
        {  192,               L"EM_GETTHUMB" },
        {  193,             L"EM_LINELENGTH" },
        {  194,             L"EM_REPLACESEL" },
        {  195,                L"EM_SETFONT" },
        {  196,                L"EM_GETLINE" },
        {  197,              L"EM_LIMITTEXT" },
        {  197,           L"EM_SETLIMITTEXT" },
        {  198,                L"EM_CANUNDO" },
        {  199,                   L"EM_UNDO" },
        {  200,               L"EM_FMTLINES" },
        {  201,           L"EM_LINEFROMCHAR" },
        {  202,           L"EM_SETWORDBREAK" },
        {  203,            L"EM_SETTABSTOPS" },
        {  204,        L"EM_SETPASSWORDCHAR" },
        {  205,        L"EM_EMPTYUNDOBUFFER" },
        {  206,    L"EM_GETFIRSTVISIBLELINE" },
        {  207,            L"EM_SETREADONLY" },
        {  209,       L"EM_SETWORDBREAKPROC" },
        {  209,       L"EM_GETWORDBREAKPROC" },
        {  210,        L"EM_GETPASSWORDCHAR" },
        {  211,             L"EM_SETMARGINS" },
        {  212,             L"EM_GETMARGINS" },
        {  213,           L"EM_GETLIMITTEXT" },
        {  214,            L"EM_POSFROMCHAR" },
        {  215,            L"EM_CHARFROMPOS" },
        {  216,           L"EM_SETIMESTATUS" },
        {  217,           L"EM_GETIMESTATUS" },
        {  224,                L"SBM_SETPOS" },
        {  225,                L"SBM_GETPOS" },
        {  226,              L"SBM_SETRANGE" },
        {  227,              L"SBM_GETRANGE" },
        {  228,         L"SBM_ENABLE_ARROWS" },
        {  230,        L"SBM_SETRANGEREDRAW" },
        {  233,         L"SBM_SETSCROLLINFO" },
        {  234,         L"SBM_GETSCROLLINFO" },
        {  235,      L"SBM_GETSCROLLBARINFO" },
        {  240,               L"BM_GETCHECK" },
        {  241,               L"BM_SETCHECK" },
        {  242,               L"BM_GETSTATE" },
        {  243,               L"BM_SETSTATE" },
        {  244,               L"BM_SETSTYLE" },
        {  245,                  L"BM_CLICK" },
        {  246,               L"BM_GETIMAGE" },
        {  247,               L"BM_SETIMAGE" },
        {  248,           L"BM_SETDONTCLICK" },
        {  255,                  L"WM_INPUT" },
        {  256,                L"WM_KEYDOWN" },
        {  256,               L"WM_KEYFIRST" },
        {  257,                  L"WM_KEYUP" },
        {  258,                   L"WM_CHAR" },
        {  259,               L"WM_DEADCHAR" },
        {  260,             L"WM_SYSKEYDOWN" },
        {  261,               L"WM_SYSKEYUP" },
        {  262,                L"WM_SYSCHAR" },
        {  263,            L"WM_SYSDEADCHAR" },
        {  264,                L"WM_KEYLAST" },
        {  265,                L"WM_UNICHAR" },
        {  265,   L"WM_WNT_CONVERTREQUESTEX" },
        {  266,         L"WM_CONVERTREQUEST" },
        {  267,          L"WM_CONVERTRESULT" },
        {  268,                L"WM_INTERIM" },
        {  269,   L"WM_IME_STARTCOMPOSITION" },
        {  270,     L"WM_IME_ENDCOMPOSITION" },
        {  271,        L"WM_IME_COMPOSITION" },
        {  271,            L"WM_IME_KEYLAST" },
        {  272,             L"WM_INITDIALOG" },
        {  273,                L"WM_COMMAND" },
        {  274,             L"WM_SYSCOMMAND" },
        {  275,                  L"WM_TIMER" },
        {  276,                L"WM_HSCROLL" },
        {  277,                L"WM_VSCROLL" },
        {  278,               L"WM_INITMENU" },
        {  279,          L"WM_INITMENUPOPUP" },
        {  280,               L"WM_SYSTIMER" },
        {  287,             L"WM_MENUSELECT" },
        {  288,               L"WM_MENUCHAR" },
        {  289,              L"WM_ENTERIDLE" },
        {  290,          L"WM_MENURBUTTONUP" },
        {  291,               L"WM_MENUDRAG" },
        {  292,          L"WM_MENUGETOBJECT" },
        {  293,        L"WM_UNINITMENUPOPUP" },
        {  294,            L"WM_MENUCOMMAND" },
        {  295,          L"WM_CHANGEUISTATE" },
        {  296,          L"WM_UPDATEUISTATE" },
        {  297,           L"WM_QUERYUISTATE" },
        {  306,         L"WM_CTLCOLORMSGBOX" },
        {  307,           L"WM_CTLCOLOREDIT" },
        {  308,        L"WM_CTLCOLORLISTBOX" },
        {  309,            L"WM_CTLCOLORBTN" },
        {  310,            L"WM_CTLCOLORDLG" },
        {  311,      L"WM_CTLCOLORSCROLLBAR" },
        {  312,         L"WM_CTLCOLORSTATIC" },
        {  512,             L"WM_MOUSEFIRST" },
        {  512,              L"WM_MOUSEMOVE" },
        {  513,            L"WM_LBUTTONDOWN" },
        {  514,              L"WM_LBUTTONUP" },
        {  515,          L"WM_LBUTTONDBLCLK" },
        {  516,            L"WM_RBUTTONDOWN" },
        {  517,              L"WM_RBUTTONUP" },
        {  518,          L"WM_RBUTTONDBLCLK" },
        {  519,            L"WM_MBUTTONDOWN" },
        {  520,              L"WM_MBUTTONUP" },
        {  521,          L"WM_MBUTTONDBLCLK" },
        {  521,              L"WM_MOUSELAST" },
        {  522,             L"WM_MOUSEWHEEL" },
        {  523,            L"WM_XBUTTONDOWN" },
        {  524,              L"WM_XBUTTONUP" },
        {  525,          L"WM_XBUTTONDBLCLK" },
        {  528,           L"WM_PARENTNOTIFY" },
        {  529,          L"WM_ENTERMENULOOP" },
        {  530,           L"WM_EXITMENULOOP" },
        {  531,               L"WM_NEXTMENU" },
        {  532,                 L"WM_SIZING" },
        {  533,         L"WM_CAPTURECHANGED" },
        {  534,                 L"WM_MOVING" },
        {  536,         L"WM_POWERBROADCAST" },
        {  537,           L"WM_DEVICECHANGE" },
        {  544,              L"WM_MDICREATE" },
        {  545,             L"WM_MDIDESTROY" },
        {  546,            L"WM_MDIACTIVATE" },
        {  547,             L"WM_MDIRESTORE" },
        {  548,                L"WM_MDINEXT" },
        {  549,            L"WM_MDIMAXIMIZE" },
        {  550,                L"WM_MDITILE" },
        {  551,             L"WM_MDICASCADE" },
        {  552,         L"WM_MDIICONARRANGE" },
        {  553,           L"WM_MDIGETACTIVE" },
        {  560,             L"WM_MDISETMENU" },
        {  561,          L"WM_ENTERSIZEMOVE" },
        {  562,           L"WM_EXITSIZEMOVE" },
        {  563,              L"WM_DROPFILES" },
        {  564,         L"WM_MDIREFRESHMENU" },
        {  640,             L"WM_IME_REPORT" },
        {  641,         L"WM_IME_SETCONTEXT" },
        {  642,             L"WM_IME_NOTIFY" },
        {  643,            L"WM_IME_CONTROL" },
        {  644,    L"WM_IME_COMPOSITIONFULL" },
        {  645,             L"WM_IME_SELECT" },
        {  646,               L"WM_IME_CHAR" },
        {  648,            L"WM_IME_REQUEST" },
        {  656,             L"WM_IMEKEYDOWN" },
        {  656,            L"WM_IME_KEYDOWN" },
        {  657,               L"WM_IMEKEYUP" },
        {  657,              L"WM_IME_KEYUP" },
        {  672,           L"WM_NCMOUSEHOVER" },
        {  673,             L"WM_MOUSEHOVER" },
        {  674,           L"WM_NCMOUSELEAVE" },
        {  675,             L"WM_MOUSELEAVE" },
        {  768,                    L"WM_CUT" },
        {  769,                   L"WM_COPY" },
        {  770,                  L"WM_PASTE" },
        {  771,                  L"WM_CLEAR" },
        {  772,                   L"WM_UNDO" },
        {  773,           L"WM_RENDERFORMAT" },
        {  774,       L"WM_RENDERALLFORMATS" },
        {  775,       L"WM_DESTROYCLIPBOARD" },
        {  776,          L"WM_DRAWCLIPBOARD" },
        {  777,         L"WM_PAINTCLIPBOARD" },
        {  778,       L"WM_VSCROLLCLIPBOARD" },
        {  779,          L"WM_SIZECLIPBOARD" },
        {  780,        L"WM_ASKCBFORMATNAME" },
        {  781,          L"WM_CHANGECBCHAIN" },
        {  782,       L"WM_HSCROLLCLIPBOARD" },
        {  783,        L"WM_QUERYNEWPALETTE" },
        {  784,      L"WM_PALETTEISCHANGING" },
        {  785,         L"WM_PALETTECHANGED" },
        {  786,                 L"WM_HOTKEY" },
        {  791,                  L"WM_PRINT" },
        {  792,            L"WM_PRINTCLIENT" },
        {  793,             L"WM_APPCOMMAND" },
        {  856,          L"WM_HANDHELDFIRST" },
        {  863,           L"WM_HANDHELDLAST" },
        {  864,               L"WM_AFXFIRST" },
        {  895,                L"WM_AFXLAST" },
        {  896,            L"WM_PENWINFIRST" },
        {  897,               L"WM_RCRESULT" },
        {  898,           L"WM_HOOKRCRESULT" },
        {  899,         L"WM_GLOBALRCCHANGE" },
        {  899,            L"WM_PENMISCINFO" },
        {  900,                    L"WM_SKB" },
        {  901,               L"WM_HEDITCTL" },
        {  901,                 L"WM_PENCTL" },
        {  902,                L"WM_PENMISC" },
        {  903,                L"WM_CTLINIT" },
        {  904,               L"WM_PENEVENT" },
        {  911,             L"WM_PENWINLAST" },
        { 1024,                   L"WM_USER" }
    };
    return strings[wm];
}


bool KK::InitNativeBackend() {
    native = KKWin32::instance();
    return native != nullptr;
}
