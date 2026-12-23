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
    first.setStyle(firstStyle);
    second.setStyle(secondStyle);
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
    tabs.setLayoutGrid(9999);
    ribbon.setLayoutGrid(9999);
    tabs.setGrow(true, false);
    ribbon.setGrow(true, false);
    tabs.setSize(Vec { 400, 30 });
    ribbon.setSize(Vec { 400, 52 });
    onResize = [this](Node*) { reflow(); };
}

void TabbedToolbar::setTabs(std::vector<Tab> tabsValue) {
    m_tabs = std::move(tabsValue);
    m_activeTab = 0;
    if (m_ready) {
        m_rebuilding = true;
        try { rebuildTabs(); } catch (...) { m_rebuilding = false; throw; }
        m_rebuilding = false;
        reflow();
    }
}

void TabbedToolbar::selectTab(std::size_t tab) {
    if (tab >= m_tabs.size()) return;
    m_activeTab = tab;
    reflow();
}

void TabbedToolbar::doesNativeTreeReady() {
    m_ready = true;
    m_rebuilding = true;
    try { rebuildTabs(); } catch (...) { m_rebuilding = false; throw; }
    m_rebuilding = false;
    reflow();
}

void TabbedToolbar::rebuildTabs() {
    if (!m_ready || !tabs.nativeWnd) return;
    while (!tabs.children().empty()) tabs.popNode();
    for (std::size_t i = 0; i < m_tabs.size(); ++i) {
        auto* button = tabs.pushNode<Button>("tab_" + std::to_string(i), m_tabs[i].title);
        button->setSize(Vec { actionWidth(m_tabs[i].title), 28 });
        button->onClick = [this, i](Node*) { selectTab(i); };
    }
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
    // Expanded groups must not prevent the window from shrinking far enough
    // to collapse them. Only the tab strip and one overflow button must fit.
    auto minimum = Container::layoutMinSize(withInsets);
    minimum.x = std::max(tabs.layoutMinSize(withInsets).x, actionWidth("More ...") + 12);
    return minimum;
}

void TabbedToolbar::reflow() {
    if (!m_ready || m_rebuilding || !ribbon.nativeWnd) return;
    m_rebuilding = true;
    struct Reset { bool& value; ~Reset(){ value = false; } } reset { m_rebuilding };
    while (!ribbon.children().empty()) ribbon.popNode();
    if (m_activeTab >= m_tabs.size()) return;

    const auto& groups = m_tabs[m_activeTab].groups;
    // The ribbon itself may temporarily be wider than its viewport because
    // its current children are fixed-sized. Use the actual toolbar width.
    const int available = std::max(0, size().x);
    std::vector<int> natural, folded;
    for (const auto& g : groups) {
        int width = 24;
        for (const auto& action : g.actions) width += actionWidth(action.label) + 4;
        natural.push_back(std::max(width, actionWidth(g.title)));
        folded.push_back(actionWidth(g.title + " ..."));
    }
    std::vector<bool> collapsed(groups.size(), false);
    int total = 0;
    for (int w : natural) total += w;
    // Collapse from the right until all groups fit (or every group is folded).
    for (std::size_t i = groups.size(); i > 0 && total > available; --i) {
        auto at = i - 1;
        total -= natural[at] - folded[at];
        collapsed[at] = true;
    }

    if (total > available && !groups.empty()) {
        Group all { "More", {} };
        for (const auto& group : groups) {
            for (const auto& action : group.actions)
                all.actions.push_back(Action { group.title + ": " + action.label, action.onClick });
        }
        auto* button = ribbon.pushNode<Button>("all_groups", "More ...");
        button->setSize(Vec { actionWidth("More ..."), 32 });
        button->onClick = [this, all = std::move(all)](Node* anchor) {
            showFlyout(all, anchor);
        };
        return;
    }

    for (std::size_t i = 0; i < groups.size(); ++i) {
        const auto& g = groups[i];
        if (collapsed[i]) {
            auto* button = ribbon.pushNode<Button>("flyout_" + std::to_string(i), g.title + " ...");
            button->setSize(Vec { folded[i], 32 });
            button->onClick = [this, i](Node* anchor) {
                showFlyout(m_tabs[m_activeTab].groups[i], anchor);
            };
        } else {
            auto* row = ribbon.pushNode<NodeStack>("group_" + std::to_string(i));
            row->setLayoutGrid(9999);
            row->setGrow(false, false);
            row->setSize(Vec { natural[i], 36 });
            for (std::size_t j = 0; j < g.actions.size(); ++j) {
                const auto& action = g.actions[j];
                auto* button = row->pushNode<Button>("action_" + std::to_string(j), action.label);
                button->setSize(Vec { actionWidth(action.label), 30 });
                button->onClick = [callback = action.onClick](Node*) {
                    if (callback) callback();
                };
            }
        }
    }
}

} // namespace KK
