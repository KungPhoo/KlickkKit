#include "klickkit_extra.h"
#include <cassert>
#include <iostream>
#include <unordered_map>
#include <set>

using namespace KK;

struct Backend : KlickKitNative {
    std::unordered_map<Node*, Vec> sizes;
    std::set<OpenGLView*> contexts;
    std::function<void(Dialog*)> modal;
    Node* pickerOwner = nullptr;
    bool cancelled = false;
    bool notifyTextUpdates = false;
    int nativeColorPickerCalls = 0;
    int selectionLockUpdates = 0;
    int selectionUpdates = 0;
    int iconUpdates = 0;
    NativeView* captured = nullptr;

    Vec metrics {8, 16};
    Vec fontSize() override { return metrics; }
    bool createNode(Node* node) override {
        node->nativeWnd = node;
        if (node->is<TabControl>()) setNativeInsets(node, {30, 3, 3, 3});
        else if (node->is<Group>()) setNativeInsets(node, {17, 8, 8, 8});
        else if (node->is<Button>()) setNativeInsets(node, {4, 4, 4, 4});
        sizes[node] = {};
        return true;
    }
    bool destroyNode(Node* node) override {
        sizes.erase(node);
        node->nativeWnd = nullptr;
        return true;
    }
    void apply(Node* node) {
        if (!node->nativeWnd) return;
        if (sizes[node] != node->size()) {
            sizes[node] = node->size();
            if (node->onResize) node->onResize(node);
        }
        for (auto* child : node->children()) apply(child);
    }
    void update(Node* node, UpdateMask mask) override {
        if (mask == UM_Layout || mask == UM_Size) apply(node);
        if (mask == UM_SelectionLock) ++selectionLockUpdates;
        if (mask == UM_Selection) ++selectionUpdates;
        if (mask == UM_ButtonIcon) ++iconUpdates;
        // Model EN_CHANGE from Win32's programmatic WM_SETTEXT.
        if (notifyTextUpdates && mask == UM_Text && node->nativeWnd) {
            if (auto* field = node->as<Text>(); field && field->onChange)
                field->onChange(field);
        }
    }
    Node* showDialog(Dialog* dialog, bool) override {
        dialog->setVisible(true);
        dialog->updateLayout(true);
        if (modal) modal(dialog);
        return dialog->result;
    }
    void closeDialog(Dialog*) override {}
    void invalidate(NativeView*) override {}
    void captureMouse(NativeView* view) override { captured = view; }
    void releaseMouse(NativeView* view) override { if (captured == view) captured = nullptr; }
    void focus(Node*) override {}
    void makeGLCurrent(OpenGLView* view) override {
        if (contexts.insert(view).second) {
            setActualSamples(view, 2);
            if (view->onGLInit) view->onGLInit(view);
        }
    }
    void destroyGL(OpenGLView* view) noexcept override {
        if (contexts.erase(view) && view->onGLDestroy) view->onGLDestroy(view);
    }
    std::optional<std::string> chooseFile(const FileDialog& file, Node* owner) override {
        pickerOwner = owner;
        assert(file.mode == FileDialog::Mode::Save && file.defaultExtension == "txt");
        assert(file.filters.size() == 1 && file.filters[0].pattern == "*.txt");
        if (cancelled) return std::nullopt;
        return "C:/fake/file.txt";
    }
    std::optional<std::string> chooseFolder(const FolderDialog&, Node* owner) override {
        pickerOwner = owner;
        if (cancelled) return std::nullopt;
        return "C:/fake";
    }
    std::optional<uint32_t> chooseColor(const ColorDialog& color, Node* owner) override {
        (void) color;
        (void) owner;
        ++nativeColorPickerCalls;
        assert(false && "KlickKit color picker must not invoke a platform color dialog");
        return std::nullopt;
    }
};

bool KK::InitNativeBackend() {
    static Backend backend;
    KK::native = &backend;
    return true;
}

KKEXTEND(Dialog, Demo)
    KKNODE(TabbedToolbar, toolbar)
    KKCONTAINER()
        KKCOMBOBOX(combo, std::vector<std::string>{"One", "Two"}, 0, true)
        KKOPENGLVIEW(canvas)
    KKEND(controls)
    void doesInit() override {
        setLayoutGrid(1);
        setSize({1000, 360});
        controls.setLayoutGrid(1);
        controls.canvas.setGrow(true, true);
    }
KKEND()

KKEXTEND(Dialog, SplitterDemo)
    KKSPLITTER()
        KKNATIVEVIEW(left)
        KKSPLITTER(Splitter::Axis::Vertical)
            KKNATIVEVIEW(top)
            KKNATIVEVIEW(bottom)
        KKEND(middle)
        KKNATIVEVIEW(right)
    KKEND(split)
    void doesInit() override {
        setLayoutGrid(1);
        setSize({900, 420});
        split.left.setMinSize({80, 50});
        split.right.setMinSize({90, 50});
        split.middle.top.setMinSize({60, 60});
        split.middle.bottom.setMinSize({60, 60});
        split.setWeights({1, 1, 1});
        split.middle.setWeights({2, 1});
    }
KKEND()

KKEXTEND(Dialog, SplitterEdges)
    KKSPLITTER()
    KKEND(empty)
    KKSPLITTER(Splitter::Axis::Vertical)
        KKLABEL(only, "One pane")
    KKEND(single)
KKEND()

static void testSplitters() {
    {
        SplitterDemo dialog;
        dialog.showModal();
        auto& backend = *static_cast<Backend*>(native);
        auto& split = dialog.split;
        assert(split.paneCount() == 3 && split.handleCount() == 2);
        assert(split.axis() == Splitter::Axis::Horizontal);
        assert(split.children().size() == 5);
        assert(split.children()[0] == &split.left);
        assert(split.children()[1] == &split.handle(0));
        assert(split.children()[2] == &split.middle);
        assert(split.children()[3] == &split.handle(1));
        assert(split.children()[4] == &split.right);
        for (auto* child : split.children()) {
            assert(child->parent() == &split);
            assert(child->nativeWnd);
        }
        assert(split.middle.paneCount() == 2 && split.middle.handleCount() == 1);
        assert(split.middle.children()[0] == &split.middle.top);
        assert(split.middle.children()[1] == &split.middle.handle(0));
        assert(split.middle.children()[2] == &split.middle.bottom);
        assert(split.handle(0).cursor == NativeView::Cursor::ResizeHorizontal);
        assert(split.middle.handle(0).cursor == NativeView::Cursor::ResizeVertical);
        assert(split.handle(0).size().x == 6);
        assert(split.middle.handle(0).size().y == 6);
        assert(split.left.rect().right() == split.handle(0).rect().left());
        assert(split.handle(0).rect().right() == split.middle.rect().left());

        auto send = [&](NativeView& grip, MouseInput::Action action, Vec position, int button) {
            MouseInput input;
            input.action = action;
            input.screenPosition = position;
            input.button = button;
            return backend.dispatchMouse(&grip, input);
        };
        using Action = MouseInput::Action;
        auto& h0 = split.handle(0);
        const auto initialLeft = split.left.size().x;
        const auto initialMiddle = split.middle.size().x;
        const auto initialRight = split.right.size().x;
        assert(send(h0, Action::Press, {100, 100}, 1) && backend.captured == &h0);
        assert(send(h0, Action::Move, {150, 100}, 0));
        assert(split.left.size().x > initialLeft && split.middle.size().x < initialMiddle);
        assert(std::abs(split.right.size().x - initialRight) <= 1);
        assert(send(h0, Action::Release, {150, 100}, 1) && !backend.captured);

        auto& h1 = split.handle(1);
        const auto left = split.left.size().x;
        const auto right = split.right.size().x;
        assert(send(h1, Action::Press, {100, 100}, 1));
        assert(send(h1, Action::Move, {160, 100}, 0));
        assert(split.right.size().x < right);
        assert(std::abs(split.left.size().x - left) <= 1);
        assert(send(h1, Action::Move, {10000, 100}, 0));
        assert(split.right.size().x >= 90);
        const auto clamped = split.right.size().x;
        assert(send(h1, Action::Cancel, {10000, 100}, 0) && !backend.captured);
        assert(!send(h1, Action::Move, {50, 100}, 0));
        assert(split.right.size().x == clamped);

        auto& vertical = split.middle.handle(0);
        const auto initialTop = split.middle.top.size().y;
        assert(send(vertical, Action::Press, {100, 100}, 1));
        assert(send(vertical, Action::Move, {600, 70}, 0));
        assert(split.middle.top.size().y < initialTop);
        assert(send(vertical, Action::Release, {600, 70}, 1));

        const auto* handle0 = &split.handle(0);
        const auto* handle1 = &split.handle(1);
        dialog.setSize({960, 450});
        assert(&split.handle(0) == handle0 && &split.handle(1) == handle1);
        assert(split.right.size().x >= 90);
        assert(split.handle(0).size().y == split.size().y);
    }

    // Generated handles are destroyed with their owning splitter and do
    // not appear in the next dialog's constructor registration stream.
    assert(Node::allNodesOfType<Splitter::Handle>().empty());
    {
        SplitterEdges dialog;
        assert(dialog.empty.paneCount() == 0 && dialog.empty.handleCount() == 0);
        assert(dialog.single.paneCount() == 1 && dialog.single.handleCount() == 0);
        assert(dialog.single.children()[0] == &dialog.single.only);
    }
}

KKEXTEND(Dialog, TabsDemo)
    KKTABCONTROL(std::vector<std::string>{"First", "Second"}, 0)
        KKLABEL(before, "First page")
        KKSEPARATOR(horizontal)
        KKBUTTON(after, "A button on the page")
        KKCONTAINER()
            KKNATIVEVIEW(left)
            KKSEPARATOR(vertical, Separator::Axis::Vertical)
            KKNATIVEVIEW(right)
        KKEND(row)
    KKEND(pages)
    void doesInit() override {
        setLayoutGrid(1);
        setSize({600, 400});
        auto style = pages.style();
        style.childSpacing = 12;
        pages.setStyle(style);
        pages.before.setGrow(true, false);
        pages.after.setGrow(true, false);
        pages.row.setLayoutGrid(0);
        auto rowStyle = pages.row.style();
        rowStyle.childSpacing = 14;
        pages.row.setStyle(rowStyle);
        pages.row.left.setGrow(true, true);
        pages.row.right.setGrow(true, true);
    }
KKEND()

static void testTabsAndSeparators() {
    TabsDemo dialog;
    dialog.showModal();
    auto& backend = *static_cast<Backend*>(native);
    auto& tabs = dialog.pages;
    assert(tabs.is<Container>() && tabs.children().size() == 4);
    assert(tabs.before.parent() == &tabs && tabs.after.parent() == &tabs);
    assert(tabs.row.parent() == &tabs && tabs.row.left.parent() == &tabs.row);
    assert(tabs.before.nativeWnd && tabs.after.nativeWnd);
    assert(tabs.rect().top() == tabs.nativeInsets().top);
    assert(tabs.selection() == 0);

    const auto outer = [](const Node& n) { return n.rect() + n.nativeInsets(); };
    auto checkGaps = [&] {
        assert(tabs.horizontal.size().y == 1);
        assert(tabs.horizontal.rect().top() - outer(tabs.before).bottom() == 1);
        assert(outer(tabs.after).top() - tabs.horizontal.rect().bottom() == 1);
        assert(outer(tabs.row).top() - outer(tabs.after).bottom() == 12);
        assert(tabs.row.vertical.size().x == 1);
        assert(tabs.row.vertical.rect().left() - outer(tabs.row.left).right() == 1);
        assert(outer(tabs.row.right).left() - tabs.row.vertical.rect().right() == 1);
    };
    checkGaps();

    int changes = 0;
    tabs.onChange = [&](TabControl* sender) {
        assert(sender == &tabs && sender->selection() == 1);
        ++changes;
        tabs.before.setText("Second page");
    };
    const auto nativeButton = tabs.after.nativeWnd;
    assert(tabs.after.iconPosition() == Button::IconPosition::Left);
    const int iconUpdates = backend.iconUpdates;
    const Vec buttonSize = tabs.after.size();
    tabs.after.setIconPosition(Button::IconPosition::Above);
    tabs.after.setIconPosition(Button::IconPosition::Above); // Idempotent.
    assert(tabs.after.iconPosition() == Button::IconPosition::Above);
    assert(backend.iconUpdates == iconUpdates + 1 && tabs.after.size() == buttonSize);
    tabs.after.setIcon(Image::makeUnicolor(Image::rgba(100, 150, 200), 24, 16));
    assert(tabs.after.iconPosition() == Button::IconPosition::Above);
    tabs.after.setIconPosition(Button::IconPosition::Right);
    tabs.after.setIconPosition(Button::IconPosition::Below);
    assert(backend.iconUpdates == iconUpdates + 4 && tabs.after.nativeWnd == nativeButton);
    backend.tabSelectionChanged(&tabs, 1);
    assert(changes == 1 && tabs.before.text() == "Second page");
    backend.tabSelectionChanged(&tabs, 1);
    backend.tabSelectionChanged(&tabs, 5);
    assert(changes == 1 && tabs.selection() == 1);
    tabs.setSelection(0);
    assert(changes == 1 && tabs.selection() == 0);
    const int lockUpdates = backend.selectionLockUpdates;
    const int selectionUpdates = backend.selectionUpdates;
    assert(!tabs.selectionLocked());
    tabs.lockSelection(true);
    tabs.lockSelection(true); // Idempotent.
    assert(tabs.selectionLocked() && backend.selectionLockUpdates == lockUpdates + 1);
    assert(tabs.enabled() && tabs.after.enabled() && tabs.after.nativeWnd == nativeButton);
    backend.tabSelectionChanged(&tabs, 1);
    assert(tabs.selection() == 0 && changes == 1);
    assert(backend.selectionUpdates == selectionUpdates + 1); // Restore late native selection.
    tabs.setSelection(1); // Programmatic selection is still allowed and silent.
    assert(tabs.selection() == 1 && changes == 1);
    tabs.setSelection(0);
    tabs.lockSelection(false);
    assert(!tabs.selectionLocked() && backend.selectionLockUpdates == lockUpdates + 2);
    backend.tabSelectionChanged(&tabs, 1);
    assert(tabs.selection() == 1 && changes == 2);
    tabs.setSelection(100);
    assert(tabs.selection() == 1);
    tabs.setItems({"Only"});
    assert(tabs.selection() == 0 && changes == 2);
    tabs.setItems({});
    assert(tabs.selection() == -1 && changes == 2);
    tabs.setItems({"First", "Second"});
    tabs.setSelection(0);
    dialog.setSize({700, 500});
    checkGaps();
    assert(tabs.after.nativeWnd == nativeButton);
}

// Mirror the affected dialog, including nested grids and no explicit size.
KKEXTEND(Dialog, TextProfileLayoutDemo)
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
    void doesInit() override {
        setLayoutGrid(1);
        offset.setLayoutGrid(2);
        buttons.setLayoutGrid(3);
        font.setGrow(true, false);
        text.setGrow(true, false);
    }
KKEND()

static void checkChildrenFit(const Container& container) {
    for (auto* child : container.children()) {
        if (!child->visible()) continue;
        const auto outer = child->rect() + child->nativeInsets();
        assert(outer.left() >= 0 && outer.top() >= 0);
        assert(outer.right() <= container.size().x);
        assert(outer.bottom() <= container.size().y);
        if (auto* nested = child->as<Container>()) checkChildrenFit(*nested);
    }
}

static void testDialogMinimum() {
    auto& backend = *static_cast<Backend*>(native);
    const Vec previousMetrics = backend.metrics;
    backend.metrics = {10, 22}; // Higher-DPI font metrics.
    {
        TextProfileLayoutDemo dialog;
        // Approximate the native Win32 frame and control insets.
        backend.setNativeInsets(&dialog, {30, 8, 8, 8});
        for (auto* node : dialog.childrenTree()) {
            if (node->is<Text>()) backend.setNativeInsets(node, {2, 2, 4, 2});
            if (node->is<ComboBox>()) backend.setNativeInsets(node, {2, 2, 2, 2});
        }
        dialog.showModal();
        checkChildrenFit(dialog);
        dialog.setSize({1, 1});
        checkChildrenFit(dialog);
        assert(dialog.Dialog::size() == dialog.layoutMinSize(false));
        assert(dialog.layoutMinSize(true) == dialog.Dialog::size() + dialog.nativeInsets().size());
    }
    backend.metrics = previousMetrics;
}

KKEXTEND(Dialog, ImageLayoutDemo)
    KKIMAGEBOX(image, Image::makeUnicolor(Image::rgba(30, 80, 160), 24, 16))
    KKLABEL(neighbor, "Neighbor")
    void doesInit() override {
        setLayoutGrid(2);
    }
KKEND()

static void testImageLayout() {
    ImageLayoutDemo dialog;
    dialog.showModal();
    auto& backend = *static_cast<Backend*>(native);
    const auto neighbor = dialog.neighbor.rect();
    const auto initial = dialog.image.rect();
    int resizes = 0;
    dialog.image.onResize = [&](Node*) { ++resizes; };
    dialog.image.setImage(Image::makeUnicolor(Image::rgba(160, 80, 30), 24, 16));
    assert(dialog.image.rect() == initial && dialog.neighbor.rect() == neighbor);
    assert(resizes == 0);
    dialog.image.setImage(Image::makeUnicolor(Image::rgba(160, 80, 30), 40, 20));
    assert(dialog.image.size() == Vec(40, 20));
    assert(backend.sizes[&dialog.image] == dialog.image.size());
    assert(dialog.neighbor.rect().left() == neighbor.left() + 16);
    assert(resizes == 1);
}

KKEXTEND(Dialog, ColorDemo)
    KKCOLOR(defaultSwatch)
    KKCOLOR(swatch, Image::rgba(30, 100, 240))
    KKCOLOR(opaqueSwatch, Image::rgba(0, 0, 0), false)
KKEND()

// Exercise the actual native-widget tree via the fake backend rather than
// depending on the picker's internal C++ class.
struct PickerControls {
    Dialog* dialog;
    ImageBox* preview;
    TabControl* tabs;
    Container* palette;
    Container* rgb;
    Container* hsv;
    Container* transparency;
    ComboBox* amount;
    Button* ok;
    Button* cancel;

    explicit PickerControls(Dialog* d) : dialog(d) {
        assert(d->text() == "Choose color");
        assert(d->children().size() == 3);
        auto top = d->children()[0]->as<Container>();
        assert(top && top->children().size() == 2);
        preview = top->children()[0]->as<ImageBox>();
        tabs = top->children()[1]->as<TabControl>();
        assert(preview && tabs && tabs->children().size() == 3);
        palette = tabs->children()[0]->as<Container>();
        rgb = tabs->children()[1]->as<Container>();
        hsv = tabs->children()[2]->as<Container>();
        transparency = d->children()[1]->as<Container>();
        amount = transparency->children()[1]->as<ComboBox>();
        auto buttons = d->children()[2]->as<Container>();
        ok = buttons->children()[0]->as<Button>();
        cancel = buttons->children()[1]->as<Button>();
        assert(preview->size() == Tool::klickSize() * Vec(4, 4));
        assert(preview->image().size() == preview->size());
        assert(preview->rect().right() <= tabs->rect().left());
        assert(tabs->items() == (std::vector<std::string>{"Palette", "RGB", "HSV"}));
        assert(palette->children().size() == 27);
        assert(palette->layoutColumnCount() == 9 && palette->layoutRowCount() == 3);
        assert(palette->visible() && !rgb->visible() && !hsv->visible());
        assert(amount->items().size() == 11 && amount->items().front() == "0%" && amount->items().back() == "100%");
        assert(d->defaultButton() == ok);
    }

    ImageBox* swatch(int row, int column) {
        return palette->children()[row * 9 + column]->as<ImageBox>();
    }
    Text* field(Container* page, int index) {
        return page->children()[index * 2 + 1]->as<Text>();
    }
    void edit(Container* page, int index, const std::string& value) {
        auto* input = field(page, index);
        native->setText(input, value);
        input->onChange(input);
    }
    void select(int page) {
        native->tabSelectionChanged(tabs, page);
        assert(palette->visible() == (page == 0));
        assert(rgb->visible() == (page == 1));
        assert(hsv->visible() == (page == 2));
        // Active controls fit their tab's client area.
        auto* active = tabs->children()[page]->as<Container>();
        for (auto* child : active->children()) {
            assert(child->visible());
            assert(child->rect().right() <= active->size().x);
            assert(child->rect().bottom() <= active->size().y);
        }
    }
    void setTransparency(int index) {
        native->setSelection(amount, index);
        amount->onChange(amount);
    }
    void accept() { ok->onClick(ok); }
};

static void testColor() {
    // Even the first node in a process can construct a color swatch.
    {
        Color first("first");
        assert(first.color() == Image::rgba(0, 0, 0));
        assert(first.size() == Tool::klickSize());
        assert(first.image().size() == first.size());
    }

    ColorDemo dialog;
    dialog.showModal();
    auto& backend = *static_cast<Backend*>(native);
    auto& swatch = dialog.swatch;
    assert(swatch.is<ImageBox>() && swatch.nativeWnd);
    assert(dialog.defaultSwatch.color() == Image::rgba(0, 0, 0));
    assert(swatch.color() == Image::rgba(30, 100, 240));
    assert(swatch.size() == Tool::klickSize());

    const auto assertSwatch = [&](uint32_t color) {
        assert(swatch.color() == color);
        assert(swatch.image().size() == swatch.size());
        assert(!swatch.image().pixels().empty());
        for (auto pixel : swatch.image().pixels()) assert(pixel == color);
    };
    assertSwatch(Image::rgba(30, 100, 240));

    int changes = 0;
    uint32_t expected = 0;
    swatch.onChange = [&](Color* color) {
        assert(color == &swatch);
        assertSwatch(expected);
        ++changes;
    };
    const auto initial = Image::rgba(10, 20, 30, 100);
    swatch.setSize({24, 16});
    swatch.setColor(initial);
    assertSwatch(initial);
    assert(swatch.size() == Vec(24, 16) && changes == 0);

    backend.notifyTextUpdates = true;
    expected = Image::rgba(255, 0, 0, 128);
    backend.modal = [&](Dialog* picker) {
        PickerControls ui(picker);
        assert(ui.transparency->visible());
        assert(ui.amount->selection() == 6); // Nearest 10% step, without rounding the color.
        assert(ui.preview->image().getPixel(0, 0) != ui.preview->image().getPixel(8, 0));
        assert(ui.swatch(0, 8)->image().getPixel(0, 0) == Image::rgba(255, 255, 255));
        assert(ui.swatch(1, 8)->image().getPixel(0, 0) == Image::rgba(128, 128, 128));
        assert(ui.swatch(2, 8)->image().getPixel(0, 0) == Image::rgba(0, 0, 0));
        for (int col = 0; col < 8; ++col) {
            auto light = ui.swatch(0, col)->image().getPixel(0, 0);
            auto center = ui.swatch(1, col)->image().getPixel(0, 0);
            auto dark = ui.swatch(2, col)->image().getPixel(0, 0);
            assert(Image::red(light) > Image::red(center) && Image::red(center) > Image::red(dark));
            assert(Image::green(light) > Image::green(center) && Image::green(center) > Image::green(dark));
            assert(Image::blue(light) > Image::blue(center) && Image::blue(center) > Image::blue(dark));
        }
        // Palette selection updates RGB and HSV without changing alpha.
        auto* white = ui.swatch(0, 8);
        white->onClick(white);
        ui.select(1);
        assert(ui.field(ui.rgb, 0)->text() == "255");
        assert(ui.field(ui.rgb, 1)->text() == "255");
        assert(ui.field(ui.rgb, 2)->text() == "255");
        ui.edit(ui.rgb, 1, "0");
        ui.edit(ui.rgb, 2, "0");
        ui.select(2);
        assert(ui.field(ui.hsv, 0)->text() == "0");
        assert(ui.field(ui.hsv, 1)->text() == "100");
        assert(ui.field(ui.hsv, 2)->text() == "100");
        // HSV edit updates RGB, remembered hue survives achromatic edits.
        ui.edit(ui.hsv, 0, "361");
        assert(!ui.ok->enabled());
        ui.edit(ui.hsv, 0, "360");
        assert(ui.ok->enabled());
        ui.edit(ui.hsv, 0, "120");
        ui.edit(ui.hsv, 1, "0");
        ui.edit(ui.hsv, 1, "100");
        ui.select(1);
        assert(ui.field(ui.rgb, 0)->text() == "0");
        assert(ui.field(ui.rgb, 1)->text() == "255");
        assert(ui.field(ui.rgb, 2)->text() == "0");
        ui.edit(ui.rgb, 0, "256");
        assert(!ui.ok->enabled());
        ui.edit(ui.rgb, 0, "");
        assert(!ui.ok->enabled());
        ui.edit(ui.rgb, 0, "255");
        ui.edit(ui.rgb, 1, "0");
        assert(ui.ok->enabled());
        ui.setTransparency(10);
        assert(ui.preview->image().getPixel(0, 0) == Image::rgba(255, 255, 255));
        assert(ui.preview->image().getPixel(8, 0) == Image::rgba(200, 200, 200));
        ui.setTransparency(0);
        assert(ui.preview->image().getPixel(8, 0) == Image::rgba(255, 0, 0));
        ui.setTransparency(5);
        assert(ui.amount->selection() == 5);
        assert(changes == 0);
        ui.accept();
    };
    swatch.onClick(&swatch);
    assertSwatch(expected);
    assert(swatch.size() == Vec(24, 16) && changes == 1);

    // Reconfirming, canceling (even after a selection), or closing do not emit a change.
    backend.modal = [](Dialog* picker) { PickerControls(picker).accept(); };
    swatch.onClick(&swatch);
    assert(changes == 1);
    backend.modal = [](Dialog* picker) {
        PickerControls ui(picker);
        auto* black = ui.swatch(2, 8);
        black->onClick(black);
        ui.cancel->onClick(ui.cancel);
    };
    swatch.onClick(&swatch);
    assertSwatch(expected);
    assert(changes == 1);
    backend.modal = [](Dialog*) {};
    swatch.onClick(&swatch);
    assert(changes == 1);

    swatch.setEnabled(false);
    backend.modal = [](Dialog*) { assert(false && "Disabled swatch opened picker"); };
    swatch.onClick(&swatch);

    // Hidden transparency forces accepted colors to be opaque.
    auto& opaque = dialog.opaqueSwatch;
    opaque.setColor(initial);
    backend.modal = [](Dialog* picker) {
        PickerControls ui(picker);
        assert(!ui.transparency->visible() && !ui.amount->visible());
        assert(ui.preview->image().getPixel(0, 0) == Image::rgba(10, 20, 30));
        ui.accept();
    };
    opaque.onClick(&opaque);
    assert(opaque.color() == Image::rgba(10, 20, 30));

    // The standalone ColorDialog has the same behavior and retains exact alpha.
    ColorDialog request;
    request.color = initial;
    backend.modal = [](Dialog* picker) { PickerControls(picker).accept(); };
    assert(request.showModal(&dialog) == initial);
    request.allowTransparency = false;
    assert(request.showModal(&dialog) == Image::rgba(10, 20, 30));
    backend.modal = [](Dialog* picker) {
        PickerControls ui(picker);
        auto* white = ui.swatch(0, 8);
        white->onClick(white);
        Node::KeyInput escape;
        escape.key = Node::KeyInput::Key::Escape;
        assert(native->dispatchKey(ui.ok, escape));
    };
    assert(!request.showModal(&dialog));
    assert(backend.nativeColorPickerCalls == 0);
    backend.modal = {};
    backend.notifyTextUpdates = false;
}

int main() {
    testColor();
    testImageLayout();
    testDialogMinimum();
    testSplitters();
    testTabsAndSeparators();
    int init = 0, destroy = 0;
    {
        Demo dialog;
        dialog.showModal();
        auto& backend = *static_cast<Backend*>(native);

        // A shared event reaches ancestors with the source/coordinates intact.
        int sources = 0, parents = 0, roots = 0;
        auto& canvas = dialog.controls.canvas;
        canvas.onMouseInput = [&](Node* source, MouseInput* mouse) {
            assert(source == &canvas && mouse->position == Vec(3, 5));
            assert(mouse->ctrl && mouse->shift && mouse->button == 2);
            ++sources;
        };
        dialog.controls.onMouseInput = [&](Node* source, MouseInput* mouse) {
            assert(source == &canvas && mouse->screenPosition == Vec(70, 90));
            ++parents;
            mouse->handled = true;
        };
        dialog.onMouseInput = [&](Node*, MouseInput*) { ++roots; };
        MouseInput mouse;
        mouse.action = MouseInput::Action::DoubleClick;
        mouse.button = 2;
        mouse.buttonBits = 2;
        mouse.position = {3, 5};
        mouse.screenPosition = {70, 90};
        mouse.ctrl = mouse.shift = true;
        assert(backend.dispatchMouse(&canvas, mouse));
        assert(sources == 1 && parents == 1 && roots == 0);
        dialog.controls.onMouseInput = {};
        mouse.handled = false;
        assert(!backend.dispatchMouse(&canvas, mouse));
        assert(sources == 2 && roots == 1);

        // Live editing and cancel restore selected item; commit changes baseline.
        auto& combo = dialog.controls.combo;
        int changes = 0, commits = 0, cancels = 0;
        combo.onChange = [&](List*) { ++changes; };
        combo.onCommit = [&](ComboBox*) { ++commits; };
        combo.onCancel = [&](ComboBox*) { ++cancels; };
        backend.comboChanged(&combo, -1, "typed");
        backend.comboChanged(&combo, -1, "typed");
        assert(combo.editing() && combo.text() == "typed" && changes == 1);
        backend.comboCancel(&combo);
        assert(!combo.editing() && combo.selection() == 0 && combo.text() == "One" && cancels == 1);
        backend.comboChanged(&combo, 1, "Two");
        backend.comboCommit(&combo, true);
        backend.comboCommit(&combo); // no duplicate focus-loss commit
        assert(combo.text() == "Two" && commits == 1);
        backend.comboChanged(&combo, -1, "new");
        backend.comboCancel(&combo);
        assert(combo.selection() == 1 && combo.text() == "Two" && cancels == 2);
        combo.setText("programmatic");
        assert(combo.text() == "programmatic" && combo.selection() == -1 && changes == 3);
        backend.comboChanged(&combo, -1, "committed text");
        backend.comboCommit(&combo);
        backend.comboChanged(&combo, -1, "temporary");
        backend.comboCancel(&combo);
        assert(combo.text() == "committed text" && combo.selection() == -1 && commits == 2 && cancels == 3);

        // Rich toolbar actions share their state between the ribbon and flyout.
        int clicks = 0, disabledClicks = 0;
        auto icon = Image::makeUnicolor(Image::rgba(30, 80, 200), 32, 32);
        dialog.toolbar.setTabs({{"Home", {
            {"Files", {{"New document", []{}}, {"Open document", []{}}, {"Save document", []{}}}},
            {"Tools", {
                {"Toggle drawing", [&] { ++clicks; }, icon, "Toggle", true, true, true},
                {"Disabled command", [&] { ++disabledClicks; }, icon, "Disabled", false, false, false}
            }}
        }}, {"Other", {{"Plain", {
            {"Text only", []{}},
            {"Wide", []{}, Image::makeUnicolor(Image::rgba(50, 90, 130), 130, 18)},
            {"Tall", []{}, Image::makeUnicolor(Image::rgba(50, 90, 130), 24, 48)}
        }}}}});
        auto& toolbar = dialog.toolbar;
        auto* tools = toolbar.ribbon.children().back()->as<Group>();
        auto* toggle = tools->children().front()->as<Button>();
        auto* disabled = tools->children().back()->as<Button>();
        assert(toggle->icon().width() == 32 && toggle->tooltip() == "Toggle");
        const int textWidth = int(toggle->text().size()) * Tool::klickSize().x + 24;
        assert(toggle->iconPosition() == Button::IconPosition::Above);
        assert(disabled->iconPosition() == Button::IconPosition::Above);
        assert(toggle->size().x >= textWidth && toggle->size().x < textWidth + 32 + 6);
        assert(toggle->size().y >= 48 + Tool::klickSize().y + 16); // Tallest icon on another tab.
        const int ribbonButtonHeight = toggle->size().y;
        const int ribbonHeight = toolbar.size().y;
        toolbar.lockSelection(true);
        assert(toolbar.selectionLocked() && toolbar.tabs.selectionLocked());
        assert(toolbar.enabled() && toolbar.tabs.enabled() && toggle->enabled());
        backend.tabSelectionChanged(&toolbar.tabs, 1);
        assert(toolbar.activeTab() == 0 && toolbar.tabs.selection() == 0);
        assert(toolbar.ribbon.children().back() == tools && tools->children().front() == toggle);
        toolbar.selectTab(1); // Application-driven changes remain possible.
        assert(toolbar.activeTab() == 1 && toolbar.tabs.selection() == 1);
        assert(toolbar.size().y == ribbonHeight);
        auto* plain = toolbar.ribbon.children().front()->as<Group>();
        assert(plain && plain->children().size() == 3);
        auto* textOnly = plain->children()[0]->as<Button>();
        auto* wide = plain->children()[1]->as<Button>();
        auto* tall = plain->children()[2]->as<Button>();
        assert(textOnly->icon().pixels().empty() && textOnly->size().y == ribbonButtonHeight);
        assert(wide->iconPosition() == Button::IconPosition::Above && wide->size().x >= 130 + 12);
        assert(tall->iconPosition() == Button::IconPosition::Above && tall->size().y == ribbonButtonHeight);
        toolbar.selectTab(0);
        tools = toolbar.ribbon.children().back()->as<Group>();
        toggle = tools->children().front()->as<Button>();
        disabled = tools->children().back()->as<Button>();
        assert(toggle->checkable() && toggle->checked() && !disabled->enabled());
        disabled->onClick(disabled);
        assert(disabledClicks == 0);
        toggle->onClick(toggle);
        assert(clicks == 1 && !toolbar.action(0, 1, 0).checked && !toggle->checked());
        toolbar.setActionChecked(0, 1, 0, true);
        toolbar.setActionEnabled(0, 1, 1, true);
        assert(toggle->checked() && disabled->enabled());
        toolbar.setActionEnabled(0, 1, 1, false);
        dialog.setSize({360, 360});
        tools = toolbar.ribbon.children().back()->as<Group>();
        assert(tools && tools->text() == "Tools" && tools->children().size() == 1);
        auto* flyout = tools->children().front()->as<Button>();
        assert(flyout && flyout->text() == "..." && flyout->enabled());
        assert(toolbar.selectionLocked());
        assert(toolbar.size().y == ribbonHeight && flyout->size().y >= 32);
        backend.modal = [&](Dialog* popup) {
            assert(popup->is<Bubble>());
            auto nodes = popup->childrenTree();
            auto* command = nodes[nodes.size()-2]->as<Button>();
            auto* disabledCommand = nodes.back()->as<Button>();
            assert(command && command->icon().width() == 32 && command->checked());
            assert(command->iconPosition() == Button::IconPosition::Left);
            assert(disabledCommand && disabledCommand->iconPosition() == Button::IconPosition::Left);
            assert(command->size().y >= 32 && command->size().y < ribbonButtonHeight);
            assert(command->size().x >= textWidth + 32 + 6);
            assert(disabledCommand && !disabledCommand->enabled() && command->tooltip() == "Toggle");
            command->onClick(command);
        };
        flyout->onClick(flyout);
        assert(clicks == 2 && !toolbar.action(0, 1, 0).checked);
        backend.modal = {};
        dialog.setSize({1000, 360});
        tools = toolbar.ribbon.children().back()->as<Group>();
        toggle = tools->children().front()->as<Button>();
        assert(toggle && !toggle->checked());
        toolbar.lockSelection(false);
        assert(!toolbar.selectionLocked());
        backend.tabSelectionChanged(&toolbar.tabs, 1);
        assert(toolbar.activeTab() == 1 && toolbar.tabs.selection() == 1);

        // Test the portable GL lifecycle contract using a fake context.
        canvas.onGLInit = [&](OpenGLView* view) { assert(view->actualSamples() == 2); ++init; };
        canvas.onGLDestroy = [&](OpenGLView*) { ++destroy; };
        canvas.makeCurrent();
        canvas.makeCurrent();
        assert(init == 1 && canvas.actualSamples() == 2);

        FileDialog file;
        file.mode = FileDialog::Mode::Save;
        file.defaultExtension = "txt";
        file.filters = {{"Text files", "*.txt"}};
        assert(file.showModal(&dialog) == "C:/fake/file.txt" && backend.pickerOwner == &dialog);
        FolderDialog folder;
        assert(folder.showModal(&dialog) == "C:/fake");
        backend.cancelled = true;
        assert(!file.showModal(&dialog) && !folder.showModal(&dialog));
        backend.cancelled = false;
    }
    assert(init == 1 && destroy == 1);
    std::cout << "Extended controls model tests passed\n";
}
