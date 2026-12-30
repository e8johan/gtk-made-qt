/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GtkListStore / GtkTreeStore (rows of GValues, as in GTK), GtkTreePath,
 * cell renderers, GtkTreeViewColumn, GtkTreeView and GtkTreeSelection.
 *
 * Each view gets a QAbstractItemModel adapter. For every cell the adapter
 * does what GTK does: copy the mapped model columns into the renderer's
 * properties ("text", "active", ...), run the cell data function, then read
 * the renderer's properties back as Qt item roles.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <gobject/gvaluecollector.h>
#include <QtWidgets>
#include <algorithm>
#include <vector>

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

class GtkQtItemModel;

/* paths and models are in treemodel.cpp; the view knows models only
 * through the GtkTreeModel interface */
/* ======================================================================
 * Cell renderers: GTK's classes with their virtual functions. The stock
 * renderers' properties hold the current cell's values; the view shows
 * them with Qt's item painting, and they draw themselves (through Qt, onto
 * the caller's cairo context) when a program's renderer renders them.
 * ====================================================================== */
enum RendererKind { R_CUSTOM, R_TEXT, R_TOGGLE, R_PIXBUF, R_PROGRESS, R_SPIN, R_COMBO };
struct RendererData {
  RendererKind kind = R_CUSTOM;
  QString text, markup, foreground, background, icon_name, font;
  bool text_null = true;                  /* progress: "text" NULL shows the percentage */
  GdkPixbuf *pixbuf = nullptr;
  int weight = 400, value = 0, ellipsize = 0, stock_size = 1;
  double scale = 1.0, size_points = 0;
  bool active = false, activatable = true, editable = false, radio = false, inconsistent = false;
  ~RendererData () { if (pixbuf) g_object_unref (pixbuf); }
};

static RendererData *rd (gpointer c) { return static_cast<RendererData *> (((GtkCellRenderer *) c)->priv); }

/* ---------- the stock renderers' sizes and painting, through Qt ---------- */
static QWidget *cell_qwidget (GtkWidget *w) { return w ? gtkqt_qw (w) : nullptr; }

static QFont cell_font (GtkCellRenderer *c, GtkWidget *w)
{
  RendererData *d = rd (c);
  QWidget *qw = cell_qwidget (w);
  QFont f = qw ? qw->font () : QApplication::font ();
  if (!d->font.isEmpty ()) {
    PangoFontDescription *pd = pango_font_description_from_string (d->font.toUtf8 ().constData ());
    PangoFontMask set = pango_font_description_get_set_fields (pd);
    QFont pf = gtkqt_font_from_pango (pd);
    if (set & PANGO_FONT_MASK_FAMILY) f.setFamily (pf.family ());
    if (set & PANGO_FONT_MASK_SIZE) f.setPointSizeF (pf.pointSizeF () > 0 ? pf.pointSizeF () : f.pointSizeF ());
    if (set & PANGO_FONT_MASK_WEIGHT) f.setWeight (pf.weight ());
    if (set & PANGO_FONT_MASK_STYLE) f.setItalic (pf.italic ());
    pango_font_description_free (pd);
  }
  if (d->size_points > 0) f.setPointSizeF (d->size_points);
  if (d->weight != 400) {
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
    f.setWeight (QFont::Weight (qBound (1, d->weight, 1000)));
#else
    f.setWeight (d->weight >= 700 ? QFont::Bold : d->weight >= 600 ? QFont::DemiBold : d->weight < 400 ? QFont::Light : QFont::Normal);
#endif
  }
  if (d->scale != 1.0 && d->scale > 0) {
    if (f.pointSizeF () > 0) f.setPointSizeF (f.pointSizeF () * d->scale);
    else f.setPixelSize (qMax (1, int (f.pixelSize () * d->scale)));
  }
  return f;
}

static QString plain_text (RendererData *d)
{
  if (!d->text.isEmpty () || d->markup.isEmpty ()) return d->text;
  return QTextDocumentFragment::fromHtml (gtkqt_markup_to_html (d->markup.toUtf8 ().constData ())).toPlainText ();
}

static QPixmap cell_pixmap (GtkCellRenderer *c, GtkWidget *w)
{
  RendererData *d = rd (c);
  if (d->pixbuf) return QPixmap::fromImage (gtkqt_pixbuf_image (d->pixbuf));
  if (d->icon_name.isEmpty ()) return QPixmap ();
  int px = gtkqt_icon_size_px ((GtkIconSize) d->stock_size);
  QWidget *qw = cell_qwidget (w);
  return gtkqt_icon (d->icon_name.toUtf8 ().constData ()).pixmap (QSize (px, px), qw ? qw->devicePixelRatioF () : 1.0);
}

/* the content's natural size, without padding; min_width for ellipsized text */
static QSize builtin_content_size (GtkCellRenderer *c, GtkWidget *w, int *min_width = nullptr)
{
  RendererData *d = rd (c);
  QWidget *qw = cell_qwidget (w);
  QStyle *st = qw ? qw->style () : QApplication::style ();
  QSize sz;
  switch (d->kind) {
  case R_TOGGLE: {
    int ind = st->pixelMetric (d->radio ? QStyle::PM_ExclusiveIndicatorWidth : QStyle::PM_IndicatorWidth, nullptr, qw);
    sz = QSize (ind, ind);
    break;
  }
  case R_PIXBUF: {
    QPixmap pm = cell_pixmap (c, w);
    sz = pm.isNull () ? QSize (0, 0) : pm.size () / pm.devicePixelRatio ();
    break;
  }
  case R_PROGRESS: {
    QFontMetrics fm (cell_font (c, w));
    QString t = d->text_null ? QStringLiteral ("%1 %").arg (d->value) : d->text;
    sz = QSize (qMax (fm.horizontalAdvance (t), 60), fm.height () + 4);
    break;
  }
  default: {
    QFont f = cell_font (c, w);
    if (d->text.isEmpty () && !d->markup.isEmpty ()) {
      QTextDocument doc;
      doc.setDefaultFont (f);
      doc.setDocumentMargin (0);
      doc.setHtml (gtkqt_markup_to_html (d->markup.toUtf8 ().constData ()));
      sz = doc.size ().toSize ();
    } else {
      QFontMetrics fm (f);
      QStringList lines = d->text.split ('\n');
      int wmax = 0;
      for (const QString &l : lines) wmax = qMax (wmax, fm.horizontalAdvance (l));
      sz = QSize (wmax, fm.lineSpacing () * lines.size ());
    }
    if (min_width && d->ellipsize != PANGO_ELLIPSIZE_NONE) *min_width = QFontMetrics (f).horizontalAdvance (QStringLiteral ("…"));
    break;
  }
  }
  if (min_width && (d->kind != R_TEXT && d->kind != R_SPIN && d->kind != R_COMBO || d->ellipsize == PANGO_ELLIPSIZE_NONE))
    *min_width = sz.width ();
  return sz;
}

static void builtin_paint (GtkCellRenderer *c, QPainter *p, GtkWidget *w, const QRect &area, GtkCellRendererState flags)
{
  RendererData *d = rd (c);
  QWidget *qw = cell_qwidget (w);
  QStyle *st = qw ? qw->style () : QApplication::style ();
  QPalette pal = qw ? qw->palette () : QApplication::palette ();
  bool sensitive = c->sensitive && !(flags & GTK_CELL_RENDERER_INSENSITIVE);
  bool selected = flags & GTK_CELL_RENDERER_SELECTED;
  pal.setCurrentColorGroup (sensitive ? QPalette::Active : QPalette::Disabled);
  if (c->cell_background_set && !d->background.isEmpty ()) p->fillRect (area, QColor (d->background));
  QRect r = area.adjusted (c->xpad, c->ypad, -c->xpad, -c->ypad);
  if (r.width () <= 0 || r.height () <= 0) return;
  QSize content = builtin_content_size (c, w);
  auto aligned = [&] (QSize sz) {
    int x = r.x () + qRound (c->xalign * qMax (0, r.width () - sz.width ()));
    int y = r.y () + qRound (c->yalign * qMax (0, r.height () - sz.height ()));
    return QRect (QPoint (x, y), sz.boundedTo (r.size ()));
  };
  switch (d->kind) {
  case R_TOGGLE: {
    QStyleOptionButton o;
    if (qw) o.initFrom (qw);
    o.rect = aligned (content);
    o.state = (sensitive ? QStyle::State_Enabled : QStyle::State_None)
              | (d->inconsistent ? QStyle::State_NoChange : d->active ? QStyle::State_On : QStyle::State_Off);
    st->drawPrimitive (d->radio ? QStyle::PE_IndicatorRadioButton : QStyle::PE_IndicatorCheckBox, &o, p, qw);
    break;
  }
  case R_PIXBUF: {
    QPixmap pm = cell_pixmap (c, w);
    if (pm.isNull ()) break;
    if (!sensitive) {
      QStyleOption so;   /* the style reads the palette from it */
      if (qw) so.initFrom (qw);
      so.palette = pal;
      pm = st->generatedIconPixmap (QIcon::Disabled, pm, &so);
    }
    p->drawPixmap (aligned (pm.size () / pm.devicePixelRatio ()), pm);
    break;
  }
  case R_PROGRESS: {
    QStyleOptionProgressBar bar;
    if (qw) bar.initFrom (qw);
    bar.state = (sensitive ? QStyle::State_Enabled : QStyle::State_None) | QStyle::State_Horizontal;
    bar.rect = r;
    bar.minimum = 0;
    bar.maximum = 100;
    bar.progress = qBound (0, d->value, 100);
    bar.text = d->text_null ? QStringLiteral ("%1 %").arg (d->value) : d->text;
    bar.textVisible = !bar.text.isEmpty ();
    bar.palette = pal;
    st->drawControl (QStyle::CE_ProgressBar, &bar, p, qw);
    break;
  }
  default: {
    QFont f = cell_font (c, w);
    QColor fg = !d->foreground.isEmpty () ? QColor (d->foreground)
                : pal.color (selected ? QPalette::HighlightedText : QPalette::Text);
    p->save ();
    p->setClipRect (r);
    if (d->text.isEmpty () && !d->markup.isEmpty ()) {
      QTextDocument doc;
      doc.setDefaultFont (f);
      doc.setDocumentMargin (0);
      doc.setDefaultStyleSheet (QStringLiteral ("body { color: %1; }").arg (fg.name ()));
      doc.setHtml (QStringLiteral ("<body>") + gtkqt_markup_to_html (d->markup.toUtf8 ().constData ()) + QStringLiteral ("</body>"));
      QRect t = aligned (doc.size ().toSize ());
      p->translate (t.topLeft ());
      doc.drawContents (p);
    } else {
      p->setFont (f);
      p->setPen (fg);
      QFontMetrics fm (f);
      QString text = d->text;
      if (d->ellipsize != PANGO_ELLIPSIZE_NONE && !text.contains ('\n') && fm.horizontalAdvance (text) > r.width ()) {
        Qt::TextElideMode mode = d->ellipsize == PANGO_ELLIPSIZE_START ? Qt::ElideLeft
                                 : d->ellipsize == PANGO_ELLIPSIZE_MIDDLE ? Qt::ElideMiddle : Qt::ElideRight;
        text = fm.elidedText (text, mode, r.width ());
      }
      QStringList lines = text.split ('\n');
      int wmax = 0;
      for (const QString &l : lines) wmax = qMax (wmax, fm.horizontalAdvance (l));
      QRect t = aligned (QSize (wmax, fm.lineSpacing () * lines.size ()));
      Qt::Alignment h = c->xalign > 0.75 ? Qt::AlignRight : c->xalign > 0.25 ? Qt::AlignHCenter : Qt::AlignLeft;
      p->drawText (QRect (t.x (), t.y (), qMax (wmax, t.width ()), t.height () + fm.descent ()), h | Qt::AlignTop, text);
    }
    p->restore ();
    break;
  }
  }
}

/* paint on a cairo context through a Qt image */
static void paint_on_cairo (cairo_t *cr, const QRect &area, qreal dpr, const std::function<void (QPainter *, const QRect &)> &paint)
{
  if (area.width () <= 0 || area.height () <= 0) return;
  QImage img (QSize (qCeil (area.width () * dpr), qCeil (area.height () * dpr)), QImage::Format_ARGB32_Premultiplied);
  img.setDevicePixelRatio (dpr);
  img.fill (Qt::transparent);
  {
    QPainter p (&img);
    p.setRenderHint (QPainter::Antialiasing);
    paint (&p, QRect (QPoint (0, 0), area.size ()));
  }
  cairo_surface_t *surf = cairo_image_surface_create_for_data (img.bits (), CAIRO_FORMAT_ARGB32, img.width (), img.height (),
                                                               img.bytesPerLine ());
  cairo_surface_set_device_scale (surf, dpr, dpr);
  cairo_save (cr);
  cairo_set_source_surface (cr, surf, area.x (), area.y ());
  cairo_rectangle (cr, area.x (), area.y (), area.width (), area.height ());
  cairo_fill (cr);
  cairo_restore (cr);
  cairo_surface_destroy (surf);
}

static qreal widget_dpr (GtkWidget *w)
{
  QWidget *qw = cell_qwidget (w);
  return qw ? qw->devicePixelRatioF () : qApp ? qApp->devicePixelRatio () : 1.0;
}

/* the stock renderers' class functions */
static void builtin_render (GtkCellRenderer *c, cairo_t *cr, GtkWidget *w, const GdkRectangle *, const GdkRectangle *area,
                            GtkCellRendererState flags)
{
  if (!area) return;
  paint_on_cairo (cr, QRect (area->x, area->y, area->width, area->height), widget_dpr (w),
                  [&] (QPainter *p, const QRect &r) { builtin_paint (c, p, w, r, flags); });
}
/* the same, for GTK 2 programs: their render functions take a GdkDrawable */
static void builtin_render2 (GtkCellRenderer *c, GdkDrawable *window, GtkWidget *w, GdkRectangle *bg, GdkRectangle *area,
                             GdkRectangle *, GtkCellRendererState flags)
{
  cairo_t *cr = gdk_cairo_create (window);
  builtin_render (c, cr, w, bg, area, flags);
  cairo_destroy (cr);
}
typedef void (*Render2Func) (GtkCellRenderer *, GdkDrawable *, GtkWidget *, GdkRectangle *, GdkRectangle *, GdkRectangle *,
                             GtkCellRendererState);
typedef void (*Render3Func) (GtkCellRenderer *, cairo_t *, GtkWidget *, const GdkRectangle *, const GdkRectangle *,
                             GtkCellRendererState);

static void builtin_get_size (GtkCellRenderer *c, GtkWidget *w, const GdkRectangle *area, gint *x_off, gint *y_off, gint *width,
                              gint *height)
{
  QSize sz = builtin_content_size (c, w) + QSize (2 * c->xpad, 2 * c->ypad);
  if (c->width >= 0) sz.setWidth (c->width);
  if (c->height >= 0) sz.setHeight (c->height);
  if (width) *width = sz.width ();
  if (height) *height = sz.height ();
  if (area) {
    if (x_off) *x_off = qMax (0, qRound (c->xalign * (area->width - sz.width ())));
    if (y_off) *y_off = qMax (0, qRound (c->yalign * (area->height - sz.height ())));
  } else {
    if (x_off) *x_off = 0;
    if (y_off) *y_off = 0;
  }
}
static void builtin_pref_width (GtkCellRenderer *c, GtkWidget *w, gint *min, gint *nat)
{
  int mw = 0;
  QSize sz = builtin_content_size (c, w, &mw);
  int pad = 2 * c->xpad;
  if (c->width >= 0) { if (min) *min = c->width; if (nat) *nat = c->width; return; }
  if (min) *min = mw + pad;
  if (nat) *nat = sz.width () + pad;
}

static bool builtin_renders (GtkCellRenderer *c)
{
  auto r = (gpointer) GTK_CELL_RENDERER_GET_CLASS (c)->render;
  return r == (gpointer) builtin_render || r == (gpointer) builtin_render2;
}

/* a cell the view cannot show with Qt's painting */
static bool renders_itself (GtkCellRenderer *c)
{
  return GTK_CELL_RENDERER_GET_CLASS (c)->render && !builtin_renders (c);
}

/* render with the class's function, whichever generation it is */
static void call_render (GtkCellRenderer *c, cairo_t *cr, GtkWidget *w, const GdkRectangle *bg, const GdkRectangle *area,
                         GtkCellRendererState flags)
{
  GtkCellRendererClass *k = GTK_CELL_RENDERER_GET_CLASS (c);
  if (!k->render || !c->visible) return;
  if (builtin_renders (c)) { builtin_render (c, cr, w, bg, area, flags); return; }
  if (gtkqt_api >= 3) { ((Render3Func) (gpointer) k->render) (c, cr, w, bg, area, flags); return; }
  /* a GTK 2 renderer: onto a pixmap of the area, then onto cr */
  if (!area || area->width <= 0 || area->height <= 0) return;
  GdkPixmap *pm = gdk_pixmap_new (nullptr, area->width, area->height, 24);
  cairo_t *pcr = gdk_cairo_create (pm);
  QWidget *qw = cell_qwidget (w);
  /* the row's background: GTK 2 shows an unfocused view's selection in
   * base[ACTIVE], Qt's Inactive highlight */
  QPalette::ColorGroup grp = qw && !qw->hasFocus () && !qw->isAncestorOf (QApplication::focusWidget ()) ? QPalette::Inactive : QPalette::Active;
  QColor base = (qw ? qw->palette () : QApplication::palette ()).color (grp, (flags & GTK_CELL_RENDERER_SELECTED) ? QPalette::Highlight : QPalette::Base);
  cairo_set_source_rgb (pcr, base.redF (), base.greenF (), base.blueF ());
  cairo_paint (pcr);
  cairo_destroy (pcr);
  GdkRectangle local = { 0, 0, area->width, area->height };
  ((Render2Func) (gpointer) k->render) (c, pm, w, &local, &local, &local, flags);
  GdkPixbuf *pb = gdk_pixbuf_get_from_drawable (nullptr, pm, nullptr, 0, 0, 0, 0, area->width, area->height);
  if (pb) {
    cairo_save (cr);
    gdk_cairo_set_source_pixbuf (cr, pb, area->x, area->y);
    cairo_rectangle (cr, area->x, area->y, area->width, area->height);
    cairo_fill (cr);
    cairo_restore (cr);
    g_object_unref (pb);
  }
  g_object_unref (pm);
}

/* ---------- GtkCellRenderer ---------- */
G_DEFINE_TYPE (GtkCellRenderer, gtk_cell_renderer, G_TYPE_INITIALLY_UNOWNED)
static void gtk_cell_renderer_init (GtkCellRenderer *c)
{
  c->priv = new RendererData;
  c->xalign = c->yalign = 0.5f;
  c->width = c->height = -1;
  c->visible = c->sensitive = 1;
}
static void renderer_finalize (GObject *o) { delete rd (o); G_OBJECT_CLASS (gtk_cell_renderer_parent_class)->finalize (o); }

/* the base class's sizes come from get_size, as GTK 3's do */
static GtkSizeRequestMode base_request_mode (GtkCellRenderer *) { return GTK_SIZE_REQUEST_HEIGHT_FOR_WIDTH; }
static void base_pref_width (GtkCellRenderer *c, GtkWidget *w, gint *min, gint *nat)
{
  /* both sizes: GTK 2's views always ask for both, and renderers write
   * them unchecked (GIMP 2.10's dashes renderer) */
  gint wd = 0, h = 0;
  if (GTK_CELL_RENDERER_GET_CLASS (c)->get_size) GTK_CELL_RENDERER_GET_CLASS (c)->get_size (c, w, nullptr, nullptr, nullptr, &wd, &h);
  if (c->width >= 0) wd = c->width;
  if (min) *min = wd;
  if (nat) *nat = wd;
}
static void base_pref_height (GtkCellRenderer *c, GtkWidget *w, gint *min, gint *nat)
{
  gint h = 0, wd = 0;
  if (GTK_CELL_RENDERER_GET_CLASS (c)->get_size) GTK_CELL_RENDERER_GET_CLASS (c)->get_size (c, w, nullptr, nullptr, nullptr, &wd, &h);
  if (c->height >= 0) h = c->height;
  if (min) *min = h;
  if (nat) *nat = h;
}
static void base_height_for_width (GtkCellRenderer *c, GtkWidget *w, gint, gint *min, gint *nat)
{
  GTK_CELL_RENDERER_GET_CLASS (c)->get_preferred_height (c, w, min, nat);
}
static void base_width_for_height (GtkCellRenderer *c, GtkWidget *w, gint, gint *min, gint *nat)
{
  GTK_CELL_RENDERER_GET_CLASS (c)->get_preferred_width (c, w, min, nat);
}

#define RSTR(name, field) \
  gtkqt_prop (klass, g_param_spec_string (name, nullptr, nullptr, nullptr, RW), \
              [] (GObject *o, const GValue *v) { rd (o)->field = gtkqt_str (g_value_get_string (v)); }, \
              [] (GObject *o, GValue *v) { g_value_set_string (v, rd (o)->field.toUtf8 ().constData ()); })
#define RBOOL(name, field) \
  gtkqt_prop (klass, g_param_spec_boolean (name, nullptr, nullptr, FALSE, RW), \
              [] (GObject *o, const GValue *v) { rd (o)->field = g_value_get_boolean (v); }, \
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, rd (o)->field); })
#define RIGNORE_BOOL(name) \
  gtkqt_prop (klass, g_param_spec_boolean (name, nullptr, nullptr, FALSE, RW), [] (GObject *, const GValue *) {}, nullptr)

static QString color_name (const GdkRGBA *c) { return c ? QColor::fromRgbF (c->red, c->green, c->blue, c->alpha).name (QColor::HexArgb) : QString (); }
static QString gdk_color_name (const GdkColor *c) { return c ? QColor (c->red >> 8, c->green >> 8, c->blue >> 8).name () : QString (); }

static void gtk_cell_renderer_class_init (GtkCellRendererClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = renderer_finalize;
  klass->get_request_mode = base_request_mode;
  klass->get_preferred_width = base_pref_width;
  klass->get_preferred_height = base_pref_height;
  klass->get_preferred_height_for_width = base_height_for_width;
  klass->get_preferred_width_for_height = base_width_for_height;
  gtkqt_prop (klass, g_param_spec_boolean ("visible", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->visible = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((GtkCellRenderer *) o)->visible); });
  gtkqt_prop (klass, g_param_spec_boolean ("sensitive", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->sensitive = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((GtkCellRenderer *) o)->sensitive); });
  gtkqt_prop (klass, g_param_spec_float ("xalign", nullptr, nullptr, 0, 1, 0.5, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->xalign = g_value_get_float (v); },
              [] (GObject *o, GValue *v) { g_value_set_float (v, ((GtkCellRenderer *) o)->xalign); });
  gtkqt_prop (klass, g_param_spec_float ("yalign", nullptr, nullptr, 0, 1, 0.5, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->yalign = g_value_get_float (v); },
              [] (GObject *o, GValue *v) { g_value_set_float (v, ((GtkCellRenderer *) o)->yalign); });
  gtkqt_prop (klass, g_param_spec_uint ("xpad", nullptr, nullptr, 0, G_MAXUINT16, 0, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->xpad = g_value_get_uint (v); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, ((GtkCellRenderer *) o)->xpad); });
  gtkqt_prop (klass, g_param_spec_uint ("ypad", nullptr, nullptr, 0, G_MAXUINT16, 0, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->ypad = g_value_get_uint (v); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, ((GtkCellRenderer *) o)->ypad); });
  gtkqt_prop (klass, g_param_spec_int ("width", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->width = g_value_get_int (v); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, ((GtkCellRenderer *) o)->width); });
  gtkqt_prop (klass, g_param_spec_int ("height", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->height = g_value_get_int (v); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, ((GtkCellRenderer *) o)->height); });
  gtkqt_prop (klass, g_param_spec_int ("mode", nullptr, nullptr, 0, 2, 0, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->mode = g_value_get_int (v); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, ((GtkCellRenderer *) o)->mode); });
  gtkqt_prop (klass, g_param_spec_boolean ("is-expander", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->is_expander = g_value_get_boolean (v); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("is-expanded", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->is_expanded = g_value_get_boolean (v); }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("cell-background", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) {
                rd (o)->background = gtkqt_str (g_value_get_string (v));
                ((GtkCellRenderer *) o)->cell_background_set = g_value_get_string (v) != nullptr;
              }, nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("cell-background-gdk", nullptr, nullptr, GDK_TYPE_COLOR, RW),
              [] (GObject *o, const GValue *v) {
                rd (o)->background = gdk_color_name ((GdkColor *) g_value_get_boxed (v));
                ((GtkCellRenderer *) o)->cell_background_set = g_value_get_boxed (v) != nullptr;
              }, nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("cell-background-rgba", nullptr, nullptr, GDK_TYPE_RGBA, RW),
              [] (GObject *o, const GValue *v) {
                rd (o)->background = color_name ((GdkRGBA *) g_value_get_boxed (v));
                ((GtkCellRenderer *) o)->cell_background_set = g_value_get_boxed (v) != nullptr;
              }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("cell-background-set", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { ((GtkCellRenderer *) o)->cell_background_set = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((GtkCellRenderer *) o)->cell_background_set); });
  gtkqt_prop (klass, g_param_spec_boolean ("editing", nullptr, nullptr, FALSE, G_PARAM_READABLE),
              nullptr, [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((GtkCellRenderer *) o)->editing); });
  g_signal_new ("editing-canceled", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST,
                G_STRUCT_OFFSET (GtkCellRendererClass, editing_canceled), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("editing-started", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST,
                G_STRUCT_OFFSET (GtkCellRendererClass, editing_started), nullptr, nullptr, nullptr, G_TYPE_NONE, 2,
                G_TYPE_OBJECT, G_TYPE_STRING);
}

/* ---------- the stock renderers ---------- */
static void stock_class_init (GtkCellRendererClass *klass)
{
  /* GTK 2 programs chain up with a GdkDrawable */
  klass->render = (decltype (klass->render)) (gpointer) (gtkqt_api <= 2 ? (gpointer) builtin_render2 : (gpointer) builtin_render);
  klass->get_size = builtin_get_size;
  klass->get_preferred_width = builtin_pref_width;
}

static void text_class_init (GtkCellRendererClass *klass)
{
  stock_class_init (klass);
  RSTR ("text", text);
  RSTR ("markup", markup);
  RSTR ("font", font);
  RBOOL ("editable", editable);
  g_signal_new ("edited", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 2, G_TYPE_STRING, G_TYPE_STRING);
  gtkqt_prop (klass, g_param_spec_string ("foreground", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { rd (o)->foreground = gtkqt_str (g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("background", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) {
                rd (o)->background = gtkqt_str (g_value_get_string (v));
                ((GtkCellRenderer *) o)->cell_background_set = g_value_get_string (v) != nullptr;
              }, nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("foreground-rgba", nullptr, nullptr, GDK_TYPE_RGBA, RW),
              [] (GObject *o, const GValue *v) { rd (o)->foreground = color_name ((GdkRGBA *) g_value_get_boxed (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("background-rgba", nullptr, nullptr, GDK_TYPE_RGBA, RW),
              [] (GObject *o, const GValue *v) {
                rd (o)->background = color_name ((GdkRGBA *) g_value_get_boxed (v));
                ((GtkCellRenderer *) o)->cell_background_set = g_value_get_boxed (v) != nullptr;
              }, nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("foreground-gdk", nullptr, nullptr, GDK_TYPE_COLOR, RW),
              [] (GObject *o, const GValue *v) { rd (o)->foreground = gdk_color_name ((GdkColor *) g_value_get_boxed (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("background-gdk", nullptr, nullptr, GDK_TYPE_COLOR, RW),
              [] (GObject *o, const GValue *v) {
                rd (o)->background = gdk_color_name ((GdkColor *) g_value_get_boxed (v));
                ((GtkCellRenderer *) o)->cell_background_set = g_value_get_boxed (v) != nullptr;
              }, nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("font-desc", nullptr, nullptr, PANGO_TYPE_FONT_DESCRIPTION, RW),
              [] (GObject *o, const GValue *v) {
                auto *fd = (PangoFontDescription *) g_value_get_boxed (v);
                gchar *str = fd ? pango_font_description_to_string (fd) : nullptr;
                rd (o)->font = gtkqt_str (str);
                g_free (str);
              }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("family", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { if (g_value_get_string (v)) rd (o)->font = gtkqt_str (g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_double ("scale", nullptr, nullptr, 0, G_MAXDOUBLE, 1, RW),
              [] (GObject *o, const GValue *v) { rd (o)->scale = g_value_get_double (v); },
              [] (GObject *o, GValue *v) { g_value_set_double (v, rd (o)->scale); });
  gtkqt_prop (klass, g_param_spec_double ("size-points", nullptr, nullptr, 0, G_MAXDOUBLE, 0, RW),
              [] (GObject *o, const GValue *v) { rd (o)->size_points = g_value_get_double (v); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("size", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { rd (o)->size_points = g_value_get_int (v) / (double) PANGO_SCALE; }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("weight", nullptr, nullptr, 0, 1000, 400, RW),
              [] (GObject *o, const GValue *v) { rd (o)->weight = g_value_get_int (v); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, rd (o)->weight); });
  gtkqt_prop (klass, g_param_spec_enum ("ellipsize", nullptr, nullptr, PANGO_TYPE_ELLIPSIZE_MODE, PANGO_ELLIPSIZE_NONE, RW),
              [] (GObject *o, const GValue *v) { rd (o)->ellipsize = g_value_get_enum (v); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, rd (o)->ellipsize); });
  /* accepted; Qt's item painting decides */
  gtkqt_prop (klass, g_param_spec_enum ("alignment", nullptr, nullptr, PANGO_TYPE_ALIGNMENT, PANGO_ALIGN_LEFT, RW),
              [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("wrap-mode", nullptr, nullptr, PANGO_TYPE_WRAP_MODE, PANGO_WRAP_CHAR, RW),
              [] (GObject *, const GValue *) {}, nullptr);
  for (const char *name : { "wrap-width", "width-chars", "max-width-chars", "rise", "stretch", "style", "variant" })
    gtkqt_prop (klass, g_param_spec_int (name, nullptr, nullptr, -G_MAXINT, G_MAXINT, 0, RW), [] (GObject *, const GValue *) {}, nullptr);
  for (const char *name : { "foreground-set", "background-set", "weight-set", "ellipsize-set", "strikethrough", "underline-set",
                            "style-set", "family-set", "size-set", "scale-set", "single-paragraph-mode", "editable-set" })
    RIGNORE_BOOL (name);
}

static void toggle_class_init (GtkCellRendererClass *klass)
{
  stock_class_init (klass);
  RBOOL ("active", active);
  RBOOL ("activatable", activatable);
  RBOOL ("radio", radio);
  RBOOL ("inconsistent", inconsistent);
  gtkqt_prop (klass, g_param_spec_int ("indicator-size", nullptr, nullptr, 0, G_MAXINT, 16, RW), [] (GObject *, const GValue *) {}, nullptr);
  g_signal_new ("toggled", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_STRING);
}

static void pixbuf_class_init (GtkCellRendererClass *klass)
{
  stock_class_init (klass);
  RSTR ("icon-name", icon_name);
  RSTR ("stock-id", icon_name);
  gtkqt_prop (klass, g_param_spec_object ("pixbuf", nullptr, nullptr, GDK_TYPE_PIXBUF, RW),
              [] (GObject *o, const GValue *v) {
                RendererData *d = rd (o);
                if (d->pixbuf) g_object_unref (d->pixbuf);
                d->pixbuf = (GdkPixbuf *) g_value_dup_object (v);
              },
              [] (GObject *o, GValue *v) { g_value_set_object (v, rd (o)->pixbuf); });
  gtkqt_prop (klass, g_param_spec_uint ("stock-size", nullptr, nullptr, 0, G_MAXUINT, 1, RW),
              [] (GObject *o, const GValue *v) { rd (o)->stock_size = g_value_get_uint (v); }, nullptr);
  gtkqt_prop (klass, g_param_spec_object ("gicon", nullptr, nullptr, G_TYPE_ICON, RW),
              [] (GObject *o, const GValue *v) {
                auto *icon = (GIcon *) g_value_get_object (v);
                const gchar *const *names = icon && G_IS_THEMED_ICON (icon) ? g_themed_icon_get_names (G_THEMED_ICON (icon)) : nullptr;
                rd (o)->icon_name = names && names[0] ? gtkqt_str (names[0]) : QString ();
              }, nullptr);
  for (const char *name : { "follow-state", "pixbuf-expander-open-set" }) RIGNORE_BOOL (name);
}

static void progress_class_init (GtkCellRendererClass *klass)
{
  stock_class_init (klass);
  gtkqt_prop (klass, g_param_spec_int ("value", nullptr, nullptr, 0, 100, 0, RW),
              [] (GObject *o, const GValue *v) { rd (o)->value = g_value_get_int (v); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, rd (o)->value); });
  gtkqt_prop (klass, g_param_spec_string ("text", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) {
                rd (o)->text = gtkqt_str (g_value_get_string (v));
                rd (o)->text_null = g_value_get_string (v) == nullptr;
              },
              [] (GObject *o, GValue *v) { g_value_set_string (v, rd (o)->text_null ? nullptr : rd (o)->text.toUtf8 ().constData ()); });
  gtkqt_prop (klass, g_param_spec_int ("pulse", nullptr, nullptr, -1, G_MAXINT, -1, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_float ("text-xalign", nullptr, nullptr, 0, 1, 0.5, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_float ("text-yalign", nullptr, nullptr, 0, 1, 0.5, RW), [] (GObject *, const GValue *) {}, nullptr);
  RIGNORE_BOOL ("inverted");
}

static void combo_class_init (GtkCellRendererClass *klass)
{
  gtkqt_prop (klass, g_param_spec_object ("model", nullptr, nullptr, GTK_TYPE_TREE_MODEL, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("text-column", nullptr, nullptr, -1, G_MAXINT, -1, RW), [] (GObject *, const GValue *) {}, nullptr);
  RIGNORE_BOOL ("has-entry");
}
static void spin_class_init (GtkCellRendererClass *klass)
{
  gtkqt_prop (klass, g_param_spec_object ("adjustment", nullptr, nullptr, GTK_TYPE_ADJUSTMENT, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_double ("climb-rate", nullptr, nullptr, 0, G_MAXDOUBLE, 0, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_uint ("digits", nullptr, nullptr, 0, 20, 0, RW), [] (GObject *, const GValue *) {}, nullptr);
}

/* GtkCellRendererAccel: a text cell showing an accelerator; editing grabs
 * the next key combination */
static void accel_update_text (GtkCellRenderer *c)
{
  guint key = GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (c), "gtkqt-accel-key"));
  auto mods = (GdkModifierType) GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (c), "gtkqt-accel-mods"));
  gchar *label = key ? gtk_accelerator_get_label (key, mods) : g_strdup (gtkqt_api >= 3 ? "Disabled" : "Disabled");
  g_object_set (c, "text", label, nullptr);
  g_free (label);
}
static void accel_class_init (GtkCellRendererClass *klass)
{
  gtkqt_prop (klass, g_param_spec_uint ("accel-key", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { g_object_set_data (o, "gtkqt-accel-key", GUINT_TO_POINTER (g_value_get_uint (v))); accel_update_text ((GtkCellRenderer *) o); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, GPOINTER_TO_UINT (g_object_get_data (o, "gtkqt-accel-key"))); });
  gtkqt_prop (klass, g_param_spec_flags ("accel-mods", nullptr, nullptr, gdk_modifier_type_get_type (), 0, RW),
              [] (GObject *o, const GValue *v) { g_object_set_data (o, "gtkqt-accel-mods", GUINT_TO_POINTER (g_value_get_flags (v))); accel_update_text ((GtkCellRenderer *) o); },
              [] (GObject *o, GValue *v) { g_value_set_flags (v, GPOINTER_TO_UINT (g_object_get_data (o, "gtkqt-accel-mods"))); });
  gtkqt_prop (klass, g_param_spec_uint ("keycode", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { g_object_set_data (o, "gtkqt-accel-keycode", GUINT_TO_POINTER (g_value_get_uint (v))); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, GPOINTER_TO_UINT (g_object_get_data (o, "gtkqt-accel-keycode"))); });
  gtkqt_prop (klass, g_param_spec_int ("accel-mode", nullptr, nullptr, 0, 1, 0, RW),
              [] (GObject *o, const GValue *v) { g_object_set_data (o, "gtkqt-accel-mode", GINT_TO_POINTER (g_value_get_int (v))); }, nullptr);
  g_signal_new ("accel-edited", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 4,
                G_TYPE_STRING, G_TYPE_UINT, gdk_modifier_type_get_type (), G_TYPE_UINT);
  g_signal_new ("accel-cleared", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_STRING);
}
static void accel_init (GtkCellRenderer *c)
{
  rd (c)->kind = R_TEXT;
  c->xalign = 0; c->xpad = c->ypad = 2;
  g_object_set_data (G_OBJECT (c), "gtkqt-accel", GINT_TO_POINTER (1));
  accel_update_text (c);
}

static void text_init (GtkCellRenderer *c) { rd (c)->kind = R_TEXT; c->xalign = 0; c->xpad = c->ypad = 2; }
static void toggle_init (GtkCellRenderer *c) { rd (c)->kind = R_TOGGLE; c->xpad = c->ypad = 2; c->mode = GTK_CELL_RENDERER_MODE_ACTIVATABLE; }
static void pixbuf_init (GtkCellRenderer *c) { rd (c)->kind = R_PIXBUF; }
static void progress_init (GtkCellRenderer *c) { rd (c)->kind = R_PROGRESS; c->xpad = c->ypad = 2; }
static void spin_init (GtkCellRenderer *c) { rd (c)->kind = R_SPIN; }
static void combo_init (GtkCellRenderer *c) { rd (c)->kind = R_COMBO; }

static GType stock_type (GType parent, const char *name, void (*ci) (GtkCellRendererClass *), void (*ii) (GtkCellRenderer *))
{
  return g_type_register_static_simple (parent, g_intern_static_string (name), sizeof (GtkCellRendererClass),
                                        (GClassInitFunc) ci, sizeof (GtkCellRenderer), (GInstanceInitFunc) ii, (GTypeFlags) 0);
}

extern "C" {
GType gtk_cell_renderer_text_get_type (void) { static GType t = stock_type (GTK_TYPE_CELL_RENDERER, "GtkCellRendererText", text_class_init, text_init); return t; }
GType gtk_cell_renderer_toggle_get_type (void) { static GType t = stock_type (GTK_TYPE_CELL_RENDERER, "GtkCellRendererToggle", toggle_class_init, toggle_init); return t; }
GType gtk_cell_renderer_pixbuf_get_type (void) { static GType t = stock_type (GTK_TYPE_CELL_RENDERER, "GtkCellRendererPixbuf", pixbuf_class_init, pixbuf_init); return t; }
GType gtk_cell_renderer_progress_get_type (void) { static GType t = stock_type (GTK_TYPE_CELL_RENDERER, "GtkCellRendererProgress", progress_class_init, progress_init); return t; }
GType gtk_cell_renderer_spin_get_type (void) { static GType t = stock_type (GTK_TYPE_CELL_RENDERER_TEXT, "GtkCellRendererSpin", spin_class_init, spin_init); return t; }
GType gtk_cell_renderer_combo_get_type (void) { static GType t = stock_type (GTK_TYPE_CELL_RENDERER_TEXT, "GtkCellRendererCombo", combo_class_init, combo_init); return t; }
GtkCellRenderer *gtk_cell_renderer_text_new (void) { return (GtkCellRenderer *) g_object_new (GTK_TYPE_CELL_RENDERER_TEXT, nullptr); }
GtkCellRenderer *gtk_cell_renderer_toggle_new (void) { return (GtkCellRenderer *) g_object_new (GTK_TYPE_CELL_RENDERER_TOGGLE, nullptr); }
GtkCellRenderer *gtk_cell_renderer_pixbuf_new (void) { return (GtkCellRenderer *) g_object_new (GTK_TYPE_CELL_RENDERER_PIXBUF, nullptr); }
GtkCellRenderer *gtk_cell_renderer_progress_new (void) { return (GtkCellRenderer *) g_object_new (GTK_TYPE_CELL_RENDERER_PROGRESS, nullptr); }
GtkCellRenderer *gtk_cell_renderer_spin_new (void) { return (GtkCellRenderer *) g_object_new (GTK_TYPE_CELL_RENDERER_SPIN, nullptr); }
GType gtk_cell_renderer_accel_get_type (void) { static GType t = stock_type (GTK_TYPE_CELL_RENDERER_TEXT, "GtkCellRendererAccel", accel_class_init, accel_init); return t; }
GtkCellRenderer *gtk_cell_renderer_accel_new (void) { return (GtkCellRenderer *) g_object_new (gtk_cell_renderer_accel_get_type (), nullptr); }
GtkCellRenderer *gtk_cell_renderer_combo_new (void) { return (GtkCellRenderer *) g_object_new (GTK_TYPE_CELL_RENDERER_COMBO, nullptr); }
void gtk_cell_renderer_toggle_set_radio (GtkCellRendererToggle *t, gboolean radio) { rd (t)->radio = radio; }
gboolean gtk_cell_renderer_toggle_get_radio (GtkCellRendererToggle *t) { return rd (t)->radio; }
void gtk_cell_renderer_toggle_set_active (GtkCellRendererToggle *t, gboolean setting) { rd (t)->active = setting; }
gboolean gtk_cell_renderer_toggle_get_active (GtkCellRendererToggle *t) { return rd (t)->active; }
void gtk_cell_renderer_toggle_set_activatable (GtkCellRendererToggle *t, gboolean setting) { rd (t)->activatable = setting; }
gboolean gtk_cell_renderer_toggle_get_activatable (GtkCellRendererToggle *t) { return rd (t)->activatable; }
void gtk_cell_renderer_text_set_fixed_height_from_font (GtkCellRendererText *c, gint rows)
{
  if (rows < 0) { c->height = -1; return; }
  QFontMetrics fm (cell_font (c, nullptr));
  c->height = fm.lineSpacing () * qMax (1, rows) + 2 * c->ypad;
}

void gtk_cell_renderer_set_alignment (GtkCellRenderer *c, gfloat xalign, gfloat yalign) { c->xalign = xalign; c->yalign = yalign; }
void gtk_cell_renderer_get_alignment (GtkCellRenderer *c, gfloat *xalign, gfloat *yalign) { if (xalign) *xalign = c->xalign; if (yalign) *yalign = c->yalign; }
void gtk_cell_renderer_set_padding (GtkCellRenderer *c, gint xpad, gint ypad) { c->xpad = xpad; c->ypad = ypad; }
void gtk_cell_renderer_get_padding (GtkCellRenderer *c, gint *xpad, gint *ypad) { if (xpad) *xpad = c->xpad; if (ypad) *ypad = c->ypad; }
void gtk_cell_renderer_set_visible (GtkCellRenderer *c, gboolean visible) { c->visible = visible; }
gboolean gtk_cell_renderer_get_visible (GtkCellRenderer *c) { return c->visible; }
void gtk_cell_renderer_set_sensitive (GtkCellRenderer *c, gboolean sensitive) { c->sensitive = sensitive; }
gboolean gtk_cell_renderer_get_sensitive (GtkCellRenderer *c) { return c->sensitive; }
void gtk_cell_renderer_set_fixed_size (GtkCellRenderer *c, gint width, gint height) { c->width = width; c->height = height; }
void gtk_cell_renderer_get_fixed_size (GtkCellRenderer *c, gint *width, gint *height) { if (width) *width = c->width; if (height) *height = c->height; }
gboolean gtk_cell_renderer_is_activatable (GtkCellRenderer *c) { return c->visible && c->mode == GTK_CELL_RENDERER_MODE_ACTIVATABLE; }

GtkSizeRequestMode gtk_cell_renderer_get_request_mode (GtkCellRenderer *c)
{
  GtkCellRendererClass *k = GTK_CELL_RENDERER_GET_CLASS (c);
  return k->get_request_mode ? k->get_request_mode (c) : GTK_SIZE_REQUEST_HEIGHT_FOR_WIDTH;
}
void gtk_cell_renderer_get_preferred_width (GtkCellRenderer *c, GtkWidget *w, gint *min, gint *nat)
{
  gint a = 0, b = 0;
  GTK_CELL_RENDERER_GET_CLASS (c)->get_preferred_width (c, w, &a, &b);
  if (min) *min = a;
  if (nat) *nat = qMax (a, b);
}
void gtk_cell_renderer_get_preferred_height (GtkCellRenderer *c, GtkWidget *w, gint *min, gint *nat)
{
  gint a = 0, b = 0;
  GTK_CELL_RENDERER_GET_CLASS (c)->get_preferred_height (c, w, &a, &b);
  if (min) *min = a;
  if (nat) *nat = qMax (a, b);
}
void gtk_cell_renderer_get_preferred_height_for_width (GtkCellRenderer *c, GtkWidget *w, gint width, gint *min, gint *nat)
{
  gint a = 0, b = 0;
  GTK_CELL_RENDERER_GET_CLASS (c)->get_preferred_height_for_width (c, w, width, &a, &b);
  if (min) *min = a;
  if (nat) *nat = qMax (a, b);
}
void gtk_cell_renderer_get_preferred_width_for_height (GtkCellRenderer *c, GtkWidget *w, gint height, gint *min, gint *nat)
{
  gint a = 0, b = 0;
  GTK_CELL_RENDERER_GET_CLASS (c)->get_preferred_width_for_height (c, w, height, &a, &b);
  if (min) *min = a;
  if (nat) *nat = qMax (a, b);
}
void gtk_cell_renderer_get_preferred_size (GtkCellRenderer *c, GtkWidget *w, GtkRequisition *min, GtkRequisition *nat)
{
  gint minw, natw, minh, nath;
  gtk_cell_renderer_get_preferred_width (c, w, &minw, &natw);
  gtk_cell_renderer_get_preferred_height_for_width (c, w, natw, &minh, &nath);
  if (min) { min->width = minw; min->height = minh; }
  if (nat) { nat->width = natw; nat->height = nath; }
}

void gtk_cell_renderer_get_size (GtkCellRenderer *c, GtkWidget *w, const GdkRectangle *area, gint *x_off, gint *y_off, gint *width,
                                 gint *height)
{
  GtkCellRendererClass *k = GTK_CELL_RENDERER_GET_CLASS (c);
  if (k->get_size) { k->get_size (c, w, area, x_off, y_off, width, height); return; }
  GtkRequisition nat;
  gtk_cell_renderer_get_preferred_size (c, w, nullptr, &nat);
  if (width) *width = nat.width;
  if (height) *height = nat.height;
  if (x_off) *x_off = area ? qMax (0, qRound (c->xalign * (area->width - nat.width))) : 0;
  if (y_off) *y_off = area ? qMax (0, qRound (c->yalign * (area->height - nat.height))) : 0;
}

void gtk_cell_renderer_get_aligned_area (GtkCellRenderer *c, GtkWidget *w, GtkCellRendererState flags, const GdkRectangle *area,
                                         GdkRectangle *aligned)
{
  GtkCellRendererClass *k = GTK_CELL_RENDERER_GET_CLASS (c);
  if (k->get_aligned_area) { k->get_aligned_area (c, w, flags, area, aligned); return; }
  gint x = 0, y = 0, wd = 0, h = 0;
  gtk_cell_renderer_get_size (c, w, area, &x, &y, &wd, &h);
  aligned->x = area->x + x;
  aligned->y = area->y + y;
  aligned->width = qMin (wd, area->width - x);
  aligned->height = qMin (h, area->height - y);
}

void gtk_cell_renderer_render (GtkCellRenderer *c, cairo_t *cr, GtkWidget *w, const GdkRectangle *bg, const GdkRectangle *area,
                               GtkCellRendererState flags)
{
  if (c->cell_background_set && !rd (c)->background.isEmpty () && bg) {
    QColor col (rd (c)->background);
    cairo_save (cr);
    cairo_set_source_rgba (cr, col.redF (), col.greenF (), col.blueF (), col.alphaF ());
    cairo_rectangle (cr, bg->x, bg->y, bg->width, bg->height);
    cairo_fill (cr);
    cairo_restore (cr);
  }
  call_render (c, cr, w, bg, area, flags);
}

void gtkqt_cell_renderer_render2 (GtkCellRenderer *c, GdkDrawable *window, GtkWidget *w, GdkRectangle *bg, GdkRectangle *area,
                                  GdkRectangle *expose, GtkCellRendererState flags)
{
  GtkCellRendererClass *k = GTK_CELL_RENDERER_GET_CLASS (c);
  if (!k->render || builtin_renders (c)) {
    cairo_t *cr = gdk_cairo_create (window);
    gtk_cell_renderer_render (c, cr, w, bg, area, flags);
    cairo_destroy (cr);
    return;
  }
  ((Render2Func) (gpointer) k->render) (c, window, w, bg, area, expose, flags);
}

gboolean gtk_cell_renderer_activate (GtkCellRenderer *c, GdkEvent *event, GtkWidget *w, const gchar *path, const GdkRectangle *bg,
                                     const GdkRectangle *area, GtkCellRendererState flags)
{
  GtkCellRendererClass *k = GTK_CELL_RENDERER_GET_CLASS (c);
  if (rd (c)->kind == R_TOGGLE && rd (c)->activatable) { g_signal_emit_by_name (c, "toggled", path); return TRUE; }
  return k->activate && c->mode == GTK_CELL_RENDERER_MODE_ACTIVATABLE ? k->activate (c, event, w, path, bg, area, flags) : FALSE;
}

void gtk_cell_renderer_stop_editing (GtkCellRenderer *c, gboolean canceled)
{
  if (!c->editing) return;
  c->editing = FALSE;
  if (canceled) g_signal_emit_by_name (c, "editing-canceled");
}

GtkStateFlags gtk_cell_renderer_get_state (GtkCellRenderer *c, GtkWidget *w, GtkCellRendererState cell_state)
{
  guint f = 0;
  if (!c->sensitive || (w && !gtk_widget_is_sensitive (w)) || (cell_state & GTK_CELL_RENDERER_INSENSITIVE)) f |= GTK_STATE_FLAG_INSENSITIVE;
  if (cell_state & GTK_CELL_RENDERER_SELECTED) f |= GTK_STATE_FLAG_SELECTED;
  if (cell_state & GTK_CELL_RENDERER_PRELIT) f |= GTK_STATE_FLAG_PRELIGHT;
  if (cell_state & GTK_CELL_RENDERER_FOCUSED) f |= GTK_STATE_FLAG_FOCUSED;
  return (GtkStateFlags) f;
}
}

/* A column's list of cells with their attribute mappings (also used by combo boxes). */
struct Cell {
  GtkCellRenderer *renderer;
  bool expand = true;
  bool end = false;   /* packed at the end: laid out from the right */
  QList<QPair<QByteArray, int>> attrs;
  GtkTreeCellDataFunc func = nullptr;
  gpointer func_data = nullptr;
  GDestroyNotify func_destroy = nullptr;
};

/* What the public GTK 2 fields (title, sort_column_id, visible ...) don't hold */
struct ColumnData {
  QString title;
  QList<Cell> cells;
  bool resizable = false;   /* GTK's default: sized to its contents, not by the user */
  GtkTreeViewColumnSizing sizing = GTK_TREE_VIEW_COLUMN_GROW_ONLY;
  GtkWidget *view = nullptr;
};

/* ======================================================================
 * GtkTreeViewColumn
 * ====================================================================== */
typedef struct { GInitiallyUnownedClass parent_class; } GtkTreeViewColumnClass;
static ColumnData *cd (gpointer c) { return static_cast<ColumnData *> (((GtkTreeViewColumn *) c)->gtkqt_priv); }

static void cells_clear (QList<Cell> &cells)
{
  for (Cell &c : cells) {
    if (c.func_destroy) c.func_destroy (c.func_data);
    g_object_unref (c.renderer);
  }
  cells.clear ();
}

G_DEFINE_TYPE (GtkTreeViewColumn, gtk_tree_view_column, G_TYPE_INITIALLY_UNOWNED)
static void column_sort_clicked (GtkTreeViewColumn *c);
static void gtk_tree_view_column_init (GtkTreeViewColumn *c)
{
  c->gtkqt_priv = new ColumnData;
  c->visible = 1;
  c->resizable = 0;
  c->sort_column_id = -1;
  c->fixed_width = c->min_width = c->max_width = -1;
  c->column_type = GTK_TREE_VIEW_COLUMN_GROW_ONLY;
  /* the header "button": the column's header section, as a widget programs
   * connect "clicked" and "size-allocate" to; it has no Qt widget of its own */
  c->button = gtk_button_new ();
  g_object_ref_sink (c->button);
  g_signal_connect_swapped (c->button, "clicked", G_CALLBACK (gtk_tree_view_column_clicked), c);
}
static void column_dispose (GObject *o)
{
  auto *c = (GtkTreeViewColumn *) o;
  if (c->button) { gtk_widget_destroy (c->button); g_object_unref (c->button); c->button = nullptr; }
  if (c->child) { g_object_unref (c->child); c->child = nullptr; }
  G_OBJECT_CLASS (gtk_tree_view_column_parent_class)->dispose (o);
}
static void column_finalize (GObject *o)
{
  cells_clear (cd (o)->cells);
  delete cd (o);
  g_free (((GtkTreeViewColumn *) o)->title);
  g_list_free (((GtkTreeViewColumn *) o)->cell_list);
  G_OBJECT_CLASS (gtk_tree_view_column_parent_class)->finalize (o);
}
static void gtk_tree_view_column_class_init (GtkTreeViewColumnClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = column_finalize;
  G_OBJECT_CLASS (klass)->dispose = column_dispose;
  /* GTK sorts from a handler of "clicked", after the program's own */
  g_signal_new_class_handler ("clicked", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_CALLBACK (column_sort_clicked),
                              nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_string ("title", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_title ((GtkTreeViewColumn *) o, g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("expand", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_expand ((GtkTreeViewColumn *) o, g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("resizable", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_resizable ((GtkTreeViewColumn *) o, g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("sizing", nullptr, nullptr, gtk_tree_view_column_sizing_get_type (), GTK_TREE_VIEW_COLUMN_GROW_ONLY, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_sizing ((GtkTreeViewColumn *) o, (GtkTreeViewColumnSizing) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, ((GtkTreeViewColumn *) o)->column_type); });
  gtkqt_prop (klass, g_param_spec_int ("fixed-width", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_fixed_width ((GtkTreeViewColumn *) o, g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, ((GtkTreeViewColumn *) o)->fixed_width); });
  gtkqt_prop (klass, g_param_spec_int ("min-width", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_min_width ((GtkTreeViewColumn *) o, g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("max-width", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_max_width ((GtkTreeViewColumn *) o, g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("visible", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_visible ((GtkTreeViewColumn *) o, g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ((GtkTreeViewColumn *) o)->visible); });
  gtkqt_prop (klass, g_param_spec_boolean ("clickable", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_clickable ((GtkTreeViewColumn *) o, g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("reorderable", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_reorderable ((GtkTreeViewColumn *) o, g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("sort-indicator", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_sort_indicator ((GtkTreeViewColumn *) o, g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_float ("alignment", nullptr, nullptr, 0, 1, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_alignment ((GtkTreeViewColumn *) o, g_value_get_float (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("spacing", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_spacing ((GtkTreeViewColumn *) o, g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_object ("widget", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_widget ((GtkTreeViewColumn *) o, (GtkWidget *) g_value_get_object (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("sort-column-id", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_column_set_sort_column_id ((GtkTreeViewColumn *) o, g_value_get_int (v)); }, nullptr);
}

/* ======================================================================
 * The Qt adapter
 * ====================================================================== */
/* The view's own tree of the model's rows, kept in step by the model's
 * signals, as GtkTreeView keeps one: Qt's indexes point at its nodes, and
 * the model is asked for the values of a node through its path (or the
 * iter it gave, when its iters persist). */
struct MNode {
  MNode *parent = nullptr;
  QList<MNode *> children;
  int row = 0;
  GtkTreeIter iter {};
  bool has_iter = false;
  ~MNode () { qDeleteAll (children); }
};

class GtkQtItemModel : public QAbstractItemModel {
public:
  int inserting = 0;   /* inside a row insertion: the selection follows its rows, no "changed" */
  int removing = 0;    /* inside a removal: "changed" waits until the row is gone, as GTK's */
  QList<std::function<void ()>> after_removal;
  GtkTreeModel *model;
  MNode root;
  bool persist = false;
  gulong handlers[5] = {};
  std::function<QList<GObject *> ()> columns;   /* GtkTreeViewColumn* list, or a single pseudo column */
  std::function<QList<Cell> *(GObject *)> cells_of;
  std::function<bool (GtkTreeIter *)> is_separator;   /* row separator function */

  bool separator_row (const QModelIndex &i) const
  {
    GtkTreeIter it;
    return is_separator && iter_of (node (i), &it) && is_separator (&it);
  }

  GtkQtItemModel (GtkTreeModel *m) : model ((GtkTreeModel *) g_object_ref (m))
  {
    persist = gtk_tree_model_get_flags (m) & GTK_TREE_MODEL_ITERS_PERSIST;
    handlers[0] = g_signal_connect (m, "row-inserted", G_CALLBACK (on_inserted), this);
    handlers[1] = g_signal_connect (m, "row-deleted", G_CALLBACK (on_deleted), this);
    handlers[2] = g_signal_connect (m, "row-changed", G_CALLBACK (on_changed), this);
    handlers[3] = g_signal_connect (m, "row-has-child-toggled", G_CALLBACK (on_child_toggled), this);
    handlers[4] = g_signal_connect (m, "rows-reordered", G_CALLBACK (on_reordered), this);
    build (&root, nullptr);
  }
  ~GtkQtItemModel () override { release (); }
  void release ()
  {
    if (!model) return;
    for (gulong h : handlers) if (h) g_signal_handler_disconnect (model, h);
    g_object_unref (model);
    model = nullptr;
  }

  /* ---------- the mirror tree ---------- */
  void build (MNode *n, GtkTreeIter *parent)
  {
    GtkTreeIter it;
    if (!gtk_tree_model_iter_children (model, &it, parent)) return;
    do {
      auto *c = new MNode;
      c->parent = n;
      c->row = n->children.size ();
      if (persist) { c->iter = it; c->has_iter = true; }
      n->children << c;
      if (gtk_tree_model_iter_has_child (model, &it)) { GtkTreeIter ci = it; build (c, &ci); }
    } while (gtk_tree_model_iter_next (model, &it));
  }
  static void renumber (MNode *parent, int from = 0)
  {
    for (int i = from; i < parent->children.size (); i++) parent->children[i]->row = i;
  }
  GtkTreePath *path_of (MNode *n) const
  {
    GtkTreePath *p = gtk_tree_path_new ();
    for (MNode *x = n; x && x->parent; x = x->parent) gtk_tree_path_prepend_index (p, x->row);
    return p;
  }
  MNode *node_at (GtkTreePath *p) const
  {
    if (!p) return nullptr;
    int depth = gtk_tree_path_get_depth (p);
    gint *idx = gtk_tree_path_get_indices (p);
    const MNode *n = &root;
    for (int k = 0; k < depth; k++) {
      if (idx[k] < 0 || idx[k] >= n->children.size ()) return nullptr;
      n = n->children[idx[k]];
    }
    return n == &root ? nullptr : const_cast<MNode *> (n);
  }
  /* the node of a model iter */
  MNode *node_of_iter (GtkTreeIter *it) const
  {
    if (!model || !it) return nullptr;
    GtkTreePath *p = gtk_tree_model_get_path (model, it);
    MNode *n = node_at (p);
    gtk_tree_path_free (p);
    return n;
  }
  bool iter_of (MNode *n, GtkTreeIter *it) const
  {
    if (!model || !n || n == &root) return false;
    if (n->has_iter) { *it = n->iter; return true; }
    GtkTreePath *p = path_of (n);
    bool ok = gtk_tree_model_get_iter (model, it, p);
    gtk_tree_path_free (p);
    return ok;
  }
  MNode *node (const QModelIndex &i) const { return i.isValid () ? static_cast<MNode *> (i.internalPointer ()) : const_cast<MNode *> (&root); }
  QModelIndex index_of (MNode *n, int col = 0) const
  {
    if (!n || n == &root) return QModelIndex ();
    return createIndex (n->row, col, n);
  }

  /* ---------- the model's signals ---------- */
  static MNode *parent_node (GtkQtItemModel *a, GtkTreePath *path)
  {
    if (gtk_tree_path_get_depth (path) <= 1) return &a->root;
    GtkTreePath *pp = gtk_tree_path_copy (path);
    gtk_tree_path_up (pp);
    MNode *n = a->node_at (pp);
    gtk_tree_path_free (pp);
    return n;
  }
  static void on_inserted (GtkTreeModel *m, GtkTreePath *path, GtkTreeIter *iter, gpointer data)
  {
    auto *a = static_cast<GtkQtItemModel *> (data);
    /* the model may have changed again before this handler ran (GIMP's
     * int store drops its "(Empty)" row in its own row-inserted handler,
     * which runs first): where iters persist, the row's path now */
    GtkTreePath *now = a->persist ? gtk_tree_model_get_path (m, iter) : nullptr;
    if (now) path = now;
    struct FreePath { GtkTreePath *p; ~FreePath () { if (p) gtk_tree_path_free (p); } } free_now { now };
    MNode *parent = parent_node (a, path);
    if (!parent) return;
    GtkTreeIter pit;
    bool has_parent = parent != &a->root && a->iter_of (parent, &pit);
    /* the parent's rows were read already (it was built after the insert) */
    if (parent->children.size () >= gtk_tree_model_iter_n_children (m, has_parent ? &pit : nullptr)) return;
    int pos = gtk_tree_path_get_indices (path)[gtk_tree_path_get_depth (path) - 1];
    if (pos < 0 || pos > parent->children.size ()) return;
    a->inserting++;
    a->beginInsertRows (a->index_of (parent), pos, pos);
    auto *n = new MNode;
    n->parent = parent;
    if (a->persist) { n->iter = *iter; n->has_iter = true; }
    parent->children.insert (pos, n);
    renumber (parent, pos);
    if (gtk_tree_model_iter_has_child (m, iter)) { GtkTreeIter c = *iter; a->build (n, &c); }
    a->endInsertRows ();
    a->inserting--;
  }
  static void on_deleted (GtkTreeModel *, GtkTreePath *path, gpointer data)
  {
    auto *a = static_cast<GtkQtItemModel *> (data);
    MNode *n = a->node_at (path);
    if (!n) return;
    MNode *parent = n->parent;
    int pos = n->row;
    a->removing++;
    a->beginRemoveRows (a->index_of (parent), pos, pos);
    parent->children.removeAt (pos);
    delete n;
    renumber (parent, pos);
    a->endRemoveRows ();
    a->removing--;
    if (!a->removing && !a->after_removal.isEmpty ()) {
      auto todo = a->after_removal;
      a->after_removal.clear ();
      for (auto &f : todo) f ();
    }
  }
  static void on_changed (GtkTreeModel *, GtkTreePath *path, GtkTreeIter *iter, gpointer data)
  {
    auto *a = static_cast<GtkQtItemModel *> (data);
    MNode *n = a->node_at (path);
    if (!n) return;
    if (a->persist) { n->iter = *iter; n->has_iter = true; }
    Q_EMIT a->dataChanged (a->index_of (n, 0), a->index_of (n, a->columnCount (QModelIndex ()) - 1));
  }
  static void on_child_toggled (GtkTreeModel *m, GtkTreePath *path, GtkTreeIter *iter, gpointer data)
  {
    auto *a = static_cast<GtkQtItemModel *> (data);
    MNode *n = a->node_at (path);
    if (!n) return;
    bool has = gtk_tree_model_iter_has_child (m, iter);
    if (has && n->children.isEmpty ()) {
      int count = gtk_tree_model_iter_n_children (m, iter);
      if (count <= 0) return;
      a->beginInsertRows (a->index_of (n), 0, count - 1);
      GtkTreeIter c = *iter;
      a->build (n, &c);
      a->endInsertRows ();
    } else if (!has && !n->children.isEmpty ()) {
      a->beginRemoveRows (a->index_of (n), 0, n->children.size () - 1);
      qDeleteAll (n->children);
      n->children.clear ();
      a->endRemoveRows ();
    }
  }
  static void on_reordered (GtkTreeModel *, GtkTreePath *path, GtkTreeIter *, gint *order, gpointer data)
  {
    auto *a = static_cast<GtkQtItemModel *> (data);
    MNode *n = gtk_tree_path_get_depth (path) == 0 ? &a->root : a->node_at (path);
    if (!n || !order) return;
    QList<MNode *> old = n->children, now;
    for (int i = 0; i < old.size (); i++) {
      if (order[i] < 0 || order[i] >= old.size ()) return;
      now << old[order[i]];
    }
    QList<QPersistentModelIndex> parents;
    if (n != &a->root) parents << QPersistentModelIndex (a->index_of (n));
    Q_EMIT a->layoutAboutToBeChanged (parents, QAbstractItemModel::VerticalSortHint);
    n->children = now;
    renumber (n);
    for (const QModelIndex &pi : a->persistentIndexList ()) {
      auto *x = static_cast<MNode *> (pi.internalPointer ());
      if (x && x->parent == n) a->changePersistentIndex (pi, a->createIndex (x->row, pi.column (), x));
    }
    Q_EMIT a->layoutChanged (parents, QAbstractItemModel::VerticalSortHint);
  }

  QModelIndex index (int r, int c, const QModelIndex &parent) const override
  {
    MNode *p = node (parent);
    if (r < 0 || r >= p->children.size () || c < 0 || c >= columnCount (parent)) return QModelIndex ();
    return createIndex (r, c, p->children[r]);
  }
  QModelIndex parent (const QModelIndex &i) const override
  {
    if (!i.isValid ()) return QModelIndex ();
    return index_of (node (i)->parent);
  }
  int rowCount (const QModelIndex &parent) const override
  {
    if (parent.column () > 0 || !model) return 0;
    return node (parent)->children.size ();
  }
  int columnCount (const QModelIndex &) const override { return qMax (1, (int) columns ().size ()); }

  /* GTK cell rendering protocol: attributes -> renderer properties -> data func */
  void prepare (GObject *column, Cell &c, GtkTreeIter *it) const
  {
    for (auto &a : c.attrs) {
      GParamSpec *ps = g_object_class_find_property (G_OBJECT_GET_CLASS (c.renderer), a.first.constData ());
      if (!ps || a.second < 0) continue;
      GValue mv = G_VALUE_INIT;
      gtk_tree_model_get_value (model, it, a.second, &mv);
      if (!G_IS_VALUE (&mv)) continue;
      GValue v = G_VALUE_INIT;
      g_value_init (&v, ps->value_type);
      if (g_value_type_transformable (G_VALUE_TYPE (&mv), ps->value_type)) {
        g_value_transform (&mv, &v);
        g_object_set_property (G_OBJECT (c.renderer), a.first.constData (), &v);
      }
      g_value_unset (&v);
      g_value_unset (&mv);
    }
    if (c.func) c.func ((GtkTreeViewColumn *) column, c.renderer, model, it, c.func_data);
  }
  /* the cells of column col prepared for row i */
  QList<Cell> *prepared (const QModelIndex &i, GObject **column = nullptr) const
  {
    QList<GObject *> cols = columns ();
    if (!model || i.column () >= cols.size ()) return nullptr;
    QList<Cell> *cells = cells_of (cols[i.column ()]);
    GtkTreeIter it;
    if (!cells || !iter_of (node (i), &it)) return nullptr;
    for (Cell &c : *cells) prepare (cols[i.column ()], c, &it);
    if (column) *column = cols[i.column ()];
    return cells;
  }

  QVariant data (const QModelIndex &i, int role) const override
  {
    if (!i.isValid ()) return QVariant ();
    if (is_separator && (role == Qt::AccessibleDescriptionRole || role == Qt::DisplayRole) && separator_row (i))
      return role == Qt::AccessibleDescriptionRole ? QVariant (QStringLiteral ("separator")) : QVariant ();
    QList<Cell> *cells = prepared (i);
    if (!cells) return QVariant ();
    QVariant out;
    QStringList texts;
    for (Cell &c : *cells) {
      RendererData *d = rd (c.renderer);
      if (!c.renderer->visible) continue;
      switch (d->kind) {
      case R_TOGGLE:
        if (role == Qt::CheckStateRole) out = d->active ? Qt::Checked : Qt::Unchecked;
        break;
      case R_PIXBUF:
        if (role == Qt::DecorationRole) {
          if (d->pixbuf) out = QPixmap::fromImage (gtkqt_pixbuf_image (d->pixbuf));
          /* at the renderer's stock-size, as GTK draws it */
          else if (!d->icon_name.isEmpty ()) out = cell_pixmap (c.renderer, nullptr);
        }
        break;
      case R_PROGRESS:
        if (role == Qt::UserRole + 1) out = d->value;
        if (role == Qt::DisplayRole) texts << (d->text_null ? QStringLiteral ("%1 %").arg (d->value) : d->text);
        break;
      default:
        if (role == Qt::DisplayRole || role == Qt::EditRole) {
          QString t = d->text;
          if (t.isEmpty () && !d->markup.isEmpty ())
            t = QTextDocumentFragment::fromHtml (gtkqt_markup_to_html (d->markup.toUtf8 ().constData ())).toPlainText ();
          texts << t;
        }
        if (role == Qt::ForegroundRole && !d->foreground.isEmpty ()) out = QBrush (QColor (d->foreground));
        if (role == Qt::BackgroundRole && c.renderer->cell_background_set && !d->background.isEmpty ()) out = QBrush (QColor (d->background));
        if (role == Qt::FontRole && (d->weight != 400 || d->scale != 1.0 || !d->font.isEmpty () || d->size_points > 0))
          out = cell_font (c.renderer, nullptr);
        else if (role == Qt::FontRole && d->markup.contains ("<b>")) { QFont f; f.setBold (true); out = f; }
        if (role == Qt::TextAlignmentRole && !out.isValid ()) out = int ((c.renderer->xalign > 0.75 ? Qt::AlignRight : c.renderer->xalign > 0.25 ? Qt::AlignHCenter : Qt::AlignLeft) | Qt::AlignVCenter);
        break;
      }
    }
    if ((role == Qt::DisplayRole || role == Qt::EditRole) && !texts.isEmpty ()) return texts.join (' ');
    return out;
  }

  Qt::ItemFlags flags (const QModelIndex &i) const override
  {
    if (!i.isValid ()) return Qt::NoItemFlags;
    if (separator_row (i)) return Qt::NoItemFlags;
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (QList<Cell> *cells = prepared (i))
        for (Cell &c : *cells) {
          if (rd (c.renderer)->kind == R_TOGGLE && rd (c.renderer)->activatable) f |= Qt::ItemIsUserCheckable;
          if (rd (c.renderer)->kind == R_TEXT && rd (c.renderer)->editable) f |= Qt::ItemIsEditable;
        }
    return f;
  }

  bool setData (const QModelIndex &i, const QVariant &v, int role) override
  {
    /* GTK never edits the model behind your back: it emits "edited"/"toggled"
     * on the renderer and the program updates the store. */
    QList<GObject *> cols = columns ();
    if (!i.isValid () || i.column () >= cols.size ()) return false;
    QList<Cell> *cells = cells_of (cols[i.column ()]);
    if (!cells) return false;
    GtkTreePath *p = path_of (node (i));
    gchar *ps = gtk_tree_path_to_string (p);
    gtk_tree_path_free (p);
    GtkQtEmitGuard guard;
    for (Cell &c : *cells) {
      if (role == Qt::CheckStateRole && rd (c.renderer)->kind == R_TOGGLE) g_signal_emit_by_name (c.renderer, "toggled", ps);
      if (role == Qt::EditRole && rd (c.renderer)->kind == R_TEXT)
        g_signal_emit_by_name (c.renderer, "edited", ps, v.toString ().toUtf8 ().constData ());
    }
    g_free (ps);
    return false;
  }

  QVariant headerData (int section, Qt::Orientation o, int role) const override
  {
    QList<GObject *> cols = columns ();
    if (o != Qt::Horizontal || section >= cols.size () || !GTK_IS_TREE_VIEW_COLUMN (cols[section])) return QVariant ();
    auto *c = (GtkTreeViewColumn *) cols[section];
    /* a header widget set with gtk_tree_view_column_set_widget: its image or text */
    QLabel *child = c->child ? qobject_cast<QLabel *> (gtkqt_qw (c->child)) : nullptr;
    switch (role) {
    case Qt::DisplayRole:
      if (c->child) return child && GTK_IS_LABEL (c->child) ? QVariant (child->text ()) : QVariant ();
      return cd (c)->title;
    case Qt::DecorationRole:
      if (child && GTK_IS_IMAGE (c->child)) {
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
        QPixmap pm = child->pixmap ();
#else
        QPixmap pm = child->pixmap () ? *child->pixmap () : QPixmap ();
#endif
        if (!pm.isNull ()) return pm;
      }
      return QVariant ();
    case Qt::TextAlignmentRole:
      return int ((c->xalign >= 0.66 ? Qt::AlignRight : c->xalign >= 0.33 ? Qt::AlignHCenter : Qt::AlignLeft) | Qt::AlignVCenter);
    default:
      return QVariant ();
    }
  }

  void reset () { beginResetModel (); endResetModel (); }
  void detach ()
  {
    beginResetModel ();
    release ();
    qDeleteAll (root.children);
    root.children.clear ();
    endResetModel ();
  }
};

/* ======================================================================
 * Column API
 * ====================================================================== */
static void column_changed (GtkTreeViewColumn *col);

static void cells_add_attributes (QList<Cell> &cells, GtkCellRenderer *cell, va_list ap)
{
  for (Cell &c : cells) {
    if (c.renderer != cell) continue;
    for (const char *attr = va_arg (ap, const char *); attr; attr = va_arg (ap, const char *))
      c.attrs << qMakePair (QByteArray (attr), va_arg (ap, gint));
  }
}

static void cells_pack (QList<Cell> &cells, GtkCellRenderer *cell, bool expand = true, bool end = false)
{
  g_object_ref_sink (cell);
  Cell c;
  c.renderer = cell;
  c.expand = expand;
  c.end = end;
  cells << c;
}

extern "C" {

GtkTreeViewColumn *gtk_tree_view_column_new (void) { return (GtkTreeViewColumn *) g_object_new (GTK_TYPE_TREE_VIEW_COLUMN, nullptr); }

GtkTreeViewColumn *gtk_tree_view_column_new_with_attributes (const gchar *title, GtkCellRenderer *cell, ...)
{
  GtkTreeViewColumn *c = gtk_tree_view_column_new ();
  gtk_tree_view_column_set_title (c, title);
  cells_pack (cd (c)->cells, cell);
  va_list ap;
  va_start (ap, cell);
  cells_add_attributes (cd (c)->cells, cell, ap);
  va_end (ap);
  return c;
}

void gtk_tree_view_column_pack_start (GtkTreeViewColumn *c, GtkCellRenderer *cell, gboolean expand) { cells_pack (cd (c)->cells, cell, expand); column_changed (c); }
void gtk_tree_view_column_pack_end (GtkTreeViewColumn *c, GtkCellRenderer *cell, gboolean expand) { cells_pack (cd (c)->cells, cell, expand, true); column_changed (c); }

void gtk_tree_view_column_add_attribute (GtkTreeViewColumn *c, GtkCellRenderer *cell, const gchar *attribute, gint column)
{
  for (Cell &x : cd (c)->cells) if (x.renderer == cell) x.attrs << qMakePair (QByteArray (attribute), column);
  column_changed (c);
}

void gtk_tree_view_column_set_attributes (GtkTreeViewColumn *c, GtkCellRenderer *cell, ...)
{
  for (Cell &x : cd (c)->cells) if (x.renderer == cell) x.attrs.clear ();
  va_list ap;
  va_start (ap, cell);
  cells_add_attributes (cd (c)->cells, cell, ap);
  va_end (ap);
  column_changed (c);
}

void gtk_tree_view_column_set_cell_data_func (GtkTreeViewColumn *c, GtkCellRenderer *cell, GtkTreeCellDataFunc func,
                                              gpointer func_data, GDestroyNotify destroy)
{
  for (Cell &x : cd (c)->cells)
    if (x.renderer == cell) {
      if (x.func_destroy) x.func_destroy (x.func_data);
      x.func = func; x.func_data = func_data; x.func_destroy = destroy;
    }
  column_changed (c);
}

void gtk_tree_view_column_set_title (GtkTreeViewColumn *c, const gchar *title)
{
  cd (c)->title = gtkqt_str (title);
  g_free (c->title);
  c->title = g_strdup (title);
  column_changed (c);
}
const gchar *gtk_tree_view_column_get_title (GtkTreeViewColumn *c) { return c->title; }
void gtk_tree_view_column_set_sort_column_id (GtkTreeViewColumn *c, gint id)
{
  c->sort_column_id = id;
  if (id >= 0) c->clickable = TRUE;
  column_changed (c);
}
gint gtk_tree_view_column_get_sort_column_id (GtkTreeViewColumn *c) { return c->sort_column_id; }
void gtk_tree_view_column_set_resizable (GtkTreeViewColumn *c, gboolean v) { c->resizable = cd (c)->resizable = v; column_changed (c); }
gboolean gtk_tree_view_column_get_resizable (GtkTreeViewColumn *c) { return c->resizable; }
void gtk_tree_view_column_set_expand (GtkTreeViewColumn *c, gboolean v) { c->expand = v; column_changed (c); }
gboolean gtk_tree_view_column_get_expand (GtkTreeViewColumn *c) { return c->expand; }
void gtk_tree_view_column_set_fixed_width (GtkTreeViewColumn *c, gint w) { c->fixed_width = w; column_changed (c); }
gint gtk_tree_view_column_get_fixed_width (GtkTreeViewColumn *c) { return c->fixed_width; }
void gtk_tree_view_column_set_min_width (GtkTreeViewColumn *c, gint w) { c->min_width = w; column_changed (c); }
gint gtk_tree_view_column_get_min_width (GtkTreeViewColumn *c) { return c->min_width; }
void gtk_tree_view_column_set_max_width (GtkTreeViewColumn *c, gint w) { c->max_width = w; column_changed (c); }
gint gtk_tree_view_column_get_max_width (GtkTreeViewColumn *c) { return c->max_width; }
gint gtk_tree_view_column_get_width (GtkTreeViewColumn *c) { return c->width; }
void gtk_tree_view_column_set_sizing (GtkTreeViewColumn *c, GtkTreeViewColumnSizing type) { c->column_type = cd (c)->sizing = type; column_changed (c); }
GtkTreeViewColumnSizing gtk_tree_view_column_get_sizing (GtkTreeViewColumn *c) { return c->column_type; }
void gtk_tree_view_column_set_visible (GtkTreeViewColumn *c, gboolean v) { c->visible = v; column_changed (c); }
gboolean gtk_tree_view_column_get_visible (GtkTreeViewColumn *c) { return c->visible; }
void gtk_tree_view_column_set_clickable (GtkTreeViewColumn *c, gboolean v) { c->clickable = v; column_changed (c); }
gboolean gtk_tree_view_column_get_clickable (GtkTreeViewColumn *c) { return c->clickable; }
void gtk_tree_view_column_set_reorderable (GtkTreeViewColumn *c, gboolean v) { c->reorderable = v; }
gboolean gtk_tree_view_column_get_reorderable (GtkTreeViewColumn *c) { return c->reorderable; }
void gtk_tree_view_column_set_alignment (GtkTreeViewColumn *c, gfloat x) { c->xalign = x; column_changed (c); }
gfloat gtk_tree_view_column_get_alignment (GtkTreeViewColumn *c) { return c->xalign; }
void gtk_tree_view_column_set_spacing (GtkTreeViewColumn *c, gint spacing) { c->spacing = spacing; }
gint gtk_tree_view_column_get_spacing (GtkTreeViewColumn *c) { return c->spacing; }
void gtk_tree_view_column_set_sort_indicator (GtkTreeViewColumn *c, gboolean v) { c->show_sort_indicator = v; column_changed (c); }
gboolean gtk_tree_view_column_get_sort_indicator (GtkTreeViewColumn *c) { return c->show_sort_indicator; }
void gtk_tree_view_column_set_sort_order (GtkTreeViewColumn *c, GtkSortType order) { c->sort_order = order; column_changed (c); }
GtkSortType gtk_tree_view_column_get_sort_order (GtkTreeViewColumn *c) { return c->sort_order; }
GtkWidget *gtk_tree_view_column_get_button (GtkTreeViewColumn *c) { return c->button; }
GtkWidget *gtk_tree_view_column_get_tree_view (GtkTreeViewColumn *c) { return c->tree_view; }
GtkWidget *gtk_tree_view_column_get_widget (GtkTreeViewColumn *c) { return c->child; }

/* The header shows the widget's image or text (a QHeaderView section holds no widgets) */
void gtk_tree_view_column_set_widget (GtkTreeViewColumn *c, GtkWidget *widget)
{
  if (widget) g_object_ref_sink (widget);
  if (c->child) g_object_unref (c->child);
  c->child = widget;
  column_changed (c);
}

void gtk_tree_view_column_clear (GtkTreeViewColumn *c) { cells_clear (cd (c)->cells); column_changed (c); }

GList *gtk_tree_view_column_get_cell_renderers (GtkTreeViewColumn *c)
{
  GList *l = nullptr;
  for (const Cell &x : cd (c)->cells) l = g_list_append (l, x.renderer);
  return l;
}

void gtk_tree_view_column_clicked (GtkTreeViewColumn *c) { if (c->clickable) g_signal_emit_by_name (c, "clicked"); }
void gtk_tree_view_column_queue_resize (GtkTreeViewColumn *c) { column_changed (c); }

} /* extern "C" */

/* ======================================================================
 * GtkTreeView
 * ====================================================================== */
struct ViewData {
  GtkTreeModel *model = nullptr;
  QPointer<GtkQtItemModel> adapter;
  QList<GtkTreeViewColumn *> columns;
  GtkTreeSelection *selection = nullptr;
  bool headers_clickable = false;
  GdkWindow *bin_window = nullptr;          /* the viewport, where rows are */
  GtkTreePath *drag_dest = nullptr;
  GtkTreeViewDropPosition drag_pos = GTK_TREE_VIEW_DROP_BEFORE;
  GtkTreeViewGridLines grid_lines = GTK_TREE_VIEW_GRID_LINES_NONE;
  GtkTreeViewColumnDropFunc column_drop = nullptr;
  gpointer column_drop_data = nullptr;
  GDestroyNotify column_drop_destroy = nullptr;
  GtkTreeViewColumn *expander_column = nullptr;
  /* type-ahead search */
  bool enable_search = true;
  int search_column = -1;
  bool search_column_set = false;
  GtkTreeViewSearchEqualFunc search_func = nullptr;
  gpointer search_data = nullptr;
  GDestroyNotify search_destroy = nullptr;
  QString search_text;
  QElapsedTimer search_timer;
  int tooltip_column = -1;
  gulong tooltip_handler = 0;
  GtkTreeViewRowSeparatorFunc separator = nullptr;
  gpointer separator_data = nullptr;
  GDestroyNotify separator_destroy = nullptr;
  ~ViewData ()
  {
    if (drag_dest) gtk_tree_path_free (drag_dest);
    if (column_drop_destroy) column_drop_destroy (column_drop_data);
    if (search_destroy) search_destroy (search_data);
    if (separator_destroy) separator_destroy (separator_data);
  }
};
static ViewData *vd (GtkWidget *w) { return static_cast<ViewData *> (g_object_get_data (G_OBJECT (w), "gtkqt-view")); }

/* Progress cells need painting */
/* the editor of an accelerator cell: the next key combination is the new
 * accelerator, Backspace clears it, Escape cancels (as GTK's) */
class GtkQtAccelEditor : public QLineEdit {
public:
  GtkCellRenderer *renderer;
  QByteArray path;
  GtkQtAccelEditor (QWidget *parent, GtkCellRenderer *r, const QByteArray &p) : QLineEdit (parent), renderer (r), path (p)
  {
    setReadOnly (true);
    setText (gtkqt_api >= 3 ? QStringLiteral ("New accelerator…") : QStringLiteral ("New accelerator..."));
    g_object_ref (renderer);
  }
  ~GtkQtAccelEditor () override { g_object_unref (renderer); }
  bool event (QEvent *e) override
  {
    /* Tab and the like are keys to grab too */
    if (e->type () == QEvent::ShortcutOverride) { e->accept (); return true; }
    return QLineEdit::event (e);
  }
  void keyPressEvent (QKeyEvent *e) override
  {
    int k = e->key ();
    if (k == Qt::Key_Shift || k == Qt::Key_Control || k == Qt::Key_Alt || k == Qt::Key_Meta || k == Qt::Key_AltGr ||
        k == Qt::Key_Super_L || k == Qt::Key_Super_R || k == Qt::Key_CapsLock)
      return;
    Qt::KeyboardModifiers m = e->modifiers () & ~Qt::KeypadModifier;
    QPointer<GtkQtAccelEditor> self (this);
    if (k == Qt::Key_Escape && !m) { finish (); return; }
    if (k == Qt::Key_Backspace && !m) {
      GtkQtEmitGuard guard;
      g_signal_emit_by_name (renderer, "accel-cleared", path.constData ());
      if (self) finish ();
      return;
    }
    guint keyval = gdk_keyval_to_lower (gtkqt_qt_key_to_keyval (k, e->text (), e->modifiers ()));
    auto mods = (GdkModifierType) (gtkqt_qt_mods_to_gdk (m, Qt::NoButton) & gtk_accelerator_get_default_mod_mask ());
    if (!gtk_accelerator_valid (keyval, mods)) { QApplication::beep (); return; }
    GtkQtEmitGuard guard;
    g_signal_emit_by_name (renderer, "accel-edited", path.constData (), keyval, (guint) mods, (guint) e->nativeScanCode ());
    if (self) finish ();
  }
  void finish ()
  {
    /* closing through the delegate: the view ends editing */
    QMetaObject::invokeMethod (this, [this] { clearFocus (); hide (); deleteLater (); }, Qt::QueuedConnection);
  }
};

class GtkQtCellDelegate : public QStyledItemDelegate {
public:
  using QStyledItemDelegate::QStyledItemDelegate;
protected:
  /* GTK 2 draws the selection of a view without keyboard focus in the
   * ACTIVE colours (base[ACTIVE]: Qt's Inactive highlight) */
  void initStyleOption (QStyleOptionViewItem *o, const QModelIndex &i) const override
  {
    QStyledItemDelegate::initStyleOption (o, i);
    if (gtkqt_api <= 2 && o->widget && !o->widget->hasFocus ()) {
      o->state &= ~QStyle::State_Active;
      o->palette.setCurrentColorGroup (QPalette::Inactive);
    }
  }
public:
  QWidget *createEditor (QWidget *parent, const QStyleOptionViewItem &opt, const QModelIndex &i) const override
  {
    auto *a = dynamic_cast<const GtkQtItemModel *> (i.model ());
    if (QList<Cell> *cells = a ? a->prepared (i) : nullptr)
      for (Cell &c : *cells)
        if (g_object_get_data (G_OBJECT (c.renderer), "gtkqt-accel")) {
          GtkTreePath *p = a->path_of (a->node (i));
          gchar *ps = gtk_tree_path_to_string (p);
          gtk_tree_path_free (p);
          auto *ed = new GtkQtAccelEditor (parent, c.renderer, ps);
          g_free (ps);
          return ed;
        }
    return QStyledItemDelegate::createEditor (parent, opt, i);
  }
  void setModelData (QWidget *editor, QAbstractItemModel *model, const QModelIndex &i) const override
  {
    if (dynamic_cast<GtkQtAccelEditor *> (editor)) return;   /* signals already told the program */
    QStyledItemDelegate::setModelData (editor, model, i);
  }
  void paint (QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &i) const override
  {
    if (i.data (Qt::AccessibleDescriptionRole).toString () == QLatin1String ("separator")) {
      p->save ();
      p->setPen (opt.palette.color (QPalette::Mid));
      int y = opt.rect.center ().y ();
      p->drawLine (opt.rect.left (), y, opt.rect.right (), y);
      p->restore ();
      return;
    }
    QStyleOptionViewItem o = opt;
    /* GTK 3 shows the cursor only once the keyboard is used (focus-visible) */
    if (o.widget && !o.widget->window ()->testAttribute (Qt::WA_KeyboardFocusChange)) o.state &= ~QStyle::State_HasFocus;
    if (!paint_by_renderers (p, o, i)) paint_cell (p, o, i);
    paint_marks (p, o, i);
  }

  /* a column with a renderer the program wrote: its cells render
   * themselves on cairo, laid out side by side as GtkTreeViewColumn does */
  static GtkWidget *view_widget (const QStyleOptionViewItem &opt)
  {
    return opt.widget ? (GtkWidget *) opt.widget->property ("_gtkqt_widget").value<void *> () : nullptr;
  }
  static QList<Cell> *custom_cells (const QModelIndex &i)
  {
    auto *a = dynamic_cast<const GtkQtItemModel *> (i.model ());
    QList<Cell> *cells = a ? a->prepared (i) : nullptr;
    if (!cells) return nullptr;
    for (const Cell &c : *cells) if (renders_itself (c.renderer)) return cells;
    return nullptr;
  }
  static QVector<QRect> layout_cells (QList<Cell> *cells, GtkWidget *w, const QRect &r)
  {
    QVector<QRect> out (cells->size ());
    QVector<int> nat (cells->size ());
    int total = 0, expanders = 0;
    for (int k = 0; k < cells->size (); k++) {
      const Cell &c = (*cells)[k];
      if (!c.renderer->visible) continue;
      gint mn = 0, nt = 0;
      gtk_cell_renderer_get_preferred_width (c.renderer, w, &mn, &nt);
      nat[k] = nt;
      total += nt;
      if (c.expand) expanders++;
    }
    /* start cells from the left, end cells from the right (the first
     * packed at the end is rightmost), as GtkCellAreaBox does */
    int extra = qMax (0, r.width () - total), x = r.x (), xr = r.right () + 1;
    int last = -1;
    for (int k = 0; k < cells->size (); k++) if ((*cells)[k].renderer->visible) last = k;
    QVector<int> wds (cells->size ());
    for (int k = 0; k < cells->size (); k++) {
      const Cell &c = (*cells)[k];
      if (!c.renderer->visible) continue;
      int wd = nat[k];
      if (expanders ? c.expand : k == last) {
        int share = expanders ? extra / expanders : extra;
        wd += share;
        extra -= share;
        if (expanders) expanders--;
      }
      wds[k] = wd;
    }
    for (int k = 0; k < cells->size (); k++) {
      const Cell &c = (*cells)[k];
      if (!c.renderer->visible || c.end) continue;
      out[k] = QRect (x, r.y (), qMax (0, qMin (wds[k], r.right () + 1 - x)), r.height ());
      x += wds[k];
    }
    for (int k = 0; k < cells->size (); k++) {
      const Cell &c = (*cells)[k];
      if (!c.renderer->visible || !c.end) continue;
      int wd = qMax (0, qMin (wds[k], xr - x));
      xr -= wd;
      out[k] = QRect (xr, r.y (), wd, r.height ());
    }
    return out;
  }
  bool paint_by_renderers (QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &i) const
  {
    QList<Cell> *cells = custom_cells (i);
    if (!cells) return false;
    QStyleOptionViewItem opt = option;
    initStyleOption (&opt, i);
    opt.text.clear ();
    opt.icon = QIcon ();
    opt.features &= ~QStyleOptionViewItem::HasCheckIndicator;
    QStyle *st = opt.widget ? opt.widget->style () : QApplication::style ();
    st->drawPrimitive (QStyle::PE_PanelItemViewItem, &opt, p, opt.widget);
    GtkWidget *w = view_widget (opt);
    guint flags = 0;
    if (opt.state & QStyle::State_Selected) flags |= GTK_CELL_RENDERER_SELECTED;
    if (opt.state & QStyle::State_MouseOver) flags |= GTK_CELL_RENDERER_PRELIT;
    if (!(opt.state & QStyle::State_Enabled)) flags |= GTK_CELL_RENDERER_INSENSITIVE;
    if (opt.state & QStyle::State_HasFocus) flags |= GTK_CELL_RENDERER_FOCUSED;
    QRect r = opt.rect;
    QVector<QRect> areas = layout_cells (cells, w, QRect (0, 0, r.width (), r.height ()));
    qreal dpr = opt.widget ? opt.widget->devicePixelRatioF () : 1.0;
    QImage img (QSize (qCeil (r.width () * dpr), qCeil (r.height () * dpr)), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio (dpr);
    img.fill (Qt::transparent);
    cairo_surface_t *surf = cairo_image_surface_create_for_data (img.bits (), CAIRO_FORMAT_ARGB32, img.width (), img.height (),
                                                                 img.bytesPerLine ());
    cairo_surface_set_device_scale (surf, dpr, dpr);
    cairo_t *cr = cairo_create (surf);
    for (int k = 0; k < cells->size (); k++) {
      GtkCellRenderer *c = (*cells)[k].renderer;
      if (!c->visible || areas[k].isEmpty ()) continue;
      GdkRectangle bg = { areas[k].x (), areas[k].y (), areas[k].width (), areas[k].height () };
      GdkRectangle area = bg;
      cairo_save (cr);
      cairo_rectangle (cr, bg.x, bg.y, bg.width, bg.height);
      cairo_clip (cr);
      gtk_cell_renderer_render (c, cr, w, &bg, &area, (GtkCellRendererState) flags);
      cairo_restore (cr);
    }
    cairo_destroy (cr);
    cairo_surface_flush (surf);
    cairo_surface_destroy (surf);
    p->drawImage (r.topLeft (), img);
    return true;
  }
  QSize sizeHint (const QStyleOptionViewItem &opt, const QModelIndex &i) const override
  {
    QList<Cell> *cells = custom_cells (i);
    if (!cells) {
      /* Qt draws built-in renderers: a row is still their text and padding
       * high (a text renderer's ypad is 2), as in GTK */
      QSize s = QStyledItemDelegate::sizeHint (opt, i);
      auto *a = dynamic_cast<const GtkQtItemModel *> (i.model ());
      if (QList<Cell> *pc = a ? a->prepared (i) : nullptr) {
        int pad = -1;
        for (const Cell &c : *pc) if (c.renderer->visible) pad = qMax (pad, (int) c.renderer->ypad);
        if (pad >= 0) s.setHeight (qMax (s.height (), opt.fontMetrics.height () + 2 * pad));
      }
      return s;
    }
    GtkWidget *w = view_widget (opt);
    int wd = 0, h = 0;
    for (const Cell &c : *cells) {
      if (!c.renderer->visible) continue;
      GtkRequisition nat;
      gtk_cell_renderer_get_preferred_size (c.renderer, w, nullptr, &nat);
      wd += nat.width;
      h = qMax (h, nat.height);
    }
    return QSize (wd, h);
  }
  /* GTK draws grid lines and the drop position of a drag over the rows */
  void paint_marks (QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &i) const
  {
    auto *w = opt.widget ? (GtkWidget *) opt.widget->property ("_gtkqt_widget").value<void *> () : nullptr;
    ViewData *d = w ? vd (w) : nullptr;
    if (!d) return;
    p->save ();
    if (d->grid_lines & GTK_TREE_VIEW_GRID_LINES_HORIZONTAL) {
      p->setPen (opt.palette.color (QPalette::Midlight));
      p->drawLine (opt.rect.bottomLeft (), opt.rect.bottomRight ());
    }
    if (d->grid_lines & GTK_TREE_VIEW_GRID_LINES_VERTICAL) {
      p->setPen (opt.palette.color (QPalette::Midlight));
      p->drawLine (opt.rect.topRight (), opt.rect.bottomRight ());
    }
    if (d->drag_dest && d->adapter && d->adapter->node_at (d->drag_dest) == static_cast<MNode *> (i.internalPointer ())) {
      p->setPen (QPen (opt.palette.color (QPalette::Text), 2));
      QRect r = opt.rect.adjusted (0, 1, 0, -1);
      switch (d->drag_pos) {
      case GTK_TREE_VIEW_DROP_BEFORE: p->drawLine (r.topLeft (), r.topRight ()); break;
      case GTK_TREE_VIEW_DROP_AFTER: p->drawLine (r.bottomLeft (), r.bottomRight ()); break;
      default:
        p->drawLine (r.topLeft (), r.topRight ());
        p->drawLine (r.bottomLeft (), r.bottomRight ());
        if (i.column () == 0) p->drawLine (r.topLeft (), r.bottomLeft ());
        if (i.column () == i.model ()->columnCount (i.parent ()) - 1) p->drawLine (r.topRight (), r.bottomRight ());
      }
    }
    p->restore ();
  }
  void paint_cell (QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &i) const
  {
    QVariant v = i.data (Qt::UserRole + 1);
    if (!v.isValid ()) { QStyledItemDelegate::paint (p, opt, i); return; }
    QStyleOptionProgressBar bar;
    bar.initFrom (opt.widget);
    bar.state = opt.state | QStyle::State_Horizontal;
    bar.rect = opt.rect.adjusted (2, 2, -2, -2);
    bar.minimum = 0;
    bar.maximum = 100;
    bar.progress = v.toInt ();
    bar.text = i.data (Qt::DisplayRole).toString ();
    bar.textVisible = true;
    QApplication::style ()->drawControl (QStyle::CE_ProgressBar, &bar, p);
  }
};

static bool applying_columns;

static void view_apply_columns (GtkWidget *w)
{
  auto *tv = gtkqt_q<QTreeView> (w);
  ViewData *d = vd (w);
  if (!tv || !d) return;
  applying_columns = true;
  if (d->adapter) d->adapter->reset ();
  QHeaderView *h = tv->header ();
  bool any_expand = false;
  /* before a model is set the header has no sections to configure */
  int n = qMin ((int) d->columns.size (), h->count ());
  for (int i = 0; i < n; i++) {
    GtkTreeViewColumn *c = d->columns[i];
    tv->setColumnHidden (i, !c->visible);
    if (c->fixed_width > 0 && (c->column_type == GTK_TREE_VIEW_COLUMN_FIXED || h->sectionSize (i) == h->defaultSectionSize ()))
      tv->setColumnWidth (i, c->fixed_width);
    if (c->max_width == 0) h->resizeSection (i, 0);
    if (c->expand) { h->setSectionResizeMode (i, QHeaderView::Stretch); any_expand = true; }
    else h->setSectionResizeMode (i, cd (c)->resizable || c->column_type == GTK_TREE_VIEW_COLUMN_FIXED
                                       ? QHeaderView::Interactive : QHeaderView::ResizeToContents);
  }
  h->setStretchLastSection (!any_expand);
  /* the expander (and the indentation of child rows) goes in the column
   * the program chose, else the first visible one, as in GTK */
  int tree_pos = d->expander_column ? (int) d->columns.indexOf (d->expander_column) : -1;
  if (tree_pos >= n || (tree_pos >= 0 && !d->columns[tree_pos]->visible)) tree_pos = -1;
  tv->setTreePosition (tree_pos);
  bool clickable = d->headers_clickable;
  for (GtkTreeViewColumn *c : d->columns) clickable = clickable || c->clickable;
  h->setSectionsClickable (clickable);
  /* columns with a sort column id follow the model's sorting, as GTK's do;
   * the others show what the program set (one indicator: QHeaderView has one) */
  gint col = -1;
  GtkSortType order = GTK_SORT_ASCENDING;
  bool sorted = d->model && gtk_tree_sortable_get_sort_column_id ((GtkTreeSortable *) d->model, &col, &order);
  int shown = -1;
  for (int i = 0; i < n; i++) {
    GtkTreeViewColumn *c = d->columns[i];
    if (c->sort_column_id >= 0 && d->model) {
      c->show_sort_indicator = sorted && c->sort_column_id == col;
      if (c->show_sort_indicator) c->sort_order = order;
    }
    if (c->show_sort_indicator && shown < 0) shown = i;
  }
  h->setSortIndicatorShown (shown >= 0);
  if (shown >= 0)
    h->setSortIndicator (shown, d->columns[shown]->sort_order == GTK_SORT_ASCENDING ? Qt::AscendingOrder : Qt::DescendingOrder);
  for (int i = 0; i < n; i++) {
    GtkTreeViewColumn *c = d->columns[i];
    if (c->min_width > 0 && tv->columnWidth (i) < c->min_width) tv->setColumnWidth (i, c->min_width);
    c->width = c->visible ? tv->columnWidth (i) : 0;
  }
  applying_columns = false;
}

static void column_changed (GtkTreeViewColumn *col)
{
  if (cd (col)->view) view_apply_columns (cd (col)->view);
}

/* GTK's own "clicked" handler: sort by the column's sort column id */
static void column_sort_clicked (GtkTreeViewColumn *c)
{
  GtkWidget *vw = cd (c)->view;
  ViewData *d = vw ? vd (vw) : nullptr;
  if (!d || !d->model || c->sort_column_id < 0) return;
  gint cur;
  GtkSortType order;
  bool sorted = gtk_tree_sortable_get_sort_column_id ((GtkTreeSortable *) d->model, &cur, &order);
  order = sorted && cur == c->sort_column_id && order == GTK_SORT_ASCENDING ? GTK_SORT_DESCENDING : GTK_SORT_ASCENDING;
  gtk_tree_sortable_set_sort_column_id ((GtkTreeSortable *) d->model, c->sort_column_id, order);
  view_apply_columns (vw);
}

/* the header button's allocation follows its section */
static void column_allocate (GtkWidget *vw, int section)
{
  auto *tv = gtkqt_q<QTreeView> (vw);
  ViewData *d = vd (vw);
  if (!tv || !d || section < 0 || section >= d->columns.size ()) return;
  GtkTreeViewColumn *c = d->columns[section];
  QHeaderView *h = tv->header ();
  c->width = h->isSectionHidden (section) ? 0 : h->sectionSize (section);
  /* as in GTK, allocations come once the view is on screen */
  if (!c->button || !tv->isVisible ()) return;
  GtkAllocation a = { h->sectionViewportPosition (section), 0, c->width, h->height () };
  c->button->allocation = a;
  g_signal_emit_by_name (c->button, "size-allocate", &a);
}

/* typing finds a row as GTK's search does: the search column's text (or
 * the program's equal function) from the cursor row on */
/* GTK 3 draws the cursor row's focus line only once the keyboard has
 * been used in the window (focus-visible); Qt draws it whenever the view
 * has focus */
class GtkQtFocusVisibleStyle : public QProxyStyle {
public:
  void drawPrimitive (PrimitiveElement pe, const QStyleOption *o, QPainter *p, const QWidget *w) const override
  {
    /* QTreeView::drawRow passes no widget; the option names it */
    const QWidget *v = w ? w : qobject_cast<const QWidget *> (o ? o->styleObject : nullptr);
    if (pe == PE_FrameFocusRect && v && qobject_cast<const QAbstractItemView *> (v) && !v->window ()->testAttribute (Qt::WA_KeyboardFocusChange))
      return;
    QProxyStyle::drawPrimitive (pe, o, p, w);
  }
};
static QStyle *focus_visible_style ()
{
  static QPointer<GtkQtFocusVisibleStyle> style;
  if (!style) style = new GtkQtFocusVisibleStyle;
  return style;
}

class GtkQtTreeView : public QTreeView {
public:
  GtkWidget *gw;
  explicit GtkQtTreeView (GtkWidget *w) : gw (w) { setStyle (focus_visible_style ()); }
  /* GTK 2's rows are in the theme's even-row-color (the area below them
   * too), and with the rules hint every other one in odd-row-color: GIMP
   * 2.10's Dark theme makes both #1f1f1f */
  QColor row_color (const char *name) const
  {
    if (gtkqt_api > 2 || !gw || gw->priv->destroyed) return QColor ();
    GdkColor *c = nullptr;
    gtk_widget_style_get (gw, name, &c, nullptr);
    if (!c) return QColor ();
    QColor q (c->red >> 8, c->green >> 8, c->blue >> 8);
    gdk_color_free (c);
    return q;
  }
  void paintEvent (QPaintEvent *e) override
  {
    if (QColor even = row_color ("even-row-color"); even.isValid ()) {
      QPainter p (viewport ());
      p.fillRect (e->rect (), even);
    }
    QTreeView::paintEvent (e);
  }
  void drawRow (QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
  {
    QColor odd = alternatingRowColors () ? row_color ("odd-row-color") : QColor ();
    if (!odd.isValid ()) { QTreeView::drawRow (p, option, index); return; }
    QStyleOptionViewItem o = option;
    for (QPalette::ColorGroup g : { QPalette::Active, QPalette::Inactive, QPalette::Disabled }) o.palette.setColor (g, QPalette::AlternateBase, odd);
    QTreeView::drawRow (p, o, index);
  }
  /* gtk_tree_view_focus_to_cursor: focus with no cursor puts it on the
   * first row (Qt does that much) and, unless the selection is multiple
   * or none, selects it (GIMP's preferences show their first page so) */
  void focusInEvent (QFocusEvent *e) override
  {
    bool had_cursor = currentIndex ().isValid ();
    QTreeView::focusInEvent (e);
    if (!had_cursor) focus_to_cursor ();
  }
  /* also when its window gives it the first focus, active or not (GTK
   * moves the focus into the window as it is shown) */
  void focus_to_cursor ()
  {
    if (!gw || gw->priv->destroyed || !selectionModel ()) return;
    QModelIndex i = currentIndex ();
    if (!i.isValid ()) {
      i = model () ? model ()->index (0, 0, rootIndex ()) : QModelIndex ();
      if (!i.isValid ()) return;
      selectionModel ()->setCurrentIndex (i, QItemSelectionModel::NoUpdate);
    }
    GtkSelectionMode mode = gtk_tree_selection_get_mode (gtk_tree_view_get_selection (GTK_TREE_VIEW (gw)));
    if (mode == GTK_SELECTION_MULTIPLE || mode == GTK_SELECTION_NONE || selectionModel ()->hasSelection ()) return;
    GtkQtEmitGuard guard;
    selectionModel ()->select (i, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  }
  void keyPressEvent (QKeyEvent *e) override
  {
    /* moving the cursor with the keyboard shows it, as in GTK */
    if (QWidget *win = window ()) if (!win->testAttribute (Qt::WA_KeyboardFocusChange)) { win->setAttribute (Qt::WA_KeyboardFocusChange); viewport ()->update (); }
    if (e->key () == Qt::Key_F && (e->modifiers () & ~Qt::KeypadModifier) == Qt::ControlModifier && gw && !gw->priv->destroyed) {
      gboolean handled = FALSE;
      g_signal_emit_by_name (gw, "start-interactive-search", &handled);
      if (handled) return;
    }
    QTreeView::keyPressEvent (e);
  }
  void keyboardSearch (const QString &search) override
  {
    ViewData *d = vd (gw);
    if (!d || !d->enable_search || !d->adapter || !d->model) return;
    if (d->search_column < 0 && !d->search_func) { QTreeView::keyboardSearch (search); return; }
    if (!d->search_timer.isValid () || d->search_timer.elapsed () > QApplication::keyboardInputInterval ()) d->search_text.clear ();
    d->search_timer.restart ();
    d->search_text += search;
    QByteArray key = d->search_text.toUtf8 ();
    QModelIndex start = currentIndex ().isValid () ? currentIndex ().siblingAtColumn (0) : model ()->index (0, 0);
    if (!start.isValid ()) return;
    QModelIndex i = start;
    do {
      GtkTreeIter it;
      if (d->adapter->iter_of (d->adapter->node (i), &it) && row_matches (d, key, &it)) {
        setCurrentIndex (i);
        scrollTo (i);
        return;
      }
      QModelIndex next = indexBelow (i);
      i = next.isValid () ? next : model ()->index (0, 0);
    } while (i != start);
  }
  static bool row_matches (ViewData *d, const QByteArray &key, GtkTreeIter *it)
  {
    if (d->search_func) return !d->search_func (d->model, d->search_column, key.constData (), it, d->search_data);
    GValue v = G_VALUE_INIT;
    gtk_tree_model_get_value (d->model, it, d->search_column, &v);
    bool ok = false;
    if (G_IS_VALUE (&v)) {
      GValue str = G_VALUE_INIT;
      g_value_init (&str, G_TYPE_STRING);
      if (g_value_transform (&v, &str) && g_value_get_string (&str))
        ok = QString::fromUtf8 (g_value_get_string (&str)).startsWith (QString::fromUtf8 (key), Qt::CaseInsensitive);
      g_value_unset (&str);
      g_value_unset (&v);
    }
    return ok;
  }
};

static QObject *tree_view_create (GtkWidget *w)
{
  auto *tv = new GtkQtTreeView (w);
  tv->setItemDelegate (new GtkQtCellDelegate (tv));
  tv->setUniformRowHeights (true);
  tv->setAllColumnsShowFocus (true);
  tv->setEditTriggers (QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::SelectedClicked);
  /* tree coordinates are pixels, as in GTK */
  tv->setVerticalScrollMode (QAbstractItemView::ScrollPerPixel);
  tv->setHorizontalScrollMode (QAbstractItemView::ScrollPerPixel);
  auto *d = new ViewData;
  g_object_set_data_full (G_OBJECT (w), "gtkqt-view", d, [] (gpointer p) { delete static_cast<ViewData *> (p); });
  /* the rows' window: button presses there reach the view in its coordinates */
  d->bin_window = gtkqt_drawable_new (GTKQT_DRAWABLE_WINDOW, w);
  d->bin_window->qw = tv->viewport ();
  tv->viewport ()->setProperty ("_gtkqt_gdkwindow", QVariant::fromValue ((void *) d->bin_window));
  tv->viewport ()->installEventFilter (gtkqt_bridge (w));
  g_signal_connect (w, "map", G_CALLBACK (+[] (GtkWidget *vw) {
    if (ViewData *vdd = vd (vw)) for (int i = 0; i < vdd->columns.size (); i++) column_allocate (vw, i);
  }), nullptr);
  for (bool expanded : { true, false })
    gtkqt_connect (w, tv, expanded ? &QTreeView::expanded : &QTreeView::collapsed, [expanded] (GtkWidget *vw, const QModelIndex &i) {
      ViewData *vdd = vd (vw);
      if (!vdd->model || !vdd->adapter) return;
      MNode *r = vdd->adapter->node (i);
      GtkTreeIter it;
      if (!vdd->adapter->iter_of (r, &it)) return;
      GtkTreePath *p = vdd->adapter->path_of (r);
      g_signal_emit_by_name (vw, expanded ? "row-expanded" : "row-collapsed", &it, p);
      gtk_tree_path_free (p);
    });
  gtkqt_connect (w, tv, &QTreeView::activated, [] (GtkWidget *vw, const QModelIndex &i) {
    ViewData *d = vd (vw);
    if (!d->adapter) return;
    GtkTreePath *p = d->adapter->path_of (d->adapter->node (i));
    g_signal_emit_by_name (vw, "row-activated", p, i.column () < d->columns.size () ? d->columns[i.column ()] : nullptr);
    gtk_tree_path_free (p);
  });
  gtkqt_connect (w, tv->header (), &QHeaderView::sectionClicked, [] (GtkWidget *vw, int section) {
    ViewData *d = vd (vw);
    if (section >= d->columns.size ()) return;
    GtkTreeViewColumn *c = d->columns[section];
    if (c->button) g_signal_emit_by_name (c->button, "clicked");
  });
  gtkqt_connect (w, tv->header (), &QHeaderView::sectionResized, [] (GtkWidget *vw, int section, int, int size) {
    ViewData *d = vd (vw);
    if (section >= d->columns.size ()) return;
    GtkTreeViewColumn *c = d->columns[section];
    if (c->max_width >= 0 && size > c->max_width && !applying_columns) {
      gtkqt_q<QTreeView> (vw)->header ()->resizeSection (section, c->max_width);
      return;
    }
    column_allocate (vw, section);
  });
  return tv;
}

static void tree_view_dispose (GObject *o);
static gboolean tree_view_move_cursor (GtkTreeView *view, gint step, gint count);

G_DEFINE_TYPE (GtkTreeView, gtk_tree_view, GTK_TYPE_CONTAINER)
static void gtk_tree_view_init (GtkTreeView *) {}
static void gtk_tree_view_class_init (GtkTreeViewClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = tree_view_dispose;
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), tree_view_create);
  g_signal_new ("row-activated", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 2,
                G_TYPE_POINTER, GTK_TYPE_TREE_VIEW_COLUMN);
  g_signal_new ("cursor-changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new_class_handler ("move-cursor", G_TYPE_FROM_CLASS (klass), (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION),
                              G_CALLBACK (tree_view_move_cursor), nullptr, nullptr, nullptr, G_TYPE_BOOLEAN, 2, G_TYPE_INT, G_TYPE_INT);
  g_signal_new ("columns-changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("row-expanded", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 2,
                G_TYPE_POINTER, G_TYPE_POINTER);
  g_signal_new ("row-collapsed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 2,
                G_TYPE_POINTER, G_TYPE_POINTER);
  gtkqt_prop (klass, g_param_spec_object ("model", nullptr, nullptr, gtk_tree_model_get_type (), RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_set_model (GTK_TREE_VIEW (o), (GtkTreeModel *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_tree_view_get_model (GTK_TREE_VIEW (o))); });
  /* GTK 2: alternating row colours */
  gtkqt_prop (klass, g_param_spec_boolean ("rules-hint", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) {
                if (auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (o))) tv->setAlternatingRowColors (g_value_get_boolean (v));
              },
              [] (GObject *o, GValue *v) {
                auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (o));
                g_value_set_boolean (v, tv && tv->alternatingRowColors ());
              });
  gtkqt_prop (klass, g_param_spec_boolean ("headers-visible", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_set_headers_visible (GTK_TREE_VIEW (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("reorderable", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_set_reorderable (GTK_TREE_VIEW (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("fixed-height-mode", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_set_fixed_height_mode (GTK_TREE_VIEW (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("enable-search", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_set_enable_search (GTK_TREE_VIEW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_tree_view_get_enable_search (GTK_TREE_VIEW (o))); });
  gtkqt_prop (klass, g_param_spec_int ("search-column", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_set_search_column (GTK_TREE_VIEW (o), g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, gtk_tree_view_get_search_column (GTK_TREE_VIEW (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("show-expanders", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_view_set_show_expanders (GTK_TREE_VIEW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_tree_view_get_show_expanders (GTK_TREE_VIEW (o))); });
  /* Ctrl+F (and typing, in GTK) starts the search; programs may show
   * their own search instead and return TRUE */
  g_signal_new_class_handler ("start-interactive-search", G_TYPE_FROM_CLASS (klass), (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION),
                              G_CALLBACK (+[] (GtkTreeView *view) -> gboolean {
                                if (!gtk_tree_view_get_enable_search (view)) return FALSE;
                                gtk_widget_grab_focus (GTK_WIDGET (view));
                                return TRUE;
                              }),
                              g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 0);
}

/* GtkTreeSelection */
struct _GtkTreeSelection {
  GObject parent_instance;
  GtkTreeView *view;
  GtkTreeSelectionFunc func;
  gpointer func_data;
  GDestroyNotify func_destroy;
};
typedef struct { GObjectClass parent_class; } GtkTreeSelectionClass;
G_DEFINE_TYPE (GtkTreeSelection, gtk_tree_selection, G_TYPE_OBJECT)
static void gtk_tree_selection_init (GtkTreeSelection *) {}
static void selection_finalize (GObject *o)
{
  auto *s = (GtkTreeSelection *) o;
  if (s->func_destroy) s->func_destroy (s->func_data);
  G_OBJECT_CLASS (gtk_tree_selection_parent_class)->finalize (o);
}
static void gtk_tree_selection_class_init (GtkTreeSelectionClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = selection_finalize;
  g_signal_new ("changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_enum ("mode", nullptr, nullptr, gtk_selection_mode_get_type (), GTK_SELECTION_SINGLE, RW),
              [] (GObject *o, const GValue *v) { gtk_tree_selection_set_mode ((GtkTreeSelection *) o, (GtkSelectionMode) g_value_get_enum (v)); }, nullptr);
}

static void tree_view_dispose (GObject *o)
{
  GtkWidget *w = GTK_WIDGET (o);
  if (ViewData *d = vd (w)) {
    if (auto *tv = gtkqt_q<QTreeView> (w)) tv->setModel (nullptr);
    if (d->adapter) { d->adapter->detach (); delete d->adapter.data (); }
    if (d->model) { g_object_unref (d->model); d->model = nullptr; }
    for (GtkTreeViewColumn *c : d->columns) { cd (c)->view = nullptr; c->tree_view = nullptr; g_object_unref (c); }
    d->columns.clear ();
    if (d->selection) { d->selection->view = nullptr; g_object_unref (d->selection); d->selection = nullptr; }
    if (d->bin_window) { d->bin_window->qw = nullptr; d->bin_window->widget = nullptr; g_object_unref (d->bin_window); d->bin_window = nullptr; }
  }
  G_OBJECT_CLASS (gtk_tree_view_parent_class)->dispose (o);
}

static QItemSelectionModel *sel_model (GtkTreeSelection *s)
{
  auto *tv = s->view ? gtkqt_q<QTreeView> (GTK_WIDGET (s->view)) : nullptr;
  return tv ? tv->selectionModel () : nullptr;
}

/* Rows change selection only when the selection's select function agrees */
class GtkQtSelectionModel : public QItemSelectionModel {
public:
  GtkWidget *view;
  GtkQtSelectionModel (QAbstractItemModel *m, GtkWidget *v, QObject *parent) : QItemSelectionModel (m, parent), view (v) {}
  using QItemSelectionModel::select;
  void select (const QItemSelection &sel, QItemSelectionModel::SelectionFlags f) override
  {
    ViewData *d = vd (view);
    GtkTreeSelection *s = d ? d->selection : nullptr;
    if (!s || !s->func || !d->adapter || !d->model || f == QItemSelectionModel::NoUpdate) { QItemSelectionModel::select (sel, f); return; }
    QList<MNode *> cur;
    for (const QModelIndex &i : selectedRows ()) cur << d->adapter->node (i);
    QList<MNode *> want = (f & QItemSelectionModel::Clear) ? QList<MNode *> () : cur;
    for (const QModelIndex &i : sel.indexes ()) {
      if (i.column () != 0 && sel.contains (i.siblingAtColumn (0))) continue;
      MNode *r = d->adapter->node (i);
      bool in = want.contains (r);
      if ((f & QItemSelectionModel::Select) && !in) want << r;
      else if ((f & QItemSelectionModel::Deselect) && in) want.removeAll (r);
      else if (f & QItemSelectionModel::Toggle) { if (in) want.removeAll (r); else want << r; }
    }
    /* ask about each row whose state would change */
    auto ask = [&] (MNode *r, bool selected) {
      GtkTreePath *p = d->adapter->path_of (r);
      gboolean ok = s->func (s, d->model, p, selected, s->func_data);
      gtk_tree_path_free (p);
      return ok;
    };
    for (MNode *r : QList<MNode *> (want)) if (!cur.contains (r) && !ask (r, false)) want.removeAll (r);
    for (MNode *r : cur) if (!want.contains (r) && !ask (r, true)) want << r;
    if (!d->adapter) return;
    QItemSelection out;
    int last = d->adapter->columnCount (QModelIndex ()) - 1;
    for (MNode *r : want) out.select (d->adapter->index_of (r, 0), d->adapter->index_of (r, last));
    QItemSelectionModel::select (out, QItemSelectionModel::ClearAndSelect | (f & QItemSelectionModel::Current));
  }
};

static void connect_selection (GtkWidget *w)
{
  auto *tv = gtkqt_q<QTreeView> (w);
  ViewData *d = vd (w);
  if (!tv || !tv->selectionModel () || !d->selection) return;
  gtkqt_connect (w, tv->selectionModel (), &QItemSelectionModel::selectionChanged,
                 [] (GtkWidget *vw, const QItemSelection &, const QItemSelection &) {
                   /* Qt re-splits its ranges when a row is inserted (the GTK
                    * model has the row, Qt's not yet); GTK's selection just
                    * follows its rows and says nothing */
                   auto *qtv = gtkqt_q<QTreeView> (vw);
                   auto *im = qtv ? dynamic_cast<GtkQtItemModel *> (qtv->model ()) : nullptr;
                   if (im && im->inserting) return;
                   if (im && im->removing) {
                     g_object_ref (vw);
                     im->after_removal << [vw] {
                       if (vw->priv && !vw->priv->destroyed && vd (vw)->selection) g_signal_emit_by_name (vd (vw)->selection, "changed");
                       g_object_unref (vw);
                     };
                     return;
                   }
                   g_signal_emit_by_name (vd (vw)->selection, "changed");
                 });
  gtkqt_connect (w, tv->selectionModel (), &QItemSelectionModel::currentChanged,
                 [] (GtkWidget *vw, const QModelIndex &, const QModelIndex &) { g_signal_emit_by_name (vw, "cursor-changed"); });
}

extern "C" {

GtkWidget *gtk_tree_view_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_TREE_VIEW, nullptr); }

GtkWidget *gtk_tree_view_new_with_model (GtkTreeModel *model)
{
  GtkWidget *w = gtk_tree_view_new ();
  gtk_tree_view_set_model (GTK_TREE_VIEW (w), model);
  return w;
}

void gtk_tree_view_set_model (GtkTreeView *view, GtkTreeModel *model)
{
  GtkWidget *w = GTK_WIDGET (view);
  auto *tv = gtkqt_q<QTreeView> (w);
  ViewData *d = vd (w);
  if (!tv || !d || d->model == model) return;
  tv->setModel (nullptr);
  if (d->adapter) delete d->adapter.data ();
  if (d->model) g_object_unref (d->model);
  d->model = model;
  if (!model) return;
  g_object_ref (model);
  auto *a = new GtkQtItemModel (model);
  a->setParent (tv);
  a->columns = [w] { QList<GObject *> l; if (ViewData *vdd = vd (w)) for (auto *c : vdd->columns) l << G_OBJECT (c); return l; };
  a->cells_of = [] (GObject *c) -> QList<Cell> * { return &cd (c)->cells; };
  a->is_separator = [w] (GtkTreeIter *it) {
    ViewData *vdd = vd (w);
    return vdd && vdd->separator && vdd->separator (vdd->model, it, vdd->separator_data);
  };
  d->adapter = a;
  tv->setModel (a);
  QItemSelectionModel *old = tv->selectionModel ();
  tv->setSelectionModel (new GtkQtSelectionModel (a, w, a));
  delete old;
  tv->setRootIsDecorated (!(gtk_tree_model_get_flags (model) & GTK_TREE_MODEL_LIST_ONLY) && gtk_tree_view_get_show_expanders (GTK_TREE_VIEW (w)));
  /* GTK searches the first text column unless told otherwise */
  if (!d->search_column_set) {
    d->search_column = -1;
    for (int c = 0; c < gtk_tree_model_get_n_columns (model); c++)
      if (gtk_tree_model_get_column_type (model, c) == G_TYPE_STRING) { d->search_column = c; break; }
  }
  gtk_tree_view_get_selection (view);
  connect_selection (w);
  view_apply_columns (w);
}

GtkTreeModel *gtk_tree_view_get_model (GtkTreeView *view) { ViewData *d = vd (GTK_WIDGET (view)); return d ? d->model : nullptr; }

gint gtk_tree_view_insert_column (GtkTreeView *view, GtkTreeViewColumn *column, gint position)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d) return 0;
  g_object_ref_sink (column);
  cd (column)->view = column->tree_view = GTK_WIDGET (view);
  if (position < 0 || position > d->columns.size ()) position = d->columns.size ();
  d->columns.insert (position, column);
  view_apply_columns (GTK_WIDGET (view));
  return d->columns.size ();
}

gint gtk_tree_view_append_column (GtkTreeView *view, GtkTreeViewColumn *column) { return gtk_tree_view_insert_column (view, column, -1); }

gint gtk_tree_view_insert_column_with_attributes (GtkTreeView *view, gint position, const gchar *title, GtkCellRenderer *cell, ...)
{
  GtkTreeViewColumn *c = gtk_tree_view_column_new ();
  gtk_tree_view_column_set_title (c, title);
  cells_pack (cd (c)->cells, cell);
  va_list ap;
  va_start (ap, cell);
  cells_add_attributes (cd (c)->cells, cell, ap);
  va_end (ap);
  return gtk_tree_view_insert_column (view, c, position);
}

gint gtk_tree_view_remove_column (GtkTreeView *view, GtkTreeViewColumn *column)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (d && d->columns.removeOne (column)) {
    cd (column)->view = nullptr; column->tree_view = nullptr;
    view_apply_columns (GTK_WIDGET (view));
    g_object_unref (column);
  }
  return d ? d->columns.size () : 0;
}

GtkTreeViewColumn *gtk_tree_view_get_column (GtkTreeView *view, gint n)
{
  ViewData *d = vd (GTK_WIDGET (view));
  return d && n >= 0 && n < d->columns.size () ? d->columns[n] : nullptr;
}

guint gtk_tree_view_get_n_columns (GtkTreeView *view) { ViewData *d = vd (GTK_WIDGET (view)); return d ? d->columns.size () : 0; }

GtkTreeSelection *gtk_tree_view_get_selection (GtkTreeView *view)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d) return nullptr;
  if (!d->selection) {
    d->selection = (GtkTreeSelection *) g_object_new (gtk_tree_selection_get_type (), nullptr);
    d->selection->view = view;
    connect_selection (GTK_WIDGET (view));
  }
  return d->selection;
}

void gtk_tree_view_set_headers_visible (GtkTreeView *view, gboolean v) { if (auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view))) tv->setHeaderHidden (!v); }
void gtk_tree_view_set_headers_clickable (GtkTreeView *view, gboolean v) { if (ViewData *d = vd (GTK_WIDGET (view))) { d->headers_clickable = v; view_apply_columns (GTK_WIDGET (view)); } }
void gtk_tree_view_set_rules_hint (GtkTreeView *view, gboolean v) { if (auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view))) tv->setAlternatingRowColors (v); }
void gtk_tree_view_set_reorderable (GtkTreeView *, gboolean) {}
void gtk_tree_view_set_enable_search (GtkTreeView *view, gboolean v) { if (ViewData *d = vd (GTK_WIDGET (view))) d->enable_search = v; }
gboolean gtk_tree_view_get_enable_search (GtkTreeView *view) { ViewData *d = vd (GTK_WIDGET (view)); return d && d->enable_search; }
void gtk_tree_view_set_search_column (GtkTreeView *view, gint column)
{
  if (ViewData *d = vd (GTK_WIDGET (view))) { d->search_column = column; d->search_column_set = true; }
}
gint gtk_tree_view_get_search_column (GtkTreeView *view) { ViewData *d = vd (GTK_WIDGET (view)); return d ? d->search_column : -1; }
void gtk_tree_view_set_search_equal_func (GtkTreeView *view, GtkTreeViewSearchEqualFunc func, gpointer data, GDestroyNotify destroy)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d) return;
  if (d->search_destroy) d->search_destroy (d->search_data);
  d->search_func = func;
  d->search_data = data;
  d->search_destroy = destroy;
}

/* separator rows: a line, not selectable */
void gtk_tree_view_set_row_separator_func (GtkTreeView *view, GtkTreeViewRowSeparatorFunc func, gpointer data, GDestroyNotify destroy)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d) return;
  if (d->separator_destroy) d->separator_destroy (d->separator_data);
  d->separator = func;
  d->separator_data = data;
  d->separator_destroy = destroy;
  if (d->adapter) d->adapter->reset ();
}

/* ---------- tooltips of rows ---------- */
gboolean gtk_tree_view_get_tooltip_context (GtkTreeView *view, gint *x, gint *y, gboolean keyboard_tip, GtkTreeModel **model,
                                            GtkTreePath **path, GtkTreeIter *iter)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d || !d->model) return FALSE;
  GtkTreePath *p = nullptr;
  if (keyboard_tip) {
    gtk_tree_view_get_cursor (view, &p, nullptr);
  } else {
    gint bx, by;
    gtk_tree_view_convert_widget_to_bin_window_coords (view, *x, *y, &bx, &by);
    *x = bx;
    *y = by;
    if (!gtk_tree_view_get_path_at_pos (view, bx, by, &p, nullptr, nullptr, nullptr)) return FALSE;
  }
  if (!p) return FALSE;
  if (model) *model = d->model;
  if (iter) gtk_tree_model_get_iter (d->model, iter, p);
  if (path) *path = p; else gtk_tree_path_free (p);
  return TRUE;
}

/* the tip stays while the pointer is over the row (in widget coordinates) */
void gtk_tree_view_set_tooltip_cell (GtkTreeView *view, GtkTooltip *tooltip, GtkTreePath *path, GtkTreeViewColumn *column,
                                     GtkCellRenderer *)
{
  GdkRectangle r;
  gtk_tree_view_get_background_area (view, path, column, &r);
  QTreeView *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view));
  if (!tv) return;
  if (!column) { r.x = 0; r.width = tv->viewport ()->width (); }
  if (!path) { r.y = 0; r.height = tv->viewport ()->height (); }
  gint wx, wy;
  gtk_tree_view_convert_bin_window_to_widget_coords (view, r.x, r.y, &wx, &wy);
  r.x = wx;
  r.y = wy;
  gtk_tooltip_set_tip_area (tooltip, &r);
}
void gtk_tree_view_set_tooltip_row (GtkTreeView *view, GtkTooltip *tooltip, GtkTreePath *path)
{
  gtk_tree_view_set_tooltip_cell (view, tooltip, path, nullptr, nullptr);
}

static gboolean tooltip_column_query (GtkWidget *w, gint x, gint y, gboolean keyboard, GtkTooltip *tooltip, gpointer)
{
  ViewData *d = vd (w);
  GtkTreeModel *m;
  GtkTreePath *p;
  GtkTreeIter it;
  if (!d || d->tooltip_column < 0 || !gtk_tree_view_get_tooltip_context (GTK_TREE_VIEW (w), &x, &y, keyboard, &m, &p, &it)) return FALSE;
  gchar *markup = nullptr;
  gtk_tree_model_get (m, &it, d->tooltip_column, &markup, -1);
  bool shown = markup && *markup;
  if (shown) {
    gtk_tooltip_set_markup (tooltip, markup);
    gtk_tree_view_set_tooltip_row (GTK_TREE_VIEW (w), tooltip, p);
  }
  g_free (markup);
  gtk_tree_path_free (p);
  return shown;
}

void gtk_tree_view_set_tooltip_column (GtkTreeView *view, gint column)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d) return;
  d->tooltip_column = column;
  if (column >= 0 && !d->tooltip_handler)
    d->tooltip_handler = g_signal_connect (view, "query-tooltip", G_CALLBACK (tooltip_column_query), nullptr);
  if (column >= 0) gtk_widget_set_has_tooltip (GTK_WIDGET (view), TRUE);
}
gint gtk_tree_view_get_tooltip_column (GtkTreeView *view) { ViewData *d = vd (GTK_WIDGET (view)); return d ? d->tooltip_column : -1; }
void gtk_tree_view_expand_all (GtkTreeView *view) { if (auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view))) tv->expandAll (); }
void gtk_tree_view_collapse_all (GtkTreeView *view) { if (auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view))) tv->collapseAll (); }

static QModelIndex view_index (GtkTreeView *view, GtkTreePath *path, int col = 0)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d || !d->adapter || !path) return QModelIndex ();
  return d->adapter->index_of (d->adapter->node_at (path), col);
}

gboolean gtk_tree_view_expand_row (GtkTreeView *view, GtkTreePath *path, gboolean open_all)
{
  auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view));
  QModelIndex i = view_index (view, path);
  if (!tv || !i.isValid ()) return FALSE;
  if (open_all) tv->expandRecursively (i); else tv->expand (i);
  return TRUE;
}

void gtk_tree_view_set_cursor (GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *focus_column, gboolean start_editing)
{
  auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view));
  ViewData *d = vd (GTK_WIDGET (view));
  int col = focus_column && d ? qMax (0, (int) d->columns.indexOf (focus_column)) : 0;
  QModelIndex i = view_index (view, path, col);
  if (!tv || !i.isValid ()) return;
  tv->setCurrentIndex (i);
  if (start_editing) tv->edit (i);
}

void gtk_tree_view_get_cursor (GtkTreeView *view, GtkTreePath **path, GtkTreeViewColumn **focus_column)
{
  auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view));
  QModelIndex i = tv ? tv->currentIndex () : QModelIndex ();
  ViewData *d = vd (GTK_WIDGET (view));
  if (path) *path = i.isValid () && d && d->adapter ? d->adapter->path_of (d->adapter->node (i)) : nullptr;
  if (focus_column) *focus_column = i.isValid () ? gtk_tree_view_get_column (view, i.column ()) : nullptr;
}

void gtk_tree_view_scroll_to_cell (GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *, gboolean use_align, gfloat row_align, gfloat)
{
  auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view));
  QModelIndex i = view_index (view, path);
  if (tv && i.isValid ())
    tv->scrollTo (i, !use_align ? QAbstractItemView::EnsureVisible : row_align < 0.25 ? QAbstractItemView::PositionAtTop
                     : row_align > 0.75 ? QAbstractItemView::PositionAtBottom : QAbstractItemView::PositionAtCenter);
}

void gtk_tree_view_row_activated (GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *column)
{
  g_signal_emit_by_name (view, "row-activated", path, column);
}

void gtk_tree_view_columns_autosize (GtkTreeView *view)
{
  if (auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view)))
    for (int i = 0; i < tv->header ()->count (); i++) tv->resizeColumnToContents (i);
}

/* ---------- GtkTreeSelection ---------- */
void gtk_tree_selection_set_mode (GtkTreeSelection *s, GtkSelectionMode type)
{
  auto *tv = s->view ? gtkqt_q<QTreeView> (GTK_WIDGET (s->view)) : nullptr;
  if (!tv) return;
  static const QAbstractItemView::SelectionMode map[] = { QAbstractItemView::NoSelection, QAbstractItemView::SingleSelection,
                                                          QAbstractItemView::SingleSelection, QAbstractItemView::ExtendedSelection };
  tv->setSelectionMode (map[type & 3]);
  g_object_set_data (G_OBJECT (s), "gtkqt-mode", GINT_TO_POINTER (type));
}

GtkSelectionMode gtk_tree_selection_get_mode (GtkTreeSelection *s)
{
  gpointer p = g_object_get_data (G_OBJECT (s), "gtkqt-mode");
  return p ? (GtkSelectionMode) GPOINTER_TO_INT (p) : GTK_SELECTION_SINGLE;
}

static GtkQtItemModel *sel_adapter (GtkTreeSelection *s)
{
  ViewData *d = s->view ? vd (GTK_WIDGET (s->view)) : nullptr;
  return d ? d->adapter.data () : nullptr;
}

static QList<MNode *> selected_rows (GtkTreeSelection *s)
{
  QList<MNode *> rows;
  if (QItemSelectionModel *sm = sel_model (s))
    for (const QModelIndex &i : sm->selectedRows ()) rows << static_cast<MNode *> (i.internalPointer ());
  return rows;
}

gboolean gtk_tree_selection_get_selected (GtkTreeSelection *s, GtkTreeModel **model, GtkTreeIter *iter)
{
  GtkTreeModel *m = s->view ? gtk_tree_view_get_model (s->view) : nullptr;
  GtkQtItemModel *a = sel_adapter (s);
  if (model) *model = m;
  QList<MNode *> rows = selected_rows (s);
  GtkTreeIter it;
  if (!m || !a || rows.isEmpty () || !a->iter_of (rows.first (), &it)) { if (iter) memset (iter, 0, sizeof (*iter)); return FALSE; }
  if (iter) *iter = it;
  return TRUE;
}

GList *gtk_tree_selection_get_selected_rows (GtkTreeSelection *s, GtkTreeModel **model)
{
  if (model) *model = s->view ? gtk_tree_view_get_model (s->view) : nullptr;
  GtkQtItemModel *a = sel_adapter (s);
  GList *l = nullptr;
  if (a) for (MNode *r : selected_rows (s)) l = g_list_append (l, a->path_of (r));
  return l;
}

gint gtk_tree_selection_count_selected_rows (GtkTreeSelection *s) { return selected_rows (s).size (); }

void gtk_tree_selection_selected_foreach (GtkTreeSelection *s, GtkTreeSelectionForeachFunc func, gpointer data)
{
  GtkTreeModel *m = s->view ? gtk_tree_view_get_model (s->view) : nullptr;
  GtkQtItemModel *a = sel_adapter (s);
  if (!m || !a) return;
  /* paths first: the function may change the model */
  QList<GtkTreePath *> paths;
  for (MNode *r : selected_rows (s)) paths << a->path_of (r);
  for (GtkTreePath *p : paths) {
    GtkTreeIter it;
    if (gtk_tree_model_get_iter (m, &it, p)) func (m, p, &it, data);
    gtk_tree_path_free (p);
  }
}

static void select_row (GtkTreeSelection *s, MNode *r, QItemSelectionModel::SelectionFlags f)
{
  GtkQtItemModel *a = sel_adapter (s);
  QItemSelectionModel *sm = sel_model (s);
  if (!a || !sm || !r) return;
  if (gtk_tree_selection_get_mode (s) != GTK_SELECTION_MULTIPLE && (f & QItemSelectionModel::Select)) f |= QItemSelectionModel::Clear;
  sm->select (a->index_of (r), f | QItemSelectionModel::Rows);
  if (f & QItemSelectionModel::Select) sm->setCurrentIndex (a->index_of (r), QItemSelectionModel::NoUpdate);
}

void gtk_tree_selection_select_iter (GtkTreeSelection *s, GtkTreeIter *iter)
{
  if (GtkQtItemModel *a = sel_adapter (s)) select_row (s, a->node_of_iter (iter), QItemSelectionModel::Select);
}

void gtk_tree_selection_unselect_iter (GtkTreeSelection *s, GtkTreeIter *iter)
{
  if (GtkQtItemModel *a = sel_adapter (s)) select_row (s, a->node_of_iter (iter), QItemSelectionModel::Deselect);
}

void gtk_tree_selection_select_path (GtkTreeSelection *s, GtkTreePath *path)
{
  if (GtkQtItemModel *a = sel_adapter (s)) select_row (s, a->node_at (path), QItemSelectionModel::Select);
}

void gtk_tree_selection_select_all (GtkTreeSelection *s)
{
  if (auto *tv = s->view ? gtkqt_q<QTreeView> (GTK_WIDGET (s->view)) : nullptr) tv->selectAll ();
}

void gtk_tree_selection_unselect_all (GtkTreeSelection *s) { if (QItemSelectionModel *sm = sel_model (s)) sm->clearSelection (); }

gboolean gtk_tree_selection_iter_is_selected (GtkTreeSelection *s, GtkTreeIter *iter)
{
  GtkQtItemModel *a = sel_adapter (s);
  return a && selected_rows (s).contains (a->node_of_iter (iter));
}

GtkTreeView *gtk_tree_selection_get_tree_view (GtkTreeSelection *s) { return s->view; }

} /* extern "C" */

/* ======================================================================
 * GtkCellLayout + combo boxes with a model
 * ====================================================================== */
static QList<Cell> *layout_cells (GtkCellLayout *l)
{
  if (GTK_IS_TREE_VIEW_COLUMN (l)) return &cd (l)->cells;
  auto *cells = static_cast<QList<Cell> *> (g_object_get_data (G_OBJECT (l), "gtkqt-cells"));
  if (!cells) {
    cells = new QList<Cell>;
    g_object_set_data_full (G_OBJECT (l), "gtkqt-cells", cells, [] (gpointer p) {
      auto *c = static_cast<QList<Cell> *> (p);
      cells_clear (*c);
      delete c;
    });
  }
  return cells;
}

struct SeparatorFunc {
  GtkTreeViewRowSeparatorFunc func;
  gpointer data;
  GDestroyNotify destroy;
  ~SeparatorFunc () { if (destroy) destroy (data); }
};

/* a new look for the rows (cells, attributes, separators) keeps the
 * active row; it is not a change of the selection */
static void icon_cells_changed (GtkIconView *v);
static void cell_view_changed (GtkWidget *w);
static GtkWidget *combo_cell_view (GtkCellLayout *l);
/* a combo box whose text cell ellipsizes can be as narrow as "…" (GIMP's
 * "Blend Color Space" in the paint options) */
bool gtkqt_combo_ellipsizes (GtkWidget *combo)
{
  if (!combo || !GTK_IS_COMBO_BOX (combo)) return false;
  /* GTK 2: the face shows the cells of its cell view (GIMP 2.10's mode menu) */
  GtkWidget *cv = combo_cell_view (GTK_CELL_LAYOUT (combo));
  for (const Cell &c : *layout_cells (GTK_CELL_LAYOUT (cv ? cv : combo)))
    if (rd (G_OBJECT (c.renderer))->kind == R_TEXT && rd (G_OBJECT (c.renderer))->ellipsize != PANGO_ELLIPSIZE_NONE) return true;
  return false;
}

/* a combo box whose face shows only pixbuf cells (GIMP 2.10's icon-only
 * enum combos) is as wide as its icons, not as its rows' labels */
bool gtkqt_combo_icon_only (GtkWidget *combo)
{
  if (!combo || !GTK_IS_COMBO_BOX (combo)) return false;
  GtkWidget *cv = combo_cell_view (GTK_CELL_LAYOUT (combo));
  QList<Cell> *cells = layout_cells (GTK_CELL_LAYOUT (cv ? cv : combo));
  bool any = false;
  for (const Cell &c : *cells) {
    int k = rd (G_OBJECT (c.renderer))->kind;
    if (k != R_PIXBUF) return false;
    any = true;
  }
  return any;
}

/* draws prepared cells into r (laid out as GtkCellAreaBox does) */
static void paint_cells (QList<Cell> *cells, GtkWidget *w, QPainter *p, const QRect &r, bool enabled, qreal dpr)
{
  if (r.isEmpty ()) return;
  QVector<QRect> areas = GtkQtCellDelegate::layout_cells (cells, w, QRect (0, 0, r.width (), r.height ()));
  guint flags = enabled ? 0 : GTK_CELL_RENDERER_INSENSITIVE;
  QImage img (QSize (qCeil (r.width () * dpr), qCeil (r.height () * dpr)), QImage::Format_ARGB32_Premultiplied);
  img.setDevicePixelRatio (dpr);
  img.fill (Qt::transparent);
  cairo_surface_t *surf = cairo_image_surface_create_for_data (img.bits (), CAIRO_FORMAT_ARGB32, img.width (), img.height (),
                                                               img.bytesPerLine ());
  cairo_surface_set_device_scale (surf, dpr, dpr);
  cairo_t *cr = cairo_create (surf);
  for (int k = 0; k < cells->size (); k++) {
    GtkCellRenderer *c = (*cells)[k].renderer;
    if (!c->visible || areas[k].isEmpty ()) continue;
    GdkRectangle area = { areas[k].x (), areas[k].y (), areas[k].width (), areas[k].height () };
    cairo_save (cr);
    cairo_rectangle (cr, area.x, area.y, area.width, area.height);
    cairo_clip (cr);
    gtk_cell_renderer_render (c, cr, w, &area, &area, (GtkCellRendererState) flags);
    cairo_restore (cr);
  }
  cairo_destroy (cr);
  cairo_surface_flush (surf);
  cairo_surface_destroy (surf);
  p->drawImage (r.topLeft (), img);
}

static void cells_prepare_row (QList<Cell> &cells, GObject *layout, GtkTreeModel *model, GtkTreeIter *it);

/* GTK 2: a combo box's face is a GtkCellView, its bin child; cells packed
 * into the combo go into it too, and programs may pack it alone (GIMP 2.10
 * shows other cells on the face than in the popup) */
static GtkWidget *combo_cell_view (GtkCellLayout *l)
{
  return GTK_IS_COMBO_BOX (l) ? (GtkWidget *) g_object_get_data (G_OBJECT (l), "gtkqt-cell-view-child") : nullptr;
}

void gtkqt_combo_make_cell_view (GtkWidget *combo)
{
  if (g_object_get_data (G_OBJECT (combo), "gtkqt-cell-view-child")) return;
  GtkWidget *cv = gtk_cell_view_new ();
  g_object_ref_sink (cv);
  cv->parent = combo;
  cv->priv->visible = true;
  cv->flags |= GTK_VISIBLE;
  GTK_BIN (combo)->child = cv;
  g_object_set_data_full (G_OBJECT (combo), "gtkqt-cell-view-child", cv, [] (gpointer p) {
    auto *v = (GtkWidget *) p;
    v->parent = nullptr;
    g_object_run_dispose (G_OBJECT (v));
    g_object_unref (v);
  });
}

void gtkqt_combo_drop_cell_view (GtkWidget *combo)
{
  if (GTK_IS_BIN (combo) && GTK_BIN (combo)->child == combo_cell_view (GTK_CELL_LAYOUT (combo))) GTK_BIN (combo)->child = nullptr;
  g_object_set_data (G_OBJECT (combo), "gtkqt-cell-view-child", nullptr);
}

/* a combo box with cells packed at the end (GIMP's "Mode ... Normal":
 * a label at the start, the value right-aligned at the end) draws its
 * current row with the cells laid out as GtkCellAreaBox does; false when
 * Qt's own face (icon and text) will do */
/* the widest row as the face's cells draw it (GTK 2: the cell view's
 * cells, with their padding), or 0 when Qt's own text measure applies */
int gtkqt_combo_cells_width (GtkWidget *combo)
{
  if (!combo || !GTK_IS_COMBO_BOX (combo)) return 0;
  GtkWidget *cv = combo_cell_view (GTK_CELL_LAYOUT (combo));
  if (!cv) return 0;
  QList<Cell> *cells = layout_cells (GTK_CELL_LAYOUT (cv));
  GtkTreeModel *model = gtk_combo_box_get_model (GTK_COMBO_BOX (combo));
  if (cells->isEmpty () || !model) return 0;
  int best = 0, n = 0;
  GtkTreeIter it;
  for (gboolean ok = gtk_tree_model_get_iter_first (model, &it); ok && n < 500; ok = gtk_tree_model_iter_next (model, &it), n++) {
    cells_prepare_row (*cells, G_OBJECT (combo), model, &it);
    int w = 0;
    for (const Cell &c : *cells) {
      if (!c.renderer->visible) continue;
      GtkRequisition nat;
      gtk_cell_renderer_get_preferred_size (c.renderer, combo, nullptr, &nat);
      w += nat.width;
    }
    best = qMax (best, w);
  }
  return best;
}

bool gtkqt_combo_paint_cells (GtkWidget *combo, QPainter *p, const QRect &r, bool enabled)
{
  if (!combo || !GTK_IS_COMBO_BOX (combo)) return false;
  if (GtkWidget *cv = combo_cell_view (GTK_CELL_LAYOUT (combo))) {
    /* GTK 2: the face shows the cell view's cells for the active row */
    QList<Cell> *cells = layout_cells (GTK_CELL_LAYOUT (cv));
    GtkTreeModel *model = gtk_combo_box_get_model (GTK_COMBO_BOX (combo));
    GtkTreeIter it;
    if (cells->isEmpty () || !model || !gtk_combo_box_get_active_iter (GTK_COMBO_BOX (combo), &it)) return !cells->isEmpty () && model;
    cells_prepare_row (*cells, G_OBJECT (combo), model, &it);
    auto *qc = gtkqt_q<QComboBox> (combo);
    paint_cells (cells, combo, p, r, enabled, qc ? qc->devicePixelRatioF () : 1.0);
    return true;
  }
  bool any_end = false;
  for (const Cell &c : *layout_cells (GTK_CELL_LAYOUT (combo))) any_end |= c.end;
  if (!any_end) return false;
  auto *qc = gtkqt_q<QComboBox> (combo);
  auto *a = qc ? dynamic_cast<GtkQtItemModel *> (qc->model ()) : nullptr;
  if (!a || qc->currentIndex () < 0 || r.isEmpty ()) return false;
  QModelIndex i = a->index (qc->currentIndex (), qc->modelColumn (), qc->rootModelIndex ());
  QList<Cell> *cells = i.isValid () ? a->prepared (i) : nullptr;
  if (!cells) return false;
  QVector<QRect> areas = GtkQtCellDelegate::layout_cells (cells, combo, QRect (0, 0, r.width (), r.height ()));
  guint flags = enabled ? 0 : GTK_CELL_RENDERER_INSENSITIVE;
  qreal dpr = qc->devicePixelRatioF ();
  QImage img (QSize (qCeil (r.width () * dpr), qCeil (r.height () * dpr)), QImage::Format_ARGB32_Premultiplied);
  img.setDevicePixelRatio (dpr);
  img.fill (Qt::transparent);
  cairo_surface_t *surf = cairo_image_surface_create_for_data (img.bits (), CAIRO_FORMAT_ARGB32, img.width (), img.height (),
                                                               img.bytesPerLine ());
  cairo_surface_set_device_scale (surf, dpr, dpr);
  cairo_t *cr = cairo_create (surf);
  for (int k = 0; k < cells->size (); k++) {
    GtkCellRenderer *c = (*cells)[k].renderer;
    if (!c->visible || areas[k].isEmpty ()) continue;
    GdkRectangle area = { areas[k].x (), areas[k].y (), areas[k].width (), areas[k].height () };
    cairo_save (cr);
    cairo_rectangle (cr, area.x, area.y, area.width, area.height);
    cairo_clip (cr);
    gtk_cell_renderer_render (c, cr, combo, &area, &area, (GtkCellRendererState) flags);
    cairo_restore (cr);
  }
  cairo_destroy (cr);
  cairo_surface_flush (surf);
  cairo_surface_destroy (surf);
  p->drawImage (r.topLeft (), img);
  return true;
}

static void combo_refresh (GtkComboBox *combo)
{
  auto *c = gtkqt_q<QComboBox> (GTK_WIDGET (combo));
  auto *a = c ? dynamic_cast<GtkQtItemModel *> (c->model ()) : nullptr;
  if (!a) return;
  int idx = c->currentIndex ();
  QSignalBlocker block (c);
  a->reset ();
  c->setCurrentIndex (idx < c->count () ? idx : -1);
}

extern "C" {

static void cell_layout_pack (GtkCellLayout *l, GtkCellRenderer *cell, gboolean expand, bool end)
{
  cells_pack (*layout_cells (l), cell, expand, end);
  if (GtkWidget *cv = combo_cell_view (l)) cell_layout_pack (GTK_CELL_LAYOUT (cv), cell, expand, end);
  if (GTK_IS_COMBO_BOX (l)) combo_refresh (GTK_COMBO_BOX (l));
  else if (GTK_IS_ICON_VIEW (l)) icon_cells_changed (GTK_ICON_VIEW (l));
  else if (GTK_IS_CELL_VIEW (l)) cell_view_changed (GTK_WIDGET (l));
}

void gtk_cell_layout_pack_start (GtkCellLayout *l, GtkCellRenderer *cell, gboolean expand) { cell_layout_pack (l, cell, expand, false); }
void gtk_cell_layout_pack_end (GtkCellLayout *l, GtkCellRenderer *cell, gboolean expand) { cell_layout_pack (l, cell, expand, true); }

void gtk_cell_layout_add_attribute (GtkCellLayout *l, GtkCellRenderer *cell, const gchar *attribute, gint column)
{
  for (Cell &c : *layout_cells (l)) if (c.renderer == cell) c.attrs << qMakePair (QByteArray (attribute), column);
  if (GtkWidget *cv = combo_cell_view (l)) gtk_cell_layout_add_attribute (GTK_CELL_LAYOUT (cv), cell, attribute, column);
  if (GTK_IS_COMBO_BOX (l)) combo_refresh (GTK_COMBO_BOX (l));
}

void gtk_cell_layout_set_attributes (GtkCellLayout *l, GtkCellRenderer *cell, ...)
{
  QList<Cell> *cells = layout_cells (l);
  for (Cell &c : *cells) if (c.renderer == cell) c.attrs.clear ();
  va_list ap;
  va_start (ap, cell);
  cells_add_attributes (*cells, cell, ap);
  va_end (ap);
  if (GtkWidget *cv = combo_cell_view (l)) {
    /* the same attributes on the face's cell */
    QList<Cell> *vc = layout_cells (GTK_CELL_LAYOUT (cv));
    for (const Cell &c : *cells)
      if (c.renderer == cell)
        for (Cell &d : *vc) if (d.renderer == cell) d.attrs = c.attrs;
    cell_view_changed (cv);
  }
  if (GTK_IS_COMBO_BOX (l)) combo_refresh (GTK_COMBO_BOX (l));
  else if (GTK_IS_ICON_VIEW (l)) icon_cells_changed (GTK_ICON_VIEW (l));
  else if (GTK_IS_CELL_VIEW (l)) cell_view_changed (GTK_WIDGET (l));
}

void gtk_cell_layout_clear (GtkCellLayout *l)
{
  cells_clear (*layout_cells (l));
  if (GtkWidget *cv = combo_cell_view (l)) gtk_cell_layout_clear (GTK_CELL_LAYOUT (cv));
  if (GTK_IS_CELL_VIEW (l)) cell_view_changed (GTK_WIDGET (l));
}

void gtk_cell_layout_clear_attributes (GtkCellLayout *l, GtkCellRenderer *cell)
{
  for (Cell &c : *layout_cells (l)) if (c.renderer == cell) c.attrs.clear ();
  if (GtkWidget *cv = combo_cell_view (l)) gtk_cell_layout_clear_attributes (GTK_CELL_LAYOUT (cv), cell);
  if (GTK_IS_COMBO_BOX (l)) combo_refresh (GTK_COMBO_BOX (l));
  else if (GTK_IS_TREE_VIEW_COLUMN (l)) column_changed ((GtkTreeViewColumn *) l);
}

GList *gtk_cell_layout_get_cells (GtkCellLayout *l)
{
  GList *out = nullptr;
  for (Cell &c : *layout_cells (l)) out = g_list_append (out, c.renderer);
  return out;
}

/* the layout's data function: like a column's (the layout comes first) */
void gtk_cell_layout_set_cell_data_func (GtkCellLayout *l, GtkCellRenderer *cell, GtkCellLayoutDataFunc func, gpointer data,
                                         GDestroyNotify destroy)
{
  for (Cell &c : *layout_cells (l))
    if (c.renderer == cell) {
      if (c.func_destroy) c.func_destroy (c.func_data);
      c.func = (GtkTreeCellDataFunc) (gpointer) func;
      c.func_data = data;
      c.func_destroy = destroy;
    }
  /* the face uses the same function; the combo keeps the data */
  if (GtkWidget *cv = combo_cell_view (l)) gtk_cell_layout_set_cell_data_func (GTK_CELL_LAYOUT (cv), cell, func, data, nullptr);
  if (GTK_IS_COMBO_BOX (l)) combo_refresh (GTK_COMBO_BOX (l));
  else if (GTK_IS_TREE_VIEW_COLUMN (l)) column_changed ((GtkTreeViewColumn *) l);
}

void gtk_combo_box_set_row_separator_func (GtkComboBox *combo, GtkTreeViewRowSeparatorFunc func, gpointer data, GDestroyNotify destroy)
{
  g_object_set_data_full (G_OBJECT (combo), "gtkqt-row-separator", new SeparatorFunc { func, data, destroy },
                          [] (gpointer p) { delete static_cast<SeparatorFunc *> (p); });
  combo_refresh (combo);
}

/* GTK lays a wrapped popup out as a grid; Qt's combo popup is a list */
void gtk_combo_box_set_wrap_width (GtkComboBox *combo, gint width)
{
  g_object_set_data (G_OBJECT (combo), "gtkqt-wrap-width", GINT_TO_POINTER (width));
  if (auto *c = gtkqt_q<QComboBox> (GTK_WIDGET (combo))) c->setMaxVisibleItems (width > 1 ? qMax (10, width * 5) : 10);
}
gint gtk_combo_box_get_wrap_width (GtkComboBox *combo) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (combo), "gtkqt-wrap-width")); }

GtkWidget *gtk_combo_box_new_with_model (GtkTreeModel *model)
{
  GtkWidget *w = gtk_combo_box_new ();
  gtk_combo_box_set_model (GTK_COMBO_BOX (w), model);
  return w;
}

void gtk_combo_box_set_model (GtkComboBox *combo, GtkTreeModel *model)
{
  auto *c = gtkqt_q<QComboBox> (GTK_WIDGET (combo));
  if (!c || !model) return;
  g_object_ref (model);
  g_object_set_data_full (G_OBJECT (combo), "gtkqt-tree-model", model, g_object_unref);
  auto *a = new GtkQtItemModel (model);
  a->setParent (c);
  GObject *self = G_OBJECT (combo);
  a->columns = [self] { return QList<GObject *> { self }; };
  a->cells_of = [] (GObject *o) -> QList<Cell> * { return layout_cells ((GtkCellLayout *) o); };
  a->is_separator = [self, model] (GtkTreeIter *it) {
    auto *sep = static_cast<SeparatorFunc *> (g_object_get_data (self, "gtkqt-row-separator"));
    return sep && sep->func && sep->func (model, it, sep->data);
  };
  QSignalBlocker block (c);
  c->setModel (a);
  c->setCurrentIndex (-1);
}

/* A text combo's items live in the QComboBox until a program asks for its
 * model; from then on, as in GTK, they are a GtkListStore (text, id) */
GtkTreeModel *gtk_combo_box_get_model (GtkComboBox *combo)
{
  auto *m = (GtkTreeModel *) g_object_get_data (G_OBJECT (combo), "gtkqt-tree-model");
  if (m || !GTK_IS_COMBO_BOX_TEXT (combo)) return m;
  auto *c = gtkqt_q<QComboBox> (GTK_WIDGET (combo));
  if (!c) return nullptr;
  GtkListStore *store = gtk_list_store_new (2, G_TYPE_STRING, G_TYPE_STRING);
  for (int i = 0; i < c->count (); i++) {
    GtkTreeIter it;
    QVariant id = c->itemData (i);
    gtk_list_store_append (store, &it);
    gtk_list_store_set (store, &it, 0, c->itemText (i).toUtf8 ().constData (),
                        1, id.isValid () ? id.toString ().toUtf8 ().constData () : nullptr, -1);
  }
  int cur = c->currentIndex ();
  QString text = c->isEditable () ? c->currentText () : QString ();
  GtkCellRenderer *r = gtk_cell_renderer_text_new ();
  gtk_cell_layout_pack_start (GTK_CELL_LAYOUT (combo), r, TRUE);
  gtk_cell_layout_add_attribute (GTK_CELL_LAYOUT (combo), r, "text", 0);
  gtk_combo_box_set_model (combo, GTK_TREE_MODEL (store));
  g_object_unref (store);
  g_object_set_data (G_OBJECT (combo), "gtkqt-text-store", store);
  QSignalBlocker block (c);
  c->setCurrentIndex (cur);
  if (c->isEditable ()) c->setEditText (text);
  return GTK_TREE_MODEL (store);
}

gboolean gtk_combo_box_get_active_iter (GtkComboBox *combo, GtkTreeIter *iter)
{
  auto *c = gtkqt_q<QComboBox> (GTK_WIDGET (combo));
  GtkTreeModel *m = gtk_combo_box_get_model (combo);
  if (!c || !m || c->currentIndex () < 0) return FALSE;
  return gtk_tree_model_iter_nth_child (m, iter, nullptr, c->currentIndex ());
}

void gtk_combo_box_set_active_iter (GtkComboBox *combo, GtkTreeIter *iter)
{
  GtkTreeModel *m = gtk_combo_box_get_model (combo);
  GtkTreePath *p = m && iter ? gtk_tree_model_get_path (m, iter) : nullptr;
  gtk_combo_box_set_active (combo, p ? gtk_tree_path_get_indices (p)[0] : -1);
  gtk_tree_path_free (p);
}

void gtk_combo_box_set_entry_text_column (GtkComboBox *combo, gint text_column)
{
  QList<Cell> *cells = layout_cells ((GtkCellLayout *) combo);
  if (cells->isEmpty ()) {
    GtkCellRenderer *r = gtk_cell_renderer_text_new ();
    cells_pack (*cells, r);
    (*cells)[0].attrs << qMakePair (QByteArray ("text"), text_column);
  }
  combo_refresh (combo);
}

void gtk_combo_box_set_id_column (GtkComboBox *combo, gint id_column)
{
  g_object_set_data (G_OBJECT (combo), "gtkqt-id-column", GINT_TO_POINTER (id_column + 1));
  g_object_notify (G_OBJECT (combo), "id-column");
}
gint gtk_combo_box_get_id_column (GtkComboBox *combo)
{
  return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (combo), "gtkqt-id-column")) - 1;
}

} /* extern "C" */

/* ======================================================================
 * GtkEntryCompletion
 *
 * GTK's matching rules (minimum key length, case-insensitive prefix or the
 * program's match function) pick rows of any GtkTreeModel; the matches are
 * shown by a QCompleter popup in unfiltered mode, so Qt only displays and
 * navigates them. Choosing one emits match-selected, whose default handler
 * puts the row's text in the entry, so programs can take over as in GTK.
 * ====================================================================== */
struct _GtkEntryCompletion {
  GObject parent;
  GtkTreeModel *model;
  GtkWidget *entry;                      /* weak */
  gint text_column, minimum_key_length;
  gboolean inline_completion, inline_selection, popup_completion, popup_set_width, popup_single_match;
  GtkEntryCompletionMatchFunc match_func;
  gpointer match_data;
  GDestroyNotify match_notify;
  gchar *prefix;                         /* the key of the last completion */
  QPointer<QCompleter> *completer;
  QStringList *texts;                    /* the matches shown, and their rows */
  QStringList *paths;
};
typedef struct { GObjectClass parent_class; } GtkEntryCompletionClass;

G_DEFINE_TYPE (GtkEntryCompletion, gtk_entry_completion, G_TYPE_OBJECT)

static void completion_init_fields (GtkEntryCompletion *c)
{
  c->text_column = -1;
  c->minimum_key_length = 1;
  c->popup_completion = c->popup_set_width = c->popup_single_match = TRUE;
  c->completer = new QPointer<QCompleter>;
  c->texts = new QStringList;
  c->paths = new QStringList;
}
static void gtk_entry_completion_init (GtkEntryCompletion *c) { completion_init_fields (c); }

static void completion_detach (GtkEntryCompletion *c)
{
  if (*c->completer) {
    QCompleter *q = *c->completer;
    if (QAbstractItemView *p = q->popup ()) p->hide ();
    q->deleteLater ();
  }
  *c->completer = nullptr;
  if (c->entry) g_object_remove_weak_pointer (G_OBJECT (c->entry), (gpointer *) &c->entry);
  c->entry = nullptr;
}

static void completion_finalize (GObject *o)
{
  GtkEntryCompletion *c = GTK_ENTRY_COMPLETION (o);
  completion_detach (c);
  if (c->model) g_object_unref (c->model);
  if (c->match_notify) c->match_notify (c->match_data);
  g_free (c->prefix);
  delete c->completer;
  delete c->texts;
  delete c->paths;
  G_OBJECT_CLASS (gtk_entry_completion_parent_class)->finalize (o);
}

static gchar *completion_row_text (GtkEntryCompletion *c, GtkTreeIter *it)
{
  if (c->text_column < 0) return nullptr;
  gchar *s = nullptr;
  GValue v = G_VALUE_INIT;
  gtk_tree_model_get_value (c->model, it, c->text_column, &v);
  if (G_VALUE_HOLDS_STRING (&v)) s = g_value_dup_string (&v);
  g_value_unset (&v);
  return s;
}

static gboolean completion_default_match (GtkEntryCompletion *c, const gchar *key, GtkTreeIter *it)
{
  gchar *text = completion_row_text (c, it);
  if (!text) return FALSE;
  QString t = QString::fromUtf8 (text).normalized (QString::NormalizationForm_D);
  g_free (text);
  return t.startsWith (QString::fromUtf8 (key).normalized (QString::NormalizationForm_D), Qt::CaseInsensitive);
}

/* fills texts/paths with the rows that match key */
static void completion_collect (GtkEntryCompletion *c, const gchar *key)
{
  c->texts->clear ();
  c->paths->clear ();
  if (!c->model) return;
  GtkTreeIter it;
  if (!gtk_tree_model_get_iter_first (c->model, &it)) return;
  do {
    gboolean ok = c->match_func ? c->match_func (c, key, &it, c->match_data) : completion_default_match (c, key, &it);
    if (!ok) continue;
    gchar *text = completion_row_text (c, &it);
    gchar *path = gtk_tree_model_get_string_from_iter (c->model, &it);
    *c->texts << QString::fromUtf8 (text ? text : "");
    *c->paths << QString::fromUtf8 (path);
    g_free (text);
    g_free (path);
  } while (gtk_tree_model_iter_next (c->model, &it));
}

static QLineEdit *completion_line (GtkEntryCompletion *c)
{
  return c->entry ? gtkqt_q<QLineEdit> (c->entry) : nullptr;
}

static void completion_choose (GtkEntryCompletion *c, int row)
{
  if (!c->model || row < 0 || row >= c->paths->size ()) return;
  GtkTreeIter it;
  if (!gtk_tree_model_get_iter_from_string (c->model, &it, c->paths->at (row).toUtf8 ().constData ())) return;
  gboolean handled = FALSE;
  g_signal_emit_by_name (c, "match-selected", c->model, &it, &handled);
}

static void completion_run (GtkEntryCompletion *c)
{
  QLineEdit *line = completion_line (c);
  if (!line) return;
  QByteArray key = line->text ().toUtf8 ();
  if (g_utf8_strlen (key.constData (), -1) < c->minimum_key_length) {
    if (*c->completer && (*c->completer)->popup ()) (*c->completer)->popup ()->hide ();
    return;
  }
  g_free (c->prefix);
  c->prefix = g_strdup (key.constData ());
  completion_collect (c, key.constData ());
  if (c->texts->isEmpty ()) {
    g_signal_emit_by_name (c, "no-matches");
    if (*c->completer && (*c->completer)->popup ()) (*c->completer)->popup ()->hide ();
    return;
  }
  if (c->inline_completion) gtk_entry_completion_insert_prefix (c);
  if (!c->popup_completion) return;
  if (c->texts->size () == 1 && !c->popup_single_match) return;
  if (!*c->completer) {
    QCompleter *q = new QCompleter (line);
    q->setWidget (line);
    q->setCompletionMode (QCompleter::UnfilteredPopupCompletion);
    q->setModel (new QStringListModel (q));
    QObject::connect (q, QOverload<const QModelIndex &>::of (&QCompleter::activated), q, [c] (const QModelIndex &i) {
      GtkQtEmitGuard guard;
      completion_choose (c, i.row ());
    });
    *c->completer = q;
  }
  QCompleter *q = *c->completer;
  static_cast<QStringListModel *> (q->model ())->setStringList (*c->texts);
  q->complete (c->popup_set_width ? QRect () : QRect (0, 0, q->popup ()->sizeHintForColumn (0) + 24, line->height ()));
}

static gboolean completion_real_match_selected (GtkEntryCompletion *c, GtkTreeModel *, GtkTreeIter *it)
{
  if (!c->entry) return FALSE;
  gchar *text = completion_row_text (c, it);
  if (!text) return FALSE;
  gtk_entry_set_text (GTK_ENTRY (c->entry), text);
  gtk_editable_set_position (GTK_EDITABLE (c->entry), -1);
  g_free (text);
  return TRUE;
}

/* inserts the part of prefix past what was typed, selected, as GTK does */
static gboolean completion_real_insert_prefix (GtkEntryCompletion *c, const gchar *prefix)
{
  QLineEdit *line = completion_line (c);
  if (!line || !prefix) return FALSE;
  QString typed = line->text (), full = QString::fromUtf8 (prefix);
  if (full.size () <= typed.size () || !full.startsWith (typed, Qt::CaseInsensitive)) return FALSE;
  int pos = typed.size ();
  QByteArray rest = full.mid (pos).toUtf8 ();
  gint p = pos;
  gtk_editable_insert_text (GTK_EDITABLE (c->entry), rest.constData (), -1, &p);
  gtk_editable_select_region (GTK_EDITABLE (c->entry), pos, p);
  return TRUE;
}

static void gtk_entry_completion_class_init (GtkEntryCompletionClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = completion_finalize;
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new_class_handler ("match-selected", t, G_SIGNAL_RUN_LAST, G_CALLBACK (completion_real_match_selected),
                              g_signal_accumulator_true_handled, nullptr, nullptr,
                              G_TYPE_BOOLEAN, 2, GTK_TYPE_TREE_MODEL, G_TYPE_POINTER);
  g_signal_new_class_handler ("insert-prefix", t, G_SIGNAL_RUN_LAST, G_CALLBACK (completion_real_insert_prefix),
                              g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 1, G_TYPE_STRING);
  g_signal_new ("cursor-on-match", t, G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled, nullptr, nullptr,
                G_TYPE_BOOLEAN, 2, GTK_TYPE_TREE_MODEL, G_TYPE_POINTER);
  g_signal_new ("action-activated", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_INT);
  g_signal_new ("no-matches", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_object ("model", nullptr, nullptr, GTK_TYPE_TREE_MODEL, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_completion_set_model (GTK_ENTRY_COMPLETION (o), (GtkTreeModel *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, GTK_ENTRY_COMPLETION (o)->model); });
  gtkqt_prop (klass, g_param_spec_int ("text-column", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_completion_set_text_column (GTK_ENTRY_COMPLETION (o), g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, GTK_ENTRY_COMPLETION (o)->text_column); });
  gtkqt_prop (klass, g_param_spec_int ("minimum-key-length", nullptr, nullptr, 0, G_MAXINT, 1, RW),
              [] (GObject *o, const GValue *v) { GTK_ENTRY_COMPLETION (o)->minimum_key_length = g_value_get_int (v); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, GTK_ENTRY_COMPLETION (o)->minimum_key_length); });
  gtkqt_prop (klass, g_param_spec_boolean ("inline-completion", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { GTK_ENTRY_COMPLETION (o)->inline_completion = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, GTK_ENTRY_COMPLETION (o)->inline_completion); });
  gtkqt_prop (klass, g_param_spec_boolean ("popup-completion", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { GTK_ENTRY_COMPLETION (o)->popup_completion = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, GTK_ENTRY_COMPLETION (o)->popup_completion); });
  gtkqt_prop (klass, g_param_spec_boolean ("inline-selection", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { GTK_ENTRY_COMPLETION (o)->inline_selection = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, GTK_ENTRY_COMPLETION (o)->inline_selection); });
  gtkqt_prop (klass, g_param_spec_boolean ("popup-set-width", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { GTK_ENTRY_COMPLETION (o)->popup_set_width = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, GTK_ENTRY_COMPLETION (o)->popup_set_width); });
  gtkqt_prop (klass, g_param_spec_boolean ("popup-single-match", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { GTK_ENTRY_COMPLETION (o)->popup_single_match = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, GTK_ENTRY_COMPLETION (o)->popup_single_match); });
}

extern "C" {

GtkEntryCompletion *gtk_entry_completion_new (void) { return (GtkEntryCompletion *) g_object_new (GTK_TYPE_ENTRY_COMPLETION, nullptr); }
GtkWidget *gtk_entry_completion_get_entry (GtkEntryCompletion *c) { return c->entry; }

void gtk_entry_completion_set_model (GtkEntryCompletion *c, GtkTreeModel *model)
{
  if (model) g_object_ref (model);
  if (c->model) g_object_unref (c->model);
  c->model = model;
  /* GTK picks the first string column once a model is there */
  if (model && c->text_column < 0)
    for (gint i = 0; i < gtk_tree_model_get_n_columns (model); i++)
      if (gtk_tree_model_get_column_type (model, i) == G_TYPE_STRING) { c->text_column = i; break; }
}
GtkTreeModel *gtk_entry_completion_get_model (GtkEntryCompletion *c) { return c->model; }

void gtk_entry_completion_set_match_func (GtkEntryCompletion *c, GtkEntryCompletionMatchFunc func, gpointer data, GDestroyNotify notify)
{
  if (c->match_notify) c->match_notify (c->match_data);
  c->match_func = func;
  c->match_data = data;
  c->match_notify = notify;
}
void gtk_entry_completion_set_minimum_key_length (GtkEntryCompletion *c, gint length) { c->minimum_key_length = MAX (0, length); }
gint gtk_entry_completion_get_minimum_key_length (GtkEntryCompletion *c) { return c->minimum_key_length; }
void gtk_entry_completion_complete (GtkEntryCompletion *c) { completion_run (c); }

void gtk_entry_completion_insert_prefix (GtkEntryCompletion *c)
{
  gchar *prefix = gtk_entry_completion_compute_prefix (c, c->prefix ? c->prefix : "");
  gboolean handled = FALSE;
  if (prefix) g_signal_emit_by_name (c, "insert-prefix", prefix, &handled);
  g_free (prefix);
}

/* the longest common prefix of the matches for key */
gchar *gtk_entry_completion_compute_prefix (GtkEntryCompletion *c, const char *key)
{
  completion_collect (c, key ? key : "");
  if (c->texts->isEmpty ()) return nullptr;
  QString p = c->texts->first ();
  for (const QString &t : *c->texts) {
    int n = 0;
    while (n < p.size () && n < t.size () && p[n] == t[n]) n++;
    p.truncate (n);
  }
  return g_strdup (p.toUtf8 ().constData ());
}

void gtk_entry_completion_set_text_column (GtkEntryCompletion *c, gint column) { c->text_column = column; }
gint gtk_entry_completion_get_text_column (GtkEntryCompletion *c) { return c->text_column; }
void gtk_entry_completion_set_inline_completion (GtkEntryCompletion *c, gboolean v) { c->inline_completion = v; }
gboolean gtk_entry_completion_get_inline_completion (GtkEntryCompletion *c) { return c->inline_completion; }
void gtk_entry_completion_set_inline_selection (GtkEntryCompletion *c, gboolean v) { c->inline_selection = v; }
gboolean gtk_entry_completion_get_inline_selection (GtkEntryCompletion *c) { return c->inline_selection; }
void gtk_entry_completion_set_popup_completion (GtkEntryCompletion *c, gboolean v) { c->popup_completion = v; }
gboolean gtk_entry_completion_get_popup_completion (GtkEntryCompletion *c) { return c->popup_completion; }
void gtk_entry_completion_set_popup_set_width (GtkEntryCompletion *c, gboolean v) { c->popup_set_width = v; }
gboolean gtk_entry_completion_get_popup_set_width (GtkEntryCompletion *c) { return c->popup_set_width; }
void gtk_entry_completion_set_popup_single_match (GtkEntryCompletion *c, gboolean v) { c->popup_single_match = v; }
gboolean gtk_entry_completion_get_popup_single_match (GtkEntryCompletion *c) { return c->popup_single_match; }
const gchar *gtk_entry_completion_get_completion_prefix (GtkEntryCompletion *c) { return c->prefix; }

static void entry_completion_unset (gpointer data)
{
  GtkEntryCompletion *c = (GtkEntryCompletion *) data;
  completion_detach (c);
  g_object_unref (c);
}

void gtk_entry_set_completion (GtkEntry *entry, GtkEntryCompletion *completion)
{
  if (!GTK_IS_ENTRY (entry)) return;
  /* drops (and detaches) the previous one */
  g_object_set_data_full (G_OBJECT (entry), "gtkqt-completion", nullptr, nullptr);
  if (!completion) return;
  g_object_ref (completion);
  completion_detach (completion);
  completion->entry = GTK_WIDGET (entry);
  g_object_add_weak_pointer (G_OBJECT (entry), (gpointer *) &completion->entry);
  g_object_set_data_full (G_OBJECT (entry), "gtkqt-completion", completion, entry_completion_unset);
  /* typing (not set_text from the program) runs the completion */
  QLineEdit *line = gtkqt_q<QLineEdit> (GTK_WIDGET (entry));
  if (line && !line->property ("_gtkqt_completion").toBool ()) {
    line->setProperty ("_gtkqt_completion", true);
    QObject::connect (line, &QLineEdit::textEdited, line, [entry] (const QString &) {
      auto *c = (GtkEntryCompletion *) g_object_get_data (G_OBJECT (entry), "gtkqt-completion");
      if (!c) return;
      GtkQtEmitGuard guard;
      completion_run (c);
    });
  }
}

GtkEntryCompletion *gtk_entry_get_completion (GtkEntry *entry)
{
  return GTK_IS_ENTRY (entry) ? (GtkEntryCompletion *) g_object_get_data (G_OBJECT (entry), "gtkqt-completion") : nullptr;
}

} /* extern "C" */

/* ======================================================================
 * More of the GTK 2 tree API: selection ranges and select functions, the
 * view's coordinates, rows' drop positions
 * ====================================================================== */
extern "C" {

/* ---------- GtkTreeSelection ---------- */
void gtk_tree_selection_set_select_function (GtkTreeSelection *s, GtkTreeSelectionFunc func, gpointer data, GDestroyNotify destroy)
{
  if (s->func_destroy) s->func_destroy (s->func_data);
  s->func = func;
  s->func_data = data;
  s->func_destroy = destroy;
}
gboolean gtk_tree_selection_path_is_selected (GtkTreeSelection *s, GtkTreePath *path)
{
  GtkQtItemModel *a = sel_adapter (s);
  return a && path && selected_rows (s).contains (a->node_at (path));
}
void gtk_tree_selection_unselect_path (GtkTreeSelection *s, GtkTreePath *path)
{
  if (GtkQtItemModel *a = sel_adapter (s)) select_row (s, a->node_at (path), QItemSelectionModel::Deselect);
}
static void select_range (GtkTreeSelection *s, GtkTreePath *a, GtkTreePath *b, QItemSelectionModel::SelectionFlag f)
{
  QItemSelectionModel *sm = sel_model (s);
  QModelIndex ia = view_index (s->view, a), ib = view_index (s->view, b);
  if (!sm || !ia.isValid () || !ib.isValid ()) return;
  auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (s->view));
  /* rows in display order, across levels */
  QItemSelection sel;
  bool in = false;
  for (QModelIndex i = tv->indexAt (QPoint (0, 0)).isValid () ? tv->model ()->index (0, 0) : QModelIndex (); i.isValid (); i = tv->indexBelow (i)) {
    bool edge = i == ia || i == ib;
    if (edge || in) sel.select (i, i);
    if (edge && (ia != ib)) in = !in;
    if (edge && !in) break;
  }
  sm->select (sel, f | QItemSelectionModel::Rows);
}
void gtk_tree_selection_select_range (GtkTreeSelection *s, GtkTreePath *a, GtkTreePath *b) { select_range (s, a, b, QItemSelectionModel::Select); }
void gtk_tree_selection_unselect_range (GtkTreeSelection *s, GtkTreePath *a, GtkTreePath *b) { select_range (s, a, b, QItemSelectionModel::Deselect); }

/* ---------- GtkTreeView: columns ---------- */
GList *gtk_tree_view_get_columns (GtkTreeView *view)
{
  GList *l = nullptr;
  if (ViewData *d = vd (GTK_WIDGET (view))) for (GtkTreeViewColumn *c : d->columns) l = g_list_append (l, c);
  return l;
}

void gtk_tree_view_move_column_after (GtkTreeView *view, GtkTreeViewColumn *column, GtkTreeViewColumn *base)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d || !d->columns.contains (column) || column == base) return;
  d->columns.removeOne (column);
  d->columns.insert (base ? d->columns.indexOf (base) + 1 : 0, column);
  view_apply_columns (GTK_WIDGET (view));
  g_signal_emit_by_name (view, "columns-changed");
}

void gtk_tree_view_set_column_drag_function (GtkTreeView *view, GtkTreeViewColumnDropFunc func, gpointer data, GDestroyNotify destroy)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d) return;
  if (d->column_drop_destroy) d->column_drop_destroy (d->column_drop_data);
  d->column_drop = func;
  d->column_drop_data = data;
  d->column_drop_destroy = destroy;
}

void gtk_tree_view_set_expander_column (GtkTreeView *view, GtkTreeViewColumn *column)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d || d->expander_column == column) return;
  d->expander_column = column;
  if (auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view))) {
    int pos = column ? (int) d->columns.indexOf (column) : -1;
    tv->setTreePosition (pos < tv->header ()->count () ? pos : -1);
  }
}
GtkTreeViewColumn *gtk_tree_view_get_expander_column (GtkTreeView *view) { ViewData *d = vd (GTK_WIDGET (view)); return d ? d->expander_column : nullptr; }

/* ---------- rows ---------- */
void gtk_tree_view_collapse_row (GtkTreeView *view, GtkTreePath *path)
{
  auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view));
  QModelIndex i = view_index (view, path);
  if (tv && i.isValid ()) tv->collapse (i);
}
gboolean gtk_tree_view_row_expanded (GtkTreeView *view, GtkTreePath *path)
{
  auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view));
  QModelIndex i = view_index (view, path);
  return tv && i.isValid () && tv->isExpanded (i);
}
void gtk_tree_view_expand_to_path (GtkTreeView *view, GtkTreePath *path)
{
  auto *tv = gtkqt_q<QTreeView> (GTK_WIDGET (view));
  for (QModelIndex i = view_index (view, path); tv && i.isValid (); i = i.parent ()) tv->expand (i);
}

/* ---------- coordinates: widget (with the header), bin window (the
 * viewport, where row events come from) and tree (the whole list) ---------- */
static QTreeView *qtv (GtkTreeView *view) { return gtkqt_q<QTreeView> (GTK_WIDGET (view)); }

extern "C" {
/* where the column starts in the rows' (bin window) coordinates */
gint gtk_tree_view_column_get_x_offset (GtkTreeViewColumn *c)
{
  GtkWidget *v = cd (c)->view;
  QTreeView *tv = v ? qtv (GTK_TREE_VIEW (v)) : nullptr;
  ViewData *d = v ? vd (v) : nullptr;
  int i = d ? d->columns.indexOf (c) : -1;
  return tv && i >= 0 ? tv->header ()->sectionViewportPosition (i) : 0;
}
/* a cell's place in its column: the cells before it at their natural width */
gboolean gtk_tree_view_column_cell_get_position (GtkTreeViewColumn *c, GtkCellRenderer *cell, gint *x_offset, gint *width)
{
  /* in a view, as the cells are laid out over the column's width: an
   * expanding cell takes the space left (GIMP finds the clicked cell so) */
  GtkWidget *vw = cd (c)->view;
  ViewData *d = vw ? vd (vw) : nullptr;
  auto *tv = vw ? gtkqt_q<QTreeView> (vw) : nullptr;
  int ci = d ? (int) d->columns.indexOf (c) : -1;
  if (tv && ci >= 0 && ci < tv->header ()->count ()) {
    QList<Cell> &cells = cd (c)->cells;
    int k = 0;
    for (; k < cells.size (); k++) if (cells[k].renderer == cell) break;
    if (k == cells.size ()) return FALSE;
    int colw = tv->header ()->sectionSize (ci);
    if (ci == qMax (0, tv->treePosition ())) colw -= tv->indentation () * (tv->rootIsDecorated () ? 1 : 0);
    QVector<QRect> areas = GtkQtCellDelegate::layout_cells (&cells, vw, QRect (0, 0, qMax (0, colw), 1));
    if (x_offset) *x_offset = areas[k].x ();
    if (width) *width = cell->visible ? areas[k].width () : 0;
    return TRUE;
  }
  int x = 0;
  for (const Cell &k : cd (c)->cells) {
    gint mn = 0, nat = 0;
    if (k.renderer->visible) gtk_cell_renderer_get_preferred_width (k.renderer, cd (c)->view, &mn, &nat);
    if (k.renderer == cell) {
      if (x_offset) *x_offset = x;
      if (width) *width = k.renderer->visible ? nat : 0;
      return TRUE;
    }
    if (k.renderer->visible) x += nat;
  }
  return FALSE;
}
}

gboolean gtk_tree_view_get_path_at_pos (GtkTreeView *view, gint x, gint y, GtkTreePath **path, GtkTreeViewColumn **column,
                                        gint *cell_x, gint *cell_y)
{
  QTreeView *tv = qtv (view);
  ViewData *d = vd (GTK_WIDGET (view));
  if (path) *path = nullptr;
  if (column) *column = nullptr;
  QModelIndex i = tv && d && d->adapter ? tv->indexAt (QPoint (x, y)) : QModelIndex ();
  if (!i.isValid ()) return FALSE;
  QRect r = tv->visualRect (i);
  if (path) *path = d->adapter->path_of (d->adapter->node (i));
  if (column) *column = i.column () < d->columns.size () ? d->columns[i.column ()] : nullptr;
  if (cell_x) *cell_x = x - r.x ();
  if (cell_y) *cell_y = y - r.y ();
  return TRUE;
}

static QRect cell_rect (GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *column)
{
  QTreeView *tv = qtv (view);
  ViewData *d = vd (GTK_WIDGET (view));
  if (!tv || !d) return QRect ();
  int col = column ? d->columns.indexOf (column) : -1;
  QRect r;
  if (path) {
    QModelIndex i = view_index (view, path, qMax (col, 0));
    if (i.isValid ()) r = tv->visualRect (i);
  }
  if (col >= 0) { r.setX (tv->header ()->sectionViewportPosition (col)); r.setWidth (tv->header ()->sectionSize (col)); }
  else { r.setX (0); r.setWidth (0); }
  if (!path) { r.setY (0); r.setHeight (0); }
  return r;
}

void gtk_tree_view_get_cell_area (GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *column, GdkRectangle *rect)
{
  QRect r = cell_rect (view, path, column);
  if (rect) *rect = { r.x (), r.y (), r.width (), r.height () };
}
void gtk_tree_view_get_background_area (GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *column, GdkRectangle *rect)
{
  gtk_tree_view_get_cell_area (view, path, column, rect);
}

void gtk_tree_view_get_visible_rect (GtkTreeView *view, GdkRectangle *rect)
{
  QTreeView *tv = qtv (view);
  if (!rect) return;
  if (!tv) { *rect = {}; return; }
  *rect = { tv->horizontalScrollBar ()->value (), tv->verticalScrollBar ()->value (), tv->viewport ()->width (), tv->viewport ()->height () };
}

gboolean gtk_tree_view_get_visible_range (GtkTreeView *view, GtkTreePath **start, GtkTreePath **end)
{
  QTreeView *tv = qtv (view);
  if (start) *start = nullptr;
  if (end) *end = nullptr;
  if (!tv) return FALSE;
  QModelIndex a = tv->indexAt (QPoint (1, 1)), b = tv->indexAt (QPoint (1, tv->viewport ()->height () - 2));
  if (!a.isValid ()) return FALSE;
  if (!b.isValid ()) {
    /* the list ends above the bottom: its last visible row */
    b = a;
    for (QModelIndex n = tv->indexBelow (b); n.isValid (); n = tv->indexBelow (n)) b = n;
  }
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d || !d->adapter) return FALSE;
  if (start) *start = d->adapter->path_of (d->adapter->node (a));
  if (end) *end = d->adapter->path_of (d->adapter->node (b));
  return TRUE;
}

void gtk_tree_view_convert_bin_window_to_tree_coords (GtkTreeView *view, gint bx, gint by, gint *tx, gint *ty)
{
  QTreeView *tv = qtv (view);
  if (tx) *tx = bx + (tv ? tv->horizontalScrollBar ()->value () : 0);
  if (ty) *ty = by + (tv ? tv->verticalScrollBar ()->value () : 0);
}
void gtk_tree_view_convert_tree_to_bin_window_coords (GtkTreeView *view, gint tx, gint ty, gint *bx, gint *by)
{
  QTreeView *tv = qtv (view);
  if (bx) *bx = tx - (tv ? tv->horizontalScrollBar ()->value () : 0);
  if (by) *by = ty - (tv ? tv->verticalScrollBar ()->value () : 0);
}
void gtk_tree_view_convert_widget_to_bin_window_coords (GtkTreeView *view, gint wx, gint wy, gint *bx, gint *by)
{
  QTreeView *tv = qtv (view);
  QPoint o = tv ? tv->viewport ()->pos () : QPoint ();
  if (bx) *bx = wx - o.x ();
  if (by) *by = wy - o.y ();
}
void gtk_tree_view_convert_bin_window_to_widget_coords (GtkTreeView *view, gint bx, gint by, gint *wx, gint *wy)
{
  QTreeView *tv = qtv (view);
  QPoint o = tv ? tv->viewport ()->pos () : QPoint ();
  if (wx) *wx = bx + o.x ();
  if (wy) *wy = by + o.y ();
}
/* GTK 2's "widget" coordinates here are the bin window's */
void gtk_tree_view_widget_to_tree_coords (GtkTreeView *view, gint wx, gint wy, gint *tx, gint *ty)
{
  gtk_tree_view_convert_bin_window_to_tree_coords (view, wx, wy, tx, ty);
}
void gtk_tree_view_tree_to_widget_coords (GtkTreeView *view, gint tx, gint ty, gint *wx, gint *wy)
{
  gtk_tree_view_convert_tree_to_bin_window_coords (view, tx, ty, wx, wy);
}

void gtk_tree_view_scroll_to_point (GtkTreeView *view, gint tx, gint ty)
{
  QTreeView *tv = qtv (view);
  if (!tv) return;
  if (tx != -1) tv->horizontalScrollBar ()->setValue (tx);
  if (ty != -1) tv->verticalScrollBar ()->setValue (ty);
}

GdkWindow *gtk_tree_view_get_bin_window (GtkTreeView *view) { ViewData *d = vd (GTK_WIDGET (view)); return d ? d->bin_window : nullptr; }

GtkAdjustment *gtk_tree_view_get_hadjustment (GtkTreeView *view)
{
  QTreeView *tv = qtv (view);
  return tv ? gtkqt_scrollbar_adjustment (G_OBJECT (view), "gtkqt-hadj", tv->horizontalScrollBar ()) : nullptr;
}
GtkAdjustment *gtk_tree_view_get_vadjustment (GtkTreeView *view)
{
  QTreeView *tv = qtv (view);
  return tv ? gtkqt_scrollbar_adjustment (G_OBJECT (view), "gtkqt-vadj", tv->verticalScrollBar ()) : nullptr;
}

/* ---------- looks ---------- */
void gtk_tree_view_set_grid_lines (GtkTreeView *view, GtkTreeViewGridLines grid_lines)
{
  if (ViewData *d = vd (GTK_WIDGET (view))) d->grid_lines = grid_lines;
  if (QTreeView *tv = qtv (view)) tv->viewport ()->update ();
}
GtkTreeViewGridLines gtk_tree_view_get_grid_lines (GtkTreeView *view) { ViewData *d = vd (GTK_WIDGET (view)); return d ? d->grid_lines : GTK_TREE_VIEW_GRID_LINES_NONE; }
gboolean gtk_tree_view_get_headers_visible (GtkTreeView *view) { QTreeView *tv = qtv (view); return tv && !tv->isHeaderHidden (); }
gboolean gtk_tree_view_get_rules_hint (GtkTreeView *view) { QTreeView *tv = qtv (view); return tv && tv->alternatingRowColors (); }
gboolean gtk_tree_view_get_reorderable (GtkTreeView *) { return FALSE; }
void gtk_tree_view_set_fixed_height_mode (GtkTreeView *view, gboolean enable) { if (QTreeView *tv = qtv (view)) tv->setUniformRowHeights (enable || tv->uniformRowHeights ()); }
void gtk_tree_view_set_enable_tree_lines (GtkTreeView *, gboolean) {}
/* without expanders the first level takes no room for them; rows still
 * expand when the program asks */
void gtk_tree_view_set_show_expanders (GtkTreeView *view, gboolean enabled)
{
  g_object_set_data (G_OBJECT (view), "gtkqt-no-expanders", GINT_TO_POINTER (!enabled));
  if (QTreeView *tv = qtv (view)) tv->setRootIsDecorated (enabled);
}
gboolean gtk_tree_view_get_show_expanders (GtkTreeView *view) { return !g_object_get_data (G_OBJECT (view), "gtkqt-no-expanders"); }
void gtk_tree_view_set_level_indentation (GtkTreeView *view, gint indentation)
{
  if (QTreeView *tv = qtv (view)) tv->setIndentation (tv->style ()->pixelMetric (QStyle::PM_TreeViewIndentation) + indentation);
}
void gtk_tree_view_set_hover_selection (GtkTreeView *, gboolean) {}
void gtk_tree_view_set_rubber_banding (GtkTreeView *, gboolean) {}

/* ---------- drag and drop onto rows ---------- */
void gtk_tree_view_enable_model_drag_source (GtkTreeView *view, GdkModifierType mask, const GtkTargetEntry *targets, gint n, GdkDragAction actions)
{
  g_object_set_data (G_OBJECT (view), "gtkqt-tree-drag-source", GINT_TO_POINTER (1));
}
void gtk_tree_view_enable_model_drag_dest (GtkTreeView *view, const GtkTargetEntry *targets, gint n, GdkDragAction actions)
{
  gtk_drag_dest_set (GTK_WIDGET (view), GTK_DEST_DEFAULT_ALL, targets, n, actions);
}
void gtk_tree_view_unset_rows_drag_source (GtkTreeView *view) { g_object_set_data (G_OBJECT (view), "gtkqt-tree-drag-source", nullptr); }
void gtk_tree_view_unset_rows_drag_dest (GtkTreeView *view) { gtk_drag_dest_unset (GTK_WIDGET (view)); }

void gtk_tree_view_set_drag_dest_row (GtkTreeView *view, GtkTreePath *path, GtkTreeViewDropPosition pos)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (!d) return;
  if (d->drag_dest) gtk_tree_path_free (d->drag_dest);
  d->drag_dest = path ? gtk_tree_path_copy (path) : nullptr;
  d->drag_pos = pos;
  if (QTreeView *tv = qtv (view)) tv->viewport ()->update ();
}

void gtk_tree_view_get_drag_dest_row (GtkTreeView *view, GtkTreePath **path, GtkTreeViewDropPosition *pos)
{
  ViewData *d = vd (GTK_WIDGET (view));
  if (path) *path = d && d->drag_dest ? gtk_tree_path_copy (d->drag_dest) : nullptr;
  if (pos) *pos = d ? d->drag_pos : GTK_TREE_VIEW_DROP_BEFORE;
}

/* drag_x, drag_y as drag-motion gives them: the widget's coordinates */
gboolean gtk_tree_view_get_dest_row_at_pos (GtkTreeView *view, gint wx, gint wy, GtkTreePath **path, GtkTreeViewDropPosition *pos)
{
  QTreeView *tv = qtv (view);
  ViewData *d = vd (GTK_WIDGET (view));
  if (path) *path = nullptr;
  gint x = wx, y = wy;
  gtk_tree_view_convert_widget_to_bin_window_coords (view, wx, wy, &x, &y);
  QModelIndex i = tv && d && d->model ? tv->indexAt (QPoint (x, y)) : QModelIndex ();
  if (!i.isValid ()) return FALSE;
  QRect r = tv->visualRect (i);
  double f = r.height () > 0 ? double (y - r.y ()) / r.height () : 0;
  GtkTreeViewDropPosition p;
  if (gtk_tree_model_get_flags (d->model) & GTK_TREE_MODEL_LIST_ONLY) p = f < 0.5 ? GTK_TREE_VIEW_DROP_BEFORE : GTK_TREE_VIEW_DROP_AFTER;
  else p = f < 0.25 ? GTK_TREE_VIEW_DROP_BEFORE : f < 0.5 ? GTK_TREE_VIEW_DROP_INTO_OR_BEFORE
           : f < 0.75 ? GTK_TREE_VIEW_DROP_INTO_OR_AFTER : GTK_TREE_VIEW_DROP_AFTER;
  if (path) *path = d->adapter ? d->adapter->path_of (d->adapter->node (i)) : nullptr;
  if (pos) *pos = p;
  return TRUE;
}

} /* extern "C" */

/* "move-cursor": the keyboard's cursor moves (programs emit it too), the
 * cursor row selected as GTK does */
static gboolean tree_view_move_cursor (GtkTreeView *view, gint step, gint count)
{
  QTreeView *tv = qtv (view);
  QAbstractItemModel *m = tv ? tv->model () : nullptr;
  if (!m || m->rowCount () == 0 || count == 0) return FALSE;
  QModelIndex cur = tv->currentIndex (), to;
  auto last = [&] {
    QModelIndex l = m->index (m->rowCount () - 1, 0);
    while (tv->isExpanded (l) && m->rowCount (l) > 0) l = m->index (m->rowCount (l) - 1, 0, l);
    return l;
  };
  switch (step) {
  case GTK_MOVEMENT_BUFFER_ENDS:
    to = count < 0 ? m->index (0, 0) : last ();
    break;
  case GTK_MOVEMENT_PAGES:
  case GTK_MOVEMENT_DISPLAY_LINES:
  case GTK_MOVEMENT_PARAGRAPHS:
  case GTK_MOVEMENT_LOGICAL_POSITIONS: {
    int n = qAbs (count);
    if (step == GTK_MOVEMENT_PAGES) {
      int h = tv->sizeHintForRow (0);
      n *= qMax (1, h > 0 ? tv->viewport ()->height () / h - 1 : 10);
    }
    to = cur.isValid () ? cur.siblingAtColumn (0) : m->index (0, 0);
    for (int i = 0; i < n && cur.isValid (); i++) {
      QModelIndex nx = count > 0 ? tv->indexBelow (to) : tv->indexAbove (to);
      if (!nx.isValid ()) break;
      to = nx;
    }
    break;
  }
  default:
    return FALSE;
  }
  if (!to.isValid ()) return FALSE;
  tv->selectionModel ()->setCurrentIndex (to, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  tv->scrollTo (to);
  return TRUE;
}


/* ======================================================================
 * GTK 3 tree view extras
 * ====================================================================== */
extern "C" {

/* attributes then the data function, for one row: what drawing does */
void gtk_tree_view_column_cell_set_cell_data (GtkTreeViewColumn *column, GtkTreeModel *model, GtkTreeIter *iter,
                                              gboolean, gboolean)
{
  for (Cell &c : cd (column)->cells) {
    for (auto &a : c.attrs) {
      GParamSpec *ps = g_object_class_find_property (G_OBJECT_GET_CLASS (c.renderer), a.first.constData ());
      if (!ps || a.second < 0) continue;
      GValue mv = G_VALUE_INIT, v = G_VALUE_INIT;
      gtk_tree_model_get_value (model, iter, a.second, &mv);
      if (!G_IS_VALUE (&mv)) continue;
      g_value_init (&v, ps->value_type);
      if (g_value_type_transformable (G_VALUE_TYPE (&mv), ps->value_type) && g_value_transform (&mv, &v))
        g_object_set_property (G_OBJECT (c.renderer), a.first.constData (), &v);
      g_value_unset (&v);
      g_value_unset (&mv);
    }
    if (c.func) c.func (column, c.renderer, model, iter, c.func_data);
  }
}

gint gtk_tree_view_insert_column_with_data_func (GtkTreeView *view, gint position, const gchar *title, GtkCellRenderer *cell,
                                                 GtkTreeCellDataFunc func, gpointer data, GDestroyNotify dnotify)
{
  GtkTreeViewColumn *c = gtk_tree_view_column_new ();
  gtk_tree_view_column_set_title (c, title);
  gtk_tree_view_column_pack_start (c, cell, TRUE);
  gtk_tree_view_column_set_cell_data_func (c, cell, func, data, dnotify);
  return gtk_tree_view_insert_column (view, c, position);
}

/* the editing starts on the given cell (the column's first otherwise) */
void gtk_tree_view_set_cursor_on_cell (GtkTreeView *view, GtkTreePath *path, GtkTreeViewColumn *focus_column,
                                       GtkCellRenderer *focus_cell, gboolean start_editing)
{
  if (focus_column && focus_cell) g_object_set_data (G_OBJECT (focus_column), "gtkqt-focus-cell", focus_cell);
  gtk_tree_view_set_cursor (view, path, focus_column, start_editing);
}

/* blank: no row there, or outside every cell's content in it */
gboolean gtk_tree_view_is_blank_at_pos (GtkTreeView *view, gint x, gint y, GtkTreePath **path, GtkTreeViewColumn **column,
                                        gint *cell_x, gint *cell_y)
{
  GtkTreePath *p = nullptr;
  GtkTreeViewColumn *col = nullptr;
  gint cx = 0, cy = 0;
  gboolean row = gtk_tree_view_get_path_at_pos (view, x, y, &p, &col, &cx, &cy);
  gboolean blank = !row;
  if (row && col) {
    /* past the last cell's natural width is blank, as in GTK */
    GtkTreeModel *model = gtk_tree_view_get_model (view);
    GtkTreeIter it;
    int width = 0;
    if (model && gtk_tree_model_get_iter (model, &it, p)) {
      gtk_tree_view_column_cell_set_cell_data (col, model, &it, FALSE, FALSE);
      for (Cell &c : cd (col)->cells) {
        gint w = 0;
        gtk_cell_renderer_get_preferred_width (c.renderer, GTK_WIDGET (view), nullptr, &w);
        width += w;
      }
    }
    blank = width > 0 && cx > width;
  }
  if (path) *path = p; else if (p) gtk_tree_path_free (p);
  if (column) *column = col;
  if (cell_x) *cell_x = cx;
  if (cell_y) *cell_y = cy;
  return blank;
}

/* typing in the program's entry searches the rows, as GTK's own popup does */
void gtk_tree_view_set_search_entry (GtkTreeView *view, GtkEntry *entry)
{
  auto *old = (GtkEntry *) g_object_get_data (G_OBJECT (view), "gtkqt-search-entry");
  if (old) g_signal_handlers_disconnect_by_data (old, view);
  g_object_set_data (G_OBJECT (view), "gtkqt-search-entry", entry);
  if (!entry) return;
  g_signal_connect (entry, "changed", G_CALLBACK (+[] (GtkEditable *e, gpointer v) {
    GtkWidget *w = GTK_WIDGET (v);
    ViewData *d = vd (w);
    auto *tv = dynamic_cast<GtkQtTreeView *> (gtkqt_q<QTreeView> (w));
    if (!d || !tv || !d->adapter || !d->model) return;
    QByteArray key = QByteArray (gtk_entry_get_text (GTK_ENTRY (e)));
    if (key.isEmpty ()) return;
    if (d->search_column < 0 && !d->search_func) { tv->keyboardSearch (QString::fromUtf8 (key)); return; }
    for (QModelIndex i = tv->model ()->index (0, 0); i.isValid (); i = tv->indexBelow (i)) {
      GtkTreeIter it;
      if (d->adapter->iter_of (d->adapter->node (i), &it) && GtkQtTreeView::row_matches (d, key, &it)) {
        tv->setCurrentIndex (i);
        tv->scrollTo (i);
        return;
      }
    }
  }), view);
}
GtkEntry *gtk_tree_view_get_search_entry (GtkTreeView *view) { return (GtkEntry *) g_object_get_data (G_OBJECT (view), "gtkqt-search-entry"); }

} /* extern "C" */

/* ======================================================================
 * GtkIconView: QListView in icon mode, on the tree views' model adapter;
 * its cells are a cell layout's, painted by the same delegate
 * ====================================================================== */
struct IconData {
  GtkTreeModel *model = nullptr;
  QPointer<GtkQtItemModel> adapter;
  GtkSelectionMode mode = GTK_SELECTION_SINGLE;
  GtkOrientation orientation = GTK_ORIENTATION_VERTICAL;
  int columns = -1, item_width = -1, spacing = 0, row_spacing = 6, column_spacing = 6, margin = 6, item_padding = 6;
  int text_column = -1, markup_column = -1, pixbuf_column = -1, tooltip_column = -1;
  GtkCellRenderer *text_cell = nullptr, *pixbuf_cell = nullptr;
  bool reorderable = false, single_click = false;
  GdkWindow *bin_window = nullptr;
  GtkTreePath *drag_dest = nullptr;
  GtkIconViewDropPosition drag_pos = GTK_ICON_VIEW_NO_DROP;
  ~IconData () { if (drag_dest) gtk_tree_path_free (drag_dest); }
};
static IconData *icd (GtkIconView *v) { return v ? static_cast<IconData *> (v->priv) : nullptr; }

/* items laid out as GTK's: the picture above (or beside) the text, each
 * item item_padding wide inside, item_width wide when set */
class GtkQtIconDelegate : public GtkQtCellDelegate {
public:
  GtkIconView *view;
  GtkQtIconDelegate (GtkIconView *v, QObject *parent) : GtkQtCellDelegate (parent), view (v) {}
  void tune (QStyleOptionViewItem &o) const
  {
    IconData *d = icd (view);
    if (d->orientation == GTK_ORIENTATION_VERTICAL) {
      o.decorationPosition = QStyleOptionViewItem::Top;
      o.displayAlignment = Qt::AlignHCenter | Qt::AlignTop;
    } else {
      o.decorationPosition = QStyleOptionViewItem::Left;
      o.displayAlignment = Qt::AlignLeft | Qt::AlignVCenter;
    }
  }
  void paint (QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &i) const override
  {
    QStyleOptionViewItem o = opt;
    tune (o);
    int pad = icd (view)->item_padding;
    if (!custom_cells (i)) o.rect = o.rect.adjusted (pad, pad, -pad, -pad);
    GtkQtCellDelegate::paint (p, o, i);
  }
  QSize sizeHint (const QStyleOptionViewItem &opt, const QModelIndex &i) const override
  {
    QStyleOptionViewItem o = opt;
    tune (o);
    IconData *d = icd (view);
    QSize s = GtkQtCellDelegate::sizeHint (o, i);
    if (!custom_cells (i)) s += QSize (2 * d->item_padding, 2 * d->item_padding);
    else s += QSize (2 * d->item_padding, 2 * d->item_padding);
    if (d->item_width > 0) s.setWidth (d->item_width + 2 * d->item_padding);
    return s;
  }
};

class GtkQtIconListView : public QListView {
public:
  GtkIconView *view;
  explicit GtkQtIconListView (GtkIconView *v) : view (v) {}
  void relayout ()
  {
    IconData *d = icd (view);
    setSpacing (qMax (d->row_spacing, d->column_spacing) / 2);
    setViewportMargins (0, 0, 0, 0);
    setContentsMargins (0, 0, 0, 0);
    /* a fixed number of columns: the grid cell is the share of the width */
    if (d->columns > 0 && viewport ()->width () > 0) {
      int cw = (viewport ()->width () - 2 * d->margin) / d->columns;
      int h = 0;
      if (model () && model ()->rowCount ()) h = sizeHintForRow (0);
      setGridSize (QSize (qMax (cw, 1), h > 0 ? h + d->row_spacing : -1));
    } else {
      setGridSize (QSize ());
    }
    doItemsLayout ();
  }
  QSize sizeHint () const override
  {
    IconData *d = icd (view);
    QSize s = QListView::sizeHint ();
    if (d->columns > 0 && model () && model ()->rowCount ()) {
      int w = 0;
      for (int r = 0; r < model ()->rowCount (); r++) w = qMax (w, sizeHintForIndex (model ()->index (r, 0)).width ());
      int rows = (model ()->rowCount () + d->columns - 1) / d->columns;
      s = QSize (d->columns * (w + d->column_spacing) + 2 * d->margin + frameWidth () * 2,
                 rows * (sizeHintForRow (0) + d->row_spacing) + 2 * d->margin + frameWidth () * 2);
    }
    return s;
  }
  QSize minimumSizeHint () const override
  {
    IconData *d = icd (view);
    return d->columns > 0 ? QSize (sizeHint ().width (), QListView::minimumSizeHint ().height ()) : QListView::minimumSizeHint ();
  }
protected:
  void resizeEvent (QResizeEvent *e) override
  {
    QListView::resizeEvent (e);
    if (icd (view)->columns > 0) relayout ();
  }
  void scrollContentsBy (int dx, int dy) override
  {
    QListView::scrollContentsBy (dx, dy);
    /* bin window coordinates are the items' (they scroll with them) */
    if (IconData *d = icd (view))
      if (d->bin_window) { d->bin_window->origin_x = -horizontalOffset (); d->bin_window->origin_y = -verticalOffset (); }
  }
  /* reorderable: a drop moves the row in the list store, as GTK's does */
  void dropEvent (QDropEvent *e) override
  {
    IconData *d = icd (view);
    if (!d->reorderable || e->source () != this || !GTK_IS_LIST_STORE (d->model)) { QListView::dropEvent (e); return; }
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
    QModelIndex to = indexAt (e->position ().toPoint ());
#else
    QModelIndex to = indexAt (e->pos ());
#endif
    QModelIndex from = currentIndex ();
    e->setDropAction (Qt::IgnoreAction);
    e->accept ();
    if (!from.isValid () || from == to || !d->adapter) return;
    GtkTreeIter fi, ti;
    if (!d->adapter->iter_of (d->adapter->node (from), &fi)) return;
    if (to.isValid () && d->adapter->iter_of (d->adapter->node (to), &ti))
      (to.row () > from.row () ? gtk_list_store_move_after : gtk_list_store_move_before) (GTK_LIST_STORE (d->model), &fi, &ti);
    else
      gtk_list_store_move_before (GTK_LIST_STORE (d->model), &fi, nullptr);
  }
  void paintEvent (QPaintEvent *e) override
  {
    QListView::paintEvent (e);
    IconData *d = icd (view);
    if (!d->drag_dest || !d->adapter || d->drag_pos == GTK_ICON_VIEW_NO_DROP) return;
    QRect r = visualRect (d->adapter->index_of (d->adapter->node_at (d->drag_dest)));
    if (r.isEmpty ()) return;
    QPainter p (viewport ());
    p.setPen (QPen (palette ().color (QPalette::Text), 2));
    switch (d->drag_pos) {
    case GTK_ICON_VIEW_DROP_LEFT: p.drawLine (r.topLeft (), r.bottomLeft ()); break;
    case GTK_ICON_VIEW_DROP_RIGHT: p.drawLine (r.topRight (), r.bottomRight ()); break;
    case GTK_ICON_VIEW_DROP_ABOVE: p.drawLine (r.topLeft (), r.topRight ()); break;
    case GTK_ICON_VIEW_DROP_BELOW: p.drawLine (r.bottomLeft (), r.bottomRight ()); break;
    default: p.drawRect (r.adjusted (1, 1, -1, -1));
    }
  }
};

static GtkQtIconListView *icon_qv (GtkIconView *v) { return dynamic_cast<GtkQtIconListView *> (gtkqt_q<QListView> (GTK_WIDGET (v))); }

static void icon_apply (GtkIconView *v)
{
  GtkQtIconListView *lv = icon_qv (v);
  IconData *d = icd (v);
  if (!lv) return;
  switch (d->mode) {
  case GTK_SELECTION_NONE: lv->setSelectionMode (QAbstractItemView::NoSelection); break;
  case GTK_SELECTION_MULTIPLE: lv->setSelectionMode (QAbstractItemView::ExtendedSelection); break;
  default: lv->setSelectionMode (QAbstractItemView::SingleSelection); break;
  }
  lv->setFlow (QListView::LeftToRight);
  lv->setWrapping (true);
  lv->setWordWrap (true);
  lv->setUniformItemSizes (false);
  lv->setDragEnabled (d->reorderable);
  lv->setAcceptDrops (d->reorderable);
  lv->setDropIndicatorShown (d->reorderable);
  lv->setDragDropMode (d->reorderable ? QAbstractItemView::InternalMove : QAbstractItemView::NoDragDrop);
  lv->setMovement (d->reorderable ? QListView::Snap : QListView::Static);
  lv->relayout ();
}

/* the layout's cells changed: the items are drawn again */
static void icon_cells_changed (GtkIconView *v)
{
  IconData *d = icd (v);
  if (d && d->adapter) d->adapter->reset ();
  if (GtkQtIconListView *lv = icon_qv (v)) lv->relayout ();
}

static void icon_view_set_cell (GtkIconView *v, GtkCellRenderer **slot, GType type, const char *attr, int column)
{
  QList<Cell> *cells = layout_cells (GTK_CELL_LAYOUT (v));
  if (*slot) {
    for (int k = 0; k < cells->size (); k++)
      if ((*cells)[k].renderer == *slot) { g_object_unref (*slot); cells->removeAt (k); break; }
    *slot = nullptr;
  }
  if (column >= 0) {
    *slot = (GtkCellRenderer *) g_object_new (type, nullptr);
    if (type == GTK_TYPE_CELL_RENDERER_TEXT) {
      g_object_set (*slot, "xalign", icd (v)->orientation == GTK_ORIENTATION_VERTICAL ? 0.5 : 0.0,
                    "wrap-mode", PANGO_WRAP_WORD_CHAR, nullptr);
      cells_pack (*cells, *slot);
    } else {
      /* the picture comes first */
      g_object_ref_sink (*slot);
      Cell c;
      c.renderer = *slot;
      c.expand = false;
      cells->prepend (c);
    }
    for (Cell &c : *cells) if (c.renderer == *slot) c.attrs << qMakePair (QByteArray (attr), column);
  }
  icon_cells_changed (v);
}

static QObject *icon_view_create (GtkWidget *w)
{
  auto *v = GTK_ICON_VIEW (w);
  auto *lv = new GtkQtIconListView (v);
  lv->setViewMode (QListView::IconMode);
  lv->setResizeMode (QListView::Adjust);
  lv->setItemDelegate (new GtkQtIconDelegate (v, lv));
  lv->setVerticalScrollMode (QAbstractItemView::ScrollPerPixel);
  lv->setHorizontalScrollMode (QAbstractItemView::ScrollPerPixel);
  lv->setEditTriggers (QAbstractItemView::NoEditTriggers);
  lv->setFrameShape (QFrame::NoFrame);
  IconData *d = icd (v);
  d->bin_window = gtkqt_drawable_new (GTKQT_DRAWABLE_WINDOW, w);
  d->bin_window->qw = lv->viewport ();
  lv->viewport ()->setProperty ("_gtkqt_gdkwindow", QVariant::fromValue ((void *) d->bin_window));
  lv->viewport ()->installEventFilter (gtkqt_bridge (w));
  gtkqt_connect (w, lv, &QAbstractItemView::activated, [] (GtkWidget *vw, const QModelIndex &i) {
    IconData *dd = icd (GTK_ICON_VIEW (vw));
    if (!dd->adapter || dd->single_click) return;
    GtkTreePath *p = dd->adapter->path_of (dd->adapter->node (i));
    gtk_icon_view_item_activated (GTK_ICON_VIEW (vw), p);
    gtk_tree_path_free (p);
  });
  gtkqt_connect (w, lv, &QAbstractItemView::clicked, [] (GtkWidget *vw, const QModelIndex &i) {
    IconData *dd = icd (GTK_ICON_VIEW (vw));
    if (!dd->adapter || !dd->single_click) return;
    GtkTreePath *p = dd->adapter->path_of (dd->adapter->node (i));
    gtk_icon_view_item_activated (GTK_ICON_VIEW (vw), p);
    gtk_tree_path_free (p);
  });
  return lv;
}

G_DEFINE_TYPE (GtkIconView, gtk_icon_view, GTK_TYPE_CONTAINER)
static void gtk_icon_view_init (GtkIconView *v) { v->priv = new IconData; }
static void icon_view_finalize (GObject *o)
{
  IconData *d = icd (GTK_ICON_VIEW (o));
  if (d->model) g_object_unref (d->model);
  delete d;
  G_OBJECT_CLASS (gtk_icon_view_parent_class)->finalize (o);
}
#define IV(o) GTK_ICON_VIEW (o)
#define IVINT(name, setter, getter, lo, hi, def) \
  gtkqt_prop (klass, g_param_spec_int (name, nullptr, nullptr, lo, hi, def, RW), \
              [] (GObject *o, const GValue *v) { setter (IV (o), g_value_get_int (v)); }, \
              [] (GObject *o, GValue *v) { g_value_set_int (v, getter (IV (o))); })
static void gtk_icon_view_class_init (GtkIconViewClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = icon_view_finalize;
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), icon_view_create);
  g_signal_new ("item-activated", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkIconViewClass, item_activated),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_TREE_PATH);
  g_signal_new ("selection-changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkIconViewClass, selection_changed),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_object ("model", nullptr, nullptr, GTK_TYPE_TREE_MODEL, RW),
              [] (GObject *o, const GValue *v) { gtk_icon_view_set_model (IV (o), (GtkTreeModel *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_icon_view_get_model (IV (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("selection-mode", nullptr, nullptr, gtk_selection_mode_get_type (), GTK_SELECTION_SINGLE, RW),
              [] (GObject *o, const GValue *v) { gtk_icon_view_set_selection_mode (IV (o), (GtkSelectionMode) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_icon_view_get_selection_mode (IV (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("item-orientation", nullptr, nullptr, gtk_orientation_get_type (), GTK_ORIENTATION_VERTICAL, RW),
              [] (GObject *o, const GValue *v) { gtk_icon_view_set_item_orientation (IV (o), (GtkOrientation) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_icon_view_get_item_orientation (IV (o))); });
  IVINT ("columns", gtk_icon_view_set_columns, gtk_icon_view_get_columns, -1, G_MAXINT, -1);
  IVINT ("item-width", gtk_icon_view_set_item_width, gtk_icon_view_get_item_width, -1, G_MAXINT, -1);
  IVINT ("spacing", gtk_icon_view_set_spacing, gtk_icon_view_get_spacing, 0, G_MAXINT, 0);
  IVINT ("row-spacing", gtk_icon_view_set_row_spacing, gtk_icon_view_get_row_spacing, 0, G_MAXINT, 6);
  IVINT ("column-spacing", gtk_icon_view_set_column_spacing, gtk_icon_view_get_column_spacing, 0, G_MAXINT, 6);
  IVINT ("margin", gtk_icon_view_set_margin, gtk_icon_view_get_margin, 0, G_MAXINT, 6);
  IVINT ("item-padding", gtk_icon_view_set_item_padding, gtk_icon_view_get_item_padding, 0, G_MAXINT, 6);
  IVINT ("text-column", gtk_icon_view_set_text_column, gtk_icon_view_get_text_column, -1, G_MAXINT, -1);
  IVINT ("markup-column", gtk_icon_view_set_markup_column, gtk_icon_view_get_markup_column, -1, G_MAXINT, -1);
  IVINT ("pixbuf-column", gtk_icon_view_set_pixbuf_column, gtk_icon_view_get_pixbuf_column, -1, G_MAXINT, -1);
  IVINT ("tooltip-column", gtk_icon_view_set_tooltip_column, gtk_icon_view_get_tooltip_column, -1, G_MAXINT, -1);
  gtkqt_prop (klass, g_param_spec_boolean ("reorderable", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_icon_view_set_reorderable (IV (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_icon_view_get_reorderable (IV (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("activate-on-single-click", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_icon_view_set_activate_on_single_click (IV (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_icon_view_get_activate_on_single_click (IV (o))); });
}

static QModelIndex icon_index (GtkIconView *v, GtkTreePath *path)
{
  IconData *d = icd (v);
  if (!d->adapter || !path) return QModelIndex ();
  return d->adapter->index_of (d->adapter->node_at (path));
}

extern "C" {

GtkWidget *gtk_icon_view_new (void) { return GTK_WIDGET (g_object_new (GTK_TYPE_ICON_VIEW, nullptr)); }
GtkWidget *gtk_icon_view_new_with_model (GtkTreeModel *model) { return GTK_WIDGET (g_object_new (GTK_TYPE_ICON_VIEW, "model", model, nullptr)); }

void gtk_icon_view_set_model (GtkIconView *v, GtkTreeModel *model)
{
  IconData *d = icd (v);
  GtkQtIconListView *lv = icon_qv (v);
  if (model == d->model || !lv) return;
  if (model) g_object_ref (model);
  if (d->model) g_object_unref (d->model);
  d->model = model;
  QAbstractItemModel *old = lv->model ();
  if (!model) {
    lv->setModel (nullptr);
  } else {
    auto *a = new GtkQtItemModel (model);
    a->setParent (lv);
    GObject *self = G_OBJECT (v);
    a->columns = [self] { return QList<GObject *> { self }; };
    a->cells_of = [] (GObject *o) -> QList<Cell> * { return layout_cells ((GtkCellLayout *) o); };
    d->adapter = a;
    lv->setModel (a);
    QObject::connect (lv->selectionModel (), &QItemSelectionModel::selectionChanged, lv, [v] {
      g_signal_emit_by_name (v, "selection-changed");
    });
  }
  if (old && old->parent () == lv) old->deleteLater ();
  icon_apply (v);
  g_object_notify (G_OBJECT (v), "model");
}
GtkTreeModel *gtk_icon_view_get_model (GtkIconView *v) { return icd (v)->model; }

void gtk_icon_view_set_text_column (GtkIconView *v, gint column)
{
  IconData *d = icd (v);
  d->text_column = column;
  if (column >= 0) d->markup_column = -1;
  icon_view_set_cell (v, &d->text_cell, GTK_TYPE_CELL_RENDERER_TEXT, "text", column);
}
gint gtk_icon_view_get_text_column (GtkIconView *v) { return icd (v)->text_column; }
void gtk_icon_view_set_markup_column (GtkIconView *v, gint column)
{
  IconData *d = icd (v);
  d->markup_column = column;
  if (column >= 0) d->text_column = -1;
  icon_view_set_cell (v, &d->text_cell, GTK_TYPE_CELL_RENDERER_TEXT, "markup", column);
}
gint gtk_icon_view_get_markup_column (GtkIconView *v) { return icd (v)->markup_column; }
void gtk_icon_view_set_pixbuf_column (GtkIconView *v, gint column)
{
  IconData *d = icd (v);
  d->pixbuf_column = column;
  icon_view_set_cell (v, &d->pixbuf_cell, GTK_TYPE_CELL_RENDERER_PIXBUF, "pixbuf", column);
}
gint gtk_icon_view_get_pixbuf_column (GtkIconView *v) { return icd (v)->pixbuf_column; }

void gtk_icon_view_set_orientation (GtkIconView *v, GtkOrientation o) { gtk_icon_view_set_item_orientation (v, o); }
GtkOrientation gtk_icon_view_get_orientation (GtkIconView *v) { return gtk_icon_view_get_item_orientation (v); }
void gtk_icon_view_set_item_orientation (GtkIconView *v, GtkOrientation o)
{
  icd (v)->orientation = o;
  if (icd (v)->text_cell) g_object_set (icd (v)->text_cell, "xalign", o == GTK_ORIENTATION_VERTICAL ? 0.5 : 0.0, nullptr);
  icon_cells_changed (v);
}
GtkOrientation gtk_icon_view_get_item_orientation (GtkIconView *v) { return icd (v)->orientation; }

#define ICON_INT(field, name) \
  void gtk_icon_view_set_##name (GtkIconView *v, gint value) { \
    if (icd (v)->field == value) return; \
    icd (v)->field = value; \
    if (GtkQtIconListView *lv = icon_qv (v)) { lv->relayout (); lv->updateGeometry (); } \
  } \
  gint gtk_icon_view_get_##name (GtkIconView *v) { return icd (v)->field; }
ICON_INT (columns, columns)
ICON_INT (item_width, item_width)
ICON_INT (spacing, spacing)
ICON_INT (row_spacing, row_spacing)
ICON_INT (column_spacing, column_spacing)
ICON_INT (margin, margin)
ICON_INT (item_padding, item_padding)
#undef ICON_INT

void gtk_icon_view_convert_widget_to_bin_window_coords (GtkIconView *v, gint wx, gint wy, gint *bx, gint *by)
{
  GtkQtIconListView *lv = icon_qv (v);
  QPoint p (wx, wy);
  if (lv) p = lv->viewport ()->mapFrom (lv, p) + QPoint (lv->horizontalScrollBar ()->value (), lv->verticalScrollBar ()->value ());
  if (bx) *bx = p.x ();
  if (by) *by = p.y ();
}

/* bin window coordinates: the items' own (they scroll with them) */
static QPoint icon_bin_to_viewport (GtkQtIconListView *lv, gint x, gint y)
{
  return QPoint (x - lv->horizontalScrollBar ()->value (), y - lv->verticalScrollBar ()->value ());
}

gboolean gtk_icon_view_get_item_at_pos (GtkIconView *v, gint x, gint y, GtkTreePath **path, GtkCellRenderer **cell)
{
  GtkQtIconListView *lv = icon_qv (v);
  IconData *d = icd (v);
  if (path) *path = nullptr;
  if (cell) *cell = nullptr;
  if (!lv || !d->adapter) return FALSE;
  QModelIndex i = lv->indexAt (icon_bin_to_viewport (lv, x, y));
  if (!i.isValid ()) return FALSE;
  if (path) *path = d->adapter->path_of (d->adapter->node (i));
  if (cell) {
    QList<Cell> *cells = layout_cells (GTK_CELL_LAYOUT (v));
    if (!cells->isEmpty ()) *cell = cells->first ().renderer;
  }
  return TRUE;
}
GtkTreePath *gtk_icon_view_get_path_at_pos (GtkIconView *v, gint x, gint y)
{
  GtkTreePath *p = nullptr;
  gtk_icon_view_get_item_at_pos (v, x, y, &p, nullptr);
  return p;
}

gboolean gtk_icon_view_get_visible_range (GtkIconView *v, GtkTreePath **start, GtkTreePath **end)
{
  GtkQtIconListView *lv = icon_qv (v);
  IconData *d = icd (v);
  if (start) *start = nullptr;
  if (end) *end = nullptr;
  if (!lv || !d->adapter) return FALSE;
  int first = -1, last = -1;
  QRect vr = lv->viewport ()->rect ();
  for (int r = 0; r < d->adapter->rowCount (QModelIndex ()); r++)
    if (lv->visualRect (d->adapter->index (r, 0, QModelIndex ())).intersects (vr)) { if (first < 0) first = r; last = r; }
  if (first < 0) return FALSE;
  if (start) *start = gtk_tree_path_new_from_indices (first, -1);
  if (end) *end = gtk_tree_path_new_from_indices (last, -1);
  return TRUE;
}

void gtk_icon_view_set_activate_on_single_click (GtkIconView *v, gboolean single) { icd (v)->single_click = single; }
gboolean gtk_icon_view_get_activate_on_single_click (GtkIconView *v) { return icd (v)->single_click; }

void gtk_icon_view_set_selection_mode (GtkIconView *v, GtkSelectionMode mode)
{
  if (icd (v)->mode == mode) return;
  icd (v)->mode = mode;
  if (mode == GTK_SELECTION_NONE) gtk_icon_view_unselect_all (v);
  icon_apply (v);
}
GtkSelectionMode gtk_icon_view_get_selection_mode (GtkIconView *v) { return icd (v)->mode; }

void gtk_icon_view_select_path (GtkIconView *v, GtkTreePath *path)
{
  GtkQtIconListView *lv = icon_qv (v);
  QModelIndex i = icon_index (v, path);
  if (!lv || !i.isValid () || icd (v)->mode == GTK_SELECTION_NONE) return;
  lv->selectionModel ()->select (i, icd (v)->mode == GTK_SELECTION_MULTIPLE ? QItemSelectionModel::Select
                                                                            : QItemSelectionModel::ClearAndSelect);
}
void gtk_icon_view_unselect_path (GtkIconView *v, GtkTreePath *path)
{
  GtkQtIconListView *lv = icon_qv (v);
  QModelIndex i = icon_index (v, path);
  if (lv && i.isValid ()) lv->selectionModel ()->select (i, QItemSelectionModel::Deselect);
}
gboolean gtk_icon_view_path_is_selected (GtkIconView *v, GtkTreePath *path)
{
  GtkQtIconListView *lv = icon_qv (v);
  QModelIndex i = icon_index (v, path);
  return lv && i.isValid () && lv->selectionModel ()->isSelected (i);
}

GList *gtk_icon_view_get_selected_items (GtkIconView *v)
{
  GtkQtIconListView *lv = icon_qv (v);
  IconData *d = icd (v);
  if (!lv || !d->adapter || !lv->selectionModel ()) return nullptr;
  QModelIndexList rows = lv->selectionModel ()->selectedIndexes ();
  std::sort (rows.begin (), rows.end (), [] (const QModelIndex &a, const QModelIndex &b) { return a.row () < b.row (); });
  GList *out = nullptr;
  /* GTK lists them last item first */
  for (const QModelIndex &i : rows) out = g_list_prepend (out, d->adapter->path_of (d->adapter->node (i)));
  return out;
}
void gtk_icon_view_selected_foreach (GtkIconView *v, GtkIconViewForeachFunc func, gpointer data)
{
  GList *l = g_list_reverse (gtk_icon_view_get_selected_items (v));
  for (GList *i = l; i; i = i->next) func (v, (GtkTreePath *) i->data, data);
  g_list_free_full (l, (GDestroyNotify) gtk_tree_path_free);
}
void gtk_icon_view_select_all (GtkIconView *v)
{
  GtkQtIconListView *lv = icon_qv (v);
  if (lv && icd (v)->mode == GTK_SELECTION_MULTIPLE) lv->selectAll ();
}
void gtk_icon_view_unselect_all (GtkIconView *v)
{
  GtkQtIconListView *lv = icon_qv (v);
  if (lv && lv->selectionModel ()) lv->selectionModel ()->clearSelection ();
}

gint gtk_icon_view_get_item_row (GtkIconView *v, GtkTreePath *path)
{
  GtkQtIconListView *lv = icon_qv (v);
  QModelIndex i = icon_index (v, path);
  if (!lv || !i.isValid ()) return -1;
  int y = lv->visualRect (i).top (), row = 0, last = INT_MIN;
  for (int r = 0; r <= i.row (); r++) {
    int ty = lv->visualRect (i.sibling (r, 0)).top ();
    if (ty != last) { if (last != INT_MIN) row++; last = ty; }
  }
  (void) y;
  return row;
}
gint gtk_icon_view_get_item_column (GtkIconView *v, GtkTreePath *path)
{
  GtkQtIconListView *lv = icon_qv (v);
  QModelIndex i = icon_index (v, path);
  if (!lv || !i.isValid ()) return -1;
  int y = lv->visualRect (i).top (), col = 0;
  for (int r = i.row () - 1; r >= 0 && lv->visualRect (i.sibling (r, 0)).top () == y; r--) col++;
  return col;
}

void gtk_icon_view_item_activated (GtkIconView *v, GtkTreePath *path) { g_signal_emit_by_name (v, "item-activated", path); }

void gtk_icon_view_set_cursor (GtkIconView *v, GtkTreePath *path, GtkCellRenderer *, gboolean)
{
  GtkQtIconListView *lv = icon_qv (v);
  QModelIndex i = icon_index (v, path);
  if (!lv || !i.isValid ()) return;
  lv->selectionModel ()->setCurrentIndex (i, QItemSelectionModel::NoUpdate);
  lv->scrollTo (i);
}
gboolean gtk_icon_view_get_cursor (GtkIconView *v, GtkTreePath **path, GtkCellRenderer **cell)
{
  GtkQtIconListView *lv = icon_qv (v);
  IconData *d = icd (v);
  if (path) *path = nullptr;
  if (cell) *cell = nullptr;
  if (!lv || !d->adapter || !lv->currentIndex ().isValid ()) return FALSE;
  if (path) *path = d->adapter->path_of (d->adapter->node (lv->currentIndex ()));
  return TRUE;
}
void gtk_icon_view_scroll_to_path (GtkIconView *v, GtkTreePath *path, gboolean use_align, gfloat row_align, gfloat)
{
  GtkQtIconListView *lv = icon_qv (v);
  QModelIndex i = icon_index (v, path);
  if (!lv || !i.isValid ()) return;
  lv->scrollTo (i, !use_align ? QAbstractItemView::EnsureVisible
                              : row_align < 0.25 ? QAbstractItemView::PositionAtTop
                              : row_align > 0.75 ? QAbstractItemView::PositionAtBottom : QAbstractItemView::PositionAtCenter);
}

void gtk_icon_view_set_reorderable (GtkIconView *v, gboolean reorderable)
{
  if (icd (v)->reorderable == !!reorderable) return;
  icd (v)->reorderable = reorderable;
  icon_apply (v);
}
gboolean gtk_icon_view_get_reorderable (GtkIconView *v) { return icd (v)->reorderable; }

/* in bin window coordinates, as GTK's */
gboolean gtk_icon_view_get_cell_rect (GtkIconView *v, GtkTreePath *path, GtkCellRenderer *, GdkRectangle *rect)
{
  GtkQtIconListView *lv = icon_qv (v);
  QModelIndex i = icon_index (v, path);
  if (!lv || !i.isValid ()) return FALSE;
  QRect r = lv->visualRect (i).translated (lv->horizontalScrollBar ()->value (), lv->verticalScrollBar ()->value ());
  int pad = icd (v)->item_padding;
  r = r.adjusted (pad, pad, -pad, -pad);
  if (rect) *rect = { r.x (), r.y (), r.width (), r.height () };
  return TRUE;
}

void gtk_icon_view_set_tooltip_cell (GtkIconView *v, GtkTooltip *tooltip, GtkTreePath *path, GtkCellRenderer *)
{
  GtkQtIconListView *lv = icon_qv (v);
  QModelIndex i = icon_index (v, path);
  if (!lv || !i.isValid ()) return;
  QRect r = lv->visualRect (i);
  QPoint tl = lv->viewport ()->mapTo (lv, r.topLeft ());
  GdkRectangle a = { tl.x (), tl.y (), r.width (), r.height () };
  gtk_tooltip_set_tip_area (tooltip, &a);
}
void gtk_icon_view_set_tooltip_item (GtkIconView *v, GtkTooltip *tooltip, GtkTreePath *path) { gtk_icon_view_set_tooltip_cell (v, tooltip, path, nullptr); }

gboolean gtk_icon_view_get_tooltip_context (GtkIconView *v, gint *x, gint *y, gboolean keyboard_tip, GtkTreeModel **model,
                                            GtkTreePath **path, GtkTreeIter *iter)
{
  IconData *d = icd (v);
  if (!d->model) return FALSE;
  GtkTreePath *p = nullptr;
  if (keyboard_tip) {
    gtk_icon_view_get_cursor (v, &p, nullptr);
  } else {
    gint bx, by;
    gtk_icon_view_convert_widget_to_bin_window_coords (v, *x, *y, &bx, &by);
    *x = bx;
    *y = by;
    p = gtk_icon_view_get_path_at_pos (v, bx, by);
  }
  if (!p) return FALSE;
  if (model) *model = d->model;
  if (iter) gtk_tree_model_get_iter (d->model, iter, p);
  if (path) *path = p; else gtk_tree_path_free (p);
  return TRUE;
}

static gboolean icon_tooltip_column_query (GtkWidget *w, gint x, gint y, gboolean keyboard, GtkTooltip *tooltip, gpointer)
{
  GtkIconView *v = GTK_ICON_VIEW (w);
  IconData *d = icd (v);
  GtkTreeModel *m;
  GtkTreePath *p;
  GtkTreeIter it;
  if (d->tooltip_column < 0 || !gtk_icon_view_get_tooltip_context (v, &x, &y, keyboard, &m, &p, &it)) return FALSE;
  gchar *markup = nullptr;
  gtk_tree_model_get (m, &it, d->tooltip_column, &markup, -1);
  bool shown = markup && *markup;
  if (shown) {
    gtk_tooltip_set_markup (tooltip, markup);
    gtk_icon_view_set_tooltip_item (v, tooltip, p);
  }
  g_free (markup);
  gtk_tree_path_free (p);
  return shown;
}
void gtk_icon_view_set_tooltip_column (GtkIconView *v, gint column)
{
  IconData *d = icd (v);
  if (d->tooltip_column == column) return;
  if (d->tooltip_column < 0 && column >= 0) {
    g_signal_connect (v, "query-tooltip", G_CALLBACK (icon_tooltip_column_query), nullptr);
    gtk_widget_set_has_tooltip (GTK_WIDGET (v), TRUE);
  } else if (column < 0) {
    g_signal_handlers_disconnect_by_func (v, (gpointer) icon_tooltip_column_query, nullptr);
  }
  d->tooltip_column = column;
}
gint gtk_icon_view_get_tooltip_column (GtkIconView *v) { return icd (v)->tooltip_column; }

void gtk_icon_view_set_drag_dest_item (GtkIconView *v, GtkTreePath *path, GtkIconViewDropPosition pos)
{
  IconData *d = icd (v);
  if (d->drag_dest) gtk_tree_path_free (d->drag_dest);
  d->drag_dest = path ? gtk_tree_path_copy (path) : nullptr;
  d->drag_pos = pos;
  if (GtkQtIconListView *lv = icon_qv (v)) lv->viewport ()->update ();
}
void gtk_icon_view_get_drag_dest_item (GtkIconView *v, GtkTreePath **path, GtkIconViewDropPosition *pos)
{
  IconData *d = icd (v);
  if (path) *path = d->drag_dest ? gtk_tree_path_copy (d->drag_dest) : nullptr;
  if (pos) *pos = d->drag_pos;
}

} /* extern "C" */

void gtkqt_tree_view_focus_to_cursor (QWidget *w)
{
  if (auto *tv = dynamic_cast<GtkQtTreeView *> (w))
    if (!tv->currentIndex ().isValid () || !tv->selectionModel () || !tv->selectionModel ()->hasSelection ()) tv->focus_to_cursor ();
}

/* ======================================================================
 * GtkCellView: one row of a model drawn by cell renderers (a combo box's
 * face in GTK); with no model, its cells show the values they were given
 * ====================================================================== */
struct CellViewData {
  GtkTreeModel *model = nullptr;
  GtkTreeRowReference *row = nullptr;
  QColor background;
};
static CellViewData *cvd (GtkWidget *w)
{
  auto *d = static_cast<CellViewData *> (g_object_get_data (G_OBJECT (w), "gtkqt-cell-view"));
  if (!d) {
    d = new CellViewData;
    g_object_set_data_full (G_OBJECT (w), "gtkqt-cell-view", d, [] (gpointer p) {
      auto *d = static_cast<CellViewData *> (p);
      if (d->row) gtk_tree_row_reference_free (d->row);
      if (d->model) g_object_unref (d->model);
      delete d;
    });
  }
  return d;
}

/* the attributes and data functions of the cells for one row (GTK's
 * cell layout protocol; the data function gets the view as the layout) */
static void cells_prepare_row (QList<Cell> &cells, GObject *layout, GtkTreeModel *model, GtkTreeIter *it)
{
  for (Cell &c : cells) {
    for (auto &a : c.attrs) {
      GParamSpec *ps = g_object_class_find_property (G_OBJECT_GET_CLASS (c.renderer), a.first.constData ());
      if (!ps || a.second < 0) continue;
      GValue mv = G_VALUE_INIT, v = G_VALUE_INIT;
      gtk_tree_model_get_value (model, it, a.second, &mv);
      if (!G_IS_VALUE (&mv)) continue;
      g_value_init (&v, ps->value_type);
      if (g_value_type_transformable (G_VALUE_TYPE (&mv), ps->value_type)) {
        g_value_transform (&mv, &v);
        g_object_set_property (G_OBJECT (c.renderer), a.first.constData (), &v);
      }
      g_value_unset (&v);
      g_value_unset (&mv);
    }
    if (c.func) c.func ((GtkTreeViewColumn *) layout, c.renderer, model, it, c.func_data);
  }
}

/* prepares the displayed row; false when the view has a model but no row */
static bool cell_view_prepare (GtkWidget *w)
{
  CellViewData *d = cvd (w);
  if (!d->model && w->parent && GTK_IS_COMBO_BOX (w->parent)) {
    GtkTreeModel *model = gtk_combo_box_get_model (GTK_COMBO_BOX (w->parent));
    GtkTreeIter it;
    if (!model || !gtk_combo_box_get_active_iter (GTK_COMBO_BOX (w->parent), &it)) return false;
    cells_prepare_row (*layout_cells (GTK_CELL_LAYOUT (w)), G_OBJECT (w->parent), model, &it);
    return true;
  }
  if (!d->model) return true;
  GtkTreePath *path = d->row ? gtk_tree_row_reference_get_path (d->row) : nullptr;
  if (!path) return false;
  GtkTreeIter it;
  bool ok = gtk_tree_model_get_iter (d->model, &it, path);
  gtk_tree_path_free (path);
  if (ok) cells_prepare_row (*layout_cells (GTK_CELL_LAYOUT (w)), G_OBJECT (w), d->model, &it);
  return ok;
}

static QSize cell_view_size (GtkWidget *w)
{
  if (!cell_view_prepare (w)) return QSize (0, 0);
  int width = 0, height = 0;
  for (const Cell &c : *layout_cells (GTK_CELL_LAYOUT (w))) {
    if (!c.renderer->visible) continue;
    GtkRequisition mn, nat;
    gtk_cell_renderer_get_preferred_size (c.renderer, w, &mn, &nat);
    width += nat.width;
    height = qMax (height, nat.height);
  }
  return QSize (width, height);
}

class GtkQtCellView : public QWidget {
public:
  GtkWidget *gw;
  explicit GtkQtCellView (GtkWidget *w) : gw (w) { setSizePolicy (QSizePolicy::Preferred, QSizePolicy::Fixed); }
  QSize sizeHint () const override { return cell_view_size (gw); }
  QSize minimumSizeHint () const override { return sizeHint (); }
  void paintEvent (QPaintEvent *) override
  {
    QPainter p (this);
    CellViewData *d = cvd (gw);
    if (d->background.isValid ()) p.fillRect (rect (), d->background);
    if (!cell_view_prepare (gw) || rect ().isEmpty ()) return;
    QList<Cell> *cells = layout_cells (GTK_CELL_LAYOUT (gw));
    QVector<QRect> areas = GtkQtCellDelegate::layout_cells (cells, gw, rect ());
    qreal dpr = devicePixelRatioF ();
    QImage img (QSize (qCeil (width () * dpr), qCeil (height () * dpr)), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio (dpr);
    img.fill (Qt::transparent);
    cairo_surface_t *surf = cairo_image_surface_create_for_data (img.bits (), CAIRO_FORMAT_ARGB32, img.width (), img.height (),
                                                                 img.bytesPerLine ());
    cairo_surface_set_device_scale (surf, dpr, dpr);
    cairo_t *cr = cairo_create (surf);
    guint flags = isEnabled () ? 0 : GTK_CELL_RENDERER_INSENSITIVE;
    for (int k = 0; k < cells->size (); k++) {
      GtkCellRenderer *c = (*cells)[k].renderer;
      if (!c->visible || areas[k].isEmpty ()) continue;
      GdkRectangle area = { areas[k].x (), areas[k].y (), areas[k].width (), areas[k].height () };
      cairo_save (cr);
      cairo_rectangle (cr, area.x, area.y, area.width, area.height);
      cairo_clip (cr);
      gtk_cell_renderer_render (c, cr, gw, &area, &area, (GtkCellRendererState) flags);
      cairo_restore (cr);
    }
    cairo_destroy (cr);
    cairo_surface_flush (surf);
    cairo_surface_destroy (surf);
    p.drawImage (QPoint (0, 0), img);
  }
};

static void cell_view_changed (GtkWidget *w)
{
  if (auto *q = gtkqt_qw (w)) { q->updateGeometry (); q->update (); }
  /* a combo box's face */
  if (w->parent && GTK_IS_COMBO_BOX (w->parent))
    if (auto *q = gtkqt_qw (w->parent)) { q->updateGeometry (); q->update (); }
}

static QObject *cell_view_create (GtkWidget *w) { return new GtkQtCellView (w); }

G_DEFINE_TYPE (GtkCellView, gtk_cell_view, GTK_TYPE_WIDGET)
static void gtk_cell_view_init (GtkCellView *) {}
static void gtk_cell_view_class_init (GtkCellViewClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), cell_view_create);
  gtkqt_prop (klass, g_param_spec_object ("model", nullptr, nullptr, GTK_TYPE_TREE_MODEL, RW),
              [] (GObject *o, const GValue *v) { gtk_cell_view_set_model (GTK_CELL_VIEW (o), (GtkTreeModel *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, cvd (GTK_WIDGET (o))->model); });
  gtkqt_prop (klass, g_param_spec_string ("background", nullptr, nullptr, nullptr, G_PARAM_WRITABLE),
              [] (GObject *o, const GValue *v) {
                GdkColor c;
                const char *s = g_value_get_string (v);
                if (s && gdk_color_parse (s, &c)) gtk_cell_view_set_background_color (GTK_CELL_VIEW (o), &c);
                else { cvd (GTK_WIDGET (o))->background = QColor (); cell_view_changed (GTK_WIDGET (o)); }
              },
              nullptr);
}

extern "C" {

GtkWidget *gtk_cell_view_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_CELL_VIEW, nullptr); }

static GtkWidget *cell_view_with (GtkCellRenderer *r, const char *prop, const GValue *v)
{
  GtkWidget *w = gtk_cell_view_new ();
  gtk_cell_layout_pack_start (GTK_CELL_LAYOUT (w), r, TRUE);
  g_object_set_property (G_OBJECT (r), prop, v);
  return w;
}
GtkWidget *gtk_cell_view_new_with_text (const gchar *text)
{
  GValue v = G_VALUE_INIT;
  g_value_init (&v, G_TYPE_STRING);
  g_value_set_string (&v, text);
  GtkWidget *w = cell_view_with (gtk_cell_renderer_text_new (), "text", &v);
  g_value_unset (&v);
  return w;
}
GtkWidget *gtk_cell_view_new_with_markup (const gchar *markup)
{
  GValue v = G_VALUE_INIT;
  g_value_init (&v, G_TYPE_STRING);
  g_value_set_string (&v, markup);
  GtkWidget *w = cell_view_with (gtk_cell_renderer_text_new (), "markup", &v);
  g_value_unset (&v);
  return w;
}
GtkWidget *gtk_cell_view_new_with_pixbuf (GdkPixbuf *pixbuf)
{
  GValue v = G_VALUE_INIT;
  g_value_init (&v, GDK_TYPE_PIXBUF);
  g_value_set_object (&v, pixbuf);
  GtkWidget *w = cell_view_with (gtk_cell_renderer_pixbuf_new (), "pixbuf", &v);
  g_value_unset (&v);
  return w;
}

void gtk_cell_view_set_model (GtkCellView *view, GtkTreeModel *model)
{
  CellViewData *d = cvd (GTK_WIDGET (view));
  if (d->model == model) return;
  if (d->row) { gtk_tree_row_reference_free (d->row); d->row = nullptr; }
  if (d->model) {
    g_signal_handlers_disconnect_by_data (d->model, view);
    g_object_unref (d->model);
  }
  d->model = model ? (GtkTreeModel *) g_object_ref (model) : nullptr;
  if (model) {
    /* the displayed row's values may change */
    g_signal_connect_swapped (model, "row-changed", G_CALLBACK (cell_view_changed), view);
    g_signal_connect_swapped (model, "row-deleted", G_CALLBACK (cell_view_changed), view);
  }
  cell_view_changed (GTK_WIDGET (view));
  g_object_notify (G_OBJECT (view), "model");
}

GtkTreeModel *gtk_cell_view_get_model (GtkCellView *view) { return cvd (GTK_WIDGET (view))->model; }

void gtk_cell_view_set_displayed_row (GtkCellView *view, GtkTreePath *path)
{
  CellViewData *d = cvd (GTK_WIDGET (view));
  g_return_if_fail (d->model);
  if (d->row) gtk_tree_row_reference_free (d->row);
  d->row = path ? gtk_tree_row_reference_new (d->model, path) : nullptr;
  cell_view_changed (GTK_WIDGET (view));
}

GtkTreePath *gtk_cell_view_get_displayed_row (GtkCellView *view)
{
  CellViewData *d = cvd (GTK_WIDGET (view));
  return d->row ? gtk_tree_row_reference_get_path (d->row) : nullptr;
}

/* GTK 2: the size the view would need to show path */
gboolean gtk_cell_view_get_size_of_row (GtkCellView *view, GtkTreePath *path, GtkRequisition *requisition)
{
  CellViewData *d = cvd (GTK_WIDGET (view));
  g_return_val_if_fail (d->model && path, FALSE);
  GtkTreeRowReference *keep = d->row;
  d->row = gtk_tree_row_reference_new (d->model, path);
  QSize s = cell_view_size (GTK_WIDGET (view));
  gtk_tree_row_reference_free (d->row);
  d->row = keep;
  if (requisition) { requisition->width = s.width (); requisition->height = s.height (); }
  return TRUE;
}

void gtk_cell_view_get_preferred_size (GtkCellView *view, GtkRequisition *requisition)
{
  QSize s = cell_view_size (GTK_WIDGET (view));
  if (requisition) { requisition->width = s.width (); requisition->height = s.height (); }
}

void gtk_cell_view_set_background_color (GtkCellView *view, const GdkColor *color)
{
  cvd (GTK_WIDGET (view))->background = color ? QColor (color->red >> 8, color->green >> 8, color->blue >> 8) : QColor ();
  cell_view_changed (GTK_WIDGET (view));
}

void gtk_cell_view_set_background_rgba (GtkCellView *view, const GdkRGBA *rgba)
{
  cvd (GTK_WIDGET (view))->background = rgba ? QColor::fromRgbF (rgba->red, rgba->green, rgba->blue, rgba->alpha) : QColor ();
  cell_view_changed (GTK_WIDGET (view));
}

GList *gtk_cell_view_get_cell_renderers (GtkCellView *view) { return gtk_cell_layout_get_cells (GTK_CELL_LAYOUT (view)); }

} /* extern "C" */
