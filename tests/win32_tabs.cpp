// Native smoke test. Run on a Windows desktop; the portable tests exercise
// the shared model without HWNDs.
#include "klickkit_extra.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <commctrl.h>
#include <stdexcept>
#include <iostream>

using namespace KK;

KKEXTEND(Dialog, NativeTabsTest)
    KKTABCONTROL(std::vector<std::string>{"First", "Second"}, 0)
        KKLABEL(label, "First page")
        KKSEPARATOR(line)
        KKBUTTON(button, "Test")
        KKCONTAINER()
            KKIMAGEBOX(image, Image::makeUnicolor(Image::rgba(100, 150, 200), 24, 16))
            KKCOLOR(color, Image::rgba(30, 80, 120))
        KKEND(swatches)
    KKEND(pages)
    int clicks = 0;
    int changes = 0;
    void doesInit() override {
        setLayoutGrid(1);
        setSize({500, 300});
        pages.label.setGrow(true, false);
        pages.button.setGrow(true, false);
        // Model lock is set before native creation of the tab strip.
        pages.lockSelection(true);
        pages.swatches.setLayoutGrid(2);
        pages.button.onClick = [this](Node*) { ++clicks; };
        pages.onChange = [this](TabControl* tabs) {
            ++changes;
            pages.label.setText(tabs->items().at(tabs->selection()));
        };
    }
KKEND()

// The reported TextProfileDialog shape, with no explicit size request.
KKEXTEND(Dialog, NativeModalTest)
    KKLABEL(fontLabel, "TTF font")
    KKCOMBOBOX(font, std::vector<std::string>{}, -1)
    KKLABEL(textLabel, "Text")
    KKTEXT(text, "Text")
    KKLABEL(sizeLabel, "Font size (em, mm)")
    KKTEXT(size, "10")
    KKCONTAINER()
        KKLABEL(xLabel, "Offset X (mm)")
        KKTEXT(x, "0")
        KKLABEL(yLabel, "Offset Y (mm)")
        KKTEXT(y, "0")
    KKEND(offset)
    KKLABEL(bounds)
    KKLABEL(error)
    KKCONTAINER()
        KKBUTTON(preview, "Preview size")
        KKBUTTON(apply, "Add to profile")
        KKBUTTON(cancel, "Cancel")
    KKEND(buttons)
    std::function<void()> closing;
    void doesInit() override {
        setLayoutGrid(1);
        offset.setLayoutGrid(2);
        buttons.setLayoutGrid(3);
        font.setGrow(true, false);
        text.setGrow(true, false);
        setDefaultButton(&buttons.apply);
        setInitialFocus(&text);
    }
    bool doesClose() override {
        if (closing) closing();
        return true;
    }
KKEND()

static bool nativeChildrenFit(const Container& container) {
    const auto bounds = container.rectGlobal();
    for (auto* child : container.children()) {
        if (!child->visible()) continue;
        RECT rect {};
        if (!GetWindowRect(static_cast<HWND>(child->nativeWnd), &rect) ||
            rect.left < bounds.left() || rect.top < bounds.top() ||
            rect.right > bounds.right() || rect.bottom > bounds.bottom())
            return false;
        if (auto* nested = child->as<Container>(); nested && !nativeChildrenFit(*nested))
            return false;
    }
    return true;
}

static void check(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}

int main() {
    try {
        NativeTabsTest dialog;
        dialog.setVisible(true);
        dialog.updateLayout(true);
        const auto host = static_cast<HWND>(dialog.pages.nativeWnd);
        const auto label = static_cast<HWND>(dialog.pages.label.nativeWnd);
        const auto button = static_cast<HWND>(dialog.pages.button.nativeWnd);
        const auto line = static_cast<HWND>(dialog.pages.line.nativeWnd);
        const auto strip = FindWindowExW(host, nullptr, WC_TABCONTROLW, nullptr);
        const auto page = GetParent(label);
        check(strip && page && GetParent(page) == host, "native tab host and page");
        check(GetParent(button) == page && GetParent(line) == page, "widgets are native children of the page");
        check(dialog.pages.selectionLocked() && !IsWindowEnabled(strip), "initial tab selection lock");
        check(IsWindowEnabled(host) && IsWindowEnabled(page) && IsWindowEnabled(button),
              "initial lock leaves host, page and its children enabled");
        dialog.pages.lockSelection(false);
        check(IsWindowEnabled(strip), "unlock enables the tab strip");

        auto checkPage = [&] {
            RECT display {};
            GetClientRect(strip, &display);
            TabCtrl_AdjustRect(strip, FALSE, &display);
            RECT actual {};
            GetWindowRect(page, &actual);
            MapWindowPoints(HWND_DESKTOP, host, reinterpret_cast<POINT*>(&actual), 2);
            check(EqualRect(&display, &actual), "page matches the native display rectangle");
            RECT lineRect {};
            GetClientRect(line, &lineRect);
            check(lineRect.bottom - lineRect.top == 1, "separator has a one-pixel client height");
        };
        checkPage();

        // The native button image list must preserve the supplied resolution,
        // including rectangular images and replacement by a smaller icon.
        dialog.pages.button.setSize({128, 40});
        for (const Vec dimensions : {Vec{32, 32}, Vec{24, 32}, Vec{16, 16}}) {
            dialog.pages.button.setIcon(Image::makeUnicolor(Image::rgba(30, 80, 200),
                                                            dimensions.x, dimensions.y));
            BUTTON_IMAGELIST images {};
            check(SendMessageW(button, BCM_GETIMAGELIST, 0, reinterpret_cast<LPARAM>(&images)) != 0,
                  "native button has an image list");
            int width = 0, height = 0;
            check(ImageList_GetIconSize(images.himl, &width, &height) &&
                  width == dimensions.x && height == dimensions.y,
                  "native button preserves icon dimensions");
        }
        dialog.pages.button.setIcon(Image{});

        // Simulate the initial bitmap assignments followed by showDialog's
        // layout pass. Subsequent replacements must not resize either HWND.
        auto& image = dialog.pages.swatches.image;
        auto& color = dialog.pages.swatches.color;
        native->update(&image, KlickKitNative::UM_Image);
        native->update(&color, KlickKitNative::UM_Image);
        dialog.updateLayout(true);
        auto checkImageRect = [&](ImageBox& box) {
            RECT actual {};
            check(GetWindowRect(static_cast<HWND>(box.nativeWnd), &actual), "image window rectangle");
            const auto expected = box.rectGlobal() + box.nativeInsets();
            check(actual.left == expected.left() && actual.top == expected.top() &&
                  actual.right == expected.right() && actual.bottom == expected.bottom(),
                  "bitmap HWND matches the layout rectangle including padding");
            return actual;
        };
        const auto initialImage = checkImageRect(image);
        const auto initialColor = checkImageRect(color);
        image.setImage(Image::makeUnicolor(Image::rgba(220, 100, 60), 24, 16));
        color.setColor(Image::rgba(140, 50, 180));
        const auto updatedImage = checkImageRect(image);
        const auto updatedColor = checkImageRect(color);
        check(EqualRect(&initialImage, &updatedImage) && EqualRect(&initialColor, &updatedColor),
              "same-sized image and color updates preserve HWND rectangles");
        image.setImage(Image::makeUnicolor(Image::rgba(220, 100, 60), 40, 20));
        checkImageRect(image);
        checkImageRect(color);
        check(image.size() == Vec(40, 20), "different image dimensions trigger layout");

        HDC dc = GetDC(label);
        check(dc != nullptr, "label DC");
        const auto brush = SendMessageW(page, WM_CTLCOLORSTATIC, reinterpret_cast<WPARAM>(dc),
                                        reinterpret_cast<LPARAM>(label));
        ReleaseDC(label, dc);
        check(brush == reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW)), "page uses system window background");

        SendMessageW(page, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(button), BN_CLICKED),
                     reinterpret_cast<LPARAM>(button));
        check(dialog.clicks == 1, "page forwards child button notifications");
        TabCtrl_SetCurSel(strip, 1);
        NMHDR notification {strip, 0, static_cast<UINT>(TCN_SELCHANGE)};
        SendMessageW(host, WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&notification));
        check(dialog.pages.selection() == 1 && dialog.changes == 1, "native tab selection notification");
        check(dialog.pages.button.nativeWnd == button, "tab change does not recreate children");

        dialog.pages.lockSelection(true);
        check(!IsWindowEnabled(strip) && IsWindowEnabled(host) && IsWindowEnabled(page)
              && IsWindowEnabled(button) && dialog.pages.button.enabled(),
              "locking disables only the native strip");
        notification.code = static_cast<UINT>(TCN_SELCHANGING);
        check(SendMessageW(host, WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&notification)) != 0,
              "native selection veto while locked");
        // Even a late notification from a native change must not change the model.
        TabCtrl_SetCurSel(strip, 0);
        notification.code = static_cast<UINT>(TCN_SELCHANGE);
        SendMessageW(host, WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&notification));
        check(dialog.pages.selection() == 1 && TabCtrl_GetCurSel(strip) == 1 && dialog.changes == 1,
              "locked native change is silently restored");
        SendMessageW(page, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(button), BN_CLICKED),
                     reinterpret_cast<LPARAM>(button));
        check(dialog.clicks == 2, "child button still works with selection locked");
        dialog.pages.setSelection(0);
        check(TabCtrl_GetCurSel(strip) == 0 && dialog.pages.selection() == 0 && dialog.changes == 1,
              "programmatic selection still works while locked");
        dialog.pages.setEnabled(false);
        dialog.pages.lockSelection(false);
        check(!IsWindowEnabled(strip) && !IsWindowEnabled(button), "unlock cannot override disabled parent");
        dialog.pages.lockSelection(true);
        dialog.pages.setEnabled(true);
        check(!IsWindowEnabled(strip) && IsWindowEnabled(button), "reenabling page preserves selection lock");
        dialog.pages.lockSelection(false);
        check(IsWindowEnabled(strip) && IsWindowEnabled(button), "unlock restores tab input");
        notification.code = static_cast<UINT>(TCN_SELCHANGING);
        check(SendMessageW(host, WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&notification)) == 0,
              "unlocked selection permitted");
        TabCtrl_SetCurSel(strip, 1);
        notification.code = static_cast<UINT>(TCN_SELCHANGE);
        SendMessageW(host, WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&notification));
        check(dialog.pages.selection() == 1 && dialog.changes == 2, "native selection works after unlocking");

        dialog.setSize({680, 420});
        dialog.updateLayout(true);
        checkPage();
        InvalidateRect(line, nullptr, FALSE);
        UpdateWindow(line);
        check(!GetUpdateRect(line, nullptr, FALSE), "separator consumes the paint region");
        // Open a modal from a focused child, then another modal from that
        // modal. Closing either must restore its immediate caller and focus.
        const auto mainWindow = static_cast<HWND>(dialog.nativeWnd);
        SetActiveWindow(mainWindow);
        SetFocus(button);
        check(GetActiveWindow() == mainWindow && GetFocus() == button,
              "main window has focus before modal call");
        {
            NativeModalTest outer;
            const auto outerWindow = static_cast<HWND>(outer.nativeWnd);
            const auto outerFocus = static_cast<HWND>(outer.text.nativeWnd);
            bool initialFit = false, minimumFit = false, trackingSize = false;
            bool nestedRestored = false, mainStillDisabled = false;
            outer.closing = [&] {
                initialFit = nativeChildrenFit(outer);
                outer.setSize({1, 1});
                minimumFit = nativeChildrenFit(outer);
                MINMAXINFO info {};
                SendMessageW(outerWindow, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&info));
                const auto minimum = outer.layoutMinSize(true);
                trackingSize = info.ptMinTrackSize.x == minimum.x && info.ptMinTrackSize.y == minimum.y;
                NativeModalTest inner;
                PostMessageW(static_cast<HWND>(inner.nativeWnd), WM_CLOSE, 0, 0);
                inner.showModal();
                nestedRestored = GetActiveWindow() == outerWindow && GetFocus() == outerFocus;
                mainStillDisabled = !IsWindowEnabled(mainWindow);
            };
            PostMessageW(outerWindow, WM_CLOSE, 0, 0);
            outer.showModal();
            check(initialFit && minimumFit && trackingSize, "all modal widgets fit at initial and minimum size");
            check(nestedRestored && mainStillDisabled, "nested modal restores immediate caller");
        }
        check(IsWindowEnabled(mainWindow) && GetActiveWindow() == mainWindow && GetFocus() == button,
              "modal close restores main window and previous focused widget");
        dialog.close();
        std::cout << "Native layout, modal focus, tab, separator and image smoke test passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
