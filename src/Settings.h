// What the user chose in the preferences. One place for the names and for what
// holds until something is chosen.
#pragma once

#include <QObject>
#include <QString>
#include <QVariant>

class Settings : public QObject
{
    Q_OBJECT
  public:
    static Settings& instance();
    static bool on(const char* key) { return instance().value(key).toBool(); }
    static int number(const char* key) { return instance().value(key).toInt(); }
    static QString text(const char* key) { return instance().value(key).toString(); }
    QVariant value(const char* key) const;
    void set(const char* key, const QVariant& value);

  signals:
    void changed();
};
