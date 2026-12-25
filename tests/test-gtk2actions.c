/*
 * GtkAction, GtkActionGroup and GtkUIManager as GIMP 2.10 uses them, at the
 * GTK 2 API level: action classes subclassed through their public class
 * structures, proxies following their actions (GtkActivatable), merges into
 * placeholders and their removal, smart separators, menus hidden while
 * empty, accelerators from the accel map, group and manager signals.
 * Run headless.
 */
#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf (stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); return 1; } } while (0)

/* ---------- a program's own action class (GimpAction does this) ---------- */
typedef struct { GtkAction parent; int connected; } MyAction;
typedef struct { GtkActionClass parent_class; } MyActionClass;
G_DEFINE_TYPE (MyAction, my_action, GTK_TYPE_ACTION)
static int class_activations;
static void my_action_init (MyAction *a) { (void) a; }
static void my_action_connect_proxy (GtkAction *action, GtkWidget *proxy)
{
  GTK_ACTION_CLASS (my_action_parent_class)->connect_proxy (action, proxy);
  ((MyAction *) action)->connected++;
  /* what GIMP does here: a tooltip of its own on the proxy */
  gtk_widget_set_tooltip_text (proxy, "own tooltip");
}
static void my_action_activate (GtkAction *action) { (void) action; class_activations++; }
static void my_action_class_init (MyActionClass *klass)
{
  GTK_ACTION_CLASS (klass)->connect_proxy = my_action_connect_proxy;
  GTK_ACTION_CLASS (klass)->activate = my_action_activate;
}

/* a toggle action class with its own toggled */
typedef struct { GtkToggleAction parent; } MyToggle;
typedef struct { GtkToggleActionClass parent_class; } MyToggleClass;
G_DEFINE_TYPE (MyToggle, my_toggle, GTK_TYPE_TOGGLE_ACTION)
static int class_toggles;
static void my_toggle_init (MyToggle *t) { (void) t; }
static void my_toggle_toggled (GtkToggleAction *t) { (void) t; class_toggles++; }
static void my_toggle_class_init (MyToggleClass *klass) { GTK_TOGGLE_ACTION_CLASS (klass)->toggled = my_toggle_toggled; }

/* a UI manager class that loads a description when a path is first asked
 * for (GimpUIManager does this) */
typedef struct { GtkUIManager parent; int loads; } MyManager;
typedef struct { GtkUIManagerClass parent_class; } MyManagerClass;
G_DEFINE_TYPE (MyManager, my_manager, GTK_TYPE_UI_MANAGER)
static void my_manager_init (MyManager *m) { (void) m; }
static GtkWidget *my_manager_get_widget (GtkUIManager *m, const gchar *path)
{
  if (g_str_has_prefix (path, "/lazy-popup") && !((MyManager *) m)->loads++)
    gtk_ui_manager_add_ui_from_string (m, "<ui><popup name='lazy-popup'><menuitem action='Open'/></popup></ui>", -1, NULL);
  return GTK_UI_MANAGER_CLASS (my_manager_parent_class)->get_widget (m, path);
}
static void my_manager_class_init (MyManagerClass *klass) { GTK_UI_MANAGER_CLASS (klass)->get_widget = my_manager_get_widget; }

static int opened, quits, toggled_cb, changed_to = -1, pre, post, group_connects, manager_connects, widgets_added;
static void on_open (GtkAction *a, gpointer data) { (void) a; if (data == (gpointer) 0x1234) opened++; }
static void on_quit (GtkAction *a, gpointer data) { (void) a; (void) data; quits++; }
static void on_toggle (GtkToggleAction *a, gpointer data) { (void) a; (void) data; toggled_cb++; }
static void on_changed (GtkRadioAction *a, GtkRadioAction *current, gpointer data)
{
  (void) a; (void) data;
  changed_to = gtk_radio_action_get_current_value (current);
}

static const GtkActionEntry entries[] = {
  { "FileMenu", NULL, "_File", NULL, NULL, NULL },
  { "ViewMenu", NULL, "_View", NULL, NULL, NULL },
  { "EmptyMenu", NULL, "_Empty", NULL, NULL, NULL },
  { "Open", GTK_STOCK_OPEN, NULL, "<control>o", "Open a file", G_CALLBACK (on_open) },
  { "Quit", NULL, "_Quit", "<control>q", NULL, G_CALLBACK (on_quit) },
  { "Hidden", NULL, "Hidden", NULL, NULL, NULL },
};
static const GtkToggleActionEntry toggles[] = {
  { "Statusbar", NULL, "_Statusbar", NULL, NULL, G_CALLBACK (on_toggle), TRUE },
};
static const GtkRadioActionEntry radios[] = {
  { "Small", NULL, "_Small", NULL, NULL, 1 },
  { "Large", NULL, "_Large", NULL, NULL, 2 },
};

static const char *base_ui =
  "<ui>"
  " <menubar name='MenuBar'>"
  "  <menu action='FileMenu'>"
  "   <separator/>"
  "   <menuitem action='Open'/>"
  "   <placeholder name='Recent'/>"
  "   <separator/>"
  "   <separator/>"
  "   <menuitem action='Quit'/>"
  "  </menu>"
  "  <menu action='ViewMenu'>"
  "   <menuitem action='Statusbar'/>"
  "   <menuitem action='Small'/><menuitem action='Large'/>"
  "  </menu>"
  "  <menu action='EmptyMenu'><menuitem action='Hidden'/></menu>"
  " </menubar>"
  " <toolbar name='ToolBar'><toolitem action='Open'/><separator expand='true'/><toolitem action='Statusbar'/></toolbar>"
  " <accelerator action='Quit'/>"
  "</ui>";

static const char *recent_ui =
  "<ui><menubar name='MenuBar'><menu action='FileMenu'><placeholder name='Recent'>"
  "  <menuitem name='Mine' action='Mine'/>"
  "</placeholder></menu></menubar></ui>";

/* the visible items of a menu, as names ("-" for separators) */
static void visible_names (GtkWidget *menu, GString *out)
{
  GList *children = gtk_container_get_children (GTK_CONTAINER (menu));
  for (GList *l = children; l; l = l->next) {
    GtkWidget *w = l->data;
    if (!gtk_widget_get_visible (w)) continue;
    if (out->len) g_string_append_c (out, ' ');
    g_string_append (out, GTK_IS_SEPARATOR_MENU_ITEM (w) ? "-" : gtk_widget_get_name (w));
  }
  g_list_free (children);
}

static int test_actions (GtkActionGroup *group)
{
  GtkAction *open = gtk_action_group_get_action (group, "Open");
  CHECK (open && strcmp (gtk_action_get_name (open), "Open") == 0);
  /* the stock item's label stands in */
  CHECK (gtk_action_get_label (open) && strcmp (gtk_action_get_label (open), "_Open") == 0);
  CHECK (strcmp (gtk_action_get_accel_path (open), "<Actions>/test/Open") == 0);
  GtkAccelKey key;
  CHECK (gtk_accel_map_lookup_entry ("<Actions>/test/Quit", &key) && key.accel_key == GDK_KEY_q && key.accel_mods == GDK_CONTROL_MASK);
  /* sensitivity follows the group's */
  CHECK (gtk_action_is_sensitive (open));
  gtk_action_group_set_sensitive (group, FALSE);
  CHECK (!gtk_action_is_sensitive (open) && gtk_action_get_sensitive (open));
  gtk_action_activate (open);
  CHECK (opened == 0);
  gtk_action_group_set_sensitive (group, TRUE);
  gtk_action_activate (open);
  CHECK (opened == 1 && pre == 1 && post == 1);
  /* blocked activation */
  gtk_action_block_activate (open);
  gtk_action_activate (open);
  gtk_action_unblock_activate (open);
  CHECK (opened == 1);

  /* toggles: the entry's initial state, the callback on each change */
  GtkToggleAction *sb = GTK_TOGGLE_ACTION (gtk_action_group_get_action (group, "Statusbar"));
  CHECK (gtk_toggle_action_get_active (sb));
  toggled_cb = 0;
  gtk_toggle_action_set_active (sb, FALSE);
  CHECK (!gtk_toggle_action_get_active (sb) && toggled_cb == 1);
  gtk_toggle_action_set_active (sb, FALSE);
  CHECK (toggled_cb == 1);

  /* radios: one active, "changed" with the new current one */
  GtkRadioAction *small = GTK_RADIO_ACTION (gtk_action_group_get_action (group, "Small"));
  GtkRadioAction *large = GTK_RADIO_ACTION (gtk_action_group_get_action (group, "Large"));
  CHECK (gtk_radio_action_get_current_value (small) == 1 && changed_to == -1);
  CHECK (g_slist_length (gtk_radio_action_get_group (small)) == 2);
  gtk_radio_action_set_current_value (small, 2);
  CHECK (changed_to == 2 && gtk_toggle_action_get_active (GTK_TOGGLE_ACTION (large)));
  CHECK (!gtk_toggle_action_get_active (GTK_TOGGLE_ACTION (small)));
  /* activating the active one keeps it active */
  gtk_action_activate (GTK_ACTION (large));
  CHECK (gtk_toggle_action_get_active (GTK_TOGGLE_ACTION (large)));

  /* list, remove */
  GList *all = gtk_action_group_list_actions (group);
  CHECK (g_list_length (all) == 9);
  g_list_free (all);
  return 0;
}

static int test_subclasses (GtkActionGroup *group)
{
  MyAction *mine = g_object_new (my_action_get_type (), "name", "Mine", "label", "_Mine", NULL);
  gtk_action_group_add_action_with_accel (group, GTK_ACTION (mine), "<control>m");
  g_object_unref (mine);
  gtk_action_activate (GTK_ACTION (mine));
  CHECK (class_activations == 1);

  MyToggle *t = g_object_new (my_toggle_get_type (), "name", "MyToggle", NULL);
  gtk_toggle_action_set_active (GTK_TOGGLE_ACTION (t), TRUE);
  CHECK (class_toggles == 1 && gtk_toggle_action_get_active (GTK_TOGGLE_ACTION (t)));
  g_object_unref (t);

  /* a proxy made by hand follows the action */
  GtkWidget *item = gtk_action_create_menu_item (GTK_ACTION (mine));
  CHECK (GTK_IS_IMAGE_MENU_ITEM (item) && mine->connected == 1);
  CHECK (gtk_activatable_get_related_action (GTK_ACTIVATABLE (item)) == GTK_ACTION (mine));
  CHECK (gtk_widget_get_action (item) == GTK_ACTION (mine));
  CHECK (strcmp (gtk_menu_item_get_label (GTK_MENU_ITEM (item)), "_Mine") == 0);
  gtk_action_set_label (GTK_ACTION (mine), "_Renamed");
  CHECK (strcmp (gtk_menu_item_get_label (GTK_MENU_ITEM (item)), "_Renamed") == 0);
  gtk_action_set_sensitive (GTK_ACTION (mine), FALSE);
  CHECK (!gtk_widget_get_sensitive (item));
  gtk_action_set_sensitive (GTK_ACTION (mine), TRUE);
  CHECK (g_slist_find (gtk_action_get_proxies (GTK_ACTION (mine)), item));
  g_object_ref_sink (item);
  gtk_widget_destroy (item);
  CHECK (!g_slist_find (gtk_action_get_proxies (GTK_ACTION (mine)), item));
  g_object_unref (item);
  return 0;
}

static void on_add_widget (GtkUIManager *m, GtkWidget *w) { (void) m; if (GTK_IS_MENU_BAR (w) || GTK_IS_TOOLBAR (w)) widgets_added++; }
static void on_manager_connect (GtkUIManager *m, GtkAction *a, GtkWidget *w) { (void) m; (void) a; (void) w; manager_connects++; }

static int test_manager (GtkWidget *window, GtkActionGroup *group)
{
  GtkUIManager *ui = g_object_new (my_manager_get_type (), NULL);
  g_signal_connect (ui, "add-widget", G_CALLBACK (on_add_widget), NULL);
  g_signal_connect (ui, "connect-proxy", G_CALLBACK (on_manager_connect), NULL);
  gtk_ui_manager_insert_action_group (ui, group, 0);
  GError *error = NULL;
  guint base = gtk_ui_manager_add_ui_from_string (ui, base_ui, -1, &error);
  CHECK (base != 0 && error == NULL);
  /* a broken description: an error, and nothing of it merged */
  CHECK (gtk_ui_manager_add_ui_from_string (ui, "<ui><menubar name='MenuBar'><menu action='FileMenu'><bogus/></menu></menubar></ui>",
                                            -1, &error) == 0);
  CHECK (error != NULL);
  g_clear_error (&error);

  CHECK (widgets_added == 0);   /* built on idle or when asked */
  GtkWidget *menubar = gtk_ui_manager_get_widget (ui, "/MenuBar");
  CHECK (widgets_added == 2);
  GtkWidget *toolbar = gtk_ui_manager_get_widget (ui, "/ToolBar");
  CHECK (GTK_IS_MENU_BAR (menubar) && GTK_IS_TOOLBAR (toolbar));
  GtkWidget *file_item = gtk_ui_manager_get_widget (ui, "/MenuBar/FileMenu");
  CHECK (GTK_IS_MENU_ITEM (file_item));
  GtkWidget *file_menu = gtk_menu_item_get_submenu (GTK_MENU_ITEM (file_item));
  CHECK (GTK_IS_MENU (file_menu));
  CHECK (gtk_ui_manager_get_action (ui, "/MenuBar/FileMenu/Quit") == gtk_action_group_get_action (group, "Quit"));
  GtkWidget *open_item = gtk_ui_manager_get_widget (ui, "/MenuBar/FileMenu/Open");
  CHECK (GTK_IS_IMAGE_MENU_ITEM (open_item));
  GSList *tops = gtk_ui_manager_get_toplevels (ui, GTK_UI_MANAGER_MENUBAR | GTK_UI_MANAGER_TOOLBAR);
  CHECK (g_slist_length (tops) == 2);
  g_slist_free (tops);

  GtkWidget *box = gtk_vbox_new (FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), menubar, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), toolbar, FALSE, FALSE, 0);
  gtk_container_add (GTK_CONTAINER (window), box);
  gtk_window_add_accel_group (GTK_WINDOW (window), gtk_ui_manager_get_accel_group (ui));
  gtk_widget_show_all (window);
  while (gtk_events_pending ()) gtk_main_iteration ();

  /* smart separators: none first, none doubled */
  GString *s = g_string_new ("");
  visible_names (file_menu, s);
  CHECK (strcmp (s->str, "Open - Quit") == 0);

  /* a merge into the placeholder lands between its neighbours */
  guint recent = gtk_ui_manager_add_ui_from_string (ui, recent_ui, -1, NULL);
  CHECK (recent != 0);
  gtk_ui_manager_ensure_update (ui);
  g_string_truncate (s, 0);
  visible_names (file_menu, s);
  CHECK (strcmp (s->str, "Open Mine - Quit") == 0);
  CHECK (gtk_widget_get_tooltip_text (gtk_ui_manager_get_widget (ui, "/MenuBar/FileMenu/Recent/Mine")) != NULL);
  CHECK (group_connects >= 1 && manager_connects == group_connects);
  /* added by path, at the top of the menu */
  guint by_hand = gtk_ui_manager_new_merge_id (ui);
  gtk_ui_manager_add_ui (ui, by_hand, "/MenuBar/FileMenu", "Quit2", "Quit", GTK_UI_MANAGER_MENUITEM, TRUE);
  gtk_ui_manager_ensure_update (ui);
  g_string_truncate (s, 0);
  visible_names (file_menu, s);
  /* the menu's first separator is no longer first: it shows (as in GTK) */
  CHECK (strcmp (s->str, "Quit2 - Open Mine - Quit") == 0);
  gchar *desc = gtk_ui_manager_get_ui (ui);
  CHECK (strstr (desc, "<placeholder name=\"Recent\">") && strstr (desc, "action=\"Mine\""));
  g_free (desc);
  /* removing the merges takes their items away */
  gtk_ui_manager_remove_ui (ui, by_hand);
  gtk_ui_manager_remove_ui (ui, recent);
  gtk_ui_manager_ensure_update (ui);
  g_string_truncate (s, 0);
  visible_names (file_menu, s);
  CHECK (strcmp (s->str, "Open - Quit") == 0);
  CHECK (gtk_ui_manager_get_widget (ui, "/MenuBar/FileMenu/Recent/Mine") == NULL);

  /* a menu whose items are all hidden hides itself */
  GtkWidget *empty_item = gtk_ui_manager_get_widget (ui, "/MenuBar/EmptyMenu");
  CHECK (gtk_widget_get_visible (empty_item));
  gtk_action_set_visible (gtk_action_group_get_action (group, "Hidden"), FALSE);
  while (gtk_events_pending ()) gtk_main_iteration ();
  CHECK (!gtk_widget_get_visible (empty_item));
  gtk_action_set_visible (gtk_action_group_get_action (group, "Hidden"), TRUE);
  while (gtk_events_pending ()) gtk_main_iteration ();
  CHECK (gtk_widget_get_visible (empty_item));

  /* proxies activate their actions; check items follow toggles */
  int before = opened;
  gtk_menu_item_activate (GTK_MENU_ITEM (open_item));
  CHECK (opened == before + 1);
  GtkToggleAction *sb = GTK_TOGGLE_ACTION (gtk_action_group_get_action (group, "Statusbar"));
  GtkWidget *sb_item = gtk_ui_manager_get_widget (ui, "/MenuBar/ViewMenu/Statusbar");
  CHECK (GTK_IS_CHECK_MENU_ITEM (sb_item));
  CHECK (gtk_check_menu_item_get_active (GTK_CHECK_MENU_ITEM (sb_item)) == gtk_toggle_action_get_active (sb));
  gtk_toggle_action_set_active (sb, TRUE);
  CHECK (gtk_check_menu_item_get_active (GTK_CHECK_MENU_ITEM (sb_item)));
  gtk_menu_item_activate (GTK_MENU_ITEM (sb_item));
  CHECK (!gtk_toggle_action_get_active (sb));
  CHECK (!gtk_check_menu_item_get_active (GTK_CHECK_MENU_ITEM (sb_item)));
  GtkWidget *small_item = gtk_ui_manager_get_widget (ui, "/MenuBar/ViewMenu/Small");
  gtk_menu_item_activate (GTK_MENU_ITEM (small_item));
  CHECK (changed_to == 1 && gtk_check_menu_item_get_active (GTK_CHECK_MENU_ITEM (small_item)));
  CHECK (!gtk_check_menu_item_get_active (GTK_CHECK_MENU_ITEM (gtk_ui_manager_get_widget (ui, "/MenuBar/ViewMenu/Large"))));

  /* the accelerator answers its key once, though the menu item shows it */
  int q = quits;
  gtk_test_widget_send_key (window, GDK_KEY_q, GDK_CONTROL_MASK);
  while (gtk_events_pending ()) gtk_main_iteration ();
  CHECK (quits == q + 1);
  /* a new key in the accel map */
  gtk_accel_map_change_entry ("<Actions>/test/Quit", GDK_KEY_w, GDK_CONTROL_MASK, TRUE);
  gtk_test_widget_send_key (window, GDK_KEY_q, GDK_CONTROL_MASK);
  gtk_test_widget_send_key (window, GDK_KEY_w, GDK_CONTROL_MASK);
  while (gtk_events_pending ()) gtk_main_iteration ();
  CHECK (quits == q + 2);

  /* the lazily loaded popup of a program's manager class */
  GtkWidget *popup = gtk_ui_manager_get_widget (ui, "/lazy-popup");
  CHECK (GTK_IS_MENU (popup) && ((MyManager *) ui)->loads == 1);

  /* a group removed: its items go */
  gtk_ui_manager_remove_action_group (ui, group);
  gtk_ui_manager_ensure_update (ui);
  CHECK (gtk_ui_manager_get_widget (ui, "/MenuBar/FileMenu/Open") == NULL);
  gtk_ui_manager_insert_action_group (ui, group, 0);
  CHECK (GTK_IS_MENU_ITEM (gtk_ui_manager_get_widget (ui, "/MenuBar/FileMenu/Open")));
  g_string_free (s, TRUE);
  return 0;
}

static void on_group_connect (GtkActionGroup *g, GtkAction *a, GtkWidget *w) { (void) g; (void) a; (void) w; group_connects++; }
static void on_pre (GtkActionGroup *g, GtkAction *a) { (void) g; (void) a; pre++; }
static void on_post (GtkActionGroup *g, GtkAction *a) { (void) g; (void) a; post++; }

/* ---------- a menu item's image that is not a GtkImage ----------
 * GIMP 2.10 sets colour areas and previews as images; they draw only when
 * mapped and drawable, which they are while the menu shows them */
static int image_drawn;
static gboolean image_expose (GtkWidget *w, GdkEventExpose *e, gpointer d)
{
  (void) e; (void) d;
  if (gtk_widget_is_drawable (w) && gtk_widget_get_mapped (w)) image_drawn++;
  return TRUE;
}
static int test_menu_images (void)
{
  GtkWidget *menu = gtk_menu_new ();
  GtkWidget *item = gtk_image_menu_item_new_with_label ("Fill with FG Color");
  GtkWidget *area = gtk_drawing_area_new ();
  gtk_widget_set_size_request (area, 16, 16);
  g_signal_connect (area, "expose-event", G_CALLBACK (image_expose), NULL);
  gtk_image_menu_item_set_image (GTK_IMAGE_MENU_ITEM (item), area);
  gtk_widget_show (area);
  CHECK (gtk_image_menu_item_get_image (GTK_IMAGE_MENU_ITEM (item)) == area);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
  gtk_widget_show (item);
  image_drawn = 0;
  gtk_menu_popup (GTK_MENU (menu), NULL, NULL, NULL, NULL, 0, 0);
  for (int i = 0; i < 20; i++) g_main_context_iteration (NULL, FALSE);
  CHECK (image_drawn > 0);
  gtk_menu_popdown (GTK_MENU (menu));
  /* outside that picture it is not on screen */
  CHECK (!gtk_widget_get_mapped (area));
  gtk_widget_destroy (menu);
  return 0;
}

int main (int argc, char **argv)
{
  gtk_init (&argc, &argv);
  GtkWidget *window = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  GtkActionGroup *group = gtk_action_group_new ("test");
  gtk_action_group_add_actions (group, entries, G_N_ELEMENTS (entries), (gpointer) 0x1234);
  gtk_action_group_add_toggle_actions (group, toggles, G_N_ELEMENTS (toggles), NULL);
  gtk_action_group_add_radio_actions (group, radios, G_N_ELEMENTS (radios), 1, G_CALLBACK (on_changed), NULL);
  g_signal_connect (group, "connect-proxy", G_CALLBACK (on_group_connect), NULL);
  g_signal_connect (group, "pre-activate", G_CALLBACK (on_pre), NULL);
  g_signal_connect (group, "post-activate", G_CALLBACK (on_post), NULL);
  if (test_actions (group)) return 1;
  if (test_subclasses (group)) return 1;
  group_connects = 0;
  if (test_manager (window, group)) return 1;
  if (test_menu_images ()) return 1;
  printf ("ok\n");
  return 0;
}
