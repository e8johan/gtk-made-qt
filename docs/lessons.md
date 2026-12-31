# Lessons learned

Things that cost time once; check here before debugging something similar.

## GTK semantics that matter to real programs

- Text buffers: programs connect to `insert-text` (before and after),
  `delete-range` and `begin/end-user-action` for undo, auto-indent and
  highlighting. All edits - including typing in the view - must go through
  these signals, and the default handler must revalidate the iters.
- Programs emit `begin-user-action`, `cut-clipboard` ... themselves with
  `g_signal_emit_by_name`: these need class handlers that do the work.
- GtkEditable `insert-text` handlers veto input with
  `g_signal_stop_emission_by_name`; Leafpad's Find button depends on it.
- Window accelerators win over the focused text widget in GTK 2 (except
  plain typing): the text view ignores ShortcutOverride for modified keys.
- `gtk_widget_add_accelerator` adds a second accelerator; it must not
  replace the first.
- GTK focuses the first field of a dialog in geometric order; Qt focuses the
  first widget created - for `gtk_dialog_new_with_buttons` that is a button.
- `gtk_spin_button_get_value` after typing: commit the text first.
- `gtk-xft-dpi` is DPI * 1024; programs divide by it.
- Print contexts work in points (72 dpi) with the origin at the margin;
  programs draw headers at negative y.
- GTK 2 programs update widgets from worker threads under
  `gdk_threads_enter()` (Asunder's disc polling and ripping threads). A
  no-op lock lets Qt lay out a label while the worker changes it (crash in
  QLabel); a real mutex is not enough either, as Qt then queues the model
  signals the worker emits. The section has to run on the GUI thread (see
  architecture.md, Threads).
- Glade 2 code builds frames with a check button as the label widget, adds
  notebook pages before `gtk_notebook_set_tab_label`, and packs an
  alignment into a button before filling it: sizes must follow later
  changes, not be computed when the child is added.
- A tree view gets its columns before its model; Qt's header has no
  sections until then.
- An icon missing from the theme must leave an empty space (GTK's
  missing-image), not text.
- Toggle buttons change state in GtkToggleButton's "clicked" default
  handler, and GTK 2 runs the program's "released" handlers after
  "clicked". Qt toggles first and emits released before clicked: Galculator
  (whose released handler switches the button off, and whose clicked
  handler ignores buttons that are off) saw every button off. Accelerators
  that emit "clicked" must toggle too. `gtk_button_clicked` emits only
  "clicked".
- Qt fires neither of two actions with the same shortcut; GTK takes the
  first accelerator whose widget answers can-activate-accel.
- Every keysym name must resolve (`asterisk`, `KP_8` ...): builder files
  name keys by keysym; the tables come from X11/keysymdef.h.
- GtkBuilder `<accelerator>`s go to the toplevel window's accel group;
  programs move that group to another window themselves (Galculator's
  panels live in dummy windows).
- A radio menu item made by GtkBuilder must be in a group of its own
  before others join it through the "group" property.
- Setting a text view's buffer must switch the QTextEdit's document before
  the old buffer (and its QTextDocument) is released.
- Check tests against real GTK: tests/test-galculator.c builds against the
  system's GTK 2 as well (`gcc ... $(pkg-config --cflags --libs gtk+-2.0
  gmodule-export-2.0) -rdynamic`, run under Xvfb).

## GTK 1.2

- GTK 1 code stores types in `guint` (`static guint my_type`): a 64-bit
  GType is cut in half. Recover it from the low 32 bits of the registered
  types (`gtkqt_type_fix`).
- Custom widgets create their GdkWindow in `realize` and bind it with
  `gdk_window_set_user_data`: realize must run before the first expose.
- A GTK size request is a minimum: widgets need `minimumSizeHint`, or a
  table column of them collapses to nothing.
- GTK's pkg-config files pull in `--export-dynamic` (gmodule-export): with
  default visibility a static program would export the whole API. Only the
  shared build exports it.
- Programs with plugins calling GTK (XMMS) need the shared library: one
  toolkit, one GType registry, one QApplication.
- Cairo leaves the top byte of RGB24 pixels undefined, and pixmaps loaded
  from XPM have 0 there. Qt's `Format_RGB32` copies that byte as alpha, so
  a skin drawn through it came out fully transparent (the test pattern,
  drawn with cairo fills, had 0xff and worked). Convert with
  `gtkqt_surface_image`.
- A childless window with an empty QVBoxLayout and `SetFixedSize` is 0x0:
  windows programs draw on take their size request instead.
- Handlers destroy widgets in the middle of an emission (XMMS's
  configure-event handler destroys its probe window): keep a reference
  during event emission and show/hide, as GTK does.
- `gtk_check_menu_item_set_active` activates the item: XMMS shows its
  equalizer and playlist through item factory callbacks that way.
- GTK 1's `GtkMenuPositionFunc` has no `push_in`; calling it the GTK 2 way
  passes `&push_in` as the user data.
- Programs reach into composite widgets: `GTK_BIN (button)->child` is the
  label, `GTK_BIN (option_menu)->child` the chosen item's label,
  `combo->list` a GtkList they fill, `filesel->file_list` a GtkCList.
  These must be real GTK widgets, even where Qt draws the result.
- GtkCList's `select_row` carries the button event; a double click emits
  it again with `GDK_2BUTTON_PRESS` ("open this").
- An explicit window position (`gtk_widget_set_uposition`) wins over
  centering on the transient parent.
- A GTK notebook asks for the width of all its tabs unless scrollable.
- GTK 1.2's types were looser than GTK 2's, and old code relies on it:
  `GtkSignalFunc` and `GtkItemFactoryCallback` were unprototyped
  (`void (*)()`), `GdkAtom` was a `gulong` (the same as X's `Atom`) and
  `GDK_NONE` was `0L`, also passed as "no window". Declared the GTK 2 way,
  GCC 14 and clang 16 reject XMMS by the hundred (incompatible pointer
  types, int conversion). At API level 1 the headers use GTK 1's types;
  the GTK 1/2 connect, timeout and idle macros cast their callbacks.
- C23 (GCC 15's default) has no unprototyped functions and makes `bool` a
  keyword: build GTK 1 era programs with `-std=gnu17`.

## Xlib

- Never let Xlib functions be visible to Qt's own libX11 use: they live in
  a separate hidden-visibility archive (lesson from Motif on Qt, where a
  shared libX11 replacement intercepted Qt's xcb platform).
- X's predefined atoms have fixed numbers (`XA_WM_NAME` is 39): GDK's atom
  table starts with them, and GDK's CLIPBOARD (69) is the first free one.
- Setting `WM_NAME` with Xlib does not change `gtk_window_get_title`, on real
  GTK either.
- In C, `XWindowAttributes` and `Visual` have `class`; `c_class` is the C++
  spelling.

## Sylpheed (GTK 2 mail client)

- A list's rows and a text view's text are in the scroll area's viewport
  (GTK's bin_window / text window): mouse events must be taken there, in
  viewport coordinates, or programs never see a click on a row or a link.
- Programs keep `l->next` while destroying `l->data` from public child
  lists (`GTK_MENU_SHELL (menu)->children`): update those lists in place,
  never free and rebuild them.
- GTK 2 widgets have children programs look for: a menu item's GtkLabel,
  a tool button's inner GtkButton (`GTK_BIN (item)->child`).
- Text tags made later win where tags overlap, in whatever order they were
  applied; Qt keeps the last format merged.
- `gtk_style_lookup_icon_set` answers only for registered stock ids: answer
  for any themed name and programs drop their own icons for the theme's.
- `QWidget::adjustSize` stops at 2/3 of the screen; GTK windows open at
  their full request.
- A program with its own shared library or plugins that call GTK must use
  the shared build: a static copy in each module gives two type systems.
- Qt's offscreen platform searches only `:/icons` for icon themes: add the
  XDG data directories, and pick an installed theme when the platform has
  none (SVG themes need Qt's SVG plugin).

## Xournal and libgnomecanvas (GTK 2)

- QAbstractScrollArea hands its viewport's paint events to the area's own
  `paintEvent`: a viewport subclass's `paintEvent` never runs. GtkLayout's
  area forwards them.
- The area also ignores the viewport's mouse events, and Qt then delivers
  them again to the area in its own coordinates: every motion came twice,
  1px apart (the frame), and strokes came out as sawtooth. The area accepts
  them, as a GTK window consumes its pointer events.
- `gdk_pixbuf_new_from_data` wraps the caller's memory and GnomeCanvas
  composites into the canvas buffer through it: anything that writes a
  pixbuf must write into its pixels, never replace the QImage.
- GtkTextView defaults to `GTK_WRAP_NONE` and, outside a scrolled window,
  has no frame or scroll bars and asks for its text's size. With Qt's
  wrapping default, Xournal's "check-resize" handler (width + a margin)
  grew the text box forever.
- `gtk_widget_set_size_request` queues a resize (and "check-resize") only
  when the request changes, or handlers that set it again never stop.
- A layout child is allocated its requisition: the size request where one
  is set, otherwise its natural size - not the larger of the two.
- `gtk_radio_button_set_group` makes the button inactive when the group
  has members; the group's active button stays active.
- `gtk_object_destroy` on canvas items (GtkObjects that are not widgets)
  must not become `gtk_widget_destroy`.
- The library is compiled at API level 3, so functions only GTK 1/2
  headers declare get hidden visibility: the shared build exports them
  explicitly. Compare `nm` of the archive and the shared library after
  adding API.

## Transmission (GTK 3)

- Views must see models only through GtkTreeModel's interface and
  signals: a filter under a sort model under a view, or a program's own
  model, has no rows of ours to look at. The view keeps its own tree of the
  model's rows (as GtkTreeView does) and follows row-inserted, -deleted,
  -changed, -has-child-toggled and rows-reordered; stores announce sorting
  as rows-reordered too.
- A program's cell renderer calls the stock renderers' render functions
  with its cairo context and its own rectangles: the stock renderers must
  size and draw themselves, not only be read by Qt's item painting.
- QStyle::generatedIconPixmap needs a style option (Qt 6 reads its
  palette): passing nullptr crashed on insensitive icons.
- GtkFileChooserButton reports "selection-changed" (from the main loop)
  after gtk_file_chooser_set_filename; Transmission's add dialog reads the
  torrent only then.
- Size requests set just before a window is shown reach Qt's layouts only
  through posted events, and a layout caches its children's size hints:
  call updateGeometry on the children and invalidate the layouts before
  sizing the window, or a wrapped label is cut off.
- Actions' sensitivity has to reach every proxy, tool items included (they
  are widgets, not QActions).

## gtkrc and CSS

- Key themes and rc styles belong under what the program does itself: the
  program's `gtk_widget_modify_*` / `override_*` slots are recorded and rc /
  CSS colours never replace them; `modify_fg (w, state, NULL)` gives the
  slot back and the rc colour applies again.
- A binding can emit several signals for one key (Emacs M-space), and
  `gtk_binding_entry_add_signal` appends to an existing entry; rc `bind`
  clears it first, `unbind` stops the search, `bind "key" { }` consumes it.
- Binding arguments are identifiers (`paragraph-ends`): they become the
  enum value of the signal's parameter type when the signal is emitted.
- GTK order: CSS sets (`-gtk-key-bindings`), rc path sets by priority, then
  the class sets. GTK 2 checks mnemonics and window accelerators before
  any of them, so Emacs Alt+F opens the File menu, as with real GTK.
- A menu item's QAction keeps its shortcut through the menu bar even when
  the window drops the accel group: Leafpad's Emacs mode replaces the
  window's group, so a group that no window has takes its shortcuts away
  (and gives them back when attached again).
- "textview text" and "entry selection" name subnodes GTK widgets have
  and Qt widgets do not: they style the widget itself (`selection` as the
  SELECTED state).
- Adwaita draws a gradient image over buttons, so real GTK 3 ignores a
  button's `background-color` that we show; the program asked for it.

## Implementation pitfalls

- Static functions in an `extern "C"` block have C linkage: their forward
  declarations must be in one too.
- Variables declared in the private header must not be defined inside
  `extern "C"` (different linkage, undefined reference).
- QFileDialog/QFontDialog draw everything themselves: mark them with the
  `gtkqt-self-drawn` property so GtkDialog does not add its vbox, and keep the
  action buttons alive (programs use the returned pointers).
- QTextEdit's own context-menu Cut and drag-move bypass the buffer signals:
  the view supplies its own menu.

## Build and link

- `pkg-config` files must list pango/pangocairo: programs call Pango
  directly and GTK 2's headers pulled them in.
- Programs include `gtk/gtktextiter.h` and other sub-headers directly.
- Makefiles that do not depend on the archive are not relinked when the
  library changes: delete the program first.
- Qt 6.11 refuses `findChild<T>` / `findChildren<T>` / `qobject_cast<T>`
  for classes without Q_OBJECT; the library has no moc, so walk
  `children()` with `dynamic_cast`. Found building in an Alpine root (GCC
  15, Qt 6.11, musl), where the tests also pass.
- QApplication keeps `argc` (by reference) and `argv` for its lifetime;
  GTK copies them. Audacious calls `gtk_init` with locals from a helper,
  and on xcb Qt read them back for WM_CLASS long after: a crash only under
  X11, never offscreen. Qt gets a private copy now.
- Qt draws the cursor row's focus frame whenever the view has focus; GTK 3
  only after keyboard use (focus-visible). `QTreeView::drawRow` passes no
  widget to PE_FrameFocusRect, so a proxy style finds the view through
  the option's `styleObject`. Focusing a window's first widget with
  `Qt::TabFocusReason` also sets WA_KeyboardFocusChange: clear it.
- Qt only accepts a drop action the source offered; GTK lets a local
  destination answer MOVE to a COPY source (lists moving their own rows).
- Offscreen Qt has no drag support: QDrag::exec returns IgnoreAction at
  once. Test drags under Xvfb with xcb and xdotool.
- GTK 3 changed box defaults: `gtk_container_add` (and so a GtkBuilder
  child without `<packing>`) does not expand in a GtkBox, only in the old
  GtkVBox/GtkHBox. Whether a child takes spare room is GTK's
  `gtk_widget_compute_expand` (hexpand set on it or a visible descendant),
  not Qt's size policies; a GtkGrid with no expanding line leaves the room
  at its end. Getting this wrong stretched Mousepad's preferences rows.
- QTextDocument counts format changes as modifications: syntax
  highlighting (tags) made every file "modified". The buffer keeps GTK's
  own flag, set by text changes only.
- GTK emits `page-added` before the first page's `switch-page`; programs
  connect the page's signals in their page-added handler.
- Qt's document mode (GTK's notebook without a border) turns tab expansion
  off; a flat QGroupBox still gets a frame from Fusion, so GTK_SHADOW_NONE
  paints without the frame sub-control.
- GtkSourceView draws through `draw_layer` (buffer coordinates) and the
  `draw` signal once per GdkWindow (`gtk_cairo_should_draw_window`): the
  gutter only draws when the cairo context names its border window.
- Menus from GMenuModel (GTK 3's GtkMenuTracker): programs walk the
  resulting GtkMenu and expect real GtkMenuItems, GtkCheckMenuItems even
  for plain actions (Mousepad binds "active"), with separators only
  between non-empty sections and submenu-action state flipped on open and
  close. Removal in items-changed is by position: a program may have
  replaced the item at that position with its own.
- GTK's focus does not move to a popup menu or the menubar: Cut/Copy
  sensitivity in a text view's context menu reads `gtk_widget_has_focus`
  of the view. Qt reports Popup/MenuBar focus reasons; ignore them.
- `gtkqt_ret` strings must outlive the next call on the same widget:
  programs read two labels before using either (a ring of buffers).
- A GtkFileFilter mime type matches the file's content type and what it
  inherits (text/plain takes C sources); Qt's name filters only know
  globs, so the dialog filters through a proxy model. With
  HideNameFilterDetails, `selectedNameFilter` is the name alone.
- A model reset in a QComboBox drops its current row: setting a row
  separator function or cells must keep it.
- QTabBar sizes a tab from its buttons' current sizes: a stretched tab
  label fed back into the next layout (scroll arrows after a page was
  removed). QTabBar::removeTab also deletes the tab's buttons: unhook a
  GTK tab label first.
- A script `key` that opens a modal dialog (gtk_dialog_run) would stall
  the script: the rest is queued before the key is sent.
- Two source files each with a `struct GroupData` (one for action groups,
  one for tool item groups) is an ODR violation the linker does not report:
  the inline destructors are merged and one file's objects are destroyed
  with the other's layout (a crash far away, in gtk_action_group_add_action).
  Give per-file structs distinct names or put them in an anonymous namespace.
- Order of widget teardown matters to programs: GTK takes a widget out of
  its parent first and emits "destroy" after (so containers destroy the
  children later). The other way round, a notebook's page-removed handler
  sees a page whose children are already gone (GIMP's statusbar).
- gtk_menu_attach_to_widget hands the menu to the attach widget (it sinks
  the floating reference) and gtk_menu_detach drops it: programs free
  their popup menus by detaching them. A detach that only forgets the
  widget leaks the menu and everything its items hold.
- Some programs (GIMP) wait for a widget's first "draw" before they treat
  it as on screen: emit "draw" for every widget with handlers, not only
  for the ones the program paints.
- GTK 3 changed some GDK signatures from GdkRegion to cairo_region_t
  (gdk_window_invalidate_region, shape_combine_region): the real symbol is
  GTK 3's, older generations reach theirs through gtkqt-compat.h.
- QSplitter goes back to its remembered sizes whenever a child's size
  hints change. When a child's minimum depends on what the program shows
  (GIMP's statusbar text follows the canvas size), the panes, the canvas
  and the program's tick callback chase each other at 100% CPU. GtkPaned
  keeps a position a minimum forced on it: remember the forced sizes.
- Labels re-set to the same text must not relayout: programs do it on
  every frame.
- GtkDialog turns a delete event into a DELETE_EVENT response with a
  signal handler connected in its init, not in its class delete_event:
  subclasses (GimpDialog) override delete_event to return TRUE and still
  get the response. Escape emits the dialog's "close" action signal,
  which subclasses override too.
- GTK_POLICY_NEVER on a scrolled window means "ask for the whole child in
  that direction" (GIMP's preference pages widen the dialog); a Qt scroll
  area with its bar off just clips. A GtkScrolledWindow never takes focus.
- A GtkTreeView that gets focus with no cursor selects its first row
  (unless the selection is multiple or none): programs show their first
  page from that "changed" (GIMP's preferences).
- QObject::findChild<T> on a class without Q_OBJECT matches any child.
- Themes size internal nodes Qt has no widget for ("notebook header tabs
  tab" in GIMP's theme: 1px padding and border, 2px margins, 30px
  minimum). The CSS engine keeps box declarations apart and answers them
  per internal node (gtkqt_css_subnode_box); GTK's min-width/min-height
  are for the content box, padding, border and margin come on top.
- A GtkButton holding only an image is GTK-narrow (16px minimum, 8px
  padding a side); Qt's push button metrics are wider and squeeze what
  shares the row (GIMP's dock tabs).
- Icon names that are also old stock ids (GIMP's "gtk-select-font") are
  looked up as they are first: GTK 3 does not map them.
- GTK 3 reads style properties (gtk_widget_style_get) from CSS:
  "-GimpToolPalette-tool-icon-size: large-toolbar". Widgets get
  "style-updated" once they are in a window, after a screen provider
  change and when their classes change; programs read their style
  properties only there (GIMP's toolbox icon size).
- "* { -gtk-icon-style: symbolic }" makes GTK prefer an icon's -symbolic
  form, and a -symbolic icon is drawn in the text colour (the SVGs are grey
  placeholders). Qt's theme lookup falls back to shorter names ("foo-
  symbolic" finds a colour "foo"): check the theme really has the file
  before recolouring.
- GTK 3 spin buttons are an entry followed by "-" and "+" buttons, sized
  by the theme's "spinbutton button" box; their minimum width is the
  natural one (the range's widest value), unlike Qt's spin box.
- A theme box depends on the widget's ancestors ("GimpDock :not(toolbutton)
  > button"): cache it per window as well as per style sheet, and measure
  again when a widget moves to another window. Qt's default layout
  constraint copies a child layout's minimum into the widget only when the
  layout runs, which hidden notebook pages put off: run it when the
  margins change. Size groups measure again too.
- GTK 3 frames get their border from the theme's "border" node; GIMP's
  "border { border: 0 }" makes every frame a padding-less one. A bare
  node selector matches internal nodes of any widget.
- An ellipsizing text cell lets a GtkComboBox shrink to "…" (GIMP's
  paint options fit their dock only so).
- GTK answers gtk_widget_get_preferred_size from a cache until
  gtk_widget_queue_resize. Programs compare it with what they now want and
  queue a resize only if it differs (GimpView once its image is set); we
  answer fresh, so a change in a program class's size has to trigger the
  relayout itself.
- QTabBar sizes a tab's widget once, when it is set; it must be measured
  again when the widget asks for a new layout. QTabBar's "expanding"
  stretches a lone tab across the bar; GTK only spreads tabs whose page
  has tab-expand.
- A GtkComboBox draws its current row with the cells laid out as
  GtkCellAreaBox does: cells packed at the end come from the right
  (GIMP's "Mode ... Normal" with the value right-aligned).

- gdk_keyval_to_lower changes case and nothing else. Going through
  Unicode turned KP_Enter into Return and KP_1 into "1", so a binding set
  that binds Return and KP_Enter (GIMP's popups) got one entry with the
  signal twice: "confirm" ran again on a destroyed popup.
- A GtkWindow's "type" is a construct property (gtk_window_new passes it
  through g_object_new); popups are Qt::Popup windows.
- GTK emits map-event before the X window is mapped from the program's
  point of view: a keyboard grab taken there (GimpPopup) must activate
  the window and grab again once Qt has shown it. Keys reach the grabbing
  window first; what it leaves goes on to its focus widget.
- A grab ends with its window: hidden or destroyed windows release the
  keyboard and pointer, and a destroyed widget leaves GTK's grab stack.
  Nothing is emitted on a destroyed widget, whatever Qt still delivers.
- g_object_weak_unref needs the same function as weak_ref: two identical
  lambdas are two functions (GLib's "couldn't find weak ref" critical).
- GtkScrolledWindow has no frame unless a shadow is set. With
  GTK_POLICY_NEVER it is exactly as big as its child in that direction,
  with GTK_POLICY_EXTERNAL the child does not count at all (GIMP's dialog
  headers keep the image name in one).
- GtkWidgetClass has default handlers returning FALSE for every event
  slot; subclasses chain up to them (GimpPopup's map-event).
- Qt has one global icon theme; a GtkIconTheme of its own
  (gtk_icon_theme_new + set_custom_theme, GIMP's icon theme previews) must
  not change it, or every icon in the program switches to that theme.
  Its theme and search path apply only while a lookup goes through it.
- A window gives its first focus as it is shown, active or not; a tree
  view taking it puts its cursor on (and selects) the first row, so
  windows that never become active (no window manager) still show GIMP's
  first preferences page.
- gtk_entry_set_width_chars on a spin button sizes the text alone; as a
  QWidget minimum width it squeezed the buttons into the same room
  (an explicit minimum overrides minimumSizeHint in Qt layouts).
- A menu item may hold any widget: GIMP packs a box with a swatch, the
  label and a shortcut label. The first label is the text, a later one
  the shortcut (after a tab, which QMenu draws without binding it), any
  other widget the icon, as a picture of it taken when the menu opens.
- gtk_accelerator_get_label is GTK's text, not Qt's: "Shift+Ctrl+C",
  "Delete", "Page Up"; programs show it themselves. gdk_keyval_name picks
  GDK's name among aliases (Page_Up, not Prior).
- Subclasses chain up to GtkNotebook's drag_motion/drag_drop without a
  NULL check (GIMP's dockbook): a vfunc real GTK fills in must not be
  NULL in ours, or the chain-up jumps to address 0.
- GTK detaches a notebook tab once the pointer is four drag thresholds
  outside the tab area in any direction, not only above or below it.
- A window is realized (style-updated runs, where GIMP sets its default
  size) before its first size and place are worked out; GTK sizes a new
  window on its next frame, so we look once more after the code that
  showed it has filled it, unless it was resized or moved meanwhile.
- GTK 3 gives orientable widgets an implicit .vertical/.horizontal class;
  GIMP's theme colours ".vertical" boxes (the dialog backgrounds).
- A colour-only CSS rule for a node must not mark its box as set: code
  that sizes tabs and buttons from the box would drop GTK's padding.
- Check and radio indicators follow the theme's check/radio node
  (background, border colour, size) when it gives them colours: Qt's
  style drew a box that GIMP's dark palette made invisible.
- Qt's selection model announces changes inside beginInsertRows /
  beginRemoveRows, when the GTK model already has (or has lost) the row.
  GTK's selection says nothing about inserted rows and announces a
  removed selected row once it is gone; programs read every selected row
  in their handler (GIMP's container views crashed on an empty new row).
- Drag-and-drop event filters hold their widget weakly: the Qt object can
  receive posted events after the GtkWidget is finalized.
- A button's label child carries the mnemonic and names the button as
  its mnemonic widget (gtk_widget_list_mnemonic_labels); GIMP checks it.
- A window holding the keyboard grab passes keys it leaves to its focus
  widget; when that widget ignores the key too (Shift alone), Qt
  propagates it back up to the window, which passes it on again until
  the stack overflows. GTK delivers it once: the forwarding window
  swallows a key that comes back to it (GIMP's "/" search popup).

## GObject introspection (PyGObject plug-ins)

- Running g-ir-scanner on our headers does not work (no annotations,
  duplicate prototypes): we ship GTK 3.24's own GIR files, docs stripped,
  with shared-library pointing at libgtk-made-qt.so.0. A function the
  library lacks fails only when it is called ("Could not locate ...").
- PyGObject needs a real GType for every class or interface it touches,
  and for every interface a class lists in the GIR: GdkWindow cannot be
  a GdkDrawable alias, GtkStyleContext cannot be the widget itself
  (Python checks the instance type and calls GTK's
  get_property (name, state), not GObject's). src/girtypes.c, generated
  from the GIRs, registers the enums, flags and interfaces we lack and
  adds the interfaces to their classes at load time, before any class
  is initialized (adding one after class_init only warns).
- Class and interface members must have GTK's exact parameter types
  (GtkDirectionType, GtkTextDirection, GtkStateFlags, not gint/guint):
  GCC 14 and later reject assigning a program's override with the real
  types (GIMP 3 on Ubuntu 26.04). GdkRectangle in GTK 3 is
  cairo_rectangle_int_t: programs pass it to cairo_region_*. tests/
  test-vfuncs.c is built with -Werror=incompatible-pointer-types.

## Test variables leak into child programs

GTKQT_SCRIPT, GTKQT_AUTOQUIT and GTKQT_SCREENSHOT used to stay in the
environment, so every GIMP plug-in (a separate GTK program) replayed the
main program's whole script: it pressed Escape at the parent's moment,
closing its own dialog before it was seen, and looked like a broken
plug-in. They are now removed once read; GTKQT_CHILD_SCRIPT is passed on as
the children's script.


## An action's key in two places fires neither

A GtkAction's accelerator is a closure in the UI manager's accel group, and
its menu item shows the same key through its accel path. Both became
QAction shortcuts in the same window, and Qt treats a key two actions claim
as ambiguous: it fires neither. A proxy menu item now keeps its shortcut
for the open menu only (Qt::WidgetShortcut) when its action's closure owns
the key; the window answers through the closure. tests/test-gtk2actions.c
presses the key and counts one activation.

## GTK 2 programs size and place children themselves

GIMP 2.10 is full of GTK 2 containers and subclasses that compute their own
requisition (GimpFrame over GtkFrame, GtkWrapBox) and chain up to their
parent's class hooks without checking for NULL (size_request, style_set,
expose_event). What made them work:
- A program class's size_request over one of our Qt widgets is that
  widget's minimum size (QGroupBox cannot have its sizeHint overridden),
  asked again on QEvent::LayoutRequest and gtk_widget_queue_resize;
  gtk_widget_size_request returns it, as nested frames ask.
- GtkWidgetClass has defaults for everything subclasses chain up to.
- gtk_widget_set_parent called from a container's own pack function (not
  through add) adopts the child; going through gtk_container_add again
  added every other brush view twice and staggered the grid.
- No-window widgets (box, frame, button, label, GtkBin ...) are flagged
  as in GTK, so allocations from program containers are read in the
  parent window's coordinates.
- "style-set" comes before the first size request (GTK 2 styles a widget
  when it joins a toplevel): GimpSpinScale reads its "compact" style
  property there, from an rc "GimpSpinScale::compact = 1".
- Boxes give spare room only to children packed to expand; the old guess
  "a child holding something expanding wants space" centred GIMP's tool
  options.
- gtk_entry_set_width_chars is the width an entry asks for (Qt's hint is
  17 characters), not only its minimum.
- An action never relabels a button whose child the program packed itself
  (GtkButton's activatable code in 2.24: "don't touch custom child").
- A program's own gtkrc theme (GIMP's themes/Dark/gtkrc) is read; only a
  desktop theme's gtk-2.0/gtkrc stays out.

GIMP 2.10 also defines GTK 3 functions (gtk_box_new ...) in its own
libraries for GTK 2: the shared library is linked -Bsymbolic-functions so
our internal calls stay ours, and the program's calls may resolve to
either copy.

## Spare room is taken only by what GTK says expands

- A Qt layout's stretch (`addStretch`) is an *expanding* spacer, so a box
  whose spare room sat in one told its Qt parent it wanted to grow. In a
  toolbar every plain GtkToolItem holding a box then shared the spare room,
  and Audacious's repeat/shuffle/volume buttons landed in the middle. The
  filler is now a non-expanding spacer with stretch, and a tool item's
  policy is `Maximum` unless `gtk_tool_item_set_expand` is TRUE.
- A dialog button with `GTK_RESPONSE_HELP` is a *secondary* child of the
  action area: it sits apart at the start (Transmission's and GIMP's Help).
- Rows of built-in renderers, which Qt draws, are still at least the text
  plus the renderers' `ypad` (2) high, as in GTK; Qt's own row was 4 px
  shorter (Audacious's playlist).
- A scrolled window's *natural* size, in a direction it may scroll in, is
  only its frame, the other scroll bar and `min-content-*` (GTK 2 adds the
  child's own `gtk_widget_set_size_request`, not its requisition); where
  the policy is NEVER it is the child's size, for a tree view its columns.
  Qt's 256x192 default for a scroll area made Audacious's settings dialog
  far too big.
- `gtk_paned_set_position` is pixels for the first child. Set while the
  paned is hidden, it must wait for the paned's real size: dividing a size
  hint and letting Qt scale the shares moved GIMP's dock split. It is
  applied at the first show or resize.

## A menu item's picture is drawn while it is "on screen"

GTK 2 programs put any widget into a GtkImageMenuItem (GIMP 2.10's colour
areas and pattern previews). We draw that widget into the QAction's icon,
but the widget is never a visible Qt widget, and GIMP's expose handlers
return early unless `gtk_widget_is_drawable`. While the picture is taken
(`gtkqt_picture_widget`), the widget and its children count as mapped and
drawable, as they would be inside a shown GTK menu. The pictures are taken
again each time the menu opens. Shortcut text in GTK menus is written by
`gtk_accelerator_get_label` (GtkQtMenu::initStyleOption), since Qt's own
spelling ("Ctrl+Shift+C", "Del") is not GTK's ("Shift+Ctrl+C", "Delete").

## GTK 2 colours: who paints a background, and in which state

- Only a widget with its own window paints bg[NORMAL]. A GtkLabel has none;
  filling its Qt widget with the theme's bg covered the event box it sits in
  (GIMP 2.10's Preferences header, an event box set SELECTED). Entries and
  spin buttons show base, which Qt's style paints; filling them with bg made
  disabled ones grey blocks.
- `gtk_widget_set_state` shows the state's fg/bg. The theme's colours may
  arrive afterwards, one by one: re-apply the state colours after each.
- A GTK 2 GtkFrame subclass with its own expose handler (GimpFrame) draws no
  shadow; GtkFrame's label is a real GtkLabel, the label widget, whose
  height programs use to place the child.
- GTK 2 tree views paint rows (and the area below them) in the
  `even-row-color` style property, ruled odd rows in `odd-row-color`,
  without the rules hint too.
- Real GTK under Xvfb without a window manager never has a focused window:
  selections show their unfocused colours. Give it focus (xdotool
  windowfocus) before comparing a focused selection.

## File chooser details programs rely on

- `gtk_file_chooser_set_filter` takes a filter that was never added (GIMP's
  file type filter); with no listed filters GTK shows no file type row.
- Globs are fnmatch's: convert them ourselves. Qt's conversion leaves
  "[..]" (GIMP writes "*.[xX][cC][fF][..][gG][zZ]"), an invalid PCRE
  collating element.
- A file set before the folder has loaded must be selected once it has,
  with selection-changed and update-preview: Qt's `selectFile` does not
  make it current, so `currentChanged` never comes.
- Thumbnails are trusted by their PNG text (Thumb::URI, Thumb::MTime):
  pixbufs loaded from PNG need those as `tEXt::` options.
- Buttons a program packs into a file dialog's action area itself (GIMP's
  Help) belong in Qt's button box: the GTK action area is never shown.

## Offsets, documents and list views

- GTK's text and entry offsets count characters; QString counts UTF-16
  units. Keep Qt positions inside and convert at the API: offsets,
  stepping by characters, get_char (the whole code point), and Pango's
  log attributes, which are per character, not per UTF-16 unit.
- `QTextDocument::contentsChange` is emitted only once the document has a
  layout, which a view gives it: a buffer no view shows never reports its
  changes. Bookkeeping that must follow every edit belongs in our own
  insert and delete paths.
- GTK 4 list views reuse their list items: setup once, bind while the row
  is in sight, unbind when it scrolls away. Programs count on bind/unbind
  pairs and on setup not running again for every row; a column view keeps
  each column's spare cells apart, so adding or hiding one column leaves
  the others' cells alone.
- The selection models and the views' constructors take their model
  (transfer full); `gtk_list_box_bind_model`'s create function returns
  transfer full too (sink it only if floating).

## GTK 4 list models

- `gtk_closure_expression_new` takes the closure with `g_closure_ref` +
  `g_closure_sink`: that pair leaves exactly one reference owned by the
  expression, so a wrapper that made the closure with `g_cclosure_new`
  must not unref it afterwards.
- GtkTreeListModel says its item type is `G_TYPE_OBJECT` even when
  passthrough; real GTK 4 does.
- A GtkTreeListRow can outlive its node (a collapsed parent frees the
  nodes below). Keep one plain pointer each way and clear both sides in
  the row's dispose and in node_free; a weak reference holding the node
  pointer fires after the node is gone.
- Adwaita sizes a tree expander as 8 px per indent level, one more level
  in place of the arrow for rows that cannot expand, a 16 px arrow and 4 px
  between parts (measured with gtk_widget_compute_bounds on real GTK).
- GTKQT_SCRIPT "click <widget> 1 x y" now goes to the deepest child under
  the point, as a real click: before, a click on an expander's arrow
  reached the expander and bubbled up to the list view.

## CSS states and structure

- GTK 3 enters `:backdrop` only when a window loses the focus it had: a
  window no window manager ever focused (Xvfb) is not in backdrop.
  `gtk_widget_get_state_flags` now says the same (a "was active" mark set
  on WindowActivate), else every headless window was backdrop.
- `:focus-within` is GTK 4 only; GTK 3 drops the whole rule, so we do too.
- Structural pseudo-classes and `+`/`~` count only visible siblings, as
  GTK's CSS nodes do. GTK's visible flags are final before Qt shows a
  window, so a widget's own first styling is right; siblings are only
  restyled when show/hide/add/remove happens under a parent already on
  screen (GTK signals, not Qt Show events: those fire for every child
  while windows are built and cost GIMP 1.5 s of restyling).
- Restyle only what a rule can name: each compound that tests hover,
  another state, focus, backdrop or a position is kept without its state
  as a trigger; a widget whose state changed is restyled only if it
  matches one (and window activation walks the tree for backdrop
  triggers instead of restyling it all).
- A label shown as its button's own text (its QLabel hidden) passes its
  CSS colour to the button's ButtonText, else `button:checked label`
  would colour an invisible label.
- GTK 3/4 paint a CSS background on any widget (a label too); GTK 2 only
  on widgets with their own window.
- A widget linked by hand to a parent outside the container's list (an
  expander's label widget ...) kept a dangling `parent` when the parent
  was finalized; GtkWidget's dispose now clears it on Qt descendants.
- Show events also reach QWindow objects: an application event filter
  must qobject_cast to QWidget before calling widget methods.

## CSS boxes on widgets

- GTK 3/4 put a widget's CSS margin, border and padding around its content.
  We apply them where Qt draws a bare area (labels, images, boxes, grids,
  event boxes) as contents margins, and draw the background inside the
  margin and the border ourselves, before the widget paints (its fill is
  turned off: Qt's autofill would cover the margin). Buttons and entries
  take padding and min sizes in their size hints, with Qt's frame where
  the CSS sets no border; others keep Qt's metrics.
- GTK's own widget margins (gtk_widget_set_margin_*) are also outside the
  CSS background: Mousepad's root warning label (margins 6/3, a red
  background) is an inset bar in GTK, not a full-width one.
- QPushButton::minimumSizeHint calls the virtual sizeHint: a size function
  that works out "Qt's own margins" from the hint it is given gets its own
  result back. Ask the base class's sizeHint explicitly.
- gtk_widget_get_preferred_size/width/height raise the class's sizes to
  the size request (and CSS min sizes), as GTK does; the class functions
  themselves do not.
- Compare GIMP runs in the same backend: the offscreen and xcb platforms
  lay out GIMP's tool options a few pixels differently.

## Check buttons, radio buttons and GTK 2 frames in GIMP 2.10

- `gtk_toggle_button_set_mode (FALSE)` (property "draw-indicator") makes a
  check or radio button look like a toggle button: GIMP's icon choices
  (Flip's Transform: layer / selection / path / image) are radio buttons
  without indicators, with relief NONE so only the chosen one is framed.
  A child widget (the icon) sits after the indicator, or is padded as a
  button's when there is none.
- A program gtkrc's colours: GTK 2 draws the indicator as base[] inside a
  text[] outline; Qt's outline is a shade of the window colour and
  vanished on GIMP's dark base. A ticked button's label is in fg[ACTIVE].
- A program class's requisition (GimpFrame's) must be the group box's
  size hint and minimum size hint, not only its minimum size: Qt's layouts
  grow a widget's size hint to its minimum size hint, and QGroupBox's adds
  a title margin (GIMP's "Allow growing" row was 8px too tall).
- Qt places a tab's button itself when it is set, a tab is removed or
  tabs move; our placement (GTK 2 tab borders, filling tabs) must run
  again afterwards, or a dock tab dragged into another dockbook left the
  other tab icons 10px off and overlapping.
- GTK 2 paints an entry's progress as a SELECTED box: bg[SELECTED] from a
  gtkrc, which reaches the widget after GIMP first sets the fraction, so
  it is applied again on "style-set".
- A window's first focus: check and radio buttons count (GIMP's tool
  options start with them); skipping them put the focus, and Qt's
  select-all, on the first spin scale.

## GIMP's text tool (2.10 and 3)

- GIMP's on-canvas text editor lives in an overlay box: a program
  container whose children sit in offscreen GDK windows it composites
  through a matrix. Here the child is a real Qt child of the box, moved to
  where the window's "to-embedder" signal maps its origin. The box must be
  allocated again when a child is added, shown or resized, as GTK queues a
  resize then; without that the editor stayed at the box's corner.
- `gdk_window_process_updates` on an offscreen window must not repaint:
  GIMP calls it from the box's own expose, which recursed.
- GIMP's text proxy is a GtkTextView in a `GTK_WINDOW_POPUP` moved to
  (-200, -200). A Qt popup takes every key while it is open, so the typing
  went into the hidden proxy. A popup window placed wholly off-screen is
  made a plain window that takes no focus. Check where it is from its
  position and size hint: an unshown window's size is Qt's 640x480 default.
- A window class with its own key handler (GimpWindow: canvas and text
  first, then accelerators) gets each key before any accelerator in GTK.
  Qt's shortcuts fire at the ShortcutOverride stage, before the key press,
  so with focus on a program-drawn widget the window's "key-press-event"
  is emitted there; if it takes the key, the override is accepted and the
  press is not sent again. GIMP 3's application accelerators are not in
  its accel groups, so a key the window leaves goes on to Qt's shortcuts.
- "gtk-double-click-distance" read 0: GIMP 3 counted a click that moved by
  2 pixels between press and release as a drag, and cancelled the new text
  box. It is Qt's double-click distance now.
- Scripted clicks with xdotool are in screen coordinates: a side-by-side
  screenshot puts ours 1024 pixels to the right.
- GTK has icons of its own behind any theme (GTK 2's stock icons under
  their icon names, GTK 3's built-in Adwaita): GIMP's theme lacks
  "format-text-bold" and relies on that. Qt's fallback theme is set to
  Adwaita where it is installed, and its symbolic icons count.
- An empty QPushButton is sized as if it read "XXXX": a toggle button
  holding only an icon was 42px wide, a plain button 34px. Toggle buttons
  use the plain button's sizing now.
- GIMP 3's status bar shows "-400.0, -300.0" after the text editor opens:
  "scaled" is emitted more often here, and its measuring string stays
  until the pointer moves. Cosmetic, left as is.
- GTK 2's icon sizes differ from GTK 3's: a small tool bar's are 18px and
  a button's 20px (GIMP 2.10's Preferences page list, its toolbox at 96
  dpi). GTK 3 made both 16.
- Qt's file dialog with a program's preview and options beside it (GIMP's
  open dialog) squeezed its places sidebar to a few letters and cut its
  size and type columns: the sidebar gets its preferred width when shown,
  the columns their contents' width when a folder has loaded.
- A dialog with a parent window was always centred on it, even when the
  program asked for GTK_WIN_POS_MOUSE (GIMP's filter and tool dialogs):
  only CENTER_ON_PARENT and NONE centre on the parent now.
- Tree view columns were user-resizable by default, so Qt left each at its
  100px default section width: in GIMP's Layers list every click up to
  x=100 landed in the eye column (no rename on double click, the eye
  toggled from the name). GTK's default is not resizable, sized to the
  contents, the last column taking the rest. gtk_tree_view_column_cell_get_position
  lays the cells out over the column's width as painting does, so an
  expanding cell fills it, as GTK reports.
- Tear-off menus: GtkTearoffMenuItem turns on QMenu's tear-off (Qt's
  dashed strip; a click opens the menu as a window). The UI manager's
  add-tearoffs puts one first in menus and popups, and items are placed
  after it, as GTK counts positions. GTK also takes UI definitions with
  several top-level elements and no <ui> around them; one XML document has
  one root, so they get wrapped.
- QTabBar::setCurrentIndex places the old and new current tabs' widgets
  itself (layoutTab), with no tabLayoutChange after: our own placement of
  tab label widgets (GTK 2 tab borders, expanded tabs) was undone and
  GIMP's dock tab icons overlapped after a dockable was added. The tab bar
  now places its tab widgets again whenever one is moved. The script's
  dump prints each tab's rectangle.
- GIMP 2.10's colour scales (GimpColorScale, a GtkScale drawing its own
  gradient in expose_event) stayed plain grey, for three reasons:
  GtkRange had a window of its own here, so GIMP's drawing at its
  allocation fell off the surface (GTK's ranges have none); a scale's
  range rect was Qt's thin groove, so GIMP's gradient had no height (GTK's
  trough is as thick as the slider); and the QSlider inside our scale
  covered drawing done on the scale (it now gets drawn over, as a spin
  button's line edit already was).
- QWidget::grab (gdk_pixbuf_get_from_drawable on a Qt-painted window) does
  not show drawing a program does over a child widget; the screen does.
- QWidget::palette().color(role) is the current colour group's: for a
  disabled widget that is the Disabled colour, so comparing it against
  QApplication::palette().color(role) (Active) says "different" for every
  disabled widget. Compare one group (XMMS's disabled check boxes took the
  gtkrc-theme indicator path).
- GTK 2's default engine draws insensitive text embossed: a white copy
  one pixel down and right, then the state's colour. Themes count on it:
  GIMP's Dark theme sets text[INSENSITIVE] to its window colour, and the
  tag entries' "filter" hint is readable only through the white copy.
- Qt's line edit stretches an icon to its icon size; GTK draws an entry's
  picture at its own size (GIMP's 8x8 tag entry arrow): pad it.
- A scale's min slider size is its slider-length in GTK, and GIMP's colour
  scales centre markers and gradients on half of it: report the Qt
  handle's length, not Qt's scroll bar minimum.
- Fusion gives every push button with text at least 80 pixels; GTK has no
  such floor outside button boxes, so radio buttons drawn as toggles
  (GIMP's 0..100 / 0..255) came out twice as wide.
- Under Xvfb Qt's application font is 9 pt while GTK's default is Sans 10:
  side-by-side screenshots show all our text about 10% smaller. That is
  the test machine, not a bug; on a desktop Qt follows its settings.
