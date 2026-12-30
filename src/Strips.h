// The strips between the toolbar and the page: bookmarks, tabs, find.
#pragma once

#include "Library.h"

#include <QIcon>
#include <QList>
#include <QUrl>
#include <QVariantAnimation>
#include <QWidget>

class QPainter;
class QLabel;
class QLineEdit;

// The one gradient the bars share (Layout::seamlessBars), from its share FROM to TO.
namespace Bars
{
double share(const QWidget* bookmarkStrip);
void paint(QPainter& p, const QRectF& r, const QWidget* w, double from, double to);
} // namespace Bars

class BookmarkStrip : public QWidget
{
    Q_OBJECT
  public:
    explicit BookmarkStrip(QWidget* parent = nullptr);
    QSize sizeHint() const override { return QSize(200, 24); }

    // There is only one tab, and no tab bar with a plus of its own.
    void setSingleTab(bool single);
    QRect sidebarRect() const;

  signals:
    void opened(const QUrl& url, bool newTab);
    void sitesClicked();
    void sidebarClicked();
    void newTabClicked();

  protected:
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    bool event(QEvent* e) override;

  private:
    void arrange();
    int at(const QPoint& p) const;
    QRect moreRect() const;
    QRect tabPlusRect() const;
    QRect sitesRect() const;
    QList<Bookmark> shown() const; // then the folders, without an address
    void showMore();
    void showFolder(int i);

    QList<QRect> m_rects; // of the bookmarks that fit
    int m_hover = -1;
    int m_pressed = -1;
    bool m_moved = false;
    enum Button
    {
        NoButton,
        SidebarButton,
        SitesButton,
        PlusButton
    };
    Button buttonAt(const QPoint& p) const;
    Button m_down = NoButton;
    Button m_over = NoButton;
    bool m_single = false;
    QList<int> m_items; // the bar's bookmarks, by their place in the library
    QPoint m_pressPos;
};

class TabStrip : public QWidget
{
    Q_OBJECT
  public:
    explicit TabStrip(QWidget* parent = nullptr);
    QSize sizeHint() const override { return QSize(200, 24); }

    void insertTab(int i, const QString& title);
    void removeTab(int i);
    void setTab(int i, const QString& title, const QIcon& icon);
    QRect tabRect(int i) const;
    void setCurrent(int i);
    int count() const { return m_tabs.size(); }

  signals:
    void chosen(int i);
    void closeClicked(int i);
    void closeOthersClicked(int i);
    void reloadClicked(int i);
    void newTabClicked();
    void overviewClicked();
    void moved(int from, int to);

  protected:
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    bool event(QEvent* e) override;

  private:
    struct Tab
    {
        QString title;
        QIcon icon;
        double left = 0; // where it is right now, on its way to tabRect()
        double width = 0;
    };
    QRect shownRect(int i) const;
    void settle();
    void place(double part);
    QRect closeRect(int i) const;
    QRect plusRect() const;
    QRect overviewRect() const;
    // Tabs don't get narrower than their titles need. The ones there's no room for
    // are in a menu at the end; the one in front never is.
    int fitting() const;
    QRect moreRect() const;
    void bringIntoSight();
    void showMore();
    void paintEdges(QPainter& p, const QString& window);
    bool paintFront(QPainter& p, const QRect& r, const QString& window);
    int at(const QPoint& p) const;

    QList<Tab> m_tabs;
    int m_current = -1;
    int m_first = 0; // of those in sight
    int m_hover = -1;
    int m_closePressed = -1;
    bool m_overClose = false;
    bool m_dragging = false;
    bool m_pulled = false; // it has left its place and follows the pointer
    int m_grabbedAt = 0;
    QVariantAnimation m_settling;
    QList<QPair<double, double>> m_from;
};

class FindStrip : public QWidget
{
    Q_OBJECT
  public:
    explicit FindStrip(QWidget* parent = nullptr);
    void open();
    QString text() const;
    void setFound(bool any);
    QSize sizeHint() const override { return QSize(200, 30); }

  signals:
    void find(const QString& text, bool backwards);
    void closed();

  protected:
    void paintEvent(QPaintEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

  private:
    QLineEdit* m_edit;
    QLabel* m_result;
};

// The tab bar's plus, in the window's corner while there is no tab bar.
class CornerPlus : public QWidget
{
    Q_OBJECT
  public:
    explicit CornerPlus(QWidget* parent = nullptr);

  signals:
    void clicked();

  protected:
    void paintEvent(QPaintEvent* e) override;
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;

  private:
    bool m_down = false;
};
