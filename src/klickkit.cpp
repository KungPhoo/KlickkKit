#include "klickkit.h"
#include "klickkit_native.h"
#include <algorithm>
#include <sstream>


namespace KK {

KlickKitNative* native = nullptr;

// == SETTING ==

Settings& settings() {
    static Settings s;
    return s;
}

// == TOOL ==

std::string Tool::uniqueId() {
    static int i = 1001;
    std::stringstream ss;
    ss << "id" << std::hex << i;
    ++i;
    return ss.str();
}
Vec Tool::klickSize() {
    return native->fontSize();
}

// == NODE ==
void Node::setTooltip(std::string text) {
    if (m_tooltip == text) return;
    m_tooltip = std::move(text);
    if (nativeWnd) native->update(this, KlickKitNative::UM_Tooltip);
}

NativeView::~NativeView() {
    if (nativeWnd && onDestroy) onDestroy(this);
}
bool NativeView::createNative() {
    if (!Node::createNative()) return false;
    if (m_timerInterval) native->setTimer(this,m_timerInterval);
    if (onCreated) onCreated(this);
    return true;
}
void NativeView::invalidate() { if (nativeWnd) native->invalidate(this); }
void NativeView::captureMouse() { if (nativeWnd) native->captureMouse(this); }
void NativeView::releaseMouse() { if (nativeWnd) native->releaseMouse(this); }
void Node::setFocus() {
    if (nativeWnd && visible() && enabled() && !is<Container>()) native->focus(this);
}
void NativeView::setTimerInterval(unsigned milliseconds) {
    m_timerInterval = milliseconds;
    if (nativeWnd) native->setTimer(this, milliseconds);
}
void* OpenGLView::getProcAddress(const char* name) const {
    return nativeWnd && name ? native->glProcAddress(name) : nullptr;
}

OpenGLView::OpenGLView(std::string id) : NativeView(std::move(id)) {}
OpenGLView::~OpenGLView() {
    if (native && nativeWnd) native->destroyGL(this);
}
void OpenGLView::makeCurrent() {
    if (!nativeWnd) throw std::runtime_error("OpenGLView has no native window");
    native->makeGLCurrent(this);
}

void Button::setIcon(const Image& icon) {
    m_icon = icon;
    if (nativeWnd) native->update(this, KlickKitNative::UM_ButtonIcon);
}
void Button::setCheckable(bool checkable) {
    if (m_checkable == checkable) return;
    m_checkable = checkable;
    if (!checkable) m_checked = false;
    if (nativeWnd) native->update(this, KlickKitNative::UM_ButtonCheck);
}
void Button::setChecked(bool checked) {
    checked = m_checkable && checked;
    if (m_checked == checked) return;
    m_checked = checked;
    if (nativeWnd) native->update(this, KlickKitNative::UM_ButtonCheck);
}

void CheckBox::setState(State state) {
    if (!m_threeState && state == State::Mixed) state = State::Unchecked;
    if (m_state == state) return;
    m_state = state;
    if (nativeWnd) native->update(this, KlickKitNative::UM_Check);
}

void ComboBox::setText(const std::string& value) {
    if (!editable) {
        auto it = std::find(m_items.begin(), m_items.end(), value);
        List::setSelection(it == m_items.end() ? -1 : int(it - m_items.begin()));
        return;
    }
    const bool hadSelection = m_selection >= 0;
    m_selection = -1;
    if (!hadSelection && value == m_text) return;
    m_text = value;
    if (nativeWnd) {
        if (hadSelection) native->update(this, KlickKitNative::UM_Selection);
        native->update(this, KlickKitNative::UM_Text);
    }
}

Vec ScrollView::layoutMinSize(bool withInsets) const {
    Vec s = m_minSize;
    if (withInsets) s += m_insets.size();
    return s;
}
void ScrollView::setScrollOffset(Vec position) {
    position.x = std::clamp(position.x, 0, std::max(0, m_contentSize.x - size().x));
    position.y = std::clamp(position.y, 0, std::max(0, m_contentSize.y - size().y));
    if (m_scrollOffset == position) return;
    m_scrollOffset = position;
    if (nativeWnd) native->update(this, KlickKitNative::UM_Scroll);
}
void ScrollView::updateLayout(bool updateNative) {
    Container::updateLayout(false);
    Vec content {};
    for (auto* n : children()) {
        if (!n->visible(false)) continue;
        const Rect outer = n->rect() + n->nativeInsets();
        content.x = std::max(content.x, outer.right());
        content.y = std::max(content.y, outer.bottom());
    }
    const bool geometryChanged = content != m_contentSize || size() != m_scrollViewport;
    m_contentSize = content;
    m_scrollViewport = size();
    const Vec previousOffset = m_scrollOffset;
    setScrollOffset(m_scrollOffset);
    if (nativeWnd && geometryChanged && previousOffset == m_scrollOffset)
        native->update(this, KlickKitNative::UM_Scroll);
    if (updateNative && nativeWnd) native->update(this, KlickKitNative::UM_Layout);
}

void Node::setGrow(bool dynamicWidth, bool dynamicHeight) {
    if (m_style.dynamicWidth == dynamicWidth && m_style.dynamicHeight == dynamicHeight) {
        return;
    }

    auto s          = style();
    s.dynamicWidth  = dynamicWidth;
    s.dynamicHeight = dynamicHeight;
    setStyle(s);
}


void Node::setSize(Vec size) {
    size = size.abs();
    if (m_rect.size == size) {
        return;
    }
    m_rect.size = size;

    // change full layout
    Container* topRoot = parentRoot();
    if (topRoot) {
        topRoot->updateLayout(true);
    } else {
        native->update(this, KlickKitNative::UM_Size);
    }
}

Vec Node::minSize() const {
    if (!m_style.dynamicHeight && !m_style.dynamicWidth) {
        return m_rect.size;
    }

    return m_minSize;
}

void Node::setMinSize(Vec minimumSize) {
    if (m_minSize == minimumSize) {
        return;
    }
    m_minSize = minimumSize;

    // adjust size if required
    minimumSize.maxOf(size());
    setSize(minimumSize);

    // change full layout
    Container* topRoot = parentRoot();
    if (topRoot) topRoot->updateLayout(true);
}

// client rect, relative to screen origin
Rect Node::rectGlobal() const {
    Rect r = m_rect;
    if (m_parent != nullptr) {
        Rect pr = m_parent->rectGlobal();
        r += pr.origin;
    }
    return r;
}



// text
void Node::setText(const std::string& text) {
    if (text == m_text) {
        return;
    }
    m_text = text;
    native->update(this, KlickKitNative::UM_Text);
}

Node::~Node() {
    native->destroyNode(this);
    popDestructor();
}

Container* Node::parentRoot() {
    if (m_parent != nullptr) {
        return m_parent->parentRoot();
    }
    return this->as<Container>();
}

void Node::setStyle(NodeStyle& style) {
    if (style.visible != m_style.visible) {
        setVisible(style.visible);
    }
    if (style.enabled != m_style.enabled) {
        setEnabled(style.enabled);
    }

    auto old = m_style;
    m_style  = style;
    if (style.layoutChanged(old)) {
        Container* topRoot = parentRoot();
        if (topRoot) topRoot->updateLayout(true);
    }
}

bool Node::visible(bool includeParents) const {
    if (!includeParents || !m_style.visible) {
        return m_style.visible;
    }
    // any parent hidden?
    Node* parent = m_parent;
    while (parent != nullptr) {
        if (!parent->m_style.visible) {
            return false;
        }
        parent = parent->m_parent;
    }
    return true;
}


void Node::setVisible(bool show) {
    m_style.visible = show;

    // might change full layout
    Container* topRoot = parentRoot();
    if (topRoot) topRoot->updateLayout(true);

    native->update(this, KlickKitNative::UM_Visible);

    // children might be visible, but when the parent is not, so are they
    for (auto* n : childrenTree()) {
        native->update(n, KlickKitNative::UM_Visible);
    }
}

bool Node::enabled(bool includeParents) const {
    if (!includeParents || !m_style.enabled) {
        return m_style.enabled;
    }
    // any parent hidden?
    Node* parent = m_parent;
    while (parent != nullptr) {
        if (!parent->m_style.enabled) {
            return false;
        }
        parent = parent->m_parent;
    }
    return true;
}

void Node::setEnabled(bool enable) {
    m_style.enabled = enable;
    native->update(this, KlickKitNative::UM_Enabled);

    // children might be enabled, but when the parent is not, so are they
    for (auto* n : childrenTree()) {
        native->update(n, KlickKitNative::UM_Enabled);
    }
}

std::string Node::type() const {
    // KK_NEW_NODE_SEE_HERE
    const Node* wnd = this;
    if (wnd == nullptr) { // desktop
        return "null";
    } else if (wnd->is<Dialog>()) { // dialog main window
        return "Dialog";
    } else if (wnd->is<Group>()) { // group box
        return "Group";
    } else if (wnd->is<Label>()) { // text label (multiline)
        return "Label";
    } else if (wnd->is<Separator>()) {
        return "Separator";
    } else if (wnd->is<OpenGLView>()) {
        return "OpenGLView";
    } else if (wnd->is<NativeView>()) {
        return "NativeView";
    } else if (wnd->is<CheckBox>()) {
        return "CheckBox";
    } else if (wnd->is<ScrollView>()) {
        return "ScrollView";
    } else if (wnd->is<TreeView>()) {
        return "TreeView";
    } else if (wnd->is<TabControl>()) {
        return "TabControl";
    } else if (wnd->is<ComboBox>()) {
        return "ComboBox";
    } else if (wnd->is<ImageBox>()) { // image box
        return "ImageBox";
    } else if (wnd->is<Text>()) { // text input. Has wnd->multiline
        return "Text";
    } else if (wnd->is<NodeStack>()) { // invisible container. Group etc. inherit from this!
        return "NodeStack";
    } else if (wnd->is<Container>()) { // invisible container. Group etc. inherit from this!
        return "Container";
    } else if (wnd->is<Node>()) { // at least it's a node - even if that does not make any sense.
        return "Node";
    }
    return "???";
}

void Node::dumpTree(int indent) const {
    std::string strIndent;
    for (int i = 0; i < indent; ++i) {
        strIndent += "  ";
    }

    std::cout << strIndent << m_id << " " << type() << ": "

              << "@(" << m_rect.origin.x << "," << m_rect.origin.y << ") "
              << "sz(" << m_rect.size.x << "x" << m_rect.size.y << ") "
              //<< "msz(" << minSize().x << "x" << minSize().y << ") "
              << "ins(" << nativeInsets().left << ",  " << nativeInsets().top << ",  " << nativeInsets().right << ",  " << nativeInsets().bottom << ") "
              << (style().dynamicWidth ? "<> " : "")
              << (style().dynamicHeight ? "^v " : "")

              << "'" << m_text << "'\n";
    auto* container = dynamic_cast<const Container*>(this);
    if (container) {
        std::cout << strIndent << "COLS:" << container->layoutColumnCount() << "\n";
        for (auto& c : container->children()) {
            c->dumpTree(indent + 1);
        }
    }
}

bool Node::createNative() {
    if (!native->createNode(this)) {
        return false;
    }
    doesInit();
    return true;
}

void Node::pushConstrutor() {
    static bool didInit = false;
    if (!didInit) {
        didInit = true;
        if (!InitNativeBackend()) {
            throw std::runtime_error("Failed to init native KlickKit backend");
        }
    }
    allCtorNodes().push_back(this);
    allActiveNodes().push_back(this);
}

void Node::popDestructor() {
    std::erase(allActiveNodes(), this);
    std::erase(allCtorNodes(), this);
}



static void iterateAllChildren(Node* parent, std::vector<Node*>& all) {
    for (auto& c : parent->children()) {
        all.emplace_back(c);
    }
    for (auto& c : parent->children()) {
        iterateAllChildren(c, all);
    }
}

std::vector<Node*> Container::childrenTree() {
    std::vector<Node*> all;

    all.emplace_back(this);
    iterateAllChildren(this, all);

    return all;
}


// client rect, relative to dialog node
Rect Node::rectDialog() const {
    Rect r = m_rect;
    if (m_parent != nullptr && m_parent->m_parent != nullptr) {
        Rect pr = m_parent->rectGlobal();
        r += pr.origin;
    }
    return r;
}

// recursively find the minimum size of this container's child widgets.
// all dynamic size children are ignored.
Vec Node::layoutMinSize(bool withInsets) const {
    // widget
    Vec myMin = size();
    if (m_style.dynamicWidth) {
        myMin.x = m_minSize.x;
    }
    if (m_style.dynamicHeight) {
        myMin.y = m_minSize.y;
    }

    if (!this->is<Container>()) {
        if (withInsets) {
            myMin += this->m_insets.size();
        }
        return myMin;
    }

    // container
    const Container* cnt = this->as<Container>();
    int ncol             = cnt->layoutColumnCount();
    int nrow             = cnt->layoutRowCount();
    if (ncol == 0 || nrow == 0) {
        return myMin;
    }
    std::vector<int> widths(ncol);
    std::vector<int> heights(nrow);
    std::vector<int> insetsw(ncol);
    std::vector<int> insetsh(nrow);

    auto subs = children();
    for (int i = 0; i < int(subs.size()); ++i) {
        const Node* node = subs[i];

        if (!node->visible(true)) {
            continue;
        }

        int col = i % ncol;
        int row = i / ncol;

        Vec insetsSize = node->nativeInsets().size();
        insetsw[col]   = std::max(insetsw[col], insetsSize.x);
        insetsh[row]   = std::max(insetsh[row], insetsSize.y);

        Vec nodeSize = node->layoutMinSize(withInsets);
        widths[col]  = std::max(widths[col], nodeSize.x);
        heights[row] = std::max(heights[row], nodeSize.y);
    }

    myMin = { 0, 0 };
    for (int i : widths) {
        if (i > 0) {
            myMin.x += i;
        }
    }
    for (int i : heights) {
        if (i > 0) {
            myMin.y += i;
        }
    }

    if (withInsets) {
        for (int i : insetsw) {
            if (i > 0) {
                myMin.x += i;
            }
        }
        for (int i : insetsh) {
            if (i > 0) {
                myMin.y += i;
            }
        }
    }

    return myMin;
}

void Container::batchLayout(const std::function<void()>& changes) {
    auto* root = parentRoot();
    ++root->m_layoutBatchDepth;
    try {
        changes();
    } catch (...) {
        if (--root->m_layoutBatchDepth == 0)
            root->m_layoutPending = root->m_nativeLayoutPending = false;
        throw;
    }
    if (--root->m_layoutBatchDepth == 0 && root->m_layoutPending) {
        const bool updateNative = root->m_nativeLayoutPending;
        root->m_layoutPending = root->m_nativeLayoutPending = false;
        root->updateLayout(updateNative);
    }
}

// update rectangles for all children
// might resize itself, if child content is too large
void Container::updateLayout(bool updateNative) {
    if (m_layoutBatchDepth) {
        m_layoutPending = true;
        m_nativeLayoutPending |= updateNative;
        return;
    }
    // Compute the root minimum before placing children. Calling setMinSize()
    // here used to recursively invoke layout and native moves mid-layout.
    if (updateNative && !parent()) {
        m_minSize = layoutMinSize();
        m_rect.size.maxOf(m_minSize);
    }
    std::vector<int> widths; // client size of child widgets
    std::vector<int> heights;
    std::vector<int> minWidths; // minimum client size of dynamic child widgets
    std::vector<int> minHeights;
    std::vector<int> insetsWidths; // maximum inset per grid column. All positive.
    std::vector<int> insetsHeights;
    // get grid layout sizes
    // - positive values are fixed size
    // - negative values representing proportional weights
    layoutGridSizes(&widths, &heights, &minWidths, &minHeights, &insetsWidths, &insetsHeights);

    int ncol = int(widths.size());
    int nrow = int(heights.size());
    if (ncol == 0 || nrow == 0) {
        return;
    }

    // A row/column consisting only of separators is a compact divider,
    // not a full-sized widget row/column. Keep normal gaps elsewhere.
    auto gridSpacing = [&](bool horizontal) {
        const int count = horizontal ? ncol : nrow;
        std::vector<int> gaps(count, m_style.childSpacing);
        std::vector<bool> hasLine(count, false), hasOther(count, false);
        const auto axis = horizontal ? Separator::Axis::Vertical : Separator::Axis::Horizontal;
        auto subs = children();
        for (int i = 0; i < int(subs.size()); ++i) {
            if (!subs[i]->visible(true)) continue;
            const int track = horizontal ? i % ncol : i / ncol;
            const auto* line = subs[i]->as<Separator>();
            if (line && line->axis() == axis) hasLine[track] = true;
            else hasOther[track] = true;
        }
        for (int i = 0; i < count; ++i) {
            if (!hasLine[i] || hasOther[i]) continue;
            if (i > 0) gaps[i - 1] = std::min(gaps[i - 1], 1);
            gaps[i] = std::min(gaps[i], 1);
        }
        return gaps;
    };
    const auto columnGaps = gridSpacing(true);
    const auto rowGaps = gridSpacing(false);

    // == sum up all positive or negative values
    auto sumPosNeg = [](std::vector<int>& v, bool sumPos) -> int {
        int s = 0;
        for (int i : v) {
            if (sumPos && i > 0) {
                s += i;
            }
            if (!sumPos && i < 0) {
                s += i;
            }
        }
        return s;
    }; // ==

    // == calculate dynamic size widgets
    auto calculateDynamicSize = [&](
                                    int freeSpace,
                                    std::vector<int>& clientSizes,
                                    std::vector<int>& minSizes,
                                    std::vector<int>& insets,
                                    const std::vector<int>& gaps) {
        int fixedChildSum = sumPosNeg(clientSizes, true); // sum of all static children
        int dynChildSum   = std::abs(sumPosNeg(clientSizes, false)); // sum of all dynamic weights
        int freeWidth     = std::max(0, freeSpace - fixedChildSum); // space for dynamics

        if (dynChildSum == 0) {
            return;
        }

        // wait! We have insets as well
        int insetsSum = sumPosNeg(insets, true);
        freeWidth -= insetsSum;
        if (freeWidth < 0) {
            freeWidth = 0;
        }

        // and spacing
        int sumSpacing = 0;
        for (std::size_t i = 0; i + 1 < gaps.size(); ++i) sumSpacing += gaps[i];
        if (sumSpacing < 0) {
            sumSpacing = 0;
        }
        freeWidth -= sumSpacing;


        int remainingWidth  = freeWidth;
        int remainingWeight = dynChildSum;

        // Keep converting dynamic children to fixed children
        // until no minimum is violated.
        bool hadToApplyMinSize;

        do {
            hadToApplyMinSize = false;

            for (size_t i = 0; i < clientSizes.size(); ++i) {
                int& w = clientSizes[i];

                if (w >= 0) {
                    continue;
                }

                int weight = std::abs(w);

                int idealWidth = static_cast<int>(
                    (static_cast<long long>(weight) * remainingWidth) / remainingWeight);

                if (idealWidth < minSizes[i]) {
                    // Lock this child to its minimum.
                    w = minSizes[i];

                    remainingWidth  = std::max(0, remainingWidth - minSizes[i]);
                    remainingWeight = std::max(0, remainingWeight - weight);

                    hadToApplyMinSize = true;
                }
            }

        } while (hadToApplyMinSize && remainingWeight > 0);

        // Allocate what's left according to the remaining weights.
        int distributed = 0;

        for (int& w : clientSizes) {
            if (w < 0) {
                int weight = std::abs(w);

                w = static_cast<int>(
                    (static_cast<long long>(weight) * remainingWidth) / remainingWeight);

                distributed += w;
            }
        }
    }; // ==

    // see if we must grow to fit the non-dynamic widgets
    // bool didResize = false;
    // if (m_style.dynamicWidth) {
    //     int staticWidth = sumPosNeg(widths, true) + sumPosNeg(insetsWidths, true);
    //     if (staticWidth > m_rect.size.x) {
    //         m_rect.size.x = staticWidth;
    //         didResize     = true;
    //     }
    // }
    // if (m_style.dynamicHeight) {
    //     int staticHeight = sumPosNeg(heights, true) + sumPosNeg(insetsHeights, true);
    //     if (staticHeight > m_rect.size.y) {
    //         m_rect.size.y = staticHeight;
    //         didResize     = true;
    //     }
    // }



    // find grid dimensions. Negative is dynamic ratio.
    // Then convert negative to positive values.
    calculateDynamicSize(size().x, widths, minWidths, insetsWidths, columnGaps);
    calculateDynamicSize(size().y, heights, minHeights, insetsHeights, rowGaps);

    // calculate grid origins (includes insets)
    Vec contentSize {};
    std::vector<int> orgx(widths.size()), orgy(heights.size());
    int n = 0;
    for (size_t i = 0; i < orgx.size(); ++i) {
        orgx[i] = n;
        n += widths[i] + insetsWidths[i];
        n += columnGaps[i];
    }
    contentSize.x = n;
    n             = 0;
    for (size_t i = 0; i < orgy.size(); ++i) {
        orgy[i] = n;
        n += heights[i] + insetsHeights[i];
        n += rowGaps[i];
    }
    contentSize.y = n;

    // assign positive size and origin to all widgets
    auto subs = children();
    for (int i = 0; i < int(subs.size()); ++i) {
        Node* node = subs[i];

        if (!node->visible(true)) {
            continue;
        }

        int col = i % ncol;
        int row = i / ncol;

        // client rectangle, relative to parent
        Vec newOrigin = Vec(orgx[col] + node->nativeInsets().left, orgy[row] + node->nativeInsets().top);
        Vec newSize   = Vec {
            node->m_style.dynamicWidth ? widths[col] : node->m_rect.size.x,
            node->m_style.dynamicHeight ? heights[row] : node->m_rect.size.y,
        };

        Rect newRect { newOrigin, newSize };

        if (newRect != node->m_rect) {
            // std::cout << "    " << node->id() << " @" << node->rect().origin.x << "," << node->rect().origin.y << "ins: L" << node->m_insets.left << " T" << node->m_insets.top << "\n";
            node->m_rect = newRect;
            // native->update(this, KlickKitNative::UM_Size);
        }
        // recursively change children sizes, when the container resized
        if (node->is<Container>()) {
            node->as<Container>()->updateLayout();
        }
    }

    // TODO: Without this, the groups don't know their size. With it, the dialog jumps when resizing.
    if (parent() != nullptr) {
        if (!m_style.dynamicWidth) m_rect.size.x = contentSize.x;
        if (!m_style.dynamicHeight) m_rect.size.y = contentSize.y;
    }

    // if (didResize) {
    //     Node* root = this->parentRoot();
    //     if (root != nullptr && root != this) {
    //
    //         static int recursionCounter = 0;
    //         if (++recursionCounter > 100) {
    //             throw std::runtime_error("layout engine recursion");
    //         }
    //         root->as<Container>()->updateLayout(updateNative);
    //         --recursionCounter;
    //     }
    // }

    // in case a child changed it's static size or children were added or removed
    if (updateNative) {
        native->update(this, KlickKitNative::UM_Layout);
    }
}

// finds the (minimum) width for each grid column and row.
// the value is negative for dynamic widgets and indicates the weight.
void Container::layoutGridSizes(std::vector<int>* pWidths,
                                std::vector<int>* pHeights,
                                std::vector<int>* pminWidths,
                                std::vector<int>* pminHeights,
                                std::vector<int>* pInsetsWidths,
                                std::vector<int>* pInsetsHeights) const {
    if (pWidths) {
        pWidths->clear();
    }
    if (pHeights) {
        pHeights->clear();
    }
    if (pminWidths) {
        pminWidths->clear();
    }
    if (pminHeights) {
        pminHeights->clear();
    }
    int ncol = layoutColumnCount();
    int nrow = layoutRowCount();
    if (ncol == 0 || nrow == 0) {
        return;
    }
    std::vector<int> widths(ncol);
    std::vector<int> heights(nrow);
    std::vector<int> minwidths(ncol);
    std::vector<int> minheights(nrow);
    std::vector<int> insetsw(ncol);
    std::vector<int> insetsh(nrow);

    auto subs = children();
    for (int i = 0; i < int(subs.size()); ++i) {
        const Node* node = subs[i];

        if (!node->visible(true)) {
            continue;
        }

        int col = i % ncol;
        int row = i / ncol;

        // inset
        Vec insetsSize = node->nativeInsets().size();
        insetsw[col]   = std::max(insetsw[col], insetsSize.x);
        insetsh[row]   = std::max(insetsh[row], insetsSize.y);

        // size
        Vec size = node->size();
        int w    = size.x;
        int h    = size.y;

        if (w == 0 || h == 0) {
            Vec minSz = node->layoutMinSize();
            if (w == 0 && !node->m_style.dynamicWidth) {
                w = minSz.x;
            }
            if (h == 0 && !node->m_style.dynamicHeight) {
                h = minSz.y;
            }
        }





        if (node->m_style.dynamicWidth) {
            w = std::min(-1, -node->m_style.widthWeight);
        }
        if (node->m_style.dynamicHeight) {
            h = std::min(-1, -node->m_style.heightWeight);
        }

        if (widths[col] >= 0 && w > 0) {
            widths[col] = std::max(widths[col], w);
        } else {
            if (widths[col] > 0) {
                widths[col] = -1;
            }
            if (w >= 0) {
                w = -1;
            }
            widths[col] = std::min(widths[col], w);
        }

        if (heights[row] >= 0 && h > 0) {
            heights[row] = std::max(heights[row], h);
        } else {
            if (heights[row] > 0) {
                heights[row] = -1;
            }
            if (h >= 0) {
                h = -1;
            }
            heights[row] = std::min(heights[row], h);
        }


        // minimum size
        Vec minSize;
        if (node->is<Container>()) {
            minSize = node->as<Container>()->layoutMinSize();
        } else {
            minSize = node->minSize();
        }

        if (!node->m_style.dynamicWidth) {
            minSize.x = std::max(minSize.x, size.x);
        }
        if (!node->m_style.dynamicHeight) {
            minSize.y = std::max(minSize.y, size.y);
        }
        minwidths[col]  = std::max(minwidths[col], minSize.x);
        minheights[row] = std::max(minheights[row], minSize.y);
    }

    if (pWidths) {
        *pWidths = std::move(widths);
    }
    if (pHeights) {
        *pHeights = std::move(heights);
    }
    if (pminWidths) {
        *pminWidths = std::move(minwidths);
    }
    if (pminHeights) {
        *pminHeights = std::move(minheights);
    }
    if (pInsetsWidths) {
        *pInsetsWidths = std::move(insetsw);
    }
    if (pInsetsHeights) {
        *pInsetsHeights = std::move(insetsh);
    }
}

void Container::buildNativeTree() {
    auto nodes = childrenTree();
    for (Node* n : nodes) {
        if (!n->createNative())
            throw std::runtime_error("Failed to create native widget: " + n->id());
    }
    for (Node* n : nodes) n->doesNativeTreeReady();
}

void Dialog::show() {
    if (!allCtorNodes().empty()) {
        throw std::runtime_error("Dialog was not built. You might miss a KKEND");
    }
    m_style.visible = true;
    native->showDialog(this, false);
}
Node* Dialog::showModal() {
    if (!allCtorNodes().empty()) {
        throw std::runtime_error("Dialog was not built. You might miss a KKEND");
    }

    m_style.visible = true;
    return native->showDialog(this, true);
}

void Dialog::setDefaultButton(Button* button) {
    if (button && button->parentRoot()!=this) throw std::invalid_argument("Default button belongs to another dialog");
    m_defaultButton=button;
}
void Dialog::setInitialFocus(Node* node) {
    if (node && (node->parentRoot()!=this || node->is<Container>()))
        throw std::invalid_argument("Initial focus must be a widget of this dialog");
    m_initialFocus=node;
}
void Dialog::close() {
    native->closeDialog(this);
}

void Dialog::setPosition(Vec topLeft) {
    if (m_rect.origin == topLeft) {
        return;
    }
    m_rect.origin = topLeft;
    native->update(this, KlickKitNative::UM_Size);
}

void Dialog::setIcon(const Image& img) {
    m_icon = img;
    native->update(this, KlickKitNative::UM_Icon);
}


bool Dialog::createNative() {
    bool ok = Node::createNative();
    if (ok) {
        setIcon(m_icon);
    }
    return ok;
}

void Dialog::buildTree() {
    static bool nativeInit = false;
    if (!nativeInit) {
        nativeInit = true;
        if (!native->init()) {
            throw std::runtime_error("KK: native init() failed");
        }
    }


    // clear previous tree
    for (Node* n : allCtorNodes()) {
        auto* c = dynamic_cast<Container*>(n);
        if (c != nullptr) {
            c->m_children.clear();
        }
    }

    std::vector<Node*> stack;

    for (Node* Node : allCtorNodes()) {
        if (Node == nullptr) {
            continue; // "smart" compiler warning
        }

        // End of current Container?
        if (dynamic_cast<const EndOfScope*>(Node) != nullptr) {
            if (stack.empty()) {
                throw std::runtime_error("KKEND without matching KKBEGIN");
            }

            if (!stack.empty()) {
                stack.pop_back();
            }

            continue;
        }

        // Add every non-root object to its current m_parent.
        if (!stack.empty()) {

            auto* c = dynamic_cast<Container*>(stack.back());
            if (c) {
                c->m_children.push_back(Node);
            } else {
                throw std::runtime_error("Widget can not have children");
            }
        }

        // Containers become the new m_parent.
        if (Node->is<Container>()) {
            stack.push_back(Node);
        }
    }
    if (!stack.empty()) {
        throw std::runtime_error("Missing KKEND");
    }
    allCtorNodes().clear();

    // Snapshot the declared tree so composites can insert their own children
    // without invalidating the traversal. Generated nodes are not scopes.
    for (Node* n : childrenTree()) {
        if (auto* container = n->as<Container>()) container->prepareChildren();
    }
    buildParents();
    this->m_parent = nullptr;

    updateLayout();

    buildNativeTree();
}




void EndOfScope::buildTreeWhenReady() {
    int level = 0;
    for (Node* Node : allCtorNodes()) {
        if (Node == nullptr) {
            continue; // "smart" compiler warning
        }

        auto* c = dynamic_cast<const Container*>(Node);

        if (Node->is<Container>()) {
            ++level;
        } else if (Node->is<EndOfScope>()) {
            --level;
        }
    }
    if (level == 0) {
        if (!this->is<EndOfScope>()) {
            throw std::runtime_error("dialog ends without end of scope?");
        }
        Dialog* dlg = allCtorNodes().front()->as<Dialog>();
        if (dlg == nullptr) {
            throw std::runtime_error("top level is not a dialog?");
        }
        dlg->buildTree();
    }
}


void List::setItems(const std::vector<std::string>& items) {
    bool mustSet = false;
    if (items.size() != m_items.size()) {
        mustSet = true;
    } else {
        for (size_t i = 0; i < items.size(); ++i) {
            if (items[i] != m_items[i]) {
                mustSet = true;
                break;
            }
        }
    }
    if (!mustSet) {
        return;
    }
    m_items = items;
    native->update(this, KlickKitNative::UM_Items);
}

void List::setSelection(int index) {
    if (index < -1) {
        index = -1;
    }
    if (index >= int(m_items.size())) {
        index = int(m_items.size()) - 1;
    }
    m_selection = index;
    native->update(this, KlickKitNative::UM_Selection);
}


void TabControl::setItems(const std::vector<std::string>& items) {
    if (m_items == items) return;
    m_items = items;
    m_selection = clampSelection(m_selection);
    if (nativeWnd) native->update(this, KlickKitNative::UM_Items);
}

void TabControl::setSelection(int index) {
    index = clampSelection(index);
    if (m_selection == index) return;
    m_selection = index;
    if (nativeWnd) native->update(this, KlickKitNative::UM_Selection);
}

Vec TabControl::layoutMinSize(bool withInsets) const {
    // The grid adds this container's own native frame separately.
    Vec minimum = Container::layoutMinSize(withInsets);
    minimum.maxOf(m_minSize);
    return minimum;
}

void ImageBox::setImage(const Image& img) {
    m_image = img;
    // A changed image size needs a real layout pass; a replacement of the
    // same size only needs a bitmap update.
    setSize(img.size());
    native->update(this, KlickKitNative::UM_Image);
}

ImageBox::~ImageBox() {
    m_image.clear();
    native->update(this, KlickKitNative::UM_Image);
}

}; // namespace KK