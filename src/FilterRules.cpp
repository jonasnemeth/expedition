#include "FilterRules.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <algorithm>

static constexpr char anyHost[] = "^[^:]+://+([^:/]+\\.)?";
static constexpr char separator[] = "[^a-zA-Z0-9_.%-]";
static constexpr int selectorsPerRule = 60;

static QByteArray rule(const QJsonObject& trigger, const char* action, const QString& selector = {})
{
    QJsonObject a{{QStringLiteral("type"), QLatin1String(action)}};
    if (!selector.isEmpty())
        a.insert(QStringLiteral("selector"), selector);
    return QJsonDocument(QJsonObject{{QStringLiteral("trigger"), trigger}, {QStringLiteral("action"), a}})
        .toJson(QJsonDocument::Compact);
}

static bool isPlainHost(const QString& s)
{
    static const QRegularExpression host(QStringLiteral("^[a-z0-9_-]+(\\.[a-z0-9_-]+)+$"));
    return host.match(s).hasMatch();
}

static QString escaped(QChar c)
{
    static const QString special = QStringLiteral(".+?$^{}()[]\\|");
    return special.contains(c) ? QLatin1Char('\\') + QString(c) : QString(c);
}

static bool isAscii(const QString& s)
{
    return std::all_of(s.begin(), s.end(), [](QChar c) { return c.unicode() > 31 && c.unicode() < 127; });
}

QString FilterRules::pattern(const QString& filter)
{
    QString f = filter;
    if (!isAscii(f))
        return {};
    if (f.size() > 2 && f.startsWith(QLatin1Char('/')) && f.endsWith(QLatin1Char('/')))
    {
        // A regular expression already. WebKit knows only the basics of them.
        f = f.mid(1, f.size() - 2);
        f.replace(QLatin1String("\\/"), QLatin1String("/"));
        static const QRegularExpression tooMuch(
            QStringLiteral("[|{}]|\\(\\?|\\\\[a-zA-Z0-9]|[*+?]\\?|\\[\\]|\\[\\^\\]"));
        static const QRegularExpression inMiddle(QStringLiteral("(?<![\\[\\\\])\\^|(?<!\\\\)\\$(?!$)"));
        const auto caret = inMiddle.match(f, f.startsWith(QLatin1Char('^')) ? 1 : 0);
        if (tooMuch.match(f).hasMatch() || caret.hasMatch() || !QRegularExpression(f).isValid())
            return {};
        // One that's true of anything would block everything.
        return QRegularExpression(f).match(QStringLiteral("https://example.org/")).hasMatch() ? QString() : f;
    }
    QString out;
    bool endsHere = false;
    if (f.startsWith(QLatin1String("||")))
    {
        out = QLatin1String(anyHost);
        f.remove(0, 2);
    }
    else if (f.startsWith(QLatin1Char('|')))
    {
        out = QStringLiteral("^");
        f.remove(0, 1);
    }
    if (f.endsWith(QLatin1Char('|')))
    {
        endsHere = true;
        f.chop(1);
    }
    const bool hostOnly = out.size() > 1 && f.endsWith(QLatin1Char('^')) && isPlainHost(f.chopped(1));
    while (out.isEmpty() && f.startsWith(QLatin1Char('*')))
        f.remove(0, 1);
    while (!endsHere && f.endsWith(QLatin1Char('*')))
        f.chop(1);
    if (hostOnly)
        return out + f.chopped(1).replace(QLatin1Char('.'), QLatin1String("\\.")) + QStringLiteral("[/:]");
    for (const QChar c : std::as_const(f))
    {
        if (c == QLatin1Char('*'))
            out += QStringLiteral(".*");
        else if (c == QLatin1Char('^'))
            out += QLatin1String(separator);
        else
            out += escaped(c);
    }
    if (endsHere)
        out += QLatin1Char('$');
    return out.isEmpty() ? QStringLiteral(".*") : out;
}

// What's between !#if and !#endif is for some browsers only. This one is none of
// those the lists know, except that it can hide elements with CSS.
static bool holds(QString condition)
{
    condition.remove(QLatin1Char(' ')).remove(QLatin1Char('(')).remove(QLatin1Char(')'));
    for (const QString& any : condition.split(QStringLiteral("||")))
    {
        bool all = true;
        for (QString one : any.split(QStringLiteral("&&")))
        {
            const bool no = one.startsWith(QLatin1Char('!'));
            if (no)
                one.remove(0, 1);
            all = all && (one == QLatin1String("cap_user_stylesheet") || one == QLatin1String("true")) != no;
        }
        if (all)
            return true;
    }
    return false;
}

QStringList FilterRules::linesFor(const QString& list)
{
    QStringList out;
    QList<bool> open;
    for (const QStringView raw : QStringView(list).split(QLatin1Char('\n')))
    {
        const QStringView line = raw.trimmed();
        if (line.startsWith(QLatin1String("!#if")))
        {
            open << holds(line.mid(4).toString());
        }
        else if (line.startsWith(QLatin1String("!#else")))
        {
            if (!open.isEmpty())
                open.last() = !open.last();
        }
        else if (line.startsWith(QLatin1String("!#endif")))
        {
            if (!open.isEmpty())
                open.removeLast();
        }
        else if (!line.isEmpty() && !open.contains(false) &&
                 (!line.startsWith(QLatin1Char('!')) || line.startsWith(QLatin1String("!#include"))))
        {
            out << line.toString();
        }
    }
    return out;
}

void FilterRules::read(const QString& list)
{
    static const QRegularExpression mark(QStringLiteral("#(@?)([$?%^]*)#"));
    static const QRegularExpression hosts(QStringLiteral("^(?:0\\.0\\.0\\.0|127\\.0\\.0\\.1)\\s+(\\S+)"));
    for (QString line : linesFor(list))
    {
        if (line.startsWith(QLatin1Char('[')) || line.startsWith(QLatin1Char('!')) ||
            line.startsWith(QLatin1String("# ")) || line == QLatin1String("#"))
            continue;
        if (line.contains(QLatin1Char('#')))
        {
            const auto m = mark.match(line);
            // Between two # there may be a letter for the kind; only the plain ones are CSS.
            if (m.hasMatch() && (m.capturedStart() == 0 || !line.at(m.capturedStart() - 1).isSpace()))
            {
                if (m.captured(2).isEmpty())
                    readElement(line, int(m.capturedStart()), int(m.capturedLength()), !m.captured(1).isEmpty());
                continue;
            }
        }
        const auto host = hosts.match(line);
        if (host.hasMatch())
            line = host.captured(1);
        const qsizetype comment = line.indexOf(QLatin1String(" #"));
        if (comment > 0)
            line = line.left(comment).trimmed();
        if (isPlainHost(line))
            line = QStringLiteral("||%1^").arg(line);
        if (!line.contains(QLatin1Char(' ')))
            readRequest(line);
    }
}

// Where a filter applies: whole domains, or `name.*` for a name under any ending.
// WebKit takes the first as they are, the second as addresses.
static bool addPlaces(QJsonObject& trigger, const QStringList& on, const QStringList& notOn)
{
    const QStringList& places = on.isEmpty() ? notOn : on;
    if (places.isEmpty())
        return true;
    const bool anyEnding =
        std::any_of(places.begin(), places.end(), [](const QString& d) { return d.endsWith(QLatin1String(".*")); });
    QJsonArray list;
    for (const QString& d : places)
    {
        const QString name = anyEnding && d.endsWith(QLatin1String(".*")) ? d.chopped(2) : d;
        if (!isAscii(d) || d.startsWith(QLatin1Char('/')) || name.contains(QLatin1Char('*')) || name.isEmpty())
            continue;
        if (!anyEnding)
            list << QLatin1Char('*') + d.toLower();
        else
            list << QLatin1String(anyHost) + QString(name).toLower().replace(QLatin1Char('.'), QLatin1String("\\.")) +
                        (d.endsWith(QLatin1String(".*")) ? QStringLiteral("\\.[^/]+/") : QStringLiteral("[/:]"));
    }
    if (list.isEmpty())
        return on.isEmpty();
    trigger.insert(on.isEmpty() ? (anyEnding ? QStringLiteral("unless-top-url") : QStringLiteral("unless-domain"))
                                : (anyEnding ? QStringLiteral("if-top-url") : QStringLiteral("if-domain")),
        list);
    return true;
}

void FilterRules::readRequest(QString line)
{
    const QString whole = line;
    const bool exception = line.startsWith(QLatin1String("@@"));
    if (exception)
        line.remove(0, 2);
    // Options come after the last $, unless that belongs to a regular expression.
    QStringList options;
    const qsizetype dollar = line.lastIndexOf(QLatin1Char('$'));
    static const QRegularExpression looksLikeOptions(QStringLiteral("^~?[a-z0-9_-]+(=|,|$)"));
    if (dollar >= 0 && looksLikeOptions.match(line.mid(dollar + 1)).hasMatch())
    {
        options = line.mid(dollar + 1).split(QLatin1Char(','));
        line = line.left(dollar);
    }

    using namespace Qt::StringLiterals;
    static const QHash<QString, QString> kinds = {
        {u"script"_s, u"script"_s},
        {u"image"_s, u"image"_s},
        {u"stylesheet"_s, u"style-sheet"_s},
        {u"css"_s, u"style-sheet"_s},
        {u"font"_s, u"font"_s},
        {u"media"_s, u"media"_s},
        {u"xmlhttprequest"_s, u"fetch"_s},
        {u"xhr"_s, u"fetch"_s},
        {u"ping"_s, u"ping"_s},
        {u"beacon"_s, u"ping"_s},
        {u"websocket"_s, u"websocket"_s},
        {u"other"_s, u"other"_s},
    };
    static const QStringList everyKind = {u"script"_s, u"image"_s, u"svg-document"_s, u"style-sheet"_s, u"font"_s,
        u"media"_s, u"fetch"_s, u"ping"_s, u"websocket"_s, u"other"_s};
    QSet<QString> wanted, unwanted;
    QStringList on, notOn;
    bool insist = false, frames = false, notFrames = false, page = false, noGeneric = false, noHiding = false,
         caseMatters = false;
    int party = 0;
    for (QString option : std::as_const(options))
    {
        const bool no = option.startsWith(QLatin1Char('~'));
        if (no)
            option.remove(0, 1);
        const QString name = option.section(QLatin1Char('='), 0, 0), value = option.section(QLatin1Char('='), 1);
        if (const auto kind = kinds.constFind(name); kind != kinds.constEnd())
        {
            (no ? unwanted : wanted) << *kind;
            if (*kind == QLatin1String("image"))
                (no ? unwanted : wanted) << QStringLiteral("svg-document");
        }
        else if (name == QLatin1String("third-party") || name == QLatin1String("3p"))
        {
            party = no ? 1 : 3;
        }
        else if (name == QLatin1String("first-party") || name == QLatin1String("1p"))
        {
            party = no ? 3 : 1;
        }
        else if (name == QLatin1String("subdocument") || name == QLatin1String("frame"))
        {
            (no ? notFrames : frames) = true;
        }
        else if (name == QLatin1String("document") || name == QLatin1String("doc"))
        {
            page = !no;
        }
        else if (name == QLatin1String("important"))
        {
            insist = true;
        }
        else if (name == QLatin1String("match-case"))
        {
            caseMatters = true;
        }
        else if (name == QLatin1String("generichide") || name == QLatin1String("ghide"))
        {
            noGeneric = true;
        }
        else if (name == QLatin1String("elemhide") || name == QLatin1String("ehide"))
        {
            noHiding = true;
        }
        else if (name == QLatin1String("domain") || name == QLatin1String("from"))
        {
            for (const QString& d : value.split(QLatin1Char('|'), Qt::SkipEmptyParts))
                d.startsWith(QLatin1Char('~')) ? notOn << d.mid(1) : on << d;
        }
        else if (name == QLatin1String("badfilter"))
        {
            QStringList rest = options;
            rest.removeAll(QStringLiteral("badfilter"));
            m_retracted << (exception ? QStringLiteral("@@") : QString()) + line +
                               (rest.isEmpty() ? QString() : QLatin1Char('$') + rest.join(QLatin1Char(',')));
            return;
        }
        else if (name == QLatin1String("redirect") || name == QLatin1String("all") || name == QLatin1String("_") ||
                 (name == QLatin1String("reason")))
        {
            // Blocking is most of it.
        }
        else if (!no || name != QLatin1String("object"))
        {
            return; // does something WebKit has no rule for
        }
    }

    const QString regex = pattern(line);
    if (regex.isNull() || (regex == QLatin1String(".*") && on.isEmpty()))
        return;
    // "Everywhere here but not there" is one thing too many for a rule.
    if (!on.isEmpty())
        for (const QString& no : std::as_const(notOn))
            for (const QString& yes : std::as_const(on))
                if (!exception && no.endsWith(QLatin1Char('.') + yes))
                    return;
    QJsonObject trigger{{QStringLiteral("url-filter"), regex}};
    if (caseMatters)
        trigger.insert(QStringLiteral("url-filter-is-case-sensitive"), true);

    if (exception && (noGeneric || noHiding))
    {
        if (!addPlaces(trigger, on, notOn))
            return;
        trigger.insert(QStringLiteral("resource-type"), QJsonArray{QStringLiteral("document")});
        (noHiding ? m_noHiding : m_noGeneric) << rule(trigger, "ignore-previous-rules");
        if (wanted.isEmpty() && !frames && !page)
            return;
    }
    if (page && !exception)
        return; // whole sites are the user's own choice
    if (exception && page)
    {
        m_allowPages << rule(
            {{QStringLiteral("url-filter"), QStringLiteral(".*")}, {QStringLiteral("if-top-url"), QJsonArray{regex}}},
            "ignore-previous-rules");
        return;
    }
    trigger = {{QStringLiteral("url-filter"), regex}};
    if (caseMatters)
        trigger.insert(QStringLiteral("url-filter-is-case-sensitive"), true);
    if (!addPlaces(trigger, on, notOn))
        return;

    QList<QByteArray> made;
    const char* action = exception ? "ignore-previous-rules" : "block";
    const bool anyKind = wanted.isEmpty() && !frames;
    if (party)
        trigger.insert(QStringLiteral("load-type"),
            QJsonArray{party == 3 ? QStringLiteral("third-party") : QStringLiteral("first-party")});
    if (!anyKind || !unwanted.isEmpty() || notFrames || (!exception && party == 1))
    {
        QStringList list;
        if (anyKind)
        {
            for (const QString& kind : everyKind)
                if (!unwanted.contains(kind))
                    list << kind;
        }
        else
        {
            list = wanted.values();
            list.sort();
        }
        if (!list.isEmpty())
        {
            QJsonObject t = trigger;
            t.insert(QStringLiteral("resource-type"), QJsonArray::fromStringList(list));
            made << rule(t, action);
        }
        if (frames || (anyKind && !notFrames))
        {
            QJsonObject t = trigger;
            t.insert(QStringLiteral("resource-type"), QJsonArray{QStringLiteral("document")});
            t.insert(QStringLiteral("load-context"), QJsonArray{QStringLiteral("child-frame")});
            made << rule(t, action);
        }
    }
    else
    {
        // Anything, but not the page itself when the user goes there: that load is
        // never a third party's.
        if (!exception && !party)
            trigger.insert(QStringLiteral("load-type"), QJsonArray{QStringLiteral("third-party")});
        made << rule(trigger, action);
    }
    for (const QByteArray& r : std::as_const(made))
    {
        const QByteArray key = (insist && !exception ? "!" : "") + r;
        if (m_known.contains(key))
            continue;
        m_known << key;
        m_pending << qMakePair(whole, key);
    }
}

// CSS doesn't allow :has() within :has(), and one selector that isn't valid takes
// the others of its rule along.
static bool hasWithinHas(const QString& selector)
{
    static const QLatin1String has(":has(");
    int depth = 0, since = -1;
    for (qsizetype i = 0; i < selector.size(); ++i)
    {
        const QChar c = selector[i];
        if (QStringView(selector).mid(i).startsWith(has))
        {
            if (since >= 0)
                return true;
            since = depth;
        }
        if (c == QLatin1Char('('))
            ++depth;
        else if (c == QLatin1Char(')') && --depth == since)
            since = -1;
    }
    return false;
}

void FilterRules::readElement(const QString& line, int mark, int markLength, bool exception)
{
    const QString selector = line.mid(mark + markLength).trimmed();
    // Beyond CSS: uBlock's and Adblock Plus' own additions, and code.
    static const QRegularExpression beyond(
        QStringLiteral("^\\+js\\(|^\\^|^script:|:(has-text|contains|matches-|xpath|upward|nth-ancestor|remove|style|"
                       "min-text-length|others|watch-attr|if\\(|if-not|spath|shadow|-abp-|properties)|[{}]|/\\*"));
    if (selector.isEmpty() || !isAscii(selector) || beyond.match(selector).hasMatch() || hasWithinHas(selector))
        return;
    QStringList on, notOn;
    for (const QString& d : line.left(mark).toLower().split(QLatin1Char(','), Qt::SkipEmptyParts))
        d.startsWith(QLatin1Char('~')) ? notOn << d.mid(1).trimmed() : on << d.trimmed();
    if (exception)
    {
        if (on.isEmpty())
            m_shown[selector] << QString();
        for (const QString& d : std::as_const(on))
            m_shown[selector] << d;
        return;
    }
    Hidden& h = m_hidden[selector];
    if (on.isEmpty())
        h.everywhere = true;
    for (const QString& d : std::as_const(on))
        h.on << d;
    if (on.isEmpty())
        for (const QString& d : std::as_const(notOn))
            h.notOn << d;
}

static QByteArray joined(const QList<QByteArray>& rules)
{
    // WebKit won't take an empty set.
    if (rules.isEmpty())
        return R"([{"trigger":{"url-filter":"^nothing:"},"action":{"type":"block"}}])";
    return '[' + rules.join(",\n") + ']';
}

FilterRules::Places FilterRules::places() const
{
    // Which selectors go together: the same places, so that one rule serves many.
    Places out;
    for (auto it = m_hidden.constBegin(); it != m_hidden.constEnd(); ++it)
    {
        const QSet<QString> shown = m_shown.value(it.key());
        if (shown.contains(QString()))
            continue;
        if (it->everywhere)
        {
            QStringList notOn = (it->notOn + shown).values();
            notOn.sort();
            notOn.isEmpty() ? out.everywhere << it.key() : out.except[notOn.join(QLatin1Char(','))] << it.key();
        }
        else
        {
            QStringList on = (it->on - shown).values();
            on.sort();
            if (!on.isEmpty())
                out.only[on.join(QLatin1Char(','))] << it.key();
        }
    }
    return out;
}

FilterRules::Sets FilterRules::sets() const
{
    Sets out;

    QList<QByteArray> block, allow, insist;
    for (const auto& [line, made] : m_pending)
    {
        if (m_retracted.contains(line))
            continue;
        if (made.startsWith('!'))
            insist << made.mid(1);
        else
            (line.startsWith(QLatin1String("@@")) ? allow : block) << made;
    }
    // An exception only counts for rules before it in the same set, so each set
    // gets all of them.
    const QList<QByteArray> after = allow + insist + m_allowPages;
    const qsizetype room = qMax<qsizetype>(1000, mostRules - after.size());
    for (qsizetype i = 0; i == 0 || i < block.size(); i += room)
        out.requests << joined(block.mid(i, room) + after);

    auto [everywhere, except, only] = places();
    everywhere.sort();
    QList<QByteArray> elements;
    const QJsonObject any{{QStringLiteral("url-filter"), QStringLiteral(".*")}};
    auto add = [&](QStringList selectors, const QJsonObject& trigger) {
        selectors.sort();
        for (qsizetype i = 0; i < selectors.size(); i += selectorsPerRule)
            elements << rule(
                trigger, "css-display-none", selectors.mid(i, selectorsPerRule).join(QStringLiteral(", ")));
        out.count += int(selectors.size());
    };
    add(everywhere, any);
    for (auto it = except.constBegin(); it != except.constEnd(); ++it)
    {
        QJsonObject trigger = any;
        addPlaces(trigger, {}, it.key().split(QLatin1Char(',')));
        add(*it, trigger);
    }
    elements += m_noGeneric;
    for (auto it = only.constBegin(); it != only.constEnd(); ++it)
    {
        QJsonObject trigger = any;
        if (addPlaces(trigger, it.key().split(QLatin1Char(',')), {}))
            add(*it, trigger);
    }
    elements += m_noHiding + m_allowPages;
    out.elements = joined(elements);
    out.count += int(block.size() + after.size());
    return out;
}

// Fields with tabs between them: what it does, its conditions, the addresses. What
// the letters mean is said in RequestRules.cpp.
QByteArray FilterRules::lines(int* count) const
{
    QByteArray out;
    int n = 0;
    const auto request = [&](char kind, const QByteArray& made) {
        const QJsonObject t = QJsonDocument::fromJson(made).object().value(QLatin1String("trigger")).toObject();
        const auto list = [&t](const char* key) {
            QStringList all;
            for (const QJsonValue& v : t.value(QLatin1String(key)).toArray())
                all << v.toString();
            return all.join(QLatin1Char(' ')).toLatin1();
        };
        QByteArray flags;
        if (t.value(QLatin1String("url-filter-is-case-sensitive")).toBool())
            flags += 'c';
        const QByteArray party = list("load-type");
        if (!party.isEmpty())
            flags += party.startsWith('t') ? '3' : '1';
        QByteArray where;
        for (const auto& [key, letter] : {std::pair("if-domain", 'D'), std::pair("unless-domain", 'd'),
                 std::pair("if-top-url", 'T'), std::pair("unless-top-url", 't')})
            if (t.contains(QLatin1String(key)))
                where = letter + list(key);
        out += QByteArray(1, kind) + '\t' + flags + '\t' + list("resource-type") + '\t' + where + '\t' +
               t.value(QLatin1String("url-filter")).toString().toLatin1() + '\n';
        ++n;
    };
    for (const auto& [line, made] : m_pending)
        if (!m_retracted.contains(line))
            made.startsWith('!') ? request('I', made.mid(1))
                                 : request(line.startsWith(QLatin1String("@@")) ? 'A' : 'B', made);
    for (const QByteArray& made : m_allowPages)
        request('P', made);
    for (const QByteArray& made : m_noGeneric)
        request('g', made);
    for (const QByteArray& made : m_noHiding)
        request('h', made);
    const auto selectors = [&](char kind, const QString& on, QStringList all) {
        all.sort();
        for (qsizetype i = 0; i < all.size(); i += selectorsPerRule)
            out += QByteArray(1, kind) + '\t' + on.toLatin1() + '\t' +
                   all.mid(i, selectorsPerRule).join(QStringLiteral(", ")).toLatin1().replace('\t', ' ') + '\n';
        n += int(all.size());
    };
    const Places p = places();
    selectors('E', {}, p.everywhere);
    for (auto it = p.except.constBegin(); it != p.except.constEnd(); ++it)
        selectors('X', it.key(), *it);
    for (auto it = p.only.constBegin(); it != p.only.constEnd(); ++it)
        selectors('O', it.key(), *it);
    if (count)
        *count = n;
    return out;
}
