// The address field: the site when you look at it, the whole address when you
// click it, the page's progress behind it, and a reload button at its end.
#pragma once

#include "Library.h"

#include <QIcon>
#include <QUrl>
#include <QWidget>

class QCompleter;
class QLineEdit;
class QStandardItemModel;

class AddressField : public QWidget
{
    Q_OBJECT
  public:
    explicit AddressField(bool isPrivate, QWidget* parent = nullptr);

    void setUrl(const QUrl& url);
    // The browser's own words are there instead of the website; no lock for them.
    void setNotice(bool on);
    void setUnproven(bool on);
    void setIcon(const QIcon& icon);
    void setProgress(bool loading, int percent);
    void edit();
    // Forgets what was typed and shows the page's address again.
    void reset();
    QLineEdit* lineEdit() const { return m_edit; }
    QSize sizeHint() const override { return QSize(400, 23); }

  signals:
    void entered(const QString& text);
    void chosen(const QUrl& url);
    void reloadClicked();
    void stopClicked();
    void left();

  protected:
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

  private:
    void showAddress();
    void suggest(const QString& text);
    QRect buttonRect() const;
    bool secure() const { return !m_notice && !m_unproven && m_url.scheme() == QLatin1String("https"); }
    bool m_notice = false;
    bool m_unproven = false;

    QLineEdit* m_edit;
    QCompleter* m_completer;
    QStandardItemModel* m_suggestions;
    QUrl m_url;
    QIcon m_icon;
    bool m_private;
    bool m_loading = false;
    bool m_typed = false;
    QString m_before; // what had been typed before the last letter
    bool m_buttonDown = false;
    int m_progress = 0;
};
