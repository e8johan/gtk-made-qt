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

/* ---------- GtkExpression ---------- */
typedef struct _GtkExpression GtkExpression;
typedef struct _GtkExpressionWatch GtkExpressionWatch;
typedef void (*GtkExpressionNotify) (gpointer user_data);
#define GTK_TYPE_EXPRESSION (gtk_expression_get_type ())
#define GTK_IS_EXPRESSION(e) ((e) != NULL)
GType          gtk_expression_get_type (void) G_GNUC_CONST;
GtkExpression *gtk_expression_ref (GtkExpression *self);
void           gtk_expression_unref (GtkExpression *self);
GType          gtk_expression_get_value_type (GtkExpression *self);
gboolean       gtk_expression_is_static (GtkExpression *self);
gboolean       gtk_expression_evaluate (GtkExpression *self, gpointer this_, GValue *value);
GtkExpressionWatch *gtk_expression_watch (GtkExpression *self, gpointer this_, GtkExpressionNotify notify, gpointer user_data,
                                          GDestroyNotify user_destroy);
GtkExpressionWatch *gtk_expression_bind (GtkExpression *self, gpointer target, const char *property, gpointer this_);
GtkExpressionWatch *gtk_expression_watch_ref (GtkExpressionWatch *watch);
void           gtk_expression_watch_unref (GtkExpressionWatch *watch);
gboolean       gtk_expression_watch_evaluate (GtkExpressionWatch *watch, GValue *value);
void           gtk_expression_watch_unwatch (GtkExpressionWatch *watch);
GtkExpression *gtk_property_expression_new (GType this_type, GtkExpression *expression, const char *property_name);
GtkExpression *gtk_property_expression_new_for_pspec (GtkExpression *expression, GParamSpec *pspec);
GtkExpression *gtk_property_expression_get_expression (GtkExpression *expression);
GParamSpec    *gtk_property_expression_get_pspec (GtkExpression *expression);
GtkExpression *gtk_constant_expression_new (GType value_type, ...);
GtkExpression *gtk_constant_expression_new_for_value (const GValue *value);
const GValue  *gtk_constant_expression_get_value (GtkExpression *expression);
GtkExpression *gtk_object_expression_new (GObject *object);
GObject       *gtk_object_expression_get_object (GtkExpression *expression);
GtkExpression *gtk_closure_expression_new (GType value_type, GClosure *closure, guint n_params, GtkExpression **params);
GtkExpression *gtk_cclosure_expression_new (GType value_type, GClosureMarshal marshal, guint n_params, GtkExpression **params,
                                            GCallback callback_func, gpointer user_data, GClosureNotify user_destroy);
void           gtk_value_set_expression (GValue *value, GtkExpression *expression);
void           gtk_value_take_expression (GValue *value, GtkExpression *expression);
GtkExpression *gtk_value_get_expression (const GValue *value);
GtkExpression *gtk_value_dup_expression (const GValue *value);
GParamSpec    *gtk_param_spec_expression (const char *name, const char *nick, const char *blurb, GParamFlags flags);

/* ---------- sorters ---------- */
typedef enum { GTK_ORDERING_SMALLER = -1, GTK_ORDERING_EQUAL = 0, GTK_ORDERING_LARGER = 1 } GtkOrdering;
typedef enum { GTK_SORTER_ORDER_PARTIAL, GTK_SORTER_ORDER_NONE, GTK_SORTER_ORDER_TOTAL } GtkSorterOrder;
typedef enum { GTK_SORTER_CHANGE_DIFFERENT, GTK_SORTER_CHANGE_INVERTED, GTK_SORTER_CHANGE_LESS_STRICT,
               GTK_SORTER_CHANGE_MORE_STRICT } GtkSorterChange;
typedef enum { GTK_COLLATION_NONE, GTK_COLLATION_UNICODE, GTK_COLLATION_FILENAME } GtkCollation;
GtkOrdering gtk_ordering_from_cmpfunc (int cmpfunc_result);
typedef struct _GtkSorter { GObject parent_instance; } GtkSorter;
typedef struct {
  GObjectClass parent_class;
  GtkOrdering    (*compare) (GtkSorter *self, gpointer item1, gpointer item2);
  GtkSorterOrder (*get_order) (GtkSorter *self);
  gpointer padding[8];
} GtkSorterClass;
typedef struct _GtkCustomSorter GtkCustomSorter;
typedef struct _GtkStringSorter GtkStringSorter;
typedef struct _GtkNumericSorter GtkNumericSorter;
typedef struct _GtkMultiSorter GtkMultiSorter;
typedef struct _GtkColumnViewSorter GtkColumnViewSorter;
typedef struct _GtkSortListModel GtkSortListModel;
#define GTK_TYPE_SORTER              (gtk_sorter_get_type ())
#define GTK_SORTER(o)                (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SORTER, GtkSorter))
#define GTK_IS_SORTER(o)             (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SORTER))
#define GTK_SORTER_CLASS(k)          (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_SORTER, GtkSorterClass))
#define GTK_SORTER_GET_CLASS(o)      (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_SORTER, GtkSorterClass))
#define GTK_TYPE_CUSTOM_SORTER       (gtk_custom_sorter_get_type ())
#define GTK_CUSTOM_SORTER(o)         (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_CUSTOM_SORTER, GtkCustomSorter))
#define GTK_TYPE_STRING_SORTER       (gtk_string_sorter_get_type ())
#define GTK_STRING_SORTER(o)         (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_STRING_SORTER, GtkStringSorter))
#define GTK_TYPE_NUMERIC_SORTER      (gtk_numeric_sorter_get_type ())
#define GTK_NUMERIC_SORTER(o)        (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_NUMERIC_SORTER, GtkNumericSorter))
#define GTK_TYPE_MULTI_SORTER        (gtk_multi_sorter_get_type ())
#define GTK_MULTI_SORTER(o)          (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_MULTI_SORTER, GtkMultiSorter))
#define GTK_TYPE_COLUMN_VIEW_SORTER  (gtk_column_view_sorter_get_type ())
#define GTK_COLUMN_VIEW_SORTER(o)    (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_COLUMN_VIEW_SORTER, GtkColumnViewSorter))
#define GTK_IS_COLUMN_VIEW_SORTER(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_COLUMN_VIEW_SORTER))
#define GTK_TYPE_SORT_LIST_MODEL     (gtk_sort_list_model_get_type ())
#define GTK_SORT_LIST_MODEL(o)       (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_SORT_LIST_MODEL, GtkSortListModel))
#define GTK_IS_SORT_LIST_MODEL(o)    (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_SORT_LIST_MODEL))
GType          gtk_sorter_get_type (void) G_GNUC_CONST;
GType          gtk_custom_sorter_get_type (void) G_GNUC_CONST;
GType          gtk_string_sorter_get_type (void) G_GNUC_CONST;
GType          gtk_numeric_sorter_get_type (void) G_GNUC_CONST;
GType          gtk_multi_sorter_get_type (void) G_GNUC_CONST;
GType          gtk_column_view_sorter_get_type (void) G_GNUC_CONST;
GType          gtk_sort_list_model_get_type (void) G_GNUC_CONST;
GtkOrdering    gtk_sorter_compare (GtkSorter *self, gpointer item1, gpointer item2);
GtkSorterOrder gtk_sorter_get_order (GtkSorter *self);
void           gtk_sorter_changed (GtkSorter *self, GtkSorterChange change);
GtkCustomSorter *gtk_custom_sorter_new (GCompareDataFunc sort_func, gpointer user_data, GDestroyNotify user_destroy);
void           gtk_custom_sorter_set_sort_func (GtkCustomSorter *self, GCompareDataFunc sort_func, gpointer user_data, GDestroyNotify user_destroy);
GtkStringSorter *gtk_string_sorter_new (GtkExpression *expression);
GtkExpression *gtk_string_sorter_get_expression (GtkStringSorter *self);
void           gtk_string_sorter_set_expression (GtkStringSorter *self, GtkExpression *expression);
gboolean       gtk_string_sorter_get_ignore_case (GtkStringSorter *self);
void           gtk_string_sorter_set_ignore_case (GtkStringSorter *self, gboolean ignore_case);
GtkCollation   gtk_string_sorter_get_collation (GtkStringSorter *self);
void           gtk_string_sorter_set_collation (GtkStringSorter *self, GtkCollation collation);
GtkNumericSorter *gtk_numeric_sorter_new (GtkExpression *expression);
GtkExpression *gtk_numeric_sorter_get_expression (GtkNumericSorter *self);
void           gtk_numeric_sorter_set_expression (GtkNumericSorter *self, GtkExpression *expression);
GtkSortType    gtk_numeric_sorter_get_sort_order (GtkNumericSorter *self);
void           gtk_numeric_sorter_set_sort_order (GtkNumericSorter *self, GtkSortType sort_order);
GtkMultiSorter *gtk_multi_sorter_new (void);
void           gtk_multi_sorter_append (GtkMultiSorter *self, GtkSorter *sorter);
void           gtk_multi_sorter_remove (GtkMultiSorter *self, guint position);
gpointer       gtk_column_view_sorter_get_primary_sort_column (GtkColumnViewSorter *self);
GtkSortType    gtk_column_view_sorter_get_primary_sort_order (GtkColumnViewSorter *self);
guint          gtk_column_view_sorter_get_n_sort_columns (GtkColumnViewSorter *self);
gpointer       gtk_column_view_sorter_get_nth_sort_column (GtkColumnViewSorter *self, guint position, GtkSortType *sort_order);
GtkSortListModel *gtk_sort_list_model_new (GListModel *model, GtkSorter *sorter);
void           gtk_sort_list_model_set_sorter (GtkSortListModel *self, GtkSorter *sorter);
GtkSorter     *gtk_sort_list_model_get_sorter (GtkSortListModel *self);
void           gtk_sort_list_model_set_section_sorter (GtkSortListModel *self, GtkSorter *sorter);
GtkSorter     *gtk_sort_list_model_get_section_sorter (GtkSortListModel *self);
void           gtk_sort_list_model_set_model (GtkSortListModel *self, GListModel *model);
GListModel    *gtk_sort_list_model_get_model (GtkSortListModel *self);
void           gtk_sort_list_model_set_incremental (GtkSortListModel *self, gboolean incremental);
gboolean       gtk_sort_list_model_get_incremental (GtkSortListModel *self);
guint          gtk_sort_list_model_get_pending (GtkSortListModel *self);

/* ---------- filters ---------- */
typedef enum { GTK_FILTER_MATCH_SOME = 0, GTK_FILTER_MATCH_NONE, GTK_FILTER_MATCH_ALL } GtkFilterMatch;
typedef enum { GTK_FILTER_CHANGE_DIFFERENT = 0, GTK_FILTER_CHANGE_LESS_STRICT, GTK_FILTER_CHANGE_MORE_STRICT } GtkFilterChange;
typedef enum { GTK_STRING_FILTER_MATCH_MODE_EXACT, GTK_STRING_FILTER_MATCH_MODE_SUBSTRING, GTK_STRING_FILTER_MATCH_MODE_PREFIX } GtkStringFilterMatchMode;
typedef gboolean (*GtkCustomFilterFunc) (gpointer item, gpointer user_data);
typedef struct _GtkFilter { GObject parent_instance; } GtkFilter;
typedef struct {
  GObjectClass parent_class;
  gboolean       (*match) (GtkFilter *self, gpointer item);
  GtkFilterMatch (*get_strictness) (GtkFilter *self);
  gpointer padding[8];
} GtkFilterClass;
typedef struct _GtkCustomFilter GtkCustomFilter;
typedef struct _GtkStringFilter GtkStringFilter;
typedef struct _GtkBoolFilter GtkBoolFilter;
typedef struct _GtkMultiFilter GtkMultiFilter;
typedef struct _GtkMultiFilter GtkEveryFilter;
typedef struct _GtkMultiFilter GtkAnyFilter;
typedef struct _GtkFilterListModel GtkFilterListModel;
#define GTK_TYPE_FILTER              (gtk_filter_get_type ())
#define GTK_FILTER(o)                (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_FILTER, GtkFilter))
#define GTK_IS_FILTER(o)             (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_FILTER))
#define GTK_FILTER_CLASS(k)          (G_TYPE_CHECK_CLASS_CAST ((k), GTK_TYPE_FILTER, GtkFilterClass))
#define GTK_FILTER_GET_CLASS(o)      (G_TYPE_INSTANCE_GET_CLASS ((o), GTK_TYPE_FILTER, GtkFilterClass))
#define GTK_TYPE_CUSTOM_FILTER       (gtk_custom_filter_get_type ())
#define GTK_CUSTOM_FILTER(o)         (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_CUSTOM_FILTER, GtkCustomFilter))
#define GTK_TYPE_STRING_FILTER       (gtk_string_filter_get_type ())
#define GTK_STRING_FILTER(o)         (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_STRING_FILTER, GtkStringFilter))
#define GTK_TYPE_BOOL_FILTER         (gtk_bool_filter_get_type ())
#define GTK_BOOL_FILTER(o)           (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_BOOL_FILTER, GtkBoolFilter))
#define GTK_TYPE_MULTI_FILTER        (gtk_multi_filter_get_type ())
#define GTK_MULTI_FILTER(o)          (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_MULTI_FILTER, GtkMultiFilter))
#define GTK_TYPE_EVERY_FILTER        (gtk_every_filter_get_type ())
#define GTK_TYPE_ANY_FILTER          (gtk_any_filter_get_type ())
#define GTK_TYPE_FILTER_LIST_MODEL   (gtk_filter_list_model_get_type ())
#define GTK_FILTER_LIST_MODEL(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_FILTER_LIST_MODEL, GtkFilterListModel))
#define GTK_IS_FILTER_LIST_MODEL(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_FILTER_LIST_MODEL))
GType          gtk_filter_get_type (void) G_GNUC_CONST;
GType          gtk_custom_filter_get_type (void) G_GNUC_CONST;
GType          gtk_string_filter_get_type (void) G_GNUC_CONST;
GType          gtk_bool_filter_get_type (void) G_GNUC_CONST;
GType          gtk_multi_filter_get_type (void) G_GNUC_CONST;
GType          gtk_every_filter_get_type (void) G_GNUC_CONST;
GType          gtk_any_filter_get_type (void) G_GNUC_CONST;
GType          gtk_filter_list_model_get_type (void) G_GNUC_CONST;
gboolean       gtk_filter_match (GtkFilter *self, gpointer item);
GtkFilterMatch gtk_filter_get_strictness (GtkFilter *self);
void           gtk_filter_changed (GtkFilter *self, GtkFilterChange change);
GtkCustomFilter *gtk_custom_filter_new (GtkCustomFilterFunc match_func, gpointer user_data, GDestroyNotify user_destroy);
void           gtk_custom_filter_set_filter_func (GtkCustomFilter *self, GtkCustomFilterFunc match_func, gpointer user_data, GDestroyNotify user_destroy);
GtkStringFilter *gtk_string_filter_new (GtkExpression *expression);
const char    *gtk_string_filter_get_search (GtkStringFilter *self);
void           gtk_string_filter_set_search (GtkStringFilter *self, const char *search);
GtkExpression *gtk_string_filter_get_expression (GtkStringFilter *self);
void           gtk_string_filter_set_expression (GtkStringFilter *self, GtkExpression *expression);
gboolean       gtk_string_filter_get_ignore_case (GtkStringFilter *self);
void           gtk_string_filter_set_ignore_case (GtkStringFilter *self, gboolean ignore_case);
GtkStringFilterMatchMode gtk_string_filter_get_match_mode (GtkStringFilter *self);
void           gtk_string_filter_set_match_mode (GtkStringFilter *self, GtkStringFilterMatchMode mode);
GtkBoolFilter *gtk_bool_filter_new (GtkExpression *expression);
GtkExpression *gtk_bool_filter_get_expression (GtkBoolFilter *self);
void           gtk_bool_filter_set_expression (GtkBoolFilter *self, GtkExpression *expression);
gboolean       gtk_bool_filter_get_invert (GtkBoolFilter *self);
void           gtk_bool_filter_set_invert (GtkBoolFilter *self, gboolean invert);
void           gtk_multi_filter_append (GtkMultiFilter *self, GtkFilter *filter);
void           gtk_multi_filter_remove (GtkMultiFilter *self, guint position);
GtkEveryFilter *gtk_every_filter_new (void);
GtkAnyFilter  *gtk_any_filter_new (void);
GtkFilterListModel *gtk_filter_list_model_new (GListModel *model, GtkFilter *filter);
void           gtk_filter_list_model_set_filter (GtkFilterListModel *self, GtkFilter *filter);
GtkFilter     *gtk_filter_list_model_get_filter (GtkFilterListModel *self);
void           gtk_filter_list_model_set_model (GtkFilterListModel *self, GListModel *model);
GListModel    *gtk_filter_list_model_get_model (GtkFilterListModel *self);
void           gtk_filter_list_model_set_incremental (GtkFilterListModel *self, gboolean incremental);
gboolean       gtk_filter_list_model_get_incremental (GtkFilterListModel *self);
guint          gtk_filter_list_model_get_pending (GtkFilterListModel *self);

/* ---------- trees of rows ---------- */
typedef struct _GtkTreeListModel GtkTreeListModel;
typedef struct _GtkTreeListRow GtkTreeListRow;
typedef struct _GtkTreeExpander GtkTreeExpander;
typedef GListModel *(*GtkTreeListModelCreateModelFunc) (gpointer item, gpointer user_data);
#define GTK_TYPE_TREE_LIST_MODEL   (gtk_tree_list_model_get_type ())
#define GTK_TREE_LIST_MODEL(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TREE_LIST_MODEL, GtkTreeListModel))
#define GTK_IS_TREE_LIST_MODEL(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TREE_LIST_MODEL))
#define GTK_TYPE_TREE_LIST_ROW     (gtk_tree_list_row_get_type ())
#define GTK_TREE_LIST_ROW(o)       (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TREE_LIST_ROW, GtkTreeListRow))
#define GTK_IS_TREE_LIST_ROW(o)    (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TREE_LIST_ROW))
#define GTK_TYPE_TREE_EXPANDER     (gtk_tree_expander_get_type ())
#define GTK_TREE_EXPANDER(o)       (G_TYPE_CHECK_INSTANCE_CAST ((o), GTK_TYPE_TREE_EXPANDER, GtkTreeExpander))
#define GTK_IS_TREE_EXPANDER(o)    (G_TYPE_CHECK_INSTANCE_TYPE ((o), GTK_TYPE_TREE_EXPANDER))
GType             gtk_tree_list_model_get_type (void) G_GNUC_CONST;
GType             gtk_tree_list_row_get_type (void) G_GNUC_CONST;
GType             gtk_tree_expander_get_type (void) G_GNUC_CONST;
GtkTreeListModel *gtk_tree_list_model_new (GListModel *root, gboolean passthrough, gboolean autoexpand,
                                           GtkTreeListModelCreateModelFunc create_func, gpointer user_data, GDestroyNotify user_destroy);
GListModel       *gtk_tree_list_model_get_model (GtkTreeListModel *self);
gboolean          gtk_tree_list_model_get_passthrough (GtkTreeListModel *self);
void              gtk_tree_list_model_set_autoexpand (GtkTreeListModel *self, gboolean autoexpand);
gboolean          gtk_tree_list_model_get_autoexpand (GtkTreeListModel *self);
GtkTreeListRow   *gtk_tree_list_model_get_child_row (GtkTreeListModel *self, guint position);
GtkTreeListRow   *gtk_tree_list_model_get_row (GtkTreeListModel *self, guint position);
gpointer          gtk_tree_list_row_get_item (GtkTreeListRow *self);
void              gtk_tree_list_row_set_expanded (GtkTreeListRow *self, gboolean expanded);
gboolean          gtk_tree_list_row_get_expanded (GtkTreeListRow *self);
gboolean          gtk_tree_list_row_is_expandable (GtkTreeListRow *self);
guint             gtk_tree_list_row_get_position (GtkTreeListRow *self);
guint             gtk_tree_list_row_get_depth (GtkTreeListRow *self);
GListModel       *gtk_tree_list_row_get_children (GtkTreeListRow *self);
GtkTreeListRow   *gtk_tree_list_row_get_parent (GtkTreeListRow *self);
GtkTreeListRow   *gtk_tree_list_row_get_child_row (GtkTreeListRow *self, guint position);
GtkWidget        *gtk_tree_expander_new (void);
GtkWidget        *gtk_tree_expander_get_child (GtkTreeExpander *self);
void              gtk_tree_expander_set_child (GtkTreeExpander *self, GtkWidget *child);
gpointer          gtk_tree_expander_get_item (GtkTreeExpander *self);
GtkTreeListRow   *gtk_tree_expander_get_list_row (GtkTreeExpander *self);
void              gtk_tree_expander_set_list_row (GtkTreeExpander *self, GtkTreeListRow *list_row);
gboolean          gtk_tree_expander_get_indent_for_icon (GtkTreeExpander *self);
void              gtk_tree_expander_set_indent_for_icon (GtkTreeExpander *self, gboolean indent_for_icon);
gboolean          gtk_tree_expander_get_indent_for_depth (GtkTreeExpander *self);
void              gtk_tree_expander_set_indent_for_depth (GtkTreeExpander *self, gboolean indent_for_depth);
gboolean          gtk_tree_expander_get_hide_expander (GtkTreeExpander *self);
void              gtk_tree_expander_set_hide_expander (GtkTreeExpander *self, gboolean hide_expander);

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
