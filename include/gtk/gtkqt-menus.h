/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * Menus, toolbars, GtkAction/GtkUIManager (GTK 2/3) and GMenuModel menus (GTK 3/4).
 */
#ifndef GTKQT_MENUS_H
#define GTKQT_MENUS_H

#include <gtk/gtkqt-controls.h>

G_BEGIN_DECLS

/* GTK 2's public fields: children (the items, in order) is kept current */
typedef struct _GtkMenuShell {
  GtkContainer parent_instance;
  GList *children;
  GtkWidget *active_menu_item;
  GtkWidget *parent_menu_shell;
  guint button;
  guint32 activate_time;
  guint active : 1;
  guint have_grab : 1;
  guint have_xgrab : 1;
  guint ignore_leave : 1;
  guint menu_flag : 1;
  guint ignore_enter : 1;
  guint keyboard_mode : 1;
} GtkMenuShell;
typedef struct _GtkMenuShellClass { GtkContainerClass parent_class; guint submenu_placement : 1; } GtkMenuShellClass;
GTKQT_SIMPLE_TYPE (GtkMenuBar, GtkMenuShell)
GTKQT_SIMPLE_TYPE (GtkMenu, GtkMenuShell)
#define GTK_TYPE_MENU_SHELL  (gtk_menu_shell_get_type ())
#define GTK_MENU_SHELL(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_MENU_SHELL, GtkMenuShell))
#define GTK_IS_MENU_SHELL(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_MENU_SHELL))
#define GTK_TYPE_MENU_BAR    (gtk_menu_bar_get_type ())
#define GTK_MENU_BAR(o)      (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_MENU_BAR, GtkMenuBar))
#define GTK_IS_MENU_BAR(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_MENU_BAR))
#define GTK_TYPE_MENU        (gtk_menu_get_type ())
#define GTK_MENU(o)          (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_MENU, GtkMenu))
#define GTK_IS_MENU(o)       (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_MENU))
#if GTKQT_API_VERSION == 1
typedef void (*GtkMenuPositionFunc) (GtkMenu *menu, gint *x, gint *y, gpointer user_data);   /* GTK 1.2: no push_in */
#else
typedef void (*GtkMenuPositionFunc) (GtkMenu *menu, gint *x, gint *y, gboolean *push_in, gpointer user_data);
#endif
GType      gtk_menu_shell_get_type (void) G_GNUC_CONST;
GType      gtk_menu_bar_get_type (void) G_GNUC_CONST;
GType      gtk_menu_get_type (void) G_GNUC_CONST;
void       gtk_menu_shell_append (GtkMenuShell *menu_shell, GtkWidget *child);
void       gtk_menu_shell_prepend (GtkMenuShell *menu_shell, GtkWidget *child);
void       gtk_menu_shell_insert (GtkMenuShell *menu_shell, GtkWidget *child, gint position);
GtkWidget *gtk_menu_bar_new (void);
GtkWidget *gtk_menu_bar_new_from_model (GMenuModel *model);
GtkWidget *gtk_menu_new (void);
GtkWidget *gtk_menu_new_from_model (GMenuModel *model);
void       gtk_menu_shell_bind_model (GtkMenuShell *menu_shell, GMenuModel *model, const gchar *action_namespace, gboolean with_separators);
void       gtk_menu_popup (GtkMenu *menu, GtkWidget *parent_menu_shell, GtkWidget *parent_menu_item,
                           GtkMenuPositionFunc func, gpointer data, guint button, guint32 activate_time);
void       gtk_menu_popup_at_pointer (GtkMenu *menu, const GdkEvent *trigger_event);
void       gtk_menu_popup_at_widget (GtkMenu *menu, GtkWidget *widget, int widget_anchor, int menu_anchor, const GdkEvent *trigger_event);
void       gtk_menu_popup_at_rect (GtkMenu *menu, GdkWindow *rect_window, const GdkRectangle *rect, GdkGravity rect_anchor,
                                   GdkGravity menu_anchor, const GdkEvent *trigger_event);
void       gtk_menu_set_reserve_toggle_size (GtkMenu *menu, gboolean reserve_toggle_size);
gboolean   gtk_menu_get_reserve_toggle_size (GtkMenu *menu);
void       gtk_menu_set_screen (GtkMenu *menu, GdkScreen *screen);
void       gtk_menu_shell_select_first (GtkMenuShell *menu_shell, gboolean search_sensitive);
void       gtk_menu_shell_deselect (GtkMenuShell *menu_shell);
GtkWidget *gtk_menu_shell_get_selected_item (GtkMenuShell *menu_shell);
void       gtk_menu_shell_select_item (GtkMenuShell *menu_shell, GtkWidget *menu_item);
void       gtk_menu_popdown (GtkMenu *menu);
typedef void (*GtkMenuDetachFunc) (GtkWidget *attach_widget, GtkMenu *menu);
void       gtk_menu_attach_to_widget (GtkMenu *menu, GtkWidget *attach_widget, GtkMenuDetachFunc detacher);
void       gtk_menu_detach (GtkMenu *menu);
GtkWidget *gtk_menu_get_attach_widget (GtkMenu *menu);
void       gtk_menu_set_accel_group (GtkMenu *menu, GtkAccelGroup *accel_group);
void       gtk_menu_set_title (GtkMenu *menu, const gchar *title);
/* GTK 1/2 spellings */
void       gtk_menu_append (GtkMenu *menu, GtkWidget *child);
void       gtk_menu_prepend (GtkMenu *menu, GtkWidget *child);
void       gtk_menu_bar_append (GtkMenuBar *menu, GtkWidget *child);

GTKQT_SIMPLE_TYPE (GtkMenuItem, GtkItem)
#define GTK_TYPE_MENU_ITEM  (gtk_menu_item_get_type ())
#define GTK_MENU_ITEM(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_MENU_ITEM, GtkMenuItem))
#define GTK_IS_MENU_ITEM(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_MENU_ITEM))
GType      gtk_menu_item_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_menu_item_new (void);
GtkWidget *gtk_menu_item_new_with_label (const gchar *label);
GtkWidget *gtk_menu_item_new_with_mnemonic (const gchar *label);
void       gtk_menu_item_set_submenu (GtkMenuItem *menu_item, GtkWidget *submenu);
GtkWidget *gtk_menu_item_get_submenu (GtkMenuItem *menu_item);
void       gtk_menu_item_remove_submenu (GtkMenuItem *menu_item);
void       gtk_menu_item_set_label (GtkMenuItem *menu_item, const gchar *label);
const gchar *gtk_menu_item_get_label (GtkMenuItem *menu_item);
void       gtk_menu_item_set_use_underline (GtkMenuItem *menu_item, gboolean setting);
void       gtk_menu_item_set_right_justified (GtkMenuItem *menu_item, gboolean right_justified);
void       gtk_menu_item_activate (GtkMenuItem *menu_item);
void       gtk_menu_item_set_accel_path (GtkMenuItem *menu_item, const gchar *accel_path);

typedef struct _GtkCheckMenuItem { GtkMenuItem menu_item; gboolean active; } GtkCheckMenuItem;
typedef struct _GtkCheckMenuItemClass { GtkMenuItemClass parent_class; } GtkCheckMenuItemClass;
#define GTK_TYPE_CHECK_MENU_ITEM (gtk_check_menu_item_get_type ())
#define GTK_CHECK_MENU_ITEM(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_CHECK_MENU_ITEM, GtkCheckMenuItem))
#define GTK_IS_CHECK_MENU_ITEM(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_CHECK_MENU_ITEM))
GType      gtk_check_menu_item_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_check_menu_item_new (void);
GtkWidget *gtk_check_menu_item_new_with_label (const gchar *label);
GtkWidget *gtk_check_menu_item_new_with_mnemonic (const gchar *label);
void       gtk_check_menu_item_set_active (GtkCheckMenuItem *check_menu_item, gboolean is_active);
gboolean   gtk_check_menu_item_get_active (GtkCheckMenuItem *check_menu_item);
void       gtk_check_menu_item_set_draw_as_radio (GtkCheckMenuItem *check_menu_item, gboolean draw_as_radio);
gboolean   gtk_check_menu_item_get_draw_as_radio (GtkCheckMenuItem *check_menu_item);
void       gtk_check_menu_item_set_inconsistent (GtkCheckMenuItem *check_menu_item, gboolean setting);
gboolean   gtk_check_menu_item_get_inconsistent (GtkCheckMenuItem *check_menu_item);

GTKQT_SIMPLE_TYPE (GtkRadioMenuItem, GtkCheckMenuItem)
#define GTK_TYPE_RADIO_MENU_ITEM (gtk_radio_menu_item_get_type ())
#define GTK_RADIO_MENU_ITEM(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_RADIO_MENU_ITEM, GtkRadioMenuItem))
#define GTK_IS_RADIO_MENU_ITEM(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_RADIO_MENU_ITEM))
GType      gtk_radio_menu_item_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_radio_menu_item_new_with_label (GSList *group, const gchar *label);
GtkWidget *gtk_radio_menu_item_new_with_mnemonic (GSList *group, const gchar *label);
GSList    *gtk_radio_menu_item_get_group (GtkRadioMenuItem *radio_menu_item);
void       gtk_radio_menu_item_set_group (GtkRadioMenuItem *radio_menu_item, GSList *group);
void       gtk_radio_menu_item_join_group (GtkRadioMenuItem *radio_menu_item, GtkRadioMenuItem *group_source);

GTKQT_SIMPLE_TYPE (GtkSeparatorMenuItem, GtkMenuItem)
#define GTK_TYPE_SEPARATOR_MENU_ITEM (gtk_separator_menu_item_get_type ())
GType      gtk_separator_menu_item_get_type (void) G_GNUC_CONST;
#define GTK_IS_SEPARATOR_MENU_ITEM(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SEPARATOR_MENU_ITEM))
GtkWidget *gtk_separator_menu_item_new (void);

/* GtkTearoffMenuItem (GTK 2/3): turns on the tear-off of the menu it is
 * put into (Qt's dashed line at the top of the menu) */
typedef struct _GtkTearoffMenuItem { GtkMenuItem menu_item; guint torn_off : 1; } GtkTearoffMenuItem;
typedef struct _GtkTearoffMenuItemClass { GtkMenuItemClass parent_class; } GtkTearoffMenuItemClass;
#define GTK_TYPE_TEAROFF_MENU_ITEM (gtk_tearoff_menu_item_get_type ())
#define GTK_TEAROFF_MENU_ITEM(o) (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TEAROFF_MENU_ITEM, GtkTearoffMenuItem))
#define GTK_IS_TEAROFF_MENU_ITEM(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TEAROFF_MENU_ITEM))
GType      gtk_tearoff_menu_item_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_tearoff_menu_item_new (void);

GTKQT_SIMPLE_TYPE (GtkImageMenuItem, GtkMenuItem)
#define GTK_TYPE_IMAGE_MENU_ITEM (gtk_image_menu_item_get_type ())
#define GTK_IMAGE_MENU_ITEM(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_IMAGE_MENU_ITEM, GtkImageMenuItem))
#define GTK_IS_IMAGE_MENU_ITEM(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_IMAGE_MENU_ITEM))
GType      gtk_image_menu_item_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_image_menu_item_new_from_stock (const gchar *stock_id, GtkAccelGroup *accel_group);
GtkWidget *gtk_image_menu_item_new_with_label (const gchar *label);
GtkWidget *gtk_image_menu_item_new_with_mnemonic (const gchar *label);
void       gtk_image_menu_item_set_image (GtkImageMenuItem *image_menu_item, GtkWidget *image);
GtkWidget *gtk_image_menu_item_get_image (GtkImageMenuItem *image_menu_item);
void       gtk_image_menu_item_set_always_show_image (GtkImageMenuItem *image_menu_item, gboolean always_show);
gboolean   gtk_image_menu_item_get_always_show_image (GtkImageMenuItem *image_menu_item);

/* GtkOptionMenu (GTK 1/2): a button that pops up a GtkMenu */
typedef struct _GtkOptionMenu { GtkButton button; GtkWidget *menu; GtkWidget *menu_item; guint16 width; guint16 height; } GtkOptionMenu;
typedef struct _GtkOptionMenuClass { GtkButtonClass parent_class; void (*changed) (GtkOptionMenu *option_menu); } GtkOptionMenuClass;
#define GTK_TYPE_OPTION_MENU (gtk_option_menu_get_type ())
#define GTK_OPTION_MENU(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_OPTION_MENU, GtkOptionMenu))
#define GTK_IS_OPTION_MENU(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_OPTION_MENU))
GType      gtk_option_menu_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_option_menu_new (void);
void       gtk_option_menu_set_menu (GtkOptionMenu *option_menu, GtkWidget *menu);
GtkWidget *gtk_option_menu_get_menu (GtkOptionMenu *option_menu);
void       gtk_option_menu_set_history (GtkOptionMenu *option_menu, guint index_);
gint       gtk_option_menu_get_history (GtkOptionMenu *option_menu);

/* GtkMenuButton / GtkPopoverMenuBar / GtkPopoverMenu (GMenuModel based) */
GTKQT_SIMPLE_TYPE (GtkMenuButton, GtkWidget)
GTKQT_SIMPLE_TYPE (GtkPopoverMenuBar, GtkWidget)
GTKQT_SIMPLE_TYPE (GtkPopover, GtkBin)
GTKQT_SIMPLE_TYPE (GtkPopoverMenu, GtkPopover)
#define GTK_TYPE_MENU_BUTTON      (gtk_menu_button_get_type ())
#define GTK_MENU_BUTTON(o)        (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_MENU_BUTTON, GtkMenuButton))
#define GTK_IS_MENU_BUTTON(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_MENU_BUTTON))
#define GTK_TYPE_POPOVER_MENU_BAR (gtk_popover_menu_bar_get_type ())
#define GTK_POPOVER_MENU_BAR(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_POPOVER_MENU_BAR, GtkPopoverMenuBar))
#define GTK_IS_POPOVER_MENU_BAR(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_POPOVER_MENU_BAR))
#define GTK_TYPE_POPOVER          (gtk_popover_get_type ())
#define GTK_POPOVER(o)            (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_POPOVER, GtkPopover))
#define GTK_IS_POPOVER(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_POPOVER))
#define GTK_TYPE_POPOVER_MENU     (gtk_popover_menu_get_type ())
#define GTK_POPOVER_MENU(o)       (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_POPOVER_MENU, GtkPopoverMenu))
#define GTK_IS_POPOVER_MENU(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_POPOVER_MENU))
GType      gtk_menu_button_get_type (void) G_GNUC_CONST;
GType      gtk_popover_menu_bar_get_type (void) G_GNUC_CONST;
GType      gtk_popover_get_type (void) G_GNUC_CONST;
GType      gtk_popover_menu_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_menu_button_new (void);
void       gtk_menu_button_set_menu_model (GtkMenuButton *menu_button, GMenuModel *menu_model);
void       gtk_menu_button_set_popup (GtkMenuButton *menu_button, GtkWidget *menu);
void       gtk_menu_button_set_popover (GtkMenuButton *menu_button, GtkWidget *popover);
void       gtk_menu_button_set_icon_name (GtkMenuButton *menu_button, const char *icon_name);
void       gtk_menu_button_set_label (GtkMenuButton *menu_button, const char *label);
GtkWidget *gtk_popover_menu_bar_new_from_model (GMenuModel *model);
GtkWidget *gtk_popover_menu_new_from_model (GMenuModel *model);
GtkWidget *gtk_popover_new (GtkWidget *relative_to);   /* GTK 4: no args, pass NULL */
void       gtk_popover_set_child (GtkPopover *popover, GtkWidget *child);
void       gtk_popover_popup (GtkPopover *popover);
void       gtk_popover_popdown (GtkPopover *popover);
void       gtk_popover_set_modal (GtkPopover *popover, gboolean modal);
gboolean   gtk_popover_get_modal (GtkPopover *popover);
void       gtk_popover_set_pointing_to (GtkPopover *popover, const GdkRectangle *rect);
gboolean   gtk_popover_get_pointing_to (GtkPopover *popover, GdkRectangle *rect);
void       gtk_popover_set_relative_to (GtkPopover *popover, GtkWidget *relative_to);

/* GtkToolbar (GTK 2/3) */
GTKQT_SIMPLE_TYPE (GtkToolbar, GtkContainer)
GTKQT_SIMPLE_TYPE (GtkToolItem, GtkBin)
GTKQT_SIMPLE_TYPE (GtkToolButton, GtkToolItem)
typedef struct _GtkToggleToolButton { GtkToolButton parent_instance; } GtkToggleToolButton;
typedef struct _GtkToggleToolButtonClass {
  GtkToolButtonClass parent_class;
  void (*toggled) (GtkToggleToolButton *button);
  gpointer reserved[4];
} GtkToggleToolButtonClass;
#define GTK_TOGGLE_TOOL_BUTTON_CLASS(k)     (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_TOGGLE_TOOL_BUTTON, GtkToggleToolButtonClass))
#define GTK_TOGGLE_TOOL_BUTTON_GET_CLASS(o) (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_TOGGLE_TOOL_BUTTON, GtkToggleToolButtonClass))
GTKQT_SIMPLE_TYPE (GtkSeparatorToolItem, GtkToolItem)
GTKQT_SIMPLE_TYPE (GtkRadioToolButton, GtkToggleToolButton)
#define GTK_TYPE_RADIO_TOOL_BUTTON (gtk_radio_tool_button_get_type ())
#define GTK_RADIO_TOOL_BUTTON(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_RADIO_TOOL_BUTTON, GtkRadioToolButton))
#define GTK_IS_RADIO_TOOL_BUTTON(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_RADIO_TOOL_BUTTON))
#define GTK_TYPE_TOOLBAR      (gtk_toolbar_get_type ())
#define GTK_TOOLBAR(o)        (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TOOLBAR, GtkToolbar))
#define GTK_IS_TOOLBAR(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TOOLBAR))
#define GTK_TYPE_TOOL_ITEM    (gtk_tool_item_get_type ())
#define GTK_TOOL_ITEM(o)      (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TOOL_ITEM, GtkToolItem))
#define GTK_IS_TOOL_ITEM(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TOOL_ITEM))
#define GTK_TYPE_TOOL_BUTTON  (gtk_tool_button_get_type ())
#define GTK_TOOL_BUTTON(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TOOL_BUTTON, GtkToolButton))
#define GTK_IS_TOOL_BUTTON(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TOOL_BUTTON))
#define GTK_TYPE_TOGGLE_TOOL_BUTTON (gtk_toggle_tool_button_get_type ())
#define GTK_TOGGLE_TOOL_BUTTON(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TOGGLE_TOOL_BUTTON, GtkToggleToolButton))
#define GTK_IS_TOGGLE_TOOL_BUTTON(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TOGGLE_TOOL_BUTTON))
#define GTK_TYPE_SEPARATOR_TOOL_ITEM (gtk_separator_tool_item_get_type ())
#define GTK_SEPARATOR_TOOL_ITEM(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SEPARATOR_TOOL_ITEM, GtkSeparatorToolItem))
#define GTK_IS_SEPARATOR_TOOL_ITEM(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SEPARATOR_TOOL_ITEM))
void     gtk_separator_tool_item_set_draw (GtkSeparatorToolItem *item, gboolean draw);
gboolean gtk_separator_tool_item_get_draw (GtkSeparatorToolItem *item);
GType        gtk_toolbar_get_type (void) G_GNUC_CONST;
GType        gtk_tool_item_get_type (void) G_GNUC_CONST;
GType        gtk_tool_button_get_type (void) G_GNUC_CONST;
GType        gtk_toggle_tool_button_get_type (void) G_GNUC_CONST;
GType        gtk_separator_tool_item_get_type (void) G_GNUC_CONST;
GType        gtk_radio_tool_button_get_type (void) G_GNUC_CONST;
GtkToolItem *gtk_radio_tool_button_new (GSList *group);
GtkToolItem *gtk_radio_tool_button_new_from_stock (GSList *group, const gchar *stock_id);
GtkToolItem *gtk_radio_tool_button_new_from_widget (GtkRadioToolButton *group);
GtkToolItem *gtk_radio_tool_button_new_with_stock_from_widget (GtkRadioToolButton *group, const gchar *stock_id);
GSList      *gtk_radio_tool_button_get_group (GtkRadioToolButton *button);
void         gtk_radio_tool_button_set_group (GtkRadioToolButton *button, GSList *group);
void         gtk_tool_button_set_icon_widget (GtkToolButton *button, GtkWidget *icon_widget);
GtkWidget   *gtk_tool_button_get_icon_widget (GtkToolButton *button);
void         gtk_tool_item_set_visible_horizontal (GtkToolItem *tool_item, gboolean visible_horizontal);
void         gtk_tool_item_set_visible_vertical (GtkToolItem *tool_item, gboolean visible_vertical);
gboolean     gtk_tool_item_get_visible_horizontal (GtkToolItem *tool_item);
gboolean     gtk_tool_item_get_visible_vertical (GtkToolItem *tool_item);
GtkWidget   *gtk_toolbar_new (void);
void         gtk_toolbar_insert (GtkToolbar *toolbar, GtkToolItem *item, gint pos);
void         gtk_toolbar_set_style (GtkToolbar *toolbar, GtkToolbarStyle style);
void         gtk_toolbar_set_icon_size (GtkToolbar *toolbar, GtkIconSize icon_size);
GtkIconSize  gtk_toolbar_get_icon_size (GtkToolbar *toolbar);
GtkToolbarStyle gtk_toolbar_get_style (GtkToolbar *toolbar);
void         gtk_toolbar_set_show_arrow (GtkToolbar *toolbar, gboolean show_arrow);
gboolean     gtk_toolbar_get_show_arrow (GtkToolbar *toolbar);
/* GtkToolShell: implemented by GtkToolbar */
typedef struct _GtkToolShell GtkToolShell;
#define GTK_TOOL_SHELL(o) ((GtkToolShell *) (o))
#define GTK_IS_TOOL_SHELL(o) GTK_IS_TOOLBAR (o)
GtkIconSize  gtk_tool_shell_get_icon_size (GtkToolShell *shell);
GtkOrientation gtk_tool_shell_get_orientation (GtkToolShell *shell);
GtkToolbarStyle gtk_tool_shell_get_style (GtkToolShell *shell);
void         gtk_tool_shell_rebuild_menu (GtkToolShell *shell);
gint         gtk_toolbar_get_n_items (GtkToolbar *toolbar);
GtkToolItem *gtk_toolbar_get_nth_item (GtkToolbar *toolbar, gint n);
GtkToolItem *gtk_tool_item_new (void);
GtkToolItem *gtk_tool_button_new (GtkWidget *icon_widget, const gchar *label);
GtkToolItem *gtk_tool_button_new_from_stock (const gchar *stock_id);
void         gtk_tool_button_set_icon_name (GtkToolButton *button, const gchar *icon_name);
const gchar *gtk_tool_button_get_icon_name (GtkToolButton *button);
void         gtk_tool_button_set_stock_id (GtkToolButton *button, const gchar *stock_id);
const gchar *gtk_tool_button_get_stock_id (GtkToolButton *button);
void         gtk_tool_button_set_label (GtkToolButton *button, const gchar *label);
const gchar *gtk_tool_button_get_label (GtkToolButton *button);
void         gtk_tool_button_set_label_widget (GtkToolButton *button, GtkWidget *label_widget);
GtkWidget   *gtk_tool_button_get_label_widget (GtkToolButton *button);
void         gtk_tool_button_set_use_underline (GtkToolButton *button, gboolean use_underline);
gboolean     gtk_tool_button_get_use_underline (GtkToolButton *button);
void         gtk_tool_item_set_proxy_menu_item (GtkToolItem *tool_item, const gchar *menu_item_id, GtkWidget *menu_item);
GtkWidget   *gtk_tool_item_get_proxy_menu_item (GtkToolItem *tool_item, const gchar *menu_item_id);
GtkWidget   *gtk_tool_item_retrieve_proxy_menu_item (GtkToolItem *tool_item);
GtkToolItem *gtk_toggle_tool_button_new (void);
GtkToolItem *gtk_toggle_tool_button_new_from_stock (const gchar *stock_id);
void         gtk_toggle_tool_button_set_active (GtkToggleToolButton *button, gboolean is_active);
gboolean     gtk_toggle_tool_button_get_active (GtkToggleToolButton *button);
GtkToolItem *gtk_separator_tool_item_new (void);
void         gtk_tool_item_set_tooltip_text (GtkToolItem *tool_item, const gchar *text);
void         gtk_tool_item_set_expand (GtkToolItem *tool_item, gboolean expand);
void         gtk_tool_item_set_is_important (GtkToolItem *tool_item, gboolean is_important);
gboolean     gtk_tool_item_get_is_important (GtkToolItem *tool_item);

/* GtkAction / GtkActionGroup / GtkUIManager / GtkActivatable (GTK 2.4 - 3.x),
 * with GTK's public instance and class structures: programs subclass them
 * (GIMP 2.10's whole menu system) */
typedef gchar *(*GtkTranslateFunc) (const gchar *path, gpointer func_data);
typedef struct _GtkAction              GtkAction;
typedef struct _GtkActionClass         GtkActionClass;
typedef struct _GtkActionPrivate       GtkActionPrivate;
typedef struct _GtkToggleAction        GtkToggleAction;
typedef struct _GtkToggleActionClass   GtkToggleActionClass;
typedef struct _GtkToggleActionPrivate GtkToggleActionPrivate;
typedef struct _GtkRadioAction         GtkRadioAction;
typedef struct _GtkRadioActionClass    GtkRadioActionClass;
typedef struct _GtkRadioActionPrivate  GtkRadioActionPrivate;
typedef struct _GtkActionGroup         GtkActionGroup;
typedef struct _GtkActionGroupClass    GtkActionGroupClass;
typedef struct _GtkActionGroupPrivate  GtkActionGroupPrivate;
typedef struct _GtkUIManager           GtkUIManager;
typedef struct _GtkUIManagerClass      GtkUIManagerClass;
typedef struct _GtkUIManagerPrivate    GtkUIManagerPrivate;
typedef struct _GtkActivatable         GtkActivatable;   /* dummy */
typedef struct _GtkActivatableIface    GtkActivatableIface;

struct _GtkAction { GObject object; GtkActionPrivate *private_data; };
struct _GtkActionClass {
  GObjectClass parent_class;
  void       (* activate)         (GtkAction *action);
  GType      menu_item_type;
  GType      toolbar_item_type;
  GtkWidget *(* create_menu_item) (GtkAction *action);
  GtkWidget *(* create_tool_item) (GtkAction *action);
  void       (* connect_proxy)    (GtkAction *action, GtkWidget *proxy);
  void       (* disconnect_proxy) (GtkAction *action, GtkWidget *proxy);
  GtkWidget *(* create_menu)      (GtkAction *action);
  void (*_gtk_reserved2) (void);
  void (*_gtk_reserved3) (void);
  void (*_gtk_reserved4) (void);
};
struct _GtkToggleAction { GtkAction parent; GtkToggleActionPrivate *private_data; };
struct _GtkToggleActionClass {
  GtkActionClass parent_class;
  void (* toggled) (GtkToggleAction *action);
  void (*_gtk_reserved1) (void);
  void (*_gtk_reserved2) (void);
  void (*_gtk_reserved3) (void);
  void (*_gtk_reserved4) (void);
};
struct _GtkRadioAction { GtkToggleAction parent; GtkRadioActionPrivate *private_data; };
struct _GtkRadioActionClass {
  GtkToggleActionClass parent_class;
  void (* changed) (GtkRadioAction *action, GtkRadioAction *current);
  void (*_gtk_reserved1) (void);
  void (*_gtk_reserved2) (void);
  void (*_gtk_reserved3) (void);
  void (*_gtk_reserved4) (void);
};
struct _GtkActionGroup { GObject parent; GtkActionGroupPrivate *private_data; };
struct _GtkActionGroupClass {
  GObjectClass parent_class;
  GtkAction *(* get_action) (GtkActionGroup *action_group, const gchar *action_name);
  void (*_gtk_reserved1) (void);
  void (*_gtk_reserved2) (void);
  void (*_gtk_reserved3) (void);
  void (*_gtk_reserved4) (void);
};
struct _GtkUIManager { GObject parent; GtkUIManagerPrivate *private_data; };
struct _GtkUIManagerClass {
  GObjectClass parent_class;
  void (* add_widget)       (GtkUIManager *merge, GtkWidget *widget);
  void (* actions_changed)  (GtkUIManager *merge);
  void (* connect_proxy)    (GtkUIManager *merge, GtkAction *action, GtkWidget *proxy);
  void (* disconnect_proxy) (GtkUIManager *merge, GtkAction *action, GtkWidget *proxy);
  void (* pre_activate)     (GtkUIManager *merge, GtkAction *action);
  void (* post_activate)    (GtkUIManager *merge, GtkAction *action);
  GtkWidget *(* get_widget) (GtkUIManager *manager, const gchar *path);
  GtkAction *(* get_action) (GtkUIManager *manager, const gchar *path);
  void (*_gtk_reserved1) (void);
  void (*_gtk_reserved2) (void);
};
struct _GtkActivatableIface {
  GTypeInterface g_iface;
  void (* update)                 (GtkActivatable *activatable, GtkAction *action, const gchar *property_name);
  void (* sync_action_properties) (GtkActivatable *activatable, GtkAction *action);
};
typedef enum {
  GTK_UI_MANAGER_AUTO              = 0,
  GTK_UI_MANAGER_MENUBAR           = 1 << 0,
  GTK_UI_MANAGER_MENU              = 1 << 1,
  GTK_UI_MANAGER_TOOLBAR           = 1 << 2,
  GTK_UI_MANAGER_PLACEHOLDER       = 1 << 3,
  GTK_UI_MANAGER_POPUP             = 1 << 4,
  GTK_UI_MANAGER_MENUITEM          = 1 << 5,
  GTK_UI_MANAGER_TOOLITEM          = 1 << 6,
  GTK_UI_MANAGER_SEPARATOR         = 1 << 7,
  GTK_UI_MANAGER_ACCELERATOR       = 1 << 8,
  GTK_UI_MANAGER_POPUP_WITH_ACCELS = 1 << 9
} GtkUIManagerItemType;

#define GTK_TYPE_ACTION                (gtk_action_get_type ())
#define GTK_ACTION(o)                  (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_ACTION, GtkAction))
#define GTK_ACTION_CLASS(k)            (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_ACTION, GtkActionClass))
#define GTK_IS_ACTION(o)               (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_ACTION))
#define GTK_IS_ACTION_CLASS(k)         (G_TYPE_CHECK_CLASS_TYPE ((k), GTK_TYPE_ACTION))
#define GTK_ACTION_GET_CLASS(o)        (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_ACTION, GtkActionClass))
#define GTK_TYPE_TOGGLE_ACTION         (gtk_toggle_action_get_type ())
#define GTK_TOGGLE_ACTION(o)           (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TOGGLE_ACTION, GtkToggleAction))
#define GTK_TOGGLE_ACTION_CLASS(k)     (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_TOGGLE_ACTION, GtkToggleActionClass))
#define GTK_IS_TOGGLE_ACTION(o)        (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TOGGLE_ACTION))
#define GTK_IS_TOGGLE_ACTION_CLASS(k)  (G_TYPE_CHECK_CLASS_TYPE ((k), GTK_TYPE_TOGGLE_ACTION))
#define GTK_TOGGLE_ACTION_GET_CLASS(o) (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_TOGGLE_ACTION, GtkToggleActionClass))
#define GTK_TYPE_RADIO_ACTION          (gtk_radio_action_get_type ())
#define GTK_RADIO_ACTION(o)            (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_RADIO_ACTION, GtkRadioAction))
#define GTK_RADIO_ACTION_CLASS(k)      (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_RADIO_ACTION, GtkRadioActionClass))
#define GTK_IS_RADIO_ACTION(o)         (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_RADIO_ACTION))
#define GTK_IS_RADIO_ACTION_CLASS(k)   (G_TYPE_CHECK_CLASS_TYPE ((k), GTK_TYPE_RADIO_ACTION))
#define GTK_RADIO_ACTION_GET_CLASS(o)  (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_RADIO_ACTION, GtkRadioActionClass))
#define GTK_TYPE_ACTION_GROUP          (gtk_action_group_get_type ())
#define GTK_ACTION_GROUP(o)            (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_ACTION_GROUP, GtkActionGroup))
#define GTK_ACTION_GROUP_CLASS(k)      (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_ACTION_GROUP, GtkActionGroupClass))
#define GTK_IS_ACTION_GROUP(o)         (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_ACTION_GROUP))
#define GTK_IS_ACTION_GROUP_CLASS(k)   (G_TYPE_CHECK_CLASS_TYPE ((k), GTK_TYPE_ACTION_GROUP))
#define GTK_ACTION_GROUP_GET_CLASS(o)  (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_ACTION_GROUP, GtkActionGroupClass))
#define GTK_TYPE_UI_MANAGER            (gtk_ui_manager_get_type ())
#define GTK_UI_MANAGER(o)              (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_UI_MANAGER, GtkUIManager))
#define GTK_UI_MANAGER_CLASS(k)        (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_UI_MANAGER, GtkUIManagerClass))
#define GTK_IS_UI_MANAGER(o)           (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_UI_MANAGER))
#define GTK_IS_UI_MANAGER_CLASS(k)     (G_TYPE_CHECK_CLASS_TYPE ((k), GTK_TYPE_UI_MANAGER))
#define GTK_UI_MANAGER_GET_CLASS(o)    (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_UI_MANAGER, GtkUIManagerClass))
#define GTK_TYPE_UI_MANAGER_ITEM_TYPE  (gtk_ui_manager_item_type_get_type ())
#define GTK_TYPE_ACTIVATABLE           (gtk_activatable_get_type ())
#define GTK_ACTIVATABLE(o)             (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_ACTIVATABLE, GtkActivatable))
#define GTK_IS_ACTIVATABLE(o)          (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_ACTIVATABLE))
#define GTK_ACTIVATABLE_GET_IFACE(o)   (G_TYPE_INSTANCE_GET_INTERFACE ((o), GTK_TYPE_ACTIVATABLE, GtkActivatableIface))

typedef struct {
  const gchar *name;
  const gchar *stock_id;
  const gchar *label;
  const gchar *accelerator;
  const gchar *tooltip;
  GCallback    callback;
} GtkActionEntry;
typedef struct {
  const gchar *name;
  const gchar *stock_id;
  const gchar *label;
  const gchar *accelerator;
  const gchar *tooltip;
  GCallback    callback;
  gboolean     is_active;
} GtkToggleActionEntry;
typedef struct {
  const gchar *name;
  const gchar *stock_id;
  const gchar *label;
  const gchar *accelerator;
  const gchar *tooltip;
  gint         value;
} GtkRadioActionEntry;

GType        gtk_action_get_type (void) G_GNUC_CONST;
GtkAction   *gtk_action_new (const gchar *name, const gchar *label, const gchar *tooltip, const gchar *stock_id);
const gchar *gtk_action_get_name (GtkAction *action);
gboolean     gtk_action_is_sensitive (GtkAction *action);
gboolean     gtk_action_get_sensitive (GtkAction *action);
void         gtk_action_set_sensitive (GtkAction *action, gboolean sensitive);
gboolean     gtk_action_is_visible (GtkAction *action);
gboolean     gtk_action_get_visible (GtkAction *action);
void         gtk_action_set_visible (GtkAction *action, gboolean visible);
void         gtk_action_activate (GtkAction *action);
GtkWidget   *gtk_action_create_icon (GtkAction *action, GtkIconSize icon_size);
GtkWidget   *gtk_action_create_menu_item (GtkAction *action);
GtkWidget   *gtk_action_create_tool_item (GtkAction *action);
GtkWidget   *gtk_action_create_menu (GtkAction *action);
GSList      *gtk_action_get_proxies (GtkAction *action);
void         gtk_action_connect_accelerator (GtkAction *action);
void         gtk_action_disconnect_accelerator (GtkAction *action);
const gchar *gtk_action_get_accel_path (GtkAction *action);
GClosure    *gtk_action_get_accel_closure (GtkAction *action);
void         gtk_action_connect_proxy (GtkAction *action, GtkWidget *proxy);
void         gtk_action_disconnect_proxy (GtkAction *action, GtkWidget *proxy);
GtkAction   *gtk_widget_get_action (GtkWidget *widget);
void         gtk_action_block_activate_from (GtkAction *action, GtkWidget *proxy);
void         gtk_action_unblock_activate_from (GtkAction *action, GtkWidget *proxy);
void         gtk_action_block_activate (GtkAction *action);
void         gtk_action_unblock_activate (GtkAction *action);
void         _gtk_action_add_to_proxy_list (GtkAction *action, GtkWidget *proxy);
void         _gtk_action_remove_from_proxy_list (GtkAction *action, GtkWidget *proxy);
void         _gtk_action_emit_activate (GtkAction *action);
void         gtk_action_set_accel_path (GtkAction *action, const gchar *accel_path);
void         gtk_action_set_accel_group (GtkAction *action, GtkAccelGroup *accel_group);
void         _gtk_action_sync_menu_visible (GtkAction *action, GtkWidget *proxy, gboolean empty);
void         gtk_action_set_label (GtkAction *action, const gchar *label);
const gchar *gtk_action_get_label (GtkAction *action);
void         gtk_action_set_short_label (GtkAction *action, const gchar *short_label);
const gchar *gtk_action_get_short_label (GtkAction *action);
void         gtk_action_set_tooltip (GtkAction *action, const gchar *tooltip);
const gchar *gtk_action_get_tooltip (GtkAction *action);
void         gtk_action_set_stock_id (GtkAction *action, const gchar *stock_id);
const gchar *gtk_action_get_stock_id (GtkAction *action);
void         gtk_action_set_gicon (GtkAction *action, GIcon *icon);
GIcon       *gtk_action_get_gicon (GtkAction *action);
void         gtk_action_set_icon_name (GtkAction *action, const gchar *icon_name);
const gchar *gtk_action_get_icon_name (GtkAction *action);
void         gtk_action_set_visible_horizontal (GtkAction *action, gboolean visible_horizontal);
gboolean     gtk_action_get_visible_horizontal (GtkAction *action);
void         gtk_action_set_visible_vertical (GtkAction *action, gboolean visible_vertical);
gboolean     gtk_action_get_visible_vertical (GtkAction *action);
void         gtk_action_set_is_important (GtkAction *action, gboolean is_important);
gboolean     gtk_action_get_is_important (GtkAction *action);
void         gtk_action_set_always_show_image (GtkAction *action, gboolean always_show);
gboolean     gtk_action_get_always_show_image (GtkAction *action);

GType            gtk_toggle_action_get_type (void) G_GNUC_CONST;
GtkToggleAction *gtk_toggle_action_new (const gchar *name, const gchar *label, const gchar *tooltip, const gchar *stock_id);
void             gtk_toggle_action_toggled (GtkToggleAction *action);
void             gtk_toggle_action_set_active (GtkToggleAction *action, gboolean is_active);
gboolean         gtk_toggle_action_get_active (GtkToggleAction *action);
void             gtk_toggle_action_set_draw_as_radio (GtkToggleAction *action, gboolean draw_as_radio);
gboolean         gtk_toggle_action_get_draw_as_radio (GtkToggleAction *action);

GType           gtk_radio_action_get_type (void) G_GNUC_CONST;
GtkRadioAction *gtk_radio_action_new (const gchar *name, const gchar *label, const gchar *tooltip, const gchar *stock_id, gint value);
GSList         *gtk_radio_action_get_group (GtkRadioAction *action);
void            gtk_radio_action_set_group (GtkRadioAction *action, GSList *group);
void            gtk_radio_action_join_group (GtkRadioAction *action, GtkRadioAction *group_source);
gint            gtk_radio_action_get_current_value (GtkRadioAction *action);
void            gtk_radio_action_set_current_value (GtkRadioAction *action, gint current_value);

GType           gtk_action_group_get_type (void) G_GNUC_CONST;
GtkActionGroup *gtk_action_group_new (const gchar *name);
const gchar    *gtk_action_group_get_name (GtkActionGroup *action_group);
gboolean        gtk_action_group_get_sensitive (GtkActionGroup *action_group);
void            gtk_action_group_set_sensitive (GtkActionGroup *action_group, gboolean sensitive);
gboolean        gtk_action_group_get_visible (GtkActionGroup *action_group);
void            gtk_action_group_set_visible (GtkActionGroup *action_group, gboolean visible);
GtkAccelGroup  *gtk_action_group_get_accel_group (GtkActionGroup *action_group);
void            gtk_action_group_set_accel_group (GtkActionGroup *action_group, GtkAccelGroup *accel_group);
GtkAction      *gtk_action_group_get_action (GtkActionGroup *action_group, const gchar *action_name);
GList          *gtk_action_group_list_actions (GtkActionGroup *action_group);
void            gtk_action_group_add_action (GtkActionGroup *action_group, GtkAction *action);
void            gtk_action_group_add_action_with_accel (GtkActionGroup *action_group, GtkAction *action, const gchar *accelerator);
void            gtk_action_group_remove_action (GtkActionGroup *action_group, GtkAction *action);
void            gtk_action_group_add_actions (GtkActionGroup *action_group, const GtkActionEntry *entries, guint n_entries, gpointer user_data);
void            gtk_action_group_add_toggle_actions (GtkActionGroup *action_group, const GtkToggleActionEntry *entries, guint n_entries, gpointer user_data);
void            gtk_action_group_add_radio_actions (GtkActionGroup *action_group, const GtkRadioActionEntry *entries, guint n_entries,
                                                    gint value, GCallback on_change, gpointer user_data);
void            gtk_action_group_add_actions_full (GtkActionGroup *action_group, const GtkActionEntry *entries, guint n_entries,
                                                   gpointer user_data, GDestroyNotify destroy);
void            gtk_action_group_add_toggle_actions_full (GtkActionGroup *action_group, const GtkToggleActionEntry *entries, guint n_entries,
                                                          gpointer user_data, GDestroyNotify destroy);
void            gtk_action_group_add_radio_actions_full (GtkActionGroup *action_group, const GtkRadioActionEntry *entries, guint n_entries,
                                                         gint value, GCallback on_change, gpointer user_data, GDestroyNotify destroy);
void            gtk_action_group_set_translate_func (GtkActionGroup *action_group, GtkTranslateFunc func, gpointer data, GDestroyNotify notify);
void            gtk_action_group_set_translation_domain (GtkActionGroup *action_group, const gchar *domain);
const gchar    *gtk_action_group_translate_string (GtkActionGroup *action_group, const gchar *string);
void            _gtk_action_group_emit_connect_proxy (GtkActionGroup *action_group, GtkAction *action, GtkWidget *proxy);
void            _gtk_action_group_emit_disconnect_proxy (GtkActionGroup *action_group, GtkAction *action, GtkWidget *proxy);
void            _gtk_action_group_emit_pre_activate (GtkActionGroup *action_group, GtkAction *action);
void            _gtk_action_group_emit_post_activate (GtkActionGroup *action_group, GtkAction *action);

GType          gtk_ui_manager_get_type (void) G_GNUC_CONST;
GType          gtk_ui_manager_item_type_get_type (void) G_GNUC_CONST;
GtkUIManager  *gtk_ui_manager_new (void);
void           gtk_ui_manager_set_add_tearoffs (GtkUIManager *manager, gboolean add_tearoffs);
gboolean       gtk_ui_manager_get_add_tearoffs (GtkUIManager *manager);
void           gtk_ui_manager_insert_action_group (GtkUIManager *manager, GtkActionGroup *action_group, gint pos);
void           gtk_ui_manager_remove_action_group (GtkUIManager *manager, GtkActionGroup *action_group);
GList         *gtk_ui_manager_get_action_groups (GtkUIManager *manager);
GtkAccelGroup *gtk_ui_manager_get_accel_group (GtkUIManager *manager);
GtkWidget     *gtk_ui_manager_get_widget (GtkUIManager *manager, const gchar *path);
GSList        *gtk_ui_manager_get_toplevels (GtkUIManager *manager, GtkUIManagerItemType types);
GtkAction     *gtk_ui_manager_get_action (GtkUIManager *manager, const gchar *path);
guint          gtk_ui_manager_add_ui_from_string (GtkUIManager *manager, const gchar *buffer, gssize length, GError **error);
guint          gtk_ui_manager_add_ui_from_file (GtkUIManager *manager, const gchar *filename, GError **error);
guint          gtk_ui_manager_add_ui_from_resource (GtkUIManager *manager, const gchar *resource_path, GError **error);
void           gtk_ui_manager_add_ui (GtkUIManager *manager, guint merge_id, const gchar *path, const gchar *name,
                                      const gchar *action, GtkUIManagerItemType type, gboolean top);
void           gtk_ui_manager_remove_ui (GtkUIManager *manager, guint merge_id);
gchar         *gtk_ui_manager_get_ui (GtkUIManager *manager);
void           gtk_ui_manager_ensure_update (GtkUIManager *manager);
guint          gtk_ui_manager_new_merge_id (GtkUIManager *manager);

GType      gtk_activatable_get_type (void) G_GNUC_CONST;
void       gtk_activatable_sync_action_properties (GtkActivatable *activatable, GtkAction *action);
void       gtk_activatable_set_related_action (GtkActivatable *activatable, GtkAction *action);
GtkAction *gtk_activatable_get_related_action (GtkActivatable *activatable);
void       gtk_activatable_set_use_action_appearance (GtkActivatable *activatable, gboolean use_appearance);
gboolean   gtk_activatable_get_use_action_appearance (GtkActivatable *activatable);
void       gtk_activatable_do_set_related_action (GtkActivatable *activatable, GtkAction *action);

G_END_DECLS

#endif
