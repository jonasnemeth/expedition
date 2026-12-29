#include "WebEngine.h"

#include "Blocker.h"

#include "Settings.h"

#ifdef HAVE_WEBKIT
#include "WebKitBackend.h"
#endif
#ifdef HAVE_QT_WEBENGINE
#include "QtWebBackend.h"
#endif

#include <QDir>
#include <QFileInfo>

WebEngine* WebEngine::create(QObject* parent)
{
#if defined(HAVE_WEBKIT) && defined(HAVE_QT_WEBENGINE)
    if (qEnvironmentVariable("EXPEDITION_ENGINE") == QLatin1String("chromium"))
        return new QtWebBackend(parent);
#endif
#ifdef HAVE_WEBKIT
    return new WebKitBackend(parent);
#else
    return new QtWebBackend(parent);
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

int WebEngine::prepareFilters(const QString& folder, const QStringList& lists)
{
#ifdef HAVE_WEBKIT
    return Blocker::prepare(folder, lists, &WebKitBackend::keepFilters);
#else
    Q_UNUSED(folder)
    Q_UNUSED(lists)
    return 1;
#endif
}
