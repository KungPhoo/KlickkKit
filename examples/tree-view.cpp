#include "klickkit.h"

using namespace KK;

KKEXTEND(Dialog, TreeDemo)
    KKGROUP("Projects")
        KKTREEVIEW(tree)
    KKEND(group)
    KKLABEL(status, "Select a tree item")
    KKBUTTON(reset, "Reset items")

    void doesInit() override {
        setLayoutGrid(1);
        setSize({480, 400});
        group.setLayoutGrid(1);
        group.tree.setTooltip("Use the arrow keys to navigate or expand folders");
        group.tree.onChange = [this](TreeView* tree) {
            status.setText("Selected: " + tree->selected());
        };
        group.tree.onActivate = [this](TreeView*, const std::string& id) {
            status.setText("Activated: " + id);
        };
        group.tree.onExpand = [this](TreeView*, const std::string& id, bool expanded) {
            status.setText(id + (expanded ? " expanded" : " collapsed"));
        };
        reset.onClick = [this](Node*) { populate(); };
        populate();
    }

    void populate() {
        Image folder = Image::makeUnicolor(0, 16, 16);
        folder.fillRect(Rect { 1, 4, 13, 9 }, Image::rgba(220, 165, 49));
        folder.fillRect(Rect { 1, 2, 6, 3 }, Image::rgba(235, 190, 65));
        group.tree.setItems({
            {"root", "Projects", folder, {
                {"cpp", "C++", folder, {
                    {"kk", "KlickKit"}
                }},
                {"java", "Java"}
            }}
        });
        group.tree.setSelected("kk");
        status.setText("Selected: kk");
    }
KKEND()

int main() {
    TreeDemo dialog;
    dialog.showModal();
}
