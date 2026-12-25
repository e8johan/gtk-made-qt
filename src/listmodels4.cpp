/* GTK 4's list model machinery: GtkExpression, sorters and filters,
 * GtkSortListModel, GtkFilterListModel, GtkTreeListModel with
 * GtkTreeListRow, and the GtkTreeExpander widget.
 *
 * The derived models report a change as the smallest range of positions
 * that differs (by item), so a selection model on top keeps the selection
 * on the items that stayed, as with GTK's. */
#include "gtkqt-private.h"
#include <QtWidgets>
#include <gobject/gvaluecollector.h>
#include <vector>
#include <functional>
#include <algorithm>

/* ======================================================================
 * GtkExpression
 * ====================================================================== */
enum ExprKind { EX_PROPERTY, EX_CONSTANT, EX_OBJECT, EX_CLOSURE };
struct _GtkExpression {
  int ref = 1;
  ExprKind kind;
  GType value_type;
  /* property */
  GType this_type = 0;
  GtkExpression *sub = nullptr;
  GParamSpec *pspec = nullptr;
  /* constant */
  GValue value = G_VALUE_INIT;
  /* object */
  GWeakRef object;
  /* closure */
  GClosure *closure = nullptr;
  std::vector<GtkExpression *> params;
};

extern "C" {

GType gtk_expression_get_type (void)
{
  static GType t = g_boxed_type_register_static ("GtkExpression", (GBoxedCopyFunc) gtk_expression_ref, (GBoxedFreeFunc) gtk_expression_unref);
  return t;
}
GtkExpression *gtk_expression_ref (GtkExpression *e) { if (e) e->ref++; return e; }
void gtk_expression_unref (GtkExpression *e)
{
  if (!e || --e->ref > 0) return;
  if (e->sub) gtk_expression_unref (e->sub);
  if (e->pspec) g_param_spec_unref (e->pspec);
  if (G_IS_VALUE (&e->value)) g_value_unset (&e->value);
  if (e->kind == EX_OBJECT) g_weak_ref_clear (&e->object);
  if (e->closure) g_closure_unref (e->closure);
  for (GtkExpression *p : e->params) gtk_expression_unref (p);
  delete e;
}
GType gtk_expression_get_value_type (GtkExpression *e) { return e->value_type; }
gboolean gtk_expression_is_static (GtkExpression *e)
{
  if (e->kind == EX_CONSTANT) return TRUE;
  if (e->kind == EX_OBJECT || e->kind == EX_PROPERTY) return FALSE;
  for (GtkExpression *p : e->params) if (!gtk_expression_is_static (p)) return FALSE;
  return TRUE;
}

gboolean gtk_expression_evaluate (GtkExpression *e, gpointer this_, GValue *value)
{
  if (!e) return FALSE;
  switch (e->kind) {
  case EX_CONSTANT:
    if (!G_IS_VALUE (value)) g_value_init (value, e->value_type);
    g_value_copy (&e->value, value);
    return TRUE;
  case EX_OBJECT: {
    GObject *o = (GObject *) g_weak_ref_get (&e->object);
    if (!o) return FALSE;
    if (!G_IS_VALUE (value)) g_value_init (value, e->value_type);
    g_value_set_object (value, o);
    g_object_unref (o);
    return TRUE;
  }
  case EX_PROPERTY: {
    gpointer obj = this_;
    GValue sv = G_VALUE_INIT;
    if (e->sub) {
      if (!gtk_expression_evaluate (e->sub, this_, &sv)) return FALSE;
      obj = G_VALUE_HOLDS_OBJECT (&sv) ? g_value_get_object (&sv) : nullptr;
    }
    bool ok = obj && G_TYPE_CHECK_INSTANCE_TYPE (obj, e->this_type);
    if (ok) {
      if (!G_IS_VALUE (value)) g_value_init (value, e->value_type);
      g_object_get_property (G_OBJECT (obj), e->pspec->name, value);
    }
    if (G_IS_VALUE (&sv)) g_value_unset (&sv);
    return ok;
  }
  case EX_CLOSURE: {
    /* the closure gets this (as a GObject) and then each parameter's value */
    size_t n = e->params.size () + 1;
    std::vector<GValue> args (n);
    for (auto &a : args) a = G_VALUE_INIT;
    g_value_init (&args[0], G_TYPE_OBJECT);
    if (this_ && G_IS_OBJECT (this_)) g_value_set_object (&args[0], this_);
    bool ok = true;
    for (size_t i = 0; i < e->params.size () && ok; i++) ok = gtk_expression_evaluate (e->params[i], this_, &args[i + 1]);
    if (ok) {
      if (!G_IS_VALUE (value)) g_value_init (value, e->value_type);
      GValue ret = G_VALUE_INIT;
      g_value_init (&ret, e->value_type);
      g_closure_invoke (e->closure, &ret, (guint) n, args.data (), nullptr);
      g_value_copy (&ret, value);
      g_value_unset (&ret);
    }
    for (auto &a : args) if (G_IS_VALUE (&a)) g_value_unset (&a);
    return ok;
  }
  }
  return FALSE;
}

GtkExpression *gtk_property_expression_new (GType this_type, GtkExpression *expression, const char *property_name)
{
  GObjectClass *k = nullptr;
  GParamSpec *pspec = nullptr;
  if (G_TYPE_IS_INTERFACE (this_type)) {
    gpointer iface = g_type_default_interface_ref (this_type);
    pspec = g_object_interface_find_property (iface, property_name);
    g_type_default_interface_unref (iface);
  } else {
    k = (GObjectClass *) g_type_class_ref (this_type);
    pspec = g_object_class_find_property (k, property_name);
    g_type_class_unref (k);
  }
  if (!pspec) {
    g_critical ("Type `%s` does not have a property named `%s`", g_type_name (this_type), property_name);
    if (expression) gtk_expression_unref (expression);
    return nullptr;
  }
  auto *e = gtk_property_expression_new_for_pspec (expression, pspec);
  e->this_type = this_type;
  return e;
}
GtkExpression *gtk_property_expression_new_for_pspec (GtkExpression *expression, GParamSpec *pspec)
{
  auto *e = new GtkExpression;
  e->kind = EX_PROPERTY;
  e->value_type = pspec->value_type;
  e->this_type = pspec->owner_type;
  e->sub = expression;   /* transfer full */
  e->pspec = g_param_spec_ref (pspec);
  return e;
}
GtkExpression *gtk_property_expression_get_expression (GtkExpression *e) { return e->sub; }
GParamSpec *gtk_property_expression_get_pspec (GtkExpression *e) { return e->pspec; }

GtkExpression *gtk_constant_expression_new_for_value (const GValue *value)
{
  auto *e = new GtkExpression;
  e->kind = EX_CONSTANT;
  e->value_type = G_VALUE_TYPE (value);
  g_value_init (&e->value, e->value_type);
  g_value_copy (value, &e->value);
  return e;
}
GtkExpression *gtk_constant_expression_new (GType value_type, ...)
{
  GValue v = G_VALUE_INIT;
  char *err = nullptr;
  va_list args;
  va_start (args, value_type);
  G_VALUE_COLLECT_INIT (&v, value_type, args, G_VALUE_NOCOPY_CONTENTS, &err);
  va_end (args);
  if (err) { g_critical ("%s", err); g_free (err); return nullptr; }
  GtkExpression *e = gtk_constant_expression_new_for_value (&v);
  g_value_unset (&v);
  return e;
}
const GValue *gtk_constant_expression_get_value (GtkExpression *e) { return &e->value; }

GtkExpression *gtk_object_expression_new (GObject *object)
{
  auto *e = new GtkExpression;
  e->kind = EX_OBJECT;
  e->value_type = G_OBJECT_TYPE (object);
  g_weak_ref_init (&e->object, object);
  return e;
}
GObject *gtk_object_expression_get_object (GtkExpression *e)
{
  GObject *o = (GObject *) g_weak_ref_get (&e->object);
  if (o) g_object_unref (o);   /* transfer none */
  return o;
}

GtkExpression *gtk_closure_expression_new (GType value_type, GClosure *closure, guint n_params, GtkExpression **params)
{
  auto *e = new GtkExpression;
  e->kind = EX_CLOSURE;
  e->value_type = value_type;
  e->closure = g_closure_ref (closure);
  g_closure_sink (closure);
  if (G_CLOSURE_NEEDS_MARSHAL (closure)) g_closure_set_marshal (closure, g_cclosure_marshal_generic);
  for (guint i = 0; i < n_params; i++) e->params.push_back (params[i]);   /* transfer full */
  return e;
}
GtkExpression *gtk_cclosure_expression_new (GType value_type, GClosureMarshal marshal, guint n_params, GtkExpression **params,
                                            GCallback callback_func, gpointer user_data, GClosureNotify user_destroy)
{
  GClosure *c = g_cclosure_new (callback_func, user_data, user_destroy);
  g_closure_set_marshal (c, marshal ? marshal : g_cclosure_marshal_generic);
  return gtk_closure_expression_new (value_type, c, n_params, params);   /* sinks the floating closure */
}

void gtk_value_set_expression (GValue *value, GtkExpression *e) { g_value_set_boxed (value, e); }
void gtk_value_take_expression (GValue *value, GtkExpression *e) { g_value_take_boxed (value, e); }
GtkExpression *gtk_value_get_expression (const GValue *value) { return (GtkExpression *) g_value_get_boxed (value); }
GtkExpression *gtk_value_dup_expression (const GValue *value) { return (GtkExpression *) g_value_dup_boxed (value); }
GParamSpec *gtk_param_spec_expression (const char *name, const char *nick, const char *blurb, GParamFlags flags)
{
  return g_param_spec_boxed (name, nick, blurb, GTK_TYPE_EXPRESSION, flags);
}

} /* extern "C" */

/* ---------- watches: notify when a property the expression reads changes ---------- */
struct _GtkExpressionWatch {
  int ref = 1;
  GtkExpression *expr;
  GWeakRef this_;
  GtkExpressionNotify notify;
  gpointer data;
  GDestroyNotify destroy;
  std::vector<std::pair<GWeakRef *, gulong>> handlers;
  bool active = true;
};

static void watch_fire (GObject *, GParamSpec *, gpointer w)
{
  auto *watch = (GtkExpressionWatch *) w;
  if (watch->active && watch->notify) watch->notify (watch->data);
}
/* connect to every object a property expression reads from, as it is now */
static void watch_hook (GtkExpressionWatch *w, GtkExpression *e, gpointer this_)
{
  if (!e) return;
  if (e->kind == EX_CLOSURE) { for (GtkExpression *p : e->params) watch_hook (w, p, this_); return; }
  if (e->kind != EX_PROPERTY) return;
  watch_hook (w, e->sub, this_);
  gpointer obj = this_;
  GValue sv = G_VALUE_INIT;
  if (e->sub) {
    if (!gtk_expression_evaluate (e->sub, this_, &sv)) return;
    obj = G_VALUE_HOLDS_OBJECT (&sv) ? g_value_get_object (&sv) : nullptr;
  }
  if (obj && G_IS_OBJECT (obj)) {
    char *sig = g_strconcat ("notify::", e->pspec->name, nullptr);
    gulong id = g_signal_connect (obj, sig, G_CALLBACK (watch_fire), w);
    g_free (sig);
    auto *wr = g_new0 (GWeakRef, 1);
    g_weak_ref_init (wr, obj);
    w->handlers.push_back ({ wr, id });
  }
  if (G_IS_VALUE (&sv)) g_value_unset (&sv);
}

extern "C" {
GtkExpressionWatch *gtk_expression_watch (GtkExpression *e, gpointer this_, GtkExpressionNotify notify, gpointer user_data, GDestroyNotify destroy)
{
  auto *w = new GtkExpressionWatch;
  w->expr = gtk_expression_ref (e);
  g_weak_ref_init (&w->this_, this_);
  w->notify = notify;
  w->data = user_data;
  w->destroy = destroy;
  watch_hook (w, e, this_);
  return w;
}
GtkExpressionWatch *gtk_expression_watch_ref (GtkExpressionWatch *w) { w->ref++; return w; }
void gtk_expression_watch_unwatch (GtkExpressionWatch *w)
{
  if (!w->active) return;
  w->active = false;
  for (auto &h : w->handlers) {
    GObject *o = (GObject *) g_weak_ref_get (h.first);
    if (o) { g_signal_handler_disconnect (o, h.second); g_object_unref (o); }
    g_weak_ref_clear (h.first);
    g_free (h.first);
  }
  w->handlers.clear ();
  if (w->destroy) w->destroy (w->data);
  w->destroy = nullptr;
}
void gtk_expression_watch_unref (GtkExpressionWatch *w)
{
  if (--w->ref > 0) return;
  gtk_expression_watch_unwatch (w);
  gtk_expression_unref (w->expr);
  g_weak_ref_clear (&w->this_);
  delete w;
}
gboolean gtk_expression_watch_evaluate (GtkExpressionWatch *w, GValue *value)
{
  GObject *t = (GObject *) g_weak_ref_get (&w->this_);
  gboolean r = gtk_expression_evaluate (w->expr, t, value);
  if (t) g_object_unref (t);
  return r;
}

/* the target's property follows the expression */
struct BindData { GWeakRef target; char *prop; GtkExpressionWatch *watch; };
static void bind_update (gpointer p)
{
  auto *b = (BindData *) p;
  GObject *t = (GObject *) g_weak_ref_get (&b->target);
  if (!t) return;
  GValue v = G_VALUE_INIT;
  if (b->watch && gtk_expression_watch_evaluate (b->watch, &v)) {
    g_object_set_property (t, b->prop, &v);
    g_value_unset (&v);
  }
  g_object_unref (t);
}
GtkExpressionWatch *gtk_expression_bind (GtkExpression *e, gpointer target, const char *property, gpointer this_)
{
  auto *b = new BindData;
  g_weak_ref_init (&b->target, target);
  b->prop = g_strdup (property);
  b->watch = nullptr;
  GtkExpressionWatch *w = gtk_expression_watch (e, this_, bind_update, b, [] (gpointer p) {
    auto *bd = (BindData *) p;
    g_weak_ref_clear (&bd->target);
    g_free (bd->prop);
    delete bd;
  });
  b->watch = w;
  bind_update (b);
  gtk_expression_unref (e);   /* transfer full */
  /* the binding lives as long as the target */
  g_object_set_data_full (G_OBJECT (target), g_intern_string (g_strconcat ("gtkqt-bind-", property, nullptr)), w,
                          (GDestroyNotify) gtk_expression_watch_unref);
  return w;
}
} /* extern "C" */

/* evaluate on an item into a string / number / boolean */
static char *expr_string (GtkExpression *e, gpointer item)
{
  if (!e) return nullptr;
  GValue v = G_VALUE_INIT;
  if (!gtk_expression_evaluate (e, item, &v)) return nullptr;
  char *s = nullptr;
  if (G_VALUE_HOLDS_STRING (&v)) s = g_value_dup_string (&v);
  else {
    GValue sv = G_VALUE_INIT;
    g_value_init (&sv, G_TYPE_STRING);
    if (g_value_transform (&v, &sv)) s = g_value_dup_string (&sv);
    g_value_unset (&sv);
  }
  g_value_unset (&v);
  return s;
}
static bool expr_double (GtkExpression *e, gpointer item, double *out)
{
  GValue v = G_VALUE_INIT;
  if (!e || !gtk_expression_evaluate (e, item, &v)) return false;
  GValue dv = G_VALUE_INIT;
  g_value_init (&dv, G_TYPE_DOUBLE);
  bool ok = g_value_transform (&v, &dv);
  if (ok) *out = g_value_get_double (&dv);
  g_value_unset (&dv);
  g_value_unset (&v);
  return ok;
}

/* the smallest range that differs between two item lists, as items-changed */
static void emit_diff (GListModel *m, const std::vector<gpointer> &before, const std::vector<gpointer> &after)
{
  size_t a = before.size (), b = after.size (), head = 0, tail = 0;
  while (head < a && head < b && before[head] == after[head]) head++;
  while (tail < a - head && tail < b - head && before[a - 1 - tail] == after[b - 1 - tail]) tail++;
  if (head == a && head == b) return;
  g_list_model_items_changed (m, (guint) head, (guint) (a - head - tail), (guint) (b - head - tail));
}
static std::vector<gpointer> model_items (GListModel *m)
{
  std::vector<gpointer> v;
  if (!m) return v;
  for (guint i = 0, n = g_list_model_get_n_items (m); i < n; i++) {
    gpointer it = g_list_model_get_item (m, i);
    v.push_back (it);
    if (it) g_object_unref (it);   /* the model keeps it; we compare pointers */
  }
  return v;
}

/* ======================================================================
 * Sorters
 * ====================================================================== */
G_DEFINE_ABSTRACT_TYPE (GtkSorter, gtk_sorter, G_TYPE_OBJECT)
static guint sorter_changed_sig;
static void gtk_sorter_init (GtkSorter *) {}
static void gtk_sorter_class_init (GtkSorterClass *k)
{
  k->get_order = [] (GtkSorter *) { return GTK_SORTER_ORDER_PARTIAL; };
  sorter_changed_sig = g_signal_new ("changed", G_TYPE_FROM_CLASS (k), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_INT);
}
extern "C" {
GtkOrdering gtk_ordering_from_cmpfunc (int r) { return r < 0 ? GTK_ORDERING_SMALLER : r > 0 ? GTK_ORDERING_LARGER : GTK_ORDERING_EQUAL; }
GtkOrdering gtk_sorter_compare (GtkSorter *s, gpointer a, gpointer b)
{
  if (a == b) return GTK_ORDERING_EQUAL;
  return GTK_SORTER_GET_CLASS (s)->compare ? GTK_SORTER_GET_CLASS (s)->compare (s, a, b) : GTK_ORDERING_EQUAL;
}
GtkSorterOrder gtk_sorter_get_order (GtkSorter *s) { return GTK_SORTER_GET_CLASS (s)->get_order (s); }
void gtk_sorter_changed (GtkSorter *s, GtkSorterChange change) { g_signal_emit (s, sorter_changed_sig, 0, (int) change); }
}

/* GtkCustomSorter */
struct _GtkCustomSorter { GtkSorter parent; GCompareDataFunc func; gpointer data; GDestroyNotify destroy; };
typedef struct { GtkSorterClass parent_class; } GtkCustomSorterClass;
G_DEFINE_TYPE (GtkCustomSorter, gtk_custom_sorter, GTK_TYPE_SORTER)
static void gtk_custom_sorter_init (GtkCustomSorter *) {}
static void gtk_custom_sorter_class_init (GtkCustomSorterClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    auto *s = (GtkCustomSorter *) o;
    if (s->destroy) s->destroy (s->data);
    G_OBJECT_CLASS (gtk_custom_sorter_parent_class)->finalize (o);
  };
  ((GtkSorterClass *) k)->compare = [] (GtkSorter *s, gpointer a, gpointer b) {
    auto *c = (GtkCustomSorter *) s;
    return c->func ? gtk_ordering_from_cmpfunc (c->func (a, b, c->data)) : GTK_ORDERING_EQUAL;
  };
  ((GtkSorterClass *) k)->get_order = [] (GtkSorter *s) { return ((GtkCustomSorter *) s)->func ? GTK_SORTER_ORDER_PARTIAL : GTK_SORTER_ORDER_NONE; };
}
extern "C" {
GtkCustomSorter *gtk_custom_sorter_new (GCompareDataFunc f, gpointer data, GDestroyNotify destroy)
{
  auto *s = (GtkCustomSorter *) g_object_new (GTK_TYPE_CUSTOM_SORTER, nullptr);
  s->func = f; s->data = data; s->destroy = destroy;
  return s;
}
void gtk_custom_sorter_set_sort_func (GtkCustomSorter *s, GCompareDataFunc f, gpointer data, GDestroyNotify destroy)
{
  if (s->destroy) s->destroy (s->data);
  s->func = f; s->data = data; s->destroy = destroy;
  gtk_sorter_changed (GTK_SORTER (s), GTK_SORTER_CHANGE_DIFFERENT);
}
}

/* GtkStringSorter */
struct _GtkStringSorter { GtkSorter parent; GtkExpression *expr; gboolean ignore_case; GtkCollation collation; };
typedef struct { GtkSorterClass parent_class; } GtkStringSorterClass;
G_DEFINE_TYPE (GtkStringSorter, gtk_string_sorter, GTK_TYPE_SORTER)
static void gtk_string_sorter_init (GtkStringSorter *s) { s->ignore_case = TRUE; s->collation = GTK_COLLATION_UNICODE; }
static char *string_key (GtkStringSorter *s, gpointer item)
{
  char *str = expr_string (s->expr, item);
  if (!str) return nullptr;
  if (s->ignore_case) { char *f = g_utf8_casefold (str, -1); g_free (str); str = f; }
  if (s->collation == GTK_COLLATION_UNICODE) { char *k = g_utf8_collate_key (str, -1); g_free (str); return k; }
  if (s->collation == GTK_COLLATION_FILENAME) { char *k = g_utf8_collate_key_for_filename (str, -1); g_free (str); return k; }
  return str;
}
static void gtk_string_sorter_class_init (GtkStringSorterClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    auto *s = (GtkStringSorter *) o;
    if (s->expr) gtk_expression_unref (s->expr);
    G_OBJECT_CLASS (gtk_string_sorter_parent_class)->finalize (o);
  };
  ((GtkSorterClass *) k)->compare = [] (GtkSorter *so, gpointer a, gpointer b) {
    auto *s = (GtkStringSorter *) so;
    char *ka = string_key (s, a), *kb = string_key (s, b);
    int r = ka && kb ? strcmp (ka, kb) : (ka ? 1 : kb ? -1 : 0);   /* none first, as GTK */
    g_free (ka); g_free (kb);
    return gtk_ordering_from_cmpfunc (r);
  };
  ((GtkSorterClass *) k)->get_order = [] (GtkSorter *s) { return ((GtkStringSorter *) s)->expr ? GTK_SORTER_ORDER_PARTIAL : GTK_SORTER_ORDER_NONE; };
  gtkqt_prop (k, gtk_param_spec_expression ("expression", nullptr, nullptr, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_string_sorter_set_expression ((GtkStringSorter *) o, gtk_value_get_expression (v)); },
              [] (GObject *o, GValue *v) { gtk_value_set_expression (v, ((GtkStringSorter *) o)->expr); });
  gtkqt_prop (k, g_param_spec_boolean ("ignore-case", nullptr, nullptr, TRUE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_string_sorter_set_ignore_case ((GtkStringSorter *) o, g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((GtkStringSorter *) o)->ignore_case); });
  gtkqt_prop (k, g_param_spec_int ("collation", nullptr, nullptr, 0, 2, GTK_COLLATION_UNICODE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_string_sorter_set_collation ((GtkStringSorter *) o, (GtkCollation) g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, ((GtkStringSorter *) o)->collation); });
}
extern "C" {
GtkStringSorter *gtk_string_sorter_new (GtkExpression *e)
{
  auto *s = (GtkStringSorter *) g_object_new (GTK_TYPE_STRING_SORTER, nullptr);
  s->expr = e;   /* transfer full */
  return s;
}
GtkExpression *gtk_string_sorter_get_expression (GtkStringSorter *s) { return s->expr; }
void gtk_string_sorter_set_expression (GtkStringSorter *s, GtkExpression *e)
{
  if (e == s->expr) return;
  if (e) gtk_expression_ref (e);
  if (s->expr) gtk_expression_unref (s->expr);
  s->expr = e;
  gtk_sorter_changed (GTK_SORTER (s), GTK_SORTER_CHANGE_DIFFERENT);
  g_object_notify (G_OBJECT (s), "expression");
}
gboolean gtk_string_sorter_get_ignore_case (GtkStringSorter *s) { return s->ignore_case; }
void gtk_string_sorter_set_ignore_case (GtkStringSorter *s, gboolean v)
{
  if (s->ignore_case == v) return;
  s->ignore_case = v;
  gtk_sorter_changed (GTK_SORTER (s), v ? GTK_SORTER_CHANGE_LESS_STRICT : GTK_SORTER_CHANGE_MORE_STRICT);
  g_object_notify (G_OBJECT (s), "ignore-case");
}
GtkCollation gtk_string_sorter_get_collation (GtkStringSorter *s) { return s->collation; }
void gtk_string_sorter_set_collation (GtkStringSorter *s, GtkCollation c)
{
  if (s->collation == c) return;
  s->collation = c;
  gtk_sorter_changed (GTK_SORTER (s), GTK_SORTER_CHANGE_DIFFERENT);
  g_object_notify (G_OBJECT (s), "collation");
}
}

/* GtkNumericSorter */
struct _GtkNumericSorter { GtkSorter parent; GtkExpression *expr; GtkSortType order; };
typedef struct { GtkSorterClass parent_class; } GtkNumericSorterClass;
G_DEFINE_TYPE (GtkNumericSorter, gtk_numeric_sorter, GTK_TYPE_SORTER)
static void gtk_numeric_sorter_init (GtkNumericSorter *s) { s->order = GTK_SORT_ASCENDING; }
static void gtk_numeric_sorter_class_init (GtkNumericSorterClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    auto *s = (GtkNumericSorter *) o;
    if (s->expr) gtk_expression_unref (s->expr);
    G_OBJECT_CLASS (gtk_numeric_sorter_parent_class)->finalize (o);
  };
  ((GtkSorterClass *) k)->compare = [] (GtkSorter *so, gpointer a, gpointer b) {
    auto *s = (GtkNumericSorter *) so;
    double x = 0, y = 0;
    bool hx = expr_double (s->expr, a, &x), hy = expr_double (s->expr, b, &y);
    int r = hx && hy ? (x < y ? -1 : x > y ? 1 : 0) : (hx ? 1 : hy ? -1 : 0);
    if (s->order == GTK_SORT_DESCENDING) r = -r;
    return gtk_ordering_from_cmpfunc (r);
  };
  ((GtkSorterClass *) k)->get_order = [] (GtkSorter *s) { return ((GtkNumericSorter *) s)->expr ? GTK_SORTER_ORDER_PARTIAL : GTK_SORTER_ORDER_NONE; };
  gtkqt_prop (k, gtk_param_spec_expression ("expression", nullptr, nullptr, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_numeric_sorter_set_expression ((GtkNumericSorter *) o, gtk_value_get_expression (v)); },
              [] (GObject *o, GValue *v) { gtk_value_set_expression (v, ((GtkNumericSorter *) o)->expr); });
  gtkqt_prop (k, g_param_spec_int ("sort-order", nullptr, nullptr, 0, 1, GTK_SORT_ASCENDING, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_numeric_sorter_set_sort_order ((GtkNumericSorter *) o, (GtkSortType) g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, ((GtkNumericSorter *) o)->order); });
}
extern "C" {
GtkNumericSorter *gtk_numeric_sorter_new (GtkExpression *e)
{
  auto *s = (GtkNumericSorter *) g_object_new (GTK_TYPE_NUMERIC_SORTER, nullptr);
  s->expr = e;
  return s;
}
GtkExpression *gtk_numeric_sorter_get_expression (GtkNumericSorter *s) { return s->expr; }
void gtk_numeric_sorter_set_expression (GtkNumericSorter *s, GtkExpression *e)
{
  if (e == s->expr) return;
  if (e) gtk_expression_ref (e);
  if (s->expr) gtk_expression_unref (s->expr);
  s->expr = e;
  gtk_sorter_changed (GTK_SORTER (s), GTK_SORTER_CHANGE_DIFFERENT);
}
GtkSortType gtk_numeric_sorter_get_sort_order (GtkNumericSorter *s) { return s->order; }
void gtk_numeric_sorter_set_sort_order (GtkNumericSorter *s, GtkSortType o)
{
  if (s->order == o) return;
  s->order = o;
  gtk_sorter_changed (GTK_SORTER (s), GTK_SORTER_CHANGE_INVERTED);
}
}

/* GtkMultiSorter: the first sorter that tells them apart */
struct _GtkMultiSorter { GtkSorter parent; GPtrArray *sorters; };
typedef struct { GtkSorterClass parent_class; } GtkMultiSorterClass;
G_DEFINE_TYPE (GtkMultiSorter, gtk_multi_sorter, GTK_TYPE_SORTER)
static void gtk_multi_sorter_init (GtkMultiSorter *s) { s->sorters = g_ptr_array_new (); }
static void sub_sorter_changed (GtkSorter *, int, GtkSorter *parent) { gtk_sorter_changed (parent, GTK_SORTER_CHANGE_DIFFERENT); }
static void gtk_multi_sorter_class_init (GtkMultiSorterClass *k)
{
  G_OBJECT_CLASS (k)->dispose = [] (GObject *o) {
    auto *s = (GtkMultiSorter *) o;
    for (guint i = 0; i < s->sorters->len; i++) {
      g_signal_handlers_disconnect_by_data (g_ptr_array_index (s->sorters, i), s);
      g_object_unref (g_ptr_array_index (s->sorters, i));
    }
    g_ptr_array_set_size (s->sorters, 0);
    G_OBJECT_CLASS (gtk_multi_sorter_parent_class)->dispose (o);
  };
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    g_ptr_array_free (((GtkMultiSorter *) o)->sorters, TRUE);
    G_OBJECT_CLASS (gtk_multi_sorter_parent_class)->finalize (o);
  };
  ((GtkSorterClass *) k)->compare = [] (GtkSorter *so, gpointer a, gpointer b) {
    auto *s = (GtkMultiSorter *) so;
    for (guint i = 0; i < s->sorters->len; i++) {
      GtkOrdering r = gtk_sorter_compare ((GtkSorter *) g_ptr_array_index (s->sorters, i), a, b);
      if (r != GTK_ORDERING_EQUAL) return r;
    }
    return GTK_ORDERING_EQUAL;
  };
}
extern "C" {
GtkMultiSorter *gtk_multi_sorter_new (void) { return (GtkMultiSorter *) g_object_new (GTK_TYPE_MULTI_SORTER, nullptr); }
void gtk_multi_sorter_append (GtkMultiSorter *s, GtkSorter *sorter)
{
  g_ptr_array_add (s->sorters, sorter);   /* transfer full */
  g_signal_connect (sorter, "changed", G_CALLBACK (sub_sorter_changed), s);
  gtk_sorter_changed (GTK_SORTER (s), GTK_SORTER_CHANGE_MORE_STRICT);
}
void gtk_multi_sorter_remove (GtkMultiSorter *s, guint pos)
{
  if (pos >= s->sorters->len) return;
  auto *sub = (GtkSorter *) g_ptr_array_index (s->sorters, pos);
  g_signal_handlers_disconnect_by_data (sub, s);
  g_ptr_array_remove_index (s->sorters, pos);
  g_object_unref (sub);
  gtk_sorter_changed (GTK_SORTER (s), GTK_SORTER_CHANGE_LESS_STRICT);
}
}

/* GtkColumnViewSorter: the column view's header clicks, as a sorter (the
   clicked column's sorter, inverted for descending; then the columns
   clicked before, as GTK keeps them) */
struct SortCol { gpointer column; GtkSortType order; };
struct _GtkColumnViewSorter { GtkSorter parent; std::vector<SortCol> *cols; };
typedef struct { GtkSorterClass parent_class; } GtkColumnViewSorterClass;
G_DEFINE_TYPE (GtkColumnViewSorter, gtk_column_view_sorter, GTK_TYPE_SORTER)
static void gtk_column_view_sorter_init (GtkColumnViewSorter *s) { s->cols = new std::vector<SortCol>; }
static void gtk_column_view_sorter_class_init (GtkColumnViewSorterClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    auto *s = (GtkColumnViewSorter *) o;
    for (auto &c : *s->cols) g_object_unref (c.column);
    delete s->cols;
    G_OBJECT_CLASS (gtk_column_view_sorter_parent_class)->finalize (o);
  };
  ((GtkSorterClass *) k)->compare = [] (GtkSorter *so, gpointer a, gpointer b) {
    auto *s = (GtkColumnViewSorter *) so;
    for (auto &c : *s->cols) {
      auto *cs = (GtkSorter *) gtk_column_view_column_get_sorter ((GtkColumnViewColumn *) c.column);
      if (!cs || !GTK_IS_SORTER (cs)) continue;
      GtkOrdering r = gtk_sorter_compare (cs, a, b);
      if (c.order == GTK_SORT_DESCENDING) r = (GtkOrdering) -r;
      if (r != GTK_ORDERING_EQUAL) return r;
    }
    return GTK_ORDERING_EQUAL;
  };
  ((GtkSorterClass *) k)->get_order = [] (GtkSorter *so) {
    return ((GtkColumnViewSorter *) so)->cols->empty () ? GTK_SORTER_ORDER_NONE : GTK_SORTER_ORDER_PARTIAL;
  };
}
/* the column view's side: a column (or none) was made the primary one */
GtkSorter *gtkqt_column_view_sorter_new (void) { return (GtkSorter *) g_object_new (GTK_TYPE_COLUMN_VIEW_SORTER, nullptr); }
void gtkqt_column_view_sorter_set_primary (GtkSorter *so, gpointer column, GtkSortType order)
{
  auto *s = (GtkColumnViewSorter *) so;
  auto it = std::find_if (s->cols->begin (), s->cols->end (), [&] (const SortCol &c) { return c.column == column; });
  if (it != s->cols->end ()) { g_object_unref (it->column); s->cols->erase (it); }
  if (column) s->cols->insert (s->cols->begin (), SortCol { g_object_ref (column), order });
  else { for (auto &c : *s->cols) g_object_unref (c.column); s->cols->clear (); }
  gtk_sorter_changed (so, GTK_SORTER_CHANGE_DIFFERENT);
}
void gtkqt_column_view_sorter_remove (GtkSorter *so, gpointer column)
{
  auto *s = (GtkColumnViewSorter *) so;
  auto it = std::find_if (s->cols->begin (), s->cols->end (), [&] (const SortCol &c) { return c.column == column; });
  if (it == s->cols->end ()) return;
  g_object_unref (it->column);
  s->cols->erase (it);
  gtk_sorter_changed (so, GTK_SORTER_CHANGE_DIFFERENT);
}
extern "C" {
gpointer gtk_column_view_sorter_get_primary_sort_column (GtkColumnViewSorter *s) { return s->cols->empty () ? nullptr : s->cols->front ().column; }
GtkSortType gtk_column_view_sorter_get_primary_sort_order (GtkColumnViewSorter *s) { return s->cols->empty () ? GTK_SORT_ASCENDING : s->cols->front ().order; }
guint gtk_column_view_sorter_get_n_sort_columns (GtkColumnViewSorter *s) { return (guint) s->cols->size (); }
gpointer gtk_column_view_sorter_get_nth_sort_column (GtkColumnViewSorter *s, guint pos, GtkSortType *order)
{
  if (pos >= s->cols->size ()) return nullptr;
  if (order) *order = (*s->cols)[pos].order;
  return (*s->cols)[pos].column;
}
}

/* ======================================================================
 * Filters
 * ====================================================================== */
G_DEFINE_ABSTRACT_TYPE (GtkFilter, gtk_filter, G_TYPE_OBJECT)
static guint filter_changed_sig;
static void gtk_filter_init (GtkFilter *) {}
static void gtk_filter_class_init (GtkFilterClass *k)
{
  k->match = [] (GtkFilter *, gpointer) -> gboolean { return FALSE; };
  k->get_strictness = [] (GtkFilter *) { return GTK_FILTER_MATCH_SOME; };
  filter_changed_sig = g_signal_new ("changed", G_TYPE_FROM_CLASS (k), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_INT);
}
extern "C" {
gboolean gtk_filter_match (GtkFilter *f, gpointer item) { return GTK_FILTER_GET_CLASS (f)->match (f, item); }
GtkFilterMatch gtk_filter_get_strictness (GtkFilter *f) { return GTK_FILTER_GET_CLASS (f)->get_strictness (f); }
void gtk_filter_changed (GtkFilter *f, GtkFilterChange change) { g_signal_emit (f, filter_changed_sig, 0, (int) change); }
}

struct _GtkCustomFilter { GtkFilter parent; GtkCustomFilterFunc func; gpointer data; GDestroyNotify destroy; };
typedef struct { GtkFilterClass parent_class; } GtkCustomFilterClass;
G_DEFINE_TYPE (GtkCustomFilter, gtk_custom_filter, GTK_TYPE_FILTER)
static void gtk_custom_filter_init (GtkCustomFilter *) {}
static void gtk_custom_filter_class_init (GtkCustomFilterClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    auto *f = (GtkCustomFilter *) o;
    if (f->destroy) f->destroy (f->data);
    G_OBJECT_CLASS (gtk_custom_filter_parent_class)->finalize (o);
  };
  ((GtkFilterClass *) k)->match = [] (GtkFilter *f, gpointer item) -> gboolean {
    auto *c = (GtkCustomFilter *) f;
    return c->func ? c->func (item, c->data) : TRUE;
  };
  ((GtkFilterClass *) k)->get_strictness = [] (GtkFilter *f) { return ((GtkCustomFilter *) f)->func ? GTK_FILTER_MATCH_SOME : GTK_FILTER_MATCH_ALL; };
}
extern "C" {
GtkCustomFilter *gtk_custom_filter_new (GtkCustomFilterFunc f, gpointer data, GDestroyNotify destroy)
{
  auto *c = (GtkCustomFilter *) g_object_new (GTK_TYPE_CUSTOM_FILTER, nullptr);
  c->func = f; c->data = data; c->destroy = destroy;
  return c;
}
void gtk_custom_filter_set_filter_func (GtkCustomFilter *c, GtkCustomFilterFunc f, gpointer data, GDestroyNotify destroy)
{
  if (c->destroy) c->destroy (c->data);
  c->func = f; c->data = data; c->destroy = destroy;
  gtk_filter_changed (GTK_FILTER (c), GTK_FILTER_CHANGE_DIFFERENT);
}
}

struct _GtkStringFilter { GtkFilter parent; GtkExpression *expr; char *search; gboolean ignore_case; GtkStringFilterMatchMode mode; };
typedef struct { GtkFilterClass parent_class; } GtkStringFilterClass;
G_DEFINE_TYPE (GtkStringFilter, gtk_string_filter, GTK_TYPE_FILTER)
static void gtk_string_filter_init (GtkStringFilter *f) { f->ignore_case = TRUE; f->mode = GTK_STRING_FILTER_MATCH_MODE_SUBSTRING; }
static char *norm (const char *s, bool fold)
{
  char *n = g_utf8_normalize (s, -1, G_NORMALIZE_ALL);
  if (n && fold) { char *f = g_utf8_casefold (n, -1); g_free (n); n = f; }
  return n;
}
static void gtk_string_filter_class_init (GtkStringFilterClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    auto *f = (GtkStringFilter *) o;
    if (f->expr) gtk_expression_unref (f->expr);
    g_free (f->search);
    G_OBJECT_CLASS (gtk_string_filter_parent_class)->finalize (o);
  };
  ((GtkFilterClass *) k)->match = [] (GtkFilter *fi, gpointer item) -> gboolean {
    auto *f = (GtkStringFilter *) fi;
    if (!f->search || !*f->search) return TRUE;
    if (!f->expr) return FALSE;
    char *s = expr_string (f->expr, item);
    if (!s) return FALSE;
    char *hay = norm (s, f->ignore_case), *needle = norm (f->search, f->ignore_case);
    gboolean r = FALSE;
    if (hay && needle) switch (f->mode) {
      case GTK_STRING_FILTER_MATCH_MODE_EXACT: r = strcmp (hay, needle) == 0; break;
      case GTK_STRING_FILTER_MATCH_MODE_PREFIX: r = g_str_has_prefix (hay, needle); break;
      default: r = strstr (hay, needle) != nullptr; break;
    }
    g_free (s); g_free (hay); g_free (needle);
    return r;
  };
  ((GtkFilterClass *) k)->get_strictness = [] (GtkFilter *fi) {
    auto *f = (GtkStringFilter *) fi;
    if (!f->search || !*f->search) return GTK_FILTER_MATCH_ALL;
    return f->expr ? GTK_FILTER_MATCH_SOME : GTK_FILTER_MATCH_NONE;
  };
  gtkqt_prop (k, g_param_spec_string ("search", nullptr, nullptr, nullptr, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_string_filter_set_search ((GtkStringFilter *) o, g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, ((GtkStringFilter *) o)->search); });
  gtkqt_prop (k, gtk_param_spec_expression ("expression", nullptr, nullptr, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_string_filter_set_expression ((GtkStringFilter *) o, gtk_value_get_expression (v)); },
              [] (GObject *o, GValue *v) { gtk_value_set_expression (v, ((GtkStringFilter *) o)->expr); });
  gtkqt_prop (k, g_param_spec_boolean ("ignore-case", nullptr, nullptr, TRUE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_string_filter_set_ignore_case ((GtkStringFilter *) o, g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((GtkStringFilter *) o)->ignore_case); });
  gtkqt_prop (k, g_param_spec_int ("match-mode", nullptr, nullptr, 0, 2, GTK_STRING_FILTER_MATCH_MODE_SUBSTRING, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_string_filter_set_match_mode ((GtkStringFilter *) o, (GtkStringFilterMatchMode) g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, ((GtkStringFilter *) o)->mode); });
}
extern "C" {
GtkStringFilter *gtk_string_filter_new (GtkExpression *e)
{
  auto *f = (GtkStringFilter *) g_object_new (GTK_TYPE_STRING_FILTER, nullptr);
  f->expr = e;
  return f;
}
const char *gtk_string_filter_get_search (GtkStringFilter *f) { return f->search; }
void gtk_string_filter_set_search (GtkStringFilter *f, const char *search)
{
  if (!g_strcmp0 (f->search, search)) return;
  char *old = f->search;
  f->search = g_strdup (search && *search ? search : nullptr);
  /* a longer search can only match less, as GTK tells the models */
  GtkFilterChange c = GTK_FILTER_CHANGE_DIFFERENT;
  if (!old) c = GTK_FILTER_CHANGE_MORE_STRICT;
  else if (!f->search) c = GTK_FILTER_CHANGE_LESS_STRICT;
  else if (f->mode == GTK_STRING_FILTER_MATCH_MODE_SUBSTRING && strstr (f->search, old)) c = GTK_FILTER_CHANGE_MORE_STRICT;
  else if (f->mode == GTK_STRING_FILTER_MATCH_MODE_SUBSTRING && strstr (old, f->search)) c = GTK_FILTER_CHANGE_LESS_STRICT;
  g_free (old);
  gtk_filter_changed (GTK_FILTER (f), c);
  g_object_notify (G_OBJECT (f), "search");
}
GtkExpression *gtk_string_filter_get_expression (GtkStringFilter *f) { return f->expr; }
void gtk_string_filter_set_expression (GtkStringFilter *f, GtkExpression *e)
{
  if (e == f->expr) return;
  if (e) gtk_expression_ref (e);
  if (f->expr) gtk_expression_unref (f->expr);
  f->expr = e;
  gtk_filter_changed (GTK_FILTER (f), GTK_FILTER_CHANGE_DIFFERENT);
}
gboolean gtk_string_filter_get_ignore_case (GtkStringFilter *f) { return f->ignore_case; }
void gtk_string_filter_set_ignore_case (GtkStringFilter *f, gboolean v)
{
  if (f->ignore_case == v) return;
  f->ignore_case = v;
  gtk_filter_changed (GTK_FILTER (f), v ? GTK_FILTER_CHANGE_LESS_STRICT : GTK_FILTER_CHANGE_MORE_STRICT);
}
GtkStringFilterMatchMode gtk_string_filter_get_match_mode (GtkStringFilter *f) { return f->mode; }
void gtk_string_filter_set_match_mode (GtkStringFilter *f, GtkStringFilterMatchMode m)
{
  if (f->mode == m) return;
  f->mode = m;
  gtk_filter_changed (GTK_FILTER (f), GTK_FILTER_CHANGE_DIFFERENT);
}
}

struct _GtkBoolFilter { GtkFilter parent; GtkExpression *expr; gboolean invert; };
typedef struct { GtkFilterClass parent_class; } GtkBoolFilterClass;
G_DEFINE_TYPE (GtkBoolFilter, gtk_bool_filter, GTK_TYPE_FILTER)
static void gtk_bool_filter_init (GtkBoolFilter *) {}
static void gtk_bool_filter_class_init (GtkBoolFilterClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    auto *f = (GtkBoolFilter *) o;
    if (f->expr) gtk_expression_unref (f->expr);
    G_OBJECT_CLASS (gtk_bool_filter_parent_class)->finalize (o);
  };
  ((GtkFilterClass *) k)->match = [] (GtkFilter *fi, gpointer item) -> gboolean {
    auto *f = (GtkBoolFilter *) fi;
    GValue v = G_VALUE_INIT;
    if (!f->expr || !gtk_expression_evaluate (f->expr, item, &v)) return FALSE;
    gboolean r = G_VALUE_HOLDS_BOOLEAN (&v) && g_value_get_boolean (&v);
    g_value_unset (&v);
    return f->invert ? !r : r;
  };
  ((GtkFilterClass *) k)->get_strictness = [] (GtkFilter *fi) { return ((GtkBoolFilter *) fi)->expr ? GTK_FILTER_MATCH_SOME : GTK_FILTER_MATCH_NONE; };
  gtkqt_prop (k, gtk_param_spec_expression ("expression", nullptr, nullptr, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_bool_filter_set_expression ((GtkBoolFilter *) o, gtk_value_get_expression (v)); },
              [] (GObject *o, GValue *v) { gtk_value_set_expression (v, ((GtkBoolFilter *) o)->expr); });
  gtkqt_prop (k, g_param_spec_boolean ("invert", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_bool_filter_set_invert ((GtkBoolFilter *) o, g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((GtkBoolFilter *) o)->invert); });
}
extern "C" {
GtkBoolFilter *gtk_bool_filter_new (GtkExpression *e)
{
  auto *f = (GtkBoolFilter *) g_object_new (GTK_TYPE_BOOL_FILTER, nullptr);
  f->expr = e;
  return f;
}
GtkExpression *gtk_bool_filter_get_expression (GtkBoolFilter *f) { return f->expr; }
void gtk_bool_filter_set_expression (GtkBoolFilter *f, GtkExpression *e)
{
  if (e == f->expr) return;
  if (e) gtk_expression_ref (e);
  if (f->expr) gtk_expression_unref (f->expr);
  f->expr = e;
  gtk_filter_changed (GTK_FILTER (f), GTK_FILTER_CHANGE_DIFFERENT);
}
gboolean gtk_bool_filter_get_invert (GtkBoolFilter *f) { return f->invert; }
void gtk_bool_filter_set_invert (GtkBoolFilter *f, gboolean v)
{
  if (f->invert == v) return;
  f->invert = v;
  gtk_filter_changed (GTK_FILTER (f), GTK_FILTER_CHANGE_DIFFERENT);
}
}

/* GtkEveryFilter / GtkAnyFilter: a GtkMultiFilter, and a GListModel of its filters */
struct _GtkMultiFilter { GtkFilter parent; GPtrArray *filters; };
typedef struct { GtkFilterClass parent_class; } GtkMultiFilterClass;
static void multi_filter_list_iface (GListModelInterface *i)
{
  i->get_item_type = [] (GListModel *) { return GTK_TYPE_FILTER; };
  i->get_n_items = [] (GListModel *m) { return ((GtkMultiFilter *) m)->filters->len; };
  i->get_item = [] (GListModel *m, guint p) -> gpointer {
    auto *f = (GtkMultiFilter *) m;
    return p < f->filters->len ? g_object_ref (g_ptr_array_index (f->filters, p)) : nullptr;
  };
}
G_DEFINE_ABSTRACT_TYPE_WITH_CODE (GtkMultiFilter, gtk_multi_filter, GTK_TYPE_FILTER,
  G_IMPLEMENT_INTERFACE (G_TYPE_LIST_MODEL, multi_filter_list_iface))
static void gtk_multi_filter_init (GtkMultiFilter *f) { f->filters = g_ptr_array_new (); }
static void gtk_multi_filter_class_init (GtkMultiFilterClass *k)
{
  G_OBJECT_CLASS (k)->dispose = [] (GObject *o) {
    auto *f = (GtkMultiFilter *) o;
    for (guint i = 0; i < f->filters->len; i++) {
      g_signal_handlers_disconnect_by_data (g_ptr_array_index (f->filters, i), f);
      g_object_unref (g_ptr_array_index (f->filters, i));
    }
    g_ptr_array_set_size (f->filters, 0);
    G_OBJECT_CLASS (gtk_multi_filter_parent_class)->dispose (o);
  };
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    g_ptr_array_free (((GtkMultiFilter *) o)->filters, TRUE);
    G_OBJECT_CLASS (gtk_multi_filter_parent_class)->finalize (o);
  };
}
typedef GtkMultiFilter GtkEveryFilterInst;
typedef GtkMultiFilterClass GtkEveryFilterInstClass;
typedef GtkMultiFilter GtkAnyFilterInst;
typedef GtkMultiFilterClass GtkAnyFilterInstClass;
static void gtk_every_filter_init (GtkEveryFilterInst *) {}
static void gtk_any_filter_init (GtkAnyFilterInst *) {}
static GType every_type ();
static void gtk_every_filter_class_init (GtkEveryFilterInstClass *k)
{
  ((GtkFilterClass *) k)->match = [] (GtkFilter *fi, gpointer item) -> gboolean {
    auto *f = (GtkMultiFilter *) fi;
    for (guint i = 0; i < f->filters->len; i++) if (!gtk_filter_match ((GtkFilter *) g_ptr_array_index (f->filters, i), item)) return FALSE;
    return TRUE;
  };
  ((GtkFilterClass *) k)->get_strictness = [] (GtkFilter *fi) {
    auto *f = (GtkMultiFilter *) fi;
    GtkFilterMatch r = GTK_FILTER_MATCH_ALL;
    for (guint i = 0; i < f->filters->len; i++) {
      GtkFilterMatch m = gtk_filter_get_strictness ((GtkFilter *) g_ptr_array_index (f->filters, i));
      if (m == GTK_FILTER_MATCH_NONE) return GTK_FILTER_MATCH_NONE;
      if (m == GTK_FILTER_MATCH_SOME) r = GTK_FILTER_MATCH_SOME;
    }
    return r;
  };
}
static void gtk_any_filter_class_init (GtkAnyFilterInstClass *k)
{
  ((GtkFilterClass *) k)->match = [] (GtkFilter *fi, gpointer item) -> gboolean {
    auto *f = (GtkMultiFilter *) fi;
    for (guint i = 0; i < f->filters->len; i++) if (gtk_filter_match ((GtkFilter *) g_ptr_array_index (f->filters, i), item)) return TRUE;
    return FALSE;
  };
  ((GtkFilterClass *) k)->get_strictness = [] (GtkFilter *fi) {
    auto *f = (GtkMultiFilter *) fi;
    GtkFilterMatch r = GTK_FILTER_MATCH_NONE;
    for (guint i = 0; i < f->filters->len; i++) {
      GtkFilterMatch m = gtk_filter_get_strictness ((GtkFilter *) g_ptr_array_index (f->filters, i));
      if (m == GTK_FILTER_MATCH_ALL) return GTK_FILTER_MATCH_ALL;
      if (m == GTK_FILTER_MATCH_SOME) r = GTK_FILTER_MATCH_SOME;
    }
    return r;
  };
}
G_DEFINE_TYPE (GtkEveryFilterInst, gtk_every_filter, GTK_TYPE_MULTI_FILTER)
G_DEFINE_TYPE (GtkAnyFilterInst, gtk_any_filter, GTK_TYPE_MULTI_FILTER)
static void sub_filter_changed (GtkFilter *, int, GtkFilter *parent) { gtk_filter_changed (parent, GTK_FILTER_CHANGE_DIFFERENT); }
extern "C" {
void gtk_multi_filter_append (GtkMultiFilter *f, GtkFilter *filter)
{
  g_ptr_array_add (f->filters, filter);   /* transfer full */
  g_signal_connect (filter, "changed", G_CALLBACK (sub_filter_changed), f);
  g_list_model_items_changed (G_LIST_MODEL (f), f->filters->len - 1, 0, 1);
  gtk_filter_changed (GTK_FILTER (f), G_TYPE_CHECK_INSTANCE_TYPE (f, gtk_every_filter_get_type ()) ? GTK_FILTER_CHANGE_MORE_STRICT
                                                                                                    : GTK_FILTER_CHANGE_LESS_STRICT);
}
void gtk_multi_filter_remove (GtkMultiFilter *f, guint pos)
{
  if (pos >= f->filters->len) return;
  auto *sub = (GtkFilter *) g_ptr_array_index (f->filters, pos);
  g_signal_handlers_disconnect_by_data (sub, f);
  g_ptr_array_remove_index (f->filters, pos);
  g_object_unref (sub);
  g_list_model_items_changed (G_LIST_MODEL (f), pos, 1, 0);
  gtk_filter_changed (GTK_FILTER (f), GTK_FILTER_CHANGE_DIFFERENT);
}
GtkEveryFilter *gtk_every_filter_new (void) { return (GtkEveryFilter *) g_object_new (gtk_every_filter_get_type (), nullptr); }
GtkAnyFilter *gtk_any_filter_new (void) { return (GtkAnyFilter *) g_object_new (gtk_any_filter_get_type (), nullptr); }
}

/* ======================================================================
 * GtkSortListModel and GtkFilterListModel: a model's items in another
 * order, or some of them
 * ====================================================================== */
struct DerivedModel {
  GObject parent;
  GListModel *model;
  gulong model_id;
  GObject *rule;   /* the sorter or filter */
  gulong rule_id;
  std::vector<gpointer> *items;   /* what the model shows now (the model keeps them) */
  bool incremental;
};
struct _GtkSortListModel { DerivedModel d; };
struct _GtkFilterListModel { DerivedModel d; };
typedef struct { GObjectClass parent_class; } GtkSortListModelClass;
typedef struct { GObjectClass parent_class; } GtkFilterListModelClass;

static void derived_list_iface (GListModelInterface *i)
{
  i->get_item_type = [] (GListModel *m) { auto *d = (DerivedModel *) m; return d->model ? g_list_model_get_item_type (d->model) : G_TYPE_OBJECT; };
  i->get_n_items = [] (GListModel *m) { return (guint) ((DerivedModel *) m)->items->size (); };
  i->get_item = [] (GListModel *m, guint p) -> gpointer {
    auto *d = (DerivedModel *) m;
    return p < d->items->size () && (*d->items)[p] ? g_object_ref ((*d->items)[p]) : nullptr;
  };
}

/* what the model should show now */
static std::vector<gpointer> sort_compute (DerivedModel *d)
{
  std::vector<gpointer> v = model_items (d->model);
  if (d->rule && gtk_sorter_get_order (GTK_SORTER (d->rule)) != GTK_SORTER_ORDER_NONE) {
    auto *s = GTK_SORTER (d->rule);
    std::stable_sort (v.begin (), v.end (), [s] (gpointer a, gpointer b) { return gtk_sorter_compare (s, a, b) == GTK_ORDERING_SMALLER; });
  }
  return v;
}
static std::vector<gpointer> filter_compute (DerivedModel *d)
{
  std::vector<gpointer> all = model_items (d->model), v;
  if (!d->rule) return all;
  auto *f = GTK_FILTER (d->rule);
  GtkFilterMatch m = gtk_filter_get_strictness (f);
  if (m == GTK_FILTER_MATCH_ALL) return all;
  if (m == GTK_FILTER_MATCH_NONE) return v;
  for (gpointer it : all) if (gtk_filter_match (f, it)) v.push_back (it);
  return v;
}
static void derived_update (DerivedModel *d, bool sort)
{
  std::vector<gpointer> before = *d->items;
  *d->items = sort ? sort_compute (d) : filter_compute (d);
  guint n0 = (guint) before.size (), n1 = (guint) d->items->size ();
  emit_diff (G_LIST_MODEL (d), before, *d->items);
  if (n0 != n1) g_object_notify (G_OBJECT (d), "n-items");
}
static void derived_set_model (DerivedModel *d, GListModel *model, bool sort)
{
  if (model == d->model) return;
  if (d->model) { g_signal_handler_disconnect (d->model, d->model_id); g_object_unref (d->model); }
  d->model = model ? (GListModel *) g_object_ref (model) : nullptr;
  d->model_id = 0;
  if (d->model)
    d->model_id = g_signal_connect_swapped (d->model, "items-changed", G_CALLBACK (sort ? +[] (DerivedModel *dm) { derived_update (dm, true); }
                                                                                         : +[] (DerivedModel *dm) { derived_update (dm, false); }), d);
  derived_update (d, sort);
  g_object_notify (G_OBJECT (d), "model");
}
static void derived_set_rule (DerivedModel *d, GObject *rule, bool sort)
{
  if (rule == d->rule) return;
  if (d->rule) { g_signal_handler_disconnect (d->rule, d->rule_id); g_object_unref (d->rule); }
  d->rule = rule ? (GObject *) g_object_ref (rule) : nullptr;
  d->rule_id = 0;
  if (d->rule)
    d->rule_id = g_signal_connect_swapped (d->rule, "changed", G_CALLBACK (sort ? +[] (DerivedModel *dm) { derived_update (dm, true); }
                                                                                  : +[] (DerivedModel *dm) { derived_update (dm, false); }), d);
  derived_update (d, sort);
  g_object_notify (G_OBJECT (d), sort ? "sorter" : "filter");
}
static void derived_dispose (GObject *o)
{
  auto *d = (DerivedModel *) o;
  if (d->model) { g_signal_handler_disconnect (d->model, d->model_id); g_clear_object (&d->model); }
  if (d->rule) { g_signal_handler_disconnect (d->rule, d->rule_id); g_clear_object (&d->rule); }
  d->items->clear ();
}
static void derived_common_props (gpointer k, bool sort)
{
  gtkqt_prop (k, g_param_spec_object ("model", nullptr, nullptr, G_TYPE_LIST_MODEL, G_PARAM_READWRITE),
              sort ? (GtkQtPropSet) [] (GObject *o, const GValue *v) { derived_set_model ((DerivedModel *) o, (GListModel *) g_value_get_object (v), true); }
                   : (GtkQtPropSet) [] (GObject *o, const GValue *v) { derived_set_model ((DerivedModel *) o, (GListModel *) g_value_get_object (v), false); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, ((DerivedModel *) o)->model); });
  gtkqt_prop (k, g_param_spec_uint ("n-items", nullptr, nullptr, 0, G_MAXUINT, 0, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_uint (v, (guint) ((DerivedModel *) o)->items->size ()); });
  gtkqt_prop (k, g_param_spec_gtype ("item-type", nullptr, nullptr, G_TYPE_OBJECT, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { auto *d = (DerivedModel *) o; g_value_set_gtype (v, d->model ? g_list_model_get_item_type (d->model) : G_TYPE_OBJECT); });
  gtkqt_prop (k, g_param_spec_boolean ("incremental", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { ((DerivedModel *) o)->incremental = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((DerivedModel *) o)->incremental); });
  gtkqt_prop (k, g_param_spec_uint ("pending", nullptr, nullptr, 0, G_MAXUINT, 0, G_PARAM_READABLE), nullptr,
              [] (GObject *, GValue *v) { g_value_set_uint (v, 0); });
}

G_DEFINE_TYPE_WITH_CODE (GtkSortListModel, gtk_sort_list_model, G_TYPE_OBJECT, G_IMPLEMENT_INTERFACE (G_TYPE_LIST_MODEL, derived_list_iface))
static void gtk_sort_list_model_init (GtkSortListModel *m) { m->d.items = new std::vector<gpointer>; }
static void gtk_sort_list_model_class_init (GtkSortListModelClass *k)
{
  G_OBJECT_CLASS (k)->dispose = [] (GObject *o) { derived_dispose (o); G_OBJECT_CLASS (gtk_sort_list_model_parent_class)->dispose (o); };
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) { delete ((DerivedModel *) o)->items; G_OBJECT_CLASS (gtk_sort_list_model_parent_class)->finalize (o); };
  derived_common_props (k, true);
  gtkqt_prop (k, g_param_spec_object ("sorter", nullptr, nullptr, GTK_TYPE_SORTER, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { derived_set_rule ((DerivedModel *) o, (GObject *) g_value_get_object (v), true); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, ((DerivedModel *) o)->rule); });
  gtkqt_prop (k, g_param_spec_object ("section-sorter", nullptr, nullptr, GTK_TYPE_SORTER, G_PARAM_READWRITE),
              [] (GObject *, const GValue *) {}, [] (GObject *, GValue *v) { g_value_set_object (v, nullptr); });
}
G_DEFINE_TYPE_WITH_CODE (GtkFilterListModel, gtk_filter_list_model, G_TYPE_OBJECT, G_IMPLEMENT_INTERFACE (G_TYPE_LIST_MODEL, derived_list_iface))
static void gtk_filter_list_model_init (GtkFilterListModel *m) { m->d.items = new std::vector<gpointer>; }
static void gtk_filter_list_model_class_init (GtkFilterListModelClass *k)
{
  G_OBJECT_CLASS (k)->dispose = [] (GObject *o) { derived_dispose (o); G_OBJECT_CLASS (gtk_filter_list_model_parent_class)->dispose (o); };
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) { delete ((DerivedModel *) o)->items; G_OBJECT_CLASS (gtk_filter_list_model_parent_class)->finalize (o); };
  derived_common_props (k, false);
  gtkqt_prop (k, g_param_spec_object ("filter", nullptr, nullptr, GTK_TYPE_FILTER, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { derived_set_rule ((DerivedModel *) o, (GObject *) g_value_get_object (v), false); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, ((DerivedModel *) o)->rule); });
}

extern "C" {
/* both take the model and the rule (transfer full), as GTK's */
GtkSortListModel *gtk_sort_list_model_new (GListModel *model, GtkSorter *sorter)
{
  auto *m = (GtkSortListModel *) g_object_new (GTK_TYPE_SORT_LIST_MODEL, nullptr);
  if (sorter) { derived_set_rule (&m->d, G_OBJECT (sorter), true); g_object_unref (sorter); }
  if (model) { derived_set_model (&m->d, model, true); g_object_unref (model); }
  return m;
}
void gtk_sort_list_model_set_sorter (GtkSortListModel *m, GtkSorter *s) { derived_set_rule (&m->d, (GObject *) s, true); }
GtkSorter *gtk_sort_list_model_get_sorter (GtkSortListModel *m) { return (GtkSorter *) m->d.rule; }
void gtk_sort_list_model_set_section_sorter (GtkSortListModel *, GtkSorter *) {}
GtkSorter *gtk_sort_list_model_get_section_sorter (GtkSortListModel *) { return nullptr; }
void gtk_sort_list_model_set_model (GtkSortListModel *m, GListModel *model) { derived_set_model (&m->d, model, true); }
GListModel *gtk_sort_list_model_get_model (GtkSortListModel *m) { return m->d.model; }
void gtk_sort_list_model_set_incremental (GtkSortListModel *m, gboolean v) { m->d.incremental = v; }
gboolean gtk_sort_list_model_get_incremental (GtkSortListModel *m) { return m->d.incremental; }
guint gtk_sort_list_model_get_pending (GtkSortListModel *) { return 0; }

GtkFilterListModel *gtk_filter_list_model_new (GListModel *model, GtkFilter *filter)
{
  auto *m = (GtkFilterListModel *) g_object_new (GTK_TYPE_FILTER_LIST_MODEL, nullptr);
  if (filter) { derived_set_rule (&m->d, G_OBJECT (filter), false); g_object_unref (filter); }
  if (model) { derived_set_model (&m->d, model, false); g_object_unref (model); }
  return m;
}
void gtk_filter_list_model_set_filter (GtkFilterListModel *m, GtkFilter *f) { derived_set_rule (&m->d, (GObject *) f, false); }
GtkFilter *gtk_filter_list_model_get_filter (GtkFilterListModel *m) { return (GtkFilter *) m->d.rule; }
void gtk_filter_list_model_set_model (GtkFilterListModel *m, GListModel *model) { derived_set_model (&m->d, model, false); }
GListModel *gtk_filter_list_model_get_model (GtkFilterListModel *m) { return m->d.model; }
void gtk_filter_list_model_set_incremental (GtkFilterListModel *m, gboolean v) { m->d.incremental = v; }
gboolean gtk_filter_list_model_get_incremental (GtkFilterListModel *m) { return m->d.incremental; }
guint gtk_filter_list_model_get_pending (GtkFilterListModel *) { return 0; }
}

/* ======================================================================
 * GtkTreeListModel: a tree of models shown as one list; each row a
 * GtkTreeListRow (or, passthrough, the item itself)
 * ====================================================================== */
struct TreeNode {
  TreeNode *parent = nullptr;
  gpointer item = nullptr;            /* ref */
  GtkTreeListRow *row = nullptr;      /* made when asked for, weak back */
  GListModel *children = nullptr;     /* create_func's model, once asked */
  bool children_asked = false, expanded = false;
  gulong children_id = 0;
  std::vector<TreeNode *> kids;
  guint depth = 0;
};
struct _GtkTreeListModel {
  GObject parent;
  GListModel *root_model;
  gulong root_id;
  TreeNode *root;                     /* holds the top-level nodes */
  std::vector<TreeNode *> *flat;      /* the rows shown, in order */
  gboolean passthrough, autoexpand;
  GtkTreeListModelCreateModelFunc create;
  gpointer data;
  GDestroyNotify destroy;
};
typedef struct { GObjectClass parent_class; } GtkTreeListModelClass;
struct _GtkTreeListRow { GObject parent; TreeNode *node; GtkTreeListModel *model; };
typedef struct { GObjectClass parent_class; } GtkTreeListRowClass;

static void node_free (TreeNode *n);
static void tree_flatten (GtkTreeListModel *m, TreeNode *n, std::vector<TreeNode *> &out)
{
  for (TreeNode *k : n->kids) {
    out.push_back (k);
    if (k->expanded) tree_flatten (m, k, out);
  }
}
static void tree_refresh (GtkTreeListModel *m)
{
  std::vector<TreeNode *> after;
  tree_flatten (m, m->root, after);
  std::vector<gpointer> b (m->flat->begin (), m->flat->end ()), a (after.begin (), after.end ());
  guint n0 = (guint) m->flat->size ();
  *m->flat = after;
  emit_diff (G_LIST_MODEL (m), b, a);
  if (n0 != after.size ()) g_object_notify (G_OBJECT (m), "n-items");
}
static void node_set_expanded (GtkTreeListModel *m, TreeNode *n, bool expanded, bool refresh);
static TreeNode *node_new (GtkTreeListModel *m, TreeNode *parent, gpointer item)
{
  auto *n = new TreeNode;
  n->parent = parent;
  n->item = item ? g_object_ref (item) : nullptr;
  n->depth = parent == m->root ? 0 : parent->depth + 1;
  if (m->autoexpand) node_set_expanded (m, n, true, false);
  return n;
}
/* a model's items-changed: its nodes follow, then the flat list */
static void node_children_changed (TreeNode *n, GtkTreeListModel *m, GListModel *model, guint pos, guint removed, guint added)
{
  for (guint i = 0; i < removed && pos < n->kids.size (); i++) { node_free (n->kids[pos]); n->kids.erase (n->kids.begin () + pos); }
  for (guint i = 0; i < added; i++) {
    gpointer it = g_list_model_get_item (model, pos + i);
    n->kids.insert (n->kids.begin () + pos + i, node_new (m, n, it));
    if (it) g_object_unref (it);
  }
}
static void node_watch (GtkTreeListModel *m, TreeNode *n, GListModel *model, gulong *id)
{
  struct W { GtkTreeListModel *m; TreeNode *n; };
  auto *w = new W { m, n };
  *id = g_signal_connect_data (model, "items-changed", G_CALLBACK (+[] (GListModel *model, guint pos, guint rem, guint add, W *w) {
    node_children_changed (w->n, w->m, model, pos, rem, add);
    tree_refresh (w->m);
  }), w, [] (gpointer p, GClosure *) { delete (W *) p; }, (GConnectFlags) 0);
}
static bool node_ask_children (GtkTreeListModel *m, TreeNode *n)
{
  if (!n->children_asked) {
    n->children_asked = true;
    n->children = m->create ? m->create (n->item, m->data) : nullptr;   /* transfer full */
  }
  return n->children != nullptr;
}
static void node_set_expanded (GtkTreeListModel *m, TreeNode *n, bool expanded, bool refresh)
{
  if (n->expanded == expanded) return;
  if (expanded) {
    if (!node_ask_children (m, n)) return;
    n->expanded = true;
    node_children_changed (n, m, n->children, 0, 0, g_list_model_get_n_items (n->children));
    node_watch (m, n, n->children, &n->children_id);
  } else {
    n->expanded = false;
    if (n->children_id) { g_signal_handler_disconnect (n->children, n->children_id); n->children_id = 0; }
    for (TreeNode *k : n->kids) node_free (k);
    n->kids.clear ();
  }
  if (refresh) tree_refresh (m);
  if (n->row) g_object_notify (G_OBJECT (n->row), "expanded");
}
static void node_free (TreeNode *n)
{
  for (TreeNode *k : n->kids) node_free (k);
  if (n->children_id) g_signal_handler_disconnect (n->children, n->children_id);
  if (n->children) g_object_unref (n->children);
  if (n->row) n->row->node = nullptr;   /* the row outlives its node: it goes dead */
  if (n->item) g_object_unref (n->item);
  delete n;
}
static GtkTreeListRow *node_row (GtkTreeListModel *m, TreeNode *n)
{
  if (n->row) return (GtkTreeListRow *) g_object_ref (n->row);
  auto *r = (GtkTreeListRow *) g_object_new (GTK_TYPE_TREE_LIST_ROW, nullptr);
  r->node = n;
  r->model = m;
  n->row = r;   /* the row's dispose clears this; node_free clears the row's side */
  return r;
}

static void tree_list_iface (GListModelInterface *i)
{
  i->get_item_type = [] (GListModel *) { return G_TYPE_OBJECT; };   /* GTK's says GObject either way */
  i->get_n_items = [] (GListModel *m) { return (guint) ((GtkTreeListModel *) m)->flat->size (); };
  i->get_item = [] (GListModel *m, guint p) -> gpointer {
    auto *t = (GtkTreeListModel *) m;
    if (p >= t->flat->size ()) return nullptr;
    TreeNode *n = (*t->flat)[p];
    if (t->passthrough) return n->item ? g_object_ref (n->item) : nullptr;
    return node_row (t, n);
  };
}
G_DEFINE_TYPE_WITH_CODE (GtkTreeListModel, gtk_tree_list_model, G_TYPE_OBJECT, G_IMPLEMENT_INTERFACE (G_TYPE_LIST_MODEL, tree_list_iface))
static void gtk_tree_list_model_init (GtkTreeListModel *m)
{
  m->root = new TreeNode;
  m->flat = new std::vector<TreeNode *>;
}
static void gtk_tree_list_model_class_init (GtkTreeListModelClass *k)
{
  G_OBJECT_CLASS (k)->dispose = [] (GObject *o) {
    auto *m = (GtkTreeListModel *) o;
    if (m->root_model) { g_signal_handler_disconnect (m->root_model, m->root_id); g_clear_object (&m->root_model); }
    if (m->root) {
      for (TreeNode *n : m->root->kids) node_free (n);
      m->root->kids.clear ();
    }
    m->flat->clear ();
    G_OBJECT_CLASS (gtk_tree_list_model_parent_class)->dispose (o);
  };
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    auto *m = (GtkTreeListModel *) o;
    if (m->destroy) m->destroy (m->data);
    delete m->root;
    delete m->flat;
    G_OBJECT_CLASS (gtk_tree_list_model_parent_class)->finalize (o);
  };
  gtkqt_prop (k, g_param_spec_object ("model", nullptr, nullptr, G_TYPE_LIST_MODEL, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_object (v, ((GtkTreeListModel *) o)->root_model); });
  gtkqt_prop (k, g_param_spec_boolean ("autoexpand", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_tree_list_model_set_autoexpand ((GtkTreeListModel *) o, g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((GtkTreeListModel *) o)->autoexpand); });
  gtkqt_prop (k, g_param_spec_boolean ("passthrough", nullptr, nullptr, FALSE, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((GtkTreeListModel *) o)->passthrough); });
  gtkqt_prop (k, g_param_spec_uint ("n-items", nullptr, nullptr, 0, G_MAXUINT, 0, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_uint (v, (guint) ((GtkTreeListModel *) o)->flat->size ()); });
}

G_DEFINE_TYPE (GtkTreeListRow, gtk_tree_list_row, G_TYPE_OBJECT)
static void gtk_tree_list_row_init (GtkTreeListRow *) {}
static void gtk_tree_list_row_class_init (GtkTreeListRowClass *k)
{
  G_OBJECT_CLASS (k)->dispose = [] (GObject *o) {
    auto *r = (GtkTreeListRow *) o;
    if (r->node) { r->node->row = nullptr; r->node = nullptr; }
    G_OBJECT_CLASS (gtk_tree_list_row_parent_class)->dispose (o);
  };
  gtkqt_prop (k, g_param_spec_object ("item", nullptr, nullptr, G_TYPE_OBJECT, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_object (v, ((GtkTreeListRow *) o)->node ? ((GtkTreeListRow *) o)->node->item : nullptr); });
  gtkqt_prop (k, g_param_spec_boolean ("expanded", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_tree_list_row_set_expanded ((GtkTreeListRow *) o, g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_tree_list_row_get_expanded ((GtkTreeListRow *) o)); });
  gtkqt_prop (k, g_param_spec_boolean ("expandable", nullptr, nullptr, FALSE, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_tree_list_row_is_expandable ((GtkTreeListRow *) o)); });
  gtkqt_prop (k, g_param_spec_uint ("depth", nullptr, nullptr, 0, G_MAXUINT, 0, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_uint (v, gtk_tree_list_row_get_depth ((GtkTreeListRow *) o)); });
  gtkqt_prop (k, g_param_spec_object ("children", nullptr, nullptr, G_TYPE_LIST_MODEL, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_tree_list_row_get_children ((GtkTreeListRow *) o)); });
}

extern "C" {
GtkTreeListModel *gtk_tree_list_model_new (GListModel *root, gboolean passthrough, gboolean autoexpand,
                                           GtkTreeListModelCreateModelFunc create, gpointer data, GDestroyNotify destroy)
{
  auto *m = (GtkTreeListModel *) g_object_new (GTK_TYPE_TREE_LIST_MODEL, nullptr);
  m->passthrough = passthrough;
  m->autoexpand = autoexpand;
  m->create = create; m->data = data; m->destroy = destroy;
  m->root_model = root;   /* transfer full */
  m->root->expanded = true;
  node_children_changed (m->root, m, root, 0, 0, g_list_model_get_n_items (root));
  node_watch (m, m->root, root, &m->root_id);
  tree_flatten (m, m->root, *m->flat);
  return m;
}
GListModel *gtk_tree_list_model_get_model (GtkTreeListModel *m) { return m->root_model; }
gboolean gtk_tree_list_model_get_passthrough (GtkTreeListModel *m) { return m->passthrough; }
void gtk_tree_list_model_set_autoexpand (GtkTreeListModel *m, gboolean v) { m->autoexpand = v; g_object_notify (G_OBJECT (m), "autoexpand"); }
gboolean gtk_tree_list_model_get_autoexpand (GtkTreeListModel *m) { return m->autoexpand; }
GtkTreeListRow *gtk_tree_list_model_get_row (GtkTreeListModel *m, guint pos)
{
  return pos < m->flat->size () ? node_row (m, (*m->flat)[pos]) : nullptr;
}
GtkTreeListRow *gtk_tree_list_model_get_child_row (GtkTreeListModel *m, guint pos)
{
  return pos < m->root->kids.size () ? node_row (m, m->root->kids[pos]) : nullptr;
}
gpointer gtk_tree_list_row_get_item (GtkTreeListRow *r) { return r->node && r->node->item ? g_object_ref (r->node->item) : nullptr; }
void gtk_tree_list_row_set_expanded (GtkTreeListRow *r, gboolean e) { if (r->node) node_set_expanded (r->model, r->node, e, true); }
gboolean gtk_tree_list_row_get_expanded (GtkTreeListRow *r) { return r->node && r->node->expanded; }
gboolean gtk_tree_list_row_is_expandable (GtkTreeListRow *r) { return r->node && node_ask_children (r->model, r->node); }
guint gtk_tree_list_row_get_depth (GtkTreeListRow *r) { return r->node ? r->node->depth : 0; }
GListModel *gtk_tree_list_row_get_children (GtkTreeListRow *r) { return r->node && r->node->expanded ? r->node->children : nullptr; }
GtkTreeListRow *gtk_tree_list_row_get_parent (GtkTreeListRow *r)
{
  if (!r->node || !r->node->parent || r->node->parent == r->model->root) return nullptr;
  return node_row (r->model, r->node->parent);
}
GtkTreeListRow *gtk_tree_list_row_get_child_row (GtkTreeListRow *r, guint pos)
{
  if (!r->node || pos >= r->node->kids.size ()) return nullptr;
  return node_row (r->model, r->node->kids[pos]);
}
guint gtk_tree_list_row_get_position (GtkTreeListRow *r)
{
  if (!r->node) return GTK_INVALID_LIST_POSITION;
  auto &f = *r->model->flat;
  auto it = std::find (f.begin (), f.end (), r->node);
  return it == f.end () ? GTK_INVALID_LIST_POSITION : (guint) (it - f.begin ());
}
}

/* ======================================================================
 * GtkTreeExpander: indent, an expander arrow, the child
 * ====================================================================== */
struct _GtkTreeExpander { GtkBin parent; };
typedef struct { GtkBinClass parent_class; } GtkTreeExpanderClass;
struct ExpanderData {
  GtkTreeListRow *row = nullptr;
  gulong row_id = 0;
  bool indent_for_icon = true, indent_for_depth = true, hide_expander = false;
};
static ExpanderData *xd (GtkWidget *w)
{
  auto *d = (ExpanderData *) g_object_get_data (G_OBJECT (w), "gtkqt-tree-expander");
  if (!d) {
    d = new ExpanderData;
    g_object_set_data_full (G_OBJECT (w), "gtkqt-tree-expander", d, [] (gpointer p) { delete (ExpanderData *) p; });
  }
  return d;
}
/* the expander's arrow: a solid triangle, right when closed, down when open */
class GtkQtExpanderArrow : public QWidget {
public:
  bool open = false, blank = true;
  std::function<void ()> toggled;
  explicit GtkQtExpanderArrow (QWidget *parent) : QWidget (parent) { setFixedSize (16, 16); }
protected:
  void paintEvent (QPaintEvent *) override
  {
    if (blank) return;
    QPainter p (this);
    p.setRenderHint (QPainter::Antialiasing);
    p.setPen (Qt::NoPen);
    p.setBrush (palette ().color (foregroundRole ()));
    QPolygonF t;
    if (open) t << QPointF (3, 5) << QPointF (13, 5) << QPointF (8, 11);
    else t << QPointF (5, 3) << QPointF (11, 8) << QPointF (5, 13);
    p.drawPolygon (t);
  }
  void mousePressEvent (QMouseEvent *e) override
  {
    if (!blank && e->button () == Qt::LeftButton && toggled) { toggled (); e->accept (); }
    else QWidget::mousePressEvent (e);
  }
};
class GtkQtTreeExpander : public QWidget {
public:
  GtkWidget *gw;
  QWidget *indent;
  GtkQtExpanderArrow *arrow;
  explicit GtkQtTreeExpander (GtkWidget *w) : gw (w)
  {
    auto *l = new QHBoxLayout (this);
    l->setContentsMargins (0, 0, 0, 0);
    l->setSpacing (4);
    indent = new QWidget (this);
    indent->setFixedWidth (0);
    arrow = new GtkQtExpanderArrow (this);
    l->addWidget (indent);
    l->addWidget (arrow);
    l->addStretch (1);   /* the child goes before this, at its own width, as GTK packs it */
    arrow->toggled = [this] {
      ExpanderData *d = xd (gw);
      if (d->row) gtk_tree_list_row_set_expanded (d->row, !gtk_tree_list_row_get_expanded (d->row));
    };
  }
  void update_state ()
  {
    /* GTK's sizes (Adwaita): an 8 px indent per level, and one more in
       place of the arrow for a row that cannot expand (indent-for-icon);
       the arrow 16 px; 4 px between the parts */
    ExpanderData *d = xd (gw);
    int depth = d->row && d->indent_for_depth ? (int) gtk_tree_list_row_get_depth (d->row) : 0;
    bool expandable = d->row && gtk_tree_list_row_is_expandable (d->row) && !d->hide_expander;
    int levels = depth + (!expandable && d->indent_for_icon ? 1 : 0);
    indent->setFixedWidth (levels > 0 ? levels * 12 - 4 : 0);
    indent->setVisible (levels > 0);
    arrow->open = d->row && gtk_tree_list_row_get_expanded (d->row);
    arrow->blank = !expandable;
    arrow->setVisible (expandable);
    arrow->update ();
  }
};
static void expander_update (GtkWidget *w) { if (auto *q = dynamic_cast<GtkQtTreeExpander *> (gtkqt_qw (w))) q->update_state (); }
G_DEFINE_TYPE (GtkTreeExpander, gtk_tree_expander, GTK_TYPE_BIN)
static void gtk_tree_expander_init (GtkTreeExpander *) {}
static void gtk_tree_expander_class_init (GtkTreeExpanderClass *k)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (k), [] (GtkWidget *w) -> QObject * { return new GtkQtTreeExpander (w); });
  gtkqt_set_place (GTK_CONTAINER_CLASS (k), [] (GtkContainer *c, GtkWidget *child) {
    QWidget *q = gtkqt_qw (GTK_WIDGET (c)), *cw = gtkqt_qw (child);
    if (!q || !cw) return;
    cw->setParent (q);
    auto *l = static_cast<QBoxLayout *> (q->layout ());
    /* a child that asks to expand takes the room; otherwise it keeps its width */
    l->insertWidget (l->count () - 1, cw, gtk_widget_get_hexpand (child) ? 1 : 0);
    if (child->priv->visible) cw->show ();
  }, gtkqt_bin_unplace_simple);
  G_OBJECT_CLASS (k)->dispose = [] (GObject *o) {
    gtk_tree_expander_set_list_row (GTK_TREE_EXPANDER (o), nullptr);
    G_OBJECT_CLASS (gtk_tree_expander_parent_class)->dispose (o);
  };
  gtkqt_prop (k, g_param_spec_object ("list-row", nullptr, nullptr, GTK_TYPE_TREE_LIST_ROW, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_tree_expander_set_list_row (GTK_TREE_EXPANDER (o), (GtkTreeListRow *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, xd (GTK_WIDGET (o))->row); });
  gtkqt_prop (k, g_param_spec_object ("item", nullptr, nullptr, G_TYPE_OBJECT, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_take_object (v, gtk_tree_expander_get_item (GTK_TREE_EXPANDER (o))); });
  gtkqt_prop (k, g_param_spec_boolean ("indent-for-icon", nullptr, nullptr, TRUE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_tree_expander_set_indent_for_icon (GTK_TREE_EXPANDER (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, xd (GTK_WIDGET (o))->indent_for_icon); });
  gtkqt_prop (k, g_param_spec_boolean ("indent-for-depth", nullptr, nullptr, TRUE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_tree_expander_set_indent_for_depth (GTK_TREE_EXPANDER (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, xd (GTK_WIDGET (o))->indent_for_depth); });
  gtkqt_prop (k, g_param_spec_boolean ("hide-expander", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_tree_expander_set_hide_expander (GTK_TREE_EXPANDER (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, xd (GTK_WIDGET (o))->hide_expander); });
}
extern "C" {
GtkWidget *gtk_tree_expander_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_TREE_EXPANDER, nullptr); }
GtkWidget *gtk_tree_expander_get_child (GtkTreeExpander *e) { return gtk_bin_get_child (GTK_BIN (e)); }
void gtk_tree_expander_set_child (GtkTreeExpander *e, GtkWidget *child)
{
  if (GtkWidget *old = gtk_bin_get_child (GTK_BIN (e))) gtk_container_remove (GTK_CONTAINER (e), old);
  if (child) gtk_container_add (GTK_CONTAINER (e), child);
}
gpointer gtk_tree_expander_get_item (GtkTreeExpander *e)
{
  ExpanderData *d = xd (GTK_WIDGET (e));
  return d->row ? gtk_tree_list_row_get_item (d->row) : nullptr;
}
GtkTreeListRow *gtk_tree_expander_get_list_row (GtkTreeExpander *e) { return xd (GTK_WIDGET (e))->row; }
void gtk_tree_expander_set_list_row (GtkTreeExpander *e, GtkTreeListRow *row)
{
  ExpanderData *d = xd (GTK_WIDGET (e));
  if (row == d->row) return;
  if (d->row) { g_signal_handler_disconnect (d->row, d->row_id); g_object_unref (d->row); }
  d->row = row ? (GtkTreeListRow *) g_object_ref (row) : nullptr;
  d->row_id = 0;
  if (d->row)
    d->row_id = g_signal_connect_swapped (d->row, "notify::expanded", G_CALLBACK (expander_update), e);
  expander_update (GTK_WIDGET (e));
  g_object_notify (G_OBJECT (e), "list-row");
}
gboolean gtk_tree_expander_get_indent_for_icon (GtkTreeExpander *e) { return xd (GTK_WIDGET (e))->indent_for_icon; }
void gtk_tree_expander_set_indent_for_icon (GtkTreeExpander *e, gboolean v) { xd (GTK_WIDGET (e))->indent_for_icon = v; expander_update (GTK_WIDGET (e)); }
gboolean gtk_tree_expander_get_indent_for_depth (GtkTreeExpander *e) { return xd (GTK_WIDGET (e))->indent_for_depth; }
void gtk_tree_expander_set_indent_for_depth (GtkTreeExpander *e, gboolean v) { xd (GTK_WIDGET (e))->indent_for_depth = v; expander_update (GTK_WIDGET (e)); }
gboolean gtk_tree_expander_get_hide_expander (GtkTreeExpander *e) { return xd (GTK_WIDGET (e))->hide_expander; }
void gtk_tree_expander_set_hide_expander (GtkTreeExpander *e, gboolean v) { xd (GTK_WIDGET (e))->hide_expander = v; expander_update (GTK_WIDGET (e)); }
}
