/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GtkRecentManager and GtkRecentInfo: recently used files, kept where GTK
 * keeps them ($XDG_DATA_HOME/recently-used.xbel, a GBookmarkFile), so the
 * list is shared with GTK, Qt/KDE and other desktop programs. Changes made
 * by other programs are seen through a file monitor.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <string.h>

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

struct _GtkRecentManager {
  GObject parent_instance;
  gchar *filename;
  GBookmarkFile *bookmarks;
  GFileMonitor *monitor;
  guint save_id;
  bool dirty;
};
typedef struct { GObjectClass parent_class; void (*changed) (GtkRecentManager *); } GtkRecentManagerClass;

struct _GtkRecentInfo {
  gint ref_count;
  gchar *uri, *display_name, *description, *mime_type;
  time_t added, modified, visited;
  gboolean is_private;
  gchar **groups;
  struct App { gchar *name, *exec; guint count; time_t stamp; };
  App *apps;
  gsize n_apps;
};

G_DEFINE_TYPE (GtkRecentManager, gtk_recent_manager, G_TYPE_OBJECT)

enum { PROP_0, PROP_FILENAME, PROP_SIZE };
static guint changed_signal;

static time_t dt_time (GDateTime *dt) { return dt ? (time_t) g_date_time_to_unix (dt) : (time_t) -1; }

static void manager_load (GtkRecentManager *m)
{
  if (m->bookmarks) g_bookmark_file_free (m->bookmarks);
  m->bookmarks = g_bookmark_file_new ();
  GError *e = nullptr;
  if (!g_bookmark_file_load_from_file (m->bookmarks, m->filename, &e)) {
    if (!g_error_matches (e, G_FILE_ERROR, G_FILE_ERROR_NOENT))
      g_warning ("Attempting to read the recently used resources file at '%s', but the parser failed: %s.", m->filename, e->message);
    g_error_free (e);
  }
}

static gboolean manager_save (gpointer data)
{
  auto *m = (GtkRecentManager *) data;
  m->save_id = 0;
  if (!m->dirty) return G_SOURCE_REMOVE;
  m->dirty = false;
  gchar *dir = g_path_get_dirname (m->filename);
  g_mkdir_with_parents (dir, 0700);
  g_free (dir);
  GError *e = nullptr;
  if (!g_bookmark_file_to_file (m->bookmarks, m->filename, &e)) {
    g_warning ("Attempting to store changes into '%s', but failed: %s", m->filename, e->message);
    g_error_free (e);
  } else {
    g_chmod (m->filename, 0600);
  }
  g_signal_emit (m, changed_signal, 0);
  return G_SOURCE_REMOVE;
}

/* writes are batched, as in GTK: one save (and one "changed") per burst */
static void manager_changed (GtkRecentManager *m)
{
  m->dirty = true;
  if (!m->save_id) m->save_id = g_timeout_add (250, manager_save, m);
}

static void monitor_changed (GFileMonitor *, GFile *, GFile *, GFileMonitorEvent ev, gpointer data)
{
  auto *m = (GtkRecentManager *) data;
  if (ev != G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT && ev != G_FILE_MONITOR_EVENT_CREATED && ev != G_FILE_MONITOR_EVENT_DELETED) return;
  if (m->dirty) return;   /* ours, about to be written */
  manager_load (m);
  g_signal_emit (m, changed_signal, 0);
}

static void manager_set_filename (GtkRecentManager *m, const gchar *filename)
{
  if (m->monitor) { g_file_monitor_cancel (m->monitor); g_clear_object (&m->monitor); }
  g_free (m->filename);
  m->filename = filename ? g_strdup (filename) : g_build_filename (g_get_user_data_dir (), "recently-used.xbel", nullptr);
  manager_load (m);
  GFile *f = g_file_new_for_path (m->filename);
  m->monitor = g_file_monitor_file (f, G_FILE_MONITOR_NONE, nullptr, nullptr);
  g_object_unref (f);
  if (m->monitor) g_signal_connect (m->monitor, "changed", G_CALLBACK (monitor_changed), m);
}

static void gtk_recent_manager_init (GtkRecentManager *) {}

static void manager_constructed (GObject *o)
{
  G_OBJECT_CLASS (gtk_recent_manager_parent_class)->constructed (o);
  auto *m = (GtkRecentManager *) o;
  if (!m->filename) manager_set_filename (m, nullptr);
}

static void manager_finalize (GObject *o)
{
  auto *m = (GtkRecentManager *) o;
  if (m->save_id) { g_source_remove (m->save_id); m->save_id = 0; manager_save (m); }
  if (m->monitor) { g_file_monitor_cancel (m->monitor); g_object_unref (m->monitor); }
  if (m->bookmarks) g_bookmark_file_free (m->bookmarks);
  g_free (m->filename);
  G_OBJECT_CLASS (gtk_recent_manager_parent_class)->finalize (o);
}

static void manager_set_property (GObject *o, guint id, const GValue *v, GParamSpec *ps)
{
  if (id == PROP_FILENAME) manager_set_filename ((GtkRecentManager *) o, g_value_get_string (v));
  else G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, ps);
}

static void manager_get_property (GObject *o, guint id, GValue *v, GParamSpec *ps)
{
  auto *m = (GtkRecentManager *) o;
  if (id == PROP_FILENAME) g_value_set_string (v, m->filename);
  else if (id == PROP_SIZE) g_value_set_int (v, m->bookmarks ? g_bookmark_file_get_size (m->bookmarks) : 0);
  else G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, ps);
}

static void gtk_recent_manager_class_init (GtkRecentManagerClass *k)
{
  GObjectClass *oc = G_OBJECT_CLASS (k);
  oc->constructed = manager_constructed;
  oc->finalize = manager_finalize;
  oc->set_property = manager_set_property;
  oc->get_property = manager_get_property;
  g_object_class_install_property (oc, PROP_FILENAME, g_param_spec_string ("filename", nullptr, nullptr, nullptr,
                                                                           (GParamFlags) (RW | G_PARAM_CONSTRUCT_ONLY)));
  g_object_class_install_property (oc, PROP_SIZE, g_param_spec_int ("size", nullptr, nullptr, -1, G_MAXINT, 0,
                                                                    (GParamFlags) (G_PARAM_READABLE | G_PARAM_STATIC_STRINGS)));
  changed_signal = g_signal_new ("changed", G_TYPE_FROM_CLASS (k), G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkRecentManagerClass, changed),
                                 nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

static GtkRecentInfo *info_new (GtkRecentManager *m, const gchar *uri)
{
  GBookmarkFile *b = m->bookmarks;
  auto *i = g_new0 (GtkRecentInfo, 1);
  i->ref_count = 1;
  i->uri = g_strdup (uri);
  i->display_name = g_bookmark_file_get_title (b, uri, nullptr);
  i->description = g_bookmark_file_get_description (b, uri, nullptr);
  i->mime_type = g_bookmark_file_get_mime_type (b, uri, nullptr);
  if (!i->mime_type) i->mime_type = g_strdup ("application/octet-stream");
  i->added = dt_time (g_bookmark_file_get_added_date_time (b, uri, nullptr));
  i->modified = dt_time (g_bookmark_file_get_modified_date_time (b, uri, nullptr));
  i->visited = dt_time (g_bookmark_file_get_visited_date_time (b, uri, nullptr));
  i->is_private = g_bookmark_file_get_is_private (b, uri, nullptr);
  i->groups = g_bookmark_file_get_groups (b, uri, nullptr, nullptr);
  gsize n = 0;
  gchar **apps = g_bookmark_file_get_applications (b, uri, &n, nullptr);
  i->apps = g_new0 (GtkRecentInfo::App, n ? n : 1);
  for (gsize k = 0; k < n; k++) {
    GDateTime *stamp = nullptr;
    gchar *exec = nullptr;
    guint count = 0;
    if (g_bookmark_file_get_application_info (b, uri, apps[k], &exec, &count, &stamp, nullptr)) {
      i->apps[i->n_apps++] = { g_strdup (apps[k]), exec, count, dt_time (stamp) };
    }
  }
  g_strfreev (apps);
  return i;
}

static const gchar *app_name ()
{
  const gchar *n = g_get_application_name ();
  return n ? n : (g_get_prgname () ? g_get_prgname () : "unknown");
}

extern "C" {

GQuark gtk_recent_manager_error_quark (void) { return g_quark_from_static_string ("gtk-recent-manager-error-quark"); }

GtkRecentManager *gtk_recent_manager_new (void) { return (GtkRecentManager *) g_object_new (gtk_recent_manager_get_type (), nullptr); }

GtkRecentManager *gtk_recent_manager_get_default (void)
{
  static GtkRecentManager *m = gtk_recent_manager_new ();
  return m;
}

gboolean gtk_recent_manager_add_full (GtkRecentManager *m, const gchar *uri, const GtkRecentData *data)
{
  g_return_val_if_fail (uri && data, FALSE);
  if (!data->mime_type || !data->app_name || !data->app_exec) {
    g_warning ("Attempting to add '%s' to the list of recently used resources, but not all of mime_type, app_name and app_exec were given", uri);
    return FALSE;
  }
  GBookmarkFile *b = m->bookmarks;
  if (data->display_name) g_bookmark_file_set_title (b, uri, data->display_name);
  if (data->description) g_bookmark_file_set_description (b, uri, data->description);
  g_bookmark_file_set_mime_type (b, uri, data->mime_type);
  for (gchar **g = data->groups; g && *g; g++) g_bookmark_file_add_group (b, uri, *g);
  g_bookmark_file_add_application (b, uri, data->app_name, data->app_exec);
  g_bookmark_file_set_is_private (b, uri, data->is_private);
  manager_changed (m);
  return TRUE;
}

gboolean gtk_recent_manager_add_item (GtkRecentManager *m, const gchar *uri)
{
  g_return_val_if_fail (uri, FALSE);
  GtkRecentData d = {};
  gchar *mime = nullptr;
  /* the type from the name (GTK asks GIO asynchronously; this is the same answer) */
  gchar *path = g_filename_from_uri (uri, nullptr, nullptr);
  gchar *ctype = g_content_type_guess (path ? path : uri, nullptr, 0, nullptr);
  mime = ctype ? g_content_type_get_mime_type (ctype) : nullptr;
  g_free (ctype);
  g_free (path);
  d.mime_type = mime ? mime : (gchar *) "application/octet-stream";
  d.app_name = (gchar *) app_name ();
  gchar *exec = g_strjoin (" ", g_get_prgname () ? g_get_prgname () : "unknown", "%u", nullptr);
  d.app_exec = exec;
  gboolean ok = gtk_recent_manager_add_full (m, uri, &d);
  g_free (exec);
  g_free (mime);
  return ok;
}

gboolean gtk_recent_manager_remove_item (GtkRecentManager *m, const gchar *uri, GError **error)
{
  if (!g_bookmark_file_remove_item (m->bookmarks, uri, nullptr)) {
    g_set_error (error, GTK_RECENT_MANAGER_ERROR, GTK_RECENT_MANAGER_ERROR_NOT_FOUND,
                 "Unable to find an item with URI '%s'", uri);
    return FALSE;
  }
  manager_changed (m);
  return TRUE;
}

gboolean gtk_recent_manager_has_item (GtkRecentManager *m, const gchar *uri) { return g_bookmark_file_has_item (m->bookmarks, uri); }

GtkRecentInfo *gtk_recent_manager_lookup_item (GtkRecentManager *m, const gchar *uri, GError **error)
{
  if (!g_bookmark_file_has_item (m->bookmarks, uri)) {
    g_set_error (error, GTK_RECENT_MANAGER_ERROR, GTK_RECENT_MANAGER_ERROR_NOT_FOUND,
                 "Unable to find an item with URI '%s'", uri);
    return nullptr;
  }
  return info_new (m, uri);
}

gboolean gtk_recent_manager_move_item (GtkRecentManager *m, const gchar *uri, const gchar *new_uri, GError **error)
{
  GError *e = nullptr;
  if (!g_bookmark_file_move_item (m->bookmarks, uri, new_uri, &e)) {
    g_error_free (e);
    g_set_error (error, GTK_RECENT_MANAGER_ERROR, GTK_RECENT_MANAGER_ERROR_NOT_FOUND,
                 "Unable to find an item with URI '%s'", uri);
    return FALSE;
  }
  manager_changed (m);
  return TRUE;
}

GList *gtk_recent_manager_get_items (GtkRecentManager *m)
{
  gsize n = 0;
  gchar **uris = g_bookmark_file_get_uris (m->bookmarks, &n);
  GList *l = nullptr;
  for (gsize k = 0; k < n; k++) l = g_list_prepend (l, info_new (m, uris[k]));
  g_strfreev (uris);
  return g_list_reverse (l);
}

gint gtk_recent_manager_purge_items (GtkRecentManager *m, GError **)
{
  gint n = g_bookmark_file_get_size (m->bookmarks);
  g_bookmark_file_free (m->bookmarks);
  m->bookmarks = g_bookmark_file_new ();
  manager_changed (m);
  return n;
}

GtkRecentInfo *gtk_recent_info_ref (GtkRecentInfo *i) { g_atomic_int_inc (&i->ref_count); return i; }
void gtk_recent_info_unref (GtkRecentInfo *i)
{
  if (!i || !g_atomic_int_dec_and_test (&i->ref_count)) return;
  g_free (i->uri);
  g_free (i->display_name);
  g_free (i->description);
  g_free (i->mime_type);
  g_strfreev (i->groups);
  for (gsize k = 0; k < i->n_apps; k++) { g_free (i->apps[k].name); g_free (i->apps[k].exec); }
  g_free (i->apps);
  g_free (i);
}
G_DEFINE_BOXED_TYPE (GtkRecentInfo, gtk_recent_info, gtk_recent_info_ref, gtk_recent_info_unref)

const gchar *gtk_recent_info_get_uri (GtkRecentInfo *i) { return i->uri; }
const gchar *gtk_recent_info_get_display_name (GtkRecentInfo *i)
{
  if (!i->display_name) i->display_name = gtk_recent_info_get_short_name (i);
  return i->display_name;
}
const gchar *gtk_recent_info_get_description (GtkRecentInfo *i) { return i->description; }
const gchar *gtk_recent_info_get_mime_type (GtkRecentInfo *i) { return i->mime_type; }
time_t gtk_recent_info_get_added (GtkRecentInfo *i) { return i->added; }
time_t gtk_recent_info_get_modified (GtkRecentInfo *i) { return i->modified; }
time_t gtk_recent_info_get_visited (GtkRecentInfo *i) { return i->visited; }
GDateTime *gtkqt_recent_info_get_added_dt (GtkRecentInfo *i) { return i->added < 0 ? nullptr : g_date_time_new_from_unix_utc (i->added); }
GDateTime *gtkqt_recent_info_get_modified_dt (GtkRecentInfo *i) { return i->modified < 0 ? nullptr : g_date_time_new_from_unix_utc (i->modified); }
GDateTime *gtkqt_recent_info_get_visited_dt (GtkRecentInfo *i) { return i->visited < 0 ? nullptr : g_date_time_new_from_unix_utc (i->visited); }
gboolean gtk_recent_info_get_private_hint (GtkRecentInfo *i) { return i->is_private; }
gboolean gtk_recent_info_has_group (GtkRecentInfo *i, const gchar *group)
{
  for (gchar **g = i->groups; g && *g; g++)
    if (!strcmp (*g, group)) return TRUE;
  return FALSE;
}
gchar **gtk_recent_info_get_groups (GtkRecentInfo *i, gsize *length)
{
  if (length) *length = i->groups ? g_strv_length (i->groups) : 0;
  return g_strdupv (i->groups);
}
gboolean gtk_recent_info_has_application (GtkRecentInfo *i, const gchar *app)
{
  for (gsize k = 0; k < i->n_apps; k++)
    if (!strcmp (i->apps[k].name, app)) return TRUE;
  return FALSE;
}
gchar **gtk_recent_info_get_applications (GtkRecentInfo *i, gsize *length)
{
  gchar **v = g_new0 (gchar *, i->n_apps + 1);
  for (gsize k = 0; k < i->n_apps; k++) v[k] = g_strdup (i->apps[k].name);
  if (length) *length = i->n_apps;
  return v;
}
gboolean gtk_recent_info_get_application_info (GtkRecentInfo *i, const gchar *app, const gchar **app_exec, guint *count, time_t *stamp)
{
  for (gsize k = 0; k < i->n_apps; k++)
    if (!strcmp (i->apps[k].name, app)) {
      if (app_exec) *app_exec = i->apps[k].exec;
      if (count) *count = i->apps[k].count;
      if (stamp) *stamp = i->apps[k].stamp;
      return TRUE;
    }
  return FALSE;
}
gchar *gtk_recent_info_last_application (GtkRecentInfo *i)
{
  const GtkRecentInfo::App *best = nullptr;
  for (gsize k = 0; k < i->n_apps; k++)
    if (!best || i->apps[k].stamp > best->stamp) best = &i->apps[k];
  return best ? g_strdup (best->name) : nullptr;
}
gboolean gtk_recent_info_is_local (GtkRecentInfo *i) { return g_str_has_prefix (i->uri, "file://"); }
gboolean gtk_recent_info_exists (GtkRecentInfo *i)
{
  if (!gtk_recent_info_is_local (i)) return TRUE;
  gchar *path = g_filename_from_uri (i->uri, nullptr, nullptr);
  gboolean ok = path && g_file_test (path, G_FILE_TEST_EXISTS);
  g_free (path);
  return ok;
}
gint gtk_recent_info_get_age (GtkRecentInfo *i)
{
  if (i->modified < 0) return -1;
  return (gint) ((time (nullptr) - i->modified) / (60 * 60 * 24));
}
gchar *gtk_recent_info_get_short_name (GtkRecentInfo *i)
{
  GFile *f = g_file_new_for_uri (i->uri);
  gchar *base = g_file_get_basename (f);
  g_object_unref (f);
  gchar *name = base ? g_filename_display_name (base) : g_strdup (i->uri);
  g_free (base);
  return name;
}
gchar *gtk_recent_info_get_uri_display (GtkRecentInfo *i)
{
  if (gtk_recent_info_is_local (i)) {
    gchar *path = g_filename_from_uri (i->uri, nullptr, nullptr);
    gchar *d = path ? g_filename_display_name (path) : nullptr;
    g_free (path);
    return d;
  }
  return g_uri_unescape_string (i->uri, nullptr);
}
gboolean gtk_recent_info_match (GtkRecentInfo *a, GtkRecentInfo *b) { return a == b || !strcmp (a->uri, b->uri); }
GIcon *gtk_recent_info_get_gicon (GtkRecentInfo *i)
{
  gchar *ctype = g_content_type_from_mime_type (i->mime_type);
  GIcon *icon = ctype ? g_content_type_get_icon (ctype) : nullptr;
  g_free (ctype);
  return icon;
}
GAppInfo *gtk_recent_info_create_app_info (GtkRecentInfo *i, const gchar *app, GError **error)
{
  gchar *name = app ? g_strdup (app) : gtk_recent_info_last_application (i);
  GAppInfo *ai = nullptr;
  for (gsize k = 0; name && k < i->n_apps; k++)
    if (!strcmp (i->apps[k].name, name)) {
      /* the stored command line, with its %u / %f for the item */
      ai = g_app_info_create_from_commandline (i->apps[k].exec, name, G_APP_INFO_CREATE_SUPPORTS_URIS, error);
      break;
    }
  g_free (name);
  return ai;
}

} /* extern "C" */
