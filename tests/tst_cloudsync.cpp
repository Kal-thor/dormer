// SPDX-License-Identifier: GPL-3.0-or-later
// Built-in sync engine (M10): two library folders stand in for two devices, sharing one remote. The remote is a
// plain folder (full listings, content-hash versions) or an in-memory store with a change feed like Google Drive's
// changes.list / Graph's delta (ids, revision counters, cursors).
#include "cloudsync.h"
#include "library.h"
#include "storage.h"
#include "syncmerge.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

using namespace Qt::StringLiterals;
using namespace CloudSync;

namespace {
// Google-Drive-like remote: stable ids, revision numbers, a change feed with a cursor.
class MemoryBackend : public RemoteBackend
{
public:
    struct File {
        QByteArray data;
        QString id;
        int rev = 0;
    };
    QHash<QString, File> files;
    QList<QPair<int, QString>> log; // (seq, path)
    int seq = 0, nextId = 1, downloads = 0, failDownloads = 0;
    bool md5 = true;
    bool noCompareAndSwap = false; // like Drive: an update can't be made conditional
    QSet<QString> hiddenFromListing;   // like Drive's lagging listing: exists, but full listings leave it out
    bool confirmGone(const RemoteEntry &known, QString *) override { return !files.contains(known.path); }
    int lagFetches = 0;            // like Drive's change feed: the next fetches don't see changes yet
    QHash<QString, QList<QPair<int, QByteArray>>> history; // path → (rev, data)
    QList<QPair<QString, QByteArray>> strays;             // handed out once by takeStrayVersions()
    QList<QPair<QString, QByteArray>> takeStrayVersions() override { return std::exchange(strays, {}); }
    // another device deleting and re-creating the file: same path, new id
    void recreate(const QString &path, const QByteArray &data)
    {
        File f;
        f.id = u"id%1"_s.arg(nextId++);
        f.data = data;
        f.rev = ++seq;
        files.insert(path, f);
        log.append({seq, path});
    }
    std::function<void(const QString &)> onDownload;

    QString name() const override { return u"memory"_s; }
    RemoteEntry entry(const QString &path) const
    {
        RemoteEntry e;
        e.path = path;
        const auto it = files.constFind(path);
        if (it == files.cend()) {
            e.deleted = true;
            return e;
        }
        e.id = it->id;
        e.version = QString::number(it->rev);
        if (md5)
            e.md5 = md5Hex(it->data);
        e.size = it->data.size();
        return e;
    }
    bool fetch(const QString &cursor, QList<RemoteEntry> *out, QString *newCursor, bool *full, QString *) override
    {
        out->clear();
        if (lagFetches > 0 && !cursor.isEmpty()) {
            --lagFetches;
            *newCursor = cursor;
            *full = false;
            return true;
        }
        if (cursor.isEmpty()) {
            for (auto it = files.cbegin(); it != files.cend(); ++it)
                if (!hiddenFromListing.contains(it.key()))
                    out->append(entry(it.key()));
            *full = true;
        } else {
            QSet<QString> seen;
            for (const auto &[s, path] : std::as_const(log))
                if (s > cursor.toInt() && !seen.contains(path)) {
                    seen.insert(path);
                    out->append(entry(path));
                }
            *full = false;
        }
        *newCursor = QString::number(seq);
        return true;
    }
    bool download(const RemoteEntry &e, QByteArray *data, QString *error) override
    {
        if (failDownloads > 0) {
            --failDownloads;
            *error = u"network down"_s;
            return false;
        }
        ++downloads;
        if (onDownload)
            onDownload(e.path);
        if (!files.contains(e.path))
            return false;
        *data = files.value(e.path).data;
        return true;
    }
    Put upload(const QString &path, const QByteArray &data, const RemoteEntry &known, RemoteEntry *result, QString *) override
    {
        const bool exists = files.contains(path);
        const bool stale = !noCompareAndSwap && exists && !known.id.isEmpty() && QString::number(files[path].rev) != known.version;
        if (known.id.isEmpty() ? exists : (!exists || files[path].id != known.id || stale))
            return Put::Conflict;
        File &f = files[path];
        if (f.id.isEmpty())
            f.id = u"id%1"_s.arg(nextId++);
        f.data = data;
        f.rev = ++seq;
        log.append({seq, path});
        history[path].append({f.rev, data});
        *result = entry(path);
        return Put::Ok;
    }
    Put remove(const RemoteEntry &known, QString *) override
    {
        if (!files.contains(known.path))
            return Put::Ok;
        if (QString::number(files[known.path].rev) != known.version)
            return Put::Conflict;
        files.remove(known.path);
        log.append({++seq, known.path});
        return Put::Ok;
    }
    bool replacedOther(const RemoteEntry &known, const RemoteEntry &mine, QByteArray *theirs, QString *) override
    {
        const auto &h = history.value(mine.path);
        for (int i = 1; i < h.size(); ++i)
            if (QString::number(h.at(i).first) == mine.version && QString::number(h.at(i - 1).first) != known.version) {
                *theirs = h.at(i - 1).second;
                return true;
            }
        return false;
    }
    // another client changing the remote directly
    void put(const QString &path, const QByteArray &data)
    {
        RemoteEntry r;
        upload(path, data, files.contains(path) ? entry(path) : RemoteEntry{}, &r, nullptr);
    }
};

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

void writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(bytes);
}

// relative path → sha1 of every synced file
QMap<QString, QString> tree(const QString &root)
{
    QMap<QString, QString> out;
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString abs = it.next();
        const QString rel = QDir(root).relativeFilePath(abs);
        if (!Engine::excluded(rel))
            out.insert(rel, sha1Hex(readAll(abs)));
    }
    return out;
}

void setText(const QString &pagePath, const QString &text)
{
    QJsonObject page = Storage::readJson(pagePath);
    page.insert(u"objects"_s, QJsonArray{QJsonObject{{u"id"_s, u"01JBOX00000000000000000000"_s}, {u"type"_s, u"text"_s},
                                                     {u"md"_s, text}, {u"x"_s, 10}, {u"y"_s, 130}, {u"w"_s, 300}, {u"z"_s, 1}}});
    QVERIFY(Storage::writeJson(pagePath, page));
}

QString textOf(const QString &pagePath)
{
    return Storage::readJson(pagePath).value(u"objects"_s).toArray().at(0).toObject().value(u"md"_s).toString();
}

// One device: a library folder, its manifest and stash, synced against a shared remote.
struct Device {
    QTemporaryDir lib, cache;
    QString manifest() const { return cache.path() + u"/manifest.json"_s; }
    QString stash() const { return cache.path() + u"/stash"_s; }
    Report sync(RemoteBackend *remote, const QString &tag = u"DEVICEX"_s)
    {
        Engine e(lib.path(), remote, manifest());
        e.setStashDir(stash());
        e.setDeviceTag(tag);
        return e.run();
    }
    QString path(const QString &rel) const { return lib.path() + u'/' + rel; }
};

// A small library: notebook › section › two pages; returns the first page's path relative to the root.
QString makeLibrary(const QString &root)
{
    Library lib;
    lib.setRootPath(root);
    const QModelIndex sec = lib.createSection(lib.createNotebook(u"Personal"_s), u"Ideas"_s);
    const QString page = lib.pathAt(lib.createPage(sec, u"Plan"_s));
    lib.createPage(sec, u"Shopping"_s);
    setText(page, u"first draft"_s);
    return QDir(root).relativeFilePath(page);
}

QString conflictCopyIn(const QString &dir)
{
    for (const QString &n : QDir(dir).entryList(QDir::Files))
        if (n.contains(u".sync-conflict-"_s))
            return dir + u'/' + n;
    return {};
}
} // namespace

class TestCloudSync : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_remoteDir;
    std::unique_ptr<RemoteBackend> makeRemote(const QString &kind)
    {
        if (kind == u"folder"_s) {
            m_remoteDir = std::make_unique<QTemporaryDir>();
            return std::make_unique<FolderBackend>(m_remoteDir->path());
        }
        return std::make_unique<MemoryBackend>();
    }

private Q_SLOTS:
    void excludedNames()
    {
        QVERIFY(Engine::excluded(u"NB/S/Plan~ab.page.sync-conflict-20261225-101500-DORMERS.json"_s));
        QVERIFY(Engine::excluded(u"NB/S/section (conflicted copy 2026-12-12 101500).json"_s));
        QVERIFY(Engine::excluded(u"NB/S/Plan~ab.page.json.Ab12Cd"_s)); // QSaveFile temp
        QVERIFY(Engine::excluded(u"NB/_assets/0123456789abcdef0123.png.x1Y2z3"_s));
        QVERIFY(Engine::excluded(u".import-x7/NB/notebook.json"_s));
        QVERIFY(Engine::excluded(u"NB/.DS_Store"_s));
        QVERIFY(Engine::excluded(u".stfolder"_s));
        QVERIFY(!Engine::excluded(u"NB/S/Plan~ab.page.json"_s));
        QVERIFY(!Engine::excluded(u"NB/S/Plan~ab.ink.jsonl"_s));
        QVERIFY(!Engine::excluded(u"NB/.history/01JPAGE/20261212T101500Z.json"_s));
        QVERIFY(!Engine::excluded(u"NB/_assets/0123456789abcdef0123.png"_s));
        QVERIFY(!Engine::excluded(u"library.json"_s));
        // our own conflict names are recognised by Library's conflict handling
        QString orig;
        QVERIFY(SyncMerge::parseConflictName(Engine::conflictName(u"Plan~ab.page.json"_s, u"DORMERS"_s), &orig));
        QCOMPARE(orig, u"Plan~ab.page.json"_s);
        QVERIFY(SyncMerge::parseConflictName(Engine::conflictName(u"section.json"_s, u"A1B2C3D"_s), &orig));
        QCOMPARE(orig, u"section.json"_s);
    }

    void roundTrip_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::newRow("folder") << u"folder"_s;
        QTest::newRow("memory") << u"memory"_s;
    }
    void roundTrip()
    {
        QFETCH(QString, kind);
        auto remote = makeRemote(kind);
        Device a, b;
        const QString page = makeLibrary(a.lib.path());
        const int count = int(tree(a.lib.path()).size());
        QVERIFY(count >= 5); // library.json, notebook.json, section.json, two pages

        Report r = a.sync(remote.get());
        QVERIFY2(r.ok(), qPrintable(r.errors.join(u'\n')));
        QCOMPARE(r.uploaded, count);
        QCOMPARE(a.sync(remote.get()).changes(), 0); // nothing new: a no-op

        r = b.sync(remote.get());
        QVERIFY(r.ok());
        QCOMPARE(r.downloaded, count);
        QCOMPARE(tree(b.lib.path()), tree(a.lib.path()));
        QCOMPARE(b.sync(remote.get()).changes(), 0);

        // an edit travels A → B
        setText(a.path(page), u"second draft"_s);
        QCOMPARE(a.sync(remote.get()).uploaded, 1);
        r = b.sync(remote.get());
        QCOMPARE(r.downloaded, 1);
        QCOMPARE(textOf(b.path(page)), u"second draft"_s);

        // a rename (new name, old one gone) travels B → A
        const QString renamed = QFileInfo(page).path() + u"/Plan renamed~x.page.json"_s;
        QVERIFY(QFile::rename(b.path(page), b.path(renamed)));
        r = b.sync(remote.get());
        QCOMPARE(r.uploaded, 1);
        QCOMPARE(r.deletedRemote, 1);
        r = a.sync(remote.get());
        QCOMPARE(r.downloaded, 1);
        QCOMPARE(r.deletedLocal, 1);
        QVERIFY(!QFile::exists(a.path(page)));
        QCOMPARE(textOf(a.path(renamed)), u"second draft"_s);
        // the local deletion was stashed, not lost
        QVERIFY(QFile::exists(a.stash() + u'/' + page));

        // ink and assets are files like any other
        writeFile(a.path(QFileInfo(renamed).path() + u"/Plan renamed~x.ink.jsonl"_s), R"({"id":"s1","pts":[1,1,1,0]})" "\n");
        writeFile(a.path(u"Personal/_assets/0123456789abcdef0123.png"_s), QByteArray(5000, 'p'));
        QCOMPARE(a.sync(remote.get()).uploaded, 2);
        QCOMPARE(b.sync(remote.get()).downloaded, 2);
        QCOMPARE(tree(b.lib.path()), tree(a.lib.path()));
    }

    void bothEditedMakesConflictCopy_data() { roundTrip_data(); }
    void bothEditedMakesConflictCopy()
    {
        QFETCH(QString, kind);
        auto remote = makeRemote(kind);
        Device a, b;
        const QString page = makeLibrary(a.lib.path());
        QVERIFY(a.sync(remote.get()).ok());
        QVERIFY(b.sync(remote.get()).ok());

        setText(a.path(page), u"from A"_s);
        setText(b.path(page), u"from B"_s);
        const QString ink = Storage::inkPathFor(page);
        writeFile(a.path(ink), R"({"id":"sa","tool":"pen","pts":[1,1,1,0,2,2,1,5]})" "\n");
        writeFile(b.path(ink), R"({"id":"sb","tool":"pen","pts":[3,3,1,0,4,4,1,5]})" "\n");
        QCOMPARE(a.sync(remote.get()).uploaded, 2);

        Report r = b.sync(remote.get(), u"DEVICEB"_s);
        QVERIFY2(r.ok(), qPrintable(r.errors.join(u'\n')));
        QCOMPARE(r.conflicts, 2);
        // B keeps its own text; A's version is next to it as a conflict copy, and the remote now has B's
        QCOMPARE(textOf(b.path(page)), u"from B"_s);
        const QString secDir = QFileInfo(b.path(page)).path();
        QStringList copies;
        for (const QString &n : QDir(secDir).entryList(QDir::Files))
            if (n.contains(u".sync-conflict-"_s) && n.contains(u"DEVICEB"_s))
                copies << n;
        QCOMPARE(copies.size(), 2);

        // Library on B handles them as it does Syncthing's: ink merged, the page copy kept as a version to merge
        Library lib;
        lib.setRootPath(b.lib.path());
        lib.rescan();
        QVERIFY(conflictCopyIn(secDir).isEmpty());
        QCOMPARE(lib.conflicts().size(), 1);
        QCOMPARE(SyncMerge::parseInk(readAll(b.path(ink))).size(), 2);

        // the merged ink (and the conflict version in .history) go up; A gets them
        r = b.sync(remote.get());
        QVERIFY(r.ok());
        QVERIFY(r.uploaded >= 2);
        r = a.sync(remote.get());
        QVERIFY(r.ok());
        QCOMPARE(textOf(a.path(page)), u"from B"_s);
        QCOMPARE(SyncMerge::parseInk(readAll(a.path(ink))).size(), 2);
        QCOMPARE(tree(a.lib.path()), tree(b.lib.path()));
    }

    void sameContentNoConflict()
    {
        MemoryBackend remote;
        Device a, b;
        writeFile(a.path(u"NB/notes.txt"_s), "same");
        writeFile(b.path(u"NB/notes.txt"_s), "same");
        QCOMPARE(a.sync(&remote).uploaded, 1);
        Report r = b.sync(&remote);
        QCOMPARE(r.conflicts, 0);
        QCOMPARE(r.changes(), 0);
        QCOMPARE(remote.downloads, 0); // md5 matched: no download needed

        // without remote hashes the bytes are compared after a download
        MemoryBackend plain;
        plain.md5 = false;
        Device c, d;
        writeFile(c.path(u"x.json"_s), "{}");
        writeFile(d.path(u"x.json"_s), "{}");
        c.sync(&plain);
        r = d.sync(&plain);
        QCOMPARE(r.conflicts, 0);
        QCOMPARE(plain.downloads, 1);
        QCOMPARE(d.sync(&plain).changes(), 0);
    }

    void deleteVersusEdit()
    {
        MemoryBackend remote;
        Device a, b;
        const QString page = makeLibrary(a.lib.path());
        a.sync(&remote);
        b.sync(&remote);

        // A deletes and syncs first, B edited meanwhile: the edit wins and comes back to A
        QVERIFY(QFile::remove(a.path(page)));
        QCOMPARE(a.sync(&remote).deletedRemote, 1);
        setText(b.path(page), u"still needed"_s);
        Report r = b.sync(&remote);
        QCOMPARE(r.uploaded, 1);
        QCOMPARE(r.deletedLocal, 0);
        QCOMPARE(a.sync(&remote).downloaded, 1);
        QCOMPARE(textOf(a.path(page)), u"still needed"_s);

        // B edits and syncs first, A deletes afterwards: A's run sees the newer remote version and restores it
        setText(b.path(page), u"edited again"_s);
        b.sync(&remote);
        QVERIFY(QFile::remove(a.path(page)));
        r = a.sync(&remote);
        QCOMPARE(r.deletedRemote, 0);
        QCOMPARE(r.downloaded, 1);
        QCOMPARE(textOf(a.path(page)), u"edited again"_s);
    }

    void refusesMassDelete()
    {
        QTemporaryDir remoteDir;
        FolderBackend remote(remoteDir.path());
        Device a;
        for (int i = 0; i < 20; ++i)
            writeFile(a.path(u"NB/S/p%1.page.json"_s.arg(i)), "{}");
        QVERIFY(a.sync(&remote).ok());
        // someone empties the remote folder (or the account points at another one)
        for (const QString &n : QDir(remoteDir.path() + u"/NB/S"_s).entryList(QDir::Files))
            QFile::remove(remoteDir.path() + u"/NB/S/"_s + n);
        const Report r = a.sync(&remote);
        QVERIFY(!r.ok());
        QVERIFY(r.errors.first().contains(u"refusing"_s));
        QCOMPARE(tree(a.lib.path()).size(), 20); // nothing deleted locally
    }

    void skipsExcludedFiles()
    {
        MemoryBackend remote;
        Device a;
        writeFile(a.path(u"NB/S/Plan~ab.page.json"_s), "{}");
        writeFile(a.path(u"NB/S/Plan~ab.page.sync-conflict-20261225-101500-ABCDEFG.json"_s), "{}");
        writeFile(a.path(u"NB/S/Plan~ab.page.json.Qx7Yz1"_s), "{}");
        writeFile(a.path(u".import-abc/NB/notebook.json"_s), "{}");
        writeFile(a.path(u"NB/.history/01JPAGE/20261212T101500Z.json"_s), "{}");
        QCOMPARE(a.sync(&remote).uploaded, 2);
        QVERIFY(remote.files.contains(u"NB/S/Plan~ab.page.json"_s));
        QVERIFY(remote.files.contains(u"NB/.history/01JPAGE/20261212T101500Z.json"_s));
    }

    void editDuringDownloadIsKept()
    {
        MemoryBackend remote;
        Device a, b;
        const QString page = makeLibrary(a.lib.path());
        a.sync(&remote);
        b.sync(&remote);
        setText(a.path(page), u"remote edit"_s);
        a.sync(&remote);
        // B saves the page while its download is in flight: B's save must survive
        remote.onDownload = [&](const QString &path) {
            if (path == page)
                setText(b.path(page), u"typed meanwhile"_s);
        };
        const Report r = b.sync(&remote);
        remote.onDownload = {};
        QCOMPARE(r.conflicts, 1);
        QCOMPARE(textOf(b.path(page)), u"typed meanwhile"_s);
        QCOMPARE(textOf(conflictCopyIn(QFileInfo(b.path(page)).path())), u"remote edit"_s);
    }

    void cursorWaitsForFailedDownloads()
    {
        MemoryBackend remote;
        Device a, b;
        const QString page = makeLibrary(a.lib.path());
        a.sync(&remote);
        b.sync(&remote);
        setText(a.path(page), u"news"_s);
        a.sync(&remote);
        remote.failDownloads = 1;
        Report r = b.sync(&remote);
        QVERIFY(!r.ok());
        QCOMPARE(textOf(b.path(page)), u"first draft"_s);
        // the change is fetched again next time (the cursor didn't move past it)
        r = b.sync(&remote);
        QVERIFY(r.ok());
        QCOMPARE(r.downloaded, 1);
        QCOMPARE(textOf(b.path(page)), u"news"_s);
    }

    void simultaneousUploadKeepsBoth()
    {
        // Drive: both devices see an unchanged file (the change feed lags) and both upload; the second replaces
        // the first. The second device notices from the revision history and keeps the first as a conflict copy.
        MemoryBackend remote;
        remote.noCompareAndSwap = true;
        Device a, b;
        const QString page = makeLibrary(a.lib.path());
        a.sync(&remote);
        b.sync(&remote);
        setText(a.path(page), u"from A"_s);
        setText(b.path(page), u"from B"_s);
        QCOMPARE(a.sync(&remote).uploaded, 1);
        remote.lagFetches = 1;
        const Report r = b.sync(&remote);
        QCOMPARE(r.uploaded, 1);
        QCOMPARE(r.conflicts, 1);
        QCOMPARE(textOf(conflictCopyIn(QFileInfo(b.path(page)).path())), u"from A"_s);
        // A later takes B's version; A's text lives on in B's conflict copy (and from there in the page history)
        QCOMPARE(a.sync(&remote).downloaded, 1);
        QCOMPARE(textOf(a.path(page)), u"from B"_s);
    }

    void foldedDuplicatesAndNewIdentity()
    {
        MemoryBackend remote;
        Device a;
        const QString page = makeLibrary(a.lib.path());
        a.sync(&remote);
        // a duplicate the backend folded away (Drive: two devices created the file at once)
        QByteArray other = readAll(a.path(page)).replace("first draft", "the other copy");
        remote.strays.append({page, other});
        Report r = a.sync(&remote);
        QCOMPARE(r.conflicts, 1);
        QCOMPARE(textOf(conflictCopyIn(QFileInfo(a.path(page)).path())), u"the other copy"_s);
        QFile::remove(conflictCopyIn(QFileInfo(a.path(page)).path()));
        // an identical stray is just dropped
        remote.strays.append({page, readAll(a.path(page))});
        QCOMPARE(a.sync(&remote).conflicts, 0);
        // the remote file was replaced by a different one (new id): ours isn't silently overwritten
        remote.recreate(page, readAll(a.path(page)).replace("first draft", "recreated elsewhere"));
        r = a.sync(&remote);
        QCOMPARE(r.conflicts, 1);
        QCOMPARE(textOf(a.path(page)), u"first draft"_s);
        QCOMPARE(textOf(conflictCopyIn(QFileInfo(a.path(page)).path())), u"recreated elsewhere"_s);

        // same content under a new id (our duplicate was folded into another device's): adopt the id, so later
        // changes from the other device download cleanly instead of turning into conflicts
        Device b;
        const QString p2 = makeLibrary(b.lib.path());
        MemoryBackend r2;
        b.sync(&r2);
        r2.recreate(p2, readAll(b.path(p2)));
        QCOMPARE(b.sync(&r2).changes(), 0);
        r2.put(p2, readAll(b.path(p2)).replace("first draft", "edited on the other device"));
        r = b.sync(&r2);
        QCOMPARE(r.conflicts, 0);
        QCOMPARE(r.downloaded, 1);
    }

    void laggingListingNeverDeletes()
    {
        MemoryBackend remote;
        Device a;
        const QString page = makeLibrary(a.lib.path());
        a.sync(&remote);
        // a fresh full listing (cursor reset) that doesn't show the page yet
        Manifest m;
        QVERIFY(m.load(a.manifest()));
        m.cursor.clear();
        QVERIFY(m.save(a.manifest()));
        remote.hiddenFromListing.insert(page);
        Report r = a.sync(&remote);
        QCOMPARE(r.deletedLocal, 0);
        QVERIFY(QFile::exists(a.path(page)));
        // once it really is gone, it goes here too
        remote.hiddenFromListing.clear();
        remote.files.remove(page);
        m.load(a.manifest());
        m.cursor.clear();
        m.save(a.manifest());
        r = a.sync(&remote);
        QCOMPARE(r.deletedLocal, 1);
    }

    void starterNotebookDetection()
    {
        QTemporaryDir dir;
        {
            Library lib;
            lib.setRootPath(dir.path());
            QVERIFY(lib.ensureStarterContent());
        }
        QVERIFY(Library::isUntouchedStarter(dir.path()));
        const QString page = [&] {
            QDirIterator it(dir.path(), {u"*.page.json"_s}, QDir::Files, QDirIterator::Subdirectories);
            return it.next();
        }();
        setText(page, u"my own note"_s);
        QVERIFY(!Library::isUntouchedStarter(dir.path()));

        QTemporaryDir dir2;
        {
            Library lib;
            lib.setRootPath(dir2.path());
            QVERIFY(lib.ensureStarterContent());
            lib.createNotebook(u"Work"_s);
        }
        QVERIFY(!Library::isUntouchedStarter(dir2.path()));
        QTemporaryDir empty;
        QVERIFY(!Library::isUntouchedStarter(empty.path()));
    }

    void remoteOnlyChangeWithDelta()
    {
        // another client edits the remote; with a change feed only that file is looked at
        MemoryBackend remote;
        Device a;
        const QString page = makeLibrary(a.lib.path());
        a.sync(&remote);
        QByteArray changed = readAll(a.path(page)).replace("first draft", "edited on the web");
        remote.put(page, changed);
        const Report r = a.sync(&remote);
        QCOMPARE(r.downloaded, 1);
        QCOMPARE(r.changes(), 1);
        QCOMPARE(textOf(a.path(page)), u"edited on the web"_s);
        // deleting remotely removes it here (stashed)
        remote.remove(remote.entry(page), nullptr);
        QCOMPARE(a.sync(&remote).deletedLocal, 1);
        QVERIFY(!QFile::exists(a.path(page)));
    }
};

QTEST_GUILESS_MAIN(TestCloudSync)
#include "tst_cloudsync.moc"
