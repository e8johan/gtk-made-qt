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

G_END_DECLS

#endif
