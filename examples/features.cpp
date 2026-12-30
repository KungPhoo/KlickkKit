#include "klickkit.h"
#include "klickkit_extra.h"
#ifdef _WIN32
#include <Windows.h>
#elif defined(__APPLE__)
#include <CoreGraphics/CoreGraphics.h>
#elif defined(KLICKKIT_GTK)
#include <cairo.h>
#endif

using namespace KK;

// clang-format off
KKEXTEND(Dialog, FeatureDemo)
    KKCONTAINER()
        KKCHECKBOX(threeState, "Three-state checkbox")
        KKCOMBOBOX(editableCombo, std::vector<std::string>{"One", "Two", "Three"}, 0, true)
        KKCOLOR(accent, Image::rgba(40, 120, 200))
        KKNATIVEVIEW(canvas)
    KKEND(controls)

    KKTREEVIEW(tree)
    KKSCROLLVIEW()
        KKLABEL(scrollLabel, "ScrollView with ordinary KlickKit controls")
    KKEND(scroller)

    KKSPLITTER()
        KKLABEL(left, "Left pane")
        KKLABEL(center, "Middle pane")
        KKLABEL(right, "Right pane")
    KKEND(splitter)
    KKTABCONTROL(std::vector<std::string>{"First", "Second"}, 0)
        KKLABEL(pageLabel, "First tab page")
        KKSEPARATOR(line)
        KKBUTTON(pageButton, "A button inside the tab page")
    KKEND(pages)
    KKNODE(KK::TabbedToolbar, toolbar)

    void doesInit() override {
        setLayoutGrid(1);
        setSize({720, 640});
        controls.setLayoutGrid(1);
        controls.threeState.setTooltip("Cycles through unchecked, checked and mixed");
        controls.editableCombo.setTooltip("Select or enter your own text. Enter commits; Escape restores.");
        controls.editableCombo.onChange = [](List* c) { std::cout << "Changed: " << c->as<ComboBox>()->text() << '\n'; };
        controls.editableCombo.onCommit = [](ComboBox* c) { std::cout << "Committed: " << c->text() << '\n'; };
        controls.editableCombo.onCancel = [](ComboBox* c) { std::cout << "Cancelled: " << c->text() << '\n'; };
        controls.accent.setTooltip("Choose the accent color");
        controls.accent.onChange = [](Color* color) {
            std::cout << "Selected accent: " << std::hex << color->color() << std::dec << '\n';
        };
        controls.canvas.setTooltip("Native paint view");
#ifdef _WIN32
        controls.canvas.onPaint = [](NativeView* v) {
            HDC dc = reinterpret_cast<HDC>(v->nativePaintContext);
            RECT rc {};
            GetClientRect(reinterpret_cast<HWND>(v->nativeWnd), &rc);
            FillRect(dc, &rc, GetSysColorBrush(COLOR_WINDOW));
            TextOutW(dc, 8, 8, L"NativeView paint callback", 25);
        };
#elif defined(__APPLE__)
        controls.canvas.onPaint = [](NativeView* v) {
            auto dc = static_cast<CGContextRef>(v->nativePaintContext);
            CGContextSetRGBFillColor(dc, .20, .45, .70, 1);
            CGContextFillRect(dc, CGRectMake(8, 8, 70, 30));
        };
#elif defined(KLICKKIT_GTK)
        controls.canvas.onPaint = [](NativeView* v) {
            auto dc = static_cast<cairo_t*>(v->nativePaintContext);
            cairo_set_source_rgb(dc, .20, .45, .70);
            cairo_rectangle(dc, 8, 8, 70, 30);
            cairo_fill(dc);
        };
#endif
        // The native tree scrolls itself; no ScrollView is necessary.
        auto icon = Image::makeUnicolor(0, 16, 16);
        icon.fillRect(KK::Rect { 1, 4, 13, 9 }, Image::rgba(220, 165, 49));
        icon.fillRect(KK::Rect { 1, 2, 6, 3 }, Image::rgba(235, 190, 65));
        tree.setItems({
            {"root", "Root", icon, {
                {"a", "First child", icon, {
                    {"a1", "Grandchild"}
                }},
                {"b", "Second child"}
            }},
        });
        tree.setSelected("a1");
        tree.setTooltip("Select or expand a tree item");
        tree.onChange = [](TreeView* t) {
            std::cout << "Selected: " << t->selected() << '\n';
        };
        tree.onActivate = [](TreeView*, const std::string& id) {
            std::cout << "Activated: " << id << '\n';
        };
        splitter.setGrow(true, false);
        splitter.setSize({680, 130});
        splitter.setWeights({1, 2, 1});
        pages.setGrow(true, false);
        pages.pageLabel.setGrow(true, false);
        pages.pageButton.setGrow(true, false);
        pages.onChange = [this](TabControl* tabs) {
            pages.pageLabel.setText(tabs->selection() == 0 ? "First tab page" : "Second tab page");
        };
        pages.pageButton.onClick = [this](Node*) {
            pages.pageLabel.setText("Clicked inside the tab page");
        };
        toolbar.setTabs({
            {"Home", {
                {"Edit", {
                    {"Copy", []{}, icon, "Copy (demo)"},
                    {"Paste", []{}, {}, "Unavailable when nothing is copied", false},
                    {"Toggle", [this] {
                        std::cout << "Checked: " << toolbar.action(0, 0, 2).checked << '\n';
                    }, {}, "A checkable command", true, true, false}
                }},
                {"Files", {
                    {"Open...", [this] {
                        FileDialog picker;
                        picker.filters = {{"All files", "*.*"}};
                        if (auto path = picker.showModal(this)) std::cout << *path << '\n';
                    }, icon, "Choose a file"},
                    {"Save...", [this] {
                        FileDialog picker;
                        picker.mode = FileDialog::Mode::Save;
                        picker.defaultExtension = "txt";
                        picker.filters = {{"Text files", "*.txt"}};
                        if (auto path = picker.showModal(this)) std::cout << *path << '\n';
                    }},
                    {"Folder...", [this] {
                        FolderDialog picker;
                        if (auto path = picker.showModal(this)) std::cout << *path << '\n';
                    }}
                }}
            }},
            {"View", {{"Display", {
                {"Color...", [this] {
                    ColorDialog picker;
                    if (auto color = picker.showModal(this)) {
                        std::cout << "Selected color: " << std::hex << *color << std::dec << '\n';
                    }
                }, icon, "Choose a color"}
            }}}}
        });
    }
KKEND()
// clang-format on

int main() {
    FeatureDemo demo;
    demo.showModal();
}
