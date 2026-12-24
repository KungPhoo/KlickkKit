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
    KKEND(pages)
    int clicks = 0;
    int changes = 0;
    void doesInit() override {
        setLayoutGrid(1);
        setSize({500, 300});
        pages.label.setGrow(true, false);
        pages.button.setGrow(true, false);
        pages.button.onClick = [this](Node*) { ++clicks; };
        pages.onChange = [this](TabControl* tabs) {
            ++changes;
            pages.label.setText(tabs->items().at(tabs->selection()));
        };
    }
KKEND()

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

        dialog.setSize({680, 420});
        dialog.updateLayout(true);
        checkPage();
        InvalidateRect(line, nullptr, FALSE);
        UpdateWindow(line);
        check(!GetUpdateRect(line, nullptr, FALSE), "separator consumes the paint region");
        dialog.close();
        std::cout << "Native tab and separator smoke test passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
