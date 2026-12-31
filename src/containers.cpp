/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * Containers: GtkWindow, boxes, grids, tables, frames, paned, notebook,
 * stack, scrolled window, header bar, separators, status bar...
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <QStylePainter>
#include <QStyleOptionGroupBox>
#include <QtWidgets>

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

static QBoxLayout *box_layout (GtkWidget *w)
{
  QWidget *c = gtkqt_content (w);
  return c ? qobject_cast<QBoxLayout *> (c->layout ()) : nullptr;
}

/* ======================================================================
 * GtkWindow
 * ====================================================================== */
static GListStore *s_toplevel_model = nullptr;

static GListStore *toplevel_model ()
{
  if (!s_toplevel_model) s_toplevel_model = g_list_store_new (GTK_TYPE_WIDGET);
  return s_toplevel_model;
}

struct WindowData {
  int default_w = -1, default_h = -1;
  QSize placed_size; QPoint placed_pos;   /* what window_place gave it */
  GtkWindowPosition position = GTK_WIN_POS_NONE;
  GtkWindow *transient_for = nullptr;
  bool destroy_with_parent = false;
  bool shown_once = false;
  bool modal = false;
  bool user_ref = true;
  GtkApplication *application = nullptr;
  GtkWidget *titlebar = nullptr;
  GtkWindowGroup *group = nullptr;
  GtkWindowType type = GTK_WINDOW_TOPLEVEL;   /* construct-only "type" */
};

static WindowData *window_data (GtkWindow *w)
{
  auto *d = static_cast<WindowData *> (g_object_get_data (G_OBJECT (w), "gtkqt-window"));
  if (!d) {
    d = new WindowData;
    g_object_set_data_full (G_OBJECT (w), "gtkqt-window", d, [] (gpointer p) { delete static_cast<WindowData *> (p); });
  }
  return d;
}

/* QDialog with GTK semantics for Escape: GtkDialog's "close" key binding
 * (subclasses override it: GimpDialog sends itself a delete event) */
class GtkQtDialogWidget : public QDialog {
public:
  void reject () override
  {
    GtkWidget *w = gtkqt_from_qobject (this);
    if (w && GTK_IS_DIALOG (w) && !w->priv->destroyed) {
      GtkQtEmitGuard guard;
      g_object_ref (w);
      g_signal_emit_by_name (w, "close");
      g_object_unref (w);
    } else {
      close ();
    }
  }
};

static QObject *window_create (GtkWidget *w)
{
  /* plain windows are canvases: programs draw on top-level windows too (XMMS) */
  QWidget *win = GTK_IS_DIALOG (w) ? new GtkQtDialogWidget : qobject_cast<QWidget *> (gtkqt_canvas_create (w));
  if (!GTK_IS_DIALOG (w)) win->setWindowFlags (window_data (GTK_WINDOW (w))->type == GTK_WINDOW_POPUP ? Qt::Popup : Qt::Window);
  auto *l = new QVBoxLayout (win);
  l->setContentsMargins (0, 0, 0, 0);
  l->setSpacing (0);
  return win;
}

static void window_place (GtkContainer *c, GtkWidget *child)
{
  QWidget *win = gtkqt_qw (GTK_WIDGET (c));
  QWidget *cw = gtkqt_qw (child);
  if (!win || !cw) return;
  auto *l = qobject_cast<QBoxLayout *> (win->layout ());
  WindowData *d = window_data (GTK_WINDOW (c));
  if (child == d->titlebar) l->insertWidget (0, cw);
  else l->addWidget (cw, 1);
}

G_DEFINE_TYPE (GtkWindow, gtk_window, GTK_TYPE_BIN)

static void gtk_window_real_dispose (GObject *o)
{
  GtkWindow *win = GTK_WINDOW (o);
  WindowData *d = window_data (win);
  bool drop_ref = d->user_ref;
  d->user_ref = false;
  if (d->titlebar) {
    GtkWidget *tb = d->titlebar;
    d->titlebar = nullptr;
    gtk_widget_destroy (tb);
    g_object_unref (tb);
  }
  if (d->application) gtk_application_remove_window (d->application, win);
  guint pos;
  if (s_toplevel_model && g_list_store_find (s_toplevel_model, o, &pos))
    g_list_store_remove (s_toplevel_model, pos);
  G_OBJECT_CLASS (gtk_window_parent_class)->dispose (o);
  /* GTK holds a reference on toplevels until they are destroyed. */
  if (drop_ref) g_object_unref (o);
}

static void gtk_window_finalize (GObject *o)
{
  g_free (GTK_WINDOW (o)->title);
  G_OBJECT_CLASS (gtk_window_parent_class)->finalize (o);
}

static void gtk_window_init (GtkWindow *win)
{
  gtk_widget_set_has_window (GTK_WIDGET (win), TRUE);
  GTK_WIDGET (win)->priv->visible = false;
  GTK_WIDGET (win)->flags |= GTK_TOPLEVEL;
  g_object_ref_sink (win);
  window_data (win)->user_ref = true;
  g_list_store_append (toplevel_model (), win);
}

static gboolean window_close_request_accumulator (GSignalInvocationHint *, GValue *ret, const GValue *handler_ret, gpointer)
{
  gboolean handled = g_value_get_boolean (handler_ret);
  g_value_set_boolean (ret, handled);
  return !handled;
}

static void window_forall (GtkContainer *c, gboolean include_internals, GtkCallback cb, gpointer data)
{
  GTK_CONTAINER_CLASS (gtk_window_parent_class)->forall (c, include_internals, cb, data);
  if (include_internals)
    if (GtkWidget *tb = window_data (GTK_WINDOW (c))->titlebar) cb (tb, data);   /* show_all reaches the header bar */
}

static void gtk_window_class_init (GtkWindowClass *klass)
{
  GTK_CONTAINER_CLASS (klass)->forall = window_forall;
  GObjectClass *oc = G_OBJECT_CLASS (klass);
  oc->dispose = gtk_window_real_dispose;
  oc->finalize = gtk_window_finalize;
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), window_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), window_place, gtkqt_bin_unplace_simple);
  g_signal_new ("close-request", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                G_STRUCT_OFFSET (GtkWindowClass, close_request), window_close_request_accumulator, nullptr, nullptr,
                G_TYPE_BOOLEAN, 0);
  g_signal_new ("activate-default", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                G_STRUCT_OFFSET (GtkWindowClass, activate_default), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("set-focus", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr,
                G_TYPE_NONE, 1, GTK_TYPE_WIDGET);

  gtkqt_prop (klass, g_param_spec_enum ("type-hint", nullptr, nullptr, gdk_window_type_hint_get_type (), GDK_WINDOW_TYPE_HINT_NORMAL, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_type_hint (GTK_WINDOW (o), (GdkWindowTypeHint) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_window_get_type_hint (GTK_WINDOW (o))); });
  gtkqt_prop (klass, g_param_spec_string ("title", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_title (GTK_WINDOW (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, GTK_WINDOW (o)->title); });
  gtkqt_prop (klass, g_param_spec_string ("role", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_role (GTK_WINDOW (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_window_get_role (GTK_WINDOW (o))); });
  gtkqt_prop (klass, g_param_spec_int ("default-width", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { auto *w = GTK_WINDOW (o); gtk_window_set_default_size (w, g_value_get_int (v), window_data (w)->default_h); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, window_data (GTK_WINDOW (o))->default_w); });
  gtkqt_prop (klass, g_param_spec_int ("default-height", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { auto *w = GTK_WINDOW (o); gtk_window_set_default_size (w, window_data (w)->default_w, g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, window_data (GTK_WINDOW (o))->default_h); });
  gtkqt_prop (klass, g_param_spec_boolean ("resizable", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_resizable (GTK_WINDOW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_window_get_resizable (GTK_WINDOW (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("destroy-with-parent", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_destroy_with_parent (GTK_WINDOW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_window_get_destroy_with_parent (GTK_WINDOW (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("modal", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_modal (GTK_WINDOW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_window_get_modal (GTK_WINDOW (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("decorated", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_decorated (GTK_WINDOW (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("deletable", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_deletable (GTK_WINDOW (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("hide-on-close", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_hide_on_close (GTK_WINDOW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_window_get_hide_on_close (GTK_WINDOW (o))); });
  gtkqt_prop (klass, g_param_spec_string ("icon-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_icon_name (GTK_WINDOW (o), g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("window-position", nullptr, nullptr, gtk_window_position_get_type (), GTK_WIN_POS_NONE, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_position (GTK_WINDOW (o), (GtkWindowPosition) g_value_get_enum (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("type", nullptr, nullptr, gtk_window_type_get_type (), GTK_WINDOW_TOPLEVEL,
                                        (GParamFlags) (RW | G_PARAM_CONSTRUCT_ONLY)),
              [] (GObject *o, const GValue *v) {
                /* set before the Qt side exists (construct-only): window_create reads it */
                auto type = (GtkWindowType) g_value_get_enum (v);
                window_data (GTK_WINDOW (o))->type = type;
                if (QWidget *qw = qobject_cast<QWidget *> (GTK_WIDGET (o)->priv ? GTK_WIDGET (o)->priv->obj.data () : nullptr))
                  if (type == GTK_WINDOW_POPUP && !GTK_IS_DIALOG (o)) qw->setWindowFlags (Qt::Popup);
              },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, window_data (GTK_WINDOW (o))->type); });
  gtkqt_prop (klass, g_param_spec_object ("transient-for", nullptr, nullptr, GTK_TYPE_WINDOW, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_transient_for (GTK_WINDOW (o), (GtkWindow *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_window_get_transient_for (GTK_WINDOW (o))); });
  gtkqt_prop (klass, g_param_spec_object ("application", nullptr, nullptr, GTK_TYPE_APPLICATION, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_application (GTK_WINDOW (o), (GtkApplication *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_window_get_application (GTK_WINDOW (o))); });
  gtkqt_prop (klass, g_param_spec_object ("titlebar", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_window_set_titlebar (GTK_WINDOW (o), (GtkWidget *) g_value_get_object (v)); }, nullptr);
}

/* ---------- GtkWindowGroup ----------
 * GTK's grabs (modal windows) act within a group. Windows not put in one
 * share the default group, so a modal window blocks the whole application,
 * as Qt::ApplicationModal does; a modal window whose transient parent is in
 * a group of its own blocks just that parent (Qt::WindowModal). */
struct _GtkWindowGroup { GObject parent_instance; QList<GtkWindow *> *windows; };
typedef struct { GObjectClass parent_class; } GtkWindowGroupClass;
G_DEFINE_TYPE (GtkWindowGroup, gtk_window_group, G_TYPE_OBJECT)
static void gtk_window_group_init (GtkWindowGroup *g) { g->windows = new QList<GtkWindow *>; }
static void window_group_dispose (GObject *o)
{
  auto *g = (GtkWindowGroup *) o;
  while (!g->windows->isEmpty ()) gtk_window_group_remove_window (g, g->windows->first ());
  G_OBJECT_CLASS (gtk_window_group_parent_class)->dispose (o);
}
static void window_group_finalize (GObject *o)
{
  delete ((GtkWindowGroup *) o)->windows;
  G_OBJECT_CLASS (gtk_window_group_parent_class)->finalize (o);
}
static void gtk_window_group_class_init (GtkWindowGroupClass *k)
{
  G_OBJECT_CLASS (k)->dispose = window_group_dispose;
  G_OBJECT_CLASS (k)->finalize = window_group_finalize;
}

static GtkWindowGroup *default_group ()
{
  static GtkWindowGroup *g = (GtkWindowGroup *) g_object_new (gtk_window_group_get_type (), nullptr);
  return g;
}

Qt::WindowModality gtkqt_window_modality (GtkWindow *w)
{
  WindowData *d = window_data (w);
  GtkWindow *t = d->transient_for;
  if (d->group || (t && window_data (t)->group)) return t ? Qt::WindowModal : Qt::ApplicationModal;
  return Qt::ApplicationModal;
}

extern "C" {
GtkWindowGroup *gtk_window_group_new (void) { return (GtkWindowGroup *) g_object_new (gtk_window_group_get_type (), nullptr); }
/* one function for weak_ref and weak_unref (two lambdas are two functions) */
static void window_group_window_gone (gpointer data, GObject *o)
{
  auto *grp = (GtkWindowGroup *) data;
  grp->windows->removeAll ((GtkWindow *) o);
  g_object_unref (grp);
}

void gtk_window_group_add_window (GtkWindowGroup *g, GtkWindow *w)
{
  WindowData *d = window_data (w);
  if (d->group == g) return;
  g_object_ref (g);
  if (d->group) gtk_window_group_remove_window (d->group, w);
  d->group = g;
  g->windows->append (w);
  g_object_weak_ref (G_OBJECT (w), window_group_window_gone, g);
}
void gtk_window_group_remove_window (GtkWindowGroup *g, GtkWindow *w)
{
  WindowData *d = window_data (w);
  if (d->group != g) return;
  d->group = nullptr;
  g->windows->removeAll (w);
  g_object_weak_unref (G_OBJECT (w), window_group_window_gone, g);
  g_object_unref (g);
}
GList *gtk_window_group_list_windows (GtkWindowGroup *g)
{
  GList *l = nullptr;
  for (GtkWindow *w : *g->windows) l = g_list_prepend (l, w);
  return g_list_reverse (l);
}
GtkWidget *gtk_window_group_get_current_grab (GtkWindowGroup *g)
{
  for (GtkWindow *w : *g->windows)
    if (window_data (w)->modal && gtk_widget_get_visible (GTK_WIDGET (w))) return GTK_WIDGET (w);
  return nullptr;
}
GtkWindowGroup *gtk_window_get_group (GtkWindow *w)
{
  if (w && window_data (w)->group) return window_data (w)->group;
  return default_group ();
}
gboolean gtk_window_has_group (GtkWindow *w) { return window_data (w)->group != nullptr; }
}

static void window_place (GtkWidget *w, bool again);
void gtkqt_window_before_show (GtkWidget *w)
{
  WindowData *d = window_data (GTK_WINDOW (w));
  QWidget *qw = gtkqt_qw (w);
  if (!qw || d->shown_once) return;
  d->shown_once = true;
  /* GTK realizes a window before working out its size and place: its
   * style is computed then ("style-updated"), where programs set their
   * default size (GIMP's dock windows) */
  gtk_widget_realize (w);
  /* a popup window parked off-screen (GIMP's text proxy, an invisible
   * helper) gets no input in GTK unless grabbed; a Qt popup takes every
   * key while it is open, so it becomes a plain unfocusable window */
  if (d->type == GTK_WINDOW_POPUP && !GTK_IS_DIALOG (w) && (qw->windowFlags () & Qt::Popup) == Qt::Popup) {
    /* (not resized yet: an unshown window's size is Qt's default, not its own) */
    QRect g (qw->pos (), qw->testAttribute (Qt::WA_Resized) ? qw->size () : qw->sizeHint ().expandedTo (QSize (1, 1)));
    bool on_screen = false;
    for (QScreen *sc : QGuiApplication::screens ()) on_screen |= sc->geometry ().intersects (g);
    if (!on_screen) {
      qw->setWindowFlags (Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::X11BypassWindowManagerHint);
      qw->setAttribute (Qt::WA_ShowWithoutActivating);
      qw->move (g.topLeft ());
    }
  }
  if (d->modal) qw->setWindowModality (gtkqt_window_modality (GTK_WINDOW (w)));
  /* GTK focuses the first focusable widget in geometric order (top to
   * bottom, then left to right), Qt the first one created: for dialogs
   * built with their buttons first, that would be a button. */
  QPointer<QWidget> guard (qw);
  QTimer::singleShot (0, qw, [guard] {
    if (!guard || guard->property ("gtkqt-focus-chosen").toBool ()) return;
    if (guard->windowFlags () & Qt::WindowDoesNotAcceptFocus) return;
    QWidget *best = nullptr;
    QPoint bp;
    for (QWidget *c : guard->findChildren<QWidget *> ()) {
      if (!c->isVisibleTo (guard) || !c->isEnabled () || !(c->focusPolicy () & Qt::TabFocus) || c->focusProxy ()) continue;
      /* GTK 2 push buttons do take focus, but are never first in practice;
       * check and radio buttons are (GIMP's tool options start with them,
       * not with the spin scale below, whose text Qt would select) */
      if (qobject_cast<QAbstractButton *> (c) && !qobject_cast<QCheckBox *> (c) && !qobject_cast<QRadioButton *> (c)) continue;
      QPoint p = c->mapTo (guard, QPoint (0, 0));
      if (!best || p.y () < bp.y () || (p.y () == bp.y () && p.x () < bp.x ())) { best = c; bp = p; }
    }
    if (best) {
      best->setFocus (Qt::TabFocusReason);
      gtkqt_tree_view_focus_to_cursor (best);
      /* not the user's keyboard: no focus indicator yet (GTK's focus-visible) */
      guard->setAttribute (Qt::WA_KeyboardFocusChange, false);
    }
  });
  window_place (w, false);
  /* GTK works out a new window's size on its next frame, after the code
   * that showed it has filled it (GIMP shows a dock window, then moves a
   * page into it): look once more then */
  auto *weak = g_new0 (GWeakRef, 1);
  g_weak_ref_init (weak, w);
  QTimer::singleShot (0, qw, [guard, weak] {
    auto *w = (GtkWidget *) g_weak_ref_get (weak);
    g_weak_ref_clear (weak);
    g_free (weak);
    if (!w) return;
    if (guard && w->priv && !w->priv->destroyed) window_place (w, true);
    g_object_unref (w);
  });
}

/* a window's first size and place; "again": the same once its content has
 * settled, unless someone resized or moved it in between */
static void window_place (GtkWidget *w, bool again)
{
  WindowData *d = window_data (GTK_WINDOW (w));
  QWidget *qw = gtkqt_qw (w);
  if (!qw) return;
  if (again && (qw->size () != d->placed_size || qw->pos () != d->placed_pos)) return;
  /* the window's full request, as GTK sizes it (adjustSize stops at 2/3
   * of the screen); only the screen itself limits it */
  /* requests changed since the layouts last looked (size requests set
   * before showing) reach them only through posted events: look again */
  for (QWidget *c : qw->findChildren<QWidget *> ()) c->updateGeometry ();   /* the layouts' cached child sizes */
  for (QLayout *l : qw->findChildren<QLayout *> ()) l->invalidate ();
  if (qw->layout ()) qw->layout ()->invalidate ();
  QSize want = qw->sizeHint ().expandedTo (qw->minimumSizeHint ());
  if (!want.isValid ()) qw->adjustSize ();
  else {
    if (QScreen *scr = qw->screen ()) want = want.boundedTo (scr->availableGeometry ().size ());
    qw->resize (want.expandedTo (qw->minimumSize ()));
  }
  QSize sz = qw->size ();
  if (d->default_w > 0 || d->default_h > 0) {
    QSize hint = qw->sizeHint ().expandedTo (qw->minimumSizeHint ());
    sz = QSize (d->default_w > 0 ? qMax (d->default_w, qw->minimumWidth ()) : hint.width (),
                d->default_h > 0 ? qMax (d->default_h, qw->minimumHeight ()) : hint.height ());
    qw->resize (sz);
  }
  QWidget *parent = d->transient_for ? gtkqt_qw (GTK_WIDGET (d->transient_for)) : nullptr;
  /* a position the program set (gtk_window_move, gtk_widget_set_uposition) wins, as on X */
  if (again && sz == d->placed_size) return;
  d->placed_size = sz;
  if (g_object_get_data (G_OBJECT (w), "gtkqt-positioned")) { d->placed_pos = qw->pos (); return; }
  /* (an explicit position wins over the parent: GIMP's tool dialogs open at the mouse) */
  if (parent && (d->position == GTK_WIN_POS_CENTER_ON_PARENT || d->position == GTK_WIN_POS_NONE)) {
    QRect pr = parent->frameGeometry ();
    QPoint p = pr.center () - QPoint (sz.width () / 2, sz.height () / 2);
    /* a big window over a small one (a dialog over XMMS's player) stays on the screen */
    if (QScreen *s = parent->screen ()) {
      QRect a = s->availableGeometry ();
      p.setX (qMax (a.left (), qMin (p.x (), a.right () + 1 - sz.width ())));
      p.setY (qMax (a.top (), qMin (p.y (), a.bottom () + 1 - sz.height ())));
    }
    qw->move (p);
  } else if (d->position == GTK_WIN_POS_CENTER || d->position == GTK_WIN_POS_CENTER_ALWAYS) {
    if (QScreen *s = QGuiApplication::primaryScreen ())
      qw->move (s->availableGeometry ().center () - QPoint (sz.width () / 2, sz.height () / 2));
  } else if (d->position == GTK_WIN_POS_MOUSE) {
    /* under the pointer, but on its screen, as GTK clamps it (GIMP's dialogs) */
    QPoint p = QCursor::pos () - QPoint (sz.width () / 2, sz.height () / 2);
    if (QScreen *s = QGuiApplication::screenAt (QCursor::pos ()) ? QGuiApplication::screenAt (QCursor::pos ()) : QGuiApplication::primaryScreen ()) {
      QRect a = s->availableGeometry ();
      p.setX (qMax (a.left (), qMin (p.x (), a.right () + 1 - sz.width ())));
      p.setY (qMax (a.top (), qMin (p.y (), a.bottom () + 1 - sz.height ())));
    }
    qw->move (p);
  }
  d->placed_pos = qw->pos ();
}

void gtkqt_window_set_menubar_widget (GtkWindow *window, QWidget *menubar)
{
  QWidget *win = gtkqt_qw (GTK_WIDGET (window));
  if (!win) return;
  if (QLayout *l = win->layout ()) {
    if (QWidget *old = l->menuBar ()) { l->setMenuBar (nullptr); gtkqt_defer_delete (old); }
    l->setMenuBar (menubar);
  }
}

void gtkqt_window_set_application_internal (GtkWindow *window, GtkApplication *app)
{
  window_data (window)->application = app;
}

extern "C" {

GtkWidget *gtk_window_new (GtkWindowType type)
{
  return (GtkWidget *) g_object_new (GTK_TYPE_WINDOW, "type", type, nullptr);
}

void gtk_window_set_title (GtkWindow *window, const gchar *title)
{
  g_free (window->title);
  window->title = g_strdup (title);
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->setWindowTitle (gtkqt_str (title));
  g_object_notify (G_OBJECT (window), "title");
}

const gchar *gtk_window_get_title (GtkWindow *window) { return window->title; }

void gtk_window_set_default_size (GtkWindow *window, gint width, gint height)
{
  WindowData *d = window_data (window);
  d->default_w = width;
  d->default_h = height;
  QWidget *qw = gtkqt_qw (GTK_WIDGET (window));
  if (qw && d->shown_once && (width > 0 || height > 0))
    qw->resize (width > 0 ? width : qw->width (), height > 0 ? height : qw->height ());
}

void gtk_window_get_default_size (GtkWindow *window, gint *width, gint *height)
{
  WindowData *d = window_data (window);
  if (width) *width = d->default_w;
  if (height) *height = d->default_h;
}

void gtk_window_resize (GtkWindow *window, gint width, gint height)
{
  WindowData *d = window_data (window);
  if (!d->shown_once) { gtk_window_set_default_size (window, width, height); return; }
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->resize (width, height);
}

void gtk_window_get_size (GtkWindow *window, gint *width, gint *height)
{
  QWidget *qw = gtkqt_qw (GTK_WIDGET (window));
  WindowData *d = window_data (window);
  QSize s = qw ? qw->size () : QSize ();
  if (qw && !d->shown_once && d->default_w > 0) s.setWidth (d->default_w);
  if (qw && !d->shown_once && d->default_h > 0) s.setHeight (d->default_h);
  if (width) *width = s.width ();
  if (height) *height = s.height ();
}

void gtk_window_move (GtkWindow *window, gint x, gint y)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->move (x, y);
  g_object_set_data (G_OBJECT (window), "gtkqt-positioned", GINT_TO_POINTER (1));
}

void gtk_window_get_position (GtkWindow *window, gint *root_x, gint *root_y)
{
  QWidget *qw = gtkqt_qw (GTK_WIDGET (window));
  if (root_x) *root_x = qw ? qw->x () : 0;
  if (root_y) *root_y = qw ? qw->y () : 0;
}

void gtk_window_set_position (GtkWindow *window, GtkWindowPosition position) { window_data (window)->position = position; }

void gtk_window_set_resizable (GtkWindow *window, gboolean resizable)
{
  QWidget *qw = gtkqt_qw (GTK_WIDGET (window));
  if (!qw) return;
  g_object_set_data (G_OBJECT (window), "gtkqt-fixed-size", GINT_TO_POINTER (!resizable));
  gtkqt_apply_size_request (GTK_WIDGET (window));
  if (QLayout *l = qw->layout ()) l->setSizeConstraint (resizable ? QLayout::SetDefaultConstraint : QLayout::SetFixedSize);
}

gboolean gtk_window_get_resizable (GtkWindow *window)
{
  return !g_object_get_data (G_OBJECT (window), "gtkqt-fixed-size");
}

void gtk_window_set_modal (GtkWindow *window, gboolean modal)
{
  WindowData *d = window_data (window);
  d->modal = modal;
  QWidget *qw = gtkqt_qw (GTK_WIDGET (window));
  if (!qw) return;
  bool was_visible = qw->isVisible ();
  if (was_visible) qw->hide ();   /* Qt can't change modality of a visible window */
  qw->setWindowModality (modal ? gtkqt_window_modality (window) : Qt::NonModal);
  if (was_visible) qw->show ();
}

gboolean gtk_window_get_modal (GtkWindow *window) { return window_data (window)->modal; }

/* the window goes when its transient parent is destroyed */
static void destroy_with_parent_cb (GtkWidget *, GtkWidget *self) { gtk_widget_destroy (self); }
void gtk_window_set_transient_for (GtkWindow *window, GtkWindow *parent)
{
  WindowData *d = window_data (window);
  if (d->transient_for) {
    g_signal_handlers_disconnect_by_func (d->transient_for, (gpointer) destroy_with_parent_cb, window);
    g_object_remove_weak_pointer (G_OBJECT (d->transient_for), (gpointer *) &d->transient_for);
  }
  d->transient_for = parent;
  if (parent) g_object_add_weak_pointer (G_OBJECT (parent), (gpointer *) &d->transient_for);
  if (parent && d->destroy_with_parent)
    g_signal_connect_object (parent, "destroy", G_CALLBACK (destroy_with_parent_cb), window, (GConnectFlags) 0);
}

GtkWindow *gtk_window_get_transient_for (GtkWindow *window) { return window_data (window)->transient_for; }
void gtk_window_set_destroy_with_parent (GtkWindow *window, gboolean setting)
{
  WindowData *d = window_data (window);
  if (d->transient_for) g_signal_handlers_disconnect_by_func (d->transient_for, (gpointer) destroy_with_parent_cb, window);
  d->destroy_with_parent = setting;
  if (setting && d->transient_for)
    g_signal_connect_object (d->transient_for, "destroy", G_CALLBACK (destroy_with_parent_cb), window, (GConnectFlags) 0);
}
gboolean gtk_window_get_destroy_with_parent (GtkWindow *window) { return window_data (window)->destroy_with_parent; }

static void set_window_flag (GtkWindow *window, Qt::WindowType flag, bool on)
{
  QWidget *qw = gtkqt_qw (GTK_WIDGET (window));
  if (!qw) return;
  bool vis = qw->isVisible ();
  qw->setWindowFlag (flag, on);
  if (vis) qw->show ();
}

void gtk_window_set_decorated (GtkWindow *window, gboolean setting) { set_window_flag (window, Qt::FramelessWindowHint, !setting); }
void gtk_window_set_deletable (GtkWindow *window, gboolean setting) { set_window_flag (window, Qt::WindowCloseButtonHint, setting); }
void gtk_window_set_keep_above (GtkWindow *window, gboolean setting) { set_window_flag (window, Qt::WindowStaysOnTopHint, setting); }

void gtk_window_set_icon_name (GtkWindow *window, const gchar *name)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->setWindowIcon (gtkqt_icon (name));
}

void gtk_window_set_default_icon_name (const gchar *name)
{
  gtkqt_ensure_app ();
  QApplication::setWindowIcon (gtkqt_icon (name));
}

gboolean gtk_window_set_icon_from_file (GtkWindow *window, const gchar *filename, GError **err)
{
  QIcon icon (gtkqt_str (filename));
  if (icon.isNull ()) {
    g_set_error (err, G_FILE_ERROR, G_FILE_ERROR_NOENT, "Could not load icon %s", filename);
    return FALSE;
  }
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->setWindowIcon (icon);
  return TRUE;
}

/* the hint picks the Qt window type, which the window manager sees the same way */
void gtk_window_set_type_hint (GtkWindow *window, GdkWindowTypeHint hint)
{
  if (!GTK_IS_WINDOW (window)) return;
  g_object_set_data (G_OBJECT (window), "gtkqt-type-hint", GINT_TO_POINTER (hint));
  QWidget *qw = gtkqt_qw (GTK_WIDGET (window));
  if (!qw || !qw->isWindow ()) return;
  Qt::WindowType type;
  switch (hint) {
  case GDK_WINDOW_TYPE_HINT_DIALOG: type = Qt::Dialog; break;
  case GDK_WINDOW_TYPE_HINT_UTILITY: case GDK_WINDOW_TYPE_HINT_TOOLBAR: type = Qt::Tool; break;
  case GDK_WINDOW_TYPE_HINT_SPLASHSCREEN: type = Qt::SplashScreen; break;
  case GDK_WINDOW_TYPE_HINT_NORMAL: type = Qt::Window; break;
  default: return;   /* menus, tooltips ...: GTK makes those itself */
  }
  bool visible = qw->isVisible ();
  Qt::WindowFlags flags = (qw->windowFlags () & ~Qt::WindowType_Mask) | type;
  if (flags == qw->windowFlags ()) return;
  qw->setWindowFlags (flags);
  if (visible) qw->show ();
}
GdkWindowTypeHint gtk_window_get_type_hint (GtkWindow *window)
{
  return (GdkWindowTypeHint) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (window), "gtkqt-type-hint"));
}
void gtk_window_set_wmclass (GtkWindow *, const gchar *, const gchar *) {}
/* the role names the window to the session manager: Qt's object name
 * is what Qt saves window state under */
void gtk_window_set_role (GtkWindow *window, const gchar *role)
{
  g_object_set_data_full (G_OBJECT (window), "gtkqt-role", g_strdup (role), g_free);
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->setObjectName (QString::fromUtf8 (role ? role : ""));
}
const gchar *gtk_window_get_role (GtkWindow *window) { return (const gchar *) g_object_get_data (G_OBJECT (window), "gtkqt-role"); }

void gtk_window_set_accept_focus (GtkWindow *window, gboolean setting)
{
  g_object_set_data (G_OBJECT (window), "gtkqt-no-accept-focus", GINT_TO_POINTER (!setting));
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->setAttribute (Qt::WA_ShowWithoutActivating, !setting);
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->setWindowFlag (Qt::WindowDoesNotAcceptFocus, !setting);
}
gboolean gtk_window_get_accept_focus (GtkWindow *window) { return !g_object_get_data (G_OBJECT (window), "gtkqt-no-accept-focus"); }

void gtk_window_set_focus_on_map (GtkWindow *window, gboolean setting)
{
  g_object_set_data (G_OBJECT (window), "gtkqt-no-focus-on-map", GINT_TO_POINTER (!setting));
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->setAttribute (Qt::WA_ShowWithoutActivating, !setting);
}
gboolean gtk_window_get_focus_on_map (GtkWindow *window) { return !g_object_get_data (G_OBJECT (window), "gtkqt-no-focus-on-map"); }

/* startup notification is the platform plugin's (Qt sends it on first show) */
void gtk_window_set_auto_startup_notification (gboolean) {}

/* the icon in every size: Qt picks the one it needs */
void gtk_window_set_default_icon_list (GList *list)
{
  gtkqt_ensure_app ();
  QIcon icon;
  for (GList *l = list; l; l = l->next)
    if (l->data) icon.addPixmap (QPixmap::fromImage (gtkqt_pixbuf_image ((GdkPixbuf *) l->data)));
  QApplication::setWindowIcon (icon);
}

/* GTK's inspector: not available */
void gtk_window_set_interactive_debugging (gboolean) {}

void gtk_window_present (GtkWindow *window)
{
  gtk_widget_show (GTK_WIDGET (window));
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) { qw->raise (); qw->activateWindow (); }
}

void gtk_window_present_with_time (GtkWindow *window, guint32) { gtk_window_present (window); }

void gtk_window_close (GtkWindow *window)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->close ();
}

void gtk_window_destroy (GtkWindow *window) { gtk_widget_destroy (GTK_WIDGET (window)); }
void gtk_window_maximize (GtkWindow *window) { if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->setWindowState (qw->windowState () | Qt::WindowMaximized); }
void gtk_window_unmaximize (GtkWindow *window) { if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->setWindowState (qw->windowState () & ~Qt::WindowMaximized); }
gboolean gtk_window_is_maximized (GtkWindow *window) { QWidget *qw = gtkqt_qw (GTK_WIDGET (window)); return qw && qw->isMaximized (); }
void gtk_window_fullscreen (GtkWindow *window) { if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->setWindowState (qw->windowState () | Qt::WindowFullScreen); }
void gtk_window_unfullscreen (GtkWindow *window) { if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->setWindowState (qw->windowState () & ~Qt::WindowFullScreen); }
void gtk_window_iconify (GtkWindow *window) { if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) qw->showMinimized (); }
void gtk_window_deiconify (GtkWindow *window)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window)))
    if (qw->windowState () & Qt::WindowMinimized) qw->setWindowState (qw->windowState () & ~Qt::WindowMinimized);
}
void gtk_window_minimize (GtkWindow *window) { gtk_window_iconify (window); }
gboolean gtk_window_is_active (GtkWindow *window) { QWidget *qw = gtkqt_qw (GTK_WIDGET (window)); return qw && qw->isActiveWindow (); }
void gtk_window_set_focus (GtkWindow *, GtkWidget *focus) { if (focus) gtk_widget_grab_focus (focus); }

GtkWidget *gtk_window_get_focus (GtkWindow *window)
{
  QWidget *qw = gtkqt_qw (GTK_WIDGET (window));
  return qw && qw->focusWidget () ? gtkqt_from_qobject (qw->focusWidget ()) : nullptr;
}

void gtk_window_set_default (GtkWindow *, GtkWidget *default_widget) { if (default_widget) gtk_widget_grab_default (default_widget); }
void gtk_window_set_default_widget (GtkWindow *window, GtkWidget *default_widget) { gtk_window_set_default (window, default_widget); }

void gtk_window_set_child (GtkWindow *window, GtkWidget *child)
{
  if (GtkWidget *old = GTK_BIN (window)->child) gtk_container_remove (GTK_CONTAINER (window), old);
  if (child) gtk_container_add (GTK_CONTAINER (window), child);
}

GtkWidget *gtk_window_get_child (GtkWindow *window) { return GTK_BIN (window)->child; }

GtkWidget *gtk_window_get_titlebar (GtkWindow *window) { return window_data (window)->titlebar; }
GdkScreen *gtk_window_get_screen (GtkWindow *) { return gdk_screen_get_default (); }
void gtk_window_set_screen (GtkWindow *, GdkScreen *) {}
void gtk_window_set_titlebar (GtkWindow *window, GtkWidget *titlebar)
{
  WindowData *d = window_data (window);
  if (d->titlebar) {
    GtkWidget *old = d->titlebar;
    d->titlebar = nullptr;
    gtk_widget_destroy (old);
    g_object_unref (old);
  }
  if (!titlebar) return;
  d->titlebar = titlebar;
  g_object_ref_sink (titlebar);
  titlebar->parent = GTK_WIDGET (window);
  window_place (GTK_CONTAINER (window), titlebar);
  gtkqt_sync_visible (titlebar);
}

void gtk_window_set_hide_on_close (GtkWindow *window, gboolean setting)
{
  g_object_set_data (G_OBJECT (window), "gtkqt-hide-on-close", GINT_TO_POINTER (setting));
}

gboolean gtk_window_get_hide_on_close (GtkWindow *window)
{
  return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (window), "gtkqt-hide-on-close"));
}

void gtk_window_set_application (GtkWindow *window, GtkApplication *application)
{
  WindowData *d = window_data (window);
  if (d->application == application) return;
  if (d->application) gtk_application_remove_window (d->application, window);
  if (application) gtk_application_add_window (application, window);
}

GtkApplication *gtk_window_get_application (GtkWindow *window) { return window_data (window)->application; }

void gtk_window_add_accel_group (GtkWindow *window, GtkAccelGroup *accel_group)
{
  if (!accel_group) return;
  gtkqt_accel_group_attach (accel_group, gtkqt_qw (GTK_WIDGET (window)));
  auto *groups = (GSList *) g_object_steal_data (G_OBJECT (window), "gtkqt-accel-groups");
  groups = g_slist_append (groups, g_object_ref (accel_group));
  g_object_set_data_full (G_OBJECT (window), "gtkqt-accel-groups", groups,
                          [] (gpointer l) { g_slist_free_full ((GSList *) l, g_object_unref); });
}

void gtk_window_remove_accel_group (GtkWindow *window, GtkAccelGroup *accel_group)
{
  if (!accel_group) return;
  gtkqt_accel_group_detach (accel_group, gtkqt_qw (GTK_WIDGET (window)));
  auto *groups = (GSList *) g_object_steal_data (G_OBJECT (window), "gtkqt-accel-groups");
  if (g_slist_find (groups, accel_group)) {
    groups = g_slist_remove (groups, accel_group);
    g_object_unref (accel_group);
  }
  g_object_set_data_full (G_OBJECT (window), "gtkqt-accel-groups", groups,
                          [] (gpointer l) { g_slist_free_full ((GSList *) l, g_object_unref); });
}

GSList *gtk_accel_groups_from_object (GObject *object)
{
  return (GSList *) g_object_get_data (object, "gtkqt-accel-groups");
}

GList *gtk_window_list_toplevels (void)
{
  GList *list = nullptr;
  if (!s_toplevel_model) return nullptr;
  guint n = g_list_model_get_n_items (G_LIST_MODEL (s_toplevel_model));
  for (guint i = 0; i < n; i++) {
    gpointer item = g_list_model_get_item (G_LIST_MODEL (s_toplevel_model), i);
    list = g_list_append (list, item);
    g_object_unref (item);
  }
  return list;
}

GListModel *gtk_window_get_toplevels (void) { return G_LIST_MODEL (toplevel_model ()); }

} /* extern "C" */

/* ======================================================================
 * GtkBox (+ GtkHBox/GtkVBox/GtkButtonBox/GtkStatusbar)
 * ====================================================================== */
struct BoxData {
  Qt::Orientation orientation = Qt::Horizontal;
  int spacing = 0;
  bool homogeneous = false;
  int button_box_style = 0;
  GtkWidget *center = nullptr;   /* gtk_box_set_center_widget */
};

static BoxData *box_data (GtkWidget *w)
{
  auto *d = static_cast<BoxData *> (g_object_get_data (G_OBJECT (w), "gtkqt-box"));
  if (!d) {
    d = new BoxData;
    g_object_set_data_full (G_OBJECT (w), "gtkqt-box", d, [] (gpointer p) { delete static_cast<BoxData *> (p); });
  }
  return d;
}

static QObject *box_create (GtkWidget *w)
{
  auto *qw = new QWidget;
  /* an orientation set before the Qt side existed (a template, a
   * construct property) is kept; GtkVBox/GtkHBox fix theirs */
  if (GTK_IS_VBOX (w)) box_data (w)->orientation = Qt::Vertical;
  else if (GTK_IS_HBOX (w)) box_data (w)->orientation = Qt::Horizontal;
  Qt::Orientation o = box_data (w)->orientation;
  auto *l = new QBoxLayout (o == Qt::Horizontal ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom, qw);
  l->setContentsMargins (0, 0, 0, 0);
  l->setSpacing (0);
  return qw;
}

Qt::Alignment gtkqt_child_alignment (GtkWidget *child, Qt::Orientation box_orientation, gboolean fill)
{
  Qt::Alignment a;
  GtkAlign h = child->priv->halign, v = child->priv->valign;
  auto hflag = [] (GtkAlign al) -> Qt::Alignment {
    switch (al) {
    case GTK_ALIGN_START: return Qt::AlignLeft;
    case GTK_ALIGN_END: return Qt::AlignRight;
    case GTK_ALIGN_CENTER: return Qt::AlignHCenter;
    default: return Qt::Alignment ();
    }
  };
  auto vflag = [] (GtkAlign al) -> Qt::Alignment {
    switch (al) {
    case GTK_ALIGN_START: return Qt::AlignTop;
    case GTK_ALIGN_END: return Qt::AlignBottom;
    case GTK_ALIGN_CENTER: case GTK_ALIGN_BASELINE: return Qt::AlignVCenter;
    default: return Qt::Alignment ();
    }
  };
  a |= hflag (h);
  a |= vflag (v);
  if (!fill) {
    if (box_orientation == Qt::Horizontal && !(a & Qt::AlignHorizontal_Mask)) a |= Qt::AlignHCenter;
    if (box_orientation == Qt::Vertical && !(a & Qt::AlignVertical_Mask)) a |= Qt::AlignVCenter;
  }
  return a;
}

int gtkqt_child_stretch (GtkWidget *child, Qt::Orientation orientation, gboolean expand)
{
  if (expand) return 1;
  bool e = orientation == Qt::Horizontal ? child->priv->hexpand : child->priv->vexpand;
  return e ? 1 : 0;
}

static bool child_wants_space (GtkWidget *child, Qt::Orientation o)
{
  if (child->priv->pack_expand) return true;
  if (o == Qt::Horizontal ? child->priv->hexpand : child->priv->vexpand) return true;
  QWidget *cw = gtkqt_qw (child);
  if (!cw || cw->isHidden ()) return false;
  /* GTK 3/4: expand set on the child or on something inside it; GTK 1/2
   * gives spare room only to children packed to expand, whatever is
   * inside the others (GIMP's tool options stay at the top) */
  if (gtkqt_api >= 3) return gtk_widget_compute_expand (child, o == Qt::Horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL);
  return false;
}

/* the room a box leaves over: taken by its stretch, but not "expanding",
 * so the box does not ask its Qt parent (a toolbar) for more room than its
 * children want, as a GTK box does not */
static void box_filler (QBoxLayout *l)
{
  l->addItem (new QSpacerItem (0, 0, QSizePolicy::Preferred, QSizePolicy::Preferred));
  l->setStretch (l->count () - 1, 1);
}

static void box_rebuild (GtkWidget *box)
{
  QBoxLayout *l = box_layout (box);
  if (!l) return;
  BoxData *d = box_data (box);
  while (QLayoutItem *it = l->takeAt (0)) {
    if (!it->widget ()) delete it;
    else delete it;   /* QWidgetItem: the widget itself stays */
  }
  QList<GtkWidget *> start, end;
  for (GList *li = box->priv->children; li; li = li->next) {
    auto *c = (GtkWidget *) li->data;
    if (c == d->center) continue;
    if (c->priv->pack_type == GTK_PACK_END) end.prepend (c); else start.append (c);
  }
  /* a button box lays its buttons out by its style, at their natural
   * size (the same for all, the widest), whatever expand they were added
   * with; GTK_BUTTONBOX_EXPAND shares out the room */
  if (GTK_IS_BUTTON_BOX (box) && d->button_box_style != GTK_BUTTONBOX_EXPAND) {
    QList<GtkWidget *> all = start + end;
    int widest = 0;
    for (GtkWidget *c : all)
      if (QWidget *cw = gtkqt_qw (c)) if (!cw->isHidden ()) widest = qMax (widest, d->orientation == Qt::Horizontal ? cw->sizeHint ().width () : cw->sizeHint ().height ());
    auto stretch = [&] { box_filler (l); };
    int style = d->button_box_style;
    /* secondary children (a dialog's Help) sit together at the other end */
    QList<GtkWidget *> sec;
    for (GtkWidget *c : all) if (g_object_get_data (G_OBJECT (c), "gtkqt-secondary-child")) sec << c;
    for (GtkWidget *c : sec) all.removeOne (c);
    auto add_group = [&] (const QList<GtkWidget *> &g) {
      bool f = true;
      for (GtkWidget *c : g) {
        QWidget *cw = gtkqt_qw (c);
        if (!cw) continue;
        if (!f && d->spacing) l->addSpacing (d->spacing);
        f = false;
        if (d->orientation == Qt::Horizontal) cw->setMinimumWidth (widest); else cw->setMinimumHeight (widest);
        l->addWidget (cw, 0);
      }
    };
    if (!sec.isEmpty ()) {
      if (style == GTK_BUTTONBOX_START) { add_group (all); stretch (); add_group (sec); }
      else { add_group (sec); stretch (); add_group (all); if (style == GTK_BUTTONBOX_CENTER || style == GTK_BUTTONBOX_SPREAD) stretch (); }
      return;
    }
    bool first = true;
    if (style == GTK_BUTTONBOX_END || style == GTK_BUTTONBOX_CENTER || style == GTK_BUTTONBOX_SPREAD) stretch ();
    for (GtkWidget *c : all) {
      QWidget *cw = gtkqt_qw (c);
      if (!cw) continue;
      if (!first) {
        if (style == GTK_BUTTONBOX_EDGE || style == GTK_BUTTONBOX_SPREAD) stretch ();
        else if (d->spacing) l->addSpacing (d->spacing);
      }
      first = false;
      if (d->orientation == Qt::Horizontal) cw->setMinimumWidth (widest); else cw->setMinimumHeight (widest);
      l->addWidget (cw, 0);
    }
    if (style == GTK_BUTTONBOX_START || style == GTK_BUTTONBOX_CENTER || style == GTK_BUTTONBOX_SPREAD || all.isEmpty ()) stretch ();
    return;
  }
  bool any_expand = d->homogeneous;
  for (GtkWidget *c : start + end) if (child_wants_space (c, d->orientation)) any_expand = true;
  bool first = true;
  auto add = [&] (GtkWidget *c) {
    QWidget *cw = gtkqt_qw (c);
    if (!cw) return;
    if (!first && d->spacing) l->addSpacing (d->spacing);
    first = false;
    if (c->priv->pack_padding) l->addSpacing (c->priv->pack_padding);
    int stretch = d->homogeneous ? 1 : gtkqt_child_stretch (c, d->orientation, c->priv->pack_expand);
    l->addWidget (cw, stretch, gtkqt_child_alignment (c, d->orientation, c->priv->pack_fill));
    if (c->priv->pack_padding) l->addSpacing (c->priv->pack_padding);
  };
  for (GtkWidget *c : start) add (c);
  if (d->center) {
    /* GTK keeps the centre widget centred in the box: equal room either side */
    if (QWidget *cw = gtkqt_qw (d->center)) {
      l->addStretch (1);
      l->addWidget (cw, 0, gtkqt_child_alignment (d->center, d->orientation, TRUE));
      l->addStretch (1);
    }
    for (GtkWidget *c : end) add (c);
    return;
  }
  if (!any_expand) box_filler (l);
  for (GtkWidget *c : end) add (c);
  if (d->button_box_style == GTK_BUTTONBOX_END && !any_expand) {
    /* move the stretch to the front */
    QLayoutItem *s = l->takeAt (l->count () - 1 - end.size ());
    if (s) l->insertItem (0, s);
  }
}

void gtkqt_box_relayout (GtkWidget *w)
{
  if (GTK_IS_BOX (w)) box_rebuild (w);
}

static void box_place (GtkContainer *c, GtkWidget *child)
{
  QWidget *cw = gtkqt_qw (child);
  QWidget *content = gtkqt_content (GTK_WIDGET (c));
  if (cw && content) cw->setParent (content);
  box_rebuild (GTK_WIDGET (c));
}

static void box_unplace (GtkContainer *c, GtkWidget *child)
{
  if (QWidget *cw = gtkqt_qw (child)) {
    if (QBoxLayout *l = box_layout (GTK_WIDGET (c))) l->removeWidget (cw);
    cw->hide ();
    cw->setParent (nullptr);
  }
}

static void box_remove (GtkContainer *c, GtkWidget *child)
{
  if (box_data (GTK_WIDGET (c))->center == child) box_data (GTK_WIDGET (c))->center = nullptr;
  gtkqt_container_release (c, child);
  if (!GTK_WIDGET (c)->priv->destroyed) box_rebuild (GTK_WIDGET (c));
}

static void box_add (GtkContainer *c, GtkWidget *child)
{
  /* gtk_container_add on a box: pack_start (expand, fill=TRUE) where expand
   * is GTK 2's TRUE; GTK 3 keeps that "old default" only for GtkVBox /
   * GtkHBox, a plain GtkBox does not expand its children */
  child->priv->pack_expand = gtkqt_api < 3 || (gtkqt_api == 3 && (GTK_IS_VBOX (c) || GTK_IS_HBOX (c)));
  child->priv->pack_fill = TRUE;
  child->priv->pack_padding = 0;
  child->priv->pack_type = GTK_PACK_START;
  gtkqt_container_adopt (c, child);
}

G_DEFINE_TYPE (GtkBox, gtk_box, GTK_TYPE_CONTAINER)
G_DEFINE_TYPE (GtkHBox, gtk_hbox, GTK_TYPE_BOX)
G_DEFINE_TYPE (GtkVBox, gtk_vbox, GTK_TYPE_BOX)
G_DEFINE_TYPE (GtkButtonBox, gtk_button_box, GTK_TYPE_BOX)

static void gtk_box_init (GtkBox *b) { gtk_widget_set_has_window (GTK_WIDGET (b), FALSE); }
static void gtk_box_class_init (GtkBoxClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), box_create);
  GTK_CONTAINER_CLASS (klass)->add = box_add;
  GTK_CONTAINER_CLASS (klass)->remove = box_remove;
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), box_place, box_unplace);
  gtkqt_prop (klass, g_param_spec_enum ("orientation", nullptr, nullptr, gtk_orientation_get_type (), GTK_ORIENTATION_HORIZONTAL, RW),
              [] (GObject *o, const GValue *v) { gtk_orientable_set_orientation ((GtkOrientable *) o, (GtkOrientation) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_orientable_get_orientation ((GtkOrientable *) o)); });
  gtkqt_prop (klass, g_param_spec_int ("spacing", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_box_set_spacing (GTK_BOX (o), g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, gtk_box_get_spacing (GTK_BOX (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("homogeneous", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_box_set_homogeneous (GTK_BOX (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_box_get_homogeneous (GTK_BOX (o))); });
}
static void gtk_hbox_init (GtkHBox *) {}
static void gtk_hbox_class_init (GtkHBoxClass *) {}
static void gtk_vbox_init (GtkVBox *) {}
static void gtk_vbox_class_init (GtkVBoxClass *) {}
static void gtk_button_box_init (GtkButtonBox *b) { box_data (GTK_WIDGET (b))->button_box_style = GTK_BUTTONBOX_END; }
static void gtk_button_box_class_init (GtkButtonBoxClass *) {}

extern "C" {

GtkWidget *gtk_box_new (GtkOrientation orientation, gint spacing)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_BOX, nullptr);
  gtk_orientable_set_orientation ((GtkOrientable *) w, orientation);
  gtk_box_set_spacing (GTK_BOX (w), spacing);
  return w;
}

GtkWidget *gtk_hbox_new (gboolean homogeneous, gint spacing)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_HBOX, nullptr);
  gtk_box_set_homogeneous (GTK_BOX (w), homogeneous);
  gtk_box_set_spacing (GTK_BOX (w), spacing);
  return w;
}

GtkWidget *gtk_vbox_new (gboolean homogeneous, gint spacing)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_VBOX, nullptr);
  gtk_box_set_homogeneous (GTK_BOX (w), homogeneous);
  gtk_box_set_spacing (GTK_BOX (w), spacing);
  return w;
}

static void box_pack (GtkBox *box, GtkWidget *child, gboolean expand, gboolean fill, guint padding, GtkPackType type)
{
  g_return_if_fail (GTK_IS_BOX (box));
  g_return_if_fail (GTK_IS_WIDGET (child));
  if (child->parent) {
    g_warning ("gtk_box_pack: widget already has a parent");
    return;
  }
  child->priv->pack_expand = expand;
  child->priv->pack_fill = fill;
  child->priv->pack_padding = padding;
  child->priv->pack_type = type;
  gtkqt_container_adopt (GTK_CONTAINER (box), child);
}

void gtk_box_pack_start (GtkBox *box, GtkWidget *child, gboolean expand, gboolean fill, guint padding)
{ box_pack (box, child, expand, fill, padding, GTK_PACK_START); }
void gtk_box_pack_end (GtkBox *box, GtkWidget *child, gboolean expand, gboolean fill, guint padding)
{ box_pack (box, child, expand, fill, padding, GTK_PACK_END); }
void gtk_box_pack_start_defaults (GtkBox *box, GtkWidget *widget) { gtk_box_pack_start (box, widget, TRUE, TRUE, 0); }
void gtk_box_pack_end_defaults (GtkBox *box, GtkWidget *widget) { gtk_box_pack_end (box, widget, TRUE, TRUE, 0); }
void gtk_box_append (GtkBox *box, GtkWidget *child) { box_pack (box, child, FALSE, TRUE, 0, GTK_PACK_START); }

void gtk_box_prepend (GtkBox *box, GtkWidget *child)
{
  box_pack (box, child, FALSE, TRUE, 0, GTK_PACK_START);
  gtk_box_reorder_child (box, child, 0);
}

void gtk_box_remove (GtkBox *box, GtkWidget *child) { gtk_container_remove (GTK_CONTAINER (box), child); }

void gtk_box_insert_child_after (GtkBox *box, GtkWidget *child, GtkWidget *sibling)
{
  if (!child->parent) box_pack (box, child, FALSE, TRUE, 0, GTK_PACK_START);
  int pos = sibling ? g_list_index (GTK_WIDGET (box)->priv->children, sibling) + 1 : 0;
  gtk_box_reorder_child (box, child, pos);
}

void gtk_box_reorder_child (GtkBox *box, GtkWidget *child, gint position)
{
  GtkWidgetPrivate *p = GTK_WIDGET (box)->priv;
  if (!g_list_find (p->children, child)) return;
  p->children = g_list_remove (p->children, child);
  p->children = g_list_insert (p->children, child, position);
  box_rebuild (GTK_WIDGET (box));
  gtkqt_sync_public_children (GTK_WIDGET (box));
}

void gtk_box_set_center_widget (GtkBox *box, GtkWidget *widget)
{
  BoxData *d = box_data (GTK_WIDGET (box));
  if (d->center == widget) return;
  if (d->center) gtk_container_remove (GTK_CONTAINER (box), d->center);
  d->center = widget;
  if (!widget) { box_rebuild (GTK_WIDGET (box)); return; }
  widget->priv->pack_expand = FALSE;
  widget->priv->pack_fill = TRUE;
  widget->priv->pack_padding = 0;
  widget->priv->pack_type = GTK_PACK_START;
  gtkqt_container_adopt (GTK_CONTAINER (box), widget);
}
GtkWidget *gtk_box_get_center_widget (GtkBox *box) { return box_data (GTK_WIDGET (box))->center; }

void gtk_box_set_homogeneous (GtkBox *box, gboolean homogeneous)
{
  box_data (GTK_WIDGET (box))->homogeneous = homogeneous;
  box_rebuild (GTK_WIDGET (box));
  box->homogeneous = homogeneous != FALSE;
}

gboolean gtk_box_get_homogeneous (GtkBox *box) { return box_data (GTK_WIDGET (box))->homogeneous; }

void gtk_box_set_spacing (GtkBox *box, gint spacing)
{
  box_data (GTK_WIDGET (box))->spacing = spacing;
  box_rebuild (GTK_WIDGET (box));
  box->spacing = (gint16) spacing;
}

gint gtk_box_get_spacing (GtkBox *box) { return box_data (GTK_WIDGET (box))->spacing; }

void gtk_box_set_child_packing (GtkBox *box, GtkWidget *child, gboolean expand, gboolean fill, guint padding, GtkPackType pack_type)
{
  child->priv->pack_expand = expand;
  child->priv->pack_fill = fill;
  child->priv->pack_padding = padding;
  child->priv->pack_type = pack_type;
  box_rebuild (GTK_WIDGET (box));
  gtkqt_sync_public_children (GTK_WIDGET (box));
}

void gtk_box_query_child_packing (GtkBox *, GtkWidget *child, gboolean *expand, gboolean *fill, guint *padding, GtkPackType *pack_type)
{
  if (expand) *expand = child->priv->pack_expand;
  if (fill) *fill = child->priv->pack_fill;
  if (padding) *padding = child->priv->pack_padding;
  if (pack_type) *pack_type = child->priv->pack_type;
}

void gtk_orientable_set_orientation (GtkOrientable *orientable, GtkOrientation orientation)
{
  auto *w = (GtkWidget *) orientable;
  Qt::Orientation o = orientation == GTK_ORIENTATION_HORIZONTAL ? Qt::Horizontal : Qt::Vertical;
  if (GTK_IS_BOX (w)) {
    box_data (w)->orientation = o;
    if (QBoxLayout *l = box_layout (w))
      l->setDirection (o == Qt::Horizontal ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
    box_rebuild (w);
  } else if (auto *s = qobject_cast<QSplitter *> (gtkqt_obj (w))) {
    s->setOrientation (o);
  } else if (auto *sl = gtkqt_inner<QAbstractSlider> (w)) {
    sl->setOrientation (o);
  } else if (auto *f = qobject_cast<QFrame *> (gtkqt_obj (w))) {
    f->setFrameShape (o == Qt::Horizontal ? QFrame::HLine : QFrame::VLine);
  } else if (auto *pb = qobject_cast<QProgressBar *> (gtkqt_obj (w))) {
    pb->setOrientation (o);
  }
  g_object_set_data (G_OBJECT (w), "gtkqt-orientation", GINT_TO_POINTER (orientation));
}

GtkOrientation gtk_orientable_get_orientation (GtkOrientable *orientable)
{
  auto *w = (GtkWidget *) orientable;
  if (GTK_IS_BOX (w)) return box_data (w)->orientation == Qt::Horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL;
  return (GtkOrientation) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (w), "gtkqt-orientation"));
}

GtkWidget *gtk_button_box_new (GtkOrientation orientation)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_BUTTON_BOX, nullptr);
  gtk_orientable_set_orientation ((GtkOrientable *) w, orientation);
  gtk_box_set_spacing (GTK_BOX (w), 6);
  return w;
}

GtkWidget *gtk_hbutton_box_new (void) { return gtk_button_box_new (GTK_ORIENTATION_HORIZONTAL); }
GtkWidget *gtk_vbutton_box_new (void) { return gtk_button_box_new (GTK_ORIENTATION_VERTICAL); }

void gtk_button_box_set_layout (GtkButtonBox *widget, GtkButtonBoxStyle layout_style)
{
  box_data (GTK_WIDGET (widget))->button_box_style = layout_style;
  box_data (GTK_WIDGET (widget))->homogeneous = layout_style == GTK_BUTTONBOX_EXPAND || layout_style == GTK_BUTTONBOX_SPREAD;
  box_rebuild (GTK_WIDGET (widget));
}

} /* extern "C" */

/* ======================================================================
 * GtkGrid / GtkTable
 * ====================================================================== */
static QObject *grid_create (GtkWidget *)
{
  auto *qw = new QWidget;
  auto *l = new QGridLayout (qw);
  l->setContentsMargins (0, 0, 0, 0);
  l->setSpacing (0);
  return qw;
}

static QGridLayout *grid_layout (GtkWidget *w)
{
  QWidget *qw = gtkqt_qw (w);
  return qw ? qobject_cast<QGridLayout *> (qw->layout ()) : nullptr;
}

/* GtkGrid gives spare room only to lines with an expanding child; with
 * none, it stays at the end (a stretch line past the last one) */
void gtkqt_grid_update_stretch (GtkWidget *grid)
{
  QGridLayout *l = grid_layout (grid);
  if (!l || GTK_IS_TABLE (grid)) return;
  int cols = 0, rows = 0;
  QSet<int> hx, vx;
  /* as GTK: children in one line mark it expanding; a spanning child only
   * when none of the lines it spans expands already (GIMP's statusbar,
   * under three columns, leaves the extra width to the canvas column) */
  for (int pass = 0; pass < 2; pass++)
    for (GList *k = grid->priv->children; k; k = k->next) {
      auto *ch = (GtkWidget *) k->data;
      GtkWidgetPrivate *p = ch->priv;
      cols = qMax (cols, p->grid_left + p->grid_width);
      rows = qMax (rows, p->grid_top + p->grid_height);
      if (!gtk_widget_get_visible (ch)) continue;
      auto mark = [pass] (QSet<int> &set, int first, int n) {
        if ((n == 1) != (pass == 0)) return;
        for (int i = 0; i < n; i++) if (set.contains (first + i)) return;
        for (int i = 0; i < n; i++) set << first + i;
      };
      if (gtk_widget_compute_expand (ch, GTK_ORIENTATION_HORIZONTAL)) mark (hx, p->grid_left, p->grid_width);
      if (gtk_widget_compute_expand (ch, GTK_ORIENTATION_VERTICAL)) mark (vx, p->grid_top, p->grid_height);
    }
  for (int i = 0; i < qMax (cols + 1, l->columnCount ()); i++)
    l->setColumnStretch (i, i == cols ? (hx.isEmpty () ? 1 : 0) : (hx.contains (i) ? 1 : 0));
  for (int i = 0; i < qMax (rows + 1, l->rowCount ()); i++)
    l->setRowStretch (i, i == rows ? (vx.isEmpty () ? 1 : 0) : (vx.contains (i) ? 1 : 0));
}

static void grid_place (GtkContainer *c, GtkWidget *child)
{
  QGridLayout *l = grid_layout (GTK_WIDGET (c));
  QWidget *cw = gtkqt_qw (child);
  if (!l || !cw) return;
  GtkWidgetPrivate *p = child->priv;
  Qt::Alignment a = gtkqt_child_alignment (child, Qt::Horizontal, TRUE);
  if (GTK_IS_TABLE (c)) {
    if (!(p->xopts & GTK_FILL) && !(a & Qt::AlignHorizontal_Mask)) a |= Qt::AlignHCenter;
    if (!(p->yopts & GTK_FILL) && !(a & Qt::AlignVertical_Mask)) a |= Qt::AlignVCenter;
    if (p->xopts & GTK_EXPAND) for (int i = 0; i < p->grid_width; i++) l->setColumnStretch (p->grid_left + i, 1);
    if (p->yopts & GTK_EXPAND) for (int i = 0; i < p->grid_height; i++) l->setRowStretch (p->grid_top + i, 1);
  }
  /* GTK's fill: the child takes the whole cell, also a widget Qt keeps at
   * its own height (buttons spanning two rows) */
  QSizePolicy sp = cw->sizePolicy ();
  if (!(a & Qt::AlignVertical_Mask) && sp.verticalPolicy () == QSizePolicy::Fixed) sp.setVerticalPolicy (QSizePolicy::Preferred);
  if (!(a & Qt::AlignHorizontal_Mask) && sp.horizontalPolicy () == QSizePolicy::Fixed) sp.setHorizontalPolicy (QSizePolicy::Preferred);
  if (sp != cw->sizePolicy ()) cw->setSizePolicy (sp);
  l->addWidget (cw, p->grid_top, p->grid_left, p->grid_height, p->grid_width, a);
  gtkqt_grid_update_stretch (GTK_WIDGET (c));
}

static void grid_unplace (GtkContainer *c, GtkWidget *child)
{
  if (QWidget *cw = gtkqt_qw (child)) {
    if (QGridLayout *l = grid_layout (GTK_WIDGET (c))) l->removeWidget (cw);
    cw->hide ();
    cw->setParent (nullptr);
  }
}

static void grid_add (GtkContainer *c, GtkWidget *child)
{
  /* plain gtk_container_add on a grid: next free column on row 0 */
  int col = 0;
  for (GList *l = GTK_WIDGET (c)->priv->children; l; l = l->next) {
    auto *o = (GtkWidget *) l->data;
    if (o->priv->grid_top == 0) col = qMax (col, o->priv->grid_left + o->priv->grid_width);
  }
  child->priv->grid_left = col;
  child->priv->grid_top = 0;
  child->priv->grid_width = child->priv->grid_height = 1;
  gtkqt_container_adopt (c, child);
}

G_DEFINE_TYPE (GtkGrid, gtk_grid, GTK_TYPE_CONTAINER)
G_DEFINE_TYPE (GtkTable, gtk_table, GTK_TYPE_CONTAINER)
static void gtk_grid_init (GtkGrid *g) { gtk_widget_set_has_window (GTK_WIDGET (g), FALSE); }
static void gtk_grid_class_init (GtkGridClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), grid_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), grid_place, grid_unplace);
  GTK_CONTAINER_CLASS (klass)->add = grid_add;
  gtkqt_prop (klass, g_param_spec_uint ("row-spacing", nullptr, nullptr, 0, 32767, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_grid_set_row_spacing (GTK_GRID (o), g_value_get_uint (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_uint ("column-spacing", nullptr, nullptr, 0, 32767, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_grid_set_column_spacing (GTK_GRID (o), g_value_get_uint (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("row-homogeneous", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_grid_set_row_homogeneous (GTK_GRID (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("column-homogeneous", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_grid_set_column_homogeneous (GTK_GRID (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("orientation", nullptr, nullptr, gtk_orientation_get_type (), GTK_ORIENTATION_HORIZONTAL, RW),
              [] (GObject *, const GValue *) {}, nullptr);
}
static void gtk_table_init (GtkTable *t) { gtk_widget_set_has_window (GTK_WIDGET (t), FALSE); }
static void gtk_table_class_init (GtkTableClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), grid_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), grid_place, grid_unplace);
  GTK_CONTAINER_CLASS (klass)->add = grid_add;
  gtkqt_prop (klass, g_param_spec_uint ("n-rows", nullptr, nullptr, 0, 65535, 1, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_uint ("n-columns", nullptr, nullptr, 0, 65535, 1, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_uint ("row-spacing", nullptr, nullptr, 0, 65535, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_table_set_row_spacings (GTK_TABLE (o), g_value_get_uint (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_uint ("column-spacing", nullptr, nullptr, 0, 65535, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_table_set_col_spacings (GTK_TABLE (o), g_value_get_uint (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("homogeneous", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_table_set_homogeneous (GTK_TABLE (o), g_value_get_boolean (v)); }, nullptr);
}

extern "C" {

GtkWidget *gtk_grid_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_GRID, nullptr); }

void gtk_grid_attach (GtkGrid *grid, GtkWidget *child, gint left, gint top, gint width, gint height)
{
  g_return_if_fail (GTK_IS_GRID (grid));
  if (child->parent) return;
  child->priv->grid_left = left;
  child->priv->grid_top = top;
  child->priv->grid_width = qMax (1, width);
  child->priv->grid_height = qMax (1, height);
  gtkqt_container_adopt (GTK_CONTAINER (grid), child);
}

void gtk_grid_attach_next_to (GtkGrid *grid, GtkWidget *child, GtkWidget *sibling, GtkPositionType side, gint width, gint height)
{
  int left = 0, top = 0;
  if (sibling) {
    GtkWidgetPrivate *s = sibling->priv;
    switch (side) {
    case GTK_POS_LEFT: left = s->grid_left - width; top = s->grid_top; break;
    case GTK_POS_RIGHT: left = s->grid_left + s->grid_width; top = s->grid_top; break;
    case GTK_POS_TOP: left = s->grid_left; top = s->grid_top - height; break;
    case GTK_POS_BOTTOM: left = s->grid_left; top = s->grid_top + s->grid_height; break;
    }
  } else {
    for (GList *l = GTK_WIDGET (grid)->priv->children; l; l = l->next) {
      auto *o = (GtkWidget *) l->data;
      if (side == GTK_POS_RIGHT) left = qMax (left, o->priv->grid_left + o->priv->grid_width);
      if (side == GTK_POS_BOTTOM) top = qMax (top, o->priv->grid_top + o->priv->grid_height);
    }
  }
  gtk_grid_attach (grid, child, qMax (0, left), qMax (0, top), width, height);
}

void gtk_grid_remove (GtkGrid *grid, GtkWidget *child) { gtk_container_remove (GTK_CONTAINER (grid), child); }

GtkWidget *gtk_grid_get_child_at (GtkGrid *grid, gint left, gint top)
{
  for (GList *l = GTK_WIDGET (grid)->priv->children; l; l = l->next) {
    auto *c = (GtkWidget *) l->data;
    GtkWidgetPrivate *p = c->priv;
    if (left >= p->grid_left && left < p->grid_left + p->grid_width && top >= p->grid_top && top < p->grid_top + p->grid_height)
      return c;
  }
  return nullptr;
}

void gtk_grid_set_row_spacing (GtkGrid *grid, guint spacing) { if (auto *l = grid_layout (GTK_WIDGET (grid))) l->setVerticalSpacing (spacing); }
void gtk_grid_set_column_spacing (GtkGrid *grid, guint spacing) { if (auto *l = grid_layout (GTK_WIDGET (grid))) l->setHorizontalSpacing (spacing); }

void gtk_grid_set_row_homogeneous (GtkGrid *grid, gboolean homogeneous)
{
  if (auto *l = grid_layout (GTK_WIDGET (grid)))
    for (int r = 0; r < qMax (1, l->rowCount ()); r++) l->setRowStretch (r, homogeneous ? 1 : 0);
}

void gtk_grid_set_column_homogeneous (GtkGrid *grid, gboolean homogeneous)
{
  g_object_set_data (G_OBJECT (grid), "gtkqt-col-homog", GINT_TO_POINTER (homogeneous));
  if (auto *l = grid_layout (GTK_WIDGET (grid)))
    for (int c = 0; c < qMax (1, l->columnCount ()); c++) l->setColumnStretch (c, homogeneous ? 1 : 0);
}

static void grid_shift (GtkGrid *grid, bool rows, gint position)
{
  QList<GtkWidget *> kids;
  for (GList *l = GTK_WIDGET (grid)->priv->children; l; l = l->next) kids << (GtkWidget *) l->data;
  for (GtkWidget *c : kids) {
    int &v = rows ? c->priv->grid_top : c->priv->grid_left;
    if (v >= position) v++;
    grid_unplace (GTK_CONTAINER (grid), c);
    grid_place (GTK_CONTAINER (grid), c);
    gtkqt_sync_visible (c);
  }
}

void gtk_grid_insert_row (GtkGrid *grid, gint position) { grid_shift (grid, true, position); }
void gtk_grid_insert_column (GtkGrid *grid, gint position) { grid_shift (grid, false, position); }

GtkWidget *gtk_table_new (guint rows, guint columns, gboolean homogeneous)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_TABLE, nullptr);
  gtk_table_resize (GTK_TABLE (w), rows, columns);
  gtk_table_set_homogeneous (GTK_TABLE (w), homogeneous);
  return w;
}

/* the grid grows with its children; the size is what programs read back */
void gtk_table_resize (GtkTable *table, guint rows, guint columns)
{
  table->nrows = qMax (1u, rows);
  table->ncols = qMax (1u, columns);
}

void gtk_table_attach (GtkTable *table, GtkWidget *child, guint left_attach, guint right_attach,
                       guint top_attach, guint bottom_attach, GtkAttachOptions xoptions,
                       GtkAttachOptions yoptions, guint, guint)
{
  g_return_if_fail (GTK_IS_TABLE (table));
  if (child->parent) return;
  GtkWidgetPrivate *p = child->priv;
  p->grid_left = left_attach;
  p->grid_top = top_attach;
  p->grid_width = qMax (1, (int) right_attach - (int) left_attach);
  p->grid_height = qMax (1, (int) bottom_attach - (int) top_attach);
  p->xopts = xoptions;
  p->yopts = yoptions;
  table->nrows = qMax ((guint) table->nrows, bottom_attach);
  table->ncols = qMax ((guint) table->ncols, right_attach);
  gtkqt_container_adopt (GTK_CONTAINER (table), child);
}

void gtk_table_attach_defaults (GtkTable *table, GtkWidget *widget, guint left_attach, guint right_attach,
                                guint top_attach, guint bottom_attach)
{
  gtk_table_attach (table, widget, left_attach, right_attach, top_attach, bottom_attach,
                    (GtkAttachOptions) (GTK_EXPAND | GTK_FILL), (GtkAttachOptions) (GTK_EXPAND | GTK_FILL), 0, 0);
}

void gtk_table_set_row_spacings (GtkTable *table, guint spacing)
{
  table->row_spacing = spacing;
  if (auto *l = grid_layout (GTK_WIDGET (table))) l->setVerticalSpacing (spacing);
}
void gtk_table_set_col_spacings (GtkTable *table, guint spacing)
{
  table->column_spacing = spacing;
  if (auto *l = grid_layout (GTK_WIDGET (table))) l->setHorizontalSpacing (spacing);
}
void gtk_table_set_row_spacing (GtkTable *table, guint, guint spacing) { gtk_table_set_row_spacings (table, spacing); }
void gtk_table_set_col_spacing (GtkTable *table, guint, guint spacing) { gtk_table_set_col_spacings (table, spacing); }

void gtk_table_set_homogeneous (GtkTable *table, gboolean homogeneous)
{
  table->homogeneous = homogeneous;
  if (auto *l = grid_layout (GTK_WIDGET (table))) {
    for (int r = 0; r < 64; r++) l->setRowStretch (r, homogeneous ? 1 : 0);
    for (int c = 0; c < 64; c++) l->setColumnStretch (c, homogeneous ? 1 : 0);
  }
}

} /* extern "C" */

/* ======================================================================
 * GtkFixed
 * ====================================================================== */
class GtkQtFixedWidget : public QWidget {
public:
  QSize sizeHint () const override
  {
    QRect r;
    for (QObject *o : children ())
      if (auto *w = qobject_cast<QWidget *> (o))
        if (!w->isHidden ()) r |= QRect (w->pos (), w->sizeHint ());
    return QSize (r.right () + 1, r.bottom () + 1).expandedTo (QSize (1, 1));
  }
  QSize minimumSizeHint () const override { return sizeHint (); }
};

static QObject *fixed_create (GtkWidget *) { return new GtkQtFixedWidget; }

static void fixed_place (GtkContainer *c, GtkWidget *child)
{
  QWidget *pw = gtkqt_qw (GTK_WIDGET (c)), *cw = gtkqt_qw (child);
  if (!pw || !cw) return;
  cw->setParent (pw);
  cw->move (child->priv->grid_left, child->priv->grid_top);
  cw->resize (cw->sizeHint ().expandedTo (cw->minimumSize ()));
  pw->updateGeometry ();
}

G_DEFINE_TYPE (GtkFixed, gtk_fixed, GTK_TYPE_CONTAINER)
static void gtk_fixed_init (GtkFixed *f) { gtk_widget_set_has_window (GTK_WIDGET (f), FALSE); }
static void gtk_fixed_class_init (GtkFixedClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), fixed_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), fixed_place, gtkqt_bin_unplace_simple);
}

extern "C" {
GtkWidget *gtk_fixed_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_FIXED, nullptr); }

void gtk_fixed_put (GtkFixed *fixed, GtkWidget *widget, gint x, gint y)
{
  widget->priv->grid_left = x;
  widget->priv->grid_top = y;
  gtkqt_container_adopt (GTK_CONTAINER (fixed), widget);
}

void gtk_fixed_move (GtkFixed *fixed, GtkWidget *widget, gint x, gint y)
{
  widget->priv->grid_left = x;
  widget->priv->grid_top = y;
  if (QWidget *cw = gtkqt_qw (widget)) cw->move (x, y);
  if (QWidget *pw = gtkqt_qw (GTK_WIDGET (fixed))) pw->updateGeometry ();
}

void gtk_fixed_remove (GtkFixed *fixed, GtkWidget *widget) { gtk_container_remove (GTK_CONTAINER (fixed), widget); }
}

/* ======================================================================
 * GtkFrame, GtkAlignment, GtkEventBox, GtkViewport
 * ====================================================================== */
/* GTK_SHADOW_NONE draws no frame at all (Qt styles may still box a flat
 * group box); a bold title label (<b>...</b>) keeps its weight */
class GtkQtFrame : public QGroupBox {
public:
  bool bold_title = false;
  /* a frame without a shadow has no padding in GTK: only the title's room
   * (QGroupBox puts the style's margins back on every change) */
  /* GTK 3's theme can take the border away ("border { border: 0 }", as
   * GIMP's does): then it is a frame without a shadow */
  bool borderless () const
  {
    if (isFlat ()) return true;
    auto *gw = (GtkWidget *) property ("_gtkqt_widget").value<void *> ();
    if (!gw) return false;
    /* GTK 2: a subclass with its own expose handler draws itself (GIMP
     * 2.10's GimpFrame chains past GtkFrame, so it has no shadow) */
    if (gtkqt_api < 3) {
      auto *fk = (GtkWidgetClass *) g_type_class_peek (GTK_TYPE_FRAME);
      return fk && G_OBJECT_TYPE (gw) != GTK_TYPE_FRAME && GTK_WIDGET_GET_CLASS (gw)->expose_event != fk->expose_event;
    }
    const GtkQtCssBox &b = border_cache.get (gw, { "border" });
    return b.set && !b.border[0] && !b.border[1] && !b.border[2] && !b.border[3] && !b.padding[0] && !b.padding[1] && !b.padding[2] && !b.padding[3];
  }
  void flat_margins ()
  {
    if (!borderless ()) return;
    QMargins m = contentsMargins ();
    if (m.left () || m.right () || m.bottom ()) setContentsMargins (0, m.top (), 0, 0);
    if (layout () && layout ()->contentsMargins () != QMargins ()) layout ()->setContentsMargins (QMargins ());
  }
  bool event (QEvent *e) override
  {
    bool r = QGroupBox::event (e);
    switch (e->type ()) {
    case QEvent::StyleChange: case QEvent::FontChange: case QEvent::Polish: case QEvent::Show: case QEvent::LayoutRequest:
      flat_margins ();
      break;
    default:
      if (e->type () == (QEvent::Type) GTKQT_EVENT_SIZES_CHANGED) flat_margins ();
      break;
    }
    return r;
  }
  mutable GtkQtCssBoxCache border_cache;
  void paintEvent (QPaintEvent *) override
  {
    QStylePainter p (this);
    QStyleOptionGroupBox opt;
    initStyleOption (&opt);
    if (borderless ()) opt.subControls &= ~QStyle::SC_GroupBoxFrame;
    if (bold_title) { QFont f = font (); f.setBold (true); p.setFont (f); opt.fontMetrics = QFontMetrics (f); }
    p.drawComplexControl (QStyle::CC_GroupBox, opt);
  }
  /* a bold title is wider than Qt measures it */
  int bold_extra () const
  {
    if (!bold_title || title ().isEmpty ()) return 0;
    QFont f = font ();
    f.setBold (true);
    return qMax (0, QFontMetrics (f).horizontalAdvance (title ()) - fontMetrics ().horizontalAdvance (title ()));
  }
  QSize minimumSizeHint () const override
  {
    QSize s = QGroupBox::minimumSizeHint ();
    s.rwidth () += bold_extra ();
    /* (Qt's layouts grow a size hint to the minimum size hint) */
    auto *gw = (GtkWidget *) property ("_gtkqt_widget").value<void *> ();
    if (gw && gtkqt_program_requests_size (gw) && minimumHeight () > 0) s.setHeight (minimumHeight ());
    return s;
  }
  QSize sizeHint () const override
  {
    QSize s = QGroupBox::sizeHint ();
    s.rwidth () += bold_extra ();
    /* GTK 2: a program class's requisition (GimpFrame's: its title row,
     * label-spacing and a visible child) is the size it gets, not only its
     * least (Qt's group box adds its title margin) */
    auto *gw = (GtkWidget *) property ("_gtkqt_widget").value<void *> ();
    if (gw && gtkqt_program_requests_size (gw) && minimumHeight () > 0) s.setHeight (minimumHeight ());
    return s;
  }
};

static QObject *frame_create (GtkWidget *)
{
  auto *g = new GtkQtFrame;
  auto *l = new QVBoxLayout (g);
  l->setContentsMargins (6, 6, 6, 6);
  return g;
}

G_DEFINE_TYPE (GtkFrame, gtk_frame, GTK_TYPE_BIN)

/* A label widget that is not a GtkLabel (a check button, typically) is a
 * child of the frame shown as its first row; a GtkLabel becomes the title. */
static void frame_place (GtkContainer *c, GtkWidget *child)
{
  if (g_object_get_data (G_OBJECT (c), "gtkqt-frame-label") == child) {
    auto *g = gtkqt_q<QGroupBox> (GTK_WIDGET (c));
    QWidget *cw = gtkqt_qw (child);
    if (g && cw) static_cast<QBoxLayout *> (g->layout ())->insertWidget (0, cw);
    return;
  }
  auto place = (GtkQtPlaceFunc) GTK_CONTAINER_CLASS (gtk_frame_parent_class)->gtkqt_place;
  if (place) place (c, child);
}
static void frame_unplace (GtkContainer *c, GtkWidget *child)
{
  if (g_object_get_data (G_OBJECT (c), "gtkqt-frame-label") == child) {
    g_object_set_data (G_OBJECT (c), "gtkqt-frame-label", nullptr);
    if (QWidget *cw = gtkqt_qw (child)) { cw->hide (); cw->setParent (nullptr); }
    return;
  }
  auto unplace = (GtkQtPlaceFunc) GTK_CONTAINER_CLASS (gtk_frame_parent_class)->gtkqt_unplace;
  if (unplace) unplace (c, child);
}

static void gtk_frame_init (GtkFrame *f) { gtk_widget_set_has_window (GTK_WIDGET (f), FALSE); }
static void gtk_frame_class_init (GtkFrameClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), frame_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), frame_place, frame_unplace);
  gtkqt_prop (klass, g_param_spec_string ("label", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_frame_set_label (GTK_FRAME (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_frame_get_label (GTK_FRAME (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("shadow-type", nullptr, nullptr, gtk_shadow_type_get_type (), GTK_SHADOW_ETCHED_IN, RW),
              [] (GObject *o, const GValue *v) { gtk_frame_set_shadow_type (GTK_FRAME (o), (GtkShadowType) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_frame_get_shadow_type (GTK_FRAME (o))); });
  gtkqt_prop (klass, g_param_spec_float ("label-xalign", nullptr, nullptr, 0, 1, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_frame_set_label_align (GTK_FRAME (o), g_value_get_float (v), 0.5); },
              [] (GObject *o, GValue *v) { gfloat x; gtk_frame_get_label_align (GTK_FRAME (o), &x, nullptr); g_value_set_float (v, x); });
  gtkqt_prop (klass, g_param_spec_float ("label-yalign", nullptr, nullptr, 0, 1, 0.5, RW),
              [] (GObject *, const GValue *) {},
              [] (GObject *o, GValue *v) { gfloat y; gtk_frame_get_label_align (GTK_FRAME (o), nullptr, &y); g_value_set_float (v, y); });
  gtkqt_prop (klass, g_param_spec_object ("label-widget", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_frame_set_label_widget (GTK_FRAME (o), (GtkWidget *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_frame_get_label_widget (GTK_FRAME (o))); });
}

static QObject *alignment_create (GtkWidget *)
{
  auto *qw = new QWidget;
  auto *l = new QGridLayout (qw);
  l->setContentsMargins (0, 0, 0, 0);
  return qw;
}

struct AlignData { float xalign = 0.5f, yalign = 0.5f, xscale = 1, yscale = 1; };

static void alignment_place (GtkContainer *c, GtkWidget *child)
{
  QWidget *pw = gtkqt_qw (GTK_WIDGET (c)), *cw = gtkqt_qw (child);
  auto *d = static_cast<AlignData *> (g_object_get_data (G_OBJECT (c), "gtkqt-align"));
  if (!pw || !cw) return;
  Qt::Alignment a;
  if (d && d->xscale < 1) a |= d->xalign < 0.25 ? Qt::AlignLeft : d->xalign > 0.75 ? Qt::AlignRight : Qt::AlignHCenter;
  if (d && d->yscale < 1) a |= d->yalign < 0.25 ? Qt::AlignTop : d->yalign > 0.75 ? Qt::AlignBottom : Qt::AlignVCenter;
  static_cast<QGridLayout *> (pw->layout ())->addWidget (cw, 0, 0, a);
}

G_DEFINE_TYPE (GtkAlignment, gtk_alignment, GTK_TYPE_BIN)
static void gtk_alignment_init (GtkAlignment *a) { gtk_widget_set_has_window (GTK_WIDGET (a), FALSE); }
static void gtk_alignment_class_init (GtkAlignmentClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), alignment_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), alignment_place, gtkqt_bin_unplace_simple);
}

G_DEFINE_TYPE (GtkEventBox, gtk_event_box, GTK_TYPE_BIN)
static void gtk_event_box_init (GtkEventBox *b) { gtk_widget_set_has_window (GTK_WIDGET (b), TRUE); }
static void gtk_event_box_class_init (GtkEventBoxClass *klass)
{
  gtkqt_prop (klass, g_param_spec_boolean ("visible-window", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_event_box_set_visible_window (GTK_EVENT_BOX (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_event_box_get_visible_window (GTK_EVENT_BOX (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("above-child", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_event_box_set_above_child (GTK_EVENT_BOX (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_event_box_get_above_child (GTK_EVENT_BOX (o))); });
}

G_DEFINE_TYPE (GtkViewport, gtk_viewport, GTK_TYPE_BIN)
static void gtk_viewport_init (GtkViewport *v) { gtk_widget_set_has_window (GTK_WIDGET (v), TRUE); }
static void gtk_viewport_class_init (GtkViewportClass *) {}

extern "C" {

GtkWidget *gtk_frame_new (const gchar *label)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_FRAME, nullptr);
  gtk_frame_set_label (GTK_FRAME (w), label);
  return w;
}

static void frame_set_title (GtkFrame *frame, const gchar *label)
{
  if (auto *g = gtkqt_q<QGroupBox> (GTK_WIDGET (frame))) {
    g->setTitle (gtkqt_str (label));
    if (auto *f = dynamic_cast<GtkQtFrame *> (g)) f->flat_margins ();
  }
}

/* as in GTK, the text becomes a GtkLabel, the frame's label widget (which
 * shows as the title): programs ask for it, its size and its attributes
 * (GIMP 2.10's frames place their child below it and make it bold) */
void gtk_frame_set_label (GtkFrame *frame, const gchar *label)
{
  if (!label || !*label) { gtk_frame_set_label_widget (frame, nullptr); frame_set_title (frame, label); return; }
  if (auto *old = (GtkWidget *) g_object_get_data (G_OBJECT (frame), "gtkqt-frame-title"); old && GTK_IS_LABEL (old)) {
    gtk_label_set_text (GTK_LABEL (old), label);
    return;
  }
  GtkWidget *l = gtk_label_new (label);
  gtk_widget_show (l);
  gtk_frame_set_label_widget (frame, l);
}

const gchar *gtk_frame_get_label (GtkFrame *frame)
{
  auto *g = gtkqt_q<QGroupBox> (GTK_WIDGET (frame));
  return g && !g->title ().isEmpty () ? gtkqt_ret (GTK_WIDGET (frame), g->title ()) : nullptr;
}

/* the frame's title from its label widget: text, and bold when the
 * label's markup or attributes make all of it bold */
static bool attrs_bold (PangoAttrList *attrs)
{
  if (!attrs) return false;
  PangoAttrIterator *it = pango_attr_list_get_iterator (attrs);
  auto *w = (PangoAttrInt *) pango_attr_iterator_get (it, PANGO_ATTR_WEIGHT);
  bool bold = w && w->value >= PANGO_WEIGHT_SEMIBOLD;
  pango_attr_iterator_destroy (it);
  return bold;
}
static void frame_title_sync (GtkWidget *label, GParamSpec *pspec, GtkFrame *frame)
{
  if (pspec && strcmp (pspec->name, "label") && strcmp (pspec->name, "attributes") && strcmp (pspec->name, "use-markup")) return;
  if (g_object_get_data (G_OBJECT (frame), "gtkqt-frame-title") != label) return;
  frame_set_title (frame, gtk_label_get_text (GTK_LABEL (label)));
  auto *g = dynamic_cast<GtkQtFrame *> (gtkqt_q<QGroupBox> (GTK_WIDGET (frame)));
  if (!g) return;
  bool bold = attrs_bold (gtk_label_get_attributes (GTK_LABEL (label)));
  PangoAttrList *attrs = nullptr;
  if (!bold && gtk_label_get_use_markup (GTK_LABEL (label)) &&
      pango_parse_markup (gtk_label_get_label (GTK_LABEL (label)), -1, 0, &attrs, nullptr, nullptr, nullptr) && attrs)
    bold = attrs_bold (attrs);
  if (attrs) pango_attr_list_unref (attrs);
  g->bold_title = bold;
  g->update ();
}

static void frame_set_label_widget (GtkFrame *frame, GtkWidget *label_widget);
/* programs follow the label widget (GIMP 2.10's frames make it bold) */
void gtk_frame_set_label_widget (GtkFrame *frame, GtkWidget *label_widget)
{
  GtkWidget *before = gtk_frame_get_label_widget (frame);
  frame_set_label_widget (frame, label_widget);
  if (gtk_frame_get_label_widget (frame) != before) {
    g_object_notify (G_OBJECT (frame), "label-widget");
    g_object_notify (G_OBJECT (frame), "label");
  }
}
static void frame_set_label_widget (GtkFrame *frame, GtkWidget *label_widget)
{
  GObject *o = G_OBJECT (frame);
  if (auto *old = (GtkWidget *) g_object_get_data (o, "gtkqt-frame-label")) {
    if (old == label_widget) return;
    gtk_container_remove (GTK_CONTAINER (frame), old);
  }
  if (auto *old = (GtkWidget *) g_object_get_data (o, "gtkqt-frame-title")) {
    g_object_set_data (o, "gtkqt-frame-title", nullptr);
    g_object_unref (old);
  }
  frame_set_title (frame, nullptr);
  if (!label_widget) return;
  if (GTK_IS_LABEL (label_widget)) {
    g_object_set_data (o, "gtkqt-frame-title", g_object_ref_sink (label_widget));
    frame_title_sync (label_widget, nullptr, frame);
    /* the label stays the program's: later text or attributes show too */
    g_signal_connect_object (label_widget, "notify", G_CALLBACK (frame_title_sync), frame, (GConnectFlags) 0);
    return;
  }
  /* a child that is not the bin's child */
  GtkWidget *bin_child = GTK_BIN (frame)->child;
  g_object_set_data (o, "gtkqt-frame-label", label_widget);
  gtkqt_container_adopt (GTK_CONTAINER (frame), label_widget);
  GTK_BIN (frame)->child = bin_child;
}

GtkWidget *gtk_frame_get_label_widget (GtkFrame *frame)
{
  if (auto *w = (GtkWidget *) g_object_get_data (G_OBJECT (frame), "gtkqt-frame-label")) return w;
  return (GtkWidget *) g_object_get_data (G_OBJECT (frame), "gtkqt-frame-title");
}

void gtk_frame_set_shadow_type (GtkFrame *frame, GtkShadowType type)
{
  g_object_set_data (G_OBJECT (frame), "gtkqt-shadow", GINT_TO_POINTER (type + 1));
  if (auto *g = gtkqt_q<QGroupBox> (GTK_WIDGET (frame))) {
    g->setFlat (type == GTK_SHADOW_NONE);
    if (auto *f = dynamic_cast<GtkQtFrame *> (g)) f->flat_margins ();
    /* no frame, no padding: the child's own margins place it, as in GTK */
    if (g->layout ()) g->layout ()->setContentsMargins (type == GTK_SHADOW_NONE ? QMargins () : QMargins (6, 6, 6, 6));
    g->update ();
  }
}
GtkShadowType gtk_frame_get_shadow_type (GtkFrame *frame)
{
  int t = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (frame), "gtkqt-shadow"));
  return t ? (GtkShadowType) (t - 1) : GTK_SHADOW_ETCHED_IN;
}

void gtk_frame_get_label_align (GtkFrame *frame, gfloat *xalign, gfloat *yalign)
{
  auto *g = gtkqt_q<QGroupBox> (GTK_WIDGET (frame));
  Qt::Alignment a = g ? g->alignment () : Qt::AlignLeft;
  if (xalign) *xalign = a & Qt::AlignRight ? 1.0f : a & Qt::AlignHCenter ? 0.5f : 0.0f;
  if (yalign) *yalign = 0.5f;
}

void gtk_frame_set_label_align (GtkFrame *frame, gfloat xalign, gfloat)
{
  if (auto *g = gtkqt_q<QGroupBox> (GTK_WIDGET (frame)))
    g->setAlignment (xalign < 0.25 ? Qt::AlignLeft : xalign > 0.75 ? Qt::AlignRight : Qt::AlignHCenter);
}

void gtk_frame_set_child (GtkFrame *frame, GtkWidget *child)
{
  if (GtkWidget *old = GTK_BIN (frame)->child) gtk_container_remove (GTK_CONTAINER (frame), old);
  if (child) gtk_container_add (GTK_CONTAINER (frame), child);
}

GtkWidget *gtk_frame_get_child (GtkFrame *frame) { return GTK_BIN (frame)->child; }

GtkWidget *gtk_alignment_new (gfloat xalign, gfloat yalign, gfloat xscale, gfloat yscale)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_ALIGNMENT, nullptr);
  gtk_alignment_set (GTK_ALIGNMENT (w), xalign, yalign, xscale, yscale);
  return w;
}

void gtk_alignment_set (GtkAlignment *alignment, gfloat xalign, gfloat yalign, gfloat xscale, gfloat yscale)
{
  auto *d = new AlignData { xalign, yalign, xscale, yscale };
  g_object_set_data_full (G_OBJECT (alignment), "gtkqt-align", d, [] (gpointer p) { delete static_cast<AlignData *> (p); });
  if (GtkWidget *child = GTK_BIN (alignment)->child) {
    gtkqt_bin_unplace_simple (GTK_CONTAINER (alignment), child);
    alignment_place (GTK_CONTAINER (alignment), child);
    gtkqt_sync_visible (child);
  }
}

void gtk_alignment_set_padding (GtkAlignment *alignment, guint top, guint bottom, guint left, guint right)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (alignment))) qw->layout ()->setContentsMargins (left, top, right, bottom);
}

void gtk_alignment_get_padding (GtkAlignment *alignment, guint *top, guint *bottom, guint *left, guint *right)
{
  QMargins m;
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (alignment)); qw && qw->layout ()) m = qw->layout ()->contentsMargins ();
  if (top) *top = m.top ();
  if (bottom) *bottom = m.bottom ();
  if (left) *left = m.left ();
  if (right) *right = m.right ();
}

GtkWidget *gtk_event_box_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_EVENT_BOX, nullptr); }
/* an invisible window: the box draws no background of its own */
void gtk_event_box_set_visible_window (GtkEventBox *box, gboolean visible)
{
  g_object_set_data (G_OBJECT (box), "gtkqt-invisible", GINT_TO_POINTER (visible ? 0 : 1));
  /* GTK: the box then draws on its parent's window (it keeps an input
   * window for events) */
  gtk_widget_set_has_window (GTK_WIDGET (box), visible);
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (box))) {
    qw->setAutoFillBackground (visible && qw->autoFillBackground ());
    qw->setAttribute (Qt::WA_NoSystemBackground, !visible);
  }
}
gboolean gtk_event_box_get_visible_window (GtkEventBox *box) { return !g_object_get_data (G_OBJECT (box), "gtkqt-invisible"); }
void gtk_event_box_set_above_child (GtkEventBox *box, gboolean above)
{
  g_object_set_data (G_OBJECT (box), "gtkqt-above-child", GINT_TO_POINTER (above ? 1 : 0));
}
gboolean gtk_event_box_get_above_child (GtkEventBox *box) { return g_object_get_data (G_OBJECT (box), "gtkqt-above-child") != nullptr; }
GtkWidget *gtk_viewport_new (GtkAdjustment *, GtkAdjustment *) { return (GtkWidget *) g_object_new (GTK_TYPE_VIEWPORT, nullptr); }

} /* extern "C" */

/* ======================================================================
 * GtkPaned
 * ====================================================================== */
/* GtkPaned keeps its position unless a child's minimum forces it to move,
 * and then stays where it was forced to. QSplitter goes back to its
 * remembered sizes whenever a child's size hints change (GIMP's statusbar
 * minimum changes with its text on every frame, and the panes swung back
 * and forth for ever): a forced change becomes the remembered position. */
class GtkQtSplitter : public QSplitter {
public:
  using QSplitter::QSplitter;
  bool event (QEvent *e) override
  {
    if (e->type () != QEvent::LayoutRequest) return QSplitter::event (e);
    bool r = QSplitter::event (e);
    QList<int> now = sizes ();
    bool laid_out = isVisible () && !now.isEmpty ();
    for (int v : now) if (v <= 0) laid_out = false;
    if (laid_out && now != remembered) { remembered = now; setSizes (now); }
    return r;
  }
  /* a position set before the paned has its real size is GTK's pixels for
   * the first child, not a share of a size hint: applied at the first
   * real size (GIMP's docks from its sessionrc) */
  void resizeEvent (QResizeEvent *e) override { QSplitter::resizeEvent (e); apply_pending (); }
  void showEvent (QShowEvent *e) override { QSplitter::showEvent (e); apply_pending (); }
  void apply_pending ()
  {
    if (pending_pos < 0 || !isVisible () || count () < 2) return;
    int total = (orientation () == Qt::Horizontal ? width () : height ()) - handleWidth ();
    if (total <= 0) return;
    int pos = qBound (0, pending_pos, total);
    pending_pos = -1;
    setSizes ({ pos, qMax (1, total - pos) });
    remembered = sizes ();
  }
  QList<int> remembered;
  int pending_pos = -1;
};

static QObject *paned_create (GtkWidget *w)
{
  auto *s = new GtkQtSplitter (GTK_IS_VPANED (w) ? Qt::Vertical : Qt::Horizontal);
  s->setChildrenCollapsible (false);
  return s;
}

static void paned_place (GtkContainer *c, GtkWidget *child)
{
  auto *s = gtkqt_q<QSplitter> (GTK_WIDGET (c));
  QWidget *cw = gtkqt_qw (child);
  if (!s || !cw) return;
  int slot = child->priv->grid_left;   /* 0 = first pane, 1 = second */
  s->insertWidget (slot == 0 ? 0 : s->count (), cw);
  s->setStretchFactor (s->indexOf (cw), child->priv->pack_expand ? 1 : 0);
}

G_DEFINE_TYPE (GtkPaned, gtk_paned, GTK_TYPE_CONTAINER)
G_DEFINE_TYPE (GtkHPaned, gtk_hpaned, GTK_TYPE_PANED)
G_DEFINE_TYPE (GtkVPaned, gtk_vpaned, GTK_TYPE_PANED)
static void gtk_hpaned_init (GtkHPaned *) {}
static void gtk_hpaned_class_init (GtkHPanedClass *) {}
static void gtk_vpaned_init (GtkVPaned *) {}
static void gtk_vpaned_class_init (GtkVPanedClass *) {}
static void gtk_paned_init (GtkPaned *p) { gtk_widget_set_has_window (GTK_WIDGET (p), FALSE); }
static void gtk_paned_class_init (GtkPanedClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), paned_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), paned_place, gtkqt_bin_unplace_simple);
  gtkqt_prop (klass, g_param_spec_int ("position", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_paned_set_position (GTK_PANED (o), g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, gtk_paned_get_position (GTK_PANED (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("orientation", nullptr, nullptr, gtk_orientation_get_type (), GTK_ORIENTATION_HORIZONTAL, RW),
              [] (GObject *o, const GValue *v) { gtk_orientable_set_orientation ((GtkOrientable *) o, (GtkOrientation) g_value_get_enum (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_object ("start-child", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_paned_set_start_child (GTK_PANED (o), (GtkWidget *) g_value_get_object (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_object ("end-child", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_paned_set_end_child (GTK_PANED (o), (GtkWidget *) g_value_get_object (v)); }, nullptr);
}

static GtkWidget *paned_child (GtkPaned *paned, int slot)
{
  for (GList *l = GTK_WIDGET (paned)->priv->children; l; l = l->next)
    if (((GtkWidget *) l->data)->priv->grid_left == slot) return (GtkWidget *) l->data;
  return nullptr;
}

static void paned_set (GtkPaned *paned, GtkWidget *child, int slot, gboolean resize)
{
  if (GtkWidget *old = paned_child (paned, slot)) gtk_container_remove (GTK_CONTAINER (paned), old);
  if (!child) return;
  child->priv->grid_left = slot;
  child->priv->pack_expand = resize;
  gtkqt_container_adopt (GTK_CONTAINER (paned), child);
}

extern "C" {
GtkWidget *gtk_paned_new (GtkOrientation orientation)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_PANED, nullptr);
  gtk_orientable_set_orientation ((GtkOrientable *) w, orientation);
  return w;
}
GtkWidget *gtk_hpaned_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_HPANED, nullptr); }
GtkWidget *gtk_vpaned_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_VPANED, nullptr); }
void gtk_paned_add1 (GtkPaned *paned, GtkWidget *child) { paned_set (paned, child, 0, FALSE); }
void gtk_paned_add2 (GtkPaned *paned, GtkWidget *child) { paned_set (paned, child, 1, TRUE); }
void gtk_paned_pack1 (GtkPaned *paned, GtkWidget *child, gboolean resize, gboolean) { paned_set (paned, child, 0, resize); }
void gtk_paned_pack2 (GtkPaned *paned, GtkWidget *child, gboolean resize, gboolean) { paned_set (paned, child, 1, resize); }
void gtk_paned_set_start_child (GtkPaned *paned, GtkWidget *child) { paned_set (paned, child, 0, TRUE); }
void gtk_paned_set_end_child (GtkPaned *paned, GtkWidget *child) { paned_set (paned, child, 1, TRUE); }
GtkWidget *gtk_paned_get_start_child (GtkPaned *paned) { return paned_child (paned, 0); }
GtkWidget *gtk_paned_get_end_child (GtkPaned *paned) { return paned_child (paned, 1); }
GtkWidget *gtk_paned_get_child1 (GtkPaned *paned) { return paned_child (paned, 0); }
GtkWidget *gtk_paned_get_child2 (GtkPaned *paned) { return paned_child (paned, 1); }
/* a wide handle: GTK 3's is a separator-width bar */
void gtk_paned_set_wide_handle (GtkPaned *paned, gboolean wide)
{
  g_object_set_data (G_OBJECT (paned), "gtkqt-wide-handle", GINT_TO_POINTER (wide));
  if (auto *sp = gtkqt_q<QSplitter> (GTK_WIDGET (paned)))
    sp->setHandleWidth (wide ? qMax (6, sp->style ()->pixelMetric (QStyle::PM_SplitterWidth) * 2) : sp->style ()->pixelMetric (QStyle::PM_SplitterWidth));
}
gboolean gtk_paned_get_wide_handle (GtkPaned *paned) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (paned), "gtkqt-wide-handle")); }

void gtk_paned_set_position (GtkPaned *paned, gint position)
{
  auto *s = gtkqt_q<QSplitter> (GTK_WIDGET (paned));
  if (!s) return;
  int total = s->orientation () == Qt::Horizontal ? qMax (s->width (), s->sizeHint ().width ())
                                                  : qMax (s->height (), s->sizeHint ().height ());
  s->setSizes ({ position, qMax (1, total - position) });
  if (auto *gs = dynamic_cast<GtkQtSplitter *> (s)) gs->pending_pos = s->isVisible () && s->height () > 0 && s->width () > 0 ? -1 : position;
  g_object_set_data (G_OBJECT (paned), "gtkqt-pos", GINT_TO_POINTER (position));
}

gint gtk_paned_get_position (GtkPaned *paned)
{
  auto *s = gtkqt_q<QSplitter> (GTK_WIDGET (paned));
  if (!s || s->sizes ().isEmpty () || !s->isVisible ()) return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (paned), "gtkqt-pos"));
  return s->sizes ().value (0);
}
}

/* ======================================================================
 * GtkNotebook
 * ====================================================================== */
/* GTK spreads the tabs over the whole width when a page asks for
 * tab-expand or its tab label wants to expand */
static void notebook_tab_dragged_out (GtkWidget *nb, GtkWidget *page, QDrag *drag, Qt::DropAction result);
static bool notebook_tab_drop (GtkWidget *dest, const QMimeData *md, QPoint pos_in_bar, bool really);
static const char notebook_tab_mime[] = "application/x-gtkqt-notebook-tab";

class GtkQtTabBar : public QTabBar {
public:
  GtkWidget *nb;
  explicit GtkQtTabBar (GtkWidget *n) : nb (n) { setExpanding (false); setAcceptDrops (true); }
  /* GTK's detachable tabs: a tab pulled off the bar becomes a drag; it
   * goes to a notebook of the same group, or "create-window" */
  QPoint press_pos;
  int press_index = -1;
  void mousePressEvent (QMouseEvent *e) override
  {
    press_index = e->button () == Qt::LeftButton ? tabAt (e->position ().toPoint ()) : -1;
    press_pos = e->position ().toPoint ();
    QTabBar::mousePressEvent (e);
  }
  void mouseMoveEvent (QMouseEvent *e) override
  {
    QPoint p = e->position ().toPoint ();
    if (press_index >= 0 && (e->buttons () & Qt::LeftButton) && nb && !nb->priv->destroyed) {
      GtkWidget *page = gtk_notebook_get_nth_page (GTK_NOTEBOOK (nb), press_index);
      /* GTK: the pointer left the tab area by four times the drag
       * threshold, in any direction */
      int t = 4 * QApplication::startDragDistance ();   /* gtk-dnd-drag-threshold */
      bool outside = !rect ().adjusted (-t, -t, t, t).contains (p);
      if (page && gtk_notebook_get_tab_detachable (GTK_NOTEBOOK (nb), page) && outside) {
        press_index = -1;
        /* end Qt's own tab move first */
        QMouseEvent release (QEvent::MouseButtonRelease, e->position (), e->globalPosition (), Qt::LeftButton, Qt::NoButton, e->modifiers ());
        QTabBar::mouseReleaseEvent (&release);
        auto *md = new QMimeData;
        QByteArray data;
        data.append (reinterpret_cast<const char *> (&nb), sizeof nb);
        data.append (reinterpret_cast<const char *> (&page), sizeof page);
        md->setData (QLatin1String (notebook_tab_mime), data);
        auto *drag = new QDrag (this);
        drag->setMimeData (md);
        QRect r = tabRect (tabAt (press_pos) >= 0 ? tabAt (press_pos) : 0);
        drag->setPixmap (grab (r));
        drag->setHotSpot (press_pos - r.topLeft ());
        g_object_ref (page);
        GtkWidget *self = nb;
        g_object_ref (self);
        Qt::DropAction result = drag->exec (Qt::MoveAction);
        notebook_tab_dragged_out (self, page, drag, result);
        g_object_unref (self);
        g_object_unref (page);
        return;
      }
    }
    QTabBar::mouseMoveEvent (e);
  }
  void dragEnterEvent (QDragEnterEvent *e) override
  {
    if (notebook_tab_drop (nb, e->mimeData (), e->position ().toPoint (), false)) e->acceptProposedAction ();
    else QTabBar::dragEnterEvent (e);
  }
  void dragMoveEvent (QDragMoveEvent *e) override
  {
    if (notebook_tab_drop (nb, e->mimeData (), e->position ().toPoint (), false)) e->acceptProposedAction ();
    else QTabBar::dragMoveEvent (e);
  }
  void dropEvent (QDropEvent *e) override
  {
    if (notebook_tab_drop (nb, e->mimeData (), e->position ().toPoint (), true)) e->acceptProposedAction ();
    else QTabBar::dropEvent (e);
  }
  bool fill () const
  {
    if (!nb || !nb->priv || nb->priv->destroyed) return false;
    GtkNotebook *n = GTK_NOTEBOOK (nb);
    for (int i = 0, k = gtk_notebook_get_n_pages (n); i < k; i++) {
      GtkWidget *page = gtk_notebook_get_nth_page (n, i);
      if (g_object_get_data (G_OBJECT (page), "gtkqt-tab-expand")) return true;
      auto *tab = (GtkWidget *) g_object_get_data (G_OBJECT (page), "gtkqt-tab-widget");
      if (tab && gtk_widget_compute_expand (tab, GTK_ORIENTATION_HORIZONTAL)) return true;
    }
    return false;
  }
  bool last_fill = false;
  /* Qt places a tab's button itself when it is set (and tabs move):
   * our placement again, once Qt is done */
  /* Qt places a tab's widget itself when the current tab changes
   * (QTabBar::setCurrentIndex lays those two tabs out, no tabLayoutChange):
   * a moved tab widget is placed again (GIMP's dock tabs overlapped) */
  bool eventFilter (QObject *o, QEvent *e) override
  {
    if (e->type () == QEvent::Move && (last_fill || css_box ()) && !restretch_queued) {
      restretch_queued = true;
      QPointer<GtkQtTabBar> self (this);
      QTimer::singleShot (0, this, [self] { if (self) { self->restretch_queued = false; self->stretch_buttons (); } });
    }
    return false;
  }
  bool restretch_queued = false;
  void buttons_changed ()
  {
    for (int i = 0; i < count (); i++)
      if (QWidget *b = tabButton (i, LeftSide)) { b->removeEventFilter (this); b->installEventFilter (this); }
    stretch_buttons ();
    QPointer<GtkQtTabBar> self (this);
    QTimer::singleShot (0, this, [self] { if (self) self->stretch_buttons (); });
  }
  /* expanded tabs: a tab label widget fills its tab, as in GTK */
  void stretch_buttons ()
  {
    const GtkQtCssBox *box = css_box ();
    if (!last_fill && !box) return;
    for (int i = 0; i < count (); i++) {
      QWidget *b = tabButton (i, LeftSide);
      if (!b || !tabText (i).isEmpty ()) continue;
      QRect r = box ? tabRect (i).adjusted (box->margin[3] + box->border[3] + box->padding[3], box->margin[0] + box->border[0] + box->padding[0],
                                            -(box->margin[1] + box->border[1] + box->padding[1]), -(box->margin[2] + box->border[2] + box->padding[2]))
                    : tabRect (i).adjusted (6, 0, -6, 0);
      int h = qMin (b->sizeHint ().height (), r.height ());
      int w = last_fill ? r.width () : qMin (b->sizeHint ().width (), r.width ());
      b->setGeometry (r.x () + (r.width () - w) / 2, r.y () + (r.height () - h) / 2, w, h);
    }
  }
  /* the theme's "notebook header tabs tab" box (GIMP's: 1px padding and
   * border, 2px margins, 30px minimum): tabs as narrow as in GTK */
  const GtkQtCssBox *css_box () const
  {
    bool horiz = shape () == RoundedNorth || shape () == RoundedSouth || shape () == TriangularNorth || shape () == TriangularSouth;
    if (!horiz || !nb || !nb->priv || nb->priv->destroyed) return nullptr;
    const GtkQtCssBox &box = box_cache.get (nb, { "header", "tabs", "tab" });
    if (box.set) return &box;
    /* GTK 2's tab-hborder / tab-vborder: the space around the label,
     * inside the tab's frame (the style's thickness) */
    if (!g_object_get_data (G_OBJECT (nb), "gtkqt-tab-borders")) return nullptr;
    int hb = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (nb), "gtkqt-tab-hborder")) - 1;
    int vb = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (nb), "gtkqt-tab-vborder")) - 1;
    int xt = nb->style ? nb->style->xthickness : 2, yt = nb->style ? nb->style->ythickness : 2;
    gtk2_box = GtkQtCssBox ();
    gtk2_box.padding[0] = gtk2_box.padding[2] = vb;
    gtk2_box.padding[1] = gtk2_box.padding[3] = hb;
    gtk2_box.border[0] = gtk2_box.border[2] = yt;
    gtk2_box.border[1] = gtk2_box.border[3] = xt;
    gtk2_box.set = true;
    return &gtk2_box;
  }
  mutable GtkQtCssBox gtk2_box;
  mutable GtkQtCssBoxCache box_cache;
  QSize css_tab_size (int index) const
  {
    const GtkQtCssBox *b = css_box ();
    QSize content (0, 0);
    if (!tabText (index).isEmpty ()) content = QSize (fontMetrics ().horizontalAdvance (tabText (index)), fontMetrics ().height ());
    if (!tabIcon (index).isNull ()) content = QSize (content.width () + iconSize ().width () + (content.width () ? 4 : 0), qMax (content.height (), iconSize ().height ()));
    for (ButtonPosition side : { LeftSide, RightSide })
      if (QWidget *w = tabButton (index, side)) {
        QSize h = w->sizeHint ().expandedTo (w->minimumSizeHint ());
        content = QSize (content.width () + h.width () + (content.width () ? 4 : 0), qMax (content.height (), h.height ()));
      }
    int w = qMax (b->min_width, content.width ()) + b->padding[1] + b->padding[3] + b->border[1] + b->border[3] + b->margin[1] + b->margin[3];
    int h = qMax (b->min_height, content.height ()) + b->padding[0] + b->padding[2] + b->border[0] + b->border[2] + b->margin[0] + b->margin[2];
    return QSize (w, h);
  }
  QSize minimumTabSizeHint (int index) const override
  {
    if (css_box ()) return css_tab_size (index);
    return QTabBar::minimumTabSizeHint (index);
  }
  void tabLayoutChange () override { QTabBar::tabLayoutChange (); stretch_buttons (); }
  /* Qt measures a tab by its button's current size, which stretch_buttons
   * set: measure the button's own width instead, or every layout grows
   * the tab */
  QSize tabSizeHint (int index) const override
  {
    if (css_box ()) return css_tab_size (index);
    QSize s = QTabBar::tabSizeHint (index);
    for (ButtonPosition side : { LeftSide, RightSide })
      if (QWidget *b = tabButton (index, side)) {
        int extra = b->width () - b->sizeHint ().width ();
        bool horiz = shape () == RoundedNorth || shape () == RoundedSouth || shape () == TriangularNorth || shape () == TriangularSouth;
        if (extra > 0 && horiz) s.rwidth () -= extra;
      }
    return s;
  }
  void resizeEvent (QResizeEvent *e) override { QTabBar::resizeEvent (e); stretch_buttons (); }
  /* Qt sizes a tab's widget once, when it is set: a tab label whose size
   * changed later (GIMP's image preview, square until the image is set)
   * is measured again when it asks for a new layout */
  bool event (QEvent *e) override
  {
    if (e->type () == QEvent::LayoutRequest) {
      bool changed = false;
      for (int i = 0; i < count (); i++)
        for (ButtonPosition side : { LeftSide, RightSide })
          if (QWidget *b = tabButton (i, side)) {
            QSize want = b->sizeHint ();
            bool fills = side == LeftSide && tabText (i).isEmpty () && (last_fill || css_box ());
            if (b->height () != want.height () || (!fills && b->width () != want.width ())) {
              b->resize (fills ? b->width () : want.width (), want.height ());
              changed = true;
            }
          }
      if (changed) {
        for (int i = 0; i < count (); i++) setTabText (i, tabText (i));   /* Qt lays the tabs out again */
        updateGeometry ();
        stretch_buttons ();
      }
    }
    return QTabBar::event (e);
  }
  /* tab labels shown or set to expand after the page was added: lay out again */
  void paintEvent (QPaintEvent *e) override
  {
    bool f = fill ();
    if (f != last_fill) {
      last_fill = f;
      setExpanding (f);   /* GTK spreads only tabs set to expand */
      QPointer<QWidget> tw = parentWidget ();
      QTimer::singleShot (0, tw, [tw] {
        if (!tw) return;
        QResizeEvent ev (tw->size (), tw->size ());
        QApplication::sendEvent (tw, &ev);
      });
    }
    QTabBar::paintEvent (e);
    if (f) stretch_buttons ();
  }
  QSize sizeHint () const override
  {
    QSize s = QTabBar::sizeHint ();
    bool horiz = shape () == RoundedNorth || shape () == RoundedSouth || shape () == TriangularNorth || shape () == TriangularSouth;
    if (horiz && parentWidget () && fill ()) s.setWidth (qMax (s.width (), parentWidget ()->width ()));
    return s;
  }
};
class GtkQtNotebook : public QTabWidget {
public:
  GtkWidget *nb;
  explicit GtkQtNotebook (GtkWidget *w) : nb (w) { setTabBar (new GtkQtTabBar (w)); setAcceptDrops (true); }
  /* without tabs (gtk_notebook_set_show_tabs) the notebook is as large as
   * its pages; Qt counts the hidden bar too (GIMP 2.10's Preferences,
   * whose bar holds every page's title, was 2500 px wide) */
  QSize pages_size (bool min) const
  {
    QSize s;
    for (int i = 0; i < count (); i++)
      if (QWidget *p = widget (i)) {
        if (p->sizePolicy ().verticalPolicy () == QSizePolicy::Ignored) continue;
        s = s.expandedTo (min ? p->minimumSizeHint ().expandedTo (p->minimumSize ()) : p->sizeHint ().expandedTo (p->minimumSize ()));
      }
    QStyleOptionTabWidgetFrame opt;
    initStyleOption (&opt);
    opt.tabBarSize = QSize ();
    return style ()->sizeFromContents (QStyle::CT_TabWidget, &opt, s, this);
  }
  QSize sizeHint () const override { return tabBar ()->isHidden () ? pages_size (false) : QTabWidget::sizeHint (); }
  QSize minimumSizeHint () const override { return tabBar ()->isHidden () ? pages_size (true) : QTabWidget::minimumSizeHint (); }
  /* a tab is taken anywhere on the notebook, as in GTK */
  QPoint bar_pos (const QPointF &p) const { return tabBar ()->mapFrom (this, p.toPoint ()); }
  void dragEnterEvent (QDragEnterEvent *e) override
  {
    if (notebook_tab_drop (nb, e->mimeData (), bar_pos (e->position ()), false)) e->acceptProposedAction ();
    else e->ignore ();
  }
  void dragMoveEvent (QDragMoveEvent *e) override
  {
    if (notebook_tab_drop (nb, e->mimeData (), bar_pos (e->position ()), false)) e->acceptProposedAction ();
    else e->ignore ();
  }
  void dropEvent (QDropEvent *e) override
  {
    if (notebook_tab_drop (nb, e->mimeData (), bar_pos (e->position ()), true)) e->acceptProposedAction ();
    else e->ignore ();
  }
};

/* moves a page with its tab label from one notebook to another, as GTK
 * does for a tab dropped on a notebook of the same group */
static void notebook_move_page (GtkWidget *from, GtkWidget *page, GtkWidget *to, int index)
{
  GtkNotebook *src = GTK_NOTEBOOK (from), *dst = GTK_NOTEBOOK (to);
  gboolean detachable = gtk_notebook_get_tab_detachable (src, page);
  gboolean reorderable = gtk_notebook_get_tab_reorderable (src, page);
  gboolean expand = g_object_get_data (G_OBJECT (page), "gtkqt-tab-expand") != nullptr;
  g_object_ref (page);
  /* the tab label goes along: take the notebook's reference */
  auto *tab = (GtkWidget *) g_object_get_data (G_OBJECT (page), "gtkqt-tab-widget");
  g_object_steal_data (G_OBJECT (page), "gtkqt-tab-widget");
  if (tab) {
    if (auto *t = gtkqt_q<QTabWidget> (from)) {
      int i = t->indexOf (gtkqt_qw (page));
      if (i >= 0 && t->tabBar ()->tabButton (i, QTabBar::LeftSide)) t->tabBar ()->setTabButton (i, QTabBar::LeftSide, nullptr);
    }
    if (QWidget *tw = gtkqt_qw (tab)) { tw->hide (); tw->setParent (nullptr); }
  }
  gtk_notebook_detach_tab (src, page);
  gtk_notebook_insert_page (dst, page, tab, index);
  if (tab) g_object_unref (tab);
  gtk_notebook_set_tab_detachable (dst, page, detachable);
  gtk_notebook_set_tab_reorderable (dst, page, reorderable);
  if (expand) g_object_set_data (G_OBJECT (page), "gtkqt-tab-expand", GINT_TO_POINTER (1));
  gtk_widget_show (page);
  int n = gtk_notebook_page_num (dst, page);
  if (n >= 0) gtk_notebook_set_current_page (dst, n);
  g_object_unref (page);
}

/* a tab drag over a notebook: taken when both have the same group name */
static bool notebook_tab_drop (GtkWidget *dest, const QMimeData *md, QPoint pos, bool really)
{
  if (!dest || dest->priv->destroyed || !md || !md->hasFormat (QLatin1String (notebook_tab_mime))) return false;
  QByteArray data = md->data (QLatin1String (notebook_tab_mime));
  if (data.size () != (int) (2 * sizeof (GtkWidget *))) return false;
  GtkWidget *src, *page;
  memcpy (&src, data.constData (), sizeof src);
  memcpy (&page, data.constData () + sizeof src, sizeof page);
  const gchar *g1 = gtk_notebook_get_group_name (GTK_NOTEBOOK (dest));
  const gchar *g2 = GTK_IS_NOTEBOOK (src) ? gtk_notebook_get_group_name (GTK_NOTEBOOK (src)) : nullptr;
  if (src != dest && (!g1 || !g2 || strcmp (g1, g2))) return false;
  if (!really) return true;
  if (src == dest) return true;   /* dropped back on its own bar: nothing moves */
  auto *t = gtkqt_q<QTabWidget> (dest);
  int index = -1;
  if (t) {
    QTabBar *bar = t->tabBar ();
    for (int i = 0; i < bar->count (); i++)
      if (pos.x () < bar->tabRect (i).center ().x ()) { index = i; break; }
  }
  notebook_move_page (src, page, dest, index);
  return true;
}

/* the drag ended: dropped where no notebook took it, GTK asks the program
 * for one ("create-window") */
static void notebook_tab_dragged_out (GtkWidget *nb, GtkWidget *page, QDrag *, Qt::DropAction result)
{
  if (nb->priv->destroyed || result != Qt::IgnoreAction) return;
  if (gtk_notebook_page_num (GTK_NOTEBOOK (nb), page) < 0) return;
  QPoint at = QCursor::pos ();
  GtkNotebook *dest = nullptr;
  g_signal_emit_by_name (nb, "create-window", page, at.x (), at.y (), &dest);
  if (dest && GTK_IS_NOTEBOOK (dest) && gtk_notebook_page_num (GTK_NOTEBOOK (nb), page) >= 0)
    notebook_move_page (nb, page, GTK_WIDGET (dest), -1);
}

/* GtkNotebook's own drag handlers, which subclasses chain up to (GIMP's
 * dockbook): a tab of the same group is taken, anything else is left to
 * the program */
static QPoint notebook_bar_point (GtkWidget *nb, gint x, gint y)
{
  auto *t = gtkqt_q<QTabWidget> (nb);
  return t ? t->tabBar ()->mapFrom (t, QPoint (x, y)) : QPoint (x, y);
}
static gboolean notebook_drag_motion (GtkWidget *w, GdkDragContext *ctx, gint x, gint y, guint time)
{
  if (!notebook_tab_drop (w, gtkqt_drag_context_mime (ctx), notebook_bar_point (w, x, y), false)) return FALSE;
  gdk_drag_status (ctx, GDK_ACTION_MOVE, time);
  return TRUE;
}
static gboolean notebook_drag_drop (GtkWidget *w, GdkDragContext *ctx, gint x, gint y, guint time)
{
  if (!notebook_tab_drop (w, gtkqt_drag_context_mime (ctx), notebook_bar_point (w, x, y), true)) return FALSE;
  gtk_drag_finish (ctx, TRUE, FALSE, time);
  return TRUE;
}
static void notebook_drag_leave (GtkWidget *, GdkDragContext *, guint) {}

static QObject *notebook_create (GtkWidget *w)
{
  auto *t = new GtkQtNotebook (w);
  t->setUsesScrollButtons (false);   /* GTK: a notebook asks for room for all its tabs unless scrollable */
  gtkqt_connect (w, t, &QTabWidget::currentChanged, [] (GtkWidget *nb, int index) {
    if (index < 0) return;
    GtkWidget *page = gtk_notebook_get_nth_page (GTK_NOTEBOOK (nb), index);
    g_signal_emit_by_name (nb, "switch-page", page, (guint) index);
    g_object_notify (G_OBJECT (nb), "page");
  });
  /* the user dragged a tab (reorderable): GTK's page-reordered */
  gtkqt_connect (w, t->tabBar (), &QTabBar::tabMoved, [] (GtkWidget *nb, int, int to) {
    if (GtkWidget *page = gtk_notebook_get_nth_page (GTK_NOTEBOOK (nb), to))
      g_signal_emit_by_name (nb, "page-reordered", page, (guint) to);
  });
  return t;
}

static void notebook_place (GtkContainer *c, GtkWidget *child)
{
  auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (c));
  QWidget *cw = gtkqt_qw (child);
  if (!t || !cw) return;
  int pos = child->priv->grid_left;
  QString label = child->priv->tab_label;
  if (label.isEmpty ()) label = QStringLiteral ("Page %1").arg (t->count () + 1);
  QSignalBlocker block (t);
  int idx = t->insertTab (pos < 0 || pos > t->count () ? t->count () : pos, cw, label);
  if (!child->priv->visible) t->setTabVisible (idx, false);   /* GTK shows no tab for a hidden page */
  if (auto *tab_widget = (GtkWidget *) g_object_get_data (G_OBJECT (child), "gtkqt-tab-widget")) {
    if (!GTK_IS_LABEL (tab_widget)) {
      t->setTabText (idx, QString ());
      if (QWidget *tw = gtkqt_qw (tab_widget)) {
        t->tabBar ()->setTabButton (idx, QTabBar::LeftSide, tw);
        if (tab_widget->priv->visible) tw->show ();
        if (auto *tb = dynamic_cast<GtkQtTabBar *> (t->tabBar ())) tb->buttons_changed ();
      }
    }
  }
  /* GTK: page-added first, then the first page becomes the current one */
  block.unblock ();
  {
    QSignalBlocker again (t);
    g_signal_emit_by_name (c, "page-added", child, (guint) idx);
  }
  if (t->count () == 1 && t->indexOf (cw) == 0) Q_EMIT t->currentChanged (0);
}

static void notebook_unplace (GtkContainer *c, GtkWidget *child)
{
  auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (c));
  QWidget *cw = gtkqt_qw (child);
  int removed = -1;
  if (t && cw) {
    removed = t->indexOf (cw);
    /* Qt deletes a removed tab's button: the tab label is GTK's to destroy */
    if (removed >= 0)
      if (QWidget *b = t->tabBar ()->tabButton (removed, QTabBar::LeftSide)) {
        t->tabBar ()->setTabButton (removed, QTabBar::LeftSide, nullptr);
        b->hide ();
        b->setParent (nullptr);
      }
    if (removed >= 0) { t->removeTab (removed); if (auto *tb = dynamic_cast<GtkQtTabBar *> (t->tabBar ())) tb->buttons_changed (); }
    cw->hide ();
    cw->setParent (nullptr);
  }
  if (auto *tab = (GtkWidget *) g_object_get_data (G_OBJECT (child), "gtkqt-tab-widget")) {
    g_object_set_data (G_OBJECT (child), "gtkqt-tab-widget", nullptr);
    gtk_widget_destroy (tab);
    g_object_unref (tab);
  }
  if (removed >= 0) g_signal_emit_by_name (c, "page-removed", child, (guint) removed);
}

static void notebook_add (GtkContainer *c, GtkWidget *child)
{
  child->priv->grid_left = -1;
  gtkqt_container_adopt (c, child);
}

G_DEFINE_TYPE (GtkNotebook, gtk_notebook, GTK_TYPE_CONTAINER)
static void gtk_notebook_init (GtkNotebook *n) { gtk_widget_set_has_window (GTK_WIDGET (n), FALSE); n->tab_pos = GTK_POS_TOP; n->show_tabs = 1; n->show_border = 1; }
/* GTK 2: tab-border sets both; stored +1 so 0 differs from unset */
static void notebook_tab_border (GObject *o, const char *which, guint v)
{
  if (!g_object_get_data (o, "gtkqt-tab-borders")) {
    g_object_set_data (o, "gtkqt-tab-hborder", GINT_TO_POINTER (3));
    g_object_set_data (o, "gtkqt-tab-vborder", GINT_TO_POINTER (3));
    g_object_set_data (o, "gtkqt-tab-borders", GINT_TO_POINTER (1));
  }
  g_object_set_data (o, which, GINT_TO_POINTER (v + 1));
  if (auto *tw = gtkqt_q<QTabWidget> (GTK_WIDGET (o))) {
    QTabBar *bar = tw->tabBar ();
    for (int i = 0; i < bar->count (); i++) bar->setTabText (i, bar->tabText (i));   /* Qt measures the tabs again */
    bar->updateGeometry ();
  }
}
static guint notebook_get_tab_border (GObject *o, const char *which)
{
  gint v = GPOINTER_TO_INT (g_object_get_data (o, which));
  return v ? v - 1 : 2;
}

static void gtk_notebook_class_init (GtkNotebookClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), notebook_create);
  gtkqt_prop (klass, g_param_spec_uint ("tab-border", nullptr, nullptr, 0, G_MAXUINT, 2, G_PARAM_WRITABLE),
              [] (GObject *o, const GValue *v) {
                notebook_tab_border (o, "gtkqt-tab-hborder", g_value_get_uint (v));
                notebook_tab_border (o, "gtkqt-tab-vborder", g_value_get_uint (v));
              }, nullptr);
  gtkqt_prop (klass, g_param_spec_uint ("tab-hborder", nullptr, nullptr, 0, G_MAXUINT, 2, RW),
              [] (GObject *o, const GValue *v) { notebook_tab_border (o, "gtkqt-tab-hborder", g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, notebook_get_tab_border (o, "gtkqt-tab-hborder")); });
  gtkqt_prop (klass, g_param_spec_uint ("tab-vborder", nullptr, nullptr, 0, G_MAXUINT, 2, RW),
              [] (GObject *o, const GValue *v) { notebook_tab_border (o, "gtkqt-tab-vborder", g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, notebook_get_tab_border (o, "gtkqt-tab-vborder")); });
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), notebook_place, notebook_unplace);
  GTK_CONTAINER_CLASS (klass)->add = notebook_add;
  GTK_WIDGET_CLASS (klass)->drag_motion = notebook_drag_motion;
  GTK_WIDGET_CLASS (klass)->drag_drop = notebook_drag_drop;
  GTK_WIDGET_CLASS (klass)->drag_leave = notebook_drag_leave;
  g_signal_new ("switch-page", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkNotebookClass, switch_page),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 2, GTK_TYPE_WIDGET, G_TYPE_UINT);
  g_signal_new ("page-added", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkNotebookClass, page_added),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 2, GTK_TYPE_WIDGET, G_TYPE_UINT);
  g_signal_new ("page-removed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkNotebookClass, page_removed),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 2, GTK_TYPE_WIDGET, G_TYPE_UINT);
  g_signal_new ("page-reordered", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkNotebookClass, page_reordered),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 2, GTK_TYPE_WIDGET, G_TYPE_UINT);
  gtkqt_prop (klass, g_param_spec_int ("page", nullptr, nullptr, -1, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_notebook_set_current_page (GTK_NOTEBOOK (o), g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, gtk_notebook_get_current_page (GTK_NOTEBOOK (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("tab-pos", nullptr, nullptr, gtk_position_type_get_type (), GTK_POS_TOP, RW),
              [] (GObject *o, const GValue *v) { gtk_notebook_set_tab_pos (GTK_NOTEBOOK (o), (GtkPositionType) g_value_get_enum (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("show-tabs", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_notebook_set_show_tabs (GTK_NOTEBOOK (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("scrollable", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_notebook_set_scrollable (GTK_NOTEBOOK (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("show-border", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_notebook_set_show_border (GTK_NOTEBOOK (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_notebook_get_show_border (GTK_NOTEBOOK (o))); });
  gtkqt_prop (klass, g_param_spec_string ("group-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_notebook_set_group_name (GTK_NOTEBOOK (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_notebook_get_group_name (GTK_NOTEBOOK (o))); });
  /* a detachable tab dropped outside any notebook: the program returns the
   * notebook (of a new window) to put it in */
  g_signal_new ("create-window", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkNotebookClass, create_window),
                [] (GSignalInvocationHint *, GValue *acc, const GValue *ret, gpointer) -> gboolean {
                  GObject *o = (GObject *) g_value_get_object (ret);
                  g_value_set_object (acc, o);
                  return o == nullptr;
                }, nullptr, nullptr, GTK_TYPE_NOTEBOOK, 3, GTK_TYPE_WIDGET, G_TYPE_INT, G_TYPE_INT);
}

extern "C" {
GtkWidget *gtk_notebook_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_NOTEBOOK, nullptr); }

gint gtk_notebook_insert_page (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label, gint position)
{
  g_return_val_if_fail (!child->parent, -1);
  child->priv->grid_left = position;
  if (tab_label) {
    g_object_ref_sink (tab_label);
    g_object_set_data (G_OBJECT (child), "gtkqt-tab-widget", tab_label);
    if (GTK_IS_LABEL (tab_label)) child->priv->tab_label = gtkqt_str (gtk_label_get_text (GTK_LABEL (tab_label)));
  }
  gtkqt_container_adopt (GTK_CONTAINER (notebook), child);
  auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook));
  return t ? t->indexOf (gtkqt_qw (child)) : -1;
}

gint gtk_notebook_append_page (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label)
{ return gtk_notebook_insert_page (notebook, child, tab_label, -1); }
gint gtk_notebook_prepend_page (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label)
{ return gtk_notebook_insert_page (notebook, child, tab_label, 0); }

/* the page menu: the menu label's text, else the tab label's */
void gtk_notebook_set_menu_label (GtkNotebook *notebook, GtkWidget *child, GtkWidget *menu_label)
{
  (void) notebook;
  if (menu_label) g_object_ref_sink (menu_label);
  g_object_set_data_full (G_OBJECT (child), "gtkqt-menu-label", menu_label, menu_label ? g_object_unref : nullptr);
}
GtkWidget *gtk_notebook_get_menu_label (GtkNotebook *, GtkWidget *child)
{
  return (GtkWidget *) g_object_get_data (G_OBJECT (child), "gtkqt-menu-label");
}
void gtk_notebook_set_menu_label_text (GtkNotebook *notebook, GtkWidget *child, const gchar *text)
{
  gtk_notebook_set_menu_label (notebook, child, gtk_label_new (text));
}

gint gtk_notebook_insert_page_menu (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label, GtkWidget *menu_label, gint position)
{
  if (menu_label) gtk_notebook_set_menu_label (notebook, child, menu_label);
  return gtk_notebook_insert_page (notebook, child, tab_label, position);
}
gint gtk_notebook_append_page_menu (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label, GtkWidget *menu_label)
{ return gtk_notebook_insert_page_menu (notebook, child, tab_label, menu_label, -1); }
gint gtk_notebook_prepend_page_menu (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label, GtkWidget *menu_label)
{ return gtk_notebook_insert_page_menu (notebook, child, tab_label, menu_label, 0); }

/* a right click on the tabs lists the pages, as GTK's popup menu does */
void gtk_notebook_popup_enable (GtkNotebook *notebook)
{
  auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook));
  g_object_set_data (G_OBJECT (notebook), "gtkqt-popup", GINT_TO_POINTER (1));
  if (!t || t->tabBar ()->property ("_gtkqt_popup").toBool ()) return;
  t->tabBar ()->setProperty ("_gtkqt_popup", true);
  t->tabBar ()->setContextMenuPolicy (Qt::CustomContextMenu);
  GtkWidget *nw = GTK_WIDGET (notebook);
  QObject::connect (t->tabBar (), &QWidget::customContextMenuRequested, t, [t, nw] (const QPoint &p) {
    if (!g_object_get_data (G_OBJECT (nw), "gtkqt-popup")) return;
    QMenu menu;
    int n = gtk_notebook_get_n_pages (GTK_NOTEBOOK (nw));
    for (int i = 0; i < n; i++) {
      GtkWidget *page = gtk_notebook_get_nth_page (GTK_NOTEBOOK (nw), i);
      if (!page || !page->priv->visible) continue;
      QString text;
      if (auto *ml = (GtkWidget *) g_object_get_data (G_OBJECT (page), "gtkqt-menu-label"); ml && GTK_IS_LABEL (ml))
        text = gtkqt_str (gtk_label_get_text (GTK_LABEL (ml)));
      else if (const char *tl = gtk_notebook_get_tab_label_text (GTK_NOTEBOOK (nw), page)) text = gtkqt_str (tl);
      if (text.isEmpty ()) text = QStringLiteral ("Page %1").arg (i + 1);
      QAction *a = menu.addAction (text.replace ('&', QStringLiteral ("&&")));
      QObject::connect (a, &QAction::triggered, t, [nw, i] { gtk_notebook_set_current_page (GTK_NOTEBOOK (nw), i); });
    }
    menu.exec (t->tabBar ()->mapToGlobal (p));
  });
}
void gtk_notebook_popup_disable (GtkNotebook *notebook) { g_object_set_data (G_OBJECT (notebook), "gtkqt-popup", nullptr); }

void gtk_notebook_remove_page (GtkNotebook *notebook, gint page_num)
{
  if (GtkWidget *c = gtk_notebook_get_nth_page (notebook, page_num < 0 ? gtk_notebook_get_n_pages (notebook) - 1 : page_num))
    gtk_container_remove (GTK_CONTAINER (notebook), c);
}

gint gtk_notebook_get_current_page (GtkNotebook *notebook)
{
  auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook));
  return t ? t->currentIndex () : -1;
}

void gtk_notebook_set_current_page (GtkNotebook *notebook, gint page_num)
{
  if (auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook))) t->setCurrentIndex (page_num < 0 ? t->count () - 1 : page_num);
}

GtkWidget *gtk_notebook_get_nth_page (GtkNotebook *notebook, gint page_num)
{
  auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook));
  return t && t->widget (page_num) ? gtkqt_from_qobject (t->widget (page_num)) : nullptr;
}

gint gtk_notebook_get_n_pages (GtkNotebook *notebook)
{
  auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook));
  return t ? t->count () : 0;
}

gint gtk_notebook_page_num (GtkNotebook *notebook, GtkWidget *child)
{
  auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook));
  return t ? t->indexOf (gtkqt_qw (child)) : -1;
}

void gtk_notebook_next_page (GtkNotebook *notebook)
{
  int i = gtk_notebook_get_current_page (notebook);
  if (i + 1 < gtk_notebook_get_n_pages (notebook)) gtk_notebook_set_current_page (notebook, i + 1);
}

void gtk_notebook_prev_page (GtkNotebook *notebook)
{
  int i = gtk_notebook_get_current_page (notebook);
  if (i > 0) gtk_notebook_set_current_page (notebook, i - 1);
}

void gtk_notebook_set_tab_pos (GtkNotebook *notebook, GtkPositionType pos)
{
  notebook->tab_pos = pos;
  static const QTabWidget::TabPosition map[] = { QTabWidget::West, QTabWidget::East, QTabWidget::North, QTabWidget::South };
  if (auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook))) t->setTabPosition (map[pos & 3]);
}

void gtk_notebook_set_show_tabs (GtkNotebook *notebook, gboolean show_tabs)
{
  notebook->show_tabs = show_tabs;
  if (auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook))) { t->tabBar ()->setVisible (show_tabs); t->updateGeometry (); }
}

void gtk_notebook_set_show_border (GtkNotebook *notebook, gboolean show_border)
{
  notebook->show_border = show_border;
  if (auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook))) { t->setDocumentMode (!show_border); auto *tb = dynamic_cast<GtkQtTabBar *> (t->tabBar ()); t->tabBar ()->setExpanding (tb && tb->last_fill); }   /* document mode resets it */
}

void gtk_notebook_set_scrollable (GtkNotebook *notebook, gboolean scrollable)
{
  if (auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook))) t->setUsesScrollButtons (scrollable);
}

void gtk_notebook_set_tab_label_text (GtkNotebook *notebook, GtkWidget *child, const gchar *tab_text)
{
  child->priv->tab_label = gtkqt_str (tab_text);
  if (auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook))) {
    int i = t->indexOf (gtkqt_qw (child));
    if (i >= 0) t->setTabText (i, child->priv->tab_label);
  }
}

void gtk_notebook_set_tab_label (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label)
{
  auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook));
  int i = t ? t->indexOf (gtkqt_qw (child)) : -1;
  if (auto *old = (GtkWidget *) g_object_get_data (G_OBJECT (child), "gtkqt-tab-widget")) {
    if (old == tab_label) return;
    g_object_set_data (G_OBJECT (child), "gtkqt-tab-widget", nullptr);
    if (i >= 0 && t->tabBar ()->tabButton (i, QTabBar::LeftSide) == gtkqt_qw (old))
      t->tabBar ()->setTabButton (i, QTabBar::LeftSide, nullptr);
    gtk_widget_destroy (old);
    g_object_unref (old);
  }
  if (!tab_label) {
    gtk_notebook_set_tab_label_text (notebook, child, nullptr);
    return;
  }
  g_object_ref_sink (tab_label);
  g_object_set_data (G_OBJECT (child), "gtkqt-tab-widget", tab_label);
  if (GTK_IS_LABEL (tab_label)) {
    gtk_notebook_set_tab_label_text (notebook, child, gtk_label_get_text (GTK_LABEL (tab_label)));
  } else if (i >= 0) {
    t->setTabText (i, QString ());
    if (QWidget *tw = gtkqt_qw (tab_label)) {
      t->tabBar ()->setTabButton (i, QTabBar::LeftSide, tw);
      if (tab_label->priv->visible) tw->show ();
      if (auto *tb = dynamic_cast<GtkQtTabBar *> (t->tabBar ())) tb->buttons_changed ();
    }
  }
}

GtkWidget *gtk_notebook_get_tab_label (GtkNotebook *, GtkWidget *child)
{
  return (GtkWidget *) g_object_get_data (G_OBJECT (child), "gtkqt-tab-widget");
}

const gchar *gtk_notebook_get_tab_label_text (GtkNotebook *, GtkWidget *child)
{
  return gtkqt_ret (child, child->priv->tab_label);
}

void gtk_notebook_set_tab_reorderable (GtkNotebook *notebook, GtkWidget *child, gboolean reorderable)
{
  if (child) g_object_set_data (G_OBJECT (child), "gtkqt-reorderable", GINT_TO_POINTER (reorderable ? 1 : 0));
  if (auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook))) t->setMovable (reorderable);
}
gboolean gtk_notebook_get_tab_reorderable (GtkNotebook *, GtkWidget *child)
{
  return child && g_object_get_data (G_OBJECT (child), "gtkqt-reorderable");
}
/* notebooks of one group take each other's detachable tabs */
void gtk_notebook_set_group_name (GtkNotebook *notebook, const gchar *group_name)
{
  g_object_set_data_full (G_OBJECT (notebook), "gtkqt-group-name", g_strdup (group_name), g_free);
}
const gchar *gtk_notebook_get_group_name (GtkNotebook *notebook) { return (const gchar *) g_object_get_data (G_OBJECT (notebook), "gtkqt-group-name"); }
void gtk_notebook_set_tab_detachable (GtkNotebook *, GtkWidget *child, gboolean detachable)
{
  if (child) g_object_set_data (G_OBJECT (child), "gtkqt-detachable", GINT_TO_POINTER (detachable ? 1 : 0));
}
gboolean gtk_notebook_get_tab_detachable (GtkNotebook *, GtkWidget *child)
{
  return child && g_object_get_data (G_OBJECT (child), "gtkqt-detachable");
}
/* removes the page (as a drag out of the notebook does): "page-removed" */
void gtk_notebook_detach_tab (GtkNotebook *notebook, GtkWidget *child)
{
  gtk_container_remove (GTK_CONTAINER (notebook), child);
}
gboolean gtk_notebook_get_show_tabs (GtkNotebook *notebook) { return notebook->show_tabs; }
gboolean gtk_notebook_get_show_border (GtkNotebook *notebook) { return notebook->show_border; }
gboolean gtk_notebook_get_scrollable (GtkNotebook *notebook) { return notebook->scrollable; }
GtkPositionType gtk_notebook_get_tab_pos (GtkNotebook *notebook) { return notebook->tab_pos; }

/* moves the page; position -1 is the end */
void gtk_notebook_reorder_child (GtkNotebook *notebook, GtkWidget *child, gint position)
{
  auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook));
  QWidget *cw = gtkqt_qw (child);
  if (!t || !cw) return;
  int from = t->indexOf (cw);
  int to = position < 0 || position >= t->count () ? t->count () - 1 : position;
  if (from < 0 || from == to) return;
  {
    QSignalBlocker block (t->tabBar ());
    t->tabBar ()->moveTab (from, to);
  }
  g_signal_emit_by_name (notebook, "page-reordered", child, (guint) to);
}

/* a widget beside the tabs (GTK_PACK_START: before them, END: after) */
void gtk_notebook_set_action_widget (GtkNotebook *notebook, GtkWidget *widget, GtkPackType pack_type)
{
  auto *t = gtkqt_q<QTabWidget> (GTK_WIDGET (notebook));
  const char *key = pack_type == GTK_PACK_START ? "gtkqt-action-start" : "gtkqt-action-end";
  auto *old = (GtkWidget *) g_object_get_data (G_OBJECT (notebook), key);
  if (old == widget) return;
  bool vertical = notebook->tab_pos == GTK_POS_LEFT || notebook->tab_pos == GTK_POS_RIGHT;
  Qt::Corner corner = pack_type == GTK_PACK_START ? (vertical ? Qt::TopLeftCorner : Qt::TopLeftCorner)
                      : (vertical ? Qt::BottomLeftCorner : Qt::TopRightCorner);
  if (notebook->tab_pos == GTK_POS_BOTTOM) corner = pack_type == GTK_PACK_START ? Qt::BottomLeftCorner : Qt::BottomRightCorner;
  if (old) {
    if (t) t->setCornerWidget (nullptr, corner);
    if (QWidget *ow = gtkqt_qw (old)) { ow->hide (); ow->setParent (nullptr); }
    old->parent = nullptr;
    g_object_unref (old);
  }
  g_object_set_data (G_OBJECT (notebook), key, widget);
  if (!widget) return;
  g_object_ref_sink (widget);
  widget->parent = GTK_WIDGET (notebook);
  if (t)
    if (QWidget *aw = gtkqt_qw (widget)) {
      t->setCornerWidget (aw, corner);
      aw->setVisible (widget->priv->visible);
    }
}
GtkWidget *gtk_notebook_get_action_widget (GtkNotebook *notebook, GtkPackType pack_type)
{
  return (GtkWidget *) g_object_get_data (G_OBJECT (notebook), pack_type == GTK_PACK_START ? "gtkqt-action-start" : "gtkqt-action-end");
}
}

/* ======================================================================
 * GtkStack / GtkStackSwitcher
 * ====================================================================== */
static QObject *stack_create (GtkWidget *w)
{
  auto *s = new QStackedWidget;
  gtkqt_connect (w, s, &QStackedWidget::currentChanged, [] (GtkWidget *st, int) {
    g_object_notify (G_OBJECT (st), "visible-child");
    g_object_notify (G_OBJECT (st), "visible-child-name");
  });
  return s;
}

static void stack_place (GtkContainer *c, GtkWidget *child)
{
  auto *s = gtkqt_q<QStackedWidget> (GTK_WIDGET (c));
  QWidget *cw = gtkqt_qw (child);
  if (!s || !cw) return;
  s->addWidget (cw);
  g_signal_emit_by_name (c, "gtkqt-pages-changed");
}

static void stack_unplace (GtkContainer *c, GtkWidget *child)
{
  auto *s = gtkqt_q<QStackedWidget> (GTK_WIDGET (c));
  if (QWidget *cw = gtkqt_qw (child)) {
    if (s) s->removeWidget (cw);
    cw->hide ();
    cw->setParent (nullptr);
  }
  g_signal_emit_by_name (c, "gtkqt-pages-changed");
}

G_DEFINE_TYPE (GtkStack, gtk_stack, GTK_TYPE_CONTAINER)
static void gtk_stack_init (GtkStack *) {}
static void gtk_stack_class_init (GtkStackClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), stack_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), stack_place, stack_unplace);
  g_signal_new ("gtkqt-pages-changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_object ("visible-child", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_stack_set_visible_child (GTK_STACK (o), (GtkWidget *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_stack_get_visible_child (GTK_STACK (o))); });
  gtkqt_prop (klass, g_param_spec_string ("visible-child-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_stack_set_visible_child_name (GTK_STACK (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_stack_get_visible_child_name (GTK_STACK (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("transition-type", nullptr, nullptr, gtk_stack_transition_type_get_type (), 0, RW),
              [] (GObject *, const GValue *) {}, nullptr);
}

static void switcher_rebuild (GtkWidget *sw);

G_DEFINE_TYPE (GtkStackSwitcher, gtk_stack_switcher, GTK_TYPE_BOX)
static void gtk_stack_switcher_init (GtkStackSwitcher *) {}
static QObject *switcher_create (GtkWidget *w)
{
  auto *qw = new QWidget;
  auto *l = new QHBoxLayout (qw);
  l->setContentsMargins (0, 0, 0, 0);
  l->setSpacing (0);
  auto *content = new QWidget (qw);   /* GTK children (unusual for a switcher) live here */
  new QBoxLayout (QBoxLayout::LeftToRight, content);
  content->hide ();
  w->priv->content = content;
  return qw;
}

static void gtk_stack_switcher_class_init (GtkStackSwitcherClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), switcher_create);
  gtkqt_prop (klass, g_param_spec_object ("stack", nullptr, nullptr, GTK_TYPE_STACK, RW),
              [] (GObject *o, const GValue *v) { gtk_stack_switcher_set_stack (GTK_STACK_SWITCHER (o), (GtkStack *) g_value_get_object (v)); },
              nullptr);
}

static void switcher_rebuild (GtkWidget *sw)
{
  QWidget *qw = gtkqt_qw (sw);
  auto *stack = (GtkStack *) g_object_get_data (G_OBJECT (sw), "gtkqt-stack");
  if (!qw || !qw->layout ()) return;
  auto *l = qobject_cast<QBoxLayout *> (qw->layout ());
  /* buttons are internal: owned by the switcher QWidget, not GTK children */
  for (QAbstractButton *b : qw->findChildren<QAbstractButton *> (QString (), Qt::FindDirectChildrenOnly)) delete b;
  while (QLayoutItem *it = l->takeAt (0)) delete it;
  if (!stack) return;
  auto *group = qw->findChild<QButtonGroup *> ();
  if (!group) { group = new QButtonGroup (qw); group->setExclusive (true); }
  l->addStretch (1);
  for (GList *c = GTK_WIDGET (stack)->priv->children; c; c = c->next) {
    auto *page = (GtkWidget *) c->data;
    QString title = page->priv->tab_label.isEmpty () ? page->priv->stack_name : page->priv->tab_label;
    auto *b = new QPushButton (title, qw);
    b->setCheckable (true);
    group->addButton (b);
    l->addWidget (b);
    b->setChecked (gtk_stack_get_visible_child (stack) == page);
    GtkStack *st = stack;
    QObject::connect (b, &QPushButton::clicked, b, [st, page] { gtk_stack_set_visible_child (st, page); });
  }
  l->addStretch (1);
}

extern "C" {
GtkWidget *gtk_stack_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_STACK, nullptr); }

void gtk_stack_add_titled (GtkStack *stack, GtkWidget *child, const gchar *name, const gchar *title)
{
  child->priv->stack_name = gtkqt_str (name);
  child->priv->tab_label = gtkqt_str (title);
  gtkqt_container_adopt (GTK_CONTAINER (stack), child);
}

void gtk_stack_add_named (GtkStack *stack, GtkWidget *child, const gchar *name) { gtk_stack_add_titled (stack, child, name, nullptr); }
void gtk_stack_add_child (GtkStack *stack, GtkWidget *child) { gtk_stack_add_titled (stack, child, nullptr, nullptr); }
void gtk_stack_remove (GtkStack *stack, GtkWidget *child) { gtk_container_remove (GTK_CONTAINER (stack), child); }

void gtk_stack_set_visible_child (GtkStack *stack, GtkWidget *child)
{
  if (auto *s = gtkqt_q<QStackedWidget> (GTK_WIDGET (stack)))
    if (QWidget *cw = gtkqt_qw (child)) s->setCurrentWidget (cw);
}

GtkWidget *gtk_stack_get_visible_child (GtkStack *stack)
{
  auto *s = gtkqt_q<QStackedWidget> (GTK_WIDGET (stack));
  return s && s->currentWidget () ? gtkqt_from_qobject (s->currentWidget ()) : nullptr;
}

GtkWidget *gtk_stack_get_child_by_name (GtkStack *stack, const gchar *name)
{
  for (GList *c = GTK_WIDGET (stack)->priv->children; c; c = c->next)
    if (((GtkWidget *) c->data)->priv->stack_name == gtkqt_str (name)) return (GtkWidget *) c->data;
  return nullptr;
}

void gtk_stack_set_visible_child_name (GtkStack *stack, const gchar *name)
{
  if (GtkWidget *c = gtk_stack_get_child_by_name (stack, name)) gtk_stack_set_visible_child (stack, c);
}

const gchar *gtk_stack_get_visible_child_name (GtkStack *stack)
{
  GtkWidget *c = gtk_stack_get_visible_child (stack);
  return c && !c->priv->stack_name.isEmpty () ? gtkqt_ret (GTK_WIDGET (stack), c->priv->stack_name) : nullptr;
}

void gtk_stack_set_transition_type (GtkStack *, GtkStackTransitionType) {}
void gtk_stack_set_transition_duration (GtkStack *, guint) {}

GtkWidget *gtk_stack_switcher_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_STACK_SWITCHER, nullptr); }

void gtk_stack_switcher_set_stack (GtkStackSwitcher *switcher, GtkStack *stack)
{
  GtkWidget *sw = GTK_WIDGET (switcher);
  g_object_set_data (G_OBJECT (sw), "gtkqt-stack", stack);
  if (!stack) { switcher_rebuild (sw); return; }
  auto cb = G_CALLBACK (+[] (GObject *, gpointer sw) { switcher_rebuild ((GtkWidget *) sw); });
  auto cb2 = G_CALLBACK (+[] (GObject *, GParamSpec *, gpointer sw) { switcher_rebuild ((GtkWidget *) sw); });
  g_signal_connect_object (stack, "gtkqt-pages-changed", cb, sw, (GConnectFlags) 0);
  g_signal_connect_object (stack, "notify::visible-child", cb2, sw, (GConnectFlags) 0);
  switcher_rebuild (sw);
}
}

/* ======================================================================
 * GtkScrolledWindow
 * ====================================================================== */
/* GTK's default shadow is GTK_SHADOW_NONE: no frame unless asked for */
struct ScrollData { Qt::ScrollBarPolicy h = Qt::ScrollBarAsNeeded, v = Qt::ScrollBarAsNeeded; bool frame = false;
                    bool h_never = false, v_never = false;   /* GTK_POLICY_NEVER (not EXTERNAL) */
                    bool h_external = false, v_external = false;
                    GtkPolicyType hp = GTK_POLICY_AUTOMATIC, vp = GTK_POLICY_AUTOMATIC;
                    GtkShadowType shadow = GTK_SHADOW_NONE;
                    GtkCornerType placement = GTK_CORNER_TOP_LEFT;
                    bool propagate_w = false, propagate_h = false; };

/* The area around a child that does not scroll itself. With
 * GTK_POLICY_NEVER in a direction, GTK's scrolled window asks for its
 * child's whole size in that direction (GIMP's preference pages are
 * never scrolled sideways and widen the dialog); and it leaves room for
 * the other scroll bar unless that one is never shown. With
 * GTK_POLICY_EXTERNAL its size in that direction does not depend on the
 * child at all (GIMP's dialog headers hold the image name that way). */
class GtkQtScrollArea : public QScrollArea {
public:
  bool h_never = false, v_never = false, h_external = false, v_external = false;
  explicit GtkQtScrollArea (QWidget *parent) : QScrollArea (parent)
  {
    setFocusPolicy (Qt::NoFocus);   /* a GtkScrolledWindow never takes focus; its child may */
    setWidgetResizable (true);
  }
  QSize grown (QSize s) const
  {
    QWidget *c = widget ();
    int f = 2 * frameWidth ();
    if (h_external) s.setWidth (f);
    if (v_external) s.setHeight (f);
    if (!c || (!h_never && !v_never)) return s;
    QSize cm = c->minimumSizeHint ().expandedTo (c->minimumSize ()).expandedTo (QSize (0, 0));
    int sb = style ()->pixelMetric (QStyle::PM_ScrollBarExtent, nullptr, this);
    /* the child's size, not Qt's own minimum for a scroll area */
    if (h_never) s.setWidth (cm.width () + f + (verticalScrollBarPolicy () != Qt::ScrollBarAlwaysOff ? sb : 0));
    if (v_never) s.setHeight (cm.height () + f + (horizontalScrollBarPolicy () != Qt::ScrollBarAlwaysOff ? sb : 0));
    return s;
  }
  QSize minimumSizeHint () const override { return grown (QScrollArea::minimumSizeHint ()); }
  QSize sizeHint () const override { return grown (QScrollArea::sizeHint ()); }
  bool eventFilter (QObject *o, QEvent *e) override
  {
    if (o == widget () && e->type () == QEvent::LayoutRequest && (h_never || v_never || h_external || v_external)) updateGeometry ();
    return QScrollArea::eventFilter (o, e);
  }
};

static ScrollData *scroll_data (GtkWidget *w)
{
  auto *d = static_cast<ScrollData *> (g_object_get_data (G_OBJECT (w), "gtkqt-scroll"));
  if (!d) {
    d = new ScrollData;
    g_object_set_data_full (G_OBJECT (w), "gtkqt-scroll", d, [] (gpointer p) { delete static_cast<ScrollData *> (p); });
  }
  return d;
}

static ScrollData *scroll_data (GtkWidget *w);
static QAbstractScrollArea *scrolled_area (GtkWidget *sw);

/* GTK's natural size for a scrolled window: in a direction it may scroll
 * in, only its frame, the other scroll bar and min-content (in GTK 2 also
 * the child's own size request), unless it propagates the child's natural
 * size; where it never scrolls, the child's size (a tree: its columns).
 * The program's size request, or the box it is in, gives it more */
class GtkQtScrolledBox : public QWidget {
public:
  GtkWidget *sw;
  explicit GtkQtScrolledBox (GtkWidget *w) : sw (w) {}
  QSize sizeHint () const override
  {
    QSize s = QWidget::sizeHint ();
    QAbstractScrollArea *a = sw ? scrolled_area (sw) : nullptr;
    if (!a || sw->priv->destroyed) return s;
    ScrollData *d = scroll_data (sw);
    int f = 2 * a->frameWidth ();
    int sb = a->style ()->pixelMetric (QStyle::PM_ScrollBarExtent, nullptr, a);
    /* GTK 2: the child's own gtk_widget_set_size_request, not its requisition */
    QSize req;
    if (gtkqt_api <= 2 && GTK_BIN (sw)->child) {
      gint rw = -1, rh = -1;
      gtk_widget_get_size_request (GTK_BIN (sw)->child, &rw, &rh);
      req = QSize (qMax (0, rw), qMax (0, rh));
    }
    auto *iv = qobject_cast<QAbstractItemView *> (a);
    if (d->h_never) {
      if (iv && iv->minimumWidth () > 0) s.setWidth (iv->minimumWidth ());
    } else if (!d->h_external && !d->propagate_w) {
      s.setWidth (f + qMax (d->v != Qt::ScrollBarAlwaysOff ? sb : 0, req.width ()));
    }
    if (!d->v_never && !d->v_external && !d->propagate_h)
      s.setHeight (f + qMax (d->h != Qt::ScrollBarAlwaysOff ? sb : 0, req.height ()));
    return s.expandedTo (minimumSize ());
  }
};

static QObject *scrolled_create (GtkWidget *w)
{
  auto *qw = new GtkQtScrolledBox (w);
  auto *l = new QVBoxLayout (qw);
  l->setContentsMargins (0, 0, 0, 0);
  return qw;
}

static QAbstractScrollArea *scrolled_area (GtkWidget *sw)
{
  QWidget *qw = gtkqt_qw (sw);
  return qw ? qw->findChild<QAbstractScrollArea *> (QString (), Qt::FindDirectChildrenOnly) : nullptr;
}

/* A tree or list view that never scrolls sideways is as wide as its
 * columns (GIMP's preference categories) */
namespace {
class ItemViewWidth : public QObject {
public:
  QAbstractItemView *view;
  bool pending = false;
  explicit ItemViewWidth (QAbstractItemView *v) : QObject (v), view (v) { v->installEventFilter (this); }
  void schedule ()
  {
    if (pending) return;
    pending = true;
    QTimer::singleShot (0, this, [this] { pending = false; apply (); });
  }
  void apply ()
  {
    int w = 0;
    if (auto *tv = qobject_cast<QTreeView *> (view)) {
      for (int i = 0; tv->model () && i < tv->model ()->columnCount (tv->rootIndex ()); i++)
        if (!tv->isColumnHidden (i)) w += qMax (static_cast<QAbstractItemView *> (tv)->sizeHintForColumn (i), tv->header ()->isHidden () ? 0 : tv->header ()->sectionSizeHint (i));
    } else {
      w = view->sizeHintForColumn (0);
    }
    if (w <= 0) return;
    w += 2 * view->frameWidth ();
    if (view->verticalScrollBarPolicy () != Qt::ScrollBarAlwaysOff)
      w += view->style ()->pixelMetric (QStyle::PM_ScrollBarExtent, nullptr, view);
    if (view->minimumWidth () != w) view->setMinimumWidth (w);
  }
  bool eventFilter (QObject *, QEvent *e) override
  {
    if (e->type () == QEvent::Show || e->type () == QEvent::LayoutRequest || e->type () == QEvent::FontChange) schedule ();
    return false;
  }
};
}

static void scrolled_item_view_never (QAbstractItemView *iv, bool never)
{
  /* (no Q_OBJECT, so findChild can't tell it apart: kept in a property) */
  auto *iw = static_cast<ItemViewWidth *> (iv->property ("_gtkqt_never_width").value<QObject *> ());
  if (!never) {
    if (iw) { iv->setProperty ("_gtkqt_never_width", QVariant ()); delete iw; iv->setMinimumWidth (0); }
    return;
  }
  if (!iw) {
    iw = new ItemViewWidth (iv);
    iv->setProperty ("_gtkqt_never_width", QVariant::fromValue<QObject *> (iw));
    auto again = [iw] { iw->schedule (); };
    if (auto *tv = qobject_cast<QTreeView *> (iv)) {
      QObject::connect (tv, &QTreeView::expanded, iw, again);
      QObject::connect (tv, &QTreeView::collapsed, iw, again);
    }
    if (iv->model ()) {
      QObject::connect (iv->model (), &QAbstractItemModel::rowsInserted, iw, again);
      QObject::connect (iv->model (), &QAbstractItemModel::dataChanged, iw, again);
      QObject::connect (iv->model (), &QAbstractItemModel::modelReset, iw, again);
    }
  }
  iw->schedule ();
}

static void scrolled_apply (GtkWidget *sw)
{
  ScrollData *d = scroll_data (sw);
  if (QAbstractScrollArea *a = scrolled_area (sw)) {
    a->setHorizontalScrollBarPolicy (d->h);
    a->setVerticalScrollBarPolicy (d->v);
    if (auto *ga = dynamic_cast<GtkQtScrollArea *> (a)) {
      ga->h_never = d->h_never;
      ga->v_never = d->v_never;
      ga->h_external = d->h_external;
      ga->v_external = d->v_external;
      ga->updateGeometry ();
    } else if (auto *iv = qobject_cast<QAbstractItemView *> (a)) {
      scrolled_item_view_never (iv, d->h_never);
    }
    a->setFrameShape (d->frame ? QFrame::StyledPanel : QFrame::NoFrame);
    /* content in a right corner puts the vertical scroll bar on the left:
       the area is laid out right to left, its contents and the horizontal
       bar keep left to right */
    bool left = d->placement == GTK_CORNER_TOP_RIGHT || d->placement == GTK_CORNER_BOTTOM_RIGHT;
    a->setLayoutDirection (left ? Qt::RightToLeft : Qt::LeftToRight);
    a->viewport ()->setLayoutDirection (Qt::LeftToRight);
    a->horizontalScrollBar ()->setLayoutDirection (Qt::LeftToRight);
    if (auto *sa = qobject_cast<QScrollArea *> (a))
      if (sa->widget ()) sa->widget ()->setLayoutDirection (Qt::LeftToRight);
  }
}

/* GTK's scrolled window has its scroll bars before it has a child: an
 * empty area stands in until one is added */
static QScrollArea *scrolled_placeholder (QWidget *qw)
{
  for (QObject *o : qw->children ())
    if (auto *sa = qobject_cast<QScrollArea *> (o))
      if (sa->property ("gtkqt-placeholder").toBool ()) return sa;
  return nullptr;
}

static void scrolled_place (GtkContainer *c, GtkWidget *child)
{
  QWidget *qw = gtkqt_qw (GTK_WIDGET (c)), *cw = gtkqt_qw (child);
  if (!qw || !cw) return;
  QScrollArea *ph = scrolled_placeholder (qw);
  if (auto *ca = qobject_cast<QAbstractScrollArea *> (cw)) {
    qw->layout ()->addWidget (cw);   /* already scrollable (text view, tree view) */
    if (ph) {
      /* what the program set on the stand-in's bars carries over */
      ca->verticalScrollBar ()->setFocusPolicy (ph->verticalScrollBar ()->focusPolicy ());
      ca->horizontalScrollBar ()->setFocusPolicy (ph->horizontalScrollBar ()->focusPolicy ());
      delete ph;
    }
  } else if (ph) {
    ph->setProperty ("gtkqt-placeholder", false);
    ph->setWidget (cw);
  } else {
    auto *area = new GtkQtScrollArea (qw);
    area->setWidget (cw);
    qw->layout ()->addWidget (area);
  }
  scrolled_apply (GTK_WIDGET (c));
}

static void scrolled_unplace (GtkContainer *c, GtkWidget *child)
{
  QWidget *cw = gtkqt_qw (child);
  QAbstractScrollArea *a = scrolled_area (GTK_WIDGET (c));
  if (auto *sa = qobject_cast<QScrollArea *> (a)) {
    if (sa->widget () == cw) sa->takeWidget ();
    delete sa;
  }
  if (cw) { cw->hide (); cw->setParent (nullptr); }
}

/* the "scroll-child" key binding signal: moves the adjustment by a step
   or a page, or to an end */
static gboolean scrolled_scroll_child (GtkScrolledWindow *sw, GtkScrollType scroll, gboolean horizontal)
{
  GtkAdjustment *adj = horizontal ? gtk_scrolled_window_get_hadjustment (sw) : gtk_scrolled_window_get_vadjustment (sw);
  if (!adj) return FALSE;
  double v = adj->value;
  switch (scroll) {
  case GTK_SCROLL_STEP_BACKWARD: case GTK_SCROLL_STEP_UP: case GTK_SCROLL_STEP_LEFT: v -= adj->step_increment; break;
  case GTK_SCROLL_STEP_FORWARD: case GTK_SCROLL_STEP_DOWN: case GTK_SCROLL_STEP_RIGHT: v += adj->step_increment; break;
  case GTK_SCROLL_PAGE_BACKWARD: case GTK_SCROLL_PAGE_UP: case GTK_SCROLL_PAGE_LEFT: v -= adj->page_increment; break;
  case GTK_SCROLL_PAGE_FORWARD: case GTK_SCROLL_PAGE_DOWN: case GTK_SCROLL_PAGE_RIGHT: v += adj->page_increment; break;
  case GTK_SCROLL_START: v = adj->lower; break;
  case GTK_SCROLL_END: v = adj->upper; break;
  default: return FALSE;
  }
  gtk_adjustment_set_value (adj, CLAMP (v, adj->lower, adj->upper - adj->page_size));
  return TRUE;
}

G_DEFINE_TYPE (GtkScrolledWindow, gtk_scrolled_window, GTK_TYPE_BIN)
static void gtk_scrolled_window_init (GtkScrolledWindow *s) { gtk_widget_set_has_window (GTK_WIDGET (s), FALSE); }
static void gtk_scrolled_window_class_init (GtkScrolledWindowClass *klass)
{
  klass->scrollbar_spacing = -1;
  g_signal_new_class_handler ("scroll-child", G_TYPE_FROM_CLASS (klass), (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION),
                              G_CALLBACK (scrolled_scroll_child), nullptr, nullptr, nullptr,
                              G_TYPE_BOOLEAN, 2, gtk_scroll_type_get_type (), G_TYPE_BOOLEAN);
  gtkqt_prop (klass, g_param_spec_enum ("window-placement", nullptr, nullptr, gtk_corner_type_get_type (), GTK_CORNER_TOP_LEFT, RW),
              [] (GObject *o, const GValue *v) { gtk_scrolled_window_set_placement (GTK_SCROLLED_WINDOW (o), (GtkCornerType) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_scrolled_window_get_placement (GTK_SCROLLED_WINDOW (o))); });
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), scrolled_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), scrolled_place, scrolled_unplace);
  gtkqt_prop (klass, g_param_spec_enum ("hscrollbar-policy", nullptr, nullptr, gtk_policy_type_get_type (), GTK_POLICY_AUTOMATIC, RW),
              [] (GObject *o, const GValue *v) { auto *d = scroll_data (GTK_WIDGET (o));
                gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (o), (GtkPolicyType) g_value_get_enum (v), d->vp); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, scroll_data (GTK_WIDGET (o))->hp); });
  gtkqt_prop (klass, g_param_spec_enum ("vscrollbar-policy", nullptr, nullptr, gtk_policy_type_get_type (), GTK_POLICY_AUTOMATIC, RW),
              [] (GObject *o, const GValue *v) { auto *d = scroll_data (GTK_WIDGET (o));
                gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (o), d->hp,
                  (GtkPolicyType) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, scroll_data (GTK_WIDGET (o))->vp); });
  gtkqt_prop (klass, g_param_spec_enum ("shadow-type", nullptr, nullptr, gtk_shadow_type_get_type (), GTK_SHADOW_NONE, RW),
              [] (GObject *o, const GValue *v) { gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (o), (GtkShadowType) g_value_get_enum (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("has-frame", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_scrolled_window_set_has_frame (GTK_SCROLLED_WINDOW (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("min-content-height", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_scrolled_window_set_min_content_height (GTK_SCROLLED_WINDOW (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("propagate-natural-width", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_scrolled_window_set_propagate_natural_width (GTK_SCROLLED_WINDOW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_scrolled_window_get_propagate_natural_width (GTK_SCROLLED_WINDOW (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("propagate-natural-height", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_scrolled_window_set_propagate_natural_height (GTK_SCROLLED_WINDOW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_scrolled_window_get_propagate_natural_height (GTK_SCROLLED_WINDOW (o))); });
  gtkqt_prop (klass, g_param_spec_int ("min-content-width", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_scrolled_window_set_min_content_width (GTK_SCROLLED_WINDOW (o), g_value_get_int (v)); }, nullptr);
}

extern "C" {
GtkWidget *gtk_scrolled_window_new (GtkAdjustment *, GtkAdjustment *)
{
  return (GtkWidget *) g_object_new (GTK_TYPE_SCROLLED_WINDOW, nullptr);
}

void gtk_scrolled_window_set_policy (GtkScrolledWindow *sw, GtkPolicyType h, GtkPolicyType v)
{
  auto conv = [] (GtkPolicyType p) {
    return p == GTK_POLICY_ALWAYS ? Qt::ScrollBarAlwaysOn : p == GTK_POLICY_NEVER || p == GTK_POLICY_EXTERNAL
           ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded;
  };
  ScrollData *d = scroll_data (GTK_WIDGET (sw));
  d->h = conv (h);
  d->v = conv (v);
  d->h_never = h == GTK_POLICY_NEVER;
  d->v_never = v == GTK_POLICY_NEVER;
  d->h_external = h == GTK_POLICY_EXTERNAL;
  d->v_external = v == GTK_POLICY_EXTERNAL;
  d->hp = h;
  d->vp = v;
  scrolled_apply (GTK_WIDGET (sw));
}

void gtk_scrolled_window_set_shadow_type (GtkScrolledWindow *sw, GtkShadowType type)
{
  scroll_data (GTK_WIDGET (sw))->frame = type != GTK_SHADOW_NONE;
  scroll_data (GTK_WIDGET (sw))->shadow = type;
  scrolled_apply (GTK_WIDGET (sw));
}

void gtk_scrolled_window_set_has_frame (GtkScrolledWindow *sw, gboolean has_frame)
{
  scroll_data (GTK_WIDGET (sw))->frame = has_frame;
  scrolled_apply (GTK_WIDGET (sw));
}

void gtk_scrolled_window_add_with_viewport (GtkScrolledWindow *sw, GtkWidget *child)
{
  gtk_container_add (GTK_CONTAINER (sw), child);
}

void gtk_scrolled_window_set_child (GtkScrolledWindow *sw, GtkWidget *child)
{
  if (GtkWidget *old = GTK_BIN (sw)->child) gtk_container_remove (GTK_CONTAINER (sw), old);
  if (child) gtk_container_add (GTK_CONTAINER (sw), child);
}

GtkWidget *gtk_scrolled_window_get_child (GtkScrolledWindow *sw) { return GTK_BIN (sw)->child; }
void gtk_scrolled_window_set_min_content_width (GtkScrolledWindow *sw, gint width)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (sw))) qw->setMinimumWidth (qMax (0, width));
}
void gtk_scrolled_window_set_min_content_height (GtkScrolledWindow *sw, gint height)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (sw))) qw->setMinimumHeight (qMax (0, height));
}
void gtk_scrolled_window_set_propagate_natural_height (GtkScrolledWindow *sw, gboolean propagate)
{
  scroll_data (GTK_WIDGET (sw))->propagate_h = propagate;
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (sw))) qw->updateGeometry ();
}
void gtk_scrolled_window_set_propagate_natural_width (GtkScrolledWindow *sw, gboolean propagate)
{
  scroll_data (GTK_WIDGET (sw))->propagate_w = propagate;
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (sw))) qw->updateGeometry ();
}
gboolean gtk_scrolled_window_get_propagate_natural_height (GtkScrolledWindow *sw) { return scroll_data (GTK_WIDGET (sw))->propagate_h; }
gboolean gtk_scrolled_window_get_propagate_natural_width (GtkScrolledWindow *sw) { return scroll_data (GTK_WIDGET (sw))->propagate_w; }

void gtk_scrolled_window_set_placement (GtkScrolledWindow *sw, GtkCornerType placement)
{
  scroll_data (GTK_WIDGET (sw))->placement = placement;
  scrolled_apply (GTK_WIDGET (sw));
}
GtkCornerType gtk_scrolled_window_get_placement (GtkScrolledWindow *sw) { return scroll_data (GTK_WIDGET (sw))->placement; }
void gtk_scrolled_window_unset_placement (GtkScrolledWindow *sw) { gtk_scrolled_window_set_placement (sw, GTK_CORNER_TOP_LEFT); }

/* the scroll bars are GtkScrollbar widgets on the area's own QScrollBars,
   sharing the window's adjustments */
static GtkWidget *scrolled_bar (GtkScrolledWindow *sw, bool vertical)
{
  QAbstractScrollArea *a = scrolled_area (GTK_WIDGET (sw));
  if (!a) {
    QWidget *qw = gtkqt_qw (GTK_WIDGET (sw));
    if (!qw) return nullptr;
    auto *ph = new GtkQtScrollArea (qw);
    ph->setProperty ("gtkqt-placeholder", true);
    qw->layout ()->addWidget (ph);
    scrolled_apply (GTK_WIDGET (sw));
    a = ph;
  }
  QScrollBar *sb = vertical ? a->verticalScrollBar () : a->horizontalScrollBar ();
  GtkAdjustment *adj = vertical ? gtk_scrolled_window_get_vadjustment (sw) : gtk_scrolled_window_get_hadjustment (sw);
  return gtkqt_scrollbar_wrap (sb, adj, GTK_WIDGET (sw));
}
/* overlay scroll bars are the style's business (Qt styles that have them
 * use transient bars); kept for the program */
void gtk_scrolled_window_set_overlay_scrolling (GtkScrolledWindow *sw, gboolean overlay)
{
  g_object_set_data (G_OBJECT (sw), "gtkqt-no-overlay", GINT_TO_POINTER (!overlay));
}
gboolean gtk_scrolled_window_get_overlay_scrolling (GtkScrolledWindow *sw) { return !g_object_get_data (G_OBJECT (sw), "gtkqt-no-overlay"); }
GtkWidget *gtk_scrolled_window_get_hscrollbar (GtkScrolledWindow *sw) { return scrolled_bar (sw, false); }
GtkWidget *gtk_scrolled_window_get_vscrollbar (GtkScrolledWindow *sw) { return scrolled_bar (sw, true); }
}

/* ======================================================================
 * GtkExpander
 * ====================================================================== */
static QObject *expander_create (GtkWidget *w)
{
  auto *qw = new QWidget;
  auto *l = new QVBoxLayout (qw);
  l->setContentsMargins (0, 0, 0, 0);
  /* the header: the arrow button (with the label text), then a label
   * widget when the program gives one */
  auto *header = new QWidget (qw);
  header->setObjectName (QStringLiteral ("gtkqt-expander-header"));
  auto *hl = new QHBoxLayout (header);
  hl->setContentsMargins (0, 0, 0, 0);
  hl->setSpacing (2);
  auto *btn = new QToolButton (header);
  btn->setToolButtonStyle (Qt::ToolButtonTextBesideIcon);
  btn->setArrowType (Qt::RightArrow);
  btn->setCheckable (true);
  btn->setAutoRaise (true);
  hl->addWidget (btn, 0);
  hl->addStretch (1);
  l->addWidget (header, 0);
  auto *content = new QWidget (qw);
  auto *cl = new QVBoxLayout (content);
  cl->setContentsMargins (12, 0, 0, 0);
  content->hide ();
  l->addWidget (content, 1);
  w->priv->inner = btn;
  w->priv->content = content;
  gtkqt_connect (w, btn, &QToolButton::toggled, [] (GtkWidget *e, bool on) {
    auto *b = gtkqt_inner<QToolButton> (e);
    b->setArrowType (on ? Qt::DownArrow : Qt::RightArrow);
    gtkqt_content (e)->setVisible (on);
    g_signal_emit_by_name (e, "activate");
    g_object_notify (G_OBJECT (e), "expanded");
  });
  return qw;
}

G_DEFINE_TYPE (GtkExpander, gtk_expander, GTK_TYPE_BIN)
static void gtk_expander_init (GtkExpander *e) { gtk_widget_set_has_window (GTK_WIDGET (e), FALSE); }
/* the label widget is a child too, as in GTK (show_all reaches it) */
static void expander_forall (GtkContainer *c, gboolean include_internals, GtkCallback cb, gpointer data)
{
  GTK_CONTAINER_CLASS (gtk_expander_parent_class)->forall (c, include_internals, cb, data);
  if (auto *lw = (GtkWidget *) g_object_get_data (G_OBJECT (c), "gtkqt-label-widget")) cb (lw, data);
}

static void gtk_expander_class_init (GtkExpanderClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), expander_create);
  GTK_CONTAINER_CLASS (klass)->forall = expander_forall;
  g_signal_new ("activate", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_boolean ("expanded", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_expander_set_expanded (GTK_EXPANDER (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_expander_get_expanded (GTK_EXPANDER (o))); });
  gtkqt_prop (klass, g_param_spec_string ("label", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_expander_set_label (GTK_EXPANDER (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_expander_get_label (GTK_EXPANDER (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("use-markup", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_expander_set_use_markup (GTK_EXPANDER (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_expander_get_use_markup (GTK_EXPANDER (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("use-underline", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_expander_set_use_underline (GTK_EXPANDER (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_expander_get_use_underline (GTK_EXPANDER (o))); });
}

/* the label text: on the arrow button as plain text, or with use-markup in
 * a GtkLabel of the expander's own as its label widget (as GTK does) */
static void expander_apply_label (GtkExpander *e)
{
  GObject *o = G_OBJECT (e);
  const char *text = (const char *) g_object_get_data (o, "gtkqt-label-text");
  bool markup = g_object_get_data (o, "gtkqt-use-markup"), underline = g_object_get_data (o, "gtkqt-use-underline");
  auto *lw = gtk_expander_get_label_widget (e);
  bool internal = lw && g_object_get_data (G_OBJECT (lw), "gtkqt-expander-label");
  if (markup && text) {
    if (!internal) {
      lw = gtk_label_new (nullptr);
      g_object_set_data (G_OBJECT (lw), "gtkqt-expander-label", GINT_TO_POINTER (1));
      gtk_widget_show (lw);
      gtk_expander_set_label_widget (e, lw);
    }
    if (underline) gtk_label_set_markup_with_mnemonic (GTK_LABEL (lw), text);
    else gtk_label_set_markup (GTK_LABEL (lw), text);
    if (auto *b = gtkqt_inner<QToolButton> (GTK_WIDGET (e))) b->setText (QString ());
    return;
  }
  if (internal) gtk_expander_set_label_widget (e, nullptr);
  if (auto *b = gtkqt_inner<QToolButton> (GTK_WIDGET (e)))
    b->setText (underline ? gtkqt_mnemonic (text) : gtkqt_str (text).replace (QLatin1Char ('&'), QLatin1String ("&&")));
}

extern "C" {
GtkWidget *gtk_expander_new (const gchar *label)
{
  return (GtkWidget *) g_object_new (GTK_TYPE_EXPANDER, "label", label, nullptr);
}
void gtk_expander_set_expanded (GtkExpander *e, gboolean expanded)
{
  if (auto *b = gtkqt_inner<QToolButton> (GTK_WIDGET (e))) b->setChecked (expanded);
}
gboolean gtk_expander_get_expanded (GtkExpander *e)
{
  auto *b = gtkqt_inner<QToolButton> (GTK_WIDGET (e));
  return b && b->isChecked ();
}
GtkWidget *gtk_expander_new_with_mnemonic (const gchar *label)
{
  return (GtkWidget *) g_object_new (GTK_TYPE_EXPANDER, "use-underline", TRUE, "label", label, nullptr);
}

void gtk_expander_set_label (GtkExpander *e, const gchar *label)
{
  auto *lw = gtk_expander_get_label_widget (e);
  if (lw && !g_object_get_data (G_OBJECT (lw), "gtkqt-expander-label")) gtk_expander_set_label_widget (e, nullptr);
  g_object_set_data_full (G_OBJECT (e), "gtkqt-label-text", g_strdup (label), g_free);
  expander_apply_label (e);
}

const gchar *gtk_expander_get_label (GtkExpander *e)
{
  return (const gchar *) g_object_get_data (G_OBJECT (e), "gtkqt-label-text");
}

void gtk_expander_set_use_markup (GtkExpander *e, gboolean use_markup)
{
  g_object_set_data (G_OBJECT (e), "gtkqt-use-markup", GINT_TO_POINTER (use_markup ? 1 : 0));
  expander_apply_label (e);
}
gboolean gtk_expander_get_use_markup (GtkExpander *e) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (e), "gtkqt-use-markup")); }
void gtk_expander_set_use_underline (GtkExpander *e, gboolean use_underline)
{
  g_object_set_data (G_OBJECT (e), "gtkqt-use-underline", GINT_TO_POINTER (use_underline ? 1 : 0));
  expander_apply_label (e);
}
gboolean gtk_expander_get_use_underline (GtkExpander *e) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (e), "gtkqt-use-underline")); }

/* the label widget goes beside the arrow; it is the expander's child in
 * GTK's sense (parent set), not the bin's child */
void gtk_expander_set_label_widget (GtkExpander *e, GtkWidget *label_widget)
{
  GtkWidget *w = GTK_WIDGET (e);
  auto *old = (GtkWidget *) g_object_get_data (G_OBJECT (e), "gtkqt-label-widget");
  if (old == label_widget) return;
  auto *b = gtkqt_inner<QToolButton> (w);
  if (old) {
    if (QWidget *oq = gtkqt_qw (old)) { oq->hide (); oq->setParent (nullptr); }
    old->parent = nullptr;
    g_object_set_data (G_OBJECT (e), "gtkqt-label-widget", nullptr);
    g_object_unref (old);
  }
  if (!label_widget) return;
  g_object_ref_sink (label_widget);
  label_widget->parent = w;
  g_object_set_data (G_OBJECT (e), "gtkqt-label-widget", label_widget);
  if (b) b->setText (QString ());
  if (QWidget *lq = gtkqt_qw (label_widget))
    if (b && b->parentWidget ()) {
      auto *hl = static_cast<QHBoxLayout *> (b->parentWidget ()->layout ());
      hl->insertWidget (1, lq, g_object_get_data (G_OBJECT (e), "gtkqt-label-fill") ? 1 : 0);
    }
  gtkqt_sync_visible (label_widget);
}

GtkWidget *gtk_expander_get_label_widget (GtkExpander *e) { return (GtkWidget *) g_object_get_data (G_OBJECT (e), "gtkqt-label-widget"); }

void gtk_expander_set_label_fill (GtkExpander *e, gboolean fill)
{
  g_object_set_data (G_OBJECT (e), "gtkqt-label-fill", GINT_TO_POINTER (fill));
  auto *lw = gtk_expander_get_label_widget (e);
  auto *b = gtkqt_inner<QToolButton> (GTK_WIDGET (e));
  if (lw && b && b->parentWidget ())
    if (QWidget *lq = gtkqt_qw (lw)) static_cast<QHBoxLayout *> (b->parentWidget ()->layout ())->setStretchFactor (lq, fill ? 1 : 0);
}
gboolean gtk_expander_get_label_fill (GtkExpander *e) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (e), "gtkqt-label-fill")); }

/* the toplevel grows and shrinks with the expander */
void gtk_expander_set_resize_toplevel (GtkExpander *e, gboolean resize)
{
  g_object_set_data (G_OBJECT (e), "gtkqt-resize-toplevel", GINT_TO_POINTER (resize));
  if (auto *b = gtkqt_inner<QToolButton> (GTK_WIDGET (e))) {
    if (!resize) return;
    if (b->property ("_gtkqt_resize_hooked").toBool ()) return;
    b->setProperty ("_gtkqt_resize_hooked", true);
    GtkWidget *w = GTK_WIDGET (e);
    QObject::connect (b, &QToolButton::toggled, b, [w] {
      if (!g_object_get_data (G_OBJECT (w), "gtkqt-resize-toplevel")) return;
      if (QWidget *top = gtkqt_qw (gtk_widget_get_toplevel (w)); top && top->isWindow ())
        QTimer::singleShot (0, top, [top] { top->adjustSize (); });
    });
  }
}
gboolean gtk_expander_get_resize_toplevel (GtkExpander *e) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (e), "gtkqt-resize-toplevel")); }

void gtk_expander_set_child (GtkExpander *e, GtkWidget *child)
{
  if (GtkWidget *old = GTK_BIN (e)->child) gtk_container_remove (GTK_CONTAINER (e), old);
  if (child) gtk_container_add (GTK_CONTAINER (e), child);
}
}

/* ======================================================================
 * GtkHeaderBar
 * ====================================================================== */
static QObject *headerbar_create (GtkWidget *w)
{
  auto *qw = new QFrame;
  qw->setFrameShape (QFrame::StyledPanel);
  qw->setAutoFillBackground (true);
  auto *l = new QHBoxLayout (qw);
  l->setContentsMargins (6, 4, 6, 4);
  auto *start = new QWidget (qw), *end = new QWidget (qw);
  auto *sl = new QHBoxLayout (start), *el = new QHBoxLayout (end);
  sl->setContentsMargins (0, 0, 0, 0);
  el->setContentsMargins (0, 0, 0, 0);
  el->setDirection (QBoxLayout::RightToLeft);
  auto *title = new QLabel (qw);
  QFont f = title->font ();
  f.setBold (true);
  title->setFont (f);
  title->setAlignment (Qt::AlignCenter);
  l->addWidget (start);
  l->addWidget (title, 1);
  l->addWidget (end);
  start->setObjectName ("start");
  end->setObjectName ("end");
  w->priv->inner = title;
  return qw;
}

static void headerbar_place (GtkContainer *c, GtkWidget *child)
{
  QWidget *qw = gtkqt_qw (GTK_WIDGET (c)), *cw = gtkqt_qw (child);
  if (!qw || !cw) return;
  if (child->priv->stack_name == "title") {
    auto *l = static_cast<QHBoxLayout *> (qw->layout ());
    if (auto *title = gtkqt_inner<QLabel> (GTK_WIDGET (c))) title->hide ();
    l->insertWidget (2, cw, 1, Qt::AlignCenter);
    return;
  }
  QWidget *side = qw->findChild<QWidget *> (child->priv->pack_type == GTK_PACK_END ? "end" : "start");
  side->layout ()->addWidget (cw);
}

G_DEFINE_TYPE (GtkHeaderBar, gtk_header_bar, GTK_TYPE_CONTAINER)
static void gtk_header_bar_init (GtkHeaderBar *) {}
static void gtk_header_bar_class_init (GtkHeaderBarClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), headerbar_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), headerbar_place, gtkqt_bin_unplace_simple);
  gtkqt_prop (klass, g_param_spec_string ("title", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_header_bar_set_title (GTK_HEADER_BAR (o), g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("show-close-button", nullptr, nullptr, FALSE, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("show-title-buttons", nullptr, nullptr, TRUE, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_object ("title-widget", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_header_bar_set_title_widget (GTK_HEADER_BAR (o), (GtkWidget *) g_value_get_object (v)); }, nullptr);
}

extern "C" {
GtkWidget *gtk_header_bar_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_HEADER_BAR, nullptr); }
void gtk_header_bar_pack_start (GtkHeaderBar *bar, GtkWidget *child)
{
  child->priv->pack_type = GTK_PACK_START;
  gtkqt_container_adopt (GTK_CONTAINER (bar), child);
}
void gtk_header_bar_pack_end (GtkHeaderBar *bar, GtkWidget *child)
{
  child->priv->pack_type = GTK_PACK_END;
  gtkqt_container_adopt (GTK_CONTAINER (bar), child);
}
void gtk_header_bar_set_title (GtkHeaderBar *bar, const gchar *title)
{
  if (auto *l = gtkqt_inner<QLabel> (GTK_WIDGET (bar))) l->setText (gtkqt_str (title));
  if (GTK_WIDGET (bar)->parent && GTK_IS_WINDOW (GTK_WIDGET (bar)->parent))
    gtk_window_set_title (GTK_WINDOW (GTK_WIDGET (bar)->parent), title);
}
void gtk_header_bar_set_subtitle (GtkHeaderBar *bar, const gchar *subtitle)
{
  if (auto *l = gtkqt_inner<QLabel> (GTK_WIDGET (bar))) {
    QString t = l->text ().section ('\n', 0, 0);
    l->setText (subtitle ? t + "\n" + gtkqt_str (subtitle) : t);
  }
}
void gtk_header_bar_set_title_widget (GtkHeaderBar *bar, GtkWidget *title_widget)
{
  if (!title_widget) return;
  title_widget->priv->stack_name = "title";
  gtkqt_container_adopt (GTK_CONTAINER (bar), title_widget);
}
/* the window's own frame has the buttons; the settings are kept for programs */
void gtk_header_bar_set_show_close_button (GtkHeaderBar *bar, gboolean setting)
{
  g_object_set_data (G_OBJECT (bar), "gtkqt-show-close", GINT_TO_POINTER (setting ? 1 : 0));
}
gboolean gtk_header_bar_get_show_close_button (GtkHeaderBar *bar)
{
  return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (bar), "gtkqt-show-close")) != 0;
}
void gtk_header_bar_set_decoration_layout (GtkHeaderBar *bar, const gchar *layout)
{
  g_object_set_data_full (G_OBJECT (bar), "gtkqt-decoration-layout", g_strdup (layout), g_free);
}
const gchar *gtk_header_bar_get_decoration_layout (GtkHeaderBar *bar)
{
  return (const gchar *) g_object_get_data (G_OBJECT (bar), "gtkqt-decoration-layout");
}
void gtk_header_bar_set_has_subtitle (GtkHeaderBar *bar, gboolean setting)
{
  g_object_set_data (G_OBJECT (bar), "gtkqt-no-subtitle", GINT_TO_POINTER (!setting));
}
gboolean gtk_header_bar_get_has_subtitle (GtkHeaderBar *bar) { return !g_object_get_data (G_OBJECT (bar), "gtkqt-no-subtitle"); }
void gtk_header_bar_set_show_title_buttons (GtkHeaderBar *, gboolean) {}
}

/* ======================================================================
 * GtkSeparator
 * ====================================================================== */
static QObject *separator_create (GtkWidget *)
{
  auto *f = new QFrame;
  f->setFrameShape (QFrame::HLine);
  f->setFrameShadow (QFrame::Sunken);
  return f;
}

G_DEFINE_TYPE (GtkSeparator, gtk_separator, GTK_TYPE_WIDGET)
static void gtk_separator_init (GtkSeparator *s) { gtk_widget_set_has_window (GTK_WIDGET (s), FALSE); }
static void gtk_separator_class_init (GtkSeparatorClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), separator_create);
  gtkqt_prop (klass, g_param_spec_enum ("orientation", nullptr, nullptr, gtk_orientation_get_type (), GTK_ORIENTATION_HORIZONTAL, RW),
              [] (GObject *o, const GValue *v) { gtk_orientable_set_orientation ((GtkOrientable *) o, (GtkOrientation) g_value_get_enum (v)); }, nullptr);
}

extern "C" {
GtkWidget *gtk_separator_new (GtkOrientation orientation)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_SEPARATOR, nullptr);
  gtk_orientable_set_orientation ((GtkOrientable *) w, orientation);
  return w;
}
GtkWidget *gtk_hseparator_new (void) { return gtk_separator_new (GTK_ORIENTATION_HORIZONTAL); }
GtkWidget *gtk_vseparator_new (void) { return gtk_separator_new (GTK_ORIENTATION_VERTICAL); }
}

/* ======================================================================
 * GtkStatusbar: GTK 3's own structure, which programs rearrange: a
 * horizontal box holding a frame (no shadow) holding the message area (a
 * box) holding the message label
 * ====================================================================== */
struct StatusMsg { guint ctx, id; QString text; };
struct StatusData { QList<StatusMsg> stack; QStringList contexts; guint next_id = 1; GtkWidget *label = nullptr, *message_area = nullptr; };

static QObject *statusbar_create (GtkWidget *w)
{
  QObject *o = box_create (w);
  if (auto *qw = qobject_cast<QWidget *> (o))
    if (QLayout *l = qw->layout ()) l->setContentsMargins (6, 2, 6, 2);
  return o;
}

static StatusData *status_data (GtkStatusbar *sb)
{
  auto *d = static_cast<StatusData *> (g_object_get_data (G_OBJECT (sb), "gtkqt-status"));
  if (!d) {
    d = new StatusData;
    g_object_set_data_full (G_OBJECT (sb), "gtkqt-status", d, [] (gpointer p) { delete static_cast<StatusData *> (p); });
  }
  return d;
}

static void status_update (GtkStatusbar *sb)
{
  StatusData *d = status_data (sb);
  if (d->label) gtk_label_set_text (GTK_LABEL (d->label), d->stack.isEmpty () ? "" : d->stack.last ().text.toUtf8 ().constData ());
}

G_DEFINE_TYPE (GtkStatusbar, gtk_statusbar, GTK_TYPE_BOX)
static void gtk_statusbar_init (GtkStatusbar *sb)
{
  StatusData *d = status_data (sb);
  GtkWidget *frame = gtk_frame_new (nullptr);
  gtk_frame_set_shadow_type (GTK_FRAME (frame), GTK_SHADOW_NONE);
  d->message_area = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 4);
  d->label = gtk_label_new ("");
  gtk_label_set_xalign (GTK_LABEL (d->label), 0.0);
  gtk_label_set_ellipsize (GTK_LABEL (d->label), PANGO_ELLIPSIZE_END);
  gtk_box_pack_start (GTK_BOX (d->message_area), d->label, TRUE, TRUE, 0);
  gtk_container_add (GTK_CONTAINER (frame), d->message_area);
  gtk_box_pack_start (GTK_BOX (sb), frame, TRUE, TRUE, 0);
  gtk_widget_show (d->label);
  gtk_widget_show (d->message_area);
  gtk_widget_show (frame);
}
static void gtk_statusbar_class_init (GtkStatusbarClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), statusbar_create);
}

extern "C" {
GtkWidget *gtk_statusbar_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_STATUSBAR, nullptr); }

guint gtk_statusbar_get_context_id (GtkStatusbar *sb, const gchar *context_description)
{
  StatusData *d = status_data (sb);
  QString c = gtkqt_str (context_description);
  int i = d->contexts.indexOf (c);
  if (i < 0) { d->contexts << c; i = d->contexts.size () - 1; }
  return i + 1;
}

guint gtk_statusbar_push (GtkStatusbar *sb, guint context_id, const gchar *text)
{
  StatusData *d = status_data (sb);
  guint id = d->next_id++;
  d->stack.append ({ context_id, id, gtkqt_str (text) });
  status_update (sb);
  return id;
}

void gtk_statusbar_pop (GtkStatusbar *sb, guint context_id)
{
  StatusData *d = status_data (sb);
  for (int i = d->stack.size () - 1; i >= 0; i--)
    if (d->stack[i].ctx == context_id) { d->stack.removeAt (i); break; }
  status_update (sb);
}

void gtk_statusbar_remove (GtkStatusbar *sb, guint context_id, guint message_id)
{
  StatusData *d = status_data (sb);
  for (int i = 0; i < d->stack.size (); i++)
    if (d->stack[i].ctx == context_id && d->stack[i].id == message_id) { d->stack.removeAt (i); break; }
  status_update (sb);
}

void gtk_statusbar_remove_all (GtkStatusbar *sb, guint context_id)
{
  StatusData *d = status_data (sb);
  for (int i = d->stack.size () - 1; i >= 0; i--)
    if (d->stack[i].ctx == context_id) d->stack.removeAt (i);
  status_update (sb);
}

void gtk_statusbar_set_has_resize_grip (GtkStatusbar *, gboolean) {}
GtkWidget *gtk_statusbar_get_message_area (GtkStatusbar *sb) { return status_data (sb)->message_area; }
}

/* ======================================================================
 * GtkSizeGroup: each member's minimum size becomes the largest natural
 * size in the group (in the group's directions).
 * ====================================================================== */
struct _GtkSizeGroup {
  GObject parent;
  GtkSizeGroupMode mode;
  gboolean ignore_hidden;
  GSList *widgets;                       /* weak */
  QObject *watcher;                      /* filters the members' Qt events */
  bool pending;
};
typedef struct { GObjectClass parent_class; } GtkSizeGroupClass;
G_DEFINE_TYPE (GtkSizeGroup, gtk_size_group, G_TYPE_OBJECT)

static void size_group_apply (GtkSizeGroup *g)
{
  g->pending = false;
  QSize best (0, 0);
  QList<QWidget *> members;
  for (GSList *l = g->widgets; l; l = l->next)
    if (QWidget *qw = gtkqt_qw ((GtkWidget *) l->data)) {
      members << qw;
      if (g->ignore_hidden && !qw->isVisible ()) continue;
      best = best.expandedTo (qw->sizeHint ());
    }
  for (QWidget *qw : members) {
    QSize min = qw->minimumSize ();
    if (g->mode == GTK_SIZE_GROUP_HORIZONTAL || g->mode == GTK_SIZE_GROUP_BOTH) min.setWidth (best.width ());
    if (g->mode == GTK_SIZE_GROUP_VERTICAL || g->mode == GTK_SIZE_GROUP_BOTH) min.setHeight (best.height ());
    if (min != qw->minimumSize ()) qw->setMinimumSize (min);
  }
}

static void size_group_schedule (GtkSizeGroup *g)
{
  if (g->pending) return;
  g->pending = true;
  g_object_ref (g);
  QTimer::singleShot (0, g->watcher, [g] { size_group_apply (g); g_object_unref (g); });
}

namespace {
class SizeGroupWatcher : public QObject {
public:
  GtkSizeGroup *group;
  explicit SizeGroupWatcher (GtkSizeGroup *g) : group (g) {}
  bool eventFilter (QObject *, QEvent *e) override
  {
    switch (e->type ()) {
    case QEvent::Show: case QEvent::Hide: case QEvent::FontChange: case QEvent::StyleChange:
      size_group_schedule (group);
      break;
    default:
      if (e->type () == (QEvent::Type) GTKQT_EVENT_SIZES_CHANGED) size_group_schedule (group);
      break;
    }
    return false;
  }
};
}

static void gtk_size_group_init (GtkSizeGroup *g)
{
  g->mode = GTK_SIZE_GROUP_HORIZONTAL;
  gtkqt_ensure_app ();
  g->watcher = new SizeGroupWatcher (g);
}

static void size_group_widget_gone (gpointer data, GObject *w)
{
  auto *g = (GtkSizeGroup *) data;
  g->widgets = g_slist_remove (g->widgets, w);
}

static void size_group_finalize (GObject *o)
{
  auto *g = GTK_SIZE_GROUP (o);
  for (GSList *l = g->widgets; l; l = l->next) g_object_weak_unref (G_OBJECT (l->data), size_group_widget_gone, g);
  g_slist_free (g->widgets);
  delete g->watcher;
  G_OBJECT_CLASS (gtk_size_group_parent_class)->finalize (o);
}

static void gtk_size_group_class_init (GtkSizeGroupClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = size_group_finalize;
  gtkqt_prop (klass, g_param_spec_int ("mode", nullptr, nullptr, 0, 3, GTK_SIZE_GROUP_HORIZONTAL, RW),
              [] (GObject *o, const GValue *v) { gtk_size_group_set_mode (GTK_SIZE_GROUP (o), (GtkSizeGroupMode) g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, GTK_SIZE_GROUP (o)->mode); });
}

static const char *size_group_key (GtkSizeGroup *g)
{
  return g_intern_string (QByteArray ("gtkqt-size-group-").append (QByteArray::number ((quintptr) g, 16)).constData ());
}

extern "C" {
GtkSizeGroup *gtk_size_group_new (GtkSizeGroupMode mode)
{
  auto *g = (GtkSizeGroup *) g_object_new (GTK_TYPE_SIZE_GROUP, nullptr);
  g->mode = mode;
  return g;
}

void gtk_size_group_set_mode (GtkSizeGroup *g, GtkSizeGroupMode mode) { g->mode = mode; size_group_schedule (g); }
GtkSizeGroupMode gtk_size_group_get_mode (GtkSizeGroup *g) { return g->mode; }
void gtk_size_group_set_ignore_hidden (GtkSizeGroup *g, gboolean v) { g->ignore_hidden = v; size_group_schedule (g); }
GSList *gtk_size_group_get_widgets (GtkSizeGroup *g) { return g->widgets; }

/* as in GTK, each member keeps the group alive */
void gtk_size_group_add_widget (GtkSizeGroup *g, GtkWidget *widget)
{
  if (!g || !widget || g_slist_find (g->widgets, widget)) return;
  g->widgets = g_slist_prepend (g->widgets, widget);
  g_object_weak_ref (G_OBJECT (widget), size_group_widget_gone, g);
  g_object_set_data_full (G_OBJECT (widget), size_group_key (g), g_object_ref (g), g_object_unref);
  if (QWidget *qw = gtkqt_qw (widget)) qw->installEventFilter (g->watcher);
  size_group_schedule (g);
}

void gtk_size_group_remove_widget (GtkSizeGroup *g, GtkWidget *widget)
{
  if (!g || !g_slist_find (g->widgets, widget)) return;
  if (QWidget *qw = gtkqt_qw (widget)) qw->removeEventFilter (g->watcher);
  g->widgets = g_slist_remove (g->widgets, widget);
  g_object_weak_unref (G_OBJECT (widget), size_group_widget_gone, g);
  g_object_set_data (G_OBJECT (widget), size_group_key (g), nullptr);
}
} /* extern "C" */

extern "C" GtkWindowType gtk_window_get_window_type (GtkWindow *window) { return window_data (window)->type; }

extern "C" void gtk_scrolled_window_get_policy (GtkScrolledWindow *sw, GtkPolicyType *h, GtkPolicyType *v)
{
  ScrollData *d = scroll_data (GTK_WIDGET (sw));
  if (h) *h = d->hp;
  if (v) *v = d->vp;
}
extern "C" GtkShadowType gtk_scrolled_window_get_shadow_type (GtkScrolledWindow *sw) { return scroll_data (GTK_WIDGET (sw))->shadow; }
