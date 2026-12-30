#include "Danger.h"

#include "Settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

static constexpr int freshSeconds = 12 * 60 * 60;
static constexpr int checkMs = 60 * 60 * 1000;
static constexpr qint64 largestList = 16 * 1024 * 1024;

static const char* const sources[] = {
    "https://malware-filter.gitlab.io/malware-filter/phishing-filter-domains.txt",
    "https://malware-filter.gitlab.io/urlhaus-filter/urlhaus-filter-agh-online.txt",
};

static QString folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/Danger/");
}

Danger& Danger::instance()
{
    static auto* danger = new Danger;
    return *danger;
}

Danger::Danger() : QObject(qApp), m_net(new QNetworkAccessManager(this))
{
    read();
}

QSet<QString> Danger::hosts(const QByteArray& list)
{
    static const QRegularExpression name(QStringLiteral("^(?:[a-z0-9_](?:[a-z0-9_-]*[a-z0-9_])?\\.)+[a-z0-9-]{2,}$"));
    QSet<QString> out;
    for (const QByteArray& raw : list.split('\n'))
    {
        QString line = QString::fromLatin1(raw).trimmed().toLower();
        if (line.startsWith(QLatin1String("||")) && line.endsWith(QLatin1Char('^')))
            line = line.mid(2, line.size() - 3);
        if (name.match(line).hasMatch() || !QHostAddress(line).isNull())
            out << line;
    }
    return out;
}

void Danger::read()
{
    m_hosts.clear();
    for (const QFileInfo& f : QDir(folder()).entryInfoList({QStringLiteral("*.txt")}, QDir::Files))
    {
        QFile file(f.filePath());
        if (file.open(QIODevice::ReadOnly))
            m_hosts += hosts(file.readAll());
    }
}

void Danger::start()
{
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &Danger::considerUpdate);
    timer->start(checkMs);
    connect(&Settings::instance(), &Settings::changed, this, &Danger::considerUpdate);
    considerUpdate();
}

void Danger::considerUpdate()
{
    if (!Settings::on("WarnAboutFraud"))
        return;
    // For trying it out with lists of one's own.
    const QString other = qEnvironmentVariable("EXPEDITION_DANGER_LISTS");
    for (const char* source : sources)
    {
        const QUrl url{QLatin1String(source)};
        const QFileInfo kept(folder() + url.fileName());
        if (!kept.exists() || kept.lastModified().secsTo(QDateTime::currentDateTime()) > freshSeconds)
            fetch(other.isEmpty() ? url : QUrl(other + url.fileName()));
    }
}

void Danger::fetch(const QUrl& url)
{
    // Settings may change several times while one is under way.
    if (m_net->findChild<QNetworkReply*>(url.fileName()))
        return;
    QNetworkRequest request(url);
    request.setTransferTimeout(30000);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    QNetworkReply* reply = m_net->get(request);
    reply->setObjectName(url.fileName());
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64 total) {
        if (got > largestList || total > largestList)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, name = url.fileName()] {
        reply->deleteLater();
        const QByteArray list = reply->readAll();
        // A network's login page has no hosts on lines of their own.
        if (reply->error() != QNetworkReply::NoError || hosts(list).isEmpty())
            return;
        QDir().mkpath(folder());
        QSaveFile f(folder() + name);
        if (f.open(QIODevice::WriteOnly) && f.write(list) == list.size() && f.commit())
            read();
    });
}

bool Danger::knows(const QUrl& page) const
{
    if (!Settings::on("WarnAboutFraud") ||
        (page.scheme() != QLatin1String("http") && page.scheme() != QLatin1String("https")))
        return false;
    QString host = page.host(QUrl::FullyEncoded).toLower();
    if (m_trusted.contains(host))
        return false;
    // What's known of a domain goes for the names below it.
    const bool number = !QHostAddress(host).isNull();
    while (true)
    {
        if (m_hosts.contains(host))
            return true;
        const qsizetype dot = host.indexOf(QLatin1Char('.'));
        if (number || dot < 0 || host.indexOf(QLatin1Char('.'), dot + 1) < 0)
            return false;
        host = host.mid(dot + 1);
    }
}

void Danger::trust(const QUrl& page)
{
    m_trusted << page.host(QUrl::FullyEncoded).toLower();
}
