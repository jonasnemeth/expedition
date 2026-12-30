#include "StartPage.h"

#include "Address.h"
#include "AquaPaint.h"
#include "AquaTheme.h"
#include "FolderMenu.h"
#include "Icons.h"
#include "Layout.h"
#include "Library.h"
#include "Settings.h"

#include <QContextMenuEvent>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

using namespace Aqua;

static constexpr QSize thumbnailSize(560, 350);
static constexpr int thumbnailDays = 2;
static constexpr int columns = 4;
static constexpr int rows = 3;
static constexpr int zoomMs = 180;
static constexpr double cardShape = 1.6; // width to height
static constexpr int iconSize = 64;
static constexpr int iconStep = 126;
static constexpr int iconRow = 99;
static constexpr int iconsInRow = 6;

// --- Thumbnails -------------------------------------------------------------------

static QString thumbnailFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/Pages");
}

static QString thumbnailPath(const QUrl& url)
{
    const QByteArray name =
        QCryptographicHash::hash(url.toEncoded(QUrl::RemoveFragment), QCryptographicHash::Sha256).toHex().left(32);
    return thumbnailFolder() + QLatin1Char('/') + QString::fromLatin1(name) + QStringLiteral(".jpg");
}

bool Thumbnails::wanted(const QUrl& url)
{
    const QFileInfo file(thumbnailPath(url));
    return !file.exists() || file.lastModified().daysTo(QDateTime::currentDateTime()) >= thumbnailDays;
}

void Thumbnails::save(const QUrl& url, const QImage& page)
{
    if (page.isNull())
        return;
    QImage top = page;
    top.setDevicePixelRatio(1);
    top = top.copy(0, 0, top.width(), qMin(top.height(), int(top.width() / cardShape)))
              .scaled(thumbnailSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    QDir().mkpath(thumbnailFolder());
    const QString path = thumbnailPath(url);
    if (top.save(path, "JPG", 85))
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

QPixmap Thumbnails::load(const QUrl& url)
{
    return QPixmap(thumbnailPath(url));
}
void Thumbnails::clear()
{
    QDir(thumbnailFolder()).removeRecursively();
}

// --- The page ---------------------------------------------------------------------

StartPage::StartPage(QWidget* parent) : QWidget(parent)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_zoom.setDuration(zoomMs);
    m_zoom.setStartValue(0.0);
    m_zoom.setEndValue(1.0);
    m_zoom.setEasingCurve(QEasingCurve::InCubic);
    connect(&m_zoom, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(&m_zoom, &QVariantAnimation::finished, this, [this] {
        const QUrl url = m_cards.value(m_zoomed).url;
        m_zoomed = -1;
        if (!url.isEmpty())
            emit opened(url, false);
    });
    auto stale = [this] {
        m_stale = true;
        if (isVisible())
        {
            refill();
            update();
        }
    };
    connect(&Library::instance(), &Library::historyChanged, this, stale);
    connect(&Library::instance(), &Library::bookmarksChanged, this, stale);
    connect(&Settings::instance(), &Settings::changed, this, stale);
    connect(&Theme::instance(), &Theme::changed, this, stale);
}

void StartPage::refill()
{
    m_stale = false;
    m_zoom.stop();
    m_zoomed = -1;
    m_hover = m_pressed = -1;
    m_cards.clear();
    m_pictures.clear();
    const bool favorites = Layout::current().start == Layout::Favorites;
    if (favorites)
        for (const Bookmark& b : Library::instance().bookmarks())
            if (b.folder.isEmpty())
                m_cards << Card{b.title, b.url, {}, true, true, {}};
    if (favorites)
        for (const QString& folder : Library::instance().folders())
            m_cards << Card{folder, {}, {}, true, true, folder};
    const QStringList hidden = Settings::instance().value("HiddenSites").toStringList();
    for (const Bookmark& b : Library::instance().topSites(favorites ? 2 * columns : columns * rows, hidden))
        m_cards << Card{b.title.isEmpty() ? Address::site(b.url) : b.title, b.url, {}, favorites, false, {}};
    // Until enough sites were visited, the bookmarks take the places left.
    if (!favorites)
        for (const Bookmark& b : Library::instance().bookmarks())
        {
            if (m_cards.size() == columns * rows)
                break;
            const QString host = b.url.host();
            const bool there =
                std::any_of(m_cards.cbegin(), m_cards.cend(), [&host](const Card& c) { return c.url.host() == host; });
            if (!there && !hidden.contains(host))
                m_cards << Card{b.title, b.url, {}, false, false, {}};
        }
    arrange();
    fetchIcons();
}

void StartPage::fetchIcons()
{
    const QPointer<StartPage> page(this);
    for (const Card& c : std::as_const(m_cards))
        if (c.folder.isEmpty())
            Icons::look(c.url, [page] {
                if (!page)
                    return;
                page->m_pictures.clear();
                page->update();
            });
}

void StartPage::arrange()
{
    m_headings.clear();
    if (Layout::current().start == Layout::Favorites)
    {
        const int perRow = qBound(2, (width() - 20) / iconStep, iconsInRow);
        const int left = (width() - perRow * iconStep) / 2;
        int y = 9, column = 0;
        bool bookmarks = true, first = true;
        for (Card& c : m_cards)
        {
            if (first || bookmarks != c.bookmark)
            {
                if (!first)
                    y += (column ? iconRow : 0) + 30;
                column = 0;
                bookmarks = c.bookmark;
                first = false;
                m_headings << qMakePair(bookmarks ? tr("Favorites") : tr("Frequently Visited"), QPoint(0, y));
                y += 30;
            }
            const QRectF r(left + column * iconStep + (iconStep - iconSize) / 2.0, y, iconSize, iconSize);
            c.shape = QPolygonF{r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()};
            if (++column == perRow)
            {
                column = 0;
                y += iconRow;
            }
        }
        return;
    }

    const bool wall = Layout::current().start == Layout::Wall;
    const double gap = wall ? 14 : 28;
    const double under = wall ? 0 : 24; // the title below a page
    const double roomX = width() * (wall ? 0.80 : 0.86), roomY = height() * (wall ? 0.72 : 0.90);
    double w = (roomX - (columns - 1) * gap) / columns;
    w = qMin(w, ((roomY - rows * under - (rows - 1) * gap) / rows) * cardShape);
    w = qBound(60.0, w, 300.0);
    const double h = w / cardShape;
    const double totalW = columns * w + (columns - 1) * gap, totalH = rows * (h + under) + (rows - 1) * gap;
    const QPointF middle(width() / 2.0, height() * (wall ? 0.46 : 0.5));
    // The wall bends towards the viewer at its ends: there, everything is larger.
    auto bent = [&](double x, double y) {
        const double u = (x - middle.x()) / (totalW / 2);
        const double grow = 1 + 0.16 * u * u;
        return QPointF(middle.x() + (x - middle.x()) * (1 + 0.05 * u * u), middle.y() + (y - middle.y()) * grow);
    };
    for (int i = 0; i < m_cards.size(); ++i)
    {
        const double x = middle.x() - totalW / 2 + (i % columns) * (w + gap),
                     y = middle.y() - totalH / 2 + (i / columns) * (h + under + gap);
        const QRectF r(x, y, w, h);
        m_cards[i].shape = wall ? QPolygonF{bent(r.left(), r.top()), bent(r.right(), r.top()),
                                      bent(r.right(), r.bottom()), bent(r.left(), r.bottom())}
                                : QPolygonF{r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()};
    }
}

void StartPage::showEvent(QShowEvent*)
{
    if (m_stale)
        refill();
}

void StartPage::resizeEvent(QResizeEvent*)
{
    m_pictures.clear();
    arrange();
}

int StartPage::at(const QPointF& p) const
{
    for (int i = 0; i < m_cards.size(); ++i)
        if (m_cards[i].shape.containsPoint(p, Qt::OddEvenFill))
            return i;
    return -1;
}

QPixmap StartPage::picture(const Card& card, const QSize& size)
{
    const QString key = card.folder.isEmpty() ? card.url.toString() : card.folder;
    const auto known = m_pictures.constFind(key);
    if (known != m_pictures.constEnd())
        return *known;
    const qreal dpr = devicePixelRatioF();
    QPixmap out(size * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::white);
    QPainter p(&out);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const QRectF all(QPointF(0, 0), size);
    const QPixmap page = card.icon ? QPixmap() : Thumbnails::load(card.url);
    const QPixmap own = card.folder.isEmpty() && page.isNull() ? Icons::best(card.url) : QPixmap();
    if (!card.folder.isEmpty())
    {
        paintFolder(p, all, card.folder);
    }
    else if (!card.icon && own.width() >= 57)
    {
        // A page not seen yet: its site's picture, in the middle of a blank one.
        const double side = size.height() * 0.5;
        const QRectF r(all.center().x() - side / 2, all.center().y() - side / 2, side, side);
        p.setClipPath(Paint::roundRect(r, side * 0.18));
        p.drawPixmap(r, own, QRectF(own.rect()));
    }
    else if (own.width() >= 57)
    {
        p.drawPixmap(all, own, QRectF(own.rect()));
    }
    else if (!own.isNull())
    {
        // A tab's small picture would blur at this size.
        p.drawPixmap(QRectF(all.center().x() - 16, all.center().y() - 16, 32, 32), own, QRectF(own.rect()));
    }
    else if (card.icon)
    {
        p.fillRect(all, QColor(150, 150, 158));
        p.setPen(QColor(255, 255, 255, 235));
        p.setFont(Theme::font(size.height() * 0.52));
        p.drawText(all, Qt::AlignCenter, Address::site(card.url).left(1).toUpper());
    }
    else if (!page.isNull())
    {
        p.drawPixmap(all, page, QRectF(page.rect()));
    }
    else
    {
        // Its first letter stands in for a site without a picture.
        const double side = size.height() * 0.5;
        const QRectF r(all.center().x() - side / 2, all.center().y() - side / 2, side, side);
        p.fillPath(Paint::roundRect(r, side * 0.18), QColor(150, 150, 158));
        p.setPen(QColor(255, 255, 255, 235));
        p.setFont(Theme::font(side * 0.55));
        p.drawText(r, Qt::AlignCenter, Address::site(card.url).left(1).toUpper());
    }
    p.end();
    m_pictures.insert(key, out);
    return out;
}

void StartPage::paintFolder(QPainter& p, const QRectF& all, const QString& folder)
{
    static constexpr int across = 3, side = 15, step = 18;
    p.fillRect(all, Theme::dark() ? QColor(70, 70, 73) : QColor(222, 222, 223));
    const double first = (all.width() - (across - 1) * step - side) / 2;
    int i = 0;
    for (const Bookmark& b : Library::instance().bookmarks())
    {
        if (b.folder != folder)
            continue;
        const QRectF r(first + i % across * step, first + i / across * step, side, side);
        const QPixmap own = Icons::best(b.url);
        if (own.isNull())
        {
            p.fillRect(r, QColor(150, 150, 158));
            p.setPen(QColor(255, 255, 255, 235));
            p.setFont(Theme::font(9));
            p.drawText(r, Qt::AlignCenter, Address::site(b.url).left(1).toUpper());
        }
        else
        {
            p.fillRect(r, Qt::white);
            p.drawPixmap(r, own, QRectF(own.rect()));
        }
        if (++i == across * across)
            break;
    }
}

static QPainterPath outline(const QPolygonF& shape)
{
    QPainterPath path;
    path.addPolygon(shape);
    path.closeSubpath();
    return path;
}

void StartPage::paintWall(QPainter& p)
{
    QRadialGradient back(QPointF(width() / 2.0, height() * 0.95), qMax(width(), height()) * 0.8);
    back.setColorAt(0, QColor(74, 74, 78));
    back.setColorAt(0.5, QColor(30, 30, 32));
    back.setColorAt(1, QColor(4, 4, 5));
    p.fillRect(rect(), back);
    for (int i = 0; i < m_cards.size(); ++i)
    {
        const Card& c = m_cards[i];
        const QSize size(int(c.shape.boundingRect().width()), int(c.shape.boundingRect().width() / cardShape));
        const QPixmap page = picture(c, size);
        const QPolygonF flat{
            QPointF(0, 0), QPointF(size.width(), 0), QPointF(size.width(), size.height()), QPointF(0, size.height())};
        QTransform t;
        if (!QTransform::quadToQuad(flat, c.shape, t))
            continue;
        p.save();
        p.setTransform(t, true);
        p.drawPixmap(0, 0, page);
        if (i == m_pressed)
            p.fillRect(QRect(QPoint(0, 0), size), QColor(0, 0, 0, 90));
        p.restore();
        p.setPen(QPen(i == m_hover ? QColor(64, 150, 255) : QColor(0, 0, 0, 160), i == m_hover ? 4 : 1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(outline(c.shape));

        if (i + columns < m_cards.size())
            continue;
        // The floor shines a little below the lowest page of each column.
        const double drop = (c.shape[3].y() - c.shape[0].y()) * 0.45;
        const QPolygonF below{c.shape[3], c.shape[2], c.shape[2] + QPointF(0, drop), c.shape[3] + QPointF(0, drop)};
        const double part = size.height() * 0.45;
        const QPolygonF lower{QPointF(0, size.height()), QPointF(size.width(), size.height()),
            QPointF(size.width(), size.height() - part), QPointF(0, size.height() - part)};
        if (QTransform::quadToQuad(lower, below, t))
        {
            p.save();
            p.setClipPath(outline(below));
            p.setOpacity(0.28);
            p.setTransform(t, true);
            p.drawPixmap(0, 0, page);
            p.restore();
            QLinearGradient fade(0, below[0].y(), 0, below[3].y());
            fade.setColorAt(0, QColor(30, 30, 32, 0));
            fade.setColorAt(1, QColor(30, 30, 32, 255));
            p.fillPath(outline(below), fade);
        }
    }
    if (m_hover >= 0)
    {
        const QRectF label(0, height() - 40, width(), 22);
        p.setFont(Theme::font(13, true));
        p.setPen(Qt::white);
        p.drawText(
            label, Qt::AlignCenter, p.fontMetrics().elidedText(m_cards[m_hover].title, Qt::ElideRight, width() - 80));
    }
}

void StartPage::paintSheet(QPainter& p)
{
    const bool dark = Theme::dark();
    p.fillRect(rect(), dark ? QColor(44, 44, 46) : QColor(236, 236, 236));
    p.setFont(Theme::font(11));
    for (int i = 0; i < m_cards.size(); ++i)
    {
        const Card& c = m_cards[i];
        const QRectF r = c.shape.boundingRect();
        for (int s = 4; s > 0; --s)
            p.fillRect(r.adjusted(-s, -s + 2, s, s + 2), QColor(0, 0, 0, 9));
        p.drawPixmap(r.topLeft(), picture(c, r.size().toSize()));
        if (i == m_pressed)
            p.fillRect(r, QColor(0, 0, 0, 70));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(i == m_hover ? QColor(56, 132, 230) : QColor(0, 0, 0, 90), i == m_hover ? 3 : 1));
        p.drawRect(r);
        p.setPen(dark ? QColor(215, 215, 215) : QColor(70, 70, 70));
        p.drawText(QRectF(r.left(), r.bottom() + 5, r.width(), 16), Qt::AlignCenter,
            p.fontMetrics().elidedText(c.title, Qt::ElideRight, int(r.width())));
    }
}

void StartPage::paintFavorites(QPainter& p)
{
    const bool dark = Theme::dark();
    p.fillRect(rect(), dark ? QColor(40, 40, 42) : QColor(236, 236, 236));
    p.setPen(dark ? QColor(190, 190, 192) : QColor(110, 110, 112));
    p.setFont(Theme::font(13));
    for (const auto& h : m_headings)
        p.drawText(QRect(0, h.second.y(), width(), 18), Qt::AlignCenter, h.first);
    p.setFont(Theme::font(11));
    for (int i = 0; i < m_cards.size(); ++i)
    {
        const QRectF r = m_cards[i].shape.boundingRect();
        const QPainterPath shape = Paint::roundRect(r, 3);
        for (int s = 3; s > 0; --s)
            p.fillPath(Paint::roundRect(r.adjusted(-s, -s + 1, s, s + 1), 3 + s), QColor(0, 0, 0, dark ? 24 : 10));
        p.save();
        p.setClipPath(shape);
        p.drawPixmap(r.topLeft(), picture(m_cards[i], r.size().toSize()));
        if (i == m_pressed || i == m_hover)
            p.fillRect(r, QColor(0, 0, 0, i == m_pressed ? 80 : 26));
        p.restore();
        p.setPen(dark ? QColor(210, 210, 210) : QColor(80, 80, 80));
        p.drawText(QRectF(r.center().x() - iconStep / 2.0 + 4, r.bottom() + 7, iconStep - 8, 16), Qt::AlignCenter,
            p.fontMetrics().elidedText(m_cards[i].title, Qt::ElideRight, iconStep - 8));
    }
}

void StartPage::paintZoom(QPainter& p)
{
    const QRectF from = m_cards[m_zoomed].shape.boundingRect();
    const QRectF to(0, 0, width(), width() / cardShape);
    const double part = m_zoom.currentValue().toDouble();
    const QRectF r(
        from.topLeft() + (to.topLeft() - from.topLeft()) * part, from.size() + (to.size() - from.size()) * part);
    const QPixmap page = picture(m_cards[m_zoomed], from.size().toSize());
    p.fillRect(r.adjusted(0, 0, 0, height() * part), Qt::white);
    p.drawPixmap(r, page, QRectF(page.rect()));
}

void StartPage::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const Layout::StartStyle style = Layout::current().start;
    if (style == Layout::Wall)
        paintWall(p);
    else if (style == Layout::Sheet)
        paintSheet(p);
    else
        paintFavorites(p);
    if (m_zoomed >= 0)
        paintZoom(p);
    if (m_cards.isEmpty())
    {
        p.setFont(Theme::font(13));
        p.setPen(QColor(140, 140, 140));
        p.drawText(rect(), Qt::AlignCenter, tr("The sites you visit most will appear here."));
    }
}

void StartPage::mouseMoveEvent(QMouseEvent* e)
{
    const int over = at(e->position());
    if (over == m_hover)
        return;
    m_hover = over;
    setCursor(over >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void StartPage::leaveEvent(QEvent*)
{
    m_hover = -1;
    update();
}

void StartPage::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::RightButton)
        return;
    m_pressed = m_zoomed < 0 ? at(e->position()) : -1;
    update();
}

void StartPage::mouseReleaseEvent(QMouseEvent* e)
{
    const int i = m_pressed;
    m_pressed = -1;
    update();
    if (i < 0 || i != at(e->position()))
        return;
    if (!m_cards[i].folder.isEmpty())
    {
        QMenu menu;
        FolderMenu::fill(menu, m_cards[i].folder, [this](const QUrl& url, bool newTab) { emit opened(url, newTab); });
        menu.exec(mapToGlobal(m_cards[i].shape.boundingRect().bottomLeft().toPoint()));
        return;
    }
    const bool newTab = e->button() == Qt::MiddleButton || (e->modifiers() & Qt::ControlModifier);
    if (!newTab && Layout::current().start != Layout::Favorites)
    {
        m_zoomed = i;
        m_hover = -1;
        m_zoom.start();
        return;
    }
    emit opened(m_cards[i].url, newTab);
}

void StartPage::contextMenuEvent(QContextMenuEvent* e)
{
    const int i = at(e->pos());
    if (i < 0 || !m_cards[i].folder.isEmpty())
        return;
    const Card c = m_cards[i];
    QMenu menu;
    menu.addAction(tr("Open"), this, [this, c] { emit opened(c.url, false); });
    menu.addAction(tr("Open in New Tab"), this, [this, c] { emit opened(c.url, true); });
    menu.addSeparator();
    menu.addAction(tr("Remove"), this, [c] {
        if (c.bookmark)
        {
            const QList<Bookmark>& all = Library::instance().bookmarks();
            for (int k = 0; k < all.size(); ++k)
                if (all[k].url == c.url)
                {
                    Library::instance().removeBookmark(k);
                    return;
                }
            return;
        }
        QStringList hidden = Settings::instance().value("HiddenSites").toStringList();
        hidden << c.url.host();
        Settings::instance().set("HiddenSites", hidden);
    });
    menu.exec(e->globalPos());
}
