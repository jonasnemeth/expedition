// GTK's headers first, see WebKitView.cpp.
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>

#include "WebKitBackend.h"

#include "Address.h"
#include "AquaFileDialog.h"
#include "AquaWidgets.h"
#include "Blocker.h"
#include "Danger.h"
#include "DirectSurface.h"
#include "Prompt.h"
#include "Layout.h"
#include "Reader.h"
#include "Settings.h"
#include "WebKitView.h"

#include <QDir>
#include <QFile>
#include <QAbstractEventDispatcher>
#include <QApplication>
#include <QClipboard>
#include <QMenu>
#include <QPixmap>
#include <QPrinter>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>
#include <QUuid>
#include <functional>
#include <memory>
#include <drm/drm.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <unistd.h>

static constexpr int sleepAfterMinutes = 20;

static QString text(const char* s)
{
    return QString::fromUtf8(s);
}

// Holds on to a GObject for as long as a lambda that needs it later.
template <typename T> static std::shared_ptr<T> hold(T* object)
{
    g_object_ref(object);
    return std::shared_ptr<T>(object, [](T* o) { g_object_unref(o); });
}

static WebKitTab* tabOf(gpointer data)
{
    return static_cast<WebKitTab*>(data);
}

// --- What a page asks for -------------------------------------------------------
// WebKit calls these from the middle of its own work, and each question to the
// user runs an event loop. So they're asked a moment later, and only if the tab
// is still there.
static void later(WebKitTab* tab, const std::function<void()>& what)
{
    QTimer::singleShot(0, tab, [tab, what] {
        const QPointer<WebKitTab> alive(tab);
        const bool hadFocus = tab->widget()->hasFocus();
        what();
        if (alive && hadFocus && alive->widget()->isVisible() && !QApplication::activePopupWidget())
            alive->widget()->setFocus();
    });
}

static gboolean onBadCertificate(
    WebKitWebView*, const gchar* uri, GTlsCertificate* certificate, GTlsCertificateFlags problems, gpointer data)
{
    if (!tabOf(data)->fallBack(QUrl(text(uri))))
        tabOf(data)->warnOfCertificate(QUrl(text(uri)), certificate, int(problems));
    return TRUE;
}

static gboolean onFailure(WebKitWebView*, WebKitLoadEvent, const gchar* uri, GError* error, gpointer data)
{
    // Not failures: the user stopped it, or it became a download or another tab.
    if (g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED) ||
        g_error_matches(error, WEBKIT_POLICY_ERROR, WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE))
        return TRUE;
    const QUrl url(text(uri));
    if (tabOf(data)->fallBack(url))
        return TRUE;
    const QString site = Address::site(url);
    QString title = WebKitTab::tr("%1 Can’t Open the Page").arg(QApplication::applicationDisplayName());
    QString reason;
    if (error->domain == G_RESOLVER_ERROR)
    {
        title = WebKitTab::tr("%1 Can’t Find the Server").arg(QApplication::applicationDisplayName());
        reason = WebKitTab::tr("The page can’t be opened because the server “%1” can’t be found.").arg(site);
    }
    else if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CONNECTION_REFUSED) ||
             g_error_matches(error, G_IO_ERROR, G_IO_ERROR_HOST_UNREACHABLE))
    {
        title = WebKitTab::tr("%1 Can’t Connect to the Server").arg(QApplication::applicationDisplayName());
        reason =
            WebKitTab::tr("The page can’t be opened because the server “%1” doesn’t accept the connection.").arg(site);
    }
    else if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT))
    {
        reason = WebKitTab::tr("The page can’t be opened because the server “%1” is not responding.").arg(site);
    }
    else if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NETWORK_UNREACHABLE))
    {
        title = WebKitTab::tr("You Are Not Connected to the Internet");
        reason = WebKitTab::tr("This page can’t be displayed because your computer is currently offline.");
    }
    else
    {
        reason = WebKitTab::tr("The page “%1” can’t be opened. The error is: “%2”")
                     .arg(url.toDisplayString(), text(error->message));
    }
    if (Layout::current().classicErrors)
    {
        // As Safari 7 puts it.
        const QString app = QApplication::applicationDisplayName();
        const bool lost = error->domain == G_RESOLVER_ERROR;
        const QString address = url.toDisplayString();
        if (lost)
        {
            title = WebKitTab::tr("%1 can’t find the server").arg(app);
            reason = WebKitTab::tr("%1 can’t open the page “%2” because %1 can’t find the server “%3”.")
                         .arg(app, address, site);
        }
        else if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CONNECTION_REFUSED) ||
                 g_error_matches(error, G_IO_ERROR, G_IO_ERROR_HOST_UNREACHABLE))
        {
            title = WebKitTab::tr("%1 can’t connect to the server").arg(app);
            reason = WebKitTab::tr("%1 can’t open the page “%2” because %1 can’t connect to the server “%3”.")
                         .arg(app, address, site);
        }
        else if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT))
        {
            title = WebKitTab::tr("%1 can’t open the page").arg(app);
            reason = WebKitTab::tr("%1 can’t open the page “%2” because the server where this page is located isn’t "
                                   "responding.")
                         .arg(app, address);
        }
    }
    tabOf(data)->explainFailure(url, title, reason);
    return TRUE;
}

static gboolean onPermission(WebKitWebView* web, WebKitPermissionRequest* request, gpointer data)
{
    QString what;
    if (WEBKIT_IS_GEOLOCATION_PERMISSION_REQUEST(request) && Settings::on("AskForLocation"))
    {
        what = WebKitTab::tr("use your location");
    }
    else if (WEBKIT_IS_NOTIFICATION_PERMISSION_REQUEST(request) && Settings::on("AskForNotifications"))
    {
        what = WebKitTab::tr("send you notifications");
    }
    else if (WEBKIT_IS_USER_MEDIA_PERMISSION_REQUEST(request) && Settings::on("AskForCamera"))
    {
        auto* media = WEBKIT_USER_MEDIA_PERMISSION_REQUEST(request);
        const bool sound = webkit_user_media_permission_is_for_audio_device(media);
        const bool picture = webkit_user_media_permission_is_for_video_device(media);
        what = sound && picture ? WebKitTab::tr("use your camera and microphone")
               : picture        ? WebKitTab::tr("use your camera")
                                : WebKitTab::tr("use your microphone");
    }
    else
    {
        webkit_permission_request_deny(request);
        return TRUE;
    }
    const QString site = Address::site(QUrl(text(webkit_web_view_get_uri(web))));
    later(tabOf(data), [tab = QPointer<WebKitTab>(tabOf(data)), request = hold(request), site, what] {
        const int button = Aqua::alert(tab->window(), WebKitTab::tr("“%1” would like to %2.").arg(site, what),
            QString(), {WebKitTab::tr("Allow"), WebKitTab::tr("Don’t Allow")}, 1);
        if (button == 0)
            webkit_permission_request_allow(request.get());
        else
            webkit_permission_request_deny(request.get());
    });
    return TRUE;
}

static gboolean onLogin(WebKitWebView*, WebKitAuthenticationRequest* request, gpointer data)
{
    const WebKitAuthenticationScheme scheme = webkit_authentication_request_get_scheme(request);
    if (scheme == WEBKIT_AUTHENTICATION_SCHEME_CLIENT_CERTIFICATE_REQUESTED ||
        scheme == WEBKIT_AUTHENTICATION_SCHEME_CLIENT_CERTIFICATE_PIN_REQUESTED)
    {
        webkit_authentication_request_cancel(request);
        return TRUE;
    }
    later(tabOf(data), [tab = QPointer<WebKitTab>(tabOf(data)), request = hold(request)] {
        const auto entered = prompt(tab->window(),
            WebKitTab::tr("%1 asks for a name and a password.")
                .arg(text(webkit_authentication_request_get_host(request.get()))),
            {{WebKitTab::tr("Name:"), {}, false}, {WebKitTab::tr("Password:"), {}, true}}, WebKitTab::tr("Log In"));
        if (entered)
        {
            WebKitCredential* login = webkit_credential_new(entered->at(0).toUtf8().constData(),
                entered->at(1).toUtf8().constData(), WEBKIT_CREDENTIAL_PERSISTENCE_FOR_SESSION);
            webkit_authentication_request_authenticate(request.get(), login);
            webkit_credential_free(login);
        }
        else
        {
            webkit_authentication_request_cancel(request.get());
        }
    });
    return TRUE;
}

static gboolean onScriptDialog(WebKitWebView* web, WebKitScriptDialog* dialog, gpointer data)
{
    webkit_script_dialog_ref(dialog);
    const std::shared_ptr<WebKitScriptDialog> kept(dialog, [](WebKitScriptDialog* d) {
        webkit_script_dialog_close(d);
        webkit_script_dialog_unref(d);
    });
    const QString site = Address::site(QUrl(text(webkit_web_view_get_uri(web))));
    later(tabOf(data), [tab = QPointer<WebKitTab>(tabOf(data)), kept, site] {
        WebKitScriptDialog* d = kept.get();
        const QString message = text(webkit_script_dialog_get_message(d));
        const QString from = WebKitTab::tr("“%1” says:").arg(site);
        const QStringList choice = {WebKitTab::tr("OK"), WebKitTab::tr("Cancel")};
        switch (webkit_script_dialog_get_dialog_type(d))
        {
        case WEBKIT_SCRIPT_DIALOG_ALERT:
            Aqua::alert(tab->window(), from, message.toHtmlEscaped(), {choice.first()}, 0);
            break;
        case WEBKIT_SCRIPT_DIALOG_CONFIRM:
            webkit_script_dialog_confirm_set_confirmed(
                d, Aqua::alert(tab->window(), from, message.toHtmlEscaped(), choice, 1) == 0);
            break;
        case WEBKIT_SCRIPT_DIALOG_BEFORE_UNLOAD_CONFIRM:
            webkit_script_dialog_confirm_set_confirmed(d, Aqua::alert(tab->window(), WebKitTab::tr("Leave this page?"),
                                                              WebKitTab::tr("What you entered may not be saved."),
                                                              {WebKitTab::tr("Leave"), WebKitTab::tr("Stay")}, 1) == 0);
            break;
        case WEBKIT_SCRIPT_DIALOG_PROMPT: {
            const auto entered = prompt(tab->window(), from + QLatin1Char('\n') + message,
                {{QString(), text(webkit_script_dialog_prompt_get_default_text(d)), false}}, choice.first());
            if (entered)
                webkit_script_dialog_prompt_set_text(d, entered->first().toUtf8().constData());
            break;
        }
        }
    });
    return TRUE;
}

static gboolean onFileChooser(WebKitWebView*, WebKitFileChooserRequest* request, gpointer data)
{
    later(tabOf(data), [tab = QPointer<WebKitTab>(tabOf(data)), request = hold(request)] {
        QStringList files;
        if (webkit_file_chooser_request_get_select_multiple(request.get()))
        {
            files = Aqua::getOpenFileNames(tab->window(), WebKitTab::tr("Choose Files"));
        }
        else
        {
            const QString file = Aqua::getOpenFileName(tab->window(), WebKitTab::tr("Choose File"));
            if (!file.isEmpty())
                files << file;
        }
        if (files.isEmpty())
        {
            webkit_file_chooser_request_cancel(request.get());
            return;
        }
        QList<QByteArray> names;
        QList<const char*> list;
        for (const QString& f : files)
            names << QFile::encodeName(f);
        for (const QByteArray& n : names)
            list << n.constData();
        list << nullptr;
        webkit_file_chooser_request_select_files(request.get(), list.constData());
    });
    return TRUE;
}

// --- Menus ----------------------------------------------------------------------

static void fillMenu(
    QMenu* menu, WebKitContextMenu* source, const std::shared_ptr<WebKitHitTestResult>& hit, WebKitTab* tab)
{
    for (GList* l = webkit_context_menu_get_items(source); l; l = l->next)
    {
        auto* item = WEBKIT_CONTEXT_MENU_ITEM(l->data);
        if (webkit_context_menu_item_is_separator(item))
        {
            menu->addSeparator();
            continue;
        }
        GAction* action = webkit_context_menu_item_get_gaction(item);
        const WebKitContextMenuAction stock = webkit_context_menu_item_get_stock_action(item);
        gchar* label = nullptr;
        // WebKit has no way to ask an item for its text but this one.
        if (GtkAction* old = ([&] {
            G_GNUC_BEGIN_IGNORE_DEPRECATIONS return webkit_context_menu_item_get_action(item);
            G_GNUC_END_IGNORE_DEPRECATIONS
        }()))
            g_object_get(old, "label", &label, nullptr);
        QString title = text(label);
        g_free(label);
        title.replace(QLatin1Char('_'), QLatin1String());
        switch (stock)
        {
        case WEBKIT_CONTEXT_MENU_ACTION_OPEN_LINK_IN_NEW_WINDOW:
            menu->addAction(WebKitTab::tr("Open Link in New Tab"), tab,
                [tab, hit] { tab->open(QUrl(text(webkit_hit_test_result_get_link_uri(hit.get()))), true); });
            continue;
        case WEBKIT_CONTEXT_MENU_ACTION_COPY_LINK_TO_CLIPBOARD:
            menu->addAction(title, tab,
                [hit] { QApplication::clipboard()->setText(text(webkit_hit_test_result_get_link_uri(hit.get()))); });
            continue;
        case WEBKIT_CONTEXT_MENU_ACTION_COPY_IMAGE_URL_TO_CLIPBOARD:
            menu->addAction(title, tab,
                [hit] { QApplication::clipboard()->setText(text(webkit_hit_test_result_get_image_uri(hit.get()))); });
            continue;
        case WEBKIT_CONTEXT_MENU_ACTION_INPUT_METHODS:
        case WEBKIT_CONTEXT_MENU_ACTION_UNICODE:
        case WEBKIT_CONTEXT_MENU_ACTION_INSERT_EMOJI:
        case WEBKIT_CONTEXT_MENU_ACTION_FONT_MENU:
            continue; // GTK's own menus, which have no window to open from
        default:
            break;
        }
        if (WebKitContextMenu* below = webkit_context_menu_item_get_submenu(item))
        {
            fillMenu(menu->addMenu(title), below, hit, tab);
            continue;
        }
        if (!action || title.isEmpty())
            continue;
        QAction* a = menu->addAction(title, tab, [action = hold(action)] { g_action_activate(action.get(), nullptr); });
        a->setEnabled(g_action_get_enabled(action));
    }
}

static gboolean onContextMenu(
    WebKitWebView*, WebKitContextMenu* source, GdkEvent*, WebKitHitTestResult* hit, gpointer data)
{
    WebKitTab* tab = tabOf(data);
    auto* menu = new QMenu(tab->widget());
    menu->setAttribute(Qt::WA_DeleteOnClose);
    fillMenu(menu, source, hold(hit), tab);
    if (menu->isEmpty())
        delete menu;
    else
        later(tab, [menu = QPointer<QMenu>(menu), at = QCursor::pos()] {
            if (menu)
                menu->popup(at);
        });
    return TRUE;
}

// The list of a page's <select>.
static gboolean onOptionMenu(WebKitWebView*, WebKitOptionMenu* source, GdkEvent*, GdkRectangle* field, gpointer data)
{
    WebKitTab* tab = tabOf(data);
    auto* menu = new QMenu(tab->widget());
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setMinimumWidth(field->width);
    const std::shared_ptr<WebKitOptionMenu> kept = hold(source);
    QAction* selected = nullptr;
    for (guint i = 0; i < webkit_option_menu_get_n_items(source); ++i)
    {
        WebKitOptionMenuItem* item = webkit_option_menu_get_item(source, i);
        QAction* a = menu->addAction(
            text(webkit_option_menu_item_get_label(item)).replace(QLatin1Char('&'), QStringLiteral("&&")), tab,
            [kept, i] { webkit_option_menu_activate_item(kept.get(), i); });
        a->setEnabled(webkit_option_menu_item_is_enabled(item) && !webkit_option_menu_item_is_group_label(item));
        if (webkit_option_menu_item_is_selected(item))
        {
            a->setCheckable(true);
            a->setChecked(true);
            selected = a;
        }
    }
    // Closed after the choice is passed on: triggered comes after aboutToHide.
    QObject::connect(menu, &QObject::destroyed, tab, [kept] { webkit_option_menu_close(kept.get()); });
    g_signal_connect_data(source, "close", G_CALLBACK(+[](WebKitOptionMenu*, gpointer m) {
        auto* menu = static_cast<QPointer<QMenu>*>(m);
        if (*menu)
            (*menu)->close();
    }),
        new QPointer<QMenu>(menu), +[](gpointer m, GClosure*) { delete static_cast<QPointer<QMenu>*>(m); },
        GConnectFlags(0));
    const QPoint below = tab->widget()->mapToGlobal(QPoint(field->x, field->y + field->height));
    later(tab, [menu = QPointer<QMenu>(menu), below, selected] {
        if (menu)
            menu->popup(below, selected && menu->actions().size() < 2 ? selected : nullptr);
    });
    return TRUE;
}

// --- Loading and opening ----------------------------------------------------------

// Where a click on a link leads: here, or as the Tabs preferences explain it.
struct Where
{
    bool elsewhere = false;
    bool behind = false;
    bool window = false;
};

static Where whereTo(WebKitNavigationAction* action)
{
    const guint keys = webkit_navigation_action_get_modifiers(action);
    const bool middle = webkit_navigation_action_get_mouse_button(action) == 2;
    if (!middle && !(keys & GDK_CONTROL_MASK)) // ⌘ is Ctrl to the programs
        return {};
    Where w;
    w.elsewhere = true;
    // Shift turns round what's set for new tabs, Option what's set for the click.
    w.behind = bool(keys & GDK_SHIFT_MASK) == Settings::on("SwitchToNewTabs");
    w.window = !middle && bool(keys & GDK_MOD1_MASK) == Settings::on("CommandClickTabs");
    return w;
}

// Websites the user went on to although nobody vouches for them: never with a lock.
static QSet<QString>& unproven()
{
    static QSet<QString> sites;
    return sites;
}

// Websites without https, found out since the browser started.
static QSet<QString>& plainSites()
{
    static QSet<QString> sites;
    return sites;
}

static gboolean onDecide(WebKitWebView*, WebKitPolicyDecision* decision, WebKitPolicyDecisionType type, gpointer data)
{
    if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE)
    {
        auto* response = WEBKIT_RESPONSE_POLICY_DECISION(decision);
        if (webkit_response_policy_decision_is_mime_type_supported(response))
            return FALSE;
        webkit_policy_decision_download(decision);
        return TRUE;
    }
    if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION)
        return FALSE;
    // A page's sound and films are decided along with where it leads.
    auto goAhead = [decision] {
        const QString rule = Settings::text("Autoplay");
        WebKitWebsitePolicies* policies = webkit_website_policies_new_with_policies("autoplay",
            rule == QLatin1String("always")  ? WEBKIT_AUTOPLAY_ALLOW
            : rule == QLatin1String("never") ? WEBKIT_AUTOPLAY_DENY
                                             : WEBKIT_AUTOPLAY_ALLOW_WITHOUT_SOUND,
            nullptr);
        webkit_policy_decision_use_with_policies(decision, policies);
        g_object_unref(policies);
        return TRUE;
    };
    WebKitNavigationAction* action =
        webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
    const QUrl target(text(webkit_uri_request_get_uri(webkit_navigation_action_get_request(action))));
    if (target.scheme() == QLatin1String("expedition"))
    {
        webkit_policy_decision_ignore(decision);
        later(tabOf(data), [tab = tabOf(data), target] { tab->answerNotice(target); });
        return TRUE;
    }
    // Also for a frame in a page: then the page itself isn't to be trusted.
    if (Danger::instance().knows(target))
    {
        webkit_policy_decision_ignore(decision);
        later(tabOf(data), [tab = tabOf(data), target] { tab->warnOfFraud(target); });
        return TRUE;
    }
    if (webkit_navigation_action_get_navigation_type(action) != WEBKIT_NAVIGATION_TYPE_LINK_CLICKED)
        return goAhead();
    const QUrl& url = target;
    if (const Where w = whereTo(action); w.elsewhere)
    {
        webkit_policy_decision_ignore(decision);
        later(tabOf(data), [tab = tabOf(data), url, w] { tab->open(url, w.behind, w.window); });
        return TRUE;
    }
    // From a page without https the link may be in a frame, which would then take
    // the whole tab; so only from one with it.
    if (Settings::on("PreferSecure") && Address::couldBeSecure(url) && !plainSites().contains(url.host()) &&
        tabOf(data)->url().scheme() == QLatin1String("https") &&
        !qstrcmp(webkit_uri_request_get_http_method(webkit_navigation_action_get_request(action)), "GET"))
    {
        webkit_policy_decision_ignore(decision);
        later(tabOf(data), [tab = tabOf(data), url] { tab->load(url); });
        return TRUE;
    }
    static const QStringList forOthers = {
        QStringLiteral("mailto"), QStringLiteral("tel"), QStringLiteral("sms"), QStringLiteral("webcal")};
    if (forOthers.contains(url.scheme()))
    {
        webkit_policy_decision_ignore(decision);
        gtk_show_uri_on_window(
            nullptr, url.toString(QUrl::FullyEncoded).toUtf8().constData(), GDK_CURRENT_TIME, nullptr);
        return TRUE;
    }
    return goAhead();
}

static GtkWidget* onCreate(WebKitWebView* web, WebKitNavigationAction* action, gpointer data)
{
    WebKitTab* opener = tabOf(data);
    auto* tab = static_cast<WebKitTab*>(opener->engine()->createTabFrom(web, opener->isPrivate()));
    const Where w = whereTo(action);
    // A window with a size of its own is a dialog of sorts; all else is a tab.
    g_signal_connect(tab->web(), "ready-to-show", G_CALLBACK(+[](WebKitWebView* web, gpointer) {
        GdkRectangle r;
        webkit_window_properties_get_geometry(webkit_web_view_get_window_properties(web), &r);
        g_object_set_data(G_OBJECT(web), "own-window", GINT_TO_POINTER(r.width > 0 && r.height > 0));
    }),
        nullptr);
    later(opener, [opener, tab, w] {
        const QString rule = Settings::text("TabsInsteadOfWindows");
        const bool sized = g_object_get_data(G_OBJECT(tab->web()), "own-window") != nullptr;
        const bool window =
            w.elsewhere ? w.window : rule == QLatin1String("never") || (rule == QLatin1String("auto") && sized);
        emit opener->tabOpened(tab, w.behind, window);
    });
    return GTK_WIDGET(tab->web());
}

static void onLoad(WebKitWebView*, WebKitLoadEvent event, gpointer data)
{
    if (event == WEBKIT_LOAD_STARTED || event == WEBKIT_LOAD_REDIRECTED)
        tabOf(data)->applyFilters(event == WEBKIT_LOAD_STARTED);
    if (event == WEBKIT_LOAD_STARTED)
        tabOf(data)->beginPage();
    if (event == WEBKIT_LOAD_STARTED)
        tabOf(data)->setLoading(true);
    else if (event == WEBKIT_LOAD_FINISHED)
        tabOf(data)->setLoading(false);
    emit tabOf(data)->urlChanged();
}

bool WebKitTab::mayRestart()
{
    static constexpr qint64 pauseMs = 5000;
    const bool soon = m_crashed.isValid() && m_crashed.elapsed() < pauseMs;
    m_crashed.start();
    return !soon;
}

static void onCrash(WebKitWebView* web, WebKitWebProcessTerminationReason reason, gpointer data)
{
    if (tabOf(data)->asleep())
        return;
    tabOf(data)->setLoading(false);
    const bool tooLarge = reason == WEBKIT_WEB_PROCESS_EXCEEDED_MEMORY_LIMIT;
    qWarning("Expedition: a page's process ended: %s", tooLarge ? "it reached the memory limit" : "it crashed");
    // The note needs a new process. If that one ends right away as well, another
    // would too, and starting them without end would bring the computer down.
    if (!tabOf(data)->mayRestart())
        return;
    tabOf(data)->explainFailure(QUrl(text(webkit_web_view_get_uri(web))),
        tooLarge ? WebKitTab::tr("This Page Was Closed") : WebKitTab::tr("This Page Crashed"),
        tooLarge ? WebKitTab::tr("It used too much memory.") : WebKitTab::tr("A problem occurred with this webpage."));
}

static void onHover(WebKitWebView*, WebKitHitTestResult* hit, guint, gpointer data)
{
    WebKitTab* tab = tabOf(data);
    const bool link = webkit_hit_test_result_context_is_link(hit);
    const QString address = link ? text(webkit_hit_test_result_get_link_uri(hit)) : QString();
    // The buttons on the browser's own pages aren't links to anyone.
    emit tab->linkHovered(address.startsWith(QLatin1String("expedition:")) ? QString() : address);
}

// --- The engine -------------------------------------------------------------------

// How much memory a page may take. Well before the limit it gives back what it can;
// at the limit it's ended, with a note in its place, before it takes the whole
// computer down.
static WebKitMemoryPressureSettings* restraint()
{
    static WebKitMemoryPressureSettings* settings = [] {
        static constexpr qint64 most = 4096;
        const qint64 installed = qint64(sysconf(_SC_PHYS_PAGES)) * sysconf(_SC_PAGESIZE) / (1024 * 1024);
        WebKitMemoryPressureSettings* s = webkit_memory_pressure_settings_new();
        webkit_memory_pressure_settings_set_memory_limit(s, guint(qBound<qint64>(1024, installed / 4, most)));
        webkit_memory_pressure_settings_set_conservative_threshold(s, 0.3);
        webkit_memory_pressure_settings_set_strict_threshold(s, 0.5);
        webkit_memory_pressure_settings_set_kill_threshold(s, 1.0);
        webkit_memory_pressure_settings_set_poll_interval(s, 5);
        return s;
    }();
    return settings;
}

// Mesa's driver for Apple's chips can call itself without end when WebKit paints
// pages with it ("u_blitter: Caught recursion"), until the page's process dies.
// Pictures and videos trigger it. There, the processor paints; the graphics chip
// still puts the painted parts together, so scrolling stays with it.
static bool onAppleGraphics()
{
    const QStringList nodes = QDir(QStringLiteral("/dev/dri")).entryList({QStringLiteral("renderD*")}, QDir::System);
    for (const QString& node : nodes)
    {
        const int fd = open(QFile::encodeName(QStringLiteral("/dev/dri/") + node).constData(), O_RDWR | O_CLOEXEC);
        if (fd < 0)
            continue;
        char name[32] = {};
        drm_version version = {};
        version.name = name;
        version.name_len = sizeof(name) - 1;
        const bool known = ioctl(fd, DRM_IOCTL_VERSION, &version) == 0;
        close(fd);
        if (known && !qstrcmp(name, "asahi"))
            return true;
    }
    return false;
}

WebKitBackend::WebKitBackend(QObject* parent) : WebEngine(parent)
{
    // Most attacks on browsers go through the parts that turn scripts into machine
    // code while they run.
    if (Settings::on("Lockdown"))
        qputenv("JSC_useJIT", "false");
    // A page's process that crashes would leave its whole memory on the disk, a
    // hundred megabytes each time. Set this to look into a crash.
    if (!qEnvironmentVariableIsSet("EXPEDITION_KEEP_DUMPS"))
    {
        rlimit limit = {};
        if (getrlimit(RLIMIT_CORE, &limit) == 0)
        {
            limit.rlim_cur = 0;
            setrlimit(RLIMIT_CORE, &limit);
        }
    }
    if (onAppleGraphics() && !qEnvironmentVariableIsSet("WEBKIT_SKIA_ENABLE_CPU_RENDERING"))
        qputenv("WEBKIT_SKIA_ENABLE_CPU_RENDERING", "1");
    // Without a surface of its own, a page has to get from GTK's side to Qt's in
    // ordinary memory. Slower, but it works everywhere.
    const bool direct = DirectSurface::lendConnection();
    if (!direct && !qEnvironmentVariableIsSet("WEBKIT_DMABUF_RENDERER_FORCE_SHM"))
        qputenv("WEBKIT_DMABUF_RENDERER_FORCE_SHM", "1");
    gtk_disable_setlocale(); // Qt has set it, with the numbers it needs
    if (!gtk_init_check(nullptr, nullptr))
        qFatal("GTK can't reach the display, and WebKit needs it.");
    DirectSurface::connectionLent();
    // On X11 GDK ends the program at any error, even one of Qt's that Qt expects.
    if (QGuiApplication::platformName() == QLatin1String("xcb"))
    {
        G_GNUC_BEGIN_IGNORE_DEPRECATIONS
        gdk_error_trap_push();
        G_GNUC_END_IGNORE_DEPRECATIONS
    }
    // The middle button opens links here; it isn't for pasting what's selected.
    g_object_set(gtk_settings_get_default(), "gtk-enable-primary-paste", FALSE, nullptr);
    WebKitView::joinClipboards();
    // Qt usually runs on GLib's main loop, and WebKit's work is done along with
    // Qt's. A Qt built without GLib needs a push.
    if (!QByteArray(QAbstractEventDispatcher::instance()->metaObject()->className()).contains("Glib"))
    {
        auto* turn = new QTimer(this);
        connect(turn, &QTimer::timeout, this, [] {
            while (g_main_context_iteration(nullptr, FALSE))
            {
            }
        });
        turn->start(8);
    }

    const QByteArray data = QFile::encodeName(
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/WebKit"));
    const QByteArray cache =
        QFile::encodeName(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/WebKit"));
    WebKitWebsiteDataManager* store = webkit_website_data_manager_new(
        "base-data-directory", data.constData(), "base-cache-directory", cache.constData(), nullptr);
    m_context = WEBKIT_WEB_CONTEXT(g_object_new(
        WEBKIT_TYPE_WEB_CONTEXT, "website-data-manager", store, "memory-pressure-settings", restraint(), nullptr));
    g_object_unref(store);
    webkit_cookie_manager_set_persistent_storage(webkit_web_context_get_cookie_manager(m_context),
        (data + "/cookies.sqlite").constData(), WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
    webkit_web_context_set_favicon_database_directory(m_context, (cache + "/icons").constData());
    setUp(m_context);

    m_store = webkit_user_content_filter_store_new(
        QFile::encodeName(Blocker::folder() + QStringLiteral("/rules")).constData());
    connect(&Blocker::instance(), &Blocker::prepared, this, &WebKitBackend::loadFilters);
    loadFilters();
}

bool WebKitBackend::keepFilters(const QString& folder, const QByteArray& name, const QByteArray& rules)
{
    struct Turn
    {
        GMainLoop* loop;
        bool done = false;
    } turn{g_main_loop_new(nullptr, FALSE)};
    WebKitUserContentFilterStore* store =
        webkit_user_content_filter_store_new(QFile::encodeName(folder + QStringLiteral("/rules")).constData());
    GBytes* bytes = g_bytes_new_static(rules.constData(), gsize(rules.size()));
    webkit_user_content_filter_store_save(
        store, name.constData(), bytes, nullptr, [](GObject* source, GAsyncResult* result, gpointer data) {
        GError* error = nullptr;
        if (WebKitUserContentFilter* filter =
                webkit_user_content_filter_store_save_finish(WEBKIT_USER_CONTENT_FILTER_STORE(source), result, &error))
        {
            webkit_user_content_filter_unref(filter);
            static_cast<Turn*>(data)->done = true;
        }
        else
        {
            qWarning("Expedition: WebKit refused the filters: %s", error->message);
            g_error_free(error);
        }
        g_main_loop_quit(static_cast<Turn*>(data)->loop);
    }, &turn);
    g_main_loop_run(turn.loop);
    g_main_loop_unref(turn.loop);
    g_bytes_unref(bytes);
    g_object_unref(store);
    return turn.done;
}

void WebKitBackend::loadFilters()
{
    // All of them or none: an exception and what it's from may be in different sets.
    struct Round
    {
        WebKitBackend* engine;
        qsizetype waiting;
        QList<WebKitUserContentFilter*> filters;
    };
    const QStringList names = Blocker::instance().sets();
    if (names.isEmpty())
        return;
    auto* round = new Round{this, names.size(), {}};
    for (const QString& name : names)
        webkit_user_content_filter_store_load(
            m_store, name.toLatin1().constData(), nullptr, [](GObject* source, GAsyncResult* result, gpointer data) {
            auto* round = static_cast<Round*>(data);
            if (WebKitUserContentFilter* filter = webkit_user_content_filter_store_load_finish(
                    WEBKIT_USER_CONTENT_FILTER_STORE(source), result, nullptr))
                round->filters << filter;
            if (--round->waiting > 0)
                return;
            WebKitBackend* engine = round->engine;
            const QList<WebKitUserContentFilter*> old = std::exchange(engine->m_filters, round->filters);
            for (WebKitTab* tab : std::as_const(engine->m_tabs))
                tab->applyFilters(false);
            for (WebKitUserContentFilter* filter : old)
                webkit_user_content_filter_unref(filter);
            delete round;
        }, round);
}

WebKitBackend::~WebKitBackend()
{
    if (m_privateContext)
        g_object_unref(m_privateContext);
    g_object_unref(m_context);
    for (WebKitUserContentFilter* filter : std::as_const(m_filters))
        webkit_user_content_filter_unref(filter);
    g_object_unref(m_store);
}

QString WebKitBackend::name() const
{
    return QStringLiteral("WebKitGTK %1.%2.%3")
        .arg(webkit_get_major_version())
        .arg(webkit_get_minor_version())
        .arg(webkit_get_micro_version());
}

// WebKit ends the whole program if the kernel won't let it lock a page away, so
// that's tried first.
static bool canLockAway()
{
    static const bool can = [] {
        if (qEnvironmentVariableIsSet("EXPEDITION_NO_SANDBOX"))
            return false;
        QProcess trial;
        trial.start(QStringLiteral("bwrap"), {QStringLiteral("--unshare-all"), QStringLiteral("--ro-bind"),
                                                 QStringLiteral("/"), QStringLiteral("/"), QStringLiteral("true")});
        const bool works =
            trial.waitForFinished(3000) && trial.exitStatus() == QProcess::NormalExit && trial.exitCode() == 0;
        if (!works)
            qWarning("Pages run without a sandbox: bubblewrap is missing or may not make user namespaces.");
        return works;
    }();
    return can;
}

bool WebKitBackend::locksAway() const
{
    return canLockAway();
}

void WebKitBackend::setUp(WebKitWebContext* context)
{
    apply(context);
    // Pages run locked away from the user's files. Off only for finding faults.
    if (canLockAway())
        webkit_web_context_set_sandbox_enabled(context, TRUE);
    g_signal_connect(context, "download-started",
        G_CALLBACK(+[](WebKitWebContext*, WebKitDownload* download, gpointer engine) {
        static_cast<WebKitBackend*>(engine)->addDownload(download);
    }),
        this);
}

WebKitWebContext* WebKitBackend::context(bool isPrivate)
{
    if (!isPrivate)
        return m_context;
    if (!m_privateContext)
    {
        WebKitWebsiteDataManager* store = webkit_website_data_manager_new_ephemeral(); // nothing reaches the disk
        m_privateContext = WEBKIT_WEB_CONTEXT(g_object_new(
            WEBKIT_TYPE_WEB_CONTEXT, "website-data-manager", store, "memory-pressure-settings", restraint(), nullptr));
        g_object_unref(store);
        setUp(m_privateContext);
    }
    return m_privateContext;
}

WebTab* WebKitBackend::wrap(WebKitWebView* view, bool isPrivate, QObject* parent)
{
    WebKitSettings* s = webkit_web_view_get_settings(view);
    webkit_settings_set_enable_developer_extras(s, FALSE); // its window is GTK's
    webkit_settings_set_enable_smooth_scrolling(s, TRUE);
    webkit_settings_set_enable_back_forward_navigation_gestures(s, TRUE);
    webkit_settings_set_enable_media_stream(s, TRUE);
    webkit_settings_set_javascript_can_access_clipboard(s, FALSE);
    apply(view);
    webkit_web_view_set_zoom_level(view, Settings::number("PageZoom") / 100.0);
    auto* tab = new WebKitTab(this, view, isPrivate, parent);
    m_tabs << tab;
    tab->applyFilters(false);
    connect(tab, &QObject::destroyed, this, [this, tab] { m_tabs.removeOne(tab); });
    if (isPrivate)
    {
        ++m_privateTabs;
        // With the last private tab gone, its cookies and logins go as well.
        connect(tab, &QObject::destroyed, this, [this] {
            if (--m_privateTabs > 0)
                return;
            g_object_unref(m_privateContext);
            m_privateContext = nullptr;
        });
    }
    return tab;
}

WebTab* WebKitBackend::createTab(bool isPrivate, QObject* parent)
{
    return wrap(WEBKIT_WEB_VIEW(webkit_web_view_new_with_context(context(isPrivate))), isPrivate, parent);
}

WebTab* WebKitBackend::createTabFrom(WebKitWebView* opener, bool isPrivate)
{
    // With filters of its own; they'd be the opener's otherwise.
    WebKitUserContentManager* content = webkit_user_content_manager_new();
    auto* web = g_object_new(WEBKIT_TYPE_WEB_VIEW, "related-view", opener, "settings",
        webkit_web_view_get_settings(opener), "user-content-manager", content, nullptr);
    g_object_unref(content);
    return wrap(WEBKIT_WEB_VIEW(web), isPrivate, nullptr);
}

void WebKitBackend::addDownload(WebKitDownload* download)
{
    auto* item = new WebKitDownloadItem(download, this);
    // The list wants the file's name, which is settled a moment later.
    g_signal_connect(download, "decide-destination",
        G_CALLBACK(+[](WebKitDownload* download, const gchar* suggested, gpointer data) -> gboolean {
        auto* item = static_cast<WebKitDownloadItem*>(data);
        const QString path = WebEngine::downloadPath(text(suggested));
        item->setPath(path);
        const QByteArray name = QFile::encodeName(path);
        // Older versions take an address here, newer ones a path as well.
        gchar* uri = g_filename_to_uri(name.constData(), nullptr, nullptr);
        webkit_download_set_destination(download, uri);
        g_free(uri);
        emit static_cast<WebKitBackend*>(item->parent())->downloadStarted(item);
        return TRUE;
    }),
        item);
}

void WebKitBackend::apply(WebKitWebContext* context)
{
    webkit_website_data_manager_set_itp_enabled(
        webkit_web_context_get_website_data_manager(context), Settings::on("PreventTracking"));
    const QString cookies = Settings::text("Cookies");
    webkit_cookie_manager_set_accept_policy(webkit_web_context_get_cookie_manager(context),
        cookies == QLatin1String("always")  ? WEBKIT_COOKIE_POLICY_ACCEPT_ALWAYS
        : cookies == QLatin1String("never") ? WEBKIT_COOKIE_POLICY_ACCEPT_NEVER
                                            : WEBKIT_COOKIE_POLICY_ACCEPT_NO_THIRD_PARTY);
}

void WebKitBackend::apply(WebKitWebView* web)
{
    WebKitSettings* s = webkit_web_view_get_settings(web);
    webkit_settings_set_enable_javascript(s, Settings::on("JavaScript"));
    webkit_settings_set_javascript_can_open_windows_automatically(s, !Settings::on("BlockPopUps"));
    static const bool locked = Settings::on("Lockdown"); // half of it is set at the start
    webkit_settings_set_enable_webgl(s, !locked);
    webkit_settings_set_enable_webrtc(s, !locked);
    webkit_settings_set_minimum_font_size(s, guint32(Settings::number("SmallestFont")));
}

void WebKitBackend::applySettings()
{
    apply(m_context);
    if (m_privateContext)
        apply(m_privateContext);
    for (WebKitTab* tab : m_tabs)
    {
        apply(tab->web());
        tab->applyFilters(false);
    }
}

void WebKitBackend::clearWebsiteData()
{
    webkit_website_data_manager_clear(
        webkit_web_context_get_website_data_manager(m_context), WEBKIT_WEBSITE_DATA_ALL, 0, nullptr, nullptr, nullptr);
}

// --- A tab ------------------------------------------------------------------------

WebKitTab::WebKitTab(WebKitBackend* engine, WebKitWebView* web, bool isPrivate, QObject* parent)
    : WebTab(parent), m_engine(engine), m_web(WEBKIT_WEB_VIEW(g_object_ref_sink(web))), m_private(isPrivate)
{
    m_view = new WebKitView(m_web);
    m_behind.setSingleShot(true);
    // The variable is for trying it out without the wait.
    const int seconds = qEnvironmentVariableIntValue("EXPEDITION_SLEEP_SECONDS");
    m_behind.setInterval(seconds > 0 ? seconds * 1000 : sleepAfterMinutes * 60 * 1000);
    connect(&m_behind, &QTimer::timeout, this, &WebKitTab::considerSleep);
    connect(m_view, &WebKitView::hidden, &m_behind, qOverload<>(&QTimer::start));
    connect(m_view, &WebKitView::shown, this, &WebKitTab::wake);
    auto notify = [&](const char* signal, void (*slot)(GObject*, GParamSpec*, gpointer)) {
        g_signal_connect(m_web, signal, G_CALLBACK(slot), this);
    };
    notify("notify::uri", +[](GObject*, GParamSpec*, gpointer t) { emit tabOf(t)->urlChanged(); });
    notify("notify::title", +[](GObject*, GParamSpec*, gpointer t) { emit tabOf(t)->titleChanged(); });
    notify("notify::favicon", +[](GObject*, GParamSpec*, gpointer t) { emit tabOf(t)->iconChanged(); });
    notify("notify::estimated-load-progress",
        +[](GObject*, GParamSpec*, gpointer t) { emit tabOf(t)->progressChanged(); });
    g_signal_connect(m_web, "load-changed", G_CALLBACK(onLoad), this);
    g_signal_connect(m_web, "load-failed", G_CALLBACK(onFailure), this);
    g_signal_connect(m_web, "load-failed-with-tls-errors", G_CALLBACK(onBadCertificate), this);
    g_signal_connect(m_web, "web-process-terminated", G_CALLBACK(onCrash), this);
    g_signal_connect(m_web, "mouse-target-changed", G_CALLBACK(onHover), this);
    g_signal_connect(m_web, "decide-policy", G_CALLBACK(onDecide), this);
    g_signal_connect(m_web, "create", G_CALLBACK(onCreate), this);
    g_signal_connect(m_web, "context-menu", G_CALLBACK(onContextMenu), this);
    g_signal_connect(m_web, "show-option-menu", G_CALLBACK(onOptionMenu), this);
    g_signal_connect(m_web, "permission-request", G_CALLBACK(onPermission), this);
    g_signal_connect(m_web, "authenticate", G_CALLBACK(onLogin), this);
    g_signal_connect(m_web, "script-dialog", G_CALLBACK(onScriptDialog), this);
    g_signal_connect(m_web, "run-file-chooser", G_CALLBACK(onFileChooser), this);
    g_signal_connect(
        m_web, "close", G_CALLBACK(+[](WebKitWebView*, gpointer t) { emit tabOf(t)->closeRequested(); }), this);
    g_signal_connect(m_web, "print", G_CALLBACK(+[](WebKitWebView*, WebKitPrintOperation*, gpointer t) -> gboolean {
        emit tabOf(t)->printRequested();
        return TRUE;
    }),
        this);
    g_signal_connect(m_web, "enter-fullscreen", G_CALLBACK(+[](WebKitWebView*, gpointer t) -> gboolean {
        tabOf(t)->setFullScreen(true);
        return TRUE; // GTK would fix the size of its window
    }),
        this);
    g_signal_connect(m_web, "leave-fullscreen", G_CALLBACK(+[](WebKitWebView*, gpointer t) -> gboolean {
        tabOf(t)->setFullScreen(false);
        return TRUE;
    }),
        this);
    WebKitFindController* finder = webkit_web_view_get_find_controller(m_web);
    g_signal_connect(finder, "found-text",
        G_CALLBACK(+[](WebKitFindController*, guint, gpointer t) { emit tabOf(t)->found(true); }), this);
    g_signal_connect(finder, "failed-to-find-text",
        G_CALLBACK(+[](WebKitFindController*, gpointer t) { emit tabOf(t)->found(false); }), this);
}

WebKitTab::~WebKitTab()
{
    g_signal_handlers_disconnect_by_data(webkit_web_view_get_find_controller(m_web), this);
    g_signal_handlers_disconnect_by_data(m_web, this);
    if (m_asleep)
        webkit_web_view_session_state_unref(m_asleep);
    delete m_view;
    g_object_unref(m_web);
}

QWidget* WebKitTab::widget()
{
    return m_view;
}
QWidget* WebKitTab::window() const
{
    return m_view ? m_view->window() : nullptr;
}

bool WebKitTab::isUnproven() const
{
    return url().scheme() == QLatin1String("https") && unproven().contains(url().host());
}

void WebKitTab::load(const QUrl& url)
{
    QUrl to = url;
    m_plain = QUrl();
    if (Settings::on("PreferSecure") && Address::couldBeSecure(url) && !plainSites().contains(url.host()))
    {
        to.setScheme(QStringLiteral("https"));
        m_plain = url;
    }
    webkit_web_view_load_uri(m_web, to.toString(QUrl::FullyEncoded).toUtf8().constData());
}

bool WebKitTab::fallBack(const QUrl& failed)
{
    if (m_plain.isEmpty() || failed.host() != m_plain.host())
        return false;
    const QUrl plain = m_plain;
    plainSites() << plain.host();
    QTimer::singleShot(0, this, [this, plain] { load(plain); });
    return true;
}

void WebKitTab::showNotice(const Notice::Page& page, const QUrl& url)
{
    m_noticeFor = url;
    m_noticeNext = true;
    m_noticeToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
    webkit_web_view_load_alternate_html(m_web, Notice::html(page, m_noticeToken).toUtf8().constData(),
        url.toString(QUrl::FullyEncoded).toUtf8().constData(), "about:blank");
}

void WebKitTab::explainFailure(const QUrl& url, const QString& title, const QString& text)
{
    Notice::Page page;
    page.title = title;
    page.text = text;
    page.buttons = {{tr("Try Again"), QStringLiteral("again")}};
    showNotice(page, url);
}

void WebKitTab::warnOfFraud(const QUrl& url)
{
    Notice::Page page;
    page.alarm = true;
    page.title = tr("Deceptive Website Warning");
    page.text =
        tr("This website may try to trick you into doing something dangerous, like installing software or disclosing "
           "personal or financial information, like passwords, phone numbers, or credit cards.");
    page.details =
        tr("“%1” is on a list of websites that were reported for fraud or malware. The lists come from openphish.com, "
           "phishtank.org and urlhaus.abuse.ch, and can be wrong.")
            .arg(Address::site(url));
    page.buttons = {{tr("Go Back"), QStringLiteral("back")}};
    page.risky = {tr("Visit this unsafe website"), QStringLiteral("trust")};
    showNotice(page, url);
}

void WebKitTab::warnOfCertificate(const QUrl& url, GTlsCertificate* certificate, int problems)
{
    m_refused.reset(G_TLS_CERTIFICATE(g_object_ref(certificate)), [](GTlsCertificate* c) { g_object_unref(c); });
    Notice::Page page;
    const QString site = Address::site(url);
    page.title = tr("This Connection Is Not Private");
    page.text = tr(
        "This website may be impersonating “%1” to steal your personal or financial information. You should go back to "
        "the previous page.")
                    .arg(site);
    QStringList why;
    if (problems & G_TLS_CERTIFICATE_EXPIRED)
        why << tr("The website’s certificate has expired.");
    if (problems & G_TLS_CERTIFICATE_NOT_ACTIVATED)
        why << tr("The website’s certificate isn’t valid yet. Check your computer’s clock.");
    if (problems & G_TLS_CERTIFICATE_BAD_IDENTITY)
        why << tr("The certificate belongs to another website.");
    if (problems & G_TLS_CERTIFICATE_REVOKED)
        why << tr("The certificate has been revoked.");
    if (problems & G_TLS_CERTIFICATE_UNKNOWN_CA)
        why << tr("Nobody your computer trusts has confirmed the certificate.");
    if (why.isEmpty())
        why << tr("The website’s certificate isn’t valid.");
    page.details = why.join(QStringLiteral("\n\n")) + QStringLiteral("\n\n") +
                   tr("If you go on, others may be able to read what you enter there.");
    page.buttons = {{tr("Go Back"), QStringLiteral("back")}};
    // A revoked certificate is in the wrong hands; there's no going on with that.
    if (!(problems & G_TLS_CERTIFICATE_REVOKED))
        page.risky = {tr("Visit this website"), QStringLiteral("accept")};
    else
        page.text += QStringLiteral("\n\n") + why.join(QLatin1Char(' '));
    showNotice(page, url);
}

void WebKitTab::answerNotice(const QUrl& pressed)
{
    const QString action = pressed.path().section(QLatin1Char('/'), 1);
    if (m_noticeToken.isEmpty() || pressed.path().section(QLatin1Char('/'), 0, 0) != m_noticeToken)
        return;
    m_noticeToken.clear();
    const QUrl url = m_noticeFor;
    if (action == QLatin1String("back"))
    {
        if (canGoBack())
            back();
        else
            load(QUrl(QStringLiteral("about:blank")));
        return;
    }
    if (action == QLatin1String("trust"))
        Danger::instance().trust(url);
    else if (action == QLatin1String("accept") && m_refused)
        unproven() << url.host();
    webkit_web_context_allow_tls_certificate_for_host(
        webkit_web_view_get_context(m_web), m_refused.get(), url.host(QUrl::FullyEncoded).toUtf8().constData());
    load(url);
}

void WebKitTab::back()
{
    webkit_web_view_go_back(m_web);
}
void WebKitTab::forward()
{
    webkit_web_view_go_forward(m_web);
}
void WebKitTab::reload(bool fromScratch)
{
    fromScratch ? webkit_web_view_reload_bypass_cache(m_web) : webkit_web_view_reload(m_web);
}

void WebKitTab::reloadUnblocked()
{
    m_unblocked = UnblockedNext;
    applyFilters(false);
    webkit_web_view_reload(m_web);
}

// For what filters can't do, on the sites it's meant for (scripts/youtube.js).
static WebKitUserScript* blockingScript()
{
    static WebKitUserScript* script = [] {
        QFile file(QStringLiteral(":/scripts/youtube.js"));
        const QByteArray source = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        const gchar* const sites[] = {
            "*://*.youtube.com/*", "*://*.youtube-nocookie.com/*", "*://*.youtubekids.com/*", nullptr};
        return webkit_user_script_new(source.constData(), WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, sites, nullptr);
    }();
    return script;
}

void WebKitTab::applyFilters(bool newPage)
{
    if (newPage)
        m_unblocked = m_unblocked == UnblockedNext ? UnblockedNow : Blocked;
    const bool block = m_unblocked == Blocked && Settings::on("BlockContent") && !Blocker::allowedOn(url());
    WebKitUserContentManager* content = webkit_web_view_get_user_content_manager(m_web);
    if (block != m_scripts)
    {
        m_scripts = block;
        webkit_user_content_manager_remove_all_scripts(content);
        if (block)
            webkit_user_content_manager_add_script(content, blockingScript());
    }
    const QList<WebKitUserContentFilter*> wanted = block ? m_engine->filters() : QList<WebKitUserContentFilter*>();
    if (wanted == m_filters)
        return;
    m_filters = wanted;
    webkit_user_content_manager_remove_all_filters(content);
    for (WebKitUserContentFilter* filter : std::as_const(m_filters))
        webkit_user_content_manager_add_filter(content, filter);
}

void WebKitTab::stop()
{
    webkit_web_view_stop_loading(m_web);
}
bool WebKitTab::canGoBack() const
{
    return webkit_web_view_can_go_back(m_web);
}
bool WebKitTab::canGoForward() const
{
    return webkit_web_view_can_go_forward(m_web);
}
QUrl WebKitTab::url() const
{
    return m_asleep ? m_keptUrl : QUrl(text(webkit_web_view_get_uri(m_web)));
}

QString WebKitTab::title() const
{
    const QString now = text(webkit_web_view_get_title(m_web));
    // Also until a page that's just waking has said its name again.
    return m_asleep || (now.isEmpty() && m_loading && url() == m_keptUrl) ? m_keptTitle : now;
}

int WebKitTab::progress() const
{
    return int(webkit_web_view_get_estimated_load_progress(m_web) * 100);
}
void WebKitTab::setZoom(double factor)
{
    webkit_web_view_set_zoom_level(m_web, factor);
}
double WebKitTab::zoom() const
{
    return webkit_web_view_get_zoom_level(m_web);
}

QIcon WebKitTab::icon() const
{
    if (m_asleep)
        return m_keptIcon;
    cairo_surface_t* surface = webkit_web_view_get_favicon(m_web);
    if (!surface || cairo_surface_get_type(surface) != CAIRO_SURFACE_TYPE_IMAGE)
        return {};
    const QImage image(cairo_image_surface_get_data(surface), cairo_image_surface_get_width(surface),
        cairo_image_surface_get_height(surface), cairo_image_surface_get_stride(surface),
        QImage::Format_ARGB32_Premultiplied);
    return QIcon(QPixmap::fromImage(image.copy()));
}

void WebKitTab::setLoading(bool on)
{
    if (on == m_loading)
        return;
    m_loading = on;
    emit loadingChanged();
}

void WebKitTab::edit(Edit what)
{
    switch (what)
    {
    case Undo:
        webkit_web_view_execute_editing_command(m_web, WEBKIT_EDITING_COMMAND_UNDO);
        break;
    case Redo:
        webkit_web_view_execute_editing_command(m_web, WEBKIT_EDITING_COMMAND_REDO);
        break;
    case SelectAll:
        webkit_web_view_execute_editing_command(m_web, WEBKIT_EDITING_COMMAND_SELECT_ALL);
        break;
    case Cut:
        webkit_web_view_execute_editing_command(m_web, WEBKIT_EDITING_COMMAND_CUT);
        break;
    case Copy:
        webkit_web_view_execute_editing_command(m_web, WEBKIT_EDITING_COMMAND_COPY);
        break;
    case Paste:
        webkit_web_view_execute_editing_command(m_web, WEBKIT_EDITING_COMMAND_PASTE);
        break;
    }
}

void WebKitTab::find(const QString& text, bool backwards)
{
    WebKitFindController* finder = webkit_web_view_get_find_controller(m_web);
    if (text.isEmpty())
    {
        webkit_find_controller_search_finish(finder);
    }
    else if (text == m_searched)
    {
        backwards ? webkit_find_controller_search_previous(finder) : webkit_find_controller_search_next(finder);
    }
    else
    {
        const guint32 options = WEBKIT_FIND_OPTIONS_CASE_INSENSITIVE | WEBKIT_FIND_OPTIONS_WRAP_AROUND |
                                (backwards ? WEBKIT_FIND_OPTIONS_BACKWARDS : 0);
        webkit_find_controller_search(finder, text.toUtf8().constData(), options, G_MAXUINT);
    }
    m_searched = text;
}

// A tab may sleep if nothing is lost by it: no sound, no camera, no text typed.
void WebKitTab::considerSleep()
{
    if (m_asleep || !Settings::on("SleepingTabs"))
        return;
    const bool busy = m_loading || webkit_web_view_is_playing_audio(m_web) ||
                      webkit_web_view_is_controlled_by_automation(m_web) ||
                      webkit_web_view_get_camera_capture_state(m_web) != WEBKIT_MEDIA_CAPTURE_STATE_NONE ||
                      webkit_web_view_get_microphone_capture_state(m_web) != WEBKIT_MEDIA_CAPTURE_STATE_NONE;
    if (busy || !url().scheme().startsWith(QLatin1String("http")))
    {
        m_behind.start();
        return;
    }
    static constexpr char typedAnything[] =
        "(()=>{const f=[...document.querySelectorAll('input,textarea,select')];"
        "return f.some(e=>e.type==='checkbox'||e.type==='radio'?e.checked!==e.defaultChecked:e.tagName==='SELECT'?"
        "[...e.options].some(o=>o.selected!==o.defaultSelected)&&e.selectedIndex>0:e.type!=='hidden'&&e.value!==e."
        "defaultValue)"
        "||[...document.querySelectorAll('[contenteditable]')].some(e=>e.textContent.trim())||window.onbeforeunload!=="
        "null})()";
    webkit_web_view_evaluate_javascript(
        m_web, typedAnything, -1, nullptr, nullptr, nullptr, +[](GObject* web, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<QPointer<WebKitTab>> tab(static_cast<QPointer<WebKitTab>*>(data));
        JSCValue* value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(web), result, nullptr);
        const bool typed = !value || jsc_value_to_boolean(value); // no answer counts as a yes
        g_clear_object(&value);
        if (!*tab || (*tab)->m_view->isVisible())
            return;
        if (typed)
            (*tab)->m_behind.start();
        else
            (*tab)->sleep();
    }, new QPointer<WebKitTab>(this));
}

void WebKitTab::sleep()
{
    m_keptTitle = title();
    m_keptIcon = icon();
    m_keptUrl = url();
    m_keptPicture = m_view->picture();
    m_asleep = webkit_web_view_get_session_state(m_web);
    webkit_web_view_terminate_web_process(m_web);
}

void WebKitTab::wake()
{
    m_behind.stop();
    if (!m_asleep)
        return;
    WebKitWebViewSessionState* state = m_asleep;
    m_asleep = nullptr;
    webkit_web_view_restore_session_state(m_web, state);
    webkit_web_view_session_state_unref(state);
    if (WebKitBackForwardListItem* item =
            webkit_back_forward_list_get_current_item(webkit_web_view_get_back_forward_list(m_web)))
        webkit_web_view_go_to_back_forward_list_item(m_web, item);
    else
        webkit_web_view_reload(m_web);
}

QImage WebKitTab::picture()
{
    return m_asleep ? m_keptPicture : m_view->picture();
}

void WebKitTab::findLargeIcon(const std::function<void(const QUrl&)>& then)
{
    using Then = std::function<void(const QUrl&)>;
    webkit_web_view_evaluate_javascript(
        m_web, largeIconScript, -1, nullptr, nullptr, nullptr, +[](GObject* web, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<Then> then(static_cast<Then*>(data));
        JSCValue* value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(web), result, nullptr);
        if (!value)
            return;
        gchar* address = jsc_value_to_string(value);
        (*then)(QUrl(text(address)));
        g_free(address);
        g_object_unref(value);
    }, new Then(then));
}

// Runs a script of the Reader's in the page; THEN gets its answer as text.
static void ask(WebKitWebView* web, const QByteArray& script, const std::function<void(const QString&)>& then)
{
    using Then = std::function<void(const QString&)>;
    webkit_web_view_evaluate_javascript(web, script.constData(), script.size(), Reader::world, nullptr, nullptr,
        +[](GObject* web, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<Then> then(static_cast<Then*>(data));
        JSCValue* value = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(web), result, nullptr);
        if (!value)
            return;
        gchar* answer = jsc_value_to_string(value);
        (*then)(text(answer));
        g_free(answer);
        g_object_unref(value);
    }, new Then(then));
}

void WebKitTab::findArticle(const std::function<void(bool any)>& then)
{
    ask(m_web, Reader::findsScript(), [then, tab = QPointer<WebKitTab>(this)](const QString& answer) {
        if (tab)
            then(answer == QLatin1String("true"));
    });
}

void WebKitTab::setReader(bool on)
{
    if (!on)
    {
        if (m_reader)
            load(url());
        return;
    }
    ask(m_web, Reader::takeScript(), [tab = QPointer<WebKitTab>(this), asked = url()](const QString& article) {
        const QString page = tab && tab->url() == asked ? Reader::html(article) : QString();
        if (page.isEmpty())
            return;
        tab->m_readerNext = true;
        const QByteArray address = asked.toString(QUrl::FullyEncoded).toUtf8();
        webkit_web_view_load_alternate_html(
            tab->m_web, page.toUtf8().constData(), address.constData(), address.constData());
    });
}

void WebKitTab::open(const QUrl& url, bool behind, bool ownWindow)
{
    WebTab* tab = m_engine->createTabFrom(m_web, m_private);
    emit tabOpened(tab, behind, ownWindow);
    tab->load(url);
}

void WebKitTab::showText(const QString& source)
{
    webkit_web_view_load_plain_text(m_web, source.toUtf8().constData());
}

void WebKitTab::viewSource()
{
    WebKitWebResource* page = webkit_web_view_get_main_resource(m_web);
    if (!page)
        return;
    webkit_web_resource_get_data(page, nullptr, +[](GObject* page, GAsyncResult* result, gpointer data) {
        const std::unique_ptr<QPointer<WebKitTab>> tab(static_cast<QPointer<WebKitTab>*>(data));
        gsize size = 0;
        guchar* bytes = webkit_web_resource_get_data_finish(WEBKIT_WEB_RESOURCE(page), result, &size, nullptr);
        if (*tab && bytes)
        {
            auto* source = static_cast<WebKitTab*>((*tab)->m_engine->createTab((*tab)->m_private, nullptr));
            emit(*tab)->tabOpened(source, false, false);
            source->showText(QString::fromUtf8(reinterpret_cast<const char*>(bytes), qsizetype(size)));
        }
        g_free(bytes);
    }, new QPointer<WebKitTab>(this));
}

void WebKitTab::setFullScreen(bool on)
{
    m_fullScreen = on;
    emit fullScreenRequested(on);
}

void WebKitTab::leaveFullScreen()
{
    if (m_fullScreen)
        webkit_web_view_evaluate_javascript(
            m_web, "document.exitFullscreen()", -1, nullptr, nullptr, nullptr, nullptr, nullptr);
}

static WebKitPrintOperation* printJob(WebKitWebView* web, const char* printer)
{
    WebKitPrintOperation* job = webkit_print_operation_new(web);
    GtkPrintSettings* settings = gtk_print_settings_new();
    gtk_print_settings_set_printer(settings, printer);
    webkit_print_operation_set_print_settings(job, settings);
    g_object_unref(settings);
    g_signal_connect(job, "failed", G_CALLBACK(+[](WebKitPrintOperation*, GError* error, gpointer) {
        qWarning("Printing failed: %s", error->message);
    }),
        nullptr);
    g_signal_connect(
        job, "finished", G_CALLBACK(+[](WebKitPrintOperation* done, gpointer) { g_object_unref(done); }), nullptr);
    return job;
}

void WebKitTab::print(QPrinter* printer)
{
    const std::unique_ptr<QPrinter> kept(printer);
    if (printer->outputFormat() == QPrinter::PdfFormat)
    {
        savePdf(printer->outputFileName());
        return;
    }
    WebKitPrintOperation* job = printJob(m_web, printer->printerName().toUtf8().constData());
    GtkPrintSettings* settings = webkit_print_operation_get_print_settings(job);
    gtk_print_settings_set_n_copies(settings, printer->copyCount());
    gtk_print_settings_set_use_color(settings, printer->colorMode() == QPrinter::Color);
    gtk_print_settings_set_duplex(settings, printer->duplex() == QPrinter::DuplexNone ? GTK_PRINT_DUPLEX_SIMPLEX
                                            : printer->duplex() == QPrinter::DuplexShortSide
                                                ? GTK_PRINT_DUPLEX_VERTICAL
                                                : GTK_PRINT_DUPLEX_HORIZONTAL);
    if (printer->fromPage() > 0)
    {
        GtkPageRange range = {printer->fromPage() - 1, printer->toPage() - 1};
        gtk_print_settings_set_print_pages(settings, GTK_PRINT_PAGES_RANGES);
        gtk_print_settings_set_page_ranges(settings, &range, 1);
    }
    const QPageLayout layout = printer->pageLayout();
    const QSizeF paper = layout.pageSize().size(QPageSize::Millimeter);
    const QMarginsF margins = layout.margins(QPageLayout::Millimeter);
    GtkPaperSize* size = gtk_paper_size_new_custom("page", "page", paper.width(), paper.height(), GTK_UNIT_MM);
    GtkPageSetup* setup = gtk_page_setup_new();
    gtk_page_setup_set_paper_size(setup, size);
    gtk_page_setup_set_orientation(setup, layout.orientation() == QPageLayout::Landscape
                                              ? GTK_PAGE_ORIENTATION_LANDSCAPE
                                              : GTK_PAGE_ORIENTATION_PORTRAIT);
    gtk_page_setup_set_left_margin(setup, margins.left(), GTK_UNIT_MM);
    gtk_page_setup_set_right_margin(setup, margins.right(), GTK_UNIT_MM);
    gtk_page_setup_set_top_margin(setup, margins.top(), GTK_UNIT_MM);
    gtk_page_setup_set_bottom_margin(setup, margins.bottom(), GTK_UNIT_MM);
    webkit_print_operation_set_page_setup(job, setup);
    gtk_paper_size_free(size);
    g_object_unref(setup);
    webkit_print_operation_print(job);
}

void WebKitTab::savePdf(const QString& path)
{
    // GTK's printer for files goes by a translated name.
    WebKitPrintOperation* job = printJob(m_web, g_dgettext("gtk30", "Print to File"));
    GtkPrintSettings* settings = webkit_print_operation_get_print_settings(job);
    gchar* uri = g_filename_to_uri(QFile::encodeName(path).constData(), nullptr, nullptr);
    gtk_print_settings_set(settings, GTK_PRINT_SETTINGS_OUTPUT_URI, uri);
    gtk_print_settings_set(settings, GTK_PRINT_SETTINGS_OUTPUT_FILE_FORMAT, "pdf");
    g_free(uri);
    webkit_print_operation_print(job);
}

// --- A download -------------------------------------------------------------------

WebKitDownloadItem::WebKitDownloadItem(WebKitDownload* download, QObject* parent)
    : Download(parent), m_download(WEBKIT_DOWNLOAD(g_object_ref(download))),
      m_url(QUrl(text(webkit_uri_request_get_uri(webkit_download_get_request(download)))))
{
    g_signal_connect(m_download, "received-data",
        G_CALLBACK(+[](WebKitDownload*, guint64, gpointer d) { emit static_cast<WebKitDownloadItem*>(d)->changed(); }),
        this);
    g_signal_connect(m_download, "finished", G_CALLBACK(+[](WebKitDownload*, gpointer d) {
        static_cast<WebKitDownloadItem*>(d)->finish(Finished, QString());
    }),
        this);
    g_signal_connect(m_download, "failed", G_CALLBACK(+[](WebKitDownload*, GError* error, gpointer d) {
        const bool cancelled = g_error_matches(error, WEBKIT_DOWNLOAD_ERROR, WEBKIT_DOWNLOAD_ERROR_CANCELLED_BY_USER);
        static_cast<WebKitDownloadItem*>(d)->finish(cancelled ? Cancelled : Failed, text(error->message));
    }),
        this);
}

WebKitDownloadItem::~WebKitDownloadItem()
{
    g_signal_handlers_disconnect_by_data(m_download, this);
    if (m_state == Running)
        webkit_download_cancel(m_download);
    g_object_unref(m_download);
}

void WebKitDownloadItem::finish(State state, const QString& error)
{
    if (m_state != Running) // "finished" comes after "failed", too
        return;
    m_state = state;
    m_error = error;
    emit changed();
}

qint64 WebKitDownloadItem::received() const
{
    return qint64(webkit_download_get_received_data_length(m_download));
}

qint64 WebKitDownloadItem::total() const
{
    WebKitURIResponse* response = webkit_download_get_response(m_download);
    const guint64 length = response ? webkit_uri_response_get_content_length(response) : 0;
    return length > 0 ? qint64(length) : -1;
}

void WebKitDownloadItem::cancel()
{
    webkit_download_cancel(m_download);
}
