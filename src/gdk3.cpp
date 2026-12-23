/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * GDK 3 API without a home elsewhere: the keymap, the display manager, the
 * program's own event queue (gdk_event_put / gdk_event_get), the frame
 * clock, drawing contexts, window properties, rgba visuals and the test
 * helpers that synthesize input.
 * Licensed under the LGPL 2.1 or later; see COPYING.
 */
#include "gtkqt-private.h"

#include <QtWidgets>

/* ======================================================================
 * keymap: Qt does not expose the keyboard layout, so a "keycode" is the
 * key value itself (one group, levels 0 and 1 for the shifted pair)
 * ====================================================================== */
struct _GdkKeymap { GObject parent_instance; };
typedef struct { GObjectClass parent_class; } GdkKeymapClass;
G_DEFINE_TYPE (GdkKeymap, gdk_keymap, G_TYPE_OBJECT)
static void gdk_keymap_init (GdkKeymap *) {}
static void gdk_keymap_class_init (GdkKeymapClass *klass)
{
  for (const char *name : { "direction-changed", "keys-changed", "state-changed" })
    g_signal_new (name, G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

/* the other key value on the same key: the shifted or unshifted letter,
 * and the US layout's shifted digits and punctuation */
static guint keyval_level_pair (guint keyval, gint *level)
{
  static const char lower[] = "1234567890-=[]\\;',./`";
  static const char upper[] = "!@#$%^&*()_+{}|:\"<>?~";
  guint lo, up;
  gdk_keyval_convert_case (keyval, &lo, &up);
  if (lo != up) { *level = keyval == up ? 1 : 0; return keyval == up ? lo : up; }
  if (keyval < 0x80) {
    if (const char *p = strchr (lower, (int) keyval); p && keyval) { *level = 0; return (guchar) upper[p - lower]; }
    if (const char *p = strchr (upper, (int) keyval); p && keyval) { *level = 1; return (guchar) lower[p - upper]; }
  }
  *level = 0;
  return 0;
}

extern "C" {

GdkKeymap *gdk_keymap_get_default (void)
{
  static GdkKeymap *keymap = (GdkKeymap *) g_object_new (gdk_keymap_get_type (), nullptr);
  return keymap;
}
GdkKeymap *gdk_keymap_get_for_display (GdkDisplay *) { return gdk_keymap_get_default (); }

guint gdk_keymap_lookup_key (GdkKeymap *, const GdkKeymapKey *key)
{
  if (!key) return 0;
  gint level;
  guint other = keyval_level_pair (key->keycode, &level);
  if (key->level == level || !other) return key->keycode;
  return other;
}

gboolean gdk_keymap_translate_keyboard_state (GdkKeymap *, guint hardware_keycode, GdkModifierType state, gint,
                                              guint *keyval, gint *effective_group, gint *level,
                                              GdkModifierType *consumed_modifiers)
{
  gint lv;
  guint other = keyval_level_pair (hardware_keycode, &lv);
  guint base = lv == 1 && other ? other : hardware_keycode;    /* level 0 */
  guint result = base;
  gint result_level = 0;
  if ((state & GDK_SHIFT_MASK) && other) {
    result = lv == 1 ? hardware_keycode : other;
    result_level = 1;
  }
  if (keyval) *keyval = result;
  if (effective_group) *effective_group = 0;
  if (level) *level = result_level;
  if (consumed_modifiers) *consumed_modifiers = other ? GDK_SHIFT_MASK : (GdkModifierType) 0;
  return hardware_keycode != 0;
}

gboolean gdk_keymap_get_entries_for_keyval (GdkKeymap *, guint keyval, GdkKeymapKey **keys, gint *n_keys)
{
  if (!keyval) { if (keys) *keys = nullptr; if (n_keys) *n_keys = 0; return FALSE; }
  gint level;
  guint other = keyval_level_pair (keyval, &level);
  GdkKeymapKey *k = g_new0 (GdkKeymapKey, 1);
  k->keycode = level == 1 && other ? other : keyval;   /* the key's level-0 value names it */
  k->level = level;
  if (keys) *keys = k; else g_free (k);
  if (n_keys) *n_keys = 1;
  return TRUE;
}

gboolean gdk_keymap_get_entries_for_keycode (GdkKeymap *, guint hardware_keycode, GdkKeymapKey **keys, guint **keyvals,
                                             gint *n_entries)
{
  gint level;
  guint other = keyval_level_pair (hardware_keycode, &level);
  int n = other ? 2 : 1;
  if (keys) {
    *keys = g_new0 (GdkKeymapKey, n);
    for (int i = 0; i < n; i++) { (*keys)[i].keycode = hardware_keycode; (*keys)[i].level = i; }
  }
  if (keyvals) {
    *keyvals = g_new0 (guint, n);
    guint base = level == 1 && other ? other : hardware_keycode;
    (*keyvals)[0] = base;
    if (n == 2) (*keyvals)[1] = base == hardware_keycode ? other : hardware_keycode;
  }
  if (n_entries) *n_entries = n;
  return hardware_keycode != 0;
}

/* Super, Hyper and Meta are real modifiers here already */
void gdk_keymap_add_virtual_modifiers (GdkKeymap *, GdkModifierType *state)
{
  if (*state & GDK_MOD4_MASK) *state = (GdkModifierType) (*state | GDK_SUPER_MASK);
}
gboolean gdk_keymap_map_virtual_modifiers (GdkKeymap *, GdkModifierType *state)
{
  if (*state & GDK_SUPER_MASK) *state = (GdkModifierType) (*state | GDK_MOD4_MASK);
  return TRUE;
}

/* as GTK 3 on X11 and Wayland */
GdkModifierType gdk_keymap_get_modifier_mask (GdkKeymap *, GdkModifierIntent intent)
{
  switch (intent) {
  case GDK_MODIFIER_INTENT_PRIMARY_ACCELERATOR: return GDK_CONTROL_MASK;
  case GDK_MODIFIER_INTENT_CONTEXT_MENU: return (GdkModifierType) 0;
  case GDK_MODIFIER_INTENT_EXTEND_SELECTION: return GDK_SHIFT_MASK;
  case GDK_MODIFIER_INTENT_MODIFY_SELECTION: return GDK_CONTROL_MASK;
  case GDK_MODIFIER_INTENT_NO_TEXT_INPUT: return (GdkModifierType) (GDK_MOD1_MASK | GDK_CONTROL_MASK);
  case GDK_MODIFIER_INTENT_SHIFT_GROUP: return (GdkModifierType) 0;
  case GDK_MODIFIER_INTENT_DEFAULT_MOD_MASK:
    return (GdkModifierType) (GDK_SHIFT_MASK | GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_SUPER_MASK | GDK_HYPER_MASK | GDK_META_MASK);
  }
  return (GdkModifierType) 0;
}

GdkModifierType gdk_keymap_get_modifier_state (GdkKeymap *)
{
  gtkqt_ensure_app ();
  return (GdkModifierType) gtkqt_qt_mods_to_gdk (QGuiApplication::queryKeyboardModifiers (), Qt::NoButton);
}
gboolean gdk_keymap_get_caps_lock_state (GdkKeymap *) { return FALSE; }
gboolean gdk_keymap_get_num_lock_state (GdkKeymap *) { return FALSE; }
gboolean gdk_keymap_have_bidi_layouts (GdkKeymap *) { return FALSE; }
PangoDirection gdk_keymap_get_direction (GdkKeymap *)
{
  gtkqt_ensure_app ();
  return QGuiApplication::inputMethod ()->inputDirection () == Qt::RightToLeft ? PANGO_DIRECTION_RTL : PANGO_DIRECTION_LTR;
}

} /* extern "C" */

/* ======================================================================
 * display manager
 * ====================================================================== */
struct _GdkDisplayManager { GObject parent_instance; };
typedef struct { GObjectClass parent_class; } GdkDisplayManagerClass;
G_DEFINE_TYPE (GdkDisplayManager, gdk_display_manager, G_TYPE_OBJECT)
static void gdk_display_manager_init (GdkDisplayManager *) {}
static void gdk_display_manager_class_init (GdkDisplayManagerClass *klass)
{
  g_signal_new ("display-opened", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE,
                1, G_TYPE_POINTER);
}

extern "C" {
GdkDisplayManager *gdk_display_manager_get (void)
{
  static GdkDisplayManager *m = (GdkDisplayManager *) g_object_new (gdk_display_manager_get_type (), nullptr);
  return m;
}
GSList *gdk_display_manager_list_displays (GdkDisplayManager *) { return g_slist_prepend (nullptr, gdk_display_get_default ()); }
GdkDisplay *gdk_display_manager_get_default_display (GdkDisplayManager *) { return gdk_display_get_default (); }
}

/* ======================================================================
 * events: the one being handled, and the program's own queue
 * ====================================================================== */
GdkEvent *gtkqt_current_event;          /* set by gtkqt_emit_event while it runs */

static QList<GdkEvent *> &event_queue ()
{
  static QList<GdkEvent *> q;
  return q;
}
static GdkEventFunc event_handler;
static gpointer event_handler_data;
static GDestroyNotify event_handler_notify;

/* queued events go to their widgets from the main loop, as GDK's would */
static gboolean dispatch_queue (gpointer)
{
  while (!event_queue ().isEmpty ()) {
    GdkEvent *e = event_queue ().takeFirst ();
    if (event_handler) event_handler (e, event_handler_data);
    else gtk_main_do_event (e);
    gdk_event_free (e);
  }
  return G_SOURCE_REMOVE;
}

static const void *event_device_slot (const GdkEvent *e)
{
  switch (e->type) {
  case GDK_MOTION_NOTIFY: return &e->motion.device;
  case GDK_BUTTON_PRESS: case GDK_2BUTTON_PRESS: case GDK_3BUTTON_PRESS: case GDK_BUTTON_RELEASE: return &e->button.device;
  case GDK_SCROLL: return &e->scroll.device;
  case GDK_PROXIMITY_IN: case GDK_PROXIMITY_OUT: return &e->proximity.device;
  case GDK_TOUCH_BEGIN: case GDK_TOUCH_UPDATE: case GDK_TOUCH_END: case GDK_TOUCH_CANCEL: return &e->touch.device;
  default: return nullptr;
  }
}

static GdkDevice *core_keyboard_device () { return gdk_device_get_associated_device (gtkqt_core_pointer ()); }

extern "C" {

GType gdk_event_sequence_get_type (void)
{
  static GType t = g_pointer_type_register_static ("GdkEventSequence");
  return t;
}

GdkEventSequence *gdk_event_get_event_sequence (const GdkEvent *e)
{
  if (!e) return nullptr;
  switch (e->type) {
  case GDK_TOUCH_BEGIN: case GDK_TOUCH_UPDATE: case GDK_TOUCH_END: case GDK_TOUCH_CANCEL: return e->touch.sequence;
  default: return nullptr;
  }
}

GdkWindow *gdk_event_get_window (const GdkEvent *e) { return e ? e->any.window : nullptr; }
GdkScreen *gdk_event_get_screen (const GdkEvent *) { return gdk_screen_get_default (); }
GdkSeat *gdk_event_get_seat (const GdkEvent *e) { return e ? gdk_display_get_default_seat (gdk_display_get_default ()) : nullptr; }

GdkDevice *gdk_event_get_device (const GdkEvent *e)
{
  if (!e) return nullptr;
  if (const void *slot = event_device_slot (e)) {
    GdkDevice *d = *(GdkDevice *const *) slot;
    return d ? d : gtkqt_core_pointer ();
  }
  switch (e->type) {
  case GDK_KEY_PRESS: case GDK_KEY_RELEASE: case GDK_FOCUS_CHANGE: return core_keyboard_device ();
  case GDK_ENTER_NOTIFY: case GDK_LEAVE_NOTIFY: case GDK_TOUCHPAD_SWIPE: case GDK_TOUCHPAD_PINCH:
  case GDK_GRAB_BROKEN: case GDK_DRAG_ENTER: case GDK_DRAG_LEAVE: case GDK_DRAG_MOTION: case GDK_DROP_START:
    return gtkqt_core_pointer ();
  default: return nullptr;
  }
}

void gdk_event_set_device (GdkEvent *e, GdkDevice *device)
{
  if (const void *slot = e ? event_device_slot (e) : nullptr) *(GdkDevice **) slot = device;
}

/* the physical device: tablet tools are their own devices here */
GdkDevice *gdk_event_get_source_device (const GdkEvent *e) { return gdk_event_get_device (e); }
void gdk_event_set_source_device (GdkEvent *e, GdkDevice *device) { gdk_event_set_device (e, device); }

gboolean gdk_event_is_scroll_stop_event (const GdkEvent *e) { return e && e->type == GDK_SCROLL && e->scroll.is_stop; }

gboolean gdk_event_triggers_context_menu (const GdkEvent *e)
{
  return e && e->type == GDK_BUTTON_PRESS && e->button.button == GDK_BUTTON_SECONDARY
         && !(e->button.state & (GDK_BUTTON1_MASK | GDK_BUTTON2_MASK));
}

/* motion hints: Qt compresses motion itself, every motion is a real one */
void gdk_event_request_motions (const GdkEventMotion *) {}
gboolean gdk_event_get_pointer_emulated (GdkEvent *e) { return e && e->type >= GDK_TOUCH_BEGIN && e->type <= GDK_TOUCH_CANCEL && e->touch.emulating_pointer; }

gboolean gdk_events_pending (void) { return !event_queue ().isEmpty (); }

GdkEvent *gdk_event_get (void) { return event_queue ().isEmpty () ? nullptr : event_queue ().takeFirst (); }
GdkEvent *gdk_event_peek (void) { return event_queue ().isEmpty () ? nullptr : gdk_event_copy (event_queue ().first ()); }

void gdk_event_put (const GdkEvent *event)
{
  if (!event) return;
  if (event_queue ().isEmpty ()) g_idle_add_full (G_PRIORITY_DEFAULT, dispatch_queue, nullptr, nullptr);
  event_queue ().append (gdk_event_copy ((GdkEvent *) event));
}

void gdk_event_handler_set (GdkEventFunc func, gpointer data, GDestroyNotify notify)
{
  if (event_handler_notify) event_handler_notify (event_handler_data);
  event_handler = func;
  event_handler_data = data;
  event_handler_notify = notify;
}

gboolean gdk_init_check (gint *argc, gchar ***argv) { return gtkqt_init_check (argc, argv, gtkqt_api ? gtkqt_api : 3); }

static gchar *program_class;
void gdk_set_program_class (const gchar *klass)
{
  g_free (program_class);
  program_class = g_strdup (klass);
  if (qApp && klass) QGuiApplication::setDesktopFileName (QString::fromUtf8 (klass).toLower ());
}
const gchar *gdk_get_program_class (void)
{
  if (!program_class) {
    const char *prg = g_get_prgname ();
    program_class = g_strdup (prg ? prg : "");
    if (*program_class) program_class[0] = g_ascii_toupper (program_class[0]);
  }
  return program_class;
}

/* synthesized input goes through Qt, so it takes the same path as real input */
gboolean gdk_test_simulate_key (GdkWindow *window, gint x, gint y, guint keyval, GdkModifierType modifiers,
                                GdkEventType type)
{
  QWidget *qw = window ? (window->qw ? window->qw : window->widget ? gtkqt_qw (window->widget) : nullptr) : nullptr;
  if (!qw) return FALSE;
  QWidget *target = QApplication::focusWidget () && qw->isAncestorOf (QApplication::focusWidget ())
                    ? QApplication::focusWidget () : qw;
  (void) x; (void) y;
  Qt::KeyboardModifiers mods;
  if (modifiers & GDK_SHIFT_MASK) mods |= Qt::ShiftModifier;
  if (modifiers & GDK_CONTROL_MASK) mods |= Qt::ControlModifier;
  if (modifiers & GDK_MOD1_MASK) mods |= Qt::AltModifier;
  int key = gtkqt_keyval_to_qt_key (keyval);
  gunichar uc = gdk_keyval_to_unicode (keyval);
  QString text = uc && !(modifiers & GDK_CONTROL_MASK) ? QString::fromUcs4 (reinterpret_cast<const char32_t *> (&uc), 1) : QString ();
  QKeyEvent e (type == GDK_KEY_RELEASE ? QEvent::KeyRelease : QEvent::KeyPress, key & ~Qt::KeyboardModifierMask,
               mods | Qt::KeyboardModifiers (key & Qt::KeypadModifier), text);
  QCoreApplication::sendEvent (target, &e);
  return TRUE;
}

gboolean gdk_test_simulate_button (GdkWindow *window, gint x, gint y, guint button, GdkModifierType modifiers,
                                   GdkEventType type)
{
  QWidget *qw = window ? (window->qw ? window->qw : window->widget ? gtkqt_qw (window->widget) : nullptr) : nullptr;
  if (!qw) return FALSE;
  Qt::MouseButton b = button == 3 ? Qt::RightButton : button == 2 ? Qt::MiddleButton : Qt::LeftButton;
  Qt::KeyboardModifiers mods;
  if (modifiers & GDK_SHIFT_MASK) mods |= Qt::ShiftModifier;
  if (modifiers & GDK_CONTROL_MASK) mods |= Qt::ControlModifier;
  if (modifiers & GDK_MOD1_MASK) mods |= Qt::AltModifier;
  QPointF p (x + window->origin_x, y + window->origin_y);
  QWidget *target = qw->childAt (p.toPoint ());
  if (!target) target = qw;
  QPointF lp = target->mapFrom (qw, p.toPoint ());
  bool release = type == GDK_BUTTON_RELEASE;
  QMouseEvent e (release ? QEvent::MouseButtonRelease : QEvent::MouseButtonPress, lp, target->mapToGlobal (lp),
                 b, release ? Qt::NoButton : b, mods);
  QCoreApplication::sendEvent (target, &e);
  return TRUE;
}

} /* extern "C" */

/* ======================================================================
 * the frame clock: a timer at the screen's refresh rate that runs while
 * something wants frames (begin_updating, request_phase)
 * ====================================================================== */
struct _GdkFrameClock { GObject parent_instance; };
typedef struct { GObjectClass parent_class; } GdkFrameClockClass;

namespace {
struct ClockData {
  QTimer *timer = nullptr;
  int updating = 0;
  guint requested = 0;
  gint64 frame_time = 0;
  gint64 counter = 0;
};
enum { CLK_FLUSH, CLK_BEFORE, CLK_UPDATE, CLK_LAYOUT, CLK_PAINT, CLK_AFTER, CLK_RESUME, CLK_N };
guint clock_signals[CLK_N];
}

G_DEFINE_TYPE (GdkFrameClock, gdk_frame_clock, G_TYPE_OBJECT)
static ClockData *clock_data (GdkFrameClock *c) { return static_cast<ClockData *> (g_object_get_data (G_OBJECT (c), "gtkqt-clock")); }
static void gdk_frame_clock_init (GdkFrameClock *c)
{
  g_object_set_data_full (G_OBJECT (c), "gtkqt-clock", new ClockData,
                          [] (gpointer p) { auto *d = static_cast<ClockData *> (p); delete d->timer; delete d; });
}
static void gdk_frame_clock_class_init (GdkFrameClockClass *klass)
{
  static const char *names[CLK_N] = { "flush-events", "before-paint", "update", "layout", "paint", "after-paint", "resume-events" };
  for (int i = 0; i < CLK_N; i++)
    clock_signals[i] = g_signal_new (names[i], G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr,
                                     G_TYPE_NONE, 0);
}

static int refresh_ms ()
{
  QScreen *s = QGuiApplication::primaryScreen ();
  double hz = s ? s->refreshRate () : 60;
  return qMax (4, (int) (1000.0 / (hz > 1 ? hz : 60)));
}

static void clock_frame (GdkFrameClock *c)
{
  ClockData *d = clock_data (c);
  d->frame_time = g_get_monotonic_time ();
  d->counter++;
  guint phases = d->requested;
  d->requested = 0;
  if (d->updating) phases |= GDK_FRAME_CLOCK_PHASE_UPDATE;
  g_object_ref (c);
  static const GdkFrameClockPhase order[CLK_N] = {
    GDK_FRAME_CLOCK_PHASE_FLUSH_EVENTS, GDK_FRAME_CLOCK_PHASE_BEFORE_PAINT, GDK_FRAME_CLOCK_PHASE_UPDATE,
    GDK_FRAME_CLOCK_PHASE_LAYOUT, GDK_FRAME_CLOCK_PHASE_PAINT, GDK_FRAME_CLOCK_PHASE_AFTER_PAINT,
    GDK_FRAME_CLOCK_PHASE_RESUME_EVENTS };
  for (int i = 0; i < CLK_N; i++)
    if (phases & order[i]) g_signal_emit (c, clock_signals[i], 0);
  if (!d->updating && !d->requested && d->timer) d->timer->stop ();
  g_object_unref (c);
}

static void clock_schedule (GdkFrameClock *c)
{
  gtkqt_ensure_app ();
  ClockData *d = clock_data (c);
  if (!d->timer) {
    d->timer = new QTimer;
    d->timer->setTimerType (Qt::PreciseTimer);
    QObject::connect (d->timer, &QTimer::timeout, [c] { clock_frame (c); });
  }
  if (!d->timer->isActive ()) d->timer->start (refresh_ms ());
}

extern "C" {

GdkFrameClock *gdk_window_get_frame_clock (GdkWindow *)
{
  static GdkFrameClock *clock = (GdkFrameClock *) g_object_new (gdk_frame_clock_get_type (), nullptr);
  return clock;
}

gint64 gdk_frame_clock_get_frame_time (GdkFrameClock *c)
{
  ClockData *d = clock_data (c);
  /* between frames GTK gives the time the last frame would have had */
  return d->timer && d->timer->isActive () && d->frame_time ? d->frame_time : g_get_monotonic_time ();
}
gint64 gdk_frame_clock_get_frame_counter (GdkFrameClock *c) { return clock_data (c)->counter; }

void gdk_frame_clock_request_phase (GdkFrameClock *c, GdkFrameClockPhase phase)
{
  clock_data (c)->requested |= phase;
  clock_schedule (c);
}

void gdk_frame_clock_begin_updating (GdkFrameClock *c)
{
  clock_data (c)->updating++;
  clock_schedule (c);
}

void gdk_frame_clock_end_updating (GdkFrameClock *c)
{
  ClockData *d = clock_data (c);
  if (d->updating > 0) d->updating--;
}

void gdk_frame_clock_get_refresh_info (GdkFrameClock *c, gint64 base_time, gint64 *refresh_interval, gint64 *presentation_time)
{
  gint64 interval = refresh_ms () * 1000;
  if (refresh_interval) *refresh_interval = interval;
  if (presentation_time) {
    gint64 ft = clock_data (c)->frame_time;
    *presentation_time = ft && base_time >= ft ? ft + ((base_time - ft) / interval + 1) * interval : base_time;
  }
}

} /* extern "C" */

/* ======================================================================
 * drawing contexts: inside "draw" they draw on the widget's surface;
 * outside, on a scratch surface, and the window is redrawn afterwards
 * ====================================================================== */
struct _GdkDrawingContext {
  GObject parent_instance;
  GdkWindow *window;
  cairo_region_t *clip;
  cairo_t *cr;
};
typedef struct { GObjectClass parent_class; } GdkDrawingContextClass;
G_DEFINE_TYPE (GdkDrawingContext, gdk_drawing_context, G_TYPE_OBJECT)
static void gdk_drawing_context_init (GdkDrawingContext *) {}
static void drawing_context_finalize (GObject *o)
{
  auto *c = (GdkDrawingContext *) o;
  if (c->cr) cairo_destroy (c->cr);
  if (c->clip) cairo_region_destroy (c->clip);
  G_OBJECT_CLASS (gdk_drawing_context_parent_class)->finalize (o);
}
static void gdk_drawing_context_class_init (GdkDrawingContextClass *klass) { G_OBJECT_CLASS (klass)->finalize = drawing_context_finalize; }

extern "C" {

GdkDrawingContext *gdk_window_begin_draw_frame (GdkWindow *window, const cairo_region_t *region)
{
  auto *c = (GdkDrawingContext *) g_object_new (gdk_drawing_context_get_type (), nullptr);
  c->window = window;
  c->clip = region ? cairo_region_copy (region) : cairo_region_create ();
  c->cr = gdk_cairo_create (window);
  if (region) {
    for (int i = 0, n = cairo_region_num_rectangles (region); i < n; i++) {
      cairo_rectangle_int_t r;
      cairo_region_get_rectangle (region, i, &r);
      cairo_rectangle (c->cr, r.x, r.y, r.width, r.height);
    }
    cairo_clip (c->cr);
  }
  return c;
}

void gdk_window_end_draw_frame (GdkWindow *window, GdkDrawingContext *c)
{
  if (!c) return;
  cairo_rectangle_int_t r;
  cairo_region_get_extents (c->clip, &r);
  /* nothing was painted straight to the screen: have the window redraw */
  if (window && !gtkqt_drawable_target (window)) {
    GdkRectangle rect = { r.x, r.y, r.width, r.height };
    gdk_window_invalidate_rect (window, r.width > 0 ? &rect : nullptr, TRUE);
  }
  g_object_unref (c);
}

cairo_t *gdk_drawing_context_get_cairo_context (GdkDrawingContext *c) { return c ? c->cr : nullptr; }
GdkWindow *gdk_drawing_context_get_window (GdkDrawingContext *c) { return c ? c->window : nullptr; }
cairo_region_t *gdk_drawing_context_get_clip (GdkDrawingContext *c) { return c && c->clip ? cairo_region_copy (c->clip) : nullptr; }
gboolean gdk_drawing_context_is_valid (GdkDrawingContext *c) { return c && c->cr; }

/* ======================================================================
 * window properties: kept per window, in the process (other programs do
 * not read them; there is no X server)
 * ====================================================================== */
} /* extern "C" */

namespace {
struct Property { GdkAtom type; gint format; QByteArray data; };
using PropertyMap = QHash<GdkAtom, Property>;
PropertyMap *window_props (GdkWindow *window, bool create)
{
  if (!window) return nullptr;
  auto *m = static_cast<PropertyMap *> (g_object_get_data (G_OBJECT (window), "gtkqt-properties"));
  if (!m && create) {
    m = new PropertyMap;
    g_object_set_data_full (G_OBJECT (window), "gtkqt-properties", m, [] (gpointer p) { delete static_cast<PropertyMap *> (p); });
  }
  return m;
}
int format_bytes (gint format) { return format == 32 ? (int) sizeof (long) : format == 16 ? (int) sizeof (short) : 1; }
}

void gtkqt_property_change (GdkWindow *window, GdkAtom property, GdkAtom type, gint format, int mode, const guchar *data,
                            gint nelements)
{
  PropertyMap *m = window_props (window, true);
  if (!m) return;
  QByteArray bytes ((const char *) data, nelements * format_bytes (format));
  auto it = m->find (property);
  if (mode == GDK_PROP_MODE_REPLACE || it == m->end () || it->type != type || it->format != format) {
    (*m)[property] = { type, format, bytes };
    return;
  }
  if (mode == GDK_PROP_MODE_APPEND) it->data.append (bytes);
  else it->data.prepend (bytes);
}

extern "C" {

gboolean gdk_property_get (GdkWindow *window, GdkAtom property, GdkAtom type, gulong offset, gulong length, gint pdelete,
                           GdkAtom *actual_type, gint *actual_format, gint *actual_length, guchar **data)
{
  if (actual_type) *actual_type = GDK_NONE;
  if (actual_format) *actual_format = 0;
  if (actual_length) *actual_length = 0;
  if (data) *data = nullptr;
  PropertyMap *m = window_props (window, false);
  if (!m || !m->contains (property)) return FALSE;
  const Property &p = (*m)[property];
  if (actual_type) *actual_type = p.type;
  if (actual_format) *actual_format = p.format;
  /* GDK_NONE asks for any type; a different type gets only the type back */
  if (type != GDK_NONE && type != p.type) return TRUE;
  /* offset and length count 32-bit units, as in X */
  qsizetype start = qMin ((qsizetype) offset * 4, (qsizetype) p.data.size ());
  qsizetype n = qMin ((qsizetype) length * 4, (qsizetype) p.data.size () - start);
  if (data) {
    *data = (guchar *) g_malloc0 (n + 1);
    memcpy (*data, p.data.constData () + start, n);
  }
  if (actual_length) *actual_length = (gint) n;
  if (pdelete && start + n == p.data.size ()) m->remove (property);
  return TRUE;
}

void gdk_property_delete (GdkWindow *window, GdkAtom property)
{
  if (PropertyMap *m = window_props (window, false)) m->remove (property);
}

/* ======================================================================
 * visuals: windows are composited by Qt, so the rgba visual always exists
 * ====================================================================== */
GdkVisual *gdk_screen_get_system_visual (GdkScreen *) { return gdk_visual_get_system (); }
GdkVisual *gdk_screen_get_rgba_visual (GdkScreen *)
{
  static GdkVisual rgba = [] {
    GdkVisual v = *gdk_visual_get_system ();
    v.depth = 32;
    return v;
  } ();
  return &rgba;
}
GdkScreen *gdk_visual_get_screen (GdkVisual *) { return gdk_screen_get_default (); }

} /* extern "C" */
