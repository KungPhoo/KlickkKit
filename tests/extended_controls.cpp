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

    Vec fontSize() override { return {8, 16}; }
    bool createNode(Node* node) override {
        node->nativeWnd = node;
        if (node->is<Group>()) setNativeInsets(node, {17, 8, 8, 8});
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
    }
    Node* showDialog(Dialog* dialog, bool) override {
        dialog->setVisible(true);
        dialog->updateLayout(true);
        if (modal) modal(dialog);
        return dialog->result;
    }
    void closeDialog(Dialog*) override {}
    void invalidate(NativeView*) override {}
    void captureMouse(NativeView*) override {}
    void releaseMouse(NativeView*) override {}
    void focus(NativeView*) override {}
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
        pickerOwner = owner;
        if (cancelled) return std::nullopt;
        return color.color;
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

int main() {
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
        auto icon = Image::makeUnicolor(Image::rgba(30, 80, 200));
        dialog.toolbar.setTabs({{"Home", {
            {"Files", {{"New document", []{}}, {"Open document", []{}}, {"Save document", []{}}}},
            {"Tools", {
                {"Toggle drawing", [&] { ++clicks; }, icon, "Toggle", true, true, true},
                {"Disabled command", [&] { ++disabledClicks; }, icon, "Disabled", false, false, false}
            }}
        }}});
        auto& toolbar = dialog.toolbar;
        auto* tools = toolbar.ribbon.children().back()->as<Group>();
        auto* toggle = tools->children().front()->as<Button>();
        auto* disabled = tools->children().back()->as<Button>();
        assert(toggle->icon().width() == 16 && toggle->tooltip() == "Toggle");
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
        assert(flyout && flyout->text() == "...");
        backend.modal = [&](Dialog* popup) {
            assert(popup->is<Bubble>());
            auto nodes = popup->childrenTree();
            auto* command = nodes[nodes.size()-2]->as<Button>();
            auto* disabledCommand = nodes.back()->as<Button>();
            assert(command && command->icon().width() == 16 && command->checked());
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
        ColorDialog color;
        color.color = Image::rgba(1, 2, 3, 100);
        assert(color.showModal(&dialog) == color.color);
        backend.cancelled = true;
        assert(!file.showModal(&dialog) && !folder.showModal(&dialog) && !color.showModal(&dialog));
    }
    assert(init == 1 && destroy == 1);
    std::cout << "Extended controls model tests passed\n";
}
