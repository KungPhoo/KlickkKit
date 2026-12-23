#pragma once

#include "klickkit.h"

namespace KK {
struct Node;

// Your own backend?
// - Derive from this class
// - Implement bool KK::InitNativeBackend()
// - and set the KK::native pointer to a static instance
//   on program start.

class KlickKitNative {
public:
    friend struct Node;
    enum UpdateMask {
        // widget is visible and occupies space on the screen
        UM_Visible = 1,
        // widget is enabled for user input
        UM_Enabled,
        // the size of this or the layout of the children was changed
        UM_Layout,
        // just te size of this widget was changed
        UM_Size,
        // the text was changed
        UM_Text,
        // the image of an ImageBox was set
        UM_Image,
        // the icon of a Dialog was set
        UM_Icon,
        // the item collection was changed
        UM_Items,
        // the index of the selected item was changed
        UM_Selection,
        UM_Tooltip,
        UM_Check,
        UM_Scroll,
        UM_TreeItems,
        UM_TreeSelection,
        UM_TreeExpansion,

        UM_zzz

    };

    KlickKitNative() = default;
    virtual ~KlickKitNative() {
        KK::native = nullptr;
    }

    // create this node's GUI widget.
    virtual bool createNode(Node* n) = 0;
    // destroy this node's GUI widget.
    virtual bool destroyNode(Node* n) = 0;

    // override to return the average font size (KlickKit default widget sizes depends heavily on this)
    // this function is called in constructors, before any init() etc. is called.
    virtual Vec fontSize() = 0;

    // override this for GUI framework initialization
    virtual bool init() { return true; }

    // show and run dialog main loop. Returns dialog->result of the last closed node.
    virtual Node* showDialog(Dialog* dialog, bool waitForClose = true) = 0;

    // force to close a dialog (send WM_CLOSE etc.)
    virtual void closeDialog(Dialog* dialog) = 0;


    // update Node properties in GUI widget
    virtual void update(Node* node, UpdateMask updateWhat) = 0;

    virtual void invalidate(NativeView*) = 0;
    virtual void captureMouse(NativeView*) = 0;
    virtual void releaseMouse(NativeView*) = 0;
    virtual void focus(NativeView*) = 0;

    // setters for the node members, that bypass the native setters
    void setNativeInsets(Node* node, const Insets& insets) { node->m_insets = insets; }
    void setOrigin(Dialog* node, Vec pos) { node->m_rect.origin = pos; }
    void setSize(Node* node, Vec size) { node->m_rect.size = size; }
    void setText(Node* node, const std::string& text) { node->m_text = text; }
    void setSelection(List* node, int index) { node->m_selection = index; }
    void setCheckState(CheckBox* node, CheckBox::State state) { node->m_state = state; }

    // Call these from native user-event handlers, not from programmatic updates.
    void treeSelectionChanged(TreeView* tree, std::string id);
    void treeItemExpanded(TreeView* tree, const std::string& id, bool expanded);
    void treeItemActivated(TreeView* tree, const std::string& id);
};

bool InitNativeBackend();


}; // namespace KK
