#include "klickkit.h"
#include "klickkit_extra.h"
#ifdef _WIN32
#include <Windows.h>
#endif

using namespace KK;

// clang-format off
KKEXTEND(Dialog, FeatureDemo)
    KKCONTAINER()
        KKCHECKBOX(threeState, "Three-state checkbox")
        KKCOMBOBOX(editableCombo, std::vector<std::string>{"One", "Two", "Three"}, 0, true)
        KKNATIVEVIEW(canvas)
    KKEND(controls)

    KKTREEVIEW(tree)
    KKSCROLLVIEW()
        KKLABEL(scrollLabel, "ScrollView with ordinary KlickKit controls")
    KKEND(scroller)

    KKNODE(KK::Splitter, splitter)
    KKNODE(KK::TabbedToolbar, toolbar)

    void doesInit() override {
        setLayoutGrid(1);
        setSize({720, 640});
        controls.setLayoutGrid(1);
        controls.threeState.setTooltip("Cycles through unchecked, checked and mixed");
        controls.editableCombo.setTooltip("Select or enter your own text");
        controls.canvas.setTooltip("Native paint view");
#ifdef _WIN32
        controls.canvas.onPaint = [](NativeView* v) {
            HDC dc = reinterpret_cast<HDC>(v->nativePaintContext);
            RECT rc {};
            GetClientRect(reinterpret_cast<HWND>(v->nativeWnd), &rc);
            FillRect(dc, &rc, GetSysColorBrush(COLOR_WINDOW));
            TextOutW(dc, 8, 8, L"NativeView paint callback", 25);
        };
#endif
        // The native tree scrolls itself; no ScrollView is necessary.
        auto icon = Image::makeUnicolor(0, 16, 16);
        icon.fillRect(Rect { 1, 4, 13, 9 }, Image::rgba(220, 165, 49));
        icon.fillRect(Rect { 1, 2, 6, 3 }, Image::rgba(235, 190, 65));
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
        splitter.onReady = [](Splitter* s) {
            s->first.pushNode<Label>("left", "Left pane");
            s->second.pushNode<Label>("right", "Right pane");
        };
        toolbar.setTabs({
            {"Home", {{"Edit", {{"Copy", []{}}, {"Paste", []{}}}},
                      {"Files", {{"Open", []{}}, {"Save", []{}}}}}},
            {"View", {{"Display", {{"Zoom in", []{}}, {"Zoom out", []{}}}}}}
        });
    }
KKEND()
// clang-format on

int main() {
    FeatureDemo demo;
    demo.showModal();
}
