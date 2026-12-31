#include "Blocker.h"

#include "FilterRules.h"
#include "Settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

static constexpr int keptDays = 4;
static constexpr int checkMs = 60 * 60 * 1000;
static constexpr int settleMs = 3000;
static constexpr qint64 largestList = 24 * 1024 * 1024;
static constexpr char stateFile[] = "/state.json";
static constexpr char linesName[] = "/lines.txt";

// Where uBlock Origin gets them from: its own place first, then a copy.
static const QString lists = QStringLiteral("https://ublockorigin.github.io/uAssets/");
static const QString copies = QStringLiteral("https://ublockorigin.pages.dev/");

struct Source
{
    const char* setting;
    const char* path; // below the places above
};
static constexpr Source sources[] = {
    {"BlockContent", "filters/filters.txt"},
    {"BlockContent", "filters/unbreak.txt"},
    {"BlockContent", "filters/quick-fixes.txt"},
    {"BlockContent", "filters/badware.txt"},
    {"BlockContent", "thirdparties/easylist.txt"},
    {"BlockTrackers", "filters/privacy.txt"},
    {"BlockTrackers", "thirdparties/easyprivacy.txt"},
    {"BlockCookieNotices", "filters/annoyances-cookies.txt"},
    {"BlockCookieNotices", "thirdparties/easylist-cookies.txt"},
};

Blocker& Blocker::instance()
{
    static auto* blocker = new Blocker;
    return *blocker;
}

QString Blocker::linesFile()
{
    return folder() + QLatin1String(linesName);
}

QString Blocker::folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/Filters");
}

Blocker::Blocker() : QObject(qApp), m_net(new QNetworkAccessManager(this))
{
    readState();
}

void Blocker::readState()
{
    QFile f(folder() + QLatin1String(stateFile));
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject state = QJsonDocument::fromJson(f.readAll()).object();
    m_updated = QDateTime::fromString(state.value(QLatin1String("updated")).toString(), Qt::ISODate);
    m_key = state.value(QLatin1String("lists")).toString();
    m_count = state.value(QLatin1String("count")).toInt();
    m_sets = state.value(QLatin1String("sets")).toVariant().toStringList();
}

QString Blocker::key() const
{
    QStringList out;
    if (m_asLines)
        out << QStringLiteral("lines"); // the other engine's rules are no use to this one
    for (const Source& s : sources)
        if (Settings::on(s.setting))
            out << QLatin1String(s.path);
    return out.join(QLatin1Char(' '));
}

void Blocker::start()
{
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &Blocker::considerUpdate);
    timer->start(checkMs);
    // Several boxes may be ticked one after the other.
    auto* settle = new QTimer(this);
    settle->setSingleShot(true);
    settle->setInterval(settleMs);
    connect(settle, &QTimer::timeout, this, &Blocker::considerUpdate);
    connect(&Settings::instance(), &Settings::changed, settle, qOverload<>(&QTimer::start));
    settle->start();
}

void Blocker::considerUpdate()
{
    if (Settings::on("BlockContent") &&
        (m_key != key() || !m_updated.isValid() || m_updated.daysTo(QDateTime::currentDateTime()) >= keptDays))
        update();
}

void Blocker::update()
{
    if (m_busy || !Settings::on("BlockContent"))
        return;
    m_busy = true;
    m_failed = false;
    m_lists.clear();
    emit changed();
    QDir().mkpath(folder() + QStringLiteral("/lists"));
    // For trying it out with lists of one's own.
    const QString other = qEnvironmentVariable("EXPEDITION_FILTER_LISTS");
    for (const Source& s : sources)
    {
        if (!Settings::on(s.setting))
            continue;
        const QString path = QLatin1String(s.path);
        if (!other.isEmpty())
            fetch(QUrl(other + QUrl(path).fileName()), {});
        else
            fetch(QUrl(lists + path), QUrl(copies + path));
    }
}

void Blocker::fetch(const QUrl& url, const QUrl& otherwise)
{
    ++m_waiting;
    QNetworkRequest request(url);
    request.setTransferTimeout(30000);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    QNetworkReply* reply = m_net->get(request);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64 total) {
        if (got > largestList || total > largestList)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, otherwise] {
        reply->deleteLater();
        const QByteArray bytes = reply->readAll();
        const QString file = folder() + QStringLiteral("/lists/") + url.fileName();
        // A network's login page isn't a list, whatever its status says.
        const bool good =
            reply->error() == QNetworkReply::NoError && !bytes.trimmed().isEmpty() && !bytes.trimmed().startsWith('<');
        if (good)
        {
            QSaveFile f(file);
            if (f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size())
                f.commit();
            // uBlock's lists are in several files.
            static const QRegularExpression include(QStringLiteral("^!#include\\s+([A-Za-z0-9._-]+\\.txt)\\s*$"));
            for (const QString& line : FilterRules::linesFor(QString::fromUtf8(bytes)))
                if (const auto m = include.match(line);
                    m.hasMatch() && !m_lists.contains(folder() + QStringLiteral("/lists/") + m.captured(1)))
                    fetch(url.resolved(QUrl(m.captured(1))),
                        otherwise.isEmpty() ? QUrl() : otherwise.resolved(QUrl(m.captured(1))));
        }
        else if (!otherwise.isEmpty())
        {
            fetch(otherwise, {});
        }
        else
        {
            m_failed = true; // last time's file will do, if there is one
        }
        if ((good || otherwise.isEmpty()) && QFileInfo::exists(file) && !m_lists.contains(file))
            m_lists << file;
        if (--m_waiting == 0)
            convert();
    });
}

void Blocker::convert()
{
    const QString made = key();
    if (m_lists.isEmpty())
    {
        m_busy = false;
        emit changed();
        return;
    }
    m_lists.sort();
    auto* copy = new QProcess(this);
    connect(copy, &QProcess::finished, this, [this, copy, made](int code, QProcess::ExitStatus status) {
        copy->deleteLater();
        m_busy = false;
        if (status == QProcess::NormalExit && code == 0)
        {
            QFile f(folder() + QLatin1String(stateFile));
            QJsonObject state;
            if (f.open(QIODevice::ReadOnly))
                state = QJsonDocument::fromJson(f.readAll()).object();
            f.close();
            state.insert(QStringLiteral("lists"), made);
            // With a list missing, try again at the next check, not in days.
            if (!m_failed)
                state.insert(QStringLiteral("updated"), QDateTime::currentDateTime().toString(Qt::ISODate));
            QSaveFile out(f.fileName());
            if (out.open(QIODevice::WriteOnly))
            {
                out.write(QJsonDocument(state).toJson(QJsonDocument::Compact));
                out.commit();
            }
            readState();
            emit prepared();
        }
        else
        {
            m_failed = true;
        }
        emit changed();
    });
    connect(copy, &QProcess::errorOccurred, this, [this, copy](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        copy->deleteLater();
        m_busy = false;
        m_failed = true;
        emit changed();
    });
    copy->setProcessChannelMode(QProcess::ForwardedChannels);
    copy->start(
        QCoreApplication::applicationFilePath(), QStringList{QStringLiteral("--prepare-filters"), folder(),
                                                     m_asLines ? QStringLiteral("lines") : QStringLiteral("rules")} +
                                                     m_lists);
}

static FilterRules readLists(const QStringList& lists)
{
    FilterRules rules;
    for (const QString& list : lists)
    {
        QFile f(list);
        if (f.open(QIODevice::ReadOnly))
            rules.read(QString::fromUtf8(f.readAll()));
    }
    return rules;
}

static bool writeState(const QString& folder, const QJsonArray& names, int count)
{
    QSaveFile state(folder + QLatin1String(stateFile));
    if (!state.open(QIODevice::WriteOnly))
        return false;
    state.write(QJsonDocument(QJsonObject{{QStringLiteral("sets"), names}, {QStringLiteral("count"), count}})
            .toJson(QJsonDocument::Compact));
    return state.commit();
}

int Blocker::prepareLines(const QString& folder, const QStringList& lists)
{
    int count = 0;
    const QByteArray lines = readLists(lists).lines(&count);
    QSaveFile f(folder + QLatin1String(linesName));
    if (!f.open(QIODevice::WriteOnly) || f.write(lines) != lines.size() || !f.commit())
        return 1;
    return writeState(folder, {QStringLiteral("lines")}, count) ? 0 : 1;
}

int Blocker::prepare(
    const QString& folder, const QStringList& lists, bool (*keep)(const QString&, const QByteArray&, const QByteArray&))
{
    const FilterRules::Sets sets = readLists(lists).sets();
    QJsonArray names;
    for (qsizetype i = 0; i <= sets.requests.size(); ++i)
    {
        const bool last = i == sets.requests.size();
        const QByteArray name = last ? QByteArray("elements") : "requests-" + QByteArray::number(i);
        if (!keep(folder, name, last ? sets.elements : sets.requests[i]))
            return 1;
        names << QString::fromLatin1(name);
    }
    return writeState(folder, names, sets.count) ? 0 : 1;
}

static QString siteOf(const QUrl& page)
{
    const QString host = page.host().toLower();
    return host.startsWith(QLatin1String("www.")) ? host.mid(4) : host;
}

bool Blocker::allowedOn(const QUrl& page)
{
    const QString site = siteOf(page);
    return !site.isEmpty() && Settings::instance().value("AllowedSites").toStringList().contains(site);
}

void Blocker::allowOn(const QUrl& page, bool allow)
{
    const QString site = siteOf(page);
    QStringList sites = Settings::instance().value("AllowedSites").toStringList();
    if (site.isEmpty() || sites.contains(site) == allow)
        return;
    allow ? sites.append(site) : void(sites.removeAll(site));
    sites.sort();
    Settings::instance().set("AllowedSites", sites);
}
