#include "Icons.h"

#include "Address.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QStandardPaths>

static constexpr int largestBytes = 512 * 1024;
static constexpr int largestSide = 1024;
static constexpr int keptSide = 180;
static constexpr int askAgainDays = 7;

static QString path(const QUrl& page, bool large)
{
    const QString host = Address::site(page);
    if (host.isEmpty() || host.contains(QLatin1Char('/')) || host.startsWith(QLatin1Char('.')))
        return {};
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/Icons/") + host +
           (large ? QStringLiteral(".large.png") : QStringLiteral(".png"));
}

static void save(const QImage& image, const QString& file)
{
    if (file.isEmpty() || image.isNull())
        return;
    QDir().mkpath(QFileInfo(file).absolutePath());
    if (image.save(file, "PNG"))
        QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
}

static QHash<QString, QIcon>& known()
{
    static QHash<QString, QIcon> icons;
    return icons;
}

void Icons::keep(const QUrl& page, const QIcon& icon)
{
    const QString file = path(page, false);
    if (icon.isNull() || file.isEmpty() || known().contains(Address::site(page)))
        return;
    save(icon.pixmap(32, 32).toImage(), file);
    known().insert(Address::site(page), icon);
}

bool Icons::wantsLarge(const QUrl& page)
{
    const QString file = path(page, true);
    return page.scheme() == QLatin1String("https") && !file.isEmpty() && !QFileInfo::exists(file);
}

void Icons::fetchLarge(const QUrl& page, const QUrl& icon, const std::function<void()>& done)
{
    if (icon.scheme() != QLatin1String("https") || !wantsLarge(page))
        return;
    static auto* net = new QNetworkAccessManager(qApp);
    QNetworkRequest request(icon);
    request.setTransferTimeout(10000);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setMaximumRedirectsAllowed(3);
    QNetworkReply* reply = net->get(request);
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64 total) {
        if (got > largestBytes || total > largestBytes)
            reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, page, done] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            return;
        // Strangers' bytes: only the one plain format, and nothing oversized.
        QByteArray bytes = reply->readAll();
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "png");
        const QSize size = reader.size();
        if (size.width() < 57 || size.width() > largestSide || size.height() > largestSide || size.isEmpty())
            return;
        save(reader.read().scaled(keptSide, keptSide, Qt::KeepAspectRatio, Qt::SmoothTransformation), path(page, true));
        if (done)
            done();
    });
}

void Icons::look(const QUrl& page, const std::function<void()>& done)
{
    if (!wantsLarge(page))
        return;
    const QString asked = path(page, false).chopped(4) + QStringLiteral(".asked");
    const QFileInfo last(asked);
    if (last.exists() && last.lastModified().daysTo(QDateTime::currentDateTime()) < askAgainDays)
        return;
    QDir().mkpath(last.absolutePath());
    QFile mark(asked);
    if (!mark.open(QIODevice::WriteOnly))
        return; // it would be asked for again and again
    mark.close();
    QUrl icon = page;
    icon.setPath(QStringLiteral("/apple-touch-icon.png"));
    icon.setQuery(QString());
    icon.setFragment(QString());
    fetchLarge(page, icon, done);
}

QPixmap Icons::best(const QUrl& page)
{
    const QPixmap large(path(page, true));
    return large.isNull() ? QPixmap(path(page, false)) : large;
}

QIcon Icons::small(const QUrl& page)
{
    const auto it = known().constFind(Address::site(page));
    if (it != known().constEnd())
        return *it;
    const QPixmap kept = best(page);
    if (!kept.isNull())
        return *known().insert(Address::site(page), QIcon(kept));
    static const QIcon globe = [] {
        QPixmap pixmap(32, 32);
        pixmap.setDevicePixelRatio(2);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        QRadialGradient sea(QPointF(6, 5), 11);
        sea.setColorAt(0, QColor(150, 200, 250));
        sea.setColorAt(1, QColor(38, 104, 190));
        p.setPen(QPen(QColor(30, 80, 150), 0.6));
        p.setBrush(sea);
        p.drawEllipse(QRectF(1.5, 1.5, 13, 13));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 190), 0.8));
        p.drawEllipse(QRectF(5, 1.5, 6, 13));
        p.drawLine(QPointF(1.5, 8), QPointF(14.5, 8));
        return QIcon(pixmap);
    }();
    return globe;
}

void Icons::clear()
{
    known().clear();
    QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/Icons"))
        .removeRecursively();
}
