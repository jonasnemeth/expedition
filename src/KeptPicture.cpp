#include "KeptPicture.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QThreadPool>

void KeptPicture::keep(const QImage& now)
{
    static constexpr int keptWidth = 1200;
    static constexpr int quality = 88;
    if (now.isNull())
        return;
    m_state->fresh = now;
    QThreadPool::globalInstance()->start([now, kept = std::weak_ptr<State>(m_state)] {
        QByteArray packed;
        QBuffer out(&packed);
        out.open(QIODevice::WriteOnly);
        (now.width() > keptWidth ? now.scaledToWidth(keptWidth, Qt::SmoothTransformation) : now)
            .save(&out, "JPG", quality);
        QMetaObject::invokeMethod(qApp, [now, packed, kept] {
            const auto state = kept.lock();
            // Unless there's a newer one by now.
            if (!state || state->fresh.cacheKey() != now.cacheKey())
                return;
            state->packed = packed;
            state->fresh = {};
        });
    });
}

QImage KeptPicture::image() const
{
    return m_state->fresh.isNull() ? QImage::fromData(m_state->packed, "JPG") : m_state->fresh;
}
