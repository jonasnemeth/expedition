#include "AddressField.h"

#include "Address.h"
#include "AquaPaint.h"
#include "AquaTheme.h"
#include "Artwork.h"
#include "Layout.h"
#include "Settings.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QStandardItemModel>
#include <QTimer>

using namespace Aqua;

static constexpr int urlRole = Qt::UserRole + 1;
static constexpr int suggestionLimit = 8;
static constexpr int endWidth = 24; // icon at the left, button at the right

AddressField::AddressField(bool isPrivate, QWidget* parent) : QWidget(parent), m_private(isPrivate)
{
    setFixedHeight(23);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_edit = new QLineEdit(this);
    m_edit->setFrame(false);
    m_edit->setAttribute(Qt::WA_MacShowFocusRect, false);
    m_edit->setPlaceholderText(tr("Search or enter website name"));
    m_edit->setAccessibleName(tr("Address"));
    m_edit->installEventFilter(this);
    setFocusProxy(m_edit);

    m_suggestions = new QStandardItemModel(this);
    m_completer = new QCompleter(m_suggestions, this);
    m_completer->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
    m_completer->setWidget(m_edit);

    connect(m_edit, &QLineEdit::textEdited, this, [this](const QString& text) {
        m_typed = true;
        suggest(text);
        // While letters are added at the end, a known site's name is finished; what
        // was added is selected, so the next letter replaces it.
        const bool longer = text.size() > m_before.size() && m_edit->cursorPosition() == text.size();
        m_before = text;
        const QString site = longer ? Library::instance().finishSite(text) : QString();
        if (site.size() > text.size())
        {
            m_edit->setText(text + site.mid(text.size()));
            m_edit->setSelection(int(site.size()), int(text.size() - site.size()));
        }
    });
    connect(m_edit, &QLineEdit::returnPressed, this, [this] {
        const QString text = m_edit->text().trimmed();
        m_typed = false;
        m_completer->popup()->hide();
        if (!text.isEmpty())
            emit entered(text);
    });
    connect(m_completer, qOverload<const QModelIndex&>(&QCompleter::activated), this, [this](const QModelIndex& index) {
        m_typed = false;
        emit chosen(index.data(urlRole).toUrl());
    });
    auto refresh = [this] {
        showAddress();
        update();
    };
    connect(&Theme::instance(), &Theme::changed, this, refresh);
    connect(&Settings::instance(), &Settings::changed, this, refresh);
    showAddress();
}

void AddressField::suggest(const QString& text)
{
    m_suggestions->clear();
    for (const Bookmark& b : Library::instance().suggestions(
             text, suggestionLimit, Settings::on("SuggestBookmarks"), Settings::on("SuggestHistory")))
    {
        const QString address = Address::display(b.url);
        auto* item = new QStandardItem(b.title.isEmpty() ? address : QStringLiteral("%1 — %2").arg(b.title, address));
        item->setData(b.url, urlRole);
        m_suggestions->appendRow(item);
    }
    if (m_suggestions->rowCount() == 0)
        m_completer->popup()->hide();
    else
        m_completer->complete();
}

void AddressField::setUrl(const QUrl& url)
{
    m_url = url;
    showAddress();
    update();
}

void AddressField::setIcon(const QIcon& icon)
{
    m_icon = icon;
    update();
}

void AddressField::setProgress(bool loading, int percent)
{
    m_loading = loading;
    m_progress = percent;
    update();
}

void AddressField::edit()
{
    m_edit->setFocus(Qt::ShortcutFocusReason);
    m_edit->selectAll();
}

void AddressField::reset()
{
    m_typed = false;
    m_before.clear();
    m_completer->popup()->hide();
    showAddress();
}

void AddressField::setNotice(bool on)
{
    m_notice = on;
    update();
}

void AddressField::setUnproven(bool on)
{
    m_unproven = on;
    update();
}

void AddressField::showAddress()
{
    if (m_typed)
        return;
    const bool editing = m_edit->hasFocus();
    const QString full = m_url.scheme() == QLatin1String("about") ? QString() : m_url.toDisplayString();
    const bool siteOnly = Layout::current().siteOnly && !Settings::on("FullAddress") && !editing;
    QString shown = editing ? full : siteOnly ? Address::site(m_url) : Address::display(m_url);
    if (!editing && !m_notice && (m_unproven || Address::isOpen(m_url)))
        shown = tr("Not Secure — %1").arg(shown);
    if (m_edit->text() != shown)
        m_edit->setText(shown);
    m_edit->setAlignment((siteOnly ? Qt::AlignHCenter : Qt::AlignLeft) | Qt::AlignVCenter);
    if (!editing)
        m_edit->setCursorPosition(0);
    m_edit->setFont(Theme::font(12));
    QPalette pal = m_edit->palette();
    pal.setColor(QPalette::Base, Qt::transparent);
    pal.setColor(QPalette::Text, m_private && !Theme::dark() ? QColor(255, 255, 255) : Theme::c().fieldText);
    pal.setColor(
        QPalette::PlaceholderText, m_private && !Theme::dark() ? QColor(200, 200, 205) : Theme::c().placeholder);
    m_edit->setPalette(pal);
}

QRect AddressField::buttonRect() const
{
    return QRect(width() - endWidth, 0, endWidth, height());
}

void AddressField::resizeEvent(QResizeEvent*)
{
    m_edit->setGeometry(endWidth, 2, width() - 2 * endWidth, height() - 4);
}

void AddressField::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton)
        return;
    if (buttonRect().contains(e->pos()))
    {
        m_buttonDown = true;
        update();
    }
    else
    {
        edit();
    }
}

void AddressField::mouseReleaseEvent(QMouseEvent* e)
{
    if (!m_buttonDown)
        return;
    m_buttonDown = false;
    update();
    if (!buttonRect().contains(e->pos()))
        return;
    if (m_loading)
        emit stopClicked();
    else
        emit reloadClicked();
}

bool AddressField::eventFilter(QObject*, QEvent* e)
{
    if (e->type() == QEvent::FocusIn)
    {
        // The text changes to the whole address, and only then can it be selected.
        const bool popup = static_cast<QFocusEvent*>(e)->reason() == Qt::PopupFocusReason;
        QTimer::singleShot(0, this, [this, popup] {
            showAddress();
            if (!popup && m_edit->hasFocus() && !m_typed)
                m_edit->selectAll();
            update();
        });
    }
    else if (e->type() == QEvent::FocusOut && static_cast<QFocusEvent*>(e)->reason() != Qt::PopupFocusReason)
    {
        QTimer::singleShot(0, this, [this] {
            showAddress();
            update();
        });
    }
    else if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape)
    {
        reset();
        emit left();
        return true;
    }
    return false;
}

void AddressField::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const Colors& c = Theme::c();
    const bool shaded = m_private && !c.dark;
    const QRectF r = QRectF(rect()).adjusted(1.5, 0.5, -1.5, -1.5);
    const QPainterPath shape = Paint::roundRect(r, c.mojave ? 5 : 3.5);
    if (m_edit->hasFocus())
        Paint::focusRing(p, shape);

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, c.dark ? 16 : 110));
    p.drawPath(shape.translated(0, 1));
    QLinearGradient border(r.topLeft(), r.bottomLeft());
    border.setColorAt(0, c.fieldBorderTop);
    border.setColorAt(1, c.fieldBorderBottom);
    p.setBrush(border);
    p.drawPath(shape);
    const QRectF in = r.adjusted(1, 1, -1, -1);
    const QPainterPath inside = Paint::roundRect(in, c.mojave ? 4 : 2.5);
    p.setBrush(shaded ? QColor(98, 98, 104) : c.fieldBg);
    p.drawPath(inside);

    if (m_loading)
    {
        const qreal done = in.width() * qMax(5, m_progress) / 100.0;
        p.save();
        p.setClipPath(inside);
        if (Layout::current().progressLine)
        {
            p.fillRect(QRectF(in.left(), in.bottom() - 2, done, 2), QColor(26, 127, 239));
        }
        else
        {
            QLinearGradient fill(in.topLeft(), in.bottomLeft());
            fill.setColorAt(0, c.dark ? QColor(52, 84, 130) : QColor(207, 226, 250));
            fill.setColorAt(1, c.dark ? QColor(38, 66, 110) : QColor(158, 196, 243));
            p.fillRect(QRectF(in.left(), in.top(), done, in.height()), fill);
        }
        p.restore();
    }

    const QColor ink = shaded ? QColor(225, 225, 230) : c.secondaryText;
    const QRectF left(5, (height() - 16) / 2.0, 16, 16);
    if (m_edit->hasFocus() || m_url.isEmpty() || m_url.scheme() == QLatin1String("about"))
    {
        p.setPen(QPen(ink, 1.6));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(left.left() + 3, left.top() + 2.5, 7.5, 7.5));
        p.drawLine(QPointF(left.left() + 9.6, left.top() + 9.2), QPointF(left.left() + 13, left.top() + 12.8));
    }
    else if (secure())
    {
        Artwork::lock()(p, left, ink);
    }
    else if (!m_icon.isNull())
    {
        m_icon.paint(&p, left.toRect());
    }
    else
    {
        p.setPen(QPen(ink, 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(left.adjusted(2.5, 2, -2.5, -3));
        p.drawEllipse(left.adjusted(5.5, 2, -5.5, -3));
        p.drawLine(
            QPointF(left.left() + 2.5, left.center().y() - 0.5), QPointF(left.right() - 2.5, left.center().y() - 0.5));
    }

    const QRectF button(buttonRect().adjusted(1, 0, 0, -1));
    (m_loading ? Artwork::stop() : Artwork::reload())(p, button, m_buttonDown ? ink.darker(160) : ink);
}
