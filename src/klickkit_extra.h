#pragma once

#include "klickkit.h"
#include <functional>
#include <string>
#include <vector>

namespace KK {

// A splitter is a three-cell grid. The two NodeStacks can be populated
// with pushNode<T>() after the dialog is created.
struct Splitter : Container {
    enum class Axis { Horizontal, Vertical };

    NodeStack first { "first" };
    EndOfScope firstEnd;
    NativeView grip { "grip" };
    NodeStack second { "second" };
    EndOfScope secondEnd;
    EndOfScope end;

    explicit Splitter(std::string id, Axis axis = Axis::Horizontal);
    void setFraction(double fraction);
    double fraction() const { return m_fraction; }
    Axis axis() const { return m_axis; }
    std::function<void(Splitter*)> onReady; // native child controls now exist
    void doesNativeTreeReady() override { if (onReady) onReady(this); }

private:
    Axis m_axis;
    double m_fraction = 0.5;
    bool m_dragging = false;
    Vec m_dragOrigin {};
    double m_fractionAtDrag = 0.5;
    void onGripInput(Node*, MouseInput*);
};

// A responsive toolbar built entirely from native KlickKit controls.
// Groups retain their frames and captions, with a single ellipsis flyout
// button replacing the actions as the available width shrinks.
struct TabbedToolbar : Container {
    struct Action {
        std::string label;
        std::function<void()> onClick;
    };
    struct Group {
        std::string title;
        std::vector<Action> actions;
    };
    struct Tab {
        std::string title;
        std::vector<Group> groups;
    };

    // The ribbon's groups may need more width just before reflow. Do not
    // let that transient minimum enlarge the tab strip or the separator.
    struct Ribbon : NodeStack {
        using NodeStack::NodeStack;
        Vec layoutMinSize(bool withInsets = true) const override {
            auto minimum = NodeStack::layoutMinSize(withInsets);
            minimum.x = withInsets ? nativeInsets().size().x : 0;
            return minimum;
        }
    };

    TabControl tabs { "tabs" };
    Ribbon ribbon { "ribbon" };
    EndOfScope ribbonEnd;
    Separator separator { "separator" };
    EndOfScope end;

    explicit TabbedToolbar(std::string id);
    void setTabs(std::vector<Tab> tabs);
    void selectTab(std::size_t tab);
    std::size_t activeTab() const { return m_activeTab; }

    void doesNativeTreeReady() override;
    Vec layoutMinSize(bool withInsets = true) const override;
    void updateLayout(bool updateNative = false) override;
private:
    std::vector<Tab> m_tabs;
    std::size_t m_activeTab = 0;
    bool m_ready = false;
    bool m_rebuilding = false;
    bool m_planValid = false;
    std::size_t m_renderedTab = 0;
    std::vector<bool> m_renderedCollapsed;
    bool m_renderedOverflow = false;
    int toolbarHeight() const;
    void rebuildTabs();
    void reflow();
    void showFlyout(const Group& group, Node* anchor);
};

} // namespace KK
