/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GtkAction, GtkToggleAction, GtkRadioAction, GtkActionGroup, GtkUIManager
 * and GtkActivatable (GTK 2.4 - 3.x), after GTK 2.24's behaviour: public
 * instance and class structures with their virtual functions, so programs
 * subclass them (GIMP 2.10 builds its whole menu system on them).
 *
 * Proxies (menu items, tool items, buttons) follow their action through
 * GtkActivatable; the UI manager keeps GTK's merge tree (nodes referenced
 * by merge ids, placeholders, smart separators, menus hidden when empty)
 * and turns it into widgets on idle or when asked.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <QtWidgets>
#include <QXmlStreamReader>
#include <QFile>

/* ======================================================================
 * GtkActivatable
 * ====================================================================== */
typedef GtkActivatableIface GtkActivatableInterface;
G_DEFINE_INTERFACE (GtkActivatable, gtk_activatable, G_TYPE_OBJECT)
static void gtk_activatable_default_init (GtkActivatableInterface *) {}

static GQuark q_related (void) { static GQuark q = g_quark_from_static_string ("gtk-related-action"); return q; }
static GQuark q_proxy_action (void) { static GQuark q = g_quark_from_static_string ("gtk-action"); return q; }
static GQuark q_no_appearance (void) { static GQuark q = g_quark_from_static_string ("gtkqt-no-action-appearance"); return q; }
static GQuark q_activate_handler (void) { static GQuark q = g_quark_from_static_string ("gtkqt-action-activate-handler"); return q; }
static GQuark q_destroy_handler (void) { static GQuark q = g_quark_from_static_string ("gtkqt-action-destroy-handler"); return q; }

/* ======================================================================
 * GtkAction
 * ====================================================================== */
struct _GtkActionPrivate {
  gchar *name, *label, *short_label, *tooltip, *stock_id, *icon_name;
  GIcon *gicon;
  gboolean sensitive, visible, label_set, short_label_set;
  gboolean visible_horizontal, visible_vertical, visible_overflown, is_important, hide_if_empty, always_show_image;
  gint activate_blocked;
  GtkActionGroup *action_group;   /* not referenced (the group holds the action) */
  GSList *proxies;
  GClosure *accel_closure;
  GQuark accel_quark;
  GtkAccelGroup *accel_group;
  gint accel_count;
};
struct _GtkToggleActionPrivate { gboolean active, draw_as_radio; };
struct _GtkRadioActionPrivate { GSList *group; gint value; };

enum {
  A_PROP_0, A_PROP_NAME, A_PROP_LABEL, A_PROP_SHORT_LABEL, A_PROP_TOOLTIP, A_PROP_STOCK_ID, A_PROP_ICON_NAME, A_PROP_GICON,
  A_PROP_VISIBLE_HORIZONTAL, A_PROP_VISIBLE_VERTICAL, A_PROP_VISIBLE_OVERFLOWN, A_PROP_IS_IMPORTANT, A_PROP_HIDE_IF_EMPTY,
  A_PROP_SENSITIVE, A_PROP_VISIBLE, A_PROP_ACTION_GROUP, A_PROP_ALWAYS_SHOW_IMAGE
};
static guint s_action_activate;

G_DEFINE_TYPE_WITH_CODE (GtkAction, gtk_action, G_TYPE_OBJECT, G_ADD_PRIVATE (GtkAction))
static GtkActionPrivate *ap (gpointer a) { return GTK_ACTION (a)->private_data; }

static gboolean closure_accel_activate_cb (GtkAction *action)
{
  if (!gtk_action_is_sensitive (action)) return FALSE;
  _gtk_action_emit_activate (action);
  return TRUE;
}
static void closure_accel_activate (GClosure *closure, GValue *ret, guint, const GValue *, gpointer, gpointer)
{
  gboolean done = closure_accel_activate_cb (GTK_ACTION (closure->data));
  if (ret && G_VALUE_HOLDS_BOOLEAN (ret)) g_value_set_boolean (ret, done);
}

static void gtk_action_init (GtkAction *a)
{
  a->private_data = (GtkActionPrivate *) gtk_action_get_instance_private (a);
  GtkActionPrivate *p = a->private_data;
  p->sensitive = p->visible = TRUE;
  p->visible_horizontal = p->visible_vertical = p->hide_if_empty = TRUE;
  p->accel_closure = g_closure_new_object (sizeof (GClosure), G_OBJECT (a));
  g_closure_set_marshal (p->accel_closure, closure_accel_activate);
  g_closure_ref (p->accel_closure);
  g_closure_sink (p->accel_closure);
}

static void action_dispose (GObject *o)
{
  GtkActionPrivate *p = ap (o);
  g_clear_object (&p->accel_group);
  G_OBJECT_CLASS (gtk_action_parent_class)->dispose (o);
}
static void action_finalize (GObject *o)
{
  GtkActionPrivate *p = ap (o);
  g_free (p->name); g_free (p->label); g_free (p->short_label); g_free (p->tooltip);
  g_free (p->stock_id); g_free (p->icon_name);
  g_clear_object (&p->gicon);
  g_slist_free (p->proxies);
  g_closure_unref (p->accel_closure);
  G_OBJECT_CLASS (gtk_action_parent_class)->finalize (o);
}

static void action_set_property (GObject *o, guint id, const GValue *v, GParamSpec *pspec)
{
  GtkAction *a = GTK_ACTION (o);
  switch (id) {
  case A_PROP_NAME: g_free (ap (a)->name); ap (a)->name = g_value_dup_string (v); break;
  case A_PROP_LABEL: gtk_action_set_label (a, g_value_get_string (v)); break;
  case A_PROP_SHORT_LABEL: gtk_action_set_short_label (a, g_value_get_string (v)); break;
  case A_PROP_TOOLTIP: gtk_action_set_tooltip (a, g_value_get_string (v)); break;
  case A_PROP_STOCK_ID: gtk_action_set_stock_id (a, g_value_get_string (v)); break;
  case A_PROP_ICON_NAME: gtk_action_set_icon_name (a, g_value_get_string (v)); break;
  case A_PROP_GICON: gtk_action_set_gicon (a, (GIcon *) g_value_get_object (v)); break;
  case A_PROP_VISIBLE_HORIZONTAL: gtk_action_set_visible_horizontal (a, g_value_get_boolean (v)); break;
  case A_PROP_VISIBLE_VERTICAL: gtk_action_set_visible_vertical (a, g_value_get_boolean (v)); break;
  case A_PROP_VISIBLE_OVERFLOWN: ap (a)->visible_overflown = g_value_get_boolean (v); break;
  case A_PROP_IS_IMPORTANT: gtk_action_set_is_important (a, g_value_get_boolean (v)); break;
  case A_PROP_HIDE_IF_EMPTY: ap (a)->hide_if_empty = g_value_get_boolean (v); break;
  case A_PROP_SENSITIVE: gtk_action_set_sensitive (a, g_value_get_boolean (v)); break;
  case A_PROP_VISIBLE: gtk_action_set_visible (a, g_value_get_boolean (v)); break;
  case A_PROP_ACTION_GROUP: ap (a)->action_group = (GtkActionGroup *) g_value_get_object (v); break;
  case A_PROP_ALWAYS_SHOW_IMAGE: gtk_action_set_always_show_image (a, g_value_get_boolean (v)); break;
  default: G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, pspec);
  }
}
static void action_get_property (GObject *o, guint id, GValue *v, GParamSpec *pspec)
{
  GtkActionPrivate *p = ap (o);
  switch (id) {
  case A_PROP_NAME: g_value_set_string (v, p->name); break;
  case A_PROP_LABEL: g_value_set_string (v, p->label); break;
  case A_PROP_SHORT_LABEL: g_value_set_string (v, p->short_label); break;
  case A_PROP_TOOLTIP: g_value_set_string (v, p->tooltip); break;
  case A_PROP_STOCK_ID: g_value_set_string (v, p->stock_id); break;
  case A_PROP_ICON_NAME: g_value_set_string (v, p->icon_name); break;
  case A_PROP_GICON: g_value_set_object (v, p->gicon); break;
  case A_PROP_VISIBLE_HORIZONTAL: g_value_set_boolean (v, p->visible_horizontal); break;
  case A_PROP_VISIBLE_VERTICAL: g_value_set_boolean (v, p->visible_vertical); break;
  case A_PROP_VISIBLE_OVERFLOWN: g_value_set_boolean (v, p->visible_overflown); break;
  case A_PROP_IS_IMPORTANT: g_value_set_boolean (v, p->is_important); break;
  case A_PROP_HIDE_IF_EMPTY: g_value_set_boolean (v, p->hide_if_empty); break;
  case A_PROP_SENSITIVE: g_value_set_boolean (v, p->sensitive); break;
  case A_PROP_VISIBLE: g_value_set_boolean (v, p->visible); break;
  case A_PROP_ACTION_GROUP: g_value_set_object (v, p->action_group); break;
  case A_PROP_ALWAYS_SHOW_IMAGE: g_value_set_boolean (v, p->always_show_image); break;
  default: G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, pspec);
  }
}

static GtkWidget *action_real_create_menu_item (GtkAction *a)
{
  return GTK_WIDGET (g_object_new (GTK_ACTION_GET_CLASS (a)->menu_item_type, nullptr));
}
static GtkWidget *action_real_create_tool_item (GtkAction *a)
{
  return GTK_WIDGET (g_object_new (GTK_ACTION_GET_CLASS (a)->toolbar_item_type, nullptr));
}
static void action_real_connect_proxy (GtkAction *a, GtkWidget *proxy)
{
  ap (a)->proxies = g_slist_prepend (ap (a)->proxies, proxy);
  if (ap (a)->action_group) _gtk_action_group_emit_connect_proxy (ap (a)->action_group, a, proxy);
}
static void action_real_disconnect_proxy (GtkAction *a, GtkWidget *proxy)
{
  ap (a)->proxies = g_slist_remove (ap (a)->proxies, proxy);
  if (ap (a)->action_group) _gtk_action_group_emit_disconnect_proxy (ap (a)->action_group, a, proxy);
}

#define RWS (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)
static void gtk_action_class_init (GtkActionClass *klass)
{
  GObjectClass *oc = G_OBJECT_CLASS (klass);
  oc->dispose = action_dispose;
  oc->finalize = action_finalize;
  oc->set_property = action_set_property;
  oc->get_property = action_get_property;
  klass->menu_item_type = GTK_TYPE_IMAGE_MENU_ITEM;
  klass->toolbar_item_type = GTK_TYPE_TOOL_BUTTON;
  klass->create_menu_item = action_real_create_menu_item;
  klass->create_tool_item = action_real_create_tool_item;
  klass->connect_proxy = action_real_connect_proxy;
  klass->disconnect_proxy = action_real_disconnect_proxy;
  g_object_class_install_property (oc, A_PROP_NAME, g_param_spec_string ("name", nullptr, nullptr, nullptr, (GParamFlags) (RWS | G_PARAM_CONSTRUCT_ONLY)));
  g_object_class_install_property (oc, A_PROP_LABEL, g_param_spec_string ("label", nullptr, nullptr, nullptr, RWS));
  g_object_class_install_property (oc, A_PROP_SHORT_LABEL, g_param_spec_string ("short-label", nullptr, nullptr, nullptr, RWS));
  g_object_class_install_property (oc, A_PROP_TOOLTIP, g_param_spec_string ("tooltip", nullptr, nullptr, nullptr, RWS));
  g_object_class_install_property (oc, A_PROP_STOCK_ID, g_param_spec_string ("stock-id", nullptr, nullptr, nullptr, RWS));
  g_object_class_install_property (oc, A_PROP_ICON_NAME, g_param_spec_string ("icon-name", nullptr, nullptr, nullptr, RWS));
  g_object_class_install_property (oc, A_PROP_GICON, g_param_spec_object ("gicon", nullptr, nullptr, G_TYPE_ICON, RWS));
  g_object_class_install_property (oc, A_PROP_VISIBLE_HORIZONTAL, g_param_spec_boolean ("visible-horizontal", nullptr, nullptr, TRUE, RWS));
  g_object_class_install_property (oc, A_PROP_VISIBLE_VERTICAL, g_param_spec_boolean ("visible-vertical", nullptr, nullptr, TRUE, RWS));
  g_object_class_install_property (oc, A_PROP_VISIBLE_OVERFLOWN, g_param_spec_boolean ("visible-overflown", nullptr, nullptr, TRUE, RWS));
  g_object_class_install_property (oc, A_PROP_IS_IMPORTANT, g_param_spec_boolean ("is-important", nullptr, nullptr, FALSE, RWS));
  g_object_class_install_property (oc, A_PROP_HIDE_IF_EMPTY, g_param_spec_boolean ("hide-if-empty", nullptr, nullptr, TRUE, RWS));
  g_object_class_install_property (oc, A_PROP_SENSITIVE, g_param_spec_boolean ("sensitive", nullptr, nullptr, TRUE, RWS));
  g_object_class_install_property (oc, A_PROP_VISIBLE, g_param_spec_boolean ("visible", nullptr, nullptr, TRUE, RWS));
  g_object_class_install_property (oc, A_PROP_ACTION_GROUP, g_param_spec_object ("action-group", nullptr, nullptr, GTK_TYPE_ACTION_GROUP, RWS));
  g_object_class_install_property (oc, A_PROP_ALWAYS_SHOW_IMAGE, g_param_spec_boolean ("always-show-image", nullptr, nullptr, FALSE,
                                                                                        (GParamFlags) (RWS | G_PARAM_CONSTRUCT)));
  s_action_activate = g_signal_new ("activate", G_TYPE_FROM_CLASS (klass), (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_NO_RECURSE),
                                    G_STRUCT_OFFSET (GtkActionClass, activate), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

/* ---------- GtkToggleAction ---------- */
enum { T_PROP_0, T_PROP_DRAW_AS_RADIO, T_PROP_ACTIVE };
static guint s_toggle_toggled;
G_DEFINE_TYPE_WITH_CODE (GtkToggleAction, gtk_toggle_action, GTK_TYPE_ACTION, G_ADD_PRIVATE (GtkToggleAction))
static GtkToggleActionPrivate *tp (gpointer a) { return GTK_TOGGLE_ACTION (a)->private_data; }

static void gtk_toggle_action_init (GtkToggleAction *a)
{
  a->private_data = (GtkToggleActionPrivate *) gtk_toggle_action_get_instance_private (a);
}
static void toggle_action_real_activate (GtkAction *a)
{
  tp (a)->active = !tp (a)->active;
  g_object_notify (G_OBJECT (a), "active");
  gtk_toggle_action_toggled (GTK_TOGGLE_ACTION (a));
}
static GtkWidget *toggle_action_create_menu_item (GtkAction *a)
{
  return GTK_WIDGET (g_object_new (GTK_ACTION_GET_CLASS (a)->menu_item_type, "draw-as-radio", tp (a)->draw_as_radio, nullptr));
}
static void toggle_set_property (GObject *o, guint id, const GValue *v, GParamSpec *pspec)
{
  switch (id) {
  case T_PROP_DRAW_AS_RADIO: gtk_toggle_action_set_draw_as_radio (GTK_TOGGLE_ACTION (o), g_value_get_boolean (v)); break;
  case T_PROP_ACTIVE: gtk_toggle_action_set_active (GTK_TOGGLE_ACTION (o), g_value_get_boolean (v)); break;
  default: G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, pspec);
  }
}
static void toggle_get_property (GObject *o, guint id, GValue *v, GParamSpec *pspec)
{
  switch (id) {
  case T_PROP_DRAW_AS_RADIO: g_value_set_boolean (v, tp (o)->draw_as_radio); break;
  case T_PROP_ACTIVE: g_value_set_boolean (v, tp (o)->active); break;
  default: G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, pspec);
  }
}
static void gtk_toggle_action_class_init (GtkToggleActionClass *klass)
{
  GObjectClass *oc = G_OBJECT_CLASS (klass);
  GtkActionClass *ac = GTK_ACTION_CLASS (klass);
  oc->set_property = toggle_set_property;
  oc->get_property = toggle_get_property;
  ac->activate = toggle_action_real_activate;
  ac->menu_item_type = GTK_TYPE_CHECK_MENU_ITEM;
  ac->toolbar_item_type = GTK_TYPE_TOGGLE_TOOL_BUTTON;
  ac->create_menu_item = toggle_action_create_menu_item;
  g_object_class_install_property (oc, T_PROP_DRAW_AS_RADIO, g_param_spec_boolean ("draw-as-radio", nullptr, nullptr, FALSE, RWS));
  g_object_class_install_property (oc, T_PROP_ACTIVE, g_param_spec_boolean ("active", nullptr, nullptr, FALSE, RWS));
  s_toggle_toggled = g_signal_new ("toggled", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkToggleActionClass, toggled),
                                   nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

/* ---------- GtkRadioAction ---------- */
enum { R_PROP_0, R_PROP_VALUE, R_PROP_GROUP, R_PROP_CURRENT_VALUE };
static guint s_radio_changed;
G_DEFINE_TYPE_WITH_CODE (GtkRadioAction, gtk_radio_action, GTK_TYPE_TOGGLE_ACTION, G_ADD_PRIVATE (GtkRadioAction))
static GtkRadioActionPrivate *rp (gpointer a) { return GTK_RADIO_ACTION (a)->private_data; }

static void gtk_radio_action_init (GtkRadioAction *a)
{
  a->private_data = (GtkRadioActionPrivate *) gtk_radio_action_get_instance_private (a);
  a->private_data->group = g_slist_prepend (nullptr, a);
  tp (a)->draw_as_radio = TRUE;
}
static void radio_action_finalize (GObject *o)
{
  GtkRadioAction *a = GTK_RADIO_ACTION (o);
  GSList *g = g_slist_remove (rp (a)->group, a);
  for (GSList *l = g; l; l = l->next) rp (l->data)->group = g;
  rp (a)->group = nullptr;
  G_OBJECT_CLASS (gtk_radio_action_parent_class)->finalize (o);
}
/* GTK 2.24's gtk_radio_action_activate */
static void radio_action_real_activate (GtkAction *action)
{
  GtkToggleAction *t = GTK_TOGGLE_ACTION (action);
  GSList *group = rp (action)->group;
  if (tp (t)->active) {
    for (GSList *l = group; l; l = l->next)
      if (l->data != action && tp (l->data)->active) { tp (t)->active = FALSE; break; }
    g_object_notify (G_OBJECT (action), "active");
  } else {
    tp (t)->active = TRUE;
    g_object_notify (G_OBJECT (action), "active");
    for (GSList *l = group; l; l = l->next)
      if (l->data != action && tp (l->data)->active) { _gtk_action_emit_activate (GTK_ACTION (l->data)); break; }
    GSList *copy = g_slist_copy_deep (group, (GCopyFunc) g_object_ref, nullptr);
    for (GSList *l = copy; l; l = l->next) {
      g_object_notify (G_OBJECT (l->data), "current-value");
      g_signal_emit (l->data, s_radio_changed, 0, action);
    }
    g_slist_free_full (copy, g_object_unref);
  }
  gtk_toggle_action_toggled (t);
}
static void radio_set_property (GObject *o, guint id, const GValue *v, GParamSpec *pspec)
{
  switch (id) {
  case R_PROP_VALUE: rp (o)->value = g_value_get_int (v); break;
  case R_PROP_GROUP: {
    auto *src = (GtkRadioAction *) g_value_get_object (v);
    gtk_radio_action_set_group (GTK_RADIO_ACTION (o), src ? gtk_radio_action_get_group (src) : nullptr);
    break;
  }
  case R_PROP_CURRENT_VALUE: gtk_radio_action_set_current_value (GTK_RADIO_ACTION (o), g_value_get_int (v)); break;
  default: G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, pspec);
  }
}
static void radio_get_property (GObject *o, guint id, GValue *v, GParamSpec *pspec)
{
  switch (id) {
  case R_PROP_VALUE: g_value_set_int (v, rp (o)->value); break;
  case R_PROP_CURRENT_VALUE: g_value_set_int (v, gtk_radio_action_get_current_value (GTK_RADIO_ACTION (o))); break;
  default: G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, pspec);
  }
}
static void gtk_radio_action_class_init (GtkRadioActionClass *klass)
{
  GObjectClass *oc = G_OBJECT_CLASS (klass);
  oc->finalize = radio_action_finalize;
  oc->set_property = radio_set_property;
  oc->get_property = radio_get_property;
  GTK_ACTION_CLASS (klass)->activate = radio_action_real_activate;
  /* a toggle tool button: the action, not a Qt button group, keeps the
   * members exclusive (a lone exclusive Qt button cannot be unchecked) */
  GTK_ACTION_CLASS (klass)->toolbar_item_type = GTK_TYPE_TOGGLE_TOOL_BUTTON;
  g_object_class_install_property (oc, R_PROP_VALUE, g_param_spec_int ("value", nullptr, nullptr, G_MININT, G_MAXINT, 0, RWS));
  g_object_class_install_property (oc, R_PROP_GROUP, g_param_spec_object ("group", nullptr, nullptr, GTK_TYPE_RADIO_ACTION,
                                                                          (GParamFlags) (G_PARAM_WRITABLE | G_PARAM_STATIC_STRINGS)));
  g_object_class_install_property (oc, R_PROP_CURRENT_VALUE, g_param_spec_int ("current-value", nullptr, nullptr, G_MININT, G_MAXINT, 0, RWS));
  s_radio_changed = g_signal_new ("changed", G_TYPE_FROM_CLASS (klass), (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_NO_RECURSE),
                                  G_STRUCT_OFFSET (GtkRadioActionClass, changed), nullptr, nullptr, nullptr,
                                  G_TYPE_NONE, 1, GTK_TYPE_RADIO_ACTION);
}

/* ======================================================================
 * GtkActionGroup
 * ====================================================================== */
struct _GtkActionGroupPrivate {
  gchar *name;
  gboolean sensitive, visible;
  GHashTable *actions;   /* name -> action (ref) */
  QList<GtkAction *> *order;   /* in the order they were added */
  GtkTranslateFunc translate_func;
  gpointer translate_data;
  GDestroyNotify translate_notify;
  GtkAccelGroup *accel_group;
};
enum { G_PROP_0, G_PROP_NAME, G_PROP_SENSITIVE, G_PROP_VISIBLE, G_PROP_ACCEL_GROUP };
enum { G_SIG_CONNECT_PROXY, G_SIG_DISCONNECT_PROXY, G_SIG_PRE_ACTIVATE, G_SIG_POST_ACTIVATE, G_SIG_N };
static guint s_group_signals[G_SIG_N];

G_DEFINE_TYPE_WITH_CODE (GtkActionGroup, gtk_action_group, G_TYPE_OBJECT, G_ADD_PRIVATE (GtkActionGroup))
static GtkActionGroupPrivate *gp (gpointer g) { return GTK_ACTION_GROUP (g)->private_data; }

static void gtk_action_group_init (GtkActionGroup *g)
{
  g->private_data = (GtkActionGroupPrivate *) gtk_action_group_get_instance_private (g);
  gp (g)->sensitive = gp (g)->visible = TRUE;
  gp (g)->actions = g_hash_table_new_full (g_str_hash, g_str_equal, nullptr, g_object_unref);
  gp (g)->order = new QList<GtkAction *>;
}
static void group_dispose (GObject *o)
{
  GtkActionGroupPrivate *p = gp (o);
  /* the actions lose their group before it goes */
  if (p->order) {
    QList<GtkAction *> all = *p->order;
    for (GtkAction *a : all) if (ap (a)->action_group == GTK_ACTION_GROUP (o)) ap (a)->action_group = nullptr;
  }
  g_clear_object (&p->accel_group);
  G_OBJECT_CLASS (gtk_action_group_parent_class)->dispose (o);
}
static void group_finalize (GObject *o)
{
  GtkActionGroupPrivate *p = gp (o);
  if (p->translate_notify) p->translate_notify (p->translate_data);
  g_hash_table_destroy (p->actions);
  delete p->order;
  g_free (p->name);
  G_OBJECT_CLASS (gtk_action_group_parent_class)->finalize (o);
}
static void group_set_property (GObject *o, guint id, const GValue *v, GParamSpec *pspec)
{
  GtkActionGroup *g = GTK_ACTION_GROUP (o);
  switch (id) {
  case G_PROP_NAME: g_free (gp (g)->name); gp (g)->name = g_value_dup_string (v); break;
  case G_PROP_SENSITIVE: gtk_action_group_set_sensitive (g, g_value_get_boolean (v)); break;
  case G_PROP_VISIBLE: gtk_action_group_set_visible (g, g_value_get_boolean (v)); break;
  case G_PROP_ACCEL_GROUP: gtk_action_group_set_accel_group (g, (GtkAccelGroup *) g_value_get_object (v)); break;
  default: G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, pspec);
  }
}
static void group_get_property (GObject *o, guint id, GValue *v, GParamSpec *pspec)
{
  switch (id) {
  case G_PROP_NAME: g_value_set_string (v, gp (o)->name); break;
  case G_PROP_SENSITIVE: g_value_set_boolean (v, gp (o)->sensitive); break;
  case G_PROP_VISIBLE: g_value_set_boolean (v, gp (o)->visible); break;
  case G_PROP_ACCEL_GROUP: g_value_set_object (v, gp (o)->accel_group); break;
  default: G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, pspec);
  }
}
static GtkAction *group_real_get_action (GtkActionGroup *g, const gchar *name)
{
  return name ? (GtkAction *) g_hash_table_lookup (gp (g)->actions, name) : nullptr;
}
static void gtk_action_group_class_init (GtkActionGroupClass *klass)
{
  GObjectClass *oc = G_OBJECT_CLASS (klass);
  oc->dispose = group_dispose;
  oc->finalize = group_finalize;
  oc->set_property = group_set_property;
  oc->get_property = group_get_property;
  klass->get_action = group_real_get_action;
  g_object_class_install_property (oc, G_PROP_NAME, g_param_spec_string ("name", nullptr, nullptr, nullptr, (GParamFlags) (RWS | G_PARAM_CONSTRUCT_ONLY)));
  g_object_class_install_property (oc, G_PROP_SENSITIVE, g_param_spec_boolean ("sensitive", nullptr, nullptr, TRUE, RWS));
  g_object_class_install_property (oc, G_PROP_VISIBLE, g_param_spec_boolean ("visible", nullptr, nullptr, TRUE, RWS));
  g_object_class_install_property (oc, G_PROP_ACCEL_GROUP, g_param_spec_object ("accel-group", nullptr, nullptr, gtk_accel_group_get_type (), RWS));
  GType t = G_TYPE_FROM_CLASS (klass);
  s_group_signals[G_SIG_CONNECT_PROXY] = g_signal_new ("connect-proxy", t, (GSignalFlags) 0, 0, nullptr, nullptr, nullptr,
                                                       G_TYPE_NONE, 2, GTK_TYPE_ACTION, GTK_TYPE_WIDGET);
  s_group_signals[G_SIG_DISCONNECT_PROXY] = g_signal_new ("disconnect-proxy", t, (GSignalFlags) 0, 0, nullptr, nullptr, nullptr,
                                                          G_TYPE_NONE, 2, GTK_TYPE_ACTION, GTK_TYPE_WIDGET);
  s_group_signals[G_SIG_PRE_ACTIVATE] = g_signal_new ("pre-activate", t, (GSignalFlags) 0, 0, nullptr, nullptr, nullptr,
                                                      G_TYPE_NONE, 1, GTK_TYPE_ACTION);
  s_group_signals[G_SIG_POST_ACTIVATE] = g_signal_new ("post-activate", t, (GSignalFlags) 0, 0, nullptr, nullptr, nullptr,
                                                       G_TYPE_NONE, 1, GTK_TYPE_ACTION);
}

/* ======================================================================
 * the action API
 * ====================================================================== */
extern "C" {

GtkAction *gtk_action_new (const gchar *name, const gchar *label, const gchar *tooltip, const gchar *stock_id)
{
  g_return_val_if_fail (name != nullptr, nullptr);
  return (GtkAction *) g_object_new (GTK_TYPE_ACTION, "name", name, "label", label, "tooltip", tooltip, "stock-id", stock_id, nullptr);
}

const gchar *gtk_action_get_name (GtkAction *action) { g_return_val_if_fail (GTK_IS_ACTION (action), nullptr); return ap (action)->name; }

gboolean gtk_action_is_sensitive (GtkAction *action)
{
  g_return_val_if_fail (GTK_IS_ACTION (action), FALSE);
  return ap (action)->sensitive && (!ap (action)->action_group || gtk_action_group_get_sensitive (ap (action)->action_group));
}
gboolean gtk_action_get_sensitive (GtkAction *action) { return ap (action)->sensitive; }
void gtk_action_set_sensitive (GtkAction *action, gboolean sensitive)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  sensitive = sensitive != FALSE;
  if (ap (action)->sensitive == sensitive) return;
  ap (action)->sensitive = sensitive;
  g_object_notify (G_OBJECT (action), "sensitive");
}

gboolean gtk_action_is_visible (GtkAction *action)
{
  g_return_val_if_fail (GTK_IS_ACTION (action), FALSE);
  return ap (action)->visible && (!ap (action)->action_group || gtk_action_group_get_visible (ap (action)->action_group));
}
gboolean gtk_action_get_visible (GtkAction *action) { return ap (action)->visible; }
void gtk_action_set_visible (GtkAction *action, gboolean visible)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  visible = visible != FALSE;
  if (ap (action)->visible == visible) return;
  ap (action)->visible = visible;
  g_object_notify (G_OBJECT (action), "visible");
}

void _gtk_action_emit_activate (GtkAction *action)
{
  GtkActionGroup *group = ap (action)->action_group;
  g_object_ref (action);
  if (group) { g_object_ref (group); _gtk_action_group_emit_pre_activate (group, action); }
  g_signal_emit (action, s_action_activate, 0);
  if (group) { _gtk_action_group_emit_post_activate (group, action); g_object_unref (group); }
  g_object_unref (action);
}

void gtk_action_activate (GtkAction *action)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  if (ap (action)->activate_blocked) return;
  if (gtk_action_is_sensitive (action)) _gtk_action_emit_activate (action);
}

void gtk_action_block_activate (GtkAction *action) { ap (action)->activate_blocked++; }
void gtk_action_unblock_activate (GtkAction *action) { if (ap (action)->activate_blocked > 0) ap (action)->activate_blocked--; }

void gtk_action_block_activate_from (GtkAction *action, GtkWidget *proxy)
{
  (void) action;
  if (gulong id = GPOINTER_TO_SIZE (g_object_get_qdata (G_OBJECT (proxy), q_activate_handler ()))) g_signal_handler_block (proxy, id);
}
void gtk_action_unblock_activate_from (GtkAction *action, GtkWidget *proxy)
{
  (void) action;
  if (gulong id = GPOINTER_TO_SIZE (g_object_get_qdata (G_OBJECT (proxy), q_activate_handler ()))) g_signal_handler_unblock (proxy, id);
}

static GtkWidget *image_for (const gchar *stock_id, GIcon *gicon, const gchar *icon_name, GtkIconSize size)
{
  if (stock_id && *stock_id) return gtk_image_new_from_stock (stock_id, size);
  if (gicon) return gtk_image_new_from_gicon (gicon, size);
  if (icon_name && *icon_name) return gtk_image_new_from_icon_name (icon_name, size);
  return nullptr;
}

GtkWidget *gtk_action_create_icon (GtkAction *action, GtkIconSize icon_size)
{
  g_return_val_if_fail (GTK_IS_ACTION (action), nullptr);
  return image_for (ap (action)->stock_id, ap (action)->gicon, ap (action)->icon_name, icon_size);
}

GtkWidget *gtk_action_create_menu_item (GtkAction *action)
{
  g_return_val_if_fail (GTK_IS_ACTION (action), nullptr);
  GtkWidget *item = GTK_ACTION_GET_CLASS (action)->create_menu_item (action);
  gtk_activatable_set_use_action_appearance (GTK_ACTIVATABLE (item), TRUE);
  gtk_activatable_set_related_action (GTK_ACTIVATABLE (item), action);
  return item;
}

GtkWidget *gtk_action_create_tool_item (GtkAction *action)
{
  g_return_val_if_fail (GTK_IS_ACTION (action), nullptr);
  GtkWidget *item = GTK_ACTION_GET_CLASS (action)->create_tool_item (action);
  gtk_activatable_set_use_action_appearance (GTK_ACTIVATABLE (item), TRUE);
  gtk_activatable_set_related_action (GTK_ACTIVATABLE (item), action);
  return item;
}

GtkWidget *gtk_action_create_menu (GtkAction *action)
{
  g_return_val_if_fail (GTK_IS_ACTION (action), nullptr);
  GtkActionClass *k = GTK_ACTION_GET_CLASS (action);
  return k->create_menu ? k->create_menu (action) : nullptr;
}

GSList *gtk_action_get_proxies (GtkAction *action) { g_return_val_if_fail (GTK_IS_ACTION (action), nullptr); return ap (action)->proxies; }

void _gtk_action_add_to_proxy_list (GtkAction *action, GtkWidget *proxy)
{
  if (GtkActionClass *k = GTK_ACTION_GET_CLASS (action); k->connect_proxy) k->connect_proxy (action, proxy);
}
void _gtk_action_remove_from_proxy_list (GtkAction *action, GtkWidget *proxy)
{
  if (GtkActionClass *k = GTK_ACTION_GET_CLASS (action); k->disconnect_proxy) k->disconnect_proxy (action, proxy);
}

void gtk_action_connect_proxy (GtkAction *action, GtkWidget *proxy)
{
  g_return_if_fail (GTK_IS_ACTION (action) && GTK_IS_WIDGET (proxy));
  gtk_activatable_set_use_action_appearance (GTK_ACTIVATABLE (proxy), TRUE);
  gtk_activatable_set_related_action (GTK_ACTIVATABLE (proxy), action);
}
void gtk_action_disconnect_proxy (GtkAction *action, GtkWidget *proxy)
{
  g_return_if_fail (GTK_IS_ACTION (action) && GTK_IS_WIDGET (proxy));
  gtk_activatable_set_related_action (GTK_ACTIVATABLE (proxy), nullptr);
}

GtkAction *gtk_widget_get_action (GtkWidget *widget)
{
  return (GtkAction *) g_object_get_qdata (G_OBJECT (widget), q_proxy_action ());
}

/* ---------- accelerators: the action's closure in its accel group,
 * keyed by its accel path in the accel map ---------- */
void gtk_action_set_accel_path (GtkAction *action, const gchar *accel_path)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  ap (action)->accel_quark = accel_path ? g_quark_from_string (accel_path) : 0;
}
const gchar *gtk_action_get_accel_path (GtkAction *action)
{
  g_return_val_if_fail (GTK_IS_ACTION (action), nullptr);
  return ap (action)->accel_quark ? g_quark_to_string (ap (action)->accel_quark) : nullptr;
}
GClosure *gtk_action_get_accel_closure (GtkAction *action) { g_return_val_if_fail (GTK_IS_ACTION (action), nullptr); return ap (action)->accel_closure; }

void gtk_action_set_accel_group (GtkAction *action, GtkAccelGroup *accel_group)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  if (ap (action)->accel_group == accel_group) return;
  if (accel_group) g_object_ref (accel_group);
  if (ap (action)->accel_group) g_object_unref (ap (action)->accel_group);
  ap (action)->accel_group = accel_group;
}

void gtk_action_connect_accelerator (GtkAction *action)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  GtkActionPrivate *p = ap (action);
  if (!p->accel_quark || !p->accel_group) return;
  if (p->accel_count == 0)
    gtk_accel_group_connect_by_path (p->accel_group, g_quark_to_string (p->accel_quark), p->accel_closure);
  p->accel_count++;
}
void gtk_action_disconnect_accelerator (GtkAction *action)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  GtkActionPrivate *p = ap (action);
  if (!p->accel_quark || !p->accel_group || p->accel_count == 0) return;
  if (--p->accel_count == 0) gtk_accel_group_disconnect (p->accel_group, p->accel_closure);
}

/* a menu proxy shows the key its action's closure answers to: its own Qt
 * shortcut works only inside its open menu, or Qt sees the key twice in
 * the window and fires neither */
gboolean gtkqt_action_owns_accel (GtkAction *action) { return action && ap (action)->accel_count > 0; }

/* ---------- appearance ---------- */
void gtk_action_set_label (GtkAction *action, const gchar *label)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  GtkActionPrivate *p = ap (action);
  gchar *old = p->label;
  p->label = g_strdup (label);
  g_free (old);
  p->label_set = p->label != nullptr;
  GtkStockItem item;
  if (!p->label_set && p->stock_id && gtk_stock_lookup (p->stock_id, &item)) p->label = g_strdup (item.label);
  g_object_notify (G_OBJECT (action), "label");
  if (!p->short_label_set) {
    gtk_action_set_short_label (action, p->label);
    p->short_label_set = FALSE;
  }
}
const gchar *gtk_action_get_label (GtkAction *action) { g_return_val_if_fail (GTK_IS_ACTION (action), nullptr); return ap (action)->label; }

void gtk_action_set_short_label (GtkAction *action, const gchar *short_label)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  GtkActionPrivate *p = ap (action);
  gchar *old = p->short_label;
  p->short_label = g_strdup (short_label);
  g_free (old);
  p->short_label_set = p->short_label != nullptr;
  if (!p->short_label_set) p->short_label = g_strdup (p->label);
  g_object_notify (G_OBJECT (action), "short-label");
}
const gchar *gtk_action_get_short_label (GtkAction *action) { return ap (action)->short_label; }

void gtk_action_set_tooltip (GtkAction *action, const gchar *tooltip)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  gchar *old = ap (action)->tooltip;
  ap (action)->tooltip = g_strdup (tooltip);
  g_free (old);
  g_object_notify (G_OBJECT (action), "tooltip");
}
const gchar *gtk_action_get_tooltip (GtkAction *action) { return ap (action)->tooltip; }

void gtk_action_set_stock_id (GtkAction *action, const gchar *stock_id)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  GtkActionPrivate *p = ap (action);
  gchar *old = p->stock_id;
  p->stock_id = g_strdup (stock_id);
  g_free (old);
  g_object_notify (G_OBJECT (action), "stock-id");
  /* the stock item's label stands in for one not given */
  if (!p->label_set) {
    GtkStockItem item;
    gtk_action_set_label (action, p->stock_id && gtk_stock_lookup (p->stock_id, &item) ? item.label : nullptr);
    p->label_set = FALSE;
  }
  if (!p->short_label_set) {
    GtkStockItem item;
    gtk_action_set_short_label (action, p->stock_id && gtk_stock_lookup (p->stock_id, &item) ? item.label : nullptr);
    p->short_label_set = FALSE;
  }
}
const gchar *gtk_action_get_stock_id (GtkAction *action) { return ap (action)->stock_id; }

void gtk_action_set_icon_name (GtkAction *action, const gchar *icon_name)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  gchar *old = ap (action)->icon_name;
  ap (action)->icon_name = g_strdup (icon_name);
  g_free (old);
  g_object_notify (G_OBJECT (action), "icon-name");
}
const gchar *gtk_action_get_icon_name (GtkAction *action) { return ap (action)->icon_name; }

void gtk_action_set_gicon (GtkAction *action, GIcon *icon)
{
  g_return_if_fail (GTK_IS_ACTION (action));
  if (icon) g_object_ref (icon);
  if (ap (action)->gicon) g_object_unref (ap (action)->gicon);
  ap (action)->gicon = icon;
  g_object_notify (G_OBJECT (action), "gicon");
}
GIcon *gtk_action_get_gicon (GtkAction *action) { return ap (action)->gicon; }

#define ACTION_BOOL(prop, field, pname) \
  void gtk_action_set_##prop (GtkAction *action, gboolean v) \
  { \
    g_return_if_fail (GTK_IS_ACTION (action)); \
    v = v != FALSE; \
    if (ap (action)->field == v) return; \
    ap (action)->field = v; \
    g_object_notify (G_OBJECT (action), pname); \
  } \
  gboolean gtk_action_get_##prop (GtkAction *action) { return ap (action)->field; }
ACTION_BOOL (visible_horizontal, visible_horizontal, "visible-horizontal")
ACTION_BOOL (visible_vertical, visible_vertical, "visible-vertical")
ACTION_BOOL (is_important, is_important, "is-important")
ACTION_BOOL (always_show_image, always_show_image, "always-show-image")
#undef ACTION_BOOL

/* a menu item that opens a menu shows while the menu has something to show */
void _gtk_action_sync_menu_visible (GtkAction *action, GtkWidget *proxy, gboolean empty)
{
  gboolean visible = TRUE, hide_if_empty = TRUE;
  if (!action) action = gtk_activatable_get_related_action (GTK_ACTIVATABLE (proxy));
  if (action) {
    visible = gtk_action_is_visible (action);
    hide_if_empty = ap (action)->hide_if_empty;
  }
  gboolean show = visible && !(empty && hide_if_empty);
  if (gtk_widget_get_visible (proxy) != show) gtk_widget_set_visible (proxy, show);
}

/* ---------- GtkToggleAction ---------- */
GtkToggleAction *gtk_toggle_action_new (const gchar *name, const gchar *label, const gchar *tooltip, const gchar *stock_id)
{
  g_return_val_if_fail (name != nullptr, nullptr);
  return (GtkToggleAction *) g_object_new (GTK_TYPE_TOGGLE_ACTION, "name", name, "label", label, "tooltip", tooltip, "stock-id", stock_id, nullptr);
}
void gtk_toggle_action_toggled (GtkToggleAction *action) { g_signal_emit (action, s_toggle_toggled, 0); }
void gtk_toggle_action_set_active (GtkToggleAction *action, gboolean is_active)
{
  g_return_if_fail (GTK_IS_TOGGLE_ACTION (action));
  if (tp (action)->active != (is_active != FALSE)) _gtk_action_emit_activate (GTK_ACTION (action));
}
gboolean gtk_toggle_action_get_active (GtkToggleAction *action) { g_return_val_if_fail (GTK_IS_TOGGLE_ACTION (action), FALSE); return tp (action)->active; }
void gtk_toggle_action_set_draw_as_radio (GtkToggleAction *action, gboolean draw_as_radio)
{
  g_return_if_fail (GTK_IS_TOGGLE_ACTION (action));
  draw_as_radio = draw_as_radio != FALSE;
  if (tp (action)->draw_as_radio == draw_as_radio) return;
  tp (action)->draw_as_radio = draw_as_radio;
  g_object_notify (G_OBJECT (action), "draw-as-radio");
}
gboolean gtk_toggle_action_get_draw_as_radio (GtkToggleAction *action) { return tp (action)->draw_as_radio; }

/* ---------- GtkRadioAction ---------- */
GtkRadioAction *gtk_radio_action_new (const gchar *name, const gchar *label, const gchar *tooltip, const gchar *stock_id, gint value)
{
  g_return_val_if_fail (name != nullptr, nullptr);
  return (GtkRadioAction *) g_object_new (GTK_TYPE_RADIO_ACTION, "name", name, "label", label, "tooltip", tooltip,
                                          "stock-id", stock_id, "value", value, nullptr);
}
GSList *gtk_radio_action_get_group (GtkRadioAction *action) { g_return_val_if_fail (GTK_IS_RADIO_ACTION (action), nullptr); return rp (action)->group; }

void gtk_radio_action_set_group (GtkRadioAction *action, GSList *group)
{
  g_return_if_fail (GTK_IS_RADIO_ACTION (action));
  if (g_slist_find (group, action)) return;
  if (rp (action)->group) {
    GSList *rest = g_slist_remove (rp (action)->group, action);
    for (GSList *l = rest; l; l = l->next) rp (l->data)->group = rest;
  }
  rp (action)->group = g_slist_prepend (group, action);
  if (group) {
    for (GSList *l = group; l; l = l->next) rp (l->data)->group = rp (action)->group;
  } else {
    gtk_toggle_action_set_active (GTK_TOGGLE_ACTION (action), TRUE);
  }
}

void gtk_radio_action_join_group (GtkRadioAction *action, GtkRadioAction *group_source)
{
  g_return_if_fail (GTK_IS_RADIO_ACTION (action));
  if (group_source) {
    gtk_radio_action_set_group (action, gtk_radio_action_get_group (group_source));
  } else {
    /* GTK: leaving every group */
    while (rp (action)->group && rp (action)->group->next) {
      GSList *rest = g_slist_remove (rp (action)->group, action);
      for (GSList *l = rest; l; l = l->next) rp (l->data)->group = rest;
      rp (action)->group = g_slist_prepend (nullptr, action);
    }
  }
}

gint gtk_radio_action_get_current_value (GtkRadioAction *action)
{
  g_return_val_if_fail (GTK_IS_RADIO_ACTION (action), 0);
  for (GSList *l = rp (action)->group; l; l = l->next)
    if (tp (l->data)->active) return rp (l->data)->value;
  return rp (action)->value;
}
void gtk_radio_action_set_current_value (GtkRadioAction *action, gint value)
{
  g_return_if_fail (GTK_IS_RADIO_ACTION (action));
  for (GSList *l = rp (action)->group; l; l = l->next)
    if (rp (l->data)->value == value) { gtk_toggle_action_set_active (GTK_TOGGLE_ACTION (l->data), TRUE); return; }
  if (rp (action)->value == value) gtk_toggle_action_set_active (GTK_TOGGLE_ACTION (action), TRUE);
  else g_warning ("Radio group does not contain an action with value '%d'", value);
}

/* ---------- GtkActionGroup ---------- */
GtkActionGroup *gtk_action_group_new (const gchar *name)
{
  return (GtkActionGroup *) g_object_new (GTK_TYPE_ACTION_GROUP, "name", name, nullptr);
}
const gchar *gtk_action_group_get_name (GtkActionGroup *g) { g_return_val_if_fail (GTK_IS_ACTION_GROUP (g), nullptr); return gp (g)->name; }
gboolean gtk_action_group_get_sensitive (GtkActionGroup *g) { g_return_val_if_fail (GTK_IS_ACTION_GROUP (g), FALSE); return gp (g)->sensitive; }
gboolean gtk_action_group_get_visible (GtkActionGroup *g) { g_return_val_if_fail (GTK_IS_ACTION_GROUP (g), FALSE); return gp (g)->visible; }

/* the actions' effective sensitivity and visibility follow the group's */
void gtk_action_group_set_sensitive (GtkActionGroup *g, gboolean sensitive)
{
  g_return_if_fail (GTK_IS_ACTION_GROUP (g));
  sensitive = sensitive != FALSE;
  if (gp (g)->sensitive == sensitive) return;
  gp (g)->sensitive = sensitive;
  QList<GtkAction *> all = *gp (g)->order;
  for (GtkAction *a : all) g_object_notify (G_OBJECT (a), "sensitive");
  g_object_notify (G_OBJECT (g), "sensitive");
}
void gtk_action_group_set_visible (GtkActionGroup *g, gboolean visible)
{
  g_return_if_fail (GTK_IS_ACTION_GROUP (g));
  visible = visible != FALSE;
  if (gp (g)->visible == visible) return;
  gp (g)->visible = visible;
  QList<GtkAction *> all = *gp (g)->order;
  for (GtkAction *a : all) g_object_notify (G_OBJECT (a), "visible");
  g_object_notify (G_OBJECT (g), "visible");
}

GtkAccelGroup *gtk_action_group_get_accel_group (GtkActionGroup *g) { return gp (g)->accel_group; }
void gtk_action_group_set_accel_group (GtkActionGroup *g, GtkAccelGroup *accel_group)
{
  g_return_if_fail (GTK_IS_ACTION_GROUP (g));
  if (gp (g)->accel_group == accel_group) return;
  if (accel_group) g_object_ref (accel_group);
  if (gp (g)->accel_group) g_object_unref (gp (g)->accel_group);
  gp (g)->accel_group = accel_group;
  for (GtkAction *a : *gp (g)->order) gtk_action_set_accel_group (a, accel_group);
  g_object_notify (G_OBJECT (g), "accel-group");
}

GtkAction *gtk_action_group_get_action (GtkActionGroup *g, const gchar *action_name)
{
  g_return_val_if_fail (GTK_IS_ACTION_GROUP (g), nullptr);
  return GTK_ACTION_GROUP_GET_CLASS (g)->get_action (g, action_name);
}

GList *gtk_action_group_list_actions (GtkActionGroup *g)
{
  g_return_val_if_fail (GTK_IS_ACTION_GROUP (g), nullptr);
  GList *l = nullptr;
  for (GtkAction *a : *gp (g)->order) l = g_list_prepend (l, a);
  return g_list_reverse (l);
}

void gtk_action_group_add_action (GtkActionGroup *g, GtkAction *action)
{
  g_return_if_fail (GTK_IS_ACTION_GROUP (g) && GTK_IS_ACTION (action));
  const gchar *name = gtk_action_get_name (action);
  g_return_if_fail (name != nullptr);
  if (g_hash_table_lookup (gp (g)->actions, name)) {
    g_warning ("Refusing to add non-unique action '%s' to action group '%s'", name, gp (g)->name);
    return;
  }
  g_hash_table_insert (gp (g)->actions, (gpointer) name, g_object_ref (action));
  gp (g)->order->append (action);
  g_object_set (action, "action-group", g, nullptr);
  if (gp (g)->accel_group) gtk_action_set_accel_group (action, gp (g)->accel_group);
}

void gtk_action_group_add_action_with_accel (GtkActionGroup *g, GtkAction *action, const gchar *accelerator)
{
  g_return_if_fail (GTK_IS_ACTION_GROUP (g) && GTK_IS_ACTION (action));
  gchar *path = g_strconcat ("<Actions>/", gp (g)->name ? gp (g)->name : "", "/", gtk_action_get_name (action), nullptr);
  guint key = 0;
  GdkModifierType mods = (GdkModifierType) 0;
  GtkStockItem item;
  if (accelerator) {
    if (*accelerator) gtk_accelerator_parse (accelerator, &key, &mods);
    if (*accelerator && !key) g_warning ("Unable to parse accelerator '%s' for action '%s'", accelerator, gtk_action_get_name (action));
  } else if (ap (action)->stock_id && gtk_stock_lookup (ap (action)->stock_id, &item)) {
    key = item.keyval;
    mods = item.modifier;
  }
  if (key) gtk_accel_map_add_entry (path, key, mods);
  gtk_action_set_accel_path (action, path);
  g_free (path);
  gtk_action_group_add_action (g, action);
}

void gtk_action_group_remove_action (GtkActionGroup *g, GtkAction *action)
{
  g_return_if_fail (GTK_IS_ACTION_GROUP (g) && GTK_IS_ACTION (action));
  const gchar *name = gtk_action_get_name (action);
  if (g_hash_table_lookup (gp (g)->actions, name) != action) return;
  g_object_ref (action);
  g_object_set (action, "action-group", nullptr, nullptr);
  gp (g)->order->removeAll (action);
  g_hash_table_remove (gp (g)->actions, name);
  g_object_unref (action);
}

const gchar *gtk_action_group_translate_string (GtkActionGroup *g, const gchar *string)
{
  g_return_val_if_fail (GTK_IS_ACTION_GROUP (g), string);
  if (!string) return nullptr;
  if (gp (g)->translate_func) return gp (g)->translate_func (string, gp (g)->translate_data);
  return string;
}

void gtk_action_group_set_translate_func (GtkActionGroup *g, GtkTranslateFunc func, gpointer data, GDestroyNotify notify)
{
  g_return_if_fail (GTK_IS_ACTION_GROUP (g));
  if (gp (g)->translate_notify) gp (g)->translate_notify (gp (g)->translate_data);
  gp (g)->translate_func = func;
  gp (g)->translate_data = data;
  gp (g)->translate_notify = notify;
}

static gchar *dgettext_swapped (const gchar *msgid, gpointer domain) { return (gchar *) g_dgettext ((const gchar *) domain, msgid); }
void gtk_action_group_set_translation_domain (GtkActionGroup *g, const gchar *domain)
{
  g_return_if_fail (GTK_IS_ACTION_GROUP (g));
  gtk_action_group_set_translate_func (g, (GtkTranslateFunc) dgettext_swapped, g_strdup (domain), g_free);
}

/* the user data of the *_full variants is shared by the entries' closures */
struct SharedData { int refs; gpointer data; GDestroyNotify destroy; };
static SharedData *shared_new (gpointer data, GDestroyNotify destroy) { return new SharedData { 1, data, destroy }; }
static void shared_unref (gpointer p, GClosure * = nullptr)
{
  auto *s = static_cast<SharedData *> (p);
  if (--s->refs == 0) { if (s->destroy) s->destroy (s->data); delete s; }
}
static void connect_shared (GObject *obj, const char *signal, GCallback cb, SharedData *s)
{
  s->refs++;
  /* the callback gets the program's data, the closure keeps the share */
  GClosure *c = g_cclosure_new (cb, s->data, nullptr);
  g_closure_add_finalize_notifier (c, s, shared_unref);
  g_signal_connect_closure (obj, signal, c, FALSE);
}

static void set_icon_from_stock (GtkAction *action, const gchar *stock_id)
{
  if (!stock_id) return;
  g_object_set (action, "stock-id", stock_id, nullptr);
  if (gtk_icon_theme_has_icon (gtk_icon_theme_get_default (), stock_id)) g_object_set (action, "icon-name", stock_id, nullptr);
}

void gtk_action_group_add_actions_full (GtkActionGroup *g, const GtkActionEntry *entries, guint n, gpointer user_data, GDestroyNotify destroy)
{
  g_return_if_fail (GTK_IS_ACTION_GROUP (g));
  SharedData *s = shared_new (user_data, destroy);
  for (guint i = 0; i < n; i++) {
    const gchar *label = gtk_action_group_translate_string (g, entries[i].label);
    const gchar *tooltip = gtk_action_group_translate_string (g, entries[i].tooltip);
    GtkAction *a = gtk_action_new (entries[i].name, label, tooltip, nullptr);
    set_icon_from_stock (a, entries[i].stock_id);
    if (entries[i].callback) connect_shared (G_OBJECT (a), "activate", entries[i].callback, s);
    gtk_action_group_add_action_with_accel (g, a, entries[i].accelerator);
    g_object_unref (a);
  }
  shared_unref (s);
}
void gtk_action_group_add_actions (GtkActionGroup *g, const GtkActionEntry *entries, guint n, gpointer user_data)
{
  gtk_action_group_add_actions_full (g, entries, n, user_data, nullptr);
}

void gtk_action_group_add_toggle_actions_full (GtkActionGroup *g, const GtkToggleActionEntry *entries, guint n,
                                               gpointer user_data, GDestroyNotify destroy)
{
  g_return_if_fail (GTK_IS_ACTION_GROUP (g));
  SharedData *s = shared_new (user_data, destroy);
  for (guint i = 0; i < n; i++) {
    const gchar *label = gtk_action_group_translate_string (g, entries[i].label);
    const gchar *tooltip = gtk_action_group_translate_string (g, entries[i].tooltip);
    GtkToggleAction *a = gtk_toggle_action_new (entries[i].name, label, tooltip, nullptr);
    set_icon_from_stock (GTK_ACTION (a), entries[i].stock_id);
    gtk_toggle_action_set_active (a, entries[i].is_active);
    if (entries[i].callback) connect_shared (G_OBJECT (a), "activate", entries[i].callback, s);
    gtk_action_group_add_action_with_accel (g, GTK_ACTION (a), entries[i].accelerator);
    g_object_unref (a);
  }
  shared_unref (s);
}
void gtk_action_group_add_toggle_actions (GtkActionGroup *g, const GtkToggleActionEntry *entries, guint n, gpointer user_data)
{
  gtk_action_group_add_toggle_actions_full (g, entries, n, user_data, nullptr);
}

void gtk_action_group_add_radio_actions_full (GtkActionGroup *g, const GtkRadioActionEntry *entries, guint n, gint value,
                                              GCallback on_change, gpointer user_data, GDestroyNotify destroy)
{
  g_return_if_fail (GTK_IS_ACTION_GROUP (g));
  GSList *group = nullptr;
  GtkRadioAction *first = nullptr;
  for (guint i = 0; i < n; i++) {
    const gchar *label = gtk_action_group_translate_string (g, entries[i].label);
    const gchar *tooltip = gtk_action_group_translate_string (g, entries[i].tooltip);
    GtkRadioAction *a = gtk_radio_action_new (entries[i].name, label, tooltip, nullptr, entries[i].value);
    set_icon_from_stock (GTK_ACTION (a), entries[i].stock_id);
    if (i == 0) first = a;
    gtk_radio_action_set_group (a, group);
    group = gtk_radio_action_get_group (a);
    if (value == entries[i].value) gtk_toggle_action_set_active (GTK_TOGGLE_ACTION (a), TRUE);
    gtk_action_group_add_action_with_accel (g, GTK_ACTION (a), entries[i].accelerator);
    g_object_unref (a);
  }
  if (on_change && first) {
    SharedData *s = shared_new (user_data, destroy);
    connect_shared (G_OBJECT (first), "changed", on_change, s);
    shared_unref (s);
  } else if (destroy) {
    destroy (user_data);
  }
}
void gtk_action_group_add_radio_actions (GtkActionGroup *g, const GtkRadioActionEntry *entries, guint n, gint value,
                                         GCallback on_change, gpointer user_data)
{
  gtk_action_group_add_radio_actions_full (g, entries, n, value, on_change, user_data, nullptr);
}

void _gtk_action_group_emit_connect_proxy (GtkActionGroup *g, GtkAction *a, GtkWidget *proxy)
{
  g_signal_emit (g, s_group_signals[G_SIG_CONNECT_PROXY], 0, a, proxy);
}
void _gtk_action_group_emit_disconnect_proxy (GtkActionGroup *g, GtkAction *a, GtkWidget *proxy)
{
  g_signal_emit (g, s_group_signals[G_SIG_DISCONNECT_PROXY], 0, a, proxy);
}
void _gtk_action_group_emit_pre_activate (GtkActionGroup *g, GtkAction *a) { g_signal_emit (g, s_group_signals[G_SIG_PRE_ACTIVATE], 0, a); }
void _gtk_action_group_emit_post_activate (GtkActionGroup *g, GtkAction *a) { g_signal_emit (g, s_group_signals[G_SIG_POST_ACTIVATE], 0, a); }

/* ======================================================================
 * GtkActivatable: the proxies' side
 * ====================================================================== */
void gtk_activatable_sync_action_properties (GtkActivatable *activatable, GtkAction *action)
{
  g_return_if_fail (GTK_IS_ACTIVATABLE (activatable));
  GtkActivatableIface *iface = GTK_ACTIVATABLE_GET_IFACE (activatable);
  if (iface->sync_action_properties) iface->sync_action_properties (activatable, action);
}

GtkAction *gtk_activatable_get_related_action (GtkActivatable *activatable)
{
  return (GtkAction *) g_object_get_qdata (G_OBJECT (activatable), q_related ());
}

gboolean gtk_activatable_get_use_action_appearance (GtkActivatable *activatable)
{
  return !g_object_get_qdata (G_OBJECT (activatable), q_no_appearance ());
}

void gtk_activatable_set_use_action_appearance (GtkActivatable *activatable, gboolean use_appearance)
{
  g_return_if_fail (GTK_IS_ACTIVATABLE (activatable));
  if (gtk_activatable_get_use_action_appearance (activatable) == (use_appearance != FALSE)) return;
  g_object_set_qdata (G_OBJECT (activatable), q_no_appearance (), use_appearance ? nullptr : GINT_TO_POINTER (1));
  if (GtkAction *a = gtk_activatable_get_related_action (activatable)) gtk_activatable_sync_action_properties (activatable, a);
}

static void activatable_action_notify (GtkAction *action, GParamSpec *pspec, GtkActivatable *activatable)
{
  GtkActivatableIface *iface = GTK_ACTIVATABLE_GET_IFACE (activatable);
  if (iface->update) iface->update (activatable, action, pspec->name);
}

static void proxy_activated (GtkWidget *proxy, GtkAction *action)
{
  (void) proxy;
  gtk_action_activate (action);
}

void gtk_activatable_do_set_related_action (GtkActivatable *activatable, GtkAction *action)
{
  g_return_if_fail (GTK_IS_ACTIVATABLE (activatable));
  GObject *o = G_OBJECT (activatable);
  GtkAction *prev = gtk_activatable_get_related_action (activatable);
  if (prev == action) return;
  if (prev) {
    g_signal_handlers_disconnect_by_func (prev, (gpointer) activatable_action_notify, activatable);
    if (gulong id = GPOINTER_TO_SIZE (g_object_get_qdata (o, q_activate_handler ()))) g_signal_handler_disconnect (o, id);
    g_object_set_qdata (o, q_activate_handler (), nullptr);
    if (GTK_IS_WIDGET (activatable)) _gtk_action_remove_from_proxy_list (prev, GTK_WIDGET (activatable));
    g_object_set_qdata (o, q_proxy_action (), nullptr);
    g_object_set_qdata (o, q_related (), nullptr);
    g_object_unref (prev);
  }
  if (action) {
    g_object_ref (action);
    g_signal_connect (action, "notify", G_CALLBACK (activatable_action_notify), activatable);
    g_object_set_qdata (o, q_related (), action);
    g_object_set_qdata (o, q_proxy_action (), action);
    /* the proxy activates its action (GTK does it in the widgets' own
     * activate and clicked handlers) */
    const char *signal = GTK_IS_MENU_ITEM (activatable) ? "activate"
                       : (GTK_IS_TOOL_BUTTON (activatable) || GTK_IS_BUTTON (activatable)) ? "clicked" : nullptr;
    if (signal) {
      gulong id = g_signal_connect (o, signal, G_CALLBACK (proxy_activated), action);
      g_object_set_qdata (o, q_activate_handler (), GSIZE_TO_POINTER (id));
    }
    /* a destroyed proxy leaves its action */
    if (GTK_IS_WIDGET (activatable) && !g_object_get_qdata (o, q_destroy_handler ())) {
      gulong id = g_signal_connect (o, "destroy", G_CALLBACK (+[] (GtkWidget *w) {
        if (gtk_activatable_get_related_action (GTK_ACTIVATABLE (w))) gtk_activatable_set_related_action (GTK_ACTIVATABLE (w), nullptr);
      }), nullptr);
      g_object_set_qdata (o, q_destroy_handler (), GSIZE_TO_POINTER (id));
    }
    gtk_activatable_sync_action_properties (activatable, action);
    if (GTK_IS_WIDGET (activatable)) _gtk_action_add_to_proxy_list (action, GTK_WIDGET (activatable));
  }
}

/* menu items also take the action's accelerator (GTK's
 * gtk_menu_item_set_related_action) */
static void menu_item_set_related_action (GtkWidget *item, GtkAction *action)
{
  GtkAction *prev = gtk_activatable_get_related_action (GTK_ACTIVATABLE (item));
  if (prev == action) return;
  if (prev) gtk_action_disconnect_accelerator (prev);
  if (action) {
    if (const gchar *path = gtk_action_get_accel_path (action)) {
      gtk_action_connect_accelerator (action);
      gtk_menu_item_set_accel_path (GTK_MENU_ITEM (item), path);
      if (gtkqt_action_owns_accel (action))
        if (auto *qa = gtkqt_q<QAction> (item)) qa->setShortcutContext (Qt::WidgetShortcut);
    }
  }
  gtk_activatable_do_set_related_action (GTK_ACTIVATABLE (item), action);
}

void gtk_activatable_set_related_action (GtkActivatable *activatable, GtkAction *action)
{
  g_return_if_fail (GTK_IS_ACTIVATABLE (activatable));
  g_return_if_fail (action == nullptr || GTK_IS_ACTION (action));
  if (GTK_IS_MENU_ITEM (activatable)) menu_item_set_related_action (GTK_WIDGET (activatable), action);
  else gtk_activatable_do_set_related_action (activatable, action);
}

} /* extern "C" */

/* ---------- what each kind of proxy takes from its action ---------- */
static bool menu_is_empty (GtkWidget *menu)
{
  if (!menu) return false;
  GList *children = gtk_container_get_children (GTK_CONTAINER (menu));
  bool empty = true;
  for (GList *l = children; l; l = l->next)
    if (gtk_widget_get_visible (GTK_WIDGET (l->data)) && !GTK_IS_SEPARATOR_MENU_ITEM (l->data)) { empty = false; break; }
  g_list_free (children);
  return empty;
}

static void set_image (GtkWidget *w, GtkAction *a)
{
  GtkWidget *img = gtk_action_create_icon (a, GTK_ICON_SIZE_MENU);
  if (GTK_IS_IMAGE_MENU_ITEM (w)) gtk_image_menu_item_set_image (GTK_IMAGE_MENU_ITEM (w), img);
  else if (img) g_object_ref_sink (img), g_object_unref (img);
}

static void tool_button_icon (GtkWidget *w, GtkAction *a)
{
  GtkToolButton *b = GTK_TOOL_BUTTON (w);
  if (const gchar *stock = gtk_action_get_stock_id (a)) {
    g_object_set (b, "stock-id", stock, nullptr);
  } else if (GIcon *gicon = gtk_action_get_gicon (a)) {
    GtkWidget *img = gtk_image_new_from_gicon (gicon, GTK_ICON_SIZE_LARGE_TOOLBAR);
    gtk_widget_show (img);
    gtk_tool_button_set_icon_widget (b, img);
  } else if (const gchar *name = gtk_action_get_icon_name (a)) {
    gtk_tool_button_set_icon_name (b, name);
  }
}

static void activatable_update (GtkActivatable *activatable, GtkAction *action, const gchar *prop)
{
  GtkWidget *w = GTK_WIDGET (activatable);
  bool appearance = gtk_activatable_get_use_action_appearance (activatable);
  auto is = [prop] (const char *name) { return prop && strcmp (prop, name) == 0; };

  if (GTK_IS_MENU_ITEM (w)) {
    if (is ("visible")) _gtk_action_sync_menu_visible (action, w, menu_is_empty (gtk_menu_item_get_submenu (GTK_MENU_ITEM (w))));
    else if (is ("sensitive")) gtk_widget_set_sensitive (w, gtk_action_is_sensitive (action));
    else if (appearance && is ("label")) {
      gtk_menu_item_set_use_underline (GTK_MENU_ITEM (w), TRUE);
      gtk_menu_item_set_label (GTK_MENU_ITEM (w), gtk_action_get_label (action));
    } else if (appearance && (is ("stock-id") || is ("gicon") || is ("icon-name"))) set_image (w, action);
    else if (is ("always-show-image") && GTK_IS_IMAGE_MENU_ITEM (w))
      gtk_image_menu_item_set_always_show_image (GTK_IMAGE_MENU_ITEM (w), gtk_action_get_always_show_image (action));
    if (GTK_IS_CHECK_MENU_ITEM (w) && GTK_IS_TOGGLE_ACTION (action)) {
      if (is ("active")) {
        gtk_action_block_activate (action);
        gtk_check_menu_item_set_active (GTK_CHECK_MENU_ITEM (w), gtk_toggle_action_get_active (GTK_TOGGLE_ACTION (action)));
        gtk_action_unblock_activate (action);
      } else if (appearance && is ("draw-as-radio")) {
        gtk_check_menu_item_set_draw_as_radio (GTK_CHECK_MENU_ITEM (w), gtk_toggle_action_get_draw_as_radio (GTK_TOGGLE_ACTION (action)));
      }
    }
    return;
  }
  if (GTK_IS_TOOL_ITEM (w)) {
    GtkToolItem *t = GTK_TOOL_ITEM (w);
    if (is ("visible")) gtk_widget_set_visible (w, gtk_action_is_visible (action));
    else if (is ("sensitive")) gtk_widget_set_sensitive (w, gtk_action_is_sensitive (action));
    else if (is ("tooltip")) gtk_tool_item_set_tooltip_text (t, gtk_action_get_tooltip (action));
    else if (is ("visible-horizontal")) gtk_tool_item_set_visible_horizontal (t, gtk_action_get_visible_horizontal (action));
    else if (is ("visible-vertical")) gtk_tool_item_set_visible_vertical (t, gtk_action_get_visible_vertical (action));
    else if (is ("is-important")) gtk_tool_item_set_is_important (t, gtk_action_get_is_important (action));
    if (GTK_IS_TOOL_BUTTON (w) && appearance) {
      if (is ("short-label") || is ("label")) {
        gtk_tool_button_set_use_underline (GTK_TOOL_BUTTON (w), TRUE);
        gtk_tool_button_set_label (GTK_TOOL_BUTTON (w), gtk_action_get_short_label (action));
      } else if (is ("stock-id") || is ("gicon") || is ("icon-name")) tool_button_icon (w, action);
    }
    if (GTK_IS_TOGGLE_TOOL_BUTTON (w) && GTK_IS_TOGGLE_ACTION (action) && is ("active")) {
      gtk_action_block_activate (action);
      gtk_toggle_tool_button_set_active (GTK_TOGGLE_TOOL_BUTTON (w), gtk_toggle_action_get_active (GTK_TOGGLE_ACTION (action)));
      gtk_action_unblock_activate (action);
    }
    return;
  }
  if (GTK_IS_BUTTON (w)) {
    if (is ("visible")) gtk_widget_set_visible (w, gtk_action_is_visible (action));
    else if (is ("sensitive")) gtk_widget_set_sensitive (w, gtk_action_is_sensitive (action));
    else if (is ("tooltip")) gtk_widget_set_tooltip_text (w, gtk_action_get_tooltip (action));
    else if (appearance) {
      /* as GTK 2.24: the label (short label) and icons, but never a child
       * the program put in the button itself (GIMP's editor buttons hold
       * an image of their own) */
      GtkButton *b = GTK_BUTTON (w);
      GtkWidget *image = gtk_button_get_image (b);
      GtkWidget *child = gtk_bin_get_child (GTK_BIN (w));
      bool own_child = !(GTK_IS_IMAGE (image) || !child || GTK_IS_LABEL (child));
      if (is ("stock-id") && gtk_action_get_stock_id (action)) {
        if (!own_child) {
          gtk_button_set_use_stock (b, TRUE);
          gtk_button_set_label (b, gtk_action_get_stock_id (action));
        }
      } else if ((is ("label") || is ("short-label")) && !gtk_button_get_use_stock (b) && !own_child) {
        gtk_button_set_label (b, gtk_action_get_short_label (action));
        gtk_button_set_use_underline (b, TRUE);
      } else if ((is ("icon-name") || is ("gicon")) && !gtk_button_get_use_stock (b) && GTK_IS_IMAGE (image)) {
        GtkImageType t = gtk_image_get_storage_type (GTK_IMAGE (image));
        if (is ("icon-name") && gtk_action_get_icon_name (action) && (t == GTK_IMAGE_EMPTY || t == GTK_IMAGE_ICON_NAME))
          gtk_image_set_from_icon_name (GTK_IMAGE (image), gtk_action_get_icon_name (action), GTK_ICON_SIZE_MENU);
        else if (is ("gicon") && gtk_action_get_gicon (action) && (t == GTK_IMAGE_EMPTY || t == GTK_IMAGE_GICON))
          gtk_image_set_from_gicon (GTK_IMAGE (image), gtk_action_get_gicon (action), GTK_ICON_SIZE_BUTTON);
      }
    }
    if (GTK_IS_TOGGLE_BUTTON (w) && GTK_IS_TOGGLE_ACTION (action) && is ("active")) {
      gtk_action_block_activate (action);
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (w), gtk_toggle_action_get_active (GTK_TOGGLE_ACTION (action)));
      gtk_action_unblock_activate (action);
    }
  }
}

static void activatable_sync (GtkActivatable *activatable, GtkAction *action)
{
  if (!action) return;
  GtkWidget *w = GTK_WIDGET (activatable);
  static const char *const common[] = { "visible", "sensitive", "active", "draw-as-radio", "tooltip", "visible-horizontal",
                                        "visible-vertical", "is-important", "always-show-image" };
  for (const char *p : common) activatable_update (activatable, action, p);
  if (gtk_activatable_get_use_action_appearance (activatable)) {
    bool button = GTK_IS_BUTTON (w);  /* GTK 2.24: icon first, then the label */
    if (!button) activatable_update (activatable, action, GTK_IS_TOOL_ITEM (w) ? "short-label" : "label");
    if (gtk_action_get_stock_id (action)) activatable_update (activatable, action, "stock-id");
    else if (gtk_action_get_gicon (action)) activatable_update (activatable, action, "gicon");
    else if (gtk_action_get_icon_name (action)) activatable_update (activatable, action, "icon-name");
    if (button) activatable_update (activatable, action, "label");
  }
}

void gtkqt_activatable_iface_init (gpointer g_iface, gpointer)
{
  auto *iface = static_cast<GtkActivatableIface *> (g_iface);
  iface->update = activatable_update;
  iface->sync_action_properties = activatable_sync;
}

/* "related-action" and "use-action-appearance" on the widget classes */
void gtkqt_activatable_install_props (gpointer klass)
{
  gtkqt_prop (klass, g_param_spec_boolean ("use-action-appearance", nullptr, nullptr, TRUE, RWS),
              [] (GObject *o, const GValue *v) { gtk_activatable_set_use_action_appearance (GTK_ACTIVATABLE (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_activatable_get_use_action_appearance (GTK_ACTIVATABLE (o))); });
  gtkqt_prop (klass, g_param_spec_object ("related-action", nullptr, nullptr, GTK_TYPE_ACTION, RWS),
              [] (GObject *o, const GValue *v) { gtk_activatable_set_related_action (GTK_ACTIVATABLE (o), (GtkAction *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_activatable_get_related_action (GTK_ACTIVATABLE (o))); });
}

/* ======================================================================
 * GtkUIManager: GTK's merge tree
 * ====================================================================== */
enum NodeType {
  N_UNDECIDED, N_ROOT, N_MENUBAR, N_MENU, N_TOOLBAR, N_MENU_PLACEHOLDER, N_TOOLBAR_PLACEHOLDER,
  N_POPUP, N_MENUITEM, N_TOOLITEM, N_SEPARATOR, N_ACCELERATOR
};
struct UINode {
  NodeType type = N_UNDECIDED;
  QByteArray name;                          /* empty for unnamed separators */
  QByteArray action_name;
  QList<QPair<guint, QByteArray>> refs;     /* merge id, action name; the first one counts */
  GtkAction *action = nullptr;              /* ref */
  GtkWidget *proxy = nullptr;               /* ref; for menus the menu item */
  bool accel_connected = false;
  bool expand = false, popup_accels = false;
  int always_show_image = -1;               /* -1: not given */
  UINode *parent = nullptr;
  QList<UINode *> children;
};
struct _GtkUIManagerPrivate {
  UINode *root;
  QList<GtkActionGroup *> groups;   /* ref */
  GtkAccelGroup *accel_group;
  guint last_merge_id;
  guint update_tag;
  guint refresh_tag;
  gboolean add_tearoffs;
  gboolean updating;
};

enum { U_PROP_0, U_PROP_ADD_TEAROFFS, U_PROP_UI };
enum { U_SIG_ADD_WIDGET, U_SIG_ACTIONS_CHANGED, U_SIG_CONNECT_PROXY, U_SIG_DISCONNECT_PROXY, U_SIG_PRE_ACTIVATE, U_SIG_POST_ACTIVATE, U_SIG_N };
static guint s_ui_signals[U_SIG_N];

G_DEFINE_TYPE (GtkUIManager, gtk_ui_manager, G_TYPE_OBJECT)
static GtkUIManagerPrivate *up (gpointer m) { return GTK_UI_MANAGER (m)->private_data; }

static void ui_queue_update (GtkUIManager *m);
static void ui_queue_refresh (GtkUIManager *m);
static void ui_do_updates (GtkUIManager *m);

static void gtk_ui_manager_init (GtkUIManager *m)
{
  m->private_data = new GtkUIManagerPrivate {};
  up (m)->root = new UINode;
  up (m)->root->type = N_ROOT;
  up (m)->root->name = "ui";
  up (m)->root->refs << qMakePair (0u, QByteArray ());
  up (m)->accel_group = gtk_accel_group_new ();
}

static void node_free_tree (UINode *n)
{
  for (UINode *c : n->children) node_free_tree (c);
  if (n->accel_connected && n->action) gtk_action_disconnect_accelerator (n->action);
  if (n->proxy) g_object_unref (n->proxy);
  if (n->action) g_object_unref (n->action);
  delete n;
}

static void ui_dispose (GObject *o)
{
  GtkUIManagerPrivate *p = up (o);
  if (p->update_tag) { g_source_remove (p->update_tag); p->update_tag = 0; }
  if (p->refresh_tag) { g_source_remove (p->refresh_tag); p->refresh_tag = 0; }
  if (p->root) { node_free_tree (p->root); p->root = nullptr; }
  for (GtkActionGroup *g : p->groups) {
    g_signal_handlers_disconnect_matched (g, G_SIGNAL_MATCH_DATA, 0, 0, nullptr, nullptr, o);
    g_object_unref (g);
  }
  p->groups.clear ();
  g_clear_object (&p->accel_group);
  G_OBJECT_CLASS (gtk_ui_manager_parent_class)->dispose (o);
}
static void ui_finalize (GObject *o)
{
  delete up (o);
  G_OBJECT_CLASS (gtk_ui_manager_parent_class)->finalize (o);
}

static void node_find_path (UINode *n, const QList<QByteArray> &parts, int i, UINode **out)
{
  if (*out || i >= parts.size ()) return;
  for (UINode *c : n->children)
    if (!c->name.isEmpty () && c->name == parts[i]) {
      if (i == parts.size () - 1) { *out = c; return; }
      node_find_path (c, parts, i + 1, out);
      if (*out) return;
    }
}
static UINode *ui_find (GtkUIManager *m, const gchar *path)
{
  if (!path || !up (m)->root) return nullptr;
  QList<QByteArray> parts;
  for (const QByteArray &s : QByteArray (path).split ('/')) if (!s.isEmpty ()) parts << s;
  if (parts.isEmpty ()) return up (m)->root;
  if (parts.first () == "ui" && parts.size () > 1 && parts.size () && !ui_find (m, ("/" + parts[0]).constData ())) parts.removeFirst ();
  UINode *found = nullptr;
  node_find_path (up (m)->root, parts, 0, &found);
  return found;
}

static GtkWidget *ui_real_get_widget (GtkUIManager *m, const gchar *path)
{
  gtk_ui_manager_ensure_update (m);
  UINode *n = ui_find (m, path);
  return n ? n->proxy : nullptr;
}
static GtkAction *ui_real_get_action (GtkUIManager *m, const gchar *path)
{
  gtk_ui_manager_ensure_update (m);
  UINode *n = ui_find (m, path);
  return n ? n->action : nullptr;
}

static void ui_set_property (GObject *o, guint id, const GValue *v, GParamSpec *pspec)
{
  if (id == U_PROP_ADD_TEAROFFS) gtk_ui_manager_set_add_tearoffs (GTK_UI_MANAGER (o), g_value_get_boolean (v));
  else G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, pspec);
}
static void ui_get_property (GObject *o, guint id, GValue *v, GParamSpec *pspec)
{
  if (id == U_PROP_ADD_TEAROFFS) g_value_set_boolean (v, up (o)->add_tearoffs);
  else if (id == U_PROP_UI) g_value_take_string (v, gtk_ui_manager_get_ui (GTK_UI_MANAGER (o)));
  else G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, pspec);
}

static void gtk_ui_manager_class_init (GtkUIManagerClass *klass)
{
  GObjectClass *oc = G_OBJECT_CLASS (klass);
  oc->dispose = ui_dispose;
  oc->finalize = ui_finalize;
  oc->set_property = ui_set_property;
  oc->get_property = ui_get_property;
  klass->get_widget = ui_real_get_widget;
  klass->get_action = ui_real_get_action;
  g_object_class_install_property (oc, U_PROP_ADD_TEAROFFS, g_param_spec_boolean ("add-tearoffs", nullptr, nullptr, FALSE, RWS));
  g_object_class_install_property (oc, U_PROP_UI, g_param_spec_string ("ui", nullptr, nullptr, "<ui>\n</ui>\n",
                                                                       (GParamFlags) (G_PARAM_READABLE | G_PARAM_STATIC_STRINGS)));
  GType t = G_TYPE_FROM_CLASS (klass);
  s_ui_signals[U_SIG_ADD_WIDGET] = g_signal_new ("add-widget", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkUIManagerClass, add_widget),
                                                 nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_WIDGET);
  s_ui_signals[U_SIG_ACTIONS_CHANGED] = g_signal_new ("actions-changed", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkUIManagerClass, actions_changed),
                                                      nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  s_ui_signals[U_SIG_CONNECT_PROXY] = g_signal_new ("connect-proxy", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkUIManagerClass, connect_proxy),
                                                    nullptr, nullptr, nullptr, G_TYPE_NONE, 2, GTK_TYPE_ACTION, GTK_TYPE_WIDGET);
  s_ui_signals[U_SIG_DISCONNECT_PROXY] = g_signal_new ("disconnect-proxy", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkUIManagerClass, disconnect_proxy),
                                                       nullptr, nullptr, nullptr, G_TYPE_NONE, 2, GTK_TYPE_ACTION, GTK_TYPE_WIDGET);
  s_ui_signals[U_SIG_PRE_ACTIVATE] = g_signal_new ("pre-activate", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkUIManagerClass, pre_activate),
                                                   nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_ACTION);
  s_ui_signals[U_SIG_POST_ACTIVATE] = g_signal_new ("post-activate", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkUIManagerClass, post_activate),
                                                    nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_ACTION);
}

/* ---------- building the tree ---------- */
static bool is_menu_container (NodeType t) { return t == N_MENUBAR || t == N_MENU || t == N_POPUP || t == N_MENU_PLACEHOLDER; }
static bool is_tool_container (NodeType t) { return t == N_TOOLBAR || t == N_TOOLBAR_PLACEHOLDER; }

static UINode *node_child (UINode *parent, const QByteArray &name, NodeType type, bool top, guint merge_id, const QByteArray &action)
{
  UINode *n = nullptr;
  if (!name.isEmpty ())
    for (UINode *c : parent->children)
      if (c->name == name) { n = c; break; }
  if (!n) {
    n = new UINode;
    n->type = type;
    n->name = name;
    n->parent = parent;
    if (top) parent->children.prepend (n);
    else parent->children.append (n);
  } else if (n->type == N_UNDECIDED) {
    n->type = type;
  }
  n->refs.prepend (qMakePair (merge_id, action));
  n->action_name = action;
  return n;
}

static void node_remove_merge (UINode *n, guint merge_id)
{
  for (int i = n->refs.size () - 1; i >= 0; i--)
    if (n->refs[i].first == merge_id) n->refs.removeAt (i);
  if (!n->refs.isEmpty ()) n->action_name = n->refs.first ().second;
  for (UINode *c : n->children) node_remove_merge (c, merge_id);
}

static bool ui_parse (GtkUIManager *m, const QByteArray &xml, guint merge_id, GError **error)
{
  QXmlStreamReader r (xml);
  QList<UINode *> stack;
  stack << up (m)->root;
  int depth_ignored = 0;   /* inside elements we take no children from (<toolitem><menu>) */
  bool seen_ui = false;
  while (!r.atEnd ()) {
    r.readNext ();
    if (r.isEndElement ()) {
      if (depth_ignored) { depth_ignored--; continue; }
      QStringView tag = r.name ();
      if (tag == u"ui") continue;
      if (stack.size () > 1) stack.removeLast ();
      continue;
    }
    if (!r.isStartElement ()) continue;
    if (depth_ignored) { depth_ignored++; continue; }
    const QString tag = r.name ().toString ();
    const QXmlStreamAttributes at = r.attributes ();
    QByteArray action = at.value (QLatin1String ("action")).toUtf8 ();
    QByteArray name = at.value (QLatin1String ("name")).toUtf8 ();
    bool top = at.value (QLatin1String ("position")) == QLatin1String ("top");
    UINode *cur = stack.last ();
    if (name.isEmpty ()) name = action.isEmpty () ? tag.toUtf8 () : action;
    auto bad = [&] () {
      g_set_error (error, G_MARKUP_ERROR, G_MARKUP_ERROR_UNKNOWN_ELEMENT, "Unexpected start tag '%s' on line %lld char %lld",
                   tag.toUtf8 ().constData (), (long long) r.lineNumber (), (long long) r.columnNumber ());
      return false;
    };
    if (tag == QLatin1String ("ui")) {
      if (seen_ui || cur != up (m)->root) return bad ();
      seen_ui = true;
      continue;
    }
    UINode *n = nullptr;
    if (cur->type == N_ROOT) {
      if (tag == QLatin1String ("menubar")) n = node_child (cur, name, N_MENUBAR, false, merge_id, action);
      else if (tag == QLatin1String ("toolbar")) n = node_child (cur, name, N_TOOLBAR, false, merge_id, action);
      else if (tag == QLatin1String ("popup")) {
        n = node_child (cur, name, N_POPUP, false, merge_id, action);
        if (at.value (QLatin1String ("accelerators")) == QLatin1String ("true")) n->popup_accels = true;
      } else if (tag == QLatin1String ("accelerator")) {
        n = node_child (cur, name, N_ACCELERATOR, false, merge_id, action);
        continue;   /* no children, no end-tag push */
      } else return bad ();
    } else if (is_menu_container (cur->type)) {
      if (tag == QLatin1String ("menu")) n = node_child (cur, name, N_MENU, top, merge_id, action);
      else if (tag == QLatin1String ("placeholder")) n = node_child (cur, name, N_MENU_PLACEHOLDER, top, merge_id, action);
      else if (tag == QLatin1String ("menuitem") || tag == QLatin1String ("separator")) {
        bool sep = tag == QLatin1String ("separator");
        QByteArray nm = sep && at.value (QLatin1String ("name")).isEmpty () ? QByteArray () : name;
        UINode *leaf = node_child (cur, nm, sep ? N_SEPARATOR : N_MENUITEM, top, merge_id, action);
        if (at.hasAttribute (QLatin1String ("always-show-image")))
          leaf->always_show_image = at.value (QLatin1String ("always-show-image")) == QLatin1String ("true");
        depth_ignored = 1;
        continue;
      } else return bad ();
    } else if (is_tool_container (cur->type)) {
      if (tag == QLatin1String ("placeholder")) n = node_child (cur, name, N_TOOLBAR_PLACEHOLDER, top, merge_id, action);
      else if (tag == QLatin1String ("toolitem") || tag == QLatin1String ("separator")) {
        bool sep = tag == QLatin1String ("separator");
        QByteArray nm = sep && at.value (QLatin1String ("name")).isEmpty () ? QByteArray () : name;
        UINode *leaf = node_child (cur, nm, sep ? N_SEPARATOR : N_TOOLITEM, top, merge_id, action);
        if (sep && at.value (QLatin1String ("expand")) == QLatin1String ("true")) leaf->expand = true;
        depth_ignored = 1;
        continue;
      } else return bad ();
    } else {
      return bad ();
    }
    stack << n;
  }
  if (r.hasError ()) {
    g_set_error (error, G_MARKUP_ERROR, G_MARKUP_ERROR_PARSE, "Error on line %lld char %lld: %s", (long long) r.lineNumber (),
                 (long long) r.columnNumber (), r.errorString ().toUtf8 ().constData ());
    return false;
  }
  return true;
}

/* ---------- from the tree to widgets ---------- */
static GtkAction *ui_lookup_action (GtkUIManager *m, const QByteArray &name)
{
  if (name.isEmpty ()) return nullptr;
  for (GtkActionGroup *g : up (m)->groups)
    if (GtkAction *a = gtk_action_group_get_action (g, name.constData ())) return a;
  return nullptr;
}

/* the widget a node's children go into, and the node it belongs to */
static GtkWidget *container_shell (UINode *n, UINode **owner)
{
  while (n && (n->type == N_MENU_PLACEHOLDER || n->type == N_TOOLBAR_PLACEHOLDER)) n = n->parent;
  if (owner) *owner = n;
  if (!n || !n->proxy) return nullptr;
  if (n->type == N_MENU) return gtk_menu_item_get_submenu (GTK_MENU_ITEM (n->proxy));
  return n->proxy;
}

/* the nodes of a container in order, through its placeholders */
static void flatten (UINode *n, QList<UINode *> &out)
{
  for (UINode *c : n->children) {
    if (c->type == N_MENU_PLACEHOLDER || c->type == N_TOOLBAR_PLACEHOLDER) flatten (c, out);
    else out << c;
  }
}

/* where a new proxy goes: after the proxy of the node before it */
static int node_position (UINode *n, UINode *owner, GtkWidget *shell)
{
  QList<UINode *> order;
  flatten (owner, order);
  GList *children = gtk_container_get_children (GTK_CONTAINER (shell));
  int pos = 0;
  for (UINode *o : order) {
    if (o == n) break;
    if (o->proxy && o->proxy->parent == shell) {
      int i = g_list_index (children, o->proxy);
      if (i >= 0) pos = i + 1;
    }
  }
  g_list_free (children);
  return pos;
}

static void proxy_visibility_changed (GtkWidget *, GParamSpec *, GtkUIManager *m) { ui_queue_refresh (m); }

static void node_take_proxy (GtkUIManager *m, UINode *n, GtkWidget *w)
{
  n->proxy = GTK_WIDGET (g_object_ref_sink (w));
  if (!n->name.isEmpty ()) gtk_widget_set_name (w, n->name.constData ());
  g_signal_connect_object (w, "notify::visible", G_CALLBACK (proxy_visibility_changed), m, (GConnectFlags) 0);
}

static void node_drop_proxy (GtkUIManager *m, UINode *n)
{
  if (!n->proxy) return;
  GtkWidget *w = n->proxy;
  n->proxy = nullptr;
  g_signal_handlers_disconnect_by_func (w, (gpointer) proxy_visibility_changed, m);
  gtk_widget_destroy (w);
  g_object_unref (w);
}

static void insert_into (GtkWidget *shell, GtkWidget *w, int pos)
{
  if (GTK_IS_MENU_SHELL (shell)) {
    /* positions count after a menu's tear-off item, as in GTK */
    GList *first = GTK_WIDGET (shell)->priv->children;
    if (pos >= 0 && first && GTK_IS_TEAROFF_MENU_ITEM (first->data)) pos++;
    gtk_menu_shell_insert (GTK_MENU_SHELL (shell), w, pos);
  }
  else if (GTK_IS_TOOLBAR (shell)) gtk_toolbar_insert (GTK_TOOLBAR (shell), GTK_TOOL_ITEM (w), pos);
}

static void node_update (GtkUIManager *m, UINode *n);

static void node_update_children (GtkUIManager *m, UINode *n)
{
  QList<UINode *> kids = n->children;
  for (UINode *c : kids) node_update (m, c);
}

static void node_delete (GtkUIManager *m, UINode *n)
{
  QList<UINode *> kids = n->children;
  for (UINode *c : kids) node_delete (m, c);
  if (n->accel_connected && n->action) gtk_action_disconnect_accelerator (n->action);
  n->accel_connected = false;
  node_drop_proxy (m, n);
  if (n->action) g_object_unref (n->action);
  n->action = nullptr;
  if (n->parent) n->parent->children.removeAll (n);
  delete n;
}

static void node_update (GtkUIManager *m, UINode *n)
{
  GtkUIManagerPrivate *p = up (m);
  bool alive = !n->refs.isEmpty ();
  if (alive && n->type != N_ROOT) {
    GtkAction *a = ui_lookup_action (m, n->action_name);
    bool changed = a != n->action;
    if (changed) {
      if (n->accel_connected && n->action) { gtk_action_disconnect_accelerator (n->action); n->accel_connected = false; }
      if (a) g_object_ref (a);
      if (n->action) g_object_unref (n->action);
      n->action = a;
    }
    if (a) gtk_action_set_accel_group (a, p->accel_group);
    UINode *owner = nullptr;
    GtkWidget *shell = n->parent ? container_shell (n->parent, &owner) : nullptr;

    switch (n->type) {
    case N_MENUBAR:
      if (!n->proxy) {
        GtkWidget *w = gtk_menu_bar_new ();
        node_take_proxy (m, n, w);
        gtk_widget_show (w);
        g_signal_emit (m, s_ui_signals[U_SIG_ADD_WIDGET], 0, w);
      }
      break;
    case N_TOOLBAR:
      if (!n->proxy) {
        GtkWidget *w = gtk_toolbar_new ();
        node_take_proxy (m, n, w);
        gtk_widget_show (w);
        g_signal_emit (m, s_ui_signals[U_SIG_ADD_WIDGET], 0, w);
      }
      break;
    case N_POPUP:
      if (!n->proxy) {
        GtkWidget *w = gtk_menu_new ();
        if (n->popup_accels) gtk_menu_set_accel_group (GTK_MENU (w), p->accel_group);
        if (p->add_tearoffs) {   /* (GTK 2 gives popups one too: GIMP's canvas menu) */
          GtkWidget *t = gtk_tearoff_menu_item_new ();
          gtk_widget_show (t);
          gtk_menu_shell_append (GTK_MENU_SHELL (w), t);
        }
        node_take_proxy (m, n, w);
      }
      break;
    case N_MENU:
      if (shell && GTK_IS_MENU_SHELL (shell)) {
        if (n->proxy && changed && a && G_OBJECT_TYPE (n->proxy) != GTK_ACTION_GET_CLASS (a)->menu_item_type) node_drop_proxy (m, n);
        if (!n->proxy) {
          GtkWidget *item = a ? gtk_action_create_menu_item (a) : gtk_menu_item_new_with_label (n->name.constData ());
          GtkWidget *menu = gtk_menu_new ();
          gtk_widget_set_name (menu, n->name.constData ());
          gtk_menu_set_accel_group (GTK_MENU (menu), p->accel_group);
          if (p->add_tearoffs) {
            GtkWidget *t = gtk_tearoff_menu_item_new ();
            gtk_widget_show (t);
            gtk_menu_shell_append (GTK_MENU_SHELL (menu), t);
          }
          gtk_menu_item_set_submenu (GTK_MENU_ITEM (item), menu);
          node_take_proxy (m, n, item);
          insert_into (shell, item, node_position (n, owner, shell));
        } else if (changed) {
          gtk_activatable_set_related_action (GTK_ACTIVATABLE (n->proxy), a);
        }
      }
      break;
    case N_MENUITEM:
      if (!a) {
        node_drop_proxy (m, n);
        break;
      }
      if (shell && GTK_IS_MENU_SHELL (shell)) {
        if (n->proxy && changed && G_OBJECT_TYPE (n->proxy) != GTK_ACTION_GET_CLASS (a)->menu_item_type) node_drop_proxy (m, n);
        if (!n->proxy) {
          GtkWidget *item = GTK_ACTION_GET_CLASS (a)->create_menu ? gtk_action_create_menu (a) : nullptr;
          if (item && !GTK_IS_MENU_ITEM (item)) { g_object_ref_sink (item); g_object_unref (item); item = nullptr; }
          if (!item) item = gtk_action_create_menu_item (a);
          node_take_proxy (m, n, item);
          insert_into (shell, item, node_position (n, owner, shell));
        } else if (changed) {
          gtk_activatable_set_related_action (GTK_ACTIVATABLE (n->proxy), a);
        }
        if (n->always_show_image >= 0 && GTK_IS_IMAGE_MENU_ITEM (n->proxy))
          gtk_image_menu_item_set_always_show_image (GTK_IMAGE_MENU_ITEM (n->proxy), n->always_show_image);
      }
      break;
    case N_TOOLITEM:
      if (!a) {
        node_drop_proxy (m, n);
        break;
      }
      if (shell && GTK_IS_TOOLBAR (shell)) {
        if (n->proxy && changed && G_OBJECT_TYPE (n->proxy) != GTK_ACTION_GET_CLASS (a)->toolbar_item_type) node_drop_proxy (m, n);
        if (!n->proxy) {
          GtkWidget *item = gtk_action_create_tool_item (a);
          node_take_proxy (m, n, item);
          insert_into (shell, item, node_position (n, owner, shell));
        } else if (changed) {
          gtk_activatable_set_related_action (GTK_ACTIVATABLE (n->proxy), a);
        }
      }
      break;
    case N_SEPARATOR:
      if (!n->proxy && shell) {
        GtkWidget *w = nullptr;
        if (GTK_IS_MENU_SHELL (shell)) {
          w = gtk_separator_menu_item_new ();
          g_object_set_data (G_OBJECT (w), "gtkqt-ui-separator", GINT_TO_POINTER (1));
        } else if (GTK_IS_TOOLBAR (shell)) {
          GtkToolItem *t = gtk_separator_tool_item_new ();
          if (n->expand) {
            gtk_separator_tool_item_set_draw (GTK_SEPARATOR_TOOL_ITEM (t), FALSE);
            gtk_tool_item_set_expand (t, TRUE);
          }
          w = GTK_WIDGET (t);
        }
        if (w) {
          node_take_proxy (m, n, w);
          gtk_widget_show (w);
          insert_into (shell, w, node_position (n, owner, shell));
        }
      }
      break;
    case N_ACCELERATOR:
      if (a && !n->accel_connected) {
        gtk_action_connect_accelerator (a);
        n->accel_connected = true;
      }
      break;
    default:
      break;
    }
  }
  node_update_children (m, n);
  /* a node no merge refers to goes once its children have gone */
  if (!alive && n->children.isEmpty () && n->type != N_ROOT) node_delete (m, n);
}

/* smart separators (none first, last or doubled) and menus hidden while
 * they have nothing to show, from the innermost menus out */
static void refresh_shell (GtkWidget *shell)
{
  GList *children = gtk_container_get_children (GTK_CONTAINER (shell));
  GtkWidget *pending = nullptr;
  bool seen = false;
  for (GList *l = children; l; l = l->next) {
    auto *w = GTK_WIDGET (l->data);
    if (g_object_get_data (G_OBJECT (w), "gtkqt-ui-separator")) {
      if (gtk_widget_get_visible (w)) gtk_widget_hide (w);
      if (seen && !pending) pending = w;
      continue;
    }
    if (!gtk_widget_get_visible (w)) continue;
    if (GTK_IS_SEPARATOR_MENU_ITEM (w)) { pending = nullptr; seen = false; continue; }
    if (pending) { gtk_widget_show (pending); pending = nullptr; }
    seen = true;
  }
  g_list_free (children);
}

static void node_refresh (UINode *n)
{
  for (UINode *c : n->children) node_refresh (c);
  if (n->type == N_MENU && n->proxy) {
    GtkWidget *menu = gtk_menu_item_get_submenu (GTK_MENU_ITEM (n->proxy));
    if (menu) {
      refresh_shell (menu);
      _gtk_action_sync_menu_visible (n->action, n->proxy, menu_is_empty (menu));
    }
  } else if ((n->type == N_MENUBAR || n->type == N_POPUP) && n->proxy) {
    refresh_shell (n->proxy);
  }
}

static void ui_refresh_now (GtkUIManager *m)
{
  GtkUIManagerPrivate *p = up (m);
  if (p->refresh_tag) { g_source_remove (p->refresh_tag); p->refresh_tag = 0; }
  if (!p->root || p->updating) return;
  p->updating = TRUE;
  node_refresh (p->root);
  p->updating = FALSE;
}

static void ui_queue_refresh (GtkUIManager *m)
{
  GtkUIManagerPrivate *p = up (m);
  if (p->updating || p->refresh_tag) return;
  p->refresh_tag = g_idle_add_full (G_PRIORITY_HIGH_IDLE, [] (gpointer d) -> gboolean {
    auto *mm = GTK_UI_MANAGER (d);
    up (mm)->refresh_tag = 0;
    ui_refresh_now (mm);
    return G_SOURCE_REMOVE;
  }, m, nullptr);
}

static void ui_do_updates (GtkUIManager *m)
{
  GtkUIManagerPrivate *p = up (m);
  if (p->update_tag) { g_source_remove (p->update_tag); p->update_tag = 0; }
  if (!p->root || p->updating) return;
  g_object_ref (m);
  p->updating = TRUE;
  node_update (m, p->root);
  p->updating = FALSE;
  ui_refresh_now (m);
  g_object_notify (G_OBJECT (m), "ui");
  g_object_unref (m);
}

static void ui_queue_update (GtkUIManager *m)
{
  GtkUIManagerPrivate *p = up (m);
  if (p->update_tag) return;
  p->update_tag = g_idle_add_full (G_PRIORITY_HIGH_IDLE, [] (gpointer d) -> gboolean {
    auto *mm = GTK_UI_MANAGER (d);
    up (mm)->update_tag = 0;
    ui_do_updates (mm);
    return G_SOURCE_REMOVE;
  }, m, nullptr);
}

/* ---------- the merged description, as GTK writes it ---------- */
static const char *node_tag (NodeType t)
{
  switch (t) {
  case N_MENUBAR: return "menubar";
  case N_MENU: return "menu";
  case N_TOOLBAR: return "toolbar";
  case N_MENU_PLACEHOLDER: case N_TOOLBAR_PLACEHOLDER: return "placeholder";
  case N_POPUP: return "popup";
  case N_MENUITEM: return "menuitem";
  case N_TOOLITEM: return "toolitem";
  case N_SEPARATOR: return "separator";
  case N_ACCELERATOR: return "accelerator";
  default: return "ui";
  }
}
static void node_print (UINode *n, QByteArray &out, int indent)
{
  out += QByteArray (indent, ' ') + '<' + node_tag (n->type);
  if (n->type != N_ROOT) {
    if (!n->name.isEmpty ()) out += " name=\"" + n->name.toPercentEncoding ("", "\"<>&") + '"';
    if (!n->action_name.isEmpty ()) out += " action=\"" + n->action_name + '"';
  }
  if (n->children.isEmpty () && n->type != N_ROOT) { out += "/>\n"; return; }
  out += ">\n";
  for (UINode *c : n->children) node_print (c, out, indent + 2);
  out += QByteArray (indent, ' ') + "</" + node_tag (n->type) + ">\n";
}

/* ======================================================================
 * the UI manager API
 * ====================================================================== */
extern "C" {

GtkUIManager *gtk_ui_manager_new (void) { return (GtkUIManager *) g_object_new (GTK_TYPE_UI_MANAGER, nullptr); }

void gtk_ui_manager_set_add_tearoffs (GtkUIManager *m, gboolean add_tearoffs)
{
  g_return_if_fail (GTK_IS_UI_MANAGER (m));
  if (up (m)->add_tearoffs == (add_tearoffs != FALSE)) return;
  up (m)->add_tearoffs = add_tearoffs != FALSE;   /* for the menus built from now on */
  g_object_notify (G_OBJECT (m), "add-tearoffs");
}
gboolean gtk_ui_manager_get_add_tearoffs (GtkUIManager *m) { return up (m)->add_tearoffs; }

static void group_connect_proxy (GtkActionGroup *, GtkAction *a, GtkWidget *w, GtkUIManager *m)
{ g_signal_emit (m, s_ui_signals[U_SIG_CONNECT_PROXY], 0, a, w); }
static void group_disconnect_proxy (GtkActionGroup *, GtkAction *a, GtkWidget *w, GtkUIManager *m)
{ g_signal_emit (m, s_ui_signals[U_SIG_DISCONNECT_PROXY], 0, a, w); }
static void group_pre_activate (GtkActionGroup *, GtkAction *a, GtkUIManager *m) { g_signal_emit (m, s_ui_signals[U_SIG_PRE_ACTIVATE], 0, a); }
static void group_post_activate (GtkActionGroup *, GtkAction *a, GtkUIManager *m) { g_signal_emit (m, s_ui_signals[U_SIG_POST_ACTIVATE], 0, a); }

void gtk_ui_manager_insert_action_group (GtkUIManager *m, GtkActionGroup *g, gint pos)
{
  g_return_if_fail (GTK_IS_UI_MANAGER (m) && GTK_IS_ACTION_GROUP (g));
  GtkUIManagerPrivate *p = up (m);
  if (p->groups.contains (g)) return;
  g_object_ref (g);
  if (pos < 0 || pos > p->groups.size ()) p->groups.append (g);
  else p->groups.insert (pos, g);
  g_signal_connect (g, "connect-proxy", G_CALLBACK (group_connect_proxy), m);
  g_signal_connect (g, "disconnect-proxy", G_CALLBACK (group_disconnect_proxy), m);
  g_signal_connect (g, "pre-activate", G_CALLBACK (group_pre_activate), m);
  g_signal_connect (g, "post-activate", G_CALLBACK (group_post_activate), m);
  ui_queue_update (m);
  g_signal_emit (m, s_ui_signals[U_SIG_ACTIONS_CHANGED], 0);
}

void gtk_ui_manager_remove_action_group (GtkUIManager *m, GtkActionGroup *g)
{
  g_return_if_fail (GTK_IS_UI_MANAGER (m) && GTK_IS_ACTION_GROUP (g));
  GtkUIManagerPrivate *p = up (m);
  if (!p->groups.removeOne (g)) return;
  g_signal_handlers_disconnect_matched (g, G_SIGNAL_MATCH_DATA, 0, 0, nullptr, nullptr, m);
  g_object_unref (g);
  ui_queue_update (m);
  g_signal_emit (m, s_ui_signals[U_SIG_ACTIONS_CHANGED], 0);
}

GList *gtk_ui_manager_get_action_groups (GtkUIManager *m)
{
  /* the manager's own list, as GTK returns it (not to be freed) */
  auto *l = (GList *) g_object_steal_data (G_OBJECT (m), "gtkqt-group-list");
  g_list_free (l);
  l = nullptr;
  for (GtkActionGroup *g : up (m)->groups) l = g_list_prepend (l, g);
  l = g_list_reverse (l);
  g_object_set_data_full (G_OBJECT (m), "gtkqt-group-list", l, (GDestroyNotify) g_list_free);
  return l;
}

GtkAccelGroup *gtk_ui_manager_get_accel_group (GtkUIManager *m) { g_return_val_if_fail (GTK_IS_UI_MANAGER (m), nullptr); return up (m)->accel_group; }

GtkWidget *gtk_ui_manager_get_widget (GtkUIManager *m, const gchar *path)
{
  g_return_val_if_fail (GTK_IS_UI_MANAGER (m) && path, nullptr);
  return GTK_UI_MANAGER_GET_CLASS (m)->get_widget (m, path);
}

GtkAction *gtk_ui_manager_get_action (GtkUIManager *m, const gchar *path)
{
  g_return_val_if_fail (GTK_IS_UI_MANAGER (m) && path, nullptr);
  return GTK_UI_MANAGER_GET_CLASS (m)->get_action (m, path);
}

GSList *gtk_ui_manager_get_toplevels (GtkUIManager *m, GtkUIManagerItemType types)
{
  g_return_val_if_fail (GTK_IS_UI_MANAGER (m), nullptr);
  gtk_ui_manager_ensure_update (m);
  GSList *out = nullptr;
  for (UINode *n : up (m)->root->children) {
    if (!n->proxy) continue;
    if ((n->type == N_MENUBAR && (types & GTK_UI_MANAGER_MENUBAR)) || (n->type == N_TOOLBAR && (types & GTK_UI_MANAGER_TOOLBAR))
        || (n->type == N_POPUP && (types & GTK_UI_MANAGER_POPUP)))
      out = g_slist_prepend (out, n->proxy);
  }
  return g_slist_reverse (out);
}

guint gtk_ui_manager_new_merge_id (GtkUIManager *m)
{
  g_return_val_if_fail (GTK_IS_UI_MANAGER (m), 0);
  return ++up (m)->last_merge_id;
}

guint gtk_ui_manager_add_ui_from_string (GtkUIManager *m, const gchar *buffer, gssize length, GError **error)
{
  g_return_val_if_fail (GTK_IS_UI_MANAGER (m) && buffer, 0);
  gtkqt_ensure_app ();
  QByteArray xml = length < 0 ? QByteArray (buffer) : QByteArray (buffer, (int) length);
  /* GTK takes several top-level elements without a <ui> around them (one
   * XML document has one root): wrap them, after any XML declaration */
  {
    QXmlStreamReader peek (xml);
    while (!peek.atEnd () && !peek.isStartElement ()) peek.readNext ();
    if (peek.isStartElement () && peek.name () != u"ui") {
      int start = 0;
      if (xml.trimmed ().startsWith ("<?xml")) start = xml.indexOf ("?>") + 2;
      xml = "<ui>" + xml.mid (start) + "</ui>";
    }
  }
  guint id = gtk_ui_manager_new_merge_id (m);
  if (!ui_parse (m, xml, id, error)) {
    gtk_ui_manager_remove_ui (m, id);
    return 0;
  }
  ui_queue_update (m);
  g_object_notify (G_OBJECT (m), "ui");
  return id;
}

guint gtk_ui_manager_add_ui_from_file (GtkUIManager *m, const gchar *filename, GError **error)
{
  gchar *data = nullptr;
  gsize n = 0;
  if (!g_file_get_contents (filename, &data, &n, error)) return 0;
  guint id = gtk_ui_manager_add_ui_from_string (m, data, (gssize) n, error);
  g_free (data);
  return id;
}

guint gtk_ui_manager_add_ui_from_resource (GtkUIManager *m, const gchar *resource_path, GError **error)
{
  GBytes *b = g_resources_lookup_data (resource_path, G_RESOURCE_LOOKUP_FLAGS_NONE, error);
  if (!b) return 0;
  gsize n = 0;
  const char *data = (const char *) g_bytes_get_data (b, &n);
  guint id = gtk_ui_manager_add_ui_from_string (m, data, (gssize) n, error);
  g_bytes_unref (b);
  return id;
}

void gtk_ui_manager_add_ui (GtkUIManager *m, guint merge_id, const gchar *path, const gchar *name, const gchar *action,
                            GtkUIManagerItemType type, gboolean top)
{
  g_return_if_fail (GTK_IS_UI_MANAGER (m) && path);
  UINode *parent = ui_find (m, path);
  if (!parent) return;   /* GTK 2.24 too: a missing path adds nothing, quietly */
  NodeType t = N_UNDECIDED;
  bool menu_parent = is_menu_container (parent->type), tool_parent = is_tool_container (parent->type);
  switch (type) {
  case GTK_UI_MANAGER_AUTO:
    if (menu_parent) t = action ? N_MENUITEM : N_SEPARATOR;
    else if (tool_parent) t = action ? N_TOOLITEM : N_SEPARATOR;
    else if (parent->type == N_ROOT) t = N_ACCELERATOR;
    break;
  case GTK_UI_MANAGER_MENUBAR: if (parent->type == N_ROOT) t = N_MENUBAR; break;
  case GTK_UI_MANAGER_TOOLBAR: if (parent->type == N_ROOT) t = N_TOOLBAR; break;
  case GTK_UI_MANAGER_POPUP: case GTK_UI_MANAGER_POPUP_WITH_ACCELS: if (parent->type == N_ROOT) t = N_POPUP; break;
  case GTK_UI_MANAGER_ACCELERATOR: if (parent->type == N_ROOT) t = N_ACCELERATOR; break;
  case GTK_UI_MANAGER_MENU: if (menu_parent) t = N_MENU; break;
  case GTK_UI_MANAGER_MENUITEM: if (menu_parent) t = N_MENUITEM; break;
  case GTK_UI_MANAGER_TOOLITEM: if (tool_parent) t = N_TOOLITEM; break;
  case GTK_UI_MANAGER_SEPARATOR: if (menu_parent || tool_parent) t = N_SEPARATOR; break;
  case GTK_UI_MANAGER_PLACEHOLDER:
    if (menu_parent) t = N_MENU_PLACEHOLDER;
    else if (tool_parent) t = N_TOOLBAR_PLACEHOLDER;
    break;
  }
  if (t == N_UNDECIDED) { g_warning ("gtk_ui_manager_add_ui: item type %d not allowed under '%s'", (int) type, path); return; }
  QByteArray nm = name ? QByteArray (name) : action ? QByteArray (action) : QByteArray ();
  if (t != N_SEPARATOR && nm.isEmpty ()) nm = node_tag (t);
  UINode *n = node_child (parent, nm, t, top, merge_id, action ? QByteArray (action) : QByteArray ());
  if (type == GTK_UI_MANAGER_POPUP_WITH_ACCELS) n->popup_accels = true;
  ui_queue_update (m);
  g_object_notify (G_OBJECT (m), "ui");
}

void gtk_ui_manager_remove_ui (GtkUIManager *m, guint merge_id)
{
  g_return_if_fail (GTK_IS_UI_MANAGER (m));
  for (UINode *c : up (m)->root->children) node_remove_merge (c, merge_id);
  ui_queue_update (m);
  g_object_notify (G_OBJECT (m), "ui");
}

gchar *gtk_ui_manager_get_ui (GtkUIManager *m)
{
  g_return_val_if_fail (GTK_IS_UI_MANAGER (m), nullptr);
  QByteArray out;
  if (up (m)->root) node_print (up (m)->root, out, 0);
  return g_strdup (out.constData ());
}

void gtk_ui_manager_ensure_update (GtkUIManager *m)
{
  g_return_if_fail (GTK_IS_UI_MANAGER (m));
  if (up (m)->update_tag) ui_do_updates (m);
}

GType gtk_ui_manager_item_type_get_type (void)
{
  static gsize id = 0;
  if (g_once_init_enter (&id)) {
    static const GFlagsValue values[] = {
      { GTK_UI_MANAGER_AUTO, "GTK_UI_MANAGER_AUTO", "auto" },
      { GTK_UI_MANAGER_MENUBAR, "GTK_UI_MANAGER_MENUBAR", "menubar" },
      { GTK_UI_MANAGER_MENU, "GTK_UI_MANAGER_MENU", "menu" },
      { GTK_UI_MANAGER_TOOLBAR, "GTK_UI_MANAGER_TOOLBAR", "toolbar" },
      { GTK_UI_MANAGER_PLACEHOLDER, "GTK_UI_MANAGER_PLACEHOLDER", "placeholder" },
      { GTK_UI_MANAGER_POPUP, "GTK_UI_MANAGER_POPUP", "popup" },
      { GTK_UI_MANAGER_MENUITEM, "GTK_UI_MANAGER_MENUITEM", "menuitem" },
      { GTK_UI_MANAGER_TOOLITEM, "GTK_UI_MANAGER_TOOLITEM", "toolitem" },
      { GTK_UI_MANAGER_SEPARATOR, "GTK_UI_MANAGER_SEPARATOR", "separator" },
      { GTK_UI_MANAGER_ACCELERATOR, "GTK_UI_MANAGER_ACCELERATOR", "accelerator" },
      { GTK_UI_MANAGER_POPUP_WITH_ACCELS, "GTK_UI_MANAGER_POPUP_WITH_ACCELS", "popup-with-accels" },
      { 0, nullptr, nullptr }
    };
    GType t = g_type_from_name ("GtkUIManagerItemType");
    if (!t) t = g_flags_register_static (g_intern_static_string ("GtkUIManagerItemType"), values);
    g_once_init_leave (&id, t);
  }
  return id;
}

/* ---------- an accel group closure following its accel path ---------- */
static QHash<GClosure *, gulong> &path_followers () { static QHash<GClosure *, gulong> h; return h; }

void gtk_accel_group_connect_by_path (GtkAccelGroup *group, const gchar *accel_path, GClosure *closure)
{
  g_return_if_fail (group && accel_path && closure);
  GtkAccelKey key = { 0, (GdkModifierType) 0, 0 };
  gtk_accel_map_lookup_entry (accel_path, &key);
  gtk_accel_group_connect (group, key.accel_key, key.accel_mods, GTK_ACCEL_VISIBLE, closure);
  auto *paths = (QSet<QByteArray> *) g_object_get_data (G_OBJECT (group), "gtkqt-accel-paths");
  if (!paths) {
    paths = new QSet<QByteArray>;
    g_object_set_data_full (G_OBJECT (group), "gtkqt-accel-paths", paths, [] (gpointer p) { delete (QSet<QByteArray> *) p; });
  }
  paths->insert (QByteArray (accel_path));
  if (path_followers ().contains (closure)) return;
  QByteArray detail = QByteArray ("changed::") + accel_path;
  g_closure_ref (closure);
  gulong id = g_signal_connect_data (gtk_accel_map_get (), detail.constData (),
                                     G_CALLBACK (+[] (GtkAccelMap *, gchar *, guint k, GdkModifierType mods, gpointer c) {
                                       gtkqt_accel_closure_rebind ((GClosure *) c, k, mods);
                                     }), closure, [] (gpointer c, GClosure *) {
                                       path_followers ().remove ((GClosure *) c);
                                       g_closure_unref ((GClosure *) c);
                                     }, (GConnectFlags) 0);
  path_followers ().insert (closure, id);
}

} /* extern "C" */
