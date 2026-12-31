// A WebKitGTK view as a Qt widget.
//
// The GTK view lives in a window of its own. On Wayland that becomes a part of the
// Qt window (DirectSurface); elsewhere it's never on screen, and what it draws is
// copied into this widget. Either way, what the user does here is passed on to it,
// and its menus and dialogs come from Qt (WebKitBackend).
#pragma once

#include "KeptPicture.h"
#include "Scroller.h"

#include <QImage>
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

  private:
    void putAway();
    void fit();
    void passButton(QMouseEvent* e, bool pressed, int clicks);
    void passKey(QKeyEvent* e, bool pressed);
    void passFocus(bool in);
    void typeText(const QString& text);
    void logPictures();

    WebKitWebView* m_web;
    GtkWidget* m_window;
    // How the page gets on screen: on its own (Wayland), or copied from m_window
    // into m_picture (elsewhere).
    std::unique_ptr<DirectSurface> m_direct;
    QImage m_picture;
    KeptPicture m_kept;
    int m_clicks = 0;

    Scroller m_scroller;
    QTimer m_awayTimer;
};
