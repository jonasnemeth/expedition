#include "Preferences.h"

#include "Address.h"
#include "AquaFileDialog.h"
#include "AquaPaint.h"
#include "AquaPopUp.h"
#include "AquaTheme.h"
#include "AquaWidgets.h"
#include "Blocker.h"
#include "BrowserWindow.h"
#include "Icons.h"
#include "Pictures.h"
#include "Layout.h"
#include "Library.h"
#include "Settings.h"
#include "StartPage.h"
#include "WebEngine.h"

#include <QApplication>
#include <QCheckBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainterPath>
#include <QLocale>
#include <QListWidget>
#include <QLineEdit>
#include <QPainter>
#include <QStandardPaths>
#include <QSettings>
#include <QRadioButton>
#include <QProcess>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

using namespace Aqua;

enum Drawing
{
    Switch,
    TabCards,
    Lens,
    Lock,
    Hand,
    Globe,
    Puzzle,
    Gear,
    Person,
    Record
};

// For icon themes that have none.
static QIcon drawn(int what)
{
    QPixmap pixmap(64, 64);
    pixmap.setDevicePixelRatio(2);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient metal(0, 2, 0, 30);
    metal.setColorAt(0, QColor(250, 250, 250));
    metal.setColorAt(1, QColor(176, 178, 182));
    const QPen line(QColor(96, 98, 102), 1);
    p.setPen(line);
    p.setBrush(metal);
    switch (what)
    {
    case Switch:
        p.drawRoundedRect(QRectF(7.5, 2.5, 17, 27), 2, 2);
        p.setBrush(QColor(60, 62, 66));
        p.drawRect(QRectF(13.5, 10.5, 5, 11));
        p.setBrush(metal);
        p.drawRect(QRectF(13.5, 8.5, 5, 6));
        break;
    case Person: {
        QLinearGradient black(0, 3, 0, 30);
        black.setColorAt(0, QColor(70, 70, 72));
        black.setColorAt(1, QColor(12, 12, 14));
        QPainterPath shape;
        shape.setFillRule(Qt::WindingFill);
        shape.addEllipse(QRectF(10.5, 3, 11, 14));
        shape.addRect(QRectF(13, 14, 6, 6));
        shape.moveTo(3.5, 29);
        shape.cubicTo(3.5, 21, 9, 21, 13, 18.5);
        shape.lineTo(19, 18.5);
        shape.cubicTo(23, 21, 28.5, 21, 28.5, 29);
        shape.closeSubpath();
        p.fillPath(shape, black);
        break;
    }
    case Record: {
        QLinearGradient black(0, 2, 0, 30);
        black.setColorAt(0, QColor(84, 84, 88));
        black.setColorAt(1, QColor(20, 20, 22));
        p.setPen(QPen(QColor(10, 10, 12), 1));
        p.setBrush(black);
        p.drawRoundedRect(QRectF(2.5, 3.5, 27, 25), 3, 3);
        QRadialGradient red(QPointF(15, 13), 9);
        red.setColorAt(0, QColor(255, 120, 110));
        red.setColorAt(1, QColor(206, 20, 16));
        p.setPen(QPen(QColor(245, 245, 245), 1.6));
        p.setBrush(red);
        p.drawEllipse(QRectF(10, 10, 12, 12));
        break;
    }
    case TabCards:
        p.drawRoundedRect(QRectF(3.5, 4.5, 12, 8), 2, 2);
        p.drawRoundedRect(QRectF(16.5, 4.5, 12, 8), 2, 2);
        p.setBrush(Qt::white);
        p.drawRect(QRectF(2.5, 10.5, 27, 17));
        break;
    case Lens:
        p.setBrush(QColor(206, 228, 250));
        p.setPen(QPen(QColor(110, 112, 118), 3));
        p.drawEllipse(QRectF(4, 4, 17, 17));
        p.setPen(QPen(QColor(90, 92, 98), 5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(20.5, 20.5), QPointF(27, 27));
        break;
    case Lock:
        p.setPen(QPen(QColor(120, 122, 128), 3));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(9.5, 3, 13, 18), 0, 180 * 16);
        p.setPen(line);
        p.setBrush(QColor(236, 190, 74));
        p.drawRoundedRect(QRectF(5.5, 12.5, 21, 16), 2, 2);
        break;
    case Hand:
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(128, 130, 134));
        p.drawEllipse(QRectF(2, 2, 28, 28));
        p.setPen(QPen(Qt::white, 2.6, Qt::SolidLine, Qt::RoundCap));
        for (int i = 0; i < 4; ++i)
            p.drawLine(QPointF(11.5 + i * 3.1, i == 0 || i == 3 ? 10.5 : 8.5), QPointF(12 + i * 2.8, 17));
        p.drawLine(QPointF(8.6, 15.5), QPointF(12, 20));
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(10.6, 15.5, 11.2, 9), 4, 4);
        break;
    case Globe: {
        QRadialGradient sea(QPointF(12, 10), 20);
        sea.setColorAt(0, QColor(160, 206, 252));
        sea.setColorAt(1, QColor(30, 92, 180));
        p.setPen(QPen(QColor(26, 74, 140), 0.8));
        p.setBrush(sea);
        p.drawEllipse(QRectF(2.5, 2.5, 27, 27));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 170), 1));
        p.drawEllipse(QRectF(9.5, 2.5, 13, 27));
        p.drawLine(QPointF(2.5, 16), QPointF(29.5, 16));
        p.drawArc(QRectF(2, -9, 28, 20), 200 * 16, 140 * 16);
        p.drawArc(QRectF(2, 21, 28, 20), 20 * 16, 140 * 16);
        break;
    }
    case Puzzle: {
        QPainterPath piece;
        piece.addRoundedRect(QRectF(4, 10, 19, 19), 1.5, 1.5);
        QPainterPath knobs, holes;
        knobs.addEllipse(QRectF(9.5, 3.5, 8, 8.5));
        knobs.addEllipse(QRectF(21, 15.5, 8.5, 8));
        holes.addEllipse(QRectF(2, 15.5, 7.5, 8));
        holes.addEllipse(QRectF(9.5, 23.5, 8, 7.5));
        QLinearGradient green(0, 4, 0, 30);
        green.setColorAt(0, QColor(150, 206, 118));
        green.setColorAt(1, QColor(84, 156, 62));
        p.setPen(QPen(QColor(58, 112, 44), 0.8));
        p.setBrush(green);
        p.drawPath(piece.united(knobs).subtracted(holes));
        break;
    }
    case Gear:
        p.translate(16, 16);
        for (int i = 0; i < 8; ++i)
        {
            p.rotate(45);
            p.drawRect(QRectF(-3, -14, 6, 7));
        }
        p.drawEllipse(QRectF(-10, -10, 20, 20));
        p.setBrush(QColor(90, 92, 98));
        p.drawEllipse(QRectF(-4, -4, 8, 8));
        break;
    }
    p.end();
    return QIcon(pixmap);
}

// --- The rows of a pane -------------------------------------------------------------

using Choices = QList<QPair<QString, QVariant>>;

static PopUp* choice(const char* key, const Choices& choices)
{
    auto* popup = new PopUp;
    for (const auto& c : choices)
        popup->addItem(c.first, c.second);
    popup->setCurrentIndex(qMax(0, popup->findData(Settings::instance().value(key))));
    QObject::connect(
        popup, &PopUp::activated, popup, [popup, key] { Settings::instance().set(key, popup->currentData()); });
    return popup;
}

static QCheckBox* check(const char* key, const QString& label)
{
    auto* box = new QCheckBox(label);
    box->setChecked(Settings::on(key));
    QObject::connect(box, &QCheckBox::toggled, box, [key](bool on) { Settings::instance().set(key, on); });
    return box;
}

// One of a few, all in sight.
static QWidget* radios(const char* key, const Choices& choices)
{
    auto* group = new QWidget;
    auto* v = new QVBoxLayout(group);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(3);
    for (const auto& c : choices)
    {
        auto* button = new QRadioButton(c.first);
        button->setChecked(Settings::instance().value(key) == c.second);
        QObject::connect(button, &QRadioButton::toggled, group, [key, value = c.second](bool on) {
            if (on)
                Settings::instance().set(key, value);
        });
        v->addWidget(button);
    }
    return group;
}

static Choices searchEngineChoices()
{
    Choices engines;
    for (const Address::SearchEngine& e : Address::searchEngines())
        engines << qMakePair(e.name, QVariant(e.id));
    return engines;
}

static QWidget* autoplay()
{
    return choice("Autoplay", {{Preferences::tr("Stop Media with Sound"), QStringLiteral("silent")},
                                  {Preferences::tr("Never Auto-Play"), QStringLiteral("never")},
                                  {Preferences::tr("Allow All Auto-Play"), QStringLiteral("always")}});
}

static QWidget* pageZoom()
{
    Choices zooms;
    for (int z : {75, 85, 100, 115, 125, 150, 175, 200})
        zooms << qMakePair(QStringLiteral("%1 %").arg(z), QVariant(z));
    return choice("PageZoom", zooms);
}

// Which browser the desktop opens links with, and a way to make it this one.
static QWidget* defaultBrowser()
{
    static const QString own = QStringLiteral("darwinism-expedition.desktop");
    auto* popup = new PopUp;
    auto* ask = new QProcess(popup);
    QObject::connect(ask, &QProcess::finished, popup, [popup, ask] {
        const QString now = QString::fromUtf8(ask->readAllStandardOutput()).trimmed();
        popup->clear();
        if (now != own && !now.isEmpty())
        {
            const QSettings entry(
                QStandardPaths::locate(QStandardPaths::ApplicationsLocation, now), QSettings::IniFormat);
            const QString name = entry.value(QStringLiteral("Desktop Entry/Name")).toString();
            popup->addItem(name.isEmpty() ? QString(now).remove(QStringLiteral(".desktop")) : name, now);
        }
        popup->addItem(QApplication::applicationDisplayName(), own);
        popup->setCurrentIndex(0);
    });
    ask->start(QStringLiteral("xdg-settings"), {QStringLiteral("get"), QStringLiteral("default-web-browser")});
    QObject::connect(popup, &PopUp::activated, popup, [popup] {
        QProcess::startDetached(QStringLiteral("xdg-settings"),
            {QStringLiteral("set"), QStringLiteral("default-web-browser"), popup->currentData().toString()});
    });
    popup->addItem(QApplication::applicationDisplayName(), own);
    return popup;
}

static QFormLayout* form(QWidget* pane)
{
    auto* f = new QFormLayout(pane);
    f->setContentsMargins(40, 22, 40, 24);
    f->setVerticalSpacing(11);
    f->setLabelAlignment(Qt::AlignRight);
    f->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    f->setFormAlignment(Qt::AlignHCenter | Qt::AlignTop);
    return f;
}

static QLabel* note(const QString& text)
{
    auto* l = new QLabel(text);
    l->setFont(Theme::font(11));
    l->setWordWrap(true);
    l->setFixedWidth(330);
    l->setEnabled(false);
    return l;
}

// --- The window -----------------------------------------------------------------------

void Preferences::open(WebEngine* engine, const QUrl& page)
{
    static QPointer<Preferences> window;
    if (!window)
        window = new Preferences(engine);
    window->m_page = page;
    window->show();
    window->raise();
    window->activateWindow();
}

Preferences::Preferences(WebEngine* engine) : m_engine(engine)
{
    setAttribute(Qt::WA_QuitOnClose, false);
    setAttribute(Qt::WA_DeleteOnClose);
    m_panes = new QStackedWidget;
    const bool classic = Layout::current().classicPanes;
    addPane(tr("General"), {QStringLiteral("preferences-system"), QStringLiteral("preferences-desktop")}, Switch,
        generalPane());
    addPane(tr("Tabs"), {}, TabCards, tabsPane());
    if (!classic)
        addPane(tr("Search"), {}, Lens, searchPane());
    addPane(tr("Security"), {}, Lock, securityPane());
    addPane(tr("Privacy"), {}, classic ? Person : Hand, privacyPane());
    if (classic)
        addPane(tr("Notifications"), {}, Record, notificationsPane());
    else
        addPane(tr("Websites"), {}, Globe, websitesPane());
    if (m_engine->canBlock())
        addPane(tr("Extensions"), {}, Puzzle, extensionsPane());
    addPane(tr("Advanced"), {}, Gear, advancedPane());
    titleBar()->toolbarLayout()->addStretch();
    titleBar()->setToolbarVisible(true);
    setCentralWidget(m_panes);
    select(0);
}

void Preferences::addPane(const QString& name, const QStringList& icons, int drawing, QWidget* pane)
{
    static const QHash<int, QString> originals = {{TabCards, QStringLiteral("TabsPreferences")},
        {Lock, QStringLiteral("SecurityPreferences")}, {Puzzle, QStringLiteral("ExtensionsPrefIcon32")},
        {Lens, QStringLiteral("SearchPreferences")}, {Hand, QStringLiteral("PrivacyPreferences")},
        {Record, QStringLiteral("NotificationsPreferences")}};
    QIcon icon = originals.contains(drawing) ? Pictures::icon(originals.value(drawing)) : QIcon();
    for (const QString& i : icons)
        if (icon.isNull())
            icon = QIcon::fromTheme(i);
    auto* item = new ToolItem(icon.isNull() ? drawn(drawing) : icon, name);
    item->setCheckable(true);
    connect(item, &ToolItem::clicked, this, [this, i = int(m_items.size())] { select(i); });
    titleBar()->toolbarLayout()->addWidget(item);
    m_items << item;
    m_names << name;
    m_panes->addWidget(pane);
}

void Preferences::select(int i)
{
    m_panes->setCurrentIndex(i);
    for (int k = 0; k < m_items.size(); ++k)
        m_items[k]->setChecked(k == i);
    setTitle(m_names[i]);
    // Each pane is as tall as what it holds, and all are equally wide.
    static constexpr int narrowest = 640;
    int widest = 0;
    for (int k = 0; k < m_panes->count(); ++k)
        widest = qMax(widest, m_panes->widget(k)->sizeHint().width());
    widest = qMax(widest, narrowest);
    m_panes->setFixedSize(widest, m_panes->widget(i)->sizeHint().height());
    QTimer::singleShot(0, this, [this] { adjustSize(); });
}

QWidget* Preferences::generalPane()
{
    auto* pane = new QWidget;
    QFormLayout* f = form(pane);
    const Choices pages = {
        {Layout::current().start == Layout::Favorites ? tr("Favorites") : tr("Top Sites"), QStringLiteral("sites")},
        {tr("Homepage"), QStringLiteral("home")}, {tr("Empty Page"), QStringLiteral("empty")},
        {tr("Same Page"), QStringLiteral("same")}};
    const bool classic = Layout::current().classicPanes;
    if (classic)
    {
        f->addRow(tr("Default web browser:"), defaultBrowser());
        f->addRow(tr("Default search engine:"), choice("SearchEngine", searchEngineChoices()));
        f->addItem(new QSpacerItem(0, 6));
    }
    f->addRow(tr("Expedition opens with:"),
        choice("OpensWith", {{tr("A new window"), QStringLiteral("new")},
                                {tr("All windows from last session"), QStringLiteral("last")}}));
    f->addRow(tr("New windows open with:"), choice("NewWindows", pages));
    f->addRow(tr("New tabs open with:"), choice("NewTabs", pages));

    auto* home = new QLineEdit(Settings::text("Homepage"));
    home->setMinimumWidth(290);
    home->setPlaceholderText(QStringLiteral("example.org"));
    connect(home, &QLineEdit::editingFinished, this,
        [home] { Settings::instance().set("Homepage", home->text().trimmed()); });
    f->addRow(tr("Homepage:"), home);
    auto* take = new QPushButton(tr("Set to Current Page"));
    connect(take, &QPushButton::clicked, this, [this, home] {
        if (Address::display(m_page).isEmpty())
            return;
        home->setText(m_page.toString(QUrl::FullyEncoded));
        Settings::instance().set("Homepage", home->text());
    });
    f->addRow(QString(), take);

    f->addRow(tr("Remove history items:"),
        choice("KeepHistoryDays", {{tr("After one day"), 1}, {tr("After one week"), 7}, {tr("After two weeks"), 14},
                                      {tr("After one month"), 31}, {tr("After one year"), 365}, {tr("Manually"), 0}}));
    if (Layout::current().start != Layout::Favorites)
        f->addRow(tr("Top Sites shows:"),
            choice("TopSites", {{tr("6 sites"), 6}, {tr("12 sites"), 12}, {tr("24 sites"), 24}}));
    if (classic)
        f->addItem(new QSpacerItem(0, 6));
    auto* folder = new PopUp;
    auto show = [folder] {
        const QString path = Settings::text("DownloadFolder");
        folder->clear();
        folder->addItem(QFileInfo(path).fileName(), path);
        folder->addSeparator();
        folder->addItem(tr("Other…"));
        folder->setCurrentIndex(0);
        folder->setToolTip(path.toHtmlEscaped());
    };
    show();
    connect(folder, &PopUp::activated, this, [this, folder, show](int i) {
        if (i > 0)
        {
            const QString picked =
                getExistingDirectory(this, tr("Save downloads to"), Settings::text("DownloadFolder"));
            if (!picked.isEmpty())
                Settings::instance().set("DownloadFolder", picked);
        }
        QTimer::singleShot(0, folder, show);
    });
    f->addRow(classic ? tr("Save downloaded files to:") : tr("File download location:"), folder);
    f->addRow(tr("Remove download list items:"),
        choice("ClearDownloads",
            {{tr("Manually"), QStringLiteral("byhand")}, {tr("Upon Successful Download"), QStringLiteral("done")}}));
    if (classic) // all of one width, as wide as the homepage
        for (PopUp* popup : pane->findChildren<PopUp*>())
            popup->setFixedWidth(home->minimumWidth());
    return pane;
}

QWidget* Preferences::tabsPane()
{
    auto* pane = new QWidget;
    auto* v = new QVBoxLayout(pane);
    v->setContentsMargins(40, 18, 40, 22);
    v->setSpacing(0);
    auto* top = new QHBoxLayout;
    top->addStretch();
    top->addWidget(new QLabel(tr("Open pages in tabs instead of windows:")));
    top->addSpacing(6);
    top->addWidget(choice(
        "TabsInsteadOfWindows", {{tr("Never"), QStringLiteral("never")}, {tr("Automatically"), QStringLiteral("auto")},
                                    {tr("Always"), QStringLiteral("always")}}));
    top->addStretch();
    v->addLayout(top);
    v->addSpacing(18);

    auto* boxes = new QVBoxLayout;
    boxes->setSpacing(4);
    boxes->addWidget(check("CommandClickTabs", tr("⌘-click opens a link in a new tab")));
    boxes->addWidget(check("SwitchToNewTabs", tr("When a new tab or window opens, make it active")));
    boxes->addWidget(check("NumberKeys", tr("Use ⌘-1 through ⌘-9 to switch tabs")));
    boxes->addWidget(check("ShowTabIcons", tr("Show website icons in tabs")));
    boxes->addWidget(check("AlwaysShowTabs", tr("Always show the tab bar")));
    boxes->addWidget(check("SleepingTabs", tr("Let tabs sleep that haven’t been used for a while")));
    auto* middle = new QHBoxLayout;
    middle->addStretch();
    middle->addLayout(boxes);
    middle->addStretch();
    v->addLayout(middle);
    v->addSpacing(20);

    // What the keys do depends on the first two boxes.
    auto* keys = new QGridLayout;
    keys->setHorizontalSpacing(8);
    keys->setVerticalSpacing(1);
    QList<QLabel*> meanings;
    const QStringList names = {
        tr("⌘-click:"), tr("⌘-Shift-click:"), tr("⌘-Option-click:"), tr("⌘-Option-Shift-click:")};
    for (int i = 0; i < names.size(); ++i)
    {
        auto* name = new QLabel(names[i]);
        auto* meaning = new QLabel;
        name->setFont(Theme::font(11));
        meaning->setFont(Theme::font(11));
        meaning->setMinimumWidth(330);
        keys->addWidget(name, i, 0, Qt::AlignRight);
        keys->addWidget(meaning, i, 1);
        meanings << meaning;
    }
    auto explain = [meanings] {
        for (int i = 0; i < meanings.size(); ++i)
        {
            const bool window = bool(i & 2) == Settings::on("CommandClickTabs");
            const bool front = bool(i & 1) != Settings::on("SwitchToNewTabs");
            meanings[i]->setText(window  ? front ? tr("Opens a link in a new window, and makes it the active window.")
                                                 : tr("Opens a link in a new window.")
                                 : front ? tr("Opens a link in a new tab, and makes it the active tab.")
                                         : tr("Opens a link in a new tab."));
        }
    };
    connect(&Settings::instance(), &Settings::changed, pane, explain);
    explain();
    v->addLayout(keys);
    v->addStretch();
    return pane;
}

QWidget* Preferences::searchPane()
{
    auto* pane = new QWidget;
    QFormLayout* f = form(pane);
    f->addRow(tr("Search engine:"), choice("SearchEngine", searchEngineChoices()));
    f->addRow(tr("Smart Search Field:"), check("SuggestBookmarks", tr("Show matching bookmarks")));
    f->addRow(QString(), check("SuggestHistory", tr("Show matching pages from the history")));
    f->addRow(
        QString(), note(tr("Suggestions come from this computer only. What you type is sent when you press Return.")));
    return pane;
}

QWidget* Preferences::privacyPane()
{
    auto* pane = new QWidget;
    QFormLayout* f = form(pane);
    const bool classic = Layout::current().classicPanes;
    const Choices cookies = {{tr("From third parties and advertisers"), QStringLiteral("visited")},
        {tr("Always"), QStringLiteral("never")}, {tr("Never"), QStringLiteral("always")}};
    QWidget* tracking = check("PreventTracking", tr("Prevent cross-site tracking"));
    if (!classic)
    {
        f->addRow(tr("Block cookies:"), choice("Cookies", cookies));
        f->addRow(tr("Website tracking:"), tracking);
    }
    auto* data = new QPushButton(tr("Remove All Website Data…"));
    connect(data, &QPushButton::clicked, this, [this] {
        if (alert(this, tr("Remove all cookies and stored pages?"), tr("You will be logged out of websites."),
                {tr("Remove"), tr("Cancel")}, 1) == 0)
            m_engine->clearWebsiteData();
    });
    f->addRow(classic ? tr("Cookies and other website data:") : tr("Website data:"), data);
    auto* history = new QPushButton(tr("Clear History…"));
    connect(history, &QPushButton::clicked, this, [this] {
        if (alert(this, tr("Clear the whole history?"), tr("Bookmarks stay. This can’t be undone."),
                {tr("Clear"), tr("Cancel")}, 1) == 0)
        {
            Library::instance().clearHistory();
            Thumbnails::clear();
            Icons::clear();
        }
    });
    f->addRow(QString(), history);
    if (!classic)
        return pane;
    const Choices ask = {{tr("Prompt for each website"), true}, {tr("Deny without prompting"), false}};
    f->addRow(tr("Block cookies and other website data:"), radios("Cookies", cookies));
    f->addRow(tr("Limit website access to location services:"), radios("AskForLocation", ask));
    f->addRow(tr("Limit access to camera and microphone:"), radios("AskForCamera", ask));
    f->addRow(tr("Website tracking:"), tracking);
    f->addRow(tr("Smart Search Field:"), check("SuggestBookmarks", tr("Show matching bookmarks")));
    f->addRow(QString(), check("SuggestHistory", tr("Show matching pages from the history")));
    return pane;
}

QWidget* Preferences::notificationsPane()
{
    auto* pane = new QWidget;
    auto* v = new QVBoxLayout(pane);
    v->setContentsMargins(40, 22, 40, 24);
    v->setSpacing(10);
    v->addWidget(new QLabel(tr("Websites can show alerts on your desktop once you have agreed.")));
    v->addWidget(check("AskForNotifications", tr("Allow websites to ask for permission to send notifications")));
    v->addStretch();
    return pane;
}

QWidget* Preferences::securityPane()
{
    auto* pane = new QWidget;
    QFormLayout* f = form(pane);
    f->addRow(tr("Fraudulent sites:"), check("WarnAboutFraud", tr("Warn when visiting a fraudulent website")));
    f->addRow(tr("Connections:"), check("PreferSecure", tr("Use HTTPS wherever a website offers it")));
    f->addRow(tr("Web content:"), check("JavaScript", tr("Enable JavaScript")));
    if (Layout::current().classicPanes)
        f->addRow(QString(), check("BlockPopUps", tr("Block pop-up windows")));
    f->addRow(tr("Lockdown:"), check("Lockdown", tr("Leave out what attacks often use")));
    f->addRow(QString(),
        note(tr("For people who may be targeted. Websites get slower, and games and video calls stop working. "
                "Takes effect when %1 is opened the next time.")
                .arg(QApplication::applicationDisplayName())));
    f->addRow(tr("Sandbox:"),
        note(m_engine->locksAway()
                 ? tr("On. Pages can’t reach your files, not even through a flaw in the engine.")
                 : tr("Off. Install bubblewrap, or allow user namespaces, to keep pages away from your files.")));
    return pane;
}

QWidget* Preferences::websitesPane()
{
    auto* pane = new QWidget;
    QFormLayout* f = form(pane);
    const Choices ask = {{tr("Ask"), true}, {tr("Deny"), false}};
    f->addRow(tr("Auto-Play:"), autoplay());
    f->addRow(tr("Page Zoom:"), pageZoom());
    f->addRow(tr("Camera and Microphone:"), choice("AskForCamera", ask));
    f->addRow(tr("Location:"), choice("AskForLocation", ask));
    f->addRow(tr("Notifications:"), choice("AskForNotifications", ask));
    f->addRow(tr("Pop-up Windows:"), choice("BlockPopUps", {{tr("Block"), true}, {tr("Allow"), false}}));
    return pane;
}

QWidget* Preferences::extensionsPane()
{
    auto* pane = new QWidget;
    QFormLayout* f = form(pane);
    f->addRow(tr("Content blocker:"), check("BlockContent", tr("Block ads and dangerous websites’ content")));
    QList<QCheckBox*> more = {
        check("BlockTrackers", tr("Block trackers")), check("BlockCookieNotices", tr("Hide cookie notices"))};
    for (QCheckBox* box : std::as_const(more))
        f->addRow(QString(), box);

    auto* row = new QWidget;
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    auto* update = new QPushButton(tr("Update Now"));
    auto* state = new QLabel;
    state->setFont(Theme::font(11));
    h->addWidget(update);
    h->addWidget(state);
    f->addRow(tr("Filters:"), row);
    connect(update, &QPushButton::clicked, pane, [] { Blocker::instance().update(); });

    auto* sites = new QListWidget;
    sites->setFixedSize(300, 92);
    auto* remove = new QPushButton(tr("Remove"));
    f->addRow(tr("Block nothing on:"), sites);
    f->addRow(QString(), remove);
    connect(remove, &QPushButton::clicked, pane, [sites] {
        if (const QListWidgetItem* item = sites->currentItem())
            Blocker::allowOn(QUrl(QStringLiteral("https://") + item->text()), false);
    });
    connect(sites, &QListWidget::itemSelectionChanged, remove,
        [sites, remove] { remove->setEnabled(!sites->selectedItems().isEmpty()); });
    f->addRow(QString(), note(tr("The filters come from uBlock Origin, EasyList and EasyPrivacy. To add a website "
                                 "above, open it and choose View > Block Content on This Website.")));

    auto show = [=] {
        const Blocker& b = Blocker::instance();
        const bool on = Settings::on("BlockContent");
        for (QCheckBox* box : more)
            box->setEnabled(on);
        update->setEnabled(on && !b.busy());
        const QString made = b.count() == 0 ? tr("None yet")
                                            : tr("%1 filters, %2")
                                                  .arg(QLocale().toString(b.count()),
                                                      b.updated().isValid()
                                                          ? QLocale().toString(b.updated().date(), QLocale::ShortFormat)
                                                          : tr("incomplete"));
        state->setText(b.busy() ? tr("Updating…") : b.failed() ? tr("Some couldn’t be updated. %1").arg(made) : made);
        const QStringList allowed = Settings::instance().value("AllowedSites").toStringList();
        QStringList shown;
        for (int i = 0; i < sites->count(); ++i)
            shown << sites->item(i)->text();
        if (shown != allowed)
        {
            sites->clear();
            sites->addItems(allowed);
        }
        remove->setEnabled(!sites->selectedItems().isEmpty());
    };
    connect(&Blocker::instance(), &Blocker::changed, pane, show);
    connect(&Settings::instance(), &Settings::changed, pane, show);
    show();
    return pane;
}

void Preferences::addEngine(QFormLayout* f)
{
    const QList<WebEngine::Choice> all = WebEngine::choices();
    if (all.size() > 1)
    {
        auto* popup = new PopUp;
        for (const WebEngine::Choice& c : all)
            popup->addItem(c.label, c.id);
        popup->setCurrentIndex(popup->findData(WebEngine::chosen()));
        connect(popup, &PopUp::activated, this, [this, popup, now = WebEngine::chosen()] {
            const QString wanted = popup->currentData().toString();
            Settings::instance().set("Engine", wanted);
            if (wanted == now)
                return;
            const int answer = Aqua::alert(this, tr("Restart to use %1?").arg(popup->currentText()),
                tr("Your tabs come back, private windows don’t. Each engine keeps its own cookies, so "
                   "you’ll have to log in to websites again."),
                {tr("Restart"), tr("Later")}, 1);
            if (answer == 0)
                BrowserWindow::restart();
        });
        f->addRow(tr("Engine:"), popup);
        f->addRow(QString(), note(m_engine->name()));
        return;
    }
    f->addRow(tr("Engine:"), note(m_engine->name()));
}

QWidget* Preferences::advancedPane()
{
    auto* pane = new QWidget;
    QFormLayout* f = form(pane);
    f->addRow(tr("Smart Search Field:"), check("FullAddress", tr("Show full website address")));
    Choices sizes = {{tr("Any size"), 0}};
    for (int s : {9, 10, 11, 12, 14, 18, 24})
        sizes << qMakePair(QString::number(s), QVariant(s));
    f->addRow(tr("Smallest font size:"), choice("SmallestFont", sizes));
    if (Layout::current().classicPanes)
    {
        f->addRow(tr("Page zoom:"), pageZoom());
        f->addRow(tr("Auto-play:"), autoplay());
    }
    auto* speed = new QSlider(Qt::Horizontal);
    speed->setRange(50, 250);
    speed->setPageStep(25);
    speed->setTracking(false); // once it's let go, not all along the way
    speed->setFixedWidth(180);
    speed->setValue(Settings::number("ScrollSpeed"));
    connect(speed, &QSlider::valueChanged, pane, [](int percent) { Settings::instance().set("ScrollSpeed", percent); });
    auto* slow = new QLabel(tr("Slow"));
    auto* fast = new QLabel(tr("Fast"));
    auto* row = new QWidget;
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    for (QWidget* w : {static_cast<QWidget*>(slow), static_cast<QWidget*>(speed), static_cast<QWidget*>(fast)})
        h->addWidget(w);
    f->addRow(tr("Scrolling speed:"), row);
    f->addRow(QString(), check("ShowDevelop", tr("Show Develop menu in menu bar")));
    addEngine(f);
    return pane;
}
