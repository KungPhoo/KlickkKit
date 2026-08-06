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
Don't want to fight initializing, and passing C structs and global functions?
Don't want external programs preprocessing your code?

KlickKit uses a standard C++ compiler and system libraries.
No dependencies.

### Low Specs
Instead, it targets to replace very low dependency, low resource,
easy to use frameworks like Tcl/Tk or even console based frameworks.
It's designed to be statically linked. This library is not larger than
your main program.

### Liberate License
Just link this thing statically and live happily ever after.

### Simple Syntax
The syntax for creating useful dialogues is designed to be completely
different from other frameworks and tries to be as compact as possible.

How long does it take one to learn Qt or Gtk?
Take a look at the examples. Within a few minutes you will know all
KlickKit provides. Everything. Completely.

The main goal to to design complex dialogues in a readable way.

Also, there's no complex message system. Each widget only has a very
limited way to react on changes. A classic text edit control has
10s of messages it will send. KlickKit's `Text` just has `onTextChange`.

This framework will keep you focused on your goal.

### UI is Data
We all learned to separate input from data and data from output.
While this is a good advice for many cases, in some it is not.
KlickKit defines UI elements (widgets, windows, controls...).
They are called `Node`, here.

The UI is a class, that contains the data.

This class can serialize from and to files and/or strings.

No need to separate data from UI and write lines of getThis(), setThat().

Each widget (called `Node`) knows it's type and the member name as a text.


# Attributes

## Visible
Hiding a widget, hides all children. Showing it, shows all non-hidden
children. This way you can very quickly toggle a whole group of widgets.

## Enabled
Same behavior as for visibility. 



