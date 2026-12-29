#include "klickkit_native.h"


namespace KK {
void KlickKitNative::tabSelectionChanged(TabControl* tabs, int index) {
    if (index < -1 || index >= int(tabs->m_items.size()) || index == tabs->m_selection) return;
    if (tabs->selectionLocked()) {
        // Some toolkits only notify after the selection has already changed.
        if (tabs->nativeWnd) update(tabs, UM_Selection);
        return;
    }
    tabs->m_selection = index;
    auto callback = tabs->onChange;
    if (callback) callback(tabs);
}
bool KlickKitNative::dispatchMouse(Node* source, Node::MouseInput& input) {
    auto alive = [](Node* node) {
        const auto& nodes = Node::allActiveNodes();
        return std::find(nodes.begin(), nodes.end(), node) != nodes.end();
    };
    for (Node* receiver = source; receiver && alive(source) && alive(receiver); ) {
        Node* parent = receiver->parent();
        auto callback = receiver->onMouseInput;
        if (callback) callback(source, &input);
        if (input.handled) return true;
        receiver = parent;
    }
    return input.handled;
}
bool KlickKitNative::dispatchKey(Node* source, Node::KeyInput& input) {
    if (!source) return false;
    auto alive=[](Node* node) {
        const auto& nodes=Node::allActiveNodes();
        return std::find(nodes.begin(),nodes.end(),node)!=nodes.end();
    };
    if (!alive(source)) return false;
    auto* text=source->as<Text>();
    if (input.pressed && input.key==Node::KeyInput::Key::Enter && !input.holdCtrl() &&
        !input.holdAlt && !input.holdShift() && (!text || !text->multiline) && !source->is<ComboBox>()) {
        for (auto* node=source;node;node=node->parent()) if (auto* dialog=node->as<Dialog>()) {
            auto* button=dialog->defaultButton();
            if (button && alive(button)) {
                if (auto* focused=source->as<Button>(); focused && focused->enabled() && focused->visible())
                    button=focused;
                if (button->enabled() && button->visible() && button->onClick) {
                    auto callback=button->onClick;
                    input.handled=true;
                    callback(button);
                    return true;
                }
            }
            break;
        }
    }
    for (auto* node=source;node && alive(node);node=node->parent()) {
        if (auto callback=node->onKeyInput) { callback(source,&input); break; }
    }
    return input.handled;
}
void KlickKitNative::comboBeginEdit(ComboBox* combo) {
    if (!combo->editable || combo->m_editing) return;
    combo->m_originalSelection = combo->selection();
    combo->m_originalText = combo->text();
    combo->m_editing = true;
}
void KlickKitNative::comboChanged(ComboBox* combo, int selection, std::string text) {
    if (selection < 0 || selection >= int(combo->items().size())) selection = -1;
    if (selection >= 0) text = combo->items()[std::size_t(selection)];
    if (combo->selection() == selection && combo->text() == text) return;
    comboBeginEdit(combo);
    setSelection(combo, selection);
    setText(combo, text);
    auto callback = combo->onChange;
    if (callback) callback(combo);
}
void KlickKitNative::comboCommit(ComboBox* combo, bool explicitCommit) {
    if (!combo->editable || (!combo->m_editing && !explicitCommit)) return;
    const bool dirty = combo->m_editing &&
        (combo->selection() != combo->m_originalSelection || combo->text() != combo->m_originalText);
    combo->m_editing = false;
    if (!dirty && !explicitCommit) return;
    auto callback = combo->onCommit;
    if (callback) callback(combo);
}
void KlickKitNative::comboCancel(ComboBox* combo) {
    if (!combo->editable) return;
    if (combo->m_editing) {
        int selection = combo->m_originalSelection;
        const auto original = combo->m_originalText;
        // The item collection may have been replaced while editing.
        if (selection < 0 || selection >= int(combo->items().size()) ||
            combo->items()[std::size_t(selection)] != original) selection = -1;
        combo->m_editing = false;
        setSelection(combo, selection);
        setText(combo, original);
        update(combo, UM_Selection);
        if (selection < 0) update(combo, UM_Text);
    }
    auto callback = combo->onCancel;
    if (callback) callback(combo);
}
} // namespace KK
