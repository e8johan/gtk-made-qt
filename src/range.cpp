/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GtkAdjustment and the widgets that use one: scales, scrollbars, spin
 * buttons. Also progress and level bars.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <QtWidgets>
#include <cmath>

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

/* ======================================================================
 * GtkAdjustment
 * ====================================================================== */
enum { ADJ_CHANGED, ADJ_VALUE_CHANGED, N_ADJ_SIGNALS };
static guint adj_signals[N_ADJ_SIGNALS];

G_DEFINE_TYPE (GtkAdjustment, gtk_adjustment, G_TYPE_INITIALLY_UNOWNED)
static void gtk_adjustment_init (GtkAdjustment *) {}

#define ADJ_PROP(name, field)                                                                           \
  gtkqt_prop (klass, g_param_spec_double (name, nullptr, nullptr, -G_MAXDOUBLE, G_MAXDOUBLE, 0, RW),    \
              [] (GObject *o, const GValue *v) { GTK_ADJUSTMENT (o)->field = g_value_get_double (v);   \
                                                 gtk_adjustment_changed (GTK_ADJUSTMENT (o)); },        \
              [] (GObject *o, GValue *v) { g_value_set_double (v, GTK_ADJUSTMENT (o)->field); })

static void gtk_adjustment_class_init (GtkAdjustmentClass *klass)
{
  GType t = G_TYPE_FROM_CLASS (klass);
  adj_signals[ADJ_CHANGED] = g_signal_new ("changed", t, (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_NO_RECURSE),
                                           G_STRUCT_OFFSET (GtkAdjustmentClass, changed), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  adj_signals[ADJ_VALUE_CHANGED] = g_signal_new ("value-changed", t, (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_NO_RECURSE),
                                                 G_STRUCT_OFFSET (GtkAdjustmentClass, value_changed), nullptr, nullptr, nullptr,
                                                 G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_double ("value", nullptr, nullptr, -G_MAXDOUBLE, G_MAXDOUBLE, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_adjustment_set_value (GTK_ADJUSTMENT (o), g_value_get_double (v)); },
              [] (GObject *o, GValue *v) { g_value_set_double (v, GTK_ADJUSTMENT (o)->value); });
  ADJ_PROP ("lower", lower);
  ADJ_PROP ("upper", upper);
  ADJ_PROP ("step-increment", step_increment);
  ADJ_PROP ("page-increment", page_increment);
  ADJ_PROP ("page-size", page_size);
}

extern "C" {

#undef gtk_adjustment_new
GtkAdjustment *gtk_adjustment_new (gdouble value, gdouble lower, gdouble upper, gdouble step_increment,
                                   gdouble page_increment, gdouble page_size)
{
  auto *a = (GtkAdjustment *) g_object_new (GTK_TYPE_ADJUSTMENT, nullptr);
  a->lower = lower;
  a->upper = upper;
  a->step_increment = step_increment;
  a->page_increment = page_increment;
  a->page_size = page_size;
  a->value = CLAMP (value, lower, MAX (lower, upper - page_size));
  return a;
}

gdouble gtk_adjustment_get_value (GtkAdjustment *a) { return a->value; }

void gtk_adjustment_set_value (GtkAdjustment *a, gdouble value)
{
  value = CLAMP (value, a->lower, MAX (a->lower, a->upper - a->page_size));
  if (value == a->value) return;
  a->value = value;
  g_signal_emit (a, adj_signals[ADJ_VALUE_CHANGED], 0);
  g_object_notify (G_OBJECT (a), "value");
}

void gtk_adjustment_clamp_page (GtkAdjustment *a, gdouble lower, gdouble upper)
{
  if (upper > a->value + a->page_size) gtk_adjustment_set_value (a, upper - a->page_size);
  if (lower < a->value) gtk_adjustment_set_value (a, lower);
}

void gtk_adjustment_changed (GtkAdjustment *a) { g_signal_emit (a, adj_signals[ADJ_CHANGED], 0); }
void gtk_adjustment_value_changed (GtkAdjustment *a) { g_signal_emit (a, adj_signals[ADJ_VALUE_CHANGED], 0); }

void gtk_adjustment_configure (GtkAdjustment *a, gdouble value, gdouble lower, gdouble upper,
                               gdouble step_increment, gdouble page_increment, gdouble page_size)
{
  a->lower = lower;
  a->upper = upper;
  a->step_increment = step_increment;
  a->page_increment = page_increment;
  a->page_size = page_size;
  gtk_adjustment_changed (a);
  gtk_adjustment_set_value (a, value);
}

gdouble gtk_adjustment_get_lower (GtkAdjustment *a) { return a->lower; }
gdouble gtk_adjustment_get_upper (GtkAdjustment *a) { return a->upper; }
gdouble gtk_adjustment_get_step_increment (GtkAdjustment *a) { return a->step_increment; }
gdouble gtk_adjustment_get_page_increment (GtkAdjustment *a) { return a->page_increment; }
gdouble gtk_adjustment_get_page_size (GtkAdjustment *a) { return a->page_size; }
void gtk_adjustment_set_lower (GtkAdjustment *a, gdouble v) { a->lower = v; gtk_adjustment_changed (a); }
void gtk_adjustment_set_upper (GtkAdjustment *a, gdouble v) { a->upper = v; gtk_adjustment_changed (a); }
void gtk_adjustment_set_step_increment (GtkAdjustment *a, gdouble v) { a->step_increment = v; gtk_adjustment_changed (a); }
void gtk_adjustment_set_page_increment (GtkAdjustment *a, gdouble v) { a->page_increment = v; gtk_adjustment_changed (a); }
void gtk_adjustment_set_page_size (GtkAdjustment *a, gdouble v) { a->page_size = v; gtk_adjustment_changed (a); }

} /* extern "C" */

/* ======================================================================
 * GtkRange / GtkScale / GtkScrollbar
 *
 * Qt sliders are integer based, so the adjustment's double range is mapped
 * onto integers with a resolution of 10^digits (at least 1/1000 of a step).
 * ====================================================================== */
struct RangeData {
  GtkAdjustment *adj = nullptr;
  gulong h_changed = 0, h_value = 0;
  int digits = 1;
  bool draw_value = true;
  GtkPositionType value_pos = GTK_POS_TOP;
  bool syncing = false;
  bool is_scale = false;
};

static RangeData *range_data (GtkWidget *w)
{
  auto *d = static_cast<RangeData *> (g_object_get_data (G_OBJECT (w), "gtkqt-range"));
  if (!d) {
    d = new RangeData;
    g_object_set_data_full (G_OBJECT (w), "gtkqt-range", d, [] (gpointer p) {
      auto *rd = static_cast<RangeData *> (p);
      if (rd->adj) g_object_unref (rd->adj);
      delete rd;
    });
  }
  return d;
}

static double range_resolution (RangeData *d)
{
  double r = std::pow (10.0, qMax (0, d->digits));
  if (d->adj && d->adj->step_increment > 0) r = qMax (r, 1.0 / d->adj->step_increment);
  return qMin (r, 1e6);
}

static QString range_format (GtkWidget *w, double value)
{
  RangeData *d = range_data (w);
  gchar *custom = nullptr;
  guint id = g_signal_lookup ("format-value", G_OBJECT_TYPE (w));
  if (id && g_signal_has_handler_pending (w, id, 0, FALSE))
    g_signal_emit (w, id, 0, value, &custom);
  if (custom) {
    QString s = gtkqt_str (custom);
    g_free (custom);
    return s;
  }
  return QString::number (value, 'f', qMax (0, d->digits));
}

static void range_sync_from_adj (GtkWidget *w)
{
  RangeData *d = range_data (w);
  auto *sl = gtkqt_inner<QAbstractSlider> (w);
  if (!sl || !d->adj) return;
  GtkAdjustment *a = d->adj;
  double res = range_resolution (d);
  d->syncing = true;
  sl->setRange (qRound (a->lower * res), qRound ((a->upper - a->page_size) * res));
  sl->setSingleStep (qMax (1, (int) qRound (a->step_increment * res)));
  sl->setPageStep (qMax (1, (int) qRound ((qobject_cast<QScrollBar *> (sl) ? a->page_size : a->page_increment) * res)));
  sl->setValue (qRound (a->value * res));
  d->syncing = false;
  if (auto *label = qobject_cast<QLabel *> (w->priv->content.data ())) {
    label->setText (range_format (w, a->value));
    /* as wide as the widest value of the range, as GTK measures it, so
     * the scale keeps its size while the value changes */
    QFontMetrics fm (label->font ());
    int wide = qMax (fm.horizontalAdvance (range_format (w, a->lower)), fm.horizontalAdvance (range_format (w, a->upper - a->page_size)));
    label->setMinimumWidth (wide + 2);
  }
}

static void range_value_changed_cb (GtkAdjustment *, gpointer w)
{
  range_sync_from_adj ((GtkWidget *) w);
  g_signal_emit_by_name (w, "value-changed");
}

static void range_changed_cb (GtkAdjustment *, gpointer w) { range_sync_from_adj ((GtkWidget *) w); }

static void range_connect_slider (GtkWidget *w, QAbstractSlider *sl)
{
  w->priv->inner = sl;
  gtkqt_connect (w, sl, &QAbstractSlider::valueChanged, [] (GtkWidget *rw, int v) {
    RangeData *d = range_data (rw);
    if (d->syncing || !d->adj) return;
    double value = v / range_resolution (d);
    if (d->is_scale && d->digits >= 0) value = std::round (value * std::pow (10.0, d->digits)) / std::pow (10.0, d->digits);
    /* the user moved it: change-value, whose default handler sets the
     * adjustment; a handler returning TRUE keeps it as it was */
    gboolean handled = FALSE;
    g_signal_emit_by_name (rw, "change-value", (gint) GTK_SCROLL_JUMP, value, &handled);
    if (handled && !rw->priv->destroyed) range_sync_from_adj (rw);
  });
}

static gboolean range_real_change_value (GtkRange *range, GtkScrollType, gdouble value)
{
  RangeData *d = range_data (GTK_WIDGET (range));
  if (!d->adj) return FALSE;
  value = CLAMP (value, d->adj->lower, d->adj->upper - d->adj->page_size);
  if (value != d->adj->value) gtk_adjustment_set_value (d->adj, value);
  else range_sync_from_adj (GTK_WIDGET (range));
  return FALSE;
}

/* keyboard steps (move-slider), as GTK binds them */
static void range_real_move_slider (GtkRange *range, GtkScrollType scroll)
{
  RangeData *d = range_data (GTK_WIDGET (range));
  if (!d->adj) return;
  GtkAdjustment *a = d->adj;
  double v = a->value;
  switch (scroll) {
  case GTK_SCROLL_STEP_BACKWARD: case GTK_SCROLL_STEP_LEFT: case GTK_SCROLL_STEP_UP: v -= a->step_increment; break;
  case GTK_SCROLL_STEP_FORWARD: case GTK_SCROLL_STEP_RIGHT: case GTK_SCROLL_STEP_DOWN: v += a->step_increment; break;
  case GTK_SCROLL_PAGE_BACKWARD: case GTK_SCROLL_PAGE_LEFT: case GTK_SCROLL_PAGE_UP: v -= a->page_increment; break;
  case GTK_SCROLL_PAGE_FORWARD: case GTK_SCROLL_PAGE_RIGHT: case GTK_SCROLL_PAGE_DOWN: v += a->page_increment; break;
  case GTK_SCROLL_START: v = a->lower; break;
  case GTK_SCROLL_END: v = a->upper - a->page_size; break;
  default: return;
  }
  gboolean handled = FALSE;
  g_signal_emit_by_name (range, "change-value", (gint) scroll, v, &handled);
}

static QObject *scale_create (GtkWidget *w)
{
  auto *qw = new QWidget;
  auto *l = new QBoxLayout (QBoxLayout::TopToBottom, qw);
  l->setContentsMargins (0, 0, 0, 0);
  l->setSpacing (2);
  auto *label = new QLabel (qw);
  label->setAlignment (Qt::AlignCenter);
  Qt::Orientation o = GTK_IS_VSCALE (w) ? Qt::Vertical : Qt::Horizontal;
  auto *sl = new QSlider (o, qw);
  if (o == Qt::Vertical) sl->setInvertedAppearance (true);   /* GTK puts the minimum at the top */
  l->addWidget (label);
  l->addWidget (sl, 1);
  w->priv->content = label;
  range_data (w)->is_scale = true;
  range_connect_slider (w, sl);
  if (o == Qt::Vertical) qw->setSizePolicy (QSizePolicy::Preferred, QSizePolicy::Expanding);
  return qw;
}

static thread_local QScrollBar *adopt_scrollbar;   /* gtkqt_scrollbar_wrap */
static thread_local GtkAdjustment *adopt_adjustment;

static QObject *scrollbar_create (GtkWidget *w)
{
  QScrollBar *sb = adopt_scrollbar;
  adopt_scrollbar = nullptr;
  if (!sb) sb = new QScrollBar (GTK_IS_VSCROLLBAR (w) ? Qt::Vertical : Qt::Horizontal);
  range_data (w)->digits = 0;
  range_connect_slider (w, sb);
  return sb;
}

static void scale_layout (GtkWidget *w)
{
  RangeData *d = range_data (w);
  QWidget *qw = gtkqt_qw (w);
  auto *label = qobject_cast<QLabel *> (w->priv->content.data ());
  auto *sl = gtkqt_inner<QAbstractSlider> (w);
  if (!qw || !label || !sl) return;
  auto *l = static_cast<QBoxLayout *> (qw->layout ());
  l->removeWidget (label);
  l->removeWidget (sl);
  bool before = d->value_pos == GTK_POS_TOP || d->value_pos == GTK_POS_LEFT;
  bool vertical_stack = d->value_pos == GTK_POS_TOP || d->value_pos == GTK_POS_BOTTOM;
  l->setDirection (vertical_stack ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
  if (before) { l->addWidget (label); l->addWidget (sl, 1); }
  else { l->addWidget (sl, 1); l->addWidget (label); }
  label->setVisible (d->draw_value);
}

G_DEFINE_TYPE (GtkRange, gtk_range, GTK_TYPE_WIDGET)
G_DEFINE_TYPE (GtkScale, gtk_scale, GTK_TYPE_RANGE)
G_DEFINE_TYPE (GtkHScale, gtk_hscale, GTK_TYPE_SCALE)
G_DEFINE_TYPE (GtkVScale, gtk_vscale, GTK_TYPE_SCALE)
G_DEFINE_TYPE (GtkScrollbar, gtk_scrollbar, GTK_TYPE_RANGE)
G_DEFINE_TYPE (GtkHScrollbar, gtk_hscrollbar, GTK_TYPE_SCROLLBAR)
G_DEFINE_TYPE (GtkVScrollbar, gtk_vscrollbar, GTK_TYPE_SCROLLBAR)

/* window-less, as in GTK: a GTK 2 program drawing on it (GIMP's colour
 * scales) draws in its parent window's coordinates, at its allocation */
static void gtk_range_init (GtkRange *r) { gtk_widget_set_has_window (GTK_WIDGET (r), FALSE); }
static void gtk_range_constructed (GObject *o)
{
  G_OBJECT_CLASS (gtk_range_parent_class)->constructed (o);
  if (!range_data (GTK_WIDGET (o))->adj) {
    GtkAdjustment *adj = adopt_adjustment;   /* a wrapped scroll bar keeps its range */
    adopt_adjustment = nullptr;
    gtk_range_set_adjustment (GTK_RANGE (o), adj ? adj : gtk_adjustment_new (0, 0, 100, 1, 10, 0));
  }
}
static void gtk_range_dispose (GObject *o)
{
  RangeData *d = range_data (GTK_WIDGET (o));
  if (d->adj) {
    g_signal_handler_disconnect (d->adj, d->h_changed);
    g_signal_handler_disconnect (d->adj, d->h_value);
    g_object_unref (d->adj);
    d->adj = nullptr;
  }
  G_OBJECT_CLASS (gtk_range_parent_class)->dispose (o);
}
static void gtk_range_class_init (GtkRangeClass *klass)
{
  G_OBJECT_CLASS (klass)->constructed = gtk_range_constructed;
  G_OBJECT_CLASS (klass)->dispose = gtk_range_dispose;
  g_signal_new ("value-changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new_class_handler ("change-value", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_CALLBACK (range_real_change_value),
                              g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 2, gtk_scroll_type_get_type (), G_TYPE_DOUBLE);
  g_signal_new_class_handler ("move-slider", G_TYPE_FROM_CLASS (klass), (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION),
                              G_CALLBACK (range_real_move_slider), nullptr, nullptr, nullptr, G_TYPE_NONE, 1, gtk_scroll_type_get_type ());
  g_signal_new ("adjust-bounds", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_DOUBLE);
  gtkqt_prop (klass, g_param_spec_object ("adjustment", nullptr, nullptr, GTK_TYPE_ADJUSTMENT, RW),
              [] (GObject *o, const GValue *v) { if (auto *a = (GtkAdjustment *) g_value_get_object (v)) gtk_range_set_adjustment (GTK_RANGE (o), a); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_range_get_adjustment (GTK_RANGE (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("inverted", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_range_set_inverted (GTK_RANGE (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("orientation", nullptr, nullptr, gtk_orientation_get_type (), GTK_ORIENTATION_HORIZONTAL, RW),
              [] (GObject *o, const GValue *v) { gtk_orientable_set_orientation ((GtkOrientable *) o, (GtkOrientation) g_value_get_enum (v)); }, nullptr);
}
static void gtk_scale_init (GtkScale *) {}
static void gtk_scale_class_init (GtkScaleClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), scale_create);
  g_signal_new ("format-value", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_first_wins, nullptr,
                nullptr, G_TYPE_STRING, 1, G_TYPE_DOUBLE);
  gtkqt_prop (klass, g_param_spec_int ("digits", nullptr, nullptr, -1, 64, 1, RW),
              [] (GObject *o, const GValue *v) { gtk_scale_set_digits (GTK_SCALE (o), g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, gtk_scale_get_digits (GTK_SCALE (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("draw-value", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_scale_set_draw_value (GTK_SCALE (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_scale_get_draw_value (GTK_SCALE (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("value-pos", nullptr, nullptr, gtk_position_type_get_type (), GTK_POS_TOP, RW),
              [] (GObject *o, const GValue *v) { gtk_scale_set_value_pos (GTK_SCALE (o), (GtkPositionType) g_value_get_enum (v)); }, nullptr);
}
static void gtk_hscale_init (GtkHScale *) {}
static void gtk_hscale_class_init (GtkHScaleClass *) {}
static void gtk_vscale_init (GtkVScale *) {}
static void gtk_vscale_class_init (GtkVScaleClass *) {}
static void gtk_scrollbar_init (GtkScrollbar *) {}
static void gtk_scrollbar_class_init (GtkScrollbarClass *klass) { gtkqt_set_create (GTK_WIDGET_CLASS (klass), scrollbar_create); }
static void gtk_hscrollbar_init (GtkHScrollbar *) {}
static void gtk_hscrollbar_class_init (GtkHScrollbarClass *) {}
static void gtk_vscrollbar_init (GtkVScrollbar *) {}
static void gtk_vscrollbar_class_init (GtkVScrollbarClass *) {}

extern "C" {

GtkAdjustment *gtk_range_get_adjustment (GtkRange *range) { return range_data (GTK_WIDGET (range))->adj; }

void gtk_range_set_adjustment (GtkRange *range, GtkAdjustment *adjustment)
{
  RangeData *d = range_data (GTK_WIDGET (range));
  if (d->adj == adjustment) return;
  if (d->adj) {
    g_signal_handler_disconnect (d->adj, d->h_changed);
    g_signal_handler_disconnect (d->adj, d->h_value);
    g_object_unref (d->adj);
  }
  d->adj = adjustment;
  if (!adjustment) return;
  g_object_ref_sink (adjustment);
  d->h_changed = g_signal_connect (adjustment, "changed", G_CALLBACK (range_changed_cb), range);
  d->h_value = g_signal_connect (adjustment, "value-changed", G_CALLBACK (range_value_changed_cb), range);
  range_sync_from_adj (GTK_WIDGET (range));
}

gdouble gtk_range_get_value (GtkRange *range)
{
  RangeData *d = range_data (GTK_WIDGET (range));
  return d->adj ? d->adj->value : 0;
}

void gtk_range_set_value (GtkRange *range, gdouble value)
{
  if (GtkAdjustment *a = range_data (GTK_WIDGET (range))->adj) gtk_adjustment_set_value (a, value);
}

void gtk_range_set_range (GtkRange *range, gdouble min, gdouble max)
{
  GtkAdjustment *a = range_data (GTK_WIDGET (range))->adj;
  if (!a) return;
  gtk_adjustment_configure (a, CLAMP (a->value, min, max), min, max, a->step_increment, a->page_increment, a->page_size);
}

void gtk_range_set_increments (GtkRange *range, gdouble step, gdouble page)
{
  GtkAdjustment *a = range_data (GTK_WIDGET (range))->adj;
  if (!a) return;
  a->step_increment = step;
  a->page_increment = page;
  gtk_adjustment_changed (a);
}

void gtk_range_set_inverted (GtkRange *range, gboolean setting)
{
  if (auto *sl = gtkqt_inner<QAbstractSlider> (GTK_WIDGET (range)))
    sl->setInvertedAppearance (qobject_cast<QSlider *> (sl) && sl->orientation () == Qt::Vertical ? !setting : setting);
}

gboolean gtk_range_get_inverted (GtkRange *range)
{
  auto *sl = gtkqt_inner<QAbstractSlider> (GTK_WIDGET (range));
  if (!sl) return FALSE;
  bool inv = sl->invertedAppearance ();
  return qobject_cast<QSlider *> (sl) && sl->orientation () == Qt::Vertical ? !inv : inv;
}

/* flippable: a horizontal range runs right to left in RTL locales */
void gtk_range_set_flippable (GtkRange *range, gboolean flippable)
{
  g_object_set_data (G_OBJECT (range), "gtkqt-flippable", GINT_TO_POINTER (flippable));
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (range)))
    qw->setLayoutDirection (flippable ? QGuiApplication::layoutDirection () : Qt::LeftToRight);
}
gboolean gtk_range_get_flippable (GtkRange *range) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (range), "gtkqt-flippable")); }

/* values the user sets are rounded to this many digits (GTK's "change-value") */
void gtk_range_set_round_digits (GtkRange *range, gint round_digits)
{
  g_object_set_data (G_OBJECT (range), "gtkqt-round-digits", GINT_TO_POINTER (round_digits + 1));
}
gint gtk_range_get_round_digits (GtkRange *range) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (range), "gtkqt-round-digits")) - 1; }

/* the steppers are the style's: they follow the value's limits there */
void gtk_range_set_lower_stepper_sensitivity (GtkRange *range, GtkSensitivityType s)
{
  g_object_set_data (G_OBJECT (range), "gtkqt-lower-stepper", GINT_TO_POINTER (s));
}
void gtk_range_set_upper_stepper_sensitivity (GtkRange *range, GtkSensitivityType s)
{
  g_object_set_data (G_OBJECT (range), "gtkqt-upper-stepper", GINT_TO_POINTER (s));
}
GtkSensitivityType gtk_range_get_lower_stepper_sensitivity (GtkRange *range)
{
  return (GtkSensitivityType) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (range), "gtkqt-lower-stepper"));
}
GtkSensitivityType gtk_range_get_upper_stepper_sensitivity (GtkRange *range)
{
  return (GtkSensitivityType) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (range), "gtkqt-upper-stepper"));
}

void gtk_range_set_slider_size_fixed (GtkRange *range, gboolean size_fixed)
{
  g_object_set_data (G_OBJECT (range), "gtkqt-slider-fixed", GINT_TO_POINTER (size_fixed));
}
/* GTK 2: the slider's shortest length. Qt's style decides that
 * (PM_ScrollBarSliderMin); the value is kept for the program */
void gtk_range_set_min_slider_size (GtkRange *range, gboolean min_size)
{
  g_object_set_data (G_OBJECT (range), "gtkqt-min-slider", GINT_TO_POINTER (min_size));
}
static void slider_option (QAbstractSlider *sl, QStyleOptionSlider *opt);
gint gtk_range_get_min_slider_size (GtkRange *range)
{
  if (gint v = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (range), "gtkqt-min-slider"))) return v;
  /* a scale's is its slider's length (GTK sets it from slider-length):
     GIMP's colour scales centre their markers and gradients on it */
  if (auto *sl = qobject_cast<QSlider *> (gtkqt_inner<QAbstractSlider> (GTK_WIDGET (range)))) {
    QStyleOptionSlider opt;
    slider_option (sl, &opt);
    QRect hr = sl->style ()->subControlRect (QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, sl);
    if (int len = sl->orientation () == Qt::Horizontal ? hr.width () : hr.height ()) return len;
  }
  return QApplication::style ()->pixelMetric (QStyle::PM_ScrollBarSliderMin, nullptr, gtkqt_qw (GTK_WIDGET (range)));
}
gboolean gtk_range_get_slider_size_fixed (GtkRange *range) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (range), "gtkqt-slider-fixed")); }

static void slider_option (QAbstractSlider *sl, QStyleOptionSlider *opt)
{
  opt->initFrom (sl);
  opt->orientation = sl->orientation ();
  opt->minimum = sl->minimum ();
  opt->maximum = sl->maximum ();
  opt->sliderPosition = sl->sliderPosition ();
  opt->sliderValue = sl->value ();
  opt->singleStep = sl->singleStep ();
  opt->pageStep = sl->pageStep ();
  opt->upsideDown = sl->invertedAppearance () != (sl->orientation () == Qt::Horizontal && sl->layoutDirection () == Qt::RightToLeft);
  if (auto *s = qobject_cast<QSlider *> (sl)) { opt->tickPosition = s->tickPosition (); opt->tickInterval = s->tickInterval (); }
}

/* the trough, in the range's coordinates */
void gtk_range_get_range_rect (GtkRange *range, GdkRectangle *rect)
{
  auto *sl = gtkqt_inner<QAbstractSlider> (GTK_WIDGET (range));
  QRect r;
  if (sl) {
    QStyleOptionSlider opt;
    slider_option (sl, &opt);
    QStyle::ComplexControl cc = qobject_cast<QScrollBar *> (sl) ? QStyle::CC_ScrollBar : QStyle::CC_Slider;
    r = sl->style ()->subControlRect (cc, &opt, cc == QStyle::CC_ScrollBar ? QStyle::SC_ScrollBarGroove : QStyle::SC_SliderGroove, sl);
    /* a scale's trough in GTK is as thick as its slider (Qt's groove is a
     * thin line): GIMP's colour scales paint their gradient in it */
    if (cc == QStyle::CC_Slider) {
      QRect hr = sl->style ()->subControlRect (cc, &opt, QStyle::SC_SliderHandle, sl);
      if (sl->orientation () == Qt::Horizontal) { r.setTop (qMin (r.top (), hr.top ())); r.setBottom (qMax (r.bottom (), hr.bottom ())); }
      else { r.setLeft (qMin (r.left (), hr.left ())); r.setRight (qMax (r.right (), hr.right ())); }
    }
    if (QWidget *qw = gtkqt_qw (GTK_WIDGET (range))) r.translate (sl->mapTo (qw, QPoint (0, 0)));
  }
  if (rect) *rect = { r.x (), r.y (), r.width (), r.height () };
}

/* where the slider starts and ends along the trough */
void gtk_range_get_slider_range (GtkRange *range, gint *start, gint *end)
{
  auto *sl = gtkqt_inner<QAbstractSlider> (GTK_WIDGET (range));
  QRect r;
  if (sl) {
    QStyleOptionSlider opt;
    slider_option (sl, &opt);
    QStyle::ComplexControl cc = qobject_cast<QScrollBar *> (sl) ? QStyle::CC_ScrollBar : QStyle::CC_Slider;
    r = sl->style ()->subControlRect (cc, &opt, cc == QStyle::CC_ScrollBar ? QStyle::SC_ScrollBarSlider : QStyle::SC_SliderHandle, sl);
  }
  bool h = !sl || sl->orientation () == Qt::Horizontal;
  if (start) *start = h ? r.left () : r.top ();
  if (end) *end = h ? r.right () + 1 : r.bottom () + 1;
}

void gtk_range_set_update_policy (GtkRange *range, GtkUpdateType policy)
{
  if (auto *sl = gtkqt_inner<QAbstractSlider> (GTK_WIDGET (range))) sl->setTracking (policy == GTK_UPDATE_CONTINUOUS);
}

GtkWidget *gtk_scale_new (GtkOrientation orientation, GtkAdjustment *adjustment)
{
  GtkWidget *w = (GtkWidget *) g_object_new (orientation == GTK_ORIENTATION_VERTICAL ? GTK_TYPE_VSCALE : GTK_TYPE_HSCALE,
                                             "adjustment", adjustment, nullptr);
  return w;
}

GtkWidget *gtk_scale_new_with_range (GtkOrientation orientation, gdouble min, gdouble max, gdouble step)
{
  GtkWidget *w = gtk_scale_new (orientation, gtk_adjustment_new (min, min, max, step, 10 * step, 0));
  int digits = 0;
  for (double s = std::fabs (step); s > 0 && s < 1 && digits < 5; s *= 10) digits++;
  gtk_scale_set_digits (GTK_SCALE (w), digits);
  return w;
}

GtkWidget *gtk_hscale_new (GtkAdjustment *adjustment) { return gtk_scale_new (GTK_ORIENTATION_HORIZONTAL, adjustment); }
GtkWidget *gtk_vscale_new (GtkAdjustment *adjustment) { return gtk_scale_new (GTK_ORIENTATION_VERTICAL, adjustment); }
GtkWidget *gtk_hscale_new_with_range (gdouble min, gdouble max, gdouble step) { return gtk_scale_new_with_range (GTK_ORIENTATION_HORIZONTAL, min, max, step); }
GtkWidget *gtk_vscale_new_with_range (gdouble min, gdouble max, gdouble step) { return gtk_scale_new_with_range (GTK_ORIENTATION_VERTICAL, min, max, step); }

void gtk_scale_set_digits (GtkScale *scale, gint digits)
{
  range_data (GTK_WIDGET (scale))->digits = digits;
  range_sync_from_adj (GTK_WIDGET (scale));
}

gint gtk_scale_get_digits (GtkScale *scale) { return range_data (GTK_WIDGET (scale))->digits; }

void gtk_scale_set_draw_value (GtkScale *scale, gboolean draw_value)
{
  range_data (GTK_WIDGET (scale))->draw_value = draw_value;
  scale_layout (GTK_WIDGET (scale));
}

gboolean gtk_scale_get_draw_value (GtkScale *scale) { return range_data (GTK_WIDGET (scale))->draw_value; }

void gtk_scale_set_value_pos (GtkScale *scale, GtkPositionType pos)
{
  range_data (GTK_WIDGET (scale))->value_pos = pos;
  scale_layout (GTK_WIDGET (scale));
}

void gtk_scale_set_has_origin (GtkScale *, gboolean) {}

void gtk_scale_add_mark (GtkScale *scale, gdouble, GtkPositionType, const gchar *)
{
  if (auto *s = gtkqt_inner<QSlider> (GTK_WIDGET (scale))) s->setTickPosition (QSlider::TicksBelow);
}

void gtk_scale_clear_marks (GtkScale *scale)
{
  if (auto *s = gtkqt_inner<QSlider> (GTK_WIDGET (scale))) s->setTickPosition (QSlider::NoTicks);
}

GtkWidget *gtk_scrollbar_new (GtkOrientation orientation, GtkAdjustment *adjustment)
{
  return (GtkWidget *) g_object_new (orientation == GTK_ORIENTATION_VERTICAL ? GTK_TYPE_VSCROLLBAR : GTK_TYPE_HSCROLLBAR,
                                     "adjustment", adjustment, nullptr);
}

} /* extern "C" */

/* a GtkScrollbar on a QScrollBar Qt made (a scroll area's), on adjustment;
   it lives as long as the QScrollBar, with parent as its GTK parent */
GtkWidget *gtkqt_scrollbar_wrap (QScrollBar *sb, GtkAdjustment *adjustment, GtkWidget *parent)
{
  if (!sb) return nullptr;
  if (GtkWidget *w = gtkqt_from_qobject (sb))
    if (GTK_IS_SCROLLBAR (w) && gtkqt_obj (w) == sb) return w;
  gtkqt_ensure_app ();
  GType t = sb->orientation () == Qt::Vertical ? GTK_TYPE_VSCROLLBAR : GTK_TYPE_HSCROLLBAR;
  adopt_scrollbar = sb;
  adopt_adjustment = adjustment;
  auto *w = (GtkWidget *) g_object_ref_sink (g_object_new (t, nullptr));
  gtkqt_obj (w);
  adopt_scrollbar = nullptr;
  adopt_adjustment = nullptr;
  w->priv->visible = sb->isVisibleTo (sb->parentWidget ());
  w->parent = parent;
  QObject::connect (sb, &QObject::destroyed, [w] { w->parent = nullptr; g_object_unref (w); });
  return w;
}

extern "C" {
GtkWidget *gtk_hscrollbar_new (GtkAdjustment *adjustment) { return gtk_scrollbar_new (GTK_ORIENTATION_HORIZONTAL, adjustment); }
GtkWidget *gtk_vscrollbar_new (GtkAdjustment *adjustment) { return gtk_scrollbar_new (GTK_ORIENTATION_VERTICAL, adjustment); }

} /* extern "C" */

/* ======================================================================
 * GtkSpinButton
 * ====================================================================== */
static void spin_sync (GtkWidget *w)
{
  RangeData *d = range_data (w);
  auto *s = gtkqt_q<QDoubleSpinBox> (w);
  if (!s || !d->adj) return;
  d->syncing = true;
  s->setDecimals (qMax (0, d->digits));
  s->setRange (d->adj->lower, d->adj->upper - d->adj->page_size);
  s->setSingleStep (d->adj->step_increment > 0 ? d->adj->step_increment : 1);
  s->setValue (d->adj->value);
  d->syncing = false;
  for (QAbstractButton *b : s->findChildren<QAbstractButton *> (Qt::FindDirectChildrenOnly)) b->update ();   /* limits */
}

static void spin_value_cb (GtkAdjustment *, gpointer w)
{
  spin_sync ((GtkWidget *) w);
  g_signal_emit_by_name (w, "value-changed");
}

static void spin_changed_cb (GtkAdjustment *, gpointer w) { spin_sync ((GtkWidget *) w); }

extern GtkWidget *gtkqt_spin_capture;
extern QString gtkqt_spin_captured;
enum { SPIN_INPUT, SPIN_OUTPUT, SPIN_WRAPPED, SPIN_LAST };
static guint spin_signals[SPIN_LAST];

/* the program's "input" and "output" handlers (or a subclass's class
 * functions) read and write the text, as in GTK: units, names ...
 * GTK 3 and 4 show a "-" and a "+" button side by side after the text,
 * inside the entry's frame, sized by the theme's "spinbutton button". */
class GtkQtSpinBox : public QDoubleSpinBox {
public:
  GtkWidget *gw;
  class StepButton : public QAbstractButton {
  public:
    StepButton (GtkQtSpinBox *spin, int dir) : QAbstractButton (spin), spin (spin), dir (dir)
    {
      setFocusPolicy (Qt::NoFocus);
      setAutoRepeat (true);
      setAttribute (Qt::WA_Hover);
      setCursor (Qt::ArrowCursor);
      connect (this, &QAbstractButton::pressed, this, [this] { step (); });
      connect (this, &QAbstractButton::clicked, this, [this] { if (isDown ()) step (); });   /* repeats */
    }
    bool can_step () const
    {
      return spin->isEnabled () && !spin->isReadOnly ()
          && (spin->stepEnabled () & (dir < 0 ? QAbstractSpinBox::StepDownEnabled : QAbstractSpinBox::StepUpEnabled));
    }
  protected:
    void step () { if (can_step ()) { spin->stepBy (dir); spin->selectAll (); } }
    void paintEvent (QPaintEvent *) override
    {
      QPainter p (this);
      bool on = can_step ();
      QPalette pal = spin->palette ();
      if (on && (isDown () || underMouse ()))
        p.fillRect (rect (), isDown () ? pal.color (QPalette::Mid) : pal.color (QPalette::Button).lighter (115));
      p.setPen (pal.color (QPalette::Mid));
      p.drawLine (0, 2, 0, height () - 3);   /* GTK's separator on the left */
      QColor fg = pal.color (on ? QPalette::Active : QPalette::Disabled, QPalette::Text);
      int len = qMin (qMin (width (), height ()) - 6, 12), t = qMax (2, len / 6);
      QRect c (0, 0, len, t);
      c.moveCenter (QPoint (width () / 2 + 1, height () / 2));
      p.fillRect (c, fg);
      if (dir > 0) {
        QRect v (0, 0, t, len);
        v.moveCenter (c.center ());
        p.fillRect (v, fg);
      }
    }
  private:
    GtkQtSpinBox *spin;
    int dir;
  };
  StepButton *down = nullptr, *up = nullptr;
  ~GtkQtSpinBox () override { if (gw) g_object_remove_weak_pointer (G_OBJECT (gw), (gpointer *) &gw); }
  explicit GtkQtSpinBox (GtkWidget *w) : gw (w)
  {
    g_object_add_weak_pointer (G_OBJECT (gw), (gpointer *) &gw);   /* the Qt box can outlive it */
    if (gtkqt_api >= 3) {
      setButtonSymbols (QAbstractSpinBox::NoButtons);
      down = new StepButton (this, -1);
      up = new StepButton (this, 1);
      connect (this, QOverload<double>::of (&QDoubleSpinBox::valueChanged), this, [this] { down->update (); up->update (); });
    }
  }
  /* each button: the theme's box around a 16 px icon, as GTK */
  int button_width () const
  {
    GtkQtCssBox css_box = gw && gw->priv && !gw->priv->destroyed ? box_cache.get (gw, { "button" }) : GtkQtCssBox ();
    int pad = css_box.set ? css_box.padding[1] + css_box.padding[3] : 16;
    int border = css_box.set ? css_box.border[1] + css_box.border[3] : 1;
    return qMax (css_box.set ? css_box.min_width : -1, 16) + pad + border;
  }
  void place_buttons ()
  {
    if (!down) return;
    int fw = hasFrame () ? qMax (1, style ()->pixelMetric (QStyle::PM_DefaultFrameWidth, nullptr, this)) : 0;
    int bw = button_width (), h = height () - 2 * fw;
    up->setGeometry (width () - fw - bw, fw, bw, h);
    down->setGeometry (width () - fw - 2 * bw, fw, bw, h);
    if (QLineEdit *le = lineEdit ()) {
      QRect g = le->geometry ();
      int right = width () - fw - 2 * bw - 1;
      if (g.right () > right) { g.setRight (right); le->setGeometry (g); }
    }
  }
  /* GTK 3: the wider of the range's ends as "%.*f" (at least 30px), the
   * entry's padding and border (theme, else 8px and 1px a side), then the
   * buttons */
  QSize sizeHint () const override
  {
    QSize h = QDoubleSpinBox::sizeHint ();
    if (!down) return h;
    QFontMetrics fm (lineEdit () ? lineEdit ()->font () : font ());
    int text = 30;
    QVariant wc = property ("_gtkqt_width_chars");
    if (wc.isValid () && wc.toInt () >= 0) {
      /* gtk_entry_set_width_chars: so many of the widest of an average
       * character and a digit */
      int cw = qMax (fm.averageCharWidth (), fm.horizontalAdvance (QLatin1Char ('0')));
      text = wc.toInt () * cw;
    } else
    for (double v : { maximum (), minimum () }) {
      QString s = QString::number (qBound (-1e7, v, 1e7), 'f', decimals ());
      if (s.startsWith ('-') && s.mid (1).count (QRegularExpression ("[1-9]")) == 0) s.remove (0, 1);
      text = qMax (text, fm.horizontalAdvance (s));
    }
    GtkQtCssBox box = gw && gw->priv && !gw->priv->destroyed ? entry_cache.get (gw, {}) : GtkQtCssBox ();
    int pad = box.set ? box.padding[1] + box.padding[3] : 16;
    int border = box.set ? box.border[1] + box.border[3] : 2;
    h.setWidth (text + pad + border + 2 * button_width ());
    return h;
  }
  /* GTK's minimum is the natural width: room for the range's widest value */
  QSize minimumSizeHint () const override
  {
    QSize h = QDoubleSpinBox::minimumSizeHint ();
    h.setWidth (sizeHint ().width ());
    return h;
  }
  bool event (QEvent *e) override
  {
    bool r = QDoubleSpinBox::event (e);
    if (down) switch (e->type ()) {
      case QEvent::Resize: case QEvent::Show: case QEvent::StyleChange: case QEvent::FontChange:
      case QEvent::LayoutRequest: case QEvent::Polish: case QEvent::EnabledChange: case QEvent::ReadOnlyChange:
        place_buttons ();
        if (e->type () == QEvent::EnabledChange || e->type () == QEvent::ReadOnlyChange) { down->update (); up->update (); }
        break;
      default: break;
    }
    return r;
  }
  mutable GtkQtCssBoxCache entry_cache;
  mutable GtkQtCssBoxCache box_cache;
  bool has (int which) const
  {
    if (!gw || !gw->priv || gw->priv->destroyed) return false;
    GtkSpinButtonClass *k = GTK_SPIN_BUTTON_GET_CLASS (gw);
    if (which == SPIN_INPUT ? k->input != nullptr : k->output != nullptr) return true;
    return g_signal_has_handler_pending (gw, spin_signals[which], 0, TRUE);
  }
  QString textFromValue (double v) const override
  {
    if (!gw || !gw->priv || gw->priv->destroyed) return QDoubleSpinBox::textFromValue (v);
    RangeData *d = range_data (gw);
    /* the handlers format the adjustment's value (sizes Qt asks about
     * other values for are measured on numbers) */
    if (d->adj && qFuzzyCompare (1.0 + v, 1.0 + d->adj->value) && has (SPIN_OUTPUT)) {
      GtkWidget *saved = gtkqt_spin_capture;
      QString saved_text = gtkqt_spin_captured;
      gtkqt_spin_capture = gw;
      gtkqt_spin_captured = QString ();
      gboolean handled = FALSE;
      g_signal_emit (gw, spin_signals[SPIN_OUTPUT], 0, &handled);
      QString out = gtkqt_spin_captured;
      gtkqt_spin_capture = saved;
      gtkqt_spin_captured = saved_text;
      if (handled) return out;
    }
    return QDoubleSpinBox::textFromValue (v);
  }
  double valueFromText (const QString &text) const override
  {
    if (has (SPIN_INPUT)) {
      gdouble nv = 0;
      gint r = FALSE;
      g_signal_emit (gw, spin_signals[SPIN_INPUT], 0, &nv, &r);
      if (r == TRUE) return nv;
      if (r == GTK_INPUT_ERROR) return value ();
    }
    return QDoubleSpinBox::valueFromText (text);
  }
  QValidator::State validate (QString &text, int &pos) const override
  {
    /* the text is the program's to read: any text may be typed */
    if (has (SPIN_INPUT) || has (SPIN_OUTPUT)) return QValidator::Acceptable;
    return QDoubleSpinBox::validate (text, pos);
  }
  void fixup (QString &text) const override
  {
    if (has (SPIN_INPUT) || has (SPIN_OUTPUT)) return;
    QDoubleSpinBox::fixup (text);
  }
  void stepBy (int steps) override
  {
    double before = value ();
    QDoubleSpinBox::stepBy (steps);
    if (wrapping () && ((steps > 0 && value () < before) || (steps < 0 && value () > before)))
      g_signal_emit (gw, spin_signals[SPIN_WRAPPED], 0);
  }
};

static QObject *spin_create (GtkWidget *w)
{
  auto *s = new GtkQtSpinBox (w);
  /* with handlers the text means nothing to Qt until it is finished */
  s->setKeyboardTracking (false);
  range_data (w)->digits = 0;
  gtkqt_connect (w, s, QOverload<double>::of (&QDoubleSpinBox::valueChanged), [] (GtkWidget *sw, double v) {
    RangeData *d = range_data (sw);
    if (!d->syncing && d->adj) gtk_adjustment_set_value (d->adj, v);
  });
  gtkqt_connect (w, s->findChild<QLineEdit *> (), &QLineEdit::textChanged, [] (GtkWidget *sw, const QString &) {
    g_signal_emit_by_name (sw, "changed");
  });
  gtkqt_connect (w, s, &QAbstractSpinBox::editingFinished, [] (GtkWidget *sw) { g_signal_emit_by_name (sw, "activate"); });
  return s;
}

G_DEFINE_TYPE (GtkSpinButton, gtk_spin_button, GTK_TYPE_ENTRY)
static void gtk_spin_button_init (GtkSpinButton *) {}
static void gtk_spin_button_class_init (GtkSpinButtonClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), spin_create);
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("value-changed", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkSpinButtonClass, value_changed), nullptr, nullptr,
                nullptr, G_TYPE_NONE, 0);
  spin_signals[SPIN_INPUT] = g_signal_new ("input", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkSpinButtonClass, input), nullptr,
                                           nullptr, nullptr, G_TYPE_INT, 1, G_TYPE_POINTER);
  spin_signals[SPIN_OUTPUT] = g_signal_new ("output", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkSpinButtonClass, output),
                                            g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 0);
  spin_signals[SPIN_WRAPPED] = g_signal_new ("wrapped", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkSpinButtonClass, wrapped),
                                             nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_object ("adjustment", nullptr, nullptr, GTK_TYPE_ADJUSTMENT, RW),
              [] (GObject *o, const GValue *v) { if (auto *a = (GtkAdjustment *) g_value_get_object (v)) gtk_spin_button_set_adjustment (GTK_SPIN_BUTTON (o), a); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_spin_button_get_adjustment (GTK_SPIN_BUTTON (o))); });
  gtkqt_prop (klass, g_param_spec_uint ("digits", nullptr, nullptr, 0, 20, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_spin_button_set_digits (GTK_SPIN_BUTTON (o), g_value_get_uint (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_double ("value", nullptr, nullptr, -G_MAXDOUBLE, G_MAXDOUBLE, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_spin_button_set_value (GTK_SPIN_BUTTON (o), g_value_get_double (v)); },
              [] (GObject *o, GValue *v) { g_value_set_double (v, gtk_spin_button_get_value (GTK_SPIN_BUTTON (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("numeric", nullptr, nullptr, FALSE, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("wrap", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_spin_button_set_wrap (GTK_SPIN_BUTTON (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_double ("climb-rate", nullptr, nullptr, 0, G_MAXDOUBLE, 0, RW), [] (GObject *, const GValue *) {}, nullptr);
}

extern "C" {

GtkWidget *gtk_spin_button_new (GtkAdjustment *adjustment, gdouble, guint digits)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_SPIN_BUTTON, nullptr);
  range_data (w)->digits = digits;
  GTK_SPIN_BUTTON (w)->digits = digits;
  gtk_spin_button_set_adjustment (GTK_SPIN_BUTTON (w), adjustment ? adjustment : gtk_adjustment_new (0, 0, 0, 0, 0, 0));
  return w;
}

GtkWidget *gtk_spin_button_new_with_range (gdouble min, gdouble max, gdouble step)
{
  int digits = 0;
  for (double s = std::fabs (step); s > 0 && s < 1 && digits < 10; s *= 10) digits++;
  return gtk_spin_button_new (gtk_adjustment_new (min, min, max, step, 10 * step, 0), step, digits);
}

void gtk_spin_button_set_adjustment (GtkSpinButton *spin, GtkAdjustment *adjustment)
{
  RangeData *d = range_data (GTK_WIDGET (spin));
  spin->adjustment = adjustment;
  if (d->adj == adjustment) return;
  if (d->adj) {
    g_signal_handler_disconnect (d->adj, d->h_changed);
    g_signal_handler_disconnect (d->adj, d->h_value);
    g_object_unref (d->adj);
  }
  d->adj = adjustment;
  if (!adjustment) return;
  g_object_ref_sink (adjustment);
  d->h_changed = g_signal_connect (adjustment, "changed", G_CALLBACK (spin_changed_cb), spin);
  d->h_value = g_signal_connect (adjustment, "value-changed", G_CALLBACK (spin_value_cb), spin);
  spin_sync (GTK_WIDGET (spin));
}

GtkAdjustment *gtk_spin_button_get_adjustment (GtkSpinButton *spin) { return range_data (GTK_WIDGET (spin))->adj; }

void gtk_spin_button_set_digits (GtkSpinButton *spin, guint digits)
{
  spin->digits = digits;
  range_data (GTK_WIDGET (spin))->digits = digits;
  spin_sync (GTK_WIDGET (spin));
}

void gtk_spin_button_set_increments (GtkSpinButton *spin, gdouble step, gdouble page)
{
  if (GtkAdjustment *a = range_data (GTK_WIDGET (spin))->adj) {
    a->step_increment = step;
    a->page_increment = page;
    gtk_adjustment_changed (a);
  }
}

void gtk_spin_button_set_range (GtkSpinButton *spin, gdouble min, gdouble max)
{
  if (GtkAdjustment *a = range_data (GTK_WIDGET (spin))->adj)
    gtk_adjustment_configure (a, CLAMP (a->value, min, max), min, max, a->step_increment, a->page_increment, a->page_size);
}

gdouble gtk_spin_button_get_value (GtkSpinButton *spin)
{
  /* text typed but not yet committed (no Return or focus change yet) */
  if (auto *sb = gtkqt_inner<QAbstractSpinBox> (GTK_WIDGET (spin))) {
    if (sb->hasAcceptableInput ()) sb->interpretText ();
  } else if (auto *sb2 = qobject_cast<QAbstractSpinBox *> (gtkqt_qw (GTK_WIDGET (spin)))) {
    if (sb2->hasAcceptableInput ()) sb2->interpretText ();
  }
  GtkAdjustment *a = range_data (GTK_WIDGET (spin))->adj;
  return a ? a->value : 0;
}

gint gtk_spin_button_get_value_as_int (GtkSpinButton *spin) { return (gint) std::lround (gtk_spin_button_get_value (spin)); }

void gtk_spin_button_set_value (GtkSpinButton *spin, gdouble value)
{
  if (GtkAdjustment *a = range_data (GTK_WIDGET (spin))->adj) gtk_adjustment_set_value (a, value);
}

void gtk_spin_button_set_numeric (GtkSpinButton *, gboolean) {}
void gtk_spin_button_set_wrap (GtkSpinButton *spin, gboolean wrap) { if (auto *s = gtkqt_q<QDoubleSpinBox> (GTK_WIDGET (spin))) s->setWrapping (wrap); }
void gtk_spin_button_set_update_policy (GtkSpinButton *, GtkSpinButtonUpdatePolicy) {}
void gtk_spin_button_configure (GtkSpinButton *spin, GtkAdjustment *adjustment, gdouble climb_rate, guint digits)
{
  if (adjustment) gtk_spin_button_set_adjustment (spin, adjustment);
  g_object_set_data_full (G_OBJECT (spin), "gtkqt-climb-rate", g_memdup2 (&climb_rate, sizeof climb_rate), g_free);
  gtk_spin_button_set_digits (spin, digits);
}

guint gtk_spin_button_get_digits (GtkSpinButton *spin) { return range_data (GTK_WIDGET (spin))->digits; }

void gtk_spin_button_get_increments (GtkSpinButton *spin, gdouble *step, gdouble *page)
{
  GtkAdjustment *a = range_data (GTK_WIDGET (spin))->adj;
  if (step) *step = a ? a->step_increment : 0;
  if (page) *page = a ? a->page_increment : 0;
}

void gtk_spin_button_get_range (GtkSpinButton *spin, gdouble *min, gdouble *max)
{
  GtkAdjustment *a = range_data (GTK_WIDGET (spin))->adj;
  if (min) *min = a ? a->lower : 0;
  if (max) *max = a ? a->upper : 0;
}

gboolean gtk_spin_button_get_wrap (GtkSpinButton *spin)
{
  auto *sb = gtkqt_inner<QAbstractSpinBox> (GTK_WIDGET (spin));
  return sb && sb->wrapping ();
}

/* GTK's spin: steps and pages wrap around at the ends when wrapping */
void gtk_spin_button_spin (GtkSpinButton *spin, GtkSpinType direction, gdouble increment)
{
  GtkAdjustment *a = range_data (GTK_WIDGET (spin))->adj;
  if (!a) return;
  gdouble v = gtk_spin_button_get_value (spin), nv = v;
  bool wrap = gtk_spin_button_get_wrap (spin);
  auto step = [&] (gdouble inc) {
    nv = v + inc;
    if (wrap) {
      if (inc > 0 && v >= a->upper) nv = a->lower;
      else if (inc < 0 && v <= a->lower) nv = a->upper;
    }
  };
  switch (direction) {
  case GTK_SPIN_STEP_FORWARD: step (increment != 0 ? increment : a->step_increment); break;
  case GTK_SPIN_STEP_BACKWARD: step (-(increment != 0 ? increment : a->step_increment)); break;
  case GTK_SPIN_PAGE_FORWARD: step (increment != 0 ? increment : a->page_increment); break;
  case GTK_SPIN_PAGE_BACKWARD: step (-(increment != 0 ? increment : a->page_increment)); break;
  case GTK_SPIN_HOME: nv = a->lower; break;
  case GTK_SPIN_END: nv = a->upper; break;
  case GTK_SPIN_USER_DEFINED: step (increment); break;
  }
  gtk_adjustment_set_value (a, CLAMP (nv, a->lower, a->upper));
}

void gtk_spin_button_update (GtkSpinButton *spin) { if (auto *s = gtkqt_q<QDoubleSpinBox> (GTK_WIDGET (spin))) s->interpretText (); }

} /* extern "C" */

/* ======================================================================
 * GtkProgressBar / GtkLevelBar
 * ====================================================================== */
class GtkQtProgressBar : public QProgressBar {
public:
  Qt::TextElideMode elide = Qt::ElideNone;
  QString text () const override
  {
    QString t = QProgressBar::text ();
    if (elide == Qt::ElideNone) return t;
    return fontMetrics ().elidedText (t, elide, qMax (0, (orientation () == Qt::Horizontal ? width () : height ()) - 8));
  }
  QSize minimumSizeHint () const override
  {
    QSize s = QProgressBar::minimumSizeHint ();
    if (elide != Qt::ElideNone) s.setWidth (qMin (s.width (), fontMetrics ().horizontalAdvance (QStringLiteral ("...")) + 8));
    return s;
  }
};

static QObject *progress_create (GtkWidget *)
{
  auto *p = new GtkQtProgressBar;
  p->setRange (0, 10000);
  p->setValue (0);
  p->setTextVisible (false);
  return p;
}

/* where the text sits in the bar (GTK 2 text-xalign / text-yalign) */
static void progress_text_align (GtkProgressBar *pb)
{
  auto *p = gtkqt_q<QProgressBar> (GTK_WIDGET (pb));
  if (!p) return;
  Qt::Alignment h = pb->x_align < 0.25 ? Qt::AlignLeft : pb->x_align > 0.75 ? Qt::AlignRight : Qt::AlignHCenter;
  Qt::Alignment v = pb->y_align < 0.25 ? Qt::AlignTop : pb->y_align > 0.75 ? Qt::AlignBottom : Qt::AlignVCenter;
  p->setAlignment (h | v);
}

G_DEFINE_TYPE (GtkProgressBar, gtk_progress_bar, GTK_TYPE_WIDGET)
static void gtk_progress_bar_init (GtkProgressBar *pb) { pb->x_align = pb->y_align = 0.5f; }
static void gtk_progress_bar_class_init (GtkProgressBarClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), progress_create);
  gtkqt_prop (klass, g_param_spec_float ("text-xalign", nullptr, nullptr, 0, 1, 0.5, RW),
              [] (GObject *o, const GValue *v) { GTK_PROGRESS_BAR (o)->x_align = g_value_get_float (v); progress_text_align (GTK_PROGRESS_BAR (o)); },
              [] (GObject *o, GValue *v) { g_value_set_float (v, GTK_PROGRESS_BAR (o)->x_align); });
  gtkqt_prop (klass, g_param_spec_float ("text-yalign", nullptr, nullptr, 0, 1, 0.5, RW),
              [] (GObject *o, const GValue *v) { GTK_PROGRESS_BAR (o)->y_align = g_value_get_float (v); progress_text_align (GTK_PROGRESS_BAR (o)); },
              [] (GObject *o, GValue *v) { g_value_set_float (v, GTK_PROGRESS_BAR (o)->y_align); });
  gtkqt_prop (klass, g_param_spec_double ("fraction", nullptr, nullptr, 0, 1, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR (o), g_value_get_double (v)); },
              [] (GObject *o, GValue *v) { g_value_set_double (v, gtk_progress_bar_get_fraction (GTK_PROGRESS_BAR (o))); });
  gtkqt_prop (klass, g_param_spec_string ("text", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_progress_bar_set_text (GTK_PROGRESS_BAR (o), g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("show-text", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_progress_bar_set_show_text (GTK_PROGRESS_BAR (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("inverted", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_progress_bar_set_inverted (GTK_PROGRESS_BAR (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_double ("pulse-step", nullptr, nullptr, 0, 1, 0.1, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("ellipsize", nullptr, nullptr, pango_ellipsize_mode_get_type (), PANGO_ELLIPSIZE_NONE, RW),
              [] (GObject *o, const GValue *v) { gtk_progress_bar_set_ellipsize (GTK_PROGRESS_BAR (o), (PangoEllipsizeMode) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_progress_bar_get_ellipsize (GTK_PROGRESS_BAR (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("orientation", nullptr, nullptr, gtk_orientation_get_type (), GTK_ORIENTATION_HORIZONTAL, RW),
              [] (GObject *o, const GValue *v) { gtk_orientable_set_orientation ((GtkOrientable *) o, (GtkOrientation) g_value_get_enum (v)); }, nullptr);
}

extern "C" {
GtkWidget *gtk_progress_bar_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_PROGRESS_BAR, nullptr); }

void gtk_progress_bar_set_fraction (GtkProgressBar *pbar, gdouble fraction)
{
  if (auto *p = gtkqt_q<QProgressBar> (GTK_WIDGET (pbar))) {
    if (p->maximum () == 0) p->setRange (0, 10000);
    p->setValue (qRound (CLAMP (fraction, 0.0, 1.0) * 10000));
  }
  g_object_notify (G_OBJECT (pbar), "fraction");
}

gdouble gtk_progress_bar_get_fraction (GtkProgressBar *pbar)
{
  auto *p = gtkqt_q<QProgressBar> (GTK_WIDGET (pbar));
  return p && p->maximum () > 0 ? p->value () / 10000.0 : 0;
}

void gtk_progress_bar_pulse (GtkProgressBar *pbar)
{
  if (auto *p = gtkqt_q<QProgressBar> (GTK_WIDGET (pbar))) p->setRange (0, 0);   /* busy indicator */
}

void gtk_progress_bar_set_pulse_step (GtkProgressBar *, gdouble) {}

void gtk_progress_bar_set_text (GtkProgressBar *pbar, const gchar *text)
{
  auto *p = gtkqt_q<QProgressBar> (GTK_WIDGET (pbar));
  if (!p) return;
  p->setFormat (text ? gtkqt_str (text).replace ('%', QStringLiteral ("%%")) : QStringLiteral ("%p%"));
  if (gtkqt_api < 3 && text) p->setTextVisible (true);
}

void gtk_progress_bar_set_show_text (GtkProgressBar *pbar, gboolean show_text)
{
  if (auto *p = gtkqt_q<QProgressBar> (GTK_WIDGET (pbar))) p->setTextVisible (show_text);
}

/* the text is cut to fit as Pango would: Qt draws it, so the format
 * string is elided to the bar's width when it is laid out */
void gtk_progress_bar_set_ellipsize (GtkProgressBar *pbar, PangoEllipsizeMode mode)
{
  g_object_set_data (G_OBJECT (pbar), "gtkqt-ellipsize", GINT_TO_POINTER (mode));
  if (auto *p = dynamic_cast<GtkQtProgressBar *> (gtkqt_q<QProgressBar> (GTK_WIDGET (pbar)))) {
    p->elide = mode == PANGO_ELLIPSIZE_START ? Qt::ElideLeft : mode == PANGO_ELLIPSIZE_MIDDLE ? Qt::ElideMiddle
               : mode == PANGO_ELLIPSIZE_END ? Qt::ElideRight : Qt::ElideNone;
    p->updateGeometry ();
    p->update ();
  }
}
PangoEllipsizeMode gtk_progress_bar_get_ellipsize (GtkProgressBar *pbar)
{
  return (PangoEllipsizeMode) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (pbar), "gtkqt-ellipsize"));
}

void gtk_progress_bar_set_inverted (GtkProgressBar *pbar, gboolean inverted)
{
  if (auto *p = gtkqt_q<QProgressBar> (GTK_WIDGET (pbar))) p->setInvertedAppearance (inverted);
}

void gtk_progress_bar_set_orientation (GtkProgressBar *pbar, GtkProgressBarOrientation orientation)
{
  if (auto *p = gtkqt_q<QProgressBar> (GTK_WIDGET (pbar))) {
    p->setOrientation (orientation >= GTK_PROGRESS_BOTTOM_TO_TOP ? Qt::Vertical : Qt::Horizontal);
    p->setInvertedAppearance (orientation == GTK_PROGRESS_RIGHT_TO_LEFT || orientation == GTK_PROGRESS_TOP_TO_BOTTOM);
  }
}
}

struct LevelData { double min = 0, max = 1, value = 0; };

static QObject *level_create (GtkWidget *)
{
  auto *p = new QProgressBar;
  p->setRange (0, 1000);
  p->setTextVisible (false);
  return p;
}

G_DEFINE_TYPE (GtkLevelBar, gtk_level_bar, GTK_TYPE_WIDGET)
static void gtk_level_bar_init (GtkLevelBar *) {}
static void gtk_level_bar_class_init (GtkLevelBarClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), level_create);
  gtkqt_prop (klass, g_param_spec_double ("value", nullptr, nullptr, 0, G_MAXDOUBLE, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_level_bar_set_value (GTK_LEVEL_BAR (o), g_value_get_double (v)); },
              [] (GObject *o, GValue *v) { g_value_set_double (v, gtk_level_bar_get_value (GTK_LEVEL_BAR (o))); });
}

static LevelData *level_data (GtkLevelBar *b)
{
  auto *d = static_cast<LevelData *> (g_object_get_data (G_OBJECT (b), "gtkqt-level"));
  if (!d) {
    d = new LevelData;
    g_object_set_data_full (G_OBJECT (b), "gtkqt-level", d, [] (gpointer p) { delete static_cast<LevelData *> (p); });
  }
  return d;
}

extern "C" {
GtkWidget *gtk_level_bar_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_LEVEL_BAR, nullptr); }

GtkWidget *gtk_level_bar_new_for_interval (gdouble min_value, gdouble max_value)
{
  GtkWidget *w = gtk_level_bar_new ();
  LevelData *d = level_data (GTK_LEVEL_BAR (w));
  d->min = min_value;
  d->max = max_value;
  return w;
}

void gtk_level_bar_set_value (GtkLevelBar *self, gdouble value)
{
  LevelData *d = level_data (self);
  d->value = value;
  if (auto *p = gtkqt_q<QProgressBar> (GTK_WIDGET (self)))
    p->setValue (d->max > d->min ? qRound ((value - d->min) / (d->max - d->min) * 1000) : 0);
}

gdouble gtk_level_bar_get_value (GtkLevelBar *self) { return level_data (self)->value; }
}
