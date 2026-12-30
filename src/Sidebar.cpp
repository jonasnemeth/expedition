#include "Sidebar.h"

#include "Address.h"
#include "AquaPaint.h"
#include "AquaTheme.h"
#include "AquaWidgets.h"
#include "Artwork.h"
#include "Icons.h"
#include "Layout.h"
#include "Library.h"
#include "Pictures.h"
#include "Prompt.h"

#include <QHelpEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QLineF>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <functional>

using namespace Aqua;

static constexpr int largeIcon = 26;
static constexpr int indexRole = Qt::UserRole;
static constexpr int urlRole = Qt::UserRole + 1;
static constexpr int folderRole = Qt::UserRole + 2;
static constexpr int siteRole = Qt::UserRole + 3; // only in the grey reading list
static constexpr int articleHeight = 66;

static bool grey()
{
    return Layout::current().greySidebar;
}

// Safari 7's: a picture and a name for each, the one in use brighter.
class NamedTabs : public QWidget
{
  public:
    NamedTabs(int selected, const std::function<void(int)>& chosen) : m_selected(selected), m_chosen(chosen)
    {
        setFixedHeight(50);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setFont(Theme::font(11, true));
        for (int i = 0; i < 2; ++i)
        {
            const QRectF r = place(i);
            const QRectF above(r.left(), 2, r.width(), 28);
            const bool selected = i == m_selected;
            const QColor ink(255, 255, 255, selected ? 255 : 205);
            if (selected)
                paintGlow(p, i, above);
            p.setOpacity(ink.alphaF());
            paintIcon(p, i, above);
            p.setOpacity(1);
            Paint::embossText(p, QRectF(r.left(), 28, r.width(), 16), Qt::AlignCenter,
                i ? Sidebar::tr("Reading List") : Sidebar::tr("Bookmarks"), ink, QColor(0, 0, 0, 90));
        }
        p.fillRect(QRectF(place(1).left(), 10, 1, 28), QColor(255, 255, 255, 60));
        p.fillRect(QRect(0, height() - 2, width(), 1), QColor(0, 0, 0, 50));
        p.fillRect(QRect(0, height() - 1, width(), 1), QColor(255, 255, 255, 22));
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        m_selected = e->pos().x() >= place(1).left() ? 1 : 0;
        update();
        m_chosen(m_selected);
    }

  private:
    static void paintIcon(QPainter& p, int i, const QRectF& r)
    {
        if (!Pictures::centre(
                p, i ? QStringLiteral("SB_TabIconReadingList") : QStringLiteral("SB_TabIconBookmarks"), r))
            (i ? Artwork::glasses() : Artwork::book())(p, r, Qt::white);
    }
    // The chosen one shines: its icon again and again, a little further out each time.
    static void paintGlow(QPainter& p, int i, const QRectF& r)
    {
        static constexpr int reach = 4;
        static constexpr int directions = 12;
        for (int out = 1; out <= reach; ++out)
        {
            p.setOpacity(0.055 * (reach + 1 - out) / reach);
            for (int k = 0; k < directions; ++k)
            {
                p.save();
                p.translate(QLineF::fromPolar(out, 360.0 * k / directions).p2());
                paintIcon(p, i, r);
                p.restore();
            }
        }
        p.setOpacity(1);
    }
    QRect place(int i) const
    {
        static constexpr int each = 84;
        return QRect(width() / 2 + (i ? 0 : -each), 0, each, height());
    }

    int m_selected;
    std::function<void(int)> m_chosen;
};

// The bar at the sidebar's foot, with its plus.
class Foot : public QWidget
{
  public:
    explicit Foot(const std::function<void()>& clicked) : m_clicked(clicked)
    {
        setFixedHeight(30);
        setToolTip(Sidebar::tr("Add this page"));
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(QRect(0, 0, width(), 1), QColor(0, 0, 0, 50));
        p.fillRect(QRect(0, 1, width(), 1), QColor(255, 255, 255, 22));
        const QRectF plus(10, 2, 22, 28);
        if (!Pictures::centre(p, QStringLiteral("SB_NewFolder"), plus))
            Artwork::tabPlus()(p, plus, QColor(255, 255, 255, 220));
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && e->pos().x() < 40 && rect().contains(e->pos()))
            m_clicked();
    }

  private:
    std::function<void()> m_clicked;
};

// White letters with a shadow, as if they stood out from the grey.
class Raised : public QStyledItemDelegate
{
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (!grey())
        {
            QStyledItemDelegate::paint(p, option, index);
            return;
        }
        const QRect r = option.rect;
        const QString site = index.data(siteRole).toString();
        if (!site.isEmpty())
        {
            paintArticle(*p, r, option, index, site);
            return;
        }
        if (option.state & QStyle::State_Selected)
            p->fillRect(QRect(0, r.top(), option.widget->width(), r.height()), QColor(0, 0, 0, 60));
        const QSize size = option.decorationSize;
        index.data(Qt::DecorationRole)
            .value<QIcon>()
            .paint(p, QRect(r.left() + 2, r.top() + (r.height() - size.height()) / 2, size.width(), size.height()));
        const QRect words = r.adjusted(size.width() + 8, 0, -6, 0);
        p->setFont(option.font);
        Paint::embossText(*p, words, Qt::AlignLeft | Qt::AlignVCenter,
            p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, words.width()), QColor(255, 255, 255),
            QColor(0, 0, 0, 100));
    }

  private:
    // The reading list's: a title of up to two lines beside a large picture, and
    // the site below.
    static void paintArticle(
        QPainter& p, const QRect& r, const QStyleOptionViewItem& option, const QModelIndex& index, const QString& site)
    {
        static constexpr int picture = 28;
        const QColor shadow(0, 0, 0, 100);
        const QRect row(r.left() + 12, r.top() + 8, r.width() - 24, r.height() - 8);
        const QPixmap large = Icons::best(index.data(urlRole).toUrl());
        const QRect place(row.left(), row.top(), picture, picture);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if (large.width() >= picture)
            p.drawPixmap(place, large);
        else
            index.data(Qt::DecorationRole).value<QIcon>().paint(&p, place);
        p.setFont(option.font);
        const QFontMetrics fm = p.fontMetrics();
        const QRect title = row.adjusted(picture + 10, -2, 0, 0);
        QTextLayout layout(index.data().toString(), option.font);
        layout.beginLayout();
        const QTextLine first = layout.createLine();
        if (first.isValid())
            QTextLine(first).setLineWidth(title.width());
        const int split = first.isValid() ? first.textLength() : 0;
        layout.endLayout();
        const QString text = index.data().toString();
        const QString lines[] = {
            text.left(split).trimmed(), fm.elidedText(text.mid(split).trimmed(), Qt::ElideRight, title.width())};
        for (int i = 0; i < 2; ++i)
            Paint::embossText(p, QRect(title.left(), title.top() + i * fm.height(), title.width(), fm.height()),
                Qt::AlignLeft | Qt::AlignVCenter, lines[i], QColor(Qt::white), shadow);
        p.setFont(Theme::font(11));
        Paint::embossText(p, QRect(row.left(), row.top() + 36, row.width(), 16), Qt::AlignLeft | Qt::AlignVCenter,
            p.fontMetrics().elidedText(site, Qt::ElideRight, row.width()), QColor(255, 255, 255, 205), shadow);
        p.setPen(QPen(QColor(255, 255, 255, 80), 1, Qt::DotLine));
        p.drawLine(row.left(), r.bottom(), row.right(), r.bottom());
    }
};

Sidebar::Sidebar(QWidget* parent) : QWidget(parent)
{
    setMinimumWidth(160);
    m_tree = new QTreeWidget;
    m_tree->setHeaderHidden(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIconSize(QSize(16, 16));
    m_tree->setIndentation(14);
    m_tree->setUniformRowHeights(true);
    m_tree->setTextElideMode(Qt::ElideRight);
    m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->viewport()->setAutoFillBackground(false);
    m_tree->viewport()->installEventFilter(this);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 8, 1, 0);
    v->setSpacing(8);
    v->addWidget(m_tree, 1);
    m_foot = new Foot([this] { emit addClicked(m_list == 1); });
    v->addWidget(m_foot);
    m_tree->setItemDelegate(new Raised(m_tree));
    makeTabs();

    auto refill = [this] {
        m_stale = true;
        if (isVisible())
            fill();
    };
    connect(&Library::instance(), &Library::bookmarksChanged, this, refill);
    connect(&Library::instance(), &Library::readingListChanged, this, refill);
    connect(&Theme::instance(), &Theme::changed, this, [this, refill] {
        makeTabs();
        refill();
    });
    connect(m_tree, &QTreeWidget::itemCollapsed, this,
        [this](QTreeWidgetItem* i) { m_closed << i->data(0, folderRole).toString(); });
    connect(m_tree, &QTreeWidget::itemExpanded, this,
        [this](QTreeWidgetItem* i) { m_closed.removeAll(i->data(0, folderRole).toString()); });
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &Sidebar::showMenu);
}

void Sidebar::makeTabs()
{
    delete m_tabs;
    const auto choose = [this](int list) {
        m_list = list;
        fill();
    };
    auto* column = static_cast<QVBoxLayout*>(layout());
    m_foot->setVisible(grey());
    column->setSpacing(grey() ? 4 : 8);
    if (grey())
    {
        m_tabs = new NamedTabs(m_list, choose);
        column->setContentsMargins(0, 0, 1, 0);
        column->insertWidget(0, m_tabs);
        return;
    }
    auto* tabs = new Segmented(
        Segmented::SelectOne, Layout::current().blueSidebarTabs ? Segmented::SmallSquare : Segmented::Textured);
    if (Layout::current().blueSidebarTabs)
        tabs->setProperty("aquaGlyphOn", QColor(Qt::white));
    tabs->addSegment(Artwork::book(), 96);
    tabs->addSegment(Artwork::glasses(), 96);
    tabs->setSegmentToolTip(0, tr("Bookmarks"));
    tabs->setSegmentToolTip(1, tr("Reading List"));
    tabs->setSelected(m_list);
    connect(tabs, &Segmented::clicked, this, choose);
    m_tabs = tabs;
    column->setContentsMargins(0, 8, 1, 0);
    column->insertWidget(0, m_tabs, 0, Qt::AlignHCenter);
}

// A site's picture, on Safari's little sheet if there's one.
static QIcon iconOf(const QUrl& url)
{
    static const QString sheet = QStringLiteral("SB_BookmarksFavIconBase");
    if (!grey())
        return Icons::small(url);
    QPixmap pixmap(2 * largeIcon, 2 * largeIcon);
    pixmap.setDevicePixelRatio(2);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    // Still light in the dark, as many sites' pictures are black, but not glaring.
    p.setOpacity(Theme::dark() ? 0.8 : 1);
    Pictures::draw(p, sheet, QRectF(0, 0, largeIcon, largeIcon));
    p.setOpacity(1);
    Icons::small(url).paint(&p, QRect((largeIcon - 16) / 2, (largeIcon - 16) / 2, 16, 16));
    return QIcon(pixmap);
}

static QIcon folderIcon()
{
    const QIcon own = grey() ? Pictures::icon(QStringLiteral("SB_BookmarksFolder")) : QIcon();
    return own.isNull() ? Artwork::folder() : own;
}

void Sidebar::showEvent(QShowEvent*)
{
    if (m_stale)
        fill();
}

void Sidebar::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const Colors& c = Theme::c();
    if (grey())
    {
        const int shade = c.dark ? -60 : 0;
        Paint::vgradient(
            p, rect(), QColor(104 + shade, 105 + shade, 110 + shade), QColor(113 + shade, 114 + shade, 117 + shade));
        p.fillRect(QRect(width() - 1, 0, 1, height()), QColor(255, 255, 255, c.dark ? 25 : 90));
        return;
    }
    p.fillRect(rect(), Theme::isActive(this) ? c.sideBg : c.sideBgInactive);
    p.fillRect(QRect(width() - 1, 0, 1, height()), c.sideBorder);
}

void Sidebar::fill()
{
    m_stale = false;
    QPalette pal = m_tree->palette();
    pal.setColor(QPalette::Base, Qt::transparent);
    pal.setColor(QPalette::Text, Theme::c().sideText);
    m_tree->setPalette(pal);
    m_tree->setFont(Theme::font(grey() ? 13 : 12));
    const QSignalBlocker quiet(m_tree);
    m_tree->clear();
    const bool large = grey();
    m_tree->setIconSize(large ? QSize(largeIcon, largeIcon) : QSize(16, 16));
    const QSize row(0, large ? largeIcon + 4 : Layout::current().sidebarRow);
    if (m_list == 1)
    {
        m_tree->setRootIsDecorated(false);
        const QList<Bookmark>& list = Library::instance().readingList();
        for (int i = 0; i < list.size(); ++i)
        {
            auto* item = new QTreeWidgetItem(m_tree, {list[i].title});
            item->setSizeHint(0, grey() ? QSize(0, articleHeight) : row);
            if (grey())
                item->setData(0, siteRole, Address::site(list[i].url));
            item->setIcon(0, grey() ? Icons::small(list[i].url) : iconOf(list[i].url));
            item->setData(0, indexRole, i);
            item->setData(0, urlRole, list[i].url);
            item->setToolTip(0, Address::display(list[i].url).toHtmlEscaped());
        }
        return;
    }
    m_tree->setRootIsDecorated(!grey());
    const QList<Bookmark>& all = Library::instance().bookmarks();
    QStringList folders = Library::instance().folders();
    folders.prepend(QString());
    for (const QString& folder : folders)
    {
        auto* top = new QTreeWidgetItem(m_tree, {!folder.isEmpty() ? folder
                                                    : grey()       ? tr("Favorites Bar")
                                                                   : tr("Favorites")});
        top->setSizeHint(0, row);
        top->setIcon(0, folder.isEmpty() && !grey() ? Artwork::star() : folderIcon());
        top->setData(0, folderRole, folder);
        for (int i = 0; i < all.size(); ++i)
        {
            if (all[i].folder != folder)
                continue;
            auto* item = new QTreeWidgetItem(top, {all[i].title});
            item->setSizeHint(0, row);
            item->setIcon(0, iconOf(all[i].url));
            item->setData(0, indexRole, i);
            item->setData(0, urlRole, all[i].url);
            item->setToolTip(0, Address::display(all[i].url).toHtmlEscaped());
        }
        top->setExpanded(!m_closed.contains(folder));
    }
}

bool Sidebar::eventFilter(QObject*, QEvent* e)
{
    // One click opens, as in the original; on a folder, it opens the folder.
    if (e->type() != QEvent::MouseButtonRelease)
        return false;
    auto* m = static_cast<QMouseEvent*>(e);
    QTreeWidgetItem* item = m_tree->itemAt(m->pos());
    if (!item || m->button() == Qt::RightButton)
        return false;
    const QUrl url = item->data(0, urlRole).toUrl();
    if (!url.isEmpty())
        emit opened(url, m->button() == Qt::MiddleButton || (m->modifiers() & Qt::ControlModifier));
    else if (m->pos().x() > (m_tree->rootIsDecorated() ? m_tree->indentation() : 0))
        item->setExpanded(!item->isExpanded());
    return false;
}

void Sidebar::showMenu(const QPoint& pos)
{
    QTreeWidgetItem* item = m_tree->itemAt(pos);
    QMenu menu;
    if (item && !item->data(0, urlRole).toUrl().isEmpty())
    {
        const QUrl url = item->data(0, urlRole).toUrl();
        const int i = item->data(0, indexRole).toInt();
        menu.addAction(tr("Open"), this, [this, url] { emit opened(url, false); });
        menu.addAction(tr("Open in New Tab"), this, [this, url] { emit opened(url, true); });
        menu.addSeparator();
        if (m_list == 1)
        {
            menu.addAction(tr("Remove Item"), this, [i] { Library::instance().removeFromReadingList(i); });
        }
        else
        {
            menu.addAction(tr("Rename…"), this, [this, i, title = item->text(0)] {
                if (const auto name =
                        prompt(window(), tr("Name of the bookmark:"), {{QString(), title, false}}, tr("OK")))
                    Library::instance().renameBookmark(i, name->first());
            });
            QMenu* to = menu.addMenu(tr("Move to"));
            to->addAction(tr("Favorites"), this, [i] { Library::instance().setFolder(i, QString()); });
            for (const QString& folder : Library::instance().folders())
                to->addAction(QString(folder).replace(QLatin1Char('&'), QStringLiteral("&&")), this,
                    [i, folder] { Library::instance().setFolder(i, folder); });
            to->addSeparator();
            to->addAction(tr("New Folder…"), this, [this, i] {
                if (const auto name =
                        prompt(window(), tr("Name of the folder:"), {{QString(), QString(), false}}, tr("OK")))
                    Library::instance().setFolder(i, name->first().trimmed());
            });
            menu.addSeparator();
            menu.addAction(tr("Delete"), this, [i] { Library::instance().removeBookmark(i); });
        }
    }
    else if (item && !item->data(0, folderRole).toString().isEmpty())
    {
        const QString folder = item->data(0, folderRole).toString();
        menu.addAction(tr("Open in New Tabs"), this, [this, folder] {
            const QList<Bookmark> all = Library::instance().bookmarks();
            for (const Bookmark& b : all)
                if (b.folder == folder)
                    emit opened(b.url, true);
        });
        menu.addAction(tr("Rename Folder…"), this, [this, folder] {
            if (const auto name = prompt(window(), tr("Name of the folder:"), {{QString(), folder, false}}, tr("OK")))
                Library::instance().renameFolder(folder, name->first().trimmed());
        });
    }
    if (!menu.isEmpty())
        menu.exec(m_tree->viewport()->mapToGlobal(pos));
}
