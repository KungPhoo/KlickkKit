#include "klickkit.h"
#include "klickkit_extra.h"

#include <array>
#include <charconv>
#include <cmath>

#ifdef _WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <Windows.h>
#elif defined(__APPLE__)
    #include <CoreGraphics/CoreGraphics.h>
#elif defined(KLICKKIT_GTK)
    #include <cairo.h>
#endif

using namespace KK;

namespace {

constexpr int documentWidth  = 640;
constexpr int documentHeight = 420;

struct PaintSettings {
    std::string name     = "Untitled";
    int brushSize        = 8;
    int paper            = 0;
    CheckBox::State grid = CheckBox::State::Unchecked;
};

const std::vector<std::string> brushSizes = {
    "1", "2", "4", "8", "12", "16", "24", "32", "48", "64"
};
const std::vector<std::string> paperNames = {
    "White", "Ivory", "Light gray"
};

int parseBrushSize(const std::string& text) {
    int value   = 0;
    auto end    = text.data() + text.size();
    auto result = std::from_chars(text.data(), end, value);
    return result.ec == std::errc { } && result.ptr == end && value >= 1 && value <= 64
             ? value
             : 0;
}

uint32_t paperColor(int paper) {
    switch (paper) {
    case 1:  return Image::rgba(255, 249, 229);
    case 2:  return Image::rgba(237, 239, 242);
    default: return Image::rgba(255, 255, 255);
    }
}

struct PaletteColor {
    const char* name;
    uint32_t color;
};

const std::array<PaletteColor, 8> colors {
    { { "Charcoal", Image::rgba(39, 43, 52) },
     { "Coral", Image::rgba(229, 94, 80) },
     { "Gold", Image::rgba(233, 177, 69) },
     { "Green", Image::rgba(75, 156, 111) },
     { "Blue", Image::rgba(65, 123, 194) },
     { "Plum", Image::rgba(135, 101, 173) },
     { "Teal", Image::rgba(49, 156, 162) },
     { "White", Image::rgba(255, 255, 255) } }
};

Image swatch(uint32_t color, int size = 24) {
    // A one-pixel border keeps white and pale swatches visible.
    Image img = Image::makeUnicolor(Image::rgba(120, 120, 120), size, size);
    for (int y = 1; y < size - 1; ++y) {
        for (int x = 1; x < size - 1; ++x) {
            img.setPixel({ x, y }, color);
        }
    }
    return img;
}

struct Stroke {
    uint32_t color;
    int width;
    bool eraser;
    std::vector<Vec> points;
};

struct Page {
    KK::Rect rect;
    double scale;

    explicit Page(Vec viewport) {
        const int margin = 16;
        scale            = std::max(0.0, std::min(double(viewport.x - 2 * margin) / documentWidth,
                                                  double(viewport.y - 2 * margin) / documentHeight));
        Vec size { int(documentWidth * scale), int(documentHeight * scale) };
        rect = KK::Rect {
            { (viewport.x - size.x) / 2, (viewport.y - size.y) / 2 },
            size
        };
    }
    bool contains(Vec p) const {
        return scale > 0 && p.x >= rect.left() && p.x < rect.right() && p.y >= rect.top() && p.y < rect.bottom();
    }
    Vec documentPoint(Vec p) const {
        if (scale <= 0) {
            return { };
        }
        return { std::clamp(int((p.x - rect.left()) / scale), 0, documentWidth - 1),
                 std::clamp(int((p.y - rect.top()) / scale), 0, documentHeight - 1) };
    }
    Vec viewPoint(Vec p) const {
        return { rect.left() + int(p.x * scale), rect.top() + int(p.y * scale) };
    }
};

#ifdef _WIN32
COLORREF toColor(uint32_t color) {
    return RGB(Image::red(color), Image::green(color), Image::blue(color));
}

void fill(HDC dc, const RECT& rect, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

void paintPage(NativeView* view, const PaintSettings& settings,
               const std::vector<Stroke>& strokes) {
    auto hwnd = static_cast<HWND>(view->nativeWnd);
    auto dc   = static_cast<HDC>(view->nativePaintContext);
    RECT client { };
    GetClientRect(hwnd, &client);
    Page page({ int(client.right), int(client.bottom) });
    fill(dc, client, GetSysColor(COLOR_BTNFACE));
    if (page.scale <= 0) {
        return;
    }

    RECT sheet { page.rect.left(), page.rect.top(), page.rect.right(), page.rect.bottom() };
    RECT shadow = sheet;
    OffsetRect(&shadow, 3, 3);
    fill(dc, shadow, GetSysColor(COLOR_3DSHADOW));
    fill(dc, sheet, toColor(paperColor(settings.paper)));

    int saved = SaveDC(dc);
    IntersectClipRect(dc, sheet.left, sheet.top, sheet.right, sheet.bottom);

    // All coordinates are in document pixels; resizing the pane fits the page
    // without modifying the strokes.
    for (const auto& stroke : strokes) {
        if (stroke.points.empty()) {
            continue;
        }
        auto color     = toColor(stroke.eraser ? paperColor(settings.paper) : stroke.color);
        int width      = std::max(1, int(stroke.width * page.scale + 0.5));
        HPEN pen       = CreatePen(PS_SOLID, width, color);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        Vec p          = page.viewPoint(stroke.points.front());
        MoveToEx(dc, p.x, p.y, nullptr);
        for (auto point : stroke.points) {
            p = page.viewPoint(point);
            LineTo(dc, p.x, p.y);
        }
        SelectObject(dc, oldPen);
        DeleteObject(pen);

        // Render single clicks as dots, and round the end of longer strokes.
        HBRUSH brush     = CreateSolidBrush(color);
        HGDIOBJ oldBrush = SelectObject(dc, brush);
        oldPen           = SelectObject(dc, GetStockObject(NULL_PEN));
        int radius       = width / 2;
        for (Vec endpoint : { stroke.points.front(), stroke.points.back() }) {
            p = page.viewPoint(endpoint);
            Ellipse(dc, p.x - radius, p.y - radius, p.x + radius + 1, p.y + radius + 1);
        }
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);
        DeleteObject(brush);
    }

    // Mixed is an automatic grid: show it only at a comfortable zoom.
    bool grid = settings.grid == CheckBox::State::Checked || (settings.grid == CheckBox::State::Mixed && page.scale >= 0.8);
    if (grid) {
        HPEN pen    = CreatePen(PS_DOT, 1, RGB(180, 183, 190));
        HGDIOBJ old = SelectObject(dc, pen);
        for (int x = 32; x < documentWidth; x += 32) {
            Vec p = page.viewPoint({ x, 0 });
            MoveToEx(dc, p.x, sheet.top, nullptr);
            LineTo(dc, p.x, sheet.bottom);
        }
        for (int y = 32; y < documentHeight; y += 32) {
            Vec p = page.viewPoint({ 0, y });
            MoveToEx(dc, sheet.left, p.y, nullptr);
            LineTo(dc, sheet.right, p.y);
        }
        SelectObject(dc, old);
        DeleteObject(pen);
    }
    RestoreDC(dc, saved);
}

#elif defined(__APPLE__) || defined(KLICKKIT_GTK)
// The host NativeView exposes its platform drawing context only during paint.
void paintPage(NativeView* view, const PaintSettings& settings,
               const std::vector<Stroke>& strokes) {
    Page page(view->size());
#ifdef __APPLE__
    auto dc = static_cast<CGContextRef>(view->nativePaintContext);
    auto color = [&](uint32_t c) {
        CGContextSetRGBFillColor(dc, Image::red(c)/255., Image::green(c)/255., Image::blue(c)/255., 1);
        CGContextSetRGBStrokeColor(dc, Image::red(c)/255., Image::green(c)/255., Image::blue(c)/255., 1);
    };
    auto fill = [&](KK::Rect r, uint32_t c) { color(c); CGContextFillRect(dc, CGRectMake(r.left(), r.top(), r.width(), r.height())); };
    auto save = [&] { CGContextSaveGState(dc); };
    auto restore = [&] { CGContextRestoreGState(dc); };
    auto clip = [&](KK::Rect r) { CGContextClipToRect(dc, CGRectMake(r.left(), r.top(), r.width(), r.height())); };
    auto begin = [&](uint32_t c, double width) {
        color(c); CGContextSetLineWidth(dc, width); CGContextSetLineCap(dc, kCGLineCapRound); CGContextSetLineJoin(dc, kCGLineJoinRound);
        CGContextBeginPath(dc);
    };
    auto move = [&](Vec p) { CGContextMoveToPoint(dc, p.x, p.y); };
    auto line = [&](Vec p) { CGContextAddLineToPoint(dc, p.x, p.y); };
    auto stroke = [&] { CGContextStrokePath(dc); };
    auto dot = [&](Vec p, double radius, uint32_t c) {
        color(c); CGContextFillEllipseInRect(dc, CGRectMake(p.x-radius, p.y-radius, 2*radius, 2*radius));
    };
#else
    auto dc = static_cast<cairo_t*>(view->nativePaintContext);
    auto color = [&](uint32_t c) { cairo_set_source_rgb(dc, Image::red(c)/255., Image::green(c)/255., Image::blue(c)/255.); };
    auto fill = [&](KK::Rect r, uint32_t c) { color(c); cairo_rectangle(dc, r.left(), r.top(), r.width(), r.height()); cairo_fill(dc); };
    auto save = [&] { cairo_save(dc); };
    auto restore = [&] { cairo_restore(dc); };
    auto clip = [&](KK::Rect r) { cairo_rectangle(dc, r.left(), r.top(), r.width(), r.height()); cairo_clip(dc); };
    auto begin = [&](uint32_t c, double width) {
        color(c); cairo_set_line_width(dc, width); cairo_set_line_cap(dc, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_join(dc, CAIRO_LINE_JOIN_ROUND); cairo_new_path(dc);
    };
    auto move = [&](Vec p) { cairo_move_to(dc, p.x, p.y); };
    auto line = [&](Vec p) { cairo_line_to(dc, p.x, p.y); };
    auto stroke = [&] { cairo_stroke(dc); };
    auto dot = [&](Vec p, double radius, uint32_t c) {
        color(c); cairo_arc(dc, p.x, p.y, radius, 0, 6.28318530718); cairo_fill(dc);
    };
#endif
    fill(KK::Rect({0, 0}, view->size()), Image::rgba(220, 222, 225));
    if (page.scale <= 0) return;
    auto shadow = page.rect; shadow.origin += Vec{3, 3};
    fill(shadow, Image::rgba(150, 152, 155));
    fill(page.rect, paperColor(settings.paper));
    save(); clip(page.rect);
    for (const auto& entry : strokes) {
        if (entry.points.empty()) continue;
        auto c = entry.eraser ? paperColor(settings.paper) : entry.color;
        auto width = std::max(1., entry.width * page.scale);
        begin(c, width); move(page.viewPoint(entry.points.front()));
        for (auto p : entry.points) line(page.viewPoint(p));
        stroke();
        dot(page.viewPoint(entry.points.front()), width / 2, c);
        dot(page.viewPoint(entry.points.back()), width / 2, c);
    }
    bool grid = settings.grid == CheckBox::State::Checked || (settings.grid == CheckBox::State::Mixed && page.scale >= .8);
    if (grid) {
        begin(Image::rgba(180, 183, 190), 1);
        for (int x = 32; x < documentWidth; x += 32) { move(page.viewPoint({x, 0})); line(page.viewPoint({x, documentHeight})); }
        for (int y = 32; y < documentHeight; y += 32) { move(page.viewPoint({0, y})); line(page.viewPoint({documentWidth, y})); }
        stroke();
    }
    restore();
}
#endif

// clang-format off
KKEXTEND(Dialog, PaintOptions)
    KKGROUP("Document and brush")
        KKLABEL(nameLabel, "Document name")
        KKTEXT(name, "Untitled")
        KKLABEL(paperLabel, "Paper")
        KKCOMBOBOX(paper, paperNames, 0)
        KKLABEL(sizeLabel, "Brush size (px)")
        KKCOMBOBOX(brush, brushSizes, 3, true)
    KKEND(fields)

    KKCHECKBOX(grid, "Show grid (off / on / auto)", CheckBox::State::Mixed)

    KKGROUP("Brush presets")
        KKSCROLLVIEW()
            KKBUTTON(p1,  "1 px - Detail")
            KKBUTTON(p2,  "2 px - Fine pen")
            KKBUTTON(p4,  "4 px - Pencil")
            KKBUTTON(p8,  "8 px - Brush")
            KKBUTTON(p12, "12 px - Marker")
            KKBUTTON(p16, "16 px - Bold")
            KKBUTTON(p24, "24 px - Wash")
            KKBUTTON(p32, "32 px - Broad")
            KKBUTTON(p48, "48 px - Large")
            KKBUTTON(p64, "64 px - Extra large")
        KKEND(presets)
    KKEND(presetGroup)

    KKLABEL(hint, "Select a preset or type a size from 1 to 64.")
    KKCONTAINER()
        KKBUTTON(apply, "OK")
        KKBUTTON(cancel, "Cancel")
    KKEND(buttons)

    void doesInit() override {
        setText("Paint options");
        setLayoutGrid(1);
        setSize(Tool::klickSize() * Vec {55, 26});
        fields.setLayoutGrid(2);
        fields.setGrow(true, false);
        fields.name.setGrow(true, false);
        fields.paper.setGrow(true, false);
        fields.brush.setGrow(true, false);
        grid.setGrow(true, false);
        grid.setTooltip("Off: no grid. On: always. Mixed: automatic at larger zoom.");
        presetGroup.setLayoutGrid(1);
        presetGroup.presets.setLayoutGrid(1);
        for (Node* child : presetGroup.presets.children()) {
            auto* button = child->as<Button>();
            button->setGrow(true, false);
            button->onClick = [this](Node* n) {
                fields.brush.setText(n->text().substr(0, n->text().find(' ')));
            };
        }
        hint.setGrow(true, false);
        buttons.setLayoutGrid(2);
        buttons.setGrow(true, false);
        buttons.apply.setGrow(true, false);
        buttons.cancel.setGrow(true, false);
        result = &buttons.cancel;
        buttons.apply.onClick = [this](Node* n) {
            if (!parseBrushSize(fields.brush.text())) {
                hint.setText("Enter a whole number between 1 and 64.");
                return;
            }
            result = n;
            close();
        };
        buttons.cancel.onClick = [this](Node*) { close(); };
    }

    void load(const PaintSettings& settings) {
        fields.name.setText(settings.name);
        fields.paper.setSelection(settings.paper);
        fields.brush.setText(std::to_string(settings.brushSize));
        grid.setState(settings.grid);
    }

    PaintSettings values() const {
        return {fields.name.text().empty() ? "Untitled" : fields.name.text(),
                parseBrushSize(fields.brush.text()),
                fields.paper.selection(), grid.state()};
    }
KKEND()

KKEXTEND(Dialog, PaintDialog)
    KKNODE(TabbedToolbar, toolbar)

    KKCONTAINER()
        KKSPLITTER()
            KKCONTAINER()
                KKLABEL(heading, "Layers / objects")
                KKTREEVIEW(layers)
            KKEND(layersPane)
            KKNATIVEVIEW(canvas)
        KKEND(work)

        KKSPLITTER(Splitter::Axis::Vertical)
            KKCONTAINER()
                KKLABEL(toolLabel, "Tool" )
                KKCOMBOBOX(tool, std::vector<std::string>{"Brush", "Eraser"}, 0)
                KKLABEL(sizeLabel, "Brush size (px)")
                KKCOMBOBOX(brushSize, brushSizes, 3, true)
                KKLABEL(colorLabel, "Color: Charcoal")
                KKNODESTACK(palette)
                KKCOLOR(colorPicker)
            KKEND(brushPane)
            KKCONTAINER()
                KKLABEL(title, "History")
                KKLIST(history)
                KKBUTTON(undoButton, KK::ttt("Undo", "Undo last stroke" /* tool tip text*/))
            KKEND(historyPane)
        KKEND(inspector)
    KKEND(workspace)

    KKCONTAINER()
        KKLABEL(message, "Ready")
        KKLABEL(dimensions, "640 x 420")
        KKBUTTON(options, "Options...")
    KKEND(status)

    PaintSettings settings;
    uint32_t color = colors[0].color;
    bool eraser = false;
    bool dragging = false;
    std::vector<Stroke> strokes;
    std::vector<std::string> events;
    NativeView* canvas = nullptr;
    TreeView* layers = nullptr;
    ComboBox* tool = nullptr;
    ComboBox* brushSize = nullptr;
    List* history = nullptr;
    Label* colorLabel = nullptr;

    void doesInit() override {
        setText("KlickKit Paint - Untitled");
        setLayoutGrid(1);
        setSize(Tool::klickSize() * Vec {135, 42});
        toolbar.setGrow(true, false);
        workspace.setLayoutGrid(2);
        auto workStyle = workspace.work.style();
        workStyle.widthWeight = 3;
        workspace.work.setStyle(workStyle);
        workspace.work.setFraction(0.24);
        workspace.inspector.setFraction(0.58);
        workspace.work.handle(0).setTooltip("Drag to resize the layer and canvas panes");
        workspace.inspector.handle(0).setTooltip("Drag to resize the brush and history panes");
        workspace.work.onReady = [this](Splitter*) { buildWorkspace(); };
        workspace.inspector.onReady = [this](Splitter*) { buildInspector(); };

        status.setLayoutGrid(3);
        status.setGrow(true, false);
        status.message.setGrow(true, false);
        status.dimensions.setSize(Tool::klickSize() * Vec {12, 1});
        status.options.onClick = [this](Node*) { openOptions(); };
        status.options.setTooltip("Change the document, brush and display preferences");

        toolbar.setTabs({
            {"Home", {
                {"File", {
                    {"New", [this] { newDocument(); }},
                    {"Open...", [this] { pickFile(FileDialog::Mode::Open); }},
                    {"Save...", [this] { pickFile(FileDialog::Mode::Save); }}
                }},
                {"Tools", {
                    {"Brush", [this] { selectTool(false); }},
                    {"Eraser", [this] { selectTool(true); }},
                    {"Undo", [this] { undo(); }}
                }},
                {"Canvas", {
                    {"Clear", [this] { clearDocument(); }},
                    {"Options...", [this] { openOptions(); }}
                }}
            }},
            {"View", {
                {"Grid", {
                    {"Off", [this] { changeGrid(CheckBox::State::Unchecked); }},
                    {"On", [this] { changeGrid(CheckBox::State::Checked); }},
                    {"Auto", [this] { changeGrid(CheckBox::State::Mixed); }}
                }},
                {"Workspace", {
                    {"Reset panes", [this] {
                        workspace.work.setFraction(0.24);
                        workspace.inspector.setFraction(0.58);
                    }},
                    {"Options...", [this] { openOptions(); }}
                }}
            }},
            {"Help", {
                {"KlickKit", {
                    {"About", [this] { demoNotice("About"); }},
                    {"Sample", [this] { sampleDocument(); }}
                }}
            }}
        });
        sampleDocument();
    }

    void buildWorkspace() {
        auto& pane = workspace.work.layersPane;
        pane.setLayoutGrid(1);
        pane.heading.setGrow(true, false);
        layers = &pane.layers;
        layers->setMinSize({120, 140});
        auto folder = swatch(Image::rgba(225, 180, 70), 16);
        auto drawing = swatch(colors[4].color, 16);
        layers->setItems({
            {"document", settings.name, folder, {
                {"background", "Paper"},
                {"drawing", "Drawing", drawing},
                {"guides", "Guides"}
            }}
        });
        layers->setSelected("drawing");
        layers->setTooltip("Native tree view with icons; layer selection is illustrative");
        layers->onChange = [this](TreeView* view) {
            setStatus("Layer: " + view->selected());
        };
        layers->onActivate = [this](TreeView*, const std::string& id) {
            setStatus("Activated: " + id + " (demo)");
        };

        canvas = &workspace.work.canvas;
        canvas->setGrow(true, true);
        canvas->setMinSize({260, 200});
        canvas->setTooltip("Drag to draw. Select a color or change the brush size.");
        canvas->onMouseInput = [this](Node*, Node::MouseInput* input) { draw(input); };
#if defined(_WIN32) || defined(__APPLE__) || defined(KLICKKIT_GTK)
        canvas->onPaint = [this](NativeView* view) { paintPage(view, settings, strokes); };
#endif
    }

    void buildInspector() {
        auto& brushPane = workspace.inspector.brushPane;
        brushPane.setLayoutGrid(1);
        brushPane.toolLabel.setGrow(true, false);
        brushPane.sizeLabel.setGrow(true, false);
        brushPane.colorLabel.setGrow(true, false);
        tool = &brushPane.tool;
        tool->setGrow(true, false);
        tool->setTooltip("Native read-only combo box");
        tool->onChange = [this](List* list) { selectTool(list->selection() == 1); };

        brushSize = &brushPane.brushSize;
        brushSize->setGrow(true, false);
        brushSize->setTooltip("Choose a preset or enter a size between 1 and 64");
        brushSize->onChange = [this](List*) {
            if (int size = parseBrushSize(brushSize->text())) {
                settings.brushSize = size;
                setStatus("Brush size: " + std::to_string(size) + " px");
            } else {
                setStatus("Enter a brush size from 1 to 64");
            }
        };

        brushSize->onCommit = [this](ComboBox* box) {
            if (int size = parseBrushSize(box->text())) settings.brushSize = size;
            box->setText(std::to_string(settings.brushSize));
            setStatus("Brush size: " + std::to_string(settings.brushSize) + " px");
        };
        brushSize->onCancel = [this](ComboBox* box) {
            if (int size = parseBrushSize(box->text())) settings.brushSize = size;
            setStatus("Brush size edit cancelled");
        };

        colorLabel = &brushPane.colorLabel;
        auto* palette = &brushPane.palette;
        palette->setLayoutGrid(4);
        palette->setGrow(true, false);
        for (const auto& entry : colors) {
            auto* box = palette->pushNode<ImageBox>(entry.name, swatch(entry.color));
            box->setTooltip(entry.name);
            box->onClick = [this, entry](Node*) {
                color = entry.color;
                colorLabel->setText(std::string("Color: ") + entry.name);
                selectTool(false);
            };
        }

        auto& historyPane = workspace.inspector.historyPane;
        historyPane.setLayoutGrid(1);
        historyPane.title.setGrow(true, false);
        history = &historyPane.history;
        history->setItems(events);
        history->setSelection(int(events.size()) - 1);
        history->setGrow(true, true);
        history->setTooltip("Recent actions; use Undo to remove the last stroke");
        history->onChange = [this](List* list) {
            int selected = list->selection();
            if (selected >= 0 && selected < int(list->items().size()))
                setStatus(list->items()[selected]);
        };
        auto* undoButton = &historyPane.undoButton;
        undoButton->setGrow(true, false);
        undoButton->onClick = [this](Node*) { undo(); };
    }

    void setStatus(const std::string& text) { status.message.setText(text); }

    void record(std::string event) {
        setStatus(event);
        events.push_back(std::move(event));
        if (events.size() > 25) events.erase(events.begin());
        if (history) {
            history->setItems(events);
            history->setSelection(int(events.size()) - 1);
        }
    }

    void refresh() { if (canvas) canvas->invalidate(); }

    void selectTool(bool useEraser) {
        eraser = useEraser;
        if (tool && tool->selection() != int(eraser))
            tool->setSelection(int(eraser));
        setStatus(eraser ? "Eraser selected" : "Brush selected");
    }

    void changeGrid(CheckBox::State state) {
        settings.grid = state;
        refresh();
        setStatus(state == CheckBox::State::Checked ? "Grid on" :
                  state == CheckBox::State::Mixed ? "Automatic grid" : "Grid off");
    }

    void draw(Node::MouseInput* input) {
        using Action = Node::MouseInput::Action;
        Page page(canvas->size());
        if (input->action == Action::Cancel ||
            (input->action == Action::Release && input->button == 1)) {
            if (dragging) {
                dragging = false;
                canvas->releaseMouse();
                record(strokes.back().eraser ? "Eraser stroke" : "Brush stroke");
                input->handled = true;
            }
            return;
        }
        if (!dragging &&
            (input->action == Action::Press || input->action == Action::DoubleClick) &&
            input->button == 1) {
            if (!page.contains(input->position)) return;
            canvas->setFocus();
            canvas->captureMouse();
            dragging = true;
            strokes.push_back({color, settings.brushSize, eraser, {}});
        } else if (!dragging || input->action != Action::Move) {
            return;
        }
        input->handled = true;
        auto point = page.documentPoint(input->position);
        auto& points = strokes.back().points;
        if (points.empty() || point != points.back()) {
            points.push_back(point);
            refresh();
        }
    }

    void finishStroke() {
        if (dragging) {
            dragging = false;
            if (canvas) canvas->releaseMouse();
        }
    }

    void undo() {
        finishStroke();
        if (strokes.empty()) { setStatus("Nothing to undo"); return; }
        strokes.pop_back();
        record("Undo stroke");
        refresh();
    }

    void newDocument() {
        finishStroke();
        strokes.clear();
        events.clear();
        settings.name = "Untitled";
        updateTitle();
        record("New canvas");
        refresh();
    }

    void clearDocument() {
        finishStroke();
        if (strokes.empty()) return;
        MessageDialog confirm;
        confirm.setText("Clear drawing");
        confirm.message = "Clear all strokes from the current canvas?";
        if (confirm.showModal() == &confirm.bottomRow.buttonOK) {
            strokes.clear();
            record("Canvas cleared");
            refresh();
        }
    }

    void sampleDocument() {
        finishStroke();
        // A little original sketch to make the resized canvas easy to see.
        strokes = {
            {colors[4].color, 8, false, {{66, 300}, {155, 162}, {238, 290}, {320, 125}, {436, 299}}},
            {colors[3].color, 10, false, {{63, 317}, {165, 312}, {312, 327}, {451, 313}, {569, 325}}},
            {colors[2].color, 8, false, {{459, 87}, {483, 76}, {506, 84}, {518, 105}, {510, 129}, {487, 140}, {463, 133}, {450, 110}, {459, 87}}},
            {colors[1].color, 6, false, {{83, 92}, {100, 79}, {117, 92}, {133, 79}, {151, 92}}}
        };
        events.clear();
        settings.name = "Sample sketch";
        updateTitle();
        record("Sample sketch loaded");
        refresh();
    }

    void updateTitle() {
        setText("KlickKit Paint - " + settings.name);
        if (layers) {
            auto items = layers->items();
            items.front().text = settings.name;
            layers->setItems(std::move(items));
        }
    }

    void openOptions() {
        finishStroke();
        PaintOptions dialog;
        dialog.load(settings);
        if (dialog.showModal() != &dialog.buttons.apply) return;
        settings = dialog.values();
        if (brushSize) brushSize->setText(std::to_string(settings.brushSize));
        updateTitle();
        refresh();
        record("Options applied");
    }

    void pickFile(FileDialog::Mode mode) {
        finishStroke();
        FileDialog picker;
        picker.mode = mode;
        picker.title = mode == FileDialog::Mode::Open ? "Open drawing (demo)" : "Save drawing (demo)";
        picker.defaultExtension = "png";
        picker.filters = {{"Image files", "*.png;*.jpg;*.bmp"}, {"All files", "*.*"}};
        if (auto path = picker.showModal(this)) setStatus("Selected: " + *path + " (no file I/O)");
    }

    void demoNotice(const std::string& action) {
        finishStroke();
        MessageDialog message;
        message.setText(action == "About" ? "About KlickKit Paint" : action + " (demo)");
        message.message = action == "About"
            ? "KlickKit Paint showcases the native controls and composite widgets. Drawing, undo and options work; file I/O and real layers are not implemented."
            : action + " is a placeholder for a future file dialog. No files are read or written.";
        message.showModal();
    }
KKEND()
// clang-format on

} // namespace

int main() {
    PaintDialog form;
    form.showModal();
    return 0;
}
