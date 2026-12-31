#include "WebEngine.h"

#include "Blocker.h"

#include "Settings.h"

#ifdef HAVE_WEBKIT
#include "WebKitBackend.h"
#endif

#include <QDir>
#include <QCoreApplication>
#include <QFileInfo>
#include <QLibrary>

static const QString webkit = QStringLiteral("webkit");
static const QString chromium = QStringLiteral("chromium");

// Chromium's module: beside the program where it was built, or where it's installed.
static QString modulePath()
{
    static const QString path = [] {
        const QString name = QStringLiteral("/expedition-chromium.so");
        const QString here = QCoreApplication::applicationDirPath();
        for (const QString& folder : {here, here + QStringLiteral("/" EXPEDITION_MODULES)})
            if (QFileInfo::exists(folder + name))
                return QDir::cleanPath(folder + name);
        return QString();
    }();
    return path;
}

QList<WebEngine::Choice> WebEngine::choices()
{
    QList<Choice> out;
#ifdef HAVE_WEBKIT
    out << Choice{webkit, QStringLiteral("WebKit")};
#endif
    if (!modulePath().isEmpty())
        out << Choice{chromium, QStringLiteral("Chromium")};
    return out;
}

QString WebEngine::chosen()
{
    const QString wanted = qEnvironmentVariable("EXPEDITION_ENGINE", Settings::text("Engine"));
    const QList<Choice> all = choices();
    for (const Choice& c : all)
        if (c.id == wanted)
            return wanted;
    return all.isEmpty() ? QString() : all.first().id;
}

void WebEngine::prepare()
{
    const QString wanted = qEnvironmentVariable("EXPEDITION_ENGINE", Settings::text("Engine"));
    if (wanted != chromium)
        return;
    // It draws in a process of its own and shares the result with the window.
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    // Thin scroll bars that lie on the page and go away again.
    QByteArray flags = qgetenv("QTWEBENGINE_CHROMIUM_FLAGS") + " --enable-features=OverlayScrollbar";
    // Most attacks on browsers go through the parts that turn scripts into machine
    // code while they run.
    if (Settings::on("Lockdown"))
        flags += " --js-flags=--jitless";
    qputenv("QTWEBENGINE_CHROMIUM_FLAGS", flags);
}

WebEngine* WebEngine::create(QObject* parent)
{
    if (chosen() == chromium)
    {
        QLibrary module(modulePath());
        module.setLoadHints(QLibrary::PreventUnloadHint);
        using Make = WebEngine* (*)(QObject*);
        if (const auto make = reinterpret_cast<Make>(module.resolve("expeditionEngine")))
            return make(parent);
        qWarning("Expedition: Chromium can't be loaded: %s", qUtf8Printable(module.errorString()));
    }
#ifdef HAVE_WEBKIT
    return new WebKitBackend(parent);
#else
    qFatal("Expedition has no web engine.");
#endif
}

QString WebEngine::downloadPath(const QString& name)
{
    const QString folder = Settings::text("DownloadFolder");
    QDir().mkpath(folder);
    // The site chose the name: only its last part counts, never a way out of the folder.
    QFileInfo info(QFileInfo(name).fileName());
    if (info.fileName().isEmpty() || info.fileName() == QLatin1String(".") || info.fileName() == QLatin1String(".."))
        info.setFile(QStringLiteral("download"));
    const QString suffix = info.completeSuffix().isEmpty() ? QString() : QLatin1Char('.') + info.completeSuffix();
    QString path = folder + QLatin1Char('/') + info.fileName();
    // "report.pdf", then "report-2.pdf" and so on, so nothing is written over.
    for (int i = 2; QFileInfo::exists(path); ++i)
        path = QStringLiteral("%1/%2-%3%4").arg(folder, info.baseName()).arg(i).arg(suffix);
    return path;
}

int WebEngine::prepareFilters(const QStringList& arguments)
{
    const QString folder = arguments.value(0);
    const QStringList lists = arguments.mid(2);
    if (arguments.value(1) == QLatin1String("lines"))
        return Blocker::prepareLines(folder, lists);
#ifdef HAVE_WEBKIT
    return Blocker::prepare(folder, lists, &WebKitBackend::keepFilters);
#else
    return 1;
#endif
}
