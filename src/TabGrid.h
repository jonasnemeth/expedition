// All tabs at once as small pages in rows, the way later versions have it.
#pragma once

#include "TabOverview.h"

class TabGrid : public TabOverview
{
    Q_OBJECT
  public:
    using TabOverview::TabOverview;

  protected:
    void paintEvent(QPaintEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    QRectF pageRect(int i) const override;
    void arrange(bool) override {}

  private:
    QRectF cell(int i) const; // one more than there are pages: the plus
    QRectF closeRect(int i) const;
    int at(const QPointF& p) const;
};
