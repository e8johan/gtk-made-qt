/*
 * GTK 3 pieces GtkSourceView needs, headless: widget templates (bound
 * children, private ones, callbacks), tags stacking by priority with
 * "-set" flags and restyling, line ends kept as inserted ("\r\n", "\r"),
 * mark subclasses added to a buffer, word boundaries by Pango's rules,
 * GtkListBox selection, a GtkBuildable class adding its own children, and
 * style context save/restore.
 */
#include <gtk/gtk.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <glib/gstdio.h>

#define CHECK(expr) do { if (!(expr)) { fprintf (stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); exit (1); } } while (0)

/* ---------- a widget class with a template ---------- */
typedef struct { GtkBox parent_instance; GtkWidget *label; } TestTpl;
typedef struct { GtkBoxClass parent_class; } TestTplClass;
typedef struct { GtkWidget *button; int clicks; } TestTplPrivate;
G_DEFINE_TYPE_WITH_PRIVATE (TestTpl, test_tpl, GTK_TYPE_BOX)

static void on_button_clicked (GtkButton *b, TestTpl *self)
{
  TestTplPrivate *p = test_tpl_get_instance_private (self);
  p->clicks++;
}

static const char tpl_xml[] =
  "<interface>"
  " <template class='TestTpl' parent='GtkBox'>"
  "  <property name='orientation'>vertical</property>"
  "  <child><object class='GtkLabel' id='label'><property name='label'>from the template</property></object></child>"
  "  <child><object class='GtkButton' id='button'><property name='label'>Press</property>"
  "   <signal name='clicked' handler='on_button_clicked'/></object></child>"
  " </template>"
  "</interface>";

static void test_tpl_init (TestTpl *self) { gtk_widget_init_template (GTK_WIDGET (self)); }
static void test_tpl_class_init (TestTplClass *klass)
{
  GBytes *b = g_bytes_new_static (tpl_xml, sizeof tpl_xml - 1);
  gtk_widget_class_set_template (GTK_WIDGET_CLASS (klass), b);
  g_bytes_unref (b);
  gtk_widget_class_bind_template_child (GTK_WIDGET_CLASS (klass), TestTpl, label);
  gtk_widget_class_bind_template_child_private (GTK_WIDGET_CLASS (klass), TestTpl, button);
  gtk_widget_class_bind_template_callback (GTK_WIDGET_CLASS (klass), on_button_clicked);
}

/* ---------- a box that adds its children itself (GtkBuildable) ---------- */
typedef struct { GtkBox parent_instance; int added; } TestBld;
typedef struct { GtkBoxClass parent_class; } TestBldClass;
static void test_bld_buildable_init (GtkBuildableIface *iface);
G_DEFINE_TYPE_WITH_CODE (TestBld, test_bld, GTK_TYPE_BOX, G_IMPLEMENT_INTERFACE (GTK_TYPE_BUILDABLE, test_bld_buildable_init))
static void test_bld_init (TestBld *b) {}
static void test_bld_class_init (TestBldClass *k) {}
static void bld_add_child (GtkBuildable *self, GtkBuilder *builder, GObject *child, const gchar *type)
{
  ((TestBld *) self)->added++;
  gtk_box_pack_start (GTK_BOX (self), GTK_WIDGET (child), FALSE, FALSE, 0);
}
static void test_bld_buildable_init (GtkBuildableIface *iface) { iface->add_child = bld_add_child; }

/* ---------- a mark subclass ---------- */
typedef struct { GtkTextMark parent_instance; int tag; } TestMark;
typedef struct { GtkTextMarkClass parent_class; } TestMarkClass;
G_DEFINE_TYPE (TestMark, test_mark, GTK_TYPE_TEXT_MARK)
static void test_mark_init (TestMark *m) {}
static void test_mark_class_init (TestMarkClass *k) {}

static int accel_changes;
static void on_accel_changed (GtkAccelMap *m, const char *path, guint key, GdkModifierType mods, gpointer d) { accel_changes++; }

static char *buffer_text (GtkTextBuffer *b)
{
  GtkTextIter s, e;
  gtk_text_buffer_get_bounds (b, &s, &e);
  return gtk_text_buffer_get_text (b, &s, &e, TRUE);
}

static gboolean tag_has (GtkTextTag *t, const char *prop)
{
  gboolean v;
  g_object_get (t, prop, &v, NULL);
  return v;
}

int main (int argc, char **argv)
{
  gtk_init (&argc, &argv);

  /* ---------- offsets count characters, as GTK's: a character outside the
     Basic Multilingual Plane is one (Qt's strings count it twice) ---------- */
  {
#define E "\xF0\x9F\x98\x80"   /* U+1F600 */
    GtkTextBuffer *b = gtk_text_buffer_new (NULL);
    gtk_text_buffer_set_text (b, "a" E "b c\n" E E "x", -1);
    GtkTextIter it, it2;
    CHECK (gtk_text_buffer_get_char_count (b) == 9);
    gtk_text_buffer_get_iter_at_offset (b, &it, 1);
    CHECK (gtk_text_iter_get_char (&it) == 0x1F600);
    gtk_text_iter_forward_char (&it);
    CHECK (gtk_text_iter_get_offset (&it) == 2 && gtk_text_iter_get_char (&it) == 'b');
    CHECK (gtk_text_iter_get_line_index (&it) == 5);
    gtk_text_buffer_get_iter_at_line_offset (b, &it, 1, 2);
    CHECK (gtk_text_iter_get_char (&it) == 'x' && gtk_text_iter_get_line_offset (&it) == 2 && gtk_text_iter_get_offset (&it) == 8);
    CHECK (gtk_text_iter_get_chars_in_line (&it) == 3);
    gtk_text_iter_backward_chars (&it, 2);
    CHECK (gtk_text_iter_get_offset (&it) == 6 && gtk_text_iter_get_char (&it) == 0x1F600);
    gtk_text_buffer_get_iter_at_line (b, &it2, 0);
    gtk_text_iter_set_line_offset (&it2, 4);
    CHECK (gtk_text_iter_get_char (&it2) == 'c');
    gtk_text_buffer_get_iter_at_offset (b, &it, 3);
    gtk_text_iter_forward_word_end (&it);
    CHECK (gtk_text_iter_get_offset (&it) == 5);
    int n = 0;
    gtk_text_buffer_get_start_iter (b, &it);
    while (!gtk_text_iter_is_end (&it)) { n++; gtk_text_iter_forward_char (&it); }
    CHECK (n == 9);
    gtk_text_buffer_get_iter_at_offset (b, &it, 1);
    gtk_text_buffer_get_iter_at_offset (b, &it2, 2);
    gtk_text_buffer_delete (b, &it, &it2);
    CHECK (gtk_text_buffer_get_char_count (b) == 8);
    g_object_unref (b);

    GtkWidget *e = gtk_entry_new ();
    g_object_ref_sink (e);
    gtk_entry_set_text (GTK_ENTRY (e), E "ab");
    gtk_editable_set_position (GTK_EDITABLE (e), 1);
    CHECK (gtk_editable_get_position (GTK_EDITABLE (e)) == 1);
    int pos = 3;
    gtk_editable_insert_text (GTK_EDITABLE (e), E, -1, &pos);
    CHECK (pos == 4 && strcmp (gtk_entry_get_text (GTK_ENTRY (e)), E "ab" E) == 0);
    char *c = gtk_editable_get_chars (GTK_EDITABLE (e), 1, 3);
    CHECK (strcmp (c, "ab") == 0);
    g_free (c);
    gtk_editable_delete_text (GTK_EDITABLE (e), 0, 1);
    CHECK (strcmp (gtk_entry_get_text (GTK_ENTRY (e)), "ab" E) == 0 && gtk_entry_get_text_length (GTK_ENTRY (e)) == 3);
    gtk_editable_select_region (GTK_EDITABLE (e), 2, 3);
    int s0, s1;
    CHECK (gtk_editable_get_selection_bounds (GTK_EDITABLE (e), &s0, &s1) && s0 == 2 && s1 == 3);
    g_object_unref (e);
#undef E
  }

  /* ---------- templates ---------- */
  TestTpl *tpl = g_object_new (test_tpl_get_type (), NULL);
  CHECK (GTK_IS_LABEL (tpl->label));
  CHECK (!strcmp (gtk_label_get_text (GTK_LABEL (tpl->label)), "from the template"));
  TestTplPrivate *priv = test_tpl_get_instance_private (tpl);
  CHECK (GTK_IS_BUTTON (priv->button));
  CHECK (gtk_orientable_get_orientation (GTK_ORIENTABLE (tpl)) == GTK_ORIENTATION_VERTICAL);
  CHECK (gtk_widget_get_parent (priv->button) == GTK_WIDGET (tpl));
  gtk_button_clicked (GTK_BUTTON (priv->button));
  CHECK (priv->clicks == 1);
  CHECK (gtk_widget_get_template_child (GTK_WIDGET (tpl), test_tpl_get_type (), "label") == G_OBJECT (tpl->label));

  /* ---------- GtkBuildable add_child of the program's class ---------- */
  GtkBuilder *builder = gtk_builder_new ();
  test_bld_get_type ();
  CHECK (gtk_builder_add_from_string (builder,
    "<interface><object class='TestBld' id='b'><child><object class='GtkLabel' id='l'/></child>"
    "<child><object class='GtkLabel'/></child></object></interface>", -1, NULL));
  TestBld *bld = (TestBld *) gtk_builder_get_object (builder, "b");
  CHECK (bld && bld->added == 2);
  CHECK (GTK_IS_BUILDABLE (bld) && GTK_IS_BUILDABLE (gtk_builder_get_object (builder, "l")));

  /* ---------- tags: priority, -set flags, restyling ---------- */
  GtkTextBuffer *buf = gtk_text_buffer_new (NULL);
  gtk_text_buffer_set_text (buf, "hello world", -1);
  GtkTextTag *low = gtk_text_buffer_create_tag (buf, "low", "foreground", "red", "weight", PANGO_WEIGHT_BOLD, NULL);
  GtkTextTag *high = gtk_text_buffer_create_tag (buf, "high", "foreground", "blue", NULL);
  CHECK (gtk_text_tag_get_priority (high) > gtk_text_tag_get_priority (low));
  CHECK (tag_has (low, "foreground-set") && tag_has (low, "weight-set") && !tag_has (high, "weight-set"));
  GtkTextIter s, e;
  gtk_text_buffer_get_iter_at_offset (buf, &s, 0);
  gtk_text_buffer_get_iter_at_offset (buf, &e, 5);
  gtk_text_buffer_apply_tag (buf, high, &s, &e);
  gtk_text_buffer_apply_tag (buf, low, &s, &e);
  CHECK (gtk_text_iter_has_tag (&s, low) && gtk_text_iter_has_tag (&s, high));
  g_object_set (low, "foreground-set", FALSE, NULL);
  CHECK (!tag_has (low, "foreground-set"));
  g_object_set (low, "foreground-set", TRUE, NULL);
  CHECK (tag_has (low, "foreground-set"));
  gtk_text_buffer_remove_tag (buf, high, &s, &e);
  CHECK (!gtk_text_iter_has_tag (&s, high) && gtk_text_iter_has_tag (&s, low));
  gtk_text_tag_set_priority (low, gtk_text_tag_table_get_size (gtk_text_buffer_get_tag_table (buf)) - 1);
  CHECK (gtk_text_tag_get_priority (low) == gtk_text_tag_table_get_size (gtk_text_buffer_get_tag_table (buf)) - 1);
  gtk_text_buffer_remove_all_tags (buf, &s, &e);
  CHECK (!gtk_text_iter_has_tag (&s, low));

  /* ---------- line ends as inserted ---------- */
  gtk_text_buffer_set_text (buf, "ab\r\ncd\ref\ngh", -1);
  char *t = buffer_text (buf);
  CHECK (!strcmp (t, "ab\r\ncd\ref\ngh"));
  g_free (t);
  CHECK (gtk_text_buffer_get_line_count (buf) == 4 && gtk_text_buffer_get_char_count (buf) == 12);
  GtkTextIter i;
  gtk_text_buffer_get_iter_at_offset (buf, &i, 2);
  CHECK (gtk_text_iter_get_char (&i) == '\r' && gtk_text_iter_ends_line (&i));
  gtk_text_iter_forward_char (&i);
  CHECK (gtk_text_iter_get_char (&i) == '\n' && !gtk_text_iter_ends_line (&i));
  gtk_text_buffer_get_iter_at_line (buf, &i, 0);
  gtk_text_iter_forward_to_line_end (&i);
  CHECK (gtk_text_iter_get_offset (&i) == 2);
  gtk_text_buffer_get_iter_at_offset (buf, &s, 6);
  e = s;
  gtk_text_iter_forward_char (&e);
  gtk_text_buffer_delete (buf, &s, &e);   /* the lone "\r": two lines become one */
  t = buffer_text (buf);
  CHECK (!strcmp (t, "ab\r\ncdef\ngh"));
  g_free (t);

  /* ---------- marks: a subclass added, moved exactly ---------- */
  gtk_text_buffer_set_text (buf, "one two three", -1);
  TestMark *m = g_object_new (test_mark_get_type (), "name", "mine", "left-gravity", TRUE, NULL);
  CHECK (gtk_text_mark_get_deleted (GTK_TEXT_MARK (m)));
  gtk_text_buffer_get_iter_at_offset (buf, &i, 4);
  gtk_text_buffer_add_mark (buf, GTK_TEXT_MARK (m), &i);
  CHECK (gtk_text_buffer_get_mark (buf, "mine") == GTK_TEXT_MARK (m) && gtk_text_mark_get_left_gravity (GTK_TEXT_MARK (m)));
  gtk_text_buffer_insert (buf, &i, "XX", -1);   /* at a left-gravity mark: the mark stays before */
  gtk_text_buffer_get_iter_at_mark (buf, &i, GTK_TEXT_MARK (m));
  CHECK (gtk_text_iter_get_offset (&i) == 4);
  gtk_text_buffer_get_iter_at_offset (buf, &s, 0);
  gtk_text_buffer_apply_tag (buf, low, &s, &i);   /* a format change moves no mark */
  gtk_text_buffer_get_iter_at_mark (buf, &i, GTK_TEXT_MARK (m));
  CHECK (gtk_text_iter_get_offset (&i) == 4);

  /* ---------- words by Pango's rules ---------- */
  gtk_text_buffer_set_text (buf, "it's a_b, x.y", -1);
  gtk_text_buffer_get_start_iter (buf, &i);
  CHECK (gtk_text_iter_starts_word (&i));
  CHECK (gtk_text_iter_forward_word_end (&i) && gtk_text_iter_get_offset (&i) == 2);   /* "it", as Pango (and real GTK) has it */
  gtk_text_buffer_get_iter_at_offset (buf, &i, 1);
  CHECK (gtk_text_iter_inside_word (&i));

  /* ---------- GtkListBox ---------- */
  GtkWidget *list = gtk_list_box_new ();
  for (int k = 0; k < 3; k++) gtk_container_add (GTK_CONTAINER (list), gtk_label_new ("row"));
  GtkListBoxRow *row1 = gtk_list_box_get_row_at_index (GTK_LIST_BOX (list), 1);
  CHECK (row1 && gtk_list_box_row_get_index (row1) == 1);
  gtk_list_box_select_row (GTK_LIST_BOX (list), row1);
  CHECK (gtk_list_box_get_selected_row (GTK_LIST_BOX (list)) == row1 && gtk_list_box_row_is_selected (row1));
  gtk_list_box_unselect_all (GTK_LIST_BOX (list));
  CHECK (!gtk_list_box_get_selected_row (GTK_LIST_BOX (list)));

  /* ---------- style context save/restore ---------- */
  GtkWidget *view = gtk_text_view_new ();
  GtkStyleContext *ctx = gtk_widget_get_style_context (view);
  gtk_style_context_save (ctx);
  gtk_style_context_add_class (ctx, "line-numbers");
  gtk_style_context_set_state (ctx, GTK_STATE_FLAG_SELECTED);
  CHECK (gtk_style_context_has_class (ctx, "line-numbers") && gtk_style_context_get_state (ctx) == GTK_STATE_FLAG_SELECTED);
  gtk_style_context_restore (ctx);
  CHECK (!gtk_style_context_has_class (ctx, "line-numbers"));
  CHECK (gtk_drag_dest_get_target_list (view) != NULL);   /* text views take dropped text */

  /* ---------- recently used files (in a private file) ---------- */
  char tmpl[] = "/tmp/gtkqt-recent-XXXXXX";
  CHECK (g_mkdtemp (tmpl));
  char *xbel = g_build_filename (tmpl, "recently-used.xbel", NULL);
  GtkRecentManager *rm = g_object_new (GTK_TYPE_RECENT_MANAGER, "filename", xbel, NULL);
  static gchar *groups[] = { (gchar *) "Mousepad", NULL };
  GtkRecentData rd = { (gchar *) "notes", NULL, (gchar *) "text/plain", (gchar *) "test", (gchar *) "test %u", groups, FALSE };
  CHECK (gtk_recent_manager_add_full (rm, "file:///tmp/notes.txt", &rd));
  CHECK (gtk_recent_manager_add_item (rm, "file:///tmp/other.c"));
  GtkRecentInfo *ri = gtk_recent_manager_lookup_item (rm, "file:///tmp/notes.txt", NULL);
  CHECK (ri && !strcmp (gtk_recent_info_get_display_name (ri), "notes") && gtk_recent_info_has_group (ri, "Mousepad"));
  CHECK (!strcmp (gtk_recent_info_get_mime_type (ri), "text/plain") && gtk_recent_info_has_application (ri, "test"));
  CHECK (gtk_recent_info_get_modified (ri) > 0);
  gtk_recent_info_unref (ri);
  GList *items = gtk_recent_manager_get_items (rm);
  CHECK (g_list_length (items) == 2);
  g_list_free_full (items, (GDestroyNotify) gtk_recent_info_unref);
  CHECK (gtk_recent_manager_remove_item (rm, "file:///tmp/other.c", NULL));
  CHECK (!gtk_recent_manager_remove_item (rm, "file:///tmp/other.c", NULL));
  g_object_unref (rm);   /* writes the file */
  rm = g_object_new (GTK_TYPE_RECENT_MANAGER, "filename", xbel, NULL);
  CHECK (gtk_recent_manager_has_item (rm, "file:///tmp/notes.txt") && !gtk_recent_manager_has_item (rm, "file:///tmp/other.c"));
  g_object_unref (rm);
  g_unlink (xbel);
  g_rmdir (tmpl);
  g_free (xbel);

  /* ---------- window groups, accel map ---------- */
  GtkWidget *win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  CHECK (!gtk_window_has_group (GTK_WINDOW (win)) && gtk_window_get_group (GTK_WINDOW (win)));
  GtkWindowGroup *grp = gtk_window_group_new ();
  gtk_window_group_add_window (grp, GTK_WINDOW (win));
  CHECK (gtk_window_get_group (GTK_WINDOW (win)) == grp);
  GList *wl = gtk_window_group_list_windows (grp);
  CHECK (wl && wl->data == win && !wl->next);
  g_list_free (wl);
  g_object_unref (grp);   /* the window keeps it */
  CHECK (gtk_window_has_group (GTK_WINDOW (win)));
  gtk_widget_destroy (win);

  g_signal_connect (gtk_accel_map_get (), "changed::<Test>/Quit", G_CALLBACK (on_accel_changed), NULL);
  gtk_accel_map_add_entry ("<Test>/Quit", GDK_KEY_q, GDK_CONTROL_MASK);
  CHECK (accel_changes == 1);
  gtk_accel_map_add_entry ("<Test>/Hidden", GDK_KEY_h, GDK_CONTROL_MASK);
  CHECK (accel_changes == 1);   /* another path: another detail */
  gtk_accel_map_change_entry ("<Test>/Quit", GDK_KEY_w, GDK_CONTROL_MASK, TRUE);
  CHECK (accel_changes == 2);
  gtk_accel_map_add_filter ("<Test>/Hid*");
  GtkAccelKey ak;
  CHECK (gtk_accel_map_lookup_entry ("<Test>/Hidden", &ak) && ak.accel_key == GDK_KEY_h);
  char *accels = g_build_filename (g_get_tmp_dir (), "gtkqt-test-accels", NULL);
  gtk_accel_map_save (accels);
  char *saved = NULL;
  CHECK (g_file_get_contents (accels, &saved, NULL, NULL));
  CHECK (strstr (saved, "<Test>/Quit") && !strstr (saved, "<Test>/Hidden"));
  g_free (saved);
  g_unlink (accels);
  g_free (accels);

  /* ---------- compute-expand propagates from visible children ---------- */
  {
    GtkWidget *hb = g_object_ref_sink (gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0));
    GtkWidget *l = gtk_label_new ("x");
    gtk_box_pack_start (GTK_BOX (hb), l, TRUE, TRUE, 0);
    gtk_widget_set_hexpand (l, TRUE);
    CHECK (!gtk_widget_compute_expand (hb, GTK_ORIENTATION_HORIZONTAL));   /* the label is hidden */
    gtk_widget_show (l);
    CHECK (gtk_widget_compute_expand (hb, GTK_ORIENTATION_HORIZONTAL));
    CHECK (!gtk_widget_compute_expand (hb, GTK_ORIENTATION_VERTICAL));
    gtk_widget_set_hexpand (hb, FALSE);
    CHECK (!gtk_widget_compute_expand (hb, GTK_ORIENTATION_HORIZONTAL));
    g_object_unref (hb);
  }

  /* ---------- modified: text changes only, tags do not count ---------- */
  {
    GtkTextBuffer *mb = gtk_text_buffer_new (NULL);
    GtkTextTag *bold = gtk_text_buffer_create_tag (mb, NULL, "weight", PANGO_WEIGHT_BOLD, NULL);
    GtkTextIter s, e;
    gtk_text_buffer_set_text (mb, "some text", -1);
    CHECK (gtk_text_buffer_get_modified (mb));
    gtk_text_buffer_set_modified (mb, FALSE);
    gtk_text_buffer_get_bounds (mb, &s, &e);
    gtk_text_buffer_apply_tag (mb, bold, &s, &e);
    gtk_text_buffer_remove_tag (mb, bold, &s, &e);
    CHECK (!gtk_text_buffer_get_modified (mb));
    gtk_text_buffer_insert (mb, &e, "!", -1);
    CHECK (gtk_text_buffer_get_modified (mb));
    g_object_unref (mb);
  }

  printf ("ok\n");
  return 0;
}
