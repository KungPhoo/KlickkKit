#include "klickkit_native.h"
#include <cassert>
#include <iostream>

using namespace KK;

struct TestBackend : KlickKitNative {
    int itemUpdates = 0, selectionUpdates = 0, expansionUpdates = 0;
    bool createNode(Node* node) override { node->nativeWnd = node; return true; }
    bool destroyNode(Node* node) override { node->nativeWnd = nullptr; return true; }
    Vec fontSize() override { return { 8, 16 }; }
    Node* showDialog(Dialog* d, bool) override { return d; }
    void closeDialog(Dialog*) override {}
    void update(Node*, UpdateMask what) override {
        if (what == UM_TreeItems) ++itemUpdates;
        if (what == UM_TreeSelection) ++selectionUpdates;
        if (what == UM_TreeExpansion) ++expansionUpdates;
    }
    void invalidate(NativeView*) override {}
    void captureMouse(NativeView*) override {}
    void releaseMouse(NativeView*) override {}
    void focus(NativeView*) override {}
};

bool KK::InitNativeBackend() {
    static TestBackend backend;
    KK::native = &backend;
    return true;
}

struct Demo : Dialog {
    TreeView tree { "tree" };
    EndOfScope end;
    Demo() : Dialog("demo") {}
    void doesInit() override {
        tree.setItems({
            {"root", "Root", 0, false},
            {"branch", "Branch", 1, false},
            {"leaf", "Leaf", 2, false, false, Image::makeUnicolor(Image::rgba(255, 0, 0))},
            {"second", "Second root", 0}
        });
    }
};

int main() {
    Demo demo;
    auto& tree = demo.tree;
    auto* backend = static_cast<TestBackend*>(native);
    assert(demo.children().size() == 1 && demo.children()[0] == &tree);
    assert(tree.children().empty());
    assert(tree.type() == "TreeView");
    assert(tree.style().dynamicWidth && tree.style().dynamicHeight);
    assert(backend->itemUpdates == 1);
    assert(tree.items()[0].hasChildren && tree.items()[1].hasChildren);
    assert(!tree.items()[2].hasChildren && !tree.items()[2].expanded);
    assert(tree.items()[2].icon.width() == 16);
    int changes = 0, expansions = 0, activations = 0;
    tree.onChange = [&](TreeView*) { ++changes; };
    tree.onExpand = [&](TreeView*, const std::string& id, bool expanded) {
        assert(id == "root" && expanded);
        ++expansions;
    };
    tree.onActivate = [&](TreeView* t, const std::string& id) {
        assert(id == "branch");
        t->setItems({ {"new", "New root"} });
        assert(id == "branch"); // event ID is stable after model replacement
        ++activations;
    };

    tree.setSelected("leaf");
    assert(tree.selected() == "leaf");
    assert(tree.items()[0].expanded && tree.items()[1].expanded);
    assert(changes == 0 && expansions == 0 && backend->selectionUpdates == 1);
    tree.setExpanded("root", false);
    assert(tree.selected() == "root" && !tree.items()[0].expanded);
    assert(backend->expansionUpdates == 1 && changes == 0);

    auto invalid = [&](std::vector<TreeView::Item> rows) {
        bool threw = false;
        try { tree.setItems(std::move(rows)); } catch (const std::invalid_argument&) { threw = true; }
        assert(threw && tree.items().size() == 4 && tree.selected() == "root");
    };
    invalid({ {"a", "A", 1} });
    invalid({ {"a", "A"}, {"b", "B", 2} });
    invalid({ {"a", "A"}, {"a", "Duplicate"} });
    invalid({ {"", "Invalid"} });
    invalid({ {"a", "A", -1} });
    try { tree.setSelected("missing"); assert(false); } catch (const std::invalid_argument&) {}
    backend->treeItemExpanded(&tree, "root", true);
    assert(tree.items()[0].expanded && expansions == 1);
    backend->treeSelectionChanged(&tree, "branch");
    backend->treeSelectionChanged(&tree, "branch");
    assert(tree.selected() == "branch" && changes == 1);
    backend->treeItemActivated(&tree, "branch");
    assert(activations == 1 && tree.items().size() == 1 && tree.selected().empty());
    tree.setItems({});
    assert(tree.items().empty());
    std::cout << "TreeView model tests passed\n";
}
