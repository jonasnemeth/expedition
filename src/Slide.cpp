#include "Slide.h"

#include <QLabel>
#include <QSplitter>
#include <QVariantAnimation>

static constexpr int slideMs = 200;
static constexpr char goalKey[] = "slidesTo";

// Starts from where a slide the other way was interrupted.
template <typename Step, typename End> static void run(QWidget* w, int from, int to, Step step, End end)
{
    static const QString name = QStringLiteral("slide");
    delete w->findChild<QVariantAnimation*>(name, Qt::FindDirectChildrenOnly);
    auto* a = new QVariantAnimation(w);
    a->setObjectName(name);
    a->setDuration(slideMs);
    a->setEasingCurve(QEasingCurve::InOutQuad);
    a->setStartValue(from);
    a->setEndValue(to);
    QObject::connect(a, &QVariantAnimation::valueChanged, w, [step](const QVariant& v) { step(v.toInt()); });
    QObject::connect(a, &QVariantAnimation::finished, w, end);
    a->start(QAbstractAnimation::DeleteWhenStopped);
}

static bool isNews(QWidget* w, bool on)
{
    const QVariant goal = w->property(goalKey);
    w->setProperty(goalKey, on);
    return !goal.isValid() || goal.toBool() != on;
}

void Slide::bar(QWidget* bar, bool on, int full, bool atOnce)
{
    if (!isNews(bar, on))
        return;
    if (atOnce || !bar->window()->isVisible())
    {
        delete bar->findChild<QVariantAnimation*>(QStringLiteral("slide"), Qt::FindDirectChildrenOnly);
        bar->setFixedHeight(full);
        bar->setVisible(on);
        return;
    }
    const int from = bar->isVisible() ? bar->height() : 0;
    bar->setFixedHeight(qMax(1, from));
    bar->show();
    run(bar, from, on ? full : 0, [bar](int h) { bar->setFixedHeight(qMax(1, h)); }, [bar, on, full] {
        bar->setVisible(on);
        bar->setFixedHeight(full);
    });
}

void Slide::jump(QWidget* window, const QIcon& icon, const QPoint& from, const QPoint& to)
{
    static constexpr int side = 24;
    static constexpr int jumpMs = 420;
    static constexpr double height = 26;
    auto* flying = new QLabel(window);
    flying->setAttribute(Qt::WA_TransparentForMouseEvents);
    flying->setPixmap(icon.pixmap(QSize(side, side), window->devicePixelRatio()));
    flying->setAlignment(Qt::AlignCenter);
    flying->resize(side, side);
    auto* a = new QVariantAnimation(flying);
    a->setDuration(jumpMs);
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    a->setEasingCurve(QEasingCurve::InOutQuad);
    const auto step = [flying, from, to](const QVariant& v) {
        const double t = v.toDouble();
        const QPointF at = QPointF(from) + QPointF(to - from) * t - QPointF(0, height * 4 * t * (1 - t));
        flying->move((at - QPointF(side, side) / 2).toPoint());
    };
    QObject::connect(a, &QVariantAnimation::valueChanged, flying, step);
    QObject::connect(a, &QVariantAnimation::finished, flying, &QObject::deleteLater);
    step(0.0);
    flying->show();
    flying->raise();
    a->start();
}

Drawer::Drawer(QWidget* content, QWidget* parent) : QWidget(parent), m_content(content)
{
    content->setParent(this);
    setFree();
}

void Drawer::setFree()
{
    m_full = 0;
    setMinimumWidth(m_content->minimumWidth());
    setMaximumWidth(QWIDGETSIZE_MAX);
}

void Drawer::pull(int width)
{
    setFixedWidth(width);
    // The splitter gives room to what grows, but takes none back by itself.
    if (auto* split = qobject_cast<QSplitter*>(parentWidget()))
        split->setSizes({width, split->width() - split->handleWidth() - width});
}

void Drawer::slide(bool on, int full, bool atOnce)
{
    if (!isNews(this, on))
        return;
    if (atOnce || !window()->isVisible())
    {
        delete findChild<QVariantAnimation*>(QStringLiteral("slide"), Qt::FindDirectChildrenOnly);
        setFree();
        setVisible(on);
        return;
    }
    const int from = isVisible() ? width() : 0;
    m_full = isVisible() && !m_full ? width() : qMax(full, m_content->minimumWidth());
    show();
    pull(qMax(1, from));
    run(this, from, on ? m_full : 0, [this](int w) { pull(qMax(1, w)); }, [this, on] {
        setVisible(on);
        setFree();
    });
}

void Drawer::resizeEvent(QResizeEvent*)
{
    if (m_full)
        m_content->setGeometry(width() - m_full, 0, m_full, height());
    else
        m_content->setGeometry(rect());
}
