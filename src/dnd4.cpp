/* GTK 4 drag and drop: GtkDragSource and GtkDropTarget (event
 * controllers), GdkDrag and GdkDrop, on QDrag and Qt's drop events.
 *
 * GTK 4 numbers its actions as Qt does (COPY 1, MOVE 2, LINK 4); GTK 3's
 * GdkDragAction values differ, so this file uses its own constants. */
#include "gtkqt-private.h"
#include <QtWidgets>

enum { A4_COPY = 1, A4_MOVE = 2, A4_LINK = 4, A4_ASK = 8 };
static Qt::DropActions qt_actions (guint a) { return Qt::DropActions ((int) (a & (A4_COPY | A4_MOVE | A4_LINK))); }
static guint gtk_actions (Qt::DropActions a) { return (guint) (int) a & (A4_COPY | A4_MOVE | A4_LINK); }
/* GTK's choice among several actions: copy, then move, then link */
static guint pick_action (guint a) { return a & A4_COPY ? A4_COPY : a & A4_MOVE ? A4_MOVE : a & A4_LINK ? A4_LINK : 0; }

/* ======================================================================
 * GdkDrag: the source side of a drag in progress
 * ====================================================================== */
struct _GdkDrag {
  GObject parent;
  GdkContentProvider *content;
  guint actions, selected;
  QMimeData *mime;   /* what Qt carries (owned by QDrag) */
};
typedef struct { GObjectClass parent_class; } GdkDragClass;
G_DEFINE_TYPE (GdkDrag, gdk_drag, G_TYPE_OBJECT)
static GdkDrag *local_drag;   /* the drag our own source runs, for drops in this program */

enum { DRAG_PROP_0, DRAG_PROP_CONTENT, DRAG_PROP_ACTIONS, DRAG_PROP_SELECTED, DRAG_PROP_FORMATS, DRAG_PROP_DISPLAY };
static void gdk_drag_init (GdkDrag *) {}
static void gdk_drag_class_init (GdkDragClass *k)
{
  GObjectClass *ok = G_OBJECT_CLASS (k);
  ok->finalize = [] (GObject *o) {
    g_clear_object (&GDK_DRAG (o)->content);
    G_OBJECT_CLASS (gdk_drag_parent_class)->finalize (o);
  };
  ok->get_property = [] (GObject *o, guint id, GValue *v, GParamSpec *) {
    auto *d = GDK_DRAG (o);
    switch (id) {
    case DRAG_PROP_CONTENT: g_value_set_object (v, d->content); break;
    case DRAG_PROP_ACTIONS: g_value_set_flags (v, d->actions); break;
    case DRAG_PROP_SELECTED: g_value_set_flags (v, d->selected); break;
    case DRAG_PROP_FORMATS: g_value_take_boxed (v, d->content ? gdk_content_provider_ref_formats (d->content) : nullptr); break;
    case DRAG_PROP_DISPLAY: g_value_set_object (v, gdk_display_get_default ()); break;
    }
  };
  g_object_class_install_property (ok, DRAG_PROP_CONTENT,
    g_param_spec_object ("content", nullptr, nullptr, GDK_TYPE_CONTENT_PROVIDER, G_PARAM_READABLE));
  g_object_class_install_property (ok, DRAG_PROP_ACTIONS,
    g_param_spec_flags ("actions", nullptr, nullptr, GDK_TYPE_DRAG_ACTION, 0, G_PARAM_READABLE));
  g_object_class_install_property (ok, DRAG_PROP_SELECTED,
    g_param_spec_flags ("selected-action", nullptr, nullptr, GDK_TYPE_DRAG_ACTION, 0, G_PARAM_READABLE));
  g_object_class_install_property (ok, DRAG_PROP_FORMATS,
    g_param_spec_boxed ("formats", nullptr, nullptr, GDK_TYPE_CONTENT_FORMATS, G_PARAM_READABLE));
  g_object_class_install_property (ok, DRAG_PROP_DISPLAY,
    g_param_spec_object ("display", nullptr, nullptr, G_TYPE_OBJECT, G_PARAM_READABLE));
  GType t = G_TYPE_FROM_CLASS (k);
  g_signal_new ("cancel", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, G_TYPE_INT);
  g_signal_new ("drop-performed", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
  g_signal_new ("dnd-finished", t, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
}

/* ======================================================================
 * GdkDrop: the destination side, alive while the pointer is over a target
 * ====================================================================== */
struct _GdkDrop {
  GObject parent;
  const QMimeData *mime;   /* the event's, valid during the drag over us */
  guint actions;
  GdkDrag *drag;           /* ours, when the drag comes from this program */
  guint status;            /* what the target said it would do */
  guint finished;
  bool done;
};
typedef struct { GObjectClass parent_class; } GdkDropClass;
G_DEFINE_TYPE (GdkDrop, gdk_drop, G_TYPE_OBJECT)
static void gdk_drop_init (GdkDrop *) {}
static void gdk_drop_class_init (GdkDropClass *k)
{
  G_OBJECT_CLASS (k)->finalize = [] (GObject *o) {
    g_clear_object (&GDK_DROP (o)->drag);
    G_OBJECT_CLASS (gdk_drop_parent_class)->finalize (o);
  };
}

static GdkDrop *drop_new (const QMimeData *m, Qt::DropActions possible)
{
  auto *d = (GdkDrop *) g_object_new (GDK_TYPE_DROP, nullptr);
  d->mime = m;
  d->actions = gtk_actions (possible);
  if (local_drag && local_drag->mime == m) d->drag = (GdkDrag *) g_object_ref (local_drag);
  return d;
}

/* the drop's contents as a value of one type */
static bool drop_value (GdkDrop *d, GType type, GValue *out)
{
  g_value_init (out, type);
  if (d->drag && d->drag->content && gdk_content_provider_get_value (d->drag->content, out, nullptr)) return true;
  const QMimeData *m = d->mime;
  if (m && type == G_TYPE_STRING && m->hasText ()) {
    g_value_set_string (out, m->text ().toUtf8 ().constData ());
    return true;
  }
  if (m && m->hasUrls () && (type == G_TYPE_FILE || type == GDK_TYPE_FILE_LIST)) {
    GSList *files = nullptr;
    for (const QUrl &u : m->urls ()) files = g_slist_append (files, g_file_new_for_uri (u.toString (QUrl::FullyEncoded).toUtf8 ().constData ()));
    bool ok = files != nullptr;
    if (type == G_TYPE_FILE) { if (files) g_value_set_object (out, files->data); }
    else g_value_take_boxed (out, gdk_file_list_new_from_list (files));
    g_slist_free_full (files, g_object_unref);
    return ok;
  }
  g_value_unset (out);
  return false;
}

static GdkContentFormats *drop_formats (GdkDrop *d)
{
  GdkContentFormats *f = gtkqt_mime_formats (d->mime);
  if (d->drag && d->drag->content) f = gdk_content_formats_union (f, gdk_content_provider_ref_formats (d->drag->content));
  return f;
}

extern "C" {

GdkContentProvider *gdk_drag_get_content (GdkDrag *d) { return d->content; }
GdkDragAction gdk_drag_get_actions (GdkDrag *d) { return (GdkDragAction) d->actions; }
GdkDragAction gdk_drag_get_selected_action (GdkDrag *d) { return (GdkDragAction) d->selected; }
GdkContentFormats *gdk_drag_get_formats (GdkDrag *d)
{
  GdkContentFormats *f = d->content ? gdk_content_provider_ref_formats (d->content) : gdk_content_formats_new (nullptr, 0);
  g_object_set_data_full (G_OBJECT (d), "gtkqt-formats", f, (GDestroyNotify) gdk_content_formats_unref);
  return f;
}
GdkDisplay *gdk_drag_get_display (GdkDrag *) { return gdk_display_get_default (); }
GdkDevice *gdk_drag_get_device (GdkDrag *) { return nullptr; }
void gdk_drag_drop_done (GdkDrag *, gboolean) {}
void gdk_drag_set_hotspot (GdkDrag *, int, int) {}

GdkContentFormats *gdk_drop_get_formats (GdkDrop *d)
{
  GdkContentFormats *f = drop_formats (d);
  g_object_set_data_full (G_OBJECT (d), "gtkqt-formats", f, (GDestroyNotify) gdk_content_formats_unref);
  return f;
}
GdkDragAction gdk_drop_get_actions (GdkDrop *d) { return (GdkDragAction) d->actions; }
GdkDrag *gdk_drop_get_drag (GdkDrop *d) { return d->drag; }
GdkDisplay *gdk_drop_get_display (GdkDrop *) { return gdk_display_get_default (); }
GdkDevice *gdk_drop_get_device (GdkDrop *) { return nullptr; }
void gdk_drop_status (GdkDrop *d, GdkDragAction actions, GdkDragAction preferred)
{
  d->status = (guint) preferred & (guint) actions ? (guint) preferred : pick_action ((guint) actions);
}
void gdk_drop_finish (GdkDrop *d, GdkDragAction action) { d->finished = (guint) action; d->done = true; }

void gdk_drop_read_value_async (GdkDrop *d, GType type, int, GCancellable *c, GAsyncReadyCallback cb, gpointer data)
{
  GTask *t = g_task_new (d, c, cb, data);
  g_task_set_source_tag (t, (gpointer) gdk_drop_read_value_async);
  auto *v = g_new0 (GValue, 1);
  if (drop_value (d, type, v)) {
    g_task_set_task_data (t, v, [] (gpointer p) { g_value_unset ((GValue *) p); g_free (p); });
    g_task_return_pointer (t, v, nullptr);
  } else {
    g_free (v);
    g_task_return_new_error (t, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Cannot read the dropped data as %s", g_type_name (type));
  }
  g_object_unref (t);
}
const GValue *gdk_drop_read_value_finish (GdkDrop *, GAsyncResult *r, GError **e) { return (const GValue *) g_task_propagate_pointer (G_TASK (r), e); }

void gdk_drop_read_async (GdkDrop *d, const char **mime_types, int, GCancellable *c, GAsyncReadyCallback cb, gpointer data)
{
  GTask *t = g_task_new (d, c, cb, data);
  g_task_set_source_tag (t, (gpointer) gdk_drop_read_async);
  const QMimeData *m = d->mime;
  const char *found = nullptr;
  QByteArray bytes;
  for (int i = 0; m && mime_types && mime_types[i] && !found; i++) {
    const char *want = mime_types[i];
    if (g_str_has_prefix (want, "text/plain") && m->hasText ()) { bytes = m->text ().toUtf8 (); found = want; }
    else if (g_str_equal (want, "text/uri-list") && m->hasUrls ()) {
      for (const QUrl &u : m->urls ()) bytes.append (u.toEncoded ()).append ("\r\n");
      found = want;
    } else if (m->hasFormat (QString::fromUtf8 (want))) { bytes = m->data (QString::fromUtf8 (want)); found = want; }
  }
  if (found) {
    g_task_set_task_data (t, (gpointer) g_intern_string (found), nullptr);
    GBytes *b = g_bytes_new (bytes.constData (), bytes.size ());
    g_task_return_pointer (t, g_memory_input_stream_new_from_bytes (b), g_object_unref);
    g_bytes_unref (b);
  } else g_task_return_new_error (t, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "No compatible transfer format found");
  g_object_unref (t);
}
GInputStream *gdk_drop_read_finish (GdkDrop *, GAsyncResult *r, const char **out_mime, GError **e)
{
  if (out_mime) *out_mime = (const char *) g_task_get_task_data (G_TASK (r));
  return (GInputStream *) g_task_propagate_pointer (G_TASK (r), e);
}

} /* extern "C" */

/* ======================================================================
 * GtkDragSource
 * ====================================================================== */
struct SourceData {
  GdkContentProvider *content = nullptr;
  guint actions = A4_COPY;
  bool pressed = false;
  QPointF start;
  GdkDrag *drag = nullptr;
  QPointer<QDrag> qdrag;
};
static SourceData *source_data (gpointer c)
{
  auto *sd = (SourceData *) g_object_get_data (G_OBJECT (c), "gtkqt-drag-source");
  if (!sd) {
    sd = new SourceData;
    g_object_set_data_full (G_OBJECT (c), "gtkqt-drag-source", sd, [] (gpointer p) {
      auto *s = (SourceData *) p;
      if (s->content) g_object_unref (s->content);
      delete s;
    });
  }
  return sd;
}

/* "prepare": what the drag carries; by default the content set on it */
static GdkContentProvider *source_real_prepare (GtkEventController *c, double, double, gpointer)
{
  SourceData *sd = source_data (c);
  return sd->content ? (GdkContentProvider *) g_object_ref (sd->content) : nullptr;
}

static GType drag_source_type ();

/* A drag inside this program, for platforms without drag and drop of their
 * own (offscreen, minimal): the pointer's moves become Qt's drag events
 * for the widget under it that accepts drops, until the button comes up. */
class GtkQtLocalDrag : public QObject {
public:
  QMimeData *mime;
  Qt::DropActions actions;
  Qt::DropAction result = Qt::IgnoreAction;
  QPointer<QWidget> over;
  bool accepted = false;
  Qt::DropAction action = Qt::IgnoreAction;
  QEventLoop loop;
  GtkQtLocalDrag (QMimeData *m, Qt::DropActions a) : mime (m), actions (a) {}
  static QWidget *drop_widget_at (QPoint global)
  {
    QWidget *w = QApplication::widgetAt (global);
    while (w && !w->acceptDrops ()) w = w->isWindow () ? nullptr : w->parentWidget ();
    return w;
  }
  void leave ()
  {
    if (over) { QDragLeaveEvent le; QApplication::sendEvent (over, &le); }
    over = nullptr;
    accepted = false;
  }
  void move (QPoint global, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods)
  {
    QWidget *w = drop_widget_at (global);
    if (w != over) {
      leave ();
      over = w;
      if (!w) return;
      QDragEnterEvent ee (w->mapFromGlobal (global), actions, mime, buttons, mods);
      QApplication::sendEvent (w, &ee);
      accepted = ee.isAccepted ();
      action = ee.dropAction ();
      if (!accepted) return;
    }
    if (!w) return;
    QDragMoveEvent me (w->mapFromGlobal (global), actions, mime, buttons, mods);
    me.setAccepted (accepted);
    QApplication::sendEvent (w, &me);
    accepted = me.isAccepted ();
    action = me.dropAction ();
  }
  bool eventFilter (QObject *, QEvent *e) override
  {
    switch (e->type ()) {
    case QEvent::MouseMove: {
      auto *m = static_cast<QMouseEvent *> (e);
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
      move (m->globalPosition ().toPoint (), m->buttons (), m->modifiers ());
#else
      move (m->globalPos (), m->buttons (), m->modifiers ());
#endif
      return true;
    }
    case QEvent::MouseButtonRelease: {
      auto *m = static_cast<QMouseEvent *> (e);
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
      QPoint g = m->globalPosition ().toPoint ();
#else
      QPoint g = m->globalPos ();
#endif
      move (g, m->buttons (), m->modifiers ());
      if (over && accepted) {
        QDropEvent de (over->mapFromGlobal (g), actions, mime, m->buttons (), m->modifiers ());
        de.setDropAction (action);
        QApplication::sendEvent (over, &de);
        if (de.isAccepted ()) result = de.dropAction ();
        over = nullptr;
      } else leave ();
      loop.quit ();
      return true;
    }
    case QEvent::KeyPress:
      if (static_cast<QKeyEvent *> (e)->key () == Qt::Key_Escape) { leave (); loop.quit (); return true; }
      return false;
    case QEvent::MouseButtonPress: case QEvent::MouseButtonDblClick: case QEvent::Wheel:
      return true;
    default:
      return false;
    }
  }
  Qt::DropAction exec ()
  {
    qApp->installEventFilter (this);
    loop.exec ();
    qApp->removeEventFilter (this);
    return result;
  }
};

static bool platform_has_dnd ()
{
  QString p = QGuiApplication::platformName ();
  return p != QLatin1String ("offscreen") && p != QLatin1String ("minimal");
}

static void source_run (GtkEventController *c, GtkWidget *w, QWidget *qw)
{
  SourceData *sd = source_data (c);
  GdkContentProvider *content = nullptr;
  g_signal_emit_by_name (c, "prepare", sd->start.x (), sd->start.y (), &content);
  if (!content) return;
  auto *drag = (GdkDrag *) g_object_new (GDK_TYPE_DRAG, nullptr);
  drag->content = content;   /* prepare returned a reference */
  drag->actions = sd->actions;
  drag->mime = gtkqt_provider_mime_new (content);
  sd->drag = drag;
  g_object_ref (c);
  g_object_ref (w);
  g_signal_emit_by_name (c, "drag-begin", drag);

  auto *qd = new QDrag (qw);
  sd->qdrag = qd;
  qd->setMimeData (drag->mime);
  guint pref = pick_action (sd->actions);
  GdkDrag *prev = local_drag;
  local_drag = drag;
  Qt::DropAction res;
  if (platform_has_dnd ())
    res = qd->exec (qt_actions (sd->actions), qt_actions (pref) ? (Qt::DropAction) (int) qt_actions (pref) : Qt::CopyAction);
  else {
    GtkQtLocalDrag ld (drag->mime, qt_actions (sd->actions));
    res = ld.exec ();
    qd->deleteLater ();   /* Qt deletes the drags it runs itself; the mime data goes with it */
  }
  local_drag = prev;
  drag->selected = gtk_actions (res);
  if (res != Qt::IgnoreAction) {
    g_signal_emit_by_name (drag, "drop-performed");
    g_signal_emit_by_name (drag, "dnd-finished");
    g_signal_emit_by_name (c, "drag-end", drag, (gboolean) (res == Qt::MoveAction));
  } else {
    gboolean handled = FALSE;
    g_signal_emit_by_name (c, "drag-cancel", drag, 0 /* GDK_DRAG_CANCEL_NO_TARGET */, &handled);
    g_signal_emit_by_name (drag, "cancel", 0);
    g_signal_emit_by_name (c, "drag-end", drag, FALSE);
  }
  sd->drag = nullptr;
  g_object_unref (drag);
  g_object_unref (w);
  g_object_unref (c);
}

static bool source_event (GtkEventController *c, GtkWidget *w, QEvent *e)
{
  SourceData *sd = source_data (c);
  if (e->type () != QEvent::MouseButtonPress && e->type () != QEvent::MouseMove && e->type () != QEvent::MouseButtonRelease)
    return false;
  auto *me = static_cast<QMouseEvent *> (e);
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
  QPointF p = me->position ();
#else
  QPointF p = me->localPos ();
#endif
  guint b = me->button () == Qt::RightButton ? 3 : me->button () == Qt::MiddleButton ? 2 : 1;
  guint want = gtkqt_controller_button (c);
  if (e->type () == QEvent::MouseButtonPress) {
    if (want != 0 && want != b) return false;
    sd->pressed = true;
    sd->start = p;
    gtkqt_controller_set_current_button (c, b);
    return false;
  }
  if (e->type () == QEvent::MouseButtonRelease) { sd->pressed = false; return false; }
  if (!sd->pressed || sd->drag) return false;
  if ((p - sd->start).manhattanLength () < QApplication::startDragDistance ()) return false;
  sd->pressed = false;
  QWidget *qw = qobject_cast<QWidget *> (gtkqt_qw (w));
  if (!qw) return false;
  source_run (c, w, qw);
  return true;
}

static GType drag_source_type ()
{
  static GType t = gtkqt_controller_subtype (GTK_TYPE_EVENT_CONTROLLER, "GtkDragSource", [] (gpointer klass, gpointer) {
    GType tt = G_TYPE_FROM_CLASS (klass);
    g_signal_new_class_handler ("prepare", tt, G_SIGNAL_RUN_LAST, G_CALLBACK (source_real_prepare),
                                g_signal_accumulator_first_wins, nullptr, nullptr, GDK_TYPE_CONTENT_PROVIDER, 2,
                                G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    g_signal_new ("drag-begin", tt, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 1, GDK_TYPE_DRAG);
    g_signal_new ("drag-end", tt, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 2, GDK_TYPE_DRAG, G_TYPE_BOOLEAN);
    g_signal_new ("drag-cancel", tt, G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 2,
                  GDK_TYPE_DRAG, G_TYPE_INT);
    gtkqt_prop (klass, g_param_spec_object ("content", nullptr, nullptr, GDK_TYPE_CONTENT_PROVIDER, G_PARAM_READWRITE),
                [] (GObject *o, const GValue *v) { gtk_drag_source_set_content ((GtkDragSource *) o, (GdkContentProvider *) g_value_get_object (v)); },
                [] (GObject *o, GValue *v) { g_value_set_object (v, source_data (o)->content); });
    gtkqt_prop (klass, g_param_spec_flags ("actions", nullptr, nullptr, GDK_TYPE_DRAG_ACTION, A4_COPY, G_PARAM_READWRITE),
                [] (GObject *o, const GValue *v) { source_data (o)->actions = g_value_get_flags (v); },
                [] (GObject *o, GValue *v) { g_value_set_flags (v, source_data (o)->actions); });
  });
  return t;
}

/* ======================================================================
 * GtkDropTarget
 * ====================================================================== */
struct TargetData {
  GArray *gtypes = g_array_new (FALSE, FALSE, sizeof (GType));
  guint actions = 0;
  bool preload = false;
  GdkDrop *drop = nullptr;
  GValue value = G_VALUE_INIT;
  bool rejected = false;
  ~TargetData () { g_array_unref (gtypes); if (drop) g_object_unref (drop); if (G_IS_VALUE (&value)) g_value_unset (&value); }
};
static TargetData *target_data (gpointer c)
{
  auto *td = (TargetData *) g_object_get_data (G_OBJECT (c), "gtkqt-drop-target");
  if (!td) {
    td = new TargetData;
    g_object_set_data_full (G_OBJECT (c), "gtkqt-drop-target", td, [] (gpointer p) { delete (TargetData *) p; });
  }
  return td;
}

static GdkContentFormats *target_formats (TargetData *td)
{
  GdkContentFormatsBuilder *b = gdk_content_formats_builder_new ();
  for (guint i = 0; i < td->gtypes->len; i++) gdk_content_formats_builder_add_gtype (b, g_array_index (td->gtypes, GType, i));
  return gdk_content_formats_builder_free_to_formats (b);
}

/* the drop's value in the first of the target's types it can give */
static bool target_load_value (GtkEventController *c, TargetData *td)
{
  if (G_IS_VALUE (&td->value)) return true;
  for (guint i = 0; i < td->gtypes->len; i++) {
    GValue v = G_VALUE_INIT;
    if (drop_value (td->drop, g_array_index (td->gtypes, GType, i), &v)) {
      td->value = v;
      g_object_notify (G_OBJECT (c), "value");
      return true;
    }
  }
  return false;
}

static void target_end (GtkEventController *c, TargetData *td)
{
  bool had = G_IS_VALUE (&td->value);
  if (had) g_value_unset (&td->value);
  g_clear_object (&td->drop);
  td->rejected = false;
  if (had) g_object_notify (G_OBJECT (c), "value");
  g_object_notify (G_OBJECT (c), "current-drop");
}

static gboolean target_real_accept (GtkEventController *c, GdkDrop *drop, gpointer)
{
  TargetData *td = target_data (c);
  if (!(td->actions & drop->actions)) return FALSE;
  GdkContentFormats *mine = target_formats (td), *theirs = drop_formats (drop);
  bool ok = gdk_content_formats_match (mine, theirs);
  /* a type the drop can give even if not announced as such (text as string) */
  for (guint i = 0; !ok && i < td->gtypes->len; i++) {
    GValue v = G_VALUE_INIT;
    if (drop_value (drop, g_array_index (td->gtypes, GType, i), &v)) { ok = true; g_value_unset (&v); }
  }
  gdk_content_formats_unref (mine);
  gdk_content_formats_unref (theirs);
  return ok;
}
static guint target_real_enter (GtkEventController *c, double, double, gpointer)
{
  TargetData *td = target_data (c);
  return pick_action (td->actions & (td->drop ? td->drop->actions : 0));
}

static void answer (QDropEvent *de, guint action)
{
  Qt::DropActions qa = qt_actions (action);
  if (!qa) { de->ignore (); return; }
  Qt::DropAction one = qa & Qt::CopyAction ? Qt::CopyAction : qa & Qt::MoveAction ? Qt::MoveAction : Qt::LinkAction;
  if (!(de->possibleActions () & one)) { de->ignore (); return; }
  de->setDropAction (one);
  de->accept ();
}

static bool target_event (GtkEventController *c, GtkWidget *w, QEvent *e)
{
  QEvent::Type ty = e->type ();
  if (ty != QEvent::DragEnter && ty != QEvent::DragMove && ty != QEvent::DragLeave && ty != QEvent::Drop) return false;
  TargetData *td = target_data (c);
  g_object_ref (c);
  struct Unref { GtkEventController *c; ~Unref () { g_object_unref (c); } } keep { c };
  if (ty == QEvent::DragLeave) {
    if (td->drop && !td->rejected) g_signal_emit_by_name (c, "leave");
    target_end (c, td);
    return false;
  }
  auto *de = static_cast<QDropEvent *> (e);
#if QT_VERSION >= QT_VERSION_CHECK (6, 0, 0)
  QPointF p = de->position ();
#else
  QPointF p = de->posF ();
#endif
  if (ty == QEvent::DragEnter) {
    target_end (c, td);
    td->drop = drop_new (de->mimeData (), de->possibleActions ());
    g_object_notify (G_OBJECT (c), "current-drop");
    gboolean ok = FALSE;
    g_signal_emit_by_name (c, "accept", td->drop, &ok);
    if (!ok) { td->rejected = true; de->ignore (); return true; }
    if (td->preload) target_load_value (c, td);
    guint a = 0;
    g_signal_emit_by_name (c, "enter", p.x (), p.y (), &a);
    if (td->rejected) { de->ignore (); return true; }
    answer (de, a);
    return true;
  }
  if (!td->drop || td->rejected) { de->ignore (); return true; }
  td->drop->mime = de->mimeData ();
  if (ty == QEvent::DragMove) {
    guint a = pick_action (td->actions & td->drop->actions);
    if (g_signal_has_handler_pending (c, g_signal_lookup ("motion", G_OBJECT_TYPE (c)), 0, FALSE))
      g_signal_emit_by_name (c, "motion", p.x (), p.y (), &a);
    if (td->rejected) a = 0;
    answer (de, a);
    return true;
  }
  /* the drop */
  gboolean done = FALSE;
  if (target_load_value (c, td)) g_signal_emit_by_name (c, "drop", &td->value, p.x (), p.y (), &done);
  if (done) answer (de, pick_action (td->actions & td->drop->actions));
  else de->ignore ();
  target_end (c, td);
  (void) w;
  return true;
}

static void target_attach (GtkEventController *, GtkWidget *w)
{
  if (QWidget *qw = qobject_cast<QWidget *> (gtkqt_qw (w))) {
    qw->setAcceptDrops (true);
    if (auto *sa = qobject_cast<QAbstractScrollArea *> (qw)) sa->viewport ()->setAcceptDrops (true);
  }
}

static GType drop_target_type ()
{
  static GType t = gtkqt_controller_subtype (GTK_TYPE_EVENT_CONTROLLER, "GtkDropTarget", [] (gpointer klass, gpointer) {
    GType tt = G_TYPE_FROM_CLASS (klass);
    g_signal_new_class_handler ("accept", tt, G_SIGNAL_RUN_LAST, G_CALLBACK (target_real_accept),
                   g_signal_accumulator_first_wins, nullptr, nullptr, G_TYPE_BOOLEAN, 1, GDK_TYPE_DROP);
    g_signal_new_class_handler ("enter", tt, G_SIGNAL_RUN_LAST, G_CALLBACK (target_real_enter),
                   g_signal_accumulator_first_wins, nullptr, nullptr, GDK_TYPE_DRAG_ACTION, 2, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    g_signal_new ("motion", tt, G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_first_wins, nullptr, nullptr, GDK_TYPE_DRAG_ACTION, 2,
                  G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    g_signal_new ("leave", tt, G_SIGNAL_RUN_LAST, 0, nullptr, nullptr, nullptr, G_TYPE_NONE, 0);
    g_signal_new ("drop", tt, G_SIGNAL_RUN_LAST, 0, g_signal_accumulator_true_handled, nullptr, nullptr, G_TYPE_BOOLEAN, 3,
                  G_TYPE_VALUE, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    gtkqt_prop (klass, g_param_spec_flags ("actions", nullptr, nullptr, GDK_TYPE_DRAG_ACTION, 0, G_PARAM_READWRITE),
                [] (GObject *o, const GValue *v) { target_data (o)->actions = g_value_get_flags (v); },
                [] (GObject *o, GValue *v) { g_value_set_flags (v, target_data (o)->actions); });
    gtkqt_prop (klass, g_param_spec_boolean ("preload", nullptr, nullptr, FALSE, G_PARAM_READWRITE),
                [] (GObject *o, const GValue *v) { target_data (o)->preload = g_value_get_boolean (v); },
                [] (GObject *o, GValue *v) { g_value_set_boolean (v, target_data (o)->preload); });
    gtkqt_prop (klass, g_param_spec_boxed ("value", nullptr, nullptr, G_TYPE_VALUE, G_PARAM_READABLE), nullptr,
                [] (GObject *o, GValue *v) { TargetData *td = target_data (o); g_value_set_boxed (v, G_IS_VALUE (&td->value) ? &td->value : nullptr); });
    gtkqt_prop (klass, g_param_spec_object ("current-drop", nullptr, nullptr, GDK_TYPE_DROP, G_PARAM_READABLE), nullptr,
                [] (GObject *o, GValue *v) { g_value_set_object (v, target_data (o)->drop); });
    gtkqt_prop (klass, g_param_spec_boxed ("formats", nullptr, nullptr, GDK_TYPE_CONTENT_FORMATS, G_PARAM_READABLE), nullptr,
                [] (GObject *o, GValue *v) { g_value_take_boxed (v, target_formats (target_data (o))); });
  });
  return t;
}

extern "C" {

GType gtk_drag_source_get_type (void) { return drag_source_type (); }
GType gtk_drop_target_get_type (void) { return drop_target_type (); }

GType gdk_drag_action_get_type (void)
{
  static const GFlagsValue values[] = {
    { A4_COPY, "GDK_ACTION_COPY", "copy" }, { A4_MOVE, "GDK_ACTION_MOVE", "move" },
    { A4_LINK, "GDK_ACTION_LINK", "link" }, { A4_ASK, "GDK_ACTION_ASK", "ask" }, { 0, nullptr, nullptr } };
  static GType t = g_flags_register_static ("GdkDragAction", values);
  return t;
}

GtkDragSource *gtk_drag_source_new (void)
{
  static const GtkQtControllerHooks hooks = { source_event, nullptr, nullptr };
  return (GtkDragSource *) gtkqt_controller_new_custom (drag_source_type (), &hooks);
}
void gtk_drag_source_set_content (GtkDragSource *s, GdkContentProvider *content)
{
  SourceData *sd = source_data (s);
  if (content == sd->content) return;
  if (content) g_object_ref (content);
  if (sd->content) g_object_unref (sd->content);
  sd->content = content;
  g_object_notify (G_OBJECT (s), "content");
}
GdkContentProvider *gtk_drag_source_get_content (GtkDragSource *s) { return source_data (s)->content; }
void gtk_drag_source_set_actions (GtkDragSource *s, GdkDragAction actions)
{
  source_data (s)->actions = (guint) actions;
  g_object_notify (G_OBJECT (s), "actions");
}
GdkDragAction gtk_drag_source_get_actions (GtkDragSource *s) { return (GdkDragAction) source_data (s)->actions; }
void gtk_drag_source_set_icon (GtkDragSource *s, GdkPaintable *, int hot_x, int hot_y)
{
  /* Qt draws its own drag cursor; the hot spot is kept for a pixmap */
  if (QDrag *qd = source_data (s)->qdrag) qd->setHotSpot (QPoint (hot_x, hot_y));
}
void gtk_drag_source_drag_cancel (GtkDragSource *s)
{
  if (QDrag *qd = source_data (s)->qdrag) qd->cancel ();
}
GdkDrag *gtk_drag_source_get_drag (GtkDragSource *s) { return source_data (s)->drag; }

GtkDropTarget *gtk_drop_target_new (GType type, GdkDragAction actions)
{
  static const GtkQtControllerHooks hooks = { target_event, target_attach, nullptr };
  auto *c = (GtkDropTarget *) gtkqt_controller_new_custom (drop_target_type (), &hooks);
  TargetData *td = target_data (c);
  td->actions = (guint) actions;
  if (type != G_TYPE_INVALID) g_array_append_val (td->gtypes, type);
  return c;
}
void gtk_drop_target_set_gtypes (GtkDropTarget *t, GType *types, gsize n)
{
  TargetData *td = target_data (t);
  g_array_set_size (td->gtypes, 0);
  if (types) g_array_append_vals (td->gtypes, types, (guint) n);
  g_object_notify (G_OBJECT (t), "formats");
}
const GType *gtk_drop_target_get_gtypes (GtkDropTarget *t, gsize *n)
{
  TargetData *td = target_data (t);
  if (n) *n = td->gtypes->len;
  return td->gtypes->len ? (const GType *) td->gtypes->data : nullptr;
}
GdkContentFormats *gtk_drop_target_get_formats (GtkDropTarget *t)
{
  GdkContentFormats *f = target_formats (target_data (t));
  g_object_set_data_full (G_OBJECT (t), "gtkqt-formats", f, (GDestroyNotify) gdk_content_formats_unref);
  return f;
}
void gtk_drop_target_set_actions (GtkDropTarget *t, GdkDragAction actions) { target_data (t)->actions = (guint) actions; g_object_notify (G_OBJECT (t), "actions"); }
GdkDragAction gtk_drop_target_get_actions (GtkDropTarget *t) { return (GdkDragAction) target_data (t)->actions; }
void gtk_drop_target_set_preload (GtkDropTarget *t, gboolean preload) { target_data (t)->preload = preload; g_object_notify (G_OBJECT (t), "preload"); }
gboolean gtk_drop_target_get_preload (GtkDropTarget *t) { return target_data (t)->preload; }
GdkDrop *gtk_drop_target_get_current_drop (GtkDropTarget *t) { return target_data (t)->drop; }
GdkDrop *gtk_drop_target_get_drop (GtkDropTarget *t) { return target_data (t)->drop; }
const GValue *gtk_drop_target_get_value (GtkDropTarget *t)
{
  TargetData *td = target_data (t);
  return G_IS_VALUE (&td->value) ? &td->value : nullptr;
}
void gtk_drop_target_reject (GtkDropTarget *t) { target_data (t)->rejected = true; }

} /* extern "C" */
