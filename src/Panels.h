// The windows beside the browser's own: downloads and history.
#pragma once

#include "AquaWindow.h"

#include <QList>
#include <QPointer>
#include <QUrl>

class Download;
class QLabel;
class QTreeWidget;
class QVBoxLayout;

class DownloadsPanel : public Aqua::Panel
{
    Q_OBJECT
  public:
    static DownloadsPanel* instance();
    void add(Download* download);
    int running() const;
    bool isEmpty() const { return m_rows.isEmpty(); }

  signals:
    void changed();

  private:
    DownloadsPanel();
    void clearFinished();
    void updateEmpty();

    struct Row
    {
        QPointer<Download> download;
        QPointer<QWidget> widget;
    };
    QList<Row> m_rows;
    QVBoxLayout* m_list;
    QLabel* m_empty;
};

class HistoryWindow : public Aqua::Window
{
    Q_OBJECT
  public:
    static HistoryWindow* instance();

  signals:
    void opened(const QUrl& url);

  private:
    HistoryWindow();
    void fill();

    QString m_filter;
    QTreeWidget* m_tree;
};
