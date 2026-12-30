#include "Artwork.h"

#include "AquaArt.h"
#include "AquaPaint.h"
#include "AquaTheme.h"

#include <QApplication>
#include <QHash>
#include <QLineF>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

using namespace Aqua;
using Glyph = Segmented::Glyph;

// The desktop writes down the new theme's folder a moment after it names the
// new design, so what was looked up in between has to go as well.
static constexpr int themeSwitchMs = 1500;

static QHash<QString, Glyph>& found()
{
    static QHash<QString, Glyph> glyphs;
    static const bool watching = [] {
        QObject::connect(&Theme::instance(), &Theme::changed, qApp, [] {
            glyphs.clear();
            QTimer::singleShot(themeSwitchMs, qApp, [] {
                glyphs.clear();
                for (QWidget* w : QApplication::allWidgets())
                    w->update();
            });
        });
        return true;
    }();
    Q_UNUSED(watching)
    return glyphs;
}

static QStringList prefixes()
{
    if (Theme::mojave())
        return {QStringLiteral("moj-")};
    if (Theme::mavericks())
        return {QStringLiteral("mav-")};
    // Mountain Lion's pictures come from Mavericks' installer, which has few of them.
    return {QStringLiteral("ml-"), QStringLiteral("mav-")};
}

Glyph Artwork::glyph(const QString& name, const Glyph& drawing, const QString& lender)
{
    return [name, drawing, lender](QPainter& p, const QRectF& r, const QColor& c) {
        QHash<QString, Glyph>& glyphs = found();
        auto it = glyphs.constFind(name);
        if (it == glyphs.constEnd())
        {
            Glyph picture;
            for (const QString& prefix : prefixes())
            {
                if (!picture)
                    picture = artGlyph(prefix + name, Glyph());
                if (!picture && !lender.isEmpty())
                    picture = artGlyph(lender + QLatin1Char('/') + prefix + name, Glyph());
            }
            it = glyphs.insert(name, picture);
        }
        p.save();
        (*it ? *it : drawing)(p, r, c);
        p.restore();
    };
}

Glyph Artwork::back()
{
    return glyph(QStringLiteral("back"),
        [](QPainter& p, const QRectF& r, const QColor& c) { Paint::triangle(p, r.center(), 9, Qt::LeftArrow, c); });
}

Glyph Artwork::forward()
{
    return glyph(QStringLiteral("forward"),
        [](QPainter& p, const QRectF& r, const QColor& c) { Paint::triangle(p, r.center(), 9, Qt::RightArrow, c); });
}

Glyph Artwork::add()
{
    return glyph(QStringLiteral("add"), GradientButton::plus());
}

Glyph Artwork::share()
{
    return glyph(QStringLiteral("share"), [](QPainter& p, const QRectF& r, const QColor& c) {
        const QPointF m = r.center();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(c, 1.4));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(QPolygonF{m + QPointF(-2.5, -1.5), m + QPointF(-4.5, -1.5), m + QPointF(-4.5, 5.5),
            m + QPointF(4.5, 5.5), m + QPointF(4.5, -1.5), m + QPointF(2.5, -1.5)});
        p.drawLine(m + QPointF(0, 2.5), m + QPointF(0, -4));
        Paint::triangle(p, m + QPointF(0, -4.5), 6, Qt::UpArrow, c);
    }, QStringLiteral("preview"));
}

Glyph Artwork::downloads()
{
    return glyph(QStringLiteral("downloads"), [](QPainter& p, const QRectF& r, const QColor& c) {
        const QPointF m = r.center();
        p.fillRect(QRectF(m.x() - 1, m.y() - 5.5, 2, 5), c);
        Paint::triangle(p, m + QPointF(0, 1.5), 8, Qt::DownArrow, c);
        p.fillRect(QRectF(m.x() - 5, m.y() + 5, 10, 1.4), c);
    });
}

Glyph Artwork::reload()
{
    return glyph(QStringLiteral("reload"), [](QPainter& p, const QRectF& r, const QColor& c) {
        const QPointF m = r.center();
        p.setPen(QPen(c, 1.7, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        const QRectF circle(m.x() - 4.6, m.y() - 4.4, 9.2, 9.2);
        p.drawArc(circle, 60 * 16, 290 * 16);
        QPainterPath head;
        const QPointF tip(circle.center().x() + 5.4, circle.top() + 0.4);
        head.moveTo(tip);
        head.lineTo(tip + QPointF(0, 5));
        head.lineTo(tip + QPointF(-5, 5));
        head.closeSubpath();
        p.fillPath(head, c);
    });
}

Glyph Artwork::stop()
{
    return glyph(QStringLiteral("stop"), [](QPainter& p, const QRectF& r, const QColor& c) {
        const QPointF m = r.center();
        p.setPen(QPen(c, 1.7, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(m + QPointF(-3.4, -3.4), m + QPointF(3.4, 3.4));
        p.drawLine(m + QPointF(-3.4, 3.4), m + QPointF(3.4, -3.4));
    });
}

Glyph Artwork::lock()
{
    return glyph(QStringLiteral("lock"), [](QPainter& p, const QRectF& r, const QColor& c) {
        p.setPen(QPen(c, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(r.left() + 5.2, r.top() + 2.2, 5.6, 7), 0, 180 * 16);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRoundedRect(QRectF(r.left() + 3.5, r.top() + 6.8, 9, 6.6), 1, 1);
    });
}

Glyph Artwork::sites()
{
    return glyph(QStringLiteral("sites"), [](QPainter& p, const QRectF& r, const QColor& c) {
        const QPointF first(qRound(r.center().x()) - 7, qRound(r.center().y()) - 5);
        for (int i = 0; i < 6; ++i)
            p.fillRect(QRectF(first.x() + (i % 3) * 5, first.y() + (i / 3) * 6, 4, 4.6), c);
    });
}

Glyph Artwork::sidebar()
{
    return glyph(QStringLiteral("sidebar"), [](QPainter& p, const QRectF& r, const QColor& c) {
        const QRectF box(qRound(r.center().x()) - 7.5, qRound(r.center().y()) - 5.5, 14, 11);
        p.setPen(QPen(c, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box);
        p.drawLine(QPointF(box.left() + 5, box.top()), QPointF(box.left() + 5, box.bottom()));
        for (int i = 0; i < 3; ++i)
            p.drawLine(
                QPointF(box.left() + 2, box.top() + 3 + i * 2), QPointF(box.left() + 3.4, box.top() + 3 + i * 2));
    }, QStringLiteral("preview"));
}

Glyph Artwork::overview()
{
    return glyph(QStringLiteral("overview"), [](QPainter& p, const QRectF& r, const QColor& c) {
        const QPointF m(qRound(r.center().x()) + 0.5, qRound(r.center().y()) + 0.5);
        p.setPen(QPen(c, 1.1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(m.x() - 6, m.y() - 3, 9, 8));
        p.drawPolyline(QPolygonF{
            m + QPointF(-3, -3), m + QPointF(-3, -6), m + QPointF(6, -6), m + QPointF(6, 2), m + QPointF(3, 2)});
    });
}

Glyph Artwork::book()
{
    return glyph(QStringLiteral("book"), [](QPainter& p, const QRectF& r, const QColor& c) {
        const QPointF m = r.center();
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(c, 1.2));
        p.setBrush(Qt::NoBrush);
        for (int side : {-1, 1})
        {
            QPainterPath leaf(m + QPointF(0, -3.6));
            leaf.quadTo(m + QPointF(side * 3.5, -5.6), m + QPointF(side * 7, -4));
            leaf.lineTo(m + QPointF(side * 7, 4));
            leaf.quadTo(m + QPointF(side * 3.5, 2.6), m + QPointF(0, 4.6));
            leaf.closeSubpath();
            p.drawPath(leaf);
        }
    });
}

Glyph Artwork::glasses()
{
    return glyph(QStringLiteral("glasses"), [](QPainter& p, const QRectF& r, const QColor& c) {
        const QPointF m = r.center();
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(c, 1.3));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(m + QPointF(-5, 0), 3.6, 3.6);
        p.drawEllipse(m + QPointF(5, 0), 3.6, 3.6);
        p.drawArc(QRectF(m.x() - 1.7, m.y() - 1.6, 3.4, 3), 0, 180 * 16);
    });
}

QIcon Artwork::star()
{
    QPixmap pixmap(32, 32);
    pixmap.setDevicePixelRatio(2);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    QPolygonF shape;
    for (int i = 0; i < 10; ++i)
        shape << QPointF(8, 8.5) + QLineF::fromPolar(i % 2 ? 2.9 : 6.8, 90 + i * 36).p2();
    p.setPen(QPen(Theme::c().secondaryText, 1.1));
    p.drawPolygon(shape);
    return QIcon(pixmap);
}

QIcon Artwork::folder()
{
    // Mojave's sidebar shows folders as grey outlines, earlier ones in blue.
    if (!Theme::mojave())
        return QIcon::fromTheme(QStringLiteral("folder"));
    QPixmap pixmap(32, 32);
    pixmap.setDevicePixelRatio(2);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath shape(QPointF(1.5, 12.5));
    shape.lineTo(1.5, 3.5);
    shape.lineTo(6, 3.5);
    shape.lineTo(7.5, 5);
    shape.lineTo(14.5, 5);
    shape.lineTo(14.5, 12.5);
    shape.closeSubpath();
    const QColor ink = Theme::c().secondaryText;
    QColor fill = ink;
    fill.setAlpha(50);
    p.setPen(QPen(ink, 1));
    p.setBrush(fill);
    p.drawPath(shape);
    p.drawLine(QPointF(1.5, 7), QPointF(14.5, 7));
    return QIcon(pixmap);
}
