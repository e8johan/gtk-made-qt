/* GTK 2 class hooks programs fill in: a container class's own child
 * properties (set_child_property / get_child_property, child-notify held
 * back while frozen), the widget's modifier style (GtkRcStyle), the
 * scale button's value_changed, show_all through the class, the option
 * menu's public menu field and the link button URI hook. */
#include <gtk/gtk.h>
#include <stdio.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf (stderr, "%s:%d: FAILED: %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

/* a box with a "weight" child property of its own */
typedef struct { GtkVBox parent; } MyBox;
typedef struct { GtkVBoxClass parent_class; } MyBoxClass;
G_DEFINE_TYPE (MyBox, my_box, GTK_TYPE_VBOX)
enum { CHILD_PROP_0, CHILD_PROP_WEIGHT };
static void my_box_set_child_property (GtkContainer *c, GtkWidget *child, guint id, const GValue *v, GParamSpec *ps)
{
  (void) c; (void) ps;
  if (id == CHILD_PROP_WEIGHT) g_object_set_data (G_OBJECT (child), "weight", GINT_TO_POINTER (g_value_get_int (v)));
}
static void my_box_get_child_property (GtkContainer *c, GtkWidget *child, guint id, GValue *v, GParamSpec *ps)
{
  (void) c; (void) ps;
  if (id == CHILD_PROP_WEIGHT) g_value_set_int (v, GPOINTER_TO_INT (g_object_get_data (G_OBJECT (child), "weight")));
}
static int show_all_calls;
static void my_box_show_all (GtkWidget *w)
{
  show_all_calls++;
  gtk_widget_show (w);   /* only itself, not its children */
}
static void my_box_class_init (MyBoxClass *k)
{
  GtkContainerClass *cc = GTK_CONTAINER_CLASS (k);
  cc->set_child_property = my_box_set_child_property;
  cc->get_child_property = my_box_get_child_property;
  GTK_WIDGET_CLASS (k)->show_all = my_box_show_all;
  gtk_container_class_install_child_property (cc, CHILD_PROP_WEIGHT,
      g_param_spec_int ("weight", "Weight", "", 0, 100, 0, G_PARAM_READWRITE));
}
static void my_box_init (MyBox *b) { (void) b; }

static int notifies;
static void child_notify_cb (GtkWidget *w, GParamSpec *ps, gpointer d)
{
  (void) w; (void) d;
  if (!strcmp (ps->name, "weight")) notifies++;
}

/* value_changed class closure of a scale button subclass */
typedef struct { GtkScaleButton parent; } MyScale;
typedef struct { GtkScaleButtonClass parent_class; } MyScaleClass;
G_DEFINE_TYPE (MyScale, my_scale, GTK_TYPE_SCALE_BUTTON)
static double last_value = -1;
static void my_scale_value_changed (GtkScaleButton *b, gdouble v) { (void) b; last_value = v; }
static void my_scale_class_init (MyScaleClass *k) { GTK_SCALE_BUTTON_CLASS (k)->value_changed = my_scale_value_changed; }
static void my_scale_init (MyScale *s) { (void) s; }

static char *hooked_uri;
static void uri_hook (GtkLinkButton *b, const gchar *link, gpointer d)
{
  (void) b; (void) d;
  g_free (hooked_uri);
  hooked_uri = g_strdup (link);
}

int main (int argc, char **argv)
{
  gtk_init (&argc, &argv);

  /* child properties */
  GtkWidget *box = g_object_new (my_box_get_type (), NULL);
  GtkWidget *label = gtk_label_new ("x");
  g_signal_connect (label, "child-notify", G_CALLBACK (child_notify_cb), NULL);
  gtk_container_add_with_properties (GTK_CONTAINER (box), label, "weight", 7, "expand", FALSE, NULL);
  int weight = 0;
  gboolean expand = TRUE;
  gtk_container_child_get (GTK_CONTAINER (box), label, "weight", &weight, "expand", &expand, NULL);
  CHECK (weight == 7);
  CHECK (!expand);
  CHECK (notifies == 1);
  gtk_widget_freeze_child_notify (label);
  gtk_container_child_set (GTK_CONTAINER (box), label, "weight", 9, NULL);
  gtk_container_child_set (GTK_CONTAINER (box), label, "weight", 10, NULL);
  CHECK (notifies == 1);
  gtk_widget_thaw_child_notify (label);
  CHECK (notifies == 2);   /* once, after the thaw */
  GValue v = G_VALUE_INIT;
  g_value_init (&v, G_TYPE_INT);
  gtk_container_child_get_property (GTK_CONTAINER (box), label, "weight", &v);
  CHECK (g_value_get_int (&v) == 10);
  g_value_set_int (&v, 3);
  gtk_container_child_set_property (GTK_CONTAINER (box), label, "weight", &v);
  CHECK (GPOINTER_TO_INT (g_object_get_data (G_OBJECT (label), "weight")) == 3);
  CHECK (gtk_container_class_find_child_property (G_OBJECT_GET_CLASS (box), "weight") != NULL);
  CHECK (gtk_container_class_find_child_property (G_OBJECT_GET_CLASS (box), "nonesuch") == NULL);
  guint n = 0;
  GParamSpec **list = gtk_container_class_list_child_properties (G_OBJECT_GET_CLASS (box), &n);
  CHECK (n >= 1);
  g_free (list);

  /* show_all through the class */
  GtkWidget *win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  gtk_container_add (GTK_CONTAINER (win), box);
  gtk_widget_show_all (win);
  CHECK (show_all_calls == 1);
  CHECK (gtk_widget_get_visible (box));
  CHECK (!gtk_widget_get_visible (label));

  /* the modifier style */
  GtkWidget *entry = gtk_entry_new ();
  gtk_container_add (GTK_CONTAINER (box), entry);
  GtkRcStyle *rc = gtk_widget_get_modifier_style (entry);
  CHECK (GTK_IS_RC_STYLE (rc));
  CHECK (rc == gtk_widget_get_modifier_style (entry));
  CHECK (rc->font_desc == NULL);
  rc->font_desc = pango_font_description_from_string ("Sans Italic 14");
  gtk_widget_modify_style (entry, rc);
  CHECK (entry->style->font_desc != NULL);
  CHECK (pango_font_description_get_style (entry->style->font_desc) == PANGO_STYLE_ITALIC);
  CHECK (pango_font_description_get_size (entry->style->font_desc) == 14 * PANGO_SCALE);
  GdkColor red = { 0, 0xffff, 0, 0 };
  gtk_widget_modify_base (entry, GTK_STATE_NORMAL, &red);
  CHECK (rc->color_flags[GTK_STATE_NORMAL] & GTK_RC_BASE);
  CHECK (rc->base[GTK_STATE_NORMAL].red == 0xffff);
  GtkRcStyle *copy = gtk_rc_style_copy (rc);
  CHECK (copy->font_desc && pango_font_description_equal (copy->font_desc, rc->font_desc));
  g_object_unref (copy);
  /* a fresh style replaces the settings (GTK keeps a copy; the old one goes) */
  GtkRcStyle *other = gtk_rc_style_new ();
  other->color_flags[GTK_STATE_NORMAL] = GTK_RC_TEXT;
  other->text[GTK_STATE_NORMAL] = red;
  gtk_widget_modify_style (entry, other);
  CHECK (gtk_widget_get_modifier_style (entry) != other);
  CHECK (entry->style->text[GTK_STATE_NORMAL].red == 0xffff);
  CHECK (gtk_widget_get_modifier_style (entry)->font_desc == NULL);
  g_object_unref (other);

  /* the scale button's class closure */
  GtkWidget *scale = g_object_new (my_scale_get_type (), NULL);
  gtk_scale_button_set_adjustment (GTK_SCALE_BUTTON (scale), GTK_ADJUSTMENT (gtk_adjustment_new (0, 0, 10, 1, 1, 0)));
  gtk_scale_button_set_value (GTK_SCALE_BUTTON (scale), 4);
  CHECK (last_value == 4);
  gtk_widget_destroy (scale);

  /* the option menu's public fields */
  GtkWidget *om = gtk_option_menu_new ();
  GtkWidget *menu = gtk_menu_new ();
  GtkWidget *item = gtk_menu_item_new_with_label ("One");
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), gtk_menu_item_new_with_label ("Two"));
  gtk_option_menu_set_menu (GTK_OPTION_MENU (om), menu);
  CHECK (GTK_OPTION_MENU (om)->menu == menu);
  CHECK (g_list_length (GTK_MENU_SHELL (GTK_OPTION_MENU (om)->menu)->children) == 2);
  g_object_ref (menu);
  gtk_option_menu_remove_menu (GTK_OPTION_MENU (om));
  CHECK (GTK_OPTION_MENU (om)->menu == NULL);
  CHECK (G_IS_OBJECT (menu));   /* unreffed, not destroyed */
  g_object_unref (menu);
  gtk_widget_destroy (om);

  /* the link button hook */
  gtk_link_button_set_uri_hook (uri_hook, NULL, NULL);
  GtkWidget *link = gtk_link_button_new ("http://example.org/");
  gtk_container_add (GTK_CONTAINER (box), link);
  gtk_widget_show (link);
  gtk_button_clicked (GTK_BUTTON (link));   /* the hook runs from the clicked class closure */
  CHECK (hooked_uri && !strcmp (hooked_uri, "http://example.org/"));

  gtk_widget_destroy (win);
  printf ("ok\n");
  return 0;
}
