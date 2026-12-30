// Websites known for fraud or malware. The lists come from volunteers' projects,
// twice a day, and are searched here: nobody learns which pages are visited.
#pragma once

#include <QObject>
#include <QSet>
#include <QUrl>

class QNetworkAccessManager;

class Danger : public QObject
{
    Q_OBJECT
  public:
    static Danger& instance();
    void start();
    bool knows(const QUrl& page) const;
    // The user has seen the warning and goes there anyway, until the browser quits.
    void trust(const QUrl& page);

    // The hosts in a list: one on each line, bare or as "||host^".
    static QSet<QString> hosts(const QByteArray& list);

  private:
    Danger();
    void considerUpdate();
    void fetch(const QUrl& url);
    void read();

    QNetworkAccessManager* m_net;
    QSet<QString> m_hosts;
    QSet<QString> m_trusted;
};
