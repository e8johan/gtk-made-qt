/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * Smaller GTK 3 widgets: GtkSearchEntry, GtkShortcutLabel,
 * GtkMenuToolButton, GtkInvisible, GtkOffscreenWindow.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <QtWidgets>

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

/* ======================================================================
 * GtkSearchEntry
 * ====================================================================== */
G_DEFINE_TYPE (GtkSearchEntry, gtk_search_entry, GTK_TYPE_ENTRY)

static void search_entry_changed (GtkEditable *e, gpointer)
{
  /* GTK reports a search 150 ms after the last change (at once when emptied) */
  auto *timer = static_cast<QTimer *> (g_object_get_data (G_OBJECT (e), "gtkqt-search-timer"));
  if (!timer) return;
  if (!*gtk_entry_get_text (GTK_ENTRY (e))) { timer->stop (); g_signal_emit_by_name (e, "search-changed"); return; }
  timer->start ();
}

static void gtk_search_entry_init (GtkSearchEntry *self)
{
  GtkWidget *w = GTK_WIDGET (self);
  gtk_entry_set_icon_from_icon_name (GTK_ENTRY (self), GTK_ENTRY_ICON_PRIMARY, "edit-find-symbolic");
  if (auto *l = gtkqt_q<QLineEdit> (w)) {
    l->setClearButtonEnabled (true);
    auto *timer = new QTimer (l);
    timer->setSingleShot (true);
    timer->setInterval (150);
    QObject::connect (timer, &QTimer::timeout, l, [w] { g_signal_emit_by_name (w, "search-changed"); });
    g_object_set_data (G_OBJECT (self), "gtkqt-search-timer", timer);
  }
  g_signal_connect (self, "changed", G_CALLBACK (search_entry_changed), nullptr);
  /* Escape stops the search; Ctrl+G / Shift+Ctrl+G step through matches */
  g_signal_connect (self, "key-press-event", G_CALLBACK (+[] (GtkWidget *e, GdkEventKey *ev, gpointer) -> gboolean {
    guint mods = ev->state & gtk_accelerator_get_default_mod_mask ();
    if (ev->keyval == GDK_KEY_Escape && !mods) { g_signal_emit_by_name (e, "stop-search"); return TRUE; }
    if ((ev->keyval == GDK_KEY_g || ev->keyval == GDK_KEY_G) && (mods & GDK_CONTROL_MASK)) {
      g_signal_emit_by_name (e, (mods & GDK_SHIFT_MASK) ? "previous-match" : "next-match");
      return TRUE;
    }
    return FALSE;
  }), nullptr);
}

static void gtk_search_entry_class_init (GtkSearchEntryClass *klass)
{
  for (const char *n : { "search-changed", "next-match", "previous-match", "stop-search" })
    g_signal_new (n, G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

extern "C" {
GtkWidget *gtk_search_entry_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_SEARCH_ENTRY, nullptr); }

/* a key typed elsewhere starts the search here (GTK's type-ahead find) */
gboolean gtk_search_entry_handle_event (GtkSearchEntry *entry, GdkEvent *event)
{
  if (!event || (event->type != GDK_KEY_PRESS)) return GDK_EVENT_PROPAGATE;
  GdkEventKey *k = &event->key;
  if (k->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) return GDK_EVENT_PROPAGATE;
  gunichar c = gdk_keyval_to_unicode (k->keyval);
  if (!c || !g_unichar_isprint (c)) return GDK_EVENT_PROPAGATE;
  gchar buf[8] = { 0 };
  g_unichar_to_utf8 (c, buf);
  gint pos = gtk_entry_get_text_length (GTK_ENTRY (entry));
  gtk_editable_insert_text (GTK_EDITABLE (entry), buf, -1, &pos);
  gtk_editable_set_position (GTK_EDITABLE (entry), pos);
  gtk_widget_grab_focus (GTK_WIDGET (entry));
  return GDK_EVENT_STOP;
}
}

/* ======================================================================
 * GtkShortcutLabel: each key of the accelerator in a small frame
 * ====================================================================== */
class GtkQtShortcutLabel : public QWidget {
public:
  QStringList keys;
  QString disabled;
  QSize sizeHint () const override
  {
    QFontMetrics fm (font ());
    if (keys.isEmpty ()) return QSize (fm.horizontalAdvance (disabled) + 4, fm.height () + 6);
    int w = 0;
    for (const QString &k : keys) w += fm.horizontalAdvance (k) + 12 + 4;
    w += (keys.size () - 1) * (fm.horizontalAdvance (QLatin1Char ('+')) + 4);
    return QSize (w, fm.height () + 6);
  }
  QSize minimumSizeHint () const override { return sizeHint (); }
protected:
  void paintEvent (QPaintEvent *) override
  {
    QPainter p (this);
    p.setRenderHint (QPainter::Antialiasing);
    QFontMetrics fm (font ());
    if (keys.isEmpty ()) {
      p.setPen (palette ().color (QPalette::Disabled, QPalette::WindowText));
      p.drawText (rect (), Qt::AlignVCenter | Qt::AlignLeft, disabled);
      return;
    }
    int x = 0, h = fm.height () + 4;
    int y = (height () - h) / 2;
    for (int i = 0; i < keys.size (); i++) {
      if (i) {
        p.setPen (palette ().color (QPalette::WindowText));
        p.drawText (QRect (x, y, fm.horizontalAdvance (QLatin1Char ('+')) + 4, h), Qt::AlignCenter, QStringLiteral ("+"));
        x += fm.horizontalAdvance (QLatin1Char ('+')) + 4;
      }
      int kw = fm.horizontalAdvance (keys[i]) + 12;
      QRectF r (x + 0.5, y + 0.5, kw, h);
      p.setPen (palette ().color (QPalette::Mid));
      p.setBrush (palette ().color (QPalette::Button));
      p.drawRoundedRect (r, 3, 3);
      p.setPen (palette ().color (QPalette::ButtonText));
      p.drawText (r, Qt::AlignCenter, keys[i]);
      x += kw + 4;
    }
  }
};

static QObject *shortcut_label_create (GtkWidget *) { return new GtkQtShortcutLabel; }

G_DEFINE_TYPE (GtkShortcutLabel, gtk_shortcut_label, GTK_TYPE_BOX)
static void gtk_shortcut_label_init (GtkShortcutLabel *) {}
static void gtk_shortcut_label_class_init (GtkShortcutLabelClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), shortcut_label_create);
  gtkqt_prop (klass, g_param_spec_string ("accelerator", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_shortcut_label_set_accelerator (GTK_SHORTCUT_LABEL (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_shortcut_label_get_accelerator (GTK_SHORTCUT_LABEL (o))); });
  gtkqt_prop (klass, g_param_spec_string ("disabled-text", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_shortcut_label_set_disabled_text (GTK_SHORTCUT_LABEL (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_shortcut_label_get_disabled_text (GTK_SHORTCUT_LABEL (o))); });
}

extern "C" {
GtkWidget *gtk_shortcut_label_new (const gchar *accelerator)
{
  return (GtkWidget *) g_object_new (GTK_TYPE_SHORTCUT_LABEL, "accelerator", accelerator, nullptr);
}

/* "<Primary><Shift>s" -> "Ctrl" "Shift" "S"; several accelerators are
 * separated by spaces in GTK, the first is shown */
void gtk_shortcut_label_set_accelerator (GtkShortcutLabel *self, const gchar *accelerator)
{
  g_object_set_data_full (G_OBJECT (self), "gtkqt-accelerator", g_strdup (accelerator), g_free);
  auto *l = dynamic_cast<GtkQtShortcutLabel *> (gtkqt_qw (GTK_WIDGET (self)));
  if (!l) return;
  l->keys.clear ();
  if (accelerator && *accelerator) {
    gchar **parts = g_strsplit (accelerator, " ", 2);
    guint key = 0;
    GdkModifierType mods = (GdkModifierType) 0;
    gtk_accelerator_parse (parts[0], &key, &mods);
    g_strfreev (parts);
    if (key || mods) {
      gchar *label = gtk_accelerator_get_label (key, mods);
      /* the label joins keys with '+'; a '+' key itself is the last part */
      QString s = QString::fromUtf8 (label);
      g_free (label);
      bool plus_key = s.endsWith (QLatin1String ("++")) || s == QLatin1String ("+");
      if (plus_key) s.chop (s == QLatin1String ("+") ? 1 : 2);
      l->keys = s.isEmpty () ? QStringList () : s.split (QLatin1Char ('+'));
      if (plus_key) l->keys << QStringLiteral ("+");
    }
  }
  l->updateGeometry ();
  l->update ();
  g_object_notify (G_OBJECT (self), "accelerator");
}
const gchar *gtk_shortcut_label_get_accelerator (GtkShortcutLabel *self)
{
  return (const gchar *) g_object_get_data (G_OBJECT (self), "gtkqt-accelerator");
}
void gtk_shortcut_label_set_disabled_text (GtkShortcutLabel *self, const gchar *text)
{
  g_object_set_data_full (G_OBJECT (self), "gtkqt-disabled-text", g_strdup (text), g_free);
  if (auto *l = dynamic_cast<GtkQtShortcutLabel *> (gtkqt_qw (GTK_WIDGET (self)))) {
    l->disabled = QString::fromUtf8 (text ? text : "");
    l->updateGeometry ();
    l->update ();
  }
}
const gchar *gtk_shortcut_label_get_disabled_text (GtkShortcutLabel *self)
{
  return (const gchar *) g_object_get_data (G_OBJECT (self), "gtkqt-disabled-text");
}
}

/* ======================================================================
 * GtkMenuToolButton: a QToolButton with a menu on its arrow part
 * ====================================================================== */
G_DEFINE_TYPE (GtkMenuToolButton, gtk_menu_tool_button, GTK_TYPE_TOOL_BUTTON)
static void gtk_menu_tool_button_init (GtkMenuToolButton *self)
{
  if (auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (self))) b->setPopupMode (QToolButton::MenuButtonPopup);
}
static void gtk_menu_tool_button_class_init (GtkMenuToolButtonClass *klass)
{
  g_signal_new ("show-menu", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_object ("menu", nullptr, nullptr, GTK_TYPE_MENU, RW),
              [] (GObject *o, const GValue *v) { gtk_menu_tool_button_set_menu (GTK_MENU_TOOL_BUTTON (o), (GtkWidget *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_menu_tool_button_get_menu (GTK_MENU_TOOL_BUTTON (o))); });
}

extern "C" {
GtkToolItem *gtk_menu_tool_button_new (GtkWidget *icon_widget, const gchar *label)
{
  auto *item = (GtkToolItem *) g_object_new (GTK_TYPE_MENU_TOOL_BUTTON, nullptr);
  if (label) gtk_tool_button_set_label (GTK_TOOL_BUTTON (item), label);
  if (icon_widget) gtk_tool_button_set_icon_widget (GTK_TOOL_BUTTON (item), icon_widget);
  return item;
}
GtkToolItem *gtk_menu_tool_button_new_from_stock (const gchar *stock_id)
{
  return (GtkToolItem *) g_object_new (GTK_TYPE_MENU_TOOL_BUTTON, "stock-id", stock_id, nullptr);
}

void gtk_menu_tool_button_set_menu (GtkMenuToolButton *button, GtkWidget *menu)
{
  auto *old = (GtkWidget *) g_object_get_data (G_OBJECT (button), "gtkqt-menu");
  if (old == menu) return;
  if (menu) g_object_ref_sink (menu);
  g_object_set_data_full (G_OBJECT (button), "gtkqt-menu", menu, menu ? g_object_unref : nullptr);
  auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (button));
  if (!b) return;
  QMenu *m = menu ? gtkqt_q<QMenu> (menu) : nullptr;
  b->setMenu (m);
  /* no menu: the arrow is insensitive, as in GTK (Qt hides it instead) */
  if (m && !b->property ("_gtkqt_show_menu").toBool ()) {
    b->setProperty ("_gtkqt_show_menu", true);
    GtkWidget *w = GTK_WIDGET (button);
    QObject::connect (m, &QMenu::aboutToShow, b, [w] { g_signal_emit_by_name (w, "show-menu"); });
  }
  g_object_notify (G_OBJECT (button), "menu");
}
GtkWidget *gtk_menu_tool_button_get_menu (GtkMenuToolButton *button)
{
  return (GtkWidget *) g_object_get_data (G_OBJECT (button), "gtkqt-menu");
}
void gtk_menu_tool_button_set_arrow_tooltip_text (GtkMenuToolButton *button, const gchar *text)
{
  g_object_set_data_full (G_OBJECT (button), "gtkqt-arrow-tooltip", g_strdup (text), g_free);
}
}

/* ======================================================================
 * GtkInvisible: a 1x1 window off screen, mapped, so grabs on it work
 * ====================================================================== */
static QObject *invisible_create (GtkWidget *)
{
  auto *qw = new QWidget (nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
  qw->setAttribute (Qt::WA_ShowWithoutActivating);
  qw->setAttribute (Qt::WA_TranslucentBackground);
  qw->setGeometry (-100, -100, 1, 1);
  return qw;
}

G_DEFINE_TYPE (GtkInvisible, gtk_invisible, GTK_TYPE_WIDGET)
static void gtk_invisible_init (GtkInvisible *self)
{
  /* GTK realizes and shows it at once (a toplevel nobody sees) */
  gtk_widget_show (GTK_WIDGET (self));
}
static void gtk_invisible_class_init (GtkInvisibleClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), invisible_create);
}

extern "C" {
GtkWidget *gtk_invisible_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_INVISIBLE, nullptr); }
GtkWidget *gtk_invisible_new_for_screen (GdkScreen *screen)
{
  GtkWidget *w = gtk_invisible_new ();
  gtk_invisible_set_screen (GTK_INVISIBLE (w), screen);
  return w;
}
void gtk_invisible_set_screen (GtkInvisible *invisible, GdkScreen *screen)
{
  g_object_set_data (G_OBJECT (invisible), "gtkqt-screen", screen);
}
GdkScreen *gtk_invisible_get_screen (GtkInvisible *invisible)
{
  auto *s = (GdkScreen *) g_object_get_data (G_OBJECT (invisible), "gtkqt-screen");
  return s ? s : gdk_screen_get_default ();
}
}

/* ======================================================================
 * GtkOffscreenWindow: a window laid out and painted, never on screen
 * ====================================================================== */
G_DEFINE_TYPE (GtkOffscreenWindow, gtk_offscreen_window, GTK_TYPE_WINDOW)
static void gtk_offscreen_window_init (GtkOffscreenWindow *self)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (self))) qw->setAttribute (Qt::WA_DontShowOnScreen);
}
static void gtk_offscreen_window_class_init (GtkOffscreenWindowClass *) {}

extern "C" {
GtkWidget *gtk_offscreen_window_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_OFFSCREEN_WINDOW, nullptr); }

GdkPixbuf *gtk_offscreen_window_get_pixbuf (GtkOffscreenWindow *offscreen)
{
  QWidget *qw = gtkqt_qw (GTK_WIDGET (offscreen));
  if (!qw) return nullptr;
  qw->ensurePolished ();
  if (qw->size ().isEmpty ()) qw->adjustSize ();
  QImage img = qw->grab ().toImage ().convertToFormat (QImage::Format_RGBA8888);
  GdkPixbuf *pb = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, img.width (), img.height ());
  for (int y = 0; y < img.height (); y++)
    memcpy (gdk_pixbuf_get_pixels (pb) + y * gdk_pixbuf_get_rowstride (pb), img.constScanLine (y), img.width () * 4);
  return pb;
}

/* the surface stays the window's: a new one per call, kept until the next */
cairo_surface_t *gtk_offscreen_window_get_surface (GtkOffscreenWindow *offscreen)
{
  GdkPixbuf *pb = gtk_offscreen_window_get_pixbuf (offscreen);
  if (!pb) return nullptr;
  cairo_surface_t *s = gdk_cairo_surface_create_from_pixbuf (pb, 1, nullptr);
  g_object_unref (pb);
  g_object_set_data_full (G_OBJECT (offscreen), "gtkqt-surface", s, (GDestroyNotify) cairo_surface_destroy);
  return s;
}
}

/* ======================================================================
 * GtkToolPalette and GtkToolItemGroup. A group is a header (a button
 * that collapses it, showing the label or label widget) over its items in
 * a grid of equal cells that wraps to the width it is given; the palette
 * stacks its groups. Items are icon-only tool buttons at the palette's
 * icon size, unless a style says otherwise.
 * ====================================================================== */
class GtkQtWrapLayout : public QLayout {
public:
  QList<QLayoutItem *> items;
  using QLayout::QLayout;
  ~GtkQtWrapLayout () override { qDeleteAll (items); }
  void addItem (QLayoutItem *i) override { items << i; }
  int count () const override { return items.size (); }
  QLayoutItem *itemAt (int i) const override { return items.value (i); }
  QLayoutItem *takeAt (int i) override { return i >= 0 && i < items.size () ? items.takeAt (i) : nullptr; }
  Qt::Orientations expandingDirections () const override { return Qt::Horizontal; }
  bool hasHeightForWidth () const override { return true; }
  QSize cell () const
  {
    QSize c (0, 0);
    for (QLayoutItem *i : items) if (!i->isEmpty ()) c = c.expandedTo (i->sizeHint ());
    return c;
  }
  int shown () const { int n = 0; for (QLayoutItem *i : items) if (!i->isEmpty ()) n++; return n; }
  int heightForWidth (int w) const override
  {
    QSize c = cell ();
    int n = shown ();
    if (!n || c.width () <= 0) return 0;
    int cols = qMax (1, w / c.width ());
    return ((n + cols - 1) / cols) * c.height ();
  }
  QSize sizeHint () const override { QSize c = cell (); return QSize (c.width () * qMax (1, shown ()), c.height ()); }
  QSize minimumSize () const override { return cell (); }
  void setGeometry (const QRect &r) override
  {
    QLayout::setGeometry (r);
    QSize c = cell ();
    if (c.width () <= 0) return;
    int cols = qMax (1, r.width () / c.width ()), k = 0;
    for (QLayoutItem *i : items) {
      if (i->isEmpty ()) continue;
      i->setGeometry (QRect (r.x () + (k % cols) * c.width (), r.y () + (k / cols) * c.height (), c.width (), c.height ()));
      k++;
    }
  }
};

struct ToolGroupData {
  QString label;
  GtkWidget *label_widget = nullptr;
  bool collapsed = false, label_set = false;
  PangoEllipsizeMode ellipsize = PANGO_ELLIPSIZE_NONE;
  GtkReliefStyle relief = GTK_RELIEF_NORMAL;
  QPointer<QToolButton> header;
  QPointer<QWidget> body;
  ~ToolGroupData () { if (label_widget) g_object_unref (label_widget); }
};
static ToolGroupData *grd (GtkToolItemGroup *g)
{
  auto *d = static_cast<ToolGroupData *> (g_object_get_data (G_OBJECT (g), "gtkqt-group"));
  if (!d) {
    d = new ToolGroupData;
    g_object_set_data_full (G_OBJECT (g), "gtkqt-group", d, [] (gpointer p) { delete static_cast<ToolGroupData *> (p); });
  }
  return d;
}
struct ToolPaletteData { GtkIconSize icon_size = GTK_ICON_SIZE_SMALL_TOOLBAR; GtkToolbarStyle style = GTK_TOOLBAR_ICONS; };
static ToolPaletteData *pd (GtkToolPalette *p)
{
  auto *d = static_cast<ToolPaletteData *> (g_object_get_data (G_OBJECT (p), "gtkqt-palette"));
  if (!d) {
    d = new ToolPaletteData;
    g_object_set_data_full (G_OBJECT (p), "gtkqt-palette", d, [] (gpointer x) { delete static_cast<ToolPaletteData *> (x); });
  }
  return d;
}
static GtkToolPalette *group_palette (GtkToolItemGroup *g)
{
  GtkWidget *p = GTK_WIDGET (g)->parent;
  return p && GTK_IS_TOOL_PALETTE (p) ? GTK_TOOL_PALETTE (p) : nullptr;
}

/* an item looks as the palette says */
static void group_style_item (GtkToolItemGroup *g, GtkWidget *item)
{
  auto *tb = qobject_cast<QToolButton *> (gtkqt_obj (item));
  if (!tb) return;
  GtkToolPalette *p = group_palette (g);
  GtkIconSize size = p ? pd (p)->icon_size : GTK_ICON_SIZE_SMALL_TOOLBAR;
  GtkToolbarStyle style = p ? pd (p)->style : GTK_TOOLBAR_ICONS;
  gint w = 16, h = 16;
  gtk_icon_size_lookup (size, &w, &h);
  tb->setIconSize (QSize (w, h));
  tb->setToolButtonStyle (style == GTK_TOOLBAR_TEXT ? Qt::ToolButtonTextOnly
                          : style == GTK_TOOLBAR_BOTH ? Qt::ToolButtonTextUnderIcon
                          : style == GTK_TOOLBAR_BOTH_HORIZ ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
}
static void group_update_header (GtkToolItemGroup *g)
{
  ToolGroupData *d = grd (g);
  if (!d->header) return;
  d->header->setArrowType (d->collapsed ? Qt::RightArrow : Qt::DownArrow);
  d->header->setAutoRaise (d->relief == GTK_RELIEF_NONE);
  QString text = d->label;
  if (d->label_widget && GTK_IS_LABEL (d->label_widget)) text = QString::fromUtf8 (gtk_label_get_text (GTK_LABEL (d->label_widget)));
  d->header->setText (text);
  /* no label at all: no header, as GTK's */
  d->header->setVisible (d->label_set ? d->label_widget != nullptr || !d->label.isEmpty () : true);
  if (d->body) d->body->setVisible (!d->collapsed);
}

static QObject *group_create (GtkWidget *w)
{
  auto *g = GTK_TOOL_ITEM_GROUP (w);
  ToolGroupData *d = grd (g);
  auto *q = new QWidget;
  auto *v = new QVBoxLayout (q);
  v->setContentsMargins (0, 0, 0, 0);
  v->setSpacing (0);
  d->header = new QToolButton (q);
  d->header->setToolButtonStyle (Qt::ToolButtonTextBesideIcon);
  d->header->setSizePolicy (QSizePolicy::Expanding, QSizePolicy::Fixed);
  QObject::connect (d->header, &QToolButton::clicked, q, [g] { gtk_tool_item_group_set_collapsed (g, !grd (g)->collapsed); });
  v->addWidget (d->header);
  d->body = new QWidget (q);
  new GtkQtWrapLayout (d->body);
  d->body->layout ()->setContentsMargins (0, 0, 0, 0);
  QSizePolicy sp (QSizePolicy::Preferred, QSizePolicy::Preferred);
  sp.setHeightForWidth (true);
  d->body->setSizePolicy (sp);
  v->addWidget (d->body);
  group_update_header (g);
  return q;
}
static void group_place (GtkContainer *c, GtkWidget *child)
{
  ToolGroupData *d = grd (GTK_TOOL_ITEM_GROUP (c));
  QWidget *cw = gtkqt_qw (child);
  if (!cw || !d->body) return;
  cw->setParent (d->body);
  auto *l = static_cast<GtkQtWrapLayout *> (d->body->layout ());
  int pos = g_list_index (GTK_WIDGET (c)->priv->children, child);
  l->items.insert (qBound (0, pos, (int) l->items.size ()), new QWidgetItem (cw));
  l->invalidate ();
  group_style_item (GTK_TOOL_ITEM_GROUP (c), child);
  if (child->priv->visible) cw->show ();
}
static void group_unplace (GtkContainer *c, GtkWidget *child)
{
  ToolGroupData *d = grd (GTK_TOOL_ITEM_GROUP (c));
  QWidget *cw = gtkqt_qw (child);
  if (!cw || !d->body) return;
  d->body->layout ()->removeWidget (cw);
  cw->hide ();
  cw->setParent (nullptr);
}
/* the items in the children's order */
static void group_reorder (GtkToolItemGroup *g)
{
  ToolGroupData *d = grd (g);
  if (!d->body) return;
  auto *l = static_cast<GtkQtWrapLayout *> (d->body->layout ());
  QList<QLayoutItem *> sorted;
  for (GList *c = GTK_WIDGET (g)->priv->children; c; c = c->next) {
    QWidget *cw = gtkqt_qw ((GtkWidget *) c->data);
    for (QLayoutItem *i : l->items) if (i->widget () == cw) { sorted << i; break; }
  }
  for (QLayoutItem *i : l->items) if (!sorted.contains (i)) sorted << i;
  l->items = sorted;
  l->invalidate ();
}
static void group_add (GtkContainer *c, GtkWidget *child)
{
  if (GTK_IS_TOOL_ITEM (child)) gtk_tool_item_group_insert (GTK_TOOL_ITEM_GROUP (c), GTK_TOOL_ITEM (child), -1);
}

G_DEFINE_TYPE (GtkToolItemGroup, gtk_tool_item_group, GTK_TYPE_CONTAINER)
static void gtk_tool_item_group_init (GtkToolItemGroup *) {}
#define TIG(o) GTK_TOOL_ITEM_GROUP (o)
static void gtk_tool_item_group_class_init (GtkToolItemGroupClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), group_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), group_place, group_unplace);
  GTK_CONTAINER_CLASS (klass)->add = group_add;
  gtkqt_prop (klass, g_param_spec_string ("label", nullptr, nullptr, "", RW),
              [] (GObject *o, const GValue *v) { gtk_tool_item_group_set_label (TIG (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_tool_item_group_get_label (TIG (o))); });
  gtkqt_prop (klass, g_param_spec_object ("label-widget", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_tool_item_group_set_label_widget (TIG (o), (GtkWidget *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_tool_item_group_get_label_widget (TIG (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("collapsed", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_tool_item_group_set_collapsed (TIG (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_tool_item_group_get_collapsed (TIG (o))); });
}

static QObject *palette_create (GtkWidget *)
{
  auto *q = new QWidget;
  auto *v = new QVBoxLayout (q);
  v->setContentsMargins (0, 0, 0, 0);
  v->setSpacing (0);
  v->addStretch (1);
  return q;
}
static void palette_place (GtkContainer *c, GtkWidget *child)
{
  QWidget *q = gtkqt_qw (GTK_WIDGET (c)), *cw = gtkqt_qw (child);
  if (!q || !cw) return;
  auto *v = static_cast<QVBoxLayout *> (q->layout ());
  int pos = g_list_index (GTK_WIDGET (c)->priv->children, child);
  v->insertWidget (qBound (0, pos, v->count () - 1), cw);
  if (GTK_IS_TOOL_ITEM_GROUP (child)) {
    for (GList *i = child->priv->children; i; i = i->next) group_style_item (GTK_TOOL_ITEM_GROUP (child), (GtkWidget *) i->data);
    gtkqt_sync_visible (child);
  }
  if (child->priv->visible) cw->show ();
}
static void palette_restyle (GtkToolPalette *p)
{
  for (GList *g = GTK_WIDGET (p)->priv->children; g; g = g->next)
    if (GTK_IS_TOOL_ITEM_GROUP (g->data))
      for (GList *i = GTK_WIDGET (g->data)->priv->children; i; i = i->next)
        group_style_item (GTK_TOOL_ITEM_GROUP (g->data), (GtkWidget *) i->data);
  if (QWidget *q = gtkqt_qw (GTK_WIDGET (p))) q->updateGeometry ();
}

G_DEFINE_TYPE (GtkToolPalette, gtk_tool_palette, GTK_TYPE_CONTAINER)
static void gtk_tool_palette_init (GtkToolPalette *) {}
static void gtk_tool_palette_class_init (GtkToolPaletteClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), palette_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), palette_place, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("icon-size", nullptr, nullptr, gtk_icon_size_get_type (), GTK_ICON_SIZE_SMALL_TOOLBAR, RW),
              [] (GObject *o, const GValue *v) { gtk_tool_palette_set_icon_size (GTK_TOOL_PALETTE (o), (GtkIconSize) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_tool_palette_get_icon_size (GTK_TOOL_PALETTE (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("toolbar-style", nullptr, nullptr, gtk_toolbar_style_get_type (), GTK_TOOLBAR_ICONS, RW),
              [] (GObject *o, const GValue *v) { gtk_tool_palette_set_style (GTK_TOOL_PALETTE (o), (GtkToolbarStyle) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_tool_palette_get_style (GTK_TOOL_PALETTE (o))); });
}

extern "C" {

GtkWidget *gtk_tool_item_group_new (const gchar *label)
{
  return (GtkWidget *) g_object_new (GTK_TYPE_TOOL_ITEM_GROUP, "label", label, nullptr);
}
void gtk_tool_item_group_set_label (GtkToolItemGroup *g, const gchar *label)
{
  ToolGroupData *d = grd (g);
  d->label = QString::fromUtf8 (label ? label : "");
  d->label_set = true;
  if (d->label_widget) { g_object_unref (d->label_widget); d->label_widget = nullptr; }
  if (label) { d->label_widget = gtk_label_new (label); g_object_ref_sink (d->label_widget); }
  group_update_header (g);
}
const gchar *gtk_tool_item_group_get_label (GtkToolItemGroup *g)
{
  ToolGroupData *d = grd (g);
  if (d->label_widget && GTK_IS_LABEL (d->label_widget)) return gtk_label_get_label (GTK_LABEL (d->label_widget));
  return nullptr;
}
void gtk_tool_item_group_set_label_widget (GtkToolItemGroup *g, GtkWidget *label_widget)
{
  ToolGroupData *d = grd (g);
  if (label_widget) g_object_ref_sink (label_widget);
  if (d->label_widget) g_object_unref (d->label_widget);
  d->label_widget = label_widget;
  d->label_set = true;
  if (!label_widget) d->label.clear ();
  group_update_header (g);
}
GtkWidget *gtk_tool_item_group_get_label_widget (GtkToolItemGroup *g) { return grd (g)->label_widget; }
void gtk_tool_item_group_set_collapsed (GtkToolItemGroup *g, gboolean collapsed)
{
  ToolGroupData *d = grd (g);
  if (d->collapsed == !!collapsed) return;
  d->collapsed = collapsed;
  group_update_header (g);
  g_object_notify (G_OBJECT (g), "collapsed");
}
gboolean gtk_tool_item_group_get_collapsed (GtkToolItemGroup *g) { return grd (g)->collapsed; }
void gtk_tool_item_group_set_ellipsize (GtkToolItemGroup *g, PangoEllipsizeMode e) { grd (g)->ellipsize = e; }
PangoEllipsizeMode gtk_tool_item_group_get_ellipsize (GtkToolItemGroup *g) { return grd (g)->ellipsize; }
void gtk_tool_item_group_set_header_relief (GtkToolItemGroup *g, GtkReliefStyle style) { grd (g)->relief = style; group_update_header (g); }
GtkReliefStyle gtk_tool_item_group_get_header_relief (GtkToolItemGroup *g) { return grd (g)->relief; }

void gtk_tool_item_group_insert (GtkToolItemGroup *g, GtkToolItem *item, gint position)
{
  GtkWidget *w = GTK_WIDGET (g), *iw = GTK_WIDGET (item);
  if (iw->parent) return;
  gtkqt_container_adopt (GTK_CONTAINER (g), iw);
  if (position >= 0) gtk_tool_item_group_set_item_position (g, item, position);
  (void) w;
}
void gtk_tool_item_group_set_item_position (GtkToolItemGroup *g, GtkToolItem *item, gint position)
{
  GtkWidget *w = GTK_WIDGET (g);
  GList *link = g_list_find (w->priv->children, item);
  if (!link) return;
  w->priv->children = g_list_delete_link (w->priv->children, link);
  w->priv->children = g_list_insert (w->priv->children, item, position);
  group_reorder (g);
}
gint gtk_tool_item_group_get_item_position (GtkToolItemGroup *g, GtkToolItem *item) { return g_list_index (GTK_WIDGET (g)->priv->children, item); }
guint gtk_tool_item_group_get_n_items (GtkToolItemGroup *g) { return g_list_length (GTK_WIDGET (g)->priv->children); }
GtkToolItem *gtk_tool_item_group_get_nth_item (GtkToolItemGroup *g, guint index)
{
  return (GtkToolItem *) g_list_nth_data (GTK_WIDGET (g)->priv->children, index);
}
GtkToolItem *gtk_tool_item_group_get_drop_item (GtkToolItemGroup *g, gint x, gint y)
{
  QWidget *q = gtkqt_qw (GTK_WIDGET (g));
  for (GList *c = GTK_WIDGET (g)->priv->children; c && q; c = c->next)
    if (QWidget *cw = gtkqt_qw ((GtkWidget *) c->data))
      if (cw->isVisible () && QRect (cw->mapTo (q, QPoint ()), cw->size ()).contains (x, y)) return (GtkToolItem *) c->data;
  return nullptr;
}

GtkWidget *gtk_tool_palette_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_TOOL_PALETTE, nullptr); }
void gtk_tool_palette_set_group_position (GtkToolPalette *p, GtkToolItemGroup *g, gint position)
{
  GtkWidget *w = GTK_WIDGET (p);
  GList *link = g_list_find (w->priv->children, g);
  QWidget *q = gtkqt_qw (w), *gw = gtkqt_qw (GTK_WIDGET (g));
  if (!link) return;
  w->priv->children = g_list_delete_link (w->priv->children, link);
  w->priv->children = g_list_insert (w->priv->children, g, position);
  if (q && gw) {
    auto *v = static_cast<QVBoxLayout *> (q->layout ());
    v->removeWidget (gw);
    v->insertWidget (qBound (0, g_list_index (w->priv->children, g), v->count () - 1), gw);
  }
}
gint gtk_tool_palette_get_group_position (GtkToolPalette *p, GtkToolItemGroup *g) { return g_list_index (GTK_WIDGET (p)->priv->children, g); }
/* exclusive: opening this group collapses the others */
void gtk_tool_palette_set_exclusive (GtkToolPalette *p, GtkToolItemGroup *g, gboolean exclusive)
{
  g_object_set_data (G_OBJECT (g), "gtkqt-exclusive", GINT_TO_POINTER (exclusive));
  g_signal_handlers_disconnect_by_data (g, p);
  if (exclusive)
    g_signal_connect (g, "notify::collapsed", G_CALLBACK (+[] (GObject *o, GParamSpec *, gpointer pal) {
      if (gtk_tool_item_group_get_collapsed (GTK_TOOL_ITEM_GROUP (o))) return;
      for (GList *c = GTK_WIDGET (pal)->priv->children; c; c = c->next)
        if (c->data != o && GTK_IS_TOOL_ITEM_GROUP (c->data)) gtk_tool_item_group_set_collapsed (GTK_TOOL_ITEM_GROUP (c->data), TRUE);
    }), p);
}
gboolean gtk_tool_palette_get_exclusive (GtkToolPalette *, GtkToolItemGroup *g) { return g_object_get_data (G_OBJECT (g), "gtkqt-exclusive") != nullptr; }
void gtk_tool_palette_set_expand (GtkToolPalette *p, GtkToolItemGroup *g, gboolean expand)
{
  g_object_set_data (G_OBJECT (g), "gtkqt-expand", GINT_TO_POINTER (expand));
  QWidget *q = gtkqt_qw (GTK_WIDGET (p)), *gw = gtkqt_qw (GTK_WIDGET (g));
  if (q && gw) static_cast<QVBoxLayout *> (q->layout ())->setStretchFactor (gw, expand ? 1 : 0);
}
gboolean gtk_tool_palette_get_expand (GtkToolPalette *, GtkToolItemGroup *g) { return g_object_get_data (G_OBJECT (g), "gtkqt-expand") != nullptr; }
void gtk_tool_palette_set_icon_size (GtkToolPalette *p, GtkIconSize size)
{
  if (pd (p)->icon_size == size) return;
  pd (p)->icon_size = size;
  palette_restyle (p);
  g_object_notify (G_OBJECT (p), "icon-size");
}
void gtk_tool_palette_unset_icon_size (GtkToolPalette *p) { gtk_tool_palette_set_icon_size (p, GTK_ICON_SIZE_SMALL_TOOLBAR); }
GtkIconSize gtk_tool_palette_get_icon_size (GtkToolPalette *p) { return pd (p)->icon_size; }
void gtk_tool_palette_set_style (GtkToolPalette *p, GtkToolbarStyle style)
{
  if (pd (p)->style == style) return;
  pd (p)->style = style;
  palette_restyle (p);
  g_object_notify (G_OBJECT (p), "toolbar-style");
}
void gtk_tool_palette_unset_style (GtkToolPalette *p) { gtk_tool_palette_set_style (p, GTK_TOOLBAR_ICONS); }
GtkToolbarStyle gtk_tool_palette_get_style (GtkToolPalette *p) { return pd (p)->style; }
GtkToolItemGroup *gtk_tool_palette_get_drop_group (GtkToolPalette *p, gint x, gint y)
{
  QWidget *q = gtkqt_qw (GTK_WIDGET (p));
  for (GList *c = GTK_WIDGET (p)->priv->children; c && q; c = c->next)
    if (QWidget *gw = gtkqt_qw ((GtkWidget *) c->data))
      if (gw->isVisible () && gw->geometry ().contains (x, y)) return GTK_TOOL_ITEM_GROUP (c->data);
  return nullptr;
}
GtkToolItem *gtk_tool_palette_get_drop_item (GtkToolPalette *p, gint x, gint y)
{
  GtkToolItemGroup *g = gtk_tool_palette_get_drop_group (p, x, y);
  QWidget *gw = g ? gtkqt_qw (GTK_WIDGET (g)) : nullptr;
  return gw ? gtk_tool_item_group_get_drop_item (g, x - gw->x (), y - gw->y ()) : nullptr;
}

} /* extern "C" */
