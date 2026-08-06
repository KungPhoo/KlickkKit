#include "klickkit.h"
#include "klickkit_native.h"
#include <algorithm>



namespace KK {

KlickKitNative* native = nullptr;


Settings& settings() {
    static Settings s;
    return s;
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
    native->update(this, KlickKitNative::UM_Size);

    // change full layout
    Container* topRoot = parentRoot()->as<Container>();
    topRoot->updateLayout();
    native->update(topRoot, KlickKitNative::UM_Layout);
}



// text
void Node::setText(const std::string& text) {
    if (text == m_text) {
        return;
    }
    m_text = text;
    native->update(this, KlickKitNative::UM_Text);
}

void Node::setStyle(NodeStyle& style) {
    if (style.visible != m_style.visible) {
        setVisible(style.visible);
    }
    if (style.enabled != m_style.enabled) {
        setVisible(style.enabled);
    }

    auto old = m_style;
    m_style  = style;
    if (style.layoutChanged(old)) {
        Container* topRoot = parentRoot()->as<Container>();
        topRoot->updateLayout();
        native->update(topRoot, KlickKitNative::UM_Layout);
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
    Container* topRoot = parentRoot()->as<Container>();
    topRoot->updateLayout();
    native->update(topRoot, KlickKitNative::UM_Layout);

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
    const Node* wnd = this;
    if (wnd == nullptr) { // desktop
        return "null";
    } else if (wnd->is<Dialog>()) { // dialog main window
        return "Dialog";
    } else if (wnd->is<Group>()) { // group box
        return "Group";
    } else if (wnd->is<Label>()) { // text label (multiline)
        return "Label";
    } else if (wnd->is<Text>()) { // text input. Has wnd->multiline
        return "Text";
    } else if (wnd->is<Container>()) { // invisible container. Group etc. inherit from this!
        return "Container";
    } else if (wnd->is<Node>()) { // at least it's a node - even if that does not make any sense.
        return "Node";
    }
    return "???";
}

void Node::dumpTree(int indent) const {
    for (int i = 0; i < indent; ++i) {
        std::cout << "  ";
    }

    std::cout << m_id << "(" << type() << " " << m_rect.size.x << "x" << m_rect.size.y << ") '" << m_text << "'\n";
    auto* container = dynamic_cast<const Container*>(this);
    if (container) {
        for (auto& c : container->children()) {
            c->dumpTree(indent + 1);
        }
    }
}

void Node::pushConstrutor() {
    allCtorNodes().push_back(this);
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

// recursively find the minimum size of this container's child widgets.
// all dynamic size children are ignored.
Vec Container::layoutMinSize(bool withInsets) const {
    int ncol = layoutColumnCount();
    int nrow = layoutRowCount();
    if (ncol == 0 || nrow == 0) {
        Vec sz = size();
        if (m_style.dynamicWidth) {
            sz.x = 0;
        }
        if (m_style.dynamicHeight) {
            sz.y = 0;
        }
        return sz;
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

        Vec nodeSize = node->size();
        if (node->is<Container>()) {
            nodeSize = node->as<Container>()->layoutMinSize(withInsets);
        }
        int w        = nodeSize.x;
        int h        = nodeSize.y;
        widths[col]  = std::max(widths[col], w);
        heights[row] = std::max(heights[row], h);
    }

    Vec size {};
    for (int i : widths) {
        if (i > 0) {
            size.x += i;
        }
    }
    for (int i : heights) {
        if (i > 0) {
            size.y += i;
        }
    }

    if (withInsets) {
        for (int i : insetsw) {
            if (i > 0) {
                size.x += i;
            }
        }
        for (int i : insetsh) {
            if (i > 0) {
                size.y += i;
            }
        }
    }

    return size;
}

// update rectangles for all children
void Container::updateLayout() {
    std::vector<int> widths; // client size of child widgets
    std::vector<int> heights;
    std::vector<int> insetsWidths; // maximum inset per grid column. All positive.
    std::vector<int> insetsHeights;
    // get grid layout sizes
    // - positive values are fixed size
    // - negative values representing proportional weights
    layoutGridSizes(&widths, &heights, &insetsWidths, &insetsHeights);

    int ncol = int(widths.size());
    int nrow = int(heights.size());
    if (ncol == 0 || nrow == 0) {
        return;
    }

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
    };

    // == calculate dynamic size widgets
    auto calculateDynamicSize = [&](int freeSpace, std::vector<int>& clientSizes, std::vector<int>& insets) {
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

        for (int& w : clientSizes) {
            if (w < 0) {
                w = std::abs(w * freeWidth) / dynChildSum;
            }
        }
    };

    // find grid dimensions. Negative is dynamic ratio.
    // Then convert negative to positive values.
    calculateDynamicSize(size().x, widths, insetsWidths);
    calculateDynamicSize(size().y, heights, insetsHeights);

    // calculate grid origins (includes insets)
    std::vector<int> orgx(widths.size()), orgy(heights.size());
    int n = 0;
    for (size_t i = 0; i < orgx.size(); ++i) {
        orgx[i] = n;
        n += widths[i] + insetsWidths[i];
        n += m_style.childSpacing;
    }
    n = 0;
    for (size_t i = 0; i < orgy.size(); ++i) {
        orgy[i] = n;
        n += heights[i] + insetsHeights[i];
        n += m_style.childSpacing;
    }


    // std::cout << "Update " << this->id() << "\n";
    // std::cout << "    widths: ";
    // for (size_t i = 0; i < widths.size(); ++i) {
    //     std::cout << widths[i] << ",";
    // }
    // std::cout << "\n";
    // std::cout << "    heights: ";
    // for (size_t i = 0; i < heights.size(); ++i) {
    //     std::cout << heights[i] << ",";
    // }
    // std::cout << "\n";
    // std::cout << "\n";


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
        Vec newSize { widths[col], heights[row] };

        Rect newRect { newOrigin, newSize };

        if (newRect != node->m_rect) {
            std::cout << "    " << node->id() << " @" << node->rect().origin.x << "," << node->rect().origin.y << "ins: L" << node->m_insets.left << " T" << node->m_insets.top << "\n";
            // node->setSize(newSize); // reflect client size to native widget
            node->m_rect = newRect;
            // native->update(this, KlickKitNative::UM_Size);
        }
        // recursively change children sizes, when the container resized
        if (node->is<Container>()) {
            node->as<Container>()->updateLayout();
        }
    }

    if (this->is<Dialog>()) {
        std::cout << "======================\n";
    }
    std::cout << id() << " @" << rect().origin.x << "," << rect().origin.y << "ins: L" << m_insets.left << " T" << m_insets.top << "\n";
}

// returns the minimum width for each grid column and row.
// the value is negative for dynamic widgets and indicates the weights.
void Container::layoutGridSizes(std::vector<int>* pWidths,
                                std::vector<int>* pHeights,
                                std::vector<int>* pInsetsWidths,
                                std::vector<int>* pInsetsHeights) const {
    if (pWidths) {
        pWidths->clear();
    }
    if (pHeights) {
        pHeights->clear();
    }
    int ncol = layoutColumnCount();
    int nrow = layoutRowCount();
    if (ncol == 0 || nrow == 0) {
        return;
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

        int w = node->size().x;
        int h = node->size().y;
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
    }

    if (pWidths) {
        *pWidths = std::move(widths);
    }
    if (pHeights) {
        *pHeights = std::move(heights);
    }
    if (pInsetsWidths) {
        *pInsetsWidths = std::move(insetsw);
    }
    if (pInsetsHeights) {
        *pInsetsHeights = std::move(insetsh);
    }
}

int Dialog::show() {
    onInitDialog();

    native->showDialog(this);
    return 0;
}

void Dialog::buildTree() {
    static bool nativeInit = false;
    if (!nativeInit) {
        nativeInit = true;
        if (!native->onInit()) {
            throw std::exception("KK: native onInit failed");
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

    buildParents();
    this->m_parent = nullptr;

    updateLayout();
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
            throw std::exception("dialog ends without end of scope?");
        }
        Dialog* dlg = allCtorNodes().front()->as<Dialog>();
        if (dlg == nullptr) {
            throw std::exception("top level is not a dialog?");
        }
        dlg->buildTree();
    }
}


}; // namespace KK