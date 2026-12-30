// The bookmarks a new browser starts with: those that were there in the version
// whose design is in use.
#pragma once

#include "Library.h"

namespace FirstBookmarks
{
QList<Bookmark> all();
// Those of them the user doesn't have yet.
void addMissing();
} // namespace FirstBookmarks
