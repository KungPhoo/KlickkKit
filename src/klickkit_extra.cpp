#include "klickkit_extra.h"
#include "third_party/markus/markus.h"
#include <algorithm>
#include <cmath>
#include <charconv>
#include <utility>

namespace KK {

std::string markdownToHtml(std::string_view markdown) {
    // Markus uses 32-bit source offsets and aborts on oversized input.
    if (markdown.size() > markus::detail::kMaxSourceSize)
        throw std::length_error("Markdown document exceeds Markus's input limit");
    auto html = markus::MarkdownToHtml(markdown);
    return std::string(html.data(), html.size());
}

void HtmlView::setMarkdown(const std::string& markdown) {
    auto html = markdownToHtml(markdown);
    // Supply UTF-8 explicitly for all three native browser engines.
    // Keep platform colors, and let long code lines scroll within the page.
    setHtml(R"HTML(<!doctype html>
<html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<style>
:root { color-scheme: light dark; }
body { font: 16px/1.5 system-ui, sans-serif; margin: 1.5rem; overflow-wrap: break-word; }
img { max-width: 100%; height: auto; }
pre { overflow-x: auto; padding: .8rem; background: rgba(128, 128, 128, .12); }
code { font-family: ui-monospace, monospace; }
blockquote { border-inline-start: .25rem solid #888; margin-inline-start: 0; padding-inline-start: 1rem; }
</style></head><body>
)HTML" + html + "\n</body></html>");
}

Splitter::Handle::Handle(std::string id, Axis axis) : NativeView(std::move(id)) {
    const bool horizontal = axis == Axis::Horizontal;
    m_style.dynamicWidth = !horizontal;
    m_style.dynamicHeight = horizontal;
    m_rect.size = horizontal ? Vec {6, 8} : Vec {8, 6};
    m_minSize = {6, 6};
    cursor = horizontal ? Cursor::ResizeHorizontal : Cursor::ResizeVertical;
}

Splitter::Splitter(std::string id, Axis axis)
    : Container(std::move(id)), m_axis(axis) {
    m_columnCount = (axis == Axis::Horizontal) ? 0 : 1;
    // The bar itself separates panes; additional grid spacing would create
    // a dead zone and consume space that the splitter cannot drag.
    m_style.childSpacing = 0;
}

void Splitter::prepareChildren() {
    m_panes = m_children;
    m_children.clear();
    for (std::size_t i = 0; i < m_panes.size(); ++i) {
        if (i != 0) {
            auto grip = std::make_unique<Handle>("splitter_handle_" + std::to_string(i - 1), m_axis);
            // The declared construction stream has already been consumed.
            std::erase(allCtorNodes(), grip.get());
            grip->onMouseInput = [this, index = i - 1](Node*, MouseInput* mouse) {
                onGripInput(index, mouse);
            };
            m_children.push_back(grip.get());
            m_handles.push_back(std::move(grip));
        }
        // Every direct child is a resizable pane. Put controls with a fixed
        // natural size inside a normal container if they should not stretch.
        setInitialChildGrow(m_panes[i], true, true);
        m_children.push_back(m_panes[i]);
    }
}

int Splitter::weight(const Node& pane) const {
    return std::max(1, m_axis == Axis::Horizontal ? pane.style().widthWeight : pane.style().heightWeight);
}

int Splitter::minimumExtent(const Node& pane) const {
    // Match the grid engine's minimum size calculation.
    return extent(pane.layoutMinSize(false));
}

void Splitter::setWeights(const std::vector<int>& weights) {
    if (weights.size() != m_panes.size() ||
        std::any_of(weights.begin(), weights.end(), [](int value) { return value <= 0; }))
        throw std::invalid_argument("Splitter::setWeights requires one positive weight per pane");
    batchLayout([&] {
        for (std::size_t i = 0; i < m_panes.size(); ++i) {
            auto style = m_panes[i]->style();
            style.dynamicWidth = style.dynamicHeight = true;
            if (m_axis == Axis::Horizontal) style.widthWeight = weights[i];
            else style.heightWeight = weights[i];
            m_panes[i]->setStyle(style);
        }
    });
}

void Splitter::setFraction(double fraction) {
    if (m_panes.size() != 2 || !std::isfinite(fraction))
        throw std::invalid_argument("Splitter::setFraction requires two panes and a finite fraction");
    const int first = int(std::round(std::clamp(fraction, 0.05, 0.95) * 1000));
    setWeights({first, 1000 - first});
}

double Splitter::fraction() const {
    if (m_panes.size() != 2)
        throw std::logic_error("Splitter::fraction requires two panes");
    const double first = weight(*m_panes[0]);
    return first / (first + weight(*m_panes[1]));
}

void Splitter::onGripInput(std::size_t index, MouseInput* mouse) {
    using Action = MouseInput::Action;
    auto& grip = handle(index);
    if (mouse->action == Action::Cancel ||
        (mouse->action == Action::Release && mouse->button == 1)) {
        if (m_dragHandle == &grip) {
            m_dragHandle = nullptr;
            grip.releaseMouse();
            mouse->handled = true;
        }
    } else if (!m_dragHandle &&
               (mouse->action == Action::Press || mouse->action == Action::DoubleClick) &&
               mouse->button == 1) {
        m_dragHandle = &grip;
        m_dragOrigin = mouse->screenPosition;
        m_dragSizes.clear();
        for (const auto* pane : m_panes) m_dragSizes.push_back(extent(pane->size()));
        grip.captureMouse();
        mouse->handled = true;
    } else if (m_dragHandle == &grip && mouse->action == Action::Move) {
        const int distance = extent(mouse->screenPosition - m_dragOrigin);
        const int left = m_dragSizes[index], right = m_dragSizes[index + 1];
        const int low = std::max(1, minimumExtent(*m_panes[index])) - left;
        const int high = right - std::max(1, minimumExtent(*m_panes[index + 1]));
        if (low <= high) {
            const int delta = std::clamp(distance, low, high);
            auto sizes = m_dragSizes;
            sizes[index] += delta;
            sizes[index + 1] -= delta;
            // Keep the other panes at their original sizes. Convert the
            // pixel distribution to weights for subsequent window resizes.
            for (int& size : sizes) size = std::max(1, size);
            setWeights(sizes);
        }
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

Vec actionButtonSize(const TabbedToolbar::Action& action, Button::IconPosition position) {
    if (position == Button::IconPosition::Above || position == Button::IconPosition::Below) {
        if (auto measured = native->compactRibbonContentSize(action.label, action.icon.size()))
            return *measured;
    }
    const Vec font = Tool::klickSize();
    const int textWidth = std::max(64, int(action.label.size()) * font.x + 24);
    const int textHeight = action.label.empty() ? 0 : font.y;
    const Vec icon = action.icon.size();
    if (icon.x <= 0 || icon.y <= 0) {
        return {textWidth, std::max(30, textHeight + 8)};
    }
    if (position == Button::IconPosition::Above || position == Button::IconPosition::Below) {
        // Stack the text and image, with room for the native button's frame,
        // image margins and spacing. Keep the image at its original size.
        return {std::max(textWidth, icon.x + 12), std::max(30, icon.y + textHeight + 16)};
    }
    // Side-by-side icons retain the compact height of the flyout rows.
    return {textWidth + icon.x + 6, std::max(30, std::max(icon.y, textHeight) + 8)};
}

// Widths are client sizes except where explicitly named outerWidth.
// Budget the same group frame, button borders and trailing grid spacing as
// the ribbon layout. Reserve enough space for the retained group caption.
int buttonInsets() { return native->ribbonButtonInsets(); }
int groupInsets() { return 2 * Tool::klickSize().x; }
int groupSpacing() { return NodeStyle{}.childSpacing; }
int captionWidth(const std::string& title) {
    if (auto measured = native->compactRibbonContentSize(title, {})) return measured->x + 12;
    return int(title.size()) * Tool::klickSize().x + 16;
}
int ellipsisWidth(const std::string& title) {
    return std::max(32, captionWidth(title) - groupInsets() - buttonInsets() - groupSpacing());
}
int foldedOuterWidth(const std::string& title) {
    return ellipsisWidth(title) + buttonInsets() + groupSpacing() + groupInsets();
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
        result.actions.push_back(actionButtonSize(action, Button::IconPosition::Above).x);
        result.expandedOuterWidth += result.actions.back() + buttonInsets() + groupSpacing();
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
    m_style.childSpacing = 0;
    ribbon.setLayoutGrid(9999);
    auto tabStyle = tabs.style();
    tabStyle.childSpacing = 0;
    tabs.setStyle(tabStyle);
    m_rect.size = Vec {400, toolbarHeight()};
    m_style.dynamicHeight = false;
    tabs.onChange = [this](TabControl* selector) {
        if (selector->selection() >= 0) selectTab(std::size_t(selector->selection()));
    };
    onResize = [this](Node*) { reflow(); };
}

int TabbedToolbar::ribbonButtonHeight() const {
    // Keep the ribbon height stable when switching tabs or folding groups.
    int height = 30;
    for (const auto& tab : m_tabs)
        for (const auto& group : tab.groups)
            for (const auto& action : group.actions)
                height = std::max(height, actionButtonSize(action, Button::IconPosition::Above).y);
    return height;
}

int TabbedToolbar::toolbarHeight() const {
    // The tab frame includes the native header and the page border.
    // The ribbon itself is inside that page, not below the tab strip.
    const Vec font = Tool::klickSize();
    const int pageHeight = ribbonButtonHeight() + buttonInsets() + font.y + 1 + font.x
        + groupSpacing() + ribbon.style().childSpacing;
    return tabs.nativeInsets().size().y + pageHeight
        + separator.size().y + separator.nativeInsets().size().y
        + std::min(style().childSpacing, 1);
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

void TabbedToolbar::applyAction(Button* button, const Action& value, Button::IconPosition position) {
    button->setCheckable(value.checkable);
    button->setChecked(value.checked);
    button->setIconPosition(position);
    button->setIcon(value.icon);
    button->setTooltip(value.tooltip);
    button->setEnabled(value.enabled);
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
        int height = 16;
        for (const auto& action : group.actions) {
            const Vec buttonSize = actionButtonSize(action, Button::IconPosition::Left);
            auto* button = popup.content.pushNode<Button>("action", action.label);
            button->setMinSize(buttonSize);
            button->setSize(buttonSize);
            button->setGrow(true, false);
            const Vec insets = button->nativeInsets().size();
            maxWidth = std::max(maxWidth, buttonSize.x + insets.x + 12);
            height += buttonSize.y + insets.y + popup.content.style().childSpacing;
            applyAction(button, action, Button::IconPosition::Left);
            button->onClick = [&popup, &selectedAction, onClick = action.onClick](Node*) {
                selectedAction = onClick;
                popup.close();
            };
        }
        auto origin = anchor->rectGlobal();
        popup.setPosition(Vec { origin.left(), origin.bottom() + 2 });
        popup.setSize(Vec { maxWidth, std::max(32, height) });
        popup.showModal();
    }
    if (selectedAction) selectedAction();
}

Vec TabbedToolbar::layoutMinSize(bool withInsets) const {
    const Vec minimum {std::max(tabs.layoutMinSize(false).x, foldedOuterWidth("More") + ribbon.style().childSpacing)
                           + tabs.nativeInsets().size().x,
                       toolbarHeight()};
    return withInsets ? minimum + nativeInsets().size() : minimum;
}

void TabbedToolbar::updateLayout(bool updateNative) {
    // The tab page and bottom separator have different native insets.
    // A common grid column would incorrectly subtract the tab frame from
    // the separator width, leaving a gap at the right edge.
    m_rect.size.y = toolbarHeight();
    const auto tabInsets = tabs.nativeInsets();
    const auto sepInsets = separator.nativeInsets();
    const int separatorHeight = separator.size().y + sepInsets.size().y;
    const int gap = std::min(style().childSpacing, 1);
    const int tabHeight = std::max(0, size().y - separatorHeight - gap);
    setChildLayoutRect(&tabs, Rect {tabInsets.topLeft(),
        Vec {std::max(0, size().x - tabInsets.size().x),
             std::max(0, tabHeight - tabInsets.size().y)}});
    setChildLayoutRect(&separator, Rect {Vec {sepInsets.left, tabHeight + gap + sepInsets.top},
        Vec {std::max(0, size().x - sepInsets.size().x), separator.size().y}});
    tabs.updateLayout(false);
    if (updateNative && parent()) parentRoot()->updateLayout(true);
}

void TabbedToolbar::reflow() {
    if (!m_ready || m_rebuilding || !ribbon.nativeWnd) return;
    const bool hasTab = m_activeTab < m_tabs.size();
    const std::vector<Group> noGroups;
    const auto& groups = hasTab ? m_tabs[m_activeTab].groups : noGroups;
    const int available = std::max(0, size().x - tabs.nativeInsets().size().x);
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

    const int buttonHeight = ribbonButtonHeight();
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
            content.y = std::max(content.y, buttonHeight + buttonInsets() + groupSpacing());
            row->setSize(content);
        };
        auto createFlyout = [&](const std::string& id, const std::string& title,
                                std::function<Group()> makeGroup) {
            auto* row = createGroup(id, title);
            auto* button = row->pushNode<Button>("flyout", "...");
            button->setSize(Vec {ellipsisWidth(title), buttonHeight});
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
                        button->setSize(Vec {widths[i].actions[j], buttonHeight});
                        applyAction(button, value, Button::IconPosition::Above);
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
// The picker is a normal KlickKit dialog, so every backend that supports
// the standard widgets gets the same palette and RGB/HSV editing behavior.
namespace {

struct HSV {
    int hue = 0;
    int saturation = 0;
    int value = 0;
};

HSV rgbToHsv(uint32_t color, int previousHue) {
    const double r = Image::red(color) / 255.0;
    const double g = Image::green(color) / 255.0;
    const double b = Image::blue(color) / 255.0;
    const double high = std::max({r, g, b});
    const double low = std::min({r, g, b});
    const double delta = high - low;
    double hue = previousHue;
    if (delta > 0) {
        if (high == r) hue = 60 * std::fmod((g - b) / delta, 6);
        else if (high == g) hue = 60 * ((b - r) / delta + 2);
        else hue = 60 * ((r - g) / delta + 4);
        if (hue < 0) hue += 360;
    }
    return {int(std::lround(hue)) % 360,
            high == 0 ? 0 : int(std::lround(100 * delta / high)),
            int(std::lround(100 * high))};
}

uint32_t hsvToRgb(HSV hsv, int alpha = 255) {
    const double h = (hsv.hue % 360) / 60.0;
    const double v = hsv.value / 100.0;
    const double chroma = v * hsv.saturation / 100.0;
    const double x = chroma * (1 - std::abs(std::fmod(h, 2.0) - 1));
    const double m = v - chroma;
    const double channels[6][3] = {
        {chroma, x, 0}, {x, chroma, 0}, {0, chroma, x},
        {0, x, chroma}, {x, 0, chroma}, {chroma, 0, x}
    };
    const auto& rgb = channels[int(h)];
    return Image::rgba(int(std::lround(255 * (rgb[0] + m))),
                       int(std::lround(255 * (rgb[1] + m))),
                       int(std::lround(255 * (rgb[2] + m))), alpha);
}

uint32_t rgbWithAlpha(uint32_t color, int alpha) {
    return Image::rgba(Image::red(color), Image::green(color), Image::blue(color), alpha);
}

// Blend in RGB space for the lighter/darker palette rows and for the
// checkerboard preview (the backend need not support alpha blending).
uint32_t mixRgb(uint32_t color, int background, int opacity) {
    auto mix = [=](int channel) { return (channel * opacity + background * (255 - opacity) + 127) / 255; };
    return Image::rgba(mix(Image::red(color)), mix(Image::green(color)), mix(Image::blue(color)));
}

std::optional<int> readNumber(const Text& field, int maximum) {
    const auto text = field.text();
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || value < 0 || value > maximum)
        return std::nullopt;
    return value;
}

// clang-format off
KKEXTEND(Dialog, ColorPicker)
    KKCONTAINER()
        KKIMAGEBOX(preview, Image{})
        KKTABCONTROL(std::vector<std::string>{"Palette", "RGB", "HSV"}, 0)
            KKCONTAINER()
                KKIMAGEBOX(lightRed, Image{})
                KKIMAGEBOX(lightOrange, Image{})
                KKIMAGEBOX(lightYellow, Image{})
                KKIMAGEBOX(lightGreen, Image{})
                KKIMAGEBOX(lightCyan, Image{})
                KKIMAGEBOX(lightBlue, Image{})
                KKIMAGEBOX(lightViolet, Image{})
                KKIMAGEBOX(lightMagenta, Image{})
                KKIMAGEBOX(white, Image{})
                KKIMAGEBOX(red, Image{})
                KKIMAGEBOX(orange, Image{})
                KKIMAGEBOX(yellow, Image{})
                KKIMAGEBOX(green, Image{})
                KKIMAGEBOX(cyan, Image{})
                KKIMAGEBOX(blue, Image{})
                KKIMAGEBOX(violet, Image{})
                KKIMAGEBOX(magenta, Image{})
                KKIMAGEBOX(gray, Image{})
                KKIMAGEBOX(darkRed, Image{})
                KKIMAGEBOX(darkOrange, Image{})
                KKIMAGEBOX(darkYellow, Image{})
                KKIMAGEBOX(darkGreen, Image{})
                KKIMAGEBOX(darkCyan, Image{})
                KKIMAGEBOX(darkBlue, Image{})
                KKIMAGEBOX(darkViolet, Image{})
                KKIMAGEBOX(darkMagenta, Image{})
                KKIMAGEBOX(black, Image{})
            KKEND(palette)
            KKCONTAINER()
                KKLABEL(redLabel, "Red (0-255)")
                KKTEXT(red)
                KKLABEL(greenLabel, "Green (0-255)")
                KKTEXT(green)
                KKLABEL(blueLabel, "Blue (0-255)")
                KKTEXT(blue)
            KKEND(rgb)
            KKCONTAINER()
                KKLABEL(hueLabel, "Hue (0-360)")
                KKTEXT(hue)
                KKLABEL(saturationLabel, "Saturation (0-100%)")
                KKTEXT(saturation)
                KKLABEL(valueLabel, "Value (0-100%)")
                KKTEXT(value)
            KKEND(hsv)
        KKEND(tabs)
    KKEND(top)
    KKCONTAINER()
        KKLABEL(label, "Transparency")
        KKCOMBOBOX(amount)
    KKEND(transparency)
    KKCONTAINER()
        KKBUTTON(ok, "OK")
        KKBUTTON(cancel, "Cancel")
    KKEND(buttons)

private:
    uint32_t m_color = Image::rgba(0, 0, 0);
    HSV m_hsv;
    bool m_syncing = false;
    std::optional<uint32_t> m_previewColor;

    void refreshPreview() {
        if (m_previewColor == m_color) return;
        const auto font = Tool::klickSize();
        const auto dims = font * Vec{4, 4};
        const int alpha = Image::alpha(m_color);
        auto image = Image::makeUnicolor(rgbWithAlpha(m_color, 255), dims.x, dims.y);
        if (alpha != 255) {
            const int tile = std::max(1, std::min(font.x, font.y));
            for (int y = 0; y < dims.y; ++y)
                for (int x = 0; x < dims.x; ++x)
                    image.setPixel({x, y}, mixRgb(m_color, (x / tile + y / tile) % 2 ? 200 : 255, alpha));
        }
        top.preview.setImage(image);
        m_previewColor = m_color;
    }

    void syncFields(bool rgb = true, bool hsv = true) {
        m_syncing = true; // Win32 sends EN_CHANGE even for programmatic text updates.
        if (rgb) {
            top.tabs.rgb.red.setText(std::to_string(Image::red(m_color)));
            top.tabs.rgb.green.setText(std::to_string(Image::green(m_color)));
            top.tabs.rgb.blue.setText(std::to_string(Image::blue(m_color)));
        }
        if (hsv) {
            top.tabs.hsv.hue.setText(std::to_string(m_hsv.hue));
            top.tabs.hsv.saturation.setText(std::to_string(m_hsv.saturation));
            top.tabs.hsv.value.setText(std::to_string(m_hsv.value));
        }
        m_syncing = false;
        if (!buttons.ok.enabled(false)) buttons.ok.setEnabled(true);
        refreshPreview();
    }

    void editRgb() {
        if (m_syncing || top.tabs.selection() != 1) return;
        auto& rgb = top.tabs.rgb;
        auto r = readNumber(rgb.red, 255);
        auto g = readNumber(rgb.green, 255);
        auto b = readNumber(rgb.blue, 255);
        if (!r || !g || !b) {
            buttons.ok.setEnabled(false);
            return;
        }
        m_color = Image::rgba(*r, *g, *b, Image::alpha(m_color));
        m_hsv = rgbToHsv(m_color, m_hsv.hue);
        syncFields(false, true); // Do not move the caret in the edited field.
    }

    void editHsv() {
        if (m_syncing || top.tabs.selection() != 2) return;
        auto& hsv = top.tabs.hsv;
        auto h = readNumber(hsv.hue, 360);
        auto s = readNumber(hsv.saturation, 100);
        auto v = readNumber(hsv.value, 100);
        if (!h || !s || !v) {
            buttons.ok.setEnabled(false);
            return;
        }
        m_hsv = {*h, *s, *v};
        m_color = hsvToRgb(m_hsv, Image::alpha(m_color));
        syncFields(true, false);
    }

    void selectPage(int page) {
        batchLayout([&] {
            auto pages = top.tabs.children();
            for (int i = 0; i < int(pages.size()); ++i) {
                const bool visible = i == page;
                if (pages[i]->visible(false) != visible) pages[i]->setVisible(visible);
            }
        });
        // Discard incomplete/invalid numeric input when leaving its page,
        // keeping the last valid preview and the corresponding RGB/HSV values.
        syncFields();
    }

public:
    void doesInit() override {
        const auto font = Tool::klickSize();
        setText("Choose color");
        batchLayout([&] {
            setLayoutGrid(1);
            top.setLayoutGrid(2);
            top.tabs.palette.setLayoutGrid(9);
            top.tabs.rgb.setLayoutGrid(2);
            top.tabs.hsv.setLayoutGrid(2);
            top.tabs.setMinSize(font * Vec{30, 7});
            transparency.setLayoutGrid(2);
            transparency.setGrow(true, false);
            buttons.setLayoutGrid(2);
            buttons.setGrow(true, false);
            buttons.ok.setSize(font * Vec{12, 1});
            buttons.cancel.setSize(font * Vec{12, 1});
            transparency.amount.setSize(font * Vec{12, 2});
            for (auto* page : {static_cast<Container*>(&top.tabs.rgb), static_cast<Container*>(&top.tabs.hsv)}) {
                for (auto* child : page->children()) {
                    if (child->is<Text>()) child->setSize(font * Vec{8, 1});
                    else child->setSize(font * Vec{23, 1});
                }
            }
            setSize(font * Vec{46, 13});
        });
        setDefaultButton(&buttons.ok);
        setInitialFocus(&buttons.ok);
        result = &buttons.cancel;
        buttons.ok.onClick = [this](Node*) {
            if (!buttons.ok.enabled()) return;
            result = &buttons.ok;
            close();
        };
        buttons.cancel.onClick = [this](Node*) {
            result = &buttons.cancel;
            close();
        };
        onKeyInput = [this](Node*, KeyInput* key) {
            if (key->pressed && key->key == KeyInput::Key::Escape) {
                key->handled = true;
                buttons.cancel.onClick(&buttons.cancel);
            }
        };
        top.tabs.onChange = [this](TabControl* tabs) { selectPage(tabs->selection()); };
    }

    void doesNativeTreeReady() override {
        const auto font = Tool::klickSize();
        const int hues[] = {0, 30, 60, 120, 180, 240, 270, 300};
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 9; ++col) {
                uint32_t color;
                if (col == 8) {
                    const int gray = row == 0 ? 255 : row == 1 ? 128 : 0;
                    color = Image::rgba(gray, gray, gray);
                } else {
                    color = hsvToRgb({hues[col], 75, 85});
                    if (row != 1) color = mixRgb(color, row == 0 ? 255 : 0, 128);
                }
                auto* swatch = top.tabs.palette.children()[row * 9 + col]->as<ImageBox>();
                swatch->setImage(Image::makeUnicolor(color, 2 * font.x, font.y));
                swatch->onClick = [this, color](Node*) {
                    m_color = rgbWithAlpha(color, Image::alpha(m_color));
                    m_hsv = rgbToHsv(m_color, m_hsv.hue);
                    syncFields();
                };
            }
        }
        auto& rgb = top.tabs.rgb;
        auto& hsv = top.tabs.hsv;
        for (auto* field : {&rgb.red, &rgb.green, &rgb.blue})
            field->onChange = [this](Text*) { editRgb(); };
        for (auto* field : {&hsv.hue, &hsv.saturation, &hsv.value})
            field->onChange = [this](Text*) { editHsv(); };

        std::vector<std::string> steps;
        for (int percent = 0; percent <= 100; percent += 10)
            steps.push_back(std::to_string(percent) + "%");
        transparency.amount.setItems(steps);
        transparency.amount.onChange = [this](List* combo) {
            if (m_syncing || combo->selection() < 0 || combo->selection() > 10) return;
            m_color = rgbWithAlpha(m_color, (255 * (10 - combo->selection()) + 5) / 10);
            refreshPreview();
        };
        // Reserve enough room for every page, even while the other two are
        // hidden. Include grid gaps and actual backend-specific widget insets.
        Vec pageMinimum = font * Vec{30, 7};
        for (auto* child : top.tabs.children()) {
            auto* page = child->as<Container>();
            const int columns = page->layoutColumnCount();
            const int rows = page->layoutRowCount();
            std::vector<int> widths(columns), heights(rows);
            int i = 0;
            for (auto* widget : page->children()) {
                const auto outer = widget->size() + widget->nativeInsets().size();
                widths[i % columns] = std::max(widths[i % columns], outer.x);
                heights[i / columns] = std::max(heights[i / columns], outer.y);
                ++i;
            }
            const auto spacing = page->style().childSpacing;
            Vec minimum{(columns - 1) * spacing, (rows - 1) * spacing};
            for (int width : widths) minimum.x += width;
            for (int height : heights) minimum.y += height;
            pageMinimum.maxOf(minimum);
        }
        // The tab container's grid retains the gaps of the invisible rows.
        pageMinimum.y += 2 * top.tabs.style().childSpacing;
        top.tabs.setMinSize(pageMinimum);
        selectPage(0);
    }

    std::optional<uint32_t> pick(uint32_t color, bool allowTransparency, Node* owner) {
        m_color = allowTransparency ? color : rgbWithAlpha(color, 255);
        m_hsv = rgbToHsv(m_color, 0);
        transparency.setVisible(allowTransparency);
        // Keep arbitrary initial alpha exact unless the user chooses a step.
        m_syncing = true;
        transparency.amount.setSelection(((255 - Image::alpha(m_color)) * 10 + 127) / 255);
        m_syncing = false;
        syncFields();
        if (owner) {
            const auto* root = owner->parentRoot();
            const auto bounds = root ? root->rectGlobal() : owner->rectGlobal();
            setPosition(bounds.origin + (bounds.size - size()) / 2);
        }
        return Dialog::showModal() == &buttons.ok ? std::optional{m_color} : std::nullopt;
    }
KKEND()
// clang-format on

} // namespace

std::optional<uint32_t> ColorDialog::showModal(Node* owner) const {
    ColorPicker picker;
    return picker.pick(color, allowTransparency, owner);
}

Color::Color(std::string id, uint32_t color, bool allowTransparency)
    : ImageBox(std::move(id), {}), allowTransparency(allowTransparency), m_color(color) {
    // ImageBox initializes the native backend before we ask for font metrics.
    m_rect.size = Tool::klickSize();
    setColor(color);
    onClick = [this](Node*) {
        if (!enabled()) return;
        ColorDialog picker;
        picker.color = m_color;
        picker.allowTransparency = this->allowTransparency;
        if (auto selected = picker.showModal(this); selected && *selected != m_color) {
            setColor(*selected);
            auto callback = onChange;
            if (callback) callback(this);
        }
    };
}

void Color::setColor(uint32_t color) {
    m_color = color;
    const auto swatchSize = size();
    setImage(Image::makeUnicolor(color, swatchSize.x, swatchSize.y));
}

} // namespace KK
