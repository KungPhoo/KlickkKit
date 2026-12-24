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
    int creations = 0, destructions = 0, layoutUpdates = 0, scrollUpdates = 0;
    int releaseCount = 0;
    std::unordered_map<Node*, Vec> nativeSizes;

    Vec fontSize() override { return {8, 16}; }
    bool createNode(Node* node) override {
        ++creations;
        node->nativeWnd = node;
        if (node->is<TabControl>()) setNativeInsets(node, {30, 3, 3, 3});
        else if (node->is<Group>()) setNativeInsets(node, {17, 7, 7, 7});
        else if (node->is<Button>()) setNativeInsets(node, {4, 4, 4, 4});
        else if (node->is<TreeView>() || node->is<Text>()) setNativeInsets(node, {2, 2, 2, 2});
        else if (node->is<ScrollView>()) setNativeInsets(node, {0, 0, 16, 16});
        nativeSizes[node] = {};
        return true;
    }
    bool destroyNode(Node* node) override {
        if (node->nativeWnd) ++destructions;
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
        if (what == UM_Layout) { ++layoutUpdates; resizeTree(node); }
        else if (what == UM_Scroll) ++scrollUpdates;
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
    assert(form.workspace.work.handle(0).cursor == NativeView::Cursor::ResizeHorizontal);
    assert(form.workspace.inspector.handle(0).cursor == NativeView::Cursor::ResizeVertical);
    assert(form.toolbar.tabs.items().size() == 3);
    assert(form.toolbar.tabs.selection() == 0);
    assert(!form.toolbar.ribbon.children().empty());
    assert(form.canvas->size().x > 0 && form.canvas->size().y > 0);
    assert(form.toolbar.rect().bottom() <= form.workspace.rect().top());
    assert(form.workspace.rect().bottom() <= form.status.rect().top());
    const Page page(form.canvas->size());
    const auto middle = page.viewPoint({documentWidth / 2, documentHeight / 2});
    Node::MouseInput mouse;
    mouse.action = MouseInput::Action::Press;
    mouse.button = 1;
    mouse.buttonBits = 1;
    mouse.position = middle;
    form.canvas->onMouseInput(form.canvas, &mouse);
    mouse.position.x += 10;
    mouse.action = MouseInput::Action::Move;
    mouse.button = 0;
    form.canvas->onMouseInput(form.canvas, &mouse);
    mouse.action = MouseInput::Action::Release;
    mouse.button = 1;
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

    // A native tab selector and framed groups, rather than a row of buttons.
    assert(form.toolbar.tabs.is<Container>());
    assert(form.toolbar.ribbon.parent() == &form.toolbar.tabs);
    assert(form.toolbar.tabs.children().size() == 1 && form.toolbar.tabs.children()[0] == &form.toolbar.ribbon);
    assert(form.toolbar.tabs.items() == std::vector<std::string>({"Home", "View", "Help"}));
    assert(form.toolbar.ribbon.children().size() == 3);
    const auto toolbarHeight = form.toolbar.size().y;
    const auto& separator = form.toolbar.separator;
    assert(separator.axis() == Separator::Axis::Horizontal);
    assert(separator.parent() == &form.toolbar && separator.size().y == 1);
    assert(separator.size().x == form.toolbar.size().x);
    assert((form.toolbar.tabs.rect() + form.toolbar.tabs.nativeInsets()).bottom() == separator.rect().top());
    assert(separator.rect().bottom() == toolbarHeight);
    auto* file = form.toolbar.ribbon.children().front()->as<Group>();
    assert(file && file->text() == "File" && file->children().size() == 3);
    for (auto* child : form.toolbar.ribbon.children())
        assert(child->is<Group>());

    // A small resize must neither destroy nor recreate any controls.
    const auto originalSize = form.size();
    const int initialCreates = backend.creations, initialDestroys = backend.destructions;
    for (int i = 1; i < 12; ++i) {
        form.setSize({originalSize.x + i, originalSize.y + i});
        assert(form.toolbar.size().y == toolbarHeight);
        assert(form.toolbar.ribbon.children().front() == file);
    }
    form.setSize(originalSize);
    assert(backend.creations == initialCreates && backend.destructions == initialDestroys);

    // Check an actual splitter drag and both toolbar tabs.
    auto before = form.workspace.work.fraction();
    Node::MouseInput drag;
    drag.action = MouseInput::Action::Press;
    drag.button = 1;
    drag.buttonBits = 1;
    drag.screenPosition = {100, 100};
    auto& grip = form.workspace.work.handle(0);
    grip.onMouseInput(&grip, &drag);
    drag.screenPosition.x += 35;
    drag.action = MouseInput::Action::Move;
    drag.button = 0;
    grip.onMouseInput(&grip, &drag);
    drag.action = MouseInput::Action::Release;
    drag.button = 1;
    drag.buttonBits = 0;
    grip.onMouseInput(&grip, &drag);
    assert(form.workspace.work.fraction() > before);
    const int beforeTabLayout = backend.layoutUpdates;
    // Simulate native TCN_SELCHANGE, followed by a programmatic selection.
    backend.tabSelectionChanged(&form.toolbar.tabs, 1);
    assert(form.toolbar.activeTab() == 1 && form.toolbar.tabs.selection() == 1);
    assert(backend.layoutUpdates == beforeTabLayout + 1);
    assert(form.toolbar.size().y == toolbarHeight);
    const int afterTabCreates = backend.creations;
    form.toolbar.selectTab(1);
    assert(backend.creations == afterTabCreates);
    form.toolbar.selectTab(0);
    assert(form.toolbar.tabs.selection() == 0 && form.toolbar.size().y == toolbarHeight);

    // Narrowing the window must fold at least one group into a flyout.
    const auto fullSize = form.size();
    form.setSize({600, fullSize.y});
    Button* folded = nullptr;
    Group* foldedGroup = nullptr;
    assert(form.toolbar.ribbon.children().size() == 3);
    for (auto* child : form.toolbar.ribbon.children()) {
        auto* group = child->as<Group>();
        assert(group && "collapsed commands must retain their group");
        if (group->children().size() == 1) {
            auto* button = group->children().front()->as<Button>();
            if (button && button->text() == "...") {
                folded = button;
                foldedGroup = group;
                break;
            }
        }
    }
    assert(folded && foldedGroup && "toolbar should collapse a group at narrower widths");
    assert(foldedGroup->text() == "File" || foldedGroup->text() == "Tools" || foldedGroup->text() == "Canvas");
    assert(separator.size().x == form.toolbar.size().x);
    assert(separator.rect().bottom() == toolbarHeight);
    assert(form.toolbar.size().y == toolbarHeight);
    const int foldedCreates = backend.creations, foldedDestroys = backend.destructions;
    form.setSize({601, fullSize.y});
    assert(backend.creations == foldedCreates && backend.destructions == foldedDestroys);
    assert(form.toolbar.size().y == toolbarHeight);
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
    // Exercise widths around the collapse thresholds, including the state
    // just before expanding a group again.
    for (int w = 500; w <= fullSize.x; w += 7) {
        form.setSize({w, fullSize.y});
        assert(separator.size().x == form.toolbar.size().x);
        assert(form.toolbar.tabs.size().x + form.toolbar.tabs.nativeInsets().size().x == form.toolbar.size().x);
        assert(separator.rect().bottom() == toolbarHeight);
        for (auto* child : form.toolbar.ribbon.children()) {
            assert(child->is<Group>());
            assert((child->rect() + child->nativeInsets()).right() <= form.toolbar.ribbon.size().x);
        }
    }
    form.setSize(fullSize);

    // More folded groups than the available width: preserve the framed
    // all-commands fallback and its flyout labels.
    TabbedToolbar::Tab crowded {"Crowded", {}};
    for (int i = 0; i < 30; ++i) {
        crowded.groups.push_back({"Group " + std::to_string(i),
            {{"One", [] {}}, {"Two", [] {}}}});
    }
    form.toolbar.setTabs({crowded});
    assert(form.toolbar.ribbon.children().size() == 1);
    auto* more = form.toolbar.ribbon.children().front()->as<Group>();
    assert(more && more->text() == "More" && more->children().size() == 1);
    auto* moreButton = more->children().front()->as<Button>();
    assert(moreButton && moreButton->text() == "...");
    assert(form.toolbar.size().y == toolbarHeight && separator.rect().bottom() == toolbarHeight);

    // Real option widgets are constructed; fake the modal OK action.
    backend.modalAction = [](Dialog* dlg) {
        auto* options = dynamic_cast<PaintOptions*>(dlg);
        assert(options);
        assert(options->presetGroup.presets.contentSize().y > options->presetGroup.presets.size().y);
        auto& scroll = options->presetGroup.presets;
        auto& backend = *static_cast<PaintTestBackend*>(native);
        const int beforeScroll = backend.scrollUpdates;
        scroll.setScrollOffset({0, 100});
        assert(scroll.scrollOffset().y > 0);
        const Vec offset = scroll.scrollOffset();
        scroll.setScrollOffset(offset);
        assert(backend.scrollUpdates == beforeScroll + 1);
        // Scrolling can expose the whole final child, including native borders.
        const auto* lastChild = scroll.children().back();
        assert(scroll.contentSize().y >= (lastChild->rect() + lastChild->nativeInsets()).bottom());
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
