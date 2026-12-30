#include "FolderMenu.h"

#include "Icons.h"
#include "Library.h"

#include <QCoreApplication>
#include <QGuiApplication>

static constexpr int longestTitle = 60;

void FolderMenu::fill(QMenu& menu, const QString& folder, const Open& open)
{
    QList<QUrl> urls;
    for (const Bookmark& b : Library::instance().bookmarks())
    {
        if (b.folder != folder)
            continue;
        urls << b.url;
        QString title = b.title.size() > longestTitle ? b.title.left(longestTitle) + QStringLiteral("…") : b.title;
        QAction* item = menu.addAction(Icons::small(b.url), title.replace(QLatin1Char('&'), QStringLiteral("&&")),
            &menu, [open, url = b.url] { open(url, QGuiApplication::keyboardModifiers() & Qt::ControlModifier); });
        item->setIconVisibleInMenu(true);
    }
    menu.addSeparator();
    menu.addAction(QCoreApplication::translate("FolderMenu", "Open in Tabs"), &menu, [open, urls] {
        for (const QUrl& url : urls)
            open(url, true);
    });
}
