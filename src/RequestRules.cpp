#include "RequestRules.h"

#include <algorithm>

// How FilterRules begins a pattern that's about a host.
static constexpr char anyHost[] = "^[^:]+://+([^:/]+\\.)?";

static bool isWord(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '%';
}

// "example.org" and all its subdomains; "example.*" is it under any ending.
static bool isAt(const QString& host, const QString& place)
{
    if (place.endsWith(QLatin1String(".*")))
    {
        const QString name = place.chopped(1);
        return host.startsWith(name) || host.contains(QLatin1Char('.') + name);
    }
    return host == place ||
           (host.size() > place.size() && host.endsWith(place) && host.at(host.size() - place.size() - 1) == u'.');
}

QString RequestRules::site(const QString& host)
{
    // Enough for telling a page's own servers from others': two labels, or three
    // where the second is one of the usual "co", "com" and so on below a country.
    static const QStringList general = {QStringLiteral("co"), QStringLiteral("com"), QStringLiteral("net"),
        QStringLiteral("org"), QStringLiteral("ac"), QStringLiteral("gov"), QStringLiteral("edu"), QStringLiteral("or"),
        QStringLiteral("ne")};
    const QStringList labels = host.split(QLatin1Char('.'));
    if (labels.size() < 3 || QStringView(labels.last()).front().isDigit())
        return host;
    const bool three = labels.last().size() == 2 && general.contains(labels[labels.size() - 2]);
    return labels.mid(labels.size() - (three ? 3 : 2)).join(QLatin1Char('.'));
}

RequestRules::RequestRules(const QByteArray& lines)
{
    for (qsizetype from = 0; from < lines.size();)
    {
        qsizetype to = lines.indexOf('\n', from);
        if (to < 0)
            to = lines.size();
        const QByteArrayList f = lines.mid(from, to - from).split('\t');
        from = to + 1;
        const char kind = f.first().isEmpty() ? 0 : f.first().front();
        if (kind == 'E' && f.size() == 3)
        {
            m_everywhere += f[2] + "{display:none!important}\n";
        }
        else if (kind == 'X' && f.size() == 3)
        {
            m_except << Hidden{QString::fromLatin1(f[1]).split(QLatin1Char(',')), f[2]};
        }
        else if (kind == 'O' && f.size() == 3)
        {
            for (const QString& place : QString::fromLatin1(f[1]).split(QLatin1Char(',')))
            {
                if (place.endsWith(QLatin1String(".*")))
                    m_onlyAnyEnding.append({place, f[2]});
                else
                    m_only[place].append(f[2]);
            }
        }
        else if (f.size() == 5)
        {
            Rule r;
            r.kind = kind;
            r.caseMatters = f[1].contains('c');
            r.party = f[1].contains('3') ? 3 : f[1].contains('1') ? 1 : 0;
            r.kinds = f[2].isEmpty() ? QByteArray() : ' ' + f[2] + ' ';
            r.where = f[3].isEmpty() ? 0 : f[3].front();
            r.places = f[3].mid(1);
            r.pattern = f[4];
            m_rules.push_back(std::move(r));
            kind == 'P' || kind == 'g' || kind == 'h' ? void(m_pages << int(m_rules.size()) - 1)
                                                      : file(int(m_rules.size()) - 1);
        }
    }
}

// Under which word or host a rule is found.
void RequestRules::file(int index)
{
    const QByteArray& p = m_rules[size_t(index)].pattern;
    const bool host = p.startsWith(anyHost);
    // Letters as they are; 0 for anything that stands for something else.
    struct Part
    {
        char c;
        bool end; // stands for what can't be in a word
    };
    QList<Part> parts;
    for (qsizetype i = host ? qsizetype(sizeof anyHost) - 1 : 0; i < p.size(); ++i)
    {
        if (p[i] == '\\' && i + 1 < p.size())
        {
            const char c = p[++i];
            // \d, \w and such would be more than a letter.
            parts << (isWord(char(tolower(c))) ? Part{0, false} : Part{c, true});
        }
        else if (p[i] == '[')
        {
            const qsizetype close = p.indexOf(']', i + 2);
            const bool ends = p.mid(i, close - i + 1) == "[/:]" || p.mid(i, 3) == "[^a";
            parts << Part{0, ends};
            i = close < 0 ? p.size() : close;
        }
        else if (QByteArrayView(".*+?()|{}^$").contains(p[i]))
        {
            // What repeats or may be missing takes the letter before it along.
            if (QByteArrayView("*+?{").contains(p[i]) && !parts.isEmpty())
                parts.last() = {0, false};
            parts << Part{0, p[i] == '^' && i == 0};
        }
        else
        {
            const char c = char(tolower(p[i]));
            parts << Part{c, !isWord(c)};
        }
    }
    if (p.contains('|') || p.contains('('))
        if (!host || p.indexOf('(', qsizetype(sizeof anyHost) - 1) >= 0 || p.contains('|'))
        {
            m_others << index;
            return;
        }
    if (host)
    {
        QString name;
        qsizetype i = 0;
        while (i < parts.size() && parts[i].c && (isWord(parts[i].c) || QByteArrayView(".-_").contains(parts[i].c)))
            name += QLatin1Char(parts[i++].c);
        if (i < parts.size() && parts[i].end && name.contains(QLatin1Char('.')) && !name.endsWith(QLatin1Char('.')))
        {
            m_byHost[name] << index;
            return;
        }
    }
    QByteArray best;
    for (qsizetype i = 0; i < parts.size();)
    {
        if (!isWord(parts[i].c))
        {
            ++i;
            continue;
        }
        const qsizetype from = i;
        QByteArray word;
        while (i < parts.size() && isWord(parts[i].c))
            word += parts[i++].c;
        const bool whole = (from == 0 ? host : parts[from - 1].end) && i < parts.size() && parts[i].end;
        // These are in nearly every address.
        static const QByteArrayList common = {"http", "https", "www", "com", "js", "html", "php", "png", "jpg"};
        if (whole && word.size() > best.size() && word.size() > 1 && !common.contains(word))
            best = word;
    }
    best.isEmpty() ? m_others << index : m_byWord[best] << index;
}

template <typename F> void RequestRules::candidates(const Request& r, F&& each) const
{
    const auto all = [&](const QList<int>& list) {
        for (const int i : list)
            each(m_rules[size_t(i)]);
    };
    for (qsizetype from = 0;;)
    {
        if (const auto it = m_byHost.constFind(r.host.mid(from)); it != m_byHost.constEnd())
            all(*it);
        const qsizetype dot = r.host.indexOf(QLatin1Char('.'), from);
        if (dot < 0)
            break;
        from = dot + 1;
    }
    QByteArrayList seen;
    QByteArray word;
    const QByteArray url = r.url.toLower().toLatin1() + '/';
    for (const char c : url)
    {
        if (isWord(c))
        {
            word += c;
            continue;
        }
        if (word.size() > 1 && !seen.contains(word))
        {
            seen << word;
            if (const auto it = m_byWord.constFind(word); it != m_byWord.constEnd())
                all(*it);
        }
        word.clear();
    }
    all(m_others);
}

static bool anyOf(const QByteArray& patterns, const QString& in)
{
    static QHash<QByteArray, QRegularExpression> made;
    for (const QByteArray& p : patterns.split(' '))
    {
        auto it = made.constFind(p);
        if (it == made.constEnd())
            it = made.insert(p, QRegularExpression(QString::fromLatin1(p), QRegularExpression::CaseInsensitiveOption));
        if (it->match(in).hasMatch())
            return true;
    }
    return false;
}

bool RequestRules::applies(const Rule& rule, const Request& r)
{
    if (rule.party && r.foreign != (rule.party == 3))
        return false;
    if (!rule.kinds.isEmpty() && !rule.kinds.contains(' ' + r.kind + ' '))
        return false;
    if (!rule.where)
        return true;
    const bool addresses = rule.where == 'T' || rule.where == 't';
    bool there = false;
    if (addresses)
    {
        there = anyOf(rule.places, r.page);
    }
    else
    {
        const QByteArrayList places = rule.places.split(' ');
        there = std::any_of(places.begin(), places.end(),
            [&r](const QByteArray& p) { return isAt(r.pageHost, QString::fromLatin1(p.mid(1))); }); // after the *
    }
    return there == (rule.where == 'D' || rule.where == 'T');
}

bool RequestRules::matches(const Rule& rule, const Request& r)
{
    if (!applies(rule, r))
        return false;
    if (rule.pattern == ".*")
        return true;
    if (!rule.expression)
        rule.expression = std::make_unique<QRegularExpression>(QString::fromLatin1(rule.pattern),
            rule.caseMatters ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption);
    return rule.expression->match(r.url).hasMatch();
}

bool RequestRules::blocks(const QUrl& request, const QByteArray& kind, const QUrl& page) const
{
    Request r{request.toString(QUrl::FullyEncoded), request.host().toLower(), page.toString(QUrl::FullyEncoded),
        page.host().toLower(), kind, false};
    r.foreign = site(r.host) != site(r.pageHost);
    bool block = false, insist = false, allow = false;
    candidates(r, [&](const Rule& rule) {
        // One of each kind is enough to know.
        bool& answer = rule.kind == 'B' ? block : rule.kind == 'I' ? insist : allow;
        if (!answer)
            answer = matches(rule, r);
    });
    if (!insist && (!block || allow))
        return false;
    return std::none_of(m_pages.begin(), m_pages.end(), [&](int i) {
        const Rule& rule = m_rules[size_t(i)];
        return rule.kind == 'P' && matches(rule, r);
    });
}

QString RequestRules::hides(const QUrl& page) const
{
    const QString host = page.host().toLower();
    if (host.isEmpty())
        return {};
    const Request r{
        page.toString(QUrl::FullyEncoded), host, page.toString(QUrl::FullyEncoded), host, "document", false};
    bool general = true;
    for (const int i : m_pages)
    {
        const Rule& rule = m_rules[size_t(i)];
        if (rule.kind == 'g' && !general)
            continue;
        if (!matches(rule, r))
            continue;
        if (rule.kind != 'g')
            return {}; // nothing is hidden there
        general = false;
    }
    QByteArray out;
    if (general)
    {
        out = m_everywhere;
        for (const Hidden& h : m_except)
            if (std::none_of(h.places.begin(), h.places.end(), [&](const QString& p) { return isAt(host, p); }))
                out += h.selectors + "{display:none!important}\n";
    }
    for (qsizetype from = 0;;)
    {
        for (const QByteArray& selectors : m_only.value(host.mid(from)))
            out += selectors + "{display:none!important}\n";
        const qsizetype dot = host.indexOf(QLatin1Char('.'), from);
        if (dot < 0)
            break;
        from = dot + 1;
    }
    for (const auto& [place, selectors] : m_onlyAnyEnding)
        if (isAt(host, place))
            out += selectors + "{display:none!important}\n";
    return QString::fromLatin1(out);
}
