#include "klickkit_native.h"
#include <cassert>
#include <iostream>

using namespace KK;

struct TestBackend : KlickKitNative {
    Node* focused=nullptr;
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
    void focus(Node* node) override { focused=node; }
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
            {"root", "Root", {
                {"branch", "Branch", {
                    {"leaf", "Leaf", Image::makeUnicolor(Image::rgba(255, 0, 0))}
                }}
            }},
            {"second", "Second root"}
        });
    }
};

struct InputDemo : Dialog {
    Text text{"text"};
    Button ok{"ok","OK"};
    NativeView viewport{"view"};
    CheckBox binary{"binary", "Binary"};
    CheckBox tri{"tri", "Tri-state", CheckBox::State::Unchecked, true};
    EndOfScope end;
    InputDemo() : Dialog("inputs") {}
    void doesInit() override {
        setDefaultButton(&ok);
        setInitialFocus(&text);
    }
};

int main() {
    // The tree is independent of KK::Node and can exist before a backend.
    const auto icon = Image::makeUnicolor(Image::rgba(255, 0, 0));
    const Tree menu {
        {"id_file", "File", {
            {"id_file_open", "Open"}, {"id_file_save", "Save"}
        }},
        {"id_edit", "Edit", icon, {
            {"id_edit_copy", "Copy", icon}, {"id_edit_paste", "Paste", {}}
        }},
        {"id_other", "Other", Tree { {"id_child", "Child"} }}
    };
    assert(menu[0].children.size() == 2);
    assert(menu[1].icon.width() == 16 && menu[1].children[0].icon.width() == 16);
    assert(menu[1].children[1].children.empty());
    assert(menu[2].children.size() == 1);

    Demo demo;
    auto& tree = demo.tree;
    auto* backend = static_cast<TestBackend*>(native);
    assert(demo.children().size() == 1 && demo.children()[0] == &tree);
    assert(tree.children().empty());
    assert(tree.type() == "TreeView");
    assert(tree.style().dynamicWidth && tree.style().dynamicHeight);
    assert(backend->itemUpdates == 1);
    assert(tree.items().size() == 2);
    assert(tree.items()[0].children.size() == 1);
    const auto& leaf = tree.items()[0].children[0].children[0];
    assert(leaf.id == "leaf" && leaf.children.empty());
    assert(leaf.icon.width() == 16 && !tree.isExpanded("leaf"));
    assert(!tree.isExpanded("root") && !tree.isExpanded("branch"));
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
    assert(tree.isExpanded("root") && tree.isExpanded("branch"));
    assert(changes == 0 && expansions == 0 && backend->selectionUpdates == 1);
    tree.setExpanded("root", false);
    assert(tree.selected() == "root" && !tree.isExpanded("root"));
    assert(backend->expansionUpdates == 1 && changes == 0);

    auto invalid = [&](Tree rows) {
        bool threw = false;
        try { tree.setItems(std::move(rows)); } catch (const std::invalid_argument&) { threw = true; }
        assert(threw && tree.items().size() == 2 && tree.selected() == "root");
    };
    invalid({ {"a", "A"}, {"a", "Duplicate"} });
    invalid({ {"a", "A", { {"a", "Duplicate child"} }} });
    invalid({ {"a", "A", { {"child", "C"} }}, {"b", "B", { {"child", "Duplicate across branches"} }} });
    invalid({ {"a", "A", { {"", "Invalid child"} }} });
    invalid({ {"", "Invalid root"} });
    try { tree.setSelected("missing"); assert(false); } catch (const std::invalid_argument&) {}
    backend->treeItemExpanded(&tree, "root", true);
    assert(tree.isExpanded("root") && expansions == 1);
    backend->treeSelectionChanged(&tree, "branch");
    backend->treeSelectionChanged(&tree, "branch");
    assert(tree.selected() == "branch" && changes == 1);
    int drops = 0, modified = 0;
    tree.onDrop = [&](TreeView*, const std::string& source, const std::string& target, TreeView::DropPosition position) {
        assert(source == "branch" && target == "second" && position == TreeView::DropPosition::Before);
        ++drops;
    };
    tree.onModifiedClick = [&](TreeView*, const std::string& id, bool ctrl, bool shift) {
        assert(id == "leaf" && ctrl && !shift);
        ++modified;
    };
    backend->treeItemDropped(&tree, "branch", "branch", TreeView::DropPosition::After);
    backend->treeItemDropped(&tree, "missing", "second", TreeView::DropPosition::Before);
    backend->treeItemDropped(&tree, "branch", "second", TreeView::DropPosition::Before);
    backend->treeModifiedClick(&tree, "leaf", false, false);
    backend->treeModifiedClick(&tree, "missing", true, false);
    backend->treeModifiedClick(&tree, "leaf", true, false);
    assert(drops == 1 && modified == 1 && tree.items().size() == 2 && tree.selected() == "branch");
    backend->treeItemActivated(&tree, "branch");
    assert(activations == 1 && tree.items().size() == 1 && tree.selected().empty());
    tree.setItems(menu);
    tree.setSelected("id_file_open");
    assert(tree.isExpanded("id_file") && !tree.isExpanded("id_edit"));
    tree.setExpanded("id_edit", true);
    tree.setItems(menu); // independent tree can be reused by other controls
    assert(tree.selected() == "id_file_open" && tree.isExpanded("id_edit"));
    tree.setItems({ {"id_edit", "Now a leaf"} });
    assert(tree.selected().empty() && !tree.isExpanded("id_edit"));
    tree.setItems({});
    assert(tree.items().empty());
    {
        InputDemo input;
        input.showModal();
        using State = CheckBox::State;
        assert(!input.binary.threeState() && input.tri.threeState());
        input.binary.setState(State::Checked);
        assert(input.binary.state() == State::Checked);
        input.binary.setState(State::Mixed);
        assert(input.binary.state() == State::Unchecked);
        input.tri.setState(State::Mixed);
        assert(input.tri.state() == State::Mixed);
        int applies=0;
        input.ok.onClick=[&](Node*) {++applies;};
        input.text.setFocus();
        assert(backend->focused==&input.text);
        input.setFocus(); // containers should not steal focus
        assert(backend->focused==&input.text);
        Node::KeyInput key{};
        key.key=Node::KeyInput::Key::Enter;
        assert(backend->dispatchKey(&input.text,key) && applies==1);
        input.text.multiline=true;
        key.handled=false;
        assert(!backend->dispatchKey(&input.text,key) && applies==1);
        input.text.multiline=false;
        input.ok.setEnabled(false);
        assert(!backend->dispatchKey(&input.text,key) && applies==1);
        input.ok.setEnabled(true);
        int leaves=0;
        input.viewport.onMouseInput=[&](Node*,Node::MouseInput* event) {
            if (event->action==Node::MouseInput::Action::Leave) ++leaves;
        };
        Node::MouseInput leave{};
        leave.action=Node::MouseInput::Action::Leave;
        backend->dispatchMouse(&input.viewport,leave);
        assert(leaves==1);
    }
    std::cout << "TreeView model tests passed\n";
}
