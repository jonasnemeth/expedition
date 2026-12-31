#include "Settings.h"

#include <QCoreApplication>
#include <QHash>
#include <QSettings>
#include <QStandardPaths>

static const QHash<QByteArray, QVariant>& defaults()
{
    static const QHash<QByteArray, QVariant> values = {
        // General
        {"OpensWith", QStringLiteral("new")},    // new, or last: what was open when it quit
        {"NewWindows", QStringLiteral("sites")}, // sites, home, empty or same
        {"NewTabs", QStringLiteral("sites")},
        {"Homepage", QString()},
        {"KeepHistoryDays", 365}, // 0: until it's cleared by hand
        {"DownloadFolder", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)},
        {"ClearDownloads", QStringLiteral("byhand")}, // byhand or done
        // Tabs
        {"TabsInsteadOfWindows", QStringLiteral("auto")}, // never, auto or always
        {"CommandClickTabs", true},
        {"ShowTabIcons", true},
        {"SwitchToNewTabs", false},
        {"NumberKeys", true},
        {"SleepingTabs", true},
        // Search
        {"SearchEngine", QStringLiteral("duckduckgo")},
        {"SuggestBookmarks", true},
        {"SuggestHistory", true},
        // Privacy
        {"Cookies", QStringLiteral("visited")}, // always, visited or never
        {"PreventTracking", true},
        {"AskForLocation", true},
        {"AskForNotifications", true},
        {"AskForCamera", true},
        {"Autoplay", QStringLiteral("silent")}, // always, silent or never
        {"BlockPopUps", true},
        {"JavaScript", true},
        {"WarnAboutFraud", true},
        {"PreferSecure", true}, // https where a website has it
        {"Lockdown", false},
        // Extensions
        {"BlockContent", true},
        {"BlockTrackers", true},
        {"BlockCookieNotices", false},
        {"AllowedSites", QStringList()}, // nothing is blocked there
        // Advanced
        {"Engine", QStringLiteral("webkit")}, // or chromium, if it's there
        {"FullAddress", false},
        {"SmallestFont", 0}, // 0: any size
        {"PageZoom", 100},
        {"ScrollSpeed", 100}, // in percent
        {"ShowDevelop", false},
        // The View menu
        {"BookmarksBar", true},
        {"Sidebar", false},
        {"SidebarWidth", 230},
        {"AlwaysShowTabs", false},
        // Sites the user took off the start page
        {"HiddenSites", QStringList()},
        {"TopSites", 12}, // how many it shows: 6, 12 or 24
    };
    return values;
}

Settings& Settings::instance()
{
    static auto* settings = [] {
        auto* s = new Settings;
        s->setParent(qApp);
        return s;
    }();
    return *settings;
}

QVariant Settings::value(const char* key) const
{
    Q_ASSERT_X(defaults().contains(key), "Settings", key);
    return QSettings().value(QLatin1String(key), defaults().value(key));
}

void Settings::set(const char* key, const QVariant& v)
{
    if (value(key) == v)
        return;
    QSettings().setValue(QLatin1String(key), v);
    emit changed();
}
