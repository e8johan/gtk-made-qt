/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GtkDrawingArea (cairo drawing into a QImage), GTK 4 event controllers,
 * and the GDK helpers: events, key values, colours, pixbufs, screens.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <QtWidgets>
#include <QScreen>
#include <QRegularExpression>

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

GdkWindow *gtkqt_gdk_window (GtkWidget *w)
{
  if (!w->window) w->window = gtkqt_drawable_new (GTKQT_DRAWABLE_WINDOW, w);
  return w->window;
}

/* ======================================================================
 * GtkDrawingArea
 * ====================================================================== */
struct DrawData { GtkDrawingAreaDrawFunc func = nullptr; gpointer data = nullptr; GDestroyNotify destroy = nullptr; int cw = 0, ch = 0; };

static DrawData *draw_data (GtkWidget *w)
{
  auto *d = static_cast<DrawData *> (g_object_get_data (G_OBJECT (w), "gtkqt-draw"));
  if (!d) {
    d = new DrawData;
    g_object_set_data_full (G_OBJECT (w), "gtkqt-draw", d, [] (gpointer p) {
      auto *dd = static_cast<DrawData *> (p);
      if (dd->destroy) dd->destroy (dd->data);
      delete dd;
    });
  }
  return d;
}

/* A widget the program draws on: GtkDrawingArea, and program-defined
 * widget classes (GTK 1/2 custom widgets). Like an X window with backing
 * store it keeps its pixels: a real exposure clears the area to the window
 * background (colour or background pixmap) and emits expose-event / draw;
 * drawing at any other time lands in the backing image and is shown
 * straight after. */
class GtkQtDrawingWidget : public QWidget {
public:
  QImage backing;
  cairo_surface_t *surface = nullptr;
  bool blit_only = false, flush_pending = false, painting = false;

  GtkQtDrawingWidget () { setProperty ("_gtkqt_draws", true); }   /* emits "draw" itself */
  ~GtkQtDrawingWidget () override { if (surface) cairo_surface_destroy (surface); }

  /* does the program draw on this widget? (otherwise a window with children
   * paints like any other QWidget) */
  bool program_draws (GtkWidget *w) const
  {
    if (GTK_IS_DRAWING_AREA (w) || !GTK_IS_WINDOW (w)) return true;
    if (g_object_get_data (G_OBJECT (w), "gtkqt-app-paintable")) return true;
    static guint expose_id = g_signal_lookup ("expose-event", GTK_TYPE_WIDGET);
    static guint draw_id = g_signal_lookup ("draw", GTK_TYPE_WIDGET);
    return g_signal_has_handler_pending (w, expose_id, 0, FALSE) || g_signal_has_handler_pending (w, draw_id, 0, FALSE);
  }

  QSize sizeHint () const override
  {
    if (layout ()) return QWidget::sizeHint ();
    GtkWidget *w = gtkqt_from_qobject (const_cast<GtkQtDrawingWidget *> (this));
    if (!w || !w->priv || w->priv->destroyed) return QSize (0, 0);
    if (GTK_IS_DRAWING_AREA (w)) {
      DrawData *d = static_cast<DrawData *> (g_object_get_data (G_OBJECT (w), "gtkqt-draw"));
      if (d && (d->cw > 0 || d->ch > 0)) return QSize (qMax (d->cw, 1), qMax (d->ch, 1));
    }
    QSize ch, cm;
    if (gtkqt_class_size (w, QSize (0, 0), QSize (0, 0), &ch, &cm)) return ch;
    if (auto fn = GTK_WIDGET_GET_CLASS (w)->size_request) {
      GtkRequisition r = { 0, 0 };
      fn (w, &r);
      w->requisition = r;
      return QSize (r.width, r.height);
    }
    return QSize (0, 0);
  }
  QSize minimumSizeHint () const override
  {
    if (layout ()) return QWidget::minimumSizeHint ();
    GtkWidget *w = gtkqt_from_qobject (const_cast<GtkQtDrawingWidget *> (this));
    QSize ch, cm;
    if (w && w->priv && !w->priv->destroyed && gtkqt_class_size (w, QSize (0, 0), QSize (0, 0), &ch, &cm)) return cm;
    return w && !GTK_IS_DRAWING_AREA (w) ? sizeHint () : QSize (0, 0);
  }

  void ensure_backing ()
  {
    qreal dpr = devicePixelRatioF ();
    QSize want = size () * dpr;
    if (want.isEmpty ()) want = QSize (1, 1);
    if (backing.size () == want && surface) return;
    QImage n (want, QImage::Format_ARGB32_Premultiplied);
    n.setDevicePixelRatio (dpr);
    n.fill (background ());
    if (!backing.isNull ()) { QPainter p (&n); p.drawImage (0, 0, backing); }
    backing = n;
    if (surface) cairo_surface_destroy (surface);
    surface = cairo_image_surface_create_for_data (backing.bits (), CAIRO_FORMAT_ARGB32, backing.width (), backing.height (),
                                                   backing.bytesPerLine ());
    cairo_surface_set_device_scale (surface, dpr, dpr);
    apply_window_offset ();
  }

  QColor background () const
  {
    GtkWidget *w = gtkqt_from_qobject (const_cast<GtkQtDrawingWidget *> (this));
    GdkWindow *win = w ? w->window : nullptr;
    if (win && win->has_background)
      return QColor (win->background.red >> 8, win->background.green >> 8, win->background.blue >> 8);
    return palette ().color (QPalette::Window);
  }

  /* GTK 2: a widget without a window of its own draws on its parent's,
   * in that window's coordinates (where its allocation is): the backing
   * surface and the window are offset by the allocation */
  QPoint window_offset () const
  {
    GtkWidget *w = gtkqt_from_qobject (const_cast<GtkQtDrawingWidget *> (this));
    if (!w || gtkqt_api > 2 || gtk_widget_get_has_window (w) || GTK_IS_WINDOW (w)) return QPoint ();
    return QPoint (w->allocation.x, w->allocation.y);
  }
  void apply_window_offset ()
  {
    QPoint o = window_offset ();
    /* (events stay in the widget's coordinates: a GTK 2 widget that gets
     * events has an input window of its own) */
    if (surface) cairo_surface_set_device_offset (surface, -o.x () * devicePixelRatioF (), -o.y () * devicePixelRatioF ());
  }

  /* drawing outside an expose handler: show it once the program is done */
  cairo_surface_t *surface_for_drawing ()
  {
    ensure_backing ();
    apply_window_offset ();
    if (!painting && !flush_pending) {
      flush_pending = true;
      QPointer<GtkQtDrawingWidget> self (this);
      QTimer::singleShot (0, this, [self] {
        if (!self) return;
        self->flush_pending = false;
        self->blit_only = true;
        self->repaint ();
        self->blit_only = false;
      });
    }
    return surface;
  }

protected:
  void paintEvent (QPaintEvent *e) override
  {
    GtkWidget *w = gtkqt_from_qobject (this);
    if (!w || w->priv->destroyed) return;
    if (!program_draws (w) && backing.isNull ()) {
      QPainter p (this);
      p.fillRect (e->rect (), palette ().color (QPalette::Window));
      return;
    }
    ensure_backing ();
    if (!blit_only) {
      /* clear the exposed area to the window background, as X does */
      {
        QPainter bp (&backing);
        GdkWindow *win = w->window;
        if (win && win->back_pixmap && win->back_pixmap->surface) {
          bp.setClipRegion (e->region ());
          bp.setCompositionMode (QPainter::CompositionMode_Source);
          bp.drawTiledPixmap (rect (), QPixmap::fromImage (gtkqt_surface_image (win->back_pixmap->surface)));
        } else {
          bp.setCompositionMode (QPainter::CompositionMode_Source);
          for (const QRect &r : e->region ()) bp.fillRect (r, background ());
        }
      }
      cairo_surface_mark_dirty (surface);
      cairo_surface_set_device_offset (surface, 0, 0);   /* "draw" and draw functions: the widget's coordinates */
      w->priv->paint_surface = surface;
      painting = true;
      {
        GtkQtEmitGuard guard;
        g_object_ref (w);
        if (GTK_IS_DRAWING_AREA (w)) {
          DrawData *d = draw_data (w);
          if (d->func) {
            cairo_t *cr = cairo_create (surface);
                        d->func (GTK_DRAWING_AREA (w), cr, width (), height (), d->data);
            cairo_destroy (cr);
          }
        }
        if (!w->priv->destroyed) {
          cairo_t *cr = cairo_create (surface);
          for (const QRect &r : e->region ()) cairo_rectangle (cr, r.x (), r.y (), r.width (), r.height ());
          cairo_clip (cr);
          gboolean handled = FALSE;
          g_signal_emit_by_name (w, "draw", cr, &handled);
          cairo_destroy (cr);
        }
        if (!w->priv->destroyed) {
          /* expose-event in the event window's coordinates */
          apply_window_offset ();
          QPoint o = window_offset ();
          QRect area = e->rect ().translated (o);
          GdkEvent ev = {};
          ev.expose.type = GDK_EXPOSE;
          ev.expose.window = w->window;
          ev.expose.area = { area.x (), area.y (), area.width (), area.height () };
          GdkRegion *region = gtkqt_region_new (e->region ().translated (o));
          ev.expose.region = region;
          gtkqt_emit_event (w, &ev, "expose-event");
          gdk_region_destroy (region);
        }
        g_object_unref (w);
      }
      painting = false;
      if (w->priv) w->priv->paint_surface = nullptr;
    }
    cairo_surface_flush (surface);
    QPainter p (this);
    p.drawImage (0, 0, backing);
   
  }
  void resizeEvent (QResizeEvent *e) override
  {
    QWidget::resizeEvent (e);
    ensure_backing ();
    if (GtkWidget *w = gtkqt_from_qobject (this); w && GTK_IS_DRAWING_AREA (w)) {
      GtkQtEmitGuard guard;
      g_signal_emit_by_name (w, "resize", width (), height ());
    }
  }
};

QObject *gtkqt_canvas_create (GtkWidget *)
{
  auto *d = new GtkQtDrawingWidget;
  d->setAttribute (Qt::WA_OpaquePaintEvent);
  return d;
}

/* its allocation moved (GTK 2 no-window widgets draw and get events in
 * their parent window's coordinates) */
void gtkqt_canvas_sync_origin (GtkWidget *w)
{
  if (auto *c = dynamic_cast<GtkQtDrawingWidget *> (gtkqt_qw (w))) c->apply_window_offset ();
}

cairo_surface_t *gtkqt_canvas_surface (GtkWidget *w)
{
  auto *c = dynamic_cast<GtkQtDrawingWidget *> (gtkqt_qw (w));
  return c ? c->surface_for_drawing () : nullptr;
}

static QObject *drawing_create (GtkWidget *)
{
  auto *d = new GtkQtDrawingWidget;
  d->setAttribute (Qt::WA_OpaquePaintEvent);
  d->setSizePolicy (QSizePolicy::Expanding, QSizePolicy::Expanding);
  return d;
}

G_DEFINE_TYPE (GtkDrawingArea, gtk_drawing_area, GTK_TYPE_WIDGET)
static void gtk_drawing_area_init (GtkDrawingArea *) {}
static void gtk_drawing_area_class_init (GtkDrawingAreaClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), drawing_create);
  g_signal_new ("resize", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 2, G_TYPE_INT, G_TYPE_INT);
  gtkqt_prop (klass, g_param_spec_int ("content-width", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_drawing_area_set_content_width (GTK_DRAWING_AREA (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("content-height", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_drawing_area_set_content_height (GTK_DRAWING_AREA (o), g_value_get_int (v)); }, nullptr);
}

extern "C" {
GtkWidget *gtk_drawing_area_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_DRAWING_AREA, nullptr); }
void gtk_drawing_area_size (GtkDrawingArea *darea, gint width, gint height) { gtk_widget_set_size_request (GTK_WIDGET (darea), width, height); }

void gtk_drawing_area_set_draw_func (GtkDrawingArea *self, GtkDrawingAreaDrawFunc draw_func, gpointer user_data, GDestroyNotify destroy)
{
  DrawData *d = draw_data (GTK_WIDGET (self));
  if (d->destroy) d->destroy (d->data);
  d->func = draw_func;
  d->data = user_data;
  d->destroy = destroy;
  gtk_widget_queue_draw (GTK_WIDGET (self));
}

void gtk_drawing_area_set_content_width (GtkDrawingArea *self, int width)
{
  draw_data (GTK_WIDGET (self))->cw = width;
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (self))) qw->updateGeometry ();
}

void gtk_drawing_area_set_content_height (GtkDrawingArea *self, int height)
{
  draw_data (GTK_WIDGET (self))->ch = height;
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (self))) qw->updateGeometry ();
}
}

/* ======================================================================
 * GTK 4 event controllers
 * ====================================================================== */
enum CtrlKind { K_CLICK, K_DRAG, K_KEY, K_MOTION, K_SCROLL, K_FOCUS, K_ZOOM, K_ROTATE, K_LONG_PRESS, K_PAD, K_CUSTOM };
struct CtrlData { GtkWidget *widget = nullptr; CtrlKind kind; guint button = 1; guint current_button = 0;
                  bool dragging = false; QPointF start, offset; int scroll_flags = 0;
                  int phase = 2;                 /* GtkPropagationPhase: BUBBLE */
                  bool gtk3_owned = false;       /* GTK 3: the program holds the reference */
                  double scale = 1, angle = 0;   /* zoom / rotate since the gesture began */
                  bool active = false;
                  QTimer *long_press = nullptr;
                  GdkEvent *last_event = nullptr;
                  GtkQtControllerHooks hooks = {};   /* K_CUSTOM: controllers made elsewhere */
                  ~CtrlData () { delete long_press; if (last_event) gdk_event_free (last_event); } };

static CtrlData *ctrl (gpointer c) { return static_cast<CtrlData *> (((GtkEventController *) c)->priv); }

G_DEFINE_TYPE (GtkEventController, gtk_event_controller, G_TYPE_OBJECT)
static void gtk_event_controller_init (GtkEventController *c) { c->priv = new CtrlData; }
static void gtk3_widget_gone (gpointer cp, GObject *) { ctrl (cp)->widget = nullptr; }
static void ctrl_finalize (GObject *o)
{
  CtrlData *d = ctrl (o);
  if (d->gtk3_owned && d->widget) {
    /* the program dropped its gesture: the widget forgets it */
    g_object_weak_unref (G_OBJECT (d->widget), gtk3_widget_gone, o);
    if (d->widget->priv) d->widget->priv->controllers = g_list_remove (d->widget->priv->controllers, o);
  }
  delete ctrl (o);
  G_OBJECT_CLASS (gtk_event_controller_parent_class)->finalize (o);
}
static void gtk_event_controller_class_init (GtkEventControllerClass *klass) { G_OBJECT_CLASS (klass)->finalize = ctrl_finalize; }

static GType ctrl_subtype (const char *name, void (*class_init) (gpointer, gpointer))
{
  return g_type_register_static_simple (GTK_TYPE_EVENT_CONTROLLER, g_intern_static_string (name), sizeof (GtkEventControllerClass),
                                        (GClassInitFunc) class_init, sizeof (GtkEventController), nullptr, (GTypeFlags) 0);
}

#define SIG(name, ret, ...) g_signal_new (name, G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, \
  ret == G_TYPE_BOOLEAN ? g_signal_accumulator_true_handled : nullptr, nullptr, nullptr, ret, __VA_ARGS__)

static GType click_type ()
{
  static GType t = ctrl_subtype ("GtkGestureClick", [] (gpointer klass, gpointer) {
    SIG ("pressed", G_TYPE_NONE, 3, G_TYPE_INT, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    SIG ("released", G_TYPE_NONE, 3, G_TYPE_INT, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    SIG ("stopped", G_TYPE_NONE, 0);
  });
  return t;
}
static GType drag_type ()
{
  static GType t = ctrl_subtype ("GtkGestureDrag", [] (gpointer klass, gpointer) {
    SIG ("drag-begin", G_TYPE_NONE, 2, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    SIG ("drag-update", G_TYPE_NONE, 2, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    SIG ("drag-end", G_TYPE_NONE, 2, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
  });
  return t;
}
static GType key_type ()
{
  static GType t = ctrl_subtype ("GtkEventControllerKey", [] (gpointer klass, gpointer) {
    SIG ("key-pressed", G_TYPE_BOOLEAN, 3, G_TYPE_UINT, G_TYPE_UINT, G_TYPE_UINT);
    SIG ("key-released", G_TYPE_NONE, 3, G_TYPE_UINT, G_TYPE_UINT, G_TYPE_UINT);
    SIG ("modifiers", G_TYPE_BOOLEAN, 1, G_TYPE_UINT);
  });
  return t;
}
static GType motion_type ()
{
  static GType t = ctrl_subtype ("GtkEventControllerMotion", [] (gpointer klass, gpointer) {
    SIG ("motion", G_TYPE_NONE, 2, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    SIG ("enter", G_TYPE_NONE, 2, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    SIG ("leave", G_TYPE_NONE, 0);
  });
  return t;
}
static GType scroll_type ()
{
  static GType t = ctrl_subtype ("GtkEventControllerScroll", [] (gpointer klass, gpointer) {
    SIG ("scroll", G_TYPE_BOOLEAN, 2, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
  });
  return t;
}
static GType focus_type ()
{
  static GType t = ctrl_subtype ("GtkEventControllerFocus", [] (gpointer klass, gpointer) {
    SIG ("enter", G_TYPE_NONE, 0);
    SIG ("leave", G_TYPE_NONE, 0);
  });
  return t;
}

static GType zoom_type ()
{
  static GType t = ctrl_subtype ("GtkGestureZoom", [] (gpointer klass, gpointer) {
    SIG ("scale-changed", G_TYPE_NONE, 1, G_TYPE_DOUBLE);
    SIG ("begin", G_TYPE_NONE, 1, G_TYPE_POINTER);
    SIG ("update", G_TYPE_NONE, 1, G_TYPE_POINTER);
    SIG ("end", G_TYPE_NONE, 1, G_TYPE_POINTER);
    SIG ("cancel", G_TYPE_NONE, 1, G_TYPE_POINTER);
  });
  return t;
}
static GType rotate_type ()
{
  static GType t = ctrl_subtype ("GtkGestureRotate", [] (gpointer klass, gpointer) {
    SIG ("angle-changed", G_TYPE_NONE, 2, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    SIG ("begin", G_TYPE_NONE, 1, G_TYPE_POINTER);
    SIG ("update", G_TYPE_NONE, 1, G_TYPE_POINTER);
    SIG ("end", G_TYPE_NONE, 1, G_TYPE_POINTER);
    SIG ("cancel", G_TYPE_NONE, 1, G_TYPE_POINTER);
  });
  return t;
}
static GType long_press_type ()
{
  static GType t = ctrl_subtype ("GtkGestureLongPress", [] (gpointer klass, gpointer) {
    SIG ("pressed", G_TYPE_NONE, 2, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    SIG ("cancelled", G_TYPE_NONE, 0);
    gtkqt_prop (klass, g_param_spec_double ("delay-factor", nullptr, nullptr, 0.5, 2.0, 1.0, G_PARAM_READWRITE),
                [] (GObject *o, const GValue *v) {
                  double f = g_value_get_double (v);
                  g_object_set_data_full (o, "gtkqt-delay", g_memdup2 (&f, sizeof f), g_free);
                },
                [] (GObject *o, GValue *v) { auto *f = (double *) g_object_get_data (o, "gtkqt-delay"); g_value_set_double (v, f ? *f : 1.0); });
  });
  return t;
}
static GType pad_type ()
{
  static GType t = ctrl_subtype ("GtkPadController", [] (gpointer, gpointer) {});
  return t;
}

/* the controllers' GTypes under GTK's function names (language bindings
 * look them up by these) */
extern "C" {
GType gtk_gesture_click_get_type (void) { return click_type (); }
GType gtk_gesture_drag_get_type (void) { return drag_type (); }
GType gtk_event_controller_key_get_type (void) { return key_type (); }
GType gtk_event_controller_motion_get_type (void) { return motion_type (); }
GType gtk_event_controller_scroll_get_type (void) { return scroll_type (); }
GType gtk_event_controller_focus_get_type (void) { return focus_type (); }
GType gtk_gesture_zoom_get_type (void) { return zoom_type (); }
GType gtk_gesture_rotate_get_type (void) { return rotate_type (); }
GType gtk_gesture_long_press_get_type (void) { return long_press_type (); }
GType gtk_pad_controller_get_type (void) { return pad_type (); }
}

GType gtkqt_controller_subtype (GType parent, const char *name, GClassInitFunc class_init)
{
  return g_type_register_static_simple (parent ? parent : GTK_TYPE_EVENT_CONTROLLER, g_intern_static_string (name),
                                        sizeof (GtkEventControllerClass), class_init, sizeof (GtkEventController), nullptr,
                                        (GTypeFlags) 0);
}
GtkEventController *gtkqt_controller_new_custom (GType t, const GtkQtControllerHooks *hooks)
{
  auto *c = (GtkEventController *) g_object_new (t, nullptr);
  ctrl (c)->kind = K_CUSTOM;
  ctrl (c)->hooks = *hooks;
  return c;
}
guint gtkqt_controller_button (GtkEventController *c) { return ctrl (c)->button; }
void gtkqt_controller_set_current_button (GtkEventController *c, guint b) { ctrl (c)->current_button = b; }

static GtkEventController *ctrl_new (GType t, CtrlKind kind)
{
  auto *c = (GtkEventController *) g_object_new (t, nullptr);
  ctrl (c)->kind = kind;
  return c;
}

void gtkqt_controllers_release (GtkWidget *widget)
{
  GList *l = widget->priv->controllers;
  widget->priv->controllers = nullptr;
  for (GList *i = l; i; i = i->next) {
    CtrlData *d = ctrl (i->data);
    d->widget = nullptr;
    if (!d->gtk3_owned) g_object_unref (i->data);   /* GTK 3 gestures are the program's */
  }
  g_list_free (l);
}

void gtkqt_controllers_dispatch (GtkWidget *widget, QEvent *e, bool *consumed)
{
  GList *copy = g_list_copy_deep (widget->priv->controllers, (GCopyFunc) g_object_ref, nullptr);
  for (GList *l = copy; l && !widget->priv->destroyed; l = l->next) {
    auto *c = (GtkEventController *) l->data;
    CtrlData *d = ctrl (c);
    if (d->phase == 0) continue;   /* GTK_PHASE_NONE: fed by the program only */
    if (d->kind == K_CUSTOM) {
      if (d->hooks.event && d->hooks.event (c, widget, e)) *consumed = true;
      continue;
    }
    if (gtkqt_current_event) {
      if (d->last_event) gdk_event_free (d->last_event);
      d->last_event = gdk_event_copy (gtkqt_current_event);
    }
    if (d->kind == K_ZOOM || d->kind == K_ROTATE) {
      if (e->type () != QEvent::NativeGesture) continue;
      auto *ne = static_cast<QNativeGestureEvent *> (e);
      switch (ne->gestureType ()) {
      case Qt::BeginNativeGesture:
        d->active = true; d->scale = 1; d->angle = 0;
        g_signal_emit_by_name (c, "begin", nullptr);
        break;
      case Qt::ZoomNativeGesture:
        if (d->kind == K_ZOOM) {
          if (!d->active) { d->active = true; d->scale = 1; g_signal_emit_by_name (c, "begin", nullptr); }
          d->scale *= 1.0 + ne->value ();
          g_signal_emit_by_name (c, "update", nullptr);
          g_signal_emit_by_name (c, "scale-changed", d->scale);
          *consumed = true;
        }
        break;
      case Qt::RotateNativeGesture:
        if (d->kind == K_ROTATE) {
          if (!d->active) { d->active = true; d->angle = 0; g_signal_emit_by_name (c, "begin", nullptr); }
          double delta = -ne->value () * G_PI / 180.0;   /* Qt: degrees, clockwise positive */
          d->angle += delta;
          g_signal_emit_by_name (c, "update", nullptr);
          g_signal_emit_by_name (c, "angle-changed", d->angle, delta);
          *consumed = true;
        }
        break;
      case Qt::EndNativeGesture:
        if (d->active) { d->active = false; g_signal_emit_by_name (c, "end", nullptr); }
        break;
      default: break;
      }
      continue;
    }
    if (d->kind == K_LONG_PRESS) {
      QWidget *qw = gtkqt_qw (widget);
      if (e->type () == QEvent::MouseButtonPress) {
        auto *me = static_cast<QMouseEvent *> (e);
        guint b = me->button () == Qt::RightButton ? 3 : me->button () == Qt::MiddleButton ? 2 : 1;
        if (d->button && d->button != b) continue;
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
        d->start = me->position ();
#else
        d->start = me->localPos ();
#endif
        d->current_button = b;
        if (!d->long_press) {
          d->long_press = new QTimer;
          d->long_press->setSingleShot (true);
          QObject::connect (d->long_press, &QTimer::timeout, [c] {
            CtrlData *cd = ctrl (c);
            cd->active = true;
            g_signal_emit_by_name (c, "pressed", cd->start.x (), cd->start.y ());
          });
        }
        double factor = 1.0;
        g_object_get (c, "delay-factor", &factor, nullptr);
        d->active = false;
        d->long_press->start ((int) (500 * factor));
      } else if (e->type () == QEvent::MouseMove && d->long_press && d->long_press->isActive ()) {
        auto *me = static_cast<QMouseEvent *> (e);
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
        QPointF p = me->position ();
#else
        QPointF p = me->localPos ();
#endif
        if ((p - d->start).manhattanLength () > QApplication::startDragDistance ()) {
          d->long_press->stop ();
          g_signal_emit_by_name (c, "cancelled");
        }
      } else if (e->type () == QEvent::MouseButtonRelease && d->long_press && d->long_press->isActive ()) {
        d->long_press->stop ();
        g_signal_emit_by_name (c, "cancelled");
      } else if (e->type () == QEvent::MouseButtonRelease && d->active) {
        d->active = false;
        *consumed = true;   /* the press became a long press: no click */
      }
      (void) qw;
      continue;
    }
    switch (e->type ()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseMove: {
      auto *me = static_cast<QMouseEvent *> (e);
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
      QPointF p = me->position ();
#else
      QPointF p = me->localPos ();
#endif
      guint b = me->button () == Qt::RightButton ? 3 : me->button () == Qt::MiddleButton ? 2 : 1;
      if (d->kind == K_CLICK && e->type () != QEvent::MouseMove && (d->button == 0 || d->button == b)) {
        d->current_button = b;
        int n = e->type () == QEvent::MouseButtonDblClick ? 2 : 1;
        g_signal_emit_by_name (c, e->type () == QEvent::MouseButtonRelease ? "released" : "pressed", n, p.x (), p.y ());
      } else if (d->kind == K_DRAG) {
        if (e->type () == QEvent::MouseButtonPress && (d->button == 0 || d->button == b)) {
          d->dragging = true; d->start = p; d->offset = QPointF ();
          d->current_button = b;
          g_signal_emit_by_name (c, "drag-begin", p.x (), p.y ());
        } else if (e->type () == QEvent::MouseMove && d->dragging) {
          d->offset = p - d->start;
          g_signal_emit_by_name (c, "drag-update", d->offset.x (), d->offset.y ());
        } else if (e->type () == QEvent::MouseButtonRelease && d->dragging) {
          d->dragging = false;
          d->offset = p - d->start;
          g_signal_emit_by_name (c, "drag-end", d->offset.x (), d->offset.y ());
        }
      } else if (d->kind == K_MOTION && e->type () == QEvent::MouseMove) {
        g_signal_emit_by_name (c, "motion", p.x (), p.y ());
      }
      break;
    }
    case QEvent::Enter:
      if (d->kind == K_MOTION) {
        QPoint p = gtkqt_qw (widget)->mapFromGlobal (QCursor::pos ());
        g_signal_emit_by_name (c, "enter", (double) p.x (), (double) p.y ());
      }
      break;
    case QEvent::Leave:
      if (d->kind == K_MOTION) g_signal_emit_by_name (c, "leave");
      break;
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
      if (d->kind == K_KEY) {
        auto *ke = static_cast<QKeyEvent *> (e);
        guint keyval = gtkqt_qt_key_to_keyval (ke->key (), ke->text (), ke->modifiers ());
        guint state = gtkqt_qt_mods_to_gdk (ke->modifiers (), Qt::NoButton);
        if (e->type () == QEvent::KeyPress) {
          gboolean handled = FALSE;
          g_signal_emit_by_name (c, "key-pressed", keyval, (guint) ke->nativeScanCode (), state, &handled);
          if (handled) *consumed = true;
        } else {
          g_signal_emit_by_name (c, "key-released", keyval, (guint) ke->nativeScanCode (), state);
        }
      }
      break;
    case QEvent::Wheel:
      if (d->kind == K_SCROLL) {
        QPoint delta = static_cast<QWheelEvent *> (e)->angleDelta ();
        gboolean handled = FALSE;
        g_signal_emit_by_name (c, "scroll", -delta.x () / 120.0, -delta.y () / 120.0, &handled);
        if (handled) *consumed = true;
      }
      break;
    case QEvent::FocusIn:
    case QEvent::FocusOut:
      if (d->kind == K_FOCUS) g_signal_emit_by_name (c, e->type () == QEvent::FocusIn ? "enter" : "leave");
      break;
    default:
      break;
    }
  }
  g_list_free_full (copy, g_object_unref);
}

extern "C" {

GtkGesture *gtk_gesture_click_new (void) { return ctrl_new (click_type (), K_CLICK); }
GtkGesture *gtk_gesture_drag_new (void) { return ctrl_new (drag_type (), K_DRAG); }
GtkEventController *gtk_event_controller_key_new (void) { return ctrl_new (key_type (), K_KEY); }
GtkEventController *gtk_event_controller_motion_new (void) { return ctrl_new (motion_type (), K_MOTION); }
GtkEventController *gtk_event_controller_focus_new (void) { return ctrl_new (focus_type (), K_FOCUS); }

GtkEventController *gtk_event_controller_scroll_new (GtkEventControllerScrollFlags flags)
{
  GtkEventController *c = ctrl_new (scroll_type (), K_SCROLL);
  ctrl (c)->scroll_flags = flags;
  return c;
}

GtkWidget *gtk_event_controller_get_widget (GtkEventController *controller) { return ctrl (controller)->widget; }
void gtk_gesture_single_set_button (GtkGestureSingle *gesture, guint button) { ctrl (gesture)->button = button; }
guint gtk_gesture_single_get_current_button (GtkGestureSingle *gesture) { return ctrl (gesture)->current_button; }

gboolean gtk_gesture_drag_get_start_point (GtkGestureDrag *gesture, double *x, double *y)
{
  CtrlData *d = ctrl (gesture);
  if (x) *x = d->start.x ();
  if (y) *y = d->start.y ();
  return d->dragging;
}

gboolean gtk_gesture_drag_get_offset (GtkGestureDrag *gesture, double *x, double *y)
{
  CtrlData *d = ctrl (gesture);
  if (x) *x = d->offset.x ();
  if (y) *y = d->offset.y ();
  return d->dragging;
}

/* ---- GTK 3: gestures made for a widget; the program keeps the reference ---- */
static void gtk3_attach (GtkEventController *c, GtkWidget *widget)
{
  CtrlData *d = ctrl (c);
  d->gtk3_owned = true;
  d->widget = widget;
  if (!widget) return;
  widget->priv->controllers = g_list_append (widget->priv->controllers, c);
  g_object_weak_ref (G_OBJECT (widget), gtk3_widget_gone, c);
  if (QWidget *qw = gtkqt_qw (widget)) {
    if (d->kind == K_MOTION || d->kind == K_DRAG) qw->setMouseTracking (true);
    if (d->kind == K_ZOOM || d->kind == K_ROTATE) qw->grabGesture (Qt::PinchGesture);
  }
}

GtkGesture *gtkqt_gesture3_drag_new (GtkWidget *w) { GtkEventController *c = ctrl_new (drag_type (), K_DRAG); gtk3_attach (c, w); return c; }
GtkGesture *gtkqt_gesture3_multi_press_new (GtkWidget *w) { GtkEventController *c = ctrl_new (click_type (), K_CLICK); gtk3_attach (c, w); return c; }
GtkGesture *gtk_gesture_zoom_new (GtkWidget *w) { GtkEventController *c = ctrl_new (zoom_type (), K_ZOOM); gtk3_attach (c, w); return c; }
GtkGesture *gtk_gesture_rotate_new (GtkWidget *w) { GtkEventController *c = ctrl_new (rotate_type (), K_ROTATE); gtk3_attach (c, w); return c; }
GtkGesture *gtk_gesture_long_press_new (GtkWidget *w) { GtkEventController *c = ctrl_new (long_press_type (), K_LONG_PRESS); gtk3_attach (c, w); return c; }

/* the pad's buttons, rings and strips; Qt reports none, so the actions
 * stay unbound (GIMP only fills them in) */
GtkPadController *gtk_pad_controller_new (GtkWindow *window, GActionGroup *group, GdkDevice *pad)
{
  GtkEventController *c = ctrl_new (pad_type (), K_PAD);
  g_object_set_data_full (G_OBJECT (c), "gtkqt-action-group", group ? g_object_ref (group) : nullptr, group ? g_object_unref : nullptr);
  g_object_set_data (G_OBJECT (c), "gtkqt-pad", pad);
  gtk3_attach (c, GTK_WIDGET (window));
  return c;
}
void gtk_pad_controller_set_action (GtkPadController *controller, GtkPadActionType type, gint index, gint mode,
                                    const gchar *label, const gchar *action_name)
{
  auto *list = (GPtrArray *) g_object_get_data (G_OBJECT (controller), "gtkqt-pad-actions");
  if (!list) {
    list = g_ptr_array_new_with_free_func (g_free);
    g_object_set_data_full (G_OBJECT (controller), "gtkqt-pad-actions", list, (GDestroyNotify) g_ptr_array_unref);
  }
  g_ptr_array_add (list, g_strdup_printf ("%d:%d:%d:%s:%s", (int) type, index, mode, label ? label : "", action_name ? action_name : ""));
}
void gtk_pad_controller_set_action_entries (GtkPadController *controller, const GtkPadActionEntry *entries, gint n_entries)
{
  for (gint i = 0; i < n_entries; i++)
    gtk_pad_controller_set_action (controller, entries[i].type, entries[i].index, entries[i].mode, entries[i].label, entries[i].action_name);
}

gdouble gtk_gesture_zoom_get_scale_delta (GtkGestureZoom *gesture) { return ctrl (gesture)->active ? ctrl (gesture)->scale : 1.0; }
gdouble gtk_gesture_rotate_get_angle_delta (GtkGestureRotate *gesture) { return ctrl (gesture)->active ? ctrl (gesture)->angle : 0.0; }

void gtk_event_controller_set_propagation_phase (GtkEventController *controller, GtkPropagationPhase phase) { ctrl (controller)->phase = phase; }
GtkPropagationPhase gtk_event_controller_get_propagation_phase (GtkEventController *controller) { return (GtkPropagationPhase) ctrl (controller)->phase; }
void gtk_event_controller_reset (GtkEventController *controller)
{
  CtrlData *d = ctrl (controller);
  d->dragging = d->active = false;
  if (d->long_press) d->long_press->stop ();
}
const GdkEvent *gtk_gesture_get_last_event (GtkGesture *gesture, GdkEventSequence *) { return ctrl (gesture)->last_event; }
gboolean gtk_gesture_is_active (GtkGesture *gesture) { CtrlData *d = ctrl (gesture); return d->dragging || d->active; }
gboolean gtk_gesture_is_recognized (GtkGesture *gesture) { return gtk_gesture_is_active (gesture); }
GdkEventSequence *gtk_gesture_get_last_updated_sequence (GtkGesture *) { return nullptr; }
gboolean gtk_gesture_set_state (GtkGesture *gesture, GtkEventSequenceState state)
{
  if (state == GTK_EVENT_SEQUENCE_DENIED) gtk_event_controller_reset (gesture);
  return TRUE;
}
GdkDevice *gtk_gesture_get_device (GtkGesture *gesture)
{
  const GdkEvent *e = ctrl (gesture)->last_event;
  return e ? gdk_event_get_device (e) : nullptr;
}
gboolean gtk_gesture_get_point (GtkGesture *gesture, GdkEventSequence *, gdouble *x, gdouble *y)
{
  CtrlData *d = ctrl (gesture);
  QPointF p = d->start + d->offset;
  if (x) *x = p.x ();
  if (y) *y = p.y ();
  return d->dragging || d->active;
}
GtkWidget *gtk_event_controller_get_widget3 (GtkEventController *controller) { return ctrl (controller)->widget; }

void gtk_widget_add_controller (GtkWidget *widget, GtkEventController *controller)
{
  CtrlData *d = ctrl (controller);
  d->widget = widget;
  widget->priv->controllers = g_list_append (widget->priv->controllers, controller);   /* takes ownership */
  if (d->kind == K_CUSTOM && d->hooks.attach) d->hooks.attach (controller, widget);
  if (QWidget *qw = gtkqt_qw (widget)) {
    if (d->kind == K_MOTION || d->kind == K_DRAG) qw->setMouseTracking (true);
    if ((d->kind == K_KEY || d->kind == K_FOCUS) && qw->focusPolicy () == Qt::NoFocus) qw->setFocusPolicy (Qt::StrongFocus);
  }
}

void gtk_widget_remove_controller (GtkWidget *widget, GtkEventController *controller)
{
  if (!g_list_find (widget->priv->controllers, controller)) return;
  widget->priv->controllers = g_list_remove (widget->priv->controllers, controller);
  if (ctrl (controller)->kind == K_CUSTOM && ctrl (controller)->hooks.detach) ctrl (controller)->hooks.detach (controller, widget);
  ctrl (controller)->widget = nullptr;
  g_object_unref (controller);
}

} /* extern "C" */

/* ======================================================================
 * GDK: events, key values, colours
 * ====================================================================== */
extern "C" {

GType gdk_event_get_type (void)
{
  static GType t = g_boxed_type_register_static ("GdkEvent", (GBoxedCopyFunc) gdk_event_copy, (GBoxedFreeFunc) gdk_event_free);
  return t;
}

GType gdk_rectangle_get_type (void)
{
  static GType t = g_boxed_type_register_static ("GdkRectangle",
    [] (gpointer p) -> gpointer { return g_memdup2 (p, sizeof (GdkRectangle)); }, g_free);
  return t;
}

/* as GDK: an empty intersection gives dest 0 x 0 (and FALSE) */
gboolean gdk_rectangle_intersect (const GdkRectangle *src1, const GdkRectangle *src2, GdkRectangle *dest)
{
  int x = MAX (src1->x, src2->x), y = MAX (src1->y, src2->y);
  int x2 = MIN (src1->x + src1->width, src2->x + src2->width);
  int y2 = MIN (src1->y + src1->height, src2->y + src2->height);
  if (x2 > x && y2 > y) {
    if (dest) { dest->x = x; dest->y = y; dest->width = x2 - x; dest->height = y2 - y; }
    return TRUE;
  }
  if (dest) dest->width = dest->height = 0;
  return FALSE;
}

void gdk_rectangle_union (const GdkRectangle *src1, const GdkRectangle *src2, GdkRectangle *dest)
{
  int x = MIN (src1->x, src2->x), y = MIN (src1->y, src2->y);
  dest->width = MAX (src1->x + src1->width, src2->x + src2->width) - x;
  dest->height = MAX (src1->y + src1->height, src2->y + src2->height) - y;
  dest->x = x; dest->y = y;
}

gboolean gdk_rectangle_equal (const GdkRectangle *a, const GdkRectangle *b)
{
  return a->x == b->x && a->y == b->y && a->width == b->width && a->height == b->height;
}

GType gdk_rgba_get_type (void)
{
  static GType t = g_boxed_type_register_static ("GdkRGBA",
    [] (gpointer p) -> gpointer { return g_memdup2 (p, sizeof (GdkRGBA)); }, g_free);
  return t;
}

GdkEventType gdk_event_get_event_type (GdkEvent *event) { return event->type; }

gboolean gdk_event_get_coords (GdkEvent *e, gdouble *x, gdouble *y)
{
  double ex, ey;
  switch (e->type) {
  case GDK_BUTTON_PRESS: case GDK_2BUTTON_PRESS: case GDK_3BUTTON_PRESS: case GDK_BUTTON_RELEASE: ex = e->button.x; ey = e->button.y; break;
  case GDK_MOTION_NOTIFY: ex = e->motion.x; ey = e->motion.y; break;
  case GDK_SCROLL: ex = e->scroll.x; ey = e->scroll.y; break;
  case GDK_ENTER_NOTIFY: case GDK_LEAVE_NOTIFY: ex = e->crossing.x; ey = e->crossing.y; break;
  default: return FALSE;
  }
  if (x) *x = ex;
  if (y) *y = ey;
  return TRUE;
}

gboolean gdk_event_get_root_coords (GdkEvent *e, gdouble *x, gdouble *y)
{
  switch (e->type) {
  case GDK_BUTTON_PRESS: case GDK_2BUTTON_PRESS: case GDK_3BUTTON_PRESS: case GDK_BUTTON_RELEASE:
    if (x) *x = e->button.x_root;
    if (y) *y = e->button.y_root;
    return TRUE;
  case GDK_MOTION_NOTIFY:
    if (x) *x = e->motion.x_root;
    if (y) *y = e->motion.y_root;
    return TRUE;
  default: return FALSE;
  }
}

gboolean gdk_event_get_button (GdkEvent *e, guint *button)
{
  if (e->type < GDK_BUTTON_PRESS || e->type > GDK_BUTTON_RELEASE) return FALSE;
  if (button) *button = e->button.button;
  return TRUE;
}

gboolean gdk_event_get_keyval (GdkEvent *e, guint *keyval)
{
  if (e->type != GDK_KEY_PRESS && e->type != GDK_KEY_RELEASE) return FALSE;
  if (keyval) *keyval = e->key.keyval;
  return TRUE;
}

gboolean gdk_event_get_state (GdkEvent *e, GdkModifierType *state)
{
  guint s;
  switch (e->type) {
  case GDK_BUTTON_PRESS: case GDK_2BUTTON_PRESS: case GDK_3BUTTON_PRESS: case GDK_BUTTON_RELEASE: s = e->button.state; break;
  case GDK_MOTION_NOTIFY: s = e->motion.state; break;
  case GDK_KEY_PRESS: case GDK_KEY_RELEASE: s = e->key.state; break;
  case GDK_SCROLL: s = e->scroll.state; break;
  default: return FALSE;
  }
  if (state) *state = (GdkModifierType) s;
  return TRUE;
}

guint32 gdk_event_get_time (GdkEvent *e)
{
  switch (e->type) {
  case GDK_BUTTON_PRESS: case GDK_2BUTTON_PRESS: case GDK_3BUTTON_PRESS: case GDK_BUTTON_RELEASE: return e->button.time;
  case GDK_MOTION_NOTIFY: return e->motion.time;
  case GDK_KEY_PRESS: case GDK_KEY_RELEASE: return e->key.time;
  default: return GDK_CURRENT_TIME;
  }
}

GdkEvent *gdk_event_new (GdkEventType type)
{
  auto *e = g_new0 (GdkEvent, 1);
  e->type = type;
  return e;
}

GdkEvent *gdk_event_copy (GdkEvent *event)
{
  auto *c = (GdkEvent *) g_memdup2 (event, sizeof (GdkEvent));
  if ((c->type == GDK_KEY_PRESS || c->type == GDK_KEY_RELEASE) && c->key.string) c->key.string = g_strdup (c->key.string);
  /* a tablet tool's axes belong to the copy */
  gdouble **axes = c->type == GDK_MOTION_NOTIFY ? &c->motion.axes
                   : (c->type == GDK_BUTTON_PRESS || c->type == GDK_2BUTTON_PRESS || c->type == GDK_3BUTTON_PRESS ||
                      c->type == GDK_BUTTON_RELEASE) ? &c->button.axes : nullptr;
  GdkDevice *dev = c->type == GDK_MOTION_NOTIFY ? c->motion.device : axes ? c->button.device : nullptr;
  if (axes && *axes) *axes = dev ? (gdouble *) g_memdup2 (*axes, sizeof (gdouble) * dev->num_axes) : nullptr;
  /* an expose's region (ours are GdkRegions, which GTK 2 programs read) */
  if (c->type == GDK_EXPOSE && c->expose.region) c->expose.region = gdk_region_copy ((const GdkRegion *) c->expose.region);
  return c;
}

void gdk_event_free (GdkEvent *event)
{
  if (!event) return;
  if (event->type == GDK_KEY_PRESS || event->type == GDK_KEY_RELEASE) g_free (event->key.string);
  if (event->type == GDK_EXPOSE && event->expose.region) gdk_region_destroy ((GdkRegion *) event->expose.region);
  if (event->type == GDK_MOTION_NOTIFY) g_free (event->motion.axes);
  else if (event->type == GDK_BUTTON_PRESS || event->type == GDK_2BUTTON_PRESS || event->type == GDK_3BUTTON_PRESS ||
           event->type == GDK_BUTTON_RELEASE)
    g_free (event->button.axes);
  g_free (event);
}

guint gdk_unicode_to_keyval (guint32 wc)
{
  if ((wc >= 0x20 && wc <= 0x7e) || (wc >= 0xa0 && wc <= 0xff)) return wc;
  switch (wc) { case '\b': return GDK_KEY_BackSpace; case '\t': return GDK_KEY_Tab; case '\r': case '\n': return GDK_KEY_Return;
                case 0x1b: return GDK_KEY_Escape; case 0x7f: return GDK_KEY_Delete; default: break; }
  return wc | 0x01000000;
}

guint32 gdk_keyval_to_unicode (guint keyval)
{
  if ((keyval >= 0x20 && keyval <= 0x7e) || (keyval >= 0xa0 && keyval <= 0xff)) return keyval;
  if ((keyval & 0xff000000) == 0x01000000) return keyval & 0x00ffffff;
  switch (keyval) {
  case GDK_KEY_BackSpace: return '\b';
  case GDK_KEY_Tab: return '\t';
  case GDK_KEY_Return: case GDK_KEY_KP_Enter: return '\r';
  case GDK_KEY_Escape: return 0x1b;
  case GDK_KEY_Delete: return 0x7f;
  case GDK_KEY_KP_Space: return ' ';
  default: break;
  }
  if (keyval >= GDK_KEY_KP_0 && keyval <= GDK_KEY_KP_9) return '0' + (keyval - GDK_KEY_KP_0);
  return 0;
}

/* every X keysym name (X11/keysymdef.h) */
static const struct { const char *name; guint val; int deprecated; } key_names[] = {
#include "keysyms.inc"
};

const gchar *gdk_keyval_name (guint keyval)
{
  /* of several names for one key, the one GDK gives (Page_Up, not Prior:
   * programs show it, in shortcut labels); taken from GDK 3 itself */
  static const struct { guint val; const char *name; } gdk_choice[] = {
  { 0xff3c, "Hangul_SingleCandidate" },
  { 0xff3d, "Hangul_MultipleCandidate" },
  { 0xff3e, "Hangul_PreviousCandidate" },
  { 0xff23, "Henkan" },
  { 0xff55, "Page_Up" },
  { 0xff56, "Page_Down" },
  { 0xff7e, "Arabic_switch" },
  { 0xff9a, "KP_Page_Up" },
  { 0xfe53, "dead_perispomeni" },
  { 0xfe8a, "dead_small_schwa" },
  { 0xfe8b, "dead_capital_schwa" },
  { 0xab, "guillemotleft" },
  { 0xba, "masculine" },
  { 0xbb, "guillemotright" },
  { 0xd0, "Eth" },
  { 0xd8, "Ooblique" },
  { 0xde, "Thorn" },
  { 0xf8, "ooblique" },
  { 0x3a2, "kappa" },
  { 0x7a5, "Greek_IOTAdiaeresis" },
  { 0x7cb, "Greek_LAMBDA" },
  { 0x7eb, "Greek_lambda" },
  { 0xcf7, "hebrew_kuf" },
  { 0xcfa, "hebrew_taf" },
  };
  for (auto &c : gdk_choice) if (c.val == keyval) return c.name;
  for (auto &k : key_names) if (k.val == keyval && !k.deprecated) return k.name;
  for (auto &k : key_names) if (k.val == keyval) return k.name;
  if (keyval >= GDK_KEY_F1 && keyval <= GDK_KEY_F24) {
    static char buf[24][4];
    int n = keyval - GDK_KEY_F1;
    g_snprintf (buf[n], 4, "F%d", n + 1);
    return buf[n];
  }
  if (keyval > 0x20 && keyval < 0x7f) {
    static char ascii[128][2];
    ascii[keyval][0] = (char) keyval;
    return ascii[keyval];
  }
  return nullptr;
}

guint gdk_keyval_from_name (const gchar *keyval_name)
{
  if (!keyval_name) return GDK_KEY_VoidSymbol;
  for (auto &k : key_names) if (!strcmp (k.name, keyval_name)) return k.val;
  for (auto &k : key_names) if (!g_ascii_strcasecmp (k.name, keyval_name)) return k.val;
  if (keyval_name[0] && !keyval_name[1]) return (guchar) keyval_name[0];
  if ((keyval_name[0] == 'F' || keyval_name[0] == 'f') && g_ascii_isdigit (keyval_name[1])) {
    int n = atoi (keyval_name + 1);
    if (n >= 1 && n <= 24) return GDK_KEY_F1 + n - 1;
  }
  return GDK_KEY_VoidSymbol;
}

/* case through the characters the key values stand for */
void gdk_keyval_convert_case (guint symbol, guint *lower, guint *upper)
{
  guint lo = symbol, up = symbol;
  /* only letters change: keypad and function keys that stand for a
   * character (KP_Enter, KP_1) stay themselves, as in GDK */
  if (gunichar c = gdk_keyval_to_unicode (symbol)) {
    gunichar lc = g_unichar_tolower (c), uc = g_unichar_toupper (c);
    guint l = gdk_unicode_to_keyval (lc), u = gdk_unicode_to_keyval (uc);
    /* keep only conversions that have key values of their own */
    if (lc != c && (!(l & 0x01000000) || (symbol & 0x01000000))) lo = l;
    if (uc != c && (!(u & 0x01000000) || (symbol & 0x01000000))) up = u;
  }
  if (lower) *lower = lo;
  if (upper) *upper = up;
}
guint gdk_keyval_to_lower (guint keyval) { guint l; gdk_keyval_convert_case (keyval, &l, nullptr); return l; }
guint gdk_keyval_to_upper (guint keyval) { guint u; gdk_keyval_convert_case (keyval, nullptr, &u); return u; }
gboolean gdk_keyval_is_upper (guint keyval) { return gdk_keyval_to_upper (keyval) == keyval && gdk_keyval_to_lower (keyval) != keyval; }
gboolean gdk_keyval_is_lower (guint keyval) { return gdk_keyval_to_lower (keyval) == keyval && gdk_keyval_to_upper (keyval) != keyval; }

static bool parse_color (const gchar *spec, QColor *out)
{
  if (!spec) return false;
  QString s = QString::fromUtf8 (spec).trimmed ();
  static const QRegularExpression rgb (QStringLiteral ("^rgba?\\(\\s*([\\d.]+%?)\\s*,\\s*([\\d.]+%?)\\s*,\\s*([\\d.]+%?)\\s*(?:,\\s*([\\d.]+)\\s*)?\\)$"));
  auto m = rgb.match (s);
  if (m.hasMatch ()) {
    auto comp = [] (const QString &v) { return v.endsWith ('%') ? v.chopped (1).toDouble () / 100.0 : v.toDouble () / 255.0; };
    *out = QColor::fromRgbF (comp (m.captured (1)), comp (m.captured (2)), comp (m.captured (3)),
                             m.captured (4).isEmpty () ? 1.0 : m.captured (4).toDouble ());
    return true;
  }
  QColor c (s);
  if (!c.isValid ()) return false;
  *out = c;
  return true;
}

gboolean gdk_rgba_parse (GdkRGBA *rgba, const gchar *spec)
{
  QColor c;
  if (!parse_color (spec, &c)) return FALSE;
  rgba->red = c.redF (); rgba->green = c.greenF (); rgba->blue = c.blueF (); rgba->alpha = c.alphaF ();
  return TRUE;
}

gchar *gdk_rgba_to_string (const GdkRGBA *rgba)
{
  if (rgba->alpha > 0.999)
    return g_strdup_printf ("rgb(%d,%d,%d)", (int) (rgba->red * 255 + .5), (int) (rgba->green * 255 + .5), (int) (rgba->blue * 255 + .5));
  return g_strdup_printf ("rgba(%d,%d,%d,%g)", (int) (rgba->red * 255 + .5), (int) (rgba->green * 255 + .5),
                          (int) (rgba->blue * 255 + .5), rgba->alpha);
}

gboolean gdk_color_parse (const gchar *spec, GdkColor *color)
{
  QColor c;
  if (!parse_color (spec, &c)) return FALSE;
  color->red = c.red () * 257; color->green = c.green () * 257; color->blue = c.blue () * 257; color->pixel = 0;
  return TRUE;
}

void gdk_cairo_set_source_rgba (cairo_t *cr, const GdkRGBA *c) { cairo_set_source_rgba (cr, c->red, c->green, c->blue, c->alpha); }
void gdk_cairo_set_source_color (cairo_t *cr, const GdkColor *c) { cairo_set_source_rgb (cr, c->red / 65535.0, c->green / 65535.0, c->blue / 65535.0); }
void gdk_cairo_rectangle (cairo_t *cr, const GdkRectangle *r) { cairo_rectangle (cr, r->x, r->y, r->width, r->height); }

cairo_t *gdk_cairo_create (GdkWindow *window)
{
  if (cairo_surface_t *target = window ? gtkqt_drawable_target (window) : nullptr)
    return cairo_create (target);
  /* Outside a draw handler there is nothing to draw on (GTK 2 drew straight
   * to the window); hand out a scratch surface so the code still runs. */
  cairo_surface_t *s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, 1, 1);
  cairo_t *cr = cairo_create (s);
  cairo_surface_destroy (s);
  return cr;
}

int gdk_window_get_width (GdkWindow *window) { int w = 0; gdk_drawable_get_size (window, &w, nullptr); return w; }
int gdk_window_get_height (GdkWindow *window) { int h = 0; gdk_drawable_get_size (window, nullptr, &h); return h; }

void gdk_window_invalidate_rect (GdkWindow *window, const GdkRectangle *rect, gboolean)
{
  if (!window) return;
  if (window->qw) {
    if (rect) window->qw->update (rect->x + window->origin_x, rect->y + window->origin_y, rect->width, rect->height);
    else window->qw->update ();
    return;
  }
  if (!window->widget) return;
  if (rect) gtk_widget_queue_draw_area (window->widget, rect->x, rect->y, rect->width, rect->height);
  else gtk_widget_queue_draw (window->widget);
}

cairo_surface_t *gdk_window_create_similar_surface (GdkWindow *, cairo_content_t content, int width, int height)
{
  return cairo_image_surface_create (content == CAIRO_CONTENT_COLOR ? CAIRO_FORMAT_RGB24 : CAIRO_FORMAT_ARGB32, width, height);
}

} /* extern "C" */

extern "C" {

void gdk_cairo_set_source_pixbuf (cairo_t *cr, const GdkPixbuf *pixbuf, double x, double y)
{
  QImage img = gtkqt_pixbuf_image ((GdkPixbuf *) pixbuf).convertToFormat (QImage::Format_ARGB32_Premultiplied);
  cairo_surface_t *s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, img.width (), img.height ());
  cairo_surface_flush (s);
  unsigned char *dst = cairo_image_surface_get_data (s);
  int stride = cairo_image_surface_get_stride (s);
  for (int row = 0; row < img.height (); row++) memcpy (dst + row * stride, img.constScanLine (row), img.width () * 4);
  cairo_surface_mark_dirty (s);
  cairo_set_source_surface (cr, s, x, y);
  cairo_surface_destroy (s);
}

} /* extern "C" */

/* ---------- the GDK lock ----------
 *
 * GTK 2 programs call GTK from their own threads between gdk_threads_enter()
 * and gdk_threads_leave(); GTK serialises them with one big lock. Qt widgets
 * belong to the GUI thread (signals between threads are queued, objects made
 * elsewhere belong elsewhere), so here the section between enter and leave
 * runs ON the GUI thread: enter saves the calling thread's context, the GUI
 * thread switches to it (swapcontext) at its next turn of the event loop,
 * and leave switches back; the calling thread meanwhile waits on a small
 * stack of its own and then continues where leave returned. Like the lock,
 * enter waits until the GUI thread is free, and the section is atomic with
 * respect to the GUI thread's own GTK code. The GUI thread's own enter/leave
 * calls only count nesting.
 */
#ifdef GTKQT_HAVE_SWAPCONTEXT
#include <ucontext.h>
#include <vector>

namespace {
struct Handover {
  ucontext_t worker, gui, park;
  GMutex lock;
  GCond done;
  bool resume = false;
  int depth = 1;
  void *park_stack = nullptr;
};
constexpr size_t PARK_STACK = 256 * 1024;
bool threads_on = false;
GThread *gui_thread = nullptr;
std::vector<Handover *> running;   /* GUI thread only: sections in progress, innermost last */

bool on_gui_thread () { return g_thread_self () == gui_thread; }

gboolean run_section (gpointer data)
{
  auto *h = static_cast<Handover *> (data);
  running.push_back (h);
  swapcontext (&h->gui, &h->worker);   /* back here when the section's leave runs */
  running.pop_back ();
  g_mutex_lock (&h->lock);
  h->resume = true;
  g_cond_signal (&h->done);
  g_mutex_unlock (&h->lock);           /* h belongs to the worker again */
  return G_SOURCE_REMOVE;
}

/* the waiting thread's own stack while its section runs on the GUI thread */
void park (unsigned lo, unsigned hi)
{
  auto *h = reinterpret_cast<Handover *> ((uintptr_t (hi) << 32) | lo);
  g_main_context_invoke_full (nullptr, G_PRIORITY_DEFAULT, run_section, h, nullptr);
  g_mutex_lock (&h->lock);
  while (!h->resume) g_cond_wait (&h->done, &h->lock);
  g_mutex_unlock (&h->lock);
  setcontext (&h->worker);
}
}

void gtkqt_threads_init (void)
{
  if (!gui_thread) gui_thread = g_thread_self ();
  threads_on = true;
}

void gtkqt_threads_enter (void)
{
  if (!threads_on) return;
  if (on_gui_thread ()) {
    if (!running.empty ()) running.back ()->depth++;
    return;
  }
  auto *h = new Handover;
  g_mutex_init (&h->lock);
  g_cond_init (&h->done);
  h->park_stack = g_malloc (PARK_STACK);
  getcontext (&h->park);
  h->park.uc_stack.ss_sp = h->park_stack;
  h->park.uc_stack.ss_size = PARK_STACK;
  h->park.uc_link = nullptr;
  uintptr_t p = reinterpret_cast<uintptr_t> (h);
  makecontext (&h->park, (void (*) ()) park, 2, unsigned (p & 0xffffffffu), unsigned (p >> 32));
  swapcontext (&h->worker, &h->park);
  /* now on the GUI thread, until the matching leave */
}

void gtkqt_threads_leave (void)
{
  if (!threads_on || !on_gui_thread () || running.empty ()) return;
  Handover *h = running.back ();
  if (--h->depth > 0) return;
  swapcontext (&h->worker, &h->gui);
  /* back on the calling thread */
  g_free (h->park_stack);
  g_mutex_clear (&h->lock);
  g_cond_clear (&h->done);
  delete h;
}
#else
void gtkqt_threads_init (void) {}
void gtkqt_threads_enter (void) {}
void gtkqt_threads_leave (void) {}
#endif

extern "C" {

/* ---------- display / screen / threads ---------- */
/* GdkDisplay and GdkScreen: one GObject each for the application, with
 * GDK's signals (programs connect to monitor and seat changes) */
struct _GdkDisplay { GObject parent_instance; };
struct _GdkScreen { GObject parent_instance; };
typedef struct { GObjectClass parent_class; } GdkDisplayClass;
typedef struct { GObjectClass parent_class; } GdkScreenClass;
G_DEFINE_TYPE (GdkDisplay, gdk_display, G_TYPE_OBJECT)
G_DEFINE_TYPE (GdkScreen, gdk_screen, G_TYPE_OBJECT)
static void gdk_display_init (GdkDisplay *) {}
static void gdk_screen_init (GdkScreen *) {}
static void gdk_display_class_init (GdkDisplayClass *klass)
{
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("opened", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("closed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_BOOLEAN);
  g_signal_new ("seat-added", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_OBJECT);
  g_signal_new ("seat-removed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_OBJECT);
  g_signal_new ("monitor-added", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_OBJECT);
  g_signal_new ("monitor-removed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_OBJECT);
  g_signal_new ("setting-changed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_STRING);
}
static void gdk_screen_class_init (GdkScreenClass *klass)
{
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("size-changed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("composited-changed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("monitors-changed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}
static GdkMonitor *monitor_for (QScreen *s);
static GdkDisplay *the_display;
static GdkScreen *the_screen;
static void watch_screen (QScreen *s)
{
  auto changed = [] { if (the_screen) { g_signal_emit_by_name (the_screen, "size-changed"); g_signal_emit_by_name (the_screen, "monitors-changed"); } };
  QObject::connect (s, &QScreen::geometryChanged, qApp, changed);
}
static void display_setup ()
{
  if (the_display) return;
  gtkqt_ensure_app ();
  the_display = (GdkDisplay *) g_object_new (gdk_display_get_type (), nullptr);
  the_screen = (GdkScreen *) g_object_new (gdk_screen_get_type (), nullptr);
  for (QScreen *s : QGuiApplication::screens ()) watch_screen (s);
  QObject::connect (qApp, &QGuiApplication::screenAdded, qApp, [] (QScreen *s) {
    watch_screen (s);
    g_signal_emit_by_name (the_display, "monitor-added", monitor_for (s));
    g_signal_emit_by_name (the_screen, "monitors-changed");
    g_signal_emit_by_name (the_screen, "size-changed");
  });
  QObject::connect (qApp, &QGuiApplication::screenRemoved, qApp, [] (QScreen *s) {
    g_signal_emit_by_name (the_display, "monitor-removed", monitor_for (s));
    g_signal_emit_by_name (the_screen, "monitors-changed");
    g_signal_emit_by_name (the_screen, "size-changed");
  });
}
GdkDisplay *gdk_display_get_default (void) { display_setup (); return the_display; }
GdkScreen *gdk_screen_get_default (void) { display_setup (); return the_screen; }

gint gdk_screen_get_width (GdkScreen *) { QScreen *s = QGuiApplication::primaryScreen (); return s ? s->virtualGeometry ().width () : 0; }
gint gdk_screen_get_height (GdkScreen *) { QScreen *s = QGuiApplication::primaryScreen (); return s ? s->virtualGeometry ().height () : 0; }
gint gdk_screen_width (void) { gtkqt_ensure_app (); return gdk_screen_get_width (nullptr); }
gint gdk_screen_height (void) { gtkqt_ensure_app (); return gdk_screen_get_height (nullptr); }
/* GdkScreen and GdkDisplay stand for the application; GdkMonitor is a
 * GObject per QScreen, kept while the screen exists */
struct _GdkMonitor { GObject parent_instance; QPointer<QScreen> screen; gchar *manufacturer, *model, *connector; };
typedef struct { GObjectClass parent_class; } GdkMonitorClass;
G_DEFINE_TYPE (GdkMonitor, gdk_monitor, G_TYPE_OBJECT)
static void gdk_monitor_init (GdkMonitor *m) { new (&m->screen) QPointer<QScreen> (); }
static void gdk_monitor_finalize (GObject *o)
{
  GdkMonitor *m = (GdkMonitor *) o;
  g_free (m->manufacturer); g_free (m->model); g_free (m->connector);
  m->screen.~QPointer<QScreen> ();
  G_OBJECT_CLASS (gdk_monitor_parent_class)->finalize (o);
}
static void gdk_monitor_class_init (GdkMonitorClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = gdk_monitor_finalize;
  g_signal_new ("invalidate", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

static GdkMonitor *monitor_for (QScreen *s)
{
  if (!s) return nullptr;
  GdkMonitor *m = (GdkMonitor *) s->property ("gtkqt-monitor").value<void *> ();
  if (m) return m;
  m = (GdkMonitor *) g_object_new (gdk_monitor_get_type (), nullptr);
  m->screen = s;
  m->manufacturer = g_strdup (s->manufacturer ().toUtf8 ().constData ());
  m->model = g_strdup (s->model ().toUtf8 ().constData ());
  m->connector = g_strdup (s->name ().toUtf8 ().constData ());
  s->setProperty ("gtkqt-monitor", QVariant::fromValue ((void *) m));
  QObject::connect (s, &QObject::destroyed, [m] () {
    g_signal_emit_by_name (m, "invalidate");
    g_object_unref (m);
  });
  return m;
}
static QList<QScreen *> screens_list () { gtkqt_ensure_app (); return QGuiApplication::screens (); }
static QScreen *screen_at (int n) { QList<QScreen *> l = screens_list (); return n >= 0 && n < l.size () ? l[n] : QGuiApplication::primaryScreen (); }
static void rect_of (const QRect &r, GdkRectangle *g) { if (g) { g->x = r.x (); g->y = r.y (); g->width = r.width (); g->height = r.height (); } }
static QScreen *screen_of_window (GdkWindow *w)
{
  QWidget *qw = nullptr;
  if (w && w->kind != GTKQT_DRAWABLE_ROOT && w->kind != GTKQT_DRAWABLE_PIXMAP)
    qw = w->qw ? w->qw : (w->widget ? gtkqt_qw (w->widget) : nullptr);
  QScreen *s = qw ? qw->screen () : nullptr;
  return s ? s : QGuiApplication::primaryScreen ();
}
static QScreen *screen_at_point (int x, int y)
{
  QScreen *s = QGuiApplication::screenAt (QPoint (x, y));
  if (s) return s;
  /* GDK: the nearest one */
  QScreen *best = QGuiApplication::primaryScreen ();
  qint64 bd = -1;
  for (QScreen *c : screens_list ()) {
    QRect g = c->geometry ();
    qint64 dx = x < g.left () ? g.left () - x : x > g.right () ? x - g.right () : 0;
    qint64 dy = y < g.top () ? g.top () - y : y > g.bottom () ? y - g.bottom () : 0;
    if (bd < 0 || dx * dx + dy * dy < bd) { bd = dx * dx + dy * dy; best = c; }
  }
  return best;
}

GdkDisplay *gdk_monitor_get_display (GdkMonitor *) { return gdk_display_get_default (); }
void gdk_monitor_get_geometry (GdkMonitor *m, GdkRectangle *g) { rect_of (m && m->screen ? m->screen->geometry () : QRect (), g); }
void gdk_monitor_get_workarea (GdkMonitor *m, GdkRectangle *g) { rect_of (m && m->screen ? m->screen->availableGeometry () : QRect (), g); }
int gdk_monitor_get_width_mm (GdkMonitor *m) { return m && m->screen ? qRound (m->screen->physicalSize ().width ()) : 0; }
int gdk_monitor_get_height_mm (GdkMonitor *m) { return m && m->screen ? qRound (m->screen->physicalSize ().height ()) : 0; }
const char *gdk_monitor_get_manufacturer (GdkMonitor *m) { return m && m->manufacturer && *m->manufacturer ? m->manufacturer : nullptr; }
const char *gdk_monitor_get_model (GdkMonitor *m) { return m && m->model && *m->model ? m->model : nullptr; }
const char *gdk_monitor_get_connector (GdkMonitor *m) { return m && m->connector && *m->connector ? m->connector : nullptr; }
int gdk_monitor_get_scale_factor (GdkMonitor *m) { return m && m->screen ? qMax (1, qCeil (m->screen->devicePixelRatio ())) : 1; }
double gdk_monitor_get_scale (GdkMonitor *m) { return m && m->screen ? m->screen->devicePixelRatio () : 1.0; }
/* millihertz, as GDK reports it */
int gdk_monitor_get_refresh_rate (GdkMonitor *m) { return m && m->screen ? qRound (m->screen->refreshRate () * 1000) : 0; }
GdkSubpixelLayout gdk_monitor_get_subpixel_layout (GdkMonitor *) { return GDK_SUBPIXEL_LAYOUT_UNKNOWN; }
gboolean gdk_monitor_is_primary (GdkMonitor *m) { return m && m->screen && m->screen == QGuiApplication::primaryScreen (); }
gboolean gdk_monitor_is_valid (GdkMonitor *m) { return m && m->screen; }

int gdk_display_get_n_monitors (GdkDisplay *) { return screens_list ().size (); }
GdkMonitor *gdk_display_get_monitor (GdkDisplay *, int n)
{
  QList<QScreen *> l = screens_list ();
  return n >= 0 && n < l.size () ? monitor_for (l[n]) : nullptr;
}
GdkMonitor *gdk_display_get_primary_monitor (GdkDisplay *) { gtkqt_ensure_app (); return monitor_for (QGuiApplication::primaryScreen ()); }
GdkMonitor *gdk_display_get_monitor_at_point (GdkDisplay *, int x, int y) { gtkqt_ensure_app (); return monitor_for (screen_at_point (x, y)); }
GdkMonitor *gdk_display_get_monitor_at_window (GdkDisplay *, GdkWindow *w) { gtkqt_ensure_app (); return monitor_for (screen_of_window (w)); }
GdkMonitor *gdk_surface_get_monitor (GdkWindow *w) { gtkqt_ensure_app (); return monitor_for (screen_of_window (w)); }
GListModel *gdk_display_get_monitors (GdkDisplay *)
{
  static GListStore *store;
  if (!store) store = g_list_store_new (gdk_monitor_get_type ());
  /* brought up to date on each call */
  QList<QScreen *> l = screens_list ();
  guint n = g_list_model_get_n_items (G_LIST_MODEL (store));
  bool same = n == (guint) l.size ();
  for (guint i = 0; same && i < n; i++) {
    GdkMonitor *m = (GdkMonitor *) g_list_model_get_item (G_LIST_MODEL (store), i);
    same = m->screen == l[i];
    g_object_unref (m);
  }
  if (!same) {
    QVector<gpointer> items;
    for (QScreen *s : l) items.append (monitor_for (s));
    g_list_store_splice (store, 0, n, items.data (), items.size ());
  }
  return G_LIST_MODEL (store);
}

gint gdk_screen_get_n_monitors (GdkScreen *) { return screens_list ().size (); }
gint gdk_screen_get_primary_monitor (GdkScreen *) { return qMax (0, (int) screens_list ().indexOf (QGuiApplication::primaryScreen ())); }
void gdk_screen_get_monitor_geometry (GdkScreen *, gint n, GdkRectangle *g) { QScreen *s = screen_at (n); rect_of (s ? s->geometry () : QRect (), g); }
void gdk_screen_get_monitor_workarea (GdkScreen *, gint n, GdkRectangle *g) { QScreen *s = screen_at (n); rect_of (s ? s->availableGeometry () : QRect (), g); }
gint gdk_screen_get_monitor_at_point (GdkScreen *, gint x, gint y) { return qMax (0, (int) screens_list ().indexOf (screen_at_point (x, y))); }
gint gdk_screen_get_monitor_at_window (GdkScreen *, GdkWindow *w) { return qMax (0, (int) screens_list ().indexOf (screen_of_window (w))); }
gint gdk_screen_get_monitor_width_mm (GdkScreen *, gint n) { QScreen *s = screen_at (n); return s ? qRound (s->physicalSize ().width ()) : 0; }
gint gdk_screen_get_monitor_height_mm (GdkScreen *, gint n) { QScreen *s = screen_at (n); return s ? qRound (s->physicalSize ().height ()) : 0; }
gchar *gdk_screen_get_monitor_plug_name (GdkScreen *, gint n) { QScreen *s = screen_at (n); return s && !s->name ().isEmpty () ? g_strdup (s->name ().toUtf8 ().constData ()) : nullptr; }
gint gdk_screen_get_monitor_scale_factor (GdkScreen *, gint n) { QScreen *s = screen_at (n); return s ? qMax (1, qCeil (s->devicePixelRatio ())) : 1; }

GdkDisplay *gdk_screen_get_display (GdkScreen *) { return gdk_display_get_default (); }
GdkWindow *gdk_screen_get_root_window (GdkScreen *) { return gdk_get_default_root_window (); }
/* kept for gdk_window_remove_filter; no native events reach them */
struct NativeFilter { GdkWindow *window; GdkFilterFunc func; gpointer data; };
static QList<NativeFilter> native_filters;
void gdk_window_add_filter (GdkWindow *window, GdkFilterFunc function, gpointer data) { native_filters.append ({ window, function, data }); }
void gdk_window_remove_filter (GdkWindow *window, GdkFilterFunc function, gpointer data)
{
  for (int i = 0; i < native_filters.size (); i++)
    if (native_filters[i].window == window && native_filters[i].func == function && native_filters[i].data == data) { native_filters.removeAt (i); return; }
}
GdkScreen *gdk_display_get_default_screen (GdkDisplay *) { return gdk_screen_get_default (); }
GdkScreen *gdk_display_get_screen (GdkDisplay *, gint) { return gdk_screen_get_default (); }
gint gdk_display_get_n_screens (GdkDisplay *) { return 1; }
gint gdk_screen_get_number (GdkScreen *) { return 0; }
GdkDisplay *gdk_window_get_display (GdkWindow *) { return gdk_display_get_default (); }
GdkScreen *gdk_window_get_screen (GdkWindow *) { return gdk_screen_get_default (); }
const gchar *gdk_display_get_name (GdkDisplay *)
{
  static QByteArray name;
  gtkqt_ensure_app ();
  if (name.isEmpty ()) {
    name = QGuiApplication::platformName ().toUtf8 ();
    if (name == "xcb" && qgetenv ("DISPLAY").size ()) name = qgetenv ("DISPLAY");
    else if (name.startsWith ("wayland") && qgetenv ("WAYLAND_DISPLAY").size ()) name = qgetenv ("WAYLAND_DISPLAY");
  }
  return name.constData ();
}
const gchar *gdk_display_get_display_name (GdkDisplay *d) { return gdk_display_get_name (d); }
gchar *gdk_screen_make_display_name (GdkScreen *) { return g_strdup (gdk_display_get_name (nullptr)); }
/* fonts are scaled by Qt's logical dpi; a program's own setting wins */
static double screen_dpi = -1;
gdouble gdk_screen_get_resolution (GdkScreen *)
{
  if (screen_dpi > 0) return screen_dpi;
  gtkqt_ensure_app ();
  QScreen *s = QGuiApplication::primaryScreen ();
  return s ? s->logicalDotsPerInchY () : 96.0;
}
void gdk_screen_set_resolution (GdkScreen *, gdouble dpi) { screen_dpi = dpi; }
gboolean gdk_screen_is_composited (GdkScreen *) { return TRUE; }
gboolean gdk_display_is_composited (GdkDisplay *) { return TRUE; }
gboolean gdk_display_is_rgba (GdkDisplay *) { return TRUE; }
gboolean gdk_display_supports_composite (GdkDisplay *) { return FALSE; }
gboolean gdk_display_supports_cursor_alpha (GdkDisplay *) { return TRUE; }
gboolean gdk_display_supports_cursor_color (GdkDisplay *) { return TRUE; }
guint gdk_display_get_default_cursor_size (GdkDisplay *) { return 24; }
gboolean gdk_display_supports_shapes (GdkDisplay *) { return TRUE; }
gboolean gdk_display_supports_input_shapes (GdkDisplay *) { return TRUE; }
/* one display: the application's */
GdkDisplay *gdk_display_open (const gchar *) { return gdk_display_get_default (); }
void gdk_display_close (GdkDisplay *) {}

void gdk_beep (void) { QApplication::beep (); }
void gdk_display_beep (GdkDisplay *) { QApplication::beep (); }
void gdk_flush (void) {}
/* no request queue to flush or wait for: drawing reaches Qt at once */
void gdk_display_sync (GdkDisplay *) {}
void gdk_display_flush (GdkDisplay *) {}
void gdk_threads_init (void) { gtkqt_threads_init (); }
void gdk_threads_enter (void) { gtkqt_threads_enter (); }
void gdk_threads_leave (void) { gtkqt_threads_leave (); }
guint gdk_threads_add_idle (GSourceFunc function, gpointer data) { return g_idle_add (function, data); }
guint gdk_threads_add_timeout (guint interval, GSourceFunc function, gpointer data) { return g_timeout_add (interval, function, data); }
guint gdk_threads_add_timeout_seconds (guint interval, GSourceFunc function, gpointer data) { return g_timeout_add_seconds (interval, function, data); }
guint gdk_threads_add_timeout_seconds_full (gint priority, guint interval, GSourceFunc function, gpointer data, GDestroyNotify notify)
{
  return g_timeout_add_seconds_full (priority, interval, function, data, notify);
}

} /* extern "C" */
