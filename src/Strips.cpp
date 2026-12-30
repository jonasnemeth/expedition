#include "Strips.h"

#include "AquaPaint.h"
#include "AquaTheme.h"
#include "AquaWidgets.h"
#include "Artwork.h"
#include "FolderMenu.h"
#include "Layout.h"
#include "Library.h"
#include "Prompt.h"
#include "Settings.h"
#include "Slide.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QToolTip>
#include <cmath>

using namespace Aqua;

static constexpr int stripHeight = 24;
static constexpr int longestBookmark = 160;
static constexpr int settleMs = 220;
static constexpr int bookmarkPadding = 9;
static constexpr int folderArrow = 10; // the room for it

// The strips carry on in the toolbar's last colour, so all of it reads as one piece.
static QColor barColor(const QWidget* w)
{
    return Theme::isActive(w) ? Theme::c().barBottom : Theme::c().barBottomInactive;
}

static QColor lineColor(const QWidget* w)
{
    return Theme::isActive(w) ? Theme::c().barLine : Theme::c().barLineInactive;
}

static QColor inkColor(const QWidget* w)
{
    return Theme::isActive(w) ? Theme::c().titleText : Theme::c().titleTextInactive;
}

BookmarkStrip::BookmarkStrip(QWidget* parent) : QWidget(parent)
{
    setFixedHeight(stripHeight);
    setMouseTracking(true);
    connect(&Library::instance(), &Library::bookmarksChanged, this, &BookmarkStrip::arrange);
    connect(&Theme::instance(), &Theme::changed, this, &BookmarkStrip::arrange);
    arrange();
}

QRect BookmarkStrip::moreRect() const
{
    return QRect(width() - 26, 0, 26, stripHeight);
}

void BookmarkStrip::arrange()
{
    m_rects.clear();
    m_items.clear();
    const QList<Bookmark>& library = Library::instance().bookmarks();
    for (int i = 0; i < library.size(); ++i)
        if (library[i].folder.isEmpty())
            m_items << i;
    m_hover = m_pressed = -1;
    const Layout& layout = Layout::current();
    const QFontMetrics fm(Theme::font(11, layout.boldBookmarks));
    const QList<Bookmark> all = shown();
    const int start = layout.barButtons ? sitesRect().right() + 6 : 8;
    int x = start;
    for (int i = 0; i < all.size(); ++i)
    {
        const int w = qMin(longestBookmark, fm.horizontalAdvance(all[i].title)) + 2 * bookmarkPadding +
                      (all[i].folder.isEmpty() ? 0 : folderArrow);
        const int room = i + 1 < all.size() ? moreRect().left() : width() - 8;
        if (x + w > room)
            break;
        m_rects << QRect(x, 3, w, 17);
        x += w;
    }
    if (layout.centredBookmarks && m_rects.size() == all.size())
        for (QRect& r : m_rects)
            r.translate((width() - x - start) / 2, 0);
    update();
}

QRect BookmarkStrip::sidebarRect() const
{
    return QRect(8, 2, 24, 19);
}
QRect BookmarkStrip::sitesRect() const
{
    return QRect(34, 2, 26, 19);
}

QList<Bookmark> BookmarkStrip::shown() const
{
    QList<Bookmark> list;
    for (int i : m_items)
        list << Library::instance().bookmarks().value(i);
    for (const QString& folder : Library::instance().folders())
        list << Bookmark{folder, {}, folder};
    return list;
}

int BookmarkStrip::at(const QPoint& p) const
{
    for (int i = 0; i < m_rects.size(); ++i)
        if (m_rects[i].contains(p))
            return i;
    return -1;
}

void BookmarkStrip::resizeEvent(QResizeEvent*)
{
    arrange();
}

void BookmarkStrip::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.translate(0, height() - stripHeight); // while it slides
    const Colors& c = Theme::c();
    p.fillRect(rect(), barColor(this));
    p.fillRect(QRect(0, stripHeight - 1, width(), 1), lineColor(this));
    p.setRenderHint(QPainter::Antialiasing, true);
    if (Layout::current().barButtons)
    {
        Artwork::book()(p, sidebarRect(), m_down == 1 ? inkColor(this).darker(180) : inkColor(this));
        Artwork::sites()(p, sitesRect(), m_down == 2 ? inkColor(this).darker(180) : inkColor(this));
        p.setRenderHint(QPainter::Antialiasing, true);
    }
    const QFont font = Theme::font(11, Layout::current().boldBookmarks);
    const QFontMetrics fm(font);
    p.setFont(font);
    const QList<Bookmark> all = shown();
    if (all.isEmpty())
    {
        p.setFont(Theme::font(11));
        Paint::embossText(p, QRectF(Layout::current().barButtons ? 68 : 16, 2, width() - 84, 18),
            Qt::AlignLeft | Qt::AlignVCenter, tr("Bookmarks you add appear here."), c.secondaryText, c.titleShadow);
        return;
    }
    for (int i = 0; i < m_rects.size(); ++i)
    {
        const QRectF r = m_rects[i];
        const bool lit = i == m_hover || i == m_pressed;
        if (lit)
        {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, i == m_pressed ? 130 : 80));
            p.drawPath(Paint::capsule(r));
        }
        const QString text = fm.elidedText(all[i].title, Qt::ElideRight, longestBookmark);
        const bool folder = !all[i].folder.isEmpty();
        const QColor ink = lit ? QColor(255, 255, 255) : inkColor(this);
        Paint::embossText(p, r.adjusted(0, 0, folder ? -folderArrow : 0, 0), Qt::AlignCenter, text, ink,
            lit ? QColor(0, 0, 0, 90) : c.titleShadow);
        if (folder)
            Paint::triangle(p, QPointF(r.right() - bookmarkPadding - 1, r.center().y() + 0.5), 6, Qt::DownArrow, ink);
    }
    if (m_rects.size() < all.size())
        Paint::embossText(
            p, moreRect().adjusted(0, 0, 0, -2), Qt::AlignCenter, QStringLiteral("»"), inkColor(this), c.titleShadow);
}

void BookmarkStrip::mousePressEvent(QMouseEvent* e)
{
    m_down = e->button() != Qt::LeftButton || !Layout::current().barButtons ? 0
             : sidebarRect().contains(e->pos())                             ? 1
             : sitesRect().contains(e->pos())                               ? 2
                                                                            : 0;
    if (m_down)
    {
        update();
        return;
    }
    if (e->button() == Qt::LeftButton && m_rects.size() < shown().size() && moreRect().contains(e->pos()))
    {
        showMore();
        return;
    }
    m_pressPos = e->pos();
    m_moved = false;
    m_pressed = e->button() == Qt::RightButton ? -1 : at(e->pos());
    update();
    if (m_pressed >= m_items.size())
        showFolder(m_pressed);
}

void BookmarkStrip::mouseMoveEvent(QMouseEvent* e)
{
    const int over = at(e->pos());
    if (m_pressed >= 0 && (e->buttons() & Qt::LeftButton))
    {
        if ((e->pos() - m_pressPos).manhattanLength() >= QApplication::startDragDistance() && over >= 0 &&
            over < m_items.size() && over != m_pressed)
        {
            const int pressed = m_pressed; // arrange() lets go of it
            Library::instance().moveBookmark(m_items[pressed], m_items[over]);
            m_pressed = over;
            m_moved = true;
            m_pressPos = e->pos();
            update();
        }
        return;
    }
    if (over != m_hover)
    {
        m_hover = over;
        update();
    }
}

void BookmarkStrip::mouseReleaseEvent(QMouseEvent* e)
{
    if (m_down)
    {
        const int which = m_down;
        m_down = 0;
        update();
        if (which == 1 && sidebarRect().contains(e->pos()))
            emit sidebarClicked();
        else if (which == 2 && sitesRect().contains(e->pos()))
            emit sitesClicked();
        return;
    }
    const int i = m_pressed;
    m_pressed = -1;
    update();
    if (i < 0 || m_moved || at(e->pos()) != i)
        return;
    emit opened(shown()[i].url, e->button() == Qt::MiddleButton || (e->modifiers() & Qt::ControlModifier));
}

void BookmarkStrip::leaveEvent(QEvent*)
{
    m_hover = -1;
    update();
}

void BookmarkStrip::showFolder(int i)
{
    QMenu menu;
    FolderMenu::fill(menu, shown()[i].folder, [this](const QUrl& url, bool newTab) { emit opened(url, newTab); });
    menu.exec(mapToGlobal(m_rects[i].bottomLeft() + QPoint(0, 3)));
    m_pressed = m_hover = -1;
    update();
}

void BookmarkStrip::showMore()
{
    QMenu menu;
    const QList<Bookmark> all = shown();
    for (int i = m_rects.size(); i < all.size(); ++i)
        if (!all[i].folder.isEmpty())
            FolderMenu::fill(*menu.addMenu(QString(all[i].title).replace(QLatin1Char('&'), QStringLiteral("&&"))),
                all[i].folder, [this](const QUrl& url, bool newTab) { emit opened(url, newTab); });
        else
            menu.addAction(QString(all[i].title).replace(QLatin1Char('&'), QStringLiteral("&&")), this,
                [this, url = all[i].url] { emit opened(url, false); });
    menu.exec(mapToGlobal(moreRect().bottomLeft()));
}

void BookmarkStrip::contextMenuEvent(QContextMenuEvent* e)
{
    const int i = at(e->pos());
    if (i < 0 || i >= m_items.size())
    {
        QMenu menu;
        menu.addAction(tr("Hide Bookmarks Bar"), this, [] { Settings::instance().set("BookmarksBar", false); });
        menu.exec(e->globalPos());
        return;
    }
    const Bookmark b = shown()[i];
    const int stored = m_items[i];
    QMenu menu;
    menu.addAction(tr("Open"), this, [this, b] { emit opened(b.url, false); });
    menu.addAction(tr("Open in New Tab"), this, [this, b] { emit opened(b.url, true); });
    menu.addSeparator();
    menu.addAction(tr("Rename…"), this, [this, stored, b] {
        if (const auto name = prompt(window(), tr("Name of the bookmark:"), {{QString(), b.title, false}}, tr("OK")))
            Library::instance().renameBookmark(stored, name->first());
    });
    menu.addAction(tr("Delete"), this, [stored] { Library::instance().removeBookmark(stored); });
    menu.exec(e->globalPos());
}

bool BookmarkStrip::event(QEvent* e)
{
    if (e->type() == QEvent::ToolTip)
    {
        auto* help = static_cast<QHelpEvent*>(e);
        const int i = at(help->pos());
        if (i >= 0 && i < m_items.size())
            QToolTip::showText(help->globalPos(), shown()[i].url.toDisplayString().toHtmlEscaped(), this);
        else
            QToolTip::hideText();
        return true;
    }
    if (e->type() == QEvent::WindowActivate || e->type() == QEvent::WindowDeactivate)
        update();
    return QWidget::event(e);
}

TabStrip::TabStrip(QWidget* parent) : QWidget(parent)
{
    setFixedHeight(stripHeight);
    setMouseTracking(true);
    m_settling.setDuration(settleMs);
    m_settling.setStartValue(0.0);
    m_settling.setEndValue(1.0);
    m_settling.setEasingCurve(QEasingCurve::InOutQuad);
    connect(&m_settling, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) { place(v.toDouble()); });
    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    connect(&Settings::instance(), &Settings::changed, this, qOverload<>(&QWidget::update));
}

void TabStrip::insertTab(int i, const QString& title)
{
    const double left = i > 0 && i <= m_tabs.size() ? m_tabs[i - 1].left + m_tabs[i - 1].width : 0;
    m_tabs.insert(i, {title, {}, left, 0});
    if (m_current >= i)
        ++m_current;
    settle();
}

void TabStrip::removeTab(int i)
{
    m_tabs.removeAt(i);
    if (m_current > i || m_current >= m_tabs.size())
        --m_current;
    m_hover = m_closePressed = -1;
    m_dragging = m_pulled = false;
    settle();
}

// The tabs go to their places over a moment; the one that's dragged isn't told to.
void TabStrip::settle()
{
    m_from.clear();
    for (const Tab& t : std::as_const(m_tabs))
        m_from << qMakePair(t.left, t.width);
    m_settling.stop();
    if (!isVisible())
    {
        place(1);
        return;
    }
    m_settling.start();
}

void TabStrip::place(double part)
{
    for (int i = 0; i < m_tabs.size(); ++i)
    {
        const QRect to = tabRect(i);
        const auto from = m_from.value(i, qMakePair(double(to.left()), double(to.width())));
        if (!m_pulled || i != m_current)
            m_tabs[i].left = from.first + (to.left() - from.first) * part;
        m_tabs[i].width = from.second + (to.width() - from.second) * part;
    }
    update();
}

QRect TabStrip::shownRect(int i) const
{
    const int left = qRound(m_tabs[i].left);
    return QRect(left, 0, qRound(m_tabs[i].left + m_tabs[i].width) - left, stripHeight);
}

void TabStrip::resizeEvent(QResizeEvent* e)
{
    if (e->size().width() == e->oldSize().width())
        return;
    m_settling.stop();
    m_from.clear();
    place(1);
}

void TabStrip::setTab(int i, const QString& title, const QIcon& icon)
{
    m_tabs[i].title = title;
    m_tabs[i].icon = icon;
    update();
}

void TabStrip::setCurrent(int i)
{
    m_current = i;
    update();
}

QRect TabStrip::plusRect() const
{
    return QRect(width() - 26, 0, 26, stripHeight);
}

QRect TabStrip::tabRect(int i) const
{
    // Tabs share the whole width; the edges are rounded so no gap opens between them.
    const int room = plusRect().left();
    const int n = qMax(1, int(m_tabs.size()));
    const int left = room * i / n;
    return QRect(left, 0, room * (i + 1) / n - left, stripHeight);
}

QRect TabStrip::closeRect(int i) const
{
    const QRect r = shownRect(i);
    return QRect(r.left() + 6, 5, 14, 14);
}

int TabStrip::at(const QPoint& p) const
{
    for (int i = 0; i < m_tabs.size(); ++i)
        if (tabRect(i).contains(p))
            return i;
    return -1;
}

void TabStrip::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.translate(0, height() - stripHeight); // while it slides
    const Colors& c = Theme::c();
    const QColor bar = barColor(this);
    const QColor line = lineColor(this);
    const QColor behind = bar.darker(c.dark ? 130 : 112);
    p.fillRect(rect(), behind);
    const QFont font = Theme::font(11, Layout::current().boldTabs);
    p.setFont(font);
    const QFontMetrics fm(font);
    for (int k = 0; k < m_tabs.size(); ++k)
    {
        // The one in front may be dragged over the others, so it comes last.
        const int i = m_current < 0 || k < m_current ? k : k + 1 < m_tabs.size() ? k + 1 : m_current;
        const QRect r = shownRect(i);
        const bool current = i == m_current;
        if (current)
            p.fillRect(r, bar);
        else if (i == m_hover)
            p.fillRect(r, behind.darker(106));
        if (!current)
            Paint::vgradient(p, QRectF(r.left(), 0, r.width(), 4), QColor(0, 0, 0, 38), QColor(0, 0, 0, 0));
        p.fillRect(QRect(r.right(), 0, 1, stripHeight), line);
        if (m_pulled && current)
            p.fillRect(QRect(r.left() - 1, 0, 1, stripHeight), line);

        // What's left over once the close button has its place on both sides.
        QRect text = r.adjusted(24, 0, -24, -1);
        if (text.width() > 12)
        {
            const bool icon = Settings::on("ShowTabIcons") && !m_tabs[i].icon.isNull() && text.width() > 60;
            const QString title = fm.elidedText(m_tabs[i].title, Qt::ElideRight, text.width() - (icon ? 20 : 0));
            if (icon)
            {
                const int w = fm.horizontalAdvance(title) + 20;
                const int x = text.left() + qMax(0, (text.width() - w) / 2);
                m_tabs[i].icon.paint(&p, QRect(x, 4, 16, 16));
                text.setLeft(x + 20);
                text.setWidth(w - 20 + 2);
            }
            QColor ink = inkColor(this);
            if (!current)
                ink.setAlphaF(0.7f);
            Paint::embossText(
                p, text, (icon ? Qt::AlignLeft : Qt::AlignHCenter) | Qt::AlignVCenter, title, ink, c.titleShadow);
        }
        if (i == m_hover && !m_dragging)
        {
            const QRectF x = closeRect(i);
            p.setRenderHint(QPainter::Antialiasing, true);
            if (m_overClose)
            {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0, 0, 0, m_closePressed == i ? 130 : 80));
                p.drawRoundedRect(x, 2.5, 2.5);
            }
            p.setPen(QPen(m_overClose ? QColor(255, 255, 255) : inkColor(this), 1.5, Qt::SolidLine, Qt::RoundCap));
            const QPointF m = x.center();
            p.drawLine(m + QPointF(-2.8, -2.8), m + QPointF(2.8, 2.8));
            p.drawLine(m + QPointF(-2.8, 2.8), m + QPointF(2.8, -2.8));
            p.setRenderHint(QPainter::Antialiasing, false);
        }
    }
    const QPointF m = QRectF(plusRect()).center();
    p.setPen(Qt::NoPen);
    p.fillRect(QRectF(qRound(m.x()) - 4, qRound(m.y()) - 1, 9, 1.5), inkColor(this));
    p.fillRect(QRectF(qRound(m.x()) - 0.25, qRound(m.y()) - 4.75, 1.5, 9), inkColor(this));
    p.fillRect(QRect(0, stripHeight - 1, width(), 1), line);
}

void TabStrip::mousePressEvent(QMouseEvent* e)
{
    const int i = at(e->pos());
    if (e->button() == Qt::MiddleButton && i >= 0)
    {
        emit closeClicked(i);
        return;
    }
    if (e->button() != Qt::LeftButton)
        return;
    if (plusRect().contains(e->pos()))
    {
        emit newTabClicked();
    }
    else if (i >= 0 && closeRect(i).contains(e->pos()))
    {
        m_closePressed = i;
        update();
    }
    else if (i >= 0)
    {
        m_dragging = true;
        m_grabbedAt = e->pos().x();
        emit chosen(i);
    }
}

void TabStrip::mouseMoveEvent(QMouseEvent* e)
{
    int i = at(e->pos());
    if (m_dragging && !m_pulled && m_tabs.size() > 1 &&
        std::abs(e->pos().x() - m_grabbedAt) >= QApplication::startDragDistance())
    {
        m_pulled = true;
        m_grabbedAt -= tabRect(m_current).left();
    }
    if (m_pulled)
    {
        m_tabs[m_current].left =
            qBound(0.0, double(e->pos().x() - m_grabbedAt), plusRect().left() - m_tabs[m_current].width);
        // Where its middle is counts, or it could not be pulled past the ends.
        i = at(QPoint(int(m_tabs[m_current].left + m_tabs[m_current].width / 2), 0));
    }
    if (m_pulled && i >= 0 && i != m_current)
    {
        // Move only once the pointer is over where the tab will be, or two
        // tabs would swap back and forth under it.
        const int from = m_current;
        m_tabs.move(from, i);
        m_current = i;
        settle();
        emit moved(from, i);
    }
    m_hover = i;
    m_overClose = i >= 0 && closeRect(i).contains(e->pos());
    update();
}

void TabStrip::mouseReleaseEvent(QMouseEvent* e)
{
    const int i = m_closePressed;
    m_closePressed = -1;
    m_dragging = false;
    if (m_pulled)
    {
        m_pulled = false;
        settle();
    }
    update();
    if (i >= 0 && closeRect(i).contains(e->pos()))
        emit closeClicked(i);
}

void TabStrip::mouseDoubleClickEvent(QMouseEvent* e)
{
    // A fast second click on + or a close button is just another click.
    const int i = at(e->pos());
    if (plusRect().contains(e->pos()) || (i >= 0 && closeRect(i).contains(e->pos())))
        mousePressEvent(e);
}

void TabStrip::leaveEvent(QEvent*)
{
    m_hover = -1;
    m_overClose = false;
    update();
}

void TabStrip::contextMenuEvent(QContextMenuEvent* e)
{
    const int i = at(e->pos());
    QMenu menu;
    menu.addAction(tr("New Tab"), this, &TabStrip::newTabClicked);
    if (i >= 0)
    {
        menu.addSeparator();
        menu.addAction(tr("Close Tab"), this, [this, i] { emit closeClicked(i); });
        menu.addAction(tr("Close Other Tabs"), this, [this, i] {
            emit closeOthersClicked(i);
        })->setEnabled(m_tabs.size() > 1);
        menu.addSeparator();
        menu.addAction(tr("Reload Tab"), this, [this, i] { emit reloadClicked(i); });
    }
    menu.exec(e->globalPos());
}

bool TabStrip::event(QEvent* e)
{
    if (e->type() == QEvent::ToolTip)
    {
        auto* help = static_cast<QHelpEvent*>(e);
        const int i = at(help->pos());
        if (i >= 0)
            QToolTip::showText(help->globalPos(), m_tabs[i].title.toHtmlEscaped(), this);
        else
            QToolTip::hideText();
        return true;
    }
    if (e->type() == QEvent::WindowActivate || e->type() == QEvent::WindowDeactivate)
        update();
    return QWidget::event(e);
}

FindStrip::FindStrip(QWidget* parent) : QWidget(parent)
{
    setFixedHeight(30);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(8, 0, 8, 1);
    row->setSpacing(6);
    m_result = new QLabel;
    m_result->setFont(Theme::font(11));
    auto* steps = new Segmented(Segmented::Momentary, Segmented::Textured);
    steps->addSegment(
        [](QPainter& p, const QRectF& r, const QColor& c) { Paint::triangle(p, r.center(), 8, Qt::LeftArrow, c); }, 24);
    steps->addSegment([](QPainter& p, const QRectF& r, const QColor& c) {
        Paint::triangle(p, r.center(), 8, Qt::RightArrow, c);
    }, 24);
    steps->setSegmentToolTip(0, tr("Find previous"));
    steps->setSegmentToolTip(1, tr("Find next"));
    auto* field = new SearchField;
    field->setPreferredWidth(220);
    m_edit = field->edit();
    m_edit->installEventFilter(this);
    auto* done = new QPushButton(tr("Done"));
    row->addStretch();
    row->addWidget(m_result);
    row->addWidget(steps);
    row->addWidget(field);
    row->addWidget(done);
    connect(field, &SearchField::textChanged, this, [this](const QString& text) {
        if (text.isEmpty())
            m_result->clear();
        emit find(text, false);
    });
    connect(steps, &Segmented::clicked, this, [this](int i) { emit find(text(), i == 0); });
    connect(done, &QPushButton::clicked, this, &FindStrip::closed);
    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void FindStrip::open()
{
    Slide::bar(this, true, sizeHint().height(), false);
    m_edit->setFocus();
    m_edit->selectAll();
}

QString FindStrip::text() const
{
    return m_edit->text();
}
void FindStrip::setFound(bool any)
{
    m_result->setText(any ? QString() : tr("Not found"));
}

void FindStrip::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.fillRect(rect(), barColor(this));
    p.fillRect(QRect(0, height() - 1, width(), 1), lineColor(this));
}

bool FindStrip::eventFilter(QObject*, QEvent* e)
{
    if (e->type() != QEvent::KeyPress)
        return false;
    auto* key = static_cast<QKeyEvent*>(e);
    if (key->key() == Qt::Key_Escape)
    {
        emit closed();
        return true;
    }
    if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
    {
        emit find(text(), key->modifiers() & Qt::ShiftModifier);
        return true;
    }
    return false;
}

CornerPlus::CornerPlus(QWidget* parent) : QWidget(parent)
{
    setFixedSize(26, 24);
    setToolTip(tr("Open a new tab"));
    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

void CornerPlus::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.fillRect(rect(), barColor(this).darker(Theme::dark() ? 125 : m_down ? 128 : underMouse() ? 118 : 112));
    p.fillRect(QRect(0, 0, 1, height()), lineColor(this));
    p.fillRect(QRect(0, 0, width(), 1), lineColor(this));
    p.fillRect(QRect(0, height() - 1, width(), 1), lineColor(this));
    p.fillRect(QRectF(9, 11.5, 9, 1.5), inkColor(this));
    p.fillRect(QRectF(12.75, 7.75, 1.5, 9), inkColor(this));
}

void CornerPlus::enterEvent(QEnterEvent*)
{
    update();
}
void CornerPlus::leaveEvent(QEvent*)
{
    update();
}

void CornerPlus::mousePressEvent(QMouseEvent* e)
{
    m_down = e->button() == Qt::LeftButton;
    update();
}

void CornerPlus::mouseReleaseEvent(QMouseEvent* e)
{
    const bool click = m_down && rect().contains(e->pos());
    m_down = false;
    update();
    if (click)
        emit clicked();
}
