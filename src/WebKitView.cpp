// GTK's headers first: GLib has a struct member called `signals`, which Qt
// makes a keyword.
#include <dlfcn.h>
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>

#include "WebKitView.h"

#include "DirectSurface.h"
#include "Settings.h"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QThreadPool>
#include <QTimer>
#include <QTimerEvent>
#include <cmath>
#include <cstdio>

static constexpr char scaleKey[] = "expedition-scale";
static constexpr char paintingKey[] = "expedition-painting";
static constexpr char shapeKey[] = "expedition-shape";
static constexpr char viewKey[] = "expedition-view";
static constexpr int awayMs = 400; // after what slides or zooms in its place

// A window that's never on screen has no scale, so on a dense screen pages would
// be drawn at half the pixels. WebKit asks GTK here; for our views, and only
// those, the answer is the scale of the Qt widget they're shown in.
extern "C" __attribute__((visibility("default"))) gint gtk_widget_get_scale_factor(GtkWidget* widget)
{
    if (const gpointer scale = g_object_get_data(G_OBJECT(widget), scaleKey))
        return GPOINTER_TO_INT(scale);
    using Function = gint (*)(GtkWidget*);
    static const auto original = reinterpret_cast<Function>(dlsym(RTLD_NEXT, "gtk_widget_get_scale_factor"));
    return original ? original(widget) : 1;
}

// What Backspace, the arrows and their like do in a text field, WebKit asks a GTK
// text field that nobody sees. GTK would look the key up by its place on the
// keyboard, which on Wayland it only knows while it's in front. The key's meaning
// is all it takes, so for keys that come from Qt, that's decided here.
static bool editingKey(GObject* field, guint key, guint state)
{
    const bool extend = state & GDK_SHIFT_MASK;
    const bool ctrl = state & GDK_CONTROL_MASK;
    const bool byWord = ctrl || (state & GDK_MOD1_MASK); // Ctrl as on Linux, Option as on a Mac
    auto move = [&](GtkMovementStep step, gint count) {
        g_signal_emit_by_name(field, "move-cursor", step, count, gboolean(extend));
        return true;
    };
    auto erase = [&](GtkDeleteType what, gint count) {
        g_signal_emit_by_name(field, "delete-from-cursor", what, count);
        return true;
    };
    switch (key)
    {
    case GDK_KEY_Left:
    case GDK_KEY_KP_Left:
        return move(byWord ? GTK_MOVEMENT_WORDS : GTK_MOVEMENT_VISUAL_POSITIONS, -1);
    case GDK_KEY_Right:
    case GDK_KEY_KP_Right:
        return move(byWord ? GTK_MOVEMENT_WORDS : GTK_MOVEMENT_VISUAL_POSITIONS, 1);
    case GDK_KEY_Up:
    case GDK_KEY_KP_Up:
        return move(byWord ? GTK_MOVEMENT_PARAGRAPHS : GTK_MOVEMENT_DISPLAY_LINES, -1);
    case GDK_KEY_Down:
    case GDK_KEY_KP_Down:
        return move(byWord ? GTK_MOVEMENT_PARAGRAPHS : GTK_MOVEMENT_DISPLAY_LINES, 1);
    case GDK_KEY_Home:
    case GDK_KEY_KP_Home:
        return move(ctrl ? GTK_MOVEMENT_BUFFER_ENDS : GTK_MOVEMENT_DISPLAY_LINE_ENDS, -1);
    case GDK_KEY_End:
    case GDK_KEY_KP_End:
        return move(ctrl ? GTK_MOVEMENT_BUFFER_ENDS : GTK_MOVEMENT_DISPLAY_LINE_ENDS, 1);
    case GDK_KEY_Page_Up:
    case GDK_KEY_KP_Page_Up:
        return !ctrl && move(GTK_MOVEMENT_PAGES, -1);
    case GDK_KEY_Page_Down:
    case GDK_KEY_KP_Page_Down:
        return !ctrl && move(GTK_MOVEMENT_PAGES, 1);
    case GDK_KEY_Delete:
    case GDK_KEY_KP_Delete:
        return erase(byWord ? GTK_DELETE_WORD_ENDS : GTK_DELETE_CHARS, 1);
    case GDK_KEY_BackSpace:
        if (byWord)
            return erase(GTK_DELETE_WORD_ENDS, -1);
        g_signal_emit_by_name(field, "backspace");
        return true;
    default:
        return false;
    }
}

extern "C" __attribute__((visibility("default"))) gboolean gtk_bindings_activate_event(
    GObject* object, GdkEventKey* event)
{
    if (event->send_event && GTK_IS_TEXT_VIEW(object))
        return editingKey(object, event->keyval, event->state);
    using Function = gboolean (*)(GObject*, GdkEventKey*);
    static const auto original = reinterpret_cast<Function>(dlsym(RTLD_NEXT, "gtk_bindings_activate_event"));
    return original ? original(object, event) : FALSE;
}

// GTK draws the view into its own window, which nobody sees. That's skipped, but
// it tells which part of the page is new.
static gboolean onDraw(GtkWidget* widget, cairo_t* cr, gpointer data)
{
    if (g_object_get_data(G_OBJECT(widget), paintingKey))
        return FALSE;
    GdkRectangle r;
    if (gdk_cairo_get_clip_rectangle(cr, &r))
        static_cast<QWidget*>(data)->update(r.x, r.y, r.width, r.height);
    return TRUE;
}

// --- The clipboard ----------------------------------------------------------------
// A Wayland compositor lets only the window in front use the clipboard. GTK's
// never is, but Qt's is. So what WebKit puts on GTK's clipboard goes on to Qt's,
// and what's on Qt's is offered on GTK's, handed over only when a page pastes.

struct SharedFormat
{
    const char* gtkName;
    const char* mimeType;
};
static constexpr SharedFormat sharedFormats[] = {
    {"UTF8_STRING", "text/plain"},
    {"text/plain;charset=utf-8", "text/plain"},
    {"text/html", "text/html"},
    {"text/uri-list", "text/uri-list"},
    {"image/png", "image/png"},
};
static bool s_passingOn = false; // one clipboard is being filled from the other

using SetWithData = gboolean (*)(
    GtkClipboard*, const GtkTargetEntry*, guint, GtkClipboardGetFunc, GtkClipboardClearFunc, gpointer);
static SetWithData originalSetWithData()
{
    static const auto original = reinterpret_cast<SetWithData>(dlsym(RTLD_NEXT, "gtk_clipboard_set_with_data"));
    return original;
}

static GtkClipboard* gtkClipboard()
{
    return gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
}

static void passToQt()
{
    auto* mime = new QMimeData;
    // In the same program GTK answers at once, without the compositor.
    for (const SharedFormat& f : sharedFormats)
    {
        if (mime->hasFormat(QLatin1String(f.mimeType)))
            continue;
        GtkSelectionData* data = gtk_clipboard_wait_for_contents(gtkClipboard(), gdk_atom_intern(f.gtkName, FALSE));
        if (!data)
            continue;
        gint length = 0;
        if (const guchar* bytes = gtk_selection_data_get_data_with_length(data, &length); bytes && length > 0)
            mime->setData(QLatin1String(f.mimeType), QByteArray(reinterpret_cast<const char*>(bytes), length));
        gtk_selection_data_free(data);
    }
    if (mime->formats().isEmpty())
    {
        delete mime;
        return;
    }
    s_passingOn = true;
    QApplication::clipboard()->setMimeData(mime);
    s_passingOn = false;
}

// WebKit copies here, whether by a key, a menu or a page's script.
extern "C" __attribute__((visibility("default"))) gboolean gtk_clipboard_set_with_data(GtkClipboard* clipboard,
    const GtkTargetEntry* targets, guint count, GtkClipboardGetFunc get, GtkClipboardClearFunc clear, gpointer data)
{
    const SetWithData original = originalSetWithData();
    if (!original)
        return FALSE;
    const gboolean done = original(clipboard, targets, count, get, clear, data);
    if (done && !s_passingOn && qApp && clipboard == gtkClipboard())
        QTimer::singleShot(0, qApp, passToQt);
    return done;
}

static void offerToGtk()
{
    if (s_passingOn)
        return;
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    QList<GtkTargetEntry> targets;
    for (guint i = 0; i < std::size(sharedFormats); ++i)
    {
        const QLatin1String type(sharedFormats[i].mimeType);
        if (mime && (mime->hasFormat(type) || (type == QLatin1String("text/plain") && mime->hasText()) ||
                        (type == QLatin1String("image/png") && mime->hasImage())))
            targets << GtkTargetEntry{const_cast<gchar*>(sharedFormats[i].gtkName), 0, i};
    }
    if (targets.isEmpty())
        return;
    s_passingOn = true;
    originalSetWithData()(gtkClipboard(), targets.constData(), guint(targets.size()),
        +[](GtkClipboard*, GtkSelectionData* selection, guint which, gpointer) {
        const QMimeData* mime = QApplication::clipboard()->mimeData();
        if (!mime)
            return;
        const QLatin1String type(sharedFormats[which].mimeType);
        QByteArray bytes;
        if (type == QLatin1String("text/plain"))
        {
            bytes = mime->text().toUtf8();
            gtk_selection_data_set_text(selection, bytes.constData(), gint(bytes.size()));
            return;
        }
        else if (type == QLatin1String("image/png") && !mime->hasFormat(type))
        {
            QBuffer png(&bytes);
            png.open(QIODevice::WriteOnly);
            qvariant_cast<QImage>(mime->imageData()).save(&png, "PNG");
        }
        else
        {
            bytes = mime->data(type);
        }
        gtk_selection_data_set(selection, gtk_selection_data_get_target(selection), 8,
            reinterpret_cast<const guchar*>(bytes.constData()), gint(bytes.size()));
    }, +[](GtkClipboard*, gpointer) {}, nullptr);
    s_passingOn = false;
}

void WebKitView::joinClipboards()
{
    QObject::connect(QApplication::clipboard(), &QClipboard::dataChanged, qApp, offerToGtk);
    offerToGtk();
}

// --- Passing on what the user does --------------------------------------------------

static guint modifiers(Qt::KeyboardModifiers m, Qt::MouseButtons b)
{
    guint state = 0;
    if (m & Qt::ShiftModifier)
        state |= GDK_SHIFT_MASK;
    if (m & Qt::ControlModifier)
        state |= GDK_CONTROL_MASK;
    if (m & Qt::AltModifier)
        state |= GDK_MOD1_MASK;
    if (m & Qt::MetaModifier)
        state |= GDK_SUPER_MASK | GDK_META_MASK;
    if (m & Qt::GroupSwitchModifier)
        state |= GDK_MOD5_MASK;
    if (b & Qt::LeftButton)
        state |= GDK_BUTTON1_MASK;
    if (b & Qt::MiddleButton)
        state |= GDK_BUTTON2_MASK;
    if (b & Qt::RightButton)
        state |= GDK_BUTTON3_MASK;
    return state;
}

static guint32 now()
{
    return guint32(g_get_monotonic_time() / 1000);
}

// Sends `event` to the view and frees it.
static void deliver(WebKitWebView* web, GdkEvent* event, bool keyboard)
{
    GtkWidget* widget = GTK_WIDGET(web);
    event->any.window = GDK_WINDOW(g_object_ref(gtk_widget_get_window(widget)));
    event->any.send_event = TRUE;
    if (GdkSeat* seat = gdk_display_get_default_seat(gtk_widget_get_display(widget)))
        if (GdkDevice* device = keyboard ? gdk_seat_get_keyboard(seat) : gdk_seat_get_pointer(seat))
            gdk_event_set_device(event, device);
    gtk_widget_event(widget, event);
    gdk_event_free(event);
}

WebKitView::WebKitView(WebKitWebView* web, QWidget* parent) : QWidget(parent), m_web(web)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_InputMethodEnabled);
    m_awayTimer.setSingleShot(true);
    m_awayTimer.setInterval(awayMs);
    connect(&m_awayTimer, &QTimer::timeout, this, &WebKitView::putAway);
    m_window = DirectSurface::available() ? gtk_window_new(GTK_WINDOW_TOPLEVEL) : gtk_offscreen_window_new();
    g_object_set_data(G_OBJECT(web), viewKey, static_cast<QWidget*>(this));
    gtk_container_add(GTK_CONTAINER(m_window), GTK_WIDGET(web));
    gtk_widget_show(GTK_WIDGET(web));
    if (DirectSurface::available())
    {
        gtk_window_set_decorated(GTK_WINDOW(m_window), FALSE);
        gtk_widget_realize(m_window);
        m_direct = std::make_unique<DirectSurface>(m_window, this);
        gtk_widget_realize(GTK_WIDGET(web));
        logPictures();
        return;
    }
    g_object_set_data(G_OBJECT(web), scaleKey, GINT_TO_POINTER(1));
    g_signal_connect(web, "draw", G_CALLBACK(onDraw), static_cast<QWidget*>(this));
    gtk_widget_realize(GTK_WIDGET(web));
}

WebKitView::~WebKitView()
{
    g_signal_handlers_disconnect_by_data(m_web, static_cast<QWidget*>(this));
    g_object_set_data(G_OBJECT(m_web), viewKey, nullptr);
    m_awayTimer.stop();
    m_direct.reset();
    gtk_widget_destroy(m_window);
}

void WebKitView::fit()
{
    if (m_direct)
    {
        if (width() < 1 || height() < 1)
            return;
        gtk_widget_set_size_request(GTK_WIDGET(m_web), width(), height());
        gtk_window_resize(GTK_WINDOW(m_window), width(), height());
        m_direct->place();
        update();
        return;
    }
    // GTK knows whole scales only. In between, the next larger is scaled down.
    const int scale = qMax(1, int(std::ceil(devicePixelRatioF())));
    if (GPOINTER_TO_INT(g_object_get_data(G_OBJECT(m_web), scaleKey)) != scale)
    {
        g_object_set_data(G_OBJECT(m_web), scaleKey, GINT_TO_POINTER(scale));
        g_object_notify(G_OBJECT(m_web), "scale-factor");
    }
    if (width() < 1 || height() < 1)
        return;
    const QSize pixels = size() * scale;
    if (m_picture.size() != pixels)
    {
        QImage next(pixels, QImage::Format_RGB32);
        next.setDevicePixelRatio(scale);
        next.fill(Qt::white);
        if (!m_picture.isNull())
        {
            // Until the page is laid out anew, its old picture is better than nothing.
            QPainter p(&next);
            p.drawImage(0, 0, m_picture);
        }
        m_picture = next;
    }
    gtk_widget_set_size_request(GTK_WIDGET(m_web), width(), height());
    gtk_window_resize(GTK_WINDOW(m_window), width(), height());
    update();
}

void WebKitView::resizeEvent(QResizeEvent*)
{
    fit();
}

void WebKitView::moveEvent(QMoveEvent*)
{
    if (m_direct)
        m_direct->place();
}

// The page as it is. With a surface of its own it's drawn once more for this.
QImage WebKitView::picture()
{
    if (!m_direct || !gtk_widget_get_mapped(GTK_WIDGET(m_web)))
        return m_picture.isNull() ? QImage::fromData(m_kept, "JPG") : m_picture;
    const int scale = gtk_widget_get_scale_factor(GTK_WIDGET(m_web));
    QImage out(size() * scale, QImage::Format_RGB32);
    if (out.isNull())
        return {};
    out.fill(Qt::white);
    cairo_surface_t* surface = cairo_image_surface_create_for_data(
        out.bits(), CAIRO_FORMAT_RGB24, out.width(), out.height(), int(out.bytesPerLine()));
    cairo_surface_set_device_scale(surface, scale, scale);
    cairo_t* cr = cairo_create(surface);
    gtk_widget_draw(GTK_WIDGET(m_web), cr);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return out;
}

void WebKitView::showEvent(QShowEvent*)
{
    fit();
    m_awayTimer.stop();
    if (m_direct)
        m_direct->show();
    else
        gtk_widget_show(m_window);
    emit shown();
}

void WebKitView::hideEvent(QHideEvent*)
{
    m_glideTimer.stop();
    // Pages in tabs behind notice that they're hidden, and rest.
    if (m_direct)
    {
        // It lies below the window: until that has drawn what comes instead, there
        // would be a hole.
        window()->isVisible() ? m_awayTimer.start() : putAway();
    }
    else
    {
        gtk_widget_hide(m_window);
    }
    emit hidden();
}

// Once hidden there's nothing to take a picture of; the small one is for the overview
// of all tabs, and packed, as there may be many. That takes a while, so it's done
// beside.
void WebKitView::putAway()
{
    static constexpr int keptWidth = 1200;
    static constexpr int quality = 88;
    const QImage now = picture();
    m_direct->hide();
    if (now.isNull())
        return;
    m_picture = now; // until it's packed
    QThreadPool::globalInstance()->start([now, view = QPointer<WebKitView>(this)] {
        QByteArray kept;
        QBuffer packed(&kept);
        packed.open(QIODevice::WriteOnly);
        (now.width() > keptWidth ? now.scaledToWidth(keptWidth, Qt::SmoothTransformation) : now)
            .save(&packed, "JPG", quality);
        QMetaObject::invokeMethod(qApp, [now, kept, view] {
            if (!view)
                return;
            view->m_kept = kept;
            // Unless there's a newer one by now.
            if (view->m_picture.cacheKey() == now.cacheKey())
                view->m_picture = {};
        });
    });
}

bool WebKitView::event(QEvent* e)
{
    if (e->type() == QEvent::DevicePixelRatioChange)
        fit();
    if (e->type() == QEvent::NativeGesture)
    {
        auto* g = static_cast<QNativeGestureEvent*>(e);
        if (g->gestureType() == Qt::ZoomNativeGesture)
        {
            webkit_web_view_set_zoom_level(
                m_web, qBound(0.5, webkit_web_view_get_zoom_level(m_web) * (1 + g->value()), 3.0));
            return true;
        }
    }
    return QWidget::event(e);
}

void WebKitView::paintEvent(QPaintEvent* e)
{
    if (m_direct)
    {
        // The hole the page shows through. The window may have come on screen, or
        // changed its surface, since the last time.
        QPainter p(this);
        p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.fillRect(e->rect(), Qt::transparent);
        p.end();
        m_direct->show();
        return;
    }
    if (m_picture.isNull())
        return;
    // GTK lays out on its own time, and draws nothing before it has.
    if (gtk_widget_get_mapped(GTK_WIDGET(m_web)))
        gtk_container_check_resize(GTK_CONTAINER(m_window));
    const QRect part = e->region().boundingRect().intersected(rect());
    cairo_surface_t* surface = cairo_image_surface_create_for_data(
        m_picture.bits(), CAIRO_FORMAT_RGB24, m_picture.width(), m_picture.height(), int(m_picture.bytesPerLine()));
    const double scale = m_picture.devicePixelRatio();
    cairo_surface_set_device_scale(surface, scale, scale);
    cairo_t* cr = cairo_create(surface);
    cairo_rectangle(cr, part.x(), part.y(), part.width(), part.height());
    cairo_clip(cr);
    g_object_set_data(G_OBJECT(m_web), paintingKey, GINT_TO_POINTER(1));
    gtk_widget_draw(GTK_WIDGET(m_web), cr);
    g_object_set_data(G_OBJECT(m_web), paintingKey, nullptr);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);

    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QRectF(part), m_picture,
        QRectF(part.x() * scale, part.y() * scale, part.width() * scale, part.height() * scale));
}

void WebKitView::passFocus(bool in)
{
    if (in)
        gtk_widget_grab_focus(GTK_WIDGET(m_web));
    // First the window, then the view: a view counts as in front only if its window does.
    for (GtkWidget* w : {m_window, GTK_WIDGET(m_web)})
    {
        if (!gtk_widget_get_window(w))
            continue;
        GdkEvent* event = gdk_event_new(GDK_FOCUS_CHANGE);
        event->focus_change.window = GDK_WINDOW(g_object_ref(gtk_widget_get_window(w)));
        event->focus_change.in = in;
        gtk_widget_send_focus_change(w, event);
        gdk_event_free(event);
    }
}

void WebKitView::focusInEvent(QFocusEvent*)
{
    passFocus(true);
}

void WebKitView::focusOutEvent(QFocusEvent* e)
{
    // A menu of the page's own doesn't take the page's focus.
    if (e->reason() != Qt::PopupFocusReason)
        passFocus(false);
}

bool WebKitView::focusNextPrevChild(bool)
{
    return false;
} // Tab belongs to the page

void WebKitView::passButton(QMouseEvent* e, bool pressed, int clicks)
{
    static const QHash<Qt::MouseButton, guint> numbers = {
        {Qt::LeftButton, 1}, {Qt::MiddleButton, 2}, {Qt::RightButton, 3}};
    const guint number = numbers.value(e->button());
    if (!number)
    {
        if (pressed && e->button() == Qt::BackButton)
            webkit_web_view_go_back(m_web);
        else if (pressed && e->button() == Qt::ForwardButton)
            webkit_web_view_go_forward(m_web);
        return;
    }
    // GTK reports the buttons held before the event, Qt those after it.
    Qt::MouseButtons held = e->buttons();
    held.setFlag(e->button(), !pressed);
    const GdkEventType type = !pressed      ? GDK_BUTTON_RELEASE
                              : clicks == 2 ? GDK_2BUTTON_PRESS
                              : clicks >= 3 ? GDK_3BUTTON_PRESS
                                            : GDK_BUTTON_PRESS;
    GdkEvent* event = gdk_event_new(type);
    event->button.time = now();
    event->button.x = e->position().x();
    event->button.y = e->position().y();
    event->button.x_root = e->globalPosition().x();
    event->button.y_root = e->globalPosition().y();
    event->button.button = number;
    event->button.state = modifiers(e->modifiers(), held);
    deliver(m_web, event, false);
}

void WebKitView::mousePressEvent(QMouseEvent* e)
{
    m_glideTimer.stop();
    // The third click of three comes as an ordinary one shortly after the second.
    m_clicks = m_clicks == 2 ? 3 : 1;
    if (m_clicks == 3)
        passButton(e, true, 1);
    passButton(e, true, m_clicks);
}

void WebKitView::mouseDoubleClickEvent(QMouseEvent* e)
{
    m_clicks = 2;
    passButton(e, true, 1);
    passButton(e, true, 2);
    QTimer::singleShot(QApplication::doubleClickInterval(), this, [this] {
        if (m_clicks == 2)
            m_clicks = 0;
    });
}

void WebKitView::mouseReleaseEvent(QMouseEvent* e)
{
    passButton(e, false, 1);
}

void WebKitView::mouseMoveEvent(QMouseEvent* e)
{
    if (e->buttons() == Qt::NoButton)
        m_clicks = m_clicks == 2 ? 2 : 0;
    GdkEvent* event = gdk_event_new(GDK_MOTION_NOTIFY);
    event->motion.time = now();
    event->motion.x = e->position().x();
    event->motion.y = e->position().y();
    event->motion.x_root = e->globalPosition().x();
    event->motion.y_root = e->globalPosition().y();
    event->motion.state = modifiers(e->modifiers(), e->buttons());
    deliver(m_web, event, false);
}

void WebKitView::leaveEvent(QEvent*)
{
    GdkEvent* event = gdk_event_new(GDK_LEAVE_NOTIFY);
    event->crossing.time = now();
    event->crossing.x = event->crossing.y = -1;
    event->crossing.mode = GDK_CROSSING_NORMAL;
    event->crossing.detail = GDK_NOTIFY_ANCESTOR;
    deliver(m_web, event, false);
}

// WebKit sets the pointer's shape on GDK's window. Ours is another, so the shape is
// noted by name when it's made, and passed on when it's set.
extern "C" __attribute__((visibility("default"))) GdkCursor* gdk_cursor_new_from_name(
    GdkDisplay* display, const gchar* name)
{
    using Function = GdkCursor* (*)(GdkDisplay*, const gchar*);
    static const auto original = reinterpret_cast<Function>(dlsym(RTLD_NEXT, "gdk_cursor_new_from_name"));
    // Not every cursor theme has every name; the shape is wanted all the same.
    GdkCursor* cursor = original ? original(display, name) : nullptr;
    if (!cursor && original)
        cursor = original(display, "default");
    if (cursor)
        g_object_set_data_full(G_OBJECT(cursor), shapeKey, g_strdup(name), g_free);
    return cursor;
}

static QCursor cursorOf(GdkCursor* cursor)
{
    if (!cursor)
        return Qt::ArrowCursor;
    static const QHash<QByteArray, Qt::CursorShape> shapes = {
        {"default", Qt::ArrowCursor},
        {"pointer", Qt::PointingHandCursor},
        {"text", Qt::IBeamCursor},
        {"vertical-text", Qt::IBeamCursor},
        {"crosshair", Qt::CrossCursor},
        {"cell", Qt::CrossCursor},
        {"wait", Qt::WaitCursor},
        {"progress", Qt::BusyCursor},
        {"help", Qt::WhatsThisCursor},
        {"move", Qt::SizeAllCursor},
        {"all-scroll", Qt::SizeAllCursor},
        {"grab", Qt::OpenHandCursor},
        {"grabbing", Qt::ClosedHandCursor},
        {"not-allowed", Qt::ForbiddenCursor},
        {"no-drop", Qt::ForbiddenCursor},
        {"copy", Qt::DragCopyCursor},
        {"alias", Qt::DragLinkCursor},
        {"e-resize", Qt::SizeHorCursor},
        {"w-resize", Qt::SizeHorCursor},
        {"ew-resize", Qt::SizeHorCursor},
        {"col-resize", Qt::SplitHCursor},
        {"n-resize", Qt::SizeVerCursor},
        {"s-resize", Qt::SizeVerCursor},
        {"ns-resize", Qt::SizeVerCursor},
        {"row-resize", Qt::SplitVCursor},
        {"ne-resize", Qt::SizeBDiagCursor},
        {"sw-resize", Qt::SizeBDiagCursor},
        {"nesw-resize", Qt::SizeBDiagCursor},
        {"nw-resize", Qt::SizeFDiagCursor},
        {"se-resize", Qt::SizeFDiagCursor},
        {"nwse-resize", Qt::SizeFDiagCursor},
        {"none", Qt::BlankCursor},
    };
    if (const auto* name = static_cast<const char*>(g_object_get_data(G_OBJECT(cursor), shapeKey)))
        return shapes.value(name, Qt::ArrowCursor);
    if (gdk_cursor_get_cursor_type(cursor) == GDK_BLANK_CURSOR)
        return Qt::BlankCursor;
    // A picture of the page's own.
    gdouble x = 0, y = 0;
    cairo_surface_t* surface = gdk_cursor_get_surface(cursor, &x, &y);
    if (!surface)
        return Qt::ArrowCursor;
    QCursor out(Qt::ArrowCursor);
    if (cairo_surface_get_type(surface) == CAIRO_SURFACE_TYPE_IMAGE && cairo_image_surface_get_width(surface) > 0)
    {
        const QImage image(cairo_image_surface_get_data(surface), cairo_image_surface_get_width(surface),
            cairo_image_surface_get_height(surface), cairo_image_surface_get_stride(surface),
            QImage::Format_ARGB32_Premultiplied);
        out = QCursor(QPixmap::fromImage(image.copy()), int(x), int(y));
    }
    cairo_surface_destroy(surface);
    return out;
}

extern "C" __attribute__((visibility("default"))) void gdk_window_set_cursor(GdkWindow* window, GdkCursor* cursor)
{
    using Function = void (*)(GdkWindow*, GdkCursor*);
    static const auto original = reinterpret_cast<Function>(dlsym(RTLD_NEXT, "gdk_window_set_cursor"));
    if (original)
        original(window, cursor);
    gpointer widget = nullptr;
    gdk_window_get_user_data(window, &widget);
    if (widget)
        if (auto* view = static_cast<QWidget*>(g_object_get_data(G_OBJECT(widget), viewKey)))
            view->setCursor(cursorOf(cursor));
}

// WebKit smooths a wheel's notches out, but follows a touchpad to the pixel. It
// goes by the device an event came from. GDK may not know of any (DirectSurface),
// so there are two of our own, which can only say what they are.
static GdkDevice* deviceFor(GdkInputSource source)
{
    static const GType type = [] {
        GTypeQuery device;
        g_type_query(GDK_TYPE_DEVICE, &device);
        return g_type_register_static_simple(GDK_TYPE_DEVICE, "ExpeditionDevice", device.class_size, nullptr,
            device.instance_size, nullptr, GTypeFlags(0));
    }();
    static QHash<int, GdkDevice*> devices;
    GdkDevice*& device = devices[source];
    if (!device)
        device = GDK_DEVICE(g_object_new(type, "display", gdk_display_get_default(), "name", "Expedition", "type",
            GDK_DEVICE_TYPE_SLAVE, "input-source", source, "input-mode", GDK_MODE_SCREEN, "has-cursor", FALSE,
            nullptr));
    return device;
}

static void passScroll(
    WebKitWebView* web, GdkInputSource source, const QPointF& notches, const QPointF& at, guint state)
{
    GdkEvent* event = gdk_event_new(GDK_SCROLL);
    event->scroll.time = now();
    event->scroll.direction = GDK_SCROLL_SMOOTH;
    event->scroll.x = at.x();
    event->scroll.y = at.y();
    event->scroll.state = state;
    event->scroll.delta_x = notches.x();
    event->scroll.delta_y = notches.y();
    gdk_event_set_source_device(event, deviceFor(source));
    deliver(web, event, false);
}

// Distances as in Firefox: four pixels for each one the fingers move, and three
// lines, doubled, for each notch of a wheel. The user can have more or less of it.
static constexpr double touchpadGain = 4;
static constexpr double notchPixels = 111;
static constexpr int paceWindowMs = 50;

static double gainAsAsked()
{
    return qBound(25, Settings::number("ScrollSpeed"), 400) / 100.0;
}

QPointF WebKitView::speedOf(QPointF Step::* way) const
{
    // The first step only says when it all began; its way was gone before that.
    QPointF sum;
    for (qsizetype i = 1; i < m_steps.size(); ++i)
        sum += m_steps[i].*way;
    return m_steps.size() < 2 ? QPointF() : sum / double(qMax<qint64>(1, m_steps.last().when - m_steps.first().when));
}

// For finding out why scrolling isn't smooth: one line for each event and picture.
static bool logsScrolling()
{
    static const bool on = qEnvironmentVariableIsSet("EXPEDITION_SCROLL_LOG");
    return on;
}

static double sinceStart()
{
    static const qint64 start = g_get_monotonic_time();
    return double(g_get_monotonic_time() - start) / 1000;
}

void WebKitView::logPictures()
{
    if (!logsScrolling())
        return;
    static double began = 0;
    GdkFrameClock* clock = gtk_widget_get_frame_clock(m_window);
    g_signal_connect(
        clock, "before-paint", G_CALLBACK(+[](GdkFrameClock*, gpointer) { began = sinceStart(); }), nullptr);
    g_signal_connect(clock, "after-paint", G_CALLBACK(+[](GdkFrameClock*, gpointer) {
        fprintf(stderr, "F %.1f paint %.1f\n", began, sinceStart() - began);
    }),
        nullptr);
    fprintf(stderr, "scale %d, %s\n", gtk_widget_get_scale_factor(m_window), m_direct ? "own surface" : "copied");
}

// WebKit moves a page by this much for each notch it's told of: more in a tall window.
static double webKitNotch(int height)
{
    return std::pow(qMax(1, height), 2 / 3.0);
}

void WebKitView::wheelEvent(QWheelEvent* e)
{
    e->accept();
    if (logsScrolling())
        fprintf(stderr, "E %.1f at %llu phase %d finger %d %d angle %d\n", sinceStart(),
            (unsigned long long)e->timestamp(), int(e->phase()), e->pixelDelta().x(), e->pixelDelta().y(),
            e->angleDelta().y());
    if (e->modifiers() & Qt::ControlModifier)
    {
        if (e->angleDelta().y() != 0)
            webkit_web_view_set_zoom_level(
                m_web, qBound(0.5, webkit_web_view_get_zoom_level(m_web) * std::pow(1.001, e->angleDelta().y()), 3.0));
        return;
    }
    if (e->pixelDelta().isNull() && e->angleDelta().isNull())
    {
        if (e->phase() == Qt::ScrollEnd)
            glide();
        else
            stopGliding(); // fingers put down stop the page
        return;
    }
    if (e->phase() == Qt::NoScrollPhase || e->pixelDelta().isNull())
    {
        // A wheel: WebKit takes its notches and smooths them out by itself.
        static constexpr double anglePerNotch = 120;
        const QPointF turned = QPointF(e->angleDelta()) / anglePerNotch;
        m_glideTimer.stop();
        passScroll(m_web, GDK_SOURCE_MOUSE, -turned * (notchPixels / webKitNotch(height()) * gainAsAsked()),
            e->position(), modifiers(e->modifiers(), e->buttons()));
        return;
    }
    const qint64 when = e->timestamp() > 0 ? qint64(e->timestamp()) : g_get_monotonic_time() / 1000;
    if (e->phase() == Qt::ScrollBegin || m_glideTimer.isActive())
    {
        stopGliding();
        m_steps.clear();
        m_rest = QPointF();
    }
    const QPointF finger(e->pixelDelta());
    m_steps << Step{when, finger, {}};
    while (m_steps.size() > 2 && when - m_steps.first().when > paceWindowMs)
        m_steps.removeFirst();
    const QPointF page = finger * touchpadGain * gainAsAsked();
    m_steps.last().page = page;
    m_rest += page;
    const QPointF whole(std::trunc(m_rest.x()), std::trunc(m_rest.y()));
    m_rest -= whole;
    if (!whole.isNull())
        scrollBy(whole, e->position(), e->modifiers());
    m_glideAt = e->position();
    m_glideFrom = g_get_monotonic_time() / 1000;
    if (e->phase() == Qt::ScrollEnd)
        glide();
}

void WebKitView::scrollBy(const QPointF& pixels, const QPointF& at, Qt::KeyboardModifiers keys)
{
    // WebKit counts in steps of this many pixels for a touchpad. For a wheel, it
    // depends on the window's size.
    static constexpr double step = 40;
    passScroll(m_web, GDK_SOURCE_TOUCHPAD, -pixels / step, at, modifiers(keys, Qt::NoButton));
}

// Wayland says when the fingers leave the touchpad and nothing more. On a Mac the
// page glides on from there, by this much less for each millisecond, as in Firefox.
static constexpr double slowing = 0.998;
static constexpr double slowest = 0.02;
static constexpr double fastest = 20;
static constexpr double leastToCarry = 0.3;
static constexpr int pauseMs = 50;
static constexpr int glideStepMs = 8;

void WebKitView::stopGliding()
{
    // What's left of the speed, for a swipe that follows right away.
    m_carried = m_glideTimer.isActive() ? m_speed : QPointF();
    m_carriedAt = g_get_monotonic_time() / 1000;
    m_glideTimer.stop();
}

void WebKitView::glide()
{
    const qint64 now = g_get_monotonic_time() / 1000;
    const qint64 idle = now - m_glideFrom; // since the fingers last moved
    if (m_steps.size() < 3 || idle > pauseMs)
    {
        m_steps.clear();
        return; // a touch only, or the fingers had stopped before they left
    }
    // On from the speed the page had last, never faster: fingers slow down before
    // they leave, and speeding up again then looks like a jolt. So it's the lesser
    // of the speed over the last steps and that of the very last ones, with the
    // time since then counted in.
    const auto lately = [this, idle](qsizetype steps) {
        const qsizetype first = qMax<qsizetype>(0, m_steps.size() - 1 - steps);
        QPointF way;
        for (qsizetype i = first + 1; i < m_steps.size(); ++i)
            way += m_steps[i].page;
        return way / double(qMax<qint64>(1, m_steps.last().when - m_steps[first].when + idle));
    };
    const auto length = [](const QPointF& p) { return std::hypot(p.x(), p.y()); };
    m_speed = lately(m_steps.size());
    if (const QPointF last = lately(2); length(last) < length(m_speed))
        m_speed = last;
    // Fingers that rested for a moment have as good as stopped the page.
    static constexpr double restMs = 16;
    m_speed *= qBound(0.0, 1 - (double(idle) - restMs) / (pauseMs - restMs), 1.0);
    // Swipe after swipe adds up, as on a Mac.
    static constexpr int followsMs = 400;
    static constexpr double carriedShare = 1;
    if (length(m_speed) > leastToCarry && now - m_carriedAt < followsMs && QPointF::dotProduct(m_carried, m_speed) > 0)
        m_speed += m_carried * carriedShare;
    m_carried = QPointF();
    if (logsScrolling())
        fprintf(stderr, "G %.1f speed %.2f, finger %.2f, idle %lld\n", sinceStart(), length(m_speed),
            length(speedOf(&Step::finger)), (long long)idle);
    m_steps.clear();
    m_speed = QPointF(qBound(-fastest, m_speed.x(), fastest), qBound(-fastest, m_speed.y(), fastest));
    // Going down a page is never quite straight; the lesser direction is let go.
    if (std::abs(m_speed.x()) < std::abs(m_speed.y()) / 2)
        m_speed.setX(0);
    else if (std::abs(m_speed.y()) < std::abs(m_speed.x()) / 2)
        m_speed.setY(0);
    m_rest = QPointF();
    m_glided = now;
    m_glideTimer.start(glideStepMs, Qt::PreciseTimer, this);
}

void WebKitView::timerEvent(QTimerEvent* e)
{
    if (e->timerId() != m_glideTimer.timerId())
    {
        QWidget::timerEvent(e);
        return;
    }
    const qint64 now = g_get_monotonic_time() / 1000;
    const double ms = double(now - m_glided);
    m_glided = now;
    // The way gone while the speed falls: its sum over these milliseconds.
    const double kept = std::pow(slowing, ms);
    m_rest += m_speed * (1 - kept) / -std::log(slowing);
    m_speed *= kept;
    const QPointF whole(std::trunc(m_rest.x()), std::trunc(m_rest.y()));
    if (!whole.isNull())
    {
        if (logsScrolling())
            fprintf(stderr, "S %.1f %d\n", sinceStart(), int(whole.y()));
        m_rest -= whole;
        scrollBy(whole, m_glideAt, Qt::NoModifier);
    }
    if (std::hypot(m_speed.x(), m_speed.y()) < slowest)
        m_glideTimer.stop();
}

void WebKitView::passKey(QKeyEvent* e, bool pressed)
{
    guint keyval = e->nativeVirtualKey();
    if (!keyval && !e->text().isEmpty())
        keyval = gdk_unicode_to_keyval(e->text().at(0).unicode());
    if (!keyval)
        return;
    GdkEvent* event = gdk_event_new(pressed ? GDK_KEY_PRESS : GDK_KEY_RELEASE);
    event->key.time = now();
    event->key.keyval = keyval;
    event->key.hardware_keycode = guint16(e->nativeScanCode());
    event->key.state = modifiers(e->modifiers(), Qt::NoButton);
    if (e->modifiers() & Qt::KeypadModifier)
        event->key.is_modifier = 0;
    deliver(m_web, event, true);
}

void WebKitView::keyPressEvent(QKeyEvent* e)
{
    passKey(e, true);
}
void WebKitView::keyReleaseEvent(QKeyEvent* e)
{
    passKey(e, false);
}

// Letters put together from several keys (´ and e) reach us as text.
void WebKitView::typeText(const QString& text)
{
    for (const uint c : text.toUcs4())
        for (const GdkEventType type : {GDK_KEY_PRESS, GDK_KEY_RELEASE})
        {
            GdkEvent* event = gdk_event_new(type);
            event->key.time = now();
            event->key.keyval = gdk_unicode_to_keyval(c);
            deliver(m_web, event, true);
        }
}

void WebKitView::inputMethodEvent(QInputMethodEvent* e)
{
    typeText(e->commitString());
    e->accept();
}

QVariant WebKitView::inputMethodQuery(Qt::InputMethodQuery query) const
{
    if (query == Qt::ImEnabled)
        return true;
    return QWidget::inputMethodQuery(query);
}
