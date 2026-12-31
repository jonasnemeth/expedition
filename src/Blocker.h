// Keeps ads and trackers out, with the filter lists uBlock Origin uses. This part
// fetches the lists, a few days apart, and has them turned into WebKit's rules by
// a second copy of the program: that takes half a gigabyte for some seconds, and
// strangers' files are better read there. The engine picks the result up.
#pragma once

#include <QDateTime>
#include <QObject>
#include <QStringList>
#include <QUrl>

class QNetworkAccessManager;

class Blocker : public QObject
{
    Q_OBJECT
  public:
    static Blocker& instance();
    static QString folder();

    // Fetches what's missing or old, now and from time to time.
    void start();
    void update();
    bool busy() const { return m_busy; }
    bool failed() const { return m_failed; }
    QDateTime updated() const { return m_updated; }
    int count() const { return m_count; }
    QStringList sets() const { return m_sets; } // of rules, by their names in the store

    // For an engine that takes the filters as lines (FilterRules::lines); to be said
    // before start().
    void keepLines() { m_asLines = true; }
    static QString linesFile();

    static bool allowedOn(const QUrl& page); // the user has turned it off there
    static void allowOn(const QUrl& page, bool allow);

    // The second copy's work. The engine says how to keep a set of rules.
    static int prepareLines(const QString& folder, const QStringList& lists);
    static int prepare(const QString& folder, const QStringList& lists,
        bool (*keep)(const QString& folder, const QByteArray& name, const QByteArray& rules));

  signals:
    void changed();
    void prepared(); // there are new rules

  private:
    Blocker();
    void readState();
    void considerUpdate();
    void fetch(const QUrl& url, const QUrl& otherwise);
    void convert();
    QString key() const;

    QNetworkAccessManager* m_net;
    QStringList m_lists; // files of this round
    int m_waiting = 0;
    bool m_asLines = false;
    bool m_busy = false;
    bool m_failed = false;
    QDateTime m_updated;
    QString m_key; // which lists the rules were made from
    int m_count = 0;
    QStringList m_sets;
};
