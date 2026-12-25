# GTK made Qt

Compile GTK 1.2, GTK 2, GTK 3 and GTK 4 programs - unmodified, as plain C -
and run them on Qt 6 (or Qt 5.15). No GTK is needed to build or to run them:
the programs become ordinary Qt applications that follow the desktop's Qt
style and run natively on Wayland, X11, Windows and macOS.

Copyright (C) 2010-2014 Johan Thelin, Robin Burchell (gqt) and contributors.
Licensed under the LGPL 2.1 or later with a static linking exception; see
[COPYING](COPYING).

| Leafpad, real GTK 2 | Leafpad, same source on GTK made Qt |
| --- | --- |
| ![Leafpad on GTK 2](docs/screenshots/leafpad-gtk2.png) | ![Leafpad on Qt](docs/screenshots/leafpad-qt.png) |

[Leafpad](https://github.com/tarot231/leafpad), a GTK 2 text editor, built
from its unmodified source with its own autotools build: menus from a
GtkItemFactory, line numbers that Leafpad draws itself with GdkGC and Pango
into a GtkTextView border window, search highlighting, its own undo,
GtkFileChooser with Leafpad's encoding selector, font dialog and printing
(GtkPrintOperation, here to PDF):

![Leafpad printing](docs/screenshots/leafpad-print.png)

GTK 1.2: programs from the GTK 1.2 tutorial, including custom widget
classes written the GTK 1 way (`gtk_type_unique`, `realize` and
`expose_event` drawing with GDK), GtkCList and GtkCalendar:

![GTK 1.2 tutorial programs](docs/screenshots/gtk1-tutorial.png)

[XMMS 1.2.11](https://github.com/deepfire/xmms), the GTK 1.2 audio player
from 2007, built from its unmodified source with its own autotools build
(`gtk-made-qt-env --shared ./configure && make`), here on X11 through Qt's
xcb platform. The skins are XPM data drawn with GdkGC into pixmaps that
become window backgrounds; the windows are shaped and frameless; the
buttons are XMMS's own, driven by GDK button events. The binary and all 17
plugins (ALSA, Ogg Vorbis, MP3, visualizations ...) need no GTK and no
libX11: `wmxmms`, its dock applet, calls Xlib directly and gets GTK made
Qt's Xlib layer.

| XMMS on Qt | Right-click menu (GtkItemFactory) |
| --- | --- |
| ![XMMS main window, equalizer and playlist](docs/screenshots/xmms-qt.png) | ![XMMS menu](docs/screenshots/xmms-menu.png) |

Its dialogs are GTK 1.2 code too: Preferences with GtkCList and
GtkOptionMenu, the ALSA plugin's configuration (a GtkCombo the plugin fills
itself), and the file browser - XMMS reaches into GtkFileSelection's
`file_list`, relabels its buttons and adds its own, so at the GTK 1 level
GtkFileSelection is built from GTK widgets as in GTK 1.2:

![XMMS preferences and ALSA settings](docs/screenshots/xmms-preferences.png)

![XMMS file browser](docs/screenshots/xmms-filebrowser.png)

[Asunder 3.0.1](http://littlesvr.ca/asunder/), a GTK 2 CD ripper written
with Glade 2, unmodified. Its threads poll the drive, rip and encode, and
update the window between `gdk_threads_enter()` and `gdk_threads_leave()`;
those sections run on Qt's GUI thread (see docs/architecture.md). Entry
completion for artist and album names is a QCompleter popup; the
destination folder is a GtkFileChooserButton; the Encode page's frames
have check buttons as their labels.

| Asunder, real GTK 2 | Asunder, same source on GTK made Qt |
| --- | --- |
| ![Asunder on GTK 2](docs/screenshots/asunder-gtk2.png) | ![Asunder on Qt](docs/screenshots/asunder-qt.png) |

![Asunder preferences](docs/screenshots/asunder-prefs.png)

[Galculator 2.1.4](https://github.com/galculator/galculator), the GTK 2 / 3
scientific calculator whose whole interface is GtkBuilder files, builds
unmodified with either GTK version. Its keys are builder accelerators on
toggle buttons, its display a text view with tags, and its preferences
use font and color buttons.

| Galculator, real GTK 2 | Galculator on GTK made Qt (GTK 2 build) |
| --- | --- |
| ![Galculator on GTK 2](docs/screenshots/galculator-gtk2.png) | ![Galculator on Qt](docs/screenshots/galculator-qt.png) |

![Galculator scientific and paper modes, preferences](docs/screenshots/galculator-modes.png)

[Sylpheed 3.7](https://sylpheed.sraoss.jp/), the GTK 2 mail client, unmodified
(linked with `gtk-made-qt-env --shared`: its plugin library calls GTK too).
The folder tree and message list are GtkTreeViews whose columns Sylpheed
reaches into (`column->button`, `sort_column_id`); the message view is a text
view with tags, inline images and widgets anchored in the text (the
separator line, the attachment buttons); its menus come from item factories
whose accelerators it saves and loads through the accel map.

| Sylpheed, real GTK 2 | Sylpheed on GTK made Qt |
| --- | --- |
| ![Sylpheed on GTK 2](docs/screenshots/sylpheed-gtk2.png) | ![Sylpheed on Qt](docs/screenshots/sylpheed-qt.png) |

![Sylpheed compose window](docs/screenshots/sylpheed-compose.png)

[Xournal 0.4.8](https://xournal.sourceforge.net/), the GTK 2 note taker and
PDF annotator, unmodified, on an unmodified libgnomecanvas 2.30 (built
static against GTK made Qt, with libgail-util). The page is a GnomeCanvas:
a GtkLayout whose bin_window it draws on from idle handlers, rendering with
libart into pixbufs on its own memory; text is edited in a GtkTextView put
on the canvas and sized to its text on "check-resize"; selections go to the
clipboard as Xournal's own target plus text and image targets; PDF pages
come from Poppler. Pens, highlighter, eraser, text, selections, copy and
paste, undo, saving and PDF export all work. Pen tablets reach it through
GTK 2's extension events (from Qt's tablet events; not yet tried with a
real tablet).

| Xournal, real GTK 2 | Xournal on GTK made Qt |
| --- | --- |
| ![Xournal on GTK 2](docs/screenshots/xournal-gtk2.png) | ![Xournal on Qt](docs/screenshots/xournal-qt.png) |

![Xournal: a selection copied and pasted](docs/screenshots/xournal-select.png)

[Transmission 3.00](https://transmissionbt.com/), the BitTorrent client's
GTK 3 interface, unmodified. Its torrent list is a GtkListStore under a
GtkTreeModelFilter (the "Show:" filters) under a GtkTreeModelSort, each row
drawn by its own GtkCellRenderer subclass, which in turn renders stock
text, pixbuf and progress renderers onto cairo; the file lists are tree
stores with toggles and progress bars; actions come from a GtkUIManager,
icons from the theme and its built-in fallbacks, row tooltips from a
tooltip column.

| Transmission, real GTK 3 | Transmission on GTK made Qt |
| --- | --- |
| ![Transmission on GTK 3](docs/screenshots/transmission-gtk3.png) | ![Transmission on Qt](docs/screenshots/transmission-qt.png) |

![Transmission: adding a torrent](docs/screenshots/transmission-open-qt.png)

[Audacious 4.6](https://audacious-media-player.org/) has both a GTK 3 and
a native Qt interface in the same source, which makes it a direct
comparison: its unmodified GTK interface (libaudgui and the gtkui, skins
and status icon plugins, built with `gtk-made-qt-env --shared` since the
interface is a plugin) on GTK made Qt, next to the same release built
against real GTK 3 and with its own Qt interface. The playlist is
Audacious's own GtkTreeModel with rows dragged into a new order (drag
source, drag-motion/drag-drop/gtk_drag_finish), the equalizer labels are
turned 90° (gtk_label_set_angle), Song Info uses Pango attribute lists, the
file opener embeds a GtkFileChooserWidget. With a three-entry playlist
under Xvfb the process uses about 62 MB on GTK made Qt, 96 MB on real
GTK 3 and 52 MB with the native Qt interface. Not built: the on-screen
display and global hotkey plugins, which talk to the X server directly.

| Audacious GTK interface, real GTK 3 | the same on GTK made Qt | Audacious's own Qt interface |
| --- | --- | --- |
| ![Audacious on GTK 3](docs/screenshots/audacious-gtk3.png) | ![Audacious GTK interface on Qt](docs/screenshots/audacious-gtkui-qt.png) | ![Audacious Qt interface](docs/screenshots/audacious-qtui.png) |

![Audacious on GTK made Qt: settings](docs/screenshots/audacious-prefs-qt.png)
![Audacious on GTK made Qt: equalizer](docs/screenshots/audacious-equalizer-qt.png)

[Mousepad 0.5.10](https://docs.xfce.org/apps/mousepad/start), the Xfce
text editor, with [GtkSourceView 4.8.4](https://wiki.gnome.org/Projects/GtkSourceView)
built on GTK made Qt as well: GtkSourceView subclasses GtkTextView,
GtkTextBuffer, its marks and tags, draws its own gutter, current line and
margin through the text view's drawing hooks and highlights with stacked
tags. Mousepad builds its menus from GMenuModel (Open Recent and the
documents list change while it runs), keeps its settings in GSettings
bound to dialog widgets through GtkBuilder, and detaches tabs into new
windows by dragging. Both unmodified.

| Mousepad, real GTK 3 | Mousepad on GTK made Qt |
| --- | --- |
| ![Mousepad on GTK 3](docs/screenshots/mousepad-gtk3.png) | ![Mousepad on Qt](docs/screenshots/mousepad-qt.png) |

## Quick start

```bash
cmake -B build && cmake --build build -j8 && ctest --test-dir build
```

```bash
./bgqt.sh gtk2/gcif          # a 2007 GTK 2 program, untouched, on Qt 6
```

```bash
./bgqt.sh gtk4/application
```

Building an existing project: run its build under `gtk-made-qt-env`, which
points pkg-config (`gtk+-2.0`, `gtk+-3.0`, `gtk4`, `gtk+`), `gtk-config`
and the linker at the library:

```bash
build/gtk-made-qt-env ./configure
```

```bash
build/gtk-made-qt-env make
```

The finished program depends on Qt, GLib, cairo and Pango - not on GTK and
not on GTK made Qt (the library is static). See
[docs/user-guide.md](docs/user-guide.md) and
[docs/packaging.md](docs/packaging.md) (install layout, PKGBUILDs).

## How it works

- The public headers (`include/gtk/gtk.h`, `include/gdk/gdk.h`) are plain C:
  programs compile with their usual C compiler. Every GTK sub-header name
  exists, so `#include <gtk/gtktextiter.h>` works too.
- Every widget is a real GObject (GtkWidget -> GtkContainer -> GtkBox ...),
  so signals, properties, `notify::`, refcounting, floating references, type
  checks and subclassing behave like GTK - including GTK 1 style
  `gtk_type_unique` classes.
- Each GtkWidget owns one Qt object (a QWidget, or a QAction for menu
  items). A bridge turns Qt events into GTK signals and GdkEvents. Changes
  go through GTK's signals: typing in a text view emits the buffer's
  `insert-text`, so programs can filter or undo as they do on GTK.
- Drawing: GdkGC, `gdk_draw_*`, Pango layouts and cairo all draw into images
  shown by Qt; widgets a program draws itself keep an X-style backing store.
- Qt on Linux runs on the GLib main loop, so `g_timeout_add()`, GIO and
  GApplication simply work.
- One library serves all four GTK generations; the pkg-config files select
  the API level (`-DGTKQT_API_VERSION=1|2|3|4`).
- Static library with hidden internals; `libgtk-x11-2.0.so`, `libgtk.so` ...
  are linker scripts so `-lgtk-x11-2.0` works unchanged. Programs with
  plugins that call GTK themselves (XMMS) use the shared variant
  (`gtk-made-qt-env --shared`), `libgtk-made-qt.so.0`.

Dependencies: Qt 6 (or 5.15) Widgets and PrintSupport, GLib/GObject/GIO,
cairo, Pango, CMake. GLib, cairo and Pango are plain C libraries, not GTK.

## What is implemented

| Area | Coverage |
| --- | --- |
| Core | GtkWidget (show/hide/destroy, sensitivity, size requests, expand/align, tooltips, focus, accelerators, styles), GtkContainer/GtkBin, GtkWindow, nested `gtk_main`, GdkEvent `*-event` signals, GTK 1/2 public struct fields |
| GTK 1.2 | GtkType/GtkSignal/GtkArg on GObject, custom widget classes, `gtk-config`/`glib-config`, GtkCList, GtkCTree, GtkList, GtkText, GtkPacker, GtkRuler, GtkCalendar, GtkPixmap, GtkTooltips, GtkColorSelection, GtkFileSelection |
| Layout | GtkLayout (bin_window, adjustments, children), GtkBox/HBox/VBox, GtkButtonBox, GtkGrid, GtkTable, GtkFixed, GtkFrame, GtkAspectFrame, GtkAlignment, GtkEventBox, GtkPaned, GtkNotebook, GtkStack, GtkScrolledWindow, GtkViewport, GtkExpander, GtkHeaderBar, GtkStatusbar |
| Controls | GtkLabel (markup subset), buttons, toggle/check/radio buttons, GtkEntry (GtkEditable signals), GtkSpinButton, combo boxes, GtkCombo, GtkImage, GtkScale, GtkScrollbar, GtkProgressBar (+ GTK 1 GtkProgress), GtkLevelBar, GtkColorButton |
| Text | GtkTextBuffer/Iter/Mark/Tag with GTK's signal semantics, GtkTextView with border windows and coordinates, GTK 2's GtkTextLayout and GtkTextAttributes; offsets in characters, as GTK counts them |
| Lists/trees | GtkTreeModel and GtkTreeSortable as interfaces (models programs write work too), GtkListStore, GtkTreeStore, GtkTreeModelFilter, GtkTreeModelSort, row references; GtkTreeView with columns, sorting, editing, type-ahead search, tooltips, row separators; cell renderers as GTK classes, including the program's own (render on cairo, get_size / preferred sizes); GtkListBox, GtkFlowBox; GTK 4's GtkListView, GtkGridView and GtkColumnView with list item factories and selection models (only rows in sight get widgets), GtkExpression, sorters and filters with GtkSortListModel / GtkFilterListModel, the column view's header sorter, GtkTreeListModel with GtkTreeExpander; GTK 1's GtkTree |
| Menus | GtkMenuBar, GtkMenu, all item types, GtkItemFactory, GtkUIManager/GtkAction, GMenuModel, GtkMenuButton, GtkPopover, toolbars |
| Dialogs | GtkDialog (`gtk_dialog_run`), message/about dialogs, file chooser (with extra widgets), GtkFileSelection, GtkFontSelection(Dialog), GtkFontChooserWidget/Dialog, GtkColorSelectionDialog, GTK 4 async dialogs |
| Printing | GtkPrintOperation: print dialog, preview, PDF export |
| Application | GtkApplication, GtkApplicationWindow, actions and accelerators |
| Drawing | GtkDrawingArea (expose-event, draw, GTK 4 draw functions), GdkGC drawing, GdkPixmap, XPM, GdkImage, GdkRGB, GdkFont, GtkStyle, Pango, GTK 4 event controllers |
| Xlib | X11 headers and `-lX11` for programs that call Xlib next to GDK: X ids of GDK windows (`GDK_WINDOW_XWINDOW`), properties and atoms, window-manager requests (`_NET_WM_STATE`, `_NET_WM_MOVERESIZE`, `_MOTIF_WM_HINTS` ...), GCs and drawing, fonts, images, SHAPE |
| Images | GdkPixbuf (the whole gdk-pixbuf 2 API on QImage: loading, the incremental loader, animations, formats, scaling and compositing, saving), GtkImage with animations, GtkStatusIcon |
| Devices | GdkDevice with GTK 2's fields: tablet pens and erasers (pressure, tilt) as extension events, proximity, pointer and keyboard grabs, cursors (pixmap and pixbuf cursors) |
| Accessibility | GtkAccessible and libgailutil (GailTextUtil, gail_misc) on the real ATK, for libraries such as libgnomecanvas |
| Styling | gtkrc and CSS for what is the program's, not the theme's: colours (fg/bg/text/base, `color`, `background-color`), fonts, key bindings (`binding`/`@binding-set`) and key themes such as Emacs; rc styles by class, widget and widget_class paths; CSS on node and type names, `#name`, `.class`, state pseudo-classes (on ancestors too: `button:checked label`), `:focus`, `:backdrop`, `:focus-within` (GTK 4), `:first-child`/`:last-child`/`:nth-child()`, `:not()`, the `>`, `+` and `~` combinators (restyled when focus, hover, state or the shown siblings change), padding, borders, margins and min sizes of labels, images, boxes, grids and event boxes (padding and min sizes of buttons and entries), `@define-color`, provider priorities, per-widget providers; settings from `~/.gtkrc-2.0` and `settings.ini`. The program's own `modify_*`/`override_*` win, as in GTK |
| Other | GtkBuilder, GtkSettings, stock items and icon factories, key bindings, the accel map, GtkClipboard (text, images, program-provided targets, target lists), GTK 4's GdkClipboard and GdkContentProvider, drag and drop (GTK 2/3 sources and destinations, GTK 4 GtkDragSource and GtkDropTarget), GdkRegion |

Tests: `tests/` (run at all API levels) and every example, headless, via
ctest. Real programs: Leafpad, Asunder, Galculator, Sylpheed and Xournal (GTK 2),
Transmission, Mousepad (with GtkSourceView) and Audacious (GTK 3),
XMMS 1.2.11 and the GTK 1.2 tutorial programs;
[docs/testing.md](docs/testing.md) explains the comparisons with real GTK.

Layout follows GTK's rules closely enough that windows come out at much the
same size:

| real GTK 2 | GTK made Qt |
| --- | --- |
| ![range widgets on GTK 2](docs/screenshots/range-widgets-gtk2.png) | ![range widgets on Qt](docs/screenshots/range-widgets-qt.png) |

## What is missing

- Themes: the look is Qt's. Theme gtkrc files, engines and pixmaps are
  ignored; CSS padding, borders, margins and minimum sizes apply to labels,
  images, boxes, grids and event boxes (and padding and minimum sizes to
  buttons and entries), but other widgets keep Qt's metrics and frames, and
  border radius, shadows, background images, transitions and animations are
  ignored. Box rules with states (`button:hover { padding }`),
  pseudo-elements (`::before`) and `:link`, `:indeterminate`,
  `:drop(active)` are not matched.
- GTK 4's list models work all at once: `incremental` is accepted but
  sorting and filtering finish before the call returns, and section
  sorters are ignored.

## Documentation

- [docs/user-guide.md](docs/user-guide.md) - building and running programs
- [docs/packaging.md](docs/packaging.md) - install layout, PKGBUILDs
- [docs/architecture.md](docs/architecture.md) - how it works
- [docs/testing.md](docs/testing.md) - headless testing, comparison with GTK
- [docs/target-applications.md](docs/target-applications.md) - programs worth porting

## History

This repository started as two experiments from 2010-2014: "GTK made Qt"
(Johan Thelin; shim libraries) and "gqt" (Robin Burchell; one big header),
merged in 2014. Both mapped GTK types straight onto Qt classes, which only
worked when the GTK program was compiled as C++ (see
[docs/history](docs/history)).

The 2026 rewrite replaced that with a GObject-based C API, so unmodified GTK
programs compile as C, moved the build to CMake and Qt 6, and extended the
coverage from a handful of GTK 2 calls to large parts of GTK 1.2, 2, 3 and 4.
