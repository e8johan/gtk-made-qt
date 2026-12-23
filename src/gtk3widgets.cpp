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
