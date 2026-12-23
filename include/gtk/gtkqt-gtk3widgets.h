/*
 * GTK made Qt - smaller GTK 3 widgets: GtkSearchEntry, GtkShortcutLabel,
 * GtkMenuToolButton, GtkInvisible, GtkOffscreenWindow
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#ifndef GTKQT_GTK3WIDGETS_H
#define GTKQT_GTK3WIDGETS_H

G_BEGIN_DECLS

/* GtkSearchEntry: an entry with a find icon and a clear button; changes are
 * reported 150 ms later as "search-changed" */
GTKQT_SIMPLE_TYPE (GtkSearchEntry, GtkEntry)
#define GTK_TYPE_SEARCH_ENTRY   (gtk_search_entry_get_type ())
#define GTK_SEARCH_ENTRY(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SEARCH_ENTRY, GtkSearchEntry))
#define GTK_IS_SEARCH_ENTRY(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SEARCH_ENTRY))
GType      gtk_search_entry_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_search_entry_new (void);
gboolean   gtk_search_entry_handle_event (GtkSearchEntry *entry, GdkEvent *event);

/* GtkShortcutLabel: an accelerator as key caps */
GTKQT_SIMPLE_TYPE (GtkShortcutLabel, GtkBox)
#define GTK_TYPE_SHORTCUT_LABEL  (gtk_shortcut_label_get_type ())
#define GTK_SHORTCUT_LABEL(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SHORTCUT_LABEL, GtkShortcutLabel))
#define GTK_IS_SHORTCUT_LABEL(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SHORTCUT_LABEL))
GType        gtk_shortcut_label_get_type (void) G_GNUC_CONST;
GtkWidget   *gtk_shortcut_label_new (const gchar *accelerator);
void         gtk_shortcut_label_set_accelerator (GtkShortcutLabel *self, const gchar *accelerator);
const gchar *gtk_shortcut_label_get_accelerator (GtkShortcutLabel *self);
void         gtk_shortcut_label_set_disabled_text (GtkShortcutLabel *self, const gchar *disabled_text);
const gchar *gtk_shortcut_label_get_disabled_text (GtkShortcutLabel *self);

/* GtkMenuToolButton: a tool button with a menu on its arrow */
GTKQT_SIMPLE_TYPE (GtkMenuToolButton, GtkToolButton)
#define GTK_TYPE_MENU_TOOL_BUTTON  (gtk_menu_tool_button_get_type ())
#define GTK_MENU_TOOL_BUTTON(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_MENU_TOOL_BUTTON, GtkMenuToolButton))
#define GTK_IS_MENU_TOOL_BUTTON(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_MENU_TOOL_BUTTON))
GType        gtk_menu_tool_button_get_type (void) G_GNUC_CONST;
GtkToolItem *gtk_menu_tool_button_new (GtkWidget *icon_widget, const gchar *label);
GtkToolItem *gtk_menu_tool_button_new_from_stock (const gchar *stock_id);
void         gtk_menu_tool_button_set_menu (GtkMenuToolButton *button, GtkWidget *menu);
GtkWidget   *gtk_menu_tool_button_get_menu (GtkMenuToolButton *button);
void         gtk_menu_tool_button_set_arrow_tooltip_text (GtkMenuToolButton *button, const gchar *text);

/* GtkInvisible: a widget never seen, for grabs and selections */
GTKQT_SIMPLE_TYPE (GtkInvisible, GtkWidget)
#define GTK_TYPE_INVISIBLE  (gtk_invisible_get_type ())
#define GTK_INVISIBLE(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_INVISIBLE, GtkInvisible))
#define GTK_IS_INVISIBLE(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_INVISIBLE))
GType      gtk_invisible_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_invisible_new (void);
GtkWidget *gtk_invisible_new_for_screen (GdkScreen *screen);
void       gtk_invisible_set_screen (GtkInvisible *invisible, GdkScreen *screen);
GdkScreen *gtk_invisible_get_screen (GtkInvisible *invisible);

/* GtkOffscreenWindow: a toplevel rendered off screen */
GTKQT_SIMPLE_TYPE (GtkOffscreenWindow, GtkWindow)
#define GTK_TYPE_OFFSCREEN_WINDOW  (gtk_offscreen_window_get_type ())
#define GTK_OFFSCREEN_WINDOW(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_OFFSCREEN_WINDOW, GtkOffscreenWindow))
#define GTK_IS_OFFSCREEN_WINDOW(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_OFFSCREEN_WINDOW))
GType            gtk_offscreen_window_get_type (void) G_GNUC_CONST;
GtkWidget       *gtk_offscreen_window_new (void);
cairo_surface_t *gtk_offscreen_window_get_surface (GtkOffscreenWindow *offscreen);
GdkPixbuf       *gtk_offscreen_window_get_pixbuf (GtkOffscreenWindow *offscreen);

/* GtkToolPalette and GtkToolItemGroup: groups of tool items in a grid
 * that wraps, each group with a header that collapses it */
GTKQT_SIMPLE_TYPE (GtkToolItemGroup, GtkContainer)
GTKQT_SIMPLE_TYPE (GtkToolPalette, GtkContainer)
#define GTK_TYPE_TOOL_ITEM_GROUP  (gtk_tool_item_group_get_type ())
#define GTK_TOOL_ITEM_GROUP(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TOOL_ITEM_GROUP, GtkToolItemGroup))
#define GTK_IS_TOOL_ITEM_GROUP(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TOOL_ITEM_GROUP))
#define GTK_TYPE_TOOL_PALETTE     (gtk_tool_palette_get_type ())
#define GTK_TOOL_PALETTE(o)       (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TOOL_PALETTE, GtkToolPalette))
#define GTK_IS_TOOL_PALETTE(o)    (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TOOL_PALETTE))
typedef enum { GTK_TOOL_PALETTE_DRAG_ITEMS = 1 << 0, GTK_TOOL_PALETTE_DRAG_GROUPS = 1 << 1 } GtkToolPaletteDragTargets;
GType        gtk_tool_item_group_get_type (void) G_GNUC_CONST;
GType        gtk_tool_palette_get_type (void) G_GNUC_CONST;
GtkWidget   *gtk_tool_item_group_new (const gchar *label);
void         gtk_tool_item_group_set_label (GtkToolItemGroup *group, const gchar *label);
const gchar *gtk_tool_item_group_get_label (GtkToolItemGroup *group);
void         gtk_tool_item_group_set_label_widget (GtkToolItemGroup *group, GtkWidget *label_widget);
GtkWidget   *gtk_tool_item_group_get_label_widget (GtkToolItemGroup *group);
void         gtk_tool_item_group_set_collapsed (GtkToolItemGroup *group, gboolean collapsed);
gboolean     gtk_tool_item_group_get_collapsed (GtkToolItemGroup *group);
void         gtk_tool_item_group_set_ellipsize (GtkToolItemGroup *group, PangoEllipsizeMode ellipsize);
PangoEllipsizeMode gtk_tool_item_group_get_ellipsize (GtkToolItemGroup *group);
void         gtk_tool_item_group_set_header_relief (GtkToolItemGroup *group, GtkReliefStyle style);
GtkReliefStyle gtk_tool_item_group_get_header_relief (GtkToolItemGroup *group);
void         gtk_tool_item_group_insert (GtkToolItemGroup *group, GtkToolItem *item, gint position);
void         gtk_tool_item_group_set_item_position (GtkToolItemGroup *group, GtkToolItem *item, gint position);
gint         gtk_tool_item_group_get_item_position (GtkToolItemGroup *group, GtkToolItem *item);
guint        gtk_tool_item_group_get_n_items (GtkToolItemGroup *group);
GtkToolItem *gtk_tool_item_group_get_nth_item (GtkToolItemGroup *group, guint index);
GtkToolItem *gtk_tool_item_group_get_drop_item (GtkToolItemGroup *group, gint x, gint y);
GtkWidget   *gtk_tool_palette_new (void);
void         gtk_tool_palette_set_group_position (GtkToolPalette *palette, GtkToolItemGroup *group, gint position);
gint         gtk_tool_palette_get_group_position (GtkToolPalette *palette, GtkToolItemGroup *group);
void         gtk_tool_palette_set_exclusive (GtkToolPalette *palette, GtkToolItemGroup *group, gboolean exclusive);
gboolean     gtk_tool_palette_get_exclusive (GtkToolPalette *palette, GtkToolItemGroup *group);
void         gtk_tool_palette_set_expand (GtkToolPalette *palette, GtkToolItemGroup *group, gboolean expand);
gboolean     gtk_tool_palette_get_expand (GtkToolPalette *palette, GtkToolItemGroup *group);
void         gtk_tool_palette_set_icon_size (GtkToolPalette *palette, GtkIconSize icon_size);
void         gtk_tool_palette_unset_icon_size (GtkToolPalette *palette);
GtkIconSize  gtk_tool_palette_get_icon_size (GtkToolPalette *palette);
void         gtk_tool_palette_set_style (GtkToolPalette *palette, GtkToolbarStyle style);
void         gtk_tool_palette_unset_style (GtkToolPalette *palette);
GtkToolbarStyle gtk_tool_palette_get_style (GtkToolPalette *palette);
GtkToolItem *gtk_tool_palette_get_drop_item (GtkToolPalette *palette, gint x, gint y);
GtkToolItemGroup *gtk_tool_palette_get_drop_group (GtkToolPalette *palette, gint x, gint y);

G_END_DECLS

#endif
