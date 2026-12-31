#pragma once

#include "klickkit.h"
#include <optional>

namespace KK {
struct Node;
struct FileDialog;
struct FolderDialog;
struct ColorDialog;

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
        // Update the button's image and its position relative to the caption.
        UM_ButtonIcon,
        UM_ButtonCheck,
        // Update only the tab selector, not the content area or its children.
        UM_SelectionLock,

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

    // Optional native metrics for compact, stacked ribbon action buttons.
    // These are client sizes, excluding the native border and padding.
    virtual std::optional<Vec> compactRibbonContentSize(const std::string&, Vec) { return std::nullopt; }
    virtual int ribbonButtonInsets() const { return 8; }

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
    virtual void focus(Node*) = 0;
    virtual void setTimer(NativeView*, unsigned) {}
    virtual void* glProcAddress(const char*) { return nullptr; }

    // Optional capabilities. Backends without support fail explicitly.
    struct HtmlRequest {
        std::string content;
        bool isUrl = false;
        uint64_t revision = 0;
    };
    virtual bool supportsHtmlView() const { return false; }
    virtual void navigateHtml(HtmlView*) { throw std::runtime_error("HTML is not supported by this backend"); }
    virtual void executeHtmlScript(HtmlView*, const std::string&) { throw std::runtime_error("HTML is not supported by this backend"); }

    HtmlRequest htmlRequest(const HtmlView* view) const;
    // Revision checks reject completions for superseded requests. The native
    // backend must also discard callbacks after its widget has been destroyed.
    void htmlNavigationStarted(HtmlView*, uint64_t revision);
    void htmlLoaded(HtmlView*, uint64_t revision);
    void htmlLoadError(HtmlView*, uint64_t revision, std::string error);
    void htmlScriptError(HtmlView*, uint64_t revision, std::string error);
    void htmlMessage(HtmlView*, uint64_t revision, std::string message);

    virtual void makeGLCurrent(OpenGLView*) { throw std::runtime_error("OpenGL is not supported by this backend"); }
    virtual void destroyGL(OpenGLView*) noexcept {}
    virtual std::optional<std::string> chooseFile(const FileDialog&, Node*) { throw std::runtime_error("File dialogs are not supported"); }
    virtual std::optional<std::string> chooseFolder(const FolderDialog&, Node*) { throw std::runtime_error("Folder dialogs are not supported"); }
    // Legacy platform picker hook; ColorDialog now uses ordinary KK widgets.
    virtual std::optional<uint32_t> chooseColor(const ColorDialog&, Node*) { throw std::runtime_error("Color dialogs are not supported"); }

    // setters for the node members, that bypass the native setters
    void setNativeInsets(Node* node, const Insets& insets) { node->m_insets = insets; }
    void setOrigin(Dialog* node, Vec pos) { node->m_rect.origin = pos; }
    void setSize(Node* node, Vec size) { node->m_rect.size = size; }
    void setText(Node* node, const std::string& text) { node->m_text = text; }
    void setSelection(List* node, int index) { node->m_selection = index; }
    void setCheckState(CheckBox* node, CheckBox::State state) { node->m_state = state; }

    void setActualSamples(OpenGLView* view, int samples) { view->m_actualSamples = samples; }
    void setButtonChecked(Button* button, bool checked) { button->m_checked = button->m_checkable && checked; }

    // Return true if a callback consumed the mouse event.
    bool dispatchMouse(Node* source, Node::MouseInput& input);
    // Dispatch portable key events; true suppresses native handling.
    bool dispatchKey(Node* source, Node::KeyInput& input);

    // Editable combo transaction; native updates must not emit edit events.
    void comboBeginEdit(ComboBox* combo);
    void comboChanged(ComboBox* combo, int selection, std::string text);
    void comboCommit(ComboBox* combo, bool explicitCommit = false);
    void comboCancel(ComboBox* combo);

    // Call these from native user-event handlers, not from programmatic updates.
    // Apply TabControl::selectionLocked() at creation and on UM_SelectionLock;
    // veto user selection before it changes if possible. Late notifications
    // are rejected here and the native selection restored when necessary.
    void tabSelectionChanged(TabControl* tabs, int index);
    void treeSelectionChanged(TreeView* tree, std::string id);
    void treeItemExpanded(TreeView* tree, const std::string& id, bool expanded);
    void treeItemActivated(TreeView* tree, const std::string& id);
    void treeItemDropped(TreeView* tree, const std::string& source, const std::string& target, TreeView::DropPosition position);
    void treeModifiedClick(TreeView* tree, const std::string& id, bool ctrl, bool shift);
};

bool InitNativeBackend();


}; // namespace KK
