/* GTK 2 class hooks programs fill in: a container class's own child
 * properties (set_child_property / get_child_property, child-notify held
 * back while frozen), the widget's modifier style (GtkRcStyle), the
 * scale button's value_changed, show_all through the class, the option
 * menu's public menu field and the link button URI hook. */
#include <gtk/gtk.h>
#include <stdio.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf (stderr, "%s:%d: FAILED: %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

/* a frame computing its own requisition, as GIMP's GimpFrame: the label
 * widget, 2px, and the child only when visible */
typedef struct { GtkFrame parent; } MyFrame;
typedef struct { GtkFrameClass parent_class; } MyFrameClass;
G_DEFINE_TYPE (MyFrame, my_frame, GTK_TYPE_FRAME)
static void my_frame_size_request (GtkWidget *w, GtkRequisition *r)
{
  GtkWidget *l = gtk_frame_get_label_widget (GTK_FRAME (w)), *c = gtk_bin_get_child (GTK_BIN (w));
  r->width = r->height = 0;
  if (l) gtk_widget_size_request (l, r);
  r->height += 2;
  if (c && gtk_widget_get_visible (c)) { GtkRequisition cr; gtk_widget_size_request (c, &cr); r->height += cr.height; }
}
static void my_frame_class_init (MyFrameClass *k) { GTK_WIDGET_CLASS (k)->size_request = my_frame_size_request; }
static void my_frame_init (MyFrame *f) { (void) f; }

/* a container placing its child itself (GIMP's overlay box): allocated
 * again when a child is added or shown, as GTK queues a resize then */
typedef struct { GtkContainer parent; GtkWidget *child; int allocs; } MyOverlay;
typedef struct { GtkContainerClass parent_class; } MyOverlayClass;
G_DEFINE_TYPE (MyOverlay, my_overlay, GTK_TYPE_CONTAINER)
static void my_overlay_size_allocate (GtkWidget *w, GtkAllocation *a)
{
  MyOverlay *o = (MyOverlay *) w;
  w->allocation = *a;
  o->allocs++;
  if (o->child && gtk_widget_get_visible (o->child)) {
    GtkAllocation ca = { a->x + 10, a->y + 10, 50, 20 };
    gtk_widget_size_allocate (o->child, &ca);
  }
}
static void my_overlay_forall (GtkContainer *c, gboolean inc, GtkCallback cb, gpointer d)
{
  (void) inc;
  MyOverlay *o = (MyOverlay *) c;
  if (o->child) cb (o->child, d);
}
static void my_overlay_remove (GtkContainer *c, GtkWidget *child)
{
  MyOverlay *o = (MyOverlay *) c;
  if (o->child == child) { gtk_widget_unparent (child); o->child = NULL; }
}
static void my_overlay_class_init (MyOverlayClass *k)
{
  GTK_WIDGET_CLASS (k)->size_allocate = my_overlay_size_allocate;
  GTK_CONTAINER_CLASS (k)->forall = my_overlay_forall;
  GTK_CONTAINER_CLASS (k)->remove = my_overlay_remove;
}
static void my_overlay_init (MyOverlay *o) { gtk_widget_set_has_window (GTK_WIDGET (o), TRUE); }

/* a box with a "weight" child property of its own */
typedef struct { GtkVBox parent; } MyBox;
typedef struct { GtkVBoxClass parent_class; } MyBoxClass;
G_DEFINE_TYPE (MyBox, my_box, GTK_TYPE_VBOX)
enum { CHILD_PROP_0, CHILD_PROP_WEIGHT };
static void my_box_set_child_property (GtkContainer *c, GtkWidget *child, guint id, const GValue *v, GParamSpec *ps)
{
  (void) c; (void) ps;
  if (id == CHILD_PROP_WEIGHT) g_object_set_data (G_OBJECT (child), "weight", GINT_TO_POINTER (g_value_get_int (v)));
}
static void my_box_get_child_property (GtkContainer *c, GtkWidget *child, guint id, GValue *v, GParamSpec *ps)
{
  (void) c; (void) ps;
  if (id == CHILD_PROP_WEIGHT) g_value_set_int (v, GPOINTER_TO_INT (g_object_get_data (G_OBJECT (child), "weight")));
}
static int show_all_calls;
static void my_box_show_all (GtkWidget *w)
{
  show_all_calls++;
  gtk_widget_show (w);   /* only itself, not its children */
}
static void my_box_class_init (MyBoxClass *k)
{
  GtkContainerClass *cc = GTK_CONTAINER_CLASS (k);
  cc->set_child_property = my_box_set_child_property;
  cc->get_child_property = my_box_get_child_property;
  GTK_WIDGET_CLASS (k)->show_all = my_box_show_all;
  gtk_container_class_install_child_property (cc, CHILD_PROP_WEIGHT,
      g_param_spec_int ("weight", "Weight", "", 0, 100, 0, G_PARAM_READWRITE));
}
static void my_box_init (MyBox *b) { (void) b; }

static int notifies;
static void child_notify_cb (GtkWidget *w, GParamSpec *ps, gpointer d)
{
  (void) w; (void) d;
  if (!strcmp (ps->name, "weight")) notifies++;
}

/* value_changed class closure of a scale button subclass */
typedef struct { GtkScaleButton parent; } MyScale;
typedef struct { GtkScaleButtonClass parent_class; } MyScaleClass;
G_DEFINE_TYPE (MyScale, my_scale, GTK_TYPE_SCALE_BUTTON)
static double last_value = -1;
static void my_scale_value_changed (GtkScaleButton *b, gdouble v) { (void) b; last_value = v; }
static void my_scale_class_init (MyScaleClass *k) { GTK_SCALE_BUTTON_CLASS (k)->value_changed = my_scale_value_changed; }
static void my_scale_init (MyScale *s) { (void) s; }

static char *hooked_uri;
static void uri_hook (GtkLinkButton *b, const gchar *link, gpointer d)
{
  (void) b; (void) d;
  g_free (hooked_uri);
  hooked_uri = g_strdup (link);
}

static int combo_changes;
static void combo_changed_cb (GtkComboBox *c, gpointer d) { (void) c; (void) d; combo_changes++; }

static guint pixel_at (GtkWidget *w, int x, int y)
{
  GdkPixbuf *pb = gdk_pixbuf_get_from_drawable (NULL, gtk_widget_get_window (w), NULL, x, y, 0, 0, 1, 1);
  if (!pb) return 0;
  const guchar *d = gdk_pixbuf_get_pixels (pb);
  guint v = (d[0] << 16) | (d[1] << 8) | d[2];
  g_object_unref (pb);
  return v;
}
static gboolean quit_soon (gpointer d) { (void) d; gtk_main_quit (); return FALSE; }

/* an event box set SELECTED shows bg[SELECTED], also when its theme's
 * colours come later; the label inside paints no bg[NORMAL] over it (a
 * label has no window); GIMP 2.10's Preferences page header */
static int test_state_colours (void)
{
  gtk_rc_parse_string ("style \"gtkqt-state-test\" { bg[NORMAL] = \"#404040\" bg[SELECTED] = \"#808080\" }\n"
                       "widget \"*statetest*\" style \"gtkqt-state-test\"\n");
  GtkWidget *win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  GtkWidget *e = gtk_event_box_new ();
  gtk_widget_set_name (e, "statetest");
  gtk_widget_set_state (e, GTK_STATE_SELECTED);
  gtk_container_add (GTK_CONTAINER (win), e);
  GtkWidget *l = gtk_label_new ("header");
  gtk_misc_set_alignment (GTK_MISC (l), 0, 0.5);
  gtk_container_add (GTK_CONTAINER (e), l);
  gtk_widget_set_size_request (win, 200, 40);
  gtk_widget_show_all (win);
  g_timeout_add (300, quit_soon, NULL);
  gtk_main ();
  CHECK (pixel_at (e, 190, 2) == 0x808080);
  gtk_widget_set_state (e, GTK_STATE_NORMAL);
  g_timeout_add (100, quit_soon, NULL);
  gtk_main ();
  CHECK (pixel_at (e, 190, 2) == 0x404040);
  gtk_widget_destroy (win);
  return 0;
}

/* a GTK 2 scale subclass drawing over itself (GIMP's colour scales): a
 * range has no window, so it draws at its allocation in its parent's
 * window, over the slider, and its trough is as thick as the slider */
static gboolean draw_scale_on_surface;
typedef GtkScale DrawScale;
typedef GtkScaleClass DrawScaleClass;
G_DEFINE_TYPE (DrawScale, draw_scale, GTK_TYPE_SCALE)
static void draw_scale_init (DrawScale *s) { (void) s; }
static gboolean draw_scale_expose (GtkWidget *w, GdkEventExpose *e)
{
  (void) e;
  GdkRectangle r;
  gtk_range_get_range_rect (GTK_RANGE (w), &r);
  cairo_t *cr = gdk_cairo_create (gtk_widget_get_window (w));
  cairo_set_source_rgb (cr, 1, 0, 0);
  cairo_rectangle (cr, w->allocation.x + r.x + 10, w->allocation.y + r.y, 40, r.height);
  cairo_fill (cr);
  /* (the point drawn lies on the surface the drawing goes to) */
  double x = w->allocation.x + r.x + 30, y = w->allocation.y + r.y + r.height / 2;
  cairo_user_to_device (cr, &x, &y);
  cairo_surface_t *t = cairo_get_target (cr);
  double sx = 1, sy = 1;
  cairo_surface_get_device_scale (t, &sx, &sy);
  if (cairo_surface_get_type (t) == CAIRO_SURFACE_TYPE_IMAGE && x >= 0 && y >= 0
      && x < cairo_image_surface_get_width (t) && y < cairo_image_surface_get_height (t))
    draw_scale_on_surface = TRUE;
  cairo_destroy (cr);
  return FALSE;
}
static void draw_scale_class_init (DrawScaleClass *k) { GTK_WIDGET_CLASS (k)->expose_event = draw_scale_expose; }

static int test_scale_draws_over (void)
{
  GtkWidget *win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  GtkWidget *box = gtk_hbox_new (FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), gtk_label_new ("A long label first"), FALSE, FALSE, 0);
  GtkWidget *sc = g_object_new (draw_scale_get_type (), "orientation", GTK_ORIENTATION_HORIZONTAL, "draw-value", FALSE,
                                "adjustment", gtk_adjustment_new (0, 0, 100, 1, 10, 0), NULL);
  gtk_box_pack_start (GTK_BOX (box), sc, TRUE, TRUE, 0);
  gtk_container_add (GTK_CONTAINER (win), box);
  gtk_widget_set_size_request (win, 300, 30);
  gtk_widget_show_all (win);
  g_timeout_add (300, quit_soon, NULL);
  gtk_main ();
  CHECK (!gtk_widget_get_has_window (sc));
  GdkRectangle r;
  gtk_range_get_range_rect (GTK_RANGE (sc), &r);
  CHECK (r.height >= 10);
  CHECK (sc->allocation.x > 20);
  CHECK (draw_scale_on_surface);
  gtk_widget_destroy (win);
  return 0;
}

/* a UI manager with add-tearoffs puts a tear-off item first in its menus
 * and popups, as GTK 2 does (GIMP's menus) */
static int test_tearoffs (void)
{
  GtkUIManager *m = gtk_ui_manager_new ();
  GtkActionGroup *g = gtk_action_group_new ("g");
  GtkActionEntry e[] = { { "file", NULL, "_File" }, { "quit", NULL, "_Quit" } };
  gtk_action_group_add_actions (g, e, 2, NULL);
  gtk_ui_manager_insert_action_group (m, g, 0);
  gtk_ui_manager_set_add_tearoffs (m, TRUE);
  CHECK (gtk_ui_manager_add_ui_from_string (m,
    "<menubar name='mb'><menu action='file'><menuitem action='quit'/></menu></menubar>"
    "<popup name='p'><menuitem action='quit'/></popup>", -1, NULL));
  GtkWidget *item = gtk_ui_manager_get_widget (m, "/mb/file");
  CHECK (item && GTK_IS_MENU_ITEM (item));
  GList *kids = gtk_container_get_children (GTK_CONTAINER (gtk_menu_item_get_submenu (GTK_MENU_ITEM (item))));
  CHECK (kids && GTK_IS_TEAROFF_MENU_ITEM (kids->data));
  g_list_free (kids);
  kids = gtk_container_get_children (GTK_CONTAINER (gtk_ui_manager_get_widget (m, "/p")));
  CHECK (kids && GTK_IS_TEAROFF_MENU_ITEM (kids->data) && kids->next);
  g_list_free (kids);
  return 0;
}

/* widget tab labels with GTK 2 tab borders stay inside their own tabs when
 * the current page changes (Qt places the two tabs' widgets itself then:
 * GIMP's dock tabs overlapped) */
static int test_tab_widgets (void)
{
  GtkWidget *w = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  GtkWidget *nb = gtk_notebook_new ();
  g_object_set (nb, "tab-border", 1, NULL);
  GtkWidget *tabs[4];
  for (int i = 0; i < 4; i++) {
    tabs[i] = gtk_image_new_from_stock (GTK_STOCK_OPEN, GTK_ICON_SIZE_MENU);
    gtk_notebook_append_page (GTK_NOTEBOOK (nb), gtk_label_new ("page"), tabs[i]);
  }
  gtk_container_add (GTK_CONTAINER (w), nb);
  gtk_window_set_default_size (GTK_WINDOW (w), 200, 100);
  gtk_widget_show_all (w);
  for (int k = 0; k < 2; k++) {
    gtk_notebook_set_current_page (GTK_NOTEBOOK (nb), k ? 2 : 0);
    for (int i = 0; i < 30; i++) { while (gtk_events_pending ()) gtk_main_iteration (); g_usleep (5000); }
    for (int i = 0; i < 3; i++) {
      GtkAllocation a, b;
      gtk_widget_get_allocation (tabs[i], &a);
      gtk_widget_get_allocation (tabs[i + 1], &b);
      CHECK (a.width > 0 && a.x + a.width <= b.x);
    }
  }
  gtk_widget_destroy (w);
  return 0;
}

/* GIMP 2.10's dock and colour dialog details: an entry's picture icon at
 * its own size; insensitive text embossed (a white copy, GTK 2's default
 * engine); a radio button without a label sized as GTK's (indicator,
 * spacing, focus room); a radio drawn as a toggle as narrow as its label;
 * a scale's minimum slider size its slider's length */
static int test_gimp_details (void)
{
  GtkWidget *win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  GtkWidget *box = gtk_vbox_new (FALSE, 2);
  gtk_container_add (GTK_CONTAINER (win), box);
  GtkWidget *e = gtk_entry_new ();
  GdkPixbuf *red = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, 8, 8);
  gdk_pixbuf_fill (red, 0xff0000ff);
  gtk_entry_set_icon_from_pixbuf (GTK_ENTRY (e), GTK_ENTRY_ICON_SECONDARY, red);
  gtk_box_pack_start (GTK_BOX (box), e, FALSE, FALSE, 0);
  GtkWidget *bare = gtk_radio_button_new (NULL);
  gtk_box_pack_start (GTK_BOX (box), bare, FALSE, FALSE, 0);
  GtkWidget *tog = gtk_radio_button_new_with_label (NULL, "0..100");
  gtk_toggle_button_set_mode (GTK_TOGGLE_BUTTON (tog), FALSE);
  gtk_box_pack_start (GTK_BOX (box), tog, FALSE, FALSE, 0);
  GtkWidget *sc = gtk_hscale_new_with_range (0, 100, 1);
  gtk_scale_set_draw_value (GTK_SCALE (sc), FALSE);
  gtk_box_pack_start (GTK_BOX (box), sc, FALSE, FALSE, 0);
  gtk_widget_set_size_request (win, 200, -1);
  gtk_widget_show_all (win);
  g_timeout_add (300, quit_soon, NULL);
  gtk_main ();

  GdkPixbuf *pb = gdk_pixbuf_get_from_drawable (NULL, gtk_widget_get_window (e), NULL, e->allocation.x, e->allocation.y,
                                                0, 0, e->allocation.width, e->allocation.height);
  CHECK (pb);
  int reds = 0, n = gdk_pixbuf_get_n_channels (pb), rs = gdk_pixbuf_get_rowstride (pb);
  const guchar *px = gdk_pixbuf_get_pixels (pb);
  for (int y = 0; y < gdk_pixbuf_get_height (pb); y++)
    for (int x = 0; x < gdk_pixbuf_get_width (pb); x++) {
      const guchar *p = px + y * rs + x * n;
      if (p[0] > 240 && p[1] < 20 && p[2] < 20) reds++;
    }
  g_object_unref (pb);
  CHECK (reds == 64);

  GtkRequisition r;
  gtk_widget_size_request (bare, &r);
  CHECK (r.width >= 20 && r.height >= 20);
  gtk_widget_size_request (tog, &r);
  CHECK (r.width < 80);
  gint s0, s1;
  gtk_range_get_slider_range (GTK_RANGE (sc), &s0, &s1);
  CHECK (gtk_range_get_min_slider_size (GTK_RANGE (sc)) == s1 - s0);

  GdkPixmap *pm = gdk_pixmap_new (gtk_widget_get_window (win), 60, 24, -1);
  cairo_t *cr = gdk_cairo_create (pm);
  cairo_set_source_rgb (cr, 0, 0, 0);
  cairo_paint (cr);
  cairo_destroy (cr);
  GtkStyle *st = gtk_style_copy (gtk_widget_get_style (e));
  st->text[GTK_STATE_INSENSITIVE].red = st->text[GTK_STATE_INSENSITIVE].green = st->text[GTK_STATE_INSENSITIVE].blue = 0;
  PangoLayout *lay = gtk_widget_create_pango_layout (e, "filter");
  gtk_paint_layout (st, pm, GTK_STATE_INSENSITIVE, TRUE, NULL, e, NULL, 2, 2, lay);
  g_object_unref (lay);
  g_object_unref (st);
  pb = gdk_pixbuf_get_from_drawable (NULL, pm, NULL, 0, 0, 0, 0, 60, 24);
  CHECK (pb);
  int bright = 0;
  n = gdk_pixbuf_get_n_channels (pb); rs = gdk_pixbuf_get_rowstride (pb); px = gdk_pixbuf_get_pixels (pb);
  for (int y = 0; y < 24; y++)
    for (int x = 0; x < 60; x++) if (px[y * rs + x * n] > 200) bright++;
  g_object_unref (pb);
  g_object_unref (pm);
  CHECK (bright > 10);
  gtk_widget_destroy (win);
  return 0;
}

int main (int argc, char **argv)
{
  gtk_init (&argc, &argv);
  if (test_state_colours ()) return 1;
  if (test_gimp_details ()) return 1;
  if (test_tearoffs ()) return 1;
  if (test_tab_widgets ()) return 1;
  if (test_scale_draws_over ()) return 1;

  /* the font selection dialog's fontsel speaks for the dialog; the GTK 2
   * widget on its own too */
  {
    GtkWidget *d = gtk_font_selection_dialog_new ("Font");
    GtkFontSelectionDialog *fsd = GTK_FONT_SELECTION_DIALOG (d);
    CHECK (GTK_IS_FONT_SELECTION (fsd->fontsel));
    CHECK (gtk_font_selection_dialog_get_font_selection (fsd) == fsd->fontsel);
    gtk_font_selection_set_font_name (GTK_FONT_SELECTION (fsd->fontsel), "Serif Italic 13");
    gchar *n = gtk_font_selection_dialog_get_font_name (fsd);
    CHECK (n && strstr (n, "Italic") && strstr (n, "13"));
    g_free (n);
    gtk_font_selection_dialog_set_preview_text (fsd, "abc");
    CHECK (strcmp (gtk_font_selection_get_preview_text (GTK_FONT_SELECTION (fsd->fontsel)), "abc") == 0);
    gtk_widget_destroy (d);
    GtkWidget *fs = gtk_font_selection_new ();
    g_object_ref_sink (fs);
    CHECK (gtk_font_selection_set_font_name (GTK_FONT_SELECTION (fs), "Monospace 11"));
    CHECK (gtk_font_selection_get_size (GTK_FONT_SELECTION (fs)) == 11 * PANGO_SCALE);
    gtk_widget_destroy (fs);
    g_object_unref (fs);
  }

  /* file filters match globs as fnmatch does, GIMP's case-folded ones
   * with "[..]" too */
  {
    GtkFileFilter *f = gtk_file_filter_new ();
    gtk_file_filter_add_pattern (f, "*.[xX][cC][fF][..][gG][zZ]");
    gtk_file_filter_add_pattern (f, "photo-?.[!t]*");
    GtkFileFilterInfo info = { GTK_FILE_FILTER_DISPLAY_NAME, NULL, NULL, "Pic.XCF.gz", NULL };
    CHECK (gtk_file_filter_filter (f, &info));
    info.display_name = "pic.xcfxgz";
    CHECK (!gtk_file_filter_filter (f, &info));
    info.display_name = "photo-1.png";
    CHECK (gtk_file_filter_filter (f, &info));
    info.display_name = "photo-1.txt";
    CHECK (!gtk_file_filter_filter (f, &info));
    g_object_ref_sink (f);
    g_object_unref (f);
  }

  /* a notebook without tabs is as wide as its pages, not as its tab
   * labels (GIMP 2.10's Preferences: 30 pages under one hidden bar) */
  {
    GtkWidget *nb = gtk_notebook_new ();
    gtk_notebook_set_show_tabs (GTK_NOTEBOOK (nb), FALSE);
    for (int i = 0; i < 30; i++) {
      GtkWidget *page = gtk_label_new ("page");
      gtk_widget_set_size_request (page, 100, 50);
      gtk_notebook_append_page (GTK_NOTEBOOK (nb), page, gtk_label_new ("A long page title"));
    }
    gtk_widget_show_all (nb);
    GtkRequisition r;
    gtk_widget_size_request (nb, &r);
    CHECK (r.width >= 100 && r.width < 200);
    gtk_notebook_set_show_tabs (GTK_NOTEBOOK (nb), TRUE);
    gtk_widget_size_request (nb, &r);
    CHECK (r.width > 200);
    gtk_widget_destroy (nb);
  }

  /* rows added to an empty combo do not make one active (GIMP 2.10's
   * container combos read the active row's values in "changed", before the
   * new row has them) */
  {
    GtkListStore *st = gtk_list_store_new (1, G_TYPE_STRING);
    GtkWidget *combo = gtk_combo_box_new_with_model (GTK_TREE_MODEL (st));
    g_signal_connect (combo, "changed", G_CALLBACK (combo_changed_cb), NULL);
    GtkTreeIter it;
    gtk_list_store_append (st, &it);
    gtk_list_store_set (st, &it, 0, "first", -1);
    gtk_list_store_append (st, &it);
    CHECK (combo_changes == 0);
    CHECK (gtk_combo_box_get_active (GTK_COMBO_BOX (combo)) == -1);
    gtk_combo_box_set_active (GTK_COMBO_BOX (combo), 0);
    CHECK (combo_changes == 1);
    CHECK (gtk_combo_box_get_active (GTK_COMBO_BOX (combo)) == 0);
    gtk_widget_destroy (combo);
    g_object_unref (st);
  }

  /* child properties */
  GtkWidget *box = g_object_new (my_box_get_type (), NULL);
  GtkWidget *label = gtk_label_new ("x");
  g_signal_connect (label, "child-notify", G_CALLBACK (child_notify_cb), NULL);
  gtk_container_add_with_properties (GTK_CONTAINER (box), label, "weight", 7, "expand", FALSE, NULL);
  int weight = 0;
  gboolean expand = TRUE;
  gtk_container_child_get (GTK_CONTAINER (box), label, "weight", &weight, "expand", &expand, NULL);
  CHECK (weight == 7);
  CHECK (!expand);
  CHECK (notifies == 1);
  gtk_widget_freeze_child_notify (label);
  gtk_container_child_set (GTK_CONTAINER (box), label, "weight", 9, NULL);
  gtk_container_child_set (GTK_CONTAINER (box), label, "weight", 10, NULL);
  CHECK (notifies == 1);
  gtk_widget_thaw_child_notify (label);
  CHECK (notifies == 2);   /* once, after the thaw */
  GValue v = G_VALUE_INIT;
  g_value_init (&v, G_TYPE_INT);
  gtk_container_child_get_property (GTK_CONTAINER (box), label, "weight", &v);
  CHECK (g_value_get_int (&v) == 10);
  g_value_set_int (&v, 3);
  gtk_container_child_set_property (GTK_CONTAINER (box), label, "weight", &v);
  CHECK (GPOINTER_TO_INT (g_object_get_data (G_OBJECT (label), "weight")) == 3);
  CHECK (gtk_container_class_find_child_property (G_OBJECT_GET_CLASS (box), "weight") != NULL);
  CHECK (gtk_container_class_find_child_property (G_OBJECT_GET_CLASS (box), "nonesuch") == NULL);
  guint n = 0;
  GParamSpec **list = gtk_container_class_list_child_properties (G_OBJECT_GET_CLASS (box), &n);
  CHECK (n >= 1);
  g_free (list);

  /* show_all through the class */
  GtkWidget *win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  gtk_container_add (GTK_CONTAINER (win), box);
  gtk_widget_show_all (win);
  CHECK (show_all_calls == 1);
  CHECK (gtk_widget_get_visible (box));
  CHECK (!gtk_widget_get_visible (label));

  /* the modifier style */
  GtkWidget *entry = gtk_entry_new ();
  gtk_container_add (GTK_CONTAINER (box), entry);
  GtkRcStyle *rc = gtk_widget_get_modifier_style (entry);
  CHECK (GTK_IS_RC_STYLE (rc));
  CHECK (rc == gtk_widget_get_modifier_style (entry));
  CHECK (rc->font_desc == NULL);
  rc->font_desc = pango_font_description_from_string ("Sans Italic 14");
  gtk_widget_modify_style (entry, rc);
  CHECK (entry->style->font_desc != NULL);
  CHECK (pango_font_description_get_style (entry->style->font_desc) == PANGO_STYLE_ITALIC);
  CHECK (pango_font_description_get_size (entry->style->font_desc) == 14 * PANGO_SCALE);
  GdkColor red = { 0, 0xffff, 0, 0 };
  gtk_widget_modify_base (entry, GTK_STATE_NORMAL, &red);
  CHECK (rc->color_flags[GTK_STATE_NORMAL] & GTK_RC_BASE);
  CHECK (rc->base[GTK_STATE_NORMAL].red == 0xffff);
  GtkRcStyle *copy = gtk_rc_style_copy (rc);
  CHECK (copy->font_desc && pango_font_description_equal (copy->font_desc, rc->font_desc));
  g_object_unref (copy);
  /* a fresh style replaces the settings (GTK keeps a copy; the old one goes) */
  GtkRcStyle *other = gtk_rc_style_new ();
  other->color_flags[GTK_STATE_NORMAL] = GTK_RC_TEXT;
  other->text[GTK_STATE_NORMAL] = red;
  gtk_widget_modify_style (entry, other);
  CHECK (gtk_widget_get_modifier_style (entry) != other);
  CHECK (entry->style->text[GTK_STATE_NORMAL].red == 0xffff);
  CHECK (gtk_widget_get_modifier_style (entry)->font_desc == NULL);
  g_object_unref (other);

  /* the scale button's class closure */
  GtkWidget *scale = g_object_new (my_scale_get_type (), NULL);
  gtk_scale_button_set_adjustment (GTK_SCALE_BUTTON (scale), GTK_ADJUSTMENT (gtk_adjustment_new (0, 0, 10, 1, 1, 0)));
  gtk_scale_button_set_value (GTK_SCALE_BUTTON (scale), 4);
  CHECK (last_value == 4);
  gtk_widget_destroy (scale);

  /* the option menu's public fields */
  GtkWidget *om = gtk_option_menu_new ();
  GtkWidget *menu = gtk_menu_new ();
  GtkWidget *item = gtk_menu_item_new_with_label ("One");
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), gtk_menu_item_new_with_label ("Two"));
  gtk_option_menu_set_menu (GTK_OPTION_MENU (om), menu);
  CHECK (GTK_OPTION_MENU (om)->menu == menu);
  CHECK (g_list_length (GTK_MENU_SHELL (GTK_OPTION_MENU (om)->menu)->children) == 2);
  g_object_ref (menu);
  gtk_option_menu_remove_menu (GTK_OPTION_MENU (om));
  CHECK (GTK_OPTION_MENU (om)->menu == NULL);
  CHECK (G_IS_OBJECT (menu));   /* unreffed, not destroyed */
  g_object_unref (menu);
  gtk_widget_destroy (om);

  /* the link button hook */
  gtk_link_button_set_uri_hook (uri_hook, NULL, NULL);
  GtkWidget *link = gtk_link_button_new ("http://example.org/");
  gtk_container_add (GTK_CONTAINER (box), link);
  gtk_widget_show (link);
  gtk_button_clicked (GTK_BUTTON (link));   /* the hook runs from the clicked class closure */
  CHECK (hooked_uri && !strcmp (hooked_uri, "http://example.org/"));

  /* a cell view shows one row of its model */
  GtkListStore *store = gtk_list_store_new (1, G_TYPE_STRING);
  GtkTreeIter it;
  gtk_list_store_insert_with_values (store, &it, -1, 0, "short", -1);
  gtk_list_store_insert_with_values (store, &it, -1, 0, "a much longer row of text", -1);
  GtkWidget *cv = gtk_cell_view_new ();
  CHECK (GTK_IS_CELL_VIEW (cv));
  GtkCellRenderer *text = gtk_cell_renderer_text_new ();
  gtk_cell_layout_pack_start (GTK_CELL_LAYOUT (cv), text, TRUE);
  gtk_cell_layout_add_attribute (GTK_CELL_LAYOUT (cv), text, "text", 0);
  gtk_cell_view_set_model (GTK_CELL_VIEW (cv), GTK_TREE_MODEL (store));
  GtkTreePath *p0 = gtk_tree_path_new_from_string ("0"), *p1 = gtk_tree_path_new_from_string ("1");
  GtkRequisition r0, r1;
  CHECK (gtk_cell_view_get_size_of_row (GTK_CELL_VIEW (cv), p0, &r0));
  CHECK (gtk_cell_view_get_size_of_row (GTK_CELL_VIEW (cv), p1, &r1));
  CHECK (r1.width > r0.width && r0.height > 0);
  gtk_cell_view_set_displayed_row (GTK_CELL_VIEW (cv), p1);
  GtkTreePath *shown = gtk_cell_view_get_displayed_row (GTK_CELL_VIEW (cv));
  CHECK (shown && gtk_tree_path_compare (shown, p1) == 0);
  gtk_tree_path_free (shown);
  gtk_tree_path_free (p0);
  gtk_tree_path_free (p1);
  gtk_container_add (GTK_CONTAINER (box), cv);
  g_object_unref (store);

  /* GTK 2: a combo box's face is a cell view, its bin child, with the
   * combo's cells; the program may give it others */
  GtkListStore *cstore = gtk_list_store_new (1, G_TYPE_STRING);
  gtk_list_store_insert_with_values (cstore, &it, -1, 0, "first", -1);
  GtkWidget *combo = gtk_combo_box_new_with_model (GTK_TREE_MODEL (cstore));
  g_object_unref (cstore);
  GtkCellRenderer *ct = gtk_cell_renderer_text_new ();
  gtk_cell_layout_pack_start (GTK_CELL_LAYOUT (combo), ct, TRUE);
  gtk_cell_layout_set_attributes (GTK_CELL_LAYOUT (combo), ct, "text", 0, NULL);
  GtkWidget *face = gtk_bin_get_child (GTK_BIN (combo));
  CHECK (GTK_IS_CELL_VIEW (face));
  GList *fcells = gtk_cell_layout_get_cells (GTK_CELL_LAYOUT (face));
  CHECK (g_list_length (fcells) == 1 && fcells->data == ct);
  g_list_free (fcells);
  gtk_cell_layout_clear (GTK_CELL_LAYOUT (face));
  gtk_cell_layout_pack_start (GTK_CELL_LAYOUT (face), gtk_cell_renderer_pixbuf_new (), FALSE);
  fcells = gtk_cell_layout_get_cells (GTK_CELL_LAYOUT (combo));
  CHECK (g_list_length (fcells) == 1 && fcells->data == ct);   /* the popup's cells stay */
  g_list_free (fcells);
  gtk_combo_box_set_active (GTK_COMBO_BOX (combo), 0);
  gtk_container_add (GTK_CONTAINER (box), combo);

  /* a stock icon whose source names a themed icon is looked up when it
   * is drawn: an icon the theme gets later (GIMP sets its theme after
   * registering its stock icons) shows once the theme changes */
  GtkIconFactory *lf = gtk_icon_factory_new ();
  GtkIconSource *ls = gtk_icon_source_new ();
  gtk_icon_source_set_icon_name (ls, "gtkqt-test-late");
  GtkIconSet *lset = gtk_icon_set_new ();
  gtk_icon_set_add_source (lset, ls);
  gtk_icon_source_free (ls);
  gtk_icon_factory_add (lf, "gtkqt-test-late-stock", lset);
  gtk_icon_set_unref (lset);
  gtk_icon_factory_add_default (lf);
  GdkPixbuf *late = gtk_widget_render_icon (box, "gtkqt-test-late-stock", GTK_ICON_SIZE_MENU, NULL);
  CHECK (late == NULL);
  GdkPixbuf *dot = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, 16, 16);
  gdk_pixbuf_fill (dot, 0xff0000ff);
  gtk_icon_theme_add_builtin_icon ("gtkqt-test-late", 16, dot);
  g_object_unref (dot);
  g_signal_emit_by_name (gtk_icon_theme_get_default (), "changed");
  late = gtk_widget_render_icon (box, "gtkqt-test-late-stock", GTK_ICON_SIZE_MENU, NULL);
  CHECK (late != NULL);
  if (late) g_object_unref (late);

  /* which widgets have a window of their own, as in GTK */
  {
    GtkWidget *nw[] = { gtk_hbox_new (FALSE, 0), gtk_frame_new (NULL), gtk_alignment_new (0, 0, 1, 1), gtk_button_new (),
                        gtk_label_new (""), gtk_scrolled_window_new (NULL, NULL), gtk_notebook_new () };
    for (guint k = 0; k < G_N_ELEMENTS (nw); k++) {
      CHECK (!gtk_widget_get_has_window (nw[k]));
      g_object_ref_sink (nw[k]);
      gtk_widget_destroy (nw[k]);
      g_object_unref (nw[k]);
    }
    GtkWidget *vp = gtk_viewport_new (NULL, NULL);
    CHECK (gtk_widget_get_has_window (vp));
    g_object_ref_sink (vp);
    gtk_widget_destroy (vp);
    g_object_unref (vp);
    CHECK (gtk_widget_get_has_window (win));
  }

  /* an event box with an invisible window has none for drawing */
  GtkWidget *evb = gtk_event_box_new ();
  CHECK (gtk_widget_get_has_window (evb));
  gtk_event_box_set_visible_window (GTK_EVENT_BOX (evb), FALSE);
  CHECK (!gtk_widget_get_has_window (evb));
  g_object_ref_sink (evb);
  gtk_widget_destroy (evb);
  g_object_unref (evb);

  /* tool buttons keep their icon name or stock id */
  GtkToolItem *tbi = gtk_tool_button_new (NULL, NULL);
  gtk_tool_button_set_icon_name (GTK_TOOL_BUTTON (tbi), "document-open");
  CHECK (!g_strcmp0 (gtk_tool_button_get_icon_name (GTK_TOOL_BUTTON (tbi)), "document-open"));
  CHECK (gtk_tool_button_get_stock_id (GTK_TOOL_BUTTON (tbi)) == NULL);
  gtk_tool_button_set_stock_id (GTK_TOOL_BUTTON (tbi), GTK_STOCK_SAVE);
  CHECK (!g_strcmp0 (gtk_tool_button_get_stock_id (GTK_TOOL_BUTTON (tbi)), GTK_STOCK_SAVE));
  g_object_ref_sink (tbi);
  g_object_unref (tbi);

  /* icon sources make up an icon set */
  GdkPixbuf *pb = gdk_pixbuf_new (GDK_COLORSPACE_RGB, TRUE, 8, 16, 16);
  gdk_pixbuf_fill (pb, 0xff0000ff);
  GtkIconSource *src = gtk_icon_source_new ();
  gtk_icon_source_set_pixbuf (src, pb);
  gtk_icon_source_set_size (src, GTK_ICON_SIZE_MENU);
  gtk_icon_source_set_size_wildcarded (src, FALSE);
  CHECK (gtk_icon_source_get_pixbuf (src) == pb);
  GtkIconSet *set = gtk_icon_set_new ();
  gtk_icon_set_add_source (set, src);
  gtk_icon_source_free (src);
  GtkIconSize *sizes = NULL;
  gint n_sizes = 0;
  gtk_icon_set_get_sizes (set, &sizes, &n_sizes);
  CHECK (n_sizes == 1 && sizes[0] == GTK_ICON_SIZE_MENU);
  g_free (sizes);
  GdkPixbuf *drawn = gtk_icon_set_render_icon (set, NULL, GTK_TEXT_DIR_NONE, GTK_STATE_NORMAL, GTK_ICON_SIZE_MENU, NULL, NULL);
  CHECK (drawn && gdk_pixbuf_get_width (drawn) == 16);
  g_object_unref (drawn);
  GtkIconFactory *factory = gtk_icon_factory_new ();
  gtk_icon_factory_add (factory, "my-red", set);
  gtk_icon_factory_add_default (factory);
  gtk_icon_set_unref (set);
  GdkPixbuf *byname = gtk_widget_render_icon (entry, "my-red", GTK_ICON_SIZE_MENU, NULL);
  CHECK (byname != NULL);
  g_object_unref (byname);
  g_object_unref (pb);

  /* -geometry strings */
  GtkWidget *gw = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  CHECK (gtk_window_parse_geometry (GTK_WINDOW (gw), "300x200+10+20"));
  gint dw = 0, dh = 0;
  gtk_window_get_default_size (GTK_WINDOW (gw), &dw, &dh);
  CHECK (dw == 300 && dh == 200);
  CHECK (!gtk_window_parse_geometry (GTK_WINDOW (gw), "junk"));
  gtk_widget_destroy (gw);

  /* a locked group's paths keep their keys */
  GtkAccelGroup *ag = gtk_accel_group_new ();
  gtk_accel_map_add_entry ("<Test>/Locked", GDK_KEY_l, GDK_CONTROL_MASK);
  gtk_accel_group_connect_by_path (ag, "<Test>/Locked", g_cclosure_new (G_CALLBACK (gtk_true), NULL, NULL));
  gtk_accel_group_lock (ag);
  CHECK (gtk_accel_group_get_is_locked (ag));
  CHECK (!gtk_accel_map_change_entry ("<Test>/Locked", GDK_KEY_m, GDK_CONTROL_MASK, TRUE));
  gtk_accel_group_unlock (ag);
  CHECK (gtk_accel_map_change_entry ("<Test>/Locked", GDK_KEY_m, GDK_CONTROL_MASK, TRUE));
  g_object_unref (ag);

  /* a menu's items reordered */
  GtkWidget *m2 = gtk_menu_new ();
  GtkWidget *ia = gtk_menu_item_new_with_label ("A"), *ib = gtk_menu_item_new_with_label ("B");
  gtk_menu_shell_append (GTK_MENU_SHELL (m2), ia);
  gtk_menu_shell_append (GTK_MENU_SHELL (m2), ib);
  gtk_menu_reorder_child (GTK_MENU (m2), ib, 0);
  CHECK (GTK_MENU_SHELL (m2)->children->data == ib);
  gtk_widget_destroy (m2);

  /* a scrolled window that may scroll asks only for its scroll bar (and
   * the child's own size request), not for its child's size, as in GTK 2 */
  {
    GtkWidget *sw = gtk_scrolled_window_new (NULL, NULL);
    gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    GtkListStore *ls = gtk_list_store_new (1, G_TYPE_STRING);
    for (int i = 0; i < 30; i++) gtk_list_store_insert_with_values (ls, NULL, -1, 0, "row", -1);
    gtk_container_add (GTK_CONTAINER (sw), gtk_tree_view_new_with_model (GTK_TREE_MODEL (ls)));
    GtkRequisition r;
    gtk_widget_size_request (sw, &r);
    CHECK (r.height < 60 && r.width < 60);
    gtk_widget_set_size_request (GTK_BIN (sw)->child, 150, 120);
    gtk_widget_size_request (sw, &r);
    CHECK (r.height >= 120 && r.height < 160 && r.width >= 150);
    gtk_widget_destroy (sw);
    g_object_unref (ls);
  }

  /* a paned's position set while hidden is pixels, kept at its real size */
  {
    GtkWidget *pw = gtk_window_new (GTK_WINDOW_TOPLEVEL);
    GtkWidget *vp = gtk_vpaned_new ();
    gtk_paned_add1 (GTK_PANED (vp), gtk_label_new ("top"));
    gtk_paned_add2 (GTK_PANED (vp), gtk_label_new ("bottom"));
    gtk_container_add (GTK_CONTAINER (pw), vp);
    gtk_paned_set_position (GTK_PANED (vp), 100);
    gtk_window_set_default_size (GTK_WINDOW (pw), 300, 500);
    gtk_widget_show_all (pw);
    for (int i = 0; i < 20; i++) while (gtk_events_pending ()) gtk_main_iteration ();
    CHECK (gtk_paned_get_position (GTK_PANED (vp)) == 100);
    gtk_widget_destroy (pw);
  }

  /* a dialog's Help button sits apart, at the start (secondary) */
  GtkWidget *dlg = gtk_dialog_new_with_buttons ("d", NULL, 0, "_Help", GTK_RESPONSE_HELP, "_Close", GTK_RESPONSE_CLOSE, NULL);
  GtkWidget *help = gtk_dialog_get_widget_for_response (GTK_DIALOG (dlg), GTK_RESPONSE_HELP);
  GtkWidget *close = gtk_dialog_get_widget_for_response (GTK_DIALOG (dlg), GTK_RESPONSE_CLOSE);
  CHECK (gtk_button_box_get_child_secondary (GTK_BUTTON_BOX (GTK_DIALOG (dlg)->action_area), help));
  gtk_window_set_default_size (GTK_WINDOW (dlg), 400, 100);
  gtk_widget_show_all (dlg);
  for (int i = 0; i < 20; i++) while (gtk_events_pending ()) gtk_main_iteration ();
  CHECK (close->allocation.x - (help->allocation.x + help->allocation.width) > 100);
  gtk_widget_destroy (dlg);

  /* GtkMisc's padding as properties (GIMP sets "xpad" on its labels) */
  {
    GtkWidget *l = g_object_new (GTK_TYPE_LABEL, "label", "x", "xpad", 3, "ypad", 2, NULL);
    gint xp = -1, yp = -1;
    gtk_misc_get_padding (GTK_MISC (l), &xp, &yp);
    CHECK (xp == 3 && yp == 2);
    g_object_get (l, "xpad", &xp, NULL);
    CHECK (xp == 3);
    g_object_ref_sink (l);
    g_object_unref (l);
  }

  /* radio and check buttons without an indicator (set_mode FALSE) look
   * and size like toggle buttons; the "draw-indicator" property follows */
  {
    GtkWidget *w2 = gtk_window_new (GTK_WINDOW_TOPLEVEL);
    GtkWidget *vb = gtk_vbox_new (FALSE, 0);
    GtkWidget *r1 = gtk_radio_button_new (NULL);
    GtkWidget *r2 = gtk_radio_button_new_from_widget (GTK_RADIO_BUTTON (r1));
    gtk_container_add (GTK_CONTAINER (r1), gtk_image_new_from_stock (GTK_STOCK_OPEN, GTK_ICON_SIZE_MENU));
    gtk_container_add (GTK_CONTAINER (r2), gtk_image_new_from_stock (GTK_STOCK_SAVE, GTK_ICON_SIZE_MENU));
    gboolean di = FALSE;
    g_object_get (r1, "draw-indicator", &di, NULL);
    CHECK (di && gtk_toggle_button_get_mode (GTK_TOGGLE_BUTTON (r1)));
    GtkRequisition with, without;
    gtk_widget_size_request (r2, &with);
    gtk_toggle_button_set_mode (GTK_TOGGLE_BUTTON (r1), FALSE);
    g_object_set (r2, "draw-indicator", FALSE, NULL);
    CHECK (!gtk_toggle_button_get_mode (GTK_TOGGLE_BUTTON (r2)));
    gtk_widget_size_request (r2, &without);
    CHECK (without.width > 0 && without.height > 0);
    gtk_box_pack_start (GTK_BOX (vb), r1, FALSE, FALSE, 0);
    gtk_box_pack_start (GTK_BOX (vb), r2, FALSE, FALSE, 0);
    /* the frame's requisition is its height, the hidden child left out */
    GtkWidget *f = g_object_new (my_frame_get_type (), NULL);
    GtkWidget *fc = gtk_check_button_new_with_label ("Allow growing");
    gtk_frame_set_label_widget (GTK_FRAME (f), fc);
    GtkWidget *hidden = gtk_button_new_with_label ("hidden");
    gtk_container_add (GTK_CONTAINER (f), hidden);
    gtk_widget_set_no_show_all (hidden, TRUE);
    gtk_box_pack_start (GTK_BOX (vb), f, FALSE, FALSE, 0);
    gtk_container_add (GTK_CONTAINER (w2), vb);
    gtk_widget_show_all (w2);
    for (int i = 0; i < 20; i++) while (gtk_events_pending ()) gtk_main_iteration ();
    GtkRequisition fr, cr;
    gtk_widget_size_request (f, &fr);
    gtk_widget_size_request (fc, &cr);
    CHECK (fr.height == cr.height + 2);
    CHECK (f->allocation.height == fr.height);
    gtk_widget_destroy (w2);
  }

  /* an icon-only toggle button is as wide as a button with that icon
   * (GIMP's text style toggles), not as wide as Qt's empty push button */
  {
    GtkWidget *w2 = gtk_window_new (GTK_WINDOW_TOPLEVEL);
    GtkWidget *hb = gtk_hbox_new (FALSE, 0);
    GtkWidget *t = gtk_toggle_button_new (), *b = gtk_button_new ();
    gtk_container_add (GTK_CONTAINER (t), gtk_image_new_from_stock (GTK_STOCK_BOLD, GTK_ICON_SIZE_MENU));
    gtk_container_add (GTK_CONTAINER (b), gtk_image_new_from_stock (GTK_STOCK_BOLD, GTK_ICON_SIZE_MENU));
    gtk_box_pack_start (GTK_BOX (hb), t, FALSE, FALSE, 0);
    gtk_box_pack_start (GTK_BOX (hb), b, FALSE, FALSE, 0);
    gtk_container_add (GTK_CONTAINER (w2), hb);
    gtk_widget_show_all (w2);
    GtkRequisition tr, br;
    gtk_widget_size_request (t, &tr);
    gtk_widget_size_request (b, &br);
    CHECK (tr.width == br.width);
    gtk_widget_destroy (w2);
  }

  /* GTK's double-click distance (GIMP tells a click from a drag by it) */
  {
    gint dist = 0;
    g_object_get (gtk_settings_get_default (), "gtk-double-click-distance", &dist, NULL);
    CHECK (dist > 0);
  }

  /* a program container is allocated again once a child is added and
   * shown, and its own placement of the child holds */
  {
    GtkWidget *w2 = gtk_window_new (GTK_WINDOW_TOPLEVEL);
    MyOverlay *o = g_object_new (my_overlay_get_type (), NULL);
    gtk_widget_set_size_request (GTK_WIDGET (o), 200, 150);
    gtk_container_add (GTK_CONTAINER (w2), GTK_WIDGET (o));
    gtk_widget_show_all (w2);
    for (int i = 0; i < 20; i++) while (gtk_events_pending ()) gtk_main_iteration ();
    int before = o->allocs;
    GtkWidget *b = gtk_button_new_with_label ("x");
    o->child = b;
    gtk_widget_set_parent (b, GTK_WIDGET (o));
    gtk_widget_show (b);
    for (int i = 0; i < 20; i++) while (gtk_events_pending ()) gtk_main_iteration ();
    CHECK (o->allocs > before);
    CHECK (b->allocation.x == GTK_WIDGET (o)->allocation.x + 10 && b->allocation.width == 50);
    gtk_widget_destroy (w2);
  }

  gtk_widget_destroy (win);
  printf ("ok\n");
  return 0;
}
