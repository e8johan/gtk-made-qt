/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * Menus (GtkMenuShell/GtkMenuItem, GMenuModel), popovers, toolbars.
 *
 * GTK menu items are widgets; in Qt they are QActions. A GtkMenuItem here
 * therefore owns a QAction instead of a QWidget, and menu shells add those
 * actions to their QMenu / QMenuBar.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <QtWidgets>

#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

/* ======================================================================
 * Action lookup ("app.quit", "win.save", custom prefixes)
 * ====================================================================== */
GActionGroup *gtkqt_find_action_group (GtkWidget *widget, const QByteArray &prefix)
{
  GtkWidget *top = nullptr;
  auto up = [] (GtkWidget *w) -> GtkWidget * {
    if (w->parent) return w->parent;
    /* a menu continues at the widget it is attached to (its item, or a window) */
    if (GTK_IS_MENU (w)) return (GtkWidget *) g_object_get_data (G_OBJECT (w), "gtkqt-attach-widget");
    /* a model menu item keeps its menu's actions, even taken out of it */
    return (GtkWidget *) g_object_get_data (G_OBJECT (w), "gtkqt-action-context");
  };
  for (GtkWidget *w = widget; w; w = up (w)) {
    if (GActionGroup *g = w->priv->action_groups.value (prefix)) return g;
    if (prefix == "win" && GTK_IS_APPLICATION_WINDOW (w)) return G_ACTION_GROUP (w);
    top = w;
  }
  if (prefix == "app") {
    GtkApplication *app = top && GTK_IS_WINDOW (top) ? gtk_window_get_application (GTK_WINDOW (top)) : nullptr;
    GApplication *ga = app ? G_APPLICATION (app) : g_application_get_default ();
    if (ga) return G_ACTION_GROUP (ga);
  }
  return nullptr;
}

gboolean gtkqt_activate_action (GtkWidget *widget, const gchar *detailed_name, GVariant *target)
{
  if (!detailed_name) return FALSE;
  gchar *name = nullptr;
  GVariant *parsed_target = nullptr;
  if (!g_action_parse_detailed_name (detailed_name, &name, &parsed_target, nullptr)) return FALSE;
  QByteArray full = name, prefix, action = full;
  int dot = full.indexOf ('.');
  if (dot > 0) { prefix = full.left (dot); action = full.mid (dot + 1); }
  GActionGroup *g = gtkqt_find_action_group (widget, prefix);
  gboolean ok = FALSE;
  if (g && g_action_group_has_action (g, action.constData ())) {
    if (g_action_group_get_action_enabled (g, action.constData ())) {
      const GVariantType *pt = g_action_group_get_action_parameter_type (g, action.constData ());
      GVariant *param = target ? target : parsed_target;
      const GVariantType *state_type = g_action_group_get_action_state_type (g, action.constData ());
      if (!pt && !param && state_type && g_variant_type_equal (state_type, G_VARIANT_TYPE_BOOLEAN)) {
        /* stateless activation of a boolean toggle action */
        GVariant *st = g_action_group_get_action_state (g, action.constData ());
        g_action_group_change_action_state (g, action.constData (), g_variant_new_boolean (!g_variant_get_boolean (st)));
        g_variant_unref (st);
      } else {
        g_action_group_activate_action (g, action.constData (), pt ? param : nullptr);
      }
    }
    ok = TRUE;
  } else {
    g_warning ("gtk-made-qt: action '%s' not found", detailed_name);
  }
  if (parsed_target) g_variant_unref (parsed_target);
  g_free (name);
  return ok;
}

/* Refresh enabled/checked state of model-built actions right before a menu shows. */
static void refresh_model_actions (QWidget *menu)
{
  for (QAction *a : menu->actions ()) {
    QByteArray name = a->property ("_gtkqt_action").toByteArray ();
    if (name.isEmpty ()) continue;
    GtkWidget *ctx = gtkqt_from_qobject (menu);
    if (!ctx) {
      QVariant v = menu->property ("_gtkqt_context");
      ctx = v.isValid () ? static_cast<GtkWidget *> (v.value<void *> ()) : nullptr;
    }
    QByteArray prefix, action = name;
    int dot = name.indexOf ('.');
    if (dot > 0) { prefix = name.left (dot); action = name.mid (dot + 1); }
    GActionGroup *g = ctx ? gtkqt_find_action_group (ctx, prefix) : nullptr;
    if (!g && prefix == "app" && g_application_get_default ()) g = G_ACTION_GROUP (g_application_get_default ());
    if (!g || !g_action_group_has_action (g, action.constData ())) continue;
    a->setEnabled (g_action_group_get_action_enabled (g, action.constData ()));
    if (GVariant *st = g_action_group_get_action_state (g, action.constData ())) {
      if (g_variant_is_of_type (st, G_VARIANT_TYPE_BOOLEAN)) {
        a->setCheckable (true);
        a->setChecked (g_variant_get_boolean (st));
      } else if (a->property ("_gtkqt_target").isValid ()) {
        GVariant *t = g_variant_parse (nullptr, a->property ("_gtkqt_target").toByteArray ().constData (), nullptr, nullptr, nullptr);
        a->setCheckable (true);
        a->setChecked (t && g_variant_equal (t, st));
        if (t) g_variant_unref (t);
      }
      g_variant_unref (st);
    }
  }
}

static void fill_from_model (QWidget *target, GMenuModel *model, GtkWidget *context, bool *need_separator)
{
  int n = g_menu_model_get_n_items (model);
  bool is_menu = qobject_cast<QMenu *> (target) != nullptr;
  for (int i = 0; i < n; i++) {
    gchar *label = nullptr, *action = nullptr, *accel = nullptr, *icon = nullptr;
    g_menu_model_get_item_attribute (model, i, G_MENU_ATTRIBUTE_LABEL, "s", &label);
    g_menu_model_get_item_attribute (model, i, G_MENU_ATTRIBUTE_ACTION, "s", &action);
    g_menu_model_get_item_attribute (model, i, "accel", "s", &accel);
    g_menu_model_get_item_attribute (model, i, G_MENU_ATTRIBUTE_ICON, "s", &icon);
    GVariant *target_v = g_menu_model_get_item_attribute_value (model, i, G_MENU_ATTRIBUTE_TARGET, nullptr);
    GMenuModel *section = g_menu_model_get_item_link (model, i, G_MENU_LINK_SECTION);
    GMenuModel *submenu = g_menu_model_get_item_link (model, i, G_MENU_LINK_SUBMENU);
    if (section) {
      if (is_menu && *need_separator) static_cast<QMenu *> (target)->addSeparator ();
      bool inner = false;
      fill_from_model (target, section, context, &inner);
      *need_separator = true;
      g_object_unref (section);
    } else if (submenu) {
      auto *m = new QMenu (gtkqt_mnemonic (label), target);
      m->setProperty ("_gtkqt_context", QVariant::fromValue ((void *) context));
      bool inner = false;
      fill_from_model (m, submenu, context, &inner);
      QObject::connect (m, &QMenu::aboutToShow, m, [m] { refresh_model_actions (m); });
      if (auto *mb = qobject_cast<QMenuBar *> (target)) mb->addMenu (m);
      else static_cast<QMenu *> (target)->addMenu (m);
      *need_separator = true;
      g_object_unref (submenu);
    } else {
      auto *a = new QAction (gtkqt_mnemonic (label), target);
      if (icon) a->setIcon (gtkqt_icon (icon));
      if (action) a->setProperty ("_gtkqt_action", QByteArray (action));
      if (target_v) {
        gchar *s = g_variant_print (target_v, TRUE);
        a->setProperty ("_gtkqt_target", QByteArray (s));
        g_free (s);
      }
      QStringList accels;
      if (accel) accels << gtkqt_str (accel);
      if (action) {
        QString detailed = gtkqt_str (action);
        if (target_v) {
          gchar *d = g_action_print_detailed_name (action, target_v);
          detailed = gtkqt_str (d);
          g_free (d);
        }
        GtkApplication *app = nullptr;
        if (GApplication *ga = g_application_get_default ()) if (GTK_IS_APPLICATION (ga)) app = GTK_APPLICATION (ga);
        if (app) accels += gtkqt_application_accels (app, detailed);
      }
      if (!accels.isEmpty ()) a->setShortcut (gtkqt_accel_to_keyseq (accels.first ().toUtf8 ().constData ()));
      QObject::connect (a, &QAction::triggered, a, [a, target] {
        GtkQtEmitGuard guard;
        QByteArray name = a->property ("_gtkqt_action").toByteArray ();
        if (name.isEmpty ()) return;
        QWidget *w = target;
        GtkWidget *c = nullptr;
        while (w && !c) {
          QVariant v = w->property ("_gtkqt_context");
          c = v.isValid () ? static_cast<GtkWidget *> (v.value<void *> ()) : gtkqt_from_qobject (w);
          w = w->parentWidget ();
        }
        GVariant *t = nullptr;
        if (a->property ("_gtkqt_target").isValid ())
          t = g_variant_parse (nullptr, a->property ("_gtkqt_target").toByteArray ().constData (), nullptr, nullptr, nullptr);
        if (c) gtkqt_activate_action (c, name.constData (), t);
        else if (GApplication *app = g_application_get_default ()) {
          int dot = name.indexOf ('.');
          g_action_group_activate_action (G_ACTION_GROUP (app), name.mid (dot + 1).constData (), t);
        }
        if (t) g_variant_unref (t);
      });
      target->addAction (a);
      *need_separator = true;
    }
    if (target_v) g_variant_unref (target_v);
    g_free (label);
    g_free (action);
    g_free (accel);
    g_free (icon);
  }
}

QMenu *gtkqt_menu_from_model (GMenuModel *model, GtkWidget *context, QWidget *parent)
{
  auto *m = new QMenu (parent);
  m->setProperty ("_gtkqt_context", QVariant::fromValue ((void *) context));
  bool sep = false;
  if (model) fill_from_model (m, model, context, &sep);
  QObject::connect (m, &QMenu::aboutToShow, m, [m] { refresh_model_actions (m); });
  return m;
}

void gtkqt_menubar_fill_from_model (QWidget *menubar, GMenuModel *model, GtkWidget *context)
{
  for (QAction *a : menubar->actions ()) { menubar->removeAction (a); if (a->parent () == menubar) delete a; }
  for (QMenu *m : menubar->findChildren<QMenu *> (QString (), Qt::FindDirectChildrenOnly)) delete m;
  menubar->setProperty ("_gtkqt_context", QVariant::fromValue ((void *) context));
  bool sep = false;
  if (model) fill_from_model (menubar, model, context, &sep);
}

/* ======================================================================
 * GMenuModel -> GtkMenuItem widgets (GTK 3's GtkMenuTracker)
 *
 * gtk_menu_new_from_model, gtk_menu_bar_new_from_model and
 * gtk_menu_shell_bind_model fill the shell with real GtkMenuItems that
 * programs walk (Mousepad sets tooltips and status hints on them). Each
 * model and section is followed through items-changed; separators go
 * before a non-empty section with items before it; items with
 * hidden-when have no widget while hidden. An item checks or shows a
 * radio mark according to its action's state, through the action helper.
 * ====================================================================== */
namespace {
struct MTSection;
struct MTEntry {
  GtkWidget *item = nullptr;      /* a plain item (or nullptr while hidden) */
  MTSection *sub = nullptr;       /* a section link */
  QByteArray hidden_when, action;
};
struct MTracker;
struct MTSection {
  MTracker *t = nullptr;
  MTSection *parent = nullptr;
  GMenuModel *model = nullptr;
  gulong changed = 0;
  GtkWidget *separator = nullptr;
  QByteArray separator_label;
  std::vector<MTEntry> entries;
};
struct MTWatch { GActionGroup *g; gulong ids[3]; };
struct MTracker {
  GtkWidget *shell = nullptr;
  bool with_separators = true;
  MTSection *root = nullptr;
  bool dead = false;
  std::vector<MTWatch *> watches;   /* groups whose actions decide hidden-when */
};
}
static void mt_refresh (MTracker *t);

static void mt_section_free (MTSection *s);
static void mt_sync (MTracker *t);

static void mt_entry_clear (MTEntry &e)
{
  if (e.item) { GtkWidget *w = e.item; e.item = nullptr; gtk_widget_destroy (w); }
  if (e.sub) { mt_section_free (e.sub); e.sub = nullptr; }
}

static void mt_section_free (MTSection *s)
{
  if (s->changed) g_signal_handler_disconnect (s->model, s->changed);
  for (MTEntry &e : s->entries) mt_entry_clear (e);
  if (s->separator) gtk_widget_destroy (s->separator);
  g_object_unref (s->model);
  delete s;
}

static GActionGroup *mt_group (MTracker *t, const QByteArray &action, QByteArray *name)
{
  QByteArray prefix;
  *name = action;
  int dot = action.indexOf ('.');
  if (dot > 0) { prefix = action.left (dot); *name = action.mid (dot + 1); }
  GActionGroup *g = gtkqt_find_action_group (t->shell, prefix);
  if (!g && prefix == "app" && g_application_get_default ()) g = G_ACTION_GROUP (g_application_get_default ());
  return g;
}

static bool mt_hidden (MTracker *t, const MTEntry &e)
{
  if (e.hidden_when.isEmpty ()) return false;
  if (e.action.isEmpty ()) return e.hidden_when == "action-missing" || e.hidden_when == "action-disabled";
  QByteArray name;
  GActionGroup *g = mt_group (t, e.action, &name);
  if (!g) return false;           /* not attached yet: decided when it is */
  bool watched = false;
  for (MTWatch *w : t->watches) if (w->g == g) watched = true;
  if (!watched) {
    auto *w = new MTWatch { g, { 0, 0, 0 } };
    g_object_add_weak_pointer (G_OBJECT (g), (gpointer *) &w->g);
    auto cb2 = G_CALLBACK (+[] (GActionGroup *, const gchar *, MTracker *tt) { mt_refresh (tt); });
    auto cb3 = G_CALLBACK (+[] (GActionGroup *, const gchar *, gboolean, MTracker *tt) { mt_refresh (tt); });
    w->ids[0] = g_signal_connect (g, "action-added", cb2, t);
    w->ids[1] = g_signal_connect (g, "action-removed", cb2, t);
    w->ids[2] = g_signal_connect (g, "action-enabled-changed", cb3, t);
    t->watches.push_back (w);
  }
  if (!g_action_group_has_action (g, name.constData ())) return true;
  return e.hidden_when == "action-disabled" && !g_action_group_get_action_enabled (g, name.constData ());
}

static MTSection *mt_section_new (MTracker *t, MTSection *parent, GMenuModel *model);

static GtkWidget *mt_make_item (MTracker *t, GMenuModel *model, int i)
{
  gchar *label = nullptr, *action = nullptr, *accel = nullptr;
  g_menu_model_get_item_attribute (model, i, G_MENU_ATTRIBUTE_LABEL, "s", &label);
  g_menu_model_get_item_attribute (model, i, G_MENU_ATTRIBUTE_ACTION, "s", &action);
  g_menu_model_get_item_attribute (model, i, "accel", "s", &accel);
  GVariant *target = g_menu_model_get_item_attribute_value (model, i, G_MENU_ATTRIBUTE_TARGET, nullptr);
  GMenuModel *submenu = g_menu_model_get_item_link (model, i, G_MENU_LINK_SUBMENU);
  /* GTK's model menu item is a GtkCheckMenuItem that draws a mark only for
   * a stateful action; with an icon its child is a box (image, label) */
  GtkWidget *item = (GtkWidget *) g_object_new (GTK_TYPE_CHECK_MENU_ITEM, nullptr);
  if (auto *qa = gtkqt_q<QAction> (item)) qa->setCheckable (false);
  gchar *icon = nullptr;
  g_menu_model_get_item_attribute (model, i, G_MENU_ATTRIBUTE_ICON, "s", &icon);
  if (icon && !submenu) {
    GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget *img = gtk_image_new_from_icon_name (icon, GTK_ICON_SIZE_MENU);
    GtkWidget *l = gtk_label_new_with_mnemonic (label ? label : "");
    gtk_box_pack_start (GTK_BOX (box), img, FALSE, FALSE, 0);
    gtk_box_pack_start (GTK_BOX (box), l, TRUE, TRUE, 0);
    gtk_widget_show_all (box);
    gtk_container_add (GTK_CONTAINER (item), box);
  } else {
    gtk_menu_item_set_use_underline (GTK_MENU_ITEM (item), TRUE);
    gtk_menu_item_set_label (GTK_MENU_ITEM (item), label ? label : "");
  }
  g_free (icon);
  g_object_set_data (G_OBJECT (item), "gtkqt-model-item", GINT_TO_POINTER (1));
  g_object_set_data (G_OBJECT (item), "gtkqt-action-context", t->shell);
  if (submenu) {
    GtkWidget *sub = gtk_menu_new ();
    /* submenu-action: its state is TRUE while the submenu is open; programs
     * fill the submenu when it turns TRUE (Mousepad's recent files, tabs) */
    gchar *sub_action = nullptr;
    if (g_menu_model_get_item_attribute (model, i, "submenu-action", "s", &sub_action)) {
      g_object_set_data_full (G_OBJECT (item), "gtkqt-submenu-action", sub_action, g_free);
      if (auto *qm = gtkqt_q<QMenu> (sub)) {
        auto set = [item] (bool open) {
          const char *name = (const char *) g_object_get_data (G_OBJECT (item), "gtkqt-submenu-action");
          QByteArray full = name, prefix, act = full;
          int dot = full.indexOf ('.');
          if (dot > 0) { prefix = full.left (dot); act = full.mid (dot + 1); }
          GActionGroup *g = gtkqt_find_action_group (item, prefix);
          if (g && g_action_group_has_action (g, act.constData ()))
            g_action_group_change_action_state (g, act.constData (), g_variant_new_boolean (open));
        };
        QObject::connect (qm, &QMenu::aboutToShow, qm, [set] { set (true); });
        QObject::connect (qm, &QMenu::aboutToHide, qm, [set] { set (false); });
      }
    }
    gtk_menu_shell_bind_model (GTK_MENU_SHELL (sub), submenu, nullptr, TRUE);
    gtk_menu_item_set_submenu (GTK_MENU_ITEM (item), sub);
    g_object_unref (submenu);
  }
  if (action) {
    if (target) gtk_actionable_set_action_target_value (GTK_ACTIONABLE (item), target);
    gtk_actionable_set_action_name (GTK_ACTIONABLE (item), action);
  }
  /* accelerators: the item's own, or the application's for its action */
  QStringList accels;
  if (accel) accels << gtkqt_str (accel);
  if (action) {
    gchar *d = g_action_print_detailed_name (action, target);
    if (GApplication *ga = g_application_get_default ())
      if (GTK_IS_APPLICATION (ga)) accels += gtkqt_application_accels (GTK_APPLICATION (ga), gtkqt_str (d));
    g_free (d);
  }
  if (!accels.isEmpty ()) {
    QKeySequence ks = gtkqt_accel_to_keyseq (accels.first ().toUtf8 ().constData ());
    if (auto *a = gtkqt_q<QAction> (item)) a->setShortcut (ks);
    /* the accel label goes with the label when a program repacks it */
    std::function<void (GtkWidget *)> mark = [&] (GtkWidget *w) {
      if (GTK_IS_LABEL (w)) g_object_set_data_full (G_OBJECT (w), "gtkqt-accel", g_strdup (ks.toString ().toUtf8 ().constData ()), g_free);
      for (GList *l = w->priv->children; l; l = l->next) mark ((GtkWidget *) l->data);
    };
    mark (item);
  }
  gtk_widget_show (item);
  if (target) g_variant_unref (target);
  g_free (label);
  g_free (action);
  g_free (accel);
  return item;
}

static void mt_fill_entry (MTSection *s, int i, MTEntry &e)
{
  GMenuModel *section = g_menu_model_get_item_link (s->model, i, G_MENU_LINK_SECTION);
  if (section) {
    e.sub = mt_section_new (s->t, s, section);
    gchar *l = nullptr;
    if (g_menu_model_get_item_attribute (s->model, i, G_MENU_ATTRIBUTE_LABEL, "s", &l)) { e.sub->separator_label = l; g_free (l); }
    g_object_unref (section);
    return;
  }
  gchar *hw = nullptr, *action = nullptr;
  g_menu_model_get_item_attribute (s->model, i, "hidden-when", "s", &hw);
  g_menu_model_get_item_attribute (s->model, i, G_MENU_ATTRIBUTE_ACTION, "s", &action);
  e.hidden_when = hw;
  e.action = action;
  g_free (hw);
  g_free (action);
  if (!mt_hidden (s->t, e)) e.item = mt_make_item (s->t, s->model, i);
}

/* the widgets as they are now, in menu order */
static void mt_collect (MTSection *s, QList<GtkWidget *> &out);
static void mt_collect_entry (MTEntry &e, QList<GtkWidget *> &out)
{
  if (e.sub) mt_collect (e.sub, out);
  else if (e.item) out << e.item;
}
static void mt_collect (MTSection *s, QList<GtkWidget *> &out)
{
  if (s->separator) out << s->separator;
  for (MTEntry &e : s->entries) mt_collect_entry (e, out);
}

static void mt_items_changed (GMenuModel *, gint pos, gint removed, gint added, MTSection *s)
{
  /* GTK removes by position: a program may have replaced one of our items
   * by its own at the same place (Mousepad's old style menus) */
  QList<GtkWidget *> before, gone, replaced;
  mt_collect (s->t->root, before);
  for (int k = 0; k < removed && pos + k < (int) s->entries.size (); k++) mt_collect_entry (s->entries[pos + k], gone);
  GList *kids = s->t->shell->priv->children;
  for (GtkWidget *w : gone) {
    auto *actual = (GtkWidget *) g_list_nth_data (kids, before.indexOf (w));
    if (actual && actual != w && !before.contains (actual)) replaced << actual;
  }
  for (int k = 0; k < removed && pos < (int) s->entries.size (); k++) {
    mt_entry_clear (s->entries[pos]);
    s->entries.erase (s->entries.begin () + pos);
  }
  for (GtkWidget *w : replaced) gtk_widget_destroy (w);
  for (int k = 0; k < added; k++) {
    s->entries.insert (s->entries.begin () + pos + k, MTEntry ());
    mt_fill_entry (s, pos + k, s->entries[pos + k]);
  }
  mt_sync (s->t);
}

static MTSection *mt_section_new (MTracker *t, MTSection *parent, GMenuModel *model)
{
  auto *s = new MTSection;
  s->t = t;
  s->parent = parent;
  s->model = (GMenuModel *) g_object_ref (model);
  int n = g_menu_model_get_n_items (model);
  s->entries.resize (n);
  for (int i = 0; i < n; i++) mt_fill_entry (s, i, s->entries[i]);
  s->changed = g_signal_connect (model, "items-changed", G_CALLBACK (mt_items_changed), s);
  return s;
}

/* separators, then the widgets in model order (as GTK's tracker) */
static int mt_layout (MTSection *s, QList<GtkWidget *> &out, bool could_have_separator)
{
  QList<GtkWidget *> mine;
  int n = 0;
  for (MTEntry &e : s->entries) {
    if (e.sub) {
      bool sep = (s->t->with_separators && n > 0) || !e.sub->separator_label.isEmpty ();
      n += mt_layout (e.sub, mine, sep);
    } else if (e.item) {
      mine << e.item;
      n++;
    }
  }
  bool want = s->parent && could_have_separator && n > 0;
  if (want && !s->separator) {
    s->separator = gtk_separator_menu_item_new ();
    gtk_widget_show (s->separator);
  } else if (!want && s->separator) {
    gtk_widget_destroy (s->separator);
    s->separator = nullptr;
  }
  if (s->separator) out << s->separator;
  out += mine;
  return n + (s->separator ? 1 : 0);
}

static void mt_sync (MTracker *t)
{
  if (t->dead) return;
  QList<GtkWidget *> order;
  mt_layout (t->root, order, false);
  /* the tracker's widgets keep their relative order; insert the new ones */
  for (int i = 0; i < order.size (); i++) {
    GtkWidget *w = order.at (i);
    if (g_object_get_data (G_OBJECT (w), "gtkqt-tracked")) continue;   /* programs may move or replace ours */
    g_object_set_data (G_OBJECT (w), "gtkqt-tracked", GINT_TO_POINTER (1));
    gtk_menu_shell_insert (GTK_MENU_SHELL (t->shell), w, i);
  }
}

/* our widget goes, and what a program put in its place (GTK removes by position) */
static void mt_destroy_placed (MTracker *t, GtkWidget *w, const QList<GtkWidget *> &before)
{
  int at = before.indexOf (w);
  auto *actual = at >= 0 ? (GtkWidget *) g_list_nth_data (t->shell->priv->children, at) : nullptr;
  g_object_ref (w);   /* the replacement may hold the only other reference to ours */
  if (actual && actual != w && !before.contains (actual)) gtk_widget_destroy (actual);
  gtk_widget_destroy (w);
  g_object_unref (w);
}

/* hidden-when follows the action */
static bool mt_refresh_hidden (MTSection *s, const QList<GtkWidget *> &before)
{
  bool changed = false;
  for (size_t i = 0; i < s->entries.size (); i++) {
    MTEntry &e = s->entries[i];
    if (e.sub) { changed |= mt_refresh_hidden (e.sub, before); continue; }
    if (e.hidden_when.isEmpty ()) continue;
    bool hide = mt_hidden (s->t, e);
    if (hide && e.item) { GtkWidget *w = e.item; e.item = nullptr; mt_destroy_placed (s->t, w, before); changed = true; }
    else if (!hide && !e.item) { e.item = mt_make_item (s->t, s->model, (int) i); changed = true; }
  }
  return changed;
}

static void mt_refresh (MTracker *t)
{
  if (t->dead) return;
  QList<GtkWidget *> before;
  mt_collect (t->root, before);
  if (mt_refresh_hidden (t->root, before)) mt_sync (t);
  /* the menu may have been attached since its items were made */
  QList<GtkWidget *> ours;
  mt_collect (t->root, ours);
  for (GtkWidget *item : ours) {
    gtkqt_action_helper_rebind (item);
    if (GTK_IS_MENU_ITEM (item))
      if (GtkWidget *sub = gtk_menu_item_get_submenu (GTK_MENU_ITEM (item)))
        if (auto *st = (MTracker *) g_object_get_data (G_OBJECT (sub), "gtkqt-menu-tracker")) mt_refresh (st);
  }
}

static void mt_free (gpointer p)
{
  auto *t = (MTracker *) p;
  t->dead = true;
  for (MTWatch *w : t->watches) {
    if (w->g) {
      for (gulong id : w->ids) g_signal_handler_disconnect (w->g, id);
      g_object_remove_weak_pointer (G_OBJECT (w->g), (gpointer *) &w->g);
    }
    delete w;
  }
  if (t->root) mt_section_free (t->root);
  delete t;
}

/* ======================================================================
 * GtkMenuShell / GtkMenuBar / GtkMenu
 * ====================================================================== */
static QAction *item_action (GtkWidget *child)
{
  QObject *o = gtkqt_obj (child);
  if (auto *a = qobject_cast<QAction *> (o)) return a;
  /* arbitrary widget inside a menu: wrap it */
  auto *wa = static_cast<QWidgetAction *> (g_object_get_data (G_OBJECT (child), "gtkqt-widget-action"));
  if (!wa && qobject_cast<QWidget *> (o)) {
    wa = new QWidgetAction (nullptr);
    wa->setDefaultWidget (static_cast<QWidget *> (o));
    g_object_set_data (G_OBJECT (child), "gtkqt-widget-action", wa);
  }
  return wa;
}

static void shell_place (GtkContainer *c, GtkWidget *child)
{
  QWidget *shell = gtkqt_qw (GTK_WIDGET (c));
  QAction *a = item_action (child);
  if (!shell || !a) return;
  int pos = child->priv->grid_left;
  QList<QAction *> acts = shell->actions ();
  if (pos >= 0 && pos < acts.size ()) shell->insertAction (acts.at (pos), a);
  else shell->addAction (a);
}

static void shell_unplace (GtkContainer *c, GtkWidget *child)
{
  QWidget *shell = gtkqt_qw (GTK_WIDGET (c));
  if (shell) if (QAction *a = item_action (child)) shell->removeAction (a);
}

static void shell_add (GtkContainer *c, GtkWidget *child)
{
  child->priv->grid_left = -1;
  gtkqt_container_adopt (c, child);
}

static QObject *menubar_create (GtkWidget *) { return new QMenuBar; }

/* GTK's select / deselect follow the highlighted item */
static void menu_set_selected (QWidget *menu, QAction *a)
{
  QPointer<QAction> *prev = menu->property ("_gtkqt_selected").value<QPointer<QAction> *> ();
  if (!prev) {
    prev = new QPointer<QAction>;
    menu->setProperty ("_gtkqt_selected", QVariant::fromValue (prev));
    QObject::connect (menu, &QObject::destroyed, [prev] { delete prev; });
  }
  if (prev->data () == a) return;
  if (QAction *old = prev->data ())
    if (GtkWidget *ow = gtkqt_from_qobject (old)) if (!ow->priv->destroyed) g_signal_emit_by_name (ow, "deselect");
  *prev = a;
  if (a)
    if (GtkWidget *nw = gtkqt_from_qobject (a)) if (GTK_IS_MENU_ITEM (nw)) g_signal_emit_by_name (nw, "select");
}

static void menu_item_sync_box (GtkWidget *item);
static QIcon menu_widget_icon (GtkWidget *w);
/* a GTK menu writes shortcuts as GTK does ("Shift+Ctrl+C", "Delete"),
 * not as Qt does ("Ctrl+Shift+C", "Del"); GIMP 2.10's accel-path items */
class GtkQtMenu : public QMenu {
public:
  using QMenu::QMenu;
protected:
  void initStyleOption (QStyleOptionMenuItem *o, const QAction *a) const override
  {
    QMenu::initStyleOption (o, a);
    if (!a || a->text ().contains ('\t') || a->shortcut ().isEmpty ()) return;
    int t = o->text.indexOf ('\t');
    if (t < 0) return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    int combo = a->shortcut ()[0].toCombined ();
#else
    int combo = a->shortcut ()[0];
#endif
    Qt::KeyboardModifiers qm (combo & Qt::KeyboardModifierMask);
    guint mods = 0;
    if (qm & Qt::ShiftModifier) mods |= GDK_SHIFT_MASK;
    if (qm & Qt::ControlModifier) mods |= GDK_CONTROL_MASK;
    if (qm & Qt::AltModifier) mods |= GDK_MOD1_MASK;
    if (qm & Qt::MetaModifier) mods |= GDK_SUPER_MASK;
    int key = combo & ~Qt::KeyboardModifierMask;
    QString txt = key >= 0x20 && key < 0x7f ? QString (QChar (key)).toLower () : QString ();
    guint kv = gtkqt_qt_key_to_keyval (key, txt, Qt::NoModifier);
    if (!kv) return;
    gchar *l = gtk_accelerator_get_label (kv, (GdkModifierType) mods);
    o->text = o->text.left (t + 1) + QString::fromUtf8 (l);
    g_free (l);
  }
};

static QObject *menu_create (GtkWidget *w)
{
  auto *m = new GtkQtMenu;
  /* a popup shows the menu widget: "show" before it is laid out (programs
   * fill it then, like Mousepad's text view menu), "hide" after */
  gtkqt_connect (w, m, &QMenu::aboutToShow, [] (GtkWidget *mw) {
    /* items holding boxes draw their pictures afresh (GIMP's colour swatches) */
    for (GList *l = mw->priv->children; l; l = l->next)
      if (GTK_IS_MENU_ITEM (l->data) && !((GtkWidget *) l->data)->priv->destroyed) {
        menu_item_sync_box ((GtkWidget *) l->data);
        GtkWidget *img = (GtkWidget *) g_object_get_data (G_OBJECT (l->data), "gtkqt-image");
        if (img && !GTK_IS_IMAGE (img))
          if (auto *a = gtkqt_q<QAction> ((GtkWidget *) l->data)) a->setIcon (menu_widget_icon (img));
      }
    if (mw->priv->visible) return;
    mw->priv->visible = true;
    mw->flags |= GTK_VISIBLE;
    g_signal_emit_by_name (mw, "show");
    g_object_notify (G_OBJECT (mw), "visible");
  });
  gtkqt_connect (w, m, &QMenu::aboutToHide, [] (GtkWidget *mw) {
    if (auto *qm = gtkqt_q<QMenu> (mw)) menu_set_selected (qm, nullptr);
    g_signal_emit_by_name (mw, "deactivate");
    if (!mw->priv->visible || mw->priv->destroyed) return;
    mw->priv->visible = false;
    mw->flags &= ~GTK_VISIBLE;
    g_signal_emit_by_name (mw, "hide");
    g_object_notify (G_OBJECT (mw), "visible");
  });
  QObject::connect (m, &QMenu::hovered, m, [m] (QAction *a) { menu_set_selected (m, a); });
  return m;
}

G_DEFINE_TYPE (GtkMenuShell, gtk_menu_shell, GTK_TYPE_CONTAINER)
G_DEFINE_TYPE (GtkMenuBar, gtk_menu_bar, GTK_TYPE_MENU_SHELL)
G_DEFINE_TYPE (GtkMenu, gtk_menu, GTK_TYPE_MENU_SHELL)
static void gtk_menu_shell_init (GtkMenuShell *) {}
static void gtk_menu_shell_class_init (GtkMenuShellClass *klass)
{
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), shell_place, shell_unplace);
  GTK_CONTAINER_CLASS (klass)->add = shell_add;
  g_signal_new ("deactivate", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("selection-done", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}
static void gtk_menu_bar_init (GtkMenuBar *) {}
static void gtk_menu_bar_class_init (GtkMenuBarClass *klass) { gtkqt_set_create (GTK_WIDGET_CLASS (klass), menubar_create); }
/* a menu attached with gtk_menu_attach_to_widget belongs to the attach
 * widget, as in GTK: attaching sinks it, detaching drops that reference
 * (so the menu goes unless the program holds another), and a destroyed
 * menu detaches itself */
struct GtkQtMenuAttach { GtkWidget *widget; GtkMenuDetachFunc detacher; };
static void menu_destroyed (GtkWidget *w, gpointer)
{
  if (g_object_get_data (G_OBJECT (w), "gtkqt-menu-attach")) gtk_menu_detach (GTK_MENU (w));
}
static void gtk_menu_init (GtkMenu *m)
{
  GTK_WIDGET (m)->priv->visible = false;
  g_signal_connect (m, "destroy", G_CALLBACK (menu_destroyed), nullptr);
}
static void gtk_menu_class_init (GtkMenuClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), menu_create);
  gtkqt_prop (klass, g_param_spec_object ("attach-widget", nullptr, nullptr, GTK_TYPE_WIDGET, G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) {
                auto *w = (GtkWidget *) g_value_get_object (v);
                if (g_object_get_data (o, "gtkqt-menu-attach")) gtk_menu_detach (GTK_MENU (o));
                if (w) gtk_menu_attach_to_widget (GTK_MENU (o), w, nullptr);
              },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_menu_get_attach_widget (GTK_MENU (o))); });
}

extern "C" {

void gtk_menu_shell_insert (GtkMenuShell *menu_shell, GtkWidget *child, gint position)
{
  g_return_if_fail (GTK_IS_MENU_SHELL (menu_shell));
  if (child->parent) return;
  child->priv->grid_left = position;
  gtkqt_container_adopt (GTK_CONTAINER (menu_shell), child);
  if (GTK_IS_TEAROFF_MENU_ITEM (child))
    if (auto *m = gtkqt_q<QMenu> (GTK_WIDGET (menu_shell))) m->setTearOffEnabled (true);
  /* the list in menu order, as the items were placed */
  GtkWidgetPrivate *p = GTK_WIDGET (menu_shell)->priv;
  if (position >= 0 && position < (gint) g_list_length (p->children) - 1) {
    p->children = g_list_remove (p->children, child);
    p->children = g_list_insert (p->children, child, position);
    gtkqt_sync_public_children (GTK_WIDGET (menu_shell));
  }
}

void gtk_menu_shell_append (GtkMenuShell *menu_shell, GtkWidget *child) { gtk_menu_shell_insert (menu_shell, child, -1); }

/* moves a menu's item to position (-1: the end) */
void gtk_menu_reorder_child (GtkMenu *menu, GtkWidget *child, gint position)
{
  g_return_if_fail (GTK_IS_MENU (menu) && GTK_IS_WIDGET (child) && child->parent == GTK_WIDGET (menu));
  GtkWidgetPrivate *p = GTK_WIDGET (menu)->priv;
  p->children = g_list_remove (p->children, child);
  p->children = g_list_insert (p->children, child, position);
  gtkqt_sync_public_children (GTK_WIDGET (menu));
  auto *m = gtkqt_q<QMenu> (GTK_WIDGET (menu));
  auto *a = gtkqt_q<QAction> (child);
  if (!m || !a) return;
  m->removeAction (a);
  GList *next = g_list_find (p->children, child)->next;
  QAction *before = nullptr;
  for (; next && !before; next = next->next) before = gtkqt_q<QAction> ((GtkWidget *) next->data);
  if (before && m->actions ().contains (before)) m->insertAction (before, a);
  else m->addAction (a);
}

/* pops the menu (or the menu bar's open menu) down; "deactivate" follows */
void gtk_menu_shell_deactivate (GtkMenuShell *menu_shell)
{
  g_return_if_fail (GTK_IS_MENU_SHELL (menu_shell));
  if (auto *m = gtkqt_q<QMenu> (GTK_WIDGET (menu_shell))) {
    if (m->isVisible ()) m->hide ();
    return;
  }
  if (auto *bar = gtkqt_q<QMenuBar> (GTK_WIDGET (menu_shell))) {
    if (QAction *a = bar->activeAction (); a && a->menu ()) a->menu ()->hide ();
  }
  g_signal_emit_by_name (menu_shell, "deactivate");
}

/* Qt's menus take the keyboard while they are up; the setting is kept */
void gtk_menu_shell_set_take_focus (GtkMenuShell *menu_shell, gboolean take_focus)
{
  g_object_set_data (G_OBJECT (menu_shell), "gtkqt-no-take-focus", GINT_TO_POINTER (!take_focus));
}
gboolean gtk_menu_shell_get_take_focus (GtkMenuShell *menu_shell)
{
  return !g_object_get_data (G_OBJECT (menu_shell), "gtkqt-no-take-focus");
}
void gtk_menu_shell_prepend (GtkMenuShell *menu_shell, GtkWidget *child) { gtk_menu_shell_insert (menu_shell, child, 0); }
void gtk_menu_append (GtkMenu *menu, GtkWidget *child) { gtk_menu_shell_append (GTK_MENU_SHELL (menu), child); }
void gtk_menu_prepend (GtkMenu *menu, GtkWidget *child) { gtk_menu_shell_prepend (GTK_MENU_SHELL (menu), child); }
void gtk_menu_bar_append (GtkMenuBar *menu, GtkWidget *child) { gtk_menu_shell_append (GTK_MENU_SHELL (menu), child); }

GtkWidget *gtk_menu_bar_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_MENU_BAR, nullptr); }

void gtk_menu_shell_bind_model (GtkMenuShell *menu_shell, GMenuModel *model, const gchar *, gboolean with_separators)
{
  GtkWidget *shell = GTK_WIDGET (menu_shell);
  g_object_set_data (G_OBJECT (shell), "gtkqt-menu-tracker", nullptr);
  GList *old = g_list_copy (shell->priv->children);
  for (GList *l = old; l; l = l->next) gtk_widget_destroy ((GtkWidget *) l->data);
  g_list_free (old);
  if (!model) return;
  auto *t = new MTracker;
  t->shell = shell;
  t->with_separators = with_separators && !GTK_IS_MENU_BAR (shell);
  t->root = mt_section_new (t, nullptr, model);
  g_object_set_data_full (G_OBJECT (shell), "gtkqt-menu-tracker", t, mt_free);
  mt_sync (t);
  if (auto *m = gtkqt_q<QMenu> (shell)) QObject::connect (m, &QMenu::aboutToShow, m, [t] { mt_refresh (t); });
  /* a menubar finds its window's actions once it is packed */
  g_signal_connect_data (shell, "hierarchy-changed", G_CALLBACK (+[] (GtkWidget *w, GtkWidget *, gpointer) {
    if (auto *tt = (MTracker *) g_object_get_data (G_OBJECT (w), "gtkqt-menu-tracker")) mt_refresh (tt);
  }), nullptr, nullptr, (GConnectFlags) 0);
}

GtkWidget *gtk_menu_bar_new_from_model (GMenuModel *model)
{
  GtkWidget *w = gtk_menu_bar_new ();
  gtk_menu_shell_bind_model (GTK_MENU_SHELL (w), model, nullptr, FALSE);
  return w;
}

GtkWidget *gtk_menu_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_MENU, nullptr); }

GtkWidget *gtk_menu_new_from_model (GMenuModel *model)
{
  GtkWidget *w = gtk_menu_new ();
  gtk_menu_shell_bind_model (GTK_MENU_SHELL (w), model, nullptr, TRUE);
  return w;
}

void gtk_menu_popup (GtkMenu *menu, GtkWidget *, GtkWidget *, GtkMenuPositionFunc func, gpointer data, guint, guint32)
{
  auto *m = gtkqt_q<QMenu> (GTK_WIDGET (menu));
  if (!m) return;
  QPoint pos = QCursor::pos ();
  if (func) {
    gint x = pos.x (), y = pos.y ();
    gboolean push_in = FALSE;
    if (gtkqt_api == 1)   /* GTK 1.2's position function has no push_in */
      reinterpret_cast<void (*) (GtkMenu *, gint *, gint *, gpointer)> (func) (menu, &x, &y, data);
    else
      reinterpret_cast<void (*) (GtkMenu *, gint *, gint *, gboolean *, gpointer)> (func) (menu, &x, &y, &push_in, data);
    pos = QPoint (x, y);
  }
  m->popup (pos);
}

void gtk_menu_popup_at_pointer (GtkMenu *menu, const GdkEvent *) { gtk_menu_popup (menu, nullptr, nullptr, nullptr, nullptr, 0, 0); }

void gtk_menu_popup_at_widget (GtkMenu *menu, GtkWidget *widget, int, int, const GdkEvent *)
{
  auto *m = gtkqt_q<QMenu> (GTK_WIDGET (menu));
  QWidget *w = gtkqt_qw (widget);
  if (!m) return;
  m->popup (w ? w->mapToGlobal (QPoint (0, w->height ())) : QCursor::pos ());
  if (g_object_get_data (G_OBJECT (menu), "gtkqt-select-first")) {
    g_object_set_data (G_OBJECT (menu), "gtkqt-select-first", nullptr);
    for (QAction *a : m->actions ())
      if (!a->isSeparator () && a->isVisible () && a->isEnabled ()) { m->setActiveAction (a); break; }
  }
}

void gtk_menu_popdown (GtkMenu *menu) { if (auto *m = gtkqt_q<QMenu> (GTK_WIDGET (menu))) m->hide (); }
void gtk_menu_attach_to_widget (GtkMenu *menu, GtkWidget *attach_widget, GtkMenuDetachFunc detacher)
{
  g_return_if_fail (GTK_IS_MENU (menu) && GTK_IS_WIDGET (attach_widget));
  if (g_object_get_data (G_OBJECT (menu), "gtkqt-menu-attach")) {
    g_warning ("gtk_menu_attach_to_widget(): menu already attached to %s", G_OBJECT_TYPE_NAME (attach_widget));
    return;
  }
  g_object_ref_sink (menu);
  g_object_set_data_full (G_OBJECT (menu), "gtkqt-menu-attach", new GtkQtMenuAttach { attach_widget, detacher },
                          [] (gpointer p) { delete static_cast<GtkQtMenuAttach *> (p); });
  g_object_set_data (G_OBJECT (menu), "gtkqt-attach-widget", attach_widget);
  g_object_notify (G_OBJECT (menu), "attach-widget");
  /* a model menu now reaches its actions */
  if (auto *t = (MTracker *) g_object_get_data (G_OBJECT (menu), "gtkqt-menu-tracker")) mt_refresh (t);
}
void gtk_menu_detach (GtkMenu *menu)
{
  g_return_if_fail (GTK_IS_MENU (menu));
  auto *a = static_cast<GtkQtMenuAttach *> (g_object_steal_data (G_OBJECT (menu), "gtkqt-menu-attach"));
  if (!a) {
    g_warning ("gtk_menu_detach(): menu is not attached");
    return;
  }
  if (auto *m = gtkqt_q<QMenu> (GTK_WIDGET (menu))) m->hide ();
  if (a->detacher) a->detacher (a->widget, menu);
  g_object_set_data (G_OBJECT (menu), "gtkqt-attach-widget", nullptr);
  delete a;
  g_object_notify (G_OBJECT (menu), "attach-widget");
  g_object_unref (menu);
}
/* the widget the menu pops up from: its menu item for a submenu */
GtkWidget *gtk_menu_get_attach_widget (GtkMenu *menu)
{
  return (GtkWidget *) g_object_get_data (G_OBJECT (menu), "gtkqt-attach-widget");
}

void gtk_menu_set_accel_group (GtkMenu *menu, GtkAccelGroup *accel_group)
{
  g_object_set_data (G_OBJECT (menu), "gtkqt-accel-group", accel_group);
}

void gtk_menu_set_title (GtkMenu *menu, const gchar *title) { if (auto *m = gtkqt_q<QMenu> (GTK_WIDGET (menu))) m->setTitle (gtkqt_str (title)); }

} /* extern "C" */

/* ======================================================================
 * GtkMenuItem family
 * ====================================================================== */
static QObject *menu_item_create (GtkWidget *w)
{
  auto *a = new QAction (nullptr);
  gtkqt_connect (w, a, &QAction::triggered, [] (GtkWidget *mw, bool) { g_signal_emit_by_name (mw, "activate"); });
  return a;
}

/* "activate" runs the item's action (GtkActionable), so a program that
 * emits it on an item runs the action too */
static void menu_item_real_activate (GtkWidget *mw)
{
  if (const char *action = (const char *) g_object_get_data (G_OBJECT (mw), "gtkqt-action-name")) {
    gtkqt_activate_action (mw, action, (GVariant *) g_object_get_data (G_OBJECT (mw), "gtkqt-action-target"));
    if (!mw->priv->destroyed) gtkqt_action_helper_sync (mw);
  }
}

/* the state an action gives a menu item, without activating it */
void gtkqt_menu_item_show_state (GtkWidget *item, gboolean radio, gboolean active)
{
  auto *qa = gtkqt_q<QAction> (item);
  if (!qa) return;
  qa->setCheckable (true);
  if (radio && !qa->actionGroup ()) {
    auto *grp = new QActionGroup (qa);
    grp->setExclusionPolicy (QActionGroup::ExclusionPolicy::ExclusiveOptional);
    grp->addAction (qa);
  }
  if (qa->isChecked () != !!active) qa->setChecked (active);
}

/* A box in a menu item (GIMP's: [swatch] label [shortcut label]): the
 * first label is the item's text, a later label the shortcut shown at the
 * right (after a tab: QMenu draws it, Qt does not bind it), and any other
 * widget the icon, drawn as it would be in the item. */
static QString menu_label_text (GtkWidget *l)
{
  QString t = gtk_label_get_use_underline (GTK_LABEL (l)) ? gtkqt_mnemonic (gtk_label_get_label (GTK_LABEL (l)))
                                                         : gtkqt_str (gtk_label_get_text (GTK_LABEL (l))).replace ('&', QStringLiteral ("&&"));
  while (t.endsWith (' ')) t.chop (1);   /* padding before an accelerator */
  return t;
}
static void menu_box_parts (GtkWidget *w, QList<GtkWidget *> &labels, GtkWidget *&other)
{
  if (!w->priv || w->priv->destroyed || !gtk_widget_get_visible (w)) return;
  if (GTK_IS_LABEL (w)) { labels << w; return; }
  if (GTK_IS_CONTAINER (w) && !GTK_IS_CHECK_BUTTON (w) && w->priv->children) {
    for (GList *l = w->priv->children; l; l = l->next) menu_box_parts ((GtkWidget *) l->data, labels, other);
    return;
  }
  if (!other && !GTK_IS_CHECK_BUTTON (w) && !GTK_IS_CHECK_MENU_ITEM (w)) other = w;
}
static bool s_menu_icon_grabbing = false;   /* taking a picture draws it: not a change */
static QIcon menu_widget_icon (GtkWidget *w)
{
  if (GTK_IS_IMAGE (w)) {
    if (const char *name = (const char *) g_object_get_data (G_OBJECT (w), "gtkqt-icon-name")) return gtkqt_icon (name);
    if (auto *l = gtkqt_q<QLabel> (w)) { QPixmap pm = l->pixmap (Qt::ReturnByValue); if (!pm.isNull ()) return QIcon (pm); }
    return QIcon ();
  }
  /* a widget that draws itself (a colour swatch, a preview): its picture */
  QWidget *qw = gtkqt_qw (w);
  if (!qw) return QIcon ();
  GtkRequisition r;
  gtk_widget_get_preferred_size (w, &r, nullptr);
  int px = QApplication::style ()->pixelMetric (QStyle::PM_SmallIconSize);
  QSize sz (r.width > 0 ? r.width : px, r.height > 0 ? r.height : px);
  if (qw->size () != sz) qw->resize (sz);
  GtkAllocation a = { 0, 0, sz.width (), sz.height () };
  gtk_widget_size_allocate (w, &a);
  s_menu_icon_grabbing = true;
  GtkWidget *was = gtkqt_picture_widget;
  gtkqt_picture_widget = w;
  QPixmap pm = qw->grab (QRect (QPoint (0, 0), sz));
  gtkqt_picture_widget = was;
  s_menu_icon_grabbing = false;
  return pm.isNull () ? QIcon () : QIcon (pm);
}
static void menu_item_sync_box (GtkWidget *item)
{
  auto *a = gtkqt_q<QAction> (item);
  GtkWidget *child = gtk_bin_get_child (GTK_BIN (item));
  if (!a || !child || GTK_IS_LABEL (child)) return;
  QList<GtkWidget *> labels;
  GtkWidget *other = nullptr;
  menu_box_parts (child, labels, other);
  if (labels.isEmpty ()) return;
  QString t = menu_label_text (labels[0]);
  if (labels.size () > 1) {
    QString acc = gtkqt_str (gtk_label_get_text (GTK_LABEL (labels.last ()))).trimmed ();
    if (!acc.isEmpty () && a->shortcut ().isEmpty ()) t += QLatin1Char ('\t') + acc;
  }
  if (a->text () != t) a->setText (t);
  if (other) a->setIcon (menu_widget_icon (other));
  else if (!g_object_get_data (G_OBJECT (item), "gtkqt-image")) a->setIcon (QIcon ());
}
/* boxes and labels in it tell the item when they change */
static void menu_item_watch_box (GtkWidget *item, GtkWidget *w)
{
  if (g_object_get_data (G_OBJECT (w), "gtkqt-menu-watch") == item) return;
  g_object_set_data (G_OBJECT (w), "gtkqt-menu-watch", item);
  auto resync = +[] (GtkWidget *, gpointer, GtkWidget *it) { menu_item_sync_box (it); };
  if (GTK_IS_LABEL (w)) {
    g_signal_connect_object (w, "notify::label", G_CALLBACK (+[] (GtkWidget *, GParamSpec *, GtkWidget *it) { menu_item_sync_box (it); }), item, (GConnectFlags) 0);
    g_signal_connect_object (w, "notify::visible", G_CALLBACK (+[] (GtkWidget *, GParamSpec *, GtkWidget *it) { menu_item_sync_box (it); }), item, (GConnectFlags) 0);
    return;
  }
  if (GTK_IS_CONTAINER (w)) {
    g_signal_connect_object (w, "add", G_CALLBACK (+[] (GtkWidget *, GtkWidget *ch, GtkWidget *it) { menu_item_watch_box (it, ch); menu_item_sync_box (it); }), item, (GConnectFlags) 0);
    g_signal_connect_object (w, "remove", G_CALLBACK (resync), item, G_CONNECT_AFTER);
    for (GList *l = w->priv->children; l; l = l->next) menu_item_watch_box (item, (GtkWidget *) l->data);
  }
}

void gtkqt_menu_item_redrawn (GtkWidget *item)
{
  if (s_menu_icon_grabbing || !item->priv || item->priv->destroyed || g_object_get_data (G_OBJECT (item), "gtkqt-menu-redraw")) return;
  g_object_set_data (G_OBJECT (item), "gtkqt-menu-redraw", GINT_TO_POINTER (1));
  g_object_ref (item);
  QTimer::singleShot (0, [item] {
    g_object_set_data (G_OBJECT (item), "gtkqt-menu-redraw", nullptr);
    if (item->priv && !item->priv->destroyed) menu_item_sync_box (item);
    g_object_unref (item);
  });
}

static void menu_item_place (GtkContainer *c, GtkWidget *child)
{
  /* GTK lets you put any widget into a menu item; we take the text of the
   * first label inside it. */
  auto *a = gtkqt_q<QAction> (GTK_WIDGET (c));
  if (!a) return;
  std::function<GtkWidget *(GtkWidget *)> find_label = [&] (GtkWidget *w) -> GtkWidget * {
    if (GTK_IS_LABEL (w)) return w;
    for (GList *l = w->priv->children; l; l = l->next)
      if (GtkWidget *f = find_label ((GtkWidget *) l->data)) return f;
    return nullptr;
  };
  /* a check button (or check item) packed beside the label shows as the
   * item's check mark (Mousepad's "old style" menus) */
  std::function<GtkWidget *(GtkWidget *)> find_toggle = [&] (GtkWidget *w) -> GtkWidget * {
    if (GTK_IS_CHECK_BUTTON (w) || GTK_IS_CHECK_MENU_ITEM (w)) return w;
    for (GList *l = w->priv->children; l; l = l->next)
      if (GtkWidget *f = find_toggle ((GtkWidget *) l->data)) return f;
    return nullptr;
  };
  if (GtkWidget *toggle = find_toggle (child)) {
    auto show = +[] (GtkWidget *tg, GParamSpec *, GtkWidget *item) {
      gboolean on = FALSE;
      g_object_get (tg, "active", &on, nullptr);
      gtkqt_menu_item_show_state (item, GTK_IS_CHECK_MENU_ITEM (tg) && gtk_check_menu_item_get_draw_as_radio (GTK_CHECK_MENU_ITEM (tg)), on);
    };
    show (toggle, nullptr, GTK_WIDGET (c));
    g_signal_connect_object (toggle, "notify::active", G_CALLBACK (show), c, (GConnectFlags) 0);
  }
  if (!GTK_IS_LABEL (child)) {
    menu_item_watch_box (GTK_WIDGET (c), child);
    menu_item_sync_box (GTK_WIDGET (c));
    return;
  }
  GtkWidget *label = find_label (child);
  if (!label) return;
  if (const char *ks = (const char *) g_object_get_data (G_OBJECT (label), "gtkqt-accel"))
    if (a->shortcut ().isEmpty ()) a->setShortcut (QKeySequence (QString::fromUtf8 (ks)));
  auto text = +[] (GtkWidget *l) {
    QString t = gtk_label_get_use_underline (GTK_LABEL (l)) ? gtkqt_mnemonic (gtk_label_get_label (GTK_LABEL (l)))
                                                           : gtkqt_str (gtk_label_get_text (GTK_LABEL (l))).replace ('&', QStringLiteral ("&&"));
    while (t.endsWith (' ')) t.chop (1);   /* padding before an accelerator */
    return t;
  };
  a->setText (text (label));
  /* programs change the item's text through its label */
  if (!g_object_get_data (G_OBJECT (label), "gtkqt-menu-label")) {
    g_object_set_data (G_OBJECT (label), "gtkqt-menu-label", c);
    g_signal_connect_object (label, "notify::label", G_CALLBACK (+[] (GtkWidget *l, GParamSpec *, GtkWidget *item) {
      if (auto *qa = gtkqt_q<QAction> (item)) {
        QString t = gtk_label_get_use_underline (GTK_LABEL (l)) ? gtkqt_mnemonic (gtk_label_get_label (GTK_LABEL (l)))
                                                               : gtkqt_str (gtk_label_get_text (GTK_LABEL (l))).replace ('&', QStringLiteral ("&&"));
        while (t.endsWith (' ')) t.chop (1);
        qa->setText (t);
      }
    }), c, (GConnectFlags) 0);
  }
}

static void menu_item_unplace (GtkContainer *, GtkWidget *) {}

static void menu_item_dispose (GObject *o);

G_DEFINE_TYPE_WITH_CODE (GtkMenuItem, gtk_menu_item, GTK_TYPE_ITEM, G_IMPLEMENT_INTERFACE (GTK_TYPE_ACTIVATABLE, gtkqt_activatable_iface_init))
static void gtk_menu_item_init (GtkMenuItem *m) { gtk_widget_set_has_window (GTK_WIDGET (m), FALSE); }
static void gtk_menu_item_class_init (GtkMenuItemClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = menu_item_dispose;
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), menu_item_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), menu_item_place, menu_item_unplace);
  g_signal_new_class_handler ("activate", G_TYPE_FROM_CLASS (klass), (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_ACTION),
                              G_CALLBACK (menu_item_real_activate), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("activate-item", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_string ("label", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_menu_item_set_label (GTK_MENU_ITEM (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_menu_item_get_label (GTK_MENU_ITEM (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("use-underline", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_menu_item_set_use_underline (GTK_MENU_ITEM (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_object ("submenu", nullptr, nullptr, GTK_TYPE_MENU, RW),
              [] (GObject *o, const GValue *v) { gtk_menu_item_set_submenu (GTK_MENU_ITEM (o), (GtkWidget *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_menu_item_get_submenu (GTK_MENU_ITEM (o))); });
  gtkqt_prop (klass, g_param_spec_string ("action-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_actionable_set_action_name ((GtkActionable *) o, g_value_get_string (v)); }, nullptr);
  gtkqt_activatable_install_props (klass);
}
static void menu_item_dispose (GObject *o)
{
  if (GtkWidget *sub = (GtkWidget *) g_object_get_data (o, "gtkqt-submenu")) {
    g_object_set_data (o, "gtkqt-submenu", nullptr);
    gtk_widget_destroy (sub);
    g_object_unref (sub);
  }
  if (auto *wa = static_cast<QWidgetAction *> (g_object_get_data (o, "gtkqt-widget-action"))) {
    g_object_set_data (o, "gtkqt-widget-action", nullptr);
    gtkqt_defer_delete (wa);
  }
  G_OBJECT_CLASS (gtk_menu_item_parent_class)->dispose (o);
}

static QObject *check_item_create (GtkWidget *w)
{
  auto *a = static_cast<QAction *> (menu_item_create (w));
  a->setCheckable (true);
  gtkqt_connect (w, a, &QAction::toggled, [] (GtkWidget *mw, bool on) {
    GTK_CHECK_MENU_ITEM (mw)->active = on;
    g_signal_emit_by_name (mw, "toggled");
    g_object_notify (G_OBJECT (mw), "active");
  });
  return a;
}

G_DEFINE_TYPE (GtkCheckMenuItem, gtk_check_menu_item, GTK_TYPE_MENU_ITEM)
static void gtk_check_menu_item_init (GtkCheckMenuItem *) {}
static void gtk_check_menu_item_class_init (GtkCheckMenuItemClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), check_item_create);
  g_signal_new ("toggled", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_boolean ("active", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_check_menu_item_set_active (GTK_CHECK_MENU_ITEM (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_check_menu_item_get_active (GTK_CHECK_MENU_ITEM (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("draw-as-radio", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_check_menu_item_set_draw_as_radio (GTK_CHECK_MENU_ITEM (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_check_menu_item_get_draw_as_radio (GTK_CHECK_MENU_ITEM (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("inconsistent", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_check_menu_item_set_inconsistent (GTK_CHECK_MENU_ITEM (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_check_menu_item_get_inconsistent (GTK_CHECK_MENU_ITEM (o))); });
}

G_DEFINE_TYPE (GtkRadioMenuItem, gtk_radio_menu_item, GTK_TYPE_CHECK_MENU_ITEM)
static void gtk_radio_menu_item_init (GtkRadioMenuItem *) {}
static void radio_menu_set_group_prop (GObject *o, const GValue *v);
static void gtk_radio_menu_item_class_init (GtkRadioMenuItemClass *klass)
{
  /* GtkBuilder: <property name="group">first_item</property> */
  gtkqt_prop (klass, g_param_spec_object ("group", nullptr, nullptr, GTK_TYPE_RADIO_MENU_ITEM, G_PARAM_WRITABLE),
              radio_menu_set_group_prop, nullptr);
}

static QObject *separator_item_create (GtkWidget *)
{
  auto *a = new QAction (nullptr);
  a->setSeparator (true);
  return a;
}

G_DEFINE_TYPE (GtkSeparatorMenuItem, gtk_separator_menu_item, GTK_TYPE_MENU_ITEM)
static void gtk_separator_menu_item_init (GtkSeparatorMenuItem *) {}
static void gtk_separator_menu_item_class_init (GtkSeparatorMenuItemClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), separator_item_create);
}

/* the item itself is not shown: Qt draws the menu's tear-off line */
static QObject *tearoff_item_create (GtkWidget *)
{
  auto *a = new QAction (nullptr);
  a->setVisible (false);
  return a;
}
G_DEFINE_TYPE (GtkTearoffMenuItem, gtk_tearoff_menu_item, GTK_TYPE_MENU_ITEM)
static void gtk_tearoff_menu_item_init (GtkTearoffMenuItem *) {}
static void gtk_tearoff_menu_item_class_init (GtkTearoffMenuItemClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), tearoff_item_create);
}
extern "C" GtkWidget *gtk_tearoff_menu_item_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_TEAROFF_MENU_ITEM, nullptr); }

G_DEFINE_TYPE (GtkImageMenuItem, gtk_image_menu_item, GTK_TYPE_MENU_ITEM)
static void gtk_image_menu_item_init (GtkImageMenuItem *) {}
static void image_menu_item_use_stock (GtkImageMenuItem *item, gboolean use_stock);
static void gtk_image_menu_item_class_init (GtkImageMenuItemClass *klass)
{
  gtkqt_prop (klass, g_param_spec_object ("image", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) { gtk_image_menu_item_set_image (GTK_IMAGE_MENU_ITEM (o), (GtkWidget *) g_value_get_object (v)); },
              [] (GObject *o, GValue *v) { g_value_set_object (v, g_object_get_data (o, "gtkqt-image")); });
  /* the label is a stock id (Glade's stock menu items) */
  gtkqt_prop (klass, g_param_spec_boolean ("use-stock", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { image_menu_item_use_stock (GTK_IMAGE_MENU_ITEM (o), g_value_get_boolean (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("always-show-image", nullptr, nullptr, FALSE, RW),
              [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_object ("accel-group", nullptr, nullptr, GTK_TYPE_ACCEL_GROUP, G_PARAM_WRITABLE),
              [] (GObject *o, const GValue *v) {
                auto *group = (GtkAccelGroup *) g_value_get_object (v);
                g_object_set_data (o, "gtkqt-stock-accel-group", group);
                if (g_object_get_data (o, "gtkqt-use-stock")) image_menu_item_use_stock (GTK_IMAGE_MENU_ITEM (o), TRUE);
              }, nullptr);
}

/* Default accelerators of stock items, applied when an accel group is given */
static const char *stock_accel (const gchar *stock_id)
{
  static const struct { const char *id, *accel; } map[] = {
    { "gtk-new", "<Control>n" }, { "gtk-open", "<Control>o" }, { "gtk-save", "<Control>s" },
    { "gtk-save-as", "<Shift><Control>s" }, { "gtk-close", "<Control>w" }, { "gtk-quit", "<Control>q" },
    { "gtk-undo", "<Control>z" }, { "gtk-redo", "<Shift><Control>z" }, { "gtk-cut", "<Control>x" },
    { "gtk-copy", "<Control>c" }, { "gtk-paste", "<Control>v" }, { "gtk-select-all", "<Control>a" },
    { "gtk-find", "<Control>f" }, { "gtk-print", "<Control>p" }, { "gtk-help", "F1" },
  };
  if (stock_id)
    for (auto &m : map) if (!strcmp (m.id, stock_id)) return m.accel;
  return nullptr;
}

/* Radio menu groups */
struct RadioMenuGroup { QActionGroup *qgroup; GSList *members = nullptr; int refs = 0; };

static void radio_menu_leave (gpointer data, GObject *where)
{
  auto *g = static_cast<RadioMenuGroup *> (data);
  g->members = g_slist_remove (g->members, where);
  if (--g->refs == 0) { delete g->qgroup; delete g; }
}

extern "C" {

GtkWidget *gtk_menu_item_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_MENU_ITEM, nullptr); }

GtkWidget *gtk_menu_item_new_with_label (const gchar *label)
{
  GtkWidget *w = gtk_menu_item_new ();
  gtk_menu_item_set_label (GTK_MENU_ITEM (w), label);
  return w;
}

GtkWidget *gtk_menu_item_new_with_mnemonic (const gchar *label)
{
  GtkWidget *w = gtk_menu_item_new ();
  gtk_menu_item_set_use_underline (GTK_MENU_ITEM (w), TRUE);
  gtk_menu_item_set_label (GTK_MENU_ITEM (w), label);
  return w;
}

static void menu_item_update_text (GtkMenuItem *item)
{
  auto *a = gtkqt_q<QAction> (GTK_WIDGET (item));
  if (!a) return;
  const char *label = (const char *) g_object_get_data (G_OBJECT (item), "gtkqt-label");
  if (g_object_get_data (G_OBJECT (item), "gtkqt-use-underline")) a->setText (gtkqt_mnemonic (label));
  else a->setText (gtkqt_str (label).replace ('&', QStringLiteral ("&&")));
}

/* the text is a GtkLabel inside the item, as in GTK 2 (programs reach it
 * as GTK_BIN (item)->child); separators have none */
void gtk_menu_item_set_label (GtkMenuItem *item, const gchar *label)
{
  g_object_set_data_full (G_OBJECT (item), "gtkqt-label", g_strdup (label), g_free);
  GtkWidget *child = GTK_BIN (item)->child;
  bool underline = g_object_get_data (G_OBJECT (item), "gtkqt-use-underline") != nullptr;
  if (!child && !GTK_IS_SEPARATOR_MENU_ITEM (item)) {
    child = gtk_label_new (nullptr);
    gtk_misc_set_alignment (GTK_MISC (child), 0, 0.5);
    gtk_widget_show (child);
    gtk_container_add (GTK_CONTAINER (item), child);
  }
  if (child && GTK_IS_LABEL (child)) {
    if (underline) gtk_label_set_text_with_mnemonic (GTK_LABEL (child), label);
    else gtk_label_set_text (GTK_LABEL (child), label);
  }
  menu_item_update_text (item);
}

const gchar *gtk_menu_item_get_label (GtkMenuItem *item) { return (const gchar *) g_object_get_data (G_OBJECT (item), "gtkqt-label"); }

void gtk_menu_item_set_use_underline (GtkMenuItem *item, gboolean setting)
{
  g_object_set_data (G_OBJECT (item), "gtkqt-use-underline", GINT_TO_POINTER (setting));
  if (GtkWidget *child = GTK_BIN (item)->child)
    if (GTK_IS_LABEL (child)) gtk_label_set_use_underline (GTK_LABEL (child), setting);
  menu_item_update_text (item);
}

void gtk_menu_item_set_submenu (GtkMenuItem *item, GtkWidget *submenu)
{
  auto *a = gtkqt_q<QAction> (GTK_WIDGET (item));
  if (GtkWidget *old = (GtkWidget *) g_object_get_data (G_OBJECT (item), "gtkqt-submenu")) {
    if (a) a->setMenu (static_cast<QMenu *> (nullptr));
    g_object_set_data (G_OBJECT (item), "gtkqt-submenu", nullptr);
    g_object_unref (old);
  }
  if (!submenu) return;
  g_object_ref_sink (submenu);
  g_object_set_data (G_OBJECT (item), "gtkqt-submenu", submenu);
  g_object_set_data (G_OBJECT (submenu), "gtkqt-attach-widget", item);
  if (auto *m = gtkqt_q<QMenu> (submenu)) {
    m->setTitle (a ? a->text () : QString ());
    if (a) a->setMenu (m);
  }
}

GtkWidget *gtk_menu_item_get_submenu (GtkMenuItem *item) { return (GtkWidget *) g_object_get_data (G_OBJECT (item), "gtkqt-submenu"); }
void gtk_menu_item_remove_submenu (GtkMenuItem *item) { gtk_menu_item_set_submenu (item, nullptr); }
void gtk_menu_item_set_right_justified (GtkMenuItem *, gboolean) {}
void gtk_menu_item_activate (GtkMenuItem *item) { if (auto *a = gtkqt_q<QAction> (GTK_WIDGET (item))) a->trigger (); }
void gtk_menu_item_set_accel_path (GtkMenuItem *item, const gchar *path) { gtkqt_accel_path_attach (GTK_WIDGET (item), path, nullptr); }

GtkWidget *gtk_check_menu_item_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_CHECK_MENU_ITEM, nullptr); }

GtkWidget *gtk_check_menu_item_new_with_label (const gchar *label)
{
  GtkWidget *w = gtk_check_menu_item_new ();
  gtk_menu_item_set_label (GTK_MENU_ITEM (w), label);
  return w;
}

GtkWidget *gtk_check_menu_item_new_with_mnemonic (const gchar *label)
{
  GtkWidget *w = gtk_check_menu_item_new ();
  gtk_menu_item_set_use_underline (GTK_MENU_ITEM (w), TRUE);
  gtk_menu_item_set_label (GTK_MENU_ITEM (w), label);
  return w;
}

/* as GTK: a change activates the item, so "activate" handlers (item factory
   callbacks) run too, after the state has changed */
void gtk_check_menu_item_set_active (GtkCheckMenuItem *item, gboolean is_active)
{
  auto *a = gtkqt_q<QAction> (GTK_WIDGET (item));
  if (!a || a->isChecked () == !!is_active) return;
  a->setChecked (is_active);
  g_signal_emit_by_name (item, "activate");
}

/* emits "toggled" without changing the state */
void gtk_check_menu_item_toggled (GtkCheckMenuItem *item) { g_signal_emit_by_name (item, "toggled"); }

gboolean gtk_check_menu_item_get_active (GtkCheckMenuItem *item)
{
  auto *a = gtkqt_q<QAction> (GTK_WIDGET (item));
  return a && a->isChecked ();
}

void gtk_check_menu_item_set_draw_as_radio (GtkCheckMenuItem *item, gboolean draw_as_radio)
{
  g_object_set_data (G_OBJECT (item), "gtkqt-draw-as-radio", draw_as_radio ? GINT_TO_POINTER (1) : nullptr);
  auto *qa = gtkqt_q<QAction> (GTK_WIDGET (item));
  if (!qa) return;
  if (draw_as_radio && !qa->actionGroup ()) {
    auto *grp = new QActionGroup (qa);
    grp->setExclusionPolicy (QActionGroup::ExclusionPolicy::ExclusiveOptional);
    grp->addAction (qa);
  } else if (!draw_as_radio && qa->actionGroup () && qa->actionGroup ()->parent () == qa) {
    delete qa->actionGroup ();
  }
}
/* Qt menus draw no third state; the setting is kept and reported back */
void gtk_check_menu_item_set_inconsistent (GtkCheckMenuItem *item, gboolean setting)
{
  g_object_set_data (G_OBJECT (item), "gtkqt-inconsistent", GINT_TO_POINTER (setting != FALSE));
}
gboolean gtk_check_menu_item_get_inconsistent (GtkCheckMenuItem *item)
{
  return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (item), "gtkqt-inconsistent"));
}
gboolean gtk_check_menu_item_get_draw_as_radio (GtkCheckMenuItem *item) { return g_object_get_data (G_OBJECT (item), "gtkqt-draw-as-radio") != nullptr; }

static void radio_menu_join (GtkWidget *w, GSList *group)
{
  RadioMenuGroup *g = group ? static_cast<RadioMenuGroup *> (g_object_get_data (G_OBJECT (group->data), "gtkqt-radio-menu-group")) : nullptr;
  if (!g) {
    g = new RadioMenuGroup;
    g->qgroup = new QActionGroup (nullptr);
    g->qgroup->setExclusive (true);
  }
  bool first = !g->members;
  g->members = g_slist_prepend (g->members, w);
  g->refs++;
  g_object_set_data (G_OBJECT (w), "gtkqt-radio-menu-group", g);
  g_object_weak_ref (G_OBJECT (w), radio_menu_leave, g);
  if (auto *a = gtkqt_q<QAction> (w)) {
    g->qgroup->addAction (a);
    if (first) a->setChecked (true);
    else if (a->isChecked ()) a->setChecked (false);   /* the group's choice stays */
  }
}

static void radio_menu_detach (GtkWidget *w)
{
  auto *g = static_cast<RadioMenuGroup *> (g_object_get_data (G_OBJECT (w), "gtkqt-radio-menu-group"));
  if (!g) return;
  if (auto *a = gtkqt_q<QAction> (w)) g->qgroup->removeAction (a);
  g_object_weak_unref (G_OBJECT (w), radio_menu_leave, g);
  g_object_set_data (G_OBJECT (w), "gtkqt-radio-menu-group", nullptr);
  radio_menu_leave (g, G_OBJECT (w));
}

static GtkWidget *radio_menu_item_new (GSList *group)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_RADIO_MENU_ITEM, nullptr);
  radio_menu_join (w, group);
  return w;
}

void gtk_radio_menu_item_set_group (GtkRadioMenuItem *item, GSList *group)
{
  GtkWidget *w = GTK_WIDGET (item);
  if (group && g_slist_find (group, w)) return;
  radio_menu_detach (w);
  radio_menu_join (w, group);
}

void gtk_radio_menu_item_join_group (GtkRadioMenuItem *item, GtkRadioMenuItem *group_source)
{
  gtk_radio_menu_item_set_group (item, group_source ? gtk_radio_menu_item_get_group (group_source) : nullptr);
}

GtkWidget *gtk_radio_menu_item_new_with_label (GSList *group, const gchar *label)
{
  GtkWidget *w = radio_menu_item_new (group);
  gtk_menu_item_set_label (GTK_MENU_ITEM (w), label);
  return w;
}

GtkWidget *gtk_radio_menu_item_new_with_mnemonic (GSList *group, const gchar *label)
{
  GtkWidget *w = radio_menu_item_new (group);
  gtk_menu_item_set_use_underline (GTK_MENU_ITEM (w), TRUE);
  gtk_menu_item_set_label (GTK_MENU_ITEM (w), label);
  return w;
}

GSList *gtk_radio_menu_item_get_group (GtkRadioMenuItem *item)
{
  /* every radio item is in a group, at least its own (one made by
   * GtkBuilder or g_object_new gets it here) */
  if (!g_object_get_data (G_OBJECT (item), "gtkqt-radio-menu-group")) radio_menu_join (GTK_WIDGET (item), nullptr);
  auto *g = static_cast<RadioMenuGroup *> (g_object_get_data (G_OBJECT (item), "gtkqt-radio-menu-group"));
  return g ? g->members : nullptr;
}

GtkWidget *gtk_separator_menu_item_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_SEPARATOR_MENU_ITEM, nullptr); }

GtkWidget *gtk_image_menu_item_new_from_stock (const gchar *stock_id, GtkAccelGroup *accel_group)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_IMAGE_MENU_ITEM, nullptr);
  QString label = gtkqt_stock_label (stock_id);
  if (auto *a = gtkqt_q<QAction> (w)) {
    a->setText (label.isEmpty () ? gtkqt_str (stock_id) : label);
    a->setIcon (gtkqt_icon (stock_id));
    if (accel_group) {
      if (const char *accel = stock_accel (stock_id)) a->setShortcut (gtkqt_accel_to_keyseq (accel));
      gtkqt_accel_group_add_action (accel_group, a);
    }
  }
  return w;
}

GtkWidget *gtk_image_menu_item_new_with_label (const gchar *label)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_IMAGE_MENU_ITEM, nullptr);
  gtk_menu_item_set_label (GTK_MENU_ITEM (w), label);
  return w;
}

GtkWidget *gtk_image_menu_item_new_with_mnemonic (const gchar *label)
{
  GtkWidget *w = gtk_image_menu_item_new_with_label (nullptr);
  gtk_menu_item_set_use_underline (GTK_MENU_ITEM (w), TRUE);
  gtk_menu_item_set_label (GTK_MENU_ITEM (w), label);
  return w;
}

void gtk_image_menu_item_set_image (GtkImageMenuItem *item, GtkWidget *image)
{
  auto *a = gtkqt_q<QAction> (GTK_WIDGET (item));
  if (image) g_object_ref_sink (image);
  g_object_set_data_full (G_OBJECT (item), "gtkqt-image", image, image ? g_object_unref : nullptr);
  auto *l = image ? gtkqt_q<QLabel> (image) : nullptr;
  if (!a) return;
  /* any other widget (GIMP's colour areas and previews) is drawn into
   * the icon, again each time the menu opens */
  if (image && !GTK_IS_IMAGE (image)) { a->setIcon (menu_widget_icon (image)); return; }
  if (!l) { a->setIcon (QIcon ()); return; }
  QPixmap pm = l->pixmap (Qt::ReturnByValue);
  /* an image from a stock id or icon name is the icon itself, at any size */
  if (const char *name = (const char *) g_object_get_data (G_OBJECT (image), "gtkqt-icon-name")) a->setIcon (gtkqt_icon (name));
  else if (!pm.isNull ()) a->setIcon (QIcon (pm));
}

/* Qt menus show every item's icon; the setting is kept for programs that ask */
void gtk_image_menu_item_set_always_show_image (GtkImageMenuItem *item, gboolean always_show)
{
  g_object_set_data (G_OBJECT (item), "gtkqt-always-show-image", GINT_TO_POINTER (always_show != FALSE));
}
gboolean gtk_image_menu_item_get_always_show_image (GtkImageMenuItem *item)
{
  return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (item), "gtkqt-always-show-image"));
}

GtkWidget *gtk_image_menu_item_get_image (GtkImageMenuItem *item)
{
  return (GtkWidget *) g_object_get_data (G_OBJECT (item), "gtkqt-image");
}

} /* extern "C" */

/* ======================================================================
 * GtkOptionMenu (GTK 2): a button showing the chosen item of a GtkMenu
 * ====================================================================== */
static QObject *option_menu_create (GtkWidget *w)
{
  auto *b = new QPushButton;
  (void) w;
  return b;
}

G_DEFINE_TYPE (GtkOptionMenu, gtk_option_menu, GTK_TYPE_BUTTON)
static void gtk_option_menu_init (GtkOptionMenu *) {}
static void gtk_option_menu_class_init (GtkOptionMenuClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), option_menu_create);
  g_signal_new ("changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

/* GTK shows the chosen item's label inside the option menu, so programs read
 * GTK_BIN (option_menu)->child as a GtkLabel; that label is the button text */
static void option_menu_show (GtkWidget *om, const QString &action_text)
{
  QString plain = action_text;
  plain.remove (QRegularExpression (QStringLiteral ("&(?!&)"))).replace (QStringLiteral ("&&"), QStringLiteral ("&"));
  QByteArray t = plain.toUtf8 ();
  GtkWidget *child = GTK_BIN (om)->child;
  if (!child) {
    child = gtk_label_new (t.constData ());
    gtk_container_add (GTK_CONTAINER (om), child);
    gtk_widget_show (child);
  } else if (GTK_IS_LABEL (child)) {
    gtk_label_set_text (GTK_LABEL (child), t.constData ());
  } else if (auto *b = gtkqt_q<QPushButton> (om)) {
    b->setText (action_text);
  }
}

extern "C" {
GtkWidget *gtk_option_menu_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_OPTION_MENU, nullptr); }

void gtk_option_menu_set_menu (GtkOptionMenu *option_menu, GtkWidget *menu)
{
  auto *b = gtkqt_q<QPushButton> (GTK_WIDGET (option_menu));
  auto *m = gtkqt_q<QMenu> (menu);
  if (!b || !m) return;
  if (option_menu->menu == menu) return;
  if (option_menu->menu) gtk_option_menu_remove_menu (option_menu);
  g_object_ref_sink (menu);
  /* the public fields GTK 2 programs read (GTK_OPTION_MENU (w)->menu) */
  option_menu->menu = menu;
  g_object_set_data_full (G_OBJECT (option_menu), "gtkqt-menu", menu, [] (gpointer p) {
    gtk_widget_destroy ((GtkWidget *) p);
    g_object_unref (p);
  });
  g_signal_connect_object (menu, "destroy", G_CALLBACK (+[] (GtkWidget *menu, GtkOptionMenu *om) {
    if (om->menu != menu) return;
    om->menu = nullptr;
    om->menu_item = nullptr;
    if (auto *b = gtkqt_q<QPushButton> (GTK_WIDGET (om))) b->setMenu (nullptr);
    g_object_steal_data (G_OBJECT (om), "gtkqt-menu");
    g_object_unref (menu);
  }), option_menu, (GConnectFlags) 0);
  b->setMenu (m);
  GtkWidget *om = GTK_WIDGET (option_menu);
  auto update = [om, b, m] (QAction *chosen) {
    if (chosen) option_menu_show (om, chosen->text ());
    b->setProperty ("_gtkqt_history", m->actions ().indexOf (chosen));
    GTK_OPTION_MENU (om)->menu_item = chosen ? gtkqt_from_qobject (chosen) : nullptr;
  };
  QList<QAction *> acts = m->actions ();
  for (QAction *a : acts) if (a->isVisible () && !a->isSeparator ()) { update (a); break; }
  gtkqt_connect (GTK_WIDGET (option_menu), m, &QMenu::triggered, [update] (GtkWidget *om, QAction *a) {
    update (a);
    g_signal_emit_by_name (om, "changed");
  });
}

GtkWidget *gtk_option_menu_get_menu (GtkOptionMenu *option_menu) { return option_menu->menu; }

void gtk_option_menu_remove_menu (GtkOptionMenu *option_menu)
{
  GtkWidget *menu = option_menu->menu;
  if (!menu) return;
  if (auto *b = gtkqt_q<QPushButton> (GTK_WIDGET (option_menu))) {
    b->setMenu (nullptr);
    if (auto *m = gtkqt_q<QMenu> (menu)) QObject::disconnect (m, &QMenu::triggered, b, nullptr);
  }
  g_signal_handlers_disconnect_by_data (menu, option_menu);
  option_menu->menu = nullptr;
  option_menu->menu_item = nullptr;
  /* GTK unrefs (does not destroy) the menu it took */
  g_object_steal_data (G_OBJECT (option_menu), "gtkqt-menu");
  g_object_unref (menu);
}

void gtk_option_menu_set_history (GtkOptionMenu *option_menu, guint index_)
{
  auto *b = gtkqt_q<QPushButton> (GTK_WIDGET (option_menu));
  if (b && b->menu () && (int) index_ < b->menu ()->actions ().size ()) {
    option_menu_show (GTK_WIDGET (option_menu), b->menu ()->actions ().at (index_)->text ());
    b->setProperty ("_gtkqt_history", (int) index_);
  }
}

gint gtk_option_menu_get_history (GtkOptionMenu *option_menu)
{
  auto *b = gtkqt_q<QPushButton> (GTK_WIDGET (option_menu));
  return b ? b->property ("_gtkqt_history").toInt () : -1;
}
}

/* ======================================================================
 * GtkPopover / GtkPopoverMenu / GtkPopoverMenuBar / GtkMenuButton
 * ====================================================================== */
static QObject *popover_create (GtkWidget *)
{
  auto *qw = new QFrame (nullptr, Qt::Popup);
  qw->setFrameShape (QFrame::StyledPanel);
  auto *l = new QVBoxLayout (qw);
  l->setContentsMargins (6, 6, 6, 6);
  return qw;
}

static QObject *popover_menu_create (GtkWidget *) { return new QMenu; }

G_DEFINE_TYPE (GtkPopover, gtk_popover, GTK_TYPE_BIN)
G_DEFINE_TYPE (GtkPopoverMenu, gtk_popover_menu, GTK_TYPE_POPOVER)
static void gtk_popover_init (GtkPopover *p) { GTK_WIDGET (p)->priv->visible = false; gtk_widget_set_has_window (GTK_WIDGET (p), TRUE); }
static void gtk_popover_class_init (GtkPopoverClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), popover_create);
  g_signal_new ("closed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}
static void gtk_popover_menu_init (GtkPopoverMenu *) {}
static void gtk_popover_menu_class_init (GtkPopoverMenuClass *klass) { gtkqt_set_create (GTK_WIDGET_CLASS (klass), popover_menu_create); }

static QObject *popover_menubar_create (GtkWidget *) { return new QMenuBar; }
G_DEFINE_TYPE (GtkPopoverMenuBar, gtk_popover_menu_bar, GTK_TYPE_WIDGET)
static void gtk_popover_menu_bar_init (GtkPopoverMenuBar *) {}
static void gtk_popover_menu_bar_class_init (GtkPopoverMenuBarClass *klass) { gtkqt_set_create (GTK_WIDGET_CLASS (klass), popover_menubar_create); }

static QObject *menu_button_create (GtkWidget *w)
{
  auto *b = new QToolButton;
  b->setPopupMode (QToolButton::InstantPopup);
  b->setToolButtonStyle (Qt::ToolButtonTextBesideIcon);
  b->setText (QStringLiteral ("▾"));
  gtkqt_connect (w, b, &QToolButton::clicked, [] (GtkWidget *mb, bool) {
    if (auto *pop = (GtkWidget *) g_object_get_data (G_OBJECT (mb), "gtkqt-popover")) gtk_popover_popup (GTK_POPOVER (pop));
  });
  return b;
}

G_DEFINE_TYPE (GtkMenuButton, gtk_menu_button, GTK_TYPE_WIDGET)
static void gtk_menu_button_init (GtkMenuButton *) {}
static void gtk_menu_button_class_init (GtkMenuButtonClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), menu_button_create);
  gtkqt_prop (klass, g_param_spec_object ("menu-model", nullptr, nullptr, G_TYPE_MENU_MODEL, RW),
              [] (GObject *o, const GValue *v) { gtk_menu_button_set_menu_model (GTK_MENU_BUTTON (o), (GMenuModel *) g_value_get_object (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("icon-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_menu_button_set_icon_name (GTK_MENU_BUTTON (o), g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("label", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_menu_button_set_label (GTK_MENU_BUTTON (o), g_value_get_string (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_object ("popover", nullptr, nullptr, GTK_TYPE_POPOVER, RW),
              [] (GObject *o, const GValue *v) { gtk_menu_button_set_popover (GTK_MENU_BUTTON (o), (GtkWidget *) g_value_get_object (v)); }, nullptr);
}

extern "C" {

GtkWidget *gtk_popover_new (GtkWidget *relative_to)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_POPOVER, nullptr);
  gtk_popover_set_relative_to (GTK_POPOVER (w), relative_to);
  return w;
}

void gtk_popover_set_relative_to (GtkPopover *popover, GtkWidget *relative_to)
{
  g_object_set_data (G_OBJECT (popover), "gtkqt-relative-to", relative_to);
}

void gtk_popover_set_child (GtkPopover *popover, GtkWidget *child)
{
  if (GtkWidget *old = GTK_BIN (popover)->child) gtk_container_remove (GTK_CONTAINER (popover), old);
  if (child) gtk_container_add (GTK_CONTAINER (popover), child);
}

void gtk_popover_popup (GtkPopover *popover)
{
  GtkWidget *w = GTK_WIDGET (popover);
  auto *rel = (GtkWidget *) g_object_get_data (G_OBJECT (popover), "gtkqt-relative-to");
  if (!rel) rel = w->parent;
  QWidget *anchor = rel ? gtkqt_qw (rel) : nullptr;
  QPoint pos = anchor ? anchor->mapToGlobal (QPoint (0, anchor->height ())) : QCursor::pos ();
  if (auto *r = (GdkRectangle *) g_object_get_data (G_OBJECT (popover), "gtkqt-pointing-to"); r && anchor)
    pos = anchor->mapToGlobal (QPoint (r->x, r->y + r->height));
  QObject *o = gtkqt_obj (w);
  if (auto *m = qobject_cast<QMenu *> (o)) {
    m->popup (pos);
  } else if (QWidget *qw = qobject_cast<QWidget *> (o)) {
    w->priv->visible = true;
    qw->adjustSize ();
    qw->move (pos);
    qw->show ();
  }
}

/* modal popovers close on a click outside (a Qt popup); others stay */
void gtk_popover_set_modal (GtkPopover *popover, gboolean modal)
{
  g_object_set_data (G_OBJECT (popover), "gtkqt-not-modal", GINT_TO_POINTER (!modal));
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (popover)); qw && !qobject_cast<QMenu *> (qw)) {
    bool vis = qw->isVisible ();
    qw->setWindowFlags (modal ? Qt::Popup : (Qt::Tool | Qt::FramelessWindowHint));
    if (vis) qw->show ();
  }
}
gboolean gtk_popover_get_modal (GtkPopover *popover) { return !g_object_get_data (G_OBJECT (popover), "gtkqt-not-modal"); }

/* the rectangle (in the relative-to widget) the popover points at */
void gtk_popover_set_pointing_to (GtkPopover *popover, const GdkRectangle *rect)
{
  GdkRectangle *r = rect ? (GdkRectangle *) g_memdup2 (rect, sizeof *rect) : nullptr;
  g_object_set_data_full (G_OBJECT (popover), "gtkqt-pointing-to", r, g_free);
}
gboolean gtk_popover_get_pointing_to (GtkPopover *popover, GdkRectangle *rect)
{
  auto *r = (GdkRectangle *) g_object_get_data (G_OBJECT (popover), "gtkqt-pointing-to");
  if (rect && r) *rect = *r;
  return r != nullptr;
}

void gtk_popover_popdown (GtkPopover *popover)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (popover))) qw->hide ();
  GTK_WIDGET (popover)->priv->visible = false;
  g_signal_emit_by_name (popover, "closed");
}

GtkWidget *gtk_popover_menu_new_from_model (GMenuModel *model)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_POPOVER_MENU, nullptr);
  if (auto *m = gtkqt_q<QMenu> (w)) {
    m->setProperty ("_gtkqt_context", QVariant::fromValue ((void *) w));
    bool sep = false;
    if (model) fill_from_model (m, model, w, &sep);
    QObject::connect (m, &QMenu::aboutToShow, m, [m] { refresh_model_actions (m); });
  }
  return w;
}

GtkWidget *gtk_popover_menu_bar_new_from_model (GMenuModel *model)
{
  GtkWidget *w = (GtkWidget *) g_object_new (GTK_TYPE_POPOVER_MENU_BAR, nullptr);
  if (QWidget *mb = gtkqt_qw (w)) gtkqt_menubar_fill_from_model (mb, model, w);
  return w;
}

GtkWidget *gtk_menu_button_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_MENU_BUTTON, nullptr); }

void gtk_menu_button_set_menu_model (GtkMenuButton *menu_button, GMenuModel *menu_model)
{
  auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (menu_button));
  if (!b) return;
  if (QMenu *old = b->menu ()) { b->setMenu (nullptr); old->deleteLater (); }
  if (menu_model) b->setMenu (gtkqt_menu_from_model (menu_model, GTK_WIDGET (menu_button), b));
}

void gtk_menu_button_set_popup (GtkMenuButton *menu_button, GtkWidget *menu)
{
  auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (menu_button));
  if (!b || !menu) return;
  g_object_ref_sink (menu);
  g_object_set_data_full (G_OBJECT (menu_button), "gtkqt-popup-menu", menu, g_object_unref);
  b->setMenu (gtkqt_q<QMenu> (menu));
}

void gtk_menu_button_set_popover (GtkMenuButton *menu_button, GtkWidget *popover)
{
  auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (menu_button));
  if (!b || !popover) return;
  g_object_ref_sink (popover);
  g_object_set_data_full (G_OBJECT (menu_button), "gtkqt-popover", popover, g_object_unref);
  gtk_popover_set_relative_to (GTK_POPOVER (popover), GTK_WIDGET (menu_button));
  if (auto *m = gtkqt_q<QMenu> (popover)) b->setMenu (m);
  else b->setPopupMode (QToolButton::DelayedPopup);
}

void gtk_menu_button_set_icon_name (GtkMenuButton *menu_button, const char *icon_name)
{
  if (auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (menu_button))) {
    QIcon icon = gtkqt_icon (icon_name);
    if (!icon.isNull ()) { b->setIcon (icon); b->setToolButtonStyle (Qt::ToolButtonIconOnly); }
    else b->setText (QStringLiteral ("☰"));
  }
}

void gtk_menu_button_set_label (GtkMenuButton *menu_button, const char *label)
{
  if (auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (menu_button))) b->setText (gtkqt_mnemonic (label) + QStringLiteral (" ▾"));
}

} /* extern "C" */

/* ======================================================================
 * GtkToolbar and tool items (GTK 2/3)
 * ====================================================================== */
static QObject *toolbar_create (GtkWidget *)
{
  auto *t = new QToolBar;
  /* GTK 2's toolbars label every item below its icon; GTK 3's (both-horiz)
   * only the important ones, beside it; icons are LARGE_TOOLBAR */
  t->setToolButtonStyle (gtkqt_api >= 3 ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonTextUnderIcon);
  int px = gtkqt_icon_size_px (GTK_ICON_SIZE_LARGE_TOOLBAR);
  t->setIconSize (QSize (px, px));
  t->setMovable (false);
  return t;
}

/* GTK_TOOLBAR_BOTH_HORIZ labels only the items marked important */
static Qt::ToolButtonStyle tool_button_style (GtkWidget *item, Qt::ToolButtonStyle style)
{
  if (style != Qt::ToolButtonTextBesideIcon || !item || g_object_get_data (G_OBJECT (item), "gtkqt-important")) return style;
  auto *b = qobject_cast<QToolButton *> (gtkqt_obj (item));
  return b && !b->icon ().isNull () ? Qt::ToolButtonIconOnly : style;   /* without an icon the label stays */
}

static void toolbar_place (GtkContainer *c, GtkWidget *child)
{
  auto *t = gtkqt_q<QToolBar> (GTK_WIDGET (c));
  QWidget *cw = gtkqt_qw (child);
  if (!t || !cw) return;
  if (auto *tb = qobject_cast<QToolButton *> (cw)) tb->setToolButtonStyle (tool_button_style (child, t->toolButtonStyle ()));
  QList<QAction *> acts = t->actions ();
  int pos = child->priv->grid_left;
  QAction *a = pos >= 0 && pos < acts.size () ? t->insertWidget (acts.at (pos), cw) : t->addWidget (cw);
  cw->setProperty ("_gtkqt_vis_action", QVariant::fromValue ((QObject *) a));
  cw->show ();
  gtkqt_sync_visible (child);   /* through the action, honouring visible-horizontal/vertical */
}

static void toolbar_unplace (GtkContainer *c, GtkWidget *child)
{
  auto *t = gtkqt_q<QToolBar> (GTK_WIDGET (c));
  QWidget *cw = gtkqt_qw (child);
  if (!t || !cw) return;
  if (auto *a = qobject_cast<QAction *> (cw->property ("_gtkqt_vis_action").value<QObject *> ())) t->removeAction (a);
  cw->setProperty ("_gtkqt_vis_action", QVariant ());
  cw->hide ();
  cw->setParent (nullptr);
}

static QObject *tool_item_create (GtkWidget *)
{
  auto *qw = new QWidget;
  auto *l = new QHBoxLayout (qw);
  l->setContentsMargins (0, 0, 0, 0);
  /* only an item set to expand takes a toolbar's spare room, whatever
   * its child would like */
  qw->setSizePolicy (QSizePolicy::Maximum, QSizePolicy::Preferred);
  return qw;
}

/* a tool button sized by the theme's "toolbutton button { padding ... }"
 * (GIMP's toolbox) when it shows only its icon */
class GtkQtToolButtonQ : public QToolButton {
public:
  explicit GtkQtToolButtonQ (GtkWidget *w) : widget (w) {}
  QSize sizeHint () const override { QSize h = QToolButton::sizeHint (); return css_size (h); }
  QSize minimumSizeHint () const override { QSize h = QToolButton::minimumSizeHint (); return css_size (h); }
private:
  QSize css_size (const QSize &qt) const
  {
    if (toolButtonStyle () != Qt::ToolButtonIconOnly || icon ().isNull ()) return qt;
    const GtkQtCssBox &box = box_cache.get (widget, { "button" });
    if (!box.set) return qt;
    QSize c = iconSize ();
    int w = qMax (box.min_width, c.width ()) + box.padding[1] + box.padding[3] + box.border[1] + box.border[3] + box.margin[1] + box.margin[3];
    int h = qMax (box.min_height, c.height ()) + box.padding[0] + box.padding[2] + box.border[0] + box.border[2] + box.margin[0] + box.margin[2];
    return QSize (w, h);
  }
  GtkWidget *widget;
  mutable GtkQtCssBoxCache box_cache;
};

static QObject *tool_button_create (GtkWidget *w)
{
  auto *b = new GtkQtToolButtonQ (w);
  b->setAutoRaise (true);
  gtkqt_connect (w, b, &QToolButton::clicked, [] (GtkWidget *tw, bool) {
    g_signal_emit_by_name (tw, "clicked");
    if (const char *action = (const char *) g_object_get_data (G_OBJECT (tw), "gtkqt-action-name"))
      gtkqt_activate_action (tw, action, (GVariant *) g_object_get_data (G_OBJECT (tw), "gtkqt-action-target"));
  });
  return b;
}

static QObject *toggle_tool_button_create (GtkWidget *w)
{
  auto *b = static_cast<QToolButton *> (tool_button_create (w));
  b->setCheckable (true);
  gtkqt_connect (w, b, &QToolButton::toggled, [] (GtkWidget *tw, bool) { g_signal_emit_by_name (tw, "toggled"); });
  return b;
}

static QObject *separator_tool_create (GtkWidget *)
{
  auto *f = new QFrame;
  f->setFrameShape (QFrame::VLine);
  f->setFrameShadow (QFrame::Sunken);
  return f;
}

G_DEFINE_TYPE (GtkToolbar, gtk_toolbar, GTK_TYPE_CONTAINER)
G_DEFINE_TYPE_WITH_CODE (GtkToolItem, gtk_tool_item, GTK_TYPE_BIN, G_IMPLEMENT_INTERFACE (GTK_TYPE_ACTIVATABLE, gtkqt_activatable_iface_init))
G_DEFINE_TYPE (GtkToolButton, gtk_tool_button, GTK_TYPE_TOOL_ITEM)
G_DEFINE_TYPE (GtkToggleToolButton, gtk_toggle_tool_button, GTK_TYPE_TOOL_BUTTON)
G_DEFINE_TYPE (GtkSeparatorToolItem, gtk_separator_tool_item, GTK_TYPE_TOOL_ITEM)
G_DEFINE_TYPE (GtkRadioToolButton, gtk_radio_tool_button, GTK_TYPE_TOGGLE_TOOL_BUTTON)

static void gtk_toolbar_init (GtkToolbar *t) { gtk_widget_set_has_window (GTK_WIDGET (t), FALSE); }
static void gtk_toolbar_class_init (GtkToolbarClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), toolbar_create);
  gtkqt_set_place (GTK_CONTAINER_CLASS (klass), toolbar_place, toolbar_unplace);
  GTK_CONTAINER_CLASS (klass)->add = [] (GtkContainer *c, GtkWidget *child) { child->priv->grid_left = -1; gtkqt_container_adopt (c, child); };
  gtkqt_prop (klass, g_param_spec_enum ("toolbar-style", nullptr, nullptr, gtk_toolbar_style_get_type (), GTK_TOOLBAR_BOTH, RW),
              [] (GObject *o, const GValue *v) { gtk_toolbar_set_style (GTK_TOOLBAR (o), (GtkToolbarStyle) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_toolbar_get_style (GTK_TOOLBAR (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("icon-size", nullptr, nullptr, gtk_icon_size_get_type (), GTK_ICON_SIZE_LARGE_TOOLBAR, RW),
              [] (GObject *o, const GValue *v) { gtk_toolbar_set_icon_size (GTK_TOOLBAR (o), (GtkIconSize) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_toolbar_get_icon_size (GTK_TOOLBAR (o))); });
}
static void gtk_tool_item_init (GtkToolItem *t) { gtk_widget_set_has_window (GTK_WIDGET (t), FALSE); }
static void gtk_tool_item_class_init (GtkToolItemClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), tool_item_create);
  gtkqt_activatable_install_props (klass);
  gtkqt_prop (klass, g_param_spec_boolean ("visible-horizontal", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_tool_item_set_visible_horizontal (GTK_TOOL_ITEM (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_tool_item_get_visible_horizontal (GTK_TOOL_ITEM (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("visible-vertical", nullptr, nullptr, TRUE, RW),
              [] (GObject *o, const GValue *v) { gtk_tool_item_set_visible_vertical (GTK_TOOL_ITEM (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_tool_item_get_visible_vertical (GTK_TOOL_ITEM (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("is-important", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { gtk_tool_item_set_is_important (GTK_TOOL_ITEM (o), g_value_get_boolean (v)); },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_tool_item_get_is_important (GTK_TOOL_ITEM (o))); });
}
/* GTK 2's tool button holds a GtkButton (its bin child) that programs
 * connect to; the QToolButton's mouse events reach it first */
static gboolean tool_button_forward (GtkWidget *item, GdkEvent *event)
{
  GtkWidget *child = GTK_BIN (item)->child;
  gboolean handled = FALSE;
  if (child && !child->priv->destroyed)
    g_signal_emit_by_name (child, event->type == GDK_BUTTON_RELEASE ? "button-release-event" : "button-press-event", event, &handled);
  return handled;
}
static void gtk_tool_button_init (GtkToolButton *t)
{
  GtkWidget *b = gtk_button_new ();
  g_object_ref_sink (b);
  b->parent = GTK_WIDGET (t);
  GTK_BIN (t)->child = b;
  g_signal_connect (t, "button-press-event", G_CALLBACK (tool_button_forward), nullptr);
  g_signal_connect (t, "button-release-event", G_CALLBACK (tool_button_forward), nullptr);
}
static void tool_button_dispose (GObject *o)
{
  if (GtkWidget *b = GTK_BIN (o)->child) {
    GTK_BIN (o)->child = nullptr;
    b->parent = nullptr;
    gtk_widget_destroy (b);
    g_object_unref (b);
  }
  G_OBJECT_CLASS (gtk_tool_button_parent_class)->dispose (o);
}
static void gtk_tool_button_class_init (GtkToolButtonClass *klass)
{
  G_OBJECT_CLASS (klass)->dispose = tool_button_dispose;
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), tool_button_create);
  g_signal_new ("clicked", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_string ("label", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_tool_button_set_label (GTK_TOOL_BUTTON (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_tool_button_get_label (GTK_TOOL_BUTTON (o))); });
  gtkqt_prop (klass, g_param_spec_string ("icon-name", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_tool_button_set_icon_name (GTK_TOOL_BUTTON (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_tool_button_get_icon_name (GTK_TOOL_BUTTON (o))); });
  gtkqt_prop (klass, g_param_spec_string ("stock-id", nullptr, nullptr, nullptr, RW),
              [] (GObject *o, const GValue *v) { gtk_tool_button_set_stock_id (GTK_TOOL_BUTTON (o), g_value_get_string (v)); },
              [] (GObject *o, GValue *v) { g_value_set_string (v, gtk_tool_button_get_stock_id (GTK_TOOL_BUTTON (o))); });
}
static void gtk_toggle_tool_button_init (GtkToggleToolButton *) {}
static void gtk_toggle_tool_button_class_init (GtkToggleToolButtonClass *klass)
{
  gtkqt_set_create (GTK_WIDGET_CLASS (klass), toggle_tool_button_create);
  g_signal_new ("toggled", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkToggleToolButtonClass, toggled),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}
/* a radio tool button joins a group of its own until set_group; the
   first of a group starts active, as GtkRadioButton does */
static void gtk_radio_tool_button_init (GtkRadioToolButton *) {}
static void gtk_radio_tool_button_class_init (GtkRadioToolButtonClass *) {}
static void gtk_separator_tool_item_init (GtkSeparatorToolItem *) {}
static void gtk_separator_tool_item_class_init (GtkSeparatorToolItemClass *klass) { gtkqt_set_create (GTK_WIDGET_CLASS (klass), separator_tool_create); }

extern "C" {

GtkWidget *gtk_toolbar_new (void) { return (GtkWidget *) g_object_new (GTK_TYPE_TOOLBAR, nullptr); }

void gtk_toolbar_insert (GtkToolbar *toolbar, GtkToolItem *item, gint pos)
{
  GtkWidget *w = GTK_WIDGET (item);
  if (w->parent) return;
  w->priv->grid_left = pos;
  gtkqt_container_adopt (GTK_CONTAINER (toolbar), w);
}

void gtk_toolbar_set_style (GtkToolbar *toolbar, GtkToolbarStyle style)
{
  auto *t = gtkqt_q<QToolBar> (GTK_WIDGET (toolbar));
  if (!t) return;
  static const Qt::ToolButtonStyle map[] = { Qt::ToolButtonIconOnly, Qt::ToolButtonTextOnly, Qt::ToolButtonTextUnderIcon, Qt::ToolButtonTextBesideIcon };
  t->setToolButtonStyle (map[style & 3]);
  for (QToolButton *b : t->findChildren<QToolButton *> ())
    b->setToolButtonStyle (tool_button_style (gtkqt_from_qobject (b), map[style & 3]));
}
GtkToolbarStyle gtk_toolbar_get_style (GtkToolbar *toolbar)
{
  auto *t = gtkqt_q<QToolBar> (GTK_WIDGET (toolbar));
  if (!t) return GTK_TOOLBAR_BOTH;
  switch (t->toolButtonStyle ()) {
  case Qt::ToolButtonIconOnly: return GTK_TOOLBAR_ICONS;
  case Qt::ToolButtonTextOnly: return GTK_TOOLBAR_TEXT;
  case Qt::ToolButtonTextBesideIcon: return GTK_TOOLBAR_BOTH_HORIZ;
  default: return GTK_TOOLBAR_BOTH;
  }
}

void gtk_toolbar_set_icon_size (GtkToolbar *toolbar, GtkIconSize icon_size)
{
  int px = gtkqt_icon_size_px (icon_size);
  g_object_set_data (G_OBJECT (toolbar), "gtkqt-icon-size", GINT_TO_POINTER (icon_size));
  if (auto *t = gtkqt_q<QToolBar> (GTK_WIDGET (toolbar))) t->setIconSize (QSize (px, px));
}
GtkIconSize gtk_toolbar_get_icon_size (GtkToolbar *toolbar)
{
  gpointer s = g_object_get_data (G_OBJECT (toolbar), "gtkqt-icon-size");
  return s ? (GtkIconSize) GPOINTER_TO_INT (s) : GTK_ICON_SIZE_LARGE_TOOLBAR;
}

/* QToolBar puts what does not fit behind its extension button always */
void gtk_toolbar_set_show_arrow (GtkToolbar *toolbar, gboolean show_arrow)
{
  g_object_set_data (G_OBJECT (toolbar), "gtkqt-no-arrow", GINT_TO_POINTER (show_arrow ? 0 : 1));
}
gboolean gtk_toolbar_get_show_arrow (GtkToolbar *toolbar) { return !g_object_get_data (G_OBJECT (toolbar), "gtkqt-no-arrow"); }

/* GtkToolShell: the toolbar a tool item is on */
GtkIconSize gtk_tool_shell_get_icon_size (GtkToolShell *shell)
{
  return GTK_IS_TOOLBAR (shell) ? gtk_toolbar_get_icon_size (GTK_TOOLBAR (shell)) : GTK_ICON_SIZE_LARGE_TOOLBAR;
}
GtkOrientation gtk_tool_shell_get_orientation (GtkToolShell *shell)
{
  auto *t = GTK_IS_TOOLBAR (shell) ? gtkqt_q<QToolBar> (GTK_WIDGET (shell)) : nullptr;
  return t && t->orientation () == Qt::Vertical ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL;
}
GtkToolbarStyle gtk_tool_shell_get_style (GtkToolShell *shell)
{
  return GTK_IS_TOOLBAR (shell) ? gtk_toolbar_get_style (GTK_TOOLBAR (shell)) : GTK_TOOLBAR_ICONS;
}
void gtk_tool_shell_rebuild_menu (GtkToolShell *) {}

gint gtk_toolbar_get_n_items (GtkToolbar *toolbar) { return g_list_length (GTK_WIDGET (toolbar)->priv->children); }

GtkToolItem *gtk_tool_item_new (void) { return (GtkToolItem *) g_object_new (GTK_TYPE_TOOL_ITEM, nullptr); }

GtkToolItem *gtk_tool_button_new (GtkWidget *icon_widget, const gchar *label)
{
  auto *item = (GtkToolItem *) g_object_new (GTK_TYPE_TOOL_BUTTON, nullptr);
  gtk_tool_button_set_label (GTK_TOOL_BUTTON (item), label);
  if (icon_widget) gtk_tool_button_set_icon_widget (GTK_TOOL_BUTTON (item), icon_widget);
  return item;
}

GtkToolItem *gtk_tool_button_new_from_stock (const gchar *stock_id)
{
  auto *item = (GtkToolItem *) g_object_new (GTK_TYPE_TOOL_BUTTON, "stock-id", stock_id, nullptr);
  return item;
}

/* the name is kept: the icon is looked up again when the theme changes */
void gtk_tool_button_set_icon_name (GtkToolButton *button, const gchar *icon_name)
{
  g_object_set_data_full (G_OBJECT (button), "gtkqt-tool-icon-name", g_strdup (icon_name), g_free);
  if (auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (button))) b->setIcon (gtkqt_icon (icon_name));
}
const gchar *gtk_tool_button_get_icon_name (GtkToolButton *button)
{
  return g_object_get_data (G_OBJECT (button), "gtkqt-tool-stock") ? nullptr
         : (const gchar *) g_object_get_data (G_OBJECT (button), "gtkqt-tool-icon-name");
}
void gtk_tool_button_set_stock_id (GtkToolButton *button, const gchar *stock_id)
{
  gtk_tool_button_set_icon_name (button, stock_id);
  g_object_set_data (G_OBJECT (button), "gtkqt-tool-stock", GINT_TO_POINTER (stock_id != nullptr));
  if (stock_id && !g_object_get_data (G_OBJECT (button), "gtkqt-label"))
    gtk_tool_button_set_label (button, gtkqt_stock_label (stock_id).remove ('&').toUtf8 ().constData ());
}
const gchar *gtk_tool_button_get_stock_id (GtkToolButton *button)
{
  return g_object_get_data (G_OBJECT (button), "gtkqt-tool-stock")
         ? (const gchar *) g_object_get_data (G_OBJECT (button), "gtkqt-tool-icon-name") : nullptr;
}

} /* extern "C" */

/* the icon theme changed: look the named icon up again */
void gtkqt_tool_button_reload_icon (GtkWidget *w)
{
  const char *name = (const char *) g_object_get_data (G_OBJECT (w), "gtkqt-tool-icon-name");
  if (auto *b = gtkqt_q<QToolButton> (w); b && name) b->setIcon (gtkqt_icon (name));
}

extern "C" {

/* a toolbar button's label never has a mnemonic in GTK: with
 * use-underline the underscores are just dropped ("__" stays "_"); the
 * mnemonic only works in the overflow menu */
static void tool_button_sync_text (GtkToolButton *button)
{
  auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (button));
  if (!b) return;
  QString label = gtkqt_str ((const char *) g_object_get_data (G_OBJECT (button), "gtkqt-label"));
  if (g_object_get_data (G_OBJECT (button), "gtkqt-use-underline")) {
    QString out;
    for (int i = 0; i < label.size (); i++) {
      if (label[i] == '_' && i + 1 < label.size ()) { if (label[i + 1] == '_') { out += '_'; i++; } continue; }
      out += label[i];
    }
    label = out;
  }
  b->setText (label.replace ('&', QStringLiteral ("&&")));
}

void gtk_tool_button_set_label (GtkToolButton *button, const gchar *label)
{
  g_object_set_data_full (G_OBJECT (button), "gtkqt-label", g_strdup (label), g_free);
  tool_button_sync_text (button);
}

const gchar *gtk_tool_button_get_label (GtkToolButton *button)
{
  return (const gchar *) g_object_get_data (G_OBJECT (button), "gtkqt-label");
}

GtkToolItem *gtk_toggle_tool_button_new (void) { return (GtkToolItem *) g_object_new (GTK_TYPE_TOGGLE_TOOL_BUTTON, nullptr); }

GtkToolItem *gtk_toggle_tool_button_new_from_stock (const gchar *stock_id)
{
  return (GtkToolItem *) g_object_new (GTK_TYPE_TOGGLE_TOOL_BUTTON, "stock-id", stock_id, nullptr);
}

void gtk_toggle_tool_button_set_active (GtkToggleToolButton *button, gboolean is_active)
{
  if (auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (button))) b->setChecked (is_active);
}

gboolean gtk_toggle_tool_button_get_active (GtkToggleToolButton *button)
{
  auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (button));
  return b && b->isChecked ();
}

GtkToolItem *gtk_radio_tool_button_new (GSList *group)
{
  auto *item = (GtkToolItem *) g_object_new (GTK_TYPE_RADIO_TOOL_BUTTON, nullptr);
  gtkqt_radio_join (GTK_WIDGET (item), group ? (GtkWidget *) group->data : nullptr);
  return item;
}
GtkToolItem *gtk_radio_tool_button_new_from_stock (GSList *group, const gchar *stock_id)
{
  GtkToolItem *item = gtk_radio_tool_button_new (group);
  g_object_set (item, "stock-id", stock_id, nullptr);
  return item;
}
GtkToolItem *gtk_radio_tool_button_new_from_widget (GtkRadioToolButton *group)
{
  return gtk_radio_tool_button_new (group ? gtk_radio_tool_button_get_group (group) : nullptr);
}
GtkToolItem *gtk_radio_tool_button_new_with_stock_from_widget (GtkRadioToolButton *group, const gchar *stock_id)
{
  return gtk_radio_tool_button_new_from_stock (group ? gtk_radio_tool_button_get_group (group) : nullptr, stock_id);
}
GSList *gtk_radio_tool_button_get_group (GtkRadioToolButton *button) { return gtkqt_radio_members (GTK_WIDGET (button)); }
void gtk_radio_tool_button_set_group (GtkRadioToolButton *button, GSList *group)
{
  gtkqt_radio_join (GTK_WIDGET (button), group ? (GtkWidget *) group->data : nullptr);
}

/* the icon is the image widget's picture (any other widget is grabbed) */
static void tool_button_take_icon (GtkToolButton *button)
{
  auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (button));
  auto *icon_widget = (GtkWidget *) g_object_get_data (G_OBJECT (button), "gtkqt-icon-widget");
  if (!b) return;
  if (!icon_widget) { b->setIcon (QIcon ()); return; }
  QWidget *qw = gtkqt_qw (icon_widget);
  if (auto *l = qobject_cast<QLabel *> (qw)) {
    QPixmap pm = l->pixmap (Qt::ReturnByValue);
    b->setIcon (QIcon (pm));
    if (!pm.isNull ()) b->setIconSize (pm.deviceIndependentSize ().toSize ());   /* GTK shows the image at its size */
  } else if (qw) {
    qw->resize (qw->sizeHint ());
    QPixmap pm = qw->grab ();
    b->setIcon (QIcon (pm));
    b->setIconSize (qw->size ());
  }
}
void gtk_tool_button_set_icon_widget (GtkToolButton *button, GtkWidget *icon_widget)
{
  if (icon_widget) g_object_ref_sink (icon_widget);
  g_object_set_data_full (G_OBJECT (button), "gtkqt-icon-widget", icon_widget, icon_widget ? g_object_unref : nullptr);
  if (icon_widget && GTK_IS_IMAGE (icon_widget))   /* later changes of the image follow */
    g_signal_connect_object (icon_widget, "notify", G_CALLBACK (+[] (GObject *, GParamSpec *, gpointer b) {
      tool_button_take_icon (GTK_TOOL_BUTTON (b));
    }), button, (GConnectFlags) 0);
  tool_button_take_icon (button);
}
GtkWidget *gtk_tool_button_get_icon_widget (GtkToolButton *button)
{
  return (GtkWidget *) g_object_get_data (G_OBJECT (button), "gtkqt-icon-widget");
}
/* a label widget: the button shows its text (Qt's tool button draws its
 * own label), following changes */
static void tool_button_take_label (GtkToolButton *button)
{
  auto *lw = (GtkWidget *) g_object_get_data (G_OBJECT (button), "gtkqt-label-widget");
  auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (button));
  if (!b) return;
  if (lw && GTK_IS_LABEL (lw)) b->setText (gtkqt_str (gtk_label_get_text (GTK_LABEL (lw))).replace ('&', QStringLiteral ("&&")));
  else tool_button_sync_text (button);
}
void gtk_tool_button_set_label_widget (GtkToolButton *button, GtkWidget *label_widget)
{
  if (label_widget) g_object_ref_sink (label_widget);
  g_object_set_data_full (G_OBJECT (button), "gtkqt-label-widget", label_widget, label_widget ? g_object_unref : nullptr);
  if (label_widget && GTK_IS_LABEL (label_widget))
    g_signal_connect_object (label_widget, "notify::label", G_CALLBACK (+[] (GObject *, GParamSpec *, gpointer b) {
      tool_button_take_label (GTK_TOOL_BUTTON (b));
    }), button, (GConnectFlags) 0);
  tool_button_take_label (button);
}
GtkWidget *gtk_tool_button_get_label_widget (GtkToolButton *button)
{
  return (GtkWidget *) g_object_get_data (G_OBJECT (button), "gtkqt-label-widget");
}

GtkToolItem *gtk_toolbar_get_nth_item (GtkToolbar *toolbar, gint n)
{
  return n < 0 ? nullptr : (GtkToolItem *) g_list_nth_data (GTK_WIDGET (toolbar)->priv->children, n);
}

/* the item the menu shows as selected (its QAction is the active one) */
GtkWidget *gtk_menu_shell_get_selected_item (GtkMenuShell *shell)
{
  QAction *active = nullptr;
  if (auto *m = gtkqt_q<QMenu> (GTK_WIDGET (shell))) active = m->activeAction ();
  else if (auto *mb = gtkqt_q<QMenuBar> (GTK_WIDGET (shell))) active = mb->activeAction ();
  if (!active) return nullptr;
  for (GList *l = GTK_WIDGET (shell)->priv->children; l; l = l->next)
    if (gtkqt_obj ((GtkWidget *) l->data) == active) return (GtkWidget *) l->data;
  return nullptr;
}

void gtk_menu_shell_select_item (GtkMenuShell *shell, GtkWidget *menu_item)
{
  auto *a = qobject_cast<QAction *> (gtkqt_obj (menu_item));
  if (!a) return;
  if (auto *m = gtkqt_q<QMenu> (GTK_WIDGET (shell))) m->setActiveAction (a);
  else if (auto *mb = gtkqt_q<QMenuBar> (GTK_WIDGET (shell))) mb->setActiveAction (a);
  g_signal_emit_by_name (menu_item, "select");
}

void gtk_tool_item_set_visible_horizontal (GtkToolItem *item, gboolean visible)
{
  if (gtk_tool_item_get_visible_horizontal (item) == !!visible) return;
  g_object_set_data (G_OBJECT (item), "gtkqt-hide-horizontal", GINT_TO_POINTER (!visible));
  gtkqt_sync_visible (GTK_WIDGET (item));
  g_object_notify (G_OBJECT (item), "visible-horizontal");
}
void gtk_tool_item_set_visible_vertical (GtkToolItem *item, gboolean visible)
{
  if (gtk_tool_item_get_visible_vertical (item) == !!visible) return;
  g_object_set_data (G_OBJECT (item), "gtkqt-hide-vertical", GINT_TO_POINTER (!visible));
  gtkqt_sync_visible (GTK_WIDGET (item));
  g_object_notify (G_OBJECT (item), "visible-vertical");
}
gboolean gtk_tool_item_get_visible_horizontal (GtkToolItem *item) { return !g_object_get_data (G_OBJECT (item), "gtkqt-hide-horizontal"); }
gboolean gtk_tool_item_get_visible_vertical (GtkToolItem *item) { return !g_object_get_data (G_OBJECT (item), "gtkqt-hide-vertical"); }

GtkToolItem *gtk_separator_tool_item_new (void) { return (GtkToolItem *) g_object_new (GTK_TYPE_SEPARATOR_TOOL_ITEM, nullptr); }
/* GTK puts it on the item's child (the button), where programs read it */
void gtk_tool_item_set_tooltip_text (GtkToolItem *tool_item, const gchar *text)
{
  gtk_widget_set_tooltip_text (GTK_WIDGET (tool_item), text);
  if (GtkWidget *child = GTK_BIN (tool_item)->child) gtk_widget_set_tooltip_text (child, text);
}

void gtk_tool_item_set_expand (GtkToolItem *tool_item, gboolean expand)
{
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (tool_item)))
    qw->setSizePolicy (expand ? QSizePolicy::Expanding : QSizePolicy::Maximum, qw->sizePolicy ().verticalPolicy ());
}

void gtk_tool_item_set_is_important (GtkToolItem *item, gboolean important)
{
  g_object_set_data (G_OBJECT (item), "gtkqt-important", GINT_TO_POINTER (important));
  auto *b = gtkqt_q<QToolButton> (GTK_WIDGET (item));
  auto *t = b ? qobject_cast<QToolBar *> (b->parentWidget ()) : nullptr;
  if (t) b->setToolButtonStyle (tool_button_style (GTK_WIDGET (item), t->toolButtonStyle ()));
}
gboolean gtk_tool_item_get_is_important (GtkToolItem *item) { return g_object_get_data (G_OBJECT (item), "gtkqt-important") != nullptr; }

} /* extern "C" */

static void radio_menu_set_group_prop (GObject *o, const GValue *v)
{
  auto *src = (GtkRadioMenuItem *) g_value_get_object (v);
  gtk_radio_menu_item_join_group (GTK_RADIO_MENU_ITEM (o), src);
}

/* use-stock: the label names a stock item, which gives text, icon and
 * (with an accel group) its standard accelerator */
static void image_menu_item_use_stock (GtkImageMenuItem *item, gboolean use_stock)
{
  g_object_set_data (G_OBJECT (item), "gtkqt-use-stock", GINT_TO_POINTER (use_stock ? 1 : 0));
  auto *a = gtkqt_q<QAction> (GTK_WIDGET (item));
  if (!use_stock || !a) return;
  const gchar *id = (const gchar *) g_object_get_data (G_OBJECT (item), "gtkqt-stock-id");
  QByteArray label = gtk_menu_item_get_label (GTK_MENU_ITEM (item)) ? QByteArray (gtk_menu_item_get_label (GTK_MENU_ITEM (item))) : QByteArray ();
  if (!id) {
    if (gtkqt_stock_label (label.constData ()).isEmpty ()) return;
    g_object_set_data_full (G_OBJECT (item), "gtkqt-stock-id", g_strdup (label.constData ()), g_free);
    id = (const gchar *) g_object_get_data (G_OBJECT (item), "gtkqt-stock-id");
  }
  QString text = gtkqt_stock_label (id);
  a->setText (gtkqt_mnemonic (text.toUtf8 ().constData ()));
  if (a->icon ().isNull ()) a->setIcon (gtkqt_icon (id));
  if (auto *group = (GtkAccelGroup *) g_object_get_data (G_OBJECT (item), "gtkqt-stock-accel-group")) {
    if (const char *accel = stock_accel (id)) a->setShortcut (gtkqt_accel_to_keyseq (accel));
    gtkqt_accel_group_add_action (group, a);
  }
}

/* ---------- GTK 3 menu odds ---------- */
static void menu_select_first_now (QMenu *m)
{
  for (QAction *a : m->actions ())
    if (!a->isSeparator () && a->isVisible () && a->isEnabled ()) { m->setActiveAction (a); return; }
}
extern "C" {
/* GDK gravities: where on the rectangle, and which corner of the menu */
void gtk_menu_popup_at_rect (GtkMenu *menu, GdkWindow *rect_window, const GdkRectangle *rect, GdkGravity rect_anchor,
                             GdkGravity menu_anchor, const GdkEvent *)
{
  auto *m = gtkqt_q<QMenu> (GTK_WIDGET (menu));
  if (!m) return;
  GtkWidget *w = nullptr;
  gdk_window_get_user_data (rect_window, (gpointer *) &w);
  QWidget *qw = w ? gtkqt_qw (w) : nullptr;
  QRect r = rect ? QRect (rect->x, rect->y, rect->width, rect->height) : QRect ();
  auto point = [] (const QRect &rc, GdkGravity g) -> QPoint {
    int x = rc.left (), y = rc.top ();
    switch (g) {
    case GDK_GRAVITY_NORTH: case GDK_GRAVITY_CENTER: case GDK_GRAVITY_SOUTH: x = rc.left () + rc.width () / 2; break;
    case GDK_GRAVITY_NORTH_EAST: case GDK_GRAVITY_EAST: case GDK_GRAVITY_SOUTH_EAST: x = rc.left () + rc.width (); break;
    default: break;
    }
    switch (g) {
    case GDK_GRAVITY_WEST: case GDK_GRAVITY_CENTER: case GDK_GRAVITY_EAST: y = rc.top () + rc.height () / 2; break;
    case GDK_GRAVITY_SOUTH_WEST: case GDK_GRAVITY_SOUTH: case GDK_GRAVITY_SOUTH_EAST: y = rc.top () + rc.height (); break;
    default: break;
    }
    return QPoint (x, y);
  };
  QPoint at = qw ? qw->mapToGlobal (point (r, rect_anchor)) : QCursor::pos ();
  QSize sz = m->sizeHint ();
  at -= point (QRect (QPoint (0, 0), sz), menu_anchor);
  m->popup (at);
  if (g_object_get_data (G_OBJECT (menu), "gtkqt-select-first")) {
    g_object_set_data (G_OBJECT (menu), "gtkqt-select-first", nullptr);
    menu_select_first_now (m);
  }
}
void gtk_menu_set_reserve_toggle_size (GtkMenu *menu, gboolean reserve)
{
  g_object_set_data (G_OBJECT (menu), "gtkqt-no-toggle-size", GINT_TO_POINTER (!reserve));
}
gboolean gtk_menu_get_reserve_toggle_size (GtkMenu *menu) { return !g_object_get_data (G_OBJECT (menu), "gtkqt-no-toggle-size"); }
void gtk_menu_set_screen (GtkMenu *, GdkScreen *) {}
/* a shown menu selects now; one about to pop up, when it does */
void gtk_menu_shell_select_first (GtkMenuShell *shell, gboolean)
{
  auto *m = gtkqt_q<QMenu> (GTK_WIDGET (shell));
  if (m && m->isVisible ()) menu_select_first_now (m);
  else g_object_set_data (G_OBJECT (shell), "gtkqt-select-first", GINT_TO_POINTER (1));
}
void gtk_menu_shell_deselect (GtkMenuShell *shell)
{
  if (auto *m = gtkqt_q<QMenu> (GTK_WIDGET (shell))) m->setActiveAction (nullptr);
}

void gtk_tool_button_set_use_underline (GtkToolButton *button, gboolean use_underline)
{
  g_object_set_data (G_OBJECT (button), "gtkqt-use-underline", use_underline ? GINT_TO_POINTER (1) : nullptr);
  tool_button_sync_text (button);
}
gboolean gtk_tool_button_get_use_underline (GtkToolButton *button)
{
  return GPOINTER_TO_INT (g_object_get_data (G_OBJECT (button), "gtkqt-use-underline")) != 0;
}
/* the menu item standing for the tool item in the toolbar's overflow menu */
void gtk_tool_item_set_proxy_menu_item (GtkToolItem *item, const gchar *id, GtkWidget *menu_item)
{
  if (menu_item) g_object_ref_sink (menu_item);
  g_object_set_data_full (G_OBJECT (item), "gtkqt-proxy-menu-item", menu_item, menu_item ? g_object_unref : nullptr);
  g_object_set_data_full (G_OBJECT (item), "gtkqt-proxy-menu-id", g_strdup (id), g_free);
}
GtkWidget *gtk_tool_item_get_proxy_menu_item (GtkToolItem *item, const gchar *id)
{
  if (g_strcmp0 ((const char *) g_object_get_data (G_OBJECT (item), "gtkqt-proxy-menu-id"), id)) return nullptr;
  return (GtkWidget *) g_object_get_data (G_OBJECT (item), "gtkqt-proxy-menu-item");
}
GtkWidget *gtk_tool_item_retrieve_proxy_menu_item (GtkToolItem *item)
{
  return (GtkWidget *) g_object_get_data (G_OBJECT (item), "gtkqt-proxy-menu-item");
}
/* without a line it takes no room, unless expanded: a spacer */
void gtk_separator_tool_item_set_draw (GtkSeparatorToolItem *item, gboolean draw)
{
  g_object_set_data (G_OBJECT (item), "gtkqt-no-draw", GINT_TO_POINTER (!draw));
  if (auto *f = gtkqt_q<QFrame> (GTK_WIDGET (item))) f->setFrameShape (draw ? QFrame::VLine : QFrame::NoFrame);
}
gboolean gtk_separator_tool_item_get_draw (GtkSeparatorToolItem *item) { return !g_object_get_data (G_OBJECT (item), "gtkqt-no-draw"); }
}

