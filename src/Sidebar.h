// The sidebar: bookmarks in their folders, and the reading list.
#pragma once

#include <QUrl>
#include <QWidget>

class QTreeWidget;
class QTreeWidgetItem;

class Sidebar : public QWidget
{
    Q_OBJECT
  public:
    explicit Sidebar(QWidget* parent = nullptr);

  signals:
    void opened(const QUrl& url, bool newTab);
    void addClicked(bool toReadingList);

  protected:
    void paintEvent(QPaintEvent* e) override;
    void showEvent(QShowEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

  private:
    void makeTabs();
    void fill();
    void showMenu(const QPoint& pos);

    QWidget* m_tabs = nullptr;
    QWidget* m_foot;
    int m_list = 0; // 0: bookmarks, 1: the reading list
    QTreeWidget* m_tree;
    QStringList m_closed; // folders the user closed
    bool m_stale = true;
};
