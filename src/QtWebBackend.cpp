#include "QtWebBackend.h"

#include "Address.h"
#include "AquaWidgets.h"
#include "Prompt.h"
#include "Settings.h"

#include <QAuthenticator>
#include <QFileInfo>
#include <QPrinter>
#include <QTimer>
#include <QWebEngineCookieStore>
#include <QWebEngineFindTextResult>
#include <QWebEngineFullScreenRequest>
#include <QWebEngineHistory>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#include <QWebEngineView>
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QWebEnginePermission>
#endif

namespace
{
class Page : public QWebEnginePage
{
  public:
    Page(QWebEngineProfile* profile, QtWebTab* tab) : QWebEnginePage(profile, tab), m_tab(tab) {}

  protected:
    QWebEnginePage* createWindow(WebWindowType type) override { return m_tab->openTab(type); }

  private:
    QtWebTab* m_tab;
};
} // namespace

QtWebBackend::QtWebBackend(QObject* parent) : WebEngine(parent)
{
    m_profile = new QWebEngineProfile(QStringLiteral("expedition"), this);
    setUp(m_profile);
}

QString QtWebBackend::name() const
{
    return QStringLiteral("Qt WebEngine %1 (Chromium %2)")
        .arg(QString::fromLatin1(qWebEngineVersion()), QString::fromLatin1(qWebEngineChromiumVersion()));
}

QWebEngineProfile* QtWebBackend::profile(bool isPrivate)
{
    if (!isPrivate)
        return m_profile;
    if (!m_privateProfile)
    {
        m_privateProfile = new QWebEngineProfile(this); // no name: nothing reaches the disk
        setUp(m_privateProfile);
    }
    return m_privateProfile;
}

void QtWebBackend::setUp(QWebEngineProfile* profile)
{
    QWebEngineSettings* s = profile->settings();
    s->setAttribute(QWebEngineSettings::FullScreenSupportEnabled, true);
    s->setAttribute(QWebEngineSettings::ScrollAnimatorEnabled, true);
    s->setAttribute(QWebEngineSettings::PluginsEnabled, true); // the built-in PDF reader is one
    s->setAttribute(QWebEngineSettings::DnsPrefetchEnabled, !profile->isOffTheRecord());
    apply(profile);
    connect(profile, &QWebEngineProfile::downloadRequested, this, [this](QWebEngineDownloadRequest* request) {
        const QFileInfo target(downloadPath(request->downloadFileName()));
        request->setDownloadDirectory(target.absolutePath());
        request->setDownloadFileName(target.fileName());
        auto* download = new QtDownload(request, this);
        request->accept();
        emit downloadStarted(download);
    });
}

void QtWebBackend::apply(QWebEngineProfile* profile)
{
    QWebEngineSettings* s = profile->settings();
    s->setAttribute(QWebEngineSettings::JavascriptEnabled, Settings::on("JavaScript"));
    s->setAttribute(QWebEngineSettings::JavascriptCanOpenWindows, !Settings::on("BlockPopUps"));
    s->setFontSize(QWebEngineSettings::MinimumFontSize, Settings::number("SmallestFont"));
    const QString cookies = Settings::text("Cookies");
    if (cookies == QLatin1String("always"))
        profile->cookieStore()->setCookieFilter(nullptr);
    else
        profile->cookieStore()->setCookieFilter(
            [never = cookies == QLatin1String("never")](
                const QWebEngineCookieStore::FilterRequest& r) { return !never && !r.thirdParty; });
}

void QtWebBackend::applySettings()
{
    apply(m_profile);
    if (m_privateProfile)
        apply(m_privateProfile);
}

WebTab* QtWebBackend::createTab(bool isPrivate, QObject* parent)
{
    auto* tab = new QtWebTab(this, profile(isPrivate), isPrivate, parent);
    if (isPrivate)
    {
        ++m_privateTabs;
        // With the last private tab gone, its cookies and logins go as well.
        connect(tab, &QObject::destroyed, this, [this] {
            if (--m_privateTabs > 0)
                return;
            m_privateProfile->deleteLater();
            m_privateProfile = nullptr;
        });
    }
    return tab;
}

void QtWebBackend::clearWebsiteData()
{
    m_profile->cookieStore()->deleteAllCookies();
    m_profile->clearHttpCache();
    m_profile->clearAllVisitedLinks();
}

QtWebTab::QtWebTab(QtWebBackend* engine, QWebEngineProfile* profile, bool isPrivate, QObject* parent)
    : WebTab(parent), m_engine(engine), m_private(isPrivate)
{
    m_page = new Page(profile, this);
    m_view = new QWebEngineView;
    m_view->setPage(m_page);

    connect(m_page, &QWebEnginePage::urlChanged, this, &WebTab::urlChanged);
    connect(m_page, &QWebEnginePage::titleChanged, this, &WebTab::titleChanged);
    connect(m_page, &QWebEnginePage::iconChanged, this, &WebTab::iconChanged);
    connect(m_page, &QWebEnginePage::linkHovered, this, &WebTab::linkHovered);
    connect(m_view, &QWebEngineView::printRequested, this, &WebTab::printRequested);
    connect(m_page, &QWebEnginePage::windowCloseRequested, this, &WebTab::closeRequested);
    connect(m_page, &QWebEnginePage::loadStarted, this, [this] {
        m_loading = true;
        m_progress = 0;
        emit loadingChanged();
    });
    connect(m_page, &QWebEnginePage::loadProgress, this, [this](int percent) {
        m_progress = percent;
        emit progressChanged();
    });
    connect(m_page, &QWebEnginePage::loadFinished, this, [this] {
        m_loading = false;
        m_progress = 100;
        emit loadingChanged();
    });
    connect(m_page, &QWebEnginePage::fullScreenRequested, this, [this](QWebEngineFullScreenRequest request) {
        request.accept();
        emit fullScreenRequested(request.toggleOn());
    });
    connect(m_page, &QWebEnginePage::renderProcessTerminated, this,
        [this](QWebEnginePage::RenderProcessTerminationStatus status) {
        if (status == QWebEnginePage::NormalTerminationStatus)
            return;
        // Not from inside the signal: the page is still taking itself apart.
        const QUrl address = m_page->url();
        QTimer::singleShot(0, this, [this, address] {
            m_page->setHtml(
                QStringLiteral(
                    "<body style='font:14px sans-serif;color:#666;text-align:center;margin-top:20vh'>%1</body>")
                    .arg(tr("This page stopped working. Reload it to try again.")),
                address);
        });
    });
    connect(m_page, &QWebEnginePage::authenticationRequired, this, [this](const QUrl& url, QAuthenticator* login) {
        const QPointer<QtWebTab> alive(this);
        const auto entered = prompt(m_view->window(), tr("%1 asks for a name and a password.").arg(Address::site(url)),
            {{tr("Name:"), {}, false}, {tr("Password:"), {}, true}}, tr("Log In"));
        if (entered)
        {
            login->setUser(entered->at(0));
            login->setPassword(entered->at(1));
        }
        else
        {
            *login = QAuthenticator();
        }
        if (alive && m_view)
            m_view->setFocus();
    });

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    connect(m_page, &QWebEnginePage::permissionRequested, this, [this](QWebEnginePermission permission) {
        QString what;
        switch (permission.permissionType())
        {
        case QWebEnginePermission::PermissionType::Geolocation:
            what = tr("use your location");
            break;
        case QWebEnginePermission::PermissionType::MediaAudioCapture:
            what = tr("use your microphone");
            break;
        case QWebEnginePermission::PermissionType::MediaVideoCapture:
            what = tr("use your camera");
            break;
        case QWebEnginePermission::PermissionType::MediaAudioVideoCapture:
            what = tr("use your camera and microphone");
            break;
        case QWebEnginePermission::PermissionType::Notifications:
            what = tr("send you notifications");
            break;
        default:
            permission.deny();
            return;
        }
        askFor(tr("“%1” would like to %2.").arg(Address::site(permission.origin()), what),
            [permission](bool yes) { yes ? permission.grant() : permission.deny(); });
    });
#else
    connect(m_page, &QWebEnginePage::featurePermissionRequested, this,
        [this](const QUrl& origin, QWebEnginePage::Feature feature) {
        QString what;
        switch (feature)
        {
        case QWebEnginePage::Geolocation:
            what = tr("use your location");
            break;
        case QWebEnginePage::MediaAudioCapture:
            what = tr("use your microphone");
            break;
        case QWebEnginePage::MediaVideoCapture:
            what = tr("use your camera");
            break;
        case QWebEnginePage::MediaAudioVideoCapture:
            what = tr("use your camera and microphone");
            break;
        case QWebEnginePage::Notifications:
            what = tr("send you notifications");
            break;
        default:
            m_page->setFeaturePermission(origin, feature, QWebEnginePage::PermissionDeniedByUser);
            return;
        }
        askFor(tr("“%1” would like to %2.").arg(Address::site(origin), what), [this, origin, feature](bool yes) {
            m_page->setFeaturePermission(origin, feature,
                yes ? QWebEnginePage::PermissionGrantedByUser : QWebEnginePage::PermissionDeniedByUser);
        });
    });
#endif
}

QtWebTab::~QtWebTab()
{
    // The view must let go of the page before the page goes, and the page before its profile.
    delete m_view;
    delete m_page;
}

void QtWebTab::askFor(const QString& what, const std::function<void(bool)>& answer)
{
    QTimer::singleShot(0, this, [this, what, answer] {
        QPointer<QtWebTab> alive(this);
        const int button =
            Aqua::alert(m_view ? m_view->window() : nullptr, what, QString(), {tr("Allow"), tr("Don’t Allow")}, 1);
        if (alive)
            answer(button == 0);
    });
}

QWebEnginePage* QtWebTab::openTab(QWebEnginePage::WebWindowType type)
{
    auto* tab = static_cast<QtWebTab*>(m_engine->createTab(m_private, nullptr));
    emit tabOpened(tab, type == QWebEnginePage::WebBrowserBackgroundTab,
        type == QWebEnginePage::WebBrowserWindow || type == QWebEnginePage::WebDialog);
    return tab->m_page;
}

QWidget* QtWebTab::widget()
{
    return m_view;
}
void QtWebTab::load(const QUrl& url)
{
    m_page->load(url);
}
void QtWebTab::back()
{
    m_page->triggerAction(QWebEnginePage::Back);
}
void QtWebTab::forward()
{
    m_page->triggerAction(QWebEnginePage::Forward);
}
void QtWebTab::reload(bool fromScratch)
{
    m_page->triggerAction(fromScratch ? QWebEnginePage::ReloadAndBypassCache : QWebEnginePage::Reload);
}
void QtWebTab::stop()
{
    m_page->triggerAction(QWebEnginePage::Stop);
}
bool QtWebTab::canGoBack() const
{
    return m_page->history()->canGoBack();
}
bool QtWebTab::canGoForward() const
{
    return m_page->history()->canGoForward();
}
QUrl QtWebTab::url() const
{
    return m_page->url().isEmpty() ? m_page->requestedUrl() : m_page->url();
}
QString QtWebTab::title() const
{
    return m_page->title();
}
QIcon QtWebTab::icon() const
{
    return m_page->icon();
}
void QtWebTab::setZoom(double factor)
{
    m_page->setZoomFactor(factor);
}
double QtWebTab::zoom() const
{
    return m_page->zoomFactor();
}
void QtWebTab::viewSource()
{
    m_page->triggerAction(QWebEnginePage::ViewSource);
}
void QtWebTab::leaveFullScreen()
{
    m_page->triggerAction(QWebEnginePage::ExitFullScreen);
}
void QtWebTab::savePdf(const QString& path)
{
    m_page->printToPdf(path);
}

QImage QtWebTab::picture()
{
    return m_view->grab().toImage();
}

void QtWebTab::findLargeIcon(const std::function<void(const QUrl&)>& then)
{
    m_page->runJavaScript(
        QString::fromLatin1(largeIconScript), [then](const QVariant& address) { then(QUrl(address.toString())); });
}

void QtWebTab::edit(Edit what)
{
    static constexpr QWebEnginePage::WebAction actions[] = {QWebEnginePage::Undo, QWebEnginePage::Redo,
        QWebEnginePage::Cut, QWebEnginePage::Copy, QWebEnginePage::Paste, QWebEnginePage::SelectAll};
    m_page->triggerAction(actions[what]);
}

void QtWebTab::find(const QString& text, bool backwards)
{
    QPointer<QtWebTab> self(this);
    m_page->findText(text, backwards ? QWebEnginePage::FindBackward : QWebEnginePage::FindFlags(),
        [self, text](const QWebEngineFindTextResult& r) {
        if (self && !text.isEmpty())
            emit self->found(r.numberOfMatches() > 0);
    });
}

void QtWebTab::print(QPrinter* printer)
{
    // The view reads the printer until it's done, so it goes only then.
    connect(m_view, &QWebEngineView::printFinished, m_view, [printer] { delete printer; }, Qt::SingleShotConnection);
    m_view->print(printer);
}

QtDownload::QtDownload(QWebEngineDownloadRequest* request, QObject* parent)
    : Download(parent), m_request(request), m_url(request->url())
{
    connect(request, &QWebEngineDownloadRequest::receivedBytesChanged, this, &QtDownload::remember);
    connect(request, &QWebEngineDownloadRequest::totalBytesChanged, this, &QtDownload::remember);
    connect(request, &QWebEngineDownloadRequest::stateChanged, this, &QtDownload::remember);
    connect(request, &QObject::destroyed, this, [this] {
        if (m_state != Running)
            return;
        m_state = Cancelled;
        emit changed();
    });
    remember();
}

void QtDownload::remember()
{
    m_path = m_request->downloadDirectory() + QLatin1Char('/') + m_request->downloadFileName();
    m_received = m_request->receivedBytes();
    m_total = m_request->totalBytes() > 0 ? m_request->totalBytes() : -1;
    m_error = m_request->interruptReasonString();
    switch (m_request->state())
    {
    case QWebEngineDownloadRequest::DownloadCompleted:
        m_state = Finished;
        break;
    case QWebEngineDownloadRequest::DownloadCancelled:
        m_state = Cancelled;
        break;
    case QWebEngineDownloadRequest::DownloadInterrupted:
        m_state = Failed;
        break;
    default:
        m_state = Running;
        break;
    }
    emit changed();
}

void QtDownload::cancel()
{
    if (m_request)
        m_request->cancel();
}
