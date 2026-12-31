#pragma once

#include "klickkit.h"
#include <functional>
#include <string>
#include <string_view>
#include <vector>
#include <optional>

namespace KK {

// Parse UTF-8 CommonMark into an HTML fragment using Markus.
// Raw HTML is preserved: this is a converter, not an HTML sanitizer.
std::string markdownToHtml(std::string_view markdown);

// A row or column of declared child panes, with generated handles between
// them. The handles are owned by the splitter, not by the dialog's members.
struct Splitter : Container {
    enum class Axis { Horizontal, Vertical };

    struct Handle : NativeView {
        Handle(std::string id, Axis axis);
    };

    explicit Splitter(std::string id, Axis axis = Axis::Horizontal);
    Axis axis() const { return m_axis; }

    std::size_t paneCount() const { return m_panes.size(); }
    std::size_t handleCount() const { return m_handles.size(); }
    Node& pane(std::size_t index) { return *m_panes.at(index); }
    NativeView& handle(std::size_t index) { return *m_handles.at(index); }
    const Node& pane(std::size_t index) const { return *m_panes.at(index); }
    const NativeView& handle(std::size_t index) const { return *m_handles.at(index); }
    void setWeights(const std::vector<int>& weights);

    // Convenience for a splitter with exactly two panes.
    void setFraction(double fraction);
    double fraction() const;

    std::function<void(Splitter*)> onReady;
    void doesNativeTreeReady() override { if (onReady) onReady(this); }

protected:
    void prepareChildren() override;

private:
    Axis m_axis;
    std::vector<Node*> m_panes;
    std::vector<std::unique_ptr<NativeView>> m_handles;
    NativeView* m_dragHandle = nullptr;
    Vec m_dragOrigin {};
    std::vector<int> m_dragSizes;
    int extent(Vec v) const { return m_axis == Axis::Horizontal ? v.x : v.y; }
    int weight(const Node& pane) const;
    int minimumExtent(const Node& pane) const;
    void onGripInput(std::size_t index, MouseInput* mouse);
};

// A responsive toolbar built entirely from native KlickKit controls.
// Groups retain their frames and captions, with a single ellipsis flyout
// button replacing the actions as the available width shrinks.
struct TabbedToolbar : Container {
    struct Action {
        std::string label;
        std::function<void()> onClick;
        Image icon;
        std::string tooltip;
        bool enabled = true;
        bool checkable = false;
        bool checked = false;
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
    EndOfScope tabsEnd;
    Separator separator { "separator" };
    EndOfScope end;

    explicit TabbedToolbar(std::string id);
    void setTabs(std::vector<Tab> tabs);
    void selectTab(std::size_t tab);
    // Lock just the tab selector; commands and flyouts remain usable.
    void lockSelection(bool doLock = true) { tabs.lockSelection(doLock); }
    bool selectionLocked() const { return tabs.selectionLocked(); }
    std::size_t activeTab() const { return m_activeTab; }
    const std::vector<Tab>& items() const { return m_tabs; }
    const Action& action(std::size_t tab, std::size_t group, std::size_t index) const;
    void setActionEnabled(std::size_t tab, std::size_t group, std::size_t index, bool enabled);
    void setActionChecked(std::size_t tab, std::size_t group, std::size_t index, bool checked);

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
    std::size_t m_generation = 0;
    std::vector<std::vector<Button*>> m_actionButtons;
    void invokeAction(std::size_t tab, std::size_t group, std::size_t index, std::size_t generation);
    Group flyoutGroup(std::size_t tab, std::size_t group);
    Group allFlyoutGroups(std::size_t tab);
    void applyAction(Button* button, const Action& action, Button::IconPosition position);
    int ribbonButtonHeight() const;
    int toolbarHeight() const;
    void rebuildTabs();
    void reflow();
    void showFlyout(const Group& group, Node* anchor);
};

// Single-selection native modal pickers. Empty optional means the user
// cancelled; native failures are reported as exceptions. Paths are UTF-8.
struct FileDialog {
    enum class Mode { Open, Save };
    struct Filter { std::string label; std::string pattern; }; // e.g. "*.png;*.jpg"
    Mode mode = Mode::Open;
    std::string title;
    std::string initialPath;
    std::string defaultExtension;
    std::vector<Filter> filters;
    std::optional<std::string> showModal(Node* owner = nullptr) const;
};

struct FolderDialog {
    std::string title;
    std::string initialPath;
    std::optional<std::string> showModal(Node* owner = nullptr) const;
};

// Portable modal color picker, composed of normal KlickKit widgets.
struct ColorDialog {
    uint32_t color = Image::rgba(0, 0, 0);
    // Show transparency in 10% steps. When false, accepted colors are opaque.
    bool allowTransparency = true;
    std::optional<uint32_t> showModal(Node* owner = nullptr) const;
};

// A clickable color swatch using the KlickKit color dialog.
struct Color : ImageBox {
    explicit Color(std::string id, uint32_t color = Image::rgba(0, 0, 0),
                   bool allowTransparency = true);

    bool allowTransparency;
    uint32_t color() const { return m_color; }
    void setColor(uint32_t color);
    // Fired only when the user confirms a different color in the picker.
    std::function<void(Color*)> onChange;

private:
    uint32_t m_color;
};

} // namespace KK

// Like KKCONTAINER(), closed by KKEND(instanceName). Horizontal by default.
#define KKSPLITTER(...) zzKKBEGINCONTAINER(KK::Splitter, zzKKMAKEUNIQUE(KKsplitter, __LINE__), __VA_ARGS__)

#define KKCOLOR(name, /*color*/...) KKNODE(KK::Color, name, __VA_ARGS__)
