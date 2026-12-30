// A WebKitGTK view as a Qt widget.
//
// The GTK view lives in a window of its own. On Wayland that becomes a part of the
// Qt window (DirectSurface); elsewhere it's never on screen, and what it draws is
// copied into this widget. Either way, what the user does here is passed on to it,
// and its menus and dialogs come from Qt (WebKitBackend).
#pragma once

#include <QBasicTimer>
#include <QImage>
#include <QList>
#include <QTimer>
#include <QWidget>
#include <memory>

typedef struct _GtkWidget GtkWidget;
typedef struct _WebKitWebView WebKitWebView;

class DirectSurface;

class WebKitView : public QWidget
{
    Q_OBJECT
  public:
    // Takes the view over. Closing the widget lets go of it.
    explicit WebKitView(WebKitWebView* web, QWidget* parent = nullptr);
    ~WebKitView() override;
    WebKitWebView* web() const { return m_web; }

    QImage picture();

    // Connects GTK's clipboard with Qt's. Once, after gtk_init.
    static void joinClipboards();

  signals:
    void hidden();
    void shown();

  protected:
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void moveEvent(QMoveEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;
    void focusInEvent(QFocusEvent* e) override;
    void focusOutEvent(QFocusEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void inputMethodEvent(QInputMethodEvent* e) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    bool focusNextPrevChild(bool next) override;
    bool event(QEvent* e) override;
    void timerEvent(QTimerEvent* e) override;

  private:
    void putAway();
    void fit();
    void passButton(QMouseEvent* e, bool pressed, int clicks);
    void passKey(QKeyEvent* e, bool pressed);
    void passFocus(bool in);
    void typeText(const QString& text);
    void scrollBy(const QPointF& pixels, const QPointF& at, Qt::KeyboardModifiers keys);
    void glide();
    void stopGliding();
    void logPictures();

    WebKitWebView* m_web;
    GtkWidget* m_window;
    // How the page gets on screen: on its own (Wayland), or copied from m_window
    // into m_picture (elsewhere).
    std::unique_ptr<DirectSurface> m_direct;
    QImage m_picture;
    QByteArray m_kept; // how the page looked when it was put away
    int m_clicks = 0;

    // Fingers on a touchpad: how fast they went lately, and the page's gliding on
    // once they've let go.
    struct Step
    {
        qint64 when;
        QPointF finger;
        QPointF page;
    };
    QPointF speedOf(QPointF Step::* way) const; // pixels per millisecond
    QList<Step> m_steps;
    QPointF m_speed; // pixels per millisecond
    QPointF m_glideAt;
    QPointF m_rest; // parts of a pixel still to go
    qint64 m_glided = 0;
    qint64 m_glideFrom = 0; // when the fingers last moved
    QBasicTimer m_glideTimer;
    QTimer m_awayTimer;
    QPointF m_carried; // speed left over from the glide a new swipe ended
    qint64 m_carriedAt = 0;
};
