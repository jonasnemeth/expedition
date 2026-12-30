// The Reader: a page's article by itself, on paper. Mozilla's Readability finds it
// (third_party/readability), in a world of its own that the page can't reach into.
#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

namespace Reader
{
inline constexpr char world[] = "expedition-reader";
QByteArray findsScript(); // answers whether there seems to be an article
QByteArray takeScript();  // answers with the article as JSON, or with nothing
// The page to show; empty if ARTICLE is none.
QString html(const QString& article);
} // namespace Reader
