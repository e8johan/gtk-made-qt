/*
 * GTK 3 menus built from a GMenuModel (as Mousepad uses them): real
 * GtkMenuItems in model order, separators before sections, submenus,
 * items following items-changed, hidden-when, and the item's state and
 * sensitivity following its action through the menu's attach widget.
 */
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf (stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); exit (1); } } while (0)

static int activated, detached;
static void on_detach (GtkWidget *w, GtkMenu *m) { detached++; }
static void on_activate (GSimpleAction *a, GVariant *p, gpointer d) { activated++; }

static int n_children (GtkWidget *shell)
{
  GList *l = gtk_container_get_children (GTK_CONTAINER (shell));
  int n = g_list_length (l);
  g_list_free (l);
  return n;
}

static GtkWidget *nth (GtkWidget *shell, int i)
{
  GList *l = gtk_container_get_children (GTK_CONTAINER (shell));
  GtkWidget *w = g_list_nth_data (l, i);
  g_list_free (l);
  return w;
}

static const char *label_of (GtkWidget *item) { return gtk_menu_item_get_label (GTK_MENU_ITEM (item)); }

int main (int argc, char **argv)
{
  gtk_init (&argc, &argv);

  GtkWidget *win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  GSimpleActionGroup *grp = g_simple_action_group_new ();
  GSimpleAction *open = g_simple_action_new ("open", NULL);
  g_signal_connect (open, "activate", G_CALLBACK (on_activate), NULL);
  GSimpleAction *wrap = g_simple_action_new_stateful ("wrap", NULL, g_variant_new_boolean (FALSE));
  GSimpleAction *hidden = g_simple_action_new ("hideme", NULL);
  g_action_map_add_action (G_ACTION_MAP (grp), G_ACTION (open));
  g_action_map_add_action (G_ACTION_MAP (grp), G_ACTION (wrap));
  g_action_map_add_action (G_ACTION_MAP (grp), G_ACTION (hidden));
  gtk_widget_insert_action_group (win, "win", G_ACTION_GROUP (grp));

  /* [Open] | [Wrap, Recent >] | [hide me]   (sections) */
  GMenu *menu = g_menu_new ();
  GMenu *s1 = g_menu_new (), *s2 = g_menu_new (), *s3 = g_menu_new (), *recent = g_menu_new ();
  g_menu_append (s1, "_Open", "win.open");
  g_menu_append (s2, "_Wrap", "win.wrap");
  g_menu_append_submenu (s2, "_Recent", G_MENU_MODEL (recent));
  GMenuItem *hi = g_menu_item_new ("Hide me", "win.hideme");
  g_menu_item_set_attribute (hi, "hidden-when", "s", "action-disabled");
  g_menu_append_item (s3, hi);
  g_menu_append_section (menu, NULL, G_MENU_MODEL (s1));
  g_menu_append_section (menu, NULL, G_MENU_MODEL (s2));
  g_menu_append_section (menu, NULL, G_MENU_MODEL (s3));

  GtkWidget *m = gtk_menu_new_from_model (G_MENU_MODEL (menu));
  gtk_menu_attach_to_widget (GTK_MENU (m), win, NULL);

  /* Open, sep, Wrap, Recent, sep, Hide me */
  CHECK (n_children (m) == 6);
  CHECK (!strcmp (label_of (nth (m, 0)), "_Open"));
  CHECK (GTK_IS_SEPARATOR_MENU_ITEM (nth (m, 1)));
  CHECK (!strcmp (label_of (nth (m, 2)), "_Wrap"));
  GtkWidget *rec = gtk_menu_item_get_submenu (GTK_MENU_ITEM (nth (m, 3)));
  CHECK (GTK_IS_MENU (rec));
  CHECK (n_children (rec) == 0);
  CHECK (GTK_IS_SEPARATOR_MENU_ITEM (nth (m, 4)));

  /* the submenu follows its model */
  g_menu_append (recent, "a.txt", "win.open");
  g_menu_append (recent, "b.txt", "win.open");
  CHECK (n_children (rec) == 2);
  CHECK (!strcmp (label_of (nth (rec, 1)), "b.txt"));
  g_menu_remove_all (recent);
  CHECK (n_children (rec) == 0);

  /* a section that empties loses its separator */
  g_menu_remove_all (s1);
  CHECK (n_children (m) == 4);       /* Wrap, Recent, sep, Hide me */
  CHECK (!strcmp (label_of (nth (m, 0)), "_Wrap"));
  g_menu_insert (s1, 0, "_Open", "win.open");
  CHECK (n_children (m) == 6);
  CHECK (!strcmp (label_of (nth (m, 0)), "_Open"));

  /* activating an item runs its action */
  gtk_menu_item_activate (GTK_MENU_ITEM (nth (m, 0)));
  CHECK (activated == 1);

  /* hidden-when=action-disabled: no widget while the action is disabled */
  g_simple_action_set_enabled (hidden, FALSE);
  gtk_widget_show (m);               /* the menu checks again when it opens */
  gtk_widget_hide (m);
  CHECK (n_children (m) == 4);       /* Open, sep, Wrap, Recent */

  /* sensitivity follows the action */
  g_simple_action_set_enabled (open, FALSE);
  CHECK (!gtk_widget_get_sensitive (nth (m, 0)));
  g_simple_action_set_enabled (open, TRUE);
  CHECK (gtk_widget_get_sensitive (nth (m, 0)));

  /* a menubar has no separators */
  GtkWidget *bar = gtk_menu_bar_new_from_model (G_MENU_MODEL (menu));
  CHECK (n_children (bar) == 4);     /* not in the window: "Hide me" has no action to hide it */
  gtk_container_add (GTK_CONTAINER (win), bar);
  CHECK (n_children (bar) == 3);     /* Open, Wrap, Recent */

  /* an attached menu belongs to its attach widget: detaching calls the
   * detacher and drops the menu (GIMP frees its tool menus this way) */
  {
    GtkWidget *pm = gtk_menu_new ();
    GtkWidget *it = gtk_menu_item_new_with_label ("x");
    gtk_menu_shell_append (GTK_MENU_SHELL (pm), it);
    gpointer gone = pm, item_gone = it;
    g_object_add_weak_pointer (G_OBJECT (pm), &gone);
    g_object_add_weak_pointer (G_OBJECT (it), &item_gone);
    gtk_menu_attach_to_widget (GTK_MENU (pm), win, on_detach);
    CHECK (gtk_menu_get_attach_widget (GTK_MENU (pm)) == win);
    CHECK (!g_object_is_floating (pm));
    gtk_menu_detach (GTK_MENU (pm));
    CHECK (detached == 1);
    CHECK (gone == NULL);
    CHECK (item_gone == NULL);
  }

  printf ("gtk3menu: ok\n");
  return 0;
}
