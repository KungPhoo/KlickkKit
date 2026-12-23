# KlickKit

A very easy to use cross platform GUI library.
Small, efficient, easy to learn, rapid to use.

## Purpose

### No competition
KlickKit does not try to compete against the established frameworks
like Qt, Gtk and such. It might even provide a backend for them.

It's not designed to have the latest feature included. If you're
happy with your current framework, that's fine.

### Pure C++
You're a C++ programmer and don't want to learn Tcl or Lua?
Don't want to write code for initializing, and passing C structs to
global functions?
Don't want external programs pre-processing your code?

KlickKit uses a standard C++ compiler and system libraries.
No dependencies (on Windows).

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
The model is backend-independent; the Win32 backend implements the control
and owns its native image list. See `examples/tree-view.cpp`.

Composite widgets such as `KK::Splitter` and `KK::TabbedToolbar` are declared
in `klickkit_extra.h`.

## Paint example

Run the `paint` target for a compact showcase of KlickKit's native and
composite widgets. The Home/View/Help toolbar uses the native single-row
`TabControl`, with framed command groups that retain their captions and
replace their actions with a single `...` flyout button when the window narrows.
At very narrow widths they fold into a framed More group. A native horizontal
`Separator` (also available vertically) divides the toolbar from the workspace.
Resizing within the same overflow configuration preserves the command controls. `TabControl` can also be used independently with
`setItems`, `setSelection` and `onChange` (like List). It is a tab selector;
place the page content in a sibling container. Drag the horizontal and vertical
splitters (with native resize cursors), select a tree item,
choose a color from the image swatches, and draw on the native canvas.
Brush, eraser, Undo, Clear, paper and grid settings work in memory.

Open Options to see a modal dialog with a text input, both kinds of combo
box, a three-state checkbox and a scrollable brush-preset gallery. The layer
tree and file commands are illustrative; the example does not read or write
image files or implement real compositing.

The Win32 canvas uses the HDC exposed by NativeView. To exercise the shared
GUI model without Windows, build the smoke test separately:

```sh
g++ -std=c++23 -Isrc tests/paint_demo.cpp src/klickkit.cpp src/treeview.cpp \
    src/klickkit_native.cpp src/klickkit_extra.cpp src/image.cpp \
    src/xpm_image.cpp src/unicode.cpp -o paint_demo_test
./paint_demo_test
```
