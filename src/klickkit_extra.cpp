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
    const bool down = (mouse->buttonBits & 1) != 0;
    if (!m_dragging && down) {
        m_dragging = true;
        m_dragOrigin = mouse->screenPosition;
        m_fractionAtDrag = m_fraction;
        grip.captureMouse();
    } else if (m_dragging && !down) {
        m_dragging = false;
        grip.releaseMouse();
    } else if (m_dragging) {
        const int distance = (m_axis == Axis::Horizontal)
            ? mouse->screenPosition.x - m_dragOrigin.x
            : mouse->screenPosition.y - m_dragOrigin.y;
        const int available = (m_axis == Axis::Horizontal)
            ? std::max(1, first.size().x + second.size().x)
            : std::max(1, first.size().y + second.size().y);
        setFraction(m_fractionAtDrag + double(distance) / available);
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
        + 2 * ribbon.style().childSpacing;
}

void TabbedToolbar::setTabs(std::vector<Tab> tabsValue) {
    m_tabs = std::move(tabsValue);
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
            maxWidth = std::max(maxWidth, actionWidth(action.label) + 12);
            auto* button = popup.content.pushNode<Button>("action", action.label);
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
    const Vec minimum {std::max(tabs.layoutMinSize(false).x, actionWidth("More ...") + 16),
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
    const int groupInsets = 2 * Tool::klickSize().x;
    const int spacing = ribbon.style().childSpacing;
    std::vector<int> natural, folded;
    for (const auto& g : groups) {
        // Account for command button native borders, group frame and grid gaps.
        int width = groupInsets + spacing;
        for (const auto& action : g.actions)
            width += actionWidth(action.label) + 8 + spacing;
        natural.push_back(std::max(width, actionWidth(g.title) + groupInsets + spacing));
        folded.push_back(actionWidth(g.title + " ...") + 8 + spacing);
    }
    std::vector<bool> collapsed(groups.size(), false);
    int total = 0;
    for (int w : natural) total += w;
    // Collapse from the right, but do not replace a small group with a
    // larger flyout button.
    for (std::size_t i = groups.size(); i > 0 && total > available; --i) {
        auto at = i - 1;
        if (natural[at] <= folded[at]) continue;
        total -= natural[at] - folded[at];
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
        while (!ribbon.children().empty()) ribbon.popNode();
        if (overflow) {
            Group all {"More", {}};
            for (const auto& group : groups)
                for (const auto& action : group.actions)
                    all.actions.push_back(Action {group.title + ": " + action.label, action.onClick});
            auto* button = ribbon.pushNode<Button>("all_groups", "More ...");
            button->setSize(Vec {actionWidth("More ..."), 32});
            button->onClick = [this, all = std::move(all)](Node* anchor) {
                showFlyout(all, anchor);
            };
        } else {
            for (std::size_t i = 0; i < groups.size(); ++i) {
                const auto& g = groups[i];
                if (collapsed[i]) {
                    auto* button = ribbon.pushNode<Button>("flyout_" + std::to_string(i), g.title + " ...");
                    button->setSize(Vec {actionWidth(g.title + " ..."), 32});
                    button->onClick = [this, i](Node* anchor) {
                        showFlyout(m_tabs[m_activeTab].groups[i], anchor);
                    };
                } else {
                    auto* row = ribbon.pushNode<KK::Group>("group_" + std::to_string(i), g.title);
                    row->setLayoutGrid(9999);
                    row->setGrow(false, false);
                    for (std::size_t j = 0; j < g.actions.size(); ++j) {
                        const auto& action = g.actions[j];
                        auto* button = row->pushNode<Button>("action_" + std::to_string(j), action.label);
                        button->setSize(Vec {actionWidth(action.label), 30});
                        button->onClick = [callback = action.onClick](Node*) {
                            if (callback) callback();
                        };
                    }
                }
            }
        }
        m_renderedTab = m_activeTab;
        m_renderedCollapsed = collapsed;
        m_renderedOverflow = overflow;
        m_planValid = true;
    });
}

} // namespace KK
