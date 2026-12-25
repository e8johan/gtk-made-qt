/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GtkRecentFilter and GtkRecentChooser, with GtkRecentChooserWidget,
 * GtkRecentChooserDialog and GtkRecentChooserMenu: the recent manager's
 * items, filtered and sorted as GTK does, in a tree view or a menu.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <string.h>

extern "C" GType gtk_recent_sort_type_get_type (void);   /* src/girtypes.c */

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

/* ======================================================================
 * GtkRecentFilter
 * ====================================================================== */
struct FilterRule {
  GtkRecentFilterFlags needed;
  enum { MIME, PATTERN, PIXBUF, APP, GROUP, AGE, CUSTOM } kind;
  gchar *text;
  gint days;
  GtkRecentFilterFunc func;
  gpointer data;
  GDestroyNotify destroy;
};
struct _GtkRecentFilter {
  GInitiallyUnowned parent_instance;
  gchar *name;
  GSList *rules;
  GtkRecentFilterFlags needed;
};
typedef struct { GInitiallyUnownedClass parent_class; } GtkRecentFilterClass;
G_DEFINE_TYPE (GtkRecentFilter, gtk_recent_filter, G_TYPE_INITIALLY_UNOWNED)
static void gtk_recent_filter_init (GtkRecentFilter *) {}
static void recent_filter_finalize (GObject *o)
{
  auto *f = (GtkRecentFilter *) o;
  for (GSList *l = f->rules; l; l = l->next) {
    auto *r = (FilterRule *) l->data;
    g_free (r->text);
    if (r->destroy) r->destroy (r->data);
    delete r;
  }
  g_slist_free (f->rules);
  g_free (f->name);
  G_OBJECT_CLASS (gtk_recent_filter_parent_class)->finalize (o);
}
static void gtk_recent_filter_class_init (GtkRecentFilterClass *k) { G_OBJECT_CLASS (k)->finalize = recent_filter_finalize; }

static void filter_add (GtkRecentFilter *f, FilterRule *r)
{
  f->needed = (GtkRecentFilterFlags) (f->needed | r->needed);
  f->rules = g_slist_append (f->rules, r);
}

extern "C" {

GtkRecentFilter *gtk_recent_filter_new (void) { return (GtkRecentFilter *) g_object_new (GTK_TYPE_RECENT_FILTER, nullptr); }
void gtk_recent_filter_set_name (GtkRecentFilter *f, const gchar *name) { g_free (f->name); f->name = g_strdup (name); }
const gchar *gtk_recent_filter_get_name (GtkRecentFilter *f) { return f->name; }
void gtk_recent_filter_add_mime_type (GtkRecentFilter *f, const gchar *mime_type)
{
  filter_add (f, new FilterRule { GTK_RECENT_FILTER_MIME_TYPE, FilterRule::MIME, g_strdup (mime_type), 0, nullptr, nullptr, nullptr });
}
void gtk_recent_filter_add_pattern (GtkRecentFilter *f, const gchar *pattern)
{
  filter_add (f, new FilterRule { GTK_RECENT_FILTER_DISPLAY_NAME, FilterRule::PATTERN, g_strdup (pattern), 0, nullptr, nullptr, nullptr });
}
void gtk_recent_filter_add_pixbuf_formats (GtkRecentFilter *f)
{
  filter_add (f, new FilterRule { GTK_RECENT_FILTER_MIME_TYPE, FilterRule::PIXBUF, nullptr, 0, nullptr, nullptr, nullptr });
}
void gtk_recent_filter_add_application (GtkRecentFilter *f, const gchar *application)
{
  filter_add (f, new FilterRule { GTK_RECENT_FILTER_APPLICATION, FilterRule::APP, g_strdup (application), 0, nullptr, nullptr, nullptr });
}
void gtk_recent_filter_add_group (GtkRecentFilter *f, const gchar *group)
{
  filter_add (f, new FilterRule { GTK_RECENT_FILTER_GROUP, FilterRule::GROUP, g_strdup (group), 0, nullptr, nullptr, nullptr });
}
void gtk_recent_filter_add_age (GtkRecentFilter *f, gint days)
{
  filter_add (f, new FilterRule { GTK_RECENT_FILTER_AGE, FilterRule::AGE, nullptr, days, nullptr, nullptr, nullptr });
}
void gtk_recent_filter_add_custom (GtkRecentFilter *f, GtkRecentFilterFlags needed, GtkRecentFilterFunc func,
                                   gpointer data, GDestroyNotify destroy)
{
  filter_add (f, new FilterRule { needed, FilterRule::CUSTOM, nullptr, 0, func, data, destroy });
}
GtkRecentFilterFlags gtk_recent_filter_get_needed (GtkRecentFilter *f) { return f->needed; }

/* an item passes when any rule matches it, as in GTK */
gboolean gtk_recent_filter_filter (GtkRecentFilter *f, const GtkRecentFilterInfo *info)
{
  for (GSList *l = f->rules; l; l = l->next) {
    auto *r = (FilterRule *) l->data;
    if ((info->contains & r->needed) != r->needed) continue;
    switch (r->kind) {
    case FilterRule::MIME:
      if (info->mime_type && g_content_type_is_mime_type (info->mime_type, r->text)) return TRUE;
      break;
    case FilterRule::PATTERN:
      if (info->display_name && g_pattern_match_simple (r->text, info->display_name)) return TRUE;
      break;
    case FilterRule::PIXBUF: {
      if (!info->mime_type) break;
      gboolean hit = FALSE;
      GSList *formats = gdk_pixbuf_get_formats ();
      for (GSList *fl = formats; fl && !hit; fl = fl->next) {
        gchar **types = gdk_pixbuf_format_get_mime_types ((GdkPixbufFormat *) fl->data);
        for (gchar **t = types; t && *t && !hit; t++) hit = g_content_type_is_mime_type (info->mime_type, *t);
        g_strfreev (types);
      }
      g_slist_free (formats);
      if (hit) return TRUE;
      break;
    }
    case FilterRule::APP:
      for (const gchar **a = info->applications; a && *a; a++) if (!strcmp (*a, r->text)) return TRUE;
      break;
    case FilterRule::GROUP:
      for (const gchar **g = info->groups; g && *g; g++) if (!strcmp (*g, r->text)) return TRUE;
      break;
    case FilterRule::AGE:
      if (info->age >= 0 && info->age < r->days) return TRUE;
      break;
    case FilterRule::CUSTOM:
      if (r->func && r->func (info, r->data)) return TRUE;
      break;
    }
  }
  return FALSE;
}

} /* extern "C" */

/* ======================================================================
 * The chooser: one per widget or menu (a dialog uses its widget's)
 * ====================================================================== */
enum { COL_INFO, COL_ICON, COL_NAME, COL_TIP, N_COLS };
struct Chooser {
  GtkWidget *owner = nullptr;
  GtkRecentManager *manager = nullptr;
  gulong changed_id = 0;
  GtkListStore *store = nullptr;     /* the widget's rows */
  GtkTreeView *view = nullptr;
  GtkTreeViewColumn *icon_column = nullptr;
  gint limit = 50;
  bool local_only = true, show_private = false, show_not_found = true, show_tips = false, show_icons = true;
  bool select_multiple = false, show_numbers = false;
  GtkRecentSortType sort = GTK_RECENT_SORT_NONE;
  GtkRecentSortFunc sort_func = nullptr;
  gpointer sort_data = nullptr;
  GDestroyNotify sort_destroy = nullptr;
  GSList *filters = nullptr;
  GtkRecentFilter *filter = nullptr;
  GtkRecentInfo *menu_current = nullptr;   /* the menu's activated item */
};
static const char chooser_key[] = "gtkqt-recent-chooser";
static guint sig_item_activated, sig_selection_changed;

static Chooser *ch (gpointer o) { return static_cast<Chooser *> (g_object_get_data (G_OBJECT (o), chooser_key)); }

static gboolean info_passes (Chooser *c, GtkRecentInfo *info)
{
  if (c->local_only && !gtk_recent_info_is_local (info)) return FALSE;
  if (!c->show_private && gtk_recent_info_get_private_hint (info)) return FALSE;
  if (!c->show_not_found && gtk_recent_info_is_local (info) && !gtk_recent_info_exists (info)) return FALSE;
  if (!c->filter) return TRUE;
  GtkRecentFilterFlags needed = gtk_recent_filter_get_needed (c->filter);
  GtkRecentFilterInfo fi = {};
  fi.contains = (GtkRecentFilterFlags) (GTK_RECENT_FILTER_URI | GTK_RECENT_FILTER_DISPLAY_NAME | GTK_RECENT_FILTER_MIME_TYPE |
                                        GTK_RECENT_FILTER_APPLICATION | GTK_RECENT_FILTER_GROUP | GTK_RECENT_FILTER_AGE);
  fi.uri = gtk_recent_info_get_uri (info);
  fi.display_name = gtk_recent_info_get_display_name (info);
  fi.mime_type = gtk_recent_info_get_mime_type (info);
  gchar **apps = (needed & GTK_RECENT_FILTER_APPLICATION) ? gtk_recent_info_get_applications (info, nullptr) : nullptr;
  gchar **groups = (needed & GTK_RECENT_FILTER_GROUP) ? gtk_recent_info_get_groups (info, nullptr) : nullptr;
  fi.applications = (const gchar **) apps;
  fi.groups = (const gchar **) groups;
  fi.age = gtk_recent_info_get_age (info);
  gboolean ok = gtk_recent_filter_filter (c->filter, &fi);
  g_strfreev (apps);
  g_strfreev (groups);
  return ok;
}

/* the items to show: filtered, sorted, limited (new references) */
static GList *chooser_items (Chooser *c)
{
  if (!c->manager) return nullptr;
  GList *all = gtk_recent_manager_get_items (c->manager), *keep = nullptr;
  for (GList *l = all; l; l = l->next) {
    auto *info = (GtkRecentInfo *) l->data;
    if (info_passes (c, info)) keep = g_list_prepend (keep, info);
    else gtk_recent_info_unref (info);
  }
  g_list_free (all);
  keep = g_list_reverse (keep);
  switch (c->sort) {
  case GTK_RECENT_SORT_MRU:
    keep = g_list_sort (keep, [] (gconstpointer a, gconstpointer b) -> gint {
      time_t ta = gtk_recent_info_get_modified ((GtkRecentInfo *) a), tb = gtk_recent_info_get_modified ((GtkRecentInfo *) b);
      return ta < tb ? 1 : ta > tb ? -1 : 0;
    });
    break;
  case GTK_RECENT_SORT_LRU:
    keep = g_list_sort (keep, [] (gconstpointer a, gconstpointer b) -> gint {
      time_t ta = gtk_recent_info_get_modified ((GtkRecentInfo *) a), tb = gtk_recent_info_get_modified ((GtkRecentInfo *) b);
      return ta < tb ? -1 : ta > tb ? 1 : 0;
    });
    break;
  case GTK_RECENT_SORT_CUSTOM:
    if (c->sort_func) keep = g_list_sort_with_data (keep, (GCompareDataFunc) c->sort_func, c->sort_data);
    break;
  default:
    break;
  }
  if (c->limit >= 0) {
    GList *cut = g_list_nth (keep, c->limit);
    if (cut) {
      if (cut->prev) cut->prev->next = nullptr;
      else keep = nullptr;
      cut->prev = nullptr;
      g_list_free_full (cut, (GDestroyNotify) gtk_recent_info_unref);
    }
  }
  return keep;
}

static void menu_reload (Chooser *c);

static void chooser_reload (Chooser *c)
{
  if (GTK_IS_MENU (c->owner)) { menu_reload (c); return; }
  if (!c->store) return;
  gtk_list_store_clear (c->store);
  GList *items = chooser_items (c);
  for (GList *l = items; l; l = l->next) {
    auto *info = (GtkRecentInfo *) l->data;
    GIcon *icon = gtk_recent_info_get_gicon (info);
    gchar *tip = gtk_recent_info_get_uri_display (info);
    gtk_list_store_insert_with_values (c->store, nullptr, -1, COL_INFO, info, COL_ICON, icon,
                                       COL_NAME, gtk_recent_info_get_display_name (info), COL_TIP, tip, -1);
    if (icon) g_object_unref (icon);
    g_free (tip);
  }
  g_list_free_full (items, (GDestroyNotify) gtk_recent_info_unref);
}

static void chooser_set_manager (Chooser *c, GtkRecentManager *m)
{
  if (c->manager) {
    g_signal_handler_disconnect (c->manager, c->changed_id);
    g_object_unref (c->manager);
  }
  c->manager = GTK_RECENT_MANAGER (g_object_ref (m ? m : gtk_recent_manager_get_default ()));
  c->changed_id = g_signal_connect_swapped (c->manager, "changed", G_CALLBACK (+[] (gpointer data) {
    chooser_reload (static_cast<Chooser *> (data));
  }), c);
  chooser_reload (c);
}

static void chooser_free (gpointer p)
{
  auto *c = static_cast<Chooser *> (p);
  if (c->manager) {
    g_signal_handler_disconnect (c->manager, c->changed_id);
    g_object_unref (c->manager);
  }
  if (c->sort_destroy) c->sort_destroy (c->sort_data);
  g_slist_free_full (c->filters, g_object_unref);
  if (c->filter) g_object_unref (c->filter);
  if (c->store) g_object_unref (c->store);
  if (c->menu_current) gtk_recent_info_unref (c->menu_current);
  delete c;
}

/* the interface, with GTK's two signals */
extern "C" GType gtk_recent_chooser_get_type (void)
{
  static gsize id = 0;
  if (g_once_init_enter (&id)) {
    GType t = g_type_register_static_simple (G_TYPE_INTERFACE, g_intern_static_string ("GtkRecentChooser"),
                                             sizeof (GtkRecentChooserIface), [] (gpointer iface, gpointer) {
      GType it = G_TYPE_FROM_INTERFACE (iface);
      sig_item_activated = g_signal_new ("item-activated", it, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
      sig_selection_changed = g_signal_new ("selection-changed", it, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
    }, 0, nullptr, (GTypeFlags) 0);
    g_type_interface_add_prerequisite (t, G_TYPE_OBJECT);
    g_once_init_leave (&id, t);
  }
  return id;
}
static void chooser_iface_init (gpointer, gpointer) {}

/* the chooser's settings as properties of each class */
static void chooser_props (gpointer klass)
{
  gtkqt_prop (klass, g_param_spec_object ("recent-manager", nullptr, nullptr, GTK_TYPE_RECENT_MANAGER,
                                          (GParamFlags) (G_PARAM_WRITABLE | G_PARAM_CONSTRUCT_ONLY | G_PARAM_STATIC_STRINGS)),
              [] (GObject *o, const GValue *v) { if (g_value_get_object (v)) chooser_set_manager (ch (o), GTK_RECENT_MANAGER (g_value_get_object (v))); },
              nullptr);
#define BOOL_PROP(name, field, setter)                                                                         \
  gtkqt_prop (klass, g_param_spec_boolean (name, nullptr, nullptr, FALSE, RW),                                 \
              [] (GObject *o, const GValue *v) { setter ((GtkRecentChooser *) o, g_value_get_boolean (v)); }, \
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ch (o)->field); });
  BOOL_PROP ("show-private", show_private, gtk_recent_chooser_set_show_private)
  BOOL_PROP ("show-not-found", show_not_found, gtk_recent_chooser_set_show_not_found)
  BOOL_PROP ("select-multiple", select_multiple, gtk_recent_chooser_set_select_multiple)
  BOOL_PROP ("local-only", local_only, gtk_recent_chooser_set_local_only)
  BOOL_PROP ("show-tips", show_tips, gtk_recent_chooser_set_show_tips)
  BOOL_PROP ("show-icons", show_icons, gtk_recent_chooser_set_show_icons)
#undef BOOL_PROP
  gtkqt_prop (klass, g_param_spec_int ("limit", nullptr, nullptr, -1, G_MAXINT, 50, RW),
              [] (GObject *o, const GValue *v) { gtk_recent_chooser_set_limit ((GtkRecentChooser *) o, g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, ch (o)->limit); });
  gtkqt_prop (klass, g_param_spec_enum ("sort-type", nullptr, nullptr, gtk_recent_sort_type_get_type (), GTK_RECENT_SORT_NONE, RW),
              [] (GObject *o, const GValue *v) { gtk_recent_chooser_set_sort_type ((GtkRecentChooser *) o, (GtkRecentSortType) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, ch (o)->sort); });
  gtkqt_prop (klass, g_param_spec_object ("filter", nullptr, nullptr, GTK_TYPE_RECENT_FILTER, RW),
              [] (GObject *o, const GValue *v) { gtk_recent_chooser_set_filter ((GtkRecentChooser *) o, (GtkRecentFilter *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, ch (o)->filter); });
}

/* ======================================================================
 * GtkRecentChooserWidget: a scrolled tree view of the items
 * ====================================================================== */
G_DEFINE_TYPE_WITH_CODE (GtkRecentChooserWidget, gtk_recent_chooser_widget, GTK_TYPE_VBOX,
                         G_IMPLEMENT_INTERFACE (gtk_recent_chooser_get_type (), chooser_iface_init))

static void gtk_recent_chooser_widget_init (GtkRecentChooserWidget *w)
{
  auto *c = new Chooser;
  c->owner = GTK_WIDGET (w);
  g_object_set_data_full (G_OBJECT (w), chooser_key, c, chooser_free);
  c->store = gtk_list_store_new (N_COLS, gtk_recent_info_get_type (), G_TYPE_ICON, G_TYPE_STRING, G_TYPE_STRING);
  GtkWidget *sw = gtk_scrolled_window_new (nullptr, nullptr);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
  gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (sw), GTK_SHADOW_IN);
  c->view = GTK_TREE_VIEW (gtk_tree_view_new_with_model (GTK_TREE_MODEL (c->store)));
  gtk_tree_view_set_headers_visible (c->view, FALSE);
  GtkTreeViewColumn *col = gtk_tree_view_column_new ();
  GtkCellRenderer *icon = gtk_cell_renderer_pixbuf_new ();
  gtk_tree_view_column_pack_start (col, icon, FALSE);
  gtk_tree_view_column_add_attribute (col, icon, "gicon", COL_ICON);
  GtkCellRenderer *text = gtk_cell_renderer_text_new ();
  gtk_tree_view_column_pack_start (col, text, TRUE);
  gtk_tree_view_column_add_attribute (col, text, "text", COL_NAME);
  gtk_tree_view_append_column (c->view, col);
  c->icon_column = col;
  g_object_set_data (G_OBJECT (col), "gtkqt-recent-icon", icon);
  gtk_container_add (GTK_CONTAINER (sw), GTK_WIDGET (c->view));
  gtk_box_pack_start (GTK_BOX (w), sw, TRUE, TRUE, 0);
  gtk_widget_show_all (sw);
  g_signal_connect_swapped (c->view, "row-activated", G_CALLBACK (+[] (GtkWidget *owner) {
    g_signal_emit (owner, sig_item_activated, 0);
  }), w);
  g_signal_connect_swapped (gtk_tree_view_get_selection (c->view), "changed", G_CALLBACK (+[] (GtkWidget *owner) {
    g_signal_emit (owner, sig_selection_changed, 0);
  }), w);
  gtk_widget_set_size_request (GTK_WIDGET (w), 400, 280);
  chooser_set_manager (c, nullptr);
}
static void gtk_recent_chooser_widget_class_init (GtkRecentChooserWidgetClass *klass) { chooser_props (klass); }

/* ======================================================================
 * GtkRecentChooserDialog: a dialog around a chooser widget; activating an
 * item answers with the dialog's accepting response
 * ====================================================================== */
G_DEFINE_TYPE_WITH_CODE (GtkRecentChooserDialog, gtk_recent_chooser_dialog, GTK_TYPE_DIALOG,
                         G_IMPLEMENT_INTERFACE (gtk_recent_chooser_get_type (), chooser_iface_init))

static void gtk_recent_chooser_dialog_init (GtkRecentChooserDialog *d)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_RECENT_CHOOSER_WIDGET, nullptr);
  g_object_set_data (G_OBJECT (d), "gtkqt-recent-widget", w);
  g_object_set_data (G_OBJECT (d), chooser_key, ch (w));   /* the widget owns it */
  gtk_container_set_border_width (GTK_CONTAINER (w), 5);
  gtk_box_pack_start (GTK_BOX (gtk_dialog_get_content_area (GTK_DIALOG (d))), w, TRUE, TRUE, 0);
  gtk_widget_show (w);
  g_signal_connect_swapped (w, "item-activated", G_CALLBACK (+[] (GtkDialog *dialog) {
    g_signal_emit (dialog, sig_item_activated, 0);
    for (int r : { GTK_RESPONSE_ACCEPT, GTK_RESPONSE_OK, GTK_RESPONSE_YES, GTK_RESPONSE_APPLY })
      if (gtk_dialog_get_widget_for_response (dialog, r)) { gtk_dialog_response (dialog, r); return; }
  }), d);
  g_signal_connect_swapped (w, "selection-changed", G_CALLBACK (+[] (GtkDialog *dialog) {
    g_signal_emit (dialog, sig_selection_changed, 0);
  }), d);
}
static void gtk_recent_chooser_dialog_class_init (GtkRecentChooserDialogClass *klass) { chooser_props (klass); }

/* ======================================================================
 * GtkRecentChooserMenu: a menu item per recent item
 * ====================================================================== */
G_DEFINE_TYPE_WITH_CODE (GtkRecentChooserMenu, gtk_recent_chooser_menu, GTK_TYPE_MENU,
                         G_IMPLEMENT_INTERFACE (gtk_recent_chooser_get_type (), chooser_iface_init))

static void menu_reload (Chooser *c)
{
  GList *old = gtk_container_get_children (GTK_CONTAINER (c->owner));
  for (GList *l = old; l; l = l->next)
    if (g_object_get_data (G_OBJECT (l->data), "gtkqt-recent-item")) gtk_widget_destroy (GTK_WIDGET (l->data));
  g_list_free (old);
  GList *items = chooser_items (c);
  int n = 0;
  for (GList *l = items; l; l = l->next) {
    auto *info = (GtkRecentInfo *) l->data;
    gchar *name = g_strdup (gtk_recent_info_get_display_name (info));
    gchar *esc = name;
    if (c->show_numbers) {
      /* GTK's "_1. name"; the name's own underscores stay literal */
      gchar **parts = g_strsplit (name, "_", -1);
      gchar *joined = g_strjoinv ("__", parts);
      g_strfreev (parts);
      esc = n < 10 ? g_strdup_printf ("_%d. %s", (n + 1) % 10, joined) : g_strdup_printf ("%d. %s", n + 1, joined);
      g_free (joined);
    }
    GtkWidget *item = c->show_numbers ? gtk_menu_item_new_with_mnemonic (esc) : gtk_menu_item_new_with_label (esc);
    if (esc != name) g_free (esc);
    g_free (name);
    g_object_set_data_full (G_OBJECT (item), "gtkqt-recent-item", gtk_recent_info_ref (info), (GDestroyNotify) gtk_recent_info_unref);
    if (c->show_tips) {
      gchar *tip = gtk_recent_info_get_uri_display (info);
      gtk_widget_set_tooltip_text (item, tip);
      g_free (tip);
    }
    g_signal_connect (item, "activate", G_CALLBACK (+[] (GtkWidget *mi, gpointer menu) {
      Chooser *mc = ch (menu);
      if (mc->menu_current) gtk_recent_info_unref (mc->menu_current);
      mc->menu_current = gtk_recent_info_ref ((GtkRecentInfo *) g_object_get_data (G_OBJECT (mi), "gtkqt-recent-item"));
      g_signal_emit (menu, sig_selection_changed, 0);
      g_signal_emit (menu, sig_item_activated, 0);
    }), c->owner);
    gtk_menu_shell_append (GTK_MENU_SHELL (c->owner), item);
    gtk_widget_show (item);
    n++;
  }
  g_list_free_full (items, (GDestroyNotify) gtk_recent_info_unref);
}

static void gtk_recent_chooser_menu_init (GtkRecentChooserMenu *m)
{
  auto *c = new Chooser;
  c->owner = GTK_WIDGET (m);
  c->limit = 10;
  g_object_set_data_full (G_OBJECT (m), chooser_key, c, chooser_free);
  chooser_set_manager (c, nullptr);
}
static void gtk_recent_chooser_menu_class_init (GtkRecentChooserMenuClass *klass)
{
  chooser_props (klass);
  gtkqt_prop (klass, g_param_spec_boolean ("show-numbers", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_recent_chooser_menu_set_show_numbers ((GtkRecentChooserMenu *) o, g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, ch (o)->show_numbers); });
}

/* ======================================================================
 * The interface's functions
 * ====================================================================== */
static GList *selected_infos (Chooser *c)
{
  if (GTK_IS_MENU (c->owner))
    return c->menu_current ? g_list_append (nullptr, gtk_recent_info_ref (c->menu_current)) : nullptr;
  GList *out = nullptr;
  GtkTreeModel *m;
  GList *rows = gtk_tree_selection_get_selected_rows (gtk_tree_view_get_selection (c->view), &m);
  for (GList *l = rows; l; l = l->next) {
    GtkTreeIter it;
    GtkRecentInfo *info = nullptr;
    if (gtk_tree_model_get_iter (m, &it, (GtkTreePath *) l->data)) gtk_tree_model_get (m, &it, COL_INFO, &info, -1);
    if (info) out = g_list_append (out, info);
  }
  g_list_free_full (rows, (GDestroyNotify) gtk_tree_path_free);
  return out;
}

static bool find_row (Chooser *c, const gchar *uri, GtkTreeIter *it)
{
  if (!c->store) return false;
  GtkTreeModel *m = GTK_TREE_MODEL (c->store);
  for (gboolean ok = gtk_tree_model_get_iter_first (m, it); ok; ok = gtk_tree_model_iter_next (m, it)) {
    GtkRecentInfo *info = nullptr;
    gtk_tree_model_get (m, it, COL_INFO, &info, -1);
    bool hit = info && !strcmp (gtk_recent_info_get_uri (info), uri);
    if (info) gtk_recent_info_unref (info);
    if (hit) return true;
  }
  return false;
}

static void set_not_found (GError **error, const gchar *uri)
{
  g_set_error (error, GTK_RECENT_CHOOSER_ERROR, GTK_RECENT_CHOOSER_ERROR_NOT_FOUND,
               "No item for URI '%s' found", uri);
}

extern "C" {

GQuark gtk_recent_chooser_error_quark (void) { return g_quark_from_static_string ("gtk-recent-chooser-error-quark"); }

#define SETTER(fn, field, type)                                                  \
  void gtk_recent_chooser_set_##fn (GtkRecentChooser *chooser, type v)           \
  {                                                                              \
    Chooser *c = ch (chooser);                                                   \
    if (c->field == (v ? true : false)) return;                                  \
    c->field = v;                                                                \
    chooser_reload (c);                                                          \
    g_object_notify (G_OBJECT (chooser), #fn);                                   \
  }                                                                              \
  gboolean gtk_recent_chooser_get_##fn (GtkRecentChooser *chooser) { return ch (chooser)->field; }
SETTER (show_private, show_private, gboolean)
SETTER (show_not_found, show_not_found, gboolean)
SETTER (local_only, local_only, gboolean)
SETTER (show_tips, show_tips, gboolean)
#undef SETTER

void gtk_recent_chooser_set_show_icons (GtkRecentChooser *chooser, gboolean v)
{
  Chooser *c = ch (chooser);
  c->show_icons = v;
  if (c->icon_column)
    gtk_cell_renderer_set_visible ((GtkCellRenderer *) g_object_get_data (G_OBJECT (c->icon_column), "gtkqt-recent-icon"), v);
}
gboolean gtk_recent_chooser_get_show_icons (GtkRecentChooser *chooser) { return ch (chooser)->show_icons; }

void gtk_recent_chooser_set_select_multiple (GtkRecentChooser *chooser, gboolean v)
{
  Chooser *c = ch (chooser);
  c->select_multiple = v;
  if (c->view)
    gtk_tree_selection_set_mode (gtk_tree_view_get_selection (c->view), v ? GTK_SELECTION_MULTIPLE : GTK_SELECTION_SINGLE);
}
gboolean gtk_recent_chooser_get_select_multiple (GtkRecentChooser *chooser) { return ch (chooser)->select_multiple; }

void gtk_recent_chooser_set_limit (GtkRecentChooser *chooser, gint limit)
{
  Chooser *c = ch (chooser);
  if (c->limit == limit) return;
  c->limit = limit;
  chooser_reload (c);
}
gint gtk_recent_chooser_get_limit (GtkRecentChooser *chooser) { return ch (chooser)->limit; }

void gtk_recent_chooser_set_sort_type (GtkRecentChooser *chooser, GtkRecentSortType sort_type)
{
  Chooser *c = ch (chooser);
  if (c->sort == sort_type) return;
  c->sort = sort_type;
  chooser_reload (c);
}
GtkRecentSortType gtk_recent_chooser_get_sort_type (GtkRecentChooser *chooser) { return ch (chooser)->sort; }

void gtk_recent_chooser_set_sort_func (GtkRecentChooser *chooser, GtkRecentSortFunc func, gpointer data, GDestroyNotify destroy)
{
  Chooser *c = ch (chooser);
  if (c->sort_destroy) c->sort_destroy (c->sort_data);
  c->sort_func = func;
  c->sort_data = data;
  c->sort_destroy = destroy;
  if (c->sort == GTK_RECENT_SORT_CUSTOM) chooser_reload (c);
}

gboolean gtk_recent_chooser_select_uri (GtkRecentChooser *chooser, const gchar *uri, GError **error)
{
  Chooser *c = ch (chooser);
  GtkTreeIter it;
  if (!find_row (c, uri, &it)) { set_not_found (error, uri); return FALSE; }
  gtk_tree_selection_select_iter (gtk_tree_view_get_selection (c->view), &it);
  return TRUE;
}
gboolean gtk_recent_chooser_set_current_uri (GtkRecentChooser *chooser, const gchar *uri, GError **error)
{
  Chooser *c = ch (chooser);
  if (GTK_IS_MENU (c->owner)) {
    GtkRecentInfo *info = c->manager ? gtk_recent_manager_lookup_item (c->manager, uri, nullptr) : nullptr;
    if (!info) { set_not_found (error, uri); return FALSE; }
    if (c->menu_current) gtk_recent_info_unref (c->menu_current);
    c->menu_current = info;
    return TRUE;
  }
  GtkTreeIter it;
  if (!find_row (c, uri, &it)) { set_not_found (error, uri); return FALSE; }
  GtkTreeSelection *sel = gtk_tree_view_get_selection (c->view);
  gtk_tree_selection_unselect_all (sel);
  gtk_tree_selection_select_iter (sel, &it);
  GtkTreePath *p = gtk_tree_model_get_path (GTK_TREE_MODEL (c->store), &it);
  gtk_tree_view_set_cursor (c->view, p, nullptr, FALSE);
  gtk_tree_path_free (p);
  return TRUE;
}
void gtk_recent_chooser_unselect_uri (GtkRecentChooser *chooser, const gchar *uri)
{
  Chooser *c = ch (chooser);
  GtkTreeIter it;
  if (find_row (c, uri, &it)) gtk_tree_selection_unselect_iter (gtk_tree_view_get_selection (c->view), &it);
}
void gtk_recent_chooser_select_all (GtkRecentChooser *chooser)
{
  Chooser *c = ch (chooser);
  if (c->view && c->select_multiple) gtk_tree_selection_select_all (gtk_tree_view_get_selection (c->view));
}
void gtk_recent_chooser_unselect_all (GtkRecentChooser *chooser)
{
  Chooser *c = ch (chooser);
  if (c->view) gtk_tree_selection_unselect_all (gtk_tree_view_get_selection (c->view));
  else if (c->menu_current) { gtk_recent_info_unref (c->menu_current); c->menu_current = nullptr; }
}

GtkRecentInfo *gtk_recent_chooser_get_current_item (GtkRecentChooser *chooser)
{
  GList *sel = selected_infos (ch (chooser));
  GtkRecentInfo *first = sel ? (GtkRecentInfo *) sel->data : nullptr;
  if (sel) g_list_free_full (sel->next, (GDestroyNotify) gtk_recent_info_unref), sel->next = nullptr;
  g_list_free (sel);
  return first;   /* a new reference, as GTK's */
}
gchar *gtk_recent_chooser_get_current_uri (GtkRecentChooser *chooser)
{
  GtkRecentInfo *info = gtk_recent_chooser_get_current_item (chooser);
  gchar *uri = info ? g_strdup (gtk_recent_info_get_uri (info)) : nullptr;
  if (info) gtk_recent_info_unref (info);
  return uri;
}

GList *gtk_recent_chooser_get_items (GtkRecentChooser *chooser) { return chooser_items (ch (chooser)); }
gchar **gtk_recent_chooser_get_uris (GtkRecentChooser *chooser, gsize *length)
{
  GList *items = chooser_items (ch (chooser));
  GPtrArray *a = g_ptr_array_new ();
  for (GList *l = items; l; l = l->next) g_ptr_array_add (a, g_strdup (gtk_recent_info_get_uri ((GtkRecentInfo *) l->data)));
  g_list_free_full (items, (GDestroyNotify) gtk_recent_info_unref);
  if (length) *length = a->len;
  g_ptr_array_add (a, nullptr);
  return (gchar **) g_ptr_array_free (a, FALSE);
}

void gtk_recent_chooser_add_filter (GtkRecentChooser *chooser, GtkRecentFilter *filter)
{
  Chooser *c = ch (chooser);
  c->filters = g_slist_append (c->filters, g_object_ref_sink (filter));
  if (!c->filter) gtk_recent_chooser_set_filter (chooser, filter);
}
void gtk_recent_chooser_remove_filter (GtkRecentChooser *chooser, GtkRecentFilter *filter)
{
  Chooser *c = ch (chooser);
  if (!g_slist_find (c->filters, filter)) return;
  c->filters = g_slist_remove (c->filters, filter);
  if (c->filter == filter) gtk_recent_chooser_set_filter (chooser, nullptr);
  g_object_unref (filter);
}
GSList *gtk_recent_chooser_list_filters (GtkRecentChooser *chooser) { return g_slist_copy (ch (chooser)->filters); }
void gtk_recent_chooser_set_filter (GtkRecentChooser *chooser, GtkRecentFilter *filter)
{
  Chooser *c = ch (chooser);
  if (c->filter == filter) return;
  if (filter) g_object_ref_sink (filter);
  if (c->filter) g_object_unref (c->filter);
  c->filter = filter;
  chooser_reload (c);
  g_object_notify (G_OBJECT (chooser), "filter");
}
GtkRecentFilter *gtk_recent_chooser_get_filter (GtkRecentChooser *chooser) { return ch (chooser)->filter; }

GtkWidget *gtk_recent_chooser_widget_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_RECENT_CHOOSER_WIDGET, nullptr); }
GtkWidget *gtk_recent_chooser_widget_new_for_manager (GtkRecentManager *manager)
{
  return (GtkWidget *) g_object_new (GTK_TYPE_RECENT_CHOOSER_WIDGET, "recent-manager", manager, nullptr);
}

static GtkWidget *dialog_new_valist (const gchar *title, GtkWindow *parent, GtkRecentManager *manager, const gchar *first, va_list ap)
{
  auto *d = (GtkWidget *) g_object_new (GTK_TYPE_RECENT_CHOOSER_DIALOG, "recent-manager", manager, nullptr);
  if (title) gtk_window_set_title (GTK_WINDOW (d), title);
  if (parent) gtk_window_set_transient_for (GTK_WINDOW (d), parent);
  for (const gchar *text = first; text; text = va_arg (ap, const gchar *)) {
    gint id = va_arg (ap, gint);
    gtk_dialog_add_button (GTK_DIALOG (d), text, id);
  }
  return d;
}
GtkWidget *gtk_recent_chooser_dialog_new (const gchar *title, GtkWindow *parent, const gchar *first_button_text, ...)
{
  va_list ap;
  va_start (ap, first_button_text);
  GtkWidget *d = dialog_new_valist (title, parent, nullptr, first_button_text, ap);
  va_end (ap);
  return d;
}
GtkWidget *gtk_recent_chooser_dialog_new_for_manager (const gchar *title, GtkWindow *parent, GtkRecentManager *manager,
                                                      const gchar *first_button_text, ...)
{
  va_list ap;
  va_start (ap, first_button_text);
  GtkWidget *d = dialog_new_valist (title, parent, manager, first_button_text, ap);
  va_end (ap);
  return d;
}

GtkWidget *gtk_recent_chooser_menu_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_RECENT_CHOOSER_MENU, nullptr); }
GtkWidget *gtk_recent_chooser_menu_new_for_manager (GtkRecentManager *manager)
{
  return (GtkWidget *) g_object_new (GTK_TYPE_RECENT_CHOOSER_MENU, "recent-manager", manager, nullptr);
}
gboolean gtk_recent_chooser_menu_get_show_numbers (GtkRecentChooserMenu *menu) { return ch (menu)->show_numbers; }
void gtk_recent_chooser_menu_set_show_numbers (GtkRecentChooserMenu *menu, gboolean show_numbers)
{
  Chooser *c = ch (menu);
  if (c->show_numbers == (show_numbers ? true : false)) return;
  c->show_numbers = show_numbers;
  chooser_reload (c);
}

} /* extern "C" */
