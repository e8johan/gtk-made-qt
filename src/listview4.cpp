/* GTK 4 list widgets: GtkBitset, GtkSelectionModel and the selection
 * models, list item factories, GtkListItem, GtkListView and GtkGridView.
 *
 * The views are a scroll area that makes widgets only for the rows in
 * sight: the factory sets a GtkListItem up once, binds it to an item while
 * the item is visible, unbinds it when it scrolls away and reuses it for
 * another, as GTK does. Selection lives in the GtkSelectionModel. */
#include "gtkqt-private.h"
#include <QtWidgets>
#include <map>
#include <algorithm>

/* ======================================================================
 * GtkBitset: sorted, merged ranges [start, end)
 * ====================================================================== */
struct _GtkBitset {
  int ref = 1;
  std::map<guint64, guint64> r;   /* start -> end (exclusive) */
};

static void bs_add (GtkBitset *s, guint64 a, guint64 b)
{
  if (a >= b) return;
  auto it = s->r.upper_bound (a);
  if (it != s->r.begin ()) {
    auto p = std::prev (it);
    if (p->second >= a) { a = p->first; b = std::max (b, p->second); it = s->r.erase (p); }
  }
  while (it != s->r.end () && it->first <= b) { b = std::max (b, it->second); it = s->r.erase (it); }
  s->r[a] = b;
}
static void bs_remove (GtkBitset *s, guint64 a, guint64 b)
{
  if (a >= b) return;
  auto it = s->r.upper_bound (a);
  if (it != s->r.begin ()) --it;
  while (it != s->r.end () && it->first < b) {
    guint64 st = it->first, en = it->second;
    if (en <= a) { ++it; continue; }
    it = s->r.erase (it);
    if (st < a) s->r[st] = a;
    if (en > b) { s->r[b] = en; break; }
  }
}

extern "C" {

GType gtk_bitset_get_type (void)
{
  static GType t = g_boxed_type_register_static ("GtkBitset", (GBoxedCopyFunc) gtk_bitset_ref, (GBoxedFreeFunc) gtk_bitset_unref);
  return t;
}
GtkBitset *gtk_bitset_new_empty (void) { return new GtkBitset; }
GtkBitset *gtk_bitset_new_range (guint start, guint n) { auto *s = new GtkBitset; bs_add (s, start, (guint64) start + n); return s; }
GtkBitset *gtk_bitset_copy (const GtkBitset *o) { auto *s = new GtkBitset; s->r = o->r; return s; }
GtkBitset *gtk_bitset_ref (GtkBitset *s) { if (s) s->ref++; return s; }
void gtk_bitset_unref (GtkBitset *s) { if (s && --s->ref == 0) delete s; }
gboolean gtk_bitset_contains (const GtkBitset *s, guint v)
{
  auto it = s->r.upper_bound (v);
  if (it == s->r.begin ()) return FALSE;
  --it;
  return v < it->second;
}
gboolean gtk_bitset_is_empty (const GtkBitset *s) { return s->r.empty (); }
gboolean gtk_bitset_equals (const GtkBitset *a, const GtkBitset *b) { return a->r == b->r; }
guint64 gtk_bitset_get_size (const GtkBitset *s)
{
  guint64 n = 0;
  for (auto &p : s->r) n += p.second - p.first;
  return n;
}
guint64 gtk_bitset_get_size_in_range (const GtkBitset *s, guint first, guint last)
{
  guint64 n = 0, a = first, b = (guint64) last + 1;
  for (auto &p : s->r) {
    guint64 lo = std::max (a, p.first), hi = std::min (b, p.second);
    if (lo < hi) n += hi - lo;
  }
  return n;
}
guint gtk_bitset_get_nth (const GtkBitset *s, guint nth)
{
  guint64 k = nth;
  for (auto &p : s->r) {
    guint64 len = p.second - p.first;
    if (k < len) return (guint) (p.first + k);
    k -= len;
  }
  return 0;
}
guint gtk_bitset_get_minimum (const GtkBitset *s) { return s->r.empty () ? G_MAXUINT : (guint) s->r.begin ()->first; }
guint gtk_bitset_get_maximum (const GtkBitset *s) { return s->r.empty () ? 0 : (guint) (s->r.rbegin ()->second - 1); }
gboolean gtk_bitset_add (GtkBitset *s, guint v) { if (gtk_bitset_contains (s, v)) return FALSE; bs_add (s, v, (guint64) v + 1); return TRUE; }
gboolean gtk_bitset_remove (GtkBitset *s, guint v) { if (!gtk_bitset_contains (s, v)) return FALSE; bs_remove (s, v, (guint64) v + 1); return TRUE; }
void gtk_bitset_add_range (GtkBitset *s, guint start, guint n) { bs_add (s, start, (guint64) start + n); }
void gtk_bitset_remove_range (GtkBitset *s, guint start, guint n) { bs_remove (s, start, (guint64) start + n); }
void gtk_bitset_add_range_closed (GtkBitset *s, guint a, guint b) { bs_add (s, a, (guint64) b + 1); }
void gtk_bitset_remove_range_closed (GtkBitset *s, guint a, guint b) { bs_remove (s, a, (guint64) b + 1); }
void gtk_bitset_add_rectangle (GtkBitset *s, guint start, guint w, guint h, guint stride)
{
  for (guint i = 0; i < h; i++) bs_add (s, (guint64) start + (guint64) i * stride, (guint64) start + (guint64) i * stride + w);
}
void gtk_bitset_remove_rectangle (GtkBitset *s, guint start, guint w, guint h, guint stride)
{
  for (guint i = 0; i < h; i++) bs_remove (s, (guint64) start + (guint64) i * stride, (guint64) start + (guint64) i * stride + w);
}
void gtk_bitset_remove_all (GtkBitset *s) { s->r.clear (); }
void gtk_bitset_union (GtkBitset *s, const GtkBitset *o) { for (auto &p : o->r) bs_add (s, p.first, p.second); }
void gtk_bitset_subtract (GtkBitset *s, const GtkBitset *o) { for (auto &p : o->r) bs_remove (s, p.first, p.second); }
void gtk_bitset_intersect (GtkBitset *s, const GtkBitset *o)
{
  GtkBitset out;
  for (auto &a : s->r)
    for (auto &b : o->r) {
      guint64 lo = std::max (a.first, b.first), hi = std::min (a.second, b.second);
      if (lo < hi) bs_add (&out, lo, hi);
    }
  s->r = out.r;
}
void gtk_bitset_difference (GtkBitset *s, const GtkBitset *o)
{
  GtkBitset both;
  both.r = s->r;
  gtk_bitset_intersect (&both, o);
  gtk_bitset_union (s, o);
  gtk_bitset_subtract (s, &both);
}
void gtk_bitset_shift_left (GtkBitset *s, guint amount)
{
  std::map<guint64, guint64> out;
  GtkBitset t;
  for (auto &p : s->r) if (p.second > amount) bs_add (&t, p.first > amount ? p.first - amount : 0, p.second - amount);
  s->r = t.r;
}
void gtk_bitset_shift_right (GtkBitset *s, guint amount)
{
  GtkBitset t;
  for (auto &p : s->r) bs_add (&t, std::min<guint64> (p.first + amount, G_MAXUINT), std::min<guint64> (p.second + amount, (guint64) G_MAXUINT + 1));
  s->r = t.r;
}
/* items-changed on the model the set indexes: removed go, later ones move */
void gtk_bitset_splice (GtkBitset *s, guint position, guint removed, guint added)
{
  bs_remove (s, position, (guint64) position + removed);
  GtkBitset t;
  for (auto &p : s->r) {
    if (p.second <= position) { bs_add (&t, p.first, p.second); continue; }
    guint64 a = p.first, b = p.second;   /* entirely after the removed range now */
    bs_add (&t, a - removed + added, b - removed + added);
  }
  s->r = t.r;
}

/* iterators: [0] the set, [1] the current value, [2] valid */
static gboolean iter_set (GtkBitsetIter *it, const GtkBitset *s, bool valid, guint64 v, guint *value)
{
  it->private_data[0] = (gpointer) s;
  it->private_data[1] = GUINT_TO_POINTER ((guint) v);
  it->private_data[2] = GINT_TO_POINTER (valid ? 1 : 0);
  if (value) *value = valid ? (guint) v : 0;
  return valid;
}
gboolean gtk_bitset_iter_init_first (GtkBitsetIter *it, const GtkBitset *s, guint *value)
{
  return iter_set (it, s, !s->r.empty (), s->r.empty () ? 0 : s->r.begin ()->first, value);
}
gboolean gtk_bitset_iter_init_last (GtkBitsetIter *it, const GtkBitset *s, guint *value)
{
  return iter_set (it, s, !s->r.empty (), s->r.empty () ? 0 : s->r.rbegin ()->second - 1, value);
}
gboolean gtk_bitset_iter_init_at (GtkBitsetIter *it, const GtkBitset *s, guint target, guint *value)
{
  if (gtk_bitset_contains (s, target)) return iter_set (it, s, true, target, value);
  auto n = s->r.upper_bound (target);
  return iter_set (it, s, n != s->r.end (), n != s->r.end () ? n->first : 0, value);
}
gboolean gtk_bitset_iter_next (GtkBitsetIter *it, guint *value)
{
  auto *s = (const GtkBitset *) it->private_data[0];
  if (!it->private_data[2]) { if (value) *value = 0; return FALSE; }
  guint64 v = GPOINTER_TO_UINT (it->private_data[1]) + (guint64) 1;
  if (v <= G_MAXUINT && gtk_bitset_contains (s, (guint) v)) return iter_set (it, s, true, v, value);
  auto n = s->r.upper_bound (v > G_MAXUINT ? G_MAXUINT : v);
  if (v > G_MAXUINT) n = s->r.end ();
  return iter_set (it, s, n != s->r.end (), n != s->r.end () ? n->first : 0, value);
}
gboolean gtk_bitset_iter_previous (GtkBitsetIter *it, guint *value)
{
  auto *s = (const GtkBitset *) it->private_data[0];
  guint v = GPOINTER_TO_UINT (it->private_data[1]);
  if (!it->private_data[2] || v == 0) { iter_set (it, s, false, 0, value); return FALSE; }
  v--;
  if (gtk_bitset_contains (s, v)) return iter_set (it, s, true, v, value);
  auto n = s->r.upper_bound (v);
  if (n == s->r.begin ()) return iter_set (it, s, false, 0, value);
  --n;
  return iter_set (it, s, true, n->second - 1, value);
}
guint gtk_bitset_iter_get_value (const GtkBitsetIter *it) { return it->private_data[2] ? GPOINTER_TO_UINT (it->private_data[1]) : 0; }
gboolean gtk_bitset_iter_is_valid (const GtkBitsetIter *it) { return it->private_data[2] != nullptr; }

} /* extern "C" */

/* ======================================================================
 * GtkSelectionModel
 * ====================================================================== */
static gboolean sel_default_is_selected (GtkSelectionModel *, guint) { return FALSE; }
static GtkBitset *sel_default_in_range (GtkSelectionModel *m, guint pos, guint n)
{
  GtkBitset *b = gtk_bitset_new_empty ();
  for (guint i = pos; i < pos + n; i++)
    if (GTK_SELECTION_MODEL_GET_IFACE (m)->is_selected (m, i)) gtk_bitset_add (b, i);
  return b;
}
static gboolean sel_default_set_selection (GtkSelectionModel *, GtkBitset *, GtkBitset *) { return FALSE; }
/* the others in terms of set_selection, as GTK's defaults */
static gboolean sel_default_select_item (GtkSelectionModel *m, guint pos, gboolean rest)
{
  GtkBitset *sel = gtk_bitset_new_range (pos, 1), *mask = rest ? gtk_bitset_new_range (0, G_MAXUINT) : gtk_bitset_new_range (pos, 1);
  gboolean r = gtk_selection_model_set_selection (m, sel, mask);
  gtk_bitset_unref (sel); gtk_bitset_unref (mask);
  return r;
}
static gboolean sel_default_unselect_item (GtkSelectionModel *m, guint pos)
{
  GtkBitset *sel = gtk_bitset_new_empty (), *mask = gtk_bitset_new_range (pos, 1);
  gboolean r = gtk_selection_model_set_selection (m, sel, mask);
  gtk_bitset_unref (sel); gtk_bitset_unref (mask);
  return r;
}
static gboolean sel_default_select_range (GtkSelectionModel *m, guint pos, guint n, gboolean rest)
{
  GtkBitset *sel = gtk_bitset_new_range (pos, n), *mask = rest ? gtk_bitset_new_range (0, G_MAXUINT) : gtk_bitset_new_range (pos, n);
  gboolean r = gtk_selection_model_set_selection (m, sel, mask);
  gtk_bitset_unref (sel); gtk_bitset_unref (mask);
  return r;
}
static gboolean sel_default_unselect_range (GtkSelectionModel *m, guint pos, guint n)
{
  GtkBitset *sel = gtk_bitset_new_empty (), *mask = gtk_bitset_new_range (pos, n);
  gboolean r = gtk_selection_model_set_selection (m, sel, mask);
  gtk_bitset_unref (sel); gtk_bitset_unref (mask);
  return r;
}
static gboolean sel_default_select_all (GtkSelectionModel *m)
{
  return gtk_selection_model_select_range (m, 0, g_list_model_get_n_items (G_LIST_MODEL (m)), FALSE);
}
static gboolean sel_default_unselect_all (GtkSelectionModel *m)
{
  return gtk_selection_model_unselect_range (m, 0, g_list_model_get_n_items (G_LIST_MODEL (m)));
}

static void selection_model_default_init (GtkSelectionModelInterface *i)
{
  i->is_selected = sel_default_is_selected;
  i->get_selection_in_range = sel_default_in_range;
  i->select_item = sel_default_select_item;
  i->unselect_item = sel_default_unselect_item;
  i->select_range = sel_default_select_range;
  i->unselect_range = sel_default_unselect_range;
  i->select_all = sel_default_select_all;
  i->unselect_all = sel_default_unselect_all;
  i->set_selection = sel_default_set_selection;
  g_signal_new ("selection-changed", G_TYPE_FROM_INTERFACE (i), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr,
                G_TYPE_NONE, 2, G_TYPE_UINT, G_TYPE_UINT);
}

extern "C" {

GType gtk_selection_model_get_type (void)
{
  static GType t = 0;
  if (!t) {
    t = g_type_register_static_simple (G_TYPE_INTERFACE, "GtkSelectionModel", sizeof (GtkSelectionModelInterface),
                                       (GClassInitFunc) selection_model_default_init, 0, nullptr, (GTypeFlags) 0);
    g_type_interface_add_prerequisite (t, G_TYPE_LIST_MODEL);
  }
  return t;
}
gboolean gtk_selection_model_is_selected (GtkSelectionModel *m, guint pos) { return GTK_SELECTION_MODEL_GET_IFACE (m)->is_selected (m, pos); }
GtkBitset *gtk_selection_model_get_selection_in_range (GtkSelectionModel *m, guint pos, guint n)
{
  return GTK_SELECTION_MODEL_GET_IFACE (m)->get_selection_in_range (m, pos, n);
}
GtkBitset *gtk_selection_model_get_selection (GtkSelectionModel *m)
{
  return gtk_selection_model_get_selection_in_range (m, 0, g_list_model_get_n_items (G_LIST_MODEL (m)));
}
gboolean gtk_selection_model_select_item (GtkSelectionModel *m, guint pos, gboolean rest) { return GTK_SELECTION_MODEL_GET_IFACE (m)->select_item (m, pos, rest); }
gboolean gtk_selection_model_unselect_item (GtkSelectionModel *m, guint pos) { return GTK_SELECTION_MODEL_GET_IFACE (m)->unselect_item (m, pos); }
gboolean gtk_selection_model_select_range (GtkSelectionModel *m, guint pos, guint n, gboolean rest)
{
  return GTK_SELECTION_MODEL_GET_IFACE (m)->select_range (m, pos, n, rest);
}
gboolean gtk_selection_model_unselect_range (GtkSelectionModel *m, guint pos, guint n) { return GTK_SELECTION_MODEL_GET_IFACE (m)->unselect_range (m, pos, n); }
gboolean gtk_selection_model_select_all (GtkSelectionModel *m) { return GTK_SELECTION_MODEL_GET_IFACE (m)->select_all (m); }
gboolean gtk_selection_model_unselect_all (GtkSelectionModel *m) { return GTK_SELECTION_MODEL_GET_IFACE (m)->unselect_all (m); }
gboolean gtk_selection_model_set_selection (GtkSelectionModel *m, GtkBitset *sel, GtkBitset *mask)
{
  return GTK_SELECTION_MODEL_GET_IFACE (m)->set_selection (m, sel, mask);
}
void gtk_selection_model_selection_changed (GtkSelectionModel *m, guint pos, guint n)
{
  if (n) g_signal_emit_by_name (m, "selection-changed", pos, n);
}

} /* extern "C" */

/* ======================================================================
 * The selection models: a wrapped GListModel plus what is selected
 * ====================================================================== */
enum SelKind { SEL_NONE, SEL_SINGLE, SEL_MULTI };
struct SelBase {
  GObject parent;
  GListModel *model;
  gulong changed_id;
  SelKind kind;
  /* single */
  guint selected;
  gboolean autoselect, can_unselect;
  /* multi */
  GtkBitset *set;
};
struct _GtkNoSelection { SelBase b; };
struct _GtkSingleSelection { SelBase b; };
struct _GtkMultiSelection { SelBase b; };
typedef struct { GObjectClass parent_class; } SelBaseClass;
typedef SelBaseClass GtkNoSelectionClass;
typedef SelBaseClass GtkSingleSelectionClass;
typedef SelBaseClass GtkMultiSelectionClass;

static GType sel_model_item_type (SelBase *s) { return s->model ? g_list_model_get_item_type (s->model) : G_TYPE_OBJECT; }
static guint sel_n (SelBase *s) { return s->model ? g_list_model_get_n_items (s->model) : 0; }

static void sel_list_iface (GListModelInterface *i)
{
  i->get_item_type = [] (GListModel *m) { return sel_model_item_type ((SelBase *) m); };
  i->get_n_items = [] (GListModel *m) { return sel_n ((SelBase *) m); };
  i->get_item = [] (GListModel *m, guint p) -> gpointer { auto *s = (SelBase *) m; return s->model ? g_list_model_get_item (s->model, p) : nullptr; };
}

static void single_select (SelBase *s, guint pos, bool notify_changed);

/* the wrapped model changed: pass it on, keeping the selection on its items */
static void sel_items_changed (GListModel *, guint pos, guint removed, guint added, SelBase *s)
{
  if (s->kind == SEL_MULTI) gtk_bitset_splice (s->set, pos, removed, added);
  guint old = s->selected;
  bool reselect = false;
  if (s->kind == SEL_SINGLE && old != GTK_INVALID_LIST_POSITION) {
    if (old >= pos + removed) s->selected = old - removed + added;
    else if (old >= pos) { s->selected = GTK_INVALID_LIST_POSITION; reselect = true; }
  }
  g_list_model_items_changed (G_LIST_MODEL (s), pos, removed, added);
  if (s->kind == SEL_SINGLE) {
    guint n = sel_n (s);
    if (reselect && s->autoselect && n > 0) single_select (s, MIN (old, n - 1), false);
    else if (s->selected == GTK_INVALID_LIST_POSITION && s->autoselect && n > 0) single_select (s, 0, false);
    if (s->selected != old) {
      g_object_notify (G_OBJECT (s), "selected");
      g_object_notify (G_OBJECT (s), "selected-item");
    }
  }
  if (removed != added) g_object_notify (G_OBJECT (s), "n-items");
}

static void sel_set_model (SelBase *s, GListModel *model)
{
  if (model == s->model) return;
  guint old_n = sel_n (s);
  if (s->model) { g_signal_handler_disconnect (s->model, s->changed_id); g_object_unref (s->model); }
  s->model = model ? (GListModel *) g_object_ref (model) : nullptr;
  if (s->model) s->changed_id = g_signal_connect (s->model, "items-changed", G_CALLBACK (sel_items_changed), s);
  if (s->set) gtk_bitset_remove_all (s->set);
  s->selected = GTK_INVALID_LIST_POSITION;
  guint n = sel_n (s);
  if (s->kind == SEL_SINGLE && s->autoselect && n > 0) s->selected = 0;
  g_list_model_items_changed (G_LIST_MODEL (s), 0, old_n, n);
  g_object_notify (G_OBJECT (s), "model");
  if (s->kind == SEL_SINGLE) { g_object_notify (G_OBJECT (s), "selected"); g_object_notify (G_OBJECT (s), "selected-item"); }
  if (old_n != n) g_object_notify (G_OBJECT (s), "n-items");
}

static void sel_dispose (GObject *o)
{
  auto *s = (SelBase *) o;
  if (s->model) { g_signal_handler_disconnect (s->model, s->changed_id); g_clear_object (&s->model); }
  if (s->set) { gtk_bitset_unref (s->set); s->set = nullptr; }
  G_OBJECT_CLASS (g_type_class_peek (G_TYPE_OBJECT))->dispose (o);
}

static void single_select (SelBase *s, guint pos, bool notify_changed)
{
  guint old = s->selected;
  if (pos == old) return;
  s->selected = pos;
  if (!notify_changed) return;
  if (old != GTK_INVALID_LIST_POSITION && pos != GTK_INVALID_LIST_POSITION)
    gtk_selection_model_selection_changed (GTK_SELECTION_MODEL (s), MIN (old, pos), MAX (old, pos) - MIN (old, pos) + 1);
  else if (old != GTK_INVALID_LIST_POSITION) gtk_selection_model_selection_changed (GTK_SELECTION_MODEL (s), old, 1);
  else gtk_selection_model_selection_changed (GTK_SELECTION_MODEL (s), pos, 1);
  g_object_notify (G_OBJECT (s), "selected");
  g_object_notify (G_OBJECT (s), "selected-item");
}

static void sel_selection_iface (GtkSelectionModelInterface *i)
{
  i->is_selected = [] (GtkSelectionModel *m, guint p) -> gboolean {
    auto *s = (SelBase *) m;
    if (s->kind == SEL_SINGLE) return p == s->selected;
    if (s->kind == SEL_MULTI) return gtk_bitset_contains (s->set, p);
    return FALSE;
  };
  i->get_selection_in_range = [] (GtkSelectionModel *m, guint p, guint n) -> GtkBitset * {
    auto *s = (SelBase *) m;
    if (s->kind == SEL_MULTI) return gtk_bitset_ref (s->set);
    GtkBitset *b = gtk_bitset_new_empty ();
    if (s->kind == SEL_SINGLE && s->selected != GTK_INVALID_LIST_POSITION) gtk_bitset_add (b, s->selected);
    (void) p; (void) n;
    return b;
  };
  i->select_item = [] (GtkSelectionModel *m, guint p, gboolean rest) -> gboolean {
    auto *s = (SelBase *) m;
    if (s->kind == SEL_NONE || p >= sel_n (s)) return FALSE;
    if (s->kind == SEL_SINGLE) { single_select (s, p, true); return TRUE; }
    return gtk_selection_model_select_range (m, p, 1, rest);
  };
  i->unselect_item = [] (GtkSelectionModel *m, guint p) -> gboolean {
    auto *s = (SelBase *) m;
    if (s->kind == SEL_SINGLE) {
      if (!s->can_unselect || s->selected != p) return FALSE;
      single_select (s, GTK_INVALID_LIST_POSITION, true);
      return TRUE;
    }
    if (s->kind == SEL_MULTI) return gtk_selection_model_unselect_range (m, p, 1);
    return FALSE;
  };
  i->select_range = [] (GtkSelectionModel *m, guint p, guint n, gboolean rest) -> gboolean {
    auto *s = (SelBase *) m;
    if (s->kind == SEL_SINGLE) return n >= 1 ? gtk_selection_model_select_item (m, p, rest) : FALSE;
    if (s->kind != SEL_MULTI) return FALSE;
    guint total = sel_n (s);
    GtkBitset *before = gtk_bitset_copy (s->set);
    if (rest) gtk_bitset_remove_all (s->set);
    gtk_bitset_add_range (s->set, p, n);
    gtk_bitset_remove_range (s->set, total, G_MAXUINT - total);
    gtk_bitset_difference (before, s->set);   /* what changed */
    if (!gtk_bitset_is_empty (before)) {
      guint lo = gtk_bitset_get_minimum (before), hi = gtk_bitset_get_maximum (before);
      gtk_selection_model_selection_changed (m, lo, hi - lo + 1);
    }
    gtk_bitset_unref (before);
    return TRUE;
  };
  i->unselect_range = [] (GtkSelectionModel *m, guint p, guint n) -> gboolean {
    auto *s = (SelBase *) m;
    if (s->kind == SEL_SINGLE) {
      if (s->selected != GTK_INVALID_LIST_POSITION && s->selected >= p && s->selected < p + n)
        return gtk_selection_model_unselect_item (m, s->selected);
      return FALSE;
    }
    if (s->kind != SEL_MULTI) return FALSE;
    GtkBitset *before = gtk_bitset_copy (s->set);
    gtk_bitset_remove_range (s->set, p, n);
    gtk_bitset_difference (before, s->set);
    if (!gtk_bitset_is_empty (before)) {
      guint lo = gtk_bitset_get_minimum (before), hi = gtk_bitset_get_maximum (before);
      gtk_selection_model_selection_changed (m, lo, hi - lo + 1);
    }
    gtk_bitset_unref (before);
    return TRUE;
  };
  i->set_selection = [] (GtkSelectionModel *m, GtkBitset *sel, GtkBitset *mask) -> gboolean {
    auto *s = (SelBase *) m;
    if (s->kind == SEL_MULTI) {
      GtkBitset *before = gtk_bitset_copy (s->set);
      GtkBitset *keep = gtk_bitset_copy (sel);
      gtk_bitset_intersect (keep, mask);
      gtk_bitset_subtract (s->set, mask);
      gtk_bitset_union (s->set, keep);
      gtk_bitset_unref (keep);
      gtk_bitset_difference (before, s->set);
      if (!gtk_bitset_is_empty (before)) {
        guint lo = gtk_bitset_get_minimum (before), hi = gtk_bitset_get_maximum (before);
        gtk_selection_model_selection_changed (m, lo, hi - lo + 1);
      }
      gtk_bitset_unref (before);
      return TRUE;
    }
    if (s->kind == SEL_SINGLE) {
      GtkBitset *k = gtk_bitset_copy (sel);
      gtk_bitset_intersect (k, mask);
      if (!gtk_bitset_is_empty (k)) single_select (s, gtk_bitset_get_minimum (k), true);
      else if (s->selected != GTK_INVALID_LIST_POSITION && gtk_bitset_contains (mask, s->selected) && s->can_unselect)
        single_select (s, GTK_INVALID_LIST_POSITION, true);
      gtk_bitset_unref (k);
      return TRUE;
    }
    return FALSE;
  };
}

static void sel_common_props (gpointer klass, bool single)
{
  gtkqt_prop (klass, g_param_spec_object ("model", nullptr, nullptr, G_TYPE_LIST_MODEL, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { sel_set_model ((SelBase *) o, (GListModel *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, ((SelBase *) o)->model); });
  gtkqt_prop (klass, g_param_spec_uint ("n-items", nullptr, nullptr, 0, G_MAXUINT, 0, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_uint (v, sel_n ((SelBase *) o)); });
  gtkqt_prop (klass, g_param_spec_gtype ("item-type", nullptr, nullptr, G_TYPE_OBJECT, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_gtype (v, sel_model_item_type ((SelBase *) o)); });
  if (!single) return;
  gtkqt_prop (klass, g_param_spec_uint ("selected", nullptr, nullptr, 0, G_MAXUINT, GTK_INVALID_LIST_POSITION, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_single_selection_set_selected ((GtkSingleSelection *) o, g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, ((SelBase *) o)->selected); });
  gtkqt_prop (klass, g_param_spec_object ("selected-item", nullptr, nullptr, G_TYPE_OBJECT, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_single_selection_get_selected_item ((GtkSingleSelection *) o)); });
  gtkqt_prop (klass, g_param_spec_boolean ("autoselect", nullptr, nullptr, TRUE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_single_selection_set_autoselect ((GtkSingleSelection *) o, g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((SelBase *) o)->autoselect); });
  gtkqt_prop (klass, g_param_spec_boolean ("can-unselect", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { ((SelBase *) o)->can_unselect = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((SelBase *) o)->can_unselect); });
}

G_DEFINE_TYPE_WITH_CODE (GtkNoSelection, gtk_no_selection, G_TYPE_OBJECT,
  G_IMPLEMENT_INTERFACE (G_TYPE_LIST_MODEL, sel_list_iface)
  G_IMPLEMENT_INTERFACE (GTK_TYPE_SELECTION_MODEL, sel_selection_iface))
static void gtk_no_selection_init (GtkNoSelection *s) { s->b.kind = SEL_NONE; s->b.selected = GTK_INVALID_LIST_POSITION; }
static void gtk_no_selection_class_init (GtkNoSelectionClass *k) { G_OBJECT_CLASS (k)->dispose = sel_dispose; sel_common_props (k, false); }

G_DEFINE_TYPE_WITH_CODE (GtkSingleSelection, gtk_single_selection, G_TYPE_OBJECT,
  G_IMPLEMENT_INTERFACE (G_TYPE_LIST_MODEL, sel_list_iface)
  G_IMPLEMENT_INTERFACE (GTK_TYPE_SELECTION_MODEL, sel_selection_iface))
static void gtk_single_selection_init (GtkSingleSelection *s)
{
  s->b.kind = SEL_SINGLE;
  s->b.selected = GTK_INVALID_LIST_POSITION;
  s->b.autoselect = TRUE;
}
static void gtk_single_selection_class_init (GtkSingleSelectionClass *k) { G_OBJECT_CLASS (k)->dispose = sel_dispose; sel_common_props (k, true); }

G_DEFINE_TYPE_WITH_CODE (GtkMultiSelection, gtk_multi_selection, G_TYPE_OBJECT,
  G_IMPLEMENT_INTERFACE (G_TYPE_LIST_MODEL, sel_list_iface)
  G_IMPLEMENT_INTERFACE (GTK_TYPE_SELECTION_MODEL, sel_selection_iface))
static void gtk_multi_selection_init (GtkMultiSelection *s)
{
  s->b.kind = SEL_MULTI;
  s->b.selected = GTK_INVALID_LIST_POSITION;
  s->b.set = gtk_bitset_new_empty ();
}
static void gtk_multi_selection_class_init (GtkMultiSelectionClass *k) { G_OBJECT_CLASS (k)->dispose = sel_dispose; sel_common_props (k, false); }

/* the constructors take the model (transfer full), as GTK's */
static gpointer sel_new (GType t, GListModel *model)
{
  auto *s = (SelBase *) g_object_new (t, nullptr);
  if (model) { sel_set_model (s, model); g_object_unref (model); }
  return s;
}

extern "C" {
GtkNoSelection *gtk_no_selection_new (GListModel *model) { return (GtkNoSelection *) sel_new (GTK_TYPE_NO_SELECTION, model); }
GListModel *gtk_no_selection_get_model (GtkNoSelection *s) { return s->b.model; }
void gtk_no_selection_set_model (GtkNoSelection *s, GListModel *m) { sel_set_model (&s->b, m); }
GtkSingleSelection *gtk_single_selection_new (GListModel *model) { return (GtkSingleSelection *) sel_new (GTK_TYPE_SINGLE_SELECTION, model); }
GListModel *gtk_single_selection_get_model (GtkSingleSelection *s) { return s->b.model; }
void gtk_single_selection_set_model (GtkSingleSelection *s, GListModel *m) { sel_set_model (&s->b, m); }
guint gtk_single_selection_get_selected (GtkSingleSelection *s) { return s->b.selected; }
void gtk_single_selection_set_selected (GtkSingleSelection *s, guint pos)
{
  if (pos != GTK_INVALID_LIST_POSITION && pos >= sel_n (&s->b)) pos = GTK_INVALID_LIST_POSITION;
  single_select (&s->b, pos, true);
}
gpointer gtk_single_selection_get_selected_item (GtkSingleSelection *s)
{
  if (s->b.selected == GTK_INVALID_LIST_POSITION || !s->b.model) return nullptr;
  gpointer it = g_list_model_get_item (s->b.model, s->b.selected);
  if (it) g_object_unref (it);   /* transfer none: the model keeps it */
  return it;
}
gboolean gtk_single_selection_get_autoselect (GtkSingleSelection *s) { return s->b.autoselect; }
void gtk_single_selection_set_autoselect (GtkSingleSelection *s, gboolean a)
{
  s->b.autoselect = a;
  if (a && s->b.selected == GTK_INVALID_LIST_POSITION && sel_n (&s->b) > 0) single_select (&s->b, 0, true);
  g_object_notify (G_OBJECT (s), "autoselect");
}
gboolean gtk_single_selection_get_can_unselect (GtkSingleSelection *s) { return s->b.can_unselect; }
void gtk_single_selection_set_can_unselect (GtkSingleSelection *s, gboolean c) { s->b.can_unselect = c; g_object_notify (G_OBJECT (s), "can-unselect"); }
GtkMultiSelection *gtk_multi_selection_new (GListModel *model) { return (GtkMultiSelection *) sel_new (GTK_TYPE_MULTI_SELECTION, model); }
GListModel *gtk_multi_selection_get_model (GtkMultiSelection *s) { return s->b.model; }
void gtk_multi_selection_set_model (GtkMultiSelection *s, GListModel *m) { sel_set_model (&s->b, m); }
} /* extern "C" */

/* ======================================================================
 * GtkListItem (GTK 4) and the factories
 * ====================================================================== */
struct _GtkListItem4 {
  GObject parent;
  gpointer item;
  GtkWidget *child;
  guint position;
  gboolean selected, selectable, activatable, focusable;
  GtkWidget *owner;   /* the view */
};
typedef struct { GObjectClass parent_class; } GtkListItem4Class;
static GType list_item4_type ();
#define LI(o) ((GtkListItem4 *) (o))

static void list_item4_init (GTypeInstance *i, gpointer)
{
  auto *li = LI (i);
  li->position = GTK_INVALID_LIST_POSITION;
  li->selectable = li->activatable = li->focusable = TRUE;
}
static void list_item4_class_init (gpointer klass, gpointer)
{
  G_OBJECT_CLASS (klass)->dispose = [] (GObject *o) {
    auto *li = LI (o);
    g_clear_object (&li->item);
    if (li->child) gtk_list_item_set_child (li, nullptr);
    G_OBJECT_CLASS (g_type_class_peek (G_TYPE_OBJECT))->dispose (o);
  };
  gtkqt_prop (klass, g_param_spec_object ("item", nullptr, nullptr, G_TYPE_OBJECT, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_object (v, LI (o)->item); });
  gtkqt_prop (klass, g_param_spec_uint ("position", nullptr, nullptr, 0, G_MAXUINT, GTK_INVALID_LIST_POSITION, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_uint (v, LI (o)->position); });
  gtkqt_prop (klass, g_param_spec_boolean ("selected", nullptr, nullptr, FALSE, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, LI (o)->selected); });
  gtkqt_prop (klass, g_param_spec_object ("child", nullptr, nullptr, GTK_TYPE_WIDGET, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_list_item_set_child (o, (GtkWidget *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, LI (o)->child); });
  gtkqt_prop (klass, g_param_spec_boolean ("selectable", nullptr, nullptr, TRUE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { LI (o)->selectable = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, LI (o)->selectable); });
  gtkqt_prop (klass, g_param_spec_boolean ("activatable", nullptr, nullptr, TRUE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { LI (o)->activatable = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, LI (o)->activatable); });
  gtkqt_prop (klass, g_param_spec_boolean ("focusable", nullptr, nullptr, TRUE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { LI (o)->focusable = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, LI (o)->focusable); });
}
static GType list_item4_type ()
{
  static GType t = 0;
  if (!t) {
    /* GTK 1 has a GtkListItem widget too: only one can have the name */
    const char *name = g_type_from_name ("GtkListItem") ? "GtkQtListItem4" : "GtkListItem";
    t = g_type_register_static_simple (G_TYPE_OBJECT, name, sizeof (GtkListItem4Class), list_item4_class_init,
                                       sizeof (GtkListItem4), list_item4_init, (GTypeFlags) 0);
  }
  return t;
}

/* a row's widget belongs to the view: shown in its viewport */
static QWidget *view_viewport (GtkWidget *view);
static void item_child_attach (GtkListItem4 *li)
{
  if (!li->child || !li->owner) return;
  GtkWidget *c = li->child;
  c->parent = li->owner;
  if (QWidget *cw = gtkqt_qw (c)) {
    cw->setParent (view_viewport (li->owner));
    gtkqt_sync_visible (c);
  }
}

extern "C" {
GType gtkqt_list_item4_get_type (void) { return list_item4_type (); }
gpointer gtk_list_item_get_item (gpointer s) { return LI (s)->item; }
guint gtk_list_item_get_position (gpointer s) { return LI (s)->position; }
gboolean gtk_list_item_get_selected (gpointer s) { return LI (s)->selected; }
GtkWidget *gtk_list_item_get_child (gpointer s) { return LI (s)->child; }
void gtk_list_item_set_child (gpointer s, GtkWidget *child)
{
  auto *li = LI (s);
  if (child == li->child) return;
  if (GtkWidget *old = li->child) {
    li->child = nullptr;
    if (QWidget *cw = gtkqt_qw (old)) { cw->hide (); cw->setParent (nullptr); }
    old->parent = nullptr;
    g_object_unref (old);
  }
  if (child) {
    li->child = (GtkWidget *) g_object_ref_sink (child);
    item_child_attach (li);
  }
  g_object_notify (G_OBJECT (s), "child");
}
gboolean gtk_list_item_get_selectable (gpointer s) { return LI (s)->selectable; }
void gtk_list_item_set_selectable (gpointer s, gboolean v) { LI (s)->selectable = v; }
gboolean gtk_list_item_get_activatable (gpointer s) { return LI (s)->activatable; }
void gtk_list_item_set_activatable (gpointer s, gboolean v) { LI (s)->activatable = v; }
gboolean gtk_list_item_get_focusable (gpointer s) { return LI (s)->focusable; }
void gtk_list_item_set_focusable (gpointer s, gboolean v) { LI (s)->focusable = v; }
void gtk_list_item_set_accessible_description (gpointer, const char *) {}
void gtk_list_item_set_accessible_label (gpointer, const char *) {}
} /* extern "C" */

struct _GtkListItemFactory { GObject parent; };
typedef struct {
  GObjectClass parent_class;
  void (*setup) (GtkListItemFactory *f, GObject *item);
  void (*teardown) (GtkListItemFactory *f, GObject *item);
  void (*bind) (GtkListItemFactory *f, GObject *item);
  void (*unbind) (GtkListItemFactory *f, GObject *item);
} GtkListItemFactoryClass;
G_DEFINE_ABSTRACT_TYPE (GtkListItemFactory, gtk_list_item_factory, G_TYPE_OBJECT)
static void gtk_list_item_factory_init (GtkListItemFactory *) {}
static void gtk_list_item_factory_class_init (GtkListItemFactoryClass *) {}

struct _GtkSignalListItemFactory { GtkListItemFactory parent; };
typedef struct { GtkListItemFactoryClass parent_class; } GtkSignalListItemFactoryClass;
G_DEFINE_TYPE (GtkSignalListItemFactory, gtk_signal_list_item_factory, GTK_TYPE_LIST_ITEM_FACTORY)
static void gtk_signal_list_item_factory_init (GtkSignalListItemFactory *) {}
static void gtk_signal_list_item_factory_class_init (GtkSignalListItemFactoryClass *k)
{
  GType t = G_TYPE_FROM_CLASS (k);
  for (const char *sig : { "setup", "bind", "unbind", "teardown" })
    g_signal_new (sig, t, G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_OBJECT);
  auto *fk = (GtkListItemFactoryClass *) k;
  fk->setup = [] (GtkListItemFactory *f, GObject *i) { g_signal_emit_by_name (f, "setup", i); };
  fk->bind = [] (GtkListItemFactory *f, GObject *i) { g_signal_emit_by_name (f, "bind", i); };
  fk->unbind = [] (GtkListItemFactory *f, GObject *i) { g_signal_emit_by_name (f, "unbind", i); };
  fk->teardown = [] (GtkListItemFactory *f, GObject *i) { g_signal_emit_by_name (f, "teardown", i); };
}
extern "C" GtkListItemFactory *gtk_signal_list_item_factory_new (void)
{
  return (GtkListItemFactory *) g_object_new (GTK_TYPE_SIGNAL_LIST_ITEM_FACTORY, nullptr);
}
#define FACTORY_CLASS(f) ((GtkListItemFactoryClass *) G_OBJECT_GET_CLASS (f))
static void factory_call (GtkListItemFactory *f, void (*GtkListItemFactoryClass::*fn) (GtkListItemFactory *, GObject *), GObject *i)
{
  if (f && FACTORY_CLASS (f)->*fn) (FACTORY_CLASS (f)->*fn) (f, i);
}

/* ======================================================================
 * GtkListView, GtkGridView, GtkColumnView
 *
 * One scroll area for all three. A row is one cell per column: a list or
 * grid view has one column with the view's factory; a column view has a
 * cell per visible GtkColumnViewColumn, each made by that column's factory.
 * ====================================================================== */
enum ViewMode { VM_LIST, VM_GRID, VM_COLUMNS };

struct _GtkColumnViewColumn {
  GObject parent;
  GtkWidget *view;   /* the column view, weak */
  char *title, *id;
  GtkListItemFactory *factory;
  int fixed_width;
  gboolean expand, resizable, visible;
  gpointer sorter;
};
typedef struct { GObjectClass parent_class; } GtkColumnViewColumnClass;

struct ItemViewData {
  GtkWidget *self;
  ViewMode mode;
  GListModel *model = nullptr;   /* a GtkSelectionModel */
  GtkListItemFactory *factory = nullptr;
  gulong items_id = 0, sel_id = 0;
  guint min_cols = 1, max_cols = 7;
  bool single_click = false, rubberband = false, separators = false, col_separators = false, reorderable = true;
  /* column view */
  GListStore *columns = nullptr;
  std::vector<GtkColumnViewColumn *> shown;   /* visible columns, in order */
  GtkColumnViewColumn *sort_col = nullptr;
  GtkSortType sort_order = GTK_SORT_ASCENDING;
  GtkSorter *sorter = nullptr;   /* the GtkColumnViewSorter, made when asked */
  ~ItemViewData () { if (sorter) g_object_unref (sorter); }
  /* rows */
  std::map<guint, std::vector<GtkListItem4 *>> bound;   /* position -> a cell per column */
  std::map<gpointer, QList<GtkListItem4 *>> pool;       /* set up, not bound; per column (nullptr: list/grid) */
  std::vector<int> colw;                                /* measured widths */
  int row_h = 0;
  guint cursor = GTK_INVALID_LIST_POSITION, anchor = GTK_INVALID_LIST_POSITION;

  size_t ncols () const { return mode == VM_COLUMNS ? shown.size () : 1; }
  gpointer key_of (size_t c) const { return mode == VM_COLUMNS ? (c < shown.size () ? shown[c] : nullptr) : nullptr; }
  GtkListItemFactory *factory_of_key (gpointer k) const { return k ? ((GtkColumnViewColumn *) k)->factory : factory; }
  GtkListItemFactory *factory_of (size_t c) const { return mode == VM_COLUMNS ? (c < shown.size () ? shown[c]->factory : nullptr) : factory; }
  int item_w () const { return colw.empty () ? 0 : colw[0]; }
};

static void view_clear (ItemViewData *d, bool destroy_pool);

class GtkQtItemView : public QAbstractScrollArea {
public:
  ItemViewData *d = nullptr;
  bool laying = false;
  QHeaderView *header = nullptr;
  QStandardItemModel *header_model = nullptr;
  GtkQtItemView (ItemViewData *data) : d (data)
  {
    setFocusPolicy (Qt::StrongFocus);
    viewport ()->setAutoFillBackground (true);
    viewport ()->setBackgroundRole (QPalette::Base);
    if (d->mode == VM_COLUMNS) {
      header = new QHeaderView (Qt::Horizontal, this);
      header_model = new QStandardItemModel (header);
      header->setModel (header_model);
      header->setSectionsClickable (true);
      header->setSectionsMovable (true);
      header->setHighlightSections (false);
      header->setStretchLastSection (false);
      /* a column the user resizes keeps that width, as GTK sets its fixed-width */
      QObject::connect (header, &QHeaderView::sectionResized, this, [this] (int i, int, int size) {
        if (laying) return;
        if (i >= 0 && i < (int) d->shown.size ()) {
          d->shown[i]->fixed_width = size;
          g_object_notify (G_OBJECT (d->shown[i]), "fixed-width");
        }
        relayout ();
      });
      QObject::connect (header, &QHeaderView::sectionClicked, this, [this] (int i) { header_clicked (i); });
      QObject::connect (header, &QHeaderView::sectionMoved, this, [this] (int, int, int) { header_moved (); });
    }
  }
  guint n () const { return d && d->model ? g_list_model_get_n_items (d->model) : 0; }
  int header_h () const { return header ? header->sizeHint ().height () : 0; }
  int cols () const
  {
    if (d->mode != VM_GRID) return 1;
    int w = qMax (1, d->item_w ());
    int c = qMax (1, viewport ()->width () / w);
    return qBound ((int) d->min_cols, c, (int) qMax (d->min_cols, d->max_cols));
  }
  int col_w () const { return d->mode == VM_GRID ? viewport ()->width () / cols () : viewport ()->width (); }
  int rowh () const { return qMax (1, d->row_h ? d->row_h : 24); }
  int hoff () const { return d->mode == VM_COLUMNS ? horizontalScrollBar ()->value () : 0; }
  int total_w () const
  {
    if (d->mode != VM_COLUMNS || !header) return viewport ()->width ();
    int w = 0;
    for (int i = 0; i < header->count (); i++) w += header->sectionSize (i);
    return w;
  }
  /* the whole row (or grid cell) at pos, in viewport coordinates */
  QRect rect_of (guint pos) const
  {
    int c = cols ();
    int row = (int) (pos / c), col = (int) (pos % c);
    if (d->mode == VM_COLUMNS)
      return QRect (-hoff (), row * rowh () - verticalScrollBar ()->value (), qMax (total_w (), viewport ()->width ()), rowh ());
    return QRect (col * col_w (), row * rowh () - verticalScrollBar ()->value (), col_w (), rowh ());
  }
  /* one column's cell of a column view row */
  QRect cell_rect (guint pos, size_t c) const
  {
    QRect r = rect_of (pos);
    if (d->mode != VM_COLUMNS || !header) return r;
    return QRect (header->sectionViewportPosition ((int) c), r.y (), header->sectionSize ((int) c), r.height ());
  }
  guint pos_at (QPoint p) const
  {
    int row = (p.y () + verticalScrollBar ()->value ()) / rowh ();
    int col = d->mode == VM_GRID ? qMin (p.x () / qMax (1, col_w ()), cols () - 1) : 0;
    if (row < 0 || p.x () < 0 || p.y () < 0) return GTK_INVALID_LIST_POSITION;
    guint pos = (guint) row * cols () + col;
    return pos < n () ? pos : GTK_INVALID_LIST_POSITION;
  }
  QSize sizeHint () const override
  {
    int c = d->mode == VM_GRID ? (int) d->min_cols : 1;
    int w;
    if (d->mode == VM_COLUMNS) {
      w = 0;
      for (size_t i = 0; i < d->ncols (); i++) w += i < d->colw.size () ? d->colw[i] : 60;
      w = qMax (w, 60);
    } else w = (d->item_w () ? d->item_w () : 100) * c;
    int rows = (int) ((n () + c - 1) / c);
    return QSize (w + frameWidth () * 2, qMin (rows, 10) * rowh () + header_h () + frameWidth () * 2);
  }
  QSize minimumSizeHint () const override { return QSize (d->mode == VM_COLUMNS ? 40 : qMax (40, d->item_w ()), rowh () + header_h ()); }
  void relayout ();
  void measure ();
  void sync_header ();
  void header_clicked (int section);
  void header_moved ();
  void activate (guint pos);
  void click (guint pos, Qt::KeyboardModifiers mods);
protected:
  void resizeEvent (QResizeEvent *e) override { QAbstractScrollArea::resizeEvent (e); sync_header (); relayout (); }
  void scrollContentsBy (int dx, int) override
  {
    if (header && dx) header->setOffset (hoff ());
    relayout ();
  }
  void place_header ()
  {
    if (!header) return;
    QRect vg = viewport ()->geometry ();
    header->setGeometry (vg.x (), vg.y () - header_h (), vg.width (), header_h ());
  }
  void paintEvent (QPaintEvent *) override
  {
    if (!d->model) return;
    QPainter p (viewport ());
    QColor hl = palette ().color (hasFocus () ? QPalette::Active : QPalette::Inactive, QPalette::Highlight);
    for (auto &b : d->bound) {
      QRect r = rect_of (b.first);
      if (!b.second.empty () && b.second[0]->selected) p.fillRect (r, hl);
      p.setPen (palette ().color (QPalette::Midlight));
      if (d->separators && d->mode != VM_GRID) p.drawLine (r.bottomLeft (), r.bottomRight ());
      if (d->col_separators && header)
        for (int c = 0; c + 1 < header->count (); c++) {
          int x = header->sectionViewportPosition (c) + header->sectionSize (c) - 1;
          p.drawLine (x, r.top (), x, r.bottom ());
        }
      if (b.first == d->cursor && hasFocus ()) {
        QStyleOptionFocusRect o;
        o.initFrom (this);
        o.rect = r.adjusted (1, 1, -1, -1);
        style ()->drawPrimitive (QStyle::PE_FrameFocusRect, &o, &p, this);
      }
    }
  }
  void mousePressEvent (QMouseEvent *e) override;
  void mouseDoubleClickEvent (QMouseEvent *e) override;
  void keyPressEvent (QKeyEvent *e) override;
  void focusInEvent (QFocusEvent *e) override { QAbstractScrollArea::focusInEvent (e); viewport ()->update (); }
  void focusOutEvent (QFocusEvent *e) override { QAbstractScrollArea::focusOutEvent (e); viewport ()->update (); }
};

static ItemViewData *vdata (GtkWidget *w) { return (ItemViewData *) g_object_get_data (G_OBJECT (w), "gtkqt-itemview"); }
static GtkQtItemView *vq (GtkWidget *w) { return dynamic_cast<GtkQtItemView *> (gtkqt_qw (w)); }
static QWidget *view_viewport (GtkWidget *view) { GtkQtItemView *q = vq (view); return q ? q->viewport () : nullptr; }

static void item_paint_selected (GtkListItem4 *li)
{
  if (!li->child) return;
  QWidget *cw = gtkqt_qw (li->child);
  if (!cw) return;
  QPalette p = cw->palette ();
  QPalette app = QApplication::palette ();
  p.setColor (QPalette::WindowText, app.color (li->selected ? QPalette::HighlightedText : QPalette::WindowText));
  p.setColor (QPalette::Text, app.color (li->selected ? QPalette::HighlightedText : QPalette::Text));
  cw->setPalette (p);
}

static void item_bind (ItemViewData *d, GtkListItem4 *li, guint pos, size_t col)
{
  li->position = pos;
  li->item = d->model ? g_list_model_get_item (d->model, pos) : nullptr;
  li->selected = d->model && GTK_IS_SELECTION_MODEL (d->model) && gtk_selection_model_is_selected (GTK_SELECTION_MODEL (d->model), pos);
  factory_call (d->factory_of (col), &GtkListItemFactoryClass::bind, G_OBJECT (li));
  item_paint_selected (li);
}
static void item_unbind (ItemViewData *d, GtkListItem4 *li, size_t col)
{
  factory_call (d->factory_of (col), &GtkListItemFactoryClass::unbind, G_OBJECT (li));
  g_clear_object (&li->item);
  li->position = GTK_INVALID_LIST_POSITION;
  li->selected = FALSE;
  if (li->child) if (QWidget *cw = gtkqt_qw (li->child)) cw->hide ();
}
static GtkListItem4 *item_get (ItemViewData *d, size_t col)
{
  QList<GtkListItem4 *> &pool = d->pool[d->key_of (col)];
  if (!pool.isEmpty ()) return pool.takeLast ();
  auto *li = (GtkListItem4 *) g_object_new (list_item4_type (), nullptr);
  li->owner = d->self;
  factory_call (d->factory_of (col), &GtkListItemFactoryClass::setup, G_OBJECT (li));
  return li;
}
static void item_destroy (GtkListItemFactory *f, GtkListItem4 *li)
{
  factory_call (f, &GtkListItemFactoryClass::teardown, G_OBJECT (li));
  li->owner = nullptr;
  g_object_unref (li);
}
static void row_unbind (ItemViewData *d, std::vector<GtkListItem4 *> &row)
{
  for (size_t c = 0; c < row.size (); c++) { item_unbind (d, row[c], c); d->pool[d->key_of (c)] << row[c]; }
}
static std::vector<GtkListItem4 *> row_bind (ItemViewData *d, guint pos)
{
  std::vector<GtkListItem4 *> row;
  for (size_t c = 0; c < d->ncols (); c++) { GtkListItem4 *li = item_get (d, c); item_bind (d, li, pos, c); row.push_back (li); }
  return row;
}
/* all rows given back: the model changed, or (destroy_pool) the factories
   or columns did and the items they set up go */
static void view_clear (ItemViewData *d, bool destroy_pool)
{
  for (auto &b : d->bound) row_unbind (d, b.second);
  d->bound.clear ();
  if (destroy_pool) {
    for (auto &p : d->pool)
      for (GtkListItem4 *li : p.second) item_destroy (d->factory_of_key (p.first), li);
    d->pool.clear ();
    d->row_h = 0;
    d->colw.clear ();
  }
}
/* one column's spare cells, torn down by its factory */
static void pool_destroy (ItemViewData *d, gpointer key)
{
  auto it = d->pool.find (key);
  if (it == d->pool.end ()) return;
  QList<GtkListItem4 *> items = it->second;
  d->pool.erase (it);
  for (GtkListItem4 *li : items) item_destroy (d->factory_of_key (key), li);
}

static QSize cell_hint (GtkListItem4 *li)
{
  if (!li->child) return QSize (0, 0);
  QWidget *cw = gtkqt_qw (li->child);
  if (!cw) return QSize (0, 0);
  return cw->sizeHint ().expandedTo (cw->minimumSizeHint ());
}
static int pad_w (ItemViewData *d) { return d->mode == VM_GRID ? 12 : 8; }
static int pad_h (ItemViewData *d) { return d->mode == VM_GRID ? 8 : 4; }

/* grow the rows and columns to fit a row: GTK sizes them by the largest
   item; true if anything grew */
static bool fit_row (ItemViewData *d, std::vector<GtkListItem4 *> &row)
{
  bool grew = false;
  if (d->colw.size () < row.size ()) d->colw.resize (row.size (), 0);
  for (size_t c = 0; c < row.size (); c++) {
    QSize s = cell_hint (row[c]);
    int h = s.height () + pad_h (d), w = s.width () + pad_w (d);
    if (h > d->row_h) { d->row_h = h; grew = true; }
    if (w > d->colw[c]) { d->colw[c] = w; grew = true; }
  }
  return grew;
}

/* the first row, so the view knows its size before it is shown */
void GtkQtItemView::measure ()
{
  if (d->row_h || !n () || !d->ncols ()) return;
  for (size_t c = 0; c < d->ncols (); c++) if (!d->factory_of (c)) return;
  std::vector<GtkListItem4 *> row = row_bind (d, 0);
  for (GtkListItem4 *li : row) if (li->child) if (QWidget *cw = gtkqt_qw (li->child)) cw->adjustSize ();
  fit_row (d, row);
  d->row_h = qMax (1, d->row_h);
  row_unbind (d, row);
  sync_header ();
}

/* the header's sections follow the visible columns: titles, widths
   (fixed-width, or the measured cells; expanding columns share what is
   left), the sort indicator */
void GtkQtItemView::sync_header ()
{
  if (!header) return;
  bool was = laying;
  laying = true;
  int n = (int) d->shown.size ();
  if (header_model->columnCount () != n) header_model->setColumnCount (n);
  int used = 0, n_expand = 0;
  for (int i = 0; i < n; i++) {
    GtkColumnViewColumn *c = d->shown[i];
    header_model->setHeaderData (i, Qt::Horizontal, QString::fromUtf8 (c->title ? c->title : ""));
    int title_w = header->fontMetrics ().horizontalAdvance (QString::fromUtf8 (c->title ? c->title : "")) + 24;
    int w = c->fixed_width > 0 ? c->fixed_width : qMax (title_w, i < (int) d->colw.size () ? d->colw[i] : 0);
    header->resizeSection (i, w);
    header->setSectionResizeMode (i, c->resizable ? QHeaderView::Interactive : QHeaderView::Fixed);
    used += w;
    if (c->expand) n_expand++;
  }
  int extra = viewport ()->width () - used;
  if (extra > 0 && n_expand)
    for (int i = 0; i < n; i++)
      if (d->shown[i]->expand) header->resizeSection (i, header->sectionSize (i) + extra / n_expand);
  int si = -1;
  for (int i = 0; i < n; i++) if (d->shown[i] == d->sort_col) si = i;
  header->setSortIndicatorShown (si >= 0);
  if (si >= 0) header->setSortIndicator (si, d->sort_order == GTK_SORT_ASCENDING ? Qt::AscendingOrder : Qt::DescendingOrder);
  setViewportMargins (0, header_h (), 0, 0);
  place_header ();
  header->show ();
  laying = was;
}

void GtkQtItemView::relayout ()
{
  if (laying) return;
  laying = true;
  measure ();
  guint total = n ();
  int c = cols ();
  int rows = (int) ((total + c - 1) / c);
  verticalScrollBar ()->setRange (0, qMax (0, rows * rowh () - viewport ()->height ()));
  verticalScrollBar ()->setPageStep (viewport ()->height ());
  verticalScrollBar ()->setSingleStep (rowh ());
  if (d->mode == VM_COLUMNS) {
    horizontalScrollBar ()->setRange (0, qMax (0, total_w () - viewport ()->width ()));
    horizontalScrollBar ()->setPageStep (viewport ()->width ());
    horizontalScrollBar ()->setSingleStep (20);
    if (header) header->setOffset (hoff ());
  } else horizontalScrollBar ()->setRange (0, 0);
  int top = verticalScrollBar ()->value () / rowh ();
  int bottom = (verticalScrollBar ()->value () + viewport ()->height ()) / rowh ();
  guint first = (guint) top * c, last = MIN ((guint) (bottom + 1) * c, total);
  /* rows gone from sight go back to the pool */
  for (auto it = d->bound.begin (); it != d->bound.end ();) {
    if (it->first < first || it->first >= last) { row_unbind (d, it->second); it = d->bound.erase (it); }
    else ++it;
  }
  bool grew = false;
  for (guint pos = first; pos < last; pos++) {
    if (d->bound.count (pos)) continue;
    d->bound[pos] = row_bind (d, pos);
    grew |= fit_row (d, d->bound[pos]);
  }
  if (grew) {
    sync_header ();
    laying = false;
    relayout ();
    updateGeometry ();
    return;
  }
  for (guint pos = first; pos < last; pos++) {
    auto &row = d->bound[pos];
    for (size_t k = 0; k < row.size (); k++) {
      GtkListItem4 *li = row[k];
      if (!li->child) continue;
      QWidget *cw = gtkqt_qw (li->child);
      if (!cw) continue;
      QRect r = d->mode == VM_COLUMNS ? cell_rect (pos, k).adjusted (4, 2, -4, -2)
                                      : rect_of (pos).adjusted (pad_w (d) / 2, 2, -pad_w (d) / 2, -2);
      cw->setGeometry (r);
      if (li->child->priv->visible) cw->show ();
    }
  }
  viewport ()->update ();
  laying = false;
}

void GtkQtItemView::activate (guint pos)
{
  if (pos == GTK_INVALID_LIST_POSITION) return;
  auto it = d->bound.find (pos);
  if (it != d->bound.end () && !it->second.empty () && !it->second[0]->activatable) return;
  g_signal_emit_by_name (d->self, "activate", pos);
}

void GtkQtItemView::click (guint pos, Qt::KeyboardModifiers mods)
{
  if (!d->model || !GTK_IS_SELECTION_MODEL (d->model)) return;
  auto *sm = GTK_SELECTION_MODEL (d->model);
  auto it = d->bound.find (pos);
  if (it != d->bound.end () && !it->second.empty () && !it->second[0]->selectable) { d->cursor = pos; return; }
  if ((mods & Qt::ShiftModifier) && d->anchor != GTK_INVALID_LIST_POSITION) {
    guint a = MIN (d->anchor, pos), b = MAX (d->anchor, pos);
    gtk_selection_model_select_range (sm, a, b - a + 1, !(mods & Qt::ControlModifier));
  } else if (mods & Qt::ControlModifier) {
    if (gtk_selection_model_is_selected (sm, pos)) gtk_selection_model_unselect_item (sm, pos);
    else gtk_selection_model_select_item (sm, pos, FALSE);
    d->anchor = pos;
  } else {
    gtk_selection_model_select_item (sm, pos, TRUE);
    d->anchor = pos;
  }
  d->cursor = pos;
  viewport ()->update ();
}

void GtkQtItemView::mousePressEvent (QMouseEvent *e)
{
  setFocus (Qt::MouseFocusReason);
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
  QPoint p = e->position ().toPoint ();
#else
  QPoint p = e->pos ();
#endif
  guint pos = pos_at (p);
  if (pos == GTK_INVALID_LIST_POSITION || e->button () != Qt::LeftButton) return;
  click (pos, e->modifiers ());
  if (d->single_click && !(e->modifiers () & (Qt::ShiftModifier | Qt::ControlModifier))) activate (pos);
}
void GtkQtItemView::mouseDoubleClickEvent (QMouseEvent *e)
{
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
  guint pos = pos_at (e->position ().toPoint ());
#else
  guint pos = pos_at (e->pos ());
#endif
  if (pos != GTK_INVALID_LIST_POSITION && e->button () == Qt::LeftButton && !d->single_click) activate (pos);
}

static void view_scroll_to (GtkWidget *w, guint pos, GtkListScrollFlags flags);

void GtkQtItemView::keyPressEvent (QKeyEvent *e)
{
  guint total = n ();
  if (!total) { QAbstractScrollArea::keyPressEvent (e); return; }
  int c = cols ();
  qint64 cur = d->cursor == GTK_INVALID_LIST_POSITION ? -1 : (qint64) d->cursor;
  qint64 next = cur;
  int page = qMax (1, viewport ()->height () / rowh ()) * c;
  switch (e->key ()) {
  case Qt::Key_Up: next = cur < 0 ? 0 : cur - c; break;
  case Qt::Key_Down: next = cur < 0 ? 0 : cur + c; break;
  case Qt::Key_Left:
    if (d->mode == VM_GRID) next = cur - 1;
    else { horizontalScrollBar ()->triggerAction (QAbstractSlider::SliderSingleStepSub); return; }
    break;
  case Qt::Key_Right:
    if (d->mode == VM_GRID) next = cur + 1;
    else { horizontalScrollBar ()->triggerAction (QAbstractSlider::SliderSingleStepAdd); return; }
    break;
  case Qt::Key_Home: next = 0; break;
  case Qt::Key_End: next = total - 1; break;
  case Qt::Key_PageUp: next = cur - page; break;
  case Qt::Key_PageDown: next = cur + page; break;
  case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Space:
    if (cur >= 0) { if (e->key () == Qt::Key_Space) click ((guint) cur, e->modifiers ()); else activate ((guint) cur); }
    return;
  case Qt::Key_A:
    if ((e->modifiers () & Qt::ControlModifier) && d->model && GTK_IS_SELECTION_MODEL (d->model)) {
      gtk_selection_model_select_all (GTK_SELECTION_MODEL (d->model));
      return;
    }
    QAbstractScrollArea::keyPressEvent (e);
    return;
  default: QAbstractScrollArea::keyPressEvent (e); return;
  }
  next = qBound<qint64> (0, next, total - 1);
  if (next == cur) return;
  click ((guint) next, e->modifiers ());
  view_scroll_to (d->self, (guint) next, GTK_LIST_SCROLL_NONE);
}

static void view_items_changed (GListModel *, guint, guint, guint, ItemViewData *d)
{
  /* positions shifted: rebind what is in sight */
  view_clear (d, false);
  if (d->cursor != GTK_INVALID_LIST_POSITION && d->cursor >= (d->model ? g_list_model_get_n_items (d->model) : 0))
    d->cursor = GTK_INVALID_LIST_POSITION;
  if (GtkQtItemView *q = vq (d->self)) { q->relayout (); q->updateGeometry (); }
}
static void view_selection_changed (GtkSelectionModel *m, guint pos, guint n, ItemViewData *d)
{
  for (auto &b : d->bound)
    if (b.first >= pos && b.first < pos + n) {
      gboolean sel = gtk_selection_model_is_selected (m, b.first);
      for (GtkListItem4 *li : b.second)
        if (sel != li->selected) {
          li->selected = sel;
          item_paint_selected (li);
          g_object_notify (G_OBJECT (li), "selected");
        }
    }
  if (GtkQtItemView *q = vq (d->self)) q->viewport ()->update ();
}

static void view_set_model (GtkWidget *w, GtkSelectionModel *model)
{
  ItemViewData *d = vdata (w);
  if ((GListModel *) model == d->model) return;
  view_clear (d, false);
  if (d->model) {
    g_signal_handler_disconnect (d->model, d->items_id);
    if (d->sel_id) g_signal_handler_disconnect (d->model, d->sel_id);
    g_object_unref (d->model);
  }
  d->model = model ? (GListModel *) g_object_ref (model) : nullptr;
  d->items_id = d->sel_id = 0;
  d->cursor = d->anchor = GTK_INVALID_LIST_POSITION;
  if (d->model) {
    d->items_id = g_signal_connect (d->model, "items-changed", G_CALLBACK (view_items_changed), d);
    if (GTK_IS_SELECTION_MODEL (d->model))
      d->sel_id = g_signal_connect (d->model, "selection-changed", G_CALLBACK (view_selection_changed), d);
  }
  d->row_h = 0;
  d->colw.clear ();
  if (GtkQtItemView *q = vq (w)) { q->relayout (); q->updateGeometry (); }
  g_object_notify (G_OBJECT (w), "model");
}
static void view_set_factory (GtkWidget *w, GtkListItemFactory *f)
{
  ItemViewData *d = vdata (w);
  if (f == d->factory) return;
  view_clear (d, true);   /* items were set up by the old factory */
  if (f) g_object_ref_sink (f);
  if (d->factory) g_object_unref (d->factory);
  d->factory = f;
  if (GtkQtItemView *q = vq (w)) { q->relayout (); q->updateGeometry (); }
  g_object_notify (G_OBJECT (w), "factory");
}

/* the column view's columns changed (added, removed, shown, hidden, a
   factory): every cell is made again */
static void columns_changed (ItemViewData *d)
{
  view_clear (d, false);
  d->shown.clear ();
  guint n = d->columns ? g_list_model_get_n_items (G_LIST_MODEL (d->columns)) : 0;
  for (guint i = 0; i < n; i++) {
    auto *c = (GtkColumnViewColumn *) g_list_model_get_item (G_LIST_MODEL (d->columns), i);
    if (c->visible) d->shown.push_back (c);
    g_object_unref (c);   /* the store keeps it */
  }
  /* hidden columns' cells go; the others keep theirs */
  std::vector<gpointer> gone;
  for (auto &p : d->pool)
    if (std::find (d->shown.begin (), d->shown.end (), (GtkColumnViewColumn *) p.first) == d->shown.end ()) gone.push_back (p.first);
  for (gpointer k : gone) pool_destroy (d, k);
  d->row_h = 0;
  d->colw.clear ();
  if (GtkQtItemView *q = vq (d->self)) { q->sync_header (); q->relayout (); q->updateGeometry (); }
}

void GtkQtItemView::header_clicked (int section)
{
  if (section < 0 || section >= (int) d->shown.size ()) return;
  GtkColumnViewColumn *c = d->shown[section];
  if (!c->sorter) return;   /* GTK sorts only by columns with a sorter */
  GtkSortType order = d->sort_col == c && d->sort_order == GTK_SORT_ASCENDING ? GTK_SORT_DESCENDING : GTK_SORT_ASCENDING;
  gtk_column_view_sort_by_column ((GtkColumnView *) d->self, c, order);
}
/* columns dragged to a new place: the program sees the new order */
void GtkQtItemView::header_moved ()
{
  if (!d->columns || laying) return;
  std::vector<GtkColumnViewColumn *> order;
  for (int v = 0; v < header->count (); v++) order.push_back (d->shown[header->logicalIndex (v)]);
  laying = true;
  /* back to the plain section order before the columns are rebuilt */
  for (int i = 0; i < header->count (); i++) header->moveSection (header->visualIndex (i), i);
  laying = false;
  /* hidden columns keep their places; the visible ones take the new order */
  guint n = g_list_model_get_n_items (G_LIST_MODEL (d->columns));
  std::vector<GtkColumnViewColumn *> all;
  for (guint i = 0; i < n; i++) {
    auto *c = (GtkColumnViewColumn *) g_list_model_get_item (G_LIST_MODEL (d->columns), i);
    all.push_back (c);
  }
  size_t k = 0;
  for (auto &c : all) if (c->visible) { GtkColumnViewColumn *nc = order[k++]; g_object_ref (nc); g_object_unref (c); c = nc; }
  g_list_store_splice (d->columns, 0, n, (gpointer *) all.data (), n);
  for (auto *c : all) g_object_unref (c);
  columns_changed (d);
}

static void view_dispose (GObject *o)
{
  if (ItemViewData *d = vdata (GTK_WIDGET (o))) {
    view_clear (d, true);
    if (d->model) {
      g_signal_handler_disconnect (d->model, d->items_id);
      if (d->sel_id) g_signal_handler_disconnect (d->model, d->sel_id);
      g_clear_object (&d->model);
    }
    g_clear_object (&d->factory);
    if (d->columns) {
      guint n = g_list_model_get_n_items (G_LIST_MODEL (d->columns));
      for (guint i = 0; i < n; i++) {
        auto *c = (GtkColumnViewColumn *) g_list_model_get_item (G_LIST_MODEL (d->columns), i);
        c->view = nullptr;
        g_object_unref (c);
      }
      d->shown.clear ();
      g_clear_object (&d->columns);
    }
  }
}

static QObject *view_create (GtkWidget *w) { return new GtkQtItemView (vdata (w)); }

static void view_common_class (gpointer klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), view_create);
  gtkqt_prop (klass, g_param_spec_object ("model", nullptr, nullptr, GTK_TYPE_SELECTION_MODEL, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { view_set_model (GTK_WIDGET (o), (GtkSelectionModel *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, vdata (GTK_WIDGET (o))->model); });
  gtkqt_prop (klass, g_param_spec_boolean ("single-click-activate", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { vdata (GTK_WIDGET (o))->single_click = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, vdata (GTK_WIDGET (o))->single_click); });
  gtkqt_prop (klass, g_param_spec_boolean ("enable-rubberband", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { vdata (GTK_WIDGET (o))->rubberband = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, vdata (GTK_WIDGET (o))->rubberband); });
  g_signal_new ("activate", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_UINT);
}
static void view_factory_prop (gpointer klass)
{
  gtkqt_prop (klass, g_param_spec_object ("factory", nullptr, nullptr, GTK_TYPE_LIST_ITEM_FACTORY, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { view_set_factory (GTK_WIDGET (o), (GtkListItemFactory *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, vdata (GTK_WIDGET (o))->factory); });
}

struct _GtkListView { GtkWidget parent; };
typedef struct { GtkWidgetClass parent_class; } GtkListViewClass;
struct _GtkGridView { GtkWidget parent; };
typedef struct { GtkWidgetClass parent_class; } GtkGridViewClass;
struct _GtkColumnView { GtkWidget parent; };
typedef struct { GtkWidgetClass parent_class; } GtkColumnViewClass;
G_DEFINE_TYPE (GtkListView, gtk_list_view, GTK_TYPE_WIDGET)
G_DEFINE_TYPE (GtkGridView, gtk_grid_view, GTK_TYPE_WIDGET)
G_DEFINE_TYPE (GtkColumnView, gtk_column_view, GTK_TYPE_WIDGET)

static void view_init (GtkWidget *w, ViewMode mode)
{
  auto *d = new ItemViewData;
  d->self = w;
  d->mode = mode;
  if (mode == VM_COLUMNS) d->columns = g_list_store_new (gtk_column_view_column_get_type ());
  g_object_set_data_full (G_OBJECT (w), "gtkqt-itemview", d, [] (gpointer p) { delete (ItemViewData *) p; });
}
static void gtk_list_view_init (GtkListView *v) { view_init (GTK_WIDGET (v), VM_LIST); }
static void gtk_grid_view_init (GtkGridView *v) { view_init (GTK_WIDGET (v), VM_GRID); }
static void gtk_column_view_init (GtkColumnView *v) { view_init (GTK_WIDGET (v), VM_COLUMNS); }
static void gtk_list_view_class_init (GtkListViewClass *k)
{
  G_OBJECT_CLASS (k)->dispose = [] (GObject *o) { view_dispose (o); G_OBJECT_CLASS (gtk_list_view_parent_class)->dispose (o); };
  view_common_class (k);
  view_factory_prop (k);
  gtkqt_prop (k, g_param_spec_boolean ("show-separators", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_list_view_set_show_separators (GTK_LIST_VIEW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, vdata (GTK_WIDGET (o))->separators); });
}
static void gtk_grid_view_class_init (GtkGridViewClass *k)
{
  G_OBJECT_CLASS (k)->dispose = [] (GObject *o) { view_dispose (o); G_OBJECT_CLASS (gtk_grid_view_parent_class)->dispose (o); };
  view_common_class (k);
  view_factory_prop (k);
  gtkqt_prop (k, g_param_spec_uint ("min-columns", nullptr, nullptr, 1, G_MAXUINT, 1, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_grid_view_set_min_columns (GTK_GRID_VIEW (o), g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, vdata (GTK_WIDGET (o))->min_cols); });
  gtkqt_prop (k, g_param_spec_uint ("max-columns", nullptr, nullptr, 1, G_MAXUINT, 7, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_grid_view_set_max_columns (GTK_GRID_VIEW (o), g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, vdata (GTK_WIDGET (o))->max_cols); });
}
static void gtk_column_view_class_init (GtkColumnViewClass *k)
{
  G_OBJECT_CLASS (k)->dispose = [] (GObject *o) { view_dispose (o); G_OBJECT_CLASS (gtk_column_view_parent_class)->dispose (o); };
  view_common_class (k);
  gtkqt_prop (k, g_param_spec_object ("columns", nullptr, nullptr, G_TYPE_LIST_MODEL, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_object (v, vdata (GTK_WIDGET (o))->columns); });
  gtkqt_prop (k, g_param_spec_boolean ("show-row-separators", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_column_view_set_show_row_separators (GTK_COLUMN_VIEW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, vdata (GTK_WIDGET (o))->separators); });
  gtkqt_prop (k, g_param_spec_boolean ("show-column-separators", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_column_view_set_show_column_separators (GTK_COLUMN_VIEW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, vdata (GTK_WIDGET (o))->col_separators); });
  gtkqt_prop (k, g_param_spec_boolean ("reorderable", nullptr, nullptr, TRUE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_column_view_set_reorderable (GTK_COLUMN_VIEW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, vdata (GTK_WIDGET (o))->reorderable); });
}

static void view_scroll_to (GtkWidget *w, guint pos, GtkListScrollFlags flags)
{
  ItemViewData *d = vdata (w);
  GtkQtItemView *q = vq (w);
  if (!q || !d->model || pos >= g_list_model_get_n_items (d->model)) return;
  /* rows coming into sight can be bigger and change the layout: again
     until the item stays put */
  for (int tries = 0; tries < 4; tries++) {
    q->relayout ();
    QRect r = q->rect_of (pos);
    QScrollBar *sb = q->verticalScrollBar ();
    if (r.top () < 0) sb->setValue (sb->value () + r.top ());
    else if (r.bottom () >= q->viewport ()->height ()) sb->setValue (sb->value () + r.bottom () - q->viewport ()->height () + 1);
    else break;
  }
  if (flags & GTK_LIST_SCROLL_SELECT && GTK_IS_SELECTION_MODEL (d->model)) gtk_selection_model_select_item (GTK_SELECTION_MODEL (d->model), pos, TRUE);
  if (flags & GTK_LIST_SCROLL_FOCUS) { d->cursor = pos; q->setFocus (); }
  q->viewport ()->update ();
}

/* the constructors take the model and the factory (transfer full) */
static GtkWidget *view_new (GType t, GtkSelectionModel *model, GtkListItemFactory *factory)
{
  auto *w = (GtkWidget *) g_object_new (t, nullptr);
  if (factory) { view_set_factory (w, factory); g_object_unref (factory); }
  if (model) { view_set_model (w, model); g_object_unref (model); }
  return w;
}
static void view_relayout (GtkWidget *w, bool remeasure)
{
  ItemViewData *d = vdata (w);
  if (remeasure) { view_clear (d, false); d->row_h = 0; d->colw.clear (); }
  if (GtkQtItemView *q = vq (w)) { q->sync_header (); q->relayout (); q->updateGeometry (); }
}

/* ---------- GtkColumnViewColumn ---------- */
G_DEFINE_TYPE (GtkColumnViewColumn, gtk_column_view_column, G_TYPE_OBJECT)
static void gtk_column_view_column_init (GtkColumnViewColumn *c) { c->fixed_width = -1; c->resizable = FALSE; c->visible = TRUE; }
#define CVC(o) ((GtkColumnViewColumn *) (o))
static void column_changed (GtkColumnViewColumn *c, bool cells)
{
  if (!c->view) return;
  if (cells) columns_changed (vdata (c->view));
  else view_relayout (c->view, false);
}
static void gtk_column_view_column_class_init (GtkColumnViewColumnClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    auto *c = CVC (o);
    g_free (c->title);
    g_free (c->id);
    g_clear_object (&c->factory);
    if (c->sorter) g_object_unref (c->sorter);
    G_OBJECT_CLASS (gtk_column_view_column_parent_class)->finalize (o);
  };
  gtkqt_prop (k, g_param_spec_string ("title", nullptr, nullptr, nullptr, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_column_view_column_set_title (CVC (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, CVC (o)->title); });
  gtkqt_prop (k, g_param_spec_string ("id", nullptr, nullptr, nullptr, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_column_view_column_set_id (CVC (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, CVC (o)->id); });
  gtkqt_prop (k, g_param_spec_object ("factory", nullptr, nullptr, GTK_TYPE_LIST_ITEM_FACTORY, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_column_view_column_set_factory (CVC (o), (GtkListItemFactory *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, CVC (o)->factory); });
  gtkqt_prop (k, g_param_spec_int ("fixed-width", nullptr, nullptr, -1, G_MAXINT, -1, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_column_view_column_set_fixed_width (CVC (o), g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, CVC (o)->fixed_width); });
  gtkqt_prop (k, g_param_spec_boolean ("expand", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_column_view_column_set_expand (CVC (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, CVC (o)->expand); });
  gtkqt_prop (k, g_param_spec_boolean ("resizable", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_column_view_column_set_resizable (CVC (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, CVC (o)->resizable); });
  gtkqt_prop (k, g_param_spec_boolean ("visible", nullptr, nullptr, TRUE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_column_view_column_set_visible (CVC (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, CVC (o)->visible); });
  gtkqt_prop (k, g_param_spec_object ("sorter", nullptr, nullptr, G_TYPE_OBJECT, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_column_view_column_set_sorter (CVC (o), g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, CVC (o)->sorter); });
  gtkqt_prop (k, g_param_spec_object ("column-view", nullptr, nullptr, GTK_TYPE_WIDGET, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_object (v, CVC (o)->view); });
}

extern "C" {
GtkWidget *gtk_list_view_new (GtkSelectionModel *model, GtkListItemFactory *factory) { return view_new (GTK_TYPE_LIST_VIEW, model, factory); }
GtkSelectionModel *gtk_list_view_get_model (GtkListView *v) { return (GtkSelectionModel *) vdata (GTK_WIDGET (v))->model; }
void gtk_list_view_set_model (GtkListView *v, GtkSelectionModel *m) { view_set_model (GTK_WIDGET (v), m); }
GtkListItemFactory *gtk_list_view_get_factory (GtkListView *v) { return vdata (GTK_WIDGET (v))->factory; }
void gtk_list_view_set_factory (GtkListView *v, GtkListItemFactory *f) { view_set_factory (GTK_WIDGET (v), f); }
void gtk_list_view_set_show_separators (GtkListView *v, gboolean s)
{
  vdata (GTK_WIDGET (v))->separators = s;
  if (GtkQtItemView *q = vq (GTK_WIDGET (v))) q->viewport ()->update ();
}
gboolean gtk_list_view_get_show_separators (GtkListView *v) { return vdata (GTK_WIDGET (v))->separators; }
void gtk_list_view_set_single_click_activate (GtkListView *v, gboolean s) { vdata (GTK_WIDGET (v))->single_click = s; }
gboolean gtk_list_view_get_single_click_activate (GtkListView *v) { return vdata (GTK_WIDGET (v))->single_click; }
void gtk_list_view_set_enable_rubberband (GtkListView *v, gboolean e) { vdata (GTK_WIDGET (v))->rubberband = e; }
gboolean gtk_list_view_get_enable_rubberband (GtkListView *v) { return vdata (GTK_WIDGET (v))->rubberband; }
void gtk_list_view_set_tab_behavior (GtkListView *, GtkListTabBehavior) {}
void gtk_list_view_scroll_to (GtkListView *v, guint pos, GtkListScrollFlags flags, GtkScrollInfo *) { view_scroll_to (GTK_WIDGET (v), pos, flags); }

GtkWidget *gtk_grid_view_new (GtkSelectionModel *model, GtkListItemFactory *factory) { return view_new (GTK_TYPE_GRID_VIEW, model, factory); }
GtkSelectionModel *gtk_grid_view_get_model (GtkGridView *v) { return (GtkSelectionModel *) vdata (GTK_WIDGET (v))->model; }
void gtk_grid_view_set_model (GtkGridView *v, GtkSelectionModel *m) { view_set_model (GTK_WIDGET (v), m); }
GtkListItemFactory *gtk_grid_view_get_factory (GtkGridView *v) { return vdata (GTK_WIDGET (v))->factory; }
void gtk_grid_view_set_factory (GtkGridView *v, GtkListItemFactory *f) { view_set_factory (GTK_WIDGET (v), f); }
guint gtk_grid_view_get_min_columns (GtkGridView *v) { return vdata (GTK_WIDGET (v))->min_cols; }
void gtk_grid_view_set_min_columns (GtkGridView *v, guint n) { vdata (GTK_WIDGET (v))->min_cols = MAX (1u, n); view_relayout (GTK_WIDGET (v), false); }
guint gtk_grid_view_get_max_columns (GtkGridView *v) { return vdata (GTK_WIDGET (v))->max_cols; }
void gtk_grid_view_set_max_columns (GtkGridView *v, guint n) { vdata (GTK_WIDGET (v))->max_cols = MAX (1u, n); view_relayout (GTK_WIDGET (v), false); }
void gtk_grid_view_set_single_click_activate (GtkGridView *v, gboolean s) { vdata (GTK_WIDGET (v))->single_click = s; }
gboolean gtk_grid_view_get_single_click_activate (GtkGridView *v) { return vdata (GTK_WIDGET (v))->single_click; }
void gtk_grid_view_set_enable_rubberband (GtkGridView *v, gboolean e) { vdata (GTK_WIDGET (v))->rubberband = e; }
gboolean gtk_grid_view_get_enable_rubberband (GtkGridView *v) { return vdata (GTK_WIDGET (v))->rubberband; }
void gtk_grid_view_scroll_to (GtkGridView *v, guint pos, GtkListScrollFlags flags, GtkScrollInfo *) { view_scroll_to (GTK_WIDGET (v), pos, flags); }

/* GtkColumnView */
GtkWidget *gtk_column_view_new (GtkSelectionModel *model) { return view_new (GTK_TYPE_COLUMN_VIEW, model, nullptr); }
GListModel *gtk_column_view_get_columns (GtkColumnView *v) { return G_LIST_MODEL (vdata (GTK_WIDGET (v))->columns); }
void gtk_column_view_insert_column (GtkColumnView *v, guint position, GtkColumnViewColumn *column)
{
  ItemViewData *d = vdata (GTK_WIDGET (v));
  g_object_ref (column);
  if (column->view) gtk_column_view_remove_column ((GtkColumnView *) column->view, column);
  column->view = GTK_WIDGET (v);
  guint n = g_list_model_get_n_items (G_LIST_MODEL (d->columns));
  g_list_store_insert (d->columns, MIN (position, n), column);
  g_object_unref (column);
  g_object_notify (G_OBJECT (column), "column-view");
  columns_changed (d);
}
void gtk_column_view_append_column (GtkColumnView *v, GtkColumnViewColumn *column)
{
  gtk_column_view_insert_column (v, G_MAXUINT, column);
}
void gtk_column_view_remove_column (GtkColumnView *v, GtkColumnViewColumn *column)
{
  ItemViewData *d = vdata (GTK_WIDGET (v));
  guint pos;
  if (!g_list_store_find (d->columns, column, &pos)) return;
  view_clear (d, false);
  pool_destroy (d, column);   /* its cells go with it */
  if (d->sort_col == column) d->sort_col = nullptr;
  if (d->sorter) gtkqt_column_view_sorter_remove (d->sorter, column);
  column->view = nullptr;
  g_list_store_remove (d->columns, pos);
  columns_changed (d);
}
GtkSelectionModel *gtk_column_view_get_model (GtkColumnView *v) { return (GtkSelectionModel *) vdata (GTK_WIDGET (v))->model; }
void gtk_column_view_set_model (GtkColumnView *v, GtkSelectionModel *m) { view_set_model (GTK_WIDGET (v), m); }
gboolean gtk_column_view_get_show_row_separators (GtkColumnView *v) { return vdata (GTK_WIDGET (v))->separators; }
void gtk_column_view_set_show_row_separators (GtkColumnView *v, gboolean s)
{
  vdata (GTK_WIDGET (v))->separators = s;
  if (GtkQtItemView *q = vq (GTK_WIDGET (v))) q->viewport ()->update ();
}
gboolean gtk_column_view_get_show_column_separators (GtkColumnView *v) { return vdata (GTK_WIDGET (v))->col_separators; }
void gtk_column_view_set_show_column_separators (GtkColumnView *v, gboolean s)
{
  vdata (GTK_WIDGET (v))->col_separators = s;
  if (GtkQtItemView *q = vq (GTK_WIDGET (v))) q->viewport ()->update ();
}
gboolean gtk_column_view_get_single_click_activate (GtkColumnView *v) { return vdata (GTK_WIDGET (v))->single_click; }
void gtk_column_view_set_single_click_activate (GtkColumnView *v, gboolean s) { vdata (GTK_WIDGET (v))->single_click = s; }
gboolean gtk_column_view_get_reorderable (GtkColumnView *v) { return vdata (GTK_WIDGET (v))->reorderable; }
void gtk_column_view_set_reorderable (GtkColumnView *v, gboolean r)
{
  vdata (GTK_WIDGET (v))->reorderable = r;
  if (GtkQtItemView *q = vq (GTK_WIDGET (v))) if (q->header) q->header->setSectionsMovable (r);
}
gboolean gtk_column_view_get_enable_rubberband (GtkColumnView *v) { return vdata (GTK_WIDGET (v))->rubberband; }
void gtk_column_view_set_enable_rubberband (GtkColumnView *v, gboolean e) { vdata (GTK_WIDGET (v))->rubberband = e; }
void gtk_column_view_set_tab_behavior (GtkColumnView *, GtkListTabBehavior) {}
void gtk_column_view_sort_by_column (GtkColumnView *v, GtkColumnViewColumn *column, GtkSortType direction)
{
  ItemViewData *d = vdata (GTK_WIDGET (v));
  d->sort_col = column;
  d->sort_order = direction;
  if (GtkQtItemView *q = vq (GTK_WIDGET (v))) q->sync_header ();
  if (d->sorter) gtkqt_column_view_sorter_set_primary (d->sorter, column, direction);
}
/* the header's sorting, as a sorter for the program's GtkSortListModel */
gpointer gtk_column_view_get_sorter (GtkColumnView *v)
{
  ItemViewData *d = vdata (GTK_WIDGET (v));
  if (!d->sorter) {
    d->sorter = gtkqt_column_view_sorter_new ();
    if (d->sort_col) gtkqt_column_view_sorter_set_primary (d->sorter, d->sort_col, d->sort_order);
  }
  return d->sorter;
}
void gtk_column_view_scroll_to (GtkColumnView *v, guint pos, GtkColumnViewColumn *, GtkListScrollFlags flags, GtkScrollInfo *)
{
  view_scroll_to (GTK_WIDGET (v), pos, flags);
}

GtkColumnViewColumn *gtk_column_view_column_new (const char *title, GtkListItemFactory *factory)
{
  auto *c = (GtkColumnViewColumn *) g_object_new (gtk_column_view_column_get_type (), "title", title, nullptr);
  if (factory) { gtk_column_view_column_set_factory (c, factory); g_object_unref (factory); }
  return c;
}
GtkColumnView *gtk_column_view_column_get_column_view (GtkColumnViewColumn *c) { return (GtkColumnView *) c->view; }
const char *gtk_column_view_column_get_title (GtkColumnViewColumn *c) { return c->title; }
void gtk_column_view_column_set_title (GtkColumnViewColumn *c, const char *t)
{
  g_free (c->title);
  c->title = g_strdup (t);
  column_changed (c, false);
  g_object_notify (G_OBJECT (c), "title");
}
const char *gtk_column_view_column_get_id (GtkColumnViewColumn *c) { return c->id; }
void gtk_column_view_column_set_id (GtkColumnViewColumn *c, const char *id) { g_free (c->id); c->id = g_strdup (id); }
GtkListItemFactory *gtk_column_view_column_get_factory (GtkColumnViewColumn *c) { return c->factory; }
void gtk_column_view_column_set_factory (GtkColumnViewColumn *c, GtkListItemFactory *f)
{
  if (f == c->factory) return;
  if (c->view) { view_clear (vdata (c->view), false); pool_destroy (vdata (c->view), c); }   /* cells the old factory set up */
  if (f) g_object_ref_sink (f);
  if (c->factory) g_object_unref (c->factory);
  c->factory = f;
  column_changed (c, true);
  g_object_notify (G_OBJECT (c), "factory");
}
int gtk_column_view_column_get_fixed_width (GtkColumnViewColumn *c) { return c->fixed_width; }
void gtk_column_view_column_set_fixed_width (GtkColumnViewColumn *c, int w) { c->fixed_width = w; column_changed (c, false); g_object_notify (G_OBJECT (c), "fixed-width"); }
gboolean gtk_column_view_column_get_expand (GtkColumnViewColumn *c) { return c->expand; }
void gtk_column_view_column_set_expand (GtkColumnViewColumn *c, gboolean e) { c->expand = e; column_changed (c, false); g_object_notify (G_OBJECT (c), "expand"); }
gboolean gtk_column_view_column_get_resizable (GtkColumnViewColumn *c) { return c->resizable; }
void gtk_column_view_column_set_resizable (GtkColumnViewColumn *c, gboolean r) { c->resizable = r; column_changed (c, false); g_object_notify (G_OBJECT (c), "resizable"); }
gboolean gtk_column_view_column_get_visible (GtkColumnViewColumn *c) { return c->visible; }
void gtk_column_view_column_set_visible (GtkColumnViewColumn *c, gboolean v)
{
  if (c->visible == v) return;
  if (c->view) view_clear (vdata (c->view), false);   /* rows are laid out by visible column */
  c->visible = v;
  column_changed (c, true);
  g_object_notify (G_OBJECT (c), "visible");
}
gpointer gtk_column_view_column_get_sorter (GtkColumnViewColumn *c) { return c->sorter; }
void gtk_column_view_column_set_sorter (GtkColumnViewColumn *c, gpointer sorter)
{
  if (sorter) g_object_ref_sink (sorter);
  if (c->sorter) g_object_unref (c->sorter);
  c->sorter = sorter;
}
void gtk_column_view_column_set_header_menu (GtkColumnViewColumn *, GMenuModel *) {}
} /* extern "C" */
