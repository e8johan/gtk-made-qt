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
  bool separators = false;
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
    if (model) { g_signal_handlers_disconnect_by_data (model, owner); g_object_unref (model); }
  }
  gpointer owner = nullptr;
};
static ListData *ld (GtkListBox *b)
{
  auto *d = static_cast<ListData *> (g_object_get_data (G_OBJECT (b), "gtkqt-listbox"));
  if (!d) {
    d = new ListData;
    d->owner = b;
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
    GtkListBox *b = row_box (GTK_LIST_BOX_ROW (gw));
    if (b && ld (b)->separators) {
      p.setPen (pal.color (QPalette::Midlight));
      p.drawLine (0, height () - 1, width (), height () - 1);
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
  gtkqt_row_child_align (GTK_WIDGET (c), child);
  if (child->priv->visible) cw->show ();
}

/* a row's child keeps its halign / valign inside the row, as in GTK
 * (GIMP centres its colour area in the toolbox's flow box) */
void gtkqt_row_child_align (GtkWidget *row, GtkWidget *child)
{
  QWidget *q = gtkqt_qw (row), *cw = gtkqt_qw (child);
  if (q && cw && q->layout ()) q->layout ()->setAlignment (cw, gtkqt_child_alignment (child, Qt::Horizontal, TRUE));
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
  gtkqt_prop (klass, g_param_spec_boolean ("show-separators", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_list_box_set_show_separators (GTK_LIST_BOX (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_list_box_get_show_separators (GTK_LIST_BOX (o))); });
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

/* rows made from a list model's items, kept in step with it: only the
   rows of the items that changed are made again, so the others keep their
   selection and state, as in GTK */
static void model_changed (GtkListBox *b, guint pos, guint removed, guint added)
{
  ListData *d = ld (b);
  QList<GtkListBoxRow *> all = rows (b);
  for (guint i = 0; i < removed && pos + i < (guint) all.size (); i++) gtk_widget_destroy (GTK_WIDGET (all[pos + i]));
  if (!d->model || !d->create) return;
  for (guint i = 0; i < added; i++) {
    gpointer item = g_list_model_get_item (d->model, pos + i);
    GtkWidget *w = d->create (item, d->create_data);
    g_object_unref (item);
    if (w) {
      if (g_object_is_floating (w)) g_object_ref_sink (w);   /* transfer full: ours to drop once added */
      gtk_widget_show (w);
      gtk_list_box_insert (b, w, (gint) (pos + i));
      g_object_unref (w);
    }
  }
}
static void model_rebuild (GtkListBox *b)
{
  ListData *d = ld (b);
  for (GtkListBoxRow *r : rows (b)) gtk_widget_destroy (GTK_WIDGET (r));
  if (d->model) model_changed (b, 0, 0, g_list_model_get_n_items (d->model));
}
void gtk_list_box_bind_model (GtkListBox *b, GListModel *model, GtkListBoxCreateWidgetFunc create, gpointer data, GDestroyNotify destroy)
{
  ListData *d = ld (b);
  if (d->model) { g_signal_handlers_disconnect_by_data (d->model, b); g_object_unref (d->model); }
  if (d->create_destroy) d->create_destroy (d->create_data);
  d->model = model ? G_LIST_MODEL (g_object_ref (model)) : nullptr;
  d->create = create; d->create_data = data; d->create_destroy = destroy;
  if (model)
    g_signal_connect_swapped (model, "items-changed", G_CALLBACK (+[] (GtkListBox *box, guint pos, guint removed, guint added) {
      model_changed (box, pos, removed, added);
    }), b);
  model_rebuild (b);
}

/* GTK 4 */
void gtk_list_box_append (GtkListBox *b, GtkWidget *child) { gtk_list_box_insert (b, child, -1); }
/* the row, or the widget a row was made for */
void gtk_list_box_remove (GtkListBox *b, GtkWidget *child)
{
  GtkWidget *row = child;
  if (child->parent != GTK_WIDGET (b) && child->parent && GTK_IS_LIST_BOX_ROW (child->parent) && child->parent->parent == GTK_WIDGET (b))
    row = child->parent;
  if (row->parent != GTK_WIDGET (b)) { g_warning ("Tried to remove non-child %p", (void *) child); return; }
  gtk_container_remove (GTK_CONTAINER (b), row);
}
void gtk_list_box_remove_all (GtkListBox *b)
{
  for (GtkListBoxRow *r : rows (b)) gtk_container_remove (GTK_CONTAINER (b), GTK_WIDGET (r));
}
void gtk_list_box_set_show_separators (GtkListBox *b, gboolean show)
{
  ld (b)->separators = show;
  for (GtkListBoxRow *r : rows (b)) if (QWidget *q = gtkqt_qw (GTK_WIDGET (r))) q->update ();
  g_object_notify (G_OBJECT (b), "show-separators");
}
gboolean gtk_list_box_get_show_separators (GtkListBox *b) { return ld (b)->separators; }

/* ---------- rows ---------- */
void gtk_list_box_row_set_child (GtkListBoxRow *r, GtkWidget *child)
{
  if (GtkWidget *old = gtk_bin_get_child (GTK_BIN (r))) gtk_container_remove (GTK_CONTAINER (r), old);
  if (child) gtk_container_add (GTK_CONTAINER (r), child);
  g_object_notify (G_OBJECT (r), "child");
}
GtkWidget *gtk_list_box_row_get_child (GtkListBoxRow *r) { return gtk_bin_get_child (GTK_BIN (r)); }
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

/* ======================================================================
 * GtkFlowBox and GtkFlowBoxChild: children placed along lines that wrap
 * (at most max-children-per-line, at least min-children-per-line), as
 * GTK 3's; a QLayout of our own does the placing, height-for-width
 * ====================================================================== */
struct FlowData {
  GtkSelectionMode mode = GTK_SELECTION_SINGLE;
  bool single_click = true, homogeneous = false;
  guint row_spacing = 0, column_spacing = 0, min_per_line = 0, max_per_line = 7;
  GtkFlowBoxFilterFunc filter = nullptr;
  gpointer filter_data = nullptr;
  GDestroyNotify filter_destroy = nullptr;
  GtkFlowBoxSortFunc sort = nullptr;
  gpointer sort_data = nullptr;
  GDestroyNotify sort_destroy = nullptr;
  GListModel *model = nullptr;
  GtkFlowBoxCreateWidgetFunc create = nullptr;
  gpointer create_data = nullptr;
  GDestroyNotify create_destroy = nullptr;
  GtkAdjustment *hadj = nullptr, *vadj = nullptr;
  gpointer owner = nullptr;
  ~FlowData ()
  {
    if (filter_destroy) filter_destroy (filter_data);
    if (sort_destroy) sort_destroy (sort_data);
    if (create_destroy) create_destroy (create_data);
    if (model) { g_signal_handlers_disconnect_by_data (model, owner); g_object_unref (model); }
    if (hadj) g_object_unref (hadj);
    if (vadj) g_object_unref (vadj);
  }
};
static FlowData *fd (GtkFlowBox *b)
{
  auto *d = static_cast<FlowData *> (g_object_get_data (G_OBJECT (b), "gtkqt-flowbox"));
  if (!d) {
    d = new FlowData;
    d->owner = b;
    g_object_set_data_full (G_OBJECT (b), "gtkqt-flowbox", d, [] (gpointer p) { delete static_cast<FlowData *> (p); });
  }
  return d;
}
static bool &child_selected (GtkFlowBoxChild *c)
{
  auto *p = static_cast<bool *> (g_object_get_data (G_OBJECT (c), "gtkqt-flow-selected"));
  if (!p) { p = new bool (false); g_object_set_data_full (G_OBJECT (c), "gtkqt-flow-selected", p, [] (gpointer x) { delete static_cast<bool *> (x); }); }
  return *p;
}
static GtkFlowBox *child_box (GtkFlowBoxChild *c)
{
  GtkWidget *p = GTK_WIDGET (c)->parent;
  return p && GTK_IS_FLOW_BOX (p) ? GTK_FLOW_BOX (p) : nullptr;
}
static QList<GtkFlowBoxChild *> flow_children (GtkFlowBox *b)
{
  QList<GtkFlowBoxChild *> l;
  for (GList *c = GTK_WIDGET (b)->priv->children; c; c = c->next)
    if (GTK_IS_FLOW_BOX_CHILD (c->data)) l << GTK_FLOW_BOX_CHILD (c->data);
  return l;
}
/* the children shown, in their order */
static QList<GtkFlowBoxChild *> flow_shown (GtkFlowBox *b)
{
  FlowData *d = fd (b);
  QList<GtkFlowBoxChild *> all = flow_children (b), out;
  if (d->sort)
    std::stable_sort (all.begin (), all.end (), [d] (GtkFlowBoxChild *x, GtkFlowBoxChild *y) { return d->sort (x, y, d->sort_data) < 0; });
  /* hidden children keep their place (Qt skips them while hidden) */
  for (GtkFlowBoxChild *c : all)
    if (!d->filter || d->filter (c, d->filter_data)) out << c;
  return out;
}
static void flow_select (GtkFlowBox *b, GtkFlowBoxChild *c, bool exclusive, bool toggle);

class GtkQtFlowLayout : public QLayout {
public:
  GtkFlowBox *box;
  QList<QLayoutItem *> items;   /* the children's widgets, in the order shown */
  explicit GtkQtFlowLayout (GtkFlowBox *b, QWidget *parent) : QLayout (parent), box (b) { setContentsMargins (0, 0, 0, 0); }
  ~GtkQtFlowLayout () override { qDeleteAll (items); }
  void addItem (QLayoutItem *i) override { items << i; }
  int count () const override { return items.size (); }
  QLayoutItem *itemAt (int i) const override { return items.value (i); }
  QLayoutItem *takeAt (int i) override { return i >= 0 && i < items.size () ? items.takeAt (i) : nullptr; }
  Qt::Orientations expandingDirections () const override { return Qt::Horizontal; }
  bool hasHeightForWidth () const override { return true; }
  int heightForWidth (int w) const override { return place (QRect (0, 0, w, 0), false); }
  QList<QLayoutItem *> shown () const
  {
    QList<QLayoutItem *> l;
    for (QLayoutItem *i : items) if (!i->isEmpty ()) l << i;
    return l;
  }
  int cell_width () const
  {
    int w = 0;
    for (QLayoutItem *i : shown ()) w = qMax (w, i->sizeHint ().width ());
    return w;
  }
  QSize sizeHint () const override
  {
    FlowData *d = fd (box);
    QList<QLayoutItem *> s = shown ();
    int n = qMin ((int) s.size (), (int) qMax (d->max_per_line, 1u));
    int w = 0;
    if (d->homogeneous) w = n * cell_width ();
    else for (int k = 0; k < n; k++) w += s[k]->sizeHint ().width ();
    w += qMax (0, n - 1) * (int) d->column_spacing;
    return QSize (w, heightForWidth (w));
  }
  QSize minimumSize () const override
  {
    FlowData *d = fd (box);
    int n = qMax (1u, d->min_per_line);
    int w = n * cell_width () + (n - 1) * (int) d->column_spacing;
    return QSize (w, heightForWidth (w));
  }
  void setGeometry (const QRect &r) override { QLayout::setGeometry (r); place (r, true); }
  /* lays the children out in r; the height they take */
  int place (const QRect &r, bool apply) const
  {
    FlowData *d = fd (box);
    QList<QLayoutItem *> s = shown ();
    if (s.isEmpty ()) return 0;
    int cs = d->column_spacing, rs = d->row_spacing;
    int minn = qMax (1u, d->min_per_line), maxn = qMax ((guint) minn, d->max_per_line ? d->max_per_line : G_MAXINT);
    int y = r.y (), k = 0;
    if (d->homogeneous) {
      int cw = qMax (1, cell_width ());
      int n = qBound (minn, (r.width () + cs) / (cw + cs), maxn);
      n = qMin (n, (int) s.size ()) > 0 ? qMin (n, (int) s.size ()) : 1;
      int w = qMax (cw, (r.width () - (n - 1) * cs) / n);
      while (k < s.size ()) {
        int h = 0;
        for (int j = k; j < qMin (k + n, (int) s.size ()); j++) h = qMax (h, s[j]->hasHeightForWidth () ? s[j]->heightForWidth (w) : s[j]->sizeHint ().height ());
        for (int j = k; j < qMin (k + n, (int) s.size ()); j++)
          if (apply) s[j]->setGeometry (QRect (r.x () + (j - k) * (w + cs), y, w, h));
        y += h + rs;
        k += n;
      }
    } else {
      while (k < s.size ()) {
        int used = 0, n = 0;
        while (k + n < s.size () && n < maxn) {
          int iw = s[k + n]->sizeHint ().width ();
          if (n >= minn && used + (n ? cs : 0) + iw > r.width ()) break;
          used += (n ? cs : 0) + iw;
          n++;
        }
        int extra = qMax (0, r.width () - used) / qMax (1, n), x = r.x (), h = 0;
        for (int j = k; j < k + n; j++) h = qMax (h, s[j]->sizeHint ().height ());
        for (int j = k; j < k + n; j++) {
          int iw = s[j]->sizeHint ().width () + extra;
          if (apply) s[j]->setGeometry (QRect (x, y, iw, h));
          x += iw + cs;
        }
        y += h + rs;
        k += n;
      }
    }
    return y - rs - r.y ();
  }
};

/* the child's Qt side: draws its selection behind its widget */
class GtkQtFlowBoxChild : public QWidget {
public:
  GtkWidget *gw = nullptr;
protected:
  void paintEvent (QPaintEvent *) override
  {
    if (!gw || !gw->priv || gw->priv->destroyed) return;
    QPainter p (this);
    if (child_selected (GTK_FLOW_BOX_CHILD (gw)))
      p.fillRect (rect (), palette ().color (isActiveWindow () ? QPalette::Active : QPalette::Inactive, QPalette::Highlight));
    if (hasFocus () && window ()->testAttribute (Qt::WA_KeyboardFocusChange)) {
      QStyleOptionFocusRect o;
      o.initFrom (this);
      style ()->drawPrimitive (QStyle::PE_FrameFocusRect, &o, &p, this);
    }
  }
  void mousePressEvent (QMouseEvent *e) override
  {
    if (e->button () != Qt::LeftButton || !gw || gw->priv->destroyed) { QWidget::mousePressEvent (e); return; }
    auto *c = GTK_FLOW_BOX_CHILD (gw);
    GtkFlowBox *b = child_box (c);
    if (!b) return;
    GtkQtEmitGuard guard;
    bool ctrl = e->modifiers () & Qt::ControlModifier;
    if (fd (b)->mode != GTK_SELECTION_NONE) setFocus (Qt::MouseFocusReason);
    if (fd (b)->mode == GTK_SELECTION_MULTIPLE && ctrl) flow_select (b, c, false, true);
    else flow_select (b, c, true, false);
    if (fd (b)->single_click && !ctrl) g_signal_emit_by_name (b, "child-activated", c);
  }
  void mouseDoubleClickEvent (QMouseEvent *e) override
  {
    if (e->button () != Qt::LeftButton || !gw || gw->priv->destroyed) return;
    auto *c = GTK_FLOW_BOX_CHILD (gw);
    GtkFlowBox *b = child_box (c);
    GtkQtEmitGuard guard;
    if (b && !fd (b)->single_click) g_signal_emit_by_name (b, "child-activated", c);
  }
  void keyPressEvent (QKeyEvent *e) override
  {
    auto *c = gw && !gw->priv->destroyed ? GTK_FLOW_BOX_CHILD (gw) : nullptr;
    GtkFlowBox *b = c ? child_box (c) : nullptr;
    if (b && (e->key () == Qt::Key_Return || e->key () == Qt::Key_Enter || e->key () == Qt::Key_Space)) {
      GtkQtEmitGuard guard;
      flow_select (b, c, true, false);
      g_signal_emit_by_name (b, "child-activated", c);
      return;
    }
    QWidget::keyPressEvent (e);
  }
};

static QObject *flow_child_create (GtkWidget *w)
{
  auto *q = new GtkQtFlowBoxChild;
  q->gw = w;
  auto *l = new QHBoxLayout (q);
  l->setContentsMargins (0, 0, 0, 0);
  return q;
}

static void flow_child_update (GtkFlowBoxChild *c)
{
  if (QWidget *q = gtkqt_qw (GTK_WIDGET (c))) q->update ();
}

G_DEFINE_TYPE (GtkFlowBoxChild, gtk_flow_box_child, GTK_TYPE_BIN)
static void gtk_flow_box_child_init (GtkFlowBoxChild *) {}
static void gtk_flow_box_child_class_init (GtkFlowBoxChildClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), flow_child_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), row_place, gtkqt_bin_unplace_simple);
  g_signal_new ("activate", G_TYPE_FROM_CLASS (klass), (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_ACTION), 0, nullptr, nullptr,
                nullptr, G_TYPE_NONE, 0);
}

static QObject *flow_create (GtkWidget *w)
{
  auto *q = new QWidget;
  new GtkQtFlowLayout (GTK_FLOW_BOX (w), q);
  return q;
}

static void flow_relayout (GtkFlowBox *b)
{
  QWidget *q = gtkqt_qw (GTK_WIDGET (b));
  auto *l = q ? static_cast<GtkQtFlowLayout *> (q->layout ()) : nullptr;
  if (!l) return;
  while (QLayoutItem *it = l->takeAt (0)) delete it;
  QList<GtkFlowBoxChild *> shown = flow_shown (b);
  for (GtkFlowBoxChild *c : flow_children (b)) {
    QWidget *cw = gtkqt_qw (GTK_WIDGET (c));
    if (!cw) continue;
    bool vis = shown.contains (c);
    if (!vis) cw->hide ();
  }
  for (GtkFlowBoxChild *c : shown)
    if (QWidget *cw = gtkqt_qw (GTK_WIDGET (c))) {
      l->addWidget (cw);
      cw->setVisible (GTK_WIDGET (c)->priv->visible);
    }
  l->invalidate ();
  q->updateGeometry ();
}

static void flow_place (GtkContainer *c, GtkWidget *child)
{
  if (QWidget *cw = gtkqt_qw (child)) cw->setParent (gtkqt_qw (GTK_WIDGET (c)));
  flow_relayout (GTK_FLOW_BOX (c));
}
static void flow_unplace (GtkContainer *c, GtkWidget *child)
{
  GtkFlowBox *b = GTK_FLOW_BOX (c);
  bool was = GTK_IS_FLOW_BOX_CHILD (child) && child_selected (GTK_FLOW_BOX_CHILD (child));
  if (QWidget *cw = gtkqt_qw (child)) {
    if (QWidget *q = gtkqt_qw (GTK_WIDGET (c))) q->layout ()->removeWidget (cw);
    cw->hide ();
    cw->setParent (nullptr);
  }
  if (was) { child_selected (GTK_FLOW_BOX_CHILD (child)) = false; g_signal_emit_by_name (b, "selected-children-changed"); }
}
static void flow_add (GtkContainer *c, GtkWidget *child) { gtk_flow_box_insert (GTK_FLOW_BOX (c), child, -1); }

static void flow_select (GtkFlowBox *b, GtkFlowBoxChild *c, bool exclusive, bool toggle)
{
  FlowData *d = fd (b);
  if (d->mode == GTK_SELECTION_NONE) return;
  bool changed = false;
  if (exclusive || d->mode != GTK_SELECTION_MULTIPLE)
    for (GtkFlowBoxChild *o : flow_children (b))
      if (o != c && child_selected (o)) { child_selected (o) = false; flow_child_update (o); changed = true; }
  if (c) {
    bool now = toggle ? !child_selected (c) : true;
    if (!now && d->mode == GTK_SELECTION_BROWSE) now = true;
    if (child_selected (c) != now) { child_selected (c) = now; flow_child_update (c); changed = true; }
  }
  if (changed) g_signal_emit_by_name (b, "selected-children-changed");
}

G_DEFINE_TYPE (GtkFlowBox, gtk_flow_box, GTK_TYPE_CONTAINER)
static void gtk_flow_box_init (GtkFlowBox *) {}
#define FB(o) GTK_FLOW_BOX (o)
static void gtk_flow_box_class_init (GtkFlowBoxClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), flow_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), flow_place, flow_unplace);
  GTK_CONTAINER_CLASS (klass)->add = flow_add;
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("child-activated", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_FLOW_BOX_CHILD);
  g_signal_new ("selected-children-changed", t, G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("activate-cursor-child", t, (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION), 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_enum ("selection-mode", nullptr, nullptr, gtk_selection_mode_get_type (), GTK_SELECTION_SINGLE, RW),
              [] (GObject *o, const GValue *v) { gtk_flow_box_set_selection_mode (FB (o), (GtkSelectionMode) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_flow_box_get_selection_mode (FB (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("activate-on-single-click", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_flow_box_set_activate_on_single_click (FB (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_flow_box_get_activate_on_single_click (FB (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("homogeneous", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_flow_box_set_homogeneous (FB (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_flow_box_get_homogeneous (FB (o))); });
  gtkqt_prop (klass, g_param_spec_uint ("row-spacing", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_flow_box_set_row_spacing (FB (o), g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, gtk_flow_box_get_row_spacing (FB (o))); });
  gtkqt_prop (klass, g_param_spec_uint ("column-spacing", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_flow_box_set_column_spacing (FB (o), g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, gtk_flow_box_get_column_spacing (FB (o))); });
  gtkqt_prop (klass, g_param_spec_uint ("min-children-per-line", nullptr, nullptr, 0, G_MAXUINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_flow_box_set_min_children_per_line (FB (o), g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, gtk_flow_box_get_min_children_per_line (FB (o))); });
  gtkqt_prop (klass, g_param_spec_uint ("max-children-per-line", nullptr, nullptr, 1, G_MAXUINT, 7, RW),
              [] (GObject *o, const GValue *v) { gtk_flow_box_set_max_children_per_line (FB (o), g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, gtk_flow_box_get_max_children_per_line (FB (o))); });
}

extern "C" {
GtkWidget *gtk_flow_box_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_FLOW_BOX, nullptr); }
GtkWidget *gtk_flow_box_child_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_FLOW_BOX_CHILD, nullptr); }

void gtk_flow_box_insert (GtkFlowBox *b, GtkWidget *widget, gint position)
{
  GtkWidget *child = widget;
  if (!GTK_IS_FLOW_BOX_CHILD (widget)) {
    child = gtk_flow_box_child_new ();
    gtk_widget_show (child);
    gtk_container_add (GTK_CONTAINER (child), widget);
  }
  GtkWidget *w = GTK_WIDGET (b);
  gtkqt_container_adopt (GTK_CONTAINER (b), child);
  if (position >= 0) {
    GList *link = g_list_find (w->priv->children, child);
    w->priv->children = g_list_remove_link (w->priv->children, link);
    w->priv->children = g_list_insert (w->priv->children, child, position);
    g_list_free (link);
    flow_relayout (b);
  }
}

/* GTK 4 */
void gtk_flow_box_append (GtkFlowBox *b, GtkWidget *child) { gtk_flow_box_insert (b, child, -1); }
void gtk_flow_box_prepend (GtkFlowBox *b, GtkWidget *child) { gtk_flow_box_insert (b, child, 0); }
/* the child, or the widget a child was made for */
void gtk_flow_box_remove (GtkFlowBox *b, GtkWidget *widget)
{
  GtkWidget *child = widget;
  if (widget->parent != GTK_WIDGET (b) && widget->parent && GTK_IS_FLOW_BOX_CHILD (widget->parent) && widget->parent->parent == GTK_WIDGET (b))
    child = widget->parent;
  if (child->parent != GTK_WIDGET (b)) { g_warning ("Tried to remove non-child %p", (void *) widget); return; }
  gtk_container_remove (GTK_CONTAINER (b), child);
}
void gtk_flow_box_remove_all (GtkFlowBox *b)
{
  for (GtkFlowBoxChild *c : flow_children (b)) gtk_container_remove (GTK_CONTAINER (b), GTK_WIDGET (c));
}
/* the adjustments of the scrolled window around the box: kept for the
   program to read back; Qt's scroll area scrolls to the focused child */
void gtk_flow_box_set_hadjustment (GtkFlowBox *b, GtkAdjustment *a)
{
  FlowData *d = fd (b);
  if (a) g_object_ref_sink (a);
  if (d->hadj) g_object_unref (d->hadj);
  d->hadj = a;
}
void gtk_flow_box_set_vadjustment (GtkFlowBox *b, GtkAdjustment *a)
{
  FlowData *d = fd (b);
  if (a) g_object_ref_sink (a);
  if (d->vadj) g_object_unref (d->vadj);
  d->vadj = a;
}
/* children made from a list model's items, kept in step with it */
static void flow_model_changed (GtkFlowBox *b, guint pos, guint removed, guint added)
{
  FlowData *d = fd (b);
  QList<GtkFlowBoxChild *> all;
  for (GList *c = GTK_WIDGET (b)->priv->children; c; c = c->next)
    if (GTK_IS_FLOW_BOX_CHILD (c->data)) all << GTK_FLOW_BOX_CHILD (c->data);
  for (guint i = 0; i < removed && pos + i < (guint) all.size (); i++) gtk_widget_destroy (GTK_WIDGET (all[pos + i]));
  if (!d->model || !d->create) return;
  for (guint i = 0; i < added; i++) {
    gpointer item = g_list_model_get_item (d->model, pos + i);
    GtkWidget *w = d->create (item, d->create_data);
    g_object_unref (item);
    if (w) {
      if (g_object_is_floating (w)) g_object_ref_sink (w);   /* transfer full: ours to drop once added */
      gtk_widget_show (w);
      gtk_flow_box_insert (b, w, (gint) (pos + i));
      g_object_unref (w);
    }
  }
}
void gtk_flow_box_bind_model (GtkFlowBox *b, GListModel *model, GtkFlowBoxCreateWidgetFunc create, gpointer data, GDestroyNotify destroy)
{
  FlowData *d = fd (b);
  if (d->model) { g_signal_handlers_disconnect_by_data (d->model, b); g_object_unref (d->model); }
  if (d->create_destroy) d->create_destroy (d->create_data);
  d->model = model ? G_LIST_MODEL (g_object_ref (model)) : nullptr;
  d->create = create; d->create_data = data; d->create_destroy = destroy;
  /* a bound box is in the model's order */
  gtk_flow_box_set_sort_func (b, nullptr, nullptr, nullptr);
  gtk_flow_box_remove_all (b);
  if (model) {
    g_signal_connect_swapped (model, "items-changed", G_CALLBACK (+[] (GtkFlowBox *box, guint pos, guint removed, guint added) {
      flow_model_changed (box, pos, removed, added);
    }), b);
    flow_model_changed (b, 0, 0, g_list_model_get_n_items (model));
  }
}
void gtk_flow_box_child_set_child (GtkFlowBoxChild *c, GtkWidget *child)
{
  if (GtkWidget *old = gtk_bin_get_child (GTK_BIN (c))) gtk_container_remove (GTK_CONTAINER (c), old);
  if (child) gtk_container_add (GTK_CONTAINER (c), child);
  g_object_notify (G_OBJECT (c), "child");
}
GtkWidget *gtk_flow_box_child_get_child (GtkFlowBoxChild *c) { return gtk_bin_get_child (GTK_BIN (c)); }

GtkFlowBoxChild *gtk_flow_box_get_child_at_index (GtkFlowBox *b, gint idx)
{
  QList<GtkFlowBoxChild *> all = flow_children (b);
  return idx >= 0 && idx < all.size () ? all[idx] : nullptr;
}
GtkFlowBoxChild *gtk_flow_box_get_child_at_pos (GtkFlowBox *b, gint x, gint y)
{
  for (GtkFlowBoxChild *c : flow_shown (b))
    if (QWidget *cw = gtkqt_qw (GTK_WIDGET (c)))
      if (cw->geometry ().contains (x, y)) return c;
  return nullptr;
}

#define FLOW_SET(name, type, field) \
  void gtk_flow_box_set_##name (GtkFlowBox *b, type v) { \
    if (fd (b)->field == v) return; \
    fd (b)->field = v; \
    flow_relayout (b); \
    g_object_notify (G_OBJECT (b), #name); \
  }
void gtk_flow_box_set_homogeneous (GtkFlowBox *b, gboolean v)
{
  if (fd (b)->homogeneous == !!v) return;
  fd (b)->homogeneous = v;
  flow_relayout (b);
}
gboolean gtk_flow_box_get_homogeneous (GtkFlowBox *b) { return fd (b)->homogeneous; }
FLOW_SET (row_spacing, guint, row_spacing)
FLOW_SET (column_spacing, guint, column_spacing)
FLOW_SET (min_children_per_line, guint, min_per_line)
FLOW_SET (max_children_per_line, guint, max_per_line)
#undef FLOW_SET
guint gtk_flow_box_get_row_spacing (GtkFlowBox *b) { return fd (b)->row_spacing; }
guint gtk_flow_box_get_column_spacing (GtkFlowBox *b) { return fd (b)->column_spacing; }
guint gtk_flow_box_get_min_children_per_line (GtkFlowBox *b) { return fd (b)->min_per_line; }
guint gtk_flow_box_get_max_children_per_line (GtkFlowBox *b) { return fd (b)->max_per_line; }
void gtk_flow_box_set_activate_on_single_click (GtkFlowBox *b, gboolean single) { fd (b)->single_click = single; }
gboolean gtk_flow_box_get_activate_on_single_click (GtkFlowBox *b) { return fd (b)->single_click; }

GList *gtk_flow_box_get_selected_children (GtkFlowBox *b)
{
  GList *out = nullptr;
  for (GtkFlowBoxChild *c : flow_shown (b)) if (child_selected (c) && GTK_WIDGET (c)->priv->visible) out = g_list_append (out, c);
  return out;
}
void gtk_flow_box_selected_foreach (GtkFlowBox *b, GtkFlowBoxForeachFunc func, gpointer data)
{
  GList *l = gtk_flow_box_get_selected_children (b);
  for (GList *i = l; i; i = i->next) func (b, GTK_FLOW_BOX_CHILD (i->data), data);
  g_list_free (l);
}
void gtk_flow_box_select_child (GtkFlowBox *b, GtkFlowBoxChild *c) { flow_select (b, c, fd (b)->mode != GTK_SELECTION_MULTIPLE, false); }
void gtk_flow_box_unselect_child (GtkFlowBox *b, GtkFlowBoxChild *c)
{
  if (!child_selected (c) || fd (b)->mode == GTK_SELECTION_BROWSE) return;
  child_selected (c) = false;
  flow_child_update (c);
  g_signal_emit_by_name (b, "selected-children-changed");
}
void gtk_flow_box_select_all (GtkFlowBox *b)
{
  if (fd (b)->mode != GTK_SELECTION_MULTIPLE) return;
  bool changed = false;
  for (GtkFlowBoxChild *c : flow_shown (b)) if (!child_selected (c)) { child_selected (c) = true; flow_child_update (c); changed = true; }
  if (changed) g_signal_emit_by_name (b, "selected-children-changed");
}
void gtk_flow_box_unselect_all (GtkFlowBox *b)
{
  if (fd (b)->mode == GTK_SELECTION_BROWSE) return;
  bool changed = false;
  for (GtkFlowBoxChild *c : flow_children (b)) if (child_selected (c)) { child_selected (c) = false; flow_child_update (c); changed = true; }
  if (changed) g_signal_emit_by_name (b, "selected-children-changed");
}
void gtk_flow_box_set_selection_mode (GtkFlowBox *b, GtkSelectionMode mode)
{
  FlowData *d = fd (b);
  if (d->mode == mode) return;
  d->mode = mode;
  if (mode == GTK_SELECTION_NONE || mode == GTK_SELECTION_SINGLE || mode == GTK_SELECTION_BROWSE) {
    bool keep = mode != GTK_SELECTION_NONE, changed = false;
    for (GtkFlowBoxChild *c : flow_children (b))
      if (child_selected (c)) {
        if (keep) { keep = false; continue; }
        child_selected (c) = false;
        flow_child_update (c);
        changed = true;
      }
    if (changed) g_signal_emit_by_name (b, "selected-children-changed");
  }
  for (GtkFlowBoxChild *c : flow_children (b))
    if (QWidget *cw = gtkqt_qw (GTK_WIDGET (c))) cw->setFocusPolicy (mode == GTK_SELECTION_NONE ? Qt::NoFocus : Qt::StrongFocus);
  g_object_notify (G_OBJECT (b), "selection-mode");
}
GtkSelectionMode gtk_flow_box_get_selection_mode (GtkFlowBox *b) { return fd (b)->mode; }

void gtk_flow_box_set_filter_func (GtkFlowBox *b, GtkFlowBoxFilterFunc func, gpointer data, GDestroyNotify destroy)
{
  FlowData *d = fd (b);
  if (d->filter_destroy) d->filter_destroy (d->filter_data);
  d->filter = func;
  d->filter_data = data;
  d->filter_destroy = destroy;
  flow_relayout (b);
}
void gtk_flow_box_invalidate_filter (GtkFlowBox *b) { flow_relayout (b); }
void gtk_flow_box_set_sort_func (GtkFlowBox *b, GtkFlowBoxSortFunc func, gpointer data, GDestroyNotify destroy)
{
  FlowData *d = fd (b);
  if (d->sort_destroy) d->sort_destroy (d->sort_data);
  d->sort = func;
  d->sort_data = data;
  d->sort_destroy = destroy;
  flow_relayout (b);
}
void gtk_flow_box_invalidate_sort (GtkFlowBox *b) { flow_relayout (b); }

gint gtk_flow_box_child_get_index (GtkFlowBoxChild *c)
{
  GtkFlowBox *b = child_box (c);
  return b ? flow_children (b).indexOf (c) : -1;
}
gboolean gtk_flow_box_child_is_selected (GtkFlowBoxChild *c) { return child_selected (c); }
void gtk_flow_box_child_changed (GtkFlowBoxChild *c) { if (GtkFlowBox *b = child_box (c)) flow_relayout (b); }
} /* extern "C" */
