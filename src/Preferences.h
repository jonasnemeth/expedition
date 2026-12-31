// The preferences: panes under a row of icons, as the originals have them.
#pragma once

#include "AquaWindow.h"

#include <QList>
#include <QUrl>

namespace Aqua
{
class ToolItem;
}
class QFormLayout;
class QStackedWidget;
class WebEngine;

class Preferences : public Aqua::Panel
{
    Q_OBJECT
  public:
    // `page` is what "Set to Current Page" takes.
    static void open(WebEngine* engine, const QUrl& page);

  private:
    explicit Preferences(WebEngine* engine);
    void addPane(const QString& name, const QStringList& icons, int drawing, QWidget* pane);
    void select(int i);
    QWidget* generalPane();
    QWidget* tabsPane();
    QWidget* searchPane();
    QWidget* securityPane();
    QWidget* privacyPane();
    QWidget* websitesPane();
    QWidget* notificationsPane();
    QWidget* extensionsPane();
    QWidget* advancedPane();
    void addEngine(QFormLayout* f);

    WebEngine* m_engine;
    QUrl m_page;
    QList<Aqua::ToolItem*> m_items;
    QStringList m_names;
    QStackedWidget* m_panes;
};
