// GTK's headers first, see WebKitView.cpp.
#include <dlfcn.h>
#include <gtk/gtk.h>
#ifdef GDK_WINDOWING_WAYLAND
#include <gdk/gdkwayland.h>
#include <wayland-client.h>
#endif

#include "DirectSurface.h"

#include <QGuiApplication>
#include <QWidget>
#include <QWindow>
#include <cstring>
#include <qpa/qplatformnativeinterface.h>

#ifdef GDK_WINDOWING_WAYLAND
static wl_display* s_lent = nullptr;
static bool s_lending = false;
static wl_compositor* s_compositor = nullptr;
static wl_subcompositor* s_subcompositor = nullptr;

// GTK asks for a connection of its own; while lending, it gets Qt's.
extern "C" __attribute__((visibility("default"))) wl_display* wl_display_connect(const char* name)
{
    if (s_lending && s_lent)
        return s_lent;
    using Function = wl_display* (*)(const char*);
    static const auto original = reinterpret_cast<Function>(dlsym(RTLD_NEXT, "wl_display_connect"));
    return original ? original(name) : nullptr;
}

// What GTK isn't told of. It would take Qt's windows for its own when the pointer
// enters them, and the two would fight over keyboard and clipboard.
static bool keptFromGtk(const char* interface)
{
    for (const char* name : {"wl_seat", "wl_data_device_manager", "zwp_primary_selection_device_manager_v1",
             "gtk_primary_selection_device_manager", "zwp_tablet_manager_v2", "zwp_pointer_gestures_v1",
             "zwp_text_input_manager_v3", "gtk_shell1"})
        if (!qstrcmp(interface, name))
            return true;
    return false;
}

// Called for every copy, and trusts that there is a clipboard to offer things on.
// On the lent connection there's none; WebKitView hands what's copied to Qt.
extern "C" __attribute__((visibility("default"))) void gdk_wayland_selection_add_targets_libgtk_only(
    GdkWindow* window, GdkAtom selection, guint count, GdkAtom* targets)
{
    if (s_lent)
        return;
    using Function = void (*)(GdkWindow*, GdkAtom, guint, GdkAtom*);
    static const auto original =
        reinterpret_cast<Function>(dlsym(RTLD_NEXT, "gdk_wayland_selection_add_targets_libgtk_only"));
    if (original)
        original(window, selection, count, targets);
}

struct Relay
{
    const wl_registry_listener* listener;
    void* data;
};

extern "C" __attribute__((visibility("default"))) int wl_proxy_add_listener(
    wl_proxy* proxy, void (**implementation)(void), void* data)
{
    using Function = int (*)(wl_proxy*, void (**)(void), void*);
    static const auto original = reinterpret_cast<Function>(dlsym(RTLD_NEXT, "wl_proxy_add_listener"));
    if (!s_lending || qstrcmp(wl_proxy_get_class(proxy), "wl_registry"))
        return original(proxy, implementation, data);
    static const wl_registry_listener filter = {
        [](void* relay, wl_registry* registry, uint32_t id, const char* interface, uint32_t version) {
        const auto* r = static_cast<Relay*>(relay);
        if (!keptFromGtk(interface))
            r->listener->global(r->data, registry, id, interface, version);
    },
        [](void* relay, wl_registry* registry, uint32_t id) {
        const auto* r = static_cast<Relay*>(relay);
        r->listener->global_remove(r->data, registry, id);
    },
    };
    // Lives as long as the connection, which is as long as the program.
    auto* relay = new Relay{reinterpret_cast<const wl_registry_listener*>(implementation), data};
    return original(proxy, reinterpret_cast<void (**)(void)>(const_cast<wl_registry_listener*>(&filter)), relay);
}

static wl_surface* surfaceOf(const QWidget* widget)
{
    QWindow* window = widget->window()->windowHandle();
    if (!window || !window->handle())
        return nullptr;
    return static_cast<wl_surface*>(
        QGuiApplication::platformNativeInterface()->nativeResourceForWindow("surface", window));
}

bool DirectSurface::lendConnection()
{
    if (!QGuiApplication::platformName().startsWith(QLatin1String("wayland")) ||
        qEnvironmentVariableIsSet("EXPEDITION_COPY"))
        return false;
    QPlatformNativeInterface* native = QGuiApplication::platformNativeInterface();
    auto* display = static_cast<wl_display*>(native->nativeResourceForIntegration("wl_display"));
    if (!display)
        return false;

    // Asked on a queue of its own, so nothing meant for Qt is handled here.
    wl_event_queue* queue = wl_display_create_queue(display);
    auto* wrapper = static_cast<wl_display*>(wl_proxy_create_wrapper(display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(wrapper), queue);
    wl_registry* registry = wl_display_get_registry(wrapper);
    wl_proxy_wrapper_destroy(wrapper);
    static const wl_registry_listener listener = {
        [](void*, wl_registry* r, uint32_t id, const char* interface, uint32_t) {
        if (!qstrcmp(interface, wl_compositor_interface.name))
            s_compositor = static_cast<wl_compositor*>(wl_registry_bind(r, id, &wl_compositor_interface, 1));
        else if (!qstrcmp(interface, wl_subcompositor_interface.name))
            s_subcompositor = static_cast<wl_subcompositor*>(wl_registry_bind(r, id, &wl_subcompositor_interface, 1));
    },
        [](void*, wl_registry*, uint32_t) {},
    };
    wl_registry_add_listener(registry, &listener, nullptr);
    wl_display_roundtrip_queue(display, queue);
    if (s_compositor)
        wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(s_compositor), nullptr);
    if (s_subcompositor)
        wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(s_subcompositor), nullptr);
    wl_registry_destroy(registry);
    wl_event_queue_destroy(queue);
    if (!s_compositor || !s_subcompositor)
        return false;
    s_lent = display;
    s_lending = true;
    gdk_set_allowed_backends("wayland");
    return true;
}

// GDK complains about every event that comes without a device, and there are no
// devices here. That would be a line in the log for each move of the pointer.
static GLogWriterOutput withoutDeviceComplaints(
    GLogLevelFlags level, const GLogField* fields, gsize count, gpointer data)
{
    bool fromGdk = false, aboutDevices = false;
    for (gsize i = 0; i < count; ++i)
    {
        const auto* value = static_cast<const char*>(fields[i].value);
        if (!qstrcmp(fields[i].key, "GLIB_DOMAIN"))
            fromGdk = !qstrcmp(value, "Gdk");
        else if (!qstrcmp(fields[i].key, "MESSAGE"))
            aboutDevices = strstr(value, "GDK_IS_SEAT") || strstr(value, "GDK_IS_DEVICE") ||
                           strstr(value, "not holding a GdkDevice");
    }
    return fromGdk && aboutDevices ? G_LOG_WRITER_HANDLED : g_log_writer_default(level, fields, count, data);
}

void DirectSurface::connectionLent()
{
    if (s_lent)
        g_log_set_writer_func(withoutDeviceComplaints, nullptr, nullptr);
    s_lending = false;
}
bool DirectSurface::available()
{
    return s_lent != nullptr;
}

DirectSurface::DirectSurface(GtkWidget* window, QWidget* host) : m_window(window), m_host(host)
{
    // GTK leaves alone what the window is on screen; that's decided in show().
    gdk_wayland_window_set_use_custom_surface(gtk_widget_get_window(window));
}

DirectSurface::~DirectSurface()
{
    hide();
}

void DirectSurface::show()
{
    wl_surface* parent = surfaceOf(m_host);
    if (m_part && parent == m_parent)
    {
        // Another page's may still be there, on its way out.
        wl_subsurface_place_below(m_part, parent);
        place();
        return;
    }
    hide();
    if (!parent)
        return;
    gtk_widget_show(m_window);
    wl_surface* own = gdk_wayland_window_get_wl_surface(gtk_widget_get_window(m_window));
    if (!own)
        return;
    m_parent = parent;
    m_part = wl_subcompositor_get_subsurface(s_subcompositor, own, parent);
    wl_subsurface_place_below(m_part, parent);
    wl_subsurface_set_desync(m_part); // new pictures don't wait for the Qt window
    // Clicks go through to the Qt window, which passes them on.
    wl_region* none = wl_compositor_create_region(s_compositor);
    wl_surface_set_input_region(own, none);
    wl_region_destroy(none);
    m_at = QPoint(-1, -1);
    place();
    gtk_widget_queue_draw(m_window);
}

void DirectSurface::hide()
{
    if (m_part)
    {
        wl_subsurface_destroy(m_part);
        m_part = nullptr;
        m_parent = nullptr;
    }
    if (gtk_widget_get_visible(m_window))
        gtk_widget_hide(m_window);
}

void DirectSurface::place()
{
    if (!m_part)
        return;
    const QPoint at = m_host->mapTo(m_host->window(), QPoint(0, 0));
    if (at == m_at)
        return;
    m_at = at;
    wl_subsurface_set_position(m_part, at.x(), at.y());
    m_host->window()->update(); // the place counts from the Qt window's next picture on
}
#else
bool DirectSurface::lendConnection()
{
    return false;
}
void DirectSurface::connectionLent() {}
bool DirectSurface::available()
{
    return false;
}
DirectSurface::DirectSurface(GtkWidget* window, QWidget* host) : m_window(window), m_host(host) {}
DirectSurface::~DirectSurface() {}
void DirectSurface::show() {}
void DirectSurface::hide() {}
void DirectSurface::place() {}
#endif
