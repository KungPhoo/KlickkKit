#include "klickkit_extra.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace KK {

Splitter::Splitter(std::string id, Axis axis)
    : Container(std::move(id)), m_axis(axis) {
    m_columnCount = (axis == Axis::Horizontal) ? 3 : 1;
    first.setGrow(true, true);
    second.setGrow(true, true);
    grip.setGrow(axis == Axis::Vertical, axis == Axis::Horizontal);
    grip.setSize(axis == Axis::Horizontal ? Vec { 6, 8 } : Vec { 8, 6 });
    grip.cursor = axis == Axis::Horizontal ? NativeView::Cursor::ResizeHorizontal
                                           : NativeView::Cursor::ResizeVertical;
    grip.onMouseInput = [this](Node* node, MouseInput* input) {
        onGripInput(node, input);
    };
    setFraction(0.5);
}

void Splitter::setFraction(double fraction) {
    m_fraction = std::clamp(fraction, 0.05, 0.95);
    const int firstWeight = std::max(1, int(std::round(m_fraction * 1000)));
    const int secondWeight = 1000 - firstWeight;
    auto firstStyle = first.style();
    auto secondStyle = second.style();
    if (m_axis == Axis::Horizontal) {
        firstStyle.widthWeight = firstWeight;
        secondStyle.widthWeight = secondWeight;
    } else {
        firstStyle.heightWeight = firstWeight;
        secondStyle.heightWeight = secondWeight;
    }
    batchLayout([&] {
        first.setStyle(firstStyle);
        second.setStyle(secondStyle);
    });
}

void Splitter::onGripInput(Node*, MouseInput* mouse) {
    using Action = MouseInput::Action;
    if (mouse->action == Action::Cancel ||
        (mouse->action == Action::Release && mouse->button == 1)) {
        if (m_dragging) {
            m_dragging = false;
            grip.releaseMouse();
            mouse->handled = true;
        }
    } else if (!m_dragging &&
               (mouse->action == Action::Press || mouse->action == Action::DoubleClick) &&
               mouse->button == 1) {
        m_dragging = true;
        m_dragOrigin = mouse->screenPosition;
        m_fractionAtDrag = m_fraction;
        grip.captureMouse();
        mouse->handled = true;
    } else if (m_dragging && mouse->action == Action::Move) {
        const int distance = (m_axis == Axis::Horizontal)
            ? mouse->screenPosition.x - m_dragOrigin.x
            : mouse->screenPosition.y - m_dragOrigin.y;
        const int available = (m_axis == Axis::Horizontal)
            ? std::max(1, first.size().x + second.size().x)
            : std::max(1, first.size().y + second.size().y);
        setFraction(m_fractionAtDrag + double(distance) / available);
        mouse->handled = true;
    }
}

namespace {
struct ToolbarFlyout : Bubble {
    NodeStack content { "content" };
    EndOfScope contentEnd;
    EndOfScope end;
    ToolbarFlyout() : Bubble("toolbar_flyout", "") { }
};

int actionWidth(const std::string& text) {
    return std::clamp(int(text.size()) * Tool::klickSize().x + 24, 64, 200);
}

// Widths are client sizes except where explicitly named outerWidth.
// Budget the same group frame, button borders and trailing grid spacing as
// the ribbon layout. Reserve enough space for the retained group caption.
constexpr int buttonInsets = 8;
int groupInsets() { return 2 * Tool::klickSize().x; }
int groupSpacing() { return NodeStyle{}.childSpacing; }
int captionWidth(const std::string& title) {
    return int(title.size()) * Tool::klickSize().x + 16;
}
int ellipsisWidth(const std::string& title) {
    return std::max(32, captionWidth(title) - groupInsets() - buttonInsets - groupSpacing());
}
int foldedOuterWidth(const std::string& title) {
    return ellipsisWidth(title) + buttonInsets + groupSpacing() + groupInsets();
}
struct GroupWidths {
    std::vector<int> actions;
    int expandedOuterWidth = 0;
    int foldedOuterWidth = 0;
};
GroupWidths measureGroup(const TabbedToolbar::Group& group) {
    GroupWidths result;
    result.expandedOuterWidth = groupInsets();
    for (const auto& action : group.actions) {
        result.actions.push_back(actionWidth(action.label) + (action.icon.width() > 0 ? 20 : 0));
        result.expandedOuterWidth += result.actions.back() + buttonInsets + groupSpacing();
    }
    // A long title must remain readable even when its lone action is short.
    const int extra = std::max(0, captionWidth(group.title) - result.expandedOuterWidth);
    result.expandedOuterWidth += extra;
    if (!result.actions.empty()) result.actions.front() += extra;
    result.foldedOuterWidth = foldedOuterWidth(group.title);
    return result;
}
}

TabbedToolbar::TabbedToolbar(std::string id) : Container(std::move(id)) {
    m_columnCount = 1;
    ribbon.setLayoutGrid(9999);
    tabs.setGrow(true, false);
    ribbon.setGrow(true, true);
    tabs.setSize(Vec {400, std::max(30, Tool::klickSize().y * 2)});
    m_rect.size = Vec {400, toolbarHeight()};
    m_style.dynamicHeight = false;
    tabs.onChange = [this](List* selector) {
        if (selector->selection() >= 0) selectTab(std::size_t(selector->selection()));
    };
    onResize = [this](Node*) { reflow(); };
}

int TabbedToolbar::toolbarHeight() const {
    // A native tab strip plus a framed command row, at a constant height
    // even if every group is collapsed or the active tab is empty.
    const Vec font = Tool::klickSize();
    return tabs.size().y + tabs.nativeInsets().size().y
        + 30 + 8 + font.y + 1 + font.x + 2 * style().childSpacing
        + 2 * ribbon.style().childSpacing
        + separator.size().y + separator.nativeInsets().size().y
        + style().childSpacing;
}

void TabbedToolbar::setTabs(std::vector<Tab> tabsValue) {
    ++m_generation;
    m_tabs = std::move(tabsValue);
    for (auto& tab : m_tabs)
        for (auto& group : tab.groups)
            for (auto& action : group.actions)
                if (!action.checkable) action.checked = false;
    m_activeTab = 0;
    m_planValid = false;
    rebuildTabs();
    reflow();
}

void TabbedToolbar::selectTab(std::size_t tab) {
    if (tab >= m_tabs.size()) return;
    m_activeTab = tab;
    if (tabs.selection() != int(tab)) tabs.setSelection(int(tab));
    reflow();
}

void TabbedToolbar::doesNativeTreeReady() {
    m_ready = true;
    rebuildTabs();
    reflow();
}

void TabbedToolbar::rebuildTabs() {
    std::vector<std::string> labels;
    for (const auto& tab : m_tabs) labels.push_back(tab.title);
    tabs.setItems(labels);
    tabs.setSelection(m_tabs.empty() ? -1 : int(m_activeTab));
}

const TabbedToolbar::Action& TabbedToolbar::action(std::size_t tab, std::size_t group, std::size_t index) const {
    return m_tabs.at(tab).groups.at(group).actions.at(index);
}

void TabbedToolbar::setActionEnabled(std::size_t tab, std::size_t group, std::size_t index, bool enabled) {
    m_tabs.at(tab).groups.at(group).actions.at(index).enabled = enabled;
    if (tab == m_renderedTab && group < m_actionButtons.size() && index < m_actionButtons[group].size())
        if (auto* button = m_actionButtons[group][index]) button->setEnabled(enabled);
}
void TabbedToolbar::setActionChecked(std::size_t tab, std::size_t group, std::size_t index, bool checked) {
    auto& value = m_tabs.at(tab).groups.at(group).actions.at(index);
    value.checked = value.checkable && checked;
    if (tab == m_renderedTab && group < m_actionButtons.size() && index < m_actionButtons[group].size())
        if (auto* button = m_actionButtons[group][index]) button->setChecked(value.checked);
}
void TabbedToolbar::invokeAction(std::size_t tab, std::size_t group, std::size_t index, std::size_t generation) {
    if (generation != m_generation) return;
    auto& value = m_tabs.at(tab).groups.at(group).actions.at(index);
    if (!value.enabled) return;
    auto callback = value.onClick;
    if (value.checkable) setActionChecked(tab, group, index, !value.checked);
    if (callback) callback();
}

void TabbedToolbar::applyAction(Button* button, const Action& value) {
    button->setIcon(value.icon);
    button->setTooltip(value.tooltip);
    button->setEnabled(value.enabled);
    button->setCheckable(value.checkable);
    button->setChecked(value.checked);
}
TabbedToolbar::Group TabbedToolbar::flyoutGroup(std::size_t tab, std::size_t group) {
    auto result = m_tabs.at(tab).groups.at(group);
    for (std::size_t i = 0; i < result.actions.size(); ++i)
        result.actions[i].onClick = [this, tab, group, i, generation = m_generation] {
            invokeAction(tab, group, i, generation);
        };
    return result;
}
TabbedToolbar::Group TabbedToolbar::allFlyoutGroups(std::size_t tab) {
    Group result {"More", {}};
    for (std::size_t i = 0; i < m_tabs.at(tab).groups.size(); ++i) {
        auto group = flyoutGroup(tab, i);
        for (auto& value : group.actions) {
            value.label = group.title + ": " + value.label;
            result.actions.push_back(std::move(value));
        }
    }
    return result;
}

void TabbedToolbar::showFlyout(const Group& group, Node* anchor) {
    // Defer the action until the flyout has closed and been destroyed. An
    // action may open another modal dialog or rebuild this toolbar.
    std::function<void()> selectedAction;
    {
        ToolbarFlyout popup;
        popup.setLayoutGrid(1);
        popup.content.setLayoutGrid(1);
        int maxWidth = 160;
        for (const auto& action : group.actions) {
            maxWidth = std::max(maxWidth, actionWidth(action.label) + 12 + (action.icon.width() > 0 ? 20 : 0));
            auto* button = popup.content.pushNode<Button>("action", action.label);
            button->setGrow(true, false);
            applyAction(button, action);
            button->onClick = [&popup, &selectedAction, onClick = action.onClick](Node*) {
                selectedAction = onClick;
                popup.close();
            };
        }
        auto origin = anchor->rectGlobal();
        popup.setPosition(Vec { origin.left(), origin.bottom() + 2 });
        popup.setSize(Vec { maxWidth, std::max(32, int(group.actions.size()) * 30 + 16) });
        popup.showModal();
    }
    if (selectedAction) selectedAction();
}

Vec TabbedToolbar::layoutMinSize(bool withInsets) const {
    const Vec minimum {std::max(tabs.layoutMinSize(false).x, foldedOuterWidth("More") + ribbon.style().childSpacing),
                       toolbarHeight()};
    return withInsets ? minimum + nativeInsets().size() : minimum;
}

void TabbedToolbar::updateLayout(bool updateNative) {
    // Container normally sizes a fixed-height container to its children.
    // Keep the ribbon height stable when switching tabs or folding groups.
    m_rect.size.y = toolbarHeight();
    Container::updateLayout(false);
    m_rect.size.y = toolbarHeight();
    if (updateNative && parent()) parentRoot()->updateLayout(true);
}

void TabbedToolbar::reflow() {
    if (!m_ready || m_rebuilding || !ribbon.nativeWnd) return;
    const bool hasTab = m_activeTab < m_tabs.size();
    const std::vector<Group> noGroups;
    const auto& groups = hasTab ? m_tabs[m_activeTab].groups : noGroups;
    const int available = std::max(0, size().x);
    const int spacing = ribbon.style().childSpacing;
    std::vector<GroupWidths> widths;
    int total = 0;
    for (const auto& group : groups) {
        widths.push_back(measureGroup(group));
        total += widths.back().expandedOuterWidth + spacing;
    }
    std::vector<bool> collapsed(groups.size(), false);
    // Collapse from the right, but do not replace a small group with a
    // larger flyout group. The caption and its frame take space too.
    for (std::size_t i = groups.size(); i > 0 && total > available; --i) {
        const auto at = i - 1;
        const int saving = widths[at].expandedOuterWidth - widths[at].foldedOuterWidth;
        if (saving <= 0) continue;
        total -= saving;
        collapsed[at] = true;
    }
    const bool overflow = total > available && !groups.empty();
    // In particular, keep the same HWNDs throughout ordinary resize drags.
    if (m_planValid && m_renderedTab == m_activeTab &&
        m_renderedOverflow == overflow && (overflow || m_renderedCollapsed == collapsed)) return;

    m_rebuilding = true;
    struct Reset { bool& value; ~Reset(){ value = false; } } reset {m_rebuilding};
    m_planValid = false;

    batchLayout([&] {
        m_actionButtons.clear();
        while (!ribbon.children().empty()) ribbon.popNode();
        m_actionButtons.resize(groups.size());

        auto createGroup = [&](const std::string& id, const std::string& title) {
            auto* row = ribbon.pushNode<KK::Group>(id, title);
            row->setLayoutGrid(9999);
            row->setGrow(false, false);
            return row;
        };
        // Size the group using actual backend insets after its children exist.
        // Fixed-size Group normally computes this same size during layout.
        auto sizeGroup = [&](KK::Group* row) {
            Vec content {0, 0};
            for (auto* child : row->children()) {
                const Vec outer = child->size() + child->nativeInsets().size();
                content.x += outer.x + row->style().childSpacing;
                content.y = std::max(content.y, outer.y + row->style().childSpacing);
            }
            content.x = std::max(content.x, captionWidth(row->text()) - row->nativeInsets().size().x);
            content.y = std::max(content.y, 30 + 8 + groupSpacing());
            row->setSize(content);
        };
        auto createFlyout = [&](const std::string& id, const std::string& title,
                                std::function<Group()> makeGroup) {
            auto* row = createGroup(id, title);
            auto* button = row->pushNode<Button>("flyout", "...");
            button->setSize(Vec {ellipsisWidth(title), 30});
            button->setTooltip(title + " commands");
            button->onClick = [this, makeGroup = std::move(makeGroup)](Node* anchor) {
                showFlyout(makeGroup(), anchor);
            };
            sizeGroup(row);
        };

        if (overflow) {
            createFlyout("all_groups", "More", [this, tab = m_activeTab] { return allFlyoutGroups(tab); });
        } else {
            for (std::size_t i = 0; i < groups.size(); ++i) {
                const auto& g = groups[i];
                const auto id = "group_" + std::to_string(i);
                if (collapsed[i]) {
                    createFlyout(id, g.title, [this, tab = m_activeTab, i] { return flyoutGroup(tab, i); });
                } else {
                    auto* row = createGroup(id, g.title);
                    for (std::size_t j = 0; j < g.actions.size(); ++j) {
                        const auto& value = g.actions[j];
                        auto* button = row->pushNode<Button>("action_" + std::to_string(j), value.label);
                        button->setSize(Vec {widths[i].actions[j], 30});
                        applyAction(button, value);
                        m_actionButtons[i].push_back(button);
                        button->onClick = [this, tab = m_activeTab, i, j, generation = m_generation](Node*) {
                            invokeAction(tab, i, j, generation);
                        };
                    }
                    sizeGroup(row);
                }
            }
        }
        m_renderedTab = m_activeTab;
        m_renderedCollapsed = collapsed;
        m_renderedOverflow = overflow;
        m_planValid = true;
    });
}

namespace {
KlickKitNative& pickerBackend() {
    if (!native && !InitNativeBackend()) throw std::runtime_error("Failed to initialize native backend");
    return *native;
}
}
std::optional<std::string> FileDialog::showModal(Node* owner) const {
    return pickerBackend().chooseFile(*this, owner);
}
std::optional<std::string> FolderDialog::showModal(Node* owner) const {
    return pickerBackend().chooseFolder(*this, owner);
}
std::optional<uint32_t> ColorDialog::showModal(Node* owner) const {
    return pickerBackend().chooseColor(*this, owner);
}

} // namespace KK
