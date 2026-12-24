/* Class and interface members a program overrides, with the exact types
 * GTK 3 gives them: GCC 14 and later reject an assignment from a function
 * whose parameter types differ (GIMP 3 overrides all of these). Built with
 * -Werror=incompatible-pointer-types; running it only checks it links. */
#include <gtk/gtk.h>

static void state_flags_changed (GtkWidget *w, GtkStateFlags old) { (void) w; (void) old; }
static void direction_changed (GtkWidget *w, GtkTextDirection old) { (void) w; (void) old; }
static gboolean focus (GtkWidget *w, GtkDirectionType d) { (void) w; (void) d; return FALSE; }
static gboolean focus_tab (GtkNotebook *n, GtkNotebookTab t) { (void) n; (void) t; return FALSE; }
static void move_focus_out (GtkNotebook *n, GtkDirectionType d) { (void) n; (void) d; }
static gboolean reorder_tab (GtkNotebook *n, GtkDirectionType d, gboolean last) { (void) n; (void) d; (void) last; return FALSE; }
static gboolean preview (GtkPrintOperation *o, GtkPrintOperationPreview *p, GtkPrintContext *c, GtkWindow *w)
{ (void) o; (void) p; (void) c; (void) w; return FALSE; }

int main (void)
{
  GtkWidgetClass wc = { 0 };
  GtkNotebookClass nc = { 0 };
  GtkPrintOperationClass pc = { 0 };
  wc.state_flags_changed = state_flags_changed;
  wc.direction_changed = direction_changed;
  wc.focus = focus;
  nc.focus_tab = focus_tab;
  nc.move_focus_out = move_focus_out;
  nc.reorder_tab = reorder_tab;
  pc.preview = preview;
  /* GdkRectangle is cairo's integer rectangle */
  cairo_region_t *r = cairo_region_create ();
  GdkRectangle rect = { 1, 2, 3, 4 };
  cairo_region_union_rectangle (r, &rect);
  cairo_region_get_rectangle (r, 0, &rect);
  cairo_region_destroy (r);
  return (wc.focus && nc.focus_tab && pc.preview && rect.width == 3) ? 0 : 1;
}
