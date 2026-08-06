#pragma once
#include <string>
#include <vector>
#include <span>
#include <algorithm>
#include <iostream>
#include <cmath>
#include <functional>

namespace KK {
class KlickKitNative;
extern KlickKitNative* native;

// == VEC ==
// a class representing a point, size or 2D vector
struct Vec {
    int x = 0, y = 0;
    Vec() noexcept
        : x(0)
        , y(0) { }
    Vec(int vx, int vy) noexcept {
        x = vx;
        y = vy;
    }
    Vec(const Vec&) noexcept            = default;
    Vec(Vec&&) noexcept                 = default;
    Vec& operator=(const Vec&) noexcept = default;
    Vec& operator=(Vec&&) noexcept      = default;

    void operator+=(const Vec& oth) {
        x += oth.x;
        y += oth.y;
    }
    void operator-=(const Vec& oth) {
        x -= oth.x;
        y -= oth.y;
    }
    void operator*=(int n) {
        x *= n;
        y *= n;
    }
    Vec abs() const { return Vec(std::abs(x), std::abs(y)); }
    bool isNull() const { return x == 0 && y == 0; }
    bool operator==(const Vec& v) const { return x == v.x && y == v.y; }
    bool operator!=(const Vec& v) const { return x != v.x || y != v.y; }


    void snapToGrid(const Vec& grid) {
        if (grid.x != 0) {
            int n = (x + grid.x / 2) / grid.x;
            x     = n * grid.x;
        }
        if (grid.y != 0) {
            int n = (y + grid.y / 2) / grid.y;
            y     = n * grid.y;
        }
    }
};
inline Vec operator+(const Vec& a, const Vec& b) {
    Vec c(a);
    c += b;
    return c;
}
inline Vec operator-(const Vec& a, const Vec& b) {
    Vec c(a);
    c -= b;
    return c;
}
inline Vec operator*(int n, const Vec& b) {
    return Vec { n * b.x, n * b.y };
}
inline Vec operator*(const Vec& b, int n) {
    return Vec { n * b.x, n * b.y };
}

// == INSETS ==
struct Insets {
    int top    = 0;
    int left   = 0;
    int bottom = 0;
    int right  = 0;
    Vec topLeft() const {
        return Vec { left, top };
    }
    Vec bottomRight() const {
        return Vec { right, bottom };
    }
    Vec size() const {
        return Vec { left + right, top + bottom };
    }
};

// == RECT ==
struct Rect {
    Vec origin {};
    Vec size {};

    int width() const { return size.x; }
    int height() const { return size.y; }

    int left() const { return origin.x; }
    int top() const { return origin.y; }
    int right() const { return origin.x + size.x; }
    int bottom() const { return origin.y + size.y; }

    Rect() noexcept = default;
    Rect(int x, int y, int w, int h) noexcept
        : origin { x, y }
        , size { w, h } {
    }
    Rect(const Vec& org, const Vec& sz) noexcept
        : origin { org }
        , size { sz } {
    }
    Rect(const Rect&) noexcept            = default;
    Rect(Rect&&) noexcept                 = default;
    Rect& operator=(const Rect&) noexcept = default;
    Rect& operator=(Rect&&) noexcept      = default;
    bool operator==(const Rect& r) const { return origin == r.origin && size == r.size; }
    bool operator!=(const Rect& r) const { return origin != r.origin || size != r.size; }

    void operator+=(const Vec& oth) {
        origin += oth;
    }
    void operator-=(const Vec& oth) {
        origin -= oth;
    }
    void operator+=(const Insets& oth) {
        origin -= oth.topLeft();
        size += oth.topLeft();
        size += oth.bottomRight();
    }
    void operator-=(const Insets& oth) {
        origin += oth.topLeft();
        size -= oth.topLeft();
        size -= oth.bottomRight();
    }
};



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


// == NODE ==
// the base class for all widgets
// - all getters return the internal data
// - all setters will promote to the native widget
struct Node {
    friend class KlickKitNative;
    friend struct Container;

protected:
    NodeStyle m_style;
    std::string m_id;
    std::string m_text;
    Rect m_rect {}; // client rect, relative to m_parent
    Insets m_insets {}; // native GUI framing around client area for outer box
    Node* m_parent = nullptr;

public:
    Node(std::string id)
        : m_id(id) {
        pushConstrutor();
    }
    Node(std::string id, std::string text)
        : m_id(id)
        , m_text(text) {
        pushConstrutor();
    }
    Node(const Node&) noexcept            = delete;
    Node(Node&&) noexcept                 = delete;
    Node& operator=(const Node&) noexcept = delete;
    Node& operator=(Node&&) noexcept      = delete;
    virtual ~Node() { }
    void* nativeWnd = nullptr; // HWND, GtkWindow, QtWidget etc.
    Node* parent() { return m_parent; }
    const Node* parent() const { return m_parent; }
    Node* parentRoot() {
        if (m_parent != nullptr) {
            return m_parent->parentRoot();
        }
        return this;
    }


    const NodeStyle& style() const { return m_style; }
    void setStyle(NodeStyle& style);


    bool visible(bool includeParents = true) const;
    void setVisible(bool show = true);
    bool enabled(bool includeParents = true) const;
    void setEnabled(bool enable = true);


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
    // client rect, relative to screen origin
    Rect rectGlobal() const {
        Rect r = m_rect;
        if (m_parent != nullptr) {
            Rect pr = m_parent->rectGlobal();
            r += pr.origin;
        }
        return r;
    }
    // client rect, relative to dialog node
    Rect rectDialog() const {
        Rect r = m_rect;
        if (m_parent != nullptr && m_parent->m_parent != nullptr) {
            Rect pr = m_parent->rectGlobal();
            r += pr.origin;
        }
        return r;
    }

    // text
    void setText(const std::string& text);
    std::string text() const { return m_text; }


    // simple access of container children
    virtual std::vector<Node*> childrenTree() { return { this }; }
    virtual std::span<Node*> children() { return {}; }
    virtual std::span<Node* const> children() const { return {}; }

    // -- functionality --

    void dumpTree(int indent = 0) const;

protected:
    void pushConstrutor();

    friend struct Container;
    static std::vector<Node*>& allCtorNodes() {
        static std::vector<Node*> nodes;
        return nodes;
    }
};



// == CONTAINER ==
// the base class for all widgets, that really have children
struct Container : public Node {
    friend class KlickKitNative;
    Container(std::string id, std::string text = {})
        : Node("container " + id, text) {
        m_style.dynamicHeight = true;
        m_style.dynamicWidth  = true;
    }



    // children
    std::vector<Node*> childrenTree() override;
    std::span<Node*> children() override { return std::span<Node*>(m_children); }
    std::span<Node* const> children() const override { return std::span<Node* const>(m_children); }

    bool layoutIsGrid() const {
        return m_columnCount > 0;
    }
    void setLayoutGrid(int numberOfColumns) {
        m_columnCount = numberOfColumns;
        updateLayout();
    }
    int layoutColumnCount() const {
        if (m_columnCount != 0) {
            return m_columnCount;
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
    Vec layoutMinSize(bool withInsets = true) const; // the minimum size of this container incl. children

    // update all widget rectangles
    virtual void updateLayout();

protected:
    // std::vector<int> layoutMinRowHeights() const;
    // std::vector<int> layoutMinColWidths() const;
    void layoutGridSizes(std::vector<int>* pWidths        = nullptr,
                         std::vector<int>* pHeights       = nullptr,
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

    friend struct Dialog;
    std::vector<Node*> m_children;
    int m_columnCount = 2; // TODO 0: flex layout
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
    Dialog(std::string id, std::string label = {})
        : Container(id, label) {
        m_rect.size = { 300, 300 };
        m_text      = label;
    }

    virtual void onInitDialog() { }
    // std::function<void(Node*)> onInitDialog = nullptr; // called before native backend creates GUI
    int show();

    Node* result = nullptr; // the widget that is responsible for closing the dialog

protected:
    friend struct EndOfScope;
    void buildTree();
};

// == GROUP ==
// a group box with a text
struct Group : public Container {
    friend class KlickKitNative;
    Group(std::string id, std::string label = {})
        : Container(id, label) { m_text = label; }
};


// == LABEL ==
struct Label : public Node {
    friend class KlickKitNative;
    Label(std::string id, std::string tx = {})
        : Node(id, tx) { }
};

// == TEXT ==
struct Text : public Node {
    friend class KlickKitNative;
    bool multiline = false;
    Text(std::string id, std::string tx = {})
        : Node(id, tx)
        , multiline(false) { }
    // events
    std::function<void(Text*)> onTextChange = nullptr;
};

// == BUTTON ==
struct Button : public Node {
    friend class KlickKitNative;
    Button(std::string id, std::string label = {})
        : Node(id, label) { }
    // events
    std::function<void(Node*)> onClick = nullptr;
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
    } else if (nd->is<Container>()) { // invisible container. Group etc. inherit from this!
    }
}
#endif

}; // KK namespace


// == MACROS ==

#define KKMAKEUNIQUE2(a, b) a##b
#define KKMAKEUNIQUE(a, b)  KKMAKEUNIQUE2(a, b)

#define KKBEGIN(WidgetType)               \
    class KKMAKEUNIQUE(KKbegin, __LINE__) \
        : public WidgetType {             \
    public:                               \
        KKMAKEUNIQUE(KKbegin, __LINE__)() \
            : WidgetType(#WidgetType) { }

#define KKEND(name)                                     \
    KK::EndOfScope KKMAKEUNIQUE(zzz_KK_end_, __LINE__); \
    }                                                   \
    name;

#define KKBEGINCONTAINER2(WidgetType, className, text) \
    class className : public WidgetType {              \
    public:                                            \
        className()                                    \
            : WidgetType(#className, text) { }
#define KKBEGINCONTAINER(WidgetType, className, text) KKBEGINCONTAINER2(WidgetType, className, text)


#define KKDIALOG(className, caption) KKBEGINCONTAINER(KK::Dialog, className, caption)
#define KKGROUP(label)               KKBEGINCONTAINER(KK::Group, KKMAKEUNIQUE(KKgroup, __LINE__), label)

#define KKNODE(WidgetType, name, ...)    \
    WidgetType name {                    \
        #name __VA_OPT__(, ) __VA_ARGS__ \
    };

#define KKLABEL(name, /*text*/...)   KKNODE(KK::Label, name, __VA_ARGS__)
#define KKTEXT(name, /*text*/...)    KKNODE(KK::Text, name, __VA_ARGS__)
#define KKBUTTON(name, /*label*/...) KKNODE(KK::Button, name, __VA_ARGS__)
