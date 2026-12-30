#include "Pictures.h"

#include "AquaTheme.h"

#include <QApplication>
#include <QFile>
#include <QHash>
#include <QIcon>
#include <QPainter>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>

using namespace Aqua;

static constexpr int largestSide = 1024;
static constexpr int folderMs = 1400;

// What Mojave calls the pictures that Mavericks has as well.
static QString mojaveName(const QString& name)
{
    static const QHash<QString, QString> names = {
        {QStringLiteral("AddTab"), QStringLiteral("kit_tabBar_addTab")},
        {QStringLiteral("CertButtonLock"), QStringLiteral("SmartSearchFieldLock")},
        {QStringLiteral("ExtensionsPrefIcon32"), QStringLiteral("ExtensionsPreferences")},
        {QStringLiteral("ReadingList-GlassesSmall"), QStringLiteral("SB_ModernTabIconReadingList")},
        {QStringLiteral("ToolbarBookmarksTemplate"), QStringLiteral("SB_ModernTabIconBookmarks")},
        {QStringLiteral("ToolbarDownloadsTemplate"), QStringLiteral("ToolbarDownloadsArrowTemplate")},
        {QStringLiteral("TopSitesTemplate"), QStringLiteral("TopSitesButtonTemplate")},
    };
    static const QString dark = QStringLiteral("-dark");
    return name.endsWith(dark) ? names.value(name.chopped(dark.size()), name.chopped(dark.size())) + dark
                               : names.value(name, name);
}

// First the theme's, which Darwinism's or Mavernix' Theme Installer took from the
// installer, then those artwork.py took.
static QString look(const QString& name, bool twice)
{
    static const QString own =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/Artwork/");
    const bool mojave = Theme::mojave();
    const QString file =
        (mojave ? mojaveName(name) : name) + (twice ? QStringLiteral("@2x.png") : QStringLiteral(".png"));
    const QString themes = Theme::picturePath(
        QStringLiteral("apps/expedition/") + (mojave ? QStringLiteral("moj-") : QStringLiteral("mav-")) + file);
    return !themes.isEmpty() ? themes : own + (mojave ? QStringLiteral("Mojave/") : QString()) + file;
}

// The same from memory, as it's asked for in every paint, until the theme changes.
static QString path(const QString& name, bool twice)
{
    static QHash<QString, QString> known;
    static const bool watching = [] {
        QObject::connect(&Theme::instance(), &Theme::changed, qApp, [] {
            known.clear();
            // The desktop names the theme's folder a moment later (Artwork.cpp).
            QTimer::singleShot(folderMs, qApp, [] { known.clear(); });
        });
        return true;
    }();
    Q_UNUSED(watching)
    const QString key = (twice ? QLatin1Char('2') : QLatin1Char('1')) + name;
    const auto it = known.constFind(key);
    return it != known.constEnd() ? *it : *known.insert(key, look(name, twice));
}

static QImage load(const QString& name, bool twice)
{
    static QHash<QString, QImage> loaded;
    const bool mirrored = name.startsWith(QLatin1Char('~'));
    const QString file = path(mirrored ? name.mid(1) : name, twice);
    const QString key = mirrored ? QLatin1Char('~') + file : file;
    const auto known = loaded.constFind(key);
    if (known != loaded.constEnd())
        return *known;
    QImage image;
    if (mirrored)
        image = load(name.mid(1), twice).transformed(QTransform::fromScale(-1, 1));
    else if (QFile::exists(key))
        image = QImage(key);
    if (image.width() > largestSide || image.height() > largestSide)
        image = image.scaled(largestSide, largestSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (!image.isNull())
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(twice ? 2 : 1);
    return *loaded.insert(key, image);
}

// There was no dark Safari then. Its bars and fields are turned dark around one
// colour: where ANCHOR's middle is, TARGET will be, and what was lighter or darker
// than that stays so. Pictures of things keep their colours.
struct Night
{
    QString anchor;
    QColor target;
};

static Night nightOf(QString name)
{
    const Colors& c = Theme::c();
    if (name.startsWith(QLatin1Char('~')))
        name.remove(0, 1);
    const bool behind = name.startsWith(QLatin1String("IW ")) || name.startsWith(QLatin1String("UnifiedFieldIW"));
    if (name.contains(QLatin1String("Tab")) && !name.contains(QLatin1String("Close")) &&
        (behind || name.startsWith(QLatin1String("AW "))))
        return {behind ? QStringLiteral("IW ActiveTabFill") : QStringLiteral("AW ActiveTabFill"),
            behind ? c.barBottomInactive : c.barBottom};
    if (name.startsWith(QLatin1String("UnifiedField")))
        return {behind ? QStringLiteral("UnifiedFieldIWStretch") : QStringLiteral("UnifiedFieldAWStretch"), c.fieldBg};
    if (name.startsWith(QLatin1String("OneStepBookmarkingUnifiedField")))
        return {name.contains(QLatin1String("IW")) ? QStringLiteral("UnifiedFieldIWStretch")
                                                   : QStringLiteral("UnifiedFieldAWStretch"),
            c.fieldBg};
    if (name.startsWith(QLatin1String("ReaderDisabled")))
        return {QStringLiteral("ReaderDisabledStretch"), c.barBottom.lighter(150)};
    return {};
}

static QImage atNight(const QString& name, const QImage& day, bool twice)
{
    static constexpr double contrast = 0.4;
    const Night night = nightOf(name);
    const QImage anchor = night.anchor.isEmpty() ? QImage() : load(night.anchor, twice);
    if (anchor.isNull())
        return day;
    const int middle = qGray(anchor.pixel(anchor.width() / 2, anchor.height() / 2));
    QImage out = day.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < out.height(); ++y)
    {
        auto* line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x)
        {
            const int by = qRound((qGray(line[x]) - middle) * contrast);
            const auto moved = [by](int channel) { return qBound(0, channel + by, 255); };
            line[x] = qRgba(
                moved(night.target.red()), moved(night.target.green()), moved(night.target.blue()), qAlpha(line[x]));
        }
    }
    return out.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QImage Pictures::image(const QString& name, qreal pixelRatio)
{
    if (Theme::mojave() && Theme::dark() && !name.endsWith(QLatin1String("-dark")))
        if (const QImage own = image(name + QStringLiteral("-dark"), pixelRatio); !own.isNull())
            return own;
    bool twice = pixelRatio > 1;
    QImage day = load(name, twice);
    if (day.isNull())
        day = load(name, twice = !twice);
    if (day.isNull() || !Theme::dark() || Theme::mojave())
        return day;
    static QHash<QString, QImage> turned;
    static const bool watching = [] {
        QObject::connect(&Theme::instance(), &Theme::changed, qApp, [] { turned.clear(); });
        return true;
    }();
    Q_UNUSED(watching)
    const QString key = path(name, twice);
    const auto known = turned.constFind(key);
    return known != turned.constEnd() ? *known : *turned.insert(key, atNight(name, day, twice));
}

bool Pictures::has(const QString& name)
{
    return !image(name, 1).isNull();
}

static QImage tinted(QImage picture, const QColor& tint)
{
    QPainter q(&picture);
    q.setCompositionMode(QPainter::CompositionMode_SourceIn);
    q.fillRect(QRectF(QPointF(0, 0), QSizeF(picture.size()) / picture.devicePixelRatio()), tint);
    return picture;
}

QIcon Pictures::icon(const QString& name, const QColor& tint)
{
    QIcon icon;
    for (qreal ratio : {1.0, 2.0})
        if (const QImage picture = image(name, ratio); !picture.isNull())
            icon.addPixmap(QPixmap::fromImage(tint.isValid() ? tinted(picture, tint) : picture));
    return icon;
}

QString Pictures::dataUrl(const QString& name)
{
    if (!has(name))
        return {};
    QFile file(path(name, true));
    if (!file.exists())
        file.setFileName(path(name, false));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(file.readAll().toBase64());
}

static QImage forPainter(const QPainter& p, const QString& name)
{
    return Pictures::image(name, p.device()->devicePixelRatio());
}

static QSizeF sizeOf(const QImage& image)
{
    return QSizeF(image.size()) / image.devicePixelRatio();
}

bool Pictures::draw(QPainter& p, const QString& name, const QRectF& to)
{
    const QImage picture = forPainter(p, name);
    if (picture.isNull())
        return false;
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(to, picture);
    p.restore();
    return true;
}

bool Pictures::tile(QPainter& p, const QString& name, const QRectF& to)
{
    const QImage picture = forPainter(p, name);
    if (picture.isNull())
        return false;
    p.save();
    p.setClipRect(to, Qt::IntersectClip);
    const double width = sizeOf(picture).width();
    for (double x = to.left(); x < to.right(); x += width)
        p.drawImage(QRectF(x, to.top(), width, to.height()), picture);
    p.restore();
    return true;
}

bool Pictures::centre(QPainter& p, const QString& name, const QRectF& to, const QColor& tint)
{
    QImage picture = forPainter(p, name);
    if (picture.isNull())
        return false;
    if (tint.isValid())
        picture = tinted(picture, tint);
    QSizeF size = sizeOf(picture);
    // Many have an empty edge that may stand over; made only a little smaller, they
    // would lose their fine lines.
    static constexpr double littleLess = 0.8;
    const double fit = std::min(to.width() / size.width(), to.height() / size.height());
    if (fit < littleLess)
        size *= fit;
    // On whole points, or thin lines would blur.
    const QPointF corner(qRound(to.center().x() - size.width() / 2), qRound(to.center().y() - size.height() / 2));
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QRectF(corner, size), picture);
    p.restore();
    return true;
}

bool Pictures::frame(QPainter& p, const QString& left, const QString& middle, const QString& right, const QRectF& to)
{
    const QImage first = forPainter(p, left), last = forPainter(p, right);
    if (first.isNull() || last.isNull() || forPainter(p, middle).isNull())
        return false;
    const double from = qMin(sizeOf(first).width(), to.width() / 2);
    const double until = qMin(sizeOf(last).width(), to.width() / 2);
    p.drawImage(QRectF(to.left(), to.top(), from, to.height()), first);
    tile(p, middle, to.adjusted(from, 0, -until, 0));
    p.drawImage(QRectF(to.right() - until, to.top(), until, to.height()), last);
    return true;
}
