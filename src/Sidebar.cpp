#include "Sidebar.h"

#include "Address.h"
#include "AquaPaint.h"
#include "AquaTheme.h"
#include "AquaWidgets.h"
#include "Artwork.h"
#include "Icons.h"
#include "Layout.h"
#include "Library.h"
#include "Prompt.h"

#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace Aqua;

static constexpr int indexRole = Qt::UserRole;
static constexpr int urlRole = Qt::UserRole + 1;
static constexpr int folderRole = Qt::UserRole + 2;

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
    const int selected = m_kind ? m_kind->selected() : 0;
    delete m_kind;
    m_kind = new Segmented(
        Segmented::SelectOne, Layout::current().blueSidebarTabs ? Segmented::SmallSquare : Segmented::Textured);
    m_kind->addSegment(Artwork::book(), 96);
    m_kind->addSegment(Artwork::glasses(), 96);
    m_kind->setSegmentToolTip(0, tr("Bookmarks"));
    m_kind->setSegmentToolTip(1, tr("Reading List"));
    m_kind->setSelected(selected);
    connect(m_kind, &Segmented::clicked, this, [this] { fill(); });
    static_cast<QVBoxLayout*>(layout())->insertWidget(0, m_kind, 0, Qt::AlignHCenter);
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
    m_tree->setFont(Theme::font(12));
    const QSignalBlocker quiet(m_tree);
    m_tree->clear();
    const QSize row(0, Layout::current().sidebarRow);
    if (m_kind->selected() == 1)
    {
        m_tree->setRootIsDecorated(false);
        const QList<Bookmark>& list = Library::instance().readingList();
        for (int i = 0; i < list.size(); ++i)
        {
            auto* item = new QTreeWidgetItem(m_tree, {list[i].title});
            item->setSizeHint(0, row);
            item->setIcon(0, Icons::small(list[i].url));
            item->setData(0, indexRole, i);
            item->setData(0, urlRole, list[i].url);
            item->setToolTip(0, Address::display(list[i].url).toHtmlEscaped());
        }
        return;
    }
    m_tree->setRootIsDecorated(true);
    const QList<Bookmark>& all = Library::instance().bookmarks();
    QStringList folders = Library::instance().folders();
    folders.prepend(QString());
    for (const QString& folder : folders)
    {
        auto* top = new QTreeWidgetItem(m_tree, {folder.isEmpty() ? tr("Favorites") : folder});
        top->setSizeHint(0, row);
        top->setIcon(0, folder.isEmpty() ? Artwork::star() : Artwork::folder());
        top->setData(0, folderRole, folder);
        for (int i = 0; i < all.size(); ++i)
        {
            if (all[i].folder != folder)
                continue;
            auto* item = new QTreeWidgetItem(top, {all[i].title});
            item->setSizeHint(0, row);
            item->setIcon(0, Icons::small(all[i].url));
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
    else if (m->pos().x() > m_tree->indentation())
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
        if (m_kind->selected() == 1)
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
