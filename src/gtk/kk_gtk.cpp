#include "klickkit_extra.h"
#include <gtk/gtk.h>
#ifdef KLICKKIT_ENABLE_HTML
#include <webkit2/webkit2.h>
#endif
#include <epoxy/gl.h>
#include <dlfcn.h>
#include <cstring>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace {
// KlickKit, not GTK's requisition of the previous layout, determines the
// size of containers. Otherwise GtkFixed prevents a window shrinking.
struct KKFixed { GtkFixed parent; };
struct KKFixedClass { GtkFixedClass parent; };
G_DEFINE_TYPE(KKFixed, kk_fixed, GTK_TYPE_FIXED)
void kk_fixed_class_init(KKFixedClass* klass) {
    auto* widget = GTK_WIDGET_CLASS(klass);
    widget->get_preferred_width = widget->get_preferred_height =
        +[](GtkWidget*, gint* minimum, gint* natural) { *minimum = *natural = 1; };
}
void kk_fixed_init(KKFixed*) {}
GtkWidget* fixed() { return GTK_WIDGET(g_object_new(kk_fixed_get_type(), nullptr)); }

using namespace KK;
using Mask = KlickKitNative::UpdateMask;
using State = CheckBox::State;
using Action = MouseInput::Action;
using Key = Node::KeyInput::Key;

template<class F> void connect(gpointer object, const char* signal, F callback, Node* node,
                               GConnectFlags flags = GConnectFlags(0)) {
    g_signal_connect_data(object, signal, reinterpret_cast<GCallback>(+callback), node, nullptr, flags);
}
GdkPixbuf* pixbuf(const Image& image) {
    if (image.width() <= 0 || image.height() <= 0) return nullptr;
    auto* p = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, image.width(), image.height());
    if (!p) return nullptr;
    auto* bytes = gdk_pixbuf_get_pixels(p);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            auto c = image.getPixel(x, y);
            auto* dst = bytes + y * gdk_pixbuf_get_rowstride(p) + x * 4;
            dst[0] = Image::red(c); dst[1] = Image::green(c);
            dst[2] = Image::blue(c); dst[3] = Image::alpha(c);
        }
    return p;
}
GtkWidget* imageWidget(const Image& image) {
    auto* p = pixbuf(image);
    auto* w = gtk_image_new_from_pixbuf(p);
    if (p) g_object_unref(p);
    return w;
}
struct Widget {
    GtkWidget* outer = nullptr;
    GtkWidget* control = nullptr;
    GtkWidget* host = nullptr; // fixed child coordinate space for containers
    GtkWidget* tabHost = nullptr; // owns a reference independent of notebook pages
    GtkTreeStore* tree = nullptr;
    std::unordered_map<std::string, GtkTreeRowReference*> rows;
    GMainLoop* modal = nullptr;
    guint timer = 0;
    unsigned updating = 0;
    bool glInitialized = false;
    bool shown = false;
    Vec laidOutSize {-1, -1};
    Vec windowSize {-1, -1};
    Vec windowOrigin {-1, -1};
    std::string dragSource;
#ifdef KLICKKIT_ENABLE_HTML
    uint64_t htmlRevision = 0;
    uint64_t htmlEpoch = 0;
    bool htmlInline = false;
    bool htmlFailed = false;
    bool htmlStopping = false;
#endif
    ~Widget() {
        for (auto& [id, row] : rows) gtk_tree_row_reference_free(row);
        if (tree) g_object_unref(tree);
        if (tabHost) g_object_unref(tabHost);
        if (outer) g_object_unref(outer);
    }
};
using W = std::shared_ptr<Widget>;
struct Updating {
    W w;
    explicit Updating(W value) : w(std::move(value)) { ++w->updating; }
    ~Updating() { --w->updating; }
};

class GtkBackend final : public KlickKitNative {
    std::unordered_map<Node*, W> widgets;
    std::unordered_set<Dialog*> modeless;
    NativeView* captured = nullptr;
    GMainLoop* mainLoop = nullptr;
    Vec metrics {8, 16};
    bool initialized = false;
    static GtkBackend& self() { return *static_cast<GtkBackend*>(native); }
    W get(Node* n) {
        auto i = widgets.find(n);
        return i == widgets.end() ? W{} : i->second;
    }
    static bool live(Node* n) { return bool(self().get(n)); }
    static bool user(Node* n) {
        auto w = self().get(n);
        return w && !w->updating && n->enabled() && n->visible();
    }
    static GtkWindow* window(Node* n) {
        if (!n) return nullptr;
        auto w = self().get(n->parentRoot());
        return w && GTK_IS_WINDOW(w->outer) ? GTK_WINDOW(w->outer) : nullptr;
    }

    static bool isRibbonButton(const Node* n) {
        for (auto* parent = n->parent(); parent; parent = parent->parent())
            if (parent->is<TabbedToolbar::Ribbon>()) return true;
        return false;
    }
    static void styleRibbonButton(GtkWidget* widget) {
        auto* context = gtk_widget_get_style_context(widget);
        gtk_style_context_add_class(context, "kk-ribbon-button");
        auto* css = gtk_css_provider_new();
        gtk_css_provider_load_from_data(css,
            "button.kk-ribbon-button { padding: 1px; min-width: 0; min-height: 0; }", -1, nullptr);
        gtk_style_context_add_provider(context, GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        g_object_unref(css);
    }
    static void compactImageSpacing(GtkWidget* widget) {
        // GtkButton arranges image and caption in an internal GtkBox.
        if (GTK_IS_BOX(widget)) gtk_box_set_spacing(GTK_BOX(widget), 1);
        else if (GTK_IS_BIN(widget))
            if (auto* child = gtk_bin_get_child(GTK_BIN(widget))) compactImageSpacing(child);
    }
#ifdef KLICKKIT_ENABLE_HTML
    static bool blankHtmlUri(const char* uri) {
        return !uri || std::string_view(uri) == "about:blank" || std::string_view(uri).starts_with("about:blank#");
    }
    struct HtmlScript {
        std::weak_ptr<Widget> widget;
        HtmlView* node;
        uint64_t revision, epoch;
        bool bridge;
    };
    static void evaluateHtml(const W& w, HtmlView* node, const std::string& script, bool bridge = false) {
        auto* context = new HtmlScript{w, node, w->htmlRevision, w->htmlEpoch, bridge};
        webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(w->control), script.c_str(), -1,
            nullptr, nullptr, nullptr, [](GObject* object, GAsyncResult* result, gpointer data) {
                std::unique_ptr<HtmlScript> request(static_cast<HtmlScript*>(data));
                GError* error = nullptr;
                auto* value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(object), result, &error);
                if (value) g_object_unref(value);
                std::string message = error ? error->message : "";
                if (error) g_error_free(error);
                auto w = request->widget.lock();
                if (!w || !native || self().get(request->node) != w ||
                    w->htmlRevision != request->revision || w->htmlEpoch != request->epoch) return;
                if (!message.empty()) {
                    if (request->bridge) self().htmlLoadError(request->node, request->revision, std::move(message));
                    else self().htmlScriptError(request->node, request->revision, std::move(message));
                } else if (request->bridge) self().htmlLoaded(request->node, request->revision);
            }, context);
    }
    static void htmlChanged(WebKitWebView* web, WebKitLoadEvent event, Node* node) {
        auto w = self().get(node);
        if (!w || w->htmlStopping || !w->htmlRevision) return;
        auto* view = node->as<HtmlView>();
        if (event == WEBKIT_LOAD_STARTED) {
            ++w->htmlEpoch;
            w->htmlFailed = false;
            self().htmlNavigationStarted(view, w->htmlRevision);
        } else if (event == WEBKIT_LOAD_COMMITTED) {
            w->htmlInline = w->htmlInline && blankHtmlUri(webkit_web_view_get_uri(web));
        } else if (event == WEBKIT_LOAD_FINISHED && !w->htmlFailed) {
            w->htmlInline = w->htmlInline && blankHtmlUri(webkit_web_view_get_uri(web));
            if (w->htmlInline)
                evaluateHtml(w, view, "window.klickkit = Object.freeze({postMessage: value => window.webkit.messageHandlers.klickkit.postMessage(String(value))}); void 0;", true);
            else self().htmlLoaded(view, w->htmlRevision);
        }
    }
    static GtkWidget* createHtml(Node* node) {
        auto* manager = webkit_user_content_manager_new();
        auto* widget = webkit_web_view_new_with_user_content_manager(manager);
        connect(manager, "script-message-received::klickkit", [](WebKitUserContentManager*, WebKitJavascriptResult* result, Node* n) {
            auto w = self().get(n);
            if (!w || !w->htmlInline || !blankHtmlUri(webkit_web_view_get_uri(WEBKIT_WEB_VIEW(w->control)))) return;
            auto* value = webkit_javascript_result_get_js_value(result);
            if (!value || !jsc_value_is_string(value)) return;
            auto* chars = jsc_value_to_string(value);
            std::string message = chars ? chars : "";
            g_free(chars);
            self().htmlMessage(n->as<HtmlView>(), w->htmlRevision, std::move(message));
        }, node);
        webkit_user_content_manager_register_script_message_handler(manager, "klickkit");
        g_object_unref(manager);
        connect(widget, "load-changed", htmlChanged, node);
        connect(widget, "load-failed", [](WebKitWebView*, WebKitLoadEvent, gchar*, GError* error, Node* n) -> gboolean {
            auto w = self().get(n);
            if (!w || w->htmlStopping || !w->htmlRevision) return TRUE;
            if (g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED)) return TRUE;
            w->htmlFailed = true;
            self().htmlLoadError(n->as<HtmlView>(), w->htmlRevision, error ? error->message : "WebKitGTK load failed");
            return TRUE;
        }, node);
        // Keep popups inside the embedding application's control.
        connect(widget, "create", [](WebKitWebView*, WebKitNavigationAction*, Node*) -> GtkWidget* { return nullptr; }, node);
        return widget;
    }
#endif

    static void setButtonVisual(Button* b, const W& w) {
        auto* button = GTK_BUTTON(w->control);
        if (auto* box = b->as<ImageBox>()) {
            gtk_button_set_label(button, "");
            gtk_button_set_image(button, imageWidget(box->image()));
        } else {
            gtk_button_set_label(button, b->text().c_str());
            gtk_button_set_image(button, b->icon().pixels().empty() ? nullptr : imageWidget(b->icon()));
            switch (b->iconPosition()) {
            case Button::IconPosition::Left: gtk_button_set_image_position(button, GTK_POS_LEFT); break;
            case Button::IconPosition::Right: gtk_button_set_image_position(button, GTK_POS_RIGHT); break;
            case Button::IconPosition::Above: gtk_button_set_image_position(button, GTK_POS_TOP); break;
            case Button::IconPosition::Below: gtk_button_set_image_position(button, GTK_POS_BOTTOM); break;
            }
        }
        gtk_button_set_always_show_image(button, TRUE);
        if (isRibbonButton(b)) compactImageSpacing(GTK_WIDGET(button));
        if (GTK_IS_TOGGLE_BUTTON(button)) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(button), b->checked());
        if (!b->checkable()) gtk_style_context_remove_class(gtk_widget_get_style_context(w->control), "checked");
    }
    static void checkVisual(CheckBox* b, const W& w) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w->control), b->state() == State::Checked);
        gtk_toggle_button_set_inconsistent(GTK_TOGGLE_BUTTON(w->control), b->state() == State::Mixed);
    }
    static void clicked(GtkButton*, Node* n) {
        if (!user(n)) return;
        auto w = self().get(n);
        if (auto* b = n->as<CheckBox>()) {
            auto next = b->state() == State::Unchecked ? State::Checked :
                (b->state() == State::Checked && b->threeState() ? State::Mixed : State::Unchecked);
            self().setCheckState(b, next);
            { Updating guard(w); checkVisual(b, w); }
            if (auto cb = b->onChange) cb(b);
        } else if (auto* b = n->as<Button>()) {
            self().setButtonChecked(b, !b->checked());
            { Updating guard(w); gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w->control), b->checked()); }
            if (auto cb = b->onClick) cb(b);
        }
    }

    static void textChanged(Node* n) {
        if (!user(n)) return;
        auto w = self().get(n);
        auto* text = n->as<Text>();
        std::string value;
        if (GTK_IS_ENTRY(w->control)) value = gtk_entry_get_text(GTK_ENTRY(w->control));
        else {
            auto* buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->control));
            GtkTextIter a, b;
            gtk_text_buffer_get_bounds(buffer, &a, &b);
            auto* chars = gtk_text_buffer_get_text(buffer, &a, &b, TRUE);
            value = chars; g_free(chars);
        }
        if (value == text->text()) return;
        self().setText(text, value);
        if (auto cb = text->onChange) cb(text);
    }
    static void comboChangedSignal(GtkComboBox* nativeCombo, Node* n) {
        if (!user(n)) return;
        auto* combo = n->as<ComboBox>();
        int index = gtk_combo_box_get_active(nativeCombo);
        if (combo->editable) {
            auto* entry = gtk_bin_get_child(GTK_BIN(nativeCombo));
            std::string value = gtk_entry_get_text(GTK_ENTRY(entry));
            self().comboChanged(combo, index, value);
            if (index >= 0 && live(n)) self().comboCommit(combo);
        } else if (index != combo->selection()) {
            self().setSelection(combo, index);
            if (auto cb = combo->onChange) cb(combo);
        }
    }
    static void listChanged(GtkListBox*, GtkListBoxRow* row, Node* n) {
        if (!user(n)) return;
        auto* list = n->as<List>();
        int index = row ? gtk_list_box_row_get_index(row) : -1;
        if (index == list->selection()) return;
        self().setSelection(list, index);
        if (auto cb = list->onChange) cb(list);
    }
    static void listSelection(List* list, const W& w) {
        if (auto* combo = list->as<ComboBox>()) {
            gtk_combo_box_set_active(GTK_COMBO_BOX(w->control), combo->selection());
            if (combo->editable && combo->selection() < 0)
                gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(w->control))), combo->text().c_str());
        } else {
            gtk_list_box_select_row(GTK_LIST_BOX(w->control),
                gtk_list_box_get_row_at_index(GTK_LIST_BOX(w->control), list->selection()));
        }
    }
    static void listItems(List* list, const W& w) {
        if (list->is<ComboBox>()) {
            auto* combo = GTK_COMBO_BOX_TEXT(w->control);
            gtk_combo_box_text_remove_all(combo);
            for (const auto& item : list->items()) gtk_combo_box_text_append_text(combo, item.c_str());
        } else {
            auto* children = gtk_container_get_children(GTK_CONTAINER(w->control));
            for (auto* l = children; l; l = l->next) gtk_widget_destroy(GTK_WIDGET(l->data));
            g_list_free(children);
            for (const auto& item : list->items()) {
                auto* label = gtk_label_new(item.c_str());
                gtk_label_set_xalign(GTK_LABEL(label), 0);
                gtk_container_add(GTK_CONTAINER(w->control), label);
                gtk_widget_show(label);
                gtk_widget_show(gtk_widget_get_parent(label));
            }
        }
        listSelection(list, w);
    }

    static void attachTabHost(const W& w, int index) {
        auto* book = GTK_NOTEBOOK(w->control);
        auto* page = gtk_notebook_get_nth_page(book, std::max(0, index));
        if (!page || gtk_widget_get_parent(w->host) == page) return;
        if (auto* parent = gtk_widget_get_parent(w->host)) gtk_container_remove(GTK_CONTAINER(parent), w->host);
        gtk_container_add(GTK_CONTAINER(page), w->host);
        gtk_widget_show(w->host);
    }
    static void tabSelection(TabControl* tabs, const W& w) {
        int index = std::max(0, tabs->selection());
        gtk_notebook_set_current_page(GTK_NOTEBOOK(w->control), index);
        attachTabHost(w, index);
    }
    static void tabItems(TabControl* tabs, const W& w) {
        auto* book = GTK_NOTEBOOK(w->control);
        if (auto* parent = gtk_widget_get_parent(w->host)) gtk_container_remove(GTK_CONTAINER(parent), w->host);
        while (gtk_notebook_get_n_pages(book)) gtk_notebook_remove_page(book, 0);
        auto add = [&](const char* title) {
            auto* page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
            auto* label = gtk_label_new(title);
            gtk_notebook_append_page(book, page, label);
            gtk_widget_show(page);
            gtk_widget_show(label);
            gtk_widget_set_sensitive(label, !tabs->selectionLocked());
        };
        for (const auto& title : tabs->items()) add(title.c_str());
        if (tabs->items().empty()) add("");
        gtk_notebook_set_show_tabs(book, !tabs->items().empty());
        tabSelection(tabs, w);
    }
    static void tabSwitched(GtkNotebook*, GtkWidget*, guint index, Node* n) {
        auto w = self().get(n);
        if (!w || w->updating) return;
        auto* tabs = n->as<TabControl>();
        if (tabs->items().empty()) return;
        if (!user(n) || tabs->selectionLocked()) {
            Updating guard(w);
            tabSelection(tabs, w);
            return;
        }
        attachTabHost(w, int(index));
        self().tabSelectionChanged(tabs, int(index));
    }

    enum { TreeId, TreeLabel, TreeIcon, TreeColumns };
    static std::string treeId(GtkTreeModel* model, GtkTreeIter* iter) {
        gchar* value = nullptr;
        gtk_tree_model_get(model, iter, TreeId, &value, -1);
        std::string result = value ? value : "";
        g_free(value);
        return result;
    }
    static std::string treeId(const W& w, GtkTreePath* path) {
        GtkTreeIter iter;
        auto* model = GTK_TREE_MODEL(w->tree);
        return gtk_tree_model_get_iter(model, &iter, path) ? treeId(model, &iter) : "";
    }
    static void treeState(TreeView* tree, const W& w) {
        auto* view = GTK_TREE_VIEW(w->control);
        auto visit = [&](auto&& recurse, const Tree& items) -> void {
            for (const auto& item : items) {
                auto found = w->rows.find(item.id);
                if (found == w->rows.end()) continue;
                auto* path = gtk_tree_row_reference_get_path(found->second);
                if (!path) continue;
                if (tree->isExpanded(item.id)) gtk_tree_view_expand_row(view, path, FALSE);
                else gtk_tree_view_collapse_row(view, path);
                gtk_tree_path_free(path);
                recurse(recurse, item.children);
            }
        };
        visit(visit, tree->items());
        auto* selection = gtk_tree_view_get_selection(view);
        auto i = w->rows.find(tree->selected());
        if (i == w->rows.end()) gtk_tree_selection_unselect_all(selection);
        else if (auto* path = gtk_tree_row_reference_get_path(i->second)) {
            gtk_tree_selection_select_path(selection, path);
            gtk_tree_view_scroll_to_cell(view, path, nullptr, FALSE, 0, 0);
            gtk_tree_path_free(path);
        }
    }
    static void treeItems(TreeView* tree, const W& w) {
        for (auto& [id, row] : w->rows) gtk_tree_row_reference_free(row);
        w->rows.clear();
        gtk_tree_store_clear(w->tree);
        auto visit = [&](auto&& recurse, const Tree& items, GtkTreeIter* parent) -> void {
            for (const auto& item : items) {
                GtkTreeIter iter;
                gtk_tree_store_append(w->tree, &iter, parent);
                auto* icon = pixbuf(item.icon);
                gtk_tree_store_set(w->tree, &iter, TreeId, item.id.c_str(), TreeLabel, item.text.c_str(), TreeIcon, icon, -1);
                if (icon) g_object_unref(icon);
                auto* path = gtk_tree_model_get_path(GTK_TREE_MODEL(w->tree), &iter);
                w->rows[item.id] = gtk_tree_row_reference_new(GTK_TREE_MODEL(w->tree), path);
                gtk_tree_path_free(path);
                recurse(recurse, item.children, &iter);
            }
        };
        visit(visit, tree->items(), nullptr);
        treeState(tree, w);
    }
    static void connectTree(Node* n, const W& w) {
        auto* view = GTK_TREE_VIEW(w->control);
        connect(gtk_tree_view_get_selection(view), "changed", [](GtkTreeSelection* selection, Node* node) {
            if (!user(node)) return;
            GtkTreeModel* model = nullptr; GtkTreeIter iter;
            self().treeSelectionChanged(node->as<TreeView>(),
                gtk_tree_selection_get_selected(selection, &model, &iter) ? treeId(model, &iter) : "");
        }, n);
        connect(view, "row-activated", [](GtkTreeView*, GtkTreePath* path, GtkTreeViewColumn*, Node* node) {
            if (user(node)) self().treeItemActivated(node->as<TreeView>(), treeId(self().get(node), path));
        }, n);
        connect(view, "row-expanded", [](GtkTreeView*, GtkTreeIter*, GtkTreePath* path, Node* node) {
            if (user(node)) self().treeItemExpanded(node->as<TreeView>(), treeId(self().get(node), path), true);
        }, n);
        connect(view, "row-collapsed", [](GtkTreeView*, GtkTreeIter*, GtkTreePath* path, Node* node) {
            if (user(node)) self().treeItemExpanded(node->as<TreeView>(), treeId(self().get(node), path), false);
        }, n);
        // The drag target carries IDs only. Native drag code never mutates
        // the model; the application decides what a drop means.
        GtkTargetEntry target {const_cast<gchar*>("application/x-klickkit-tree-item"), GTK_TARGET_SAME_WIDGET, 0};
        gtk_drag_source_set(w->control, GDK_BUTTON1_MASK, &target, 1, GDK_ACTION_MOVE);
        gtk_drag_dest_set(w->control, GTK_DEST_DEFAULT_ALL, &target, 1, GDK_ACTION_MOVE);
        connect(view, "drag-begin", [](GtkWidget*, GdkDragContext*, Node* node) {
            if (auto s = self().get(node)) s->dragSource = node->as<TreeView>()->selected();
        }, n);
        connect(view, "drag-data-get", [](GtkWidget*, GdkDragContext*, GtkSelectionData* data, guint, guint, Node* node) {
            if (auto s = self().get(node))
                gtk_selection_data_set(data, gtk_selection_data_get_target(data), 8,
                    reinterpret_cast<const guchar*>(s->dragSource.data()), int(s->dragSource.size()));
        }, n);
        connect(view, "drag-data-received", [](GtkWidget* widget, GdkDragContext* context, gint x, gint y,
                                               GtkSelectionData* data, guint, guint time, Node* node) {
            GtkTreePath* path = nullptr; GtkTreeViewDropPosition pos;
            int length = gtk_selection_data_get_length(data);
            auto* bytes = gtk_selection_data_get_data(data);
            if (!user(node) || !bytes || length <= 0 || !gtk_tree_view_get_dest_row_at_pos(GTK_TREE_VIEW(widget), x, y, &path, &pos)) {
                gtk_drag_finish(context, FALSE, FALSE, time); return;
            }
            auto from = std::string(reinterpret_cast<const char*>(bytes), length);
            auto to = treeId(self().get(node), path);
            gtk_tree_path_free(path);
            auto where = pos == GTK_TREE_VIEW_DROP_BEFORE ? TreeView::DropPosition::Before :
                         pos == GTK_TREE_VIEW_DROP_AFTER ? TreeView::DropPosition::After : TreeView::DropPosition::Inside;
            gtk_drag_finish(context, TRUE, FALSE, time);
            self().treeItemDropped(node->as<TreeView>(), from, to, where);
        }, n);
    }

    static void scrollChanged(GtkAdjustment*, Node* n) {
        if (!user(n)) return;
        auto w = self().get(n);
        auto* scroll = GTK_SCROLLED_WINDOW(w->outer);
        n->as<ScrollView>()->setScrollOffset({
            int(gtk_adjustment_get_value(gtk_scrolled_window_get_hadjustment(scroll))),
            int(gtk_adjustment_get_value(gtk_scrolled_window_get_vadjustment(scroll)))});
    }
    static void scrollVisual(ScrollView* view, const W& w) {
        auto size = view->contentSize(); size.maxOf(view->size());
        gtk_widget_set_size_request(w->host, std::max(1, size.x), std::max(1, size.y));
        auto* scroll = GTK_SCROLLED_WINDOW(w->outer);
        gtk_adjustment_set_value(gtk_scrolled_window_get_hadjustment(scroll), view->scrollOffset().x);
        gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(scroll), view->scrollOffset().y);
    }

    static Key key(guint k) {
        k = gdk_keyval_to_upper(k);
        if (k >= GDK_KEY_A && k <= GDK_KEY_Z) return Key(int(Key::A) + int(k - GDK_KEY_A));
        switch (k) {
        case GDK_KEY_Return: case GDK_KEY_KP_Enter: return Key::Enter;
        case GDK_KEY_Escape: return Key::Escape;
        case GDK_KEY_Tab: case GDK_KEY_ISO_Left_Tab: return Key::Tab;
        case GDK_KEY_BackSpace: return Key::Backspace;
        case GDK_KEY_Delete: return Key::Delete;
        case GDK_KEY_Up: return Key::Up;
        case GDK_KEY_Down: return Key::Down;
        case GDK_KEY_Left: return Key::Left;
        case GDK_KEY_Right: return Key::Right;
        default: return Key::Unknown;
        }
    }
    static gboolean keyEvent(GtkWidget*, GdkEventKey* e, Node* n) {
        if (!user(n)) return FALSE;
        Node::KeyInput input;
        input.pressed = e->type == GDK_KEY_PRESS;
        input.key = key(e->keyval);
        input.scancode = e->hardware_keycode;
        input.holdLCtrl = e->state & GDK_CONTROL_MASK;
        input.holdLShift = e->state & GDK_SHIFT_MASK;
        input.holdAlt = e->state & GDK_MOD1_MASK;
        if (auto cp = gdk_keyval_to_unicode(e->keyval); cp && !g_unichar_iscntrl(cp)) {
            gchar buf[8] {};
            input.text.assign(buf, g_unichar_to_utf8(cp, buf));
        }
        if (self().dispatchKey(n, input) || !live(n)) return TRUE;
        if (input.pressed)
            if (auto* combo = n->as<ComboBox>(); combo && combo->editable) {
                if (input.key == Key::Enter) { self().comboCommit(combo, true); return TRUE; }
                if (input.key == Key::Escape) { self().comboCancel(combo); return TRUE; }
            }
        return FALSE;
    }
    static int buttonNumber(guint b) { return b == 2 ? 3 : b == 3 ? 2 : b <= 3 ? int(b) : b == 8 ? 4 : b == 9 ? 5 : 0; }
    static gboolean mouseEvent(GtkWidget* widget, GdkEvent* e, Node* n) {
        if (!user(n)) return FALSE;
        MouseInput m;
        switch (e->type) {
        case GDK_MOTION_NOTIFY: m.action = Action::Move; break;
        case GDK_BUTTON_PRESS: m.action = Action::Press; m.button = buttonNumber(e->button.button); break;
        case GDK_2BUTTON_PRESS: m.action = Action::DoubleClick; m.button = buttonNumber(e->button.button); break;
        case GDK_BUTTON_RELEASE: m.action = Action::Release; m.button = buttonNumber(e->button.button); break;
        case GDK_SCROLL: m.action = Action::Wheel; break;
        case GDK_LEAVE_NOTIFY: m.action = Action::Leave; break;
        default: return FALSE;
        }
        GdkModifierType state = GdkModifierType(0);
        gdk_event_get_state(e, &state);
        m.shift = state & GDK_SHIFT_MASK; m.ctrl = state & GDK_CONTROL_MASK; m.alt = state & GDK_MOD1_MASK;
        if (state & GDK_BUTTON1_MASK) m.buttonBits |= 1;
        if (state & GDK_BUTTON3_MASK) m.buttonBits |= 2;
        if (state & GDK_BUTTON2_MASK) m.buttonBits |= 4;
        if (m.button) {
            if (m.action == Action::Release) m.buttonBits &= ~(1 << (m.button - 1));
            else m.buttonBits |= 1 << (m.button - 1);
        }
        double x = 0, y = 0, sx = 0, sy = 0;
        gdk_event_get_coords(e, &x, &y);
        gdk_event_get_root_coords(e, &sx, &sy);
        m.position = {int(x), int(y)}; m.screenPosition = {int(sx), int(sy)};
        if (m.action == Action::Wheel) {
            double dx = 0, dy = 0;
            if (gdk_event_get_scroll_deltas(e, &dx, &dy)) m.wheelDelta = {int(dx * 120), int(-dy * 120)};
            else switch (e->scroll.direction) {
            case GDK_SCROLL_UP: m.wheelDelta.y = 120; break;
            case GDK_SCROLL_DOWN: m.wheelDelta.y = -120; break;
            case GDK_SCROLL_LEFT: m.wheelDelta.x = -120; break;
            case GDK_SCROLL_RIGHT: m.wheelDelta.x = 120; break;
            default: break;
            }
        }
        if (self().dispatchMouse(n, m) || !live(n)) return TRUE;
        if (auto* tree = n->as<TreeView>(); tree && m.action == Action::Press && m.button == 1 && (m.ctrl || m.shift) && tree->onModifiedClick) {
            GtkTreePath* path = nullptr;
            if (gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(widget), int(x), int(y), &path, nullptr, nullptr, nullptr)) {
                auto id = treeId(self().get(n), path); gtk_tree_path_free(path);
                self().treeModifiedClick(tree, id, m.ctrl, m.shift);
                return TRUE;
            }
        }
        return FALSE;
    }
    static void connectInput(GtkWidget* widget, Node* n) {
        gtk_widget_add_events(widget, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK |
            GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK | GDK_LEAVE_NOTIFY_MASK | GDK_KEY_PRESS_MASK | GDK_KEY_RELEASE_MASK);
        for (const char* signal : {"button-press-event", "button-release-event", "motion-notify-event", "scroll-event", "leave-notify-event"})
            connect(widget, signal, mouseEvent, n);
        connect(widget, "key-press-event", keyEvent, n);
        connect(widget, "key-release-event", keyEvent, n);
    }

    static void paint(GtkWidget*, cairo_t* context, Node* n) {
        if (!live(n)) return;
        auto* view = n->as<NativeView>();
        view->nativePaintContext = context;
        if (auto cb = view->onPaint) cb(view);
        if (live(n)) view->nativePaintContext = nullptr;
    }
    static gboolean glRender(GtkGLArea*, GdkGLContext*, Node* n) {
        if (!live(n)) return TRUE;
        auto* view = n->as<OpenGLView>();
        try {
            self().makeGLCurrent(view);
            if (!live(n)) return TRUE;
            if (auto cb = view->onGLPaint) cb(view);
        } catch (const std::exception& e) { g_warning("KlickKit OpenGL: %s", e.what()); }
        return TRUE;
    }

    void geometry(Node* n) {
        auto w = get(n);
        if (!w) return;
        auto rect = n->rect() + n->nativeInsets();
        if (auto* dialog = n->as<Dialog>()) {
            auto* win = GTK_WINDOW(w->outer);
            auto min = dialog->layoutMinSize(false);
            GdkGeometry hints {}; hints.min_width = std::max(1, min.x); hints.min_height = std::max(1, min.y);
            gtk_window_set_geometry_hints(win, nullptr, &hints, GDK_HINT_MIN_SIZE);
            if (w->windowSize != n->size()) {
                w->windowSize = n->size();
                gtk_window_resize(win, std::max(1, n->size().x), std::max(1, n->size().y));
            }
            if (w->windowOrigin != n->rect().origin) {
                w->windowOrigin = n->rect().origin;
                gtk_window_move(win, rect.origin.x, rect.origin.y);
            }
        } else {
            if (auto parent = get(n->parent()); parent && parent->host)
                gtk_fixed_move(GTK_FIXED(parent->host), w->outer, rect.origin.x, rect.origin.y);
            gtk_widget_set_size_request(w->outer, std::max(1, rect.size.x), std::max(1, rect.size.y));
        }
        if (auto* scroll = n->as<ScrollView>()) { Updating guard(w); scrollVisual(scroll, w); }
    }
    void layout(Node* n) {
        if (!get(n)) return;
        geometry(n);
        // Cache a snapshot; callbacks may create/delete children.
        const auto children = n->childrenTree();
        for (auto* child : children) if (child != n && get(child)) geometry(child);
        for (auto* child : children) if (auto w = get(child); w && w->laidOutSize != child->size()) {
            w->laidOutSize = child->size();
            if (child->visible() && child->onResize) { auto callback = child->onResize; callback(child); }
        }
    }

public:
    bool init() override { return initialized; }
    bool start() {
        initialized = gtk_init_check(nullptr, nullptr);
        if (!initialized) return false;
        auto* label = gtk_label_new("W");
        g_object_ref_sink(label);
        auto* p = gtk_widget_create_pango_layout(label, "W");
        pango_layout_get_pixel_size(p, &metrics.x, &metrics.y);
        g_object_unref(p); g_object_unref(label);
        metrics.maxOf({8, 16});
        return true;
    }
    Vec fontSize() override { return metrics; }
    std::optional<Vec> compactRibbonContentSize(const std::string& text, Vec icon) override {
        Vec label {};
        if (!text.empty()) {
            auto* widget = gtk_label_new(nullptr);
            g_object_ref_sink(widget);
            auto* pango = gtk_widget_create_pango_layout(widget, text.c_str());
            pango_layout_get_pixel_size(pango, &label.x, &label.y);
            g_object_unref(pango);
            g_object_unref(widget);
        }
        const bool hasIcon = icon.x > 0 && icon.y > 0;
        // A 1 px gap separates the original-size icon and the measured text.
        return Vec {std::max({1, label.x, hasIcon ? icon.x : 0}),
                    std::max(1, label.y + (hasIcon ? icon.y + (text.empty() ? 0 : 1) : 0))};
    }
    int ribbonButtonInsets() const override { return 4; } // 1 px padding + 1 px border per side

    bool createNode(Node* n) override {
        auto w = std::make_shared<Widget>();
        Insets insets {};
        if (n->is<Dialog>()) {
            w->outer = gtk_window_new(GTK_WINDOW_TOPLEVEL);
            w->host = fixed();
            gtk_container_add(GTK_CONTAINER(w->outer), w->host);
            gtk_widget_show(w->host);
            if (n->is<Bubble>()) {
                gtk_window_set_decorated(GTK_WINDOW(w->outer), FALSE);
                gtk_window_set_skip_taskbar_hint(GTK_WINDOW(w->outer), TRUE);
            }
            connect(w->outer, "delete-event", [](GtkWidget*, GdkEvent*, Node* node) -> gboolean {
                if (live(node)) self().closeDialog(node->as<Dialog>());
                return TRUE;
            }, n);
            connect(w->outer, "focus-out-event", [](GtkWidget*, GdkEventFocus*, Node* node) -> gboolean {
                if (live(node) && node->is<Bubble>() && node->visible()) self().closeDialog(node->as<Dialog>());
                return FALSE;
            }, n);
            connect(w->outer, "configure-event", [](GtkWidget*, GdkEventConfigure* e, Node* node) -> gboolean {
                auto s = self().get(node);
                if (!s || !s->shown) return FALSE;
                auto* d = node->as<Dialog>();
                self().setOrigin(d, {e->x, e->y}); s->windowOrigin = d->rect().origin;
                Vec size {e->width, e->height};
                if (d->size() != size) {
                    self().setSize(d, size); s->windowSize = size;
                    d->updateLayout(true);
                }
                return FALSE;
            }, n);
        } else if (auto* tabs = n->as<TabControl>()) {
            w->outer = gtk_notebook_new();
            w->host = w->tabHost = fixed();
            g_object_ref_sink(w->tabHost);
            insets = {36, 4, 4, 4};
            w->control = w->outer;
            tabItems(tabs, w);
            connect(w->outer, "switch-page", tabSwitched, n, G_CONNECT_AFTER);
            connect(w->outer, "change-current-page", [](GtkNotebook* book, gint, Node* node) -> gboolean {
                if (live(node) && node->as<TabControl>()->selectionLocked()) {
                    g_signal_stop_emission_by_name(book, "change-current-page");
                    return TRUE;
                }
                return FALSE;
            }, n);
        } else if (n->is<ScrollView>()) {
            w->outer = gtk_scrolled_window_new(nullptr, nullptr);
            w->host = fixed();
            gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(w->outer), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
            gtk_container_add(GTK_CONTAINER(w->outer), w->host);
            gtk_widget_show(w->host);
            if (auto* viewport = gtk_widget_get_parent(w->host)) gtk_widget_show(viewport);
            connect(gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(w->outer)), "value-changed", scrollChanged, n);
            connect(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(w->outer)), "value-changed", scrollChanged, n);
            insets = {0, 0, 16, 16};
        } else if (n->is<Group>()) {
            w->outer = gtk_frame_new(n->text().c_str());
            w->host = fixed();
            gtk_container_set_border_width(GTK_CONTAINER(w->host), 4);
            gtk_container_add(GTK_CONTAINER(w->outer), w->host);
            gtk_widget_show(w->host);
            insets = {metrics.y + 8, 6, 6, 6};
        } else if (n->is<Container>()) {
            w->outer = w->host = fixed();
#ifdef KLICKKIT_ENABLE_HTML
        } else if (n->is<HtmlView>()) {
            w->outer = createHtml(n);
#endif
        } else if (auto* gl = n->as<OpenGLView>()) {
            w->outer = gtk_gl_area_new();
            auto* area = GTK_GL_AREA(w->outer);
            gtk_gl_area_set_required_version(area, gl->majorVersion, gl->minorVersion);
            gtk_gl_area_set_has_depth_buffer(area, gl->depthBits > 0);
            gtk_gl_area_set_has_stencil_buffer(area, gl->stencilBits > 0);
            connect(area, "render", glRender, n);
            gtk_widget_set_can_focus(w->outer, TRUE);
        } else if (n->is<NativeView>()) {
            w->outer = gtk_drawing_area_new();
            gtk_widget_set_can_focus(w->outer, TRUE);
            connect(w->outer, "draw", [](GtkWidget* widget, cairo_t* cr, Node* node) -> gboolean {
                paint(widget, cr, node); return FALSE;
            }, n);
        } else if (auto* sep = n->as<Separator>()) {
            w->outer = gtk_separator_new(sep->axis() == Separator::Axis::Horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL);
        } else if (n->is<Label>()) {
            w->outer = gtk_label_new(n->text().c_str());
            gtk_label_set_xalign(GTK_LABEL(w->outer), 0); gtk_label_set_yalign(GTK_LABEL(w->outer), 0.5);
            gtk_label_set_line_wrap(GTK_LABEL(w->outer), TRUE);
        } else if (n->is<CheckBox>()) {
            w->outer = gtk_check_button_new_with_label(n->text().c_str());
            connect(w->outer, "clicked", clicked, n); insets = {6, 4, 6, 4};
        } else if (n->is<Button>()) {
            // GtkToggleButton can also behave as a momentary button. This
            // keeps the native widget stable if setCheckable changes later.
            w->outer = gtk_toggle_button_new();
            connect(w->outer, "clicked", clicked, n);
            if (isRibbonButton(n)) {
                styleRibbonButton(w->outer);
                insets = {2, 2, 2, 2};
            } else insets = n->is<ImageBox>() ? Insets{4, 4, 4, 4} : Insets{6, 6, 6, 6};
        } else if (auto* text = n->as<Text>()) {
            if (text->multiline) {
                w->outer = gtk_scrolled_window_new(nullptr, nullptr);
                w->control = gtk_text_view_new();
                gtk_container_add(GTK_CONTAINER(w->outer), w->control);
                gtk_widget_show(w->control);
                connect(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->control)), "changed", [](GtkTextBuffer*, Node* node) { textChanged(node); }, n);
            } else {
                w->outer = gtk_entry_new();
                connect(w->outer, "changed", [](GtkEditable*, Node* node) { textChanged(node); }, n);
            }
            insets = {8, 6, 8, 6};
        } else if (auto* combo = n->as<ComboBox>()) {
            w->outer = combo->editable ? gtk_combo_box_text_new_with_entry() : gtk_combo_box_text_new();
            connect(w->outer, "changed", comboChangedSignal, n);
            if (combo->editable) {
                auto* entry = gtk_bin_get_child(GTK_BIN(w->outer));
                connect(entry, "changed", [](GtkEditable*, Node* node) {
                    if (user(node)) comboChangedSignal(GTK_COMBO_BOX(self().get(node)->control), node);
                }, n);
                connect(entry, "focus-out-event", [](GtkWidget*, GdkEventFocus*, Node* node) -> gboolean {
                    if (user(node)) self().comboCommit(node->as<ComboBox>());
                    return FALSE;
                }, n);
                connectInput(entry, n);
            }
            insets = {5, 6, 5, 12};
        } else if (n->is<TreeView>()) {
            w->outer = gtk_scrolled_window_new(nullptr, nullptr);
            w->tree = gtk_tree_store_new(TreeColumns, G_TYPE_STRING, G_TYPE_STRING, GDK_TYPE_PIXBUF);
            w->control = gtk_tree_view_new_with_model(GTK_TREE_MODEL(w->tree));
            gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(w->control), FALSE);
            auto* column = gtk_tree_view_column_new();
            auto* icon = gtk_cell_renderer_pixbuf_new();
            auto* label = gtk_cell_renderer_text_new();
            gtk_tree_view_column_pack_start(column, icon, FALSE);
            gtk_tree_view_column_add_attribute(column, icon, "pixbuf", TreeIcon);
            gtk_tree_view_column_pack_start(column, label, TRUE);
            gtk_tree_view_column_add_attribute(column, label, "text", TreeLabel);
            gtk_tree_view_append_column(GTK_TREE_VIEW(w->control), column);
            gtk_container_add(GTK_CONTAINER(w->outer), w->control);
            gtk_widget_show(w->control);
            connectTree(n, w);
            insets = {2, 2, 2, 2};
        } else if (n->is<List>()) {
            w->outer = gtk_scrolled_window_new(nullptr, nullptr);
            w->control = gtk_list_box_new();
            gtk_list_box_set_selection_mode(GTK_LIST_BOX(w->control), GTK_SELECTION_SINGLE);
            gtk_container_add(GTK_CONTAINER(w->outer), w->control);
            gtk_widget_show(w->control);
            if (auto* viewport = gtk_widget_get_parent(w->control)) gtk_widget_show(viewport);
            connect(w->control, "row-selected", listChanged, n);
            insets = {2, 2, 2, 2};
        } else return false;
        if (!w->control) w->control = w->outer;
        g_object_ref_sink(w->outer);
        widgets.emplace(n, w);
        n->nativeWnd = w->outer;
        setNativeInsets(n, insets);
        if (n->parent()) {
            auto parent = get(n->parent());
            if (!parent || !parent->host) { destroyNode(n); return false; }
            gtk_fixed_put(GTK_FIXED(parent->host), w->outer, 0, 0);
        }
        if (!n->is<Container>() && !n->is<HtmlView>() && !(n->is<ComboBox>() && n->as<ComboBox>()->editable))
            connectInput(w->control, n);
        if (auto* view = n->as<NativeView>()) {
            connect(w->control, "realize", [](GtkWidget* widget, Node* node) {
                if (!live(node)) return;
                const char* name = nullptr;
                switch (node->as<NativeView>()->cursor) {
                case NativeView::Cursor::Arrow: name = "default"; break;
                case NativeView::Cursor::ResizeHorizontal: name = "col-resize"; break;
                case NativeView::Cursor::ResizeVertical: name = "row-resize"; break;
                default: break;
                }
                if (name) {
                    auto* cursor = gdk_cursor_new_from_name(gtk_widget_get_display(widget), name);
                    gdk_window_set_cursor(gtk_widget_get_window(widget), cursor);
                    if (cursor) g_object_unref(cursor);
                }
            }, view);
            connect(w->control, "grab-broken-event", [](GtkWidget*, GdkEventGrabBroken*, Node* node) -> gboolean {
                if (self().captured == node && live(node)) {
                    self().captured = nullptr; MouseInput m; m.action = Action::Cancel; self().dispatchMouse(node, m);
                }
                return FALSE;
            }, view);
        }
        {
            Updating guard(w);
            if (auto* b = n->as<Button>()) setButtonVisual(b, w);
            if (auto* b = n->as<CheckBox>()) checkVisual(b, w);
            if (auto* list = n->as<List>()) listItems(list, w);
            if (auto* t = n->as<Text>()) update(t, UM_Text);
            if (n->is<Dialog>()) update(n, UM_Text);
            update(n, UM_Tooltip); update(n, UM_Enabled);
        }
        geometry(n);
        if (!n->is<Dialog>()) gtk_widget_set_visible(w->outer, n->visible(false));
        return true;
    }

    bool destroyNode(Node* n) override {
        auto w = get(n);
        if (!w) return true;
#ifdef KLICKKIT_ENABLE_HTML
        if (WEBKIT_IS_WEB_VIEW(w->control)) {
            auto* web = WEBKIT_WEB_VIEW(w->control);
            auto* manager = webkit_web_view_get_user_content_manager(web);
            g_signal_handlers_disconnect_by_data(manager, n);
            webkit_user_content_manager_unregister_script_message_handler(manager, "klickkit");
            g_signal_handlers_disconnect_by_data(web, n);
            webkit_web_view_stop_loading(web);
        }
#endif
        if (w->timer) { g_source_remove(w->timer); w->timer = 0; }
        if (captured == n) { gtk_grab_remove(w->control); captured = nullptr; }
        if (w->modal) g_main_loop_quit(w->modal);
        for (auto it = modeless.begin(); it != modeless.end();) {
            if (static_cast<Node*>(*it) == n) it = modeless.erase(it); else ++it;
        }
        if (mainLoop && modeless.empty()) g_main_loop_quit(mainLoop);
        widgets.erase(n);
        n->nativeWnd = nullptr;
        gtk_widget_destroy(w->outer);
        return true;
    }
    Node* showDialog(Dialog* d, bool modal) override {
        auto w = get(d);
        if (!w) return nullptr;
        GtkWindow* caller = nullptr;
        auto* windows = gtk_window_list_toplevels();
        for (auto* l = windows; l; l = l->next) {
            auto* candidate = GTK_WINDOW(l->data);
            if (candidate != GTK_WINDOW(w->outer) && gtk_window_is_active(candidate)) { caller = candidate; break; }
        }
        g_list_free(windows);
        if (caller) g_object_ref(caller);
        GtkWidget* previousFocus = caller ? gtk_window_get_focus(caller) : nullptr;
        if (previousFocus) g_object_ref(previousFocus);
        auto* win = GTK_WINDOW(w->outer);
        d->updateLayout(true);
        if (modal) {
            gtk_window_set_transient_for(win, caller);
            gtk_window_set_modal(win, !d->is<Bubble>());
            if (!d->is<Bubble>()) {
                auto* display = gtk_widget_get_display(w->outer);
                auto* monitor = caller && gtk_widget_get_window(GTK_WIDGET(caller))
                    ? gdk_display_get_monitor_at_window(display, gtk_widget_get_window(GTK_WIDGET(caller)))
                    : gdk_display_get_primary_monitor(display);
                if (!monitor) monitor = gdk_display_get_monitor_at_point(display, 0, 0);
                if (monitor) {
                    GdkRectangle work {};
                    gdk_monitor_get_workarea(monitor, &work);
                    int width = std::max(1, d->size().x), height = std::max(1, d->size().y);
                    Vec origin {work.x + std::max(0, (work.width - width) / 2),
                                work.y + std::max(0, (work.height - height) / 2)};
                    setOrigin(d, origin); w->windowOrigin = origin;
                    gtk_window_move(win, origin.x, origin.y);
                } else gtk_window_set_position(win, GTK_WIN_POS_CENTER);
            }
        }
        w->shown = true;
        if (auto* def = d->defaultButton(); def && get(def)) {
            auto* button = get(def)->control;
            gtk_widget_set_can_default(button, TRUE); gtk_window_set_default(win, button);
        }
        gtk_widget_show(w->outer);
        gtk_window_present(win);
        if (auto* f = d->initialFocus()) focus(f);
        if (modal) {
            w->modal = g_main_loop_new(nullptr, FALSE);
            if (w->shown) g_main_loop_run(w->modal);
            g_main_loop_unref(w->modal); w->modal = nullptr;
            if (caller && !d->is<Bubble>() && gtk_widget_get_visible(GTK_WIDGET(caller))) {
                gtk_window_present(caller);
                if (previousFocus && gtk_widget_get_visible(previousFocus)) gtk_widget_grab_focus(previousFocus);
            }
        } else {
            modeless.insert(d);
            if (!mainLoop) {
                mainLoop = g_main_loop_new(nullptr, FALSE);
                if (!modeless.empty()) g_main_loop_run(mainLoop);
                g_main_loop_unref(mainLoop); mainLoop = nullptr;
            }
        }
        if (previousFocus) g_object_unref(previousFocus);
        if (caller) g_object_unref(caller);
        return d->result;
    }
    void closeDialog(Dialog* d) override {
        auto w = get(d);
        if (!w || !w->shown || !d->doesClose()) return;
        w->shown = false;
        d->setVisible(false);
        if (w->modal) g_main_loop_quit(w->modal);
        modeless.erase(d);
        if (mainLoop && modeless.empty()) g_main_loop_quit(mainLoop);
    }
    void update(Node* n, Mask mask) override {
        auto w = get(n);
        if (!w) return;
        Updating guard(w);
        switch (mask) {
        case UM_Visible:
            if (!n->is<Dialog>() || w->shown || !n->visible(false))
                gtk_widget_set_visible(w->outer, n->visible(false));
            break;
        case UM_Enabled: gtk_widget_set_sensitive(w->outer, n->enabled(false)); break;
        case UM_Layout: case UM_Size: layout(n); break;
        case UM_Tooltip: gtk_widget_set_tooltip_text(w->outer, n->tooltip().empty() ? nullptr : n->tooltip().c_str()); break;
        case UM_Text:
            if (n->is<Dialog>()) gtk_window_set_title(GTK_WINDOW(w->outer), n->text().c_str());
            else if (n->is<Group>()) gtk_frame_set_label(GTK_FRAME(w->outer), n->text().c_str());
            else if (n->is<Label>()) gtk_label_set_text(GTK_LABEL(w->control), n->text().c_str());
            else if (n->is<CheckBox>()) gtk_button_set_label(GTK_BUTTON(w->control), n->text().c_str());
            else if (auto* b = n->as<Button>()) setButtonVisual(b, w);
            else if (n->is<Text>()) {
                if (GTK_IS_ENTRY(w->control)) gtk_entry_set_text(GTK_ENTRY(w->control), n->text().c_str());
                else gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(w->control)), n->text().c_str(), -1);
            } else if (auto* combo = n->as<ComboBox>(); combo && combo->editable)
                gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(w->control))), combo->text().c_str());
            break;
        case UM_Icon:
            if (auto* d = n->as<Dialog>()) {
                auto* p = pixbuf(d->icon()); gtk_window_set_icon(GTK_WINDOW(w->outer), p); if (p) g_object_unref(p);
            } break;
        case UM_Image: case UM_ButtonIcon: case UM_ButtonCheck:
            if (auto* b = n->as<Button>()) setButtonVisual(b, w);
            break;
        case UM_Check: checkVisual(n->as<CheckBox>(), w); break;
        case UM_Items:
            if (auto* t = n->as<TabControl>()) tabItems(t, w);
            else if (auto* l = n->as<List>()) listItems(l, w);
            break;
        case UM_Selection:
            if (auto* t = n->as<TabControl>()) tabSelection(t, w);
            else if (auto* l = n->as<List>()) listSelection(l, w);
            break;
        case UM_SelectionLock:
            for (int i = 0; i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(w->control)); ++i)
                gtk_widget_set_sensitive(gtk_notebook_get_tab_label(GTK_NOTEBOOK(w->control),
                    gtk_notebook_get_nth_page(GTK_NOTEBOOK(w->control), i)), !n->as<TabControl>()->selectionLocked());
            break;
        case UM_Scroll: scrollVisual(n->as<ScrollView>(), w); break;
        case UM_TreeItems: treeItems(n->as<TreeView>(), w); break;
        case UM_TreeSelection: case UM_TreeExpansion: treeState(n->as<TreeView>(), w); break;
        default: break;
        }
    }
#ifdef KLICKKIT_ENABLE_HTML
    bool supportsHtmlView() const override { return true; }
    void navigateHtml(HtmlView* node) override {
        auto w = get(node);
        if (!w) return;
        auto request = htmlRequest(node);
        auto* web = WEBKIT_WEB_VIEW(w->control);
        w->htmlStopping = true;
        webkit_web_view_stop_loading(web);
        w->htmlStopping = false;
        w->htmlRevision = request.revision;
        ++w->htmlEpoch;
        w->htmlInline = !request.isUrl;
        w->htmlFailed = false;
        if (request.isUrl) webkit_web_view_load_uri(web, request.content.c_str());
        else webkit_web_view_load_html(web, request.content.c_str(), nullptr);
    }
    void executeHtmlScript(HtmlView* node, const std::string& script) override {
        if (auto w = get(node)) evaluateHtml(w, node, script);
    }
#endif

    void invalidate(NativeView* view) override {
        if (auto w = get(view)) {
            if (GTK_IS_GL_AREA(w->control)) gtk_gl_area_queue_render(GTK_GL_AREA(w->control));
            else gtk_widget_queue_draw(w->control);
        }
    }
    void captureMouse(NativeView* view) override {
        if (auto w = get(view)) {
            if (captured && captured != view) releaseMouse(captured);
            captured = view; gtk_grab_add(w->control);
        }
    }
    void releaseMouse(NativeView* view) override {
        if (captured != view) return;
        captured = nullptr;
        if (auto w = get(view)) gtk_grab_remove(w->control);
    }
    void focus(Node* n) override {
        if (auto w = get(n); w && n->visible() && n->enabled()) {
            auto* widget = w->control;
            if (auto* c = n->as<ComboBox>(); c && c->editable) widget = gtk_bin_get_child(GTK_BIN(widget));
            gtk_widget_grab_focus(widget);
        }
    }
    void setTimer(NativeView* n, unsigned ms) override {
        auto w = get(n);
        if (!w) return;
        if (w->timer) { g_source_remove(w->timer); w->timer = 0; }
        if (ms) w->timer = g_timeout_add(ms, [](gpointer data) -> gboolean {
            auto* view = static_cast<NativeView*>(data);
            if (!live(view)) return G_SOURCE_REMOVE;
            if (auto cb = view->onTimer) cb(view);
            return live(view) ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
        }, n);
    }
    void makeGLCurrent(OpenGLView* view) override {
        auto w = get(view);
        if (!w || !gtk_widget_get_realized(w->control))
            throw std::runtime_error("GTK OpenGLView is not realized yet");
        auto* area = GTK_GL_AREA(w->control);
        gtk_gl_area_make_current(area);
        if (auto* error = gtk_gl_area_get_error(area)) throw std::runtime_error(error->message);
        gtk_gl_area_attach_buffers(area);
        if (!w->glInitialized) {
            GLint depth = 0, stencil = 0, samples = 0;
            if (view->depthBits > 0) glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE, &depth);
            if (view->stencilBits > 0) glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE, &stencil);
            glGetIntegerv(GL_SAMPLES, &samples);
            if (depth < view->depthBits || stencil < view->stencilBits)
                throw std::runtime_error("GTK GLArea cannot provide the requested depth/stencil format");
            setActualSamples(view, samples);
            w->glInitialized = true;
            if (auto cb = view->onGLInit) cb(view);
        }
    }
    void destroyGL(OpenGLView* view) noexcept override {
        auto w = get(view);
        if (!w || !w->glInitialized) return;
        w->glInitialized = false;
        if (gtk_widget_get_realized(w->control)) {
            gtk_gl_area_make_current(GTK_GL_AREA(w->control));
            if (!gtk_gl_area_get_error(GTK_GL_AREA(w->control))) {
                try { if (auto cb = view->onGLDestroy) cb(view); } catch (...) {}
            }
        }
    }
    void* glProcAddress(const char* name) override {
        if (!name) return nullptr;
        if (auto* p = dlsym(RTLD_DEFAULT, name)) return p;
        // libepoxy exports dispatch pointers as epoxy_glFunction variables.
        if (auto* symbol = dlsym(RTLD_DEFAULT, (std::string("epoxy_") + name).c_str())) {
            void* proc = nullptr; std::memcpy(&proc, symbol, sizeof(proc)); return proc;
        }
        return nullptr;
    }

    std::optional<std::string> chooseFile(const FileDialog& f, Node* owner) override {
        auto mode = f.mode == FileDialog::Mode::Save ? GTK_FILE_CHOOSER_ACTION_SAVE : GTK_FILE_CHOOSER_ACTION_OPEN;
        auto* widget = gtk_file_chooser_dialog_new(f.title.empty() ? (mode == GTK_FILE_CHOOSER_ACTION_SAVE ? "Save" : "Open") : f.title.c_str(),
            window(owner), mode, "_Cancel", GTK_RESPONSE_CANCEL, mode == GTK_FILE_CHOOSER_ACTION_SAVE ? "_Save" : "_Open", GTK_RESPONSE_ACCEPT, nullptr);
        auto* chooser = GTK_FILE_CHOOSER(widget);
        if (mode == GTK_FILE_CHOOSER_ACTION_SAVE) gtk_file_chooser_set_do_overwrite_confirmation(chooser, TRUE);
        if (!f.initialPath.empty()) {
            if (g_file_test(f.initialPath.c_str(), G_FILE_TEST_IS_DIR)) gtk_file_chooser_set_current_folder(chooser, f.initialPath.c_str());
            else if (mode == GTK_FILE_CHOOSER_ACTION_SAVE) {
                auto* dir = g_path_get_dirname(f.initialPath.c_str()); auto* file = g_path_get_basename(f.initialPath.c_str());
                gtk_file_chooser_set_current_folder(chooser, dir); gtk_file_chooser_set_current_name(chooser, file); g_free(dir); g_free(file);
            } else gtk_file_chooser_set_filename(chooser, f.initialPath.c_str());
        }
        for (const auto& filter : f.filters) {
            auto* nativeFilter = gtk_file_filter_new(); gtk_file_filter_set_name(nativeFilter, filter.label.c_str());
            auto** patterns = g_strsplit(filter.pattern.c_str(), ";", -1);
            for (auto** p = patterns; *p; ++p) gtk_file_filter_add_pattern(nativeFilter, *p);
            g_strfreev(patterns); gtk_file_chooser_add_filter(chooser, nativeFilter);
        }
        std::optional<std::string> result;
        if (gtk_dialog_run(GTK_DIALOG(widget)) == GTK_RESPONSE_ACCEPT) {
            if (auto* file = gtk_file_chooser_get_filename(chooser)) {
                if (auto* utf8 = g_filename_to_utf8(file, -1, nullptr, nullptr, nullptr)) { result = utf8; g_free(utf8); }
                g_free(file);
            }
        }
        gtk_widget_destroy(widget);
        if (result && mode == GTK_FILE_CHOOSER_ACTION_SAVE && !f.defaultExtension.empty()) {
            auto slash = result->find_last_of('/'); auto dot = result->find_last_of('.');
            if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
                *result += (f.defaultExtension.front() == '.' ? "" : ".") + f.defaultExtension;
        }
        return result;
    }
    std::optional<std::string> chooseFolder(const FolderDialog& f, Node* owner) override {
        auto* widget = gtk_file_chooser_dialog_new(f.title.empty() ? "Select folder" : f.title.c_str(), window(owner),
            GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "_Cancel", GTK_RESPONSE_CANCEL, "_Select", GTK_RESPONSE_ACCEPT, nullptr);
        if (!f.initialPath.empty()) gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(widget), f.initialPath.c_str());
        std::optional<std::string> result;
        if (gtk_dialog_run(GTK_DIALOG(widget)) == GTK_RESPONSE_ACCEPT)
            if (auto* file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(widget))) {
                if (auto* utf8 = g_filename_to_utf8(file, -1, nullptr, nullptr, nullptr)) { result = utf8; g_free(utf8); }
                g_free(file);
            }
        gtk_widget_destroy(widget);
        return result;
    }
};
} // namespace

bool KK::InitNativeBackend() {
    static GtkBackend backend;
    if (!backend.start()) return false;
    KK::native = &backend;
    return true;
}
