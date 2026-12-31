// Turns filter lists as uBlock Origin and Adblock Plus write them into the rules
// WebKit checks every request against by itself. WebKit's rules can do less, so
// some filters are left out: the ones that run code in a page, change answers, or
// look at more of an element than CSS can.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>

class FilterRules
{
  public:
    // One rule set each. WebKit takes a limited number of rules per set, so what's
    // blocked is spread over as many as it needs.
    struct Sets
    {
        QList<QByteArray> requests;
        QByteArray elements;
        int count = 0; // filters that made it into them
    };

    void read(const QString& list);
    Sets sets() const;
    // The same for RequestRules, one filter a line.
    QByteArray lines(int* count = nullptr) const;

    static constexpr int mostRules = 140000; // WebKit's own limit is 150000

    // The part of `list` that's meant for a browser like this one (!#if … !#endif).
    static QStringList linesFor(const QString& list);
    static QString pattern(const QString& filter); // as a regular expression; null if it can't be one

  private:
    struct Hidden
    {
        bool everywhere = false;
        QSet<QString> on;
        QSet<QString> notOn;
    };
    // Selectors by the places where they apply, named with commas.
    struct Places
    {
        QStringList everywhere;
        QMap<QString, QStringList> except, only;
    };
    Places places() const;
    void readRequest(QString line);
    void readElement(const QString& line, int mark, int markLength, bool exception);

    // Each filter with a rule made from it; "!" before one that no exception undoes.
    // Sorted out in the end, because a later filter may retract an earlier one.
    QList<QPair<QString, QByteArray>> m_pending;
    QSet<QByteArray> m_known;
    QSet<QString> m_retracted;
    QList<QByteArray> m_allowPages;
    QHash<QString, Hidden> m_hidden;
    QHash<QString, QSet<QString>> m_shown; // selector: where it mustn't apply; "" is everywhere
    QList<QByteArray> m_noGeneric, m_noHiding;
};
