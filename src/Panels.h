// The windows beside the browser's own: downloads and history.
#pragma once

#include "AquaWindow.h"
#include "Backdrop.h"

#include <QList>
#include <QPointer>
#include <QPixmap>
#include <QUrl>
#include <QVariantAnimation>

class Download;
class QLabel;
class QScrollArea;
class QTreeWidget;
class QVBoxLayout;

// The downloads, in a bubble below their button. There's one list for all windows.
class DownloadsPanel : public QWidget
{
    Q_OBJECT
  public:
    static DownloadsPanel* instance();
    void open(QWidget* button);
    void add(Download* download);
    int running() const;
    bool isEmpty() const { return m_rows.isEmpty(); }

  signals:
    void changed();

  protected:
    void paintEvent(QPaintEvent* e) override;
    void hideEvent(QHideEvent* e) override;
    void moveEvent(QMoveEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void closeEvent(QCloseEvent* e) override;

  private:
    DownloadsPanel();
    void clearFinished();
    void remove(int row);
    void openFile(Download* download);
    void fit();
    QRectF box() const;
    // It jumps out of the button a little too large, and fades away.
    void spring();
    void showParts(bool on);
    void takeWhole();

    struct Row
    {
        QPointer<Download> download;
        QPointer<QWidget> widget;
    };
    QList<Row> m_rows;
    QVBoxLayout* m_list;
    QLabel* m_empty;
    QScrollArea* m_scroll;
    QPointer<QWidget> m_button;
    QWidget* m_head;
    QVariantAnimation m_spring, m_fade;
    Backdrop m_behind;
    QPixmap m_whole; // what's drawn while it springs or fades
    int m_arrow = 0; // where it points, from the left
    int m_point = 0; // the same on the screen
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
