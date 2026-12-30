// Native smoke tests for the GTK and Cocoa backends. Run on a desktop or
// under Xvfb (GTK); a UI-thread timer drives real native controls.
#include "klickkit_extra.h"
#include <cstdlib>
#include <iostream>

#ifdef __APPLE__
#import <AppKit/AppKit.h>
#else
#include <gtk/gtk.h>
#endif

using namespace KK;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "Native smoke test failed: " << message << '\n';
        std::abort();
    }
}

KKEXTEND(Dialog, NativeSmoke)
    KKTABCONTROL(std::vector<std::string>{"First", "Second"}, 0)
        KKBUTTON(command, "Command")
        KKCHECKBOX(checkBox, "Checkbox", CheckBox::State::Unchecked, true)
        KKTEXT(edit, "Original")
        KKCOMBOBOX(combo, (std::vector<std::string>{"One", "Two"}), 0, true)
    KKEND(pages)
    KKTREEVIEW(tree)
    KKSCROLLVIEW()
        KKLABEL(longLabel, "Scroll content")
    KKEND(scroll)
    KKSPLITTER()
        KKLABEL(left, "Left")
        KKLABEL(right, "Right")
    KKEND(splitter)
    KKNATIVEVIEW(canvas)
    KKNODE(KK::TabbedToolbar, toolbar)

    int clicks = 0, changes = 0, tabsChanged = 0, paints = 0;
    bool ran = false;
    void doesInit() override {
        setLayoutGrid(1);
        setSize({700, 680});
        pages.setLayoutGrid(1);
        pages.command.setSize({150, 70});
        pages.command.setCheckable(true);
        pages.command.setIcon(Image::makeUnicolor(Image::rgba(30, 100, 200), 24, 16));
        pages.command.setIconPosition(Button::IconPosition::Above);
        pages.command.onClick = [this](Node*) { ++clicks; };
        pages.checkBox.onChange = [this](CheckBox*) { ++changes; };
        pages.onChange = [this](TabControl*) { ++tabsChanged; };
        pages.lockSelection(true);
        tree.setItems({{"root", "Root", Image::makeUnicolor(Image::rgba(80, 130, 170)), {
            {"child", "Child"}}}});
        tree.setSelected("child");
        scroll.longLabel.setSize({300, 180});
        scroll.longLabel.setGrow(false, false);
        scroll.setMinSize({180, 90});
        splitter.setSize({300, 50});
        splitter.setGrow(true, false);
        canvas.setMinSize({80, 40});
        canvas.onPaint = [this](NativeView* view) {
            check(view->nativePaintContext != nullptr, "native paint context");
            ++paints;
        };
        toolbar.setTabs({{"Home", {{"Tools", {{"Paint", []{},
            Image::makeUnicolor(Image::rgba(80, 130, 170), 32, 32)}}}}}});
        setInitialFocus(&pages.edit);
    }

    void exercise() {
        check(nativeWnd && pages.nativeWnd && pages.command.nativeWnd && tree.nativeWnd &&
            scroll.nativeWnd && canvas.nativeWnd && splitter.handle(0).nativeWnd, "native hierarchy");
        check(pages.selectionLocked() && pages.selection() == 0, "initial tab lock");
#ifdef __APPLE__
        auto* tabs = (__bridge NSTabView*)pages.nativeWnd;
        auto* command = (__bridge NSButton*)pages.command.nativeWnd;
        auto* checkbox = (__bridge NSButton*)pages.checkBox.nativeWnd;
        auto* outline = (NSOutlineView*)((__bridge NSScrollView*)tree.nativeWnd).documentView;
        check(command.imagePosition == NSImageAbove && command.image.size.width == 24, "AppKit stacked icon");
        check(outline.numberOfRows == 2 && outline.selectedRow == 1, "native outline selection and expansion");
        [tabs selectTabViewItemAtIndex:1];
        check([tabs indexOfTabViewItem:tabs.selectedTabViewItem] == 0, "native tab veto");
        [command performClick:nil];
        [checkbox performClick:nil]; [checkbox performClick:nil]; [checkbox performClick:nil];
#else
        auto* tabs = GTK_NOTEBOOK(pages.nativeWnd);
        auto* command = GTK_BUTTON(pages.command.nativeWnd);
        auto* checkbox = GTK_BUTTON(pages.checkBox.nativeWnd);
        auto* outline = GTK_TREE_VIEW(gtk_bin_get_child(GTK_BIN(tree.nativeWnd)));
        check(gtk_button_get_image_position(command) == GTK_POS_TOP, "GTK stacked icon");
        auto* nativeImage = gtk_button_get_image(command);
        check(nativeImage && gdk_pixbuf_get_width(gtk_image_get_pixbuf(GTK_IMAGE(nativeImage))) == 24, "native icon resolution");
        GtkTreeIter iter; GtkTreeModel* model = nullptr;
        check(gtk_tree_selection_get_selected(gtk_tree_view_get_selection(outline), &model, &iter), "native tree selection");
        auto* path = gtk_tree_model_get_path(model, &iter);
        check(gtk_tree_path_get_depth(path) == 2, "native expanded tree");
        gtk_tree_path_free(path);
        gtk_notebook_set_current_page(tabs, 1);
        check(gtk_notebook_get_current_page(tabs) == 0, "native tab veto");
        gtk_button_clicked(command);
        gtk_button_clicked(checkbox); gtk_button_clicked(checkbox); gtk_button_clicked(checkbox);
#endif
        check(clicks == 1 && pages.command.checked(), "checkable command inside locked tab");
        check(changes == 3 && pages.checkBox.state() == CheckBox::State::Unchecked, "checkbox cycles through three states");
        check(tabsChanged == 0, "locked tab does not notify");
        pages.setSelection(1);
        check(pages.selection() == 1 && tabsChanged == 0, "programmatic tab change");
        pages.lockSelection(false);
#ifdef __APPLE__
        [tabs selectTabViewItemAtIndex:0];
        [command performClick:nil];
#else
        gtk_notebook_set_current_page(tabs, 0);
        gtk_button_clicked(command);
#endif
        check(pages.selection() == 0 && tabsChanged == 1 && clicks == 2, "native unlocked tab change, shared content");
        pages.command.setIconPosition(Button::IconPosition::Right);
#ifdef __APPLE__
        check(command.imagePosition == NSImageRight, "dynamic icon position");
#else
        check(gtk_button_get_image_position(command) == GTK_POS_RIGHT, "dynamic icon position");
#endif
        check(paints > 0, "native paint callback");
        ran = true;
        close();
    }
KKEND()

int main() {
#ifdef __APPLE__
    @autoreleasepool {
#endif
        NativeSmoke dialog;
        // Wait for paint/realize, then exercise the native controls on the
        // UI thread. The CTest timeout also catches modal-loop regressions.
        dialog.canvas.onTimer = [&](NativeView* view) {
            if (!dialog.paints) { view->invalidate(); return; }
            view->setTimerInterval(0);
            dialog.exercise();
        };
        dialog.canvas.setTimerInterval(100);
        dialog.showModal();
        check(dialog.ran, "modal loop ran and closed");
        std::cout << "Native controls smoke test passed\n";
#ifdef __APPLE__
    }
#endif
}
