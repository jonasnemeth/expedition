// The sidebar: bookmarks in their folders, and the reading list.
#pragma once

#include <QUrl>
#include <QWidget>

class QTreeWidget;
class QTreeWidgetItem;
namespace Aqua
{
class Segmented;
}

class Sidebar : public QWidget
{
    Q_OBJECT
  public:
    explicit Sidebar(QWidget* parent = nullptr);

  signals:
    void opened(const QUrl& url, bool newTab);

  protected:
    void paintEvent(QPaintEvent* e) override;
    void showEvent(QShowEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

  private:
    void makeTabs();
    void fill();
    void showMenu(const QPoint& pos);

    Aqua::Segmented* m_kind = nullptr;
    QTreeWidget* m_tree;
    QStringList m_closed; // folders the user closed
    bool m_stale = true;
};
