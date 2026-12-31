// Pages from WebKit, by way of WebKitGTK. WebKitView puts them on screen.
#pragma once

#include "Notice.h"
#include "WebEngine.h"

#include <QElapsedTimer>
#include <QPointer>
#include <memory>
#include <QTimer>

typedef struct _WebKitDownload WebKitDownload;
typedef struct _WebKitUserContentFilter WebKitUserContentFilter;
typedef struct _GTlsCertificate GTlsCertificate;
typedef struct _WebKitUserContentFilterStore WebKitUserContentFilterStore;
typedef struct _WebKitFindController WebKitFindController;
typedef struct _WebKitWebContext WebKitWebContext;
typedef struct _WebKitWebView WebKitWebView;
typedef struct _WebKitWebViewSessionState WebKitWebViewSessionState;
class WebKitTab;
class WebKitView;

class WebKitBackend : public WebEngine
{
    Q_OBJECT
  public:
    explicit WebKitBackend(QObject* parent);
    ~WebKitBackend() override;
    QString name() const override;
    WebTab* createTab(bool isPrivate, QObject* parent) override;
    void clearWebsiteData() override;
    bool canBlock() const override { return true; }
    bool locksAway() const override;
    static bool keepFilters(const QString& folder, const QByteArray& name, const QByteArray& rules);
    const QList<WebKitUserContentFilter*>& filters() const { return m_filters; }
    void applySettings() override;

    // A tab for a page that `opener` opens; the two may talk to each other.
    WebTab* createTabFrom(WebKitWebView* opener, bool isPrivate);
    void addDownload(WebKitDownload* download);

  private:
    WebKitWebContext* context(bool isPrivate);
    void setUp(WebKitWebContext* context);
    static void apply(WebKitWebContext* context);
    static void apply(WebKitWebView* web);
    void loadFilters();
    WebTab* wrap(WebKitWebView* view, bool isPrivate, QObject* parent);

    WebKitWebContext* m_context = nullptr;
    WebKitWebContext* m_privateContext = nullptr;
    int m_privateTabs = 0;
    WebKitUserContentFilterStore* m_store = nullptr;
    QList<WebKitUserContentFilter*> m_filters;
    QList<WebKitTab*> m_tabs;
};

class WebKitTab : public WebTab
{
    Q_OBJECT
  public:
    WebKitTab(WebKitBackend* engine, WebKitWebView* web, bool isPrivate, QObject* parent);
    ~WebKitTab() override;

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
    int progress() const override;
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

    WebKitWebView* web() const { return m_web; }
    WebKitBackend* engine() const { return m_engine; }
    QWidget* window() const;
    void setLoading(bool on);
    void setFullScreen(bool on);
    void open(const QUrl& url, bool behind, bool ownWindow = false);
    void showText(const QString& text);
    // Pages of the browser's own, and what their buttons do.
    void warnOfCertificate(const QUrl& url, GTlsCertificate* certificate, int problems);
    void showNotice(const Notice::Page& page, const QUrl& url);
    void answerNotice(const QUrl& pressed);
    bool showsNotice() const override { return m_notice; }
    bool isUnproven() const override;
    void beginPage()
    {
        m_noticeBefore = m_notice;
        m_notice = std::exchange(m_noticeNext, false);
        m_reader = std::exchange(m_readerNext, false);
    }
    // What was to be the next page became a download: the last one stays.
    void keepPage() { m_notice = m_noticeBefore; }
    void endPage() { m_noticeBefore = m_notice; }
    void findArticle(const std::function<void(bool any)>& then) override;
    void setReader(bool on) override;
    bool showsReader() const override { return m_reader; }
    // Goes back to plain http if https was only our idea. False if it wasn't.
    bool fallBack(const QUrl& failed);
    bool mayRestart(); // after a crash: false if it was the second in a row
    // Which filters hold depends on the page that's about to load.
    void applyFilters(bool newPage);
    bool asleep() const { return m_asleep != nullptr; }

  private:
    void considerSleep();
    void sleep();
    void wake();

    WebKitBackend* m_engine;
    WebKitWebView* m_web;
    QPointer<WebKitView> m_view;
    bool m_private;
    bool m_loading = false;
    bool m_fullScreen = false;
    QString m_searched;
    enum
    {
        Blocked,
        UnblockedNext,
        UnblockedNow
    } m_unblocked = Blocked;
    QList<WebKitUserContentFilter*> m_filters; // those in place
    bool m_scripts = false;                    // the blocker's, in its pages
    // Counts from when the tab went behind. A sleeping tab has no process, only
    // where it had been.
    QTimer m_behind;
    WebKitWebViewSessionState* m_asleep = nullptr;
    // How a sleeping tab still looks among the others.
    QString m_keptTitle;
    QIcon m_keptIcon;
    QUrl m_keptUrl;
    QImage m_keptPicture;
    QElapsedTimer m_crashed;
    QString m_noticeToken;
    bool m_noticeNext = false;
    bool m_readerNext = false;
    bool m_reader = false;
    bool m_notice = false;
    bool m_noticeBefore = false;
    QUrl m_plain; // what was asked for, while its https address is tried
    QUrl m_noticeFor;
    std::shared_ptr<GTlsCertificate> m_refused;
};

class WebKitDownloadItem : public Download
{
    Q_OBJECT
  public:
    WebKitDownloadItem(WebKitDownload* download, QObject* parent);
    ~WebKitDownloadItem() override;
    QString path() const override { return m_path; }
    QUrl url() const override { return m_url; }
    qint64 received() const override;
    qint64 total() const override;
    State state() const override { return m_state; }
    QString error() const override { return m_error; }
    void cancel() override;

    void setPath(const QString& path) { m_path = path; }
    void finish(State state, const QString& error);

  private:
    WebKitDownload* m_download;
    QUrl m_url;
    QString m_path;
    QString m_error;
    State m_state = Running;
};
