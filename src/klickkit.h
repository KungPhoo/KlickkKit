#pragma once
#include <string>
#include <vector>
#include <span>
#include <algorithm>
#include <iostream>
#include <cmath>
#include <functional>
#include <utility>
#include <stdexcept>
#include <memory>
#include <unordered_map>
#include "xpm_image.h"

#include "rect.h"
#include "image.h"
#include "treeitem.h"
#include "itxt_image.h"
#include "xpm_image.h"

namespace KK {
class KlickKitNative;
struct Container;
struct Button;
extern KlickKitNative* native;

// == SETTINGS ==
struct Settings {
    Vec klickSize = { 8, 16 };
};
static Settings& settings();

// == STYLE ==
struct NodeStyle {
    bool dynamicWidth  = false;
    bool dynamicHeight = false;
    bool visible       = true;
    bool enabled       = true;

    int widthWeight  = 1; // in case of multiply dynamic widgets, this weights their ratio
    int heightWeight = 1;

    int childSpacing = 4; // pixels between child widgets

    bool layoutChanged(const NodeStyle& s) const {
        return dynamicHeight != s.dynamicHeight
            || dynamicWidth != s.dynamicWidth
            || (dynamicWidth && widthWeight != s.widthWeight)
            || (dynamicHeight && heightWeight != s.heightWeight);
    }
};

// == TOOL ==
struct Tool {
    static std::string uniqueId();
    static Vec klickSize(); // size of a standard character
    // special character, that separates text from tooltip text in the constructor
    static constexpr std::string toolTipTextSeparator() {
        return { "\x1d" };
    }
};


// ttt: Tool Tip Text -> concatenate node text and tooltip as one argument. KKBUTTON(ok, ttt("OK", "Sends OK"))
inline std::string ttt(std::string name, std::string toolTipText) { return name + Tool::toolTipTextSeparator() + toolTipText; }



// == NODE ==
// the base class for all widgets
// - all getters return the internal data
// - all setters will promote to the native widget
// - size() is the client area. When style().dynamicWidth or dynamicHeight is set
//   this value might change. Otherwise it's a fixed widget size.
// - minSize() is the minimum client size for dynamic size widgets.
struct Node {
    friend class KlickKitNative;
    friend struct Container;
    friend struct NodeStack;

protected:
    NodeStyle m_style;
    std::string m_id;
    std::string m_text;
    std::string m_tooltip;
    Rect m_rect { }; // client rect, relative to m_parent
    Vec m_minSize { }; // minimum size for this widget
    Insets m_insets { }; // native GUI framing around client area for outer box
    Container* m_parent = nullptr;

public:
    Node(std::string id)
        : m_id(id) {
        pushConstrutor();
    }
    Node(std::string id, std::string text)
        : m_id(id) {
        setTextWithToolTip(text);
        pushConstrutor();
    }
    Node(const Node&) noexcept            = delete;
    Node(Node&&) noexcept                 = delete;
    Node& operator=(const Node&) noexcept = delete;
    Node& operator=(Node&&) noexcept      = delete;
    virtual ~Node();
    void* nativeWnd = nullptr; // HWND, GtkWindow, QtWidget etc.
    Container* parent() { return m_parent; }
    const Container* parent() const { return m_parent; }
    Container* parentRoot();


    const NodeStyle& style() const { return m_style; }
    void setStyle(NodeStyle& style);


    bool visible(bool includeParents = true) const;
    void setVisible(bool show = true);
    bool enabled(bool includeParents = true) const;
    void setEnabled(bool enable = true);
    // Focus a visible, enabled non-container widget.
    void setFocus();


    const std::string& id() const { return m_id; }
    template <class T>
    bool is() const { return dynamic_cast<const T*>(this) != nullptr; }
    template <class T>
    T* as() { return dynamic_cast<T*>(this); }
    template <class T>
    const T* as() const { return dynamic_cast<const T*>(this); }
    std::string type() const;

    // native frame around client rect to get the outer box
    const Insets& nativeInsets() const { return m_insets; }

    // client rect, relative to parent
    const Rect& rect() const { return m_rect; }
    // client size
    const Vec& size() const { return m_rect.size; }

    void setGrow(bool dynamicWidth, bool dynamicHeight);
    void setSize(Vec size);

    Vec minSize() const;
    void setMinSize(Vec minimumSize);

    // client rect, relative to screen origin
    Rect rectGlobal() const;
    // client rect, relative to dialog node
    Rect rectDialog() const;
    // Minimum client size including the layout of children. With insets,
    // also include this node's own native frame.
    virtual Vec layoutMinSize(bool withInsets = true) const;

    // text
    virtual void setText(const std::string& text);
    virtual std::string text() const { return m_text; }
    const std::string& tooltip() const { return m_tooltip; }
    void setTooltip(std::string text);


    // simple access of container children
    virtual std::vector<Node*> childrenTree() { return { this }; }
    virtual std::span<Node*> children() { return { }; }
    virtual std::span<Node* const> children() const { return { }; }

    // -- static --
    template <class T>
    static std::vector<T*> allNodesOfType() {
        std::vector<T*> v;
        for (Node* n : allActiveNodes()) {
            if (n->is<T>()) {
                v.push_back(n->as<T>());
            }
        }
        return v;
    }

    // -- functionality --

    void dumpTree(int indent = 0) const;


    // -- overrides --
    virtual void doesInit() { }
    // Called after the complete native dialog hierarchy exists.
    virtual void doesNativeTreeReady() { }
    // std::function<void(Node*)> onInit = nullptr; // called before native backend creates GUI


    // -- callbacks --
    std::function<void(Node*)> onResize = nullptr;

    struct MouseInput {
        enum class Action { Move,
                            Press,
                            Release,
                            DoubleClick,
                            Wheel,
                            Cancel,
                            Leave };

        Action action  = Action::Move;
        int button     = 0; // 1=left, 2=right, 3=middle, 4/5=extra buttons
        int buttonBits = 0; // bit (button - 1) is set while held

        Vec position { }; // relative to the source widget
        Vec screenPosition { };
        Vec wheelDelta { }; // native wheel units (120 per notch on Win32)

        bool shift   = false;
        bool ctrl    = false;
        bool alt     = false;
        bool handled = false;
    };
    struct KeyInput {
        bool pressed = true; // otherwise key-up event
        // Backend-independent key identity, even with Ctrl held.
        enum class Key { Unknown,
                         Enter,
                         Escape,
                         Backspace,
                         Delete,
                         Up,
                         Down,
                         Left,
                         Right,
                         A,
                         B,
                         C,
                         D,
                         E,
                         F,
                         G,
                         H,
                         I,
                         J,
                         K,
                         L,
                         M,
                         N,
                         O,
                         P,
                         Q,
                         R,
                         S,
                         T,
                         U,
                         V,
                         W,
                         X,
                         Y,
                         Z,
                         Tab };
        Key key           = Key::Unknown;
        uint32_t scancode = 0; // optional native scan code, not portable
        bool handled      = false;
        bool holdAlt = false, holdAltGr = false, holdLCtrl = false, holdRCtrl = false, holdLShift = false, holdRShift = false;
        inline bool holdShift() const { return holdLShift || holdRShift; }
        inline bool holdCtrl() const { return holdLCtrl || holdRCtrl; }
        std::string text;
    };
    // Mouse events bubble from the source to its ancestors until handled.
    // Setting handled also suppresses the native widget's default action.
    // The source Node and its client-relative position remain unchanged.
    std::function<void(Node*, MouseInput*)> onMouseInput = nullptr;

    // keyboard input bubbles up to the first Node that handles it.
    // Set handled to suppress native default behavior (e.g. Enter or Escape).
    // the argument node is the actual native widget that got the event
    // and might differ on each backend.
    std::function<void(Node*, KeyInput*)> onKeyInput = nullptr;


protected:
    virtual bool createNative();
    void pushConstrutor();
    void popDestructor();

    friend struct Container;
    static std::vector<Node*>& allCtorNodes() {
        static std::vector<Node*> nodes;
        return nodes;
    }

    static std::vector<Node*>& allActiveNodes() {
        static std::vector<Node*> nodes;
        return nodes;
    }
    void setTextWithToolTip(const std::string& text) {
        auto pos = text.find(Tool::toolTipTextSeparator());
        if (pos == std::string::npos) {
            m_text = text;
        } else {
            m_text    = text.substr(0, pos);
            m_tooltip = text.substr(pos + Tool::toolTipTextSeparator().length());
        }
    }
};



using MouseInput = Node::MouseInput;

// == CONTAINER ==
// the base class for all widgets, that really have children
struct Container : public Node {
    friend class KlickKitNative;
    Container(std::string id, std::string text = { })
        : Node("container " + id, text) {
        m_style.dynamicHeight = true;
        m_style.dynamicWidth  = true;
    }



    // children
    std::vector<Node*> childrenTree() override;
    std::span<Node*> children() override { return std::span<Node*>(m_children); }
    std::span<Node* const> children() const override { return std::span<Node* const>(m_children); }

    bool layoutIsGrid() const {
        return m_columnCount > 0 && children().size() > 1;
    }
    void setLayoutGrid(int numberOfColumns) {
        m_columnCount = numberOfColumns;
        parentRoot()->updateLayout();
    }
    int layoutColumnCount() const {
        if (m_columnCount != 0) {
            int n = int(children().size());
            return std::min(n, m_columnCount);
        }
        return int(children().size()); // horizontal layout
    }
    int layoutRowCount() const {
        int cc = m_columnCount;
        if (cc > 0) {
            int kc   = int(children().size());
            int full = kc / cc;
            int rest = kc % cc;
            if (rest > 0) {
                ++full;
            }
            return full;
        }

        return 1; // horizontal layout
    }

    Vec layoutMinSize(bool withInsets = true) const override;

    // update all widget rectangles
    virtual void updateLayout(bool updateNative = false);

    // Coalesce layout requests while changing a subtree (e.g. a toolbar).
    void batchLayout(const std::function<void()>& changes);

protected:
    // Called once after the declared tree has been parsed, before assigning
    // parents and creating native widgets. Composite containers can insert
    // owned, generated children here.
    virtual void prepareChildren() { }
    void setInitialChildGrow(Node* child, bool width, bool height) {
        child->m_style.dynamicWidth  = width;
        child->m_style.dynamicHeight = height;
    }
    // Custom layouts assign client rectangles without recursively
    // requesting another root layout for each individual child.
    void setChildLayoutRect(Node* child, Rect rect) { child->m_rect = rect; }
    // The minimum-size calculation and placement use the same track gaps.
    std::vector<int> layoutGridGaps(bool horizontal) const;
    void layoutGridSizes(std::vector<int>* pWidths        = nullptr,
                         std::vector<int>* pHeights       = nullptr,
                         std::vector<int>* pminWidths     = nullptr,
                         std::vector<int>* pminHeights    = nullptr,
                         std::vector<int>* pInsetsWidths  = nullptr,
                         std::vector<int>* pInsetsHeights = nullptr) const;

    void buildParents() {
        for (Node* c : children()) {
            c->m_parent = this;
            auto* cn    = dynamic_cast<Container*>(c);
            if (cn) {
                cn->buildParents();
            }
        }
    }
    void buildNativeTree();
    friend struct Dialog;
    std::vector<Node*> m_children;
    int m_columnCount           = 2; // TODO 0: flex layout
    unsigned m_layoutBatchDepth = 0;
    bool m_layoutPending        = false;
    bool m_nativeLayoutPending  = false;
};

// == END OF SCOPE ==
// a marker "widget" that tells the class constructor to end the scope of
// a container
struct EndOfScope : Node {
public:
    EndOfScope()
        : Node("endOfScope") { buildTreeWhenReady(); }

private:
    void buildTreeWhenReady();
};



// == DIALOG ==
// derive from this to get a main window
struct Dialog : public Container {
    friend class KlickKitNative;
    Dialog(std::string id, std::string label = { })
        : Container(id, label) {
        m_rect.origin   = { 100, 100 };
        m_rect.size     = { 300, 300 };
        m_minSize       = { 300, 300 };
        m_text          = label;
        m_icon          = xpmImage(nullptr);
        m_style.visible = false;
    }

    virtual void show();
    virtual Node* showModal();
    virtual void close();
    // Optional dialog keyboard defaults. Widgets must belong to this dialog.
    void setDefaultButton(Button* button);
    Button* defaultButton() const { return m_defaultButton; }
    void setInitialFocus(Node* node);
    Node* initialFocus() const { return m_initialFocus; }

    // only for dialog windows
    virtual void setPosition(Vec topLeft);
    virtual const Image& icon() const { return m_icon; }
    virtual void setIcon(const Image& img);

    Node* result = this; // the widget that is responsible for closing the dialog

    // -- overrides --
    virtual bool doesClose() { return true; /* yes, do close */ }


protected:
    bool createNative() override;
    Image m_icon;
    Button* m_defaultButton = nullptr;
    Node* m_initialFocus    = nullptr;
    friend struct EndOfScope;
    void buildTree();
};

// == BUBBLE ==
// a container, that pops when it looses focus
struct Bubble : public Dialog {
    friend class KlickKitNative;
    Bubble(std::string id, std::string dummy)
        : Dialog(id, dummy) {
        // setVisible(false);
        m_style.visible = false;
    }
};


// == NODESTACK ==
struct NodeStack : public Container {
    friend class KlickKitNative;

    NodeStack(std::string id, std::string unusedText = { })
        : Container(id, unusedText) { }

    ~NodeStack() override = default;
    // Runtime allocations are owned here; declared member widgets are not.
    // Use this for leaf widgets or empty NodeStacks, not macro-defined subtrees.
    template <class T, class... Args>
    T* pushNode(std::string id, Args&&... args) {
        auto owned = std::make_unique<T>(std::move(id), std::forward<Args>(args)...);
        T* t       = owned.get();
        std::erase(allCtorNodes(), static_cast<Node*>(t));
        t->m_parent = this;
        if (!nativeWnd || !static_cast<Node*>(t)->createNative()) {
            throw std::runtime_error("pushNode requires a live native parent");
        }
        m_ownedChildren.push_back(std::move(owned));
        m_children.push_back(t);
        Container* root = parentRoot();
        if (root) {
            root->updateLayout(true);
        }
        return t;
    }
    // delete an existing node
    bool popNode() { return deleteNode(int(m_children.size()) - 1); }
    bool deleteNode(int index) {
        if (index < 0 || index >= int(m_children.size())) {
            return false;
        }
        Node* n    = m_children[index];
        auto owned = std::find_if(m_ownedChildren.begin(), m_ownedChildren.end(),
                                  [n](const auto& ptr) { return ptr.get() == n; });
        if (owned == m_ownedChildren.end()) {
            return false;
        }
        m_children.erase(m_children.begin() + index);
        m_ownedChildren.erase(owned);
        Container* root = parentRoot();
        if (root) {
            root->updateLayout(true);
        }
        return true;
    }

private:
    std::vector<std::unique_ptr<Node>> m_ownedChildren;
};




// == GROUP ==
// a group box with a text
struct Group : public NodeStack {
    friend class KlickKitNative;
    Group(std::string id, std::string label = { })
        : NodeStack(id, label) {
        m_text    = label;
        m_minSize = Tool::klickSize() * Vec { 8, 2 };
    }
};


// == LABEL ==
struct Label : public Node {
    friend class KlickKitNative;
    Label(std::string id, std::string tx = { })
        : Node(id, tx) {
        m_rect.size = Tool::klickSize() * Vec { 16, 1 };
        m_minSize   = Tool::klickSize() * Vec { 8, 1 };
        updateSizeAfterSetText();
    }

    void setText(const std::string& text) override {
        Node::setText(text);
    };

protected:
    void updateSizeAfterSetText() {
        int cols = 1, rows = 1;
        int col = 1;
        for (char c : m_text) {
            ++col;
            if (c == '\n') {
                ++rows;
                cols = std::max(cols, col);
                col  = 1;
            }
        }
        cols = std::max(cols, col);

        Vec betterSize = Tool::klickSize() * Vec { cols, rows };
        betterSize.maxOf(m_rect.size);
        setSize(betterSize);
    }
};



// == TEXT ==
struct Text : public Node {
    friend class KlickKitNative;
    bool multiline = false;
    Text(std::string id, std::string tx = { })
        : Node(id, tx)
        , multiline(false) {
        m_rect.size = Tool::klickSize() * Vec { 16, 1 };
        m_minSize   = Tool::klickSize() * Vec { 2, 1 };
    }
    // events
    std::function<void(Text*)> onChange = nullptr;
};


// == BUTTON ==
struct Button : public Node {
    friend class KlickKitNative;
    // Position of the icon relative to the button caption.
    enum class IconPosition { Left,
                              Right,
                              Above,
                              Below };
    Button(std::string id, std::string label = { })
        : Node(id, label) {
        m_rect.size = Tool::klickSize() * Vec { 32, 3 } / 2;
        m_minSize   = Tool::klickSize() * Vec { 4, 3 } / 2;
    }
    void setIcon(const Image& icon);
    const Image& icon() const { return m_icon; }
    void setIconPosition(IconPosition position);
    IconPosition iconPosition() const { return m_iconPosition; }
    void setCheckable(bool checkable);
    bool checkable() const { return m_checkable; }
    void setChecked(bool checked);
    bool checked() const { return m_checked; }

    // events
    std::function<void(Node*)> onClick = nullptr;

private:
    Image m_icon;
    IconPosition m_iconPosition = IconPosition::Left;
    bool m_checkable = false;
    bool m_checked   = false;
    friend class KlickKitNative;
};

// == SEPARATOR ==
// Compact divider; grows in the direction of the line.
struct Separator : Node {
    enum class Axis { Horizontal,
                      Vertical };
    explicit Separator(std::string id, Axis axis = Axis::Horizontal)
        : Node(std::move(id))
        , m_axis(axis) {
        const bool horizontal = axis == Axis::Horizontal;
        m_style.dynamicWidth  = horizontal;
        m_style.dynamicHeight = !horizontal;
        m_rect.size           = horizontal ? Vec { Tool::klickSize().x * 8, 1 }
                                           : Vec { 1, Tool::klickSize().y * 4 };
        m_minSize             = { 1, 1 };
    }
    Axis axis() const { return m_axis; }

private:
    Axis m_axis;
};

// == NATIVE VIEW ==
// onPaint runs on the native UI thread. nativePaintContext is a transient,
// backend-specific drawing context (HDC on Win32) valid only during onPaint.
struct NativeView : Node {
    // Native system cursor while the pointer is over this view.
    enum class Cursor { Default,
                        Arrow,
                        ResizeHorizontal,
                        ResizeVertical };
    Cursor cursor = Cursor::Default;
    explicit NativeView(std::string id)
        : Node(std::move(id)) {
        m_rect.size = Tool::klickSize() * Vec { 16, 8 };
        m_minSize   = Tool::klickSize();
    }
    ~NativeView() override;
    std::function<void(NativeView*)> onPaint;
    std::function<void(NativeView*)> onCreated;
    std::function<void(NativeView*)> onDestroy;
    void* nativePaintContext = nullptr;
    void invalidate();
    void captureMouse();
    void releaseMouse();
    // UI-thread periodic callback; 0 stops it. No worker thread is created.
    void setTimerInterval(unsigned milliseconds);
    unsigned timerInterval() const { return m_timerInterval; }
    std::function<void(NativeView*)> onTimer;

private:
    unsigned m_timerInterval = 0;

protected:
    bool createNative() override;
};

// == HTML VIEW ==
// Optional native browser widget (KLICKKIT_ENABLE_HTML). UTF-8 input,
// callbacks on the UI thread, no browser-engine dependency when disabled.
struct HtmlView : Node {
    explicit HtmlView(std::string id);
    ~HtmlView() override;

    void setHtml(const std::string& html);
    // Convert CommonMark to an HTML document. As with setHtml(), only supply
    // trusted content: Markdown may contain raw HTML and scripts.
    void setMarkdown(const std::string& markdown);
    void setUrl(const std::string& url);
    // Scripts submitted before onReady are queued for the current document.
    void executeJavaScript(const std::string& script);

    bool ready() const { return m_ready; }
    const std::string& error() const { return m_error; }

    std::function<void(HtmlView*)> onReady;
    // String messages from locally supplied HTML: klickkit.postMessage(text).
    std::function<void(HtmlView*, std::string)> onMessage;
    std::function<void(HtmlView*, std::string)> onError;

protected:
    bool createNative() override;

private:
    void navigate(std::string content, bool isUrl);
    std::string m_content;
    std::string m_error;
    std::vector<std::string> m_pendingScripts;
    uint64_t m_revision = 1;
    bool m_isUrl = false;
    bool m_started = false;
    bool m_ready = false;
    // Reentrant callbacks may remove a dynamically allocated HtmlView.
    std::shared_ptr<int> m_lifetime = std::make_shared<int>(0);
    friend class KlickKitNative;
};


// == OPENGL VIEW ==
// The backend owns the context; GL callbacks run with it current on the UI
// thread. Configure the requested format before the first paint/makeCurrent.
struct OpenGLView : NativeView {
    explicit OpenGLView(std::string id);
    ~OpenGLView() override;

    int majorVersion = 3;
    int minorVersion = 3;
    int depthBits    = 24;
    int stencilBits  = 8;
    int samples      = 4; // requested MSAA count; see actualSamples()

    std::function<void(OpenGLView*)> onGLInit;
    std::function<void(OpenGLView*)> onGLPaint;
    std::function<void(OpenGLView*)> onGLDestroy;

    void makeCurrent();
    // Call while this view's context is current, such as in onGLInit.
    void* getProcAddress(const char* name) const;
    int actualSamples() const { return m_actualSamples; }

private:
    int m_actualSamples = 0;
    friend class KlickKitNative;
};

// == CHECKBOX (two states by default; optional mixed state) ==
struct CheckBox : Node {
    enum class State { Unchecked,
                       Checked,
                       Mixed };
    CheckBox(std::string id, std::string label = { }, State initial = State::Unchecked, bool threeState = false)
        : Node(std::move(id), std::move(label))
        , m_state(initial)
        , m_threeState(threeState || initial == State::Mixed) {
        m_rect.size = Tool::klickSize() * Vec { 20, 1 };
        m_minSize   = Tool::klickSize() * Vec { 4, 1 };
    }
    State state() const { return m_state; }
    bool threeState() const { return m_threeState; }
    // Mixed is meaningful only in three-state mode; otherwise it is unchecked.
    void setState(State value);
    std::function<void(CheckBox*)> onChange;

private:
    State m_state;
    bool m_threeState;
    friend class KlickKitNative;
};

// == SCROLL VIEW ==
// Scrollbars belong to the native viewport; the child tree is normal KK layout.
struct ScrollView : Container {
    explicit ScrollView(std::string id, std::string unused = { })
        : Container(std::move(id)) {
        m_minSize     = Tool::klickSize() * Vec { 10, 6 };
        m_columnCount = 1;
    }
    Vec scrollOffset() const { return m_scrollOffset; }
    Vec contentSize() const { return m_contentSize; }
    void setScrollOffset(Vec offset);
    Vec layoutMinSize(bool withInsets = true) const override;
    void updateLayout(bool updateNative = false) override;

private:
    Vec m_scrollOffset { };
    Vec m_contentSize { };
    Vec m_scrollViewport { };
};

// == ImageBox ==
struct ImageBox : public Button {
    friend class KlickKitNative;
    bool multiline = false;
    ImageBox(std::string id, const Image& img)
        : Button(id, "Image")
        , m_image(img) {
        m_rect.size = img.size();
        m_minSize   = Tool::klickSize();
    }
    void setImage(const Image& img);
    const Image& image() const { return m_image; }

    ~ImageBox();

private:
    Image m_image;
};

// == LIST ==
struct List : public Node {
    friend class KlickKitNative;

protected:
    std::vector<std::string> m_items;
    int m_selection;

public:
    List(std::string id, const std::vector<std::string>& items = { }, int selection = -1)
        : Node(id)
        , m_items(items)
        , m_selection(selection) {
        m_rect.size = Tool::klickSize() * Vec { 16, 8 };
        m_minSize   = Tool::klickSize() * Vec { 4, 2 };
    }

    const std::vector<std::string>& items() const { return m_items; }
    void setItems(const std::vector<std::string>& items);

    int selection() const { return m_selection; }
    void setSelection(int index);

    // events
    std::function<void(List*)> onChange = nullptr;
};

// == COMBOBOX ==
struct ComboBox : public List {
    friend class KlickKitNative;
    bool editable = false; // set via constructor, native style is chosen at creation
    ComboBox(std::string id, const std::vector<std::string>& items = { },
             int selection = -1, bool allowEditing = false)
        : List(id, items, selection)
        , editable(allowEditing) {
        m_rect.size = Tool::klickSize() * Vec { 32, 3 } / 2;
        m_minSize   = Tool::klickSize() * Vec { 4, 1 };
    }
    void setText(const std::string& value) override;
    std::string text() const override {
        if (m_selection >= 0 && m_selection < int(m_items.size())) {
            return m_items[std::size_t(m_selection)];
        }
        return m_text;
    }

    // Editable combos: onChange is inherited from List (live edits).
    // Enter, accepting a dropdown choice, or leaving a dirty field commits.
    // Escape restores the value from the start of the edit transaction.
    std::function<void(ComboBox*)> onCommit;
    std::function<void(ComboBox*)> onCancel;
    bool editing() const { return m_editing; }

private:
    bool m_editing          = false;
    int m_originalSelection = -1;
    std::string m_originalText;
};


// == TAB CONTROL ==
// A native single-row tab control with a real content area. Children are
// shared by the tabs; onChange can update the page or switch its content.
struct TabControl : Container {
    friend class KlickKitNative;
    TabControl(std::string id, const std::vector<std::string>& labels = { }, int selection = -1)
        : Container(std::move(id))
        , m_items(labels)
        , m_selection(clampSelection(selection)) {
        m_rect.size   = Tool::klickSize() * Vec { 24, 4 };
        m_minSize     = Tool::klickSize() * Vec { 8, 1 };
        m_columnCount = 1;
    }

    const std::vector<std::string>& items() const { return m_items; }
    void setItems(const std::vector<std::string>& items);
    int selection() const { return m_selection; }
    void setSelection(int index);
    // Prevent user tab changes without disabling the page or its children.
    // Programmatic setSelection() and setItems() remain available.
    void lockSelection(bool doLock = true);
    bool selectionLocked() const { return m_selectionLocked; }
    std::function<void(TabControl*)> onChange;
    Vec layoutMinSize(bool withInsets = true) const override;

private:
    std::vector<std::string> m_items;
    int m_selection;
    bool m_selectionLocked = false;
    int clampSelection(int index) const {
        return std::clamp(index, -1, int(m_items.size()) - 1);
    }
};

// == NATIVE TREE VIEW ==
struct TreeView : Node {
    friend class KlickKitNative;
    explicit TreeView(std::string id);
    ~TreeView() override;
    void setItems(Tree items);
    const Tree& items() const { return m_items; }
    void setSelected(std::string id); // empty ID clears selection
    const std::string& selected() const { return m_selected; }
    void setExpanded(const std::string& id, bool expanded);
    bool isExpanded(const std::string& id) const;

    // Events are user-generated; programmatic setters are silent.
    std::function<void(TreeView*)> onChange;
    std::function<void(TreeView*, const std::string&)> onActivate;
    std::function<void(TreeView*, const std::string&, bool)> onExpand;
    // A backend reports intent only; the application owns tree mutations.
    enum class DropPosition { Before,
                              Inside,
                              After };
    std::function<void(TreeView*, const std::string&, const std::string&, DropPosition)> onDrop;
    // Optional Ctrl/Shift-click handler for application-defined selection.
    std::function<void(TreeView*, const std::string&, bool ctrl, bool shift)> onModifiedClick;

protected:
    bool createNative() override;

private:
    // Selection and expansion belong to the view, not to the reusable tree.
    struct ItemState {
        std::string parentId;
        bool hasChildren = false;
        bool expanded    = false;
    };
    Tree m_items;
    std::unordered_map<std::string, ItemState> m_itemStates;
    std::string m_selected;
    void expandAncestors(const std::string& id);
};

// == NEW WIDGET? ADD ALSO TO: ==
// Node::type()
// KlickKitNative implementations
#if 0

void types(Node* nd){
    if (nd == nullptr) { // desktop
    } else if (nd->is<Dialog>()) { // dialog main window
    } else if (nd->is<Group>()) { // group box
    } else if (nd->is<Label>()) { // text label (multiline)
    } else if (nd->is<Text>()) { // text input. Has wnd->multiline
    } else if (nd->is<Nodestack>()) { // container with dynamic list of nodes
    } else if (nd->is<Container>()) { // invisible container. Group etc. inherit from this!
    // KK_NEW_NODE_SEE_HERE
    }
}
#endif

}; // KK namespace


// == MACROS ==

#define zzKKMAKEUNIQUE2(a, b) a##b
#define zzKKMAKEUNIQUE(a, b)  zzKKMAKEUNIQUE2(a, b)

// #define KKBEGIN(WidgetType)                 \
//     class zzKKMAKEUNIQUE(KKbegin, __LINE__) \
//         : public WidgetType {               \
//     public:                                 \
//         zzKKMAKEUNIQUE(KKbegin, __LINE__)() \
//             : WidgetType(#WidgetType) { }





#define zzKKBEGINCONTAINER2(WidgetType, className, ...) \
    class className : public WidgetType {               \
    public:                                             \
        className()                                     \
            : WidgetType(#className __VA_OPT__(, ) __VA_ARGS__) { }
#define zzKKBEGINCONTAINER(WidgetType, className, ...) zzKKBEGINCONTAINER2(WidgetType, className, __VA_ARGS__)


// Extend existing Node by your own code (derive class)
#define KKEXTEND(baseClass, className) zzKKBEGINCONTAINER(KK::baseClass, className, #className)
#define KKEND(optionalInstanceName)                       \
    KK::EndOfScope zzKKMAKEUNIQUE(zzz_KK_end_, __LINE__); \
    }                                                     \
    optionalInstanceName;

// Container branches
#define KKCONTAINER()     zzKKBEGINCONTAINER(KK::Container, zzKKMAKEUNIQUE(KKgroup, __LINE__), "")
#define KKGROUP(label)    zzKKBEGINCONTAINER(KK::Group, zzKKMAKEUNIQUE(KKgroup, __LINE__), label)
#define KKTABCONTROL(...) zzKKBEGINCONTAINER(KK::TabControl, zzKKMAKEUNIQUE(KKtabs, __LINE__), __VA_ARGS__)
#define KKNODESTACK(name)                                                              \
    zzKKBEGINCONTAINER(KK::NodeStack, zzKKMAKEUNIQUE(KKnodestack, __LINE__), "stack"); \
    KKEND(name);

// Leaf controls
#define KKNODE(WidgetType, name, ...)    \
    WidgetType name {                    \
        #name __VA_OPT__(, ) __VA_ARGS__ \
    };

#define KKLABEL(name, /*text*/...)     KKNODE(KK::Label, name, __VA_ARGS__)
#define KKIMAGEBOX(name, /*image*/...) KKNODE(KK::ImageBox, name, __VA_ARGS__)
#define KKTEXT(name, /*text*/...)      KKNODE(KK::Text, name, __VA_ARGS__)
#define KKBUTTON(name, /*label*/...)   KKNODE(KK::Button, name, __VA_ARGS__)
#define KKLIST(name, /*text*/...)      KKNODE(KK::List, name, __VA_ARGS__)
#define KKCOMBOBOX(name, /*text*/...)  KKNODE(KK::ComboBox, name, __VA_ARGS__)
#define KKCHECKBOX(name, /*label*/...) KKNODE(KK::CheckBox, name, __VA_ARGS__)
#define KKTREEVIEW(name)               KKNODE(KK::TreeView, name)
#define KKSEPARATOR(name, /*axis*/...) KKNODE(KK::Separator, name, __VA_ARGS__)
#define KKHTML(name)                   KKNODE(KK::HtmlView, name)
#define KKOPENGLVIEW(name)             KKNODE(KK::OpenGLView, name)
#define KKNATIVEVIEW(name)             KKNODE(KK::NativeView, name)
#define KKSCROLLVIEW()                 zzKKBEGINCONTAINER(KK::ScrollView, zzKKMAKEUNIQUE(KKscroll, __LINE__), "")
// KK_NEW_NODE_SEE_HERE



// clang-format off

// == MESSAGEDIALOG ==
KKEXTEND(Dialog, MessageDialog)
protected:
    KKCONTAINER()
        KKLABEL(label)
    KKEND(topRow)
public:
    KKCONTAINER()
        KKBUTTON(buttonOK, "OK")
        KKBUTTON(buttonCancel, "Cancel")
        KKBUTTON(buttonYes, "Yes")
        KKBUTTON(buttonNo, "No")
    KKEND(bottomRow)

        enum Buttons{
            MD_OKCANCEL=1,
            MD_YESNO=2,
        };
    Buttons buttons = MD_OKCANCEL;
    std::string message;


    void doesInit() override {
        this->setSize(KK::Vec{400,200});
        this->setPosition({100,100});
        this->setLayoutGrid(1);
        bottomRow.setLayoutGrid(99);

        topRow.label.setText(message);
        topRow.label.setGrow(1,1);
        

        bottomRow.buttonOK.onClick = [&](Node* bt){
            result = bt;
            this->close();
            };
        bottomRow.buttonCancel.onClick = [&](Node* bt){result = bt; this->close();};
        bottomRow.buttonYes.onClick = [&](Node* bt){result = bt; this->close();};
        bottomRow.buttonNo.onClick = [&](Node* bt){result = bt; this->close();};
    }

    Node* showModal()override{
        // Callers set message after the constructor has already run doesInit().
        topRow.label.setText(message);
        if(buttons == MD_OKCANCEL){
            result = &bottomRow.buttonCancel;
            setDefaultButton(&bottomRow.buttonOK);
            bottomRow.buttonYes.setVisible(false);
            bottomRow.buttonNo.setVisible(false);
        }else{
            result = &bottomRow.buttonNo;
            setDefaultButton(&bottomRow.buttonNo);
            bottomRow.buttonOK.setVisible(false);
            bottomRow.buttonCancel.setVisible(false);
        }
        return Dialog::showModal();
    }
KKEND()
// clang-format on



#include "klickkit_native.h" // because of extern KlickKitNative* native;
