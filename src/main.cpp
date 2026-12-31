#include "Backdrop.h"
#include "Address.h"
#include "Blocker.h"
#include "BrowserWindow.h"
#include "Danger.h"
#include "FirstBookmarks.h"
#include "Layout.h"
#include "Library.h"
#include "Panels.h"
#include "Settings.h"
#include "WebEngine.h"

#include "AquaApp.h"
#include "AquaStyle.h"
#include "AquaTheme.h"
#include "AquaWidgets.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

// A first copy hands its arguments to the one that's running, which may have
// been started in another folder, so files travel with their whole path.
static constexpr char comeBack[] = "--come-back"; // with the last session's tabs

static QStringList readArguments()
{
    QStringList out;
    for (const QString& a : QApplication::arguments().mid(1))
    {
        if (a == QLatin1String("--private") || a == QLatin1String("--new-window"))
            out << a;
        else if (!a.startsWith(QLatin1Char('-')))
            out << (QFileInfo::exists(a)
                        ? QUrl::fromLocalFile(QFileInfo(a).absoluteFilePath()).toString(QUrl::FullyEncoded)
                        : a);
    }
    return out;
}

static int run(int& argc, char** argv, bool* again)
{
    // Started by Blocker, without a window.
    if (argc > 4 && !qstrcmp(argv[1], "--prepare-filters"))
    {
        QCoreApplication app(argc, argv);
        return WebEngine::prepareFilters(app.arguments().mid(2));
    }
    // The name also is the folder of the user's data, so a theme's name for the
    // app only changes what's shown.
    QCoreApplication::setApplicationName(QStringLiteral("Expedition"));
    QCoreApplication::setOrganizationName(QStringLiteral("Darwinism"));
    WebEngine::prepare();
    QApplication app(argc, argv);
    QApplication::setApplicationVersion(QStringLiteral(DARWINISM_APPS_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("darwinism-expedition"));
    QApplication::setApplicationDisplayName(
        Aqua::Theme::appDisplayName(QStringLiteral("darwinism-expedition"), QStringLiteral("Expedition")));
    Aqua::install();
    Backdrop::forMenus();
    QApplication::setWindowIcon(Aqua::appIcon({QStringLiteral("web-browser"), QStringLiteral("internet-web-browser")}));

    const bool comesBack = app.arguments().contains(QLatin1String(comeBack));
    const QStringList arguments = readArguments();
    Aqua::SingleInstance single;
    if (!single.claim(QStringLiteral("expedition"), arguments))
        return 0;

    // History, cookies and bookmarks are nobody else's business.
    const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(data);
    QFile::setPermissions(data, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

    WebEngine* engine = WebEngine::create(nullptr);
    QObject::connect(
        engine, &WebEngine::downloadStarted, &app, [](Download* d) { DownloadsPanel::instance()->add(d); });

    QObject::connect(&Settings::instance(), &Settings::changed, engine, [engine] {
        engine->applySettings();
        Library::instance().forgetOlderThan(Settings::number("KeepHistoryDays"));
    });
    Library::instance().forgetOlderThan(Settings::number("KeepHistoryDays"));
    if (Library::instance().isNew())
    {
        FirstBookmarks::addMissing();
        Settings::instance().set("BookmarksBar", Layout::current().startsWithBookmarksBar);
    }

    if (engine->canBlock())
        Blocker::instance().start();
    Danger::instance().start();

    BrowserWindow::loadLastSession();
    auto open = [engine](const QStringList& list) {
        const bool isPrivate = list.contains(QLatin1String("--private"));
        const bool ownWindow = isPrivate || list.contains(QLatin1String("--new-window"));
        QList<QUrl> urls;
        for (const QString& a : list)
            if (!a.startsWith(QLatin1Char('-')))
                urls << Address::fromInput(a, Address::searchEngines().first());
        BrowserWindow* w = ownWindow ? nullptr : BrowserWindow::active();
        const bool fresh = !w;
        if (fresh)
            w = new BrowserWindow(engine, isPrivate);
        for (const QUrl& url : urls)
            w->openTab(url);
        if (fresh && urls.isEmpty())
            w->openTab();
        w->show();
        w->raise();
        w->activateWindow();
    };
    QObject::connect(&single, &Aqua::SingleInstance::received, &app, open);
    if (!arguments.isEmpty() || (Settings::text("OpensWith") != QLatin1String("last") && !comesBack) ||
        !BrowserWindow::reopenSession(engine))
        open(arguments);

    const int result = app.exec();
    // Pages before their engine, and all of it before the application.
    const QList<BrowserWindow*> left = BrowserWindow::all();
    qDeleteAll(left);
    delete DownloadsPanel::instance();
    delete engine;
    Library::instance().flush();
    *again = app.property(BrowserWindow::restartKey).toBool();
    return result;
}

int main(int argc, char** argv)
{
    bool again = false;
    const int result = run(argc, argv, &again);
    // Only now is the name free that keeps a second copy from running.
    if (again)
        QProcess::startDetached(QString::fromLocal8Bit(argv[0]), {QLatin1String(comeBack)});
    return result;
}
