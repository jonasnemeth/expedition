#include "Backdrop.h"

#include "AquaTheme.h"
#include "BrowserWindow.h"

#include <QApplication>
#include <QHash>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>

using namespace Aqua;

// In two steps, as a single one would leave out most of the points.
static constexpr double drawnSmaller = 3;
static constexpr double thenSmaller = 3;

Backdrop Backdrop::below(const QWidget* w)
{
    BrowserWindow* window = nullptr;
    for (const QWidget* up = w; up && !window; up = up->parentWidget())
        window = qobject_cast<BrowserWindow*>(up->window());
    if (!window)
        window = qobject_cast<BrowserWindow*>(QApplication::activeWindow());
    if (!window)
        return {};
    const QSizeF size = window->size();
    QPixmap drawn((size / drawnSmaller).toSize().expandedTo({1, 1}));
    drawn.fill(Qt::transparent);
    QPainter p(&drawn);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.scale(drawn.width() / size.width(), drawn.height() / size.height());
    window->draw(p);
    p.end();
    return {window, drawn.scaled((QSizeF(drawn.size()) / thenSmaller).toSize().expandedTo({1, 1}),
                        Qt::IgnoreAspectRatio, Qt::SmoothTransformation)};
}

void Backdrop::draw(QPainter& p, const QPainterPath& shape, const QWidget* w) const
{
    p.save();
    p.setClipPath(shape);
    p.fillPath(shape, Theme::dark() ? QColor(56, 56, 59) : QColor(240, 240, 240));
    if (window)
    {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QPoint at = window->mapToGlobal(QPoint()) - w->mapToGlobal(QPoint());
        p.drawPixmap(QRect(at, window->size()), picture);
    }
    p.restore();
}

namespace
{
class Menus : public QObject
{
  public:
    using QObject::QObject;

  protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        auto* menu = qobject_cast<QMenu*>(o);
        if (!menu)
            return false;
        switch (e->type())
        {
        case QEvent::Show:
            if (const Backdrop b = Backdrop::below(menu); b.window)
            {
                m_shown.insert(menu, b);
                menu->setProperty("aquaBackdrop", true);
            }
            break;
        case QEvent::Hide:
        case QEvent::Destroy:
            m_shown.remove(menu);
            break;
        case QEvent::Move:
            menu->update(); // the compositor may have shifted it
            break;
        case QEvent::Paint:
            // The style draws the menu over this.
            if (const auto it = m_shown.constFind(menu); it != m_shown.constEnd())
            {
                QPainter p(menu);
                p.setRenderHint(QPainter::Antialiasing);
                QPainterPath shape;
                shape.addRoundedRect(QRectF(menu->rect()).adjusted(1, 1, -1, -1), 5, 5);
                it->draw(p, shape, menu);
            }
            break;
        default:
            break;
        }
        return false;
    }

  private:
    QHash<QObject*, Backdrop> m_shown;
};
} // namespace

void Backdrop::forMenus()
{
    qApp->installEventFilter(new Menus(qApp));
}
