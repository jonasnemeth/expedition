// The sites' own pictures: the small one from the tab, and the large one a site
// offers for home screens. Kept with the cache, one of each for a site.
#pragma once

#include <QIcon>
#include <QPixmap>
#include <QUrl>

namespace Icons
{
void keep(const QUrl& page, const QIcon& icon);
bool wantsLarge(const QUrl& page);
void fetchLarge(const QUrl& page, const QUrl& icon);
// The best there is; null if a site has never shown one.
QPixmap best(const QUrl& page);
// For lists: the site's, or a plain globe.
QIcon small(const QUrl& page);
void clear();
} // namespace Icons
