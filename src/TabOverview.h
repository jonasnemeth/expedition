// All tabs at once: what the versions of this view have in common, above all the way
// from the page in front to all of them, and back into one.
#pragma once

#include <QIcon>
#include <QList>
#include <QPixmap>
#include <QTransform>
#include <QVariantAnimation>
#include <QWidget>
#include <functional>

class TabOverview : public QWidget
{
    Q_OBJECT
  public:
    struct Page
    {
        QString title;
        QIcon icon;
        std::function<QPixmap()> load; // its picture, once it comes in sight
        QString address;
        QRectF tab; // where its tab is in the tab bar, seen from the view
        QPixmap picture = {};
        QPixmap fitted = {}; // as large as it's drawn, while it's in sight
    };
    explicit TabOverview(QWidget* parent = nullptr);
    void setPages(const QList<Page>& pages, int current);
    void zoomOut();
    virtual void leave();

  signals:
    void chosen(int i);
    void closeClicked(int i);
    void newTabClicked();

  protected:
    void keyPressEvent(QKeyEvent* e) override;

    virtual QRectF pageRect(int i) const = 0;
    virtual void arrange(bool fresh) = 0; // there are other pages; FRESH if it just came up
    void zoomInto(int i);
    bool zooming() const { return m_zoomed >= 0; }
    // How far down the page in front begins once it fills the view.
    virtual double fullTop(int) const { return 0; }
    double zoom() const; // 0: one page fills the view, 1: all are there
    QTransform zoomed() const;
    void drawPicture(QPainter& p, int i, const QRectF& page);
    // REACH points around R, and DOWN lower.
    static void drawShadow(QPainter& p, const QRectF& r, int reach, int down, int alpha);
    // On whole pixels, where pictures stay sharp and are drawn at once.
    QRectF onPixels(const QRectF& r) const;

    QList<Page> m_pages;
    int m_current = 0;
    int m_hover = -1;

  private:
    QVariantAnimation m_zoom;
    int m_zoomed = -1;
    bool m_leaving = false;
};
