#include "BrowserWindow.h"

#include "Address.h"
#include "AddressField.h"
#include "AquaApp.h"
#include "AquaFileDialog.h"
#include "AquaTheme.h"
#include "AquaWidgets.h"
#include "Artwork.h"
#include "Blocker.h"
#include "FirstBookmarks.h"
#include "Icons.h"
#include "Layout.h"
#include "Library.h"
#include "Panels.h"
#include "Preferences.h"
#include "Prompt.h"
#include "Settings.h"
#include "Sidebar.h"
#include "Slide.h"
#include "StartPage.h"
#include "Strips.h"
#include "TabOverview.h"
#include "WebEngine.h"

#include <QApplication>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QPrintDialog>
#include <QPrinter>
#include <QSpacerItem>
#include <QSplitter>
#include <QStackedWidget>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

using namespace Aqua;

static constexpr int closedTabsKept = 20;
static constexpr int historyMenuLength = 15;
// Pages go on moving for a moment after they have loaded.
static constexpr int thumbnailDelayMs = 1500;
static constexpr double zoomSteps[] = {0.5, 0.67, 0.75, 0.85, 1, 1.15, 1.25, 1.5, 1.75, 2, 2.5, 3};

static QList<BrowserWindow*> s_windows; // the one used last comes last

static QJsonArray s_lastSession;
static constexpr int sessionDelayMs = 5000;

static QString menuText(const QString& title)
{
    QString t = title.simplified();
    if (t.size() > 60)
        t = t.left(59) + QChar(0x2026);
    return t.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

const QList<BrowserWindow*>& BrowserWindow::all()
{
    return s_windows;
}

BrowserWindow* BrowserWindow::active()
{
    for (auto it = s_windows.crbegin(); it != s_windows.crend(); ++it)
        if (!(*it)->isPrivate())
            return *it;
    return nullptr;
}

BrowserWindow::BrowserWindow(WebEngine* engine, bool isPrivate) : m_engine(engine), m_private(isPrivate)
{
    setAttribute(Qt::WA_DeleteOnClose);
    s_windows << this;
    buildToolbar();

    auto* body = new QWidget;
    auto* v = new QVBoxLayout(body);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    m_bookmarks = new BookmarkStrip;
    m_tabStrip = new TabStrip;
    m_find = new FindStrip;
    Slide::bar(m_find, false, m_find->sizeHint().height(), true);
    m_pages = new QStackedWidget;
    m_start = new StartPage;
    m_pages->addWidget(m_start);
    m_overview = new TabOverview;
    m_pages->addWidget(m_overview);
    m_sidebar = new Sidebar;
    auto* beside = new QWidget;
    auto* w = new QVBoxLayout(beside);
    w->setContentsMargins(0, 0, 0, 0);
    w->setSpacing(0);
    w->addWidget(m_find);
    w->addWidget(m_pages, 1);
    auto* split = new QSplitter;
    split->setHandleWidth(1);
    split->setChildrenCollapsible(false);
    m_drawer = new Drawer(m_sidebar);
    split->addWidget(m_drawer);
    split->addWidget(beside);
    split->setStretchFactor(1, 1);
    split->setSizes({Settings::number("SidebarWidth"), 1000});
    connect(split, &QSplitter::splitterMoved, this,
        [split] { Settings::instance().set("SidebarWidth", split->sizes().first()); });
    v->addWidget(m_bookmarks);
    v->addWidget(m_tabStrip);
    v->addWidget(split, 1);
    setCentralWidget(body);
    m_corner = new CornerPlus(titleBar());
    connect(m_corner, &CornerPlus::clicked, this, [this] { openTab(); });
    titleBar()->installEventFilter(this);

    m_hover = new QLabel(m_pages);
    m_hover->setTextFormat(Qt::PlainText); // it shows what a page says
    m_hover->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_hover->setAutoFillBackground(true);
    m_hover->setContentsMargins(6, 2, 6, 3);
    m_hover->hide();
    m_pages->installEventFilter(this);
    titleBar()->toolbar()->installEventFilter(this);

    connect(m_bookmarks, &BookmarkStrip::opened, this,
        [this](const QUrl& url, bool newTab) { newTab ? void(openTab(url, true)) : go(url); });
    connect(m_bookmarks, &BookmarkStrip::sidebarClicked, this,
        [] { Settings::instance().set("Sidebar", !Settings::on("Sidebar")); });
    connect(m_sidebar, &Sidebar::opened, this,
        [this](const QUrl& url, bool newTab) { newTab ? void(openTab(url, true)) : go(url); });
    connect(m_overview, &TabOverview::chosen, this, &BrowserWindow::select);
    connect(m_overview, &TabOverview::newTabClicked, this, [this] { openTab(); });
    connect(m_overview, &TabOverview::closeClicked, this, [this](int i) {
        const bool last = m_tabs.size() == 1;
        closeTab(i);
        if (!last)
            showOverview(false);
    });
    connect(m_bookmarks, &BookmarkStrip::sitesClicked, this, &BrowserWindow::showStart);
    connect(m_start, &StartPage::opened, this,
        [this](const QUrl& url, bool newTab) { newTab ? void(openTab(url, true)) : go(url); });
    connect(m_tabStrip, &TabStrip::chosen, this, &BrowserWindow::select);
    connect(m_tabStrip, &TabStrip::closeClicked, this, &BrowserWindow::closeTab);
    connect(m_tabStrip, &TabStrip::newTabClicked, this, [this] { openTab(); });
    connect(m_tabStrip, &TabStrip::reloadClicked, this, [this](int i) { m_tabs[i]->reload(false); });
    connect(m_tabStrip, &TabStrip::closeOthersClicked, this, [this](int keep) {
        WebTab* kept = m_tabs[keep];
        for (int i = m_tabs.size() - 1; i >= 0; --i)
            if (m_tabs[i] != kept)
                closeTab(i);
    });
    connect(m_tabStrip, &TabStrip::moved, this, [this](int from, int to) {
        m_tabs.move(from, to);
        m_current = to; // only the tab in front can be dragged
    });
    connect(m_find, &FindStrip::find, this, [this](const QString& text, bool backwards) {
        if (current())
            current()->find(text, backwards);
    });
    connect(m_find, &FindStrip::closed, this, [this] {
        Slide::bar(m_find, false, m_find->sizeHint().height(), false);
        if (current())
        {
            current()->find(QString(), false);
            current()->widget()->setFocus();
        }
    });

    buildMenus();
    arrangeToolbar();
    updateBars();
    connect(&Theme::instance(), &Theme::designChanged, this, &BrowserWindow::arrangeToolbar);
    connect(&Settings::instance(), &Settings::changed, this, &BrowserWindow::updateBars);
    restoreFrame(QStringLiteral("browser"), QSize(1080, 720));
}

BrowserWindow::~BrowserWindow()
{
    s_windows.removeOne(this);
    qDeleteAll(m_tabs);
}

void BrowserWindow::buildToolbar()
{
    m_steps = new Segmented(Segmented::Momentary);
    m_steps->addSegment(Artwork::back(), 27);
    m_steps->addSegment(Artwork::forward(), 27);
    m_steps->setSegmentToolTip(0, tr("Show the previous page"));
    m_steps->setSegmentToolTip(1, tr("Show the next page"));
    connect(m_steps, &Segmented::clicked, this, [this](int i) {
        if (current())
            i == 0 ? back() : current()->forward();
    });
    m_newTab = new Segmented(Segmented::Momentary);
    m_newTab->addSegment(Artwork::add(), 27);
    m_newTab->setSegmentToolTip(0, tr("Open a new tab"));
    connect(m_newTab, &Segmented::clicked, this, [this] { openTab(); });
    m_sites = new Segmented(Segmented::Momentary);
    m_sites->addSegment(Artwork::sites(), 27);
    m_sites->setSegmentToolTip(0, tr("Show Top Sites"));
    connect(m_sites, &Segmented::clicked, this, &BrowserWindow::showStart);
    m_sidebarButton = new Segmented(Segmented::Momentary);
    m_sidebarButton->addSegment(Artwork::sidebar(), 29);
    m_sidebarButton->setSegmentToolTip(0, tr("Show or hide the sidebar"));
    connect(m_sidebarButton, &Segmented::clicked, this,
        [] { Settings::instance().set("Sidebar", !Settings::on("Sidebar")); });
    m_overviewButton = new Segmented(Segmented::Momentary);
    m_overviewButton->addSegment(Artwork::overview(), 29);
    m_overviewButton->setSegmentToolTip(0, tr("Show all tabs"));
    connect(m_overviewButton, &Segmented::clicked, this,
        [this] { m_pages->currentWidget() == m_overview ? m_overview->leave() : showOverview(); });
    m_share = new Segmented(Segmented::Momentary);
    m_share->addSegment(Artwork::share(), 27);
    m_share->setSegmentToolTip(0, tr("Share this page"));
    auto* shareMenu = new QMenu(this);
    shareMenu->addAction(tr("Add to Reading List"), this, &BrowserWindow::addToReadingList);
    shareMenu->addAction(tr("Add Bookmark…"), this, &BrowserWindow::addBookmark);
    shareMenu->addSeparator();
    shareMenu->addAction(tr("Email This Page"), this, &BrowserWindow::emailPage);
    shareMenu->addAction(tr("Copy Link"), this, [this] {
        if (!Address::display(current()->url()).isEmpty())
            QApplication::clipboard()->setText(current()->url().toString(QUrl::FullyEncoded));
    });
    m_share->setSegmentMenu(0, shareMenu);
    m_address = new AddressField(m_private);
    m_downloads = new Segmented(Segmented::Momentary);
    m_downloads->addSegment(Artwork::downloads(), 27);
    m_downloads->setSegmentToolTip(0, tr("Show downloads"));
    connect(m_downloads, &Segmented::clicked, this, [] {
        DownloadsPanel::instance()->show();
        DownloadsPanel::instance()->raise();
        DownloadsPanel::instance()->activateWindow();
    });
    // There only while there's something in the list.
    auto showRunning = [this] {
        m_downloads->setTint(DownloadsPanel::instance()->running() > 0 ? QColor(26, 127, 239) : QColor());
        m_downloads->setVisible(!DownloadsPanel::instance()->isEmpty());
        QTimer::singleShot(0, this, &BrowserWindow::placeAddress);
    };
    connect(DownloadsPanel::instance(), &DownloadsPanel::changed, this, showRunning);
    showRunning();

    connect(m_address, &AddressField::entered, this, &BrowserWindow::enter);
    connect(m_address, &AddressField::chosen, this, &BrowserWindow::go);
    connect(m_address, &AddressField::reloadClicked, this, [this] { current()->reload(false); });
    connect(m_address, &AddressField::stopClicked, this, [this] { current()->stop(); });
    connect(m_address, &AddressField::left, this, [this] { current()->widget()->setFocus(); });
}

// Puts the toolbar's parts where the version in use has them (Layout).
void BrowserWindow::arrangeToolbar()
{
    const Layout& layout = Layout::current();
    QHBoxLayout* bar = titleBar()->toolbarLayout();
    while (QLayoutItem* item = bar->takeAt(0))
        delete item; // the place only, the part itself stays
    m_before = m_after = nullptr;
    const QHash<int, QWidget*> parts = {{Layout::Steps, m_steps}, {Layout::Share, m_share}, {Layout::NewTab, m_newTab},
        {Layout::Address, m_address}, {Layout::Downloads, m_downloads}, {Layout::Sites, m_sites},
        {Layout::SidebarButton, m_sidebarButton}, {Layout::Overview, m_overviewButton}};
    for (QWidget* part : parts)
    {
        part->setParent(titleBar()->toolbar());
        part->setVisible(false);
    }
    bar->setSpacing(7);
    for (const Layout::Part p : layout.toolbar)
    {
        if (p == Layout::Space)
        {
            QSpacerItem*& space = m_before ? m_after : m_before;
            space = new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum);
            bar->addItem(space);
            continue;
        }
        QWidget* part = parts.value(p);
        bar->addWidget(part, p == Layout::Address && !layout.addressShare ? 1 : 0);
        part->setVisible(p != Layout::Downloads || !DownloadsPanel::instance()->isEmpty());
    }
    if (layout.cornerPlus)
        bar->addSpacing(m_corner->width() - 6);
    m_address->setMinimumWidth(120);
    m_address->setMaximumWidth(QWIDGETSIZE_MAX);
    titleBar()->toolbar()->setMinimumHeight(0);
    titleBar()->setCompact(layout.oneRow);
    titleBar()->setToolbarVisible(true);
    m_address->reset();
    updateBars();
    placeAddress();
}

// The middle of the field is the middle of the window, whatever stands beside it.
void BrowserWindow::placeAddress()
{
    const Layout& layout = Layout::current();
    m_corner->move(titleBar()->width() - m_corner->width(), titleBar()->height() - m_corner->height());
    if (!layout.addressShare || !m_before)
        return;
    QHBoxLayout* bar = titleBar()->toolbarLayout();
    const int whole = titleBar()->width();
    const int offset = titleBar()->toolbar()->x() + bar->contentsMargins().left();
    int left = 0, right = 0;
    bool passed = false;
    for (int i = 0; i < bar->count(); ++i)
    {
        QLayoutItem* item = bar->itemAt(i);
        if (item->widget() == m_address)
        {
            passed = true;
        }
        else if (item != m_before && item != m_after &&
                 (!item->widget() || item->widget()->isVisibleTo(titleBar()->toolbar())))
        {
            (passed ? right : left) += item->sizeHint().width() + bar->spacing();
        }
    }
    const int room = whole - 2 * qMax(offset + left, right + bar->contentsMargins().right()) - 4 * bar->spacing();
    const int width = qBound(120, int(whole * layout.addressShare), qMax(120, room));
    m_address->setFixedWidth(width);
    m_before->changeSize(
        qMax(0, (whole - width) / 2 - offset - left - bar->spacing()), 0, QSizePolicy::Fixed, QSizePolicy::Minimum);
    bar->invalidate();
}

void BrowserWindow::buildMenus()
{
    auto keys = [](const char* s) { return QKeySequence(QString::fromLatin1(s)); };
    const QString name = QApplication::applicationDisplayName();
    addAppMenu(menuBar(), this,
        {name, QApplication::applicationVersion(), m_engine->name(), QApplication::windowIcon(),
            [this] { Preferences::open(m_engine, current()->url()); }});

    QMenu* file = menuBar()->addMenu(tr("File"));
    auto newWindow = [engine = m_engine](bool isPrivate) {
        auto* w = new BrowserWindow(engine, isPrivate);
        w->openTab();
        w->show();
    };
    file->addAction(tr("New Window"), keys("Ctrl+N"), this, [newWindow] { newWindow(false); });
    file->addAction(tr("New Private Window"), keys("Ctrl+Shift+N"), this, [newWindow] { newWindow(true); });
    file->addAction(tr("New Tab"), keys("Ctrl+T"), this, [this] { openTab(); });
    file->addAction(tr("Open File…"), keys("Ctrl+O"), this, &BrowserWindow::openFile);
    file->addAction(tr("Open Location…"), keys("Ctrl+L"), this, [this] { m_address->edit(); });
    file->addSeparator();
    file->addAction(tr("Close Window"), keys("Ctrl+Shift+W"), this, &QWidget::close);
    file->addAction(tr("Close Tab"), keys("Ctrl+W"), this, [this] { closeTab(m_current); });
    file->addSeparator();
    file->addAction(tr("Export as PDF…"), this, &BrowserWindow::exportPdf);
    file->addAction(tr("Print…"), keys("Ctrl+P"), this, &BrowserWindow::print);

    QMenu* editing = menuBar()->addMenu(tr("Edit"));
    editing->addAction(tr("Undo"), keys("Ctrl+Z"), this, [this] { edit(WebTab::Undo); });
    editing->addAction(tr("Redo"), keys("Ctrl+Shift+Z"), this, [this] { edit(WebTab::Redo); });
    editing->addSeparator();
    editing->addAction(tr("Cut"), keys("Ctrl+X"), this, [this] { edit(WebTab::Cut); });
    editing->addAction(tr("Copy"), keys("Ctrl+C"), this, [this] { edit(WebTab::Copy); });
    editing->addAction(tr("Paste"), keys("Ctrl+V"), this, [this] { edit(WebTab::Paste); });
    editing->addAction(tr("Select All"), keys("Ctrl+A"), this, [this] { edit(WebTab::SelectAll); });
    editing->addSeparator();
    editing->addAction(tr("Find…"), keys("Ctrl+F"), this, [this] { m_find->open(); });
    editing->addAction(tr("Find Next"), keys("Ctrl+G"), this, [this] { current()->find(m_find->text(), false); });
    editing->addAction(
        tr("Find Previous"), keys("Ctrl+Shift+G"), this, [this] { current()->find(m_find->text(), true); });

    QMenu* view = menuBar()->addMenu(tr("View"));
    auto flip = [](const char* key) { Settings::instance().set(key, !Settings::on(key)); };
    QAction* bookmarksBar =
        view->addAction(tr("Hide Bookmarks Bar"), keys("Ctrl+Shift+B"), this, [flip] { flip("BookmarksBar"); });
    QAction* sidebar = view->addAction(tr("Show Sidebar"), keys("Ctrl+Shift+L"), this, [flip] { flip("Sidebar"); });
    QAction* tabBar =
        view->addAction(tr("Show Tab Bar"), keys("Ctrl+Shift+T"), this, [flip] { flip("AlwaysShowTabs"); });
    // Named for what they do next. The top bar reads the names before the menu opens.
    auto rename = [bookmarksBar, tabBar, sidebar] {
        sidebar->setText(Settings::on("Sidebar") ? tr("Hide Sidebar") : tr("Show Sidebar"));
        bookmarksBar->setText(Settings::on("BookmarksBar") ? tr("Hide Bookmarks Bar") : tr("Show Bookmarks Bar"));
        tabBar->setText(Settings::on("AlwaysShowTabs") ? tr("Hide Tab Bar") : tr("Show Tab Bar"));
    };
    connect(&Settings::instance(), &Settings::changed, bookmarksBar, rename);
    rename();
    view->addSeparator();
    view->addAction(tr("Show All Tabs"), keys("Ctrl+Shift+\\"), this,
        [this] { m_pages->currentWidget() == m_overview ? m_overview->leave() : showOverview(); });
    view->addSeparator();
    view->addAction(tr("Stop"), keys("Ctrl+."), this, [this] { current()->stop(); });
    view->addAction(tr("Reload Page"), keys("Ctrl+R"), this, [this] { current()->reload(false); });
    if (m_engine->canBlock())
    {
        m_unblocked =
            view->addAction(tr("Reload Without Content Blockers"), this, [this] { current()->reloadUnblocked(); });
        m_block = view->addAction(tr("Block Content on This Website"));
        m_block->setCheckable(true);
        connect(m_block, &QAction::triggered, this, [this](bool on) {
            Blocker::allowOn(current()->url(), !on);
            current()->reload(false);
        });
        connect(&Settings::instance(), &Settings::changed, m_block, [this] { updateBlocking(); });
    }
    view->addSeparator();
    view->addAction(
        tr("Actual Size"), keys("Ctrl+0"), this, [this] { current()->setZoom(Settings::number("PageZoom") / 100.0); });
    QAction* larger = view->addAction(tr("Zoom In"), this, [this] { zoomBy(1); });
    larger->setShortcuts({keys("Ctrl++"), keys("Ctrl+=")});
    view->addAction(tr("Zoom Out"), keys("Ctrl+-"), this, [this] { zoomBy(-1); });
    view->addSeparator();
    view->addAction(tr("Downloads"), keys("Ctrl+Alt+L"), this, [this] { emit m_downloads->clicked(0); });
    view->addSeparator();
    QAction* full = view->addAction(tr("Enter Full Screen"), keys("Ctrl+Meta+F"), this,
        [this] { isFullScreen() ? showNormal() : showFullScreen(); });
    full->setShortcuts({keys("Ctrl+Meta+F"), keys("F11")});
    connect(titleBar(), &TitleBar::fullscreenClicked, full, &QAction::trigger, Qt::AutoConnection);

    QMenu* history = menuBar()->addMenu(tr("History"));
    m_back = history->addAction(tr("Back"), keys("Ctrl+["), this, &BrowserWindow::back);
    m_forward = history->addAction(tr("Forward"), keys("Ctrl+]"), this, [this] { current()->forward(); });
    history->addAction(tr("Home"), keys("Ctrl+Shift+H"), this, [this] {
        const QString home = Settings::text("Homepage");
        home.isEmpty() ? Preferences::open(m_engine, current()->url()) : enter(home);
    });
    history->addAction(tr("Show Top Sites"), keys("Ctrl+Alt+1"), this, &BrowserWindow::showStart);
    m_reopen = history->addAction(tr("Reopen Last Closed Tab"), keys("Ctrl+Shift+R"), this, [this] {
        if (m_closed.isEmpty())
            return;
        const Closed c = m_closed.takeLast();
        m_reopen->setEnabled(!m_closed.isEmpty());
        openTab(c.url);
    });
    m_reopen->setEnabled(false);
    QAction* last =
        history->addAction(tr("Reopen All Windows from Last Session"), this, [this] { reopenSession(m_engine); });
    last->setEnabled(!s_lastSession.isEmpty());
    history->addAction(tr("Show All History"), keys("Ctrl+Y"), this, [this] {
        HistoryWindow* w = HistoryWindow::instance();
        // One window for all browsers: whichever asked last gets the pages.
        disconnect(w, &HistoryWindow::opened, nullptr, nullptr);
        connect(w, &HistoryWindow::opened, this, [this](const QUrl& url) {
            openTab(url);
            raise();
            activateWindow();
        });
        w->show();
        w->raise();
        w->activateWindow();
    });
    history->addSeparator();
    connect(history, &QMenu::aboutToShow, this, [this, history] { showHistoryMenu(history); });
    showHistoryMenu(history);

    QMenu* bookmarks = menuBar()->addMenu(tr("Bookmarks"));
    bookmarks->addAction(tr("Add Bookmark…"), keys("Ctrl+D"), this, &BrowserWindow::addBookmark);
    bookmarks->addAction(tr("Add to Reading List"), keys("Ctrl+Shift+D"), this, &BrowserWindow::addToReadingList);
    bookmarks->addAction(tr("Add the Standard Bookmarks"), this, &FirstBookmarks::addMissing);
    bookmarks->addSeparator();
    connect(&Library::instance(), &Library::bookmarksChanged, bookmarks,
        [this, bookmarks] { showBookmarksMenu(bookmarks); });
    showBookmarksMenu(bookmarks);

    m_develop = menuBar()->addMenu(tr("Develop"));
    m_develop->addAction(tr("View Source"), keys("Ctrl+Alt+U"), this, [this] { current()->viewSource(); });
    m_develop->addAction(tr("Reload Page from Origin"), keys("Ctrl+Alt+R"), this, [this] { current()->reload(true); });
    m_develop->addSeparator();
    QAction* script = m_develop->addAction(tr("Disable JavaScript"), this, [flip] { flip("JavaScript"); });
    script->setCheckable(true);
    auto applyDevelop = [this, script] {
        script->setChecked(!Settings::on("JavaScript"));
        m_develop->menuAction()->setVisible(Settings::on("ShowDevelop"));
        m_develop->setEnabled(Settings::on("ShowDevelop"));
    };
    connect(&Settings::instance(), &Settings::changed, m_develop, applyDevelop);
    applyDevelop();

    QMenu* window = addWindowMenu(menuBar(), this);
    window->addSeparator();
    QAction* next = window->addAction(tr("Show Next Tab"), this, [this] { step(1); });
    next->setShortcuts({keys("Ctrl+Tab"), keys("Ctrl+Shift+]"), keys("Ctrl+PgDown")});
    QAction* previous = window->addAction(tr("Show Previous Tab"), this, [this] { step(-1); });
    previous->setShortcuts({keys("Ctrl+Shift+Tab"), keys("Ctrl+Shift+["), keys("Ctrl+PgUp")});
    for (int i = 1; i <= 9; ++i)
    {
        auto* jump = new QAction(this);
        jump->setShortcut(QKeySequence(QStringLiteral("Ctrl+%1").arg(i)));
        jump->setEnabled(Settings::on("NumberKeys"));
        connect(
            &Settings::instance(), &Settings::changed, jump, [jump] { jump->setEnabled(Settings::on("NumberKeys")); });
        connect(jump, &QAction::triggered, this, [this, i] { select(i == 9 ? m_tabs.size() - 1 : i - 1); });
        addAction(jump);
    }

    // Qt WebEngine leaves Escape to us. Only on while a page fills the screen,
    // as pages need the key themselves.
    m_leaveFullScreen = new QAction(this);
    m_leaveFullScreen->setShortcut(Qt::Key_Escape);
    m_leaveFullScreen->setEnabled(false);
    connect(m_leaveFullScreen, &QAction::triggered, this, [this] { current()->leaveFullScreen(); });
    addAction(m_leaveFullScreen);

    addHelpMenu(menuBar(), name,
        tr("<h3>%1</h3><p>Type an address or a few words into the field at the top. Words become a search.</p>"
           "<p><b>Tabs:</b> drag one to move it, click it with the middle button to close it. Click a link with the "
           "middle button to open it in a tab behind.</p>"
           "<p><b>Bookmarks:</b> The Share button or ⌘D adds the page. Drag them to sort, right-click one to rename or "
           "delete it. View > Hide Bookmarks Bar takes the bar away.</p>"
           "<p><b>Private windows</b> keep no history. Their cookies are gone once the last private tab is closed.</p>")
            .arg(name));
    publishMenus();
}

static void clearEntries(QMenu* menu)
{
    for (QAction* a : menu->actions())
        if (a->property("entry").toBool())
        {
            menu->removeAction(a);
            a->deleteLater();
        }
}

void BrowserWindow::showHistoryMenu(QMenu* menu)
{
    clearEntries(menu);
    const QList<Visit>& visits = Library::instance().history();
    for (int i = 0; i < qMin(historyMenuLength, int(visits.size())); ++i)
    {
        const Visit& v = visits[i];
        QAction* a = menu->addAction(
            menuText(v.title.isEmpty() ? Address::display(v.url) : v.title), this, [this, url = v.url] { go(url); });
        a->setProperty("entry", true);
    }
}

void BrowserWindow::showBookmarksMenu(QMenu* menu)
{
    clearEntries(menu);
    auto add = [this](QMenu* to, const Bookmark& b) {
        QAction* a = to->addAction(menuText(b.title), this, [this, url = b.url] { go(url); });
        a->setProperty("entry", true);
    };
    const QList<Bookmark>& all = Library::instance().bookmarks();
    for (const Bookmark& b : all)
        if (b.folder.isEmpty())
            add(menu, b);
    for (const QString& folder : Library::instance().folders())
    {
        QMenu* sub = menu->addMenu(menuText(folder));
        sub->menuAction()->setProperty("entry", true);
        for (const Bookmark& b : all)
            if (b.folder == folder)
                add(sub, b);
    }
}

WebTab* BrowserWindow::current() const
{
    return m_tabs.value(m_current);
}
int BrowserWindow::indexOf(const WebTab* tab) const
{
    return m_tabs.indexOf(const_cast<WebTab*>(tab));
}

WebTab* BrowserWindow::openTab(const QUrl& url, bool behind)
{
    const QString opensWith = Settings::text(m_tabs.isEmpty() ? "NewWindows" : "NewTabs");
    QUrl target = url;
    if (target.isEmpty() && opensWith == QLatin1String("home"))
        target = Address::fromInput(Settings::text("Homepage"), Address::searchEngines().first());
    else if (target.isEmpty() && opensWith == QLatin1String("same") && (current() || active()))
        target = (current() ? current() : active()->current())->url();
    WebTab* tab = m_engine->createTab(m_private, nullptr);
    if (target.isEmpty() && opensWith != QLatin1String("empty"))
        m_atStart.insert(tab);
    adopt(tab, behind);
    // A tab is empty until something is loaded. Loading an empty page instead
    // would leave it in the tab's history, for Back to go to.
    if (!target.isEmpty())
        tab->load(target);
    if (!behind)
    {
        m_address->reset();
        if (target.isEmpty())
            m_address->edit();
        else
            tab->widget()->setFocus();
    }
    return tab;
}

void BrowserWindow::adopt(WebTab* tab, bool behind)
{
    const int i = m_current + 1 <= m_tabs.size() ? m_current + 1 : m_tabs.size();
    m_tabs.insert(i, tab);
    m_pages->addWidget(tab->widget());
    m_tabStrip->insertTab(i, tr("Untitled"));

    auto retitle = [this, tab] {
        const int at = indexOf(tab);
        if (at < 0)
            return;
        QString title = tab->title();
        const bool start = m_atStart.contains(tab);
        if (start)
            title = Layout::current().start == Layout::Favorites ? tr("Favorites") : tr("Top Sites");
        else if (title.isEmpty() || title == QLatin1String("about:blank"))
            title = tr("Untitled");
        m_tabStrip->setTab(at, title, start ? QIcon() : tab->icon());
        if (tab == current())
        {
            setTitle(m_private ? tr("%1 (Private)").arg(title) : title);
            m_address->setIcon(tab->icon());
        }
    };
    connect(tab, &WebTab::titleChanged, this, [this, tab, retitle] {
        retitle();
        if (!m_private && !tab->loading())
            Library::instance().retitleVisit(tab->url(), tab->title());
    });
    connect(tab, &WebTab::iconChanged, this, [this, tab, retitle] {
        retitle();
        if (!m_private && !tab->loading())
            Icons::keep(tab->url(), tab->icon());
    });
    connect(tab, &WebTab::urlChanged, this, [this, tab] {
        if (tab == current())
            updateNavigation();
    });
    connect(tab, &WebTab::loadingChanged, this, [this, tab] {
        if (!tab->loading() && !m_private && !tab->showsNotice())
        {
            Library::instance().addVisit(tab->url(), tab->title());
            Icons::keep(tab->url(), tab->icon());
            if (Icons::wantsLarge(tab->url()))
                tab->findLargeIcon([url = tab->url()](const QUrl& icon) { Icons::fetchLarge(url, icon); });
            rememberSession();
            QTimer::singleShot(thumbnailDelayMs, tab, [this, tab, url = tab->url()] {
                const bool web = url.scheme().startsWith(QLatin1String("http"));
                if (web && tab == current() && !m_atStart.contains(tab) && !tab->loading() && tab->url() == url &&
                    !isMinimized() && Thumbnails::wanted(url))
                    Thumbnails::save(url, tab->picture());
            });
        }
        if (tab == current())
            updateNavigation();
    });
    connect(tab, &WebTab::progressChanged, this, [this, tab] {
        if (tab == current())
            m_address->setProgress(tab->loading(), tab->progress());
    });
    connect(tab, &WebTab::linkHovered, this, [this, tab](const QString& address) {
        if (tab == current())
            showHover(address);
    });
    connect(tab, &WebTab::found, m_find, &FindStrip::setFound);
    connect(tab, &WebTab::fullScreenRequested, this, [this, tab](bool on) {
        if (tab == current())
            setPageFullScreen(on);
    });
    // Queued: the page is still in the middle of its own code.
    connect(tab, &WebTab::closeRequested, this, [this, tab] { closeTab(indexOf(tab)); }, Qt::QueuedConnection);
    connect(tab, &WebTab::printRequested, this, [this, tab] {
        if (tab == current())
            print();
    }, Qt::QueuedConnection);
    connect(tab, &WebTab::tabOpened, this, [this](WebTab* opened, bool isBehind, bool ownWindow) {
        if (!ownWindow)
        {
            adopt(opened, isBehind);
            return;
        }
        auto* w = new BrowserWindow(m_engine, m_private);
        w->adopt(opened, false);
        w->show();
        if (isBehind)
        {
            raise();
            activateWindow();
        }
    });

    if (behind && m_current >= 0)
        updateBars();
    else
        select(i);
}

void BrowserWindow::select(int i)
{
    if (i < 0 || i >= m_tabs.size())
        return;
    if (m_pageFullScreen && i != m_current)
        current()->leaveFullScreen();
    m_current = i;
    showCurrent();
}

void BrowserWindow::showCurrent()
{
    WebTab* tab = current();
    const bool start = m_atStart.contains(tab);
    m_pages->setCurrentWidget(start ? static_cast<QWidget*>(m_start) : tab->widget());
    m_tabStrip->setCurrent(m_current);
    showHover(QString());
    if (m_find->isVisible())
        m_find->setFound(true);
    m_address->reset();
    emit tab->titleChanged(); // the title bar, the tab and the field's icon follow
    updateNavigation();
    updateBars();
    if (!start)
        tab->widget()->setFocus();
}

void BrowserWindow::step(int by)
{
    select((m_current + by + m_tabs.size()) % m_tabs.size());
}

void BrowserWindow::closeTab(int i)
{
    if (i < 0 || i >= m_tabs.size())
        return;
    if (m_tabs.size() == 1)
    {
        close();
        return;
    }
    if (m_pageFullScreen && i == m_current)
        setPageFullScreen(false);
    WebTab* tab = m_tabs.takeAt(i);
    if (!Address::display(tab->url()).isEmpty())
    {
        m_closed << Closed{tab->url(), i};
        if (m_closed.size() > closedTabsKept)
            m_closed.removeFirst();
        m_reopen->setEnabled(true);
    }
    m_tabStrip->removeTab(i);
    m_atStart.remove(tab);
    tab->disconnect(this);
    m_pages->removeWidget(tab->widget());
    tab->deleteLater();
    if (i < m_current || m_current >= m_tabs.size())
        --m_current;
    rememberSession();
    showCurrent();
}

void BrowserWindow::back()
{
    if (m_atStart.contains(current()) && !Address::display(current()->url()).isEmpty())
    {
        m_atStart.remove(current());
        showCurrent();
    }
    else
    {
        current()->back();
    }
}

void BrowserWindow::updateNavigation()
{
    WebTab* tab = current();
    m_address->setNotice(tab->showsNotice());
    m_address->setUnproven(tab->isUnproven());
    m_address->setUrl(m_atStart.contains(tab) ? QUrl() : tab->url());
    m_address->setProgress(tab->loading(), tab->progress());
    // From the start page, back is the page it was called up over.
    const bool back = m_atStart.contains(tab) ? !Address::display(tab->url()).isEmpty() : tab->canGoBack();
    m_steps->setSegmentEnabled(0, back);
    m_steps->setSegmentEnabled(1, tab->canGoForward());
    m_back->setEnabled(back);
    m_forward->setEnabled(tab->canGoForward());
    updateBlocking();
}

void BrowserWindow::updateBlocking()
{
    if (!m_block || m_tabs.isEmpty())
        return;
    const bool page =
        Settings::on("BlockContent") && !m_atStart.contains(current()) && !current()->url().host().isEmpty();
    m_unblocked->setEnabled(page);
    m_block->setEnabled(page);
    m_block->setChecked(page && !Blocker::allowedOn(current()->url()));
}

void BrowserWindow::updateBars()
{
    // A page that takes the whole screen isn't kept waiting.
    const bool atOnce = m_pageFullScreen || m_barsWereFull;
    m_barsWereFull = m_pageFullScreen;
    Slide::bar(
        m_bookmarks, !m_pageFullScreen && Settings::on("BookmarksBar"), m_bookmarks->sizeHint().height(), atOnce);
    const bool strip = m_tabs.size() > 1 || Settings::on("AlwaysShowTabs");
    Slide::bar(m_tabStrip, !m_pageFullScreen && strip, m_tabStrip->sizeHint().height(), atOnce);
    m_corner->setVisible(Layout::current().cornerPlus && !strip);
    m_drawer->slide(!m_pageFullScreen && Settings::on("Sidebar"), Settings::number("SidebarWidth"), atOnce);
}

void BrowserWindow::showOverview(bool zoom)
{
    QList<TabOverview::Page> pages;
    for (int i = 0; i < m_tabs.size(); ++i)
    {
        WebTab* tab = m_tabs[i];
        const bool start = m_atStart.contains(tab);
        const QPixmap picture = start ? (m_pages->currentWidget() == m_start ? m_start->grab() : QPixmap())
                                      : QPixmap::fromImage(tab->picture());
        pages << TabOverview::Page{start                    ? tr("Favorites")
                                   : tab->title().isEmpty() ? tr("Untitled")
                                                            : tab->title(),
            tab->icon(), picture};
    }
    m_pages->setCurrentWidget(m_overview);
    m_overview->setPages(pages, m_current);
    if (zoom)
        m_overview->zoomOut();
    m_overview->setFocus();
}

void BrowserWindow::addToReadingList()
{
    const QUrl url = current()->url();
    if (!Address::display(url).isEmpty())
        Library::instance().addToReadingList(
            {current()->title().isEmpty() ? Address::site(url) : current()->title(), url, {}});
}

// --- The last session ---------------------------------------------------------------
// The windows' addresses are written down shortly after they change. Quitting
// closes the windows one after the other, faster than that, so what's on file at
// the end is what was open. Private windows are never written down.

static QString sessionFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/session.json");
}

void BrowserWindow::loadLastSession()
{
    QFile f(sessionFile());
    if (f.open(QIODevice::ReadOnly))
        s_lastSession = QJsonDocument::fromJson(f.readAll()).array();
}

void BrowserWindow::rememberSession()
{
    static auto* timer = [] {
        auto* t = new QTimer(qApp);
        t->setSingleShot(true);
        t->setInterval(sessionDelayMs);
        QObject::connect(t, &QTimer::timeout, t, [] {
            QJsonArray windows;
            for (const BrowserWindow* w : s_windows)
            {
                QJsonArray tabs;
                for (WebTab* tab : w->m_tabs)
                    if (!w->isPrivate() && !w->m_atStart.contains(tab) && !Address::display(tab->url()).isEmpty())
                        tabs << tab->url().toString(QUrl::FullyEncoded);
                if (!tabs.isEmpty())
                    windows << tabs;
            }
            static QJsonArray written;
            if (windows == written)
                return;
            written = windows;
            QSaveFile f(sessionFile());
            if (!f.open(QIODevice::WriteOnly))
                return;
            f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            f.write(QJsonDocument(windows).toJson(QJsonDocument::Compact));
            f.commit();
        });
        return t;
    }();
    if (!timer->isActive())
        timer->start();
}

bool BrowserWindow::reopenSession(WebEngine* engine)
{
    if (s_lastSession.isEmpty())
        return false;
    for (const QJsonValue& window : std::exchange(s_lastSession, {}))
    {
        auto* w = new BrowserWindow(engine, false);
        for (const QJsonValue& address : window.toArray())
            w->openTab(QUrl(address.toString()), !w->m_tabs.isEmpty());
        w->show();
    }
    return true;
}

// Back in the toolbar leads to the page that was there.
void BrowserWindow::showStart()
{
    m_atStart.insert(current());
    showCurrent();
}

void BrowserWindow::enter(const QString& text)
{
    go(Address::fromInput(text, Address::searchEngine(Settings::text("SearchEngine"))));
}

void BrowserWindow::go(const QUrl& url)
{
    m_address->reset();
    current()->load(url);
    if (m_atStart.remove(current()))
        showCurrent();
    current()->widget()->setFocus();
}

void BrowserWindow::edit(int what)
{
    auto* field = qobject_cast<QLineEdit*>(QApplication::focusWidget());
    if (!field)
    {
        current()->edit(WebTab::Edit(what));
        return;
    }
    switch (what)
    {
    case WebTab::Undo:
        field->undo();
        break;
    case WebTab::Redo:
        field->redo();
        break;
    case WebTab::Cut:
        field->cut();
        break;
    case WebTab::Copy:
        field->copy();
        break;
    case WebTab::Paste:
        field->paste();
        break;
    case WebTab::SelectAll:
        field->selectAll();
        break;
    }
}

void BrowserWindow::zoomBy(int steps)
{
    const double now = current()->zoom();
    int nearest = 0;
    for (int i = 0; i < int(std::size(zoomSteps)); ++i)
        if (qAbs(zoomSteps[i] - now) < qAbs(zoomSteps[nearest] - now))
            nearest = i;
    current()->setZoom(zoomSteps[qBound(0, nearest + steps, int(std::size(zoomSteps)) - 1)]);
}

void BrowserWindow::setPageFullScreen(bool on)
{
    if (on == m_pageFullScreen)
        return;
    m_pageFullScreen = on;
    m_leaveFullScreen->setEnabled(on);
    if (on)
    {
        m_wasFullScreen = isFullScreen();
        Slide::bar(m_find, false, m_find->sizeHint().height(), true);
        // Without a shell that shows the menus, they sit in the window.
        m_menusInWindow = menuBar()->isVisible();
        menuBar()->hide();
        titleBar()->hide();
        showFullScreen();
    }
    else
    {
        menuBar()->setVisible(m_menusInWindow);
        titleBar()->show();
        if (!m_wasFullScreen)
            showNormal();
    }
    updateBars();
}

void BrowserWindow::addBookmark()
{
    WebTab* tab = current();
    const QUrl url = tab->url();
    if (Address::display(url).isEmpty())
        return;
    if (Library::instance().isBookmarked(url))
    {
        alert(this, tr("This page is already in your bookmarks."), QString(), {tr("OK")}, 0);
        return;
    }
    const QString title = tab->title().isEmpty() ? Address::site(url) : tab->title();
    if (const auto name = prompt(this, tr("Name of the bookmark:"), {{QString(), title, false}}, tr("Add")))
        Library::instance().addBookmark({name->first().trimmed().isEmpty() ? title : name->first().trimmed(), url, {}});
}

void BrowserWindow::emailPage()
{
    if (Address::display(current()->url()).isEmpty())
        return;
    // Encoded by hand: a query of its own would leave the address's & and + as they are.
    auto encoded = [](const QString& s) { return QString::fromLatin1(QUrl::toPercentEncoding(s)); };
    QDesktopServices::openUrl(
        QUrl(QStringLiteral("mailto:?subject=%1&body=%2")
                 .arg(encoded(current()->title()), encoded(current()->url().toString(QUrl::FullyEncoded))),
            QUrl::StrictMode));
}

void BrowserWindow::openFile()
{
    const QString path = getOpenFileName(this, tr("Open File"), QString(),
        tr("Web pages, PDFs and pictures (*.html *.htm *.xhtml *.svg *.pdf *.txt *.png *.jpg *.jpeg *.gif *.webp);;All "
           "files (*)"));
    if (!path.isEmpty())
        go(QUrl::fromLocalFile(path));
}

void BrowserWindow::print()
{
    auto* printer = new QPrinter(QPrinter::HighResolution);
    QPrintDialog dialog(printer, this);
    if (dialog.exec() == QDialog::Accepted)
        current()->print(printer);
    else
        delete printer;
}

void BrowserWindow::exportPdf()
{
    QString name = current()->title();
    name.replace(QLatin1Char('/'), QLatin1Char('-'));
    const QString path = getSaveFileName(this, tr("Export as PDF"), name + QStringLiteral(".pdf"), tr("PDF (*.pdf)"));
    if (!path.isEmpty())
        current()->savePdf(path);
}

void BrowserWindow::showHover(const QString& address)
{
    m_hover->setVisible(!address.isEmpty());
    if (address.isEmpty())
        return;
    m_hover->setFont(Theme::font(11));
    m_hover->setText(QFontMetrics(m_hover->font()).elidedText(address, Qt::ElideMiddle, m_pages->width() * 2 / 3));
    placeHover();
}

void BrowserWindow::placeHover()
{
    m_hover->adjustSize();
    m_hover->move(0, m_pages->height() - m_hover->height());
    m_hover->raise();
}

void BrowserWindow::changeEvent(QEvent* e)
{
    if (e->type() == QEvent::ActivationChange && isActiveWindow())
    {
        s_windows.removeOne(this);
        s_windows << this;
    }
    // Leaving full screen by the window's own means has to reach the page too.
    if (e->type() == QEvent::WindowStateChange && m_pageFullScreen && !isFullScreen() && current())
        QTimer::singleShot(0, this, [this] {
            if (m_pageFullScreen && !isFullScreen())
                current()->leaveFullScreen();
        });
    Window::changeEvent(e);
}

void BrowserWindow::closeEvent(QCloseEvent* e)
{
    if (s_windows.size() == 1 && DownloadsPanel::instance()->running() > 0 &&
        alert(this, tr("Close and cancel the downloads that are running?"), QString(), {tr("Close"), tr("Cancel")},
            1) != 0)
    {
        e->ignore();
        return;
    }
    if (!isFullScreen())
        saveFrame(QStringLiteral("browser"));
    Window::closeEvent(e);
}

bool BrowserWindow::eventFilter(QObject* o, QEvent* e)
{
    if (o == titleBar() && e->type() == QEvent::Resize)
        QTimer::singleShot(0, this, &BrowserWindow::placeAddress);
    if (o == titleBar()->toolbar() && e->type() == QEvent::ContextMenu)
    {
        QMenu menu;
        menu.addAction(Settings::on("BookmarksBar") ? tr("Hide Bookmarks Bar") : tr("Show Bookmarks Bar"), this,
            [] { Settings::instance().set("BookmarksBar", !Settings::on("BookmarksBar")); });
        menu.exec(static_cast<QContextMenuEvent*>(e)->globalPos());
        return true;
    }
    if (o == m_pages && e->type() == QEvent::Resize && m_hover->isVisible())
        placeHover();
    return Window::eventFilter(o, e);
}
