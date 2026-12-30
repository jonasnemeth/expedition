// The toolbar's pictures: the theme's, which the Theme Installer cut out of the
// user's own installer, or a drawing where the theme has none.
#pragma once

#include "AquaWidgets.h"

#include <QIcon>

namespace Artwork
{
// NAME is looked up as moj-NAME, mav-NAME or ml-NAME by the design in use, and
// again after a change of design or theme; first among this app's pictures, then
// among those of the app LENDER.
Aqua::Segmented::Glyph glyph(
    const QString& name, const Aqua::Segmented::Glyph& drawing, const QString& lender = QString());

Aqua::Segmented::Glyph back();
Aqua::Segmented::Glyph forward();
Aqua::Segmented::Glyph add();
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
QIcon star();
QIcon folder();
} // namespace Artwork
