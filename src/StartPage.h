// The page of new tabs: the sites visited most, or the bookmarks, in the manner of
// the version in use (Layout::start). Drawn here, so an empty tab costs no engine.
#pragma once

#include <QHash>
#include <QList>
#include <QPixmap>
#include <QUrl>
#include <QVariantAnimation>
#include <QWidget>

// Small pictures of the pages visited, kept with the cache.
namespace Thumbnails
{
bool wanted(const QUrl& url); // none yet, or an old one
void save(const QUrl& url, const QImage& page);
QPixmap load(const QUrl& url);
void clear();
} // namespace Thumbnails

class StartPage : public QWidget
{
    Q_OBJECT
  public:
    explicit StartPage(QWidget* parent = nullptr);
    static QString title();
    // The grey that Top Sites and the row of all tabs lie on.
    static void paintGround(QPainter& p, const QRect& r);

  signals:
    void opened(const QUrl& url, bool newTab);

  protected:
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;

  private:
    struct Card
    {
        QString title;
        QUrl url;
        QPolygonF shape; // corners from the top left, clockwise
        bool icon = false;
        bool bookmark = false;
        QString folder; // stands for all of its bookmarks
    };
    void refill();
    void arrange();
    int at(const QPointF& p) const;
    void paintWall(QPainter& p);
    void paintSheet(QPainter& p);
    void paintFavorites(QPainter& p);
    void paintZoom(QPainter& p);
    void fetchIcons();
    void paintFolder(QPainter& p, const QRectF& all, const QString& folder);
    QPixmap picture(const Card& card, const QSize& size);

    QList<Card> m_cards;
    QList<QPair<QString, QPoint>> m_headings;
    QHash<QString, QPixmap> m_pictures;
    int m_hover = -1;
    int m_pressed = -1;
    bool m_stale = true;
    QVariantAnimation m_zoom; // the page that was clicked grows to fill the view
    int m_zoomed = -1;
};
