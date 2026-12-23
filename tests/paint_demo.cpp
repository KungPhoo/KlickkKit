// Backend-independent smoke test of the paint example and its GUI model.
// Compile separately from the Win32 backend (see the README).
#define main paintExampleMain
#include "../examples/paint.cpp"
#undef main
#include <cassert>
#include <unordered_map>

struct PaintTestBackend : KlickKitNative {
    std::function<void(Dialog*)> modalAction;
    int captureCount = 0;
    int releaseCount = 0;
    std::unordered_map<Node*, Vec> nativeSizes;

    Vec fontSize() override { return {8, 16}; }
    bool createNode(Node* node) override {
        node->nativeWnd = node;
        if (node->is<Group>()) setNativeInsets(node, {17, 7, 7, 7});
        else if (node->is<Button>()) setNativeInsets(node, {4, 4, 4, 4});
        else if (node->is<TreeView>() || node->is<Text>()) setNativeInsets(node, {2, 2, 2, 2});
        else if (node->is<ScrollView>()) setNativeInsets(node, {0, 0, 16, 16});
        nativeSizes[node] = {};
        return true;
    }
    bool destroyNode(Node* node) override {
        nativeSizes.erase(node);
        node->nativeWnd = nullptr;
        return true;
    }
    void resize(Node* node) {
        if (!node->nativeWnd || nativeSizes[node] == node->size()) return;
        nativeSizes[node] = node->size();
        if (node->onResize) node->onResize(node);
    }
    void resizeTree(Node* root) {
        resize(root);
        for (auto* child : root->children()) resizeTree(child);
    }
    void update(Node* node, UpdateMask what) override {
        if (!node->nativeWnd) return;
        if (what == UM_Layout) resizeTree(node);
        else if (what == UM_Size) resize(node);
    }
    Node* showDialog(Dialog* dialog, bool) override {
        dialog->setVisible(true);
        dialog->updateLayout(true);
        dialog->updateLayout(true);
        if (modalAction) modalAction(dialog);
        return dialog->result;
    }
    void closeDialog(Dialog*) override {}
    void invalidate(NativeView*) override {}
    void captureMouse(NativeView*) override { ++captureCount; }
    void releaseMouse(NativeView*) override { ++releaseCount; }
    void focus(NativeView*) override {}
};

bool KK::InitNativeBackend() {
    static PaintTestBackend backend;
    KK::native = &backend;
    return true;
}

int main() {
    PaintDialog form;
    form.showModal();
    auto& backend = *static_cast<PaintTestBackend*>(native);

    assert(form.canvas && form.layers && form.history && form.brushSize && form.tool);
    assert(form.strokes.size() == 4 && form.layers->selected() == "drawing");
    assert(form.workspace.work.children().size() == 3);
    assert(form.workspace.inspector.children().size() == 3);
    assert(form.toolbar.tabs.children().size() == 3);
    assert(!form.toolbar.ribbon.children().empty());
    assert(form.canvas->size().x > 0 && form.canvas->size().y > 0);
    assert(form.toolbar.rect().bottom() <= form.workspace.rect().top());
    assert(form.workspace.rect().bottom() <= form.status.rect().top());
    const Page page(form.canvas->size());
    const auto middle = page.viewPoint({documentWidth / 2, documentHeight / 2});
    Node::MouseInput mouse;
    mouse.buttonBits = 1;
    mouse.position = middle;
    form.canvas->onMouseInput(form.canvas, &mouse);
    mouse.position.x += 10;
    form.canvas->onMouseInput(form.canvas, &mouse);
    mouse.buttonBits = 0;
    form.canvas->onMouseInput(form.canvas, &mouse);
    assert(form.strokes.size() == 5 && form.strokes.back().points.size() == 2);
    assert(backend.captureCount == 1 && backend.releaseCount == 1);
    form.undo();
    assert(form.strokes.size() == 4);

    form.selectTool(true);
    assert(form.eraser && form.tool->selection() == 1);
    form.brushSize->setText("24");
    form.brushSize->onChange(form.brushSize);
    assert(form.settings.brushSize == 24);
    form.brushSize->setText("invalid");
    form.brushSize->onChange(form.brushSize);
    assert(form.settings.brushSize == 24);
    form.selectTool(false);

    // Check an actual splitter drag and both toolbar tabs.
    auto before = form.workspace.work.fraction();
    Node::MouseInput drag;
    drag.buttonBits = 1;
    drag.screenPosition = {100, 100};
    auto& grip = form.workspace.work.grip;
    grip.onMouseInput(&grip, &drag);
    drag.screenPosition.x += 35;
    grip.onMouseInput(&grip, &drag);
    drag.buttonBits = 0;
    grip.onMouseInput(&grip, &drag);
    assert(form.workspace.work.fraction() > before);
    form.toolbar.selectTab(1);
    assert(form.toolbar.activeTab() == 1);
    form.toolbar.selectTab(0);

    // Narrowing the window must fold at least one group into a flyout.
    const auto fullSize = form.size();
    form.setSize({600, fullSize.y});
    Button* folded = nullptr;
    for (auto* child : form.toolbar.ribbon.children())
        if (auto* button = child->as<Button>()) { folded = button; break; }
    assert(folded && "toolbar should collapse a group at narrower widths");
    bool flewOut = false;
    backend.modalAction = [&](Dialog* dlg) {
        assert(dlg->is<Bubble>());
        auto* button = dlg->childrenTree().back()->as<Button>();
        assert(button);
        flewOut = true;
        // Dismiss without executing an action in this test.
    };
    folded->onClick(folded);
    assert(flewOut);
    backend.modalAction = {};
    form.setSize(fullSize);

    // Real option widgets are constructed; fake the modal OK action.
    backend.modalAction = [](Dialog* dlg) {
        auto* options = dynamic_cast<PaintOptions*>(dlg);
        assert(options);
        assert(options->presetGroup.presets.contentSize().y > options->presetGroup.presets.size().y);
        auto& scroll = options->presetGroup.presets;
        scroll.setScrollOffset({0, 100});
        assert(scroll.scrollOffset().y > 0);
        options->fields.name.setText("Test drawing");
        options->fields.paper.setSelection(1);
        options->grid.setState(CheckBox::State::Mixed);
        options->presetGroup.presets.p32.onClick(&options->presetGroup.presets.p32);
        options->buttons.apply.onClick(&options->buttons.apply);
    };
    form.openOptions();
    assert(form.settings.name == "Test drawing" && form.settings.brushSize == 32);
    assert(form.settings.paper == 1 && form.settings.grid == CheckBox::State::Mixed);
    assert(form.layers->items().front().text == "Test drawing");

    backend.modalAction = [](Dialog* dlg) {
        auto* options = dynamic_cast<PaintOptions*>(dlg);
        assert(options);
        options->fields.name.setText("Cancelled title");
        options->buttons.cancel.onClick(&options->buttons.cancel);
    };
    form.openOptions();
    assert(form.settings.name == "Test drawing");

    backend.modalAction = [](Dialog* dlg) {
        auto* message = dynamic_cast<MessageDialog*>(dlg);
        assert(message && !message->message.empty());
        message->bottomRow.buttonOK.onClick(&message->bottomRow.buttonOK);
    };
    form.clearDocument();
    assert(form.strokes.empty());
    form.sampleDocument();
    assert(form.strokes.size() == 4);
    backend.modalAction = {};
    std::cout << "Paint demo smoke test passed\n";
}
