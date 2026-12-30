// All tabs at once as large pages side by side, the way Mountain Lion and Mavericks
// have it: one is in front with its tab on top, the next ones show at the edges.
#pragma once

#include "TabOverview.h"

#include <QTimer>

class TabRow : public TabOverview
{
    Q_OBJECT
  public:
    explicit TabRow(QWidget* parent = nullptr);
    void leave() override;

  protected:
    void paintEvent(QPaintEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    QRectF pageRect(int i) const override;
    double fullTop(int i) const override { return m_pages[i].tab.height(); }
    void arrange(bool fresh) override;

  private:
    double stride() const; // from one page to the next
    int front() const;
    void glideTo(int i);
    void follow(double pages, quint64 when); // the fingers, or the mouse that pulls
    void settle(quint64 when, double carry); // on a page, once they let go
    void click(const QPointF& p);
    struct Place
    {
        QRectF page;
        QRectF hat; // its tab, which was in the tab bar before
    };
    Place place(int i) const;
    QRectF closeRect(int i) const;
    QRectF dotRect(int i) const;
    void paintPage(QPainter& p, int i);
    void paintDots(QPainter& p);
    void hoverAt(const QPointF& p);

    double m_at = 0; // the page in the middle; in between while it moves
    int m_goal = 0;
    struct Step
    {
        quint64 when;
        double pages;
    };
    QList<Step> m_steps; // the last ones on the way
    int m_notches = 0;
    bool m_closePressed = false;
    enum Hold
    {
        Free,
        Pressed, // a click so far
        Pulled
    };
    Hold m_hold = Free;
    QPointF m_heldAt;
    QVariantAnimation m_glide;
    QTimer m_rest;
};
