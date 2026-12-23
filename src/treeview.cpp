#include "klickkit_native.h"

namespace KK {

TreeView::TreeView(std::string id) : Node(std::move(id)) {
    m_rect.size = Tool::klickSize() * Vec { 24, 12 };
    m_minSize = Tool::klickSize() * Vec { 8, 4 };
    m_style.dynamicWidth = true;
    m_style.dynamicHeight = true;
}

TreeView::~TreeView() {
    if (nativeWnd) native->destroyNode(this);
}

bool TreeView::createNative() {
    if (!Node::createNative()) return false;
    native->update(this, KlickKitNative::UM_TreeItems);
    return true;
}

void TreeView::setItems(std::vector<Item> items) {
    std::unordered_map<std::string, std::size_t> indices;
    indices.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        auto& item = items[i];
        if (item.id.empty() || !indices.emplace(item.id, i).second)
            throw std::invalid_argument("TreeView IDs must be nonempty and unique");
        if (item.depth < 0 || (!i && item.depth != 0) ||
            (i && item.depth > items[i - 1].depth &&
             item.depth - items[i - 1].depth > 1))
            throw std::invalid_argument("Invalid TreeView preorder depth");
        item.hasChildren = i + 1 < items.size() && items[i + 1].depth > item.depth;
        if (!item.hasChildren) item.expanded = false;
    }

    m_items = std::move(items);
    m_indices = std::move(indices);
    const auto selection = m_indices.find(m_selected);
    if (selection == m_indices.end()) m_selected.clear();
    else expandAncestors(selection->second);
    if (nativeWnd) native->update(this, KlickKitNative::UM_TreeItems);
}

void TreeView::expandAncestors(std::size_t index) {
    int depth = m_items[index].depth;
    while (index && depth > 0) {
        --index;
        if (m_items[index].depth < depth) {
            depth = m_items[index].depth;
            m_items[index].expanded = true;
        }
    }
}

void TreeView::setSelected(std::string id) {
    if (!id.empty()) {
        auto it = m_indices.find(id);
        if (it == m_indices.end()) throw std::invalid_argument("Unknown TreeView item: " + id);
        expandAncestors(it->second);
    }
    m_selected = std::move(id);
    if (nativeWnd) native->update(this, KlickKitNative::UM_TreeSelection);
}

void TreeView::setExpanded(const std::string& id, bool expanded) {
    const auto it = m_indices.find(id);
    if (it == m_indices.end()) throw std::invalid_argument("Unknown TreeView item: " + id);
    const auto index = it->second;
    auto& item = m_items[index];
    if (!item.hasChildren || item.expanded == expanded) return;
    item.expanded = expanded;
    if (!expanded) {
        const auto selected = m_indices.find(m_selected);
        if (selected != m_indices.end() && selected->second > index) {
            std::size_t after = index + 1;
            while (after < m_items.size() && m_items[after].depth > item.depth) ++after;
            if (selected->second < after) m_selected = item.id;
        }
    }
    if (nativeWnd) native->update(this, KlickKitNative::UM_TreeExpansion);
}

void KlickKitNative::treeSelectionChanged(TreeView* tree, std::string id) {
    if (!id.empty() && !tree->m_indices.contains(id)) return;
    if (tree->m_selected == id) return;
    tree->m_selected = std::move(id);
    auto callback = tree->onChange;
    if (callback) callback(tree);
}

void KlickKitNative::treeItemExpanded(TreeView* tree, const std::string& id, bool expanded) {
    const auto it = tree->m_indices.find(id);
    if (it == tree->m_indices.end()) return;
    auto& item = tree->m_items[it->second];
    if (item.expanded == expanded) return;
    item.expanded = expanded;
    auto callback = tree->onExpand;
    // The string must remain valid if the callback replaces the item list.
    const std::string copy = id;
    if (callback) callback(tree, copy, expanded);
}

void KlickKitNative::treeItemActivated(TreeView* tree, const std::string& id) {
    if (!tree->m_indices.contains(id)) return;
    auto callback = tree->onActivate;
    const std::string copy = id;
    if (callback) callback(tree, copy);
}

} // namespace KK
