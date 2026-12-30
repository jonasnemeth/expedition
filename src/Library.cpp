#include "Library.h"

#include "Address.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

static constexpr int historyLimit = 5000;
static constexpr int historySaveDelayMs = 30000;

static QJsonArray readArray(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &error);
    f.close();
    if (error.error != QJsonParseError::NoError)
    {
        // The next save would write over it, so keep what's there for a rescue.
        qWarning("%s can't be read (%s); it's kept as %s.damaged", qPrintable(path), qPrintable(error.errorString()),
            qPrintable(path));
        QFile::remove(path + QStringLiteral(".damaged"));
        QFile::rename(path, path + QStringLiteral(".damaged"));
    }
    return doc.array();
}

static void writeArray(const QString& path, const QJsonArray& array)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
    {
        qWarning("%s can't be written: %s", qPrintable(path), qPrintable(f.errorString()));
        return;
    }
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(QJsonDocument(array).toJson(QJsonDocument::Compact));
    if (!f.commit())
        qWarning("%s can't be written: %s", qPrintable(path), qPrintable(f.errorString()));
}

Library::Library(const QString& folder, QObject* parent) : QObject(parent), m_folder(folder)
{
    QDir().mkpath(m_folder);
    m_historyTimer.setSingleShot(true);
    m_historyTimer.setInterval(historySaveDelayMs);
    connect(&m_historyTimer, &QTimer::timeout, this, &Library::saveHistory);
    load();
}

Library::~Library()
{
    flush();
}

Library& Library::instance()
{
    static auto* library = new Library(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), qApp);
    return *library;
}

void Library::load()
{
    m_new = !QFileInfo::exists(m_folder + QStringLiteral("/bookmarks.json"));
    for (const QJsonValue& v : readArray(m_folder + QStringLiteral("/bookmarks.json")))
    {
        const QJsonObject o = v.toObject();
        m_bookmarks << Bookmark{o.value(QStringLiteral("title")).toString(),
            QUrl(o.value(QStringLiteral("url")).toString()), o.value(QStringLiteral("folder")).toString()};
    }
    for (const QJsonValue& v : readArray(m_folder + QStringLiteral("/readinglist.json")))
    {
        const QJsonObject o = v.toObject();
        m_readingList << Bookmark{
            o.value(QStringLiteral("title")).toString(), QUrl(o.value(QStringLiteral("url")).toString()), {}};
    }
    for (const QJsonValue& v : readArray(m_folder + QStringLiteral("/history.json")))
    {
        const QJsonObject o = v.toObject();
        m_history << Visit{o.value(QStringLiteral("title")).toString(), QUrl(o.value(QStringLiteral("url")).toString()),
            QDateTime::fromSecsSinceEpoch(qint64(o.value(QStringLiteral("when")).toDouble())),
            qMax(1, o.value(QStringLiteral("count")).toInt())};
    }
}

void Library::saveBookmarks()
{
    QJsonArray a;
    for (const Bookmark& b : m_bookmarks)
        a << QJsonObject{{QStringLiteral("title"), b.title},
            {QStringLiteral("url"), b.url.toString(QUrl::FullyEncoded)}, {QStringLiteral("folder"), b.folder}};
    writeArray(m_folder + QStringLiteral("/bookmarks.json"), a);
    emit bookmarksChanged();
}

void Library::saveHistory()
{
    m_historyTimer.stop();
    QJsonArray a;
    for (const Visit& v : m_history)
        a << QJsonObject{{QStringLiteral("title"), v.title},
            {QStringLiteral("url"), v.url.toString(QUrl::FullyEncoded)},
            {QStringLiteral("when"), double(v.when.toSecsSinceEpoch())}, {QStringLiteral("count"), v.count}};
    writeArray(m_folder + QStringLiteral("/history.json"), a);
}

void Library::flush()
{
    if (m_historyTimer.isActive())
        saveHistory();
}

bool Library::isBookmarked(const QUrl& url) const
{
    return std::any_of(m_bookmarks.begin(), m_bookmarks.end(), [&](const Bookmark& b) { return b.url == url; });
}

void Library::addBookmark(const Bookmark& b)
{
    if (b.url.isEmpty() || isBookmarked(b.url))
        return;
    m_bookmarks << b;
    saveBookmarks();
}

void Library::renameBookmark(int i, const QString& title)
{
    if (i < 0 || i >= m_bookmarks.size() || title.trimmed().isEmpty())
        return;
    m_bookmarks[i].title = title.trimmed();
    saveBookmarks();
}

void Library::removeBookmark(int i)
{
    if (i < 0 || i >= m_bookmarks.size())
        return;
    m_bookmarks.removeAt(i);
    saveBookmarks();
}

void Library::moveBookmark(int from, int to)
{
    if (from < 0 || to < 0 || from >= m_bookmarks.size() || to >= m_bookmarks.size() || from == to)
        return;
    m_bookmarks.move(from, to);
    saveBookmarks();
}

QStringList Library::folders() const
{
    QStringList names;
    for (const Bookmark& b : m_bookmarks)
        if (!b.folder.isEmpty() && !names.contains(b.folder))
            names << b.folder;
    return names;
}

void Library::setFolder(int i, const QString& folder)
{
    if (i < 0 || i >= m_bookmarks.size() || m_bookmarks[i].folder == folder)
        return;
    m_bookmarks[i].folder = folder;
    saveBookmarks();
}

void Library::renameFolder(const QString& from, const QString& to)
{
    if (from.isEmpty() || to.isEmpty() || from == to)
        return;
    for (Bookmark& b : m_bookmarks)
        if (b.folder == from)
            b.folder = to;
    saveBookmarks();
}

void Library::saveReadingList()
{
    QJsonArray a;
    for (const Bookmark& b : m_readingList)
        a << QJsonObject{
            {QStringLiteral("title"), b.title}, {QStringLiteral("url"), b.url.toString(QUrl::FullyEncoded)}};
    writeArray(m_folder + QStringLiteral("/readinglist.json"), a);
    emit readingListChanged();
}

void Library::addToReadingList(const Bookmark& b)
{
    if (b.url.isEmpty())
        return;
    m_readingList.erase(
        std::remove_if(m_readingList.begin(), m_readingList.end(), [&](const Bookmark& r) { return r.url == b.url; }),
        m_readingList.end());
    m_readingList.prepend(b);
    saveReadingList();
}

void Library::removeFromReadingList(int i)
{
    if (i < 0 || i >= m_readingList.size())
        return;
    m_readingList.removeAt(i);
    saveReadingList();
}

QString Library::finishSite(const QString& typed) const
{
    if (typed.isEmpty() || typed.contains(QLatin1Char(' ')) || typed.contains(QLatin1Char('/')))
        return {};
    auto begins = [&](const QUrl& url) {
        const QString host = url.host(QUrl::FullyEncoded);
        const QString bare = host.startsWith(QLatin1String("www.")) ? host.mid(4) : host;
        return bare.startsWith(typed, Qt::CaseInsensitive)   ? bare
               : host.startsWith(typed, Qt::CaseInsensitive) ? host
                                                             : QString();
    };
    for (const Bookmark& b : m_bookmarks)
        if (const QString host = begins(b.url); !host.isEmpty())
            return host;
    // Of the sites visited, the one visited most.
    const Visit* best = nullptr;
    for (const Visit& v : m_history)
        if ((!best || v.count > best->count) && !begins(v.url).isEmpty())
            best = &v;
    return best ? begins(best->url) : QString();
}

void Library::addVisit(const QUrl& url, const QString& title)
{
    if (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))
        return;
    QString known = title;
    int count = 1;
    for (int i = 0; i < m_history.size(); ++i)
    {
        if (m_history[i].url != url)
            continue;
        if (known.isEmpty())
            known = m_history[i].title;
        count = m_history[i].count + 1;
        m_history.removeAt(i);
        break;
    }
    m_history.prepend({known, url, QDateTime::currentDateTime(), count});
    while (m_history.size() > historyLimit)
        m_history.removeLast();
    m_historyTimer.start();
    emit historyChanged();
}

void Library::retitleVisit(const QUrl& url, const QString& title)
{
    for (Visit& v : m_history)
    {
        if (v.url != url)
            continue;
        if (v.title != title)
        {
            v.title = title;
            m_historyTimer.start();
            emit historyChanged();
        }
        return;
    }
}

void Library::clearHistory()
{
    m_history.clear();
    saveHistory();
    emit historyChanged();
}

void Library::forgetOlderThan(int days)
{
    const QDateTime limit = QDateTime::currentDateTime().addDays(-days);
    const auto old = std::remove_if(m_history.begin(), m_history.end(), [&](const Visit& v) { return v.when < limit; });
    if (days <= 0 || old == m_history.end())
        return;
    m_history.erase(old, m_history.end());
    m_historyTimer.start();
    emit historyChanged();
}

QList<Bookmark> Library::topSites(int limit, const QStringList& hiddenHosts) const
{
    struct Site
    {
        const Visit* page;
        int visits;
    };
    QHash<QString, int> places;
    QList<Site> sites;
    for (const Visit& v : m_history)
    {
        const QString host = Address::site(v.url);
        if (hiddenHosts.contains(host) || hiddenHosts.contains(v.url.host()))
            continue;
        const auto known = places.constFind(host);
        if (known == places.constEnd())
        {
            places.insert(host, sites.size());
            sites << Site{&v, v.count};
            continue;
        }
        Site& site = sites[*known];
        site.visits += v.count;
        if (v.count > site.page->count)
            site.page = &v;
    }
    // Of sites visited equally often, the latest stays first.
    std::stable_sort(sites.begin(), sites.end(), [](const Site& a, const Site& b) { return a.visits > b.visits; });
    QList<Bookmark> top;
    for (int i = 0; i < qMin(limit, int(sites.size())); ++i)
        top << Bookmark{sites[i].page->title, sites[i].page->url, {}};
    return top;
}

QList<Bookmark> Library::suggestions(const QString& text, int limit, bool fromBookmarks, bool fromHistory) const
{
    const QStringList words = text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QList<Bookmark> found;
    if (words.isEmpty())
        return found;
    auto consider = [&](const QString& title, const QUrl& url) {
        const QString all = title + QLatin1Char(' ') + url.toDisplayString();
        for (const QString& w : words)
            if (!all.contains(w, Qt::CaseInsensitive))
                return;
        for (const Bookmark& b : found)
            if (b.url == url)
                return;
        found << Bookmark{title, url, {}};
    };
    for (const Bookmark& b : m_bookmarks)
        if (fromBookmarks && found.size() < limit)
            consider(b.title, b.url);
    for (const Visit& v : m_history)
    {
        if (!fromHistory || found.size() >= limit)
            break;
        consider(v.title, v.url);
    }
    return found;
}
