# KlickKit

A very easy to use cross platform GUI library.
Small, efficient, easy to learn, rapid to use.

## Purpose

### No competition
KlickKit does not try to compete against the established frameworks
like Qt, GTK and such. It provides native Win32, GTK 3 and Cocoa backends.

It's not designed to have the latest feature included. If you're
happy with your current framework, that's fine.

### Pure C++
You're a C++ programmer and don't want to learn Tcl or Lua?
Don't want to write code for initializing, and passing C structs to
global functions?
Don't want external programs pre-processing your code?

KlickKit uses a standard C++ compiler and system libraries.
No third-party GUI dependencies on Windows or macOS. GTK 3 is used on Linux/BSD.

### Low Specs
Instead, it targets to replace very low dependency, low resource,
easy to use frameworks like Tcl/Tk or even console based frameworks.
It's designed to be statically linked. This library is not larger than
your main program.

### Liberate License
Just link this thing statically and live happily ever after.

### Simple Syntax
The syntax for creating useful dialogues is designed to be completely
different from other frameworks and aims to be as compact as possible.

How long does it take one to learn Qt or Gtk?
Take a look at KlickKit's examples. Within a few minutes you will know all
KlickKit provides. Everything. Completely.

The main goal to to design complex dialogues in a readable way.

Also, there's no complex message system. Each widget only has a very
limited way to react on changes. A classic text edit control has
10s of messages it will send. KlickKit usually just reacts to `onChange`.

This framework will keep you focused on your project. It will not keep you
busy trying to find out how to use it.

### UI is Data
We were all trained to separate input from data and data from output.
While this is a good advice for many cases, in some it is not.
KlickKit defines UI elements (widgets, windows, controls...).
They are called `Node`, here.

The UI is a class, that contains the data.

This class can serialize from and to files and/or strings.

No need to separate data from UI and write lines of getThis(), setThat().

Each widget (called `Node`) knows it's type and the member name as a text.


## Building on Windows, Linux/BSD and macOS

CMake selects one backend automatically: Win32 on Windows, Cocoa/AppKit on
macOS and GTK 3.24 on other Unix systems. The application headers and
declaration macros remain pure C++23. Cocoa is implemented in Objective-C++;
no Swift or Qt dependencies are required. Build and link on the corresponding
operating system, using a C++23-capable compiler. GUI creation and callbacks
must run on the native UI thread (the process main thread on macOS).

On Debian/Ubuntu install the build dependencies:

```sh
sudo apt install build-essential cmake pkg-config libgtk-3-dev libepoxy-dev
```

On BSD install the equivalent GTK 3, libepoxy, CMake and pkg-config packages.
On macOS install Xcode or the Xcode command line tools. On Windows use
Visual Studio with the C++ desktop workload.

```sh
cmake -S . -B build -DKLICKKIT_BUILD_MODEL_TESTS=ON -DKLICKKIT_BUILD_NATIVE_TESTS=ON
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

Native tests require a graphical session. On a headless Linux machine use
`xvfb-run -a ctest --test-dir build -C Debug --output-on-failure` (install
Xvfb and xauth). Model tests use a fake backend and do not open windows.

The new backends preserve the platform-specific nature of `nativeWnd`
(`GtkWidget*` or `NSView*`, with `NSWindow*` for a Cocoa dialog).
Some controls have a native scroll-view wrapper. During `NativeView::onPaint`,
`nativePaintContext` is an HDC (Win32), `cairo_t*` (GTK), or `CGContextRef`
(Cocoa); it is not valid outside the callback. The paint and OpenGL examples
include rendering on all three platforms. Native widgets have platform
font metrics and insets; exact pixel appearance is not guaranteed.

GTK and Cocoa use their native tab control and a shared aligned content
view. All four button icon positions, checkbox mixed state, tree icons,
selection/expansion/activation, and drop-intent callbacks are implemented.
Tabs can be locked without disabling their contents. Composite widgets
(toolbar, splitters and color picker) remain portable.

### Platform-specific limitations

- GTK uses GtkGLArea with driver-provided depth/stencil buffers. It cannot
  request an exact MSAA count through the public GtkGLArea API;
  `actualSamples()` reports what is available. The context becomes current
  after realization, typically at first paint.
- Cocoa uses NSOpenGLView with Apple's deprecated OpenGL API and supports
  core profiles 3.2 and 4.1 (a 3.3 request uses 4.1). Multisampling falls
  back to zero if necessary. Availability depends on macOS and hardware.
  Apple recommends Metal for new graphics applications.
- GTK window placement is subject to the window manager/compositor;
  Wayland may ignore explicit positioning. Cocoa's dialog icon is an
  application/Dock icon, not a per-window title-bar icon.
- For Cocoa, file filter glob patterns are reduced to native extension
  filters when possible. GTK accepts the native glob patterns.
- Native controls and GL driver behaviour need validation on real desktops;
  headless smoke tests cannot validate appearance or GPU capabilities.

# Naming Conventions

## Design
Since there are many mature frameworks, this relatively new one must follow
a very reliable naming convention.

### Property Getters
All properties of a Node can be accessed by function with
the lower case property name. There's no "get" prefix. This keeps your code
short. Most even are const.

### Property Setters
All property setter functions just start with `set`.

### does-Overrides
Some Nodes have functions you can override when creating your own
derived Nodes. These start with `does`, like `bool Dialog::doesClose()`.

Usually you want these function within your derived classes definition.

### on-Callbacks
Every callback, the native UI sends to your Node, starts with `on`
and is a `std::function`. In most cases simply
`std::function<void(Node*)>`.

The `on...` callbacks bubble up to the first parent Node, that
implements a handler for it. This way you can handle keyboard
messages for all child nodes in the parent dialog.

You will most likely set these functions in the `doesInit()` override.


# Attributes

## Visible
Hiding a widget, hides all children. Showing it, shows all non-hidden
children. This way you can very quickly toggle a whole group of widgets.

## Enabled
Same behavior as for visibility. 




## Native tree view

`KKTREEVIEW(tree)` declares a regular native, self-scrolling widget. Supply
a hierarchy of `KK::TreeItem` objects, assigning stable unique IDs:

```cpp
tree.setItems({
    {"root", "Projects", {
        {"cpp", "C++", {
            {"kk", "KlickKit"}
        }}
    }}
});
tree.onChange = [](KK::TreeView* t) {
    std::cout << t->selected() << '\n';
};
```

The reusable `KK::TreeItem` type and `KK::Tree` (vector of root items)
are defined in `treeitem.h`, independently of the GUI. A tree can also
be used by a future menu control. Constructors accept ID and text,
optional `KK::Image` and optional child items. TreeView owns its copy.
`setSelected(id)` selects and reveals an item; an empty ID clears selection.
`setExpanded(id, expanded)` controls a branch and `isExpanded(id)` queries
its expansion state. New branches start collapsed; retained IDs keep
their expansion state when replacing the tree. Selection and expansion
belong to the view, not the shared tree data.
`onChange`, `onExpand` and `onActivate` report native user interactions.
The model is backend-independent. The platforms use a Win32 tree control,
GtkTreeView and NSOutlineView respectively, with native image support.
See `examples/tree-view.cpp`.

Composite widgets such as `KK::Splitter` and `KK::TabbedToolbar` are declared
in `klickkit_extra.h`.

### Splitters

Like `KKCONTAINER()`, `KKSPLITTER()` opens a scope, closed by
`KKEND(instanceName)`. Every direct child is a resizable pane, with a
draggable handle inserted automatically between consecutive children:

```cpp
KKSPLITTER() // horizontal by default
    KKTREEVIEW(tree)
    KKNATIVEVIEW(canvas)
    KKSPLITTER(KK::Splitter::Axis::Vertical)
        KKLIST(properties)
        KKLIST(history)
    KKEND(inspector)
KKEND(workspace)
```

All declared widgets remain ordinary members (e.g. `workspace.canvas` or
`workspace.inspector.history`). Nest containers to make a pane containing
multiple controls. Splitters start with equal weights; in `doesInit()` call
`workspace.setWeights({1, 3, 1})` to configure the initial proportions.
For two panes, `setFraction(0.35)` is a convenience. Dragging a handle adjusts
its two neighboring panes while respecting their minimum sizes.

Handles are owned by the splitter, and can be customized using
`workspace.handle(0)`, `workspace.handle(1)`, etc. No `pushNode()` or
manual handle declarations are needed. The previous fixed `first`, `second`
and `grip` members have been replaced by declared panes and `handle(index)`.


### Dialog sizing and modal focus

Dialogs grow automatically to fit their minimum layout, including nested
grids, native widget frames and the spacing between tracks.
`layoutMinSize(false)` returns the required client size;
`layoutMinSize(true)` (the default) also includes the node's own native
frame. Both include the space needed by the laid-out children.

On Win32, ordinary modal dialogs are centered in the calling window's
monitor work area (excluding taskbars) after their initial layout has
been calculated, before showing them. If no caller is active, the monitor
under the mouse is used. Oversized dialogs retain their layout size and
are aligned to the work area's top/left on axes where they cannot fit.
Non-modal windows and anchored `Bubble` flyouts retain their positions.
The placement geometry can be tested independently of Windows with
`g++ -std=c++23 -Isrc tests/modal_position.cpp -o modal_position_test`.

On Win32, closing a modal dialog reactivates the window that opened it
and restores its previously focused widget if that widget still exists,
is visible and is enabled. Nested dialogs restore their immediate caller.

### Tab controls and separators

A tab control is a container, just like `KKCONTAINER()`. It places its
children in the native tab's display area (white/system window background
on Win32), below the tab headers and inside the frame:

```cpp
KKTABCONTROL(std::vector<std::string>{"General", "Advanced"}, 0)
    KKLABEL(description, "General settings")
    KKSEPARATOR(divider)
    KKBUTTON(apply, "Apply")
KKEND(settings)
```

In `doesInit()`, set `settings.onChange = [this](KK::TabControl* tabs) { ... };`
to update the shared page contents for the selected tab. `setItems()` and
`setSelection()` remain silent programmatic setters. Direct children can
be any KlickKit widgets or containers (including nested tabs); switching
the selected header does not destroy or recreate them. The old leaf-style
`KKTABCONTROL(name, ...)` syntax and `List*` tab callback are replaced by
the scoped macro and `TabControl*` callback.

Use `settings.lockSelection(true)` to prevent user tab switching without
disabling the current page or its children. The same API is available on
`TabbedToolbar`, so its active command buttons and flyouts stay usable:

```cpp
toolbar.lockSelection(true);
toolbar.selectTab(1); // Programmatic selection still works.
toolbar.lockSelection(false);
```

`selectionLocked()` reports the lock state. Unlocking does not change the
selection, and blocked selection attempts do not fire `onChange`.
`setEnabled(false)` still disables the entire container. On Win32, the
native tab strip alone is disabled while locked. Other backends should
honor the lock at creation, on `UM_SelectionLock`, and before accepting
user selection changes.

Separators are one-pixel lines by default. Rows or columns that consist
only of separators have at most one pixel of spacing on either side;
normal widget spacing is unchanged. The Win32 backend paints the full
line on invalidation rather than relying on an etched static control.

On a Windows desktop, configure with `-DKLICKKIT_BUILD_NATIVE_TESTS=ON`
and build/run the `win32_tabs_test` target (or use CTest). It checks
native page bounds, child notifications, background color and separator
size/repainting before and after resize.

## Paint example

Run the `paint` target for a compact showcase of KlickKit's native and
composite widgets. The Home/View/Help toolbar uses the native single-row
`TabControl`, with framed command groups that retain their captions and
replace their actions with a single `...` flyout button when the window narrows.
At very narrow widths they fold into a framed More group. A native horizontal
`Separator` (also available vertically) divides the toolbar from the workspace.
Resizing within the same overflow configuration preserves the command controls.
The commands now live inside the native tab frame, with the tab's page
background behind the controls. Drag the horizontal and vertical
splitters (with native resize cursors), select a tree item,
choose a color from the image swatches, and draw on the native canvas.
Brush, eraser, Undo, Clear, paper and grid settings work in memory.

Open Options to see a modal dialog with a text input, both kinds of combo
box, a three-state checkbox and a scrollable brush-preset gallery. The layer
tree remains illustrative. Open and Save now show native file pickers, but
the example does not read or write image files or implement real compositing.

The Win32 canvas uses the HDC exposed by NativeView. To exercise the shared
GUI model without Windows, build the smoke test separately:

```sh
g++ -std=c++23 -Isrc tests/paint_demo.cpp src/klickkit.cpp src/treeview.cpp src/htmlview.cpp \
    src/klickkit_native.cpp src/klickkit_extra.cpp src/image.cpp \
    src/xpm_image.cpp src/unicode.cpp -o paint_demo_test
./paint_demo_test
```


## Mouse input and editable combos

`Node::MouseInput` (also `KK::MouseInput`) provides an explicit action,
the changed button (1 = left, 2 = right, 3 = middle, 4/5 = extra), held-button
bits, client and screen positions, native wheel deltas and modifier keys.
Events bubble from their source up the widget hierarchy. Set `handled = true`
to stop bubbling and suppress the control's normal action. A capture loss or
native cancellation emits Cancel; deliberately releasing capture does not.
Splitter and paint dragging use Press/Move/Release/Cancel instead of inferring
presses from held-button bits.

Editable combo events:
- `onChange(List*)`: live user text/selection changes.
- `onCommit(ComboBox*)`: Enter, accepted dropdown selection, or focus loss
  after a changed value.
- `onCancel(ComboBox*)`: Escape/canceled dropdown; the pre-edit value has
  already been restored when the callback runs (without an extra onChange).
Programmatic setters are silent.

## HtmlView (optional)

`KKHTML(web)` embeds the native browser engine: Edge WebView2 (Windows),
WebKitGTK (GTK 3), or WKWebView (macOS). Enabled with
`-DKLICKKIT_ENABLE_HTML=ON`; disabled by default, with no additional browser
dependencies in the default build. Using an HtmlView with a disabled backend
reports an explicit error. No bundled Chromium, Qt, or browser process is
needed for ordinary KlickKit controls.

- **Windows:** use MSVC and the Microsoft.Web.WebView2 NuGet SDK. Extract the
  package and point CMake at its directory using
  `-DKLICKKIT_WEBVIEW2_SDK_DIR=path/to/Microsoft.Web.WebView2.1.0.4443.33`.
  The architecture-matched static loader is linked into the executable; no
  WebView2Loader.dll needs distribution. The installed Evergreen WebView2
  Runtime is initialized asynchronously only when an HtmlView is created.
  Missing runtime errors are reported through `onError`. WebView2 stores its
  profile in LocalAppData/KlickKit/WebView2.
- **GTK:** install WebKitGTK 4.1 (2.40 or newer), e.g.
  `sudo apt install libwebkit2gtk-4.1-dev` on Debian/Ubuntu.
- **macOS:** the OS supplies WebKit.framework; no extra SDK package.

```cpp
KKEXTEND(Dialog, HtmlDialog)
    KKHTML(web)
    KKLABEL(status)

    void doesInit() override {
        setLayoutGrid(1);
        web.onReady = [](HtmlView* view) {
            view->executeJavaScript("document.body.style.color = 'navy'");
        };
        web.onMessage = [this](HtmlView*, std::string message) {
            status.setText(message);
        };
        web.onError = [this](HtmlView*, std::string error) {
            status.setText(error);
        };
        web.setHtml(R"HTML(<button onclick="klickkit.postMessage('Hello from HTML')">Click</button>)HTML");
    }
KKEND()
```

All input is UTF-8. Call `setHtml` for application-provided content or
`setUrl` for a URL. Both can be called before showing the dialog.
`onReady` runs on the UI thread after the document has loaded and the inline
message bridge is installed. `ready()` and `error()` expose state.
Scripts passed to `executeJavaScript` before readiness are queued; replacing
the requested document clears its queued scripts. JavaScript runs
asynchronously, and no return value is exposed. Script error reporting is
engine-dependent. WebView2 limits inline HTML to 2 MB per document.

Use `klickkit.postMessage(text)` from trusted inline HTML after readiness.
URL-loaded documents cannot invoke the C++ message callback, and popups are
suppressed. Only supply trusted HTML, including its scripts and subresources,
and validate incoming messages in your own application. This is not a
sandbox for arbitrary untrusted inline HTML. Call all methods on the UI thread.

### Markdown

`HtmlView::setMarkdown()` renders UTF-8 CommonMark, using the bundled
[Markus](https://github.com/ryanmcdermott/markus) library. No extra download or
linking is necessary. It uses the same navigation and readiness semantics as
`setHtml()` and provides a basic light/dark document style.

```cpp
web.setMarkdown("# Hello, KlickKit!\n\nThis is **Markdown**.");
```

For custom HTML documents, use the conversion helper from `klickkit_extra.h`:

```cpp
std::string html = KK::markdownToHtml("# Title\n\nA *paragraph*.");
```

The helper returns an HTML fragment and works even when
`KLICKKIT_ENABLE_HTML=OFF`. It supports CommonMark (not GitHub-specific table,
task-list or strikethrough extensions). Markus preserves raw HTML, so use
`setMarkdown()` only with trusted content, just like `setHtml()`; it is not
an HTML sanitizer.

Markus is vendored unmodified at revision
`d7711dcb8e7b769f4cb6c63fb9c09479d0e9eff1`; its MIT license is in
`src/third_party/markus/LICENSE.md`.

The optional `html-view` example demonstrates HTML-to-C++ messages, C++-to-HTML
JavaScript, Markdown rendering, URL navigation, and error handling.

## OpenGLView

Declare `KKOPENGLVIEW(canvas)`, or use `OpenGLView` directly. Configure the
version, depth/stencil bits and requested samples before its first paint or
`makeCurrent()`. The Win32 backend creates a native WGL context lazily,
requests a core profile for OpenGL 3.2 and newer, and checks depth/stencil
precision using WGL attributes when available. It tries alternative formats,
then fewer MSAA samples (including zero), without reducing the requested
depth/stencil precision. Unsupported context/format requests report an error rather than
silently returning an older GL version. `actualSamples()` reports the selected
sample count.

```cpp
canvas.majorVersion = 3;
canvas.minorVersion = 3;
canvas.samples = 4;
canvas.onGLInit = [](KK::OpenGLView* view) {
    // Initialize a modern GL loader and create GL resources here.
};
canvas.onGLPaint = [](KK::OpenGLView* view) {
    // Draw with this view's context current.
};
canvas.onGLDestroy = [](KK::OpenGLView* view) {
    // Release application GL resources.
};
```

All GL callbacks run on the native UI thread with the context current.
KlickKit sets the viewport and swaps buffers for onGLPaint; call
`invalidate()` to request another frame. `makeCurrent()` activates this
view explicitly and may throw when context creation fails. Modern functions
beyond the system OpenGL imports require your own loader. Run the new
`opengl` example for a minimal native demonstration.

## ITXT images

`itxt_image.h` reads and writes a lossless, Git-friendly 32-bit image
format using the `.itxt` extension:

```cpp
auto image = KK::readItxtImage("icon.itxt");
bool saved = KK::writeItxtImage("icon_copy.itxt", image);
```

All bytes are encoded as two uppercase hexadecimal ASCII characters (00
through FF). The first four bytes are the width and height, each an
unsigned 16-bit big-endian number. Pixels follow in row-major order
(top to bottom, left to right), with four bytes per pixel in big-endian
RGBA order (RRGGBBAA).
CR and LF are ignored on input, including between hex digits. The
writer emits LF after the header and after each row for readable diffs.

For example, this is a 2-by-2 image containing red, green, blue and
transparent black:

```text
00020002
FF0000FF00FF00FF
0000FFFF00000000
```

The format preserves all four channels, including the RGB values of
fully transparent pixels. Zero dimensions, truncated data, extra data,
non-hex characters and dimensions exceeding KlickKit's Image limits are
rejected. Failed reads return an empty Image; failed writes return false.
Files written using the original little-endian header are not automatically
detected: swap the two bytes of each dimension to convert them. Pixel data
is unchanged.

Run the standalone ITXT regression tests with:

```sh
g++ -std=c++23 -Isrc tests/itxt_image_test.cpp src/itxt_image.cpp src/image.cpp -o itxt_image_test
./itxt_image_test
```

## Toolbar actions and native pickers

Toolbar actions retain the original label/callback initializer and optionally
accept an icon, tooltip, enabled, checkable, and checked state. Checkable actions
toggle before calling onClick; state is retained across tabs and flyouts.
Read it with `toolbar.action(tab, group, index)`. Update enabled and checked
state via `setActionEnabled` and `setActionChecked`.

Ribbon actions display their captions below their icons. Collapsed-group
flyouts display icons to the left of the captions to keep rows compact.
The toolbar accounts for the native icon dimensions and text when sizing
buttons, folding groups and reserving a common ribbon height across tabs.

Ordinary buttons keep their existing left-aligned icon by default. Change
the native image position with `Button::setIconPosition()`, e.g.:

```cpp
button.setSize({96, 64});
button.setIconPosition(KK::Button::IconPosition::Above);
button.setIcon(icon);
```

All four positions (Left, Right, Above and Below) are supported by the
Win32 button image-list API, GtkButton image position and NSButton image
position. Backends read `iconPosition()` at creation and on
`UM_ButtonIcon`. Normal buttons still use the
size set by the application's layout; toolbar actions are sized
automatically.

`klickkit_extra.h` also provides single-selection modal pickers. Return
values are `std::optional` (empty means canceled), with UTF-8 filesystem paths
and KK's packed RGBA color format. File and folder dialogs use the platform
pickers; ColorDialog is composed of ordinary KlickKit controls.

```cpp
KK::FileDialog file;
file.mode = KK::FileDialog::Mode::Save;
file.filters = {{"PNG image", "*.png"}, {"All files", "*.*"}};
file.defaultExtension = "png";
if (auto path = file.showModal(this)) {
    // User selected a path.
}

KK::FolderDialog folder;
auto directory = folder.showModal(this);

KK::ColorDialog picker;
picker.color = KK::Image::rgba(30, 100, 240);
picker.allowTransparency = false; // Optional; only accept opaque colors.
auto selectedColor = picker.showModal(this);
```

For a color-picker button, use `KKCOLOR` from `klickkit_extra.h`. It derives
from `ImageBox`, shows a solid color swatch sized to `Tool::klickSize()` by
default, and opens the KlickKit color dialog on click. The picker has a
4-by-4-klick preview (with a checkerboard for transparency), a 27-swatch
palette, RGB inputs (0-255), HSV inputs (hue 0-360 degrees, saturation/value
0-100%), and a transparency combo box (0-100% in 10% steps).

RGB, HSV and the preview stay synchronized. Invalid or incomplete numeric
input disables OK; changing tabs restores the last valid values. Alpha
is preserved exactly until a transparency step is chosen, even if the
initial alpha is not on a 10% step. 0% transparency is fully opaque.

```cpp
// Dialog member:
KKCOLOR(accent, KK::Image::rgba(30, 100, 240))
KKCOLOR(opaqueAccent, KK::Image::rgba(30, 100, 240), false)

// In doesInit():
accent.onChange = [](KK::Color* c) {
    auto selected = c->color();
    // Update the application's accent color here.
};
accent.setColor(KK::Image::rgba(255, 0, 0));
```

Omit the constructor color for black. The optional third argument
(or the public `allowTransparency` flag) hides the transparency controls
and ensures an accepted color has alpha 255. `setColor()` updates the swatch without
firing `onChange`. The callback runs only when the user accepts a changed color;
canceling or confirming the same color leaves the widget unchanged.

The `features` example demonstrates these controls. Other backends can
implement the optional GL/picker hooks on KlickKitNative; unsupported
capabilities throw rather than masquerading as cancellation.

Backend-independent regression tests can be run with:

```sh
g++ -std=c++23 -Isrc tests/extended_controls.cpp src/klickkit.cpp src/treeview.cpp src/htmlview.cpp \
    src/klickkit_native.cpp src/klickkit_extra.cpp src/image.cpp \
    src/xpm_image.cpp src/unicode.cpp -o extended_controls_test
./extended_controls_test
```

## XPM3 images

`xpm_image.h` supports XPM image definitions as either the original
C-string array or a vector of unquoted lines:

```cpp
std::vector<std::string> definition = {
    "2 2 2 1",
    "  c None",
    "X c #ff0000",
    " X",
    "X "
};
auto image = KK::xpmImage(definition);

auto lines = KK::xpmImageLines(image);
bool saved = KK::writeXpmImage("icon.xpm", image);
auto loaded = KK::xpmImage(KK::readXpmImage("icon.xpm"));
```

Export preserves opaque RGB colors if they fit in the 64-entry palette,
otherwise it uses weighted median-cut color reduction. One palette entry
is reserved for transparency when needed. Alpha below 128 becomes `None`;
all other pixels become opaque. The exporter uses one character per pixel
and writes a standard XPM3 C array.

The file reader extracts quoted strings and skips C/C++ comments; it is
not a general C parser. The decoder accepts hexadecimal RGB colors,
`None`, and the framework's existing common X11 color names (not the
entire X11 color database). Invalid definitions return an empty image;
unreadable files return an empty vector and failed writes return false.

Run the standalone XPM regression tests with:

```sh
g++ -std=c++23 -Isrc tests/xpm_image_test.cpp src/xpm_image.cpp src/image.cpp -o xpm_image_test
./xpm_image_test
```
