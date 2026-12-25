/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * Copyright (C) 2010-2014 Johan Thelin, Robin Burchell and contributors
 *
 * This library is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation; either version 2.1 of the License, or (at
 * your option) any later version. See COPYING for details.
 */
#ifndef GTKQT_GDK_H
#define GTKQT_GDK_H

#include <gtk/gtkqt-version.h>
#include <glib.h>
#include <glib-object.h>
#include <gio/gio.h>
#include <cairo.h>
#include <pango/pangocairo.h>
#include <gdk/gdkkeysyms.h>

/* The shared build exports the API; the static one keeps it hidden, so a
 * program never exports GTK symbols (even when linked with -rdynamic). */
#if !defined (GTKQT_COMPILATION) || defined (GTKQT_EXPORT_API)
#pragma GCC visibility push(default)
#define GTKQT_VISIBILITY_PUSHED_GDK
#endif
G_BEGIN_DECLS

typedef struct _GdkWindow GdkWindow;   /* opaque; one per widget */
#if GTKQT_API_VERSION == 1
typedef gulong GdkAtom;                /* GTK 1: an atom is a number, the same as X's Atom */
#else
typedef struct _GdkAtom *GdkAtom;
#endif
typedef GdkWindow GdkSurface;          /* GTK 4 name */
typedef struct _GdkDisplay GdkDisplay;
GType gdk_display_get_type (void) G_GNUC_CONST;
GType gdk_screen_get_type (void) G_GNUC_CONST;
#define GDK_TYPE_DISPLAY     (gdk_display_get_type ())
#define GDK_DISPLAY_OBJECT(o) (G_TYPE_CHECK_INSTANCE_CAST ((o), GDK_TYPE_DISPLAY, GdkDisplay))
#define GDK_IS_DISPLAY(o)    (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_DISPLAY))
#define GDK_TYPE_SCREEN      (gdk_screen_get_type ())
#define GDK_SCREEN(o)        (G_TYPE_CHECK_INSTANCE_CAST ((o), GDK_TYPE_SCREEN, GdkScreen))
#define GDK_IS_SCREEN(o)     (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_SCREEN))
typedef struct _GdkScreen GdkScreen;
typedef struct _GdkPixbuf GdkPixbuf;   /* opaque, wraps a QImage */
typedef struct _GdkDevice GdkDevice;
typedef struct _GdkCursor GdkCursor;
typedef struct _GdkSeat GdkSeat;
typedef enum { GDK_GRAB_SUCCESS, GDK_GRAB_ALREADY_GRABBED, GDK_GRAB_INVALID_TIME, GDK_GRAB_NOT_VIEWABLE, GDK_GRAB_FROZEN,
               GDK_GRAB_FAILED } GdkGrabStatus;
typedef enum { GDK_OWNERSHIP_NONE, GDK_OWNERSHIP_WINDOW, GDK_OWNERSHIP_APPLICATION } GdkGrabOwnership;
typedef guint32 GdkAtom_;

#if GTKQT_API_VERSION >= 3
typedef cairo_rectangle_int_t GdkRectangle;   /* GTK 3: cairo's, so cairo_region_* take it */
#else
typedef struct _GdkRectangle { int x, y, width, height; } GdkRectangle;
#endif
typedef struct { double red, green, blue, alpha; } GdkRGBA;
typedef struct { guint32 pixel; guint16 red, green, blue; } GdkColor;

typedef enum {
  GDK_NOTHING = -1,
  GDK_DELETE = 0,
  GDK_DESTROY = 1,
  GDK_EXPOSE = 2,
  GDK_MOTION_NOTIFY = 3,
  GDK_BUTTON_PRESS = 4,
  GDK_2BUTTON_PRESS = 5,
  GDK_DOUBLE_BUTTON_PRESS = GDK_2BUTTON_PRESS,
  GDK_3BUTTON_PRESS = 6,
  GDK_TRIPLE_BUTTON_PRESS = GDK_3BUTTON_PRESS,
  GDK_BUTTON_RELEASE = 7,
  GDK_KEY_PRESS = 8,
  GDK_KEY_RELEASE = 9,
  GDK_ENTER_NOTIFY = 10,
  GDK_LEAVE_NOTIFY = 11,
  GDK_FOCUS_CHANGE = 12,
  GDK_CONFIGURE = 13,
  GDK_MAP = 14,
  GDK_UNMAP = 15,
  GDK_PROPERTY_NOTIFY = 16,
  GDK_SELECTION_CLEAR = 17,
  GDK_SELECTION_REQUEST = 18,
  GDK_SELECTION_NOTIFY = 19,
  GDK_PROXIMITY_IN = 20,
  GDK_PROXIMITY_OUT = 21,
  GDK_DRAG_ENTER = 22,
  GDK_DRAG_LEAVE = 23,
  GDK_DRAG_MOTION = 24,
  GDK_DRAG_STATUS = 25,
  GDK_DROP_START = 26,
  GDK_DROP_FINISHED = 27,
  GDK_CLIENT_EVENT = 28,
  GDK_VISIBILITY_NOTIFY = 29,
  GDK_NO_EXPOSE = 30,
  GDK_SCROLL = 31,
  GDK_WINDOW_STATE = 32,
  GDK_SETTING = 33,
  GDK_OWNER_CHANGE = 34,
  GDK_GRAB_BROKEN = 35,
  GDK_DAMAGE = 36,
  GDK_TOUCH_BEGIN = 37,
  GDK_TOUCH_UPDATE = 38,
  GDK_TOUCH_END = 39,
  GDK_TOUCH_CANCEL = 40,
  GDK_TOUCHPAD_SWIPE = 41,
  GDK_TOUCHPAD_PINCH = 42,
  GDK_PAD_BUTTON_PRESS = 43,
  GDK_PAD_BUTTON_RELEASE = 44,
  GDK_PAD_RING = 45,
  GDK_PAD_STRIP = 46,
  GDK_PAD_GROUP_MODE = 47,
  GDK_EVENT_LAST
} GdkEventType;

typedef enum {
  GDK_SHIFT_MASK   = 1 << 0,
  GDK_LOCK_MASK    = 1 << 1,
  GDK_CONTROL_MASK = 1 << 2,
  GDK_MOD1_MASK    = 1 << 3,
  GDK_ALT_MASK     = GDK_MOD1_MASK,
  GDK_MOD2_MASK    = 1 << 4,   /* Num Lock on X11 */
  GDK_MOD3_MASK    = 1 << 5,
  GDK_MOD4_MASK    = 1 << 6,
  GDK_MOD5_MASK    = 1 << 7,
  GDK_BUTTON1_MASK = 1 << 8,
  GDK_BUTTON2_MASK = 1 << 9,
  GDK_BUTTON3_MASK = 1 << 10,
  GDK_BUTTON4_MASK = 1 << 11,
  GDK_BUTTON5_MASK = 1 << 12,
  GDK_SUPER_MASK   = 1 << 26,
  GDK_HYPER_MASK   = 1 << 27,
  GDK_META_MASK    = 1 << 28,
  GDK_RELEASE_MASK = 1 << 30,
  GDK_MODIFIER_MASK = 0x5c001fff
} GdkModifierType;

typedef enum {
  GDK_EXPOSURE_MASK            = 1 << 1,
  GDK_POINTER_MOTION_MASK      = 1 << 2,
  GDK_POINTER_MOTION_HINT_MASK = 1 << 3,
  GDK_BUTTON_MOTION_MASK       = 1 << 4,
  GDK_BUTTON1_MOTION_MASK      = 1 << 5,
  GDK_BUTTON2_MOTION_MASK      = 1 << 6,
  GDK_BUTTON3_MOTION_MASK      = 1 << 7,
  GDK_BUTTON_PRESS_MASK        = 1 << 8,
  GDK_BUTTON_RELEASE_MASK      = 1 << 9,
  GDK_KEY_PRESS_MASK           = 1 << 10,
  GDK_KEY_RELEASE_MASK         = 1 << 11,
  GDK_ENTER_NOTIFY_MASK        = 1 << 12,
  GDK_LEAVE_NOTIFY_MASK        = 1 << 13,
  GDK_FOCUS_CHANGE_MASK        = 1 << 14,
  GDK_STRUCTURE_MASK           = 1 << 15,
  GDK_PROPERTY_CHANGE_MASK     = 1 << 16,
  GDK_VISIBILITY_NOTIFY_MASK   = 1 << 17,
  GDK_PROXIMITY_IN_MASK        = 1 << 18,
  GDK_PROXIMITY_OUT_MASK       = 1 << 19,
  GDK_SUBSTRUCTURE_MASK        = 1 << 20,
  GDK_SCROLL_MASK              = 1 << 21,
  GDK_TOUCH_MASK               = 1 << 22,
  GDK_SMOOTH_SCROLL_MASK       = 1 << 23,
  GDK_TOUCHPAD_GESTURE_MASK    = 1 << 24,
  GDK_TABLET_PAD_MASK          = 1 << 25,
  GDK_ALL_EVENTS_MASK          = 0x3FFFFFE
} GdkEventMask;

typedef enum {
  GDK_SCROLL_UP, GDK_SCROLL_DOWN, GDK_SCROLL_LEFT, GDK_SCROLL_RIGHT, GDK_SCROLL_SMOOTH
} GdkScrollDirection;

typedef enum {
  GDK_CROSSING_NORMAL, GDK_CROSSING_GRAB, GDK_CROSSING_UNGRAB
} GdkCrossingMode;

#define GDK_BUTTON_PRIMARY   1
#define GDK_BUTTON_MIDDLE    2
#define GDK_BUTTON_SECONDARY 3
#define GDK_CURRENT_TIME     0L
#define GDK_EVENT_PROPAGATE  FALSE
#define GDK_EVENT_STOP       TRUE

/* GTK 2/3 style public event structures. In GTK 4 GdkEvent is opaque; the
 * gdk_event_get_*() accessors below work in every API level. */
typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
} GdkEventAny;

typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  GdkRectangle area;
  void *region;
  gint count;
} GdkEventExpose;

typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  guint32 time;
  gdouble x, y;
  gdouble *axes;
  guint state;
  gint16 is_hint;
  GdkDevice *device;
  gdouble x_root, y_root;
} GdkEventMotion;

typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  guint32 time;
  gdouble x, y;
  gdouble *axes;
  guint state;
  guint button;
  GdkDevice *device;
  gdouble x_root, y_root;
} GdkEventButton;

typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  guint32 time;
  gdouble x, y;
  guint state;
  GdkScrollDirection direction;
  GdkDevice *device;
  gdouble x_root, y_root;
  gdouble delta_x, delta_y;
  guint is_stop : 1;
} GdkEventScroll;

typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  guint32 time;
  guint state;
  guint keyval;
  gint length;
  gchar *string;
  guint16 hardware_keycode;
  guint8 group;
  guint is_modifier : 1;
} GdkEventKey;

typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  guint32 time;
  GdkDevice *device;
} GdkEventProximity;
typedef enum {
  GDK_NOTIFY_ANCESTOR, GDK_NOTIFY_VIRTUAL, GDK_NOTIFY_INFERIOR, GDK_NOTIFY_NONLINEAR, GDK_NOTIFY_NONLINEAR_VIRTUAL,
  GDK_NOTIFY_UNKNOWN
} GdkNotifyType;
typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  GdkWindow *subwindow;
  guint32 time;
  gdouble x, y;
  gdouble x_root, y_root;
  GdkCrossingMode mode;
  gint detail;
  gboolean focus;
  guint state;
} GdkEventCrossing;

typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  gint16 in;
} GdkEventFocus;

typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  gint x, y;
  gint width, height;
} GdkEventConfigure;

typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  GdkAtom message_type;
  gushort data_format;
  union { char b[20]; short s[10]; long l[5]; } data;
} GdkEventClient;

typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  GdkAtom selection, target, property;
  guint32 requestor;
  guint32 time;
} GdkEventSelection;

typedef enum {
  GDK_VISIBILITY_UNOBSCURED, GDK_VISIBILITY_PARTIAL, GDK_VISIBILITY_FULLY_OBSCURED
} GdkVisibilityState;
typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  GdkVisibilityState state;
} GdkEventVisibility;

typedef enum {
  GDK_WINDOW_STATE_WITHDRAWN = 1 << 0,
  GDK_WINDOW_STATE_ICONIFIED = 1 << 1,
  GDK_WINDOW_STATE_MAXIMIZED = 1 << 2,
  GDK_WINDOW_STATE_STICKY = 1 << 3,
  GDK_WINDOW_STATE_FULLSCREEN = 1 << 4,
  GDK_WINDOW_STATE_ABOVE = 1 << 5,
  GDK_WINDOW_STATE_BELOW = 1 << 6,
  GDK_WINDOW_STATE_FOCUSED = 1 << 7
} GdkWindowState;
typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  GdkWindowState changed_mask;
  GdkWindowState new_window_state;
} GdkEventWindowState;

typedef enum {
  GDK_TOUCHPAD_GESTURE_PHASE_BEGIN, GDK_TOUCHPAD_GESTURE_PHASE_UPDATE, GDK_TOUCHPAD_GESTURE_PHASE_END,
  GDK_TOUCHPAD_GESTURE_PHASE_CANCEL
} GdkTouchpadGesturePhase;
/* a touch point (GTK 3): an opaque id */
typedef struct _GdkEventSequence GdkEventSequence;
typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  guint32 time;
  gdouble x, y;
  gdouble *axes;
  guint state;
  GdkEventSequence *sequence;
  gboolean emulating_pointer;
  GdkDevice *device;
  gdouble x_root, y_root;
} GdkEventTouch;
typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  gint8 phase;
  gint8 n_fingers;
  guint32 time;
  gdouble x, y;
  gdouble dx, dy;
  gdouble angle_delta;
  gdouble scale;
  gdouble x_root, y_root;
  guint state;
} GdkEventTouchpadPinch;
typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  gboolean keyboard;
  gboolean implicit;
  GdkWindow *grab_window;
} GdkEventGrabBroken;
/* GDK_PROPERTY_NOTIFY (X window properties: never delivered without X) */
typedef enum { GDK_PROPERTY_NEW_VALUE, GDK_PROPERTY_DELETE } GdkPropertyState;
typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  GdkAtom atom;
  guint32 time;
  guint state;
} GdkEventProperty;
typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  guint32 time;
  guint group;
  guint button;
  guint mode;
} GdkEventPadButton;
typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  guint32 time;
  guint group;
  guint index;
  guint mode;
  gdouble value;
} GdkEventPadAxis;
typedef struct {
  GdkEventType type;
  GdkWindow *window;
  gint8 send_event;
  guint32 time;
  guint group;
  guint mode;
} GdkEventPadGroupMode;

typedef union _GdkEvent {
  GdkEventType type;
  GdkEventAny any;
  GdkEventExpose expose;
  GdkEventMotion motion;
  GdkEventButton button;
  GdkEventScroll scroll;
  GdkEventKey key;
  GdkEventCrossing crossing;
  GdkEventFocus focus_change;
  GdkEventConfigure configure;
  GdkEventClient client;
  GdkEventSelection selection;
  GdkEventVisibility visibility;
  GdkEventWindowState window_state;
  GdkEventProximity proximity;
  GdkEventTouch touch;
  GdkEventTouchpadPinch touchpad_pinch;
  GdkEventGrabBroken grab_broken;
  GdkEventProperty property;
  GdkEventPadButton pad_button;
  GdkEventPadAxis pad_axis;
  GdkEventPadGroupMode pad_group_mode;
} GdkEvent;

typedef enum { GDK_GRAVITY_NORTH_WEST = 1, GDK_GRAVITY_NORTH, GDK_GRAVITY_NORTH_EAST, GDK_GRAVITY_WEST, GDK_GRAVITY_CENTER,
               GDK_GRAVITY_EAST, GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_SOUTH, GDK_GRAVITY_SOUTH_EAST, GDK_GRAVITY_STATIC } GdkGravity;
GType gdk_modifier_type_get_type (void) G_GNUC_CONST;
#define GDK_TYPE_MODIFIER_TYPE (gdk_modifier_type_get_type ())
#define GDK_TYPE_SCROLL_DIRECTION (gdk_scroll_direction_get_type ())
GType gdk_scroll_direction_get_type (void) G_GNUC_CONST;
#define GDK_TYPE_EVENT (gdk_event_get_type ())
GType gdk_event_get_type (void);
#define GDK_TYPE_RECTANGLE (gdk_rectangle_get_type ())
GType gdk_rectangle_get_type (void);
gboolean gdk_rectangle_intersect (const GdkRectangle *src1, const GdkRectangle *src2, GdkRectangle *dest);
void     gdk_rectangle_union (const GdkRectangle *src1, const GdkRectangle *src2, GdkRectangle *dest);
gboolean gdk_rectangle_equal (const GdkRectangle *rect1, const GdkRectangle *rect2);
#define GDK_TYPE_RGBA (gdk_rgba_get_type ())
GType gdk_rgba_get_type (void);

GdkEventType gdk_event_get_event_type (GdkEvent *event);
gboolean     gdk_event_get_coords (GdkEvent *event, gdouble *x, gdouble *y);
gboolean     gdk_event_get_root_coords (GdkEvent *event, gdouble *x, gdouble *y);
/* GTK 3 */
typedef void (*GdkEventFunc) (GdkEvent *event, gpointer data);
#define GDK_TYPE_EVENT_SEQUENCE (gdk_event_sequence_get_type ())
GType       gdk_event_sequence_get_type (void) G_GNUC_CONST;
GdkEventSequence *gdk_event_get_event_sequence (const GdkEvent *event);
GdkWindow  *gdk_event_get_window (const GdkEvent *event);
GdkScreen  *gdk_event_get_screen (const GdkEvent *event);
GdkSeat    *gdk_event_get_seat (const GdkEvent *event);
GdkDevice  *gdk_event_get_device (const GdkEvent *event);
void        gdk_event_set_device (GdkEvent *event, GdkDevice *device);
GdkDevice  *gdk_event_get_source_device (const GdkEvent *event);
void        gdk_event_set_source_device (GdkEvent *event, GdkDevice *device);
gboolean    gdk_event_is_scroll_stop_event (const GdkEvent *event);
gboolean    gdk_event_triggers_context_menu (const GdkEvent *event);
void        gdk_event_request_motions (const GdkEventMotion *event);
gboolean    gdk_event_get_pointer_emulated (GdkEvent *event);
gboolean    gdk_events_pending (void);
GdkEvent   *gdk_event_get (void);
GdkEvent   *gdk_event_peek (void);
void        gdk_event_put (const GdkEvent *event);
void        gdk_event_handler_set (GdkEventFunc func, gpointer data, GDestroyNotify notify);
gboolean    gdk_init_check (gint *argc, gchar ***argv);
void        gdk_set_program_class (const gchar *program_class);
const gchar *gdk_get_program_class (void);
gboolean    gdk_test_simulate_key (GdkWindow *window, gint x, gint y, guint keyval, GdkModifierType modifiers,
                                   GdkEventType key_pressrelease);
gboolean    gdk_test_simulate_button (GdkWindow *window, gint x, gint y, guint button, GdkModifierType modifiers,
                                      GdkEventType button_pressrelease);

/* frame clock: one per toplevel, ticking at the screen's refresh rate
 * while something wants frames */
typedef struct _GdkFrameClock GdkFrameClock;
typedef enum {
  GDK_FRAME_CLOCK_PHASE_NONE = 0, GDK_FRAME_CLOCK_PHASE_FLUSH_EVENTS = 1 << 0, GDK_FRAME_CLOCK_PHASE_BEFORE_PAINT = 1 << 1,
  GDK_FRAME_CLOCK_PHASE_UPDATE = 1 << 2, GDK_FRAME_CLOCK_PHASE_LAYOUT = 1 << 3, GDK_FRAME_CLOCK_PHASE_PAINT = 1 << 4,
  GDK_FRAME_CLOCK_PHASE_RESUME_EVENTS = 1 << 5, GDK_FRAME_CLOCK_PHASE_AFTER_PAINT = 1 << 6
} GdkFrameClockPhase;
#define GDK_TYPE_FRAME_CLOCK (gdk_frame_clock_get_type ())
#define GDK_FRAME_CLOCK(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GDK_TYPE_FRAME_CLOCK, GdkFrameClock))
#define GDK_IS_FRAME_CLOCK(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_FRAME_CLOCK))
GType       gdk_frame_clock_get_type (void) G_GNUC_CONST;
gint64      gdk_frame_clock_get_frame_time (GdkFrameClock *frame_clock);
gint64      gdk_frame_clock_get_frame_counter (GdkFrameClock *frame_clock);
void        gdk_frame_clock_request_phase (GdkFrameClock *frame_clock, GdkFrameClockPhase phase);
void        gdk_frame_clock_begin_updating (GdkFrameClock *frame_clock);
void        gdk_frame_clock_end_updating (GdkFrameClock *frame_clock);
void        gdk_frame_clock_get_refresh_info (GdkFrameClock *frame_clock, gint64 base_time, gint64 *refresh_interval_return,
                                              gint64 *presentation_time_return);
GdkFrameClock *gdk_window_get_frame_clock (GdkWindow *window);

/* drawing a window outside "draw" (GTK 3.22) */
typedef struct _GdkDrawingContext GdkDrawingContext;
#define GDK_TYPE_DRAWING_CONTEXT (gdk_drawing_context_get_type ())
GType       gdk_drawing_context_get_type (void) G_GNUC_CONST;
GdkDrawingContext *gdk_window_begin_draw_frame (GdkWindow *window, const cairo_region_t *region);
void        gdk_window_end_draw_frame (GdkWindow *window, GdkDrawingContext *context);
cairo_t    *gdk_drawing_context_get_cairo_context (GdkDrawingContext *context);
GdkWindow  *gdk_drawing_context_get_window (GdkDrawingContext *context);
cairo_region_t *gdk_drawing_context_get_clip (GdkDrawingContext *context);
gboolean    gdk_drawing_context_is_valid (GdkDrawingContext *context);

/* more of GTK 3's GdkWindow */
GdkCursor  *gdk_window_get_cursor (GdkWindow *window);
GdkWindow  *gdk_window_get_device_position_double (GdkWindow *window, GdkDevice *device, gdouble *x, gdouble *y,
                                                   GdkModifierType *mask);
GdkWindow  *gdk_window_get_effective_parent (GdkWindow *window);
GdkWindow  *gdk_window_get_effective_toplevel (GdkWindow *window);
gint        gdk_window_get_scale_factor (GdkWindow *window);
void        gdk_window_scroll (GdkWindow *window, gint dx, gint dy);
void        gdk_window_set_event_compression (GdkWindow *window, gboolean event_compression);
gboolean    gdk_window_get_event_compression (GdkWindow *window);
void        gdk_window_set_transient_for (GdkWindow *window, GdkWindow *parent);
void        gdk_window_coords_to_parent (GdkWindow *window, gdouble x, gdouble y, gdouble *parent_x, gdouble *parent_y);
void        gdk_window_coords_from_parent (GdkWindow *window, gdouble parent_x, gdouble parent_y, gdouble *x, gdouble *y);
cairo_surface_t *gdk_offscreen_window_get_surface (GdkWindow *window);
void        gdk_offscreen_window_set_embedder (GdkWindow *window, GdkWindow *embedder);
GdkWindow  *gdk_offscreen_window_get_embedder (GdkWindow *window);
void        gdk_cairo_set_source_window (cairo_t *cr, GdkWindow *window, gdouble x, gdouble y);
gboolean     gdk_event_get_button (GdkEvent *event, guint *button);
gboolean     gdk_event_get_keyval (GdkEvent *event, guint *keyval);
gboolean     gdk_event_get_state (GdkEvent *event, GdkModifierType *state);
guint32      gdk_event_get_time (GdkEvent *event);
GdkEvent    *gdk_event_new (GdkEventType type);
GdkEvent    *gdk_event_copy (GdkEvent *event);
void         gdk_event_free (GdkEvent *event);

/* Key values */
guint    gdk_unicode_to_keyval (guint32 wc);
guint32  gdk_keyval_to_unicode (guint keyval);
const gchar *gdk_keyval_name (guint keyval);
guint    gdk_keyval_from_name (const gchar *keyval_name);
guint    gdk_keyval_to_lower (guint keyval);
guint    gdk_keyval_to_upper (guint keyval);
void     gdk_keyval_convert_case (guint symbol, guint *lower, guint *upper);
gboolean gdk_keyval_is_upper (guint keyval);
gboolean gdk_keyval_is_lower (guint keyval);

/* Colours */
gboolean gdk_rgba_parse (GdkRGBA *rgba, const gchar *spec);
gchar   *gdk_rgba_to_string (const GdkRGBA *rgba);
gboolean gdk_color_parse (const gchar *spec, GdkColor *color);
void     gdk_cairo_set_source_rgba (cairo_t *cr, const GdkRGBA *rgba);
void     gdk_cairo_set_source_color (cairo_t *cr, const GdkColor *color);
void     gdk_cairo_rectangle (cairo_t *cr, const GdkRectangle *rectangle);

/* Drawing: valid while the widget's draw/expose handler is running. */
cairo_t *gdk_cairo_create (GdkWindow *window);
int      gdk_window_get_width (GdkWindow *window);
int      gdk_window_get_height (GdkWindow *window);
void     gdk_window_invalidate_rect (GdkWindow *window, const GdkRectangle *rect, gboolean invalidate_children);
cairo_surface_t *gdk_window_create_similar_surface (GdkWindow *window, cairo_content_t content, int width, int height);

/* Pixbufs: see gdk/gdkqt-pixbuf.h */
#include <gdk/gdkqt-pixbuf.h>
void       gdk_cairo_set_source_pixbuf (cairo_t *cr, const GdkPixbuf *pixbuf, double pixbuf_x, double pixbuf_y);

/* Display / screen (just enough for common queries) */
GdkDisplay *gdk_display_get_default (void);
GdkScreen  *gdk_screen_get_default (void);
gint        gdk_screen_get_width (GdkScreen *screen);
gint        gdk_screen_get_height (GdkScreen *screen);
gint        gdk_screen_width (void);
gint        gdk_screen_height (void);
void        gdk_beep (void);
void        gdk_flush (void);
void        gdk_display_sync (GdkDisplay *display);
void        gdk_display_flush (GdkDisplay *display);
void        gdk_display_beep (GdkDisplay *display);
GdkDisplay *gdk_screen_get_display (GdkScreen *screen);
GdkScreen  *gdk_display_get_default_screen (GdkDisplay *display);
GdkScreen  *gdk_display_get_screen (GdkDisplay *display, gint screen_num);
gint        gdk_display_get_n_screens (GdkDisplay *display);
const gchar *gdk_display_get_name (GdkDisplay *display);
const gchar *gdk_display_get_display_name (GdkDisplay *display);
gchar      *gdk_screen_make_display_name (GdkScreen *screen);
gint        gdk_screen_get_number (GdkScreen *screen);
gdouble     gdk_screen_get_resolution (GdkScreen *screen);
void        gdk_screen_set_resolution (GdkScreen *screen, gdouble dpi);
gboolean    gdk_screen_is_composited (GdkScreen *screen);
gboolean    gdk_display_is_composited (GdkDisplay *display);
gboolean    gdk_display_is_rgba (GdkDisplay *display);
gboolean    gdk_display_supports_cursor_alpha (GdkDisplay *display);
gboolean    gdk_display_supports_cursor_color (GdkDisplay *display);
guint       gdk_display_get_default_cursor_size (GdkDisplay *display);
gboolean    gdk_display_supports_shapes (GdkDisplay *display);
gboolean    gdk_display_supports_input_shapes (GdkDisplay *display);
gboolean    gdk_display_supports_composite (GdkDisplay *display);
GdkDisplay *gdk_display_open (const gchar *display_name);
void        gdk_display_close (GdkDisplay *display);

/* Monitors: one per QScreen; GdkScreen / GdkDisplay stand for the application */
typedef struct _GdkMonitor GdkMonitor;
typedef enum {
  GDK_SUBPIXEL_LAYOUT_UNKNOWN, GDK_SUBPIXEL_LAYOUT_NONE, GDK_SUBPIXEL_LAYOUT_HORIZONTAL_RGB,
  GDK_SUBPIXEL_LAYOUT_HORIZONTAL_BGR, GDK_SUBPIXEL_LAYOUT_VERTICAL_RGB, GDK_SUBPIXEL_LAYOUT_VERTICAL_BGR
} GdkSubpixelLayout;
GType       gdk_monitor_get_type (void);
#define GDK_TYPE_MONITOR (gdk_monitor_get_type ())
#define GDK_MONITOR(o) (G_TYPE_CHECK_INSTANCE_CAST ((o), GDK_TYPE_MONITOR, GdkMonitor))
#define GDK_IS_MONITOR(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_MONITOR))
GdkDisplay *gdk_monitor_get_display (GdkMonitor *monitor);
void        gdk_monitor_get_geometry (GdkMonitor *monitor, GdkRectangle *geometry);
void        gdk_monitor_get_workarea (GdkMonitor *monitor, GdkRectangle *workarea);
int         gdk_monitor_get_width_mm (GdkMonitor *monitor);
int         gdk_monitor_get_height_mm (GdkMonitor *monitor);
const char *gdk_monitor_get_manufacturer (GdkMonitor *monitor);
const char *gdk_monitor_get_model (GdkMonitor *monitor);
const char *gdk_monitor_get_connector (GdkMonitor *monitor);
int         gdk_monitor_get_scale_factor (GdkMonitor *monitor);
double      gdk_monitor_get_scale (GdkMonitor *monitor);
int         gdk_monitor_get_refresh_rate (GdkMonitor *monitor);
GdkSubpixelLayout gdk_monitor_get_subpixel_layout (GdkMonitor *monitor);
gboolean    gdk_monitor_is_primary (GdkMonitor *monitor);
gboolean    gdk_monitor_is_valid (GdkMonitor *monitor);
int         gdk_display_get_n_monitors (GdkDisplay *display);
GdkMonitor *gdk_display_get_monitor (GdkDisplay *display, int monitor_num);
GdkMonitor *gdk_display_get_primary_monitor (GdkDisplay *display);
GdkMonitor *gdk_display_get_monitor_at_point (GdkDisplay *display, int x, int y);
GdkMonitor *gdk_display_get_monitor_at_window (GdkDisplay *display, GdkWindow *window);
GListModel *gdk_display_get_monitors (GdkDisplay *display);
gint        gdk_screen_get_n_monitors (GdkScreen *screen);
gint        gdk_screen_get_primary_monitor (GdkScreen *screen);
void        gdk_screen_get_monitor_geometry (GdkScreen *screen, gint monitor_num, GdkRectangle *dest);
void        gdk_screen_get_monitor_workarea (GdkScreen *screen, gint monitor_num, GdkRectangle *dest);
gint        gdk_screen_get_monitor_at_point (GdkScreen *screen, gint x, gint y);
gint        gdk_screen_get_monitor_at_window (GdkScreen *screen, GdkWindow *window);
gint        gdk_screen_get_monitor_width_mm (GdkScreen *screen, gint monitor_num);
gint        gdk_screen_get_monitor_height_mm (GdkScreen *screen, gint monitor_num);
gchar      *gdk_screen_get_monitor_plug_name (GdkScreen *screen, gint monitor_num);
gint        gdk_screen_get_monitor_scale_factor (GdkScreen *screen, gint monitor_num);
GdkDisplay *gdk_window_get_display (GdkWindow *window);
GdkScreen  *gdk_window_get_screen (GdkWindow *window);
GdkMonitor *gdk_surface_get_monitor (GdkWindow *surface);
GdkWindow  *gdk_screen_get_root_window (GdkScreen *screen);

/* Native event filters (GTK 2/3). There are no native (X) events here:
 * filters are kept but never called. */
typedef void GdkXEvent;
typedef enum { GDK_FILTER_CONTINUE, GDK_FILTER_TRANSLATE, GDK_FILTER_REMOVE } GdkFilterReturn;
typedef GdkFilterReturn (*GdkFilterFunc) (GdkXEvent *xevent, GdkEvent *event, gpointer data);
void        gdk_window_add_filter (GdkWindow *window, GdkFilterFunc function, gpointer data);
void        gdk_window_remove_filter (GdkWindow *window, GdkFilterFunc function, gpointer data);
void        gdk_threads_init (void);
void        gdk_threads_enter (void);
void        gdk_threads_leave (void);
/* The GDK lock: GUI work happens on the main thread with Qt */
#define GDK_THREADS_ENTER() gdk_threads_enter ()
#define GDK_THREADS_LEAVE() gdk_threads_leave ()
guint       gdk_threads_add_idle (GSourceFunc function, gpointer data);
guint       gdk_threads_add_timeout (guint interval, GSourceFunc function, gpointer data);
guint       gdk_threads_add_timeout_seconds (guint interval, GSourceFunc function, gpointer data);
guint       gdk_threads_add_timeout_seconds_full (gint priority, guint interval, GSourceFunc function, gpointer data,
                                                  GDestroyNotify notify);

/* ======================================================================
 * GTK 1/2 GDK: drawables, graphics contexts, atoms, colormaps.
 * A GdkWindow is a widget's window (or a GtkTextView border window); a
 * GdkPixmap is an off-screen image. Both are GdkDrawables (GObjects).
 * Drawing on a window works while its expose handler runs, like on X
 * without backing store; pixmaps keep their contents.
 * ====================================================================== */
typedef GdkWindow GdkDrawable;
typedef GdkWindow GdkPixmap;
typedef GdkWindow GdkBitmap;
typedef struct _GdkGC GdkGC;
typedef struct _GdkFont GdkFont;
typedef struct _GdkColormap GdkColormap;
typedef struct _GdkVisual GdkVisual;
typedef struct _GdkDragContext GdkDragContext;
typedef struct { gint x, y; } GdkPoint;
typedef struct { gint x1, y1, x2, y2; } GdkSegment;

#define GDK_TYPE_DRAWABLE (gdk_drawable_get_type ())
#define GDK_TYPE_WINDOW   GDK_TYPE_DRAWABLE
#define GDK_TYPE_PIXMAP   GDK_TYPE_DRAWABLE
#define GDK_DRAWABLE(o)   ((GdkDrawable *) (o))
#define GDK_WINDOW(o)     ((GdkWindow *) (o))
#define GDK_PIXMAP(o)     ((GdkPixmap *) (o))
#define GDK_IS_DRAWABLE(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_DRAWABLE))
#define GDK_IS_WINDOW(o)  GDK_IS_DRAWABLE (o)
GType gdk_drawable_get_type (void) G_GNUC_CONST;
GType gdk_window_get_type (void) G_GNUC_CONST;   /* subtypes of GdkDrawable, by GDK's names */
GType gdk_pixmap_get_type (void) G_GNUC_CONST;
#define GDK_TYPE_GC       (gdk_gc_get_type ())
#define GDK_GC(o)         ((GdkGC *) (o))
#define GDK_IS_GC(o)      (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_GC))
GType gdk_gc_get_type (void) G_GNUC_CONST;

#if GTKQT_API_VERSION == 1
#define _GDK_MAKE_ATOM(val)     ((GdkAtom) (val))
#define GDK_NONE                0L   /* GTK 1: also "no window" / "no cursor" (gdk_pointer_grab) */
#else
#define _GDK_MAKE_ATOM(val)     ((GdkAtom) GUINT_TO_POINTER (val))
#define GDK_NONE                _GDK_MAKE_ATOM (0)
#endif
#define GDK_SELECTION_PRIMARY   _GDK_MAKE_ATOM (1)
#define GDK_SELECTION_SECONDARY _GDK_MAKE_ATOM (2)
#define GDK_SELECTION_CLIPBOARD _GDK_MAKE_ATOM (69)
#define GDK_TARGET_STRING       _GDK_MAKE_ATOM (31)
#define GDK_SELECTION_TYPE_STRING _GDK_MAKE_ATOM (31)
GdkAtom gdk_atom_intern (const gchar *atom_name, gboolean only_if_exists);
GdkAtom gdk_atom_intern_static_string (const gchar *atom_name);
gchar  *gdk_atom_name (GdkAtom atom);

typedef enum { GDK_COPY, GDK_INVERT, GDK_XOR, GDK_CLEAR, GDK_AND, GDK_AND_REVERSE, GDK_AND_INVERT, GDK_NOOP,
               GDK_OR, GDK_EQUIV, GDK_OR_REVERSE, GDK_COPY_INVERT, GDK_OR_INVERT, GDK_NAND, GDK_NOR, GDK_SET } GdkFunction;
typedef enum { GDK_SOLID, GDK_TILED, GDK_STIPPLED, GDK_OPAQUE_STIPPLED } GdkFill;
typedef enum { GDK_LINE_SOLID, GDK_LINE_ON_OFF_DASH, GDK_LINE_DOUBLE_DASH } GdkLineStyle;
typedef enum { GDK_CAP_NOT_LAST, GDK_CAP_BUTT, GDK_CAP_ROUND, GDK_CAP_PROJECTING } GdkCapStyle;
typedef enum { GDK_JOIN_MITER, GDK_JOIN_ROUND, GDK_JOIN_BEVEL } GdkJoinStyle;
GType gdk_line_style_get_type (void) G_GNUC_CONST;
GType gdk_cap_style_get_type (void) G_GNUC_CONST;
GType gdk_join_style_get_type (void) G_GNUC_CONST;
GType gdk_fill_get_type (void) G_GNUC_CONST;
#define GDK_TYPE_LINE_STYLE (gdk_line_style_get_type ())
#define GDK_TYPE_CAP_STYLE  (gdk_cap_style_get_type ())
#define GDK_TYPE_JOIN_STYLE (gdk_join_style_get_type ())
#define GDK_TYPE_FILL       (gdk_fill_get_type ())
/* the priority GDK redraws at (idle handlers above it run before drawing) */
#define GDK_PRIORITY_REDRAW (G_PRIORITY_HIGH_IDLE + 20)
#ifndef GDK_PRIORITY_EVENTS
#define GDK_PRIORITY_EVENTS (G_PRIORITY_DEFAULT)
#endif

/* GdkRegion (GTK 2): a set of pixels, as X regions are */
typedef struct _GdkRegion GdkRegion;
typedef enum { GDK_EVEN_ODD_RULE, GDK_WINDING_RULE } GdkFillRule;
typedef enum { GDK_OVERLAP_RECTANGLE_IN, GDK_OVERLAP_RECTANGLE_OUT, GDK_OVERLAP_RECTANGLE_PART } GdkOverlapType;
typedef struct { gint x, y, width; } GdkSpan;
typedef void (*GdkSpanFunc) (GdkSpan *span, gpointer data);
GdkRegion     *gdk_region_new (void);
GdkRegion     *gdk_region_polygon (const GdkPoint *points, gint n_points, GdkFillRule fill_rule);
GdkRegion     *gdk_region_copy (const GdkRegion *region);
GdkRegion     *gdk_region_rectangle (const GdkRectangle *rectangle);
void           gdk_region_destroy (GdkRegion *region);
void           gdk_region_get_clipbox (const GdkRegion *region, GdkRectangle *rectangle);
void           gdk_region_get_rectangles (const GdkRegion *region, GdkRectangle **rectangles, gint *n_rectangles);
gboolean       gdk_region_empty (const GdkRegion *region);
gboolean       gdk_region_equal (const GdkRegion *region1, const GdkRegion *region2);
gboolean       gdk_region_rect_equal (const GdkRegion *region, const GdkRectangle *rectangle);
gboolean       gdk_region_point_in (const GdkRegion *region, int x, int y);
GdkOverlapType gdk_region_rect_in (const GdkRegion *region, const GdkRectangle *rectangle);
void           gdk_region_offset (GdkRegion *region, gint dx, gint dy);
void           gdk_region_shrink (GdkRegion *region, gint dx, gint dy);
void           gdk_region_union_with_rect (GdkRegion *region, const GdkRectangle *rect);
void           gdk_region_intersect (GdkRegion *source1, const GdkRegion *source2);
void           gdk_region_union (GdkRegion *source1, const GdkRegion *source2);
void           gdk_region_subtract (GdkRegion *source1, const GdkRegion *source2);
void           gdk_region_xor (GdkRegion *source1, const GdkRegion *source2);
void           gdk_region_spans_intersect_foreach (GdkRegion *region, const GdkSpan *spans, int n_spans, gboolean sorted,
                                                   GdkSpanFunc function, gpointer data);
void           gdk_window_invalidate_region (GdkWindow *window, const cairo_region_t *region, gboolean invalidate_children);
void           gtkqt_window_invalidate_gdkregion (GdkWindow *window, const GdkRegion *region, gboolean invalidate_children);
GdkRegion     *gdk_window_get_update_area (GdkWindow *window);
void           gdk_window_process_updates (GdkWindow *window, gboolean update_children);
void           gdk_window_process_all_updates (void);
void           gdk_window_begin_paint_region (GdkWindow *window, const GdkRegion *region);
void           gdk_window_begin_paint_rect (GdkWindow *window, const GdkRectangle *rectangle);
void           gdk_window_end_paint (GdkWindow *window);
void           gdk_window_freeze_updates (GdkWindow *window);
void           gdk_window_thaw_updates (GdkWindow *window);
void           gdk_cairo_region (cairo_t *cr, const GdkRegion *region);
typedef enum { GDK_CLIP_BY_CHILDREN, GDK_INCLUDE_INFERIORS } GdkSubwindowMode;
typedef enum {
  GDK_GC_FOREGROUND = 1 << 0, GDK_GC_BACKGROUND = 1 << 1, GDK_GC_FONT = 1 << 2, GDK_GC_FUNCTION = 1 << 3,
  GDK_GC_FILL = 1 << 4, GDK_GC_TILE = 1 << 5, GDK_GC_STIPPLE = 1 << 6, GDK_GC_CLIP_MASK = 1 << 7,
  GDK_GC_SUBWINDOW = 1 << 8, GDK_GC_TS_X_ORIGIN = 1 << 9, GDK_GC_TS_Y_ORIGIN = 1 << 10,
  GDK_GC_CLIP_X_ORIGIN = 1 << 11, GDK_GC_CLIP_Y_ORIGIN = 1 << 12, GDK_GC_EXPOSURES = 1 << 13,
  GDK_GC_LINE_WIDTH = 1 << 14, GDK_GC_LINE_STYLE = 1 << 15, GDK_GC_CAP_STYLE = 1 << 16, GDK_GC_JOIN_STYLE = 1 << 17
} GdkGCValuesMask;
typedef struct {
  GdkColor foreground, background;
  GdkFont *font;
  GdkFunction function;
  GdkFill fill;
  GdkPixmap *tile, *stipple, *clip_mask;
  GdkSubwindowMode subwindow_mode;
  gint ts_x_origin, ts_y_origin, clip_x_origin, clip_y_origin;
  gint graphics_exposures;
  gint line_width;
  GdkLineStyle line_style;
  GdkCapStyle cap_style;
  GdkJoinStyle join_style;
} GdkGCValues;

GdkGC   *gdk_gc_new (GdkDrawable *drawable);
GdkGC   *gdk_gc_new_with_values (GdkDrawable *drawable, GdkGCValues *values, GdkGCValuesMask values_mask);
void     gdk_gc_get_values (GdkGC *gc, GdkGCValues *values);
void     gdk_gc_set_values (GdkGC *gc, GdkGCValues *values, GdkGCValuesMask values_mask);
void     gdk_gc_set_foreground (GdkGC *gc, const GdkColor *color);
void     gdk_gc_set_background (GdkGC *gc, const GdkColor *color);
void     gdk_gc_set_rgb_fg_color (GdkGC *gc, const GdkColor *color);
void     gdk_gc_set_rgb_bg_color (GdkGC *gc, const GdkColor *color);
void     gdk_gc_set_font (GdkGC *gc, GdkFont *font);
void     gdk_gc_set_function (GdkGC *gc, GdkFunction function);
void     gdk_gc_set_fill (GdkGC *gc, GdkFill fill);
void     gdk_gc_set_tile (GdkGC *gc, GdkPixmap *tile);
void     gdk_gc_set_stipple (GdkGC *gc, GdkPixmap *stipple);
void     gdk_gc_set_ts_origin (GdkGC *gc, gint x, gint y);
void     gdk_gc_set_clip_origin (GdkGC *gc, gint x, gint y);
void     gdk_gc_set_clip_mask (GdkGC *gc, GdkBitmap *mask);
void     gdk_gc_set_clip_rectangle (GdkGC *gc, const GdkRectangle *rectangle);
void     gdk_gc_set_clip_region (GdkGC *gc, const GdkRegion *region);
void     gdk_gc_set_subwindow (GdkGC *gc, GdkSubwindowMode mode);
void     gdk_gc_set_exposures (GdkGC *gc, gboolean exposures);
void     gdk_gc_set_line_attributes (GdkGC *gc, gint line_width, GdkLineStyle line_style, GdkCapStyle cap_style, GdkJoinStyle join_style);
void     gdk_gc_set_dashes (GdkGC *gc, gint dash_offset, gint8 dash_list[], gint n);
void     gdk_gc_copy (GdkGC *dst_gc, GdkGC *src_gc);
GdkGC   *gdk_gc_ref (GdkGC *gc);
void     gdk_gc_unref (GdkGC *gc);
#define  gdk_gc_destroy gdk_gc_unref

void     gdk_draw_point (GdkDrawable *drawable, GdkGC *gc, gint x, gint y);
void     gdk_draw_points (GdkDrawable *drawable, GdkGC *gc, const GdkPoint *points, gint n_points);
void     gdk_draw_line (GdkDrawable *drawable, GdkGC *gc, gint x1, gint y1, gint x2, gint y2);
void     gdk_draw_lines (GdkDrawable *drawable, GdkGC *gc, const GdkPoint *points, gint n_points);
void     gdk_draw_segments (GdkDrawable *drawable, GdkGC *gc, const GdkSegment *segs, gint n_segs);
void     gdk_draw_rectangle (GdkDrawable *drawable, GdkGC *gc, gboolean filled, gint x, gint y, gint width, gint height);
void     gdk_draw_arc (GdkDrawable *drawable, GdkGC *gc, gboolean filled, gint x, gint y, gint width, gint height, gint angle1, gint angle2);
void     gdk_draw_polygon (GdkDrawable *drawable, GdkGC *gc, gboolean filled, const GdkPoint *points, gint n_points);
void     gdk_draw_drawable (GdkDrawable *drawable, GdkGC *gc, GdkDrawable *src, gint xsrc, gint ysrc, gint xdest, gint ydest, gint width, gint height);
#define  gdk_draw_pixmap gdk_draw_drawable
#define  gdk_window_copy_area(d, gc, x, y, s, sx, sy, w, h) gdk_draw_drawable ((d), (gc), (s), (sx), (sy), (x), (y), (w), (h))
void     gdk_draw_pixbuf (GdkDrawable *drawable, GdkGC *gc, const GdkPixbuf *pixbuf, gint src_x, gint src_y, gint dest_x, gint dest_y,
                          gint width, gint height, gint dither, gint x_dither, gint y_dither);
void     gdk_draw_layout (GdkDrawable *drawable, GdkGC *gc, gint x, gint y, PangoLayout *layout);
void     gdk_draw_layout_line (GdkDrawable *drawable, GdkGC *gc, gint x, gint y, PangoLayoutLine *line);
void     gdk_draw_layout_with_colors (GdkDrawable *drawable, GdkGC *gc, gint x, gint y, PangoLayout *layout,
                                      const GdkColor *foreground, const GdkColor *background);
void     gdk_drawable_get_size (GdkDrawable *drawable, gint *width, gint *height);
gint     gdk_drawable_get_depth (GdkDrawable *drawable);
#define  gdk_window_get_size gdk_drawable_get_size
void     gdk_window_get_geometry (GdkWindow *window, gint *x, gint *y, gint *width, gint *height, gint *depth);
void     gdk_window_get_position (GdkWindow *window, gint *x, gint *y);
gint     gdk_window_get_origin (GdkWindow *window, gint *x, gint *y);
GdkWindow *gdk_window_get_pointer (GdkWindow *window, gint *x, gint *y, GdkModifierType *mask);
/* the drawable's pixels (a window's backing store) into dest, or a new pixbuf */
GdkPixbuf *gdk_pixbuf_get_from_drawable (GdkPixbuf *dest, GdkDrawable *src, GdkColormap *cmap, int src_x, int src_y,
                                         int dest_x, int dest_y, int width, int height);
#if GTKQT_API_VERSION >= 3   /* GTK 2 programs that need it carry their own */
GdkPixbuf *gdk_pixbuf_get_from_surface (cairo_surface_t *surface, gint src_x, gint src_y, gint width, gint height);
#endif
GdkPixbuf *gdk_pixbuf_get_from_window (GdkWindow *window, gint src_x, gint src_y, gint width, gint height);

/* Devices: the core pointer and keyboard, and the tools of graphics
 * tablets (pen, eraser ...) Qt reports, with pressure and tilt; widgets
 * get a tool's events once they ask for extension events (GTK 2) */
typedef struct _GdkDeviceManager GdkDeviceManager;
typedef enum { GDK_SOURCE_MOUSE, GDK_SOURCE_PEN, GDK_SOURCE_ERASER, GDK_SOURCE_CURSOR, GDK_SOURCE_KEYBOARD,
               GDK_SOURCE_TOUCHSCREEN, GDK_SOURCE_TOUCHPAD, GDK_SOURCE_TRACKPOINT, GDK_SOURCE_TABLET_PAD } GdkInputSource;
typedef enum { GDK_MODE_DISABLED, GDK_MODE_SCREEN, GDK_MODE_WINDOW } GdkInputMode;
GType gdk_input_mode_get_type (void) G_GNUC_CONST;
#define GDK_TYPE_INPUT_MODE (gdk_input_mode_get_type ())
typedef enum { GDK_AXIS_IGNORE, GDK_AXIS_X, GDK_AXIS_Y, GDK_AXIS_PRESSURE, GDK_AXIS_XTILT, GDK_AXIS_YTILT, GDK_AXIS_WHEEL,
               GDK_AXIS_DISTANCE, GDK_AXIS_ROTATION, GDK_AXIS_SLIDER, GDK_AXIS_LAST } GdkAxisUse;
GType gdk_axis_use_get_type (void) G_GNUC_CONST;
#define GDK_TYPE_AXIS_USE (gdk_axis_use_get_type ())
GType gdk_input_source_get_type (void) G_GNUC_CONST;
#define GDK_TYPE_INPUT_SOURCE (gdk_input_source_get_type ())
typedef enum { GDK_EXTENSION_EVENTS_NONE, GDK_EXTENSION_EVENTS_ALL, GDK_EXTENSION_EVENTS_CURSOR } GdkExtensionMode;
typedef struct _GdkDeviceAxis { GdkAxisUse use; gdouble min; gdouble max; } GdkDeviceAxis;
typedef struct _GdkDeviceKey { guint keyval; GdkModifierType modifiers; } GdkDeviceKey;
/* GTK 2's public fields */
struct _GdkDevice {
  GObject parent_instance;
  gchar *name;
  GdkInputSource source;
  GdkInputMode mode;
  gboolean has_cursor;
  gint num_axes;
  GdkDeviceAxis *axes;
  gint num_keys;
  GdkDeviceKey *keys;
};
#define GDK_TYPE_DEVICE   (gdk_device_get_type ())
#define GDK_DEVICE(o)     (G_TYPE_CHECK_INSTANCE_CAST ((o), GDK_TYPE_DEVICE, GdkDevice))
#define GDK_IS_DEVICE(o)  (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_DEVICE))
GType       gdk_device_get_type (void) G_GNUC_CONST;
GList      *gdk_devices_list (void);
GdkDevice  *gdk_device_get_core_pointer (void);
void        gdk_device_set_source (GdkDevice *device, GdkInputSource source);
gboolean    gdk_device_set_mode (GdkDevice *device, GdkInputMode mode);
GdkInputMode gdk_device_get_mode (GdkDevice *device);
void        gdk_device_set_key (GdkDevice *device, guint index_, guint keyval, GdkModifierType modifiers);
void        gdk_device_set_axis_use (GdkDevice *device, guint index_, GdkAxisUse use);
GdkAxisUse  gdk_device_get_axis_use (GdkDevice *device, guint index_);
gint        gdk_device_get_n_axes (GdkDevice *device);
gboolean    gdk_device_get_has_cursor (GdkDevice *device);
void        gdk_device_get_state (GdkDevice *device, GdkWindow *window, gdouble *axes, GdkModifierType *mask);
gboolean    gdk_device_get_axis (GdkDevice *device, gdouble *axes, GdkAxisUse use, gdouble *value);
#define GDK_MAX_TIMECOORD_AXES 128
typedef struct _GdkTimeCoord { guint32 time; gdouble axes[GDK_MAX_TIMECOORD_AXES]; } GdkTimeCoord;
gboolean    gdk_device_get_history (GdkDevice *device, GdkWindow *window, guint32 start, guint32 stop,
                                    GdkTimeCoord ***events, gint *n_events);
void        gdk_device_free_history (GdkTimeCoord **events, gint n_events);
gboolean    gdk_event_get_axis (const GdkEvent *event, GdkAxisUse axis_use, gdouble *value);
void        gdk_input_set_extension_events (GdkWindow *window, gint mask, GdkExtensionMode mode);
GdkWindow  *gdk_window_get_device_position (GdkWindow *window, GdkDevice *device, gint *x, gint *y, GdkModifierType *mask);
void        gdk_device_get_position (GdkDevice *device, GdkScreen **screen, gint *x, gint *y);
const gchar *gdk_device_get_name (GdkDevice *device);
GdkInputSource gdk_device_get_source (GdkDevice *device);
GdkDevice  *gdk_device_get_associated_device (GdkDevice *device);
GdkSeat    *gdk_display_get_default_seat (GdkDisplay *display);
GdkDevice  *gdk_seat_get_pointer (GdkSeat *seat);
GdkDevice  *gdk_seat_get_keyboard (GdkSeat *seat);
GdkDeviceManager *gdk_display_get_device_manager (GdkDisplay *display);
GdkDevice  *gdk_device_manager_get_client_pointer (GdkDeviceManager *device_manager);

/* GTK 3: device types and tools, seats and grabs */
typedef enum { GDK_DEVICE_TYPE_MASTER, GDK_DEVICE_TYPE_SLAVE, GDK_DEVICE_TYPE_FLOATING } GdkDeviceType;
typedef enum {
  GDK_DEVICE_TOOL_TYPE_UNKNOWN, GDK_DEVICE_TOOL_TYPE_PEN, GDK_DEVICE_TOOL_TYPE_ERASER, GDK_DEVICE_TOOL_TYPE_BRUSH,
  GDK_DEVICE_TOOL_TYPE_PENCIL, GDK_DEVICE_TOOL_TYPE_AIRBRUSH, GDK_DEVICE_TOOL_TYPE_MOUSE, GDK_DEVICE_TOOL_TYPE_LENS
} GdkDeviceToolType;
GType gdk_device_tool_type_get_type (void) G_GNUC_CONST;
#define GDK_TYPE_DEVICE_TOOL_TYPE (gdk_device_tool_type_get_type ())
typedef struct _GdkDeviceTool GdkDeviceTool;
typedef enum {
  GDK_SEAT_CAPABILITY_NONE = 0, GDK_SEAT_CAPABILITY_POINTER = 1 << 0, GDK_SEAT_CAPABILITY_TOUCH = 1 << 1,
  GDK_SEAT_CAPABILITY_TABLET_STYLUS = 1 << 2, GDK_SEAT_CAPABILITY_KEYBOARD = 1 << 3,
  GDK_SEAT_CAPABILITY_ALL_POINTING = 7, GDK_SEAT_CAPABILITY_ALL = 15
} GdkSeatCapabilities;
typedef void (*GdkSeatGrabPrepareFunc) (GdkSeat *seat, GdkWindow *window, gpointer user_data);
#define GDK_TYPE_SEAT (gdk_seat_get_type ())
#define GDK_SEAT(o)   ((GdkSeat *) (o))
#define GDK_TYPE_DEVICE_TOOL (gdk_device_tool_get_type ())
GType          gdk_seat_get_type (void) G_GNUC_CONST;
GType          gdk_device_tool_get_type (void) G_GNUC_CONST;
GdkDeviceType  gdk_device_get_device_type (GdkDevice *device);
GdkDisplay    *gdk_device_get_display (GdkDevice *device);
GdkSeat       *gdk_device_get_seat (GdkDevice *device);
gboolean       gdk_device_get_key (GdkDevice *device, guint index_, guint *keyval, GdkModifierType *modifiers);
gint           gdk_device_get_n_keys (GdkDevice *device);
const gchar   *gdk_device_get_product_id (GdkDevice *device);
const gchar   *gdk_device_get_vendor_id (GdkDevice *device);
GdkWindow     *gdk_device_get_window_at_position (GdkDevice *device, gint *win_x, gint *win_y);
GList         *gdk_device_list_axes (GdkDevice *device);
GList         *gdk_device_list_slave_devices (GdkDevice *device);
void           gdk_device_warp (GdkDevice *device, GdkScreen *screen, gint x, gint y);
GdkDeviceTool *gdk_event_get_device_tool (const GdkEvent *event);
guint64        gdk_device_tool_get_hardware_id (GdkDeviceTool *tool);
guint64        gdk_device_tool_get_serial (GdkDeviceTool *tool);
GdkDeviceToolType gdk_device_tool_get_tool_type (GdkDeviceTool *tool);
GdkDisplay    *gdk_seat_get_display (GdkSeat *seat);
GdkSeatCapabilities gdk_seat_get_capabilities (GdkSeat *seat);
GList         *gdk_seat_get_slaves (GdkSeat *seat, GdkSeatCapabilities capabilities);
GdkGrabStatus  gdk_seat_grab (GdkSeat *seat, GdkWindow *window, GdkSeatCapabilities capabilities, gboolean owner_events,
                              GdkCursor *cursor, const GdkEvent *event, GdkSeatGrabPrepareFunc prepare_func,
                              gpointer prepare_func_data);
void           gdk_seat_ungrab (GdkSeat *seat);
GdkGrabStatus  gdk_device_grab (GdkDevice *device, GdkWindow *window, GdkGrabOwnership grab_ownership, gboolean owner_events,
                                GdkEventMask event_mask, GdkCursor *cursor, guint32 time_);
void           gdk_device_ungrab (GdkDevice *device, guint32 time_);
GList         *gdk_display_list_seats (GdkDisplay *display);

/* the display manager: one display, Qt's */
typedef struct _GdkDisplayManager GdkDisplayManager;
#define GDK_TYPE_DISPLAY_MANAGER (gdk_display_manager_get_type ())
GType              gdk_display_manager_get_type (void) G_GNUC_CONST;
GdkDisplayManager *gdk_display_manager_get (void);
GSList            *gdk_display_manager_list_displays (GdkDisplayManager *manager);
GdkDisplay        *gdk_display_manager_get_default_display (GdkDisplayManager *manager);

/* the keymap: Qt's keyboard layout is not exposed, so a keycode is a key
 * value (as with a single-group layout) */
typedef struct _GdkKeymap GdkKeymap;
typedef struct _GdkKeymapKey { guint keycode; gint group; gint level; } GdkKeymapKey;
/* GdkModifierIntent and its two functions are GTK 3's: GTK 2 programs
 * (GIMP 2.10) declare their own */
#if GTKQT_API_VERSION >= 3
typedef enum {
  GDK_MODIFIER_INTENT_PRIMARY_ACCELERATOR, GDK_MODIFIER_INTENT_CONTEXT_MENU, GDK_MODIFIER_INTENT_EXTEND_SELECTION,
  GDK_MODIFIER_INTENT_MODIFY_SELECTION, GDK_MODIFIER_INTENT_NO_TEXT_INPUT, GDK_MODIFIER_INTENT_SHIFT_GROUP,
  GDK_MODIFIER_INTENT_DEFAULT_MOD_MASK
} GdkModifierIntent;
#endif
#define GDK_TYPE_KEYMAP (gdk_keymap_get_type ())
#define GDK_KEYMAP(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GDK_TYPE_KEYMAP, GdkKeymap))
/* the start-up notification is over (no-op without a launcher protocol) */
void gdk_notify_startup_complete (void);
#define GDK_IS_KEYMAP(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_KEYMAP))
GType           gdk_keymap_get_type (void) G_GNUC_CONST;
GdkKeymap      *gdk_keymap_get_default (void);
GdkKeymap      *gdk_keymap_get_for_display (GdkDisplay *display);
guint           gdk_keymap_lookup_key (GdkKeymap *keymap, const GdkKeymapKey *key);
gboolean        gdk_keymap_translate_keyboard_state (GdkKeymap *keymap, guint hardware_keycode, GdkModifierType state,
                                                     gint group, guint *keyval, gint *effective_group, gint *level,
                                                     GdkModifierType *consumed_modifiers);
gboolean        gdk_keymap_get_entries_for_keyval (GdkKeymap *keymap, guint keyval, GdkKeymapKey **keys, gint *n_keys);
gboolean        gdk_keymap_get_entries_for_keycode (GdkKeymap *keymap, guint hardware_keycode, GdkKeymapKey **keys,
                                                    guint **keyvals, gint *n_entries);
void            gdk_keymap_add_virtual_modifiers (GdkKeymap *keymap, GdkModifierType *state);
gboolean        gdk_keymap_map_virtual_modifiers (GdkKeymap *keymap, GdkModifierType *state);
#if GTKQT_API_VERSION >= 3
GdkModifierType gdk_keymap_get_modifier_mask (GdkKeymap *keymap, GdkModifierIntent intent);
#endif
GdkModifierType gdk_keymap_get_modifier_state (GdkKeymap *keymap);
gboolean        gdk_keymap_get_caps_lock_state (GdkKeymap *keymap);
gboolean        gdk_keymap_get_num_lock_state (GdkKeymap *keymap);
gboolean        gdk_keymap_have_bidi_layouts (GdkKeymap *keymap);
PangoDirection  gdk_keymap_get_direction (GdkKeymap *keymap);
void     gdk_window_clear (GdkWindow *window);
void     gdk_window_clear_area (GdkWindow *window, gint x, gint y, gint width, gint height);
void     gdk_window_clear_area_e (GdkWindow *window, gint x, gint y, gint width, gint height);
void     gdk_window_set_background (GdkWindow *window, const GdkColor *color);
void     gdk_window_set_back_pixmap (GdkWindow *window, GdkPixmap *pixmap, gboolean parent_relative);
void     gdk_window_process_updates (GdkWindow *window, gboolean update_children);
void     gdk_window_process_all_updates (void);
void     gdk_window_raise (GdkWindow *window);
void     gdk_window_lower (GdkWindow *window);
void     gdk_window_get_user_data (GdkWindow *window, gpointer *data);
GdkWindow *gdk_get_default_root_window (void);
#define  GDK_ROOT_PARENT() gdk_get_default_root_window ()
GdkPixmap *gdk_pixmap_new (GdkDrawable *drawable, gint width, gint height, gint depth);
GdkPixmap *gdk_pixmap_ref (GdkPixmap *pixmap);
void       gdk_pixmap_unref (GdkPixmap *pixmap);
#define    gdk_bitmap_ref   gdk_pixmap_ref
#define    gdk_bitmap_unref gdk_pixmap_unref

/* Colormaps: TrueColor only, every colour can be allocated. */
GdkColormap *gdk_colormap_get_system (void);
GdkVisual   *gdk_visual_get_system (void);
GdkColormap *gdk_colormap_new (GdkVisual *visual, gboolean allocate);
GdkColormap *gdk_colormap_ref (GdkColormap *cmap);
void         gdk_colormap_unref (GdkColormap *cmap);
gboolean     gdk_colormap_alloc_color (GdkColormap *colormap, GdkColor *color, gboolean writeable, gboolean best_match);
gint         gdk_colormap_alloc_colors (GdkColormap *colormap, GdkColor *colors, gint n_colors, gboolean writeable,
                                        gboolean best_match, gboolean *success);
void         gdk_colormap_free_colors (GdkColormap *colormap, const GdkColor *colors, gint n_colors);
void         gdk_colormap_query_color (GdkColormap *colormap, gulong pixel, GdkColor *result);
gboolean     gdk_color_alloc (GdkColormap *colormap, GdkColor *color);
gboolean     gdk_color_white (GdkColormap *colormap, GdkColor *color);
gboolean     gdk_color_black (GdkColormap *colormap, GdkColor *color);
GdkColor    *gdk_color_copy (const GdkColor *color);
void         gdk_color_free (GdkColor *color);
gboolean     gdk_color_equal (const GdkColor *a, const GdkColor *b);
gchar       *gdk_color_to_string (const GdkColor *color);
#define GDK_TYPE_COLOR (gdk_color_get_type ())
GType        gdk_color_get_type (void) G_GNUC_CONST;
GdkColormap *gdk_drawable_get_colormap (GdkDrawable *drawable);
#define gdk_window_get_colormap gdk_drawable_get_colormap

/* Pango on GDK */
PangoContext *gdk_pango_context_get (void);
void gdk_cairo_set_source_pixmap (cairo_t *cr, GdkPixmap *pixmap, double x, double y);

/* Drag and drop (the receiving side) */
#if GTKQT_API_VERSION >= 4
/* GTK 4 renumbered the actions (and dropped DEFAULT and PRIVATE) */
typedef enum {
  GDK_ACTION_NONE = 0, GDK_ACTION_COPY = 1 << 0, GDK_ACTION_MOVE = 1 << 1, GDK_ACTION_LINK = 1 << 2, GDK_ACTION_ASK = 1 << 3
} GdkDragAction;
#define GDK_ACTION_ALL (GDK_ACTION_COPY | GDK_ACTION_MOVE | GDK_ACTION_LINK)
#else
typedef enum {
  GDK_ACTION_DEFAULT = 1 << 0, GDK_ACTION_COPY = 1 << 1, GDK_ACTION_MOVE = 1 << 2,
  GDK_ACTION_LINK = 1 << 3, GDK_ACTION_PRIVATE = 1 << 4, GDK_ACTION_ASK = 1 << 5
} GdkDragAction;
#endif
typedef enum { GDK_DRAG_PROTO_MOTIF, GDK_DRAG_PROTO_XDND, GDK_DRAG_PROTO_ROOTWIN, GDK_DRAG_PROTO_NONE,
               GDK_DRAG_PROTO_WIN32_DROPFILES, GDK_DRAG_PROTO_OLE2, GDK_DRAG_PROTO_LOCAL } GdkDragProtocol;
struct _GdkDragContext {
  GObject parent_instance;
  GdkDragProtocol protocol;
  gboolean is_source;
  GdkWindow *source_window;
  GdkWindow *dest_window;
  GList *targets;            /* GdkAtom */
  GdkDragAction actions;
  GdkDragAction suggested_action;
  GdkDragAction action;
  guint32 start_time;
  /*< private >*/
  gpointer windowing_data;
};
#define GDK_TYPE_DRAG_CONTEXT (gdk_drag_context_get_type ())
#define GDK_DRAG_CONTEXT(o)   (G_TYPE_CHECK_INSTANCE_CAST ((o), GDK_TYPE_DRAG_CONTEXT, GdkDragContext))
#define GDK_IS_DRAG_CONTEXT(o) (G_TYPE_CHECK_INSTANCE_TYPE ((o), GDK_TYPE_DRAG_CONTEXT))
GType gdk_drag_context_get_type (void) G_GNUC_CONST;
void  gdk_drag_status (GdkDragContext *context, GdkDragAction action, guint32 time_);
GList *gdk_drag_context_list_targets (GdkDragContext *context);
GdkDragAction gdk_drag_context_get_actions (GdkDragContext *context);
GdkDragAction gdk_drag_context_get_suggested_action (GdkDragContext *context);
GdkDragAction gdk_drag_context_get_selected_action (GdkDragContext *context);
GdkWindow *gdk_drag_context_get_source_window (GdkDragContext *context);
GdkDevice *gdk_drag_context_get_device (GdkDragContext *context);
GdkWindow *gdk_drag_context_get_dest_window (GdkDragContext *context);
GdkDragProtocol gdk_drag_context_get_protocol (GdkDragContext *context);

G_END_DECLS
#ifdef GTKQT_VISIBILITY_PUSHED_GDK
#pragma GCC visibility pop
#endif

#endif /* GTKQT_GDK_H */
