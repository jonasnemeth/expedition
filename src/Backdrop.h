// What shines through menus and the downloads' bubble: the browser window below them,
// blurred. Compositors differ in whether and how they blur, so it's done here.
#pragma once

#include <QPixmap>
#include <QPointer>
#include <QWidget>

struct Backdrop
{
    QPointer<QWidget> window;
    QPixmap picture; // small, so it blurs when it's drawn in full size

    // The browser window that W belongs to or lies on.
    static Backdrop below(const QWidget* w);
    // Fills SHAPE in W with it, and with a plain colour beside the window.
    void draw(QPainter& p, const QPainterPath& shape, const QWidget* w) const;

    // From now on every menu has one.
    static void forMenus();
};
