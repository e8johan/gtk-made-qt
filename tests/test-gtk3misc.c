/*
 * GTK 3 pieces Transmission uses, headless: built-in icons in the icon
 * theme (GtkIconInfo), tooltips from "query-tooltip" and a tree view's
 * tooltip column, the tree view's type-ahead search with the program's
 * equal function, combo box row separators, a file chooser button's
 * "selection-changed" after gtk_file_chooser_set_filename, action
 * sensitivity on tool items, and a message dialog sized to its text.
 */
#include <gtk/gtk.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { fprintf (stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); exit (1); } } while (0)

static int queries, selection_changes, searches;

/* a selection "changed" handler sees a consistent model: every selected
 * row has its value set (GIMP reads each row's renderer there) */
static int sel_changed;
static void on_sel_changed (GtkTreeSelection *sel, gpointer d)
{
  GtkTreeModel *m;
  GList *rows = gtk_tree_selection_get_selected_rows (sel, &m);
  for (GList *l = rows; l; l = l->next) {
    GtkTreeIter it;
    gchar *s = NULL;
    CHECK (gtk_tree_model_get_iter (m, &it, l->data));
    gtk_tree_model_get (m, &it, 0, &s, -1);
    CHECK (s != NULL);   /* not a row being inserted (still empty) */
    g_free (s);
  }
  g_list_free_full (rows, (GDestroyNotify) gtk_tree_path_free);
  sel_changed++;
}

static gboolean on_query (GtkWidget *w, gint x, gint y, gboolean kb, GtkTooltip *tip, gpointer d)
{
  queries++;
  gtk_tooltip_set_markup (tip, "<b>hello</b>");
  return TRUE;
}

static gboolean is_sep (GtkTreeModel *m, GtkTreeIter *it, gpointer d)
{
  gchar *s;
  gtk_tree_model_get (m, it, 0, &s, -1);
  gboolean sep = s && !strcmp (s, "-");
  g_free (s);
  return sep;
}

/* FALSE: the row matches; here: the key is a suffix of the text */
static gboolean suffix_equal (GtkTreeModel *m, gint col, const gchar *key, GtkTreeIter *it, gpointer d)
{
  gchar *s;
  searches++;
  gtk_tree_model_get (m, it, col, &s, -1);
  gboolean match = s && g_str_has_suffix (s, key);
  g_free (s);
  return !match;
}

static void on_selection_changed (GtkFileChooser *c, gpointer d) { selection_changes++; }

static void send_key (GtkWidget *w, guint keyval, const char *text)
{
  GdkEvent *e = gdk_event_new (GDK_KEY_PRESS);
  e->key.window = gtk_widget_get_window (w);
  e->key.keyval = keyval;
  e->key.string = g_strdup (text);
  e->key.length = strlen (text);
  gtk_widget_event (w, e);
  gdk_event_free (e);
}

static void on_response (GtkDialog *d, int r, gpointer data) { (void) d; *(int *) data = r; }

int main (int argc, char **argv)
{
  gtk_init (&argc, &argv);

  /* ---------- the icon theme ---------- */
  GtkIconTheme *theme = gtk_icon_theme_get_default ();
  CHECK (GTK_IS_ICON_THEME (theme));
  CHECK (!gtk_icon_theme_has_icon (theme, "gtkqt-test-turtle"));
  GdkPixbuf *px = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, 24, 24);
  gdk_pixbuf_fill (px, 0x00ff00ff);
  gtk_icon_theme_add_builtin_icon ("gtkqt-test-turtle", 24, px);
  CHECK (gtk_icon_theme_has_icon (theme, "gtkqt-test-turtle"));
  GtkIconInfo *info = gtk_icon_theme_lookup_icon (theme, "gtkqt-test-turtle", 24, GTK_ICON_LOOKUP_USE_BUILTIN);
  CHECK (info && gtk_icon_info_get_filename (info) == NULL);   /* built in */
  GdkPixbuf *loaded = gtk_icon_info_load_icon (info, NULL);
  CHECK (loaded && gdk_pixbuf_get_width (loaded) == 24);
  g_object_unref (loaded);
  g_object_unref (info);
  const char *names[] = { "gtkqt-no-such-icon", "gtkqt-test-turtle", NULL };
  info = gtk_icon_theme_choose_icon (theme, names, 16, 0);
  CHECK (info);
  g_object_unref (info);
  CHECK (!gtk_icon_theme_lookup_icon (theme, "gtkqt-no-such-icon", 16, 0));
  /* widgets naming the icon get it */
  GtkWidget *img = gtk_image_new_from_icon_name ("gtkqt-test-turtle", GTK_ICON_SIZE_BUTTON);
  CHECK (gtk_image_get_storage_type (GTK_IMAGE (img)) == GTK_IMAGE_ICON_NAME);

  GtkWidget *win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 4);
  gtk_container_add (GTK_CONTAINER (win), box);

  /* ---------- tooltips ---------- */
  GtkWidget *label = gtk_label_new ("tip me");
  gtk_widget_set_has_tooltip (label, TRUE);
  CHECK (gtk_widget_get_has_tooltip (label));
  g_signal_connect (label, "query-tooltip", G_CALLBACK (on_query), NULL);
  gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);

  /* ---------- a tree view: tooltip column, search ---------- */
  GtkListStore *ls = gtk_list_store_new (2, G_TYPE_STRING, G_TYPE_STRING);
  const char *rows[] = { "apple", "banana", "cherry", "grape" };
  for (int i = 0; i < 4; i++) gtk_list_store_insert_with_values (ls, NULL, -1, 0, rows[i], 1, "<i>fruit</i>", -1);
  GtkWidget *view = gtk_tree_view_new_with_model (GTK_TREE_MODEL (ls));
  gtk_tree_view_insert_column_with_attributes (GTK_TREE_VIEW (view), -1, "fruit", gtk_cell_renderer_text_new (), "text", 0, NULL);
  CHECK (gtk_tree_view_get_search_column (GTK_TREE_VIEW (view)) == 0);   /* the first text column */
  gtk_tree_view_set_tooltip_column (GTK_TREE_VIEW (view), 1);
  CHECK (gtk_widget_get_has_tooltip (view) && gtk_tree_view_get_tooltip_column (GTK_TREE_VIEW (view)) == 1);
  gtk_box_pack_start (GTK_BOX (box), view, TRUE, TRUE, 0);

  /* ---------- a combo box with a separator row ---------- */
  GtkListStore *cs = gtk_list_store_new (1, G_TYPE_STRING);
  gtk_list_store_insert_with_values (cs, NULL, -1, 0, "one", -1);
  gtk_list_store_insert_with_values (cs, NULL, -1, 0, "-", -1);
  gtk_list_store_insert_with_values (cs, NULL, -1, 0, "two", -1);
  GtkWidget *combo = gtk_combo_box_new_with_model (GTK_TREE_MODEL (cs));
  GtkCellRenderer *cr = gtk_cell_renderer_text_new ();
  gtk_cell_layout_pack_start (GTK_CELL_LAYOUT (combo), cr, TRUE);
  gtk_cell_layout_set_attributes (GTK_CELL_LAYOUT (combo), cr, "text", 0, NULL);
  gtk_combo_box_set_row_separator_func (GTK_COMBO_BOX (combo), is_sep, NULL, NULL);
  GList *cells = gtk_cell_layout_get_cells (GTK_CELL_LAYOUT (combo));
  CHECK (g_list_length (cells) == 1 && cells->data == cr);
  g_list_free (cells);
  gtk_box_pack_start (GTK_BOX (box), combo, FALSE, FALSE, 0);

  /* ---------- a file chooser button set by the program ---------- */
  GtkWidget *fcb = gtk_file_chooser_button_new ("pick", GTK_FILE_CHOOSER_ACTION_OPEN);
  g_signal_connect (fcb, "selection-changed", G_CALLBACK (on_selection_changed), NULL);
  gtk_file_chooser_set_filename (GTK_FILE_CHOOSER (fcb), "/etc/hostname");
  gtk_box_pack_start (GTK_BOX (box), fcb, FALSE, FALSE, 0);

  /* ---------- actions on tool items ---------- */
  GtkActionGroup *ag = gtk_action_group_new ("g");
  GtkActionEntry entries[] = { { "go", "media-playback-start", "_Go", NULL, "Go!", NULL } };
  gtk_action_group_add_actions (ag, entries, 1, NULL);
  GtkUIManager *ui = gtk_ui_manager_new ();
  gtk_ui_manager_insert_action_group (ui, ag, 0);
  CHECK (gtk_ui_manager_add_ui_from_string (ui, "<ui><toolbar name='tb'><toolitem action='go'/></toolbar></ui>", -1, NULL));
  CHECK (g_list_length (gtk_ui_manager_get_action_groups (ui)) == 1);
  GtkWidget *tb = gtk_ui_manager_get_widget (ui, "/tb");
  GtkWidget *item = gtk_ui_manager_get_widget (ui, "/tb/go");
  CHECK (tb && item);
  gtk_box_pack_start (GTK_BOX (box), tb, FALSE, FALSE, 0);
  GtkAction *go = gtk_action_group_get_action (ag, "go");
  g_object_set (go, "sensitive", FALSE, "is-important", TRUE, NULL);
  CHECK (!gtk_widget_get_sensitive (item));
  CHECK (gtk_tool_item_get_is_important (GTK_TOOL_ITEM (item)));
  gtk_action_set_sensitive (go, TRUE);
  CHECK (gtk_widget_get_sensitive (item));
  GList *acts = gtk_action_group_list_actions (ag);
  CHECK (g_list_length (acts) == 1);
  g_list_free (acts);

  gtk_widget_show_all (win);
  while (gtk_events_pending ()) gtk_main_iteration ();
  CHECK (selection_changes >= 1);   /* from the main loop, as GTK does */

  /* type-ahead with the program's function: "rry" finds cherry */
  gtk_tree_view_set_search_equal_func (GTK_TREE_VIEW (view), suffix_equal, NULL, NULL);
  gtk_widget_grab_focus (view);
  send_key (view, GDK_KEY_r, "r");
  send_key (view, GDK_KEY_r, "r");
  send_key (view, GDK_KEY_y, "y");
  GtkTreePath *cursor = NULL;
  gtk_tree_view_get_cursor (GTK_TREE_VIEW (view), &cursor, NULL);
  CHECK (searches > 0);
  CHECK (cursor && gtk_tree_path_get_indices (cursor)[0] == 2);
  gtk_tree_path_free (cursor);

  /* tooltip context: the row under a point */
  GtkTreeModel *m;
  GtkTreePath *p;
  GtkTreeIter it;
  GdkRectangle r;
  GtkTreePath *p1 = gtk_tree_path_new_from_indices (1, -1);
  gtk_tree_view_get_cell_area (GTK_TREE_VIEW (view), p1, NULL, &r);
  gtk_tree_path_free (p1);
  gint wx, wy;
  gtk_tree_view_convert_bin_window_to_widget_coords (GTK_TREE_VIEW (view), 5, r.y + r.height / 2, &wx, &wy);
  CHECK (gtk_tree_view_get_tooltip_context (GTK_TREE_VIEW (view), &wx, &wy, FALSE, &m, &p, &it));
  CHECK (gtk_tree_path_get_indices (p)[0] == 1);
  gchar *name;
  gtk_tree_model_get (m, &it, 0, &name, -1);
  CHECK (!strcmp (name, "banana"));
  g_free (name);
  gtk_tree_path_free (p);

  /* GTK 3 colours from the style context */
  GdkRGBA fg, sel;
  gtk_style_context_get_color (gtk_widget_get_style_context (label), GTK_STATE_FLAG_NORMAL, &fg);
  gtk_style_context_get_color (gtk_widget_get_style_context (label), GTK_STATE_FLAG_SELECTED, &sel);
  CHECK (fg.alpha > 0 && (fg.red != sel.red || fg.green != sel.green || fg.blue != sel.blue));

  /* ---------- a message dialog as wide as about 50 characters ---------- */
  GtkWidget *md = gtk_message_dialog_new (GTK_WINDOW (win), 0, GTK_MESSAGE_OTHER, GTK_BUTTONS_NONE, "%s",
    "This is a fairly long message that GTK would wrap at about fifty characters, three lines or so in all.");
  gtk_dialog_add_button (GTK_DIALOG (md), "_OK", GTK_RESPONSE_OK);
  gtk_widget_show (md);
  while (gtk_events_pending ()) gtk_main_iteration ();
  GtkWidget *msg = GTK_MESSAGE_DIALOG (md)->label;
  GtkAllocation a;
  gtk_widget_get_allocation (msg, &a);
  CHECK (a.width > 300);   /* not squeezed to the dialog's minimum */
  int lw, lh;
  gtk_widget_get_size_request (msg, &lw, &lh);
  CHECK (lh > 0 && a.height >= lh);   /* all lines fit */
  gtk_widget_destroy (md);

  /* ---------- a dialog that keeps itself on delete (GimpDialog) still
   * answers Escape's "close" with a DELETE_EVENT response ---------- */
  GtkWidget *kd = gtk_dialog_new_with_buttons ("keep", GTK_WINDOW (win), 0, "_Cancel", GTK_RESPONSE_CANCEL, NULL);
  int last_response = 0;
  g_signal_connect (kd, "response", G_CALLBACK (on_response), &last_response);
  g_signal_connect (kd, "delete-event", G_CALLBACK (gtk_true), NULL);
  GtkWidget *kd_alive = kd;
  g_object_add_weak_pointer (G_OBJECT (kd), (gpointer *) &kd_alive);
  gtk_widget_show (kd);
  while (gtk_events_pending ()) gtk_main_iteration ();
  g_signal_emit_by_name (kd, "close");
  while (gtk_events_pending ()) gtk_main_iteration ();
  CHECK (last_response == GTK_RESPONSE_DELETE_EVENT);
  CHECK (kd_alive != NULL);   /* the handler kept it */

  /* ---------- GTK_POLICY_NEVER: as wide as the content ---------- */
  GtkWidget *sw = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  GtkWidget *wide = gtk_label_new ("A label that is much wider than the minimum of a scrolled window");
  gtk_container_add (GTK_CONTAINER (sw), wide);
  gtk_box_pack_start (GTK_BOX (gtk_dialog_get_content_area (GTK_DIALOG (kd))), sw, TRUE, TRUE, 0);
  gtk_widget_show_all (kd);
  while (gtk_events_pending ()) gtk_main_iteration ();
  GtkAllocation sa, la;
  gtk_widget_get_allocation (sw, &sa);
  gtk_widget_get_allocation (wide, &la);
  CHECK (la.width > 200 && sa.width >= la.width);
  /* ---------- a button holding only an image is as narrow as GTK's ---------- */
  GtkWidget *ib = gtk_button_new ();
  GtkWidget *ii = gtk_image_new_from_icon_name ("go-previous", GTK_ICON_SIZE_MENU);
  gtk_image_set_pixel_size (GTK_IMAGE (ii), 12);
  gtk_container_add (GTK_CONTAINER (ib), ii);
  gtk_box_pack_start (GTK_BOX (gtk_dialog_get_content_area (GTK_DIALOG (kd))), ib, FALSE, FALSE, 0);
  gtk_widget_show_all (kd);
  while (gtk_events_pending ()) gtk_main_iteration ();
  GtkRequisition ibr;
  gtk_widget_get_preferred_size (ib, NULL, &ibr);
  CHECK (ibr.width > 0 && ibr.width <= 36);   /* GTK: 16px minimum, 8px padding a side, border */

  /* ---------- GTK_POLICY_EXTERNAL / NEVER: as wide as nothing, as tall as the child ---------- */
  GtkWidget *esw = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (esw), GTK_POLICY_EXTERNAL, GTK_POLICY_NEVER);
  GtkWidget *el = gtk_label_new ("Background-2 ([Untitled])");
  gtk_container_add (GTK_CONTAINER (esw), el);
  gtk_box_pack_start (GTK_BOX (gtk_dialog_get_content_area (GTK_DIALOG (kd))), esw, FALSE, FALSE, 0);
  gtk_widget_show_all (kd);
  while (gtk_events_pending ()) gtk_main_iteration ();
  GtkRequisition esm, elm;
  gtk_widget_get_preferred_size (esw, &esm, NULL);
  gtk_widget_get_preferred_size (el, &elm, NULL);
  CHECK (esm.width <= 4 && esm.height >= elm.height && esm.height <= elm.height + 4);
  GtkPolicyType hp, vp;
  gtk_scrolled_window_get_policy (GTK_SCROLLED_WINDOW (esw), &hp, &vp);
  CHECK (hp == GTK_POLICY_EXTERNAL && vp == GTK_POLICY_NEVER);
  CHECK (gtk_scrolled_window_get_shadow_type (GTK_SCROLLED_WINDOW (esw)) == GTK_SHADOW_NONE);

  gtk_widget_destroy (kd);
  CHECK (kd_alive == NULL);

  /* ---------- a theme object of its own keeps its theme to itself ---------- */
  {
    gchar *root = g_dir_make_tmp ("gtkqt-icons-XXXXXX", NULL);
    gchar *dir = g_build_filename (root, "ProbeTheme", "16x16", "apps", NULL);
    g_mkdir_with_parents (dir, 0755);
    gchar *index = g_build_filename (root, "ProbeTheme", "index.theme", NULL);
    CHECK (g_file_set_contents (index, "[Icon Theme]\nName=ProbeTheme\nDirectories=16x16/apps\n\n[16x16/apps]\nSize=16\nType=Fixed\n", -1, NULL));
    GdkPixbuf *px = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, 16, 16);
    gdk_pixbuf_fill (px, 0xff0000ff);
    gchar *png = g_build_filename (dir, "gtkqt-probe-only.png", NULL);
    CHECK (gdk_pixbuf_save (px, png, "png", NULL, NULL));
    /* PNG text chunks come back as tEXt:: options (thumbnails: GIMP checks
     * Thumb::URI before it shows one) */
    {
      gchar *tpng = g_build_filename (dir, "gtkqt-text.png", NULL);
      CHECK (gdk_pixbuf_save (px, tpng, "png", NULL, "tEXt::Thumb::URI", "file:///x.png", NULL));
      GdkPixbuf *back = gdk_pixbuf_new_from_file (tpng, NULL);
      CHECK (back && g_strcmp0 (gdk_pixbuf_get_option (back, "tEXt::Thumb::URI"), "file:///x.png") == 0);
      g_object_unref (back);
      g_unlink (tpng);
      g_free (tpng);
    }
    GtkIconTheme *own = gtk_icon_theme_new ();
    const gchar *paths[] = { root, NULL };
    gtk_icon_theme_set_search_path (own, paths, 1);
    gtk_icon_theme_set_custom_theme (own, "ProbeTheme");
    CHECK (gtk_icon_theme_has_icon (own, "gtkqt-probe-only"));
    CHECK (!gtk_icon_theme_has_icon (gtk_icon_theme_get_default (), "gtkqt-probe-only"));
    GdkPixbuf *loaded = gtk_icon_theme_load_icon (own, "gtkqt-probe-only", 16, 0, NULL);
    CHECK (loaded && gdk_pixbuf_get_width (loaded) == 16);
    g_object_unref (loaded);
    CHECK (gtk_icon_theme_has_icon (gtk_icon_theme_get_default (), "gtkqt-test-turtle"));   /* still the program's */
    g_object_unref (own);
    g_object_unref (px);
    g_unlink (png); g_unlink (index);
    g_free (png); g_free (index); g_free (dir); g_free (root);
  }

  /* ---------- the selection follows inserted rows silently; a removed
   * selected row says "changed" once it is gone ---------- */
  {
    GtkListStore *ls = gtk_list_store_new (1, G_TYPE_STRING);
    GtkTreeIter it;
    for (int i = 0; i < 4; i++) gtk_list_store_insert_with_values (ls, NULL, -1, 0, "row", -1);
    GtkWidget *win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
    GtkWidget *tv = gtk_tree_view_new_with_model (GTK_TREE_MODEL (ls));
    gtk_tree_view_append_column (GTK_TREE_VIEW (tv), gtk_tree_view_column_new_with_attributes ("c", gtk_cell_renderer_text_new (), "text", 0, NULL));
    gtk_container_add (GTK_CONTAINER (win), tv);
    gtk_widget_show_all (win);
    GtkTreeSelection *sel = gtk_tree_view_get_selection (GTK_TREE_VIEW (tv));
    gtk_tree_selection_set_mode (sel, GTK_SELECTION_MULTIPLE);
    gtk_tree_selection_select_all (sel);
    g_signal_connect (sel, "changed", G_CALLBACK (on_sel_changed), NULL);
    sel_changed = 0;
    gtk_list_store_insert (ls, &it, 1);   /* inside the selected range, still empty */
    CHECK (sel_changed == 0);
    gtk_list_store_set (ls, &it, 0, "new", -1);
    gtk_tree_model_iter_nth_child (GTK_TREE_MODEL (ls), &it, NULL, 2);
    gtk_list_store_remove (ls, &it);      /* a selected row */
    CHECK (sel_changed >= 1);
    gtk_widget_destroy (win);
    g_object_unref (ls);
  }

  /* ---------- accelerator labels as GTK writes them ---------- */
  {
    struct { guint key; GdkModifierType mods; const char *want; } acc[] = {
      { GDK_KEY_c, GDK_SHIFT_MASK | GDK_CONTROL_MASK, "Shift+Ctrl+C" },
      { GDK_KEY_v, GDK_CONTROL_MASK | GDK_MOD1_MASK, "Ctrl+Alt+V" },
      { GDK_KEY_Delete, 0, "Delete" },
      { GDK_KEY_Page_Up, GDK_CONTROL_MASK, "Ctrl+Page Up" },
      { GDK_KEY_comma, GDK_CONTROL_MASK, "Ctrl+," },
      { GDK_KEY_space, 0, "Space" },
      { GDK_KEY_F1, 0, "F1" },
    };
    for (guint i = 0; i < G_N_ELEMENTS (acc); i++) {
      gchar *l = gtk_accelerator_get_label (acc[i].key, acc[i].mods);
      if (strcmp (l, acc[i].want)) fprintf (stderr, "accel label %s, want %s\n", l, acc[i].want);
      CHECK (!strcmp (l, acc[i].want));
      g_free (l);
    }
  }

  /* ---------- only letters change case: keypad keys stay themselves ---------- */
  CHECK (gdk_keyval_to_lower (GDK_KEY_KP_Enter) == GDK_KEY_KP_Enter);
  CHECK (gdk_keyval_to_lower (GDK_KEY_KP_1) == GDK_KEY_KP_1);
  CHECK (gdk_keyval_to_lower (GDK_KEY_KP_Space) == GDK_KEY_KP_Space);
  CHECK (gdk_keyval_to_lower (GDK_KEY_A) == GDK_KEY_a && gdk_keyval_to_upper (GDK_KEY_odiaeresis) == GDK_KEY_Odiaeresis);

  CHECK (queries == 0);   /* only when a tooltip is due */
  gtk_widget_destroy (win);
  printf ("gtk3misc: all checks passed\n");
  return 0;
}
