/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * Controls: labels, buttons, switches, entries, combo boxes, images...
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <QtWidgets>
#include <QDesktopServices>
#include <QTextDocumentFragment>
#include <QUrl>

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

/* ======================================================================
 * GtkLabel
 * ====================================================================== */
class GtkQtLabel : public QLabel {
public:
  Qt::TextElideMode elide = Qt::ElideNone;
  QString accel;        /* GtkAccelLabel: the accelerator, drawn at the right */
  double angle = 0;     /* degrees, counter-clockwise (gtk_label_set_angle) */
  /* the size of the text turned by angle */
  QSize rotated (QSize s) const
  {
    if (angle == 0) return s;
    QTransform t;
    t.rotate (-angle);
    return t.mapRect (QRectF (0, 0, s.width (), s.height ())).toAlignedRect ().size ();
  }
  int accel_width () const { return accel.isEmpty () ? 0 : fontMetrics ().horizontalAdvance (accel) + fontMetrics ().averageCharWidth () * 3; }
  QSize sizeHint () const override
  {
    if (angle == 0 && wordWrap ()) return wrap_natural ();
    QSize s = rotated (QLabel::sizeHint ());
    return QSize (s.width () + accel_width (), s.height ());
  }
  /* GTK 3: a wrapping label would like its text on one line (per
   * paragraph) and wraps only when it gets less room */
  QSize wrap_natural () const
  {
    int w;
    if (textFormat () == Qt::RichText || (textFormat () == Qt::AutoText && Qt::mightBeRichText (text ()))) {
      QTextDocument doc;
      doc.setDefaultFont (font ());
      doc.setDocumentMargin (0);
      doc.setHtml (text ());
      w = qCeil (doc.size ().width ());
    } else {
      QFontMetrics fm (font ());
      w = 0;
      for (const QString &line : text ().split ('\n')) w = qMax (w, fm.horizontalAdvance (line));
    }
    QMargins m = contentsMargins ();
    w += m.left () + m.right () + 2 * margin () + 1;
    if (QScreen *sc = screen ()) w = qMin (w, sc->availableGeometry ().width () * 4 / 5);
    w = qBound (minimumWidth (), w, maximumWidth ());
    int h = heightForWidth (w);
    return QSize (w, h > 0 ? h : QLabel::sizeHint ().height ());
  }
  QSize minimumSizeHint () const override
  {
    QSize s = QLabel::minimumSizeHint ();
    if (angle != 0) return rotated (QLabel::sizeHint ());
    if (elide != Qt::ElideNone) s.setWidth (fontMetrics ().horizontalAdvance (QStringLiteral ("...")) + 4);
    return s;
  }
  bool hasHeightForWidth () const override { return angle == 0 && QLabel::hasHeightForWidth (); }
protected:
  void paintEvent (QPaintEvent *e) override
  {
    if (angle != 0) { paint_rotated (); return; }
    if (!accel.isEmpty ()) {
      QPainter p (this);
      QRect r = contentsRect ();
      QRect tr = r.adjusted (0, 0, -accel_width (), 0);
      style ()->drawItemText (&p, tr, (alignment () & ~Qt::AlignHorizontal_Mask) | Qt::AlignLeft, palette (), isEnabled (), text (), foregroundRole ());
      QPalette pal = palette ();
      pal.setColor (QPalette::WindowText, pal.color (QPalette::Disabled, QPalette::WindowText));
      style ()->drawItemText (&p, r, Qt::AlignRight | Qt::AlignVCenter, pal, isEnabled (), accel, QPalette::WindowText);
      return;
    }
    if (elide == Qt::ElideNone || textFormat () == Qt::RichText || wordWrap ()) { QLabel::paintEvent (e); return; }
    QPainter p (this);
    QRect r = contentsRect ();
    QString t = fontMetrics ().elidedText (text (), elide, r.width ());
    style ()->drawItemText (&p, r, alignment (), palette (), isEnabled (), t, foregroundRole ());
  }
  /* GTK turns the text about the label's centre; it is laid out at its
   * natural size */
  void paint_rotated ()
  {
    QPainter p (this);
    QSize text = QLabel::sizeHint ();
    p.translate (rect ().center () + QPointF (0.5, 0.5));
    p.rotate (-angle);
    QRect r (-text.width () / 2, -text.height () / 2, text.width (), text.height ());
    if (textFormat () == Qt::RichText) {
      QTextDocument doc;
      doc.setDefaultFont (font ());
      doc.setDocumentMargin (0);
      doc.setHtml (text_ ());
      QAbstractTextDocumentLayout::PaintContext ctx;
      ctx.palette = palette ();
      ctx.palette.setColor (QPalette::Text, palette ().color (isEnabled () ? QPalette::Active : QPalette::Disabled, foregroundRole ()));
      QSizeF ds = doc.size ();
      p.translate (-ds.width () / 2, -ds.height () / 2);
      doc.documentLayout ()->draw (&p, ctx);
    } else
      style ()->drawItemText (&p, r, Qt::AlignCenter, palette (), isEnabled (), text_ (), foregroundRole ());
  }
  QString text_ () const { return QLabel::text (); }
};

struct LabelData {
  QString label;        /* as given (may contain markup / mnemonics) */
  bool markup = false, underline = false;
  GtkWidget *mnemonic_widget = nullptr;
  PangoAttrList *attrs = nullptr;     /* gtk_label_set_attributes */
  PangoWrapMode wrap_mode = PANGO_WRAP_WORD;
  GtkWidget *self = nullptr;
  ~LabelData ();
};

/* the mnemonic widget is held weakly, as in GTK: when it goes, the label
 * forgets it; when the label goes, it leaves the widget's mnemonic labels */
static void label_mnemonic_widget_gone (gpointer label, GObject *)
{
  if (auto *d = static_cast<LabelData *> (g_object_get_data (G_OBJECT (label), "gtkqt-label"))) d->mnemonic_widget = nullptr;
}
LabelData::~LabelData ()
{
  if (attrs) pango_attr_list_unref (attrs);
  if (mnemonic_widget) {
    g_object_weak_unref (G_OBJECT (mnemonic_widget), label_mnemonic_widget_gone, self);
    gtk_widget_remove_mnemonic_label (mnemonic_widget, self);
  }
}

static LabelData *label_data (GtkWidget *w)
{
  auto *d = static_cast<LabelData *> (g_object_get_data (G_OBJECT (w), "gtkqt-label"));
  if (!d) {
    d = new LabelData;
    d->self = w;
    g_object_set_data_full (G_OBJECT (w), "gtkqt-label", d, [] (gpointer p) { delete static_cast<LabelData *> (p); });
  }
  return d;
}

static QObject *label_create (GtkWidget *)
{
  auto *l = new GtkQtLabel;
  l->setAlignment (Qt::AlignCenter);
  l->setTextFormat (Qt::PlainText);
  return l;
}

static void label_mirror_to_button (GtkWidget *label);
static void label_refresh (GtkWidget *w)
{
  auto *l = gtkqt_q<QLabel> (w);
  LabelData *d = label_data (w);
  if (!l) return;
  if (g_object_get_data (G_OBJECT (w), "gtkqt-button-text")) label_mirror_to_button (w);
  QByteArray raw = d->label.toUtf8 ();
  if (d->attrs) {
    /* the program's attributes over the text (and its markup's) */
    PangoAttrList *attrs = nullptr;
    char *text = nullptr;
    gunichar accel = 0;
    if (!d->markup || !pango_parse_markup (raw.constData (), -1, d->underline ? '_' : 0, &attrs, &text, &accel, nullptr)) {
      QByteArray plain = raw;
      if (d->underline) {
        QString t = gtkqt_mnemonic (raw.constData ()).remove (QRegularExpression (QStringLiteral ("&(?!&)"))).replace (QStringLiteral ("&&"), QStringLiteral ("&"));
        plain = t.toUtf8 ();
      }
      text = g_strdup (plain.constData ());
      attrs = pango_attr_list_new ();
    }
    GSList *own = pango_attr_list_get_attributes (d->attrs);
    for (GSList *a = own; a; a = a->next) pango_attr_list_change (attrs, (PangoAttribute *) a->data);
    g_slist_free (own);
    l->setTextFormat (Qt::RichText);
    l->setText (gtkqt_attrs_to_html (text, attrs));
    g_free (text);
    pango_attr_list_unref (attrs);
  } else if (d->markup) {
    QString html = gtkqt_markup_to_html (raw.constData ());
    if (d->underline) html.replace (QRegularExpression (QStringLiteral ("_(\\w)")), QStringLiteral ("<u>\\1</u>"));
    l->setTextFormat (Qt::RichText);
    l->setText (html);
  } else if (d->underline && d->mnemonic_widget) {
    l->setTextFormat (Qt::PlainText);
    l->setText (gtkqt_mnemonic (raw.constData ()));
    if (QWidget *buddy = gtkqt_qw (d->mnemonic_widget)) l->setBuddy (buddy);
  } else {
    l->setTextFormat (Qt::PlainText);
    QString t = d->label;
    if (d->underline) t = gtkqt_mnemonic (raw.constData ()).remove (QRegularExpression (QStringLiteral ("&(?!&)"))).replace (QStringLiteral ("&&"), QStringLiteral ("&"));
    l->setText (t);
  }
  if (g_object_get_data (G_OBJECT (w), "gtkqt-single-line")) {
    QString t = l->text ();
    t.replace (QLatin1Char ('\n'), QLatin1Char (' '));
    t.replace (QRegularExpression (QStringLiteral ("<br\\s*/?>"), QRegularExpression::CaseInsensitiveOption), QStringLiteral (" "));
    l->setText (t);
  }
}

G_DEFINE_TYPE (GtkLabel, gtk_label, GTK_TYPE_WIDGET)
static void gtk_label_init (GtkLabel *l) { gtk_widget_set_has_window (GTK_WIDGET (l), FALSE); }
static void gtk_label_class_init (GtkLabelClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), label_create);
  g_signal_new ("activate-link", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled,
                nullptr, nullptr, G_TYPE_BOOLEAN, 1, G_TYPE_STRING);
  gtkqt_prop (klass, g_param_spec_string ("label", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_label (GTK_LABEL (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_label_get_label (GTK_LABEL (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("use-markup", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_use_markup (GTK_LABEL (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("use-underline", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_use_underline (GTK_LABEL (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("wrap", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_wrap (GTK_LABEL (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("selectable", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_selectable (GTK_LABEL (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_float ("xalign", nullptr, nullptr, 0, 1, 0.5, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_xalign (GTK_LABEL (o), g_value_get_float (v)); },
              [] (GObject *o, GValue *v) { g_value_set_float (v, gtk_label_get_xalign (GTK_LABEL (o))); });
  gtkqt_prop (klass, g_param_spec_float ("yalign", nullptr, nullptr, 0, 1, 0.5, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_yalign (GTK_LABEL (o), g_value_get_float (v)); }, nullptr);
  /* GtkMisc's padding (GTK 2/3) */
  for (const char *pad : { "xpad", "ypad" })
    gtkqt_prop (klass, g_param_spec_int (pad, nullptr, nullptr, 0, G_MAXINT, 0, RW),
                pad[0] == 'x' ? +[] (GObject *o, const GValue *v) {
                  gint y; gtk_misc_get_padding (GTK_MISC (o), nullptr, &y); gtk_misc_set_padding (GTK_MISC (o), g_value_get_int (v), y); }
                              : +[] (GObject *o, const GValue *v) {
                  gint x; gtk_misc_get_padding (GTK_MISC (o), &x, nullptr); gtk_misc_set_padding (GTK_MISC (o), x, g_value_get_int (v)); },
                pad[0] == 'x' ? +[] (GObject *o, GValue *v) { gint x; gtk_misc_get_padding (GTK_MISC (o), &x, nullptr); g_value_set_int (v, x); }
                              : +[] (GObject *o, GValue *v) { gint y; gtk_misc_get_padding (GTK_MISC (o), nullptr, &y); g_value_set_int (v, y); });
  gtkqt_prop (klass, g_param_spec_enum ("justify", nullptr, nullptr, gtk_justification_get_type (), GTK_JUSTIFY_LEFT, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_justify (GTK_LABEL (o), (GtkJustification) g_value_get_enum (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("ellipsize", nullptr, nullptr, pango_ellipsize_mode_get_type (), PANGO_ELLIPSIZE_NONE, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_ellipsize (GTK_LABEL (o), (PangoEllipsizeMode) g_value_get_enum (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("width-chars", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_width_chars (GTK_LABEL (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("max-width-chars", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_max_width_chars (GTK_LABEL (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("attributes", nullptr, nullptr, pango_attr_list_get_type (), RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_attributes (GTK_LABEL (o), (PangoAttrList *) g_value_get_boxed (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boxed (v, gtk_label_get_attributes (GTK_LABEL (o))); });
  gtkqt_prop (klass, g_param_spec_double ("angle", nullptr, nullptr, 0, 360, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_angle (GTK_LABEL (o), g_value_get_double (v)); },
              [] (GObject *o, GValue *v) { g_value_set_double (v, gtk_label_get_angle (GTK_LABEL (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("wrap-mode", nullptr, nullptr, pango_wrap_mode_get_type (), PANGO_WRAP_WORD, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_wrap_mode (GTK_LABEL (o), (PangoWrapMode) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_label_get_wrap_mode (GTK_LABEL (o))); });
  gtkqt_prop (klass, g_param_spec_object ("mnemonic-widget", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_label_set_mnemonic_widget (GTK_LABEL (o), (GtkWidget *) g_value_get_object (v)); }, nullptr);
}

extern "C" {

GtkWidget *gtk_label_new (const gchar *str)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_LABEL, nullptr);
  gtk_label_set_text (GTK_LABEL (w), str);
  return w;
}

GtkWidget *gtk_label_new_with_mnemonic (const gchar *str)
{
  GtkWidget *w = gtk_label_new (nullptr);
  gtk_label_set_text_with_mnemonic (GTK_LABEL (w), str);
  return w;
}

/* the text and how to read it; nothing happens when neither changes, as
 * in GTK (programs re-set labels often: GIMP on every frame) */
static void label_set_text_full (GtkLabel *label, const gchar *str, bool markup, bool underline)
{
  LabelData *d = label_data (GTK_WIDGET (label));
  QString text = gtkqt_str (str);
  bool text_changed = d->label != text;
  if (!text_changed && d->markup == markup && d->underline == underline) return;
  d->label = text;
  d->markup = markup;
  d->underline = underline;
  label_refresh (GTK_WIDGET (label));
  if (text_changed) g_object_notify (G_OBJECT (label), "label");
}

void gtk_label_set_text (GtkLabel *label, const gchar *str)
{
  label_set_text_full (label, str, false, false);
}

const gchar *gtk_label_get_text (GtkLabel *label)
{
  LabelData *d = label_data (GTK_WIDGET (label));
  QString t = d->label;
  if (d->markup) t = QTextDocumentFragment::fromHtml (gtkqt_markup_to_html (d->label.toUtf8 ().constData ())).toPlainText ();
  if (d->underline) t.remove (QRegularExpression (QStringLiteral ("_(?!_)"))).replace (QStringLiteral ("__"), QStringLiteral ("_"));
  return gtkqt_ret (GTK_WIDGET (label), t);
}

void gtk_label_set_label (GtkLabel *label, const gchar *str)
{
  LabelData *d = label_data (GTK_WIDGET (label));
  label_set_text_full (label, str, d->markup, d->underline);
}

const gchar *gtk_label_get_label (GtkLabel *label)
{
  return gtkqt_ret (GTK_WIDGET (label), label_data (GTK_WIDGET (label))->label);
}

void gtk_label_set_markup (GtkLabel *label, const gchar *str)
{
  label_set_text_full (label, str, true, false);
}

void gtk_label_set_markup_with_mnemonic (GtkLabel *label, const gchar *str)
{
  label_set_text_full (label, str, true, true);
}

void gtk_label_set_text_with_mnemonic (GtkLabel *label, const gchar *str)
{
  label_set_text_full (label, str, false, true);
}

void gtk_label_set_use_markup (GtkLabel *label, gboolean setting)
{
  label_data (GTK_WIDGET (label))->markup = setting;
  label_refresh (GTK_WIDGET (label));
}

gboolean gtk_label_get_use_markup (GtkLabel *label) { return label_data (GTK_WIDGET (label))->markup; }

/* one line: no wrapping, line breaks shown as spaces */
void gtk_label_set_single_line_mode (GtkLabel *label, gboolean single)
{
  g_object_set_data (G_OBJECT (label), "gtkqt-single-line", GINT_TO_POINTER (single));
  if (auto *l = gtkqt_q<QLabel> (GTK_WIDGET (label))) {
    if (single) l->setWordWrap (false);
    l->setSizePolicy (l->sizePolicy ().horizontalPolicy (), single ? QSizePolicy::Fixed : QSizePolicy::Preferred);
  }
  label_refresh (GTK_WIDGET (label));
}
gboolean gtk_label_get_single_line_mode (GtkLabel *label) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (label), "gtkqt-single-line")); }

void gtk_label_set_use_underline (GtkLabel *label, gboolean setting)
{
  label_data (GTK_WIDGET (label))->underline = setting;
  label_refresh (GTK_WIDGET (label));
}

gboolean gtk_label_get_use_underline (GtkLabel *label) { return label_data (GTK_WIDGET (label))->underline; }

void gtk_label_set_mnemonic_widget (GtkLabel *label, GtkWidget *widget)
{
  LabelData *d = label_data (GTK_WIDGET (label));
  if (d->mnemonic_widget == widget) return;
  if (d->mnemonic_widget) {
    g_object_weak_unref (G_OBJECT (d->mnemonic_widget), label_mnemonic_widget_gone, label);
    gtk_widget_remove_mnemonic_label (d->mnemonic_widget, GTK_WIDGET (label));
  }
  d->mnemonic_widget = widget;
  if (widget) {
    g_object_weak_ref (G_OBJECT (widget), label_mnemonic_widget_gone, label);
    gtk_widget_add_mnemonic_label (widget, GTK_WIDGET (label));
  }
  label_refresh (GTK_WIDGET (label));
}

/* the label's text as Pango lays it out in the label's font and width;
 * the layout stays the label's */
PangoLayout *gtk_label_get_layout (GtkLabel *label)
{
  GtkWidget *w = GTK_WIDGET (label);
  LabelData *d = label_data (w);
  PangoLayout *layout = gtk_widget_create_pango_layout (w, nullptr);
  QByteArray text = d->label.toUtf8 ();
  if (d->markup) {
    if (d->underline) pango_layout_set_markup_with_accel (layout, text.constData (), -1, '_', nullptr);
    else pango_layout_set_markup (layout, text.constData (), -1);
  } else {
    QByteArray plain = d->underline ? QByteArray (gtk_label_get_text (label)) : text;
    pango_layout_set_text (layout, plain.constData (), -1);
  }
  if (d->attrs) pango_layout_set_attributes (layout, d->attrs);
  auto *ql = gtkqt_q<QLabel> (w);
  if (ql && ql->wordWrap ()) {
    pango_layout_set_width (layout, ql->contentsRect ().width () * PANGO_SCALE);
    pango_layout_set_wrap (layout, d->wrap_mode);
  }
  if (ql) {
    Qt::Alignment h = ql->alignment () & Qt::AlignHorizontal_Mask;
    pango_layout_set_alignment (layout, h & Qt::AlignRight ? PANGO_ALIGN_RIGHT : h & Qt::AlignHCenter ? PANGO_ALIGN_CENTER
                                                                                                         : PANGO_ALIGN_LEFT);
  }
  g_object_set_data_full (G_OBJECT (label), "gtkqt-layout", layout, g_object_unref);
  return layout;
}

/* where that layout is drawn in the label, from its alignment */
void gtk_label_get_layout_offsets (GtkLabel *label, gint *x, gint *y)
{
  PangoLayout *layout = gtk_label_get_layout (label);
  PangoRectangle logical;
  pango_layout_get_pixel_extents (layout, nullptr, &logical);
  auto *ql = gtkqt_q<QLabel> (GTK_WIDGET (label));
  QRect r = ql ? ql->contentsRect () : QRect ();
  Qt::Alignment a = ql ? ql->alignment () : Qt::AlignCenter;
  int lx = r.x (), ly = r.y ();
  if (!(pango_layout_get_width (layout) > 0)) {
    if (a & Qt::AlignRight) lx = r.right () + 1 - logical.width;
    else if (a & Qt::AlignHCenter) lx = r.x () + (r.width () - logical.width) / 2;
  }
  if (a & Qt::AlignBottom) ly = r.bottom () + 1 - logical.height;
  else if (a & Qt::AlignVCenter) ly = r.y () + (r.height () - logical.height) / 2;
  if (x) *x = lx - logical.x;
  if (y) *y = ly - logical.y;
}

static void label_set_halign (GtkLabel *label, Qt::Alignment h)
{
  if (auto *l = gtkqt_q<QLabel> (GTK_WIDGET (label))) l->setAlignment (h | (l->alignment () & Qt::AlignVertical_Mask));
}

void gtk_label_set_justify (GtkLabel *label, GtkJustification jtype)
{
  if (jtype == GTK_JUSTIFY_FILL) label_set_halign (label, Qt::AlignJustify);
  else if (jtype == GTK_JUSTIFY_RIGHT) label_set_halign (label, Qt::AlignRight);
  else if (jtype == GTK_JUSTIFY_LEFT) label_set_halign (label, Qt::AlignLeft);
  else label_set_halign (label, Qt::AlignHCenter);
}

void gtk_label_set_xalign (GtkLabel *label, gfloat xalign)
{
  g_object_set_data (G_OBJECT (label), "gtkqt-xalign", GINT_TO_POINTER ((int) (xalign * 1000)));
  label_set_halign (label, xalign < 0.25 ? Qt::AlignLeft : xalign > 0.75 ? Qt::AlignRight : Qt::AlignHCenter);
}

gfloat gtk_label_get_xalign (GtkLabel *label)
{
  gpointer p = g_object_get_data (G_OBJECT (label), "gtkqt-xalign");
  return p ? GPOINTER_TO_INT (p) / 1000.0f : 0.5f;
}

void gtk_label_set_yalign (GtkLabel *label, gfloat yalign)
{
  if (auto *l = gtkqt_q<QLabel> (GTK_WIDGET (label)))
    l->setAlignment ((l->alignment () & Qt::AlignHorizontal_Mask) |
                     (yalign < 0.25 ? Qt::AlignTop : yalign > 0.75 ? Qt::AlignBottom : Qt::AlignVCenter));
}

void gtk_label_set_line_wrap (GtkLabel *label, gboolean wrap) { gtk_label_set_wrap (label, wrap); }
void gtk_label_set_wrap (GtkLabel *label, gboolean wrap) { if (auto *l = gtkqt_q<QLabel> (GTK_WIDGET (label))) l->setWordWrap (wrap); }
/* Qt breaks between words; a word longer than the line is broken too */
void gtk_label_set_wrap_mode (GtkLabel *label, PangoWrapMode wrap_mode) { label_data (GTK_WIDGET (label))->wrap_mode = wrap_mode; }
PangoWrapMode gtk_label_get_wrap_mode (GtkLabel *label) { return label_data (GTK_WIDGET (label))->wrap_mode; }
void gtk_label_set_line_wrap_mode (GtkLabel *label, PangoWrapMode wrap_mode) { gtk_label_set_wrap_mode (label, wrap_mode); }
PangoWrapMode gtk_label_get_line_wrap_mode (GtkLabel *label) { return gtk_label_get_wrap_mode (label); }
gboolean gtk_label_get_line_wrap (GtkLabel *label)
{
  auto *l = gtkqt_q<QLabel> (GTK_WIDGET (label));
  return l && l->wordWrap ();
}
gboolean gtk_label_get_wrap (GtkLabel *label) { return gtk_label_get_line_wrap (label); }

void gtk_label_set_attributes (GtkLabel *label, PangoAttrList *attrs)
{
  LabelData *d = label_data (GTK_WIDGET (label));
  if (attrs) pango_attr_list_ref (attrs);
  if (d->attrs) pango_attr_list_unref (d->attrs);
  d->attrs = attrs;
  label_refresh (GTK_WIDGET (label));
  g_object_notify (G_OBJECT (label), "attributes");
}
PangoAttrList *gtk_label_get_attributes (GtkLabel *label) { return label_data (GTK_WIDGET (label))->attrs; }

void gtk_label_set_angle (GtkLabel *label, gdouble angle)
{
  auto *l = dynamic_cast<GtkQtLabel *> (gtkqt_obj (GTK_WIDGET (label)));
  if (!l) return;
  angle = std::fmod (angle, 360.0);
  if (angle < 0) angle += 360;
  if (l->angle == angle) return;
  l->angle = angle;
  l->updateGeometry ();
  l->update ();
  g_object_notify (G_OBJECT (label), "angle");
}
gdouble gtk_label_get_angle (GtkLabel *label)
{
  auto *l = dynamic_cast<GtkQtLabel *> (gtkqt_obj (GTK_WIDGET (label)));
  return l ? l->angle : 0;
}

void gtk_label_set_selectable (GtkLabel *label, gboolean setting)
{
  if (auto *l = gtkqt_q<QLabel> (GTK_WIDGET (label)))
    l->setTextInteractionFlags (setting ? Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard : Qt::LinksAccessibleByMouse);
}

void gtk_label_set_ellipsize (GtkLabel *label, PangoEllipsizeMode mode)
{
  if (auto *l = dynamic_cast<GtkQtLabel *> (gtkqt_obj (GTK_WIDGET (label)))) {
    l->elide = mode == PANGO_ELLIPSIZE_START ? Qt::ElideLeft : mode == PANGO_ELLIPSIZE_MIDDLE ? Qt::ElideMiddle
               : mode == PANGO_ELLIPSIZE_END ? Qt::ElideRight : Qt::ElideNone;
    l->updateGeometry ();
    l->update ();
  }
}

void gtk_label_set_width_chars (GtkLabel *label, gint n_chars)
{
  if (auto *l = gtkqt_q<QLabel> (GTK_WIDGET (label)))
    l->setMinimumWidth (n_chars > 0 ? l->fontMetrics ().averageCharWidth () * n_chars : 0);
}

void gtk_label_set_max_width_chars (GtkLabel *label, gint n_chars)
{
  if (auto *l = gtkqt_q<QLabel> (GTK_WIDGET (label)))
    l->setMaximumWidth (n_chars > 0 ? l->fontMetrics ().averageCharWidth () * n_chars : QWIDGETSIZE_MAX);
}

void gtk_label_set_pattern (GtkLabel *, const gchar *) {}

void gtk_misc_set_alignment (GtkMisc *misc, gfloat xalign, gfloat yalign)
{
  if (GTK_IS_LABEL (misc)) {
    gtk_label_set_xalign (GTK_LABEL (misc), xalign);
    gtk_label_set_yalign (GTK_LABEL (misc), yalign);
  } else if (auto *l = gtkqt_q<QLabel> (misc)) {
    l->setAlignment ((xalign < 0.25 ? Qt::AlignLeft : xalign > 0.75 ? Qt::AlignRight : Qt::AlignHCenter) |
                     (yalign < 0.25 ? Qt::AlignTop : yalign > 0.75 ? Qt::AlignBottom : Qt::AlignVCenter));
  }
}

void gtk_misc_set_padding (GtkMisc *misc, gint xpad, gint ypad)
{
  g_object_set_data (G_OBJECT (misc), "gtkqt-xpad", GINT_TO_POINTER (xpad));
  g_object_set_data (G_OBJECT (misc), "gtkqt-ypad", GINT_TO_POINTER (ypad));
  if (QWidget *qw = gtkqt_qw (misc)) qw->setContentsMargins (xpad, ypad, xpad, ypad);
}

void gtk_misc_get_padding (GtkMisc *misc, gint *xpad, gint *ypad)
{
  if (xpad) *xpad = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (misc), "gtkqt-xpad"));
  if (ypad) *ypad = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (misc), "gtkqt-ypad"));
}

} /* extern "C" */

/* ======================================================================
 * GtkButton family
 * ====================================================================== */
static void button_clicked_cb (GtkWidget *w)
{
  g_signal_emit_by_name (w, "clicked");
  if (w->priv->destroyed) return;
  if (const char *action = (const char *) g_object_get_data (G_OBJECT (w), "gtkqt-action-name"))
  {
    gtkqt_activate_action (w, action, (GVariant *) g_object_get_data (G_OBJECT (w), "gtkqt-action-target"));
    if (!w->priv->destroyed) gtkqt_action_helper_sync (w);
  }
}

/* GTK's order on a click: "released" (whose default handler emits
 * "clicked", which toggles a toggle button) runs the program's released
 * handlers last. Qt emits released before clicked, so ours waits for the
 * clicked that follows (or for the event loop, when the pointer left). */
static void release_now (GtkWidget *w)
{
  if (!g_object_get_data (G_OBJECT (w), "gtkqt-release-pending")) return;
  g_object_set_data (G_OBJECT (w), "gtkqt-release-pending", nullptr);
  g_signal_emit_by_name (w, "released");
}

static void button_connect (GtkWidget *w, QAbstractButton *b)
{
  gtkqt_connect (w, b, &QAbstractButton::clicked, [] (GtkWidget *bw, bool) {
    button_clicked_cb (bw);
    if (!bw->priv->destroyed) release_now (bw);
  });
  gtkqt_connect (w, b, &QAbstractButton::pressed, [] (GtkWidget *bw) { g_signal_emit_by_name (bw, "pressed"); });
  gtkqt_connect (w, b, &QAbstractButton::released, [b] (GtkWidget *bw) {
    g_object_set_data (G_OBJECT (bw), "gtkqt-release-pending", GINT_TO_POINTER (1));
    GtkWidget *keep = GTK_WIDGET (g_object_ref (bw));
    QTimer::singleShot (0, b, [keep] {
      GtkQtEmitGuard guard;
      if (!keep->priv->destroyed) release_now (keep);
      g_object_unref (keep);
    });
  });
}

/* Toggle, check and radio buttons change state in GtkToggleButton's
 * "clicked" default handler, as in GTK, not by themselves: handlers of
 * "clicked" (and accelerators emitting it) then see the new state. */
template <class Base> class GtkQtToggle : public Base {
protected:
  void nextCheckState () override {}
};

/* A check or radio button whose theme colours its indicator ("checkbutton
 * check { background-color; border }", GIMP's dark theme): the box or
 * circle drawn in those colours, the mark in the text colour. Qt's style
 * drew a box GIMP's palette made invisible. */
template <class Base> class GtkQtCheckLike : public GtkQtToggle<Base> {
  static constexpr bool radio = std::is_same<Base, QRadioButton>::value;
  mutable GtkQtCssBoxCache cache;
  /* gtk_toggle_button_set_mode (FALSE): no indicator, a toggle button's
   * look (GIMP's icon choices) */
  QStyleOptionButton button_option () const
  {
    QStyleOptionButton o;
    o.initFrom (this);
    o.text = this->text ();
    o.icon = this->icon ();
    o.iconSize = this->iconSize ();
    o.features = QStyleOptionButton::None;
    /* relief NONE: a frame only while pressed in (or under the pointer) */
    auto *gw = (GtkWidget *) this->property ("_gtkqt_widget").template value<void *> ();
    if (gw && GPOINTER_TO_INT (g_object_get_data (G_OBJECT (gw), "gtkqt-relief")) == GTK_RELIEF_NONE &&
        !(o.state & QStyle::State_MouseOver))
      o.features |= QStyleOptionButton::Flat;
    if (this->isChecked ()) o.state |= QStyle::State_On;
    o.state |= this->isDown () || this->isChecked () ? QStyle::State_Sunken : QStyle::State_Raised;
    return o;
  }
  QSize button_size (QSize qt) const
  {
    QStyleOptionButton o = button_option ();
    if (this->layout () && o.text.isEmpty ()) {
      QSize l = this->layout ()->sizeHint ();
      int frame = qMin (1, this->style ()->pixelMetric (QStyle::PM_DefaultFrameWidth, nullptr, this));
      return QSize (l.width () + 2 * frame, qMax (l.height (), qt.height ()));
    }
    QSize c = this->fontMetrics ().size (Qt::TextShowMnemonic, o.text);
    QSize sz = this->style ()->sizeFromContents (QStyle::CT_PushButton, &o, c, this);
    /* without the 80 pixels Qt gives a push button with text: these are
       choices side by side (GIMP's 0..100 / 0..255, LCh / HSV), as narrow
       as their labels in GTK */
    if (!o.text.isEmpty ()) {
      QStyle *st = this->style ();
      int w = c.width () + st->pixelMetric (QStyle::PM_ButtonMargin, &o, this)
              + 2 * st->pixelMetric (QStyle::PM_DefaultFrameWidth, &o, this);
      if (!o.icon.isNull ()) w += o.iconSize.width () + 4;
      sz.setWidth (qMin (sz.width (), w));
    }
    return sz;
  }
public:
  bool no_indicator () const { return this->property ("_gtkqt_no_indicator").toBool (); }
  /* GTK 2: a button with no label is its indicator with indicator-spacing
     and the focus line and padding round it (GIMP's colour scales' radio
     buttons, which have their labels beside them) */
  /* the room before the indicator, -1 for a button with a label */
  int bare_inset () const
  {
    auto *gw = (GtkWidget *) this->property ("_gtkqt_widget").template value<void *> ();
    if (gtkqt_api > 2 || !gw || !this->text ().isEmpty () || this->layout () || GTK_BIN (gw)->child) return -1;
    gint sp = 2, fw = 1, fp = 1;
    gtk_widget_style_get (gw, "indicator-spacing", &sp, "focus-line-width", &fw, "focus-padding", &fp, nullptr);
    return sp + fw + fp;
  }
  QSize bare_size (QSize qt) const
  {
    int in = bare_inset ();
    if (in < 0) return qt;
    int ind = this->style ()->pixelMetric (radio ? QStyle::PM_ExclusiveIndicatorWidth : QStyle::PM_IndicatorWidth, nullptr, this);
    return QSize (qMax (qt.width (), ind + 2 * in), qMax (qt.height (), ind + 2 * in));
  }
  QSize sizeHint () const override { return no_indicator () ? button_size (Base::sizeHint ()) : bare_size (Base::sizeHint ()); }
  QSize minimumSizeHint () const override { return no_indicator () ? button_size (Base::minimumSizeHint ()) : bare_size (Base::minimumSizeHint ()); }
  bool hitButton (const QPoint &pos) const override { return no_indicator () ? this->rect ().contains (pos) : Base::hitButton (pos); }
protected:
  void paintEvent (QPaintEvent *e) override
  {
    if (no_indicator ()) {
      QStylePainter p (this);
      p.drawControl (QStyle::CE_PushButton, button_option ());
      return;
    }
    auto *gw = (GtkWidget *) this->property ("_gtkqt_widget").template value<void *> ();
    const GtkQtCssBox *b = gw ? &cache.get (gw, { QByteArray (radio ? "radio" : "check") }) : nullptr;
    /* GTK 2: a theme's (gtkrc's) colours: the indicator is GTK's, base[]
     * inside a text[] outline (Qt's outline, a shade of the window colour,
     * vanishes on a dark theme's base) */
    bool rc = (!b || (!b->bg_set && !b->border_color_set)) && gtkqt_api <= 2 && gw &&
              this->palette ().color (QPalette::Active, QPalette::Base) != QApplication::palette ().color (QPalette::Active, QPalette::Base);
    int inset = bare_inset ();
    if (!rc && (!b || (!b->bg_set && !b->border_color_set))) {
      if (inset <= 0) { Base::paintEvent (e); return; }
      QStylePainter p (this);
      QStyleOptionButton opt;
      this->initStyleOption (&opt);
      opt.rect.adjust (inset, 0, 0, 0);
      p.drawControl (radio ? QStyle::CE_RadioButton : QStyle::CE_CheckBox, opt);
      return;
    }
    QStylePainter p (this);
    QStyleOptionButton opt;
    this->initStyleOption (&opt);
    if (inset > 0) opt.rect.adjust (inset, 0, 0, 0);
    QStyle *st = this->style ();
    QStyleOptionButton lo = opt;
    lo.rect = st->subElementRect (radio ? QStyle::SE_RadioButtonContents : QStyle::SE_CheckBoxContents, &opt, this);
    /* GTK 2 shows a ticked button in its ACTIVE state: the theme's
     * fg[ACTIVE] for the label */
    if (rc && (opt.state & QStyle::State_On) && (opt.state & QStyle::State_Enabled) && gw->style) {
      const GdkColor &c = gw->style->fg[GTK_STATE_ACTIVE];
      lo.palette.setColor (QPalette::WindowText, QColor (c.red >> 8, c.green >> 8, c.blue >> 8));
    }
    p.drawControl (radio ? QStyle::CE_RadioButtonLabel : QStyle::CE_CheckBoxLabel, lo);
    if (opt.state & QStyle::State_HasFocus && this->testAttribute (Qt::WA_KeyboardFocusChange)) {
      QStyleOptionFocusRect fr;
      fr.initFrom (this);
      fr.rect = st->subElementRect (radio ? QStyle::SE_RadioButtonFocusRect : QStyle::SE_CheckBoxFocusRect, &opt, this);
      p.drawPrimitive (QStyle::PE_FrameFocusRect, fr);
    }
    QRect ind = st->subElementRect (radio ? QStyle::SE_RadioButtonIndicator : QStyle::SE_CheckBoxIndicator, &opt, this);
    int minsz = rc ? 0 : qMax (b->min_width, b->min_height);
    int sz = qMin (qMin (ind.width (), ind.height ()) + 2, minsz > 0 ? minsz : ind.width ());
    QRectF r (ind.center ().x () - sz / 2.0 + 0.5, ind.center ().y () - sz / 2.0 + 0.5, sz - 1, sz - 1);
    bool enabled = opt.state & QStyle::State_Enabled;
    QColor bg = !rc && b->bg_set ? QColor::fromRgba (b->bg) : opt.palette.color (QPalette::Base);
    if (!enabled) bg = opt.palette.color (QPalette::Window);
    QColor bd = !rc && b->border_color_set ? QColor::fromRgba (b->border_color) : opt.palette.color (QPalette::Mid);
    QColor fg = opt.palette.color (enabled ? QPalette::Active : QPalette::Disabled, QPalette::WindowText);
    if (rc) {
      bd = opt.palette.color (enabled ? QPalette::Active : QPalette::Disabled, QPalette::Text);
      fg = bd;
    }
    p.setRenderHint (QPainter::Antialiasing, radio);
    p.setPen (rc ? QPen (bd, 1) : b->border[0] > 0 || b->border_color_set ? QPen (bd, qMax (1, b->border[0])) : QPen (Qt::NoPen));
    p.setBrush (bg);
    if (radio) p.drawEllipse (r);
    else p.drawRect (r);
    p.setRenderHint (QPainter::Antialiasing, true);
    if (radio) {
      if (opt.state & QStyle::State_On) {
        p.setPen (Qt::NoPen);
        p.setBrush (fg);
        double d = sz / 2.6;
        p.drawEllipse (r.center (), d / 2, d / 2);
      }
    } else if (opt.state & QStyle::State_NoChange) {
      p.setPen (QPen (fg, qMax (2.0, sz / 7.0), Qt::SolidLine, Qt::FlatCap));
      p.drawLine (QPointF (r.left () + sz * 0.25, r.center ().y ()), QPointF (r.right () - sz * 0.25, r.center ().y ()));
    } else if (opt.state & QStyle::State_On) {
      p.setPen (QPen (fg, qMax (1.6, sz / 8.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      QPointF pts[3] = { QPointF (r.left () + sz * 0.22, r.top () + sz * 0.52), QPointF (r.left () + sz * 0.42, r.top () + sz * 0.72),
                         QPointF (r.left () + sz * 0.78, r.top () + sz * 0.28) };
      p.drawPolyline (pts, 3);
    }
  }
};

static void toggle_real_clicked (GtkButton *button)
{
  auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (button));
  if (!b) return;
  if (GTK_IS_RADIO_BUTTON (button)) { if (!b->isChecked ()) b->setChecked (true); }
  else b->setChecked (!b->isChecked ());
}

static void toggle_connect (GtkWidget *w, QAbstractButton *b)
{
  b->setCheckable (true);
  gtkqt_connect (w, b, &QAbstractButton::toggled, [] (GtkWidget *bw, bool on) {
    GTK_TOGGLE_BUTTON (bw)->active = on;
    g_signal_emit_by_name (bw, "toggled");
    g_object_notify (G_OBJECT (bw), "active");
  });
}

/* A GtkButton with a child widget (an image, a box) instead of its own
 * text is as wide as GTK makes it: the child, 8px padding a side, a 16px
 * minimum and the border; Qt's push button metrics made GIMP's dock menu
 * buttons 42px wide and pushed the dock tabs into scrolling. The height
 * stays Qt's. */
class GtkQtPushButton : public QPushButton {
public:
  /* a text button the program's CSS gives padding or a minimum size:
   * GTK's sum of content, padding and border. Sides the CSS leaves at 0
   * keep Qt's own margins, a border it leaves out Qt's frame. */
  QSize css_text_size (QSize qt) const
  {
    auto *gw = (GtkWidget *) property ("_gtkqt_widget").value<void *> ();
    if (gtkqt_api < 3 || !gw || !gw->priv || gw->priv->destroyed) return qt;
    const GtkQtCssBox &b = box_cache.get (gw, {});
    bool pad = b.padding[0] + b.padding[1] + b.padding[2] + b.padding[3] > 0;
    if (!b.set || (!pad && b.min_width < 0 && b.min_height < 0)) return qt;
    QFontMetrics fm (font ());
    QSize c = fm.size (Qt::TextShowMnemonic, text ());
    if (!icon ().isNull ()) {
      c.rwidth () += iconSize ().width () + (text ().isEmpty () ? 0 : 4);
      c.setHeight (qMax (c.height (), iconSize ().height ()));
    }
    int frame = qMax (1, style ()->pixelMetric (QStyle::PM_DefaultFrameWidth, nullptr, this));
    int bd[4];
    bool has_border = b.border[0] + b.border[1] + b.border[2] + b.border[3] > 0;
    for (int i = 0; i < 4; i++) bd[i] = has_border ? b.border[i] : frame;
    /* (Qt's own hint: the minimum hint calls the virtual one, ours) */
    QSize nat = QPushButton::sizeHint ();
    int ph = pad ? b.padding[1] + b.padding[3] : qMax (0, nat.width () - c.width () - 2 * frame);
    int pv = pad ? b.padding[0] + b.padding[2] : qMax (0, nat.height () - c.height () - 2 * frame);
    if (!pad && b.min_width >= 0) ph = qMax (0, style ()->pixelMetric (QStyle::PM_ButtonMargin, nullptr, this));
    return QSize (qMax (b.min_width, c.width ()) + ph + bd[1] + bd[3], qMax (b.min_height, c.height ()) + pv + bd[0] + bd[2]);
  }
  QSize gtk_size (QSize qt) const
  {
    if (!text ().isEmpty () || !icon ().isNull ()) return css_text_size (qt);
    if (!layout ()) return qt;
    /* the theme's box ("GimpDock button { padding: 0 2px }") around the child */
    auto *gw = (GtkWidget *) property ("_gtkqt_widget").value<void *> ();
    GtkQtCssBox css_box = gw ? box_cache.get (gw, {}) : GtkQtCssBox ();
    /* (a rule with only a margin or a colour leaves GTK's own padding) */
    if (css_box.set && css_box.padding[1] + css_box.padding[3] == 0 && css_box.min_width < 0) css_box.set = false;
    if (css_box.set) {
      const GtkQtCssBox &b = css_box;
      QMargins m (b.padding[3] + b.border[3], b.padding[0] + b.border[0], b.padding[1] + b.border[1], b.padding[2] + b.border[2]);
      if (layout ()->contentsMargins () != m) {
        layout ()->setContentsMargins (m);
        layout ()->activate ();   /* its minimum is the button's, hidden or not */
      }
    }
    if (css_box.set) {
      QSize c = layout ()->sizeHint ().shrunkBy (layout ()->contentsMargins ());
      const GtkQtCssBox &b = css_box;
      int w = qMax (b.min_width, c.width ()) + b.padding[1] + b.padding[3] + b.border[1] + b.border[3];
      int h = qMax (b.min_height, c.height ()) + b.padding[0] + b.padding[2] + b.border[0] + b.border[2];
      return QSize (w, qMax (h, qt.height ()));
    }
    QSize l = layout ()->sizeHint ();   /* the child and the layout's 8px margins */
    int frame = style ()->pixelMetric (QStyle::PM_DefaultFrameWidth, nullptr, this);
    return QSize (qMax (l.width (), 16 + 16) + 2 * qMin (frame, 1), qMax (qt.height (), l.height ()));
  }
  mutable GtkQtCssBoxCache box_cache;
  QSize sizeHint () const override { return gtk_size (QPushButton::sizeHint ()); }
  QSize minimumSizeHint () const override { return gtk_size (QPushButton::minimumSizeHint ()); }
};

static QObject *button_create (GtkWidget *w)
{
  /* a tool button's inner button is its QToolButton (GTK 2/3 programs
   * set its relief and focus, and connect to it) */
  if (w->parent && GTK_IS_TOOL_BUTTON (w->parent) && GTK_BIN (w->parent)->child == w)
    if (auto *tb = gtkqt_q<QToolButton> (w->parent)) {
      g_object_set_data (G_OBJECT (w), "gtkqt-borrowed", GINT_TO_POINTER (1));
      g_object_set_data (G_OBJECT (w), "gtkqt-borrowed-from", w->parent);
      return tb;
    }
  auto *b = new GtkQtPushButton;
  button_connect (w, b);
  return b;
}

/* A label inside a button (gtk_button_new_with_label makes one, as GTK does;
 * GTK 1/2 programs reach it with GTK_BIN (button)->child) is shown as the
 * Qt button's own text: its QLabel stays out of the button. */
static bool syncing_button_label = false;
static void label_mirror_to_button (GtkWidget *label)
{
  if (syncing_button_label) return;
  auto *b = label->parent ? gtkqt_q<QAbstractButton> (label->parent) : nullptr;
  if (!b) return;
  LabelData *d = label_data (label);
  QByteArray raw = d->label.toUtf8 ();
  QString text = d->markup ? gtkqt_str (gtk_label_get_text (GTK_LABEL (label))) : d->label;
  if (d->underline && !d->markup) b->setText (gtkqt_mnemonic (raw.constData ()));
  else b->setText (text.replace ('&', QStringLiteral ("&&")));
}

/* a check or radio button's child sits after its indicator; without one
 * (set_mode FALSE) it is padded as a button's */
static void toggle_child_margins (GtkWidget *w)
{
  auto *b = gtkqt_q<QAbstractButton> (w);
  if (!b || !b->layout () || !(qobject_cast<QCheckBox *> (b) || qobject_cast<QRadioButton *> (b))) return;
  bool radio = qobject_cast<QRadioButton *> (b);
  if (b->property ("_gtkqt_no_indicator").toBool ()) { b->layout ()->setContentsMargins (8, 4, 8, 4); return; }
  QStyle *st = b->style ();
  int ind = st->pixelMetric (radio ? QStyle::PM_ExclusiveIndicatorWidth : QStyle::PM_IndicatorWidth, nullptr, b);
  int gap = st->pixelMetric (radio ? QStyle::PM_RadioButtonLabelSpacing : QStyle::PM_CheckBoxLabelSpacing, nullptr, b);
  b->layout ()->setContentsMargins (ind + gap, 0, 0, 0);
}

static void button_place (GtkContainer *c, GtkWidget *child)
{
  auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (c));
  QWidget *cw = gtkqt_qw (child);
  if (!b || !cw) return;
  if (GTK_IS_LABEL (child)) {
    g_object_set_data (G_OBJECT (child), "gtkqt-button-text", GINT_TO_POINTER (1));
    cw->hide ();
    label_mirror_to_button (child);
    return;
  }
  if (!b->layout ()) {
    auto *l = new QHBoxLayout (b);
    l->setContentsMargins (8, 4, 8, 4);
    /* the button grows with what is packed into the child later */
    l->setSizeConstraint (QLayout::SetMinimumSize);
    toggle_child_margins (GTK_WIDGET (c));
  }
  b->layout ()->addWidget (cw);
  cw->setAttribute (Qt::WA_TransparentForMouseEvents);
}

G_DEFINE_TYPE_WITH_CODE (GtkButton, gtk_button, GTK_TYPE_BIN, G_IMPLEMENT_INTERFACE (GTK_TYPE_ACTIVATABLE, gtkqt_activatable_iface_init))
static void gtk_button_init (GtkButton *b) { gtk_widget_set_has_window (GTK_WIDGET (b), FALSE); }
static void gtk_button_class_init (GtkButtonClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), button_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), button_place, [] (GtkContainer *c, GtkWidget *child) {
    if (g_object_get_data (G_OBJECT (child), "gtkqt-button-text")) {
      g_object_set_data (G_OBJECT (child), "gtkqt-button-text", nullptr);
      if (auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (c))) b->setText (QString ());
      return;
    }
    gtkqt_bin_unplace_simple (c, child);
  });
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("clicked", t, (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_ACTION), G_STRUCT_OFFSET (GtkButtonClass, clicked),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("pressed", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkButtonClass, pressed), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("released", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkButtonClass, released), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("enter", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkButtonClass, enter), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("leave", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkButtonClass, leave), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("activate", t, (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_ACTION), G_STRUCT_OFFSET (GtkButtonClass, activate),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  klass->activate = [] (GtkButton *b) { gtk_button_clicked (b); };
  gtkqt_prop (klass, g_param_spec_string ("label", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_button_set_label (GTK_BUTTON (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_button_get_label (GTK_BUTTON (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("use-underline", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_button_set_use_underline (GTK_BUTTON (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("use-stock", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_button_set_use_stock (GTK_BUTTON (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("icon-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_button_set_icon_name (GTK_BUTTON (o), g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("relief", nullptr, nullptr, gtk_relief_style_get_type (), GTK_RELIEF_NORMAL, RW),
              [] (GObject *o, const GValue *v) { gtk_button_set_relief (GTK_BUTTON (o), (GtkReliefStyle) g_value_get_enum (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("has-frame", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_button_set_has_frame (GTK_BUTTON (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_object ("image", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_button_set_image (GTK_BUTTON (o), (GtkWidget *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_button_get_image (GTK_BUTTON (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("always-show-image", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_button_set_always_show_image (GTK_BUTTON (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_button_get_always_show_image (GTK_BUTTON (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("image-position", nullptr, nullptr, gtk_position_type_get_type (), GTK_POS_LEFT, RW),
              [] (GObject *o, const GValue *v) { gtk_button_set_image_position (GTK_BUTTON (o), (GtkPositionType) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_button_get_image_position (GTK_BUTTON (o))); });
  gtkqt_prop (klass, g_param_spec_string ("action-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_actionable_set_action_name ((GtkActionable *) o, g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_actionable_get_action_name ((GtkActionable *) o)); });
  gtkqt_activatable_install_props (klass);
  gtkqt_prop (klass, g_param_spec_variant ("action-target", nullptr, nullptr, G_VARIANT_TYPE_ANY, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_actionable_set_action_target_value ((GtkActionable *) o, g_value_get_variant (v)); }, nullptr);
}

/* GtkToggleButton */
static QObject *toggle_create (GtkWidget *w)
{
  auto *b = new GtkQtToggle<GtkQtPushButton>;   /* (sized as a button: an empty QPushButton is as wide as "XXXX") */
  button_connect (w, b);
  toggle_connect (w, b);
  return b;
}

G_DEFINE_TYPE (GtkToggleButton, gtk_toggle_button, GTK_TYPE_BUTTON)
static void gtk_toggle_button_init (GtkToggleButton *) {}
static void gtk_toggle_button_class_init (GtkToggleButtonClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), toggle_create);
  GTK_BUTTON_CLASS (klass)->clicked = toggle_real_clicked;
  g_signal_new ("toggled", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkToggleButtonClass, toggled),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_boolean ("active", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("draw-indicator", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_toggle_button_set_mode (GTK_TOGGLE_BUTTON (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_toggle_button_get_mode (GTK_TOGGLE_BUTTON (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("inconsistent", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_toggle_button_set_inconsistent (GTK_TOGGLE_BUTTON (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_object ("group", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) {
                auto *g = (GtkWidget *) g_value_get_object (v);
                if (GTK_IS_CHECK_BUTTON (o)) gtk_check_button_set_group (GTK_CHECK_BUTTON (o), g ? GTK_CHECK_BUTTON (g) : nullptr);
                else gtk_toggle_button_set_group (GTK_TOGGLE_BUTTON (o), g ? GTK_TOGGLE_BUTTON (g) : nullptr);
              }, nullptr);
}

/* GtkCheckButton */
static QObject *check_create (GtkWidget *w)
{
  auto *b = new GtkQtCheckLike<QCheckBox>;
  button_connect (w, b);
  toggle_connect (w, b);
  return b;
}

G_DEFINE_TYPE (GtkCheckButton, gtk_check_button, GTK_TYPE_TOGGLE_BUTTON)
static void gtk_check_button_init (GtkCheckButton *) {}
static void gtk_check_button_class_init (GtkCheckButtonClass *klass) { gtkqt_set_create (GTK_WIDGET_CLASS (klass), check_create); }

/* Radio groups (GTK 2/3 GSList groups and GTK 4 set_group) */
struct RadioGroup {
  QPointer<QButtonGroup> qgroup;
  GSList *members = nullptr;     /* newest first, like GTK */
  int refs = 0;
};

static RadioGroup *radio_group_of (GtkWidget *w) { return static_cast<RadioGroup *> (g_object_get_data (G_OBJECT (w), "gtkqt-radio-group")); }

static void radio_leave (gpointer data, GObject *where)
{
  auto *g = static_cast<RadioGroup *> (data);
  g->members = g_slist_remove (g->members, where);
  if (--g->refs == 0) { delete g->qgroup.data (); delete g; }
}

static void radio_join (GtkWidget *w, RadioGroup *g)
{
  if (g && radio_group_of (w) == g) return;
  if (RadioGroup *old = radio_group_of (w)) {
    if (auto *b = gtkqt_q<QAbstractButton> (w)) if (old->qgroup) old->qgroup->removeButton (b);
    g_object_weak_unref (G_OBJECT (w), radio_leave, old);
    radio_leave (old, G_OBJECT (w));
  }
  if (!g) {
    g = new RadioGroup;
    gtkqt_ensure_app ();
    g->qgroup = new QButtonGroup;
    g->qgroup->setExclusive (true);
  }
  bool first = g->members == nullptr;
  /* as gtk_radio_button_set_group: joining a group with members makes it inactive */
  if (!first)
    if (auto *b = gtkqt_q<QAbstractButton> (w); b && b->isChecked ()) b->setChecked (false);
  g->members = g_slist_prepend (g->members, w);
  g->refs++;
  g_object_set_data (G_OBJECT (w), "gtkqt-radio-group", g);
  g_object_weak_ref (G_OBJECT (w), radio_leave, g);
  if (auto *b = gtkqt_q<QAbstractButton> (w)) {
    b->setAutoExclusive (false);
    g->qgroup->addButton (b);
    if (first && (GTK_IS_RADIO_BUTTON (w) || GTK_IS_RADIO_TOOL_BUTTON (w))) b->setChecked (true);
  }
}

/* for the other radio widgets (GtkRadioToolButton): join member's group, or a new one */
void gtkqt_radio_join (GtkWidget *w, GtkWidget *member)
{
  radio_join (w, member ? radio_group_of (member) : nullptr);
  if (member && !radio_group_of (member)) {
    radio_join (member, nullptr);
    radio_join (w, radio_group_of (member));
  }
}
GSList *gtkqt_radio_members (GtkWidget *w)
{
  RadioGroup *g = radio_group_of (w);
  return g ? g->members : nullptr;
}

static QObject *radio_create (GtkWidget *w)
{
  auto *b = new GtkQtCheckLike<QRadioButton>;
  b->setAutoExclusive (false);
  button_connect (w, b);
  toggle_connect (w, b);
  return b;
}

G_DEFINE_TYPE (GtkRadioButton, gtk_radio_button, GTK_TYPE_CHECK_BUTTON)
static void gtk_radio_button_init (GtkRadioButton *) {}
static void gtk_radio_button_class_init (GtkRadioButtonClass *klass) { gtkqt_set_create (GTK_WIDGET_CLASS (klass), radio_create); }

/* GtkLinkButton */
/* GTK 2.x: one program-wide function opens every link button's URI */
static GtkLinkButtonUriFunc link_uri_hook;
static gpointer link_uri_hook_data;
static GDestroyNotify link_uri_hook_destroy;

static QObject *link_create (GtkWidget *w)
{
  auto *b = new QPushButton;
  b->setFlat (true);
  b->setCursor (Qt::PointingHandCursor);
  QPalette pal = b->palette ();
  pal.setColor (QPalette::ButtonText, pal.color (QPalette::Link));
  b->setPalette (pal);
  QFont f = b->font ();
  f.setUnderline (true);
  b->setFont (f);
  gtkqt_connect (w, b, &QAbstractButton::clicked, [] (GtkWidget *bw, bool) { g_signal_emit_by_name (bw, "clicked"); });
  return b;
}

/* GTK opens the link from the "clicked" class closure, so gtk_button_clicked
 * and handlers that stop the emission behave as there */
static void link_clicked (GtkButton *button)
{
  const char *uri = (const char *) g_object_get_data (G_OBJECT (button), "gtkqt-uri");
  if (link_uri_hook) link_uri_hook (GTK_LINK_BUTTON (button), uri, link_uri_hook_data);
  else {
    gboolean handled = FALSE;
    g_signal_emit_by_name (button, "activate-link", &handled);
    if (!handled) QDesktopServices::openUrl (QUrl (gtkqt_str (uri)));
  }
  gtk_link_button_set_visited (GTK_LINK_BUTTON (button), TRUE);
}

G_DEFINE_TYPE (GtkLinkButton, gtk_link_button, GTK_TYPE_BUTTON)
static void gtk_link_button_init (GtkLinkButton *) {}
static void gtk_link_button_class_init (GtkLinkButtonClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), link_create);
  GTK_BUTTON_CLASS (klass)->clicked = link_clicked;
  g_signal_new ("activate-link", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled,
                nullptr, nullptr, G_TYPE_BOOLEAN, 0);
  gtkqt_prop (klass, g_param_spec_string ("uri", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { g_object_set_data_full (o, "gtkqt-uri", g_value_dup_string (v), g_free); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, (const char *) g_object_get_data (o, "gtkqt-uri")); });
}

extern "C" {

GtkWidget *gtk_button_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_BUTTON, nullptr); }

GtkWidget *gtk_button_new_with_label (const gchar *label)
{
  GtkWidget *w = gtk_button_new ();
  gtk_button_set_label (GTK_BUTTON (w), label);
  return w;
}

GtkWidget *gtk_button_new_with_mnemonic (const gchar *label)
{
  GtkWidget *w = gtk_button_new ();
  gtk_button_set_use_underline (GTK_BUTTON (w), TRUE);
  gtk_button_set_label (GTK_BUTTON (w), label);
  return w;
}

GtkWidget *gtk_button_new_from_stock (const gchar *stock_id)
{
  GtkWidget *w = gtk_button_new ();
  gtk_button_set_use_stock (GTK_BUTTON (w), TRUE);
  gtk_button_set_label (GTK_BUTTON (w), stock_id);
  return w;
}

GtkWidget *gtk_button_new_from_icon_name (const gchar *icon_name, GtkIconSize size)
{
  GtkWidget *w = gtk_button_new ();
  gtk_button_set_icon_name (GTK_BUTTON (w), icon_name);
  if (auto *b = gtkqt_q<QAbstractButton> (w)) {
    int px = gtkqt_icon_size_px (size);
    b->setIconSize (QSize (px, px));
  }
  return w;
}

static void button_update_text (GtkButton *button)
{
  auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (button));
  if (!b) return;
  const char *label = (const char *) g_object_get_data (G_OBJECT (button), "gtkqt-label");
  bool stock = g_object_get_data (G_OBJECT (button), "gtkqt-use-stock");
  bool underline = g_object_get_data (G_OBJECT (button), "gtkqt-use-underline");
  QString s = stock ? gtkqt_stock_label (label) : QString ();
  if (stock && !s.isEmpty ()) {
    b->setText (s);
    if (b->icon ().isNull () && gtkqt_api < 3) b->setIcon (gtkqt_icon (label));
  } else if (underline) {
    b->setText (gtkqt_mnemonic (label));
  } else {
    b->setText (gtkqt_str (label).replace ('&', QStringLiteral ("&&")));
  }
  /* the label child, as GTK has one: made here, or kept in step */
  GtkWidget *child = GTK_BIN (button)->child;
  if (!label || (child && !GTK_IS_LABEL (child))) return;
  QString shown = b->text ();
  shown.remove (QRegularExpression (QStringLiteral ("&(?!&)"))).replace (QStringLiteral ("&&"), QStringLiteral ("&"));
  QByteArray t = shown.toUtf8 ();
  /* with a mnemonic, GTK's label holds it and names the button as its
   * mnemonic widget (programs read it: gtk_widget_list_mnemonic_labels) */
  bool mnemonic = underline || (stock && !s.isEmpty ());
  QByteArray m;
  if (mnemonic) {
    QString g;
    QString q = b->text ();
    for (int i = 0; i < q.size (); i++) {
      if (q[i] == '&' && i + 1 < q.size ()) {
        if (q[i + 1] == '&') { g += '&'; i++; }
        else g += '_';
      } else if (q[i] == '_') g += QStringLiteral ("__");
      else g += q[i];
    }
    m = g.toUtf8 ();
  }
  syncing_button_label = true;
  if (!child) {
    child = mnemonic ? gtk_label_new_with_mnemonic (m.constData ()) : gtk_label_new (t.constData ());
    gtk_container_add (GTK_CONTAINER (button), child);
    gtk_widget_show (child);
  } else if (mnemonic) {
    gtk_label_set_text_with_mnemonic (GTK_LABEL (child), m.constData ());
  } else {
    gtk_label_set_text (GTK_LABEL (child), t.constData ());
  }
  if (mnemonic) gtk_label_set_mnemonic_widget (GTK_LABEL (child), GTK_WIDGET (button));
  syncing_button_label = false;
}

static void button_apply_image (GtkButton *button);
void gtk_button_set_label (GtkButton *button, const gchar *label)
{
  g_object_set_data_full (G_OBJECT (button), "gtkqt-label", g_strdup (label), g_free);
  button_update_text (button);
  button_apply_image (button);
  g_object_notify (G_OBJECT (button), "label");
}

const gchar *gtk_button_get_label (GtkButton *button)
{
  return (const gchar *) g_object_get_data (G_OBJECT (button), "gtkqt-label");
}

void gtk_button_set_use_underline (GtkButton *button, gboolean use_underline)
{
  g_object_set_data (G_OBJECT (button), "gtkqt-use-underline", GINT_TO_POINTER (use_underline));
  button_update_text (button);
}

void gtk_button_set_use_stock (GtkButton *button, gboolean use_stock)
{
  g_object_set_data (G_OBJECT (button), "gtkqt-use-stock", GINT_TO_POINTER (use_stock));
  button_update_text (button);
}

gboolean gtk_button_get_use_stock (GtkButton *button)
{
  return g_object_get_data (G_OBJECT (button), "gtkqt-use-stock") != nullptr;
}

void gtk_button_set_icon_name (GtkButton *button, const gchar *icon_name)
{
  if (auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (button))) {
    QIcon icon = gtkqt_icon (icon_name);
    b->setIcon (icon);
    if (icon.isNull () && b->text ().isEmpty ()) b->setText (gtkqt_str (icon_name));   /* missing theme: show the name */
  }
}

/* GTK 3 shows an image beside a label only with always-show-image (its
 * gtk-button-images setting is off); an image alone always shows */
static void button_apply_image (GtkButton *button)
{
  auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (button));
  auto *image = (GtkWidget *) g_object_get_data (G_OBJECT (button), "gtkqt-image");
  if (!b || !image) return;
  const char *label = (const char *) g_object_get_data (G_OBJECT (button), "gtkqt-label");
  bool show = gtkqt_api != 3 || !label || !*label || g_object_get_data (G_OBJECT (button), "gtkqt-always-show-image");
  auto *l = gtkqt_q<QLabel> (image);
  if (show && l && !l->pixmap (Qt::ReturnByValue).isNull ()) {
    b->setIcon (QIcon (l->pixmap (Qt::ReturnByValue)));
    b->setIconSize (l->pixmap (Qt::ReturnByValue).size ());
  } else if (!show) {
    b->setIcon (QIcon ());
  }
}

void gtk_button_set_image (GtkButton *button, GtkWidget *image)
{
  auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (button));
  if (!b || !image) return;
  g_object_ref_sink (image);
  g_object_set_data_full (G_OBJECT (button), "gtkqt-image", image, g_object_unref);
  g_object_set_data (G_OBJECT (image), "gtkqt-image-button", button);   /* the button holds the image */
  button_apply_image (button);
}

void gtk_button_set_always_show_image (GtkButton *button, gboolean always_show)
{
  g_object_set_data (G_OBJECT (button), "gtkqt-always-show-image", always_show ? GINT_TO_POINTER (1) : nullptr);
  button_apply_image (button);
}
gboolean gtk_button_get_always_show_image (GtkButton *button) { return g_object_get_data (G_OBJECT (button), "gtkqt-always-show-image") != nullptr; }
/* above or below the text: a tool button style; beside it: a push button */
void gtk_button_set_image_position (GtkButton *button, GtkPositionType position)
{
  g_object_set_data (G_OBJECT (button), "gtkqt-image-position", GINT_TO_POINTER (position));
  if (auto *tb = gtkqt_q<QToolButton> (GTK_WIDGET (button)))
    tb->setToolButtonStyle (position == GTK_POS_TOP || position == GTK_POS_BOTTOM ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon);
  else if (auto *pb = gtkqt_q<QAbstractButton> (GTK_WIDGET (button)))
    pb->setLayoutDirection (position == GTK_POS_RIGHT ? Qt::RightToLeft : Qt::LeftToRight);
}
GtkPositionType gtk_button_get_image_position (GtkButton *button)
{
  return (GtkPositionType) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (button), "gtkqt-image-position"));
}

GtkReliefStyle gtk_button_get_relief (GtkButton *button)
{
  return (GtkReliefStyle) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (button), "gtkqt-relief"));
}

void gtk_button_set_relief (GtkButton *button, GtkReliefStyle relief)
{
  g_object_set_data (G_OBJECT (button), "gtkqt-relief", GINT_TO_POINTER (relief));
  if (auto *b = gtkqt_q<QPushButton> (GTK_WIDGET (button))) b->setFlat (relief == GTK_RELIEF_NONE);
  else if (auto *ab = gtkqt_q<QAbstractButton> (GTK_WIDGET (button)); ab && !qobject_cast<QToolButton *> (ab)) ab->update ();
  else if (auto *tb = gtkqt_q<QToolButton> (GTK_WIDGET (button))) tb->setAutoRaise (relief == GTK_RELIEF_NONE);
}

void gtk_button_set_has_frame (GtkButton *button, gboolean has_frame)
{
  if (auto *b = gtkqt_q<QPushButton> (GTK_WIDGET (button))) b->setFlat (!has_frame);
}

void gtk_button_set_child (GtkButton *button, GtkWidget *child)
{
  if (GtkWidget *old = GTK_BIN (button)->child) gtk_container_remove (GTK_CONTAINER (button), old);
  if (child) gtk_container_add (GTK_CONTAINER (button), child);
}

GtkWidget *gtk_button_get_child (GtkButton *button) { return GTK_BIN (button)->child; }

/* as in GTK: only "clicked" (whose default handler toggles a toggle
 * button), no press or release */
void gtk_button_clicked (GtkButton *button)
{
  if (gtk_widget_is_sensitive (GTK_WIDGET (button))) button_clicked_cb (GTK_WIDGET (button));
}

void gtk_button_pressed (GtkButton *button) { g_signal_emit_by_name (button, "pressed"); }
void gtk_button_released (GtkButton *button) { g_signal_emit_by_name (button, "released"); }

/* GTK's action helper: a widget with an action name is sensitive while
 * the action is enabled, and a toggle button shows the action's state
 * (a boolean, or whether the state equals the button's target) */
struct ActionHelper {
  GtkWidget *w = nullptr;
  GActionGroup *g = nullptr;
  QByteArray action;
  gulong ids[3] = { 0, 0, 0 };
  gulong hier = 0;
};

static void helper_disconnect (ActionHelper *h)
{
  if (h->g) {
    for (gulong &id : h->ids) if (id) { g_signal_handler_disconnect (h->g, id); id = 0; }
    g_object_remove_weak_pointer (G_OBJECT (h->g), (gpointer *) &h->g);
    h->g = nullptr;
  }
}

static void helper_free (gpointer p)
{
  auto *h = (ActionHelper *) p;
  helper_disconnect (h);
  delete h;
}

static void helper_sync (ActionHelper *h)
{
  if (!h->g || h->w->priv->destroyed) return;
  const char *a = h->action.constData ();
  if (!g_action_group_has_action (h->g, a)) return;
  gtk_widget_set_sensitive (h->w, g_action_group_get_action_enabled (h->g, a));
  bool menu_item = GTK_IS_MENU_ITEM (h->w);
  if (!GTK_IS_TOGGLE_BUTTON (h->w) && !menu_item) return;
  GVariant *st = g_action_group_get_action_state (h->g, a);
  if (!st) return;
  auto *target = (GVariant *) g_object_get_data (G_OBJECT (h->w), "gtkqt-action-target");
  gboolean active;
  bool is_bool = g_variant_is_of_type (st, G_VARIANT_TYPE_BOOLEAN);
  if (target) active = g_variant_equal (st, target);
  else active = is_bool && g_variant_get_boolean (st);
  g_variant_unref (st);
  if (menu_item) {
    /* a check mark for a boolean state, a radio mark for a state compared
     * with the item's target (GTK's model menu items) */
    if (target || is_bool) gtkqt_menu_item_show_state (h->w, target != nullptr, active);
    return;
  }
  if (gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (h->w)) != active)
    gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (h->w), active);
}

/* find the group again: the widget may have moved into a window since */
static void helper_bind (GtkWidget *w)
{
  auto *h = (ActionHelper *) g_object_get_data (G_OBJECT (w), "gtkqt-action-helper");
  const char *name = (const char *) g_object_get_data (G_OBJECT (w), "gtkqt-action-name");
  if (!name) { if (h) helper_disconnect (h); return; }
  if (!h) {
    h = new ActionHelper;
    h->w = w;
    g_object_set_data_full (G_OBJECT (w), "gtkqt-action-helper", h, helper_free);
    h->hier = g_signal_connect (w, "hierarchy-changed", G_CALLBACK (+[] (GtkWidget *wi, GtkWidget *, gpointer) { helper_bind (wi); }), nullptr);
  }
  QByteArray full = name, prefix, action = full;
  int dot = full.indexOf ('.');
  if (dot > 0) { prefix = full.left (dot); action = full.mid (dot + 1); }
  GActionGroup *g = gtkqt_find_action_group (w, prefix);
  if (g != h->g || action != h->action) {
    helper_disconnect (h);
    h->action = action;
    h->g = g;
    if (g) {
      g_object_add_weak_pointer (G_OBJECT (g), (gpointer *) &h->g);
      auto cb = G_CALLBACK (+[] (GActionGroup *, const gchar *, gpointer, ActionHelper *hh) { helper_sync (hh); });
      h->ids[0] = g_signal_connect_data (g, ("action-state-changed::" + action).constData (), cb, h, nullptr, (GConnectFlags) 0);
      h->ids[1] = g_signal_connect_data (g, ("action-enabled-changed::" + action).constData (), cb, h, nullptr, (GConnectFlags) 0);
      h->ids[2] = g_signal_connect_data (g, ("action-added::" + action).constData (),
                                         G_CALLBACK (+[] (GActionGroup *, const gchar *, ActionHelper *hh) { helper_sync (hh); }), h, nullptr,
                                         (GConnectFlags) 0);
    }
  }
  helper_sync (h);
}

void gtkqt_action_helper_rebind (GtkWidget *w)
{
  if (g_object_get_data (G_OBJECT (w), "gtkqt-action-name")) helper_bind (w);
}

void gtkqt_action_helper_sync (GtkWidget *w)
{
  if (auto *h = (ActionHelper *) g_object_get_data (G_OBJECT (w), "gtkqt-action-helper")) helper_sync (h);
}

void gtk_actionable_set_action_name (GtkActionable *actionable, const gchar *action_name)
{
  g_object_set_data_full (G_OBJECT (actionable), "gtkqt-action-name", g_strdup (action_name), g_free);
  helper_bind (GTK_WIDGET (actionable));
}

const gchar *gtk_actionable_get_action_name (GtkActionable *actionable)
{
  return (const gchar *) g_object_get_data (G_OBJECT (actionable), "gtkqt-action-name");
}

void gtk_actionable_set_action_target_value (GtkActionable *actionable, GVariant *target_value)
{
  if (target_value) g_variant_ref_sink (target_value);
  g_object_set_data_full (G_OBJECT (actionable), "gtkqt-action-target", target_value,
                          (GDestroyNotify) g_variant_unref);
  gtkqt_action_helper_sync (GTK_WIDGET (actionable));
}

void gtk_actionable_set_detailed_action_name (GtkActionable *actionable, const gchar *detailed_action_name)
{
  gchar *name = nullptr;
  GVariant *target = nullptr;
  GError *err = nullptr;
  if (g_action_parse_detailed_name (detailed_action_name, &name, &target, &err)) {
    gtk_actionable_set_action_name (actionable, name);
    gtk_actionable_set_action_target_value (actionable, target);
    if (target) g_variant_unref (target);
  } else {
    g_clear_error (&err);
  }
  g_free (name);
}

GtkWidget *gtk_toggle_button_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_TOGGLE_BUTTON, nullptr); }

GtkWidget *gtk_toggle_button_new_with_label (const gchar *label)
{
  GtkWidget *w = gtk_toggle_button_new ();
  gtk_button_set_label (GTK_BUTTON (w), label);
  return w;
}

GtkWidget *gtk_toggle_button_new_with_mnemonic (const gchar *label)
{
  GtkWidget *w = gtk_toggle_button_new ();
  gtk_button_set_use_underline (GTK_BUTTON (w), TRUE);
  gtk_button_set_label (GTK_BUTTON (w), label);
  return w;
}

void gtk_toggle_button_set_active (GtkToggleButton *toggle_button, gboolean is_active)
{
  if (auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (toggle_button))) b->setChecked (is_active);
}

gboolean gtk_toggle_button_get_active (GtkToggleButton *toggle_button)
{
  auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (toggle_button));
  return b && b->isChecked ();
}

void gtk_toggle_button_toggled (GtkToggleButton *toggle_button) { g_signal_emit_by_name (toggle_button, "toggled"); }
void gtk_toggle_button_set_mode (GtkToggleButton *toggle_button, gboolean draw_indicator)
{
  GtkWidget *w = GTK_WIDGET (toggle_button);
  auto *b = gtkqt_q<QAbstractButton> (w);
  if (!b || !(qobject_cast<QCheckBox *> (b) || qobject_cast<QRadioButton *> (b))) return;
  if (b->property ("_gtkqt_no_indicator").toBool () == !draw_indicator) return;
  b->setProperty ("_gtkqt_no_indicator", !draw_indicator);
  b->setAttribute (Qt::WA_Hover, !draw_indicator);
  toggle_child_margins (w);
  b->updateGeometry ();
  b->update ();
  g_object_notify (G_OBJECT (w), "draw-indicator");
}

gboolean gtk_toggle_button_get_mode (GtkToggleButton *toggle_button)
{
  auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (toggle_button));
  if (!b || !(qobject_cast<QCheckBox *> (b) || qobject_cast<QRadioButton *> (b))) return FALSE;
  return !b->property ("_gtkqt_no_indicator").toBool ();
}

void gtk_toggle_button_set_inconsistent (GtkToggleButton *toggle_button, gboolean setting)
{
  if (auto *c = gtkqt_q<QCheckBox> (GTK_WIDGET (toggle_button))) {
    c->setTristate (setting);
    if (setting) c->setCheckState (Qt::PartiallyChecked);
  }
}

void gtk_toggle_button_set_group (GtkToggleButton *toggle_button, GtkToggleButton *group)
{
  radio_join (GTK_WIDGET (toggle_button), group ? radio_group_of (GTK_WIDGET (group)) : nullptr);
  if (group && !radio_group_of (GTK_WIDGET (group))) {
    radio_join (GTK_WIDGET (group), nullptr);
    radio_join (GTK_WIDGET (toggle_button), radio_group_of (GTK_WIDGET (group)));
  }
}

GtkWidget *gtk_check_button_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_CHECK_BUTTON, nullptr); }

GtkWidget *gtk_check_button_new_with_label (const gchar *label)
{
  GtkWidget *w = gtk_check_button_new ();
  gtk_button_set_label (GTK_BUTTON (w), label);
  return w;
}

GtkWidget *gtk_check_button_new_with_mnemonic (const gchar *label)
{
  GtkWidget *w = gtk_check_button_new ();
  gtk_button_set_use_underline (GTK_BUTTON (w), TRUE);
  gtk_button_set_label (GTK_BUTTON (w), label);
  return w;
}

void gtk_check_button_set_active (GtkCheckButton *self, gboolean setting) { gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (self), setting); }
gboolean gtk_check_button_get_active (GtkCheckButton *self) { return gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (self)); }
void gtk_check_button_set_label (GtkCheckButton *self, const char *label) { gtk_button_set_label (GTK_BUTTON (self), label); }
void gtk_check_button_set_group (GtkCheckButton *self, GtkCheckButton *group) { gtk_toggle_button_set_group (GTK_TOGGLE_BUTTON (self), GTK_TOGGLE_BUTTON (group)); }
void gtk_check_button_set_inconsistent (GtkCheckButton *self, gboolean inconsistent) { gtk_toggle_button_set_inconsistent (GTK_TOGGLE_BUTTON (self), inconsistent); }

GtkWidget *gtk_radio_button_new (GSList *group)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_RADIO_BUTTON, nullptr);
  radio_join (w, group ? radio_group_of ((GtkWidget *) group->data) : nullptr);
  return w;
}

GtkWidget *gtk_radio_button_new_with_label (GSList *group, const gchar *label)
{
  GtkWidget *w = gtk_radio_button_new (group);
  gtk_button_set_label (GTK_BUTTON (w), label);
  return w;
}

GtkWidget *gtk_radio_button_new_with_mnemonic (GSList *group, const gchar *label)
{
  GtkWidget *w = gtk_radio_button_new (group);
  gtk_button_set_use_underline (GTK_BUTTON (w), TRUE);
  gtk_button_set_label (GTK_BUTTON (w), label);
  return w;
}

GtkWidget *gtk_radio_button_new_from_widget (GtkRadioButton *member)
{
  return gtk_radio_button_new (member ? gtk_radio_button_get_group (member) : nullptr);
}

GtkWidget *gtk_radio_button_new_with_label_from_widget (GtkRadioButton *member, const gchar *label)
{
  return gtk_radio_button_new_with_label (member ? gtk_radio_button_get_group (member) : nullptr, label);
}

GtkWidget *gtk_radio_button_new_with_mnemonic_from_widget (GtkRadioButton *member, const gchar *label)
{
  return gtk_radio_button_new_with_mnemonic (member ? gtk_radio_button_get_group (member) : nullptr, label);
}

GSList *gtk_radio_button_get_group (GtkRadioButton *radio_button)
{
  RadioGroup *g = radio_group_of (GTK_WIDGET (radio_button));
  return g ? g->members : nullptr;
}

void gtk_radio_button_set_group (GtkRadioButton *radio_button, GSList *group)
{
  radio_join (GTK_WIDGET (radio_button), group ? radio_group_of ((GtkWidget *) group->data) : nullptr);
}

void gtk_radio_button_join_group (GtkRadioButton *radio_button, GtkRadioButton *group_source)
{
  radio_join (GTK_WIDGET (radio_button), group_source ? radio_group_of (GTK_WIDGET (group_source)) : nullptr);
}

GtkLinkButtonUriFunc gtk_link_button_set_uri_hook (GtkLinkButtonUriFunc func, gpointer data, GDestroyNotify destroy)
{
  GtkLinkButtonUriFunc old = link_uri_hook;
  if (link_uri_hook_destroy) link_uri_hook_destroy (link_uri_hook_data);
  link_uri_hook = func;
  link_uri_hook_data = data;
  link_uri_hook_destroy = destroy;
  return old;
}

void gtk_link_button_set_uri (GtkLinkButton *link_button, const gchar *uri)
{
  g_object_set (link_button, "uri", uri, nullptr);
  gtk_link_button_set_visited (link_button, FALSE);
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (link_button))) qw->setToolTip (gtkqt_str (uri));
}
const gchar *gtk_link_button_get_uri (GtkLinkButton *link_button)
{
  return (const gchar *) g_object_get_data (G_OBJECT (link_button), "gtkqt-uri");
}
/* a visited link takes the style's visited-link colour */
void gtk_link_button_set_visited (GtkLinkButton *link_button, gboolean visited)
{
  g_object_set_data (G_OBJECT (link_button), "gtkqt-visited", GINT_TO_POINTER (visited));
  if (auto *b = gtkqt_q<QPushButton> (GTK_WIDGET (link_button))) {
    QPalette pal = b->palette ();
    pal.setColor (QPalette::ButtonText, pal.color (visited ? QPalette::LinkVisited : QPalette::Link));
    b->setPalette (pal);
  }
}
gboolean gtk_link_button_get_visited (GtkLinkButton *link_button)
{
  return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (link_button), "gtkqt-visited"));
}

GtkWidget *gtk_link_button_new (const gchar *uri) { return gtk_link_button_new_with_label (uri, uri); }

GtkWidget *gtk_link_button_new_with_label (const gchar *uri, const gchar *label)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_LINK_BUTTON, "uri", uri, nullptr);
  gtk_button_set_label (GTK_BUTTON (w), label ? label : uri);
  if (QWidget *qw = gtkqt_qw (w)) qw->setToolTip (gtkqt_str (uri));
  return w;
}

} /* extern "C" */

/* ======================================================================
 * GtkSwitch
 * ====================================================================== */
class GtkQtSwitch : public QAbstractButton {
public:
  GtkQtSwitch () { setCheckable (true); setCursor (Qt::PointingHandCursor); setSizePolicy (QSizePolicy::Fixed, QSizePolicy::Fixed); }
  QSize sizeHint () const override { int h = fontMetrics ().height () + 8; return QSize (h * 2, h); }
protected:
  void paintEvent (QPaintEvent *) override
  {
    QPainter p (this);
    p.setRenderHint (QPainter::Antialiasing);
    QRectF r = QRectF (rect ()).adjusted (1, 1, -1, -1);
    QColor on = palette ().color (QPalette::Highlight), off = palette ().color (QPalette::Mid);
    p.setPen (Qt::NoPen);
    p.setBrush (isChecked () ? on : off);
    if (!isEnabled ()) p.setOpacity (0.5);
    p.drawRoundedRect (r, r.height () / 2, r.height () / 2);
    qreal d = r.height () - 4;
    QRectF knob (isChecked () ? r.right () - d - 2 : r.left () + 2, r.top () + 2, d, d);
    p.setBrush (Qt::white);
    p.drawEllipse (knob);
  }
};

static QObject *switch_create (GtkWidget *w)
{
  auto *s = new GtkQtSwitch;
  gtkqt_connect (w, s, &QAbstractButton::toggled, [] (GtkWidget *sw, bool on) {
    gboolean handled = FALSE;
    g_signal_emit_by_name (sw, "state-set", (gboolean) on, &handled);
    g_object_notify (G_OBJECT (sw), "active");
    g_object_notify (G_OBJECT (sw), "state");
    if (const char *action = (const char *) g_object_get_data (G_OBJECT (sw), "gtkqt-action-name"))
      gtkqt_activate_action (sw, action, (GVariant *) g_object_get_data (G_OBJECT (sw), "gtkqt-action-target"));
  });
  return s;
}

G_DEFINE_TYPE (GtkSwitch, gtk_switch, GTK_TYPE_WIDGET)
static void gtk_switch_init (GtkSwitch *) {}
static void gtk_switch_class_init (GtkSwitchClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), switch_create);
  g_signal_new ("state-set", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled, nullptr,
                nullptr, G_TYPE_BOOLEAN, 1, G_TYPE_BOOLEAN);
  g_signal_new ("activate", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_boolean ("active", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_switch_set_active (GTK_SWITCH (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_switch_get_active (GTK_SWITCH (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("state", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_switch_set_state (GTK_SWITCH (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_switch_get_state (GTK_SWITCH (o))); });
  gtkqt_prop (klass, g_param_spec_string ("action-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_actionable_set_action_name ((GtkActionable *) o, g_value_get_string (v)); }, nullptr);
}

extern "C" {
GtkWidget *gtk_switch_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_SWITCH, nullptr); }
void gtk_switch_set_active (GtkSwitch *self, gboolean is_active) { if (auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (self))) b->setChecked (is_active); }
gboolean gtk_switch_get_active (GtkSwitch *self) { auto *b = gtkqt_q<QAbstractButton> (GTK_WIDGET (self)); return b && b->isChecked (); }
void gtk_switch_set_state (GtkSwitch *self, gboolean state) { gtk_switch_set_active (self, state); }
gboolean gtk_switch_get_state (GtkSwitch *self) { return gtk_switch_get_active (self); }
}

/* ======================================================================
 * GtkEntry / GtkEditable
 * ====================================================================== */
static QLineEdit *editable_line (GtkEditable *e)
{
  QObject *o = gtkqt_obj ((GtkWidget *) e);
  if (auto *l = qobject_cast<QLineEdit *> (o)) return l;
  if (auto *sb = qobject_cast<QAbstractSpinBox *> (o)) return sb->findChild<QLineEdit *> ();
  if (auto *cb = qobject_cast<QComboBox *> (o)) return cb->lineEdit ();
  return nullptr;
}

static QObject *s_adopt = nullptr;   /* lets a GtkEntry wrap an existing QLineEdit */

/* GTK 1's public GtkEntry fields: the text as wide characters and UTF-8 */
static void entry_sync_fields (GtkEntry *entry, const QString &t)
{
  QVector<uint> u = t.toUcs4 ();
  g_free (entry->text);
  entry->text = g_new0 (guint32, u.size () + 1);
  for (int i = 0; i < u.size (); i++) entry->text[i] = u[i];
  entry->text_length = entry->text_size = u.size ();
  g_free (entry->text_mb);
  entry->text_mb = g_strdup (t.toUtf8 ().constData ());
  entry->use_wchar = 1;
}

/* A QLineEdit whose typing, deleting, cutting and pasting go through the
 * GtkEditable signals "insert-text" and "delete-text", so handlers can
 * filter or veto the change as in GTK. */
class GtkQtLineEdit : public QLineEdit {
public:
  GtkWidget *gw;
  explicit GtkQtLineEdit (GtkWidget *w) : gw (w) {}
  bool alive () const { return gw && gw->priv && !gw->priv->destroyed; }
  /* UTF-16 positions in; GTK's API takes characters */
  void delete_range (int start, int end)
  {
    if (start == end) return;
    QString t = text ();
    gtk_editable_delete_text (GTK_EDITABLE (gw), gtkqt_qs_u2c (t, qMin (start, end)), gtkqt_qs_u2c (t, qMax (start, end)));
  }
  void replace_selection (const QString &text)
  {
    if (isReadOnly ()) return;
    g_object_ref (gw);
    if (hasSelectedText ()) delete_range (selectionStart (), selectionStart () + selectedText ().size ());
    if (alive () && !text.isEmpty ()) {
      QByteArray u = text.toUtf8 ();
      gint pos = gtkqt_qs_u2c (this->text (), cursorPosition ());
      gtk_editable_insert_text (GTK_EDITABLE (gw), u.constData (), u.size (), &pos);
      if (alive ()) setCursorPosition (gtkqt_qs_c2u (this->text (), pos));
    }
    g_object_unref (gw);
  }
  void paste_text ()
  {
    QString t = QGuiApplication::clipboard ()->text ();
    /* GTK: a pasted text's lines become one, or only the first is kept */
    if (gw && g_object_get_data (G_OBJECT (gw), "gtkqt-truncate-multiline")) t = t.section ('\n', 0, 0);
    t.replace ('\n', ' ').remove ('\r');
    replace_selection (t);
  }
  void cut_text ()
  {
    if (!hasSelectedText () || echoMode () != QLineEdit::Normal) return;
    QGuiApplication::clipboard ()->setText (selectedText ());
    replace_selection (QString ());
  }
  /* gtk_entry_set_width_chars: the entry asks for so many characters
   * (Qt's hint is 17 'x' wide; its margins and icons are kept) */
  /* GTK 3/4: the program's CSS padding goes around the text, min-width
   * and min-height size the content box (the frame is Qt's unless the CSS
   * gives a border) */
  mutable GtkQtCssBoxCache box_cache;
  const GtkQtCssBox *css_box () const
  {
    if (gtkqt_api < 3 || !alive ()) return nullptr;
    const GtkQtCssBox &b = box_cache.get (gw, {});
    if (!b.set) return nullptr;
    QMargins m (b.padding[3], b.padding[0], b.padding[1], b.padding[2]);
    if (textMargins () != m) const_cast<GtkQtLineEdit *> (this)->setTextMargins (m);
    return &b;
  }
  QSize css_size (QSize h) const
  {
    const GtkQtCssBox *b = css_box ();
    if (!b) return h;
    int frame = style ()->pixelMetric (QStyle::PM_DefaultFrameWidth, nullptr, this);
    bool has_border = b->border[0] + b->border[1] + b->border[2] + b->border[3] > 0;
    int bh = has_border ? b->border[1] + b->border[3] : 2 * frame, bv = has_border ? b->border[0] + b->border[2] : 2 * frame;
    if (b->min_width > 0) h.setWidth (qMax (h.width (), b->min_width + b->padding[1] + b->padding[3] + bh));
    if (b->min_height > 0) h.setHeight (qMax (h.height (), b->min_height + b->padding[0] + b->padding[2] + bv));
    return h;
  }
  QSize sizeHint () const override
  {
    css_box ();
    QSize h = css_size (QLineEdit::sizeHint ());
    QVariant wc = property ("_gtkqt_width_chars");
    if (wc.isValid () && wc.toInt () > 0) {
      QFontMetrics fm (font ());
      int cw = qMax (fm.averageCharWidth (), fm.horizontalAdvance (QLatin1Char ('0')));
      h.setWidth (h.width () - 17 * fm.horizontalAdvance (QLatin1Char ('x')) + wc.toInt () * cw);
    }
    return h;
  }
  QSize minimumSizeHint () const override
  {
    css_box ();
    QSize m = QLineEdit::minimumSizeHint ();
    if (const GtkQtCssBox *b = css_box (); b && b->min_height > 0) m.setHeight (css_size (m).height ());
    QVariant wc = property ("_gtkqt_width_chars");
    if (wc.isValid () && wc.toInt () > 0) m.setWidth (qMax (m.width (), sizeHint ().width ()));
    return m;
  }
protected:
  void keyPressEvent (QKeyEvent *e) override
  {
    if (!alive ()) { QLineEdit::keyPressEvent (e); return; }
    Qt::KeyboardModifiers m = e->modifiers () & ~Qt::KeypadModifier;
    /* the clipboard keys emit GtkEntry's action signals, as in GTK */
    if (e->matches (QKeySequence::Copy)) { g_signal_emit_by_name (gw, "copy-clipboard"); return; }
    if (isReadOnly ()) { QLineEdit::keyPressEvent (e); return; }
    if (e->matches (QKeySequence::Paste)) { g_signal_emit_by_name (gw, "paste-clipboard"); return; }
    if (e->matches (QKeySequence::Cut)) { g_signal_emit_by_name (gw, "cut-clipboard"); return; }
    if ((e->key () == Qt::Key_Backspace || e->key () == Qt::Key_Delete) && !(m & ~Qt::ControlModifier)) {
      if (hasSelectedText ()) { replace_selection (QString ()); return; }
      int pos = cursorPosition (), other = pos;
      QString t = text ();
      bool fwd = e->key () == Qt::Key_Delete;
      if (m & Qt::ControlModifier) {
        int saved = pos;
        if (fwd) cursorWordForward (false); else cursorWordBackward (false);
        other = cursorPosition ();
        setCursorPosition (saved);
      } else {
        /* a character: both halves of a surrogate pair */
        int c = gtkqt_qs_u2c (t, pos);
        other = gtkqt_qs_c2u (t, fwd ? c + 1 : qMax (c - 1, 0));
      }
      delete_range (pos, other);
      return;
    }
    QString t = e->text ();
    if (!t.isEmpty () && t.at (0).isPrint () && !(m & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
      replace_selection (t);
      return;
    }
    QLineEdit::keyPressEvent (e);
  }
  void inputMethodEvent (QInputMethodEvent *e) override
  {
    if (alive () && !e->commitString ().isEmpty () && e->preeditString ().isEmpty () && e->replacementLength () == 0) {
      replace_selection (e->commitString ());
      e->accept ();
      return;
    }
    QLineEdit::inputMethodEvent (e);
  }
};

static QObject *entry_create (GtkWidget *w)
{
  QLineEdit *e;
  if (s_adopt) { e = qobject_cast<QLineEdit *> (s_adopt); s_adopt = nullptr; g_object_set_data (G_OBJECT (w), "gtkqt-borrowed", GINT_TO_POINTER (1)); }
  else e = new GtkQtLineEdit (w);
  gtkqt_connect (w, e, &QLineEdit::textChanged, [] (GtkWidget *ew, const QString &t) {
    if (GTK_IS_ENTRY (ew)) entry_sync_fields (GTK_ENTRY (ew), t);
    g_signal_emit_by_name (ew, "changed");
    g_object_notify (G_OBJECT (ew), "text");
    if (GTK_IS_ENTRY (ew)) g_object_notify (G_OBJECT (ew), "text-length");
  });
  gtkqt_connect (w, e, &QLineEdit::returnPressed, [] (GtkWidget *ew) { g_signal_emit_by_name (ew, "activate"); });
  auto cursor = [] (GtkWidget *ew) {
    auto *l = qobject_cast<QLineEdit *> (ew->priv->obj.data ());
    if (!l || !GTK_IS_ENTRY (ew)) return;
    GtkEditable *ed = GTK_EDITABLE (ew);
    ed->current_pos = l->cursorPosition ();
    ed->has_selection = l->hasSelectedText ();
    ed->selection_start_pos = l->hasSelectedText () ? l->selectionStart () : ed->current_pos;
    ed->selection_end_pos = l->hasSelectedText () ? l->selectionEnd () : ed->current_pos;
  };
  gtkqt_connect (w, e, &QLineEdit::cursorPositionChanged, [cursor] (GtkWidget *ew, int, int) { cursor (ew); });
  gtkqt_connect (w, e, &QLineEdit::selectionChanged, cursor);
  return e;
}


/* GtkEditable: the interface entries and spin buttons implement (the
 * functions reach their QLineEdit) */
typedef struct { GTypeInterface base_iface; } GtkQtEditableInterface;
extern "C" GType gtk_editable_get_type (void)
{
  static GType t = 0;
  if (!t) {
    t = g_type_register_static_simple (G_TYPE_INTERFACE, "GtkEditable", sizeof (GtkQtEditableInterface),
                                       nullptr, 0, nullptr, (GTypeFlags) 0);
    g_type_interface_add_prerequisite (t, GTK_TYPE_WIDGET);
  }
  return t;
}
static void entry_editable_init (gpointer, gpointer) {}
G_DEFINE_TYPE_WITH_CODE (GtkEntry, gtk_entry, GTK_TYPE_WIDGET,
                         G_IMPLEMENT_INTERFACE (gtk_editable_get_type (), entry_editable_init))

static void entry_dispose (GObject *o)
{
  if (GTK_IS_ENTRY (o)) {
    g_free (GTK_ENTRY (o)->text); GTK_ENTRY (o)->text = nullptr;
    g_free (GTK_ENTRY (o)->text_mb); GTK_ENTRY (o)->text_mb = nullptr;
  }
  /* A borrowed QLineEdit (combo box entry) belongs to its QComboBox. */
  GtkWidget *w = GTK_WIDGET (o);
  if (g_object_get_data (o, "gtkqt-borrowed") && w->priv->obj) {
    w->priv->obj->removeEventFilter (w->priv->bridge);
    w->priv->obj->setProperty ("_gtkqt_widget", QVariant ());
    if (w->priv->bridge) { w->priv->bridge->widget = nullptr; delete w->priv->bridge; w->priv->bridge = nullptr; }
    w->priv->obj = nullptr;
    w->priv->destroyed = true;
  }
  G_OBJECT_CLASS (gtk_entry_parent_class)->dispose (o);
}
static void gtk_entry_init (GtkEntry *e)
{
  e->editable.editable = 1;
  e->editable.visible = 1;
  e->visible = 1;
  e->text = g_new0 (guint32, 1);
  e->text_mb = g_strdup ("");
  e->use_wchar = 1;
}

static void entry_real_insert_text (GtkEditable *editable, const gchar *new_text, gint len, gint *position)
{
  QLineEdit *l = editable_line (editable);
  if (!l) return;
  QString ins = len < 0 ? gtkqt_str (new_text) : QString::fromUtf8 (new_text, len);
  QString t = l->text ();
  /* the position is GTK's, in characters */
  int cpos = position ? *position : gtkqt_qs_u2c (t, l->cursorPosition ());
  int nchars = gtkqt_qs_chars (t);
  if (cpos < 0 || cpos > nchars) cpos = nchars;
  int pos = gtkqt_qs_c2u (t, cpos);
  if (l->maxLength () > 0 && t.size () + ins.size () > l->maxLength ()) ins.truncate (qMax (0, l->maxLength () - (int) t.size ()));
  t.insert (pos, ins);
  l->setText (t);
  l->setCursorPosition (pos + ins.size ());
  if (position) *position = cpos + gtkqt_qs_chars (ins);
}

static void entry_real_delete_text (GtkEditable *editable, gint start_pos, gint end_pos)
{
  QLineEdit *l = editable_line (editable);
  if (!l) return;
  QString t = l->text ();
  int n = gtkqt_qs_chars (t);
  if (end_pos < 0 || end_pos > n) end_pos = n;
  if (start_pos < 0) start_pos = 0;
  if (start_pos >= end_pos) return;
  int us = gtkqt_qs_c2u (t, start_pos), ue = gtkqt_qs_c2u (t, end_pos);
  t.remove (us, ue - us);
  l->setText (t);
  l->setCursorPosition (us);
}

/* GtkEntry's keyboard action signals (key bindings and key themes emit them) */
static bool word_char (QChar c) { return c.isLetterOrNumber () || c == '_'; }

static void entry_move_cursor (GtkEntry *entry, GtkMovementStep step, gint count, gboolean extend)
{
  QLineEdit *l = editable_line (GTK_EDITABLE (entry));
  if (!l || !count) return;
  int n = qAbs (count);
  bool fwd = count > 0;
  switch (step) {
  case GTK_MOVEMENT_LOGICAL_POSITIONS:
  case GTK_MOVEMENT_VISUAL_POSITIONS:
    if (!extend && l->hasSelectedText ()) {     /* collapse to the edge in that direction */
      int a = l->selectionStart (), b = a + l->selectedText ().size ();
      l->setCursorPosition (fwd ? b : a);
      if (--n == 0) return;
    }
    if (step == GTK_MOVEMENT_VISUAL_POSITIONS && l->isRightToLeft ()) fwd = !fwd;
    if (fwd) l->cursorForward (extend, n); else l->cursorBackward (extend, n);
    break;
  case GTK_MOVEMENT_WORDS:
    for (int i = 0; i < n; i++) {
      QString t = l->text ();
      int p = l->cursorPosition ();
      if (fwd) { while (p < t.size () && !word_char (t[p])) p++; while (p < t.size () && word_char (t[p])) p++; }
      else { while (p > 0 && !word_char (t[p - 1])) p--; while (p > 0 && word_char (t[p - 1])) p--; }
      l->cursorForward (extend, p - l->cursorPosition ());
    }
    break;
  case GTK_MOVEMENT_DISPLAY_LINE_ENDS:
  case GTK_MOVEMENT_PARAGRAPH_ENDS:
  case GTK_MOVEMENT_BUFFER_ENDS:
  case GTK_MOVEMENT_PARAGRAPHS:
  case GTK_MOVEMENT_PAGES:
    if (fwd) l->end (extend); else l->home (extend);
    break;
  default:
    break;
  }
}

static void entry_delete_from_cursor (GtkEntry *entry, GtkDeleteType type, gint count)
{
  GtkEditable *ed = GTK_EDITABLE (entry);
  QLineEdit *l = editable_line (ed);
  if (!l || l->isReadOnly ()) return;
  if (type == GTK_DELETE_CHARS && l->hasSelectedText ()) {
    int a = l->selectionStart ();
    gtk_editable_delete_text (ed, a, a + l->selectedText ().size ());
    return;
  }
  QString t = l->text ();
  int pos = l->cursorPosition (), start = pos, end = pos;
  switch (type) {
  case GTK_DELETE_CHARS:
    end = qBound (0, pos + count, (int) t.size ());
    break;
  case GTK_DELETE_WORD_ENDS:
  case GTK_DELETE_WORDS:
    if (type == GTK_DELETE_WORDS) {               /* from the start of the word under the cursor */
      while (start > 0 && word_char (t[start - 1])) start--;
      end = start;
    }
    for (int i = 0; i < qAbs (count); i++) {
      if (count > 0) { while (end < t.size () && !word_char (t[end])) end++; while (end < t.size () && word_char (t[end])) end++; }
      else { while (start > 0 && !word_char (t[start - 1])) start--; while (start > 0 && word_char (t[start - 1])) start--; }
    }
    break;
  case GTK_DELETE_DISPLAY_LINE_ENDS:
  case GTK_DELETE_PARAGRAPH_ENDS:
    if (count < 0) start = 0; else end = t.size ();
    break;
  case GTK_DELETE_DISPLAY_LINES:
  case GTK_DELETE_PARAGRAPHS:
    start = 0;
    end = t.size ();
    break;
  case GTK_DELETE_WHITESPACE:
    while (start > 0 && t[start - 1].isSpace ()) start--;
    while (end < t.size () && t[end].isSpace ()) end++;
    break;
  }
  if (start > end) qSwap (start, end);
  if (start != end) gtk_editable_delete_text (ed, start, end);
}

static void entry_insert_at_cursor (GtkEntry *entry, const gchar *str)
{
  QLineEdit *l = editable_line (GTK_EDITABLE (entry));
  if (!l || l->isReadOnly () || !str) return;
  gint pos = l->cursorPosition ();
  gtk_editable_insert_text (GTK_EDITABLE (entry), str, -1, &pos);
  l->setCursorPosition (pos);
}

static void gtk_entry_class_init (GtkEntryClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = entry_dispose;
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), entry_create);
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("changed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("activate", t, (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION), 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("icon-press", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 2, G_TYPE_INT, G_TYPE_POINTER);
  g_signal_new ("icon-release", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 2, G_TYPE_INT, G_TYPE_POINTER);
  /* GtkEditable: the default handlers make the change */
  g_signal_new_class_handler ("insert-text", t, G_SIGNAL_RUN_LAST, G_CALLBACK (entry_real_insert_text), nullptr, nullptr, nullptr,
                              G_TYPE_NONE, 3, G_TYPE_STRING, G_TYPE_INT, G_TYPE_POINTER);
  g_signal_new_class_handler ("delete-text", t, G_SIGNAL_RUN_LAST, G_CALLBACK (entry_real_delete_text), nullptr, nullptr, nullptr,
                              G_TYPE_NONE, 2, G_TYPE_INT, G_TYPE_INT);
  GSignalFlags action = (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION);
  g_signal_new_class_handler ("move-cursor", t, action, G_CALLBACK (entry_move_cursor), nullptr, nullptr, nullptr,
                              G_TYPE_NONE, 3, GTK_TYPE_MOVEMENT_STEP, G_TYPE_INT, G_TYPE_BOOLEAN);
  g_signal_new_class_handler ("delete-from-cursor", t, action, G_CALLBACK (entry_delete_from_cursor), nullptr, nullptr, nullptr,
                              G_TYPE_NONE, 2, GTK_TYPE_DELETE_TYPE, G_TYPE_INT);
  g_signal_new_class_handler ("insert-at-cursor", t, action, G_CALLBACK (entry_insert_at_cursor), nullptr, nullptr, nullptr,
                              G_TYPE_NONE, 1, G_TYPE_STRING);
  g_signal_new_class_handler ("backspace", t, action, G_CALLBACK (+[] (GtkEntry *e) {
    g_signal_emit_by_name (e, "delete-from-cursor", GTK_DELETE_CHARS, -1);
  }), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new_class_handler ("cut-clipboard", t, action, G_CALLBACK (+[] (GtkEntry *e) { gtk_editable_cut_clipboard (GTK_EDITABLE (e)); }),
                              nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new_class_handler ("copy-clipboard", t, action, G_CALLBACK (+[] (GtkEntry *e) { gtk_editable_copy_clipboard (GTK_EDITABLE (e)); }),
                              nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new_class_handler ("paste-clipboard", t, action, G_CALLBACK (+[] (GtkEntry *e) { gtk_editable_paste_clipboard (GTK_EDITABLE (e)); }),
                              nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new_class_handler ("toggle-overwrite", t, action, G_CALLBACK (+[] (GtkEntry *) {}), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_string ("text", nullptr, nullptr, "", RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_text (GTK_ENTRY (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_entry_get_text (GTK_ENTRY (o))); });
  gtkqt_prop (klass, g_param_spec_string ("placeholder-text", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_placeholder_text (GTK_ENTRY (o), g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("editable", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_editable (GTK_ENTRY (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_uint ("invisible-char", nullptr, nullptr, 0, G_MAXUINT, 0x25cf, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_invisible_char (GTK_ENTRY (o), g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, gtk_entry_get_invisible_char (GTK_ENTRY (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("invisible-char-set", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { if (!g_value_get_boolean (v)) gtk_entry_unset_invisible_char (GTK_ENTRY (o)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, g_object_get_data (o, "gtkqt-invisible-char") != nullptr); });
  gtkqt_prop (klass, g_param_spec_uint ("text-length", nullptr, nullptr, 0, G_MAXUINT16, 0, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) { g_value_set_uint (v, gtk_entry_get_text_length (GTK_ENTRY (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("visibility", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_visibility (GTK_ENTRY (o), g_value_get_boolean (v)); }, nullptr);
  /* GTK 3's (deprecated) room between the frame and the text */
  gtkqt_prop (klass, g_param_spec_boxed ("inner-border", nullptr, nullptr, gtk_border_get_type (), RW),
              [] (GObject *o, const GValue *v) {
                auto *b = (const GtkBorder *) g_value_get_boxed (v);
                if (QLineEdit *l = editable_line (GTK_EDITABLE (o)))
                  l->setTextMargins (b ? QMargins (b->left, b->top, b->right, b->bottom) : QMargins ());
              },
              [] (GObject *o, GValue *v) {
                QLineEdit *l = editable_line (GTK_EDITABLE (o));
                QMargins m = l ? l->textMargins () : QMargins ();
                GtkBorder b = { (gint16) m.left (), (gint16) m.right (), (gint16) m.top (), (gint16) m.bottom () };
                g_value_set_boxed (v, &b);
              });
  gtkqt_prop (klass, g_param_spec_boolean ("truncate-multiline", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { g_object_set_data (o, "gtkqt-truncate-multiline", GINT_TO_POINTER (g_value_get_boolean (v))); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, g_object_get_data (o, "gtkqt-truncate-multiline") != nullptr); });
  gtkqt_prop (klass, g_param_spec_int ("max-length", nullptr, nullptr, 0, 65535, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_max_length (GTK_ENTRY (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("width-chars", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_width_chars (GTK_ENTRY (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_float ("xalign", nullptr, nullptr, 0, 1, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_alignment (GTK_ENTRY (o), g_value_get_float (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("has-frame", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_has_frame (GTK_ENTRY (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("activates-default", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_activates_default (GTK_ENTRY (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("input-purpose", nullptr, nullptr, gtk_input_purpose_get_type (), 0, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_input_purpose (GTK_ENTRY (o), (GtkInputPurpose) g_value_get_enum (v)); }, nullptr);
  for (const char *name : { "primary-icon-activatable", "secondary-icon-activatable", "primary-icon-sensitive", "secondary-icon-sensitive" })
    gtkqt_prop (klass, g_param_spec_boolean (name, nullptr, nullptr, TRUE, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("primary-icon-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_icon_from_icon_name (GTK_ENTRY (o), GTK_ENTRY_ICON_PRIMARY, g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("secondary-icon-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_entry_set_icon_from_icon_name (GTK_ENTRY (o), GTK_ENTRY_ICON_SECONDARY, g_value_get_string (v)); }, nullptr);
}

QLineEdit *gtkqt_entry_adopt_begin (QLineEdit *line) { s_adopt = line; return line; }

extern "C" {

GtkWidget *gtk_entry_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_ENTRY, nullptr); }

GtkWidget *gtk_entry_new_with_max_length (gint max)
{
  GtkWidget *w = gtk_entry_new ();
  gtk_entry_set_max_length (GTK_ENTRY (w), max);
  return w;
}

void gtk_entry_set_text (GtkEntry *entry, const gchar *text) { gtk_editable_set_text (GTK_EDITABLE (entry), text); }
const gchar *gtk_entry_get_text (GtkEntry *entry) { return gtk_editable_get_text (GTK_EDITABLE (entry)); }

guint16 gtk_entry_get_text_length (GtkEntry *entry)
{
  QLineEdit *l = editable_line (GTK_EDITABLE (entry));
  return l ? gtkqt_qs_chars (l->text ()) : 0;
}

void gtk_entry_append_text (GtkEntry *entry, const gchar *text)
{
  if (QLineEdit *l = editable_line (GTK_EDITABLE (entry))) l->setText (l->text () + gtkqt_str (text));
}

void gtk_entry_prepend_text (GtkEntry *entry, const gchar *text)
{
  if (QLineEdit *l = editable_line (GTK_EDITABLE (entry))) l->setText (gtkqt_str (text) + l->text ());
}

void gtk_entry_set_editable (GtkEntry *entry, gboolean editable) { gtk_editable_set_editable (GTK_EDITABLE (entry), editable); }

void gtk_entry_set_visibility (GtkEntry *entry, gboolean visible)
{
  entry->editable.visible = visible;
  entry->visible = visible;
  if (QLineEdit *l = editable_line (GTK_EDITABLE (entry))) l->setEchoMode (visible ? QLineEdit::Normal : QLineEdit::Password);
}

gboolean gtk_entry_get_visibility (GtkEntry *entry)
{
  QLineEdit *l = editable_line (GTK_EDITABLE (entry));
  return !l || l->echoMode () == QLineEdit::Normal;
}

/* kept for the program; Qt's style draws its own password character */
void gtk_entry_set_invisible_char (GtkEntry *entry, gunichar ch)
{
  g_object_set_data (G_OBJECT (entry), "gtkqt-invisible-char", GUINT_TO_POINTER (ch));
}
gunichar gtk_entry_get_invisible_char (GtkEntry *entry)
{
  gunichar ch = GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (entry), "gtkqt-invisible-char"));
  return ch ? ch : 0x25cf;
}
void gtk_entry_unset_invisible_char (GtkEntry *entry) { g_object_set_data (G_OBJECT (entry), "gtkqt-invisible-char", nullptr); }

void gtk_entry_set_max_length (GtkEntry *entry, gint max)
{
  if (QLineEdit *l = editable_line (GTK_EDITABLE (entry))) l->setMaxLength (max > 0 ? max : 32767);
}

gint gtk_entry_get_max_length (GtkEntry *entry)
{
  QLineEdit *l = editable_line (GTK_EDITABLE (entry));
  return l && l->maxLength () != 32767 ? l->maxLength () : 0;
}

void gtk_entry_set_width_chars (GtkEntry *entry, gint n_chars) { gtk_editable_set_width_chars (GTK_EDITABLE (entry), n_chars); }
void gtk_entry_set_activates_default (GtkEntry *, gboolean) {}

void gtk_entry_set_placeholder_text (GtkEntry *entry, const gchar *text)
{
  if (QLineEdit *l = editable_line (GTK_EDITABLE (entry))) l->setPlaceholderText (gtkqt_str (text));
}

void gtk_entry_set_alignment (GtkEntry *entry, gfloat xalign) { gtk_editable_set_alignment (GTK_EDITABLE (entry), xalign); }
void gtk_entry_set_has_frame (GtkEntry *entry, gboolean setting) { if (QLineEdit *l = editable_line (GTK_EDITABLE (entry))) l->setFrame (setting); }

void gtk_entry_set_input_purpose (GtkEntry *entry, GtkInputPurpose purpose)
{
  if (purpose == GTK_INPUT_PURPOSE_PASSWORD || purpose == GTK_INPUT_PURPOSE_PIN) gtk_entry_set_visibility (entry, FALSE);
}

/* stock ids are icon names to gtkqt_icon */
void gtk_entry_set_icon_from_stock (GtkEntry *entry, GtkEntryIconPosition icon_pos, const gchar *stock_id)
{
  gtk_entry_set_icon_from_icon_name (entry, icon_pos, stock_id);
}

static void entry_set_icon (GtkEntry *entry, GtkEntryIconPosition icon_pos, const QIcon &icon, bool remove);
void gtk_entry_set_icon_from_icon_name (GtkEntry *entry, GtkEntryIconPosition icon_pos, const gchar *icon_name)
{
  entry_set_icon (entry, icon_pos, icon_name ? gtkqt_icon (icon_name) : QIcon (), !icon_name);
}

void gtk_entry_set_icon_from_pixbuf (GtkEntry *entry, GtkEntryIconPosition icon_pos, GdkPixbuf *pixbuf)
{
  /* GTK draws the picture at its own size; Qt's line edit stretches an
     icon to its icon size, so a smaller picture goes in the middle of a
     transparent one that size (GIMP's tag entries' 8x8 arrow) */
  QIcon icon;
  if (pixbuf) {
    QImage img = gtkqt_pixbuf_image (pixbuf);
    QLineEdit *l = editable_line (GTK_EDITABLE (entry));
    int s = l ? l->style ()->pixelMetric (QStyle::PM_SmallIconSize, nullptr, l) : 16;
    if (img.width () < s && img.height () < s) {
      QImage pad (s, s, QImage::Format_ARGB32_Premultiplied);
      pad.fill (Qt::transparent);
      QPainter p (&pad);
      p.drawImage ((s - img.width ()) / 2, (s - img.height ()) / 2, img);
      p.end ();
      img = pad;
    }
    icon = QIcon (QPixmap::fromImage (img));
  }
  entry_set_icon (entry, icon_pos, icon, !pixbuf);
}

/* GTK 2: the window the text is drawn in; ours is the entry's own */
GdkWindow *gtk_entry_get_text_window (GtkEntry *entry) { return gtk_widget_get_window (GTK_WIDGET (entry)); }

static void entry_set_icon (GtkEntry *entry, GtkEntryIconPosition icon_pos, const QIcon &icon, bool remove)
{
  QLineEdit *l = editable_line (GTK_EDITABLE (entry));
  if (!l) return;
  /* one icon per side: a new one replaces it, NULL removes it */
  const char *key = icon_pos == GTK_ENTRY_ICON_PRIMARY ? "gtkqt-icon-primary" : "gtkqt-icon-secondary";
  if (auto *old = static_cast<QAction *> (g_object_get_data (G_OBJECT (entry), key))) {
    l->removeAction (old);
    delete old;
    g_object_set_data (G_OBJECT (entry), key, nullptr);
  }
  if (remove) return;
  QAction *a = l->addAction (icon, icon_pos == GTK_ENTRY_ICON_PRIMARY ? QLineEdit::LeadingPosition : QLineEdit::TrailingPosition);
  g_object_set_data (G_OBJECT (entry), key, a);
  gtkqt_connect ((GtkWidget *) entry, a, &QAction::triggered, [icon_pos] (GtkWidget *e, bool) {
    GdkEvent ev = {};
    ev.button.type = GDK_BUTTON_PRESS;
    ev.button.button = 1;
    g_signal_emit_by_name (e, "icon-press", (int) icon_pos, &ev);
    ev.button.type = GDK_BUTTON_RELEASE;
    g_signal_emit_by_name (e, "icon-release", (int) icon_pos, &ev);
  });
}

static QAction *entry_icon (GtkEntry *entry, GtkEntryIconPosition pos)
{
  return static_cast<QAction *> (g_object_get_data (G_OBJECT (entry), pos == GTK_ENTRY_ICON_PRIMARY ? "gtkqt-icon-primary" : "gtkqt-icon-secondary"));
}
void gtk_entry_set_icon_activatable (GtkEntry *entry, GtkEntryIconPosition pos, gboolean activatable)
{
  if (QAction *a = entry_icon (entry, pos)) a->setProperty ("_gtkqt_activatable", (bool) activatable);
}
void gtk_entry_set_icon_sensitive (GtkEntry *entry, GtkEntryIconPosition pos, gboolean sensitive)
{
  if (QAction *a = entry_icon (entry, pos)) a->setEnabled (sensitive);
}
void gtk_entry_set_icon_tooltip_text (GtkEntry *entry, GtkEntryIconPosition pos, const gchar *tooltip)
{
  if (QAction *a = entry_icon (entry, pos)) a->setToolTip (gtkqt_str (tooltip));
}

/* where the text is: the style's contents rectangle of the line edit */
static QRect entry_text_rect (QLineEdit *l)
{
  QStyleOptionFrame opt;
  opt.initFrom (l);
  opt.rect = l->rect ();
  opt.lineWidth = l->hasFrame () ? l->style ()->pixelMetric (QStyle::PM_DefaultFrameWidth, &opt, l) : 0;
  QRect r = l->style ()->subElementRect (QStyle::SE_LineEditContents, &opt, l);
  QMargins m = l->textMargins ();
  return r.marginsRemoved (m);
}
/* in the widget's own coordinates (a spin button's line edit sits inside it) */
static QRect entry_text_rect_in (GtkEntry *entry, QLineEdit *l)
{
  QRect r = entry_text_rect (l);
  QWidget *qw = gtkqt_qw (GTK_WIDGET (entry));
  if (qw && qw != l && qw->isAncestorOf (l)) r.translate (l->mapTo (qw, QPoint (0, 0)));
  return r;
}

void gtk_entry_get_text_area (GtkEntry *entry, GdkRectangle *area)
{
  QLineEdit *l = editable_line (GTK_EDITABLE (entry));
  QRect r = l ? entry_text_rect_in (entry, l) : QRect ();
  if (area) *area = { r.x (), r.y (), r.width (), r.height () };
}

/* the entry's text laid out in its font; the layout is the entry's */
PangoLayout *gtk_entry_get_layout (GtkEntry *entry)
{
  QLineEdit *l = editable_line (GTK_EDITABLE (entry));
  PangoLayout *layout = gtk_widget_create_pango_layout (GTK_WIDGET (entry), l ? l->text ().toUtf8 ().constData () : "");
  if (auto *attrs = (PangoAttrList *) g_object_get_data (G_OBJECT (entry), "gtkqt-attributes")) pango_layout_set_attributes (layout, attrs);
  g_object_set_data_full (G_OBJECT (entry), "gtkqt-layout", layout, g_object_unref);
  return layout;
}

void gtk_entry_get_layout_offsets (GtkEntry *entry, gint *x, gint *y)
{
  QLineEdit *l = editable_line (GTK_EDITABLE (entry));
  QRect r = l ? entry_text_rect_in (entry, l) : QRect ();
  int h = l ? l->fontMetrics ().height () : 0;
  if (x) *x = r.x () + 2;   /* QLineEdit's horizontal margin */
  if (y) *y = r.y () + (r.height () - h) / 2;
}

void gtk_entry_set_attributes (GtkEntry *entry, PangoAttrList *attrs)
{
  if (attrs) pango_attr_list_ref (attrs);
  g_object_set_data_full (G_OBJECT (entry), "gtkqt-attributes", attrs, attrs ? (GDestroyNotify) pango_attr_list_unref : nullptr);
  QLineEdit *l = editable_line (GTK_EDITABLE (entry));
  if (!l) return;
  /* attributes over the whole text become the line edit's font and colour */
  QFont f = l->parentWidget () ? l->parentWidget ()->font () : QApplication::font ();
  QPalette pal = l->palette ();
  PangoAttrIterator *it = attrs ? pango_attr_list_get_iterator (attrs) : nullptr;
  if (it) {
    gint start, end;
    pango_attr_iterator_range (it, &start, &end);
    if (start == 0 && end >= l->text ().toUtf8 ().size ()) {
      if (auto *w = (PangoAttrInt *) pango_attr_iterator_get (it, PANGO_ATTR_WEIGHT)) f.setBold (w->value >= PANGO_WEIGHT_BOLD);
      if (auto *st = (PangoAttrInt *) pango_attr_iterator_get (it, PANGO_ATTR_STYLE)) f.setItalic (st->value != PANGO_STYLE_NORMAL);
      if (auto *c = (PangoAttrColor *) pango_attr_iterator_get (it, PANGO_ATTR_FOREGROUND))
        pal.setColor (QPalette::Text, QColor (c->color.red >> 8, c->color.green >> 8, c->color.blue >> 8));
    }
    pango_attr_iterator_destroy (it);
  }
  l->setFont (f);
  l->setPalette (pal);
}
PangoAttrList *gtk_entry_get_attributes (GtkEntry *entry) { return (PangoAttrList *) g_object_get_data (G_OBJECT (entry), "gtkqt-attributes"); }

/* the progress shown behind the text, as GTK's entries draw it */
void gtk_entry_set_progress_fraction (GtkEntry *entry, gdouble fraction)
{
  fraction = qBound (0.0, fraction, 1.0);
  g_object_set_data_full (G_OBJECT (entry), "gtkqt-progress", g_memdup2 (&fraction, sizeof fraction), g_free);
  /* GTK 2: the colours come from the style, which a gtkrc may set later */
  if (gtkqt_api <= 2 && !g_object_get_data (G_OBJECT (entry), "gtkqt-progress-restyle")) {
    g_object_set_data (G_OBJECT (entry), "gtkqt-progress-restyle", GINT_TO_POINTER (1));
    g_signal_connect (entry, "style-set", G_CALLBACK (+[] (GtkWidget *w, GtkStyle *, gpointer) {
      gtk_entry_set_progress_fraction (GTK_ENTRY (w), gtk_entry_get_progress_fraction (GTK_ENTRY (w)));
    }), nullptr);
  }
  QLineEdit *l = editable_line (GTK_EDITABLE (entry));
  if (!l) return;
  if (fraction <= 0) { l->setStyleSheet (QString ()); return; }
  /* the entry's background: once our style sheet is set, the line edit's
   * palette holds its gradient (whose colour reads as black), so not that */
  QColor hl = l->palette ().color (QPalette::Highlight), base;
  GtkWidget *ew = GTK_WIDGET (entry);
  if (gtkqt_api <= 2 && ew->style) {
    const GdkColor &c = ew->style->base[gtk_widget_is_sensitive (ew) ? GTK_STATE_NORMAL : GTK_STATE_INSENSITIVE];
    base = QColor (c.red >> 8, c.green >> 8, c.blue >> 8);
  } else if (l->styleSheet ().isEmpty ()) base = l->palette ().color (QPalette::Base);
  else base = (l->parentWidget () ? l->parentWidget ()->palette () : QApplication::palette ()).color (QPalette::Base);
  hl.setAlpha (110);
  /* GTK 2 paints the progress as a box in the SELECTED state: a gtkrc's
   * bg[SELECTED] (GIMP 2.10's dark grey), when it is not Qt's highlight */
  if (gtkqt_api <= 2 && ew->style) {
    const GdkColor &c = ew->style->bg[GTK_STATE_SELECTED];
    QColor sel (c.red >> 8, c.green >> 8, c.blue >> 8);
    if (sel.rgb () != QApplication::palette ().color (QPalette::Highlight).rgb ()) hl = sel;
  }
  /* the theme's colour for the entry's progress node (GIMP's spin scales) */
  GtkQtCssBox box;
  if (gtkqt_css_subnode_box (GTK_WIDGET (entry), { QByteArray ("entry"), QByteArray ("progress") }, &box) && box.bg_set)
    hl = QColor::fromRgba (box.bg);
  else if (gtkqt_css_subnode_box (GTK_WIDGET (entry), { QByteArray ("progress") }, &box) && box.bg_set)
    hl = QColor::fromRgba (box.bg);
  double stop = qMin (fraction, 0.9999);
  l->setStyleSheet (QStringLiteral ("QLineEdit { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %1, stop:%3 %1, "
                                    "stop:%4 %2, stop:1 %2); }")
                      .arg (hl.name (QColor::HexArgb), base.name (), QString::number (stop), QString::number (stop + 0.0001)));
}
gdouble gtk_entry_get_progress_fraction (GtkEntry *entry)
{
  auto *f = (gdouble *) g_object_get_data (G_OBJECT (entry), "gtkqt-progress");
  return f ? *f : 0.0;
}

void gtk_entry_select_region (GtkEntry *entry, gint start, gint end) { gtk_editable_select_region (GTK_EDITABLE (entry), start, end); }
void gtk_entry_set_position (GtkEntry *entry, gint position) { gtk_editable_set_position (GTK_EDITABLE (entry), position); }
GtkEntryBuffer *gtk_entry_get_buffer (GtkEntry *entry) { return (GtkEntryBuffer *) entry; }
const char *gtk_entry_buffer_get_text (GtkEntryBuffer *buffer) { return gtk_editable_get_text ((GtkEditable *) buffer); }

void gtk_entry_buffer_set_text (GtkEntryBuffer *buffer, const char *chars, int n_chars)
{
  QByteArray b = n_chars < 0 ? QByteArray (chars) : QByteArray (chars, n_chars);
  gtk_editable_set_text ((GtkEditable *) buffer, b.constData ());
}

guint gtk_entry_buffer_get_length (GtkEntryBuffer *buffer) { return gtk_entry_get_text_length ((GtkEntry *) buffer); }

const char *gtk_editable_get_text (GtkEditable *editable)
{
  QLineEdit *l = editable_line (editable);
  return gtkqt_ret ((GtkWidget *) editable, l ? l->text () : QString ());
}

/* a spin button's "output" handler sets the text to show: it is taken
 * as the text Qt asks for */
GtkWidget *gtkqt_spin_capture = nullptr;
QString gtkqt_spin_captured;
void gtk_editable_set_text (GtkEditable *editable, const char *text)
{
  if (gtkqt_spin_capture && (GtkWidget *) editable == gtkqt_spin_capture) { gtkqt_spin_captured = gtkqt_str (text); return; }
  QLineEdit *l = editable_line (editable);
  if (!l) return;
  if (l->text () == gtkqt_str (text)) return;
  if (!g_signal_lookup ("insert-text", G_OBJECT_TYPE (editable))) { l->setText (gtkqt_str (text)); return; }
  gtk_editable_delete_text (editable, 0, -1);
  gint pos = 0;
  if (text && *text) gtk_editable_insert_text (editable, text, -1, &pos);
}

gchar *gtk_editable_get_chars (GtkEditable *editable, gint start_pos, gint end_pos)
{
  QLineEdit *l = editable_line (editable);
  QString t = l ? l->text () : QString ();
  int n = gtkqt_qs_chars (t);
  if (end_pos < 0 || end_pos > n) end_pos = n;
  start_pos = qBound (0, start_pos, end_pos);
  int us = gtkqt_qs_c2u (t, start_pos), ue = gtkqt_qs_c2u (t, end_pos);
  return g_strdup (t.mid (us, ue - us).toUtf8 ().constData ());
}

void gtk_editable_insert_text (GtkEditable *editable, const gchar *new_text, gint len, gint *position)
{
  if (!new_text) return;
  if (len < 0) len = strlen (new_text);
  if (len == 0) return;
  gint pos = position ? *position : -1;
  if (g_signal_lookup ("insert-text", G_OBJECT_TYPE (editable))) {
    QByteArray copy (new_text, len);   /* the signal takes a NUL-terminated copy */
    g_signal_emit_by_name (editable, "insert-text", copy.constData (), len, &pos);
  } else {
    entry_real_insert_text (editable, new_text, len, &pos);
  }
  if (position) *position = pos;
}

void gtk_editable_delete_text (GtkEditable *editable, gint start_pos, gint end_pos)
{
  QLineEdit *l = editable_line (editable);
  if (!l) return;
  int n = gtkqt_qs_chars (l->text ());
  if (end_pos < 0 || end_pos > n) end_pos = n;
  if (start_pos < 0) start_pos = 0;
  if (start_pos >= end_pos) return;
  if (g_signal_lookup ("delete-text", G_OBJECT_TYPE (editable))) g_signal_emit_by_name (editable, "delete-text", start_pos, end_pos);
  else entry_real_delete_text (editable, start_pos, end_pos);
}

void gtk_editable_select_region (GtkEditable *editable, gint start_pos, gint end_pos)
{
  if (QLineEdit *l = editable_line (editable)) {
    QString t = l->text ();
    int n = gtkqt_qs_chars (t);
    if (end_pos < 0 || end_pos > n) end_pos = n;
    if (start_pos < 0 || start_pos > n) start_pos = n;
    int us = gtkqt_qs_c2u (t, start_pos), ue = gtkqt_qs_c2u (t, end_pos);
    l->setSelection (us, ue - us);
  }
}

gboolean gtk_editable_get_selection_bounds (GtkEditable *editable, gint *start_pos, gint *end_pos)
{
  QLineEdit *l = editable_line (editable);
  if (!l || !l->hasSelectedText ()) {
    int c = l ? gtkqt_qs_u2c (l->text (), l->cursorPosition ()) : 0;
    if (start_pos) *start_pos = c;
    if (end_pos) *end_pos = c;
    return FALSE;
  }
  /* GTK's are in characters */
  QString t = l->text ();
  if (start_pos) *start_pos = gtkqt_qs_u2c (t, l->selectionStart ());
  if (end_pos) *end_pos = gtkqt_qs_u2c (t, l->selectionEnd ());
  return TRUE;
}

void gtk_editable_set_position (GtkEditable *editable, gint position)
{
  if (QLineEdit *l = editable_line (editable)) {
    QString t = l->text ();
    l->setCursorPosition (position < 0 ? t.size () : gtkqt_qs_c2u (t, position));
  }
}

gint gtk_editable_get_position (GtkEditable *editable)
{
  QLineEdit *l = editable_line (editable);
  return l ? gtkqt_qs_u2c (l->text (), l->cursorPosition ()) : 0;
}
void gtk_editable_set_editable (GtkEditable *editable, gboolean is_editable)
{
  if (GTK_IS_ENTRY (editable)) editable->editable = is_editable;
  if (QLineEdit *l = editable_line (editable)) l->setReadOnly (!is_editable);
}
gboolean gtk_editable_get_editable (GtkEditable *editable) { QLineEdit *l = editable_line (editable); return l && !l->isReadOnly (); }
void gtk_editable_cut_clipboard (GtkEditable *editable)
{
  QLineEdit *l = editable_line (editable);
  if (auto *g = dynamic_cast<GtkQtLineEdit *> (l)) { if (!g->isReadOnly ()) g->cut_text (); }
  else if (l) l->cut ();
}
void gtk_editable_copy_clipboard (GtkEditable *editable) { if (QLineEdit *l = editable_line (editable)) l->copy (); }
void gtk_editable_paste_clipboard (GtkEditable *editable)
{
  QLineEdit *l = editable_line (editable);
  if (auto *g = dynamic_cast<GtkQtLineEdit *> (l)) { if (!g->isReadOnly ()) g->paste_text (); }
  else if (l) l->paste ();
}
void gtk_editable_delete_selection (GtkEditable *editable) { if (QLineEdit *l = editable_line (editable)) l->del (); }

void gtk_editable_set_width_chars (GtkEditable *editable, gint n_chars)
{
  /* a spin button's width_chars is its text's width, buttons aside
   * (its size hint reads it) */
  if (GTK_IS_SPIN_BUTTON (editable)) {
    if (QWidget *qw = gtkqt_qw ((GtkWidget *) editable)) { qw->setProperty ("_gtkqt_width_chars", n_chars); qw->updateGeometry (); }
    return;
  }
  if (QLineEdit *l = editable_line (editable)) {
    if (dynamic_cast<GtkQtLineEdit *> (l)) {
      /* our entry's size hints read it: the width it asks for, and at least */
      l->setProperty ("_gtkqt_width_chars", n_chars);
      l->updateGeometry ();
      return;
    }
    QWidget *qw = gtkqt_qw ((GtkWidget *) editable);
    int w = n_chars > 0 ? l->fontMetrics ().averageCharWidth () * n_chars + 12 : 0;
    if (qw) qw->setMinimumWidth (w);
  }
}

void gtk_editable_set_alignment (GtkEditable *editable, gfloat xalign)
{
  if (QLineEdit *l = editable_line (editable))
    l->setAlignment ((xalign < 0.25 ? Qt::AlignLeft : xalign > 0.75 ? Qt::AlignRight : Qt::AlignHCenter) | Qt::AlignVCenter);
}

} /* extern "C" */

/* ======================================================================
 * GtkComboBox / GtkComboBoxText / GtkCombo
 * ====================================================================== */
/* "popup-shown" follows the list's window */
class GtkQtComboPopupWatch : public QObject {
public:
  GtkWidget *gw;
  GtkQtComboPopupWatch (GtkWidget *w, QObject *parent) : QObject (parent), gw (w) {}
  bool eventFilter (QObject *, QEvent *e) override
  {
    if ((e->type () == QEvent::Show || e->type () == QEvent::Hide) && gw->priv && !gw->priv->destroyed)
      g_object_notify (G_OBJECT (gw), "popup-shown");
    return false;
  }
};
/* with an ellipsizing text cell GTK lets the combo shrink to an ellipsis,
 * and the text is cut to fit */
class GtkQtComboBox : public QComboBox {
public:
  explicit GtkQtComboBox (GtkWidget *w) : gw (w) { g_object_add_weak_pointer (G_OBJECT (gw), (gpointer *) &gw); }
  ~GtkQtComboBox () override { if (gw) g_object_remove_weak_pointer (G_OBJECT (gw), (gpointer *) &gw); }
  bool ellipsizes () const { return gw && gw->priv && !gw->priv->destroyed && !isEditable () && gtkqt_combo_ellipsizes (gw); }
  bool icon_only () const { return gw && gw->priv && !gw->priv->destroyed && !isEditable () && gtkqt_combo_icon_only (gw); }
  QSize icon_size_hint () const
  {
    QStyleOptionComboBox opt;
    initStyleOption (&opt);
    opt.currentText.clear ();
    QSize content (iconSize ().width () + 4, qMax (iconSize ().height (), fontMetrics ().height ()));
    return style ()->sizeFromContents (QStyle::CT_ComboBox, &opt, content, this);
  }
  QSize sizeHint () const override
  {
    QSize h = QComboBox::sizeHint ();
    if (icon_only ()) { h.setWidth (icon_size_hint ().width ()); return h; }
    /* we paint the cells (with their padding), so they say how wide */
    if (gw && gw->priv && !gw->priv->destroyed && !isEditable ())
      if (int cw = gtkqt_combo_cells_width (gw)) {
        QStyleOptionComboBox opt;
        initStyleOption (&opt);
        opt.currentText.clear ();
        opt.currentIcon = QIcon ();
        h.setWidth (style ()->sizeFromContents (QStyle::CT_ComboBox, &opt, QSize (cw, fontMetrics ().height ()), this).width ());
      }
    return h;
  }
  QSize minimumSizeHint () const override
  {
    QSize h = QComboBox::minimumSizeHint ();
    if (icon_only ()) { h.setWidth (icon_size_hint ().width ()); return h; }
    if (!ellipsizes ()) return h;
    QStyleOptionComboBox opt;
    initStyleOption (&opt);
    QSize content (fontMetrics ().horizontalAdvance (QStringLiteral ("…")), fontMetrics ().height ());
    if (!opt.currentIcon.isNull ()) content.rwidth () += iconSize ().width () + 4;
    QSize m = style ()->sizeFromContents (QStyle::CT_ComboBox, &opt, content, this);
    return QSize (qMin (h.width (), m.width ()), h.height ());
  }
protected:
  void paintEvent (QPaintEvent *e) override
  {
    if (isEditable () || !gw || !gw->priv || gw->priv->destroyed) { QComboBox::paintEvent (e); return; }
    QStyleOptionComboBox opt;
    initStyleOption (&opt);
    QRect field = style ()->subControlRect (QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, this);
    QPainter p (this);
    QStyleOptionComboBox bare = opt;
    bare.currentText.clear ();
    bare.currentIcon = QIcon ();
    style ()->drawComplexControl (QStyle::CC_ComboBox, &bare, &p, this);
    if (!gtkqt_combo_paint_cells (gw, &p, field, isEnabled ()))
      style ()->drawControl (QStyle::CE_ComboBoxLabel, &opt, &p, this);
  }
  void initStyleOption (QStyleOptionComboBox *opt) const override
  {
    QComboBox::initStyleOption (opt);
    if (currentIndex () < 0) { opt->currentText.clear (); opt->currentIcon = QIcon (); return; }
    if (!ellipsizes ()) return;
    QRect r = style ()->subControlRect (QStyle::CC_ComboBox, opt, QStyle::SC_ComboBoxEditField, this);
    int room = r.width () - (opt->currentIcon.isNull () ? 0 : opt->iconSize.width () + 4);
    if (room > 0) opt->currentText = fontMetrics ().elidedText (opt->currentText, Qt::ElideRight, room);
  }
private:
  GtkWidget *gw;
};

static QObject *combo_create (GtkWidget *w)
{
  auto *c = new GtkQtComboBox (w);
  c->view ()->window ()->installEventFilter (new GtkQtComboPopupWatch (w, c));
  if (g_object_get_data (G_OBJECT (w), "gtkqt-has-entry") || GTK_IS_COMBO (w)) c->setEditable (true);
  /* rows inserted into an empty GTK combo leave it with no active row;
   * Qt selects the first one unless there is placeholder text (never shown:
   * initStyleOption clears it) */
  if (GTK_IS_COMBO_BOX (w)) c->setPlaceholderText (QStringLiteral (" "));
  if (GTK_IS_COMBO_BOX (w))
    gtkqt_connect (w, c, QOverload<int>::of (&QComboBox::currentIndexChanged), [] (GtkWidget *cw, int) {
      g_signal_emit_by_name (cw, "changed");
      g_object_notify (G_OBJECT (cw), "active");
      g_object_notify (G_OBJECT (cw), "active-id");
    });
  return c;
}

static void combo_make_entry (GtkWidget *w)
{
  if (g_object_get_data (G_OBJECT (w), "gtkqt-entry")) return;
  auto *c = gtkqt_q<QComboBox> (w);
  if (!c) return;
  gtkqt_combo_drop_cell_view (w);
  c->setEditable (true);
  gtkqt_entry_adopt_begin (c->lineEdit ());
  GtkWidget *entry = gtk_entry_new ();
  g_object_ref_sink (entry);
  entry->parent = w;
  entry->priv->visible = true;
  if (GTK_IS_BIN (w)) GTK_BIN (w)->child = entry;
  if (GTK_IS_COMBO (w)) GTK_COMBO (w)->entry = entry;
  g_object_set_data_full (G_OBJECT (w), "gtkqt-entry", entry, [] (gpointer p) {
    auto *e = (GtkWidget *) p;
    e->parent = nullptr;
    g_object_run_dispose (G_OBJECT (e));
    g_object_unref (e);
  });
}


G_DEFINE_TYPE (GtkComboBox, gtk_combo_box, GTK_TYPE_BIN)
G_DEFINE_TYPE (GtkComboBoxText, gtk_combo_box_text, GTK_TYPE_COMBO_BOX)

static void combo_dispose (GObject *o)
{
  g_object_set_data (o, "gtkqt-entry", nullptr);
  gtkqt_combo_drop_cell_view ((GtkWidget *) o);
  if (GTK_IS_BIN (o)) GTK_BIN (o)->child = nullptr;
  G_OBJECT_CLASS (gtk_combo_box_parent_class)->dispose (o);
}
/* GTK 2: the face is a GtkCellView, the bin child from the start
 * (subclasses repack it in their init); an entry replaces it */
static void gtk_combo_box_init (GtkComboBox *combo)
{
  gtk_widget_set_has_window (GTK_WIDGET (combo), FALSE);
  if (gtkqt_api <= 2) gtkqt_combo_make_cell_view (GTK_WIDGET (combo));
}
static void gtk_combo_box_class_init (GtkComboBoxClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = combo_dispose;
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), combo_create);
  g_signal_new ("changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkComboBoxClass, changed),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_int ("active", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_combo_box_set_active (GTK_COMBO_BOX (o), g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, gtk_combo_box_get_active (GTK_COMBO_BOX (o))); });
  gtkqt_prop (klass, g_param_spec_string ("active-id", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_combo_box_set_active_id (GTK_COMBO_BOX (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_combo_box_get_active_id (GTK_COMBO_BOX (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("popup-shown", nullptr, nullptr, FALSE, G_PARAM_READABLE), nullptr,
              [] (GObject *o, GValue *v) {
                QComboBox *c = gtkqt_q<QComboBox> ((GtkWidget *) o);
                g_value_set_boolean (v, c && c->view ()->window ()->isVisible ());
              });
  gtkqt_prop (klass, g_param_spec_boolean ("has-entry", nullptr, nullptr, FALSE, (GParamFlags) (RW | G_PARAM_CONSTRUCT_ONLY)),
              [] (GObject *o, const GValue *v) {
                /* the entry is the combo's child from the start (subclasses
                 * set has-entry themselves) */
                if (!g_value_get_boolean (v)) return;
                g_object_set_data (o, "gtkqt-has-entry", GINT_TO_POINTER (1));
                combo_make_entry ((GtkWidget *) o);
              },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, g_object_get_data (o, "gtkqt-has-entry") != nullptr); });
  gtkqt_prop (klass, g_param_spec_int ("entry-text-column", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_combo_box_set_entry_text_column (GTK_COMBO_BOX (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("id-column", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_combo_box_set_id_column (GTK_COMBO_BOX (o), g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, gtk_combo_box_get_id_column (GTK_COMBO_BOX (o))); });
  gtkqt_prop (klass, g_param_spec_object ("model", nullptr, nullptr, gtk_tree_model_get_type (), RW),
              [] (GObject *o, const GValue *v) { gtk_combo_box_set_model (GTK_COMBO_BOX (o), (GtkTreeModel *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_combo_box_get_model (GTK_COMBO_BOX (o))); });
}

static void gtk_combo_box_text_init (GtkComboBoxText *) {}
static void gtk_combo_box_text_class_init (GtkComboBoxTextClass *) {}

static void gtk_combo_init (GtkCombo *) {}
static void gtk_combo_class_init (GtkComboClass *klass) { gtkqt_set_create (GTK_WIDGET_CLASS (klass), combo_create); }
G_DEFINE_TYPE (GtkCombo, gtk_combo, GTK_TYPE_BOX)

extern "C" {

GtkWidget *gtk_combo_box_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_COMBO_BOX, nullptr); }
GtkWidget *gtk_combo_box_new_text (void) { return (GtkWidget *) g_object_new (GTK_TYPE_COMBO_BOX_TEXT, nullptr); }
GtkWidget *gtk_combo_box_text_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_COMBO_BOX_TEXT, nullptr); }

GtkWidget *gtk_combo_box_new_with_entry (void)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_COMBO_BOX, "has-entry", TRUE, nullptr);
  combo_make_entry (w);
  return w;
}

GtkWidget *gtk_combo_box_text_new_with_entry (void)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_COMBO_BOX_TEXT, "has-entry", TRUE, nullptr);
  combo_make_entry (w);
  return w;
}

static QComboBox *qcombo (gpointer w) { return gtkqt_q<QComboBox> ((GtkWidget *) w); }

/* the store, once the program asked for the text combo's model */
static GtkListStore *text_store (gpointer combo) { return (GtkListStore *) g_object_get_data (G_OBJECT (combo), "gtkqt-text-store"); }

void gtk_combo_box_text_insert (GtkComboBoxText *combo, gint position, const gchar *id, const gchar *text)
{
  if (GtkListStore *st = text_store (combo)) {
    GtkTreeIter it;
    gtk_list_store_insert (st, &it, position);
    gtk_list_store_set (st, &it, 0, text, 1, id, -1);
    return;
  }
  if (QComboBox *c = qcombo (combo)) {
    if (position < 0 || position > c->count ()) position = c->count ();
    QSignalBlocker b (c);
    bool first = c->count () == 0;
    c->insertItem (position, gtkqt_str (text), id ? QVariant (gtkqt_str (id)) : QVariant ());
    if (first && !c->isEditable ()) c->setCurrentIndex (-1);   /* GTK: no active item until set */
  }
}

void gtk_combo_box_text_append (GtkComboBoxText *combo, const gchar *id, const gchar *text) { gtk_combo_box_text_insert (combo, -1, id, text); }
void gtk_combo_box_text_prepend (GtkComboBoxText *combo, const gchar *id, const gchar *text) { gtk_combo_box_text_insert (combo, 0, id, text); }
void gtk_combo_box_text_append_text (GtkComboBoxText *combo, const gchar *text) { gtk_combo_box_text_insert (combo, -1, nullptr, text); }
void gtk_combo_box_text_prepend_text (GtkComboBoxText *combo, const gchar *text) { gtk_combo_box_text_insert (combo, 0, nullptr, text); }
void gtk_combo_box_text_insert_text (GtkComboBoxText *combo, gint position, const gchar *text) { gtk_combo_box_text_insert (combo, position, nullptr, text); }
void gtk_combo_box_text_remove (GtkComboBoxText *combo, gint position)
{
  if (GtkListStore *st = text_store (combo)) {
    GtkTreeIter it;
    if (gtk_tree_model_iter_nth_child (GTK_TREE_MODEL (st), &it, nullptr, position)) gtk_list_store_remove (st, &it);
    return;
  }
  if (QComboBox *c = qcombo (combo)) c->removeItem (position);
}
void gtk_combo_box_text_remove_all (GtkComboBoxText *combo)
{
  if (GtkListStore *st = text_store (combo)) { gtk_list_store_clear (st); return; }
  if (QComboBox *c = qcombo (combo)) c->clear ();
}

gchar *gtk_combo_box_text_get_active_text (GtkComboBoxText *combo)
{
  QComboBox *c = qcombo (combo);
  if (!c) return nullptr;
  if (c->isEditable ()) return g_strdup (c->currentText ().toUtf8 ().constData ());
  return c->currentIndex () >= 0 ? g_strdup (c->currentText ().toUtf8 ().constData ()) : nullptr;
}

void gtk_combo_box_append_text (GtkComboBox *combo, const gchar *text) { gtk_combo_box_text_append_text ((GtkComboBoxText *) combo, text); }
void gtk_combo_box_prepend_text (GtkComboBox *combo, const gchar *text) { gtk_combo_box_text_prepend_text ((GtkComboBoxText *) combo, text); }
void gtk_combo_box_insert_text (GtkComboBox *combo, gint position, const gchar *text) { gtk_combo_box_text_insert_text ((GtkComboBoxText *) combo, position, text); }
void gtk_combo_box_remove_text (GtkComboBox *combo, gint position) { gtk_combo_box_text_remove ((GtkComboBoxText *) combo, position); }
gchar *gtk_combo_box_get_active_text (GtkComboBox *combo) { return gtk_combo_box_text_get_active_text ((GtkComboBoxText *) combo); }

void gtk_combo_box_set_active (GtkComboBox *combo, gint index_) { if (QComboBox *c = qcombo (combo)) c->setCurrentIndex (index_); }
gint gtk_combo_box_get_active (GtkComboBox *combo) { QComboBox *c = qcombo (combo); return c ? c->currentIndex () : -1; }

const gchar *gtk_combo_box_get_active_id (GtkComboBox *combo)
{
  QComboBox *c = qcombo (combo);
  if (!c || c->currentIndex () < 0) return nullptr;
  if (GtkListStore *st = text_store (combo)) {
    GtkTreeIter it;
    gchar *id = nullptr;
    if (!gtk_tree_model_iter_nth_child (GTK_TREE_MODEL (st), &it, nullptr, c->currentIndex ())) return nullptr;
    gtk_tree_model_get (GTK_TREE_MODEL (st), &it, 1, &id, -1);
    const gchar *r = id ? gtkqt_ret (GTK_WIDGET (combo), gtkqt_str (id)) : nullptr;
    g_free (id);
    return r;
  }
  /* a program's model: the id column */
  GtkTreeModel *m = (GtkTreeModel *) g_object_get_data (G_OBJECT (combo), "gtkqt-tree-model");
  int col = gtk_combo_box_get_id_column (combo);
  if (m && col >= 0) {
    GtkTreeIter it;
    gchar *id = nullptr;
    if (!gtk_tree_model_iter_nth_child (m, &it, nullptr, c->currentIndex ())) return nullptr;
    gtk_tree_model_get (m, &it, col, &id, -1);
    const gchar *r = id ? gtkqt_ret (GTK_WIDGET (combo), gtkqt_str (id)) : nullptr;
    g_free (id);
    return r;
  }
  QVariant v = c->currentData ();
  return v.isValid () ? gtkqt_ret (GTK_WIDGET (combo), v.toString ()) : nullptr;
}

gboolean gtk_combo_box_set_active_id (GtkComboBox *combo, const gchar *active_id)
{
  QComboBox *c = qcombo (combo);
  if (!c) return FALSE;
  int i = -1;
  if (GtkListStore *st = text_store (combo)) {
    GtkTreeIter it;
    int n = 0;
    for (gboolean ok = gtk_tree_model_get_iter_first (GTK_TREE_MODEL (st), &it); ok && active_id && i < 0;
         ok = gtk_tree_model_iter_next (GTK_TREE_MODEL (st), &it), n++) {
      gchar *id = nullptr;
      gtk_tree_model_get (GTK_TREE_MODEL (st), &it, 1, &id, -1);
      if (id && !strcmp (id, active_id)) i = n;
      g_free (id);
    }
    c->setCurrentIndex (i);
    return i >= 0 || !active_id;
  }
  GtkTreeModel *m = (GtkTreeModel *) g_object_get_data (G_OBJECT (combo), "gtkqt-tree-model");
  int col = gtk_combo_box_get_id_column (combo);
  if (m && col >= 0) {
    GtkTreeIter it;
    int n = 0;
    for (gboolean ok = gtk_tree_model_get_iter_first (m, &it); ok && active_id && i < 0; ok = gtk_tree_model_iter_next (m, &it), n++) {
      gchar *id = nullptr;
      gtk_tree_model_get (m, &it, col, &id, -1);
      if (id && !strcmp (id, active_id)) i = n;
      g_free (id);
    }
  } else {
    i = active_id ? c->findData (gtkqt_str (active_id)) : -1;
  }
  c->setCurrentIndex (i);
  return i >= 0 || !active_id;
}

void gtk_combo_box_popup (GtkComboBox *combo) { if (QComboBox *c = qcombo (combo)) c->showPopup (); }
void gtk_combo_box_popdown (GtkComboBox *combo) { if (QComboBox *c = qcombo (combo)) c->hidePopup (); }

/* GtkCombo: as in GTK, combo->list is a GtkList of GtkListItems (programs
 * fill it themselves); the Qt combo box shows those items. Choosing one
 * selects it in the list, and the list's selection puts the item's string
 * (gtk_combo_set_item_string, else its label) into the entry. */
static const char *combo_item_string (GtkWidget *item)
{
  if (const char *s = (const char *) g_object_get_data (G_OBJECT (item), "gtkqt-combo-string")) return s;
  GtkWidget *child = GTK_BIN (item)->child;
  return child && GTK_IS_LABEL (child) ? gtk_label_get_text (GTK_LABEL (child)) : "";
}

static void combo_rebuild (GtkCombo *combo)
{
  QComboBox *c = qcombo (combo);
  if (!c || !combo->list) return;
  GtkList *list = GTK_LIST (combo->list);
  QLineEdit *le = c->lineEdit ();
  QString text = le ? le->text () : QString ();
  {
    QSignalBlocker b1 (c), b2 (le);
    c->clear ();
    for (GList *l = list->children; l; l = l->next) {
      auto *item = (GtkWidget *) l->data;
      GtkWidget *child = GTK_BIN (item)->child;
      c->addItem (gtkqt_str (child && GTK_IS_LABEL (child) ? gtk_label_get_text (GTK_LABEL (child)) : combo_item_string (item)));
    }
    int sel = list->selection ? g_list_index (list->children, list->selection->data) : -1;
    c->setCurrentIndex (sel);
    if (le) le->setText (text);
  }
  /* GTK's combo list is in browse mode: with items, one is always selected */
  if (!list->selection && list->children) gtk_list_select_child (list, (GtkWidget *) list->children->data);
}

static void combo_schedule_rebuild (GtkCombo *combo)
{
  if (g_object_get_data (G_OBJECT (combo), "gtkqt-combo-rebuild")) return;
  g_object_set_data (G_OBJECT (combo), "gtkqt-combo-rebuild", GINT_TO_POINTER (1));
  g_object_ref (combo);
  QTimer::singleShot (0, qApp, [combo] {
    g_object_set_data (G_OBJECT (combo), "gtkqt-combo-rebuild", nullptr);
    if (GTK_WIDGET (combo)->priv && !GTK_WIDGET (combo)->priv->destroyed) combo_rebuild (combo);
    g_object_unref (combo);
  });
}

static void combo_list_changed (GtkContainer *, GtkWidget *, gpointer combo) { combo_schedule_rebuild (GTK_COMBO (combo)); }

static void combo_selection_changed (GtkList *list, gpointer cp)
{
  auto *combo = GTK_COMBO (cp);
  if (!list->selection) return;
  auto *item = (GtkWidget *) list->selection->data;
  if (QComboBox *c = qcombo (combo)) {
    QSignalBlocker b (c);
    c->setCurrentIndex (g_list_index (list->children, item));
  }
  if (combo->entry) gtk_entry_set_text (GTK_ENTRY (combo->entry), combo_item_string (item));
}

GtkWidget *gtk_combo_new (void)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_COMBO, nullptr);
  combo_make_entry (w);
  auto *combo = GTK_COMBO (w);
  combo->list = (GtkWidget *) g_object_ref_sink (gtk_list_new ());
  gtk_list_set_selection_mode (GTK_LIST (combo->list), GTK_SELECTION_BROWSE);
  g_signal_connect_after (combo->list, "add", G_CALLBACK (combo_list_changed), w);
  g_signal_connect_after (combo->list, "remove", G_CALLBACK (combo_list_changed), w);
  g_signal_connect (combo->list, "selection-changed", G_CALLBACK (combo_selection_changed), w);
  g_object_set_data_full (G_OBJECT (w), "gtkqt-combo-list", combo->list, [] (gpointer p) {
    g_signal_handlers_disconnect_matched (p, G_SIGNAL_MATCH_FUNC, 0, 0, nullptr, (gpointer) combo_list_changed, nullptr);
    g_signal_handlers_disconnect_matched (p, G_SIGNAL_MATCH_FUNC, 0, 0, nullptr, (gpointer) combo_selection_changed, nullptr);
    gtk_widget_destroy ((GtkWidget *) p);
    g_object_unref (p);
  });
  if (QComboBox *c = qcombo (w))
    gtkqt_connect (w, c, QOverload<int>::of (&QComboBox::activated), [] (GtkWidget *cw, int i) {
      GtkList *list = GTK_LIST (GTK_COMBO (cw)->list);
      if (auto *item = (GtkWidget *) g_list_nth_data (list->children, i)) gtk_list_select_child (list, item);
    });
  return w;
}

void gtk_combo_set_item_string (GtkCombo *combo, GtkItem *item, const gchar *item_value)
{
  g_object_set_data_full (G_OBJECT (item), "gtkqt-combo-string", g_strdup (item_value), g_free);
  if (combo) combo_schedule_rebuild (combo);
}

void gtk_combo_set_popdown_strings (GtkCombo *combo, GList *strings)
{
  if (!combo->list) return;
  GtkList *list = GTK_LIST (combo->list);
  gtk_list_clear_items (list, 0, -1);
  for (GList *l = strings; l; l = l->next) {
    GtkWidget *item = gtk_list_item_new_with_label ((const char *) l->data);
    gtk_widget_show (item);
    gtk_container_add (GTK_CONTAINER (list), item);
  }
  combo_rebuild (combo);   /* now: the first string shows in the entry, as in GTK */
}

void gtk_combo_set_value_in_list (GtkCombo *combo, gboolean val, gboolean)
{
  if (QComboBox *c = qcombo (combo)) c->setEditable (!val);
}

} /* extern "C" */

/* ======================================================================
 * GtkStringList / GtkStringObject / GtkDropDown (GTK 4)
 * ====================================================================== */
struct _GtkStringObject { GObject parent_instance; gchar *string; };
typedef struct { GObjectClass parent_class; } GtkStringObjectClass;
G_DEFINE_TYPE (GtkStringObject, gtk_string_object, G_TYPE_OBJECT)
static void gtk_string_object_init (GtkStringObject *) {}
static void gtk_string_object_finalize (GObject *o)
{
  g_free (GTK_STRING_OBJECT (o)->string);
  G_OBJECT_CLASS (gtk_string_object_parent_class)->finalize (o);
}
static void gtk_string_object_class_init (GtkStringObjectClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = gtk_string_object_finalize;
  gtkqt_prop (klass, g_param_spec_string ("string", nullptr, nullptr, nullptr, G_PARAM_READABLE),
              nullptr, [] (GObject *o, GValue *v) { g_value_set_string (v, GTK_STRING_OBJECT (o)->string); });
}

struct _GtkStringList { GObject parent_instance; GPtrArray *items; };
typedef struct { GObjectClass parent_class; } GtkStringListClass;

static GType string_list_item_type (GListModel *) { return GTK_TYPE_STRING_OBJECT; }
static guint string_list_n_items (GListModel *m) { return GTK_STRING_LIST (m)->items->len; }
static gpointer string_list_get_item (GListModel *m, guint i)
{
  GPtrArray *a = GTK_STRING_LIST (m)->items;
  return i < a->len ? g_object_ref (g_ptr_array_index (a, i)) : nullptr;
}
static void string_list_model_init (GListModelInterface *iface)
{
  iface->get_item_type = string_list_item_type;
  iface->get_n_items = string_list_n_items;
  iface->get_item = string_list_get_item;
}

G_DEFINE_TYPE_WITH_CODE (GtkStringList, gtk_string_list, G_TYPE_OBJECT,
                         G_IMPLEMENT_INTERFACE (G_TYPE_LIST_MODEL, string_list_model_init))
static void gtk_string_list_init (GtkStringList *l) { l->items = g_ptr_array_new_with_free_func (g_object_unref); }
static void gtk_string_list_finalize (GObject *o)
{
  g_ptr_array_unref (GTK_STRING_LIST (o)->items);
  G_OBJECT_CLASS (gtk_string_list_parent_class)->finalize (o);
}
static void gtk_string_list_class_init (GtkStringListClass *klass) { G_OBJECT_CLASS (klass)->finalize = gtk_string_list_finalize; }

static void dropdown_rebuild (GtkWidget *w)
{
  auto *c = gtkqt_q<QComboBox> (w);
  auto *model = (GListModel *) g_object_get_data (G_OBJECT (w), "gtkqt-model");
  if (!c) return;
  QSignalBlocker block (c);
  int cur = c->currentIndex ();
  c->clear ();
  guint n = model ? g_list_model_get_n_items (model) : 0;
  for (guint i = 0; i < n; i++) {
    GObject *item = (GObject *) g_list_model_get_item (model, i);
    gchar *s = nullptr;
    if (GTK_IS_STRING_OBJECT (item)) s = g_strdup (GTK_STRING_OBJECT (item)->string);
    else if (g_object_class_find_property (G_OBJECT_GET_CLASS (item), "string")) g_object_get (item, "string", &s, nullptr);
    c->addItem (gtkqt_str (s));
    g_free (s);
    g_object_unref (item);
  }
  c->setCurrentIndex (n ? qBound (0, cur, (int) n - 1) : -1);
}

static QObject *dropdown_create (GtkWidget *w)
{
  auto *c = new QComboBox;
  gtkqt_connect (w, c, QOverload<int>::of (&QComboBox::currentIndexChanged), [] (GtkWidget *dw, int) {
    g_object_notify (G_OBJECT (dw), "selected");
    g_object_notify (G_OBJECT (dw), "selected-item");
  });
  return c;
}

G_DEFINE_TYPE (GtkDropDown, gtk_drop_down, GTK_TYPE_WIDGET)
static void gtk_drop_down_init (GtkDropDown *) {}
static void gtk_drop_down_class_init (GtkDropDownClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), dropdown_create);
  gtkqt_prop (klass, g_param_spec_uint ("selected", nullptr, nullptr, 0, G_MAXUINT, GTK_INVALID_LIST_POSITION, RW),
              [] (GObject *o, const GValue *v) { gtk_drop_down_set_selected (GTK_DROP_DOWN (o), g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, gtk_drop_down_get_selected (GTK_DROP_DOWN (o))); });
  gtkqt_prop (klass, g_param_spec_object ("selected-item", nullptr, nullptr, G_TYPE_OBJECT, G_PARAM_READABLE),
              nullptr, [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_drop_down_get_selected_item (GTK_DROP_DOWN (o))); });
  gtkqt_prop (klass, g_param_spec_object ("model", nullptr, nullptr, G_TYPE_LIST_MODEL, RW),
              [] (GObject *o, const GValue *v) {
                auto *m = (GListModel *) g_value_get_object (v);
                if (m) g_object_ref (m);
                g_object_set_data_full (o, "gtkqt-model", m, m ? g_object_unref : nullptr);
                if (m) g_signal_connect_object (m, "items-changed", G_CALLBACK (+[] (GListModel *, guint, guint, guint, gpointer w) { dropdown_rebuild ((GtkWidget *) w); }), o, (GConnectFlags) 0);
                dropdown_rebuild (GTK_WIDGET (o));
              },
              [] (GObject *o, GValue *v) { g_value_set_object (v, g_object_get_data (o, "gtkqt-model")); });
}

extern "C" {

GtkStringList *gtk_string_list_new (const char * const *strings)
{
  auto *l = (GtkStringList *) g_object_new (GTK_TYPE_STRING_LIST, nullptr);
  for (int i = 0; strings && strings[i]; i++) gtk_string_list_append (l, strings[i]);
  return l;
}

void gtk_string_list_append (GtkStringList *self, const char *string)
{
  auto *o = (GtkStringObject *) g_object_new (GTK_TYPE_STRING_OBJECT, nullptr);
  o->string = g_strdup (string);
  g_ptr_array_add (self->items, o);
  g_list_model_items_changed (G_LIST_MODEL (self), self->items->len - 1, 0, 1);
}

void gtk_string_list_remove (GtkStringList *self, guint position)
{
  if (position >= self->items->len) return;
  g_ptr_array_remove_index (self->items, position);
  g_list_model_items_changed (G_LIST_MODEL (self), position, 1, 0);
}

void gtk_string_list_splice (GtkStringList *self, guint position, guint n_removals, const char * const *additions)
{
  if (position > self->items->len) return;
  n_removals = MIN (n_removals, self->items->len - position);
  if (n_removals) g_ptr_array_remove_range (self->items, position, n_removals);
  guint n_add = 0;
  for (; additions && additions[n_add]; n_add++) {
    auto *o = (GtkStringObject *) g_object_new (GTK_TYPE_STRING_OBJECT, nullptr);
    o->string = g_strdup (additions[n_add]);
    g_ptr_array_insert (self->items, position + n_add, o);
  }
  if (n_removals || n_add) g_list_model_items_changed (G_LIST_MODEL (self), position, n_removals, n_add);
}

void gtk_string_list_take (GtkStringList *self, char *string)
{
  gtk_string_list_append (self, string);
  g_free (string);
}

guint gtk_string_list_find (GtkStringList *self, const char *string)
{
  for (guint i = 0; i < self->items->len; i++)
    if (g_strcmp0 (GTK_STRING_OBJECT (g_ptr_array_index (self->items, i))->string, string) == 0) return i;
  return G_MAXUINT;
}

const char *gtk_string_list_get_string (GtkStringList *self, guint position)
{
  return position < self->items->len ? GTK_STRING_OBJECT (g_ptr_array_index (self->items, position))->string : nullptr;
}

const char *gtk_string_object_get_string (GtkStringObject *self) { return self->string; }
GtkStringObject *gtk_string_object_new (const char *string)
{
  auto *o = (GtkStringObject *) g_object_new (GTK_TYPE_STRING_OBJECT, nullptr);
  o->string = g_strdup (string);
  return o;
}

GtkWidget *gtk_drop_down_new (GListModel *model, gpointer)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_DROP_DOWN, "model", model, nullptr);
  if (model) g_object_unref (model);   /* gtk_drop_down_new takes ownership */
  return w;
}

GtkWidget *gtk_drop_down_new_from_strings (const char * const *strings)
{
  return gtk_drop_down_new (G_LIST_MODEL (gtk_string_list_new (strings)), nullptr);
}

guint gtk_drop_down_get_selected (GtkDropDown *self)
{
  auto *c = gtkqt_q<QComboBox> (GTK_WIDGET (self));
  return c && c->currentIndex () >= 0 ? (guint) c->currentIndex () : GTK_INVALID_LIST_POSITION;
}

void gtk_drop_down_set_selected (GtkDropDown *self, guint position)
{
  if (auto *c = gtkqt_q<QComboBox> (GTK_WIDGET (self))) c->setCurrentIndex (position == GTK_INVALID_LIST_POSITION ? -1 : (int) position);
}

gpointer gtk_drop_down_get_selected_item (GtkDropDown *self)
{
  auto *model = (GListModel *) g_object_get_data (G_OBJECT (self), "gtkqt-model");
  guint i = gtk_drop_down_get_selected (self);
  if (!model || i == GTK_INVALID_LIST_POSITION) return nullptr;
  gpointer item = g_list_model_get_item (model, i);
  g_object_unref (item);   /* transfer none, as in GTK: the model keeps it alive */
  return item;
}

GListModel *gtk_drop_down_get_model (GtkDropDown *self) { return (GListModel *) g_object_get_data (G_OBJECT (self), "gtkqt-model"); }

} /* extern "C" */

/* ======================================================================
 * GtkImage, GtkSpinner
 * ====================================================================== */
static QObject *image_create (GtkWidget *)
{
  auto *l = new QLabel;
  l->setAlignment (Qt::AlignCenter);
  return l;
}

G_DEFINE_TYPE (GtkImage, gtk_image, GTK_TYPE_WIDGET)
static void gtk_image_init (GtkImage *i) { gtk_widget_set_has_window (GTK_WIDGET (i), FALSE); }
static void gtk_image_class_init (GtkImageClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), image_create);
  gtkqt_prop (klass, g_param_spec_string ("icon-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_image_set_from_icon_name (GTK_IMAGE (o), g_value_get_string (v), GTK_ICON_SIZE_BUTTON); }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("file", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_image_set_from_file (GTK_IMAGE (o), g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("stock", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_image_set_from_icon_name (GTK_IMAGE (o), g_value_get_string (v), GTK_ICON_SIZE_BUTTON); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("pixel-size", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { gtk_image_set_pixel_size (GTK_IMAGE (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("icon-size", nullptr, nullptr, gtk_icon_size_get_type (), GTK_ICON_SIZE_BUTTON, RW),
              [] (GObject *o, const GValue *v) {
                int px = gtkqt_icon_size_px ((GtkIconSize) g_value_get_enum (v));
                if (!g_object_get_data (o, "gtkqt-pixel-size")) gtk_image_set_pixel_size (GTK_IMAGE (o), px);
              }, nullptr);
}

/* a button showing the image (gtk_button_set_image) follows its changes */
static void image_owner_update (GtkImage *image)
{
  auto *button = (GtkWidget *) g_object_get_data (G_OBJECT (image), "gtkqt-image-button");
  auto *b = button ? gtkqt_q<QAbstractButton> (button) : nullptr;
  auto *l = gtkqt_q<QLabel> (GTK_WIDGET (image));
  if (!b || !l) return;
  QPixmap pm = l->pixmap (Qt::ReturnByValue);
  b->setIcon (pm.isNull () ? QIcon () : QIcon (pm));
  if (!pm.isNull ()) b->setIconSize (pm.size () / pm.devicePixelRatio ());
}

/* What the image shows, for the getters: GTK keeps one of these */
static void image_reset (GtkImage *image, GtkImageType type)
{
  GObject *o = G_OBJECT (image);
  g_object_set_data (o, "gtkqt-pixbuf", nullptr);
  g_object_set_data (o, "gtkqt-animation", nullptr);   /* stops its timer */
  g_object_set_data (o, "gtkqt-icon-name", nullptr);
  g_object_set_data (o, "gtkqt-surface", nullptr);
  g_object_set_data (o, "gtkqt-storage", GINT_TO_POINTER (type));
}

static void image_show_icon (GtkImage *image)
{
  auto *l = gtkqt_q<QLabel> (GTK_WIDGET (image));
  if (!l) return;
  const char *name = (const char *) g_object_get_data (G_OBJECT (image), "gtkqt-icon-name");
  int px = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (image), "gtkqt-pixel-size"));
  if (px <= 0) px = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (image), "gtkqt-icon-px"));
  if (px <= 0) px = 16;
  if (!name) return;
  QIcon icon = gtkqt_icon (name);
  /* an icon the theme lacks keeps its space, as GTK's missing-image does */
  if (icon.isNull ()) { l->clear (); l->setMinimumSize (px, px); }
  else l->setPixmap (icon.pixmap (px, px));
  image_owner_update (image);
}

/* the icon theme changed: a named or stock image looks its icon up again */
void gtkqt_image_reload_icon (GtkWidget *w)
{
  int st = gtk_image_get_storage_type (GTK_IMAGE (w));
  if (st == GTK_IMAGE_ICON_NAME || st == GTK_IMAGE_STOCK) image_show_icon (GTK_IMAGE (w));
}

extern "C" {
GtkWidget *gtk_image_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_IMAGE, nullptr); }

GtkWidget *gtk_image_new_from_file (const gchar *filename)
{
  GtkWidget *w = gtk_image_new ();
  gtk_image_set_from_file (GTK_IMAGE (w), filename);
  return w;
}

GtkWidget *gtk_image_new_from_icon_name (const gchar *icon_name, GtkIconSize size)
{
  GtkWidget *w = gtk_image_new ();
  gtk_image_set_from_icon_name (GTK_IMAGE (w), icon_name, size);
  return w;
}

GtkWidget *gtk_image_new_from_stock (const gchar *stock_id, GtkIconSize size)
{
  GtkWidget *w = gtk_image_new ();
  gtk_image_set_from_stock (GTK_IMAGE (w), stock_id, size);
  return w;
}

/* a cairo image surface: shown through a pixbuf of it */
GtkWidget *gtk_image_new_from_surface (cairo_surface_t *surface)
{
  GtkWidget *w = gtk_image_new ();
  gtk_image_set_from_surface (GTK_IMAGE (w), surface);
  return w;
}

GtkWidget *gtk_image_new_from_pixbuf (GdkPixbuf *pixbuf)
{
  GtkWidget *w = gtk_image_new ();
  gtk_image_set_from_pixbuf (GTK_IMAGE (w), pixbuf);
  return w;
}

/* a file is a pixbuf or, with several frames, an animation */
void gtk_image_set_from_file (GtkImage *image, const gchar *filename)
{
  auto *l = gtkqt_q<QLabel> (GTK_WIDGET (image));
  if (!l) return;
  GdkPixbufAnimation *a = filename ? gdk_pixbuf_animation_new_from_file (filename, nullptr) : nullptr;
  if (!a) {
    /* GTK's missing image */
    image_reset (image, GTK_IMAGE_EMPTY);
    l->setPixmap (QApplication::style ()->standardIcon (QStyle::SP_MessageBoxWarning).pixmap (16, 16));
    return;
  }
  if (gdk_pixbuf_animation_is_static_image (a)) gtk_image_set_from_pixbuf (image, gdk_pixbuf_animation_get_static_image (a));
  else gtk_image_set_from_animation (image, a);
  g_object_unref (a);
}

void gtk_image_set_from_icon_name (GtkImage *image, const gchar *icon_name, GtkIconSize size)
{
  image_reset (image, GTK_IMAGE_ICON_NAME);
  g_object_set_data (G_OBJECT (image), "gtkqt-icon-size", GINT_TO_POINTER (size));
  g_object_set_data_full (G_OBJECT (image), "gtkqt-icon-name", g_strdup (icon_name), g_free);
  g_object_set_data (G_OBJECT (image), "gtkqt-icon-px", GINT_TO_POINTER (gtkqt_icon_size_px (size)));
  image_show_icon (image);
}

void gtk_image_set_from_pixbuf (GtkImage *image, GdkPixbuf *pixbuf)
{
  image_reset (image, pixbuf ? GTK_IMAGE_PIXBUF : GTK_IMAGE_EMPTY);
  if (pixbuf) g_object_set_data_full (G_OBJECT (image), "gtkqt-pixbuf", g_object_ref (pixbuf), g_object_unref);
  if (auto *l = gtkqt_q<QLabel> (GTK_WIDGET (image))) {
    if (pixbuf) l->setPixmap (QPixmap::fromImage (gtkqt_pixbuf_image (pixbuf)));
    else l->clear ();
  }
  image_owner_update (image);
}

/* a surface keeps its device scale: a 2x surface shows at half its pixels */
void gtk_image_set_from_surface (GtkImage *image, cairo_surface_t *surface)
{
  GdkPixbuf *pb = nullptr;
  double sx = 1, sy = 1;
  if (surface) {
    cairo_surface_get_device_scale (surface, &sx, &sy);
    double x1, y1, x2, y2;
    cairo_t *cr = cairo_create (surface);
    cairo_clip_extents (cr, &x1, &y1, &x2, &y2);
    cairo_destroy (cr);
    pb = gdk_pixbuf_get_from_surface (surface, 0, 0, (int) std::lround ((x2 - x1) * sx), (int) std::lround ((y2 - y1) * sy));
  }
  gtk_image_set_from_pixbuf (image, pb);
  if (pb) {
    image_reset (image, GTK_IMAGE_SURFACE);
    g_object_set_data_full (G_OBJECT (image), "gtkqt-pixbuf", pb, g_object_unref);
    cairo_surface_reference (surface);
    g_object_set_data_full (G_OBJECT (image), "gtkqt-surface", surface, (GDestroyNotify) cairo_surface_destroy);
    if (auto *l = gtkqt_q<QLabel> (GTK_WIDGET (image))) {
      QPixmap px = QPixmap::fromImage (gtkqt_pixbuf_image (pb));
      px.setDevicePixelRatio (sx);
      l->setPixmap (px);
    }
    image_owner_update (image);
  }
}

/* an animation plays: the iterator says which frame and for how long */
struct ImageAnimation {
  GdkPixbufAnimation *anim;
  GdkPixbufAnimationIter *iter;
  QTimer *timer;
  ~ImageAnimation () { delete timer; g_object_unref (iter); g_object_unref (anim); }
};

static void image_animation_step (GtkImage *image, ImageAnimation *ia)
{
  auto *l = gtkqt_q<QLabel> (GTK_WIDGET (image));
  if (!l) return;
  l->setPixmap (QPixmap::fromImage (gtkqt_pixbuf_image (gdk_pixbuf_animation_iter_get_pixbuf (ia->iter))));
  int delay = gdk_pixbuf_animation_iter_get_delay_time (ia->iter);
  if (delay >= 0) ia->timer->start (qMax (20, delay));
}

void gtk_image_set_from_animation (GtkImage *image, GdkPixbufAnimation *animation)
{
  image_reset (image, animation ? GTK_IMAGE_ANIMATION : GTK_IMAGE_EMPTY);
  if (!animation) { gtk_image_clear (image); return; }
  auto *ia = new ImageAnimation { (GdkPixbufAnimation *) g_object_ref (animation), gdk_pixbuf_animation_get_iter (animation, nullptr), new QTimer };
  ia->timer->setSingleShot (true);
  QObject::connect (ia->timer, &QTimer::timeout, ia->timer, [image, ia] {
    gdk_pixbuf_animation_iter_advance (ia->iter, nullptr);
    image_animation_step (image, ia);
  });
  g_object_set_data_full (G_OBJECT (image), "gtkqt-animation", ia, [] (gpointer p) { delete static_cast<ImageAnimation *> (p); });
  image_animation_step (image, ia);
}

GtkWidget *gtk_image_new_from_animation (GdkPixbufAnimation *animation)
{
  GtkWidget *w = gtk_image_new ();
  gtk_image_set_from_animation (GTK_IMAGE (w), animation);
  return w;
}

GdkPixbufAnimation *gtk_image_get_animation (GtkImage *image)
{
  auto *ia = static_cast<ImageAnimation *> (g_object_get_data (G_OBJECT (image), "gtkqt-animation"));
  return ia ? ia->anim : nullptr;
}

GdkPixbuf *gtk_image_get_pixbuf (GtkImage *image) { return (GdkPixbuf *) g_object_get_data (G_OBJECT (image), "gtkqt-pixbuf"); }

GtkImageType gtk_image_get_storage_type (GtkImage *image)
{
  return (GtkImageType) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (image), "gtkqt-storage"));
}

void gtk_image_set_from_stock (GtkImage *image, const gchar *stock_id, GtkIconSize size)
{
  gtk_image_set_from_icon_name (image, stock_id, size);
  g_object_set_data (G_OBJECT (image), "gtkqt-storage", GINT_TO_POINTER (GTK_IMAGE_STOCK));
}

void gtk_image_get_stock (GtkImage *image, gchar **stock_id, GtkIconSize *size)
{
  bool stock = gtk_image_get_storage_type (image) == GTK_IMAGE_STOCK;
  if (stock_id) *stock_id = stock ? (gchar *) g_object_get_data (G_OBJECT (image), "gtkqt-icon-name") : nullptr;
  if (size) *size = (GtkIconSize) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (image), "gtkqt-icon-size"));
}

void gtk_image_get_icon_name (GtkImage *image, const gchar **icon_name, GtkIconSize *size)
{
  bool named = gtk_image_get_storage_type (image) == GTK_IMAGE_ICON_NAME;
  if (icon_name) *icon_name = named ? (const gchar *) g_object_get_data (G_OBJECT (image), "gtkqt-icon-name") : nullptr;
  if (size) *size = (GtkIconSize) GPOINTER_TO_INT (g_object_get_data (G_OBJECT (image), "gtkqt-icon-size"));
}

gint gtk_image_get_pixel_size (GtkImage *image)
{
  gpointer p = g_object_get_data (G_OBJECT (image), "gtkqt-pixel-size");
  return p ? GPOINTER_TO_INT (p) : -1;
}

/* GIcon: a themed icon by its names, a file icon by its file */
void gtk_image_set_from_gicon (GtkImage *image, GIcon *icon, GtkIconSize size)
{
  if (G_IS_THEMED_ICON (icon)) {
    const gchar *const *names = g_themed_icon_get_names (G_THEMED_ICON (icon));
    for (int i = 0; names && names[i]; i++)
      if (!gtkqt_icon (names[i]).isNull () || !names[i + 1]) { gtk_image_set_from_icon_name (image, names[i], size); break; }
  } else if (G_IS_FILE_ICON (icon)) {
    gchar *path = g_file_get_path (g_file_icon_get_file (G_FILE_ICON (icon)));
    gtk_image_set_from_file (image, path);
    g_free (path);
  } else if (GDK_IS_PIXBUF (icon)) {
    gtk_image_set_from_pixbuf (image, GDK_PIXBUF (icon));
  }
}

GtkWidget *gtk_image_new_from_gicon (GIcon *icon, GtkIconSize size)
{
  GtkWidget *w = gtk_image_new ();
  gtk_image_set_from_gicon (GTK_IMAGE (w), icon, size);
  return w;
}

void gtk_image_set_from_resource (GtkImage *image, const gchar *resource_path)
{
  GdkPixbufAnimation *a = resource_path ? gdk_pixbuf_animation_new_from_resource (resource_path, nullptr) : nullptr;
  if (!a) { gtk_image_set_from_pixbuf (image, nullptr); return; }
  if (gdk_pixbuf_animation_is_static_image (a)) gtk_image_set_from_pixbuf (image, gdk_pixbuf_animation_get_static_image (a));
  else gtk_image_set_from_animation (image, a);
  g_object_unref (a);
}

GtkWidget *gtk_image_new_from_resource (const gchar *resource_path)
{
  GtkWidget *w = gtk_image_new ();
  gtk_image_set_from_resource (GTK_IMAGE (w), resource_path);
  return w;
}

void gtk_image_set_pixel_size (GtkImage *image, gint pixel_size)
{
  g_object_set_data (G_OBJECT (image), "gtkqt-pixel-size", GINT_TO_POINTER (pixel_size));
  image_show_icon (image);
}

void gtk_image_clear (GtkImage *image)
{
  image_reset (image, GTK_IMAGE_EMPTY);
  if (auto *l = gtkqt_q<QLabel> (GTK_WIDGET (image))) l->clear ();
}
GtkWidget *gtk_picture_new_for_filename (const char *filename) { return gtk_image_new_from_file (filename); }
}

/* GTK's spinner: a ring of fading dots turning while it spins; when
 * stopped it draws nothing */
namespace {
class GtkQtSpinner : public QWidget {
public:
  bool spinning = false;
  int step = 0;
  QTimer timer;
  GtkQtSpinner ()
  {
    timer.setInterval (80);
    QObject::connect (&timer, &QTimer::timeout, this, [this] { step = (step + 1) % 12; update (dots_rect ()); });
  }
  /* it turns only while spinning and on screen, as GTK's */
  void sync_timer ()
  {
    if (spinning && isVisible ()) { if (!timer.isActive ()) timer.start (); }
    else timer.stop ();
  }
  void set_spinning (bool on)
  {
    spinning = on;
    sync_timer ();
    update ();
  }
  /* only the dots repaint, not the whole allocation */
  QRect dots_rect () const
  {
    int d = qMin (width (), height ());
    return QRect ((width () - d) / 2, (height () - d) / 2, d, d);
  }
  void showEvent (QShowEvent *e) override { QWidget::showEvent (e); sync_timer (); }
  void hideEvent (QHideEvent *e) override { QWidget::hideEvent (e); sync_timer (); }
  QSize sizeHint () const override { return QSize (16, 16); }
  QSize minimumSizeHint () const override { return QSize (16, 16); }
protected:
  void paintEvent (QPaintEvent *) override
  {
    if (!spinning) return;
    QPainter p (this);
    p.setRenderHint (QPainter::Antialiasing);
    qreal r = qMin (width (), height ()) / 2.0;
    p.translate (width () / 2.0, height () / 2.0);
    QColor c = palette ().color (QPalette::WindowText);
    for (int i = 0; i < 12; i++) {
      QColor dot = c;
      dot.setAlphaF (0.15 + 0.85 * ((i + 12 - step) % 12) / 11.0);
      p.save ();
      p.rotate (i * 30.0);
      p.setPen (Qt::NoPen);
      p.setBrush (dot);
      p.drawEllipse (QPointF (0, -r * 0.7), r * 0.14, r * 0.14);
      p.restore ();
    }
  }
};
}

static QObject *spinner_create (GtkWidget *) { return new GtkQtSpinner; }

G_DEFINE_TYPE (GtkSpinner, gtk_spinner, GTK_TYPE_WIDGET)
static void gtk_spinner_init (GtkSpinner *s) { gtk_widget_set_has_window (GTK_WIDGET (s), FALSE); }
static void gtk_spinner_class_init (GtkSpinnerClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), spinner_create);
  gtkqt_prop (klass, g_param_spec_boolean ("spinning", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_spinner_set_spinning (GTK_SPINNER (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_spinner_get_spinning (GTK_SPINNER (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("active", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_spinner_set_spinning (GTK_SPINNER (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_spinner_get_spinning (GTK_SPINNER (o))); });
}

extern "C" {
GtkWidget *gtk_spinner_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_SPINNER, nullptr); }
void gtk_spinner_set_spinning (GtkSpinner *spinner, gboolean spinning)
{
  if (auto *sp = dynamic_cast<GtkQtSpinner *> (gtkqt_qw (GTK_WIDGET (spinner)))) sp->set_spinning (spinning);
}
gboolean gtk_spinner_get_spinning (GtkSpinner *spinner)
{
  auto *sp = dynamic_cast<GtkQtSpinner *> (gtkqt_qw (GTK_WIDGET (spinner)));
  return sp && sp->spinning;
}
void gtk_spinner_start (GtkSpinner *spinner) { gtk_spinner_set_spinning (spinner, TRUE); }
void gtk_spinner_stop (GtkSpinner *spinner) { gtk_spinner_set_spinning (spinner, FALSE); }
}

/* ======================================================================
 * GtkArrow
 * ====================================================================== */
namespace {
class GtkQtArrow : public QWidget {
public:
  GtkArrowType type = GTK_ARROW_RIGHT;
  QSize sizeHint () const override { int s = style ()->pixelMetric (QStyle::PM_MenuButtonIndicator, nullptr, this); return QSize (s + 4, s + 4); }
  QSize minimumSizeHint () const override { return QSize (8, 8); }
protected:
  void paintEvent (QPaintEvent *) override
  {
    if (type == GTK_ARROW_NONE) return;
    static const QStyle::PrimitiveElement pe[] = { QStyle::PE_IndicatorArrowUp, QStyle::PE_IndicatorArrowDown,
                                                   QStyle::PE_IndicatorArrowLeft, QStyle::PE_IndicatorArrowRight };
    QStyleOption opt;
    opt.initFrom (this);
    int s = qMin (width (), height ());
    opt.rect = QRect ((width () - s) / 2, (height () - s) / 2, s, s);
    QPainter p (this);
    style ()->drawPrimitive (pe[type], &opt, &p, this);
  }
};
}

static QObject *arrow_create (GtkWidget *) { return new GtkQtArrow; }

G_DEFINE_TYPE (GtkArrow, gtk_arrow, GTK_TYPE_WIDGET)
static void gtk_arrow_init (GtkArrow *a) { gtk_widget_set_has_window (GTK_WIDGET (a), FALSE); a->arrow_type = GTK_ARROW_RIGHT; a->shadow_type = GTK_SHADOW_OUT; }
static void gtk_arrow_class_init (GtkArrowClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), arrow_create);
  gtkqt_prop (klass, g_param_spec_enum ("arrow-type", nullptr, nullptr, gtk_arrow_type_get_type (), GTK_ARROW_RIGHT, RW),
              [] (GObject *o, const GValue *v) { gtk_arrow_set (GTK_ARROW (o), (GtkArrowType) g_value_get_enum (v), GTK_ARROW (o)->shadow_type); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, GTK_ARROW (o)->arrow_type); });
  gtkqt_prop (klass, g_param_spec_enum ("shadow-type", nullptr, nullptr, gtk_shadow_type_get_type (), GTK_SHADOW_OUT, RW),
              [] (GObject *o, const GValue *v) { GTK_ARROW (o)->shadow_type = (GtkShadowType) g_value_get_enum (v); }, nullptr);
}

extern "C" {
GtkWidget *gtk_arrow_new (GtkArrowType arrow_type, GtkShadowType shadow_type)
{
  auto *w = (GtkWidget *) g_object_new (GTK_TYPE_ARROW, nullptr);
  gtk_arrow_set (GTK_ARROW (w), arrow_type, shadow_type);
  return w;
}
void gtk_arrow_set (GtkArrow *arrow, GtkArrowType arrow_type, GtkShadowType shadow_type)
{
  arrow->arrow_type = arrow_type;
  arrow->shadow_type = shadow_type;
  if (auto *q = dynamic_cast<GtkQtArrow *> (gtkqt_qw (GTK_WIDGET (arrow)))) { q->type = arrow_type; q->update (); }
}
} /* extern "C" */

/* ======================================================================
 * GtkScaleButton / GtkVolumeButton: a button showing an icon for the
 * value; clicking pops up a vertical slider with + and - buttons, the
 * wheel over the button steps the value
 * ====================================================================== */
struct ScaleData {
  GtkAdjustment *adj = nullptr;
  gulong h_changed = 0, h_value = 0;
  QStringList icons;
  GtkIconSize size = GTK_ICON_SIZE_SMALL_TOOLBAR;
  bool syncing = false, volume = false, symbolic = false;
  QPointer<QFrame> popup;
  QPointer<QSlider> slider;
  GtkWidget *plus = nullptr, *minus = nullptr;
};
static ScaleData *scale_data (GtkWidget *w)
{
  auto *d = static_cast<ScaleData *> (g_object_get_data (G_OBJECT (w), "gtkqt-scale-button"));
  if (!d) {
    d = new ScaleData;
    g_object_set_data_full (G_OBJECT (w), "gtkqt-scale-button", d, [] (gpointer p) {
      auto *d = static_cast<ScaleData *> (p);
      if (d->adj) {
        g_signal_handler_disconnect (d->adj, d->h_changed);
        g_signal_handler_disconnect (d->adj, d->h_value);
        g_object_unref (d->adj);
      }
      if (d->popup) delete d->popup;
      delete d;
    });
  }
  return d;
}
static const int scale_steps = 1000;

class GtkQtScaleButton : public QToolButton {
public:
  GtkWidget *owner = nullptr;
protected:
  void wheelEvent (QWheelEvent *e) override
  {
    ScaleData *d = scale_data (owner);
    int dy = e->angleDelta ().y () ? e->angleDelta ().y () : e->angleDelta ().x ();
    if (!d->adj || !dy) return;
    GtkQtEmitGuard guard;
    double step = d->adj->step_increment > 0 ? d->adj->step_increment : (d->adj->upper - d->adj->lower) / 20;
    gtk_adjustment_set_value (d->adj, d->adj->value + (dy > 0 ? step : -step));
    e->accept ();
  }
};

/* the icon for the value, as GTK picks it: [0] at the lowest, [1] at the
 * highest, the rest spread over the values between; two icons split the
 * range in half */
static void scale_update (GtkWidget *w)
{
  ScaleData *d = scale_data (w);
  auto *b = gtkqt_q<QToolButton> (w);
  if (!b || !d->adj) return;
  double lo = d->adj->lower, hi = d->adj->upper - d->adj->page_size, v = d->adj->value;
  double f = hi > lo ? (v - lo) / (hi - lo) : 0;
  QString name;
  int n = d->icons.size ();
  if (n == 1) name = d->icons[0];
  else if (n == 2) name = f < 0.5 ? d->icons[0] : d->icons[1];
  else if (n > 2) {
    if (v <= lo) name = d->icons[0];
    else if (v >= hi) name = d->icons[1];
    else name = d->icons[qBound (2, 2 + int (f * (n - 2)), n - 1)];
  }
  if (!name.isEmpty ()) {
    QByteArray n8 = (d->symbolic && !name.endsWith ("-symbolic") ? name + "-symbolic" : name).toUtf8 ();
    QIcon icon = gtkqt_icon (n8.constData ());
    if (icon.isNull ()) icon = gtkqt_icon (name.toUtf8 ().constData ());
    b->setIcon (icon);
  }
  int px = gtkqt_icon_size_px (d->size);
  b->setIconSize (QSize (px, px));
  if (d->volume) {
    int pct = qRound (f * 100);
    b->setToolTip (pct <= 0 ? QObject::tr ("Muted") : pct >= 100 ? QObject::tr ("Full Volume") : QStringLiteral ("%1 %").arg (pct));
  }
  if (d->slider) {
    d->syncing = true;
    d->slider->setValue (qRound (f * scale_steps));
    d->syncing = false;
  }
}

static void scale_value_cb (GtkAdjustment *a, gpointer w)
{
  scale_update ((GtkWidget *) w);
  g_signal_emit_by_name (w, "value-changed", gtk_adjustment_get_value (a));
  g_object_notify (G_OBJECT (w), "value");
}
static void scale_changed_cb (GtkAdjustment *, gpointer w) { scale_update ((GtkWidget *) w); }

static void scale_popup (GtkWidget *w)
{
  ScaleData *d = scale_data (w);
  auto *b = gtkqt_q<QToolButton> (w);
  if (!b || !d->adj) return;
  if (!d->popup) {
    auto *f = new QFrame (b, Qt::Popup);
    f->setFrameShape (QFrame::StyledPanel);
    auto *l = new QVBoxLayout (f);
    l->setContentsMargins (4, 4, 4, 4);
    l->setSpacing (2);
    auto make = [&] (const char *icon, const char *text, double dir) {
      auto *tb = new QToolButton (f);
      QIcon i = gtkqt_icon (icon);
      if (i.isNull ()) tb->setText (QString::fromLatin1 (text)); else tb->setIcon (i);
      tb->setAutoRaise (true);
      tb->setAutoRepeat (true);
      QObject::connect (tb, &QToolButton::clicked, tb, [w, dir] {
        GtkQtEmitGuard guard;
        ScaleData *d = scale_data (w);
        if (!d->adj) return;
        double step = d->adj->page_increment > 0 ? d->adj->page_increment : d->adj->step_increment;
        gtk_adjustment_set_value (d->adj, d->adj->value + dir * step);
      });
      l->addWidget (tb, 0, Qt::AlignHCenter);
      return tb;
    };
    make ("list-add", "+", 1);
    auto *s = new QSlider (Qt::Vertical, f);
    s->setRange (0, scale_steps);
    s->setMinimumHeight (120);
    QObject::connect (s, &QSlider::valueChanged, s, [w] (int v) {
      ScaleData *d = scale_data (w);
      if (d->syncing || !d->adj) return;
      GtkQtEmitGuard guard;
      double lo = d->adj->lower, hi = d->adj->upper - d->adj->page_size;
      gtk_adjustment_set_value (d->adj, lo + (hi - lo) * v / scale_steps);
    });
    l->addWidget (s, 1, Qt::AlignHCenter);
    make ("list-remove", "-", -1);
    d->popup = f;
    d->slider = s;
    QObject::connect (f, &QObject::destroyed, f, [] {});
  }
  scale_update (w);
  QFrame *f = d->popup;
  f->adjustSize ();
  QPoint at = b->mapToGlobal (QPoint (b->width () / 2 - f->width () / 2, b->height ()));
  if (QScreen *sc = b->screen ()) {
    QRect a = sc->availableGeometry ();
    if (at.y () + f->height () > a.bottom ()) at.setY (b->mapToGlobal (QPoint (0, 0)).y () - f->height ());
    at.setX (qBound (a.left (), at.x (), a.right () - f->width ()));
  }
  f->move (at);
  g_signal_emit_by_name (w, "popup");
  f->show ();
  d->slider->setFocus ();
}

static QObject *scale_button_create (GtkWidget *w)
{
  auto *b = new GtkQtScaleButton;
  b->owner = w;
  b->setAutoRaise (false);
  b->setToolButtonStyle (Qt::ToolButtonIconOnly);
  gtkqt_connect (w, b, &QToolButton::clicked, [] (GtkWidget *sw, bool) { scale_popup (sw); });
  return b;
}

G_DEFINE_TYPE (GtkScaleButton, gtk_scale_button, GTK_TYPE_BUTTON)
G_DEFINE_TYPE (GtkVolumeButton, gtk_volume_button, gtk_scale_button_get_type ())
static void gtk_scale_button_init (GtkScaleButton *) {}
static void gtk_scale_button_class_init (GtkScaleButtonClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), scale_button_create);
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("value-changed", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkScaleButtonClass, value_changed), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 1, G_TYPE_DOUBLE);
  g_signal_new ("popup", t, (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION), 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("popdown", t, (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION), 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_double ("value", nullptr, nullptr, -G_MAXDOUBLE, G_MAXDOUBLE, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_scale_button_set_value ((GtkScaleButton *) o, g_value_get_double (v)); },
              [] (GObject *o, GValue *v) { g_value_set_double (v, gtk_scale_button_get_value ((GtkScaleButton *) o)); });
  gtkqt_prop (klass, g_param_spec_enum ("size", nullptr, nullptr, gtk_icon_size_get_type (), GTK_ICON_SIZE_SMALL_TOOLBAR, RW),
              [] (GObject *o, const GValue *v) {
                scale_data (GTK_WIDGET (o))->size = (GtkIconSize) g_value_get_enum (v);
                scale_update (GTK_WIDGET (o));
              },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, scale_data (GTK_WIDGET (o))->size); });
  gtkqt_prop (klass, g_param_spec_object ("adjustment", nullptr, nullptr, GTK_TYPE_ADJUSTMENT, RW),
              [] (GObject *o, const GValue *v) { gtk_scale_button_set_adjustment ((GtkScaleButton *) o, (GtkAdjustment *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_scale_button_get_adjustment ((GtkScaleButton *) o)); });
  gtkqt_prop (klass, g_param_spec_boxed ("icons", nullptr, nullptr, G_TYPE_STRV, RW),
              [] (GObject *o, const GValue *v) { gtk_scale_button_set_icons ((GtkScaleButton *) o, (const gchar **) g_value_get_boxed (v)); },
              [] (GObject *o, GValue *v) {
                ScaleData *d = scale_data (GTK_WIDGET (o));
                auto **sv = g_new0 (gchar *, d->icons.size () + 1);
                for (int i = 0; i < d->icons.size (); i++) sv[i] = g_strdup (d->icons[i].toUtf8 ().constData ());
                g_value_take_boxed (v, sv);
              });
}
static void gtk_volume_button_init (GtkVolumeButton *) {}
static void gtk_volume_button_class_init (GtkVolumeButtonClass *klass)
{
  gtkqt_prop (klass, g_param_spec_boolean ("use-symbolic", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) {
                scale_data (GTK_WIDGET (o))->symbolic = g_value_get_boolean (v);
                scale_update (GTK_WIDGET (o));
              },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, scale_data (GTK_WIDGET (o))->symbolic); });
}

extern "C" {
GtkWidget *gtk_scale_button_new (GtkIconSize size, gdouble min, gdouble max, gdouble step, const gchar **icons)
{
  GtkWidget *w = (GtkWidget *) g_object_new (gtk_scale_button_get_type (), nullptr);
  scale_data (w)->size = size;
  gtk_scale_button_set_adjustment ((GtkScaleButton *) w, gtk_adjustment_new (min, min, max, step, 10 * step, 0));
  gtk_scale_button_set_icons ((GtkScaleButton *) w, icons);
  return w;
}
GtkWidget *gtk_volume_button_new (void)
{
  static const gchar *icons[] = { "audio-volume-muted", "audio-volume-high", "audio-volume-low", "audio-volume-medium", nullptr };
  GtkWidget *w = (GtkWidget *) g_object_new (gtk_volume_button_get_type (), nullptr);
  ScaleData *d = scale_data (w);
  d->volume = true;
  d->symbolic = TRUE;
  gtk_scale_button_set_adjustment ((GtkScaleButton *) w, gtk_adjustment_new (0, 0, 1, 0.02, 0.2, 0));
  gtk_scale_button_set_icons ((GtkScaleButton *) w, icons);
  return w;
}
void gtk_scale_button_set_adjustment (GtkScaleButton *button, GtkAdjustment *adjustment)
{
  GtkWidget *w = GTK_WIDGET (button);
  ScaleData *d = scale_data (w);
  if (d->adj == adjustment) return;
  if (d->adj) {
    g_signal_handler_disconnect (d->adj, d->h_changed);
    g_signal_handler_disconnect (d->adj, d->h_value);
    g_object_unref (d->adj);
  }
  d->adj = adjustment;
  if (adjustment) {
    g_object_ref_sink (adjustment);
    d->h_changed = g_signal_connect (adjustment, "changed", G_CALLBACK (scale_changed_cb), w);
    d->h_value = g_signal_connect (adjustment, "value-changed", G_CALLBACK (scale_value_cb), w);
  }
  scale_update (w);
  g_object_notify (G_OBJECT (button), "adjustment");
}
GtkAdjustment *gtk_scale_button_get_adjustment (GtkScaleButton *button) { return scale_data (GTK_WIDGET (button))->adj; }
void gtk_scale_button_set_value (GtkScaleButton *button, gdouble value)
{
  ScaleData *d = scale_data (GTK_WIDGET (button));
  if (d->adj) gtk_adjustment_set_value (d->adj, value);
}
gdouble gtk_scale_button_get_value (GtkScaleButton *button)
{
  ScaleData *d = scale_data (GTK_WIDGET (button));
  return d->adj ? gtk_adjustment_get_value (d->adj) : 0;
}
void gtk_scale_button_set_icons (GtkScaleButton *button, const gchar **icons)
{
  ScaleData *d = scale_data (GTK_WIDGET (button));
  d->icons.clear ();
  for (int i = 0; icons && icons[i]; i++) d->icons << QString::fromUtf8 (icons[i]);
  scale_update (GTK_WIDGET (button));
}
GtkWidget *gtk_scale_button_get_popup (GtkScaleButton *button)
{
  /* the popup is Qt's own frame; programs get the button */
  return GTK_WIDGET (button);
}
GtkWidget *gtk_scale_button_get_plus_button (GtkScaleButton *button) { return scale_data (GTK_WIDGET (button))->plus; }
GtkWidget *gtk_scale_button_get_minus_button (GtkScaleButton *button) { return scale_data (GTK_WIDGET (button))->minus; }
} /* extern "C" */

extern "C" {
/* the text's length in bytes (UTF-8) */
gsize gtk_entry_buffer_get_bytes (GtkEntryBuffer *buffer)
{
  const char *t = gtk_entry_buffer_get_text (buffer);
  return t ? strlen (t) : 0;
}
}

/* ======================================================================
 * GtkAccelLabel: a label showing an accelerator at its right, dimmed
 * ====================================================================== */
struct _GtkAccelLabel { GtkLabel parent_instance; guint key; GdkModifierType mods; GClosure *closure; GtkWidget *accel_widget; };
G_DEFINE_TYPE (GtkAccelLabel, gtk_accel_label, GTK_TYPE_LABEL)
static void gtk_accel_label_init (GtkAccelLabel *) {}
static void accel_label_show (GtkAccelLabel *l)
{
  if (auto *ql = dynamic_cast<GtkQtLabel *> (gtkqt_qw (GTK_WIDGET (l)))) {
    QString a;
    if (l->key) {
      gchar *s = gtk_accelerator_get_label (l->key, l->mods);
      a = gtkqt_str (s);
      g_free (s);
    } else if (l->accel_widget && GTK_IS_MENU_ITEM (l->accel_widget)) {
      if (auto *act = gtkqt_q<QAction> (l->accel_widget)) a = act->shortcut ().toString (QKeySequence::NativeText);
    }
    ql->accel = a;
    ql->updateGeometry ();
    ql->update ();
  }
}
static void gtk_accel_label_class_init (GtkAccelLabelClass *klass)
{
  /* the words GTK shows accelerators with (programs read them) */
  klass->signal_quote1 = g_strdup ("<:");
  klass->signal_quote2 = g_strdup (":>");
  klass->mod_name_shift = g_strdup ("Shift");
  klass->mod_name_control = g_strdup ("Ctrl");
  klass->mod_name_alt = g_strdup ("Alt");
  klass->mod_separator = g_strdup ("+");
  gtkqt_prop (klass, g_param_spec_object ("accel-widget", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_accel_label_set_accel_widget (GTK_ACCEL_LABEL (o), (GtkWidget *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, GTK_ACCEL_LABEL (o)->accel_widget); });
}
extern "C" {
GtkWidget *gtk_accel_label_new (const gchar *string)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_ACCEL_LABEL, nullptr);
  gtk_label_set_text (GTK_LABEL (w), string);
  gtk_label_set_xalign (GTK_LABEL (w), 0.0);
  return w;
}
void gtk_accel_label_set_accel (GtkAccelLabel *l, guint key, GdkModifierType mods)
{
  l->key = key;
  l->mods = mods;
  accel_label_show (l);
}
void gtk_accel_label_get_accel (GtkAccelLabel *l, guint *key, GdkModifierType *mods)
{
  if (key) *key = l->key;
  if (mods) *mods = l->mods;
}
void gtk_accel_label_set_accel_widget (GtkAccelLabel *l, GtkWidget *w)
{
  l->accel_widget = w;
  accel_label_show (l);
}
GtkWidget *gtk_accel_label_get_accel_widget (GtkAccelLabel *l) { return l->accel_widget; }
void gtk_accel_label_set_accel_closure (GtkAccelLabel *l, GClosure *closure) { l->closure = closure; accel_label_show (l); }
guint gtk_accel_label_get_accel_width (GtkAccelLabel *l)
{
  auto *ql = dynamic_cast<GtkQtLabel *> (gtkqt_qw (GTK_WIDGET (l)));
  return ql ? ql->accel_width () : 0;
}
gboolean gtk_accel_label_refetch (GtkAccelLabel *l) { accel_label_show (l); return FALSE; }

GtkWidget *gtk_button_get_image (GtkButton *button) { return (GtkWidget *) g_object_get_data (G_OBJECT (button), "gtkqt-image"); }

/* the cursor goes where it was; the text is not selected */
void gtk_entry_grab_focus_without_selecting (GtkEntry *entry)
{
  auto *le = gtkqt_inner<QLineEdit> (GTK_WIDGET (entry));
  if (!le) { gtk_widget_grab_focus (GTK_WIDGET (entry)); return; }
  int pos = le->cursorPosition ();
  le->setFocus (Qt::OtherFocusReason);
  le->deselect ();
  le->setCursorPosition (pos);
}
}
