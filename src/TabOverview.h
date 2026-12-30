// All tabs at once, as small pages side by side.
#pragma once

#include <QList>
#include <QPixmap>
#include <QTransform>
#include <QVariantAnimation>
#include <QWidget>

class TabOverview : public QWidget
{
    Q_OBJECT
  public:
    struct Page
    {
        QString title;
        QIcon icon;
        QPixmap picture;
    };
    explicit TabOverview(QWidget* parent = nullptr);
    void setPages(const QList<Page>& pages, int current);
    // From the page in front to all of them, and back into it.
    void zoomOut();
    void leave();

  signals:
    void chosen(int i);
    void closeClicked(int i);
    void newTabClicked();

  protected:
    void paintEvent(QPaintEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;

  private:
    QRectF cell(int i) const; // one more than there are pages: the plus
    QRectF closeRect(int i) const;
    int at(const QPointF& p) const;
    void zoomInto(int i);
    QTransform zoomed() const;

    QList<Page> m_pages;
    int m_current = 0;
    int m_hover = -1;
    QVariantAnimation m_zoom; // 0: one page fills the view, 1: all are there
    int m_zoomed = -1;
    bool m_leaving = false;
};
