// Pages from Qt WebEngine (Chromium).
#pragma once

#include "WebEngine.h"

#include <QPointer>
#include <QWebEngineDownloadRequest>
#include <QWebEnginePage>
#include <functional>

class QWebEngineProfile;
class QWebEngineView;

class QtWebBackend : public WebEngine
{
    Q_OBJECT
  public:
    explicit QtWebBackend(QObject* parent);
    QString name() const override;
    WebTab* createTab(bool isPrivate, QObject* parent) override;
    void clearWebsiteData() override;
    void applySettings() override;

  private:
    QWebEngineProfile* profile(bool isPrivate);
    void setUp(QWebEngineProfile* profile);
    void apply(QWebEngineProfile* profile);

    QWebEngineProfile* m_profile = nullptr;
    QWebEngineProfile* m_privateProfile = nullptr;
    int m_privateTabs = 0;
};

class QtWebTab : public WebTab
{
    Q_OBJECT
  public:
    QtWebTab(QtWebBackend* engine, QWebEngineProfile* profile, bool isPrivate, QObject* parent);
    ~QtWebTab() override;

    QWidget* widget() override;
    void load(const QUrl& url) override;
    void back() override;
    void forward() override;
    void reload(bool fromScratch) override;
    void stop() override;
    bool canGoBack() const override;
    bool canGoForward() const override;
    QUrl url() const override;
    QString title() const override;
    QIcon icon() const override;
    bool loading() const override { return m_loading; }
    int progress() const override { return m_progress; }
    bool isPrivate() const override { return m_private; }
    void edit(Edit what) override;
    void find(const QString& text, bool backwards) override;
    void setZoom(double factor) override;
    double zoom() const override;
    void viewSource() override;
    void leaveFullScreen() override;
    void print(QPrinter* printer) override;
    void savePdf(const QString& path) override;
    QImage picture() override;
    void findLargeIcon(const std::function<void(const QUrl&)>& then) override;

    QWebEnginePage* openTab(QWebEnginePage::WebWindowType type);

  private:
    void askFor(const QString& what, const std::function<void(bool)>& answer);

    QtWebBackend* m_engine;
    QPointer<QWebEngineView> m_view;
    QWebEnginePage* m_page;
    bool m_private;
    bool m_loading = false;
    int m_progress = 0;
};

class QtDownload : public Download
{
    Q_OBJECT
  public:
    QtDownload(QWebEngineDownloadRequest* request, QObject* parent);
    QString path() const override { return m_path; }
    QUrl url() const override { return m_url; }
    qint64 received() const override { return m_received; }
    qint64 total() const override { return m_total; }
    State state() const override { return m_state; }
    QString error() const override { return m_error; }
    void cancel() override;

  private:
    void remember();

    // The request goes with its profile, which for a private window is soon.
    // What the list of downloads shows has to outlive it.
    QPointer<QWebEngineDownloadRequest> m_request;
    QUrl m_url;
    QString m_path;
    QString m_error;
    qint64 m_received = 0;
    qint64 m_total = -1;
    State m_state = Running;
};
