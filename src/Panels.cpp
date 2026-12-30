#include "Panels.h"

#include "Address.h"
#include "AquaPaint.h"
#include "AquaTheme.h"
#include "AquaWidgets.h"
#include "Library.h"
#include "Settings.h"
#include "WebEngine.h"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QWindow>
#include <QScreen>
#include <QPainterPath>
#include <QPainter>
#include <QMouseEvent>
#include <QAbstractButton>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace Aqua;

static constexpr int shownVisits = 1000;

DownloadsPanel* DownloadsPanel::instance()
{
    static QPointer<DownloadsPanel> panel;
    if (!panel)
        panel = new DownloadsPanel;
    return panel;
}

static constexpr int shadowRoom = 14;
static constexpr int arrowHeight = 11;
static constexpr int bubbleWidth = 340;
static constexpr int headHeight = 36;
static constexpr int rowHeight = 48;
static constexpr int mostRows = 9;

// A small round button at a row's end: a lens that shows the file, or a cross.
class RoundButton : public QAbstractButton
{
  public:
    RoundButton()
    {
        setFixedSize(16, 16);
        setCursor(Qt::ArrowCursor);
    }
    void setCross(bool cross)
    {
        m_cross = cross;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        const int shade = isDown() ? 90 : underMouse() ? 120 : 155;
        p.setBrush(QColor(shade, shade, shade));
        p.drawEllipse(QRectF(1, 1, 14, 14));
        p.setPen(QPen(Qt::white, 1.5, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        if (m_cross)
        {
            p.drawLine(QPointF(5.6, 5.6), QPointF(10.4, 10.4));
            p.drawLine(QPointF(5.6, 10.4), QPointF(10.4, 5.6));
            return;
        }
        p.drawEllipse(QRectF(4.7, 4.7, 4.8, 4.8));
        p.drawLine(QPointF(9.2, 9.2), QPointF(11, 11));
    }

  private:
    bool m_cross = false;
};

// A download's row. A double click opens the file.
class DownloadRow : public QWidget
{
  public:
    explicit DownloadRow(const std::function<void()>& opened) : m_opened(opened) { setFixedHeight(rowHeight); }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(
            QRect(12, height() - 1, width() - 24, 1), Theme::dark() ? QColor(255, 255, 255, 28) : QColor(0, 0, 0, 28));
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton)
            m_opened();
    }

  private:
    std::function<void()> m_opened;
};

// Times and sizes from a film of the real one, frame by frame.
static constexpr int springMs = 330;
static constexpr int fadeMs = 230;
static constexpr int springRoom = 44; // for the moment it's too large

DownloadsPanel::DownloadsPanel() : QWidget(nullptr, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
{
    // It must not keep the browser running once the last window is closed.
    setAttribute(Qt::WA_QuitOnClose, false);
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowTitle(tr("Downloads"));
    auto* inside = new QWidget;
    m_list = new QVBoxLayout(inside);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(0);
    m_empty = new QLabel(tr("No Downloads"));
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setFixedHeight(rowHeight);
    m_empty->setEnabled(false);
    m_list->addWidget(m_empty);
    m_list->addStretch();
    m_scroll = new QScrollArea;
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setWidget(inside);
    for (QWidget* clear : {static_cast<QWidget*>(m_scroll), m_scroll->viewport(), inside})
        clear->setAutoFillBackground(false);

    auto* title = new QLabel(tr("Downloads"));
    title->setFont(Theme::font(13));
    title->setAlignment(Qt::AlignCenter);
    auto* clear = new QPushButton(tr("Clear"));
    connect(clear, &QPushButton::clicked, this, &DownloadsPanel::clearFinished);
    auto* head = m_head = new QWidget;
    head->setFixedHeight(headHeight);
    auto* h = new QHBoxLayout(head);
    h->setContentsMargins(8, 4, 8, 0);
    h->addSpacing(clear->sizeHint().width());
    h->addWidget(title, 1);
    h->addWidget(clear);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(springRoom, shadowRoom + arrowHeight, springRoom, springRoom + 4);
    v->setSpacing(0);
    v->addWidget(head);
    v->addWidget(m_scroll, 1);
    fit();

    m_spring.setDuration(springMs);
    m_spring.setKeyValues(
        {{0, 0.3}, {0.1, 0.45}, {0.2, 0.7}, {0.3, 1.0}, {0.42, 1.1}, {0.55, 1.08}, {0.8, 1.02}, {1, 1.0}});
    connect(&m_spring, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(&m_spring, &QVariantAnimation::finished, this, [this] { showParts(true); });
    m_fade.setDuration(fadeMs);
    m_fade.setStartValue(1.0);
    m_fade.setEndValue(0.0);
    connect(&m_fade, &QVariantAnimation::valueChanged, this, qOverload<>(&QWidget::update));
    connect(&m_fade, &QVariantAnimation::finished, this, &QWidget::hide);
}

void DownloadsPanel::fit()
{
    m_empty->setVisible(m_rows.isEmpty());
    const int rows = qBound(1, int(m_rows.size()), mostRows);
    setFixedSize(
        bubbleWidth + 2 * springRoom, shadowRoom + springRoom + arrowHeight + 4 + headHeight + rows * rowHeight);
}

void DownloadsPanel::open(QWidget* button)
{
    // A click on its button while it's there only puts it away.
    if (isVisible())
    {
        close();
        return;
    }
    m_button = button;
    m_behind = Backdrop::below(button);
    fit();
    // Below the button, but not past the screen's edge; the arrow makes up for that.
    const QPoint point = button->mapToGlobal(QPoint(button->width() / 2, button->height()));
    const QRect screen = button->screen()->availableGeometry();
    const int left = qBound(screen.left(), point.x() - width() / 2, qMax(screen.left(), screen.right() + 1 - width()));
    m_point = point.x();
    m_arrow = point.x() - left;
    winId();
    windowHandle()->setTransientParent(button->window()->windowHandle());
    move(left, point.y() - shadowRoom + 1);
    spring();
    show();
}

QRectF DownloadsPanel::box() const
{
    return QRectF(rect()).adjusted(springRoom, shadowRoom + arrowHeight, -springRoom, -springRoom);
}

void DownloadsPanel::showParts(bool on)
{
    if (on)
        m_whole = {};
    m_head->setVisible(on);
    m_scroll->setVisible(on);
    update();
}

void DownloadsPanel::spring()
{
    m_fade.stop();
    m_spring.stop();
    takeWhole();
    m_spring.start();
}

void DownloadsPanel::takeWhole()
{
    showParts(true);
    const QPixmap whole = grab();
    showParts(false);
    m_whole = whole;
}

void DownloadsPanel::closeEvent(QCloseEvent* e)
{
    if (!isVisible())
        return;
    e->ignore();
    if (m_fade.state() == QAbstractAnimation::Running)
        return;
    if (m_whole.isNull())
        takeWhole();
    m_spring.stop();
    m_fade.start();
}

void DownloadsPanel::mousePressEvent(QMouseEvent* e)
{
    // Its window is larger than what's seen of it.
    if (!box().contains(e->position()))
        close();
}

void DownloadsPanel::moveEvent(QMoveEvent* e)
{
    // The compositor may shift it, to keep it on the screen.
    QWidget::moveEvent(e);
    m_arrow = m_point - e->pos().x();
    if (!m_whole.isNull())
        takeWhole();
    update();
}

void DownloadsPanel::hideEvent(QHideEvent* e)
{
    QWidget::hideEvent(e);
    m_spring.stop();
    m_fade.stop();
    showParts(true);
    if (m_button)
        m_button->update();
}

void DownloadsPanel::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF box = this->box();
    QPainterPath shape = Paint::roundRect(box, 5);
    const double tip = qBound(box.left() + 18, double(m_arrow), box.right() - 18);
    if (!m_whole.isNull())
    {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QPointF root(tip, box.top() - arrowHeight);
        const bool fades = m_fade.state() == QAbstractAnimation::Running;
        const double size = fades ? 1 : m_spring.currentValue().toDouble();
        p.setOpacity(fades ? m_fade.currentValue().toDouble() : double(m_spring.currentTime()) / springMs);
        p.translate(root);
        p.scale(size, size);
        p.drawPixmap(-root, m_whole);
        return;
    }
    QPainterPath arrow;
    arrow.moveTo(tip - 12, box.top() + 1);
    arrow.lineTo(tip, box.top() - arrowHeight);
    arrow.lineTo(tip + 12, box.top() + 1);
    arrow.closeSubpath();
    shape = shape.united(arrow);
    p.setPen(Qt::NoPen);
    for (int i = shadowRoom - 2; i > 0; i -= 2)
    {
        QPainterPathStroker wide;
        wide.setWidth(2 * i);
        wide.setJoinStyle(Qt::RoundJoin);
        p.fillPath(wide.createStroke(shape).united(shape).translated(0, 2), QColor(0, 0, 0, 9));
    }
    const bool dark = Theme::dark();
    m_behind.draw(p, shape, this);
    static constexpr int dense = 232; // the rest is what shines through
    QLinearGradient fill(box.topLeft(), box.bottomLeft());
    fill.setColorAt(0, dark ? QColor(62, 62, 65, dense) : QColor(252, 252, 252, dense));
    fill.setColorAt(1, dark ? QColor(48, 48, 51, dense) : QColor(232, 232, 233, dense));
    p.setBrush(fill);
    p.setPen(QPen(dark ? QColor(0, 0, 0, 160) : QColor(0, 0, 0, 60), 1));
    p.drawPath(shape);
}

int DownloadsPanel::running() const
{
    return int(std::count_if(m_rows.begin(), m_rows.end(),
        [](const Row& r) { return r.download && r.download->state() == Download::Running; }));
}

void DownloadsPanel::remove(int row)
{
    delete m_rows[row].widget;
    delete m_rows[row].download;
    m_rows.removeAt(row);
}

void DownloadsPanel::clearFinished()
{
    for (int i = m_rows.size() - 1; i >= 0; --i)
        if (!m_rows[i].download || m_rows[i].download->state() != Download::Running)
            remove(i);
    fit();
    emit changed();
}

void DownloadsPanel::openFile(Download* download)
{
    if (download->state() != Download::Finished)
        return;
    hide();
    const QFileInfo file(download->path());
    // Opening one of these can start it.
    static const QStringList programs = {QStringLiteral("desktop"), QStringLiteral("sh"), QStringLiteral("run"),
        QStringLiteral("bin"), QStringLiteral("appimage"), QStringLiteral("jar"), QStringLiteral("py"),
        QStringLiteral("rpm"), QStringLiteral("deb"), QStringLiteral("flatpakref"), QStringLiteral("exe"),
        QStringLiteral("msi"), QStringLiteral("bat")};
    if (programs.contains(file.suffix().toLower()) || file.isExecutable())
    {
        const QString from = Address::site(download->url());
        const int button = Aqua::alert(m_button ? m_button->window() : nullptr,
            tr("“%1” is a program downloaded from the Internet. Are you sure you want to open it?")
                .arg(file.fileName().toHtmlEscaped()),
            from.isEmpty() ? QString() : tr("It came from “%1”.").arg(from.toHtmlEscaped()), {tr("Open"), tr("Cancel")},
            1);
        if (button != 0)
            return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(file.filePath()));
}

void DownloadsPanel::add(Download* download)
{
    auto* row = new DownloadRow([this, download = QPointer<Download>(download)] {
        if (download)
            openFile(download);
    });
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(12, 4, 16, 5);
    h->setSpacing(10);
    auto* icon = new QLabel;
    icon->setPixmap(QFileIconProvider().icon(QFileInfo(download->path())).pixmap(32, 32));
    h->addWidget(icon);
    auto* texts = new QVBoxLayout;
    texts->setSpacing(1);
    const QString fileName = QFileInfo(download->path()).fileName();
    auto* name = new QLabel(QFontMetrics(Theme::font(12)).elidedText(fileName, Qt::ElideMiddle, 232));
    name->setTextFormat(Qt::PlainText); // the site chose this name
    row->setToolTip(download->path().toHtmlEscaped());
    name->setFont(Theme::font(12));
    auto* bar = new QProgressBar;
    bar->setTextVisible(false);
    bar->setFixedHeight(10);
    auto* status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setFont(Theme::font(10));
    QPalette pale = status->palette();
    pale.setColor(QPalette::WindowText, Theme::c().secondaryText);
    status->setPalette(pale);
    texts->addStretch();
    texts->addWidget(name);
    texts->addWidget(bar);
    texts->addWidget(status);
    texts->addStretch();
    h->addLayout(texts, 1);
    auto* action = new RoundButton;
    h->addWidget(action);
    m_list->insertWidget(0, row);
    m_rows.prepend({download, row});

    connect(action, &QAbstractButton::clicked, download, [this, download] {
        if (download->state() == Download::Running)
        {
            download->cancel();
            return;
        }
        hide();
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(download->path()).absolutePath()));
    });
    auto refresh = [this, download, bar, status, action] {
        const Download::State state = download->state();
        const bool runs = state == Download::Running;
        const QLocale l;
        bar->setVisible(runs);
        // Whole percents: a file can be bigger than the bar's int.
        bar->setRange(0, download->total() > 0 ? 100 : 0);
        if (download->total() > 0)
            bar->setValue(int(download->received() * 100 / download->total()));
        const QString done = l.formattedDataSize(download->received(), 1, QLocale::DataSizeSIFormat);
        switch (state)
        {
        case Download::Running:
            status->setText(
                download->total() > 0
                    ? tr("%1 of %2").arg(done, l.formattedDataSize(download->total(), 1, QLocale::DataSizeSIFormat))
                    : done);
            break;
        case Download::Finished:
            status->setText(done);
            break;
        case Download::Cancelled:
            status->setText(tr("Cancelled"));
            break;
        case Download::Failed:
            status->setText(tr("Failed: %1").arg(download->error()));
            break;
        }
        action->setCross(runs);
        action->setToolTip(runs ? tr("Cancel") : tr("Show in Folder"));
        action->setVisible(runs || state == Download::Finished);
        emit changed();
    };
    connect(download, &Download::changed, row, refresh);
    connect(download, &Download::changed, this, [this, download, row] {
        if (download->state() != Download::Finished || Settings::text("ClearDownloads") != QLatin1String("done"))
            return;
        // Not from inside its own signal.
        QTimer::singleShot(0, this, [this, row = QPointer<QWidget>(row)] {
            for (int i = 0; i < m_rows.size(); ++i)
                if (row && m_rows[i].widget == row)
                {
                    remove(i);
                    fit();
                    emit changed();
                    return;
                }
        });
    });
    refresh();
    fit();
}

HistoryWindow* HistoryWindow::instance()
{
    static QPointer<HistoryWindow> window;
    if (!window)
        window = new HistoryWindow;
    return window;
}

HistoryWindow::HistoryWindow()
{
    setAttribute(Qt::WA_QuitOnClose, false);
    setAttribute(Qt::WA_DeleteOnClose);
    setTitle(tr("History"));
    auto* search = new SearchField;
    search->setPlaceholder(tr("Search History"));
    search->setPreferredWidth(220);
    auto* clear = new QPushButton(tr("Clear History…"));
    QHBoxLayout* bar = titleBar()->toolbarLayout();
    bar->addWidget(clear);
    bar->addStretch();
    bar->addWidget(search);
    titleBar()->setToolbarVisible(true);
    m_tree = new QTreeWidget;
    m_tree->setHeaderLabels({tr("Website"), tr("Address")});
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setAlternatingRowColors(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setColumnWidth(0, 330);
    setCentralWidget(m_tree);
    connect(search, &SearchField::textChanged, this, [this](const QString& text) {
        m_filter = text;
        fill();
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        if (alert(this, tr("Clear the whole history?"), tr("Bookmarks stay. This can’t be undone."),
                {tr("Clear"), tr("Cancel")}, 1) == 0)
            Library::instance().clearHistory();
    });
    connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) {
        const QUrl url = item->data(0, Qt::UserRole).toUrl();
        if (!url.isEmpty())
            emit opened(url);
    });
    connect(&Library::instance(), &Library::historyChanged, this, &HistoryWindow::fill);
    fill();
    resize(720, 460);
}

void HistoryWindow::fill()
{
    m_tree->clear();
    QDate day;
    QTreeWidgetItem* group = nullptr;
    int shown = 0;
    const QLocale l;
    for (const Visit& v : Library::instance().history())
    {
        const QString address = Address::display(v.url);
        if (!m_filter.isEmpty() && !v.title.contains(m_filter, Qt::CaseInsensitive) &&
            !address.contains(m_filter, Qt::CaseInsensitive))
            continue;
        if (++shown > shownVisits)
            break;
        if (!group || v.when.date() != day)
        {
            day = v.when.date();
            group = new QTreeWidgetItem(
                m_tree, {day == QDate::currentDate() ? tr("Today") : l.toString(day, QLocale::LongFormat)});
            group->setFirstColumnSpanned(true);
            group->setExpanded(true);
        }
        auto* item = new QTreeWidgetItem(group, {v.title.isEmpty() ? address : v.title, address});
        item->setData(0, Qt::UserRole, v.url);
    }
}
