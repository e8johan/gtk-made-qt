/* GTK 4 API: the clipboard (GdkClipboard, GdkContentProvider), drag and drop */
#include <gtk/gtk.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf (stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); return 1; } } while (0)

static GMainLoop *loop;
static char *got_text;
static int changed;

static void text_ready (GObject *src, GAsyncResult *res, gpointer data)
{
  GError *e = NULL;
  g_free (got_text);
  got_text = gdk_clipboard_read_text_finish (GDK_CLIPBOARD (src), res, &e);
  if (e) { g_print ("read_text: %s\n", e->message); g_error_free (e); }
  g_main_loop_quit (loop);
}

static GValue got_value = G_VALUE_INIT;
static void value_ready (GObject *src, GAsyncResult *res, gpointer data)
{
  const GValue *v = gdk_clipboard_read_value_finish (GDK_CLIPBOARD (src), res, NULL);
  if (G_IS_VALUE (&got_value)) g_value_unset (&got_value);
  if (v) { g_value_init (&got_value, G_VALUE_TYPE (v)); g_value_copy (v, &got_value); }
  g_main_loop_quit (loop);
}

static char *got_mime_bytes;
static const char *got_mime;
static void stream_ready (GObject *src, GAsyncResult *res, gpointer data)
{
  GInputStream *in = gdk_clipboard_read_finish (GDK_CLIPBOARD (src), res, &got_mime, NULL);
  g_free (got_mime_bytes);
  got_mime_bytes = NULL;
  if (in) {
    char buf[256] = { 0 };
    gsize n = 0;
    g_input_stream_read_all (in, buf, sizeof buf - 1, &n, NULL, NULL);
    got_mime_bytes = g_strndup (buf, n);
    g_object_unref (in);
  }
  g_main_loop_quit (loop);
}

static char *read_text (GdkClipboard *c)
{
  gdk_clipboard_read_text_async (c, NULL, text_ready, NULL);
  g_main_loop_run (loop);
  return got_text;
}

static void on_changed (GdkClipboard *c, gpointer d) { changed++; }

/* a program's own provider: text written on request, counted */
typedef struct { GdkContentProvider parent; int writes; } MyProvider;
typedef struct { GdkContentProviderClass parent_class; } MyProviderClass;
G_DEFINE_TYPE (MyProvider, my_provider, GDK_TYPE_CONTENT_PROVIDER)
static void my_provider_init (MyProvider *p) {}
static GdkContentFormats *my_ref_formats (GdkContentProvider *p)
{
  const char *m[] = { "text/plain;charset=utf-8", "application/x-mine" };
  return gdk_content_formats_new (m, 2);
}
static void my_write_async (GdkContentProvider *p, const char *mime, GOutputStream *stream, int prio,
                            GCancellable *c, GAsyncReadyCallback cb, gpointer data)
{
  GTask *t = g_task_new (p, c, cb, data);
  ((MyProvider *) p)->writes++;
  const char *s = strcmp (mime, "application/x-mine") == 0 ? "mine!" : "lazy text";
  g_output_stream_write_all (stream, s, strlen (s), NULL, NULL, NULL);
  g_task_return_boolean (t, TRUE);
  g_object_unref (t);
}
static gboolean my_write_finish (GdkContentProvider *p, GAsyncResult *r, GError **e) { return g_task_propagate_boolean (G_TASK (r), e); }
static void my_provider_class_init (MyProviderClass *k)
{
  GdkContentProviderClass *pk = (GdkContentProviderClass *) k;
  pk->ref_formats = my_ref_formats;
  pk->write_mime_type_async = my_write_async;
  pk->write_mime_type_finish = my_write_finish;
}

/* ---- drag and drop ---- */
static GString *dnd_log;
static GtkWidget *dnd_target_label;
static GdkContentProvider *on_prepare (GtkDragSource *s, double x, double y, gpointer d)
{
  g_string_append (dnd_log, "prepare ");
  return gdk_content_provider_new_typed (G_TYPE_STRING, "dragged text");
}
static void on_drag_begin (GtkDragSource *s, GdkDrag *drag, gpointer d)
{
  g_string_append_printf (dnd_log, "begin(%s) ", gdk_drag_get_content (drag) ? "content" : "none");
}
static void on_drag_end (GtkDragSource *s, GdkDrag *drag, gboolean del, gpointer d)
{
  g_string_append_printf (dnd_log, "end(%s,%d) ", gdk_drag_get_selected_action (drag) == GDK_ACTION_COPY ? "copy" : "other", del);
  g_main_loop_quit (loop);
}
static GdkDragAction on_enter (GtkDropTarget *t, double x, double y, gpointer d)
{
  GdkDrop *drop = gtk_drop_target_get_current_drop (t);
  g_string_append_printf (dnd_log, "enter(%s) ", drop && gdk_drop_get_drag (drop) ? "local" : "foreign");
  return GDK_ACTION_COPY;
}
static gboolean on_drop (GtkDropTarget *t, const GValue *v, double x, double y, gpointer d)
{
  g_string_append_printf (dnd_log, "drop(%s) ", G_VALUE_HOLDS_STRING (v) ? g_value_get_string (v) : "?");
  gtk_label_set_text (GTK_LABEL (dnd_target_label), g_value_get_string (v));
  return TRUE;
}
/* ---- list views ---- */
static int n_setup, n_bind, n_unbind, n_teardown;
static guint activated = 1000000;
static void lv_setup (GtkSignalListItemFactory *f, GObject *item, gpointer d)
{
  n_setup++;
  gtk_list_item_set_child (GTK_LIST_ITEM (item), gtk_label_new (""));
}
static void lv_bind (GtkSignalListItemFactory *f, GObject *item, gpointer d)
{
  n_bind++;
  GtkStringObject *so = gtk_list_item_get_item (GTK_LIST_ITEM (item));
  gtk_label_set_text (GTK_LABEL (gtk_list_item_get_child (GTK_LIST_ITEM (item))), gtk_string_object_get_string (so));
}
static void lv_unbind (GtkSignalListItemFactory *f, GObject *item, gpointer d) { n_unbind++; }
static void lv_teardown (GtkSignalListItemFactory *f, GObject *item, gpointer d) { n_teardown++; }
static void lv_activate (GtkListView *v, guint pos, gpointer d) { activated = pos; }

/* column view cells: column 0 the string, column 1 its length */
static int cv_setups[2], cv_teardowns[2];
static void cv_setup (GtkSignalListItemFactory *f, GObject *item, gpointer col)
{
  cv_setups[GPOINTER_TO_INT (col)]++;
  gtk_list_item_set_child (GTK_LIST_ITEM (item), gtk_label_new (""));
}
static void cv_bind (GtkSignalListItemFactory *f, GObject *item, gpointer col)
{
  const char *str = gtk_string_object_get_string (gtk_list_item_get_item (GTK_LIST_ITEM (item)));
  char buf[16];
  snprintf (buf, sizeof buf, "%d", (int) strlen (str));
  gtk_label_set_text (GTK_LABEL (gtk_list_item_get_child (GTK_LIST_ITEM (item))), GPOINTER_TO_INT (col) ? buf : str);
}
static void cv_teardown (GtkSignalListItemFactory *f, GObject *item, gpointer col) { cv_teardowns[GPOINTER_TO_INT (col)]++; }
static GtkListItemFactory *cv_factory (int col)
{
  GtkListItemFactory *f = gtk_signal_list_item_factory_new ();
  g_signal_connect (f, "setup", G_CALLBACK (cv_setup), GINT_TO_POINTER (col));
  g_signal_connect (f, "bind", G_CALLBACK (cv_bind), GINT_TO_POINTER (col));
  g_signal_connect (f, "teardown", G_CALLBACK (cv_teardown), GINT_TO_POINTER (col));
  return f;
}

static int n_created;
static GtkWidget *make_label (gpointer item, gpointer d)
{
  n_created++;
  return gtk_label_new (gtk_string_object_get_string (item));
}

static gboolean dnd_timeout (gpointer d) { g_string_append (dnd_log, "timeout "); g_main_loop_quit (loop); return G_SOURCE_REMOVE; }

/* GTK 4 sorters, filters, expressions and tree list models */
static char lm_buf[512];
static const char *lm_join (GListModel *m)
{
  lm_buf[0] = 0;
  for (guint i = 0; i < g_list_model_get_n_items (m); i++) {
    GObject *o = g_list_model_get_item (m, i), *it = o;
    if (GTK_IS_TREE_LIST_ROW (o)) it = gtk_tree_list_row_get_item (GTK_TREE_LIST_ROW (o));
    if (i) g_strlcat (lm_buf, " ", sizeof lm_buf);
    g_strlcat (lm_buf, gtk_string_object_get_string (GTK_STRING_OBJECT (it)), sizeof lm_buf);
    if (it != o) g_object_unref (it);
    g_object_unref (o);
  }
  return lm_buf;
}
static int lm_len_cmp (gconstpointer a, gconstpointer b, gpointer d)
{
  return (int) strlen (gtk_string_object_get_string ((GtkStringObject *) a)) - (int) strlen (gtk_string_object_get_string ((GtkStringObject *) b));
}
static gboolean lm_short (gpointer item, gpointer d) { return strlen (gtk_string_object_get_string (item)) <= GPOINTER_TO_UINT (d); }
static char *lm_upper (GObject *this_, const char *s) { return g_ascii_strup (s, -1); }
static GListModel *lm_kids (gpointer item, gpointer d)
{
  const char *s = gtk_string_object_get_string (item);
  if (strlen (s) > 3) return NULL;
  char a[16], b[16];
  snprintf (a, sizeof a, "%s.1", s);
  snprintf (b, sizeof b, "%s.2", s);
  return G_LIST_MODEL (gtk_string_list_new ((const char *[]) { a, b, NULL }));
}
static int lm_changes;
static void lm_changed (GListModel *m, guint p, guint r, guint a, gpointer d) { lm_changes++; }

static int test_list_models (void)
{
  GtkExpression *e = gtk_property_expression_new (GTK_TYPE_STRING_OBJECT, NULL, "string");
  GtkStringObject *so = gtk_string_object_new ("hello");
  GValue v = G_VALUE_INIT;
  CHECK (gtk_expression_evaluate (e, so, &v) && strcmp (g_value_get_string (&v), "hello") == 0);
  g_value_unset (&v);
  GtkExpression *params[] = { gtk_expression_ref (e) };
  GtkExpression *cl = gtk_cclosure_expression_new (G_TYPE_STRING, NULL, 1, params, G_CALLBACK (lm_upper), NULL, NULL);
  CHECK (gtk_expression_evaluate (cl, so, &v) && strcmp (g_value_get_string (&v), "HELLO") == 0);
  g_value_unset (&v);
  gtk_expression_unref (cl);
  GtkExpression *c = gtk_constant_expression_new (G_TYPE_INT, 42);
  CHECK (gtk_expression_is_static (c) && !gtk_expression_is_static (e));
  gtk_expression_unref (c);
  /* a bound label follows the object's property */
  GtkWidget *label = g_object_ref_sink (gtk_label_new (""));
  gtk_expression_bind (gtk_property_expression_new (GTK_TYPE_STRING_OBJECT, NULL, "string"), label, "label", so);
  CHECK (strcmp (gtk_label_get_label (GTK_LABEL (label)), "hello") == 0);
  g_object_unref (label);
  g_object_unref (so);

  const char *words[] = { "pear", "Apple", "fig", "banana", "kiwi", "apple", "Cherry", "date", NULL };
  GtkStringList *sl = gtk_string_list_new (words);
  GtkStringSorter *ss = gtk_string_sorter_new (gtk_expression_ref (e));
  GtkSortListModel *sm = gtk_sort_list_model_new (G_LIST_MODEL (g_object_ref (sl)), GTK_SORTER (g_object_ref (ss)));
  g_signal_connect (sm, "items-changed", G_CALLBACK (lm_changed), NULL);
  CHECK (strcmp (lm_join (G_LIST_MODEL (sm)), "Apple apple banana Cherry date fig kiwi pear") == 0);
  gtk_string_sorter_set_ignore_case (ss, FALSE);
  CHECK (strcmp (lm_join (G_LIST_MODEL (sm)), "Apple Cherry apple banana date fig kiwi pear") == 0);
  lm_changes = 0;
  gtk_string_list_append (sl, "avocado");
  CHECK (lm_changes == 1 && strcmp (lm_join (G_LIST_MODEL (sm)), "Apple Cherry apple avocado banana date fig kiwi pear") == 0);
  gtk_string_list_remove (sl, 0);
  GtkMultiSorter *ms = gtk_multi_sorter_new ();
  gtk_multi_sorter_append (ms, GTK_SORTER (gtk_custom_sorter_new (lm_len_cmp, NULL, NULL)));
  gtk_multi_sorter_append (ms, GTK_SORTER (gtk_string_sorter_new (gtk_expression_ref (e))));
  gtk_sort_list_model_set_sorter (sm, GTK_SORTER (ms));
  g_object_unref (ms);
  CHECK (strcmp (lm_join (G_LIST_MODEL (sm)), "fig date kiwi Apple apple banana Cherry avocado") == 0);

  GtkStringFilter *sf = gtk_string_filter_new (gtk_expression_ref (e));
  GtkFilterListModel *fm = gtk_filter_list_model_new (G_LIST_MODEL (g_object_ref (sl)), GTK_FILTER (g_object_ref (sf)));
  CHECK (g_list_model_get_n_items (G_LIST_MODEL (fm)) == 8);
  gtk_string_filter_set_search (sf, "an");
  CHECK (strcmp (lm_join (G_LIST_MODEL (fm)), "banana") == 0);
  gtk_string_filter_set_match_mode (sf, GTK_STRING_FILTER_MATCH_MODE_PREFIX);
  gtk_string_filter_set_search (sf, "A");
  CHECK (strcmp (lm_join (G_LIST_MODEL (fm)), "Apple apple avocado") == 0);
  GtkAnyFilter *any = gtk_any_filter_new ();
  gtk_multi_filter_append (GTK_MULTI_FILTER (any), GTK_FILTER (gtk_custom_filter_new (lm_short, GUINT_TO_POINTER (3), NULL)));
  gtk_multi_filter_append (GTK_MULTI_FILTER (any), GTK_FILTER (g_object_ref (sf)));
  CHECK (g_list_model_get_n_items (G_LIST_MODEL (any)) == 2);
  gtk_filter_list_model_set_filter (fm, GTK_FILTER (any));
  g_object_unref (any);
  CHECK (strcmp (lm_join (G_LIST_MODEL (fm)), "Apple fig apple avocado") == 0);
  gtk_string_list_append (sl, "Ant");
  CHECK (strcmp (lm_join (G_LIST_MODEL (fm)), "Apple fig apple avocado Ant") == 0);
  g_object_unref (fm);
  g_object_unref (sf);

  /* the column view's sorter follows the header */
  GtkWidget *cv = g_object_ref_sink (gtk_column_view_new (NULL));
  GtkColumnViewColumn *col = gtk_column_view_column_new ("Name", NULL);
  gtk_column_view_column_set_sorter (col, GTK_SORTER (gtk_string_sorter_new (gtk_expression_ref (e))));
  gtk_column_view_append_column (GTK_COLUMN_VIEW (cv), col);
  gtk_sort_list_model_set_sorter (sm, gtk_column_view_get_sorter (GTK_COLUMN_VIEW (cv)));
  gtk_column_view_sort_by_column (GTK_COLUMN_VIEW (cv), col, GTK_SORT_DESCENDING);
  CHECK (strcmp (lm_join (G_LIST_MODEL (sm)), "kiwi fig date Cherry banana avocado Apple apple Ant") == 0);
  GtkColumnViewSorter *cvs = GTK_COLUMN_VIEW_SORTER (gtk_column_view_get_sorter (GTK_COLUMN_VIEW (cv)));
  CHECK (gtk_column_view_sorter_get_primary_sort_column (cvs) == col && gtk_column_view_sorter_get_n_sort_columns (cvs) == 1);
  gtk_column_view_remove_column (GTK_COLUMN_VIEW (cv), col);
  CHECK (gtk_column_view_sorter_get_n_sort_columns (cvs) == 0);
  g_object_unref (col);
  g_object_unref (cv);
  g_object_unref (sm);
  g_object_unref (ss);
  g_object_unref (sl);
  gtk_expression_unref (e);

  /* tree list model */
  GtkTreeListModel *tm = gtk_tree_list_model_new (G_LIST_MODEL (gtk_string_list_new ((const char *[]) { "a", "bb", "long", NULL })),
                                                  FALSE, FALSE, lm_kids, NULL, NULL);
  GtkTreeListRow *r0 = gtk_tree_list_model_get_row (tm, 0);
  CHECK (gtk_tree_list_row_is_expandable (r0) && !gtk_tree_list_row_get_expanded (r0));
  gtk_tree_list_row_set_expanded (r0, TRUE);
  CHECK (strcmp (lm_join (G_LIST_MODEL (tm)), "a a.1 a.2 bb long") == 0);
  GtkTreeListRow *r1 = gtk_tree_list_model_get_row (tm, 1);
  CHECK (gtk_tree_list_row_get_depth (r1) == 1 && gtk_tree_list_row_get_position (r1) == 1);
  GtkTreeListRow *p = gtk_tree_list_row_get_parent (r1);
  CHECK (p == r0);
  g_object_unref (p);
  GtkTreeListRow *r4 = gtk_tree_list_model_get_row (tm, 4);
  CHECK (!gtk_tree_list_row_is_expandable (r4));
  g_object_unref (r4);
  gtk_tree_list_row_set_expanded (r0, FALSE);
  CHECK (strcmp (lm_join (G_LIST_MODEL (tm)), "a bb long") == 0);
  g_object_unref (r1);
  g_object_unref (r0);
  /* an expander shows its row */
  GtkWidget *ex = g_object_ref_sink (gtk_tree_expander_new ());
  r0 = gtk_tree_list_model_get_row (tm, 1);
  gtk_tree_expander_set_list_row (GTK_TREE_EXPANDER (ex), r0);
  GtkStringObject *item = gtk_tree_expander_get_item (GTK_TREE_EXPANDER (ex));
  CHECK (strcmp (gtk_string_object_get_string (item), "bb") == 0);
  g_object_unref (item);
  g_object_unref (ex);
  g_object_unref (r0);
  g_object_unref (tm);
  GtkTreeListModel *ta = gtk_tree_list_model_new (G_LIST_MODEL (gtk_string_list_new ((const char *[]) { "x", "yy", NULL })),
                                                  TRUE, TRUE, lm_kids, NULL, NULL);
  CHECK (strcmp (lm_join (G_LIST_MODEL (ta)), "x x.1 x.1.1 x.1.2 x.2 x.2.1 x.2.2 yy yy.1 yy.2") == 0);
  g_object_unref (ta);
  return 0;
}

int main (void)
{
  /* the drag: press on the source, move onto the target below it, release */
  g_setenv ("GTKQT_SCRIPT", "wait 1500; drag Drag me 20 10 20 70", TRUE);
  gtk_init ();
  loop = g_main_loop_new (NULL, FALSE);

  /* ---- content formats ---- */
  {
    const char *m[] = { "text/plain", "image/png" };
    GdkContentFormats *f = gdk_content_formats_new (m, 2);
    CHECK (gdk_content_formats_contain_mime_type (f, "image/png") && !gdk_content_formats_contain_mime_type (f, "x/y"));
    GdkContentFormatsBuilder *b = gdk_content_formats_builder_new ();
    gdk_content_formats_builder_add_gtype (b, G_TYPE_STRING);
    gdk_content_formats_builder_add_mime_type (b, "image/png");
    GdkContentFormats *g = gdk_content_formats_builder_free_to_formats (b);
    CHECK (gdk_content_formats_contain_gtype (g, G_TYPE_STRING));
    CHECK (gdk_content_formats_match (f, g));
    CHECK (strcmp (gdk_content_formats_match_mime_type (f, g), "image/png") == 0);
    char *str = gdk_content_formats_to_string (g);
    CHECK (strcmp (str, "gchararray image/png") == 0);
    g_free (str);
    gdk_content_formats_unref (f);
    gdk_content_formats_unref (g);
  }

  GtkWidget *win = gtk_window_new ();
  GdkClipboard *clip = gtk_widget_get_clipboard (win);
  CHECK (GDK_IS_CLIPBOARD (clip));
  CHECK (clip == gdk_display_get_clipboard (gdk_display_get_default ()));
  CHECK (gdk_clipboard_get_display (clip) == gdk_display_get_default ());
  g_signal_connect (clip, "changed", G_CALLBACK (on_changed), NULL);

  /* ---- text in, text out; we own it ---- */
  gdk_clipboard_set_text (clip, "hello clipboard");
  CHECK (changed >= 1);
  CHECK (gdk_clipboard_is_local (clip));
  CHECK (GDK_IS_CONTENT_PROVIDER (gdk_clipboard_get_content (clip)));
  CHECK (gdk_content_formats_contain_gtype (gdk_clipboard_get_formats (clip), G_TYPE_STRING));
  CHECK (strcmp (read_text (clip), "hello clipboard") == 0);
  gdk_clipboard_read_value_async (clip, G_TYPE_STRING, G_PRIORITY_DEFAULT, NULL, value_ready, NULL);
  g_main_loop_run (loop);
  CHECK (G_VALUE_HOLDS_STRING (&got_value) && strcmp (g_value_get_string (&got_value), "hello clipboard") == 0);
  /* the async result comes from the main loop, never synchronously */
  g_free (got_text); got_text = NULL;
  gdk_clipboard_read_text_async (clip, NULL, text_ready, NULL);
  CHECK (got_text == NULL);
  g_main_loop_run (loop);
  CHECK (got_text != NULL);

  /* ---- a program's provider: written only when read ---- */
  MyProvider *mp = g_object_new (my_provider_get_type (), NULL);
  gdk_clipboard_set_content (clip, GDK_CONTENT_PROVIDER (mp));
  CHECK (mp->writes == 0);
  CHECK (strcmp (read_text (clip), "lazy text") == 0);
  CHECK (mp->writes == 1);
  /* a paste through Qt (another widget, another program) asks the provider too */
  char *qt_text = gtk_clipboard_wait_for_text (gtk_clipboard_get (GDK_SELECTION_CLIPBOARD));
  CHECK (qt_text && strcmp (qt_text, "lazy text") == 0 && mp->writes == 2);
  g_free (qt_text);
  const char *want[] = { "application/x-other", "application/x-mine", NULL };
  gdk_clipboard_read_async (clip, want, G_PRIORITY_DEFAULT, NULL, stream_ready, NULL);
  g_main_loop_run (loop);
  CHECK (got_mime && strcmp (got_mime, "application/x-mine") == 0);
  CHECK (got_mime_bytes && strcmp (got_mime_bytes, "mine!") == 0);
  g_object_unref (mp);

  /* ---- bytes and union providers ---- */
  GBytes *bytes = g_bytes_new_static ("from bytes", 10);
  GdkContentProvider *ps[2] = { gdk_content_provider_new_for_bytes ("text/html", g_bytes_new_static ("<b>x</b>", 8)),
                                gdk_content_provider_new_for_bytes ("text/plain;charset=utf-8", bytes) };
  GdkContentProvider *u = gdk_content_provider_new_union (g_memdup2 (ps, sizeof ps), 2);
  gdk_clipboard_set_content (clip, u);
  CHECK (strcmp (read_text (clip), "from bytes") == 0);
  const char *html[] = { "text/html", NULL };
  gdk_clipboard_read_async (clip, html, G_PRIORITY_DEFAULT, NULL, stream_ready, NULL);
  g_main_loop_run (loop);
  CHECK (got_mime_bytes && strcmp (got_mime_bytes, "<b>x</b>") == 0);
  g_object_unref (u);
  g_bytes_unref (bytes);

  /* ---- files ---- */
  GFile *file = g_file_new_for_path ("/tmp/some file.txt");
  gdk_clipboard_set (clip, G_TYPE_FILE, file);
  gdk_clipboard_read_value_async (clip, G_TYPE_FILE, G_PRIORITY_DEFAULT, NULL, value_ready, NULL);
  g_main_loop_run (loop);
  CHECK (G_VALUE_HOLDS (&got_value, G_TYPE_FILE) && g_file_equal (g_value_get_object (&got_value), file));
  const char *uris[] = { "text/uri-list", NULL };
  gdk_clipboard_read_async (clip, uris, G_PRIORITY_DEFAULT, NULL, stream_ready, NULL);
  g_main_loop_run (loop);
  CHECK (got_mime_bytes && strstr (got_mime_bytes, "file:///tmp/some%20file.txt"));
  gchar **qt_uris = gtk_clipboard_wait_for_uris (gtk_clipboard_get (GDK_SELECTION_CLIPBOARD));
  CHECK (qt_uris && qt_uris[0] && strcmp (qt_uris[0], "file:///tmp/some%20file.txt") == 0 && !qt_uris[1]);
  g_strfreev (qt_uris);
  g_object_unref (file);

  /* ---- someone else takes the clipboard: no longer ours ---- */
  int before = changed;
  /* the GTK 3 clipboard sets QClipboard directly, as another program would */
  gtk_clipboard_set_text (gtk_clipboard_get (GDK_SELECTION_CLIPBOARD), "from another program", -1);
  CHECK (!gdk_clipboard_is_local (clip) && gdk_clipboard_get_content (clip) == NULL);
  CHECK (changed > before);
  CHECK (strcmp (read_text (clip), "from another program") == 0);

  /* ---- clearing ---- */
  gdk_clipboard_set_content (clip, NULL);
  gdk_clipboard_read_text_async (clip, NULL, text_ready, NULL);
  g_main_loop_run (loop);
  CHECK (got_text == NULL);

  /* ---- the font chooser as a widget ---- */
  {
    GtkWidget *fc = gtk_font_chooser_widget_new ();
    CHECK (GTK_IS_FONT_CHOOSER_WIDGET (fc) && GTK_IS_FONT_CHOOSER (fc));
    /* an installed family with a bold face: the chooser lists real fonts */
    char *fam = NULL;
    PangoFontFamily **fams = NULL;
    int nf = 0;
    pango_font_map_list_families (pango_cairo_font_map_get_default (), &fams, &nf);
    for (int i = 0; i < nf && !fam; i++) {
      PangoFontFace **faces = NULL;
      int nfa = 0;
      pango_font_family_list_faces (fams[i], &faces, &nfa);
      for (int j = 0; j < nfa && !fam; j++)
        if (strcmp (pango_font_face_get_face_name (faces[j]), "Bold") == 0 && !pango_font_family_is_monospace (fams[i]))
          fam = g_strdup (pango_font_family_get_name (fams[i]));
      g_free (faces);
    }
    g_free (fams);
    CHECK (fam != NULL);
    char *want = g_strdup_printf ("%s Bold 15", fam);
    gtk_font_chooser_set_font (GTK_FONT_CHOOSER (fc), want);
    g_free (want);
    PangoFontDescription *d = gtk_font_chooser_get_font_desc (GTK_FONT_CHOOSER (fc));
    CHECK (pango_font_description_get_weight (d) == PANGO_WEIGHT_BOLD);
    CHECK (pango_font_description_get_size (d) == 15 * PANGO_SCALE);
    CHECK (gtk_font_chooser_get_font_size (GTK_FONT_CHOOSER (fc)) == 15 * PANGO_SCALE);
    pango_font_description_free (d);
    char *font = NULL;
    g_object_get (fc, "font", &font, NULL);
    CHECK (font && strstr (font, fam) && strstr (font, "Bold") && strstr (font, "15"));
    g_free (font);
    g_free (fam);
    g_object_set (fc, "preview-text", "The quick brown fox", NULL);
    char *pt = gtk_font_chooser_get_preview_text (GTK_FONT_CHOOSER (fc));
    CHECK (strcmp (pt, "The quick brown fox") == 0);
    g_free (pt);
    gtk_font_chooser_set_level (GTK_FONT_CHOOSER (fc), GTK_FONT_CHOOSER_LEVEL_FAMILY);
    CHECK (gtk_font_chooser_get_level (GTK_FONT_CHOOSER (fc)) == GTK_FONT_CHOOSER_LEVEL_FAMILY);
    CHECK (g_signal_lookup ("font-activated", G_OBJECT_TYPE (fc)) != 0);
    g_object_ref_sink (fc);
    g_object_unref (fc);
  }

  /* ---- bitsets ---- */
  {
    GtkBitset *b = gtk_bitset_new_range (5, 10);   /* 5..14 */
    gtk_bitset_add_range (b, 20, 5);                /* 20..24 */
    gtk_bitset_add (b, 15);                         /* merges: 5..15 */
    CHECK (gtk_bitset_get_size (b) == 16 && gtk_bitset_contains (b, 15) && !gtk_bitset_contains (b, 16));
    CHECK (gtk_bitset_get_minimum (b) == 5 && gtk_bitset_get_maximum (b) == 24 && gtk_bitset_get_nth (b, 11) == 20);
    gtk_bitset_remove_range (b, 8, 2);              /* 5..7 10..15 20..24 */
    CHECK (gtk_bitset_get_size (b) == 14 && !gtk_bitset_contains (b, 9));
    gtk_bitset_splice (b, 0, 5, 0);                 /* five removed in front: 0..2 5..10 15..19 */
    CHECK (gtk_bitset_contains (b, 0) && gtk_bitset_contains (b, 19) && !gtk_bitset_contains (b, 3));
    GtkBitsetIter it;
    guint v, count = 0, sum = 0;
    for (gboolean ok = gtk_bitset_iter_init_first (&it, b, &v); ok; ok = gtk_bitset_iter_next (&it, &v)) { count++; sum += v; }
    CHECK (count == 14 && sum == (0+1+2) + (5+6+7+8+9+10) + (15+16+17+18+19));
    gtk_bitset_unref (b);
  }

  /* ---- a list view over a thousand strings ---- */
  {
    GtkStringList *sl = gtk_string_list_new (NULL);
    for (int i = 0; i < 1000; i++) {
      char buf[32];
      snprintf (buf, sizeof buf, "Item %d", i);
      gtk_string_list_append (sl, buf);
    }
    GtkSingleSelection *sel = gtk_single_selection_new (G_LIST_MODEL (sl));
    CHECK (gtk_single_selection_get_selected (sel) == 0);   /* autoselect */
    GtkListItemFactory *f = gtk_signal_list_item_factory_new ();
    g_signal_connect (f, "setup", G_CALLBACK (lv_setup), NULL);
    g_signal_connect (f, "bind", G_CALLBACK (lv_bind), NULL);
    g_signal_connect (f, "unbind", G_CALLBACK (lv_unbind), NULL);
    g_signal_connect (f, "teardown", G_CALLBACK (lv_teardown), NULL);
    GtkWidget *lv = gtk_list_view_new (GTK_SELECTION_MODEL (sel), f);
    g_signal_connect (lv, "activate", G_CALLBACK (lv_activate), NULL);
    CHECK (GTK_IS_LIST_VIEW (lv) && gtk_list_view_get_model (GTK_LIST_VIEW (lv)) == GTK_SELECTION_MODEL (sel));
    GtkWidget *w = gtk_window_new ();
    GtkWidget *sw = gtk_scrolled_window_new ();
    gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (sw), lv);
    gtk_window_set_child (GTK_WINDOW (w), sw);
    gtk_window_set_default_size (GTK_WINDOW (w), 200, 300);
    gtk_window_present (GTK_WINDOW (w));
    for (int i = 0; i < 20; i++) g_main_context_iteration (NULL, FALSE);
    /* only the rows in sight get widgets */
    CHECK (n_setup > 0 && n_setup < 60);
    CHECK (n_bind >= 5 && n_bind < 80);
    /* selection goes through the model, and back */
    gtk_selection_model_select_item (GTK_SELECTION_MODEL (sel), 3, TRUE);
    CHECK (gtk_single_selection_get_selected (sel) == 3);
    GtkStringObject *so = gtk_single_selection_get_selected_item (sel);
    CHECK (strcmp (gtk_string_object_get_string (so), "Item 3") == 0);
    /* scrolling far: rows are rebound, not made anew */
    int setups = n_setup;
    gtk_list_view_scroll_to (GTK_LIST_VIEW (lv), 900, GTK_LIST_SCROLL_SELECT | GTK_LIST_SCROLL_FOCUS, NULL);
    for (int i = 0; i < 20; i++) g_main_context_iteration (NULL, FALSE);
    CHECK (gtk_single_selection_get_selected (sel) == 900);
    CHECK (n_setup <= setups + 2 && n_unbind > 0);
    /* removing items: the selection follows */
    gtk_string_list_splice (sl, 0, 100, NULL);
    CHECK (gtk_single_selection_get_selected (sel) == 800);
    CHECK (g_list_model_get_n_items (G_LIST_MODEL (sel)) == 900);
    g_signal_emit_by_name (lv, "activate", 5);
    CHECK (activated == 5);
    /* a multi selection */
    GtkMultiSelection *ms = gtk_multi_selection_new (g_object_ref (G_LIST_MODEL (sl)));
    gtk_list_view_set_model (GTK_LIST_VIEW (lv), GTK_SELECTION_MODEL (ms));
    gtk_selection_model_select_range (GTK_SELECTION_MODEL (ms), 2, 3, TRUE);
    gtk_selection_model_select_item (GTK_SELECTION_MODEL (ms), 10, FALSE);
    GtkBitset *bs = gtk_selection_model_get_selection (GTK_SELECTION_MODEL (ms));
    CHECK (gtk_bitset_get_size (bs) == 4 && gtk_bitset_contains (bs, 4) && gtk_bitset_contains (bs, 10));
    gtk_bitset_unref (bs);
    g_object_unref (ms);
    gtk_window_destroy (GTK_WINDOW (w));
    for (int i = 0; i < 5; i++) g_main_context_iteration (NULL, FALSE);
    CHECK (n_teardown == n_setup);   /* every item set up was torn down */
    /* sl went to the selections (transfer full), as in GTK */
  }

  /* ---- a column view ---- */
  {
    const char *words[] = { "alpha", "beta", "gamma", "delta", "epsilon", NULL };
    GtkStringList *sl = gtk_string_list_new (words);
    GtkWidget *cv = gtk_column_view_new (GTK_SELECTION_MODEL (gtk_single_selection_new (G_LIST_MODEL (sl))));
    GtkColumnViewColumn *c0 = gtk_column_view_column_new ("Word", cv_factory (0));
    GtkColumnViewColumn *c1 = gtk_column_view_column_new ("Length", cv_factory (1));
    gtk_column_view_column_set_expand (c0, TRUE);
    gtk_column_view_append_column (GTK_COLUMN_VIEW (cv), c0);
    gtk_column_view_append_column (GTK_COLUMN_VIEW (cv), c1);
    CHECK (gtk_column_view_column_get_column_view (c1) == GTK_COLUMN_VIEW (cv));
    GListModel *cols = gtk_column_view_get_columns (GTK_COLUMN_VIEW (cv));
    CHECK (g_list_model_get_n_items (cols) == 2);
    GtkWidget *w = gtk_window_new ();
    gtk_window_set_child (GTK_WINDOW (w), cv);
    gtk_window_set_default_size (GTK_WINDOW (w), 300, 200);
    gtk_window_present (GTK_WINDOW (w));
    for (int i = 0; i < 20; i++) g_main_context_iteration (NULL, FALSE);
    /* a cell per row and column, each from its column's factory */
    CHECK (cv_setups[0] >= 5 && cv_setups[0] == cv_setups[1]);
    /* hiding a column drops its cells; the other column keeps its own */
    gtk_column_view_column_set_visible (c1, FALSE);
    for (int i = 0; i < 5; i++) g_main_context_iteration (NULL, FALSE);
    CHECK (cv_teardowns[1] == cv_setups[1]);
    int c0_setups = cv_setups[0];
    gtk_column_view_column_set_visible (c1, TRUE);
    for (int i = 0; i < 5; i++) g_main_context_iteration (NULL, FALSE);
    CHECK (cv_setups[1] > cv_teardowns[1] && cv_setups[0] == c0_setups);   /* column 0 keeps its cells */
    /* columns move */
    g_object_ref (c1);
    gtk_column_view_remove_column (GTK_COLUMN_VIEW (cv), c1);
    CHECK (g_list_model_get_n_items (cols) == 1 && gtk_column_view_column_get_column_view (c1) == NULL);
    gtk_column_view_insert_column (GTK_COLUMN_VIEW (cv), 0, c1);
    GtkColumnViewColumn *first = g_list_model_get_item (cols, 0);
    CHECK (first == c1);
    g_object_unref (first);
    g_object_unref (c1);
    gtk_column_view_sort_by_column (GTK_COLUMN_VIEW (cv), c0, GTK_SORT_DESCENDING);
    gtk_window_destroy (GTK_WINDOW (w));
    for (int i = 0; i < 5; i++) g_main_context_iteration (NULL, FALSE);
    CHECK (cv_setups[0] == cv_teardowns[0] && cv_setups[1] == cv_teardowns[1]);
    g_object_unref (c0);
  }

  /* ---- GTK 4's GtkListBox and GtkFlowBox API ---- */
  {
    GtkWidget *lb = gtk_list_box_new ();
    GtkWidget *a = gtk_label_new ("a"), *b = gtk_label_new ("b");
    gtk_list_box_append (GTK_LIST_BOX (lb), a);
    gtk_list_box_append (GTK_LIST_BOX (lb), b);
    GtkListBoxRow *r0 = gtk_list_box_get_row_at_index (GTK_LIST_BOX (lb), 0);
    CHECK (GTK_IS_LIST_BOX_ROW (r0) && gtk_list_box_row_get_child (r0) == a);
    gtk_list_box_remove (GTK_LIST_BOX (lb), b);   /* by the widget a row was made for */
    CHECK (gtk_list_box_get_row_at_index (GTK_LIST_BOX (lb), 1) == NULL);
    gtk_list_box_row_set_child (r0, gtk_label_new ("c"));
    CHECK (strcmp (gtk_label_get_text (GTK_LABEL (gtk_list_box_row_get_child (r0))), "c") == 0);
    gtk_list_box_set_show_separators (GTK_LIST_BOX (lb), TRUE);
    CHECK (gtk_list_box_get_show_separators (GTK_LIST_BOX (lb)));
    gtk_list_box_remove_all (GTK_LIST_BOX (lb));
    CHECK (gtk_list_box_get_row_at_index (GTK_LIST_BOX (lb), 0) == NULL);
    /* a bound model: only the changed items get new rows */
    const char *words[] = { "one", "two", "three", NULL };
    GtkStringList *sl = gtk_string_list_new (words);
    n_created = 0;
    gtk_list_box_bind_model (GTK_LIST_BOX (lb), G_LIST_MODEL (sl), make_label, NULL, NULL);
    CHECK (n_created == 3);
    GtkListBoxRow *keep = gtk_list_box_get_row_at_index (GTK_LIST_BOX (lb), 2);
    gtk_list_box_select_row (GTK_LIST_BOX (lb), keep);
    const char *ins[] = { "zero", NULL };
    gtk_string_list_splice (sl, 0, 1, ins);   /* "one" becomes "zero" */
    CHECK (n_created == 4);
    CHECK (gtk_list_box_get_row_at_index (GTK_LIST_BOX (lb), 2) == keep && gtk_list_box_row_is_selected (keep));
    GtkWidget *first = gtk_list_box_row_get_child (gtk_list_box_get_row_at_index (GTK_LIST_BOX (lb), 0));
    CHECK (strcmp (gtk_label_get_text (GTK_LABEL (first)), "zero") == 0);
    gtk_list_box_bind_model (GTK_LIST_BOX (lb), NULL, NULL, NULL, NULL);

    GtkWidget *fb = gtk_flow_box_new ();
    GtkWidget *x = gtk_label_new ("x");
    gtk_flow_box_append (GTK_FLOW_BOX (fb), x);
    gtk_flow_box_prepend (GTK_FLOW_BOX (fb), gtk_label_new ("w"));
    GtkFlowBoxChild *c1 = gtk_flow_box_get_child_at_index (GTK_FLOW_BOX (fb), 1);
    CHECK (gtk_flow_box_child_get_child (c1) == x);
    gtk_flow_box_remove (GTK_FLOW_BOX (fb), x);
    CHECK (gtk_flow_box_get_child_at_index (GTK_FLOW_BOX (fb), 1) == NULL);
    n_created = 0;
    gtk_flow_box_bind_model (GTK_FLOW_BOX (fb), G_LIST_MODEL (sl), make_label, NULL, NULL);
    CHECK (n_created == 3 && gtk_flow_box_get_child_at_index (GTK_FLOW_BOX (fb), 3) == NULL);
    gtk_string_list_append (sl, "four");
    CHECK (n_created == 4 && gtk_flow_box_get_child_at_index (GTK_FLOW_BOX (fb), 3) != NULL);
    gtk_flow_box_remove_all (GTK_FLOW_BOX (fb));
    g_object_ref_sink (lb); g_object_unref (lb);
    g_object_ref_sink (fb); g_object_unref (fb);
    gtk_string_list_append (sl, "five");   /* the freed flow box is no longer told */
    g_object_unref (sl);
  }

  /* ---- drag and drop between two labels ---- */
  {
    dnd_log = g_string_new (NULL);
    GtkWidget *w = gtk_window_new ();
    GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget *src = gtk_label_new ("Drag me");
    dnd_target_label = gtk_label_new ("Drop here");
    gtk_widget_set_size_request (src, 200, 40);
    gtk_widget_set_size_request (dnd_target_label, 200, 40);
    gtk_box_append (GTK_BOX (box), src);
    gtk_box_append (GTK_BOX (box), dnd_target_label);
    gtk_window_set_child (GTK_WINDOW (w), box);
    GtkDragSource *ds = gtk_drag_source_new ();
    CHECK (GTK_IS_DRAG_SOURCE (ds) && GTK_IS_EVENT_CONTROLLER (ds));
    gtk_drag_source_set_actions (ds, GDK_ACTION_COPY | GDK_ACTION_MOVE);
    g_signal_connect (ds, "prepare", G_CALLBACK (on_prepare), NULL);
    g_signal_connect (ds, "drag-begin", G_CALLBACK (on_drag_begin), NULL);
    g_signal_connect (ds, "drag-end", G_CALLBACK (on_drag_end), NULL);
    gtk_widget_add_controller (src, GTK_EVENT_CONTROLLER (ds));
    GtkDropTarget *dt = gtk_drop_target_new (G_TYPE_STRING, GDK_ACTION_COPY);
    CHECK (gtk_drop_target_get_actions (dt) == GDK_ACTION_COPY);
    gsize n = 0;
    CHECK (gtk_drop_target_get_gtypes (dt, &n)[0] == G_TYPE_STRING && n == 1);
    g_signal_connect (dt, "enter", G_CALLBACK (on_enter), NULL);
    g_signal_connect (dt, "drop", G_CALLBACK (on_drop), NULL);
    gtk_widget_add_controller (dnd_target_label, GTK_EVENT_CONTROLLER (dt));
    gtk_window_present (GTK_WINDOW (w));
    guint to = g_timeout_add (8000, dnd_timeout, NULL);
    g_main_loop_run (loop);
    g_source_remove (to);
    g_print ("dnd: %s\n", dnd_log->str);
    CHECK (strstr (dnd_log->str, "prepare begin(content) enter(local) drop(dragged text) end(copy,0)"));
    CHECK (strcmp (gtk_label_get_text (GTK_LABEL (dnd_target_label)), "dragged text") == 0);
    gtk_window_destroy (GTK_WINDOW (w));
    g_string_free (dnd_log, TRUE);
  }

  if (test_list_models ()) return 1;

  if (G_IS_VALUE (&got_value)) g_value_unset (&got_value);
  g_free (got_mime_bytes);
  gtk_window_destroy (GTK_WINDOW (win));
  printf ("gtk4 tests passed\n");
  return 0;
}
