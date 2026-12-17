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

  printf ("ok\n");
  return 0;
}
