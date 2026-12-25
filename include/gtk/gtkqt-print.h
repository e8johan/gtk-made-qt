/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * Printing (GTK 2.10+): GtkPrintOperation on QPrinter / QPrintDialog /
 * QPrintPreviewDialog. Pages are drawn with cairo, as in GTK.
 */
#ifndef GTKQT_PRINT_H
#define GTKQT_PRINT_H

#include <gtk/gtkqt-dialogs.h>

G_BEGIN_DECLS

typedef enum { GTK_UNIT_NONE, GTK_UNIT_POINTS, GTK_UNIT_INCH, GTK_UNIT_MM } GtkUnit;
#define GTK_UNIT_PIXEL GTK_UNIT_NONE
typedef enum { GTK_PAGE_ORIENTATION_PORTRAIT, GTK_PAGE_ORIENTATION_LANDSCAPE,
               GTK_PAGE_ORIENTATION_REVERSE_PORTRAIT, GTK_PAGE_ORIENTATION_REVERSE_LANDSCAPE } GtkPageOrientation;
typedef enum { GTK_PRINT_OPERATION_ACTION_PRINT_DIALOG, GTK_PRINT_OPERATION_ACTION_PRINT,
               GTK_PRINT_OPERATION_ACTION_PREVIEW, GTK_PRINT_OPERATION_ACTION_EXPORT } GtkPrintOperationAction;
typedef enum { GTK_PRINT_OPERATION_RESULT_ERROR, GTK_PRINT_OPERATION_RESULT_APPLY,
               GTK_PRINT_OPERATION_RESULT_CANCEL, GTK_PRINT_OPERATION_RESULT_IN_PROGRESS } GtkPrintOperationResult;
typedef enum { GTK_PRINT_STATUS_INITIAL, GTK_PRINT_STATUS_PREPARING, GTK_PRINT_STATUS_GENERATING_DATA,
               GTK_PRINT_STATUS_SENDING_DATA, GTK_PRINT_STATUS_PENDING, GTK_PRINT_STATUS_PENDING_ISSUE,
               GTK_PRINT_STATUS_PRINTING, GTK_PRINT_STATUS_FINISHED, GTK_PRINT_STATUS_FINISHED_ABORTED } GtkPrintStatus;
#define GTK_PRINT_ERROR gtk_print_error_quark ()
typedef enum { GTK_PRINT_ERROR_GENERAL, GTK_PRINT_ERROR_INTERNAL_ERROR, GTK_PRINT_ERROR_NOMEM, GTK_PRINT_ERROR_INVALID_FILE } GtkPrintError;
GQuark gtk_print_error_quark (void);

typedef struct _GtkPrintOperation GtkPrintOperation;
typedef struct _GtkPrintOperationPreview GtkPrintOperationPreview;
typedef struct _GtkPrintContext GtkPrintContext;
typedef struct _GtkPrintSettings GtkPrintSettings;
typedef struct _GtkPageSetup GtkPageSetup;
typedef struct _GtkPaperSize GtkPaperSize;

#define GTK_TYPE_PRINT_OPERATION  (gtk_print_operation_get_type ())
#define GTK_PRINT_OPERATION(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_PRINT_OPERATION, GtkPrintOperation))
#define GTK_IS_PRINT_OPERATION(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_PRINT_OPERATION))
#define GTK_TYPE_PRINT_CONTEXT    (gtk_print_context_get_type ())
#define GTK_IS_PRINT_CONTEXT(o)   (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_PRINT_CONTEXT))
#define GTK_TYPE_PRINT_SETTINGS   (gtk_print_settings_get_type ())
#define GTK_PRINT_SETTINGS(o)     ((GtkPrintSettings *) (o))
#define GTK_TYPE_PAGE_SETUP       (gtk_page_setup_get_type ())
#define GTK_PAGE_SETUP(o)         ((GtkPageSetup *) (o))
#define GTK_IS_PAGE_SETUP(o)      (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_PAGE_SETUP))
#define GTK_PRINT_OPERATION_CLASS(k)     (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_PRINT_OPERATION, GtkPrintOperationClass))
#define GTK_PRINT_OPERATION_GET_CLASS(o) (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_PRINT_OPERATION, GtkPrintOperationClass))
/* public so programs can subclass it (GTK 3's layout) */
struct _GtkPrintOperation { GObject parent_instance; gpointer priv; };
typedef struct _GtkPrintOperationClass {
  GObjectClass parent_class;
  void      (*done)                 (GtkPrintOperation *operation, GtkPrintOperationResult result);
  void      (*begin_print)          (GtkPrintOperation *operation, GtkPrintContext *context);
  gboolean  (*paginate)             (GtkPrintOperation *operation, GtkPrintContext *context);
  void      (*request_page_setup)   (GtkPrintOperation *operation, GtkPrintContext *context, gint page_nr, GtkPageSetup *setup);
  void      (*draw_page)            (GtkPrintOperation *operation, GtkPrintContext *context, gint page_nr);
  void      (*end_print)            (GtkPrintOperation *operation, GtkPrintContext *context);
  void      (*status_changed)       (GtkPrintOperation *operation);
  GtkWidget *(*create_custom_widget) (GtkPrintOperation *operation);
  void      (*custom_widget_apply)  (GtkPrintOperation *operation, GtkWidget *widget);
  gboolean  (*preview)              (GtkPrintOperation *operation, GtkPrintOperationPreview *preview, GtkPrintContext *context, GtkWindow *parent);
  void      (*update_custom_widget) (GtkPrintOperation *operation, GtkWidget *widget, GtkPageSetup *setup, GtkPrintSettings *settings);
  void (*_gtk_reserved[8]) (void);
} GtkPrintOperationClass;
GType gtk_print_operation_get_type (void) G_GNUC_CONST;
GType gtk_print_context_get_type (void) G_GNUC_CONST;
GType gtk_print_settings_get_type (void) G_GNUC_CONST;
GType gtk_page_setup_get_type (void) G_GNUC_CONST;

GtkPrintOperation *gtk_print_operation_new (void);
void   gtk_print_operation_set_default_page_setup (GtkPrintOperation *op, GtkPageSetup *default_page_setup);
GtkPageSetup *gtk_print_operation_get_default_page_setup (GtkPrintOperation *op);
void   gtk_print_operation_set_print_settings (GtkPrintOperation *op, GtkPrintSettings *print_settings);
GtkPrintSettings *gtk_print_operation_get_print_settings (GtkPrintOperation *op);
void   gtk_print_operation_set_job_name (GtkPrintOperation *op, const gchar *job_name);
void   gtk_print_operation_set_n_pages (GtkPrintOperation *op, gint n_pages);
void   gtk_print_operation_set_current_page (GtkPrintOperation *op, gint current_page);
void   gtk_print_operation_set_use_full_page (GtkPrintOperation *op, gboolean full_page);
void   gtk_print_operation_set_unit (GtkPrintOperation *op, GtkUnit unit);
void   gtk_print_operation_set_export_filename (GtkPrintOperation *op, const gchar *filename);
void   gtk_print_operation_set_show_progress (GtkPrintOperation *op, gboolean show_progress);
void   gtk_print_operation_set_allow_async (GtkPrintOperation *op, gboolean allow_async);
void   gtk_print_operation_set_embed_page_setup (GtkPrintOperation *op, gboolean embed);
gboolean gtk_print_operation_get_embed_page_setup (GtkPrintOperation *op);
GtkPrintOperationResult gtk_print_operation_run (GtkPrintOperation *op, GtkPrintOperationAction action,
                                                 GtkWindow *parent, GError **error);
void   gtk_print_operation_get_error (GtkPrintOperation *op, GError **error);
GtkPrintStatus gtk_print_operation_get_status (GtkPrintOperation *op);
gboolean gtk_print_operation_is_finished (GtkPrintOperation *op);
void   gtk_print_operation_cancel (GtkPrintOperation *op);
void   gtk_print_operation_set_custom_tab_label (GtkPrintOperation *op, const gchar *label);
void   gtk_print_operation_set_track_print_status (GtkPrintOperation *op, gboolean track_status);
void   gtk_print_operation_set_support_selection (GtkPrintOperation *op, gboolean support_selection);
void   gtk_print_operation_set_has_selection (GtkPrintOperation *op, gboolean has_selection);
gboolean gtk_print_operation_get_has_selection (GtkPrintOperation *op);
gboolean gtk_print_operation_get_support_selection (GtkPrintOperation *op);
const gchar *gtk_print_operation_get_status_string (GtkPrintOperation *op);
gint   gtk_print_operation_get_n_pages_to_print (GtkPrintOperation *op);

cairo_t      *gtk_print_context_get_cairo_context (GtkPrintContext *context);
GtkPageSetup *gtk_print_context_get_page_setup (GtkPrintContext *context);
gdouble       gtk_print_context_get_width (GtkPrintContext *context);
gdouble       gtk_print_context_get_height (GtkPrintContext *context);
gdouble       gtk_print_context_get_dpi_x (GtkPrintContext *context);
gdouble       gtk_print_context_get_dpi_y (GtkPrintContext *context);
PangoFontMap *gtk_print_context_get_pango_fontmap (GtkPrintContext *context);
PangoContext *gtk_print_context_create_pango_context (GtkPrintContext *context);
PangoLayout  *gtk_print_context_create_pango_layout (GtkPrintContext *context);
void          gtk_print_context_set_cairo_context (GtkPrintContext *context, cairo_t *cr, double dpi_x, double dpi_y);

GtkPrintSettings *gtk_print_settings_new (void);
/* GTK's key file format: [Print Settings], [Page Setup] */
GtkPrintSettings *gtk_print_settings_new_from_file (const gchar *file_name, GError **error);
gboolean          gtk_print_settings_to_file (GtkPrintSettings *settings, const gchar *file_name, GError **error);
GtkPrintSettings *gtk_print_settings_copy (GtkPrintSettings *other);
const gchar *gtk_print_settings_get (GtkPrintSettings *settings, const gchar *key);
void         gtk_print_settings_set (GtkPrintSettings *settings, const gchar *key, const gchar *value);
gboolean     gtk_print_settings_has_key (GtkPrintSettings *settings, const gchar *key);
void         gtk_print_settings_unset (GtkPrintSettings *settings, const gchar *key);
gboolean     gtk_print_settings_get_bool (GtkPrintSettings *settings, const gchar *key);
void         gtk_print_settings_set_bool (GtkPrintSettings *settings, const gchar *key, gboolean value);
gdouble      gtk_print_settings_get_double (GtkPrintSettings *settings, const gchar *key);
gdouble      gtk_print_settings_get_double_with_default (GtkPrintSettings *settings, const gchar *key, gdouble def);
void         gtk_print_settings_set_double (GtkPrintSettings *settings, const gchar *key, gdouble value);
gint         gtk_print_settings_get_int (GtkPrintSettings *settings, const gchar *key);
gint         gtk_print_settings_get_int_with_default (GtkPrintSettings *settings, const gchar *key, gint def);
void         gtk_print_settings_set_int (GtkPrintSettings *settings, const gchar *key, gint value);
typedef void (*GtkPrintSettingsFunc) (const gchar *key, const gchar *value, gpointer user_data);
void         gtk_print_settings_foreach (GtkPrintSettings *settings, GtkPrintSettingsFunc func, gpointer user_data);

GtkPageSetup *gtk_page_setup_new (void);
GtkPageSetup *gtk_page_setup_new_from_file (const gchar *file_name, GError **error);
gboolean      gtk_page_setup_to_file (GtkPageSetup *setup, const gchar *file_name, GError **error);
GtkPageSetup *gtk_page_setup_copy (GtkPageSetup *other);
void    gtk_page_setup_set_orientation (GtkPageSetup *setup, GtkPageOrientation orientation);
void    gtk_page_setup_to_key_file (GtkPageSetup *setup, GKeyFile *key_file, const gchar *group_name);
gboolean gtk_page_setup_load_key_file (GtkPageSetup *setup, GKeyFile *key_file, const gchar *group_name, GError **error);
GtkPageSetup *gtk_page_setup_new_from_key_file (GKeyFile *key_file, const gchar *group_name, GError **error);
GtkPageOrientation gtk_page_setup_get_orientation (GtkPageSetup *setup);
void    gtk_page_setup_set_top_margin (GtkPageSetup *setup, gdouble margin, GtkUnit unit);
void    gtk_page_setup_set_bottom_margin (GtkPageSetup *setup, gdouble margin, GtkUnit unit);
void    gtk_page_setup_set_left_margin (GtkPageSetup *setup, gdouble margin, GtkUnit unit);
void    gtk_page_setup_set_right_margin (GtkPageSetup *setup, gdouble margin, GtkUnit unit);
gdouble gtk_page_setup_get_top_margin (GtkPageSetup *setup, GtkUnit unit);
gdouble gtk_page_setup_get_bottom_margin (GtkPageSetup *setup, GtkUnit unit);
gdouble gtk_page_setup_get_left_margin (GtkPageSetup *setup, GtkUnit unit);
gdouble gtk_page_setup_get_right_margin (GtkPageSetup *setup, GtkUnit unit);
gdouble gtk_page_setup_get_paper_width (GtkPageSetup *setup, GtkUnit unit);
gdouble gtk_page_setup_get_paper_height (GtkPageSetup *setup, GtkUnit unit);
gdouble gtk_page_setup_get_page_width (GtkPageSetup *setup, GtkUnit unit);
gdouble gtk_page_setup_get_page_height (GtkPageSetup *setup, GtkUnit unit);
/* paper sizes by GTK's (PWG) names */
#define GTK_PAPER_NAME_A3 "iso_a3"
#define GTK_PAPER_NAME_A4 "iso_a4"
#define GTK_PAPER_NAME_A5 "iso_a5"
#define GTK_PAPER_NAME_B5 "iso_b5"
#define GTK_PAPER_NAME_LETTER "na_letter"
#define GTK_PAPER_NAME_EXECUTIVE "na_executive"
#define GTK_PAPER_NAME_LEGAL "na_legal"
#define GTK_TYPE_PAPER_SIZE (gtk_paper_size_get_type ())
GType         gtk_paper_size_get_type (void) G_GNUC_CONST;
GtkPaperSize *gtk_paper_size_new (const gchar *name);
GtkPaperSize *gtk_paper_size_new_custom (const gchar *name, const gchar *display_name, gdouble width, gdouble height, GtkUnit unit);
GtkPaperSize *gtk_paper_size_copy (GtkPaperSize *other);
void          gtk_paper_size_free (GtkPaperSize *size);
gboolean      gtk_paper_size_is_equal (GtkPaperSize *size1, GtkPaperSize *size2);
gboolean      gtk_paper_size_is_custom (GtkPaperSize *size);
const gchar  *gtk_paper_size_get_name (GtkPaperSize *size);
const gchar  *gtk_paper_size_get_display_name (GtkPaperSize *size);
const gchar  *gtk_paper_size_get_ppd_name (GtkPaperSize *size);
gdouble       gtk_paper_size_get_width (GtkPaperSize *size, GtkUnit unit);
gdouble       gtk_paper_size_get_height (GtkPaperSize *size, GtkUnit unit);
void          gtk_paper_size_set_size (GtkPaperSize *size, gdouble width, gdouble height, GtkUnit unit);
const gchar  *gtk_paper_size_get_default (void);
gdouble       gtk_paper_size_get_default_top_margin (GtkPaperSize *size, GtkUnit unit);
gdouble       gtk_paper_size_get_default_bottom_margin (GtkPaperSize *size, GtkUnit unit);
gdouble       gtk_paper_size_get_default_left_margin (GtkPaperSize *size, GtkUnit unit);
gdouble       gtk_paper_size_get_default_right_margin (GtkPaperSize *size, GtkUnit unit);
GList        *gtk_paper_size_get_paper_sizes (gboolean include_custom);
void          gtk_page_setup_set_paper_size (GtkPageSetup *setup, GtkPaperSize *size);
void          gtk_page_setup_set_paper_size_and_default_margins (GtkPageSetup *setup, GtkPaperSize *size);
GtkPaperSize *gtk_page_setup_get_paper_size (GtkPageSetup *setup);
GtkPageOrientation gtk_print_settings_get_orientation (GtkPrintSettings *settings);
void          gtk_print_settings_set_orientation (GtkPrintSettings *settings, GtkPageOrientation orientation);
GtkPaperSize *gtk_print_settings_get_paper_size (GtkPrintSettings *settings);
void          gtk_print_settings_set_paper_size (GtkPrintSettings *settings, GtkPaperSize *paper_size);
GtkPageSetup *gtk_print_run_page_setup_dialog (GtkWindow *parent, GtkPageSetup *page_setup, GtkPrintSettings *settings);

G_END_DECLS

#endif
