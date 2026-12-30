// What people type into the address field, and how an address is shown there.
#pragma once

#include <QList>
#include <QString>
#include <QUrl>

namespace Address
{
struct SearchEngine
{
    QString id;
    QString name;
    QString address; // %1 stands for the words to search for
};

const QList<SearchEngine>& searchEngines();
SearchEngine searchEngine(const QString& id);

// An address if the text looks like one, otherwise a search for it.
QUrl fromInput(const QString& text, const SearchEngine& engine);

// The whole address without the parts nobody reads; or just the site's name.
// The host stays in its ASCII form, so look-alike letters can't pose as a site.
QString display(const QUrl& url);
// Whether others on the way can read and change what a page sends: no https, and
// not from this computer.
bool isOpen(const QUrl& url);
// Whether it's worth trying https instead: a website on the Internet, no machine
// on the desk.
bool couldBeSecure(const QUrl& url);
QString site(const QUrl& url); // the same with and without "www."
} // namespace Address
