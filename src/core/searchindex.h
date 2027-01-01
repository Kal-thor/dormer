// SPDX-License-Identifier: GPL-3.0-or-later
// Full-text search over every page in the library: SQLite FTS5, kept in the cache dir and rebuilt from the
// files whenever it's missing or stale. Indexing runs on a worker thread; queries run on the caller's thread.
#pragma once
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSqlDatabase>
#include <QThread>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class SearchWorker;

class SearchIndex : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString rootPath READ rootPath WRITE setRootPath NOTIFY rootPathChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // folders left out of every result (closed notebooks): still indexed, just not shown
    Q_PROPERTY(QStringList excludedPaths READ excludedPaths WRITE setExcludedPaths NOTIFY excludedPathsChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY indexChanged)
    // Bumped every time the index changes, so QML can re-run an open query.
    Q_PROPERTY(int revision READ revision NOTIFY indexChanged)
public:
    explicit SearchIndex(QObject *parent = nullptr);
    ~SearchIndex() override;

    QString rootPath() const { return m_root; }
    void setRootPath(const QString &path);
    bool busy() const { return m_busy; }
    QStringList excludedPaths() const { return m_excluded; }
    void setExcludedPaths(const QStringList &paths);
    int pageCount() const { return m_pageCount; }
    int revision() const { return m_revision; }
    // Override where the database lives (tests). Default: <cache>/search-<hash of root>.sqlite
    void setDatabasePath(const QString &path) { m_dbPathOverride = path; }
    QString databasePath() const;

    // Scans the library and re-indexes pages whose files changed (async).
    Q_INVOKABLE void refresh();
    // A page was saved (and maybe renamed): re-index it right away (async).
    Q_INVOKABLE void pageSaved(const QString &oldPath, const QString &newPath);
    // Blocks until queued indexing work is done (tests).
    void waitForIdle();

    // [{path, title, notebook, section, snippet (rich text), where}] best first. `scope` is a folder path
    // (notebook or section) to search within, or "" for everything.
    Q_INVOKABLE QVariantList search(const QString &query, const QString &scope = QString(), int limit = 50);

    // Plain text of a page file as indexed (title excluded). Public for tests.
    static QString pageText(const QJsonObject &page);
    // Tagged paragraphs of one page (see tags.h)
    static QVariantList pageTags(const QJsonObject &page);
    // Tags summary: tagged paragraphs under `scope` (folder or page file; "" = everything), optionally hiding
    // ticked to-dos. [{path, tag, done, text, objectId, title, notebook, section}] in notebook/section/page order.
    Q_INVOKABLE QVariantList tagged(const QString &scope = QString(), bool openOnly = false);
    static QString ftsQuery(const QString &userQuery);
    // dormer:// links on one page (see Links::outgoing). Public for tests.
    static QVariantList pageLinks(const QJsonObject &page);
    // Linked from: paragraphs that link to this page. [{path, objectId, text, hash, title, notebook, section}]
    Q_INVOKABLE QVariantList backlinks(const QString &pageId);
    // Unlinked mentions: text boxes on other pages that use `title` without linking it. Same fields plus count.
    Q_INVOKABLE QVariantList unlinkedMentions(const QString &pagePath, const QString &title, int limit = 100);

Q_SIGNALS:
    void rootPathChanged();
    void busyChanged();
    void indexChanged();
    void excludedPathsChanged();
    void requestRefresh(const QString &root, const QString &db);
    void requestPage(const QString &root, const QString &db, const QString &oldPath, const QString &newPath);

private:
    void workDone(int pageCount);
    QSqlDatabase readDb() const;
    QString m_root;
    QStringList m_excluded;
    QVariantList visible(const QVariantList &rows) const;
    QString m_dbPathOverride;
    QString m_connection;
    QThread m_thread;
    SearchWorker *m_worker = nullptr;
    int m_pending = 0;
    bool m_busy = false;
    int m_pageCount = 0;
    int m_revision = 0;
};

// Lives on the worker thread.
class SearchWorker : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    ~SearchWorker() override;
    void refresh(const QString &root, const QString &db);
    void page(const QString &root, const QString &db, const QString &oldPath, const QString &newPath);
Q_SIGNALS:
    void done(int pageCount);

private:
    bool open(const QString &db);
    bool indexFile(const QString &root, const QString &path);
    int count();
    QString m_openDb;
    // one connection per worker thread (Qt SQL connections are thread-bound)
    const QString m_connection = QStringLiteral("dormer-search-worker-%1").arg(quintptr(this), 0, 16);
};
