// What the browser needs from an engine. Everything else in here talks to these
// three classes only; WebKitBackend and QtWebBackend are the engines.
#pragma once

#include <QIcon>
#include <QImage>
#include <QObject>
#include <QString>
#include <QUrl>
#include <functional>

class QPrinter;
class QWidget;

class Download : public QObject
{
    Q_OBJECT
  public:
    enum State
    {
        Running,
        Finished,
        Cancelled,
        Failed
    };
    using QObject::QObject;
    virtual QString path() const = 0;
    virtual QUrl url() const = 0;
    virtual qint64 received() const = 0;
    virtual qint64 total() const = 0; // -1 when the site doesn't say
    virtual State state() const = 0;
    virtual QString error() const = 0;
    virtual void cancel() = 0;

  signals:
    void changed();
};

class WebTab : public QObject
{
    Q_OBJECT
  public:
    enum Edit
    {
        Undo,
        Redo,
        Cut,
        Copy,
        Paste,
        SelectAll
    };
    using QObject::QObject;

    virtual QWidget* widget() = 0;
    virtual void load(const QUrl& url) = 0;
    virtual void back() = 0;
    virtual void forward() = 0;
    virtual void reload(bool fromScratch) = 0;
    // This once with everything the blocker would keep out.
    virtual void reloadUnblocked() { reload(false); }
    virtual void stop() = 0;
    virtual bool canGoBack() const = 0;
    virtual bool canGoForward() const = 0;
    virtual QUrl url() const = 0;
    virtual QString title() const = 0;
    virtual QIcon icon() const = 0;
    virtual bool loading() const = 0;
    // A page of the browser's own is there instead of the website.
    virtual bool showsNotice() const { return false; }
    // The website is shown although its certificate was refused.
    virtual bool isUnproven() const { return false; }
    // The page's article by itself (Reader).
    virtual void findArticle(const std::function<void(bool any)>& then) { then(false); }
    virtual void setReader(bool) {}
    virtual bool showsReader() const { return false; }
    virtual int progress() const = 0;
    virtual bool isPrivate() const = 0;
    virtual void edit(Edit what) = 0;
    virtual void find(const QString& text, bool backwards) = 0;
    virtual void setZoom(double factor) = 0;
    virtual double zoom() const = 0;
    virtual void viewSource() = 0;
    virtual void leaveFullScreen() = 0;
    // Prints on its own time; the printer belongs to the tab from here on.
    virtual void print(QPrinter* printer) = 0;
    virtual void savePdf(const QString& path) = 0;
    // What the page looks like right now, for its thumbnail.
    virtual QImage picture() = 0;
    // Another page comes to the front: the last chance for a picture of this one.
    virtual void aboutToHide() {}
    // Asks the page for the large icon it offers; `then` gets its address, if any.
    virtual void findLargeIcon(const std::function<void(const QUrl&)>& then) = 0;

  signals:
    void urlChanged();
    void titleChanged();
    void iconChanged();
    void loadingChanged();
    void progressChanged();
    void linkHovered(const QString& address);
    void found(bool any);
    void fullScreenRequested(bool on);
    void closeRequested();
    void printRequested();
    // The page opened another one. Whoever takes it puts it on screen.
    void tabOpened(WebTab* tab, bool behind, bool ownWindow);
};

class WebEngine : public QObject
{
    Q_OBJECT
  public:
    using QObject::QObject;
    // WebKit if it's built in. EXPEDITION_ENGINE=chromium asks for the other one.
    static WebEngine* create(QObject* parent);
    // Where a download called NAME goes: the folder from the preferences, under
    // a name nothing has there yet.
    static QString downloadPath(const QString& name);

    // The engines there are, by the names they have in the settings.
    struct Choice
    {
        QString id, label;
    };
    static QList<Choice> choices();
    static QString chosen(); // the one that create() makes
    // Before the application is there: what an engine has to find in place.
    static void prepare();

    virtual QString name() const = 0;
    virtual WebTab* createTab(bool isPrivate, QObject* parent) = 0;
    virtual void clearWebsiteData() = 0;
    // Whether it can keep ads and trackers out (Blocker).
    virtual bool canBlock() const { return false; }
    // Whether pages are kept apart from the user's files.
    virtual bool locksAway() const { return true; }
    static int prepareFilters(const QStringList& arguments);
    // Takes over what changed in the preferences, for pages already open as well.
    virtual void applySettings() = 0;

  signals:
    void downloadStarted(Download* download);
};

// Where a page names its large icon. Runs in the page.
inline constexpr char largeIconScript[] =
    "(()=>{const "
    "l=[...document.querySelectorAll('link[rel~=\"apple-touch-icon\"],link[rel~=\"apple-touch-icon-precomposed\"]')];"
    "l.sort((a,b)=>(parseInt(b.sizes)||0)-(parseInt(a.sizes)||0));return l.length?l[0].href:''})()";
