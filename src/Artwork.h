// The toolbar's pictures: the theme's, which the Theme Installer cut out of the
// user's own installer, or a drawing where the theme has none.
#pragma once

#include "AquaWidgets.h"

#include <QIcon>

namespace Artwork
{
// NAME is looked up as moj-NAME, mav-NAME or ml-NAME by the design in use, and
// again after a change of design or theme; first among this app's pictures, then
// among those of the app LENDER. ORIGINAL is its name in Safari (Pictures.h).
Aqua::Segmented::Glyph glyph(const QString& name, const Aqua::Segmented::Glyph& drawing,
    const QString& lender = QString(), const QString& original = QString());

Aqua::Segmented::Glyph back();
Aqua::Segmented::Glyph forward();
Aqua::Segmented::Glyph add();
Aqua::Segmented::Glyph bookmark(); // the plus beside the address
Aqua::Segmented::Glyph share();
Aqua::Segmented::Glyph downloads();
Aqua::Segmented::Glyph reload();
Aqua::Segmented::Glyph stop();
Aqua::Segmented::Glyph lock();
Aqua::Segmented::Glyph sites();
Aqua::Segmented::Glyph sidebar();
Aqua::Segmented::Glyph overview();
Aqua::Segmented::Glyph book();
Aqua::Segmented::Glyph glasses();
Aqua::Segmented::Glyph tabPlus();
Aqua::Segmented::Glyph allTabs();
QIcon icon(const Aqua::Segmented::Glyph& glyph, const QColor& ink); // for menus
QIcon star();
QIcon folder();
} // namespace Artwork
