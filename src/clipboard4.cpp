/* GTK 4 clipboard: GdkClipboard on QClipboard, GdkContentProvider,
 * GdkContentFormats and GdkFileList.
 *
 * A provider set on a clipboard becomes a QMimeData that asks the provider
 * for each format only when someone pastes, as GTK does; reading goes the
 * other way, from QClipboard's QMimeData into GValues or input streams.
 * Results are delivered from the main loop (GTask), never synchronously. */
#include "gtkqt-private.h"
#include <QtWidgets>
#include <gobject/gvaluecollector.h>

#define GDK_CONTENT_PROVIDER_CLASS(k) ((GdkContentProviderClass *) (k))

/* ======================================================================
 * GdkContentFormats: MIME types and GTypes, reference counted
 * ====================================================================== */
struct _GdkContentFormats {
  int ref;
  GPtrArray *mimes;   /* interned, NULL-terminated */
  GArray *gtypes;     /* 0-terminated */
};
struct _GdkContentFormatsBuilder { int ref; GdkContentFormats *f; };

static GdkContentFormats *formats_alloc ()
{
  auto *f = g_new0 (GdkContentFormats, 1);
  f->ref = 1;
  f->mimes = g_ptr_array_new ();
  g_ptr_array_add (f->mimes, nullptr);
  f->gtypes = g_array_new (TRUE, TRUE, sizeof (GType));
  return f;
}
static bool formats_has_mime (GdkContentFormats *f, const char *m)
{
  const char *im = g_intern_string (m);
  for (guint i = 0; i + 1 < f->mimes->len; i++) if (g_ptr_array_index (f->mimes, i) == im) return true;
  return false;
}
static bool formats_has_gtype (GdkContentFormats *f, GType t)
{
  for (guint i = 0; i < f->gtypes->len; i++) if (g_array_index (f->gtypes, GType, i) == t) return true;
  return false;
}
static void formats_add_mime (GdkContentFormats *f, const char *m)
{
  if (!m || formats_has_mime (f, m)) return;
  f->mimes->pdata[f->mimes->len - 1] = (gpointer) g_intern_string (m);
  g_ptr_array_add (f->mimes, nullptr);
}
static void formats_add_gtype (GdkContentFormats *f, GType t)
{
  if (t && !formats_has_gtype (f, t)) g_array_append_val (f->gtypes, t);
}

/* the MIME types a GType's values are written as (GTK's serializers) */
static const char *const string_mimes[] = { "text/plain;charset=utf-8", "text/plain", nullptr };
static const char *const uri_mimes[] = { "text/uri-list", nullptr };
static const char *const *gtype_mimes (GType t)
{
  if (t == G_TYPE_STRING) return string_mimes;
  if (t == G_TYPE_FILE || g_type_is_a (t, G_TYPE_FILE) || t == GDK_TYPE_FILE_LIST) return uri_mimes;
  return nullptr;
}
static bool mime_is_text (const char *m) { return m && g_str_has_prefix (m, "text/plain"); }

extern "C" {

GType gdk_content_formats_get_type (void)
{
  static GType t = g_boxed_type_register_static ("GdkContentFormats", (GBoxedCopyFunc) gdk_content_formats_ref,
                                                 (GBoxedFreeFunc) gdk_content_formats_unref);
  return t;
}
GdkContentFormats *gdk_content_formats_new (const char **mime_types, guint n)
{
  GdkContentFormats *f = formats_alloc ();
  for (guint i = 0; mime_types && i < n; i++) formats_add_mime (f, mime_types[i]);
  return f;
}
GdkContentFormats *gdk_content_formats_new_for_gtype (GType type)
{
  GdkContentFormats *f = formats_alloc ();
  formats_add_gtype (f, type);
  return f;
}
GdkContentFormats *gdk_content_formats_ref (GdkContentFormats *f) { if (f) f->ref++; return f; }
void gdk_content_formats_unref (GdkContentFormats *f)
{
  if (!f || --f->ref > 0) return;
  g_ptr_array_unref (f->mimes);
  g_array_unref (f->gtypes);
  g_free (f);
}
const char * const *gdk_content_formats_get_mime_types (GdkContentFormats *f, gsize *n)
{
  if (n) *n = f->mimes->len - 1;
  return (const char * const *) f->mimes->pdata;
}
const GType *gdk_content_formats_get_gtypes (GdkContentFormats *f, gsize *n)
{
  if (n) *n = f->gtypes->len;
  return f->gtypes->len ? (const GType *) f->gtypes->data : nullptr;
}
gboolean gdk_content_formats_contain_mime_type (GdkContentFormats *f, const char *m) { return formats_has_mime (f, m); }
gboolean gdk_content_formats_contain_gtype (GdkContentFormats *f, GType t) { return formats_has_gtype (f, t); }
const char *gdk_content_formats_match_mime_type (GdkContentFormats *a, GdkContentFormats *b)
{
  for (guint i = 0; i + 1 < a->mimes->len; i++)
    if (formats_has_mime (b, (const char *) g_ptr_array_index (a->mimes, i))) return (const char *) g_ptr_array_index (a->mimes, i);
  return nullptr;
}
gboolean gdk_content_formats_match (GdkContentFormats *a, GdkContentFormats *b)
{
  if (gdk_content_formats_match_mime_type (a, b)) return TRUE;
  for (guint i = 0; i < a->gtypes->len; i++) if (formats_has_gtype (b, g_array_index (a->gtypes, GType, i))) return TRUE;
  return FALSE;
}
GdkContentFormats *gdk_content_formats_union (GdkContentFormats *a, GdkContentFormats *b)
{
  GdkContentFormats *f = formats_alloc ();
  for (GdkContentFormats *x : { a, b }) {
    if (!x) continue;
    for (guint i = 0; i + 1 < x->mimes->len; i++) formats_add_mime (f, (const char *) g_ptr_array_index (x->mimes, i));
    for (guint i = 0; i < x->gtypes->len; i++) formats_add_gtype (f, g_array_index (x->gtypes, GType, i));
  }
  gdk_content_formats_unref (a);   /* GTK: transfer full on the first */
  return f;
}
char *gdk_content_formats_to_string (GdkContentFormats *f)
{
  GString *s = g_string_new (nullptr);
  for (guint i = 0; i < f->gtypes->len; i++)
    g_string_append_printf (s, "%s%s", s->len ? " " : "", g_type_name (g_array_index (f->gtypes, GType, i)));
  for (guint i = 0; i + 1 < f->mimes->len; i++)
    g_string_append_printf (s, "%s%s", s->len ? " " : "", (const char *) g_ptr_array_index (f->mimes, i));
  return g_string_free (s, FALSE);
}
gboolean gdk_content_formats_is_empty (GdkContentFormats *f) { return f->mimes->len <= 1 && f->gtypes->len == 0; }

GdkContentFormatsBuilder *gdk_content_formats_builder_new (void)
{
  auto *b = g_new0 (GdkContentFormatsBuilder, 1);
  b->ref = 1;
  b->f = formats_alloc ();
  return b;
}
void gdk_content_formats_builder_add_mime_type (GdkContentFormatsBuilder *b, const char *m) { formats_add_mime (b->f, m); }
void gdk_content_formats_builder_add_gtype (GdkContentFormatsBuilder *b, GType t) { formats_add_gtype (b->f, t); }
void gdk_content_formats_builder_add_formats (GdkContentFormatsBuilder *b, GdkContentFormats *f)
{
  for (guint i = 0; i + 1 < f->mimes->len; i++) formats_add_mime (b->f, (const char *) g_ptr_array_index (f->mimes, i));
  for (guint i = 0; i < f->gtypes->len; i++) formats_add_gtype (b->f, g_array_index (f->gtypes, GType, i));
}
GdkContentFormats *gdk_content_formats_builder_to_formats (GdkContentFormatsBuilder *b)
{
  GdkContentFormats *f = b->f;
  b->f = formats_alloc ();
  return f;
}
void gdk_content_formats_builder_unref (GdkContentFormatsBuilder *b)
{
  if (!b || --b->ref > 0) return;
  gdk_content_formats_unref (b->f);
  g_free (b);
}
GdkContentFormats *gdk_content_formats_builder_free_to_formats (GdkContentFormatsBuilder *b)
{
  GdkContentFormats *f = gdk_content_formats_builder_to_formats (b);
  gdk_content_formats_builder_unref (b);
  return f;
}

/* ======================================================================
 * GdkFileList: a list of GFiles
 * ====================================================================== */
struct _GdkFileList { GSList *files; };
static GdkFileList *file_list_copy (GdkFileList *l)
{
  auto *c = g_new0 (GdkFileList, 1);
  c->files = g_slist_copy_deep (l->files, (GCopyFunc) g_object_ref, nullptr);
  return c;
}
static void file_list_free (GdkFileList *l)
{
  g_slist_free_full (l->files, g_object_unref);
  g_free (l);
}
GType gdk_file_list_get_type (void)
{
  static GType t = g_boxed_type_register_static ("GdkFileList", (GBoxedCopyFunc) file_list_copy, (GBoxedFreeFunc) file_list_free);
  return t;
}
GdkFileList *gdk_file_list_new_from_list (GSList *files)
{
  auto *l = g_new0 (GdkFileList, 1);
  l->files = g_slist_copy_deep (files, (GCopyFunc) g_object_ref, nullptr);
  return l;
}
GdkFileList *gdk_file_list_new_from_array (GFile **files, gsize n)
{
  auto *l = g_new0 (GdkFileList, 1);
  for (gsize i = n; i > 0; i--) l->files = g_slist_prepend (l->files, g_object_ref (files[i - 1]));
  return l;
}
GSList *gdk_file_list_get_files (GdkFileList *l) { return g_slist_copy (l->files); }

} /* extern "C" */

/* ======================================================================
 * GdkContentProvider and the built-in providers (value, bytes, union)
 * ====================================================================== */
G_DEFINE_TYPE (GdkContentProvider, gdk_content_provider, G_TYPE_OBJECT)

static GdkContentFormats *provider_real_ref_formats (GdkContentProvider *) { return formats_alloc (); }
static GdkContentFormats *provider_real_ref_storable (GdkContentProvider *p) { return gdk_content_provider_ref_formats (p); }
static void provider_real_write_async (GdkContentProvider *p, const char *mime, GOutputStream *, int, GCancellable *c,
                                       GAsyncReadyCallback cb, gpointer data)
{
  GTask *t = g_task_new (p, c, cb, data);
  g_task_set_source_tag (t, (gpointer) gdk_content_provider_write_mime_type_async);
  g_task_return_new_error (t, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Cannot provide contents as \"%s\"", mime);
  g_object_unref (t);
}
static gboolean provider_real_write_finish (GdkContentProvider *, GAsyncResult *r, GError **e)
{
  return g_task_propagate_boolean (G_TASK (r), e);
}
static gboolean provider_real_get_value (GdkContentProvider *, GValue *v, GError **e)
{
  g_set_error (e, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Cannot provide contents as %s", g_type_name (G_VALUE_TYPE (v)));
  return FALSE;
}

enum { PROVIDER_PROP_0, PROVIDER_PROP_FORMATS, PROVIDER_PROP_STORABLE_FORMATS };
static void gdk_content_provider_init (GdkContentProvider *) {}
static void gdk_content_provider_class_init (GdkContentProviderClass *k)
{
  k->ref_formats = provider_real_ref_formats;
  k->ref_storable_formats = provider_real_ref_storable;
  k->write_mime_type_async = provider_real_write_async;
  k->write_mime_type_finish = provider_real_write_finish;
  k->get_value = provider_real_get_value;
  G_OBJECT_CLASS (k)->get_property = [] (GObject *o, guint id, GValue *v, GParamSpec *) {
    auto *p = GDK_CONTENT_PROVIDER (o);
    if (id == PROVIDER_PROP_FORMATS) g_value_take_boxed (v, gdk_content_provider_ref_formats (p));
    else if (id == PROVIDER_PROP_STORABLE_FORMATS) g_value_take_boxed (v, gdk_content_provider_ref_storable_formats (p));
  };
  g_object_class_install_property (G_OBJECT_CLASS (k), PROVIDER_PROP_FORMATS,
    g_param_spec_boxed ("formats", nullptr, nullptr, GDK_TYPE_CONTENT_FORMATS, G_PARAM_READABLE));
  g_object_class_install_property (G_OBJECT_CLASS (k), PROVIDER_PROP_STORABLE_FORMATS,
    g_param_spec_boxed ("storable-formats", nullptr, nullptr, GDK_TYPE_CONTENT_FORMATS, G_PARAM_READABLE));
  g_signal_new ("content-changed", G_TYPE_FROM_CLASS (k), G_SIGNAL_RUN_LAST,
                G_STRUCT_OFFSET (GdkContentProviderClass, content_changed), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

/* a value's serialized bytes, for the MIME types gtype_mimes lists */
static bool value_serialize (const GValue *v, const char *mime, QByteArray *out)
{
  GType t = G_VALUE_TYPE (v);
  if (t == G_TYPE_STRING && mime_is_text (mime)) {
    *out = QByteArray (g_value_get_string (v) ? g_value_get_string (v) : "");
    return true;
  }
  if (g_str_equal (mime, "text/uri-list")) {
    GSList *files = nullptr;
    if (G_VALUE_HOLDS (v, G_TYPE_FILE) && g_value_get_object (v)) files = g_slist_prepend (nullptr, g_value_get_object (v));
    else if (t == GDK_TYPE_FILE_LIST && g_value_get_boxed (v)) files = g_slist_copy (((GdkFileList *) g_value_get_boxed (v))->files);
    else return false;
    out->clear ();
    for (GSList *l = files; l; l = l->next) {
      gchar *u = g_file_get_uri (G_FILE (l->data));
      out->append (u).append ("\r\n");
      g_free (u);
    }
    g_slist_free (files);
    return true;
  }
  return false;
}

/* finish a write: the bytes into the program's stream, then the task */
static void write_bytes_to_stream (gpointer source, const QByteArray &b, GOutputStream *stream, GCancellable *c,
                                   GAsyncReadyCallback cb, gpointer data)
{
  GTask *t = g_task_new (source, c, cb, data);
  g_task_set_source_tag (t, (gpointer) gdk_content_provider_write_mime_type_async);
  GError *e = nullptr;
  gsize written = 0;
  if (g_output_stream_write_all (stream, b.constData (), b.size (), &written, c, &e)) g_task_return_boolean (t, TRUE);
  else g_task_return_error (t, e);
  g_object_unref (t);
}

/* GdkContentProvider for one GValue */
typedef struct { GdkContentProvider parent; GValue value; } GtkQtValueProvider;
typedef struct { GdkContentProviderClass parent_class; } GtkQtValueProviderClass;
extern "C" GType gtkqt_value_provider_get_type (void);   /* C, for the builder type table */
G_DEFINE_TYPE (GtkQtValueProvider, gtkqt_value_provider, GDK_TYPE_CONTENT_PROVIDER)
static void gtkqt_value_provider_init (GtkQtValueProvider *) {}
static void gtkqt_value_provider_class_init (GtkQtValueProviderClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    g_value_unset (&((GtkQtValueProvider *) o)->value);
    G_OBJECT_CLASS (gtkqt_value_provider_parent_class)->finalize (o);
  };
  auto *pk = GDK_CONTENT_PROVIDER_CLASS (k);
  pk->ref_formats = [] (GdkContentProvider *p) {
    GType t = G_VALUE_TYPE (&((GtkQtValueProvider *) p)->value);
    GdkContentFormats *f = gdk_content_formats_new_for_gtype (t);
    if (const char *const *m = gtype_mimes (t)) for (; *m; m++) formats_add_mime (f, *m);
    return f;
  };
  pk->get_value = [] (GdkContentProvider *p, GValue *v, GError **e) -> gboolean {
    const GValue *mine = &((GtkQtValueProvider *) p)->value;
    if (G_VALUE_HOLDS (v, G_VALUE_TYPE (mine)) || g_value_type_compatible (G_VALUE_TYPE (mine), G_VALUE_TYPE (v))) {
      g_value_copy (mine, v);
      return TRUE;
    }
    return provider_real_get_value (p, v, e);
  };
  pk->write_mime_type_async = [] (GdkContentProvider *p, const char *mime, GOutputStream *s, int prio, GCancellable *c,
                                  GAsyncReadyCallback cb, gpointer data) {
    QByteArray b;
    if (value_serialize (&((GtkQtValueProvider *) p)->value, mime, &b)) write_bytes_to_stream (p, b, s, c, cb, data);
    else provider_real_write_async (p, mime, s, prio, c, cb, data);
  };
}

/* GdkContentProvider for bytes under one MIME type */
typedef struct { GdkContentProvider parent; const char *mime; GBytes *bytes; } GtkQtBytesProvider;
typedef struct { GdkContentProviderClass parent_class; } GtkQtBytesProviderClass;
extern "C" GType gtkqt_bytes_provider_get_type (void);   /* C, for the builder type table */
G_DEFINE_TYPE (GtkQtBytesProvider, gtkqt_bytes_provider, GDK_TYPE_CONTENT_PROVIDER)
static void gtkqt_bytes_provider_init (GtkQtBytesProvider *) {}
static void gtkqt_bytes_provider_class_init (GtkQtBytesProviderClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    g_bytes_unref (((GtkQtBytesProvider *) o)->bytes);
    G_OBJECT_CLASS (gtkqt_bytes_provider_parent_class)->finalize (o);
  };
  auto *pk = (GdkContentProviderClass *) k;
  pk->ref_formats = [] (GdkContentProvider *p) {
    auto *bp = (GtkQtBytesProvider *) p;
    GdkContentFormats *f = formats_alloc ();
    formats_add_mime (f, bp->mime);
    if (mime_is_text (bp->mime)) formats_add_gtype (f, G_TYPE_STRING);
    return f;
  };
  pk->get_value = [] (GdkContentProvider *p, GValue *v, GError **e) -> gboolean {
    auto *bp = (GtkQtBytesProvider *) p;
    if (G_VALUE_HOLDS_STRING (v) && mime_is_text (bp->mime)) {
      gsize n = 0;
      auto *d = (const char *) g_bytes_get_data (bp->bytes, &n);
      g_value_take_string (v, g_strndup (d, n));
      return TRUE;
    }
    return provider_real_get_value (p, v, e);
  };
  pk->write_mime_type_async = [] (GdkContentProvider *p, const char *mime, GOutputStream *s, int prio, GCancellable *c,
                                  GAsyncReadyCallback cb, gpointer data) {
    auto *bp = (GtkQtBytesProvider *) p;
    if (g_intern_string (mime) != bp->mime) { provider_real_write_async (p, mime, s, prio, c, cb, data); return; }
    gsize n = 0;
    auto *d = (const char *) g_bytes_get_data (bp->bytes, &n);
    write_bytes_to_stream (p, QByteArray (d, (qsizetype) n), s, c, cb, data);
  };
}

/* GdkContentProvider joining several: the first that can, provides */
typedef struct { GdkContentProvider parent; GPtrArray *providers; } GtkQtUnionProvider;
typedef struct { GdkContentProviderClass parent_class; } GtkQtUnionProviderClass;
extern "C" GType gtkqt_union_provider_get_type (void);   /* C, for the builder type table */
G_DEFINE_TYPE (GtkQtUnionProvider, gtkqt_union_provider, GDK_TYPE_CONTENT_PROVIDER)
static void gtkqt_union_provider_init (GtkQtUnionProvider *u) { u->providers = g_ptr_array_new_with_free_func (g_object_unref); }
struct UnionWrite { GtkQtUnionProvider *u; guint next; char *mime; GOutputStream *stream; int prio; GCancellable *c; GTask *task; };
static void union_write_next (UnionWrite *w);
static void union_write_done (GObject *src, GAsyncResult *r, gpointer data)
{
  auto *w = (UnionWrite *) data;
  GError *e = nullptr;
  if (gdk_content_provider_write_mime_type_finish (GDK_CONTENT_PROVIDER (src), r, &e)) {
    g_task_return_boolean (w->task, TRUE);
  } else if (g_error_matches (e, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED)) {
    g_clear_error (&e);
    union_write_next (w);
    return;
  } else g_task_return_error (w->task, e);
  g_object_unref (w->task);
  g_free (w->mime);
  g_free (w);
}
static void union_write_next (UnionWrite *w)
{
  while (w->next < w->u->providers->len) {
    auto *p = (GdkContentProvider *) g_ptr_array_index (w->u->providers, w->next++);
    GdkContentFormats *f = gdk_content_provider_ref_formats (p);
    bool has = formats_has_mime (f, w->mime);
    gdk_content_formats_unref (f);
    if (has) {
      gdk_content_provider_write_mime_type_async (p, w->mime, w->stream, w->prio, w->c, union_write_done, w);
      return;
    }
  }
  g_task_return_new_error (w->task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Cannot provide contents as \"%s\"", w->mime);
  g_object_unref (w->task);
  g_free (w->mime);
  g_free (w);
}
static void gtkqt_union_provider_class_init (GtkQtUnionProviderClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    g_ptr_array_unref (((GtkQtUnionProvider *) o)->providers);
    G_OBJECT_CLASS (gtkqt_union_provider_parent_class)->finalize (o);
  };
  auto *pk = (GdkContentProviderClass *) k;
  pk->ref_formats = [] (GdkContentProvider *p) {
    auto *u = (GtkQtUnionProvider *) p;
    GdkContentFormats *f = formats_alloc ();
    for (guint i = 0; i < u->providers->len; i++)
      f = gdk_content_formats_union (f, gdk_content_provider_ref_formats ((GdkContentProvider *) g_ptr_array_index (u->providers, i))),
      (void) 0;
    return f;
  };
  pk->get_value = [] (GdkContentProvider *p, GValue *v, GError **e) -> gboolean {
    auto *u = (GtkQtUnionProvider *) p;
    for (guint i = 0; i < u->providers->len; i++) {
      GError *err = nullptr;
      if (gdk_content_provider_get_value ((GdkContentProvider *) g_ptr_array_index (u->providers, i), v, &err)) return TRUE;
      if (!g_error_matches (err, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED)) { g_propagate_error (e, err); return FALSE; }
      g_clear_error (&err);
    }
    return provider_real_get_value (p, v, e);
  };
  pk->write_mime_type_async = [] (GdkContentProvider *p, const char *mime, GOutputStream *s, int prio, GCancellable *c,
                                  GAsyncReadyCallback cb, gpointer data) {
    auto *w = g_new0 (UnionWrite, 1);
    w->u = (GtkQtUnionProvider *) p;
    w->mime = g_strdup (mime);
    w->stream = s;
    w->prio = prio;
    w->c = c;
    w->task = g_task_new (p, c, cb, data);
    g_task_set_source_tag (w->task, (gpointer) gdk_content_provider_write_mime_type_async);
    union_write_next (w);
  };
}

extern "C" {

GdkContentProvider *gdk_content_provider_new_for_value (const GValue *value)
{
  auto *p = (GtkQtValueProvider *) g_object_new (gtkqt_value_provider_get_type (), nullptr);
  g_value_init (&p->value, G_VALUE_TYPE (value));
  g_value_copy (value, &p->value);
  return GDK_CONTENT_PROVIDER (p);
}
GdkContentProvider *gdk_content_provider_new_typed (GType type, ...)
{
  auto *p = (GtkQtValueProvider *) g_object_new (gtkqt_value_provider_get_type (), nullptr);
  va_list args;
  va_start (args, type);
  gchar *err = nullptr;
  G_VALUE_COLLECT_INIT (&p->value, type, args, 0, &err);
  va_end (args);
  if (err) { g_warning ("%s: %s", G_STRFUNC, err); g_free (err); }
  return GDK_CONTENT_PROVIDER (p);
}
GdkContentProvider *gdk_content_provider_new_for_bytes (const char *mime_type, GBytes *bytes)
{
  auto *p = (GtkQtBytesProvider *) g_object_new (gtkqt_bytes_provider_get_type (), nullptr);
  p->mime = g_intern_string (mime_type);
  p->bytes = g_bytes_ref (bytes);
  return GDK_CONTENT_PROVIDER (p);
}
GdkContentProvider *gdk_content_provider_new_union (GdkContentProvider **providers, gsize n)
{
  auto *u = (GtkQtUnionProvider *) g_object_new (gtkqt_union_provider_get_type (), nullptr);
  for (gsize i = 0; i < n; i++) g_ptr_array_add (u->providers, providers[i]);   /* transfer full */
  g_free (providers);
  return GDK_CONTENT_PROVIDER (u);
}
GdkContentFormats *gdk_content_provider_ref_formats (GdkContentProvider *p) { return GDK_CONTENT_PROVIDER_GET_CLASS (p)->ref_formats (p); }
GdkContentFormats *gdk_content_provider_ref_storable_formats (GdkContentProvider *p)
{
  return GDK_CONTENT_PROVIDER_GET_CLASS (p)->ref_storable_formats (p);
}
void gdk_content_provider_content_changed (GdkContentProvider *p)
{
  g_signal_emit_by_name (p, "content-changed");
  g_object_notify (G_OBJECT (p), "formats");
}
gboolean gdk_content_provider_get_value (GdkContentProvider *p, GValue *v, GError **e)
{
  return GDK_CONTENT_PROVIDER_GET_CLASS (p)->get_value (p, v, e);
}
void gdk_content_provider_write_mime_type_async (GdkContentProvider *p, const char *mime, GOutputStream *s, int prio,
                                                 GCancellable *c, GAsyncReadyCallback cb, gpointer data)
{
  GDK_CONTENT_PROVIDER_GET_CLASS (p)->write_mime_type_async (p, g_intern_string (mime), s, prio, c, cb, data);
}
gboolean gdk_content_provider_write_mime_type_finish (GdkContentProvider *p, GAsyncResult *r, GError **e)
{
  return GDK_CONTENT_PROVIDER_GET_CLASS (p)->write_mime_type_finish (p, r, e);
}

} /* extern "C" */

/* a provider's bytes for one MIME type, now: what a paste into another
 * program (or ours) asks for. A program's own provider writes
 * asynchronously, so its write is run to completion here. */
static QByteArray provider_bytes (GdkContentProvider *p, const char *mime)
{
  GOutputStream *out = g_memory_output_stream_new_resizable ();
  struct W { bool done = false; bool ok = false; } w;
  gdk_content_provider_write_mime_type_async (p, mime, out, G_PRIORITY_DEFAULT, nullptr, [] (GObject *src, GAsyncResult *r, gpointer d) {
    auto *ww = (W *) d;
    ww->ok = gdk_content_provider_write_mime_type_finish (GDK_CONTENT_PROVIDER (src), r, nullptr);
    ww->done = true;
  }, &w);
  while (!w.done) g_main_context_iteration (nullptr, TRUE);
  g_output_stream_close (out, nullptr, nullptr);
  QByteArray b;
  if (w.ok)
    b = QByteArray ((const char *) g_memory_output_stream_get_data (G_MEMORY_OUTPUT_STREAM (out)),
                    (qsizetype) g_memory_output_stream_get_data_size (G_MEMORY_OUTPUT_STREAM (out)));
  g_object_unref (out);
  return b;
}

/* a provider's text, from its value if it has one, else its bytes */
static bool provider_text (GdkContentProvider *p, QString *text)
{
  GValue v = G_VALUE_INIT;
  g_value_init (&v, G_TYPE_STRING);
  bool ok = gdk_content_provider_get_value (p, &v, nullptr);
  if (ok) *text = QString::fromUtf8 (g_value_get_string (&v));
  g_value_unset (&v);
  if (ok) return true;
  GdkContentFormats *f = gdk_content_provider_ref_formats (p);
  const char *mime = nullptr;
  for (const char *m : { "text/plain;charset=utf-8", "text/plain" }) if (formats_has_mime (f, m)) { mime = m; break; }
  gdk_content_formats_unref (f);
  if (!mime) return false;
  *text = QString::fromUtf8 (provider_bytes (p, mime));
  return true;
}

/* the provider as Qt sees it: each format produced when it is asked for */
class GtkQtProviderMime : public QMimeData {
public:
  GdkContentProvider *provider;
  explicit GtkQtProviderMime (GdkContentProvider *p) : provider ((GdkContentProvider *) g_object_ref (p)) {}
  ~GtkQtProviderMime () override { g_object_unref (provider); }
  QStringList formats () const override
  {
    QStringList l;
    GdkContentFormats *f = gdk_content_provider_ref_formats (provider);
    gsize n = 0;
    const char *const *m = gdk_content_formats_get_mime_types (f, &n);
    bool text = formats_has_gtype (f, G_TYPE_STRING);
    for (gsize i = 0; i < n; i++) {
      if (mime_is_text (m[i])) text = true;
      else l << QString::fromUtf8 (m[i]);
    }
    if (text) l.prepend (QStringLiteral ("text/plain"));
    gdk_content_formats_unref (f);
    return l;
  }
  bool hasFormat (const QString &mime) const override { return formats ().contains (mime); }
protected:
  QVariant retrieveData (const QString &mime, QMetaType type) const override
  {
    if (mime == QLatin1String ("text/plain")) {
      QString t;
      if (!provider_text (provider, &t)) return QVariant ();
      if (type.id () == QMetaType::QByteArray) return t.toUtf8 ();
      return t;
    }
    QByteArray b = provider_bytes (provider, mime.toUtf8 ().constData ());
    if (mime == QLatin1String ("text/uri-list") && type.id () == QMetaType::QVariantList) {
      QVariantList urls;
      for (const QByteArray &line : b.split ('\n'))
        if (QByteArray u = line.trimmed (); !u.isEmpty () && !u.startsWith ('#')) urls << QUrl::fromEncoded (u);
      return urls;
    }
    return b;
  }
};

QMimeData *gtkqt_provider_mime_new (GdkContentProvider *p) { return new GtkQtProviderMime (p); }

/* ======================================================================
 * GdkClipboard
 * ====================================================================== */
struct _GdkClipboard {
  GObject parent;
  GdkDisplay *display;
  QClipboard::Mode mode;
  GdkContentProvider *content;       /* ours, while we own the clipboard */
  GtkQtProviderMime *mime;           /* what we gave QClipboard */
  gulong changed_id;
  QMetaObject::Connection conn;
};
typedef struct { GObjectClass parent_class; } GdkClipboardClass;
G_DEFINE_TYPE (GdkClipboard, gdk_clipboard, G_TYPE_OBJECT)

enum { CLIP_PROP_0, CLIP_PROP_DISPLAY, CLIP_PROP_FORMATS, CLIP_PROP_LOCAL, CLIP_PROP_CONTENT };

static QClipboard::Mode clip_qmode (GdkClipboard *c)
{
  if (c->mode == QClipboard::Selection && !QGuiApplication::clipboard ()->supportsSelection ()) return QClipboard::Clipboard;
  return c->mode;
}

static void clip_drop_content (GdkClipboard *c)
{
  if (!c->content) return;
  if (c->changed_id) g_signal_handler_disconnect (c->content, c->changed_id);
  c->changed_id = 0;
  if (GdkContentProviderClass *k = GDK_CONTENT_PROVIDER_GET_CLASS (c->content); k->detach_clipboard)
    k->detach_clipboard (c->content, c);
  g_clear_object (&c->content);
  c->mime = nullptr;
}

static void clip_changed (GdkClipboard *c)
{
  g_object_notify (G_OBJECT (c), "formats");
  g_signal_emit_by_name (c, "changed");
}

static void gdk_clipboard_init (GdkClipboard *c) { c->mode = QClipboard::Clipboard; }
static void gdk_clipboard_class_init (GdkClipboardClass *k)
{
  GObjectClass *ok = G_OBJECT_CLASS (k);
  ok->dispose = [] (GObject *o) {
    auto *c = GDK_CLIPBOARD (o);
    QObject::disconnect (c->conn);
    clip_drop_content (c);
    G_OBJECT_CLASS (gdk_clipboard_parent_class)->dispose (o);
  };
  ok->get_property = [] (GObject *o, guint id, GValue *v, GParamSpec *) {
    auto *c = GDK_CLIPBOARD (o);
    switch (id) {
    case CLIP_PROP_DISPLAY: g_value_set_object (v, c->display); break;
    case CLIP_PROP_FORMATS: g_value_set_boxed (v, gdk_clipboard_get_formats (c)); break;
    case CLIP_PROP_LOCAL: g_value_set_boolean (v, gdk_clipboard_is_local (c)); break;
    case CLIP_PROP_CONTENT: g_value_set_object (v, c->content); break;
    }
  };
  g_object_class_install_property (ok, CLIP_PROP_DISPLAY, g_param_spec_object ("display", nullptr, nullptr, G_TYPE_OBJECT, G_PARAM_READABLE));
  g_object_class_install_property (ok, CLIP_PROP_FORMATS,
    g_param_spec_boxed ("formats", nullptr, nullptr, GDK_TYPE_CONTENT_FORMATS, G_PARAM_READABLE));
  g_object_class_install_property (ok, CLIP_PROP_LOCAL, g_param_spec_boolean ("local", nullptr, nullptr, TRUE, G_PARAM_READABLE));
  g_object_class_install_property (ok, CLIP_PROP_CONTENT,
    g_param_spec_object ("content", nullptr, nullptr, GDK_TYPE_CONTENT_PROVIDER, G_PARAM_READABLE));
  g_signal_new ("changed", G_TYPE_FROM_CLASS (k), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

static GdkClipboard *clip_new (GdkDisplay *d, QClipboard::Mode mode)
{
  gtkqt_ensure_app ();
  auto *c = (GdkClipboard *) g_object_new (GDK_TYPE_CLIPBOARD, nullptr);
  c->display = d;
  c->mode = mode;
  /* someone else took the clipboard: our content is gone */
  c->conn = QObject::connect (QGuiApplication::clipboard (), &QClipboard::changed, qApp, [c] (QClipboard::Mode m) {
    if (m != clip_qmode (c)) return;
    if (c->mime && QGuiApplication::clipboard ()->mimeData (m) == c->mime) return;
    if (c->content) {
      clip_drop_content (c);
      g_object_notify (G_OBJECT (c), "content");
      g_object_notify (G_OBJECT (c), "local");
    }
    clip_changed (c);
  });
  return c;
}

/* what is on the clipboard, as formats */
GdkContentFormats *gtkqt_mime_formats (const QMimeData *m)
{
  GdkContentFormats *f = formats_alloc ();
  if (!m) return f;
  if (m->hasText ()) { formats_add_gtype (f, G_TYPE_STRING); for (const char *const *s = string_mimes; *s; s++) formats_add_mime (f, *s); }
  if (m->hasUrls ()) { formats_add_gtype (f, GDK_TYPE_FILE_LIST); formats_add_gtype (f, G_TYPE_FILE); }
  for (const QString &fmt : m->formats ())
    if (fmt != QLatin1String ("text/plain")) formats_add_mime (f, fmt.toUtf8 ().constData ());
  return f;
}

extern "C" {

GdkClipboard *gdk_display_get_clipboard (GdkDisplay *display)
{
  if (!display) display = gdk_display_get_default ();
  auto *c = (GdkClipboard *) g_object_get_data (G_OBJECT (display), "gtkqt-clipboard");
  if (!c) {
    c = clip_new (display, QClipboard::Clipboard);
    g_object_set_data_full (G_OBJECT (display), "gtkqt-clipboard", c, g_object_unref);
  }
  return c;
}
GdkClipboard *gdk_display_get_primary_clipboard (GdkDisplay *display)
{
  if (!display) display = gdk_display_get_default ();
  auto *c = (GdkClipboard *) g_object_get_data (G_OBJECT (display), "gtkqt-primary-clipboard");
  if (!c) {
    c = clip_new (display, QClipboard::Selection);
    g_object_set_data_full (G_OBJECT (display), "gtkqt-primary-clipboard", c, g_object_unref);
  }
  return c;
}
GdkClipboard *gtkqt_widget_get_clipboard4 (GtkWidget *w) { return gdk_display_get_clipboard (gtk_widget_get_display (w)); }
GdkClipboard *gtkqt_widget_get_primary_clipboard4 (GtkWidget *w) { return gdk_display_get_primary_clipboard (gtk_widget_get_display (w)); }

GdkDisplay *gdk_clipboard_get_display (GdkClipboard *c) { return c->display; }
GdkContentFormats *gdk_clipboard_get_formats (GdkClipboard *c)
{
  GdkContentFormats *f = c->content ? gdk_content_provider_ref_formats (c->content)
                                    : gtkqt_mime_formats (QGuiApplication::clipboard ()->mimeData (clip_qmode (c)));
  /* owned by the clipboard: kept until the next call */
  g_object_set_data_full (G_OBJECT (c), "gtkqt-formats", f, (GDestroyNotify) gdk_content_formats_unref);
  return f;
}
gboolean gdk_clipboard_is_local (GdkClipboard *c) { return c->content != nullptr; }
GdkContentProvider *gdk_clipboard_get_content (GdkClipboard *c) { return c->content; }

gboolean gdk_clipboard_set_content (GdkClipboard *c, GdkContentProvider *provider)
{
  g_return_val_if_fail (GDK_IS_CLIPBOARD (c), FALSE);
  if (provider && provider == c->content) return TRUE;
  clip_drop_content (c);
  if (provider) {
    c->content = (GdkContentProvider *) g_object_ref (provider);
    if (GdkContentProviderClass *k = GDK_CONTENT_PROVIDER_GET_CLASS (provider); k->attach_clipboard) k->attach_clipboard (provider, c);
    c->changed_id = g_signal_connect_swapped (provider, "content-changed", G_CALLBACK (+[] (GdkClipboard *cl) {
      /* new formats: hand Qt a fresh view of the same provider */
      cl->mime = new GtkQtProviderMime (cl->content);
      QGuiApplication::clipboard ()->setMimeData (cl->mime, clip_qmode (cl));
      clip_changed (cl);
    }), c);
    c->mime = new GtkQtProviderMime (provider);
    QGuiApplication::clipboard ()->setMimeData (c->mime, clip_qmode (c));   /* Qt owns it */
  } else {
    QGuiApplication::clipboard ()->clear (clip_qmode (c));
  }
  g_object_notify (G_OBJECT (c), "content");
  g_object_notify (G_OBJECT (c), "local");
  clip_changed (c);
  return TRUE;
}
void gdk_clipboard_set_value (GdkClipboard *c, const GValue *value)
{
  GdkContentProvider *p = gdk_content_provider_new_for_value (value);
  gdk_clipboard_set_content (c, p);
  g_object_unref (p);
}
void gdk_clipboard_set (GdkClipboard *c, GType type, ...)
{
  GValue v = G_VALUE_INIT;
  va_list args;
  va_start (args, type);
  gchar *err = nullptr;
  G_VALUE_COLLECT_INIT (&v, type, args, 0, &err);
  va_end (args);
  if (err) { g_warning ("%s: %s", G_STRFUNC, err); g_free (err); g_value_unset (&v); return; }
  gdk_clipboard_set_value (c, &v);
  g_value_unset (&v);
}
void gdk_clipboard_set_text (GdkClipboard *c, const char *text) { gdk_clipboard_set (c, G_TYPE_STRING, text); }

void gdk_clipboard_store_async (GdkClipboard *c, int, GCancellable *cancel, GAsyncReadyCallback cb, gpointer data)
{
  /* Qt keeps what we set (its clipboard manager handles exit) */
  GTask *t = g_task_new (c, cancel, cb, data);
  g_task_set_source_tag (t, (gpointer) gdk_clipboard_store_async);
  g_task_return_boolean (t, TRUE);
  g_object_unref (t);
}
gboolean gdk_clipboard_store_finish (GdkClipboard *, GAsyncResult *r, GError **e) { return g_task_propagate_boolean (G_TASK (r), e); }

void gdk_clipboard_read_text_async (GdkClipboard *c, GCancellable *cancel, GAsyncReadyCallback cb, gpointer data)
{
  GTask *t = g_task_new (c, cancel, cb, data);
  g_task_set_source_tag (t, (gpointer) gdk_clipboard_read_text_async);
  QString text;
  bool ok;
  if (c->content) ok = provider_text (c->content, &text);
  else {
    const QMimeData *m = QGuiApplication::clipboard ()->mimeData (clip_qmode (c));
    ok = m && m->hasText ();
    if (ok) text = m->text ();
  }
  if (ok) g_task_return_pointer (t, g_strdup (text.toUtf8 ().constData ()), g_free);
  else g_task_return_new_error (t, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Cannot read clipboard contents as text");
  g_object_unref (t);
}
char *gdk_clipboard_read_text_finish (GdkClipboard *, GAsyncResult *r, GError **e) { return (char *) g_task_propagate_pointer (G_TASK (r), e); }

void gdk_clipboard_read_value_async (GdkClipboard *c, GType type, int, GCancellable *cancel, GAsyncReadyCallback cb, gpointer data)
{
  GTask *t = g_task_new (c, cancel, cb, data);
  g_task_set_source_tag (t, (gpointer) gdk_clipboard_read_value_async);
  auto *v = g_new0 (GValue, 1);
  g_value_init (v, type);
  g_task_set_task_data (t, v, [] (gpointer p) { g_value_unset ((GValue *) p); g_free (p); });
  bool ok = false;
  if (c->content) ok = gdk_content_provider_get_value (c->content, v, nullptr);
  if (!ok) {
    const QMimeData *m = c->content ? c->mime : QGuiApplication::clipboard ()->mimeData (clip_qmode (c));
    if (m && type == G_TYPE_STRING && m->hasText ()) { g_value_set_string (v, m->text ().toUtf8 ().constData ()); ok = true; }
    else if (m && m->hasUrls () && (type == G_TYPE_FILE || type == GDK_TYPE_FILE_LIST)) {
      GSList *files = nullptr;
      for (const QUrl &u : m->urls ()) files = g_slist_append (files, g_file_new_for_uri (u.toString (QUrl::FullyEncoded).toUtf8 ().constData ()));
      if (type == G_TYPE_FILE) { if (files) g_value_set_object (v, files->data); }
      else g_value_take_boxed (v, gdk_file_list_new_from_list (files));
      ok = files != nullptr;
      g_slist_free_full (files, g_object_unref);
    }
  }
  if (ok) g_task_return_pointer (t, v, nullptr);
  else g_task_return_new_error (t, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Cannot read clipboard contents as %s", g_type_name (type));
  g_object_unref (t);
}
const GValue *gdk_clipboard_read_value_finish (GdkClipboard *, GAsyncResult *r, GError **e)
{
  return (const GValue *) g_task_propagate_pointer (G_TASK (r), e);
}

void gdk_clipboard_read_async (GdkClipboard *c, const char **mime_types, int, GCancellable *cancel, GAsyncReadyCallback cb, gpointer data)
{
  GTask *t = g_task_new (c, cancel, cb, data);
  g_task_set_source_tag (t, (gpointer) gdk_clipboard_read_async);
  const QMimeData *m = c->content ? c->mime : QGuiApplication::clipboard ()->mimeData (clip_qmode (c));
  const char *found = nullptr;
  QByteArray bytes;
  for (int i = 0; m && mime_types && mime_types[i] && !found; i++) {
    const char *want = mime_types[i];
    if (mime_is_text (want) && m->hasText ()) { bytes = m->text ().toUtf8 (); found = want; }
    else if (g_str_equal (want, "text/uri-list") && m->hasUrls ()) {
      for (const QUrl &u : m->urls ()) bytes.append (u.toEncoded ()).append ("\r\n");
      found = want;
    } else if (m->hasFormat (QString::fromUtf8 (want))) { bytes = m->data (QString::fromUtf8 (want)); found = want; }
  }
  if (found) {
    g_task_set_task_data (t, (gpointer) g_intern_string (found), nullptr);
    GBytes *b = g_bytes_new (bytes.constData (), bytes.size ());
    g_task_return_pointer (t, g_memory_input_stream_new_from_bytes (b), g_object_unref);
    g_bytes_unref (b);
  } else g_task_return_new_error (t, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "No compatible formats to transfer clipboard contents.");
  g_object_unref (t);
}
GInputStream *gdk_clipboard_read_finish (GdkClipboard *, GAsyncResult *r, const char **out_mime, GError **e)
{
  if (out_mime) *out_mime = (const char *) g_task_get_task_data (G_TASK (r));
  return (GInputStream *) g_task_propagate_pointer (G_TASK (r), e);
}

} /* extern "C" */
