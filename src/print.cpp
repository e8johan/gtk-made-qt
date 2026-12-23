/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * Printing: GtkPrintOperation on QPrinter. The program draws each page with
 * cairo in points (as with GTK's PDF/PostScript backends); the page is
 * rasterised at the printer's resolution (at most 600 dpi) and handed to Qt,
 * which prints it or writes a PDF. Dialogs: QPrintDialog, QPrintPreviewDialog,
 * QPageSetupDialog.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <QtWidgets>
#include <QPrinter>
#include <QPrintDialog>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QPrintPreviewDialog>
#include <QPageSetupDialog>

#include <cmath>

static double to_mm (double v, GtkUnit unit)
{
  switch (unit) {
  case GTK_UNIT_INCH: return v * 25.4;
  case GTK_UNIT_POINTS: case GTK_UNIT_NONE: return v * 25.4 / 72.0;
  default: return v;
  }
}
static double from_mm (double mm, GtkUnit unit)
{
  switch (unit) {
  case GTK_UNIT_INCH: return mm / 25.4;
  case GTK_UNIT_POINTS: case GTK_UNIT_NONE: return mm * 72.0 / 25.4;
  default: return mm;
  }
}

/* ---------- GtkPageSetup ---------- */
static const char *default_paper_name ()
{
  return QLocale::system ().measurementSystem () == QLocale::ImperialUSSystem ? "na_letter" : "iso_a4";
}

struct _GtkPageSetup {
  GObject parent_instance;
  double top, bottom, left, right;     /* mm */
  double paper_w, paper_h;             /* mm, portrait */
  GtkPageOrientation orientation;
  gchar *paper_name;                   /* PWG name ("iso_a4"), or null: custom */
  GtkPaperSize *paper;                 /* gtk_page_setup_get_paper_size's, made on demand */
};
typedef struct { GObjectClass parent_class; } GtkPageSetupClass;
G_DEFINE_TYPE (GtkPageSetup, gtk_page_setup, G_TYPE_OBJECT)
static void gtk_page_setup_init (GtkPageSetup *s)
{
  QPageSize def = QPageSize (QLocale::system ().measurementSystem () == QLocale::ImperialUSSystem ? QPageSize::Letter : QPageSize::A4);
  QSizeF mm = def.size (QPageSize::Millimeter);
  s->paper_w = mm.width ();
  s->paper_h = mm.height ();
  s->top = s->bottom = s->left = s->right = 6.35;   /* GTK's default (1/4 inch) */
  s->paper_name = g_strdup (default_paper_name ());
}
/* ---------- GtkPaperSize: GTK's (PWG) names and sizes ---------- */
struct _GtkPaperSize { gchar *name, *display_name, *ppd_name; double width, height; gboolean custom; };
static const struct { const char *name, *display; double w, h; } paper_names[] = {
  { "iso_a0", "A0", 841, 1189 }, { "iso_a1", "A1", 594, 841 }, { "iso_a2", "A2", 420, 594 }, { "iso_a3", "A3", 297, 420 },
  { "iso_a4", "A4", 210, 297 }, { "iso_a5", "A5", 148, 210 }, { "iso_a6", "A6", 105, 148 }, { "iso_b4", "B4", 250, 353 },
  { "iso_b5", "B5", 176, 250 }, { "jis_b4", "JB4", 257, 364 }, { "jis_b5", "JB5", 182, 257 },
  { "na_letter", "US Letter", 215.9, 279.4 }, { "na_legal", "US Legal", 215.9, 355.6 },
  { "na_executive", "Executive", 184.15, 266.7 }, { "na_ledger", "Tabloid", 279.4, 431.8 },
  { "iso_c5", "C5", 162, 229 }, { "iso_dl", "DL Envelope", 110, 220 }, { "na_number-10", "#10 Envelope", 104.775, 241.3 },
};
static GtkPaperSize *paper_new (const char *name, const char *display, double w, double h, bool custom)
{
  auto *p = g_new0 (GtkPaperSize, 1);
  p->name = g_strdup (name);
  p->display_name = g_strdup (display ? display : name);
  p->width = w;
  p->height = h;
  p->custom = custom;
  return p;
}

static void gtk_page_setup_class_init (GtkPageSetupClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    auto *s = (GtkPageSetup *) o;
    g_free (s->paper_name);
    if (s->paper) gtk_paper_size_free (s->paper);
    G_OBJECT_CLASS (gtk_page_setup_parent_class)->finalize (o);
  };
}

/* ---------- GtkPrintSettings ---------- */
struct _GtkPrintSettings { GObject parent_instance; QHash<QByteArray, QByteArray> *values; };
typedef struct { GObjectClass parent_class; } GtkPrintSettingsClass;
G_DEFINE_TYPE (GtkPrintSettings, gtk_print_settings, G_TYPE_OBJECT)
static void gtk_print_settings_init (GtkPrintSettings *s) { s->values = new QHash<QByteArray, QByteArray>; }
static void print_settings_finalize (GObject *o)
{
  delete ((GtkPrintSettings *) o)->values;
  G_OBJECT_CLASS (gtk_print_settings_parent_class)->finalize (o);
}
static void gtk_print_settings_class_init (GtkPrintSettingsClass *klass) { G_OBJECT_CLASS (klass)->finalize = print_settings_finalize; }

/* ---------- GtkPrintContext ---------- */
struct _GtkPrintContext {
  GObject parent_instance;
  cairo_t *cr;
  GtkPageSetup *setup;
  double width, height;   /* printable area in points */
  double dpi_x, dpi_y;
};
typedef struct { GObjectClass parent_class; } GtkPrintContextClass;
G_DEFINE_TYPE (GtkPrintContext, gtk_print_context, G_TYPE_OBJECT)
static void gtk_print_context_init (GtkPrintContext *) {}
static void print_context_finalize (GObject *o)
{
  auto *c = (GtkPrintContext *) o;
  if (c->cr) cairo_destroy (c->cr);
  if (c->setup) g_object_unref (c->setup);
  G_OBJECT_CLASS (gtk_print_context_parent_class)->finalize (o);
}
static void gtk_print_context_class_init (GtkPrintContextClass *klass) { G_OBJECT_CLASS (klass)->finalize = print_context_finalize; }

/* ---------- GtkPrintOperation ---------- */
struct PrintOpPriv {
  GtkPageSetup *default_setup;
  GtkPrintSettings *settings;
  gchar *job_name, *export_filename;
  gint n_pages, current_page;
  gboolean full_page;
  GtkUnit unit;
  GtkPrintStatus status;
  GError *error;
  bool cancelled;
  gchar *custom_tab_label;
  GtkWidget *custom_widget;
  gboolean embed_page_setup, support_selection, has_selection, show_progress, allow_async, track_status;
};
typedef PrintOpPriv GtkPrintOperationPrivate;
#define P(op) (static_cast<PrintOpPriv *> ((op)->priv))

G_DEFINE_TYPE_WITH_PRIVATE (GtkPrintOperation, gtk_print_operation, G_TYPE_OBJECT)
static void gtk_print_operation_init (GtkPrintOperation *op)
{
  op->priv = gtk_print_operation_get_instance_private (op);
  new (op->priv) PrintOpPriv ();
  P(op)->n_pages = -1; P(op)->current_page = -1; P(op)->unit = GTK_UNIT_NONE;
}
static void print_operation_finalize (GObject *o)
{
  auto *op = (GtkPrintOperation *) o;
  if (P(op)->default_setup) g_object_unref (P(op)->default_setup);
  if (P(op)->settings) g_object_unref (P(op)->settings);
  g_free (P(op)->job_name);
  g_free (P(op)->export_filename);
  g_clear_error (&P(op)->error);
  g_free (P(op)->custom_tab_label);
  if (P(op)->custom_widget) g_object_unref (P(op)->custom_widget);
  G_OBJECT_CLASS (gtk_print_operation_parent_class)->finalize (o);
}
static void gtk_print_operation_class_init (GtkPrintOperationClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = print_operation_finalize;
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("begin-print", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkPrintOperationClass, begin_print), nullptr, nullptr, nullptr, G_TYPE_NONE, 1, gtk_print_context_get_type ());
  g_signal_new ("paginate", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkPrintOperationClass, paginate), nullptr, nullptr, nullptr, G_TYPE_BOOLEAN, 1, gtk_print_context_get_type ());
  g_signal_new ("request-page-setup", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkPrintOperationClass, request_page_setup), nullptr, nullptr, nullptr, G_TYPE_NONE, 3,
                gtk_print_context_get_type (), G_TYPE_INT, gtk_page_setup_get_type ());
  g_signal_new ("draw-page", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkPrintOperationClass, draw_page), nullptr, nullptr, nullptr, G_TYPE_NONE, 2, gtk_print_context_get_type (), G_TYPE_INT);
  g_signal_new ("end-print", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkPrintOperationClass, end_print), nullptr, nullptr, nullptr, G_TYPE_NONE, 1, gtk_print_context_get_type ());
  g_signal_new ("done", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkPrintOperationClass, done), nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_INT);
  /* the program's widget for a tab of the print dialog; the first
   * handler returning one wins */
  g_signal_new ("create-custom-widget", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkPrintOperationClass, create_custom_widget),
                [] (GSignalInvocationHint *, GValue *acc, const GValue *ret, gpointer) -> gboolean {
                  GObject *o = (GObject *) g_value_get_object (ret);
                  g_value_set_object (acc, o);
                  return o == nullptr;
                }, nullptr, nullptr, G_TYPE_OBJECT, 0);
  g_signal_new ("custom-widget-apply", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkPrintOperationClass, custom_widget_apply),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_WIDGET);
  g_signal_new ("update-custom-widget", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkPrintOperationClass, update_custom_widget),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 3, GTK_TYPE_WIDGET, gtk_page_setup_get_type (), gtk_print_settings_get_type ());
  g_signal_new ("status-changed", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkPrintOperationClass, status_changed), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);

  /* GTK's properties (Mousepad sets them in g_object_new) */
  auto RWP = (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS);
#define OP(o) ((GtkPrintOperation *) (o))
#define BOOL_PROP(name, field) \
  gtkqt_prop (klass, g_param_spec_boolean (name, nullptr, nullptr, FALSE, RWP), \
              [] (GObject *o, const GValue *v) { P(OP (o))->field = g_value_get_boolean (v); }, \
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, P(OP (o))->field); })
  BOOL_PROP ("embed-page-setup", embed_page_setup);
  BOOL_PROP ("support-selection", support_selection);
  BOOL_PROP ("has-selection", has_selection);
  BOOL_PROP ("show-progress", show_progress);
  BOOL_PROP ("allow-async", allow_async);
  BOOL_PROP ("track-print-status", track_status);
  BOOL_PROP ("use-full-page", full_page);
#undef BOOL_PROP
  gtkqt_prop (klass, g_param_spec_string ("job-name", nullptr, nullptr, "", RWP),
              [] (GObject *o, const GValue *v) { gtk_print_operation_set_job_name (OP (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, P(OP (o))->job_name); });
  gtkqt_prop (klass, g_param_spec_string ("export-filename", nullptr, nullptr, nullptr, RWP),
              [] (GObject *o, const GValue *v) { gtk_print_operation_set_export_filename (OP (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, P(OP (o))->export_filename); });
  gtkqt_prop (klass, g_param_spec_string ("custom-tab-label", nullptr, nullptr, nullptr, RWP),
              [] (GObject *o, const GValue *v) { gtk_print_operation_set_custom_tab_label (OP (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, P(OP (o))->custom_tab_label); });
  gtkqt_prop (klass, g_param_spec_int ("n-pages", nullptr, nullptr, -1, G_MAXINT, -1, RWP),
              [] (GObject *o, const GValue *v) { P(OP (o))->n_pages = g_value_get_int (v); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, P(OP (o))->n_pages); });
  gtkqt_prop (klass, g_param_spec_int ("current-page", nullptr, nullptr, -1, G_MAXINT, -1, RWP),
              [] (GObject *o, const GValue *v) { P(OP (o))->current_page = g_value_get_int (v); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, P(OP (o))->current_page); });
  gtkqt_prop (klass, g_param_spec_int ("unit", nullptr, nullptr, 0, 3, GTK_UNIT_NONE, RWP),
              [] (GObject *o, const GValue *v) { P(OP (o))->unit = (GtkUnit) g_value_get_int (v); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, P(OP (o))->unit); });
  gtkqt_prop (klass, g_param_spec_object ("default-page-setup", nullptr, nullptr, gtk_page_setup_get_type (), RWP),
              [] (GObject *o, const GValue *v) { gtk_print_operation_set_default_page_setup (OP (o), (GtkPageSetup *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, P(OP (o))->default_setup); });
  gtkqt_prop (klass, g_param_spec_object ("print-settings", nullptr, nullptr, gtk_print_settings_get_type (), RWP),
              [] (GObject *o, const GValue *v) { gtk_print_operation_set_print_settings (OP (o), (GtkPrintSettings *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, P(OP (o))->settings); });
  gtkqt_prop (klass, g_param_spec_int ("status", nullptr, nullptr, 0, GTK_PRINT_STATUS_FINISHED_ABORTED, 0, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_int (v, P(OP (o))->status); });
#undef OP
}

static void set_status (GtkPrintOperation *op, GtkPrintStatus s)
{
  P(op)->status = s;
  g_signal_emit_by_name (op, "status-changed");
}

static GtkPageSetup *op_setup (GtkPrintOperation *op)
{
  if (!P(op)->default_setup) P(op)->default_setup = gtk_page_setup_new ();
  return P(op)->default_setup;
}

/* QPrinter page layout from a GtkPageSetup */
static void apply_setup (QPrinter *printer, GtkPageSetup *s)
{
  printer->setPageSize (QPageSize (QSizeF (s->paper_w, s->paper_h), QPageSize::Millimeter));
  printer->setPageOrientation (s->orientation == GTK_PAGE_ORIENTATION_LANDSCAPE || s->orientation == GTK_PAGE_ORIENTATION_REVERSE_LANDSCAPE
                               ? QPageLayout::Landscape : QPageLayout::Portrait);
  printer->setFullPage (true);   /* margins are applied when drawing, as GTK does */
}

/* Renders all pages onto the printer. Returns false when cancelled. */
static bool render (GtkPrintOperation *op, QPrinter *printer)
{
  GtkPageSetup *setup = op_setup (op);
  bool landscape = setup->orientation == GTK_PAGE_ORIENTATION_LANDSCAPE || setup->orientation == GTK_PAGE_ORIENTATION_REVERSE_LANDSCAPE;
  double paper_w = landscape ? setup->paper_h : setup->paper_w, paper_h = landscape ? setup->paper_w : setup->paper_h;
  double ml = landscape ? setup->top : setup->left, mt = landscape ? setup->right : setup->top;
  double mr = landscape ? setup->bottom : setup->right, mb = landscape ? setup->left : setup->bottom;
  double pt = 72.0 / 25.4;
  double dpi = qBound (72, printer->resolution (), 600);

  auto *ctx = (GtkPrintContext *) g_object_new (gtk_print_context_get_type (), nullptr);
  ctx->setup = (GtkPageSetup *) g_object_ref (setup);
  ctx->dpi_x = ctx->dpi_y = 72;
  ctx->width = P(op)->full_page ? paper_w * pt : (paper_w - ml - mr) * pt;
  ctx->height = P(op)->full_page ? paper_h * pt : (paper_h - mt - mb) * pt;
  int img_w = (int) std::lround (paper_w / 25.4 * dpi), img_h = (int) std::lround (paper_h / 25.4 * dpi);
  /* a cairo context exists during begin-print too (programs measure text with it) */
  cairo_surface_t *probe = cairo_image_surface_create (CAIRO_FORMAT_RGB24, 1, 1);
  ctx->cr = cairo_create (probe);
  cairo_surface_destroy (probe);

  set_status (op, GTK_PRINT_STATUS_PREPARING);
  g_signal_emit_by_name (op, "begin-print", ctx);
  if (P(op)->n_pages < 0) {
    gboolean done = FALSE;
    for (int guard = 0; !done && guard < 10000; guard++) {
      if (!g_signal_has_handler_pending (op, g_signal_lookup ("paginate", G_OBJECT_TYPE (op)), 0, FALSE)) break;
      g_signal_emit_by_name (op, "paginate", ctx, &done);
    }
  }
  int n = P(op)->n_pages < 0 ? 1 : P(op)->n_pages;
  int from = 0, to = n - 1;
  if (printer->fromPage () > 0) { from = qBound (0, printer->fromPage () - 1, n - 1); to = qBound (from, printer->toPage () - 1, n - 1); }
  if (P(op)->current_page >= 0 && printer->printRange () == QPrinter::CurrentPage) from = to = qBound (0, P(op)->current_page, n - 1);

  set_status (op, GTK_PRINT_STATUS_GENERATING_DATA);
  QPainter painter;
  bool ok = n > 0 && painter.begin (printer);
  QRectF target = printer->pageLayout ().fullRectPixels (printer->resolution ());
  for (int page = from; ok && page <= to && !P(op)->cancelled; page++) {
    QImage img (img_w, img_h, QImage::Format_RGB32);
    img.fill (Qt::white);
    cairo_surface_t *s = cairo_image_surface_create_for_data (img.bits (), CAIRO_FORMAT_RGB24, img.width (), img.height (), img.bytesPerLine ());
    cairo_t *cr = cairo_create (s);
    cairo_scale (cr, dpi / 72.0, dpi / 72.0);
    if (!P(op)->full_page) cairo_translate (cr, ml * pt, mt * pt);
    cairo_set_source_rgb (cr, 0, 0, 0);
    cairo_destroy (ctx->cr);
    ctx->cr = cr;
    g_signal_emit_by_name (op, "draw-page", ctx, page);
    cairo_surface_flush (s);
    if (page > from) printer->newPage ();
    painter.drawImage (QRectF (0, 0, target.width (), target.height ()), img);
    ctx->cr = cairo_reference (cr);
    cairo_destroy (cr);
    cairo_surface_destroy (s);
  }
  if (painter.isActive ()) painter.end ();
  g_signal_emit_by_name (op, "end-print", ctx);
  g_object_unref (ctx);
  set_status (op, P(op)->cancelled ? GTK_PRINT_STATUS_FINISHED_ABORTED : GTK_PRINT_STATUS_FINISHED);
  return !P(op)->cancelled;
}

extern "C" {

GQuark gtk_print_error_quark (void) { return g_quark_from_static_string ("gtk-print-error-quark"); }

GtkPageSetup *gtk_page_setup_new (void) { return (GtkPageSetup *) g_object_new (gtk_page_setup_get_type (), nullptr); }
GtkPageSetup *gtk_page_setup_copy (GtkPageSetup *o)
{
  GtkPageSetup *s = gtk_page_setup_new ();
  s->top = o->top; s->bottom = o->bottom; s->left = o->left; s->right = o->right;
  s->paper_w = o->paper_w; s->paper_h = o->paper_h; s->orientation = o->orientation;
  g_free (s->paper_name);
  s->paper_name = g_strdup (o->paper_name);
  return s;
}
void gtk_page_setup_set_orientation (GtkPageSetup *s, GtkPageOrientation o) { s->orientation = o; }
GtkPageOrientation gtk_page_setup_get_orientation (GtkPageSetup *s) { return s->orientation; }
void gtk_page_setup_set_top_margin (GtkPageSetup *s, gdouble m, GtkUnit u) { s->top = to_mm (m, u); }
void gtk_page_setup_set_bottom_margin (GtkPageSetup *s, gdouble m, GtkUnit u) { s->bottom = to_mm (m, u); }
void gtk_page_setup_set_left_margin (GtkPageSetup *s, gdouble m, GtkUnit u) { s->left = to_mm (m, u); }
void gtk_page_setup_set_right_margin (GtkPageSetup *s, gdouble m, GtkUnit u) { s->right = to_mm (m, u); }
gdouble gtk_page_setup_get_top_margin (GtkPageSetup *s, GtkUnit u) { return from_mm (s->top, u); }
gdouble gtk_page_setup_get_bottom_margin (GtkPageSetup *s, GtkUnit u) { return from_mm (s->bottom, u); }
gdouble gtk_page_setup_get_left_margin (GtkPageSetup *s, GtkUnit u) { return from_mm (s->left, u); }
gdouble gtk_page_setup_get_right_margin (GtkPageSetup *s, GtkUnit u) { return from_mm (s->right, u); }
static bool setup_landscape (GtkPageSetup *s) { return s->orientation == GTK_PAGE_ORIENTATION_LANDSCAPE || s->orientation == GTK_PAGE_ORIENTATION_REVERSE_LANDSCAPE; }
gdouble gtk_page_setup_get_paper_width (GtkPageSetup *s, GtkUnit u) { return from_mm (setup_landscape (s) ? s->paper_h : s->paper_w, u); }
gdouble gtk_page_setup_get_paper_height (GtkPageSetup *s, GtkUnit u) { return from_mm (setup_landscape (s) ? s->paper_w : s->paper_h, u); }
gdouble gtk_page_setup_get_page_width (GtkPageSetup *s, GtkUnit u)
{
  return from_mm ((setup_landscape (s) ? s->paper_h : s->paper_w) - s->left - s->right, u);
}
gdouble gtk_page_setup_get_page_height (GtkPageSetup *s, GtkUnit u)
{
  return from_mm ((setup_landscape (s) ? s->paper_w : s->paper_h) - s->top - s->bottom, u);
}

/* ---------- paper sizes ---------- */
GtkPaperSize *gtk_paper_size_new (const gchar *name)
{
  if (!name) name = default_paper_name ();
  for (const auto &n : paper_names)
    if (!strcmp (n.name, name)) return paper_new (n.name, n.display, n.w, n.h, false);
  /* "custom_WxHmm" / "WxHin" style names */
  double w = 0, h = 0;
  char unit[4] = "";
  const char *dims = strrchr (name, '_');
  if (sscanf (dims ? dims + 1 : name, "%lfx%lf%3s", &w, &h, unit) >= 2 && w > 0 && h > 0) {
    if (!strcmp (unit, "in")) { w *= 25.4; h *= 25.4; }
    return paper_new (name, name, w, h, true);
  }
  return gtk_paper_size_new (default_paper_name ());
}
GtkPaperSize *gtk_paper_size_new_custom (const gchar *name, const gchar *display_name, gdouble width, gdouble height, GtkUnit unit)
{
  return paper_new (name, display_name, to_mm (width, unit), to_mm (height, unit), true);
}
GtkPaperSize *gtk_paper_size_copy (GtkPaperSize *o)
{
  GtkPaperSize *p = paper_new (o->name, o->display_name, o->width, o->height, o->custom);
  p->ppd_name = g_strdup (o->ppd_name);
  return p;
}
void gtk_paper_size_free (GtkPaperSize *p)
{
  if (!p) return;
  g_free (p->name);
  g_free (p->display_name);
  g_free (p->ppd_name);
  g_free (p);
}
G_DEFINE_BOXED_TYPE (GtkPaperSize, gtk_paper_size, gtk_paper_size_copy, gtk_paper_size_free)
gboolean gtk_paper_size_is_equal (GtkPaperSize *a, GtkPaperSize *b) { return !g_strcmp0 (a->name, b->name); }
gboolean gtk_paper_size_is_custom (GtkPaperSize *p) { return p->custom; }
const gchar *gtk_paper_size_get_name (GtkPaperSize *p) { return p->name; }
const gchar *gtk_paper_size_get_display_name (GtkPaperSize *p) { return p->display_name; }
const gchar *gtk_paper_size_get_ppd_name (GtkPaperSize *p) { return p->ppd_name; }
gdouble gtk_paper_size_get_width (GtkPaperSize *p, GtkUnit u) { return from_mm (p->width, u); }
gdouble gtk_paper_size_get_height (GtkPaperSize *p, GtkUnit u) { return from_mm (p->height, u); }
void gtk_paper_size_set_size (GtkPaperSize *p, gdouble w, gdouble h, GtkUnit u) { p->width = to_mm (w, u); p->height = to_mm (h, u); }
const gchar *gtk_paper_size_get_default (void) { return default_paper_name (); }
gdouble gtk_paper_size_get_default_top_margin (GtkPaperSize *, GtkUnit u) { return from_mm (6.35, u); }
gdouble gtk_paper_size_get_default_bottom_margin (GtkPaperSize *, GtkUnit u) { return from_mm (14.2, u); }
gdouble gtk_paper_size_get_default_left_margin (GtkPaperSize *, GtkUnit u) { return from_mm (6.35, u); }
gdouble gtk_paper_size_get_default_right_margin (GtkPaperSize *, GtkUnit u) { return from_mm (6.35, u); }
GList *gtk_paper_size_get_paper_sizes (gboolean)
{
  GList *l = nullptr;
  for (const auto &n : paper_names) l = g_list_prepend (l, paper_new (n.name, n.display, n.w, n.h, false));
  return g_list_reverse (l);
}

/* GTK's key file layout: group "Page Setup", sizes in mm */
static const char *orientation_names[] = { "portrait", "landscape", "reverse_portrait", "reverse_landscape" };

void gtk_page_setup_to_key_file (GtkPageSetup *s, GKeyFile *key_file, const gchar *group_name)
{
  const char *g = group_name ? group_name : "Page Setup";
  if (s->paper_name) g_key_file_set_string (key_file, g, "PaperName", s->paper_name);
  else g_key_file_set_string (key_file, g, "PaperName", "custom");
  GtkPaperSize *ps = s->paper_name ? gtk_paper_size_new (s->paper_name) : nullptr;
  g_key_file_set_string (key_file, g, "DisplayName", ps ? ps->display_name : "Custom");
  if (ps) gtk_paper_size_free (ps);
  g_key_file_set_double (key_file, g, "PaperWidth", s->paper_w);
  g_key_file_set_double (key_file, g, "PaperHeight", s->paper_h);
  g_key_file_set_double (key_file, g, "MarginTop", s->top);
  g_key_file_set_double (key_file, g, "MarginBottom", s->bottom);
  g_key_file_set_double (key_file, g, "MarginLeft", s->left);
  g_key_file_set_double (key_file, g, "MarginRight", s->right);
  g_key_file_set_string (key_file, g, "Orientation", orientation_names[CLAMP ((int) s->orientation, 0, 3)]);
}

gboolean gtk_page_setup_load_key_file (GtkPageSetup *s, GKeyFile *key_file, const gchar *group_name, GError **error)
{
  const char *g = group_name ? group_name : "Page Setup";
  if (!g_key_file_has_group (key_file, g)) {
    g_set_error (error, GTK_PRINT_ERROR, GTK_PRINT_ERROR_INVALID_FILE, "Not a valid page setup file");
    return FALSE;
  }
  GError *e = nullptr;
  double w = g_key_file_get_double (key_file, g, "PaperWidth", &e);
  double h = e ? 0 : g_key_file_get_double (key_file, g, "PaperHeight", &e);
  gchar *name = g_key_file_get_string (key_file, g, "PaperName", nullptr);
  if (e && !name) { g_propagate_error (error, e); return FALSE; }
  g_clear_error (&e);
  GtkPaperSize *ps;
  if (name && strcmp (name, "custom") && (w <= 0 || h <= 0)) ps = gtk_paper_size_new (name);
  else if (name && strcmp (name, "custom")) { ps = gtk_paper_size_new (name); gtk_paper_size_set_size (ps, w, h, GTK_UNIT_MM); }
  else ps = gtk_paper_size_new_custom ("custom", "Custom", w, h, GTK_UNIT_MM);
  gtk_page_setup_set_paper_size (s, ps);
  gtk_paper_size_free (ps);
  g_free (name);
  auto margin = [&] (const char *key, double *out) {
    GError *me = nullptr;
    double v = g_key_file_get_double (key_file, g, key, &me);
    if (!me) *out = v; else g_error_free (me);
  };
  margin ("MarginTop", &s->top);
  margin ("MarginBottom", &s->bottom);
  margin ("MarginLeft", &s->left);
  margin ("MarginRight", &s->right);
  if (gchar *o = g_key_file_get_string (key_file, g, "Orientation", nullptr)) {
    for (int i = 0; i < 4; i++) if (!strcmp (o, orientation_names[i])) s->orientation = (GtkPageOrientation) i;
    g_free (o);
  }
  return TRUE;
}

GtkPageSetup *gtk_page_setup_new_from_key_file (GKeyFile *key_file, const gchar *group_name, GError **error)
{
  GtkPageSetup *s = gtk_page_setup_new ();
  if (!gtk_page_setup_load_key_file (s, key_file, group_name, error)) { g_object_unref (s); return nullptr; }
  return s;
}

/* the setup keeps the size; the margins stay as they are, as in GTK */
void gtk_page_setup_set_paper_size (GtkPageSetup *s, GtkPaperSize *p)
{
  s->paper_w = p->width;
  s->paper_h = p->height;
  g_free (s->paper_name);
  s->paper_name = p->custom ? nullptr : g_strdup (p->name);
  if (s->paper) { gtk_paper_size_free (s->paper); s->paper = nullptr; }
}
void gtk_page_setup_set_paper_size_and_default_margins (GtkPageSetup *s, GtkPaperSize *p)
{
  gtk_page_setup_set_paper_size (s, p);
  s->top = s->left = s->right = 6.35;
  s->bottom = 14.2;
}
GtkPaperSize *gtk_page_setup_get_paper_size (GtkPageSetup *s)
{
  if (s->paper) gtk_paper_size_free (s->paper);
  if (s->paper_name) {
    s->paper = gtk_paper_size_new (s->paper_name);
    s->paper->width = s->paper_w;
    s->paper->height = s->paper_h;
  } else {
    gchar *name = g_strdup_printf ("custom_%gx%gmm", s->paper_w, s->paper_h);
    s->paper = paper_new (name, name, s->paper_w, s->paper_h, true);
    g_free (name);
  }
  return s->paper;
}

/* print settings carry them as GTK's keys do */
GtkPageOrientation gtk_print_settings_get_orientation (GtkPrintSettings *s)
{
  const gchar *v = gtk_print_settings_get (s, "orientation");
  for (int i = 0; v && i < 4; i++)
    if (!strcmp (v, orientation_names[i])) return (GtkPageOrientation) i;
  return GTK_PAGE_ORIENTATION_PORTRAIT;
}
void gtk_print_settings_set_orientation (GtkPrintSettings *s, GtkPageOrientation o) { gtk_print_settings_set (s, "orientation", orientation_names[o & 3]); }
GtkPaperSize *gtk_print_settings_get_paper_size (GtkPrintSettings *s)
{
  const gchar *name = gtk_print_settings_get (s, "paper-format");
  if (!name) return nullptr;
  GtkPaperSize *p = gtk_paper_size_new (name);
  if (gtk_print_settings_has_key (s, "paper-width") && gtk_print_settings_has_key (s, "paper-height")) {
    p->width = gtk_print_settings_get_double (s, "paper-width");
    p->height = gtk_print_settings_get_double (s, "paper-height");
  }
  return p;
}
void gtk_print_settings_set_paper_size (GtkPrintSettings *s, GtkPaperSize *p)
{
  if (!p) {
    gtk_print_settings_unset (s, "paper-format");
    gtk_print_settings_unset (s, "paper-width");
    gtk_print_settings_unset (s, "paper-height");
    return;
  }
  gtk_print_settings_set (s, "paper-format", p->name);
  gtk_print_settings_set_double (s, "paper-width", p->width);
  gtk_print_settings_set_double (s, "paper-height", p->height);
}

GtkPageSetup *gtk_print_run_page_setup_dialog (GtkWindow *parent, GtkPageSetup *page_setup, GtkPrintSettings *)
{
  gtkqt_ensure_app ();
  GtkPageSetup *s = page_setup ? gtk_page_setup_copy (page_setup) : gtk_page_setup_new ();
  QPrinter printer;
  apply_setup (&printer, s);
  printer.setFullPage (false);
  printer.setPageMargins (QMarginsF (s->left, s->top, s->right, s->bottom), QPageLayout::Millimeter);
  QPageSetupDialog dlg (&printer, parent ? gtkqt_qw (GTK_WIDGET (parent)) : nullptr);
  if (dlg.exec () == QDialog::Accepted) {
    QPageLayout l = printer.pageLayout ();
    QSizeF mm = l.pageSize ().size (QPageSize::Millimeter);
    s->paper_w = mm.width (); s->paper_h = mm.height ();
    g_free (s->paper_name);
    s->paper_name = nullptr;
    for (const auto &n : paper_names)
      if (qAbs (n.w - s->paper_w) < 1 && qAbs (n.h - s->paper_h) < 1) s->paper_name = g_strdup (n.name);
    s->orientation = l.orientation () == QPageLayout::Landscape ? GTK_PAGE_ORIENTATION_LANDSCAPE : GTK_PAGE_ORIENTATION_PORTRAIT;
    QMarginsF m = l.margins (QPageLayout::Millimeter);
    s->left = m.left (); s->top = m.top (); s->right = m.right (); s->bottom = m.bottom ();
  }
  return s;
}

GtkPrintSettings *gtk_print_settings_new (void) { return (GtkPrintSettings *) g_object_new (gtk_print_settings_get_type (), nullptr); }
GtkPrintSettings *gtk_print_settings_copy (GtkPrintSettings *o)
{
  GtkPrintSettings *s = gtk_print_settings_new ();
  *s->values = *o->values;
  return s;
}
const gchar *gtk_print_settings_get (GtkPrintSettings *s, const gchar *key)
{
  auto it = s->values->constFind (QByteArray (key));
  return it == s->values->constEnd () ? nullptr : it->constData ();
}
void gtk_print_settings_set (GtkPrintSettings *s, const gchar *key, const gchar *value)
{
  if (value) s->values->insert (QByteArray (key), QByteArray (value));
  else s->values->remove (QByteArray (key));
}
gboolean gtk_print_settings_has_key (GtkPrintSettings *s, const gchar *key) { return s->values->contains (QByteArray (key)); }
void gtk_print_settings_unset (GtkPrintSettings *s, const gchar *key) { s->values->remove (QByteArray (key)); }
/* GTK's spellings: "true" for booleans, g_ascii_dtostr for numbers */
gboolean gtk_print_settings_get_bool (GtkPrintSettings *s, const gchar *key)
{
  const gchar *v = gtk_print_settings_get (s, key);
  return v && g_ascii_strcasecmp (v, "true") == 0;
}
void gtk_print_settings_set_bool (GtkPrintSettings *s, const gchar *key, gboolean value) { gtk_print_settings_set (s, key, value ? "true" : "false"); }
gdouble gtk_print_settings_get_double_with_default (GtkPrintSettings *s, const gchar *key, gdouble def)
{
  const gchar *v = gtk_print_settings_get (s, key);
  return v ? g_ascii_strtod (v, nullptr) : def;
}
gdouble gtk_print_settings_get_double (GtkPrintSettings *s, const gchar *key) { return gtk_print_settings_get_double_with_default (s, key, 0.0); }
void gtk_print_settings_set_double (GtkPrintSettings *s, const gchar *key, gdouble value)
{
  gchar buf[G_ASCII_DTOSTR_BUF_SIZE];
  gtk_print_settings_set (s, key, g_ascii_dtostr (buf, sizeof buf, value));
}
gint gtk_print_settings_get_int_with_default (GtkPrintSettings *s, const gchar *key, gint def)
{
  const gchar *v = gtk_print_settings_get (s, key);
  return v ? (gint) g_ascii_strtoll (v, nullptr, 10) : def;
}
gint gtk_print_settings_get_int (GtkPrintSettings *s, const gchar *key) { return gtk_print_settings_get_int_with_default (s, key, 0); }
void gtk_print_settings_set_int (GtkPrintSettings *s, const gchar *key, gint value)
{
  gchar buf[32];
  g_snprintf (buf, sizeof buf, "%d", value);
  gtk_print_settings_set (s, key, buf);
}
void gtk_print_settings_foreach (GtkPrintSettings *s, GtkPrintSettingsFunc func, gpointer data)
{
  const auto copy = *s->values;
  for (auto it = copy.constBegin (); it != copy.constEnd (); ++it) func (it.key ().constData (), it.value ().constData (), data);
}

cairo_t *gtk_print_context_get_cairo_context (GtkPrintContext *c) { return c->cr; }
GtkPageSetup *gtk_print_context_get_page_setup (GtkPrintContext *c) { return c->setup; }
gdouble gtk_print_context_get_width (GtkPrintContext *c) { return c->width; }
gdouble gtk_print_context_get_height (GtkPrintContext *c) { return c->height; }
gdouble gtk_print_context_get_dpi_x (GtkPrintContext *c) { return c->dpi_x; }
gdouble gtk_print_context_get_dpi_y (GtkPrintContext *c) { return c->dpi_y; }
PangoFontMap *gtk_print_context_get_pango_fontmap (GtkPrintContext *) { return pango_cairo_font_map_get_default (); }
PangoContext *gtk_print_context_create_pango_context (GtkPrintContext *c)
{
  PangoContext *p = pango_font_map_create_context (pango_cairo_font_map_get_default ());
  cairo_font_options_t *fo = cairo_font_options_create ();
  cairo_font_options_set_hint_metrics (fo, CAIRO_HINT_METRICS_OFF);
  cairo_font_options_set_hint_style (fo, CAIRO_HINT_STYLE_NONE);
  pango_cairo_context_set_font_options (p, fo);
  cairo_font_options_destroy (fo);
  pango_cairo_context_set_resolution (p, c->dpi_y);
  return p;
}
PangoLayout *gtk_print_context_create_pango_layout (GtkPrintContext *c)
{
  PangoContext *p = gtk_print_context_create_pango_context (c);
  PangoLayout *l = pango_layout_new (p);
  g_object_unref (p);
  return l;
}
void gtk_print_context_set_cairo_context (GtkPrintContext *c, cairo_t *cr, double dpi_x, double dpi_y)
{
  if (c->cr) cairo_destroy (c->cr);
  c->cr = cr ? cairo_reference (cr) : nullptr;
  c->dpi_x = dpi_x;
  c->dpi_y = dpi_y;
}

GtkPrintOperation *gtk_print_operation_new (void) { return (GtkPrintOperation *) g_object_new (gtk_print_operation_get_type (), nullptr); }
void gtk_print_operation_set_default_page_setup (GtkPrintOperation *op, GtkPageSetup *s)
{
  if (s) g_object_ref (s);
  if (P(op)->default_setup) g_object_unref (P(op)->default_setup);
  P(op)->default_setup = s;
}
GtkPageSetup *gtk_print_operation_get_default_page_setup (GtkPrintOperation *op) { return P(op)->default_setup; }
void gtk_print_operation_set_print_settings (GtkPrintOperation *op, GtkPrintSettings *s)
{
  if (s) g_object_ref (s);
  if (P(op)->settings) g_object_unref (P(op)->settings);
  P(op)->settings = s;
}
GtkPrintSettings *gtk_print_operation_get_print_settings (GtkPrintOperation *op)
{
  if (!P(op)->settings) P(op)->settings = gtk_print_settings_new ();
  return P(op)->settings;
}
void gtk_print_operation_set_job_name (GtkPrintOperation *op, const gchar *name) { g_free (P(op)->job_name); P(op)->job_name = g_strdup (name); }
void gtk_print_operation_set_n_pages (GtkPrintOperation *op, gint n) { P(op)->n_pages = n; }
void gtk_print_operation_set_current_page (GtkPrintOperation *op, gint p) { P(op)->current_page = p; }
void gtk_print_operation_set_use_full_page (GtkPrintOperation *op, gboolean f) { P(op)->full_page = f; }
void gtk_print_operation_set_unit (GtkPrintOperation *op, GtkUnit u) { P(op)->unit = u; }
void gtk_print_operation_set_export_filename (GtkPrintOperation *op, const gchar *f) { g_free (P(op)->export_filename); P(op)->export_filename = g_strdup (f); }
void gtk_print_operation_set_show_progress (GtkPrintOperation *op, gboolean s) { P(op)->show_progress = s; }
void gtk_print_operation_set_allow_async (GtkPrintOperation *op, gboolean a) { P(op)->allow_async = a; }
void gtk_print_operation_set_embed_page_setup (GtkPrintOperation *op, gboolean e) { P(op)->embed_page_setup = e; }
gboolean gtk_print_operation_get_embed_page_setup (GtkPrintOperation *op) { return P(op)->embed_page_setup; }
GtkPrintStatus gtk_print_operation_get_status (GtkPrintOperation *op) { return P(op)->status; }
gboolean gtk_print_operation_is_finished (GtkPrintOperation *op)
{
  return P(op)->status == GTK_PRINT_STATUS_FINISHED || P(op)->status == GTK_PRINT_STATUS_FINISHED_ABORTED;
}
void gtk_print_operation_set_custom_tab_label (GtkPrintOperation *op, const gchar *label)
{
  g_free (P(op)->custom_tab_label);
  P(op)->custom_tab_label = g_strdup (label);
}
void gtk_print_operation_set_track_print_status (GtkPrintOperation *op, gboolean t) { P(op)->track_status = t; }
void gtk_print_operation_set_support_selection (GtkPrintOperation *op, gboolean s) { P(op)->support_selection = s; }
gboolean gtk_print_operation_get_support_selection (GtkPrintOperation *op) { return P(op)->support_selection; }
void gtk_print_operation_set_has_selection (GtkPrintOperation *op, gboolean s) { P(op)->has_selection = s; }
gboolean gtk_print_operation_get_has_selection (GtkPrintOperation *op) { return P(op)->has_selection; }
const gchar *gtk_print_operation_get_status_string (GtkPrintOperation *op)
{
  switch (P(op)->status) {
  case GTK_PRINT_STATUS_INITIAL: return "Not started";
  case GTK_PRINT_STATUS_PREPARING: return "Preparing";
  case GTK_PRINT_STATUS_GENERATING_DATA: return "Generating data";
  case GTK_PRINT_STATUS_SENDING_DATA: return "Sending data";
  case GTK_PRINT_STATUS_PENDING: return "Waiting";
  case GTK_PRINT_STATUS_PENDING_ISSUE: return "Blocking on issue";
  case GTK_PRINT_STATUS_PRINTING: return "Printing";
  case GTK_PRINT_STATUS_FINISHED: return "Finished";
  default: return "Finished with error";
  }
}
gint gtk_print_operation_get_n_pages_to_print (GtkPrintOperation *op) { return P(op)->n_pages; }
void gtk_print_operation_cancel (GtkPrintOperation *op) { P(op)->cancelled = true; }
void gtk_print_operation_get_error (GtkPrintOperation *op, GError **error) { if (error && P(op)->error) *error = g_error_copy (P(op)->error); }

GtkPrintOperationResult gtk_print_operation_run (GtkPrintOperation *op, GtkPrintOperationAction action, GtkWindow *parent, GError **error)
{
  gtkqt_ensure_app ();
  QWidget *pw = parent ? gtkqt_qw (GTK_WIDGET (parent)) : nullptr;
  QPrinter printer (QPrinter::HighResolution);
  apply_setup (&printer, op_setup (op));
  if (P(op)->job_name) printer.setDocName (QString::fromUtf8 (P(op)->job_name));
  GtkPrintSettings *settings = gtk_print_operation_get_print_settings (op);
  if (const char *uri = gtk_print_settings_get (settings, "output-uri")) {
    gchar *file = g_filename_from_uri (uri, nullptr, nullptr);
    if (file) { printer.setOutputFileName (QFile::decodeName (file)); g_free (file); }
  }
  if (const char *name = gtk_print_settings_get (settings, "printer")) printer.setPrinterName (QString::fromUtf8 (name));
  /* test hook: GTKQT_PRINT_TO=<file.pdf> prints to that file without dialogs */
  QByteArray print_to = qgetenv ("GTKQT_PRINT_TO");
  if (!print_to.isEmpty ()) action = GTK_PRINT_OPERATION_ACTION_EXPORT;
  if (action == GTK_PRINT_OPERATION_ACTION_EXPORT) {
    QString out = !print_to.isEmpty () ? QString::fromLocal8Bit (print_to) : QFile::decodeName (P(op)->export_filename ? P(op)->export_filename : "output.pdf");
    printer.setOutputFormat (QPrinter::PdfFormat);
    printer.setOutputFileName (out);
  }

  bool ok = true;
  P(op)->cancelled = false;
  if (action == GTK_PRINT_OPERATION_ACTION_PRINT_DIALOG) {
    QPrintDialog dlg (&printer, pw);
    dlg.setOption (QAbstractPrintDialog::PrintCurrentPage, P(op)->current_page >= 0);
    dlg.setOption (QAbstractPrintDialog::PrintSelection, P(op)->support_selection);
    if (P(op)->support_selection && !P(op)->has_selection) dlg.setOption (QAbstractPrintDialog::PrintSelection, false);
    /* the program's own tab ("create-custom-widget"), applied on OK */
    GObject *custom = nullptr;
    g_signal_emit_by_name (op, "create-custom-widget", &custom);
    QWidget *tab = nullptr;
    if (custom && GTK_IS_WIDGET (custom)) {
      if (g_object_is_floating (custom)) g_object_ref_sink (custom);
      if (P(op)->custom_widget) g_object_unref (P(op)->custom_widget);
      P(op)->custom_widget = GTK_WIDGET (custom);
      gtk_widget_show (GTK_WIDGET (custom));
      tab = new QWidget;
      auto *l = new QVBoxLayout (tab);
      l->setContentsMargins (0, 0, 0, 0);   /* the program's widget has its own borders */
      if (QWidget *cw = gtkqt_qw (GTK_WIDGET (custom))) { l->addWidget (cw); cw->show (); }
      tab->setWindowTitle (QString::fromUtf8 (P(op)->custom_tab_label ? P(op)->custom_tab_label
                                                                     : (g_get_application_name () ? g_get_application_name () : "Application")));
      g_signal_emit_by_name (op, "update-custom-widget", custom, op_setup (op), gtk_print_operation_get_print_settings (op));
      dlg.setOptionTabs ({ tab });
    } else if (custom) {
      g_object_unref (custom);
    }
    /* GTK's print dialog shows its tabs at once; Qt's hides its option
     * tabs (and the program's) behind "Options >>" */
    QTimer::singleShot (0, &dlg, [&dlg] {
      for (QPushButton *b : dlg.findChildren<QPushButton *> ())
        if (b->text ().contains (QLatin1String (">>"))) { b->click (); break; }
    });
    const bool accepted = dlg.exec () == QDialog::Accepted;
    if (tab) {
      if (accepted) g_signal_emit_by_name (op, "custom-widget-apply", P(op)->custom_widget);
      /* the GTK widget outlives the dialog's tab */
      if (QWidget *cw = gtkqt_qw (P(op)->custom_widget)) { cw->hide (); cw->setParent (nullptr); }
    }
    if (!accepted) {
      g_signal_emit_by_name (op, "done", (int) GTK_PRINT_OPERATION_RESULT_CANCEL);
      return GTK_PRINT_OPERATION_RESULT_CANCEL;
    }
    /* the chosen range, where GTK programs read it (begin-print) */
    static const char *const range_names[] = { "all", "selection", "ranges", "current" };
    int r = printer.printRange ();   /* AllPages, Selection, PageRange, CurrentPage */
    gtk_print_settings_set (gtk_print_operation_get_print_settings (op), "print-pages", range_names[qBound (0, r, 3)]);
    if (r == QPrinter::PageRange)
      gtk_print_settings_set (gtk_print_operation_get_print_settings (op), "page-ranges",
                              QStringLiteral ("%1-%2").arg (printer.fromPage () - 1).arg (printer.toPage () - 1).toUtf8 ().constData ());
    ok = render (op, &printer);
  } else if (action == GTK_PRINT_OPERATION_ACTION_PREVIEW) {
    QPrintPreviewDialog dlg (&printer, pw);
    dlg.resize (800, 900);
    QObject::connect (&dlg, &QPrintPreviewDialog::paintRequested, &dlg, [op] (QPrinter *p) {
      P(op)->n_pages = -1;
      render (op, p);
    });
    dlg.exec ();
  } else {
    ok = render (op, &printer);
  }
  if (!ok && P(op)->cancelled) {
    g_signal_emit_by_name (op, "done", (int) GTK_PRINT_OPERATION_RESULT_CANCEL);
    return GTK_PRINT_OPERATION_RESULT_CANCEL;
  }
  if (printer.printerState () == QPrinter::Error) {
    g_set_error (&P(op)->error, GTK_PRINT_ERROR, 0, "Printing failed");
    if (error) *error = g_error_copy (P(op)->error);
    g_signal_emit_by_name (op, "done", (int) GTK_PRINT_OPERATION_RESULT_ERROR);
    return GTK_PRINT_OPERATION_RESULT_ERROR;
  }
  if (!printer.outputFileName ().isEmpty ())
    gtk_print_settings_set (settings, "output-uri", QUrl::fromLocalFile (printer.outputFileName ()).toEncoded ().constData ());
  if (!printer.printerName ().isEmpty ()) gtk_print_settings_set (settings, "printer", printer.printerName ().toUtf8 ().constData ());
  g_signal_emit_by_name (op, "done", (int) GTK_PRINT_OPERATION_RESULT_APPLY);
  return GTK_PRINT_OPERATION_RESULT_APPLY;
}

} /* extern "C" */

/* ---------- saving settings and page setups ---------- */
extern "C" {

GtkPrintSettings *gtk_print_settings_new_from_file (const gchar *file_name, GError **error)
{
  GKeyFile *k = g_key_file_new ();
  if (!g_key_file_load_from_file (k, file_name, G_KEY_FILE_NONE, error)) { g_key_file_free (k); return nullptr; }
  GtkPrintSettings *s = gtk_print_settings_new ();
  gchar **keys = g_key_file_get_keys (k, "Print Settings", nullptr, nullptr);
  for (gchar **key = keys; key && *key; key++) {
    gchar *v = g_key_file_get_string (k, "Print Settings", *key, nullptr);
    gtk_print_settings_set (s, *key, v);
    g_free (v);
  }
  g_strfreev (keys);
  g_key_file_free (k);
  return s;
}

gboolean gtk_print_settings_to_file (GtkPrintSettings *s, const gchar *file_name, GError **error)
{
  GKeyFile *k = g_key_file_new ();
  g_key_file_load_from_file (k, file_name, G_KEY_FILE_KEEP_COMMENTS, nullptr);
  g_key_file_remove_group (k, "Print Settings", nullptr);
  for (auto it = s->values->constBegin (); it != s->values->constEnd (); ++it)
    g_key_file_set_string (k, "Print Settings", it.key ().constData (), it.value ().constData ());
  gboolean ok = g_key_file_save_to_file (k, file_name, error);
  g_key_file_free (k);
  return ok;
}

GtkPageSetup *gtk_page_setup_new_from_file (const gchar *file_name, GError **error)
{
  GKeyFile *k = g_key_file_new ();
  if (!g_key_file_load_from_file (k, file_name, G_KEY_FILE_NONE, error)) { g_key_file_free (k); return nullptr; }
  GtkPageSetup *s = gtk_page_setup_new ();
  auto num = [k] (const char *group, const char *key, double &out) {
    GError *e = nullptr;
    double v = g_key_file_get_double (k, group, key, &e);
    if (!e) out = v; else g_error_free (e);
  };
  num ("Page Setup", "MarginTop", s->top);
  num ("Page Setup", "MarginBottom", s->bottom);
  num ("Page Setup", "MarginLeft", s->left);
  num ("Page Setup", "MarginRight", s->right);
  num ("Paper Size", "Width", s->paper_w);
  num ("Paper Size", "Height", s->paper_h);
  if (gchar *name = g_key_file_get_string (k, "Paper Size", "Name", nullptr)) {
    g_free (s->paper_name);
    s->paper_name = g_str_has_prefix (name, "custom") ? nullptr : name;
    if (!s->paper_name) g_free (name);
  }
  gchar *o = g_key_file_get_string (k, "Page Setup", "Orientation", nullptr);
  if (o) {
    s->orientation = !strcmp (o, "landscape") ? GTK_PAGE_ORIENTATION_LANDSCAPE : !strcmp (o, "reverse_portrait") ? GTK_PAGE_ORIENTATION_REVERSE_PORTRAIT
                     : !strcmp (o, "reverse_landscape") ? GTK_PAGE_ORIENTATION_REVERSE_LANDSCAPE : GTK_PAGE_ORIENTATION_PORTRAIT;
    g_free (o);
  }
  g_key_file_free (k);
  return s;
}

gboolean gtk_page_setup_to_file (GtkPageSetup *s, const gchar *file_name, GError **error)
{
  GKeyFile *k = g_key_file_new ();
  g_key_file_load_from_file (k, file_name, G_KEY_FILE_KEEP_COMMENTS, nullptr);
  g_key_file_set_double (k, "Paper Size", "Width", s->paper_w);
  g_key_file_set_double (k, "Paper Size", "Height", s->paper_h);
  {
    GtkPaperSize *p = gtk_page_setup_get_paper_size (s);
    g_key_file_set_string (k, "Paper Size", "Name", p->name);
    g_key_file_set_string (k, "Paper Size", "DisplayName", p->display_name);
  }
  g_key_file_set_double (k, "Page Setup", "MarginTop", s->top);
  g_key_file_set_double (k, "Page Setup", "MarginBottom", s->bottom);
  g_key_file_set_double (k, "Page Setup", "MarginLeft", s->left);
  g_key_file_set_double (k, "Page Setup", "MarginRight", s->right);
  static const char *names[] = { "portrait", "landscape", "reverse_portrait", "reverse_landscape" };
  g_key_file_set_string (k, "Page Setup", "Orientation", names[s->orientation & 3]);
  gboolean ok = g_key_file_save_to_file (k, file_name, error);
  g_key_file_free (k);
  return ok;
}

} /* extern "C" */

