// A folder's bookmarks as a menu: from the bookmarks bar and the start page.
#pragma once

#include <QMenu>
#include <QUrl>
#include <functional>

namespace FolderMenu
{
using Open = std::function<void(const QUrl& url, bool newTab)>;
void fill(QMenu& menu, const QString& folder, const Open& open);
} // namespace FolderMenu
