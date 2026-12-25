/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 *
 * GTK 4 list widgets and their models: GtkBitset, GtkSelectionModel
 * (GtkNoSelection, GtkSingleSelection, GtkMultiSelection), list item
 * factories, GtkListItem, GtkListView, GtkGridView, GtkColumnView.
 */
#ifndef GTKQT_LISTMODELS_H
#define GTKQT_LISTMODELS_H

#include <gtk/gtkqt-widget.h>

G_BEGIN_DECLS

#define GTK_INVALID_LIST_POSITION ((guint) 0xffffffff)

/* ---------- GtkBitset: a set of unsigned integers ---------- */
typedef struct _GtkBitset GtkBitset;
typedef struct { gpointer private_data[10]; } GtkBitsetIter;
#define GTK_TYPE_BITSET (gtk_bitset_get_type ())
GType      gtk_bitset_get_type (void) G_GNUC_CONST;
GtkBitset *gtk_bitset_new_empty (void);
GtkBitset *gtk_bitset_new_range (guint start, guint n_items);
GtkBitset *gtk_bitset_copy (const GtkBitset *self);
GtkBitset *gtk_bitset_ref (GtkBitset *self);
void       gtk_bitset_unref (GtkBitset *self);
gboolean   gtk_bitset_contains (const GtkBitset *self, guint value);
gboolean   gtk_bitset_is_empty (const GtkBitset *self);
gboolean   gtk_bitset_equals (const GtkBitset *self, const GtkBitset *other);
guint64    gtk_bitset_get_size (const GtkBitset *self);
guint64    gtk_bitset_get_size_in_range (const GtkBitset *self, guint first, guint last);
guint      gtk_bitset_get_nth (const GtkBitset *self, guint nth);
guint      gtk_bitset_get_minimum (const GtkBitset *self);
guint      gtk_bitset_get_maximum (const GtkBitset *self);
gboolean   gtk_bitset_add (GtkBitset *self, guint value);
gboolean   gtk_bitset_remove (GtkBitset *self, guint value);
void       gtk_bitset_add_range (GtkBitset *self, guint start, guint n_items);
void       gtk_bitset_remove_range (GtkBitset *self, guint start, guint n_items);
void       gtk_bitset_add_range_closed (GtkBitset *self, guint first, guint last);
void       gtk_bitset_remove_range_closed (GtkBitset *self, guint first, guint last);
void       gtk_bitset_add_rectangle (GtkBitset *self, guint start, guint width, guint height, guint stride);
void       gtk_bitset_remove_rectangle (GtkBitset *self, guint start, guint width, guint height, guint stride);
void       gtk_bitset_remove_all (GtkBitset *self);
void       gtk_bitset_union (GtkBitset *self, const GtkBitset *other);
void       gtk_bitset_intersect (GtkBitset *self, const GtkBitset *other);
void       gtk_bitset_subtract (GtkBitset *self, const GtkBitset *other);
void       gtk_bitset_difference (GtkBitset *self, const GtkBitset *other);
void       gtk_bitset_shift_left (GtkBitset *self, guint amount);
void       gtk_bitset_shift_right (GtkBitset *self, guint amount);
void       gtk_bitset_splice (GtkBitset *self, guint position, guint removed, guint added);
gboolean   gtk_bitset_iter_init_first (GtkBitsetIter *iter, const GtkBitset *set, guint *value);
gboolean   gtk_bitset_iter_init_last (GtkBitsetIter *iter, const GtkBitset *set, guint *value);
gboolean   gtk_bitset_iter_init_at (GtkBitsetIter *iter, const GtkBitset *set, guint target, guint *value);
gboolean   gtk_bitset_iter_next (GtkBitsetIter *iter, guint *value);
gboolean   gtk_bitset_iter_previous (GtkBitsetIter *iter, guint *value);
guint      gtk_bitset_iter_get_value (const GtkBitsetIter *iter);
gboolean   gtk_bitset_iter_is_valid (const GtkBitsetIter *iter);

/* ---------- GtkSelectionModel ---------- */
typedef struct _GtkSelectionModel GtkSelectionModel;
typedef struct {
  GTypeInterface g_iface;
  gboolean   (*is_selected) (GtkSelectionModel *model, guint position);
  GtkBitset *(*get_selection_in_range) (GtkSelectionModel *model, guint position, guint n_items);
  gboolean   (*select_item) (GtkSelectionModel *model, guint position, gboolean unselect_rest);
  gboolean   (*unselect_item) (GtkSelectionModel *model, guint position);
  gboolean   (*select_range) (GtkSelectionModel *model, guint position, guint n_items, gboolean unselect_rest);
  gboolean   (*unselect_range) (GtkSelectionModel *model, guint position, guint n_items);
  gboolean   (*select_all) (GtkSelectionModel *model);
  gboolean   (*unselect_all) (GtkSelectionModel *model);
  gboolean   (*set_selection) (GtkSelectionModel *model, GtkBitset *selected, GtkBitset *mask);
} GtkSelectionModelInterface;
#define GTK_TYPE_SELECTION_MODEL        (gtk_selection_model_get_type ())
#define GTK_SELECTION_MODEL(o)          (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SELECTION_MODEL, GtkSelectionModel))
#define GTK_IS_SELECTION_MODEL(o)       (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SELECTION_MODEL))
#define GTK_SELECTION_MODEL_GET_IFACE(o) (G_TYPE_INSTANCE_GET_INTERFACE ((o), GTK_TYPE_SELECTION_MODEL, GtkSelectionModelInterface))
GType      gtk_selection_model_get_type (void) G_GNUC_CONST;
gboolean   gtk_selection_model_is_selected (GtkSelectionModel *model, guint position);
GtkBitset *gtk_selection_model_get_selection (GtkSelectionModel *model);
GtkBitset *gtk_selection_model_get_selection_in_range (GtkSelectionModel *model, guint position, guint n_items);
gboolean   gtk_selection_model_select_item (GtkSelectionModel *model, guint position, gboolean unselect_rest);
gboolean   gtk_selection_model_unselect_item (GtkSelectionModel *model, guint position);
gboolean   gtk_selection_model_select_range (GtkSelectionModel *model, guint position, guint n_items, gboolean unselect_rest);
gboolean   gtk_selection_model_unselect_range (GtkSelectionModel *model, guint position, guint n_items);
gboolean   gtk_selection_model_select_all (GtkSelectionModel *model);
gboolean   gtk_selection_model_unselect_all (GtkSelectionModel *model);
gboolean   gtk_selection_model_set_selection (GtkSelectionModel *model, GtkBitset *selected, GtkBitset *mask);
void       gtk_selection_model_selection_changed (GtkSelectionModel *model, guint position, guint n_items);

typedef struct _GtkNoSelection GtkNoSelection;
typedef struct _GtkSingleSelection GtkSingleSelection;
typedef struct _GtkMultiSelection GtkMultiSelection;
#define GTK_TYPE_NO_SELECTION      (gtk_no_selection_get_type ())
#define GTK_NO_SELECTION(o)        (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_NO_SELECTION, GtkNoSelection))
#define GTK_IS_NO_SELECTION(o)     (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_NO_SELECTION))
#define GTK_TYPE_SINGLE_SELECTION  (gtk_single_selection_get_type ())
#define GTK_SINGLE_SELECTION(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SINGLE_SELECTION, GtkSingleSelection))
#define GTK_IS_SINGLE_SELECTION(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SINGLE_SELECTION))
#define GTK_TYPE_MULTI_SELECTION   (gtk_multi_selection_get_type ())
#define GTK_MULTI_SELECTION(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_MULTI_SELECTION, GtkMultiSelection))
#define GTK_IS_MULTI_SELECTION(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_MULTI_SELECTION))
GType               gtk_no_selection_get_type (void) G_GNUC_CONST;
GType               gtk_single_selection_get_type (void) G_GNUC_CONST;
GType               gtk_multi_selection_get_type (void) G_GNUC_CONST;
GtkNoSelection     *gtk_no_selection_new (GListModel *model);
GListModel         *gtk_no_selection_get_model (GtkNoSelection *self);
void                gtk_no_selection_set_model (GtkNoSelection *self, GListModel *model);
GtkSingleSelection *gtk_single_selection_new (GListModel *model);
GListModel         *gtk_single_selection_get_model (GtkSingleSelection *self);
void                gtk_single_selection_set_model (GtkSingleSelection *self, GListModel *model);
guint               gtk_single_selection_get_selected (GtkSingleSelection *self);
void                gtk_single_selection_set_selected (GtkSingleSelection *self, guint position);
gpointer            gtk_single_selection_get_selected_item (GtkSingleSelection *self);
gboolean            gtk_single_selection_get_autoselect (GtkSingleSelection *self);
void                gtk_single_selection_set_autoselect (GtkSingleSelection *self, gboolean autoselect);
gboolean            gtk_single_selection_get_can_unselect (GtkSingleSelection *self);
void                gtk_single_selection_set_can_unselect (GtkSingleSelection *self, gboolean can_unselect);
GtkMultiSelection  *gtk_multi_selection_new (GListModel *model);
GListModel         *gtk_multi_selection_get_model (GtkMultiSelection *self);
void                gtk_multi_selection_set_model (GtkMultiSelection *self, GListModel *model);

/* ---------- list items and their factories ---------- */
typedef struct _GtkListItemFactory GtkListItemFactory;
typedef struct _GtkSignalListItemFactory GtkSignalListItemFactory;
typedef struct _GtkListItem4 GtkListItem4;
#define GTK_TYPE_LIST_ITEM_FACTORY         (gtk_list_item_factory_get_type ())
#define GTK_LIST_ITEM_FACTORY(o)           (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_LIST_ITEM_FACTORY, GtkListItemFactory))
#define GTK_IS_LIST_ITEM_FACTORY(o)        (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_LIST_ITEM_FACTORY))
#define GTK_TYPE_SIGNAL_LIST_ITEM_FACTORY  (gtk_signal_list_item_factory_get_type ())
#define GTK_SIGNAL_LIST_ITEM_FACTORY(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SIGNAL_LIST_ITEM_FACTORY, GtkSignalListItemFactory))
#define GTK_IS_SIGNAL_LIST_ITEM_FACTORY(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SIGNAL_LIST_ITEM_FACTORY))
GType               gtk_list_item_factory_get_type (void) G_GNUC_CONST;
GType               gtk_signal_list_item_factory_get_type (void) G_GNUC_CONST;
GtkListItemFactory *gtk_signal_list_item_factory_new (void);
/* GTK 4's GtkListItem (a GObject, not GTK 1's list item widget) */
GType      gtkqt_list_item4_get_type (void) G_GNUC_CONST;
gpointer   gtk_list_item_get_item (gpointer self);
guint      gtk_list_item_get_position (gpointer self);
gboolean   gtk_list_item_get_selected (gpointer self);
GtkWidget *gtk_list_item_get_child (gpointer self);
void       gtk_list_item_set_child (gpointer self, GtkWidget *child);
gboolean   gtk_list_item_get_selectable (gpointer self);
void       gtk_list_item_set_selectable (gpointer self, gboolean selectable);
gboolean   gtk_list_item_get_activatable (gpointer self);
void       gtk_list_item_set_activatable (gpointer self, gboolean activatable);
gboolean   gtk_list_item_get_focusable (gpointer self);
void       gtk_list_item_set_focusable (gpointer self, gboolean focusable);
void       gtk_list_item_set_accessible_description (gpointer self, const char *description);
void       gtk_list_item_set_accessible_label (gpointer self, const char *label);

/* ---------- GtkListView, GtkGridView ---------- */
typedef enum { GTK_LIST_SCROLL_NONE = 0, GTK_LIST_SCROLL_FOCUS = 1 << 0, GTK_LIST_SCROLL_SELECT = 1 << 1 } GtkListScrollFlags;
typedef enum { GTK_LIST_TAB_ALL, GTK_LIST_TAB_ITEM, GTK_LIST_TAB_CELL } GtkListTabBehavior;
typedef struct _GtkScrollInfo GtkScrollInfo;
typedef struct _GtkListView GtkListView;
typedef struct _GtkGridView GtkGridView;
#define GTK_TYPE_LIST_VIEW   (gtk_list_view_get_type ())
#define GTK_LIST_VIEW(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_LIST_VIEW, GtkListView))
#define GTK_IS_LIST_VIEW(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_LIST_VIEW))
#define GTK_TYPE_GRID_VIEW   (gtk_grid_view_get_type ())
#define GTK_GRID_VIEW(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_GRID_VIEW, GtkGridView))
#define GTK_IS_GRID_VIEW(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_GRID_VIEW))
GType               gtk_list_view_get_type (void) G_GNUC_CONST;
GType               gtk_grid_view_get_type (void) G_GNUC_CONST;
GtkWidget          *gtk_list_view_new (GtkSelectionModel *model, GtkListItemFactory *factory);
GtkSelectionModel  *gtk_list_view_get_model (GtkListView *self);
void                gtk_list_view_set_model (GtkListView *self, GtkSelectionModel *model);
GtkListItemFactory *gtk_list_view_get_factory (GtkListView *self);
void                gtk_list_view_set_factory (GtkListView *self, GtkListItemFactory *factory);
void                gtk_list_view_set_show_separators (GtkListView *self, gboolean show_separators);
gboolean            gtk_list_view_get_show_separators (GtkListView *self);
void                gtk_list_view_set_single_click_activate (GtkListView *self, gboolean single_click_activate);
gboolean            gtk_list_view_get_single_click_activate (GtkListView *self);
void                gtk_list_view_set_enable_rubberband (GtkListView *self, gboolean enable_rubberband);
gboolean            gtk_list_view_get_enable_rubberband (GtkListView *self);
void                gtk_list_view_set_tab_behavior (GtkListView *self, GtkListTabBehavior tab_behavior);
void                gtk_list_view_scroll_to (GtkListView *self, guint pos, GtkListScrollFlags flags, GtkScrollInfo *scroll);
GtkWidget          *gtk_grid_view_new (GtkSelectionModel *model, GtkListItemFactory *factory);
GtkSelectionModel  *gtk_grid_view_get_model (GtkGridView *self);
void                gtk_grid_view_set_model (GtkGridView *self, GtkSelectionModel *model);
GtkListItemFactory *gtk_grid_view_get_factory (GtkGridView *self);
void                gtk_grid_view_set_factory (GtkGridView *self, GtkListItemFactory *factory);
guint               gtk_grid_view_get_min_columns (GtkGridView *self);
void                gtk_grid_view_set_min_columns (GtkGridView *self, guint min_columns);
guint               gtk_grid_view_get_max_columns (GtkGridView *self);
void                gtk_grid_view_set_max_columns (GtkGridView *self, guint max_columns);
void                gtk_grid_view_set_single_click_activate (GtkGridView *self, gboolean single_click_activate);
gboolean            gtk_grid_view_get_single_click_activate (GtkGridView *self);
void                gtk_grid_view_set_enable_rubberband (GtkGridView *self, gboolean enable_rubberband);
gboolean            gtk_grid_view_get_enable_rubberband (GtkGridView *self);
void                gtk_grid_view_scroll_to (GtkGridView *self, guint pos, GtkListScrollFlags flags, GtkScrollInfo *scroll);

/* ---------- GtkColumnView ---------- */
typedef struct _GtkColumnView GtkColumnView;
typedef struct _GtkColumnViewColumn GtkColumnViewColumn;
#define GTK_TYPE_COLUMN_VIEW          (gtk_column_view_get_type ())
#define GTK_COLUMN_VIEW(o)            (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_COLUMN_VIEW, GtkColumnView))
#define GTK_IS_COLUMN_VIEW(o)         (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_COLUMN_VIEW))
#define GTK_TYPE_COLUMN_VIEW_COLUMN   (gtk_column_view_column_get_type ())
#define GTK_COLUMN_VIEW_COLUMN(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_COLUMN_VIEW_COLUMN, GtkColumnViewColumn))
#define GTK_IS_COLUMN_VIEW_COLUMN(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_COLUMN_VIEW_COLUMN))
GType               gtk_column_view_get_type (void) G_GNUC_CONST;
GType               gtk_column_view_column_get_type (void) G_GNUC_CONST;
GtkWidget          *gtk_column_view_new (GtkSelectionModel *model);
GListModel         *gtk_column_view_get_columns (GtkColumnView *self);
void                gtk_column_view_append_column (GtkColumnView *self, GtkColumnViewColumn *column);
void                gtk_column_view_insert_column (GtkColumnView *self, guint position, GtkColumnViewColumn *column);
void                gtk_column_view_remove_column (GtkColumnView *self, GtkColumnViewColumn *column);
GtkSelectionModel  *gtk_column_view_get_model (GtkColumnView *self);
void                gtk_column_view_set_model (GtkColumnView *self, GtkSelectionModel *model);
gboolean            gtk_column_view_get_show_row_separators (GtkColumnView *self);
void                gtk_column_view_set_show_row_separators (GtkColumnView *self, gboolean show_row_separators);
gboolean            gtk_column_view_get_show_column_separators (GtkColumnView *self);
void                gtk_column_view_set_show_column_separators (GtkColumnView *self, gboolean show_column_separators);
gboolean            gtk_column_view_get_single_click_activate (GtkColumnView *self);
void                gtk_column_view_set_single_click_activate (GtkColumnView *self, gboolean single_click_activate);
gboolean            gtk_column_view_get_reorderable (GtkColumnView *self);
void                gtk_column_view_set_reorderable (GtkColumnView *self, gboolean reorderable);
gboolean            gtk_column_view_get_enable_rubberband (GtkColumnView *self);
void                gtk_column_view_set_enable_rubberband (GtkColumnView *self, gboolean enable_rubberband);
void                gtk_column_view_set_tab_behavior (GtkColumnView *self, GtkListTabBehavior tab_behavior);
void                gtk_column_view_sort_by_column (GtkColumnView *self, GtkColumnViewColumn *column, GtkSortType direction);
gpointer            gtk_column_view_get_sorter (GtkColumnView *self);
void                gtk_column_view_scroll_to (GtkColumnView *self, guint pos, GtkColumnViewColumn *column, GtkListScrollFlags flags, GtkScrollInfo *scroll);
GtkColumnViewColumn *gtk_column_view_column_new (const char *title, GtkListItemFactory *factory);
GtkColumnView      *gtk_column_view_column_get_column_view (GtkColumnViewColumn *self);
const char         *gtk_column_view_column_get_title (GtkColumnViewColumn *self);
void                gtk_column_view_column_set_title (GtkColumnViewColumn *self, const char *title);
const char         *gtk_column_view_column_get_id (GtkColumnViewColumn *self);
void                gtk_column_view_column_set_id (GtkColumnViewColumn *self, const char *id);
GtkListItemFactory *gtk_column_view_column_get_factory (GtkColumnViewColumn *self);
void                gtk_column_view_column_set_factory (GtkColumnViewColumn *self, GtkListItemFactory *factory);
int                 gtk_column_view_column_get_fixed_width (GtkColumnViewColumn *self);
void                gtk_column_view_column_set_fixed_width (GtkColumnViewColumn *self, int fixed_width);
gboolean            gtk_column_view_column_get_expand (GtkColumnViewColumn *self);
void                gtk_column_view_column_set_expand (GtkColumnViewColumn *self, gboolean expand);
gboolean            gtk_column_view_column_get_resizable (GtkColumnViewColumn *self);
void                gtk_column_view_column_set_resizable (GtkColumnViewColumn *self, gboolean resizable);
gboolean            gtk_column_view_column_get_visible (GtkColumnViewColumn *self);
void                gtk_column_view_column_set_visible (GtkColumnViewColumn *self, gboolean visible);
gpointer            gtk_column_view_column_get_sorter (GtkColumnViewColumn *self);
void                gtk_column_view_column_set_sorter (GtkColumnViewColumn *self, gpointer sorter);
void                gtk_column_view_column_set_header_menu (GtkColumnViewColumn *self, GMenuModel *menu);

/* GTK 4 programs mean GTK 4's GtkListItem (GTK 1's has the same name) */
#if GTKQT_API_VERSION >= 4
#undef GTK_TYPE_LIST_ITEM
#undef GTK_LIST_ITEM
#undef GTK_IS_LIST_ITEM
#define GTK_TYPE_LIST_ITEM   (gtkqt_list_item4_get_type ())
#define GTK_LIST_ITEM(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_LIST_ITEM, GtkListItem))
#define GTK_IS_LIST_ITEM(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_LIST_ITEM))
#endif

G_END_DECLS

#endif
