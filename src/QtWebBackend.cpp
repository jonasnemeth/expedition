#include "QtWebBackend.h"

#include "Address.h"
#include "AquaWidgets.h"
#include "Blocker.h"
#include "Danger.h"
#include "Prompt.h"
#include "Reader.h"
#include "RequestRules.h"
#include "Settings.h"

#include <QApplication>
#include <QAuthenticator>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPrinter>
#include <QRegularExpression>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QUuid>
#include <QWebEngineCertificateError>
#include <QWebEngineCookieStore>
#include <QWebEngineFindTextResult>
#include <QWebEngineFullScreenRequest>
#include <QWebEngineHistory>
#include <QWebEngineLoadingInfo>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
#include <QWebEngineSettings>
#include <QWebEngineUrlRequestInterceptor>
#include <QWebEngineView>
#include <QWheelEvent>
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QWebEnginePermission>
#endif

// Websites the user went on to although nobody vouches for them, and those without
// https, both since the browser started.
static QSet<QString>& unproven()
{
    static QSet<QString> sites;
    return sites;
}
static QSet<QString>& plainSites()
{
    static QSet<QString> sites;
    return sites;
}

namespace
{
QByteArray kindOf(QWebEngineUrlRequestInfo::ResourceType type)
{
    using R = QWebEngineUrlRequestInfo;
    switch (type)
    {
    case R::ResourceTypeSubFrame:
        return "document";
    case R::ResourceTypeStylesheet:
        return "style-sheet";
    case R::ResourceTypeScript:
    case R::ResourceTypeWorker:
    case R::ResourceTypeSharedWorker:
    case R::ResourceTypeServiceWorker:
        return "script";
    case R::ResourceTypeImage:
    case R::ResourceTypeFavicon:
        return "image";
    case R::ResourceTypeFontResource:
        return "font";
    case R::ResourceTypeMedia:
        return "media";
    case R::ResourceTypeXhr:
        return "fetch";
    case R::ResourceTypePing:
        return "ping";
    case R::ResourceTypeWebSocket:
        return "websocket";
    default:
        return "other";
    }
}

// Holds what a page asks for against the filters.
class Gate : public QWebEngineUrlRequestInterceptor
{
  public:
    Gate(QtWebTab* tab, QObject* parent) : QWebEngineUrlRequestInterceptor(parent), m_tab(tab) {}
    void interceptRequest(QWebEngineUrlRequestInfo& info) override
    {
        const auto type = info.resourceType();
        // Where the user goes is the user's choice.
        if (!m_tab || type == QWebEngineUrlRequestInfo::ResourceTypeMainFrame ||
            type == QWebEngineUrlRequestInfo::ResourceTypeNavigationPreloadMainFrame)
            return;
        const RequestRules* rules = m_tab->engine()->rules();
        if (rules && m_tab->blocking() && rules->blocks(info.requestUrl(), kindOf(type), info.firstPartyUrl()))
            info.block(true);
    }

  private:
    QPointer<QtWebTab> m_tab;
};

class Page : public QWebEnginePage
{
  public:
    Page(QWebEngineProfile* profile, QtWebTab* tab) : QWebEnginePage(profile, tab), m_tab(tab)
    {
        setUrlRequestInterceptor(new Gate(tab, this));
    }

  protected:
    QWebEnginePage* createWindow(WebWindowType type) override { return m_tab->openTab(type); }
    bool acceptNavigationRequest(const QUrl& url, NavigationType type, bool isMainFrame) override
    {
        return m_tab->mayGo(url, type, !isMainFrame);
    }
    void javaScriptAlert(const QUrl& from, const QString& message) override
    {
        Aqua::alert(window(), says(from), message.toHtmlEscaped(), {QtWebTab::tr("OK")}, 0);
    }
    bool javaScriptConfirm(const QUrl& from, const QString& message) override
    {
        return Aqua::alert(
                   window(), says(from), message.toHtmlEscaped(), {QtWebTab::tr("OK"), QtWebTab::tr("Cancel")}, 1) == 0;
    }
    bool javaScriptPrompt(const QUrl& from, const QString& message, const QString& given, QString* result) override
    {
        const auto entered =
            prompt(window(), says(from) + QLatin1Char('\n') + message, {{QString(), given, false}}, QtWebTab::tr("OK"));
        if (entered)
            *result = entered->first();
        return entered.has_value();
    }

  private:
    QWidget* window() const { return m_tab->widget() ? m_tab->widget()->window() : nullptr; }
    static QString says(const QUrl& from) { return QtWebTab::tr("“%1” says:").arg(Address::site(from)); }

    QtWebTab* m_tab;
};

QByteArray resource(const QString& name)
{
    QFile f(name);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
} // namespace

// What the browser asks this module for once it's loaded (WebEngine.cpp).
extern "C" Q_DECL_EXPORT WebEngine* expeditionEngine(QObject* parent)
{
    return new QtWebBackend(parent);
}

QtWebBackend::QtWebBackend(QObject* parent) : WebEngine(parent)
{
    m_profile = new QWebEngineProfile(QStringLiteral("expedition"), this);
    setUp(m_profile);
    Blocker::instance().keepLines();
    connect(&Blocker::instance(), &Blocker::prepared, this, &QtWebBackend::loadRules);
    loadRules();
}

void QtWebBackend::loadRules()
{
    // A hundred thousand filters take a third of a second to sort.
    QThreadPool::globalInstance()->start([engine = QPointer<QtWebBackend>(this), file = Blocker::linesFile()] {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly))
            return;
        const auto rules = std::make_shared<RequestRules>(f.readAll());
        QMetaObject::invokeMethod(qApp, [engine, rules] {
            if (engine)
                engine->m_rules = rules;
        });
    });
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
    s->setAttribute(QWebEngineSettings::ErrorPageEnabled, false); // the browser has its own
    // Chromium's smoothing would have the page trail behind the fingers. The Scroller
    // smooths the wheel instead.
    s->setAttribute(QWebEngineSettings::ScrollAnimatorEnabled, false);
    s->setAttribute(QWebEngineSettings::PluginsEnabled, true); // the built-in PDF reader is one
    s->setAttribute(QWebEngineSettings::DnsPrefetchEnabled, !profile->isOffTheRecord());
    // Some websites send whoever isn't plainly Chrome away.
    static const QRegularExpression ours(QStringLiteral("\\s?QtWebEngine/\\S+"));
    profile->setHttpUserAgent(profile->httpUserAgent().remove(ours));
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
    s->setAttribute(
        QWebEngineSettings::PlaybackRequiresUserGesture, Settings::text("Autoplay") != QLatin1String("always"));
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
    m_view->installEventFilter(this);
    m_page->setZoomFactor(Settings::number("PageZoom") / 100.0);
    m_scroller.smoothWheel();
    connect(&m_scroller, &Scroller::moved, this, &QtWebTab::scroll);

    // Behind for a while, a page's scripts rest. Chromium says when that's harmless.
    static constexpr int behindMs = 5 * 60 * 1000;
    m_behind.setSingleShot(true);
    m_behind.setInterval(behindMs);
    connect(&m_behind, &QTimer::timeout, this, [this] {
        if (!Settings::on("SleepingTabs") || m_page->isVisible())
            return;
        if (m_page->recommendedState() == QWebEnginePage::LifecycleState::Active)
            m_behind.start();
        else
            m_page->setLifecycleState(QWebEnginePage::LifecycleState::Frozen);
    });
    connect(m_page, &QWebEnginePage::loadingChanged, this, &QtWebTab::onLoading);
    connect(m_page, &QWebEnginePage::certificateError, this, &QtWebTab::onCertificate);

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
    connect(m_page, &QWebEnginePage::loadFinished, this, [this](bool done) {
        m_loading = false;
        m_progress = 100;
        // It was stopped or became a download: the page of ours is still there.
        if (!done && m_page->history()->currentItem().originalUrl().scheme() == QLatin1String("data"))
            m_shown = m_shownBefore;
        m_shownBefore = m_shown;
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
        QTimer::singleShot(0, this, [this, address = m_page->url()] { showNotice(Notice::crash(false), address); });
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
        const char* setting = "AskForCamera";
        switch (permission.permissionType())
        {
        case QWebEnginePermission::PermissionType::Geolocation:
            what = tr("use your location");
            setting = "AskForLocation";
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
            setting = "AskForNotifications";
            break;
        default:
            permission.deny();
            return;
        }
        if (!Settings::on(setting))
        {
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
        const char* setting = "AskForCamera";
        switch (feature)
        {
        case QWebEnginePage::Geolocation:
            what = tr("use your location");
            setting = "AskForLocation";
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
            setting = "AskForNotifications";
            break;
        default:
            m_page->setFeaturePermission(origin, feature, QWebEnginePage::PermissionDeniedByUser);
            return;
        }
        if (!Settings::on(setting))
        {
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
    const bool behind = type == QWebEnginePage::WebBrowserBackgroundTab;
    const QString rule = Settings::text("TabsInsteadOfWindows");
    // A window with a size of its own is a dialog of sorts; all else is a tab.
    const bool window = type == QWebEnginePage::WebBrowserWindow || rule == QLatin1String("never") ||
                        (rule == QLatin1String("auto") && type == QWebEnginePage::WebDialog);
    emit tabOpened(tab, behind && !Settings::on("SwitchToNewTabs"), window && !behind);
    return tab->m_page;
}

bool QtWebTab::mayGo(const QUrl& url, QWebEnginePage::NavigationType type, bool inFrame)
{
    // All of it later: the page is in the middle of asking.
    const auto instead = [this](const std::function<void()>& what) {
        QTimer::singleShot(0, this, what);
        return false;
    };
    if (url.scheme() == QLatin1String("expedition"))
        return instead([this, url] { answerNotice(url); });
    // Also for a frame in a page: then the page itself isn't to be trusted.
    if (Danger::instance().knows(url))
        return instead([this, url] { showNotice(Notice::fraud(url), url); });
    if (inFrame)
        return true;
    // A page of our own comes as data, and no website may send the whole tab to that.
    const bool own = url.scheme() == QLatin1String("data");
    m_shownBefore = m_shown;
    m_shown = own ? std::exchange(m_next, AWebsite) : AWebsite;
    static const QStringList forOthers = {
        QStringLiteral("mailto"), QStringLiteral("tel"), QStringLiteral("sms"), QStringLiteral("webcal")};
    if (forOthers.contains(url.scheme()))
        return instead([url] { QDesktopServices::openUrl(url); });
    if (type == QWebEnginePage::NavigationTypeLinkClicked && Settings::on("PreferSecure") &&
        Address::couldBeSecure(url) && !plainSites().contains(url.host()) &&
        m_page->url().scheme() == QLatin1String("https"))
        return instead([this, url] { load(url); });
    if (url.scheme().startsWith(QLatin1String("http")))
    {
        if (type != QWebEnginePage::NavigationTypeRedirect)
            m_filters = m_filters == UnblockedNext ? UnblockedNow : Blocked;
        m_goingTo = url;
        placeScripts(url);
    }
    return true;
}

bool QtWebTab::blocking() const
{
    return m_filters == Blocked && Settings::on("BlockContent") && !Blocker::allowedOn(m_goingTo);
}

// What the blocker does within the page.
void QtWebTab::placeScripts(const QUrl& page)
{
    QWebEngineScriptCollection& scripts = m_page->scripts();
    scripts.clear();
    if (!blocking())
        return;
    const auto add = [&scripts](const QString& source, quint32 world) {
        QWebEngineScript script;
        script.setSourceCode(source);
        script.setInjectionPoint(QWebEngineScript::DocumentCreation);
        script.setWorldId(world);
        script.setRunsOnSubFrames(true);
        scripts.insert(script);
    };
    // YouTube's player is on other websites as well.
    static const QString youtube =
        QStringLiteral("if(/(^|\\.)youtube(-nocookie|kids)?\\.com$/.test(location.hostname)){") +
        QString::fromUtf8(resource(QStringLiteral(":/scripts/youtube.js"))) + QStringLiteral("\n}");
    add(youtube, QWebEngineScript::MainWorld);
    const QString hidden = m_engine->rules() ? m_engine->rules()->hides(page) : QString();
    if (hidden.isEmpty())
        return;
    // As one of the document's own sheets: a website's rules for styles don't count for it.
    const QByteArray css = QJsonDocument(QJsonArray{hidden}).toJson(QJsonDocument::Compact);
    add(QStringLiteral("(()=>{const s=new CSSStyleSheet();s.replaceSync(") + QString::fromUtf8(css) +
            QStringLiteral("[0]);document.adoptedStyleSheets=[...document.adoptedStyleSheets,s]})()"),
        QWebEngineScript::ApplicationWorld);
}

// --- Pages of the browser's own

void QtWebTab::show(Shown what, const QString& html, const QUrl& address)
{
    m_next = what;
    m_shownFor = address;
    m_page->setHtml(html, address);
}

void QtWebTab::showNotice(const Notice::Page& page, const QUrl& url)
{
    m_noticeToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
    show(ANotice, Notice::html(page, m_noticeToken), url);
}

void QtWebTab::answerNotice(const QUrl& pressed)
{
    const QString action = pressed.path().section(QLatin1Char('/'), 1);
    if (m_noticeToken.isEmpty() || pressed.path().section(QLatin1Char('/'), 0, 0) != m_noticeToken)
        return;
    m_noticeToken.clear();
    const QUrl url = m_shownFor;
    if (action == QLatin1String("back"))
    {
        canGoBack() ? back() : load(QUrl(QStringLiteral("about:blank")));
        return;
    }
    if (action == QLatin1String("trust"))
        Danger::instance().trust(url);
    else if (action == QLatin1String("accept"))
        unproven() << url.host();
    load(url);
}

void QtWebTab::onLoading(const QWebEngineLoadingInfo& info)
{
    if (info.status() != QWebEngineLoadingInfo::LoadFailedStatus || info.isErrorPage())
        return;
    // Chromium's own numbers (net_error_list.h).
    enum
    {
        Aborted = -3,
        TimedOut = -7,
        BlockedByClient = -20,
        ConnectionRefused = -102,
        NameNotResolved = -105,
        InternetDisconnected = -106,
        AddressUnreachable = -109,
        ConnectionTimedOut = -118,
        FirstOfCertificates = -200,
        LastOfCertificates = -299
    };
    const int code = info.errorCode();
    const QUrl url = info.url();
    // Not failures: the user stopped it, or it became a download or something else.
    // A certificate has a page of its own.
    if (code == Aborted || code == BlockedByClient ||
        info.errorDomain() == QWebEngineLoadingInfo::HttpStatusCodeDomain ||
        (code <= FirstOfCertificates && code >= LastOfCertificates) || code == 0)
        return;
    if (fallBack(url))
        return;
    const Notice::Failure what = code == NameNotResolved                                   ? Notice::NoServer
                                 : code == ConnectionRefused || code == AddressUnreachable ? Notice::NotConnected
                                 : code == TimedOut || code == ConnectionTimedOut          ? Notice::NoAnswer
                                 : code == InternetDisconnected                            ? Notice::Offline
                                                                                           : Notice::OtherFailure;
    QTimer::singleShot(
        0, this, [this, what, url, error = info.errorString()] { showNotice(Notice::failure(what, url, error), url); });
}

void QtWebTab::onCertificate(QWebEngineCertificateError error)
{
    const QUrl url = error.url();
    if (error.isOverridable() && unproven().contains(url.host()))
    {
        error.acceptCertificate();
        return;
    }
    error.rejectCertificate();
    // Parts of a page that nobody vouches for just stay out.
    if (!error.isMainFrame() || fallBack(url))
        return;
    using E = QWebEngineCertificateError;
    QStringList why;
    switch (error.type())
    {
    case E::CertificateDateInvalid:
        why << tr("The website’s certificate has expired, or isn’t valid yet. Check your computer’s clock.");
        break;
    case E::CertificateCommonNameInvalid:
        why << tr("The certificate belongs to another website.");
        break;
    case E::CertificateRevoked:
        why << tr("The certificate has been revoked.");
        break;
    case E::CertificateAuthorityInvalid:
        why << tr("Nobody your computer trusts has confirmed the certificate.");
        break;
    default:
        break;
    }
    const bool noWay = error.type() == E::CertificateRevoked || !error.isOverridable();
    QTimer::singleShot(0, this, [this, url, why, noWay] { showNotice(Notice::certificate(url, why, noWay), url); });
}

bool QtWebTab::isUnproven() const
{
    return url().scheme() == QLatin1String("https") && unproven().contains(url().host());
}

bool QtWebTab::fallBack(const QUrl& failed)
{
    if (m_plain.isEmpty() || failed.host() != m_plain.host())
        return false;
    const QUrl plain = m_plain;
    plainSites() << plain.host();
    QTimer::singleShot(0, this, [this, plain] { load(plain); });
    return true;
}

void QtWebTab::findArticle(const std::function<void(bool any)>& then)
{
    m_page->runJavaScript(QString::fromUtf8(Reader::findsScript()), QWebEngineScript::ApplicationWorld,
        [then, tab = QPointer<QtWebTab>(this)](const QVariant& any) {
        if (tab)
            then(any.toBool());
    });
}

void QtWebTab::setReader(bool on)
{
    if (!on)
    {
        if (showsReader())
            load(url());
        return;
    }
    m_page->runJavaScript(QString::fromUtf8(Reader::takeScript()), QWebEngineScript::ApplicationWorld,
        [tab = QPointer<QtWebTab>(this), asked = url()](const QVariant& article) {
        const QString page = tab && tab->url() == asked ? Reader::html(article.toString()) : QString();
        if (!page.isEmpty())
            tab->show(AnArticle, page, asked);
    });
}

bool QtWebTab::eventFilter(QObject* o, QEvent* e)
{
    // While the view is being deleted it's no longer one, and nothing here is needed.
    if (auto* view = qobject_cast<QWebEngineView*>(o))
    {
        if (e->type() == QEvent::Hide)
            m_behind.start();
        else if (e->type() == QEvent::Show)
            m_behind.stop();
        // Chromium's own part of the view comes with the first page.
        if (QWidget* inside = view->focusProxy(); inside && inside != m_surface)
        {
            m_surface = inside;
            inside->installEventFilter(this);
        }
    }
    else if (o == m_surface && e->type() == QEvent::Wheel && !m_passing)
    {
        auto* wheel = static_cast<QWheelEvent*>(e);
        if (!(wheel->modifiers() & Qt::ControlModifier))
        {
            m_scroller.take(wheel);
            wheel->accept();
            return true;
        }
    }
    else if (o == m_surface && (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::Hide))
    {
        m_scroller.stop();
    }
    return WebTab::eventFilter(o, e);
}

void QtWebTab::scroll(const QPointF& pixels, const QPointF& at, Qt::KeyboardModifiers keys)
{
    auto* surface = qobject_cast<QWidget*>(m_surface);
    if (!surface)
        return;
    // Qt WebEngine only looks at the angle, and makes lines of this height of it.
    static constexpr double linePixels = 20;
    const double anglePerPixel =
        QWheelEvent::DefaultDeltasPerStep / (linePixels * qMax(1, QApplication::wheelScrollLines()));
    QWheelEvent event(at, surface->mapToGlobal(at), QPoint(), (pixels * anglePerPixel).toPoint(), Qt::NoButton, keys,
        Qt::NoScrollPhase, false);
    m_passing = true;
    QCoreApplication::sendEvent(surface, &event);
    m_passing = false;
}

QWidget* QtWebTab::widget()
{
    return m_view;
}
void QtWebTab::load(const QUrl& url)
{
    QUrl to = url;
    m_plain = QUrl();
    if (Settings::on("PreferSecure") && Address::couldBeSecure(url) && !plainSites().contains(url.host()))
    {
        to.setScheme(QStringLiteral("https"));
        m_plain = url;
    }
    m_page->load(to);
}
void QtWebTab::back()
{
    m_page->triggerAction(QWebEnginePage::Back);
}
void QtWebTab::forward()
{
    m_page->triggerAction(QWebEnginePage::Forward);
}
void QtWebTab::reloadUnblocked()
{
    m_filters = UnblockedNext;
    m_page->triggerAction(QWebEnginePage::Reload);
}
void QtWebTab::reload(bool fromScratch)
{
    if (m_shown != AWebsite)
    {
        load(m_shownFor);
        return;
    }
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
    if (m_shown != AWebsite)
        return m_shownFor;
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
    return m_view->isVisible() ? m_view->grab().toImage() : m_kept.image();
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
