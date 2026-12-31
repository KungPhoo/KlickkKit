// Objective-C++ implementation only. Public KlickKit headers remain C++.
#import <AppKit/AppKit.h>
#import <OpenGL/gl3.h>
#ifdef KLICKKIT_ENABLE_HTML
#import <WebKit/WebKit.h>
#endif
#include "klickkit_extra.h"
#include <dlfcn.h>
#include <unordered_map>
#include <unordered_set>

using namespace KK;

@interface KKHost : NSView
@end
@implementation KKHost
- (BOOL)isFlipped { return YES; }
@end

@interface KKWindow : NSWindow
@property(nonatomic, assign) Node* node;
@end

@interface KKCanvas : KKHost
@property(nonatomic, assign) NativeView* node;
@end

@interface KKGLCanvas : NSOpenGLView
@property(nonatomic, assign) OpenGLView* node;
@end

@interface KKTreeItem : NSObject
@property(nonatomic, strong) NSString* identifier;
@property(nonatomic, strong) NSString* title;
@property(nonatomic, strong) NSImage* icon;
@property(nonatomic, strong) NSArray<KKTreeItem*>* children;
@end
@implementation KKTreeItem
@end

@interface KKBridge : NSObject <NSWindowDelegate, NSTextFieldDelegate, NSComboBoxDelegate,
    NSTextViewDelegate, NSTabViewDelegate, NSTableViewDataSource, NSTableViewDelegate, NSOutlineViewDataSource, NSOutlineViewDelegate
#ifdef KLICKKIT_ENABLE_HTML
    , WKNavigationDelegate, WKScriptMessageHandler, WKUIDelegate
#endif
>
@property(nonatomic, assign) Node* node;
- (void)clicked:(id)sender;
- (void)activated:(id)sender;
- (void)scrolled:(NSNotification*)notification;
@end

namespace {
using Mask = KlickKitNative::UpdateMask;
using State = CheckBox::State;
using Action = MouseInput::Action;
using Key = Node::KeyInput::Key;

NSString* str(const std::string& value) {
    return [[NSString alloc] initWithBytes:value.data() length:value.size() encoding:NSUTF8StringEncoding] ?: @"";
}
std::string utf8(NSString* value) {
    return value && value.UTF8String ? value.UTF8String : "";
}
NSImage* image(const Image& source) {
    if (source.width() <= 0 || source.height() <= 0) return nil;
    auto* rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
        pixelsWide:source.width() pixelsHigh:source.height() bitsPerSample:8 samplesPerPixel:4
        hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:source.width() * 4 bitsPerPixel:32];
    if (!rep) return nil;
    auto* bytes = rep.bitmapData;
    for (int y = 0; y < source.height(); ++y)
        for (int x = 0; x < source.width(); ++x) {
            auto c = source.getPixel(x, y);
            auto* p = bytes + y * rep.bytesPerRow + x * 4;
            p[0] = Image::red(c); p[1] = Image::green(c);
            p[2] = Image::blue(c); p[3] = Image::alpha(c);
        }
    auto* result = [[NSImage alloc] initWithSize:NSMakeSize(source.width(), source.height())];
    [result addRepresentation:rep];
    return result;
}
KKHost* host() { return [[KKHost alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)]; }
Vec vec(NSSize s) { return {int(std::lround(s.width)), int(std::lround(s.height))}; }
Vec point(NSPoint p) { return {int(std::lround(p.x)), int(std::lround(p.y))}; }
CGFloat screenTop() { return NSMaxY(NSScreen.screens.firstObject.frame); }
NSPoint cocoaTopLeft(Vec p) { return NSMakePoint(p.x, screenTop() - p.y); }
Vec kkScreen(NSPoint p) { return {int(std::lround(p.x)), int(std::lround(screenTop() - p.y))}; }

struct Widget {
    NSWindow* __strong window = nil;
    NSView* __strong outer = nil;
    NSView* __strong control = nil;
    NSView* __strong host = nil;
    KKBridge* __strong bridge = nil;
    NSTimer* __strong timer = nil;
    NSArray<KKTreeItem*>* __strong roots = nil;
    NSMutableDictionary<NSString*, KKTreeItem*>* __strong rows = nil;
#ifdef KLICKKIT_ENABLE_HTML
    WKNavigation* __strong htmlNavigation = nil;
    uint64_t htmlRevision = 0, htmlEpoch = 0;
    bool htmlInline = false;
#endif
    unsigned updating = 0;
    bool glInitialized = false;
    bool shown = false;
    bool modal = false;
    Vec laidOutSize {-1, -1};
};
using W = std::shared_ptr<Widget>;
struct Updating {
    W w;
    explicit Updating(W s) : w(std::move(s)) { ++w->updating; }
    ~Updating() { --w->updating; }
};

class CocoaBackend final : public KlickKitNative {
    std::unordered_map<Node*, W> widgets;
    std::unordered_set<Dialog*> modeless;
    NativeView* captured = nullptr;
    unsigned loopDepth = 0;
    Vec metrics {8, 16};
    bool initialized = false;
    static NSString* dragType() { return @"org.klickkit.tree-item"; }
public:
    static CocoaBackend& self() { return *static_cast<CocoaBackend*>(native); }
    W get(Node* n) {
        auto i = widgets.find(n);
        return i == widgets.end() ? W{} : i->second;
    }
    static bool live(Node* n) { return n && bool(self().get(n)); }
    static bool user(Node* n) {
        auto s = self().get(n);
        return s && !s->updating && n->visible() && n->enabled();
    }
    bool start() {
        if (![NSThread isMainThread]) return false;
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        [NSApp finishLaunching];
        auto* font = [NSFont systemFontOfSize:NSFont.systemFontSize];
        NSDictionary* attrs = @{NSFontAttributeName:font};
        metrics = vec([@"W" sizeWithAttributes:attrs]);
        metrics.maxOf({8, 16});
        initialized = true;
        return true;
    }
    bool init() override { return initialized; }
    Vec fontSize() override { return metrics; }

    static void buttonVisual(Button* model, const W& s) {
        auto* b = (NSButton*)s->control;
        [b setButtonType:model->checkable() ? NSButtonTypePushOnPushOff : NSButtonTypeMomentaryPushIn];
        b.state = model->checked() ? NSControlStateValueOn : NSControlStateValueOff;
        b.imageScaling = NSImageScaleNone;
        if (auto* box = model->as<ImageBox>()) {
            b.title = @"";
            b.image = image(box->image());
            b.imagePosition = NSImageOnly;
            b.bezelStyle = NSBezelStyleRegularSquare;
        } else {
            b.title = str(model->text());
            b.image = image(model->icon());
            bool vertical = model->iconPosition() == Button::IconPosition::Above || model->iconPosition() == Button::IconPosition::Below;
            b.bezelStyle = vertical && b.image ? NSBezelStyleRegularSquare : NSBezelStyleRounded;
            if (!b.image) b.imagePosition = NSNoImage;
            else switch (model->iconPosition()) {
            case Button::IconPosition::Left: b.imagePosition = NSImageLeft; break;
            case Button::IconPosition::Right: b.imagePosition = NSImageRight; break;
            case Button::IconPosition::Above: b.imagePosition = NSImageAbove; break;
            case Button::IconPosition::Below: b.imagePosition = NSImageBelow; break;
            }
        }
    }
    static void checkVisual(CheckBox* model, const W& s) {
        auto* b = (NSButton*)s->control;
        b.state = model->state() == State::Checked ? NSControlStateValueOn :
                  model->state() == State::Mixed ? NSControlStateValueMixed : NSControlStateValueOff;
    }
    void clicked(Node* n) {
        if (!user(n)) return;
        auto s = get(n);
        if (auto* b = n->as<CheckBox>()) {
            auto next = b->state() == State::Unchecked ? State::Checked :
                (b->state() == State::Checked && b->threeState() ? State::Mixed : State::Unchecked);
            setCheckState(b, next);
            checkVisual(b, s);
            if (auto cb = b->onChange) cb(b);
        } else if (auto* b = n->as<Button>()) {
            setButtonChecked(b, !b->checked());
            ((NSButton*)s->control).state = b->checked() ? NSControlStateValueOn : NSControlStateValueOff;
            if (auto cb = b->onClick) cb(b);
        } else if (auto* combo = n->as<ComboBox>(); combo && !combo->editable) {
            auto index = int(((NSPopUpButton*)s->control).indexOfSelectedItem);
            if (index != combo->selection()) {
                setSelection(combo, index);
                if (auto cb = combo->onChange) cb(combo);
            }
        }
    }
    void textChanged(Node* n) {
        if (!user(n)) return;
        auto s = get(n);
        if (auto* t = n->as<Text>()) {
            auto value = utf8(t->multiline ? ((NSTextView*)s->control).string : ((NSTextField*)s->control).stringValue);
            if (t->text() == value) return;
            setText(t, value);
            if (auto cb = t->onChange) cb(t);
        } else if (auto* combo = n->as<ComboBox>(); combo && combo->editable) {
            auto* c = (NSComboBox*)s->control;
            auto value = utf8(c.stringValue);
            int index = int(c.indexOfSelectedItem);
            if (index >= int(combo->items().size()) || (index >= 0 && combo->items()[index] != value)) index = -1;
            comboChanged(combo, index, value);
        }
    }
    void comboSelected(Node* n) {
        if (!user(n)) return;
        auto* combo = n->as<ComboBox>();
        if (!combo || !combo->editable) return;
        auto* c = (NSComboBox*)get(n)->control;
        auto index = int(c.indexOfSelectedItem);
        comboChanged(combo, index, utf8(c.stringValue));
        if (live(n) && index >= 0) comboCommit(combo);
    }
    void comboEnded(Node* n) {
        if (user(n)) if (auto* c = n->as<ComboBox>(); c && c->editable) comboCommit(c);
    }
    static void listSelection(List* model, const W& s) {
        int index = model->selection();
        if (auto* c = model->as<ComboBox>()) {
            if (c->editable) {
                auto* combo = (NSComboBox*)s->control;
                if (index >= 0) [combo selectItemAtIndex:index];
                else if (combo.indexOfSelectedItem >= 0) [combo deselectItemAtIndex:combo.indexOfSelectedItem];
                combo.stringValue = str(c->text());
            } else {
                auto* popup = (NSPopUpButton*)s->control;
                if (index >= 0) [popup selectItemAtIndex:index];
                else [popup selectItem:nil];
            }
        } else {
            auto* table = (NSTableView*)s->control;
            if (index >= 0) [table selectRowIndexes:[NSIndexSet indexSetWithIndex:index] byExtendingSelection:NO];
            else [table deselectAll:nil];
        }
    }
    static void listItems(List* model, const W& s) {
        if (auto* c = model->as<ComboBox>()) {
            if (c->editable) {
                auto* combo = (NSComboBox*)s->control;
                [combo removeAllItems];
                for (auto& item : c->items()) [combo addItemWithObjectValue:str(item)];
            } else {
                auto* popup = (NSPopUpButton*)s->control;
                [popup removeAllItems];
                // addItemWithTitle may discard duplicate titles; NSMenuItem
                // insertion keeps index identity instead.
                for (auto& item : c->items())
                    [popup.menu addItem:[[NSMenuItem alloc] initWithTitle:str(item) action:nil keyEquivalent:@""]];
            }
        } else [(NSTableView*)s->control reloadData];
        listSelection(model, s);
    }

    static void attachTabHost(const W& s, NSTabViewItem* item) {
        if (!item || s->host.superview == item.view) return;
        [s->host removeFromSuperview];
        s->host.frame = item.view.bounds;
        s->host.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [item.view addSubview:s->host];
    }
    static void tabSelection(TabControl* model, const W& s) {
        auto* tabs = (NSTabView*)s->control;
        if (tabs.numberOfTabViewItems) {
            NSInteger index = std::clamp<NSInteger>(model->selection(), 0, tabs.numberOfTabViewItems - 1);
            [tabs selectTabViewItemAtIndex:index];
            attachTabHost(s, tabs.selectedTabViewItem);
        }
    }
    static void tabItems(TabControl* model, const W& s) {
        auto* tabs = (NSTabView*)s->control;
        [s->host removeFromSuperview];
        for (NSTabViewItem* item in [tabs.tabViewItems copy]) [tabs removeTabViewItem:item];
        NSInteger index = 0;
        for (auto& title : model->items()) {
            auto* item = [[NSTabViewItem alloc] initWithIdentifier:@(index++)];
            item.label = str(title); item.view = host();
            [tabs addTabViewItem:item];
        }
        if (!index) {
            auto* item = [[NSTabViewItem alloc] initWithIdentifier:@0];
            item.label = @""; item.view = host(); [tabs addTabViewItem:item];
        }
        tabs.tabViewType = index ? NSTopTabsBezelBorder : NSNoTabsBezelBorder;
        tabSelection(model, s);
    }
    bool allowTab(Node* n) {
        auto s = get(n);
        return s && (s->updating || (user(n) && !n->as<TabControl>()->selectionLocked()));
    }
    void selectedTab(Node* n, NSTabViewItem* item) {
        auto s = get(n);
        if (!s || s->updating || !item) return;
        if (!allowTab(n)) {
            Updating guard(s); tabSelection(n->as<TabControl>(), s); return;
        }
        attachTabHost(s, item);
        auto index = int([(NSTabView*)s->control indexOfTabViewItem:item]);
        if (!n->as<TabControl>()->items().empty()) tabSelectionChanged(n->as<TabControl>(), index);
    }

    static NSArray<KKTreeItem*>* makeRows(const Tree& tree, NSMutableDictionary<NSString*, KKTreeItem*>* index) {
        auto* rows = [NSMutableArray<KKTreeItem*> arrayWithCapacity:tree.size()];
        for (const auto& item : tree) {
            auto* row = [[KKTreeItem alloc] init];
            row.identifier = str(item.id); row.title = str(item.text); row.icon = image(item.icon);
            row.children = makeRows(item.children, index);
            index[row.identifier] = row;
            [rows addObject:row];
        }
        return rows;
    }
    static void treeState(TreeView* model, const W& s) {
        auto* tree = (NSOutlineView*)s->control;
        auto visit = [&](auto&& recurse, NSArray<KKTreeItem*>* children) -> void {
            for (KKTreeItem* row in children) {
                if (model->isExpanded(utf8(row.identifier))) [tree expandItem:row];
                else if ([tree isItemExpanded:row]) [tree collapseItem:row];
                recurse(recurse, row.children);
            }
        };
        visit(visit, s->roots);
        auto* item = s->rows[str(model->selected())];
        NSInteger row = item ? [tree rowForItem:item] : -1;
        if (row >= 0) {
            [tree selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
            [tree scrollRowToVisible:row];
        } else [tree deselectAll:nil];
    }
    static void treeItems(TreeView* model, const W& s) {
        s->rows = [NSMutableDictionary dictionary];
        s->roots = makeRows(model->items(), s->rows);
        [(NSOutlineView*)s->control reloadData];
        treeState(model, s);
    }
    static NSView* cell(NSString* title, NSImage* icon) {
        auto* cell = [[NSTableCellView alloc] initWithFrame:NSMakeRect(0, 0, 200, 22)];
        CGFloat x = 2;
        if (icon) {
            CGFloat h = 18, width = icon.size.height > h ? icon.size.width * h / icon.size.height : icon.size.width;
            auto* iv = [[NSImageView alloc] initWithFrame:NSMakeRect(x, 2, width, h)];
            iv.image = icon; iv.imageScaling = NSImageScaleProportionallyDown;
            cell.imageView = iv; [cell addSubview:iv]; x += width + 4;
        }
        auto* label = [NSTextField labelWithString:title ?: @""];
        label.frame = NSMakeRect(x, 2, std::max<CGFloat>(1, cell.bounds.size.width - x), 18);
        label.autoresizingMask = NSViewWidthSizable;
        label.lineBreakMode = NSLineBreakByTruncatingTail;
        cell.textField = label; [cell addSubview:label];
        return cell;
    }
    NSArray<KKTreeItem*>* children(Node* n, KKTreeItem* item) {
        auto s = get(n);
        if (!s) return @[];
        return item ? item.children : (s->roots ?: @[]);
    }
    void selectionChanged(Node* n) {
        if (!user(n)) return;
        auto s = get(n);
        if (auto* tree = n->as<TreeView>()) {
            auto* outline = (NSOutlineView*)s->control;
            NSInteger index = outline.selectedRow;
            auto* item = index >= 0 ? (KKTreeItem*)[outline itemAtRow:index] : nil;
            treeSelectionChanged(tree, utf8(item.identifier));
        } else if (auto* list = n->as<List>()) {
            int index = int(((NSTableView*)s->control).selectedRow);
            if (index != list->selection()) {
                setSelection(list, index);
                if (auto cb = list->onChange) cb(list);
            }
        }
    }
    void expanded(Node* n, KKTreeItem* item, bool value) {
        if (user(n) && item) treeItemExpanded(n->as<TreeView>(), utf8(item.identifier), value);
    }
    void activated(Node* n) {
        if (!user(n)) return;
        if (auto* tree = n->as<TreeView>()) {
            auto* outline = (NSOutlineView*)get(n)->control;
            NSInteger row = outline.clickedRow;
            if (row >= 0) treeItemActivated(tree, utf8(((KKTreeItem*)[outline itemAtRow:row]).identifier));
        }
    }
    id<NSPasteboardWriting> dragItem(Node* n, KKTreeItem* item) {
        if (!user(n) || !n->as<TreeView>()->onDrop || !item) return nil;
        auto* p = [[NSPasteboardItem alloc] init];
        [p setString:item.identifier forType:dragType()];
        return p;
    }
    NSDragOperation validateDrop(Node* n, id<NSDraggingInfo> info, KKTreeItem* item, NSInteger index) {
        auto s = get(n);
        if (!user(n) || !s || info.draggingSource != s->control || !n->as<TreeView>()->onDrop) return NSDragOperationNone;
        NSString* from = [info.draggingPasteboard stringForType:dragType()];
        if (!from || !s->rows[from]) return NSDragOperationNone;
        if (index == NSOutlineViewDropOnItemIndex) return item && ![item.identifier isEqualToString:from] ? NSDragOperationMove : NSDragOperationNone;
        auto* siblings = children(n, item);
        return siblings.count && index >= 0 && index <= NSInteger(siblings.count) ? NSDragOperationMove : NSDragOperationNone;
    }
    bool acceptDrop(Node* n, id<NSDraggingInfo> info, KKTreeItem* item, NSInteger index) {
        if (validateDrop(n, info, item, index) == NSDragOperationNone) return false;
        auto from = utf8([info.draggingPasteboard stringForType:dragType()]);
        auto where = TreeView::DropPosition::Inside;
        KKTreeItem* target = item;
        if (index != NSOutlineViewDropOnItemIndex) {
            auto* siblings = children(n, item);
            if (index < NSInteger(siblings.count)) { target = siblings[index]; where = TreeView::DropPosition::Before; }
            else { target = siblings.lastObject; where = TreeView::DropPosition::After; }
        }
        if (!target || from == utf8(target.identifier)) return false;
        treeItemDropped(n->as<TreeView>(), from, utf8(target.identifier), where);
        return true;
    }

    static void scrollVisual(ScrollView* view, const W& s) {
        auto size = view->contentSize(); size.maxOf(view->size());
        s->host.frame = NSMakeRect(0, 0, size.x, size.y);
        auto* scroll = (NSScrollView*)s->control;
        [scroll.contentView scrollToPoint:NSMakePoint(view->scrollOffset().x, view->scrollOffset().y)];
        [scroll reflectScrolledClipView:scroll.contentView];
    }
    void scrolled(Node* n) {
        if (!user(n)) return;
        auto s = get(n);
        n->as<ScrollView>()->setScrollOffset(point(((NSScrollView*)s->control).contentView.bounds.origin));
    }

    static Key key(NSEvent* e) {
        switch (e.keyCode) {
        case 36: case 76: return Key::Enter;
        case 53: return Key::Escape;
        case 48: return Key::Tab;
        case 51: return Key::Backspace;
        case 117: return Key::Delete;
        case 123: return Key::Left;
        case 124: return Key::Right;
        case 125: return Key::Down;
        case 126: return Key::Up;
        default: break;
        }
        auto* chars = e.charactersIgnoringModifiers.uppercaseString;
        if (chars.length == 1) {
            auto c = [chars characterAtIndex:0];
            if (c >= 'A' && c <= 'Z') return Key(int(Key::A) + int(c - 'A'));
        }
        return Key::Unknown;
    }
    Node* nodeForView(NSView* v, NSWindow* window) {
        // NSTextField and NSComboBox use a shared field editor, not a child.
        if (v && [v isKindOfClass:NSTextView.class] && ((NSTextView*)v).isFieldEditor)
            for (auto& [n, s] : widgets)
                if ([s->control isKindOfClass:NSControl.class] && s->control.window == window &&
                    [(NSControl*)s->control currentEditor] == (NSText*)v) return n;
        for (NSView* current = v; current; current = current.superview)
            for (auto& [n, s] : widgets)
                if (s->control == current || s->outer == current || s->host == current) return n;
        auto* kk = (KKWindow*)window;
        return kk.node;
    }
    bool event(KKWindow* win, NSEvent* e) {
        if (!live(win.node)) return false;
        auto type = e.type;
        if (type == NSEventTypeKeyDown || type == NSEventTypeKeyUp) {
            auto* responder = win.firstResponder;
            auto* source = nodeForView([responder isKindOfClass:NSView.class] ? (NSView*)responder : nil, win);
            if (!user(source) || source->is<HtmlView>()) return false;
            Node::KeyInput k;
            k.key = key(e); k.pressed = type == NSEventTypeKeyDown; k.scancode = e.keyCode;
            auto flags = e.modifierFlags;
            k.holdLCtrl = flags & (NSEventModifierFlagControl | NSEventModifierFlagCommand);
            k.holdLShift = flags & NSEventModifierFlagShift; k.holdAlt = flags & NSEventModifierFlagOption;
            k.text = utf8(e.characters);
            if (dispatchKey(source, k) || !live(source)) return true;
            if (k.pressed)
                if (auto* combo = source->as<ComboBox>(); combo && combo->editable) {
                    if (k.key == Key::Enter) { comboCommit(combo, true); return true; }
                    if (k.key == Key::Escape) { comboCancel(combo); return true; }
                }
            return false;
        }
        MouseInput m;
        switch (type) {
        case NSEventTypeLeftMouseDown: case NSEventTypeRightMouseDown: case NSEventTypeOtherMouseDown:
            m.action = e.clickCount > 1 ? Action::DoubleClick : Action::Press; m.button = int(e.buttonNumber) + 1; break;
        case NSEventTypeLeftMouseUp: case NSEventTypeRightMouseUp: case NSEventTypeOtherMouseUp:
            m.action = Action::Release; m.button = int(e.buttonNumber) + 1; break;
        case NSEventTypeLeftMouseDragged: case NSEventTypeRightMouseDragged: case NSEventTypeOtherMouseDragged:
        case NSEventTypeMouseMoved: m.action = Action::Move; break;
        case NSEventTypeScrollWheel: m.action = Action::Wheel; break;
        default: return false;
        }
        auto* root = win.contentView;
        auto p = [root convertPoint:e.locationInWindow fromView:nil];
        auto* source = captured && live(captured) ? static_cast<Node*>(captured) : nodeForView([root hitTest:p], win);
        if (!user(source) || source->is<HtmlView>()) return false;
        auto s = get(source);
        auto* view = s->control ?: s->outer;
        NSPoint screen = [win convertPointToScreen:e.locationInWindow];
        NSPoint local = [view convertPoint:[view.window convertPointFromScreen:screen] fromView:nil];
        if (!view.isFlipped) local.y = view.bounds.size.height - local.y;
        m.position = point(local); m.screenPosition = kkScreen(screen);
        m.buttonBits = int(NSEvent.pressedMouseButtons & 31);
        auto flags = e.modifierFlags;
        m.ctrl = flags & (NSEventModifierFlagControl | NSEventModifierFlagCommand);
        m.shift = flags & NSEventModifierFlagShift; m.alt = flags & NSEventModifierFlagOption;
        if (m.action == Action::Wheel) {
            CGFloat factor = e.hasPreciseScrollingDeltas ? 1 : 120;
            m.wheelDelta = {int(std::lround(e.scrollingDeltaX * factor)), int(std::lround(e.scrollingDeltaY * factor))};
        }
        if (dispatchMouse(source, m) || !live(source)) return true;
        if (auto* tree = source->as<TreeView>(); tree && m.action == Action::Press && m.button == 1 && (m.ctrl || m.shift) && tree->onModifiedClick) {
            auto* outline = (NSOutlineView*)view;
            auto row = [outline rowAtPoint:[outline convertPoint:e.locationInWindow fromView:nil]];
            if (row >= 0) {
                treeModifiedClick(tree, utf8(((KKTreeItem*)[outline itemAtRow:row]).identifier), m.ctrl, m.shift);
                return true;
            }
        }
        return false;
    }
    void paint(NativeView* view) {
        if (!live(view)) return;
        view->nativePaintContext = (void*)NSGraphicsContext.currentContext.CGContext;
        if (auto cb = view->onPaint) cb(view);
        if (live(view)) view->nativePaintContext = nullptr;
    }
    void leave(NativeView* view) {
        if (!user(view)) return;
        MouseInput m; m.action = Action::Leave;
        dispatchMouse(view, m);
    }
    void paintGL(OpenGLView* view) {
        if (!live(view)) return;
        try {
            makeGLCurrent(view);
            if (!live(view)) return;
            if (auto cb = view->onGLPaint) cb(view);
            if (auto s = get(view)) [((NSOpenGLView*)s->control).openGLContext flushBuffer];
        } catch (const std::exception& e) { NSLog(@"KlickKit OpenGL: %s", e.what()); }
    }

    void geometry(Node* n) {
        auto s = get(n);
        if (!s) return;
        Updating guard(s);
        auto r = n->rect() + n->nativeInsets();
        if (auto* d = n->as<Dialog>()) {
            auto min = d->layoutMinSize(false);
            s->window.contentMinSize = NSMakeSize(std::max(1, min.x), std::max(1, min.y));
            auto size = NSMakeSize(std::max(1, d->size().x), std::max(1, d->size().y));
            if (!NSEqualSizes(s->host.frame.size, size)) [s->window setContentSize:size];
            // Model origin refers to the content area's top left.
            NSPoint requested = cocoaTopLeft(d->rect().origin);
            auto content = [s->window contentRectForFrameRect:s->window.frame];
            NSPoint current = NSMakePoint(NSMinX(content), NSMaxY(content));
            if (std::abs(current.x - requested.x) > .5 || std::abs(current.y - requested.y) > .5) {
                NSRect frame = s->window.frame;
                [s->window setFrameOrigin:NSMakePoint(frame.origin.x + requested.x - current.x,
                                                     frame.origin.y + requested.y - current.y)];
            }
        } else {
            s->outer.frame = NSMakeRect(r.origin.x, r.origin.y, std::max(1, r.size.x), std::max(1, r.size.y));
        }
        if (auto* scroll = n->as<ScrollView>()) scrollVisual(scroll, s);
        if (auto* tabs = n->as<TabControl>()) {
            (void)tabs;
            attachTabHost(s, ((NSTabView*)s->control).selectedTabViewItem);
        }
    }
    void layout(Node* n) {
        if (!get(n)) return;
        auto children = n->childrenTree();
        for (auto* child : children) if (get(child)) geometry(child);
        for (auto* child : children) if (auto s = get(child); s && s->laidOutSize != child->size()) {
            s->laidOutSize = child->size();
            if (child->visible() && child->onResize) { auto callback = child->onResize; callback(child); }
        }
    }
    void windowChanged(Node* n) {
        auto s = get(n);
        if (!s || s->updating || !s->shown) return;
        auto* dialog = n->as<Dialog>();
        auto content = [s->window contentRectForFrameRect:s->window.frame];
        setOrigin(dialog, kkScreen(NSMakePoint(NSMinX(content), NSMaxY(content))));
        auto size = vec(s->host.bounds.size);
        if (size != dialog->size()) { setSize(dialog, size); dialog->updateLayout(true); }
    }
    void lostKey(Node* n) {
        if (!live(n)) return;
        if (captured && live(captured) && captured->parentRoot() == n) {
            auto* view = captured; captured = nullptr;
            MouseInput m; m.action = Action::Cancel; dispatchMouse(view, m);
        }
        if (live(n) && n->is<Bubble>() && n->visible()) closeDialog(n->as<Dialog>());
    }
    static NSScrollView* scroller(NSView* document) {
        auto* scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)];
        scroll.hasVerticalScroller = YES; scroll.hasHorizontalScroller = YES;
        scroll.autohidesScrollers = YES;
        scroll.borderType = NSBezelBorder;
        scroll.documentView = document;
        return scroll;
    }
    static NSOpenGLPixelFormat* pixelFormat(OpenGLView* gl) {
        if (gl->majorVersion > 4 || (gl->majorVersion == 4 && gl->minorVersion > 1))
            throw std::runtime_error("Cocoa supports OpenGL core contexts up to 4.1");
        // Apple's supported core profiles are 3.2 and 4.1 (not 3.3).
        auto profile = gl->majorVersion > 3 || (gl->majorVersion == 3 && gl->minorVersion > 2)
            ? NSOpenGLProfileVersion4_1Core : NSOpenGLProfileVersion3_2Core;
        for (int samples : {std::max(0, gl->samples), 0}) {
            std::vector<NSOpenGLPixelFormatAttribute> attrs {
                NSOpenGLPFAOpenGLProfile, NSOpenGLPixelFormatAttribute(profile),
                NSOpenGLPFADoubleBuffer, NSOpenGLPFAColorSize, 24,
                NSOpenGLPFADepthSize, NSOpenGLPixelFormatAttribute(std::max(0, gl->depthBits)),
                NSOpenGLPFAStencilSize, NSOpenGLPixelFormatAttribute(std::max(0, gl->stencilBits))
            };
            if (samples > 0) {
                attrs.push_back(NSOpenGLPFASampleBuffers); attrs.push_back(1);
                attrs.push_back(NSOpenGLPFASamples); attrs.push_back(NSOpenGLPixelFormatAttribute(samples));
            }
            attrs.push_back(0);
            auto* format = [[NSOpenGLPixelFormat alloc] initWithAttributes:attrs.data()];
            if (format) return format;
        }
        throw std::runtime_error("Cocoa cannot create the requested OpenGL pixel format");
    }

#ifdef KLICKKIT_ENABLE_HTML
    static bool blankHtmlUri(WKWebView* web) {
        NSString* url = web.URL.absoluteString;
        return !url || [url isEqualToString:@"about:blank"] || [url hasPrefix:@"about:blank#"];
    }
    bool supportsHtmlView() const override { return true; }
    void evaluateHtml(HtmlView* node, const W& s, const std::string& script, bool bridge = false) {
        auto weak = std::weak_ptr<Widget>(s);
        auto revision = s->htmlRevision, epoch = s->htmlEpoch;
        [(WKWebView*)s->control evaluateJavaScript:str(script) completionHandler:^(id, NSError* error) {
            auto state = weak.lock();
            if (!state || !native || self().get(node) != state ||
                state->htmlRevision != revision || state->htmlEpoch != epoch) return;
            if (error) {
                if (bridge) self().htmlLoadError(node, revision, utf8(error.localizedDescription));
                else self().htmlScriptError(node, revision, utf8(error.localizedDescription));
            } else if (bridge) self().htmlLoaded(node, revision);
        }];
    }
    void navigateHtml(HtmlView* node) override {
        auto s = get(node);
        if (!s) return;
        auto request = htmlRequest(node);
        auto* web = (WKWebView*)s->control;
        s->htmlNavigation = nil;
        ++s->htmlEpoch;
        s->htmlRevision = request.revision;
        s->htmlInline = !request.isUrl;
        [web stopLoading];
        if (request.isUrl) {
            auto* url = [NSURL URLWithString:str(request.content)];
            if (url && url.scheme) s->htmlNavigation = [web loadRequest:[NSURLRequest requestWithURL:url]];
        } else s->htmlNavigation = [web loadHTMLString:str(request.content) baseURL:nil];
        if (!s->htmlNavigation) htmlLoadError(node, request.revision, "WKWebView could not start navigation");
    }
    void executeHtmlScript(HtmlView* node, const std::string& script) override {
        if (auto s = get(node)) evaluateHtml(node, s, script);
    }
    void htmlStarted(Node* n, WKNavigation* navigation) {
        auto s = get(n);
        if (!s) return;
        auto* node = n->as<HtmlView>();
        if (s->htmlNavigation != navigation) {
            if (!node->ready()) return;
            s->htmlNavigation = navigation;
            s->htmlInline = false;
        }
        ++s->htmlEpoch;
        htmlNavigationStarted(node, s->htmlRevision);
    }
    void htmlFinished(Node* n, WKNavigation* navigation) {
        auto s = get(n);
        if (!s || s->htmlNavigation != navigation) return;
        auto* node = n->as<HtmlView>();
        s->htmlInline = s->htmlInline && blankHtmlUri((WKWebView*)s->control);
        if (s->htmlInline)
            evaluateHtml(node, s, "window.klickkit = Object.freeze({postMessage: value => window.webkit.messageHandlers.klickkit.postMessage(String(value))}); void 0;", true);
        else htmlLoaded(node, s->htmlRevision);
    }
    void htmlFailed(Node* n, WKNavigation* navigation, NSError* error) {
        auto s = get(n);
        if (!s || s->htmlNavigation != navigation) return;
        ++s->htmlEpoch;
        s->htmlNavigation = nil;
        htmlLoadError(n->as<HtmlView>(), s->htmlRevision, utf8(error.localizedDescription));
    }
    void htmlReceived(Node* n, WKScriptMessage* message) {
        auto s = get(n);
        if (!s || !s->htmlInline || !blankHtmlUri((WKWebView*)s->control) ||
            !message.frameInfo.mainFrame || ![message.body isKindOfClass:NSString.class]) return;
        htmlMessage(n->as<HtmlView>(), s->htmlRevision, utf8((NSString*)message.body));
    }
#endif
    bool createNode(Node* n) override {
        @autoreleasepool {
            auto s = std::make_shared<Widget>();
            s->bridge = [[KKBridge alloc] init]; s->bridge.node = n;
            Insets insets {};
            NSRect frame = NSMakeRect(0, 0, 100, 60);
            if (n->is<Dialog>()) {
                NSWindowStyleMask style = n->is<Bubble>() ? NSWindowStyleMaskBorderless :
                    NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
                auto* window = [[KKWindow alloc] initWithContentRect:frame styleMask:style backing:NSBackingStoreBuffered defer:NO];
                window.node = n;
                window.releasedWhenClosed = NO; window.acceptsMouseMovedEvents = YES;
                window.delegate = s->bridge;
                s->window = window;
                s->host = s->outer = host();
                window.contentView = s->host;
                if (n->is<Bubble>()) window.level = NSFloatingWindowLevel;
            } else if (auto* tabs = n->as<TabControl>()) {
                auto* tab = [[NSTabView alloc] initWithFrame:frame];
                s->outer = s->control = tab; s->host = host();
                tab.delegate = s->bridge;
                tabItems(tabs, s);
                insets = {36, 10, 10, 10};
            } else if (n->is<ScrollView>()) {
                s->host = host(); s->outer = s->control = scroller(s->host);
                auto* scroll = (NSScrollView*)s->outer;
                scroll.contentView.postsBoundsChangedNotifications = YES;
                [[NSNotificationCenter defaultCenter] addObserver:s->bridge selector:@selector(scrolled:) name:NSViewBoundsDidChangeNotification object:scroll.contentView];
                insets = {2, 2, 16, 16};
            } else if (n->is<Group>()) {
                auto* box = [[NSBox alloc] initWithFrame:frame];
                box.title = str(n->text()); box.contentViewMargins = NSMakeSize(5, 5);
                s->host = host(); box.contentView = s->host; s->outer = box;
                insets = {metrics.y + 10, 8, 8, 8};
            } else if (n->is<Container>()) {
                s->outer = s->host = host();
#ifdef KLICKKIT_ENABLE_HTML
            } else if (n->is<HtmlView>()) {
                auto* config = [[WKWebViewConfiguration alloc] init];
                [config.userContentController addScriptMessageHandler:s->bridge name:@"klickkit"];
                auto* web = [[WKWebView alloc] initWithFrame:frame configuration:config];
                web.navigationDelegate = s->bridge;
                web.UIDelegate = s->bridge;
                s->outer = web;
#endif
            } else if (auto* gl = n->as<OpenGLView>()) {
                auto* canvas = [[KKGLCanvas alloc] initWithFrame:frame pixelFormat:pixelFormat(gl)];
                if (!canvas) return false;
                canvas.node = gl; canvas.wantsBestResolutionOpenGLSurface = YES; s->outer = canvas;
            } else if (auto* view = n->as<NativeView>()) {
                auto* canvas = [[KKCanvas alloc] initWithFrame:frame];
                canvas.node = view; s->outer = canvas;
            } else if (auto* sep = n->as<Separator>()) {
                auto* box = [[NSBox alloc] initWithFrame:frame];
                box.boxType = NSBoxSeparator; s->outer = box;
                if (sep->axis() == Separator::Axis::Vertical) box.frame = NSMakeRect(0, 0, 1, 60);
            } else if (n->is<Label>()) {
                auto* label = [NSTextField wrappingLabelWithString:str(n->text())];
                label.lineBreakMode = NSLineBreakByWordWrapping; s->outer = label;
            } else if (auto* b = n->as<CheckBox>()) {
                auto* button = [NSButton checkboxWithTitle:str(n->text()) target:s->bridge action:@selector(clicked:)];
                button.allowsMixedState = b->threeState(); s->outer = button;
                insets = {4, 4, 4, 4};
            } else if (n->is<Button>()) {
                auto* button = [NSButton buttonWithTitle:str(n->text()) target:s->bridge action:@selector(clicked:)];
                s->outer = button; insets = {5, 6, 5, 6};
            } else if (auto* text = n->as<Text>()) {
                if (text->multiline) {
                    auto* view = [[NSTextView alloc] initWithFrame:frame];
                    view.delegate = s->bridge; view.richText = NO;
                    view.verticallyResizable = YES; view.horizontallyResizable = NO;
                    view.autoresizingMask = NSViewWidthSizable;
                    view.textContainer.widthTracksTextView = YES;
                    s->control = view; s->outer = scroller(view);
                    ((NSScrollView*)s->outer).hasHorizontalScroller = NO;
                } else {
                    auto* field = [[NSTextField alloc] initWithFrame:frame];
                    field.delegate = s->bridge; s->outer = field;
                }
                insets = {5, 6, 5, 6};
            } else if (auto* combo = n->as<ComboBox>()) {
                if (combo->editable) {
                    auto* c = [[NSComboBox alloc] initWithFrame:frame];
                    c.delegate = s->bridge; c.usesDataSource = NO; c.completes = NO; s->outer = c;
                } else {
                    auto* popup = [[NSPopUpButton alloc] initWithFrame:frame pullsDown:NO];
                    popup.target = s->bridge; popup.action = @selector(clicked:); s->outer = popup;
                }
                insets = {4, 6, 4, 6};
            } else if (n->is<TreeView>() || n->is<List>()) {
                NSTableView* table = n->is<TreeView>() ? [[NSOutlineView alloc] initWithFrame:frame] : [[NSTableView alloc] initWithFrame:frame];
                auto* column = [[NSTableColumn alloc] initWithIdentifier:@"text"];
                [table addTableColumn:column];
                table.headerView = nil; table.rowHeight = std::max(22, metrics.y + 4);
                table.allowsEmptySelection = YES; table.allowsMultipleSelection = NO;
                table.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
                column.resizingMask = NSTableColumnAutoresizingMask;
                table.delegate = s->bridge; table.dataSource = s->bridge;
                table.target = s->bridge; table.doubleAction = @selector(activated:);
                if (n->is<TreeView>()) {
                    auto* outline = (NSOutlineView*)table;
                    outline.outlineTableColumn = column;
                    [outline registerForDraggedTypes:@[dragType()]];
                    [outline setDraggingSourceOperationMask:NSDragOperationMove forLocal:YES];
                }
                s->outer = scroller(table); ((NSScrollView*)s->outer).hasHorizontalScroller = NO;
                s->control = table; insets = {2, 2, 2, 2};
            } else return false;
            if (!s->control) s->control = s->outer;
            widgets.emplace(n, s);
            n->nativeWnd = s->window ? (__bridge void*)s->window : (__bridge void*)s->outer;
            setNativeInsets(n, insets);
            if (n->parent()) {
                auto parent = get(n->parent());
                if (!parent || !parent->host) { destroyNode(n); return false; }
                [parent->host addSubview:s->outer];
            }
            s->outer.hidden = !n->visible(false) && !n->is<Dialog>();
            {
                Updating guard(s);
                if (auto* b = n->as<Button>()) buttonVisual(b, s);
                if (auto* b = n->as<CheckBox>()) checkVisual(b, s);
                if (auto* l = n->as<List>()) listItems(l, s);
                update(n, UM_Text); update(n, UM_Enabled); update(n, UM_Tooltip);
            }
            geometry(n);
            return true;
        }
    }
    bool destroyNode(Node* n) override {
        @autoreleasepool {
            auto s = get(n);
            if (!s) return true;
            if (captured == n) captured = nullptr;
            [s->timer invalidate]; s->timer = nil;
            [[NSNotificationCenter defaultCenter] removeObserver:s->bridge];
            s->bridge.node = nullptr;
#ifdef KLICKKIT_ENABLE_HTML
            if ([s->control isKindOfClass:WKWebView.class]) {
                auto* web = (WKWebView*)s->control;
                web.navigationDelegate = nil;
                web.UIDelegate = nil;
                [web.configuration.userContentController removeScriptMessageHandlerForName:@"klickkit"];
                [web stopLoading];
                ++s->htmlEpoch;
                s->htmlNavigation = nil;
            }
#endif
            if ([s->control isKindOfClass:KKCanvas.class]) ((KKCanvas*)s->control).node = nullptr;
            if ([s->control isKindOfClass:KKGLCanvas.class]) ((KKGLCanvas*)s->control).node = nullptr;
            if (s->window) {
                if (s->modal) [NSApp stopModal];
                ((KKWindow*)s->window).node = nullptr;
                s->window.delegate = nil; [s->window orderOut:nil]; [s->window close];
            } else [s->outer removeFromSuperview];
            for (auto it = modeless.begin(); it != modeless.end();) {
                if (static_cast<Node*>(*it) == n) it = modeless.erase(it); else ++it;
            }
            widgets.erase(n); n->nativeWnd = nullptr;
            return true;
        }
    }

    Node* showDialog(Dialog* d, bool modal) override {
        @autoreleasepool {
            auto s = get(d);
            if (!s) return nullptr;
            auto* caller = NSApp.keyWindow;
            auto* previous = caller.firstResponder;
            auto* win = s->window;
            d->updateLayout(true);
            if (modal && !d->is<Bubble>()) {
                auto* screen = caller.screen ?: NSScreen.mainScreen;
                auto work = screen.visibleFrame;
                auto frame = win.frame;
                [win setFrameOrigin:NSMakePoint(NSMinX(work) + std::max<CGFloat>(0, (work.size.width - frame.size.width) / 2),
                    NSMaxY(work) - std::max<CGFloat>(0, (work.size.height - frame.size.height) / 2) - frame.size.height)];
                auto content = [win contentRectForFrameRect:win.frame];
                setOrigin(d, kkScreen(NSMakePoint(NSMinX(content), NSMaxY(content))));
            }
            if (auto* def = d->defaultButton(); def && get(def))
                win.defaultButtonCell = (NSButtonCell*)((NSButton*)get(def)->control).cell;
            s->shown = true;
            [win makeKeyAndOrderFront:nil];
            [NSApp activateIgnoringOtherApps:YES];
            if (auto* f = d->initialFocus()) focus(f);
            if (modal && !d->is<Bubble>()) {
                ++loopDepth;
                s->modal = true;
                if (s->shown) [NSApp runModalForWindow:win];
                s->modal = false;
                --loopDepth;
            } else if (modal || !loopDepth) {
                if (!modal) modeless.insert(d);
                ++loopDepth;
                while (modal ? s->shown : !modeless.empty()) {
                    @autoreleasepool {
                        // A bounded wait means a timer can close the last window
                        // without requiring a second input event.
                        auto* e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.05]
                            inMode:NSDefaultRunLoopMode dequeue:YES];
                        if (e) [NSApp sendEvent:e];
                        [NSApp updateWindows];
                    }
                }
                --loopDepth;
            } else modeless.insert(d);
            if (modal && !d->is<Bubble>() && caller.isVisible) {
                [caller makeKeyAndOrderFront:nil];
                if (previous) [caller makeFirstResponder:previous];
            }
            return d->result;
        }
    }
    void closeDialog(Dialog* d) override {
        auto s = get(d);
        if (!s || !s->shown || !d->doesClose()) return;
        s->shown = false;
        if (s->modal) [NSApp stopModal];
        d->setVisible(false);
        modeless.erase(d);
    }
    void update(Node* n, Mask mask) override {
        auto s = get(n);
        if (!s) return;
        @autoreleasepool {
            Updating guard(s);
            switch (mask) {
            case UM_Visible:
                if (s->window) { if (!n->visible(false)) [s->window orderOut:nil]; }
                else s->outer.hidden = !n->visible(false);
                break;
            case UM_Enabled:
                if ([s->control isKindOfClass:NSControl.class]) ((NSControl*)s->control).enabled = n->enabled();
                else if ([s->control isKindOfClass:NSTextView.class]) {
                    ((NSTextView*)s->control).editable = n->enabled(); ((NSTextView*)s->control).selectable = n->enabled();
                }
                break;
            case UM_Layout: case UM_Size: layout(n); break;
            case UM_Tooltip: s->outer.toolTip = n->tooltip().empty() ? nil : str(n->tooltip()); break;
            case UM_Text:
                if (s->window) s->window.title = str(n->text());
                else if (n->is<Group>()) ((NSBox*)s->outer).title = str(n->text());
                else if (n->is<Label>()) ((NSTextField*)s->control).stringValue = str(n->text());
                else if (n->is<CheckBox>()) ((NSButton*)s->control).title = str(n->text());
                else if (auto* b = n->as<Button>()) buttonVisual(b, s);
                else if (auto* t = n->as<Text>()) {
                    if (t->multiline) ((NSTextView*)s->control).string = str(t->text());
                    else ((NSTextField*)s->control).stringValue = str(t->text());
                } else if (auto* c = n->as<ComboBox>(); c && c->editable) ((NSComboBox*)s->control).stringValue = str(c->text());
                break;
            // macOS has an application (Dock) icon rather than a title-bar icon
            // per window; use the dialog's supplied icon for the application.
            case UM_Icon:
                if (auto* d = n->as<Dialog>(); d && !d->icon().pixels().empty()) NSApp.applicationIconImage = image(d->icon());
                break;
            case UM_Image: case UM_ButtonIcon: case UM_ButtonCheck:
                if (auto* b = n->as<Button>()) buttonVisual(b, s);
                break;
            case UM_Check: checkVisual(n->as<CheckBox>(), s); break;
            case UM_Items:
                if (auto* t = n->as<TabControl>()) tabItems(t, s);
                else if (auto* l = n->as<List>()) listItems(l, s);
                break;
            case UM_Selection:
                if (auto* t = n->as<TabControl>()) tabSelection(t, s);
                else if (auto* l = n->as<List>()) listSelection(l, s);
                break;
            case UM_SelectionLock: break; // NSTabViewDelegate vetoes user changes.
            case UM_Scroll: scrollVisual(n->as<ScrollView>(), s); break;
            case UM_TreeItems: treeItems(n->as<TreeView>(), s); break;
            case UM_TreeSelection: case UM_TreeExpansion: treeState(n->as<TreeView>(), s); break;
            default: break;
            }
        }
    }
    void invalidate(NativeView* view) override { if (auto s = get(view)) [s->control setNeedsDisplay:YES]; }
    void captureMouse(NativeView* view) override { if (get(view)) captured = view; }
    void releaseMouse(NativeView* view) override { if (captured == view) captured = nullptr; }
    void focus(Node* n) override {
        if (auto s = get(n); s && n->visible() && n->enabled()) [s->control.window makeFirstResponder:s->control];
    }
    void setTimer(NativeView* view, unsigned ms) override {
        auto s = get(view); if (!s) return;
        [s->timer invalidate]; s->timer = nil;
        if (!ms) return;
        s->timer = [NSTimer timerWithTimeInterval:double(ms) / 1000 repeats:YES block:^(NSTimer*) {
            if (live(view)) if (auto cb = view->onTimer) cb(view);
        }];
        [NSRunLoop.mainRunLoop addTimer:s->timer forMode:NSRunLoopCommonModes];
        [NSRunLoop.mainRunLoop addTimer:s->timer forMode:NSModalPanelRunLoopMode];
    }
    void makeGLCurrent(OpenGLView* view) override {
        auto s = get(view);
        if (!s) throw std::runtime_error("Cocoa OpenGLView has no context");
        auto* canvas = (NSOpenGLView*)s->control;
        auto* context = canvas.openGLContext;
        if (!context) throw std::runtime_error("Cocoa failed to initialize an OpenGL context");
        [context makeCurrentContext]; [context update];
        auto bounds = [canvas convertRectToBacking:canvas.bounds];
        glViewport(0, 0, GLsizei(bounds.size.width), GLsizei(bounds.size.height));
        if (!s->glInitialized) {
            GLint depth = 0, stencil = 0, samples = 0;
            auto* format = canvas.pixelFormat;
            auto screen = context.currentVirtualScreen;
            [format getValues:&depth forAttribute:NSOpenGLPFADepthSize forVirtualScreen:screen];
            [format getValues:&stencil forAttribute:NSOpenGLPFAStencilSize forVirtualScreen:screen];
            [format getValues:&samples forAttribute:NSOpenGLPFASamples forVirtualScreen:screen];
            if (depth < view->depthBits || stencil < view->stencilBits)
                throw std::runtime_error("Cocoa OpenGL context lacks requested depth/stencil bits");
            setActualSamples(view, samples); s->glInitialized = true;
            if (auto cb = view->onGLInit) cb(view);
        }
    }
    void destroyGL(OpenGLView* view) noexcept override {
        auto s = get(view);
        if (!s || !s->glInitialized) return;
        s->glInitialized = false;
        auto* context = ((NSOpenGLView*)s->control).openGLContext;
        [context makeCurrentContext];
        try { if (auto cb = view->onGLDestroy) cb(view); } catch (...) {}
        [NSOpenGLContext clearCurrentContext];
    }
    void* glProcAddress(const char* name) override { return name ? dlsym(RTLD_DEFAULT, name) : nullptr; }

    static void initialPath(NSSavePanel* panel, const std::string& path, bool save) {
        if (path.empty()) return;
        BOOL directory = NO;
        auto* value = str(path);
        if ([[NSFileManager defaultManager] fileExistsAtPath:value isDirectory:&directory] && directory)
            panel.directoryURL = [NSURL fileURLWithPath:value isDirectory:YES];
        else {
            panel.directoryURL = [NSURL fileURLWithPath:value.stringByDeletingLastPathComponent isDirectory:YES];
            if (save) panel.nameFieldStringValue = value.lastPathComponent;
        }
    }
    std::optional<std::string> chooseFile(const FileDialog& f, Node*) override {
        @autoreleasepool {
            bool save = f.mode == FileDialog::Mode::Save;
            NSSavePanel* panel = save ? [NSSavePanel savePanel] : [NSOpenPanel openPanel];
            if (!save) {
                auto* open = (NSOpenPanel*)panel;
                open.canChooseFiles = YES; open.canChooseDirectories = NO; open.allowsMultipleSelection = NO;
            }
            if (!f.title.empty()) panel.title = str(f.title);
            initialPath(panel, f.initialPath, save);
            auto* extensions = [NSMutableArray<NSString*> array];
            bool allowAll = f.filters.empty();
            for (auto& filter : f.filters)
                for (NSString* pattern in [str(filter.pattern) componentsSeparatedByString:@";"]) {
                    if ([pattern hasPrefix:@"*."] && pattern.length > 2 && ![pattern containsString:@"?"] &&
                        ![[pattern substringFromIndex:2] containsString:@"*"]) [extensions addObject:[pattern substringFromIndex:2]];
                    else allowAll = true;
                }
            if (!allowAll && extensions.count) panel.allowedFileTypes = extensions;
            if ([panel runModal] != NSModalResponseOK || !panel.URL) return std::nullopt;
            auto path = utf8(panel.URL.path);
            if (save && !f.defaultExtension.empty() && panel.URL.pathExtension.length == 0)
                path += (f.defaultExtension.front() == '.' ? "" : ".") + f.defaultExtension;
            return path;
        }
    }
    std::optional<std::string> chooseFolder(const FolderDialog& f, Node*) override {
        @autoreleasepool {
            auto* open = [NSOpenPanel openPanel];
            open.canChooseFiles = NO; open.canChooseDirectories = YES; open.allowsMultipleSelection = NO;
            if (!f.title.empty()) open.title = str(f.title);
            initialPath(open, f.initialPath, false);
            if ([open runModal] != NSModalResponseOK || !open.URL) return std::nullopt;
            return utf8(open.URL.path);
        }
    }
};
} // namespace

@implementation KKWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
- (void)sendEvent:(NSEvent*)e {
    if (!_node || !CocoaBackend::self().event(self, e)) [super sendEvent:e];
}
@end
@implementation KKCanvas
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
- (void)drawRect:(NSRect)dirty {
    [[NSColor controlBackgroundColor] setFill]; NSRectFill(dirty);
    if (_node) CocoaBackend::self().paint(_node);
}
- (void)resetCursorRects {
    [super resetCursorRects];
    if (!_node) return;
    NSCursor* cursor = nil;
    switch (_node->cursor) {
    case NativeView::Cursor::Arrow: cursor = NSCursor.arrowCursor; break;
    case NativeView::Cursor::ResizeHorizontal: cursor = NSCursor.resizeLeftRightCursor; break;
    case NativeView::Cursor::ResizeVertical: cursor = NSCursor.resizeUpDownCursor; break;
    default: break;
    }
    if (cursor) [self addCursorRect:self.bounds cursor:cursor];
}
- (void)updateTrackingAreas {
    for (NSTrackingArea* area in self.trackingAreas) if (area.owner == self) [self removeTrackingArea:area];
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingMouseEnteredAndExited | NSTrackingInVisibleRect | NSTrackingActiveInKeyWindow
        owner:self userInfo:nil]];
    [super updateTrackingAreas];
}
- (void)mouseExited:(NSEvent*)e { if (_node) CocoaBackend::self().leave(_node); }
@end
@implementation KKGLCanvas
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
- (void)drawRect:(NSRect)dirty { if (_node) CocoaBackend::self().paintGL(_node); }
@end
@implementation KKBridge
#ifdef KLICKKIT_ENABLE_HTML
- (void)webView:(WKWebView*)web didStartProvisionalNavigation:(WKNavigation*)navigation {
    if (_node) CocoaBackend::self().htmlStarted(_node, navigation);
}
- (void)webView:(WKWebView*)web didFinishNavigation:(WKNavigation*)navigation {
    if (_node) CocoaBackend::self().htmlFinished(_node, navigation);
}
- (void)webView:(WKWebView*)web didFailNavigation:(WKNavigation*)navigation withError:(NSError*)error {
    if (_node) CocoaBackend::self().htmlFailed(_node, navigation, error);
}
- (void)webView:(WKWebView*)web didFailProvisionalNavigation:(WKNavigation*)navigation withError:(NSError*)error {
    if (_node) CocoaBackend::self().htmlFailed(_node, navigation, error);
}
- (void)userContentController:(WKUserContentController*)controller didReceiveScriptMessage:(WKScriptMessage*)message {
    if (_node) CocoaBackend::self().htmlReceived(_node, message);
}
- (WKWebView*)webView:(WKWebView*)web createWebViewWithConfiguration:(WKWebViewConfiguration*)configuration
    forNavigationAction:(WKNavigationAction*)action windowFeatures:(WKWindowFeatures*)features {
    return nil;
}
#endif
- (BOOL)windowShouldClose:(NSWindow*)sender {
    if (CocoaBackend::live(_node)) CocoaBackend::self().closeDialog(_node->as<Dialog>());
    return NO;
}
- (void)windowDidResize:(NSNotification*)n { CocoaBackend::self().windowChanged(_node); }
- (void)windowDidMove:(NSNotification*)n { CocoaBackend::self().windowChanged(_node); }
- (void)windowDidResignKey:(NSNotification*)n { CocoaBackend::self().lostKey(_node); }
- (void)clicked:(id)sender { CocoaBackend::self().clicked(_node); }
- (void)activated:(id)sender { CocoaBackend::self().activated(_node); }
- (void)scrolled:(NSNotification*)n { CocoaBackend::self().scrolled(_node); }
- (void)controlTextDidChange:(NSNotification*)n { CocoaBackend::self().textChanged(_node); }
- (void)textDidChange:(NSNotification*)n { CocoaBackend::self().textChanged(_node); }
- (void)comboBoxSelectionDidChange:(NSNotification*)n { CocoaBackend::self().comboSelected(_node); }
- (void)controlTextDidEndEditing:(NSNotification*)n { CocoaBackend::self().comboEnded(_node); }
- (BOOL)tabView:(NSTabView*)view shouldSelectTabViewItem:(NSTabViewItem*)item {
    return !CocoaBackend::live(_node) || CocoaBackend::self().allowTab(_node);
}
- (void)tabView:(NSTabView*)view didSelectTabViewItem:(NSTabViewItem*)item { CocoaBackend::self().selectedTab(_node, item); }
- (NSInteger)numberOfRowsInTableView:(NSTableView*)view {
    if (!CocoaBackend::live(_node)) return 0;
    if (auto* list = _node->as<List>()) return NSInteger(list->items().size());
    return 0;
}
- (NSView*)tableView:(NSTableView*)view viewForTableColumn:(NSTableColumn*)column row:(NSInteger)row {
    if (!CocoaBackend::live(_node)) return nil;
    auto* list = _node->as<List>();
    return list && row >= 0 && row < NSInteger(list->items().size()) ? CocoaBackend::cell(str(list->items()[row]), nil) : nil;
}
- (void)tableViewSelectionDidChange:(NSNotification*)n { CocoaBackend::self().selectionChanged(_node); }
- (NSInteger)outlineView:(NSOutlineView*)view numberOfChildrenOfItem:(id)item {
    return CocoaBackend::self().children(_node, (KKTreeItem*)item).count;
}
- (BOOL)outlineView:(NSOutlineView*)view isItemExpandable:(id)item {
    return CocoaBackend::self().children(_node, (KKTreeItem*)item).count > 0;
}
- (id)outlineView:(NSOutlineView*)view child:(NSInteger)index ofItem:(id)item {
    auto* children = CocoaBackend::self().children(_node, (KKTreeItem*)item);
    return index >= 0 && index < NSInteger(children.count) ? children[index] : nil;
}
- (NSView*)outlineView:(NSOutlineView*)view viewForTableColumn:(NSTableColumn*)column item:(id)item {
    auto* row = (KKTreeItem*)item;
    return CocoaBackend::cell(row.title, row.icon);
}
- (void)outlineViewSelectionDidChange:(NSNotification*)n { CocoaBackend::self().selectionChanged(_node); }
- (void)outlineViewItemDidExpand:(NSNotification*)n { CocoaBackend::self().expanded(_node, n.userInfo[@"NSObject"], true); }
- (void)outlineViewItemDidCollapse:(NSNotification*)n { CocoaBackend::self().expanded(_node, n.userInfo[@"NSObject"], false); }
- (id<NSPasteboardWriting>)outlineView:(NSOutlineView*)view pasteboardWriterForItem:(id)item {
    return CocoaBackend::self().dragItem(_node, (KKTreeItem*)item);
}
- (NSDragOperation)outlineView:(NSOutlineView*)view validateDrop:(id<NSDraggingInfo>)info proposedItem:(id)item proposedChildIndex:(NSInteger)index {
    return CocoaBackend::self().validateDrop(_node, info, (KKTreeItem*)item, index);
}
- (BOOL)outlineView:(NSOutlineView*)view acceptDrop:(id<NSDraggingInfo>)info item:(id)item childIndex:(NSInteger)index {
    return CocoaBackend::self().acceptDrop(_node, info, (KKTreeItem*)item, index);
}
@end

bool KK::InitNativeBackend() {
    static CocoaBackend backend;
    if (!backend.start()) return false;
    KK::native = &backend;
    return true;
}
