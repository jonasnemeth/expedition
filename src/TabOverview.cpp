#include "TabOverview.h"

#include "AquaTheme.h"

#include <QIcon>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <cmath>

using namespace Aqua;

static constexpr double pageShape = 1.45;
static constexpr int captionHeight = 24;
static constexpr int gap = 22;

TabOverview::TabOverview(QWidget* parent) : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
}

void TabOverview::setPages(const QList<Page>& pages, int current)
{
    m_pages = pages;
    m_current = current;
    m_hover = -1;
    update();
}

QRectF TabOverview::cell(int i) const
{
    const int n = m_pages.size() + 1;
    // As few columns as keep every page on screen.
    int columns = 2;
    double w = 0;
    for (;; ++columns)
    {
        w = qMin(420.0, double(width() - (columns + 1) * gap) / columns);
        const int rows = int(std::ceil(double(n) / columns));
        if (rows * (w / pageShape + captionHeight + gap) + gap <= height() || columns >= 8)
            break;
    }
    const double h = w / pageShape + captionHeight;
    const double left = (width() - columns * w - (columns - 1) * gap) / 2;
    return QRectF(left + (i % columns) * (w + gap), gap + (i / columns) * (h + gap), w, h);
}

QRectF TabOverview::closeRect(int i) const
{
    return QRectF(cell(i).left() + 6, cell(i).top() + 5, 14, 14);
}

int TabOverview::at(const QPointF& p) const
{
    for (int i = 0; i <= m_pages.size(); ++i)
        if (cell(i).contains(p))
            return i;
    return -1;
}

void TabOverview::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const bool dark = Theme::dark();
    p.fillRect(rect(), dark ? QColor(40, 40, 42) : QColor(200, 200, 202));
    p.setFont(Theme::font(11));
    for (int i = 0; i < m_pages.size(); ++i)
    {
        const QRectF r = cell(i);
        for (int s = 5; s > 0; --s)
            p.fillRect(r.adjusted(-s, -s + 2, s, s + 2), QColor(0, 0, 0, 10));
        const QRectF caption(r.left(), r.top(), r.width(), captionHeight);
        const QRectF page = r.adjusted(0, captionHeight, 0, 0);
        p.fillRect(caption, dark ? QColor(70, 70, 73) : QColor(238, 238, 238));
        p.fillRect(page, dark ? QColor(30, 30, 31) : QColor(255, 255, 255));
        const QPixmap& picture = m_pages[i].picture;
        if (!picture.isNull())
        {
            const double part = qMin(double(picture.height()), picture.width() * page.height() / page.width());
            p.drawPixmap(QRectF(page.topLeft(), QSizeF(page.width(), part * page.width() / picture.width())), picture,
                QRectF(0, 0, picture.width(), part));
        }
        p.setPen(dark ? QColor(225, 225, 225) : QColor(60, 60, 60));
        p.drawText(caption.adjusted(26, 0, -26, 0), Qt::AlignCenter,
            p.fontMetrics().elidedText(m_pages[i].title, Qt::ElideRight, int(r.width()) - 52));
        if (i == m_hover)
        {
            const QPointF m = closeRect(i).center();
            p.setPen(QPen(dark ? QColor(230, 230, 230) : QColor(80, 80, 80), 1.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(m + QPointF(-3, -3), m + QPointF(3, 3));
            p.drawLine(m + QPointF(-3, 3), m + QPointF(3, -3));
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(i == m_current || i == m_hover ? QColor(40, 120, 230) : QColor(0, 0, 0, 70), i == m_current ? 3
                                                                                                   : i == m_hover ? 2
                                                                                                                  : 1));
        p.drawRect(r);
    }
    const QRectF plus = cell(m_pages.size());
    p.setPen(QPen(QColor(0, 0, 0, dark ? 120 : 60), 1.5, Qt::DashLine));
    p.setBrush(m_hover == m_pages.size() ? QColor(255, 255, 255, 60) : QColor(255, 255, 255, 25));
    p.drawRoundedRect(plus, 4, 4);
    p.setPen(QPen(dark ? QColor(200, 200, 200) : QColor(110, 110, 110), 2.5, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(plus.center() - QPointF(11, 0), plus.center() + QPointF(11, 0));
    p.drawLine(plus.center() - QPointF(0, 11), plus.center() + QPointF(0, 11));
}

void TabOverview::mouseMoveEvent(QMouseEvent* e)
{
    const int over = at(e->position());
    if (over == m_hover)
        return;
    m_hover = over;
    update();
}

void TabOverview::leaveEvent(QEvent*)
{
    m_hover = -1;
    update();
}

void TabOverview::mousePressEvent(QMouseEvent* e)
{
    const int i = at(e->position());
    if (i < 0)
        emit left();
    else if (i == m_pages.size())
        emit newTabClicked();
    else if (e->button() == Qt::MiddleButton || closeRect(i).adjusted(-3, -3, 3, 3).contains(e->position()))
        emit closeClicked(i);
    else
        emit chosen(i);
}

void TabOverview::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape)
        emit left();
    else
        QWidget::keyPressEvent(e);
}
