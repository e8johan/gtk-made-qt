/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GtkTextBuffer (a QTextDocument), GtkTextIter, GtkTextMark, GtkTextTag and
 * GtkTextView (a QTextEdit). Like GTK, one buffer can be shown by several
 * views.
 *
 * Iterators and marks hold QTextDocument (UTF-16) positions; the offsets
 * the API takes and gives are GTK's, in characters: a character outside
 * the Basic Multilingual Plane is two UTF-16 units but one GTK character.
 * u2c/c2u convert, through where the buffer's surrogate pairs are.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <QtWidgets>
#include <QTextDocument>
#include <QTextCursor>
#include <QTextBlock>
#include <algorithm>
#include <vector>

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

/* ======================================================================
 * GtkTextMark / GtkTextTag
 * ====================================================================== */
/* a mark's place: GTK keeps its segment pointer in the public struct
 * (marks are subclassed: GtkSourceMark) */
struct MarkData { GtkTextBuffer *buffer = nullptr; gchar *name = nullptr; gint offset = 0; gboolean left_gravity = FALSE; };
static MarkData *mk (GtkTextMark *m) { return static_cast<MarkData *> (m->segment); }
G_DEFINE_TYPE (GtkTextMark, gtk_text_mark, G_TYPE_OBJECT)
static void gtk_text_mark_init (GtkTextMark *m) { m->segment = new MarkData; }
static void gtk_text_mark_finalize (GObject *o)
{
  MarkData *d = mk ((GtkTextMark *) o);
  g_free (d->name);
  delete d;
  G_OBJECT_CLASS (gtk_text_mark_parent_class)->finalize (o);
}
static void gtk_text_mark_class_init (GtkTextMarkClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = gtk_text_mark_finalize;
  auto CO = (GParamFlags) (G_PARAM_READWRITE | G_PARAM_CONSTRUCT_ONLY | G_PARAM_STATIC_STRINGS);
  gtkqt_prop (klass, g_param_spec_string ("name", nullptr, nullptr, nullptr, CO),
              [] (GObject *o, const GValue *v) { MarkData *d = mk ((GtkTextMark *) o); g_free (d->name); d->name = g_value_dup_string (v); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, mk ((GtkTextMark *) o)->name); });
  gtkqt_prop (klass, g_param_spec_boolean ("left-gravity", nullptr, nullptr, FALSE, CO),
              [] (GObject *o, const GValue *v) { mk ((GtkTextMark *) o)->left_gravity = g_value_get_boolean (v); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, mk ((GtkTextMark *) o)->left_gravity); });
}

G_DEFINE_TYPE (GtkTextTag, gtk_text_tag, G_TYPE_OBJECT)

static QTextCharFormat &tag_fmt (GtkTextTag *t)
{
  if (!t->format) t->format = new QTextCharFormat;
  return *static_cast<QTextCharFormat *> (t->format);
}

/* paragraph properties (justification, margins ...) */
static QTextBlockFormat &tag_block (GtkTextTag *t)
{
  if (!t->block) t->block = new QTextBlockFormat;
  return *static_cast<QTextBlockFormat *> (t->block);
}

/* Each tag marks the text it is applied to with a property of its own, so
 * the tags at a position can be found again (has_tag, get_tags, toggles) */
enum { TAG_PROPERTY_BASE = QTextFormat::UserProperty + 0x1000, ANCHOR_PROPERTY = QTextFormat::UserProperty + 1,
       /* GTK keeps "\r\n" and a lone "\r" as they are; Qt would make
        * both a plain paragraph break. "\r\n" is a marked zero-width
        * character before the break, a lone "\r" a break whose paragraph
        * is marked: offsets stay GTK's */
       CR_PROPERTY = QTextFormat::UserProperty + 2, TERM_CR_PROPERTY = QTextFormat::UserProperty + 3 };
static const QChar CR_CHAR (0x200B);
static QHash<int, GtkTextTag *> tags_by_id;
static int tag_id (GtkTextTag *t) { return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (t), "gtkqt-tag-id")); }
static void gtk_text_tag_init (GtkTextTag *t)
{
  static int next_id;
  int id = ++next_id;
  g_object_set_data (G_OBJECT (t), "gtkqt-tag-id", GINT_TO_POINTER (id));
  tags_by_id.insert (id, t);
  tag_fmt (t).setProperty (TAG_PROPERTY_BASE + id, true);
  /* GTK 2's public fields: tags are made in priority order */
  t->priority = id;
  t->values = gtk_text_attributes_new ();
}
static void gtk_text_tag_finalize (GObject *o)
{
  auto *t = (GtkTextTag *) o;
  tags_by_id.remove (tag_id (t));
  g_free (t->name);
  delete static_cast<QTextCharFormat *> (t->format);
  delete static_cast<QTextBlockFormat *> (t->block);
  if (t->values) gtk_text_attributes_unref (t->values);
  G_OBJECT_CLASS (gtk_text_tag_parent_class)->finalize (o);
}

static void tag_changed (GtkTextTag *tag, bool size_changed);
/* which Qt properties a GTK "-set" flag stands for */
static QList<int> flag_properties (const char *flag)
{
  QByteArray n (flag);
  if (n == "foreground-set") return { QTextFormat::ForegroundBrush };
  if (n == "background-set") return { QTextFormat::BackgroundBrush };
  if (n == "weight-set") return { QTextFormat::FontWeight };
  if (n == "style-set") return { QTextFormat::FontItalic };
  if (n == "underline-set") return { QTextFormat::FontUnderline, QTextFormat::TextUnderlineStyle };
  if (n == "strikethrough-set") return { QTextFormat::FontStrikeOut };
  if (n == "size-set" || n == "scale-set") return { QTextFormat::FontPointSize };
  if (n == "family-set") return { QTextFormat::FontFamilies };
  if (n == "underline-rgba-set") return { QTextFormat::TextUnderlineColor };
  return {};
}
static void tag_set_flag (GtkTextTag *t, const char *flag, bool on)
{
  auto *stash = static_cast<QTextCharFormat *> (g_object_get_data (G_OBJECT (t), "gtkqt-unset"));
  if (!stash) {
    stash = new QTextCharFormat;
    g_object_set_data_full (G_OBJECT (t), "gtkqt-unset", stash, [] (gpointer p) { delete static_cast<QTextCharFormat *> (p); });
  }
  QTextCharFormat &f = tag_fmt (t);
  if (QByteArray (flag) == "paragraph-background-set") {
    if (!on && t->block) tag_block (t).clearBackground ();
    tag_changed (t, false);
    return;
  }
  for (int p : flag_properties (flag)) {
    if (on && !f.hasProperty (p) && stash->hasProperty (p)) f.setProperty (p, stash->property (p));
    else if (!on && f.hasProperty (p)) { stash->setProperty (p, f.property (p)); f.clearProperty (p); }
  }
  tag_changed (t, true);
}
static bool tag_get_flag (GtkTextTag *t, const char *flag)
{
  if (QByteArray (flag) == "paragraph-background-set") return t->block && tag_block (t).hasProperty (QTextFormat::BackgroundBrush);
  for (int p : flag_properties (flag)) if (tag_fmt (t).hasProperty (p)) return true;
  return false;
}
static GdkRGBA tag_rgba (const QBrush &b)
{
  QColor c = b.color ();
  return GdkRGBA { c.redF (), c.greenF (), c.blueF (), c.alphaF () };
}
#define TAG_SET(body) [] (GObject *o, const GValue *v) { QTextCharFormat &f = tag_fmt ((GtkTextTag *) o); body; tag_changed ((GtkTextTag *) o, true); }

static void gtk_text_tag_class_init (GtkTextTagClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = gtk_text_tag_finalize;
  /* events on text the tag is applied to (links: GTK 2 programs connect here) */
  g_signal_new ("event", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextTagClass, event),
                g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 3, G_TYPE_OBJECT, G_TYPE_POINTER,
                GTK_TYPE_TEXT_ITER);
  gtkqt_prop (klass, g_param_spec_string ("name", nullptr, nullptr, nullptr, (GParamFlags) (RW | G_PARAM_CONSTRUCT_ONLY)),
              [] (GObject *o, const GValue *v) { auto *t = (GtkTextTag *) o; g_free (t->name); t->name = g_value_dup_string (v); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, ((GtkTextTag *) o)->name); });
  gtkqt_prop (klass, g_param_spec_string ("foreground", nullptr, nullptr, nullptr, G_PARAM_WRITABLE),
              TAG_SET (f.setForeground (QColor (gtkqt_str (g_value_get_string (v))))), nullptr);
  gtkqt_prop (klass, g_param_spec_string ("background", nullptr, nullptr, nullptr, G_PARAM_WRITABLE),
              TAG_SET (f.setBackground (QColor (gtkqt_str (g_value_get_string (v))))), nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("foreground-rgba", nullptr, nullptr, GDK_TYPE_RGBA, G_PARAM_READWRITE),
              TAG_SET (if (auto *c = (GdkRGBA *) g_value_get_boxed (v)) f.setForeground (QColor::fromRgbF (c->red, c->green, c->blue, c->alpha))),
              [] (GObject *o, GValue *v) { const auto &f = tag_fmt ((GtkTextTag *) o);
                                           if (f.hasProperty (QTextFormat::ForegroundBrush)) { GdkRGBA c = tag_rgba (f.foreground ()); g_value_set_boxed (v, &c); } });
  gtkqt_prop (klass, g_param_spec_boxed ("background-rgba", nullptr, nullptr, GDK_TYPE_RGBA, G_PARAM_READWRITE),
              TAG_SET (if (auto *c = (GdkRGBA *) g_value_get_boxed (v)) f.setBackground (QColor::fromRgbF (c->red, c->green, c->blue, c->alpha))),
              [] (GObject *o, GValue *v) { const auto &f = tag_fmt ((GtkTextTag *) o);
                                           if (f.hasProperty (QTextFormat::BackgroundBrush)) { GdkRGBA c = tag_rgba (f.background ()); g_value_set_boxed (v, &c); } });
  gtkqt_prop (klass, g_param_spec_int ("weight", nullptr, nullptr, 0, 1000, 400, G_PARAM_READWRITE),
              TAG_SET (f.setFontWeight (g_value_get_int (v) >= 600 ? QFont::Bold : QFont::Normal)),
              [] (GObject *o, GValue *v) { const auto &f = tag_fmt ((GtkTextTag *) o);
                                           g_value_set_int (v, f.hasProperty (QTextFormat::FontWeight) && f.fontWeight () >= QFont::DemiBold ? 700 : 400); });
  gtkqt_prop (klass, g_param_spec_int ("style", nullptr, nullptr, 0, 2, 0, G_PARAM_READWRITE),
              TAG_SET (f.setFontItalic (g_value_get_int (v) != 0)),
              [] (GObject *o, GValue *v) { g_value_set_int (v, tag_fmt ((GtkTextTag *) o).fontItalic () ? 2 : 0); });
  gtkqt_prop (klass, g_param_spec_int ("underline", nullptr, nullptr, 0, 4, 0, G_PARAM_READWRITE),
              TAG_SET (f.setFontUnderline (g_value_get_int (v) != 0)),
              [] (GObject *o, GValue *v) { g_value_set_int (v, tag_fmt ((GtkTextTag *) o).fontUnderline () ? 1 : 0); });
  gtkqt_prop (klass, g_param_spec_boolean ("strikethrough", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
              TAG_SET (f.setFontStrikeOut (g_value_get_boolean (v))),
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, tag_fmt ((GtkTextTag *) o).fontStrikeOut ()); });
  gtkqt_prop (klass, g_param_spec_double ("size-points", nullptr, nullptr, 0, G_MAXDOUBLE, 0, G_PARAM_WRITABLE),
              TAG_SET (f.setFontPointSize (g_value_get_double (v))), nullptr);
  gtkqt_prop (klass, g_param_spec_double ("scale", nullptr, nullptr, 0, G_MAXDOUBLE, 1, G_PARAM_WRITABLE),
              TAG_SET (f.setFontPointSize (QApplication::font ().pointSizeF () * g_value_get_double (v));
                       ((GtkTextTag *) o)->values->font_scale = g_value_get_double (v)), nullptr);
  gtkqt_prop (klass, g_param_spec_string ("family", nullptr, nullptr, nullptr, G_PARAM_WRITABLE),
              TAG_SET (f.setFontFamilies ({ gtkqt_str (g_value_get_string (v)) })), nullptr);
  gtkqt_prop (klass, g_param_spec_string ("font", nullptr, nullptr, nullptr, G_PARAM_WRITABLE),
              TAG_SET ({
                QStringList parts = gtkqt_str (g_value_get_string (v)).split (' ', Qt::SkipEmptyParts);
                bool ok = false;
                double size = parts.isEmpty () ? 0 : parts.last ().toDouble (&ok);
                if (ok) { f.setFontPointSize (size); parts.removeLast (); }
                if (parts.removeAll ("Bold")) f.setFontWeight (QFont::Bold);
                if (parts.removeAll ("Italic")) f.setFontItalic (true);
                if (!parts.isEmpty ()) {
                  QString fam = parts.join (' ');
                  f.setFontFamilies ({ fam.compare ("monospace", Qt::CaseInsensitive) == 0 ? QFontDatabase::systemFont (QFontDatabase::FixedFont).family () : fam });
                }
              }), nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("editable", nullptr, nullptr, TRUE, G_PARAM_WRITABLE), [] (GObject *, const GValue *) {}, nullptr);
  /* the font as a whole: Pango's description */
  gtkqt_prop (klass, g_param_spec_boxed ("font-desc", nullptr, nullptr, PANGO_TYPE_FONT_DESCRIPTION, RW),
              TAG_SET ({
                auto *desc = (const PangoFontDescription *) g_value_get_boxed (v);
                if (!desc) return;
                PangoFontMask set = pango_font_description_get_set_fields (desc);
                QFont q = gtkqt_font_from_pango (desc);
                if (set & PANGO_FONT_MASK_FAMILY) f.setFontFamilies ({ q.family () });
                if (set & PANGO_FONT_MASK_SIZE) f.setFontPointSize (q.pointSizeF ());
                if (set & PANGO_FONT_MASK_WEIGHT) f.setFontWeight (q.weight ());
                if (set & PANGO_FONT_MASK_STYLE) f.setFontItalic (q.italic ());
              }),
              [] (GObject *o, GValue *v) {
                QFont q = tag_fmt ((GtkTextTag *) o).font ();
                PangoFontDescription *desc = gtkqt_pango_from_font (q);
                g_value_take_boxed (v, desc);
              });
  /* paragraph properties */
  gtkqt_prop (klass, g_param_spec_int ("justification", nullptr, nullptr, GTK_JUSTIFY_LEFT, GTK_JUSTIFY_FILL, GTK_JUSTIFY_LEFT, G_PARAM_WRITABLE),
              [] (GObject *o, const GValue *v) {
                static const Qt::Alignment map[] = { Qt::AlignLeft, Qt::AlignRight, Qt::AlignHCenter, Qt::AlignJustify };
                tag_block ((GtkTextTag *) o).setAlignment (map[qBound (0, g_value_get_int (v), 3)]);
              }, nullptr);
  /* GTK 2 colours (GdkColor) */
  gtkqt_prop (klass, g_param_spec_boxed ("foreground-gdk", nullptr, nullptr, GDK_TYPE_COLOR, G_PARAM_WRITABLE),
              TAG_SET (if (auto *c = (GdkColor *) g_value_get_boxed (v)) f.setForeground (QColor (c->red >> 8, c->green >> 8, c->blue >> 8))), nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("background-gdk", nullptr, nullptr, GDK_TYPE_COLOR, G_PARAM_WRITABLE),
              TAG_SET (if (auto *c = (GdkColor *) g_value_get_boxed (v)) f.setBackground (QColor (c->red >> 8, c->green >> 8, c->blue >> 8))), nullptr);
  /* the "-set" flags: FALSE takes the property away (kept, to come back
   * with TRUE); reading tells whether the tag sets it */
  for (const char *name : { "foreground-set", "background-set", "weight-set", "style-set", "underline-set", "strikethrough-set",
                            "size-set", "scale-set", "family-set", "underline-rgba-set", "paragraph-background-set" })
    gtkqt_prop (klass, g_param_spec_boolean (name, nullptr, nullptr, FALSE, G_PARAM_READWRITE),
                [] (GObject *o, const GValue *v) { tag_set_flag ((GtkTextTag *) o, gtkqt_current_pspec_name (), g_value_get_boolean (v)); },
                [] (GObject *o, GValue *v) { g_value_set_boolean (v, tag_get_flag ((GtkTextTag *) o, gtkqt_current_pspec_name ())); });
  for (const char *name : { "pixels-above-lines-set", "pixels-below-lines-set", "left-margin-set", "right-margin-set", "indent-set",
                            "justification-set", "editable-set", "wrap-mode-set", "invisible-set", "rise-set", "language-set",
                            "tabs-set", "letter-spacing-set", "variant-set", "stretch-set", "fallback-set", "font-features-set",
                            "pixels-inside-wrap-set", "accumulative-margin" })
    gtkqt_prop (klass, g_param_spec_boolean (name, nullptr, nullptr, FALSE, G_PARAM_READWRITE), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("underline-rgba", nullptr, nullptr, GDK_TYPE_RGBA, G_PARAM_READWRITE),
              TAG_SET (if (auto *c = (GdkRGBA *) g_value_get_boxed (v)) f.setUnderlineColor (QColor::fromRgbF (c->red, c->green, c->blue, c->alpha))),
              nullptr);
  gtkqt_prop (klass, g_param_spec_boxed ("paragraph-background-rgba", nullptr, nullptr, GDK_TYPE_RGBA, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) {
                if (auto *c = (GdkRGBA *) g_value_get_boxed (v)) tag_block ((GtkTextTag *) o).setBackground (QColor::fromRgbF (c->red, c->green, c->blue, c->alpha));
                tag_changed ((GtkTextTag *) o, false);
              }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("paragraph-background", nullptr, nullptr, nullptr, G_PARAM_WRITABLE),
              [] (GObject *o, const GValue *v) {
                tag_block ((GtkTextTag *) o).setBackground (QColor (gtkqt_str (g_value_get_string (v))));
                tag_changed ((GtkTextTag *) o, false);
              }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("left-margin", nullptr, nullptr, 0, G_MAXINT, 0, G_PARAM_WRITABLE),
              [] (GObject *o, const GValue *v) { tag_block ((GtkTextTag *) o).setLeftMargin (g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("right-margin", nullptr, nullptr, 0, G_MAXINT, 0, G_PARAM_WRITABLE),
              [] (GObject *o, const GValue *v) { tag_block ((GtkTextTag *) o).setRightMargin (g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("indent", nullptr, nullptr, G_MININT, G_MAXINT, 0, G_PARAM_WRITABLE),
              [] (GObject *o, const GValue *v) { tag_block ((GtkTextTag *) o).setTextIndent (g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("pixels-above-lines", nullptr, nullptr, 0, G_MAXINT, 0, G_PARAM_WRITABLE),
              [] (GObject *o, const GValue *v) { tag_block ((GtkTextTag *) o).setTopMargin (g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("pixels-below-lines", nullptr, nullptr, 0, G_MAXINT, 0, G_PARAM_WRITABLE),
              [] (GObject *o, const GValue *v) { tag_block ((GtkTextTag *) o).setBottomMargin (g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("language", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { g_object_set_data_full (o, "gtkqt-language", g_value_dup_string (v), g_free); },
              [] (GObject *o, GValue *v) {
                auto *lang = (const gchar *) g_object_get_data (o, "gtkqt-language");
                g_value_set_string (v, lang ? lang : pango_language_to_string (pango_language_get_default ()));
              });
  /* wrapping is the view's in Qt, not a paragraph's */
  gtkqt_prop (klass, g_param_spec_int ("wrap-mode", nullptr, nullptr, GTK_WRAP_NONE, GTK_WRAP_WORD_CHAR, GTK_WRAP_NONE, G_PARAM_WRITABLE),
              [] (GObject *, const GValue *) {}, nullptr);
}

/* ======================================================================
 * GtkTextBuffer
 * ====================================================================== */
struct BufferData {
  QTextDocument *doc = nullptr;
  int insert = 0, bound = 0;
  GList *marks = nullptr;              /* GtkTextMark* (owned) */
  GtkTextMark *insert_mark = nullptr, *bound_mark = nullptr;
  QMap<QString, GtkTextTag *> tags;
  QList<QPointer<QTextEdit>> views;
  int user_action = 0;
  bool edit_block = false;
  int own_edit = 0;                    /* our own insert/delete running: marks are moved exactly */
  bool modified = false;               /* GTK's: text changes only, not tags (Qt counts formats too) */
  QHash<QString, GdkPixbuf *> pixbufs;         /* inserted images, by resource name */
  QList<GtkTextChildAnchor *> anchors;
  /* where surrogate pairs start; found again when the text changed */
  std::vector<int> pairs;
  bool pairs_valid = true;
};

static QSet<GtkTextBuffer *> live_buffers;   /* where tags are restyled */
static BufferData *bd (GtkTextBuffer *b) { return static_cast<BufferData *> (b->priv); }
static QTextDocument *bdoc (GtkTextBuffer *b) { return bd (b)->doc; }
QTextDocument *gtkqt_text_buffer_document (GtkTextBuffer *b) { return b ? bdoc (b) : nullptr; }
static int end_offset (GtkTextBuffer *b) { return qMax (0, bdoc (b)->characterCount () - 1); }

/* ---------- characters and UTF-16 positions ---------- */
static const std::vector<int> &buffer_pairs (GtkTextBuffer *b)
{
  BufferData *d = bd (b);
  if (!d->pairs_valid) {
    d->pairs.clear ();
    for (QTextBlock bl = d->doc->begin (); bl.isValid (); bl = bl.next ()) {
      const QString t = bl.text ();
      const QChar *c = t.constData ();
      for (int i = 0, n = t.size (); i + 1 < n; i++)
        if (c[i].isHighSurrogate () && c[i + 1].isLowSurrogate ()) { d->pairs.push_back (bl.position () + i); i++; }
    }
    d->pairs_valid = true;
  }
  return d->pairs;
}
/* the GTK character offset of a document position */
static int u2c (GtkTextBuffer *b, int u)
{
  const std::vector<int> &p = buffer_pairs (b);
  if (p.empty ()) return u;
  /* each pair wholly before u counts one less */
  return u - (int) (std::lower_bound (p.begin (), p.end (), u - 1) - p.begin ());
}
/* the document position of a GTK character offset */
static int c2u (GtkTextBuffer *b, int c)
{
  const std::vector<int> &p = buffer_pairs (b);
  if (p.empty ()) return c;
  /* pair k is at character p[k] - k; count those before c */
  size_t lo = 0, hi = p.size ();
  while (lo < hi) { size_t m = (lo + hi) / 2; if (p[m] - (int) m < c) lo = m + 1; else hi = m; }
  return c + (int) lo;
}
/* a document position moved by count characters */
static int u_step (GtkTextBuffer *b, int u, int count) { return c2u (b, u2c (b, u) + count); }
static QTextCharFormat char_format_at (GtkTextBuffer *b, int off);
/* the text as GTK has it: line ends as they were inserted ("\r\n", "\r",
 * "\n"), no-break spaces kept */
QString gtkqt_text_range (GtkTextBuffer *b, int s, int e)
{
  QTextDocument *doc = bdoc (b);
  QString raw = doc->toRawText ().mid (s, e - s);
  for (int i = raw.indexOf (CR_CHAR); i >= 0; i = raw.indexOf (CR_CHAR, i + 1))
    if (char_format_at (b, s + i).boolProperty (CR_PROPERTY)) raw[i] = '\r';
  for (QTextBlock bl = doc->findBlock (s); bl.isValid () && bl.position () <= e; bl = bl.next ()) {
    int sep = bl.position () + bl.length () - 1 - s;
    if (sep >= 0 && sep < raw.size () && raw[sep] == QChar::ParagraphSeparator)
      raw[sep] = bl.blockFormat ().boolProperty (TERM_CR_PROPERTY) ? QChar ('\r') : QChar ('\n');
  }
  raw.replace (QChar::ParagraphSeparator, '\n');
  raw.replace (QChar::LineSeparator, '\n');
  return raw;
}
/* a paragraph's text with its "\r" back */
static QString block_text (GtkTextBuffer *b, const QTextBlock &bl)
{
  QString t = bl.text ();
  for (int i = t.indexOf (CR_CHAR); i >= 0; i = t.indexOf (CR_CHAR, i + 1))
    if (char_format_at (b, bl.position () + i).boolProperty (CR_PROPERTY)) t[i] = '\r';
  return t;
}
/* the character at off, as GTK has it */
static gunichar char_at (GtkTextBuffer *b, int off)
{
  QTextDocument *doc = bdoc (b);
  if (off < 0 || off >= end_offset (b)) return 0;
  QChar c = doc->characterAt (off);
  if (c == QChar::ParagraphSeparator) return doc->findBlock (off).blockFormat ().boolProperty (TERM_CR_PROPERTY) ? '\r' : '\n';
  if (c == CR_CHAR && char_format_at (b, off).boolProperty (CR_PROPERTY)) return '\r';
  if (c.isHighSurrogate () && off + 1 < end_offset (b)) {
    QChar lo = doc->characterAt (off + 1);
    if (lo.isLowSurrogate ()) return QChar::surrogateToUcs4 (c, lo);
  }
  return c.unicode ();
}

G_DEFINE_TYPE (GtkTextBuffer, gtk_text_buffer, G_TYPE_OBJECT)

static GtkTextMark *mark_new (GtkTextBuffer *b, const gchar *name, int offset, gboolean left)
{
  auto *m = (GtkTextMark *) g_object_new (gtk_text_mark_get_type (), nullptr);
  mk (m)->buffer = b;
  mk (m)->name = g_strdup (name);
  mk (m)->offset = offset;
  mk (m)->left_gravity = left;
  bd (b)->marks = g_list_append (bd (b)->marks, m);
  return m;
}

/* marks after a change, as GTK moves them: text inserted at a mark goes
 * after a left-gravity mark and before a right-gravity one; marks in
 * deleted text go to where it was */
static void marks_inserted (GtkTextBuffer *b, int pos, int n)
{
  BufferData *d = bd (b);
  /* the cursor and selection bound (GTK's right-gravity "insert" and
   * "selection_bound"); with a view, its Qt cursor says the same */
  for (int *o : { &d->insert, &d->bound }) if (*o >= pos) *o += n;
  for (GList *l = d->marks; l; l = l->next) {
    auto *m = (GtkTextMark *) l->data;
    if (m == d->insert_mark || m == d->bound_mark) continue;
    MarkData *md = mk (m);
    if (md->offset > pos || (md->offset == pos && !md->left_gravity)) md->offset += n;
  }
}
static void marks_deleted (GtkTextBuffer *b, int pos, int n)
{
  BufferData *d = bd (b);
  for (int *o : { &d->insert, &d->bound }) { if (*o >= pos + n) *o -= n; else if (*o > pos) *o = pos; }
  for (GList *l = d->marks; l; l = l->next) {
    auto *m = (GtkTextMark *) l->data;
    if (m == d->insert_mark || m == d->bound_mark) continue;
    MarkData *md = mk (m);
    if (md->offset >= pos + n) md->offset -= n;
    else if (md->offset > pos) md->offset = pos;
  }
}
static void buffer_set_modified (GtkTextBuffer *b, bool m)
{
  BufferData *d = bd (b);
  if (d->modified == m) return;
  d->modified = m;
  GtkQtEmitGuard guard;
  g_signal_emit_by_name (b, "modified-changed");
}

/* an insertion or deletion of ours: marks move exactly, the buffer is modified */
struct OwnEdit {
  GtkTextBuffer *b;
  BufferData *d;
  explicit OwnEdit (GtkTextBuffer *buf) : b (buf), d (bd (buf)) { d->own_edit++; }
  ~OwnEdit () { d->own_edit--; buffer_set_modified (b, true); }
};

static void gtk_text_buffer_init (GtkTextBuffer *b)
{
  gtkqt_ensure_app ();
  auto *d = new BufferData;
  b->priv = d;
  live_buffers.insert (b);
  d->doc = new QTextDocument;
  d->doc->setDocumentMargin (gtkqt_api <= 2 ? 1 : 4);   /* GTK 2 text starts at the edge */
  d->doc->setUndoRedoEnabled (gtkqt_api >= 4);
  d->insert_mark = mark_new (b, "insert", 0, FALSE);
  d->bound_mark = mark_new (b, "selection_bound", 0, TRUE);
  GtkTextBuffer *self = b;
  /* changes made elsewhere (Qt's own undo in GTK 4): Qt reports ranges
   * only roughly, and format changes as text replaced in place - those
   * move nothing */
  QObject::connect (d->doc, &QTextDocument::contentsChange, d->doc, [self] (int pos, int removed, int added) {
    BufferData *bdd = bd (self);
    /* a text with no surrogate pairs stays so unless the change brought
       one: only what was added is looked at (Qt's range may be wider,
       never narrower). Qt emits this only once a view has laid the
       document out, so real_insert_text checks its own text too */
    if (bdd->pairs_valid && bdd->pairs.empty ()) {
      for (int i = pos, e = qMin (pos + added, bdd->doc->characterCount ()); i < e; i++)
        if (bdd->doc->characterAt (i).isSurrogate ()) { bdd->pairs_valid = false; break; }
    } else bdd->pairs_valid = false;
    if (bdd->own_edit || added == removed) return;
    buffer_set_modified (self, true);
    for (GList *l = bdd->marks; l; l = l->next) {
      auto *m = (GtkTextMark *) l->data;
      if (m == bdd->insert_mark || m == bdd->bound_mark) continue;
      MarkData *md = mk (m);
      if (md->offset > pos + removed) md->offset += added - removed;
      else if (md->offset > pos) md->offset = pos + (md->left_gravity ? 0 : added);
      else if (md->offset == pos && !md->left_gravity && added && !removed) md->offset += added;
    }
  });
  QObject::connect (d->doc, &QTextDocument::contentsChanged, d->doc, [self] {
    GtkQtEmitGuard guard;
    g_signal_emit_by_name (self, "changed");
  });
}

static void gtk_text_buffer_finalize (GObject *o)
{
  auto *b = GTK_TEXT_BUFFER (o);
  BufferData *d = bd (b);
  live_buffers.remove (b);
  g_list_free_full (d->marks, g_object_unref);
  for (GtkTextTag *t : d->tags) g_object_unref (t);
  for (GdkPixbuf *p : d->pixbufs) g_object_unref (p);
  for (GtkTextChildAnchor *a : d->anchors) g_object_unref (a);
  delete d->doc;
  delete d;
  G_OBJECT_CLASS (gtk_text_buffer_parent_class)->finalize (o);
}

extern "C" {
static void real_insert_text (GtkTextBuffer *b, GtkTextIter *iter, const gchar *text, gint len);
static void real_delete_range (GtkTextBuffer *b, GtkTextIter *start, GtkTextIter *end);
static void real_apply_tag (GtkTextBuffer *b, GtkTextTag *tag, const GtkTextIter *start, const GtkTextIter *end);
static void real_remove_tag (GtkTextBuffer *b, GtkTextTag *tag, const GtkTextIter *start, const GtkTextIter *end);
static void real_insert_pixbuf (GtkTextBuffer *b, GtkTextIter *iter, GdkPixbuf *pixbuf);
static void real_insert_child_anchor (GtkTextBuffer *b, GtkTextIter *iter, GtkTextChildAnchor *anchor);
}

static void buffer_take_table_tags (GtkTextBuffer *b, GtkTextTagTable *table);
static void gtk_text_buffer_class_init (GtkTextBufferClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = gtk_text_buffer_finalize;
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("changed", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, changed), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("modified-changed", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, modified_changed),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("mark-set", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, mark_set), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 2, GTK_TYPE_TEXT_ITER | G_SIGNAL_TYPE_STATIC_SCOPE, G_TYPE_OBJECT);
  g_signal_new ("mark-deleted", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, mark_deleted), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 1, G_TYPE_OBJECT);
  /* Every change goes through these, as in GTK: handlers run before the
   * default handler makes the change (connect_after: after it). */
  g_signal_new ("insert-text", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, insert_text), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 3, GTK_TYPE_TEXT_ITER | G_SIGNAL_TYPE_STATIC_SCOPE, G_TYPE_STRING | G_SIGNAL_TYPE_STATIC_SCOPE, G_TYPE_INT);
  g_signal_new ("delete-range", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, delete_range), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 2, GTK_TYPE_TEXT_ITER | G_SIGNAL_TYPE_STATIC_SCOPE, GTK_TYPE_TEXT_ITER | G_SIGNAL_TYPE_STATIC_SCOPE);
  g_signal_new ("apply-tag", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, apply_tag), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 3, GTK_TYPE_TEXT_TAG, GTK_TYPE_TEXT_ITER, GTK_TYPE_TEXT_ITER);
  g_signal_new ("remove-tag", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, remove_tag), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 3, GTK_TYPE_TEXT_TAG, GTK_TYPE_TEXT_ITER, GTK_TYPE_TEXT_ITER);
  g_signal_new ("begin-user-action", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, begin_user_action), nullptr, nullptr,
                nullptr, G_TYPE_NONE, 0);
  g_signal_new ("end-user-action", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, end_user_action), nullptr, nullptr,
                nullptr, G_TYPE_NONE, 0);
  g_signal_new ("insert-pixbuf", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, insert_pixbuf), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 2, GTK_TYPE_TEXT_ITER | G_SIGNAL_TYPE_STATIC_SCOPE, G_TYPE_OBJECT);
  g_signal_new ("insert-child-anchor", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextBufferClass, insert_child_anchor), nullptr,
                nullptr, nullptr, G_TYPE_NONE, 2, GTK_TYPE_TEXT_ITER | G_SIGNAL_TYPE_STATIC_SCOPE, G_TYPE_OBJECT);
  /* what subclasses (GtkSourceBuffer) chain up to */
  klass->changed = [] (GtkTextBuffer *) {};
  klass->modified_changed = [] (GtkTextBuffer *) {};
  klass->mark_set = [] (GtkTextBuffer *, const GtkTextIter *, GtkTextMark *) {};
  klass->mark_deleted = [] (GtkTextBuffer *, GtkTextMark *) {};
  klass->insert_pixbuf = real_insert_pixbuf;
  klass->insert_child_anchor = real_insert_child_anchor;
  klass->insert_text = real_insert_text;
  klass->delete_range = real_delete_range;
  klass->apply_tag = real_apply_tag;
  klass->remove_tag = real_remove_tag;
  klass->begin_user_action = [] (GtkTextBuffer *b) {
    if (bd (b)->doc->isUndoRedoEnabled () && !bd (b)->edit_block) { QTextCursor (bdoc (b)).beginEditBlock (); bd (b)->edit_block = true; }
  };
  klass->end_user_action = [] (GtkTextBuffer *b) {
    if (bd (b)->edit_block) { QTextCursor (bdoc (b)).endEditBlock (); bd (b)->edit_block = false; }
  };
  gtkqt_prop (klass, g_param_spec_object ("tag-table", nullptr, nullptr, GTK_TYPE_TEXT_TAG_TABLE,
                                         (GParamFlags) (RW | G_PARAM_CONSTRUCT_ONLY)),
              [] (GObject *o, const GValue *v) {
                if (auto *t = (GtkTextTagTable *) g_value_get_object (v)) buffer_take_table_tags (GTK_TEXT_BUFFER (o), t);
              },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_text_buffer_get_tag_table (GTK_TEXT_BUFFER (o))); });
  gtkqt_prop (klass, g_param_spec_string ("text", nullptr, nullptr, "", RW),
              [] (GObject *o, const GValue *v) { gtk_text_buffer_set_text (GTK_TEXT_BUFFER (o), g_value_get_string (v), -1); },
              [] (GObject *o, GValue *v) {
                GtkTextIter s, e;
                gtk_text_buffer_get_bounds (GTK_TEXT_BUFFER (o), &s, &e);
                g_value_take_string (v, gtk_text_buffer_get_text (GTK_TEXT_BUFFER (o), &s, &e, TRUE));
              });
}

static void iter_init (GtkTextIter *it, GtkTextBuffer *b, int offset)
{
  memset (it, 0, sizeof (*it));
  it->buffer = b;
  it->offset = qBound (0, offset, end_offset (b));
}

static int iter_off (const GtkTextIter *it) { return it ? it->offset : 0; }

/* cursor/selection: a view's QTextEdit owns the real cursor */
static void buffer_pull_cursor (GtkTextBuffer *b)
{
  BufferData *d = bd (b);
  for (const QPointer<QTextEdit> &v : d->views) {
    if (!v) continue;
    QTextCursor c = v->textCursor ();
    d->insert = c.position ();
    d->bound = c.anchor ();
    break;
  }
  mk (d->insert_mark)->offset = d->insert;
  mk (d->bound_mark)->offset = d->bound;
}

static void buffer_push_cursor (GtkTextBuffer *b)
{
  BufferData *d = bd (b);
  for (const QPointer<QTextEdit> &v : d->views) {
    if (!v) continue;
    QTextCursor c (d->doc);
    c.setPosition (qBound (0, d->bound, end_offset (b)));
    c.setPosition (qBound (0, d->insert, end_offset (b)), QTextCursor::KeepAnchor);
    v->setTextCursor (c);
  }
  mk (d->insert_mark)->offset = d->insert;
  mk (d->bound_mark)->offset = d->bound;
}

GtkWidget *gtkqt_text_buffer_any_view (GtkTextBuffer *b)
{
  for (const QPointer<QTextEdit> &v : bd (b)->views)
    if (v) return gtkqt_from_qobject (v);
  return nullptr;
}

extern "C" {

GtkTextBuffer *gtk_text_buffer_new (GtkTextTagTable *table)
{
  auto *b = (GtkTextBuffer *) g_object_new (GTK_TYPE_TEXT_BUFFER, nullptr);
  if (table) buffer_take_table_tags (b, table);
  return b;
}
gint gtk_text_buffer_get_line_count (GtkTextBuffer *b) { return bdoc (b)->blockCount (); }
gint gtk_text_buffer_get_char_count (GtkTextBuffer *b) { return u2c (b, end_offset (b)); }

void gtk_text_buffer_set_text (GtkTextBuffer *b, const gchar *text, gint len)
{
  GtkTextIter start, end;
  gtk_text_buffer_get_bounds (b, &start, &end);
  gtk_text_buffer_delete (b, &start, &end);
  if (text && len != 0) {
    gtk_text_buffer_get_start_iter (b, &start);
    gtk_text_buffer_insert (b, &start, text, len);
  }
}

gchar *gtk_text_buffer_get_text (GtkTextBuffer *b, const GtkTextIter *start, const GtkTextIter *end, gboolean)
{
  int s = iter_off (start), e = end ? iter_off (end) : end_offset (b);
  if (e < s) qSwap (s, e);
  /* images and child anchors are left out, as in GTK */
  return g_strdup (gtkqt_text_range (b, s, e).remove (QChar::ObjectReplacementCharacter).toUtf8 ().constData ());
}

/* with U+FFFC for images and child anchors */
gchar *gtk_text_buffer_get_slice (GtkTextBuffer *b, const GtkTextIter *start, const GtkTextIter *end, gboolean)
{
  int s = iter_off (start), e = end ? iter_off (end) : end_offset (b);
  if (e < s) qSwap (s, e);
  return g_strdup (gtkqt_text_range (b, s, e).toUtf8 ().constData ());
}

static void real_insert_text (GtkTextBuffer *b, GtkTextIter *iter, const gchar *text, gint len)
{
  QString s = len < 0 ? gtkqt_str (text) : QString::fromUtf8 (text, len);
  int pos = qBound (0, iter_off (iter), end_offset (b));
  QTextDocument *doc = bdoc (b);
  for (QChar ch : s) if (ch.isSurrogate ()) { bd (b)->pairs_valid = false; break; }
  OwnEdit own (b);
  int before = end_offset (b);
  QTextCursor c (doc);
  c.setPosition (pos);
  if (!s.contains ('\r') && !doc->findBlock (pos).blockFormat ().hasProperty (TERM_CR_PROPERTY)) {
    c.insertText (s, QTextCharFormat ());
  } else {
    /* line ends kept as GTK has them: each break inserted, its kind noted;
     * the paragraph inserted into keeps its own end on its last part */
    bool last_cr = doc->findBlock (pos).blockFormat ().boolProperty (TERM_CR_PROPERTY);
    QList<bool> ends_cr;
    QString run;
    auto flush = [&] { if (!run.isEmpty ()) { c.insertText (run, QTextCharFormat ()); run.clear (); } };
    for (int k = 0; k < s.size (); k++) {
      QChar ch = s[k];
      if (ch == '\r' && k + 1 < s.size () && s[k + 1] == '\n') {
        flush ();
        QTextCharFormat f;
        f.setProperty (CR_PROPERTY, true);
        c.insertText (QString (CR_CHAR), f);
        c.insertBlock ();
        ends_cr << false;
        k++;
      } else if (ch == '\r') {
        flush ();
        c.insertBlock ();
        ends_cr << true;
      } else if (ch == '\n' || ch == QChar::ParagraphSeparator) {
        flush ();
        c.insertBlock ();
        ends_cr << false;
      } else run += ch;
    }
    flush ();
    QTextBlock bl = c.block ();
    auto mark = [] (QTextBlock blk, bool cr) {
      QTextBlockFormat bf = blk.blockFormat ();
      if (bf.boolProperty (TERM_CR_PROPERTY) == cr) return;
      if (cr) bf.setProperty (TERM_CR_PROPERTY, true); else bf.clearProperty (TERM_CR_PROPERTY);
      QTextCursor (blk).setBlockFormat (bf);
    };
    mark (bl, last_cr);
    for (int k = ends_cr.size () - 1; k >= 0 && bl.isValid (); k--) {
      bl = bl.previous ();
      mark (bl, ends_cr[k]);
    }
  }
  marks_inserted (b, pos, end_offset (b) - before);
  buffer_pull_cursor (b);
  iter_init (iter, b, pos + s.size ());
}

static void real_delete_range (GtkTextBuffer *b, GtkTextIter *start, GtkTextIter *end)
{
  int s = iter_off (start), e = iter_off (end);
  if (e < s) qSwap (s, e);
  OwnEdit own (b);
  QTextCursor c (bdoc (b));
  bool end_cr = bdoc (b)->findBlock (e).blockFormat ().boolProperty (TERM_CR_PROPERTY);
  c.setPosition (s);
  c.setPosition (e, QTextCursor::KeepAnchor);
  c.removeSelectedText ();
  /* lines joined: the paragraph ends as the last one did */
  QTextBlock bl = bdoc (b)->findBlock (s);
  if (bl.blockFormat ().boolProperty (TERM_CR_PROPERTY) != end_cr) {
    QTextBlockFormat bf = bl.blockFormat ();
    if (end_cr) bf.setProperty (TERM_CR_PROPERTY, true); else bf.clearProperty (TERM_CR_PROPERTY);
    QTextCursor (bl).setBlockFormat (bf);
  }
  marks_deleted (b, s, e - s);
  buffer_pull_cursor (b);
  iter_init (start, b, s);
  iter_init (end, b, s);
}

static void emit_insert (GtkTextBuffer *b, GtkTextIter *iter, const gchar *text, gint len)
{
  if (!text) return;
  if (len < 0) len = strlen (text);
  if (len == 0) return;
  GtkQtEmitGuard guard;
  g_signal_emit_by_name (b, "insert-text", iter, text, len);
}

static void insert_formatted (GtkTextBuffer *b, GtkTextIter *iter, const gchar *text, gint len, const QList<GtkTextTag *> &tags)
{
  int start = iter_off (iter);
  emit_insert (b, iter, text, len);
  if (tags.isEmpty ()) return;
  GtkTextIter s;
  iter_init (&s, b, start);
  for (GtkTextTag *t : tags) gtk_text_buffer_apply_tag (b, t, &s, iter);
}

void gtk_text_buffer_insert (GtkTextBuffer *b, GtkTextIter *iter, const gchar *text, gint len) { emit_insert (b, iter, text, len); }

void gtk_text_buffer_insert_at_cursor (GtkTextBuffer *b, const gchar *text, gint len)
{
  buffer_pull_cursor (b);
  GtkTextIter it;
  iter_init (&it, b, bd (b)->insert);
  gtk_text_buffer_insert (b, &it, text, len);
}

void gtk_text_buffer_insert_with_tags (GtkTextBuffer *b, GtkTextIter *iter, const gchar *text, gint len, GtkTextTag *first_tag, ...)
{
  QList<GtkTextTag *> tags;
  va_list ap;
  va_start (ap, first_tag);
  for (GtkTextTag *t = first_tag; t; t = va_arg (ap, GtkTextTag *)) tags << t;
  va_end (ap);
  insert_formatted (b, iter, text, len, tags);
}

void gtk_text_buffer_insert_with_tags_by_name (GtkTextBuffer *b, GtkTextIter *iter, const gchar *text, gint len, const gchar *first_tag_name, ...)
{
  QList<GtkTextTag *> tags;
  va_list ap;
  va_start (ap, first_tag_name);
  for (const gchar *n = first_tag_name; n; n = va_arg (ap, const gchar *))
    if (GtkTextTag *t = bd (b)->tags.value (gtkqt_str (n))) tags << t;
  va_end (ap);
  insert_formatted (b, iter, text, len, tags);
}

void gtk_text_buffer_delete (GtkTextBuffer *b, GtkTextIter *start, GtkTextIter *end)
{
  if (start->offset == end->offset) return;
  if (end->offset < start->offset) qSwap (start->offset, end->offset);
  GtkQtEmitGuard guard;
  g_signal_emit_by_name (b, "delete-range", start, end);
}

gboolean gtk_text_buffer_insert_interactive (GtkTextBuffer *b, GtkTextIter *iter, const gchar *text, gint len, gboolean editable)
{
  if (!editable) return FALSE;
  gtk_text_buffer_insert (b, iter, text, len);
  return TRUE;
}

gboolean gtk_text_buffer_insert_interactive_at_cursor (GtkTextBuffer *b, const gchar *text, gint len, gboolean editable)
{
  if (!editable) return FALSE;
  gtk_text_buffer_insert_at_cursor (b, text, len);
  return TRUE;
}

gboolean gtk_text_buffer_delete_interactive (GtkTextBuffer *b, GtkTextIter *start, GtkTextIter *end, gboolean editable)
{
  if (!editable) return FALSE;
  gtk_text_buffer_delete (b, start, end);
  return TRUE;
}

void gtk_text_buffer_get_start_iter (GtkTextBuffer *b, GtkTextIter *iter) { iter_init (iter, b, 0); }
void gtk_text_buffer_get_end_iter (GtkTextBuffer *b, GtkTextIter *iter) { iter_init (iter, b, end_offset (b)); }

void gtk_text_buffer_get_bounds (GtkTextBuffer *b, GtkTextIter *start, GtkTextIter *end)
{
  if (start) gtk_text_buffer_get_start_iter (b, start);
  if (end) gtk_text_buffer_get_end_iter (b, end);
}

void gtk_text_buffer_get_iter_at_offset (GtkTextBuffer *b, GtkTextIter *iter, gint char_offset)
{
  iter_init (iter, b, char_offset < 0 ? end_offset (b) : c2u (b, char_offset));
}

void gtk_text_buffer_get_iter_at_line (GtkTextBuffer *b, GtkTextIter *iter, gint line_number)
{
  QTextBlock blk = bdoc (b)->findBlockByNumber (line_number);
  iter_init (iter, b, blk.isValid () ? blk.position () : end_offset (b));
}

void gtk_text_buffer_get_iter_at_line_offset (GtkTextBuffer *b, GtkTextIter *iter, gint line_number, gint char_offset)
{
  QTextBlock blk = bdoc (b)->findBlockByNumber (line_number);
  if (!blk.isValid ()) { iter_init (iter, b, end_offset (b)); return; }
  int u = c2u (b, u2c (b, blk.position ()) + qMax (0, char_offset));
  iter_init (iter, b, qMin (u, blk.position () + blk.length () - 1));
}

void gtk_text_buffer_get_iter_at_mark (GtkTextBuffer *b, GtkTextIter *iter, GtkTextMark *mark)
{
  BufferData *d = bd (b);
  if (mark == d->insert_mark || mark == d->bound_mark) buffer_pull_cursor (b);
  iter_init (iter, b, mark ? mk (mark)->offset : 0);
}

GtkTextMark *gtk_text_buffer_get_insert (GtkTextBuffer *b) { buffer_pull_cursor (b); return bd (b)->insert_mark; }
GtkTextMark *gtk_text_buffer_get_selection_bound (GtkTextBuffer *b) { buffer_pull_cursor (b); return bd (b)->bound_mark; }

GtkTextMark *gtk_text_buffer_create_mark (GtkTextBuffer *b, const gchar *mark_name, const GtkTextIter *where, gboolean left_gravity)
{
  if (mark_name)
    for (GList *l = bd (b)->marks; l; l = l->next)
      if (!g_strcmp0 (mk ((GtkTextMark *) l->data)->name, mark_name)) {
        mk ((GtkTextMark *) l->data)->offset = iter_off (where);
        return (GtkTextMark *) l->data;
      }
  GtkTextMark *m = mark_new (b, mark_name, iter_off (where), left_gravity);
  GtkTextIter it;
  iter_init (&it, b, mk (m)->offset);
  g_signal_emit_by_name (b, "mark-set", &it, m);
  return m;
}

void gtk_text_buffer_move_mark (GtkTextBuffer *b, GtkTextMark *mark, const GtkTextIter *where)
{
  BufferData *d = bd (b);
  if (!mark) return;
  if (mark == d->insert_mark) { buffer_pull_cursor (b); d->insert = iter_off (where); buffer_push_cursor (b); }
  else if (mark == d->bound_mark) { buffer_pull_cursor (b); d->bound = iter_off (where); buffer_push_cursor (b); }
  else mk (mark)->offset = iter_off (where);
  if (mark != d->insert_mark) {   /* the insert mark reports through the view's cursor */
    GtkTextIter it;
    iter_init (&it, b, mk (mark)->offset);
    g_signal_emit_by_name (b, "mark-set", &it, mark);
  }
}

void gtk_text_buffer_place_cursor (GtkTextBuffer *b, const GtkTextIter *where)
{
  bd (b)->insert = bd (b)->bound = iter_off (where);
  buffer_push_cursor (b);
}

void gtk_text_buffer_select_range (GtkTextBuffer *b, const GtkTextIter *ins, const GtkTextIter *bound)
{
  bd (b)->insert = iter_off (ins);
  bd (b)->bound = iter_off (bound);
  buffer_push_cursor (b);
}

gboolean gtk_text_buffer_get_selection_bounds (GtkTextBuffer *b, GtkTextIter *start, GtkTextIter *end)
{
  buffer_pull_cursor (b);
  BufferData *d = bd (b);
  int s = qMin (d->insert, d->bound), e = qMax (d->insert, d->bound);
  if (start) iter_init (start, b, s);
  if (end) iter_init (end, b, e);
  return s != e;
}

gboolean gtk_text_buffer_delete_selection (GtkTextBuffer *b, gboolean, gboolean)
{
  GtkTextIter s, e;
  if (!gtk_text_buffer_get_selection_bounds (b, &s, &e)) return FALSE;
  gtk_text_buffer_delete (b, &s, &e);
  return TRUE;
}

gboolean gtk_text_buffer_get_has_selection (GtkTextBuffer *b) { return gtk_text_buffer_get_selection_bounds (b, nullptr, nullptr); }
gboolean gtk_text_buffer_get_modified (GtkTextBuffer *b) { return bd (b)->modified; }
void gtk_text_buffer_set_modified (GtkTextBuffer *b, gboolean setting)
{
  bdoc (b)->setModified (setting);
  buffer_set_modified (b, setting);
}

GtkTextTag *gtk_text_tag_new (const gchar *name) { return (GtkTextTag *) g_object_new (GTK_TYPE_TEXT_TAG, "name", name, nullptr); }

GtkTextTag *gtk_text_buffer_create_tag (GtkTextBuffer *b, const gchar *tag_name, const gchar *first_property_name, ...)
{
  va_list ap;
  va_start (ap, first_property_name);
  auto *t = (GtkTextTag *) g_object_new_valist (GTK_TYPE_TEXT_TAG, first_property_name, ap);
  va_end (ap);
  g_free (t->name);
  t->name = g_strdup (tag_name);
  if (tag_name) {
    if (GtkTextTag *old = bd (b)->tags.take (gtkqt_str (tag_name))) g_object_unref (old);
    bd (b)->tags.insert (gtkqt_str (tag_name), t);
  } else {
    bd (b)->tags.insert (QStringLiteral ("\x01%1").arg ((quintptr) t), t);
  }
  return t;
}

void gtk_text_buffer_apply_tag (GtkTextBuffer *b, GtkTextTag *tag, const GtkTextIter *start, const GtkTextIter *end)
{
  if (tag) g_signal_emit_by_name (b, "apply-tag", tag, start, end);
}

static void restyle (GtkTextBuffer *b, int s, int e, GtkTextTag *add, GtkTextTag *remove);
static void real_remove_tag (GtkTextBuffer *b, GtkTextTag *tag, const GtkTextIter *start, const GtkTextIter *end)
{
  int s = iter_off (start), e = iter_off (end);
  if (e < s) qSwap (s, e);
  restyle (b, s, e, nullptr, tag);
  if (tag->block) {
    QTextBlock last = bdoc (b)->findBlock (e);
    for (QTextBlock bl = bdoc (b)->findBlock (s); bl.isValid (); bl = bl.next ()) {
      QTextBlockFormat bf = bl.blockFormat ();
      for (int id : tag_block (tag).properties ().keys ()) bf.clearProperty (id);
      QTextCursor (bl).setBlockFormat (bf);
      if (bl == last) break;
    }
  }
}

void gtk_text_buffer_remove_tag (GtkTextBuffer *b, GtkTextTag *tag, const GtkTextIter *start, const GtkTextIter *end)
{
  if (tag) g_signal_emit_by_name (b, "remove-tag", tag, start, end);
}

void gtk_text_buffer_remove_tag_by_name (GtkTextBuffer *b, const gchar *name, const GtkTextIter *start, const GtkTextIter *end)
{
  if (GtkTextTag *t = bd (b)->tags.value (gtkqt_str (name))) gtk_text_buffer_remove_tag (b, t, start, end);
}

static QList<GtkTextTag *> tags_at (GtkTextBuffer *b, int off);
static int next_boundary (GtkTextBuffer *b, int off);

static void real_apply_tag (GtkTextBuffer *b, GtkTextTag *tag, const GtkTextIter *start, const GtkTextIter *end)
{
  int s = iter_off (start), e = iter_off (end);
  if (e < s) qSwap (s, e);
  restyle (b, s, e, tag, nullptr);
  if (tag->block) {
    QTextCursor c (bdoc (b));
    c.setPosition (s);
    c.setPosition (e, QTextCursor::KeepAnchor);
    c.mergeBlockFormat (tag_block (tag));
  }
}

void gtk_text_buffer_apply_tag_by_name (GtkTextBuffer *b, const gchar *name, const GtkTextIter *start, const GtkTextIter *end)
{
  if (GtkTextTag *t = bd (b)->tags.value (gtkqt_str (name))) gtk_text_buffer_apply_tag (b, t, start, end);
}

void gtk_text_buffer_remove_all_tags (GtkTextBuffer *b, const GtkTextIter *start, const GtkTextIter *end)
{
  int s = iter_off (start), e = iter_off (end);
  if (e < s) qSwap (s, e);
  /* each tag through remove-tag, as GTK does */
  QList<GtkTextTag *> all;
  for (int p = s; p < e;) {
    int q = qMin (next_boundary (b, p), e);
    for (GtkTextTag *t : tags_at (b, p)) if (!all.contains (t)) all << t;
    if (q <= p) break;
    p = q;
  }
  for (GtkTextTag *t : all) gtk_text_buffer_remove_tag (b, t, start, end);
}

void gtk_text_buffer_begin_user_action (GtkTextBuffer *b)
{
  if (bd (b)->user_action++ == 0) g_signal_emit_by_name (b, "begin-user-action");
}

void gtk_text_buffer_end_user_action (GtkTextBuffer *b)
{
  if (bd (b)->user_action > 0 && --bd (b)->user_action == 0) g_signal_emit_by_name (b, "end-user-action");
}

void gtk_text_buffer_undo (GtkTextBuffer *b) { bdoc (b)->undo (); }
void gtk_text_buffer_redo (GtkTextBuffer *b) { bdoc (b)->redo (); }

static QTextEdit *first_view (GtkTextBuffer *b)
{
  for (const QPointer<QTextEdit> &v : bd (b)->views) if (v) return v;
  return nullptr;
}

static QClipboard::Mode buffer_clip_mode (gpointer clipboard)
{
  return clipboard && clipboard == gtk_clipboard_get (GDK_SELECTION_PRIMARY) && QGuiApplication::clipboard ()->supportsSelection ()
         ? QClipboard::Selection : QClipboard::Clipboard;
}

void gtk_text_buffer_copy_clipboard (GtkTextBuffer *b, gpointer clipboard)
{
  GtkTextIter s, e;
  if (!gtk_text_buffer_get_selection_bounds (b, &s, &e)) return;
  gchar *t = gtk_text_buffer_get_text (b, &s, &e, TRUE);
  QGuiApplication::clipboard ()->setText (QString::fromUtf8 (t), buffer_clip_mode (clipboard));
  g_free (t);
}

void gtk_text_buffer_cut_clipboard (GtkTextBuffer *b, gpointer clipboard, gboolean editable)
{
  gtk_text_buffer_copy_clipboard (b, clipboard);
  gtk_text_buffer_begin_user_action (b);
  gtk_text_buffer_delete_selection (b, TRUE, editable);
  gtk_text_buffer_end_user_action (b);
}

void gtk_text_buffer_paste_clipboard (GtkTextBuffer *b, gpointer clipboard, GtkTextIter *override_location, gboolean editable)
{
  const QMimeData *m = QGuiApplication::clipboard ()->mimeData (buffer_clip_mode (clipboard));
  if (!m || !m->hasText () || !editable) return;
  QByteArray t = m->text ().toUtf8 ();
  gtk_text_buffer_begin_user_action (b);
  if (override_location) gtk_text_buffer_insert (b, override_location, t.constData (), t.size ());
  else {
    gtk_text_buffer_delete_selection (b, TRUE, editable);
    gtk_text_buffer_insert_at_cursor (b, t.constData (), t.size ());
  }
  gtk_text_buffer_end_user_action (b);
}

void gtk_text_buffer_add_selection_clipboard (GtkTextBuffer *, gpointer) {}
void gtk_text_buffer_remove_selection_clipboard (GtkTextBuffer *, gpointer) {}

void gtk_text_buffer_move_mark_by_name (GtkTextBuffer *b, const gchar *name, const GtkTextIter *where)
{
  if (GtkTextMark *m = gtk_text_buffer_get_mark (b, name)) gtk_text_buffer_move_mark (b, m, where);
}

GtkTextMark *gtk_text_buffer_get_mark (GtkTextBuffer *b, const gchar *name)
{
  if (!name) return nullptr;
  if (!strcmp (name, "insert")) return gtk_text_buffer_get_insert (b);
  if (!strcmp (name, "selection_bound")) return gtk_text_buffer_get_selection_bound (b);
  for (GList *l = bd (b)->marks; l; l = l->next)
    if (!g_strcmp0 (mk ((GtkTextMark *) l->data)->name, name)) return (GtkTextMark *) l->data;
  return nullptr;
}

void gtk_text_buffer_delete_mark (GtkTextBuffer *b, GtkTextMark *mark)
{
  BufferData *d = bd (b);
  if (!mark || mark == d->insert_mark || mark == d->bound_mark || !g_list_find (d->marks, mark)) return;
  d->marks = g_list_remove (d->marks, mark);
  mk (mark)->buffer = nullptr;
  g_signal_emit_by_name (b, "mark-deleted", mark);
  g_object_unref (mark);
}

/* a mark made on its own (or a subclass's) put into the buffer */
GtkTextMark *gtk_text_mark_new (const gchar *name, gboolean left_gravity)
{
  return (GtkTextMark *) g_object_new (gtk_text_mark_get_type (), "name", name, "left-gravity", left_gravity, nullptr);
}
void gtk_text_buffer_add_mark (GtkTextBuffer *b, GtkTextMark *mark, const GtkTextIter *where)
{
  MarkData *md = mk (mark);
  if (md->buffer) {
    g_warning ("gtk_text_buffer_add_mark: the mark is already in a buffer");
    return;
  }
  if (md->name)
    if (GtkTextMark *old = gtk_text_buffer_get_mark (b, md->name)) {
      g_warning ("gtk_text_buffer_add_mark: a mark named '%s' is already in the buffer", md->name);
      (void) old;
      return;
    }
  md->buffer = b;
  md->offset = iter_off (where);
  bd (b)->marks = g_list_append (bd (b)->marks, g_object_ref (mark));
  GtkTextIter it;
  iter_init (&it, b, md->offset);
  g_signal_emit_by_name (b, "mark-set", &it, mark);
}

void gtk_text_buffer_delete_mark_by_name (GtkTextBuffer *b, const gchar *name) { gtk_text_buffer_delete_mark (b, gtk_text_buffer_get_mark (b, name)); }

void gtk_text_buffer_get_iter_at_line_index (GtkTextBuffer *b, GtkTextIter *iter, gint line, gint byte_index)
{
  QTextBlock blk = bdoc (b)->findBlockByNumber (qBound (0, line, bdoc (b)->blockCount () - 1));
  QByteArray u = block_text (b, blk).toUtf8 ().left (qMax (0, byte_index));
  iter_init (iter, b, blk.position () + QString::fromUtf8 (u).size ());
}

const gchar *gtk_text_mark_get_name (GtkTextMark *mark) { return mark ? mk (mark)->name : nullptr; }
void gtk_text_mark_set_visible (GtkTextMark *mark, gboolean setting) { if (mark) g_object_set_data (G_OBJECT (mark), "gtkqt-visible", GINT_TO_POINTER (setting)); }
gboolean gtk_text_mark_get_visible (GtkTextMark *mark) { return mark && g_object_get_data (G_OBJECT (mark), "gtkqt-visible"); }
gboolean gtk_text_mark_get_deleted (GtkTextMark *mark) { return !mark || !mk (mark)->buffer; }
GtkTextBuffer *gtk_text_mark_get_buffer (GtkTextMark *mark) { return mark ? mk (mark)->buffer : nullptr; }
gboolean gtk_text_mark_get_left_gravity (GtkTextMark *mark) { return mark && mk (mark)->left_gravity; }

/* ---------- GtkTextIter ---------- */
GType gtk_text_iter_get_type (void)
{
  static GType t = 0;
  if (!t) t = g_boxed_type_register_static ("GtkTextIter", (GBoxedCopyFunc) gtk_text_iter_copy, (GBoxedFreeFunc) gtk_text_iter_free);
  return t;
}

static GtkTextBuffer *ib (const GtkTextIter *it) { return (GtkTextBuffer *) it->buffer; }

GtkTextBuffer *gtk_text_iter_get_buffer (const GtkTextIter *iter) { return ib (iter); }
GtkTextIter *gtk_text_iter_copy (const GtkTextIter *iter) { return (GtkTextIter *) g_memdup2 (iter, sizeof (GtkTextIter)); }
void gtk_text_iter_free (GtkTextIter *iter) { g_free (iter); }
gint gtk_text_iter_get_offset (const GtkTextIter *iter) { return u2c (ib (iter), iter->offset); }
void gtk_text_iter_set_offset (GtkTextIter *iter, gint char_offset)
{
  iter_init (iter, ib (iter), char_offset < 0 ? end_offset (ib (iter)) : c2u (ib (iter), char_offset));
}
gint gtk_text_iter_get_line (const GtkTextIter *iter) { return bdoc (ib (iter))->findBlock (iter->offset).blockNumber (); }

gint gtk_text_iter_get_line_offset (const GtkTextIter *iter)
{
  return u2c (ib (iter), iter->offset) - u2c (ib (iter), bdoc (ib (iter))->findBlock (iter->offset).position ());
}

gunichar gtk_text_iter_get_char (const GtkTextIter *iter)
{
  return char_at (ib (iter), iter->offset);
}

gchar *gtk_text_iter_get_text (const GtkTextIter *start, const GtkTextIter *end)
{
  return gtk_text_buffer_get_text (ib (start), start, end, TRUE);
}

static gboolean iter_move (GtkTextIter *iter, int to)
{
  int e = end_offset (ib (iter));
  to = qBound (0, to, e);
  bool moved = to != iter->offset;
  iter->offset = to;
  return moved && to != e;
}

gboolean gtk_text_iter_forward_char (GtkTextIter *iter) { return iter_move (iter, u_step (ib (iter), iter->offset, 1)); }
gboolean gtk_text_iter_backward_char (GtkTextIter *iter)
{
  int o = iter->offset;
  iter_move (iter, u_step (ib (iter), o, -1));
  return iter->offset != o;
}
gboolean gtk_text_iter_forward_chars (GtkTextIter *iter, gint count)
{
  if (count < 0) return gtk_text_iter_backward_chars (iter, -count);
  return iter_move (iter, u_step (ib (iter), iter->offset, count));
}
gboolean gtk_text_iter_backward_chars (GtkTextIter *iter, gint count)
{
  if (count < 0) return gtk_text_iter_forward_chars (iter, -count);
  int o = iter->offset;
  iter_move (iter, u_step (ib (iter), o, -count));
  return iter->offset != o;
}

gboolean gtk_text_iter_forward_line (GtkTextIter *iter)
{
  QTextBlock next = bdoc (ib (iter))->findBlock (iter->offset).next ();
  if (!next.isValid ()) { iter->offset = end_offset (ib (iter)); return FALSE; }
  iter->offset = next.position ();
  return TRUE;
}

gboolean gtk_text_iter_backward_line (GtkTextIter *iter)
{
  QTextBlock blk = bdoc (ib (iter))->findBlock (iter->offset);
  QTextBlock prev = blk.previous ();
  int o = iter->offset;
  iter->offset = prev.isValid () ? prev.position () : 0;
  return iter->offset != o;
}

gboolean gtk_text_iter_forward_to_line_end (GtkTextIter *iter)
{
  GtkTextBuffer *b = ib (iter);
  auto line_end = [b] (const QTextBlock &blk) {
    int e = blk.position () + blk.length () - 1;
    return e > blk.position () && char_at (b, e - 1) == '\r' && bdoc (b)->characterAt (e - 1) == CR_CHAR ? e - 1 : e;
  };
  QTextBlock blk = bdoc (b)->findBlock (iter->offset);
  int o = iter->offset;
  iter->offset = line_end (blk);
  if (iter->offset <= o) {
    if (!gtk_text_iter_forward_line (iter)) return FALSE;
    blk = bdoc (b)->findBlock (iter->offset);
    iter->offset = line_end (blk);
  }
  return iter->offset != end_offset (ib (iter));
}

void gtk_text_iter_forward_to_end (GtkTextIter *iter) { iter->offset = end_offset (ib (iter)); }
gboolean gtk_text_iter_is_start (const GtkTextIter *iter) { return iter->offset == 0; }
gboolean gtk_text_iter_is_end (const GtkTextIter *iter) { return iter->offset >= end_offset (ib (iter)); }
gboolean gtk_text_iter_starts_line (const GtkTextIter *iter) { return gtk_text_iter_get_line_offset (iter) == 0; }

gboolean gtk_text_iter_ends_line (const GtkTextIter *iter)
{
  gunichar c = gtk_text_iter_get_char (iter);
  /* between the "\r" and "\n" of a line end is not at the end */
  if (c == '\n' && iter->offset > 0 && char_at (ib (iter), iter->offset - 1) == '\r' &&
      bdoc (ib (iter))->characterAt (iter->offset - 1) == CR_CHAR)
    return FALSE;
  return c == '\n' || c == '\r' || c == 0 || c == 0x2029;
}

gboolean gtk_text_iter_equal (const GtkTextIter *lhs, const GtkTextIter *rhs) { return lhs->offset == rhs->offset; }
gint gtk_text_iter_compare (const GtkTextIter *lhs, const GtkTextIter *rhs) { return lhs->offset < rhs->offset ? -1 : lhs->offset > rhs->offset; }

gboolean gtk_text_iter_forward_search (const GtkTextIter *iter, const gchar *str, GtkTextSearchFlags flags,
                                       GtkTextIter *match_start, GtkTextIter *match_end, const GtkTextIter *limit)
{
  QString text = gtkqt_text_range (ib (iter), 0, end_offset (ib (iter))), needle = gtkqt_str (str);
  int i = text.indexOf (needle, iter->offset, flags & GTK_TEXT_SEARCH_CASE_INSENSITIVE ? Qt::CaseInsensitive : Qt::CaseSensitive);
  if (i < 0 || (limit && i + needle.size () > limit->offset)) return FALSE;
  if (match_start) iter_init (match_start, ib (iter), i);
  if (match_end) iter_init (match_end, ib (iter), i + needle.size ());
  return TRUE;
}

gboolean gtk_text_iter_backward_search (const GtkTextIter *iter, const gchar *str, GtkTextSearchFlags flags,
                                        GtkTextIter *match_start, GtkTextIter *match_end, const GtkTextIter *limit)
{
  QString text = gtkqt_text_range (ib (iter), 0, end_offset (ib (iter))), needle = gtkqt_str (str);
  int from = iter->offset - needle.size ();
  if (from < 0) return FALSE;
  int i = text.lastIndexOf (needle, from, flags & GTK_TEXT_SEARCH_CASE_INSENSITIVE ? Qt::CaseInsensitive : Qt::CaseSensitive);
  if (i < 0 || (limit && i < limit->offset)) return FALSE;
  if (match_start) iter_init (match_start, ib (iter), i);
  if (match_end) iter_init (match_end, ib (iter), i + needle.size ());
  return TRUE;
}

gchar *gtk_text_iter_get_slice (const GtkTextIter *start, const GtkTextIter *end) { return gtk_text_iter_get_text (start, end); }
gchar *gtk_text_iter_get_visible_slice (const GtkTextIter *start, const GtkTextIter *end) { return gtk_text_iter_get_text (start, end); }
gchar *gtk_text_iter_get_visible_text (const GtkTextIter *start, const GtkTextIter *end) { return gtk_text_iter_get_text (start, end); }

gboolean gtk_text_iter_in_range (const GtkTextIter *iter, const GtkTextIter *start, const GtkTextIter *end)
{
  return iter->offset >= start->offset && iter->offset < end->offset;
}

void gtk_text_iter_order (GtkTextIter *first, GtkTextIter *second)
{
  if (first->offset > second->offset) { GtkTextIter t = *first; *first = *second; *second = t; }
}

void gtk_text_iter_set_line (GtkTextIter *iter, gint line)
{
  QTextDocument *doc = bdoc (ib (iter));
  if (line >= doc->blockCount ()) { iter->offset = end_offset (ib (iter)); return; }
  iter_init (iter, ib (iter), doc->findBlockByNumber (qMax (0, line)).position ());
}

void gtk_text_iter_set_line_offset (GtkTextIter *iter, gint char_on_line)
{
  QTextBlock blk = bdoc (ib (iter))->findBlock (iter->offset);
  int u = c2u (ib (iter), u2c (ib (iter), blk.position ()) + qMax (0, char_on_line));
  iter_init (iter, ib (iter), qMin (u, blk.position () + blk.length () - 1));
}
void gtk_text_iter_set_visible_line_offset (GtkTextIter *iter, gint c) { gtk_text_iter_set_line_offset (iter, c); }
gint gtk_text_iter_get_visible_line_offset (const GtkTextIter *iter) { return gtk_text_iter_get_line_offset (iter); }

gint gtk_text_iter_get_chars_in_line (const GtkTextIter *iter)
{
  QTextBlock blk = bdoc (ib (iter))->findBlock (iter->offset);
  /* includes the paragraph delimiter, except on the last line */
  int n = blk.next ().isValid () ? blk.length () : blk.length () - 1;
  return u2c (ib (iter), blk.position () + n) - u2c (ib (iter), blk.position ());
}

gint gtk_text_iter_get_line_index (const GtkTextIter *iter)
{
  QTextBlock blk = bdoc (ib (iter))->findBlock (iter->offset);
  return block_text (ib (iter), blk).left (iter->offset - blk.position ()).toUtf8 ().size ();
}

gboolean gtk_text_iter_forward_lines (GtkTextIter *iter, gint count)
{
  if (count < 0) return gtk_text_iter_backward_lines (iter, -count);
  gboolean moved = FALSE;
  for (int i = 0; i < count; i++) if (gtk_text_iter_forward_line (iter)) moved = TRUE; else break;
  return moved && !gtk_text_iter_is_end (iter);
}

gboolean gtk_text_iter_backward_lines (GtkTextIter *iter, gint count)
{
  if (count < 0) return gtk_text_iter_forward_lines (iter, -count);
  gboolean moved = FALSE;
  for (int i = 0; i < count; i++) if (gtk_text_iter_backward_line (iter)) moved = TRUE; else break;
  return moved;
}

/* cursor positions are grapheme boundaries (a letter and its combining
 * marks are one; so is "\r\n", GTK's rule) */
static PangoLogAttr attr_at (GtkTextBuffer *b, int off);
static bool grapheme_boundary (GtkTextBuffer *b, int off)
{
  if (off > 0 && off < end_offset (b)) return attr_at (b, off).is_cursor_position;
  QTextDocument *doc = bdoc (b);
  if (off <= 0 || off >= end_offset (b)) return true;
  QTextBlock bl = doc->findBlock (off);
  int rel = off - bl.position ();
  if (rel == 0) {
    /* between "\r" ending the previous line and the paragraph separator */
    return true;
  }
  QString t = block_text (b, bl);
  /* "\r" ending a paragraph: the separator after it is its "\n" */
  if (rel >= t.size ()) return !(t.endsWith ('\r') && bl.next ().isValid ());
  if (t[rel - 1] == '\r' && t[rel] == '\n') return false;
  QTextBoundaryFinder f (QTextBoundaryFinder::Grapheme, t);
  f.setPosition (rel);
  return f.isAtBoundary ();
}
gboolean gtk_text_iter_forward_cursor_position (GtkTextIter *iter)
{
  GtkTextBuffer *b = ib (iter);
  int end = end_offset (b), o = iter->offset;
  if (o >= end) return FALSE;
  do o++; while (o < end && !grapheme_boundary (b, o));
  iter->offset = o;
  return o < end;
}
gboolean gtk_text_iter_backward_cursor_position (GtkTextIter *iter)
{
  GtkTextBuffer *b = ib (iter);
  int o = iter->offset;
  if (o <= 0) return FALSE;
  do o--; while (o > 0 && !grapheme_boundary (b, o));
  iter->offset = o;
  return TRUE;
}
gboolean gtk_text_iter_is_cursor_position (const GtkTextIter *iter) { return grapheme_boundary (ib (iter), iter->offset); }

/* no text is invisible here: the visible moves are the plain ones */
gboolean gtk_text_iter_forward_visible_cursor_position (GtkTextIter *iter) { return gtk_text_iter_forward_cursor_position (iter); }
gboolean gtk_text_iter_backward_visible_cursor_position (GtkTextIter *iter) { return gtk_text_iter_backward_cursor_position (iter); }
gboolean gtk_text_iter_forward_visible_cursor_positions (GtkTextIter *iter, gint count) { return gtk_text_iter_forward_cursor_positions (iter, count); }
gboolean gtk_text_iter_backward_visible_cursor_positions (GtkTextIter *iter, gint count) { return gtk_text_iter_backward_cursor_positions (iter, count); }
gboolean gtk_text_iter_forward_visible_word_end (GtkTextIter *iter) { return gtk_text_iter_forward_word_end (iter); }
gboolean gtk_text_iter_backward_visible_word_start (GtkTextIter *iter) { return gtk_text_iter_backward_word_start (iter); }
gboolean gtk_text_iter_forward_visible_word_ends (GtkTextIter *iter, gint count) { return gtk_text_iter_forward_word_ends (iter, count); }
gboolean gtk_text_iter_backward_visible_word_starts (GtkTextIter *iter, gint count) { return gtk_text_iter_backward_word_starts (iter, count); }
gboolean gtk_text_iter_forward_visible_line (GtkTextIter *iter) { return gtk_text_iter_forward_line (iter); }
gboolean gtk_text_iter_backward_visible_line (GtkTextIter *iter) { return gtk_text_iter_backward_line (iter); }
gboolean gtk_text_iter_forward_visible_lines (GtkTextIter *iter, gint count) { return gtk_text_iter_forward_lines (iter, count); }
gboolean gtk_text_iter_backward_visible_lines (GtkTextIter *iter, gint count) { return gtk_text_iter_backward_lines (iter, count); }
gint gtk_text_iter_get_visible_line_index (const GtkTextIter *iter) { return gtk_text_iter_get_line_index (iter); }

/* in bytes of UTF-8, as GTK counts them; the line's end included */
gint gtk_text_iter_get_bytes_in_line (const GtkTextIter *iter)
{
  QTextBlock blk = bdoc (ib (iter))->findBlock (iter->offset);
  int n = block_text (ib (iter), blk).toUtf8 ().size ();
  return blk.next ().isValid () ? n + 1 : n;
}
void gtk_text_iter_set_line_index (GtkTextIter *iter, gint byte_on_line)
{
  QTextBlock blk = bdoc (ib (iter))->findBlock (iter->offset);
  QByteArray u = block_text (ib (iter), blk).toUtf8 ();
  if (byte_on_line > u.size ()) {
    /* the line's end (its newline) */
    iter->offset = blk.position () + blk.text ().size () + (byte_on_line > u.size () && blk.next ().isValid () ? 1 : 0);
    if (iter->offset > end_offset (ib (iter))) iter->offset = end_offset (ib (iter));
    return;
  }
  iter->offset = blk.position () + QString::fromUtf8 (u.left (qMax (0, byte_on_line))).size ();
}
void gtk_text_iter_set_visible_line_index (GtkTextIter *iter, gint byte_on_line) { gtk_text_iter_set_line_index (iter, byte_on_line); }

gboolean gtk_text_iter_forward_word_ends (GtkTextIter *iter, gint count)
{
  gboolean r = FALSE;
  for (int i = 0; i < count; i++) r = gtk_text_iter_forward_word_end (iter);
  return r;
}
gboolean gtk_text_iter_backward_word_starts (GtkTextIter *iter, gint count)
{
  gboolean r = FALSE;
  for (int i = 0; i < count; i++) r = gtk_text_iter_backward_word_start (iter);
  return r;
}

/* ---------- words, sentences, cursor positions: Pango's rules over each
 * line (with its line end), as GTK takes them ---------- */
static QVector<PangoLogAttr> line_attrs (GtkTextBuffer *b, const QTextBlock &bl, int *n)
{
  QString t = block_text (b, bl);
  if (bl.next ().isValid ()) t += bl.blockFormat ().boolProperty (TERM_CR_PROPERTY) ? QChar ('\r') : QChar ('\n');
  QByteArray u = t.toUtf8 ();
  int chars = g_utf8_strlen (u.constData (), u.size ());
  QVector<PangoLogAttr> attrs (chars + 1);
  pango_get_log_attrs (u.constData (), u.size (), -1, pango_language_get_default (), attrs.data (), chars + 1);
  *n = chars;
  return attrs;
}
static PangoLogAttr attr_at (GtkTextBuffer *b, int off)
{
  QTextBlock bl = bdoc (b)->findBlock (off);
  int n = 0;
  QVector<PangoLogAttr> a = line_attrs (b, bl, &n);
  int rel = qBound (0, u2c (b, off) - u2c (b, bl.position ()), n);   /* Pango's are per character */
  return a[rel];
}
typedef bool (*AttrFinder) (const PangoLogAttr *attrs, int offset, int len, int *found, bool moved);
static bool word_end_f (const PangoLogAttr *a, int off, int len, int *found, bool moved)
{
  if (!moved) off++;
  while (off < len && !a[off].is_word_end) off++;
  *found = off;
  return off < len;
}
static bool word_start_f (const PangoLogAttr *a, int off, int, int *found, bool moved)
{
  if (!moved) off--;
  while (off > 0 && !a[off].is_word_start) off--;
  *found = off;
  return off >= 0 && a[off].is_word_start;
}
static bool sentence_end_f (const PangoLogAttr *a, int off, int len, int *found, bool moved)
{
  if (!moved) off++;
  while (off < len && !a[off].is_sentence_end) off++;
  *found = off;
  return off < len;
}
static bool sentence_start_f (const PangoLogAttr *a, int off, int, int *found, bool moved)
{
  if (!moved) off--;
  while (off > 0 && !a[off].is_sentence_start) off--;
  *found = off;
  return off >= 0 && a[off].is_sentence_start;
}
/* from the iter's line on, line by line, as GTK's find_by_log_attrs */
static gboolean find_by_attrs (GtkTextIter *iter, AttrFinder f, bool forward)
{
  GtkTextBuffer *b = ib (iter);
  int orig = iter->offset, end = end_offset (b);
  QTextBlock bl = bdoc (b)->findBlock (orig);
  /* Pango's attributes are per character: offsets in the line by character */
  int off = u2c (b, orig) - u2c (b, bl.position ());
  bool moved = false;
  while (bl.isValid ()) {
    int n = 0, found = 0;
    QVector<PangoLogAttr> a = line_attrs (b, bl, &n);
    if (f (a.data (), qBound (forward ? -1 : 0, off, n), n + 1, &found, moved)) {
      iter->offset = qMin (c2u (b, u2c (b, bl.position ()) + found), end);
      return iter->offset != orig && (!forward || iter->offset != end);
    }
    if (forward) { bl = bl.next (); off = 0; }
    else {
      bl = bl.previous ();
      if (bl.isValid ()) { int pn = 0; line_attrs (b, bl, &pn); off = pn; }
    }
    moved = true;
  }
  /* none: the iter stays where it was, as GTK's does */
  return FALSE;
}
gboolean gtk_text_iter_forward_word_end (GtkTextIter *iter) { return find_by_attrs (iter, word_end_f, true); }
gboolean gtk_text_iter_backward_word_start (GtkTextIter *iter) { return find_by_attrs (iter, word_start_f, false); }
gboolean gtk_text_iter_forward_sentence_end (GtkTextIter *iter) { return find_by_attrs (iter, sentence_end_f, true); }
gboolean gtk_text_iter_backward_sentence_start (GtkTextIter *iter) { return find_by_attrs (iter, sentence_start_f, false); }
gboolean gtk_text_iter_starts_word (const GtkTextIter *iter) { return attr_at (ib (iter), iter->offset).is_word_start; }
gboolean gtk_text_iter_ends_word (const GtkTextIter *iter) { return attr_at (ib (iter), iter->offset).is_word_end; }
gboolean gtk_text_iter_starts_sentence (const GtkTextIter *iter) { return attr_at (ib (iter), iter->offset).is_sentence_start; }
gboolean gtk_text_iter_ends_sentence (const GtkTextIter *iter) { return attr_at (ib (iter), iter->offset).is_sentence_end; }
static bool inside_f (GtkTextBuffer *b, int offset, bool word)
{
  QTextBlock bl = bdoc (b)->findBlock (offset);
  int n = 0;
  QVector<PangoLogAttr> a = line_attrs (b, bl, &n);
  int off = qBound (0, u2c (b, offset) - u2c (b, bl.position ()), n);
  if (word) while (off >= 0 && !(a[off].is_word_start || a[off].is_word_end)) off--;
  else while (off >= 0 && !(a[off].is_sentence_start || a[off].is_sentence_end)) off--;
  return off >= 0 && (word ? a[off].is_word_start : a[off].is_sentence_start);
}
gboolean gtk_text_iter_inside_word (const GtkTextIter *iter) { return inside_f (ib (iter), iter->offset, true); }
gboolean gtk_text_iter_inside_sentence (const GtkTextIter *iter) { return inside_f (ib (iter), iter->offset, false); }
gboolean gtk_text_iter_forward_sentence_ends (GtkTextIter *iter, gint count)
{
  gboolean r = FALSE;
  for (int i = 0; i < count; i++) r = gtk_text_iter_forward_sentence_end (iter);
  return r;
}
gboolean gtk_text_iter_backward_sentence_starts (GtkTextIter *iter, gint count)
{
  gboolean r = FALSE;
  for (int i = 0; i < count; i++) r = gtk_text_iter_backward_sentence_start (iter);
  return r;
}

gboolean gtk_text_iter_forward_find_char (GtkTextIter *iter, GtkTextCharPredicate pred, gpointer data, const GtkTextIter *limit)
{
  int lim = limit ? limit->offset : end_offset (ib (iter));
  while (iter->offset < lim) {
    iter->offset = u_step (ib (iter), iter->offset, 1);
    if (iter->offset >= lim) break;
    if (pred (gtk_text_iter_get_char (iter), data)) return TRUE;
  }
  iter->offset = lim;
  return FALSE;
}

gboolean gtk_text_iter_backward_find_char (GtkTextIter *iter, GtkTextCharPredicate pred, gpointer data, const GtkTextIter *limit)
{
  int lim = limit ? limit->offset : 0;
  while (iter->offset > lim) {
    iter->offset = qMax (lim, u_step (ib (iter), iter->offset, -1));
    if (pred (gtk_text_iter_get_char (iter), data)) return TRUE;
  }
  iter->offset = lim;
  return FALSE;
}

gboolean gtk_text_iter_editable (const GtkTextIter *, gboolean default_setting) { return default_setting; }
gboolean gtk_text_iter_can_insert (const GtkTextIter *, gboolean default_editability) { return default_editability; }

} /* extern "C" */

/* ======================================================================
 * GtkTextView: a QTextEdit. Typing, deleting, cut and paste go through the
 * buffer (insert-text / delete-range signals, user actions) as in GTK, and
 * the GTK 2 border windows (line numbers ...) are QWidgets in the
 * scroll area's viewport margins whose expose-event the program draws.
 * ====================================================================== */
static GtkTextBuffer *view_buffer (GtkTextView *v) { return v ? v->buffer : nullptr; }

static int border_index (GtkTextWindowType t)
{
  switch (t) {
  case GTK_TEXT_WINDOW_LEFT: return 0;
  case GTK_TEXT_WINDOW_RIGHT: return 1;
  case GTK_TEXT_WINDOW_TOP: return 2;
  case GTK_TEXT_WINDOW_BOTTOM: return 3;
  default: return -1;
  }
}

class GtkQtTextEdit;

class GtkQtTextBorder : public QWidget {
public:
  GtkQtTextBorder (GtkQtTextEdit *edit, GtkTextWindowType type);
  ~GtkQtTextBorder () override;
  GtkQtTextEdit *edit;
  GtkTextWindowType type;
  GdkWindow *gdkwin;
protected:
  void paintEvent (QPaintEvent *e) override;
};

class GtkQtTextEdit : public QTextEdit {
public:
  GtkWidget *gw;
  int sizes[4] = { 0, 0, 0, 0 };
  GtkQtTextBorder *borders[4] = { nullptr, nullptr, nullptr, nullptr };
  GdkWindow *text_window = nullptr;
  bool overwrite = false;

  explicit GtkQtTextEdit (GtkWidget *w) : gw (w)
  {
    setAcceptRichText (false);
    QObject::connect (verticalScrollBar (), &QScrollBar::valueChanged, this, [this] { update_borders (true, false); });
    QObject::connect (horizontalScrollBar (), &QScrollBar::valueChanged, this, [this] { update_borders (false, true); });
  }
  ~GtkQtTextEdit () override
  {
    if (text_window) { text_window->qw = nullptr; text_window->widget = nullptr; g_object_unref (text_window); }
  }

  GtkTextView *view () const { return gw && gw->priv && !gw->priv->destroyed ? GTK_TEXT_VIEW (gw) : nullptr; }
  void paintEvent (QPaintEvent *e) override;
  void paint_layer (QPaintEvent *e, int layer);

  /* in a GtkScrolledWindow the view scrolls; elsewhere GTK gives it the
     size of its text */
  bool scrolled () const { return gw && gw->parent && GTK_IS_SCROLLED_WINDOW (gw->parent); }
  QSize text_size () const
  {
    QSizeF doc = document ()->documentLayout ()->documentSize ();
    qreal w = lineWrapMode () == QTextEdit::NoWrap ? document ()->idealWidth () : doc.width ();
    return QSize ((int) std::ceil (w), (int) std::ceil (doc.height ()));
  }
  QSize sizeHint () const override
  {
    QSize h = qt_size_hint (), ch;
    if (gw && gw->priv && !gw->priv->destroyed && gtkqt_class_size (gw, h, QTextEdit::minimumSizeHint (), &ch, nullptr)) return ch;
    return h;
  }
  QSize minimumSizeHint () const override
  {
    QSize m = QTextEdit::minimumSizeHint (), cm;
    if (gw && gw->priv && !gw->priv->destroyed && gtkqt_class_size (gw, qt_size_hint (), m, nullptr, &cm)) return cm;
    return m;
  }
  QSize qt_size_hint () const
  {
    if (scrolled ()) return QTextEdit::sizeHint ();
    QSize t = text_size ();
    int f = frameWidth () * 2;
    QMargins m = viewportMargins ();
    if (lineWrapMode () != QTextEdit::NoWrap) t.setWidth (QTextEdit::sizeHint ().width () - f - m.left () - m.right ());
    return QSize (t.width () + f + m.left () + m.right (), t.height () + f + m.top () + m.bottom ());
  }
  /* GTK 2's width / height fields: the size of the text; a new size is a
     new size request */
  void text_size_changed ()
  {
    GtkTextView *v = view ();
    if (!v) return;
    QSize t = text_size ();
    if (t.width () == v->width && t.height () == v->height) return;
    v->width = t.width ();
    v->height = t.height ();
    if (!scrolled ()) {
      updateGeometry ();
      gtkqt_queue_check_resize (gw);
    }
  }

  void update_borders (bool vertical, bool horizontal)
  {
    for (int i = 0; i < 4; i++)
      if (borders[i] && ((i < 2 && vertical) || (i >= 2 && horizontal))) borders[i]->update ();
  }

  void set_border (int i, int size)
  {
    if (size < 0) size = 0;
    if (sizes[i] == size && (size == 0 || borders[i])) return;
    sizes[i] = size;
    if (size > 0 && !borders[i]) {
      static const GtkTextWindowType types[4] = { GTK_TEXT_WINDOW_LEFT, GTK_TEXT_WINDOW_RIGHT, GTK_TEXT_WINDOW_TOP, GTK_TEXT_WINDOW_BOTTOM };
      borders[i] = new GtkQtTextBorder (this, types[i]);
    }
    setViewportMargins (sizes[0], sizes[2], sizes[1], sizes[3]);
    layout_borders ();
  }

  void layout_borders ()
  {
    QRect vp = viewport ()->geometry ();
    for (int i = 0; i < 4; i++) {
      if (!borders[i]) continue;
      QRect r;
      if (i == 0) r = QRect (vp.left () - sizes[0], vp.top (), sizes[0], vp.height ());
      else if (i == 1) r = QRect (vp.right () + 1, vp.top (), sizes[1], vp.height ());
      else if (i == 2) r = QRect (vp.left (), vp.top () - sizes[2], vp.width (), sizes[2]);
      else r = QRect (vp.left (), vp.bottom () + 1, vp.width (), sizes[3]);
      borders[i]->setGeometry (r);
      borders[i]->setVisible (sizes[i] > 0);
    }
  }

  /* typed text: replaces the selection, like GTK's insert-at-cursor */
  void commit (const QString &text)
  {
    GtkTextView *v = view ();
    if (!v || isReadOnly ()) return;
    GtkTextBuffer *b = view_buffer (v);
    QByteArray u = text.toUtf8 ();
    gtk_text_buffer_begin_user_action (b);
    gboolean had_selection = gtk_text_buffer_delete_selection (b, TRUE, TRUE);
    if (!had_selection && overwrite) {
      GtkTextIter s, e;
      gtk_text_buffer_get_iter_at_mark (b, &s, gtk_text_buffer_get_insert (b));
      e = s;
      if (!gtk_text_iter_ends_line (&e)) {
        gtk_text_iter_forward_char (&e);
        gtk_text_buffer_delete_interactive (b, &s, &e, TRUE);
      }
    }
    gtk_text_buffer_insert_interactive_at_cursor (b, u.constData (), u.size (), TRUE);
    gtk_text_buffer_end_user_action (b);
    ensureCursorVisible ();
  }

  /* Backspace / Delete, optionally by word */
  void delete_from_cursor (bool forward, bool word)
  {
    GtkTextView *v = view ();
    if (!v || isReadOnly ()) return;
    GtkTextBuffer *b = view_buffer (v);
    gtk_text_buffer_begin_user_action (b);
    if (!gtk_text_buffer_delete_selection (b, TRUE, TRUE)) {
      QTextCursor c = textCursor ();
      int pos = c.position ();
      c.movePosition (forward ? (word ? QTextCursor::NextWord : QTextCursor::NextCharacter)
                              : (word ? QTextCursor::PreviousWord : QTextCursor::PreviousCharacter));
      int other = c.position ();
      if (other != pos) {
        GtkTextIter s, e;
        gtk_text_buffer_get_iter_at_offset (b, &s, qMin (pos, other));
        gtk_text_buffer_get_iter_at_offset (b, &e, qMax (pos, other));
        gtk_text_buffer_delete_interactive (b, &s, &e, TRUE);
      }
    }
    gtk_text_buffer_end_user_action (b);
    ensureCursorVisible ();
  }

protected:
  bool event (QEvent *e) override
  {
    if (e->type () == QEvent::ShortcutOverride) {
      /* GTK: window accelerators win over the text view, except for typing */
      auto *ke = static_cast<QKeyEvent *> (e);
      Qt::KeyboardModifiers m = ke->modifiers () & ~(Qt::ShiftModifier | Qt::KeypadModifier);
      if (!ke->text ().isEmpty () && ke->text ().at (0).isPrint () && m == Qt::NoModifier) { e->accept (); return true; }
      e->ignore ();
      return false;
    }
    return QTextEdit::event (e);
  }

  void keyPressEvent (QKeyEvent *e) override
  {
    GtkTextView *v = view ();
    if (!v) { QTextEdit::keyPressEvent (e); return; }
    Qt::KeyboardModifiers m = e->modifiers () & ~Qt::KeypadModifier;
    bool ctrl = m & Qt::ControlModifier;
    if (e->matches (QKeySequence::Cut)) { g_signal_emit_by_name (v, "cut-clipboard"); return; }
    if (e->matches (QKeySequence::Copy)) { g_signal_emit_by_name (v, "copy-clipboard"); return; }
    if (e->matches (QKeySequence::Paste)) { g_signal_emit_by_name (v, "paste-clipboard"); return; }
    if ((e->matches (QKeySequence::Undo) || e->matches (QKeySequence::Redo)) && gtkqt_api < 4) return;
    if (isReadOnly ()) { QTextEdit::keyPressEvent (e); return; }
    switch (e->key ()) {
    case Qt::Key_Backspace:
      if (!(m & ~(Qt::ControlModifier | Qt::ShiftModifier))) { delete_from_cursor (false, ctrl); return; }
      break;
    case Qt::Key_Delete:
      if (!(m & ~Qt::ControlModifier)) { delete_from_cursor (true, ctrl); return; }
      break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
      if (!(m & ~Qt::ShiftModifier)) { commit (QStringLiteral ("\n")); return; }
      break;
    case Qt::Key_Tab:
      if (m == Qt::NoModifier && !tabChangesFocus ()) { commit (QStringLiteral ("\t")); return; }
      break;
    case Qt::Key_Insert:
      if (m == Qt::NoModifier) { g_signal_emit_by_name (v, "toggle-overwrite"); return; }
      break;
    default:
      break;
    }
    QString t = e->text ();
    if (!t.isEmpty () && t.at (0).isPrint () && !(m & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
      commit (t);
      return;
    }
    QTextEdit::keyPressEvent (e);
  }

  void inputMethodEvent (QInputMethodEvent *e) override
  {
    if (!e->commitString ().isEmpty () && e->preeditString ().isEmpty () && e->replacementLength () == 0 && view ()) {
      commit (e->commitString ());
      e->accept ();
      return;
    }
    QTextEdit::inputMethodEvent (e);
  }

  void insertFromMimeData (const QMimeData *source) override
  {
    if (source && source->hasText () && view ()) commit (source->text ());
  }

  /* GTK's popup: a GtkMenu with the standard items, attached to the view;
   * programs add to it or replace its items in populate-popup (and when
   * it shows), so it is a real GtkMenu kept until the next popup */
  void contextMenuEvent (QContextMenuEvent *e) override
  {
    GtkTextView *v = view ();
    if (!v) return;
    GtkTextBuffer *b = view_buffer (v);
    bool sel = gtk_text_buffer_get_has_selection (b), ro = isReadOnly ();
    GtkWidget *menu = gtk_menu_new ();
    g_object_ref_sink (menu);
    gtk_menu_attach_to_widget (GTK_MENU (menu), gw, nullptr);
    auto add = [&] (const char *label, const char *signal, bool sensitive) {
      GtkWidget *item = gtk_menu_item_new_with_mnemonic (label);
      gtk_widget_set_sensitive (item, sensitive);
      g_object_set_data_full (G_OBJECT (item), "gtkqt-view-signal", g_strdup (signal), g_free);
      g_signal_connect (item, "activate", G_CALLBACK (+[] (GtkWidget *it, GtkWidget *view) {
        const char *sig = (const char *) g_object_get_data (G_OBJECT (it), "gtkqt-view-signal");
        GtkTextBuffer *buf = view_buffer (GTK_TEXT_VIEW (view));
        if (!strcmp (sig, "delete")) gtk_text_buffer_delete_selection (buf, TRUE, gtk_text_view_get_editable (GTK_TEXT_VIEW (view)));
        else if (!strcmp (sig, "select-all")) g_signal_emit_by_name (view, "select-all", TRUE);
        else g_signal_emit_by_name (view, sig);
      }), gw);
      gtk_widget_show (item);
      gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
    };
    const QMimeData *clip = QGuiApplication::clipboard ()->mimeData ();
    add ("Cu_t", "cut-clipboard", sel && !ro);
    add ("_Copy", "copy-clipboard", sel);
    add ("_Paste", "paste-clipboard", !ro && clip && clip->hasText ());
    add ("_Delete", "delete", sel && !ro);
    GtkWidget *sep = gtk_separator_menu_item_new ();
    gtk_widget_show (sep);
    gtk_menu_shell_append (GTK_MENU_SHELL (menu), sep);
    add ("Select _All", "select-all", gtk_text_buffer_get_char_count (b) > 0);
    g_signal_emit_by_name (gw, "populate-popup", menu);
    /* the previous popup goes now; this one stays while it may be open */
    g_object_set_data_full (G_OBJECT (gw), "gtkqt-popup-menu", menu, [] (gpointer m) {
      gtk_widget_destroy (GTK_WIDGET (m));
      g_object_unref (m);
    });
    if (auto *qm = gtkqt_q<QMenu> (menu)) qm->popup (e->globalPos ());
  }

  void resizeEvent (QResizeEvent *e) override
  {
    QTextEdit::resizeEvent (e);
    layout_borders ();
  }
};

GtkQtTextBorder::GtkQtTextBorder (GtkQtTextEdit *e, GtkTextWindowType t) : QWidget (e), edit (e), type (t)
{
  gdkwin = gtkqt_drawable_new (GTKQT_DRAWABLE_TEXT_BORDER, e->gw);
  gdkwin->text_window_type = t;
  gdkwin->qw = this;
  setAutoFillBackground (false);
}

GtkQtTextBorder::~GtkQtTextBorder ()
{
  gdkwin->qw = nullptr;
  gdkwin->widget = nullptr;
  g_object_unref (gdkwin);
}

void GtkQtTextBorder::paintEvent (QPaintEvent *e)
{
  qreal dpr = devicePixelRatioF ();
  QImage img (size () * dpr, QImage::Format_ARGB32_Premultiplied);
  img.setDevicePixelRatio (dpr);
  img.fill (palette ().color (QPalette::Window));
  GtkTextView *v = edit->view ();
  if (v) {
    cairo_surface_t *s = cairo_image_surface_create_for_data (img.bits (), CAIRO_FORMAT_ARGB32, img.width (), img.height (), img.bytesPerLine ());
    cairo_surface_set_device_scale (s, dpr, dpr);
    gdkwin->surface = s;
    GtkWidget *w = GTK_WIDGET (v);
    {
      GtkQtEmitGuard guard;
      g_object_ref (w);
      GdkEvent ev = {};
      ev.expose.type = GDK_EXPOSE;
      ev.expose.window = gdkwin;
      ev.expose.area = { e->rect ().x (), e->rect ().y (), e->rect ().width (), e->rect ().height () };
      ev.expose.count = 0;
      GdkRegion *region = gtkqt_region_new (e->region ());
      ev.expose.region = region;
      gtkqt_emit_event (w, &ev, "expose-event");
      gdk_region_destroy (region);
      /* GTK 3: "draw" once per window, in the widget's coordinates */
      if (!w->priv->destroyed) {
        cairo_t *cr = cairo_create (s);
        for (const QRect &r : e->region ()) cairo_rectangle (cr, r.x (), r.y (), r.width (), r.height ());
        cairo_clip (cr);
        QPoint o = mapTo (edit, QPoint (0, 0));
        cairo_translate (cr, -o.x (), -o.y ());
        gtkqt_cairo_set_window (cr, gdkwin);
        gboolean handled = FALSE;
        g_signal_emit_by_name (w, "draw", cr, &handled);
        cairo_destroy (cr);
      }
      g_object_unref (w);
    }
    gdkwin->surface = nullptr;
    cairo_surface_flush (s);
    cairo_surface_destroy (s);
  }
  QPainter p (this);
  p.drawImage (0, 0, img);
}

static GtkQtTextEdit *text_edit (GtkTextView *v) { return v ? dynamic_cast<GtkQtTextEdit *> (gtkqt_q<QTextEdit> (GTK_WIDGET (v))) : nullptr; }

static QObject *text_view_create (GtkWidget *w)
{
  auto *e = new GtkQtTextEdit (w);
  /* a GtkTextView has no frame or scroll bars of its own: a scrolled
     window gives it those (scrolled_apply) */
  e->setFrameShape (QFrame::NoFrame);
  e->setHorizontalScrollBarPolicy (Qt::ScrollBarAlwaysOff);
  e->setVerticalScrollBarPolicy (Qt::ScrollBarAlwaysOff);
  e->setLineWrapMode (QTextEdit::NoWrap);   /* GTK_WRAP_NONE, GTK's default */
  /* GTK 2's hadjustment / vadjustment fields: the scroll bars' positions */
  auto *v = GTK_TEXT_VIEW (w);
  v->hadjustment = gtkqt_scrollbar_adjustment (G_OBJECT (w), "gtkqt-hadj", e->horizontalScrollBar ());
  v->vadjustment = gtkqt_scrollbar_adjustment (G_OBJECT (w), "gtkqt-vadj", e->verticalScrollBar ());
  /* the text window: mouse events there reach the view in its coordinates */
  e->text_window = gtkqt_drawable_new (GTKQT_DRAWABLE_TEXT_BORDER, w);
  e->text_window->text_window_type = GTK_TEXT_WINDOW_TEXT;
  e->text_window->qw = e->viewport ();
  e->viewport ()->setProperty ("_gtkqt_gdkwindow", QVariant::fromValue ((void *) e->text_window));
  e->viewport ()->installEventFilter (gtkqt_bridge (w));
  e->viewport ()->setMouseTracking (true);   /* motion over links, as GTK reports it */
  return e;
}

static void text_view_dispose (GObject *o);

static void default_draw_layer (GtkTextView *, GtkTextViewLayer, cairo_t *) {}

G_DEFINE_TYPE (GtkTextView, gtk_text_view, GTK_TYPE_CONTAINER)
static void gtk_text_view_init (GtkTextView *v)
{
  v->im_context = (GtkIMContext *) g_object_new (GTK_TYPE_IM_CONTEXT, nullptr);
  v->editable = TRUE;
  v->cursor_visible = TRUE;
  v->accepts_tab = TRUE;
  /* as GTK's: a drag destination for text from the start (subclasses add
   * to its target list) */
  gtk_drag_dest_set (GTK_WIDGET (v), (GtkDestDefaults) 0, nullptr, 0, (GdkDragAction) (GDK_ACTION_COPY | GDK_ACTION_MOVE));
  gtk_drag_dest_add_text_targets (GTK_WIDGET (v));
}

static void text_view_constructed (GObject *o)
{
  G_OBJECT_CLASS (gtk_text_view_parent_class)->constructed (o);
  if (!view_buffer (GTK_TEXT_VIEW (o))) {
    /* the class's buffer (GtkSourceView makes a GtkSourceBuffer) */
    GtkTextBuffer *b = GTK_TEXT_VIEW_GET_CLASS (o)->create_buffer (GTK_TEXT_VIEW (o));
    gtk_text_view_set_buffer (GTK_TEXT_VIEW (o), b);
    g_object_unref (b);
  }
}

static void view_cut (GtkTextView *v)
{
  gtk_text_buffer_cut_clipboard (view_buffer (v), gtk_clipboard_get (GDK_SELECTION_CLIPBOARD), gtk_text_view_get_editable (v));
  if (auto *e = text_edit (v)) e->ensureCursorVisible ();
}
static void view_copy (GtkTextView *v) { gtk_text_buffer_copy_clipboard (view_buffer (v), gtk_clipboard_get (GDK_SELECTION_CLIPBOARD)); }
static void view_paste (GtkTextView *v)
{
  gtk_text_buffer_paste_clipboard (view_buffer (v), gtk_clipboard_get (GDK_SELECTION_CLIPBOARD), nullptr, gtk_text_view_get_editable (v));
  if (auto *e = text_edit (v)) e->ensureCursorVisible ();
}

/* "move-cursor": the keyboard's motions, which key bindings emit */
static void view_move_cursor (GtkTextView *v, GtkMovementStep step, gint count, gboolean extend)
{
  auto *e = text_edit (v);
  if (!e || !count) return;
  QTextCursor c = e->textCursor ();
  QTextCursor::MoveMode mode = extend ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor;
  int n = qAbs (count);
  bool fwd = count > 0;
  auto move = [&] (QTextCursor::MoveOperation op, int times = 1) { c.movePosition (op, mode, times); };
  switch (step) {
  case GTK_MOVEMENT_LOGICAL_POSITIONS:
  case GTK_MOVEMENT_VISUAL_POSITIONS:
    if (!extend && c.hasSelection ()) {          /* collapse to the edge in that direction */
      c.setPosition (fwd ? c.selectionEnd () : c.selectionStart ());
      n--;
    }
    if (n > 0) {
      if (step == GTK_MOVEMENT_VISUAL_POSITIONS) move (fwd ? QTextCursor::Right : QTextCursor::Left, n);
      else move (fwd ? QTextCursor::NextCharacter : QTextCursor::PreviousCharacter, n);
    }
    break;
  case GTK_MOVEMENT_WORDS:
    for (int i = 0; i < n; i++) {
      int p = c.position ();
      if (fwd) {                                  /* to the end of this or the next word */
        move (QTextCursor::EndOfWord);
        if (c.position () == p) { move (QTextCursor::NextWord); move (QTextCursor::EndOfWord); }
      } else {
        move (QTextCursor::StartOfWord);
        if (c.position () == p) move (QTextCursor::PreviousWord);
      }
    }
    break;
  case GTK_MOVEMENT_DISPLAY_LINES:
    move (fwd ? QTextCursor::Down : QTextCursor::Up, n);
    break;
  case GTK_MOVEMENT_DISPLAY_LINE_ENDS:
    move (fwd ? QTextCursor::EndOfLine : QTextCursor::StartOfLine);
    break;
  case GTK_MOVEMENT_PARAGRAPHS:
    for (int i = 0; i < n; i++) {
      int p = c.position ();
      move (fwd ? QTextCursor::EndOfBlock : QTextCursor::StartOfBlock);
      if (c.position () == p) {
        move (fwd ? QTextCursor::NextBlock : QTextCursor::PreviousBlock);
        move (fwd ? QTextCursor::EndOfBlock : QTextCursor::StartOfBlock);
      }
    }
    break;
  case GTK_MOVEMENT_PARAGRAPH_ENDS:
    move (fwd ? QTextCursor::EndOfBlock : QTextCursor::StartOfBlock);
    break;
  case GTK_MOVEMENT_PAGES: {
    int lines = qMax (1, e->viewport ()->height () / qMax (1, e->fontMetrics ().lineSpacing ()) - 1);
    move (fwd ? QTextCursor::Down : QTextCursor::Up, lines * n);
    break;
  }
  case GTK_MOVEMENT_BUFFER_ENDS:
    move (fwd ? QTextCursor::End : QTextCursor::Start);
    break;
  default:
    return;
  }
  e->setTextCursor (c);
  e->ensureCursorVisible ();
}

/* "delete-from-cursor", as GTK's text view does it */
static void view_delete_from_cursor (GtkTextView *v, GtkDeleteType type, gint count)
{
  auto *e = text_edit (v);
  if (!e || !count || !gtk_text_view_get_editable (v)) return;
  GtkTextBuffer *b = view_buffer (v);
  if (type == GTK_DELETE_CHARS && gtk_text_buffer_get_selection_bounds (b, nullptr, nullptr)) {
    gtk_text_buffer_delete_selection (b, TRUE, TRUE);
    e->ensureCursorVisible ();
    return;
  }
  QTextCursor c = e->textCursor ();
  c.clearSelection ();
  int pos = c.position (), start = pos, end = pos;
  QTextCursor m = c;
  auto at = [&] (QTextCursor::MoveOperation op, int times = 1) { m.movePosition (op, QTextCursor::MoveAnchor, times); return m.position (); };
  int n = qAbs (count);
  switch (type) {
  case GTK_DELETE_CHARS:
    if (count > 0) end = at (QTextCursor::NextCharacter, n); else start = at (QTextCursor::PreviousCharacter, n);
    break;
  case GTK_DELETE_WORD_ENDS:
  case GTK_DELETE_WORDS:
    if (type == GTK_DELETE_WORDS) { start = end = at (QTextCursor::StartOfWord); }
    for (int i = 0; i < n; i++) {
      if (count > 0) {
        int p = m.position ();
        at (QTextCursor::EndOfWord);
        if (m.position () == p) { at (QTextCursor::NextWord); at (QTextCursor::EndOfWord); }
        end = m.position ();
      } else {
        int p = m.position ();
        at (QTextCursor::StartOfWord);
        if (m.position () == p) at (QTextCursor::PreviousWord);
        start = m.position ();
      }
    }
    break;
  case GTK_DELETE_DISPLAY_LINE_ENDS:
    if (count > 0) end = at (QTextCursor::EndOfLine); else start = at (QTextCursor::StartOfLine);
    break;
  case GTK_DELETE_PARAGRAPH_ENDS:
    if (count > 0) {                              /* at the end of a line: the line break (Emacs C-k) */
      for (int i = 0; i < n; i++) {
        if (m.atBlockEnd ()) at (QTextCursor::NextCharacter); else at (QTextCursor::EndOfBlock);
      }
      end = m.position ();
    } else {
      for (int i = 0; i < n; i++) {
        if (m.atBlockStart ()) at (QTextCursor::PreviousCharacter); else at (QTextCursor::StartOfBlock);
      }
      start = m.position ();
    }
    break;
  case GTK_DELETE_DISPLAY_LINES:
    start = at (QTextCursor::StartOfLine);
    at (QTextCursor::Down, n - 1);
    end = at (QTextCursor::EndOfLine);
    if (!m.atEnd ()) end = at (QTextCursor::NextCharacter);
    break;
  case GTK_DELETE_PARAGRAPHS:
    start = at (QTextCursor::StartOfBlock);
    at (QTextCursor::NextBlock, n - 1);
    end = at (QTextCursor::EndOfBlock);
    if (!m.atEnd ()) end = at (QTextCursor::NextCharacter);
    break;
  case GTK_DELETE_WHITESPACE: {
    QTextDocument *doc = e->document ();
    while (start > 0 && doc->characterAt (start - 1).isSpace () && doc->characterAt (start - 1) != QChar::ParagraphSeparator) start--;
    while (doc->characterAt (end).isSpace () && doc->characterAt (end) != QChar::ParagraphSeparator) end++;
    break;
  }
  default:
    return;
  }
  if (start == end) return;
  GtkTextIter s, t;
  gtk_text_buffer_get_iter_at_offset (b, &s, qMin (start, end));
  gtk_text_buffer_get_iter_at_offset (b, &t, qMax (start, end));
  gtk_text_buffer_begin_user_action (b);
  gtk_text_buffer_delete_interactive (b, &s, &t, TRUE);
  gtk_text_buffer_end_user_action (b);
  e->ensureCursorVisible ();
}

static void text_view_place (GtkContainer *c, GtkWidget *child);
static void text_view_unplace (GtkContainer *c, GtkWidget *child);

/* "select-all": the whole buffer, or none (the selection collapses at the cursor) */
static void view_select_all (GtkTextView *v, gboolean select)
{
  GtkTextBuffer *b = view_buffer (v);
  GtkTextIter start, end;
  gtk_text_buffer_get_bounds (b, &start, &end);
  if (!select) { gtk_text_buffer_get_iter_at_mark (b, &start, gtk_text_buffer_get_insert (b)); end = start; }
  gtk_text_buffer_select_range (b, &start, &end);
}

static void gtk_text_view_class_init (GtkTextViewClass *klass)
{
  G_OBJECT_CLASS (klass)->constructed = text_view_constructed;
  G_OBJECT_CLASS (klass)->dispose = text_view_dispose;
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), text_view_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), text_view_place, text_view_unplace);
  GType t = G_TYPE_FROM_CLASS (klass);
  GSignalFlags action = (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION);
  g_signal_new ("cut-clipboard", t, action, G_STRUCT_OFFSET (GtkTextViewClass, cut_clipboard), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("copy-clipboard", t, action, G_STRUCT_OFFSET (GtkTextViewClass, copy_clipboard), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("paste-clipboard", t, action, G_STRUCT_OFFSET (GtkTextViewClass, paste_clipboard), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("toggle-overwrite", t, action, G_STRUCT_OFFSET (GtkTextViewClass, toggle_overwrite), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("backspace", t, action, G_STRUCT_OFFSET (GtkTextViewClass, backspace), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("insert-at-cursor", t, action, G_STRUCT_OFFSET (GtkTextViewClass, insert_at_cursor), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 1, G_TYPE_STRING);
  g_signal_new_class_handler ("select-all", t, action, G_CALLBACK (view_select_all), nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_BOOLEAN);
  g_signal_new ("set-anchor", t, action, G_STRUCT_OFFSET (GtkTextViewClass, set_anchor), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("move-cursor", t, action, G_STRUCT_OFFSET (GtkTextViewClass, move_cursor), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 3, GTK_TYPE_MOVEMENT_STEP, G_TYPE_INT, G_TYPE_BOOLEAN);
  g_signal_new ("delete-from-cursor", t, action, G_STRUCT_OFFSET (GtkTextViewClass, delete_from_cursor), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 2, GTK_TYPE_DELETE_TYPE, G_TYPE_INT);
  g_signal_new ("populate-popup", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkTextViewClass, populate_popup), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 1, GTK_TYPE_WIDGET);
  klass->move_cursor = view_move_cursor;
  klass->set_anchor = [] (GtkTextView *v) {
    if (auto *e = text_edit (v)) { QTextCursor c = e->textCursor (); c.clearSelection (); e->setTextCursor (c); }
  };
  klass->delete_from_cursor = view_delete_from_cursor;
  klass->cut_clipboard = view_cut;
  klass->copy_clipboard = view_copy;
  klass->paste_clipboard = view_paste;
  klass->toggle_overwrite = [] (GtkTextView *v) { gtk_text_view_set_overwrite (v, !gtk_text_view_get_overwrite (v)); };
  klass->create_buffer = [] (GtkTextView *) { return gtk_text_buffer_new (nullptr); };
  klass->draw_layer = default_draw_layer;
  klass->populate_popup = [] (GtkTextView *, GtkWidget *) {};
  klass->insert_emoji = [] (GtkTextView *) {};
  klass->extend_selection = [] (GtkTextView *, GtkTextExtendSelection g, const GtkTextIter *at, GtkTextIter *start, GtkTextIter *end) -> gboolean {
    *start = *at; *end = *at;
    if (g == GTK_TEXT_EXTEND_SELECTION_LINE) {
      gtk_text_iter_set_line_offset (start, 0);
      if (!gtk_text_iter_ends_line (end)) gtk_text_iter_forward_to_line_end (end);
      gtk_text_iter_forward_char (end);
    } else {
      if (gtk_text_iter_inside_word (start) && !gtk_text_iter_starts_word (start)) gtk_text_iter_backward_word_start (start);
      if (gtk_text_iter_inside_word (end) || gtk_text_iter_starts_word (end)) gtk_text_iter_forward_word_end (end);
    }
    return GDK_EVENT_STOP;
  };
  klass->backspace = [] (GtkTextView *v) { if (auto *e = text_edit (v)) e->delete_from_cursor (false, false); };
  klass->insert_at_cursor = [] (GtkTextView *v, const gchar *str) { if (auto *e = text_edit (v)) e->commit (gtkqt_str (str)); };
  g_signal_override_class_handler ("select-all", t, G_CALLBACK (+[] (GtkTextView *v, gboolean select) {
    if (auto *e = text_edit (v)) { if (select) e->selectAll (); else { QTextCursor c = e->textCursor (); c.clearSelection (); e->setTextCursor (c); } }
  }));
  gtkqt_prop (klass, g_param_spec_object ("buffer", nullptr, nullptr, GTK_TYPE_TEXT_BUFFER, RW),
              [] (GObject *o, const GValue *v) { if (auto *b = (GtkTextBuffer *) g_value_get_object (v)) gtk_text_view_set_buffer (GTK_TEXT_VIEW (o), b); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, view_buffer (GTK_TEXT_VIEW (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("editable", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_text_view_set_editable (GTK_TEXT_VIEW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_text_view_get_editable (GTK_TEXT_VIEW (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("wrap-mode", nullptr, nullptr, gtk_wrap_mode_get_type (), GTK_WRAP_NONE, RW),
              [] (GObject *o, const GValue *v) { gtk_text_view_set_wrap_mode (GTK_TEXT_VIEW (o), (GtkWrapMode) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, GTK_TEXT_VIEW (o)->wrap_mode); });
  gtkqt_prop (klass, g_param_spec_boolean ("cursor-visible", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_text_view_set_cursor_visible (GTK_TEXT_VIEW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, GTK_TEXT_VIEW (o)->cursor_visible); });
  gtkqt_prop (klass, g_param_spec_boolean ("overwrite", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_text_view_set_overwrite (GTK_TEXT_VIEW (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_text_view_get_overwrite (GTK_TEXT_VIEW (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("monospace", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_text_view_set_monospace (GTK_TEXT_VIEW (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("justification", nullptr, nullptr, gtk_justification_get_type (), GTK_JUSTIFY_LEFT, RW),
              [] (GObject *o, const GValue *v) { gtk_text_view_set_justification (GTK_TEXT_VIEW (o), (GtkJustification) g_value_get_enum (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("left-margin", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_text_view_set_left_margin (GTK_TEXT_VIEW (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("right-margin", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_text_view_set_right_margin (GTK_TEXT_VIEW (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("top-margin", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_text_view_set_top_margin (GTK_TEXT_VIEW (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_int ("bottom-margin", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_text_view_set_bottom_margin (GTK_TEXT_VIEW (o), g_value_get_int (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("accepts-tab", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_text_view_set_accepts_tab (GTK_TEXT_VIEW (o), g_value_get_boolean (v)); }, nullptr);
}

static void text_view_dispose (GObject *o)
{
  GtkTextView *v = GTK_TEXT_VIEW (o);
  for (GList *l = g_list_copy (GTK_WIDGET (v)->priv->children), *i = l; i; i = i->next) gtk_widget_destroy (GTK_WIDGET (i->data));
  if (GtkTextBuffer *b = view_buffer (v)) {
    auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (v));
    if (e) {
      bd (b)->views.removeAll (e);
      QObject::disconnect (e, &QTextEdit::cursorPositionChanged, nullptr, nullptr);
      /* the QTextEdit is deleted later; it must not keep pointing at our document */
      e->setDocument (new QTextDocument (e));
    }
    v->buffer = nullptr;
    g_object_unref (b);
  }
  if (v->im_context) { g_object_unref (v->im_context); v->im_context = nullptr; }
  g_object_set_data (o, "gtkqt-tabs", nullptr);
  G_OBJECT_CLASS (gtk_text_view_parent_class)->dispose (o);
}

static void text_margins (GtkTextView *v, int which, int px)
{
  auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (v));
  if (!e) return;
  QTextFrameFormat f = e->document ()->rootFrame ()->frameFormat ();
  switch (which) {
  case 0: f.setLeftMargin (px); v->left_margin = px; break;
  case 1: f.setRightMargin (px); v->right_margin = px; break;
  case 2: f.setTopMargin (px); break;
  default: f.setBottomMargin (px); break;
  }
  e->document ()->rootFrame ()->setFrameFormat (f);
}

/* coordinates: buffer = document coordinates; text window = viewport */
static QPoint scroll_offset (QTextEdit *e) { return QPoint (e->horizontalScrollBar ()->value (), e->verticalScrollBar ()->value ()); }

static QPoint window_origin (GtkQtTextEdit *e, GtkTextWindowType win);

/* GTK 3's layers around the text (GtkSourceView's current line, right
 * margin ...), drawn in buffer coordinates; layer -1 is the "draw" signal
 * for the text window, after the text, in the widget's coordinates */
void GtkQtTextEdit::paint_layer (QPaintEvent *e, int layer)
{
  GtkTextView *v = view ();
  if (!v) return;
  qreal dpr = viewport ()->devicePixelRatioF ();
  QImage img (viewport ()->size () * dpr, QImage::Format_ARGB32_Premultiplied);
  img.setDevicePixelRatio (dpr);
  img.fill (Qt::transparent);
  cairo_surface_t *s = cairo_image_surface_create_for_data (img.bits (), CAIRO_FORMAT_ARGB32, img.width (), img.height (), img.bytesPerLine ());
  cairo_surface_set_device_scale (s, dpr, dpr);
  cairo_t *cr = cairo_create (s);
  for (const QRect &r : e->region ()) cairo_rectangle (cr, r.x (), r.y (), r.width (), r.height ());
  cairo_clip (cr);
  GtkWidget *w = GTK_WIDGET (v);
  {
    GtkQtEmitGuard guard;
    g_object_ref (w);
    if (layer >= 0) {
      QPoint o = window_origin (this, GTK_TEXT_WINDOW_TEXT) + scroll_offset (this);
      cairo_translate (cr, -o.x (), -o.y ());
      GTK_TEXT_VIEW_GET_CLASS (v)->draw_layer (v, (GtkTextViewLayer) layer, cr);
    } else {
      QPoint o = viewport ()->mapTo (this, QPoint (0, 0));
      cairo_translate (cr, o.x (), o.y ());
      gtkqt_cairo_set_window (cr, text_window);
      gboolean handled = FALSE;
      g_signal_emit_by_name (w, "draw", cr, &handled);
    }
    g_object_unref (w);
  }
  cairo_destroy (cr);
  cairo_surface_flush (s);
  cairo_surface_destroy (s);
  QPainter p (viewport ());
  p.drawImage (0, 0, img);
}

void GtkQtTextEdit::paintEvent (QPaintEvent *e)
{
  GtkTextView *v = view ();
  bool layers = v && GTK_TEXT_VIEW_GET_CLASS (v)->draw_layer != default_draw_layer;
  static guint draw_id = g_signal_lookup ("draw", GTK_TYPE_WIDGET);
  bool draws = v && (g_signal_has_handler_pending (v, draw_id, 0, FALSE) ||
                     GTK_WIDGET_GET_CLASS (v)->draw != ((GtkWidgetClass *) g_type_class_peek (GTK_TYPE_WIDGET))->draw);
  if (layers) paint_layer (e, GTK_TEXT_VIEW_LAYER_BELOW_TEXT);
  QTextEdit::paintEvent (e);
  if (layers) paint_layer (e, GTK_TEXT_VIEW_LAYER_ABOVE_TEXT);
  if (draws) paint_layer (e, -1);
}

static QPoint window_origin (GtkQtTextEdit *e, GtkTextWindowType win)
{
  /* the window's top-left, in viewport coordinates */
  QRect vp = e->viewport ()->geometry ();
  switch (win) {
  case GTK_TEXT_WINDOW_WIDGET: return -vp.topLeft ();
  case GTK_TEXT_WINDOW_LEFT: return QPoint (-e->sizes[0], 0);
  case GTK_TEXT_WINDOW_RIGHT: return QPoint (vp.width (), 0);
  case GTK_TEXT_WINDOW_TOP: return QPoint (0, -e->sizes[2]);
  case GTK_TEXT_WINDOW_BOTTOM: return QPoint (0, vp.height ());
  default: return QPoint (0, 0);
  }
}

extern "C" {

GtkWidget *gtk_text_view_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_TEXT_VIEW, nullptr); }
GtkWidget *gtk_text_view_new_with_buffer (GtkTextBuffer *buffer) { return (GtkWidget *) g_object_new (GTK_TYPE_TEXT_VIEW, "buffer", buffer, nullptr); }

void gtk_text_view_set_buffer (GtkTextView *view, GtkTextBuffer *buffer)
{
  auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (view));
  /* the old buffer is released only once the view shows another document:
   * its QTextDocument goes with it */
  GtkTextBuffer *old = view_buffer (view);
  if (old == buffer && old) return;
  if (old) {
    if (e) {
      bd (old)->views.removeAll (e);
      QObject::disconnect (e, &QTextEdit::cursorPositionChanged, nullptr, nullptr);
      QObject::disconnect (bdoc (old), nullptr, e, nullptr);
    }
    view->buffer = nullptr;
  }
  struct ReleaseOld {
    GtkTextBuffer *b;
    ~ReleaseOld () { if (b) g_object_unref (b); }
  } release { old };
  if (!buffer) {
    if (e && old) e->setDocument (new QTextDocument (e));
    return;
  }
  g_object_ref (buffer);
  view->buffer = buffer;
  if (e) {
    bool ro = e->isReadOnly ();
    e->setDocument (bdoc (buffer));
    e->setReadOnly (ro);
    bd (buffer)->views.append (e);
    GtkTextBuffer *b = buffer;
    QObject::connect (e, &QTextEdit::cursorPositionChanged, e, [b, e] {
      GtkQtEmitGuard guard;
      BufferData *d = bd (b);
      d->insert = e->textCursor ().position ();
      d->bound = e->textCursor ().anchor ();
      mk (d->insert_mark)->offset = d->insert;
      mk (d->bound_mark)->offset = d->bound;
      GtkTextIter it;
      iter_init (&it, b, d->insert);
      g_signal_emit_by_name (b, "mark-set", &it, d->insert_mark);
    });
    if (auto *te = dynamic_cast<GtkQtTextEdit *> (e)) {
      QObject::connect (bdoc (buffer), &QTextDocument::contentsChanged, e, [te] { te->update_borders (true, true); });
      QObject::connect (bdoc (buffer)->documentLayout (), &QAbstractTextDocumentLayout::documentSizeChanged, e,
                        [te] { te->text_size_changed (); });
      te->text_size_changed ();
    }
  }
  g_object_notify (G_OBJECT (view), "buffer");
}

GtkTextBuffer *gtk_text_view_get_buffer (GtkTextView *view) { return view_buffer (view); }
void gtk_text_view_set_editable (GtkTextView *view, gboolean setting)
{
  view->editable = setting;
  if (auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (view))) e->setReadOnly (!setting);
}
gboolean gtk_text_view_get_editable (GtkTextView *view) { auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (view)); return e && !e->isReadOnly (); }

void gtk_text_view_set_wrap_mode (GtkTextView *view, GtkWrapMode wrap_mode)
{
  view->wrap_mode = wrap_mode;
  auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (view));
  if (!e) return;
  if (wrap_mode == GTK_WRAP_NONE) { e->setLineWrapMode (QTextEdit::NoWrap); return; }
  e->setLineWrapMode (QTextEdit::WidgetWidth);
  e->setWordWrapMode (wrap_mode == GTK_WRAP_CHAR ? QTextOption::WrapAnywhere
                      : wrap_mode == GTK_WRAP_WORD ? QTextOption::WordWrap : QTextOption::WrapAtWordBoundaryOrAnywhere);
}
GtkWrapMode gtk_text_view_get_wrap_mode (GtkTextView *view) { return view->wrap_mode; }

void gtk_text_view_set_cursor_visible (GtkTextView *view, gboolean setting)
{
  view->cursor_visible = setting;
  if (auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (view))) e->setCursorWidth (setting ? 1 : 0);
}
gboolean gtk_text_view_get_cursor_visible (GtkTextView *view) { return view->cursor_visible; }

void gtk_text_view_set_overwrite (GtkTextView *view, gboolean overwrite)
{
  view->overwrite_mode = overwrite;
  if (auto *e = text_edit (view)) { e->overwrite = overwrite; e->setOverwriteMode (overwrite); }
}
gboolean gtk_text_view_get_overwrite (GtkTextView *view) { return view->overwrite_mode; }

void gtk_text_view_set_monospace (GtkTextView *view, gboolean monospace)
{
  if (auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (view)))
    e->setFont (monospace ? gtkqt_monospace_font () : QApplication::font ());
}

void gtk_text_view_set_justification (GtkTextView *view, GtkJustification j)
{
  view->justify = j;
  auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (view));
  if (!e) return;
  QTextOption opt = e->document ()->defaultTextOption ();
  opt.setAlignment (j == GTK_JUSTIFY_RIGHT ? Qt::AlignRight : j == GTK_JUSTIFY_CENTER ? Qt::AlignHCenter
                    : j == GTK_JUSTIFY_FILL ? Qt::AlignJustify : Qt::AlignLeft);
  e->document ()->setDefaultTextOption (opt);
}

void gtk_text_view_set_left_margin (GtkTextView *view, gint m) { text_margins (view, 0, m); }
void gtk_text_view_set_right_margin (GtkTextView *view, gint m) { text_margins (view, 1, m); }
void gtk_text_view_set_top_margin (GtkTextView *view, gint m) { text_margins (view, 2, m); }
void gtk_text_view_set_bottom_margin (GtkTextView *view, gint m) { text_margins (view, 3, m); }
gint gtk_text_view_get_left_margin (GtkTextView *view) { return view->left_margin; }
gint gtk_text_view_get_right_margin (GtkTextView *view) { return view->right_margin; }
void gtk_text_view_set_indent (GtkTextView *view, gint indent) { view->indent = indent; }
void gtk_text_view_set_pixels_above_lines (GtkTextView *view, gint p) { view->pixels_above_lines = p; }
void gtk_text_view_set_pixels_inside_wrap (GtkTextView *view, gint p) { view->pixels_inside_wrap = p; }
gint gtk_text_view_get_pixels_inside_wrap (GtkTextView *view) { return view->pixels_inside_wrap; }
void gtk_text_view_set_pixels_below_lines (GtkTextView *view, gint p) { view->pixels_below_lines = p; }
void gtk_text_view_set_accepts_tab (GtkTextView *view, gboolean accepts_tab)
{
  view->accepts_tab = accepts_tab;
  if (auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (view))) e->setTabChangesFocus (!accepts_tab);
}
gboolean gtk_text_view_get_accepts_tab (GtkTextView *view) { return view->accepts_tab; }

/* display lines: the lines Qt laid each paragraph out in */
static bool display_line (GtkTextView *view, int off, int *start, int *end)
{
  GtkTextBuffer *b = view_buffer (view);
  QTextBlock bl = bdoc (b)->findBlock (off);
  if (!bl.isValid ()) return false;
  int bend = bl.position () + bl.length () - 1;
  QTextLayout *lay = bl.layout ();
  if (auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (view))) e->document ()->documentLayout ()->blockBoundingRect (bl);   /* laid out */
  if (!lay || lay->lineCount () <= 1) { *start = bl.position (); *end = bend; return true; }
  QTextLine l = lay->lineForTextPosition (off - bl.position ());
  if (!l.isValid ()) l = lay->lineAt (lay->lineCount () - 1);
  *start = bl.position () + l.textStart ();
  *end = qMin (bend, *start + l.textLength ());
  /* a wrapped line ends before the next one starts */
  if (l.lineNumber () < lay->lineCount () - 1 && *end > *start) {
    QTextLine next = lay->lineAt (l.lineNumber () + 1);
    *end = qMin (*end, bl.position () + next.textStart ());
    if (*end == bl.position () + next.textStart () && *end > *start) (*end)--;
  }
  return true;
}
gboolean gtk_text_view_starts_display_line (GtkTextView *view, const GtkTextIter *iter)
{
  int s, e;
  return display_line (view, iter->offset, &s, &e) && s == iter->offset;
}
gboolean gtk_text_view_forward_display_line (GtkTextView *view, GtkTextIter *iter)
{
  int s, e, end = end_offset (view_buffer (view));
  if (!display_line (view, iter->offset, &s, &e)) return FALSE;
  /* the next display line's start: after this line (and a separator) */
  int n = e + 1;
  QTextBlock bl = bdoc (view_buffer (view))->findBlock (iter->offset);
  QTextLayout *lay = bl.layout ();
  if (lay && lay->lineCount () > 1) {
    QTextLine l = lay->lineForTextPosition (iter->offset - bl.position ());
    if (l.isValid () && l.lineNumber () < lay->lineCount () - 1) n = bl.position () + lay->lineAt (l.lineNumber () + 1).textStart ();
  }
  if (n >= end) { iter->offset = end; return FALSE; }
  iter->offset = n;
  return TRUE;
}
gboolean gtk_text_view_backward_display_line (GtkTextView *view, GtkTextIter *iter)
{
  int s, e;
  if (!display_line (view, iter->offset, &s, &e)) return FALSE;
  if (s == 0) { bool moved = iter->offset != 0; iter->offset = 0; return moved; }
  int ps, pe;
  display_line (view, s - 1, &ps, &pe);
  iter->offset = ps;
  return TRUE;
}
gboolean gtk_text_view_forward_display_line_end (GtkTextView *view, GtkTextIter *iter)
{
  int s, e;
  if (!display_line (view, iter->offset, &s, &e)) return FALSE;
  if (iter->offset >= e) {
    if (!gtk_text_view_forward_display_line (view, iter)) return FALSE;
    display_line (view, iter->offset, &s, &e);
  }
  iter->offset = e;
  return !gtk_text_iter_is_end (iter);
}
gboolean gtk_text_view_backward_display_line_start (GtkTextView *view, GtkTextIter *iter)
{
  int s, e;
  if (!display_line (view, iter->offset, &s, &e)) return FALSE;
  if (iter->offset == s) {
    if (!gtk_text_view_backward_display_line (view, iter)) return FALSE;
    return TRUE;
  }
  iter->offset = s;
  return TRUE;
}
gboolean gtk_text_view_move_visually (GtkTextView *view, GtkTextIter *iter, gint count)
{
  gboolean r = FALSE;
  for (; count > 0; count--) r = gtk_text_iter_forward_cursor_position (iter);
  for (; count < 0; count++) r = gtk_text_iter_backward_cursor_position (iter);
  (void) view;
  return r;
}
/* input methods are Qt's: nothing of GTK's to reset or filter */
void gtk_text_view_reset_im_context (GtkTextView *view)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (view))) if (QInputMethod *im = QGuiApplication::inputMethod ()) if (qw->hasFocus ()) im->reset ();
}
gboolean gtk_text_view_im_context_filter_keypress (GtkTextView *, GdkEventKey *) { return FALSE; }

static void scroll_to_offset (GtkTextView *view, int offset, double margin = 0, bool use_align = false, double yalign = 0.5)
{
  auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (view));
  if (!e) return;
  QTextCursor c (e->document ());
  c.setPosition (qBound (0, offset, e->document ()->characterCount () - 1));
  QRect r = e->cursorRect (c);
  QRect vp = e->viewport ()->rect ();
  int m = (int) (margin * vp.height ());
  QScrollBar *sb = e->verticalScrollBar ();
  if (use_align) sb->setValue (sb->value () + r.top () - (int) ((vp.height () - r.height ()) * yalign));
  else if (r.bottom () > vp.bottom () - m) sb->setValue (sb->value () + r.bottom () - vp.bottom () + m);
  else if (r.top () < vp.top () + m) sb->setValue (sb->value () + r.top () - vp.top () - m);
  QScrollBar *hb = e->horizontalScrollBar ();
  if (r.right () > vp.right ()) hb->setValue (hb->value () + r.right () - vp.right ());
  else if (r.left () < vp.left ()) hb->setValue (hb->value () + r.left () - vp.left ());
}

void gtk_text_view_scroll_to_mark (GtkTextView *view, GtkTextMark *mark, gdouble within_margin, gboolean use_align, gdouble, gdouble yalign)
{
  if (!mark) return;
  if (GtkTextBuffer *b = view_buffer (view)) {
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_mark (b, &it, mark);
    scroll_to_offset (view, it.offset, within_margin, use_align, yalign);
  }
}

gboolean gtk_text_view_scroll_to_iter (GtkTextView *view, GtkTextIter *iter, gdouble within_margin, gboolean use_align, gdouble, gdouble yalign)
{
  scroll_to_offset (view, iter->offset, within_margin, use_align, yalign);
  return TRUE;
}

void gtk_text_view_scroll_mark_onscreen (GtkTextView *view, GtkTextMark *mark) { gtk_text_view_scroll_to_mark (view, mark, 0, FALSE, 0, 0); }

GdkWindow *gtk_text_view_get_window (GtkTextView *view, GtkTextWindowType win)
{
  GtkQtTextEdit *e = text_edit (view);
  if (!e) return nullptr;
  if (win == GTK_TEXT_WINDOW_WIDGET) return gtkqt_gdk_window (GTK_WIDGET (view));
  if (win == GTK_TEXT_WINDOW_TEXT) {
    if (!e->text_window) {
      e->text_window = gtkqt_drawable_new (GTKQT_DRAWABLE_TEXT_BORDER, GTK_WIDGET (view));
      e->text_window->text_window_type = GTK_TEXT_WINDOW_TEXT;
      e->text_window->qw = e->viewport ();
    }
    return e->text_window;
  }
  int i = border_index (win);
  return i >= 0 && e->borders[i] && e->sizes[i] > 0 ? e->borders[i]->gdkwin : nullptr;
}

GtkTextWindowType gtk_text_view_get_window_type (GtkTextView *view, GdkWindow *window)
{
  GtkQtTextEdit *e = text_edit (view);
  if (!e || !window) return GTK_TEXT_WINDOW_PRIVATE;
  if (window == GTK_WIDGET (view)->window) return GTK_TEXT_WINDOW_WIDGET;
  if (window == e->text_window) return GTK_TEXT_WINDOW_TEXT;
  for (GtkQtTextBorder *b : e->borders)
    if (b && b->gdkwin == window) return b->type;
  return GTK_TEXT_WINDOW_PRIVATE;
}

void gtk_text_view_set_border_window_size (GtkTextView *view, GtkTextWindowType type, gint size)
{
  int i = border_index (type);
  if (GtkQtTextEdit *e = text_edit (view); e && i >= 0) e->set_border (i, size);
}

gint gtk_text_view_get_border_window_size (GtkTextView *view, GtkTextWindowType type)
{
  int i = border_index (type);
  GtkQtTextEdit *e = text_edit (view);
  return e && i >= 0 ? e->sizes[i] : 0;
}

void gtk_text_view_buffer_to_window_coords (GtkTextView *view, GtkTextWindowType win, gint bx, gint by, gint *wx, gint *wy)
{
  GtkQtTextEdit *e = text_edit (view);
  QPoint p (bx, by);
  if (e) p = p - scroll_offset (e) - window_origin (e, win);
  if (wx) *wx = p.x ();
  if (wy) *wy = p.y ();
}

void gtk_text_view_window_to_buffer_coords (GtkTextView *view, GtkTextWindowType win, gint wx, gint wy, gint *bx, gint *by)
{
  GtkQtTextEdit *e = text_edit (view);
  QPoint p (wx, wy);
  if (e) p = p + window_origin (e, win) + scroll_offset (e);
  if (bx) *bx = p.x ();
  if (by) *by = p.y ();
}

void gtk_text_view_get_visible_rect (GtkTextView *view, GdkRectangle *r)
{
  GtkQtTextEdit *e = text_edit (view);
  if (!r) return;
  if (!e) { *r = { 0, 0, 0, 0 }; return; }
  QPoint o = scroll_offset (e);
  *r = { o.x (), o.y (), e->viewport ()->width (), e->viewport ()->height () };
}

void gtk_text_view_get_iter_location (GtkTextView *view, const GtkTextIter *iter, GdkRectangle *location)
{
  GtkQtTextEdit *e = text_edit (view);
  if (!e || !location) return;
  QTextCursor c (e->document ());
  c.setPosition (qBound (0, iter->offset, e->document ()->characterCount () - 1));
  QRect r = e->cursorRect (c).translated (scroll_offset (e));
  int w = 0;
  if (iter->offset < e->document ()->characterCount () - 1) {
    QChar ch = e->document ()->characterAt (iter->offset);
    if (ch != QChar::ParagraphSeparator) w = QFontMetrics (e->font ()).horizontalAdvance (ch);
  }
  *location = { r.x (), r.y (), w, r.height () };
}

/* the cursor's place (the insert mark's if iter is NULL): a zero-width
 * rectangle, in buffer coordinates; one direction only, so weak = strong */
void gtk_text_view_get_cursor_locations (GtkTextView *view, const GtkTextIter *iter, GdkRectangle *strong, GdkRectangle *weak)
{
  GtkTextIter it;
  if (iter) it = *iter;
  else {
    GtkTextBuffer *b = view_buffer (view);
    gtk_text_buffer_get_iter_at_mark (b, &it, gtk_text_buffer_get_insert (b));
  }
  GdkRectangle r = { 0, 0, 0, 0 };
  gtk_text_view_get_iter_location (view, &it, &r);
  r.width = 0;
  if (strong) *strong = r;
  if (weak) *weak = r;
}

void gtk_text_view_get_iter_at_location (GtkTextView *view, GtkTextIter *iter, gint x, gint y)
{
  GtkQtTextEdit *e = text_edit (view);
  GtkTextBuffer *b = view_buffer (view);
  int pos = e ? e->document ()->documentLayout ()->hitTest (QPointF (x, y), Qt::FuzzyHit) : 0;
  iter_init (iter, b, qMax (0, pos));
}

void gtk_text_view_get_line_at_y (GtkTextView *view, GtkTextIter *target, gint y, gint *line_top)
{
  GtkQtTextEdit *e = text_edit (view);
  GtkTextBuffer *b = view_buffer (view);
  if (!e) { iter_init (target, b, 0); if (line_top) *line_top = 0; return; }
  QTextDocument *doc = e->document ();
  QAbstractTextDocumentLayout *lay = doc->documentLayout ();
  QTextBlock blk;
  if (y <= 0) blk = doc->firstBlock ();
  else {
    int pos = lay->hitTest (QPointF (doc->documentMargin () + 1, y), Qt::FuzzyHit);
    blk = doc->findBlock (qMax (0, pos));
    if (!blk.isValid ()) blk = doc->lastBlock ();
    /* hitTest snaps to the nearest line; step to the block that contains y */
    while (blk.isValid () && blk.next ().isValid () && lay->blockBoundingRect (blk).bottom () <= y) blk = blk.next ();
    while (blk.isValid () && blk.previous ().isValid () && lay->blockBoundingRect (blk).top () > y) blk = blk.previous ();
  }
  iter_init (target, b, blk.position ());
  if (line_top) *line_top = (int) lay->blockBoundingRect (blk).top ();
}

void gtk_text_view_get_line_yrange (GtkTextView *view, const GtkTextIter *iter, gint *y, gint *height)
{
  GtkQtTextEdit *e = text_edit (view);
  if (!e) { if (y) *y = 0; if (height) *height = 0; return; }
  QTextBlock blk = e->document ()->findBlock (iter->offset);
  if (!blk.isValid ()) blk = e->document ()->lastBlock ();
  QRectF r = e->document ()->documentLayout ()->blockBoundingRect (blk);
  if (y) *y = (int) r.top ();
  if (height) *height = (int) std::ceil (r.height ());
}

gboolean gtk_text_view_move_mark_onscreen (GtkTextView *view, GtkTextMark *mark)
{
  GtkTextBuffer *b = view_buffer (view);
  if (!b || !mark) return FALSE;
  GtkTextIter it;
  gtk_text_buffer_get_iter_at_mark (b, &it, mark);
  GdkRectangle vis, loc;
  gtk_text_view_get_visible_rect (view, &vis);
  gtk_text_view_get_iter_location (view, &it, &loc);
  if (loc.y >= vis.y && loc.y + loc.height <= vis.y + vis.height) return FALSE;
  int y = loc.y < vis.y ? vis.y : vis.y + vis.height - qMax (1, loc.height);
  GtkTextIter n;
  gtk_text_view_get_iter_at_location (view, &n, loc.x, y);
  gtk_text_buffer_move_mark (b, mark, &n);
  return TRUE;
}

gboolean gtk_text_view_place_cursor_onscreen (GtkTextView *view)
{
  GtkTextBuffer *b = view_buffer (view);
  if (!b) return FALSE;
  GtkTextMark *ins = gtk_text_buffer_get_insert (b);
  GtkTextIter it;
  gtk_text_buffer_get_iter_at_mark (b, &it, ins);
  GdkRectangle vis, loc;
  gtk_text_view_get_visible_rect (view, &vis);
  gtk_text_view_get_iter_location (view, &it, &loc);
  if (loc.y >= vis.y && loc.y + loc.height <= vis.y + vis.height) return FALSE;
  GtkTextIter n;
  gtk_text_view_get_iter_at_location (view, &n, loc.x, loc.y < vis.y ? vis.y : vis.y + vis.height - qMax (1, loc.height));
  gtk_text_buffer_place_cursor (b, &n);
  return TRUE;
}

void gtk_text_view_set_tabs (GtkTextView *view, PangoTabArray *tabs)
{
  g_object_set_data_full (G_OBJECT (view), "gtkqt-tabs", tabs ? pango_tab_array_copy (tabs) : nullptr,
                          (GDestroyNotify) pango_tab_array_free);
  auto *e = gtkqt_q<QTextEdit> (GTK_WIDGET (view));
  if (!e) return;
  qreal dist = 8 * QFontMetricsF (e->font ()).horizontalAdvance (' ');
  if (tabs && pango_tab_array_get_size (tabs) > 0) {
    gint loc = 0;
    pango_tab_array_get_tab (tabs, 0, nullptr, &loc);
    dist = pango_tab_array_get_positions_in_pixels (tabs) ? loc : loc / (double) PANGO_SCALE;
  }
  if (dist > 0) e->setTabStopDistance (dist);
}

PangoTabArray *gtk_text_view_get_tabs (GtkTextView *view)
{
  auto *t = (PangoTabArray *) g_object_get_data (G_OBJECT (view), "gtkqt-tabs");
  return t ? pango_tab_array_copy (t) : nullptr;
}

} /* extern "C" */

/* ======================================================================
 * GtkTextTagTable: a buffer's table works on the buffer's tags; a table
 * made with gtk_text_tag_table_new keeps its own.
 * ====================================================================== */
struct _GtkTextTagTable {
  GObject parent;
  GtkTextBuffer *buffer;                 /* weak; null for a standalone table */
  QMap<QString, GtkTextTag *> *own;
};
typedef struct { GObjectClass parent_class; } GtkTextTagTableClass;
G_DEFINE_TYPE (GtkTextTagTable, gtk_text_tag_table, G_TYPE_OBJECT)
static void gtk_text_tag_table_init (GtkTextTagTable *t) { t->own = new QMap<QString, GtkTextTag *>; }
static void tag_table_finalize (GObject *o)
{
  auto *t = GTK_TEXT_TAG_TABLE (o);
  for (GtkTextTag *tag : *t->own) g_object_unref (tag);
  delete t->own;
  if (t->buffer) g_object_remove_weak_pointer (G_OBJECT (t->buffer), (gpointer *) &t->buffer);
  G_OBJECT_CLASS (gtk_text_tag_table_parent_class)->finalize (o);
}
static void gtk_text_tag_table_class_init (GtkTextTagTableClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = tag_table_finalize;
  GType t = G_TYPE_FROM_CLASS (klass);
  g_signal_new ("tag-added", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_TEXT_TAG);
  g_signal_new ("tag-removed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_TEXT_TAG);
  g_signal_new ("tag-changed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 2, GTK_TYPE_TEXT_TAG, G_TYPE_BOOLEAN);
}

static QMap<QString, GtkTextTag *> *table_tags (GtkTextTagTable *t)
{
  if (!t) return nullptr;
  return t->buffer ? &bd (t->buffer)->tags : t->own;
}

static QString tag_key (GtkTextTag *tag)
{
  return tag->name ? gtkqt_str (tag->name) : QStringLiteral ("\x01%1").arg ((quintptr) tag);
}

extern "C" {
GtkTextTagTable *gtk_text_tag_table_new (void) { return (GtkTextTagTable *) g_object_new (GTK_TYPE_TEXT_TAG_TABLE, nullptr); }
} /* extern "C" */

/* a buffer made with a table starts with its tags */
static void buffer_take_table_tags (GtkTextBuffer *b, GtkTextTagTable *table)
{
  if (!table || table->buffer) return;
  for (GtkTextTag *t : *table->own)
    if (!bd (b)->tags.contains (tag_key (t))) bd (b)->tags.insert (tag_key (t), GTK_TEXT_TAG (g_object_ref (t)));
}

extern "C" {

GtkTextTagTable *gtk_text_buffer_get_tag_table (GtkTextBuffer *buffer)
{
  auto *t = (GtkTextTagTable *) g_object_get_data (G_OBJECT (buffer), "gtkqt-tag-table");
  if (!t) {
    t = gtk_text_tag_table_new ();
    t->buffer = buffer;
    g_object_add_weak_pointer (G_OBJECT (buffer), (gpointer *) &t->buffer);
    g_object_set_data_full (G_OBJECT (buffer), "gtkqt-tag-table", t, g_object_unref);
  }
  return t;
}

gboolean gtk_text_tag_table_add (GtkTextTagTable *table, GtkTextTag *tag)
{
  auto *tags = table_tags (table);
  if (!tags || !tag || tags->contains (tag_key (tag))) return FALSE;
  tags->insert (tag_key (tag), GTK_TEXT_TAG (g_object_ref (tag)));
  tag->table = table;
  g_signal_emit_by_name (table, "tag-added", tag);
  return TRUE;
}

/* the tag also leaves the text it was applied to */
void gtk_text_tag_table_remove (GtkTextTagTable *table, GtkTextTag *tag)
{
  auto *tags = table_tags (table);
  if (!tags || !tag || tags->value (tag_key (tag)) != tag) return;
  if (table->buffer) {
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds (table->buffer, &s, &e);
    gtk_text_buffer_remove_tag (table->buffer, tag, &s, &e);
  }
  tags->remove (tag_key (tag));
  g_signal_emit_by_name (table, "tag-removed", tag);
  g_object_unref (tag);
}

GtkTextTag *gtk_text_tag_table_lookup (GtkTextTagTable *table, const gchar *name)
{
  auto *tags = table_tags (table);
  return tags && name ? tags->value (gtkqt_str (name)) : nullptr;
}

void gtk_text_tag_table_foreach (GtkTextTagTable *table, GtkTextTagTableForeach func, gpointer data)
{
  auto *tags = table_tags (table);
  if (!tags || !func) return;
  for (GtkTextTag *t : tags->values ()) func (t, data);
}

gint gtk_text_tag_table_get_size (GtkTextTagTable *table)
{
  auto *tags = table_tags (table);
  return tags ? tags->size () : 0;
}
} /* extern "C" */

/* ======================================================================
 * Tags at a position; images and child anchors in the text
 * ====================================================================== */
/* the format of the character at off (a paragraph end's is the next block's) */
static QTextCharFormat char_format_at (GtkTextBuffer *b, int off)
{
  QTextBlock bl = bdoc (b)->findBlock (off);
  if (!bl.isValid ()) return QTextCharFormat ();
  if (off == bl.position () + bl.length () - 1) return bl.next ().isValid () ? bl.next ().charFormat () : QTextCharFormat ();
  for (auto it = bl.begin (); !it.atEnd (); ++it)
    if (it.fragment ().contains (off)) return it.fragment ().charFormat ();
  return QTextCharFormat ();
}

static QList<GtkTextTag *> tags_at (GtkTextBuffer *b, int off)
{
  QList<GtkTextTag *> l;
  if (off < 0 || off >= end_offset (b)) return l;
  const auto props = char_format_at (b, off).properties ();
  for (auto it = props.begin (); it != props.end (); ++it)
    if (it.key () > TAG_PROPERTY_BASE)
      if (GtkTextTag *t = tags_by_id.value (it.key () - TAG_PROPERTY_BASE)) l << t;
  std::sort (l.begin (), l.end (), [] (GtkTextTag *x, GtkTextTag *y) { return x->priority < y->priority; });
  return l;
}

static bool has_tag_at (GtkTextBuffer *b, int off, GtkTextTag *tag)
{
  return tag ? tags_at (b, off).contains (tag) : !tags_at (b, off).isEmpty ();
}

static bool begins_at (GtkTextBuffer *b, int off, GtkTextTag *tag)
{
  if (!tag) {
    QList<GtkTextTag *> now = tags_at (b, off), before = off > 0 ? tags_at (b, off - 1) : QList<GtkTextTag *> ();
    for (GtkTextTag *t : now) if (!before.contains (t)) return true;
    return false;
  }
  return has_tag_at (b, off, tag) && (off == 0 || !has_tag_at (b, off - 1, tag));
}

static bool ends_at (GtkTextBuffer *b, int off, GtkTextTag *tag)
{
  if (off == 0) return false;
  if (!tag) {
    QList<GtkTextTag *> now = tags_at (b, off), before = tags_at (b, off - 1);
    for (GtkTextTag *t : before) if (!now.contains (t)) return true;
    return false;
  }
  return has_tag_at (b, off - 1, tag) && !has_tag_at (b, off, tag);
}

/* where formats can change after off: fragment and paragraph boundaries */
static int next_boundary (GtkTextBuffer *b, int off)
{
  QTextBlock bl = bdoc (b)->findBlock (off);
  if (!bl.isValid ()) return end_offset (b);
  for (auto it = bl.begin (); !it.atEnd (); ++it) {
    QTextFragment f = it.fragment ();
    if (f.position () > off) return f.position ();
    if (f.position () + f.length () > off) return f.position () + f.length ();
  }
  int sep = bl.position () + bl.length () - 1;
  return sep > off ? sep : sep + 1;
}

/* ======================================================================
 * Tags as GTK stacks them: the text keeps which tags it has (a marker
 * property per tag); what Qt shows is composed from those tags by
 * priority, again whenever a tag changes
 * ====================================================================== */
static QTextCharFormat compose (const QTextCharFormat &old, QList<GtkTextTag *> tags)
{
  std::sort (tags.begin (), tags.end (), [] (GtkTextTag *x, GtkTextTag *y) { return x->priority < y->priority; });
  QTextCharFormat f;
  /* what is not a tag's: images and child anchors in the text */
  for (int p : { (int) QTextFormat::ObjectType, (int) QTextFormat::ImageName, (int) QTextFormat::ImageWidth,
                 (int) QTextFormat::ImageHeight, (int) QTextFormat::ObjectIndex, (int) ANCHOR_PROPERTY, (int) CR_PROPERTY })
    if (old.hasProperty (p)) f.setProperty (p, old.property (p));
  for (GtkTextTag *t : tags) f.merge (tag_fmt (t));
  return f;
}

/* the runs in [s, e) composed again, with add / without remove */
static void restyle (GtkTextBuffer *b, int s, int e, GtkTextTag *add, GtkTextTag *remove)
{
  QTextDocument *doc = bdoc (b);
  e = qMin (e, end_offset (b));
  for (int p = s; p < e;) {
    int q = qMin (next_boundary (b, p), e);
    if (q <= p) q = e;
    QTextCharFormat old = char_format_at (b, p);
    QList<GtkTextTag *> tags = tags_at (b, p);
    if (add && !tags.contains (add)) tags << add;
    if (remove) tags.removeAll (remove);
    QTextCharFormat f = compose (old, tags);
    if (f != old) {
      QTextCursor c (doc);
      c.setPosition (p);
      c.setPosition (q, QTextCursor::KeepAnchor);
      c.setCharFormat (f);
    }
    p = q;
  }
}

/* a tag's look changed: compose its runs again, in every buffer, once the
 * program is done changing it */
static QSet<GtkTextTag *> changed_tags;
static void restyle_changed_tags ()
{
  QSet<GtkTextTag *> dirty;
  dirty.swap (changed_tags);
  if (dirty.isEmpty ()) return;
  for (GtkTextBuffer *b : live_buffers) {
    for (int p = 0, e = end_offset (b); p < e;) {
      int q = qMin (next_boundary (b, p), e);
      if (q <= p) q = e;
      QList<GtkTextTag *> tags = tags_at (b, p);
      bool hit = false;
      for (GtkTextTag *t : tags) if (dirty.contains (t)) hit = true;
      if (hit) restyle (b, p, q, nullptr, nullptr);
      p = q;
    }
  }
  for (GtkTextTag *t : dirty) g_object_unref (t);
}
static void tag_changed (GtkTextTag *tag, bool size_changed)
{
  if (!changed_tags.contains (tag)) {
    bool first = changed_tags.isEmpty ();
    changed_tags.insert (GTK_TEXT_TAG (g_object_ref (tag)));
    if (first) QTimer::singleShot (0, qApp, [] { restyle_changed_tags (); });
  }
  if (tag->table) g_signal_emit_by_name (tag->table, "tag-changed", tag, (gboolean) size_changed);
}
extern "C" void gtk_text_tag_changed (GtkTextTag *tag, gboolean size_changed) { tag_changed (tag, size_changed); }
/* views about to draw or measure see the tags as they are now */
void gtkqt_text_restyle_now () { restyle_changed_tags (); }

/* an anchor's widgets, one per view (the view's viewport) */
struct AnchorData {
  GtkTextBuffer *buffer = nullptr;
  QList<QPair<QPointer<QWidget>, GtkWidget *>> widgets;
  bool deleted = false;
};
typedef struct { GObjectClass parent_class; } GtkTextChildAnchorClass;
G_DEFINE_TYPE (GtkTextChildAnchor, gtk_text_child_anchor, G_TYPE_OBJECT)
static AnchorData *ad (GtkTextChildAnchor *a) { return static_cast<AnchorData *> (a->segment); }
static void gtk_text_child_anchor_init (GtkTextChildAnchor *a) { a->segment = new AnchorData; }
static void anchor_finalize (GObject *o)
{
  delete ad ((GtkTextChildAnchor *) o);
  G_OBJECT_CLASS (gtk_text_child_anchor_parent_class)->finalize (o);
}
static void gtk_text_child_anchor_class_init (GtkTextChildAnchorClass *klass) { G_OBJECT_CLASS (klass)->finalize = anchor_finalize; }

static GtkTextChildAnchor *anchor_of (const QTextFormat &f)
{
  return f.hasProperty (ANCHOR_PROPERTY) ? (GtkTextChildAnchor *) (quintptr) f.property (ANCHOR_PROPERTY).toULongLong () : nullptr;
}

static QWidget *anchor_widget (GtkTextChildAnchor *a, QWidget *viewport)
{
  for (auto &p : ad (a)->widgets)
    if (p.first == viewport && !p.second->priv->destroyed) return gtkqt_qw (p.second);
  return nullptr;
}

/* Lays out anchors as inline objects the size of their widget, and puts
 * the widget where the object is drawn. qobject_cast finds the interface
 * through qt_metacast, written out here (no moc). */
enum { ANCHOR_OBJECT = QTextFormat::UserObject + 7 };
class GtkQtAnchorHandler : public QObject, public QTextObjectInterface {
public:
  using QObject::QObject;
  void *qt_metacast (const char *name) override
  {
    if (name && !strcmp (name, qobject_interface_iid<QTextObjectInterface *> ())) return static_cast<QTextObjectInterface *> (this);
    return QObject::qt_metacast (name);
  }
  QSizeF intrinsicSize (QTextDocument *, int, const QTextFormat &f) override
  {
    GtkTextChildAnchor *a = anchor_of (f);
    if (!a) return QSizeF ();
    for (auto &p : ad (a)->widgets)
      if (p.first && !p.second->priv->destroyed && gtk_widget_get_visible (p.second))
        if (QWidget *w = gtkqt_qw (p.second)) return QSizeF (w->sizeHint ().expandedTo (w->minimumSize ()));
    return QSizeF ();
  }
  void drawObject (QPainter *painter, const QRectF &rect, QTextDocument *, int, const QTextFormat &f) override
  {
    GtkTextChildAnchor *a = anchor_of (f);
    auto *viewport = dynamic_cast<QWidget *> (painter->device ());
    QWidget *w = a && viewport ? anchor_widget (a, viewport) : nullptr;
    if (!w) return;
    QRect r = painter->transform ().mapRect (rect).toRect ();
    if (w->geometry () != r) w->setGeometry (r);
  }
};

static void anchors_enable (GtkTextBuffer *b)
{
  QAbstractTextDocumentLayout *l = bdoc (b)->documentLayout ();
  if (!l->property ("_gtkqt_anchors").toBool ()) {
    l->registerHandler (ANCHOR_OBJECT, new GtkQtAnchorHandler (l));
    l->setProperty ("_gtkqt_anchors", true);
  }
}

static int anchor_offset (GtkTextChildAnchor *a)
{
  GtkTextBuffer *b = ad (a)->buffer;
  if (!b || ad (a)->deleted) return -1;
  QString text = bdoc (b)->toPlainText ();
  for (int i = text.indexOf (QChar::ObjectReplacementCharacter); i >= 0; i = text.indexOf (QChar::ObjectReplacementCharacter, i + 1))
    if (anchor_of (char_format_at (b, i)) == a) return i;
  ad (a)->deleted = true;
  return -1;
}

extern "C" {

static void real_insert_pixbuf (GtkTextBuffer *b, GtkTextIter *iter, GdkPixbuf *pixbuf)
{
  if (!GDK_IS_PIXBUF (pixbuf)) return;
  QString name = QStringLiteral ("gtkqt-pixbuf:%1").arg ((quintptr) pixbuf, 0, 16);
  QImage img = gtkqt_pixbuf_image ((GdkPixbuf *) pixbuf);
  bdoc (b)->addResource (QTextDocument::ImageResource, QUrl (name), img);
  if (!bd (b)->pixbufs.contains (name)) bd (b)->pixbufs.insert (name, (GdkPixbuf *) g_object_ref (pixbuf));
  int pos = qBound (0, iter_off (iter), end_offset (b));
  OwnEdit own (b);
  QTextCursor c (bdoc (b));
  c.setPosition (pos);
  QTextImageFormat f;
  f.setName (name);
  f.setWidth (img.width ());
  f.setHeight (img.height ());
  c.insertImage (f);
  marks_inserted (b, pos, 1);
  buffer_pull_cursor (b);
  iter_init (iter, b, pos + 1);
}

static void real_insert_child_anchor (GtkTextBuffer *b, GtkTextIter *iter, GtkTextChildAnchor *anchor)
{
  auto *a = (GtkTextChildAnchor *) anchor;
  if (ad (a)->buffer) return;
  anchors_enable (b);
  ad (a)->buffer = b;
  bd (b)->anchors << (GtkTextChildAnchor *) g_object_ref (a);
  int pos = qBound (0, iter_off (iter), end_offset (b));
  OwnEdit own (b);
  QTextCursor c (bdoc (b));
  c.setPosition (pos);
  QTextCharFormat f;
  f.setObjectType (ANCHOR_OBJECT);
  f.setProperty (ANCHOR_PROPERTY, (qulonglong) (quintptr) a);
  c.insertText (QString (QChar::ObjectReplacementCharacter), f);
  marks_inserted (b, pos, 1);
  buffer_pull_cursor (b);
  iter_init (iter, b, pos + 1);
}

void gtk_text_buffer_insert_pixbuf (GtkTextBuffer *b, GtkTextIter *iter, GdkPixbuf *pixbuf)
{
  g_signal_emit_by_name (b, "insert-pixbuf", iter, pixbuf);
}

void gtk_text_buffer_insert_child_anchor (GtkTextBuffer *b, GtkTextIter *iter, GtkTextChildAnchor *anchor)
{
  g_signal_emit_by_name (b, "insert-child-anchor", iter, anchor);
}

GtkTextChildAnchor *gtk_text_buffer_create_child_anchor (GtkTextBuffer *b, GtkTextIter *iter)
{
  GtkTextChildAnchor *a = gtk_text_child_anchor_new ();
  gtk_text_buffer_insert_child_anchor (b, iter, a);
  g_object_unref (a);   /* the buffer holds it */
  return a;
}

GtkTextChildAnchor *gtk_text_child_anchor_new (void) { return (GtkTextChildAnchor *) g_object_new (GTK_TYPE_TEXT_CHILD_ANCHOR, nullptr); }

GList *gtk_text_child_anchor_get_widgets (GtkTextChildAnchor *a)
{
  GList *l = nullptr;
  for (auto &p : ad (a)->widgets) if (!p.second->priv->destroyed) l = g_list_append (l, p.second);
  return l;
}

gboolean gtk_text_child_anchor_get_deleted (GtkTextChildAnchor *a) { return anchor_offset (a) < 0; }

GtkTextChildAnchor *gtk_text_iter_get_child_anchor (const GtkTextIter *iter) { return anchor_of (char_format_at (ib (iter), iter_off (iter))); }

GdkPixbuf *gtk_text_iter_get_pixbuf (const GtkTextIter *iter)
{
  QTextCharFormat f = char_format_at (ib (iter), iter_off (iter));
  return f.isImageFormat () ? bd (ib (iter))->pixbufs.value (f.toImageFormat ().name ()) : nullptr;
}

/* an anchored widget whose size request changes lays its anchor out again */
class GtkQtAnchorWatch : public QObject {
public:
  GtkTextChildAnchor *anchor;
  GtkQtAnchorWatch (QObject *parent, GtkTextChildAnchor *a) : QObject (parent), anchor (a) {}
  bool eventFilter (QObject *, QEvent *e) override
  {
    if (e->type () == QEvent::LayoutRequest) {
      int off = anchor_offset (anchor);
      if (off >= 0) bdoc (ad (anchor)->buffer)->markContentsDirty (off, 1);
    }
    return false;
  }
};

/* the widget goes into this view's viewport, where the anchor is drawn */
void gtk_text_view_add_child_at_anchor (GtkTextView *view, GtkWidget *child, GtkTextChildAnchor *anchor)
{
  GtkQtTextEdit *e = text_edit (view);
  if (!e || !child || !anchor || child->parent) return;
  ad (anchor)->widgets << qMakePair (QPointer<QWidget> (e->viewport ()), child);
  g_object_set_data (G_OBJECT (child), "gtkqt-text-anchor", anchor);
  gtkqt_container_adopt (GTK_CONTAINER (view), child);
  if (QWidget *qw = gtkqt_qw (child)) qw->installEventFilter (new GtkQtAnchorWatch (qw, anchor));
  /* GTK's resize pass allocates the view again once a child is added */
  if (!e->property ("_gtkqt_realloc").toBool ()) {
    e->setProperty ("_gtkqt_realloc", true);
    QPointer<QTextEdit> guard (e);
    GtkWidget *vw = GTK_WIDGET (view);
    QTimer::singleShot (0, e, [guard, vw] {
      if (!guard) return;
      guard->setProperty ("_gtkqt_realloc", false);
      GtkAllocation a = vw->allocation;
      g_signal_emit_by_name (vw, "size-allocate", &a);
    });
  }
  int off = anchor_offset (anchor);
  if (off >= 0) bdoc (ad (anchor)->buffer)->markContentsDirty (off, 1);
}

gboolean gtk_text_iter_has_tag (const GtkTextIter *iter, GtkTextTag *tag) { return tag && has_tag_at (ib (iter), iter_off (iter), tag); }

GSList *gtk_text_iter_get_tags (const GtkTextIter *iter)
{
  GSList *l = nullptr;
  for (GtkTextTag *t : tags_at (ib (iter), iter_off (iter))) l = g_slist_append (l, t);
  return l;
}

GSList *gtk_text_iter_get_toggled_tags (const GtkTextIter *iter, gboolean toggled_on)
{
  GtkTextBuffer *b = ib (iter);
  int off = iter_off (iter);
  QList<GtkTextTag *> now = tags_at (b, off), before = off > 0 ? tags_at (b, off - 1) : QList<GtkTextTag *> ();
  GSList *l = nullptr;
  for (GtkTextTag *t : toggled_on ? now : before)
    if (!(toggled_on ? before : now).contains (t)) l = g_slist_append (l, t);
  return l;
}

gboolean gtk_text_iter_begins_tag (const GtkTextIter *iter, GtkTextTag *tag) { return begins_at (ib (iter), iter_off (iter), tag); }
gboolean gtk_text_iter_starts_tag (const GtkTextIter *iter, GtkTextTag *tag) { return begins_at (ib (iter), iter_off (iter), tag); }
gboolean gtk_text_iter_ends_tag (const GtkTextIter *iter, GtkTextTag *tag) { return ends_at (ib (iter), iter_off (iter), tag); }
gboolean gtk_text_iter_toggles_tag (const GtkTextIter *iter, GtkTextTag *tag)
{
  return begins_at (ib (iter), iter_off (iter), tag) || ends_at (ib (iter), iter_off (iter), tag);
}

gboolean gtk_text_iter_forward_to_tag_toggle (GtkTextIter *iter, GtkTextTag *tag)
{
  GtkTextBuffer *b = ib (iter);
  int end = end_offset (b), off = iter_off (iter);
  if (off >= end) return FALSE;
  for (int p = next_boundary (b, off); p < end; p = next_boundary (b, p))
    if (begins_at (b, p, tag) || ends_at (b, p, tag)) { iter_init (iter, b, p); return TRUE; }
  iter_init (iter, b, end);
  return ends_at (b, end, tag);
}

gboolean gtk_text_iter_backward_to_tag_toggle (GtkTextIter *iter, GtkTextTag *tag)
{
  GtkTextBuffer *b = ib (iter);
  int off = iter_off (iter);
  for (int p = off - 1; p > 0; p--)
    if (begins_at (b, p, tag) || ends_at (b, p, tag)) { iter_init (iter, b, p); return TRUE; }
  iter_init (iter, b, 0);
  return off > 0 && begins_at (b, 0, tag);
}

} /* extern "C" */

static void text_view_place (GtkContainer *c, GtkWidget *child)
{
  GtkQtTextEdit *e = text_edit (GTK_TEXT_VIEW (c));
  QWidget *qw = gtkqt_qw (child);
  if (!e || !qw) return;
  qw->setParent (e->viewport ());
  qw->move (-10000, -10000);   /* until its anchor is drawn */
}

static void text_view_unplace (GtkContainer *, GtkWidget *child)
{
  if (auto *a = (GtkTextChildAnchor *) g_object_get_data (G_OBJECT (child), "gtkqt-text-anchor")) {
    auto &l = ad (a)->widgets;
    for (int i = l.size () - 1; i >= 0; i--) if (l[i].second == child) l.removeAt (i);
    g_object_set_data (G_OBJECT (child), "gtkqt-text-anchor", nullptr);
  }
  if (QWidget *qw = gtkqt_qw (child)) qw->setParent (nullptr);
}

/* ======================================================================
 * GtkTextAttributes, tag priorities and events, cursor positions
 * ====================================================================== */
extern "C" {

GtkTextAttributes *gtk_text_attributes_new (void)
{
  auto *a = g_new0 (GtkTextAttributes, 1);
  a->refcount = 1;
  a->font_scale = 1.0;
  a->editable = TRUE;
  a->justification = GTK_JUSTIFY_LEFT;
  a->direction = GTK_TEXT_DIR_NONE;
  a->language = pango_language_get_default ();
  return a;
}

void gtk_text_attributes_copy_values (GtkTextAttributes *src, GtkTextAttributes *dest)
{
  if (!src || !dest || src == dest) return;
  guint refcount = dest->refcount;
  if (dest->font) pango_font_description_free (dest->font);
  if (dest->tabs) pango_tab_array_free (dest->tabs);
  if (dest->pg_bg_color) gdk_color_free (dest->pg_bg_color);
  if (dest->appearance.bg_stipple) g_object_unref (dest->appearance.bg_stipple);
  if (dest->appearance.fg_stipple) g_object_unref (dest->appearance.fg_stipple);
  *dest = *src;
  dest->refcount = refcount;
  dest->realized = FALSE;
  if (src->font) dest->font = pango_font_description_copy (src->font);
  if (src->tabs) dest->tabs = pango_tab_array_copy (src->tabs);
  if (src->pg_bg_color) dest->pg_bg_color = gdk_color_copy (src->pg_bg_color);
  if (src->appearance.bg_stipple) g_object_ref (src->appearance.bg_stipple);
  if (src->appearance.fg_stipple) g_object_ref (src->appearance.fg_stipple);
}

GtkTextAttributes *gtk_text_attributes_copy (GtkTextAttributes *src)
{
  GtkTextAttributes *a = gtk_text_attributes_new ();
  gtk_text_attributes_copy_values (src, a);
  return a;
}

GtkTextAttributes *gtk_text_attributes_ref (GtkTextAttributes *a) { if (a) a->refcount++; return a; }

void gtk_text_attributes_unref (GtkTextAttributes *a)
{
  if (!a || --a->refcount > 0) return;
  if (a->font) pango_font_description_free (a->font);
  if (a->tabs) pango_tab_array_free (a->tabs);
  if (a->pg_bg_color) gdk_color_free (a->pg_bg_color);
  if (a->appearance.bg_stipple) g_object_unref (a->appearance.bg_stipple);
  if (a->appearance.fg_stipple) g_object_unref (a->appearance.fg_stipple);
  g_free (a);
}

GType gtk_text_attributes_get_type (void)
{
  static GType t = g_boxed_type_register_static ("GtkTextAttributes", (GBoxedCopyFunc) gtk_text_attributes_ref,
                                                 (GBoxedFreeFunc) gtk_text_attributes_unref);
  return t;
}

gint gtk_text_tag_get_priority (GtkTextTag *tag) { return tag->priority; }

/* tags with a higher priority win where they overlap: applied again on top */
void gtk_text_tag_set_priority (GtkTextTag *tag, gint priority)
{
  if (tag->priority == priority) return;
  tag->priority = priority;
  tag_changed (tag, true);
}

gboolean gtk_text_tag_event (GtkTextTag *tag, GObject *event_object, GdkEvent *event, const GtkTextIter *iter)
{
  gboolean handled = FALSE;
  g_signal_emit_by_name (tag, "event", event_object, event, iter, &handled);
  return handled;
}

gboolean gtk_text_iter_forward_cursor_positions (GtkTextIter *iter, gint count)
{
  if (count < 0) return gtk_text_iter_backward_cursor_positions (iter, -count);
  gboolean moved = FALSE;
  while (count-- > 0 && gtk_text_iter_forward_cursor_position (iter)) moved = TRUE;
  return moved && !gtk_text_iter_is_end (iter);
}

gboolean gtk_text_iter_backward_cursor_positions (GtkTextIter *iter, gint count)
{
  if (count < 0) return gtk_text_iter_forward_cursor_positions (iter, -count);
  gboolean moved = FALSE;
  while (count-- > 0 && gtk_text_iter_backward_cursor_position (iter)) moved = TRUE;
  return moved;
}

} /* extern "C" */


/* ---------- gtk_text_buffer_insert_range: text with its tags ---------- */
extern "C" {
void gtk_text_buffer_insert_range (GtkTextBuffer *b, GtkTextIter *iter, const GtkTextIter *start, const GtkTextIter *end)
{
  GtkTextBuffer *src = gtk_text_iter_get_buffer (start);
  GtkTextIter s = *start, e = *end;
  gtk_text_iter_order (&s, &e);
  /* the pieces between tag toggles, read before anything changes (the
   * range may be in this very buffer) */
  struct Piece { gchar *text; GSList *tags; };
  QList<Piece> pieces;
  GtkTextIter a = s;
  while (gtk_text_iter_compare (&a, &e) < 0) {
    GtkTextIter z = a;
    if (!gtk_text_iter_forward_to_tag_toggle (&z, nullptr) || gtk_text_iter_compare (&z, &e) > 0) z = e;
    pieces << Piece { gtk_text_buffer_get_slice (src, &a, &z, TRUE), gtk_text_iter_get_tags (&a) };
    a = z;
  }
  GtkTextTagTable *src_table = gtk_text_buffer_get_tag_table (src), *table = gtk_text_buffer_get_tag_table (b);
  GtkTextMark *at = gtk_text_buffer_create_mark (b, nullptr, iter, FALSE);
  for (Piece &p : pieces) {
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_mark (b, &it, at);
    int from = gtk_text_iter_get_offset (&it);
    gtk_text_buffer_insert (b, &it, p.text, -1);
    GtkTextIter ps;
    gtk_text_buffer_get_iter_at_offset (b, &ps, from);
    for (GSList *l = p.tags; l; l = l->next) {
      auto *tag = (GtkTextTag *) l->data;
      if (src_table != table) {
        gchar *name = nullptr;
        g_object_get (tag, "name", &name, nullptr);
        tag = name ? gtk_text_tag_table_lookup (table, name) : nullptr;
        g_free (name);
      }
      if (tag) gtk_text_buffer_apply_tag (b, tag, &ps, &it);
    }
    g_free (p.text);
    g_slist_free (p.tags);
  }
  gtk_text_buffer_get_iter_at_mark (b, iter, at);
  gtk_text_buffer_delete_mark (b, at);
}

gboolean gtk_text_buffer_insert_range_interactive (GtkTextBuffer *b, GtkTextIter *iter, const GtkTextIter *start, const GtkTextIter *end,
                                                   gboolean default_editable)
{
  if (!gtk_text_iter_can_insert (iter, default_editable)) return FALSE;
  gtk_text_buffer_insert_range (b, iter, start, end);
  return TRUE;
}

/* GTK hands events to their widgets; a key event goes where Qt would send
 * it, and Alt+mnemonic opens the window's menu (as when it came from the
 * window system) */
void gtk_main_do_event (GdkEvent *event)
{
  GtkWidget *w = gtk_get_event_widget (event);
  if (!w) return;
  if (event->type == GDK_DELETE) {
    /* as GTK: a window nobody keeps is destroyed */
    GtkWidget *top = gtk_widget_get_toplevel (w);
    g_object_ref (top);
    if (!gtk_widget_event (top, event)) gtk_widget_destroy (top);
    g_object_unref (top);
    return;
  }
  if (event->type != GDK_KEY_PRESS && event->type != GDK_KEY_RELEASE) { gtk_widget_event (w, event); return; }
  QWidget *top = gtkqt_qw (gtk_widget_get_toplevel (w));
  if (!top) return;
  const GdkEventKey *k = &event->key;
  if (event->type == GDK_KEY_PRESS && (k->state & GDK_MOD1_MASK)) {
    gunichar c = g_unichar_tolower (gdk_keyval_to_unicode (k->keyval));
    for (QMenuBar *bar : top->findChildren<QMenuBar *> ())
      if (bar->isVisible ())
        for (QAction *a : bar->actions ()) {
          QKeySequence m = QKeySequence::mnemonic (a->text ());
          if (c && !m.isEmpty () && (m[0].key () == (Qt::Key) QChar (c).toUpper ().unicode ())) {
            bar->setActiveAction (a);
            return;
          }
        }
  }
  QWidget *target = top->focusWidget () ? top->focusWidget () : top;
  Qt::KeyboardModifiers mods;
  if (k->state & GDK_SHIFT_MASK) mods |= Qt::ShiftModifier;
  if (k->state & GDK_CONTROL_MASK) mods |= Qt::ControlModifier;
  if (k->state & GDK_MOD1_MASK) mods |= Qt::AltModifier;
  gunichar uc = gdk_keyval_to_unicode (k->keyval);
  QKeyEvent ev (event->type == GDK_KEY_PRESS ? QEvent::KeyPress : QEvent::KeyRelease, gtkqt_keyval_to_qt_key (k->keyval), mods,
                uc ? QString (QChar (uc)) : QString ());
  QApplication::sendEvent (target, &ev);
}
}

/* ======================================================================
 * GTK 3 text buffer extras: backspace, markup, (de)serialization formats
 * ====================================================================== */
namespace {
struct TextFormat {
  GdkAtom atom;
  gpointer func;
  gpointer user_data;
  GDestroyNotify destroy;
};
struct TextFormats {
  QList<TextFormat> serialize, deserialize;
  ~TextFormats ()
  {
    for (const TextFormat &f : serialize + deserialize) if (f.destroy) f.destroy (f.user_data);
  }
};
TextFormats *text_formats (GtkTextBuffer *b)
{
  auto *f = static_cast<TextFormats *> (g_object_get_data (G_OBJECT (b), "gtkqt-text-formats"));
  if (!f) {
    f = new TextFormats;
    g_object_set_data_full (G_OBJECT (b), "gtkqt-text-formats", f, [] (gpointer p) { delete static_cast<TextFormats *> (p); });
  }
  return f;
}
GdkAtom *formats_array (const QList<TextFormat> &l, gint *n)
{
  if (n) *n = l.size ();
  GdkAtom *a = g_new0 (GdkAtom, l.size () + 1);
  for (int i = 0; i < l.size (); i++) a[i] = l[i].atom;
  return a;
}
}

extern "C" {

/* deletes the cursor position before iter (a whole grapheme, a \r\n
 * pair); iter ends where the text was */
gboolean gtk_text_buffer_backspace (GtkTextBuffer *buffer, GtkTextIter *iter, gboolean interactive, gboolean default_editable)
{
  GtkTextIter start = *iter, end = *iter;
  if (!gtk_text_iter_backward_cursor_position (&start)) return FALSE;
  if (interactive && !gtk_text_iter_can_insert (&start, default_editable)) return FALSE;
  gtk_text_buffer_begin_user_action (buffer);
  gboolean ok = interactive ? gtk_text_buffer_delete_interactive (buffer, &start, &end, default_editable)
                            : (gtk_text_buffer_delete (buffer, &start, &end), TRUE);
  gtk_text_buffer_end_user_action (buffer);
  *iter = start;
  return ok;
}

/* Pango markup: the text goes in with anonymous tags for its attributes */
void gtk_text_buffer_insert_markup (GtkTextBuffer *buffer, GtkTextIter *iter, const gchar *markup, gint len)
{
  PangoAttrList *attrs = nullptr;
  gchar *text = nullptr;
  GError *err = nullptr;
  if (!pango_parse_markup (markup, len, 0, &attrs, &text, nullptr, &err)) {
    g_warning ("Invalid markup string: %s", err ? err->message : "");
    g_clear_error (&err);
    return;
  }
  gint start_off = gtk_text_iter_get_offset (iter);
  GtkTextMark *mark = gtk_text_buffer_create_mark (buffer, nullptr, iter, TRUE);
  gtk_text_buffer_insert (buffer, iter, text, -1);
  PangoAttrIterator *it = pango_attr_list_get_iterator (attrs);
  do {
    gint bs, be;
    pango_attr_iterator_range (it, &bs, &be);
    if (be == G_MAXINT) be = (gint) strlen (text);
    if (bs >= be) continue;
    GSList *list = pango_attr_iterator_get_attrs (it);
    if (!list) continue;
    GtkTextTag *tag = gtk_text_buffer_create_tag (buffer, nullptr, nullptr);
    for (GSList *l = list; l; l = l->next) {
      auto *a = (PangoAttribute *) l->data;
      switch (a->klass->type) {
      case PANGO_ATTR_WEIGHT: g_object_set (tag, "weight", ((PangoAttrInt *) a)->value, nullptr); break;
      case PANGO_ATTR_STYLE: g_object_set (tag, "style", ((PangoAttrInt *) a)->value, nullptr); break;
      case PANGO_ATTR_UNDERLINE: g_object_set (tag, "underline", ((PangoAttrInt *) a)->value, nullptr); break;
      case PANGO_ATTR_STRIKETHROUGH: g_object_set (tag, "strikethrough", (gboolean) ((PangoAttrInt *) a)->value, nullptr); break;
      case PANGO_ATTR_RISE: g_object_set (tag, "rise", ((PangoAttrInt *) a)->value, nullptr); break;
      case PANGO_ATTR_SIZE: g_object_set (tag, "size", ((PangoAttrInt *) a)->value, nullptr); break;
      case PANGO_ATTR_SCALE: g_object_set (tag, "scale", ((PangoAttrFloat *) a)->value, nullptr); break;
      case PANGO_ATTR_FAMILY: g_object_set (tag, "family", ((PangoAttrString *) a)->value, nullptr); break;
      case PANGO_ATTR_FONT_DESC: g_object_set (tag, "font-desc", ((PangoAttrFontDesc *) a)->desc, nullptr); break;
      case PANGO_ATTR_FOREGROUND:
      case PANGO_ATTR_BACKGROUND: {
        PangoColor c = ((PangoAttrColor *) a)->color;
        GdkRGBA rgba = { c.red / 65535.0, c.green / 65535.0, c.blue / 65535.0, 1.0 };
        g_object_set (tag, a->klass->type == PANGO_ATTR_FOREGROUND ? "foreground-rgba" : "background-rgba", &rgba, nullptr);
        break;
      }
      default: break;
      }
    }
    g_slist_free_full (list, (GDestroyNotify) pango_attribute_destroy);
    GtkTextIter s, e;
    gtk_text_buffer_get_iter_at_offset (buffer, &s, start_off + (gint) g_utf8_pointer_to_offset (text, text + bs));
    gtk_text_buffer_get_iter_at_offset (buffer, &e, start_off + (gint) g_utf8_pointer_to_offset (text, text + be));
    gtk_text_buffer_apply_tag (buffer, tag, &s, &e);
  } while (pango_attr_iterator_next (it));
  pango_attr_iterator_destroy (it);
  pango_attr_list_unref (attrs);
  g_free (text);
  gtk_text_buffer_delete_mark (buffer, mark);
}

GdkAtom gtk_text_buffer_register_serialize_format (GtkTextBuffer *buffer, const gchar *mime_type, GtkTextBufferSerializeFunc function,
                                                   gpointer user_data, GDestroyNotify user_data_destroy)
{
  GdkAtom atom = gdk_atom_intern (mime_type, FALSE);
  gtk_text_buffer_unregister_serialize_format (buffer, atom);
  text_formats (buffer)->serialize << TextFormat { atom, (gpointer) function, user_data, user_data_destroy };
  return atom;
}

GdkAtom gtk_text_buffer_register_deserialize_format (GtkTextBuffer *buffer, const gchar *mime_type, GtkTextBufferDeserializeFunc function,
                                                     gpointer user_data, GDestroyNotify user_data_destroy)
{
  GdkAtom atom = gdk_atom_intern (mime_type, FALSE);
  gtk_text_buffer_unregister_deserialize_format (buffer, atom);
  text_formats (buffer)->deserialize << TextFormat { atom, (gpointer) function, user_data, user_data_destroy };
  return atom;
}

void gtk_text_buffer_unregister_serialize_format (GtkTextBuffer *buffer, GdkAtom format)
{
  auto &l = text_formats (buffer)->serialize;
  for (int i = 0; i < l.size (); i++)
    if (l[i].atom == format) { if (l[i].destroy) l[i].destroy (l[i].user_data); l.removeAt (i); return; }
}

void gtk_text_buffer_unregister_deserialize_format (GtkTextBuffer *buffer, GdkAtom format)
{
  auto &l = text_formats (buffer)->deserialize;
  for (int i = 0; i < l.size (); i++)
    if (l[i].atom == format) { if (l[i].destroy) l[i].destroy (l[i].user_data); l.removeAt (i); return; }
}

GdkAtom *gtk_text_buffer_get_serialize_formats (GtkTextBuffer *buffer, gint *n_formats)
{
  return formats_array (text_formats (buffer)->serialize, n_formats);
}

GdkAtom *gtk_text_buffer_get_deserialize_formats (GtkTextBuffer *buffer, gint *n_formats)
{
  return formats_array (text_formats (buffer)->deserialize, n_formats);
}

guint8 *gtk_text_buffer_serialize (GtkTextBuffer *register_buffer, GtkTextBuffer *content_buffer, GdkAtom format,
                                   const GtkTextIter *start, const GtkTextIter *end, gsize *length)
{
  if (length) *length = 0;
  for (const TextFormat &f : text_formats (register_buffer)->serialize)
    if (f.atom == format)
      return ((GtkTextBufferSerializeFunc) f.func) (register_buffer, content_buffer, start, end, length, f.user_data);
  return nullptr;
}

gboolean gtk_text_buffer_deserialize (GtkTextBuffer *register_buffer, GtkTextBuffer *content_buffer, GdkAtom format,
                                      GtkTextIter *iter, const guint8 *data, gsize length, GError **error)
{
  for (const TextFormat &f : text_formats (register_buffer)->deserialize)
    if (f.atom == format) {
      gboolean create_tags = !g_object_get_data (G_OBJECT (register_buffer), "gtkqt-no-create-tags");
      return ((GtkTextBufferDeserializeFunc) f.func) (register_buffer, content_buffer, iter, data, length, create_tags, f.user_data, error);
    }
  g_set_error (error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "No deserialize function found for format %s", "?");
  return FALSE;
}

void gtk_text_buffer_deserialize_set_can_create_tags (GtkTextBuffer *buffer, GdkAtom, gboolean can_create_tags)
{
  g_object_set_data (G_OBJECT (buffer), "gtkqt-no-create-tags", GINT_TO_POINTER (!can_create_tags));
}
gboolean gtk_text_buffer_deserialize_get_can_create_tags (GtkTextBuffer *buffer, GdkAtom)
{
  return !g_object_get_data (G_OBJECT (buffer), "gtkqt-no-create-tags");
}

} /* extern "C" */
