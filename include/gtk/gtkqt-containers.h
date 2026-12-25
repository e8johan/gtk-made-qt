/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * Layout containers.
 */
#ifndef GTKQT_CONTAINERS_H
#define GTKQT_CONTAINERS_H

#include <gtk/gtkqt-widget.h>

G_BEGIN_DECLS

/* Declares instance/class structs that add no public fields. */
#define GTKQT_SIMPLE_TYPE(TN, PN) \
  typedef struct _##TN { PN parent_instance; } TN; \
  typedef struct _##TN##Class { PN##Class parent_class; } TN##Class;


/* GtkItem (GTK 1/2): the parent of menu items and list items */
GTKQT_SIMPLE_TYPE (GtkItem, GtkBin)
#define GTK_TYPE_ITEM      (gtk_item_get_type ())
#define GTK_ITEM(o)        (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_ITEM, GtkItem))
#define GTK_IS_ITEM(o)     (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_ITEM))
GType gtk_item_get_type (void) G_GNUC_CONST;
void  gtk_item_select (GtkItem *item);
void  gtk_item_deselect (GtkItem *item);
void  gtk_item_toggle (GtkItem *item);

/* GtkBox (+ GTK 2/3 GtkHBox / GtkVBox). GTK 2's public fields are kept
 * current: children (GtkBoxChild, in packing order), spacing, homogeneous */
typedef struct _GtkBoxChild {
  GtkWidget *widget;
  guint16 padding;
  guint expand : 1;
  guint fill : 1;
  guint pack : 1;
  guint is_secondary : 1;
} GtkBoxChild;
typedef struct _GtkBox {
  GtkContainer parent_instance;
  GList *children;
  gint16 spacing;
  guint homogeneous : 1;
} GtkBox;
typedef struct _GtkBoxClass { GtkContainerClass parent_class; } GtkBoxClass;
GTKQT_SIMPLE_TYPE (GtkHBox, GtkBox)
GTKQT_SIMPLE_TYPE (GtkVBox, GtkBox)
#define GTK_TYPE_BOX    (gtk_box_get_type ())
#define GTK_BOX(o)      (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_BOX, GtkBox))
#define GTK_IS_BOX(o)   (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_BOX))
#define GTK_TYPE_HBOX   (gtk_hbox_get_type ())
#define GTK_HBOX(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_HBOX, GtkHBox))
#define GTK_TYPE_VBOX   (gtk_vbox_get_type ())
#define GTK_VBOX(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_VBOX, GtkVBox))
#define GTK_IS_VBOX(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_VBOX))
#define GTK_IS_HBOX(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_HBOX))
GType      gtk_box_get_type (void) G_GNUC_CONST;
GType      gtk_hbox_get_type (void) G_GNUC_CONST;
GType      gtk_vbox_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_box_new (GtkOrientation orientation, gint spacing);
GtkWidget *gtk_hbox_new (gboolean homogeneous, gint spacing);
GtkWidget *gtk_vbox_new (gboolean homogeneous, gint spacing);
void       gtk_box_pack_start (GtkBox *box, GtkWidget *child, gboolean expand, gboolean fill, guint padding);
void       gtk_box_pack_end (GtkBox *box, GtkWidget *child, gboolean expand, gboolean fill, guint padding);
void       gtk_box_pack_start_defaults (GtkBox *box, GtkWidget *widget);
void       gtk_box_pack_end_defaults (GtkBox *box, GtkWidget *widget);
void       gtk_box_append (GtkBox *box, GtkWidget *child);
void       gtk_box_prepend (GtkBox *box, GtkWidget *child);
void       gtk_box_remove (GtkBox *box, GtkWidget *child);
void       gtk_box_insert_child_after (GtkBox *box, GtkWidget *child, GtkWidget *sibling);
void       gtk_box_reorder_child (GtkBox *box, GtkWidget *child, gint position);
void       gtk_box_set_homogeneous (GtkBox *box, gboolean homogeneous);
void       gtk_box_set_center_widget (GtkBox *box, GtkWidget *widget);
GtkWidget *gtk_box_get_center_widget (GtkBox *box);
gboolean   gtk_box_get_homogeneous (GtkBox *box);
void       gtk_box_set_spacing (GtkBox *box, gint spacing);
gint       gtk_box_get_spacing (GtkBox *box);
void       gtk_box_set_child_packing (GtkBox *box, GtkWidget *child, gboolean expand, gboolean fill, guint padding, GtkPackType pack_type);
void       gtk_box_query_child_packing (GtkBox *box, GtkWidget *child, gboolean *expand, gboolean *fill, guint *padding, GtkPackType *pack_type);

/* GtkOrientable */
typedef struct _GtkOrientable GtkOrientable;
#define GTK_ORIENTABLE(o) ((GtkOrientable *) (o))
void           gtk_orientable_set_orientation (GtkOrientable *orientable, GtkOrientation orientation);
GtkOrientation gtk_orientable_get_orientation (GtkOrientable *orientable);

/* GtkButtonBox (GTK 2/3) */
GTKQT_SIMPLE_TYPE (GtkButtonBox, GtkBox)
#define GTK_TYPE_BUTTON_BOX (gtk_button_box_get_type ())
#define GTK_BUTTON_BOX(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_BUTTON_BOX, GtkButtonBox))
#define GTK_IS_BUTTON_BOX(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_BUTTON_BOX))
typedef enum { GTK_BUTTONBOX_SPREAD = 1, GTK_BUTTONBOX_EDGE, GTK_BUTTONBOX_START, GTK_BUTTONBOX_END,
               GTK_BUTTONBOX_CENTER, GTK_BUTTONBOX_EXPAND } GtkButtonBoxStyle;
GType      gtk_button_box_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_button_box_new (GtkOrientation orientation);
GtkWidget *gtk_hbutton_box_new (void);
GtkWidget *gtk_vbutton_box_new (void);
void       gtk_button_box_set_layout (GtkButtonBox *widget, GtkButtonBoxStyle layout_style);

/* GtkGrid (GTK 3/4) */
GTKQT_SIMPLE_TYPE (GtkGrid, GtkContainer)
#define GTK_TYPE_GRID  (gtk_grid_get_type ())
#define GTK_GRID(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_GRID, GtkGrid))
#define GTK_IS_GRID(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_GRID))
GType      gtk_grid_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_grid_new (void);
void       gtk_grid_attach (GtkGrid *grid, GtkWidget *child, gint left, gint top, gint width, gint height);
void       gtk_grid_attach_next_to (GtkGrid *grid, GtkWidget *child, GtkWidget *sibling, GtkPositionType side, gint width, gint height);
void       gtk_grid_remove (GtkGrid *grid, GtkWidget *child);
GtkWidget *gtk_grid_get_child_at (GtkGrid *grid, gint left, gint top);
void       gtk_grid_set_row_spacing (GtkGrid *grid, guint spacing);
void       gtk_grid_set_column_spacing (GtkGrid *grid, guint spacing);
void       gtk_grid_set_row_homogeneous (GtkGrid *grid, gboolean homogeneous);
void       gtk_grid_set_column_homogeneous (GtkGrid *grid, gboolean homogeneous);
void       gtk_grid_insert_row (GtkGrid *grid, gint position);
void       gtk_grid_insert_column (GtkGrid *grid, gint position);

/* GtkTable (GTK 2/3): the size and spacing fields programs read are kept current */
typedef struct _GtkTable {
  GtkContainer parent_instance;
  guint16 nrows;
  guint16 ncols;
  guint16 column_spacing;
  guint16 row_spacing;
  guint homogeneous : 1;
} GtkTable;
typedef struct _GtkTableClass { GtkContainerClass parent_class; } GtkTableClass;
#define GTK_TYPE_TABLE (gtk_table_get_type ())
#define GTK_TABLE(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TABLE, GtkTable))
#define GTK_IS_TABLE(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TABLE))
GType      gtk_table_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_table_new (guint rows, guint columns, gboolean homogeneous);
void       gtk_table_resize (GtkTable *table, guint rows, guint columns);
void       gtk_table_attach (GtkTable *table, GtkWidget *child, guint left_attach, guint right_attach,
                             guint top_attach, guint bottom_attach, GtkAttachOptions xoptions,
                             GtkAttachOptions yoptions, guint xpadding, guint ypadding);
void       gtk_table_attach_defaults (GtkTable *table, GtkWidget *widget, guint left_attach, guint right_attach,
                                      guint top_attach, guint bottom_attach);
void       gtk_table_set_row_spacings (GtkTable *table, guint spacing);
void       gtk_table_set_col_spacings (GtkTable *table, guint spacing);
void       gtk_table_set_row_spacing (GtkTable *table, guint row, guint spacing);
void       gtk_table_set_col_spacing (GtkTable *table, guint column, guint spacing);
void       gtk_table_set_homogeneous (GtkTable *table, gboolean homogeneous);

/* GtkLayout (GTK 2/3): a scrollable area; bin_window is the whole layout
 * (programs draw on it in layout coordinates), children are put at x, y */
typedef struct _GtkLayoutChild { GtkWidget *widget; gint x, y; } GtkLayoutChild;
typedef struct _GtkLayout {
  GtkContainer container;
  GList *children;              /* GtkLayoutChild */
  guint width, height;
  GtkAdjustment *hadjustment, *vadjustment;
  GdkWindow *bin_window;
  GdkVisibilityState visibility;
  gint scroll_x, scroll_y;
  guint freeze_count;
} GtkLayout;
typedef struct _GtkLayoutClass {
  GtkContainerClass parent_class;
  void (*set_scroll_adjustments) (GtkLayout *layout, GtkAdjustment *hadjustment, GtkAdjustment *vadjustment);
} GtkLayoutClass;
#define GTK_TYPE_LAYOUT            (gtk_layout_get_type ())
#define GTK_LAYOUT(o)              (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_LAYOUT, GtkLayout))
#define GTK_LAYOUT_CLASS(k)        (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_LAYOUT, GtkLayoutClass))
#define GTK_IS_LAYOUT(o)           (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_LAYOUT))
#define GTK_LAYOUT_GET_CLASS(o)    (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_LAYOUT, GtkLayoutClass))
GType          gtk_layout_get_type (void) G_GNUC_CONST;
GtkWidget     *gtk_layout_new (GtkAdjustment *hadjustment, GtkAdjustment *vadjustment);
GdkWindow     *gtk_layout_get_bin_window (GtkLayout *layout);
void           gtk_layout_put (GtkLayout *layout, GtkWidget *child_widget, gint x, gint y);
void           gtk_layout_move (GtkLayout *layout, GtkWidget *child_widget, gint x, gint y);
void           gtk_layout_set_size (GtkLayout *layout, guint width, guint height);
void           gtk_layout_get_size (GtkLayout *layout, guint *width, guint *height);
GtkAdjustment *gtk_layout_get_hadjustment (GtkLayout *layout);
GtkAdjustment *gtk_layout_get_vadjustment (GtkLayout *layout);
void           gtk_layout_set_hadjustment (GtkLayout *layout, GtkAdjustment *adjustment);
void           gtk_layout_set_vadjustment (GtkLayout *layout, GtkAdjustment *adjustment);
void           gtk_layout_freeze (GtkLayout *layout);
void           gtk_layout_thaw (GtkLayout *layout);

/* GtkFixed */
GTKQT_SIMPLE_TYPE (GtkFixed, GtkContainer)
#define GTK_TYPE_FIXED (gtk_fixed_get_type ())
#define GTK_FIXED(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_FIXED, GtkFixed))
#define GTK_IS_FIXED(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_FIXED))
GType      gtk_fixed_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_fixed_new (void);
void       gtk_fixed_put (GtkFixed *fixed, GtkWidget *widget, gint x, gint y);
void       gtk_fixed_move (GtkFixed *fixed, GtkWidget *widget, gint x, gint y);
void       gtk_fixed_remove (GtkFixed *fixed, GtkWidget *widget);

/* GtkFrame */
GTKQT_SIMPLE_TYPE (GtkFrame, GtkBin)
#define GTK_TYPE_FRAME (gtk_frame_get_type ())
#define GTK_FRAME(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_FRAME, GtkFrame))
#define GTK_IS_FRAME(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_FRAME))
GType      gtk_frame_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_frame_new (const gchar *label);
void       gtk_frame_set_label (GtkFrame *frame, const gchar *label);
void       gtk_frame_set_label_widget (GtkFrame *frame, GtkWidget *label_widget);
GtkWidget *gtk_frame_get_label_widget (GtkFrame *frame);
const gchar *gtk_frame_get_label (GtkFrame *frame);
void       gtk_frame_set_shadow_type (GtkFrame *frame, GtkShadowType type);
GtkShadowType gtk_frame_get_shadow_type (GtkFrame *frame);
void       gtk_frame_set_label_align (GtkFrame *frame, gfloat xalign, gfloat yalign);
void       gtk_frame_get_label_align (GtkFrame *frame, gfloat *xalign, gfloat *yalign);
void       gtk_frame_set_child (GtkFrame *frame, GtkWidget *child);
GtkWidget *gtk_frame_get_child (GtkFrame *frame);

/* GtkAlignment (GTK 2/3) */
GTKQT_SIMPLE_TYPE (GtkAlignment, GtkBin)
#define GTK_TYPE_ALIGNMENT (gtk_alignment_get_type ())
#define GTK_ALIGNMENT(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_ALIGNMENT, GtkAlignment))
#define GTK_IS_ALIGNMENT(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_ALIGNMENT))
GType      gtk_alignment_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_alignment_new (gfloat xalign, gfloat yalign, gfloat xscale, gfloat yscale);
void       gtk_alignment_set (GtkAlignment *alignment, gfloat xalign, gfloat yalign, gfloat xscale, gfloat yscale);
void       gtk_alignment_set_padding (GtkAlignment *alignment, guint top, guint bottom, guint left, guint right);

/* GtkFlowBox (GTK 3): children in lines that wrap, each in a GtkFlowBoxChild */
GTKQT_SIMPLE_TYPE (GtkFlowBoxChild, GtkBin)
GTKQT_SIMPLE_TYPE (GtkFlowBox, GtkContainer)
#define GTK_TYPE_FLOW_BOX        (gtk_flow_box_get_type ())
#define GTK_FLOW_BOX(o)          (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_FLOW_BOX, GtkFlowBox))
#define GTK_IS_FLOW_BOX(o)       (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_FLOW_BOX))
#define GTK_TYPE_FLOW_BOX_CHILD  (gtk_flow_box_child_get_type ())
#define GTK_FLOW_BOX_CHILD(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_FLOW_BOX_CHILD, GtkFlowBoxChild))
#define GTK_IS_FLOW_BOX_CHILD(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_FLOW_BOX_CHILD))
typedef gboolean (*GtkFlowBoxFilterFunc) (GtkFlowBoxChild *child, gpointer user_data);
typedef gint (*GtkFlowBoxSortFunc) (GtkFlowBoxChild *child1, GtkFlowBoxChild *child2, gpointer user_data);
typedef void (*GtkFlowBoxForeachFunc) (GtkFlowBox *box, GtkFlowBoxChild *child, gpointer user_data);
GType      gtk_flow_box_get_type (void) G_GNUC_CONST;
GType      gtk_flow_box_child_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_flow_box_new (void);
GtkWidget *gtk_flow_box_child_new (void);
void       gtk_flow_box_insert (GtkFlowBox *box, GtkWidget *widget, gint position);
typedef GtkWidget *(*GtkFlowBoxCreateWidgetFunc) (gpointer item, gpointer user_data);
void       gtk_flow_box_append (GtkFlowBox *box, GtkWidget *child);
void       gtk_flow_box_prepend (GtkFlowBox *box, GtkWidget *child);
void       gtk_flow_box_remove (GtkFlowBox *box, GtkWidget *widget);
void       gtk_flow_box_remove_all (GtkFlowBox *box);
void       gtk_flow_box_set_hadjustment (GtkFlowBox *box, GtkAdjustment *adjustment);
void       gtk_flow_box_set_vadjustment (GtkFlowBox *box, GtkAdjustment *adjustment);
void       gtk_flow_box_bind_model (GtkFlowBox *box, GListModel *model, GtkFlowBoxCreateWidgetFunc create_widget_func, gpointer user_data,
                                    GDestroyNotify user_data_free_func);
void       gtk_flow_box_child_set_child (GtkFlowBoxChild *self, GtkWidget *child);
GtkWidget *gtk_flow_box_child_get_child (GtkFlowBoxChild *self);
GtkFlowBoxChild *gtk_flow_box_get_child_at_index (GtkFlowBox *box, gint idx);
GtkFlowBoxChild *gtk_flow_box_get_child_at_pos (GtkFlowBox *box, gint x, gint y);
void       gtk_flow_box_set_homogeneous (GtkFlowBox *box, gboolean homogeneous);
gboolean   gtk_flow_box_get_homogeneous (GtkFlowBox *box);
void       gtk_flow_box_set_row_spacing (GtkFlowBox *box, guint spacing);
guint      gtk_flow_box_get_row_spacing (GtkFlowBox *box);
void       gtk_flow_box_set_column_spacing (GtkFlowBox *box, guint spacing);
guint      gtk_flow_box_get_column_spacing (GtkFlowBox *box);
void       gtk_flow_box_set_min_children_per_line (GtkFlowBox *box, guint n_children);
guint      gtk_flow_box_get_min_children_per_line (GtkFlowBox *box);
void       gtk_flow_box_set_max_children_per_line (GtkFlowBox *box, guint n_children);
guint      gtk_flow_box_get_max_children_per_line (GtkFlowBox *box);
void       gtk_flow_box_set_activate_on_single_click (GtkFlowBox *box, gboolean single);
gboolean   gtk_flow_box_get_activate_on_single_click (GtkFlowBox *box);
void       gtk_flow_box_selected_foreach (GtkFlowBox *box, GtkFlowBoxForeachFunc func, gpointer data);
GList     *gtk_flow_box_get_selected_children (GtkFlowBox *box);
void       gtk_flow_box_select_child (GtkFlowBox *box, GtkFlowBoxChild *child);
void       gtk_flow_box_unselect_child (GtkFlowBox *box, GtkFlowBoxChild *child);
void       gtk_flow_box_select_all (GtkFlowBox *box);
void       gtk_flow_box_unselect_all (GtkFlowBox *box);
void       gtk_flow_box_set_selection_mode (GtkFlowBox *box, GtkSelectionMode mode);
GtkSelectionMode gtk_flow_box_get_selection_mode (GtkFlowBox *box);
void       gtk_flow_box_set_filter_func (GtkFlowBox *box, GtkFlowBoxFilterFunc filter_func, gpointer user_data, GDestroyNotify destroy);
void       gtk_flow_box_invalidate_filter (GtkFlowBox *box);
void       gtk_flow_box_set_sort_func (GtkFlowBox *box, GtkFlowBoxSortFunc sort_func, gpointer user_data, GDestroyNotify destroy);
void       gtk_flow_box_invalidate_sort (GtkFlowBox *box);
gint       gtk_flow_box_child_get_index (GtkFlowBoxChild *child);
gboolean   gtk_flow_box_child_is_selected (GtkFlowBoxChild *child);
void       gtk_flow_box_child_changed (GtkFlowBoxChild *child);

/* GtkListBox (GTK 3): rows of any widgets, selection, sorting, filtering */
GTKQT_SIMPLE_TYPE (GtkListBoxRow, GtkBin)
GTKQT_SIMPLE_TYPE (GtkListBox, GtkContainer)
#define GTK_TYPE_LIST_BOX       (gtk_list_box_get_type ())
#define GTK_LIST_BOX(o)         (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_LIST_BOX, GtkListBox))
#define GTK_IS_LIST_BOX(o)      (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_LIST_BOX))
#define GTK_TYPE_LIST_BOX_ROW   (gtk_list_box_row_get_type ())
#define GTK_LIST_BOX_ROW(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_LIST_BOX_ROW, GtkListBoxRow))
#define GTK_IS_LIST_BOX_ROW(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_LIST_BOX_ROW))
typedef gboolean (*GtkListBoxFilterFunc) (GtkListBoxRow *row, gpointer user_data);
typedef gint (*GtkListBoxSortFunc) (GtkListBoxRow *row1, GtkListBoxRow *row2, gpointer user_data);
typedef void (*GtkListBoxUpdateHeaderFunc) (GtkListBoxRow *row, GtkListBoxRow *before, gpointer user_data);
typedef void (*GtkListBoxForeachFunc) (GtkListBox *box, GtkListBoxRow *row, gpointer user_data);
typedef GtkWidget *(*GtkListBoxCreateWidgetFunc) (gpointer item, gpointer user_data);
GType      gtk_list_box_get_type (void) G_GNUC_CONST;
GType      gtk_list_box_row_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_list_box_new (void);
void       gtk_list_box_insert (GtkListBox *box, GtkWidget *child, gint position);
void       gtk_list_box_prepend (GtkListBox *box, GtkWidget *child);
void       gtk_list_box_select_row (GtkListBox *box, GtkListBoxRow *row);
void       gtk_list_box_unselect_row (GtkListBox *box, GtkListBoxRow *row);
void       gtk_list_box_select_all (GtkListBox *box);
void       gtk_list_box_unselect_all (GtkListBox *box);
GtkListBoxRow *gtk_list_box_get_selected_row (GtkListBox *box);
GList     *gtk_list_box_get_selected_rows (GtkListBox *box);
void       gtk_list_box_selected_foreach (GtkListBox *box, GtkListBoxForeachFunc func, gpointer data);
void       gtk_list_box_set_selection_mode (GtkListBox *box, GtkSelectionMode mode);
GtkSelectionMode gtk_list_box_get_selection_mode (GtkListBox *box);
void       gtk_list_box_set_activate_on_single_click (GtkListBox *box, gboolean single);
gboolean   gtk_list_box_get_activate_on_single_click (GtkListBox *box);
GtkListBoxRow *gtk_list_box_get_row_at_index (GtkListBox *box, gint index_);
GtkListBoxRow *gtk_list_box_get_row_at_y (GtkListBox *box, gint y);
void       gtk_list_box_set_sort_func (GtkListBox *box, GtkListBoxSortFunc sort_func, gpointer user_data, GDestroyNotify destroy);
void       gtk_list_box_set_filter_func (GtkListBox *box, GtkListBoxFilterFunc filter_func, gpointer user_data, GDestroyNotify destroy);
void       gtk_list_box_set_header_func (GtkListBox *box, GtkListBoxUpdateHeaderFunc update_header, gpointer user_data, GDestroyNotify destroy);
void       gtk_list_box_invalidate_sort (GtkListBox *box);
void       gtk_list_box_invalidate_filter (GtkListBox *box);
void       gtk_list_box_invalidate_headers (GtkListBox *box);
void       gtk_list_box_set_placeholder (GtkListBox *box, GtkWidget *placeholder);
void       gtk_list_box_set_adjustment (GtkListBox *box, GtkAdjustment *adjustment);
GtkAdjustment *gtk_list_box_get_adjustment (GtkListBox *box);
void       gtk_list_box_drag_highlight_row (GtkListBox *box, GtkListBoxRow *row);
void       gtk_list_box_drag_unhighlight_row (GtkListBox *box);
void       gtk_list_box_bind_model (GtkListBox *box, GListModel *model, GtkListBoxCreateWidgetFunc create_widget_func, gpointer user_data,
                                    GDestroyNotify user_data_free_func);
GtkWidget *gtk_list_box_row_new (void);
gint       gtk_list_box_row_get_index (GtkListBoxRow *row);
void       gtk_list_box_row_changed (GtkListBoxRow *row);
gboolean   gtk_list_box_row_is_selected (GtkListBoxRow *row);
void       gtk_list_box_row_set_activatable (GtkListBoxRow *row, gboolean activatable);
gboolean   gtk_list_box_row_get_activatable (GtkListBoxRow *row);
void       gtk_list_box_row_set_selectable (GtkListBoxRow *row, gboolean selectable);
gboolean   gtk_list_box_row_get_selectable (GtkListBoxRow *row);
void       gtk_list_box_row_set_header (GtkListBoxRow *row, GtkWidget *header);
GtkWidget *gtk_list_box_row_get_header (GtkListBoxRow *row);
void       gtk_list_box_append (GtkListBox *box, GtkWidget *child);
void       gtk_list_box_remove (GtkListBox *box, GtkWidget *child);
void       gtk_list_box_remove_all (GtkListBox *box);
void       gtk_list_box_set_show_separators (GtkListBox *box, gboolean show_separators);
gboolean   gtk_list_box_get_show_separators (GtkListBox *box);
void       gtk_list_box_row_set_child (GtkListBoxRow *row, GtkWidget *child);
GtkWidget *gtk_list_box_row_get_child (GtkListBoxRow *row);

/* GtkEventBox (GTK 2/3) - just a bin */
GTKQT_SIMPLE_TYPE (GtkEventBox, GtkBin)
#define GTK_TYPE_EVENT_BOX (gtk_event_box_get_type ())
#define GTK_EVENT_BOX(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_EVENT_BOX, GtkEventBox))
#define GTK_IS_EVENT_BOX(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_EVENT_BOX))
GType      gtk_event_box_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_event_box_new (void);
void       gtk_event_box_set_visible_window (GtkEventBox *event_box, gboolean visible_window);
gboolean   gtk_event_box_get_visible_window (GtkEventBox *event_box);
void       gtk_event_box_set_above_child (GtkEventBox *event_box, gboolean above_child);
gboolean   gtk_event_box_get_above_child (GtkEventBox *event_box);

/* GtkPaned */
GTKQT_SIMPLE_TYPE (GtkPaned, GtkContainer)
GTKQT_SIMPLE_TYPE (GtkHPaned, GtkPaned)   /* GTK 2/3 */
GTKQT_SIMPLE_TYPE (GtkVPaned, GtkPaned)
#define GTK_TYPE_HPANED   (gtk_hpaned_get_type ())
#define GTK_HPANED(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_HPANED, GtkHPaned))
#define GTK_IS_HPANED(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_HPANED))
#define GTK_TYPE_VPANED   (gtk_vpaned_get_type ())
#define GTK_VPANED(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_VPANED, GtkVPaned))
#define GTK_IS_VPANED(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_VPANED))
GType      gtk_hpaned_get_type (void) G_GNUC_CONST;
GType      gtk_vpaned_get_type (void) G_GNUC_CONST;
#define GTK_TYPE_PANED (gtk_paned_get_type ())
#define GTK_PANED(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_PANED, GtkPaned))
#define GTK_IS_PANED(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_PANED))
GType      gtk_paned_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_paned_new (GtkOrientation orientation);
GtkWidget *gtk_hpaned_new (void);
GtkWidget *gtk_vpaned_new (void);
void       gtk_paned_add1 (GtkPaned *paned, GtkWidget *child);
void       gtk_paned_add2 (GtkPaned *paned, GtkWidget *child);
void       gtk_paned_pack1 (GtkPaned *paned, GtkWidget *child, gboolean resize, gboolean shrink);
void       gtk_paned_pack2 (GtkPaned *paned, GtkWidget *child, gboolean resize, gboolean shrink);
void       gtk_paned_set_start_child (GtkPaned *paned, GtkWidget *child);
void       gtk_paned_set_end_child (GtkPaned *paned, GtkWidget *child);
GtkWidget *gtk_paned_get_start_child (GtkPaned *paned);
GtkWidget *gtk_paned_get_end_child (GtkPaned *paned);
GtkWidget *gtk_paned_get_child1 (GtkPaned *paned);
GtkWidget *gtk_paned_get_child2 (GtkPaned *paned);
void       gtk_paned_set_wide_handle (GtkPaned *paned, gboolean wide);
gboolean   gtk_paned_get_wide_handle (GtkPaned *paned);
void       gtk_paned_set_position (GtkPaned *paned, gint position);
gint       gtk_paned_get_position (GtkPaned *paned);

/* GtkNotebook; GTK 2's "switch-page" passes a GtkNotebookPage, which programs don't look into */
typedef struct _GtkNotebookPage GtkNotebookPage;
typedef enum { GTK_NOTEBOOK_TAB_FIRST, GTK_NOTEBOOK_TAB_LAST } GtkNotebookTab;
typedef struct _GtkNotebook { GtkContainer parent_instance; GtkPositionType tab_pos; guint show_tabs : 1, show_border : 1, scrollable : 1; } GtkNotebook;
typedef struct _GtkNotebookClass {
  GtkContainerClass parent_class;
  void (*switch_page)    (GtkNotebook *notebook, GtkWidget *page, guint page_num);
  gboolean (*select_page) (GtkNotebook *notebook, gboolean move_focus);
  gboolean (*focus_tab)  (GtkNotebook *notebook, GtkNotebookTab type);
  gboolean (*change_current_page) (GtkNotebook *notebook, gint offset);
  void (*move_focus_out) (GtkNotebook *notebook, GtkDirectionType direction);
  gboolean (*reorder_tab) (GtkNotebook *notebook, GtkDirectionType direction, gboolean move_to_last);
  gint (*insert_page)    (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label, GtkWidget *menu_label, gint position);
  GtkNotebook *(*create_window) (GtkNotebook *notebook, GtkWidget *page, gint x, gint y);
  void (*page_reordered) (GtkNotebook *notebook, GtkWidget *child, guint page_num);
  void (*page_removed)   (GtkNotebook *notebook, GtkWidget *child, guint page_num);
  void (*page_added)     (GtkNotebook *notebook, GtkWidget *child, guint page_num);
  gpointer reserved[8];
} GtkNotebookClass;
#define GTK_NOTEBOOK_CLASS(k)     (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_NOTEBOOK, GtkNotebookClass))
#define GTK_NOTEBOOK_GET_CLASS(o) (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_NOTEBOOK, GtkNotebookClass))
#define GTK_TYPE_NOTEBOOK (gtk_notebook_get_type ())
#define GTK_NOTEBOOK(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_NOTEBOOK, GtkNotebook))
#define GTK_IS_NOTEBOOK(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_NOTEBOOK))
GType      gtk_notebook_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_notebook_new (void);
gint       gtk_notebook_append_page (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label);
void       gtk_notebook_set_menu_label (GtkNotebook *notebook, GtkWidget *child, GtkWidget *menu_label);
GtkWidget *gtk_notebook_get_menu_label (GtkNotebook *notebook, GtkWidget *child);
void       gtk_notebook_set_menu_label_text (GtkNotebook *notebook, GtkWidget *child, const gchar *menu_text);
gint       gtk_notebook_insert_page_menu (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label, GtkWidget *menu_label, gint position);
gint       gtk_notebook_append_page_menu (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label, GtkWidget *menu_label);
gint       gtk_notebook_prepend_page_menu (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label, GtkWidget *menu_label);
void       gtk_notebook_popup_enable (GtkNotebook *notebook);
void       gtk_notebook_popup_disable (GtkNotebook *notebook);
gint       gtk_notebook_prepend_page (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label);
gint       gtk_notebook_insert_page (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label, gint position);
void       gtk_notebook_remove_page (GtkNotebook *notebook, gint page_num);
gint       gtk_notebook_get_current_page (GtkNotebook *notebook);
void       gtk_notebook_set_current_page (GtkNotebook *notebook, gint page_num);
GtkWidget *gtk_notebook_get_nth_page (GtkNotebook *notebook, gint page_num);
gint       gtk_notebook_get_n_pages (GtkNotebook *notebook);
gint       gtk_notebook_page_num (GtkNotebook *notebook, GtkWidget *child);
void       gtk_notebook_next_page (GtkNotebook *notebook);
void       gtk_notebook_prev_page (GtkNotebook *notebook);
void       gtk_notebook_set_tab_pos (GtkNotebook *notebook, GtkPositionType pos);
void       gtk_notebook_set_show_tabs (GtkNotebook *notebook, gboolean show_tabs);
void       gtk_notebook_set_show_border (GtkNotebook *notebook, gboolean show_border);
void       gtk_notebook_set_scrollable (GtkNotebook *notebook, gboolean scrollable);
void       gtk_notebook_set_tab_label_text (GtkNotebook *notebook, GtkWidget *child, const gchar *tab_text);
void       gtk_notebook_set_tab_label (GtkNotebook *notebook, GtkWidget *child, GtkWidget *tab_label);
GtkWidget *gtk_notebook_get_tab_label (GtkNotebook *notebook, GtkWidget *child);
const gchar *gtk_notebook_get_tab_label_text (GtkNotebook *notebook, GtkWidget *child);
void       gtk_notebook_set_tab_reorderable (GtkNotebook *notebook, GtkWidget *child, gboolean reorderable);
void       gtk_notebook_set_group_name (GtkNotebook *notebook, const gchar *group_name);
const gchar *gtk_notebook_get_group_name (GtkNotebook *notebook);
void       gtk_notebook_set_tab_detachable (GtkNotebook *notebook, GtkWidget *child, gboolean detachable);
gboolean   gtk_notebook_get_tab_detachable (GtkNotebook *notebook, GtkWidget *child);
void       gtk_notebook_detach_tab (GtkNotebook *notebook, GtkWidget *child);
gboolean   gtk_notebook_get_tab_reorderable (GtkNotebook *notebook, GtkWidget *child);
gboolean   gtk_notebook_get_show_tabs (GtkNotebook *notebook);
gboolean   gtk_notebook_get_show_border (GtkNotebook *notebook);
gboolean   gtk_notebook_get_scrollable (GtkNotebook *notebook);
GtkPositionType gtk_notebook_get_tab_pos (GtkNotebook *notebook);
void       gtk_notebook_reorder_child (GtkNotebook *notebook, GtkWidget *child, gint position);
void       gtk_notebook_set_action_widget (GtkNotebook *notebook, GtkWidget *widget, GtkPackType pack_type);
GtkWidget *gtk_notebook_get_action_widget (GtkNotebook *notebook, GtkPackType pack_type);

/* GtkStack + GtkStackSwitcher (GTK 3/4) */
GTKQT_SIMPLE_TYPE (GtkStack, GtkContainer)
GTKQT_SIMPLE_TYPE (GtkStackSwitcher, GtkBox)
#define GTK_TYPE_STACK            (gtk_stack_get_type ())
#define GTK_STACK(o)              (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_STACK, GtkStack))
#define GTK_IS_STACK(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_STACK))
#define GTK_TYPE_STACK_SWITCHER   (gtk_stack_switcher_get_type ())
#define GTK_STACK_SWITCHER(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_STACK_SWITCHER, GtkStackSwitcher))
#define GTK_IS_STACK_SWITCHER(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_STACK_SWITCHER))
GType      gtk_stack_get_type (void) G_GNUC_CONST;
GType      gtk_stack_switcher_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_stack_new (void);
void       gtk_stack_add_named (GtkStack *stack, GtkWidget *child, const gchar *name);
void       gtk_stack_add_titled (GtkStack *stack, GtkWidget *child, const gchar *name, const gchar *title);
void       gtk_stack_add_child (GtkStack *stack, GtkWidget *child);
void       gtk_stack_remove (GtkStack *stack, GtkWidget *child);
void       gtk_stack_set_visible_child (GtkStack *stack, GtkWidget *child);
GtkWidget *gtk_stack_get_visible_child (GtkStack *stack);
void       gtk_stack_set_visible_child_name (GtkStack *stack, const gchar *name);
const gchar *gtk_stack_get_visible_child_name (GtkStack *stack);
GtkWidget *gtk_stack_get_child_by_name (GtkStack *stack, const gchar *name);
void       gtk_stack_set_transition_type (GtkStack *stack, GtkStackTransitionType transition);
void       gtk_stack_set_transition_duration (GtkStack *stack, guint duration);
GtkWidget *gtk_stack_switcher_new (void);
void       gtk_stack_switcher_set_stack (GtkStackSwitcher *switcher, GtkStack *stack);

/* GtkScrolledWindow + GtkViewport */
typedef struct _GtkScrolledWindow { GtkBin parent_instance; } GtkScrolledWindow;
typedef struct _GtkScrolledWindowClass {
  GtkBinClass parent_class;
  gint scrollbar_spacing;   /* -1: the "scrollbar-spacing" style property */
  gboolean (*scroll_child)   (GtkScrolledWindow *scrolled_window, GtkScrollType scroll, gboolean horizontal);
  void     (*move_focus_out) (GtkScrolledWindow *scrolled_window, GtkDirectionType direction);
  gpointer reserved[4];
} GtkScrolledWindowClass;
#define GTK_SCROLLED_WINDOW_CLASS(k)     (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_SCROLLED_WINDOW, GtkScrolledWindowClass))
#define GTK_SCROLLED_WINDOW_GET_CLASS(o) (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_SCROLLED_WINDOW, GtkScrolledWindowClass))
GTKQT_SIMPLE_TYPE (GtkViewport, GtkBin)
#define GTK_TYPE_SCROLLED_WINDOW (gtk_scrolled_window_get_type ())
#define GTK_SCROLLED_WINDOW(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SCROLLED_WINDOW, GtkScrolledWindow))
#define GTK_IS_SCROLLED_WINDOW(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SCROLLED_WINDOW))
#define GTK_TYPE_VIEWPORT        (gtk_viewport_get_type ())
#define GTK_VIEWPORT(o)          (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_VIEWPORT, GtkViewport))
#define GTK_IS_VIEWPORT(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_VIEWPORT))
GType      gtk_scrolled_window_get_type (void) G_GNUC_CONST;
GType      gtk_viewport_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_scrolled_window_new (GtkAdjustment *hadjustment, GtkAdjustment *vadjustment);  /* GTK 4: no args */
void       gtk_scrolled_window_set_overlay_scrolling (GtkScrolledWindow *scrolled_window, gboolean overlay_scrolling);
gboolean   gtk_scrolled_window_get_overlay_scrolling (GtkScrolledWindow *scrolled_window);
void       gtk_scrolled_window_set_policy (GtkScrolledWindow *scrolled_window, GtkPolicyType hscrollbar_policy, GtkPolicyType vscrollbar_policy);
void       gtk_scrolled_window_get_policy (GtkScrolledWindow *scrolled_window, GtkPolicyType *hscrollbar_policy, GtkPolicyType *vscrollbar_policy);
void       gtk_scrolled_window_set_shadow_type (GtkScrolledWindow *scrolled_window, GtkShadowType type);
GtkShadowType gtk_scrolled_window_get_shadow_type (GtkScrolledWindow *scrolled_window);
void       gtk_scrolled_window_set_has_frame (GtkScrolledWindow *scrolled_window, gboolean has_frame);
void       gtk_scrolled_window_add_with_viewport (GtkScrolledWindow *scrolled_window, GtkWidget *child);
void       gtk_scrolled_window_set_child (GtkScrolledWindow *scrolled_window, GtkWidget *child);
GtkWidget *gtk_scrolled_window_get_child (GtkScrolledWindow *scrolled_window);
void       gtk_scrolled_window_set_min_content_width (GtkScrolledWindow *scrolled_window, gint width);
void       gtk_scrolled_window_set_min_content_height (GtkScrolledWindow *scrolled_window, gint height);
void       gtk_scrolled_window_set_propagate_natural_height (GtkScrolledWindow *scrolled_window, gboolean propagate);
void       gtk_scrolled_window_set_propagate_natural_width (GtkScrolledWindow *scrolled_window, gboolean propagate);
gboolean   gtk_scrolled_window_get_propagate_natural_height (GtkScrolledWindow *scrolled_window);
gboolean   gtk_scrolled_window_get_propagate_natural_width (GtkScrolledWindow *scrolled_window);
typedef enum { GTK_CORNER_TOP_LEFT, GTK_CORNER_BOTTOM_LEFT, GTK_CORNER_TOP_RIGHT, GTK_CORNER_BOTTOM_RIGHT } GtkCornerType;
GType      gtk_corner_type_get_type (void) G_GNUC_CONST;
#define GTK_TYPE_CORNER_TYPE (gtk_corner_type_get_type ())
/* the corner the contents sit in: a right corner puts the vertical scroll
   bar on the left (the horizontal one stays at the bottom) */
void       gtk_scrolled_window_set_placement (GtkScrolledWindow *scrolled_window, GtkCornerType window_placement);
GtkCornerType gtk_scrolled_window_get_placement (GtkScrolledWindow *scrolled_window);
void       gtk_scrolled_window_unset_placement (GtkScrolledWindow *scrolled_window);
GtkWidget *gtk_scrolled_window_get_hscrollbar (GtkScrolledWindow *scrolled_window);
GtkWidget *gtk_scrolled_window_get_vscrollbar (GtkScrolledWindow *scrolled_window);
GtkWidget *gtk_viewport_new (GtkAdjustment *hadjustment, GtkAdjustment *vadjustment);

/* GtkExpander */
GTKQT_SIMPLE_TYPE (GtkExpander, GtkBin)
#define GTK_TYPE_EXPANDER (gtk_expander_get_type ())
#define GTK_EXPANDER(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_EXPANDER, GtkExpander))
#define GTK_IS_EXPANDER(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_EXPANDER))
GType      gtk_expander_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_expander_new (const gchar *label);
void       gtk_expander_set_expanded (GtkExpander *expander, gboolean expanded);
gboolean   gtk_expander_get_expanded (GtkExpander *expander);
void       gtk_expander_set_child (GtkExpander *expander, GtkWidget *child);
GtkWidget *gtk_expander_new_with_mnemonic (const gchar *label);
void       gtk_expander_set_label (GtkExpander *expander, const gchar *label);
const gchar *gtk_expander_get_label (GtkExpander *expander);
void       gtk_expander_set_use_markup (GtkExpander *expander, gboolean use_markup);
gboolean   gtk_expander_get_use_markup (GtkExpander *expander);
void       gtk_expander_set_use_underline (GtkExpander *expander, gboolean use_underline);
gboolean   gtk_expander_get_use_underline (GtkExpander *expander);
void       gtk_expander_set_label_widget (GtkExpander *expander, GtkWidget *label_widget);
GtkWidget *gtk_expander_get_label_widget (GtkExpander *expander);
void       gtk_expander_set_label_fill (GtkExpander *expander, gboolean label_fill);
gboolean   gtk_expander_get_label_fill (GtkExpander *expander);
void       gtk_expander_set_resize_toplevel (GtkExpander *expander, gboolean resize_toplevel);
gboolean   gtk_expander_get_resize_toplevel (GtkExpander *expander);

/* GtkHeaderBar (GTK 3/4): shown as a bar along the top of the window */
GTKQT_SIMPLE_TYPE (GtkHeaderBar, GtkContainer)
#define GTK_TYPE_HEADER_BAR (gtk_header_bar_get_type ())
#define GTK_HEADER_BAR(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_HEADER_BAR, GtkHeaderBar))
#define GTK_IS_HEADER_BAR(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_HEADER_BAR))
GType      gtk_header_bar_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_header_bar_new (void);
void       gtk_header_bar_pack_start (GtkHeaderBar *bar, GtkWidget *child);
void       gtk_header_bar_pack_end (GtkHeaderBar *bar, GtkWidget *child);
void       gtk_header_bar_set_title (GtkHeaderBar *bar, const gchar *title);
void       gtk_header_bar_set_subtitle (GtkHeaderBar *bar, const gchar *subtitle);
void       gtk_header_bar_set_title_widget (GtkHeaderBar *bar, GtkWidget *title_widget);
void       gtk_header_bar_set_show_close_button (GtkHeaderBar *bar, gboolean setting);
gboolean   gtk_header_bar_get_show_close_button (GtkHeaderBar *bar);
void       gtk_header_bar_set_decoration_layout (GtkHeaderBar *bar, const gchar *layout);
const gchar *gtk_header_bar_get_decoration_layout (GtkHeaderBar *bar);
void       gtk_header_bar_set_has_subtitle (GtkHeaderBar *bar, gboolean setting);
gboolean   gtk_header_bar_get_has_subtitle (GtkHeaderBar *bar);
void       gtk_header_bar_set_show_title_buttons (GtkHeaderBar *bar, gboolean setting);

/* GtkSeparator */
GTKQT_SIMPLE_TYPE (GtkSeparator, GtkWidget)
#define GTK_TYPE_SEPARATOR (gtk_separator_get_type ())
#define GTK_SEPARATOR(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SEPARATOR, GtkSeparator))
#define GTK_IS_SEPARATOR(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SEPARATOR))
GType      gtk_separator_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_separator_new (GtkOrientation orientation);
GtkWidget *gtk_hseparator_new (void);
GtkWidget *gtk_vseparator_new (void);

/* GtkStatusbar */
GTKQT_SIMPLE_TYPE (GtkStatusbar, GtkBox)
#define GTK_TYPE_STATUSBAR (gtk_statusbar_get_type ())
#define GTK_STATUSBAR(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_STATUSBAR, GtkStatusbar))
#define GTK_IS_STATUSBAR(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_STATUSBAR))
GType      gtk_statusbar_get_type (void) G_GNUC_CONST;
GtkWidget *gtk_statusbar_new (void);
guint      gtk_statusbar_get_context_id (GtkStatusbar *statusbar, const gchar *context_description);
guint      gtk_statusbar_push (GtkStatusbar *statusbar, guint context_id, const gchar *text);
void       gtk_statusbar_pop (GtkStatusbar *statusbar, guint context_id);
void       gtk_statusbar_remove (GtkStatusbar *statusbar, guint context_id, guint message_id);
void       gtk_statusbar_remove_all (GtkStatusbar *statusbar, guint context_id);
GtkWidget *gtk_statusbar_get_message_area (GtkStatusbar *statusbar);
void       gtk_statusbar_set_has_resize_grip (GtkStatusbar *statusbar, gboolean setting);

/* GtkSizeGroup: the widgets of a group get the largest one's size */
typedef enum { GTK_SIZE_GROUP_NONE, GTK_SIZE_GROUP_HORIZONTAL, GTK_SIZE_GROUP_VERTICAL, GTK_SIZE_GROUP_BOTH } GtkSizeGroupMode;
typedef struct _GtkSizeGroup GtkSizeGroup;
#define GTK_TYPE_SIZE_GROUP   (gtk_size_group_get_type ())
#define GTK_SIZE_GROUP(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SIZE_GROUP, GtkSizeGroup))
#define GTK_IS_SIZE_GROUP(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SIZE_GROUP))
GType            gtk_size_group_get_type (void) G_GNUC_CONST;
GtkSizeGroup    *gtk_size_group_new (GtkSizeGroupMode mode);
void             gtk_size_group_set_mode (GtkSizeGroup *size_group, GtkSizeGroupMode mode);
GtkSizeGroupMode gtk_size_group_get_mode (GtkSizeGroup *size_group);
void             gtk_size_group_add_widget (GtkSizeGroup *size_group, GtkWidget *widget);
void             gtk_size_group_remove_widget (GtkSizeGroup *size_group, GtkWidget *widget);
GSList          *gtk_size_group_get_widgets (GtkSizeGroup *size_group);
void             gtk_size_group_set_ignore_hidden (GtkSizeGroup *size_group, gboolean ignore_hidden);

G_END_DECLS

#endif
