// Bookmarks and history, each kept in a JSON file only the user can read.
#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>

struct Bookmark
{
    QString title;
    QUrl url;
    QString folder; // none: a favorite, which the bookmarks bar shows
};

struct Visit
{
    QString title;
    QUrl url;
    QDateTime when;
    int count = 1;
};

class Library : public QObject
{
    Q_OBJECT
  public:
    explicit Library(const QString& folder, QObject* parent = nullptr);
    ~Library() override;
    static Library& instance();
    // Nothing was ever kept in this folder.
    bool isNew() const { return m_new; }

    const QList<Bookmark>& bookmarks() const { return m_bookmarks; }
    bool isBookmarked(const QUrl& url) const;
    void addBookmark(const Bookmark& b);
    void renameBookmark(int i, const QString& title);
    void removeBookmark(int i);
    void moveBookmark(int from, int to);
    QStringList folders() const;
    void setFolder(int i, const QString& folder);
    void renameFolder(const QString& from, const QString& to);

    // Newest first.
    const QList<Bookmark>& readingList() const { return m_readingList; }
    void addToReadingList(const Bookmark& b);
    void removeFromReadingList(int i);

    // The site whose name begins with what's typed, for finishing it.
    QString finishSite(const QString& typed) const;

    // Newest first, each address once.
    const QList<Visit>& history() const { return m_history; }
    void addVisit(const QUrl& url, const QString& title);
    void retitleVisit(const QUrl& url, const QString& title);
    void clearHistory();
    void forgetOlderThan(int days);
    // The pages visited most, one for each site.
    QList<Bookmark> topSites(int limit, const QStringList& hiddenHosts) const;

    // Bookmarks, then visited pages, that contain every word typed.
    QList<Bookmark> suggestions(
        const QString& text, int limit, bool fromBookmarks = true, bool fromHistory = true) const;

    void flush();

  signals:
    void bookmarksChanged();
    void readingListChanged();
    void historyChanged();

  private:
    void load();
    void saveBookmarks();
    void saveHistory();
    void saveReadingList();

    QString m_folder;
    bool m_new = false;
    QList<Bookmark> m_bookmarks;
    QList<Bookmark> m_readingList;
    QList<Visit> m_history;
    QTimer m_historyTimer;
};
