// Pages from Chromium, by way of Qt WebEngine. It's a module of its own, loaded only
// if the user has chosen it: with WebKit, none of its two hundred megabytes are
// touched.
#pragma once

#include "KeptPicture.h"
#include "Scroller.h"
#include "Notice.h"
#include "WebEngine.h"

#include <QPointer>
#include <QWebEngineDownloadRequest>
#include <QWebEnginePage>
#include <QTimer>
#include <functional>
#include <memory>

class QWebEngineCertificateError;
class QWebEngineLoadingInfo;
class QWebEngineProfile;
class QWebEngineView;
class QWheelEvent;

class RequestRules;

class QtWebBackend : public WebEngine
{
    Q_OBJECT
  public:
    explicit QtWebBackend(QObject* parent);
    QString name() const override;
    WebTab* createTab(bool isPrivate, QObject* parent) override;
    void clearWebsiteData() override;
    void applySettings() override;
    bool canBlock() const override { return true; }

    const RequestRules* rules() const { return m_rules.get(); } // none before the lists are there

  private:
    void loadRules();
    QWebEngineProfile* profile(bool isPrivate);
    void setUp(QWebEngineProfile* profile);
    void apply(QWebEngineProfile* profile);

    QWebEngineProfile* m_profile = nullptr;
    QWebEngineProfile* m_privateProfile = nullptr;
    int m_privateTabs = 0;
    std::shared_ptr<RequestRules> m_rules;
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
    void reloadUnblocked() override;
    void stop() override;
    bool canGoBack() const override;
    bool canGoForward() const override;
    QUrl url() const override;
    QString title() const override;
    QIcon icon() const override;
    bool loading() const override { return m_loading; }
    bool showsNotice() const override { return m_shown == ANotice; }
    bool isUnproven() const override;
    void findArticle(const std::function<void(bool any)>& then) override;
    void setReader(bool on) override;
    bool showsReader() const override { return m_shown == AnArticle; }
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
    void aboutToHide() override { m_kept.keep(picture()); }
    void findLargeIcon(const std::function<void(const QUrl&)>& then) override;

    QWebEnginePage* openTab(QWebEnginePage::WebWindowType type);
    // Whether the page may go to URL. If not, something else happens instead.
    bool mayGo(const QUrl& url, QWebEnginePage::NavigationType type, bool inFrame);
    bool blocking() const; // the filters are on, for this website as well
    const QtWebBackend* engine() const { return m_engine; }
    QUrl goingTo() const { return m_goingTo; }

  protected:
    bool eventFilter(QObject* o, QEvent* e) override;

  private:
    enum Shown
    {
        AWebsite,
        ANotice,
        AnArticle
    };
    void show(Shown what, const QString& html, const QUrl& address);
    void showNotice(const Notice::Page& page, const QUrl& url);
    void answerNotice(const QUrl& pressed);
    void onLoading(const QWebEngineLoadingInfo& info);
    void onCertificate(QWebEngineCertificateError error);
    bool fallBack(const QUrl& failed);
    void placeScripts(const QUrl& page);
    void scroll(const QPointF& pixels, const QPointF& at, Qt::KeyboardModifiers keys);

    void askFor(const QString& what, const std::function<void(bool)>& answer);

    QtWebBackend* m_engine;
    QPointer<QWebEngineView> m_view;
    QWebEnginePage* m_page;
    bool m_private;
    bool m_loading = false;
    int m_progress = 0;
    Shown m_shown = AWebsite, m_next = AWebsite, m_shownBefore = AWebsite;
    QUrl m_shownFor;
    QString m_noticeToken;
    QUrl m_plain; // what was asked for, while its https address is tried
    QUrl m_goingTo;
    enum
    {
        Blocked,
        UnblockedNext,
        UnblockedNow
    } m_filters = Blocked;
    KeptPicture m_kept;
    QTimer m_behind;
    QPointer<QObject> m_surface; // the part of the view that the mouse is over
    Scroller m_scroller;
    bool m_passing = false; // a scroll of ours is on its way to the page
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
