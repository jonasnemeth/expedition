#include "TabOverview.h"

#include <QHash>
#include <QKeyEvent>
#include <QPainter>
#include <cmath>
#include <utility>

static constexpr int zoomMs = 250;

TabOverview::TabOverview(QWidget* parent) : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_zoom.setDuration(zoomMs);
    m_zoom.setEasingCurve(QEasingCurve::InOutSine);
    connect(&m_zoom, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(&m_zoom, &QVariantAnimation::finished, this, [this] {
        const int to = m_zoomed;
        m_zoomed = -1;
        if (m_leaving)
            emit chosen(to);
        m_leaving = false;
    });
}

void TabOverview::setPages(const QList<Page>& pages, int current)
{
    const bool fresh = !isVisible();
    if (!fresh)
    {
        // A tab came or went; the page it was on the way to may not be there any more.
        m_zoom.stop();
        m_zoomed = -1;
        m_leaving = false;
    }
    m_pages = pages;
    m_current = current;
    m_hover = -1;
    arrange(fresh);
    update();
}

void TabOverview::zoomOut()
{
    m_leaving = false;
    m_zoomed = m_current;
    m_zoom.stop();
    m_zoom.setStartValue(0.0);
    m_zoom.setEndValue(1.0);
    m_zoom.start();
}

void TabOverview::zoomInto(int i)
{
    if (m_leaving)
        return;
    const double from = m_zoomed == i ? m_zoom.currentValue().toDouble() : 1;
    m_zoom.stop();
    m_leaving = true;
    m_zoomed = i;
    m_hover = -1;
    m_zoom.setStartValue(from);
    m_zoom.setEndValue(0.0);
    m_zoom.start();
}

void TabOverview::leave()
{
    zoomInto(m_current);
}

double TabOverview::zoom() const
{
    return m_zoomed < 0 ? 1 : m_zoom.currentValue().toDouble();
}

QTransform TabOverview::zoomed() const
{
    if (m_zoomed < 0 || m_zoomed >= m_pages.size())
        return {};
    const QRectF page = pageRect(m_zoomed);
    const double most = width() / page.width();
    if (most <= 1)
        return {};
    const double scale = std::pow(most, 1 - zoom());
    // Straight from its place to where it fills the view.
    const double part = (most - scale) / (most - 1);
    const QPointF corner = page.topLeft() * part + QPointF(0, fullTop(m_zoomed)) * (1 - part);
    return QTransform().translate(corner.x(), corner.y()).scale(scale, scale).translate(-page.x(), -page.y());
}

QRectF TabOverview::onPixels(const QRectF& r) const
{
    const double ratio = devicePixelRatioF();
    const auto whole = [ratio](double v) { return std::round(v * ratio) / ratio; };
    return QRectF(whole(r.x()), whole(r.y()), whole(r.width()), whole(r.height()));
}

void TabOverview::drawPicture(QPainter& p, int i, const QRectF& page)
{
    QPixmap& picture = m_pages[i].picture;
    if (const auto load = std::exchange(m_pages[i].load, nullptr))
        picture = load();
    if (picture.isNull())
        return;
    // Bars that came or went since have changed the view's shape a little.
    static constexpr double closeEnough = 0.92;
    const double wanted = picture.width() * page.height() / page.width();
    const double part = qMin(double(picture.height()), wanted);
    const QRectF from(0, 0, picture.width(), part);
    const double height = part > wanted * closeEnough ? page.height() : part * page.width() / picture.width();
    const QRectF to(page.topLeft(), QSizeF(page.width(), height));
    if (zooming())
    {
        // It's another size in every frame. Smoothing takes longer than there is on a
        // dense screen, where its pixels are too small to be missed.
        p.save();
        p.setRenderHint(QPainter::SmoothPixmapTransform, devicePixelRatioF() < 2);
        p.drawPixmap(to, picture, from);
        p.restore();
        return;
    }
    const double ratio = devicePixelRatioF();
    const QSize size = (to.size() * ratio).toSize();
    QPixmap& fitted = m_pages[i].fitted;
    if (fitted.size() != size)
    {
        fitted = picture.copy(from.toRect()).scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        fitted.setDevicePixelRatio(ratio);
    }
    p.drawPixmap(to.topLeft(), fitted);
}

// The corners once as a picture, and the sides stretched between them.
void TabOverview::drawShadow(QPainter& p, const QRectF& r, int reach, int down, int alpha)
{
    static constexpr int middle = 4;
    const double ratio = p.device()->devicePixelRatio();
    const int edge = 2 * reach + down;
    static QHash<QString, QImage> drawn;
    QImage& image = drawn[QStringLiteral("%1 %2 %3 %4").arg(reach).arg(down).arg(alpha).arg(ratio)];
    if (image.isNull())
    {
        const int side = 2 * edge + middle;
        image = QImage(QSize(side, side) * ratio, QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(ratio);
        image.fill(Qt::transparent);
        QPainter q(&image);
        q.setRenderHint(QPainter::Antialiasing);
        q.setPen(Qt::NoPen);
        q.setBrush(QColor(0, 0, 0, alpha));
        const QRectF box = QRectF(0, 0, side, side).adjusted(reach, reach, -reach, -reach);
        for (int s = reach; s > 0; --s)
            q.drawRoundedRect(box.adjusted(-s, -s + down, s, s), s, s);
    }
    const QRectF to = r.adjusted(-reach, -reach, reach, reach);
    const double xs[] = {to.left(), to.left() + edge, to.right() - edge, to.right()};
    const double ys[] = {to.top(), to.top() + edge, to.bottom() - edge, to.bottom()};
    const double from[] = {0, edge * ratio, (edge + middle) * ratio, (2 * edge + middle) * ratio};
    for (int x = 0; x < 3; ++x)
        for (int y = 0; y < 3; ++y)
            if (x != 1 || y != 1) // the page covers it
                p.drawImage(QRectF(QPointF(xs[x], ys[y]), QPointF(xs[x + 1], ys[y + 1])), image,
                    QRectF(QPointF(from[x], from[y]), QPointF(from[x + 1], from[y + 1])));
}

void TabOverview::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
        leave();
    else
        QWidget::keyPressEvent(e);
}
