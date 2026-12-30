#include "Panels.h"

#include "Address.h"
#include "AquaTheme.h"
#include "AquaWidgets.h"
#include "Library.h"
#include "Settings.h"
#include "WebEngine.h"

#include <QDesktopServices>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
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

DownloadsPanel::DownloadsPanel()
{
    // It must not keep the browser running once the last window is closed.
    setAttribute(Qt::WA_QuitOnClose, false);
    setTitle(tr("Downloads"));
    auto* scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    auto* inside = new QWidget;
    inside->setAutoFillBackground(true);
    inside->setBackgroundRole(QPalette::Base);
    m_list = new QVBoxLayout(inside);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(0);
    m_empty = new QLabel(tr("No Downloads"));
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setMinimumHeight(80);
    m_empty->setEnabled(false);
    m_list->addWidget(m_empty);
    m_list->addStretch();
    scroll->setWidget(inside);
    setCentralWidget(scroll);
    auto* clear = new QPushButton(tr("Clear"));
    connect(clear, &QPushButton::clicked, this, &DownloadsPanel::clearFinished);
    BottomBar* bar = bottomBar(32);
    bar->layout()->addWidget(clear);
    bar->layout()->addStretch();
    resize(420, 320);
}

int DownloadsPanel::running() const
{
    return int(std::count_if(m_rows.begin(), m_rows.end(),
        [](const Row& r) { return r.download && r.download->state() == Download::Running; }));
}

void DownloadsPanel::updateEmpty()
{
    m_empty->setVisible(m_rows.isEmpty());
}

void DownloadsPanel::clearFinished()
{
    for (int i = m_rows.size() - 1; i >= 0; --i)
    {
        if (m_rows[i].download && m_rows[i].download->state() == Download::Running)
            continue;
        delete m_rows[i].widget;
        delete m_rows[i].download;
        m_rows.removeAt(i);
    }
    updateEmpty();
    emit changed();
}

void DownloadsPanel::add(Download* download)
{
    auto* row = new QWidget;
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(12, 8, 12, 8);
    h->setSpacing(10);
    auto* icon = new QLabel;
    icon->setPixmap(QFileIconProvider().icon(QFileInfo(download->path())).pixmap(32, 32));
    h->addWidget(icon);
    auto* texts = new QVBoxLayout;
    texts->setSpacing(2);
    const QString fileName = QFileInfo(download->path()).fileName();
    auto* name = new QLabel(QFontMetrics(Theme::font(12, true)).elidedText(fileName, Qt::ElideMiddle, 240));
    name->setTextFormat(Qt::PlainText); // the site chose this name
    name->setToolTip(download->path().toHtmlEscaped());
    name->setFont(Theme::font(12, true));
    auto* bar = new QProgressBar;
    bar->setTextVisible(false);
    auto* status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setFont(Theme::font(11));
    texts->addWidget(name);
    texts->addWidget(bar);
    texts->addWidget(status);
    h->addLayout(texts, 1);
    auto* open = new QPushButton(tr("Open"));
    auto* action = new QPushButton;
    h->addWidget(open);
    h->addWidget(action);
    m_list->insertWidget(0, row);
    m_rows.prepend({download, row});

    connect(open, &QPushButton::clicked, download, [this, download] {
        const QFileInfo file(download->path());
        // Opening one of these can start it.
        static const QStringList programs = {QStringLiteral("desktop"), QStringLiteral("sh"), QStringLiteral("run"),
            QStringLiteral("bin"), QStringLiteral("appimage"), QStringLiteral("jar"), QStringLiteral("py"),
            QStringLiteral("rpm"), QStringLiteral("deb"), QStringLiteral("flatpakref"), QStringLiteral("exe"),
            QStringLiteral("msi"), QStringLiteral("bat")};
        if (programs.contains(file.suffix().toLower()) || file.isExecutable())
        {
            const QString from = Address::site(download->url());
            const int button = Aqua::alert(this,
                tr("“%1” is a program downloaded from the Internet. Are you sure you want to open it?")
                    .arg(file.fileName().toHtmlEscaped()),
                from.isEmpty() ? QString() : tr("It came from “%1”.").arg(from.toHtmlEscaped()),
                {tr("Open"), tr("Cancel")}, 1);
            if (button != 0)
                return;
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(file.filePath()));
    });
    connect(action, &QPushButton::clicked, download, [download] {
        if (download->state() == Download::Running)
            download->cancel();
        else
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(download->path()).absolutePath()));
    });
    auto refresh = [this, download, bar, status, open, action] {
        const Download::State state = download->state();
        const bool runs = state == Download::Running;
        const QLocale l;
        bar->setVisible(runs);
        // Whole percents: a file can be bigger than the bar's int.
        bar->setRange(0, download->total() > 0 ? 100 : 0);
        if (download->total() > 0)
            bar->setValue(int(download->received() * 100 / download->total()));
        const QString done = l.formattedDataSize(download->received());
        switch (state)
        {
        case Download::Running:
            status->setText(
                download->total() > 0 ? tr("%1 of %2").arg(done, l.formattedDataSize(download->total())) : done);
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
        open->setVisible(state == Download::Finished);
        action->setText(runs ? tr("Cancel") : tr("Show in Folder"));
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
                    delete m_rows[i].widget;
                    delete m_rows[i].download;
                    m_rows.removeAt(i);
                    updateEmpty();
                    emit changed();
                    return;
                }
        });
    });
    refresh();
    updateEmpty();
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
