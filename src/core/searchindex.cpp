// SPDX-License-Identifier: GPL-3.0-or-later
#include "searchindex.h"
#include "tags.h"
#include "links.h"
#include "styledtext.h"
#include "storage.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <algorithm>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

using namespace Qt::Literals::StringLiterals;

namespace {
constexpr int SchemaVersion = 3; // 2: tags table, 3: links table
// Markers FTS5's snippet() puts around hits; turned into <b> after HTML-escaping.
const QChar HitOpen(0x02), HitClose(0x03);

bool createSchema(QSqlDatabase &db)
{
    QSqlQuery q(db);
    q.exec(u"PRAGMA journal_mode=WAL"_s);
    q.exec(u"PRAGMA synchronous=NORMAL"_s);
    q.exec(u"PRAGMA user_version"_s);
    const int version = q.next() ? q.value(0).toInt() : 0;
    if (version != SchemaVersion) {
        q.exec(u"DROP TABLE IF EXISTS files"_s);
        q.exec(u"DROP TABLE IF EXISTS pages"_s);
        q.exec(u"DROP TABLE IF EXISTS tags"_s);
        q.exec(u"DROP TABLE IF EXISTS links"_s);
    }
    bool ok = q.exec(u"CREATE TABLE IF NOT EXISTS files (path TEXT PRIMARY KEY, mtime INTEGER, size INTEGER)"_s);
    // title and body are searched; the rest is carried along for display and scoping
    ok &= q.exec(u"CREATE VIRTUAL TABLE IF NOT EXISTS pages USING fts5("
                 "title, body, path UNINDEXED, notebook UNINDEXED, section UNINDEXED, "
                 "tokenize = 'unicode61 remove_diacritics 2', prefix = '2 3')"_s);
    // tagged paragraphs (Tags summary)
    ok &= q.exec(u"CREATE TABLE IF NOT EXISTS tags (path TEXT, tag TEXT, done INTEGER, text TEXT, obj TEXT, ord INTEGER, "
                 "title TEXT, notebook TEXT, section TEXT)"_s);
    q.exec(u"CREATE INDEX IF NOT EXISTS tags_path ON tags(path)"_s);
    // dormer:// links (Linked from panel): one row per paragraph and target
    ok &= q.exec(u"CREATE TABLE IF NOT EXISTS links (path TEXT, target TEXT, kind TEXT, obj TEXT, text TEXT, hash TEXT, "
                 "ord INTEGER, title TEXT, notebook TEXT, section TEXT)"_s);
    q.exec(u"CREATE INDEX IF NOT EXISTS links_path ON links(path)"_s);
    q.exec(u"CREATE INDEX IF NOT EXISTS links_target ON links(target)"_s);
    q.exec(u"PRAGMA user_version = %1"_s.arg(SchemaVersion));
    return ok;
}

// "Title" names from notebook.json / section.json for the folders above a page.
QString nameOf(const QString &dir, const char *file)
{
    const QJsonObject o = Storage::readJson(dir + u'/' + QLatin1String(file));
    const QString n = o.value(u"name"_s).toString();
    return n.isEmpty() ? QFileInfo(dir).fileName() : n;
}

bool isHiddenPath(const QString &root, const QString &path)
{
    const QString rel = QDir(root).relativeFilePath(path);
    for (const QStringView part : QStringView(rel).split(u'/'))
        if (part.startsWith(u'.') || part.startsWith(u'_'))
            return true; // _trash, _assets, .history …
    return false;
}

QString markdownToPlain(QString md)
{
    md = StyledText::stripTags(md);
    static const QRegularExpression link(u"\\[([^\\]]*)\\]\\(([^)]*)\\)"_s);
    static const QRegularExpression lead(u"^\\s*(#{1,6}\\s+|[-*+]\\s+\\[[ xX]\\]\\s+|[-*+]\\s+|\\d+[.)]\\s+|>\\s*)"_s,
                                         QRegularExpression::MultilineOption);
    static const QRegularExpression marks(u"(\\*\\*|__|~~|`|\\\\(?=[\\\\`*_{}\\[\\]()#+\\-.!]))"_s);
    md.replace(link, u"\\1 \\2"_s);
    md.replace(lead, QString());
    md.replace(marks, QString());
    // single * or _ used for emphasis
    static const QRegularExpression em(u"(?<![\\w*])[*_](?=\\S)|(?<=\\S)[*_](?![\\w*])"_s);
    md.replace(em, QString());
    return md;
}
} // namespace

// ---------------- SearchIndex ----------------
SearchIndex::SearchIndex(QObject *parent)
    : QObject(parent)
    , m_connection(u"dormer-search-"_s + QUuid::createUuid().toString(QUuid::Id128))
{
    m_worker = new SearchWorker;
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(this, &SearchIndex::requestRefresh, m_worker, &SearchWorker::refresh);
    connect(this, &SearchIndex::requestPage, m_worker, &SearchWorker::page);
    connect(m_worker, &SearchWorker::done, this, &SearchIndex::workDone);
    m_thread.setObjectName(u"dormer-search"_s);
    m_thread.start(QThread::LowPriority);
}

SearchIndex::~SearchIndex()
{
    m_thread.quit();
    m_thread.wait();
    if (QSqlDatabase::contains(m_connection)) {
        { QSqlDatabase db = QSqlDatabase::database(m_connection, false); db.close(); }
        QSqlDatabase::removeDatabase(m_connection);
    }
}

QString SearchIndex::databasePath() const
{
    if (!m_dbPathOverride.isEmpty())
        return m_dbPathOverride;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(dir);
    const QByteArray h = QCryptographicHash::hash(QDir::cleanPath(m_root).toUtf8(), QCryptographicHash::Sha1).toHex().left(12);
    return dir + u"/search-"_s + QString::fromLatin1(h) + u".sqlite"_s;
}

void SearchIndex::setRootPath(const QString &path)
{
    if (path == m_root)
        return;
    m_root = path;
    if (QSqlDatabase::contains(m_connection)) {
        { QSqlDatabase db = QSqlDatabase::database(m_connection, false); db.close(); }
        QSqlDatabase::removeDatabase(m_connection);
    }
    Q_EMIT rootPathChanged();
    refresh();
}

void SearchIndex::refresh()
{
    if (m_root.isEmpty())
        return;
    ++m_pending;
    if (!m_busy) {
        m_busy = true;
        Q_EMIT busyChanged();
    }
    Q_EMIT requestRefresh(m_root, databasePath());
}

void SearchIndex::pageSaved(const QString &oldPath, const QString &newPath)
{
    if (m_root.isEmpty())
        return;
    ++m_pending;
    Q_EMIT requestPage(m_root, databasePath(), oldPath, newPath);
}

void SearchIndex::workDone(int pageCount)
{
    m_pending = std::max(0, m_pending - 1);
    m_pageCount = pageCount;
    ++m_revision;
    if (m_pending == 0 && m_busy) {
        m_busy = false;
        Q_EMIT busyChanged();
    }
    Q_EMIT indexChanged();
}

void SearchIndex::waitForIdle()
{
    while (m_pending > 0) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
}

QString SearchIndex::ftsQuery(const QString &userQuery)
{
    // Every word must appear; each is a prefix match ("plan" finds "planning"). Quotes keep FTS syntax out.
    QStringList terms;
    static const QRegularExpression split(u"[\\s\"]+"_s);
    for (QString t : userQuery.split(split, Qt::SkipEmptyParts)) {
        t.remove(u'*');
        if (!t.isEmpty())
            terms << u'"' + t + u"\"*"_s;
    }
    return terms.join(u' ');
}

QVariantList SearchIndex::search(const QString &query, const QString &scope, int limit)
{
    QVariantList out;
    const QString fts = ftsQuery(query);
    if (fts.isEmpty() || m_root.isEmpty())
        return out;
    QSqlDatabase db = QSqlDatabase::contains(m_connection) ? QSqlDatabase::database(m_connection)
                                                          : QSqlDatabase::addDatabase(u"QSQLITE"_s, m_connection);
    if (!db.isOpen()) {
        db.setDatabaseName(databasePath());
        db.setConnectOptions(u"QSQLITE_OPEN_READONLY"_s);
        if (!QFile::exists(databasePath()) || !db.open())
            return out;
    }
    QSqlQuery q(db);
    // title hits weigh 4× body hits
    q.prepare(u"SELECT path, title, notebook, section, snippet(pages, 1, char(2), char(3), '…', 14), "
              "highlight(pages, 0, char(2), char(3)) FROM pages WHERE pages MATCH ? "
              "AND (ifnull(?, '') = '' OR substr(path, 1, length(?) + 1) = ? || '/') "
              "ORDER BY bm25(pages, 4.0, 1.0) LIMIT ?"_s);
    const QString cleanScope = scope.isEmpty() ? QString() : QDir::cleanPath(scope);
    // positional: Qt's named placeholders treat ":scope" as a prefix of ":scope2"
    q.addBindValue(fts);
    q.addBindValue(cleanScope);
    q.addBindValue(cleanScope);
    q.addBindValue(cleanScope);
    q.addBindValue(limit);
    if (!q.exec()) {
        qWarning() << "search failed:" << q.lastError().text();
        return out;
    }
    const auto rich = [](QString s) {
        s = s.toHtmlEscaped();
        s.replace(HitOpen, u"<b>"_s);
        s.replace(HitClose, u"</b>"_s);
        return s.simplified();
    };
    while (q.next()) {
        const QString snippet = q.value(4).toString();
        out << QVariantMap{
            {u"path"_s, q.value(0).toString()},
            {u"title"_s, q.value(1).toString()},
            {u"titleRich"_s, rich(q.value(5).toString())},
            {u"notebook"_s, q.value(2).toString()},
            {u"section"_s, q.value(3).toString()},
            {u"snippet"_s, snippet.contains(HitOpen) ? rich(snippet) : QString()},
        };
    }
    return visible(out);
}

void SearchIndex::setExcludedPaths(const QStringList &paths)
{
    QStringList clean;
    for (const QString &p : paths)
        if (!p.isEmpty())
            clean << QDir::cleanPath(p);
    if (clean == m_excluded)
        return;
    m_excluded = clean;
    Q_EMIT excludedPathsChanged();
    Q_EMIT indexChanged(); // lists showing results refresh
}

QVariantList SearchIndex::visible(const QVariantList &rows) const
{
    if (m_excluded.isEmpty())
        return rows;
    QVariantList out;
    for (const QVariant &r : rows) {
        const QString path = r.toMap().value(u"path"_s).toString();
        const bool hidden = std::any_of(m_excluded.cbegin(), m_excluded.cend(),
                                        [&](const QString &e) { return path.startsWith(e + u'/'); });
        if (!hidden)
            out << r;
    }
    return out;
}

QSqlDatabase SearchIndex::readDb() const
{
    QSqlDatabase db = QSqlDatabase::contains(m_connection) ? QSqlDatabase::database(m_connection)
                                                          : QSqlDatabase::addDatabase(u"QSQLITE"_s, m_connection);
    if (!db.isOpen() && !m_root.isEmpty()) {
        db.setDatabaseName(databasePath());
        db.setConnectOptions(u"QSQLITE_OPEN_READONLY"_s);
        if (QFile::exists(databasePath()))
            db.open();
    }
    return db;
}

QVariantList SearchIndex::pageLinks(const QJsonObject &page)
{
    static const QRegularExpression linkText(u"\\[([^\\]]*)\\]\\([^)]*\\)"_s);
    return Links::outgoing(page, [](QString line) { return markdownToPlain(line.replace(linkText, u"\\1"_s)); });
}

QVariantList SearchIndex::backlinks(const QString &pageId)
{
    QVariantList out;
    QSqlDatabase db = readDb();
    if (pageId.isEmpty() || !db.isOpen())
        return out;
    QSqlQuery q(db);
    q.prepare(u"SELECT path, obj, text, hash, title, notebook, section FROM links WHERE target = ? "
              "ORDER BY notebook, section, title, path, ord"_s);
    q.addBindValue(pageId.toUpper());
    if (!q.exec()) {
        qWarning() << "backlinks query failed:" << q.lastError().text();
        return out;
    }
    while (q.next())
        out << QVariantMap{{u"path"_s, q.value(0)}, {u"objectId"_s, q.value(1)}, {u"text"_s, q.value(2)},
                           {u"hash"_s, q.value(3)}, {u"title"_s, q.value(4)}, {u"notebook"_s, q.value(5)},
                           {u"section"_s, q.value(6)}};
    return visible(out);
}

QVariantList SearchIndex::unlinkedMentions(const QString &pagePath, const QString &title, int limit)
{
    QVariantList out;
    const QString t = title.simplified();
    QSqlDatabase db = readDb();
    if (t.size() < 3 || !db.isOpen())
        return out;
    // FTS narrows it to pages with all the words; the files themselves decide (whole phrase, not already a link)
    QStringList words;
    static const QRegularExpression nonWord(u"[^\\w]+"_s, QRegularExpression::UseUnicodePropertiesOption);
    for (const QString &w : t.split(nonWord, Qt::SkipEmptyParts))
        words << u'"' + w + u'"';
    if (words.isEmpty())
        return out;
    QSqlQuery q(db);
    q.prepare(u"SELECT path, title, notebook, section FROM pages WHERE pages MATCH ? ORDER BY notebook, section, title LIMIT 400"_s);
    q.addBindValue(QString(u"body : ("_s + words.join(u' ') + u')'));
    if (!q.exec()) {
        qWarning() << "mentions query failed:" << q.lastError().text();
        return out;
    }
    const QString self = QDir::cleanPath(pagePath);
    while (q.next() && out.size() < limit) {
        const QString path = q.value(0).toString();
        if (QDir::cleanPath(path) == self)
            continue;
        const QJsonObject page = Storage::readJson(path);
        for (const QJsonValue &v : page.value(u"objects"_s).toArray()) {
            const QJsonObject o = v.toObject();
            if (o.value(u"type"_s).toString() != u"text"_s)
                continue;
            const QString md = o.value(u"md"_s).toString();
            const auto spans = Links::mentions(md, t);
            if (spans.isEmpty())
                continue;
            // the line holding the first mention, as plain text
            const int s = spans.first().first;
            const int a = md.lastIndexOf(u'\n', s - 1) + 1;
            const int e = md.indexOf(u'\n', s);
            const QString text = markdownToPlain(md.mid(a, e < 0 ? -1 : e - a)).simplified();
            out << QVariantMap{{u"path"_s, path}, {u"objectId"_s, o.value(u"id"_s).toString()}, {u"text"_s, text},
                               {u"hash"_s, Links::hashOf(text)}, {u"count"_s, int(spans.size())},
                               {u"title"_s, q.value(1)}, {u"notebook"_s, q.value(2)}, {u"section"_s, q.value(3)}};
        }
    }
    return visible(out);
}

QVariantList SearchIndex::pageTags(const QJsonObject &page)
{
    return Tags::extract(page, [](const QString &md) { return markdownToPlain(md); });
}

QVariantList SearchIndex::tagged(const QString &scope, bool openOnly)
{
    QVariantList out;
    QSqlDatabase db = readDb();
    if (m_root.isEmpty() || !db.isOpen())
        return out;
    QSqlQuery q(db);
    const QString cleanScope = scope.isEmpty() ? QString() : QDir::cleanPath(scope);
    // scope: a folder (notebook/group/section) or one page file
    q.prepare(u"SELECT path, tag, done, text, obj, title, notebook, section FROM tags "
              "WHERE (ifnull(?, '') = '' OR path = ? OR substr(path, 1, length(?) + 1) = ? || '/') "
              "AND (? = 0 OR tag != 'todo' OR done = 0) ORDER BY notebook, section, path, ord"_s);
    q.addBindValue(cleanScope);
    q.addBindValue(cleanScope);
    q.addBindValue(cleanScope);
    q.addBindValue(cleanScope);
    q.addBindValue(openOnly ? 1 : 0);
    if (!q.exec()) {
        qWarning() << "tags query failed:" << q.lastError().text();
        return out;
    }
    while (q.next())
        out << QVariantMap{{u"path"_s, q.value(0)}, {u"tag"_s, q.value(1)}, {u"done"_s, q.value(2).toInt() != 0},
                           {u"text"_s, q.value(3)}, {u"objectId"_s, q.value(4)}, {u"title"_s, q.value(5)},
                           {u"notebook"_s, q.value(6)}, {u"section"_s, q.value(7)}};
    return visible(out);
}

QString SearchIndex::pageText(const QJsonObject &page)
{
    QStringList parts;
    for (const QJsonValue &v : page.value(u"objects"_s).toArray()) {
        const QJsonObject o = v.toObject();
        const QString type = o.value(u"type"_s).toString();
        if (type == u"text"_s) {
            parts << markdownToPlain(o.value(u"md"_s).toString());
        } else if (type == u"table"_s) {
            for (const QJsonValue &row : o.value(u"rows"_s).toArray()) {
                QStringList cells;
                for (const QJsonValue &c : row.toArray())
                    cells << c.toString();
                parts << cells.join(u"  ·  "_s);
            }
        }
        // images: OCR text goes here later (stretch goal)
        const QString alt = o.value(u"ocr"_s).toString();
        if (!alt.isEmpty())
            parts << alt;
    }
    return parts.join(u"\n"_s);
}

// ---------------- SearchWorker ----------------
SearchWorker::~SearchWorker()
{
    if (QSqlDatabase::contains(m_connection)) {
        { QSqlDatabase db = QSqlDatabase::database(m_connection, false); db.close(); }
        QSqlDatabase::removeDatabase(m_connection);
    }
}

bool SearchWorker::open(const QString &dbPath)
{
    QSqlDatabase db = QSqlDatabase::contains(m_connection) ? QSqlDatabase::database(m_connection, false)
                                                               : QSqlDatabase::addDatabase(u"QSQLITE"_s, m_connection);
    if (db.isOpen() && m_openDb == dbPath)
        return true;
    db.close();
    db.setDatabaseName(dbPath);
    if (!db.open()) {
        qWarning() << "search index: cannot open" << dbPath << db.lastError().text();
        return false;
    }
    m_openDb = dbPath;
    if (!createSchema(db)) {
        // a damaged cache is just thrown away and rebuilt
        db.close();
        QFile::remove(dbPath);
        if (!db.open() || !createSchema(db))
            return false;
    }
    return true;
}

int SearchWorker::count()
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    return q.exec(u"SELECT count(*) FROM files"_s) && q.next() ? q.value(0).toInt() : 0;
}

bool SearchWorker::indexFile(const QString &root, const QString &path)
{
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    q.prepare(u"DELETE FROM pages WHERE path = ?"_s);
    q.addBindValue(path);
    q.exec();
    q.prepare(u"DELETE FROM tags WHERE path = ?"_s);
    q.addBindValue(path);
    q.exec();
    q.prepare(u"DELETE FROM links WHERE path = ?"_s);
    q.addBindValue(path);
    q.exec();
    const QFileInfo fi(path);
    if (!fi.exists() || isHiddenPath(root, path)) {
        q.prepare(u"DELETE FROM files WHERE path = ?"_s);
        q.addBindValue(path);
        q.exec();
        return false;
    }
    const QJsonObject page = Storage::readJson(path);
    const QString sectionDir = fi.absolutePath();
    const QString notebookDir = Storage::notebookRootFor(path);
    q.prepare(u"INSERT INTO pages (title, body, path, notebook, section) VALUES (?, ?, ?, ?, ?)"_s);
    q.addBindValue(page.value(u"title"_s).toString());
    q.addBindValue(SearchIndex::pageText(page));
    q.addBindValue(path);
    const QString notebookName = nameOf(notebookDir, Storage::NotebookFile);
    const QString sectionName = nameOf(sectionDir, Storage::SectionFile);
    q.addBindValue(notebookName);
    q.addBindValue(sectionName);
    q.exec();
    for (const QVariant &v : SearchIndex::pageTags(page)) {
        const QVariantMap t = v.toMap();
        q.prepare(u"INSERT INTO tags (path, tag, done, text, obj, ord, title, notebook, section) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"_s);
        q.addBindValue(path);
        q.addBindValue(t.value(u"tag"_s));
        q.addBindValue(t.value(u"done"_s).toBool() ? 1 : 0);
        q.addBindValue(t.value(u"text"_s));
        q.addBindValue(t.value(u"objectId"_s));
        q.addBindValue(t.value(u"order"_s));
        q.addBindValue(page.value(u"title"_s).toString());
        q.addBindValue(notebookName);
        q.addBindValue(sectionName);
        q.exec();
    }
    for (const QVariant &v : SearchIndex::pageLinks(page)) {
        const QVariantMap l = v.toMap();
        q.prepare(u"INSERT INTO links (path, target, kind, obj, text, hash, ord, title, notebook, section) "
                  "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"_s);
        q.addBindValue(path);
        q.addBindValue(l.value(u"target"_s));
        q.addBindValue(l.value(u"kind"_s));
        q.addBindValue(l.value(u"objectId"_s));
        q.addBindValue(l.value(u"text"_s));
        q.addBindValue(l.value(u"hash"_s));
        q.addBindValue(l.value(u"order"_s));
        q.addBindValue(page.value(u"title"_s).toString());
        q.addBindValue(notebookName);
        q.addBindValue(sectionName);
        q.exec();
    }
    q.prepare(u"INSERT OR REPLACE INTO files (path, mtime, size) VALUES (?, ?, ?)"_s);
    q.addBindValue(path);
    q.addBindValue(fi.lastModified().toMSecsSinceEpoch());
    q.addBindValue(fi.size());
    q.exec();
    return true;
}

void SearchWorker::refresh(const QString &root, const QString &dbPath)
{
    if (!open(dbPath)) {
        Q_EMIT done(0);
        return;
    }
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QHash<QString, QPair<qint64, qint64>> known;
    {
        QSqlQuery q(db);
        q.exec(u"SELECT path, mtime, size FROM files"_s);
        while (q.next())
            known.insert(q.value(0).toString(), {q.value(1).toLongLong(), q.value(2).toLongLong()});
    }
    db.transaction();
    QDirIterator it(root, {u"*"_s + QLatin1String(Storage::PageSuffix)}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = QDir::cleanPath(it.next());
        if (isHiddenPath(root, path))
            continue;
        const QFileInfo fi = it.fileInfo();
        const auto was = known.take(path);
        if (was.first == fi.lastModified().toMSecsSinceEpoch() && was.second == fi.size())
            continue;
        indexFile(root, path);
    }
    // whatever is left no longer exists (or moved to the trash)
    for (auto i = known.cbegin(); i != known.cend(); ++i)
        indexFile(root, i.key());
    db.commit();
    Q_EMIT done(count());
}

void SearchWorker::page(const QString &root, const QString &dbPath, const QString &oldPath, const QString &newPath)
{
    if (!open(dbPath)) {
        Q_EMIT done(0);
        return;
    }
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    if (!oldPath.isEmpty() && oldPath != newPath)
        indexFile(root, QDir::cleanPath(oldPath)); // gone: removes it
    indexFile(root, QDir::cleanPath(newPath));
    db.commit();
    Q_EMIT done(count());
}
