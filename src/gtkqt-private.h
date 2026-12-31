/*
 * GTK made Qt - internal header shared by the implementation files.
 *
 * Design in one paragraph: every GTK widget is a real GObject (so signals,
 * properties, refcounting and type checks behave like GTK). Each GtkWidget
 * owns one Qt object - normally a QWidget, but a QAction for menu items -
 * created lazily by the class's gtkqt_create hook. A small "bridge" QObject
 * (a child of that Qt object) forwards Qt signals and events back into
 * GObject signals; when the GtkWidget is destroyed the bridge is cut loose
 * and the Qt object is deleted from an idle callback, so a widget can
 * safely destroy itself from inside its own signal handler.
 */
#ifndef GTKQT_PRIVATE_H
#define GTKQT_PRIVATE_H

/* GLib first: gio uses identifiers that Qt's keywords would clobber (we
 * build with QT_NO_KEYWORDS anyway). */
#include <gtk/gtk.h>   /* already wrapped in G_BEGIN_DECLS */

#include <QtGlobal>
#include <QApplication>
#include <QWidget>
#include <QPointer>
#include <QString>
#include <QByteArray>
#include <QList>
#include <QMap>
#include <QIcon>
#include <QAction>
#include <QHash>
#include <QFont>
#include <QImage>
#include <QPixmap>
#include <QKeySequence>
#include <QEvent>

#include <functional>

class QLayout;
class QBoxLayout;

/* ---------- runtime state ---------- */
extern int gtkqt_api;              /* 2, 3 or 4: the API level the program was written for */
void gtkqt_ensure_app (void);      /* create the QApplication if needed */

/* ---------- per-widget private data ---------- */
class GtkQtBridge;

struct GtkQtCssBox {
  int padding[4] = { 0, 0, 0, 0 }, border[4] = { 0, 0, 0, 0 }, margin[4] = { 0, 0, 0, 0 };
  int min_width = -1, min_height = -1;
  unsigned bg = 0;      /* background-color as 0xAARRGGBB, if bg_set */
  bool bg_set = false;
  unsigned border_color = 0;   /* 0xAARRGGBB, if border_color_set */
  bool border_color_set = false;
  bool set = false;
};
/* GTK 3/4: the CSS box of a widget's own node, as last applied
 * (gtkqt_css_box_update, after each restyle) */
void gtkqt_css_box_update (GtkWidget *w);

struct _GtkWidgetPrivate {
  QPointer<QObject> obj;           /* QWidget, or QAction for menu items */
  QPointer<QObject> inner;         /* type-specific "interesting" object if different */
  QPointer<QWidget> content;       /* containers: the QWidget whose layout holds the children */
  GtkQtBridge *bridge = nullptr;
  bool creating = false;
  bool created = false;
  bool visible = false;            /* GTK's own notion of visibility */
  bool destroyed = false;
  bool in_destruction = false;
  bool no_show_all = false;
  bool has_tooltip = false;        /* "query-tooltip" decides the widget's tooltips */
  bool sensitive = true;
  bool hexpand = false, vexpand = false;
  bool hexpand_set = false, vexpand_set = false;
  GtkAlign halign = GTK_ALIGN_FILL, valign = GTK_ALIGN_FILL;
  int margin_start = 0, margin_end = 0, margin_top = 0, margin_bottom = 0;
  GtkQtCssBox css_box;          /* plain widgets: margin, border, padding, min size */
  bool css_paints = false;      /* draws its own background inside the margin, or a border */
  int width_request = -1, height_request = -1;
  gint events = 0;

  /* Packing data owned by the parent container */
  gboolean pack_expand = FALSE, pack_fill = TRUE;
  guint pack_padding = 0;
  GtkPackType pack_type = GTK_PACK_START;
  int grid_left = 0, grid_top = 0, grid_width = 1, grid_height = 1;
  GtkAttachOptions xopts = (GtkAttachOptions) (GTK_EXPAND | GTK_FILL);
  GtkAttachOptions yopts = (GtkAttachOptions) (GTK_EXPAND | GTK_FILL);
  QString tab_label;               /* notebook / stack page title */
  QString stack_name;

  GList *children = nullptr;       /* containers: children in order */
  GdkWindow *gdk_window = nullptr;
  QByteArray scratch;              /* storage for returned const gchar* */
  QList<QByteArray> scratch_ring;  /* the last strings handed out (see gtkqt_ret) */
  QByteArray scratch2;
  QStringList css_classes;
  QMap<QByteArray, GActionGroup *> action_groups;   /* gtk_widget_insert_action_group */
  GList *controllers = nullptr;    /* GTK 4 event controllers */

  /* drawing (cairo) */
  cairo_surface_t *paint_surface = nullptr;
};

/* ---------- object access ---------- */
QObject   *gtkqt_obj (GtkWidget *widget);         /* creates the Qt side on first use */
QWidget   *gtkqt_qw (GtkWidget *widget);          /* the QWidget, or nullptr */
GtkWidget *gtkqt_from_qobject (QObject *obj);     /* reverse lookup */
template <class T> inline T *gtkqt_q (GtkWidget *w) { return qobject_cast<T *> (gtkqt_obj (w)); }
template <class T> inline T *gtkqt_inner (GtkWidget *w) {
  gtkqt_obj (w);
  return qobject_cast<T *> (w->priv->inner.data ());
}
GtkWidgetPrivate *gtkqt_priv (GtkWidget *widget);
GtkQtBridge *gtkqt_bridge (GtkWidget *widget);

typedef QObject *(*GtkQtCreateFunc) (GtkWidget *widget);
typedef void (*GtkQtPlaceFunc) (GtkContainer *container, GtkWidget *child);

/* ---------- Qt -> GObject signal forwarding ----------
 * Connect a Qt signal so that `fn(widget, args...)` runs while the GtkWidget
 * is alive. The connection dies with the bridge. */
class GtkQtBridge : public QObject {
public:
  explicit GtkQtBridge (GtkWidget *w) : widget (w) {}
  ~GtkQtBridge () override;
  GtkWidget *widget;
  bool eventFilter (QObject *watched, QEvent *event) override;
};

/* the program's "draw" over a Qt widget's own painting; the overlay goes on
 * a child that covers the widget (a spin button's line edit) */
void gtkqt_draw_over (GtkWidget *w, QWidget *qw, QWidget *target, const QRegion &region);
class GtkQtDrawOverlay : public QObject {
public:
  GtkQtDrawOverlay (GtkWidget *widget, QObject *parent);
  ~GtkQtDrawOverlay () override;
  GtkWidget *w;
  bool eventFilter (QObject *o, QEvent *e) override;
};

/* GtkBuilder <accelerator>s waiting for their widget's toplevel window */
void gtkqt_builder_pending_accel (GtkWidget *w, const QByteArray &signal, guint key, GdkModifierType mods);
void gtkqt_builder_accels_retry (void);
extern bool gtkqt_builder_accels_waiting;

/* what an accelerator's QAction stands for (gtk_accel_group_find ...) */
void gtkqt_accel_set_info (QAction *action, GClosure *closure, GtkAccelGroup *group, guint key, GdkModifierType mods);

/* the GDK lock: a thread's sections between enter and leave run on the GUI thread */
void gtkqt_threads_init (void);
void gtkqt_threads_enter (void);
void gtkqt_threads_leave (void);

/* Increments while GTK callbacks run from Qt; deferred deletes wait for 0. */
struct GtkQtEmitGuard {
  GtkQtEmitGuard ();
  ~GtkQtEmitGuard ();
};

template <typename Sender, typename Signal, typename F>
void gtkqt_connect (GtkWidget *w, Sender *sender, Signal sig, F fn) {
  GtkQtBridge *b = gtkqt_bridge (w);
  QObject::connect (sender, sig, b, [b, fn] (auto &&...args) {
    if (!b->widget) return;
    GtkQtEmitGuard guard;
    GtkWidget *keep = b->widget;
    g_object_ref (keep);
    fn (keep, args...);
    g_object_unref (keep);
  });
}

/* Generic "connect to any QObject": same as above but without a widget. */
void gtkqt_defer_delete (QObject *obj);

/* ---------- visibility / placement ---------- */
void gtkqt_queue_check_resize (GtkWidget *widget);   /* "check-resize" on its toplevel, from an idle */
void gtkqt_sync_visible (GtkWidget *widget);      /* push priv->visible to the Qt widget */
void gtkqt_apply_size_request (GtkWidget *widget);
QSize gtkqt_request_floor (GtkWidget *widget);   /* size request and CSS min sizes */
class QScrollBar;
GtkAdjustment *gtkqt_scrollbar_adjustment (GObject *owner, const char *key, QScrollBar *sb);   /* in step with the scroll bar */
void gtkqt_sync_public_children (GtkWidget *w);   /* GTK 2 public children fields (GtkBox, GtkMenuShell) */
void gtkqt_container_adopt (GtkContainer *container, GtkWidget *child);  /* bookkeeping + place */
void gtkqt_container_release (GtkContainer *container, GtkWidget *child);
void gtkqt_set_place (GtkContainerClass *klass, GtkQtPlaceFunc place, GtkQtPlaceFunc unplace);
void gtkqt_set_create (GtkWidgetClass *klass, GtkQtCreateFunc create);
void gtkqt_toplevel_register (GtkWidget *window);
void gtkqt_layout_insert_widget (QBoxLayout *layout, int index, GtkWidget *child, Qt::Orientation orientation,
                                 gboolean expand, gboolean fill);
Qt::Alignment gtkqt_child_alignment (GtkWidget *child, Qt::Orientation box_orientation, gboolean fill);
void gtkqt_row_child_align (GtkWidget *row, GtkWidget *child);   /* list box rows, flow box children */
int  gtkqt_child_stretch (GtkWidget *child, Qt::Orientation orientation, gboolean expand);
void gtkqt_box_relayout (GtkWidget *box);         /* recompute stretches after hexpand changes */
void gtkqt_bin_place_simple (GtkContainer *container, GtkWidget *child);
void gtkqt_bin_unplace_simple (GtkContainer *container, GtkWidget *child);
/* listmodels4.cpp: GtkColumnView's sorter */
GtkSorter *gtkqt_column_view_sorter_new (void);
void gtkqt_column_view_sorter_set_primary (GtkSorter *sorter, gpointer column, GtkSortType order);
void gtkqt_column_view_sorter_remove (GtkSorter *sorter, gpointer column);
QWidget *gtkqt_content (GtkWidget *container);   /* where children go (defaults to the QWidget) */
void gtkqt_window_before_show (GtkWidget *window);
Qt::WindowModality gtkqt_window_modality (GtkWindow *window);   /* by its window group */
void gtkqt_window_set_menubar_widget (GtkWindow *window, QWidget *menubar);
void gtkqt_window_set_application_internal (GtkWindow *window, GtkApplication *app);

/* ---------- strings ---------- */
QString     gtkqt_str (const gchar *s);                     /* UTF-8 -> QString (NULL -> empty) */
const char *gtkqt_ret (GtkWidget *w, const QString &s);     /* keep a UTF-8 copy alive in w */
QString     gtkqt_mnemonic (const gchar *s);                /* "_File" -> "&File", "__" -> "_" */
QString     gtkqt_markup_to_html (const gchar *markup);     /* Pango markup -> Qt rich text */
QString     gtkqt_attrs_to_html (const gchar *text, PangoAttrList *attrs);   /* text with Pango attributes -> rich text */
QString     gtkqt_stock_label (const gchar *stock_id);      /* "gtk-ok" -> "&OK" (or empty) */
QIcon       gtkqt_icon (const gchar *icon_name);            /* theme icon or stock id, with fallbacks */
int         gtkqt_icon_size_px (GtkIconSize size);
QKeySequence gtkqt_accel_to_keyseq (const gchar *accel);    /* "<Control>q" -> Ctrl+Q */

/* ---------- properties ----------
 * Install a GObject property backed by two plain functions. Used to give the
 * widget classes real properties (g_object_set, GtkBuilder, notify::). */
typedef void (*GtkQtPropSet) (GObject *object, const GValue *value);
typedef void (*GtkQtPropGet) (GObject *object, GValue *value);
void gtkqt_prop (gpointer klass, GParamSpec *pspec, GtkQtPropSet set, GtkQtPropGet get);
extern "C" void gtkqt_cairo_set_window (cairo_t *cr, GdkWindow *window);   /* for gtk_cairo_should_draw_window */
extern "C" bool gtkqt_buildable_overrides (GObject *o, bool internal);   /* a class answering GtkBuilder itself */
extern "C" bool gtkqt_style_context_saved (GtkStyleContext *c);
GtkWidget *gtkqt_ctx_widget (GtkStyleContext *c);   /* a style context's widget (or the widget passed as one) */   /* within gtk_style_context_save () */
extern "C" void gtkqt_dnd_attach (GtkWidget *w);   /* drag destination/source filters, once the Qt side exists */
bool gtkqt_program_requests_size (GtkWidget *w);   /* GTK 1/2: a program class computes its requisition */
bool gtkqt_class_size (GtkWidget *w, QSize qt_hint, QSize qt_min, QSize *hint, QSize *min);   /* a program class's own sizes */
const char *gtkqt_current_pspec_name (void);
void gtkqt_controllers_release (GtkWidget *widget);   /* dispose: drop the widget's controllers */   /* inside a gtkqt_prop setter or getter */
void gtkqt_text_restyle_now (void);

/* ---------- events ---------- */
gboolean gtkqt_emit_event (GtkWidget *widget, GdkEvent *event, const char *signal_name);
guint    gtkqt_qt_key_to_keyval (int qt_key, const QString &text, Qt::KeyboardModifiers mods);
int      gtkqt_keyval_to_qt_key (guint keyval);   /* keypad keys carry Qt::KeypadModifier */
extern GdkEvent *gtkqt_current_event;   /* the event being handled (gtk_get_current_event) */
void     gtkqt_property_change (GdkWindow *window, GdkAtom property, GdkAtom type, gint format, int mode,
                                const guchar *data, gint nelements);
extern bool gtkqt_synthetic_key;                 /* gtk_widget_event's own key event is on its way to Qt */
guint    gtkqt_qt_mods_to_gdk (Qt::KeyboardModifiers mods, Qt::MouseButtons buttons);
/* controllers defined outside drawing.cpp (GTK 4 drag source, drop target):
 * their own event handler, told when added to and removed from a widget */
struct GtkQtControllerHooks {
  bool (*event) (GtkEventController *c, GtkWidget *w, QEvent *e);   /* true: consumed */
  void (*attach) (GtkEventController *c, GtkWidget *w);
  void (*detach) (GtkEventController *c, GtkWidget *w);
};
GType gtkqt_controller_subtype (GType parent, const char *name, GClassInitFunc class_init);
GtkEventController *gtkqt_controller_new_custom (GType t, const GtkQtControllerHooks *hooks);
guint gtkqt_controller_button (GtkEventController *c);
void gtkqt_controller_set_current_button (GtkEventController *c, guint button);
/* a GTK 4 content provider as a QMimeData asking it for each format on request */
class QMimeData;
QMimeData *gtkqt_provider_mime_new (GdkContentProvider *provider);
GdkContentFormats *gtkqt_mime_formats (const QMimeData *mime);
/* GTK counts characters, QString UTF-16 units: a character outside the
 * Basic Multilingual Plane is one of GTK's but two of Qt's */
inline int gtkqt_qs_u2c (const QString &s, int u)
{
  u = qBound (0, u, (int) s.size ());
  int c = 0;
  for (int i = 0; i < u; i++, c++)
    if (s[i].isHighSurrogate () && i + 1 < s.size () && s[i + 1].isLowSurrogate () && i + 1 < u) i++;
  return c;
}
inline int gtkqt_qs_c2u (const QString &s, int c)
{
  int i = 0;
  for (; i < s.size () && c > 0; i++, c--)
    if (s[i].isHighSurrogate () && i + 1 < s.size () && s[i + 1].isLowSurrogate ()) i++;
  return i;
}
inline int gtkqt_qs_chars (const QString &s) { return gtkqt_qs_u2c (s, s.size ()); }
void     gtkqt_controllers_dispatch (GtkWidget *widget, QEvent *event, bool *consumed);

/* ---------- actions (GAction lookup from a widget, "app."/"win."/custom prefixes) ---------- */
gboolean gtkqt_activate_action (GtkWidget *widget, const gchar *detailed_name, GVariant *target);
GActionGroup *gtkqt_find_action_group (GtkWidget *widget, const QByteArray &prefix);
void gtkqt_grid_update_stretch (GtkWidget *grid);   /* after a child's visibility or expand changed */
extern "C" void gtkqt_action_helper_sync (GtkWidget *w);   /* a widget with an action name shows its state */
extern "C" void gtkqt_action_helper_rebind (GtkWidget *w);   /* a widget with an action name shows its state */
extern "C" void gtkqt_menu_item_show_state (GtkWidget *item, gboolean radio, gboolean active);
QMenu *gtkqt_menu_from_model (GMenuModel *model, GtkWidget *context, QWidget *parent);
void   gtkqt_menubar_fill_from_model (QWidget *menubar, GMenuModel *model, GtkWidget *context);
QStringList gtkqt_application_accels (GtkApplication *app, const QString &detailed_action);

/* ---------- GDK drawables (widget windows, text view border windows, pixmaps) ---------- */
enum GtkQtDrawableKind { GTKQT_DRAWABLE_WINDOW, GTKQT_DRAWABLE_TEXT_BORDER, GTKQT_DRAWABLE_PIXMAP, GTKQT_DRAWABLE_ROOT };
struct _GdkWindow {
  GObject parent_instance;
  GtkWidget *widget;              /* the owning widget (windows) */
  int kind;                       /* GtkQtDrawableKind */
  int text_window_type;           /* GtkTextWindowType for border windows */
  QWidget *qw;                    /* the QWidget showing it, when not the widget's own */
  cairo_surface_t *surface;       /* pixmap contents, or the surface being painted right now */
  int width, height, depth;       /* pixmaps */
  GdkColor background;
  bool has_background;
  GdkPixmap *back_pixmap;         /* window background pixmap (gdk_window_set_back_pixmap) */
  QImage *image;                  /* GdkImage-free fast path unused; reserved */
  gint event_mask;
  int origin_x, origin_y;         /* where the window's (0,0) is in qw: a GtkLayout's bin_window
                                     is the whole layout, scrolled; width/height are then its size */
};
/* A QWidget that keeps the backing store of a GdkWindow it shows (GtkLayout's
 * bin_window): drawing on the window goes there, in and outside expose */
class GtkQtBackedWindow {
public:
  virtual ~GtkQtBackedWindow () = default;
  virtual cairo_surface_t *gdk_surface () = 0;
};
QObject   *gtkqt_canvas_create (GtkWidget *w);             /* a widget the program draws on (backing store) */
cairo_surface_t *gtkqt_canvas_surface (GtkWidget *w);
QPixmap    gtkqt_qpixmap (GdkPixmap *pixmap, GdkBitmap *mask);      /* its backing image, for drawing outside expose */
GdkWindow *gtkqt_drawable_new (int kind, GtkWidget *widget);
cairo_surface_t *gtkqt_drawable_target (GdkDrawable *d);   /* nullptr when it cannot be drawn on now */
QImage gtkqt_surface_image (cairo_surface_t *s);
void    gtkqt_radio_join (GtkWidget *w, GtkWidget *member);   /* member NULL: a group of its own */
GSList *gtkqt_radio_members (GtkWidget *w);
class QScrollBar;
GtkWidget *gtkqt_scrollbar_wrap (QScrollBar *sb, GtkAdjustment *adjustment, GtkWidget *parent);   /* a copy; RGB24 (pixmaps) comes out opaque */
GtkStyle  *gtkqt_default_style_ref (void);
QFont      gtkqt_font_from_pango (const PangoFontDescription *desc);
PangoFontDescription *gtkqt_pango_from_font (const QFont &font);
QFont gtkqt_monospace_font ();
extern QHash<QString, QByteArray> gtkqt_user_stock_labels;
extern QHash<QString, QIcon> gtkqt_user_icons;
void       gtkqt_accel_group_detach (GtkAccelGroup *group, QWidget *window);
gboolean   gtkqt_accel_group_trigger (GtkAccelGroup *group, const QKeySequence &seq);
QObject   *gtkqt_file_dialog_create (GtkWidget *w);

/* ---------- misc ---------- */
GdkWindow *gtkqt_gdk_window (GtkWidget *widget);
void       gtkqt_accel_path_attach (GtkWidget *item, const gchar *path, GtkAccelGroup *group);   /* GtkAccelMap */
/* input devices (devices.cpp): the core pointer events come from; tablet
 * events turned into GDK events for widgets that ask for them */
GdkDevice *gtkqt_core_pointer (void);
bool gtkqt_icon_set_lookup (const QString &stock_id, QIcon *out);   /* the default icon factories */
void gtkqt_canvas_sync_origin (GtkWidget *w);   /* GTK 2 no-window canvas: window offset by the allocation */
void gtkqt_image_reload_icon (GtkWidget *image);        /* the icon theme changed */
void gtkqt_tool_button_reload_icon (GtkWidget *button);
void gtkqt_combo_make_cell_view (GtkWidget *combo);   /* GTK 2: the combo's face, a GtkCellView bin child */
void gtkqt_combo_drop_cell_view (GtkWidget *combo);
void gtkqt_accel_group_changed (GtkAccelGroup *group, guint key, GdkModifierType mods, GClosure *closure);
extern "C" GdkRegion *gtkqt_region_new (const QRegion &r);   /* free with gdk_region_destroy */
extern "C" gboolean gtkqt_accel_path_group_locked (const gchar *path);   /* a locked accel group follows the path */
class QTabletEvent;
bool       gtkqt_tablet_event (GtkWidget *widget, QWidget *qw, QTabletEvent *event, GdkWindow *window);
void       gtkqt_devices_init (void);
gboolean   gtkqt_bindings_activate (GtkWidget *widget, guint keyval, guint state);   /* GtkBindingSet */
class QHelpEvent;
bool       gtkqt_tooltip_event (GtkWidget *widget, QWidget *at, QHelpEvent *event);   /* "query-tooltip" */
/* gtkrc / CSS (rcstyle.cpp) */
void       gtkqt_rc_init (void);                                   /* default rc files, settings, key theme */
void       gtkqt_rc_style_widget (GtkWidget *widget, bool recurse); /* apply the matching rc / CSS rules */
void       gtkqt_rc_restyle_all (void);
void       gtkqt_rc_program_reset (GtkWidget *widget);              /* after modify_*(NULL) */
bool       gtkqt_widget_path_match (GtkWidget *widget, int path_type, const char *pattern);   /* GtkPathType */
QList<GtkBindingSet *> gtkqt_css_binding_sets (GtkWidget *widget);  /* -gtk-key-bindings */
/* the CSS box of an internal node below a widget, e.g. {"header", "tabs",
 * "tab"} under a notebook: sides are top, right, bottom, left; false when
 * no rule sets any of it. The generation changes when providers do. */
/* the box of a widget's node, looked up again when the style sheets change
 * or the widget moves to another window (its ancestors decide) */
/* sent to a widget whose size may have changed without Qt knowing (it
 * moved to another window, and the theme's boxes depend on the ancestors) */
enum { GTKQT_EVENT_SIZES_CHANGED = 1000 + 0x6b1 };   /* QEvent::User + n */
struct GtkQtCssBoxCache {
  int generation = -1;
  GtkWidget *toplevel = nullptr;
  GtkQtCssBox box;
  const GtkQtCssBox &get (GtkWidget *w, const QList<QByteArray> &subnodes);
};
bool gtkqt_css_subnode_box (GtkWidget *widget, const QList<QByteArray> &subnodes, GtkQtCssBox *out);
int gtkqt_css_generation (void);
extern int gtkqt_icon_style;   /* CSS -gtk-icon-style on *: 0 requested, 1 regular, 2 symbolic */
bool gtkqt_combo_ellipsizes (GtkWidget *combo);   /* its text cell ellipsizes */
extern GtkWidget *gtkqt_picture_widget;          /* being drawn into a picture: counts as mapped */
bool gtkqt_combo_icon_only (GtkWidget *combo);
int  gtkqt_combo_cells_width (GtkWidget *combo);   /* widest row as its cells draw it, or 0 */    /* its face shows only icons */
class QPainter;
/* a tree view given its window's first focus puts its cursor on the first row (treeview.cpp) */
void gtkqt_tree_view_focus_to_cursor (QWidget *w);
/* a widget inside a menu item asked to be drawn again: its icon is retaken (menus.cpp) */
void gtkqt_menu_item_redrawn (GtkWidget *item);
/* the Qt data a drag context carries at its destination (gtk2.cpp) */
class QMimeData;
const QMimeData *gtkqt_drag_context_mime (GdkDragContext *ctx);
bool gtkqt_combo_paint_cells (GtkWidget *combo, QPainter *p, const QRect &r, bool enabled);   /* draws cells packed at the end */
void gtkqt_emit_style_updated (GtkWidget *widget);   /* GTK 3 "style-updated" */
void gtkqt_style_updated_all (void);   /* soon, to every widget with a style */
bool gtkqt_css_style_property (GtkWidget *widget, GParamSpec *pspec, GValue *value);   /* -Type-name: from CSS */
void       gtkqt_style_rc_color (GtkWidget *w, int kind, GtkStateType state, const GdkColor *c);  /* 0 fg 1 bg 2 text 3 base */
void       gtkqt_style_rc_font (GtkWidget *w, const PangoFontDescription *font_desc);
QImage     gtkqt_pixbuf_image (GdkPixbuf *pixbuf);
GdkPixbuf *gtkqt_pixbuf_from_image (const QImage &image);
GtkWidget *gtkqt_text_buffer_any_view (GtkTextBuffer *buffer);
class QTextDocument;
QTextDocument *gtkqt_text_buffer_document (GtkTextBuffer *buffer);   /* its text, formatted by the tags */
int        gtkqt_dialog_run_loop (GtkDialog *dialog);
GtkAccelGroup *gtkqt_accel_group_dummy (void);
void       gtkqt_accel_group_attach (GtkAccelGroup *group, QWidget *window);
void       gtkqt_accel_group_add_action (GtkAccelGroup *group, QAction *action);
extern "C" void gtkqt_accel_closure_rebind (GClosure *closure, guint key, GdkModifierType mods);   /* gtk_accel_group_connect_by_path */
extern "C" gboolean gtkqt_action_owns_accel (GtkAction *action);   /* its closure answers its key */
void       gtkqt_activatable_iface_init (gpointer g_iface, gpointer data);   /* GtkActivatable on menu/tool items, buttons */
void       gtkqt_activatable_install_props (gpointer klass);   /* their related-action, use-action-appearance */

#define GTKQT_WARN_UNSUPPORTED(what) \
  do { static bool once = false; if (!once) { once = true; g_message ("gtk-made-qt: %s is not supported yet", what); } } while (0)

#endif
