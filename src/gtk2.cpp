/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GTK 1/2 era API: GDK drawables and GCs (cairo), atoms, colormaps,
 * GtkStyle (from the Qt palette), Pango glue, GtkSettings, stock items and
 * icon factories, accelerators, GtkClipboard (QClipboard), drag-and-drop
 * targets (Qt drops), GtkIMContext, GtkItemFactory (menus from a table),
 * GtkFileSelection (QFileDialog), GtkFontSelectionDialog (QFontDialog).
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"
#include <gobject/gvaluecollector.h>

#include <QtWidgets>
#include <QStyleHints>
#include <QDesktopServices>
#include <QClipboard>
#include <QMimeData>
#include <QScreen>

#include <cmath>

/* ======================================================================
 * GdkDrawable: widget windows, text view border windows, pixmaps
 * ====================================================================== */
typedef struct { GObjectClass parent_class; } GdkDrawableClass;
G_DEFINE_TYPE (GdkDrawable, gdk_drawable, G_TYPE_OBJECT)
static void gdk_drawable_init (GdkDrawable *) {}
static void drawable_finalize (GObject *o)
{
  auto *d = (GdkWindow *) o;
  if (d->kind == GTKQT_DRAWABLE_PIXMAP && d->surface) cairo_surface_destroy (d->surface);
  d->surface = nullptr;
  if (d->back_pixmap) g_object_unref (d->back_pixmap);
  d->back_pixmap = nullptr;
  G_OBJECT_CLASS (gdk_drawable_parent_class)->finalize (o);
}
static void gdk_drawable_class_init (GdkDrawableClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = drawable_finalize;
  /* GTK 3 GdkWindow's offscreen embedding signals: Qt widgets nest real
   * child widgets instead, so no window here is ever embedded */
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("pick-embedded-child", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_POINTER, 2, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
  g_signal_new ("to-embedder", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 4,
                G_TYPE_DOUBLE, G_TYPE_DOUBLE, G_TYPE_POINTER, G_TYPE_POINTER);
  g_signal_new ("from-embedder", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 4,
                G_TYPE_DOUBLE, G_TYPE_DOUBLE, G_TYPE_POINTER, G_TYPE_POINTER);
  g_signal_new ("moved-to-rect", t, G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 4,
                G_TYPE_POINTER, G_TYPE_POINTER, G_TYPE_BOOLEAN, G_TYPE_BOOLEAN);
}

/* Windows and pixmaps are GdkDrawables underneath (GDK_TYPE_WINDOW and
 * GDK_TYPE_PIXMAP check for that), but each has a GType of its own with
 * GDK's name, which language bindings map to Gdk.Window */
static GType drawable_subtype (const char *name)
{
  GTypeQuery q;
  g_type_query (gdk_drawable_get_type (), &q);
  return g_type_register_static_simple (gdk_drawable_get_type (), g_intern_static_string (name),
                                        q.class_size, nullptr, q.instance_size, nullptr, (GTypeFlags) 0);
}
extern "C" GType gdk_window_get_type (void)
{
  static gsize id = 0;
  if (g_once_init_enter (&id)) g_once_init_leave (&id, drawable_subtype ("GdkWindow"));
  return id;
}
extern "C" GType gdk_pixmap_get_type (void)
{
  static gsize id = 0;
  if (g_once_init_enter (&id)) g_once_init_leave (&id, drawable_subtype ("GdkPixmap"));
  return id;
}

GdkWindow *gtkqt_drawable_new (int kind, GtkWidget *widget)
{
  auto *d = (GdkWindow *) g_object_new (kind == GTKQT_DRAWABLE_PIXMAP ? gdk_pixmap_get_type () : gdk_window_get_type (), nullptr);
  d->kind = kind;
  d->widget = widget;
  d->depth = 24;
  return d;
}

cairo_surface_t *gtkqt_drawable_target (GdkDrawable *d)
{
  if (!d) return nullptr;
  if (d->surface) return d->surface;
  if (d->kind == GTKQT_DRAWABLE_WINDOW && d->qw)
    if (auto *b = dynamic_cast<GtkQtBackedWindow *> (d->qw)) return b->gdk_surface ();
  if (d->kind == GTKQT_DRAWABLE_WINDOW && d->widget && d->widget->priv && !d->widget->priv->destroyed) {
    if (d->widget->priv->paint_surface) return d->widget->priv->paint_surface;
    return gtkqt_canvas_surface (d->widget);   /* drawing outside expose: backing store */
  }
  return nullptr;
}

/* cairo leaves the unused top byte of RGB24 pixels undefined (pixmaps made
   from XPM data have 0 there), while Qt's Format_RGB32 needs 0xff: copy and
   set it, or Qt draws the pixels fully transparent */
QImage gtkqt_surface_image (cairo_surface_t *s)
{
  if (!s || cairo_surface_get_type (s) != CAIRO_SURFACE_TYPE_IMAGE) return QImage ();
  cairo_surface_flush (s);
  int w = cairo_image_surface_get_width (s), h = cairo_image_surface_get_height (s);
  bool opaque = cairo_image_surface_get_format (s) == CAIRO_FORMAT_RGB24;
  QImage img = QImage (cairo_image_surface_get_data (s), w, h, cairo_image_surface_get_stride (s),
                       opaque ? QImage::Format_RGB32 : QImage::Format_ARGB32_Premultiplied).copy ();
  if (opaque)
    for (int y = 0; y < h; y++) {
      auto *row = reinterpret_cast<quint32 *> (img.scanLine (y));
      for (int x = 0; x < w; x++) row[x] |= 0xff000000u;
    }
  return img;
}

static cairo_t *scratch_cr ()
{
  cairo_surface_t *s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, 1, 1);
  cairo_t *cr = cairo_create (s);
  cairo_surface_destroy (s);
  return cr;
}

extern "C" {

void gdk_drawable_get_size (GdkDrawable *d, gint *width, gint *height)
{
  int w = 0, h = 0;
  if (d) {
    if (d->kind == GTKQT_DRAWABLE_PIXMAP || (d->qw && d->width > 0)) { w = d->width; h = d->height; }
    else if (d->qw) { w = d->qw->width (); h = d->qw->height (); }
    else if (d->kind == GTKQT_DRAWABLE_ROOT) { w = gdk_screen_width (); h = gdk_screen_height (); }
    else if (d->widget) {
      QWidget *qw = d->widget->priv ? qobject_cast<QWidget *> (d->widget->priv->obj.data ()) : nullptr;
      if (qw) { w = qw->width (); h = qw->height (); }
    }
  }
  if (width) *width = w;
  if (height) *height = h;
}

gint gdk_drawable_get_depth (GdkDrawable *d) { return d ? d->depth : 24; }

void gdk_window_get_geometry (GdkWindow *window, gint *x, gint *y, gint *width, gint *height, gint *depth)
{
  if (x) *x = 0;
  if (y) *y = 0;
  QWidget *qw = window ? (window->qw ? window->qw : (window->widget ? gtkqt_qw (window->widget) : nullptr)) : nullptr;
  if (qw && !qw->isWindow ()) {
    if (x) *x = qw->x ();
    if (y) *y = qw->y ();
  }
  gdk_drawable_get_size (window, width, height);
  if (depth) *depth = 24;
}

void gdk_window_get_position (GdkWindow *window, gint *x, gint *y) { gdk_window_get_geometry (window, x, y, nullptr, nullptr, nullptr); }

gint gdk_window_get_origin (GdkWindow *window, gint *x, gint *y)
{
  QWidget *qw = window ? (window->qw ? window->qw : (window->widget ? gtkqt_qw (window->widget) : nullptr)) : nullptr;
  QPoint p = qw ? qw->mapToGlobal (QPoint (window->origin_x, window->origin_y)) : QPoint ();
  if (x) *x = p.x ();
  if (y) *y = p.y ();
  return qw != nullptr;
}

GdkWindow *gdk_window_get_pointer (GdkWindow *window, gint *x, gint *y, GdkModifierType *mask)
{
  QWidget *qw = window ? (window->qw ? window->qw : (window->widget ? gtkqt_qw (window->widget) : nullptr)) : nullptr;
  QPoint p = qw ? qw->mapFromGlobal (QCursor::pos ()) : QCursor::pos ();
  if (qw && window) p -= QPoint (window->origin_x, window->origin_y);
  if (x) *x = p.x ();
  if (y) *y = p.y ();
  if (mask) *mask = (GdkModifierType) gtkqt_qt_mods_to_gdk (QGuiApplication::queryKeyboardModifiers (), QGuiApplication::mouseButtons ());
  return window;
}

void gdk_window_get_user_data (GdkWindow *window, gpointer *data) { if (data) *data = window ? window->widget : nullptr; }

static QWidget *drawable_qwidget (GdkWindow *window)
{
  if (!window) return nullptr;
  if (window->qw) return window->qw;
  return window->widget ? gtkqt_qw (window->widget) : nullptr;
}

/* clear to the background (colour or back pixmap) without an expose event */
void gdk_window_clear_area (GdkWindow *window, gint x, gint y, gint width, gint height)
{
  cairo_surface_t *s = gtkqt_drawable_target (window);
  if (!s) return;
  int w, h;
  gdk_drawable_get_size (window, &w, &h);
  if (width <= 0) width = w - x;
  if (height <= 0) height = h - y;
  cairo_t *cr = cairo_create (s);
  cairo_rectangle (cr, x, y, width, height);
  if (window->back_pixmap && window->back_pixmap->surface) {
    cairo_set_source_surface (cr, window->back_pixmap->surface, 0, 0);
    cairo_pattern_set_extend (cairo_get_source (cr), CAIRO_EXTEND_REPEAT);
  } else if (window->has_background) {
    gdk_cairo_set_source_color (cr, &window->background);
  } else {
    QWidget *qw = drawable_qwidget (window);
    QColor c = qw ? qw->palette ().color (QPalette::Window) : QColor (Qt::white);
    cairo_set_source_rgb (cr, c.redF (), c.greenF (), c.blueF ());
  }
  cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);
  cairo_fill (cr);
  cairo_destroy (cr);
}
void gdk_window_clear (GdkWindow *window) { gdk_window_clear_area (window, 0, 0, 0, 0); }
/* ... with an expose event */
void gdk_window_clear_area_e (GdkWindow *window, gint x, gint y, gint width, gint height)
{
  if (QWidget *qw = drawable_qwidget (window)) qw->update (x, y, width > 0 ? width : qw->width (), height > 0 ? height : qw->height ());
}
void gdk_window_set_background (GdkWindow *window, const GdkColor *color)
{
  if (!window || !color) return;
  window->background = *color;
  window->has_background = true;
}
void gdk_window_set_back_pixmap (GdkWindow *window, GdkPixmap *pixmap, gboolean)
{
  if (!window) return;
  if (pixmap) g_object_ref (pixmap);
  if (window->back_pixmap) g_object_unref (window->back_pixmap);
  window->back_pixmap = pixmap;
}
/* (an offscreen window's pixels are its embedded widget's, which Qt paints
 * in place: no repaint of the embedder from inside its own expose) */
void gdk_window_process_updates (GdkWindow *window, gboolean)
{
  if (window && gdk_offscreen_window_get_surface (window)) return;
  if (QWidget *qw = drawable_qwidget (window)) qw->repaint ();
}
void gdk_window_process_all_updates (void) { QCoreApplication::processEvents (QEventLoop::ExcludeUserInputEvents); }
void gdk_window_raise (GdkWindow *window) { if (QWidget *qw = drawable_qwidget (window)) qw->window ()->raise (); }
GdkPixbuf *gdk_pixbuf_get_from_surface (cairo_surface_t *surface, gint src_x, gint src_y, gint width, gint height)
{
  if (!surface || width <= 0 || height <= 0) return nullptr;
  /* paint through cairo so any surface type (and bitmaps, A8) comes out as ARGB */
  cairo_surface_t *dst = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, width, height);
  cairo_t *cr = cairo_create (dst);
  if (cairo_surface_get_type (surface) == CAIRO_SURFACE_TYPE_IMAGE
      && cairo_image_surface_get_format (surface) == CAIRO_FORMAT_A8) {
    /* a bitmap: set bits black on white, as X draws a depth 1 pixmap */
    cairo_set_source_rgb (cr, 1, 1, 1);
    cairo_paint (cr);
    cairo_set_source_rgb (cr, 0, 0, 0);
    cairo_mask_surface (cr, surface, -src_x, -src_y);
  } else {
    cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface (cr, surface, -src_x, -src_y);
    cairo_paint (cr);
  }
  cairo_destroy (cr);
  QImage img = gtkqt_surface_image (dst);
  cairo_surface_destroy (dst);
  /* RGB24 sources have no alpha: keep the pixbuf opaque, as GDK does */
  bool opaque = cairo_surface_get_content (surface) == CAIRO_CONTENT_COLOR;
  if (opaque) img = img.convertToFormat (QImage::Format_RGB32);
  return gtkqt_pixbuf_from_image (img);
}

GdkPixbuf *gdk_pixbuf_get_from_drawable (GdkPixbuf *dest, GdkDrawable *src, GdkColormap *, int src_x, int src_y,
                                         int dest_x, int dest_y, int width, int height)
{
  cairo_surface_t *s = gtkqt_drawable_target (src);
  if (!s) {
    /* a window Qt paints: what is on screen, as GTK reads it */
    QWidget *qw = drawable_qwidget (src);
    if (!qw) return nullptr;
    if (width < 0) width = qw->width () - src_x;
    if (height < 0) height = qw->height () - src_y;
    if (width <= 0 || height <= 0) return nullptr;
    QImage img = qw->grab (QRect (src_x, src_y, width, height)).toImage ();
    if (img.size () != QSize (width, height)) img = img.scaled (width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    GdkPixbuf *pb = gtkqt_pixbuf_from_image (img.convertToFormat (QImage::Format_ARGB32));
    if (!pb || !dest) return pb;
    gdk_pixbuf_copy_area (pb, 0, 0, width, height, dest, dest_x, dest_y);
    g_object_unref (pb);
    return dest;
  }
  int sw = 0, sh = 0;
  gdk_drawable_get_size (src, &sw, &sh);
  if (width < 0) width = sw - src_x;
  if (height < 0) height = sh - src_y;
  GdkPixbuf *pb = gdk_pixbuf_get_from_surface (s, src_x, src_y, width, height);
  if (!pb || !dest) return pb;
  gdk_pixbuf_copy_area (pb, 0, 0, width, height, dest, dest_x, dest_y);
  g_object_unref (pb);
  return dest;
}
GdkPixbuf *gdk_pixbuf_get_from_window (GdkWindow *window, gint src_x, gint src_y, gint width, gint height)
{
  return gdk_pixbuf_get_from_drawable (nullptr, window, nullptr, src_x, src_y, 0, 0, width, height);
}

void gdk_window_lower (GdkWindow *window) { if (QWidget *qw = drawable_qwidget (window)) qw->window ()->lower (); }

GdkWindow *gdk_get_default_root_window (void)
{
  static GdkWindow *root = gtkqt_drawable_new (GTKQT_DRAWABLE_ROOT, nullptr);
  return root;
}

GdkPixmap *gdk_pixmap_new (GdkDrawable *, gint width, gint height, gint depth)
{
  GdkWindow *p = gtkqt_drawable_new (GTKQT_DRAWABLE_PIXMAP, nullptr);
  p->width = qMax (1, width);
  p->height = qMax (1, height);
  p->depth = depth < 0 ? 24 : depth;
  p->surface = cairo_image_surface_create (p->depth == 1 ? CAIRO_FORMAT_A8 : CAIRO_FORMAT_RGB24, p->width, p->height);
  return p;
}
GdkPixmap *gdk_pixmap_ref (GdkPixmap *pixmap) { return pixmap ? (GdkPixmap *) g_object_ref (pixmap) : nullptr; }
void gdk_pixmap_unref (GdkPixmap *pixmap) { if (pixmap) g_object_unref (pixmap); }

void gdk_cairo_set_source_pixmap (cairo_t *cr, GdkPixmap *pixmap, double x, double y)
{
  if (pixmap && pixmap->surface) cairo_set_source_surface (cr, pixmap->surface, x, y);
}

/* ======================================================================
 * GdkGC
 * ====================================================================== */
struct _GdkGC {
  GObject parent_instance;
  GdkGCValues v;
  GdkRectangle clip;
  bool has_clip;
  QVector<QRect> clip_rects;   /* gdk_gc_set_clip_region: the region's rectangles */
  QVector<double> dashes;
  double dash_offset;
};
typedef struct { GObjectClass parent_class; } GdkGCClass;
G_DEFINE_TYPE (GdkGC, gdk_gc, G_TYPE_OBJECT)
static void gdk_gc_init (GdkGC *gc)
{
  new (&gc->dashes) QVector<double> ();
  new (&gc->clip_rects) QVector<QRect> ();
  gc->v.function = GDK_COPY;
  gc->v.line_width = 0;
  gc->v.cap_style = GDK_CAP_BUTT;
  gc->v.join_style = GDK_JOIN_MITER;
  gc->v.background.red = gc->v.background.green = gc->v.background.blue = 0xffff;
  gc->v.background.pixel = 0xffffff;
  gc->v.graphics_exposures = TRUE;
}
static void gc_finalize (GObject *o)
{
  auto *gc = (GdkGC *) o;
  gc->dashes.~QVector<double> ();
  gc->clip_rects.~QVector<QRect> ();
  if (gc->v.tile) g_object_unref (gc->v.tile);
  if (gc->v.stipple) g_object_unref (gc->v.stipple);
  if (gc->v.clip_mask) g_object_unref (gc->v.clip_mask);
  G_OBJECT_CLASS (gdk_gc_parent_class)->finalize (o);
}
static void gdk_gc_class_init (GdkGCClass *klass) { G_OBJECT_CLASS (klass)->finalize = gc_finalize; }

static void set_pixmap_ref (GdkPixmap **slot, GdkPixmap *p)
{
  if (p) g_object_ref (p);
  if (*slot) g_object_unref (*slot);
  *slot = p;
}

GdkGC *gdk_gc_new (GdkDrawable *) { return (GdkGC *) g_object_new (gdk_gc_get_type (), nullptr); }

void gdk_gc_set_values (GdkGC *gc, GdkGCValues *values, GdkGCValuesMask mask)
{
  if (!gc || !values) return;
  if (mask & GDK_GC_FOREGROUND) gc->v.foreground = values->foreground;
  if (mask & GDK_GC_BACKGROUND) gc->v.background = values->background;
  if (mask & GDK_GC_FONT) gc->v.font = values->font;
  if (mask & GDK_GC_FUNCTION) gc->v.function = values->function;
  if (mask & GDK_GC_FILL) gc->v.fill = values->fill;
  if (mask & GDK_GC_TILE) set_pixmap_ref (&gc->v.tile, values->tile);
  if (mask & GDK_GC_STIPPLE) set_pixmap_ref (&gc->v.stipple, values->stipple);
  if (mask & GDK_GC_CLIP_MASK) set_pixmap_ref (&gc->v.clip_mask, values->clip_mask);
  if (mask & GDK_GC_SUBWINDOW) gc->v.subwindow_mode = values->subwindow_mode;
  if (mask & GDK_GC_TS_X_ORIGIN) gc->v.ts_x_origin = values->ts_x_origin;
  if (mask & GDK_GC_TS_Y_ORIGIN) gc->v.ts_y_origin = values->ts_y_origin;
  if (mask & GDK_GC_CLIP_X_ORIGIN) gc->v.clip_x_origin = values->clip_x_origin;
  if (mask & GDK_GC_CLIP_Y_ORIGIN) gc->v.clip_y_origin = values->clip_y_origin;
  if (mask & GDK_GC_EXPOSURES) gc->v.graphics_exposures = values->graphics_exposures;
  if (mask & GDK_GC_LINE_WIDTH) gc->v.line_width = values->line_width;
  if (mask & GDK_GC_LINE_STYLE) gc->v.line_style = values->line_style;
  if (mask & GDK_GC_CAP_STYLE) gc->v.cap_style = values->cap_style;
  if (mask & GDK_GC_JOIN_STYLE) gc->v.join_style = values->join_style;
}

GdkGC *gdk_gc_new_with_values (GdkDrawable *d, GdkGCValues *values, GdkGCValuesMask mask)
{
  GdkGC *gc = gdk_gc_new (d);
  gdk_gc_set_values (gc, values, mask);
  return gc;
}

void gdk_gc_get_values (GdkGC *gc, GdkGCValues *values) { if (gc && values) *values = gc->v; }
void gdk_gc_set_foreground (GdkGC *gc, const GdkColor *c) { if (gc && c) gc->v.foreground = *c; }
void gdk_gc_set_background (GdkGC *gc, const GdkColor *c) { if (gc && c) gc->v.background = *c; }
void gdk_gc_set_rgb_fg_color (GdkGC *gc, const GdkColor *c) { gdk_gc_set_foreground (gc, c); }
void gdk_gc_set_rgb_bg_color (GdkGC *gc, const GdkColor *c) { gdk_gc_set_background (gc, c); }
void gdk_gc_set_font (GdkGC *gc, GdkFont *font) { if (gc) gc->v.font = font; }
void gdk_gc_set_function (GdkGC *gc, GdkFunction f) { if (gc) gc->v.function = f; }
void gdk_gc_set_fill (GdkGC *gc, GdkFill fill) { if (gc) gc->v.fill = fill; }
void gdk_gc_set_tile (GdkGC *gc, GdkPixmap *tile) { if (gc) set_pixmap_ref (&gc->v.tile, tile); }
void gdk_gc_set_stipple (GdkGC *gc, GdkPixmap *stipple) { if (gc) set_pixmap_ref (&gc->v.stipple, stipple); }
void gdk_gc_set_ts_origin (GdkGC *gc, gint x, gint y) { if (gc) { gc->v.ts_x_origin = x; gc->v.ts_y_origin = y; } }
void gdk_gc_set_clip_origin (GdkGC *gc, gint x, gint y) { if (gc) { gc->v.clip_x_origin = x; gc->v.clip_y_origin = y; } }
void gdk_gc_set_clip_mask (GdkGC *gc, GdkBitmap *mask) { if (gc) set_pixmap_ref (&gc->v.clip_mask, mask); }
void gdk_gc_set_clip_rectangle (GdkGC *gc, const GdkRectangle *r)
{
  if (!gc) return;
  gc->has_clip = r != nullptr;
  gc->clip_rects.clear ();
  if (r) gc->clip = *r;
}
void gdk_gc_set_subwindow (GdkGC *gc, GdkSubwindowMode mode) { if (gc) gc->v.subwindow_mode = mode; }
void gdk_gc_set_exposures (GdkGC *gc, gboolean e) { if (gc) gc->v.graphics_exposures = e; }
void gdk_gc_set_line_attributes (GdkGC *gc, gint line_width, GdkLineStyle line_style, GdkCapStyle cap_style, GdkJoinStyle join_style)
{
  if (!gc) return;
  gc->v.line_width = line_width;
  gc->v.line_style = line_style;
  gc->v.cap_style = cap_style;
  gc->v.join_style = join_style;
}
void gdk_gc_set_dashes (GdkGC *gc, gint dash_offset, gint8 dash_list[], gint n)
{
  if (!gc) return;
  gc->dashes.clear ();
  for (int i = 0; i < n; i++) gc->dashes << (double) (guint8) dash_list[i];
  gc->dash_offset = dash_offset;
}
void gdk_gc_copy (GdkGC *dst, GdkGC *src)
{
  if (!dst || !src) return;
  gdk_gc_set_values (dst, &src->v, (GdkGCValuesMask) 0x3ffff);
  dst->clip = src->clip;
  dst->has_clip = src->has_clip;
  dst->clip_rects = src->clip_rects;
  dst->dashes = src->dashes;
  dst->dash_offset = src->dash_offset;
}
GdkGC *gdk_gc_ref (GdkGC *gc) { return gc ? (GdkGC *) g_object_ref (gc) : nullptr; }
void gdk_gc_unref (GdkGC *gc) { if (gc) g_object_unref (gc); }

} /* extern "C" */

/* A cairo context on the drawable, set up from the GC (or nullptr when the
 * drawable cannot be drawn on right now). */
static cairo_t *gc_cairo (GdkDrawable *d, GdkGC *gc, bool for_lines)
{
  cairo_surface_t *target = gtkqt_drawable_target (d);
  if (!target) return nullptr;
  cairo_t *cr = cairo_create (target);
  if (!gc) return cr;
  if (gc->has_clip) {
    if (gc->clip_rects.isEmpty ())
      cairo_rectangle (cr, gc->clip.x + gc->v.clip_x_origin, gc->clip.y + gc->v.clip_y_origin, gc->clip.width, gc->clip.height);
    for (const QRect &r : gc->clip_rects)
      cairo_rectangle (cr, r.x () + gc->v.clip_x_origin, r.y () + gc->v.clip_y_origin, r.width (), r.height ());
    cairo_clip (cr);
  }
  const GdkColor &c = gc->v.foreground;
  cairo_set_source_rgb (cr, c.red / 65535.0, c.green / 65535.0, c.blue / 65535.0);
  switch (gc->v.function) {
  case GDK_XOR: case GDK_INVERT: case GDK_EQUIV:
    if (gc->v.function == GDK_INVERT) cairo_set_source_rgb (cr, 1, 1, 1);
    cairo_set_operator (cr, CAIRO_OPERATOR_DIFFERENCE);
    break;
  case GDK_CLEAR: cairo_set_source_rgb (cr, 0, 0, 0); break;
  case GDK_SET: cairo_set_source_rgb (cr, 1, 1, 1); break;
  case GDK_NOOP: cairo_set_operator (cr, CAIRO_OPERATOR_DEST); break;
  default: break;
  }
  if (gc->v.fill == GDK_TILED && gc->v.tile && gc->v.tile->surface) {
    cairo_set_source_surface (cr, gc->v.tile->surface, gc->v.ts_x_origin, gc->v.ts_y_origin);
    cairo_pattern_set_extend (cairo_get_source (cr), CAIRO_EXTEND_REPEAT);
  }
  if (for_lines) {
    cairo_set_line_width (cr, gc->v.line_width > 0 ? gc->v.line_width : 1);
    cairo_set_line_cap (cr, gc->v.cap_style == GDK_CAP_ROUND ? CAIRO_LINE_CAP_ROUND
                          : gc->v.cap_style == GDK_CAP_PROJECTING ? CAIRO_LINE_CAP_SQUARE : CAIRO_LINE_CAP_BUTT);
    cairo_set_line_join (cr, gc->v.join_style == GDK_JOIN_ROUND ? CAIRO_LINE_JOIN_ROUND
                           : gc->v.join_style == GDK_JOIN_BEVEL ? CAIRO_LINE_JOIN_BEVEL : CAIRO_LINE_JOIN_MITER);
    if (gc->v.line_style != GDK_LINE_SOLID) {
      static const double dflt[] = { 4, 4 };
      if (gc->dashes.isEmpty ()) cairo_set_dash (cr, dflt, 2, 0);
      else cairo_set_dash (cr, gc->dashes.constData (), gc->dashes.size (), gc->dash_offset);
    }
  }
  cairo_set_antialias (cr, CAIRO_ANTIALIAS_NONE);
  return cr;
}

/* X pixel convention: a 1-pixel line through pixel centres */
static double lo (GdkGC *gc) { int w = gc && gc->v.line_width > 0 ? gc->v.line_width : 1; return (w % 2) ? 0.5 : 0.0; }

extern "C" {

/* GTK 1/2's reference counting, destruction, timeouts and idles as
 * functions: programs pass them as callbacks (see gtkqt-compat.h). The
 * library is compiled at API 3, where gtk.h does not declare them, so the
 * shared build exports them here */
#ifdef GTKQT_EXPORT_API
#pragma GCC visibility push(default)
#endif
GtkWidget *gtk_widget_ref (GtkWidget *widget) { return widget ? (GtkWidget *) g_object_ref (widget) : nullptr; }
void gtk_widget_unref (GtkWidget *widget) { if (widget) g_object_unref (widget); }
gpointer gtk_object_ref (gpointer object) { return object ? g_object_ref (object) : nullptr; }
void gtk_object_unref (gpointer object) { if (object) g_object_unref (object); }
void gtk_object_sink (gpointer object) { if (object) { g_object_ref_sink (object); g_object_unref (object); } }
/* widgets as GTK destroys them; other objects (canvas items) are disposed,
 * which emits their "destroy" */
void gtk_object_destroy (gpointer object)
{
  if (!object) return;
  if (GTK_IS_WIDGET (object)) gtk_widget_destroy (GTK_WIDGET (object));
  else if (G_IS_OBJECT (object)) g_object_run_dispose (G_OBJECT (object));
}
guint gtk_timeout_add (guint32 interval, GSourceFunc function, gpointer data) { return g_timeout_add (interval, function, data); }
void gtk_timeout_remove (guint id) { g_source_remove (id); }
guint gtk_idle_add (GSourceFunc function, gpointer data) { return g_idle_add (function, data); }
void gtk_idle_remove (guint id) { g_source_remove (id); }
#ifdef GTKQT_EXPORT_API
#pragma GCC visibility pop
#endif

} /* extern "C" */

extern "C" {

void gdk_draw_point (GdkDrawable *d, GdkGC *gc, gint x, gint y)
{
  if (cairo_t *cr = gc_cairo (d, gc, false)) { cairo_rectangle (cr, x, y, 1, 1); cairo_fill (cr); cairo_destroy (cr); }
}

void gdk_draw_points (GdkDrawable *d, GdkGC *gc, const GdkPoint *pts, gint n)
{
  if (cairo_t *cr = gc_cairo (d, gc, false)) {
    for (int i = 0; i < n; i++) cairo_rectangle (cr, pts[i].x, pts[i].y, 1, 1);
    cairo_fill (cr);
    cairo_destroy (cr);
  }
}

void gdk_draw_line (GdkDrawable *d, GdkGC *gc, gint x1, gint y1, gint x2, gint y2)
{
  if (cairo_t *cr = gc_cairo (d, gc, true)) {
    double o = lo (gc);
    if (x1 == x2 && y1 == y2) { cairo_rectangle (cr, x1, y1, 1, 1); cairo_fill (cr); }
    else {
      cairo_move_to (cr, x1 + o, y1 + o);
      cairo_line_to (cr, x2 + o, y2 + o);
      cairo_stroke (cr);
    }
    cairo_destroy (cr);
  }
}

void gdk_draw_lines (GdkDrawable *d, GdkGC *gc, const GdkPoint *pts, gint n)
{
  if (n < 2) return;
  if (cairo_t *cr = gc_cairo (d, gc, true)) {
    double o = lo (gc);
    cairo_move_to (cr, pts[0].x + o, pts[0].y + o);
    for (int i = 1; i < n; i++) cairo_line_to (cr, pts[i].x + o, pts[i].y + o);
    cairo_stroke (cr);
    cairo_destroy (cr);
  }
}

void gdk_draw_segments (GdkDrawable *d, GdkGC *gc, const GdkSegment *segs, gint n)
{
  for (int i = 0; i < n; i++) gdk_draw_line (d, gc, segs[i].x1, segs[i].y1, segs[i].x2, segs[i].y2);
}

void gdk_draw_rectangle (GdkDrawable *d, GdkGC *gc, gboolean filled, gint x, gint y, gint width, gint height)
{
  int dw, dh;
  if (width < 0 || height < 0) {
    gdk_drawable_get_size (d, &dw, &dh);
    if (width < 0) width = dw;
    if (height < 0) height = dh;
  }
  if (cairo_t *cr = gc_cairo (d, gc, !filled)) {
    if (filled) { cairo_rectangle (cr, x, y, width, height); cairo_fill (cr); }
    else { double o = lo (gc); cairo_rectangle (cr, x + o, y + o, width, height); cairo_stroke (cr); }
    cairo_destroy (cr);
  }
}

void gdk_draw_arc (GdkDrawable *d, GdkGC *gc, gboolean filled, gint x, gint y, gint width, gint height, gint angle1, gint angle2)
{
  if (width <= 0 || height <= 0) return;
  if (cairo_t *cr = gc_cairo (d, gc, !filled)) {
    cairo_set_antialias (cr, CAIRO_ANTIALIAS_DEFAULT);
    double o = filled ? 0 : lo (gc);
    double a1 = -angle1 / 64.0 * M_PI / 180.0, a2 = -(angle1 + angle2) / 64.0 * M_PI / 180.0;
    cairo_save (cr);
    cairo_translate (cr, x + o + width / 2.0, y + o + height / 2.0);
    cairo_scale (cr, width / 2.0, height / 2.0);
    if (filled) cairo_move_to (cr, 0, 0);
    if (angle2 >= 0) cairo_arc_negative (cr, 0, 0, 1, a1, a2);
    else cairo_arc (cr, 0, 0, 1, a1, a2);
    if (filled) cairo_close_path (cr);
    cairo_restore (cr);
    if (filled) cairo_fill (cr); else cairo_stroke (cr);
    cairo_destroy (cr);
  }
}

void gdk_draw_polygon (GdkDrawable *d, GdkGC *gc, gboolean filled, const GdkPoint *pts, gint n)
{
  if (n < 2) return;
  if (cairo_t *cr = gc_cairo (d, gc, !filled)) {
    double o = filled ? 0 : lo (gc);
    cairo_move_to (cr, pts[0].x + o, pts[0].y + o);
    for (int i = 1; i < n; i++) cairo_line_to (cr, pts[i].x + o, pts[i].y + o);
    cairo_close_path (cr);
    if (filled) cairo_fill (cr); else cairo_stroke (cr);
    cairo_destroy (cr);
  }
}

void gdk_draw_drawable (GdkDrawable *d, GdkGC *gc, GdkDrawable *src, gint xsrc, gint ysrc, gint xdest, gint ydest, gint width, gint height)
{
  cairo_surface_t *s = gtkqt_drawable_target (src);
  if (!s) return;
  int sw, sh;
  gdk_drawable_get_size (src, &sw, &sh);
  if (width < 0) width = sw - xsrc;
  if (height < 0) height = sh - ysrc;
  if (cairo_t *cr = gc_cairo (d, gc, false)) {
    cairo_set_operator (cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface (cr, s, xdest - xsrc, ydest - ysrc);
    cairo_rectangle (cr, xdest, ydest, width, height);
    cairo_fill (cr);
    cairo_destroy (cr);
  }
}

void gdk_draw_pixbuf (GdkDrawable *d, GdkGC *gc, const GdkPixbuf *pixbuf, gint src_x, gint src_y, gint dest_x, gint dest_y,
                      gint width, gint height, gint, gint, gint)
{
  if (!pixbuf) return;
  if (width < 0) width = gdk_pixbuf_get_width (pixbuf) - src_x;
  if (height < 0) height = gdk_pixbuf_get_height (pixbuf) - src_y;
  if (cairo_t *cr = gc_cairo (d, gc, false)) {
    gdk_cairo_set_source_pixbuf (cr, pixbuf, dest_x - src_x, dest_y - src_y);
    cairo_rectangle (cr, dest_x, dest_y, width, height);
    cairo_fill (cr);
    cairo_destroy (cr);
  }
}

void gdk_draw_layout_with_colors (GdkDrawable *d, GdkGC *gc, gint x, gint y, PangoLayout *layout,
                                  const GdkColor *fg, const GdkColor *bg)
{
  if (cairo_t *cr = gc_cairo (d, gc, false)) {
    cairo_set_antialias (cr, CAIRO_ANTIALIAS_DEFAULT);
    if (bg) {
      int w, h;
      pango_layout_get_pixel_size (layout, &w, &h);
      cairo_set_source_rgb (cr, bg->red / 65535.0, bg->green / 65535.0, bg->blue / 65535.0);
      cairo_rectangle (cr, x, y, w, h);
      cairo_fill (cr);
    }
    if (fg) cairo_set_source_rgb (cr, fg->red / 65535.0, fg->green / 65535.0, fg->blue / 65535.0);
    else if (gc) cairo_set_source_rgb (cr, gc->v.foreground.red / 65535.0, gc->v.foreground.green / 65535.0, gc->v.foreground.blue / 65535.0);
    cairo_move_to (cr, x, y);
    pango_cairo_show_layout (cr, layout);
    cairo_destroy (cr);
  }
}

void gdk_draw_layout (GdkDrawable *d, GdkGC *gc, gint x, gint y, PangoLayout *layout)
{
  gdk_draw_layout_with_colors (d, gc, x, y, layout, nullptr, nullptr);
}

void gdk_draw_layout_line (GdkDrawable *d, GdkGC *gc, gint x, gint y, PangoLayoutLine *line)
{
  if (cairo_t *cr = gc_cairo (d, gc, false)) {
    cairo_set_antialias (cr, CAIRO_ANTIALIAS_DEFAULT);
    cairo_move_to (cr, x, y);
    pango_cairo_show_layout_line (cr, line);
    cairo_destroy (cr);
  }
}

/* ======================================================================
 * Atoms
 * ====================================================================== */
static QList<QByteArray> &atom_names ()
{
  static QList<QByteArray> names = [] {
    QList<QByteArray> n (70);
    /* X's predefined atoms keep their numbers (XA_WM_NAME is 39 ...);
     * GDK's CLIPBOARD is the first one after them */
    static const char *const predefined[] = {
      "PRIMARY", "SECONDARY", "ARC", "ATOM", "BITMAP", "CARDINAL", "COLORMAP", "CURSOR", "CUT_BUFFER0", "CUT_BUFFER1", "CUT_BUFFER2", "CUT_BUFFER3", "CUT_BUFFER4", "CUT_BUFFER5", "CUT_BUFFER6", "CUT_BUFFER7", "DRAWABLE", "FONT", "INTEGER", "PIXMAP", "POINT", "RECTANGLE", "RESOURCE_MANAGER", "RGB_COLOR_MAP", "RGB_BEST_MAP", "RGB_BLUE_MAP", "RGB_DEFAULT_MAP", "RGB_GRAY_MAP", "RGB_GREEN_MAP", "RGB_RED_MAP", "STRING", "VISUALID", "WINDOW", "WM_COMMAND", "WM_HINTS", "WM_CLIENT_MACHINE", "WM_ICON_NAME", "WM_ICON_SIZE", "WM_NAME", "WM_NORMAL_HINTS", "WM_SIZE_HINTS", "WM_ZOOM_HINTS", "MIN_SPACE", "NORM_SPACE", "MAX_SPACE", "END_SPACE", "SUPERSCRIPT_X", "SUPERSCRIPT_Y", "SUBSCRIPT_X", "SUBSCRIPT_Y", "UNDERLINE_POSITION", "UNDERLINE_THICKNESS", "STRIKEOUT_ASCENT", "STRIKEOUT_DESCENT", "ITALIC_ANGLE", "X_HEIGHT", "QUAD_WIDTH", "WEIGHT", "POINT_SIZE", "RESOLUTION", "COPYRIGHT", "NOTICE", "FONT_NAME", "FAMILY_NAME", "FULL_NAME", "CAP_HEIGHT", "WM_CLASS", "WM_TRANSIENT_FOR" };
    for (int i = 0; i < 68; i++) n[i + 1] = predefined[i];
    n[69] = "CLIPBOARD";
    return n;
  } ();
  return names;
}

GdkAtom gdk_atom_intern (const gchar *name, gboolean)
{
  if (!name) return GDK_NONE;
  QList<QByteArray> &n = atom_names ();
  int i = n.indexOf (QByteArray (name));
  if (i <= 0) { n << QByteArray (name); i = n.size () - 1; }
  return _GDK_MAKE_ATOM (i);
}
GdkAtom gdk_atom_intern_static_string (const gchar *name) { return gdk_atom_intern (name, FALSE); }
gchar *gdk_atom_name (GdkAtom atom)
{
  int i = GPOINTER_TO_INT (atom);
  QList<QByteArray> &n = atom_names ();
  return g_strdup (i > 0 && i < n.size () ? n[i].constData () : "NONE");
}

/* ======================================================================
 * Colormaps and visuals (TrueColor)
 * ====================================================================== */
static GdkVisual system_visual = { GDK_VISUAL_TRUE_COLOR, 24, G_BYTE_ORDER == G_LITTLE_ENDIAN ? GDK_LSB_FIRST : GDK_MSB_FIRST,
                                   256, 8, 0xff0000, 16, 8, 0x00ff00, 8, 8, 0x0000ff, 0, 8 };
static GdkColormap system_colormap = { 0, nullptr };

GdkColormap *gdk_colormap_get_system (void) { return &system_colormap; }
GdkVisual *gdk_visual_get_system (void) { return &system_visual; }
GdkColormap *gdk_colormap_new (GdkVisual *, gboolean) { return &system_colormap; }
GdkColormap *gdk_colormap_ref (GdkColormap *cmap) { return cmap; }
void gdk_colormap_unref (GdkColormap *) {}
GdkColormap *gdk_drawable_get_colormap (GdkDrawable *) { return &system_colormap; }

gboolean gdk_colormap_alloc_color (GdkColormap *, GdkColor *c, gboolean, gboolean)
{
  if (!c) return FALSE;
  c->pixel = ((c->red >> 8) << 16) | ((c->green >> 8) << 8) | (c->blue >> 8);
  return TRUE;
}
gint gdk_colormap_alloc_colors (GdkColormap *cm, GdkColor *colors, gint n, gboolean w, gboolean b, gboolean *success)
{
  for (int i = 0; i < n; i++) {
    gdk_colormap_alloc_color (cm, &colors[i], w, b);
    if (success) success[i] = TRUE;
  }
  return 0;
}
void gdk_colormap_free_colors (GdkColormap *, const GdkColor *, gint) {}
void gdk_colormap_query_color (GdkColormap *, gulong pixel, GdkColor *r)
{
  if (!r) return;
  r->pixel = pixel;
  r->red = ((pixel >> 16) & 0xff) * 257;
  r->green = ((pixel >> 8) & 0xff) * 257;
  r->blue = (pixel & 0xff) * 257;
}
gboolean gdk_color_alloc (GdkColormap *cm, GdkColor *c) { return gdk_colormap_alloc_color (cm, c, FALSE, TRUE); }
gboolean gdk_color_white (GdkColormap *cm, GdkColor *c) { if (!c) return FALSE; c->red = c->green = c->blue = 0xffff; return gdk_color_alloc (cm, c); }
gboolean gdk_color_black (GdkColormap *cm, GdkColor *c) { if (!c) return FALSE; c->red = c->green = c->blue = 0; return gdk_color_alloc (cm, c); }
GdkColor *gdk_color_copy (const GdkColor *c) { return c ? (GdkColor *) g_memdup2 (c, sizeof (GdkColor)) : nullptr; }
void gdk_color_free (GdkColor *c) { g_free (c); }
gboolean gdk_color_equal (const GdkColor *a, const GdkColor *b) { return a->red == b->red && a->green == b->green && a->blue == b->blue; }
gchar *gdk_color_to_string (const GdkColor *c) { return g_strdup_printf ("#%04x%04x%04x", c->red, c->green, c->blue); }
GType gdk_color_get_type (void)
{
  static GType t = 0;
  if (!t) t = g_boxed_type_register_static ("GdkColor", (GBoxedCopyFunc) gdk_color_copy, (GBoxedFreeFunc) gdk_color_free);
  return t;
}

} /* extern "C" */

/* ======================================================================
 * Pango <-> QFont, Pango contexts for widgets
 * ====================================================================== */
QFont gtkqt_font_from_pango (const PangoFontDescription *desc)
{
  QFont f = QApplication::font ();
  if (!desc) return f;
  if (const char *fam = pango_font_description_get_family (desc)) {
    QStringList fams;
    for (const QString &s : QString::fromUtf8 (fam).split (',', Qt::SkipEmptyParts)) {
      QString t = s.trimmed ();
      fams << (t.compare ("Monospace", Qt::CaseInsensitive) == 0 ? QFontDatabase::systemFont (QFontDatabase::FixedFont).family ()
               : t.compare ("Sans", Qt::CaseInsensitive) == 0 ? QFontDatabase::systemFont (QFontDatabase::GeneralFont).family ()
               : t);
    }
    if (!fams.isEmpty ()) f.setFamilies (fams);
    if (fams.size () == 1 && QString::fromUtf8 (fam).trimmed ().compare ("Monospace", Qt::CaseInsensitive) == 0)
      f.setStyleHint (QFont::Monospace);
  }
  PangoFontMask set = pango_font_description_get_set_fields (desc);
  if (set & PANGO_FONT_MASK_SIZE) {
    double size = pango_font_description_get_size (desc) / (double) PANGO_SCALE;
    if (size > 0) {
      if (pango_font_description_get_size_is_absolute (desc)) f.setPixelSize (qMax (1, (int) std::lround (size)));
      else f.setPointSizeF (size);
    }
  }
  if (set & PANGO_FONT_MASK_WEIGHT) f.setWeight ((QFont::Weight) qBound (100, (int) pango_font_description_get_weight (desc), 900));
  if (set & PANGO_FONT_MASK_STYLE) {
    PangoStyle st = pango_font_description_get_style (desc);
    f.setStyle (st == PANGO_STYLE_ITALIC ? QFont::StyleItalic : st == PANGO_STYLE_OBLIQUE ? QFont::StyleOblique : QFont::StyleNormal);
  }
  return f;
}

PangoFontDescription *gtkqt_pango_from_font (const QFont &f)
{
  PangoFontDescription *d = pango_font_description_new ();
  pango_font_description_set_family (d, f.families ().join (',').toUtf8 ().constData ());
  if (f.pointSizeF () > 0) pango_font_description_set_size (d, (gint) std::lround (f.pointSizeF () * PANGO_SCALE));
  else if (f.pixelSize () > 0) pango_font_description_set_absolute_size (d, f.pixelSize () * PANGO_SCALE);
  pango_font_description_set_weight (d, (PangoWeight) qBound (100, (int) f.weight (), 1000));
  pango_font_description_set_style (d, f.style () == QFont::StyleItalic ? PANGO_STYLE_ITALIC
                                       : f.style () == QFont::StyleOblique ? PANGO_STYLE_OBLIQUE : PANGO_STYLE_NORMAL);
  return d;
}

static double screen_dpi ()
{
  gtkqt_ensure_app ();
  QScreen *s = QGuiApplication::primaryScreen ();
  return s ? s->logicalDotsPerInchY () : 96.0;
}

static PangoContext *new_pango_context (const PangoFontDescription *desc)
{
  PangoContext *ctx = pango_font_map_create_context (pango_cairo_font_map_get_default ());
  pango_cairo_context_set_resolution (ctx, screen_dpi ());
  if (desc) pango_context_set_font_description (ctx, desc);
  pango_context_set_language (ctx, pango_language_get_default ());
  return ctx;
}

/* ======================================================================
 * GtkStyle
 * ====================================================================== */
G_DEFINE_TYPE (GtkStyle, gtk_style, G_TYPE_OBJECT)
static void gtk_style_init (GtkStyle *) {}

static GdkColor gdk_from_q (const QColor &q)
{
  GdkColor c;
  c.red = q.red () * 257; c.green = q.green () * 257; c.blue = q.blue () * 257;
  c.pixel = (q.red () << 16) | (q.green () << 8) | q.blue ();
  return c;
}

static void style_make_gcs (GtkStyle *s)
{
  GdkColor *sets[] = { s->fg, s->bg, s->light, s->dark, s->mid, s->text, s->base, s->text_aa };
  GdkGC **gcs[] = { s->fg_gc, s->bg_gc, s->light_gc, s->dark_gc, s->mid_gc, s->text_gc, s->base_gc, s->text_aa_gc };
  for (int k = 0; k < 8; k++)
    for (int i = 0; i < 5; i++) {
      if (!gcs[k][i]) gcs[k][i] = gdk_gc_new (nullptr);
      gdk_gc_set_foreground (gcs[k][i], &sets[k][i]);
      gdk_gc_set_background (gcs[k][i], &s->bg[i]);
    }
  if (!s->black_gc) s->black_gc = gdk_gc_new (nullptr);
  if (!s->white_gc) s->white_gc = gdk_gc_new (nullptr);
  gdk_gc_set_foreground (s->black_gc, &s->black);
  gdk_gc_set_foreground (s->white_gc, &s->white);
}

static void style_fill (GtkStyle *s, const QPalette &p, const QFont &font)
{
  struct { QPalette::ColorGroup g; bool selected, prelight, active; } st[5] = {
    { QPalette::Active, false, false, false }, { QPalette::Active, false, false, true },
    { QPalette::Active, false, true, false }, { QPalette::Active, true, false, false },
    { QPalette::Disabled, false, false, false } };
  for (int i = 0; i < 5; i++) {
    QPalette::ColorGroup g = st[i].g;
    QColor bg = p.color (g, QPalette::Window), fg = p.color (g, QPalette::WindowText);
    QColor base = p.color (g, QPalette::Base), text = p.color (g, QPalette::Text);
    if (st[i].selected) { bg = base = p.color (QPalette::Active, QPalette::Highlight); fg = text = p.color (QPalette::Active, QPalette::HighlightedText); }
    if (st[i].active) { bg = p.color (QPalette::Active, QPalette::Button).darker (110); base = p.color (QPalette::Inactive, QPalette::Highlight); text = p.color (QPalette::Inactive, QPalette::HighlightedText); }
    if (st[i].prelight) bg = p.color (QPalette::Active, QPalette::Button).lighter (110);
    s->fg[i] = gdk_from_q (fg);
    s->bg[i] = gdk_from_q (bg);
    s->base[i] = gdk_from_q (base);
    s->text[i] = gdk_from_q (text);
    s->light[i] = gdk_from_q (p.color (g, QPalette::Light));
    s->dark[i] = gdk_from_q (p.color (g, QPalette::Dark));
    s->mid[i] = gdk_from_q (p.color (g, QPalette::Mid));
    QColor aa ((text.red () + base.red ()) / 2, (text.green () + base.green ()) / 2, (text.blue () + base.blue ()) / 2);
    s->text_aa[i] = gdk_from_q (aa);
  }
  s->black = gdk_from_q (Qt::black);
  s->white = gdk_from_q (Qt::white);
  if (s->font_desc) pango_font_description_free (s->font_desc);
  s->font_desc = gtkqt_pango_from_font (font);
  s->xthickness = s->ythickness = 2;
  style_make_gcs (s);
}

static void style_finalize (GObject *o)
{
  auto *s = GTK_STYLE (o);
  if (s->font_desc) pango_font_description_free (s->font_desc);
  GdkGC **gcs[] = { s->fg_gc, s->bg_gc, s->light_gc, s->dark_gc, s->mid_gc, s->text_gc, s->base_gc, s->text_aa_gc };
  for (auto &set : gcs)
    for (int i = 0; i < 5; i++) if (set[i]) g_object_unref (set[i]);
  if (s->black_gc) g_object_unref (s->black_gc);
  if (s->white_gc) g_object_unref (s->white_gc);
  for (int i = 0; i < 5; i++) if (s->bg_pixmap[i]) g_object_unref (s->bg_pixmap[i]);
  G_OBJECT_CLASS (gtk_style_parent_class)->finalize (o);
}
static void gtk_style_class_init (GtkStyleClass *klass) { G_OBJECT_CLASS (klass)->finalize = style_finalize; }

GtkStyle *gtkqt_default_style_ref (void)
{
  static GtkStyle *def = nullptr;
  if (!def) {
    gtkqt_ensure_app ();
    def = (GtkStyle *) g_object_new (gtk_style_get_type (), nullptr);
    style_fill (def, QApplication::palette (), QApplication::font ());
  }
  return (GtkStyle *) g_object_ref (def);
}

/* the widget's own style object (copied from the shared one on first change) */
static GtkStyle *own_style (GtkWidget *w)
{
  if (!w->style || G_OBJECT (w->style)->ref_count > 1 || !g_object_get_data (G_OBJECT (w), "gtkqt-own-style")) {
    GtkStyle *s = w->style ? gtk_style_copy (w->style) : gtkqt_default_style_ref ();
    if (w->style) g_object_unref (w->style);
    w->style = s;
    g_object_set_data (G_OBJECT (w), "gtkqt-own-style", GINT_TO_POINTER (1));
  }
  return w->style;
}

static void apply_style_color (GtkWidget *w, QPalette::ColorRole role, GtkStateType state, const GdkColor *c)
{
  QWidget *qw = gtkqt_qw (w);
  if (!qw) return;
  QPalette p = qw->palette ();
  QColor q = c ? QColor (c->red >> 8, c->green >> 8, c->blue >> 8) : QApplication::palette ().color (role);
  if (state == GTK_STATE_INSENSITIVE) p.setColor (QPalette::Disabled, role, q);
  else if (state == GTK_STATE_SELECTED) {
    QPalette::ColorRole hr = role == QPalette::Base || role == QPalette::Window ? QPalette::Highlight : QPalette::HighlightedText;
    p.setColor (QPalette::Active, hr, q);
    p.setColor (QPalette::Disabled, hr, q);
    /* the unfocused selection is base/text[ACTIVE] when the style gives one */
    if (!qw->property (hr == QPalette::Highlight ? "_gtkqt_active_hl" : "_gtkqt_active_ht").toBool ()) p.setColor (QPalette::Inactive, hr, q);
  } else if (state == GTK_STATE_ACTIVE && (role == QPalette::Base || role == QPalette::Text)) {
    QPalette::ColorRole hr = role == QPalette::Base ? QPalette::Highlight : QPalette::HighlightedText;
    const char *key = hr == QPalette::Highlight ? "_gtkqt_active_hl" : "_gtkqt_active_ht";
    qw->setProperty (key, c != nullptr);
    p.setColor (QPalette::Inactive, hr, c ? q : p.color (QPalette::Active, hr));
  }
  else if (state == GTK_STATE_NORMAL) { p.setColor (QPalette::Active, role, q); p.setColor (QPalette::Inactive, role, q); }
  /* buttons and combo boxes draw with the Button roles */
  if ((role == QPalette::Window || role == QPalette::WindowText) &&
      (qobject_cast<QAbstractButton *> (qw) || qobject_cast<QComboBox *> (qw))) {
    QPalette::ColorRole br = role == QPalette::Window ? QPalette::Button : QPalette::ButtonText;
    QColor bq = c ? q : QApplication::palette ().color (br);
    if (state == GTK_STATE_INSENSITIVE) p.setColor (QPalette::Disabled, br, bq);
    else if (state == GTK_STATE_NORMAL) { p.setColor (QPalette::Active, br, bq); p.setColor (QPalette::Inactive, br, bq); }
  }
  qw->setPalette (p);
  if (auto *a = qobject_cast<QAbstractScrollArea *> (qw)) a->viewport ()->setPalette (p);
}

extern "C" {

GtkStyle *gtk_style_new (void) { return gtkqt_default_style_ref (); }

GtkStyle *gtk_style_copy (GtkStyle *src)
{
  auto *s = (GtkStyle *) g_object_new (gtk_style_get_type (), nullptr);
  if (!src) { style_fill (s, QApplication::palette (), QApplication::font ()); return s; }
  memcpy (s->fg, src->fg, sizeof s->fg); memcpy (s->bg, src->bg, sizeof s->bg);
  memcpy (s->light, src->light, sizeof s->light); memcpy (s->dark, src->dark, sizeof s->dark);
  memcpy (s->mid, src->mid, sizeof s->mid); memcpy (s->text, src->text, sizeof s->text);
  memcpy (s->base, src->base, sizeof s->base); memcpy (s->text_aa, src->text_aa, sizeof s->text_aa);
  s->black = src->black; s->white = src->white;
  s->font_desc = src->font_desc ? pango_font_description_copy (src->font_desc) : nullptr;
  s->xthickness = src->xthickness; s->ythickness = src->ythickness;
  s->font = src->font;
  style_make_gcs (s);
  return s;
}

GtkStyle *gtk_style_ref (GtkStyle *style) { return style ? (GtkStyle *) g_object_ref (style) : nullptr; }
void gtk_style_unref (GtkStyle *style) { if (style) g_object_unref (style); }
GtkStyle *gtk_style_attach (GtkStyle *style, GdkWindow *) { return style; }
void gtk_style_detach (GtkStyle *) {}
void gtk_style_set_background (GtkStyle *style, GdkWindow *window, GtkStateType state)
{
  if (style && window) gdk_window_set_background (window, &style->bg[state]);
}

GtkStyle *gtk_widget_get_style (GtkWidget *widget)
{
  if (!widget->style) widget->style = gtkqt_default_style_ref ();
  return widget->style;
}
GtkStyle *gtk_widget_get_default_style (void)
{
  static GtkStyle *def = gtkqt_default_style_ref ();
  return def;
}
GtkStyle *gtk_rc_get_style (GtkWidget *widget) { return gtk_widget_get_style (widget); }
void gtk_widget_ensure_style (GtkWidget *) {}

void gtk_widget_set_style (GtkWidget *widget, GtkStyle *style)
{
  if (!style) style = gtkqt_default_style_ref (); else g_object_ref (style);
  if (widget->style) g_object_unref (widget->style);
  widget->style = style;
  g_object_set_data (G_OBJECT (widget), "gtkqt-own-style", nullptr);
  if (style->font_desc) gtk_widget_modify_font (widget, style->font_desc);
}

} /* extern "C" */

/* Which colours and the font the program set itself (gtk_widget_modify_*,
 * override_*): rc and CSS styles never replace those. Bit kind*5+state
 * (kind: 0 fg, 1 bg, 2 text, 3 base), bit 20 the font. */
static guint &program_style_bits (GtkWidget *w)
{
  auto *bits = (guint *) g_object_get_data (G_OBJECT (w), "gtkqt-program-style");
  if (!bits) {
    bits = g_new0 (guint, 1);
    g_object_set_data_full (G_OBJECT (w), "gtkqt-program-style", bits, g_free);
  }
  return *bits;
}
static void mark_program_style (GtkWidget *w, int bit, bool set)
{
  guint &b = program_style_bits (w);
  if (set) b |= 1u << bit; else b &= ~(1u << bit);
}

static void style_font (GtkWidget *widget, const PangoFontDescription *font_desc)
{
  QFont f = gtkqt_font_from_pango (font_desc);
  if (QWidget *qw = gtkqt_qw (widget)) {
    if (font_desc) qw->setFont (f); else qw->setFont (QFont ());
  }
  PangoFontDescription *nd = font_desc ? pango_font_description_copy (font_desc) : gtkqt_pango_from_font (QApplication::font ());
  if (font_desc && !(pango_font_description_get_set_fields (nd) & PANGO_FONT_MASK_SIZE)) {
    PangoFontDescription *base = gtkqt_pango_from_font (QApplication::font ());
    pango_font_description_merge (nd, base, FALSE);
    pango_font_description_free (base);
  }
  GtkStyle *s = own_style (widget);
  if (s->font_desc) pango_font_description_free (s->font_desc);
  s->font_desc = nd;
  if (auto *ctx = (PangoContext *) g_object_get_data (G_OBJECT (widget), "gtkqt-pango-context"))
    pango_context_set_font_description (ctx, nd);
  g_signal_emit_by_name (widget, "style-set", nullptr);
}

static void state_colours (GtkWidget *w, GtkStateType state);
static void style_color (GtkWidget *w, int kind, GtkStateType state, const GdkColor *c)
{
  GtkStyle *def = gtk_widget_get_default_style ();
  GtkStyle *s = own_style (w);
  switch (kind) {
  case 0: s->fg[state] = c ? *c : def->fg[state]; break;
  case 1: s->bg[state] = c ? *c : def->bg[state]; break;
  case 2: s->text[state] = c ? *c : def->text[state]; break;
  default: s->base[state] = c ? *c : def->base[state]; break;
  }
  style_make_gcs (s);
  /* a widget shown in another state (gtk_widget_set_state) takes the
   * change in its own colours, then its state's colours again */
  auto cur = (GtkStateType) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (w), "gtkqt-state"));
  bool in_state = gtkqt_api <= 2 && cur != GTK_STATE_NORMAL && cur != GTK_STATE_INSENSITIVE;
  if (in_state) state_colours (w, GTK_STATE_NORMAL);
  static const QPalette::ColorRole roles[] = { QPalette::WindowText, QPalette::Window, QPalette::Text, QPalette::Base };
  apply_style_color (w, roles[kind], state, c);
  /* only a widget with its own window paints a background in GTK: a
   * label's bg[NORMAL] would cover its event box's colour */
  /* entries and spin buttons show base, which Qt's style paints */
  /* GTK 3 and 4 paint a CSS background on any widget */
  if (QWidget *qw = gtkqt_qw (w); qw && kind == 1 && state == GTK_STATE_NORMAL &&
      (gtk_widget_get_has_window (w) || gtk_widget_is_toplevel (w) || gtkqt_api >= 3) &&
      !qobject_cast<QAbstractSpinBox *> (qw) && !qobject_cast<QLineEdit *> (qw)) {
    if (c) qw->setAutoFillBackground (true);
  }
  if (in_state) state_colours (w, cur);
}

/* the rc / CSS layer: only what the program left alone */
void gtkqt_style_rc_color (GtkWidget *w, int kind, GtkStateType state, const GdkColor *c)
{
  if (program_style_bits (w) & (1u << (kind * 5 + state))) return;
  style_color (w, kind, state, c);
  /* a label shown as its button's own text: its colour is the button's
     text colour ("button:checked label { color: ... }") */
  if (kind == 0 && (state == GTK_STATE_NORMAL || state == GTK_STATE_INSENSITIVE) && w->parent &&
      g_object_get_data (G_OBJECT (w), "gtkqt-button-text"))
    if (QWidget *bq = gtkqt_qw (w->parent)) {
      QPalette p = bq->palette ();
      GdkColor own = own_style (w->parent)->fg[state];
      const GdkColor &use = c ? *c : own;
      QColor q (use.red >> 8, use.green >> 8, use.blue >> 8);
      if (state == GTK_STATE_INSENSITIVE) p.setColor (QPalette::Disabled, QPalette::ButtonText, q);
      else { p.setColor (QPalette::Active, QPalette::ButtonText, q); p.setColor (QPalette::Inactive, QPalette::ButtonText, q); }
      bq->setPalette (p);
    }
}
void gtkqt_style_rc_font (GtkWidget *w, const PangoFontDescription *font_desc)
{
  if (program_style_bits (w) & (1u << 20)) return;
  style_font (w, font_desc);
}

extern "C" {

static GtkRcStyle *modifier_style (GtkWidget *w, bool create);

void gtk_widget_modify_font (GtkWidget *widget, PangoFontDescription *font_desc)
{
  if (GtkRcStyle *rc = modifier_style (widget, font_desc != nullptr)) {
    if (rc->font_desc) pango_font_description_free (rc->font_desc);
    rc->font_desc = font_desc ? pango_font_description_copy (font_desc) : nullptr;
  }
  mark_program_style (widget, 20, font_desc);
  style_font (widget, font_desc);
  if (!font_desc) gtkqt_rc_program_reset (widget);
}

static void modify_color (GtkWidget *w, int kind, GtkStateType state, const GdkColor *c)
{
  if (state < GTK_STATE_NORMAL || state > GTK_STATE_INSENSITIVE) return;
  static const GtkRcFlags flag[] = { GTK_RC_FG, GTK_RC_BG, GTK_RC_TEXT, GTK_RC_BASE };
  if (GtkRcStyle *rc = modifier_style (w, c != nullptr)) {
    GdkColor *slot = kind == 0 ? rc->fg : kind == 1 ? rc->bg : kind == 2 ? rc->text : rc->base;
    if (c) { slot[state] = *c; rc->color_flags[state] = (GtkRcFlags) (rc->color_flags[state] | flag[kind]); }
    else rc->color_flags[state] = (GtkRcFlags) (rc->color_flags[state] & ~flag[kind]);
  }
  mark_program_style (w, kind * 5 + state, c);
  style_color (w, kind, state, c);
  if (!c) gtkqt_rc_program_reset (w);
}
void gtk_widget_modify_fg (GtkWidget *w, GtkStateType state, const GdkColor *c) { modify_color (w, 0, state, c); }
void gtk_widget_modify_bg (GtkWidget *w, GtkStateType state, const GdkColor *c) { modify_color (w, 1, state, c); }
void gtk_widget_modify_text (GtkWidget *w, GtkStateType state, const GdkColor *c) { modify_color (w, 2, state, c); }
void gtk_widget_modify_base (GtkWidget *w, GtkStateType state, const GdkColor *c) { modify_color (w, 3, state, c); }

/* ---------- GtkRcStyle ----------
 * A set of style settings. Here only as a widget's modifier style: the
 * settings gtk_widget_modify_* made, which gtk_widget_modify_style changes
 * in one go. Our gtkrc parser keeps its own records (rcstyle.cpp). */
G_DEFINE_TYPE (GtkRcStyle, gtk_rc_style, G_TYPE_OBJECT)

static void gtk_rc_style_init (GtkRcStyle *rc)
{
  rc->xthickness = rc->ythickness = -1;
}

static void rc_style_finalize (GObject *o)
{
  GtkRcStyle *rc = GTK_RC_STYLE (o);
  g_free (rc->name);
  for (gchar *&n : rc->bg_pixmap_name) g_free (n);
  if (rc->font_desc) pango_font_description_free (rc->font_desc);
  if (rc->rc_properties) g_array_free (rc->rc_properties, TRUE);
  g_slist_free_full (rc->icon_factories, g_object_unref);
  G_OBJECT_CLASS (gtk_rc_style_parent_class)->finalize (o);
}

static GtkRcStyle *rc_style_real_create (GtkRcStyle *rc) { return (GtkRcStyle *) g_object_new (G_OBJECT_TYPE (rc), nullptr); }

/* GTK's merge: dest takes what src sets and dest does not */
static void rc_style_real_merge (GtkRcStyle *dest, GtkRcStyle *src)
{
  for (int i = 0; i < 5; i++) {
    if (!dest->bg_pixmap_name[i] && src->bg_pixmap_name[i]) dest->bg_pixmap_name[i] = g_strdup (src->bg_pixmap_name[i]);
    guint f = src->color_flags[i];
    if (!(dest->color_flags[i] & GTK_RC_FG) && (f & GTK_RC_FG)) dest->fg[i] = src->fg[i];
    if (!(dest->color_flags[i] & GTK_RC_BG) && (f & GTK_RC_BG)) dest->bg[i] = src->bg[i];
    if (!(dest->color_flags[i] & GTK_RC_TEXT) && (f & GTK_RC_TEXT)) dest->text[i] = src->text[i];
    if (!(dest->color_flags[i] & GTK_RC_BASE) && (f & GTK_RC_BASE)) dest->base[i] = src->base[i];
    dest->color_flags[i] = (GtkRcFlags) (dest->color_flags[i] | f);
  }
  if (dest->xthickness < 0 && src->xthickness >= 0) dest->xthickness = src->xthickness;
  if (dest->ythickness < 0 && src->ythickness >= 0) dest->ythickness = src->ythickness;
  if (src->font_desc) {
    if (!dest->font_desc) dest->font_desc = pango_font_description_copy (src->font_desc);
    else pango_font_description_merge (dest->font_desc, src->font_desc, FALSE);
  }
}

static void gtk_rc_style_class_init (GtkRcStyleClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = rc_style_finalize;
  klass->create_rc_style = rc_style_real_create;
  klass->merge = rc_style_real_merge;
}

GtkRcStyle *gtk_rc_style_new (void) { return (GtkRcStyle *) g_object_new (GTK_TYPE_RC_STYLE, nullptr); }

GtkRcStyle *gtk_rc_style_copy (GtkRcStyle *orig)
{
  g_return_val_if_fail (GTK_IS_RC_STYLE (orig), nullptr);
  GtkRcStyle *style = GTK_RC_STYLE_GET_CLASS (orig)->create_rc_style (orig);
  GTK_RC_STYLE_GET_CLASS (style)->merge (style, orig);
  style->name = g_strdup (orig->name);
  return style;
}

void gtk_rc_style_ref (GtkRcStyle *rc_style) { g_object_ref (rc_style); }
void gtk_rc_style_unref (GtkRcStyle *rc_style) { g_object_unref (rc_style); }

/* the widget's modifier style; gtk_widget_modify_* write into it too */
static GtkRcStyle *modifier_style (GtkWidget *w, bool create)
{
  auto *rc = (GtkRcStyle *) g_object_get_data (G_OBJECT (w), "gtk-rc-style");
  if (!rc && create) {
    rc = gtk_rc_style_new ();
    g_object_set_data_full (G_OBJECT (w), "gtk-rc-style", rc, g_object_unref);
  }
  return rc;
}

GtkRcStyle *gtk_widget_get_modifier_style (GtkWidget *widget)
{
  g_return_val_if_fail (GTK_IS_WIDGET (widget), nullptr);
  return modifier_style (widget, true);
}

static const GtkRcFlags rc_flag_of_kind[] = { GTK_RC_FG, GTK_RC_BG, GTK_RC_TEXT, GTK_RC_BASE };

/* puts the modifier style on the widget: what it sets, the program set;
 * what it no longer sets goes back to the theme */
static void apply_modifier_style (GtkWidget *w, GtkRcStyle *rc)
{
  bool unset = false;
  for (int kind = 0; kind < 4; kind++)
    for (int st = 0; st < 5; st++) {
      bool set = rc->color_flags[st] & rc_flag_of_kind[kind];
      bool was = program_style_bits (w) & (1u << (kind * 5 + st));
      if (!set && !was) continue;
      const GdkColor *c = nullptr;
      if (set) c = kind == 0 ? &rc->fg[st] : kind == 1 ? &rc->bg[st] : kind == 2 ? &rc->text[st] : &rc->base[st];
      else unset = true;
      mark_program_style (w, kind * 5 + st, set);
      style_color (w, kind, (GtkStateType) st, c);
    }
  bool had_font = program_style_bits (w) & (1u << 20);
  if (rc->font_desc || had_font) {
    mark_program_style (w, 20, rc->font_desc);
    style_font (w, rc->font_desc);
    if (!rc->font_desc) unset = true;
  }
  GtkStyle *s = w->style;
  if (s && rc->xthickness >= 0) s->xthickness = rc->xthickness;
  if (s && rc->ythickness >= 0) s->ythickness = rc->ythickness;
  if (unset) gtkqt_rc_program_reset (w);
}

void gtk_widget_modify_style (GtkWidget *widget, GtkRcStyle *style)
{
  g_return_if_fail (GTK_IS_WIDGET (widget) && GTK_IS_RC_STYLE (style));
  GtkRcStyle *rc = modifier_style (widget, false);
  if (style != rc) {
    /* GTK keeps a copy: later changes to the caller's style do nothing */
    GtkRcStyle *copy = gtk_rc_style_copy (style);
    g_object_set_data_full (G_OBJECT (widget), "gtk-rc-style", copy, g_object_unref);
    rc = copy;
  }
  apply_modifier_style (widget, rc);
}

GtkStateType gtk_widget_get_state (GtkWidget *widget)
{
  auto st = (GtkStateType) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (widget), "gtkqt-state"));
  if (st == GTK_STATE_NORMAL && !gtk_widget_is_sensitive (widget)) return GTK_STATE_INSENSITIVE;
  return st;
}
/* GTK 2 draws a widget in the colours of its state: text in fg[state] (its
 * children's too) and, for one with its own window, the background in
 * bg[state] (GIMP 2.10's Preferences header: an event box set SELECTED) */
extern "C++" void state_colours (GtkWidget *w, GtkStateType state)
{
  QWidget *qw = gtkqt_qw (w);
  if (!qw) return;
  QVariant saved = qw->property ("_gtkqt_state_palette");
  if (state == GTK_STATE_NORMAL || state == GTK_STATE_INSENSITIVE) {
    if (!saved.isValid ()) return;
    if (qw->property ("_gtkqt_state_had_palette").toBool ()) qw->setPalette (saved.value<QPalette> ());
    else qw->setPalette (QPalette ());
    qw->setAutoFillBackground (qw->property ("_gtkqt_state_autofill").toBool ());
    qw->setProperty ("_gtkqt_state_palette", QVariant ());
    return;
  }
  if (!saved.isValid ()) {
    qw->setProperty ("_gtkqt_state_palette", QVariant::fromValue (qw->palette ()));
    qw->setProperty ("_gtkqt_state_had_palette", qw->testAttribute (Qt::WA_SetPalette));
    qw->setProperty ("_gtkqt_state_autofill", qw->autoFillBackground ());
  }
  GtkStyle *s = gtk_widget_get_style (w);
  QPalette p = qw->palette ();
  auto col = [] (const GdkColor &c) { return QColor (c.red >> 8, c.green >> 8, c.blue >> 8); };
  for (QPalette::ColorGroup g : { QPalette::Active, QPalette::Inactive }) {
    p.setColor (g, QPalette::WindowText, col (s->fg[state]));
    p.setColor (g, QPalette::ButtonText, col (s->fg[state]));
    p.setColor (g, QPalette::Text, col (s->text[state]));
    if (gtk_widget_get_has_window (w)) p.setColor (g, QPalette::Window, col (s->bg[state]));
  }
  qw->setPalette (p);
  if (gtk_widget_get_has_window (w)) qw->setAutoFillBackground (true);
}

void gtk_widget_set_state (GtkWidget *widget, GtkStateType state)
{
  g_object_set_data (G_OBJECT (widget), "gtkqt-state", GINT_TO_POINTER (state));
  if (gtkqt_api <= 2) state_colours (widget, state);
  gtk_widget_queue_draw (widget);
}

PangoContext *gtk_widget_create_pango_context (GtkWidget *widget)
{
  return new_pango_context (gtk_widget_get_style (widget)->font_desc);
}

PangoContext *gtk_widget_get_pango_context (GtkWidget *widget)
{
  auto *ctx = (PangoContext *) g_object_get_data (G_OBJECT (widget), "gtkqt-pango-context");
  if (!ctx) {
    ctx = gtk_widget_create_pango_context (widget);
    g_object_set_data_full (G_OBJECT (widget), "gtkqt-pango-context", ctx, g_object_unref);
  }
  /* the font the widget shows now (a text view's monospace, CSS fonts) */
  if (QWidget *qw = gtkqt_qw (widget)) {
    PangoFontDescription *d = gtkqt_pango_from_font (qw->font ());
    const PangoFontDescription *cur = pango_context_get_font_description (ctx);
    if (!cur || !pango_font_description_equal (cur, d)) pango_context_set_font_description (ctx, d);
    pango_font_description_free (d);
  }
  return ctx;
}

PangoLayout *gtk_widget_create_pango_layout (GtkWidget *widget, const gchar *text)
{
  PangoLayout *l = pango_layout_new (gtk_widget_get_pango_context (widget));
  if (text) pango_layout_set_text (l, text, -1);
  return l;
}

PangoContext *gdk_pango_context_get (void) { return new_pango_context (gtk_widget_get_default_style ()->font_desc); }
PangoLanguage *gtk_get_default_language (void) { return pango_language_get_default (); }

void gtk_paint_layout (GtkStyle *style, GdkWindow *window, GtkStateType state, gboolean use_text, const GdkRectangle *area,
                       GtkWidget *, const gchar *, gint x, gint y, PangoLayout *layout)
{
  cairo_surface_t *target = gtkqt_drawable_target (window);
  if (!target || !layout) return;
  cairo_t *cr = cairo_create (target);
  if (area) { gdk_cairo_rectangle (cr, area); cairo_clip (cr); }
  /* GTK 2's default engine draws insensitive text embossed: a white copy
     one pixel down and right first (on a dark base that copy is what one
     reads: GIMP's tag entries' "filter") */
  if (state == GTK_STATE_INSENSITIVE && gtkqt_api <= 2) {
    cairo_set_source_rgb (cr, 1, 1, 1);
    cairo_move_to (cr, x + 1, y + 1);
    pango_cairo_show_layout (cr, layout);
  }
  if (style) gdk_cairo_set_source_color (cr, use_text ? &style->text[state] : &style->fg[state]);
  cairo_move_to (cr, x, y);
  pango_cairo_show_layout (cr, layout);
  cairo_destroy (cr);
}

void gtk_paint_flat_box (GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType, const GdkRectangle *area,
                         GtkWidget *, const gchar *, gint x, gint y, gint width, gint height)
{
  cairo_surface_t *target = gtkqt_drawable_target (window);
  if (!target || !style) return;
  if (width < 0 || height < 0) { int w, h; gdk_drawable_get_size (window, &w, &h); if (width < 0) width = w; if (height < 0) height = h; }
  cairo_t *cr = cairo_create (target);
  if (area) { gdk_cairo_rectangle (cr, area); cairo_clip (cr); }
  gdk_cairo_set_source_color (cr, &style->bg[state]);
  cairo_rectangle (cr, x, y, width, height);
  cairo_fill (cr);
  cairo_destroy (cr);
}

void gtk_paint_box (GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, const GdkRectangle *area,
                    GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height)
{
  gtk_paint_flat_box (style, window, state, shadow, area, widget, detail, x, y, width, height);
  if (!style || shadow == GTK_SHADOW_NONE) return;
  if (width < 0 || height < 0) { int w, h; gdk_drawable_get_size (window, &w, &h); if (width < 0) width = w; if (height < 0) height = h; }
  bool in = shadow == GTK_SHADOW_IN || shadow == GTK_SHADOW_ETCHED_IN;
  gdk_draw_line (window, in ? style->dark_gc[state] : style->light_gc[state], x, y, x + width - 1, y);
  gdk_draw_line (window, in ? style->dark_gc[state] : style->light_gc[state], x, y, x, y + height - 1);
  gdk_draw_line (window, in ? style->light_gc[state] : style->dark_gc[state], x, y + height - 1, x + width - 1, y + height - 1);
  gdk_draw_line (window, in ? style->light_gc[state] : style->dark_gc[state], x + width - 1, y, x + width - 1, y + height - 1);
}

/* a filled triangle pointing arrow_type, in the style's foreground */
void gtk_paint_arrow (GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType, const GdkRectangle *area,
                      GtkWidget *, const gchar *, GtkArrowType arrow_type, gboolean fill, gint x, gint y, gint width, gint height)
{
  cairo_surface_t *target = gtkqt_drawable_target (window);
  if (!target || !style || arrow_type == GTK_ARROW_NONE) return;
  if (width < 0 || height < 0) { int w, h; gdk_drawable_get_size (window, &w, &h); if (width < 0) width = w; if (height < 0) height = h; }
  cairo_t *cr = cairo_create (target);
  if (area) { gdk_cairo_rectangle (cr, area); cairo_clip (cr); }
  gdk_cairo_set_source_color (cr, &style->fg[state]);
  /* GTK's arrow: a triangle of base 2n-1 in the middle of the box */
  bool vertical = arrow_type == GTK_ARROW_UP || arrow_type == GTK_ARROW_DOWN;
  int extent = vertical ? qMin (width, 2 * height) : qMin (height, 2 * width);
  int half = qMax (1, extent / 2);
  double cx = x + width / 2.0, cy = y + height / 2.0;
  switch (arrow_type) {
  case GTK_ARROW_UP:
    cairo_move_to (cr, cx - half, cy + half / 2.0); cairo_line_to (cr, cx + half, cy + half / 2.0); cairo_line_to (cr, cx, cy - half / 2.0); break;
  case GTK_ARROW_DOWN:
    cairo_move_to (cr, cx - half, cy - half / 2.0); cairo_line_to (cr, cx + half, cy - half / 2.0); cairo_line_to (cr, cx, cy + half / 2.0); break;
  case GTK_ARROW_LEFT:
    cairo_move_to (cr, cx + half / 2.0, cy - half); cairo_line_to (cr, cx + half / 2.0, cy + half); cairo_line_to (cr, cx - half / 2.0, cy); break;
  default:
    cairo_move_to (cr, cx - half / 2.0, cy - half); cairo_line_to (cr, cx - half / 2.0, cy + half); cairo_line_to (cr, cx + half / 2.0, cy); break;
  }
  cairo_close_path (cr);
  if (fill) cairo_fill (cr);
  else { cairo_set_line_width (cr, 1); cairo_stroke (cr); }
  cairo_destroy (cr);
}

/* the dotted rectangle around the focused part */
void gtk_paint_focus (GtkStyle *style, GdkWindow *window, GtkStateType state, const GdkRectangle *area, GtkWidget *,
                      const gchar *, gint x, gint y, gint width, gint height)
{
  cairo_surface_t *target = gtkqt_drawable_target (window);
  if (!target || !style) return;
  if (width < 0 || height < 0) { int w, h; gdk_drawable_get_size (window, &w, &h); if (width < 0) width = w; if (height < 0) height = h; }
  cairo_t *cr = cairo_create (target);
  if (area) { gdk_cairo_rectangle (cr, area); cairo_clip (cr); }
  gdk_cairo_set_source_color (cr, &style->fg[state]);
  static const double dash[] = { 1.0, 1.0 };
  cairo_set_dash (cr, dash, 2, 0);
  cairo_set_line_width (cr, 1);
  cairo_rectangle (cr, x + 0.5, y + 0.5, width - 1, height - 1);
  cairo_stroke (cr);
  cairo_destroy (cr);
}

void gtk_paint_hline (GtkStyle *style, GdkWindow *window, GtkStateType state, const GdkRectangle *, GtkWidget *, const gchar *,
                      gint x1, gint x2, gint y)
{
  if (!style) return;
  gdk_draw_line (window, style->dark_gc[state], x1, y, x2, y);
  gdk_draw_line (window, style->light_gc[state], x1, y + 1, x2, y + 1);
}

void gtk_paint_vline (GtkStyle *style, GdkWindow *window, GtkStateType state, const GdkRectangle *, GtkWidget *, const gchar *,
                      gint y1_, gint y2_, gint x)
{
  if (!style) return;
  gdk_draw_line (window, style->dark_gc[state], x, y1_, x, y2_);
  gdk_draw_line (window, style->light_gc[state], x + 1, y1_, x + 1, y2_);
}

} /* extern "C" */

/* ======================================================================
 * GtkSettings
 * ====================================================================== */
struct _GtkSettings { GObject parent_instance; QHash<QByteArray, QVariant> *values; };
typedef struct { GObjectClass parent_class; } GtkSettingsClass;
G_DEFINE_TYPE (GtkSettings, gtk_settings, G_TYPE_OBJECT)
static void gtk_settings_init (GtkSettings *s) { s->values = new QHash<QByteArray, QVariant>; }
static void settings_finalize (GObject *o) { delete ((GtkSettings *) o)->values; G_OBJECT_CLASS (gtk_settings_parent_class)->finalize (o); }

/* gtk-application-prefer-dark-theme: GTK's theme turns to its dark
 * variant; here the application palette takes Adwaita-dark's colours (the
 * program's CSS adjusts on top, as GIMP's dark theme expects) */
static void settings_prefer_dark (bool dark)
{
  gtkqt_ensure_app ();
  static bool saved = false, is_dark = false;
  static QPalette light;
  if (dark == is_dark) return;
  if (!saved) { light = QApplication::palette (); saved = true; }
  is_dark = dark;
  if (!dark) { QApplication::setPalette (light); return; }
  QPalette p;
  const QColor bg (0x35, 0x35, 0x35), base (0x2d, 0x2d, 0x2d), fg (0xee, 0xee, 0xec), dim (0x91, 0x91, 0x90),
               sel (0x15, 0x53, 0x9e);
  for (auto g : { QPalette::Active, QPalette::Inactive, QPalette::Disabled }) {
    bool off = g == QPalette::Disabled;
    p.setColor (g, QPalette::Window, bg);
    p.setColor (g, QPalette::WindowText, off ? dim : fg);
    p.setColor (g, QPalette::Base, base);
    p.setColor (g, QPalette::AlternateBase, QColor (0x31, 0x31, 0x31));
    p.setColor (g, QPalette::Text, off ? dim : fg);
    p.setColor (g, QPalette::Button, QColor (0x3a, 0x3a, 0x3a));
    p.setColor (g, QPalette::ButtonText, off ? dim : fg);
    p.setColor (g, QPalette::BrightText, Qt::white);
    p.setColor (g, QPalette::Highlight, sel);
    p.setColor (g, QPalette::HighlightedText, Qt::white);
    p.setColor (g, QPalette::ToolTipBase, QColor (0x1b, 0x1b, 0x1b));
    p.setColor (g, QPalette::ToolTipText, fg);
    p.setColor (g, QPalette::PlaceholderText, dim);
    p.setColor (g, QPalette::Link, QColor (0x8a, 0xb3, 0xe0));
    p.setColor (g, QPalette::Light, QColor (0x4a, 0x4a, 0x4a));
    p.setColor (g, QPalette::Midlight, QColor (0x42, 0x42, 0x42));
    p.setColor (g, QPalette::Mid, QColor (0x26, 0x26, 0x26));
    p.setColor (g, QPalette::Dark, QColor (0x1b, 0x1b, 0x1b));
    p.setColor (g, QPalette::Shadow, Qt::black);
  }
  QApplication::setPalette (p);
}

static void settings_set_property (GObject *o, guint, const GValue *v, GParamSpec *pspec)
{
  if (G_VALUE_HOLDS_BOOLEAN (v) && !strcmp (pspec->name, "gtk-application-prefer-dark-theme"))
    settings_prefer_dark (g_value_get_boolean (v));
  QHash<QByteArray, QVariant> &h = *((GtkSettings *) o)->values;
  if (G_VALUE_HOLDS_STRING (v)) h.insert (pspec->name, QString::fromUtf8 (g_value_get_string (v)));
  if (G_VALUE_HOLDS_STRING (v) && !strcmp (pspec->name, "gtk-icon-theme-name") && g_value_get_string (v)) {
    /* the program picks the icon theme (GIMP its own): Qt's icons follow */
    gtkqt_ensure_app ();
    QIcon::setThemeName (QString::fromUtf8 (g_value_get_string (v)));
    g_signal_emit_by_name (gtk_icon_theme_get_default (), "changed");
  }
  if (G_VALUE_HOLDS_STRING (v)) {}
  else if (G_VALUE_HOLDS_INT (v)) h.insert (pspec->name, g_value_get_int (v));
  else if (G_VALUE_HOLDS_BOOLEAN (v)) h.insert (pspec->name, (bool) g_value_get_boolean (v));
  else if (G_VALUE_HOLDS_ENUM (v)) h.insert (pspec->name, g_value_get_enum (v));
}

static void settings_get_property (GObject *o, guint, GValue *v, GParamSpec *pspec)
{
  QHash<QByteArray, QVariant> &h = *((GtkSettings *) o)->values;
  QByteArray name = pspec->name;
  if (G_VALUE_HOLDS_STRING (v)) {
    if (h.contains (name)) { g_value_set_string (v, h.value (name).toString ().toUtf8 ().constData ()); return; }
    if (name == "gtk-font-name") {
      PangoFontDescription *d = gtkqt_pango_from_font (QApplication::font ());
      gchar *s = pango_font_description_to_string (d);
      g_value_take_string (v, s);
      pango_font_description_free (d);
      return;
    }
    if (name == "gtk-theme-name") { g_value_set_string (v, QApplication::style ()->name ().toUtf8 ().constData ()); return; }
    if (name == "gtk-icon-theme-name") { g_value_set_string (v, QIcon::themeName ().toUtf8 ().constData ()); return; }
    g_value_set_string (v, G_PARAM_SPEC_STRING (pspec)->default_value);
  } else if (G_VALUE_HOLDS_INT (v)) {
    if (h.contains (name)) { g_value_set_int (v, h.value (name).toInt ()); return; }
    if (name == "gtk-double-click-time") { g_value_set_int (v, QApplication::doubleClickInterval ()); return; }
    if (name == "gtk-double-click-distance") { g_value_set_int (v, QGuiApplication::styleHints ()->mouseDoubleClickDistance ()); return; }
    if (name == "gtk-cursor-blink-time") { g_value_set_int (v, QApplication::cursorFlashTime ()); return; }
    if (name == "gtk-dnd-drag-threshold") { g_value_set_int (v, QApplication::startDragDistance ()); return; }
    if (name == "gtk-xft-dpi") { g_value_set_int (v, (int) (screen_dpi () * PANGO_SCALE)); return; }
    if (name == "gtk-xft-antialias" || name == "gtk-xft-hinting") { g_value_set_int (v, 1); return; }
    g_value_set_int (v, G_PARAM_SPEC_INT (pspec)->default_value);
  } else if (G_VALUE_HOLDS_BOOLEAN (v)) {
    g_value_set_boolean (v, h.contains (name) ? h.value (name).toBool () : G_PARAM_SPEC_BOOLEAN (pspec)->default_value);
  }
}

static void gtk_settings_class_init (GtkSettingsClass *klass)
{
  GObjectClass *oc = G_OBJECT_CLASS (klass);
  oc->finalize = settings_finalize;
  oc->set_property = settings_set_property;
  oc->get_property = settings_get_property;
  GParamFlags rw = (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);
  guint id = 1;
  static const char *strings[][2] = {
    { "gtk-key-theme-name", "Default" }, { "gtk-theme-name", "Qt" }, { "gtk-icon-theme-name", "hicolor" },
    { "gtk-font-name", "Sans 10" }, { "gtk-fallback-icon-theme", "hicolor" }, { "gtk-cursor-theme-name", "" },
    { "gtk-icon-sizes", "" }, { "gtk-color-scheme", "" }, { "gtk-im-module", "" }, { "gtk-menu-bar-accel", "F10" },
    { "gtk-decoration-layout", "menu:minimize,maximize,close" },
  };
  for (auto &s : strings) g_object_class_install_property (oc, id++, g_param_spec_string (s[0], nullptr, nullptr, s[1], rw));
  static const char *ints[] = { "gtk-double-click-time", "gtk-double-click-distance", "gtk-cursor-blink-time",
                                "gtk-dnd-drag-threshold", "gtk-toolbar-style", "gtk-toolbar-icon-size",
                                "gtk-xft-dpi", "gtk-xft-antialias", "gtk-xft-hinting", "gtk-cursor-theme-size" };
  for (auto &s : ints) g_object_class_install_property (oc, id++, g_param_spec_int (s, nullptr, nullptr, G_MININT, G_MAXINT, 0, rw));
  static const struct { const char *n; gboolean d; } bools[] = {
    { "gtk-cursor-blink", TRUE }, { "gtk-can-change-accels", FALSE }, { "gtk-menu-images", TRUE },
    { "gtk-button-images", TRUE }, { "gtk-enable-animations", TRUE }, { "gtk-show-input-method-menu", FALSE },
    { "gtk-show-unicode-menu", FALSE }, { "gtk-enable-mnemonics", TRUE }, { "gtk-enable-accels", TRUE },
    { "gtk-application-prefer-dark-theme", FALSE }, { "gtk-alternative-button-order", FALSE },
    { "gtk-keynav-cursor-only", FALSE }, { "gtk-error-bell", TRUE }, { "gtk-touchscreen-mode", FALSE },
    { "gtk-dialogs-use-header", FALSE }, { "gtk-shell-shows-app-menu", FALSE }, { "gtk-shell-shows-menubar", FALSE },
    { "gtk-primary-button-warps-slider", TRUE }, { "gtk-overlay-scrolling", FALSE } };
  for (auto &b : bools) g_object_class_install_property (oc, id++, g_param_spec_boolean (b.n, nullptr, nullptr, b.d, rw));
}

extern "C" {

GtkSettings *gtk_settings_get_default (void)
{
  static GtkSettings *s = (GtkSettings *) g_object_new (gtk_settings_get_type (), nullptr);
  return s;
}
GtkSettings *gtk_widget_get_settings (GtkWidget *) { return gtk_settings_get_default (); }
GtkSettings *gtk_settings_get_for_screen (GdkScreen *) { return gtk_settings_get_default (); }
GtkSettings *gtk_settings_get_for_display (GdkDisplay *) { return gtk_settings_get_default (); }
void gtk_settings_set_string_property (GtkSettings *s, const gchar *name, const gchar *v, const gchar *)
{
  if (g_object_class_find_property (G_OBJECT_GET_CLASS (s), name)) g_object_set (s, name, v, nullptr);
}
void gtk_settings_set_long_property (GtkSettings *s, const gchar *name, glong v, const gchar *)
{
  if (g_object_class_find_property (G_OBJECT_GET_CLASS (s), name)) g_object_set (s, name, (gint) v, nullptr);
}

/* GTK's options: after the command line is parsed, GTK is initialised
 * (when the program asked for the display), for the program's GTK
 * generation; widgets made before that already follow it */
GOptionGroup *gtkqt_get_option_group (gboolean open_default_display, int api_version)
{
  if (api_version >= 1 && api_version <= 4) gtkqt_api = api_version;
  GOptionGroup *g = g_option_group_new ("gtk", "GTK+ Options", "Show GTK+ Options",
                                        GINT_TO_POINTER ((api_version & 0xff) | (open_default_display ? 0x100 : 0)), nullptr);
  g_option_group_set_parse_hooks (g, nullptr, [] (GOptionContext *, GOptionGroup *, gpointer data, GError **error) -> gboolean {
    int v = GPOINTER_TO_INT (data);
    if (!(v & 0x100)) return TRUE;
    if (gtkqt_init_check (nullptr, nullptr, v & 0xff)) return TRUE;
    g_set_error (error, G_OPTION_ERROR, G_OPTION_ERROR_FAILED, "Cannot open display");
    return FALSE;
  });
  return g;
}

GOptionGroup *gtk_get_option_group (gboolean open_default_display) { return gtkqt_get_option_group (open_default_display, 0); }

/* ======================================================================
 * Stock items, icon factories, icon theme, window icons
 * ====================================================================== */
void gtk_stock_add (const GtkStockItem *items, guint n)
{
  for (guint i = 0; i < n; i++)
    if (items[i].stock_id)
      gtkqt_user_stock_labels.insert (QString::fromUtf8 (items[i].stock_id), QByteArray (items[i].label ? items[i].label : ""));
}
void gtk_stock_add_static (const GtkStockItem *items, guint n) { gtk_stock_add (items, n); }
gboolean gtk_stock_lookup (const gchar *stock_id, GtkStockItem *item)
{
  QString label = gtkqt_stock_label (stock_id);
  if (label.isEmpty ()) return FALSE;
  if (item) {
    static QHash<QString, QByteArray> keep;
    QByteArray &l = keep[QString::fromUtf8 (stock_id)];
    l = label.replace ("&&", "\x01").replace ('&', '_').replace ("\x01", "&").toUtf8 ();
    item->stock_id = (gchar *) stock_id;
    item->label = l.data ();
    item->modifier = (GdkModifierType) 0;
    item->keyval = 0;
    item->translation_domain = nullptr;
  }
  return TRUE;
}

} /* extern "C" */

struct _GtkIconSource {
  gchar *filename = nullptr;
  gchar *icon_name = nullptr;
  GdkPixbuf *pixbuf = nullptr;
  GtkTextDirection direction = GTK_TEXT_DIR_NONE;
  GtkStateType state = GTK_STATE_NORMAL;
  GtkIconSize size = GTK_ICON_SIZE_INVALID;
  bool any_direction = true, any_state = true, any_size = true;
};
/* an icon set: its sources folded into one QIcon */
/* a set with themed sources is resolved again after the icon theme
 * changes (generation), as GTK looks them up when they are drawn */
struct _GtkIconSet { int ref; QIcon icon; QList<GtkIconSource *> sources; int generation = -1; };
static int icon_theme_generation = 0;
static QIcon icon_set_icon (GtkIconSet *set);
/* the default factories' sets, by stock id (what gtkqt_icon finds) */
static QHash<QString, GtkIconSet *> &default_icon_sets () { static QHash<QString, GtkIconSet *> h; return h; }
struct _GtkIconFactory { GObject parent_instance; QHash<QString, GtkIconSet *> *sets; };
typedef struct { GObjectClass parent_class; } GtkIconFactoryClass;
G_DEFINE_TYPE (GtkIconFactory, gtk_icon_factory, G_TYPE_OBJECT)
static void gtk_icon_factory_init (GtkIconFactory *f) { f->sets = new QHash<QString, GtkIconSet *>; }
static void icon_factory_finalize (GObject *o)
{
  auto *f = (GtkIconFactory *) o;
  for (GtkIconSet *s : *f->sets) gtk_icon_set_unref (s);
  delete f->sets;
  G_OBJECT_CLASS (gtk_icon_factory_parent_class)->finalize (o);
}
static void gtk_icon_factory_class_init (GtkIconFactoryClass *klass) { G_OBJECT_CLASS (klass)->finalize = icon_factory_finalize; }

extern "C" {

GtkIconFactory *gtk_icon_factory_new (void) { return (GtkIconFactory *) g_object_new (gtk_icon_factory_get_type (), nullptr); }
void gtk_icon_factory_add (GtkIconFactory *f, const gchar *stock_id, GtkIconSet *set)
{
  if (!f || !stock_id || !set) return;
  gtk_icon_set_ref (set);
  if (GtkIconSet *old = f->sets->take (QString::fromUtf8 (stock_id))) gtk_icon_set_unref (old);
  f->sets->insert (QString::fromUtf8 (stock_id), set);
}
GtkIconSet *gtk_icon_factory_lookup (GtkIconFactory *f, const gchar *stock_id) { return f ? f->sets->value (QString::fromUtf8 (stock_id)) : nullptr; }
void gtk_icon_factory_add_default (GtkIconFactory *f)
{
  if (!f) return;
  for (auto it = f->sets->begin (); it != f->sets->end (); ++it) {
    gtk_icon_set_ref (it.value ());
    if (GtkIconSet *old = default_icon_sets ().take (it.key ())) gtk_icon_set_unref (old);
    default_icon_sets ().insert (it.key (), it.value ());
    gtkqt_user_icons.remove (it.key ());
  }
}
void gtk_icon_factory_remove_default (GtkIconFactory *f)
{
  if (!f) return;
  for (auto it = f->sets->begin (); it != f->sets->end (); ++it)
    if (default_icon_sets ().value (it.key ()) == it.value ()) gtk_icon_set_unref (default_icon_sets ().take (it.key ()));
}
GtkIconSet *gtk_icon_factory_lookup_default (const gchar *stock_id)
{
  /* GTK returns a borrowed set; keep one per id */
  static QHash<QString, GtkIconSet *> cache;
  QString id = QString::fromUtf8 (stock_id ? stock_id : "");
  if (GtkIconSet *own = default_icon_sets ().value (id)) return own;
  if (!cache.contains (id)) {
    GtkIconSet *s = gtk_icon_set_new ();
    s->icon = gtkqt_icon (stock_id);
    cache.insert (id, s);
  }
  return cache.value (id);
}
GtkIconSet *gtk_icon_set_new (void) { auto *s = new GtkIconSet; s->ref = 1; return s; }
GtkIconSet *gtk_icon_set_new_from_pixbuf (GdkPixbuf *pixbuf)
{
  GtkIconSet *s = gtk_icon_set_new ();
  if (pixbuf) s->icon = QIcon (QPixmap::fromImage (gtkqt_pixbuf_image (pixbuf)));
  return s;
}
GtkIconSet *gtk_icon_set_ref (GtkIconSet *s) { if (s) s->ref++; return s; }
void gtk_icon_set_unref (GtkIconSet *s)
{
  if (!s || --s->ref) return;
  for (GtkIconSource *src : s->sources) gtk_icon_source_free (src);
  delete s;
}

GtkIconSource *gtk_icon_source_new (void) { return new GtkIconSource; }
GtkIconSource *gtk_icon_source_copy (const GtkIconSource *source)
{
  g_return_val_if_fail (source, nullptr);
  auto *c = new GtkIconSource (*source);
  c->filename = g_strdup (source->filename);
  c->icon_name = g_strdup (source->icon_name);
  if (c->pixbuf) g_object_ref (c->pixbuf);
  return c;
}
void gtk_icon_source_free (GtkIconSource *source)
{
  if (!source) return;
  g_free (source->filename);
  g_free (source->icon_name);
  if (source->pixbuf) g_object_unref (source->pixbuf);
  delete source;
}
G_DEFINE_BOXED_TYPE (GtkIconSource, gtk_icon_source, gtk_icon_source_copy, gtk_icon_source_free)

/* a source has one of a file, an icon name or a pixbuf */
static void icon_source_clear (GtkIconSource *s)
{
  g_clear_pointer (&s->filename, g_free);
  g_clear_pointer (&s->icon_name, g_free);
  g_clear_object (&s->pixbuf);
}
void gtk_icon_source_set_filename (GtkIconSource *s, const gchar *filename) { icon_source_clear (s); s->filename = g_strdup (filename); }
void gtk_icon_source_set_icon_name (GtkIconSource *s, const gchar *icon_name) { icon_source_clear (s); s->icon_name = g_strdup (icon_name); }
void gtk_icon_source_set_pixbuf (GtkIconSource *s, GdkPixbuf *pixbuf)
{
  icon_source_clear (s);
  s->pixbuf = pixbuf ? (GdkPixbuf *) g_object_ref (pixbuf) : nullptr;
}
const gchar *gtk_icon_source_get_filename (const GtkIconSource *s) { return s->filename; }
const gchar *gtk_icon_source_get_icon_name (const GtkIconSource *s) { return s->icon_name; }
GdkPixbuf *gtk_icon_source_get_pixbuf (const GtkIconSource *s) { return s->pixbuf; }
void gtk_icon_source_set_direction (GtkIconSource *s, GtkTextDirection d) { s->direction = d; }
void gtk_icon_source_set_state (GtkIconSource *s, GtkStateType st) { s->state = st; }
void gtk_icon_source_set_size (GtkIconSource *s, GtkIconSize size) { s->size = size; }
GtkTextDirection gtk_icon_source_get_direction (const GtkIconSource *s) { return s->direction; }
GtkStateType gtk_icon_source_get_state (const GtkIconSource *s) { return s->state; }
GtkIconSize gtk_icon_source_get_size (const GtkIconSource *s) { return s->size; }
void gtk_icon_source_set_direction_wildcarded (GtkIconSource *s, gboolean setting) { s->any_direction = setting; }
void gtk_icon_source_set_state_wildcarded (GtkIconSource *s, gboolean setting) { s->any_state = setting; }
void gtk_icon_source_set_size_wildcarded (GtkIconSource *s, gboolean setting) { s->any_size = setting; }
gboolean gtk_icon_source_get_direction_wildcarded (const GtkIconSource *s) { return s->any_direction; }
gboolean gtk_icon_source_get_state_wildcarded (const GtkIconSource *s) { return s->any_state; }
gboolean gtk_icon_source_get_size_wildcarded (const GtkIconSource *s) { return s->any_size; }

static const GtkIconSize icon_sizes[] = { GTK_ICON_SIZE_MENU, GTK_ICON_SIZE_SMALL_TOOLBAR, GTK_ICON_SIZE_LARGE_TOOLBAR,
                                          GTK_ICON_SIZE_BUTTON, GTK_ICON_SIZE_DND, GTK_ICON_SIZE_DIALOG };

/* the source's pictures go into the set's QIcon: a pixbuf or file at the
 * size it was made for, an icon name at every size the theme has */
void gtk_icon_set_add_source (GtkIconSet *set, const GtkIconSource *source)
{
  g_return_if_fail (set && source);
  if (!source->filename && !source->icon_name && !source->pixbuf) {
    g_warning ("Useless empty GtkIconSource");
    return;
  }
  set->sources << gtk_icon_source_copy (source);
  set->generation = -1;   /* built again, from all sources, when shown */
}

/* the set's picture from its sources, themed ones looked up in the icon
 * theme as it is now */
static void icon_set_add_picture (GtkIconSet *set, const GtkIconSource *source)
{
  QIcon::Mode mode = source->any_state ? QIcon::Normal
                   : source->state == GTK_STATE_INSENSITIVE ? QIcon::Disabled
                   : source->state == GTK_STATE_PRELIGHT || source->state == GTK_STATE_SELECTED ? QIcon::Active : QIcon::Normal;
  if (source->icon_name) {
    QIcon themed = gtkqt_icon (source->icon_name);
    if (set->icon.isNull () && source->any_size) { set->icon = themed; return; }
    for (GtkIconSize sz : icon_sizes) {
      if (!source->any_size && sz != source->size) continue;
      int px = gtkqt_icon_size_px (sz);
      set->icon.addPixmap (themed.pixmap (px, px), mode);
    }
  } else if (source->pixbuf) {
    set->icon.addPixmap (QPixmap::fromImage (gtkqt_pixbuf_image (source->pixbuf)), mode);
  } else {
    set->icon.addFile (QString::fromLocal8Bit (source->filename), QSize (), mode);
  }
}

} /* extern "C" */

/* a source naming the set's own stock id (GIMP's) is the theme's icon,
 * not the set again */
static QIcon icon_set_icon (GtkIconSet *set)
{
  if (set->sources.isEmpty () || set->generation == icon_theme_generation) return set->icon;
  static QSet<GtkIconSet *> building;
  if (building.contains (set)) return set->icon;
  building.insert (set);
  set->icon = QIcon ();
  for (GtkIconSource *src : set->sources) icon_set_add_picture (set, src);
  set->generation = icon_theme_generation;
  building.remove (set);
  return set->icon;
}

/* gtkqt_icon: a stock id the program's default factories hold */
bool gtkqt_icon_set_lookup (const QString &id, QIcon *out)
{
  GtkIconSet *set = default_icon_sets ().value (id);
  if (!set) return false;
  static QSet<QString> resolving;   /* a source with the id as its icon name: the theme's */
  if (resolving.contains (id)) return false;
  resolving.insert (id);
  *out = icon_set_icon (set);
  resolving.remove (id);
  return true;
}

extern "C" {

GtkIconSet *gtk_icon_set_copy (GtkIconSet *set)
{
  GtkIconSet *c = gtk_icon_set_new ();
  c->icon = set->icon;
  c->generation = set->generation;
  for (GtkIconSource *s : set->sources) c->sources << gtk_icon_source_copy (s);
  return c;
}

/* the sizes the set has pictures for; a source for any size gives them all */
void gtk_icon_set_get_sizes (GtkIconSet *set, GtkIconSize **sizes, gint *n_sizes)
{
  QList<GtkIconSize> out;
  bool all = set->sources.isEmpty ();
  for (GtkIconSource *s : set->sources) {
    if (s->any_size) all = true;
    else if (!out.contains (s->size)) out << s->size;
  }
  if (all) { out.clear (); for (GtkIconSize sz : icon_sizes) out << sz; }
  if (n_sizes) *n_sizes = out.size ();
  if (sizes) {
    *sizes = g_new (GtkIconSize, out.size ());
    for (int k = 0; k < out.size (); k++) (*sizes)[k] = out[k];
  }
}

static GdkPixbuf *icon_pixbuf (const QIcon &icon, GtkIconSize size, GtkStateType state)
{
  if (icon.isNull ()) return nullptr;
  int px = (int) size == -1 ? 48 : gtkqt_icon_size_px (size);
  QPixmap pm = icon.pixmap (px, px, state == GTK_STATE_INSENSITIVE ? QIcon::Disabled : QIcon::Normal);
  return pm.isNull () ? nullptr : gtkqt_pixbuf_from_image (pm.toImage ());
}

GdkPixbuf *gtk_icon_set_render_icon (GtkIconSet *set, GtkStyle *, GtkTextDirection, GtkStateType state, GtkIconSize size,
                                     GtkWidget *, const gchar *)
{
  g_return_val_if_fail (set, nullptr);
  return icon_pixbuf (icon_set_icon (set), size, state);
}

/* a stock icon at an icon size, as the widget would show it */
GdkPixbuf *gtk_widget_render_icon (GtkWidget *widget, const gchar *stock_id, GtkIconSize size, const gchar *detail)
{
  (void) detail;
  g_return_val_if_fail (stock_id, nullptr);
  GtkStateType state = widget && !gtk_widget_is_sensitive (widget) ? GTK_STATE_INSENSITIVE : GTK_STATE_NORMAL;
  return icon_pixbuf (gtkqt_icon (stock_id), size, state);
}
GdkPixbuf *gtk_widget_render_icon_pixbuf (GtkWidget *widget, const gchar *stock_id, GtkIconSize size)
{
  return gtk_widget_render_icon (widget, stock_id, size, nullptr);
}
G_DEFINE_BOXED_TYPE (GtkIconSet, gtk_icon_set, gtk_icon_set_ref, gtk_icon_set_unref)

gboolean gtk_icon_size_lookup (GtkIconSize size, gint *width, gint *height)
{
  int px = gtkqt_icon_size_px (size);
  if (width) *width = px;
  if (height) *height = px;
  return TRUE;
}

} /* extern "C" */

/* ---------- GtkIconTheme: Qt's icon theme, the files behind it, and the
 * icons programs add as built in ---------- */
struct _GtkIconTheme { GObject parent_instance; };
typedef struct { GObjectClass parent_class; } GtkIconThemeClass;
G_DEFINE_TYPE (GtkIconTheme, gtk_icon_theme, G_TYPE_OBJECT)
static void gtk_icon_theme_init (GtkIconTheme *) {}

/* GTK looks icons up again when the theme or its search path changes
 * (GIMP 2.10 sets its theme after making the toolbox): widgets showing a
 * named icon reload it, once the changes of this turn are done */
static void icon_theme_changed (GtkIconTheme *theme)
{
  if (theme != gtk_icon_theme_get_default ()) return;
  icon_theme_generation++;   /* icon sets look their themed sources up again */
  static bool pending = false;
  if (pending || !QCoreApplication::instance ()) return;
  pending = true;
  QTimer::singleShot (0, qApp, [] {
    pending = false;
    for (QWidget *q : QApplication::allWidgets ()) {
      GtkWidget *w = gtkqt_from_qobject (q);
      if (!w || !w->priv || w->priv->destroyed || gtkqt_qw (w) != q) continue;
      if (GTK_IS_IMAGE (w)) gtkqt_image_reload_icon (w);
      else if (GTK_IS_TOOL_BUTTON (w)) gtkqt_tool_button_reload_icon (w);
    }
  });
}

static void gtk_icon_theme_class_init (GtkIconThemeClass *klass)
{
  g_signal_new_class_handler ("changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_CALLBACK (icon_theme_changed),
                              nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

struct _GtkIconInfo {
  GObject parent_instance;
  gchar *name;
  gchar *filename;
  GdkPixbuf *builtin;
  gint size;
  gint base_size;
  GtkIconLookupFlags flags;
};
typedef struct { GObjectClass parent_class; } GtkIconInfoClass;
G_DEFINE_TYPE (GtkIconInfo, gtk_icon_info, G_TYPE_OBJECT)
static void gtk_icon_info_init (GtkIconInfo *) {}
static void icon_info_finalize (GObject *o)
{
  auto *i = (GtkIconInfo *) o;
  g_free (i->name);
  g_free (i->filename);
  if (i->builtin) g_object_unref (i->builtin);
  G_OBJECT_CLASS (gtk_icon_info_parent_class)->finalize (o);
}
static void gtk_icon_info_class_init (GtkIconInfoClass *klass) { G_OBJECT_CLASS (klass)->finalize = icon_info_finalize; }

namespace {
/* name -> (size -> pixbuf) */
QHash<QString, QMap<int, GdkPixbuf *>> &builtin_icons () { static QHash<QString, QMap<int, GdkPixbuf *>> h; return h; }

/* the icon's file in the theme (then its fallbacks and hicolor), nearest to size */
QString icon_file (const QString &name, int size, int *base_size)
{
  static QHash<QString, QString> cache;
  QString key = name + QLatin1Char ('@') + QString::number (size) + QLatin1Char ('@') + QIcon::themeName ();
  if (cache.contains (key)) return cache.value (key);
  QStringList themes { QIcon::themeName () };
#if QT_VERSION >= QT_VERSION_CHECK (5, 12, 0)
  if (!QIcon::fallbackThemeName ().isEmpty ()) themes << QIcon::fallbackThemeName ();
#endif
  themes << QStringLiteral ("hicolor");
  QString best;
  int best_score = INT_MAX, best_size = 0;
  for (const QString &theme : themes) {
    for (const QString &dir : QIcon::themeSearchPaths ()) {
      QDir root (dir + QLatin1Char ('/') + theme);
      if (!root.exists ()) continue;
      QDirIterator it (root.path (), { name + ".png", name + ".svg", name + ".svgz", name + ".xpm" }, QDir::Files,
                       QDirIterator::Subdirectories);
      while (it.hasNext ()) {
        QString f = it.next ();
        /* ".../48x48/apps/x.png", ".../apps/48/x.svg", ".../scalable/..." */
        int sz = 0;
        static const QRegularExpression rx (QStringLiteral ("/(\\d+)(?:x\\d+)?(?:@\\d+)?/"));
        QRegularExpressionMatch m = rx.match (f);
        if (m.hasMatch ()) sz = m.captured (1).toInt ();
        bool scalable = f.contains (QLatin1String ("/scalable/")) || f.endsWith (QLatin1String (".svg"));
        int score = scalable ? 1000 : sz >= size ? sz - size : 2000 + (size - sz);
        if (score < best_score) { best_score = score; best = f; best_size = scalable ? size : sz; }
      }
      if (!best.isEmpty () && best_score == 0) break;
    }
    if (!best.isEmpty ()) break;
  }
  cache.insert (key, best);
  if (base_size) *base_size = best_size;
  return best;
}

GdkPixbuf *builtin_pixbuf (const QString &name, int size)
{
  auto it = builtin_icons ().constFind (name);
  if (it == builtin_icons ().constEnd () || it->isEmpty ()) return nullptr;
  /* the nearest size at or above, else the largest */
  auto s = it->lowerBound (size);
  if (s == it->constEnd ()) --s;
  return s.value ();
}
}

extern "C" {

GQuark gtk_icon_theme_error_quark (void) { return g_quark_from_static_string ("gtk-icon-theme-error-quark"); }
GtkIconTheme *gtk_icon_theme_new (void) { return (GtkIconTheme *) g_object_new (GTK_TYPE_ICON_THEME, nullptr); }
GtkIconTheme *gtk_icon_theme_get_default (void);
}   /* extern "C" */

/* An icon theme object of its own (gtk_icon_theme_new) keeps its own theme
 * name and search path: GIMP previews every icon theme with one. Qt has
 * one global theme, so a lookup through such an object switches to its
 * settings for that lookup only; the default theme is the program's. */
namespace {
struct IconThemeOwn { bool has_name = false; QString name; bool has_paths = false; QStringList paths; };
IconThemeOwn *icon_theme_own (GtkIconTheme *t, bool create)
{
  if (!t || t == gtk_icon_theme_get_default ()) return nullptr;
  auto *o = static_cast<IconThemeOwn *> (g_object_get_data (G_OBJECT (t), "gtkqt-icon-theme-own"));
  if (!o && create) {
    o = new IconThemeOwn;
    g_object_set_data_full (G_OBJECT (t), "gtkqt-icon-theme-own", o, [] (gpointer p) { delete static_cast<IconThemeOwn *> (p); });
  }
  return o;
}
class IconThemeScope {
  bool active = false;
  QString old_name;
  QStringList old_paths;
public:
  explicit IconThemeScope (GtkIconTheme *t)
  {
    gtkqt_ensure_app ();
    IconThemeOwn *o = icon_theme_own (t, false);
    if (!o || (!o->has_name && !o->has_paths)) return;
    active = true;
    old_name = QIcon::themeName ();
    old_paths = QIcon::themeSearchPaths ();
    if (o->has_paths && o->paths != old_paths) QIcon::setThemeSearchPaths (o->paths);
    if (o->has_name && o->name != old_name) QIcon::setThemeName (o->name);
  }
  ~IconThemeScope ()
  {
    if (!active) return;
    if (QIcon::themeSearchPaths () != old_paths) QIcon::setThemeSearchPaths (old_paths);
    if (QIcon::themeName () != old_name) QIcon::setThemeName (old_name);
  }
};
/* the search path a theme object starts from: the program's */
QStringList icon_theme_paths (GtkIconTheme *t)
{
  IconThemeOwn *o = icon_theme_own (t, false);
  return o && o->has_paths ? o->paths : QIcon::themeSearchPaths ();
}
void icon_theme_set_paths (GtkIconTheme *t, const QStringList &p)
{
  if (IconThemeOwn *o = icon_theme_own (t, true)) { o->has_paths = true; o->paths = p; }
  else QIcon::setThemeSearchPaths (p);
}
}

extern "C" {
GtkIconTheme *gtk_icon_theme_get_default (void)
{
  static GtkIconTheme *t = gtk_icon_theme_new ();
  return t;
}
GtkIconTheme *gtk_icon_theme_get_for_screen (GdkScreen *) { return gtk_icon_theme_get_default (); }
void gtk_icon_theme_set_screen (GtkIconTheme *, GdkScreen *) {}

gboolean gtk_icon_theme_has_icon (GtkIconTheme *theme, const gchar *icon_name)
{
  IconThemeScope scope (theme);
  if (!icon_name) return FALSE;
  QString n = gtkqt_str (icon_name);
  return builtin_icons ().contains (n) || QIcon::hasThemeIcon (n) || (g_str_has_prefix (icon_name, "gtk-") && !gtkqt_icon (icon_name).isNull ());
}

GtkIconInfo *gtk_icon_theme_lookup_icon (GtkIconTheme *theme, const gchar *icon_name, gint size, GtkIconLookupFlags flags)
{
  IconThemeScope scope (theme);
  gtkqt_ensure_app ();
  if (!icon_name) return nullptr;
  QString n = gtkqt_str (icon_name);
  int base = 0;
  QString file = icon_file (n, size, &base);
  GdkPixbuf *bi = file.isEmpty () ? builtin_pixbuf (n, size) : nullptr;
  bool themed = !file.isEmpty () || QIcon::hasThemeIcon (n) || (g_str_has_prefix (icon_name, "gtk-") && !gtkqt_icon (icon_name).isNull ());
  if (!themed && !bi) {
    /* GENERIC_FALLBACK: "a-b-c", then "a-b", then "a" */
    if ((flags & GTK_ICON_LOOKUP_GENERIC_FALLBACK) && n.contains ('-'))
      return gtk_icon_theme_lookup_icon (theme, n.left (n.lastIndexOf ('-')).toUtf8 ().constData (), size, flags);
    return nullptr;
  }
  auto *i = (GtkIconInfo *) g_object_new (GTK_TYPE_ICON_INFO, nullptr);
  i->name = g_strdup (icon_name);
  i->filename = file.isEmpty () ? nullptr : g_strdup (file.toUtf8 ().constData ());
  i->builtin = bi ? (GdkPixbuf *) g_object_ref (bi) : nullptr;
  i->size = size;
  i->base_size = bi ? gdk_pixbuf_get_width (bi) : base;
  i->flags = flags;
  return i;
}

GtkIconInfo *gtk_icon_theme_choose_icon (GtkIconTheme *theme, const gchar *icon_names[], gint size, GtkIconLookupFlags flags)
{
  for (int k = 0; icon_names && icon_names[k]; k++)
    if (GtkIconInfo *i = gtk_icon_theme_lookup_icon (theme, icon_names[k], size, (GtkIconLookupFlags) (flags & ~GTK_ICON_LOOKUP_GENERIC_FALLBACK)))
      return i;
  if (flags & GTK_ICON_LOOKUP_GENERIC_FALLBACK)
    for (int k = 0; icon_names && icon_names[k]; k++)
      if (GtkIconInfo *i = gtk_icon_theme_lookup_icon (theme, icon_names[k], size, flags)) return i;
  return nullptr;
}

GtkIconInfo *gtk_icon_theme_lookup_by_gicon (GtkIconTheme *theme, GIcon *icon, gint size, GtkIconLookupFlags flags)
{
  if (G_IS_THEMED_ICON (icon))
    return gtk_icon_theme_choose_icon (theme, (const gchar **) g_themed_icon_get_names (G_THEMED_ICON (icon)), size, flags);
  if (G_IS_FILE_ICON (icon)) {
    gchar *path = g_file_get_path (g_file_icon_get_file (G_FILE_ICON (icon)));
    if (!path) return nullptr;
    auto *i = (GtkIconInfo *) g_object_new (GTK_TYPE_ICON_INFO, nullptr);
    i->name = g_path_get_basename (path);
    i->filename = path;
    i->size = i->base_size = size;
    i->flags = flags;
    return i;
  }
  if (GDK_IS_PIXBUF (icon)) {
    auto *i = (GtkIconInfo *) g_object_new (GTK_TYPE_ICON_INFO, nullptr);
    i->builtin = (GdkPixbuf *) g_object_ref (icon);
    i->size = size;
    i->base_size = gdk_pixbuf_get_width (GDK_PIXBUF (icon));
    return i;
  }
  return nullptr;
}

void gtk_icon_theme_add_builtin_icon (const gchar *icon_name, gint size, GdkPixbuf *pixbuf)
{
  if (!icon_name || !pixbuf) return;
  QString n = gtkqt_str (icon_name);
  GdkPixbuf *&slot = builtin_icons ()[n][size];
  if (slot) g_object_unref (slot);
  slot = (GdkPixbuf *) g_object_ref (pixbuf);
  /* widgets naming the icon find it too, unless the theme has it */
  gtkqt_ensure_app ();
  if (!QIcon::hasThemeIcon (n)) {
    QIcon icon = gtkqt_user_icons.value (n);
    icon.addPixmap (QPixmap::fromImage (gtkqt_pixbuf_image (pixbuf)));
    gtkqt_user_icons.insert (n, icon);
  }
}

void gtk_icon_theme_append_search_path (GtkIconTheme *theme, const gchar *path)
{
  gtkqt_ensure_app ();
  QStringList p = icon_theme_paths (theme);
  if (path && !p.contains (gtkqt_str (path))) { p << gtkqt_str (path); icon_theme_set_paths (theme, p); g_signal_emit_by_name (theme, "changed"); }
}
void gtk_icon_theme_prepend_search_path (GtkIconTheme *theme, const gchar *path)
{
  gtkqt_ensure_app ();
  QStringList p = icon_theme_paths (theme);
  if (path && !p.contains (gtkqt_str (path))) { p.prepend (gtkqt_str (path)); icon_theme_set_paths (theme, p); g_signal_emit_by_name (theme, "changed"); }
}
void gtk_icon_theme_add_resource_path (GtkIconTheme *theme, const gchar *path)
{
  if (path) gtk_icon_theme_append_search_path (theme, (QByteArray (":") + path).constData ());
}
/* a custom theme on the default theme replaces the desktop's for this
 * program; on a theme object of its own it is that object's */
void gtk_icon_theme_set_custom_theme (GtkIconTheme *theme, const gchar *name)
{
  gtkqt_ensure_app ();
  static QString desktop = QIcon::themeName ();
  if (IconThemeOwn *o = icon_theme_own (theme, true)) {
    o->has_name = name != nullptr;
    o->name = name ? gtkqt_str (name) : QString ();
  } else {
    QIcon::setThemeName (name ? gtkqt_str (name) : desktop);
  }
  g_signal_emit_by_name (theme, "changed");
}

void gtk_icon_theme_set_search_path (GtkIconTheme *theme, const gchar *path[], gint n_elements)
{
  gtkqt_ensure_app ();
  QStringList p;
  for (gint i = 0; path && (n_elements < 0 ? path[i] != nullptr : i < n_elements); i++) p << gtkqt_str (path[i]);
  icon_theme_set_paths (theme, p);
  g_signal_emit_by_name (theme, "changed");
}

void gtk_icon_theme_get_search_path (GtkIconTheme *theme, gchar **path[], gint *n_elements)
{
  gtkqt_ensure_app ();
  QStringList p = icon_theme_paths (theme);
  if (n_elements) *n_elements = p.size ();
  if (!path) return;
  *path = g_new0 (gchar *, p.size () + 1);
  for (int i = 0; i < p.size (); i++) (*path)[i] = g_strdup (p[i].toUtf8 ().constData ());
}

/* the names in the current theme (and its fallbacks), optionally in one
 * context directory ("Actions", "Apps" ...: index.theme's Context=) */
GList *gtk_icon_theme_list_icons (GtkIconTheme *theme, const gchar *context)
{
  IconThemeScope scope (theme);
  QSet<QString> names;
  QStringList themes { QIcon::themeName () };
#if QT_VERSION >= QT_VERSION_CHECK (5, 12, 0)
  if (!QIcon::fallbackThemeName ().isEmpty ()) themes << QIcon::fallbackThemeName ();
#endif
  themes << QStringLiteral ("hicolor");
  for (const QString &theme : themes)
    for (const QString &dir : QIcon::themeSearchPaths ()) {
      QString root = dir + QLatin1Char ('/') + theme;
      QSettings index (root + QStringLiteral ("/index.theme"), QSettings::IniFormat);
      QStringList dirs = index.value (QStringLiteral ("Icon Theme/Directories")).toStringList ();
      for (const QString &d : dirs) {
        if (context && index.value (d + QStringLiteral ("/Context")).toString () != gtkqt_str (context)) continue;
        QDirIterator it (root + QLatin1Char ('/') + d, { "*.png", "*.svg", "*.svgz", "*.xpm" }, QDir::Files);
        while (it.hasNext ()) names.insert (QFileInfo (it.next ()).completeBaseName ());
      }
    }
  if (!context) for (auto it = builtin_icons ().constBegin (); it != builtin_icons ().constEnd (); ++it) names.insert (it.key ());
  GList *l = nullptr;
  for (const QString &n : names) l = g_list_prepend (l, g_strdup (n.toUtf8 ().constData ()));
  return l;
}

/* the theme's Example= icon */
gchar *gtk_icon_theme_get_example_icon_name (GtkIconTheme *theme)
{
  IconThemeScope scope (theme);
  for (const QString &dir : QIcon::themeSearchPaths ()) {
    QSettings index (dir + QLatin1Char ('/') + QIcon::themeName () + QStringLiteral ("/index.theme"), QSettings::IniFormat);
    QString ex = index.value (QStringLiteral ("Icon Theme/Example")).toString ();
    if (!ex.isEmpty ()) return g_strdup (ex.toUtf8 ().constData ());
  }
  return nullptr;
}

/* an icon at size x scale, as an image surface with that device scale */
cairo_surface_t *gtk_icon_theme_load_surface (GtkIconTheme *theme, const gchar *icon_name, gint size, gint scale,
                                              GdkWindow *, GtkIconLookupFlags flags, GError **error)
{
  if (scale < 1) scale = 1;
  GdkPixbuf *pb = gtk_icon_theme_load_icon (theme, icon_name, size * scale, flags, error);
  if (!pb) return nullptr;
  cairo_surface_t *s = gdk_cairo_surface_create_from_pixbuf (pb, scale, nullptr);
  g_object_unref (pb);
  return s;
}
gboolean gtk_icon_theme_rescan_if_needed (GtkIconTheme *) { return FALSE; }
gint *gtk_icon_theme_get_icon_sizes (GtkIconTheme *theme, const gchar *icon_name)
{
  IconThemeScope scope (theme);
  QList<int> sizes;
  QString n = gtkqt_str (icon_name);
  for (int s : builtin_icons ().value (n).keys ()) sizes << s;
  QIcon icon = gtkqt_icon (icon_name);
  for (const QSize &s : icon.availableSizes ()) if (!sizes.contains (s.width ())) sizes << s.width ();
  gint *out = g_new0 (gint, sizes.size () + 1);
  for (int k = 0; k < sizes.size (); k++) out[k] = sizes[k];
  return out;
}

GdkPixbuf *gtk_icon_theme_load_icon (GtkIconTheme *theme, const gchar *icon_name, gint size, GtkIconLookupFlags flags, GError **error)
{
  IconThemeScope scope (theme);   /* the icon is loaded in the theme it was found in */
  GtkIconInfo *i = gtk_icon_theme_lookup_icon (theme, icon_name, size, flags);
  if (!i) {
    g_set_error (error, GTK_ICON_THEME_ERROR, GTK_ICON_THEME_NOT_FOUND, "Icon '%s' not present in theme", icon_name ? icon_name : "");
    return nullptr;
  }
  GdkPixbuf *pb = gtk_icon_info_load_icon (i, error);
  g_object_unref (i);
  return pb;
}

const gchar *gtk_icon_info_get_filename (GtkIconInfo *i) { return i ? i->filename : nullptr; }
GdkPixbuf *gtk_icon_info_get_builtin_pixbuf (GtkIconInfo *i) { return i ? i->builtin : nullptr; }
gint gtk_icon_info_get_base_size (GtkIconInfo *i) { return i ? i->base_size : 0; }
GtkIconInfo *gtk_icon_info_copy (GtkIconInfo *i) { return i ? (GtkIconInfo *) g_object_ref (i) : nullptr; }
void gtk_icon_info_free (GtkIconInfo *i) { if (i) g_object_unref (i); }

/* the icon at the size asked for (FORCE_SIZE or not: Qt scales to fit) */
GdkPixbuf *gtk_icon_info_load_icon (GtkIconInfo *i, GError **error)
{
  if (!i) return nullptr;
  int size = i->size > 0 ? i->size : 16;
  if (i->builtin) {
    int w = gdk_pixbuf_get_width (i->builtin), h = gdk_pixbuf_get_height (i->builtin);
    if (w == size || !(i->flags & GTK_ICON_LOOKUP_FORCE_SIZE)) return (GdkPixbuf *) g_object_ref (i->builtin);
    return gdk_pixbuf_scale_simple (i->builtin, size, qMax (1, h * size / qMax (1, w)), GDK_INTERP_BILINEAR);
  }
  QIcon icon = i->filename ? QIcon (QString::fromUtf8 (i->filename)) : gtkqt_icon (i->name);
  if (icon.isNull () && i->name) icon = gtkqt_icon (i->name);
  QPixmap pm = icon.pixmap (size, size);
  if (pm.isNull ()) {
    g_set_error (error, GTK_ICON_THEME_ERROR, GTK_ICON_THEME_FAILED, "Failed to load icon '%s'", i->name ? i->name : "");
    return nullptr;
  }
  return gtkqt_pixbuf_from_image (pm.toImage ().convertToFormat (QImage::Format_ARGB32));
}

GdkPixbuf *gtk_icon_info_load_symbolic (GtkIconInfo *i, const GdkRGBA *, const GdkRGBA *, const GdkRGBA *, const GdkRGBA *,
                                        gboolean *was_symbolic, GError **error)
{
  if (was_symbolic) *was_symbolic = i && i->name && g_str_has_suffix (i->name, "-symbolic");
  return gtk_icon_info_load_icon (i, error);
}

gboolean gtk_icon_size_lookup_for_settings (GtkSettings *, GtkIconSize size, gint *width, gint *height)
{
  return gtk_icon_size_lookup (size, width, height);
}

} /* extern "C" */
extern "C" {

void gtk_window_set_icon (GtkWindow *window, GdkPixbuf *icon)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window)))
    qw->setWindowIcon (icon ? QIcon (QPixmap::fromImage (gtkqt_pixbuf_image (icon))) : QIcon ());
}
void gtk_window_set_default_icon (GdkPixbuf *icon)
{
  gtkqt_ensure_app ();
  if (icon) QApplication::setWindowIcon (QIcon (QPixmap::fromImage (gtkqt_pixbuf_image (icon))));
}

/* ======================================================================
 * Accelerators connected to closures
 * ====================================================================== */
void gtk_accel_group_connect (GtkAccelGroup *group, guint key, GdkModifierType mods, guint, GClosure *closure)
{
  if (!group || !closure) return;
  gtkqt_ensure_app ();
  gchar *name = gtk_accelerator_name (key, mods);
  QKeySequence seq = gtkqt_accel_to_keyseq (name);
  g_free (name);
  auto *act = new QAction (qApp);
  act->setShortcut (seq);
  act->setShortcutContext (Qt::WindowShortcut);
  g_closure_ref (closure);
  g_closure_sink (closure);
  if (!closure->marshal) g_closure_set_marshal (closure, g_cclosure_marshal_generic);
  gtkqt_accel_set_info (act, closure, group, key, mods);
  QObject::connect (act, &QAction::triggered, act, [group, key, mods, closure] {
    GtkQtEmitGuard guard;
    GValue params[4] = { G_VALUE_INIT, G_VALUE_INIT, G_VALUE_INIT, G_VALUE_INIT };
    GValue ret = G_VALUE_INIT;
    g_value_init (&params[0], G_TYPE_OBJECT); g_value_set_object (&params[0], group);
    g_value_init (&params[1], G_TYPE_OBJECT);
    QWidget *win = QApplication::activeWindow ();
    g_value_set_object (&params[1], win ? (GObject *) gtkqt_from_qobject (win) : nullptr);
    g_value_init (&params[2], G_TYPE_UINT); g_value_set_uint (&params[2], key);
    g_value_init (&params[3], G_TYPE_UINT); g_value_set_uint (&params[3], mods);
    g_value_init (&ret, G_TYPE_BOOLEAN);
    g_closure_invoke (closure, &ret, 4, params, nullptr);
    for (GValue &v : params) g_value_unset (&v);
    g_value_unset (&ret);
  });
  QObject::connect (act, &QObject::destroyed, [closure] { g_closure_unref (closure); });
  g_object_weak_ref (G_OBJECT (group), [] (gpointer a, GObject *) { delete static_cast<QAction *> (a); }, act);
  gtkqt_accel_group_add_action (group, act);
  gtkqt_accel_group_changed (group, key, mods, closure);
}

/* the closure's actions keep existing (the group holds them) but answer no key */
gboolean gtk_accel_group_disconnect (GtkAccelGroup *group, GClosure *closure)
{
  gboolean found = FALSE;
  guint key = 0;
  GdkModifierType mods = (GdkModifierType) 0;
  if (GtkAccelKey *k = group && closure ? gtk_accel_group_find (group, [] (GtkAccelKey *, GClosure *c, gpointer d) -> gboolean {
        return c == (GClosure *) d; }, closure) : nullptr) {
    key = k->accel_key;
    mods = k->accel_mods;
  }
  for (QAction *a : qApp->findChildren<QAction *> (QString (), Qt::FindDirectChildrenOnly))
    if (a->property ("gtkqt-closure").value<void *> () == (void *) closure) {
      a->setShortcut (QKeySequence ());
      a->setProperty ("gtkqt-closure", QVariant::fromValue<void *> (nullptr));
      found = TRUE;
    }
  if (found) gtkqt_accel_group_changed (group, key, mods, closure);
  return found;
}

/* a closure connected by accel path takes the path's new key */
void gtkqt_accel_closure_rebind (GClosure *closure, guint key, GdkModifierType mods)
{
  GtkAccelGroup *group = gtk_accel_group_from_accel_closure (closure);
  gchar *name = gtk_accelerator_name (key, mods);
  QKeySequence seq = key ? gtkqt_accel_to_keyseq (name) : QKeySequence ();
  g_free (name);
  for (QAction *a : qApp->findChildren<QAction *> (QString (), Qt::FindDirectChildrenOnly))
    if (a->property ("gtkqt-closure").value<void *> () == (void *) closure) {
      a->setShortcut (seq);
      gtkqt_accel_set_info (a, closure, group, key, mods);
    }
  gtkqt_accel_group_changed (group, key, mods, closure);
}

gboolean gtk_widget_remove_accelerator (GtkWidget *widget, GtkAccelGroup *, guint key, GdkModifierType mods)
{
  gchar *name = gtk_accelerator_name (key, mods);
  QKeySequence seq = gtkqt_accel_to_keyseq (name);
  g_free (name);
  QObject *o = gtkqt_obj (widget);
  QList<QAction *> acts;
  if (auto *a = qobject_cast<QAction *> (o)) acts << a;
  acts << o->findChildren<QAction *> (QString (), Qt::FindDirectChildrenOnly);
  for (QAction *a : acts) {
    QList<QKeySequence> all = a->shortcuts ();
    if (all.removeAll (seq)) { a->setShortcuts (all); return TRUE; }
  }
  return FALSE;
}

/* ======================================================================
 * GtkClipboard
 * ====================================================================== */
struct _GtkClipboard { QClipboard::Mode mode; };

GtkClipboard *gtk_clipboard_get (GdkAtom selection)
{
  static GtkClipboard clip { QClipboard::Clipboard }, primary { QClipboard::Selection };
  gtkqt_ensure_app ();
  return selection == GDK_SELECTION_PRIMARY ? &primary : &clip;
}
GtkClipboard *gtk_widget_get_clipboard (GtkWidget *, GdkAtom selection) { return gtk_clipboard_get (selection); }

static QClipboard::Mode clip_mode (GtkClipboard *c)
{
  QClipboard::Mode m = c ? c->mode : QClipboard::Clipboard;
  if (m == QClipboard::Selection && !QGuiApplication::clipboard ()->supportsSelection ()) m = QClipboard::Clipboard;
  return m;
}
void gtk_clipboard_set_text (GtkClipboard *c, const gchar *text, gint len)
{
  QGuiApplication::clipboard ()->setText (len < 0 ? gtkqt_str (text) : QString::fromUtf8 (text, len), clip_mode (c));
}
gchar *gtk_clipboard_wait_for_text (GtkClipboard *c)
{
  const QMimeData *m = QGuiApplication::clipboard ()->mimeData (clip_mode (c));
  if (!m || !m->hasText ()) return nullptr;
  return g_strdup (m->text ().toUtf8 ().constData ());
}
gchar **gtk_clipboard_wait_for_uris (GtkClipboard *c)
{
  const QMimeData *m = QGuiApplication::clipboard ()->mimeData (clip_mode (c));
  if (!m || !m->hasUrls ()) return nullptr;
  QList<QUrl> urls = m->urls ();
  auto **v = g_new0 (gchar *, urls.size () + 1);
  for (int i = 0; i < urls.size (); i++) v[i] = g_strdup (urls[i].toString (QUrl::FullyEncoded).toUtf8 ().constData ());
  return v;
}
gboolean gtk_clipboard_wait_is_uris_available (GtkClipboard *c)
{
  const QMimeData *m = QGuiApplication::clipboard ()->mimeData (clip_mode (c));
  return m && m->hasUrls ();
}
void gtk_clipboard_request_uris (GtkClipboard *c, GtkClipboardURIReceivedFunc callback, gpointer data)
{
  gchar **u = gtk_clipboard_wait_for_uris (c);
  if (callback) callback (c, u, data);
  g_strfreev (u);
}
gboolean gtk_clipboard_wait_is_text_available (GtkClipboard *c)
{
  const QMimeData *m = QGuiApplication::clipboard ()->mimeData (clip_mode (c));
  return m && m->hasText ();
}
void gtk_clipboard_request_text (GtkClipboard *c, GtkClipboardTextReceivedFunc callback, gpointer data)
{
  gchar *t = gtk_clipboard_wait_for_text (c);
  if (callback) callback (c, t, data);
  g_free (t);
}
void gtk_clipboard_clear (GtkClipboard *c) { QGuiApplication::clipboard ()->clear (clip_mode (c)); }
void gtk_clipboard_store (GtkClipboard *) {}
void gtk_clipboard_set_can_store (GtkClipboard *, gconstpointer, gint) {}

} /* extern "C" */

/* GTK selection targets and Qt MIME types: the text targets are Qt's
   text/plain, image types keep their MIME name, anything else (a program's
   own atom) is used as the format name as it is */
static bool target_is_text (const QByteArray &t)
{
  return t == "UTF8_STRING" || t == "STRING" || t == "TEXT" || t == "COMPOUND_TEXT" || t.startsWith ("text/plain");
}
static QByteArray atom_bytes (GdkAtom a)
{
  gchar *n = gdk_atom_name (a);
  QByteArray b (n ? n : "");
  g_free (n);
  return b;
}
static QString target_mime (const QByteArray &t) { return target_is_text (t) ? QStringLiteral ("text/plain") : QString::fromUtf8 (t); }

/* the program's clipboard contents, produced on request by its get_func */
class GtkQtClipData : public QMimeData {
public:
  GtkClipboard *clip;
  QList<QPair<QByteArray, guint>> targets;   /* target, info */
  GtkClipboardGetFunc get;
  GtkClipboardClearFunc clear;
  gpointer data;
  bool owner;   /* data is a GObject we hold a weak pointer on */

  ~GtkQtClipData () override
  {
    if (clear && !QCoreApplication::closingDown () && (!owner || data)) clear (clip, data);
    if (owner && data) g_object_remove_weak_pointer ((GObject *) data, &data);
  }
  QByteArray fetch (const QByteArray &target, guint info, GdkAtom *type = nullptr) const
  {
    if (!get || (owner && !data)) return QByteArray ();
    GtkSelectionData sel = {};
    sel.selection = clip->mode == QClipboard::Selection ? GDK_SELECTION_PRIMARY : GDK_SELECTION_CLIPBOARD;
    sel.target = gdk_atom_intern (target.constData (), FALSE);
    sel.length = -1;
    get (clip, &sel, info, data);
    QByteArray b = sel.length >= 0 && sel.data ? QByteArray ((const char *) sel.data, sel.length) : QByteArray ();
    if (type) *type = sel.type;
    g_free (sel.data);
    return b;
  }
  const QPair<QByteArray, guint> *find (const QString &mime) const
  {
    for (const auto &t : targets) if (target_mime (t.first) == mime) return &t;
    return nullptr;
  }
  const QPair<QByteArray, guint> *image_target () const
  {
    for (const auto &t : targets) if (t.first.startsWith ("image/")) return &t;
    return nullptr;
  }
  QStringList formats () const override
  {
    QStringList f;
    for (const auto &t : targets) if (!f.contains (target_mime (t.first))) f << target_mime (t.first);
    if (image_target ()) f << QStringLiteral ("application/x-qt-image");
    return f;
  }
  bool hasFormat (const QString &mime) const override { return formats ().contains (mime); }
protected:
  QVariant retrieveData (const QString &mime, QMetaType type) const override
  {
    if (mime == QLatin1String ("application/x-qt-image")) {
      const auto *t = image_target ();
      return t ? QVariant (QImage::fromData (fetch (t->first, t->second))) : QVariant ();
    }
    const auto *t = find (mime);
    if (!t) return QVariant ();
    QByteArray b = fetch (t->first, t->second);
    if (mime == QLatin1String ("text/plain") && type.id () == QMetaType::QString) return QString::fromUtf8 (b);
    return b;
  }
};

static gboolean clipboard_set (GtkClipboard *c, const GtkTargetEntry *targets, guint n, GtkClipboardGetFunc get,
                               GtkClipboardClearFunc clear, gpointer data, bool owner)
{
  if (!c || !get) return FALSE;
  auto *m = new GtkQtClipData;
  m->clip = c;
  m->get = get;
  m->clear = clear;
  m->data = data;
  m->owner = owner;
  if (owner && data) g_object_add_weak_pointer ((GObject *) data, &m->data);
  for (guint i = 0; i < n; i++) if (targets[i].target) m->targets << qMakePair (QByteArray (targets[i].target), targets[i].info);
  QGuiApplication::clipboard ()->setMimeData (m, clip_mode (c));
  return TRUE;
}

/* the bytes of target from whoever owns the clipboard (another program too) */
static bool clipboard_fetch (GtkClipboard *c, const QByteArray &target, QByteArray *out, GdkAtom *type)
{
  const QMimeData *m = QGuiApplication::clipboard ()->mimeData (clip_mode (c));
  if (!m) return false;
  *type = gdk_atom_intern (target.constData (), FALSE);
  if (auto *own = dynamic_cast<const GtkQtClipData *> (m)) {
    for (const auto &t : own->targets)
      if (t.first == target) { *out = own->fetch (t.first, t.second, type); return true; }
    if (!target_is_text (target)) return false;
  }
  if (target_is_text (target)) {
    if (!m->hasText ()) return false;
    *out = m->text ().toUtf8 ();
    if (target != "UTF8_STRING" && !target.startsWith ("text/plain")) *type = gdk_atom_intern ("UTF8_STRING", FALSE);
    return true;
  }
  if (target.startsWith ("image/") && !m->hasFormat (QString::fromUtf8 (target)) && m->hasImage ()) {
    QBuffer buf (out);
    buf.open (QIODevice::WriteOnly);
    return qvariant_cast<QImage> (m->imageData ()).save (&buf, target.mid (6).toUpper ().constData ());
  }
  if (target == "text/uri-list" && m->hasUrls ()) {
    for (const QUrl &u : m->urls ()) *out += u.toEncoded () + "\r\n";
    return true;
  }
  if (!m->hasFormat (QString::fromUtf8 (target))) return false;
  *out = m->data (QString::fromUtf8 (target));
  return true;
}

static QList<QByteArray> clipboard_targets (GtkClipboard *c)
{
  QList<QByteArray> r;
  const QMimeData *m = QGuiApplication::clipboard ()->mimeData (clip_mode (c));
  if (!m) return r;
  if (auto *own = dynamic_cast<const GtkQtClipData *> (m)) {
    for (const auto &t : own->targets) r << t.first;
    return r;
  }
  if (m->hasText ()) r << "UTF8_STRING" << "TEXT" << "STRING" << "text/plain;charset=utf-8";
  if (m->hasImage ()) r << "image/png" << "image/jpeg" << "image/bmp";
  for (const QString &f : m->formats ()) {
    QByteArray b = f.toUtf8 ();
    if (!r.contains (b) && f != QLatin1String ("application/x-qt-image")) r << b;
  }
  return r;
}

extern "C" {

gboolean gtk_clipboard_set_with_data (GtkClipboard *c, const GtkTargetEntry *targets, guint n_targets,
                                      GtkClipboardGetFunc get_func, GtkClipboardClearFunc clear_func, gpointer user_data)
{
  return clipboard_set (c, targets, n_targets, get_func, clear_func, user_data, false);
}
gboolean gtk_clipboard_set_with_owner (GtkClipboard *c, const GtkTargetEntry *targets, guint n_targets,
                                       GtkClipboardGetFunc get_func, GtkClipboardClearFunc clear_func, GObject *owner)
{
  return clipboard_set (c, targets, n_targets, get_func, clear_func, owner, true);
}
GObject *gtk_clipboard_get_owner (GtkClipboard *c)
{
  auto *m = dynamic_cast<const GtkQtClipData *> (QGuiApplication::clipboard ()->mimeData (clip_mode (c)));
  return m && m->owner ? (GObject *) m->data : nullptr;
}
void gtk_clipboard_set_image (GtkClipboard *c, GdkPixbuf *pixbuf)
{
  if (pixbuf) QGuiApplication::clipboard ()->setImage (gtkqt_pixbuf_image (pixbuf), clip_mode (c));
}

GtkSelectionData *gtk_clipboard_wait_for_contents (GtkClipboard *c, GdkAtom target)
{
  QByteArray name = atom_bytes (target), bytes;
  GdkAtom type = GDK_NONE;
  auto *sel = g_new0 (GtkSelectionData, 1);
  sel->selection = c && c->mode == QClipboard::Selection ? GDK_SELECTION_PRIMARY : GDK_SELECTION_CLIPBOARD;
  sel->target = target;
  sel->length = -1;
  sel->display = gdk_display_get_default ();
  if (name == "TARGETS") {
    QList<QByteArray> ts = clipboard_targets (c);
    QVector<GdkAtom> atoms;
    for (const QByteArray &t : ts) atoms << gdk_atom_intern (t.constData (), FALSE);
    gtk_selection_data_set (sel, gdk_atom_intern ("ATOM", FALSE), 32, (const guchar *) atoms.constData (),
                            atoms.size () * (int) sizeof (GdkAtom));
  } else if (clipboard_fetch (c, name, &bytes, &type)) {
    gtk_selection_data_set (sel, type, 8, (const guchar *) bytes.constData (), bytes.size ());
  }
  return sel;   /* GTK returns a selection with length < 0 when there is nothing */
}

GdkPixbuf *gtk_clipboard_wait_for_image (GtkClipboard *c)
{
  const QMimeData *m = QGuiApplication::clipboard ()->mimeData (clip_mode (c));
  if (!m || !m->hasImage ()) return nullptr;
  QImage img = qvariant_cast<QImage> (m->imageData ());
  return img.isNull () ? nullptr : gtkqt_pixbuf_from_image (img);
}
gboolean gtk_clipboard_wait_is_image_available (GtkClipboard *c)
{
  const QMimeData *m = QGuiApplication::clipboard ()->mimeData (clip_mode (c));
  return m && m->hasImage ();
}
gboolean gtk_clipboard_wait_is_target_available (GtkClipboard *c, GdkAtom target)
{
  return clipboard_targets (c).contains (atom_bytes (target));
}
gboolean gtk_clipboard_wait_for_targets (GtkClipboard *c, GdkAtom **targets, gint *n_targets)
{
  QList<QByteArray> ts = clipboard_targets (c);
  if (targets) {
    *targets = ts.isEmpty () ? nullptr : g_new (GdkAtom, ts.size ());
    for (int i = 0; i < ts.size (); i++) (*targets)[i] = gdk_atom_intern (ts[i].constData (), FALSE);
  }
  if (n_targets) *n_targets = ts.size ();
  return !ts.isEmpty ();
}
void gtk_clipboard_request_contents (GtkClipboard *c, GdkAtom target, GtkClipboardReceivedFunc callback, gpointer user_data)
{
  GtkSelectionData *sel = gtk_clipboard_wait_for_contents (c, target);
  if (callback) callback (c, sel, user_data);
  gtk_selection_data_free (sel);
}
void gtk_clipboard_request_image (GtkClipboard *c, GtkClipboardImageReceivedFunc callback, gpointer user_data)
{
  GdkPixbuf *pb = gtk_clipboard_wait_for_image (c);
  if (callback) callback (c, pb, user_data);
  if (pb) g_object_unref (pb);
}
void gtk_clipboard_request_targets (GtkClipboard *c, GtkClipboardTargetsReceivedFunc callback, gpointer user_data)
{
  GdkAtom *atoms = nullptr;
  gint n = 0;
  gtk_clipboard_wait_for_targets (c, &atoms, &n);
  if (callback) callback (c, atoms, n, user_data);
  g_free (atoms);
}

/* ======================================================================
 * Target lists
 * ====================================================================== */
GtkTargetList *gtk_target_list_new (const GtkTargetEntry *targets, guint ntargets)
{
  auto *l = g_new0 (GtkTargetList, 1);
  l->ref_count = 1;
  gtk_target_list_add_table (l, targets, ntargets);
  return l;
}
GtkTargetList *gtk_target_list_ref (GtkTargetList *l) { if (l) l->ref_count++; return l; }
void gtk_target_list_unref (GtkTargetList *l)
{
  if (!l || --l->ref_count) return;
  g_list_free_full (l->list, g_free);
  g_free (l);
}
GType gtk_target_list_get_type (void)
{
  static GType t = 0;
  if (!t) t = g_boxed_type_register_static ("GtkTargetList", (GBoxedCopyFunc) gtk_target_list_ref, (GBoxedFreeFunc) gtk_target_list_unref);
  return t;
}
void gtk_target_list_add (GtkTargetList *l, GdkAtom target, guint flags, guint info)
{
  if (!l) return;
  auto *p = g_new (GtkTargetPair, 1);
  *p = { target, flags, info };
  l->list = g_list_append (l->list, p);
}
void gtk_target_list_add_table (GtkTargetList *l, const GtkTargetEntry *targets, guint ntargets)
{
  for (guint i = 0; targets && i < ntargets; i++)
    gtk_target_list_add (l, gdk_atom_intern (targets[i].target, FALSE), targets[i].flags, targets[i].info);
}
void gtk_target_list_add_text_targets (GtkTargetList *l, guint info)
{
  for (const char *t : { "UTF8_STRING", "COMPOUND_TEXT", "TEXT", "STRING", "text/plain;charset=utf-8", "text/plain" })
    gtk_target_list_add (l, gdk_atom_intern (t, FALSE), 0, info);
}
void gtk_target_list_add_image_targets (GtkTargetList *l, guint info, gboolean writable)
{
  /* the formats Qt reads (or writes), PNG first as GTK puts it */
  QList<QByteArray> mimes = writable ? QImageWriter::supportedMimeTypes () : QImageReader::supportedMimeTypes ();
  if (mimes.removeAll ("image/png")) mimes.prepend ("image/png");
  for (const QByteArray &m : mimes) gtk_target_list_add (l, gdk_atom_intern (m.constData (), FALSE), 0, info);
}
void gtk_target_list_add_uri_targets (GtkTargetList *l, guint info)
{
  gtk_target_list_add (l, gdk_atom_intern ("text/uri-list", FALSE), 0, info);
}
void gtk_target_list_remove (GtkTargetList *l, GdkAtom target)
{
  for (GList *i = l ? l->list : nullptr; i; i = i->next)
    if (((GtkTargetPair *) i->data)->target == target) {
      g_free (i->data);
      l->list = g_list_delete_link (l->list, i);
      return;
    }
}
gboolean gtk_target_list_find (GtkTargetList *l, GdkAtom target, guint *info)
{
  for (GList *i = l ? l->list : nullptr; i; i = i->next)
    if (((GtkTargetPair *) i->data)->target == target) {
      if (info) *info = ((GtkTargetPair *) i->data)->info;
      return TRUE;
    }
  return FALSE;
}
GtkTargetEntry *gtk_target_table_new_from_list (GtkTargetList *l, gint *n_targets)
{
  gint n = l ? (gint) g_list_length (l->list) : 0;
  if (n_targets) *n_targets = n;
  if (!n) return nullptr;
  auto *t = g_new0 (GtkTargetEntry, n);
  int i = 0;
  for (GList *it = l->list; it; it = it->next, i++) {
    auto *p = (GtkTargetPair *) it->data;
    t[i].target = gdk_atom_name (p->target);
    t[i].flags = p->flags;
    t[i].info = p->info;
  }
  return t;
}
void gtk_target_table_free (GtkTargetEntry *targets, gint n_targets)
{
  for (gint i = 0; targets && i < n_targets; i++) g_free (targets[i].target);
  g_free (targets);
}

/* ======================================================================
 * Selection data and drops
 * ====================================================================== */
static GtkSelectionData *selection_data_copy (const GtkSelectionData *d)
{
  auto *n = (GtkSelectionData *) g_memdup2 (d, sizeof *d);
  n->data = d->data ? (guchar *) g_memdup2 (d->data, d->length + 1) : nullptr;
  return n;
}
static void selection_data_free (GtkSelectionData *d) { if (d) { g_free (d->data); g_free (d); } }
GtkSelectionData *gtk_selection_data_copy (const GtkSelectionData *d) { return d ? selection_data_copy (d) : nullptr; }
void gtk_selection_data_free (GtkSelectionData *d) { selection_data_free (d); }

/* an image as the requested image type (PNG unless the target names
   another one Qt writes) */
gboolean gtk_selection_data_set_pixbuf (GtkSelectionData *d, GdkPixbuf *pixbuf)
{
  if (!d || !pixbuf) return FALSE;
  QByteArray target = atom_bytes (d->target), fmt = "png", mime = "image/png";
  if (target.startsWith ("image/") && QImageWriter::supportedMimeTypes ().contains (target)) {
    mime = target;
    fmt = target.mid (6);
    if (fmt == "x-bmp" || fmt == "x-MS-bmp") fmt = "bmp";
  }
  QByteArray bytes;
  QBuffer buf (&bytes);
  buf.open (QIODevice::WriteOnly);
  if (!gtkqt_pixbuf_image (pixbuf).save (&buf, fmt.toUpper ().constData ())) return FALSE;
  gtk_selection_data_set (d, gdk_atom_intern (mime.constData (), FALSE), 8, (const guchar *) bytes.constData (), bytes.size ());
  return TRUE;
}
GdkPixbuf *gtk_selection_data_get_pixbuf (const GtkSelectionData *d)
{
  if (!d || !d->data || d->length <= 0) return nullptr;
  QImage img = QImage::fromData ((const uchar *) d->data, d->length);
  return img.isNull () ? nullptr : gtkqt_pixbuf_from_image (img);
}
gboolean gtk_selection_data_set_uris (GtkSelectionData *d, gchar **uris)
{
  if (!d || !uris) return FALSE;
  GString *s = g_string_new (nullptr);
  for (gchar **u = uris; *u; u++) g_string_append_printf (s, "%s\r\n", *u);
  gtk_selection_data_set (d, gdk_atom_intern ("text/uri-list", FALSE), 8, (const guchar *) s->str, (gint) s->len);
  g_string_free (s, TRUE);
  return TRUE;
}
gboolean gtk_selection_data_get_targets (const GtkSelectionData *d, GdkAtom **targets, gint *n_atoms)
{
  bool ok = d && d->data && d->length >= 0 && atom_bytes (d->type) == "ATOM";
  gint n = ok ? d->length / (gint) sizeof (GdkAtom) : 0;
  if (targets) *targets = ok ? (GdkAtom *) g_memdup2 (d->data, n * sizeof (GdkAtom)) : nullptr;
  if (n_atoms) *n_atoms = n;
  return ok;
}
gboolean gtk_selection_data_targets_include_text (const GtkSelectionData *d)
{
  GdkAtom *ts; gint n; gboolean r = FALSE;
  if (gtk_selection_data_get_targets (d, &ts, &n)) {
    for (gint i = 0; i < n && !r; i++) r = target_is_text (atom_bytes (ts[i]));
    g_free (ts);
  }
  return r;
}
gboolean gtk_selection_data_targets_include_image (const GtkSelectionData *d, gboolean writable)
{
  GdkAtom *ts; gint n; gboolean r = FALSE;
  QList<QByteArray> ok = writable ? QImageWriter::supportedMimeTypes () : QImageReader::supportedMimeTypes ();
  if (gtk_selection_data_get_targets (d, &ts, &n)) {
    for (gint i = 0; i < n && !r; i++) r = ok.contains (atom_bytes (ts[i]));
    g_free (ts);
  }
  return r;
}
GType gtk_selection_data_get_type (void)
{
  static GType t = 0;
  if (!t) t = g_boxed_type_register_static ("GtkSelectionData", (GBoxedCopyFunc) selection_data_copy, (GBoxedFreeFunc) selection_data_free);
  return t;
}

void gtk_selection_data_set (GtkSelectionData *d, GdkAtom type, gint format, const guchar *data, gint length)
{
  g_free (d->data);
  if (length < 0) { d->data = nullptr; d->length = -1; }
  else {
    d->data = (guchar *) g_malloc (length + 1);
    if (data) memcpy (d->data, data, length);
    d->data[length] = 0;
    d->length = length;
  }
  d->type = type;
  d->format = format;
}

gboolean gtk_selection_data_set_text (GtkSelectionData *d, const gchar *str, gint len)
{
  if (len < 0) len = strlen (str);
  gtk_selection_data_set (d, gdk_atom_intern ("UTF8_STRING", FALSE), 8, (const guchar *) str, len);
  return TRUE;
}

guchar *gtk_selection_data_get_text (const GtkSelectionData *d)
{
  if (!d || !d->data || d->length < 0) return nullptr;
  gchar *t = gdk_atom_name (d->type);
  bool text = !strcmp (t, "UTF8_STRING") || !strcmp (t, "STRING") || !strcmp (t, "TEXT") || !strcmp (t, "COMPOUND_TEXT")
              || g_str_has_prefix (t, "text/plain");
  g_free (t);
  return text ? (guchar *) g_strndup ((const gchar *) d->data, d->length) : nullptr;
}

gchar **gtk_selection_data_get_uris (const GtkSelectionData *d)
{
  if (!d || !d->data) return nullptr;
  gchar *t = gdk_atom_name (d->type);
  bool uris = !strcmp (t, "text/uri-list");
  g_free (t);
  return uris ? g_uri_list_extract_uris ((const gchar *) d->data) : nullptr;
}

const guchar *gtk_selection_data_get_data (const GtkSelectionData *d) { return d ? d->data : nullptr; }
gint gtk_selection_data_get_length (const GtkSelectionData *d) { return d ? d->length : -1; }
GdkAtom gtk_selection_data_get_target (const GtkSelectionData *d) { return d ? d->target : GDK_NONE; }
GdkAtom gtk_selection_data_get_data_type (const GtkSelectionData *d) { return d ? d->type : GDK_NONE; }
gint gtk_selection_data_get_format (const GtkSelectionData *d) { return d ? d->format : 0; }

} /* extern "C" */

/* GdkDragContext */
typedef struct { GObjectClass parent_class; } GdkDragContextClass;
G_DEFINE_TYPE (GdkDragContext, gdk_drag_context, G_TYPE_OBJECT)
static void gdk_drag_context_init (GdkDragContext *) {}
struct DragState;
static void drag_state_free (gpointer p);
static void drag_context_finalize (GObject *o)
{
  g_list_free (((GdkDragContext *) o)->targets);
  if (((GdkDragContext *) o)->windowing_data) drag_state_free (((GdkDragContext *) o)->windowing_data);
  G_OBJECT_CLASS (gdk_drag_context_parent_class)->finalize (o);
}
static void gdk_drag_context_class_init (GdkDragContextClass *klass) { G_OBJECT_CLASS (klass)->finalize = drag_context_finalize; }

/* ======================================================================
 * Drag and drop with GTK's protocol on QDrag / QDropEvent.
 *
 * Source: a widget made a source with gtk_drag_source_set starts a QDrag
 * when the button moves past the threshold: drag-begin, then the data is
 * asked for by drag-data-get when a destination wants it (in this
 * process at once, from other programs when they drop), drag-data-delete
 * after a move, drag-end.
 *
 * Destination: drag-motion (the program answers with gdk_drag_status, or
 * GTK_DEST_DEFAULT_MOTION does), drag-leave, drag-drop; the program asks
 * for the data with gtk_drag_get_data (drag-data-received) and ends with
 * gtk_drag_finish. x and y are the widget's coordinates.
 * ====================================================================== */
struct DropTarget { QByteArray name; guint flags, info; };
/* the destination's targets are a GtkTargetList, the one programs get
 * and add to (gtk_drag_dest_get_target_list) */
struct DropData {
  GtkTargetList *list = gtk_target_list_new (nullptr, 0);
  GtkDestDefaults flags = (GtkDestDefaults) 0;
  GdkDragAction actions = (GdkDragAction) 0;
  bool track_motion = false;
  ~DropData () { gtk_target_list_unref (list); }
  QList<DropTarget> targets () const
  {
    QList<DropTarget> l;
    for (GList *i = list->list; i; i = i->next) {
      auto *p = (GtkTargetPair *) i->data;
      gchar *n = gdk_atom_name (p->target);
      l << DropTarget { QByteArray (n), p->flags, p->info };
      g_free (n);
    }
    return l;
  }
  void add (const char *name, guint flags, guint info) { gtk_target_list_add (list, gdk_atom_intern (name, FALSE), flags, info); }
};

/* what a GdkDragContext carries here */
struct DragState {
  GtkWidget *source = nullptr;          /* the source widget, while a drag of ours runs */
  QDropEvent *event = nullptr;          /* the destination's current Qt event */
  const QMimeData *mime = nullptr;
  GtkWidget *dest = nullptr;
  bool finished = false, success = false, del = false;
  QPixmap icon;
  QPoint hot;
};
static void drag_state_free (gpointer p) { delete (DragState *) p; }
const QMimeData *gtkqt_drag_context_mime (GdkDragContext *c)
{
  return c && c->windowing_data ? ((DragState *) c->windowing_data)->mime : nullptr;
}
static DragState *drag_state (GdkDragContext *c)
{
  if (!c) return nullptr;
  if (!c->windowing_data) c->windowing_data = new DragState;
  return (DragState *) c->windowing_data;
}

/* the formats a Qt drop offers, as GTK target names */
static QList<QByteArray> drop_targets (const QMimeData *m)
{
  QList<QByteArray> t;
  if (!m) return t;
  if (m->hasUrls ()) t << "text/uri-list";
  if (m->hasText ()) t << "UTF8_STRING" << "text/plain" << "COMPOUND_TEXT" << "STRING" << "TEXT";
  for (const QString &f : m->formats ()) if (!t.contains (f.toUtf8 ())) t << f.toUtf8 ();
  return t;
}
static bool is_text_target (const QByteArray &n)
{
  return n == "UTF8_STRING" || n.startsWith ("text/plain") || n == "STRING" || n == "TEXT" || n == "COMPOUND_TEXT";
}
static QByteArray mime_bytes (const QMimeData *m, const QByteArray &target)
{
  QByteArray bytes;
  if (!m) return bytes;
  if (m->hasFormat (QString::fromUtf8 (target))) return m->data (QString::fromUtf8 (target));
  if (target == "text/uri-list") {
    for (const QUrl &u : m->urls ()) bytes += u.toEncoded () + "\r\n";
  } else if (is_text_target (target) && m->hasText ()) {
    bytes = m->text ().toUtf8 ();
  }
  return bytes;
}

static GdkDragAction qt_to_gdk_action (Qt::DropAction a)
{
  return a == Qt::MoveAction ? GDK_ACTION_MOVE : a == Qt::LinkAction ? GDK_ACTION_LINK : a == Qt::CopyAction ? GDK_ACTION_COPY
         : (GdkDragAction) 0;
}
static GdkDragAction qt_to_gdk_actions (Qt::DropActions a)
{
  int r = 0;
  if (a & Qt::CopyAction) r |= GDK_ACTION_COPY;
  if (a & Qt::MoveAction) r |= GDK_ACTION_MOVE;
  if (a & Qt::LinkAction) r |= GDK_ACTION_LINK;
  return (GdkDragAction) r;
}
static Qt::DropAction gdk_to_qt_action (GdkDragAction a)
{
  return (a & GDK_ACTION_MOVE) ? Qt::MoveAction : (a & GDK_ACTION_LINK) ? Qt::LinkAction : (a & (GDK_ACTION_COPY | GDK_ACTION_DEFAULT)) ? Qt::CopyAction
         : Qt::IgnoreAction;
}
static Qt::DropActions gdk_to_qt_actions (GdkDragAction a)
{
  Qt::DropActions r;
  if (a & (GDK_ACTION_COPY | GDK_ACTION_DEFAULT)) r |= Qt::CopyAction;
  if (a & GDK_ACTION_MOVE) r |= Qt::MoveAction;
  if (a & GDK_ACTION_LINK) r |= Qt::LinkAction;
  return r ? r : Qt::CopyAction;
}

/* ---------- source ---------- */
struct SourceData {
  GdkModifierType mask = (GdkModifierType) 0;
  GtkTargetList *targets = nullptr;
  GdkDragAction actions = (GdkDragAction) 0;
  QPixmap icon;
  ~SourceData () { if (targets) gtk_target_list_unref (targets); }
};
static SourceData *source_data (GtkWidget *w) { return static_cast<SourceData *> (g_object_get_data (G_OBJECT (w), "gtkqt-drag-source")); }

/* the data, asked of the source widget when a destination wants it */
class GtkQtDragMime : public QMimeData {
public:
  GtkWidget *widget;
  GdkDragContext *ctx;
  GtkTargetList *targets;
  GtkQtDragMime (GtkWidget *w, GdkDragContext *c, GtkTargetList *t) : widget (w), ctx (c), targets (t)
  {
    g_object_ref (widget); g_object_ref (ctx); gtk_target_list_ref (targets);
  }
  ~GtkQtDragMime () override { g_object_unref (widget); g_object_unref (ctx); gtk_target_list_unref (targets); }
  /* the GTK target a Qt format stands for */
  const GtkTargetPair *pair_for (const QString &format) const
  {
    const GtkTargetPair *text = nullptr;
    for (GList *i = targets ? targets->list : nullptr; i; i = i->next) {
      auto *p = (const GtkTargetPair *) i->data;
      gchar *n = gdk_atom_name (p->target);
      bool same = format == QString::fromUtf8 (n);
      if (!text && is_text_target (n)) text = p;
      g_free (n);
      if (same) return p;
    }
    return format.startsWith ("text/plain") ? text : nullptr;
  }
  QStringList formats () const override
  {
    QStringList f;
    bool text = false;
    for (GList *i = targets ? targets->list : nullptr; i; i = i->next) {
      gchar *n = gdk_atom_name (((GtkTargetPair *) i->data)->target);
      if (is_text_target (n)) text = true; else f << QString::fromUtf8 (n);
      g_free (n);
    }
    if (text) f.prepend ("text/plain;charset=utf-8"), f.prepend ("text/plain");
    return f;
  }
  bool hasFormat (const QString &m) const override { return formats ().contains (m); }
  QByteArray fetch (const QString &format) const
  {
    const GtkTargetPair *p = pair_for (format);
    if (!p || !widget->priv || widget->priv->destroyed) return QByteArray ();
    GtkSelectionData sel = {};
    sel.selection = gdk_atom_intern ("XdndSelection", FALSE);
    sel.target = p->target;
    sel.length = -1;
    GtkQtEmitGuard guard;
    g_signal_emit_by_name (widget, "drag-data-get", ctx, &sel, p->info, (guint) 0);
    QByteArray r = sel.data && sel.length >= 0 ? QByteArray ((const char *) sel.data, sel.length) : QByteArray ();
    g_free (sel.data);
    return r;
  }
protected:
  QVariant retrieveData (const QString &format, QMetaType type) const override
  {
    QByteArray b = fetch (format);
    if (format == "text/uri-list" && type.id () == QMetaType::QUrl) return QUrl::fromEncoded (b.split ('\n').value (0).trimmed ());
    if (format.startsWith ("text/plain") && type.id () == QMetaType::QString) return QString::fromUtf8 (b);
    return b;
  }
};

/* run a drag from widget: the GTK signals around QDrag::exec */
static GdkDragContext *drag_run (GtkWidget *widget, GtkTargetList *targets, GdkDragAction actions, QWidget *from)
{
  auto *ctx = (GdkDragContext *) g_object_new (gdk_drag_context_get_type (), nullptr);
  ctx->protocol = GDK_DRAG_PROTO_LOCAL;
  ctx->is_source = TRUE;
  ctx->source_window = widget->window;
  for (GList *i = targets ? targets->list : nullptr; i; i = i->next) ctx->targets = g_list_append (ctx->targets, ((GtkTargetPair *) i->data)->target);
  ctx->actions = actions;
  ctx->suggested_action = (actions & GDK_ACTION_COPY) ? GDK_ACTION_COPY : (actions & GDK_ACTION_MOVE) ? GDK_ACTION_MOVE : actions;
  DragState *st = drag_state (ctx);
  st->source = widget;
  if (SourceData *sd = source_data (widget)) st->icon = sd->icon;
  g_object_ref (widget);
  {
    GtkQtEmitGuard guard;
    g_signal_emit_by_name (widget, "drag-begin", ctx);
  }
  auto *drag = new QDrag (from);
  drag->setMimeData (new GtkQtDragMime (widget, ctx, targets));
  if (!st->icon.isNull ()) { drag->setPixmap (st->icon); drag->setHotSpot (st->hot); }
  Qt::DropAction done = drag->exec (gdk_to_qt_actions (actions), gdk_to_qt_action (ctx->suggested_action));
  ctx->action = qt_to_gdk_action (done);
  if (widget->priv && !widget->priv->destroyed) {
    GtkQtEmitGuard guard;
    if (done == Qt::IgnoreAction) {
      gboolean handled = FALSE;
      g_signal_emit_by_name (widget, "drag-failed", ctx, (gint) GTK_DRAG_RESULT_NO_TARGET, &handled);
    }
    if (done == Qt::MoveAction) g_signal_emit_by_name (widget, "drag-data-delete", ctx);
    g_signal_emit_by_name (widget, "drag-end", ctx);
  }
  st->source = nullptr;
  g_object_unref (widget);
  return ctx;
}

/* the press and the motion past the threshold that start a drag */
class GtkQtDragSourceFilter : public QObject {
public:
  GtkWidget *widget;
  QPoint press;
  Qt::MouseButton button = Qt::NoButton;
  /* the Qt object can outlive the widget (deferred deletion): a weak pointer */
  explicit GtkQtDragSourceFilter (GtkWidget *w, QObject *parent) : QObject (parent), widget (w)
  {
    g_object_add_weak_pointer (G_OBJECT (w), (gpointer *) &widget);
  }
  ~GtkQtDragSourceFilter () override { if (widget) g_object_remove_weak_pointer (G_OBJECT (widget), (gpointer *) &widget); }
  static GdkModifierType button_mask (Qt::MouseButton b)
  {
    return (GdkModifierType) (b == Qt::LeftButton ? GDK_BUTTON1_MASK : b == Qt::MiddleButton ? GDK_BUTTON2_MASK
                              : b == Qt::RightButton ? GDK_BUTTON3_MASK : 0);
  }
  bool eventFilter (QObject *o, QEvent *e) override
  {
    SourceData *sd = widget && widget->priv && !widget->priv->destroyed ? source_data (widget) : nullptr;
    if (!sd) return false;
    switch (e->type ()) {
    case QEvent::MouseButtonPress: {
      auto *me = static_cast<QMouseEvent *> (e);
      button = (sd->mask & button_mask (me->button ())) ? me->button () : Qt::NoButton;
      press = me->position ().toPoint ();
      return false;
    }
    case QEvent::MouseButtonRelease:
      button = Qt::NoButton;
      return false;
    case QEvent::MouseMove: {
      auto *me = static_cast<QMouseEvent *> (e);
      if (button == Qt::NoButton || !(me->buttons () & button)) return false;
      /* below the threshold the press may still become a drag: the view
       * does not extend its selection meanwhile (GTK's does not) */
      if ((me->position ().toPoint () - press).manhattanLength () < QApplication::startDragDistance ()) return true;
      button = Qt::NoButton;
      /* the drag takes the mouse: the widget sees no release (GTK's
       * does not either) */
      g_object_unref (drag_run (widget, sd->targets, sd->actions, qobject_cast<QWidget *> (o)));
      return true;
    }
    default:
      return false;
    }
  }
};

static QWidget *dnd_target_widget (GtkWidget *widget)
{
  QWidget *qw = gtkqt_qw (widget);
  if (auto *a = qobject_cast<QAbstractScrollArea *> (qw)) return a->viewport ();
  return qw;
}

/* ---------- destination ---------- */
class GtkQtDropFilter : public QObject {
public:
  GtkWidget *widget;
  GdkDragContext *ctx = nullptr;     /* while a drag is over the widget */
  explicit GtkQtDropFilter (GtkWidget *w, QObject *parent) : QObject (parent), widget (w)
  {
    g_object_add_weak_pointer (G_OBJECT (w), (gpointer *) &widget);
  }
  ~GtkQtDropFilter () override
  {
    end ();
    if (widget) g_object_remove_weak_pointer (G_OBJECT (widget), (gpointer *) &widget);
  }
  void end ()
  {
    if (!ctx) return;
    DragState *st = drag_state (ctx);
    st->event = nullptr;
    st->mime = nullptr;
    g_object_unref (ctx);
    ctx = nullptr;
  }
  bool match (DropData *dd, const QList<QByteArray> &offered, DropTarget *out)
  {
    for (const DropTarget &t : dd->targets ())
      if (offered.contains (t.name)) { *out = t; return true; }
    return false;
  }
  /* GTK takes the action the destination chose (a list moving its own
   * rows answers MOVE to a COPY source); Qt only one the source offers */
  static void accept_as (QDropEvent *de, GdkDragAction a)
  {
    Qt::DropAction qa = gdk_to_qt_action (a);
    if (!(de->possibleActions () & qa)) qa = de->proposedAction ();
    de->setDropAction (qa);
    de->accept ();
  }
  bool eventFilter (QObject *o, QEvent *e) override
  {
    if (e->type () != QEvent::DragEnter && e->type () != QEvent::DragMove && e->type () != QEvent::Drop &&
        e->type () != QEvent::DragLeave)
      return false;
    if (!widget) return false;
    auto *dd = static_cast<DropData *> (g_object_get_data (G_OBJECT (widget), "gtkqt-drop"));
    if (!dd || !widget->priv || widget->priv->destroyed) return false;
    GtkQtEmitGuard guard;
    if (e->type () == QEvent::DragLeave) {
      if (ctx) g_signal_emit_by_name (widget, "drag-leave", ctx, (guint) 0);
      if (dd->flags & GTK_DEST_DEFAULT_HIGHLIGHT) gtk_drag_unhighlight (widget);
      end ();
      return false;
    }
    auto *de = static_cast<QDropEvent *> (e);
    const QMimeData *m = de->mimeData ();
    QList<QByteArray> offered = drop_targets (m);
    DropTarget hit;
    const DropTarget *found = match (dd, offered, &hit) ? &hit : nullptr;
    /* plain text into a text view: Qt's own drop handling does it */
    if (GTK_IS_TEXT_VIEW (widget) && (!found || found->name != "text/uri-list")) return false;
    if (!ctx) {
      ctx = (GdkDragContext *) g_object_new (gdk_drag_context_get_type (), nullptr);
      ctx->protocol = GDK_DRAG_PROTO_XDND;
      for (const QByteArray &t : offered) ctx->targets = g_list_append (ctx->targets, gdk_atom_intern (t.constData (), FALSE));
      ctx->dest_window = widget->window;
      if (auto *gm = dynamic_cast<const GtkQtDragMime *> (m)) ctx->source_window = gm->widget->window;
    }
    DragState *st = drag_state (ctx);
    st->event = de;
    st->mime = m;
    st->dest = widget;
    st->finished = false;
    ctx->actions = qt_to_gdk_actions (de->possibleActions ());
    ctx->suggested_action = qt_to_gdk_action (de->proposedAction ());
    QWidget *qw = gtkqt_qw (widget);
    QWidget *ow = qobject_cast<QWidget *> (o);
    QPoint pos = de->position ().toPoint ();
    if (ow && qw && ow != qw) pos = ow->mapTo (qw, pos);
    if (e->type () != QEvent::Drop) {
      ctx->action = (GdkDragAction) 0;
      gboolean handled = FALSE;
      g_signal_emit_by_name (widget, "drag-motion", ctx, pos.x (), pos.y (), (guint) 0, &handled);
      GdkDragAction a = (GdkDragAction) 0;
      if (handled) a = ctx->action;
      else if (dd->flags & GTK_DEST_DEFAULT_MOTION && found)
        a = (ctx->suggested_action & dd->actions) ? ctx->suggested_action : (GdkDragAction) (ctx->actions & dd->actions);
      if (a && (dd->flags & GTK_DEST_DEFAULT_HIGHLIGHT)) gtk_drag_highlight (widget);
      if (a) accept_as (de, a);
      else de->ignore ();
      st->event = nullptr;
      return true;
    }
    /* the drop */
    if (dd->flags & GTK_DEST_DEFAULT_HIGHLIGHT) gtk_drag_unhighlight (widget);
    ctx->action = (de->dropAction () != Qt::IgnoreAction) ? qt_to_gdk_action (de->dropAction ()) : ctx->suggested_action;
    gboolean handled = FALSE;
    g_object_ref (widget);
    g_signal_emit_by_name (widget, "drag-drop", ctx, pos.x (), pos.y (), (guint) 0, &handled);
    if (!handled && (dd->flags & GTK_DEST_DEFAULT_DROP)) {
      if (found) {
        g_object_set_data (G_OBJECT (ctx), "gtkqt-default-drop", GINT_TO_POINTER (1));
        gtk_drag_get_data (widget, ctx, gdk_atom_intern (found->name.constData (), FALSE), 0);
      } else gtk_drag_finish (ctx, FALSE, FALSE, 0);
      handled = TRUE;
    }
    if (!st->finished) {
      /* not finished during the drop: taken if the program said it
       * handles it */
      st->finished = true;
      st->success = handled;
    }
    if (st->success) accept_as (de, st->del ? GDK_ACTION_MOVE : ctx->action ? ctx->action : GDK_ACTION_COPY);
    else de->ignore ();
    g_object_unref (widget);
    end ();
    return true;
  }
};

extern "C" {

void gtk_drag_dest_set (GtkWidget *widget, GtkDestDefaults flags, const GtkTargetEntry *targets, gint n, GdkDragAction actions)
{
  auto *dd = new DropData;
  dd->flags = flags;
  dd->actions = actions;
  for (int i = 0; i < n; i++) dd->add (targets[i].target, targets[i].flags, targets[i].info);
  g_object_set_data_full (G_OBJECT (widget), "gtkqt-drop", dd, [] (gpointer p) { delete static_cast<DropData *> (p); });
  /* a widget still being made (an instance init) gets it with its Qt side */
  if (widget->priv->obj) gtkqt_dnd_attach (widget);
}

/* the Qt side of a widget's drag destination and source */
void gtkqt_dnd_attach (GtkWidget *widget)
{
  QWidget *qw = qobject_cast<QWidget *> (widget->priv->obj.data ());
  if (!qw) return;
  if (g_object_get_data (G_OBJECT (widget), "gtkqt-drag-source")) {
    QWidget *target = dnd_target_widget (widget);
    bool have = false;
    for (QObject *c : target->children ()) if (dynamic_cast<GtkQtDragSourceFilter *> (c)) have = true;
    if (!have) target->installEventFilter (new GtkQtDragSourceFilter (widget, target));
  }
  if (!g_object_get_data (G_OBJECT (widget), "gtkqt-drop")) return;
  QWidget *target = dnd_target_widget (widget);
  target->setAcceptDrops (true);
  qw->setAcceptDrops (true);
  /* findChild needs Q_OBJECT (Qt 6.11 checks), which the library's classes lack */
  for (QObject *c : target->children ())
    if (dynamic_cast<GtkQtDropFilter *> (c)) return;
  target->installEventFilter (new GtkQtDropFilter (widget, target));
}

void gtk_drag_dest_unset (GtkWidget *widget) { g_object_set_data (G_OBJECT (widget), "gtkqt-drop", nullptr); }

void gtk_drag_dest_set_target_list (GtkWidget *widget, GtkTargetList *list)
{
  auto *dd = static_cast<DropData *> (g_object_get_data (G_OBJECT (widget), "gtkqt-drop"));
  if (!dd) return;
  GtkTargetList *l = list ? gtk_target_list_ref (list) : gtk_target_list_new (nullptr, 0);
  gtk_target_list_unref (dd->list);
  dd->list = l;
}
GtkTargetList *gtk_drag_dest_get_target_list (GtkWidget *widget)
{
  auto *dd = static_cast<DropData *> (g_object_get_data (G_OBJECT (widget), "gtkqt-drop"));
  return dd ? dd->list : nullptr;
}
GdkAtom gtk_drag_dest_find_target (GtkWidget *widget, GdkDragContext *context, GtkTargetList *list)
{
  auto *dd = static_cast<DropData *> (g_object_get_data (G_OBJECT (widget), "gtkqt-drop"));
  for (GList *i = list ? list->list : nullptr; i; i = i->next)
    if (g_list_find (context->targets, ((GtkTargetPair *) i->data)->target)) return ((GtkTargetPair *) i->data)->target;
  if (!list && dd)
    for (const DropTarget &t : dd->targets ()) {
      GdkAtom a = gdk_atom_intern (t.name.constData (), FALSE);
      if (g_list_find (context->targets, a)) return a;
    }
  return GDK_NONE;
}
void gtk_drag_dest_set_track_motion (GtkWidget *widget, gboolean track)
{
  if (auto *dd = static_cast<DropData *> (g_object_get_data (G_OBJECT (widget), "gtkqt-drop"))) dd->track_motion = track;
}
gboolean gtk_drag_dest_get_track_motion (GtkWidget *widget)
{
  auto *dd = static_cast<DropData *> (g_object_get_data (G_OBJECT (widget), "gtkqt-drop"));
  return dd && dd->track_motion;
}

/* GTK's standard targets added to a destination's list (info 0) */
static void drop_add (GtkWidget *widget, std::initializer_list<const char *> names)
{
  auto *dd = static_cast<DropData *> (g_object_get_data (G_OBJECT (widget), "gtkqt-drop"));
  if (!dd) {
    gtk_drag_dest_set (widget, (GtkDestDefaults) 0, nullptr, 0, GDK_ACTION_COPY);
    dd = static_cast<DropData *> (g_object_get_data (G_OBJECT (widget), "gtkqt-drop"));
  }
  if (!dd) return;
  for (const char *n : names) {
    bool have = false;
    for (const DropTarget &t : dd->targets ()) if (t.name == n) have = true;
    if (!have) dd->add (n, 0, 0);
  }
}
void gtk_drag_dest_add_uri_targets (GtkWidget *widget) { drop_add (widget, { "text/uri-list" }); }
void gtk_drag_dest_add_text_targets (GtkWidget *widget) { drop_add (widget, { "UTF8_STRING", "text/plain;charset=utf-8", "text/plain", "STRING", "TEXT" }); }
void gtk_drag_dest_add_image_targets (GtkWidget *widget) { drop_add (widget, { "image/png", "image/jpeg", "image/bmp" }); }

/* the data, from the drag over the widget: drag-data-received at once */
void gtk_drag_get_data (GtkWidget *widget, GdkDragContext *context, GdkAtom target, guint32 time_)
{
  DragState *st = drag_state (context);
  if (!st || !st->mime) return;
  gchar *name = gdk_atom_name (target);
  QByteArray n (name ? name : "");
  g_free (name);
  guint info = 0;
  if (auto *dd = static_cast<DropData *> (g_object_get_data (G_OBJECT (widget), "gtkqt-drop")))
    for (const DropTarget &t : dd->targets ()) if (t.name == n) { info = t.info; break; }
  QByteArray bytes = mime_bytes (st->mime, n);
  GtkSelectionData sel = {};
  sel.selection = gdk_atom_intern ("XdndSelection", FALSE);
  sel.target = target;
  if (st->mime->hasFormat (QString::fromUtf8 (n)) || !bytes.isEmpty () || drop_targets (st->mime).contains (n))
    gtk_selection_data_set (&sel, target, 8, (const guchar *) bytes.constData (), bytes.size ());
  else
    sel.length = -1;
  QPoint pos;
  if (st->event) {
    pos = st->event->position ().toPoint ();
    QWidget *qw = gtkqt_qw (widget), *tw = dnd_target_widget (widget);
    if (qw && tw && qw != tw) pos = tw->mapTo (qw, pos);
  }
  GtkQtEmitGuard guard;
  g_object_ref (widget);
  g_signal_emit_by_name (widget, "drag-data-received", context, pos.x (), pos.y (), &sel, info, time_);
  /* GTK_DEST_DEFAULT_DROP finishes for the program */
  if (g_object_get_data (G_OBJECT (context), "gtkqt-default-drop") && !st->finished)
    gtk_drag_finish (context, sel.length >= 0, (context->action & GDK_ACTION_MOVE) != 0, time_);
  g_object_unref (widget);
  g_free (sel.data);
}

void gtk_drag_finish (GdkDragContext *context, gboolean success, gboolean del, guint32)
{
  DragState *st = drag_state (context);
  if (!st || st->finished) return;
  st->finished = true;
  st->success = success;
  st->del = del;
}

/* a frame around the destination while a drag is over it */
void gtk_drag_highlight (GtkWidget *widget)
{
  QWidget *qw = gtkqt_qw (widget);
  if (!qw || qw->property ("gtkqt-highlight").toBool ()) return;
  qw->setProperty ("gtkqt-highlight", true);
  qw->setProperty ("gtkqt-highlight-sheet", qw->styleSheet ());
  QString name = QStringLiteral ("gtkqt_hl_%1").arg ((quintptr) qw);
  if (qw->objectName ().isEmpty ()) qw->setObjectName (name);
  qw->setStyleSheet (qw->styleSheet () + QStringLiteral ("\n#%1 { border: 1px solid palette(highlight); }").arg (qw->objectName ()));
}
void gtk_drag_unhighlight (GtkWidget *widget)
{
  QWidget *qw = gtkqt_qw (widget);
  if (!qw || !qw->property ("gtkqt-highlight").toBool ()) return;
  qw->setProperty ("gtkqt-highlight", false);
  qw->setStyleSheet (qw->property ("gtkqt-highlight-sheet").toString ());
}

void gdk_drag_status (GdkDragContext *context, GdkDragAction action, guint32) { if (context) context->action = action; }
GList *gdk_drag_context_list_targets (GdkDragContext *c) { return c ? c->targets : nullptr; }
GdkDragAction gdk_drag_context_get_actions (GdkDragContext *c) { return c ? c->actions : (GdkDragAction) 0; }
GdkDragAction gdk_drag_context_get_suggested_action (GdkDragContext *c) { return c ? c->suggested_action : (GdkDragAction) 0; }
GdkDragAction gdk_drag_context_get_selected_action (GdkDragContext *c) { return c ? c->action : (GdkDragAction) 0; }
GdkWindow *gdk_drag_context_get_source_window (GdkDragContext *c) { return c ? c->source_window : nullptr; }
GdkDevice *gdk_drag_context_get_device (GdkDragContext *) { return gtkqt_core_pointer (); }
GdkWindow *gdk_drag_context_get_dest_window (GdkDragContext *c) { return c ? c->dest_window : nullptr; }
GdkDragProtocol gdk_drag_context_get_protocol (GdkDragContext *c) { return c ? c->protocol : GDK_DRAG_PROTO_NONE; }
GtkWidget *gtk_drag_get_source_widget (GdkDragContext *c)
{
  DragState *st = drag_state (c);
  if (st && st->source) return st->source;
  if (st && st->mime)
    if (auto *gm = dynamic_cast<const GtkQtDragMime *> (st->mime)) return gm->widget;
  return nullptr;
}

/* ---------- source API ---------- */
void gtk_drag_source_set (GtkWidget *widget, GdkModifierType start_button_mask, const GtkTargetEntry *targets, gint n, GdkDragAction actions)
{
  auto *sd = new SourceData;
  sd->mask = start_button_mask;
  sd->targets = gtk_target_list_new (targets, n);
  sd->actions = actions;
  g_object_set_data_full (G_OBJECT (widget), "gtkqt-drag-source", sd, [] (gpointer p) { delete static_cast<SourceData *> (p); });
  if (widget->priv->obj) gtkqt_dnd_attach (widget);
}
void gtk_drag_source_unset (GtkWidget *widget) { g_object_set_data (G_OBJECT (widget), "gtkqt-drag-source", nullptr); }
void gtk_drag_source_set_target_list (GtkWidget *widget, GtkTargetList *list)
{
  SourceData *sd = source_data (widget);
  if (!sd) return;
  if (list) gtk_target_list_ref (list);
  if (sd->targets) gtk_target_list_unref (sd->targets);
  sd->targets = list ? list : gtk_target_list_new (nullptr, 0);
}
GtkTargetList *gtk_drag_source_get_target_list (GtkWidget *widget)
{
  SourceData *sd = source_data (widget);
  return sd ? sd->targets : nullptr;
}
static void source_add (GtkWidget *widget, void (*add) (GtkTargetList *, guint))
{
  SourceData *sd = source_data (widget);
  if (!sd) return;
  add (sd->targets, 0);
}
void gtk_drag_source_add_text_targets (GtkWidget *widget) { source_add (widget, gtk_target_list_add_text_targets); }
void gtk_drag_source_add_uri_targets (GtkWidget *widget) { source_add (widget, gtk_target_list_add_uri_targets); }
void gtk_drag_source_add_image_targets (GtkWidget *widget)
{
  if (SourceData *sd = source_data (widget)) gtk_target_list_add_image_targets (sd->targets, 0, TRUE);
}
static QPixmap icon_pixmap (const gchar *name)
{
  QIcon i = QIcon::fromTheme (gtkqt_str (name));
  return i.isNull () ? QPixmap () : i.pixmap (32, 32);
}
void gtk_drag_source_set_icon_pixbuf (GtkWidget *widget, GdkPixbuf *pixbuf)
{
  if (SourceData *sd = source_data (widget)) sd->icon = pixbuf ? QPixmap::fromImage (gtkqt_pixbuf_image (pixbuf)) : QPixmap ();
}
void gtk_drag_source_set_icon_name (GtkWidget *widget, const gchar *icon_name)
{
  if (SourceData *sd = source_data (widget)) sd->icon = icon_pixmap (icon_name);
}
void gtk_drag_source_set_icon_stock (GtkWidget *widget, const gchar *stock_id) { gtk_drag_source_set_icon_name (widget, stock_id); }

/* the drag's icon, set from drag-begin */
void gtk_drag_set_icon_pixbuf (GdkDragContext *context, GdkPixbuf *pixbuf, gint hot_x, gint hot_y)
{
  DragState *st = drag_state (context);
  if (!st) return;
  st->icon = pixbuf ? QPixmap::fromImage (gtkqt_pixbuf_image (pixbuf)) : QPixmap ();
  st->hot = QPoint (hot_x, hot_y);
}
void gtk_drag_set_icon_name (GdkDragContext *context, const gchar *icon_name, gint hot_x, gint hot_y)
{
  DragState *st = drag_state (context);
  if (!st) return;
  st->icon = icon_pixmap (icon_name);
  st->hot = QPoint (hot_x, hot_y);
}
void gtk_drag_set_icon_stock (GdkDragContext *context, const gchar *stock_id, gint hot_x, gint hot_y) { gtk_drag_set_icon_name (context, stock_id, hot_x, hot_y); }
void gtk_drag_set_icon_widget (GdkDragContext *context, GtkWidget *widget, gint hot_x, gint hot_y)
{
  DragState *st = drag_state (context);
  QWidget *qw = widget ? gtkqt_qw (widget) : nullptr;
  if (!st || !qw) return;
  qw->adjustSize ();
  st->icon = qw->grab ();
  st->hot = QPoint (hot_x, hot_y);
}
void gtk_drag_set_icon_surface (GdkDragContext *context, cairo_surface_t *surface)
{
  DragState *st = drag_state (context);
  if (!st || !surface) return;
  st->icon = QPixmap::fromImage (gtkqt_surface_image (surface));
  double dx = 0, dy = 0;
  cairo_surface_get_device_offset (surface, &dx, &dy);
  st->hot = QPoint ((int) -dx, (int) -dy);
}

gboolean gtk_drag_check_threshold (GtkWidget *, gint start_x, gint start_y, gint current_x, gint current_y)
{
  return (QPoint (current_x, current_y) - QPoint (start_x, start_y)).manhattanLength () >= QApplication::startDragDistance ();
}

/* a drag the program starts itself (from its own motion handler) */
GdkDragContext *gtk_drag_begin_with_coordinates (GtkWidget *widget, GtkTargetList *targets, GdkDragAction actions, gint, GdkEvent *, gint, gint)
{
  QWidget *from = dnd_target_widget (widget);
  if (!from) return nullptr;
  if (QWidget *g = QWidget::mouseGrabber ()) g->releaseMouse ();
  GdkDragContext *ctx = drag_run (widget, targets, actions, from);
  /* GTK returns the context the drag goes on with; ours has ended:
   * the program does not own it */
  g_object_set_data_full (G_OBJECT (widget), "gtkqt-last-drag", ctx, g_object_unref);
  return ctx;
}
GdkDragContext *gtk_drag_begin (GtkWidget *widget, GtkTargetList *targets, GdkDragAction actions, gint button, GdkEvent *event)
{
  return gtk_drag_begin_with_coordinates (widget, targets, actions, button, event, -1, -1);
}
void gtk_drag_cancel (GdkDragContext *) {}

} /* extern "C" */

/* ======================================================================
 * GtkIMContext: the client window's QWidget takes Qt's input method
 * events while the context has focus; its commits and preedit become the
 * context's signals. Keys typed without an input method commit their
 * character, as GtkIMContextSimple does.
 * ====================================================================== */
struct _GtkIMContext { GObject parent_instance; };
typedef struct { GObjectClass parent_class; } GtkIMContextClass;
G_DEFINE_TYPE (GtkIMContext, gtk_im_context, G_TYPE_OBJECT)

struct ImData;
class GtkQtImFilter : public QObject {
public:
  GtkIMContext *ctx;
  explicit GtkQtImFilter (GtkIMContext *c) : ctx (c) {}
  bool eventFilter (QObject *o, QEvent *e) override;
};

struct ImData {
  QPointer<QWidget> client;
  GtkQtImFilter *filter = nullptr;
  bool focused = false, use_preedit = true;
  QString preedit;
  int preedit_cursor = 0;
  QRect cursor;
  QString surrounding;
  int surrounding_cursor = 0;
  ~ImData () { delete filter; }
};
static ImData *imd (GtkIMContext *c)
{
  auto *d = static_cast<ImData *> (g_object_get_data (G_OBJECT (c), "gtkqt-im"));
  if (!d) {
    d = new ImData;
    d->filter = new GtkQtImFilter (c);
    g_object_set_data_full (G_OBJECT (c), "gtkqt-im", d, [] (gpointer p) { delete static_cast<ImData *> (p); });
  }
  return d;
}

bool GtkQtImFilter::eventFilter (QObject *o, QEvent *e)
{
  ImData *d = imd (ctx);
  if (o != d->client || !d->focused) return false;
  if (e->type () == QEvent::InputMethodQuery) {
    auto *q = static_cast<QInputMethodQueryEvent *> (e);
    if (q->queries () & Qt::ImEnabled) q->setValue (Qt::ImEnabled, true);
    if (q->queries () & Qt::ImCursorRectangle) q->setValue (Qt::ImCursorRectangle, d->cursor);
    if (q->queries () & Qt::ImSurroundingText) q->setValue (Qt::ImSurroundingText, d->surrounding);
    if (q->queries () & Qt::ImCursorPosition) q->setValue (Qt::ImCursorPosition, d->surrounding_cursor);
    if (q->queries () & Qt::ImHints) q->setValue (Qt::ImHints, (int) Qt::ImhNone);
    q->accept ();
    return true;
  }
  if (e->type () == QEvent::InputMethod) {
    auto *ime = static_cast<QInputMethodEvent *> (e);
    GObject *c = G_OBJECT (ctx);
    g_object_ref (c);
    if (ime->replacementLength ()) {
      gboolean handled = FALSE;
      g_signal_emit_by_name (c, "delete-surrounding", ime->replacementStart (), ime->replacementLength (), &handled);
    }
    if (!ime->commitString ().isEmpty ()) {
      if (!d->preedit.isEmpty ()) {
        d->preedit.clear ();
        g_signal_emit_by_name (c, "preedit-changed");
        g_signal_emit_by_name (c, "preedit-end");
      }
      g_signal_emit_by_name (c, "commit", ime->commitString ().toUtf8 ().constData ());
    }
    QString pre = ime->preeditString ();
    if (pre != d->preedit && d->use_preedit) {
      bool started = d->preedit.isEmpty () && !pre.isEmpty ();
      bool ended = !d->preedit.isEmpty () && pre.isEmpty ();
      d->preedit = pre;
      d->preedit_cursor = pre.size ();
      for (const QInputMethodEvent::Attribute &a : ime->attributes ())
        if (a.type == QInputMethodEvent::Cursor) d->preedit_cursor = a.start;
      if (started) g_signal_emit_by_name (c, "preedit-start");
      g_signal_emit_by_name (c, "preedit-changed");
      if (ended) g_signal_emit_by_name (c, "preedit-end");
    }
    g_object_unref (c);
    ime->accept ();
    return true;
  }
  return false;
}

static void gtk_im_context_init (GtkIMContext *) {}
static void gtk_im_context_class_init (GtkIMContextClass *klass)
{
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("commit", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_STRING);
  g_signal_new ("preedit-changed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("preedit-start", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("preedit-end", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("retrieve-surrounding", t, G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled, nullptr, nullptr,
                G_TYPE_BOOLEAN, 0);
  g_signal_new ("delete-surrounding", t, G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled, nullptr, nullptr,
                G_TYPE_BOOLEAN, 2, G_TYPE_INT, G_TYPE_INT);
}

/* the input method kinds GTK programs create: one implementation */
G_DEFINE_TYPE (GtkIMContextSimple, gtk_im_context_simple, GTK_TYPE_IM_CONTEXT)
static void gtk_im_context_simple_init (GtkIMContextSimple *) {}
static void gtk_im_context_simple_class_init (GtkIMContextSimpleClass *) {}
G_DEFINE_TYPE (GtkIMMulticontext, gtk_im_multicontext, GTK_TYPE_IM_CONTEXT)
static void gtk_im_multicontext_init (GtkIMMulticontext *) {}
static void gtk_im_multicontext_class_init (GtkIMMulticontextClass *) {}

extern "C" {

GtkIMContext *gtk_im_context_simple_new (void) { return (GtkIMContext *) g_object_new (GTK_TYPE_IM_CONTEXT_SIMPLE, nullptr); }
GtkIMContext *gtk_im_multicontext_new (void) { return (GtkIMContext *) g_object_new (GTK_TYPE_IM_MULTICONTEXT, nullptr); }
void gtk_im_context_simple_add_table (GtkIMContextSimple *, guint16 *, gint, gint) {}
const char *gtk_im_multicontext_get_context_id (GtkIMMulticontext *) { return "qt"; }
void gtk_im_multicontext_set_context_id (GtkIMMulticontext *, const char *) {}
void gtk_im_multicontext_append_menuitems (GtkIMMulticontext *, GtkMenuShell *) {}

void gtk_im_context_set_client_window (GtkIMContext *context, GdkWindow *window)
{
  ImData *d = imd (context);
  if (d->client) d->client->removeEventFilter (d->filter);
  d->client = nullptr;
  if (!window) return;
  QWidget *qw = window->qw ? window->qw : window->widget ? gtkqt_qw (window->widget) : nullptr;
  if (auto *sa = qobject_cast<QAbstractScrollArea *> (qw)) qw = sa->viewport ();
  d->client = qw;
  if (qw) qw->installEventFilter (d->filter);
  if (qw && d->focused) qw->setAttribute (Qt::WA_InputMethodEnabled, true);
}

void gtk_im_context_focus_in (GtkIMContext *context)
{
  ImData *d = imd (context);
  d->focused = true;
  if (d->client) {
    d->client->setAttribute (Qt::WA_InputMethodEnabled, true);
    if (QGuiApplication::focusObject () == d->client) QGuiApplication::inputMethod ()->update (Qt::ImEnabled | Qt::ImCursorRectangle);
  }
}

void gtk_im_context_focus_out (GtkIMContext *context)
{
  ImData *d = imd (context);
  if (!d->focused) return;
  gtk_im_context_reset (context);
  d->focused = false;
  if (d->client) {
    d->client->setAttribute (Qt::WA_InputMethodEnabled, false);
    if (QGuiApplication::focusObject () == d->client) QGuiApplication::inputMethod ()->update (Qt::ImEnabled);
  }
}

/* a key the input method is composing is taken; a printable key with no
 * input method commits its character */
gboolean gtk_im_context_filter_keypress (GtkIMContext *context, GdkEventKey *event)
{
  ImData *d = imd (context);
  if (!event) return FALSE;
  if (!d->preedit.isEmpty ()) return TRUE;
  if (event->type != GDK_KEY_PRESS) return FALSE;
  if (event->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_SUPER_MASK | GDK_META_MASK)) return FALSE;
  gunichar ch = gdk_keyval_to_unicode (event->keyval);
  if (!ch || g_unichar_iscntrl (ch)) return FALSE;
  gchar buf[8] = { 0 };
  g_unichar_to_utf8 (ch, buf);
  g_signal_emit_by_name (context, "commit", buf);
  return TRUE;
}

void gtk_im_context_get_preedit_string (GtkIMContext *context, gchar **str, PangoAttrList **attrs, gint *cursor_pos)
{
  ImData *d = imd (context);
  QByteArray u = d->preedit.toUtf8 ();
  if (str) *str = g_strdup (u.constData ());
  if (attrs) {
    *attrs = pango_attr_list_new ();
    if (!u.isEmpty ()) {
      PangoAttribute *a = pango_attr_underline_new (PANGO_UNDERLINE_SINGLE);
      a->start_index = 0;
      a->end_index = u.size ();
      pango_attr_list_insert (*attrs, a);
    }
  }
  if (cursor_pos) *cursor_pos = d->preedit_cursor;
}

/* the composition is dropped, as GTK's reset does */
void gtk_im_context_reset (GtkIMContext *context)
{
  ImData *d = imd (context);
  if (d->client && d->focused && QGuiApplication::focusObject () == d->client) QGuiApplication::inputMethod ()->reset ();
  if (!d->preedit.isEmpty ()) {
    d->preedit.clear ();
    g_signal_emit_by_name (context, "preedit-changed");
    g_signal_emit_by_name (context, "preedit-end");
  }
}

void gtk_im_context_set_cursor_location (GtkIMContext *context, const GdkRectangle *area)
{
  ImData *d = imd (context);
  if (area) d->cursor = QRect (area->x, area->y, area->width, area->height);
  if (d->client && d->focused && QGuiApplication::focusObject () == d->client)
    QGuiApplication::inputMethod ()->update (Qt::ImCursorRectangle);
}

void gtk_im_context_set_use_preedit (GtkIMContext *context, gboolean use_preedit) { imd (context)->use_preedit = use_preedit; }

void gtk_im_context_set_surrounding (GtkIMContext *context, const gchar *text, gint len, gint cursor_index)
{
  ImData *d = imd (context);
  QByteArray b = len < 0 ? QByteArray (text ? text : "") : QByteArray (text, len);
  d->surrounding = QString::fromUtf8 (b);
  d->surrounding_cursor = QString::fromUtf8 (b.left (cursor_index)).size ();
}

gboolean gtk_im_context_get_surrounding (GtkIMContext *context, gchar **text, gint *cursor_index)
{
  ImData *d = imd (context);
  gboolean handled = FALSE;
  g_signal_emit_by_name (context, "retrieve-surrounding", &handled);
  if (text) *text = handled ? g_strdup (d->surrounding.toUtf8 ().constData ()) : nullptr;
  if (cursor_index) *cursor_index = handled ? d->surrounding.left (d->surrounding_cursor).toUtf8 ().size () : 0;
  return handled;
}

gboolean gtk_im_context_delete_surrounding (GtkIMContext *context, gint offset, gint n_chars)
{
  gboolean handled = FALSE;
  g_signal_emit_by_name (context, "delete-surrounding", offset, n_chars, &handled);
  return handled;
}

} /* extern "C" */

/* ======================================================================
 * GtkItemFactory
 * ====================================================================== */
struct IfItem { QString path; GtkWidget *item; GtkWidget *submenu; guint action; };
struct IfData { QList<IfItem> items; gpointer popup_data = nullptr; GDestroyNotify popup_destroy = nullptr; };

G_DEFINE_TYPE (GtkItemFactory, gtk_item_factory, G_TYPE_OBJECT)
static IfData *ifd (GtkItemFactory *f) { return static_cast<IfData *> (g_object_get_data (G_OBJECT (f), "gtkqt-if")); }
static void gtk_item_factory_init (GtkItemFactory *f)
{
  g_object_set_data_full (G_OBJECT (f), "gtkqt-if", new IfData, [] (gpointer p) { delete static_cast<IfData *> (p); });
}
static void item_factory_finalize (GObject *o)
{
  auto *f = GTK_ITEM_FACTORY (o);
  if (f->translate_notify) f->translate_notify (f->translate_data);
  if (f->widget) g_object_unref (f->widget);
  if (f->accel_group) g_object_unref (f->accel_group);
  g_free (f->path);
  G_OBJECT_CLASS (gtk_item_factory_parent_class)->finalize (o);
}
static void gtk_item_factory_class_init (GtkItemFactoryClass *klass) { G_OBJECT_CLASS (klass)->finalize = item_factory_finalize; }

/* "/_File/Save _As..." -> "/File/Save As..." (lookups ignore mnemonics) */
static QString if_strip (const QString &p)
{
  QString r;
  for (int i = 0; i < p.size (); i++) {
    if (p[i] == '_') { if (i + 1 < p.size () && p[i + 1] == '_') { r += '_'; i++; } continue; }
    r += p[i];
  }
  return r;
}

static const IfItem *if_find (GtkItemFactory *f, const QString &path)
{
  QString key = if_strip (path);
  for (const IfItem &it : ifd (f)->items)
    if (it.path == key) return &it;
  return nullptr;
}

struct IfCallback { GtkItemFactoryCallback cb; gpointer data; guint action; guint type; };

static void if_activate (GtkWidget *item, gpointer p)
{
  auto *c = static_cast<IfCallback *> (p);
  if (!c->cb) return;
  if (c->type == 2) ((GtkItemFactoryCallback2) c->cb) (item, c->data, c->action);
  else ((GtkItemFactoryCallback1) c->cb) (c->data, c->action, item);
}

extern "C" {

GtkItemFactory *gtk_item_factory_new (GType container_type, const gchar *path, GtkAccelGroup *accel_group)
{
  auto *f = (GtkItemFactory *) g_object_new (gtk_item_factory_get_type (), nullptr);
  gtk_item_factory_construct (f, container_type, path, accel_group);
  return f;
}

void gtk_item_factory_construct (GtkItemFactory *f, GType container_type, const gchar *path, GtkAccelGroup *accel_group)
{
  f->path = g_strdup (path);
  f->accel_group = accel_group ? (GtkAccelGroup *) g_object_ref (accel_group) : gtk_accel_group_new ();
  f->widget = (GtkWidget *) g_object_ref_sink (g_object_new (container_type, nullptr));
  g_object_set_data (G_OBJECT (f->widget), "gtkqt-item-factory", f);
  if (GTK_IS_MENU (f->widget)) gtk_menu_set_accel_group (GTK_MENU (f->widget), f->accel_group);
  if (GTK_IS_OPTION_MENU (f->widget)) {
    GtkWidget *menu = gtk_menu_new ();
    gtk_option_menu_set_menu (GTK_OPTION_MENU (f->widget), menu);
  }
  gtk_widget_show (f->widget);
  /* the factory lives as long as its widget */
  g_object_weak_ref (G_OBJECT (f->widget), [] (gpointer fp, GObject *) { g_object_unref (fp); }, g_object_ref (f));
}

void gtk_item_factory_set_translate_func (GtkItemFactory *f, GtkTranslateFunc func, gpointer data, GDestroyNotify notify)
{
  if (f->translate_notify) f->translate_notify (f->translate_data);
  f->translate_func = func;
  f->translate_data = data;
  f->translate_notify = notify;
}

static GtkWidget *if_menu_shell (GtkItemFactory *f, const QString &parent_path)
{
  if (parent_path.isEmpty ()) {
    if (GTK_IS_OPTION_MENU (f->widget)) return gtk_option_menu_get_menu (GTK_OPTION_MENU (f->widget));
    return f->widget;
  }
  const IfItem *p = if_find (f, parent_path);
  if (!p) {
    /* create the missing branch on the fly, as GTK does */
    GtkItemFactoryEntry e = {};
    QByteArray pp = parent_path.toUtf8 ();
    e.path = pp.data ();
    e.item_type = (gchar *) "<Branch>";
    gtk_item_factory_create_item (f, &e, nullptr, 1);
    p = if_find (f, parent_path);
    if (!p) return nullptr;
  }
  return p->submenu;
}

void gtk_item_factory_create_item (GtkItemFactory *f, GtkItemFactoryEntry *entry, gpointer callback_data, guint callback_type)
{
  if (!f || !entry || !entry->path) return;
  QString path = QString::fromUtf8 (entry->path);
  int slash = path.lastIndexOf ('/');
  if (slash < 0) return;
  QString parent_path = path.left (slash), name = path.mid (slash + 1);
  QString type = QString::fromUtf8 (entry->item_type ? entry->item_type : "");
  if (type.isEmpty () || type == "<Item>") type = "<Item>";

  /* the label: translated path's last component */
  QString label = name;
  if (f->translate_func) {
    gchar *t = f->translate_func (entry->path, f->translate_data);
    if (t) {
      QString tp = QString::fromUtf8 (t);
      int s = tp.lastIndexOf ('/');
      label = s >= 0 ? tp.mid (s + 1) : tp;
    }
  }
  QByteArray label8 = label.toUtf8 ();

  GtkWidget *shell = if_menu_shell (f, parent_path);
  if (!shell) return;
  GtkWidget *item = nullptr, *submenu = nullptr;
  if (type == "<Separator>") item = gtk_separator_menu_item_new ();
  else if (type == "<Tearoff>") item = gtk_tearoff_menu_item_new ();
  else if (type == "<CheckItem>" || type == "<ToggleItem>") item = gtk_check_menu_item_new_with_mnemonic (label8.constData ());
  else if (type == "<RadioItem>") item = gtk_radio_menu_item_new_with_mnemonic (nullptr, label8.constData ());
  else if (type.startsWith ('/')) {
    /* a radio item joining the group of the item at that path */
    const IfItem *leader = if_find (f, type);
    GSList *group = leader && GTK_IS_RADIO_MENU_ITEM (leader->item) ? gtk_radio_menu_item_get_group (GTK_RADIO_MENU_ITEM (leader->item)) : nullptr;
    item = gtk_radio_menu_item_new_with_mnemonic (group, label8.constData ());
  } else if (type == "<StockItem>" && entry->extra_data) {
    item = gtk_image_menu_item_new_from_stock ((const gchar *) entry->extra_data, nullptr);
    gtk_menu_item_set_label (GTK_MENU_ITEM (item), label8.constData ());
    gtk_menu_item_set_use_underline (GTK_MENU_ITEM (item), TRUE);
  } else if (type == "<ImageItem>") item = gtk_image_menu_item_new_with_mnemonic (label8.constData ());
  else if (type == "<Title>") { item = gtk_menu_item_new_with_label (label8.constData ()); gtk_widget_set_sensitive (item, FALSE); }
  else item = gtk_menu_item_new_with_mnemonic (label8.constData ());

  if (type == "<Branch>" || type == "<LastBranch>") {
    submenu = gtk_menu_new ();
    gtk_menu_set_accel_group (GTK_MENU (submenu), f->accel_group);
    gtk_menu_item_set_submenu (GTK_MENU_ITEM (item), submenu);
    if (type == "<LastBranch>") gtk_menu_item_set_right_justified (GTK_MENU_ITEM (item), TRUE);
  }
  gtk_menu_shell_append (GTK_MENU_SHELL (shell), item);
  gtk_widget_show (item);
  g_object_set_data (G_OBJECT (item), "gtkqt-item-factory", f);

  /* the item's accelerator is its accel path's entry in the accel map */
  QString key = if_strip (path);
  if (!submenu && type != "<Separator>") {
    QByteArray apath = (QString::fromUtf8 (f->path ? f->path : "") + key).toUtf8 ();
    if (entry->accelerator && *entry->accelerator) {
      guint k; GdkModifierType mods;
      gtk_accelerator_parse (entry->accelerator, &k, &mods);
      if (k) gtk_accel_map_add_entry (apath.constData (), k, mods);
    }
    gtkqt_accel_path_attach (item, apath.constData (), f->accel_group);
  }
  if (entry->callback && !submenu && type != "<Separator>") {
    auto *c = new IfCallback { entry->callback, callback_data, entry->callback_action, callback_type };
    g_signal_connect_data (item, "activate", G_CALLBACK (if_activate), c,
                           [] (gpointer p, GClosure *) { delete static_cast<IfCallback *> (p); }, (GConnectFlags) 0);
  }
  ifd (f)->items << IfItem { key, item, submenu, entry->callback_action };
  g_object_set_data_full (G_OBJECT (item), "gtkqt-item-path", g_strdup (key.toUtf8 ().constData ()), g_free);
  f->items = g_slist_append (f->items, item);
}

void gtk_item_factory_create_items_ac (GtkItemFactory *f, guint n, GtkItemFactoryEntry *entries, gpointer data, guint type)
{
  for (guint i = 0; i < n; i++) gtk_item_factory_create_item (f, &entries[i], data, type);
}

void gtk_item_factory_create_items (GtkItemFactory *f, guint n, GtkItemFactoryEntry *entries, gpointer data)
{
  gtk_item_factory_create_items_ac (f, n, entries, data, 1);
}

GtkItemFactory *gtk_item_factory_from_widget (GtkWidget *widget)
{
  for (GtkWidget *w = widget; w; w = w->parent)
    if (auto *f = (GtkItemFactory *) g_object_get_data (G_OBJECT (w), "gtkqt-item-factory")) return f;
  return nullptr;
}

const gchar *gtk_item_factory_path_from_widget (GtkWidget *widget)
{
  return (const gchar *) g_object_get_data (G_OBJECT (widget), "gtkqt-item-path");
}

GtkWidget *gtk_item_factory_get_item (GtkItemFactory *f, const gchar *path)
{
  if (!f || !path) return nullptr;
  if (f->path && !strcmp (path, f->path)) return f->widget;
  QString p = QString::fromUtf8 (path);
  if (f->path && p.startsWith (QString::fromUtf8 (f->path))) p = p.mid (strlen (f->path));
  const IfItem *it = if_find (f, p);
  return it ? it->item : nullptr;
}

GtkWidget *gtk_item_factory_get_widget (GtkItemFactory *f, const gchar *path)
{
  if (!f || !path) return nullptr;
  if (f->path && !strcmp (path, f->path)) return f->widget;
  QString p = QString::fromUtf8 (path);
  if (f->path && p.startsWith (QString::fromUtf8 (f->path))) p = p.mid (strlen (f->path));
  const IfItem *it = if_find (f, p);
  return it ? (it->submenu ? it->submenu : it->item) : nullptr;
}

GtkWidget *gtk_item_factory_get_item_by_action (GtkItemFactory *f, guint action)
{
  for (const IfItem &it : ifd (f)->items) if (it.action == action) return it.item;
  return nullptr;
}

GtkWidget *gtk_item_factory_get_widget_by_action (GtkItemFactory *f, guint action)
{
  for (const IfItem &it : ifd (f)->items) if (it.action == action) return it.submenu ? it.submenu : it.item;
  return nullptr;
}

void gtk_item_factory_delete_item (GtkItemFactory *f, const gchar *path)
{
  QString key = if_strip (QString::fromUtf8 (path));
  QList<IfItem> &items = ifd (f)->items;
  for (int i = 0; i < items.size (); i++)
    if (items[i].path == key) {
      GtkWidget *item = items[i].item;
      items.removeAt (i);
      f->items = g_slist_remove (f->items, item);
      gtk_widget_destroy (item);
      return;
    }
}
void gtk_item_factory_delete_entry (GtkItemFactory *f, GtkItemFactoryEntry *e) { gtk_item_factory_delete_item (f, e->path); }
void gtk_item_factory_delete_entries (GtkItemFactory *f, guint n, GtkItemFactoryEntry *e)
{
  for (guint i = 0; i < n; i++) gtk_item_factory_delete_item (f, e[i].path);
}

/* at (x, y) on the screen, as GTK does: programs pass the event's x_root, y_root */
void gtk_item_factory_popup_with_data (GtkItemFactory *f, gpointer data, GDestroyNotify destroy, guint x, guint y, guint button, guint32 time_)
{
  IfData *d = ifd (f);
  if (d->popup_destroy) d->popup_destroy (d->popup_data);
  d->popup_data = data;
  d->popup_destroy = destroy;
  if (!GTK_IS_MENU (f->widget)) return;
  if (auto *m = gtkqt_q<QMenu> (f->widget)) {
    (void) button; (void) time_;
    m->popup (QPoint ((int) x, (int) y));
  }
}
void gtk_item_factory_popup (GtkItemFactory *f, guint x, guint y, guint button, guint32 time_)
{
  gtk_item_factory_popup_with_data (f, nullptr, nullptr, x, y, button, time_);
}
gpointer gtk_item_factory_popup_data (GtkItemFactory *f) { return ifd (f)->popup_data; }
gpointer gtk_item_factory_popup_data_from_widget (GtkWidget *w)
{
  GtkItemFactory *f = gtk_item_factory_from_widget (w);
  return f ? ifd (f)->popup_data : nullptr;
}

} /* extern "C" */

/* ======================================================================
 * GtkFileSelection: a QFileDialog; ok_button/cancel_button are real
 * buttons whose "clicked" fires when the dialog is accepted/cancelled.
 * ====================================================================== */
G_DEFINE_TYPE (GtkFileSelection, gtk_file_selection, GTK_TYPE_DIALOG)

/* ---- GTK 1: GtkFileSelection built like GTK 1.2's, so programs can reach
 * into it (XMMS fills file_list itself, watches dir_list's select_row,
 * relabels the buttons and adds its own next to them) ---- */
static QString fs1_dir (GtkFileSelection *fs)
{
  const char *d = (const char *) g_object_get_data (G_OBJECT (fs), "gtkqt-fs-dir");
  return d ? QFile::decodeName (d) : QDir::currentPath () + '/';
}
static void fs1_populate (GtkFileSelection *fs, const QString &dir);

static void fs1_history_activate (GtkWidget *item, gpointer fsp)
{
  const char *d = (const char *) g_object_get_data (G_OBJECT (item), "gtkqt-fs-path");
  if (d) fs1_populate (GTK_FILE_SELECTION (fsp), QFile::decodeName (d));
}

static void fs1_populate (GtkFileSelection *fs, const QString &dirIn)
{
  QString dir = QDir::cleanPath (QDir (fs1_dir (fs)).absoluteFilePath (dirIn));
  QDir qd (dir);
  if (!qd.exists () || !qd.isReadable ()) { gdk_beep (); return; }
  if (!dir.endsWith ('/')) dir += '/';
  g_object_set_data_full (G_OBJECT (fs), "gtkqt-fs-dir", g_strdup (QFile::encodeName (dir).constData ()), g_free);
  const char *pattern = (const char *) g_object_get_data (G_OBJECT (fs), "gtkqt-fs-pattern");
  QStringList dirs, files;
  for (const QFileInfo &fi : qd.entryInfoList (QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name)) {
    QByteArray name = QFile::encodeName (fi.fileName ());
    if (fi.isDir ()) dirs << fi.fileName () + '/';
    else if (!pattern || !*pattern || g_pattern_match_simple (pattern, name.constData ())) files << fi.fileName ();
  }
  GtkCList *dl = GTK_CLIST (fs->dir_list), *fl = GTK_CLIST (fs->file_list);
  gtk_clist_freeze (dl);
  gtk_clist_clear (dl);
  QStringList dall = QStringList { QStringLiteral ("./"), QStringLiteral ("../") } + dirs;
  for (const QString &d : dall) {
    QByteArray b = QFile::encodeName (d);
    gchar *text[1] = { b.data () };
    gtk_clist_append (dl, text);
  }
  gtk_clist_thaw (dl);
  gtk_clist_freeze (fl);
  gtk_clist_clear (fl);
  for (const QString &f : files) {
    QByteArray b = QFile::encodeName (f);
    gchar *text[1] = { b.data () };
    gtk_clist_append (fl, text);
  }
  gtk_clist_thaw (fl);
  QByteArray sel = "Selection: " + QFile::encodeName (dir);
  gtk_label_set_text (GTK_LABEL (fs->selection_text), sel.constData ());
  /* the history pulldown: this directory and its parents */
  GtkWidget *menu = gtk_menu_new ();
  QString p = dir;
  while (true) {
    QByteArray b = QFile::encodeName (p);
    GtkWidget *item = gtk_menu_item_new_with_label (b.constData ());
    g_object_set_data_full (G_OBJECT (item), "gtkqt-fs-path", g_strdup (b.constData ()), g_free);
    g_signal_connect (item, "activate", G_CALLBACK (fs1_history_activate), fs);
    gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
    gtk_widget_show (item);
    if (p == QStringLiteral ("/")) break;
    QString up = QDir::cleanPath (p + QStringLiteral ("/.."));
    p = up.endsWith ('/') ? up : up + '/';
  }
  gtk_option_menu_set_menu (GTK_OPTION_MENU (fs->history_pulldown), menu);
  gtk_option_menu_set_history (GTK_OPTION_MENU (fs->history_pulldown), 0);
}

static void fs1_dir_select (GtkCList *clist, gint row, gint, GdkEventButton *ev, gpointer fsp)
{
  auto *fs = GTK_FILE_SELECTION (fsp);
  gchar *text = nullptr;
  if (!gtk_clist_get_text (clist, row, 0, &text) || !text) return;
  if (ev && ev->type == GDK_2BUTTON_PRESS) {
    QString d = QFile::decodeName (text);
    QTimer::singleShot (0, qApp, [fs, d] { if (GTK_WIDGET (fs)->priv && !GTK_WIDGET (fs)->priv->destroyed) fs1_populate (fs, d); });
  } else {
    gtk_entry_set_text (GTK_ENTRY (fs->selection_entry), text);
  }
}

static void fs1_file_select (GtkCList *clist, gint row, gint, GdkEventButton *ev, gpointer fsp)
{
  auto *fs = GTK_FILE_SELECTION (fsp);
  gchar *text = nullptr;
  if (!gtk_clist_get_text (clist, row, 0, &text) || !text) return;
  gtk_entry_set_text (GTK_ENTRY (fs->selection_entry), text);
  if (ev && ev->type == GDK_2BUTTON_PRESS) gtk_button_clicked (GTK_BUTTON (fs->ok_button));
}

static void fs1_create_dir (GtkWidget *, gpointer fsp)
{
  auto *fs = GTK_FILE_SELECTION (fsp);
  bool ok = false;
  QString name = QInputDialog::getText (gtkqt_qw (GTK_WIDGET (fs)), QStringLiteral ("Create Directory"),
                                        QStringLiteral ("Directory name:"), QLineEdit::Normal, QString (), &ok);
  if (!ok || name.isEmpty ()) return;
  if (!QDir (fs1_dir (fs)).mkdir (name))
    QMessageBox::warning (gtkqt_qw (GTK_WIDGET (fs)), QStringLiteral ("Error"), QStringLiteral ("Unable to create directory \"%1\"").arg (name));
  fs1_populate (fs, fs1_dir (fs));
}

static void fs1_delete_file (GtkWidget *, gpointer fsp)
{
  auto *fs = GTK_FILE_SELECTION (fsp);
  QString name = QFile::decodeName (gtk_entry_get_text (GTK_ENTRY (fs->selection_entry)));
  if (name.isEmpty () || name.endsWith ('/')) return;
  if (QMessageBox::question (gtkqt_qw (GTK_WIDGET (fs)), QStringLiteral ("Delete File"),
                             QStringLiteral ("Really delete file \"%1\" ?").arg (name)) != QMessageBox::Yes) return;
  if (!QDir (fs1_dir (fs)).remove (name))
    QMessageBox::warning (gtkqt_qw (GTK_WIDGET (fs)), QStringLiteral ("Error"), QStringLiteral ("Unable to delete file \"%1\"").arg (name));
  gtk_entry_set_text (GTK_ENTRY (fs->selection_entry), "");
  fs1_populate (fs, fs1_dir (fs));
}

static void fs1_rename_file (GtkWidget *, gpointer fsp)
{
  auto *fs = GTK_FILE_SELECTION (fsp);
  QString name = QFile::decodeName (gtk_entry_get_text (GTK_ENTRY (fs->selection_entry)));
  if (name.isEmpty ()) return;
  bool ok = false;
  QString to = QInputDialog::getText (gtkqt_qw (GTK_WIDGET (fs)), QStringLiteral ("Rename File"),
                                      QStringLiteral ("Rename file \"%1\" to:").arg (name), QLineEdit::Normal, name, &ok);
  if (!ok || to.isEmpty () || to == name) return;
  if (!QDir (fs1_dir (fs)).rename (name, to))
    QMessageBox::warning (gtkqt_qw (GTK_WIDGET (fs)), QStringLiteral ("Error"), QStringLiteral ("Unable to rename file \"%1\"").arg (name));
  QByteArray b = QFile::encodeName (to);
  gtk_entry_set_text (GTK_ENTRY (fs->selection_entry), b.constData ());
  fs1_populate (fs, fs1_dir (fs));
}

static GtkWidget *fs1_list (const char *title, int width)
{
  gchar *titles[1] = { const_cast<gchar *> (title) };
  GtkWidget *l = gtk_clist_new_with_titles (1, titles);
  gtk_clist_column_titles_passive (GTK_CLIST (l));
  gtk_widget_set_size_request (l, width, 180);
  return l;
}

static void fs1_build (GtkFileSelection *fs)
{
  GtkDialog *dlg = GTK_DIALOG (fs);
  gtk_widget_hide (dlg->action_area);   /* GTK 1.2: OK/Cancel sit in main_vbox */
  gtk_container_set_border_width (GTK_CONTAINER (fs), 10);
  fs->main_vbox = (GtkWidget *) g_object_ref_sink (gtk_vbox_new (FALSE, 10));
  gtk_box_pack_start (GTK_BOX (dlg->vbox), fs->main_vbox, TRUE, TRUE, 0);
  /* the fileop buttons, shown by default as in GTK 1.2 */
  fs->button_area = gtk_hbutton_box_new ();
  gtk_button_box_set_layout (GTK_BUTTON_BOX (fs->button_area), GTK_BUTTONBOX_START);
  gtk_box_pack_start (GTK_BOX (fs->main_vbox), fs->button_area, FALSE, FALSE, 0);
  struct { GtkWidget **w; const char *label; GCallback cb; } ops[] = {
    { &fs->fileop_c_dir, "Create Dir", G_CALLBACK (fs1_create_dir) },
    { &fs->fileop_del_file, "Delete File", G_CALLBACK (fs1_delete_file) },
    { &fs->fileop_ren_file, "Rename File", G_CALLBACK (fs1_rename_file) },
  };
  for (auto &op : ops) {
    *op.w = gtk_button_new_with_label (op.label);
    g_signal_connect (*op.w, "clicked", op.cb, fs);
    gtk_box_pack_start (GTK_BOX (fs->button_area), *op.w, FALSE, FALSE, 0);
    gtk_widget_show (*op.w);
  }
  gtk_widget_show (fs->button_area);
  /* history pulldown */
  GtkWidget *hbox = gtk_hbox_new (FALSE, 0);
  gtk_box_pack_start (GTK_BOX (fs->main_vbox), hbox, FALSE, FALSE, 0);
  fs->history_pulldown = gtk_option_menu_new ();
  gtk_box_pack_start (GTK_BOX (hbox), fs->history_pulldown, FALSE, FALSE, 0);
  gtk_widget_show_all (hbox);
  /* directory and file lists */
  GtkWidget *lists = gtk_hbox_new (FALSE, 5);
  gtk_box_pack_start (GTK_BOX (fs->main_vbox), lists, TRUE, TRUE, 0);
  fs->dir_list = fs1_list ("Directories", 150);
  fs->file_list = fs1_list ("Files", 180);
  g_signal_connect (fs->dir_list, "select-row", G_CALLBACK (fs1_dir_select), fs);
  g_signal_connect (fs->file_list, "select-row", G_CALLBACK (fs1_file_select), fs);
  gtk_box_pack_start (GTK_BOX (lists), fs->dir_list, TRUE, TRUE, 0);
  gtk_box_pack_start (GTK_BOX (lists), fs->file_list, TRUE, TRUE, 0);
  gtk_widget_show_all (lists);
  /* for the program's own widgets */
  fs->action_area = gtk_hbox_new (FALSE, 0);
  gtk_box_pack_start (GTK_BOX (fs->main_vbox), fs->action_area, FALSE, FALSE, 0);
  gtk_widget_show (fs->action_area);
  /* OK / Cancel */
  GtkWidget *confirm = gtk_hbutton_box_new ();
  gtk_button_box_set_layout (GTK_BUTTON_BOX (confirm), GTK_BUTTONBOX_END);
  gtk_button_box_set_spacing (GTK_BUTTON_BOX (confirm), 5);
  gtk_box_pack_end (GTK_BOX (fs->main_vbox), confirm, FALSE, FALSE, 0);
  gtk_container_add (GTK_CONTAINER (confirm), fs->ok_button);
  gtk_container_add (GTK_CONTAINER (confirm), fs->cancel_button);
  gtk_widget_set_can_default (fs->ok_button, TRUE);
  gtk_widget_set_can_default (fs->cancel_button, TRUE);
  gtk_widget_show_all (confirm);
  /* selection: label and entry; Return in the entry presses OK */
  GtkWidget *entry_vbox = gtk_vbox_new (FALSE, 2);
  gtk_box_pack_end (GTK_BOX (fs->main_vbox), entry_vbox, FALSE, FALSE, 0);
  fs->selection_text = gtk_label_new ("");
  gtk_misc_set_alignment (GTK_MISC (fs->selection_text), 0.0, 0.5);
  gtk_box_pack_start (GTK_BOX (entry_vbox), fs->selection_text, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (entry_vbox), fs->selection_entry, TRUE, TRUE, 0);
  g_signal_connect_swapped (fs->selection_entry, "activate", G_CALLBACK (gtk_button_clicked), fs->ok_button);
  gtk_widget_show_all (entry_vbox);
  gtk_widget_show (fs->main_vbox);
  gtk_widget_grab_focus (fs->selection_entry);
  fs1_populate (fs, QDir::currentPath ());
}

static QObject *file_selection_create (GtkWidget *w)
{
  if (gtkqt_api == 1) {   /* GTK 1: a dialog made of GTK widgets, see fs1_build */
    auto *dk = (GtkWidgetClass *) g_type_class_peek (GTK_TYPE_DIALOG);
    return ((GtkQtCreateFunc) dk->gtkqt_create) (w);
  }
  auto *fd = new QFileDialog;
  fd->setProperty ("gtkqt-self-drawn", true);
  fd->setOption (QFileDialog::DontUseNativeDialog, true);
  fd->setWindowFlag (Qt::Window);
  fd->setFileMode (QFileDialog::AnyFile);
  gtkqt_connect (w, fd, &QDialog::finished, [] (GtkWidget *dw, int result) {
    auto *fs = GTK_FILE_SELECTION (dw);
    g_object_ref (dw);
    dw->priv->visible = false;
    if (result == QDialog::Accepted) {
      auto *qfd = gtkqt_q<QFileDialog> (dw);
      QStringList sel = qfd ? qfd->selectedFiles () : QStringList ();
      g_object_set_data_full (G_OBJECT (dw), "gtkqt-filename", g_strdup (sel.isEmpty () ? "" : QFile::encodeName (sel.first ()).constData ()), g_free);
    }
    GtkWidget *button = result == QDialog::Accepted ? fs->ok_button : fs->cancel_button;
    if (button) g_signal_emit_by_name (button, "clicked");
    if (dw->priv && !dw->priv->destroyed)
      gtk_dialog_response (GTK_DIALOG (dw), result == QDialog::Accepted ? GTK_RESPONSE_OK : GTK_RESPONSE_CANCEL);
    g_object_unref (dw);
  });
  return fd;
}

static void gtk_file_selection_init (GtkFileSelection *fs)
{
  bool gtk1 = gtkqt_api == 1;   /* GTK 1.2 labels them OK / Cancel, without stock icons */
  fs->ok_button = (GtkWidget *) g_object_ref_sink (gtk1 ? gtk_button_new_with_label ("OK") : gtk_button_new_from_stock ("gtk-ok"));
  fs->cancel_button = (GtkWidget *) g_object_ref_sink (gtk1 ? gtk_button_new_with_label ("Cancel") : gtk_button_new_from_stock ("gtk-cancel"));
  if (!gtk1) fs->main_vbox = (GtkWidget *) g_object_ref_sink (gtk_box_new (GTK_ORIENTATION_VERTICAL, 0));
  fs->selection_entry = (GtkWidget *) g_object_ref_sink (gtk_entry_new ());
}

static void file_selection_constructed (GObject *o)
{
  G_OBJECT_CLASS (gtk_file_selection_parent_class)->constructed (o);
  auto *fs = GTK_FILE_SELECTION (o);
  if (gtkqt_api == 1) { fs1_build (fs); return; }
  fs->action_area = fs->button_area = GTK_DIALOG (o)->action_area;
  g_object_set_data (G_OBJECT (o), "gtkqt-accept-id", GINT_TO_POINTER (GTK_RESPONSE_OK));
  g_object_set_data (G_OBJECT (o), "gtkqt-cancel-id", GINT_TO_POINTER (GTK_RESPONSE_CANCEL));
  gtk_widget_show (fs->main_vbox);
  gtk_file_chooser_set_extra_widget ((GtkFileChooser *) o, fs->main_vbox);
}

static void file_selection_dispose (GObject *o)
{
  auto *fs = GTK_FILE_SELECTION (o);
  GtkWidget **owned[] = { &fs->ok_button, &fs->cancel_button, &fs->main_vbox, &fs->selection_entry };
  for (GtkWidget **w : owned)
    if (*w) { GtkWidget *t = *w; *w = nullptr; gtk_widget_destroy (t); g_object_unref (t); }
  G_OBJECT_CLASS (gtk_file_selection_parent_class)->dispose (o);
}

static void gtk_file_selection_class_init (GtkFileSelectionClass *klass)
{
  G_OBJECT_CLASS (klass)->constructed = file_selection_constructed;
  G_OBJECT_CLASS (klass)->dispose = file_selection_dispose;
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), file_selection_create);
}

extern "C" {

GtkWidget *gtk_file_selection_new (const gchar *title)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_FILE_SELECTION, nullptr);
  if (title) gtk_window_set_title (GTK_WINDOW (w), title);
  return w;
}

void gtk_file_selection_set_filename (GtkFileSelection *fs, const gchar *filename)
{
  if (gtkqt_api == 1 && fs->file_list) {
    QString f = QFile::decodeName (filename ? filename : "");
    int slash = f.lastIndexOf ('/');
    if (slash >= 0) fs1_populate (fs, slash == 0 ? QStringLiteral ("/") : f.left (slash));
    QByteArray base = QFile::encodeName (f.mid (slash + 1));
    gtk_entry_set_text (GTK_ENTRY (fs->selection_entry), base.constData ());
    return;
  }
  if (auto *fd = gtkqt_q<QFileDialog> (GTK_WIDGET (fs))) {
    QString f = QFile::decodeName (filename);
    if (f.endsWith ('/')) fd->setDirectory (f);
    else {
      QFileInfo fi (f);
      if (!fi.path ().isEmpty ()) fd->setDirectory (fi.absolutePath ());
      fd->selectFile (fi.fileName ());
    }
  }
  g_object_set_data_full (G_OBJECT (fs), "gtkqt-filename", g_strdup (filename), g_free);
}

const gchar *gtk_file_selection_get_filename (GtkFileSelection *fs)
{
  if (gtkqt_api == 1 && fs->file_list) {   /* the directory + the entry, as GTK 1.2 */
    QString text = QFile::decodeName (gtk_entry_get_text (GTK_ENTRY (fs->selection_entry)));
    if (text.startsWith (QStringLiteral ("~/"))) text = QDir::homePath () + text.mid (1);
    QString full = text.startsWith ('/') ? text : fs1_dir (fs) + text;
    g_object_set_data_full (G_OBJECT (fs), "gtkqt-filename", g_strdup (QFile::encodeName (full).constData ()), g_free);
    return (const gchar *) g_object_get_data (G_OBJECT (fs), "gtkqt-filename");
  }
  if (auto *fd = gtkqt_q<QFileDialog> (GTK_WIDGET (fs)); fd && fd->isVisible ()) {
    QStringList sel = fd->selectedFiles ();
    if (!sel.isEmpty ())
      g_object_set_data_full (G_OBJECT (fs), "gtkqt-filename", g_strdup (QFile::encodeName (sel.first ()).constData ()), g_free);
  }
  const gchar *f = (const gchar *) g_object_get_data (G_OBJECT (fs), "gtkqt-filename");
  return f ? f : "";
}

gchar **gtk_file_selection_get_selections (GtkFileSelection *fs)
{
  QStringList sel;
  if (gtkqt_api == 1 && fs->file_list) {
    for (GList *l = GTK_CLIST (fs->file_list)->selection; l; l = l->next) {
      gchar *t = nullptr;
      if (gtk_clist_get_text (GTK_CLIST (fs->file_list), GPOINTER_TO_INT (l->data), 0, &t) && t)
        sel << fs1_dir (fs) + QFile::decodeName (t);
    }
    if (sel.isEmpty ()) sel << QFile::decodeName (gtk_file_selection_get_filename (fs));
  } else
  if (auto *fd = gtkqt_q<QFileDialog> (GTK_WIDGET (fs))) sel = fd->selectedFiles ();
  gchar **v = g_new0 (gchar *, sel.size () + 1);
  for (int i = 0; i < sel.size (); i++) v[i] = g_strdup (QFile::encodeName (sel[i]).constData ());
  return v;
}

void gtk_file_selection_set_select_multiple (GtkFileSelection *fs, gboolean multiple)
{
  if (fs->file_list) gtk_clist_set_selection_mode (GTK_CLIST (fs->file_list), multiple ? GTK_SELECTION_MULTIPLE : GTK_SELECTION_SINGLE);
  if (auto *fd = gtkqt_q<QFileDialog> (GTK_WIDGET (fs))) fd->setFileMode (multiple ? QFileDialog::ExistingFiles : QFileDialog::AnyFile);
}
void gtk_file_selection_complete (GtkFileSelection *fs, const gchar *pattern)
{
  if (gtkqt_api == 1 && fs->file_list) {
    QString p = QFile::decodeName (pattern ? pattern : "");
    int slash = p.lastIndexOf ('/');
    QString name = p.mid (slash + 1);
    bool wild = name.contains ('*') || name.contains ('?');
    g_object_set_data_full (G_OBJECT (fs), "gtkqt-fs-pattern", wild ? g_strdup (QFile::encodeName (name).constData ()) : nullptr, g_free);
    if (slash >= 0) fs1_populate (fs, slash == 0 ? QStringLiteral ("/") : p.left (slash));
    else fs1_populate (fs, fs1_dir (fs));
    gtk_entry_set_text (GTK_ENTRY (fs->selection_entry), QFile::encodeName (name).constData ());
    return;
  }
  if (auto *fd = gtkqt_q<QFileDialog> (GTK_WIDGET (fs))) fd->setNameFilter (gtkqt_str (pattern));
}
void gtk_file_selection_show_fileop_buttons (GtkFileSelection *fs) { if (fs->button_area && gtkqt_api == 1) gtk_widget_show (fs->button_area); }
void gtk_file_selection_hide_fileop_buttons (GtkFileSelection *fs) { if (fs->button_area && gtkqt_api == 1) gtk_widget_hide (fs->button_area); }

void gtk_file_chooser_set_extra_widget (GtkFileChooser *chooser, GtkWidget *extra)
{
  auto *fd = gtkqt_q<QFileDialog> (GTK_WIDGET (chooser));
  if (!fd) return;
  if (auto *old = (GtkWidget *) g_object_get_data (G_OBJECT (chooser), "gtkqt-extra-widget")) {
    if (QWidget *oq = gtkqt_qw (old)) { oq->hide (); oq->setParent (nullptr); }
  }
  if (extra) g_object_ref_sink (extra);
  g_object_set_data_full (G_OBJECT (chooser), "gtkqt-extra-widget", extra, extra ? g_object_unref : nullptr);
  if (!extra) return;
  auto *grid = qobject_cast<QGridLayout *> (fd->layout ());
  QWidget *eq = gtkqt_qw (extra);
  if (!grid || !eq) return;
  grid->addWidget (eq, grid->rowCount (), 0, 1, grid->columnCount ());
  if (gtk_widget_get_visible (extra)) eq->show ();
}

GtkWidget *gtk_file_chooser_get_extra_widget (GtkFileChooser *chooser)
{
  return (GtkWidget *) g_object_get_data (G_OBJECT (chooser), "gtkqt-extra-widget");
}

/* the preview widget goes to the right of the file list, shown while the
 * program says it is active (gtk_file_chooser_set_preview_widget_active) */
static void preview_sync (GtkFileChooser *chooser)
{
  auto *pw = (GtkWidget *) g_object_get_data (G_OBJECT (chooser), "gtkqt-preview-widget");
  QWidget *pq = pw ? gtkqt_qw (pw) : nullptr;
  if (!pq) return;
  bool active = !g_object_get_data (G_OBJECT (chooser), "gtkqt-preview-inactive");
  pq->setVisible (active && gtk_widget_get_visible (pw));
}

void gtk_file_chooser_set_preview_widget (GtkFileChooser *chooser, GtkWidget *preview)
{
  auto *fd = gtkqt_q<QFileDialog> (GTK_WIDGET (chooser));
  if (auto *old = (GtkWidget *) g_object_get_data (G_OBJECT (chooser), "gtkqt-preview-widget"))
    if (QWidget *oq = gtkqt_qw (old)) { oq->hide (); oq->setParent (nullptr); }
  if (preview) g_object_ref_sink (preview);
  g_object_set_data_full (G_OBJECT (chooser), "gtkqt-preview-widget", preview, preview ? g_object_unref : nullptr);
  if (!preview || !fd) return;
  QWidget *pq = gtkqt_qw (preview);
  auto *splitter = fd->findChild<QSplitter *> (QStringLiteral ("splitter"));
  if (!pq) return;
  if (splitter) {
    splitter->addWidget (pq);
    splitter->setCollapsible (splitter->indexOf (pq), false);
  } else if (auto *grid = qobject_cast<QGridLayout *> (fd->layout ())) {
    grid->addWidget (pq, 1, grid->columnCount (), 1, 1);
  }
  preview_sync (chooser);
  g_signal_connect_object (preview, "notify::visible", G_CALLBACK (+[] (GObject *, GParamSpec *, gpointer c) {
    preview_sync (GTK_FILE_CHOOSER (c));
  }), chooser, (GConnectFlags) 0);
}
GtkWidget *gtk_file_chooser_get_preview_widget (GtkFileChooser *chooser)
{
  return (GtkWidget *) g_object_get_data (G_OBJECT (chooser), "gtkqt-preview-widget");
}
void gtk_file_chooser_set_preview_widget_active (GtkFileChooser *chooser, gboolean active)
{
  g_object_set_data (G_OBJECT (chooser), "gtkqt-preview-inactive", GINT_TO_POINTER (!active));
  preview_sync (chooser);
}
gboolean gtk_file_chooser_get_preview_widget_active (GtkFileChooser *chooser)
{
  return !g_object_get_data (G_OBJECT (chooser), "gtkqt-preview-inactive");
}
/* the file name GTK puts under the preview: Qt's dialog shows the
 * selection in its name field already */
void gtk_file_chooser_set_use_preview_label (GtkFileChooser *chooser, gboolean use_label)
{
  g_object_set_data (G_OBJECT (chooser), "gtkqt-no-preview-label", GINT_TO_POINTER (!use_label));
}
gboolean gtk_file_chooser_get_use_preview_label (GtkFileChooser *chooser)
{
  return !g_object_get_data (G_OBJECT (chooser), "gtkqt-no-preview-label");
}
GFile *gtk_file_chooser_get_preview_file (GtkFileChooser *chooser)
{
  gchar *f = gtk_file_chooser_get_preview_filename (chooser);
  GFile *file = f ? g_file_new_for_path (f) : nullptr;
  g_free (f);
  return file;
}

/* choices: a combo box per choice (a check box when it has no options),
 * in a row under the file list, as GTK puts them */
struct ChooserChoice {
  QPointer<QComboBox> combo;
  QPointer<QCheckBox> check;
  QStringList ids;
};
static QHash<QString, ChooserChoice> *chooser_choices (GtkFileChooser *chooser)
{
  auto *h = static_cast<QHash<QString, ChooserChoice> *> (g_object_get_data (G_OBJECT (chooser), "gtkqt-choices"));
  if (!h) {
    h = new QHash<QString, ChooserChoice>;
    g_object_set_data_full (G_OBJECT (chooser), "gtkqt-choices", h, [] (gpointer p) { delete static_cast<QHash<QString, ChooserChoice> *> (p); });
  }
  return h;
}
static QHBoxLayout *chooser_choice_row (QFileDialog *fd)
{
  auto *row = fd->findChild<QWidget *> (QStringLiteral ("gtkqt-choices"));
  if (!row) {
    row = new QWidget (fd);
    row->setObjectName (QStringLiteral ("gtkqt-choices"));
    auto *hl = new QHBoxLayout (row);
    hl->setContentsMargins (0, 0, 0, 0);
    hl->addStretch (1);
    if (auto *grid = qobject_cast<QGridLayout *> (fd->layout ())) grid->addWidget (row, grid->rowCount (), 0, 1, grid->columnCount ());
    row->show ();
  }
  return static_cast<QHBoxLayout *> (row->layout ());
}

void gtk_file_chooser_add_choice (GtkFileChooser *chooser, const char *id, const char *label, const char **options,
                                  const char **option_labels)
{
  auto *fd = gtkqt_q<QFileDialog> (GTK_WIDGET (chooser));
  if (!fd || !id) return;
  gtk_file_chooser_remove_choice (chooser, id);
  QHBoxLayout *row = chooser_choice_row (fd);
  ChooserChoice c;
  if (options) {
    auto *lab = new QLabel (gtkqt_str (label));
    lab->setObjectName (QStringLiteral ("gtkqt-choice-label-") + QString::fromUtf8 (id));
    c.combo = new QComboBox;
    for (int i = 0; options[i]; i++) {
      c.ids << QString::fromUtf8 (options[i]);
      c.combo->addItem (gtkqt_str (option_labels ? option_labels[i] : options[i]));
    }
    lab->setBuddy (c.combo);
    row->insertWidget (row->count () - 1, lab);
    row->insertWidget (row->count () - 1, c.combo);
  } else {
    c.check = new QCheckBox (gtkqt_str (label));
    row->insertWidget (row->count () - 1, c.check);
  }
  chooser_choices (chooser)->insert (QString::fromUtf8 (id), c);
}

void gtk_file_chooser_remove_choice (GtkFileChooser *chooser, const char *id)
{
  auto *h = chooser_choices (chooser);
  auto it = h->find (QString::fromUtf8 (id));
  if (it == h->end ()) return;
  delete it->combo.data ();
  delete it->check.data ();
  if (auto *fd = gtkqt_q<QFileDialog> (GTK_WIDGET (chooser)))
    delete fd->findChild<QLabel *> (QStringLiteral ("gtkqt-choice-label-") + QString::fromUtf8 (id));
  h->erase (it);
}

void gtk_file_chooser_set_choice (GtkFileChooser *chooser, const char *id, const char *option)
{
  auto *h = chooser_choices (chooser);
  auto it = h->find (QString::fromUtf8 (id));
  if (it == h->end ()) return;
  if (it->combo) { int i = it->ids.indexOf (QString::fromUtf8 (option)); if (i >= 0) it->combo->setCurrentIndex (i); }
  if (it->check) it->check->setChecked (g_strcmp0 (option, "true") == 0);
}

const char *gtk_file_chooser_get_choice (GtkFileChooser *chooser, const char *id)
{
  auto *h = chooser_choices (chooser);
  auto it = h->find (QString::fromUtf8 (id));
  if (it == h->end ()) return nullptr;
  QString v;
  if (it->combo) v = it->ids.value (it->combo->currentIndex ());
  if (it->check) v = it->check->isChecked () ? QStringLiteral ("true") : QStringLiteral ("false");
  return gtkqt_ret (GTK_WIDGET (chooser), v);
}

} /* extern "C" */

/* ======================================================================
 * The font choosers on QFontDialog: GtkFontSelectionDialog and
 * GtkFontChooserDialog (a window), GtkFontSelection and
 * GtkFontChooserWidget (embedded). The dialog's fontsel field is a
 * GtkFontSelection speaking for the dialog's own QFontDialog.
 * ====================================================================== */
static QFontDialog *fontdlg (gpointer w)
{
  if (!w) return nullptr;
  if (auto *owner = (GtkWidget *) g_object_get_data (G_OBJECT (w), "gtkqt-font-owner")) w = owner;
  return gtkqt_q<QFontDialog> (GTK_WIDGET (w));
}
/* QFontDialog makes its parts in order: family, style, size, then the sample */
static QList<QListView *> fontdlg_lists (QFontDialog *fd) { return fd->findChildren<QListView *> (); }
static QLineEdit *fontdlg_sample (QFontDialog *fd)
{
  for (QGroupBox *g : fd->findChildren<QGroupBox *> ())
    if (QLineEdit *e = g->findChild<QLineEdit *> ()) return e;
  return nullptr;
}
static QGroupBox *fontdlg_sample_box (QFontDialog *fd)
{
  QLineEdit *e = fontdlg_sample (fd);
  return e ? qobject_cast<QGroupBox *> (e->parentWidget ()) : nullptr;
}

extern "C" {
gchar *gtkqt_fontsel_get (GtkWidget *w)
{
  QFontDialog *fd = fontdlg (w);
  if (!fd) return nullptr;
  PangoFontDescription *desc = gtkqt_pango_from_font (fd->currentFont ());
  gchar *s = pango_font_description_to_string (desc);
  pango_font_description_free (desc);
  return s;
}
gboolean gtkqt_fontsel_set (GtkWidget *w, const gchar *fontname)
{
  QFontDialog *fd = fontdlg (w);
  if (!fd || !fontname) return FALSE;
  PangoFontDescription *desc = pango_font_description_from_string (fontname);
  fd->setCurrentFont (gtkqt_font_from_pango (desc));
  pango_font_description_free (desc);
  return TRUE;
}
void gtk_font_chooser_set_preview_text (GtkFontChooser *c, const gchar *text)
{
  if (QFontDialog *fd = fontdlg (c))
    if (QLineEdit *e = fontdlg_sample (fd)) e->setText (QString::fromUtf8 (text ? text : ""));
  g_object_set_data_full (G_OBJECT (c), "gtkqt-preview-text", g_strdup (text), g_free);
  if (g_object_class_find_property (G_OBJECT_GET_CLASS (c), "preview-text")) g_object_notify (G_OBJECT (c), "preview-text");
}
gchar *gtk_font_chooser_get_preview_text (GtkFontChooser *c)
{
  if (QFontDialog *fd = fontdlg (c))
    if (QLineEdit *e = fontdlg_sample (fd)) return g_strdup (e->text ().toUtf8 ().constData ());
  return g_strdup ((const char *) g_object_get_data (G_OBJECT (c), "gtkqt-preview-text"));
}
void gtk_font_chooser_set_show_preview_entry (GtkFontChooser *c, gboolean show)
{
  if (QFontDialog *fd = fontdlg (c))
    if (QGroupBox *g = fontdlg_sample_box (fd)) g->setVisible (show);
  g_object_set_data (G_OBJECT (c), "gtkqt-hide-preview", GINT_TO_POINTER (!show));
}
gboolean gtk_font_chooser_get_show_preview_entry (GtkFontChooser *c) { return !g_object_get_data (G_OBJECT (c), "gtkqt-hide-preview"); }
gint gtk_font_chooser_get_font_size (GtkFontChooser *c)
{
  PangoFontDescription *d = gtk_font_chooser_get_font_desc (c);
  gint size = d ? pango_font_description_get_size (d) : -1;
  if (d) pango_font_description_free (d);
  return size;
}
/* the level: which of the family, style and size lists show */
void gtk_font_chooser_set_level (GtkFontChooser *c, GtkFontChooserLevel level)
{
  g_object_set_data (G_OBJECT (c), "gtkqt-level", GINT_TO_POINTER ((int) level + 1));
  QFontDialog *fd = fontdlg (c);
  if (!fd) return;
  QList<QListView *> lists = fontdlg_lists (fd);
  QList<QLineEdit *> edits = fd->findChildren<QLineEdit *> ();
  QList<QLabel *> labels;
  for (QLabel *l : fd->findChildren<QLabel *> ()) if (l->buddy ()) labels << l;
  bool show[3] = { true, (level & GTK_FONT_CHOOSER_LEVEL_STYLE) != 0, (level & GTK_FONT_CHOOSER_LEVEL_SIZE) != 0 };
  for (int i = 1; i < 3; i++) {
    if (i < lists.size ()) lists[i]->setVisible (show[i]);
    if (i < edits.size ()) edits[i]->setVisible (show[i]);
    for (QLabel *l : labels) if (i < edits.size () && l->buddy () == edits[i]) l->setVisible (show[i]);
  }
}
GtkFontChooserLevel gtk_font_chooser_get_level (GtkFontChooser *c)
{
  int v = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (c), "gtkqt-level"));
  return v ? (GtkFontChooserLevel) (v - 1) : (GtkFontChooserLevel) (GTK_FONT_CHOOSER_LEVEL_STYLE | GTK_FONT_CHOOSER_LEVEL_SIZE);
}
void gtk_font_chooser_set_language (GtkFontChooser *c, const char *language)
{
  g_object_set_data_full (G_OBJECT (c), "gtkqt-language", g_strdup (language), g_free);
}
char *gtk_font_chooser_get_language (GtkFontChooser *c)
{
  const char *l = (const char *) g_object_get_data (G_OBJECT (c), "gtkqt-language");
  return g_strdup (l ? l : pango_language_to_string (pango_language_get_default ()));
}
char *gtk_font_chooser_get_font_features (GtkFontChooser *) { return g_strdup (""); }
} /* extern "C" */

/* an embedded chooser: no buttons, a child widget, font-activated on a
 * double click or Return in its lists */
static bool font_activated_filter (GtkWidget *w, QEvent *e)
{
  bool act = e->type () == QEvent::MouseButtonDblClick
             || (e->type () == QEvent::KeyPress
                 && (static_cast<QKeyEvent *> (e)->key () == Qt::Key_Return || static_cast<QKeyEvent *> (e)->key () == Qt::Key_Enter));
  if (!act) return false;
  gchar *name = gtkqt_fontsel_get (w);
  g_signal_emit_by_name (w, "font-activated", name);
  g_free (name);
  return false;
}
class GtkQtFontActivate : public QObject {
public:
  GtkWidget *w;
  explicit GtkQtFontActivate (GtkWidget *wid, QObject *parent) : QObject (parent), w (wid) {}
  bool eventFilter (QObject *, QEvent *e) override { return font_activated_filter (w, e); }
};
static QObject *font_embedded_create (GtkWidget *w)
{
  auto *fd = new QFontDialog;
  fd->setOption (QFontDialog::DontUseNativeDialog, true);
  fd->setOption (QFontDialog::NoButtons, true);
  fd->setWindowFlags (Qt::Widget);
  fd->setSizeGripEnabled (false);
  fd->setCurrentFont (QApplication::font ());   /* GTK starts on the default font */
  /* strike-out and underline are not part of a Pango font description */
  for (QGroupBox *g : fd->findChildren<QGroupBox *> ())
    if (!g->findChild<QLineEdit *> ()) g->hide ();
    else if (QLineEdit *e = g->findChild<QLineEdit *> ()) e->setMinimumHeight (e->sizeHint ().height () * 3);   /* the room Effects gave it */
  gtkqt_connect (w, fd, &QFontDialog::currentFontChanged, [] (GtkWidget *cw, const QFont &) {
    if (g_object_class_find_property (G_OBJECT_GET_CLASS (cw), "font")) {
      g_object_notify (G_OBJECT (cw), "font");
      g_object_notify (G_OBJECT (cw), "font-desc");
    }
  });
  if (g_signal_lookup ("font-activated", G_OBJECT_TYPE (w))) {
    auto *f = new GtkQtFontActivate (w, fd);
    for (QListView *l : fontdlg_lists (fd)) l->installEventFilter (f);
  }
  return fd;
}

/* GtkFontSelection (GTK 2) */
static bool making_fontsel_standin;
G_DEFINE_TYPE (GtkFontSelection, gtk_font_selection, GTK_TYPE_VBOX)
static void gtk_font_selection_init (GtkFontSelection *) {}
static void gtk_font_selection_class_init (GtkFontSelectionClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), [] (GtkWidget *w) -> QObject * {
    /* the dialog's fontsel: a stand-in for the dialog's own chooser */
    if (making_fontsel_standin) return new QWidget;
    return font_embedded_create (w);
  });
}

/* GtkFontChooserWidget (GTK 3/4) */
typedef struct { GtkBox parent_instance; } GtkFontChooserWidget;
typedef struct { GtkBoxClass parent_class; } GtkFontChooserWidgetClass;
G_DEFINE_TYPE (GtkFontChooserWidget, gtk_font_chooser_widget, GTK_TYPE_BOX)
static void gtk_font_chooser_widget_init (GtkFontChooserWidget *) {}

/* the GtkFontChooser properties, on the widget and the dialogs */
static void font_chooser_props (gpointer klass)
{
  gtkqt_prop (klass, g_param_spec_string ("font", nullptr, nullptr, "Sans 10", G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_font_chooser_set_font (GTK_FONT_CHOOSER (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_take_string (v, gtk_font_chooser_get_font (GTK_FONT_CHOOSER (o))); });
  gtkqt_prop (klass, g_param_spec_boxed ("font-desc", nullptr, nullptr, PANGO_TYPE_FONT_DESCRIPTION, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) {
                if (auto *d = (const PangoFontDescription *) g_value_get_boxed (v)) gtk_font_chooser_set_font_desc (GTK_FONT_CHOOSER (o), d);
              },
              [] (GObject *o, GValue *v) { g_value_take_boxed (v, gtk_font_chooser_get_font_desc (GTK_FONT_CHOOSER (o))); });
  gtkqt_prop (klass, g_param_spec_string ("preview-text", nullptr, nullptr, nullptr, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_font_chooser_set_preview_text (GTK_FONT_CHOOSER (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_take_string (v, gtk_font_chooser_get_preview_text (GTK_FONT_CHOOSER (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("show-preview-entry", nullptr, nullptr, TRUE, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_font_chooser_set_show_preview_entry (GTK_FONT_CHOOSER (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_font_chooser_get_show_preview_entry (GTK_FONT_CHOOSER (o))); });
  gtkqt_prop (klass, g_param_spec_int ("level", nullptr, nullptr, 0, 15, 3, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_font_chooser_set_level (GTK_FONT_CHOOSER (o), (GtkFontChooserLevel) g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, (int) gtk_font_chooser_get_level (GTK_FONT_CHOOSER (o))); });
  gtkqt_prop (klass, g_param_spec_string ("language", nullptr, nullptr, "", G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_font_chooser_set_language (GTK_FONT_CHOOSER (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_take_string (v, gtk_font_chooser_get_language (GTK_FONT_CHOOSER (o))); });
  if (!g_signal_lookup ("font-activated", G_TYPE_FROM_CLASS (klass)))
    g_signal_new ("font-activated", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_STRING);
}
static void gtk_font_chooser_widget_class_init (GtkFontChooserWidgetClass *klass)
{
  font_chooser_props (klass);
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), font_embedded_create);
}

extern "C" {
GtkWidget *gtk_font_selection_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_FONT_SELECTION, nullptr); }
gchar *gtk_font_selection_get_font_name (GtkFontSelection *f) { return gtkqt_fontsel_get (GTK_WIDGET (f)); }
gboolean gtk_font_selection_set_font_name (GtkFontSelection *f, const gchar *name) { return gtkqt_fontsel_set (GTK_WIDGET (f), name); }
const gchar *gtk_font_selection_get_preview_text (GtkFontSelection *f)
{
  gchar *t = gtk_font_chooser_get_preview_text (GTK_FONT_CHOOSER (f));
  g_object_set_data_full (G_OBJECT (f), "gtkqt-preview-ret", t, g_free);
  return t;
}
void gtk_font_selection_set_preview_text (GtkFontSelection *f, const gchar *text) { gtk_font_chooser_set_preview_text (GTK_FONT_CHOOSER (f), text); }
gint gtk_font_selection_get_size (GtkFontSelection *f) { return gtk_font_chooser_get_font_size (GTK_FONT_CHOOSER (f)); }
GtkWidget *gtk_font_chooser_widget_new (void) { return (GtkWidget *) g_object_new (gtk_font_chooser_widget_get_type (), nullptr); }
} /* extern "C" */

/* ======================================================================
 * GtkFontSelectionDialog: a QFontDialog
 * ====================================================================== */
G_DEFINE_TYPE (GtkFontSelectionDialog, gtk_font_selection_dialog, GTK_TYPE_DIALOG)

static QObject *font_dialog_create (GtkWidget *w)
{
  auto *fd = new QFontDialog;
  fd->setProperty ("gtkqt-self-drawn", true);
  fd->setOption (QFontDialog::DontUseNativeDialog, true);
  fd->setWindowFlag (Qt::Window);
  gtkqt_connect (w, fd, &QDialog::finished, [] (GtkWidget *dw, int result) {
    auto *fsd = GTK_FONT_SELECTION_DIALOG (dw);
    g_object_ref (dw);
    dw->priv->visible = false;
    GtkWidget *button = result == QDialog::Accepted ? fsd->ok_button : fsd->cancel_button;
    if (button) g_signal_emit_by_name (button, "clicked");
    if (dw->priv && !dw->priv->destroyed)
      gtk_dialog_response (GTK_DIALOG (dw), result == QDialog::Accepted ? GTK_RESPONSE_OK : GTK_RESPONSE_CANCEL);
    g_object_unref (dw);
  });
  return fd;
}

static void gtk_font_selection_dialog_init (GtkFontSelectionDialog *d)
{
  /* fontsel: GTK 2 programs read the choice through it */
  making_fontsel_standin = true;
  d->fontsel = (GtkWidget *) g_object_new (GTK_TYPE_FONT_SELECTION, nullptr);
  making_fontsel_standin = false;
  g_object_ref_sink (d->fontsel);
  g_object_set_data (G_OBJECT (d->fontsel), "gtkqt-font-owner", d);
  d->ok_button = (GtkWidget *) g_object_ref_sink (gtk_button_new_from_stock ("gtk-ok"));
  d->cancel_button = (GtkWidget *) g_object_ref_sink (gtk_button_new_from_stock ("gtk-cancel"));
  d->apply_button = (GtkWidget *) g_object_ref_sink (gtk_button_new_from_stock ("gtk-apply"));
}
static void font_dialog_dispose (GObject *o)
{
  auto *d = GTK_FONT_SELECTION_DIALOG (o);
  GtkWidget **owned[] = { &d->ok_button, &d->cancel_button, &d->apply_button, &d->fontsel };
  for (GtkWidget **w : owned)
    if (*w) { GtkWidget *t = *w; *w = nullptr; gtk_widget_destroy (t); g_object_unref (t); }
  G_OBJECT_CLASS (gtk_font_selection_dialog_parent_class)->dispose (o);
}
static void gtk_font_selection_dialog_class_init (GtkFontSelectionDialogClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = font_dialog_dispose;
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), font_dialog_create);
}

extern "C" {

GtkWidget *gtk_font_selection_dialog_new (const gchar *title)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_FONT_SELECTION_DIALOG, nullptr);
  if (title) gtk_window_set_title (GTK_WINDOW (w), title);
  auto *d = GTK_FONT_SELECTION_DIALOG (w);
  d->main_vbox = GTK_DIALOG (w)->vbox;
  d->action_area = GTK_DIALOG (w)->action_area;
  return w;
}

gchar *gtk_font_selection_dialog_get_font_name (GtkFontSelectionDialog *d) { return gtkqt_fontsel_get (GTK_WIDGET (d)); }
gboolean gtk_font_selection_dialog_set_font_name (GtkFontSelectionDialog *d, const gchar *fontname)
{
  return gtkqt_fontsel_set (GTK_WIDGET (d), fontname);
}
void gtk_font_selection_dialog_set_preview_text (GtkFontSelectionDialog *d, const gchar *text)
{
  gtk_font_chooser_set_preview_text (GTK_FONT_CHOOSER (d), text);
}
const gchar *gtk_font_selection_dialog_get_preview_text (GtkFontSelectionDialog *d)
{
  gchar *t = gtk_font_chooser_get_preview_text (GTK_FONT_CHOOSER (d));
  g_object_set_data_full (G_OBJECT (d), "gtkqt-preview-ret", t, g_free);
  return t;
}
GtkWidget *gtk_font_selection_dialog_get_font_selection (GtkFontSelectionDialog *d) { return d->fontsel; }
GtkWidget *gtk_font_selection_dialog_get_ok_button (GtkFontSelectionDialog *d) { return d->ok_button; }
GtkWidget *gtk_font_selection_dialog_get_cancel_button (GtkFontSelectionDialog *d) { return d->cancel_button; }
} /* extern "C" */

/* GtkFontChooserDialog: the same Qt font dialog */
typedef struct { GtkFontSelectionDialog parent_instance; } GtkFontChooserDialog;
typedef struct { GtkFontSelectionDialogClass parent_class; } GtkFontChooserDialogClass;
G_DEFINE_TYPE (GtkFontChooserDialog, gtk_font_chooser_dialog, GTK_TYPE_FONT_SELECTION_DIALOG)
static void gtk_font_chooser_dialog_init (GtkFontChooserDialog *) {}
static void gtk_font_chooser_dialog_class_init (GtkFontChooserDialogClass *klass) { font_chooser_props (klass); }

extern "C" {
GtkWidget *gtk_font_chooser_dialog_new (const gchar *title, GtkWindow *parent)
{
  GtkWidget *w = (GtkWidget *) g_object_new (gtk_font_chooser_dialog_get_type (), nullptr);
  if (title) gtk_window_set_title (GTK_WINDOW (w), title);
  if (parent) gtk_window_set_transient_for (GTK_WINDOW (w), parent);
  auto *d = GTK_FONT_SELECTION_DIALOG (w);
  d->main_vbox = GTK_DIALOG (w)->vbox;
  d->action_area = GTK_DIALOG (w)->action_area;
  return w;
}

/* ======================================================================
 * Misc
 * ====================================================================== */
void gtk_button_box_set_child_secondary (GtkButtonBox *widget, GtkWidget *child, gboolean is_secondary)
{
  g_return_if_fail (GTK_IS_BUTTON_BOX (widget) && GTK_IS_WIDGET (child));
  g_object_set_data (G_OBJECT (child), "gtkqt-secondary-child", GINT_TO_POINTER (is_secondary != FALSE));
  if (child->parent == GTK_WIDGET (widget)) gtkqt_box_relayout (GTK_WIDGET (widget));
}

gboolean gtk_button_box_get_child_secondary (GtkButtonBox *widget, GtkWidget *child)
{
  (void) widget;
  return g_object_get_data (G_OBJECT (child), "gtkqt-secondary-child") != nullptr;
}
void gtk_viewport_set_shadow_type (GtkViewport *viewport, GtkShadowType type)
{
  if (auto *f = qobject_cast<QFrame *> (gtkqt_qw (GTK_WIDGET (viewport))))
    f->setFrameShape (type == GTK_SHADOW_NONE ? QFrame::NoFrame : QFrame::StyledPanel);
}

} /* extern "C" */

/* a GtkAdjustment kept in step with a Qt scroll bar (both ways), owned by
 * owner under key (scrolled windows, text views) */
GtkAdjustment *gtkqt_scrollbar_adjustment (GObject *owner, const char *key, QScrollBar *sb)
{
  if (auto *a = (GtkAdjustment *) g_object_get_data (owner, key)) return a;
  auto *adj = (GtkAdjustment *) g_object_ref_sink (gtk_adjustment_new (0, 0, 0, 1, 10, 0));
  g_object_set_data_full (owner, key, adj, g_object_unref);
  if (!sb) return adj;
  auto sync = [adj, sb] {
    g_object_set_data (G_OBJECT (adj), "gtkqt-syncing", GINT_TO_POINTER (1));
    gtk_adjustment_configure (adj, sb->value (), sb->minimum (), sb->maximum () + sb->pageStep (), sb->singleStep (),
                              sb->pageStep (), sb->pageStep ());
    g_object_set_data (G_OBJECT (adj), "gtkqt-syncing", nullptr);
  };
  sync ();
  QObject::connect (sb, &QScrollBar::rangeChanged, sb, sync);
  QObject::connect (sb, &QScrollBar::valueChanged, sb, sync);
  QPointer<QScrollBar> guard (sb);
  g_signal_connect_data (adj, "value-changed", G_CALLBACK (+[] (GtkAdjustment *a, gpointer p) {
    if (g_object_get_data (G_OBJECT (a), "gtkqt-syncing")) return;
    auto *g = static_cast<QPointer<QScrollBar> *> (p);
    if (*g) (*g)->setValue ((int) std::lround (gtk_adjustment_get_value (a)));
  }), new QPointer<QScrollBar> (guard), [] (gpointer p, GClosure *) { delete static_cast<QPointer<QScrollBar> *> (p); }, (GConnectFlags) 0);
  return adj;
}

/* GtkScrolledWindow adjustments, kept in step with the Qt scroll bars */
static GtkAdjustment *scroll_adjustment (GtkScrolledWindow *sw, bool vertical)
{
  /* a child that scrolls itself (GtkLayout) has the window's adjustments */
  if (GtkWidget *child = GTK_BIN (sw)->child) {
    const char *prop = vertical ? "vadjustment" : "hadjustment";
    GParamSpec *ps = g_object_class_find_property (G_OBJECT_GET_CLASS (child), prop);
    if (ps && G_PARAM_SPEC_VALUE_TYPE (ps) == GTK_TYPE_ADJUSTMENT && (ps->flags & G_PARAM_READABLE)) {
      GtkAdjustment *adj = nullptr;
      g_object_get (child, prop, &adj, nullptr);
      if (adj) { g_object_unref (adj); return adj; }
    }
  }
  QWidget *qw = gtkqt_qw (GTK_WIDGET (sw));
  QAbstractScrollArea *area = qw ? qw->findChild<QAbstractScrollArea *> (QString (), Qt::FindDirectChildrenOnly) : nullptr;
  QScrollBar *sb = area ? (vertical ? area->verticalScrollBar () : area->horizontalScrollBar ()) : nullptr;
  return gtkqt_scrollbar_adjustment (G_OBJECT (sw), vertical ? "gtkqt-vadj" : "gtkqt-hadj", sb);
}

extern "C" {
GtkAdjustment *gtk_scrolled_window_get_hadjustment (GtkScrolledWindow *sw) { return scroll_adjustment (sw, false); }
GtkAdjustment *gtk_scrolled_window_get_vadjustment (GtkScrolledWindow *sw) { return scroll_adjustment (sw, true); }
/* a given adjustment: a child that scrolls itself takes it; NULL keeps
 * the window's own (GTK would make a fresh one) */
static void set_scroll_adjustment (GtkScrolledWindow *sw, GtkAdjustment *adj, bool vertical)
{
  if (!adj) return;
  GtkWidget *child = GTK_BIN (sw)->child;
  const char *prop = vertical ? "vadjustment" : "hadjustment";
  if (child && g_object_class_find_property (G_OBJECT_GET_CLASS (child), prop)) g_object_set (child, prop, adj, nullptr);
}
void gtk_scrolled_window_set_hadjustment (GtkScrolledWindow *sw, GtkAdjustment *adj) { set_scroll_adjustment (sw, adj, false); }
void gtk_scrolled_window_set_vadjustment (GtkScrolledWindow *sw, GtkAdjustment *adj) { set_scroll_adjustment (sw, adj, true); }
}

/* ---------- GtkScrollable: the widgets that scroll themselves ---------- */
G_DEFINE_INTERFACE (GtkScrollable, gtk_scrollable, G_TYPE_OBJECT)
static void gtk_scrollable_default_init (GtkScrollableInterface *) {}
/* the widgets that implement it here; added when the interface is first used */
static void scrollable_add_to_types ()
{
  static const GInterfaceInfo info = { nullptr, nullptr, nullptr };
  for (GType t : { gtk_tree_view_get_type (), gtk_text_view_get_type (), gtk_layout_get_type (), gtk_viewport_get_type () })
    if (!g_type_is_a (t, gtk_scrollable_get_type ())) g_type_add_interface_static (t, gtk_scrollable_get_type (), &info);
}
static GtkAdjustment *scrollable_adjustment (GtkScrollable *s, bool vertical)
{
  GObject *o = G_OBJECT (s);
  if (GTK_IS_TREE_VIEW (o))
    return vertical ? gtk_tree_view_get_vadjustment (GTK_TREE_VIEW (o)) : gtk_tree_view_get_hadjustment (GTK_TREE_VIEW (o));
  if (GTK_IS_LAYOUT (o))
    return vertical ? gtk_layout_get_vadjustment (GTK_LAYOUT (o)) : gtk_layout_get_hadjustment (GTK_LAYOUT (o));
  /* a viewport scrolls with its scrolled window */
  if (G_TYPE_CHECK_INSTANCE_TYPE (o, gtk_viewport_get_type ())) {
    GtkWidget *p = gtk_widget_get_parent (GTK_WIDGET (o));
    if (p && GTK_IS_SCROLLED_WINDOW (p))
      return vertical ? gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (p)) : gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (p));
    return nullptr;
  }
  QWidget *qw = GTK_IS_WIDGET (o) ? gtkqt_qw (GTK_WIDGET (o)) : nullptr;
  QAbstractScrollArea *area = qobject_cast<QAbstractScrollArea *> (qw);
  if (!area && qw) area = qw->findChild<QAbstractScrollArea *> ();
  if (!area) return nullptr;
  return gtkqt_scrollbar_adjustment (o, vertical ? "gtkqt-vadj" : "gtkqt-hadj",
                                     vertical ? area->verticalScrollBar () : area->horizontalScrollBar ());
}
static void scrollable_set_adjustment (GtkScrollable *s, GtkAdjustment *adj, bool vertical)
{
  GObject *o = G_OBJECT (s);
  if (GTK_IS_LAYOUT (o)) {
    if (vertical) gtk_layout_set_vadjustment (GTK_LAYOUT (o), adj); else gtk_layout_set_hadjustment (GTK_LAYOUT (o), adj);
    return;
  }
  /* the others keep their scroll bars' adjustments: follow the program's */
  GtkAdjustment *own = scrollable_adjustment (s, vertical);
  if (!adj || !own || adj == own) return;
  g_object_ref_sink (adj);
  gtk_adjustment_configure (adj, gtk_adjustment_get_value (own), gtk_adjustment_get_lower (own), gtk_adjustment_get_upper (own),
                            gtk_adjustment_get_step_increment (own), gtk_adjustment_get_page_increment (own), gtk_adjustment_get_page_size (own));
  g_signal_connect_object (own, "changed", G_CALLBACK (+[] (GtkAdjustment *own, GtkAdjustment *adj) {
    gtk_adjustment_configure (adj, gtk_adjustment_get_value (own), gtk_adjustment_get_lower (own), gtk_adjustment_get_upper (own),
                              gtk_adjustment_get_step_increment (own), gtk_adjustment_get_page_increment (own), gtk_adjustment_get_page_size (own));
  }), adj, (GConnectFlags) 0);
  g_signal_connect_object (own, "value-changed", G_CALLBACK (+[] (GtkAdjustment *own, GtkAdjustment *adj) {
    if (gtk_adjustment_get_value (adj) != gtk_adjustment_get_value (own)) gtk_adjustment_set_value (adj, gtk_adjustment_get_value (own));
  }), adj, (GConnectFlags) 0);
  g_signal_connect_object (adj, "value-changed", G_CALLBACK (+[] (GtkAdjustment *adj, GtkAdjustment *own) {
    if (gtk_adjustment_get_value (adj) != gtk_adjustment_get_value (own)) gtk_adjustment_set_value (own, gtk_adjustment_get_value (adj));
  }), own, (GConnectFlags) 0);
  g_object_set_data_full (o, vertical ? "gtkqt-program-vadj" : "gtkqt-program-hadj", adj, g_object_unref);
}

extern "C" {
GType gtkqt_scrollable_type (void)
{
  static gsize once;
  if (g_once_init_enter (&once)) { scrollable_add_to_types (); g_once_init_leave (&once, 1); }
  return gtk_scrollable_get_type ();
}
GtkAdjustment *gtk_scrollable_get_hadjustment (GtkScrollable *s) { gtkqt_scrollable_type (); return scrollable_adjustment (s, false); }
GtkAdjustment *gtk_scrollable_get_vadjustment (GtkScrollable *s) { gtkqt_scrollable_type (); return scrollable_adjustment (s, true); }
void gtk_scrollable_set_hadjustment (GtkScrollable *s, GtkAdjustment *a) { gtkqt_scrollable_type (); scrollable_set_adjustment (s, a, false); }
void gtk_scrollable_set_vadjustment (GtkScrollable *s, GtkAdjustment *a) { gtkqt_scrollable_type (); scrollable_set_adjustment (s, a, true); }
static GtkScrollablePolicy policy (GtkScrollable *s, const char *key) { return (GtkScrollablePolicy) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (s), key)); }
GtkScrollablePolicy gtk_scrollable_get_hscroll_policy (GtkScrollable *s) { return policy (s, "gtkqt-hscroll-policy"); }
GtkScrollablePolicy gtk_scrollable_get_vscroll_policy (GtkScrollable *s) { return policy (s, "gtkqt-vscroll-policy"); }
void gtk_scrollable_set_hscroll_policy (GtkScrollable *s, GtkScrollablePolicy p) { g_object_set_data (G_OBJECT (s), "gtkqt-hscroll-policy", GINT_TO_POINTER (p)); }
void gtk_scrollable_set_vscroll_policy (GtkScrollable *s, GtkScrollablePolicy p) { g_object_set_data (G_OBJECT (s), "gtkqt-vscroll-policy", GINT_TO_POINTER (p)); }
gboolean gtk_scrollable_get_border (GtkScrollable *, GtkBorder *) { return FALSE; }
}

/* ======================================================================
 * GTK 3 overrides, on the GTK 2 modify_* calls; devices
 * ====================================================================== */
static GtkStateType state_of_flags (GtkStateFlags f)
{
  if (f & GTK_STATE_FLAG_INSENSITIVE) return GTK_STATE_INSENSITIVE;
  if (f & GTK_STATE_FLAG_SELECTED) return GTK_STATE_SELECTED;
  if (f & GTK_STATE_FLAG_PRELIGHT) return GTK_STATE_PRELIGHT;
  if (f & GTK_STATE_FLAG_ACTIVE) return GTK_STATE_ACTIVE;
  return GTK_STATE_NORMAL;
}

static GdkColor color_of_rgba (const GdkRGBA *c)
{
  GdkColor g = { 0, (guint16) qRound (c->red * 65535), (guint16) qRound (c->green * 65535), (guint16) qRound (c->blue * 65535) };
  return g;
}


extern "C" {
void gtk_widget_override_font (GtkWidget *widget, const PangoFontDescription *font_desc)
{
  gtk_widget_modify_font (widget, (PangoFontDescription *) font_desc);
}

/* GTK 3's colour is the text's: of labels (fg) and of entries and views (text) */
void gtk_widget_override_color (GtkWidget *widget, GtkStateFlags state, const GdkRGBA *color)
{
  GdkColor c;
  if (color) c = color_of_rgba (color);
  gtk_widget_modify_fg (widget, state_of_flags (state), color ? &c : nullptr);
  gtk_widget_modify_text (widget, state_of_flags (state), color ? &c : nullptr);
}

void gtk_widget_override_background_color (GtkWidget *widget, GtkStateFlags state, const GdkRGBA *color)
{
  GdkColor c;
  if (color) c = color_of_rgba (color);
  gtk_widget_modify_bg (widget, state_of_flags (state), color ? &c : nullptr);
  gtk_widget_modify_base (widget, state_of_flags (state), color ? &c : nullptr);
}


} /* extern "C" */

/* ======================================================================
 * Key bindings: GtkBindingSet
 * ====================================================================== */
namespace {
struct BindingSignal {
  QByteArray signal;
  QList<QPair<GType, QVariant>> args;   /* G_TYPE_LONG, G_TYPE_DOUBLE or G_TYPE_STRING (also identifiers) */
};
struct BindingEntry {
  guint keyval;
  guint mods;
  QList<BindingSignal> signals;         /* emitted in order; none: the key is bound to nothing */
  bool skip = false;                    /* "unbind": stops the search */
};
struct BindingPath { GtkPathType type; QByteArray pattern; int priority; };
struct BindingSetData { QList<BindingEntry> entries; QList<BindingPath> paths; };
QHash<QByteArray, GtkBindingSet *> &binding_sets () { static QHash<QByteArray, GtkBindingSet *> h; return h; }
QList<GtkBindingSet *> &path_binding_sets () { static QList<GtkBindingSet *> l; return l; }
QHash<GType, GtkBindingSet *> &class_binding_sets () { static QHash<GType, GtkBindingSet *> h; return h; }
BindingSetData *bsd (GtkBindingSet *s) { return static_cast<BindingSetData *> (s->gtkqt_priv); }
const guint binding_mods = GDK_SHIFT_MASK | GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_SUPER_MASK | GDK_HYPER_MASK | GDK_META_MASK;

void binding_remove (GtkBindingSet *s, guint keyval, guint mods)
{
  keyval = gdk_keyval_to_lower (keyval);
  mods &= binding_mods;
  QList<BindingEntry> &l = bsd (s)->entries;
  for (int i = l.size () - 1; i >= 0; i--)
    if (l[i].keyval == keyval && l[i].mods == mods) l.removeAt (i);
}

/* the entry for a key, created when missing (GTK appends further signals to it) */
BindingEntry &binding_entry (GtkBindingSet *s, guint keyval, guint mods)
{
  keyval = gdk_keyval_to_lower (keyval);
  mods &= binding_mods;
  QList<BindingEntry> &l = bsd (s)->entries;
  for (BindingEntry &e : l)
    if (e.keyval == keyval && e.mods == mods && !e.skip) return e;
  binding_remove (s, keyval, mods);
  l << BindingEntry { keyval, mods, {}, false };
  return l.last ();
}

/* emit one signal, converting its arguments to the signal's types; an
 * identifier (or string) argument names a value of an enum or flags type */
bool binding_emit_signal (GObject *o, const BindingSignal &e)
{
  guint id = g_signal_lookup (e.signal.constData (), G_OBJECT_TYPE (o));
  if (!id) return false;
  GSignalQuery q;
  g_signal_query (id, &q);
  if (q.n_params != (guint) e.args.size ()) return false;
  QVector<GValue> params (q.n_params + 1);
  for (GValue &v : params) v = G_VALUE_INIT;
  g_value_init (&params[0], G_OBJECT_TYPE (o));
  g_value_set_object (&params[0], o);
  bool ok = true;
  for (guint i = 0; i < q.n_params && ok; i++) {
    const auto &a = e.args[i];
    GType want = q.param_types[i] & ~G_SIGNAL_TYPE_STATIC_SCOPE;
    g_value_init (&params[i + 1], want);
    if (a.first == G_TYPE_STRING && G_TYPE_IS_ENUM (want)) {
      auto *ec = (GEnumClass *) g_type_class_ref (want);
      QByteArray n = a.second.toByteArray ();
      GEnumValue *ev = g_enum_get_value_by_nick (ec, n.constData ());
      if (!ev) ev = g_enum_get_value_by_name (ec, n.constData ());
      if (ev) g_value_set_enum (&params[i + 1], ev->value); else ok = false;
      g_type_class_unref (ec);
      continue;
    }
    if (a.first == G_TYPE_STRING && G_TYPE_IS_FLAGS (want)) {
      auto *fc = (GFlagsClass *) g_type_class_ref (want);
      guint flags = 0;
      for (const QByteArray &n : a.second.toByteArray ().split ('|')) {
        QByteArray t = n.trimmed ();
        GFlagsValue *fv = g_flags_get_value_by_nick (fc, t.constData ());
        if (!fv) fv = g_flags_get_value_by_name (fc, t.constData ());
        if (fv) flags |= fv->value; else ok = false;
      }
      g_value_set_flags (&params[i + 1], flags);
      g_type_class_unref (fc);
      continue;
    }
    GValue src = G_VALUE_INIT;
    g_value_init (&src, a.first);
    if (a.first == G_TYPE_LONG) g_value_set_long (&src, a.second.toLongLong ());
    else if (a.first == G_TYPE_DOUBLE) g_value_set_double (&src, a.second.toDouble ());
    else g_value_set_string (&src, a.second.toByteArray ().constData ());
    if (G_TYPE_IS_ENUM (want) && a.first == G_TYPE_LONG) g_value_set_enum (&params[i + 1], (gint) a.second.toLongLong ());
    else if (G_TYPE_IS_FLAGS (want) && a.first == G_TYPE_LONG) g_value_set_flags (&params[i + 1], (guint) a.second.toLongLong ());
    else if (want == G_TYPE_BOOLEAN && a.first == G_TYPE_STRING) {
      QByteArray n = a.second.toByteArray ().toLower ();
      g_value_set_boolean (&params[i + 1], n == "true" || n == "1");
    } else ok = g_value_transform (&src, &params[i + 1]);
    g_value_unset (&src);
  }
  if (ok) {
    GValue ret = G_VALUE_INIT;
    if (q.return_type != G_TYPE_NONE) g_value_init (&ret, q.return_type & ~G_SIGNAL_TYPE_STATIC_SCOPE);
    g_signal_emitv (params.data (), id, 0, q.return_type != G_TYPE_NONE ? &ret : nullptr);
    if (G_IS_VALUE (&ret)) g_value_unset (&ret);
  } else {
    g_warning ("gtk-made-qt: binding signal \"%s\" on %s: arguments do not fit", e.signal.constData (), G_OBJECT_TYPE_NAME (o));
  }
  for (GValue &v : params) if (G_IS_VALUE (&v)) g_value_unset (&v);
  return ok;
}

/* GTK: the entry handles the key when its signals were all emitted */
bool binding_emit (GObject *o, const BindingEntry &e)
{
  bool ok = true;
  const QList<BindingSignal> sigs = e.signals;
  for (const BindingSignal &s : sigs) ok = binding_emit_signal (o, s) && ok;
  return ok;
}

/* -1: no entry for the key; 0: unbound; 1: handled */
int binding_set_activate (GtkBindingSet *s, GObject *object, guint keyval, guint mods)
{
  /* a copy: handlers may add bindings (new classes) while it is emitted */
  const QList<BindingEntry> entries = bsd (s)->entries;
  for (const BindingEntry &e : entries)
    if (e.keyval == keyval && e.mods == mods) return e.skip ? 0 : (binding_emit (object, e) ? 1 : -1);
  return -1;
}

BindingSignal binding_signal_from_args (const gchar *signal_name, GSList *args)
{
  /* GtkBindingArg: { GType arg_type; union { glong long_data; gdouble double_data; gchar *string_data; } d; } */
  struct Arg { GType arg_type; union { glong long_data; gdouble double_data; gchar *string_data; } d; };
  BindingSignal sig { QByteArray (signal_name), {} };
  for (GSList *l = args; l; l = l->next) {
    auto *a = static_cast<Arg *> (l->data);
    GType f = G_TYPE_FUNDAMENTAL (a->arg_type);
    if (f == G_TYPE_DOUBLE || f == G_TYPE_FLOAT)
      sig.args << qMakePair (G_TYPE_DOUBLE, QVariant (a->d.double_data));
    else if (f == G_TYPE_STRING || a->arg_type == gtk_identifier_get_type ())
      sig.args << qMakePair (G_TYPE_STRING, QVariant (QByteArray (a->d.string_data)));
    else
      sig.args << qMakePair (G_TYPE_LONG, QVariant ((qlonglong) a->d.long_data));
  }
  return sig;
}
}

extern "C" {

GType gtk_identifier_get_type (void)
{
  static GType t = 0;
  if (!t) {
    GTypeInfo info = {};
    t = g_type_register_static (G_TYPE_STRING, "GtkIdentifier", &info, (GTypeFlags) 0);
  }
  return t;
}

GtkBindingSet *gtk_binding_set_new (const gchar *set_name)
{
  auto *s = g_new0 (GtkBindingSet, 1);
  s->set_name = g_strdup (set_name);
  s->gtkqt_priv = new BindingSetData;
  binding_sets ().insert (QByteArray (set_name), s);
  return s;
}

GtkBindingSet *gtk_binding_set_find (const gchar *set_name) { return binding_sets ().value (QByteArray (set_name)); }

GtkBindingSet *gtk_binding_set_by_class (gpointer object_class)
{
  GType t = G_TYPE_FROM_CLASS (object_class);
  if (GtkBindingSet *s = class_binding_sets ().value (t)) return s;
  GtkBindingSet *s = gtk_binding_set_new (g_type_name (t));
  class_binding_sets ().insert (t, s);
  return s;
}

/* rc files attach named sets to widgets: class "GtkEntry" binding "emacs" */
void gtk_binding_set_add_path (GtkBindingSet *s, GtkPathType path_type, const gchar *path_pattern, GtkPathPriorityType priority)
{
  g_return_if_fail (s && path_pattern);
  QByteArray pat (path_pattern);
  for (const BindingPath &p : bsd (s)->paths)
    if (p.type == path_type && p.pattern == pat) return;
  bsd (s)->paths << BindingPath { path_type, pat, (int) priority };
  path_binding_sets ().removeAll (s);
  path_binding_sets () << s;
}

void gtk_binding_entry_add_signal (GtkBindingSet *s, guint keyval, GdkModifierType mods, const gchar *signal_name, guint n_args, ...)
{
  g_return_if_fail (s && signal_name);
  BindingSignal sig { QByteArray (signal_name), {} };
  va_list ap;
  va_start (ap, n_args);
  for (guint i = 0; i < n_args; i++) {
    GType t = va_arg (ap, GType);
    if (t == gtk_identifier_get_type ()) {
      sig.args << qMakePair (G_TYPE_STRING, QVariant (QByteArray (va_arg (ap, const gchar *))));
      continue;
    }
    switch (G_TYPE_FUNDAMENTAL (t)) {
    case G_TYPE_CHAR: case G_TYPE_UCHAR: case G_TYPE_INT: case G_TYPE_UINT: case G_TYPE_BOOLEAN:
    case G_TYPE_ENUM: case G_TYPE_FLAGS:
      sig.args << qMakePair (G_TYPE_LONG, QVariant ((qlonglong) va_arg (ap, gint)));
      break;
    case G_TYPE_LONG: case G_TYPE_ULONG:
      sig.args << qMakePair (G_TYPE_LONG, QVariant ((qlonglong) va_arg (ap, glong)));
      break;
    case G_TYPE_FLOAT: case G_TYPE_DOUBLE:
      sig.args << qMakePair (G_TYPE_DOUBLE, QVariant (va_arg (ap, gdouble)));
      break;
    case G_TYPE_STRING:
      sig.args << qMakePair (G_TYPE_STRING, QVariant (QByteArray (va_arg (ap, const gchar *))));
      break;
    default:
      g_warning ("gtk_binding_entry_add_signal: unsupported argument type %s", g_type_name (t));
      va_end (ap);
      return;
    }
  }
  va_end (ap);
  binding_entry (s, keyval, mods).signals << sig;
}

void gtk_binding_entry_add_signall (GtkBindingSet *s, guint keyval, GdkModifierType mods, const gchar *signal_name, GSList *args)
{
  g_return_if_fail (s && signal_name);
  binding_entry (s, keyval, mods).signals << binding_signal_from_args (signal_name, args);
}

void gtk_binding_entry_remove (GtkBindingSet *s, guint keyval, GdkModifierType mods) { if (s) binding_remove (s, keyval, mods); }

/* an entry bound to nothing: the key is consumed */
void gtk_binding_entry_clear (GtkBindingSet *s, guint keyval, GdkModifierType mods)
{
  if (!s) return;
  binding_remove (s, keyval, mods);
  binding_entry (s, keyval, mods);
}

/* a skip entry stops the search in parent classes' sets */
void gtk_binding_entry_skip (GtkBindingSet *s, guint keyval, GdkModifierType mods)
{
  if (!s) return;
  binding_remove (s, keyval, mods);
  BindingEntry e { gdk_keyval_to_lower (keyval), (guint) mods & binding_mods, {}, true };
  bsd (s)->entries << e;
}

/* GTK's order: sets from CSS (-gtk-key-bindings), then sets attached by
 * path (rc: widget, widget_class, class) by priority, then the class sets
 * of the widget's type and its parents */
gboolean gtk_bindings_activate (GObject *object, guint keyval, GdkModifierType modifiers)
{
  keyval = gdk_keyval_to_lower (keyval);
  guint mods = (guint) modifiers & binding_mods;
  if (GTK_IS_WIDGET (object)) {
    auto *w = GTK_WIDGET (object);
    for (GtkBindingSet *s : gtkqt_css_binding_sets (w)) {
      int r = binding_set_activate (s, object, keyval, mods);
      if (r >= 0) return r;
    }
    QList<QPair<int, GtkBindingSet *>> matched;
    const QList<GtkBindingSet *> &all = path_binding_sets ();
    for (int i = all.size () - 1; i >= 0; i--) {   /* later sets win at equal priority */
      int best = -1;
      for (const BindingPath &p : bsd (all[i])->paths)
        if (p.priority > best && gtkqt_widget_path_match (w, p.type, p.pattern.constData ())) best = p.priority;
      if (best >= 0) matched << qMakePair (best, all[i]);
    }
    std::stable_sort (matched.begin (), matched.end (), [] (const auto &a, const auto &b) { return a.first > b.first; });
    for (const auto &m : matched) {
      int r = binding_set_activate (m.second, object, keyval, mods);
      if (r >= 0) return r;
    }
  }
  for (GType t = G_OBJECT_TYPE (object); t; t = g_type_parent (t)) {
    GtkBindingSet *s = class_binding_sets ().value (t);
    if (!s) continue;
    int r = binding_set_activate (s, object, keyval, mods);
    if (r >= 0) return r;
  }
  return FALSE;
}

gboolean gtk_bindings_activate_event (GObject *object, GdkEventKey *event)
{
  return event && gtk_bindings_activate (object, event->keyval, (GdkModifierType) event->state);
}

} /* extern "C" */

gboolean gtkqt_bindings_activate (GtkWidget *widget, guint keyval, guint state)
{
  if (class_binding_sets ().isEmpty () && path_binding_sets ().isEmpty () && gtkqt_css_binding_sets (widget).isEmpty ()) return FALSE;
  return gtk_bindings_activate (G_OBJECT (widget), keyval, (GdkModifierType) state);
}

/* ======================================================================
 * GtkStatusIcon on QSystemTrayIcon: a click activates, the context click
 * asks for the program's popup menu, blinking swaps the icon on a timer
 * ====================================================================== */
namespace {
struct StatusIconData {
  QSystemTrayIcon *tray = nullptr;
  QTimer *blink = nullptr;
  QIcon icon;
  GdkPixbuf *pixbuf = nullptr;
  bool blink_off = false;
  bool visible = true;
};
StatusIconData *sid (gpointer o) { return static_cast<StatusIconData *> (((GtkStatusIcon *) o)->priv); }
void status_icon_show (GtkStatusIcon *s)
{
  StatusIconData *d = sid (s);
  d->tray->setIcon (d->blink_off ? QIcon () : d->icon);
  d->tray->setVisible (d->visible && !d->icon.isNull ());
}
}

G_DEFINE_TYPE (GtkStatusIcon, gtk_status_icon, G_TYPE_OBJECT)

static void gtk_status_icon_init (GtkStatusIcon *s)
{
  gtkqt_ensure_app ();
  auto *d = new StatusIconData;
  s->priv = d;
  d->tray = new QSystemTrayIcon;
  QObject::connect (d->tray, &QSystemTrayIcon::activated, d->tray, [s] (QSystemTrayIcon::ActivationReason r) {
    GtkQtEmitGuard guard;
    /* the click as GTK reports it first: the program may take it */
    guint button = r == QSystemTrayIcon::Context ? 3 : r == QSystemTrayIcon::MiddleClick ? 2 : 1;
    GdkEvent *ev = gdk_event_new (r == QSystemTrayIcon::DoubleClick ? GDK_2BUTTON_PRESS : GDK_BUTTON_PRESS);
    QPoint p = QCursor::pos ();
    ev->button.button = button;
    ev->button.x_root = ev->button.x = p.x ();
    ev->button.y_root = ev->button.y = p.y ();
    ev->button.time = (guint32) QDateTime::currentMSecsSinceEpoch ();
    gboolean handled = FALSE;
    g_signal_emit_by_name (s, "button-press-event", &ev->button, &handled);
    if (!handled) {
      ev->type = GDK_BUTTON_RELEASE;
      g_signal_emit_by_name (s, "button-release-event", &ev->button, &handled);
    }
    gdk_event_free (ev);
    if (handled) return;
    if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) g_signal_emit_by_name (s, "activate");
    else if (r == QSystemTrayIcon::Context) g_signal_emit_by_name (s, "popup-menu", 3u, 0u);
  });
}

static void status_icon_finalize (GObject *o)
{
  StatusIconData *d = sid (o);
  delete d->blink;
  delete d->tray;
  if (d->pixbuf) g_object_unref (d->pixbuf);
  delete d;
  G_OBJECT_CLASS (gtk_status_icon_parent_class)->finalize (o);
}

static void gtk_status_icon_class_init (GtkStatusIconClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = status_icon_finalize;
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("activate", t, (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_ACTION), 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("popup-menu", t, (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_ACTION), 0, nullptr, nullptr, nullptr,
                G_TYPE_NONE, 2, G_TYPE_UINT, G_TYPE_UINT);
  g_signal_new ("size-changed", t, G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 1, G_TYPE_INT);
  for (const char *n : { "button-press-event", "button-release-event", "scroll-event" })
    g_signal_new (n, t, G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 1, G_TYPE_POINTER);
  g_signal_new ("query-tooltip", t, G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 4,
                G_TYPE_INT, G_TYPE_INT, G_TYPE_BOOLEAN, G_TYPE_OBJECT);
}

extern "C" {

GtkStatusIcon *gtk_status_icon_new (void) { return (GtkStatusIcon *) g_object_new (GTK_TYPE_STATUS_ICON, nullptr); }
GtkStatusIcon *gtk_status_icon_new_from_pixbuf (GdkPixbuf *pixbuf) { auto *s = gtk_status_icon_new (); gtk_status_icon_set_from_pixbuf (s, pixbuf); return s; }
GtkStatusIcon *gtk_status_icon_new_from_file (const gchar *filename) { auto *s = gtk_status_icon_new (); gtk_status_icon_set_from_file (s, filename); return s; }
GtkStatusIcon *gtk_status_icon_new_from_stock (const gchar *stock_id) { auto *s = gtk_status_icon_new (); gtk_status_icon_set_from_stock (s, stock_id); return s; }
GtkStatusIcon *gtk_status_icon_new_from_icon_name (const gchar *name) { auto *s = gtk_status_icon_new (); gtk_status_icon_set_from_icon_name (s, name); return s; }

static void status_icon_set (GtkStatusIcon *s, const QIcon &icon, GdkPixbuf *pixbuf)
{
  StatusIconData *d = sid (s);
  d->icon = icon;
  if (pixbuf) g_object_ref (pixbuf);
  if (d->pixbuf) g_object_unref (d->pixbuf);
  d->pixbuf = pixbuf;
  status_icon_show (s);
}

void gtk_status_icon_set_from_pixbuf (GtkStatusIcon *s, GdkPixbuf *pixbuf)
{
  status_icon_set (s, pixbuf ? QIcon (QPixmap::fromImage (gtkqt_pixbuf_image (pixbuf))) : QIcon (), pixbuf);
}
void gtk_status_icon_set_from_file (GtkStatusIcon *s, const gchar *filename) { status_icon_set (s, QIcon (gtkqt_str (filename)), nullptr); }
void gtk_status_icon_set_from_stock (GtkStatusIcon *s, const gchar *stock_id) { status_icon_set (s, gtkqt_icon (stock_id), nullptr); }
void gtk_status_icon_set_from_icon_name (GtkStatusIcon *s, const gchar *name) { status_icon_set (s, gtkqt_icon (name), nullptr); }
void gtk_status_icon_set_tooltip (GtkStatusIcon *s, const gchar *text) { sid (s)->tray->setToolTip (gtkqt_str (text)); }
void gtk_status_icon_set_tooltip_text (GtkStatusIcon *s, const gchar *text) { gtk_status_icon_set_tooltip (s, text); }
void gtk_status_icon_set_title (GtkStatusIcon *, const gchar *) {}
void gtk_status_icon_set_visible (GtkStatusIcon *s, gboolean visible) { sid (s)->visible = visible; status_icon_show (s); }
gboolean gtk_status_icon_get_visible (GtkStatusIcon *s) { return sid (s)->visible; }

void gtk_status_icon_set_blinking (GtkStatusIcon *s, gboolean blinking)
{
  StatusIconData *d = sid (s);
  if (blinking && !d->blink) {
    d->blink = new QTimer;
    QObject::connect (d->blink, &QTimer::timeout, d->blink, [s] { sid (s)->blink_off = !sid (s)->blink_off; status_icon_show (s); });
    d->blink->start (500);
  } else if (!blinking && d->blink) {
    delete d->blink;
    d->blink = nullptr;
    d->blink_off = false;
    status_icon_show (s);
  }
}
gboolean gtk_status_icon_get_blinking (GtkStatusIcon *s) { return sid (s)->blink != nullptr; }
gboolean gtk_status_icon_is_embedded (GtkStatusIcon *s) { return QSystemTrayIcon::isSystemTrayAvailable () && sid (s)->tray->isVisible (); }
gint gtk_status_icon_get_size (GtkStatusIcon *s)
{
  QRect g = sid (s)->tray->geometry ();
  return g.isValid () ? qMin (g.width (), g.height ()) : 22;
}
/* where the tray shows the icon, when the platform tells */
gboolean gtk_status_icon_get_geometry (GtkStatusIcon *s, GdkScreen **screen, GdkRectangle *area, GtkOrientation *orientation)
{
  QRect g = sid (s)->tray->geometry ();
  if (screen) *screen = gdk_screen_get_default ();
  if (area) { area->x = g.x (); area->y = g.y (); area->width = g.width (); area->height = g.height (); }
  if (orientation) *orientation = GTK_ORIENTATION_HORIZONTAL;
  return g.isValid ();
}
GdkScreen *gtk_status_icon_get_screen (GtkStatusIcon *) { return gdk_screen_get_default (); }
void gtk_status_icon_set_screen (GtkStatusIcon *, GdkScreen *) {}
/* the tray shows the tooltip text; a program's own tooltip window
 * (query-tooltip) has no hover to start from */
void gtk_status_icon_set_has_tooltip (GtkStatusIcon *s, gboolean has_tooltip) { g_object_set_data (G_OBJECT (s), "gtkqt-has-tooltip", GINT_TO_POINTER (has_tooltip ? 1 : 0)); }
gboolean gtk_status_icon_get_has_tooltip (GtkStatusIcon *s) { return g_object_get_data (G_OBJECT (s), "gtkqt-has-tooltip") != nullptr; }
void gtk_status_icon_set_tooltip_markup (GtkStatusIcon *s, const gchar *markup)
{
  sid (s)->tray->setToolTip (markup ? gtkqt_markup_to_html (markup) : QString ());
}
gchar *gtk_status_icon_get_tooltip_text (GtkStatusIcon *s)
{
  QString t = sid (s)->tray->toolTip ();
  return t.isEmpty () ? nullptr : g_strdup (t.toUtf8 ().constData ());
}
GdkPixbuf *gtk_status_icon_get_pixbuf (GtkStatusIcon *s) { return sid (s)->pixbuf; }

/* the menu pops up at the pointer, which is over the icon */
void gtk_status_icon_position_menu (GtkMenu *, gint *x, gint *y, gboolean *push_in, gpointer)
{
  QPoint p = QCursor::pos ();
  if (x) *x = p.x ();
  if (y) *y = p.y ();
  if (push_in) *push_in = TRUE;
}

} /* extern "C" */

/* ======================================================================
 * GtkAccelMap
 * ====================================================================== */
namespace {
struct AccelEntry { guint key = 0; guint mods = 0; guint def_key = 0; guint def_mods = 0; bool changed = false; bool locked = false; };
QMap<QByteArray, AccelEntry> &accel_map () { static QMap<QByteArray, AccelEntry> m; return m; }
QMultiHash<QByteArray, GtkWidget *> &accel_items () { static QMultiHash<QByteArray, GtkWidget *> h; return h; }

/* give the item the path's accelerator (it replaces the one it had) */
void accel_apply (GtkWidget *item, const AccelEntry &e)
{
  auto *group = (GtkAccelGroup *) g_object_get_data (G_OBJECT (item), "gtkqt-accel-group");
  guint old_key = GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (item), "gtkqt-accel-key"));
  guint old_mods = GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (item), "gtkqt-accel-mods"));
  if (old_key) gtk_widget_remove_accelerator (item, group, old_key, (GdkModifierType) old_mods);
  if (e.key) gtk_widget_add_accelerator (item, "activate", group, e.key, (GdkModifierType) e.mods, GTK_ACCEL_VISIBLE);
  g_object_set_data (G_OBJECT (item), "gtkqt-accel-key", GUINT_TO_POINTER (e.key));
  g_object_set_data (G_OBJECT (item), "gtkqt-accel-mods", GUINT_TO_POINTER (e.mods));
}

/* paths left out of gtk_accel_map_save and _foreach */
QList<GPatternSpec *> &accel_filters () { static QList<GPatternSpec *> l; return l; }
bool accel_filtered (const QByteArray &path)
{
  for (GPatternSpec *p : accel_filters ())
    if (g_pattern_spec_match_string (p, path.constData ())) return true;
  return false;
}
GtkAccelMap *accel_map_object (bool create);

void accel_changed (const QByteArray &path)
{
  const AccelEntry e = accel_map ().value (path);
  for (GtkWidget *w : accel_items ().values (path)) accel_apply (w, e);
  if (GtkAccelMap *m = accel_map_object (false))
    g_signal_emit_by_name (m, ("changed::" + path).constData (), path.constData (), e.key, (GdkModifierType) e.mods);
}
}

/* the GtkAccelMap object: "changed" (detailed by path) on every change */
struct _GtkAccelMap { GObject parent_instance; };
typedef struct { GObjectClass parent_class; } GtkAccelMapClass;
G_DEFINE_TYPE (GtkAccelMap, gtk_accel_map, G_TYPE_OBJECT)
static void gtk_accel_map_init (GtkAccelMap *) {}
static void gtk_accel_map_class_init (GtkAccelMapClass *k)
{
  g_signal_new ("changed", G_TYPE_FROM_CLASS (k), (GSignalFlags) (G_SIGNAL_DETAILED | G_SIGNAL_RUN_LAST), 0, nullptr, nullptr, nullptr,
                G_TYPE_NONE, 3, G_TYPE_STRING, G_TYPE_UINT, GDK_TYPE_MODIFIER_TYPE);
}
namespace {
GtkAccelMap *accel_map_object (bool create)
{
  static GtkAccelMap *m = nullptr;
  if (!m && create) m = (GtkAccelMap *) g_object_new (gtk_accel_map_get_type (), nullptr);
  return m;
}
}

void gtkqt_accel_path_attach (GtkWidget *item, const gchar *path, GtkAccelGroup *group)
{
  if (!item || !path) return;
  QByteArray p (path);
  if (group) g_object_set_data (G_OBJECT (item), "gtkqt-accel-group", group);
  if (!g_object_get_data (G_OBJECT (item), "gtkqt-accel-path")) {
    accel_items ().insert (p, item);
    auto *key = new QByteArray (p);
    g_object_set_data_full (G_OBJECT (item), "gtkqt-accel-path", key, [] (gpointer) {});
    g_object_weak_ref (G_OBJECT (item), [] (gpointer data, GObject *o) {
      auto *k = static_cast<QByteArray *> (data);
      accel_items ().remove (*k, (GtkWidget *) o);
      delete k;
    }, key);
  }
  if (accel_map ().contains (p)) accel_apply (item, accel_map ().value (p));
}

extern "C" {

void gtk_widget_set_accel_path (GtkWidget *widget, const gchar *path, GtkAccelGroup *group) { gtkqt_accel_path_attach (widget, path, group); }

void gtk_accel_map_add_entry (const gchar *path, guint key, GdkModifierType mods)
{
  QByteArray p (path);
  if (accel_map ().contains (p)) return;
  AccelEntry e;
  e.key = e.def_key = key;
  e.mods = e.def_mods = mods & GDK_MODIFIER_MASK;
  accel_map ().insert (p, e);
  accel_changed (p);
}

gboolean gtk_accel_map_lookup_entry (const gchar *path, GtkAccelKey *key)
{
  auto it = accel_map ().constFind (QByteArray (path));
  if (it == accel_map ().constEnd ()) return FALSE;
  if (key) { key->accel_key = it->key; key->accel_mods = (GdkModifierType) it->mods; key->accel_flags = GTK_ACCEL_VISIBLE; }
  return TRUE;
}

/* with replace, other paths using the key lose it (GTK asks the same) */
gboolean gtk_accel_map_change_entry (const gchar *path, guint key, GdkModifierType mods, gboolean replace)
{
  QByteArray p (path);
  AccelEntry &e = accel_map ()[p];
  if (e.locked || gtkqt_accel_path_group_locked (path)) return FALSE;
  mods = (GdkModifierType) (mods & GDK_MODIFIER_MASK);
  if (key) {
    for (auto it = accel_map ().begin (); it != accel_map ().end (); ++it)
      if (it.key () != p && it->key == key && it->mods == (guint) mods) {
        if (!replace || it->locked || gtkqt_accel_path_group_locked (it.key ().constData ())) return FALSE;
        it->key = 0;
        it->mods = 0;
        it->changed = true;
        accel_changed (it.key ());
      }
  }
  e.key = key;
  e.mods = mods;
  e.changed = key != e.def_key || (guint) mods != e.def_mods;
  accel_changed (p);
  return TRUE;
}

/* lines like  (gtk_accel_path "<Main>/File/Quit" "<Control>q"); ";" comments */
void gtk_accel_map_load (const gchar *file_name)
{
  gchar *text = nullptr;
  if (!file_name || !g_file_get_contents (file_name, &text, nullptr, nullptr)) return;
  static const QRegularExpression re (QStringLiteral ("^\\s*\\(gtk_accel_path\\s+\"((?:[^\"\\\\]|\\\\.)*)\"\\s+\"((?:[^\"\\\\]|\\\\.)*)\"\\s*\\)"));
  for (const QString &line : QString::fromUtf8 (text).split ('\n')) {
    QRegularExpressionMatch m = re.match (line);
    if (!m.hasMatch ()) continue;
    QByteArray path = m.captured (1).replace (QStringLiteral ("\\\""), QStringLiteral ("\"")).toUtf8 ();
    guint key = 0;
    GdkModifierType mods = (GdkModifierType) 0;
    gtk_accelerator_parse (m.captured (2).toUtf8 ().constData (), &key, &mods);
    if (!accel_map ().contains (path)) {
      AccelEntry e;
      accel_map ().insert (path, e);
    }
    gtk_accel_map_change_entry (path.constData (), key, mods, TRUE);
  }
  g_free (text);
}

void gtk_accel_map_save (const gchar *file_name)
{
  if (!file_name) return;
  QByteArray out = "; " + QByteArray (g_get_prgname () ? g_get_prgname () : "") + " GtkAccelMap rc-file         -*- scheme -*-\n"
                   "; this file is an automated accelerator map dump\n;\n";
  for (auto it = accel_map ().constBegin (); it != accel_map ().constEnd (); ++it) {
    if (accel_filtered (it.key ())) continue;
    gchar *name = gtk_accelerator_name (it->key, (GdkModifierType) it->mods);
    QByteArray path = it.key ();
    path.replace ("\"", "\\\"");
    out += QByteArray (it->changed ? "" : "; ") + "(gtk_accel_path \"" + path + "\" \"" + QByteArray (name ? name : "") + "\")\n";
    g_free (name);
  }
  g_file_set_contents (file_name, out.constData (), out.size (), nullptr);
}

void gtk_accel_map_foreach (gpointer data, GtkAccelMapForeach func)
{
  const auto copy = accel_map ();
  for (auto it = copy.constBegin (); it != copy.constEnd (); ++it)
    if (!accel_filtered (it.key ())) func (data, it.key ().constData (), it->key, (GdkModifierType) it->mods, it->changed);
}
void gtk_accel_map_foreach_unfiltered (gpointer data, GtkAccelMapForeach func)
{
  const auto copy = accel_map ();
  for (auto it = copy.constBegin (); it != copy.constEnd (); ++it)
    func (data, it.key ().constData (), it->key, (GdkModifierType) it->mods, it->changed);
}

void gtk_accel_map_add_filter (const gchar *pattern)
{
  for (GPatternSpec *p : accel_filters ()) {
    GPatternSpec *q = g_pattern_spec_new (pattern);
    bool same = g_pattern_spec_equal (p, q);
    g_pattern_spec_free (q);
    if (same) return;
  }
  accel_filters ().append (g_pattern_spec_new (pattern));
}
GtkAccelMap *gtk_accel_map_get (void) { return accel_map_object (true); }
void gtk_accel_map_lock_path (const gchar *path) { accel_map ()[QByteArray (path)].locked = true; }
void gtk_accel_map_unlock_path (const gchar *path) { accel_map ()[QByteArray (path)].locked = false; }

} /* extern "C" */


/* ======================================================================
 * Odds and ends of the GTK 2 API
 * ====================================================================== */
extern "C" {

gint gdk_screen_get_width_mm (GdkScreen *)
{
  gtkqt_ensure_app ();
  QScreen *s = QGuiApplication::primaryScreen ();
  return s ? qRound (s->physicalSize ().width ()) : 0;
}
gint gdk_screen_get_height_mm (GdkScreen *)
{
  gtkqt_ensure_app ();
  QScreen *s = QGuiApplication::primaryScreen ();
  return s ? qRound (s->physicalSize ().height ()) : 0;
}

/* GDK calls back into GTK from the one GUI thread only; nothing to lock */
void gdk_threads_set_lock_functions (GCallback, GCallback) {}
void gdk_window_set_type_hint (GdkWindow *, GdkWindowTypeHint) {}
void gtk_combo_set_case_sensitive (GtkCombo *, gboolean) {}
void gtk_container_set_reallocate_redraws (GtkContainer *, gboolean) {}
void gtk_drag_set_icon_default (GdkDragContext *) {}

GtkWidget *gtk_get_event_widget (GdkEvent *event)
{
  GdkWindow *w = event ? event->any.window : nullptr;
  return w && GDK_IS_DRAWABLE (w) ? w->widget : nullptr;
}

void gtk_image_set_from_pixmap (GtkImage *image, GdkPixmap *pixmap, GdkBitmap *mask)
{
  if (auto *l = gtkqt_q<QLabel> (GTK_WIDGET (image))) l->setPixmap (pixmap ? gtkqt_qpixmap (pixmap, mask) : QPixmap ());
}
GtkWidget *gtk_image_new_from_pixmap (GdkPixmap *pixmap, GdkBitmap *mask)
{
  GtkWidget *w = gtk_image_new ();
  gtk_image_set_from_pixmap (GTK_IMAGE (w), pixmap, mask);
  return w;
}

void gtk_menu_insert (GtkMenu *menu, GtkWidget *child, gint position) { gtk_menu_shell_insert (GTK_MENU_SHELL (menu), child, position); }

GtkWidget *gtk_radio_menu_item_new_with_mnemonic_from_widget (GtkRadioMenuItem *group, const gchar *label)
{
  return gtk_radio_menu_item_new_with_mnemonic (group ? gtk_radio_menu_item_get_group (group) : nullptr, label);
}
GtkWidget *gtk_radio_menu_item_new_with_label_from_widget (GtkRadioMenuItem *group, const gchar *label)
{
  return gtk_radio_menu_item_new_with_label (group ? gtk_radio_menu_item_get_group (group) : nullptr, label);
}
GtkWidget *gtk_radio_menu_item_new_from_widget (GtkRadioMenuItem *group) { return gtk_radio_menu_item_new_with_label_from_widget (group, ""); }

/* a stock id the icon theme can show has an icon set */
GtkIconSet *gtk_style_lookup_icon_set (GtkStyle *, const gchar *stock_id)
{
  /* only registered stock ids: GTK's own and those programs add */
  if (!stock_id || (!g_str_has_prefix (stock_id, "gtk-") && !gtkqt_user_icons.contains (QString::fromUtf8 (stock_id)))) return nullptr;
  GtkIconSet *set = gtk_icon_factory_lookup_default (stock_id);
  return set && !icon_set_icon (set).isNull () ? set : nullptr;
}

void gtk_tool_item_set_homogeneous (GtkToolItem *, gboolean) {}
void gtk_tool_item_set_tooltip (GtkToolItem *item, GtkTooltips *, const gchar *tip_text, const gchar *)
{
  gtk_tool_item_set_tooltip_text (item, tip_text);
}
void gtk_toolbar_set_orientation (GtkToolbar *toolbar, GtkOrientation orientation)
{
  auto *tb = gtkqt_q<QToolBar> (GTK_WIDGET (toolbar));
  if (!tb) return;
  tb->setOrientation (orientation == GTK_ORIENTATION_VERTICAL ? Qt::Vertical : Qt::Horizontal);
  GList *items = gtk_container_get_children (GTK_CONTAINER (toolbar));
  for (GList *l = items; l; l = l->next) gtkqt_sync_visible ((GtkWidget *) l->data);   /* visible-horizontal/vertical */
  g_list_free (items);
}

/* the key goes to the focus widget, then its parents, as GTK delivers it */
gboolean gtk_window_propagate_key_event (GtkWindow *window, GdkEventKey *event)
{
  GtkWidget *w = gtk_window_get_focus (window);
  const char *sig = event->type == GDK_KEY_RELEASE ? "key-release-event" : "key-press-event";
  for (; w && w != GTK_WIDGET (window); w = w->parent) {
    gboolean handled = FALSE;
    g_signal_emit_by_name (w, sig, event, &handled);
    if (!handled && event->type == GDK_KEY_PRESS) handled = gtkqt_bindings_activate (w, event->keyval, event->state);
    if (handled) return TRUE;
  }
  return FALSE;
}

void gtk_window_set_gravity (GtkWindow *, GdkGravity) {}
void gtk_window_set_opacity (GtkWindow *window, gdouble opacity) { if (QWidget *w = gtkqt_qw (GTK_WIDGET (window))) w->setWindowOpacity (opacity); }
gdouble gtk_window_get_opacity (GtkWindow *window) { QWidget *w = gtkqt_qw (GTK_WIDGET (window)); return w ? w->windowOpacity () : 1.0; }
void gtk_window_set_skip_taskbar_hint (GtkWindow *, gboolean) {}
void gtk_window_set_skip_pager_hint (GtkWindow *, gboolean) {}

} /* extern "C" */

/* ======================================================================
 * GdkRegion on QRegion
 * ====================================================================== */
struct _GdkRegion { QRegion r; };

static QRect qrect (const GdkRectangle *r) { return r ? QRect (r->x, r->y, r->width, r->height) : QRect (); }
/* GTK 2: gdk_window_shape_combine_region with a GdkRegion */
extern "C" void gtkqt_window_shape_combine_gdkregion (GdkWindow *window, const GdkRegion *region, gint ox, gint oy)
{
  QWidget *qw = window ? (window->qw ? window->qw : (window->widget ? gtkqt_qw (window->widget) : nullptr)) : nullptr;
  if (!qw) return;
  if (!region) qw->clearMask ();
  else qw->setMask (region->r.translated (ox, oy));
}
static GdkRectangle grect (const QRect &r) { return { r.x (), r.y (), r.width (), r.height () }; }

extern "C" {

GdkRegion *gdk_region_new (void) { return new GdkRegion; }
/* GTK 2 expose events carry the exposed area as a region too */
GdkRegion *gtkqt_region_new (const QRegion &r) { auto *g = new GdkRegion; g->r = r; return g; }
GdkRegion *gdk_region_copy (const GdkRegion *region) { return new GdkRegion { region ? region->r : QRegion () }; }
GdkRegion *gdk_region_rectangle (const GdkRectangle *rectangle)
{
  return new GdkRegion { rectangle && rectangle->width > 0 && rectangle->height > 0 ? QRegion (qrect (rectangle)) : QRegion () };
}
GdkRegion *gdk_region_polygon (const GdkPoint *points, gint n, GdkFillRule rule)
{
  QPolygon poly;
  for (int i = 0; i < n; i++) poly << QPoint (points[i].x, points[i].y);
  return new GdkRegion { QRegion (poly, rule == GDK_WINDING_RULE ? Qt::WindingFill : Qt::OddEvenFill) };
}
void gdk_region_destroy (GdkRegion *region) { delete region; }
void gdk_region_get_clipbox (const GdkRegion *region, GdkRectangle *rect) { if (rect) *rect = grect (region->r.boundingRect ()); }
void gdk_region_get_rectangles (const GdkRegion *region, GdkRectangle **rects, gint *n)
{
  int count = region->r.rectCount (), i = 0;
  if (n) *n = count;
  if (!rects) return;
  *rects = g_new (GdkRectangle, qMax (count, 1));
  for (const QRect &r : region->r) (*rects)[i++] = grect (r);
}
gboolean gdk_region_empty (const GdkRegion *region) { return region->r.isEmpty (); }
gboolean gdk_region_equal (const GdkRegion *a, const GdkRegion *b) { return a->r == b->r; }
gboolean gdk_region_rect_equal (const GdkRegion *region, const GdkRectangle *rect) { return region->r == QRegion (qrect (rect)); }
gboolean gdk_region_point_in (const GdkRegion *region, int x, int y) { return region->r.contains (QPoint (x, y)); }
GdkOverlapType gdk_region_rect_in (const GdkRegion *region, const GdkRectangle *rect)
{
  QRegion in = region->r.intersected (qrect (rect));
  if (in.isEmpty ()) return GDK_OVERLAP_RECTANGLE_OUT;
  return in == QRegion (qrect (rect)) ? GDK_OVERLAP_RECTANGLE_IN : GDK_OVERLAP_RECTANGLE_PART;
}
void gdk_region_offset (GdkRegion *region, gint dx, gint dy) { region->r.translate (dx, dy); }
/* positive values shrink, negative ones grow, every rectangle (as X does) */
void gdk_region_shrink (GdkRegion *region, gint dx, gint dy)
{
  QRegion out;
  for (const QRect &r : region->r) {
    QRect s = r.adjusted (dx, dy, -dx, -dy);
    if (s.width () > 0 && s.height () > 0) out += s;
  }
  region->r = out;
}
void gdk_region_union_with_rect (GdkRegion *region, const GdkRectangle *rect)
{
  if (rect && rect->width > 0 && rect->height > 0) region->r += qrect (rect);
}
void gdk_region_intersect (GdkRegion *a, const GdkRegion *b) { a->r &= b->r; }
void gdk_region_union (GdkRegion *a, const GdkRegion *b) { a->r += b->r; }
void gdk_region_subtract (GdkRegion *a, const GdkRegion *b) { a->r -= b->r; }
void gdk_region_xor (GdkRegion *a, const GdkRegion *b) { a->r ^= b->r; }

void gdk_region_spans_intersect_foreach (GdkRegion *region, const GdkSpan *spans, int n, gboolean, GdkSpanFunc fn, gpointer data)
{
  for (int i = 0; i < n; i++)
    for (const QRect &r : region->r) {
      if (spans[i].y < r.top () || spans[i].y > r.bottom ()) continue;
      int x0 = qMax (spans[i].x, r.left ()), x1 = qMin (spans[i].x + spans[i].width, r.right () + 1);
      if (x1 > x0) {
        GdkSpan out = { x0, spans[i].y, x1 - x0 };
        fn (&out, data);
      }
    }
}

void gdk_gc_set_clip_region (GdkGC *gc, const GdkRegion *region)
{
  if (!gc) return;
  gc->clip_rects.clear ();
  gc->has_clip = region != nullptr;
  if (!region) return;
  for (const QRect &r : region->r) gc->clip_rects << r;
  if (gc->clip_rects.isEmpty ()) gc->clip_rects << QRect (0, 0, 0, 0);   /* nothing gets drawn */
  gc->clip = grect (region->r.boundingRect ());
}

void gdk_cairo_region (cairo_t *cr, const GdkRegion *region)
{
  for (const QRect &r : region->r) cairo_rectangle (cr, r.x (), r.y (), r.width (), r.height ());
}

/* GTK 2 invalidates a GdkRegion, GTK 3 a cairo region */
void gtkqt_window_invalidate_gdkregion (GdkWindow *window, const GdkRegion *region, gboolean children)
{
  if (!window || !region) return;
  for (const QRect &r : region->r) {
    GdkRectangle g = grect (r);
    gdk_window_invalidate_rect (window, &g, children);
  }
}
void gdk_window_invalidate_region (GdkWindow *window, const cairo_region_t *region, gboolean children)
{
  if (!window || !region) return;
  for (int i = 0, n = cairo_region_num_rectangles (region); i < n; i++) {
    cairo_rectangle_int_t c;
    cairo_region_get_rectangle (region, i, &c);
    GdkRectangle g = { c.x, c.y, c.width, c.height };
    gdk_window_invalidate_rect (window, &g, children);
  }
}

/* what is waiting to be drawn is not kept: Qt merges it into its paint events */
GdkRegion *gdk_window_get_update_area (GdkWindow *) { return nullptr; }
/* drawing goes to a backing store already, as GTK's double buffering does */
void gdk_window_begin_paint_region (GdkWindow *, const GdkRegion *) {}
void gdk_window_begin_paint_rect (GdkWindow *, const GdkRectangle *) {}
void gdk_window_end_paint (GdkWindow *) {}
void gdk_window_freeze_updates (GdkWindow *window) { if (QWidget *qw = drawable_qwidget (window)) qw->setUpdatesEnabled (false); }
void gdk_window_thaw_updates (GdkWindow *window) { if (QWidget *qw = drawable_qwidget (window)) qw->setUpdatesEnabled (true); }

} /* extern "C" */


/* ======================================================================
 * Odds and ends of GTK 3 the desktop provides
 * ====================================================================== */
guint32 gtkqt_last_event_time = 0;

extern "C" {

guint32 gtk_get_current_event_time (void) { return gtkqt_last_event_time; }

gboolean gtk_show_uri_on_window (GtkWindow *, const char *uri, guint32, GError **error)
{
  if (uri && QDesktopServices::openUrl (QUrl::fromUserInput (QString::fromUtf8 (uri)))) return TRUE;
  g_set_error (error, G_IO_ERROR, G_IO_ERROR_FAILED, "Cannot open %s", uri ? uri : "");
  return FALSE;
}

gboolean gtk_show_uri (GdkScreen *, const gchar *uri, guint32 timestamp, GError **error)
{
  return gtk_show_uri_on_window (nullptr, uri, timestamp, error);
}

/* ---------- GDK 2 display and screen calls (one display, one screen) ---------- */
GdkDevice *gdk_display_get_core_pointer (GdkDisplay *) { return gtkqt_core_pointer (); }
GList *gdk_display_list_devices (GdkDisplay *) { return gdk_devices_list (); }

void gdk_display_get_pointer (GdkDisplay *, GdkScreen **screen, gint *x, gint *y, GdkModifierType *mask)
{
  gtkqt_ensure_app ();
  QPoint p = QCursor::pos ();
  if (screen) *screen = gdk_screen_get_default ();
  if (x) *x = p.x ();
  if (y) *y = p.y ();
  if (mask) *mask = (GdkModifierType) gtkqt_qt_mods_to_gdk (QGuiApplication::queryKeyboardModifiers (), QGuiApplication::mouseButtons ());
}

GdkWindow *gdk_display_get_window_at_pointer (GdkDisplay *, gint *win_x, gint *win_y)
{
  return gdk_device_get_window_at_position (gtkqt_core_pointer (), win_x, win_y);
}

void gdk_display_pointer_ungrab (GdkDisplay *, guint32 time_) { gdk_pointer_ungrab (time_); }
void gdk_display_keyboard_ungrab (GdkDisplay *, guint32 time_) { gdk_keyboard_ungrab (time_); }
void gdk_display_warp_pointer (GdkDisplay *, GdkScreen *, gint x, gint y) { QCursor::setPos (x, y); }

/* Qt draws in true colour (with alpha where the window has it): the
 * system colormap stands for both */
GdkColormap *gdk_screen_get_rgb_colormap (GdkScreen *) { return gdk_colormap_get_system (); }
GdkColormap *gdk_screen_get_rgba_colormap (GdkScreen *) { return gdk_colormap_get_system (); }

/* the XSETTINGS GTK 2 reads: the GtkSettings property of that name */
gboolean gdk_screen_get_setting (GdkScreen *screen, const gchar *name, GValue *value)
{
  g_return_val_if_fail (name && value, FALSE);
  GObject *settings = G_OBJECT (gtk_settings_get_for_screen (screen));
  GParamSpec *ps = g_object_class_find_property (G_OBJECT_GET_CLASS (settings), name);
  if (!ps) return FALSE;
  GValue tmp = G_VALUE_INIT;
  g_value_init (&tmp, ps->value_type);
  g_object_get_property (settings, name, &tmp);
  gboolean ok = G_VALUE_TYPE (value) == ps->value_type ? (g_value_copy (&tmp, value), TRUE) : g_value_transform (&tmp, value);
  g_value_unset (&tmp);
  return ok;
}

void gdk_window_get_root_coords (GdkWindow *window, gint x, gint y, gint *root_x, gint *root_y)
{
  gint ox = 0, oy = 0;
  gdk_window_get_origin (window, &ox, &oy);
  if (root_x) *root_x = ox + x;
  if (root_y) *root_y = oy + y;
}

/* an offscreen window's pixels as a pixmap (borrowed, as in GTK) */
GdkPixmap *gdk_offscreen_window_get_pixmap (GdkWindow *window)
{
  cairo_surface_t *s = gdk_offscreen_window_get_surface (window);
  if (!s) return nullptr;
  auto *p = (GdkPixmap *) g_object_get_data (G_OBJECT (window), "gtkqt-offscreen-pixmap");
  if (!p || p->surface != s) {
    p = gtkqt_drawable_new (GTKQT_DRAWABLE_PIXMAP, nullptr);
    p->width = cairo_image_surface_get_width (s);
    p->height = cairo_image_surface_get_height (s);
    p->depth = 32;
    p->surface = cairo_surface_reference (s);
    g_object_set_data_full (G_OBJECT (window), "gtkqt-offscreen-pixmap", p, g_object_unref);
  }
  return p;
}

/* the area the characters in index_ranges (start/end byte pairs) cover */
GdkRegion *gdk_pango_layout_get_clip_region (PangoLayout *layout, gint x_origin, gint y_origin, const gint *index_ranges, gint n_ranges)
{
  GdkRegion *region = gdk_region_new ();
  g_return_val_if_fail (PANGO_IS_LAYOUT (layout) && index_ranges, region);
  PangoLayoutIter *iter = pango_layout_get_iter (layout);
  do {
    PangoLayoutLine *line = pango_layout_iter_get_line_readonly (iter);
    PangoRectangle logical;
    pango_layout_iter_get_line_extents (iter, nullptr, &logical);
    for (int k = 0; k < n_ranges; k++) {
      gint *ranges = nullptr, n = 0;
      pango_layout_line_get_x_ranges (line, index_ranges[k * 2], index_ranges[k * 2 + 1], &ranges, &n);
      for (int j = 0; j < n; j++) {
        GdkRectangle r;
        r.x = x_origin + PANGO_PIXELS (ranges[j * 2]);
        r.y = y_origin + PANGO_PIXELS (logical.y);
        r.width = PANGO_PIXELS (ranges[j * 2 + 1] - ranges[j * 2]);
        r.height = PANGO_PIXELS (logical.height);
        gdk_region_union_with_rect (region, &r);
      }
      g_free (ranges);
    }
  } while (pango_layout_iter_next_line (iter));
  pango_layout_iter_free (iter);
  return region;
}

/* X geometry strings ("=WxH+X-Y", as -geometry takes them): GTK sets the
 * default size and moves the window; negative offsets count from the
 * screen's right / bottom edge */
gboolean gtk_window_parse_geometry (GtkWindow *window, const gchar *geometry)
{
  g_return_val_if_fail (GTK_IS_WINDOW (window) && geometry, FALSE);
  const char *s = geometry;
  if (*s == '=') s++;
  bool have_size = false, have_pos = false;
  long w = 0, h = 0, x = 0, y = 0;
  bool xneg = false, yneg = false;
  char *end;
  if (g_ascii_isdigit (*s)) {
    w = strtol (s, &end, 10);
    if (*end != 'x' && *end != 'X') return FALSE;
    s = end + 1;
    if (!g_ascii_isdigit (*s)) return FALSE;
    h = strtol (s, &end, 10);
    s = end;
    have_size = true;
  }
  if (*s == '+' || *s == '-') {
    xneg = *s == '-';
    x = strtol (s + 1, &end, 10);
    if (end == s + 1 || (*end != '+' && *end != '-')) return FALSE;
    s = end;
    yneg = *s == '-';
    y = strtol (s + 1, &end, 10);
    if (end == s + 1) return FALSE;
    s = end;
    have_pos = true;
  }
  if (*s || (!have_size && !have_pos)) return FALSE;
  if (have_size) gtk_window_set_default_size (window, (gint) w, (gint) h);
  if (have_pos) {
    gint dw = 0, dh = 0;
    gtk_window_get_default_size (window, &dw, &dh);
    if (have_size) { dw = (gint) w; dh = (gint) h; }
    QRect screen = QGuiApplication::primaryScreen () ? QGuiApplication::primaryScreen ()->geometry () : QRect ();
    gint px = xneg ? screen.right () + 1 - (gint) x - qMax (dw, 0) : (gint) x;
    gint py = yneg ? screen.bottom () + 1 - (gint) y - qMax (dh, 0) : (gint) y;
    gtk_window_move (window, px, py);
  }
  return TRUE;
}

/* hidden, back at its default size, and shown again */
void gtk_window_reshow_with_initial_size (GtkWindow *window)
{
  g_return_if_fail (GTK_IS_WINDOW (window));
  GtkWidget *w = GTK_WIDGET (window);
  gtk_widget_hide (w);
  gint dw = -1, dh = -1;
  gtk_window_get_default_size (window, &dw, &dh);
  if (QWidget *qw = gtkqt_qw (w)) {
    QSize hint = qw->sizeHint ();
    qw->resize (dw > 0 ? dw : hint.width (), dh > 0 ? dh : hint.height ());
  }
  gtk_widget_show (w);
}

/* GTK asks the window manager for attention */
void gtk_window_set_urgency_hint (GtkWindow *window, gboolean setting)
{
  g_object_set_data (G_OBJECT (window), "gtkqt-urgent", GINT_TO_POINTER (setting));
  if (QWidget *qw = setting ? gtkqt_qw (GTK_WIDGET (window)) : nullptr) QApplication::alert (qw);
}
gboolean gtk_window_get_urgency_hint (GtkWindow *window) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (window), "gtkqt-urgent")); }

/* the widget's colours from its Qt palette */
static QColor context_color (GtkStyleContext *context, GtkStateFlags state, bool background)
{
  QWidget *qw = context ? gtkqt_qw (gtkqt_ctx_widget (context)) : nullptr;
  QPalette pal = qw ? qw->palette () : QApplication::palette ();
  QPalette::ColorGroup g = (state & GTK_STATE_FLAG_INSENSITIVE) ? QPalette::Disabled
                           : (state & GTK_STATE_FLAG_BACKDROP) ? QPalette::Inactive : QPalette::Active;
  if (state & GTK_STATE_FLAG_SELECTED) return pal.color (g, background ? QPalette::Highlight : QPalette::HighlightedText);
  if (qw && (qobject_cast<QAbstractScrollArea *> (qw) || qobject_cast<QLineEdit *> (qw)))
    return pal.color (g, background ? QPalette::Base : QPalette::Text);
  return pal.color (g, background ? QPalette::Window : QPalette::WindowText);
}
void gtk_style_context_get_color (GtkStyleContext *context, GtkStateFlags state, GdkRGBA *color)
{
  if (!color) return;
  QColor c = context_color (context, state, false);
  *color = GdkRGBA { c.redF (), c.greenF (), c.blueF (), c.alphaF () };
}
void gtk_style_context_get_background_color (GtkStyleContext *context, GtkStateFlags state, GdkRGBA *color)
{
  if (!color) return;
  QColor c = context_color (context, state, true);
  *color = GdkRGBA { c.redF (), c.greenF (), c.blueF (), c.alphaF () };
}

GtkClipboard *gtk_clipboard_get_for_display (GdkDisplay *, GdkAtom selection) { return gtk_clipboard_get (selection); }

/* ---------- GtkStateFlags of a widget: from Qt's state, plus what the
 * program set ---------- */
GtkStateFlags gtk_widget_get_state_flags (GtkWidget *w)
{
  guint f = GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (w), "gtkqt-state-flags"));
  QWidget *qw = gtkqt_qw (w);
  if (qw) {
    if (!qw->isEnabled ()) f |= GTK_STATE_FLAG_INSENSITIVE;
    if (qw->underMouse ()) f |= GTK_STATE_FLAG_PRELIGHT;
    if (qw->hasFocus ()) {
      f |= GTK_STATE_FLAG_FOCUSED;
      if (qw->window ()->testAttribute (Qt::WA_KeyboardFocusChange)) f |= GTK_STATE_FLAG_FOCUS_VISIBLE;
    }
    /* as GTK: a window that had the focus and lost it; one never focused
       (no window manager gave it) is not in backdrop */
    if (!qw->isActiveWindow () && qw->window ()->property ("_gtkqt_was_active").toBool ()) f |= GTK_STATE_FLAG_BACKDROP;
    if (auto *b = qobject_cast<QAbstractButton *> (qw)) {
      if (b->isDown ()) f |= GTK_STATE_FLAG_ACTIVE;
      if (b->isCheckable () && b->isChecked ()) f |= GTK_STATE_FLAG_CHECKED;
    }
    f |= qw->layoutDirection () == Qt::RightToLeft ? GTK_STATE_FLAG_DIR_RTL : GTK_STATE_FLAG_DIR_LTR;
  }
  return (GtkStateFlags) f;
}
void gtk_widget_set_state_flags (GtkWidget *w, GtkStateFlags flags, gboolean clear)
{
  guint old = gtk_widget_get_state_flags (w);
  guint own = clear ? 0 : GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (w), "gtkqt-state-flags"));
  own |= flags;
  g_object_set_data (G_OBJECT (w), "gtkqt-state-flags", GUINT_TO_POINTER (own));
  if (flags & GTK_STATE_FLAG_INSENSITIVE) gtk_widget_set_sensitive (w, FALSE);
  if (gtk_widget_get_state_flags (w) != old) g_signal_emit_by_name (w, "state-flags-changed", old);
}
void gtk_widget_unset_state_flags (GtkWidget *w, GtkStateFlags flags)
{
  guint old = gtk_widget_get_state_flags (w);
  guint own = GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (w), "gtkqt-state-flags")) & ~(guint) flags;
  g_object_set_data (G_OBJECT (w), "gtkqt-state-flags", GUINT_TO_POINTER (own));
  if (flags & GTK_STATE_FLAG_INSENSITIVE) gtk_widget_set_sensitive (w, TRUE);
  if (gtk_widget_get_state_flags (w) != old) g_signal_emit_by_name (w, "state-flags-changed", old);
}

/* ---------- GtkStyleContext (its state is on the widget): saved states, properties ---------- */
struct CtxFrame { QStringList classes; int state; };
static QList<CtxFrame> *ctx_stack (GtkStyleContext *c, bool make)
{
  auto *l = static_cast<QList<CtxFrame> *> (g_object_get_data (G_OBJECT (gtkqt_ctx_widget (c)), "gtkqt-style-stack"));
  if (!l && make) {
    l = new QList<CtxFrame>;
    g_object_set_data_full (G_OBJECT (gtkqt_ctx_widget (c)), "gtkqt-style-stack", l, [] (gpointer p) { delete static_cast<QList<CtxFrame> *> (p); });
  }
  return l;
}
bool gtkqt_style_context_saved (GtkStyleContext *c)
{
  QList<CtxFrame> *l = ctx_stack (c, false);
  return l && !l->isEmpty ();
}
void gtk_style_context_save (GtkStyleContext *c)
{
  GtkWidget *w = gtkqt_ctx_widget (c);
  ctx_stack (c, true)->append ({ w->priv->css_classes, (int) gtk_style_context_get_state (c) });
}
void gtk_style_context_restore (GtkStyleContext *c)
{
  QList<CtxFrame> *l = ctx_stack (c, false);
  if (!l || l->isEmpty ()) { g_warning ("gtk_style_context_restore: no saved state"); return; }
  CtxFrame f = l->takeLast ();
  (gtkqt_ctx_widget (c))->priv->css_classes = f.classes;
  if (l->isEmpty ()) g_object_set_data (G_OBJECT (gtkqt_ctx_widget (c)), "gtkqt-style-state", nullptr);
  else g_object_set_data (G_OBJECT (gtkqt_ctx_widget (c)), "gtkqt-style-state", GINT_TO_POINTER (f.state | 0x40000000));
}
void gtk_style_context_set_state (GtkStyleContext *c, GtkStateFlags flags)
{
  g_object_set_data (G_OBJECT (gtkqt_ctx_widget (c)), "gtkqt-style-state", GINT_TO_POINTER ((int) flags | 0x40000000));
}
GtkStateFlags gtk_style_context_get_state (GtkStyleContext *c)
{
  int v = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (gtkqt_ctx_widget (c)), "gtkqt-style-state"));
  if (v & 0x40000000) return (GtkStateFlags) (v & ~0x40000000);
  return gtk_widget_get_state_flags (gtkqt_ctx_widget (c));
}
void gtk_style_context_invalidate (GtkStyleContext *c)
{
  if (gtkqt_style_context_saved (c)) return;
  gtkqt_rc_style_widget (gtkqt_ctx_widget (c), true);
}
GtkWidget *gtk_style_context_get_widget (GtkStyleContext *c) { return gtkqt_ctx_widget (c); }
void gtk_style_context_set_scale (GtkStyleContext *, gint) {}
gint gtk_style_context_get_scale (GtkStyleContext *c)
{
  QWidget *qw = gtkqt_qw (gtkqt_ctx_widget (c));
  return qw ? qMax (1, qCeil (qw->devicePixelRatioF ())) : 1;
}

static QFont ctx_font (GtkStyleContext *c)
{
  QWidget *qw = c ? gtkqt_qw (gtkqt_ctx_widget (c)) : nullptr;
  return qw ? qw->font () : QApplication::font ();
}
const PangoFontDescription *gtk_style_context_get_font (GtkStyleContext *c, GtkStateFlags)
{
  /* kept with the context, as GTK does */
  PangoFontDescription *d = gtkqt_pango_from_font (ctx_font (c));
  g_object_set_data_full (G_OBJECT (gtkqt_ctx_widget (c)), "gtkqt-style-font", d, (GDestroyNotify) pango_font_description_free);
  return d;
}
static void border_of (GtkStyleContext *c, const char *what, GtkBorder *b)
{
  *b = GtkBorder {};
  QWidget *qw = c ? gtkqt_qw (gtkqt_ctx_widget (c)) : nullptr;
  if (!qw) return;
  if (!strcmp (what, "border-width")) {
    if (auto *f = qobject_cast<QFrame *> (qw)) { gint16 v = (gint16) f->frameWidth (); *b = GtkBorder { v, v, v, v }; }
  } else if (!strcmp (what, "padding")) {
    QMargins m = qw->contentsMargins ();
    *b = GtkBorder { (gint16) m.left (), (gint16) m.right (), (gint16) m.top (), (gint16) m.bottom () };
  }
}
void gtk_style_context_get_border (GtkStyleContext *c, GtkStateFlags, GtkBorder *b) { border_of (c, "border-width", b); }
void gtk_style_context_get_padding (GtkStyleContext *c, GtkStateFlags, GtkBorder *b) { border_of (c, "padding", b); }
void gtk_style_context_get_margin (GtkStyleContext *c, GtkStateFlags, GtkBorder *b) { border_of (c, "margin", b); }
void gtk_style_context_get_border_color (GtkStyleContext *c, GtkStateFlags state, GdkRGBA *color)
{
  QWidget *qw = c ? gtkqt_qw (gtkqt_ctx_widget (c)) : nullptr;
  QColor q = (qw ? qw->palette () : QApplication::palette ()).color ((state & GTK_STATE_FLAG_INSENSITIVE) ? QPalette::Disabled : QPalette::Active, QPalette::Mid);
  if (color) *color = GdkRGBA { q.redF (), q.greenF (), q.blueF (), q.alphaF () };
}
/* one CSS property's value: the types GTK gives them */
void gtk_style_context_get_property (GtkStyleContext *c, const gchar *property, GtkStateFlags state, GValue *value)
{
  QByteArray p (property ? property : "");
  if (p == "font") {
    g_value_init (value, PANGO_TYPE_FONT_DESCRIPTION);
    g_value_take_boxed (value, gtkqt_pango_from_font (ctx_font (c)));
  } else if (p == "color" || p == "background-color" || p == "border-color" || p.endsWith ("-color")) {
    GdkRGBA rgba;
    if (p == "color") gtk_style_context_get_color (c, state, &rgba);
    else if (p == "background-color") gtk_style_context_get_background_color (c, state, &rgba);
    else gtk_style_context_get_border_color (c, state, &rgba);
    g_value_init (value, GDK_TYPE_RGBA);
    g_value_set_boxed (value, &rgba);
  } else if (p == "border-width" || p == "padding" || p == "margin") {
    GtkBorder b;
    border_of (c, p.constData (), &b);
    g_value_init (value, GTK_TYPE_BORDER);
    g_value_set_boxed (value, &b);
  } else if (p == "border-radius" || p == "outline-width" || p == "outline-offset") {
    g_value_init (value, G_TYPE_INT);
    g_value_set_int (value, 0);
  } else if (p == "opacity") {
    g_value_init (value, G_TYPE_DOUBLE);
    g_value_set_double (value, 1.0);
  } else {
    g_warning ("gtk_style_context_get: no style property named '%s'", property);
  }
}
void gtk_style_context_get_valist (GtkStyleContext *c, GtkStateFlags state, va_list args)
{
  for (const char *name = va_arg (args, const char *); name; name = va_arg (args, const char *)) {
    GValue v = G_VALUE_INIT;
    gtk_style_context_get_property (c, name, state, &v);
    if (!G_IS_VALUE (&v)) break;
    gchar *error = nullptr;
    G_VALUE_LCOPY (&v, args, 0, &error);
    g_value_unset (&v);
    if (error) { g_warning ("%s", error); g_free (error); break; }
  }
}
void gtk_style_context_get (GtkStyleContext *c, GtkStateFlags state, ...)
{
  va_list args;
  va_start (args, state);
  gtk_style_context_get_valist (c, state, args);
  va_end (args);
}

/* ---------- gtk_render_*: Qt's colours for the context ---------- */
static void ctx_source (GtkStyleContext *c, cairo_t *cr, bool background)
{
  GdkRGBA rgba;
  GtkStateFlags st = gtk_style_context_get_state (c);
  if (background) gtk_style_context_get_background_color (c, st, &rgba); else gtk_style_context_get_color (c, st, &rgba);
  gdk_cairo_set_source_rgba (cr, &rgba);
}
void gtk_render_background (GtkStyleContext *c, cairo_t *cr, gdouble x, gdouble y, gdouble width, gdouble height)
{
  cairo_save (cr);
  ctx_source (c, cr, true);
  cairo_rectangle (cr, x, y, width, height);
  cairo_fill (cr);
  cairo_restore (cr);
}
/* an arrow pointing at angle (0 up, clockwise, in radians), size wide,
 * in the context's colour, as the symbolic pan icons GTK's themes use */
void gtk_render_arrow (GtkStyleContext *c, cairo_t *cr, gdouble angle, gdouble x, gdouble y, gdouble size)
{
  cairo_save (cr);
  ctx_source (c, cr, false);
  cairo_translate (cr, x + size / 2, y + size / 2);
  cairo_rotate (cr, angle);
  double h = size / 4;
  cairo_move_to (cr, -size / 2 + h / 2, h);
  cairo_line_to (cr, 0, -h);
  cairo_line_to (cr, size / 2 - h / 2, h);
  cairo_close_path (cr);
  cairo_fill (cr);
  cairo_restore (cr);
}
/* GTK's themes draw frames only where CSS gives a border: the Qt
 * widgets draw their own, so nothing here */
void gtk_render_frame (GtkStyleContext *, cairo_t *, gdouble, gdouble, gdouble, gdouble) {}
void gtk_render_focus (GtkStyleContext *c, cairo_t *cr, gdouble x, gdouble y, gdouble width, gdouble height)
{
  if (!(gtk_style_context_get_state (c) & GTK_STATE_FLAG_FOCUS_VISIBLE)) return;
  cairo_save (cr);
  ctx_source (c, cr, false);
  cairo_set_line_width (cr, 1);
  static const double dash[] = { 1, 1 };
  cairo_set_dash (cr, dash, 2, 0);
  cairo_rectangle (cr, x + 0.5, y + 0.5, width - 1, height - 1);
  cairo_stroke (cr);
  cairo_restore (cr);
}
void gtk_render_layout (GtkStyleContext *c, cairo_t *cr, gdouble x, gdouble y, PangoLayout *layout)
{
  cairo_save (cr);
  ctx_source (c, cr, false);
  cairo_move_to (cr, x, y);
  pango_cairo_show_layout (cr, layout);
  cairo_restore (cr);
}
void gtk_render_line (GtkStyleContext *c, cairo_t *cr, gdouble x0, gdouble y0, gdouble x1, gdouble y1)
{
  cairo_save (cr);
  ctx_source (c, cr, false);
  cairo_set_line_width (cr, 1);
  cairo_move_to (cr, x0 + 0.5, y0 + 0.5);
  cairo_line_to (cr, x1 + 0.5, y1 + 0.5);
  cairo_stroke (cr);
  cairo_restore (cr);
}
void gtk_render_icon (GtkStyleContext *, cairo_t *cr, GdkPixbuf *pixbuf, gdouble x, gdouble y)
{
  gdk_cairo_set_source_pixbuf (cr, pixbuf, x, y);
  cairo_paint (cr);
}
void gtk_render_icon_surface (GtkStyleContext *, cairo_t *cr, cairo_surface_t *surface, gdouble x, gdouble y)
{
  cairo_set_source_surface (cr, surface, x, y);
  cairo_paint (cr);
}

} /* extern "C" */

/* ======================================================================
 * GTK 3 odds: bindings, icons for a scale, attached windows, cairo
 * contexts of a window, column positions, events
 * ====================================================================== */
extern "C" {
gboolean gtk_binding_set_activate (GtkBindingSet *binding_set, guint keyval, GdkModifierType modifiers, GObject *object)
{
  return binding_set_activate (binding_set, object, gdk_keyval_to_lower (keyval), (guint) modifiers & binding_mods) == 1;
}

/* Qt's icons scale themselves: the size is the size in pixels */
GtkIconInfo *gtk_icon_theme_lookup_icon_for_scale (GtkIconTheme *theme, const gchar *icon_name, gint size, gint scale, GtkIconLookupFlags flags)
{
  return gtk_icon_theme_lookup_icon (theme, icon_name, size * qMax (1, scale), flags);
}
gboolean gtk_icon_info_is_symbolic (GtkIconInfo *i) { return i && i->name && g_str_has_suffix (i->name, "-symbolic"); }
GdkPixbuf *gtk_icon_info_load_symbolic_for_context (GtkIconInfo *i, GtkStyleContext *, gboolean *was_symbolic, GError **error)
{
  return gtk_icon_info_load_symbolic (i, nullptr, nullptr, nullptr, nullptr, was_symbolic, error);
}

/* a popup's place relative to the window it belongs to (completion
 * popups): kept; Qt places the popup itself */
void gtk_window_set_attached_to (GtkWindow *window, GtkWidget *attach_widget)
{
  g_object_set_data (G_OBJECT (window), "gtkqt-attached-to", attach_widget);
  g_object_notify (G_OBJECT (window), "attached-to");
}
GtkWidget *gtk_window_get_attached_to (GtkWindow *window) { return (GtkWidget *) g_object_get_data (G_OBJECT (window), "gtkqt-attached-to"); }
void gdk_window_move_to_rect (GdkWindow *window, const GdkRectangle *rect, GdkGravity, GdkGravity window_anchor, GdkAnchorHints, gint dx, gint dy)
{
  QWidget *qw = window && window->widget ? gtkqt_qw (window->widget) : nullptr;
  if (!qw || !rect) return;
  QWidget *parent = qw->parentWidget () ? qw->parentWidget () : nullptr;
  QPoint at (rect->x + dx, rect->y + rect->height + dy);
  if (window_anchor == GDK_GRAVITY_SOUTH_WEST || window_anchor == GDK_GRAVITY_SOUTH) at.setY (rect->y - qw->height () + dy);
  if (parent) at = parent->mapToGlobal (at);
  qw->move (at);
}

/* ---------- which window a draw handler's cairo context is for ---------- */
static cairo_user_data_key_t window_key;
void gtkqt_cairo_set_window (cairo_t *cr, GdkWindow *window) { cairo_set_user_data (cr, &window_key, window, nullptr); }
gboolean gtk_cairo_should_draw_window (cairo_t *cr, GdkWindow *window)
{
  auto *w = (GdkWindow *) cairo_get_user_data (cr, &window_key);
  /* a widget drawing on its one window */
  return !w || w == window;
}
/* the context is in the widget's coordinates; the window's are offset */
void gtk_cairo_transform_to_window (cairo_t *cr, GtkWidget *widget, GdkWindow *window)
{
  QWidget *qw = gtkqt_qw (widget);
  QWidget *win = window ? (window->qw ? window->qw : (window->widget ? gtkqt_qw (window->widget) : nullptr)) : nullptr;
  if (!qw || !win || qw == win) return;
  QPoint o = win->mapTo (qw->window (), QPoint (0, 0)) - qw->mapTo (qw->window (), QPoint (0, 0));
  cairo_translate (cr, o.x () - window->origin_x, o.y () - window->origin_y);
}

GdkRGBA *gdk_rgba_copy (const GdkRGBA *rgba) { return rgba ? (GdkRGBA *) g_memdup2 (rgba, sizeof (GdkRGBA)) : nullptr; }
void gdk_rgba_free (GdkRGBA *rgba) { g_free (rgba); }
gboolean gdk_rgba_equal (gconstpointer a, gconstpointer b)
{
  auto *x = (const GdkRGBA *) a, *y = (const GdkRGBA *) b;
  return x->red == y->red && x->green == y->green && x->blue == y->blue && x->alpha == y->alpha;
}
guint gdk_rgba_hash (gconstpointer p)
{
  auto *c = (const GdkRGBA *) p;
  return ((guint) (c->red * 255) << 24) ^ ((guint) (c->green * 255) << 16) ^ ((guint) (c->blue * 255) << 8) ^ (guint) (c->alpha * 255);
}
gboolean gdk_cairo_get_clip_rectangle (cairo_t *cr, GdkRectangle *rect)
{
  double x1, y1, x2, y2;
  cairo_clip_extents (cr, &x1, &y1, &x2, &y2);
  bool empty = x1 >= x2 || y1 >= y2;
  if (rect) {
    rect->x = (int) std::floor (x1);
    rect->y = (int) std::floor (y1);
    rect->width = (int) std::ceil (x2) - rect->x;
    rect->height = (int) std::ceil (y2) - rect->y;
  }
  return !empty;
}
cairo_surface_t *gdk_cairo_surface_create_from_pixbuf (const GdkPixbuf *pixbuf, int scale, GdkWindow *)
{
  QImage img = gtkqt_pixbuf_image (const_cast<GdkPixbuf *> (pixbuf)).convertToFormat (QImage::Format_ARGB32_Premultiplied);
  cairo_surface_t *s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, img.width (), img.height ());
  cairo_surface_flush (s);
  unsigned char *d = cairo_image_surface_get_data (s);
  int stride = cairo_image_surface_get_stride (s);
  for (int y = 0; y < img.height (); y++) memcpy (d + y * stride, img.constScanLine (y), img.width () * 4);
  cairo_surface_mark_dirty (s);
  if (scale > 1) cairo_surface_set_device_scale (s, scale, scale);
  return s;
}
gboolean gdk_event_get_scroll_deltas (const GdkEvent *event, gdouble *dx, gdouble *dy)
{
  if (!event || event->type != GDK_SCROLL || event->scroll.direction != GDK_SCROLL_SMOOTH) return FALSE;
  if (dx) *dx = event->scroll.delta_x;
  if (dy) *dy = event->scroll.delta_y;
  return TRUE;
}
gboolean gdk_event_get_scroll_direction (const GdkEvent *event, GdkScrollDirection *direction)
{
  if (!event || event->type != GDK_SCROLL || event->scroll.direction == GDK_SCROLL_SMOOTH) return FALSE;
  if (direction) *direction = event->scroll.direction;
  return TRUE;
}
guint gdk_threads_add_idle_full (gint priority, GSourceFunc function, gpointer data, GDestroyNotify notify)
{
  return g_idle_add_full (priority, function, data, notify);
}
guint gdk_threads_add_timeout_full (gint priority, guint interval, GSourceFunc function, gpointer data, GDestroyNotify notify)
{
  return g_timeout_add_full (priority, interval, function, data, notify);
}

/* the mnemonic's key: the letter after the underline */
guint gtk_label_get_mnemonic_keyval (GtkLabel *label)
{
  const gchar *l = gtk_label_get_label (label);
  for (const gchar *p = l; p && *p; p = g_utf8_next_char (p))
    if (*p == '_' && p[1] && p[1] != '_') return gdk_keyval_to_lower (gdk_unicode_to_keyval (g_utf8_get_char (p + 1)));
    else if (*p == '_' && p[1] == '_') p++;
  return GDK_KEY_VoidSymbol;
}

/* sizes asked of any widget: its class's (a program's) or Qt's */
GtkSizeRequestMode gtk_widget_get_request_mode (GtkWidget *w) { return GTK_WIDGET_GET_CLASS (w)->get_request_mode (w); }
/* as GTK: the class's sizes, raised to the size request (and CSS min sizes) */
static void request_floor (GtkWidget *w, bool horizontal, gint *minimum, gint *natural)
{
  QSize f = gtkqt_request_floor (w);
  int v = horizontal ? f.width () : f.height ();
  if (minimum && *minimum < v) *minimum = v;
  if (natural && *natural < v) *natural = v;
}
void gtk_widget_get_preferred_width (GtkWidget *w, gint *minimum, gint *natural)
{
  GTK_WIDGET_GET_CLASS (w)->get_preferred_width (w, minimum, natural);
  request_floor (w, true, minimum, natural);
}
void gtk_widget_get_preferred_height (GtkWidget *w, gint *minimum, gint *natural)
{
  GTK_WIDGET_GET_CLASS (w)->get_preferred_height (w, minimum, natural);
  request_floor (w, false, minimum, natural);
}
void gtk_widget_get_preferred_height_for_width (GtkWidget *w, gint width, gint *minimum, gint *natural)
{
  GTK_WIDGET_GET_CLASS (w)->get_preferred_height_for_width (w, width, minimum, natural);  request_floor (w, false, minimum, natural);
}
void gtk_widget_get_preferred_width_for_height (GtkWidget *w, gint height, gint *minimum, gint *natural)
{
  GTK_WIDGET_GET_CLASS (w)->get_preferred_width_for_height (w, height, minimum, natural);  request_floor (w, true, minimum, natural);
}
} /* extern "C" */
