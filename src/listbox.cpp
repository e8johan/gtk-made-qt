/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GtkListBox and GtkListBoxRow: a vertical list of rows holding any
 * widgets, with selection, activation, sorting, filtering and headers as
 * GTK 3 has them. The list lays its rows out in a QVBoxLayout; each row is
 * a QWidget drawing the selection behind its child.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <QtWidgets>

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

struct ListData {
  GtkSelectionMode mode = GTK_SELECTION_SINGLE;
  bool single_click = true;
  GtkListBoxSortFunc sort = nullptr;
  gpointer sort_data = nullptr;
  GDestroyNotify sort_destroy = nullptr;
  GtkListBoxFilterFunc filter = nullptr;
  gpointer filter_data = nullptr;
  GDestroyNotify filter_destroy = nullptr;
  GtkListBoxUpdateHeaderFunc header = nullptr;
  gpointer header_data = nullptr;
  GDestroyNotify header_destroy = nullptr;
  GtkWidget *placeholder = nullptr;
  GtkListBoxRow *cursor = nullptr;
  GListModel *model = nullptr;
  GtkListBoxCreateWidgetFunc create = nullptr;
  gpointer create_data = nullptr;
  GDestroyNotify create_destroy = nullptr;
  ~ListData ()
  {
    if (sort_destroy) sort_destroy (sort_data);
    if (filter_destroy) filter_destroy (filter_data);
    if (header_destroy) header_destroy (header_data);
    if (create_destroy) create_destroy (create_data);
    if (model) g_object_unref (model);
  }
};
static ListData *ld (GtkListBox *b)
{
  auto *d = static_cast<ListData *> (g_object_get_data (G_OBJECT (b), "gtkqt-listbox"));
  if (!d) {
    d = new ListData;
    g_object_set_data_full (G_OBJECT (b), "gtkqt-listbox", d, [] (gpointer p) { delete static_cast<ListData *> (p); });
  }
  return d;
}

struct RowData {
  bool selected = false, activatable = true, selectable = true;
  GtkWidget *header = nullptr;
};
static RowData *rd (GtkListBoxRow *r)
{
  auto *d = static_cast<RowData *> (g_object_get_data (G_OBJECT (r), "gtkqt-listbox-row"));
  if (!d) {
    d = new RowData;
    g_object_set_data_full (G_OBJECT (r), "gtkqt-listbox-row", d, [] (gpointer p) { delete static_cast<RowData *> (p); });
  }
  return d;
}

static GtkListBox *row_box (GtkListBoxRow *r)
{
  GtkWidget *p = GTK_WIDGET (r)->parent;
  return p && GTK_IS_LIST_BOX (p) ? GTK_LIST_BOX (p) : nullptr;
}
static QList<GtkListBoxRow *> rows (GtkListBox *b)
{
  QList<GtkListBoxRow *> l;
  for (GList *c = GTK_WIDGET (b)->priv->children; c; c = c->next)
    if (GTK_IS_LIST_BOX_ROW (c->data)) l << GTK_LIST_BOX_ROW (c->data);
  return l;
}
static void row_update (GtkListBoxRow *r);
static void select_row (GtkListBox *b, GtkListBoxRow *r, bool exclusive, bool toggle);

/* ---------- the row's Qt side ---------- */
class GtkQtListBoxRow : public QWidget {
public:
  GtkWidget *gw = nullptr;
protected:
  void paintEvent (QPaintEvent *) override
  {
    if (!gw || !gw->priv || gw->priv->destroyed) return;
    QPainter p (this);
    QPalette pal = palette ();
    if (rd (GTK_LIST_BOX_ROW (gw))->selected)
      p.fillRect (rect (), pal.color (isActiveWindow () ? QPalette::Active : QPalette::Inactive, QPalette::Highlight));
    else if (underMouse () && rd (GTK_LIST_BOX_ROW (gw))->activatable)
      p.fillRect (rect (), pal.color (QPalette::AlternateBase));
    if (hasFocus () && window ()->testAttribute (Qt::WA_KeyboardFocusChange)) {
      QStyleOptionFocusRect o;
      o.initFrom (this);
      style ()->drawPrimitive (QStyle::PE_FrameFocusRect, &o, &p, this);
    }
  }
  void enterEvent (QEnterEvent *) override { update (); }
  void leaveEvent (QEvent *) override { update (); }
  void mousePressEvent (QMouseEvent *e) override
  {
    if (e->button () != Qt::LeftButton || !gw || gw->priv->destroyed) return;
    auto *r = GTK_LIST_BOX_ROW (gw);
    GtkListBox *b = row_box (r);
    if (!b) return;
    setFocus (Qt::MouseFocusReason);
    GtkQtEmitGuard guard;
    ld (b)->cursor = r;
    bool ctrl = e->modifiers () & Qt::ControlModifier;
    if (ld (b)->mode == GTK_SELECTION_MULTIPLE && ctrl) select_row (b, r, false, true);
    else select_row (b, r, true, false);
    if (ld (b)->single_click && rd (r)->activatable && !ctrl) g_signal_emit_by_name (b, "row-activated", r);
  }
  void mouseDoubleClickEvent (QMouseEvent *e) override
  {
    if (e->button () != Qt::LeftButton || !gw || gw->priv->destroyed) return;
    auto *r = GTK_LIST_BOX_ROW (gw);
    GtkListBox *b = row_box (r);
    GtkQtEmitGuard guard;
    if (b && !ld (b)->single_click && rd (r)->activatable) g_signal_emit_by_name (b, "row-activated", r);
  }
  void keyPressEvent (QKeyEvent *e) override
  {
    auto *r = gw && !gw->priv->destroyed ? GTK_LIST_BOX_ROW (gw) : nullptr;
    GtkListBox *b = r ? row_box (r) : nullptr;
    if (!b) { QWidget::keyPressEvent (e); return; }
    GtkQtEmitGuard guard;
    if (e->key () == Qt::Key_Return || e->key () == Qt::Key_Enter || e->key () == Qt::Key_Space) {
      select_row (b, r, true, false);
      if (rd (r)->activatable) g_signal_emit_by_name (b, "row-activated", r);
      return;
    }
    int dir = e->key () == Qt::Key_Down ? 1 : e->key () == Qt::Key_Up ? -1 : 0;
    if (!dir) { QWidget::keyPressEvent (e); return; }
    QList<GtkListBoxRow *> all = rows (b);
    for (int i = all.indexOf (r) + dir; i >= 0 && i < all.size (); i += dir) {
      QWidget *q = gtkqt_qw (GTK_WIDGET (all[i]));
      if (!q || !q->isVisible ()) continue;
      q->setFocus (Qt::TabFocusReason);
      ld (b)->cursor = all[i];
      if (ld (b)->mode != GTK_SELECTION_NONE && !(e->modifiers () & Qt::ControlModifier)) select_row (b, all[i], true, false);
      break;
    }
  }
};

static QObject *row_create (GtkWidget *w)
{
  auto *q = new GtkQtListBoxRow;
  q->gw = w;
  q->setFocusPolicy (Qt::StrongFocus);
  q->setAttribute (Qt::WA_Hover);
  auto *l = new QHBoxLayout (q);
  l->setContentsMargins (0, 0, 0, 0);
  return q;
}

static void row_place (GtkContainer *c, GtkWidget *child)
{
  QWidget *q = gtkqt_qw (GTK_WIDGET (c)), *cw = gtkqt_qw (child);
  if (!q || !cw) return;
  cw->setParent (q);
  q->layout ()->addWidget (cw);
  if (child->priv->visible) cw->show ();
}

/* the row's colours follow its selection */
static void row_update (GtkListBoxRow *r)
{
  QWidget *q = gtkqt_qw (GTK_WIDGET (r));
  if (!q) return;
  bool sel = rd (r)->selected;
  for (QWidget *c : q->findChildren<QWidget *> ()) {
    QPalette p = c->palette ();
    if (sel) {
      if (!c->property ("gtkqt-listbox-pal").isValid ()) c->setProperty ("gtkqt-listbox-pal", QVariant::fromValue (c->palette ()));
      p.setColor (QPalette::WindowText, q->palette ().color (QPalette::HighlightedText));
      p.setColor (QPalette::Text, q->palette ().color (QPalette::HighlightedText));
      c->setPalette (p);
    } else if (c->property ("gtkqt-listbox-pal").isValid ()) {
      c->setPalette (c->property ("gtkqt-listbox-pal").value<QPalette> ());
      c->setProperty ("gtkqt-listbox-pal", QVariant ());
    }
  }
  q->update ();
}

G_DEFINE_TYPE (GtkListBoxRow, gtk_list_box_row, GTK_TYPE_BIN)
static void gtk_list_box_row_init (GtkListBoxRow *) {}
static void gtk_list_box_row_class_init (GtkListBoxRowClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), row_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), row_place, gtkqt_bin_unplace_simple);
  g_signal_new ("activate", G_TYPE_FROM_CLASS (klass), (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_ACTION), 0, nullptr, nullptr,
                nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_boolean ("activatable", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_list_box_row_set_activatable (GTK_LIST_BOX_ROW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_list_box_row_get_activatable (GTK_LIST_BOX_ROW (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("selectable", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_list_box_row_set_selectable (GTK_LIST_BOX_ROW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_list_box_row_get_selectable (GTK_LIST_BOX_ROW (o))); });
}

/* ---------- the list ---------- */
static QObject *list_create (GtkWidget *)
{
  auto *q = new QWidget;
  q->setAutoFillBackground (true);
  q->setBackgroundRole (QPalette::Base);
  auto *l = new QVBoxLayout (q);
  l->setContentsMargins (0, 0, 0, 0);
  l->setSpacing (0);
  l->addStretch (1);
  return q;
}

/* the rows in order (sorted), filtered, with their headers */
static void list_relayout (GtkListBox *b)
{
  QWidget *q = gtkqt_qw (GTK_WIDGET (b));
  if (!q) return;
  ListData *d = ld (b);
  auto *l = static_cast<QVBoxLayout *> (q->layout ());
  while (QLayoutItem *it = l->takeAt (0)) delete it;
  QList<GtkListBoxRow *> all = rows (b);
  if (d->sort)
    std::stable_sort (all.begin (), all.end (), [d] (GtkListBoxRow *x, GtkListBoxRow *y) { return d->sort (x, y, d->sort_data) < 0; });
  GtkListBoxRow *before = nullptr;
  int shown = 0;
  for (GtkListBoxRow *r : all) {
    QWidget *rw = gtkqt_qw (GTK_WIDGET (r));
    if (!rw) continue;
    bool visible = GTK_WIDGET (r)->priv->visible && (!d->filter || d->filter (r, d->filter_data));
    if (visible && d->header) d->header (r, before, d->header_data);
    if (GtkWidget *h = rd (r)->header) {
      if (QWidget *hw = gtkqt_qw (h)) {
        hw->setParent (q);
        l->addWidget (hw);
        hw->setVisible (visible && h->priv->visible);
      }
    }
    l->addWidget (rw);
    rw->setVisible (visible);
    if (visible) { before = r; shown++; }
  }
  if (d->placeholder)
    if (QWidget *pw = gtkqt_qw (d->placeholder)) {
      pw->setParent (q);
      l->addWidget (pw, 1);
      pw->setVisible (shown == 0);
    }
  l->addStretch (1);
}

static void list_place (GtkContainer *c, GtkWidget *child)
{
  if (QWidget *cw = gtkqt_qw (child)) cw->setParent (gtkqt_qw (GTK_WIDGET (c)));
  list_relayout (GTK_LIST_BOX (c));
}
static void list_unplace (GtkContainer *c, GtkWidget *child)
{
  GtkListBox *b = GTK_LIST_BOX (c);
  if (GTK_IS_LIST_BOX_ROW (child)) {
    bool was = rd (GTK_LIST_BOX_ROW (child))->selected;
    if (ld (b)->cursor == GTK_LIST_BOX_ROW (child)) ld (b)->cursor = nullptr;
    if (QWidget *cw = gtkqt_qw (child)) { cw->hide (); cw->setParent (nullptr); }
    if (GtkWidget *h = rd (GTK_LIST_BOX_ROW (child))->header) if (QWidget *hw = gtkqt_qw (h)) hw->hide ();
    if (was) { rd (GTK_LIST_BOX_ROW (child))->selected = false; g_signal_emit_by_name (b, "selected-rows-changed"); }
  } else if (QWidget *cw = gtkqt_qw (child)) { cw->hide (); cw->setParent (nullptr); }
}
/* any widget added becomes a row's child */
static void list_add (GtkContainer *c, GtkWidget *child) { gtk_list_box_insert (GTK_LIST_BOX (c), child, -1); }

static void select_row (GtkListBox *b, GtkListBoxRow *r, bool exclusive, bool toggle)
{
  ListData *d = ld (b);
  if (d->mode == GTK_SELECTION_NONE || (r && !rd (r)->selectable)) return;
  bool changed = false;
  if (exclusive || d->mode != GTK_SELECTION_MULTIPLE)
    for (GtkListBoxRow *o : rows (b))
      if (o != r && rd (o)->selected) { rd (o)->selected = false; row_update (o); changed = true; }
  bool emit_selected = false;
  if (r) {
    bool now = toggle ? !rd (r)->selected : true;
    if (!now && d->mode == GTK_SELECTION_BROWSE) now = true;
    if (rd (r)->selected != now) { rd (r)->selected = now; row_update (r); changed = true; emit_selected = now || d->mode != GTK_SELECTION_MULTIPLE; }
  }
  if (d->mode != GTK_SELECTION_MULTIPLE && (changed || emit_selected))
    g_signal_emit_by_name (b, "row-selected", r && rd (r)->selected ? r : nullptr);
  if (changed) g_signal_emit_by_name (b, "selected-rows-changed");
}

G_DEFINE_TYPE (GtkListBox, gtk_list_box, GTK_TYPE_CONTAINER)
static void gtk_list_box_init (GtkListBox *) {}
static void gtk_list_box_class_init (GtkListBoxClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), list_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), list_place, list_unplace);
  GTK_CONTAINER_CLASS (klass)->add = list_add;
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("row-selected", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_LIST_BOX_ROW);
  g_signal_new ("row-activated", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_LIST_BOX_ROW);
  g_signal_new ("selected-rows-changed", t, G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("activate-cursor-row", t, (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION), 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_enum ("selection-mode", nullptr, nullptr, gtk_selection_mode_get_type (), GTK_SELECTION_SINGLE, RW),
              [] (GObject *o, const GValue *v) { gtk_list_box_set_selection_mode (GTK_LIST_BOX (o), (GtkSelectionMode) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_list_box_get_selection_mode (GTK_LIST_BOX (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("activate-on-single-click", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_list_box_set_activate_on_single_click (GTK_LIST_BOX (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_list_box_get_activate_on_single_click (GTK_LIST_BOX (o))); });
}

extern "C" {
GtkWidget *gtk_list_box_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_LIST_BOX, nullptr); }
GtkWidget *gtk_list_box_row_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_LIST_BOX_ROW, nullptr); }

void gtk_list_box_insert (GtkListBox *b, GtkWidget *child, gint position)
{
  GtkWidget *row = child;
  if (!GTK_IS_LIST_BOX_ROW (child)) {
    row = gtk_list_box_row_new ();
    gtk_widget_show (row);
    gtk_container_add (GTK_CONTAINER (row), child);
  }
  GtkWidget *w = GTK_WIDGET (b);
  /* GTK_CONTAINER_CLASS->add would come back here: adopt directly */
  gtkqt_container_adopt (GTK_CONTAINER (b), row);
  if (position >= 0) {
    GList *link = g_list_find (w->priv->children, row);
    w->priv->children = g_list_remove_link (w->priv->children, link);
    w->priv->children = g_list_insert (w->priv->children, row, position);
    g_list_free (link);
    list_relayout (b);
  }
}
void gtk_list_box_prepend (GtkListBox *b, GtkWidget *child) { gtk_list_box_insert (b, child, 0); }

void gtk_list_box_select_row (GtkListBox *b, GtkListBoxRow *row) { if (row) select_row (b, row, ld (b)->mode != GTK_SELECTION_MULTIPLE, false); else gtk_list_box_unselect_all (b); }
void gtk_list_box_unselect_row (GtkListBox *b, GtkListBoxRow *row)
{
  if (!row || !rd (row)->selected || ld (b)->mode == GTK_SELECTION_BROWSE) return;
  rd (row)->selected = false;
  row_update (row);
  if (ld (b)->mode != GTK_SELECTION_MULTIPLE) g_signal_emit_by_name (b, "row-selected", (GtkListBoxRow *) nullptr);
  g_signal_emit_by_name (b, "selected-rows-changed");
}
void gtk_list_box_unselect_all (GtkListBox *b)
{
  if (ld (b)->mode == GTK_SELECTION_BROWSE) return;
  bool changed = false;
  for (GtkListBoxRow *r : rows (b)) if (rd (r)->selected) { rd (r)->selected = false; row_update (r); changed = true; }
  if (!changed) return;
  if (ld (b)->mode != GTK_SELECTION_MULTIPLE) g_signal_emit_by_name (b, "row-selected", (GtkListBoxRow *) nullptr);
  g_signal_emit_by_name (b, "selected-rows-changed");
}
void gtk_list_box_select_all (GtkListBox *b)
{
  if (ld (b)->mode != GTK_SELECTION_MULTIPLE) return;
  bool changed = false;
  for (GtkListBoxRow *r : rows (b)) if (!rd (r)->selected && rd (r)->selectable) { rd (r)->selected = true; row_update (r); changed = true; }
  if (changed) g_signal_emit_by_name (b, "selected-rows-changed");
}
GtkListBoxRow *gtk_list_box_get_selected_row (GtkListBox *b)
{
  for (GtkListBoxRow *r : rows (b)) if (rd (r)->selected) return r;
  return nullptr;
}
GList *gtk_list_box_get_selected_rows (GtkListBox *b)
{
  GList *l = nullptr;
  for (GtkListBoxRow *r : rows (b)) if (rd (r)->selected) l = g_list_append (l, r);
  return l;
}
void gtk_list_box_selected_foreach (GtkListBox *b, GtkListBoxForeachFunc func, gpointer data)
{
  for (GtkListBoxRow *r : rows (b)) if (rd (r)->selected) func (b, r, data);
}
void gtk_list_box_set_selection_mode (GtkListBox *b, GtkSelectionMode mode)
{
  ListData *d = ld (b);
  if (d->mode == mode) return;
  d->mode = mode;
  if (mode == GTK_SELECTION_NONE) gtk_list_box_unselect_all (b);
  else if (mode != GTK_SELECTION_MULTIPLE) {
    bool first = true;
    for (GtkListBoxRow *r : rows (b)) if (rd (r)->selected) { if (!first) { rd (r)->selected = false; row_update (r); } first = false; }
  }
  g_object_notify (G_OBJECT (b), "selection-mode");
}
GtkSelectionMode gtk_list_box_get_selection_mode (GtkListBox *b) { return ld (b)->mode; }
void gtk_list_box_set_activate_on_single_click (GtkListBox *b, gboolean single) { ld (b)->single_click = single; }
gboolean gtk_list_box_get_activate_on_single_click (GtkListBox *b) { return ld (b)->single_click; }

GtkListBoxRow *gtk_list_box_get_row_at_index (GtkListBox *b, gint index)
{
  GtkWidget *w = (GtkWidget *) g_list_nth_data (GTK_WIDGET (b)->priv->children, index);
  return w && GTK_IS_LIST_BOX_ROW (w) ? GTK_LIST_BOX_ROW (w) : nullptr;
}
GtkListBoxRow *gtk_list_box_get_row_at_y (GtkListBox *b, gint y)
{
  for (GtkListBoxRow *r : rows (b)) {
    QWidget *q = gtkqt_qw (GTK_WIDGET (r));
    if (q && q->isVisible () && y >= q->y () && y < q->y () + q->height ()) return r;
  }
  return nullptr;
}

void gtk_list_box_set_sort_func (GtkListBox *b, GtkListBoxSortFunc func, gpointer data, GDestroyNotify destroy)
{
  ListData *d = ld (b);
  if (d->sort_destroy) d->sort_destroy (d->sort_data);
  d->sort = func; d->sort_data = data; d->sort_destroy = destroy;
  list_relayout (b);
}
void gtk_list_box_set_filter_func (GtkListBox *b, GtkListBoxFilterFunc func, gpointer data, GDestroyNotify destroy)
{
  ListData *d = ld (b);
  if (d->filter_destroy) d->filter_destroy (d->filter_data);
  d->filter = func; d->filter_data = data; d->filter_destroy = destroy;
  list_relayout (b);
}
void gtk_list_box_set_header_func (GtkListBox *b, GtkListBoxUpdateHeaderFunc func, gpointer data, GDestroyNotify destroy)
{
  ListData *d = ld (b);
  if (d->header_destroy) d->header_destroy (d->header_data);
  d->header = func; d->header_data = data; d->header_destroy = destroy;
  list_relayout (b);
}
void gtk_list_box_invalidate_sort (GtkListBox *b) { list_relayout (b); }
void gtk_list_box_invalidate_filter (GtkListBox *b) { list_relayout (b); }
void gtk_list_box_invalidate_headers (GtkListBox *b) { list_relayout (b); }
void gtk_list_box_set_placeholder (GtkListBox *b, GtkWidget *placeholder)
{
  ListData *d = ld (b);
  if (d->placeholder) { if (QWidget *pw = gtkqt_qw (d->placeholder)) pw->hide (); g_object_unref (d->placeholder); }
  d->placeholder = placeholder ? GTK_WIDGET (g_object_ref_sink (placeholder)) : nullptr;
  list_relayout (b);
}
void gtk_list_box_set_adjustment (GtkListBox *, GtkAdjustment *) {}
GtkAdjustment *gtk_list_box_get_adjustment (GtkListBox *) { return nullptr; }
void gtk_list_box_drag_highlight_row (GtkListBox *, GtkListBoxRow *row) { if (row) gtk_drag_highlight (GTK_WIDGET (row)); }
void gtk_list_box_drag_unhighlight_row (GtkListBox *b)
{
  for (GtkListBoxRow *r : rows (b)) gtk_drag_unhighlight (GTK_WIDGET (r));
}

/* rows made from a list model's items, kept in step with it */
static void model_rebuild (GtkListBox *b)
{
  ListData *d = ld (b);
  for (GtkListBoxRow *r : rows (b)) gtk_widget_destroy (GTK_WIDGET (r));
  if (!d->model || !d->create) return;
  for (guint i = 0, n = g_list_model_get_n_items (d->model); i < n; i++) {
    gpointer item = g_list_model_get_item (d->model, i);
    GtkWidget *w = d->create (item, d->create_data);
    g_object_unref (item);
    if (w) { gtk_widget_show (w); gtk_list_box_insert (b, w, -1); }
  }
}
void gtk_list_box_bind_model (GtkListBox *b, GListModel *model, GtkListBoxCreateWidgetFunc create, gpointer data, GDestroyNotify destroy)
{
  ListData *d = ld (b);
  if (d->model) { g_signal_handlers_disconnect_by_data (d->model, b); g_object_unref (d->model); }
  if (d->create_destroy) d->create_destroy (d->create_data);
  d->model = model ? G_LIST_MODEL (g_object_ref (model)) : nullptr;
  d->create = create; d->create_data = data; d->create_destroy = destroy;
  if (model)
    g_signal_connect_swapped (model, "items-changed", G_CALLBACK (+[] (GtkListBox *box, guint, guint, guint) { model_rebuild (box); }), b);
  model_rebuild (b);
}

/* ---------- rows ---------- */
gint gtk_list_box_row_get_index (GtkListBoxRow *r)
{
  GtkListBox *b = row_box (r);
  return b ? g_list_index (GTK_WIDGET (b)->priv->children, r) : -1;
}
void gtk_list_box_row_changed (GtkListBoxRow *r) { if (GtkListBox *b = row_box (r)) list_relayout (b); }
gboolean gtk_list_box_row_is_selected (GtkListBoxRow *r) { return rd (r)->selected; }
void gtk_list_box_row_set_activatable (GtkListBoxRow *r, gboolean v) { rd (r)->activatable = v; }
gboolean gtk_list_box_row_get_activatable (GtkListBoxRow *r) { return rd (r)->activatable; }
void gtk_list_box_row_set_selectable (GtkListBoxRow *r, gboolean v)
{
  rd (r)->selectable = v;
  if (!v && rd (r)->selected) if (GtkListBox *b = row_box (r)) gtk_list_box_unselect_row (b, r);
}
gboolean gtk_list_box_row_get_selectable (GtkListBoxRow *r) { return rd (r)->selectable; }
void gtk_list_box_row_set_header (GtkListBoxRow *r, GtkWidget *header)
{
  RowData *d = rd (r);
  if (d->header == header) return;
  if (d->header) { if (QWidget *hw = gtkqt_qw (d->header)) { hw->hide (); hw->setParent (nullptr); } g_object_unref (d->header); }
  d->header = header ? GTK_WIDGET (g_object_ref_sink (header)) : nullptr;
}
GtkWidget *gtk_list_box_row_get_header (GtkListBoxRow *r) { return rd (r)->header; }
} /* extern "C" */
