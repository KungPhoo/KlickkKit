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

void TreeView::setItems(Tree items) {
    // Build and validate the index before touching the current view.
    // Expanded state is retained for existing branch IDs.
    std::unordered_map<std::string, ItemState> states;
    auto visit = [&](auto&& self, const Tree& children, const std::string& parentId) -> void {
        for (const auto& item : children) {
            ItemState state { parentId, !item.children.empty(), false };
            if (state.hasChildren) state.expanded = isExpanded(item.id);
            if (item.id.empty() || !states.emplace(item.id, std::move(state)).second)
                throw std::invalid_argument("TreeView IDs must be nonempty and unique");
            self(self, item.children, item.id);
        }
    };
    visit(visit, items, "");

    m_items = std::move(items);
    m_itemStates = std::move(states);
    if (!m_itemStates.contains(m_selected)) m_selected.clear();
    else expandAncestors(m_selected);
    if (nativeWnd) native->update(this, KlickKitNative::UM_TreeItems);
}

void TreeView::expandAncestors(const std::string& id) {
    auto it = m_itemStates.find(id);
    while (it != m_itemStates.end() && !it->second.parentId.empty()) {
        it = m_itemStates.find(it->second.parentId);
        it->second.expanded = true;
    }
}

void TreeView::setSelected(std::string id) {
    if (!id.empty()) {
        if (!m_itemStates.contains(id)) throw std::invalid_argument("Unknown TreeView item: " + id);
        expandAncestors(id);
    }
    m_selected = std::move(id);
    if (nativeWnd) native->update(this, KlickKitNative::UM_TreeSelection);
}

bool TreeView::isExpanded(const std::string& id) const {
    auto it = m_itemStates.find(id);
    return it != m_itemStates.end() && it->second.expanded;
}

void TreeView::setExpanded(const std::string& id, bool expanded) {
    const auto it = m_itemStates.find(id);
    if (it == m_itemStates.end()) throw std::invalid_argument("Unknown TreeView item: " + id);
    auto& state = it->second;
    if (!state.hasChildren || state.expanded == expanded) return;
    state.expanded = expanded;
    if (!expanded) {
        // If a descendant is selected, move selection to the collapsing item.
        auto selected = m_itemStates.find(m_selected);
        while (selected != m_itemStates.end() && !selected->second.parentId.empty()) {
            if (selected->second.parentId == id) {
                m_selected = it->first;
                break;
            }
            selected = m_itemStates.find(selected->second.parentId);
        }
    }
    if (nativeWnd) native->update(this, KlickKitNative::UM_TreeExpansion);
}

void KlickKitNative::treeSelectionChanged(TreeView* tree, std::string id) {
    if (!id.empty() && !tree->m_itemStates.contains(id)) return;
    if (tree->m_selected == id) return;
    tree->expandAncestors(id);
    tree->m_selected = std::move(id);
    auto callback = tree->onChange;
    if (callback) callback(tree);
}

void KlickKitNative::treeItemExpanded(TreeView* tree, const std::string& id, bool expanded) {
    const auto it = tree->m_itemStates.find(id);
    if (it == tree->m_itemStates.end() || !it->second.hasChildren) return;
    auto& state = it->second;
    if (state.expanded == expanded) return;
    state.expanded = expanded;
    auto callback = tree->onExpand;
    // The string must remain valid if the callback replaces the item list.
    const std::string copy = id;
    if (callback) callback(tree, copy, expanded);
}

void KlickKitNative::treeItemActivated(TreeView* tree, const std::string& id) {
    if (!tree->m_itemStates.contains(id)) return;
    auto callback = tree->onActivate;
    const std::string copy = id;
    if (callback) callback(tree, copy);
}

void KlickKitNative::treeItemDropped(TreeView* tree, const std::string& source, const std::string& target, TreeView::DropPosition position) {
    if (source == target || !tree->m_itemStates.contains(source) || !tree->m_itemStates.contains(target)) return;
    auto callback = tree->onDrop;
    const auto from = source, to = target;
    if (callback) callback(tree, from, to, position);
}
void KlickKitNative::treeModifiedClick(TreeView* tree, const std::string& id, bool ctrl, bool shift) {
    if ((!ctrl && !shift) || !tree->m_itemStates.contains(id)) return;
    auto callback = tree->onModifiedClick;
    const auto copy = id;
    if (callback) callback(tree, copy, ctrl, shift);
}

} // namespace KK
