// Puts what GTK draws straight on screen, inside a Qt window, on Wayland.
//
// A program can lay one of its surfaces under another, as long as both came over
// the same connection to the compositor. Qt and GTK each open their own, so GTK
// is lent Qt's (lendConnection). Then a GTK window without a frame becomes a part
// of the Qt window: WebKit hands its pictures to the compositor, on the graphics
// chip all the way, and nothing is copied. It lies below the Qt window, which has
// a hole there, so Qt's menus, sheets and labels stay on top.
//
// GTK sees no keyboard, pointer or clipboard on the lent connection: Qt has them.
#pragma once

#include <QPoint>

struct wl_subsurface;
struct wl_surface;
typedef struct _GtkWidget GtkWidget;
class QWidget;

class DirectSurface
{
  public:
    // Before gtk_init. False if this isn't Wayland or something is missing.
    static bool lendConnection();
    static void connectionLent(); // after gtk_init
    static bool available();

    // `window` is a GTK window that has been realized but not shown.
    DirectSurface(GtkWidget* window, QWidget* host);
    ~DirectSurface();
    void show();
    void hide();
    void place();

  private:
    GtkWidget* m_window;
    QWidget* m_host;
    wl_subsurface* m_part = nullptr;
    wl_surface* m_parent = nullptr;
    QPoint m_at;
};
