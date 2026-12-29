// All tabs at once, as small pages side by side.
#pragma once

#include <QList>
#include <QPixmap>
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

  signals:
    void chosen(int i);
    void closeClicked(int i);
    void newTabClicked();
    void left();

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

    QList<Page> m_pages;
    int m_current = 0;
    int m_hover = -1;
};
