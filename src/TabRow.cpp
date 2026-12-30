#include "TabRow.h"

#include "AquaPaint.h"
#include "AquaTheme.h"
#include "Pictures.h"
#include "StartPage.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <cmath>
#include <utility>

using namespace Aqua;

// Shares of the view, and times below, measured on films of the real one.
static constexpr double pageShare = 0.69;
static constexpr double gapShare = 0.046;
static constexpr double topShare = 0.205;
static constexpr double heightShare = 0.67;
static constexpr double titleShare = 0.083;
static constexpr double dotsShare = 0.957;

static constexpr double hatShare = 0.287; // of the page
static constexpr double fullHat = 21;
static constexpr double brim = 3;
static constexpr double dotStep = 18;
static constexpr int mostDots = 40;
static constexpr double glideMs = 270; // and for each page on the way
static constexpr double pageMs = 90;
static constexpr double longestGlideMs = 620;
static constexpr int restMs = 600; // in case nothing says that the fingers are off
// As much as for pages (WebKitView). A quick swipe carries on over several tabs.
static constexpr double touchpadGain = 4;
static constexpr double carryMs = 120;
static constexpr double mouseCarryMs = 250; // it covers less ground
static constexpr int paceWindowMs = 50;
static constexpr int oneNotch = 120;

TabRow::TabRow(QWidget* parent) : TabOverview(parent)
{
    m_glide.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_glide, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_at = v.toDouble();
        update();
    });
    m_rest.setSingleShot(true);
    m_rest.setInterval(restMs);
    connect(&m_rest, &QTimer::timeout, this, [this] { settle(0, 0); });
}

void TabRow::arrange(bool fresh)
{
    m_rest.stop();
    m_closePressed = false;
    m_hold = Free;
    if (fresh)
    {
        m_glide.stop();
        m_at = m_goal = m_current;
        return;
    }
    // The next page moves up into the place of one that was closed.
    const int last = int(m_pages.size()) - 1;
    const int to = qBound(0, m_goal, last);
    m_at = m_goal > last ? to : qMin(m_at + 1, double(last));
    glideTo(to);
}

double TabRow::stride() const
{
    return width() * (pageShare + gapShare);
}

int TabRow::front() const
{
    return qBound(0, qRound(m_at), qMax(0, int(m_pages.size()) - 1));
}

QRectF TabRow::pageRect(int i) const
{
    const double w = width() * pageShare;
    return QRectF((width() - w) / 2 + (i - m_at) * stride(), height() * topShare, w, height() * heightShare);
}

TabRow::Place TabRow::place(int i) const
{
    const QRectF page = onPixels(zoomed().mapRect(pageRect(i)));
    const double w = page.width() * hatShare;
    const QRectF hat(page.center().x() - w / 2, page.top() - brim - fullHat, w, fullHat);
    const QRectF tab = m_pages[i].tab;
    const double z = zoom();
    if (z >= 1 || tab.isEmpty())
        return {page, hat};
    // On the way, the tab bar's tab turns into the page's own.
    const auto mixed = [z](double from, double to) { return from + (to - from) * z; };
    const double left = mixed(tab.left(), hat.left());
    return {page, QRectF(left, hat.top(), mixed(tab.right(), hat.right()) - left, fullHat)};
}

QRectF TabRow::closeRect(int i) const
{
    const QRectF hat = place(i).hat;
    return QRectF(hat.left() + 7, hat.top() + 5, 14, 14);
}

QRectF TabRow::dotRect(int i) const
{
    const double left = (width() - (m_pages.size() - 1) * dotStep) / 2;
    return QRectF(left + i * dotStep - dotStep / 2, height() * dotsShare - dotStep / 2, dotStep, dotStep);
}

void TabRow::glideTo(int i)
{
    m_goal = qBound(0, i, int(m_pages.size()) - 1);
    m_glide.stop();
    {
        // Each of these would tell of a value in between the old glide and the new.
        const QSignalBlocker quiet(m_glide);
        m_glide.setDuration(int(qMin(longestGlideMs, glideMs + pageMs * std::abs(m_goal - m_at))));
        m_glide.setStartValue(m_at);
        m_glide.setEndValue(double(m_goal));
    }
    m_glide.start();
}

void TabRow::follow(double pages, quint64 when)
{
    m_glide.stop();
    m_steps << Step{when, pages};
    while (m_steps.size() > 2 && when - m_steps.first().when > paceWindowMs)
        m_steps.removeFirst();
    const double last = double(m_pages.size()) - 1;
    const double next = m_at + pages;
    // Past the ends it gives way, but less.
    m_at = next < 0 || next > last ? qBound(-0.25, m_at + pages / 3, last + 0.25) : next;
    m_goal = front();
    update();
}

void TabRow::settle(quint64 when, double carry)
{
    m_rest.stop();
    // What lay still before it let go doesn't carry it on.
    double carried = 0;
    if (m_steps.size() > 1 && when - m_steps.last().when <= paceWindowMs)
    {
        for (int i = 1; i < m_steps.size(); ++i)
            carried += m_steps[i].pages;
        carried *= carry / qMax<double>(1, m_steps.last().when - m_steps.first().when);
    }
    m_steps.clear();
    glideTo(qRound(m_at + carried));
}

void TabRow::leave()
{
    zoomInto(m_goal);
}

void TabRow::paintPage(QPainter& p, int i)
{
    const auto [page, hat] = place(i);
    const bool dark = Theme::dark();
    // It lies above the ground and throws its shadow mostly down.
    drawShadow(p, page, 14, 9, 6);

    static constexpr double round = 4;
    const double low = page.top() - brim, top = hat.top(), left = hat.left(), right = hat.right();
    QPainterPath shape(QPointF(page.left(), page.top()));
    shape.lineTo(page.left(), low);
    shape.lineTo(left - round, low);
    shape.quadTo(left, low, left, low - round);
    shape.lineTo(left, top + round);
    shape.quadTo(left, top, left + round, top);
    shape.lineTo(right - round, top);
    shape.quadTo(right, top, right, top + round);
    shape.lineTo(right, low - round);
    shape.quadTo(right, low, right + round, low);
    shape.lineTo(page.right(), low);
    shape.lineTo(page.right(), page.top());
    shape.closeSubpath();
    QLinearGradient bright(0, low - fullHat, 0, page.top());
    bright.setColorAt(0, dark ? QColor(92, 93, 97) : QColor(236, 236, 236));
    bright.setColorAt(1, dark ? QColor(78, 79, 83) : QColor(218, 218, 218));
    p.translate(0, -1);
    p.fillPath(shape, QColor(0, 0, 0, 40)); // a thin rim around the tab
    p.translate(0, 1);
    p.fillPath(shape, bright);

    p.fillRect(page, dark ? QColor(30, 30, 31) : QColor(255, 255, 255));
    drawPicture(p, i, page);
    p.fillRect(QRectF(page.left(), page.top(), page.width(), 1), QColor(0, 0, 0, 90));

    p.setFont(Theme::font(11, true));
    const QRectF text = hat.adjusted(26, 0, -10, 0);
    Paint::embossText(p, text, Qt::AlignCenter,
        p.fontMetrics().elidedText(m_pages[i].title, Qt::ElideRight, int(text.width())),
        dark ? QColor(230, 230, 230) : QColor(60, 60, 60), dark ? QColor(0, 0, 0, 90) : QColor(255, 255, 255, 150));
    const QRectF x = closeRect(i);
    const bool over = m_hover == i;
    const QString picture = !over            ? QStringLiteral("AW ActiveTabClose")
                            : m_closePressed ? QStringLiteral("AW ActiveTabClosePressed")
                                             : QStringLiteral("AW ActiveTabCloseRollover");
    if (!Pictures::centre(p, picture, x, dark && !over ? QColor(210, 210, 210) : QColor()))
    {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, m_closePressed ? 150 : over ? 110 : 70));
        p.drawRoundedRect(x.adjusted(1, 1, -1, -1), 2, 2);
        p.setPen(QPen(Qt::white, 1.3, Qt::SolidLine, Qt::RoundCap));
        const QPointF m = x.center();
        p.drawLine(m + QPointF(-2.5, -2.5), m + QPointF(2.5, 2.5));
        p.drawLine(m + QPointF(-2.5, 2.5), m + QPointF(2.5, -2.5));
    }
}

void TabRow::paintDots(QPainter& p)
{
    // More wouldn't fit; the title still says which page it is.
    if (m_pages.size() > mostDots)
        return;
    p.setPen(Qt::NoPen);
    for (int i = 0; i < m_pages.size(); ++i)
    {
        const QPointF m = dotRect(i).center();
        p.setBrush(QColor(0, 0, 0, 60));
        p.drawEllipse(m + QPointF(0, 0.8), 4, 4);
        p.setBrush(i == front() ? QColor(255, 255, 255) : QColor(196, 197, 200));
        p.drawEllipse(m, 4, 4);
    }
}

void TabRow::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    StartPage::paintGround(p, rect());
    if (m_pages.isEmpty())
        return;

    // The title and the dots aren't on the ground the pages are on.
    // They come once the page has made room for them.
    p.setOpacity(qMax(0.0, 2 * zoom() - 1));
    const int i = front();
    const QColor shadow(0, 0, 0, 100);
    const auto line = [&](const QString& text, double top) {
        Paint::embossText(p, QRectF(20, top, width() - 40, 20), Qt::AlignCenter,
            p.fontMetrics().elidedText(text, Qt::ElideMiddle, width() - 80), QColor(Qt::white), shadow);
    };
    const double middle = height() * titleShare;
    p.setFont(Theme::font(14, true));
    line(m_pages[i].title, middle - 10);
    p.setFont(Theme::font(12));
    if (!m_pages[i].address.isEmpty())
        line(m_pages[i].address, middle + 9);
    paintDots(p);
    p.setOpacity(1);

    for (int k = 0; k < m_pages.size(); ++k)
    {
        const double far = std::abs(k - m_at);
        if (k != i && far < 1.5)
            paintPage(p, k);
        else if (far > 3)
            m_pages[k].fitted = {}; // it takes memory
    }
    paintPage(p, i);
}

void TabRow::hoverAt(const QPointF& pos)
{
    const int over = !zooming() && closeRect(front()).contains(pos) ? front() : -1;
    if (over == m_hover)
        return;
    m_hover = over;
    update();
}

void TabRow::mouseMoveEvent(QMouseEvent* e)
{
    if (m_hold == Pressed && !zooming() &&
        std::abs(e->position().x() - m_heldAt.x()) >= QApplication::startDragDistance())
    {
        m_hold = Pulled;
        m_steps.clear();
        m_rest.stop();
        m_heldAt = e->position(); // no jump by the way it took to tell
    }
    if (m_hold == Pulled)
    {
        follow((m_heldAt.x() - e->position().x()) / stride(), e->timestamp());
        m_heldAt = e->position();
        return;
    }
    hoverAt(e->position());
}

void TabRow::leaveEvent(QEvent*)
{
    m_hover = -1;
    update();
}

void TabRow::mousePressEvent(QMouseEvent* e)
{
    if (zooming() || m_pages.isEmpty())
        return;
    if (e->button() == Qt::MiddleButton)
    {
        if (pageRect(front()).contains(e->position()))
            emit closeClicked(front());
        return;
    }
    if (e->button() != Qt::LeftButton)
        return;
    hoverAt(e->position());
    if (m_hover >= 0)
    {
        m_closePressed = true;
        update();
        return;
    }
    m_hold = Pressed;
    m_heldAt = e->position();
}

void TabRow::click(const QPointF& p)
{
    for (int i = 0; i < m_pages.size(); ++i)
    {
        if (m_pages.size() <= mostDots && dotRect(i).contains(p))
        {
            glideTo(i);
            return;
        }
        if (pageRect(i).contains(p) || place(i).hat.contains(p))
        {
            i == front() ? zoomInto(i) : glideTo(i);
            return;
        }
    }
}

void TabRow::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton)
        return;
    const Hold hold = std::exchange(m_hold, Free);
    if (hold == Pulled)
        settle(e->timestamp(), mouseCarryMs);
    else if (hold == Pressed && !zooming())
        click(m_heldAt);
    if (!m_closePressed)
        return;
    m_closePressed = false;
    hoverAt(e->position());
    update();
    if (m_hover >= 0)
        emit closeClicked(m_hover);
}

void TabRow::wheelEvent(QWheelEvent* e)
{
    e->accept();
    if (zooming() || m_pages.isEmpty())
        return;
    if (e->phase() == Qt::NoScrollPhase)
    {
        // A mouse wheel: a page for each notch, whichever way it turns.
        const QPoint turned = e->angleDelta();
        m_notches += turned.x() ? turned.x() : turned.y();
        if (const int pages = m_notches / oneNotch)
        {
            m_notches -= pages * oneNotch;
            glideTo(m_goal - pages);
        }
        return;
    }
    if (e->phase() == Qt::ScrollEnd)
    {
        settle(e->timestamp(), carryMs);
        return;
    }
    const QPoint moved = e->pixelDelta().isNull() ? e->angleDelta() / 8 : e->pixelDelta();
    if (!moved.x())
        return;
    if (e->phase() == Qt::ScrollBegin)
        m_steps.clear();
    follow(-moved.x() * touchpadGain / stride(), e->timestamp());
    m_rest.start();
    hoverAt(e->position());
}

void TabRow::keyPressEvent(QKeyEvent* e)
{
    switch (e->key())
    {
    case Qt::Key_Left:
        glideTo(m_goal - 1);
        break;
    case Qt::Key_Right:
        glideTo(m_goal + 1);
        break;
    default:
        TabOverview::keyPressEvent(e);
    }
}
