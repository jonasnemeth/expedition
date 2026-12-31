// Checks requests against the filters, for an engine that has no such thing itself.
// WebKit does (FilterRules::sets); this is for Chromium.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <memory>

class RequestRules
{
  public:
    // What FilterRules::lines() made.
    explicit RequestRules(const QByteArray& lines);

    // KIND as WebKit calls them: "script", "image" and so on; "document" is a frame.
    // PAGE is what the address field shows.
    bool blocks(const QUrl& request, const QByteArray& kind, const QUrl& page) const;
    // A style sheet that hides what ads would leave behind on PAGE.
    QString hides(const QUrl& page) const;
    qsizetype size() const { return m_rules.size(); }

    static QString site(const QString& host); // "example.co.uk" of "www.example.co.uk"

  private:
    struct Rule
    {
        char kind;
        char party = 0; // 1: the page's own, 3: others', 0: either
        char where = 0; // D, d: domains, T, t: addresses of pages; small letters: not there
        bool caseMatters = false;
        QByteArray kinds, places, pattern;
        mutable std::unique_ptr<QRegularExpression> expression; // once it's needed
    };
    struct Hidden
    {
        QStringList places;
        QByteArray selectors;
    };
    struct Request
    {
        QString url, host, page, pageHost;
        QByteArray kind;
        bool foreign;
    };
    static bool matches(const Rule& rule, const Request& r);
    static bool applies(const Rule& rule, const Request& r);
    void file(int index);
    template <typename F> void candidates(const Request& r, F&& each) const;

    std::vector<Rule> m_rules;
    // Of tens of thousands, a request is held against the few that can fit: those for
    // its host, those with a word that's in its address, and those with neither.
    QHash<QString, QList<int>> m_byHost;
    QHash<QByteArray, QList<int>> m_byWord;
    QList<int> m_others, m_pages;
    QByteArray m_everywhere;
    QList<Hidden> m_except;
    QHash<QString, QByteArrayList> m_only;             // by domain
    QList<QPair<QString, QByteArray>> m_onlyAnyEnding; // "name.*"
};
