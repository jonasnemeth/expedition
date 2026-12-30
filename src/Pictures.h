// Safari's own pictures, from the theme or from artwork.py: either took them out of
// the user's installer.
// Mavericks' and Mountain Lion's designs wear those from Mavericks, turned dark if
// need be; Mojave's wears its own, which has dark ones. Each
// function that draws returns false if there's no such picture, for a drawing of
// our own to take its place.
#pragma once

#include <QColor>
#include <QImage>
#include <QRectF>
#include <QString>

class QIcon;
class QPainter;

namespace Pictures
{
// The files' names without their ending. A "~" before one mirrors it.
bool has(const QString& name);
QImage image(const QString& name, qreal pixelRatio);
QIcon icon(const QString& name, const QColor& tint = {});
// For the pages of our own; empty if there's none.
QString dataUrl(const QString& name);

bool draw(QPainter& p, const QString& name, const QRectF& to); // stretched to fill
bool tile(QPainter& p, const QString& name, const QRectF& to); // from left to right
// In its own size in the middle of TO, or smaller if it would stand over far.
bool centre(QPainter& p, const QString& name, const QRectF& to, const QColor& tint = {});
// Two ends, and what's between them.
bool frame(QPainter& p, const QString& left, const QString& middle, const QString& right, const QRectF& to);
} // namespace Pictures
