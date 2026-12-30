#include "FirstBookmarks.h"

#include "Layout.h"

#include <QCoreApplication>

struct Entry
{
    const char* title;
    const char* url;
};

static constexpr Entry bar[] = {
    {"Apple", "https://www.apple.com/"},
    {"iCloud", "https://www.icloud.com/"},
    {"Facebook", "https://www.facebook.com/"},
    {"Twitter", "https://twitter.com/"},
    {"Wikipedia", "https://www.wikipedia.org/"},
    {"Yahoo!", "https://www.yahoo.com/"},
};
static constexpr Entry news[] = {
    {"CNN", "https://www.cnn.com/"},
    {"The New York Times", "https://www.nytimes.com/"},
    {"Google News", "https://news.google.com/"},
    {"CNET News", "https://www.cnet.com/news/"},
    {"ESPN", "https://www.espn.com/"},
    {"Los Angeles Times", "https://www.latimes.com/"},
    {"BBC News", "https://www.bbc.com/news"},
    {"NPR", "https://www.npr.org/"},
    {"USA Today", "https://www.usatoday.com/"},
};
static constexpr Entry popular[] = {
    {"eBay", "https://www.ebay.com/"},
    {"Amazon", "https://www.amazon.com/"},
    {"Flickr", "https://www.flickr.com/"},
    {"Expedia Travel", "https://www.expedia.com/"},
    {"Orbitz", "https://www.orbitz.com/"},
    {"Monster Jobs", "https://www.monster.com/"},
    {"Disney", "https://www.disney.com/"},
    {"craigslist", "https://www.craigslist.org/"},
};
// Later versions had no folders, and twelve pictures on the start page.
static constexpr Entry later[] = {
    {"Apple", "https://www.apple.com/"},
    {"iCloud", "https://www.icloud.com/"},
    {"Yahoo", "https://www.yahoo.com/"},
    {"Bing", "https://www.bing.com/"},
    {"Google", "https://www.google.com/"},
    {"Wikipedia", "https://www.wikipedia.org/"},
    {"Facebook", "https://www.facebook.com/"},
    {"Twitter", "https://twitter.com/"},
    {"LinkedIn", "https://www.linkedin.com/"},
    {"The Weather Channel", "https://weather.com/"},
    {"Yelp", "https://www.yelp.com/"},
    {"TripAdvisor", "https://www.tripadvisor.com/"},
};

template <size_t N> static void add(QList<Bookmark>& to, const Entry (&entries)[N], const QString& folder = {})
{
    for (const Entry& e : entries)
        to << Bookmark{QString::fromLatin1(e.title), QUrl(QLatin1String(e.url)), folder};
}

QList<Bookmark> FirstBookmarks::all()
{
    QList<Bookmark> out;
    if (Layout::current().start == Layout::Favorites)
    {
        add(out, later);
        return out;
    }
    add(out, bar);
    add(out, news, QCoreApplication::translate("FirstBookmarks", "News"));
    add(out, popular, QCoreApplication::translate("FirstBookmarks", "Popular"));
    return out;
}

void FirstBookmarks::addMissing()
{
    Library& library = Library::instance();
    for (const Bookmark& b : all())
        if (!library.isBookmarked(b.url))
            library.addBookmark(b);
}
