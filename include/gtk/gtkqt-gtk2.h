/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GTK 1/2 era API: GtkStyle and drawing with GdkGC, Pango glue, GtkSettings,
 * stock items and icon factories, GtkClipboard, drag-and-drop targets,
 * GtkItemFactory, GtkFileSelection, GtkFontSelectionDialog, GtkIMContext.
 */
#ifndef GTKQT_GTK2_H
#define GTKQT_GTK2_H

#include <gtk/gtkqt-dialogs.h>
#include <gtk/gtkqt-menus.h>

G_BEGIN_DECLS

/* ---------- GtkStyle (colours from the Qt palette, font from the widget) ---------- */
struct _GtkStyle {
  GObject parent_instance;
  GdkColor fg[5], bg[5], light[5], dark[5], mid[5], text[5], base[5], text_aa[5];
  GdkColor black, white;
  PangoFontDescription *font_desc;
  gint xthickness, ythickness;
  GdkGC *fg_gc[5], *bg_gc[5], *light_gc[5], *dark_gc[5], *mid_gc[5], *text_gc[5], *base_gc[5], *text_aa_gc[5];
  GdkGC *black_gc, *white_gc;
  GdkPixmap *bg_pixmap[5];
  GdkFont *font;              /* GTK 1 */
  /*< private >*/
  gint attach_count;
  gpointer priv;
};
typedef struct _GtkSettings GtkSettings;
typedef struct _GtkIconSource GtkIconSource;
/* GtkRcStyle (GTK 2): a set of style settings, as a gtkrc style or a
 * widget's modifier style (gtk_widget_modify_style) */
typedef enum { GTK_RC_FG = 1 << 0, GTK_RC_BG = 1 << 1, GTK_RC_TEXT = 1 << 2, GTK_RC_BASE = 1 << 3 } GtkRcFlags;
typedef struct _GtkRcStyle GtkRcStyle;
typedef struct _GtkRcStyleClass GtkRcStyleClass;
struct _GtkRcStyle {
  GObject parent_instance;
  gchar *name;
  gchar *bg_pixmap_name[5];
  PangoFontDescription *font_desc;
  GtkRcFlags color_flags[5];
  GdkColor fg[5];
  GdkColor bg[5];
  GdkColor text[5];
  GdkColor base[5];
  gint xthickness;
  gint ythickness;
  /*< private >*/
  GArray *rc_properties;
  GSList *rc_style_lists;
  GSList *icon_factories;
  guint engine_specified : 1;
};
struct _GtkRcStyleClass {
  GObjectClass parent_class;
  GtkRcStyle *(*create_rc_style) (GtkRcStyle *rc_style);
  guint       (*parse)           (GtkRcStyle *rc_style, GtkSettings *settings, GScanner *scanner);
  void        (*merge)           (GtkRcStyle *dest, GtkRcStyle *src);
  GtkStyle   *(*create_style)    (GtkRcStyle *rc_style);
  void (*_gtk_reserved1) (void);
  void (*_gtk_reserved2) (void);
  void (*_gtk_reserved3) (void);
  void (*_gtk_reserved4) (void);
};
#define GTK_TYPE_RC_STYLE            (gtk_rc_style_get_type ())
#define GTK_RC_STYLE(o)              (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_RC_STYLE, GtkRcStyle))
#define GTK_RC_STYLE_CLASS(k)        (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_RC_STYLE, GtkRcStyleClass))
#define GTK_IS_RC_STYLE(o)           (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_RC_STYLE))
#define GTK_RC_STYLE_GET_CLASS(o)    (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_RC_STYLE, GtkRcStyleClass))
GType       gtk_rc_style_get_type (void) G_GNUC_CONST;
GtkRcStyle *gtk_rc_style_new (void);
GtkRcStyle *gtk_rc_style_copy (GtkRcStyle *orig);
void        gtk_rc_style_ref (GtkRcStyle *rc_style);
void        gtk_rc_style_unref (GtkRcStyle *rc_style);
void        gtk_widget_modify_style (GtkWidget *widget, GtkRcStyle *style);
GtkRcStyle *gtk_widget_get_modifier_style (GtkWidget *widget);

/* GtkStyleClass: GTK 2.24's, so programs set its drawing functions */
typedef struct _GtkStyleClass {
  GObjectClass parent_class;
  void(*realize) (GtkStyle *style);
  void(*unrealize) (GtkStyle *style);
  void(*copy) (GtkStyle *style, GtkStyle *src);
  GtkStyle *(*clone) (GtkStyle *style);
  void(*init_from_rc) (GtkStyle *style, GtkRcStyle *rc_style);
  void(*set_background) (GtkStyle *style, GdkWindow *window, GtkStateType state_type);
  GdkPixbuf *(*render_icon) (GtkStyle *style, const GtkIconSource *source, GtkTextDirection direction, GtkStateType state, GtkIconSize size, GtkWidget *widget, const gchar *detail);
  void(*draw_hline) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x1, gint x2, gint y);
  void(*draw_vline) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint y1_, gint y2_, gint x);
  void(*draw_shadow) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height);
  void(*draw_polygon) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, GdkPoint *point, gint npoints, gboolean fill);
  void(*draw_arrow) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, GtkArrowType arrow_type, gboolean fill, gint x, gint y, gint width, gint height);
  void(*draw_diamond) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height);
  void(*draw_string) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, const gchar *string);
  void(*draw_box) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height);
  void(*draw_flat_box) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height);
  void(*draw_check) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height);
  void(*draw_option) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height);
  void(*draw_tab) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height);
  void(*draw_shadow_gap) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height, GtkPositionType gap_side, gint gap_x, gint gap_width);
  void(*draw_box_gap) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height, GtkPositionType gap_side, gint gap_x, gint gap_width);
  void(*draw_extension) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height, GtkPositionType gap_side);
  void(*draw_focus) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height);
  void(*draw_slider) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height, GtkOrientation orientation);
  void(*draw_handle) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height, GtkOrientation orientation);
  void(*draw_expander) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, GtkExpanderStyle expander_style);
  void(*draw_layout) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, gboolean use_text, GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, PangoLayout *layout);
  void(*draw_resize_grip) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, GdkWindowEdge edge, gint x, gint y, gint width, gint height);
  void(*draw_spinner) (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GdkRectangle *area, GtkWidget *widget, const gchar *detail, guint step, gint x, gint y, gint width, gint height);
  void(*_gtk_reserved1) (void);
  void(*_gtk_reserved2) (void);
  void(*_gtk_reserved3) (void);
  void(*_gtk_reserved4) (void);
  void(*_gtk_reserved5) (void);
  void(*_gtk_reserved6) (void);
  void(*_gtk_reserved7) (void);
  void(*_gtk_reserved8) (void);
  void(*_gtk_reserved9) (void);
  void(*_gtk_reserved10) (void);
  void(*_gtk_reserved11) (void);
} GtkStyleClass;
#define GTK_TYPE_STYLE      (gtk_style_get_type ())
#define GTK_STYLE(o)        (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_STYLE, GtkStyle))
#define GTK_IS_STYLE(o)     (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_STYLE))
GType     gtk_style_get_type (void) G_GNUC_CONST;
GtkStyle *gtk_style_new (void);
GtkStyle *gtk_style_copy (GtkStyle *style);
GtkStyle *gtk_style_ref (GtkStyle *style);
void      gtk_style_unref (GtkStyle *style);
GtkStyle *gtk_style_attach (GtkStyle *style, GdkWindow *window);
void      gtk_style_detach (GtkStyle *style);
void      gtk_style_set_background (GtkStyle *style, GdkWindow *window, GtkStateType state_type);
GtkStyle *gtk_widget_get_style (GtkWidget *widget);
GtkStyle *gtk_widget_get_default_style (void);
void      gtk_widget_set_style (GtkWidget *widget, GtkStyle *style);
void      gtk_widget_ensure_style (GtkWidget *widget);
GtkStyle *gtk_rc_get_style (GtkWidget *widget);
void      gtk_widget_modify_font (GtkWidget *widget, PangoFontDescription *font_desc);
void      gtk_widget_modify_fg (GtkWidget *widget, GtkStateType state, const GdkColor *color);
void      gtk_widget_modify_bg (GtkWidget *widget, GtkStateType state, const GdkColor *color);
void      gtk_widget_modify_text (GtkWidget *widget, GtkStateType state, const GdkColor *color);
void      gtk_widget_modify_base (GtkWidget *widget, GtkStateType state, const GdkColor *color);
GtkStateType gtk_widget_get_state (GtkWidget *widget);
void      gtk_widget_set_state (GtkWidget *widget, GtkStateType state);
#define   GTK_WIDGET_STATE(w)       (gtk_widget_get_state (GTK_WIDGET (w)))
#define   GTK_WIDGET_SAVED_STATE(w) (gtk_widget_get_state (GTK_WIDGET (w)))

PangoContext *gtk_widget_get_pango_context (GtkWidget *widget);
PangoContext *gtk_widget_create_pango_context (GtkWidget *widget);
PangoLayout  *gtk_widget_create_pango_layout (GtkWidget *widget, const gchar *text);
PangoLanguage *gtk_get_default_language (void);

void gtk_paint_layout (GtkStyle *style, GdkWindow *window, GtkStateType state_type, gboolean use_text,
                       const GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, PangoLayout *layout);
void gtk_paint_flat_box (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type,
                         const GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height);
void gtk_paint_box (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type,
                    const GdkRectangle *area, GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height);
void gtk_paint_hline (GtkStyle *style, GdkWindow *window, GtkStateType state_type, const GdkRectangle *area,
                      GtkWidget *widget, const gchar *detail, gint x1, gint x2, gint y);
void gtk_paint_vline (GtkStyle *style, GdkWindow *window, GtkStateType state_type, const GdkRectangle *area,
                      GtkWidget *widget, const gchar *detail, gint y1_, gint y2_, gint x);

/* ---------- GtkSettings / resource files ---------- */
#define GTK_TYPE_SETTINGS (gtk_settings_get_type ())
#define GTK_SETTINGS(o)   ((GtkSettings *) (o))
GType        gtk_settings_get_type (void) G_GNUC_CONST;
GtkSettings *gtk_settings_get_default (void);
GtkSettings *gtk_widget_get_settings (GtkWidget *widget);
GtkSettings *gtk_settings_get_for_screen (GdkScreen *screen);
GtkSettings *gtk_settings_get_for_display (GdkDisplay *display);

/* style properties: GTK's defaults (and Qt's metrics where they apply) */
void        gtk_widget_class_install_style_property (GtkWidgetClass *klass, GParamSpec *pspec);
void        gtk_widget_class_install_style_property_parser (GtkWidgetClass *klass, GParamSpec *pspec, gpointer parser);
GParamSpec *gtk_widget_class_find_style_property (GtkWidgetClass *klass, const gchar *property_name);
GParamSpec **gtk_widget_class_list_style_properties (GtkWidgetClass *klass, guint *n_properties);
void        gtk_widget_style_get_property (GtkWidget *widget, const gchar *property_name, GValue *value);
void        gtk_widget_style_get_valist (GtkWidget *widget, const gchar *first_property_name, va_list var_args);
void        gtk_widget_style_get (GtkWidget *widget, const gchar *first_property_name, ...) G_GNUC_NULL_TERMINATED;
void         gtk_settings_set_string_property (GtkSettings *settings, const gchar *name, const gchar *v_string, const gchar *origin);
void         gtk_settings_set_long_property (GtkSettings *settings, const gchar *name, glong v_long, const gchar *origin);
void         gtk_rc_parse_string (const gchar *rc_string);
void         gtk_rc_parse (const gchar *filename);
void         gtk_rc_add_default_file (const gchar *filename);
void         gtk_rc_set_default_files (gchar **filenames);
gchar      **gtk_rc_get_default_files (void);
gboolean     gtk_rc_reparse_all (void);
void         gtk_rc_reset_styles (GtkSettings *settings);
GOptionGroup *gtk_get_option_group (gboolean open_default_display);
GOptionGroup *gtkqt_get_option_group (gboolean open_default_display, int api_version);

/* ---------- stock items, icon factories, icon theme ---------- */
typedef struct {
  gchar *stock_id;
  gchar *label;
  GdkModifierType modifier;
  guint keyval;
  gchar *translation_domain;
} GtkStockItem;
void     gtk_stock_add (const GtkStockItem *items, guint n_items);
void     gtk_stock_add_static (const GtkStockItem *items, guint n_items);
gboolean gtk_stock_lookup (const gchar *stock_id, GtkStockItem *item);

typedef struct _GtkIconSet GtkIconSet;
typedef struct _GtkIconFactory GtkIconFactory;
#define GTK_TYPE_ICON_FACTORY (gtk_icon_factory_get_type ())
GType           gtk_icon_factory_get_type (void) G_GNUC_CONST;
GtkIconFactory *gtk_icon_factory_new (void);
void            gtk_icon_factory_add (GtkIconFactory *factory, const gchar *stock_id, GtkIconSet *icon_set);
GtkIconSet     *gtk_icon_factory_lookup (GtkIconFactory *factory, const gchar *stock_id);
void            gtk_icon_factory_add_default (GtkIconFactory *factory);
void            gtk_icon_factory_remove_default (GtkIconFactory *factory);
GtkIconSet     *gtk_icon_factory_lookup_default (const gchar *stock_id);
GtkIconSet     *gtk_icon_set_new (void);
GtkIconSet     *gtk_icon_set_new_from_pixbuf (GdkPixbuf *pixbuf);
GType           gtk_icon_set_get_type (void) G_GNUC_CONST;
#define GTK_TYPE_ICON_SET (gtk_icon_set_get_type ())
GtkIconSet     *gtk_icon_set_ref (GtkIconSet *icon_set);
void            gtk_icon_set_unref (GtkIconSet *icon_set);
gboolean        gtk_icon_size_lookup (GtkIconSize size, gint *width, gint *height);

typedef struct _GtkIconTheme GtkIconTheme;
typedef enum { GTK_ICON_LOOKUP_NO_SVG = 1 << 0, GTK_ICON_LOOKUP_FORCE_SVG = 1 << 1,
               GTK_ICON_LOOKUP_USE_BUILTIN = 1 << 2, GTK_ICON_LOOKUP_GENERIC_FALLBACK = 1 << 3,
               GTK_ICON_LOOKUP_FORCE_SIZE = 1 << 4 } GtkIconLookupFlags;
/* the desktop's icon theme (Qt's), plus icons programs add */
#define GTK_TYPE_ICON_THEME  (gtk_icon_theme_get_type ())
#define GTK_ICON_THEME(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_ICON_THEME, GtkIconTheme))
#define GTK_IS_ICON_THEME(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_ICON_THEME))
typedef struct _GtkIconInfo GtkIconInfo;
#define GTK_TYPE_ICON_INFO   (gtk_icon_info_get_type ())
#define GTK_ICON_THEME_ERROR (gtk_icon_theme_error_quark ())
typedef enum { GTK_ICON_THEME_NOT_FOUND, GTK_ICON_THEME_FAILED } GtkIconThemeError;
GType         gtk_icon_theme_get_type (void) G_GNUC_CONST;
GType         gtk_icon_info_get_type (void) G_GNUC_CONST;
GQuark        gtk_icon_theme_error_quark (void);
GtkIconTheme *gtk_icon_theme_new (void);
GtkIconTheme *gtk_icon_theme_get_default (void);
GtkIconTheme *gtk_icon_theme_get_for_screen (GdkScreen *screen);
void          gtk_icon_theme_set_screen (GtkIconTheme *icon_theme, GdkScreen *screen);
GdkPixbuf    *gtk_icon_theme_load_icon (GtkIconTheme *icon_theme, const gchar *icon_name, gint size,
                                        GtkIconLookupFlags flags, GError **error);
gboolean      gtk_icon_theme_has_icon (GtkIconTheme *icon_theme, const gchar *icon_name);
GtkIconInfo  *gtk_icon_theme_lookup_icon (GtkIconTheme *icon_theme, const gchar *icon_name, gint size, GtkIconLookupFlags flags);
GtkIconInfo  *gtk_icon_theme_choose_icon (GtkIconTheme *icon_theme, const gchar *icon_names[], gint size, GtkIconLookupFlags flags);
GtkIconInfo  *gtk_icon_theme_lookup_by_gicon (GtkIconTheme *icon_theme, GIcon *icon, gint size, GtkIconLookupFlags flags);
void          gtk_icon_theme_add_builtin_icon (const gchar *icon_name, gint size, GdkPixbuf *pixbuf);
void          gtk_icon_theme_append_search_path (GtkIconTheme *icon_theme, const gchar *path);
void          gtk_icon_theme_prepend_search_path (GtkIconTheme *icon_theme, const gchar *path);
void          gtk_icon_theme_add_resource_path (GtkIconTheme *icon_theme, const gchar *path);
void          gtk_icon_theme_set_custom_theme (GtkIconTheme *icon_theme, const gchar *theme_name);
void          gtk_icon_theme_set_search_path (GtkIconTheme *icon_theme, const gchar *path[], gint n_elements);
void          gtk_icon_theme_get_search_path (GtkIconTheme *icon_theme, gchar **path[], gint *n_elements);
GList        *gtk_icon_theme_list_icons (GtkIconTheme *icon_theme, const gchar *context);
gchar        *gtk_icon_theme_get_example_icon_name (GtkIconTheme *icon_theme);
cairo_surface_t *gtk_icon_theme_load_surface (GtkIconTheme *icon_theme, const gchar *icon_name, gint size, gint scale,
                                              GdkWindow *for_window, GtkIconLookupFlags flags, GError **error);
gboolean      gtk_icon_theme_rescan_if_needed (GtkIconTheme *icon_theme);
gint         *gtk_icon_theme_get_icon_sizes (GtkIconTheme *icon_theme, const gchar *icon_name);
const gchar  *gtk_icon_info_get_filename (GtkIconInfo *icon_info);
GdkPixbuf    *gtk_icon_info_get_builtin_pixbuf (GtkIconInfo *icon_info);
gint          gtk_icon_info_get_base_size (GtkIconInfo *icon_info);
GdkPixbuf    *gtk_icon_info_load_icon (GtkIconInfo *icon_info, GError **error);
GdkPixbuf    *gtk_icon_info_load_symbolic (GtkIconInfo *icon_info, const GdkRGBA *fg, const GdkRGBA *success_color,
                                           const GdkRGBA *warning_color, const GdkRGBA *error_color, gboolean *was_symbolic,
                                           GError **error);
GtkIconInfo  *gtk_icon_info_copy (GtkIconInfo *icon_info);
void          gtk_icon_info_free (GtkIconInfo *icon_info);
gboolean      gtk_icon_size_lookup_for_settings (GtkSettings *settings, GtkIconSize size, gint *width, gint *height);
void          gtk_window_set_icon (GtkWindow *window, GdkPixbuf *icon);
void          gtk_window_set_default_icon (GdkPixbuf *icon);
gboolean      gtk_window_set_icon_from_file (GtkWindow *window, const gchar *filename, GError **err);

/* ---------- accelerators ---------- */
typedef gboolean (*GtkAccelGroupActivate) (GtkAccelGroup *accel_group, GObject *acceleratable, guint keyval, GdkModifierType modifier);
void     gtk_accel_group_connect (GtkAccelGroup *accel_group, guint accel_key, GdkModifierType accel_mods,
                                  guint accel_flags, GClosure *closure);
gboolean gtk_accel_group_disconnect (GtkAccelGroup *accel_group, GClosure *closure);
void     gtk_accel_group_connect_by_path (GtkAccelGroup *accel_group, const gchar *accel_path, GClosure *closure);
GSList  *gtk_accel_groups_from_object (GObject *object);
void     gtk_window_remove_accel_group (GtkWindow *window, GtkAccelGroup *accel_group);
gboolean gtk_widget_remove_accelerator (GtkWidget *widget, GtkAccelGroup *accel_group, guint accel_key, GdkModifierType accel_mods);

/* ---------- GtkClipboard ---------- */
typedef struct _GtkClipboard GtkClipboard;
typedef void (*GtkClipboardTextReceivedFunc) (GtkClipboard *clipboard, const gchar *text, gpointer data);
GtkClipboard *gtk_clipboard_get (GdkAtom selection);
GtkClipboard *gtk_widget_get_clipboard (GtkWidget *widget, GdkAtom selection);
void          gtk_clipboard_set_text (GtkClipboard *clipboard, const gchar *text, gint len);
gchar        *gtk_clipboard_wait_for_text (GtkClipboard *clipboard);
gchar       **gtk_clipboard_wait_for_uris (GtkClipboard *clipboard);
gboolean      gtk_clipboard_wait_is_uris_available (GtkClipboard *clipboard);
typedef void (*GtkClipboardURIReceivedFunc) (GtkClipboard *clipboard, gchar **uris, gpointer data);
void          gtk_clipboard_request_uris (GtkClipboard *clipboard, GtkClipboardURIReceivedFunc callback, gpointer user_data);
gboolean      gtk_clipboard_wait_is_text_available (GtkClipboard *clipboard);
void          gtk_clipboard_request_text (GtkClipboard *clipboard, GtkClipboardTextReceivedFunc callback, gpointer user_data);
void          gtk_clipboard_clear (GtkClipboard *clipboard);
void          gtk_clipboard_store (GtkClipboard *clipboard);
void          gtk_clipboard_set_can_store (GtkClipboard *clipboard, gconstpointer targets, gint n_targets);

/* ---------- selections and drag-and-drop (receiving side) ---------- */
typedef struct _GtkSelectionData {
  GdkAtom selection, target, type;
  gint format;
  guchar *data;
  gint length;
  GdkDisplay *display;
} GtkSelectionData;
typedef struct _GtkTargetEntry { gchar *target; guint flags; guint info; } GtkTargetEntry;
typedef struct _GtkTargetList { GList *list; guint ref_count; } GtkTargetList;   /* of GtkTargetPair */
typedef struct _GtkTargetPair { GdkAtom target; guint flags; guint info; } GtkTargetPair;
#define GTK_TYPE_TARGET_LIST (gtk_target_list_get_type ())
GType          gtk_target_list_get_type (void) G_GNUC_CONST;
GtkTargetList *gtk_target_list_new (const GtkTargetEntry *targets, guint ntargets);
GtkTargetList *gtk_target_list_ref (GtkTargetList *list);
void           gtk_target_list_unref (GtkTargetList *list);
void           gtk_target_list_add (GtkTargetList *list, GdkAtom target, guint flags, guint info);
void           gtk_target_list_add_table (GtkTargetList *list, const GtkTargetEntry *targets, guint ntargets);
void           gtk_target_list_add_text_targets (GtkTargetList *list, guint info);
void           gtk_target_list_add_image_targets (GtkTargetList *list, guint info, gboolean writable);
void           gtk_target_list_add_uri_targets (GtkTargetList *list, guint info);
void           gtk_target_list_remove (GtkTargetList *list, GdkAtom target);
gboolean       gtk_target_list_find (GtkTargetList *list, GdkAtom target, guint *info);
GtkTargetEntry *gtk_target_table_new_from_list (GtkTargetList *list, gint *n_targets);
void           gtk_target_table_free (GtkTargetEntry *targets, gint n_targets);
typedef enum { GTK_TARGET_SAME_APP = 1 << 0, GTK_TARGET_SAME_WIDGET = 1 << 1,
               GTK_TARGET_OTHER_APP = 1 << 2, GTK_TARGET_OTHER_WIDGET = 1 << 3 } GtkTargetFlags;
typedef enum { GTK_DEST_DEFAULT_MOTION = 1 << 0, GTK_DEST_DEFAULT_HIGHLIGHT = 1 << 1,
               GTK_DEST_DEFAULT_DROP = 1 << 2, GTK_DEST_DEFAULT_ALL = 0x07 } GtkDestDefaults;
typedef enum { GTK_DRAG_RESULT_SUCCESS, GTK_DRAG_RESULT_NO_TARGET, GTK_DRAG_RESULT_USER_CANCELLED,
               GTK_DRAG_RESULT_TIMEOUT_EXPIRED, GTK_DRAG_RESULT_GRAB_BROKEN, GTK_DRAG_RESULT_ERROR } GtkDragResult;
GType gtk_drag_result_get_type (void) G_GNUC_CONST;
#define GTK_TYPE_DRAG_RESULT (gtk_drag_result_get_type ())
#define GTK_TYPE_SELECTION_DATA (gtk_selection_data_get_type ())
GType     gtk_selection_data_get_type (void) G_GNUC_CONST;
gboolean  gtk_selection_data_set_text (GtkSelectionData *selection_data, const gchar *str, gint len);
guchar   *gtk_selection_data_get_text (const GtkSelectionData *selection_data);
gchar   **gtk_selection_data_get_uris (const GtkSelectionData *selection_data);
const guchar *gtk_selection_data_get_data (const GtkSelectionData *selection_data);
gint      gtk_selection_data_get_length (const GtkSelectionData *selection_data);
GdkAtom   gtk_selection_data_get_target (const GtkSelectionData *selection_data);
void      gtk_selection_data_set (GtkSelectionData *selection_data, GdkAtom type, gint format, const guchar *data, gint length);
GdkAtom   gtk_selection_data_get_data_type (const GtkSelectionData *selection_data);
gint      gtk_selection_data_get_format (const GtkSelectionData *selection_data);
GtkSelectionData *gtk_selection_data_copy (const GtkSelectionData *data);
void      gtk_selection_data_free (GtkSelectionData *data);
gboolean  gtk_selection_data_set_pixbuf (GtkSelectionData *selection_data, GdkPixbuf *pixbuf);
GdkPixbuf *gtk_selection_data_get_pixbuf (const GtkSelectionData *selection_data);
gboolean  gtk_selection_data_set_uris (GtkSelectionData *selection_data, gchar **uris);
gboolean  gtk_selection_data_get_targets (const GtkSelectionData *selection_data, GdkAtom **targets, gint *n_atoms);
gboolean  gtk_selection_data_targets_include_text (const GtkSelectionData *selection_data);
gboolean  gtk_selection_data_targets_include_image (const GtkSelectionData *selection_data, gboolean writable);

/* clipboard contents a program provides on request (get_func is called
   when someone pastes; clear_func when the clipboard changes hands) */
typedef void (*GtkClipboardGetFunc) (GtkClipboard *clipboard, GtkSelectionData *selection_data, guint info, gpointer user_data_or_owner);
typedef void (*GtkClipboardClearFunc) (GtkClipboard *clipboard, gpointer user_data_or_owner);
typedef void (*GtkClipboardReceivedFunc) (GtkClipboard *clipboard, GtkSelectionData *selection_data, gpointer data);
typedef void (*GtkClipboardImageReceivedFunc) (GtkClipboard *clipboard, GdkPixbuf *pixbuf, gpointer data);
typedef void (*GtkClipboardTargetsReceivedFunc) (GtkClipboard *clipboard, GdkAtom *atoms, gint n_atoms, gpointer data);
gboolean   gtk_clipboard_set_with_data (GtkClipboard *clipboard, const GtkTargetEntry *targets, guint n_targets,
                                        GtkClipboardGetFunc get_func, GtkClipboardClearFunc clear_func, gpointer user_data);
gboolean   gtk_clipboard_set_with_owner (GtkClipboard *clipboard, const GtkTargetEntry *targets, guint n_targets,
                                         GtkClipboardGetFunc get_func, GtkClipboardClearFunc clear_func, GObject *owner);
GObject   *gtk_clipboard_get_owner (GtkClipboard *clipboard);
void       gtk_clipboard_set_image (GtkClipboard *clipboard, GdkPixbuf *pixbuf);
GtkSelectionData *gtk_clipboard_wait_for_contents (GtkClipboard *clipboard, GdkAtom target);
GdkPixbuf *gtk_clipboard_wait_for_image (GtkClipboard *clipboard);
gboolean   gtk_clipboard_wait_is_image_available (GtkClipboard *clipboard);
gboolean   gtk_clipboard_wait_is_target_available (GtkClipboard *clipboard, GdkAtom target);
gboolean   gtk_clipboard_wait_for_targets (GtkClipboard *clipboard, GdkAtom **targets, gint *n_targets);
void       gtk_clipboard_request_contents (GtkClipboard *clipboard, GdkAtom target, GtkClipboardReceivedFunc callback, gpointer user_data);
void       gtk_clipboard_request_image (GtkClipboard *clipboard, GtkClipboardImageReceivedFunc callback, gpointer user_data);
void       gtk_clipboard_request_targets (GtkClipboard *clipboard, GtkClipboardTargetsReceivedFunc callback, gpointer user_data);
void      gtk_drag_dest_set (GtkWidget *widget, GtkDestDefaults flags, const GtkTargetEntry *targets, gint n_targets, GdkDragAction actions);
void      gtk_drag_dest_unset (GtkWidget *widget);
void      gtk_drag_finish (GdkDragContext *context, gboolean success, gboolean del, guint32 time_);
void      gtk_drag_get_data (GtkWidget *widget, GdkDragContext *context, GdkAtom target, guint32 time_);
void      gtk_drag_highlight (GtkWidget *widget);
void      gtk_drag_unhighlight (GtkWidget *widget);
void      gtk_drag_dest_set_target_list (GtkWidget *widget, GtkTargetList *target_list);
GtkTargetList *gtk_drag_dest_get_target_list (GtkWidget *widget);
GdkAtom   gtk_drag_dest_find_target (GtkWidget *widget, GdkDragContext *context, GtkTargetList *target_list);
void      gtk_drag_dest_set_track_motion (GtkWidget *widget, gboolean track_motion);
gboolean  gtk_drag_dest_get_track_motion (GtkWidget *widget);
GtkWidget *gtk_drag_get_source_widget (GdkDragContext *context);
gboolean  gtk_drag_check_threshold (GtkWidget *widget, gint start_x, gint start_y, gint current_x, gint current_y);

/* ---------- drag sources ---------- */
void      gtk_drag_source_set (GtkWidget *widget, GdkModifierType start_button_mask, const GtkTargetEntry *targets, gint n_targets,
                               GdkDragAction actions);
void      gtk_drag_source_unset (GtkWidget *widget);
void      gtk_drag_source_set_target_list (GtkWidget *widget, GtkTargetList *target_list);
GtkTargetList *gtk_drag_source_get_target_list (GtkWidget *widget);
void      gtk_drag_source_add_text_targets (GtkWidget *widget);
void      gtk_drag_source_add_uri_targets (GtkWidget *widget);
void      gtk_drag_source_add_image_targets (GtkWidget *widget);
void      gtk_drag_source_set_icon_pixbuf (GtkWidget *widget, GdkPixbuf *pixbuf);
void      gtk_drag_source_set_icon_name (GtkWidget *widget, const gchar *icon_name);
void      gtk_drag_source_set_icon_stock (GtkWidget *widget, const gchar *stock_id);
void      gtk_drag_set_icon_pixbuf (GdkDragContext *context, GdkPixbuf *pixbuf, gint hot_x, gint hot_y);
void      gtk_drag_set_icon_name (GdkDragContext *context, const gchar *icon_name, gint hot_x, gint hot_y);
void      gtk_drag_set_icon_stock (GdkDragContext *context, const gchar *stock_id, gint hot_x, gint hot_y);
void      gtk_drag_set_icon_widget (GdkDragContext *context, GtkWidget *widget, gint hot_x, gint hot_y);
void      gtk_drag_set_icon_surface (GdkDragContext *context, cairo_surface_t *surface);
GdkDragContext *gtk_drag_begin_with_coordinates (GtkWidget *widget, GtkTargetList *targets, GdkDragAction actions, gint button,
                                                 GdkEvent *event, gint x, gint y);
GdkDragContext *gtk_drag_begin (GtkWidget *widget, GtkTargetList *targets, GdkDragAction actions, gint button, GdkEvent *event);
void      gtk_drag_cancel (GdkDragContext *context);

/* ---------- GtkIMContext (input methods are Qt's; this reports no preedit) ---------- */
#define GTK_TYPE_IM_CONTEXT (gtk_im_context_get_type ())
GType gtk_im_context_get_type (void) G_GNUC_CONST;
void  gtk_im_context_get_preedit_string (GtkIMContext *context, gchar **str, PangoAttrList **attrs, gint *cursor_pos);
void  gtk_im_context_reset (GtkIMContext *context);
#define GTK_IM_CONTEXT(o) (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_IM_CONTEXT, GtkIMContext))
#define GTK_IS_IM_CONTEXT(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_IM_CONTEXT))
typedef struct _GtkIMContextSimple { GObject parent_instance; } GtkIMContextSimple;
typedef struct _GtkIMMulticontext { GObject parent_instance; } GtkIMMulticontext;
typedef struct _GtkIMContextSimpleClass { GObjectClass parent_class; } GtkIMContextSimpleClass;
typedef struct _GtkIMMulticontextClass { GObjectClass parent_class; } GtkIMMulticontextClass;
#define GTK_TYPE_IM_CONTEXT_SIMPLE (gtk_im_context_simple_get_type ())
#define GTK_TYPE_IM_MULTICONTEXT (gtk_im_multicontext_get_type ())
#define GTK_IM_MULTICONTEXT(o) (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_IM_MULTICONTEXT, GtkIMMulticontext))
#define GTK_IS_IM_MULTICONTEXT(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_IM_MULTICONTEXT))
#define GTK_IM_CONTEXT_SIMPLE(o) (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_IM_CONTEXT_SIMPLE, GtkIMContextSimple))
GType     gtk_im_context_simple_get_type (void) G_GNUC_CONST;
GType     gtk_im_multicontext_get_type (void) G_GNUC_CONST;
GtkIMContext *gtk_im_context_simple_new (void);
GtkIMContext *gtk_im_multicontext_new (void);
void      gtk_im_context_simple_add_table (GtkIMContextSimple *context_simple, guint16 *data, gint max_seq_len, gint n_seqs);
const char *gtk_im_multicontext_get_context_id (GtkIMMulticontext *context);
void      gtk_im_multicontext_set_context_id (GtkIMMulticontext *context, const char *context_id);
void      gtk_im_multicontext_append_menuitems (GtkIMMulticontext *context, GtkMenuShell *menushell);
void      gtk_im_context_set_client_window (GtkIMContext *context, GdkWindow *window);
void      gtk_im_context_focus_in (GtkIMContext *context);
void      gtk_im_context_focus_out (GtkIMContext *context);
gboolean  gtk_im_context_filter_keypress (GtkIMContext *context, GdkEventKey *event);
void      gtk_im_context_set_cursor_location (GtkIMContext *context, const GdkRectangle *area);
void      gtk_im_context_set_use_preedit (GtkIMContext *context, gboolean use_preedit);
void      gtk_im_context_set_surrounding (GtkIMContext *context, const gchar *text, gint len, gint cursor_index);
gboolean  gtk_im_context_get_surrounding (GtkIMContext *context, gchar **text, gint *cursor_index);
gboolean  gtk_im_context_delete_surrounding (GtkIMContext *context, gint offset, gint n_chars);

/* ---------- GtkItemFactory (GTK 1.2 / 2.x menus from a table) ---------- */
#if GTKQT_API_VERSION <= 2 && !defined (__cplusplus) && (!defined (__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
/* GTK 1 and 2: unprototyped, takes any handler (programs pass their own
 * three-argument callbacks; clang 16 and GCC 14 reject that otherwise) */
typedef void (*GtkItemFactoryCallback) ();
#else
typedef void (*GtkItemFactoryCallback) (void);
#endif
typedef void (*GtkItemFactoryCallback1) (gpointer callback_data, guint callback_action, GtkWidget *widget);
typedef void (*GtkItemFactoryCallback2) (GtkWidget *widget, gpointer callback_data, guint callback_action);
/* GtkTranslateFunc: gtkqt-menus.h */
typedef struct {
  gchar *path;
  gchar *accelerator;
  GtkItemFactoryCallback callback;
  guint callback_action;
  gchar *item_type;
  gconstpointer extra_data;
} GtkItemFactoryEntry;
typedef struct _GtkItemFactory {
  GObject object;
  gchar *path;
  GtkAccelGroup *accel_group;
  GtkWidget *widget;
  GSList *items;
  GtkTranslateFunc translate_func;
  gpointer translate_data;
  GDestroyNotify translate_notify;
} GtkItemFactory;
typedef struct { GObjectClass object_class; } GtkItemFactoryClass;
#define GTK_TYPE_ITEM_FACTORY  (gtk_item_factory_get_type ())
#define GTK_ITEM_FACTORY(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_ITEM_FACTORY, GtkItemFactory))
#define GTK_IS_ITEM_FACTORY(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_ITEM_FACTORY))
GType           gtk_item_factory_get_type (void) G_GNUC_CONST;
GtkItemFactory *gtk_item_factory_new (GType container_type, const gchar *path, GtkAccelGroup *accel_group);
void            gtk_item_factory_construct (GtkItemFactory *ifactory, GType container_type, const gchar *path, GtkAccelGroup *accel_group);
void            gtk_item_factory_create_item (GtkItemFactory *ifactory, GtkItemFactoryEntry *entry, gpointer callback_data, guint callback_type);
void            gtk_item_factory_create_items (GtkItemFactory *ifactory, guint n_entries, GtkItemFactoryEntry *entries, gpointer callback_data);
void            gtk_item_factory_create_items_ac (GtkItemFactory *ifactory, guint n_entries, GtkItemFactoryEntry *entries,
                                                  gpointer callback_data, guint callback_type);
GtkItemFactory *gtk_item_factory_from_widget (GtkWidget *widget);
const gchar    *gtk_item_factory_path_from_widget (GtkWidget *widget);
GtkWidget      *gtk_item_factory_get_item (GtkItemFactory *ifactory, const gchar *path);
GtkWidget      *gtk_item_factory_get_widget (GtkItemFactory *ifactory, const gchar *path);
GtkWidget      *gtk_item_factory_get_widget_by_action (GtkItemFactory *ifactory, guint action);
GtkWidget      *gtk_item_factory_get_item_by_action (GtkItemFactory *ifactory, guint action);
void            gtk_item_factory_delete_item (GtkItemFactory *ifactory, const gchar *path);
void            gtk_item_factory_delete_entry (GtkItemFactory *ifactory, GtkItemFactoryEntry *entry);
void            gtk_item_factory_delete_entries (GtkItemFactory *ifactory, guint n_entries, GtkItemFactoryEntry *entries);
void            gtk_item_factory_popup (GtkItemFactory *ifactory, guint x, guint y, guint mouse_button, guint32 time_);
void            gtk_item_factory_popup_with_data (GtkItemFactory *ifactory, gpointer popup_data, GDestroyNotify destroy,
                                                  guint x, guint y, guint mouse_button, guint32 time_);
gpointer        gtk_item_factory_popup_data (GtkItemFactory *ifactory);
gpointer        gtk_item_factory_popup_data_from_widget (GtkWidget *widget);
void            gtk_item_factory_set_translate_func (GtkItemFactory *ifactory, GtkTranslateFunc func, gpointer data, GDestroyNotify notify);

/* ---------- GtkFileSelection (shown as the Qt file dialog) ---------- */
typedef struct _GtkFileSelection {
  GtkDialog parent_instance;
  GtkWidget *dir_list, *file_list, *selection_entry, *selection_text, *main_vbox;
  GtkWidget *ok_button, *cancel_button, *help_button, *history_pulldown, *history_menu;
  GList *history_list;
  GtkWidget *fileop_dialog, *fileop_entry;
  gchar *fileop_file;
  gpointer cmpl_state;
  GtkWidget *fileop_c_dir, *fileop_del_file, *fileop_ren_file;
  GtkWidget *button_area, *action_area;
} GtkFileSelection;
typedef struct { GtkDialogClass parent_class; } GtkFileSelectionClass;
#define GTK_TYPE_FILE_SELECTION  (gtk_file_selection_get_type ())
#define GTK_FILE_SELECTION(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_FILE_SELECTION, GtkFileSelection))
#define GTK_IS_FILE_SELECTION(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_FILE_SELECTION))
GType        gtk_file_selection_get_type (void) G_GNUC_CONST;
GtkWidget   *gtk_file_selection_new (const gchar *title);
void         gtk_file_selection_set_filename (GtkFileSelection *filesel, const gchar *filename);
const gchar *gtk_file_selection_get_filename (GtkFileSelection *filesel);
gchar      **gtk_file_selection_get_selections (GtkFileSelection *filesel);
void         gtk_file_selection_set_select_multiple (GtkFileSelection *filesel, gboolean select_multiple);
void         gtk_file_selection_complete (GtkFileSelection *filesel, const gchar *pattern);
void         gtk_file_selection_show_fileop_buttons (GtkFileSelection *filesel);
void         gtk_file_selection_hide_fileop_buttons (GtkFileSelection *filesel);
void         gtk_file_chooser_set_extra_widget (GtkFileChooser *chooser, GtkWidget *extra_widget);
GtkWidget   *gtk_file_chooser_get_extra_widget (GtkFileChooser *chooser);

/* ---------- GtkFontSelectionDialog (shown as the Qt font dialog) ---------- */
typedef struct _GtkFontSelectionDialog {
  GtkDialog parent_instance;
  GtkWidget *fontsel, *main_vbox, *action_area;
  GtkWidget *ok_button, *apply_button, *cancel_button;
} GtkFontSelectionDialog;
typedef struct { GtkDialogClass parent_class; } GtkFontSelectionDialogClass;
#define GTK_TYPE_FONT_SELECTION_DIALOG  (gtk_font_selection_dialog_get_type ())
#define GTK_FONT_SELECTION_DIALOG(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_FONT_SELECTION_DIALOG, GtkFontSelectionDialog))
#define GTK_IS_FONT_SELECTION_DIALOG(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_FONT_SELECTION_DIALOG))
GType      gtk_font_selection_dialog_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_font_selection_dialog_new (const gchar *title);
gchar     *gtk_font_selection_dialog_get_font_name (GtkFontSelectionDialog *fsd);
gboolean   gtk_font_selection_dialog_set_font_name (GtkFontSelectionDialog *fsd, const gchar *fontname);
void       gtk_font_selection_dialog_set_preview_text (GtkFontSelectionDialog *fsd, const gchar *text);
const gchar *gtk_font_selection_dialog_get_preview_text (GtkFontSelectionDialog *fsd);
GtkWidget *gtk_font_selection_dialog_get_font_selection (GtkFontSelectionDialog *fsd);
GtkWidget *gtk_font_selection_dialog_get_ok_button (GtkFontSelectionDialog *fsd);
GtkWidget *gtk_font_selection_dialog_get_cancel_button (GtkFontSelectionDialog *fsd);

/* ---------- GtkFontSelection (GTK 2): the font chooser as a widget ---------- */
typedef struct _GtkFontSelection { GtkVBox parent_instance; } GtkFontSelection;
typedef struct { GtkVBoxClass parent_class; } GtkFontSelectionClass;
#define GTK_TYPE_FONT_SELECTION  (gtk_font_selection_get_type ())
#define GTK_FONT_SELECTION(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_FONT_SELECTION, GtkFontSelection))
#define GTK_IS_FONT_SELECTION(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_FONT_SELECTION))
GType        gtk_font_selection_get_type (void) G_GNUC_CONST;
GtkWidget   *gtk_font_selection_new (void);
gchar       *gtk_font_selection_get_font_name (GtkFontSelection *fontsel);
gboolean     gtk_font_selection_set_font_name (GtkFontSelection *fontsel, const gchar *fontname);
const gchar *gtk_font_selection_get_preview_text (GtkFontSelection *fontsel);
void         gtk_font_selection_set_preview_text (GtkFontSelection *fontsel, const gchar *text);
gint         gtk_font_selection_get_size (GtkFontSelection *fontsel);

/* ---------- misc GTK 2 calls ---------- */
void           gtk_button_box_set_child_secondary (GtkButtonBox *widget, GtkWidget *child, gboolean is_secondary);
gboolean       gtk_button_box_get_child_secondary (GtkButtonBox *widget, GtkWidget *child);
GtkAdjustment *gtk_scrolled_window_get_hadjustment (GtkScrolledWindow *scrolled_window);
GtkAdjustment *gtk_scrolled_window_get_vadjustment (GtkScrolledWindow *scrolled_window);
void           gtk_scrolled_window_set_hadjustment (GtkScrolledWindow *scrolled_window, GtkAdjustment *hadjustment);
void           gtk_scrolled_window_set_vadjustment (GtkScrolledWindow *scrolled_window, GtkAdjustment *vadjustment);

/* GtkScrollable: GtkTreeView, GtkTextView, GtkLayout, GtkViewport */
typedef struct _GtkScrollable GtkScrollable;
typedef struct { GTypeInterface base_iface; gboolean (*get_border) (GtkScrollable *scrollable, GtkBorder *border); } GtkScrollableInterface;
typedef enum { GTK_SCROLL_MINIMUM, GTK_SCROLL_NATURAL } GtkScrollablePolicy;
GType          gtk_scrollable_get_type (void);
GType          gtkqt_scrollable_type (void);
#define GTK_TYPE_SCROLLABLE (gtkqt_scrollable_type ())
#define GTK_SCROLLABLE(o) (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SCROLLABLE, GtkScrollable))
#define GTK_IS_SCROLLABLE(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SCROLLABLE))
GtkAdjustment *gtk_scrollable_get_hadjustment (GtkScrollable *scrollable);
GtkAdjustment *gtk_scrollable_get_vadjustment (GtkScrollable *scrollable);
void           gtk_scrollable_set_hadjustment (GtkScrollable *scrollable, GtkAdjustment *hadjustment);
void           gtk_scrollable_set_vadjustment (GtkScrollable *scrollable, GtkAdjustment *vadjustment);
GtkScrollablePolicy gtk_scrollable_get_hscroll_policy (GtkScrollable *scrollable);
struct _GtkBindingSet;
gboolean   gtk_binding_set_activate (struct _GtkBindingSet *binding_set, guint keyval, GdkModifierType modifiers, GObject *object);
GtkIconInfo *gtk_icon_theme_lookup_icon_for_scale (GtkIconTheme *icon_theme, const gchar *icon_name, gint size, gint scale,
                                                   GtkIconLookupFlags flags);
gboolean   gtk_icon_info_is_symbolic (GtkIconInfo *icon_info);
GdkPixbuf *gtk_icon_info_load_symbolic_for_context (GtkIconInfo *icon_info, GtkStyleContext *context, gboolean *was_symbolic, GError **error);
void       gtk_window_set_attached_to (GtkWindow *window, GtkWidget *attach_widget);
GtkWidget *gtk_window_get_attached_to (GtkWindow *window);
gboolean   gtk_cairo_should_draw_window (cairo_t *cr, GdkWindow *window);
void       gtk_cairo_transform_to_window (cairo_t *cr, GtkWidget *widget, GdkWindow *window);
GdkRGBA   *gdk_rgba_copy (const GdkRGBA *rgba);
void       gdk_rgba_free (GdkRGBA *rgba);
gboolean   gdk_rgba_equal (gconstpointer p1, gconstpointer p2);
guint      gdk_rgba_hash (gconstpointer p);
gboolean   gdk_cairo_get_clip_rectangle (cairo_t *cr, GdkRectangle *rect);
cairo_surface_t *gdk_cairo_surface_create_from_pixbuf (const GdkPixbuf *pixbuf, int scale, GdkWindow *for_window);
gboolean   gdk_event_get_scroll_deltas (const GdkEvent *event, gdouble *delta_x, gdouble *delta_y);
gboolean   gdk_event_get_scroll_direction (const GdkEvent *event, GdkScrollDirection *direction);
guint      gdk_threads_add_idle_full (gint priority, GSourceFunc function, gpointer data, GDestroyNotify notify);
guint      gdk_threads_add_timeout_full (gint priority, guint interval, GSourceFunc function, gpointer data, GDestroyNotify notify);
guint      gtk_label_get_mnemonic_keyval (GtkLabel *label);
GtkSizeRequestMode gtk_widget_get_request_mode (GtkWidget *widget);
void       gtk_widget_get_preferred_width (GtkWidget *widget, gint *minimum_width, gint *natural_width);
void       gtk_widget_get_preferred_height (GtkWidget *widget, gint *minimum_height, gint *natural_height);
void       gtk_widget_get_preferred_height_for_width (GtkWidget *widget, gint width, gint *minimum_height, gint *natural_height);
void       gtk_widget_get_preferred_width_for_height (GtkWidget *widget, gint height, gint *minimum_width, gint *natural_width);
GtkScrollablePolicy gtk_scrollable_get_vscroll_policy (GtkScrollable *scrollable);
void           gtk_scrollable_set_hscroll_policy (GtkScrollable *scrollable, GtkScrollablePolicy policy);
void           gtk_scrollable_set_vscroll_policy (GtkScrollable *scrollable, GtkScrollablePolicy policy);
gboolean       gtk_scrollable_get_border (GtkScrollable *scrollable, GtkBorder *border);
void           gtk_viewport_set_shadow_type (GtkViewport *viewport, GtkShadowType type);

/* ---------- accelerator queries (keyboard shortcuts in tooltips ...) ---------- */
typedef struct { guint accel_key; GdkModifierType accel_mods; guint accel_flags : 16; } GtkAccelKey;
typedef gboolean (*GtkAccelGroupFindFunc) (GtkAccelKey *key, GClosure *closure, gpointer data);
GtkAccelKey   *gtk_accel_group_find (GtkAccelGroup *accel_group, GtkAccelGroupFindFunc find_func, gpointer data);
GtkAccelGroup *gtk_accel_group_from_accel_closure (GClosure *closure);
GList         *gtk_widget_list_accel_closures (GtkWidget *widget);
void           gtk_accelerator_set_default_mod_mask (GdkModifierType default_mod_mask);
GdkModifierType gtk_accelerator_get_default_mod_mask (void);

/* ---------- key snoopers (GTK 2): see every key event first ---------- */
typedef gint (*GtkKeySnoopFunc) (GtkWidget *grab_widget, GdkEventKey *event, gpointer func_data);
guint gtk_key_snooper_install (GtkKeySnoopFunc snooper, gpointer func_data);
void  gtk_key_snooper_remove (guint snooper_handler_id);

/* ---------- GtkBuildable: the id an object had in the builder file ---------- */
typedef struct _GtkBuildable GtkBuildable;
/* GtkWidget implements it; a program's class may override what GtkBuilder
 * asks it (children it adds itself, internal children) */
typedef struct _GtkBuildableIface {
  GTypeInterface g_iface;
  void      (*set_name)               (GtkBuildable *buildable, const gchar *name);
  const gchar *(*get_name)            (GtkBuildable *buildable);
  void      (*add_child)              (GtkBuildable *buildable, struct _GtkBuilder *builder, GObject *child, const gchar *type);
  void      (*set_buildable_property) (GtkBuildable *buildable, struct _GtkBuilder *builder, const gchar *name, const GValue *value);
  GObject  *(*construct_child)        (GtkBuildable *buildable, struct _GtkBuilder *builder, const gchar *name);
  gboolean  (*custom_tag_start)       (GtkBuildable *buildable, struct _GtkBuilder *builder, GObject *child, const gchar *tagname,
                                       GMarkupParser *parser, gpointer *data);
  void      (*custom_tag_end)         (GtkBuildable *buildable, struct _GtkBuilder *builder, GObject *child, const gchar *tagname, gpointer *data);
  void      (*custom_finished)        (GtkBuildable *buildable, struct _GtkBuilder *builder, GObject *child, const gchar *tagname, gpointer data);
  void      (*parser_finished)        (GtkBuildable *buildable, struct _GtkBuilder *builder);
  GObject  *(*get_internal_child)     (GtkBuildable *buildable, struct _GtkBuilder *builder, const gchar *childname);
} GtkBuildableIface;
typedef GtkBuildableIface GtkBuildableInterface;
GType        gtk_buildable_get_type (void) G_GNUC_CONST;
#define GTK_TYPE_BUILDABLE (gtk_buildable_get_type ())
#define GTK_BUILDABLE(o) (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_BUILDABLE, GtkBuildable))
#define GTK_IS_BUILDABLE(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_BUILDABLE))
#define GTK_BUILDABLE_GET_IFACE(o) (G_TYPE_INSTANCE_GET_INTERFACE ((o), GTK_TYPE_BUILDABLE, GtkBuildableIface))
void         gtk_buildable_set_name (GtkBuildable *buildable, const gchar *name);
const gchar *gtk_buildable_get_name (GtkBuildable *buildable);
void         gtk_buildable_add_child (GtkBuildable *buildable, struct _GtkBuilder *builder, GObject *child, const gchar *type);
GObject     *gtk_buildable_get_internal_child (GtkBuildable *buildable, struct _GtkBuilder *builder, const gchar *childname);
void         gtk_buildable_set_buildable_property (GtkBuildable *buildable, struct _GtkBuilder *builder, const gchar *name, const GValue *value);

void      gtk_widget_get_pointer (GtkWidget *widget, gint *x, gint *y);
void      gtk_widget_get_child_requisition (GtkWidget *widget, GtkRequisition *requisition);
void      gtk_check_menu_item_toggled (GtkCheckMenuItem *check_menu_item);

/* GTK 3.0-3.16 per-widget colours and fonts (the GTK 2 modify_* calls) */
void       gtk_widget_override_font (GtkWidget *widget, const PangoFontDescription *font_desc);
void       gtk_widget_override_color (GtkWidget *widget, GtkStateFlags state, const GdkRGBA *color);
void       gtk_widget_override_background_color (GtkWidget *widget, GtkStateFlags state, const GdkRGBA *color);
GdkDevice *gtk_get_current_event_device (void);
guint32    gtk_get_current_event_time (void);
gboolean   gtk_show_uri_on_window (GtkWindow *parent, const char *uri, guint32 timestamp, GError **error);
void       gtk_window_set_urgency_hint (GtkWindow *window, gboolean setting);
gboolean   gtk_window_get_urgency_hint (GtkWindow *window);
void       gtk_drag_dest_add_uri_targets (GtkWidget *widget);
void       gtk_drag_dest_add_text_targets (GtkWidget *widget);
void       gtk_drag_dest_add_image_targets (GtkWidget *widget);
gboolean   gtk_file_chooser_add_shortcut_folder (GtkFileChooser *chooser, const char *folder, GError **error);
gboolean   gtk_file_chooser_remove_shortcut_folder (GtkFileChooser *chooser, const char *folder, GError **error);
void       gtk_style_context_get_color (GtkStyleContext *context, GtkStateFlags state, GdkRGBA *color);
void       gtk_style_context_get_background_color (GtkStyleContext *context, GtkStateFlags state, GdkRGBA *color);
GtkClipboard *gtk_clipboard_get_for_display (GdkDisplay *display, GdkAtom selection);
/* GTK 3 style class names (CSS classes) */
#define GTK_STYLE_CLASS_CELL "cell"
#define GTK_STYLE_CLASS_ENTRY "entry"
#define GTK_STYLE_CLASS_BUTTON "button"
#define GTK_STYLE_CLASS_LABEL "label"
#define GTK_STYLE_CLASS_TOOLBAR "toolbar"
#define GTK_STYLE_CLASS_PRIMARY_TOOLBAR "primary-toolbar"
#define GTK_STYLE_CLASS_INLINE_TOOLBAR "inline-toolbar"
#define GTK_STYLE_CLASS_MENU "menu"
#define GTK_STYLE_CLASS_MENUBAR "menubar"
#define GTK_STYLE_CLASS_MENUITEM "menuitem"
#define GTK_STYLE_CLASS_TITLEBAR "titlebar"
#define GTK_STYLE_CLASS_TITLE "title"
#define GTK_STYLE_CLASS_SUBTITLE "subtitle"
#define GTK_STYLE_CLASS_DIM_LABEL "dim-label"
#define GTK_STYLE_CLASS_SIDEBAR "sidebar"
#define GTK_STYLE_CLASS_VIEW "view"
#define GTK_STYLE_CLASS_FRAME "frame"
#define GTK_STYLE_CLASS_FLAT "flat"
#define GTK_STYLE_CLASS_LINKED "linked"
#define GTK_STYLE_CLASS_SUGGESTED_ACTION "suggested-action"
#define GTK_STYLE_CLASS_DESTRUCTIVE_ACTION "destructive-action"
#define GTK_STYLE_CLASS_ERROR "error"
#define GTK_STYLE_CLASS_WARNING "warning"
#define GTK_STYLE_CLASS_INFO "info"
#define GTK_STYLE_CLASS_QUESTION "question"
#define GTK_STYLE_CLASS_MONOSPACE "monospace"
#define GTK_STYLE_CLASS_BACKGROUND "background"
#define GTK_STYLE_CLASS_SEPARATOR "separator"
#define GTK_STYLE_CLASS_HORIZONTAL "horizontal"
#define GTK_STYLE_CLASS_VERTICAL "vertical"
#define GTK_STYLE_CLASS_TOP "top"
#define GTK_STYLE_CLASS_BOTTOM "bottom"
#define GTK_STYLE_CLASS_LEFT "left"
#define GTK_STYLE_CLASS_RIGHT "right"
#define GTK_STYLE_CLASS_LIST "list"
#define GTK_STYLE_CLASS_LIST_ROW "list-row"
#define GTK_STYLE_CLASS_TOOLTIP "tooltip"
#define GTK_STYLE_CLASS_POPUP "popup"
#define GTK_STYLE_CLASS_SCROLLBAR "scrollbar"
#define GTK_STYLE_CLASS_PROGRESSBAR "progressbar"
#define GTK_STYLE_CLASS_SPINNER "spinner"
#define GTK_STYLE_CLASS_EXPANDER "expander"
#define GTK_STYLE_CLASS_NOTEBOOK "notebook"
#define GTK_STYLE_CLASS_HEADER "header"
#define GTK_STYLE_CLASS_RUBBERBAND "rubberband"
#define GTK_STYLE_CLASS_IMAGE "image"
#define GTK_STYLE_CLASS_CHECK "check"
#define GTK_STYLE_CLASS_RADIO "radio"
#define GTK_STYLE_CLASS_ACCELERATOR "accelerator"
#define GTK_STYLE_CLASS_OSD "osd"
#define GTK_STYLE_CLASS_DND "dnd"
#define GTK_STYLE_CLASS_NEEDS_ATTENTION "needs-attention"
#define GTK_STYLE_CLASS_READ_ONLY "read-only"
#define GTK_STYLE_CLASS_DEFAULT "default"
#define GTK_STYLE_CLASS_SCALE "scale"
#define GTK_STYLE_CLASS_TROUGH "trough"
#define GTK_STYLE_CLASS_SLIDER "slider"
#define GTK_STYLE_CLASS_PANE_SEPARATOR "pane-separator"
#define GTK_STYLE_CLASS_HIGHLIGHT "highlight"
#define GTK_STYLE_CLASS_GRIP "grip"
#define GTK_STYLE_CLASS_MARK "mark"
#define GTK_STYLE_CLASS_ARROW "arrow"
#define GTK_STYLE_CLASS_CALENDAR "calendar"
#define GTK_STYLE_CLASS_DOCK "dock"
/* a widget's events from tablet tools (pen, eraser): GDK_EXTENSION_EVENTS_ALL */
void       gtk_widget_set_extension_events (GtkWidget *widget, GdkExtensionMode mode);
GdkExtensionMode gtk_widget_get_extension_events (GtkWidget *widget);

/* odds and ends of the GTK 2 API */
typedef struct _GtkTooltips GtkTooltips;
gint       gdk_screen_get_width_mm (GdkScreen *screen);
gint       gdk_screen_get_height_mm (GdkScreen *screen);
void       gdk_threads_set_lock_functions (GCallback enter_fn, GCallback leave_fn);
void       gdk_window_set_type_hint (GdkWindow *window, GdkWindowTypeHint hint);
void       gtk_combo_set_case_sensitive (GtkCombo *combo, gboolean val);
void       gtk_container_set_reallocate_redraws (GtkContainer *container, gboolean needs_redraws);
void       gtk_drag_set_icon_default (GdkDragContext *context);
GtkWidget *gtk_get_event_widget (GdkEvent *event);
GtkWidget *gtk_image_new_from_pixmap (GdkPixmap *pixmap, GdkBitmap *mask);
void       gtk_image_set_from_pixmap (GtkImage *image, GdkPixmap *pixmap, GdkBitmap *mask);
void       gtk_menu_insert (GtkMenu *menu, GtkWidget *child, gint position);
GtkWidget *gtk_radio_menu_item_new_with_mnemonic_from_widget (GtkRadioMenuItem *group, const gchar *label);
GtkWidget *gtk_radio_menu_item_new_with_label_from_widget (GtkRadioMenuItem *group, const gchar *label);
GtkWidget *gtk_radio_menu_item_new_from_widget (GtkRadioMenuItem *group);
GtkIconSet *gtk_style_lookup_icon_set (GtkStyle *style, const gchar *stock_id);
void       gtk_tool_item_set_homogeneous (GtkToolItem *tool_item, gboolean homogeneous);
void       gtk_tool_item_set_tooltip (GtkToolItem *tool_item, GtkTooltips *tooltips, const gchar *tip_text, const gchar *tip_private);
void       gtk_toolbar_set_orientation (GtkToolbar *toolbar, GtkOrientation orientation);
gboolean   gtk_window_propagate_key_event (GtkWindow *window, GdkEventKey *event);
void       gtk_window_set_opacity (GtkWindow *window, gdouble opacity);
gdouble    gtk_window_get_opacity (GtkWindow *window);
void       gtk_window_set_skip_taskbar_hint (GtkWindow *window, gboolean setting);
void       gtk_window_set_skip_pager_hint (GtkWindow *window, gboolean setting);

/* GtkAccelMap: accelerators by path ("<Main>/File/Quit"), saved and loaded
 * in GTK's file format; menu items with the path follow changes */
typedef void (*GtkAccelMapForeach) (gpointer data, const gchar *accel_path, guint accel_key, GdkModifierType accel_mods, gboolean changed);
void     gtk_accel_map_add_entry (const gchar *accel_path, guint accel_key, GdkModifierType accel_mods);
gboolean gtk_accel_map_lookup_entry (const gchar *accel_path, GtkAccelKey *key);
gboolean gtk_accel_map_change_entry (const gchar *accel_path, guint accel_key, GdkModifierType accel_mods, gboolean replace);
void     gtk_accel_map_load (const gchar *file_name);
void     gtk_accel_map_save (const gchar *file_name);
void     gtk_accel_map_foreach (gpointer data, GtkAccelMapForeach foreach_func);
void     gtk_accel_map_lock_path (const gchar *accel_path);
void     gtk_accel_map_foreach_unfiltered (gpointer data, GtkAccelMapForeach foreach_func);
void     gtk_accel_map_add_filter (const gchar *filter_pattern);   /* paths kept out of save and foreach */
typedef struct _GtkAccelMap GtkAccelMap;
#define GTK_TYPE_ACCEL_MAP   (gtk_accel_map_get_type ())
#define GTK_ACCEL_MAP(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_ACCEL_MAP, GtkAccelMap))
#define GTK_IS_ACCEL_MAP(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_ACCEL_MAP))
GType        gtk_accel_map_get_type (void) G_GNUC_CONST;
GtkAccelMap *gtk_accel_map_get (void);   /* "changed" (detailed by path) */
void     gtk_accel_map_unlock_path (const gchar *accel_path);
void     gtk_widget_set_accel_path (GtkWidget *widget, const gchar *accel_path, GtkAccelGroup *accel_group);

/* GtkRecentManager: recently used files in $XDG_DATA_HOME/recently-used.xbel,
 * shared with other desktop programs */
typedef struct _GtkRecentManager GtkRecentManager;
typedef struct _GtkRecentInfo GtkRecentInfo;
typedef struct {
  gchar *display_name;
  gchar *description;
  gchar *mime_type;
  gchar *app_name;
  gchar *app_exec;
  gchar **groups;
  gboolean is_private;
} GtkRecentData;
typedef enum { GTK_RECENT_MANAGER_ERROR_NOT_FOUND, GTK_RECENT_MANAGER_ERROR_INVALID_URI, GTK_RECENT_MANAGER_ERROR_INVALID_ENCODING,
               GTK_RECENT_MANAGER_ERROR_NOT_REGISTERED, GTK_RECENT_MANAGER_ERROR_READ, GTK_RECENT_MANAGER_ERROR_WRITE,
               GTK_RECENT_MANAGER_ERROR_UNKNOWN } GtkRecentManagerError;
#define GTK_RECENT_MANAGER_ERROR   (gtk_recent_manager_error_quark ())
#define GTK_TYPE_RECENT_MANAGER    (gtk_recent_manager_get_type ())
#define GTK_RECENT_MANAGER(o)      (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_RECENT_MANAGER, GtkRecentManager))
#define GTK_IS_RECENT_MANAGER(o)   (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_RECENT_MANAGER))
#define GTK_TYPE_RECENT_INFO       (gtk_recent_info_get_type ())
GQuark            gtk_recent_manager_error_quark (void);
GType             gtk_recent_manager_get_type (void) G_GNUC_CONST;
GType             gtk_recent_info_get_type (void) G_GNUC_CONST;
GtkRecentManager *gtk_recent_manager_new (void);
GtkRecentManager *gtk_recent_manager_get_default (void);
gboolean          gtk_recent_manager_add_item (GtkRecentManager *manager, const gchar *uri);
gboolean          gtk_recent_manager_add_full (GtkRecentManager *manager, const gchar *uri, const GtkRecentData *recent_data);
gboolean          gtk_recent_manager_remove_item (GtkRecentManager *manager, const gchar *uri, GError **error);
GtkRecentInfo    *gtk_recent_manager_lookup_item (GtkRecentManager *manager, const gchar *uri, GError **error);
gboolean          gtk_recent_manager_has_item (GtkRecentManager *manager, const gchar *uri);
gboolean          gtk_recent_manager_move_item (GtkRecentManager *manager, const gchar *uri, const gchar *new_uri, GError **error);
GList            *gtk_recent_manager_get_items (GtkRecentManager *manager);
gint              gtk_recent_manager_purge_items (GtkRecentManager *manager, GError **error);
GtkRecentInfo    *gtk_recent_info_ref (GtkRecentInfo *info);
void              gtk_recent_info_unref (GtkRecentInfo *info);
const gchar      *gtk_recent_info_get_uri (GtkRecentInfo *info);
const gchar      *gtk_recent_info_get_display_name (GtkRecentInfo *info);
const gchar      *gtk_recent_info_get_description (GtkRecentInfo *info);
const gchar      *gtk_recent_info_get_mime_type (GtkRecentInfo *info);
#if GTKQT_API_VERSION >= 4
GDateTime *gtkqt_recent_info_get_added_dt (GtkRecentInfo *info);
GDateTime *gtkqt_recent_info_get_modified_dt (GtkRecentInfo *info);
GDateTime *gtkqt_recent_info_get_visited_dt (GtkRecentInfo *info);
#define gtk_recent_info_get_added    gtkqt_recent_info_get_added_dt
#define gtk_recent_info_get_modified gtkqt_recent_info_get_modified_dt
#define gtk_recent_info_get_visited  gtkqt_recent_info_get_visited_dt
#else
time_t            gtk_recent_info_get_added (GtkRecentInfo *info);
time_t            gtk_recent_info_get_modified (GtkRecentInfo *info);
time_t            gtk_recent_info_get_visited (GtkRecentInfo *info);
gboolean          gtk_recent_info_get_application_info (GtkRecentInfo *info, const gchar *app_name, const gchar **app_exec,
                                                        guint *count, time_t *time_);
#endif
gboolean          gtk_recent_info_get_private_hint (GtkRecentInfo *info);
gchar           **gtk_recent_info_get_applications (GtkRecentInfo *info, gsize *length);
gchar            *gtk_recent_info_last_application (GtkRecentInfo *info);
gboolean          gtk_recent_info_has_application (GtkRecentInfo *info, const gchar *app_name);
gchar           **gtk_recent_info_get_groups (GtkRecentInfo *info, gsize *length);
gboolean          gtk_recent_info_has_group (GtkRecentInfo *info, const gchar *group_name);
GIcon            *gtk_recent_info_get_gicon (GtkRecentInfo *info);
gchar            *gtk_recent_info_get_short_name (GtkRecentInfo *info);
gchar            *gtk_recent_info_get_uri_display (GtkRecentInfo *info);
gint              gtk_recent_info_get_age (GtkRecentInfo *info);
gboolean          gtk_recent_info_is_local (GtkRecentInfo *info);
gboolean          gtk_recent_info_exists (GtkRecentInfo *info);
gboolean          gtk_recent_info_match (GtkRecentInfo *info_a, GtkRecentInfo *info_b);
GAppInfo         *gtk_recent_info_create_app_info (GtkRecentInfo *info, const gchar *app_name, GError **error);

/* GtkRecentFilter and the GtkRecentChooser interface, with its widget,
 * dialog and menu: lists of the recent manager's items */
typedef struct _GtkRecentFilter GtkRecentFilter;
typedef enum {
  GTK_RECENT_FILTER_URI = 1 << 0, GTK_RECENT_FILTER_DISPLAY_NAME = 1 << 1, GTK_RECENT_FILTER_MIME_TYPE = 1 << 2,
  GTK_RECENT_FILTER_APPLICATION = 1 << 3, GTK_RECENT_FILTER_GROUP = 1 << 4, GTK_RECENT_FILTER_AGE = 1 << 5
} GtkRecentFilterFlags;
typedef struct {
  GtkRecentFilterFlags contains;
  const gchar *uri;
  const gchar *display_name;
  const gchar *mime_type;
  const gchar **applications;
  const gchar **groups;
  gint age;
} GtkRecentFilterInfo;
typedef gboolean (*GtkRecentFilterFunc) (const GtkRecentFilterInfo *filter_info, gpointer user_data);
#define GTK_TYPE_RECENT_FILTER    (gtk_recent_filter_get_type ())
#define GTK_RECENT_FILTER(o)      (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_RECENT_FILTER, GtkRecentFilter))
#define GTK_IS_RECENT_FILTER(o)   (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_RECENT_FILTER))
GType             gtk_recent_filter_get_type (void) G_GNUC_CONST;
GtkRecentFilter  *gtk_recent_filter_new (void);
void              gtk_recent_filter_set_name (GtkRecentFilter *filter, const gchar *name);
const gchar      *gtk_recent_filter_get_name (GtkRecentFilter *filter);
void              gtk_recent_filter_add_mime_type (GtkRecentFilter *filter, const gchar *mime_type);
void              gtk_recent_filter_add_pattern (GtkRecentFilter *filter, const gchar *pattern);
void              gtk_recent_filter_add_pixbuf_formats (GtkRecentFilter *filter);
void              gtk_recent_filter_add_application (GtkRecentFilter *filter, const gchar *application);
void              gtk_recent_filter_add_group (GtkRecentFilter *filter, const gchar *group);
void              gtk_recent_filter_add_age (GtkRecentFilter *filter, gint days);
void              gtk_recent_filter_add_custom (GtkRecentFilter *filter, GtkRecentFilterFlags needed, GtkRecentFilterFunc func,
                                                gpointer data, GDestroyNotify data_destroy);
GtkRecentFilterFlags gtk_recent_filter_get_needed (GtkRecentFilter *filter);
gboolean          gtk_recent_filter_filter (GtkRecentFilter *filter, const GtkRecentFilterInfo *filter_info);

typedef struct _GtkRecentChooser GtkRecentChooser;
typedef struct { GTypeInterface base_iface; } GtkRecentChooserIface;
typedef enum { GTK_RECENT_SORT_NONE, GTK_RECENT_SORT_MRU, GTK_RECENT_SORT_LRU, GTK_RECENT_SORT_CUSTOM } GtkRecentSortType;
typedef gint (*GtkRecentSortFunc) (GtkRecentInfo *a, GtkRecentInfo *b, gpointer data);
typedef enum { GTK_RECENT_CHOOSER_ERROR_NOT_FOUND, GTK_RECENT_CHOOSER_ERROR_INVALID_URI } GtkRecentChooserError;
#define GTK_RECENT_CHOOSER_ERROR  (gtk_recent_chooser_error_quark ())
#define GTK_TYPE_RECENT_CHOOSER   (gtk_recent_chooser_get_type ())
#define GTK_RECENT_CHOOSER(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_RECENT_CHOOSER, GtkRecentChooser))
#define GTK_IS_RECENT_CHOOSER(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_RECENT_CHOOSER))
GQuark            gtk_recent_chooser_error_quark (void);
GType             gtk_recent_chooser_get_type (void) G_GNUC_CONST;
void              gtk_recent_chooser_set_show_private (GtkRecentChooser *chooser, gboolean show_private);
gboolean          gtk_recent_chooser_get_show_private (GtkRecentChooser *chooser);
void              gtk_recent_chooser_set_show_not_found (GtkRecentChooser *chooser, gboolean show_not_found);
gboolean          gtk_recent_chooser_get_show_not_found (GtkRecentChooser *chooser);
void              gtk_recent_chooser_set_select_multiple (GtkRecentChooser *chooser, gboolean select_multiple);
gboolean          gtk_recent_chooser_get_select_multiple (GtkRecentChooser *chooser);
void              gtk_recent_chooser_set_limit (GtkRecentChooser *chooser, gint limit);
gint              gtk_recent_chooser_get_limit (GtkRecentChooser *chooser);
void              gtk_recent_chooser_set_local_only (GtkRecentChooser *chooser, gboolean local_only);
gboolean          gtk_recent_chooser_get_local_only (GtkRecentChooser *chooser);
void              gtk_recent_chooser_set_show_tips (GtkRecentChooser *chooser, gboolean show_tips);
gboolean          gtk_recent_chooser_get_show_tips (GtkRecentChooser *chooser);
void              gtk_recent_chooser_set_show_icons (GtkRecentChooser *chooser, gboolean show_icons);
gboolean          gtk_recent_chooser_get_show_icons (GtkRecentChooser *chooser);
void              gtk_recent_chooser_set_sort_type (GtkRecentChooser *chooser, GtkRecentSortType sort_type);
GtkRecentSortType gtk_recent_chooser_get_sort_type (GtkRecentChooser *chooser);
void              gtk_recent_chooser_set_sort_func (GtkRecentChooser *chooser, GtkRecentSortFunc sort_func, gpointer sort_data,
                                                    GDestroyNotify data_destroy);
gboolean          gtk_recent_chooser_set_current_uri (GtkRecentChooser *chooser, const gchar *uri, GError **error);
gchar            *gtk_recent_chooser_get_current_uri (GtkRecentChooser *chooser);
GtkRecentInfo    *gtk_recent_chooser_get_current_item (GtkRecentChooser *chooser);
gboolean          gtk_recent_chooser_select_uri (GtkRecentChooser *chooser, const gchar *uri, GError **error);
void              gtk_recent_chooser_unselect_uri (GtkRecentChooser *chooser, const gchar *uri);
void              gtk_recent_chooser_select_all (GtkRecentChooser *chooser);
void              gtk_recent_chooser_unselect_all (GtkRecentChooser *chooser);
GList            *gtk_recent_chooser_get_items (GtkRecentChooser *chooser);
gchar           **gtk_recent_chooser_get_uris (GtkRecentChooser *chooser, gsize *length);
void              gtk_recent_chooser_add_filter (GtkRecentChooser *chooser, GtkRecentFilter *filter);
void              gtk_recent_chooser_remove_filter (GtkRecentChooser *chooser, GtkRecentFilter *filter);
GSList           *gtk_recent_chooser_list_filters (GtkRecentChooser *chooser);
void              gtk_recent_chooser_set_filter (GtkRecentChooser *chooser, GtkRecentFilter *filter);
GtkRecentFilter  *gtk_recent_chooser_get_filter (GtkRecentChooser *chooser);

GTKQT_SIMPLE_TYPE (GtkRecentChooserWidget, GtkVBox)
GTKQT_SIMPLE_TYPE (GtkRecentChooserDialog, GtkDialog)
GTKQT_SIMPLE_TYPE (GtkRecentChooserMenu, GtkMenu)
#define GTK_TYPE_RECENT_CHOOSER_WIDGET (gtk_recent_chooser_widget_get_type ())
#define GTK_TYPE_RECENT_CHOOSER_DIALOG (gtk_recent_chooser_dialog_get_type ())
#define GTK_TYPE_RECENT_CHOOSER_MENU   (gtk_recent_chooser_menu_get_type ())
#define GTK_RECENT_CHOOSER_WIDGET(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_RECENT_CHOOSER_WIDGET, GtkRecentChooserWidget))
#define GTK_RECENT_CHOOSER_DIALOG(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_RECENT_CHOOSER_DIALOG, GtkRecentChooserDialog))
#define GTK_RECENT_CHOOSER_MENU(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_RECENT_CHOOSER_MENU, GtkRecentChooserMenu))
GType             gtk_recent_chooser_widget_get_type (void) G_GNUC_CONST;
GType             gtk_recent_chooser_dialog_get_type (void) G_GNUC_CONST;
GType             gtk_recent_chooser_menu_get_type (void) G_GNUC_CONST;
GtkWidget        *gtk_recent_chooser_widget_new (void);
GtkWidget        *gtk_recent_chooser_widget_new_for_manager (GtkRecentManager *manager);
GtkWidget        *gtk_recent_chooser_dialog_new (const gchar *title, GtkWindow *parent, const gchar *first_button_text, ...);
GtkWidget        *gtk_recent_chooser_dialog_new_for_manager (const gchar *title, GtkWindow *parent, GtkRecentManager *manager,
                                                             const gchar *first_button_text, ...);
GtkWidget        *gtk_recent_chooser_menu_new (void);
GtkWidget        *gtk_recent_chooser_menu_new_for_manager (GtkRecentManager *manager);
gboolean          gtk_recent_chooser_menu_get_show_numbers (GtkRecentChooserMenu *menu);
void              gtk_recent_chooser_menu_set_show_numbers (GtkRecentChooserMenu *menu, gboolean show_numbers);

/* GtkStatusIcon: a QSystemTrayIcon */
typedef struct _GtkStatusIcon { GObject parent_instance; gpointer priv; } GtkStatusIcon;
typedef struct _GtkStatusIconClass { GObjectClass parent_class; } GtkStatusIconClass;
#define GTK_TYPE_STATUS_ICON    (gtk_status_icon_get_type ())
#define GTK_STATUS_ICON(o)      (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_STATUS_ICON, GtkStatusIcon))
#define GTK_IS_STATUS_ICON(o)   (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_STATUS_ICON))
GType          gtk_status_icon_get_type (void) G_GNUC_CONST;
GtkStatusIcon *gtk_status_icon_new (void);
GtkStatusIcon *gtk_status_icon_new_from_pixbuf (GdkPixbuf *pixbuf);
GtkStatusIcon *gtk_status_icon_new_from_file (const gchar *filename);
GtkStatusIcon *gtk_status_icon_new_from_stock (const gchar *stock_id);
GtkStatusIcon *gtk_status_icon_new_from_icon_name (const gchar *icon_name);
void      gtk_status_icon_set_from_pixbuf (GtkStatusIcon *status_icon, GdkPixbuf *pixbuf);
void      gtk_status_icon_set_from_file (GtkStatusIcon *status_icon, const gchar *filename);
void      gtk_status_icon_set_from_stock (GtkStatusIcon *status_icon, const gchar *stock_id);
void      gtk_status_icon_set_from_icon_name (GtkStatusIcon *status_icon, const gchar *icon_name);
void      gtk_status_icon_set_tooltip (GtkStatusIcon *status_icon, const gchar *tooltip_text);
void      gtk_status_icon_set_tooltip_text (GtkStatusIcon *status_icon, const gchar *text);
void      gtk_status_icon_set_title (GtkStatusIcon *status_icon, const gchar *title);
void      gtk_status_icon_set_visible (GtkStatusIcon *status_icon, gboolean visible);
gboolean  gtk_status_icon_get_visible (GtkStatusIcon *status_icon);
void      gtk_status_icon_set_blinking (GtkStatusIcon *status_icon, gboolean blinking);
gboolean  gtk_status_icon_get_blinking (GtkStatusIcon *status_icon);
gboolean  gtk_status_icon_is_embedded (GtkStatusIcon *status_icon);
gint      gtk_status_icon_get_size (GtkStatusIcon *status_icon);
gboolean  gtk_status_icon_get_geometry (GtkStatusIcon *status_icon, GdkScreen **screen, GdkRectangle *area, GtkOrientation *orientation);
GdkScreen *gtk_status_icon_get_screen (GtkStatusIcon *status_icon);
void      gtk_status_icon_set_screen (GtkStatusIcon *status_icon, GdkScreen *screen);
void      gtk_status_icon_set_has_tooltip (GtkStatusIcon *status_icon, gboolean has_tooltip);
gboolean  gtk_status_icon_get_has_tooltip (GtkStatusIcon *status_icon);
void      gtk_status_icon_set_tooltip_markup (GtkStatusIcon *status_icon, const gchar *markup);
gchar    *gtk_status_icon_get_tooltip_text (GtkStatusIcon *status_icon);
GdkPixbuf *gtk_status_icon_get_pixbuf (GtkStatusIcon *status_icon);
void      gtk_status_icon_position_menu (GtkMenu *menu, gint *x, gint *y, gboolean *push_in, gpointer user_data);

/* Key bindings (GtkBindingSet): a key press the widget's handlers leave
 * alone emits the bound action signal, per class and its parents */
typedef struct _GtkBindingSet {
  gchar *set_name;
  gint priority;
  gpointer gtkqt_priv;
} GtkBindingSet;
GtkBindingSet *gtk_binding_set_new (const gchar *set_name);
GtkBindingSet *gtk_binding_set_by_class (gpointer object_class);
GtkBindingSet *gtk_binding_set_find (const gchar *set_name);
void     gtk_binding_entry_add_signal (GtkBindingSet *binding_set, guint keyval, GdkModifierType modifiers,
                                       const gchar *signal_name, guint n_args, ...);
void     gtk_binding_entry_add_signall (GtkBindingSet *binding_set, guint keyval, GdkModifierType modifiers,
                                        const gchar *signal_name, GSList *binding_args);
void     gtk_binding_entry_remove (GtkBindingSet *binding_set, guint keyval, GdkModifierType modifiers);
void     gtk_binding_entry_skip (GtkBindingSet *binding_set, guint keyval, GdkModifierType modifiers);
void     gtk_binding_entry_clear (GtkBindingSet *binding_set, guint keyval, GdkModifierType modifiers);
gboolean gtk_bindings_activate (GObject *object, guint keyval, GdkModifierType modifiers);
gboolean gtk_bindings_activate_event (GObject *object, GdkEventKey *event);
typedef enum { GTK_PATH_WIDGET, GTK_PATH_WIDGET_CLASS, GTK_PATH_CLASS } GtkPathType;
typedef enum {
  GTK_PATH_PRIO_LOWEST = 0, GTK_PATH_PRIO_GTK = 4, GTK_PATH_PRIO_APPLICATION = 8,
  GTK_PATH_PRIO_THEME = 10, GTK_PATH_PRIO_RC = 12, GTK_PATH_PRIO_HIGHEST = 15
} GtkPathPriorityType;
#define GTK_PATH_PRIO_MASK 0x0f
void     gtk_binding_set_add_path (GtkBindingSet *binding_set, GtkPathType path_type, const gchar *path_pattern,
                                   GtkPathPriorityType priority);
/* identifiers in binding arguments: names of enum values ("words") */
GType    gtk_identifier_get_type (void) G_GNUC_CONST;
#define GTK_TYPE_IDENTIFIER (gtk_identifier_get_type ())
typedef struct _GtkBindingArg {
  GType arg_type;
  union { glong long_data; gdouble double_data; gchar *string_data; } d;
} GtkBindingArg;

/* ---------- more of GTK 2.24 (GIMP 2.10's calls) ---------- */
/* icon sources: what an icon set is made of */
GType          gtk_icon_source_get_type (void) G_GNUC_CONST;
#define GTK_TYPE_ICON_SOURCE (gtk_icon_source_get_type ())
GtkIconSource *gtk_icon_source_new (void);
GtkIconSource *gtk_icon_source_copy (const GtkIconSource *source);
void           gtk_icon_source_free (GtkIconSource *source);
void           gtk_icon_source_set_filename (GtkIconSource *source, const gchar *filename);
void           gtk_icon_source_set_icon_name (GtkIconSource *source, const gchar *icon_name);
void           gtk_icon_source_set_pixbuf (GtkIconSource *source, GdkPixbuf *pixbuf);
const gchar   *gtk_icon_source_get_filename (const GtkIconSource *source);
const gchar   *gtk_icon_source_get_icon_name (const GtkIconSource *source);
GdkPixbuf     *gtk_icon_source_get_pixbuf (const GtkIconSource *source);
void           gtk_icon_source_set_direction (GtkIconSource *source, GtkTextDirection direction);
void           gtk_icon_source_set_state (GtkIconSource *source, GtkStateType state);
void           gtk_icon_source_set_size (GtkIconSource *source, GtkIconSize size);
GtkTextDirection gtk_icon_source_get_direction (const GtkIconSource *source);
GtkStateType   gtk_icon_source_get_state (const GtkIconSource *source);
GtkIconSize    gtk_icon_source_get_size (const GtkIconSource *source);
void           gtk_icon_source_set_direction_wildcarded (GtkIconSource *source, gboolean setting);
void           gtk_icon_source_set_state_wildcarded (GtkIconSource *source, gboolean setting);
void           gtk_icon_source_set_size_wildcarded (GtkIconSource *source, gboolean setting);
gboolean       gtk_icon_source_get_direction_wildcarded (const GtkIconSource *source);
gboolean       gtk_icon_source_get_state_wildcarded (const GtkIconSource *source);
gboolean       gtk_icon_source_get_size_wildcarded (const GtkIconSource *source);
void           gtk_icon_set_add_source (GtkIconSet *icon_set, const GtkIconSource *source);
GtkIconSet    *gtk_icon_set_copy (GtkIconSet *icon_set);
void           gtk_icon_set_get_sizes (GtkIconSet *icon_set, GtkIconSize **sizes, gint *n_sizes);
GdkPixbuf     *gtk_icon_set_render_icon (GtkIconSet *icon_set, GtkStyle *style, GtkTextDirection direction, GtkStateType state,
                                         GtkIconSize size, GtkWidget *widget, const gchar *detail);
GdkPixbuf     *gtk_widget_render_icon (GtkWidget *widget, const gchar *stock_id, GtkIconSize size, const gchar *detail);
GdkPixbuf     *gtk_widget_render_icon_pixbuf (GtkWidget *widget, const gchar *stock_id, GtkIconSize size);
void           gtk_paint_arrow (GtkStyle *style, GdkWindow *window, GtkStateType state_type, GtkShadowType shadow_type,
                                const GdkRectangle *area, GtkWidget *widget, const gchar *detail, GtkArrowType arrow_type,
                                gboolean fill, gint x, gint y, gint width, gint height);
void           gtk_paint_focus (GtkStyle *style, GdkWindow *window, GtkStateType state_type, const GdkRectangle *area,
                                GtkWidget *widget, const gchar *detail, gint x, gint y, gint width, gint height);

/* widgets */
void       gtk_widget_map (GtkWidget *widget);
void       gtk_widget_unmap (GtkWidget *widget);
void       gtk_widget_push_composite_child (void);
void       gtk_widget_pop_composite_child (void);
void       gtk_widget_set_composite_name (GtkWidget *widget, const gchar *name);
gchar     *gtk_widget_get_composite_name (GtkWidget *widget);
void       gtk_widget_get_requisition (GtkWidget *widget, GtkRequisition *requisition);
GdkWindow *gtk_widget_get_root_window (GtkWidget *widget);
void       gtk_widget_reset_rc_styles (GtkWidget *widget);
void       gtk_widget_set_colormap (GtkWidget *widget, GdkColormap *colormap);
void       gtk_widget_style_attach (GtkWidget *widget);
void       gtk_container_set_focus_chain (GtkContainer *container, GList *focusable_widgets);
gboolean   gtk_container_get_focus_chain (GtkContainer *container, GList **focusable_widgets);
void       gtk_container_unset_focus_chain (GtkContainer *container);
void       gtk_container_propagate_expose (GtkContainer *container, GtkWidget *child, GdkEventExpose *event);
void       gtk_alignment_get_padding (GtkAlignment *alignment, guint *padding_top, guint *padding_bottom,
                                      guint *padding_left, guint *padding_right);
void       gtk_misc_get_padding (GtkMisc *misc, gint *xpad, gint *ypad);
GtkReliefStyle gtk_button_get_relief (GtkButton *button);
gint       gtk_dialog_get_response_for_widget (GtkDialog *dialog, GtkWidget *widget);
GdkWindow *gtk_entry_get_text_window (GtkEntry *entry);
void       gtk_entry_set_icon_from_pixbuf (GtkEntry *entry, GtkEntryIconPosition icon_pos, GdkPixbuf *pixbuf);
void       gtk_icon_view_set_orientation (GtkIconView *icon_view, GtkOrientation orientation);
GtkOrientation gtk_icon_view_get_orientation (GtkIconView *icon_view);
void       gtk_menu_reorder_child (GtkMenu *menu, GtkWidget *child, gint position);
void       gtk_menu_shell_deactivate (GtkMenuShell *menu_shell);
void       gtk_menu_shell_set_take_focus (GtkMenuShell *menu_shell, gboolean take_focus);
gboolean   gtk_menu_shell_get_take_focus (GtkMenuShell *menu_shell);
void       gtk_range_set_min_slider_size (GtkRange *range, gboolean min_size);
gint       gtk_range_get_min_slider_size (GtkRange *range);
gboolean   gtk_show_uri (GdkScreen *screen, const gchar *uri, guint32 timestamp, GError **error);
gboolean   gtk_window_parse_geometry (GtkWindow *window, const gchar *geometry);
void       gtk_window_reshow_with_initial_size (GtkWindow *window);
void       gtk_accel_group_lock (GtkAccelGroup *accel_group);
void       gtk_accel_group_unlock (GtkAccelGroup *accel_group);
gboolean   gtk_accel_group_get_is_locked (GtkAccelGroup *accel_group);
#define GTK_CONTAINER_WARN_INVALID_CHILD_PROPERTY_ID(object, property_id, pspec) \
  G_OBJECT_WARN_INVALID_PSPEC ((object), "child property id", (property_id), (pspec))

/* GDK 2: the display and screen */
GdkDevice  *gdk_display_get_core_pointer (GdkDisplay *display);
GList      *gdk_display_list_devices (GdkDisplay *display);
void        gdk_display_get_pointer (GdkDisplay *display, GdkScreen **screen, gint *x, gint *y, GdkModifierType *mask);
GdkWindow  *gdk_display_get_window_at_pointer (GdkDisplay *display, gint *win_x, gint *win_y);
void        gdk_display_pointer_ungrab (GdkDisplay *display, guint32 time_);
void        gdk_display_keyboard_ungrab (GdkDisplay *display, guint32 time_);
void        gdk_display_warp_pointer (GdkDisplay *display, GdkScreen *screen, gint x, gint y);
GdkColormap *gdk_screen_get_rgb_colormap (GdkScreen *screen);
GdkColormap *gdk_screen_get_rgba_colormap (GdkScreen *screen);
gboolean    gdk_screen_get_setting (GdkScreen *screen, const gchar *name, GValue *value);
void        gdk_window_get_root_coords (GdkWindow *window, gint x, gint y, gint *root_x, gint *root_y);
GdkPixmap  *gdk_offscreen_window_get_pixmap (GdkWindow *window);
GdkRegion  *gdk_pango_layout_get_clip_region (PangoLayout *layout, gint x_origin, gint y_origin,
                                              const gint *index_ranges, gint n_ranges);

/* GTK 4 clipboard: GdkClipboard (on QClipboard), GdkContentProvider and
 * GdkContentFormats; contents are text, URIs (GFile, GdkFileList is a
 * GSList of GFile), or bytes under any MIME type */
typedef struct _GdkContentFormats GdkContentFormats;
typedef struct _GdkContentFormatsBuilder GdkContentFormatsBuilder;
typedef struct _GdkContentProvider GdkContentProvider;
typedef struct _GdkContentProviderClass GdkContentProviderClass;
struct _GdkContentProvider { GObject parent; };
struct _GdkContentProviderClass {
  GObjectClass parent_class;
  void (*content_changed) (GdkContentProvider *provider);
  void (*attach_clipboard) (GdkContentProvider *provider, gpointer clipboard);
  void (*detach_clipboard) (GdkContentProvider *provider, gpointer clipboard);
  GdkContentFormats *(*ref_formats) (GdkContentProvider *provider);
  GdkContentFormats *(*ref_storable_formats) (GdkContentProvider *provider);
  void (*write_mime_type_async) (GdkContentProvider *provider, const char *mime_type, GOutputStream *stream,
                                 int io_priority, GCancellable *cancellable, GAsyncReadyCallback callback, gpointer user_data);
  gboolean (*write_mime_type_finish) (GdkContentProvider *provider, GAsyncResult *result, GError **error);
  gboolean (*get_value) (GdkContentProvider *provider, GValue *value, GError **error);
  gpointer padding[8];
};
typedef struct _GdkClipboard GdkClipboard;
#define GDK_TYPE_CLIPBOARD          (gdk_clipboard_get_type ())
#define GDK_CLIPBOARD(o)            (G_TYPE_CHECK_INSTANCE_CAST ((o), GDK_TYPE_CLIPBOARD, GdkClipboard))
#define GDK_IS_CLIPBOARD(o)         (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_CLIPBOARD))
#define GDK_TYPE_CONTENT_PROVIDER   (gdk_content_provider_get_type ())
#define GDK_CONTENT_PROVIDER(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GDK_TYPE_CONTENT_PROVIDER, GdkContentProvider))
#define GDK_IS_CONTENT_PROVIDER(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_CONTENT_PROVIDER))
#define GDK_CONTENT_PROVIDER_GET_CLASS(o) (G_TYPE_INSTANCE_GET_CLASS ((o), GDK_TYPE_CONTENT_PROVIDER, GdkContentProviderClass))
#define GDK_TYPE_CONTENT_FORMATS    (gdk_content_formats_get_type ())
#define GDK_TYPE_FILE_LIST          (gdk_file_list_get_type ())
typedef struct _GdkFileList GdkFileList;
GType               gdk_clipboard_get_type (void) G_GNUC_CONST;
GType               gdk_content_provider_get_type (void) G_GNUC_CONST;
GType               gdk_content_formats_get_type (void) G_GNUC_CONST;
GType               gdk_file_list_get_type (void) G_GNUC_CONST;
GdkContentFormats  *gdk_content_formats_new (const char **mime_types, guint n_mime_types);
GdkContentFormats  *gdk_content_formats_new_for_gtype (GType type);
GdkContentFormats  *gdk_content_formats_ref (GdkContentFormats *formats);
void                gdk_content_formats_unref (GdkContentFormats *formats);
const char * const *gdk_content_formats_get_mime_types (GdkContentFormats *formats, gsize *n_mime_types);
const GType        *gdk_content_formats_get_gtypes (GdkContentFormats *formats, gsize *n_gtypes);
gboolean            gdk_content_formats_contain_mime_type (GdkContentFormats *formats, const char *mime_type);
gboolean            gdk_content_formats_contain_gtype (GdkContentFormats *formats, GType type);
gboolean            gdk_content_formats_match (GdkContentFormats *first, GdkContentFormats *second);
const char         *gdk_content_formats_match_mime_type (GdkContentFormats *first, GdkContentFormats *second);
GdkContentFormats  *gdk_content_formats_union (GdkContentFormats *first, GdkContentFormats *second);
char               *gdk_content_formats_to_string (GdkContentFormats *formats);
gboolean            gdk_content_formats_is_empty (GdkContentFormats *formats);
GdkContentFormatsBuilder *gdk_content_formats_builder_new (void);
void                gdk_content_formats_builder_add_mime_type (GdkContentFormatsBuilder *builder, const char *mime_type);
void                gdk_content_formats_builder_add_gtype (GdkContentFormatsBuilder *builder, GType type);
void                gdk_content_formats_builder_add_formats (GdkContentFormatsBuilder *builder, GdkContentFormats *formats);
GdkContentFormats  *gdk_content_formats_builder_free_to_formats (GdkContentFormatsBuilder *builder);
GdkContentFormats  *gdk_content_formats_builder_to_formats (GdkContentFormatsBuilder *builder);
void                gdk_content_formats_builder_unref (GdkContentFormatsBuilder *builder);
GdkContentProvider *gdk_content_provider_new_for_value (const GValue *value);
GdkContentProvider *gdk_content_provider_new_typed (GType type, ...);
GdkContentProvider *gdk_content_provider_new_for_bytes (const char *mime_type, GBytes *bytes);
GdkContentProvider *gdk_content_provider_new_union (GdkContentProvider **providers, gsize n_providers);
GdkContentFormats  *gdk_content_provider_ref_formats (GdkContentProvider *provider);
GdkContentFormats  *gdk_content_provider_ref_storable_formats (GdkContentProvider *provider);
void                gdk_content_provider_content_changed (GdkContentProvider *provider);
gboolean            gdk_content_provider_get_value (GdkContentProvider *provider, GValue *value, GError **error);
void                gdk_content_provider_write_mime_type_async (GdkContentProvider *provider, const char *mime_type,
                                                                GOutputStream *stream, int io_priority, GCancellable *cancellable,
                                                                GAsyncReadyCallback callback, gpointer user_data);
gboolean            gdk_content_provider_write_mime_type_finish (GdkContentProvider *provider, GAsyncResult *result, GError **error);
GdkFileList        *gdk_file_list_new_from_list (GSList *files);
GdkFileList        *gdk_file_list_new_from_array (GFile **files, gsize n_files);
GSList             *gdk_file_list_get_files (GdkFileList *file_list);
GdkClipboard       *gdk_display_get_clipboard (GdkDisplay *display);
GdkClipboard       *gdk_display_get_primary_clipboard (GdkDisplay *display);
GdkClipboard       *gtkqt_widget_get_clipboard4 (GtkWidget *widget);
GdkClipboard       *gtkqt_widget_get_primary_clipboard4 (GtkWidget *widget);
#if GTKQT_API_VERSION >= 4
#define gtk_widget_get_clipboard(w)          gtkqt_widget_get_clipboard4 (GTK_WIDGET (w))
#define gtk_widget_get_primary_clipboard(w)  gtkqt_widget_get_primary_clipboard4 (GTK_WIDGET (w))
#endif
GdkDisplay         *gdk_clipboard_get_display (GdkClipboard *clipboard);
GdkContentFormats  *gdk_clipboard_get_formats (GdkClipboard *clipboard);
gboolean            gdk_clipboard_is_local (GdkClipboard *clipboard);
GdkContentProvider *gdk_clipboard_get_content (GdkClipboard *clipboard);
gboolean            gdk_clipboard_set_content (GdkClipboard *clipboard, GdkContentProvider *provider);
void                gdk_clipboard_set (GdkClipboard *clipboard, GType type, ...);
void                gdk_clipboard_set_value (GdkClipboard *clipboard, const GValue *value);
void                gdk_clipboard_set_text (GdkClipboard *clipboard, const char *text);
void                gdk_clipboard_store_async (GdkClipboard *clipboard, int io_priority, GCancellable *cancellable,
                                               GAsyncReadyCallback callback, gpointer user_data);
gboolean            gdk_clipboard_store_finish (GdkClipboard *clipboard, GAsyncResult *result, GError **error);
void                gdk_clipboard_read_async (GdkClipboard *clipboard, const char **mime_types, int io_priority,
                                              GCancellable *cancellable, GAsyncReadyCallback callback, gpointer user_data);
GInputStream       *gdk_clipboard_read_finish (GdkClipboard *clipboard, GAsyncResult *result, const char **out_mime_type, GError **error);
void                gdk_clipboard_read_value_async (GdkClipboard *clipboard, GType type, int io_priority,
                                                    GCancellable *cancellable, GAsyncReadyCallback callback, gpointer user_data);
const GValue       *gdk_clipboard_read_value_finish (GdkClipboard *clipboard, GAsyncResult *result, GError **error);
void                gdk_clipboard_read_text_async (GdkClipboard *clipboard, GCancellable *cancellable,
                                                   GAsyncReadyCallback callback, gpointer user_data);
char               *gdk_clipboard_read_text_finish (GdkClipboard *clipboard, GAsyncResult *result, GError **error);

/* GTK 4 drag and drop: GtkDragSource, GtkDropTarget, GdkDrag, GdkDrop */
typedef struct _GdkDrag GdkDrag;
typedef struct _GdkDrop GdkDrop;
typedef struct _GdkPaintable GdkPaintable;
typedef GtkEventController GtkDragSource;
typedef GtkEventController GtkDropTarget;
typedef enum { GDK_DRAG_CANCEL_NO_TARGET, GDK_DRAG_CANCEL_USER_CANCELLED, GDK_DRAG_CANCEL_ERROR } GdkDragCancelReason;
#define GDK_TYPE_DRAG_ACTION     (gdk_drag_action_get_type ())
#define GDK_TYPE_DRAG            (gdk_drag_get_type ())
#define GDK_DRAG(o)              (G_TYPE_CHECK_INSTANCE_CAST ((o), GDK_TYPE_DRAG, GdkDrag))
#define GDK_IS_DRAG(o)           (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_DRAG))
#define GDK_TYPE_DROP            (gdk_drop_get_type ())
#define GDK_DROP(o)              (G_TYPE_CHECK_INSTANCE_CAST ((o), GDK_TYPE_DROP, GdkDrop))
#define GDK_IS_DROP(o)           (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_DROP))
#define GTK_TYPE_DRAG_SOURCE     (gtk_drag_source_get_type ())
#define GTK_DRAG_SOURCE(o)       (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_DRAG_SOURCE, GtkDragSource))
#define GTK_IS_DRAG_SOURCE(o)    (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_DRAG_SOURCE))
#define GTK_TYPE_DROP_TARGET     (gtk_drop_target_get_type ())
#define GTK_DROP_TARGET(o)       (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_DROP_TARGET, GtkDropTarget))
#define GTK_IS_DROP_TARGET(o)    (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_DROP_TARGET))
GType               gdk_drag_action_get_type (void) G_GNUC_CONST;
GType               gdk_drag_get_type (void) G_GNUC_CONST;
GType               gdk_drop_get_type (void) G_GNUC_CONST;
GType               gtk_drag_source_get_type (void) G_GNUC_CONST;
GType               gtk_drop_target_get_type (void) G_GNUC_CONST;
GtkDragSource      *gtk_drag_source_new (void);
void                gtk_drag_source_set_content (GtkDragSource *source, GdkContentProvider *content);
GdkContentProvider *gtk_drag_source_get_content (GtkDragSource *source);
void                gtk_drag_source_set_actions (GtkDragSource *source, GdkDragAction actions);
GdkDragAction       gtk_drag_source_get_actions (GtkDragSource *source);
void                gtk_drag_source_set_icon (GtkDragSource *source, GdkPaintable *paintable, int hot_x, int hot_y);
void                gtk_drag_source_drag_cancel (GtkDragSource *source);
GdkDrag            *gtk_drag_source_get_drag (GtkDragSource *source);
GtkDropTarget      *gtk_drop_target_new (GType type, GdkDragAction actions);
void                gtk_drop_target_set_gtypes (GtkDropTarget *self, GType *types, gsize n_types);
const GType        *gtk_drop_target_get_gtypes (GtkDropTarget *self, gsize *n_types);
GdkContentFormats  *gtk_drop_target_get_formats (GtkDropTarget *self);
void                gtk_drop_target_set_actions (GtkDropTarget *self, GdkDragAction actions);
GdkDragAction       gtk_drop_target_get_actions (GtkDropTarget *self);
void                gtk_drop_target_set_preload (GtkDropTarget *self, gboolean preload);
gboolean            gtk_drop_target_get_preload (GtkDropTarget *self);
GdkDrop            *gtk_drop_target_get_current_drop (GtkDropTarget *self);
GdkDrop            *gtk_drop_target_get_drop (GtkDropTarget *self);
const GValue       *gtk_drop_target_get_value (GtkDropTarget *self);
void                gtk_drop_target_reject (GtkDropTarget *self);
GdkContentProvider *gdk_drag_get_content (GdkDrag *drag);
GdkDragAction       gdk_drag_get_actions (GdkDrag *drag);
GdkDragAction       gdk_drag_get_selected_action (GdkDrag *drag);
GdkContentFormats  *gdk_drag_get_formats (GdkDrag *drag);
GdkDisplay         *gdk_drag_get_display (GdkDrag *drag);
GdkDevice          *gdk_drag_get_device (GdkDrag *drag);
void                gdk_drag_drop_done (GdkDrag *drag, gboolean success);
void                gdk_drag_set_hotspot (GdkDrag *drag, int hot_x, int hot_y);
GdkContentFormats  *gdk_drop_get_formats (GdkDrop *self);
GdkDragAction       gdk_drop_get_actions (GdkDrop *self);
GdkDrag            *gdk_drop_get_drag (GdkDrop *self);
GdkDisplay         *gdk_drop_get_display (GdkDrop *self);
GdkDevice          *gdk_drop_get_device (GdkDrop *self);
void                gdk_drop_status (GdkDrop *self, GdkDragAction actions, GdkDragAction preferred);
void                gdk_drop_finish (GdkDrop *self, GdkDragAction action);
void                gdk_drop_read_value_async (GdkDrop *self, GType type, int io_priority, GCancellable *cancellable,
                                               GAsyncReadyCallback callback, gpointer user_data);
const GValue       *gdk_drop_read_value_finish (GdkDrop *self, GAsyncResult *result, GError **error);
void                gdk_drop_read_async (GdkDrop *self, const char **mime_types, int io_priority, GCancellable *cancellable,
                                         GAsyncReadyCallback callback, gpointer user_data);
GInputStream       *gdk_drop_read_finish (GdkDrop *self, GAsyncResult *result, const char **out_mime_type, GError **error);

G_END_DECLS

#endif
