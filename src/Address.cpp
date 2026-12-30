#include "Address.h"

#include <QFileInfo>
#include <QHostAddress>
#include <QRegularExpression>

namespace Address
{
const QList<SearchEngine>& searchEngines()
{
    static const QList<SearchEngine> engines = {
        {QStringLiteral("duckduckgo"), QStringLiteral("DuckDuckGo"), QStringLiteral("https://duckduckgo.com/?q=%1")},
        {QStringLiteral("google"), QStringLiteral("Google"), QStringLiteral("https://www.google.com/search?q=%1")},
        {QStringLiteral("bing"), QStringLiteral("Bing"), QStringLiteral("https://www.bing.com/search?q=%1")},
        {QStringLiteral("ecosia"), QStringLiteral("Ecosia"), QStringLiteral("https://www.ecosia.org/search?q=%1")},
        {QStringLiteral("startpage"), QStringLiteral("Startpage"),
            QStringLiteral("https://www.startpage.com/sp/search?query=%1")},
    };
    return engines;
}

SearchEngine searchEngine(const QString& id)
{
    for (const SearchEngine& e : searchEngines())
        if (e.id == id)
            return e;
    return searchEngines().first();
}

static bool looksLikeHost(const QString& host)
{
    if (host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0)
        return true;
    // QHostAddress also takes "42" and "1.5", which people mean as numbers.
    static const QRegularExpression v4(QStringLiteral("^\\d+\\.\\d+\\.\\d+\\.\\d+$"));
    if (v4.match(host).hasMatch())
        return !QHostAddress(host).isNull();
    if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']')))
        return !QHostAddress(host.mid(1, host.size() - 2)).isNull();
    static const QRegularExpression name(
        QStringLiteral(
            "^(?:[\\p{L}\\p{N}_](?:[\\p{L}\\p{N}_-]*[\\p{L}\\p{N}_])?\\.)+(?:\\p{L}{2,}|xn--[a-z0-9-]+)\\.?$"),
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    return name.match(host).hasMatch();
}

QUrl fromInput(const QString& text, const SearchEngine& engine)
{
    const QString t = text.trimmed();
    if (t.isEmpty())
        return {};
    if (t.compare(QLatin1String("about:blank"), Qt::CaseInsensitive) == 0)
        return QUrl(QStringLiteral("about:blank"));

    static const QRegularExpression scheme(
        QStringLiteral("^(https?|file|view-source):"), QRegularExpression::CaseInsensitiveOption);
    if (scheme.match(t).hasMatch())
    {
        const QUrl url(t, QUrl::TolerantMode);
        if (url.isValid())
            return url;
    }
    if (t.startsWith(QLatin1Char('/')) && QFileInfo::exists(t))
        return QUrl::fromLocalFile(t);

    static const QRegularExpression space(QStringLiteral("\\s"));
    if (!t.contains(space))
    {
        static const QRegularExpression parts(QStringLiteral("^(\\[[^\\]]+\\]|[^/?#:@]+)(:\\d{1,5})?([/?#].*)?$"));
        const QRegularExpressionMatch m = parts.match(t);
        if (m.hasMatch() && looksLikeHost(m.captured(1)))
        {
            // Machines on the desk rarely have a certificate.
            const QString host = m.captured(1);
            const bool local = host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0 ||
                               !QHostAddress(host).isNull() || host.startsWith(QLatin1Char('['));
            const QUrl url((local ? QStringLiteral("http://") : QStringLiteral("https://")) + t, QUrl::TolerantMode);
            if (url.isValid())
                return url;
        }
    }
    return QUrl(engine.address.arg(QString::fromLatin1(QUrl::toPercentEncoding(t))));
}

bool isOpen(const QUrl& url)
{
    if (url.scheme() != QLatin1String("http"))
        return false;
    const QString host = url.host().toLower();
    return host != QLatin1String("localhost") && !host.endsWith(QLatin1String(".localhost")) &&
           !QHostAddress(host).isLoopback();
}

bool couldBeSecure(const QUrl& url)
{
    const QString host = url.host().toLower();
    static const QStringList local = {QStringLiteral(".local"), QStringLiteral(".lan"), QStringLiteral(".home"),
        QStringLiteral(".internal"), QStringLiteral(".home.arpa"), QStringLiteral(".fritz.box")};
    for (const QString& ending : local)
        if (host.endsWith(ending))
            return false;
    return isOpen(url) && url.port() == -1 && host.contains(QLatin1Char('.')) && QHostAddress(host).isNull();
}

QString site(const QUrl& url)
{
    if (url.host().isEmpty())
        return display(url);
    QString host = url.host(QUrl::FullyEncoded);
    if (host.startsWith(QLatin1String("www.")))
        host.remove(0, 4);
    return host;
}

QString display(const QUrl& url)
{
    if (url.isEmpty() || url.scheme() == QLatin1String("about"))
        return {};
    if (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))
        return url.toDisplayString();
    QString s = url.host(QUrl::FullyEncoded);
    if (url.port() != -1)
        s += QLatin1Char(':') + QString::number(url.port());
    const QString path = url.toDisplayString(QUrl::RemoveScheme | QUrl::RemoveAuthority);
    if (path != QLatin1String("/"))
        s += path;
    // The one thing worth seeing about the scheme is that it's not encrypted.
    return url.scheme() == QLatin1String("http") ? QStringLiteral("http://") + s : s;
}
} // namespace Address
