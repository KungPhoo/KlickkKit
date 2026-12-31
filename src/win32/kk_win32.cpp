#include "kk_win32.h"
#include "../klickkit_extra.h"

#ifndef _UNICODE
    #define _UNICODE // win32 Unicode - just to be sure
#endif
#ifndef UNICODE
    #define UNICODE
#endif

#include <Windows.h>
#include <WinUser.h>
#include <Windowsx.h>
#include "kk_win32_gl.h"
#include "kk_win32_html.h"

#include <commctrl.h>
#include <unordered_map>
#include <set>
#include <string>
#undef min
#undef max
#include <algorithm>

#include "unicode.h"
#include "modal_position.h"

#if _MSC_VER
    #pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

#define ID_COMMAND_FROM_BUTTON 10121

// KKWin32::instance()->setText(node, KKWin32::toUtf8String(wstr.c_str()));

// win32 forward declarations
static int win32LastError();
static LRESULT CALLBACK win32WinProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
static void win32RegisterWindowClasses();
static HWND win32CreateWindow(Node* nd);
static void win32SetRect(HWND hwnd);
static void win32SetAllRects(Node* tree);
static Vec win32FontSizeOfWindow(HWND hwnd);
static Insets win32CalcClientInsets(HWND hwnd);
static void win32CalcInsets(HWND hwnd, Node* nd);


static LPCWSTR win32MessageStringW(UINT wm);
static int win32LastError();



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


// Keep nested containers, groups and labels consistent with the native
// tab page. A separate dialog/bubble starts its own background.
static bool win32InsideTabPage(const Node* node) {
    for (auto* p = node; p; p = p->parent()) {
        if (p->is<Dialog>()) {
            break;
        }
        if (p->is<TabControl>()) {
            return true;
        }
    }
    return false;
}
static HBRUSH win32PanelBrush(const Node* node) {
    return GetSysColorBrush(win32InsideTabPage(node) ? COLOR_WINDOW : COLOR_BTNFACE);
}

// The framework's native container HWND owns a real tab control and a
// white page HWND. Putting widgets in the page makes Win32 clip them to
// the tab's display rectangle and keeps the native tab strip and border.
struct TabWindows {
    HWND strip = nullptr;
    HWND page  = nullptr;
};
static std::unordered_map<HWND, TabWindows> g_tabWindows;

static HWND win32TabStrip(HWND host) {
    auto it = g_tabWindows.find(host);
    return it == g_tabWindows.end() ? nullptr : it->second.strip;
}

// The native tab strip and the page are siblings. Disabling only the strip
// keeps the page's widgets interactive, including when a toolbar is locked.
static void win32UpdateTabSelectionLock(const TabControl* tabs, HWND strip) {
    const bool enable = tabs->enabled() && !tabs->selectionLocked();
    if (strip && (IsWindowEnabled(strip) != 0) != enable) {
        EnableWindow(strip, enable ? TRUE : FALSE);
    }
}

static void win32MoveChild(HWND child, HWND parent, const RECT& rect) {
    if (!child) {
        return;
    }
    RECT current { };
    GetWindowRect(child, &current);
    MapWindowPoints(HWND_DESKTOP, parent, reinterpret_cast<POINT*>(&current), 2);
    if (EqualRect(&current, &rect)) {
        return;
    }
    SetWindowPos(child, nullptr, rect.left, rect.top,
                 std::max(0L, rect.right - rect.left), std::max(0L, rect.bottom - rect.top),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_DEFERERASE);
}

static void win32ResizeTabWindows(HWND host) {
    auto it = g_tabWindows.find(host);
    if (it == g_tabWindows.end()) {
        return;
    }
    const auto windows = it->second;
    RECT outer { };
    GetClientRect(host, &outer);
    win32MoveChild(windows.strip, host, outer);
    RECT page = outer;
    TabCtrl_AdjustRect(windows.strip, FALSE, &page);
    win32MoveChild(windows.page, host, page);
}

static Insets win32TabInsets(HWND strip) {
    if (!strip) {
        return { };
    }
    // The top single-row strip has size-independent display insets.
    // Use a nonempty rectangle even while the dialog is still hidden.
    RECT page { 0, 0, 200, 200 };
    TabCtrl_AdjustRect(strip, FALSE, &page);
    return { int(std::max(0L, page.top)), int(std::max(0L, page.left)),
             int(std::max(0L, 200L - page.bottom)), int(std::max(0L, 200L - page.right)) };
}

static void win32SetTabItems(HWND strip, const TabControl* tabs) {
    if (!strip) {
        return;
    }
    TabCtrl_DeleteAllItems(strip);
    int index = 0;
    for (const auto& text : tabs->items()) {
        auto label = Unicode::toU16String(text);
        TCITEMW item { };
        item.mask    = TCIF_TEXT;
        item.pszText = label.data();
        SendMessageW(strip, TCM_INSERTITEMW, WPARAM(index++), reinterpret_cast<LPARAM>(&item));
    }
    TabCtrl_SetCurSel(strip, tabs->selection());
    InvalidateRect(strip, nullptr, FALSE);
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
    auto* node        = reinterpret_cast<Node*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    HBRUSH background = win32PanelBrush(node);
    FillRect(hdc, &rc, background);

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

    FillRect(hdc, &rcaption, background);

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

// A tooltip window per widget keeps each TOOLINFOW string alive.
struct TooltipRecord {
    HWND tooltip = nullptr;
    std::wstring text;
};
static std::unordered_map<HWND, TooltipRecord> g_tooltips;

static void win32UpdateTooltip(Node* n) {
    if (!n || !n->nativeWnd) {
        return;
    }
    HWND hwnd = (HWND)n->nativeWnd;
    auto old  = g_tooltips.find(hwnd);
    if (old != g_tooltips.end()) {
        if (IsWindow(old->second.tooltip)) {
            DestroyWindow(old->second.tooltip);
        }
        g_tooltips.erase(old);
    }
    if (n->tooltip().empty()) {
        return;
    }
    HWND root    = GetAncestor(hwnd, GA_ROOT);
    HWND tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                                   WS_POPUP | TTS_ALWAYSTIP, CW_USEDEFAULT, CW_USEDEFAULT,
                                   CW_USEDEFAULT, CW_USEDEFAULT, root, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!tooltip) {
        return;
    }
    auto& record   = g_tooltips[hwnd];
    record.tooltip = tooltip;
    record.text    = Unicode::toU16String(n->tooltip());
    TOOLINFOW ti { };
    ti.cbSize   = sizeof(ti);
    ti.uFlags   = TTF_IDISHWND | TTF_SUBCLASS;
    ti.hwnd     = GetParent(hwnd) ? GetParent(hwnd) : hwnd;
    ti.uId      = reinterpret_cast<UINT_PTR>(hwnd);
    ti.lpszText = record.text.data();
    SendMessageW(tooltip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
}

static void win32RemoveTooltip(HWND hwnd) {
    auto it = g_tooltips.find(hwnd);
    if (it == g_tooltips.end()) {
        return;
    }
    if (IsWindow(it->second.tooltip)) {
        DestroyWindow(it->second.tooltip);
    }
    g_tooltips.erase(it);
}

// Each native tree owns one image list and a handle/ID per model row.
// LPARAM is the row index plus one, never a pointer into the model tree.
struct Win32TreeState {
    TreeView* tree    = nullptr;
    HIMAGELIST images = nullptr;
    struct Row {
        std::string id;
        HTREEITEM handle = nullptr;
    };
    std::vector<Row> rows;
    bool updating = false;
    std::string dragSource;
};
static std::unordered_map<HWND, Win32TreeState> g_trees;

static const std::string* win32TreeId(const Win32TreeState& s, LPARAM data) {
    if (data <= 0 || static_cast<std::size_t>(data) > s.rows.size()) {
        return nullptr;
    }
    return &s.rows[static_cast<std::size_t>(data) - 1].id;
}
static std::string win32TreeHandleId(HWND hwnd, const Win32TreeState& s, HTREEITEM handle) {
    TVITEMW item { };
    item.mask  = TVIF_PARAM;
    item.hItem = handle;
    if (handle && SendMessageW(hwnd, TVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&item))) {
        if (const auto* id = win32TreeId(s, item.lParam)) {
            return *id;
        }
    }
    return { };
}
struct Win32TreeDrop {
    HTREEITEM handle = nullptr;
    std::string id;
    TreeView::DropPosition position = TreeView::DropPosition::Inside;
};
static Win32TreeDrop win32TreeDropAt(HWND hwnd, const Win32TreeState& s, POINT p) {
    TVHITTESTINFO hit { };
    hit.pt            = p;
    const auto handle = TreeView_HitTest(hwnd, &hit);
    const auto id     = win32TreeHandleId(hwnd, s, handle);
    if (id.empty() || id == s.dragSource) {
        return { };
    }
    RECT row { };
    if (!TreeView_GetItemRect(hwnd, handle, &row, FALSE)) {
        return { };
    }
    const auto quarter = std::max<LONG>(1, (row.bottom - row.top) / 4);
    auto position      = TreeView::DropPosition::Inside;
    if (p.y < row.top + quarter) {
        position = TreeView::DropPosition::Before;
    } else if (p.y >= row.bottom - quarter) {
        position = TreeView::DropPosition::After;
    }
    return { handle, id, position };
}
static void win32TreeClearDrop(HWND hwnd, Win32TreeState& s) {
    if (s.dragSource.empty()) {
        return;
    }
    s.dragSource.clear();
    TreeView_SelectDropTarget(hwnd, nullptr);
    TreeView_SetInsertMark(hwnd, nullptr, FALSE);
    if (GetCapture() == hwnd) {
        ReleaseCapture();
    }
}
static LRESULT CALLBACK win32TreeSubclass(HWND hwnd, UINT msg, WPARAM wParam,
                                          LPARAM lParam, UINT_PTR id, DWORD_PTR) {
    auto state = g_trees.find(hwnd);
    if (state != g_trees.end()) {
        auto& s = state->second;
        if (msg == WM_LBUTTONDOWN && s.tree->onModifiedClick && (wParam & (MK_CONTROL | MK_SHIFT))) {
            TVHITTESTINFO hit { };
            hit.pt            = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            const auto handle = TreeView_HitTest(hwnd, &hit);
            if (hit.flags & (TVHT_ONITEMLABEL | TVHT_ONITEMICON)) {
                const auto clicked = win32TreeHandleId(hwnd, s, handle);
                if (!clicked.empty()) {
                    SetFocus(hwnd);
                    KKWin32::instance()->treeModifiedClick(s.tree, clicked, (wParam & MK_CONTROL) != 0, (wParam & MK_SHIFT) != 0);
                    return 0;
                }
            }
        }
        if (!s.dragSource.empty()) {
            if (msg == WM_MOUSEMOVE) {
                POINT point { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
                RECT client { };
                GetClientRect(hwnd, &client);
                if (point.y < client.top + 10) {
                    SendMessageW(hwnd, WM_VSCROLL, SB_LINEUP, 0);
                } else if (point.y >= client.bottom - 10) {
                    SendMessageW(hwnd, WM_VSCROLL, SB_LINEDOWN, 0);
                }
                const auto drop   = win32TreeDropAt(hwnd, s, point);
                const bool inside = drop.position == TreeView::DropPosition::Inside;
                TreeView_SelectDropTarget(hwnd, inside ? drop.handle : nullptr);
                TreeView_SetInsertMark(hwnd, inside ? nullptr : drop.handle, drop.position == TreeView::DropPosition::After);
                SetCursor(LoadCursorW(nullptr, drop.handle ? IDC_ARROW : IDC_NO));
                return 0;
            }
            if (msg == WM_LBUTTONUP) {
                const auto drop   = win32TreeDropAt(hwnd, s, { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) });
                const auto source = s.dragSource;
                auto* tree        = s.tree;
                win32TreeClearDrop(hwnd, s);
                if (drop.handle) {
                    KKWin32::instance()->treeItemDropped(tree, source, drop.id, drop.position);
                }
                return 0;
            }
            if (msg == WM_CANCELMODE || msg == WM_CAPTURECHANGED || (msg == WM_KEYDOWN && wParam == VK_ESCAPE)) {
                win32TreeClearDrop(hwnd, s);
                if (msg == WM_KEYDOWN) {
                    return 0;
                }
            }
        }
        if (msg == WM_DESTROY) {
            win32TreeClearDrop(hwnd, s);
            s.updating = true;
        }
    }
    if (msg == WM_NCDESTROY && state != g_trees.end()) {
        auto images                   = state->second.images;
        state->second.tree->nativeWnd = nullptr;
        g_trees.erase(state);
        RemoveWindowSubclass(hwnd, win32TreeSubclass, id);
        LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
        if (images) {
            ImageList_Destroy(images);
        }
        win32RemoveTooltip(hwnd);
        return result;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

// Convert KK's 0xBBGGRRAA pixels to a premultiplied BGRA DIB. Unlike an HICON
// made from the same color/mask bitmap, this preserves transparent edges.
static int win32AddImage(HIMAGELIST list, const Image& image, int targetWidth, int targetHeight) {
    if (!list || !image.width() || !image.height()) {
        return I_IMAGENONE;
    }
    BITMAPINFO info { };
    info.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth       = targetWidth;
    info.bmiHeader.biHeight      = -targetHeight;
    info.bmiHeader.biPlanes      = 1;
    info.bmiHeader.biBitCount    = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits                   = nullptr;
    HBITMAP bitmap               = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) {
        return I_IMAGENONE;
    }
    auto* out = static_cast<std::uint32_t*>(bits);
    std::fill_n(out, std::size_t(targetWidth) * targetHeight, 0u);
    const double scale = std::min(double(targetWidth) / image.width(), double(targetHeight) / image.height());
    const int width    = std::max(1, int(image.width() * scale));
    const int height   = std::max(1, int(image.height() * scale));
    const int left = (targetWidth - width) / 2, top = (targetHeight - height) / 2;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            auto c     = image.getPixel(x * image.width() / width, y * image.height() / height);
            unsigned a = Image::alpha(c);
            unsigned r = Image::red(c) * a / 255, g = Image::green(c) * a / 255,
                     b                              = Image::blue(c) * a / 255;
            out[(top + y) * targetWidth + left + x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
    int index = ImageList_Add(list, bitmap, nullptr);
    DeleteObject(bitmap);
    return index < 0 ? I_IMAGENONE : index;
}

static void win32TreeSyncExpansion(HWND hwnd, Win32TreeState& state) {
    // Rows are stored in preorder: expand ancestors before descendants.
    for (const auto& row : state.rows) {
        if (row.handle && state.tree->isExpanded(row.id) && !(TreeView_GetItemState(hwnd, row.handle, TVIS_EXPANDED) & TVIS_EXPANDED)) {
            TreeView_Expand(hwnd, row.handle, TVE_EXPAND);
        }
    }
    // Collapse in reverse order.
    for (auto it = state.rows.rbegin(); it != state.rows.rend(); ++it) {
        if (it->handle && !state.tree->isExpanded(it->id) && (TreeView_GetItemState(hwnd, it->handle, TVIS_EXPANDED) & TVIS_EXPANDED)) {
            TreeView_Expand(hwnd, it->handle, TVE_COLLAPSE);
        }
    }
}

static void win32TreeSyncSelection(HWND hwnd, Win32TreeState& state, bool ensureVisible) {
    HTREEITEM selected = nullptr;
    for (const auto& row : state.rows) {
        if (row.id == state.tree->selected()) {
            selected = row.handle;
            break;
        }
    }
    if (TreeView_GetSelection(hwnd) != selected) {
        TreeView_SelectItem(hwnd, selected);
    }
    if (selected && ensureVisible) {
        TreeView_EnsureVisible(hwnd, selected);
    }
}

static bool win32TreeHasIcons(const Tree& items) {
    for (const auto& item : items) {
        if ((item.icon.width() > 0 && item.icon.height() > 0) || win32TreeHasIcons(item.children)) {
            return true;
        }
    }
    return false;
}

static void win32TreeInsert(HWND hwnd, Win32TreeState& state,
                            const Tree& items, HTREEITEM parent, int iconSide) {
    for (const auto& item : items) {
        auto text = Unicode::toU16String(item.text);
        TVINSERTSTRUCTW insert { };
        insert.hParent      = parent;
        insert.hInsertAfter = TVI_LAST;
        insert.item.mask    = TVIF_TEXT | TVIF_PARAM;
        insert.item.pszText = text.data();
        insert.item.lParam  = static_cast<LPARAM>(state.rows.size() + 1);
        if (state.images) {
            insert.item.mask |= TVIF_IMAGE | TVIF_SELECTEDIMAGE;
            insert.item.iImage         = win32AddImage(state.images, item.icon, iconSide, iconSide);
            insert.item.iSelectedImage = insert.item.iImage;
        }
        auto handle = reinterpret_cast<HTREEITEM>(SendMessageW(hwnd, TVM_INSERTITEMW, 0,
                                                               reinterpret_cast<LPARAM>(&insert)));
        if (!handle) {
            continue; // never insert descendants under the wrong parent
        }
        state.rows.push_back({ item.id, handle });
        win32TreeInsert(hwnd, state, item.children, handle, iconSide);
    }
}

static void win32TreeUpdate(HWND hwnd, KlickKitNative::UpdateMask what) {
    auto it = g_trees.find(hwnd);
    if (it == g_trees.end() || it->second.updating) {
        return;
    }
    auto& state = it->second;
    // Programmatic operations generate the same TVN notifications as user
    // input. Suppress them while synchronizing the model to the control.
    state.updating = true;
    struct Reset {
        bool& flag;
        ~Reset() { flag = false; }
    } reset { state.updating };

    if (what == KlickKitNative::UM_TreeItems) {
        win32TreeClearDrop(hwnd, state);
        const bool redraw = (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE) != 0;
        if (redraw) {
            SendMessageW(hwnd, WM_SETREDRAW, FALSE, 0);
        }
        struct Redraw {
            HWND hwnd;
            bool enabled;
            ~Redraw() {
                if (enabled) {
                    SendMessageW(hwnd, WM_SETREDRAW, TRUE, 0);
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
            }
        } redrawGuard { hwnd, redraw };
        TreeView_DeleteAllItems(hwnd);
        TreeView_SetImageList(hwnd, nullptr, TVSIL_NORMAL);
        if (state.images) {
            ImageList_Destroy(state.images);
        }
        state.images      = nullptr;
        const auto& items = state.tree->items();
        state.rows.clear();
        int side = std::max(16, Tool::klickSize().y);
        if (win32TreeHasIcons(items)) {
            state.images = ImageList_Create(side, side, ILC_COLOR32, 1, 16);
            if (state.images) {
                TreeView_SetImageList(hwnd, state.images, TVSIL_NORMAL);
            }
        }
        // Insert every child under its native parent before applying expansion.
        win32TreeInsert(hwnd, state, items, TVI_ROOT, side);
        win32TreeSyncExpansion(hwnd, state);
        win32TreeSyncSelection(hwnd, state, true);
    } else {
        win32TreeSyncExpansion(hwnd, state);
        win32TreeSyncSelection(hwnd, state, what == KlickKitNative::UM_TreeSelection);
    }
}

// Native controls send these notifications to their *immediate* parent;
// handles nested inside Group/Container windows work without forwarding.
static LRESULT win32TreeNotify(NMHDR* header) {
    if (!header) {
        return 0;
    }
    auto it = g_trees.find(header->hwndFrom);
    if (it == g_trees.end() || it->second.updating) {
        return 0;
    }
    auto& state   = it->second;
    auto* tree    = state.tree;
    auto* backend = KKWin32::instance();
    if (header->code == TVN_BEGINDRAGW && tree->onDrop) {
        auto* notification = reinterpret_cast<NMTREEVIEWW*>(header);
        auto source        = win32TreeHandleId(header->hwndFrom, state, notification->itemNew.hItem);
        if (!source.empty()) {
            state.dragSource = std::move(source);
            SetCapture(header->hwndFrom);
            if (GetCapture() != header->hwndFrom) {
                state.dragSource.clear();
            }
        }
    } else if (header->code == TVN_SELCHANGEDW) {
        auto* notification = reinterpret_cast<NMTREEVIEWW*>(header);
        const auto* id     = win32TreeId(state, notification->itemNew.lParam);
        backend->treeSelectionChanged(tree, id ? *id : std::string { });
    } else if (header->code == TVN_ITEMEXPANDEDW) {
        auto* notification = reinterpret_cast<NMTREEVIEWW*>(header);
        if (const auto* id = win32TreeId(state, notification->itemNew.lParam)) {
            backend->treeItemExpanded(tree, *id,
                                      (TreeView_GetItemState(header->hwndFrom, notification->itemNew.hItem,
                                                             TVIS_EXPANDED)
                                       & TVIS_EXPANDED)
                                          != 0);
        }
    } else if (header->code == NM_DBLCLK || header->code == NM_RETURN) {
        HTREEITEM handle = TreeView_GetSelection(header->hwndFrom);
        if (header->code == NM_DBLCLK) {
            TVHITTESTINFO hit { };
            GetCursorPos(&hit.pt);
            ScreenToClient(header->hwndFrom, &hit.pt);
            handle = TreeView_HitTest(header->hwndFrom, &hit);
            if (!(hit.flags & (TVHT_ONITEMLABEL | TVHT_ONITEMICON))) {
                return 0;
            }
        }
        TVITEMW item { };
        item.mask  = TVIF_PARAM;
        item.hItem = handle;
        if (handle && tree->onActivate && SendMessageW(header->hwndFrom, TVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&item))) {
            if (const auto* id = win32TreeId(state, item.lParam)) {
                backend->treeItemActivated(tree, *id);
                return 1; // callback may replace/close the tree; skip default action
            }
        }
    }
    return 0;
}

static void win32SyncScroll(ScrollView* view) {
    if (!view || !view->nativeWnd) {
        return;
    }
    HWND hwnd     = (HWND)view->nativeWnd;
    auto content  = view->contentSize();
    auto viewport = view->size();
    auto position = view->scrollOffset();
    SCROLLINFO info { };
    info.cbSize = sizeof(info);
    info.fMask  = SIF_RANGE | SIF_PAGE | SIF_POS;
    info.nMin   = 0;
    info.nMax   = std::max(0, content.x - 1);
    info.nPage  = UINT(std::max(0, viewport.x));
    info.nPos   = position.x;
    SetScrollInfo(hwnd, SB_HORZ, &info, TRUE);
    info.nMax  = std::max(0, content.y - 1);
    info.nPage = UINT(std::max(0, viewport.y));
    info.nPos  = position.y;
    SetScrollInfo(hwnd, SB_VERT, &info, TRUE);
}

// Mouse input is routed from the actual control (including subclassed native
// controls) to its KlickKit ancestors. Native coordinates come from the
// message, not a later GetCursorPos, except for cancellation messages.
static constexpr UINT_PTR viewTimerId          = 0x4B44;
static thread_local HWND g_releasingCapture    = nullptr;
static thread_local unsigned g_forwardingWheel = 0;
static std::set<HWND> g_comboUpdating;
static std::set<HWND> g_openCombos;
static std::unordered_map<HWND, HIMAGELIST> g_buttonImages;

static bool win32MouseMessage(UINT msg) {
    switch (msg) {
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        return true;
    default: return false;
    }
}
static bool win32DispatchMouse(HWND hwnd, HWND sourceHwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* node = reinterpret_cast<Node*>(GetWindowLongPtrW(sourceHwnd, GWLP_USERDATA));
    if (!node) {
        return false;
    }
    const bool wheel = msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL;
    if (wheel && g_forwardingWheel) {
        return false;
    }

    using Action = Node::MouseInput::Action;
    Node::MouseInput input { };
    switch (msg) {
    case WM_MOUSEMOVE:
        if (node->is<NativeView>()) {
            TRACKMOUSEEVENT tracking { sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tracking);
        }
        input.action = Action::Move;
        break;
    case WM_MOUSELEAVE:
        if (GetCapture() == hwnd) {
            return false;
        }
        input.action = Action::Leave;
        break;
    case WM_LBUTTONDOWN:
        input.action = Action::Press;
        input.button = 1;
        break;
    case WM_LBUTTONUP:
        input.action = Action::Release;
        input.button = 1;
        break;
    case WM_LBUTTONDBLCLK:
        input.action = Action::DoubleClick;
        input.button = 1;
        break;
    case WM_RBUTTONDOWN:
        input.action = Action::Press;
        input.button = 2;
        break;
    case WM_RBUTTONUP:
        input.action = Action::Release;
        input.button = 2;
        break;
    case WM_RBUTTONDBLCLK:
        input.action = Action::DoubleClick;
        input.button = 2;
        break;
    case WM_MBUTTONDOWN:
        input.action = Action::Press;
        input.button = 3;
        break;
    case WM_MBUTTONUP:
        input.action = Action::Release;
        input.button = 3;
        break;
    case WM_MBUTTONDBLCLK:
        input.action = Action::DoubleClick;
        input.button = 3;
        break;
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
        input.action = msg == WM_XBUTTONDOWN ? Action::Press : msg == WM_XBUTTONUP ? Action::Release
                                                                                   : Action::DoubleClick;
        input.button = GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? 4 : 5;
        break;
    case WM_MOUSEWHEEL:
        input.action       = Action::Wheel;
        input.wheelDelta.y = GET_WHEEL_DELTA_WPARAM(wp);
        break;
    case WM_MOUSEHWHEEL:
        input.action       = Action::Wheel;
        input.wheelDelta.x = GET_WHEEL_DELTA_WPARAM(wp);
        break;
    case WM_CAPTURECHANGED:
        if (g_releasingCapture == hwnd || reinterpret_cast<HWND>(lp) == hwnd) {
            return false;
        }
        [[fallthrough]];
    case WM_CANCELMODE:
        input.action = Action::Cancel;
        break;
    default: return false;
    }

    POINT screen { };
    if (input.action == Action::Cancel || input.action == Action::Leave) {
        GetCursorPos(&screen);
        input.shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        input.ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    } else {
        const auto flags = LOWORD(wp);
        input.buttonBits = ((flags & MK_LBUTTON) ? 1 : 0) | ((flags & MK_RBUTTON) ? 2 : 0) | ((flags & MK_MBUTTON) ? 4 : 0) | ((flags & MK_XBUTTON1) ? 8 : 0) | ((flags & MK_XBUTTON2) ? 16 : 0);
        input.shift      = (flags & MK_SHIFT) != 0;
        input.ctrl       = (flags & MK_CONTROL) != 0;
        screen           = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (!wheel) {
            ClientToScreen(hwnd, &screen);
        }
    }
    input.alt   = (GetKeyState(VK_MENU) & 0x8000) != 0;
    POINT local = screen;
    ScreenToClient(sourceHwnd, &local);
    input.position       = { local.x, local.y };
    input.screenPosition = { screen.x, screen.y };
    return KKWin32::instance()->dispatchMouse(node, input);
}

static bool win32ScrollWheel(Node* node, UINT msg, WPARAM wParam) {
    const int delta = GET_WHEEL_DELTA_WPARAM(wParam) * 48 / WHEEL_DELTA;
    for (; node; node = node->parent()) {
        if (auto* view = node->as<ScrollView>()) {
            auto offset = view->scrollOffset();
            if (msg == WM_MOUSEWHEEL) {
                offset.y -= delta;
            } else {
                offset.x += delta;
            }
            view->setScrollOffset(offset);
            return true;
        }
    }
    return false;
}

static std::string win32ReadText(HWND hwnd) {
    const int length = GetWindowTextLengthW(hwnd);
    std::wstring text(std::size_t(length) + 1, L'\0');
    GetWindowTextW(hwnd, text.data(), length + 1);
    return Unicode::toUtf8String(text.c_str());
}
static void win32ComboChange(HWND hwnd, ComboBox* combo, bool typed) {
    const int index = typed ? -1 : int(SendMessageW(hwnd, CB_GETCURSEL, 0, 0));
    KKWin32::instance()->comboChanged(combo, index, win32ReadText(hwnd));
}

// Native controls (including the edit child of an editable combo) use
// their own WndProc. Subclass to deliver mouse and edit-commit events
// without interfering with their normal default behavior.
static LRESULT CALLBACK win32ControlSubclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                             UINT_PTR id, DWORD_PTR data) {
    HWND source = data ? reinterpret_cast<HWND>(data) : hwnd;
    auto* node  = reinterpret_cast<Node*>(GetWindowLongPtrW(source, GWLP_USERDATA));
    if (msg == WM_NCDESTROY) {
        HIMAGELIST images = nullptr;
        if (hwnd == source) {
            if (auto it = g_buttonImages.find(hwnd); it != g_buttonImages.end()) {
                images = it->second;
                g_buttonImages.erase(it);
            }
            g_openCombos.erase(hwnd);
            win32RemoveTooltip(hwnd);
            if (node && node->nativeWnd == hwnd) {
                node->nativeWnd = nullptr;
            }
        }
        RemoveWindowSubclass(hwnd, win32ControlSubclass, id);
        auto result = DefSubclassProc(hwnd, msg, wp, lp);
        if (images) {
            ImageList_Destroy(images);
        }
        return result;
    }
    if (node && msg == WM_SETFOCUS && (node->is<Text>() || (node->is<ComboBox>() && node->as<ComboBox>()->editable && hwnd != source))) {
        auto result = DefSubclassProc(hwnd, msg, wp, lp);
        // Select after the native focus handling (and mouse press) completes.
        PostMessageW(hwnd, EM_SETSEL, 0, -1);
        return result;
    }
    if (node && (msg == WM_KEYDOWN || msg == WM_CHAR) && (wp == VK_RETURN || wp == VK_ESCAPE)) {
        if (auto* combo = node->as<ComboBox>(); combo && combo->editable && !SendMessageW(source, CB_GETDROPPEDSTATE, 0, 0)) {
            if (msg == WM_KEYDOWN && !(lp & (1LL << 30))) {
                if (wp == VK_ESCAPE) {
                    KKWin32::instance()->comboCancel(combo);
                } else {
                    KKWin32::instance()->comboCommit(combo, true);
                }
            }
            return 0;
        }
    }
    if (node && win32MouseMessage(msg)) {
        const bool consumed = win32DispatchMouse(hwnd, source, msg, wp, lp);
        if (!IsWindow(hwnd)) {
            return 0;
        }
        // Cancellation must still let the native control release capture
        // and clean up its internal state.
        if (consumed && msg != WM_CANCELMODE && msg != WM_CAPTURECHANGED) {
            // A native button may have captured the mouse on an unhandled
            // press. Consuming its release must cancel that native press
            // rather than leave the control pressed/captured indefinitely.
            if ((msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONUP || msg == WM_XBUTTONUP) && GetCapture() == hwnd) {
                HWND previous      = g_releasingCapture;
                g_releasingCapture = hwnd;
                DefSubclassProc(hwnd, WM_CANCELMODE, 0, 0);
                if (GetCapture() == hwnd) {
                    ReleaseCapture();
                }
                g_releasingCapture = previous;
            }
            return (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP || msg == WM_XBUTTONDBLCLK) ? TRUE : 0;
        }
        if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL) {
            // DefWindowProc may propagate wheel messages to a parent.
            ++g_forwardingWheel;
            const auto result = DefSubclassProc(hwnd, msg, wp, lp);
            --g_forwardingWheel;
            return result;
        }
        if (msg == WM_CANCELMODE || msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONUP || msg == WM_XBUTTONUP) {
            HWND previous      = g_releasingCapture;
            g_releasingCapture = hwnd;
            const auto result  = DefSubclassProc(hwnd, msg, wp, lp);
            g_releasingCapture = previous;
            return result;
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

static void win32UpdateButtonIcon(HWND hwnd, Button* button) {
    HIMAGELIST images = nullptr;
    const auto& icon  = button->icon();
    if (icon.width() > 0 && icon.height() > 0) {
        // A button owns its image list, so no common thumbnail size is needed.
        images = ImageList_Create(icon.width(), icon.height(), ILC_COLOR32, 1, 0);
        if (!images || win32AddImage(images, icon, icon.width(), icon.height()) < 0) {
            if (images) {
                ImageList_Destroy(images);
            }
            return;
        }
    }
    BUTTON_IMAGELIST info { };
    info.himl   = images ? images : BCCL_NOGLYPH;
    switch (button->iconPosition()) {
    case Button::IconPosition::Left:
        info.margin = { 2, 0, 4, 0 };
        info.uAlign = BUTTON_IMAGELIST_ALIGN_LEFT;
        break;
    case Button::IconPosition::Right:
        info.margin = { 4, 0, 2, 0 };
        info.uAlign = BUTTON_IMAGELIST_ALIGN_RIGHT;
        break;
    case Button::IconPosition::Above:
        info.margin = { 2, 4, 2, 4 };
        info.uAlign = BUTTON_IMAGELIST_ALIGN_TOP;
        break;
    case Button::IconPosition::Below:
        info.margin = { 2, 4, 2, 4 };
        info.uAlign = BUTTON_IMAGELIST_ALIGN_BOTTOM;
        break;
    }
    if (!SendMessageW(hwnd, BCM_SETIMAGELIST, 0, reinterpret_cast<LPARAM>(&info))) {
        if (images) {
            ImageList_Destroy(images);
        }
        return;
    }
    if (auto it = g_buttonImages.find(hwnd); it != g_buttonImages.end()) {
        ImageList_Destroy(it->second);
        g_buttonImages.erase(it);
    }
    if (images) {
        g_buttonImages.emplace(hwnd, images);
    }
}

static void win32UpdateButtonCheck(HWND hwnd, Button* button) {
    const auto style = button->checkable() ? (BS_AUTOCHECKBOX | BS_PUSHLIKE) : BS_PUSHBUTTON;
    if ((GetWindowLongPtrW(hwnd, GWL_STYLE) & (BS_TYPEMASK | BS_PUSHLIKE)) != style) {
        SendMessageW(hwnd, BM_SETSTYLE, style, TRUE);
    }
    SendMessageW(hwnd, BM_SETCHECK, button->checked() ? BST_CHECKED : BST_UNCHECKED, 0);
}

// The page is an implementation HWND, not an extra KlickKit node.
// Forward native child notifications to the logical container's WndProc.
static LRESULT CALLBACK win32TabPageProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_COMMAND:
    case WM_NOTIFY:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        return SendMessageW(GetParent(hwnd), msg, wp, lp);
    default:
        break;
    }
    if (auto* node = reinterpret_cast<Node*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        node && win32MouseMessage(msg)) {
        const bool consumed = win32DispatchMouse(hwnd, hwnd, msg, wp, lp);
        if (!IsWindow(hwnd)) {
            return 0;
        }
        if (consumed && msg != WM_CANCELMODE && msg != WM_CAPTURECHANGED) {
            return (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP || msg == WM_XBUTTONDBLCLK) ? TRUE : 0;
        }
        if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL) {
            if (IsWindow(hwnd)) {
                win32ScrollWheel(node, msg, wp);
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK win32WinProc(HWND hwnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    Node* node = reinterpret_cast<Node*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
    if (Msg == WM_NCDESTROY && g_tabWindows.erase(hwnd) && node && node->nativeWnd == hwnd) {
        node->nativeWnd = nullptr;
    }
    if (node == nullptr) {
        return DefWindowProcW(hwnd, Msg, wParam, lParam);
    }

#ifdef KLICKKIT_ENABLE_HTML
    if (node->is<HtmlView>()) {
        win32HtmlHostMessage(hwnd, Msg);
        if (Msg == WM_NCDESTROY && node->nativeWnd == hwnd) node->nativeWnd = nullptr;
    }
#endif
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
        // The layout minimum includes this window's frame exactly once.
        Vec minSz            = node->layoutMinSize(true);
        pM->ptMinTrackSize.x = minSz.x;
        pM->ptMinTrackSize.y = minSz.y;
        break;
    }
    case WM_SIZE: {
        if (node->is<TabControl>()) {
            win32ResizeTabWindows(hwnd);
        }
        if (auto* dialog = node->as<Dialog>()) {
            if (wParam == SIZE_MINIMIZED) {
                return 0;
            }
            RECT rect { };
            GetWindowRect(hwnd, &rect);
            const auto& inset = node->nativeInsets();
            Vec clientSize    = Vec { rect.right - rect.left, rect.bottom - rect.top } - inset.size();
            clientSize.x      = std::max(0, clientSize.x);
            clientSize.y      = std::max(0, clientSize.y);
            KKWin32::instance()->setOrigin(dialog, Vec { rect.left + inset.left, rect.top + inset.top });
            if (clientSize != node->size()) {
                KKWin32::instance()->setSize(node, clientSize);
                dialog->updateLayout();
                // Windows has already resized the dialog. Move only its children;
                // do not send another SetWindowPos to the originating HWND.
                for (auto* child : dialog->children()) {
                    win32SetAllRects(child);
                }
            }
        }
        if (node->onResize) {
            node->onResize(node);
        }
        // Group borders and custom canvases depend on the complete size.
        if (node->is<Group>() || node->is<NativeView>() || node->is<Separator>()) {
            InvalidateRect(hwnd, nullptr, node->is<NativeView>() ? TRUE : FALSE);
        }
        break;
    }
    case WM_NOTIFY: {
        auto* header = reinterpret_cast<NMHDR*>(lParam);
        if (header && (header->code == TCN_SELCHANGING || header->code == TCN_SELCHANGE)) {
            auto* source = reinterpret_cast<Node*>(GetWindowLongPtrW(header->hwndFrom, GWLP_USERDATA));
            if (source) {
                if (auto* tabs = source->as<TabControl>()) {
                    if (header->code == TCN_SELCHANGING) {
                        return tabs->selectionLocked() || !tabs->enabled() ? TRUE : FALSE;
                    }
                    KKWin32::instance()->tabSelectionChanged(tabs, TabCtrl_GetCurSel(header->hwndFrom));
                    return 0;
                }
            }
        }
        return win32TreeNotify(header);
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
        if (node->is<CheckBox>()) {
            if (HIWORD(wParam) == BN_CLICKED) {
                auto* cb      = node->as<CheckBox>();
                LRESULT state = SendMessageW(control, BM_GETCHECK, 0, 0);
                auto value    = state == BST_CHECKED       ? CheckBox::State::Checked
                              : state == BST_INDETERMINATE ? CheckBox::State::Mixed
                                                           : CheckBox::State::Unchecked;
                KKWin32::instance()->setCheckState(cb, value);
                if (cb->onChange) {
                    cb->onChange(cb);
                }
            }
        } else if (node->is<Button>()) {
            auto* button = node->as<Button>();
            if (HIWORD(wParam) == BN_CLICKED && button->enabled()) {
                if (button->checkable()) {
                    KKWin32::instance()->setButtonChecked(button, SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED);
                }
                auto callback = button->onClick;
                if (callback) {
                    callback(button);
                }
            }
        } else if (node->is<Text>()) {
            const int code = HIWORD(wParam);

            if (code == EN_CHANGE) {
                // HWND child = reinterpret_cast<HWND>(lParam);
                // node       = reinterpret_cast<Node*>(GetWindowLongPtrW(child, GWLP_USERDATA));
                int len = GetWindowTextLengthW(control);
                std::wstring wstr(std::size_t(len) + 1, L'\0');
                GetWindowTextW(control, wstr.data(), len + 1);
                KKWin32::instance()->setText(node, Unicode::toUtf8String(wstr.c_str()));

                auto& cmd = node->as<Text>()->onChange;
                if (cmd) {
                    cmd(node->as<Text>());
                }
            }
        } else if (auto* combo = node->as<ComboBox>()) {
            if (g_comboUpdating.count(control)) {
                break;
            }
            auto* backend  = KKWin32::instance();
            const int code = HIWORD(wParam);
            if (code == CBN_EDITCHANGE && combo->editable) {
                win32ComboChange(control, combo, true);
            } else if (code == CBN_SELCHANGE) {
                win32ComboChange(control, combo, false);
            } else if (combo->editable) {
                switch (code) {
                case CBN_DROPDOWN:
                    g_openCombos.insert(control);
                    backend->comboBeginEdit(combo);
                    break;
                case CBN_SELENDOK:
                    g_openCombos.erase(control);
                    win32ComboChange(control, combo, false);
                    if (IsWindow(control) && GetWindowLongPtrW(control, GWLP_USERDATA) == reinterpret_cast<LONG_PTR>(combo)) {
                        backend->comboCommit(combo, true);
                    }
                    break;
                case CBN_SELENDCANCEL:
                    // A closed combo can emit this on later focus changes.
                    // Only a real open dropdown represents cancellation.
                    if (g_openCombos.erase(control)) {
                        backend->comboCancel(combo);
                    }
                    break;
                case CBN_CLOSEUP: g_openCombos.erase(control); break;
                case CBN_KILLFOCUS:
                    if (!g_openCombos.count(control)) {
                        backend->comboCommit(combo);
                    }
                    break;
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
        if (node->is<NativeView>()) {
            KillTimer(hwnd, viewTimerId);
        }
        if (auto* gl = node->as<OpenGLView>()) {
            KKWin32::instance()->destroyGL(gl);
        }
        if (auto* view = node->as<NativeView>()) {
            if (view->onDestroy) {
                auto callback = std::move(view->onDestroy);
                callback(view);
            }
            view->nativeWnd = nullptr;
        }
        win32RemoveTooltip(hwnd);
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

    case WM_HSCROLL:
    case WM_VSCROLL: {
        if (auto* scroll = node->as<ScrollView>(); scroll && lParam == 0) {
            const int bar = Msg == WM_HSCROLL ? SB_HORZ : SB_VERT;
            SCROLLINFO si { sizeof(SCROLLINFO) };
            si.fMask = SIF_ALL;
            GetScrollInfo(hwnd, bar, &si);
            int pos = si.nPos;
            switch (LOWORD(wParam)) {
            case SB_LINEUP:        pos -= 24; break;
            case SB_LINEDOWN:      pos += 24; break;
            case SB_PAGEUP:        pos -= int(si.nPage); break;
            case SB_PAGEDOWN:      pos += int(si.nPage); break;
            case SB_THUMBTRACK:
            case SB_THUMBPOSITION: pos = si.nTrackPos; break;
            case SB_ENDSCROLL:
                RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
                return 0;
            case SB_TOP:    pos = si.nMin; break;
            case SB_BOTTOM: pos = si.nMax; break;
            default:        break;
            }
            Vec offset = scroll->scrollOffset();
            if (bar == SB_HORZ) {
                offset.x = pos;
            } else {
                offset.y = pos;
            }
            scroll->setScrollOffset(offset);
            return 0;
        }
        break;
    }
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            if (auto* view = node->as<NativeView>()) {
                LPCWSTR cursorId = nullptr;
                switch (view->cursor) {
                case NativeView::Cursor::Arrow:            cursorId = IDC_ARROW; break;
                case NativeView::Cursor::ResizeHorizontal: cursorId = IDC_SIZEWE; break;
                case NativeView::Cursor::ResizeVertical:   cursorId = IDC_SIZENS; break;
                case NativeView::Cursor::Default:          break;
                }
                if (cursorId) {
                    if (HCURSOR cursor = LoadCursorW(nullptr, cursorId)) {
                        SetCursor(cursor);
                        return TRUE;
                    }
                }
            }
        }
        return DefWindowProcW(hwnd, Msg, wParam, lParam);
    case WM_TIMER:
        if (wParam == viewTimerId) {
            if (auto* view = node->as<NativeView>()) {
                auto callback = view->onTimer;
                if (callback) {
                    callback(view);
                }
                return 0;
            }
        }
        break;
    case WM_MOUSELEAVE:
        win32DispatchMouse(hwnd, hwnd, Msg, wParam, lParam);
        return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
        if (win32DispatchMouse(hwnd, hwnd, Msg, wParam, lParam)) {
            return (Msg == WM_XBUTTONDOWN || Msg == WM_XBUTTONUP || Msg == WM_XBUTTONDBLCLK) ? TRUE : 0;
        }
        break;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        if (!win32DispatchMouse(hwnd, hwnd, Msg, wParam, lParam) && IsWindow(hwnd)) {
            win32ScrollWheel(node, Msg, wParam);
        }
        return 0;
    case WM_CAPTURECHANGED:
        win32DispatchMouse(hwnd, hwnd, Msg, wParam, lParam);
        return DefWindowProcW(hwnd, Msg, wParam, lParam);
    case WM_CANCELMODE: {
        win32DispatchMouse(hwnd, hwnd, Msg, wParam, lParam);
        HWND previous      = g_releasingCapture;
        g_releasingCapture = hwnd;
        auto result        = DefWindowProcW(hwnd, Msg, wParam, lParam);
        g_releasingCapture = previous;
        return result;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        if (win32InsideTabPage(node)) {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetBkColor(dc, GetSysColor(COLOR_WINDOW));
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
        }
        return DefWindowProcW(hwnd, Msg, wParam, lParam);
    case WM_ERASEBKGND:
        if (node->is<OpenGLView>() || node->is<Group>() || node->is<Separator>()) {
            return 1;
        }
        if (node->is<Container>() && win32InsideTabPage(node)) {
            RECT rc { };
            GetClientRect(hwnd, &rc);
            FillRect(reinterpret_cast<HDC>(wParam), &rc, GetSysColorBrush(COLOR_WINDOW));
            return 1;
        }
        return DefWindowProcW(hwnd, Msg, wParam, lParam);
    case WM_PAINT:
        if (auto* separator = node->as<Separator>()) {
            PAINTSTRUCT ps { };
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc { };
            GetClientRect(hwnd, &rc);
            FillRect(dc, &rc, win32PanelBrush(node));
            // Paint one physical pixel, even if a caller changes its size.
            RECT line = rc;
            if (separator->axis() == Separator::Axis::Horizontal) {
                line.top    = (rc.top + rc.bottom) / 2;
                line.bottom = line.top + 1;
            } else {
                line.left  = (rc.left + rc.right) / 2;
                line.right = line.left + 1;
            }
            FillRect(dc, &line, GetSysColorBrush(COLOR_3DSHADOW));
            EndPaint(hwnd, &ps);
            return 0;
        }
        if (auto* gl = node->as<OpenGLView>()) {
            PAINTSTRUCT ps { };
            HDC dc = BeginPaint(hwnd, &ps);
            win32PaintGL(gl, dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        if (auto* view = node->as<NativeView>()) {
            PAINTSTRUCT ps { };
            HDC dc                   = BeginPaint(hwnd, &ps);
            view->nativePaintContext = dc;
            if (view->onPaint) {
                view->onPaint(view);
            } else if (view->is<Splitter::Handle>()) {
                RECT rc { };
                GetClientRect(hwnd, &rc);
                FillRect(dc, &rc, GetSysColorBrush(COLOR_3DFACE));
                const bool verticalBar = view->cursor == NativeView::Cursor::ResizeHorizontal;
                const LONG x           = (rc.left + rc.right) / 2;
                const LONG y           = (rc.top + rc.bottom) / 2;
                for (int i = -1; i <= 1; ++i) {
                    const LONG dx = verticalBar ? 0 : i * 5;
                    const LONG dy = verticalBar ? i * 5 : 0;
                    RECT dot { x + dx - 1, y + dy - 1, x + dx + 1, y + dy + 1 };
                    FillRect(dc, &dot, GetSysColorBrush(COLOR_3DSHADOW));
                }
            }
            view->nativePaintContext = nullptr;
            EndPaint(hwnd, &ps);
            return 0;
        }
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
    icex.dwICC  = ICC_STANDARD_CLASSES | ICC_TREEVIEW_CLASSES | ICC_TAB_CLASSES;
    InitCommonControlsEx(&icex);

    WNDCLASSEXW wc { };
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_DBLCLKS;
    wc.lpfnWndProc   = win32WinProc;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszClassName = L"KlickKitDialog";
    RegisterClassExW(&wc);

    wc.lpszClassName = L"KlickKitBubble";
    RegisterClassExW(&wc);

    wc.lpszClassName = L"KlickKitView";
    RegisterClassExW(&wc);
    wc.lpszClassName = L"KlickKitOpenGLView";
    wc.style |= CS_OWNDC;
    RegisterClassExW(&wc);
    wc.style = CS_DBLCLKS;

    wc.lpszClassName = L"KlickKitContainer";
    // wc.hCursor       = LoadCursor(nullptr, IDC_HAND);
    // wc.hbrBackground = (HBRUSH)(COLOR_BTNHILIGHT); // COLOR_WINDOW:white
    RegisterClassExW(&wc);

    // the original groupbox is not a container Window. It's a button and should be placed side-by-side
    // with children. So we create our own container.
    wc.lpszClassName = L"KlickKitGroup";
    // wc.hbrBackground = (HBRUSH)(COLOR_WINDOWFRAME); // COLOR_WINDOW:white
    RegisterClassExW(&wc);

    wc.lpszClassName = L"KlickKitSeparator";
    RegisterClassExW(&wc);

    wc.lpszClassName = L"KlickKitTabPage";
    wc.lpfnWndProc   = win32TabPageProc;
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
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
        desc = WindowDesc { L"KlickKitBubble", L"", WS_POPUPWINDOW | WS_CLIPCHILDREN, 0 };
    } else if (nd->is<Dialog>()) {
        // dialog main window
        desc = WindowDesc { L"KlickKitDialog", L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 0 };
    } else if (nd->is<Group>()) {
        // group box
        // desc = WindowDesc { WC_BUTTONW, L"", WS_CHILD | BS_GROUPBOX | WS_CLIPCHILDREN, 0 };
        desc = WindowDesc { L"KlickKitGroup", L"", WS_CHILD | WS_CLIPCHILDREN, 0 };
#ifdef KLICKKIT_ENABLE_HTML
    } else if (nd->is<HtmlView>()) {
        desc = WindowDesc { L"KlickKitContainer", L"", WS_CHILD | WS_TABSTOP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0 };
#endif
    } else if (nd->is<OpenGLView>()) {
        desc = WindowDesc { L"KlickKitOpenGLView", L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0 };
    } else if (nd->is<NativeView>()) {
        desc = WindowDesc { L"KlickKitView", L"", WS_CHILD | WS_CLIPSIBLINGS, 0 };
    } else if (nd->is<ScrollView>()) {
        desc = WindowDesc { L"KlickKitContainer", L"",
                            WS_CHILD | WS_CLIPCHILDREN | WS_VSCROLL | WS_HSCROLL, 0 };
    } else if (nd->is<CheckBox>()) {
        const auto style = nd->as<CheckBox>()->threeState() ? BS_AUTO3STATE : BS_AUTOCHECKBOX;
        desc             = WindowDesc { WC_BUTTONW, L"", WS_TABSTOP | WS_CHILD | DWORD(style), 0 };
    } else if (nd->is<Separator>()) {
        desc = WindowDesc { L"KlickKitSeparator", L"", WS_CHILD | WS_CLIPSIBLINGS, 0 };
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
    } else if (nd->is<TreeView>()) {
        desc = WindowDesc { WC_TREEVIEWW, L"", WS_CHILD | WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS,
                            WS_EX_CLIENTEDGE };
    } else if (nd->is<TabControl>()) {
        desc = WindowDesc { L"KlickKitContainer", L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, WS_EX_CONTROLPARENT };
    } else if (nd->is<ComboBox>()) {
        // combo box
        DWORD comboStyle = CBS_HASSTRINGS | WS_CHILD | WS_VSCROLL | WS_TABSTOP;
        comboStyle |= nd->as<ComboBox>()->editable ? CBS_DROPDOWN : CBS_DROPDOWNLIST;
        desc = WindowDesc { WC_COMBOBOXW, L"", comboStyle, 0 };
    } else if (nd->is<List>()) {
        // list box
        desc = WindowDesc { WC_LISTBOXW, L"", LBS_HASSTRINGS | LBS_NOTIFY | WS_TABSTOP | WS_VSCROLL | WS_CHILD, 0 };
    } else if (nd->is<ImageBox>()) {
        // Keep the layout engine in charge of the HWND rectangle. Without
        // SS_CENTERIMAGE, STM_SETIMAGE resizes a bitmap static to the image
        // dimensions, dropping the padding applied by win32SetRect().
        desc = WindowDesc { WC_STATICW, L"", WS_CHILD | SS_BITMAP | SS_CENTERIMAGE | SS_NOTIFY, 0 };

        // // bitmap image button (does not get WM_MOUSExxx messages)
        // desc = WindowDesc { WC_BUTTONW, L"", WS_TABSTOP | WS_CHILD  | BS_PUSHBUTTON | BS_BITMAP, 0 };
        // // command id
        // hmenu = (HMENU)ID_COMMAND_FROM_BUTTON;
    } else if (nd->is<Button>()) {
        // has onClicked()
        const DWORD style = nd->as<Button>()->checkable() ? BS_AUTOCHECKBOX | BS_PUSHLIKE : BS_PUSHBUTTON;
        desc              = WindowDesc { WC_BUTTONW, L"", WS_TABSTOP | WS_CHILD | style, 0 };
        // command id
        hmenu = (HMENU)ID_COMMAND_FROM_BUTTON;
    } else if (nd->is<Container>()) {
        // invisible container. Group etc. inherit from this!
        desc = WindowDesc { L"KlickKitContainer", L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0 };
    } else {

        throw std::runtime_error("Widget type is unknown");
    }

    if (desc.style & WS_CHILD) {
        desc.style |= WS_CLIPSIBLINGS;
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
        if (auto it = g_tabWindows.find(parent); it != g_tabWindows.end()) {
            parent = it->second.page;
        }
    }
    // Give dynamically created toolbar buttons their captions immediately.
    // Avoid interpreting an ImageBox's caption as a bitmap resource name.
    const auto caption = Unicode::toU16String(nd->is<ImageBox>() ? std::string { } : nd->text());
    HWND hwnd          = CreateWindowExW(
        desc.exStyle,
        desc.className,
        caption.c_str(),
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
    if (auto* tabs = nd->as<TabControl>()) {
        const auto instance = GetModuleHandleW(nullptr);
        HWND strip          = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | TCS_TABS | TCS_SINGLELINE,
                                              0, 0, 0, 0, hwnd, nullptr, instance, nullptr);
        HWND page           = strip ? CreateWindowExW(WS_EX_CONTROLPARENT, L"KlickKitTabPage", L"",
                                                      WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                                                      0, 0, 0, 0, hwnd, nullptr, instance, nullptr)
                                    : nullptr;
        if (!strip || !page) {
            DestroyWindow(hwnd);
            nd->nativeWnd = nullptr;
            return nullptr;
        }
        SetWindowLongPtrW(strip, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(nd));
        SetWindowLongPtrW(page, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(nd));
        if (!SetWindowSubclass(strip, win32ControlSubclass, 2, 0)) {
            DestroyWindow(hwnd);
            nd->nativeWnd = nullptr;
            return nullptr;
        }
        // The page must be in front of the strip, but is clipped to the
        // display rectangle, so the real tab header/frame remains visible.
        SetWindowPos(page, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        g_tabWindows.emplace(hwnd, TabWindows { strip, page });
        SendMessageW(strip, WM_SETFONT, (WPARAM)win32GetDefaultFont(), FALSE);
        win32SetTabItems(strip, tabs);
        win32UpdateTabSelectionLock(tabs, strip);
    }
    if (auto* tree = nd->as<TreeView>()) {
        g_trees.emplace(hwnd, Win32TreeState { tree });
        if (!SetWindowSubclass(hwnd, win32TreeSubclass, 1, 0)) {
            g_trees.erase(hwnd);
            DestroyWindow(hwnd);
            nd->nativeWnd = nullptr;
            return nullptr;
        }
        SendMessageW(hwnd, CCM_SETUNICODEFORMAT, TRUE, 0);
    }

    if (!nd->is<Container>() && !nd->is<NativeView>() && !nd->is<Separator>() && !nd->is<HtmlView>()) {
        if (!SetWindowSubclass(hwnd, win32ControlSubclass, 2, 0)) {
            DestroyWindow(hwnd);
            nd->nativeWnd = nullptr;
            return nullptr;
        }
        if (auto* combo = nd->as<ComboBox>(); combo && combo->editable) {
            COMBOBOXINFO info { sizeof(info) };
            if (!GetComboBoxInfo(hwnd, &info) || !info.hwndItem || !SetWindowSubclass(info.hwndItem, win32ControlSubclass, 2, reinterpret_cast<DWORD_PTR>(hwnd))) {
                DestroyWindow(hwnd);
                nd->nativeWnd = nullptr;
                return nullptr;
            }
        }
    }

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
    if (nd->is<TabControl>()) {
        win32ResizeTabWindows(hwnd);
    }
    win32UpdateTooltip(nd);
    if (auto* button = nd->as<Button>(); button && !nd->is<ImageBox>()) {
        if (button->icon().width()) {
            win32UpdateButtonIcon(hwnd, button);
        }
        if (button->checkable()) {
            win32UpdateButtonCheck(hwnd, button);
        }
    }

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

    // Child coordinates are relative to the actual parent's client area.
    // Top-level rectangles already include the native and logical insets.
    if (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) {
        HWND hwndParent = GetParent(hwnd);
        POINT parentScreen { 0, 0 };
        ClientToScreen(hwndParent, &parentScreen);
        outer -= Vec { parentScreen.x, parentScreen.y };
    }

    // Let Windows invalidate exposed regions, but do not synchronously paint
    // individual children during a layout traversal.
    if (SetWindowPos(hwnd, nullptr, outer.left(), outer.top(), outer.width(),
                     outer.height(), SWP_NOZORDER | SWP_NOACTIVATE | SWP_DEFERERASE)
        && node->is<Separator>()) {
        // Thin windows can be moved by a scroll/resize without an erase.
        // Schedule our own paint at the new location, never paint synchronously.
        InvalidateRect(hwnd, nullptr, FALSE);
    }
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
    for (Container* p = node->parent(); p; p = p->parent()) {
        if (auto* scroll = p->as<ScrollView>()) {
            inner.origin -= scroll->scrollOffset();
        }
    }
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
    in.bottom = wr.bottom - cr.bottom;
    in.right  = wr.right - cr.right;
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
    } else if (nd->is<TabControl>()) {
        in = win32TabInsets(win32TabStrip(hwnd));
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
        // in.top += 4;
        // in.left += 4;
        // in.bottom += 4;
        // in.right += 4;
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
        win32RemoveTooltip((HWND)n->nativeWnd);
        if (IsWindow((HWND)n->nativeWnd)) {
            ::DestroyWindow((HWND)n->nativeWnd);
        }
        n->nativeWnd = nullptr;
        return true;
    }
    return false;
}


static bool win32KeyDownMessage(MSG* pMsg) {
    if (pMsg->message != WM_KEYDOWN && pMsg->message != WM_KEYUP) {
        return false;
    }
#ifdef KLICKKIT_ENABLE_HTML
    if (win32IsHtmlWindow(pMsg->hwnd)) return false;
#endif
    auto* node = reinterpret_cast<Node*>(GetWindowLongPtr(pMsg->hwnd, GWLP_USERDATA));
    // Editable combo boxes own a separate native EDIT child.
    if (!node) {
        auto parent     = GetParent(pMsg->hwnd);
        auto* candidate = reinterpret_cast<Node*>(GetWindowLongPtr(parent, GWLP_USERDATA));
        if (candidate && candidate->is<ComboBox>()) {
            node = candidate;
        }
    }
    if (!node) {
        return false;
    }
    const auto vk   = UINT(pMsg->wParam);
    const auto lp   = pMsg->lParam;
    const auto scan = UINT((lp >> 16) & 0xff);
    BYTE keyboardState[256] { };
    GetKeyboardState(keyboardState);
    wchar_t unicodeBuffer[8] { };
    const int len = ToUnicode(vk, scan, keyboardState, unicodeBuffer, 8, 4);
    Node::KeyInput k { };
    using Key  = Node::KeyInput::Key;
    k.pressed  = pMsg->message == WM_KEYDOWN;
    k.scancode = scan;
    switch (vk) {
    case VK_RETURN: k.key = Key::Enter; break;
    case VK_TAB: k.key = Key::Tab; break;
    case VK_ESCAPE: k.key = Key::Escape; break;
    case VK_BACK:   k.key = Key::Backspace; break;
    case VK_DELETE: k.key = Key::Delete; break;
    case VK_UP:     k.key = Key::Up; break;
    case VK_DOWN:   k.key = Key::Down; break;
    case VK_LEFT:   k.key = Key::Left; break;
    case VK_RIGHT:  k.key = Key::Right; break;
    default:
        if (vk >= 'A' && vk <= 'Z') {
            k.key = static_cast<Key>(static_cast<int>(Key::A) + vk - 'A');
        }
        break;
    }
    k.holdLCtrl  = (keyboardState[VK_LCONTROL] & 0x80) != 0;
    k.holdRCtrl  = (keyboardState[VK_RCONTROL] & 0x80) != 0;
    k.holdLShift = (keyboardState[VK_LSHIFT] & 0x80) != 0;
    k.holdRShift = (keyboardState[VK_RSHIFT] & 0x80) != 0;
    k.holdAlt    = (keyboardState[VK_LMENU] & 0x80) != 0;
    k.holdAltGr  = (keyboardState[VK_RMENU] & 0x80) != 0;
    if (len > 0) {
        k.text = KK::Unicode::toUtf8String(std::wstring(unicodeBuffer, std::size_t(len)).c_str());
    }
    for (int i = 0; i < std::max(1, int(lp & 0xff)); ++i) {
        if (KKWin32::instance()->dispatchKey(node, k)) {
            return true;
        }
        if (!IsWindow(pMsg->hwnd)) {
            return true;
        }
    }
    return false;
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

        if (win32KeyDownMessage(&msg)) {
            continue;
        }

        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    running = false;
}

// Report whether the modal was in the foreground when it closed. This
// lets us restore the caller without stealing focus if another application
// was already foreground when a timer or other callback closed the modal.
static bool win32MessageLoopModal(HWND wndToWatch) {
    if (wndToWatch == NULL) {
        return false;
    }
    MSG msg { };
    while (IsWindow(wndToWatch)) {
        const auto result = GetMessageW(&msg, NULL, 0, 0);
        if (result <= 0) {
            // Preserve a quit message for an enclosing modal loop.
            if (result == 0) {
                PostQuitMessage(static_cast<int>(msg.wParam));
            }
            break;
        }
        const bool wasForeground = GetForegroundWindow() == wndToWatch;
        if (!win32KeyDownMessage(&msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        if (!IsWindow(wndToWatch)) {
            return wasForeground;
        }
    }
    return false;
}


// Choose the caller's monitor before activating the new modal. Without a
// caller (e.g. the app starts with showModal), use the mouse's monitor.
static HMONITOR win32ModalMonitor(HWND caller) {
    if (caller && IsWindow(caller)) {
        return MonitorFromWindow(caller, MONITOR_DEFAULTTONEAREST);
    }
    POINT cursor { };
    if (GetCursorPos(&cursor)) {
        return MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    }
    return MonitorFromPoint(POINT { }, MONITOR_DEFAULTTOPRIMARY);
}

static void win32CenterModal(HWND hwnd, HMONITOR monitor) {
    MONITORINFO info { sizeof(MONITORINFO) };
    RECT frame { };
    if (!monitor || !GetMonitorInfoW(monitor, &info) || !GetWindowRect(hwnd, &frame)) {
        return;
    }
    // Screen coordinates may be negative on monitors left of/above the primary.
    // Use the entire window (including caption and frame), not its client size.
    const Rect workArea { int(info.rcWork.left), int(info.rcWork.top),
                          int(info.rcWork.right - info.rcWork.left),
                          int(info.rcWork.bottom - info.rcWork.top) };
    const Vec position = detail::centeredModalPosition(workArea,
        Vec { int(frame.right - frame.left), int(frame.bottom - frame.top) });
    SetWindowPos(hwnd, nullptr, position.x, position.y, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

Node* KKWin32::showDialog(Dialog* dialog, bool waitForClose) {

    // Capture the caller before showing/activating the modal dialog.
    // GetFocus may be a child HWND (including a combo's native edit field).
    const HWND callerFocus = waitForClose ? GetFocus() : nullptr;
    HWND callerWindow      = waitForClose ? GetActiveWindow() : nullptr;
    if (!callerWindow && callerFocus) {
        callerWindow = GetAncestor(callerFocus, GA_ROOT);
    }
    // Bubbles are deliberately anchored to a widget, not centered.
    const bool centerModal = waitForClose && !dialog->is<Bubble>();
    const HMONITOR modalMonitor = centerModal ? win32ModalMonitor(callerWindow) : nullptr;

    auto tree = dialog->childrenTree();

    for (Node* node : tree) {
        HWND hwnd = (HWND)node->nativeWnd;
        // HWND hwnd = win32CreateWindow(node);
        if (hwnd != NULL) {
            if (node->is<List>()) {
                update(node, UM_Items);
                update(node, UM_Selection);
            }
            if (node->is<CheckBox>()) {
                update(node, UM_Check);
            }
            if (node->is<ScrollView>()) {
                update(node, UM_Scroll);
            }
            if (node->is<ImageBox>()) {
                update(node, UM_Image);
            } else if (!node->is<TreeView>() && !node->is<Separator>() && !node->is<TabControl>() && (!node->is<List>() || (node->is<ComboBox>() && node->as<ComboBox>()->editable))) {
                update(node, UM_Text);
            }
        }
    }
    if (dialog->nativeWnd == nullptr) {
        return nullptr; // creation failed
    }

    HWND dialogWnd = (HWND)dialog->nativeWnd;
    const auto initialLayout = [&] {
        Vec minSize = dialog->layoutMinSize(false);
        dialog->setMinSize(minSize);
        dialog->setSize(Vec { std::max(minSize.x, dialog->size().x), std::max(minSize.y, dialog->size().y) });
        dialog->updateLayout();
        KKWin32::instance()->update(dialog, KlickKitNative::UM_Layout);
    };
    if (centerModal) {
        // Dialog::showModal has set logical visibility for layout, but the
        // native window is still hidden. Size and position it before showing.
        initialLayout();
        win32CenterModal(dialogWnd, modalMonitor);
    }
    dialog->setVisible(true);
    UpdateWindow(dialogWnd);
    SetActiveWindow(dialogWnd);
    SetFocus(dialogWnd);
    if (auto* button = dialog->defaultButton(); button && button->nativeWnd) {
        SendMessageW(static_cast<HWND>(button->nativeWnd), BM_SETSTYLE, BS_DEFPUSHBUTTON, TRUE);
    }
    if (auto* widget = dialog->initialFocus()) {
        widget->setFocus();
    }


    if (!centerModal) {
        initialLayout();
    }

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
        const bool wasForeground = win32MessageLoopModal(dialogWnd);
        // Only re-enable windows that were enabled on entry and still exist.
        const auto liveDialogs = Node::allNodesOfType<Dialog>();
        for (Dialog* d : frozenDialogs) {
            if (std::find(liveDialogs.begin(), liveDialogs.end(), d) != liveDialogs.end()
                && IsWindow(static_cast<HWND>(d->nativeWnd))) {
                d->setEnabled(true);
            }
        }

        // Destroying an unowned modal window does not reliably reactivate
        // its caller. Restore the original window and, when possible, its
        // focused child. Nested modal calls each retain their own caller.
        // A flyout dismissed by activation of another window must not
        // pull focus away from that newly active window.
        const HWND active                   = GetActiveWindow();
        const bool bubbleDismissedElsewhere = dialog->is<Bubble>() && active && active != callerWindow;
        if (!IsWindow(dialogWnd) && !bubbleDismissedElsewhere && callerWindow && callerWindow != dialogWnd && IsWindow(callerWindow) && IsWindowVisible(callerWindow) && IsWindowEnabled(callerWindow)) {
            if (wasForeground) {
                SetForegroundWindow(callerWindow);
            }
            SetActiveWindow(callerWindow);
            if (GetActiveWindow() == callerWindow) {
                HWND focus = callerWindow;
                if (callerFocus && IsWindow(callerFocus) && GetAncestor(callerFocus, GA_ROOT) == callerWindow && IsWindowVisible(callerFocus) && IsWindowEnabled(callerFocus)) {
                    focus = callerFocus;
                }
                SetFocus(focus);
            }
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

    const bool inserted = n->is<ComboBox>() && g_comboUpdating.insert(hwnd).second;
    struct ComboGuard {
        HWND hwnd;
        bool inserted;
        ~ComboGuard() {
            if (inserted) {
                g_comboUpdating.erase(hwnd);
            }
        }
    } guard { hwnd, inserted };
    switch (updateWhat) {
    case UM_TreeItems:
    case UM_TreeSelection:
    case UM_TreeExpansion:
        win32TreeUpdate(hwnd, updateWhat);
        break;
    case UM_Tooltip:
        win32UpdateTooltip(n);
        break;
    case UM_ButtonIcon:
        if (auto* button = n->as<Button>(); button && !n->is<ImageBox>()) {
            win32UpdateButtonIcon(hwnd, button);
        }
        break;
    case UM_ButtonCheck:
        if (auto* button = n->as<Button>(); button && !n->is<ImageBox>()) {
            win32UpdateButtonCheck(hwnd, button);
        }
        break;
    case UM_Check: {
        auto state = n->as<CheckBox>()->state();
        SendMessageW(hwnd, BM_SETCHECK,
                     state == CheckBox::State::Checked ? BST_CHECKED : state == CheckBox::State::Mixed ? BST_INDETERMINATE
                                                                                                       : BST_UNCHECKED,
                     0);
        break;
    }
    case UM_Scroll:
        win32SyncScroll(n->as<ScrollView>());
        win32SetAllRects(n);
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        break;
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
        if (auto* tabs = n->as<TabControl>()) {
            win32UpdateTabSelectionLock(tabs, win32TabStrip(hwnd));
        }
        break;
    }
    case UM_SelectionLock:
        if (auto* tabs = n->as<TabControl>()) {
            win32UpdateTabSelectionLock(tabs, win32TabStrip(hwnd));
        }
        break;
    case UM_Layout:
        // SetWindowPos handles dirty regions. Avoid forcing an erase and
        // immediate repaint of the entire dialog for every changed Node.
        win32SetAllRects(n);
        break;
    case UM_Size:
        win32SetRect(hwnd);
        break;
    case UM_Text: {
        auto wcs = Unicode::toU16String(n->text());
        SendMessageW(hwnd, WM_SETTEXT, NULL, LPARAM(wcs.c_str()));
        if (n->is<Group>()) {
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        break;
    }
    case UM_Image: {
        if (!n->is<ImageBox>()) {
            throw std::runtime_error("Can only set the image of an ImageBox");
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
            throw std::runtime_error("Can only set the icon of a Dialog");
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
        if (auto* tabs = n->as<TabControl>()) {
            win32SetTabItems(win32TabStrip(hwnd), tabs);
            const auto oldInsets = n->nativeInsets();
            win32CalcInsets(hwnd, n);
            win32ResizeTabWindows(hwnd);
            if (oldInsets.topLeft() != n->nativeInsets().topLeft() || oldInsets.bottomRight() != n->nativeInsets().bottomRight()) {
                n->parentRoot()->updateLayout(true);
            }
        } else if (n->is<ComboBox>()) {
            SendMessageW(hwnd, CB_RESETCONTENT, 0, 0);
            int index = -1;
            for (auto& text : n->as<List>()->items()) {
                ++index;
                auto wcs = Unicode::toU16String(text);
                int pos  = (int)SendMessageW(hwnd, CB_ADDSTRING, 0, LPARAM(wcs.c_str()));
            }
            SendMessageW(hwnd, CB_SETCURSEL, WPARAM(n->as<List>()->selection()), 0);
            if (n->as<ComboBox>()->editable && n->as<List>()->selection() < 0) {
                auto typed = Unicode::toU16String(n->text());
                SetWindowTextW(hwnd, typed.c_str());
            }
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
        if (auto* tabs = n->as<TabControl>()) {
            if (auto strip = win32TabStrip(hwnd)) {
                TabCtrl_SetCurSel(strip, tabs->selection());
                InvalidateRect(strip, nullptr, FALSE);
            }
        } else if (n->is<ComboBox>()) {
            SendMessageW(hwnd, CB_SETCURSEL, WPARAM(n->as<List>()->selection()), 0);
        } else if (n->is<List>()) {
            SendMessageW(hwnd, LB_SETCURSEL, WPARAM(n->as<List>()->selection()), 0);
        }
        break;
    }
    }
}




void KKWin32::invalidate(NativeView* view) {
    if (view && view->nativeWnd) {
        InvalidateRect((HWND)view->nativeWnd, nullptr, FALSE);
    }
}
void KKWin32::captureMouse(NativeView* view) {
    if (view && view->nativeWnd) {
        SetCapture((HWND)view->nativeWnd);
    }
}
void KKWin32::releaseMouse(NativeView* view) {
    if (view && GetCapture() == (HWND)view->nativeWnd) {
        HWND previous      = g_releasingCapture;
        g_releasingCapture = static_cast<HWND>(view->nativeWnd);
        ReleaseCapture();
        g_releasingCapture = previous;
    }
}
void KKWin32::focus(Node* view) {
    if (view && view->nativeWnd) {
        ::SetFocus((HWND)view->nativeWnd);
    }
}

void KKWin32::setTimer(NativeView* view, unsigned interval) {
    if (!view || !view->nativeWnd) {
        return;
    }
    auto hwnd = static_cast<HWND>(view->nativeWnd);
    KillTimer(hwnd, viewTimerId);
    if (interval) {
        SetTimer(hwnd, viewTimerId, interval, nullptr);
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
