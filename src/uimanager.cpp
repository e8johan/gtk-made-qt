/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GtkAccelGroup and accelerator queries (the actions and the UI manager are
 * in actions.cpp).
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include <QSet>
#include "gtkqt-private.h"

#include <QtWidgets>
#include <QXmlStreamReader>
#include <QFile>

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

/* ======================================================================
 * GtkAccelGroup: a bag of QActions that windows adopt
 * ====================================================================== */
struct _GtkAccelGroup { GObject parent_instance; gpointer priv; };
typedef struct { GObjectClass parent_class; } GtkAccelGroupClass;
struct AccelData {
  QList<QPointer<QAction>> actions;
  QList<QPointer<QWidget>> windows;
  QList<QPair<QPointer<QAction>, QList<QKeySequence>>> detached;   /* shortcuts taken away while no window has the group */
};
static AccelData *accel (GtkAccelGroup *g) { return static_cast<AccelData *> (g->priv); }

G_DEFINE_TYPE (GtkAccelGroup, gtk_accel_group, G_TYPE_OBJECT)
static void gtk_accel_group_init (GtkAccelGroup *g) { g->priv = new AccelData; }
static void accel_finalize (GObject *o)
{
  delete accel ((GtkAccelGroup *) o);
  G_OBJECT_CLASS (gtk_accel_group_parent_class)->finalize (o);
}
static void gtk_accel_group_class_init (GtkAccelGroupClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = accel_finalize;
  GType t = G_TYPE_FROM_CLASS (klass);
  /* (key, mods, closure), detailed by the accelerator's name: an
   * accelerator added, removed or given a new key */
  g_signal_new ("accel-changed", t, (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_DETAILED), 0, nullptr, nullptr, nullptr,
                G_TYPE_NONE, 3, G_TYPE_UINT, GDK_TYPE_MODIFIER_TYPE, G_TYPE_CLOSURE);
  g_signal_new ("accel-activate", t, (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_DETAILED), 0, g_signal_accumulator_true_handled,
                nullptr, nullptr, G_TYPE_BOOLEAN, 3, G_TYPE_OBJECT, G_TYPE_UINT, GDK_TYPE_MODIFIER_TYPE);
}

/* "accel-changed::<accelerator name>" */
void gtkqt_accel_group_changed (GtkAccelGroup *group, guint key, GdkModifierType mods, GClosure *closure)
{
  if (!group) return;
  gchar *name = gtk_accelerator_name (key, mods);
  static guint sig = g_signal_lookup ("accel-changed", GTK_TYPE_ACCEL_GROUP);
  g_signal_emit (group, sig, g_quark_from_string (name), key, mods, closure);
  g_free (name);
}

void gtkqt_accel_group_attach (GtkAccelGroup *group, QWidget *window)
{
  if (!window) return;
  AccelData *d = accel (group);
  d->windows << window;
  for (const QPointer<QAction> &a : d->actions) if (a) window->addAction (a);
  /* the group's accelerators work again */
  for (const auto &p : d->detached) {
    if (!p.first) continue;
    QList<QKeySequence> all = p.first->shortcuts ();
    for (const QKeySequence &k : p.second) if (!all.contains (k)) all << k;
    p.first->setShortcuts (all);
  }
  d->detached.clear ();
}

gboolean gtkqt_accel_group_trigger (GtkAccelGroup *group, const QKeySequence &seq)
{
  for (const QPointer<QAction> &a : accel (group)->actions)
    if (a && a->isEnabled () && a->shortcuts ().contains (seq)) { a->trigger (); return TRUE; }
  return FALSE;
}

void gtkqt_accel_group_detach (GtkAccelGroup *group, QWidget *window)
{
  if (!window) return;
  AccelData *d = accel (group);
  d->windows.removeAll (window);
  for (const QPointer<QAction> &a : d->actions) if (a) window->removeAction (a);
  /* a menu item's action keeps its shortcut through the menu bar: a group
   * no window has any more takes its accelerators with it (Leafpad's Emacs
   * mode swaps the window's group for one with other keys) */
  d->windows.removeAll (nullptr);
  if (!d->windows.isEmpty ()) return;
  for (const QPointer<QAction> &a : d->actions) {
    if (!a || a->shortcuts ().isEmpty ()) continue;
    d->detached << qMakePair (a, a->shortcuts ());
    a->setShortcuts (QList<QKeySequence> ());
  }
}

void gtkqt_accel_group_add_action (GtkAccelGroup *group, QAction *action)
{
  if (accel (group)->actions.contains (action)) return;
  accel (group)->actions << action;
  for (const QPointer<QWidget> &w : accel (group)->windows) if (w) w->addAction (action);
}

extern "C" {

/* a locked group's accelerators may not be changed (the accel map refuses
 * changes to the paths it follows) */
static QSet<GtkAccelGroup *> &locked_groups () { static QSet<GtkAccelGroup *> s; return s; }
static int &lock_count (GtkAccelGroup *g)
{
  auto *n = (int *) g_object_get_data (G_OBJECT (g), "gtkqt-lock-count");
  if (!n) {
    n = g_new0 (int, 1);
    g_object_set_data_full (G_OBJECT (g), "gtkqt-lock-count", n, [] (gpointer p) { g_free (p); });
  }
  return *n;
}
static void forget_locked (gpointer, GObject *g) { locked_groups ().remove ((GtkAccelGroup *) g); }

void gtk_accel_group_lock (GtkAccelGroup *accel_group)
{
  g_return_if_fail (accel_group);
  if (lock_count (accel_group)++ == 0) {
    locked_groups ().insert (accel_group);
    g_object_weak_ref (G_OBJECT (accel_group), forget_locked, nullptr);
  }
}

void gtk_accel_group_unlock (GtkAccelGroup *accel_group)
{
  g_return_if_fail (accel_group);
  int &n = lock_count (accel_group);
  if (n == 0) return;
  if (--n == 0) {
    locked_groups ().remove (accel_group);
    g_object_weak_unref (G_OBJECT (accel_group), forget_locked, nullptr);
  }
}

gboolean gtk_accel_group_get_is_locked (GtkAccelGroup *accel_group)
{
  return accel_group && lock_count (accel_group) > 0;
}

/* is a group that follows path (gtk_accel_group_connect_by_path) locked? */
gboolean gtkqt_accel_path_group_locked (const gchar *path)
{
  for (GtkAccelGroup *g : locked_groups ()) {
    auto *paths = (QSet<QByteArray> *) g_object_get_data (G_OBJECT (g), "gtkqt-accel-paths");
    if (paths && paths->contains (QByteArray (path))) return TRUE;
  }
  return FALSE;
}

GtkAccelGroup *gtk_accel_group_new (void) { return (GtkAccelGroup *) g_object_new (gtk_accel_group_get_type (), nullptr); }

void gtk_accelerator_parse (const gchar *accelerator, guint *key, GdkModifierType *mods)
{
  guint k = 0, m = 0;
  QString s = gtkqt_str (accelerator);
  static const QRegularExpression mod (QStringLiteral ("^<([A-Za-z0-9]+)>"));
  QRegularExpressionMatch match;
  while ((match = mod.match (s)).hasMatch ()) {
    QString n = match.captured (1).toLower ();
    if (n == "control" || n == "ctrl" || n == "ctl" || n == "primary") m |= GDK_CONTROL_MASK;
    else if (n == "shift" || n == "shft") m |= GDK_SHIFT_MASK;
    else if (n == "alt" || n == "mod1") m |= GDK_MOD1_MASK;
    else if (n == "super") m |= GDK_SUPER_MASK;
    s = s.mid (match.capturedLength ());
  }
  if (!s.isEmpty ()) {
    k = gdk_keyval_from_name (s.toUtf8 ().constData ());
    if (k == GDK_KEY_VoidSymbol) k = 0;
    k = gdk_keyval_to_lower (k);
  }
  if (key) *key = k;
  if (mods) *mods = (GdkModifierType) m;
}

gchar *gtk_accelerator_name (guint key, GdkModifierType mods)
{
  QString s;
  if (mods & GDK_CONTROL_MASK) s += "<Control>";
  if (mods & GDK_SHIFT_MASK) s += "<Shift>";
  if (mods & GDK_MOD1_MASK) s += "<Alt>";
  if (mods & GDK_SUPER_MASK) s += "<Super>";
  const char *n = gdk_keyval_name (key);
  s += n ? QString::fromUtf8 (n) : QString ();
  return g_strdup (s.toUtf8 ().constData ());
}

} /* extern "C" */

GtkAccelGroup *gtkqt_accel_group_dummy (void) { return gtk_accel_group_new (); }

/* ---------- accelerator queries ----------
 * Each accelerator's QAction records its key, modifiers and closure; the
 * closure knows its group. */
static QHash<GClosure *, GtkAccelGroup *> s_closure_groups;
static guint s_default_mod_mask = GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK | GDK_SUPER_MASK | GDK_META_MASK;

void gtkqt_accel_set_info (QAction *a, GClosure *closure, GtkAccelGroup *group, guint key, GdkModifierType mods)
{
  a->setProperty ("gtkqt-closure", QVariant::fromValue ((void *) closure));
  a->setProperty ("gtkqt-accel-key", key);
  a->setProperty ("gtkqt-accel-mods", (uint) mods);
  if (closure && group) {
    s_closure_groups.insert (closure, group);
    g_closure_add_invalidate_notifier (closure, nullptr, [] (gpointer, GClosure *c) { s_closure_groups.remove (c); });
  }
}

extern "C" {
GtkAccelKey *gtk_accel_group_find (GtkAccelGroup *group, GtkAccelGroupFindFunc find_func, gpointer data)
{
  static GtkAccelKey found;
  if (!group || !find_func) return nullptr;
  for (const QPointer<QAction> &a : QList<QPointer<QAction>> (accel (group)->actions)) {
    if (!a || !a->property ("gtkqt-closure").isValid ()) continue;
    GtkAccelKey key = { a->property ("gtkqt-accel-key").toUInt (),
                        (GdkModifierType) a->property ("gtkqt-accel-mods").toUInt (), 1 /* GTK_ACCEL_VISIBLE */ };
    auto *closure = (GClosure *) a->property ("gtkqt-closure").value<void *> ();
    if (find_func (&key, closure, data)) { found = key; return &found; }
  }
  return nullptr;
}

GtkAccelGroup *gtk_accel_group_from_accel_closure (GClosure *closure) { return s_closure_groups.value (closure); }

GList *gtk_widget_list_accel_closures (GtkWidget *widget)
{
  return g_list_copy ((GList *) g_object_get_data (G_OBJECT (widget), "gtkqt-accel-closures"));
}

void gtk_accelerator_set_default_mod_mask (GdkModifierType mask) { s_default_mod_mask = mask; }
GdkModifierType gtk_accelerator_get_default_mod_mask (void) { return (GdkModifierType) s_default_mod_mask; }
} /* extern "C" */

/* the accelerator as GTK writes it for people: modifiers in GTK's order
 * ("Shift+Ctrl+Alt+"), a printable key as its upper-case character, any
 * other key by its name ("Delete", "Page Up"); programs show this text
 * themselves (GIMP's menus and shortcut editor) */
extern "C" gchar *gtk_accelerator_get_label (guint key, GdkModifierType mods)
{
  static const struct { guint mask; const char *name; } mod_names[] = {
    { GDK_SHIFT_MASK, "Shift" }, { GDK_CONTROL_MASK, "Ctrl" }, { GDK_MOD1_MASK, "Alt" },
    { GDK_MOD2_MASK, "Mod2" }, { GDK_MOD3_MASK, "Mod3" }, { GDK_MOD4_MASK, "Mod4" }, { GDK_MOD5_MASK, "Mod5" },
    { GDK_SUPER_MASK, "Super" }, { GDK_HYPER_MASK, "Hyper" }, { GDK_META_MASK, "Meta" },
  };
  GString *s = g_string_new (nullptr);
  for (const auto &m : mod_names)
    if (mods & m.mask) { g_string_append (s, m.name); g_string_append_c (s, '+'); }
  gunichar ch = gdk_keyval_to_unicode (key);
  if (ch && (ch == ' ' || g_unichar_isgraph (ch))) {
    if (ch == ' ') g_string_append (s, "Space");
    else if (ch == '\\') g_string_append (s, "Backslash");
    else g_string_append_unichar (s, g_unichar_toupper (ch));
  } else if (const gchar *n = gdk_keyval_name (gdk_keyval_to_lower (key))) {
    if (n[0] && !n[1]) g_string_append_c (s, g_ascii_toupper (n[0]));
    else for (const gchar *c = n; *c; c++) g_string_append_c (s, *c == '_' ? ' ' : *c);
  } else if (s->len) {
    g_string_truncate (s, s->len - 1);   /* no key: the modifiers alone */
  }
  return g_string_free (s, FALSE);
}
