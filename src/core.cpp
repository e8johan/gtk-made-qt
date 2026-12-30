/*
 * GTK made Qt - the GTK C API implemented on top of Qt
 * Copyright (C) 2010-2014 Johan Thelin, Robin Burchell and contributors
 *
 * This library is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation; either version 2.1 of the License, or (at
 * your option) any later version. See COPYING for details.
 *
 * Core: GtkWidget, GtkContainer, GtkBin, the Qt<->GObject bridge, the main
 * loop, properties, string/icon helpers.
 */
#include "gtkqt-private.h"
#include <gobject/gvaluecollector.h>

#include <QPainter>
#include <QIconEngine>
#include <QDir>
#include <QSettings>
#include <QDirIterator>
#include <QtWidgets>
#include <QEventLoop>
#include <QKeySequence>
#include <QScreen>
#include <QWindow>
#include <QRegularExpression>

#include <cstdio>
#include <dlfcn.h>
#include <cstdlib>
#include <unistd.h>

int gtkqt_api = 3;

/* ======================================================================
 * Enum GTypes (needed for enum properties and GtkBuilder)
 * ====================================================================== */
#define GTKQT_ENUM(func, Name, ...)                                         \
  extern "C" GType func (void) {                                            \
    static GType t = 0;                                                     \
    if (!t) {                                                               \
      static const GEnumValue v[] = { __VA_ARGS__, { 0, nullptr, nullptr } }; \
      t = g_enum_register_static (Name, v);                                 \
    }                                                                       \
    return t;                                                               \
  }
#define EV(val, nick) { val, #val, nick }

extern "C" GType gdk_modifier_type_get_type (void)
{
  static GType t = 0;
  if (!t) {
    static const GFlagsValue v[] = {
      EV (GDK_SHIFT_MASK, "shift-mask"), EV (GDK_LOCK_MASK, "lock-mask"), EV (GDK_CONTROL_MASK, "control-mask"),
      EV (GDK_MOD1_MASK, "mod1-mask"), EV (GDK_MOD2_MASK, "mod2-mask"), EV (GDK_MOD3_MASK, "mod3-mask"),
      EV (GDK_MOD4_MASK, "mod4-mask"), EV (GDK_MOD5_MASK, "mod5-mask"), EV (GDK_BUTTON1_MASK, "button1-mask"),
      EV (GDK_BUTTON2_MASK, "button2-mask"), EV (GDK_BUTTON3_MASK, "button3-mask"), EV (GDK_BUTTON4_MASK, "button4-mask"),
      EV (GDK_BUTTON5_MASK, "button5-mask"), EV (GDK_SUPER_MASK, "super-mask"), EV (GDK_HYPER_MASK, "hyper-mask"),
      EV (GDK_META_MASK, "meta-mask"), EV (GDK_RELEASE_MASK, "release-mask"), { 0, nullptr, nullptr } };
    t = g_flags_register_static ("GdkModifierType", v);
  }
  return t;
}
GTKQT_ENUM (gtk_widget_help_type_get_type, "GtkWidgetHelpType", EV (GTK_WIDGET_HELP_TOOLTIP, "tooltip"),
            EV (GTK_WIDGET_HELP_WHATS_THIS, "whats-this"))
GTKQT_ENUM (gdk_input_mode_get_type, "GdkInputMode", EV (GDK_MODE_DISABLED, "disabled"), EV (GDK_MODE_SCREEN, "screen"),
            EV (GDK_MODE_WINDOW, "window"))
GTKQT_ENUM (gdk_axis_use_get_type, "GdkAxisUse", EV (GDK_AXIS_IGNORE, "ignore"), EV (GDK_AXIS_X, "x"), EV (GDK_AXIS_Y, "y"),
            EV (GDK_AXIS_PRESSURE, "pressure"), EV (GDK_AXIS_XTILT, "xtilt"), EV (GDK_AXIS_YTILT, "ytilt"),
            EV (GDK_AXIS_WHEEL, "wheel"), EV (GDK_AXIS_DISTANCE, "distance"), EV (GDK_AXIS_ROTATION, "rotation"),
            EV (GDK_AXIS_SLIDER, "slider"), EV (GDK_AXIS_LAST, "last"))
GTKQT_ENUM (gdk_input_source_get_type, "GdkInputSource", EV (GDK_SOURCE_MOUSE, "mouse"), EV (GDK_SOURCE_PEN, "pen"),
            EV (GDK_SOURCE_ERASER, "eraser"), EV (GDK_SOURCE_CURSOR, "cursor"), EV (GDK_SOURCE_KEYBOARD, "keyboard"),
            EV (GDK_SOURCE_TOUCHSCREEN, "touchscreen"), EV (GDK_SOURCE_TOUCHPAD, "touchpad"),
            EV (GDK_SOURCE_TRACKPOINT, "trackpoint"), EV (GDK_SOURCE_TABLET_PAD, "tablet-pad"))
GTKQT_ENUM (gdk_device_tool_type_get_type, "GdkDeviceToolType", EV (GDK_DEVICE_TOOL_TYPE_UNKNOWN, "unknown"),
            EV (GDK_DEVICE_TOOL_TYPE_PEN, "pen"), EV (GDK_DEVICE_TOOL_TYPE_ERASER, "eraser"),
            EV (GDK_DEVICE_TOOL_TYPE_BRUSH, "brush"), EV (GDK_DEVICE_TOOL_TYPE_PENCIL, "pencil"),
            EV (GDK_DEVICE_TOOL_TYPE_AIRBRUSH, "airbrush"), EV (GDK_DEVICE_TOOL_TYPE_MOUSE, "mouse"),
            EV (GDK_DEVICE_TOOL_TYPE_LENS, "lens"))
GTKQT_ENUM (gtk_drag_result_get_type, "GtkDragResult", EV (GTK_DRAG_RESULT_SUCCESS, "success"),
            EV (GTK_DRAG_RESULT_NO_TARGET, "no-target"), EV (GTK_DRAG_RESULT_USER_CANCELLED, "user-cancelled"),
            EV (GTK_DRAG_RESULT_TIMEOUT_EXPIRED, "timeout-expired"), EV (GTK_DRAG_RESULT_GRAB_BROKEN, "grab-broken"),
            EV (GTK_DRAG_RESULT_ERROR, "error"))
GTKQT_ENUM (gtk_align_get_type, "GtkAlign", EV (GTK_ALIGN_FILL, "fill"), EV (GTK_ALIGN_START, "start"),
            EV (GTK_ALIGN_END, "end"), EV (GTK_ALIGN_CENTER, "center"), EV (GTK_ALIGN_BASELINE, "baseline"))
GTKQT_ENUM (gtk_orientation_get_type, "GtkOrientation", EV (GTK_ORIENTATION_HORIZONTAL, "horizontal"),
            EV (GTK_ORIENTATION_VERTICAL, "vertical"))
GTKQT_ENUM (gtk_wrap_mode_get_type, "GtkWrapMode", EV (GTK_WRAP_NONE, "none"), EV (GTK_WRAP_CHAR, "char"),
            EV (GTK_WRAP_WORD, "word"), EV (GTK_WRAP_WORD_CHAR, "word-char"))
GTKQT_ENUM (gtk_justification_get_type, "GtkJustification", EV (GTK_JUSTIFY_LEFT, "left"),
            EV (GTK_JUSTIFY_RIGHT, "right"), EV (GTK_JUSTIFY_CENTER, "center"), EV (GTK_JUSTIFY_FILL, "fill"))
GTKQT_ENUM (gtk_policy_type_get_type, "GtkPolicyType", EV (GTK_POLICY_ALWAYS, "always"),
            EV (GTK_POLICY_AUTOMATIC, "automatic"), EV (GTK_POLICY_NEVER, "never"), EV (GTK_POLICY_EXTERNAL, "external"))
GTKQT_ENUM (gtk_position_type_get_type, "GtkPositionType", EV (GTK_POS_LEFT, "left"), EV (GTK_POS_RIGHT, "right"),
            EV (GTK_POS_TOP, "top"), EV (GTK_POS_BOTTOM, "bottom"))
GTKQT_ENUM (gtk_selection_mode_get_type, "GtkSelectionMode", EV (GTK_SELECTION_NONE, "none"),
            EV (GTK_SELECTION_SINGLE, "single"), EV (GTK_SELECTION_BROWSE, "browse"), EV (GTK_SELECTION_MULTIPLE, "multiple"))
GTKQT_ENUM (gtk_window_position_get_type, "GtkWindowPosition", EV (GTK_WIN_POS_NONE, "none"),
            EV (GTK_WIN_POS_CENTER, "center"), EV (GTK_WIN_POS_MOUSE, "mouse"),
            EV (GTK_WIN_POS_CENTER_ALWAYS, "center-always"), EV (GTK_WIN_POS_CENTER_ON_PARENT, "center-on-parent"))
GTKQT_ENUM (gdk_window_type_hint_get_type, "GdkWindowTypeHint", EV (GDK_WINDOW_TYPE_HINT_NORMAL, "normal"),
            EV (GDK_WINDOW_TYPE_HINT_DIALOG, "dialog"), EV (GDK_WINDOW_TYPE_HINT_MENU, "menu"),
            EV (GDK_WINDOW_TYPE_HINT_TOOLBAR, "toolbar"), EV (GDK_WINDOW_TYPE_HINT_SPLASHSCREEN, "splashscreen"),
            EV (GDK_WINDOW_TYPE_HINT_UTILITY, "utility"), EV (GDK_WINDOW_TYPE_HINT_DOCK, "dock"),
            EV (GDK_WINDOW_TYPE_HINT_DESKTOP, "desktop"), EV (GDK_WINDOW_TYPE_HINT_DROPDOWN_MENU, "dropdown-menu"),
            EV (GDK_WINDOW_TYPE_HINT_POPUP_MENU, "popup-menu"), EV (GDK_WINDOW_TYPE_HINT_TOOLTIP, "tooltip"),
            EV (GDK_WINDOW_TYPE_HINT_NOTIFICATION, "notification"), EV (GDK_WINDOW_TYPE_HINT_COMBO, "combo"),
            EV (GDK_WINDOW_TYPE_HINT_DND, "dnd"))
GTKQT_ENUM (gtk_anchor_type_get_type, "GtkAnchorType", EV (GTK_ANCHOR_CENTER, "center"), EV (GTK_ANCHOR_NORTH, "north"),
            EV (GTK_ANCHOR_NORTH_WEST, "north-west"), EV (GTK_ANCHOR_NORTH_EAST, "north-east"), EV (GTK_ANCHOR_SOUTH, "south"),
            EV (GTK_ANCHOR_SOUTH_WEST, "south-west"), EV (GTK_ANCHOR_SOUTH_EAST, "south-east"), EV (GTK_ANCHOR_WEST, "west"),
            EV (GTK_ANCHOR_EAST, "east"))
GTKQT_ENUM (gdk_line_style_get_type, "GdkLineStyle", EV (GDK_LINE_SOLID, "solid"), EV (GDK_LINE_ON_OFF_DASH, "on-off-dash"),
            EV (GDK_LINE_DOUBLE_DASH, "double-dash"))
GTKQT_ENUM (gdk_cap_style_get_type, "GdkCapStyle", EV (GDK_CAP_NOT_LAST, "not-last"), EV (GDK_CAP_BUTT, "butt"),
            EV (GDK_CAP_ROUND, "round"), EV (GDK_CAP_PROJECTING, "projecting"))
GTKQT_ENUM (gdk_join_style_get_type, "GdkJoinStyle", EV (GDK_JOIN_MITER, "miter"), EV (GDK_JOIN_ROUND, "round"),
            EV (GDK_JOIN_BEVEL, "bevel"))
GTKQT_ENUM (gdk_fill_get_type, "GdkFill", EV (GDK_SOLID, "solid"), EV (GDK_TILED, "tiled"), EV (GDK_STIPPLED, "stippled"),
            EV (GDK_OPAQUE_STIPPLED, "opaque-stippled"))
GTKQT_ENUM (gtk_direction_type_get_type, "GtkDirectionType", EV (GTK_DIR_TAB_FORWARD, "tab-forward"),
            EV (GTK_DIR_TAB_BACKWARD, "tab-backward"), EV (GTK_DIR_UP, "up"), EV (GTK_DIR_DOWN, "down"), EV (GTK_DIR_LEFT, "left"),
            EV (GTK_DIR_RIGHT, "right"))
GTKQT_ENUM (gtk_tree_view_column_sizing_get_type, "GtkTreeViewColumnSizing", EV (GTK_TREE_VIEW_COLUMN_GROW_ONLY, "grow-only"),
            EV (GTK_TREE_VIEW_COLUMN_AUTOSIZE, "autosize"), EV (GTK_TREE_VIEW_COLUMN_FIXED, "fixed"))
GTKQT_ENUM (gtk_delete_type_get_type, "GtkDeleteType", EV (GTK_DELETE_CHARS, "chars"), EV (GTK_DELETE_WORD_ENDS, "word-ends"),
            EV (GTK_DELETE_WORDS, "words"), EV (GTK_DELETE_DISPLAY_LINES, "display-lines"),
            EV (GTK_DELETE_DISPLAY_LINE_ENDS, "display-line-ends"), EV (GTK_DELETE_PARAGRAPH_ENDS, "paragraph-ends"),
            EV (GTK_DELETE_PARAGRAPHS, "paragraphs"), EV (GTK_DELETE_WHITESPACE, "whitespace"))
GTKQT_ENUM (gtk_movement_step_get_type, "GtkMovementStep", EV (GTK_MOVEMENT_LOGICAL_POSITIONS, "logical-positions"),
            EV (GTK_MOVEMENT_VISUAL_POSITIONS, "visual-positions"), EV (GTK_MOVEMENT_WORDS, "words"),
            EV (GTK_MOVEMENT_DISPLAY_LINES, "display-lines"), EV (GTK_MOVEMENT_DISPLAY_LINE_ENDS, "display-line-ends"),
            EV (GTK_MOVEMENT_PARAGRAPHS, "paragraphs"), EV (GTK_MOVEMENT_PARAGRAPH_ENDS, "paragraph-ends"),
            EV (GTK_MOVEMENT_PAGES, "pages"), EV (GTK_MOVEMENT_BUFFER_ENDS, "buffer-ends"),
            EV (GTK_MOVEMENT_HORIZONTAL_PAGES, "horizontal-pages"))
GTKQT_ENUM (gtk_arrow_type_get_type, "GtkArrowType", EV (GTK_ARROW_UP, "up"), EV (GTK_ARROW_DOWN, "down"),
            EV (GTK_ARROW_LEFT, "left"), EV (GTK_ARROW_RIGHT, "right"), EV (GTK_ARROW_NONE, "none"))
GTKQT_ENUM (gtk_shadow_type_get_type, "GtkShadowType", EV (GTK_SHADOW_NONE, "none"), EV (GTK_SHADOW_IN, "in"),
            EV (GTK_SHADOW_OUT, "out"), EV (GTK_SHADOW_ETCHED_IN, "etched-in"), EV (GTK_SHADOW_ETCHED_OUT, "etched-out"))
GTKQT_ENUM (gtk_relief_style_get_type, "GtkReliefStyle", EV (GTK_RELIEF_NORMAL, "normal"),
            EV (GTK_RELIEF_HALF, "half"), EV (GTK_RELIEF_NONE, "none"))
GTKQT_ENUM (gtk_message_type_get_type, "GtkMessageType", EV (GTK_MESSAGE_INFO, "info"),
            EV (GTK_MESSAGE_WARNING, "warning"), EV (GTK_MESSAGE_QUESTION, "question"),
            EV (GTK_MESSAGE_ERROR, "error"), EV (GTK_MESSAGE_OTHER, "other"))
GTKQT_ENUM (gtk_buttons_type_get_type, "GtkButtonsType", EV (GTK_BUTTONS_NONE, "none"), EV (GTK_BUTTONS_OK, "ok"),
            EV (GTK_BUTTONS_CLOSE, "close"), EV (GTK_BUTTONS_CANCEL, "cancel"), EV (GTK_BUTTONS_YES_NO, "yes-no"),
            EV (GTK_BUTTONS_OK_CANCEL, "ok-cancel"))
GTKQT_ENUM (gtk_stack_transition_type_get_type, "GtkStackTransitionType", EV (GTK_STACK_TRANSITION_TYPE_NONE, "none"),
            EV (GTK_STACK_TRANSITION_TYPE_CROSSFADE, "crossfade"), EV (GTK_STACK_TRANSITION_TYPE_SLIDE_RIGHT, "slide-right"),
            EV (GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT, "slide-left"), EV (GTK_STACK_TRANSITION_TYPE_SLIDE_UP, "slide-up"),
            EV (GTK_STACK_TRANSITION_TYPE_SLIDE_DOWN, "slide-down"),
            EV (GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT, "slide-left-right"),
            EV (GTK_STACK_TRANSITION_TYPE_SLIDE_UP_DOWN, "slide-up-down"))
GTKQT_ENUM (gtk_license_get_type, "GtkLicense", EV (GTK_LICENSE_UNKNOWN, "unknown"), EV (GTK_LICENSE_CUSTOM, "custom"),
            EV (GTK_LICENSE_GPL_2_0, "gpl-2-0"), EV (GTK_LICENSE_GPL_3_0, "gpl-3-0"), EV (GTK_LICENSE_LGPL_2_1, "lgpl-2-1"),
            EV (GTK_LICENSE_LGPL_3_0, "lgpl-3-0"), EV (GTK_LICENSE_BSD, "bsd"), EV (GTK_LICENSE_MIT_X11, "mit-x11"),
            EV (GTK_LICENSE_ARTISTIC, "artistic"), EV (GTK_LICENSE_GPL_2_0_ONLY, "gpl-2-0-only"),
            EV (GTK_LICENSE_GPL_3_0_ONLY, "gpl-3-0-only"), EV (GTK_LICENSE_LGPL_2_1_ONLY, "lgpl-2-1-only"),
            EV (GTK_LICENSE_LGPL_3_0_ONLY, "lgpl-3-0-only"), EV (GTK_LICENSE_AGPL_3_0, "agpl-3-0"),
            EV (GTK_LICENSE_AGPL_3_0_ONLY, "agpl-3-0-only"), EV (GTK_LICENSE_BSD_3, "bsd-3"),
            EV (GTK_LICENSE_APACHE_2_0, "apache-2-0"), EV (GTK_LICENSE_MPL_2_0, "mpl-2-0"))
GTKQT_ENUM (gtk_input_purpose_get_type, "GtkInputPurpose", EV (GTK_INPUT_PURPOSE_FREE_FORM, "free-form"),
            EV (GTK_INPUT_PURPOSE_ALPHA, "alpha"), EV (GTK_INPUT_PURPOSE_DIGITS, "digits"),
            EV (GTK_INPUT_PURPOSE_NUMBER, "number"), EV (GTK_INPUT_PURPOSE_PHONE, "phone"),
            EV (GTK_INPUT_PURPOSE_URL, "url"), EV (GTK_INPUT_PURPOSE_EMAIL, "email"), EV (GTK_INPUT_PURPOSE_NAME, "name"),
            EV (GTK_INPUT_PURPOSE_PASSWORD, "password"), EV (GTK_INPUT_PURPOSE_PIN, "pin"))
GTKQT_ENUM (gtk_window_type_get_type, "GtkWindowType", EV (GTK_WINDOW_TOPLEVEL, "toplevel"), EV (GTK_WINDOW_POPUP, "popup"))
GTKQT_ENUM (gtk_pack_type_get_type, "GtkPackType", EV (GTK_PACK_START, "start"), EV (GTK_PACK_END, "end"))
GTKQT_ENUM (gtk_text_window_type_get_type, "GtkTextWindowType", EV (GTK_TEXT_WINDOW_PRIVATE, "private"),
            EV (GTK_TEXT_WINDOW_WIDGET, "widget"), EV (GTK_TEXT_WINDOW_TEXT, "text"), EV (GTK_TEXT_WINDOW_LEFT, "left"),
            EV (GTK_TEXT_WINDOW_RIGHT, "right"), EV (GTK_TEXT_WINDOW_TOP, "top"), EV (GTK_TEXT_WINDOW_BOTTOM, "bottom"))
GTKQT_ENUM (gtk_text_view_layer_get_type, "GtkTextViewLayer", EV (GTK_TEXT_VIEW_LAYER_BELOW, "below"),
            EV (GTK_TEXT_VIEW_LAYER_ABOVE, "above"), EV (GTK_TEXT_VIEW_LAYER_BELOW_TEXT, "below-text"),
            EV (GTK_TEXT_VIEW_LAYER_ABOVE_TEXT, "above-text"))
GTKQT_ENUM (gtk_text_extend_selection_get_type, "GtkTextExtendSelection", EV (GTK_TEXT_EXTEND_SELECTION_WORD, "word"),
            EV (GTK_TEXT_EXTEND_SELECTION_LINE, "line"))
GTKQT_ENUM (gtk_scroll_step_get_type, "GtkScrollStep", EV (GTK_SCROLL_STEPS, "steps"), EV (GTK_SCROLL_PAGES, "pages"),
            EV (GTK_SCROLL_ENDS, "ends"), EV (GTK_SCROLL_HORIZONTAL_STEPS, "horizontal-steps"),
            EV (GTK_SCROLL_HORIZONTAL_PAGES, "horizontal-pages"), EV (GTK_SCROLL_HORIZONTAL_ENDS, "horizontal-ends"))
GTKQT_ENUM (gtk_scroll_type_get_type, "GtkScrollType", EV (GTK_SCROLL_NONE, "none"), EV (GTK_SCROLL_JUMP, "jump"),
            EV (GTK_SCROLL_STEP_BACKWARD, "step-backward"), EV (GTK_SCROLL_STEP_FORWARD, "step-forward"),
            EV (GTK_SCROLL_PAGE_BACKWARD, "page-backward"), EV (GTK_SCROLL_PAGE_FORWARD, "page-forward"),
            EV (GTK_SCROLL_STEP_UP, "step-up"), EV (GTK_SCROLL_STEP_DOWN, "step-down"), EV (GTK_SCROLL_PAGE_UP, "page-up"),
            EV (GTK_SCROLL_PAGE_DOWN, "page-down"), EV (GTK_SCROLL_STEP_LEFT, "step-left"), EV (GTK_SCROLL_STEP_RIGHT, "step-right"),
            EV (GTK_SCROLL_PAGE_LEFT, "page-left"), EV (GTK_SCROLL_PAGE_RIGHT, "page-right"), EV (GTK_SCROLL_START, "start"),
            EV (GTK_SCROLL_END, "end"))
GTKQT_ENUM (gtk_corner_type_get_type, "GtkCornerType", EV (GTK_CORNER_TOP_LEFT, "top-left"),
            EV (GTK_CORNER_BOTTOM_LEFT, "bottom-left"), EV (GTK_CORNER_TOP_RIGHT, "top-right"),
            EV (GTK_CORNER_BOTTOM_RIGHT, "bottom-right"))
GTKQT_ENUM (gtk_toolbar_style_get_type, "GtkToolbarStyle", EV (GTK_TOOLBAR_ICONS, "icons"), EV (GTK_TOOLBAR_TEXT, "text"),
            EV (GTK_TOOLBAR_BOTH, "both"), EV (GTK_TOOLBAR_BOTH_HORIZ, "both-horiz"))
GTKQT_ENUM (gtk_icon_size_get_type, "GtkIconSize", EV (GTK_ICON_SIZE_INVALID, "invalid"), EV (GTK_ICON_SIZE_MENU, "menu"),
            EV (GTK_ICON_SIZE_SMALL_TOOLBAR, "small-toolbar"), EV (GTK_ICON_SIZE_LARGE_TOOLBAR, "large-toolbar"),
            EV (GTK_ICON_SIZE_BUTTON, "button"), EV (GTK_ICON_SIZE_DND, "dnd"), EV (GTK_ICON_SIZE_DIALOG, "dialog"))
GTKQT_ENUM (gtk_file_chooser_action_get_type, "GtkFileChooserAction", EV (GTK_FILE_CHOOSER_ACTION_OPEN, "open"),
            EV (GTK_FILE_CHOOSER_ACTION_SAVE, "save"), EV (GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "select-folder"),
            EV (GTK_FILE_CHOOSER_ACTION_CREATE_FOLDER, "create-folder"))

/* ======================================================================
 * Deferred deletion of Qt objects
 * ====================================================================== */
static int s_emit_depth = 0;
static QList<QPointer<QObject>> s_pending_deletes;
static guint s_delete_idle = 0;

static gboolean process_deletes (gpointer)
{
  s_delete_idle = 0;
  if (s_emit_depth > 0)
    return G_SOURCE_REMOVE;       /* rescheduled when the outermost callback returns */
  QList<QPointer<QObject>> list;
  list.swap (s_pending_deletes);
  for (const QPointer<QObject> &p : list)
    if (p) delete p.data ();
  return G_SOURCE_REMOVE;
}

static void schedule_deletes ()
{
  if (!s_delete_idle && !s_pending_deletes.isEmpty () && s_emit_depth == 0)
    s_delete_idle = g_idle_add_full (G_PRIORITY_HIGH_IDLE, process_deletes, nullptr, nullptr);
}

void gtkqt_defer_delete (QObject *obj)
{
  if (!obj) return;
  if (QWidget *w = qobject_cast<QWidget *> (obj))
    w->hide ();
  s_pending_deletes.append (obj);
  schedule_deletes ();
}

GtkQtEmitGuard::GtkQtEmitGuard () { s_emit_depth++; }
GtkQtEmitGuard::~GtkQtEmitGuard ()
{
  if (--s_emit_depth == 0)
    schedule_deletes ();
}

/* ======================================================================
 * Initialisation and main loop
 * ====================================================================== */
static QList<QEventLoop *> s_loops;
static bool s_initialized = false;

static QByteArray s_screenshot;   /* GTKQT_SCREENSHOT, read at init */

static gboolean autoquit_cb (gpointer)
{
  /* Test/screenshot helper: GTKQT_SCREENSHOT=file.png GTKQT_AUTOQUIT=ms */
  const char *shot = s_screenshot.constData ();
  if (shot && *shot) {
    int n = 0;
    for (QWidget *tl : QApplication::topLevelWidgets ()) {
      if (!tl->isVisible () || qobject_cast<QMenu *> (tl)) continue;
      QString name = QString::fromUtf8 (shot);
      if (n > 0) {
        int dot = name.lastIndexOf ('.');
        name.insert (dot < 0 ? name.size () : dot, QStringLiteral ("-%1").arg (n));
      }
      tl->grab ().save (name);
      n++;
    }
  }
  fflush (stdout);
  fflush (stderr);
  _exit (0);
  return G_SOURCE_REMOVE;
}

void gtkqt_script_start ();

/* Qt's own deferred deletes (QObject::deleteLater) wait for a Qt event
 * loop to return; a program run by g_application_run turns GLib's loop
 * and never enters one. They are done here, from the outermost loop only
 * (no handler is on the stack), while no Qt event loop runs. */
static gboolean flush_deferred_deletes (gpointer)
{
  if (s_loops.isEmpty () && s_emit_depth == 0 && g_main_depth () == 1)
    QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);
  return G_SOURCE_CONTINUE;
}

static void setup_app ()
{
  g_timeout_add_seconds (1, flush_deferred_deletes, nullptr);
  gtkqt_script_start ();
  gtkqt_devices_init ();
  gtkqt_rc_init ();      /* gtkrc / settings.ini, user CSS, the key theme */
  /* GTK always has its stock icons; where Qt's platform has no icon theme
   * (offscreen, bare window managers) use an installed one */
  {
    /* GTK looks in the XDG data directories; some Qt platforms only in :/icons */
    QStringList paths = QIcon::themeSearchPaths ();
    QStringList dirs { QString::fromUtf8 (g_get_user_data_dir ()) };
    for (const gchar *const *d = g_get_system_data_dirs (); *d; d++) dirs << QString::fromUtf8 (*d);
    for (const QString &d : dirs)
      if (!paths.contains (d + QStringLiteral ("/icons")) && QFile::exists (d + QStringLiteral ("/icons"))) paths << d + QStringLiteral ("/icons");
    QIcon::setThemeSearchPaths (paths);
  }
  if (QIcon::themeName ().isEmpty () || QIcon::themeName () == QLatin1String ("hicolor"))
    for (const char *t : { "breeze", "Papirus", "Humanity", "elementary", "Tango", "gnome", "Adwaita" })
      for (const QString &dir : QIcon::themeSearchPaths ())
        if (QFile::exists (dir + QLatin1Char ('/') + QLatin1String (t) + QStringLiteral ("/index.theme"))) {
          QIcon::setThemeName (QLatin1String (t));
          goto themed;
        }
themed:
  qApp->setQuitOnLastWindowClosed (false);
  if (g_get_prgname ())
    QCoreApplication::setApplicationName (QString::fromUtf8 (g_get_prgname ()));
  if (const char *ms = g_getenv ("GTKQT_AUTOQUIT"))
    g_timeout_add (atoi (ms), autoquit_cb, nullptr);
  /* these are for this program: programs it starts must not quit and
     screenshot over its file on their own */
  s_screenshot = qgetenv ("GTKQT_SCREENSHOT");
  qunsetenv ("GTKQT_AUTOQUIT");
  qunsetenv ("GTKQT_SCREENSHOT");
  if (!QAbstractEventDispatcher::instance ()->inherits ("QEventDispatcherGlib") &&
      !QAbstractEventDispatcher::instance ()->inherits ("QPAEventDispatcherGlib"))
    g_warning ("gtk-made-qt: Qt is not using the GLib event loop (QT_NO_GLIB set?); "
               "g_timeout_add() and friends will not run");
}

/* Qt's gtk2/gtk3 platform-theme plugins load the real GTK into the process,
 * whose GObject types (GtkWidget ...) would collide with ours. Use Qt's own
 * GNOME theme instead where Qt would pick them: when asked for explicitly, or
 * by default on GNOME-family desktops. */
static void avoid_real_gtk_theme ()
{
  QByteArray theme = qgetenv ("QT_QPA_PLATFORMTHEME").toLower ();
  QByteArray desktop = qgetenv ("XDG_CURRENT_DESKTOP").toLower ();
  bool gtk_desktop = false;
  for (const char *d : { "gnome", "unity", "xfce", "mate", "cinnamon", "budgie", "pantheon", "lxde" })
    if (desktop.contains (d)) gtk_desktop = true;
  if (theme.contains ("gtk") || (theme.isEmpty () && gtk_desktop)) {
    if (theme.contains ("gtk"))
      g_message ("gtk-made-qt: Qt's %s platform theme would load the real GTK; using Qt's gnome theme", theme.constData ());
    qputenv ("QT_QPA_PLATFORMTHEME", "gnome");
  }
}

void gtkqt_ensure_app (void)
{
  if (QCoreApplication::instance ()) {
    if (!s_initialized) { s_initialized = true; setup_app (); }
    return;
  }
  static int argc = 1;
  static char *argv[] = { g_strdup (g_get_prgname () ? g_get_prgname () : "gtk-made-qt"), nullptr };
  avoid_real_gtk_theme ();
  new QApplication (argc, argv);
  s_initialized = true;
  setup_app ();
}

extern "C" {

gboolean gtkqt_init_check (int *argc, char ***argv, int api_version)
{
  if (api_version >= 1 && api_version <= 4)
    gtkqt_api = api_version;
  if (argc && argv && *argv && *argc > 0 && !g_get_prgname ()) {
    gchar *base = g_path_get_basename ((*argv)[0]);
    g_set_prgname (base);
    g_free (base);
  }
  if (!QCoreApplication::instance ()) {
    avoid_real_gtk_theme ();
    if (argc && argv && *argv && *argc > 0) {
      /* QApplication keeps argc and argv for its lifetime, while GTK
       * programs may pass their own locals (Audacious does): Qt gets a
       * copy, and the program its arguments without the ones Qt took */
      static int qt_argc;
      static char **qt_argv;
      int n = *argc;
      qt_argc = n;
      qt_argv = g_new0 (char *, n + 1);
      QVector<char *> before (n);
      for (int i = 0; i < n; i++) before[i] = qt_argv[i] = g_strdup ((*argv)[i] ? (*argv)[i] : "");
      new QApplication (qt_argc, qt_argv);
      if (qt_argc != n) {
        int k = 0;
        for (int j = 0; j < qt_argc; j++)
          for (int i = 0; i < n; i++)
            if (before[i] == qt_argv[j]) { (*argv)[k++] = (*argv)[i]; break; }
        (*argv)[k] = nullptr;
        *argc = k;
      }
    } else
      gtkqt_ensure_app ();
  }
  gtkqt_ensure_app ();
  return TRUE;
}

void gtkqt_init (int *argc, char ***argv, int api_version) { gtkqt_init_check (argc, argv, api_version); }
void gtk_init (int *argc, char ***argv) { gtkqt_init_check (argc, argv, gtkqt_api); }
gboolean gtk_init_check (int *argc, char ***argv) { return gtkqt_init_check (argc, argv, gtkqt_api); }
gboolean gtk_is_initialized (void) { return QCoreApplication::instance () != nullptr; }
void gtk_disable_setlocale (void) {}

void gtk_main (void)
{
  gtkqt_ensure_app ();
  QEventLoop loop;
  s_loops.append (&loop);
  loop.exec ();
  s_loops.removeOne (&loop);
}

void gtk_main_quit (void)
{
  if (!s_loops.isEmpty ())
    s_loops.last ()->quit ();
  else
    g_warning ("gtk_main_quit: no main loop running");
}

guint gtk_main_level (void) { return s_loops.size (); }
gboolean gtk_events_pending (void) { return g_main_context_pending (nullptr); }
gboolean gtk_main_iteration (void) { g_main_context_iteration (nullptr, TRUE); return FALSE; }
gboolean gtk_main_iteration_do (gboolean blocking) { g_main_context_iteration (nullptr, blocking); return FALSE; }
gboolean gtk_true (void) { return TRUE; }
gboolean gtk_false (void) { return FALSE; }
guint gtk_get_major_version (void) { return gtkqt_api; }
guint gtk_get_minor_version (void) { return gtkqt_api == 4 ? 14 : 24; }
guint gtk_get_micro_version (void) { return 0; }
const gchar *gtk_check_version (guint major, guint, guint)
{
  return major >= 2 && major <= 4 ? nullptr : "gtk-made-qt implements GTK 2, 3 and 4 APIs only";
}

} /* extern "C" */

/* ======================================================================
 * Strings, icons, accelerators
 * ====================================================================== */
QString gtkqt_str (const gchar *s) { return s ? QString::fromUtf8 (s) : QString (); }

/* GTK's getters return strings that stay valid until the property
 * changes; programs read two (text, label) and keep both. The last few
 * distinct strings are kept, and the same string comes back at the same
 * address. */
const char *gtkqt_ret (GtkWidget *w, const QString &s)
{
  QByteArray b = s.toUtf8 ();
  QList<QByteArray> &ring = w->priv->scratch_ring;
  for (const QByteArray &r : ring)
    if (r == b) return r.constData ();
  if (ring.size () >= 8) ring.removeFirst ();
  ring.append (b);
  return ring.last ().constData ();
}

QString gtkqt_mnemonic (const gchar *s)
{
  QString in = gtkqt_str (s), out;
  for (int i = 0; i < in.size (); i++) {
    QChar c = in[i];
    if (c == '&') out += QStringLiteral ("&&");
    else if (c == '_' && i + 1 < in.size () && in[i + 1] == '_') { out += '_'; i++; }
    else if (c == '_') out += '&';
    else out += c;
  }
  return out;
}

/* text with Pango attributes -> Qt rich text: each run of constant
 * attributes becomes a styled span */
QString gtkqt_attrs_to_html (const gchar *text, PangoAttrList *attrs)
{
  QByteArray t (text ? text : "");
  QString out;
  if (!attrs) return QStringLiteral ("<qt>") + QString::fromUtf8 (t).toHtmlEscaped ().replace ('\n', QStringLiteral ("<br>")) + QStringLiteral ("</qt>");
  PangoAttrIterator *it = pango_attr_list_get_iterator (attrs);
  int done = 0;
  do {
    gint start, end;
    pango_attr_iterator_range (it, &start, &end);
    start = qBound (0, start, (int) t.size ());
    end = qBound (start, end == G_MAXINT ? (int) t.size () : end, (int) t.size ());
    if (start > done) out += QString::fromUtf8 (t.mid (done, start - done)).toHtmlEscaped ();
    if (end <= start) { if (start >= t.size ()) break; continue; }
    QStringList css;
    QStringList deco;
    GSList *list = pango_attr_iterator_get_attrs (it);
    for (GSList *l = list; l; l = l->next) {
      PangoAttribute *a = (PangoAttribute *) l->data;
      auto color = [] (const PangoColor &c) { return QColor (c.red >> 8, c.green >> 8, c.blue >> 8).name (); };
      switch (a->klass->type) {
      case PANGO_ATTR_FOREGROUND: css << "color:" + color (((PangoAttrColor *) a)->color); break;
      case PANGO_ATTR_BACKGROUND: css << "background-color:" + color (((PangoAttrColor *) a)->color); break;
      case PANGO_ATTR_WEIGHT: css << QStringLiteral ("font-weight:%1").arg (qBound (100, ((PangoAttrInt *) a)->value, 900)); break;
      case PANGO_ATTR_STYLE:
        css << (((PangoAttrInt *) a)->value == PANGO_STYLE_ITALIC ? "font-style:italic"
                : ((PangoAttrInt *) a)->value == PANGO_STYLE_OBLIQUE ? "font-style:oblique" : "font-style:normal");
        break;
      case PANGO_ATTR_FAMILY: css << QStringLiteral ("font-family:'%1'").arg (QString::fromUtf8 (((PangoAttrString *) a)->value)); break;
      case PANGO_ATTR_SIZE: css << QStringLiteral ("font-size:%1pt").arg (((PangoAttrSize *) a)->size / (double) PANGO_SCALE); break;
      case PANGO_ATTR_ABSOLUTE_SIZE: css << QStringLiteral ("font-size:%1px").arg (((PangoAttrSize *) a)->size / PANGO_SCALE); break;
      /* Qt's rich text has no relative sizes: from the default font */
      case PANGO_ATTR_SCALE: {
        QFont f = QApplication::font ();
        double pt = f.pointSizeF () > 0 ? f.pointSizeF () : f.pixelSize () * 0.75;
        css << QStringLiteral ("font-size:%1pt").arg (pt * ((PangoAttrFloat *) a)->value, 0, 'f', 1);
        break;
      }
      case PANGO_ATTR_UNDERLINE: if (((PangoAttrInt *) a)->value != PANGO_UNDERLINE_NONE) deco << "underline"; break;
      case PANGO_ATTR_STRIKETHROUGH: if (((PangoAttrInt *) a)->value) deco << "line-through"; break;
      case PANGO_ATTR_VARIANT: if (((PangoAttrInt *) a)->value == PANGO_VARIANT_SMALL_CAPS) css << "font-variant:small-caps"; break;
      case PANGO_ATTR_LETTER_SPACING: css << QStringLiteral ("letter-spacing:%1px").arg (((PangoAttrInt *) a)->value / PANGO_SCALE); break;
      case PANGO_ATTR_FONT_DESC: {
        PangoFontDescription *d = ((PangoAttrFontDesc *) a)->desc;
        PangoFontMask m = pango_font_description_get_set_fields (d);
        if (m & PANGO_FONT_MASK_FAMILY) css << QStringLiteral ("font-family:'%1'").arg (QString::fromUtf8 (pango_font_description_get_family (d)));
        if (m & PANGO_FONT_MASK_WEIGHT) css << QStringLiteral ("font-weight:%1").arg (qBound (100, (int) pango_font_description_get_weight (d), 900));
        if (m & PANGO_FONT_MASK_STYLE) css << (pango_font_description_get_style (d) == PANGO_STYLE_NORMAL ? "font-style:normal" : "font-style:italic");
        if (m & PANGO_FONT_MASK_SIZE)
          css << (pango_font_description_get_size_is_absolute (d)
                  ? QStringLiteral ("font-size:%1px").arg (pango_font_description_get_size (d) / PANGO_SCALE)
                  : QStringLiteral ("font-size:%1pt").arg (pango_font_description_get_size (d) / (double) PANGO_SCALE));
        break;
      }
      default: break;
      }
      pango_attribute_destroy (a);
    }
    g_slist_free (list);
    if (!deco.isEmpty ()) css << "text-decoration:" + deco.join (' ');
    QString seg = QString::fromUtf8 (t.mid (start, end - start)).toHtmlEscaped ();
    out += css.isEmpty () ? seg : QStringLiteral ("<span style=\"%1\">%2</span>").arg (css.join (';'), seg);
    done = end;
  } while (pango_attr_iterator_next (it));
  pango_attr_iterator_destroy (it);
  if (done < t.size ()) out += QString::fromUtf8 (t.mid (done)).toHtmlEscaped ();
  out.replace ('\n', QStringLiteral ("<br>"));
  return QStringLiteral ("<qt>") + out + QStringLiteral ("</qt>");
}

QString gtkqt_markup_to_html (const gchar *markup)
{
  /* Pango markup is close to HTML. Translate the <span> attributes that
   * differ and wrap in <qt> so QLabel takes it as rich text. */
  QString s = gtkqt_str (markup);
  static const QRegularExpression span (QStringLiteral ("<span([^>]*)>"));
  static const QRegularExpression attr (QStringLiteral ("([a-z_]+)\\s*=\\s*[\"']([^\"']*)[\"']"));
  QString out;
  int last = 0;
  auto it = span.globalMatch (s);
  while (it.hasNext ()) {
    auto m = it.next ();
    out += s.mid (last, m.capturedStart () - last);
    QStringList css;
    auto ai = attr.globalMatch (m.captured (1));
    while (ai.hasNext ()) {
      auto am = ai.next ();
      QString k = am.captured (1), v = am.captured (2);
      if (k == "foreground" || k == "fgcolor" || k == "color") css << "color:" + v;
      else if (k == "background" || k == "bgcolor") css << "background-color:" + v;
      else if (k == "weight") css << "font-weight:" + (v == "bold" || v == "heavy" ? QString ("bold") : v);
      else if (k == "style") css << "font-style:" + v;
      else if (k == "font_family" || k == "face") css << "font-family:" + v;
      else if (k == "underline" && v != "none") css << "text-decoration:underline";
      else if (k == "strikethrough" && v == "true") css << "text-decoration:line-through";
      else if (k == "size" || k == "font_size") {
        if (v == "x-large" || v == "xx-large" || v == "large" || v == "small" || v == "x-small" || v == "medium")
          css << "font-size:" + v;
        else if (v.endsWith ("pt")) css << "font-size:" + v;
        else if (v.toInt () > 0) css << QStringLiteral ("font-size:%1pt").arg (v.toInt () / 1024);
      }
    }
    out += QStringLiteral ("<span style=\"%1\">").arg (css.join (';'));
    last = m.capturedEnd ();
  }
  out += s.mid (last);
  out.replace (QStringLiteral ("<tt>"), QStringLiteral ("<code>")).replace (QStringLiteral ("</tt>"), QStringLiteral ("</code>"));
  out.replace ('\n', QStringLiteral ("<br>"));
  return QStringLiteral ("<qt>") + out + QStringLiteral ("</qt>");
}

struct StockItem { const char *id; const char *label; const char *icon; };
static const StockItem stock_items[] = {
  { "gtk-about", "_About", "help-about" }, { "gtk-add", "_Add", "list-add" },
  { "gtk-apply", "_Apply", "dialog-ok-apply" }, { "gtk-bold", "_Bold", "format-text-bold" },
  { "gtk-cancel", "_Cancel", "dialog-cancel" }, { "gtk-clear", "_Clear", "edit-clear" },
  { "gtk-close", "_Close", "window-close" }, { "gtk-copy", "_Copy", "edit-copy" },
  { "gtk-cut", "Cu_t", "edit-cut" }, { "gtk-delete", "_Delete", "edit-delete" },
  { "gtk-dialog-error", "Error", "dialog-error" }, { "gtk-dialog-info", "Information", "dialog-information" },
  { "gtk-dialog-question", "Question", "dialog-question" }, { "gtk-dialog-warning", "Warning", "dialog-warning" },
  { "gtk-edit", "_Edit", "document-edit" }, { "gtk-execute", "_Execute", "system-run" },
  { "gtk-find", "_Find", "edit-find" }, { "gtk-find-and-replace", "Find and _Replace", "edit-find-replace" },
  { "gtk-go-back", "_Back", "go-previous" }, { "gtk-go-down", "_Down", "go-down" },
  { "gtk-go-forward", "_Forward", "go-next" }, { "gtk-go-up", "_Up", "go-up" },
  { "gtk-help", "_Help", "help-browser" }, { "gtk-home", "_Home", "go-home" },
  { "gtk-info", "_Information", "dialog-information" }, { "gtk-italic", "_Italic", "format-text-italic" },
  { "gtk-new", "_New", "document-new" }, { "gtk-no", "_No", "dialog-cancel" },
  { "gtk-ok", "_OK", "dialog-ok" }, { "gtk-open", "_Open", "document-open" },
  { "gtk-paste", "_Paste", "edit-paste" }, { "gtk-preferences", "_Preferences", "preferences-system" },
  { "gtk-print", "_Print", "document-print" }, { "gtk-properties", "_Properties", "document-properties" },
  { "gtk-quit", "_Quit", "application-exit" }, { "gtk-redo", "_Redo", "edit-redo" },
  { "gtk-refresh", "_Refresh", "view-refresh" }, { "gtk-remove", "_Remove", "list-remove" },
  { "gtk-save", "_Save", "document-save" }, { "gtk-save-as", "Save _As", "document-save-as" },
  { "gtk-select-all", "Select _All", "edit-select-all" }, { "gtk-stop", "_Stop", "process-stop" },
  { "gtk-underline", "_Underline", "format-text-underline" }, { "gtk-undo", "_Undo", "edit-undo" },
  { "gtk-yes", "_Yes", "dialog-ok" }, { "gtk-zoom-in", "Zoom _In", "zoom-in" },
  { "gtk-zoom-out", "Zoom _Out", "zoom-out" },
};

static const StockItem stock_items2[] = {
  { "gtk-print-preview", "Print Pre_view", "document-print-preview" }, { "gtk-jump-to", "_Jump to", "go-jump" },
  { "gtk-select-font", "_Font", "preferences-desktop-font" }, { "gtk-page-setup", "Page Set_up", "document-page-setup" },
  { "gtk-revert-to-saved", "_Revert", "document-revert" }, { "gtk-goto-first", "_First", "go-first" },
  { "gtk-goto-last", "_Last", "go-last" }, { "gtk-goto-top", "_Top", "go-top" }, { "gtk-goto-bottom", "_Bottom", "go-bottom" },
  { "gtk-index", "_Index", "help-contents" }, { "gtk-indent", "Increase Indent", "format-indent-more" },
  { "gtk-unindent", "Decrease Indent", "format-indent-less" }, { "gtk-convert", "_Convert", "view-refresh" },
  { "gtk-spell-check", "_Spell Check", "tools-check-spelling" }, { "gtk-fullscreen", "_Fullscreen", "view-fullscreen" },
  { "gtk-leave-fullscreen", "_Leave Fullscreen", "view-restore" }, { "gtk-media-play", "P_lay", "media-playback-start" },
  { "gtk-media-pause", "P_ause", "media-playback-pause" }, { "gtk-media-stop", "_Stop", "media-playback-stop" },
  { "gtk-media-next", "_Next", "media-skip-forward" }, { "gtk-media-previous", "P_revious", "media-skip-backward" },
  { "gtk-directory", "Directory", "folder" }, { "gtk-file", "File", "text-x-generic" },
  { "gtk-harddisk", "_Harddisk", "drive-harddisk" }, { "gtk-network", "_Network", "network-workgroup" },
  { "gtk-color-picker", "Color Picker", "color-picker" }, { "gtk-sort-ascending", "_Ascending", "view-sort-ascending" },
  { "gtk-sort-descending", "_Descending", "view-sort-descending" }, { "gtk-strikethrough", "_Strikethrough", "format-text-strikethrough" },
  { "gtk-justify-left", "_Left", "format-justify-left" }, { "gtk-justify-right", "_Right", "format-justify-right" },
  { "gtk-justify-center", "_Center", "format-justify-center" }, { "gtk-justify-fill", "_Fill", "format-justify-fill" },
  { "gtk-missing-image", "Missing image", "image-missing" }, { "gtk-discard", "_Discard", "edit-clear" },
  { "gtk-connect", "_Connect", "network-connect" }, { "gtk-disconnect", "_Disconnect", "network-disconnect" },
  { "gtk-dnd", "Drag and drop", "text-x-generic" }, { "gtk-caps-lock-warning", "Caps Lock is on", "dialog-warning" },
  { "gtk-cdrom", "_CD-ROM", "media-optical" }, { "gtk-floppy", "_Floppy", "media-floppy" },
  { "gtk-undelete", "_Undelete", "edit-undo" }, { "gtk-select-color", "_Color", "preferences-desktop-color" },
  { "gtk-media-record", "R_ecord", "media-record" }, { "gtk-media-rewind", "R_ewind", "media-seek-backward" },
  { "gtk-media-forward", "_Forward", "media-seek-forward" }, { "gtk-zoom-100", "_Normal Size", "zoom-original" },
  { "gtk-zoom-fit", "Best _Fit", "zoom-fit-best" }, { "gtk-orientation-portrait", "Portrait", "document-page-setup" },
  { "gtk-orientation-landscape", "Landscape", "document-page-setup" }, { "gtk-dialog-authentication", "Authentication", "dialog-password" },
  { "gtk-print-report", "Print Report", "document-print" }, { "gtk-dnd-multiple", "Drag and drop", "text-x-generic" },
};

/* stock items and icons registered by the program (gtk_stock_add, icon factories) */
QHash<QString, QByteArray> gtkqt_user_stock_labels;
QHash<QString, QIcon> gtkqt_user_icons;
bool gtkqt_synthetic_key = false;

static const StockItem *find_stock (const gchar *id)
{
  if (!id) return nullptr;
  if (gtkqt_user_stock_labels.contains (QString::fromUtf8 (id))) {
    static StockItem user;
    static QByteArray keep_id, keep_label;
    keep_id = id;
    keep_label = gtkqt_user_stock_labels.value (QString::fromUtf8 (id));
    const StockItem *builtin = nullptr;
    for (const StockItem &s : stock_items)
      if (!strcmp (s.id, id)) builtin = &s;
    for (const StockItem &s : stock_items2)
      if (!strcmp (s.id, id)) builtin = &s;
    user = { keep_id.constData (), keep_label.constData (), builtin ? builtin->icon : keep_id.constData () };
    return &user;
  }
  for (const StockItem &s : stock_items)
    if (!strcmp (s.id, id)) return &s;
  for (const StockItem &s : stock_items2)
    if (!strcmp (s.id, id)) return &s;
  return nullptr;
}

QString gtkqt_stock_label (const gchar *stock_id)
{
  const StockItem *s = find_stock (stock_id);
  return s ? gtkqt_mnemonic (s->label) : QString ();
}

int gtkqt_icon_style = 0;

/* GTK draws a "-symbolic" icon in the text colour (its SVGs are grey
 * placeholders): the icon's shape, filled with the palette's text colour
 * for the mode it is drawn in */
class GtkQtSymbolicIconEngine : public QIconEngine {
public:
  explicit GtkQtSymbolicIconEngine (const QIcon &base) : base (base) {}
  QIconEngine *clone () const override { return new GtkQtSymbolicIconEngine (base); }
  QString key () const override { return QStringLiteral ("gtkqt-symbolic"); }
  QSize actualSize (const QSize &size, QIcon::Mode mode, QIcon::State state) override { return base.actualSize (size, mode, state); }
  QList<QSize> availableSizes (QIcon::Mode mode, QIcon::State state) override { return base.availableSizes (mode, state); }
  bool isNull () override { return base.isNull (); }
  QPixmap pixmap (const QSize &size, QIcon::Mode mode, QIcon::State state) override { return scaledPixmap (size, mode, state, 1.0); }
  QPixmap scaledPixmap (const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
  {
    QPixmap pm = base.pixmap (size, scale, QIcon::Normal, state);
    if (pm.isNull ()) return pm;
    QPalette pal = QGuiApplication::palette ();
    QColor c = pal.color (mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active,
                          mode == QIcon::Selected ? QPalette::HighlightedText : QPalette::WindowText);
    QPainter p (&pm);
    p.setCompositionMode (QPainter::CompositionMode_SourceIn);
    p.fillRect (pm.rect (), c);
    return pm;
  }
  void paint (QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
  {
    qreal dpr = painter->device () ? painter->device ()->devicePixelRatioF () : 1.0;
    QPixmap pm = scaledPixmap (rect.size (), mode, state, dpr);
    painter->drawPixmap (rect, pm);
  }
private:
  QIcon base;
};
/* Qt's theme lookup falls back to shorter names ("foo-symbolic" finds a
 * colour "foo"): a symbolic icon is only one the theme really has. The
 * names in the current theme, the themes it inherits and hicolor, kept
 * until the theme or the search path changes. */
/* GTK falls back on icons of its own (GTK 2's stock icons under their
 * icon names, GTK 3's Adwaita): a program's theme (GIMP's) need not have
 * "format-text-bold". Qt's fallback theme is Adwaita where installed. */
static void ensure_fallback_theme ()
{
  static bool done;
  if (done) return;
  done = true;
  QString f = QIcon::fallbackThemeName ();
  if (!f.isEmpty () && f != QLatin1String ("hicolor")) return;
  for (const QString &base : QIcon::themeSearchPaths ())
    if (QFile::exists (base + QLatin1String ("/Adwaita/index.theme"))) { QIcon::setFallbackThemeName (QStringLiteral ("Adwaita")); return; }
}

static bool theme_has_icon (const QString &name)
{
  static QString cached_key;
  static QSet<QString> names;
  ensure_fallback_theme ();
  QStringList paths = QIcon::themeSearchPaths ();
  QString key = QIcon::themeName () + QLatin1Char ('|') + QIcon::fallbackThemeName () + QLatin1Char ('|') + paths.join (QLatin1Char (':'));
  if (key != cached_key) {
    cached_key = key;
    names.clear ();
    QStringList themes { QIcon::themeName () }, done;
    while (!themes.isEmpty ()) {
      QString t = themes.takeFirst ();
      if (t.isEmpty () || done.contains (t)) continue;
      done << t;
      for (const QString &base : paths) {
        QDir dir (base + QLatin1Char ('/') + t);
        if (!dir.exists ()) continue;
        QSettings index (dir.filePath (QStringLiteral ("index.theme")), QSettings::IniFormat);
        for (const QString &parent : index.value (QStringLiteral ("Icon Theme/Inherits")).toStringList ()) themes << parent.trimmed ();
        QDirIterator it (dir.path (), { QStringLiteral ("*.svg"), QStringLiteral ("*.png"), QStringLiteral ("*.xpm") }, QDir::Files,
                         QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
        while (it.hasNext ()) names.insert (QFileInfo (it.next ()).completeBaseName ());
      }
      if (themes.isEmpty () && !done.contains (QStringLiteral ("hicolor"))) themes << QStringLiteral ("hicolor");
      if (themes.isEmpty () && !done.contains (QIcon::fallbackThemeName ())) themes << QIcon::fallbackThemeName ();
    }
  }
  return names.contains (name);
}
static QIcon symbolic_icon (const QString &name)
{
  if (!theme_has_icon (name)) return QIcon ();
  QIcon icon = QIcon::fromTheme (name);
  return icon.isNull () ? icon : QIcon (new GtkQtSymbolicIconEngine (icon));
}

QIcon gtkqt_icon (const gchar *icon_name)
{
  if (!icon_name || !*icon_name) return QIcon ();
  ensure_fallback_theme ();
  if (gtkqt_user_icons.contains (QString::fromUtf8 (icon_name))) return gtkqt_user_icons.value (QString::fromUtf8 (icon_name));
  if (QIcon set; gtkqt_icon_set_lookup (QString::fromUtf8 (icon_name), &set)) return set;
  if (const StockItem *s = find_stock (icon_name)) {
    /* a theme may have the stock id itself as an icon name (GIMP's
     * "gtk-select-font"): GTK 3 looks names up as they are */
    if (strcmp (s->icon, icon_name) && !QString::fromUtf8 (icon_name).startsWith ('/')) {
      QIcon own = QIcon::fromTheme (QString::fromUtf8 (icon_name));
      if (!own.isNull ()) return own;
    }
    icon_name = s->icon;
  }
  QString name = QString::fromUtf8 (icon_name);
  if (name.startsWith ('/') && QFile::exists (name))
    return QIcon (name);
  bool sym = name.endsWith (QLatin1String ("-symbolic"));
  QString regular = sym ? name.chopped (9) : name, symbolic = sym ? name : name + QLatin1String ("-symbolic");
  QIcon icon;
  /* the theme's -gtk-icon-style picks the form first, then the other */
  if (gtkqt_icon_style == 2 || (gtkqt_icon_style == 0 && sym)) {
    icon = symbolic_icon (symbolic);
    if (!icon.isNull ()) return icon;
    icon = QIcon::fromTheme (regular);
  } else {
    icon = QIcon::fromTheme (regular);
    if (!icon.isNull ()) return icon;
    icon = symbolic_icon (symbolic);   /* themes with only symbolic forms */
  }
  if (!icon.isNull ()) return icon;
  /* Fall back on Qt's built-in standard pixmaps for the common ones. */
  static const struct { const char *name; QStyle::StandardPixmap sp; } fallbacks[] = {
    { "dialog-information", QStyle::SP_MessageBoxInformation }, { "dialog-warning", QStyle::SP_MessageBoxWarning },
    { "dialog-error", QStyle::SP_MessageBoxCritical }, { "dialog-question", QStyle::SP_MessageBoxQuestion },
    { "document-open", QStyle::SP_DialogOpenButton }, { "document-save", QStyle::SP_DialogSaveButton },
    { "document-new", QStyle::SP_FileIcon }, { "folder", QStyle::SP_DirIcon },
    { "window-close", QStyle::SP_DialogCloseButton }, { "application-exit", QStyle::SP_DialogCloseButton },
    { "dialog-ok", QStyle::SP_DialogOkButton }, { "dialog-cancel", QStyle::SP_DialogCancelButton },
    { "go-previous", QStyle::SP_ArrowBack }, { "go-next", QStyle::SP_ArrowForward },
    { "go-up", QStyle::SP_ArrowUp }, { "go-down", QStyle::SP_ArrowDown }, { "go-home", QStyle::SP_DirHomeIcon },
    { "view-refresh", QStyle::SP_BrowserReload }, { "process-stop", QStyle::SP_BrowserStop },
    { "help-about", QStyle::SP_MessageBoxInformation }, { "help-browser", QStyle::SP_DialogHelpButton },
    { "edit-delete", QStyle::SP_TrashIcon }, { "user-trash", QStyle::SP_TrashIcon },
    { "media-playback-start", QStyle::SP_MediaPlay }, { "media-playback-pause", QStyle::SP_MediaPause },
    { "media-playback-stop", QStyle::SP_MediaStop }, { "computer", QStyle::SP_ComputerIcon },
    { "media-optical", QStyle::SP_DriveCDIcon }, { "drive-harddisk", QStyle::SP_DriveHDIcon },
    { "media-floppy", QStyle::SP_DriveFDIcon }, { "network-workgroup", QStyle::SP_DriveNetIcon },
    { "media-skip-forward", QStyle::SP_MediaSkipForward }, { "media-skip-backward", QStyle::SP_MediaSkipBackward },
    { "media-seek-forward", QStyle::SP_MediaSeekForward }, { "media-seek-backward", QStyle::SP_MediaSeekBackward },
    { "text-x-generic", QStyle::SP_FileIcon }, { "image-missing", QStyle::SP_FileIcon },
  };
  QString base = name;
  if (base.endsWith (QLatin1String ("-symbolic"))) base.chop (9);
  for (const auto &f : fallbacks)
    if (base == QLatin1String (f.name))
      return QApplication::style ()->standardIcon (f.sp);
  return QIcon ();
}

int gtkqt_icon_size_px (GtkIconSize size)
{
  switch (size) {
  /* GTK 1/2: a small tool bar's icons are 18px, a button's 20px (GTK 3
   * made both 16; GIMP 2.10's Preferences page list uses BUTTON) */
  case GTK_ICON_SIZE_SMALL_TOOLBAR: return gtkqt_api <= 2 ? 18 : 16;
  case GTK_ICON_SIZE_BUTTON: return gtkqt_api <= 2 ? 20 : 16;
  case GTK_ICON_SIZE_MENU: return 16;
  case GTK_ICON_SIZE_LARGE_TOOLBAR: return 24;
  case GTK_ICON_SIZE_DND: return 32;
  case GTK_ICON_SIZE_DIALOG: return 48;
  default: return 16;
  }
}

QKeySequence gtkqt_accel_to_keyseq (const gchar *accel)
{
  if (!accel || !*accel) return QKeySequence ();
  QString s = QString::fromUtf8 (accel), out;
  static const QRegularExpression mod (QStringLiteral ("^<([A-Za-z0-9]+)>"));
  QRegularExpressionMatch m;
  while ((m = mod.match (s)).hasMatch ()) {
    QString k = m.captured (1).toLower ();
    if (k == "control" || k == "ctrl" || k == "primary" || k == "ctl") out += "Ctrl+";
    else if (k == "shift" || k == "shft") out += "Shift+";
    else if (k == "alt" || k == "mod1") out += "Alt+";
    else if (k == "super" || k == "meta") out += "Meta+";
    s = s.mid (m.capturedLength ());
  }
  QKeySequence mods_only (out + QStringLiteral ("A"));
  int mod_bits = 0;
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
  if (!mods_only.isEmpty ()) mod_bits = mods_only[0].keyboardModifiers ().toInt ();
#else
  if (!mods_only.isEmpty ()) mod_bits = mods_only[0] & Qt::KeyboardModifierMask;
#endif
  int key = gtkqt_keyval_to_qt_key (gdk_keyval_from_name (s.toUtf8 ().constData ()));
  if (!key) {
    /* not a keysym name: Qt's own spelling ("F5", "Del" ...) */
    QKeySequence q (out + s);
    return q;
  }
  return QKeySequence (mod_bits | key);
}

/* a GDK keyval as a Qt key (with Qt::KeypadModifier for keypad keys); 0 if none */
int gtkqt_keyval_to_qt_key (guint keyval)
{
  if (!keyval) return 0;
  static const QMap<guint, int> special = {
    { GDK_KEY_BackSpace, Qt::Key_Backspace }, { GDK_KEY_Tab, Qt::Key_Tab }, { GDK_KEY_ISO_Left_Tab, Qt::Key_Backtab },
    { GDK_KEY_Return, Qt::Key_Return }, { GDK_KEY_Escape, Qt::Key_Escape }, { GDK_KEY_Delete, Qt::Key_Delete },
    { GDK_KEY_Insert, Qt::Key_Insert }, { GDK_KEY_Home, Qt::Key_Home }, { GDK_KEY_End, Qt::Key_End },
    { GDK_KEY_Left, Qt::Key_Left }, { GDK_KEY_Right, Qt::Key_Right }, { GDK_KEY_Up, Qt::Key_Up },
    { GDK_KEY_Down, Qt::Key_Down }, { GDK_KEY_Page_Up, Qt::Key_PageUp }, { GDK_KEY_Page_Down, Qt::Key_PageDown },
    { GDK_KEY_Pause, Qt::Key_Pause }, { GDK_KEY_Print, Qt::Key_Print }, { GDK_KEY_Menu, Qt::Key_Menu },
    { GDK_KEY_Help, Qt::Key_Help }, { GDK_KEY_space, Qt::Key_Space },
    /* the keypad: Qt marks these keys with KeypadModifier */
    { GDK_KEY_KP_Enter, Qt::KeypadModifier | Qt::Key_Enter }, { GDK_KEY_KP_Add, Qt::KeypadModifier | Qt::Key_Plus },
    { GDK_KEY_KP_Subtract, Qt::KeypadModifier | Qt::Key_Minus }, { GDK_KEY_KP_Multiply, Qt::KeypadModifier | Qt::Key_Asterisk },
    { GDK_KEY_KP_Divide, Qt::KeypadModifier | Qt::Key_Slash }, { GDK_KEY_KP_Decimal, Qt::KeypadModifier | Qt::Key_Period },
    { GDK_KEY_KP_Separator, Qt::KeypadModifier | Qt::Key_Comma }, { GDK_KEY_KP_Equal, Qt::KeypadModifier | Qt::Key_Equal },
    { GDK_KEY_KP_Home, Qt::KeypadModifier | Qt::Key_Home }, { GDK_KEY_KP_End, Qt::KeypadModifier | Qt::Key_End },
    { GDK_KEY_KP_Left, Qt::KeypadModifier | Qt::Key_Left }, { GDK_KEY_KP_Right, Qt::KeypadModifier | Qt::Key_Right },
    { GDK_KEY_KP_Up, Qt::KeypadModifier | Qt::Key_Up }, { GDK_KEY_KP_Down, Qt::KeypadModifier | Qt::Key_Down },
    { GDK_KEY_KP_Page_Up, Qt::KeypadModifier | Qt::Key_PageUp }, { GDK_KEY_KP_Page_Down, Qt::KeypadModifier | Qt::Key_PageDown },
    { GDK_KEY_KP_Insert, Qt::KeypadModifier | Qt::Key_Insert }, { GDK_KEY_KP_Delete, Qt::KeypadModifier | Qt::Key_Delete },
  };
  auto it = special.find (keyval);
  if (it != special.end ()) return *it;
  if (keyval >= GDK_KEY_KP_0 && keyval <= GDK_KEY_KP_9) return Qt::KeypadModifier | (Qt::Key_0 + int (keyval - GDK_KEY_KP_0));
  if (keyval >= GDK_KEY_F1 && keyval <= GDK_KEY_F24) return Qt::Key_F1 + int (keyval - GDK_KEY_F1);
  guint32 uc = gdk_keyval_to_unicode (keyval);
  if (uc < 0x20) return 0;
  /* Qt's key codes are the upper-case characters */
  QString ch = QString::fromUcs4 (reinterpret_cast<const char32_t *> (&uc), 1).toUpper ();
  return ch.size () == 1 ? ch[0].unicode () : int (uc);
}

/* ======================================================================
 * Properties
 * ====================================================================== */
struct PropEntry { GtkQtPropSet set; GtkQtPropGet get; };
static GQuark prop_quark ()
{
  static GQuark q = g_quark_from_static_string ("gtkqt-prop-entry");
  return q;
}

/* the property being set or read, for setters shared by several */
static thread_local const char *current_pspec_name;
const char *gtkqt_current_pspec_name (void) { return current_pspec_name; }

static void generic_set_property (GObject *o, guint id, const GValue *v, GParamSpec *ps)
{
  auto *e = static_cast<PropEntry *> (g_param_spec_get_qdata (ps, prop_quark ()));
  const char *outer = current_pspec_name;
  current_pspec_name = ps->name;
  if (e && e->set) e->set (o, v);
  else G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, ps);
  current_pspec_name = outer;
}

static void generic_get_property (GObject *o, guint id, GValue *v, GParamSpec *ps)
{
  auto *e = static_cast<PropEntry *> (g_param_spec_get_qdata (ps, prop_quark ()));
  const char *outer = current_pspec_name;
  current_pspec_name = ps->name;
  if (e && e->get) e->get (o, v);
  else if (!e) G_OBJECT_WARN_INVALID_PROPERTY_ID (o, id, ps);
  current_pspec_name = outer;
}

void gtkqt_prop (gpointer klass, GParamSpec *pspec, GtkQtPropSet set, GtkQtPropGet get)
{
  static guint next_id = 1;
  GObjectClass *oc = G_OBJECT_CLASS (klass);
  oc->set_property = generic_set_property;
  oc->get_property = generic_get_property;
  g_param_spec_set_qdata (pspec, prop_quark (), new PropEntry { set, get });
  g_object_class_install_property (oc, next_id++, pspec);
}

/* ======================================================================
 * GtkWidget
 * ====================================================================== */
enum {
  SIG_DESTROY, SIG_SHOW, SIG_HIDE, SIG_MAP, SIG_UNMAP, SIG_REALIZE, SIG_UNREALIZE, SIG_SIZE_ALLOCATE,
  SIG_DRAW, SIG_EVENT, SIG_EVENT_AFTER, SIG_BUTTON_PRESS, SIG_BUTTON_RELEASE, SIG_SCROLL, SIG_MOTION,
  SIG_DELETE, SIG_KEY_PRESS, SIG_KEY_RELEASE, SIG_ENTER, SIG_LEAVE, SIG_CONFIGURE, SIG_FOCUS_IN,
  SIG_FOCUS_OUT, SIG_EXPOSE, SIG_GRAB_FOCUS, SIG_STATE_FLAGS_CHANGED, N_WIDGET_SIGNALS
};
static guint widget_signals[N_WIDGET_SIGNALS];

/* GtkObject (GTK 1/2): the type between GInitiallyUnowned and GtkWidget.
 * It owns "destroy" (class slot right after GInitiallyUnownedClass, as
 * GtkWidgetClass's destroy is) and a flags word right after the instance
 * header (as GtkWidget's flags are). Programs' own objects derive from it:
 * libgnomecanvas's items set object_class->destroy and chain to it. */
struct GtkQtObject { GInitiallyUnowned parent_instance; guint32 flags; };
struct GtkQtObjectClass { GInitiallyUnownedClass parent_class; void (*destroy) (GtkQtObject *object); };
static_assert (G_STRUCT_OFFSET (GtkQtObjectClass, destroy) == G_STRUCT_OFFSET (GtkWidgetClass, destroy), "destroy slot");
static_assert (G_STRUCT_OFFSET (GtkQtObject, flags) == G_STRUCT_OFFSET (GtkWidget, flags), "flags word");
static guint object_destroy_signal;
static gpointer gtkqt_object_parent_class;

/* widgets run their own destruction (gtk_widget_destroy); other objects
 * emit "destroy" when disposed, once */
static void gtkqt_object_dispose (GObject *o)
{
  auto *obj = (GtkQtObject *) o;
  if (!G_TYPE_CHECK_INSTANCE_TYPE (o, gtk_widget_get_type ()) && !(obj->flags & 1)) {
    obj->flags |= 1;   /* GTK_IN_DESTRUCTION */
    g_signal_emit (o, object_destroy_signal, 0);
    obj->flags &= ~1u;
  }
  G_OBJECT_CLASS (gtkqt_object_parent_class)->dispose (o);
}

static void gtkqt_object_real_destroy (GtkQtObject *) {}

static void gtkqt_object_class_init (gpointer klass, gpointer)
{
  gtkqt_object_parent_class = g_type_class_peek_parent (klass);
  G_OBJECT_CLASS (klass)->dispose = gtkqt_object_dispose;
  static_cast<GtkQtObjectClass *> (klass)->destroy = gtkqt_object_real_destroy;
  object_destroy_signal = g_signal_new ("destroy", G_TYPE_FROM_CLASS (klass),
                                        (GSignalFlags) (G_SIGNAL_RUN_CLEANUP | G_SIGNAL_NO_RECURSE | G_SIGNAL_NO_HOOKS),
                                        G_STRUCT_OFFSET (GtkQtObjectClass, destroy), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

extern "C" GType gtk_object_get_type (void)
{
  static GType t = g_type_register_static_simple (G_TYPE_INITIALLY_UNOWNED, g_intern_static_string ("GtkObject"),
                                                  sizeof (GtkQtObjectClass), gtkqt_object_class_init, sizeof (GtkQtObject),
                                                  nullptr, G_TYPE_FLAG_ABSTRACT);
  return t;
}

static void widget_buildable_init (GtkBuildableIface *) {}   /* the interface's defaults */
G_DEFINE_TYPE_WITH_CODE (GtkWidget, gtk_widget, gtk_object_get_type (),
                         G_IMPLEMENT_INTERFACE (gtk_buildable_get_type (), widget_buildable_init))

GtkWidgetPrivate *gtkqt_priv (GtkWidget *w) { return w->priv; }

GtkQtBridge *gtkqt_bridge (GtkWidget *w)
{
  if (!w->priv->bridge)
    w->priv->bridge = new GtkQtBridge (w);
  return w->priv->bridge;
}

/* GTK's "Monospace": the fixed-width family at the interface font's size */
QFont gtkqt_monospace_font ()
{
  QFont f = QFontDatabase::systemFont (QFontDatabase::FixedFont);
  if (QApplication::font ().pointSizeF () > 0) f.setPointSizeF (QApplication::font ().pointSizeF ());
  return f;
}

/* our own widget classes (not a program's) */
static GQuark own_type_quark () { static GQuark q = g_quark_from_static_string ("gtkqt-own-type"); return q; }
static void mark_own_type (gpointer klass) { g_type_set_qdata (G_TYPE_FROM_CLASS (klass), own_type_quark (), GINT_TO_POINTER (1)); }

void gtkqt_set_create (GtkWidgetClass *klass, GtkQtCreateFunc create)
{
  klass->gtkqt_create = (gpointer) create;
  mark_own_type (klass);
}

/* is the container's add a program's (its container code calls
 * gtk_widget_set_parent itself, as GIMP's wrap box does)? */
static bool container_add_is_programs (GtkContainer *c)
{
  auto add = GTK_CONTAINER_GET_CLASS (c)->add;
  GType t = G_OBJECT_TYPE (c);
  while (t != GTK_TYPE_CONTAINER) {
    GType p = g_type_parent (t);
    auto *pk = (GtkContainerClass *) g_type_class_peek (p);
    if (!pk || pk->add != add) break;
    t = p;
  }
  return !g_type_get_qdata (t, own_type_quark ());
}

/* Program-defined widget classes that draw themselves (GTK 1/2 custom
 * widgets overriding expose_event, size_request or draw) get a canvas. */
static gboolean widget_class_draws (GtkWidget *w)
{
  auto *k = GTK_WIDGET_GET_CLASS (w);
  auto *base = (GtkWidgetClass *) g_type_class_peek (GTK_TYPE_WIDGET);
  return k->expose_event != base->expose_event || k->size_request != base->size_request || k->draw != base->draw;
}

/* ---------- GTK 3 sizes: a program's widget class may give its own;
 * the defaults (what subclasses chain up to) are the Qt widget's ---------- */
static thread_local GtkWidget *base_size_widget;
static thread_local QSize base_hint, base_min;
static void base_sizes (GtkWidget *w, QSize *hint, QSize *min)
{
  if (w == base_size_widget) { *hint = base_hint; *min = base_min; return; }
  QWidget *qw = gtkqt_qw (w);
  *hint = qw ? qw->sizeHint () : QSize (0, 0);
  *min = qw ? qw->minimumSizeHint () : QSize (0, 0);
}
static void default_preferred_width (GtkWidget *w, gint *mn, gint *nat)
{
  QSize h, m;
  base_sizes (w, &h, &m);
  if (mn) *mn = qMax (0, m.width ());
  if (nat) *nat = qMax (0, qMax (h.width (), m.width ()));
}
static void default_preferred_height (GtkWidget *w, gint *mn, gint *nat)
{
  QSize h, m;
  base_sizes (w, &h, &m);
  if (mn) *mn = qMax (0, m.height ());
  if (nat) *nat = qMax (0, qMax (h.height (), m.height ()));
}
static void default_preferred_height_for_width (GtkWidget *w, gint, gint *mn, gint *nat)
{
  GTK_WIDGET_GET_CLASS (w)->get_preferred_height (w, mn, nat);
}
static void default_preferred_width_for_height (GtkWidget *w, gint, gint *mn, gint *nat)
{
  GTK_WIDGET_GET_CLASS (w)->get_preferred_width (w, mn, nat);
}
static GtkSizeRequestMode default_request_mode (GtkWidget *) { return GTK_SIZE_REQUEST_CONSTANT_SIZE; }

/* the sizes a widget class of the program asks for, over what Qt says;
 * false when the class leaves sizing to the library */
bool gtkqt_class_size (GtkWidget *w, QSize qt_hint, QSize qt_min, QSize *hint, QSize *min)
{
  auto *k = GTK_WIDGET_GET_CLASS (w);
  if (k->get_preferred_width == default_preferred_width && k->get_preferred_height == default_preferred_height) return false;
  GtkWidget *outer = base_size_widget;
  QSize oh = base_hint, om = base_min;
  base_size_widget = w; base_hint = qt_hint; base_min = qt_min;
  gint mw = 0, nw = 0, mh = 0, nh = 0;
  k->get_preferred_width (w, &mw, &nw);
  if (k->get_request_mode (w) == GTK_SIZE_REQUEST_HEIGHT_FOR_WIDTH) k->get_preferred_height_for_width (w, nw, &mh, &nh);
  else k->get_preferred_height (w, &mh, &nh);
  base_size_widget = outer; base_hint = oh; base_min = om;
  if (hint) *hint = QSize (nw, nh);
  if (min) *min = QSize (mw, mh);
  /* GTK caches a widget's request until gtk_widget_queue_resize, so
   * programs ask for it and queue a resize only when it differs from
   * what they now compute (GimpView, after its image is set). We always
   * answer fresh, so notice the change ourselves and lay out again */
  static GQuark last_q = g_quark_from_static_string ("gtkqt-class-size");
  auto *last = static_cast<QRect *> (g_object_get_qdata (G_OBJECT (w), last_q));
  QRect now (mw, mh, nw, nh);
  if (!last) g_object_set_qdata_full (G_OBJECT (w), last_q, new QRect (now), [] (gpointer p) { delete static_cast<QRect *> (p); });
  else if (*last != now) {
    *last = now;
    if (QWidget *qw = gtkqt_qw (w)) {
      QPointer<QWidget> guard (qw);
      QTimer::singleShot (0, qw, [guard] { if (guard) guard->updateGeometry (); });
    }
  }
  return true;
}

static QObject *widget_default_create (GtkWidget *w)
{
  if (widget_class_draws (w)) return gtkqt_canvas_create (w);
  return new QWidget;
}

static void widget_default_realize (GtkWidget *w)
{
  w->flags |= GTK_REALIZED;
  gtkqt_gdk_window (w);
}

/* GTK 3's "style-updated": the widget's style was computed again. GTK
 * emits it once a widget has a style (in a window, or realized), when a
 * screen-wide style provider or the theme changes, and when the widget's
 * classes or name change; programs read their style properties there. */
static GQuark styled_quark (void)
{
  static GQuark q = g_quark_from_static_string ("gtkqt-styled");
  return q;
}
/* GTK 3 "style-updated"; GTK 1/2 "style-set", when the widget gets its
 * (rc) style: programs read their style properties there (GimpSpinScale's
 * "compact" from GIMP's themerc) */
void gtkqt_emit_style_updated (GtkWidget *w)
{
  if (gtkqt_api >= 4 || !w || !w->priv || w->priv->destroyed) return;
  g_object_set_qdata (G_OBJECT (w), styled_quark (), GINT_TO_POINTER (1));
  g_object_ref (w);
  if (gtkqt_api == 3) g_signal_emit_by_name (w, "style-updated");
  else g_signal_emit_by_name (w, "style-set", nullptr);
  g_object_unref (w);
}
static void style_updated_first (GtkWidget *w)
{
  if (gtkqt_api <= 3 && w && w->priv && !g_object_get_qdata (G_OBJECT (w), styled_quark ())) gtkqt_emit_style_updated (w);
}
/* after a provider or theme change: every widget that has a style, once,
 * from the main loop (several providers are often added in a row) */
void gtkqt_style_updated_all (void)
{
  if (gtkqt_api >= 4 || !QCoreApplication::instance ()) return;
  static bool queued = false;
  if (queued) return;
  queued = true;
  QTimer::singleShot (0, qApp, [] {
    queued = false;
    QList<GtkWidget *> list;
    for (QWidget *qw : QApplication::allWidgets ()) {
      auto *w = (GtkWidget *) qw->property ("_gtkqt_widget").value<void *> ();
      if (w && w->priv && !w->priv->destroyed && g_object_get_qdata (G_OBJECT (w), styled_quark ()) && !list.contains (w)) {
        g_object_ref (w);
        list << w;
      }
    }
    for (GtkWidget *w : list) {
      gtkqt_emit_style_updated (w);
      g_object_unref (w);
    }
  });
}

/* GTK emits realize before a widget is first drawn; GTK 1/2 custom widgets
 * create their GdkWindow there. */
static void ensure_realized (GtkWidget *w)
{
  if (!w || (w->flags & GTK_REALIZED) || !w->priv || w->priv->destroyed) return;
  if (w->parent && !(w->parent->flags & GTK_REALIZED)) ensure_realized (w->parent);
  style_updated_first (w);
  w->flags |= GTK_REALIZED;
  g_signal_emit (w, widget_signals[SIG_REALIZE], 0);
}

QObject *gtkqt_obj (GtkWidget *w)
{
  if (!w || !w->priv) return nullptr;
  GtkWidgetPrivate *p = w->priv;
  if (p->obj || p->destroyed || p->creating) return p->obj.data ();
  if (p->created) return nullptr;   /* the Qt object was deleted behind our back */
  gtkqt_ensure_app ();
  p->creating = true;
  auto create = (GtkQtCreateFunc) GTK_WIDGET_GET_CLASS (w)->gtkqt_create;
  QObject *o = create ? create (w) : widget_default_create (w);
  p->creating = false;
  p->created = true;
  p->obj = o;
  GtkQtBridge *b = gtkqt_bridge (w);
  b->setParent (o);
  /* a Qt object shared with its owner (a tool button's inner button) stays
   * the owner's: its events reach the owner, which passes them on */
  if (!g_object_get_data (G_OBJECT (w), "gtkqt-borrowed-from")) {
    o->setProperty ("_gtkqt_widget", QVariant::fromValue ((void *) w));
    o->installEventFilter (b);
  }
  if (QWidget *qw = qobject_cast<QWidget *> (o)) {
    if (!p->sensitive) qw->setEnabled (false);
    gtkqt_apply_size_request (w);
    if (!p->css_classes.isEmpty ()) {
      QStringList c = p->css_classes;
      p->css_classes.clear ();
      for (const QString &cls : c) gtk_widget_add_css_class (w, cls.toUtf8 ().constData ());
    }
  }
  w->window = gtkqt_gdk_window (w);
  /* drag-and-drop set up before the Qt side existed */
  if (g_object_get_data (G_OBJECT (w), "gtkqt-drop") || g_object_get_data (G_OBJECT (w), "gtkqt-drag-source")) gtkqt_dnd_attach (w);
  return o;
}

QWidget *gtkqt_qw (GtkWidget *w) { return qobject_cast<QWidget *> (gtkqt_obj (w)); }

GtkWidget *gtkqt_from_qobject (QObject *obj)
{
  while (obj) {
    QVariant v = obj->property ("_gtkqt_widget");
    if (v.isValid ()) return static_cast<GtkWidget *> (v.value<void *> ());
    obj = obj->parent ();
  }
  return nullptr;
}

static gboolean is_toplevel_type (GtkWidget *w)
{
  return GTK_IS_WINDOW (w);
}

void gtkqt_sync_visible (GtkWidget *w)
{
  if (g_object_get_data (G_OBJECT (w), "gtkqt-borrowed-from")) return;   /* the owner's visibility counts */
  QObject *o = gtkqt_obj (w);
  if (!o) return;
  bool vis = w->priv->visible;
  if (auto *va = qobject_cast<QAction *> (o->property ("_gtkqt_vis_action").value<QObject *> ())) {
    /* widgets inside a QToolBar are shown/hidden through their action;
       tool items can be hidden in one orientation (visible-horizontal/vertical) */
    if (auto *tb = qobject_cast<QToolBar *> (va->parent ()))
      if (g_object_get_data (G_OBJECT (w), tb->orientation () == Qt::Vertical ? "gtkqt-hide-vertical" : "gtkqt-hide-horizontal"))
        vis = false;
    va->setVisible (vis);
    return;
  }
  /* a tool palette's items: hidden in either orientation, they are hidden */
  if (w->parent && GTK_IS_TOOL_ITEM_GROUP (w->parent) &&
      (g_object_get_data (G_OBJECT (w), "gtkqt-hide-horizontal") || g_object_get_data (G_OBJECT (w), "gtkqt-hide-vertical")))
    vis = false;
  if (QWidget *qw = qobject_cast<QWidget *> (o)) {
    if (!qw->parentWidget () && !is_toplevel_type (w)) {
      if (!vis) qw->hide ();
      return;   /* not placed yet; it gets synced when added to a container */
    }
    /* Pages of a QStackedWidget (GtkStack, GtkNotebook) are shown and hidden
     * by the stack itself; forcing them visible would overlap the pages. */
    if (auto *stack = qobject_cast<QStackedWidget *> (qw->parentWidget ())) {
      /* GtkNotebook: a hidden page has no tab */
      if (auto *tabs = qobject_cast<QTabWidget *> (stack->parentWidget ())) {
        int i = tabs->indexOf (qw);
        if (i >= 0) tabs->setTabVisible (i, vis);
      }
      if (!vis) qw->hide ();
      else if (stack->currentWidget () == qw) qw->show ();   /* added hidden, shown later (show_all) */
      return;
    }
    if (vis && qw->isWindow () && GTK_IS_WINDOW (w))
      gtkqt_window_before_show (w);
    if (qw->isVisible () != vis || qw->isHidden () == vis)
      qw->setVisible (vis);
    if (w->parent && GTK_IS_GRID (w->parent)) gtkqt_grid_update_stretch (w->parent);
  } else if (QAction *a = qobject_cast<QAction *> (o)) {
    a->setVisible (vis);
  }
}

static void widget_real_size_request (GtkWidget *w, GtkRequisition *r);
static QPointer<QWidget> s_key_taken_by_window;   /* its key press already went to its GTK window */
static void base_size_allocate (GtkWidget *w, GtkAllocation *a) { if (a) w->allocation = *a; }
/* GTK 1/2: a program container placing its children itself (GIMP's overlay
 * box): GTK allocates it again after a resize is queued (a child added,
 * moved or resized), so do we */
static void program_allocate_later (GtkWidget *w)
{
  if (gtkqt_api > 2 || !w->priv || w->priv->destroyed || !GTK_IS_CONTAINER (w) ||
      GTK_WIDGET_GET_CLASS (w)->size_allocate == base_size_allocate || !(w->flags & GTK_REALIZED))
    return;
  if (g_object_get_data (G_OBJECT (w), "gtkqt-allocate-pending")) return;
  g_object_set_data (G_OBJECT (w), "gtkqt-allocate-pending", GINT_TO_POINTER (1));
  g_idle_add_full (G_PRIORITY_HIGH_IDLE + 20, [] (gpointer p) -> gboolean {
    auto *w = (GtkWidget *) p;
    g_object_set_data (G_OBJECT (w), "gtkqt-allocate-pending", nullptr);
    if (!w->priv->destroyed && gtkqt_qw (w)) {
      GtkAllocation a = w->allocation;
      GTK_WIDGET_GET_CLASS (w)->size_allocate (w, &a);
    }
    return G_SOURCE_REMOVE;
  }, g_object_ref (w), g_object_unref);
}
/* GTK 1/2: a program class that computes its own requisition (GimpFrame
 * over our frame) */
static bool program_requests_size (GtkWidget *w)
{
  return gtkqt_api <= 2 && GTK_WIDGET_GET_CLASS (w)->size_request != widget_real_size_request;
}
bool gtkqt_program_requests_size (GtkWidget *w) { return w && w->priv && !w->priv->destroyed && program_requests_size (w); }

/* the requisition GTK 2 gives: the class's, or the size request set on it */
static GtkRequisition program_requisition (GtkWidget *w)
{
  GtkRequisition r = { 0, 0 };
  static thread_local QSet<GtkWidget *> busy;
  if (!busy.contains (w)) {
    busy.insert (w);
    style_updated_first (w);   /* GTK 2 styles a widget before it asks for its size */
    GTK_WIDGET_GET_CLASS (w)->size_request (w, &r);
    busy.remove (w);
  }
  if (w->priv->width_request > 0) r.width = w->priv->width_request;
  if (w->priv->height_request > 0) r.height = w->priv->height_request;
  return r;
}

static void css_box_paint (GtkWidget *w, QWidget *qw);

/* the least size the widget asks for whatever its content: its size
 * request, and a plain widget's CSS min-width / min-height (which size its
 * content box) */
QSize gtkqt_request_floor (GtkWidget *w)
{
  GtkWidgetPrivate *p = w->priv;
  if (!p) return QSize (0, 0);
  QSize min (p->width_request > 0 ? p->width_request : 0, p->height_request > 0 ? p->height_request : 0);
  const GtkQtCssBox &c = p->css_box;
  if (c.min_width > 0)
    min.setWidth (qMax (min.width (), c.min_width + c.padding[1] + c.padding[3] + c.border[1] + c.border[3]
                                      + c.margin[1] + c.margin[3] + p->margin_start + p->margin_end));
  if (c.min_height > 0)
    min.setHeight (qMax (min.height (), c.min_height + c.padding[0] + c.padding[2] + c.border[0] + c.border[2]
                                        + c.margin[0] + c.margin[2] + p->margin_top + p->margin_bottom));
  return min;
}

void gtkqt_apply_size_request (GtkWidget *w)
{
  QWidget *qw = qobject_cast<QWidget *> (w->priv->obj.data ());
  if (!qw) return;
  GtkWidgetPrivate *p = w->priv;
  QSize min = gtkqt_request_floor (w);
  /* the requisition of a program class over one of our Qt widgets is its
   * minimum size, as GTK 2 never allocates less (a canvas asks itself) */
  if (program_requests_size (w) && !p->destroyed && !qw->property ("_gtkqt_draws").toBool ()) {
    GtkRequisition r = program_requisition (w);
    w->requisition = r;
    min = QSize (r.width, r.height);
  }
  qw->setMinimumSize (min);
  /* a fixed-size window without children (it is drawn on): the request is its size */
  if (qw->isWindow () && g_object_get_data (G_OBJECT (w), "gtkqt-fixed-size") && GTK_IS_CONTAINER (w) &&
      !GTK_BIN (w)->child && p->width_request > 0 && p->height_request > 0) {
    if (qw->layout ()) qw->layout ()->setSizeConstraint (QLayout::SetDefaultConstraint);   /* an empty layout would make it 0x0 */
    qw->setFixedSize (p->width_request, p->height_request);
  }
}

/* gtk_widget_push_composite_child: widgets made meanwhile are a
 * container's internal parts */
static int composite_child_depth = 0;

static void gtk_widget_init (GtkWidget *w)
{
  w->priv = new _GtkWidgetPrivate;
  /* GTK 4 widgets are visible by default (toplevels are not). */
  w->priv->visible = gtkqt_api >= 4;
  w->flags = GTK_SENSITIVE | GTK_PARENT_SENSITIVE;
  if (composite_child_depth) w->flags |= GTK_COMPOSITE_CHILD;
  w->style = gtkqt_default_style_ref ();
}

static void gtk_widget_constructed (GObject *o)
{
  G_OBJECT_CLASS (gtk_widget_parent_class)->constructed (o);
  gtkqt_obj (GTK_WIDGET (o));
}

static void gtk_widget_real_destroy (GtkWidget *)
{
}

static void gtk_widget_dispose (GObject *o)
{
  GtkWidget *w = GTK_WIDGET (o);
  GtkWidgetPrivate *p = w->priv;
  if (!p->in_destruction) {
    p->in_destruction = true;
    /* as GTK: out of the parent first (its "remove" handlers still see the
     * widget whole), then "destroy", where containers destroy their children */
    if (w->parent && GTK_IS_CONTAINER (w->parent))
      gtk_container_remove (GTK_CONTAINER (w->parent), w);
    g_signal_emit (w, widget_signals[SIG_DESTROY], 0);
    /* GTK unmaps a destroyed widget, which ends its grab: events must not
     * go on being routed to it (GimpPopup removes its grab only while it
     * is the current one) */
    gtk_grab_remove (w);
    gtkqt_controllers_release (w);
    for (GActionGroup *g : p->action_groups) g_object_unref (g);
    p->action_groups.clear ();
    /* widgets linked to this one outside the container's list (an
     * expander's label widget, a notebook's action widget ...) and still
     * held elsewhere must not keep pointing at it as their parent */
    if (p->obj)
      for (QObject *c : p->obj->findChildren<QObject *> ()) {
        auto *cw = static_cast<GtkWidget *> (c->property ("_gtkqt_widget").value<void *> ());
        if (cw && cw != w && cw->parent == w) cw->parent = nullptr;
      }
    p->destroyed = true;
    if (p->bridge) p->bridge->widget = nullptr;
    if (p->obj && g_object_get_data (o, "gtkqt-borrowed")) {
      /* a Qt object shared with its owner (a tool button's inner button):
       * the owner deletes it */
      p->obj->removeEventFilter (p->bridge);
      if (p->obj->property ("_gtkqt_widget").value<void *> () == (void *) w) {
        auto *owner = (GtkWidget *) g_object_get_data (o, "gtkqt-borrowed-from");
        p->obj->setProperty ("_gtkqt_widget", owner ? QVariant::fromValue ((void *) owner) : QVariant ());
      }
      delete p->bridge;
      p->obj = nullptr;
    } else if (p->obj) {
      p->obj->setProperty ("_gtkqt_widget", QVariant ());
      p->obj->removeEventFilter (p->bridge);
      gtkqt_defer_delete (p->obj.data ());
    } else if (p->bridge && !p->bridge->parent ()) {
      delete p->bridge;
    }
    p->bridge = nullptr;
    p->visible = false;
  }
  G_OBJECT_CLASS (gtk_widget_parent_class)->dispose (o);
}

static void gtk_widget_finalize (GObject *o)
{
  GtkWidget *w = GTK_WIDGET (o);
  if (w->window) { w->window->widget = nullptr; g_object_unref (w->window); }
  w->window = nullptr;
  if (w->style) g_object_unref (w->style);
  w->style = nullptr;
  delete w->priv;
  w->priv = nullptr;
  G_OBJECT_CLASS (gtk_widget_parent_class)->finalize (o);
}

#define WSET(fn, getter) [] (GObject *o, const GValue *v) { fn (GTK_WIDGET (o), getter (v)); }
#define WGET(setter, fn) [] (GObject *o, GValue *v) { setter (v, fn (GTK_WIDGET (o))); }
#define RW (GParamFlags) (G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS)

static void set_margin_all (GtkWidget *w, gint m)
{
  gtk_widget_set_margin_start (w, m); gtk_widget_set_margin_end (w, m);
  gtk_widget_set_margin_top (w, m); gtk_widget_set_margin_bottom (w, m);
}

/* the expose_event GTK 2 widgets chain up to (GtkContainer's in GTK 2,
 * which exposes the children: Qt paints those itself) */
static gboolean widget_real_expose (GtkWidget *, GdkEventExpose *) { return FALSE; }
/* the size_request GTK 2 subclasses chain up to (GimpSpinScale adds its
 * label to the spin button's): the Qt widget's size; a widget the program
 * draws asks for nothing of its own */
static void widget_real_size_request (GtkWidget *w, GtkRequisition *r)
{
  QWidget *qw = gtkqt_qw (w);
  if (!qw || qw->property ("_gtkqt_draws").toBool ()) { r->width = r->height = 0; return; }
  QSize sz = qw->sizeHint ().expandedTo (qw->minimumSizeHint ());
  r->width = qMax (0, sz.width ());
  r->height = qMax (0, sz.height ());
}

static void gtk_widget_class_init (GtkWidgetClass *klass)
{
  GObjectClass *oc = G_OBJECT_CLASS (klass);
  klass->expose_event = widget_real_expose;
  klass->size_request = widget_real_size_request;
  /* what GTK 2 subclasses chain up to without checking (GimpRuler's
   * style_set): nothing to do, or not handled */
  klass->style_set = [] (GtkWidget *, GtkStyle *) {};
  klass->state_changed = [] (GtkWidget *, GtkStateType) {};
  klass->parent_set = [] (GtkWidget *, GtkWidget *) {};
  klass->grab_notify = [] (GtkWidget *, gboolean) {};
  klass->child_notify = [] (GtkWidget *, GParamSpec *) {};
  klass->composited_changed = [] (GtkWidget *) {};
  klass->delete_event = [] (GtkWidget *, GdkEventAny *) -> gboolean { return FALSE; };
  klass->grab_broken_event = [] (GtkWidget *, GdkEventGrabBroken *) -> gboolean { return FALSE; };
  klass->popup_menu = [] (GtkWidget *) -> gboolean { return FALSE; };
  klass->keynav_failed = [] (GtkWidget *, GtkDirectionType) -> gboolean { return FALSE; };
  klass->property_notify_event = [] (GtkWidget *, GdkEventProperty *) -> gboolean { return FALSE; };
  klass->proximity_in_event = [] (GtkWidget *, GdkEventProximity *) -> gboolean { return FALSE; };
  klass->proximity_out_event = [] (GtkWidget *, GdkEventProximity *) -> gboolean { return FALSE; };
  klass->selection_clear_event = [] (GtkWidget *, GdkEventSelection *) -> gboolean { return FALSE; };
  klass->selection_request_event = [] (GtkWidget *, GdkEventSelection *) -> gboolean { return FALSE; };
  klass->selection_notify_event = [] (GtkWidget *, GdkEventSelection *) -> gboolean { return FALSE; };
  klass->no_expose_event = [] (GtkWidget *, GdkEventAny *) -> gboolean { return FALSE; };
  klass->client_event = [] (GtkWidget *, GdkEventClient *) -> gboolean { return FALSE; };
  klass->drag_begin = [] (GtkWidget *, GdkDragContext *) {};
  klass->drag_end = [] (GtkWidget *, GdkDragContext *) {};
  klass->drag_data_delete = [] (GtkWidget *, GdkDragContext *) {};
  klass->drag_leave = [] (GtkWidget *, GdkDragContext *, guint) {};
  oc->constructed = gtk_widget_constructed;
  oc->dispose = gtk_widget_dispose;
  oc->finalize = gtk_widget_finalize;
  klass->destroy = gtk_widget_real_destroy;
  klass->realize = widget_default_realize;
  klass->gtkqt_create = (gpointer) widget_default_create;
  /* what subclasses chain up to: GtkWidget's own */
  klass->get_request_mode = default_request_mode;
  klass->get_preferred_width = default_preferred_width;
  klass->get_preferred_height = default_preferred_height;
  klass->get_preferred_width_for_height = default_preferred_width_for_height;
  klass->get_preferred_height_for_width = default_preferred_height_for_width;
  klass->show = [] (GtkWidget *) {};
  klass->hide = [] (GtkWidget *) {};
  klass->map = [] (GtkWidget *) {};
  klass->unmap = [] (GtkWidget *) {};
  klass->unrealize = [] (GtkWidget *w) { w->flags &= ~GTK_REALIZED; };
  klass->size_allocate = base_size_allocate;
  klass->draw = [] (GtkWidget *, cairo_t *) -> gboolean { return FALSE; };
  klass->style_updated = [] (GtkWidget *) {};
  klass->state_flags_changed = [] (GtkWidget *, GtkStateFlags) {};
  klass->grab_focus = [] (GtkWidget *) {};
  klass->hierarchy_changed = [] (GtkWidget *, GtkWidget *) {};
  klass->direction_changed = [] (GtkWidget *, GtkTextDirection) {};
  klass->screen_changed = [] (GtkWidget *, GdkScreen *) {};
  klass->compute_expand = [] (GtkWidget *, gboolean *, gboolean *) {};
  klass->focus = [] (GtkWidget *, GtkDirectionType) -> gboolean { return FALSE; };
  klass->mnemonic_activate = [] (GtkWidget *w, gboolean) -> gboolean { gtk_widget_grab_focus (w); return TRUE; };
  /* event closures: not handled, so the widget's own (Qt's) handling goes on */
  klass->event = [] (GtkWidget *, GdkEvent *) -> gboolean { return FALSE; };
  klass->button_press_event = [] (GtkWidget *, GdkEventButton *) -> gboolean { return FALSE; };
  klass->button_release_event = [] (GtkWidget *, GdkEventButton *) -> gboolean { return FALSE; };
  klass->scroll_event = [] (GtkWidget *, GdkEventScroll *) -> gboolean { return FALSE; };
  klass->motion_notify_event = [] (GtkWidget *, GdkEventMotion *) -> gboolean { return FALSE; };
  klass->key_press_event = [] (GtkWidget *, GdkEventKey *) -> gboolean { return FALSE; };
  klass->key_release_event = [] (GtkWidget *, GdkEventKey *) -> gboolean { return FALSE; };
  klass->enter_notify_event = [] (GtkWidget *, GdkEventCrossing *) -> gboolean { return FALSE; };
  klass->leave_notify_event = [] (GtkWidget *, GdkEventCrossing *) -> gboolean { return FALSE; };
  klass->focus_in_event = [] (GtkWidget *, GdkEventFocus *) -> gboolean { return FALSE; };
  klass->focus_out_event = [] (GtkWidget *, GdkEventFocus *) -> gboolean { return FALSE; };
  klass->configure_event = [] (GtkWidget *, GdkEventConfigure *) -> gboolean { return FALSE; };
  /* GtkWindow fills these in GTK 3; subclasses chain up (GimpPopup's map_event) */
  klass->map_event = [] (GtkWidget *, GdkEventAny *) -> gboolean { return FALSE; };
  klass->unmap_event = [] (GtkWidget *, GdkEventAny *) -> gboolean { return FALSE; };
  klass->window_state_event = [] (GtkWidget *, GdkEventWindowState *) -> gboolean { return FALSE; };
  klass->visibility_notify_event = [] (GtkWidget *, GdkEventVisibility *) -> gboolean { return FALSE; };

  GType t = G_TYPE_FROM_CLASS (klass);
  auto sig0 = [t] (const char *name, guint offset, GSignalFlags flags = G_SIGNAL_RUN_LAST) {
    return g_signal_new (name, t, flags, offset, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  };
  auto sigev = [t] (const char *name, guint offset, GType arg = G_TYPE_POINTER) {
    return g_signal_new (name, t, G_SIGNAL_RUN_LAST, offset, g_signal_accumulator_true_handled, nullptr, nullptr,
                         G_TYPE_BOOLEAN, 1, arg);
  };
  widget_signals[SIG_DESTROY] = object_destroy_signal;   /* GtkObject's, the same class slot */
  widget_signals[SIG_SHOW] = sig0 ("show", G_STRUCT_OFFSET (GtkWidgetClass, show), G_SIGNAL_RUN_FIRST);
  widget_signals[SIG_HIDE] = sig0 ("hide", G_STRUCT_OFFSET (GtkWidgetClass, hide), G_SIGNAL_RUN_FIRST);
  widget_signals[SIG_MAP] = sig0 ("map", G_STRUCT_OFFSET (GtkWidgetClass, map), G_SIGNAL_RUN_FIRST);
  widget_signals[SIG_UNMAP] = sig0 ("unmap", G_STRUCT_OFFSET (GtkWidgetClass, unmap), G_SIGNAL_RUN_FIRST);
  widget_signals[SIG_REALIZE] = sig0 ("realize", G_STRUCT_OFFSET (GtkWidgetClass, realize), G_SIGNAL_RUN_FIRST);
  widget_signals[SIG_UNREALIZE] = sig0 ("unrealize", G_STRUCT_OFFSET (GtkWidgetClass, unrealize));
  widget_signals[SIG_SIZE_ALLOCATE] = g_signal_new ("size-allocate", t, G_SIGNAL_RUN_FIRST,
                                                    G_STRUCT_OFFSET (GtkWidgetClass, size_allocate), nullptr, nullptr,
                                                    nullptr, G_TYPE_NONE, 1, G_TYPE_POINTER);
  widget_signals[SIG_DRAW] = sigev ("draw", G_STRUCT_OFFSET (GtkWidgetClass, draw));
  widget_signals[SIG_EVENT] = sigev ("event", G_STRUCT_OFFSET (GtkWidgetClass, event));
  widget_signals[SIG_EVENT_AFTER] = g_signal_new ("event-after", t, (GSignalFlags) 0, 0, nullptr, nullptr, nullptr,
                                                  G_TYPE_NONE, 1, G_TYPE_POINTER);
  widget_signals[SIG_BUTTON_PRESS] = sigev ("button-press-event", G_STRUCT_OFFSET (GtkWidgetClass, button_press_event));
  widget_signals[SIG_BUTTON_RELEASE] = sigev ("button-release-event", G_STRUCT_OFFSET (GtkWidgetClass, button_release_event));
  widget_signals[SIG_SCROLL] = sigev ("scroll-event", G_STRUCT_OFFSET (GtkWidgetClass, scroll_event));
  widget_signals[SIG_MOTION] = sigev ("motion-notify-event", G_STRUCT_OFFSET (GtkWidgetClass, motion_notify_event));
  widget_signals[SIG_DELETE] = sigev ("delete-event", G_STRUCT_OFFSET (GtkWidgetClass, delete_event));
  widget_signals[SIG_KEY_PRESS] = sigev ("key-press-event", G_STRUCT_OFFSET (GtkWidgetClass, key_press_event));
  /* may an accelerator of the widget fire? (GTK: when it is sensitive and shown) */
  klass->can_activate_accel = [] (GtkWidget *w, guint) -> gboolean {
    return gtk_widget_is_sensitive (w) && gtk_widget_get_visible (w);
  };
  g_signal_new ("can-activate-accel", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, can_activate_accel),
                g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 1, G_TYPE_UINT);
  widget_signals[SIG_KEY_RELEASE] = sigev ("key-release-event", G_STRUCT_OFFSET (GtkWidgetClass, key_release_event));
  widget_signals[SIG_ENTER] = sigev ("enter-notify-event", G_STRUCT_OFFSET (GtkWidgetClass, enter_notify_event));
  widget_signals[SIG_LEAVE] = sigev ("leave-notify-event", G_STRUCT_OFFSET (GtkWidgetClass, leave_notify_event));
  widget_signals[SIG_CONFIGURE] = sigev ("configure-event", G_STRUCT_OFFSET (GtkWidgetClass, configure_event));
  sigev ("window-state-event", G_STRUCT_OFFSET (GtkWidgetClass, window_state_event));
  sigev ("map-event", G_STRUCT_OFFSET (GtkWidgetClass, map_event));
  sigev ("proximity-in-event", G_STRUCT_OFFSET (GtkWidgetClass, proximity_in_event));
  sigev ("proximity-out-event", G_STRUCT_OFFSET (GtkWidgetClass, proximity_out_event));
  /* GTK 2: handlers may change the requisition; Qt lays out by size hints */
  g_signal_new ("size-request", t, G_SIGNAL_RUN_FIRST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_POINTER);
  sigev ("unmap-event", G_STRUCT_OFFSET (GtkWidgetClass, unmap_event));
  sigev ("visibility-notify-event", G_STRUCT_OFFSET (GtkWidgetClass, visibility_notify_event));
  g_signal_new ("popup-menu", t, (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION), G_STRUCT_OFFSET (GtkWidgetClass, popup_menu), g_signal_accumulator_true_handled,
                nullptr, nullptr, G_TYPE_BOOLEAN, 0);
  g_signal_new ("style-updated", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkWidgetClass, style_updated), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("query-tooltip", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, query_tooltip), g_signal_accumulator_true_handled, nullptr, nullptr,
                G_TYPE_BOOLEAN, 4, G_TYPE_INT, G_TYPE_INT, G_TYPE_BOOLEAN, GTK_TYPE_TOOLTIP);
  widget_signals[SIG_FOCUS_IN] = sigev ("focus-in-event", G_STRUCT_OFFSET (GtkWidgetClass, focus_in_event));
  widget_signals[SIG_FOCUS_OUT] = sigev ("focus-out-event", G_STRUCT_OFFSET (GtkWidgetClass, focus_out_event));
  widget_signals[SIG_EXPOSE] = sigev ("expose-event", G_STRUCT_OFFSET (GtkWidgetClass, expose_event));
  sigev ("client-event", G_STRUCT_OFFSET (GtkWidgetClass, client_event));   /* X client messages: never delivered without X */
  sigev ("damage-event", G_STRUCT_OFFSET (GtkWidgetClass, damage_event));   /* GDK_DAMAGE: offscreen windows, which Qt does not report */
  /* the rest of GTK 3's widget signals; programs connect to them (GimpPopup
   * to grab-broken-event) and some are emitted by us where Qt has the event */
  sigev ("grab-broken-event", G_STRUCT_OFFSET (GtkWidgetClass, grab_broken_event));
  sigev ("touch-event", 0);
  sigev ("destroy-event", 0);
  sigev ("property-notify-event", G_STRUCT_OFFSET (GtkWidgetClass, property_notify_event));
  sigev ("selection-notify-event", G_STRUCT_OFFSET (GtkWidgetClass, selection_notify_event));
  sigev ("selection-request-event", G_STRUCT_OFFSET (GtkWidgetClass, selection_request_event));
  g_signal_new ("direction-changed", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkWidgetClass, direction_changed), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 1, G_TYPE_INT);
  g_signal_new ("mnemonic-activate", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, mnemonic_activate),
                g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 1, G_TYPE_BOOLEAN);
  g_signal_new ("keynav-failed", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, keynav_failed), g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 1, G_TYPE_INT);
  g_signal_new ("move-focus", t, (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION), 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_INT);
  g_signal_new ("child-notify", t, (GSignalFlags) (G_SIGNAL_RUN_FIRST | G_SIGNAL_NO_RECURSE | G_SIGNAL_DETAILED | G_SIGNAL_NO_HOOKS), G_STRUCT_OFFSET (GtkWidgetClass, child_notify),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_PARAM);
  g_signal_new ("composited-changed", t, (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION), G_STRUCT_OFFSET (GtkWidgetClass, composited_changed), nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("accel-closures-changed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  /* keyboard help (F1, Ctrl+F1, Shift+F1 through binding sets) */
  g_signal_new ("show-help", t, (GSignalFlags) (G_SIGNAL_RUN_LAST | G_SIGNAL_ACTION), G_STRUCT_OFFSET (GtkWidgetClass, show_help), g_signal_accumulator_true_handled,
                nullptr, nullptr, G_TYPE_BOOLEAN, 1, gtk_widget_help_type_get_type ());
  /* FALSE when another widget's grab shadows this one, TRUE when it ends */
  g_signal_new ("grab-notify", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkWidgetClass, grab_notify), nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_BOOLEAN);
  /* answer to gtk_selection_convert (GtkSelectionData *, guint time) */
  g_signal_new ("selection-received", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, selection_received), nullptr, nullptr, nullptr, G_TYPE_NONE, 2,
                G_TYPE_POINTER, G_TYPE_UINT);
  /* the owner side (gtk_selection_owner_set): (GtkSelectionData *, guint info, guint time) */
  g_signal_new ("selection-get", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, selection_get), nullptr, nullptr, nullptr, G_TYPE_NONE, 3,
                G_TYPE_POINTER, G_TYPE_UINT, G_TYPE_UINT);
  sigev ("selection-clear-event", G_STRUCT_OFFSET (GtkWidgetClass, selection_clear_event));
  /* GTK 2 drag-and-drop and style signals (gtk2.cpp emits them) */
  g_signal_new ("style-set", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkWidgetClass, style_set), nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_OBJECT);
  g_signal_new ("state-changed", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkWidgetClass, state_changed), nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_INT);
  g_signal_new ("drag-motion", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, drag_motion), g_signal_accumulator_true_handled, nullptr, nullptr,
                G_TYPE_BOOLEAN, 4, G_TYPE_OBJECT, G_TYPE_INT, G_TYPE_INT, G_TYPE_UINT);
  g_signal_new ("drag-drop", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, drag_drop), g_signal_accumulator_true_handled, nullptr, nullptr,
                G_TYPE_BOOLEAN, 4, G_TYPE_OBJECT, G_TYPE_INT, G_TYPE_INT, G_TYPE_UINT);
  g_signal_new ("drag-leave", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, drag_leave), nullptr, nullptr, nullptr, G_TYPE_NONE, 2, G_TYPE_OBJECT, G_TYPE_UINT);
  g_signal_new ("drag-data-received", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, drag_data_received), nullptr, nullptr, nullptr, G_TYPE_NONE, 6,
                G_TYPE_OBJECT, G_TYPE_INT, G_TYPE_INT, G_TYPE_POINTER, G_TYPE_UINT, G_TYPE_UINT);
  /* GTK: a drag that ended without a drop; TRUE if the program animated
   * the failure itself */
  g_signal_new ("drag-failed", t, G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled, nullptr, nullptr,
                G_TYPE_BOOLEAN, 2, G_TYPE_OBJECT, gtk_drag_result_get_type ());
  g_signal_new ("drag-begin", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, drag_begin), nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_OBJECT);
  g_signal_new ("drag-end", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, drag_end), nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_OBJECT);
  g_signal_new ("drag-data-get", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, drag_data_get), nullptr, nullptr, nullptr, G_TYPE_NONE, 4,
                G_TYPE_OBJECT, G_TYPE_POINTER, G_TYPE_UINT, G_TYPE_UINT);
  g_signal_new ("drag-data-delete", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, drag_data_delete), nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_OBJECT);
  gtkqt_prop (klass, g_param_spec_boolean ("focus-on-click", nullptr, nullptr, TRUE, RW),
              WSET (gtk_widget_set_focus_on_click, g_value_get_boolean), WGET (g_value_set_boolean, gtk_widget_get_focus_on_click));
  g_signal_new ("parent-set", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkWidgetClass, parent_set), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 1, GTK_TYPE_WIDGET);
  g_signal_new ("hierarchy-changed", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, hierarchy_changed), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 1, GTK_TYPE_WIDGET);
  /* one GdkScreen stands for all of Qt's screens: it never changes */
  g_signal_new ("screen-changed", t, G_SIGNAL_RUN_LAST, G_STRUCT_OFFSET (GtkWidgetClass, screen_changed), nullptr, nullptr, nullptr,
                G_TYPE_NONE, 1, G_TYPE_OBJECT);
  widget_signals[SIG_GRAB_FOCUS] = sig0 ("grab-focus", 0);
  widget_signals[SIG_STATE_FLAGS_CHANGED] = g_signal_new ("state-flags-changed", t, G_SIGNAL_RUN_FIRST,
                                                          G_STRUCT_OFFSET (GtkWidgetClass, state_flags_changed), nullptr,
                                                          nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_UINT);

  gtkqt_prop (klass, g_param_spec_boolean ("visible", nullptr, nullptr, FALSE, RW),
              WSET (gtk_widget_set_visible, g_value_get_boolean), WGET (g_value_set_boolean, gtk_widget_get_visible));
  gtkqt_prop (klass, g_param_spec_boolean ("sensitive", nullptr, nullptr, TRUE, RW),
              WSET (gtk_widget_set_sensitive, g_value_get_boolean), WGET (g_value_set_boolean, gtk_widget_get_sensitive));
  gtkqt_prop (klass, g_param_spec_string ("name", nullptr, nullptr, nullptr, RW),
              WSET (gtk_widget_set_name, g_value_get_string), WGET (g_value_set_string, gtk_widget_get_name));
  gtkqt_prop (klass, g_param_spec_string ("tooltip-text", nullptr, nullptr, nullptr, RW),
              WSET (gtk_widget_set_tooltip_text, g_value_get_string), WGET (g_value_take_string, gtk_widget_get_tooltip_text));
  gtkqt_prop (klass, g_param_spec_string ("tooltip-markup", nullptr, nullptr, nullptr, RW),
              WSET (gtk_widget_set_tooltip_markup, g_value_get_string), WGET (g_value_take_string, gtk_widget_get_tooltip_markup));
  gtkqt_prop (klass, g_param_spec_boolean ("has-tooltip", nullptr, nullptr, FALSE, RW),
              WSET (gtk_widget_set_has_tooltip, g_value_get_boolean), WGET (g_value_set_boolean, gtk_widget_get_has_tooltip));
  gtkqt_prop (klass, g_param_spec_int ("width-request", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { GtkWidget *w = GTK_WIDGET (o); gtk_widget_set_size_request (w, g_value_get_int (v), w->priv->height_request); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, GTK_WIDGET (o)->priv->width_request); });
  gtkqt_prop (klass, g_param_spec_int ("height-request", nullptr, nullptr, -1, G_MAXINT, -1, RW),
              [] (GObject *o, const GValue *v) { GtkWidget *w = GTK_WIDGET (o); gtk_widget_set_size_request (w, w->priv->width_request, g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, GTK_WIDGET (o)->priv->height_request); });
  /* GTK 3: both directions */
  gtkqt_prop (klass, g_param_spec_boolean ("expand", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) {
                gtk_widget_set_hexpand (GTK_WIDGET (o), g_value_get_boolean (v));
                gtk_widget_set_vexpand (GTK_WIDGET (o), g_value_get_boolean (v));
              },
              [] (GObject *o, GValue *v) { g_value_set_boolean (v, gtk_widget_get_hexpand (GTK_WIDGET (o)) && gtk_widget_get_vexpand (GTK_WIDGET (o))); });
  gtkqt_prop (klass, g_param_spec_boolean ("hexpand", nullptr, nullptr, FALSE, RW),
              WSET (gtk_widget_set_hexpand, g_value_get_boolean), WGET (g_value_set_boolean, gtk_widget_get_hexpand));
  gtkqt_prop (klass, g_param_spec_boolean ("vexpand", nullptr, nullptr, FALSE, RW),
              WSET (gtk_widget_set_vexpand, g_value_get_boolean), WGET (g_value_set_boolean, gtk_widget_get_vexpand));
  gtkqt_prop (klass, g_param_spec_boolean ("hexpand-set", nullptr, nullptr, FALSE, RW),
              WSET (gtk_widget_set_hexpand_set, g_value_get_boolean), nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("vexpand-set", nullptr, nullptr, FALSE, RW),
              WSET (gtk_widget_set_vexpand_set, g_value_get_boolean), nullptr);
  gtkqt_prop (klass, g_param_spec_enum ("halign", nullptr, nullptr, gtk_align_get_type (), GTK_ALIGN_FILL, RW),
              [] (GObject *o, const GValue *v) { gtk_widget_set_halign (GTK_WIDGET (o), (GtkAlign) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_widget_get_halign (GTK_WIDGET (o))); });
  gtkqt_prop (klass, g_param_spec_enum ("valign", nullptr, nullptr, gtk_align_get_type (), GTK_ALIGN_FILL, RW),
              [] (GObject *o, const GValue *v) { gtk_widget_set_valign (GTK_WIDGET (o), (GtkAlign) g_value_get_enum (v)); },
              [] (GObject *o, GValue *v) { g_value_set_enum (v, gtk_widget_get_valign (GTK_WIDGET (o))); });
  gtkqt_prop (klass, g_param_spec_int ("margin-start", nullptr, nullptr, 0, G_MAXINT16, 0, RW),
              WSET (gtk_widget_set_margin_start, g_value_get_int), WGET (g_value_set_int, gtk_widget_get_margin_start));
  gtkqt_prop (klass, g_param_spec_int ("margin-end", nullptr, nullptr, 0, G_MAXINT16, 0, RW),
              WSET (gtk_widget_set_margin_end, g_value_get_int), WGET (g_value_set_int, gtk_widget_get_margin_end));
  gtkqt_prop (klass, g_param_spec_int ("margin-left", nullptr, nullptr, 0, G_MAXINT16, 0, RW),
              WSET (gtk_widget_set_margin_start, g_value_get_int), WGET (g_value_set_int, gtk_widget_get_margin_start));
  gtkqt_prop (klass, g_param_spec_int ("margin-right", nullptr, nullptr, 0, G_MAXINT16, 0, RW),
              WSET (gtk_widget_set_margin_end, g_value_get_int), WGET (g_value_set_int, gtk_widget_get_margin_end));
  gtkqt_prop (klass, g_param_spec_int ("margin-top", nullptr, nullptr, 0, G_MAXINT16, 0, RW),
              WSET (gtk_widget_set_margin_top, g_value_get_int), WGET (g_value_set_int, gtk_widget_get_margin_top));
  gtkqt_prop (klass, g_param_spec_int ("margin-bottom", nullptr, nullptr, 0, G_MAXINT16, 0, RW),
              WSET (gtk_widget_set_margin_bottom, g_value_get_int), WGET (g_value_set_int, gtk_widget_get_margin_bottom));
  gtkqt_prop (klass, g_param_spec_int ("margin", nullptr, nullptr, 0, G_MAXINT16, 0, RW),
              WSET (set_margin_all, g_value_get_int), WGET (g_value_set_int, gtk_widget_get_margin_top));
  gtkqt_prop (klass, g_param_spec_boolean ("can-focus", nullptr, nullptr, TRUE, RW),
              WSET (gtk_widget_set_can_focus, g_value_get_boolean), WGET (g_value_set_boolean, gtk_widget_get_can_focus));
  gtkqt_prop (klass, g_param_spec_boolean ("focusable", nullptr, nullptr, TRUE, RW),
              WSET (gtk_widget_set_can_focus, g_value_get_boolean), WGET (g_value_set_boolean, gtk_widget_get_can_focus));
  gtkqt_prop (klass, g_param_spec_boolean ("has-focus", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { if (g_value_get_boolean (v)) gtk_widget_grab_focus (GTK_WIDGET (o)); },
              WGET (g_value_set_boolean, gtk_widget_has_focus));
  gtkqt_prop (klass, g_param_spec_boolean ("is-focus", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { if (g_value_get_boolean (v)) gtk_widget_grab_focus (GTK_WIDGET (o)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("can-default", nullptr, nullptr, FALSE, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("has-default", nullptr, nullptr, FALSE, RW),
              [] (GObject *o, const GValue *v) { if (g_value_get_boolean (v)) gtk_widget_grab_default (GTK_WIDGET (o)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("receives-default", nullptr, nullptr, FALSE, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("no-show-all", nullptr, nullptr, FALSE, RW),
              WSET (gtk_widget_set_no_show_all, g_value_get_boolean), nullptr);
  gtkqt_prop (klass, g_param_spec_boolean ("app-paintable", nullptr, nullptr, FALSE, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_double ("opacity", nullptr, nullptr, 0, 1, 1, RW),
              WSET (gtk_widget_set_opacity, g_value_get_double), nullptr);
  gtkqt_prop (klass, g_param_spec_int ("events", nullptr, nullptr, 0, G_MAXINT, 0, RW),
              WSET (gtk_widget_set_events, g_value_get_int), WGET (g_value_set_int, gtk_widget_get_events));
  gtkqt_prop (klass, g_param_spec_boxed ("css-classes", nullptr, nullptr, G_TYPE_STRV, RW),
              [] (GObject *o, const GValue *v) { gtk_widget_set_css_classes (GTK_WIDGET (o), (const char **) g_value_get_boxed (v)); }, nullptr);
  gtkqt_prop (klass, g_param_spec_string ("css-name", nullptr, nullptr, nullptr, RW), [] (GObject *, const GValue *) {}, nullptr);
  gtkqt_prop (klass, g_param_spec_object ("parent", nullptr, nullptr, GTK_TYPE_WIDGET, G_PARAM_READABLE),
              nullptr, [] (GObject *o, GValue *v) { g_value_set_object (v, GTK_WIDGET (o)->parent); });
  gtkqt_prop (klass, g_param_spec_object ("window", nullptr, nullptr, GDK_TYPE_WINDOW, G_PARAM_READABLE),
              nullptr, [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_widget_get_window (GTK_WIDGET (o))); });
}

/* ---------- bridge: Qt events -> GDK events -> GTK signals ---------- */
gboolean gtkqt_emit_event (GtkWidget *w, GdkEvent *ev, const char *signal_name)
{
  gboolean handled = FALSE;
  if (!w->priv || w->priv->destroyed) return FALSE;   /* GTK sends nothing to a destroyed widget */
  /* handlers may destroy the widget (as GTK, keep it alive meanwhile) */
  g_object_ref (w);
  GdkEvent *outer = gtkqt_current_event;
  gtkqt_current_event = ev;
  g_signal_emit (w, widget_signals[SIG_EVENT], 0, ev, &handled);
  if (!handled && signal_name && !w->priv->destroyed) {
    guint id = g_signal_lookup (signal_name, G_OBJECT_TYPE (w));
    if (id) g_signal_emit (w, id, 0, ev, &handled);
  }
  if (!w->priv->destroyed)
    g_signal_emit (w, widget_signals[SIG_EVENT_AFTER], 0, ev);
  gtkqt_current_event = outer;
  g_object_unref (w);
  return handled;
}

guint gtkqt_qt_mods_to_gdk (Qt::KeyboardModifiers mods, Qt::MouseButtons buttons)
{
  guint s = 0;
  if (mods & Qt::ShiftModifier) s |= GDK_SHIFT_MASK;
  if (mods & Qt::ControlModifier) s |= GDK_CONTROL_MASK;
  if (mods & Qt::AltModifier) s |= GDK_MOD1_MASK;
  if (mods & Qt::MetaModifier) s |= GDK_SUPER_MASK;
  if (buttons & Qt::LeftButton) s |= GDK_BUTTON1_MASK;
  if (buttons & Qt::MiddleButton) s |= GDK_BUTTON2_MASK;
  if (buttons & Qt::RightButton) s |= GDK_BUTTON3_MASK;
  return s;
}

guint gtkqt_qt_key_to_keyval (int key, const QString &text, Qt::KeyboardModifiers mods)
{
  static const QMap<int, guint> special = {
    { Qt::Key_Backspace, GDK_KEY_BackSpace }, { Qt::Key_Tab, GDK_KEY_Tab }, { Qt::Key_Backtab, GDK_KEY_ISO_Left_Tab },
    { Qt::Key_Return, GDK_KEY_Return }, { Qt::Key_Enter, GDK_KEY_KP_Enter }, { Qt::Key_Escape, GDK_KEY_Escape },
    { Qt::Key_Delete, GDK_KEY_Delete }, { Qt::Key_Insert, GDK_KEY_Insert }, { Qt::Key_Home, GDK_KEY_Home },
    { Qt::Key_End, GDK_KEY_End }, { Qt::Key_Left, GDK_KEY_Left }, { Qt::Key_Right, GDK_KEY_Right },
    { Qt::Key_Up, GDK_KEY_Up }, { Qt::Key_Down, GDK_KEY_Down }, { Qt::Key_PageUp, GDK_KEY_Page_Up },
    { Qt::Key_PageDown, GDK_KEY_Page_Down }, { Qt::Key_Shift, GDK_KEY_Shift_L }, { Qt::Key_Control, GDK_KEY_Control_L },
    { Qt::Key_Alt, GDK_KEY_Alt_L }, { Qt::Key_Meta, GDK_KEY_Super_L }, { Qt::Key_CapsLock, GDK_KEY_Caps_Lock },
    { Qt::Key_NumLock, GDK_KEY_Num_Lock }, { Qt::Key_ScrollLock, GDK_KEY_Scroll_Lock }, { Qt::Key_Pause, GDK_KEY_Pause },
    { Qt::Key_Print, GDK_KEY_Print }, { Qt::Key_Menu, GDK_KEY_Menu }, { Qt::Key_Help, GDK_KEY_Help },
    { Qt::Key_Space, GDK_KEY_space },
  };
  auto it = special.find (key);
  if (it != special.end ()) return *it;
  if (key >= Qt::Key_F1 && key <= Qt::Key_F24) return GDK_KEY_F1 + (key - Qt::Key_F1);
  if (!text.isEmpty () && text[0].unicode () >= 0x20 && !(mods & Qt::ControlModifier))
    return gdk_unicode_to_keyval (text.toUcs4 ().value (0));
  if (key >= Qt::Key_A && key <= Qt::Key_Z)
    return (mods & Qt::ShiftModifier) ? key : key + 0x20;
  if (key >= 0x20 && key < 0x7f) return key;
  return gdk_unicode_to_keyval (key);
}

static void update_allocation (GtkWidget *w, QWidget *qw)
{
  QPoint pos = qw->isWindow () ? QPoint (0, 0) : qw->mapTo (qw->window (), QPoint (0, 0));
  w->allocation.x = pos.x ();
  w->allocation.y = pos.y ();
  w->allocation.width = qw->width ();
  w->allocation.height = qw->height ();
  /* in a GtkScrolledWindow the scroll bars and frame are the scrolled
   * window's in GTK: the list or text gets the visible area */
  if (auto *sa = qobject_cast<QAbstractScrollArea *> (qw); sa && w->parent && GTK_IS_SCROLLED_WINDOW (w->parent)) {
    w->allocation.width = sa->viewport ()->width ();
    w->allocation.height = sa->viewport ()->height ();
  }
  if (gtkqt_api <= 2 && (w->flags & GTK_NO_WINDOW)) gtkqt_canvas_sync_origin (w);
}

static bool handle_window_close (GtkWidget *w, QCloseEvent *ce)
{
  ce->ignore ();
  g_object_ref (w);
  GdkEvent ev = {};
  ev.any.type = GDK_DELETE;
  ev.any.window = w->window;
  gboolean handled = gtkqt_emit_event (w, &ev, "delete-event");
  if (!handled && !w->priv->destroyed) {
    guint id = g_signal_lookup ("close-request", G_OBJECT_TYPE (w));
    if (id) g_signal_emit (w, id, 0, &handled);
  }
  if (!handled && !w->priv->destroyed) {
    if (g_object_get_data (G_OBJECT (w), "gtkqt-hide-on-close"))
      gtk_widget_hide (w);
    else
      gtk_widget_destroy (w);
  }
  g_object_unref (w);
  return true;
}

GtkQtBridge::~GtkQtBridge ()
{
  if (widget && widget->priv && widget->priv->bridge == this)
    widget->priv->bridge = nullptr;
}

QWidget *gtkqt_content (GtkWidget *w)
{
  QWidget *qw = gtkqt_qw (w);
  return w->priv->content ? w->priv->content.data () : qw;
}

/* the widget GTK considers focused (menus do not take it) */
static QPointer<QWidget> gtkqt_focus_widget;

/* does the program draw on this widget: "draw" handlers, or a subclass's
 * own draw? */
static bool program_draws_over (GtkWidget *w)
{
  return g_signal_has_handler_pending (w, widget_signals[SIG_DRAW], 0, FALSE)
         || GTK_WIDGET_GET_CLASS (w)->draw != ((GtkWidgetClass *) g_type_class_peek (GTK_TYPE_WIDGET))->draw;
}

/* GTK 2: expose-event handlers, or a subclass's expose_event, draw over
 * a widget Qt paints (GimpFgBgEditor, an event box drawing its colours) */
static bool program_exposes_over (GtkWidget *w)
{
  return gtkqt_api <= 2 && (g_signal_has_handler_pending (w, widget_signals[SIG_EXPOSE], 0, FALSE)
                            || GTK_WIDGET_GET_CLASS (w)->expose_event != widget_real_expose);
}

/* emit expose-event, drawing on the widget's window: a widget without a
 * window of its own draws in its parent window's coordinates, where its
 * allocation is */
/* region is in target's coordinates: qw itself, or a child of it that
 * covers it (a spin button's line edit) */
static void gtkqt_expose_over (GtkWidget *w, QWidget *qw, QWidget *target, const QRegion &region)
{
  QPoint off = target == qw ? QPoint (0, 0) : target->mapTo (qw, QPoint (0, 0));
  qreal dpr = qw->devicePixelRatioF ();
  QImage img (qw->size () * dpr, QImage::Format_ARGB32_Premultiplied);
  if (img.isNull ()) return;
  img.setDevicePixelRatio (dpr);
  img.fill (Qt::transparent);
  cairo_surface_t *s = cairo_image_surface_create_for_data (img.bits (), CAIRO_FORMAT_ARGB32, img.width (), img.height (),
                                                            img.bytesPerLine ());
  cairo_surface_set_device_scale (s, dpr, dpr);
  QPoint o = gtk_widget_get_has_window (w) ? QPoint () : QPoint (w->allocation.x, w->allocation.y);
  cairo_surface_set_device_offset (s, -o.x () * dpr, -o.y () * dpr);
  GdkWindow *win = gtkqt_gdk_window (w);
  g_object_ref (win);
  g_object_ref (w);
  cairo_surface_t *was = w->priv->paint_surface;
  w->priv->paint_surface = s;
  /* widget->window may be the parent's (GTK 2 no-window widgets): drawing
   * on it now lands here */
  cairo_surface_t *win_was = win->surface;
  win->surface = s;
  QRegion area = region.translated (off + o);
  QRect b = area.boundingRect ();
  GdkEvent ev = {};
  ev.expose.type = GDK_EXPOSE;
  ev.expose.window = win;
  ev.expose.area = { b.x (), b.y (), b.width (), b.height () };
  GdkRegion *gr = gtkqt_region_new (area);
  ev.expose.region = gr;
  gtkqt_emit_event (w, &ev, "expose-event");
  gdk_region_destroy (gr);
  if (w->priv) w->priv->paint_surface = was;
  win->surface = win_was;
  g_object_unref (win);
  g_object_unref (w);
  cairo_surface_flush (s);
  cairo_surface_destroy (s);
  QPainter p (target);
  p.setClipRegion (region);
  p.drawImage (-off, img);
}

/* emit "draw" in the widget's coordinates (qw is its Qt widget) and paint
 * the result on target, a child of qw or qw itself, where region (in
 * target's coordinates) needs painting */
void gtkqt_draw_over (GtkWidget *w, QWidget *qw, QWidget *target, const QRegion &region)
{
  qreal dpr = qw->devicePixelRatioF ();
  QImage img (qw->size () * dpr, QImage::Format_ARGB32_Premultiplied);
  if (img.isNull ()) return;
  img.setDevicePixelRatio (dpr);
  img.fill (Qt::transparent);
  QPoint off = target == qw ? QPoint (0, 0) : target->mapTo (qw, QPoint (0, 0));
  cairo_surface_t *s = cairo_image_surface_create_for_data (img.bits (), CAIRO_FORMAT_ARGB32, img.width (), img.height (),
                                                            img.bytesPerLine ());
  cairo_surface_set_device_scale (s, dpr, dpr);
  cairo_t *cr = cairo_create (s);
  for (const QRect &r : region) cairo_rectangle (cr, r.x () + off.x (), r.y () + off.y (), r.width (), r.height ());
  cairo_clip (cr);
  gtkqt_cairo_set_window (cr, w->window);
  g_object_ref (w);
  gboolean handled = FALSE;
  g_signal_emit (w, widget_signals[SIG_DRAW], 0, cr, &handled);
  g_object_unref (w);
  cairo_destroy (cr);
  cairo_surface_flush (s);
  cairo_surface_destroy (s);
  QPainter p (target);
  p.drawImage (-off, img);
}

GtkQtDrawOverlay::GtkQtDrawOverlay (GtkWidget *widget, QObject *parent) : QObject (parent), w (widget)
{
  g_object_add_weak_pointer (G_OBJECT (w), (gpointer *) &w);
}
GtkQtDrawOverlay::~GtkQtDrawOverlay ()
{
  if (w) g_object_remove_weak_pointer (G_OBJECT (w), (gpointer *) &w);
}
bool GtkQtDrawOverlay::eventFilter (QObject *o, QEvent *e)
{
  if (e->type () != QEvent::Paint || !w || !w->priv || w->priv->destroyed || w->priv->in_destruction) return false;
  auto *target = qobject_cast<QWidget *> (o);
  QWidget *qw = gtkqt_qw (w);
  if (!target || !qw) return false;
  bool draws = program_draws_over (w);
  if (!draws && !program_exposes_over (w)) return false;
  target->removeEventFilter (this);
  QCoreApplication::sendEvent (target, e);
  target->installEventFilter (this);
  if (w && !w->priv->destroyed) {
    if (draws) gtkqt_draw_over (w, qw, target, static_cast<QPaintEvent *> (e)->region ());
    else gtkqt_expose_over (w, qw, target, static_cast<QPaintEvent *> (e)->region ());
  }
  return true;
}

/* a child that covers the widget (a spin button's line edit, the slider
 * inside a scale) would paint over the program's drawing: it gets drawn
 * over too (GIMP 2.10's spin scale labels and colour scales). No update
 * on every paint: a child that is not opaque repaints its parent, and that
 * would never end. */
static void overlay_covering_child (GtkWidget *w, QWidget *qw)
{
  QWidget *child = nullptr;
  if (auto *sb = qobject_cast<QAbstractSpinBox *> (qw)) child = sb->findChild<QLineEdit *> ();
  else if (GTK_IS_RANGE (w))
    if (auto *sl = qw->findChild<QAbstractSlider *> (); sl && sl != qw) child = sl;
  if (!child || child->property ("_gtkqt_overlay").toBool ()) return;
  child->setProperty ("_gtkqt_overlay", true);
  child->installEventFilter (new GtkQtDrawOverlay (w, child));
  child->update ();
}

bool GtkQtBridge::eventFilter (QObject *watched, QEvent *e)
{
  GtkWidget *w = widget;
  if (!w) return false;
  /* GTK unmaps a widget before it destroys it: nothing is allocated,
   * drawn or told about events while its children are torn down */
  if (w->priv->in_destruction) return false;
  /* nor about input once it is destroyed (its Qt side may linger) */
  if (w->priv->destroyed) {
    switch (e->type ()) {
    case QEvent::KeyPress: case QEvent::KeyRelease: case QEvent::MouseButtonPress: case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick: case QEvent::MouseMove: case QEvent::Wheel: return false;
    default: break;
    }
  }
  if (watched != w->priv->obj.data ()) {
    /* a list's rows live in its scroll area's viewport, GTK's bin_window:
     * mouse events there reach the widget in viewport coordinates */
    auto *sa = qobject_cast<QAbstractScrollArea *> (w->priv->obj.data ());
    if (!sa || watched != sa->viewport ()) return false;
    switch (e->type ()) {
    case QEvent::MouseButtonPress: case QEvent::MouseButtonRelease: case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove: case QEvent::TabletPress: case QEvent::TabletMove: case QEvent::TabletRelease: break;
    case QEvent::ToolTip: break;
    case QEvent::NativeGesture:
      if (w->priv->controllers) { bool c = false; gtkqt_controllers_dispatch (w, e, &c); return c; }
      return false;
    case QEvent::Resize:
      /* scroll bars coming and going change what a scrolled list or text is
       * given (update_allocation): GTK allocates it again */
      if (w->parent && GTK_IS_SCROLLED_WINDOW (w->parent) && !w->priv->destroyed) {
        update_allocation (w, sa);
        GtkAllocation alloc = w->allocation;
        g_signal_emit (w, widget_signals[SIG_SIZE_ALLOCATE], 0, &alloc);
      }
      return false;
    default: return false;
    }
  }
  QWidget *qw = qobject_cast<QWidget *> (watched);
  if (!qw) return false;
  /* events in a viewport come from its GdkWindow (GtkTreeView's bin_window) */
  GdkWindow *evwin = w->window;
  if (watched != w->priv->obj.data ())
    if (void *p = qw->property ("_gtkqt_gdkwindow").value<void *> ()) evwin = (GdkWindow *) p;
  if (auto *ie = dynamic_cast<QInputEvent *> (e)) { extern guint32 gtkqt_last_event_time; gtkqt_last_event_time = (guint32) ie->timestamp (); }
  GtkQtEmitGuard guard;
  struct Keep { GtkWidget *w; ~Keep () { g_object_unref (w); } } keep { (GtkWidget *) g_object_ref (w) };
  bool consumed = false;
  if (w->priv->controllers)
    gtkqt_controllers_dispatch (w, e, &consumed);
  if (consumed) return true;

  GdkEvent ev = {};
  switch (e->type ()) {
  case QEvent::LayoutRequest:
    /* a child's size changed: a program class asks for its size again */
    if (watched == w->priv->obj.data () && program_requests_size (w)) gtkqt_apply_size_request (w);
    return false;
  case QEvent::Paint:
    if (watched == w->priv->obj.data () && w->priv->css_paints) css_box_paint (w, qw);
    /* GTK emits "draw" on every widget: Qt paints the widget, then the
     * program's handlers, or its subclass's draw (GimpSpinScale chains up
     * and draws its label over the entry), draw over it */
    if (watched == w->priv->obj.data () && !qw->property ("_gtkqt_draws").toBool ()
        && !qobject_cast<QAbstractScrollArea *> (qw) && program_draws_over (w)) {
      qw->removeEventFilter (this);
      QCoreApplication::sendEvent (qw, e);
      qw->installEventFilter (this);
      if (w->priv->destroyed) return true;
      /* a child that covers the widget (a spin button's line edit) would
       * paint over the drawing: it goes over that child instead */
      overlay_covering_child (w, qw);
      gtkqt_draw_over (w, qw, qw, static_cast<QPaintEvent *> (e)->region ());
      return true;
    }
    if (watched == w->priv->obj.data () && !qw->property ("_gtkqt_draws").toBool ()
        && !qobject_cast<QAbstractScrollArea *> (qw) && program_exposes_over (w)) {
      qw->removeEventFilter (this);
      QCoreApplication::sendEvent (qw, e);
      qw->installEventFilter (this);
      if (w->priv->destroyed) return true;
      /* the line edit of a spin button covers it: GTK 2's drawing goes over
       * that too (GIMP 2.10's spin scale labels) */
      overlay_covering_child (w, qw);
      gtkqt_expose_over (w, qw, qw, static_cast<QPaintEvent *> (e)->region ());
      return true;
    }
    return false;
  case QEvent::ToolTip:
    return gtkqt_tooltip_event (w, qw, static_cast<QHelpEvent *> (e));
  case QEvent::ContextMenu:
    /* the menu key or Shift+F10: GTK's "popup-menu" */
    if (static_cast<QContextMenuEvent *> (e)->reason () == QContextMenuEvent::Keyboard) {
      gboolean handled = FALSE;
      g_signal_emit_by_name (w, "popup-menu", &handled);
      if (handled) return true;
    }
    return false;
  case QEvent::Close:
    if (GTK_IS_WINDOW (w)) return handle_window_close (w, static_cast<QCloseEvent *> (e));
    return false;
  case QEvent::Resize:
  case QEvent::Move: {
    update_allocation (w, qw);
    GtkAllocation alloc = w->allocation;
    g_signal_emit (w, widget_signals[SIG_SIZE_ALLOCATE], 0, &alloc);
    ev.configure.type = GDK_CONFIGURE;
    ev.configure.window = w->window;
    ev.configure.x = qw->x ();
    ev.configure.y = qw->y ();
    ev.configure.width = qw->width ();
    ev.configure.height = qw->height ();
    gtkqt_emit_event (w, &ev, "configure-event");
    return false;
  }
  case QEvent::Show:
    gtkqt_rc_style_widget (w, false);   /* gtkrc / CSS colours, fonts, key bindings */
    ensure_realized (w);
    w->flags |= GTK_MAPPED | GTK_REALIZED;
    g_signal_emit (w, widget_signals[SIG_MAP], 0);
    ev.any.type = GDK_MAP;
    ev.any.window = w->window;
    if (!w->priv->destroyed) gtkqt_emit_event (w, &ev, "map-event");
    return false;
  case QEvent::Hide:
    w->flags &= ~GTK_MAPPED;
    g_signal_emit (w, widget_signals[SIG_UNMAP], 0);
    ev.any.type = GDK_UNMAP;
    ev.any.window = w->window;
    if (!w->priv->destroyed) gtkqt_emit_event (w, &ev, "unmap-event");
    return false;
  case QEvent::MouseButtonPress:
  case QEvent::MouseButtonRelease:
  case QEvent::MouseButtonDblClick: {
    auto *me = static_cast<QMouseEvent *> (e);
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
    QPointF lp = me->position (), gp = me->globalPosition ();
#else
    QPointF lp = me->localPos (), gp = me->screenPos ();
#endif
    ev.button.type = e->type () == QEvent::MouseButtonRelease ? GDK_BUTTON_RELEASE : GDK_BUTTON_PRESS;
    ev.button.window = evwin;
    ev.button.device = gtkqt_core_pointer ();
    ev.button.time = me->timestamp ();
    ev.button.x = lp.x () - (evwin ? evwin->origin_x : 0);
    ev.button.y = lp.y () - (evwin ? evwin->origin_y : 0);
    ev.button.x_root = gp.x ();
    ev.button.y_root = gp.y ();
    ev.button.button = me->button () == Qt::RightButton ? 3 : me->button () == Qt::MiddleButton ? 2 : 1;
    ev.button.state = gtkqt_qt_mods_to_gdk (me->modifiers (), me->buttons ());
    const char *sig = ev.button.type == GDK_BUTTON_RELEASE ? "button-release-event" : "button-press-event";
    consumed = gtkqt_emit_event (w, &ev, sig);
    if (e->type () == QEvent::MouseButtonDblClick && !w->priv->destroyed) {
      ev.button.type = GDK_2BUTTON_PRESS;
      consumed = gtkqt_emit_event (w, &ev, sig) || consumed;
    }
    return consumed;
  }
  case QEvent::MouseMove: {
    auto *me = static_cast<QMouseEvent *> (e);
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
    QPointF lp = me->position (), gp = me->globalPosition ();
#else
    QPointF lp = me->localPos (), gp = me->screenPos ();
#endif
    ev.motion.type = GDK_MOTION_NOTIFY;
    ev.motion.window = evwin;
    ev.motion.device = gtkqt_core_pointer ();
    ev.motion.time = me->timestamp ();
    ev.motion.x = lp.x () - (evwin ? evwin->origin_x : 0);
    ev.motion.y = lp.y () - (evwin ? evwin->origin_y : 0);
    ev.motion.x_root = gp.x ();
    ev.motion.y_root = gp.y ();
    ev.motion.state = gtkqt_qt_mods_to_gdk (me->modifiers (), me->buttons ());
    return gtkqt_emit_event (w, &ev, "motion-notify-event");
  }
  case QEvent::Wheel: {
    auto *we = static_cast<QWheelEvent *> (e);
    QPoint d = we->angleDelta ();
    ev.scroll.type = GDK_SCROLL;
    ev.scroll.window = w->window;
    ev.scroll.device = gtkqt_core_pointer ();
    ev.scroll.time = we->timestamp ();
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
    ev.scroll.x = we->position ().x ();
    ev.scroll.y = we->position ().y ();
#else
    ev.scroll.x = we->posF ().x ();
    ev.scroll.y = we->posF ().y ();
#endif
    ev.scroll.state = gtkqt_qt_mods_to_gdk (we->modifiers (), we->buttons ());
    if (qAbs (d.y ()) >= qAbs (d.x ()))
      ev.scroll.direction = d.y () > 0 ? GDK_SCROLL_UP : GDK_SCROLL_DOWN;
    else
      ev.scroll.direction = d.x () > 0 ? GDK_SCROLL_LEFT : GDK_SCROLL_RIGHT;
    ev.scroll.delta_x = -d.x () / 120.0;
    ev.scroll.delta_y = -d.y () / 120.0;
    return gtkqt_emit_event (w, &ev, "scroll-event");
  }
  case QEvent::ShortcutOverride: {
    /* GTK 2/3: a window class with a key handler of its own (GIMP's: the
     * canvas and text first, then accelerators) gets each key before any
     * accelerator; Qt's shortcuts fire before the key press. A program-
     * drawn focus widget (Qt's text widgets claim their keys themselves)
     * hands the key to that window here, and the press is not sent again */
    if (gtkqt_api > 3 || gtkqt_synthetic_key || QApplication::focusWidget () != qw) return false;
    if (qobject_cast<QLineEdit *> (qw) || qobject_cast<QTextEdit *> (qw) || qobject_cast<QPlainTextEdit *> (qw) ||
        qobject_cast<QAbstractSpinBox *> (qw) || qobject_cast<QComboBox *> (qw) || qobject_cast<QAbstractItemView *> (qw))
      return false;
    GtkWidget *top = gtk_widget_get_toplevel (w);
    if (!GTK_IS_WINDOW (top) || top == w) return false;
    auto *wc = (GtkWidgetClass *) g_type_class_peek (GTK_TYPE_WINDOW);
    if (!wc || GTK_WIDGET_GET_CLASS (top)->key_press_event == wc->key_press_event) return false;
    auto *ke = static_cast<QKeyEvent *> (e);
    QByteArray txt = ke->text ().toUtf8 ();
    ev.key.type = GDK_KEY_PRESS;
    ev.key.window = top->window;
    ev.key.time = ke->timestamp ();
    ev.key.state = gtkqt_qt_mods_to_gdk (ke->modifiers (), Qt::NoButton);
    ev.key.keyval = gtkqt_qt_key_to_keyval (ke->key (), ke->text (), ke->modifiers ());
    ev.key.hardware_keycode = (guint16) ke->nativeScanCode ();
    ev.key.string = txt.data ();
    ev.key.length = txt.size ();
    /* what the window leaves (GIMP 3's application accelerators are not
     * in its accel groups) goes on to Qt's shortcuts and the press */
    if (!gtkqt_emit_event (top, &ev, "key-press-event")) return false;
    e->accept ();
    s_key_taken_by_window = qw;
    return true;
  }
  case QEvent::KeyPress:
  case QEvent::KeyRelease: {
    if (gtkqt_synthetic_key) return false;
    if (e->type () == QEvent::KeyPress && s_key_taken_by_window) {
      bool mine = s_key_taken_by_window == qw;
      s_key_taken_by_window = nullptr;
      if (mine) return true;
    }
    /* a key the grabbing window passed on to its focus widget comes back
     * up to it when nobody takes it (Shift alone): GTK delivers it once */
    static QWidget *grab_forwarding = nullptr;
    if (qw == grab_forwarding) return true;
    auto *ke = static_cast<QKeyEvent *> (e);
    QByteArray txt = ke->text ().toUtf8 ();
    ev.key.type = e->type () == QEvent::KeyPress ? GDK_KEY_PRESS : GDK_KEY_RELEASE;
    ev.key.window = w->window;
    ev.key.time = ke->timestamp ();
    ev.key.state = gtkqt_qt_mods_to_gdk (ke->modifiers (), Qt::NoButton);
    ev.key.keyval = gtkqt_qt_key_to_keyval (ke->key (), ke->text (), ke->modifiers ());
    ev.key.hardware_keycode = (guint16) ke->nativeScanCode ();
    ev.key.string = txt.data ();
    ev.key.length = txt.size ();
    ev.key.is_modifier = ke->key () == Qt::Key_Shift || ke->key () == Qt::Key_Control ||
                         ke->key () == Qt::Key_Alt || ke->key () == Qt::Key_Meta;
    bool handled = gtkqt_emit_event (w, &ev, ev.key.type == GDK_KEY_PRESS ? "key-press-event" : "key-release-event");
    if (!handled && ev.key.type == GDK_KEY_PRESS && !w->priv->destroyed)
      handled = gtkqt_bindings_activate (w, ev.key.keyval, ev.key.state);
    /* a window holding the keyboard grab gets the keys itself; GtkWindow
     * passes what it leaves on to its focus widget (GIMP's search popup
     * types into its entry) */
    if (!handled && qw->isWindow () && QWidget::keyboardGrabber () == qw && !w->priv->destroyed) {
      QWidget *f = qw->focusWidget ();
      if (f && f != qw && f->window () == qw) {
        QKeyEvent copy (ke->type (), ke->key (), ke->modifiers (), ke->nativeScanCode (), ke->nativeVirtualKey (),
                        ke->nativeModifiers (), ke->text (), ke->isAutoRepeat (), ke->count ());
        QPointer<QWidget> outer = grab_forwarding;
        grab_forwarding = qw;
        QApplication::sendEvent (f, &copy);
        grab_forwarding = outer;
        return true;
      }
    }
    return handled;
  }
  case QEvent::TabletPress:
  case QEvent::TabletMove:
  case QEvent::TabletRelease:
    /* widgets that asked for extension events get the tool's events */
    return gtkqt_tablet_event (w, qw, static_cast<QTabletEvent *> (e), evwin);
  case QEvent::WindowStateChange: {
    if (!qw->isWindow ()) return false;
    auto gdk_state = [] (Qt::WindowStates s, bool active) {
      guint r = 0;
      if (s & Qt::WindowMinimized) r |= GDK_WINDOW_STATE_ICONIFIED;
      if (s & Qt::WindowMaximized) r |= GDK_WINDOW_STATE_MAXIMIZED;
      if (s & Qt::WindowFullScreen) r |= GDK_WINDOW_STATE_FULLSCREEN;
      if (active) r |= GDK_WINDOW_STATE_FOCUSED;
      return (GdkWindowState) r;
    };
    GdkWindowState old = gdk_state (static_cast<QWindowStateChangeEvent *> (e)->oldState (), qw->isActiveWindow ());
    ev.window_state.type = GDK_WINDOW_STATE;
    ev.window_state.window = w->window;
    ev.window_state.new_window_state = gdk_state (qw->windowState (), qw->isActiveWindow ());
    ev.window_state.changed_mask = (GdkWindowState) (old ^ ev.window_state.new_window_state);
    gtkqt_emit_event (w, &ev, "window-state-event");
    return false;
  }
  case QEvent::Enter:
  case QEvent::Leave: {
    QPoint p = qw->mapFromGlobal (QCursor::pos ());
    ev.crossing.type = e->type () == QEvent::Enter ? GDK_ENTER_NOTIFY : GDK_LEAVE_NOTIFY;
    ev.crossing.window = w->window;
    ev.crossing.x = p.x ();
    ev.crossing.y = p.y ();
    return gtkqt_emit_event (w, &ev, e->type () == QEvent::Enter ? "enter-notify-event" : "leave-notify-event");
  }
  case QEvent::FocusIn:
  case QEvent::FocusOut:
    /* a menu opening (or the menubar taking the keyboard) keeps GTK's
     * focus where it was */
    if (static_cast<QFocusEvent *> (e)->reason () == Qt::PopupFocusReason ||
        static_cast<QFocusEvent *> (e)->reason () == Qt::MenuBarFocusReason) return false;
    if (e->type () == QEvent::FocusIn) gtkqt_focus_widget = qobject_cast<QWidget *> (watched);
    ev.focus_change.type = GDK_FOCUS_CHANGE;
    ev.focus_change.window = w->window;
    ev.focus_change.in = e->type () == QEvent::FocusIn;
    gtkqt_emit_event (w, &ev, ev.focus_change.in ? "focus-in-event" : "focus-out-event");
    if (!w->priv->destroyed) {
      g_object_notify (G_OBJECT (w), "has-focus");
      g_object_notify (G_OBJECT (w), "is-focus");
    }
    return false;
  default:
    return false;
  }
}

/* ---------- GtkWidget API ---------- */
extern "C" {

void gtk_widget_destroy (GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  if (widget->priv->in_destruction) return;
  g_object_run_dispose (G_OBJECT (widget));
}

void gtk_widget_destroyed (GtkWidget *, GtkWidget **widget_pointer)
{
  if (widget_pointer) *widget_pointer = nullptr;
}

void gtk_widget_unparent (GtkWidget *widget)
{
  GtkWidget *parent = widget->parent;
  if (!parent || !GTK_IS_CONTAINER (parent)) {
    widget->parent = nullptr;
    return;
  }
  /* inside the container's remove (a program's calls this, GTK 3) */
  if (g_object_get_data (G_OBJECT (parent), "gtkqt-removing") == widget)
    gtkqt_container_release (GTK_CONTAINER (parent), widget);
  else
    gtk_container_remove (GTK_CONTAINER (parent), widget);
}

void gtk_widget_show (GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  if (widget->priv->destroyed) return;
  g_object_ref (widget);   /* event handlers run during the show may destroy it */
  if (!widget->priv->visible) {
    widget->priv->visible = true;
    widget->flags |= GTK_VISIBLE;
    gtkqt_sync_visible (widget);
    if (!widget->priv->destroyed) {
      g_signal_emit (widget, widget_signals[SIG_SHOW], 0);
      g_object_notify (G_OBJECT (widget), "visible");
    }
    if (widget->parent) program_allocate_later (widget->parent);   /* GTK queues a resize */
  } else if (GTK_IS_WINDOW (widget)) {
    gtkqt_sync_visible (widget);
  }
  g_object_unref (widget);
}

void gtk_widget_show_now (GtkWidget *widget) { gtk_widget_show (widget); }

void gtk_widget_hide (GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  if (widget->priv->destroyed || !widget->priv->visible) return;
  g_object_ref (widget);
  widget->priv->visible = false;
  widget->flags &= ~GTK_VISIBLE;
  gtkqt_sync_visible (widget);
  if (widget->parent) program_allocate_later (widget->parent);
  if (!widget->priv->destroyed) {
    g_signal_emit (widget, widget_signals[SIG_HIDE], 0);
    g_object_notify (G_OBJECT (widget), "visible");
  }
  g_object_unref (widget);
}

static void show_all_cb (GtkWidget *w, gpointer) { gtk_widget_show_all (w); }
static void hide_all_cb (GtkWidget *w, gpointer) { gtk_widget_hide_all (w); }

static void widget_real_show_all (GtkWidget *widget)
{
  if (widget->priv->no_show_all) return;
  if (GTK_IS_CONTAINER (widget))
    gtk_container_forall (GTK_CONTAINER (widget), show_all_cb, nullptr);
  if (GtkWidget *sub = (GtkWidget *) g_object_get_data (G_OBJECT (widget), "gtkqt-submenu"))
    gtk_widget_show_all (sub);
  gtk_widget_show (widget);
}

static void widget_real_hide_all (GtkWidget *widget)
{
  if (GTK_IS_CONTAINER (widget))
    gtk_container_forall (GTK_CONTAINER (widget), hide_all_cb, nullptr);
  gtk_widget_hide (widget);
}

/* GTK 2 lets a class change what show_all / hide_all do (GTK 3 has only
 * show_all); no_show_all still stops both */
void gtk_widget_show_all (GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  if (widget->priv->no_show_all) return;
  GtkWidgetClass *k = GTK_WIDGET_GET_CLASS (widget);
  (k->show_all ? k->show_all : widget_real_show_all) (widget);
}

void gtk_widget_hide_all (GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  if (widget->priv->no_show_all) return;
  GtkWidgetClass *k = GTK_WIDGET_GET_CLASS (widget);
  (k->hide_all ? k->hide_all : widget_real_hide_all) (widget);
}

gboolean gtk_widget_hide_on_delete (GtkWidget *widget)
{
  gtk_widget_hide (widget);
  return TRUE;
}

void gtk_widget_set_visible (GtkWidget *widget, gboolean visible)
{
  if (visible) gtk_widget_show (widget); else gtk_widget_hide (widget);
}

gboolean gtk_widget_get_visible (GtkWidget *widget) { return widget->priv->visible; }

gboolean gtk_widget_is_visible (GtkWidget *widget)
{
  QWidget *qw = gtkqt_qw (widget);
  return qw ? qw->isVisible () : widget->priv->visible;
}

/* mapped and visible: drawing on it shows */
/* a widget drawn into a picture (a menu item's icon) is on screen for
 * the time it draws, as it would be in GTK */
extern "C++" GtkWidget *gtkqt_picture_widget = nullptr;
static bool in_picture (GtkWidget *w)
{
  return gtkqt_picture_widget && (w == gtkqt_picture_widget || gtk_widget_is_ancestor (w, gtkqt_picture_widget));
}

gboolean gtk_widget_is_drawable (GtkWidget *widget)
{
  if (in_picture (widget)) return TRUE;
  QWidget *qw = gtkqt_qw (widget);
  return qw && qw->isVisible () && !qw->visibleRegion ().isEmpty ();
}

void gtk_widget_set_no_show_all (GtkWidget *widget, gboolean no_show_all) { widget->priv->no_show_all = no_show_all; }

gboolean gtk_widget_get_mapped (GtkWidget *widget)
{
  if (in_picture (widget)) return TRUE;
  QWidget *qw = gtkqt_qw (widget);
  return qw && qw->isVisible ();
}

gboolean gtk_widget_get_realized (GtkWidget *widget) { return gtkqt_obj (widget) != nullptr; }
void gtk_widget_realize (GtkWidget *widget) { gtkqt_obj (widget); ensure_realized (widget); }
/* map / unmap: the widget on screen or off it, its visible flag unchanged */
void gtk_widget_map (GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  if (!widget->priv->visible) { gtk_widget_show (widget); return; }
  QWidget *qw = gtkqt_qw (widget);
  if (qw && !qw->isVisible () && (!qw->parentWidget () || qw->parentWidget ()->isVisible ())) qw->show ();
}

void gtk_widget_unmap (GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  if (QWidget *qw = gtkqt_qw (widget); qw && qw->isVisible ()) qw->hide ();
}

void gtk_widget_push_composite_child (void) { composite_child_depth++; }
void gtk_widget_pop_composite_child (void) { if (composite_child_depth) composite_child_depth--; }

void gtk_widget_set_composite_name (GtkWidget *widget, const gchar *name)
{
  g_return_if_fail (GTK_IS_WIDGET (widget) && (widget->flags & GTK_COMPOSITE_CHILD));
  g_object_set_data_full (G_OBJECT (widget), "gtk-composite-name", g_strdup (name), g_free);
}

gchar *gtk_widget_get_composite_name (GtkWidget *widget)
{
  g_return_val_if_fail (GTK_IS_WIDGET (widget), nullptr);
  if (!(widget->flags & GTK_COMPOSITE_CHILD)) return nullptr;
  if (const char *n = (const char *) g_object_get_data (G_OBJECT (widget), "gtk-composite-name")) return g_strdup (n);
  if (widget->parent && GTK_IS_CONTAINER (widget->parent))
    if (auto *k = GTK_CONTAINER_GET_CLASS (widget->parent); k->composite_name)
      return k->composite_name (GTK_CONTAINER (widget->parent), widget);
  return nullptr;
}

/* GTK 2.20: the requisition from the last size request */
void gtk_widget_get_requisition (GtkWidget *widget, GtkRequisition *requisition)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  gtk_widget_size_request (widget, requisition);
}

GdkWindow *gtk_widget_get_root_window (GtkWidget *widget)
{
  (void) widget;
  return gdk_get_default_root_window ();
}

/* the gtkrc / CSS styles looked up again for the widget and its children */
void gtk_widget_reset_rc_styles (GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  gtkqt_rc_style_widget (widget, true);
}

/* there is one colormap (the system's): kept for gtk_widget_get_colormap's callers */
void gtk_widget_set_colormap (GtkWidget *widget, GdkColormap *colormap)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  g_object_set_data (G_OBJECT (widget), "gtk-colormap", colormap);
}

void gtk_widget_style_attach (GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  widget->style = gtk_style_attach (widget->style, widget->window);
}

void gtk_widget_set_sensitive (GtkWidget *widget, gboolean sensitive)
{
  widget->priv->sensitive = sensitive;
  if (sensitive) widget->flags |= GTK_SENSITIVE; else widget->flags &= ~GTK_SENSITIVE;
  QObject *o = gtkqt_obj (widget);
  if (QWidget *qw = qobject_cast<QWidget *> (o)) qw->setEnabled (sensitive);
  else if (QAction *a = qobject_cast<QAction *> (o)) a->setEnabled (sensitive);
  g_object_notify (G_OBJECT (widget), "sensitive");
}

gboolean gtk_widget_get_sensitive (GtkWidget *widget) { return widget->priv->sensitive; }

gboolean gtk_widget_is_sensitive (GtkWidget *widget)
{
  for (GtkWidget *w = widget; w; w = w->parent)
    if (!w->priv->sensitive) return FALSE;
  return TRUE;
}

void gtk_widget_set_size_request (GtkWidget *widget, gint width, gint height)
{
  bool changed = widget->priv->width_request != width || widget->priv->height_request != height;
  widget->priv->width_request = width;
  widget->priv->height_request = height;
  gtkqt_apply_size_request (widget);
  if (changed) {
    if (QWidget *qw = gtkqt_qw (widget)) qw->updateGeometry ();   /* containers placing by request (GtkLayout) follow */
    gtkqt_queue_check_resize (widget);
  }
}

void gtk_widget_get_size_request (GtkWidget *widget, gint *width, gint *height)
{
  if (width) *width = widget->priv->width_request;
  if (height) *height = widget->priv->height_request;
}

void gtk_widget_set_usize (GtkWidget *widget, gint width, gint height) { gtk_widget_set_size_request (widget, width, height); }

void gtk_widget_size_request (GtkWidget *widget, GtkRequisition *req)
{
  if (program_requests_size (widget) && !widget->priv->destroyed) {
    GtkRequisition r = program_requisition (widget);
    widget->requisition = r;
    if (req) *req = r;
    return;
  }
  QWidget *qw = gtkqt_qw (widget);
  QSize s = qw ? qw->sizeHint ().expandedTo (qw->minimumSize ()) : QSize ();
  if (req) { req->width = s.width (); req->height = s.height (); }
  widget->requisition.width = s.width ();
  widget->requisition.height = s.height ();
}

void gtk_widget_get_preferred_size (GtkWidget *widget, GtkRequisition *minimum, GtkRequisition *natural)
{
  QWidget *qw = gtkqt_qw (widget);
  QSize mn = qw ? qw->minimumSizeHint () : QSize (), nat = qw ? qw->sizeHint () : QSize ();
  /* as GTK: the size request raises both */
  QSize floor = gtkqt_request_floor (widget);
  mn = mn.expandedTo (floor);
  nat = nat.expandedTo (floor);
  if (minimum) { minimum->width = mn.width (); minimum->height = mn.height (); }
  if (natural) { natural->width = nat.width (); natural->height = nat.height (); }
}

void gtk_widget_set_direction (GtkWidget *widget, GtkTextDirection dir)
{
  if (QWidget *qw = gtkqt_qw (widget)) {
    if (dir == GTK_TEXT_DIR_NONE) qw->unsetLayoutDirection ();
    else qw->setLayoutDirection (dir == GTK_TEXT_DIR_RTL ? Qt::RightToLeft : Qt::LeftToRight);
  }
}
GtkTextDirection gtk_widget_get_direction (GtkWidget *widget)
{
  QWidget *qw = widget ? gtkqt_qw (widget) : nullptr;
  Qt::LayoutDirection d = qw ? qw->layoutDirection () : QGuiApplication::layoutDirection ();
  return d == Qt::RightToLeft ? GTK_TEXT_DIR_RTL : GTK_TEXT_DIR_LTR;
}
void gtk_widget_set_default_direction (GtkTextDirection dir)
{
  gtkqt_ensure_app ();
  QGuiApplication::setLayoutDirection (dir == GTK_TEXT_DIR_RTL ? Qt::RightToLeft : Qt::LeftToRight);
}
GtkTextDirection gtk_widget_get_default_direction (void)
{
  return QGuiApplication::layoutDirection () == Qt::RightToLeft ? GTK_TEXT_DIR_RTL : GTK_TEXT_DIR_LTR;
}

void gtk_widget_get_allocation (GtkWidget *widget, GtkAllocation *allocation)
{
  if (QWidget *qw = gtkqt_qw (widget)) update_allocation (widget, qw);
  if (allocation) *allocation = widget->allocation;
}

int gtk_widget_get_allocated_width (GtkWidget *widget) { QWidget *qw = gtkqt_qw (widget); return qw ? qw->width () : 0; }
int gtk_widget_get_allocated_height (GtkWidget *widget) { QWidget *qw = gtkqt_qw (widget); return qw ? qw->height () : 0; }
int gtk_widget_get_width (GtkWidget *widget) { return gtk_widget_get_allocated_width (widget); }
int gtk_widget_get_height (GtkWidget *widget) { return gtk_widget_get_allocated_height (widget); }

int gtk_widget_get_scale_factor (GtkWidget *widget)
{
  QWidget *qw = gtkqt_qw (widget);
  return qw ? qMax (1, (int) qw->devicePixelRatioF ()) : 1;
}

/* the tooltip as the program set it (text and markup) is kept; Qt shows
 * it while has-tooltip is on (programs turn it off to show the text
 * elsewhere, like Mousepad's statusbar hints) */
static void tooltip_apply (GtkWidget *widget)
{
  const char *markup = (const char *) g_object_get_data (G_OBJECT (widget), "gtkqt-tooltip-markup");
  const char *text = (const char *) g_object_get_data (G_OBJECT (widget), "gtkqt-tooltip-text");
  bool show = widget->priv->has_tooltip;
  QObject *o = gtkqt_obj (widget);
  if (QWidget *qw = qobject_cast<QWidget *> (o)) qw->setToolTip (show && markup ? gtkqt_markup_to_html (markup) : QString ());
  else if (QAction *a = qobject_cast<QAction *> (o)) a->setToolTip (show && text ? gtkqt_str (text) : QString ());
}

void gtk_widget_set_tooltip_text (GtkWidget *widget, const gchar *text)
{
  g_object_set_data_full (G_OBJECT (widget), "gtkqt-tooltip-text", g_strdup (text), g_free);
  g_object_set_data_full (G_OBJECT (widget), "gtkqt-tooltip-markup", text ? g_markup_escape_text (text, -1) : nullptr, g_free);
  widget->priv->has_tooltip = text != nullptr;
  tooltip_apply (widget);
  g_object_notify (G_OBJECT (widget), "tooltip-text");
}

gchar *gtk_widget_get_tooltip_text (GtkWidget *widget)
{
  return g_strdup ((const char *) g_object_get_data (G_OBJECT (widget), "gtkqt-tooltip-text"));
}

void gtk_widget_set_tooltip_markup (GtkWidget *widget, const gchar *markup)
{
  gchar *text = nullptr;
  if (markup && !pango_parse_markup (markup, -1, 0, nullptr, &text, nullptr, nullptr)) text = g_strdup (markup);
  g_object_set_data_full (G_OBJECT (widget), "gtkqt-tooltip-text", text, g_free);
  g_object_set_data_full (G_OBJECT (widget), "gtkqt-tooltip-markup", g_strdup (markup), g_free);
  widget->priv->has_tooltip = markup != nullptr;
  tooltip_apply (widget);
  g_object_notify (G_OBJECT (widget), "tooltip-markup");
}

gchar *gtk_widget_get_tooltip_markup (GtkWidget *widget)
{
  return g_strdup ((const char *) g_object_get_data (G_OBJECT (widget), "gtkqt-tooltip-markup"));
}

void gtk_widget_set_has_tooltip (GtkWidget *widget, gboolean has_tooltip)
{
  if (!widget->priv || widget->priv->has_tooltip == (bool) has_tooltip) return;
  widget->priv->has_tooltip = has_tooltip;
  tooltip_apply (widget);
  g_object_notify (G_OBJECT (widget), "has-tooltip");
}
gboolean gtk_widget_get_has_tooltip (GtkWidget *widget) { return widget->priv && widget->priv->has_tooltip; }
void gtk_widget_trigger_tooltip_query (GtkWidget *) {}

void gtk_widget_set_name (GtkWidget *widget, const gchar *name)
{
  if (QObject *o = gtkqt_obj (widget)) o->setObjectName (gtkqt_str (name));
  if (QWidget *qw = gtkqt_qw (widget); qw && qw->isVisible ()) gtkqt_rc_style_widget (widget, true);
  if (g_object_get_qdata (G_OBJECT (widget), styled_quark ())) gtkqt_emit_style_updated (widget);
}

const gchar *gtk_widget_get_name (GtkWidget *widget)
{
  QObject *o = gtkqt_obj (widget);
  if (o && !o->objectName ().isEmpty ()) return gtkqt_ret (widget, o->objectName ());
  return G_OBJECT_TYPE_NAME (widget);
}

GtkWidget *gtk_widget_get_parent (GtkWidget *widget) { return widget->parent; }

void gtk_widget_set_parent (GtkWidget *widget, GtkWidget *parent)
{
  /* inside the container's add, or from a program's container code (its
   * pack function, not through add): adopt it, as GTK only links it;
   * otherwise treat it like adding to the container */
  if (GTK_IS_CONTAINER (parent) && (g_object_get_data (G_OBJECT (parent), "gtkqt-adding") == widget
                                    || container_add_is_programs (GTK_CONTAINER (parent))))
    { gtkqt_container_adopt (GTK_CONTAINER (parent), widget); program_allocate_later (parent); }
  else if (GTK_IS_CONTAINER (parent)) gtk_container_add (GTK_CONTAINER (parent), widget);
  else {
    widget->parent = parent;
    g_object_ref_sink (widget);
    if (QWidget *qw = gtkqt_qw (widget)) {
      if (QWidget *pw = gtkqt_qw (parent)) {
        if (!pw->layout ()) new QVBoxLayout (pw);
        pw->layout ()->setContentsMargins (0, 0, 0, 0);
        pw->layout ()->addWidget (qw);
      }
    }
    gtkqt_sync_visible (widget);
  }
}

GtkWidget *gtk_widget_get_toplevel (GtkWidget *widget)
{
  GtkWidget *w = widget;
  while (w->parent) w = w->parent;
  return w;
}

GtkWidget *gtk_widget_get_root (GtkWidget *widget)
{
  GtkWidget *t = gtk_widget_get_toplevel (widget);
  return GTK_IS_WINDOW (t) ? t : nullptr;
}

GtkWidget *gtk_widget_get_ancestor (GtkWidget *widget, GType widget_type)
{
  for (GtkWidget *w = widget; w; w = w->parent)
    if (g_type_is_a (G_OBJECT_TYPE (w), widget_type)) return w;
  return nullptr;
}

gboolean gtk_widget_is_toplevel (GtkWidget *widget) { return GTK_IS_WINDOW (widget); }

gboolean gtk_widget_is_ancestor (GtkWidget *widget, GtkWidget *ancestor)
{
  for (GtkWidget *w = widget->parent; w; w = w->parent)
    if (w == ancestor) return TRUE;
  return FALSE;
}

GtkWidget *gtk_widget_get_first_child (GtkWidget *widget)
{
  return widget->priv->children ? (GtkWidget *) widget->priv->children->data : nullptr;
}

GtkWidget *gtk_widget_get_last_child (GtkWidget *widget)
{
  GList *l = g_list_last (widget->priv->children);
  return l ? (GtkWidget *) l->data : nullptr;
}

GtkWidget *gtk_widget_get_next_sibling (GtkWidget *widget)
{
  if (!widget->parent) return nullptr;
  GList *l = g_list_find (widget->parent->priv->children, widget);
  return l && l->next ? (GtkWidget *) l->next->data : nullptr;
}

GtkWidget *gtk_widget_get_prev_sibling (GtkWidget *widget)
{
  if (!widget->parent) return nullptr;
  GList *l = g_list_find (widget->parent->priv->children, widget);
  return l && l->prev ? (GtkWidget *) l->prev->data : nullptr;
}

GdkWindow *gtk_widget_get_window (GtkWidget *widget) { gtkqt_obj (widget); return gtkqt_gdk_window (widget); }
GdkWindow *gtk_widget_get_parent_window (GtkWidget *widget) { return widget->parent ? gtk_widget_get_window (widget->parent) : nullptr; }
GdkDisplay *gtk_widget_get_display (GtkWidget *) { return gdk_display_get_default (); }
GdkScreen *gtk_widget_get_screen (GtkWidget *) { return gdk_screen_get_default (); }

void gtk_widget_queue_draw (GtkWidget *widget)
{
  if (QWidget *qw = gtkqt_qw (widget)) qw->update ();
  /* a picture in a menu item (GIMP's pattern swatch, drawn once its
   * preview is ready): the item's icon is taken again */
  if (GtkWidget *item = (GtkWidget *) g_object_get_data (G_OBJECT (widget), "gtkqt-menu-watch"))
    gtkqt_menu_item_redrawn (item);
}

void gtk_widget_queue_draw_area (GtkWidget *widget, gint x, gint y, gint width, gint height)
{
  if (QWidget *qw = gtkqt_qw (widget)) qw->update (x, y, width, height);
}

void gtk_widget_queue_resize (GtkWidget *widget)
{
  if (program_requests_size (widget)) gtkqt_apply_size_request (widget);
  for (GtkWidget *p = widget; p; p = p->parent) program_allocate_later (p);
  if (QWidget *qw = gtkqt_qw (widget)) qw->updateGeometry ();
  gtkqt_queue_check_resize (widget);
}

void gtk_widget_queue_allocate (GtkWidget *widget) { gtk_widget_queue_resize (widget); }

void gtk_widget_set_can_focus (GtkWidget *widget, gboolean can_focus)
{
  if (can_focus) widget->flags |= GTK_CAN_FOCUS; else widget->flags &= ~GTK_CAN_FOCUS;
  if (QWidget *qw = gtkqt_qw (widget)) {
    if (can_focus && qw->focusPolicy () == Qt::NoFocus) qw->setFocusPolicy (Qt::StrongFocus);
    else if (!can_focus) qw->setFocusPolicy (Qt::NoFocus);
  }
}

gboolean gtk_widget_get_can_focus (GtkWidget *widget)
{
  QWidget *qw = gtkqt_qw (widget);
  return qw && qw->focusPolicy () != Qt::NoFocus;
}

void gtk_widget_set_focusable (GtkWidget *widget, gboolean focusable) { gtk_widget_set_can_focus (widget, focusable); }
gboolean gtk_widget_get_focusable (GtkWidget *widget) { return gtk_widget_get_can_focus (widget); }

void gtk_widget_set_focus_on_click (GtkWidget *widget, gboolean focus_on_click)
{
  g_object_set_data (G_OBJECT (widget), "gtkqt-no-click-focus", GINT_TO_POINTER (!focus_on_click));
  QWidget *qw = gtkqt_qw (widget);
  if (!qw) return;
  if (!focus_on_click && (qw->focusPolicy () & Qt::ClickFocus)) qw->setFocusPolicy (Qt::TabFocus);
  else if (focus_on_click && qw->focusPolicy () == Qt::TabFocus) qw->setFocusPolicy (Qt::StrongFocus);
}
gboolean gtk_widget_get_focus_on_click (GtkWidget *widget) { return !g_object_get_data (G_OBJECT (widget), "gtkqt-no-click-focus"); }
/* GTK 2.4 - 3.x spellings */
void gtk_button_set_focus_on_click (GtkButton *button, gboolean focus_on_click) { gtk_widget_set_focus_on_click (GTK_WIDGET (button), focus_on_click); }
gboolean gtk_button_get_focus_on_click (GtkButton *button) { return gtk_widget_get_focus_on_click (GTK_WIDGET (button)); }
void gtk_combo_box_set_focus_on_click (GtkComboBox *combo, gboolean focus_on_click) { gtk_widget_set_focus_on_click (GTK_WIDGET (combo), focus_on_click); }
gboolean gtk_combo_box_get_focus_on_click (GtkComboBox *combo) { return gtk_widget_get_focus_on_click (GTK_WIDGET (combo)); }

gboolean gtk_widget_has_focus (GtkWidget *widget)
{
  QWidget *qw = gtkqt_qw (widget);
  if (!qw) return FALSE;
  if (qw->hasFocus ()) return TRUE;
  /* while a menu is open, or the menubar has the keyboard, the widget
   * focused before keeps GTK's focus */
  if (!QApplication::activePopupWidget () && !qobject_cast<QMenuBar *> (QApplication::focusWidget ())) return FALSE;
  return gtkqt_focus_widget == qw || (QApplication::focusWidget () == qw);
}
gboolean gtk_widget_is_focus (GtkWidget *widget) { return gtk_widget_has_focus (widget); }

void gtk_widget_grab_focus (GtkWidget *widget)
{
  QWidget *qw = gtkqt_qw (widget);
  if (QWidget *inner = gtkqt_inner<QWidget> (widget)) qw = inner;
  if (qw) {
    qw->setFocus (Qt::OtherFocusReason);
    qw->window ()->setProperty ("gtkqt-focus-chosen", true);
  }
  g_signal_emit (widget, widget_signals[SIG_GRAB_FOCUS], 0);
}

void gtk_widget_set_can_default (GtkWidget *widget, gboolean can_default)
{
  if (can_default) widget->flags |= GTK_CAN_DEFAULT; else widget->flags &= ~GTK_CAN_DEFAULT;
}

gboolean gtk_widget_get_can_default (GtkWidget *widget) { return (widget->flags & GTK_CAN_DEFAULT) != 0; }
gboolean gtk_widget_has_default (GtkWidget *widget)
{
  GtkWidget *top = gtk_widget_get_toplevel (widget);
  return top && g_object_get_data (G_OBJECT (top), "gtkqt-default-widget") == widget;
}

void gtk_widget_grab_default (GtkWidget *widget)
{
  GtkWidget *top = gtk_widget_get_toplevel (widget);
  if (top && GTK_IS_WINDOW (top)) g_object_set_data (G_OBJECT (top), "gtkqt-default-widget", widget);
  if (auto *b = qobject_cast<QPushButton *> (gtkqt_obj (widget))) b->setDefault (true);
}

void gtk_widget_set_receives_default (GtkWidget *, gboolean) {}
void gtk_widget_set_events (GtkWidget *widget, gint events) { widget->priv->events = events; gtk_widget_add_events (widget, 0); }

void gtk_widget_add_events (GtkWidget *widget, gint events)
{
  widget->priv->events |= events;
  if (QWidget *qw = gtkqt_qw (widget)) {
    if (widget->priv->events & (GDK_POINTER_MOTION_MASK | GDK_POINTER_MOTION_HINT_MASK))
      qw->setMouseTracking (true);
    if (widget->priv->events & (GDK_KEY_PRESS_MASK | GDK_KEY_RELEASE_MASK) && qw->focusPolicy () == Qt::NoFocus)
      qw->setFocusPolicy (Qt::StrongFocus);
  }
}

gint gtk_widget_get_events (GtkWidget *widget) { return widget->priv->events; }
void gtk_widget_set_app_paintable (GtkWidget *widget, gboolean app_paintable)
{
  g_object_set_data (G_OBJECT (widget), "gtkqt-app-paintable", GINT_TO_POINTER (app_paintable));
  if (app_paintable) widget->flags |= GTK_APP_PAINTABLE; else widget->flags &= ~GTK_APP_PAINTABLE;
}
void gtk_widget_set_double_buffered (GtkWidget *, gboolean) {}
void gtk_widget_set_has_window (GtkWidget *widget, gboolean has_window)
{
  if (has_window) widget->flags &= ~GTK_NO_WINDOW; else widget->flags |= GTK_NO_WINDOW;
}
gboolean gtk_widget_get_has_window (GtkWidget *widget) { return !(widget->flags & GTK_NO_WINDOW); }

static void expand_changed (GtkWidget *widget)
{
  if (widget->parent) gtkqt_box_relayout (widget->parent);
  for (GtkWidget *p = widget->parent; p; p = p->parent) if (GTK_IS_GRID (p)) gtkqt_grid_update_stretch (p);
  if (QWidget *qw = gtkqt_qw (widget)) {
    QSizePolicy sp = qw->sizePolicy ();
    if (widget->priv->hexpand) sp.setHorizontalPolicy (QSizePolicy::Expanding);
    if (widget->priv->vexpand) sp.setVerticalPolicy (QSizePolicy::Expanding);
    qw->setSizePolicy (sp);
  }
}

void gtk_widget_set_hexpand (GtkWidget *widget, gboolean expand)
{
  widget->priv->hexpand = expand; widget->priv->hexpand_set = true; expand_changed (widget);
}
gboolean gtk_widget_get_hexpand (GtkWidget *widget) { return widget->priv->hexpand; }
/* expand set on the widget, or else on any visible child (GTK's propagation) */
gboolean gtk_widget_compute_expand (GtkWidget *widget, GtkOrientation orientation)
{
  g_return_val_if_fail (GTK_IS_WIDGET (widget), FALSE);
  auto *p = widget->priv;
  bool h = orientation == GTK_ORIENTATION_HORIZONTAL;
  if (h ? p->hexpand_set : p->vexpand_set) return h ? p->hexpand : p->vexpand;
  if (h ? p->hexpand : p->vexpand) return TRUE;
  gboolean found = FALSE;
  if (GTK_IS_CONTAINER (widget)) {
    GList *kids = gtk_container_get_children (GTK_CONTAINER (widget));
    for (GList *l = kids; l && !found; l = l->next)
      if (gtk_widget_get_visible (GTK_WIDGET (l->data)) && gtk_widget_compute_expand (GTK_WIDGET (l->data), orientation)) found = TRUE;
    g_list_free (kids);
  }
  return found;
}
void gtk_widget_set_vexpand (GtkWidget *widget, gboolean expand)
{
  widget->priv->vexpand = expand; widget->priv->vexpand_set = true; expand_changed (widget);
}
gboolean gtk_widget_get_vexpand (GtkWidget *widget) { return widget->priv->vexpand; }
void gtk_widget_set_hexpand_set (GtkWidget *widget, gboolean set) { widget->priv->hexpand_set = set; }
void gtk_widget_set_vexpand_set (GtkWidget *widget, gboolean set) { widget->priv->vexpand_set = set; }

void gtk_widget_set_halign (GtkWidget *widget, GtkAlign align)
{
  widget->priv->halign = align;
  if (widget->parent) gtkqt_box_relayout (widget->parent);
  if (widget->parent && (GTK_IS_LIST_BOX_ROW (widget->parent) || GTK_IS_FLOW_BOX_CHILD (widget->parent)))
    gtkqt_row_child_align (widget->parent, widget);
}
GtkAlign gtk_widget_get_halign (GtkWidget *widget) { return widget->priv->halign; }
void gtk_widget_set_valign (GtkWidget *widget, GtkAlign align)
{
  widget->priv->valign = align;
  if (widget->parent) gtkqt_box_relayout (widget->parent);
  if (widget->parent && (GTK_IS_LIST_BOX_ROW (widget->parent) || GTK_IS_FLOW_BOX_CHILD (widget->parent)))
    gtkqt_row_child_align (widget->parent, widget);
}
GtkAlign gtk_widget_get_valign (GtkWidget *widget) { return widget->priv->valign; }

/* Margins: applied as layout margins for containers, and as extra space
 * around the widget for everything else (via a Qt style sheet margin). */
static void css_paint_update (GtkWidget *w);
static void apply_margins (GtkWidget *widget)
{
  QWidget *qw = gtkqt_qw (widget);
  if (!qw) return;
  GtkWidgetPrivate *p = widget->priv;
  guint border = GTK_IS_CONTAINER (widget) ? GTK_CONTAINER (widget)->border_width : 0;
  if (GTK_IS_CONTAINER (widget) && gtkqt_content (widget) && gtkqt_content (widget)->layout ())
    qw = gtkqt_content (widget);
  /* a plain widget's CSS box (zero for the others): margin, border and
   * padding go around its content, as GTK's gadgets put them */
  const GtkQtCssBox &c = p->css_box;
  int l = p->margin_start + c.margin[3] + c.border[3] + c.padding[3];
  int t = p->margin_top + c.margin[0] + c.border[0] + c.padding[0];
  int r = p->margin_end + c.margin[1] + c.border[1] + c.padding[1];
  int b = p->margin_bottom + c.margin[2] + c.border[2] + c.padding[2];
  if (qw->layout ()) {
    qw->layout ()->setContentsMargins (l + border, t + border, r + border, b + border);
  } else {
    qw->setContentsMargins (l, t, r, b);
  }
  if (gtkqt_api >= 3) css_paint_update (widget);
}

} /* extern "C" */
/* GTK 3/4 widgets whose CSS box we apply ourselves: the ones Qt draws as a
 * bare area (labels, images, boxes, grids, event boxes). Buttons and
 * entries take padding and minimum sizes in their size hints; the rest
 * keep Qt's metrics and frames. */
static bool css_plain (GtkWidget *w)
{
  if (gtkqt_api < 3 || !w->priv || w->priv->destroyed) return false;
  QWidget *qw = gtkqt_qw (w);
  if (!qw || qw->isWindow ()) return false;
  if (GTK_IS_LABEL (w)) return !g_object_get_data (G_OBJECT (w), "gtkqt-button-text") && qobject_cast<QLabel *> (qw);
  if (GTK_IS_IMAGE (w)) return qobject_cast<QLabel *> (qw) != nullptr;
  if (GTK_IS_BOX (w) || GTK_IS_GRID (w) || GTK_IS_EVENT_BOX (w))
    return qw->metaObject ()->className () == QByteArray ("QWidget") || qobject_cast<QFrame *> (qw) == nullptr
           || static_cast<QFrame *> (qw)->frameShape () == QFrame::NoFrame;
  return false;
}

/* a plain GTK 3/4 widget with a background and margins (its own or its
 * CSS box's), or a CSS border: the background is drawn inside the margin
 * and the border around the padding, as GTK does, instead of Qt filling
 * the whole widget */
static void css_paint_update (GtkWidget *w)
{
  QWidget *qw = gtkqt_qw (w);
  if (!qw || !w->priv) return;
  GtkWidgetPrivate *p = w->priv;
  const GtkQtCssBox &box = p->css_box;
  bool plain = css_plain (w);
  bool margin = plain && (p->margin_start || p->margin_end || p->margin_top || p->margin_bottom), border = false;
  for (int i = 0; i < 4; i++) { margin |= box.margin[i] > 0; border |= box.border[i] > 0; }
  if (border && box.border_color_set && qAlpha (box.border_color) == 0) border = false;   /* transparent */
  bool fill = qw->autoFillBackground () || qw->property ("_gtkqt_css_fill").toBool ();
  bool paints = border || (margin && fill);
  if (paints && fill && qw->autoFillBackground ()) {
    qw->setAutoFillBackground (false);
    qw->setProperty ("_gtkqt_css_fill", true);
  } else if (!paints && qw->property ("_gtkqt_css_fill").toBool ()) {
    qw->setProperty ("_gtkqt_css_fill", QVariant ());
    qw->setAutoFillBackground (true);
  }
  if (paints != p->css_paints) qw->update ();
  p->css_paints = paints;
}

void gtkqt_css_box_update (GtkWidget *w)
{
  if (gtkqt_api < 3 || !w->priv || w->priv->destroyed) return;
  GtkQtCssBox box;
  if (css_plain (w)) {
    gtkqt_css_subnode_box (w, {}, &box);
    if (!box.set) box = GtkQtCssBox ();
  }
  GtkQtCssBox &old = w->priv->css_box;
  auto same = [] (const GtkQtCssBox &a, const GtkQtCssBox &b) {
    for (int i = 0; i < 4; i++)
      if (a.padding[i] != b.padding[i] || a.border[i] != b.border[i] || a.margin[i] != b.margin[i]) return false;
    return a.min_width == b.min_width && a.min_height == b.min_height && a.border_color == b.border_color
           && a.border_color_set == b.border_color_set;
  };
  QWidget *qw = gtkqt_qw (w);
  if (same (old, box)) { css_paint_update (w); return; }
  old = box;
  apply_margins (w);
  gtkqt_apply_size_request (w);
  if (qw) { qw->updateGeometry (); qw->update (); }
  gtkqt_queue_check_resize (w);
}

/* the background inside the margin and the border of a plain widget's CSS
 * box, drawn under its content */
static void css_box_paint (GtkWidget *w, QWidget *qw)
{
  const GtkQtCssBox &c = w->priv->css_box;
  GtkWidgetPrivate *p = w->priv;
  QRect r = qw->rect ().marginsRemoved (QMargins (p->margin_start + c.margin[3], p->margin_top + c.margin[0],
                                                  p->margin_end + c.margin[1], p->margin_bottom + c.margin[2]));
  if (r.isEmpty ()) return;
  QPainter painter (qw);
  if (qw->property ("_gtkqt_css_fill").toBool ())
    painter.fillRect (r, qw->palette ().color (qw->backgroundRole ()));
  /* CSS's default border colour is the text colour */
  QColor bc = c.border_color_set ? QColor::fromRgba (c.border_color) : qw->palette ().color (qw->foregroundRole ());
  if (bc.alpha () == 0) return;
  if (c.border[0] > 0) painter.fillRect (QRect (r.left (), r.top (), r.width (), c.border[0]), bc);
  if (c.border[2] > 0) painter.fillRect (QRect (r.left (), r.bottom () + 1 - c.border[2], r.width (), c.border[2]), bc);
  if (c.border[3] > 0) painter.fillRect (QRect (r.left (), r.top (), c.border[3], r.height ()), bc);
  if (c.border[1] > 0) painter.fillRect (QRect (r.right () + 1 - c.border[1], r.top (), c.border[1], r.height ()), bc);
}
extern "C" {

void gtk_widget_set_margin_start (GtkWidget *widget, gint margin) { widget->priv->margin_start = margin; apply_margins (widget); }
void gtk_widget_set_margin_end (GtkWidget *widget, gint margin) { widget->priv->margin_end = margin; apply_margins (widget); }
void gtk_widget_set_margin_top (GtkWidget *widget, gint margin) { widget->priv->margin_top = margin; apply_margins (widget); }
void gtk_widget_set_margin_bottom (GtkWidget *widget, gint margin) { widget->priv->margin_bottom = margin; apply_margins (widget); }
void gtk_widget_set_margin_left (GtkWidget *widget, gint margin) { gtk_widget_set_margin_start (widget, margin); }
void gtk_widget_set_margin_right (GtkWidget *widget, gint margin) { gtk_widget_set_margin_end (widget, margin); }
gint gtk_widget_get_margin_start (GtkWidget *widget) { return widget->priv->margin_start; }
gint gtk_widget_get_margin_end (GtkWidget *widget) { return widget->priv->margin_end; }
gint gtk_widget_get_margin_top (GtkWidget *widget) { return widget->priv->margin_top; }
gint gtk_widget_get_margin_bottom (GtkWidget *widget) { return widget->priv->margin_bottom; }

void gtk_widget_set_opacity (GtkWidget *widget, double opacity)
{
  QWidget *qw = gtkqt_qw (widget);
  if (!qw) return;
  if (qw->isWindow ()) qw->setWindowOpacity (opacity);
  else {
    auto *eff = new QGraphicsOpacityEffect (qw);
    eff->setOpacity (opacity);
    qw->setGraphicsEffect (eff);
  }
}

void gtk_widget_set_cursor_from_name (GtkWidget *widget, const char *name)
{
  QWidget *qw = gtkqt_qw (widget);
  if (!qw) return;
  QString n = gtkqt_str (name);
  if (n.isEmpty () || n == "default") qw->unsetCursor ();
  else if (n == "pointer") qw->setCursor (Qt::PointingHandCursor);
  else if (n == "text") qw->setCursor (Qt::IBeamCursor);
  else if (n == "crosshair") qw->setCursor (Qt::CrossCursor);
  else if (n == "wait" || n == "progress") qw->setCursor (Qt::WaitCursor);
  else if (n == "move" || n == "grab" || n == "grabbing") qw->setCursor (Qt::SizeAllCursor);
  else if (n == "not-allowed") qw->setCursor (Qt::ForbiddenCursor);
}

gboolean gtk_widget_activate (GtkWidget *widget)
{
  /* the class's activate signal (GTK: a program's own widgets set one) */
  if (guint sig = GTK_WIDGET_GET_CLASS (widget)->activate_signal) { g_signal_emit (widget, sig, 0); return TRUE; }
  QObject *o = gtkqt_obj (widget);
  if (auto *b = qobject_cast<QAbstractButton *> (o)) { b->click (); return TRUE; }
  if (auto *a = qobject_cast<QAction *> (o)) { a->trigger (); return TRUE; }
  guint id = g_signal_lookup ("activate", G_OBJECT_TYPE (widget));
  if (id) { g_signal_emit (widget, id, 0); return TRUE; }
  return FALSE;
}

gboolean gtk_widget_mnemonic_activate (GtkWidget *widget, gboolean) { return gtk_widget_activate (widget); }

void gtk_widget_add_accelerator (GtkWidget *widget, const gchar *accel_signal, GtkAccelGroup *accel_group,
                                 guint accel_key, GdkModifierType accel_mods, guint)
{
  gchar *name = gtk_accelerator_name (accel_key, accel_mods);
  QKeySequence seq = gtkqt_accel_to_keyseq (name);
  g_free (name);
  QObject *o = gtkqt_obj (widget);
  if (auto *a = qobject_cast<QAction *> (o)) {
    QList<QKeySequence> all = a->shortcuts ();   /* GTK shows the first accelerator */
    if (!all.contains (seq)) all << seq;
    a->setShortcuts (all);
    if (accel_group) gtkqt_accel_group_add_action (accel_group, a);
    return;
  }
  /* For widgets: an action carrying the shortcut that emits the signal. */
  auto *act = new QAction (o);
  act->setShortcut (seq);
  QByteArray sig = accel_signal;
  gtkqt_connect (widget, act, &QAction::triggered, [sig] (GtkWidget *w, bool) {
    gboolean can = FALSE;
    g_signal_emit_by_name (w, "can-activate-accel", g_signal_lookup (sig.constData (), G_OBJECT_TYPE (w)), &can);
    if (can) g_signal_emit_by_name (w, sig.constData ());
  });
  /* GTK identifies the accelerator by a closure that emits the signal
   * (gtk_widget_list_accel_closures, gtk_accel_group_find) */
  GClosure *closure = g_cclosure_new_object (G_CALLBACK (+[] (GObject *w) {
                                               if (auto *s = (const char *) g_object_get_data (w, "gtkqt-accel-signal"))
                                                 g_signal_emit_by_name (w, s);
                                             }), G_OBJECT (widget));
  g_object_set_data_full (G_OBJECT (widget), "gtkqt-accel-signal", g_strdup (accel_signal), g_free);
  g_closure_ref (closure);
  g_closure_sink (closure);
  gtkqt_accel_set_info (act, closure, accel_group, accel_key, accel_mods);
  auto *list = (GList *) g_object_steal_data (G_OBJECT (widget), "gtkqt-accel-closures");
  list = g_list_append (list, closure);
  g_object_set_data_full (G_OBJECT (widget), "gtkqt-accel-closures", list, [] (gpointer l) {
    g_list_free_full ((GList *) l, (GDestroyNotify) g_closure_unref);
  });
  if (accel_group) gtkqt_accel_group_add_action (accel_group, act);
  else if (QWidget *qw = qobject_cast<QWidget *> (o)) qw->addAction (act);
}

gboolean gtk_widget_translate_coordinates (GtkWidget *src, GtkWidget *dest, gint src_x, gint src_y, gint *dest_x, gint *dest_y)
{
  QWidget *a = gtkqt_qw (src), *b = gtkqt_qw (dest);
  if (!a || !b) return FALSE;
  QPoint p = b->mapFromGlobal (a->mapToGlobal (QPoint (src_x, src_y)));
  if (dest_x) *dest_x = p.x ();
  if (dest_y) *dest_y = p.y ();
  return TRUE;
}

void gtk_widget_insert_action_group (GtkWidget *widget, const gchar *name, GActionGroup *group)
{
  QByteArray key = name;
  if (GActionGroup *old = widget->priv->action_groups.value (key)) g_object_unref (old);
  if (group) widget->priv->action_groups.insert (key, G_ACTION_GROUP (g_object_ref (group)));
  else widget->priv->action_groups.remove (key);
}

gboolean gtk_widget_activate_action_variant (GtkWidget *widget, const char *name, GVariant *args)
{
  return gtkqt_activate_action (widget, name, args);
}

gboolean gtk_widget_activate_action (GtkWidget *widget, const char *name, const char *format_string, ...)
{
  GVariant *args = nullptr;
  if (format_string) {
    va_list ap;
    va_start (ap, format_string);
    args = g_variant_new_va (format_string, nullptr, &ap);
    va_end (ap);
    g_variant_ref_sink (args);
  }
  gboolean r = gtkqt_activate_action (widget, name, args);
  if (args) g_variant_unref (args);
  return r;
}

void gtkqt_widget_set_flags (GtkWidget *widget, guint32 flags, gboolean set)
{
  if (flags & GTK_CAN_FOCUS) gtk_widget_set_can_focus (widget, set);
  if (flags & GTK_CAN_DEFAULT) gtk_widget_set_can_default (widget, set);
  if (flags & GTK_SENSITIVE) gtk_widget_set_sensitive (widget, set);
  if (set) widget->flags |= flags; else widget->flags &= ~flags;
}

/* ---------- styling ---------- */
static void apply_css_class (QWidget *qw, const QString &cls, bool on)
{
  QFont f = qw->font ();
  if (cls == "title" || cls == "title-1" || cls == "title-2" || cls == "heading" || cls == "title-3") {
    f.setBold (on);
    if (cls.startsWith ("title")) f.setPointSizeF (on ? f.pointSizeF () * 1.4 : QApplication::font ().pointSizeF ());
    qw->setFont (f);
  } else if (cls == "monospace") {
    qw->setFont (on ? gtkqt_monospace_font () : QApplication::font ());
  } else if (cls == "dim-label" || cls == "dim") {
    QPalette pal = qw->palette ();
    pal.setColor (QPalette::WindowText, on ? QApplication::palette ().color (QPalette::Disabled, QPalette::WindowText)
                                           : QApplication::palette ().color (QPalette::WindowText));
    qw->setPalette (pal);
  } else if (cls == "suggested-action" || cls == "destructive-action") {
    QPalette pal = qw->palette ();
    QColor c = cls == "suggested-action" ? QColor (0x35, 0x84, 0xe4) : QColor (0xe0, 0x1b, 0x24);
    if (on) { pal.setColor (QPalette::Button, c); pal.setColor (QPalette::ButtonText, Qt::white); }
    else pal = QApplication::palette ();
    qw->setPalette (pal);
    qw->setAutoFillBackground (on);
  } else if (cls == "error") {
    QPalette pal = qw->palette ();
    pal.setColor (QPalette::WindowText, on ? QColor (0xc0, 0x1c, 0x28) : QApplication::palette ().color (QPalette::WindowText));
    qw->setPalette (pal);
  }
}

void gtk_widget_add_css_class (GtkWidget *widget, const char *css_class)
{
  QString cls = gtkqt_str (css_class);
  if (widget->priv->css_classes.contains (cls)) return;
  widget->priv->css_classes.append (cls);
  if (QWidget *qw = qobject_cast<QWidget *> (widget->priv->obj.data ())) {
    apply_css_class (qw, cls, true);
    if (qw->isVisible ()) gtkqt_rc_style_widget (widget, true);
  }
  if (g_object_get_qdata (G_OBJECT (widget), styled_quark ())) gtkqt_emit_style_updated (widget);
}

void gtk_widget_remove_css_class (GtkWidget *widget, const char *css_class)
{
  QString cls = gtkqt_str (css_class);
  if (!widget->priv->css_classes.removeAll (cls)) return;
  if (QWidget *qw = gtkqt_qw (widget)) {
    apply_css_class (qw, cls, false);
    if (qw->isVisible ()) gtkqt_rc_style_widget (widget, true);
  }
  if (g_object_get_qdata (G_OBJECT (widget), styled_quark ())) gtkqt_emit_style_updated (widget);
}

gboolean gtk_widget_has_css_class (GtkWidget *widget, const char *css_class)
{
  return widget->priv->css_classes.contains (gtkqt_str (css_class));
}

void gtk_widget_set_css_classes (GtkWidget *widget, const char **classes)
{
  for (const QString &c : QStringList (widget->priv->css_classes))
    gtk_widget_remove_css_class (widget, c.toUtf8 ().constData ());
  for (int i = 0; classes && classes[i]; i++)
    gtk_widget_add_css_class (widget, classes[i]);
}

/* GtkStyleContext is just the widget in disguise. */
} /* extern "C" */
/* GtkStyleContext: one per widget, made when asked for; its state is kept
 * on the widget. The library's own code may still pass the widget itself
 * as a context: gtkqt_ctx_widget takes either. */
struct _GtkStyleContext { GObject parent_instance; GtkWidget *widget; };
typedef struct { GObjectClass parent_class; void (*changed) (GtkStyleContext *); } GtkStyleContextClass;
G_DEFINE_TYPE (GtkStyleContext, gtk_style_context, G_TYPE_OBJECT)
static void gtk_style_context_init (GtkStyleContext *) {}
static void gtk_style_context_class_init (GtkStyleContextClass *klass)
{
  g_signal_new ("changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkStyleContextClass, changed),
                nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}
GtkWidget *gtkqt_ctx_widget (GtkStyleContext *c)
{
  if (!c) return nullptr;
  if (G_TYPE_CHECK_INSTANCE_TYPE (c, gtk_style_context_get_type ())) return c->widget;
  return (GtkWidget *) c;
}
extern "C" {
GtkStyleContext *gtk_widget_get_style_context (GtkWidget *widget)
{
  if (!widget) return nullptr;
  auto *c = (GtkStyleContext *) g_object_get_data (G_OBJECT (widget), "gtkqt-style-context");
  if (!c) {
    c = (GtkStyleContext *) g_object_new (gtk_style_context_get_type (), nullptr);
    c->widget = widget;
    g_object_set_data_full (G_OBJECT (widget), "gtkqt-style-context", c, [] (gpointer p) {
      auto *ctx = (GtkStyleContext *) p;
      ctx->widget = nullptr;
      g_object_unref (ctx);
    });
    /* the widget's style computed again: the context changed */
    g_signal_connect_object (widget, "style-updated", G_CALLBACK (+[] (GtkStyleContext *ctx) {
      g_signal_emit_by_name (ctx, "changed");
    }), c, G_CONNECT_SWAPPED);
  }
  return c;
}
/* inside gtk_style_context_save (): the context's classes only, for
 * drawing; the Qt widget keeps its look */
void gtk_style_context_add_class (GtkStyleContext *c, const gchar *n)
{
  GtkWidget *w = gtkqt_ctx_widget (c);
  if (gtkqt_style_context_saved (c)) { QString cls = gtkqt_str (n); if (!w->priv->css_classes.contains (cls)) w->priv->css_classes.append (cls); }
  else gtk_widget_add_css_class (w, n);
}
void gtk_style_context_remove_class (GtkStyleContext *c, const gchar *n)
{
  GtkWidget *w = gtkqt_ctx_widget (c);
  if (gtkqt_style_context_saved (c)) w->priv->css_classes.removeAll (gtkqt_str (n));
  else gtk_widget_remove_css_class (w, n);
}
gboolean gtk_style_context_has_class (GtkStyleContext *c, const gchar *n) { return gtk_widget_has_css_class (gtkqt_ctx_widget (c), n); }

} /* extern "C" */

/* ======================================================================
 * GtkContainer / GtkBin
 * ====================================================================== */
enum { SIG_ADD, SIG_REMOVE, SIG_CHECK_RESIZE, N_CONTAINER_SIGNALS };
static guint container_signals[N_CONTAINER_SIGNALS];

G_DEFINE_TYPE (GtkContainer, gtk_container, GTK_TYPE_WIDGET)

void gtkqt_set_place (GtkContainerClass *klass, GtkQtPlaceFunc place, GtkQtPlaceFunc unplace)
{
  klass->gtkqt_place = (gpointer) place;
  klass->gtkqt_unplace = (gpointer) unplace;
  mark_own_type (klass);
}

/* Default placement: append to the container QWidget's layout. */
static void container_place_default (GtkContainer *c, GtkWidget *child)
{
  QWidget *pw = gtkqt_content (GTK_WIDGET (c));
  QWidget *cw = gtkqt_qw (child);
  if (!pw || !cw) return;
  if (!pw->layout ()) {
    auto *l = new QVBoxLayout (pw);
    l->setContentsMargins (c->border_width, c->border_width, c->border_width, c->border_width);
    l->setSpacing (0);
  }
  pw->layout ()->addWidget (cw);
}

static void container_unplace_default (GtkContainer *, GtkWidget *child)
{
  if (QWidget *cw = gtkqt_qw (child)) {
    if (QWidget *pw = cw->parentWidget ())
      if (pw->layout ()) pw->layout ()->removeWidget (cw);
    cw->hide ();
    cw->setParent (nullptr);
  }
}

/* GTK 2's public children fields: GtkBox->children (GtkBoxChild records
 * with the packing) and GtkMenuShell->children, from the container's list */
/* Bring a public child list in line with the widget's children, keeping
 * the nodes of children that stay: programs walk these lists and keep
 * l->next while they destroy l->data, as GTK allows */
static void sync_child_list (GList **list, GList *children, bool box)
{
  auto widget_of = [box] (GList *n) { return box ? ((GtkBoxChild *) n->data)->widget : (GtkWidget *) n->data; };
  QHash<GtkWidget *, GList *> nodes;
  for (GList *n = *list, *next; n; n = next) {
    next = n->next;
    GtkWidget *cw = widget_of (n);
    if (g_list_find (children, cw) && !nodes.contains (cw)) { nodes.insert (cw, n); continue; }
    if (box) g_free (n->data);
    *list = g_list_delete_link (*list, n);
  }
  GList *head = nullptr, *prev = nullptr;
  for (GList *l = children; l; l = l->next) {
    auto *cw = (GtkWidget *) l->data;
    GList *n = nodes.value (cw);
    if (!n) {
      n = g_list_alloc ();
      if (box) { auto *info = g_new0 (GtkBoxChild, 1); info->widget = cw; n->data = info; }
      else n->data = cw;
    }
    n->prev = prev;
    n->next = nullptr;
    if (prev) prev->next = n; else head = n;
    prev = n;
  }
  *list = head;
}

void gtkqt_sync_public_children (GtkWidget *w)
{
  if (GTK_IS_BOX (w)) {
    GtkBox *box = GTK_BOX (w);
    sync_child_list (&box->children, w->priv->children, true);
    for (GList *l = box->children; l; l = l->next) {
      auto *info = (GtkBoxChild *) l->data;
      GtkWidget *child = info->widget;
      info->padding = (guint16) child->priv->pack_padding;
      info->expand = child->priv->pack_expand != FALSE;
      info->fill = child->priv->pack_fill != FALSE;
      info->pack = child->priv->pack_type;
    }
    box->spacing = (gint16) gtk_box_get_spacing (box);
    box->homogeneous = gtk_box_get_homogeneous (box) != FALSE;
  } else if (GTK_IS_MENU_SHELL (w)) {
    sync_child_list (&GTK_MENU_SHELL (w)->children, w->priv->children, false);
  }
}

/* "hierarchy-changed": the window a widget is in (if any) changed; told
 * to the widget and everything inside it */
static GtkWidget *anchored_toplevel (GtkWidget *w)
{
  GtkWidget *t = gtk_widget_get_toplevel (w);
  return t && GTK_IS_WINDOW (t) ? t : nullptr;
}
static void hierarchy_changed (GtkWidget *w, GtkWidget *previous)
{
  g_object_ref (w);
  if (!previous) style_updated_first (w);   /* now in a window: it has a style */
  /* the theme's boxes depend on the ancestors: sizes are asked again */
  if (QWidget *qw = qobject_cast<QWidget *> (w->priv ? w->priv->obj.data () : nullptr)) {
    qw->updateGeometry ();
    QEvent sizes ((QEvent::Type) GTKQT_EVENT_SIZES_CHANGED);   /* size groups measure again */
    QCoreApplication::sendEvent (qw, &sizes);
  }
  g_signal_emit_by_name (w, "hierarchy-changed", previous);
  for (GList *l = w->priv ? w->priv->children : nullptr; l; l = l->next) hierarchy_changed ((GtkWidget *) l->data, previous);
  g_object_unref (w);
}
static void parent_changed (GtkWidget *child, GtkWidget *old_parent, GtkWidget *old_toplevel)
{
  g_signal_emit_by_name (child, "parent-set", old_parent);
  GtkWidget *now = anchored_toplevel (child);
  if (now != old_toplevel) hierarchy_changed (child, old_toplevel);
}

void gtkqt_container_adopt (GtkContainer *container, GtkWidget *child)
{
  GtkWidget *cw = GTK_WIDGET (container);
  g_object_ref_sink (child);
  GtkWidget *old_top = anchored_toplevel (child);
  child->parent = cw;
  cw->priv->children = g_list_append (cw->priv->children, child);
  if (GTK_IS_BIN (container)) GTK_BIN (container)->child = child;
  auto place = (GtkQtPlaceFunc) GTK_CONTAINER_GET_CLASS (container)->gtkqt_place;
  if (place) place (container, child);
  gtkqt_sync_visible (child);
  gtkqt_sync_public_children (cw);
  g_object_notify (G_OBJECT (child), "parent");
  parent_changed (child, nullptr, old_top);
  if (gtkqt_builder_accels_waiting) gtkqt_builder_accels_retry ();
}

void gtkqt_container_release (GtkContainer *container, GtkWidget *child)
{
  GtkWidget *cw = GTK_WIDGET (container);
  if (!g_list_find (cw->priv->children, child)) return;
  auto unplace = (GtkQtPlaceFunc) GTK_CONTAINER_GET_CLASS (container)->gtkqt_unplace;
  if (unplace) unplace (container, child);
  cw->priv->children = g_list_remove (cw->priv->children, child);
  if (GTK_IS_BIN (container) && GTK_BIN (container)->child == child) GTK_BIN (container)->child = nullptr;
  GtkWidget *old_top = anchored_toplevel (child);
  child->parent = nullptr;
  gtkqt_sync_public_children (cw);
  if (child->priv && !child->priv->destroyed) parent_changed (child, cw, old_top);
  g_object_unref (child);
}

static void container_real_add (GtkContainer *container, GtkWidget *child)
{
  gtkqt_container_adopt (container, child);
}

static void container_real_remove (GtkContainer *container, GtkWidget *child)
{
  gtkqt_container_release (container, child);
}

static void container_real_forall (GtkContainer *container, gboolean, GtkCallback cb, gpointer data)
{
  GList *copy = g_list_copy (GTK_WIDGET (container)->priv->children);
  for (GList *l = copy; l; l = l->next) cb ((GtkWidget *) l->data, data);
  g_list_free (copy);
}

static void container_destroy (GtkWidget *w)
{
  /* GTK semantics: destroying a container destroys its children. */
  GList *copy = g_list_copy (w->priv->children);
  for (GList *l = copy; l; l = l->next) gtk_widget_destroy ((GtkWidget *) l->data);
  g_list_free (copy);
  GTK_WIDGET_CLASS (gtk_container_parent_class)->destroy (w);
}

static void gtk_container_init (GtkContainer *) {}

static void gtk_container_class_init (GtkContainerClass *klass)
{
  GTK_WIDGET_CLASS (klass)->destroy = container_destroy;
  klass->add = container_real_add;
  klass->remove = container_real_remove;
  klass->forall = container_real_forall;
  gtkqt_set_place (klass, container_place_default, container_unplace_default);
  GType t = G_TYPE_FROM_CLASS (klass);
  gtkqt_prop (klass, g_param_spec_int ("resize-mode", nullptr, nullptr, GTK_RESIZE_PARENT, GTK_RESIZE_IMMEDIATE, GTK_RESIZE_PARENT,
                                       G_PARAM_READWRITE),
              [] (GObject *o, const GValue *v) { gtk_container_set_resize_mode (GTK_CONTAINER (o), g_value_get_int (v)); },
              [] (GObject *o, GValue *v) { g_value_set_int (v, gtk_container_get_resize_mode (GTK_CONTAINER (o))); });
  container_signals[SIG_ADD] = g_signal_new ("add", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkContainerClass, add),
                                             nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_WIDGET);
  container_signals[SIG_REMOVE] = g_signal_new ("remove", t, G_SIGNAL_RUN_FIRST, G_STRUCT_OFFSET (GtkContainerClass, remove),
                                                nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GTK_TYPE_WIDGET);
  /* emitted on the toplevel once size requests below it changed */
  container_signals[SIG_CHECK_RESIZE] = g_signal_new ("check-resize", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  gtkqt_prop (klass, g_param_spec_uint ("border-width", nullptr, nullptr, 0, 65535, 0, RW),
              [] (GObject *o, const GValue *v) { gtk_container_set_border_width (GTK_CONTAINER (o), g_value_get_uint (v)); },
              [] (GObject *o, GValue *v) { g_value_set_uint (v, GTK_CONTAINER (o)->border_width); });
  gtkqt_prop (klass, g_param_spec_object ("child", nullptr, nullptr, GTK_TYPE_WIDGET, RW),
              [] (GObject *o, const GValue *v) {
                if (GtkWidget *c = (GtkWidget *) g_value_get_object (v)) gtk_container_add (GTK_CONTAINER (o), c);
              },
              [] (GObject *o, GValue *v) { g_value_set_object (v, gtk_widget_get_first_child (GTK_WIDGET (o))); });
}

G_DEFINE_TYPE (GtkBin, gtk_bin, GTK_TYPE_CONTAINER)

void gtkqt_bin_place_simple (GtkContainer *c, GtkWidget *child) { container_place_default (c, child); }
void gtkqt_bin_unplace_simple (GtkContainer *c, GtkWidget *child) { container_unplace_default (c, child); }

static void bin_add (GtkContainer *container, GtkWidget *child)
{
  if (GTK_BIN (container)->child) {
    g_warning ("Attempting to add a widget with type %s to a %s, but as a GtkBin subclass a %s can only contain "
               "one widget at a time; it already contains a widget of type %s",
               G_OBJECT_TYPE_NAME (child), G_OBJECT_TYPE_NAME (container), G_OBJECT_TYPE_NAME (container),
               G_OBJECT_TYPE_NAME (GTK_BIN (container)->child));
    return;
  }
  GTK_CONTAINER_CLASS (gtk_bin_parent_class)->add (container, child);
}

/* GTK: a bin has no window; GtkWindow, GtkEventBox, GtkViewport ... make theirs */
static void gtk_bin_init (GtkBin *b) { gtk_widget_set_has_window (GTK_WIDGET (b), FALSE); }
static void gtk_bin_class_init (GtkBinClass *klass) { GTK_CONTAINER_CLASS (klass)->add = bin_add; }

extern "C" {

void gtk_container_add (GtkContainer *container, GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_CONTAINER (container));
  g_return_if_fail (GTK_IS_WIDGET (widget));
  if (widget->parent) {
    g_warning ("Attempting to add a widget with type %s to a container of type %s, but the widget is already "
               "inside a container of type %s", G_OBJECT_TYPE_NAME (widget), G_OBJECT_TYPE_NAME (container),
               G_OBJECT_TYPE_NAME (widget->parent));
    return;
  }
  /* a program's add calls gtk_widget_set_parent (GTK 3): that adopts it */
  gpointer outer = g_object_get_data (G_OBJECT (container), "gtkqt-adding");
  g_object_set_data (G_OBJECT (container), "gtkqt-adding", widget);
  g_signal_emit (container, container_signals[SIG_ADD], 0, widget);
  g_object_set_data (G_OBJECT (container), "gtkqt-adding", outer);
}

void gtk_container_remove (GtkContainer *container, GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_CONTAINER (container));
  g_return_if_fail (GTK_IS_WIDGET (widget));
  if (widget->parent != GTK_WIDGET (container)) return;
  g_object_ref (widget);
  gpointer outer = g_object_get_data (G_OBJECT (container), "gtkqt-removing");
  g_object_set_data (G_OBJECT (container), "gtkqt-removing", widget);
  g_signal_emit (container, container_signals[SIG_REMOVE], 0, widget);
  g_object_set_data (G_OBJECT (container), "gtkqt-removing", outer);
  g_object_unref (widget);
}

void gtk_container_set_border_width (GtkContainer *container, guint border_width)
{
  container->border_width = border_width;
  apply_margins (GTK_WIDGET (container));
}

guint gtk_container_get_border_width (GtkContainer *container) { return container->border_width; }
void gtk_container_border_width (GtkContainer *container, guint border_width) { gtk_container_set_border_width (container, border_width); }

GList *gtk_container_get_children (GtkContainer *container)
{
  return g_list_copy (GTK_WIDGET (container)->priv->children);
}

void gtk_container_foreach (GtkContainer *container, GtkCallback callback, gpointer data)
{
  GTK_CONTAINER_GET_CLASS (container)->forall (container, FALSE, callback, data);
}

void gtk_container_forall (GtkContainer *container, GtkCallback callback, gpointer data)
{
  GTK_CONTAINER_GET_CLASS (container)->forall (container, TRUE, callback, data);
}

void gtk_container_set_focus_child (GtkContainer *, GtkWidget *child) { if (child) gtk_widget_grab_focus (child); }

/* the order Tab moves the focus in among the container's widgets */
static void focus_chain_free (gpointer p) { g_list_free ((GList *) p); }
void gtk_container_set_focus_chain (GtkContainer *container, GList *focusable_widgets)
{
  g_return_if_fail (GTK_IS_CONTAINER (container));
  GList *chain = g_list_copy (focusable_widgets);
  g_object_set_data_full (G_OBJECT (container), "gtk-container-focus-chain", chain, focus_chain_free);
  QWidget *prev = nullptr;
  for (GList *l = chain; l; l = l->next) {
    QWidget *q = GTK_IS_WIDGET (l->data) ? gtkqt_qw ((GtkWidget *) l->data) : nullptr;
    if (!q) continue;
    if (prev && prev->window () == q->window ()) QWidget::setTabOrder (prev, q);
    prev = q;
  }
}

gboolean gtk_container_get_focus_chain (GtkContainer *container, GList **focusable_widgets)
{
  g_return_val_if_fail (GTK_IS_CONTAINER (container), FALSE);
  auto *chain = (GList *) g_object_get_data (G_OBJECT (container), "gtk-container-focus-chain");
  if (focusable_widgets) *focusable_widgets = g_list_copy (chain);
  return chain != nullptr;
}

void gtk_container_unset_focus_chain (GtkContainer *container)
{
  g_return_if_fail (GTK_IS_CONTAINER (container));
  g_object_set_data (G_OBJECT (container), "gtk-container-focus-chain", nullptr);
}

/* GTK 2 containers pass an expose on to their windowless children; each
 * of ours is a Qt widget that Qt paints by itself, so there is nothing to
 * pass on */
void gtk_container_propagate_expose (GtkContainer *container, GtkWidget *child, GdkEventExpose *event)
{
  g_return_if_fail (GTK_IS_CONTAINER (container) && GTK_IS_WIDGET (child) && event);
}

/* ---------- child properties ----------
 * Those a container class installs (gtk_container_class_install_child_property)
 * live in GTK's pool keyed by the class and go through its
 * set_child_property / get_child_property; our own containers' common ones
 * (boxes, tables, grids, notebooks, paneds) are kept on the child. */
static GParamSpecPool *child_pool ()
{
  static GParamSpecPool *pool = g_param_spec_pool_new (TRUE);
  return pool;
}
static GParamSpec *child_pspec (GtkContainer *container, const gchar *name)
{
  return name ? g_param_spec_pool_lookup (child_pool (), name, G_OBJECT_TYPE (container), TRUE) : nullptr;
}

/* child-notify, held back while the child's notifications are frozen */
struct ChildNotifyQueue { int freeze = 0; QList<GParamSpec *> pending; };
static ChildNotifyQueue *child_queue (GtkWidget *w, bool create)
{
  auto *q = static_cast<ChildNotifyQueue *> (g_object_get_data (G_OBJECT (w), "gtkqt-child-notify"));
  if (!q && create) {
    q = new ChildNotifyQueue;
    g_object_set_data_full (G_OBJECT (w), "gtkqt-child-notify", q, [] (gpointer d) { delete static_cast<ChildNotifyQueue *> (d); });
  }
  return q;
}
static void child_notify_pspec (GtkWidget *child, GParamSpec *pspec)
{
  if (ChildNotifyQueue *q = child_queue (child, false); q && q->freeze > 0) {
    if (!q->pending.contains (pspec)) q->pending << pspec;
    return;
  }
  static guint sig = g_signal_lookup ("child-notify", GTK_TYPE_WIDGET);
  g_signal_emit (child, sig, g_quark_from_string (pspec->name), pspec);
}

static void program_child_set (GtkContainer *container, GtkWidget *child, GParamSpec *pspec, const GValue *value)
{
  auto *klass = static_cast<GtkContainerClass *> (g_type_class_peek (pspec->owner_type));
  if (!(pspec->flags & G_PARAM_WRITABLE) || !klass || !klass->set_child_property) {
    g_warning ("child property '%s' of container class '%s' is not writable", pspec->name, G_OBJECT_TYPE_NAME (container));
    return;
  }
  GValue tmp = G_VALUE_INIT;
  g_value_init (&tmp, G_PARAM_SPEC_VALUE_TYPE (pspec));
  if (!g_value_transform (value, &tmp)) {
    g_warning ("unable to set child property '%s' of type '%s' from value of type '%s'", pspec->name,
               g_type_name (pspec->value_type), G_VALUE_TYPE_NAME (value));
  } else {
    g_param_value_validate (pspec, &tmp);
    klass->set_child_property (container, child, pspec->param_id, &tmp, pspec);
    child_notify_pspec (child, pspec);
  }
  g_value_unset (&tmp);
}
static void program_child_get (GtkContainer *container, GtkWidget *child, GParamSpec *pspec, GValue *value)
{
  auto *klass = static_cast<GtkContainerClass *> (g_type_class_peek (pspec->owner_type));
  if (klass && klass->get_child_property) klass->get_child_property (container, child, pspec->param_id, value, pspec);
}

typedef QList<QPair<GParamSpec *, GValue>> ChildDeferred;

static void child_set_valist (GtkContainer *container, GtkWidget *child, const gchar *name, va_list ap, ChildDeferred *defer = nullptr)
{
  GtkWidgetPrivate *p = child->priv;
  while (name) {
    if (GParamSpec *pspec = child_pspec (container, name)) {
      GValue v = G_VALUE_INIT;
      gchar *err = nullptr;
      G_VALUE_COLLECT_INIT (&v, G_PARAM_SPEC_VALUE_TYPE (pspec), ap, 0, &err);
      if (err) {
        g_warning ("gtk_container_child_set: %s", err);
        g_free (err);
        return;
      }
      if (defer) defer->append (qMakePair (pspec, v));
      else { program_child_set (container, child, pspec, &v); g_value_unset (&v); }
      name = va_arg (ap, const gchar *);
      continue;
    }
    QByteArray n = QByteArray (name).replace ('_', '-');
    if (n == "expand") p->pack_expand = va_arg (ap, gboolean);
    else if (n == "fill") p->pack_fill = va_arg (ap, gboolean);
    else if (n == "padding") p->pack_padding = va_arg (ap, guint);
    else if (n == "pack-type") p->pack_type = (GtkPackType) va_arg (ap, int);
    else if (n == "left-attach") p->grid_left = va_arg (ap, int);
    else if (n == "top-attach") p->grid_top = va_arg (ap, int);
    else if (n == "width") p->grid_width = va_arg (ap, int);
    else if (n == "height") p->grid_height = va_arg (ap, int);
    else if (n == "position") (void) va_arg (ap, int);
    else if (n == "tab-label") p->tab_label = gtkqt_str (va_arg (ap, const gchar *));
    else if (n == "title") p->tab_label = gtkqt_str (va_arg (ap, const gchar *));
    else if (n == "name") p->stack_name = gtkqt_str (va_arg (ap, const gchar *));
    else if (n == "tab-expand") {
      g_object_set_data (G_OBJECT (child), "gtkqt-tab-expand", GINT_TO_POINTER (va_arg (ap, gboolean) ? 1 : 0));
      if (QWidget *cq = gtkqt_qw (GTK_WIDGET (container))) cq->updateGeometry ();
    } else if (n == "resize" || n == "shrink" || n == "tab-fill" || n == "reorderable")
      (void) va_arg (ap, gboolean);
    else {
      g_warning ("gtk_container_child_set: unsupported child property '%s'", name);
      return;
    }
    name = va_arg (ap, const gchar *);
  }
  (void) container;
}

void gtk_container_child_get_valist (GtkContainer *container, GtkWidget *child, const gchar *name, va_list ap)
{
  GtkWidgetPrivate *p = child->priv;
  while (name) {
    if (GParamSpec *pspec = child_pspec (container, name)) {
      GValue v = G_VALUE_INIT;
      g_value_init (&v, G_PARAM_SPEC_VALUE_TYPE (pspec));
      program_child_get (container, child, pspec, &v);
      gchar *err = nullptr;
      G_VALUE_LCOPY (&v, ap, 0, &err);
      g_value_unset (&v);
      if (err) { g_warning ("gtk_container_child_get: %s", err); g_free (err); return; }
      name = va_arg (ap, const gchar *);
      continue;
    }
    QByteArray n = QByteArray (name).replace ('_', '-');
    gpointer out = va_arg (ap, gpointer);
    if (n == "expand") *(gboolean *) out = p->pack_expand;
    else if (n == "fill") *(gboolean *) out = p->pack_fill;
    else if (n == "padding") *(guint *) out = p->pack_padding;
    else if (n == "pack-type") *(gint *) out = p->pack_type;
    else if (n == "left-attach") *(gint *) out = p->grid_left;
    else if (n == "top-attach") *(gint *) out = p->grid_top;
    else if (n == "width") *(gint *) out = p->grid_width;
    else if (n == "height") *(gint *) out = p->grid_height;
    else if (n == "position") *(gint *) out = g_list_index (GTK_WIDGET (container)->priv->children, child);
    else if (n == "tab-label" || n == "title")
      *(gchar **) out = p->tab_label.isNull () ? nullptr : g_strdup (p->tab_label.toUtf8 ().constData ());
    else if (n == "name") *(gchar **) out = p->stack_name.isNull () ? nullptr : g_strdup (p->stack_name.toUtf8 ().constData ());
    else if (n == "tab-expand") *(gboolean *) out = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (child), "gtkqt-tab-expand"));
    else if (n == "resize" || n == "shrink" || n == "tab-fill" || n == "reorderable") *(gboolean *) out = TRUE;
    else {
      g_warning ("gtk_container_child_get: unsupported child property '%s'", name);
      return;
    }
    name = va_arg (ap, const gchar *);
  }
}

/* our containers place a child by its packing, so those come first; a
 * class's own child properties need the child added */
void gtk_container_add_with_properties (GtkContainer *container, GtkWidget *widget, const gchar *first_prop_name, ...)
{
  va_list ap, again;
  va_start (ap, first_prop_name);
  va_copy (again, ap);
  ChildDeferred later, ignore;
  gtk_widget_freeze_child_notify (widget);
  child_set_valist (container, widget, first_prop_name, ap, &later);
  va_end (ap);
  gtk_container_add (container, widget);
  /* a box's add packs with its defaults: ours once more, then the class's */
  child_set_valist (container, widget, first_prop_name, again, &ignore);
  va_end (again);
  for (auto &pv : ignore) g_value_unset (&pv.second);
  for (auto &pv : later) { program_child_set (container, widget, pv.first, &pv.second); g_value_unset (&pv.second); }
  gtkqt_box_relayout (GTK_WIDGET (container));
  gtk_widget_thaw_child_notify (widget);
}

void gtk_container_child_set (GtkContainer *container, GtkWidget *child, const gchar *first_prop_name, ...)
{
  va_list ap;
  va_start (ap, first_prop_name);
  gtk_widget_freeze_child_notify (child);
  child_set_valist (container, child, first_prop_name, ap);
  gtk_widget_thaw_child_notify (child);
  va_end (ap);
  gtkqt_box_relayout (GTK_WIDGET (container));
}

void gtk_container_child_set_valist (GtkContainer *container, GtkWidget *child, const gchar *first_prop_name, va_list ap)
{
  va_list copy;
  va_copy (copy, ap);
  child_set_valist (container, child, first_prop_name, copy);
  va_end (copy);
  gtkqt_box_relayout (GTK_WIDGET (container));
}

static void child_set_one (GtkContainer *c, GtkWidget *w, const gchar *name, ...)
{
  va_list ap;
  va_start (ap, name);
  child_set_valist (c, w, name, ap);
  va_end (ap);
}
static void child_get_one (GtkContainer *c, GtkWidget *w, const gchar *name, ...)
{
  va_list ap;
  va_start (ap, name);
  gtk_container_child_get_valist (c, w, name, ap);
  va_end (ap);
}

void gtk_container_child_set_property (GtkContainer *container, GtkWidget *child, const gchar *property_name, const GValue *value)
{
  g_return_if_fail (GTK_IS_CONTAINER (container) && GTK_IS_WIDGET (child) && property_name && G_IS_VALUE (value));
  if (GParamSpec *pspec = child_pspec (container, property_name)) {
    program_child_set (container, child, pspec, value);
    return;
  }
  /* ours, by the value's type */
  switch (G_TYPE_FUNDAMENTAL (G_VALUE_TYPE (value))) {
  case G_TYPE_BOOLEAN: child_set_one (container, child, property_name, g_value_get_boolean (value), nullptr); break;
  case G_TYPE_INT: child_set_one (container, child, property_name, g_value_get_int (value), nullptr); break;
  case G_TYPE_UINT: child_set_one (container, child, property_name, g_value_get_uint (value), nullptr); break;
  case G_TYPE_ENUM: child_set_one (container, child, property_name, g_value_get_enum (value), nullptr); break;
  case G_TYPE_STRING: child_set_one (container, child, property_name, g_value_get_string (value), nullptr); break;
  default: g_warning ("gtk_container_child_set_property: unsupported child property '%s'", property_name); return;
  }
  gtkqt_box_relayout (GTK_WIDGET (container));
}

void gtk_container_child_get_property (GtkContainer *container, GtkWidget *child, const gchar *property_name, GValue *value)
{
  g_return_if_fail (GTK_IS_CONTAINER (container) && GTK_IS_WIDGET (child) && property_name && G_IS_VALUE (value));
  if (GParamSpec *pspec = child_pspec (container, property_name)) {
    if (G_VALUE_TYPE (value) == G_PARAM_SPEC_VALUE_TYPE (pspec)) { g_value_reset (value); program_child_get (container, child, pspec, value); return; }
    GValue tmp = G_VALUE_INIT;
    g_value_init (&tmp, G_PARAM_SPEC_VALUE_TYPE (pspec));
    program_child_get (container, child, pspec, &tmp);
    g_value_transform (&tmp, value);
    g_value_unset (&tmp);
    return;
  }
  switch (G_TYPE_FUNDAMENTAL (G_VALUE_TYPE (value))) {
  case G_TYPE_BOOLEAN: { gboolean b = FALSE; child_get_one (container, child, property_name, &b, nullptr); g_value_set_boolean (value, b); break; }
  case G_TYPE_INT: { gint i = 0; child_get_one (container, child, property_name, &i, nullptr); g_value_set_int (value, i); break; }
  case G_TYPE_UINT: { guint u = 0; child_get_one (container, child, property_name, &u, nullptr); g_value_set_uint (value, u); break; }
  case G_TYPE_ENUM: { gint e = 0; child_get_one (container, child, property_name, &e, nullptr); g_value_set_enum (value, e); break; }
  case G_TYPE_STRING: { gchar *str = nullptr; child_get_one (container, child, property_name, &str, nullptr); g_value_take_string (value, str); break; }
  default: g_warning ("gtk_container_child_get_property: unsupported child property '%s'", property_name);
  }
}

void gtk_container_class_install_child_property (GtkContainerClass *cclass, guint property_id, GParamSpec *pspec)
{
  g_return_if_fail (G_IS_PARAM_SPEC (pspec) && property_id > 0);
  GType owner = G_OBJECT_CLASS_TYPE (cclass);
  if (g_param_spec_pool_lookup (child_pool (), pspec->name, owner, FALSE)) {
    g_warning ("class '%s' already contains a child property named '%s'", g_type_name (owner), pspec->name);
    return;
  }
  g_param_spec_ref_sink (pspec);
  pspec->param_id = property_id;
  g_param_spec_pool_insert (child_pool (), pspec, owner);
}

GParamSpec *gtk_container_class_find_child_property (GObjectClass *cclass, const gchar *property_name)
{
  return g_param_spec_pool_lookup (child_pool (), property_name, G_OBJECT_CLASS_TYPE (cclass), TRUE);
}

GParamSpec **gtk_container_class_list_child_properties (GObjectClass *cclass, guint *n_properties)
{
  guint n = 0;
  GParamSpec **list = g_param_spec_pool_list (child_pool (), G_OBJECT_CLASS_TYPE (cclass), &n);
  if (n_properties) *n_properties = n;
  return list;
}

void gtk_widget_child_notify (GtkWidget *widget, const gchar *child_property)
{
  g_return_if_fail (GTK_IS_WIDGET (widget) && child_property);
  if (!widget->parent || !GTK_IS_CONTAINER (widget->parent)) return;
  if (GParamSpec *pspec = child_pspec (GTK_CONTAINER (widget->parent), child_property)) child_notify_pspec (widget, pspec);
}
void gtk_container_child_notify (GtkContainer *container, GtkWidget *child, const gchar *child_property)
{
  (void) container;
  gtk_widget_child_notify (child, child_property);
}
void gtk_widget_freeze_child_notify (GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  child_queue (widget, true)->freeze++;
}
void gtk_widget_thaw_child_notify (GtkWidget *widget)
{
  g_return_if_fail (GTK_IS_WIDGET (widget));
  ChildNotifyQueue *q = child_queue (widget, false);
  if (!q || q->freeze == 0) return;
  if (--q->freeze > 0) return;
  QList<GParamSpec *> pending;
  pending.swap (q->pending);
  g_object_ref (widget);
  for (GParamSpec *pspec : pending) child_notify_pspec (widget, pspec);
  g_object_unref (widget);
}

void gtk_container_resize_children (GtkContainer *) {}
void gtk_container_check_resize (GtkContainer *container)
{
  if (container) g_signal_emit (container, container_signals[SIG_CHECK_RESIZE], 0);
}

} /* extern "C" */

/* GTK resizes in an idle after size requests change and emits
   "check-resize" on the toplevel then; one emission for many requests */
void gtkqt_queue_check_resize (GtkWidget *w)
{
  GtkWidget *top = w ? gtk_widget_get_toplevel (w) : nullptr;
  if (!top || !GTK_IS_CONTAINER (top) || top->priv->destroyed) return;
  if (g_object_get_data (G_OBJECT (top), "gtkqt-check-resize")) return;
  g_object_set_data (G_OBJECT (top), "gtkqt-check-resize", GINT_TO_POINTER (1));
  g_idle_add_full (G_PRIORITY_HIGH_IDLE + 10, [] (gpointer p) -> gboolean {
    auto *t = (GtkWidget *) p;
    g_object_set_data (G_OBJECT (t), "gtkqt-check-resize", nullptr);
    if (!t->priv->destroyed) gtk_container_check_resize (GTK_CONTAINER (t));
    return G_SOURCE_REMOVE;
  }, g_object_ref (top), g_object_unref);
}

extern "C" {
GtkWidget *gtk_bin_get_child (GtkBin *bin) { return bin->child; }

} /* extern "C" */

/* ATK: the accessible object is the widget; names go to Qt's accessibility */
extern "C" {
AtkObject *gtk_widget_get_accessible (GtkWidget *widget) { return reinterpret_cast<AtkObject *> (widget); }

/* objects that are not widgets are real ATK objects (programs linked with
 * libatk through gail.pc): those calls go on to libatk */
static void *real_atk (const char *name) { return dlsym (RTLD_NEXT, name); }
static bool is_widget (gpointer a) { return a && G_TYPE_CHECK_INSTANCE_TYPE (a, gtk_widget_get_type ()); }

static void atk_store (AtkObject *a, const char *key, const gchar *value, void (QWidget::*set) (const QString &))
{
  auto *w = reinterpret_cast<GtkWidget *> (a);
  g_object_set_data_full (G_OBJECT (w), key, g_strdup (value), g_free);
  if (QWidget *qw = gtkqt_qw (w)) (qw->*set) (QString::fromUtf8 (value ? value : ""));
}
void atk_object_set_name (AtkObject *a, const gchar *name)
{
  if (is_widget (a)) atk_store (a, "gtkqt-atk-name", name, &QWidget::setAccessibleName);
  else if (auto f = reinterpret_cast<void (*) (AtkObject *, const gchar *)> (real_atk ("atk_object_set_name"))) f (a, name);
}
void atk_object_set_description (AtkObject *a, const gchar *d)
{
  if (is_widget (a)) atk_store (a, "gtkqt-atk-description", d, &QWidget::setAccessibleDescription);
  else if (auto f = reinterpret_cast<void (*) (AtkObject *, const gchar *)> (real_atk ("atk_object_set_description"))) f (a, d);
}
const gchar *atk_object_get_name (AtkObject *a)
{
  if (is_widget (a)) return (const gchar *) g_object_get_data (G_OBJECT (a), "gtkqt-atk-name");
  auto f = a ? reinterpret_cast<const gchar *(*) (AtkObject *)> (real_atk ("atk_object_get_name")) : nullptr;
  return f ? f (a) : nullptr;
}
const gchar *atk_object_get_description (AtkObject *a)
{
  if (is_widget (a)) return (const gchar *) g_object_get_data (G_OBJECT (a), "gtkqt-atk-description");
  auto f = a ? reinterpret_cast<const gchar *(*) (AtkObject *)> (real_atk ("atk_object_get_description")) : nullptr;
  return f ? f (a) : nullptr;
}
/* the actions (click, press ...) are Qt's to offer for widgets */
gint atk_action_get_n_actions (AtkAction *a)
{
  auto f = a && !is_widget (a) ? reinterpret_cast<gint (*) (AtkAction *)> (real_atk ("atk_action_get_n_actions")) : nullptr;
  return f ? f (a) : 0;
}
const gchar *atk_action_get_name (AtkAction *a, gint i)
{
  auto f = a && !is_widget (a) ? reinterpret_cast<const gchar *(*) (AtkAction *, gint)> (real_atk ("atk_action_get_name")) : nullptr;
  return f ? f (a, i) : nullptr;
}
const gchar *atk_action_get_description (AtkAction *a, gint i)
{
  auto f = a && !is_widget (a) ? reinterpret_cast<const gchar *(*) (AtkAction *, gint)> (real_atk ("atk_action_get_description")) : nullptr;
  return f ? f (a, i) : nullptr;
}
gboolean atk_action_set_description (AtkAction *a, gint i, const gchar *d)
{
  auto f = a && !is_widget (a) ? reinterpret_cast<gboolean (*) (AtkAction *, gint, const gchar *)> (real_atk ("atk_action_set_description")) : nullptr;
  return f ? f (a, i, d) : FALSE;
}
}

/* ======================================================================
 * Key snoopers (GTK 2): called with every key event before accelerators
 * and the focus widget. Presses are offered at Qt's ShortcutOverride stage
 * (before shortcuts); a snooper returning TRUE eats the key.
 * ====================================================================== */
namespace {
struct Snooper { guint id; GtkKeySnoopFunc func; gpointer data; };
QList<Snooper> s_snoopers;
guint s_snooper_next = 1;

class SnoopFilter : public QObject {
public:
  bool swallow_next_press = false;
  bool eventFilter (QObject *o, QEvent *e) override
  {
    QEvent::Type t = e->type ();
    if (t != QEvent::ShortcutOverride && t != QEvent::KeyPress && t != QEvent::KeyRelease) return false;
    auto *qw = qobject_cast<QWidget *> (o);
    /* the event passes every parent on its way up: snoop where it starts */
    QWidget *focus = QApplication::focusWidget ();
    if (!qw || (focus ? focus != qw : !qw->isWindow ())) return false;
    if (t == QEvent::KeyPress) {
      bool eat = swallow_next_press;
      swallow_next_press = false;
      return eat;
    }
    if (s_snoopers.isEmpty ()) return false;
    GtkWidget *w = nullptr;
    for (QObject *p = qw; p && !w; p = p->parent ()) w = gtkqt_from_qobject (p);
    if (!w) return false;
    auto *ke = static_cast<QKeyEvent *> (e);
    QByteArray txt = ke->text ().toUtf8 ();
    GdkEventKey ev = {};
    ev.type = t == QEvent::KeyRelease ? GDK_KEY_RELEASE : GDK_KEY_PRESS;
    ev.window = w->window;
    ev.time = ke->timestamp ();
    ev.state = gtkqt_qt_mods_to_gdk (ke->modifiers (), Qt::NoButton);
    ev.keyval = gtkqt_qt_key_to_keyval (ke->key (), ke->text (), ke->modifiers ());
    ev.hardware_keycode = (guint16) ke->nativeScanCode ();
    ev.string = txt.data ();
    ev.length = txt.size ();
    GtkQtEmitGuard guard;
    GtkWidget *grab = gtk_widget_get_toplevel (w);
    g_object_ref (grab);
    bool eaten = false;
    for (const Snooper &s : QList<Snooper> (s_snoopers))
      if (s.func (grab, &ev, s.data)) { eaten = true; break; }
    g_object_unref (grab);
    if (!eaten) return false;
    if (t == QEvent::ShortcutOverride) {
      e->accept ();               /* no shortcut ... */
      swallow_next_press = true;  /* ... and no key press */
    }
    return true;
  }
};
SnoopFilter *s_snoop_filter;
}

extern "C" {
guint gtk_key_snooper_install (GtkKeySnoopFunc snooper, gpointer func_data)
{
  gtkqt_ensure_app ();
  if (!s_snoop_filter) {
    s_snoop_filter = new SnoopFilter;
    s_snoop_filter->setParent (qApp);
    qApp->installEventFilter (s_snoop_filter);
  }
  s_snoopers << Snooper { s_snooper_next, snooper, func_data };
  return s_snooper_next++;
}

void gtk_key_snooper_remove (guint id)
{
  for (int i = 0; i < s_snoopers.size (); i++)
    if (s_snoopers[i].id == id) { s_snoopers.removeAt (i); return; }
}

/* the name an object had in its builder file (GtkBuilder sets it) */
static void buildable_default_set_name (GtkBuildable *b, const gchar *name)
{
  g_object_set_data_full (G_OBJECT (b), "gtk-builder-name", g_strdup (name), g_free);
}
static const gchar *buildable_default_get_name (GtkBuildable *b) { return (const gchar *) g_object_get_data (G_OBJECT (b), "gtk-builder-name"); }
void gtk_buildable_set_name (GtkBuildable *b, const gchar *name)
{
  if (GTK_IS_BUILDABLE (b)) GTK_BUILDABLE_GET_IFACE (b)->set_name (b, name);
  else buildable_default_set_name (b, name);
}
const gchar *gtk_buildable_get_name (GtkBuildable *b)
{
  if (!b) return nullptr;
  return GTK_IS_BUILDABLE (b) ? GTK_BUILDABLE_GET_IFACE (b)->get_name (b) : buildable_default_get_name (b);
}
/* GtkWidget's own answers; the builder does its usual work when a class
 * keeps them */
static void buildable_default_add_child (GtkBuildable *, GtkBuilder *, GObject *, const gchar *) {}
static GObject *buildable_default_internal_child (GtkBuildable *, GtkBuilder *, const gchar *) { return nullptr; }
static void buildable_default_set_property (GtkBuildable *b, GtkBuilder *, const gchar *name, const GValue *value)
{
  g_object_set_property (G_OBJECT (b), name, value);
}
void gtk_buildable_add_child (GtkBuildable *b, GtkBuilder *builder, GObject *child, const gchar *type)
{
  if (GTK_IS_BUILDABLE (b)) GTK_BUILDABLE_GET_IFACE (b)->add_child (b, builder, child, type);
}
GObject *gtk_buildable_get_internal_child (GtkBuildable *b, GtkBuilder *builder, const gchar *childname)
{
  return GTK_IS_BUILDABLE (b) ? GTK_BUILDABLE_GET_IFACE (b)->get_internal_child (b, builder, childname) : nullptr;
}
void gtk_buildable_set_buildable_property (GtkBuildable *b, GtkBuilder *builder, const gchar *name, const GValue *value)
{
  if (GTK_IS_BUILDABLE (b)) GTK_BUILDABLE_GET_IFACE (b)->set_buildable_property (b, builder, name, value);
  else g_object_set_property (G_OBJECT (b), name, value);
}
/* does the object's class answer for itself? (else the builder knows the
 * library's containers) */
bool gtkqt_buildable_overrides (GObject *o, bool internal)
{
  if (!GTK_IS_BUILDABLE (o)) return false;
  GtkBuildableIface *i = GTK_BUILDABLE_GET_IFACE (o);
  return internal ? i->get_internal_child != buildable_default_internal_child : i->add_child != buildable_default_add_child;
}
} /* extern "C" */
G_DEFINE_INTERFACE (GtkBuildable, gtk_buildable, G_TYPE_OBJECT)
static void gtk_buildable_default_init (GtkBuildableIface *i)
{
  i->set_name = buildable_default_set_name;
  i->get_name = buildable_default_get_name;
  i->add_child = buildable_default_add_child;
  i->get_internal_child = buildable_default_internal_child;
  i->set_buildable_property = buildable_default_set_property;
}
extern "C" {

void gtk_widget_get_pointer (GtkWidget *widget, gint *x, gint *y)
{
  QWidget *qw = gtkqt_qw (widget);
  QPoint p = qw ? qw->mapFromGlobal (QCursor::pos ()) : QPoint (-1, -1);
  if (x) *x = p.x ();
  if (y) *y = p.y ();
}

void gtk_widget_get_child_requisition (GtkWidget *widget, GtkRequisition *req)
{
  gtk_widget_size_request (widget, req);
}
} /* extern "C" */

/* ======================================================================
 * GtkTooltip: widgets with has-tooltip ask "query-tooltip" what to show
 * ====================================================================== */
struct _GtkTooltip {
  GObject parent_instance;
  QString *text;
  bool markup;
  QRect *area;
  bool area_set;
  bool has_icon;
};
typedef struct { GObjectClass parent_class; } GtkTooltipClass;
G_DEFINE_TYPE (GtkTooltip, gtk_tooltip, G_TYPE_OBJECT)
static void gtk_tooltip_init (GtkTooltip *t) { t->text = new QString; t->area = new QRect; }
static void tooltip_finalize (GObject *o)
{
  auto *t = (GtkTooltip *) o;
  delete t->text;
  delete t->area;
  G_OBJECT_CLASS (gtk_tooltip_parent_class)->finalize (o);
}
static void gtk_tooltip_class_init (GtkTooltipClass *klass) { G_OBJECT_CLASS (klass)->finalize = tooltip_finalize; }

bool gtkqt_tooltip_event (GtkWidget *w, QWidget *at, QHelpEvent *he)
{
  if (!w->priv || !w->priv->has_tooltip) return false;
  QWidget *wq = gtkqt_qw (w);
  if (!wq) return false;
  QPoint pos = at == wq ? he->pos () : at->mapTo (wq, he->pos ());
  auto *tip = (GtkTooltip *) g_object_new (GTK_TYPE_TOOLTIP, nullptr);
  gboolean shown = FALSE;
  g_signal_emit_by_name (w, "query-tooltip", pos.x (), pos.y (), FALSE, tip, &shown);
  if (shown && !tip->text->isEmpty ()) {
    QString t = tip->markup ? gtkqt_markup_to_html (tip->text->toUtf8 ().constData ()) : *tip->text;
    QRect area = tip->area_set ? QRect (wq->mapTo (at, tip->area->topLeft ()), tip->area->size ()) : QRect ();
    QToolTip::showText (he->globalPos (), t, at, area);
  } else if (!shown && !wq->toolTip ().isEmpty ()) {
    QToolTip::showText (he->globalPos (), wq->toolTip (), at);
  } else {
    QToolTip::hideText ();
  }
  g_object_unref (tip);
  return true;
}

extern "C" {
void gtk_tooltip_set_text (GtkTooltip *t, const gchar *text) { *t->text = gtkqt_str (text); t->markup = false; }
void gtk_tooltip_set_markup (GtkTooltip *t, const gchar *markup) { *t->text = gtkqt_str (markup); t->markup = true; }
void gtk_tooltip_set_icon (GtkTooltip *t, GdkPixbuf *pixbuf) { t->has_icon = pixbuf != nullptr; }
void gtk_tooltip_set_icon_from_icon_name (GtkTooltip *t, const gchar *icon_name, GtkIconSize) { t->has_icon = icon_name != nullptr; }
void gtk_tooltip_set_icon_from_stock (GtkTooltip *t, const gchar *stock_id, GtkIconSize) { t->has_icon = stock_id != nullptr; }
/* a custom widget: its text, where it is a label */
void gtk_tooltip_set_custom (GtkTooltip *t, GtkWidget *custom)
{
  if (custom && GTK_IS_LABEL (custom)) { *t->text = gtkqt_str (gtk_label_get_label (GTK_LABEL (custom))); t->markup = gtk_label_get_use_markup (GTK_LABEL (custom)); }
}
void gtk_tooltip_set_tip_area (GtkTooltip *t, const GdkRectangle *rect)
{
  t->area_set = rect != nullptr;
  if (rect) *t->area = QRect (rect->x, rect->y, rect->width, rect->height);
}
void gtk_tooltip_trigger_tooltip_query (GdkDisplay *) {}
}

extern "C" {
GtkBorder *gtk_border_new (void) { return g_slice_new0 (GtkBorder); }
GtkBorder *gtk_border_copy (const GtkBorder *b) { return g_slice_dup (GtkBorder, b); }
void gtk_border_free (GtkBorder *b) { g_slice_free (GtkBorder, b); }
G_DEFINE_BOXED_TYPE (GtkBorder, gtk_border, gtk_border_copy, gtk_border_free)
}

/* ======================================================================
 * Style properties: per-class GParamSpecs with GTK's defaults. Qt draws
 * the widgets, so these only tell programs that size or draw things
 * themselves what GTK's theme would have said.
 * ====================================================================== */
static GParamSpecPool *style_pool ()
{
  static GParamSpecPool *pool;
  if (!pool) {
    pool = g_param_spec_pool_new (FALSE);
    auto add = [] (GType t, GParamSpec *ps) {
      g_param_spec_ref_sink (ps);
      ps->flags = (GParamFlags) (ps->flags | G_PARAM_READABLE);
      g_param_spec_pool_insert (pool, ps, t);
    };
    const GParamFlags R = G_PARAM_READABLE;
    GType W = gtk_widget_get_type ();
    add (W, g_param_spec_int ("focus-line-width", nullptr, nullptr, 0, G_MAXINT, 1, R));
    add (W, g_param_spec_int ("focus-padding", nullptr, nullptr, 0, G_MAXINT, 1, R));
    add (W, g_param_spec_boolean ("interior-focus", nullptr, nullptr, TRUE, R));
    add (W, g_param_spec_string ("focus-line-pattern", nullptr, nullptr, "\1\1", R));
    add (W, g_param_spec_float ("cursor-aspect-ratio", nullptr, nullptr, 0, 1, 0.04f, R));
    add (W, g_param_spec_boolean ("wide-separators", nullptr, nullptr, FALSE, R));
    add (W, g_param_spec_int ("separator-width", nullptr, nullptr, 0, G_MAXINT, 0, R));
    add (W, g_param_spec_int ("separator-height", nullptr, nullptr, 0, G_MAXINT, 0, R));
    add (W, g_param_spec_int ("scroll-arrow-hlength", nullptr, nullptr, 1, G_MAXINT, 16, R));
    add (W, g_param_spec_int ("scroll-arrow-vlength", nullptr, nullptr, 1, G_MAXINT, 16, R));
    add (W, g_param_spec_int ("text-handle-width", nullptr, nullptr, 1, G_MAXINT, 16, R));
    add (W, g_param_spec_int ("text-handle-height", nullptr, nullptr, 1, G_MAXINT, 20, R));
    add (W, g_param_spec_boxed ("cursor-color", nullptr, nullptr, gdk_color_get_type (), R));
    add (W, g_param_spec_boxed ("secondary-cursor-color", nullptr, nullptr, gdk_color_get_type (), R));
    GType TV = gtk_tree_view_get_type ();
    add (TV, g_param_spec_int ("horizontal-separator", nullptr, nullptr, 0, G_MAXINT, 4, R));
    add (TV, g_param_spec_int ("vertical-separator", nullptr, nullptr, 0, G_MAXINT, 4, R));
    add (TV, g_param_spec_int ("expander-size", nullptr, nullptr, 0, G_MAXINT, 14, R));
    add (TV, g_param_spec_boolean ("indent-expanders", nullptr, nullptr, TRUE, R));
    add (TV, g_param_spec_boolean ("allow-rules", nullptr, nullptr, TRUE, R));
    add (TV, g_param_spec_int ("grid-line-width", nullptr, nullptr, 0, G_MAXINT, 1, R));
    add (TV, g_param_spec_int ("tree-line-width", nullptr, nullptr, 0, G_MAXINT, 1, R));
    add (TV, g_param_spec_boxed ("even-row-color", nullptr, nullptr, gdk_color_get_type (), R));
    add (TV, g_param_spec_boxed ("odd-row-color", nullptr, nullptr, gdk_color_get_type (), R));
    GType B = gtk_button_get_type ();
    add (B, g_param_spec_int ("child-displacement-x", nullptr, nullptr, G_MININT, G_MAXINT, 0, R));
    add (B, g_param_spec_int ("child-displacement-y", nullptr, nullptr, G_MININT, G_MAXINT, 0, R));
    add (B, g_param_spec_boolean ("displace-focus", nullptr, nullptr, FALSE, R));
    add (B, g_param_spec_int ("image-spacing", nullptr, nullptr, 0, G_MAXINT, 2, R));
    add (B, g_param_spec_boxed ("default-border", nullptr, nullptr, gtk_border_get_type (), R));
    add (B, g_param_spec_boxed ("default-outside-border", nullptr, nullptr, gtk_border_get_type (), R));
    add (B, g_param_spec_boxed ("inner-border", nullptr, nullptr, gtk_border_get_type (), R));
    GType CB = gtk_check_button_get_type ();
    add (CB, g_param_spec_int ("indicator-size", nullptr, nullptr, 0, G_MAXINT, 16, R));
    add (CB, g_param_spec_int ("indicator-spacing", nullptr, nullptr, 0, G_MAXINT, 2, R));
    GType SW = gtk_scrolled_window_get_type ();
    add (SW, g_param_spec_int ("scrollbar-spacing", nullptr, nullptr, 0, G_MAXINT, 3, R));
    add (SW, g_param_spec_boolean ("scrollbars-within-bevel", nullptr, nullptr, FALSE, R));
    GType RG = gtk_range_get_type ();
    add (RG, g_param_spec_int ("slider-width", nullptr, nullptr, 0, G_MAXINT, 14, R));
    add (RG, g_param_spec_int ("trough-border", nullptr, nullptr, 0, G_MAXINT, 1, R));
    add (RG, g_param_spec_int ("stepper-size", nullptr, nullptr, 0, G_MAXINT, 14, R));
    add (RG, g_param_spec_int ("stepper-spacing", nullptr, nullptr, 0, G_MAXINT, 0, R));
    add (RG, g_param_spec_int ("arrow-displacement-x", nullptr, nullptr, G_MININT, G_MAXINT, 0, R));
    add (RG, g_param_spec_int ("arrow-displacement-y", nullptr, nullptr, G_MININT, G_MAXINT, 0, R));
    add (RG, g_param_spec_float ("arrow-scaling", nullptr, nullptr, 0, 1, 0.5f, R));
    add (gtk_scale_get_type (), g_param_spec_int ("slider-length", nullptr, nullptr, 0, G_MAXINT, 31, R));
    add (gtk_scale_get_type (), g_param_spec_int ("value-spacing", nullptr, nullptr, 0, G_MAXINT, 2, R));
    add (gtk_scrollbar_get_type (), g_param_spec_int ("min-slider-length", nullptr, nullptr, 0, G_MAXINT, 21, R));
    add (gtk_scrollbar_get_type (), g_param_spec_boolean ("fixed-slider-length", nullptr, nullptr, FALSE, R));
    add (gtk_scrollbar_get_type (), g_param_spec_boolean ("has-backward-stepper", nullptr, nullptr, TRUE, R));
    add (gtk_scrollbar_get_type (), g_param_spec_boolean ("has-forward-stepper", nullptr, nullptr, TRUE, R));
    add (gtk_scrollbar_get_type (), g_param_spec_boolean ("has-secondary-backward-stepper", nullptr, nullptr, FALSE, R));
    add (gtk_scrollbar_get_type (), g_param_spec_boolean ("has-secondary-forward-stepper", nullptr, nullptr, FALSE, R));
    add (gtk_paned_get_type (), g_param_spec_int ("handle-size", nullptr, nullptr, 0, G_MAXINT, 5, R));
    add (gtk_menu_get_type (), g_param_spec_int ("horizontal-padding", nullptr, nullptr, 0, G_MAXINT, 0, R));
    add (gtk_menu_get_type (), g_param_spec_int ("vertical-padding", nullptr, nullptr, 0, G_MAXINT, 1, R));
    add (gtk_menu_get_type (), g_param_spec_int ("horizontal-offset", nullptr, nullptr, G_MININT, G_MAXINT, -2, R));
    add (gtk_menu_get_type (), g_param_spec_int ("vertical-offset", nullptr, nullptr, G_MININT, G_MAXINT, 0, R));
    add (gtk_menu_item_get_type (), g_param_spec_int ("horizontal-padding", nullptr, nullptr, 0, G_MAXINT, 0, R));
    add (gtk_menu_item_get_type (), g_param_spec_int ("toggle-spacing", nullptr, nullptr, 0, G_MAXINT, 5, R));
    add (gtk_menu_item_get_type (), g_param_spec_int ("arrow-spacing", nullptr, nullptr, 0, G_MAXINT, 10, R));
    add (gtk_menu_item_get_type (), g_param_spec_float ("arrow-scaling", nullptr, nullptr, 0, 1, 0.8f, R));
    add (gtk_entry_get_type (), g_param_spec_boxed ("inner-border", nullptr, nullptr, gtk_border_get_type (), R));
    add (gtk_entry_get_type (), g_param_spec_boolean ("icon-prelight", nullptr, nullptr, TRUE, R));
    add (gtk_notebook_get_type (), g_param_spec_int ("tab-overlap", nullptr, nullptr, G_MININT, G_MAXINT, 2, R));
    add (gtk_notebook_get_type (), g_param_spec_int ("tab-curvature", nullptr, nullptr, 0, G_MAXINT, 1, R));
    add (gtk_notebook_get_type (), g_param_spec_boolean ("has-tab-gap", nullptr, nullptr, TRUE, R));
    add (gtk_notebook_get_type (), g_param_spec_int ("arrow-spacing", nullptr, nullptr, 0, G_MAXINT, 0, R));
    add (gtk_toolbar_get_type (), g_param_spec_int ("space-size", nullptr, nullptr, 0, G_MAXINT, 12, R));
    add (gtk_toolbar_get_type (), g_param_spec_int ("internal-padding", nullptr, nullptr, 0, G_MAXINT, 0, R));
    add (gtk_toolbar_get_type (), g_param_spec_int ("max-child-expand", nullptr, nullptr, 0, G_MAXINT, G_MAXINT, R));
    add (gtk_toolbar_get_type (), g_param_spec_enum ("button-relief", nullptr, nullptr, gtk_relief_style_get_type (), GTK_RELIEF_NONE, R));
    add (gtk_toolbar_get_type (), g_param_spec_enum ("shadow-type", nullptr, nullptr, gtk_shadow_type_get_type (), GTK_SHADOW_OUT, R));
    add (gtk_dialog_get_type (), g_param_spec_int ("content-area-border", nullptr, nullptr, 0, G_MAXINT, 2, R));
    add (gtk_dialog_get_type (), g_param_spec_int ("content-area-spacing", nullptr, nullptr, 0, G_MAXINT, 0, R));
    add (gtk_dialog_get_type (), g_param_spec_int ("button-spacing", nullptr, nullptr, 0, G_MAXINT, 6, R));
    add (gtk_dialog_get_type (), g_param_spec_int ("action-area-border", nullptr, nullptr, 0, G_MAXINT, 5, R));
    add (gtk_frame_get_type (), g_param_spec_int ("shadow-width", nullptr, nullptr, 0, G_MAXINT, 0, R));
  }
  return pool;
}

/* a style property's value: from the program's pspec default, or Qt's
 * metrics where those say it better */
static void style_value (GtkWidget *w, GParamSpec *ps, GValue *v)
{
  g_value_init (v, G_PARAM_SPEC_VALUE_TYPE (ps));
  g_param_value_set_default (ps, v);
  QWidget *qw = gtkqt_qw (w);
  QStyle *st = qw ? qw->style () : QApplication::style ();
  const char *n = ps->name;
  if (G_VALUE_HOLDS_INT (v)) {
    if (!strcmp (n, "indicator-size") && ps->owner_type == gtk_check_button_get_type ())
      g_value_set_int (v, st->pixelMetric (QStyle::PM_IndicatorWidth, nullptr, qw));
    else if (!strcmp (n, "slider-width") && ps->owner_type == gtk_range_get_type ())
      g_value_set_int (v, st->pixelMetric (QStyle::PM_ScrollBarExtent, nullptr, qw));
    else if (!strcmp (n, "handle-size") && ps->owner_type == gtk_paned_get_type ())
      g_value_set_int (v, st->pixelMetric (QStyle::PM_SplitterWidth, nullptr, qw));
    else if (!strcmp (n, "expander-size") && ps->owner_type == gtk_tree_view_get_type ())
      g_value_set_int (v, qMax (8, st->pixelMetric (QStyle::PM_SmallIconSize, nullptr, qw) - 2));
  } else if (G_VALUE_HOLDS (v, gtk_border_get_type ()) && !g_value_get_boxed (v)) {
    GtkBorder b = {};
    if (!strcmp (n, "default-border") || !strcmp (n, "inner-border")) b.left = b.right = b.top = b.bottom = 1;
    g_value_set_boxed (v, &b);
  }
  /* the theme's "-Type-name: value" wins, as in GTK 3 */
  gtkqt_css_style_property (w, ps, v);
}

extern "C" {
void gtk_widget_class_install_style_property (GtkWidgetClass *klass, GParamSpec *pspec)
{
  GType t = G_TYPE_FROM_CLASS (klass);
  if (g_param_spec_pool_lookup (style_pool (), pspec->name, t, FALSE)) {
    g_warning ("%s: class '%s' already contains a style property named '%s'", G_STRLOC, g_type_name (t), pspec->name);
    return;
  }
  g_param_spec_ref_sink (pspec);
  g_param_spec_pool_insert (style_pool (), pspec, t);
}
void gtk_widget_class_install_style_property_parser (GtkWidgetClass *klass, GParamSpec *pspec, gpointer)
{
  gtk_widget_class_install_style_property (klass, pspec);
}
GParamSpec *gtk_widget_class_find_style_property (GtkWidgetClass *klass, const gchar *name)
{
  return g_param_spec_pool_lookup (style_pool (), name, G_TYPE_FROM_CLASS (klass), TRUE);
}
GParamSpec **gtk_widget_class_list_style_properties (GtkWidgetClass *klass, guint *n)
{
  return g_param_spec_pool_list (style_pool (), G_TYPE_FROM_CLASS (klass), n);
}
void gtk_widget_style_get_property (GtkWidget *w, const gchar *name, GValue *value)
{
  GParamSpec *ps = g_param_spec_pool_lookup (style_pool (), name, G_OBJECT_TYPE (w), TRUE);
  if (!ps) {
    g_warning ("%s: widget class '%s' has no style property named '%s'", G_STRLOC, G_OBJECT_TYPE_NAME (w), name);
    return;
  }
  GValue v = G_VALUE_INIT;
  style_value (w, ps, &v);
  if (G_VALUE_TYPE (value) == G_VALUE_TYPE (&v)) g_value_copy (&v, value);
  else if (g_value_type_transformable (G_VALUE_TYPE (&v), G_VALUE_TYPE (value))) g_value_transform (&v, value);
  g_value_unset (&v);
}
void gtk_widget_style_get_valist (GtkWidget *w, const gchar *first, va_list args)
{
  for (const gchar *name = first; name; name = va_arg (args, const gchar *)) {
    GParamSpec *ps = g_param_spec_pool_lookup (style_pool (), name, G_OBJECT_TYPE (w), TRUE);
    if (!ps) {
      g_warning ("%s: widget class '%s' has no style property named '%s'", G_STRLOC, G_OBJECT_TYPE_NAME (w), name);
      break;
    }
    GValue v = G_VALUE_INIT;
    style_value (w, ps, &v);
    gchar *error = nullptr;
    G_VALUE_LCOPY (&v, args, 0, &error);
    g_value_unset (&v);
    if (error) { g_warning ("%s: %s", G_STRLOC, error); g_free (error); break; }
  }
}
void gtk_widget_style_get (GtkWidget *w, const gchar *first, ...)
{
  va_list args;
  va_start (args, first);
  gtk_widget_style_get_valist (w, first, args);
  va_end (args);
}
}

extern "C" {
/* GTK's test programs: GLib's test framework, then GTK */
void gtk_test_init (int *argcp, char ***argvp, ...)
{
  g_test_init (argcp, argvp, nullptr);
  gtk_init_check (argcp, argvp);
}
}

/* ======================================================================
 * Widget templates (GtkBuilder XML given to a class)
 * ====================================================================== */
GtkBuilder *gtkqt_builder_build_template (GObject *self, GBytes *xml, GError **error);
void gtkqt_builder_connect_template (GtkBuilder *b, GObject *self, GCallback (*lookup) (gpointer, const char *), gpointer lookup_data,
                                     GtkBuilderConnectFunc connect_func, gpointer connect_data);
namespace {
struct TemplateChild { QByteArray name; bool internal; gssize offset; };
struct TemplateData {
  GBytes *xml = nullptr;
  QList<TemplateChild> children;
  QHash<QByteArray, GCallback> callbacks;
  GtkBuilderConnectFunc connect_func = nullptr;
  gpointer connect_data = nullptr;
  GDestroyNotify connect_destroy = nullptr;
};
GQuark template_quark () { static GQuark q = g_quark_from_static_string ("gtkqt-template"); return q; }
TemplateData *template_data (GType t, bool make)
{
  auto *d = static_cast<TemplateData *> (g_type_get_qdata (t, template_quark ()));
  if (!d && make) { d = new TemplateData; g_type_set_qdata (t, template_quark (), d); }
  return d;
}
GCallback template_lookup (gpointer data, const char *name) { return static_cast<TemplateData *> (data)->callbacks.value (name); }
}

extern "C" {
void gtk_widget_class_set_template (GtkWidgetClass *klass, GBytes *template_bytes)
{
  TemplateData *d = template_data (G_TYPE_FROM_CLASS (klass), true);
  if (d->xml) g_bytes_unref (d->xml);
  d->xml = g_bytes_ref (template_bytes);
}
void gtk_widget_class_set_template_from_resource (GtkWidgetClass *klass, const gchar *resource_name)
{
  GError *error = nullptr;
  GBytes *bytes = g_resources_lookup_data (resource_name, G_RESOURCE_LOOKUP_FLAGS_NONE, &error);
  if (!bytes) {
    g_critical ("Unable to load resource for composite template for type '%s': %s", G_OBJECT_CLASS_NAME (klass), error->message);
    g_error_free (error);
    return;
  }
  gtk_widget_class_set_template (klass, bytes);
  g_bytes_unref (bytes);
}
void gtk_widget_class_bind_template_child_full (GtkWidgetClass *klass, const gchar *name, gboolean internal_child, gssize struct_offset)
{
  template_data (G_TYPE_FROM_CLASS (klass), true)->children << TemplateChild { QByteArray (name), (bool) internal_child, struct_offset };
}
void gtk_widget_class_bind_template_callback_full (GtkWidgetClass *klass, const gchar *callback_name, GCallback callback_symbol)
{
  template_data (G_TYPE_FROM_CLASS (klass), true)->callbacks.insert (QByteArray (callback_name), callback_symbol);
}
void gtk_widget_class_set_connect_func (GtkWidgetClass *klass, GtkBuilderConnectFunc connect_func, gpointer connect_data,
                                        GDestroyNotify connect_data_destroy)
{
  TemplateData *d = template_data (G_TYPE_FROM_CLASS (klass), true);
  if (d->connect_destroy) d->connect_destroy (d->connect_data);
  d->connect_func = connect_func; d->connect_data = connect_data; d->connect_destroy = connect_data_destroy;
}

/* each class's instance init calls this; parents' run first, so the
 * templates go on from the base class down */
void gtk_widget_init_template (GtkWidget *widget)
{
  QList<GType> chain;
  for (GType t = G_OBJECT_TYPE (widget); t && t != GTK_TYPE_WIDGET; t = g_type_parent (t))
    if (TemplateData *d = template_data (t, false)) if (d->xml) chain.prepend (t);
  auto *done = static_cast<QSet<GType> *> (g_object_get_data (G_OBJECT (widget), "gtkqt-templates-done"));
  if (!done) {
    done = new QSet<GType>;
    g_object_set_data_full (G_OBJECT (widget), "gtkqt-templates-done", done, [] (gpointer p) { delete static_cast<QSet<GType> *> (p); });
  }
  GType type = 0;
  for (GType t : chain) if (!done->contains (t)) { type = t; break; }
  if (!type) { g_critical ("gtk_widget_init_template: no template for '%s'", G_OBJECT_TYPE_NAME (widget)); return; }
  done->insert (type);
  TemplateData *d = template_data (type, false);
  GError *error = nullptr;
  GtkBuilder *b = gtkqt_builder_build_template (G_OBJECT (widget), d->xml, &error);
  if (!b) {
    g_critical ("Error building template class '%s' for an instance of type '%s': %s", g_type_name (type), G_OBJECT_TYPE_NAME (widget),
                error ? error->message : "?");
    g_clear_error (&error);
    return;
  }
  auto *children = static_cast<QHash<QByteArray, GObject *> *> (g_object_get_data (G_OBJECT (widget), "gtkqt-template-children"));
  if (!children) {
    children = new QHash<QByteArray, GObject *>;
    g_object_set_data_full (G_OBJECT (widget), "gtkqt-template-children", children, [] (gpointer p) { delete static_cast<QHash<QByteArray, GObject *> *> (p); });
  }
  for (const TemplateChild &c : d->children) {
    GObject *o = gtk_builder_get_object (b, c.name.constData ());
    if (!o) { g_critical ("Unable to retrieve object '%s' from class template for type '%s'", c.name.constData (), g_type_name (type)); continue; }
    children->insert (c.name, o);
    if (c.offset != 0) G_STRUCT_MEMBER (GObject *, widget, c.offset) = o;
  }
  gtkqt_builder_connect_template (b, G_OBJECT (widget), template_lookup, d, d->connect_func, d->connect_data);
  g_object_unref (b);
}
GObject *gtk_widget_get_template_child (GtkWidget *widget, GType, const gchar *name)
{
  auto *children = static_cast<QHash<QByteArray, GObject *> *> (g_object_get_data (G_OBJECT (widget), "gtkqt-template-children"));
  return children ? children->value (name) : nullptr;
}
}

/* ======================================================================
 * GTK 3: allocation, realization and the rest of GtkWidget programs'
 * own widgets and containers use
 * ====================================================================== */
extern "C" {

/* A program's container places its children itself (its size_allocate):
 * the child leaves any layout and gets that geometry. Allocations are in
 * the parent window's coordinates: the container's own window, or the
 * toplevel's for a container without one (as update_allocation reports). */
/* GTK 2 offscreen embedding (GIMP's overlay box: its children live in
 * offscreen windows it composites through a matrix): here the child is a
 * real Qt child, put where the window's "to-embedder" maps its origin
 * once the container has worked that out */
static void offscreen_child_place (GtkWidget *widget)
{
  auto *ow = (GdkWindow *) g_object_get_data (G_OBJECT (widget), "gtkqt-parent-window");
  if (!ow || !gdk_offscreen_window_get_surface (ow) || !gdk_offscreen_window_get_embedder (ow)) return;
  QWidget *cw = gtkqt_qw (widget);
  if (!cw) return;
  QPointer<QWidget> guard (cw);
  g_object_ref (widget);
  QTimer::singleShot (0, cw, [guard, widget] {
    auto *ow = (GdkWindow *) g_object_get_data (G_OBJECT (widget), "gtkqt-parent-window");
    GdkWindow *emb = ow && gdk_offscreen_window_get_surface (ow) ? gdk_offscreen_window_get_embedder (ow) : nullptr;
    if (guard && emb && guard->parentWidget () && widget->priv && !widget->priv->destroyed) {
      QWidget *ew = emb->qw ? emb->qw : emb->widget ? gtkqt_qw (emb->widget) : nullptr;
      gdouble ex = 0, ey = 0;
      g_signal_emit_by_name (ow, "to-embedder", 0.0, 0.0, &ex, &ey);
      if (ew) {
        QPoint p = guard->parentWidget ()->mapFromGlobal (ew->mapToGlobal (QPoint (qRound (ex), qRound (ey))));
        if (guard->pos () != p) guard->move (p);
        guard->raise ();
      }
    }
    g_object_unref (widget);
  });
}

void gtk_widget_size_allocate (GtkWidget *widget, GtkAllocation *allocation)
{
  if (allocation && widget->priv && !widget->priv->destroyed && gtkqt_api <= 3) offscreen_child_place (widget);
  if (!allocation || !widget->priv || widget->priv->destroyed) return;
  QWidget *cw = gtkqt_qw (widget);
  if (!cw) return;
  if (cw->isWindow ()) {
    cw->resize (qMax (1, allocation->width), qMax (1, allocation->height));
    return;
  }
  QWidget *pw = cw->parentWidget ();
  if (!pw) { widget->allocation = *allocation; return; }
  if (pw->layout () && pw->layout ()->indexOf (cw) >= 0) pw->layout ()->removeWidget (cw);
  GtkWidget *container = widget->parent;
  QWidget *origin = pw->window ();
  if (container && gtk_widget_get_has_window (container) && gtkqt_content (container)) origin = gtkqt_content (container);
  QPoint p = pw->mapFrom (origin, QPoint (allocation->x, allocation->y));
  QRect r (p, QSize (qMax (0, allocation->width), qMax (0, allocation->height)));
  if (cw->geometry () == r) {
    /* no move or resize event follows: GTK allocates all the same */
    widget->allocation = *allocation;
    g_signal_emit (widget, widget_signals[SIG_SIZE_ALLOCATE], 0, allocation);
    return;
  }
  cw->setGeometry (r);
}

void gtk_widget_size_allocate_with_baseline (GtkWidget *widget, GtkAllocation *allocation, gint)
{
  gtk_widget_size_allocate (widget, allocation);
}

void gtk_widget_set_allocation (GtkWidget *widget, const GtkAllocation *allocation)
{
  if (allocation) widget->allocation = *allocation;
}

void gtk_widget_get_allocated_size (GtkWidget *widget, GtkAllocation *allocation, int *baseline)
{
  gtk_widget_get_allocation (widget, allocation);
  if (baseline) *baseline = -1;
}

/* realize: GTK 3 widgets create their GdkWindow and set it here */
void gtk_widget_set_realized (GtkWidget *widget, gboolean realized)
{
  if (realized) widget->flags |= GTK_REALIZED; else widget->flags &= ~GTK_REALIZED;
}

void gtk_widget_unrealize (GtkWidget *widget)
{
  if (!(widget->flags & GTK_REALIZED)) return;
  g_signal_emit (widget, widget_signals[SIG_UNREALIZE], 0);
  widget->flags &= ~GTK_REALIZED;
}

void gtk_widget_set_window (GtkWidget *widget, GdkWindow *window)
{
  if (widget->window == window) return;
  widget->window = window;
  /* the program's window draws on the widget (as gdk_window_set_user_data) */
  if (window && !window->widget && window->kind == GTKQT_DRAWABLE_WINDOW && !window->surface) window->widget = widget;
  g_object_notify (G_OBJECT (widget), "window");
}

void gtk_widget_register_window (GtkWidget *widget, GdkWindow *window) { gdk_window_set_user_data (window, widget); }
void gtk_widget_unregister_window (GtkWidget *, GdkWindow *window) { if (window) window->widget = nullptr; }

/* a child window of the parent's: the child is in the parent's widget */
void gtk_widget_set_parent_window (GtkWidget *widget, GdkWindow *parent_window)
{
  g_object_set_data (G_OBJECT (widget), "gtkqt-parent-window", parent_window);
}

/* Qt composites every window, so any visual works */
void gtk_widget_set_visual (GtkWidget *widget, GdkVisual *visual)
{
  if (visual && visual->depth == 32)
    if (QWidget *qw = gtkqt_qw (widget)) qw->setAttribute (Qt::WA_TranslucentBackground, true);
}

gboolean gtk_widget_get_app_paintable (GtkWidget *widget) { return (widget->flags & GTK_APP_PAINTABLE) != 0; }
gboolean gtk_widget_has_screen (GtkWidget *widget) { return gtk_widget_get_toplevel (widget) && GTK_IS_WINDOW (gtk_widget_get_toplevel (widget)); }
gboolean gtk_widget_in_destruction (GtkWidget *widget) { return widget->priv && (widget->priv->in_destruction || widget->priv->destroyed); }

gboolean gtk_widget_has_visible_focus (GtkWidget *widget)
{
  QWidget *qw = gtkqt_qw (widget);
  return qw && qw->hasFocus ();
}

GdkModifierType gtk_widget_get_modifier_mask (GtkWidget *, GdkModifierIntent intent)
{
  return gdk_keymap_get_modifier_mask (gdk_keymap_get_default (), intent);
}

void gtk_widget_error_bell (GtkWidget *) { QApplication::beep (); }

void gtk_widget_queue_draw_region (GtkWidget *widget, const cairo_region_t *region)
{
  QWidget *qw = gtkqt_qw (widget);
  if (!qw) return;
  if (!region) { qw->update (); return; }
  QRegion r;
  for (int i = 0, n = cairo_region_num_rectangles (region); i < n; i++) {
    cairo_rectangle_int_t c;
    cairo_region_get_rectangle (region, i, &c);
    r += QRect (c.x, c.y, c.width, c.height);
  }
  qw->update (r);
}

/* keyboard focus moves into the widget (GTK's focus chain is Qt's) */
gboolean gtk_widget_child_focus (GtkWidget *widget, GtkDirectionType direction)
{
  QWidget *qw = gtkqt_qw (widget);
  if (!qw || !qw->isVisible () || !qw->isEnabled ()) return FALSE;
  gboolean handled = FALSE;
  guint id = g_signal_lookup ("focus", G_OBJECT_TYPE (widget));
  if (id) g_signal_emit (widget, id, 0, direction, &handled);
  if (handled) return TRUE;
  QWidget *target = qw->focusPolicy () != Qt::NoFocus ? qw : nullptr;
  if (!target)
    for (QWidget *c : qw->findChildren<QWidget *> ())
      if (c->isVisible () && c->isEnabled () && c->focusPolicy () & Qt::TabFocus) { target = c; break; }
  if (!target) return FALSE;
  target->setFocus (direction == GTK_DIR_TAB_BACKWARD ? Qt::BacktabFocusReason : Qt::TabFocusReason);
  return TRUE;
}

void gtk_widget_class_set_css_name (GtkWidgetClass *klass, const char *name)
{
  g_type_set_qdata (G_TYPE_FROM_CLASS (klass), g_quark_from_static_string ("gtkqt-css-name"), (gpointer) g_intern_string (name));
}
const char *gtk_widget_class_get_css_name (GtkWidgetClass *klass)
{
  for (GType t = G_TYPE_FROM_CLASS (klass); t; t = g_type_parent (t))
    if (gpointer n = g_type_get_qdata (t, g_quark_from_static_string ("gtkqt-css-name"))) return (const char *) n;
  return "widget";
}

/* labels whose mnemonic activates the widget */
GList *gtk_widget_list_mnemonic_labels (GtkWidget *widget)
{
  auto *l = (GSList *) g_object_get_data (G_OBJECT (widget), "gtkqt-mnemonic-labels");
  GList *out = nullptr;
  for (; l; l = l->next) out = g_list_prepend (out, l->data);
  return out;
}

void gtk_widget_add_mnemonic_label (GtkWidget *widget, GtkWidget *label)
{
  auto *l = (GSList *) g_object_steal_data (G_OBJECT (widget), "gtkqt-mnemonic-labels");
  if (!g_slist_find (l, label)) l = g_slist_prepend (l, label);
  g_object_set_data_full (G_OBJECT (widget), "gtkqt-mnemonic-labels", l, (GDestroyNotify) g_slist_free);
}

void gtk_widget_remove_mnemonic_label (GtkWidget *widget, GtkWidget *label)
{
  auto *l = (GSList *) g_object_steal_data (G_OBJECT (widget), "gtkqt-mnemonic-labels");
  l = g_slist_remove (l, label);
  g_object_set_data_full (G_OBJECT (widget), "gtkqt-mnemonic-labels", l, (GDestroyNotify) g_slist_free);
}

/* tick callbacks run on every frame of the frame clock */
namespace {
struct Tick { guint id; GtkTickCallback cb; gpointer data; GDestroyNotify notify; };
struct Ticks { QList<Tick> list; gulong handler = 0; };
}
static guint next_tick_id = 1;

static void run_ticks (GdkFrameClock *clock, GtkWidget *widget)
{
  auto *t = static_cast<Ticks *> (g_object_get_data (G_OBJECT (widget), "gtkqt-ticks"));
  if (!t) return;
  g_object_ref (widget);
  QList<Tick> copy = t->list;
  for (const Tick &k : copy) {
    if (widget->priv->destroyed) break;
    bool still = false;
    for (const Tick &x : t->list) if (x.id == k.id) still = true;
    if (still && !k.cb (widget, clock, k.data)) gtk_widget_remove_tick_callback (widget, k.id);
  }
  g_object_unref (widget);
}

guint gtk_widget_add_tick_callback (GtkWidget *widget, GtkTickCallback callback, gpointer user_data, GDestroyNotify notify)
{
  auto *t = static_cast<Ticks *> (g_object_get_data (G_OBJECT (widget), "gtkqt-ticks"));
  GdkFrameClock *clock = gdk_window_get_frame_clock (nullptr);
  if (!t) {
    t = new Ticks;
    g_object_set_data_full (G_OBJECT (widget), "gtkqt-ticks", t, [] (gpointer p) {
      auto *tk = static_cast<Ticks *> (p);
      GdkFrameClock *c = gdk_window_get_frame_clock (nullptr);
      if (tk->handler) { g_signal_handler_disconnect (c, tk->handler); gdk_frame_clock_end_updating (c); }
      for (const Tick &k : tk->list) if (k.notify) k.notify (k.data);
      delete tk;
    });
  }
  if (!t->handler) {
    t->handler = g_signal_connect (clock, "update", G_CALLBACK (run_ticks), widget);
    gdk_frame_clock_begin_updating (clock);
  }
  guint id = next_tick_id++;
  t->list.append ({ id, callback, user_data, notify });
  return id;
}

void gtk_widget_remove_tick_callback (GtkWidget *widget, guint id)
{
  auto *t = static_cast<Ticks *> (g_object_get_data (G_OBJECT (widget), "gtkqt-ticks"));
  if (!t) return;
  for (int i = 0; i < t->list.size (); i++)
    if (t->list[i].id == id) {
      Tick k = t->list.takeAt (i);
      if (k.notify) k.notify (k.data);
      break;
    }
  if (t->list.isEmpty () && t->handler) {
    GdkFrameClock *c = gdk_window_get_frame_clock (nullptr);
    g_signal_handler_disconnect (c, t->handler);
    gdk_frame_clock_end_updating (c);
    t->handler = 0;
  }
}

GdkFrameClock *gtk_widget_get_frame_clock (GtkWidget *) { return gdk_window_get_frame_clock (nullptr); }

/* the event being handled, as GTK hands it out */
GdkEvent *gtk_get_current_event (void) { return gtkqt_current_event ? gdk_event_copy (gtkqt_current_event) : nullptr; }

GtkTextDirection gtk_get_locale_direction (void)
{
  gtkqt_ensure_app ();
  return QGuiApplication::layoutDirection () == Qt::RightToLeft ? GTK_TEXT_DIR_RTL : GTK_TEXT_DIR_LTR;
}

/* keys through Qt, as a user's */
gboolean gtk_test_widget_send_key (GtkWidget *widget, guint keyval, GdkModifierType modifiers)
{
  GdkWindow *w = gtk_widget_get_window (widget);
  if (QWidget *qw = gtkqt_qw (widget)) if (qw->focusPolicy () != Qt::NoFocus) qw->setFocus ();
  gboolean a = gdk_test_simulate_key (w, -1, -1, keyval, modifiers, GDK_KEY_PRESS);
  gboolean b = gdk_test_simulate_key (w, -1, -1, keyval, modifiers, GDK_KEY_RELEASE);
  return a && b;
}

/* GTK's own rule: a key with no modifiers or only Shift is text, except
 * function and navigation keys */
gboolean gtk_accelerator_valid (guint keyval, GdkModifierType modifiers)
{
  static const guint invalid[] = {
    GDK_KEY_Shift_L, GDK_KEY_Shift_R, GDK_KEY_Shift_Lock, GDK_KEY_Caps_Lock, GDK_KEY_ISO_Lock, GDK_KEY_Control_L,
    GDK_KEY_Control_R, GDK_KEY_Meta_L, GDK_KEY_Meta_R, GDK_KEY_Alt_L, GDK_KEY_Alt_R, GDK_KEY_Super_L, GDK_KEY_Super_R,
    GDK_KEY_Hyper_L, GDK_KEY_Hyper_R, GDK_KEY_ISO_Level3_Shift, GDK_KEY_ISO_Next_Group, GDK_KEY_ISO_Prev_Group,
    GDK_KEY_ISO_First_Group, GDK_KEY_ISO_Last_Group, GDK_KEY_Mode_switch, GDK_KEY_Num_Lock, GDK_KEY_Multi_key,
    GDK_KEY_Scroll_Lock, GDK_KEY_Sys_Req, GDK_KEY_Tab, GDK_KEY_ISO_Left_Tab, GDK_KEY_KP_Tab, GDK_KEY_First_Virtual_Screen,
    GDK_KEY_Prev_Virtual_Screen, GDK_KEY_Next_Virtual_Screen, GDK_KEY_Last_Virtual_Screen, GDK_KEY_Terminate_Server,
    GDK_KEY_AudibleBell_Enable, 0 };
  modifiers = (GdkModifierType) (modifiers & (GDK_SHIFT_MASK | GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_SUPER_MASK
                                              | GDK_HYPER_MASK | GDK_META_MASK));
  if (keyval <= 0xFF) return keyval >= 0x80 || modifiers;
  for (const guint *k = invalid; *k; k++) if (keyval == *k) return FALSE;
  return TRUE;
}

/* ---------- GtkContainer ---------- */
GtkWidget *gtk_container_get_focus_child (GtkContainer *container)
{
  QWidget *fw = QApplication::focusWidget ();
  for (GList *l = GTK_WIDGET (container)->priv->children; l && fw; l = l->next) {
    QWidget *cw = gtkqt_qw ((GtkWidget *) l->data);
    if (cw && (cw == fw || cw->isAncestorOf (fw))) return (GtkWidget *) l->data;
  }
  return nullptr;
}

void gtk_container_child_get (GtkContainer *container, GtkWidget *child, const gchar *first_prop_name, ...)
{
  va_list ap;
  va_start (ap, first_prop_name);
  gtk_container_child_get_valist (container, child, first_prop_name, ap);
  va_end (ap);
}

/* GTK 3's border handling in its size_allocate: Qt layouts keep the border */
void gtk_container_class_handle_border_width (GtkContainerClass *klass)
{
  g_type_set_qdata (G_TYPE_FROM_CLASS (klass), g_quark_from_static_string ("gtkqt-handle-border"), GINT_TO_POINTER (1));
}

/* children draw themselves (they are Qt widgets of their own) */
void gtk_container_propagate_draw (GtkContainer *, GtkWidget *child, cairo_t *)
{
  if (QWidget *cw = gtkqt_qw (child)) cw->update ();
}

/* ---------- GtkWindow ---------- */
gboolean gtk_window_activate_default (GtkWindow *window)
{
  auto *def = (GtkWidget *) g_object_get_data (G_OBJECT (window), "gtkqt-default-widget");
  GtkWidget *focus = gtk_window_get_focus (window);
  if (def && gtk_widget_is_sensitive (def) && (!focus || !gtk_widget_get_can_default (focus) || focus == def))
    return gtk_widget_activate (def);
  if (focus && gtk_widget_is_sensitive (focus)) return gtk_widget_activate (focus);
  if (def && gtk_widget_is_sensitive (def)) return gtk_widget_activate (def);
  return FALSE;
}

namespace {
struct Mnemonic { guint keyval; GtkWidget *target; QShortcut *shortcut; };
using Mnemonics = QList<Mnemonic>;
}

void gtk_window_add_mnemonic (GtkWindow *window, guint keyval, GtkWidget *target)
{
  auto *m = static_cast<Mnemonics *> (g_object_get_data (G_OBJECT (window), "gtkqt-mnemonics"));
  if (!m) {
    m = new Mnemonics;
    g_object_set_data_full (G_OBJECT (window), "gtkqt-mnemonics", m, [] (gpointer p) {
      for (const Mnemonic &x : *static_cast<Mnemonics *> (p)) delete x.shortcut;
      delete static_cast<Mnemonics *> (p);
    });
  }
  QShortcut *sc = nullptr;
  if (QWidget *qw = gtkqt_qw (GTK_WIDGET (window))) {
    int key = gtkqt_keyval_to_qt_key (gdk_keyval_to_upper (keyval));
    sc = new QShortcut (QKeySequence (int (Qt::AltModifier) | key), qw);
    QObject::connect (sc, &QShortcut::activated, [target] { gtk_widget_mnemonic_activate (target, FALSE); });
  }
  m->append ({ keyval, target, sc });
}

void gtk_window_remove_mnemonic (GtkWindow *window, guint keyval, GtkWidget *target)
{
  auto *m = static_cast<Mnemonics *> (g_object_get_data (G_OBJECT (window), "gtkqt-mnemonics"));
  for (int i = 0; m && i < m->size (); i++)
    if ((*m)[i].keyval == keyval && (*m)[i].target == target) { delete (*m)[i].shortcut; m->removeAt (i); break; }
}

GdkModifierType gtk_window_get_mnemonic_modifier (GtkWindow *) { return GDK_MOD1_MASK; }

/* mnemonics, then the window's accelerators */
gboolean gtk_window_activate_key (GtkWindow *window, GdkEventKey *event)
{
  if (event->state & GDK_MOD1_MASK)
    if (auto *m = static_cast<Mnemonics *> (g_object_get_data (G_OBJECT (window), "gtkqt-mnemonics"))) {
      guint lower = gdk_keyval_to_lower (event->keyval);
      for (const Mnemonic &x : *m)
        if (gdk_keyval_to_lower (x.keyval) == lower && gtk_widget_is_sensitive (x.target))
          return gtk_widget_mnemonic_activate (x.target, FALSE);
    }
  guint mods = event->state & gtk_accelerator_get_default_mod_mask ();
  for (GSList *g = gtk_accel_groups_from_object (G_OBJECT (window)); g; g = g->next)
    if (gtk_accel_group_activate ((GtkAccelGroup *) g->data, gdk_keyval_to_lower (event->keyval), (GdkModifierType) mods))
      return TRUE;
  return FALSE;
}

} /* extern "C" */
