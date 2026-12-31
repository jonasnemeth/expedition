// A browser window: toolbar, strips, and the pages of its tabs.
#pragma once

#include "AquaWindow.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QUrl>

class AddressField;
class BookmarkStrip;
class FindStrip;
class QAction;
class QLabel;
class QMenu;
class QStackedWidget;
class QSpacerItem;
class Drawer;
class Sidebar;
class StartPage;
class TabOverview;
class CornerPlus;
class TabStrip;
class WebEngine;
class WebTab;

namespace Aqua
{
class Segmented;
}

class BrowserWindow : public Aqua::Window
{
    Q_OBJECT
  public:
    BrowserWindow(WebEngine* engine, bool isPrivate);
    static const QList<BrowserWindow*>& all();
    // The one used last, private ones left out.
    static BrowserWindow* active();
    ~BrowserWindow() override;

    // An empty address opens what new tabs open with.
    WebTab* openTab(const QUrl& url = QUrl(), bool behind = false);
    void adopt(WebTab* tab, bool behind);
    bool isPrivate() const { return m_private; }

    // Reads what was open when the browser last quit; before the first window.
    static void loadLastSession();
    // Quits, and main() starts the browser anew with the same tabs.
    static void restart();
    static constexpr char restartKey[] = "expedition-restart";
    static bool reopenSession(WebEngine* engine);

    void draw(QPainter& p); // all that's seen of it, the page as well

  protected:
    void changeEvent(QEvent* e) override;
    void closeEvent(QCloseEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

  private:
    void buildToolbar();
    void arrangeToolbar();
    void placeAddress();
    void showOverview(bool zoom = true);
    void bringUp(QWidget* page);
    TabOverview* overview() const;
    bool overviewShown() const;
    void toggleOverview();
    void addToReadingList();
    void fillAddMenu(QMenu& menu);
    void fillShareMenu(QMenu& menu);
    static void rememberSession();
    static void writeSession();
    void showStart();
    void back();
    void buildMenus();
    void showHistoryMenu(QMenu* menu);
    void showBookmarksMenu(QMenu* menu);
    WebTab* current() const;
    int indexOf(const WebTab* tab) const;
    void select(int i);
    void step(int by);
    void closeTab(int i);
    void showCurrent();
    void updateNavigation();
    void updateBars();
    void updateBlocking();
    void enter(const QString& text);
    void go(const QUrl& url);
    void edit(int what);
    void zoomBy(int steps);
    void setPageFullScreen(bool on);
    void addBookmark();
    void emailPage();
    void openFile();
    void print();
    void exportPdf();
    void showHover(const QString& address);
    void placeHover();

    WebEngine* m_engine;
    bool m_private;
    QList<WebTab*> m_tabs;
    int m_current = -1;
    struct Closed
    {
        QUrl url;
        int at;
    };
    QList<Closed> m_closed;
    bool m_pageFullScreen = false;
    bool m_barsWereFull = false; // whether they were last put away for a full screen
    bool m_barsWereRow = false;  // or for the row of all tabs
    bool m_wasFullScreen = false;
    bool m_menusInWindow = false;

    Aqua::Segmented* m_steps;
    Aqua::Segmented* m_share;
    Aqua::Segmented* m_newTab;
    Aqua::Segmented* m_sites;
    Aqua::Segmented* m_sidebarButton;
    Aqua::Segmented* m_overviewButton;
    CornerPlus* m_corner;
    QSpacerItem* m_before = nullptr; // on both sides of the address field
    QSpacerItem* m_after = nullptr;
    Sidebar* m_sidebar;
    Drawer* m_drawer = nullptr;
    TabOverview* m_grid;
    TabOverview* m_row;
    Aqua::Segmented* m_downloads;
    AddressField* m_address;
    BookmarkStrip* m_bookmarks;
    TabStrip* m_tabStrip;
    FindStrip* m_find;
    QStackedWidget* m_pages;
    StartPage* m_start;
    QSet<WebTab*> m_atStart;         // tabs that show the start page
    QHash<WebTab*, QUrl> m_articles; // the page of a tab that the Reader could show
    QLabel* m_hover;
    QMenu* m_develop = nullptr;
    QAction* m_unblocked = nullptr;
    QAction* m_block = nullptr;
    QAction* m_back = nullptr;
    QAction* m_forward = nullptr;
    QAction* m_reopen = nullptr;
    QAction* m_leaveFullScreen = nullptr;
};
