// SPDX-License-Identifier: GPL-3.0-or-later
// File sync: two PageDocuments / Libraries on one folder stand in for two devices sharing it through
// Syncthing or Nextcloud. Conflict copies are written with the names those tools use.
#include "library.h"
#include "pagedocument.h"
#include "pagehistory.h"
#include "storage.h"
#include "syncmerge.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

namespace {
QString textOf(const PageDocument &doc, const QString &id)
{
    return doc.markdownOf(id);
}

QStringList texts(const QString &pagePath)
{
    QStringList out;
    for (const QJsonValue &v : Storage::readJson(pagePath).value(u"objects"_s).toArray())
        out << v.toObject().value(u"md"_s).toString();
    out.sort();
    return out;
}

QStringList docTexts(const PageDocument &doc)
{
    QStringList out;
    for (int r = 0; r < doc.rowCount(); ++r) {
        const QString md = doc.data(doc.index(r), PageDocument::MarkdownRole).toString();
        if (!md.isEmpty())
            out << md;
    }
    out.sort();
    return out;
}

void writeFile(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(bytes);
}
} // namespace

class TestSync : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void conflictNames()
    {
        QString orig, label;
        QVERIFY(SyncMerge::parseConflictName(u"Plan~abcd1234.page.sync-conflict-20261212-101500-ABCDEFG.json"_s, &orig, &label));
        QCOMPARE(orig, u"Plan~abcd1234.page.json"_s);
        QVERIFY(label.contains(u"Syncthing"_s));
        QVERIFY(SyncMerge::parseConflictName(u"Plan~abcd1234.ink.sync-conflict-20261212-101500-ABCDEFG.jsonl"_s, &orig));
        QCOMPARE(orig, u"Plan~abcd1234.ink.jsonl"_s);
        QVERIFY(SyncMerge::parseConflictName(u"section (conflicted copy 2026-12-12 101500).json"_s, &orig));
        QCOMPARE(orig, u"section.json"_s);
        QVERIFY(SyncMerge::parseConflictName(u"Plan~abcd1234.page (Sam's conflicted copy 2026-12-12).json"_s, &orig));
        QCOMPARE(orig, u"Plan~abcd1234.page.json"_s);
        QVERIFY(!SyncMerge::parseConflictName(u"Plan~abcd1234.page.json"_s));
        QVERIFY(!SyncMerge::parseConflictName(u"Copy of notes.page.json"_s));
    }

    void threeWayRules()
    {
        auto obj = [](const QString &id, const QString &md, double x = 0) {
            return QJsonObject{{u"id"_s, id}, {u"type"_s, u"text"_s}, {u"md"_s, md}, {u"x"_s, x}, {u"y"_s, 0}, {u"z"_s, 1}};
        };
        auto page = [](const QString &title, QJsonArray objs) {
            return QJsonObject{{u"id"_s, u"P"_s}, {u"title"_s, title}, {u"objects"_s, objs}};
        };
        const QJsonObject base = page(u"T"_s, {obj(u"a"_s, u"A"_s), obj(u"b"_s, u"B"_s), obj(u"c"_s, u"C"_s), obj(u"d"_s, u"D"_s)});
        // local: edits a, deletes c, both edit d.  remote: edits b, adds e, renames, both edit d differently.
        const QJsonObject local = page(u"T"_s, {obj(u"a"_s, u"A2"_s), obj(u"b"_s, u"B"_s), obj(u"d"_s, u"D-local"_s)});
        const QJsonObject remote = page(u"T remote"_s, {obj(u"a"_s, u"A"_s), obj(u"b"_s, u"B2"_s), obj(u"c"_s, u"C"_s),
                                                        obj(u"d"_s, u"D-remote"_s), obj(u"e"_s, u"E"_s)});
        const QJsonArray baseInk{QJsonObject{{u"id"_s, u"s1"_s}}, QJsonObject{{u"id"_s, u"s2"_s}}};
        const QJsonArray localInk{QJsonObject{{u"id"_s, u"s1"_s}}, QJsonObject{{u"id"_s, u"s2"_s}}, QJsonObject{{u"id"_s, u"s3"_s}}};
        const QJsonArray remoteInk{QJsonObject{{u"id"_s, u"s1"_s}}, QJsonObject{{u"id"_s, u"s4"_s}}}; // erased s2, drew s4
        const SyncMerge::Result r = SyncMerge::threeWay(base, baseInk, local, localInk, remote, remoteInk);
        QStringList mds;
        for (const QJsonValue &v : r.page.value(u"objects"_s).toArray())
            mds << v.toObject().value(u"md"_s).toString();
        mds.sort();
        QCOMPARE(mds, (QStringList{u"A2"_s, u"B2"_s, u"D-local"_s, u"D-remote"_s, u"E"_s})); // c stays deleted
        QCOMPARE(r.conflicts, 1);
        QCOMPARE(r.page.value(u"title"_s).toString(), u"T remote"_s);
        QStringList ink;
        for (const QJsonValue &v : r.ink)
            ink << v.toObject().value(u"id"_s).toString();
        QCOMPARE(ink, (QStringList{u"s1"_s, u"s3"_s, u"s4"_s}));

        // a stroke moved (lasso) on one side only keeps that move; moved on both sides, ours wins
        const auto st = [](const QString &id, double x) { return QJsonObject{{u"id"_s, id}, {u"pts"_s, QJsonArray{x, 10, 0.5, 0}}}; };
        const QJsonArray b2{st(u"m"_s, 10), st(u"n"_s, 10), st(u"o"_s, 10)};
        const QJsonArray l2{st(u"m"_s, 10), st(u"n"_s, 50), st(u"o"_s, 70)};
        const QJsonArray r2{st(u"m"_s, 30), st(u"n"_s, 10), st(u"o"_s, 90)};
        const SyncMerge::Result moved = SyncMerge::threeWay(base, b2, base, l2, base, r2);
        QStringList xs;
        for (const QJsonValue &v : moved.ink)
            xs << v.toObject().value(u"id"_s).toString() + QString::number(v.toObject().value(u"pts"_s).toArray().first().toDouble());
        QCOMPARE(xs, (QStringList{u"m30"_s, u"n50"_s, u"o70"_s}));
    }

    // Another device saved the page while it was open here with no unsaved edits: just show theirs.
    void reloadWhenUntouched()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QString path = lib.pathAt(lib.createPage(lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s), u"Plan"_s));
        PageDocument here;
        here.setPath(path);
        const QString id = here.addTextBox(10, 10);
        here.setMarkdown(id, u"mine"_s);
        QVERIFY(here.save());

        PageDocument there; // the other device
        there.setPath(path);
        there.setMarkdown(id, u"theirs"_s);
        there.addTextBox(50, 50);
        there.setMarkdown(there.data(there.index(1), PageDocument::ObjIdRole).toString(), u"new box"_s);
        QVERIFY(there.save());

        QSignalSpy spy(&here, &PageDocument::externallyChanged);
        QVERIFY(spy.wait(3000)); // the file watcher noticed
        QCOMPARE(spy.first().at(0).toInt(), 0);
        QCOMPARE(textOf(here, id), u"theirs"_s);
        QCOMPARE(docTexts(here), (QStringList{u"new box"_s, u"theirs"_s}));
        QVERIFY(!here.isDirty());
        // our own saves are not "external"
        here.setMarkdown(id, u"mine again"_s);
        QVERIFY(here.save());
        QVERIFY(!spy.wait(1200));
    }

    // Unsaved edits here + a save from elsewhere: merge both, nothing lost, theirs in history.
    void mergeWhenBothEdited()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QString path = lib.pathAt(lib.createPage(lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s), u"Plan"_s));
        PageDocument here;
        here.setAutosaveDelay(60000); // we save by hand
        here.setPath(path);
        const QString a = here.addTextBox(10, 10), b = here.addTextBox(10, 100), c = here.addTextBox(10, 200);
        here.setMarkdown(a, u"A"_s);
        here.setMarkdown(b, u"B"_s);
        here.setMarkdown(c, u"C"_s);
        QVERIFY(here.save());

        PageDocument there;
        there.setPath(path);
        there.setMarkdown(b, u"B there"_s);
        there.setMarkdown(c, u"C there"_s);
        QVERIFY(there.save());

        here.setMarkdown(a, u"A here"_s);
        here.setMarkdown(c, u"C here"_s);
        // save() itself notices the newer file and merges before writing (no waiting for the watcher)
        QVERIFY(here.save());
        QCOMPARE(texts(path), (QStringList{u"A here"_s, u"B there"_s, u"C here"_s, u"C there"_s}));
        QCOMPARE(docTexts(here), texts(path));
        // the other device's version went into history
        PageHistory h;
        h.setPagePath(path);
        bool found = false;
        for (const QVariant &v : h.versions())
            found |= v.toMap().value(u"preview"_s).toString().contains(u"B there"_s);
        QVERIFY(found);
        // and the merge is one undo step
        QVERIFY(here.canUndo());
    }

    // The other device renamed the open page (title change): follow it, never recreate the old file.
    void followRename()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QString path = lib.pathAt(lib.createPage(lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s), u"Plan"_s));
        PageDocument here;
        here.setAutosaveDelay(60000);
        here.setPath(path);
        const QString a = here.addTextBox(10, 10);
        here.setMarkdown(a, u"A"_s);
        QVERIFY(here.save());

        PageDocument there;
        there.setPath(path);
        there.setTitle(u"Better plan"_s);
        QVERIFY(there.save());
        const QString moved = there.path();
        QVERIFY(moved != path && QFile::exists(moved) && !QFile::exists(path));

        here.setMarkdown(a, u"A edited here"_s);
        QVERIFY(!here.save()); // nowhere to write yet
        QVERIFY(here.isMissing());
        QVERIFY(!QFile::exists(path));

        QSignalSpy ext(&lib, &Library::externallyChanged);
        lib.rescan();
        QCOMPARE(ext.count(), 1);
        QCOMPARE(lib.pathForId(here.pageId()), moved);
        here.relocate(moved);
        QVERIFY(!here.isMissing());
        QCOMPARE(here.title(), u"Better plan"_s);
        QVERIFY(here.save());
        QCOMPARE(texts(moved), QStringList{u"A edited here"_s});
        QVERIFY(!QFile::exists(path));
    }

    void keepPageDeletedElsewhere()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QString path = lib.pathAt(lib.createPage(lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s), u"Plan"_s));
        PageDocument here;
        here.setAutosaveDelay(60000);
        here.setPath(path);
        here.setMarkdown(here.addTextBox(1, 1), u"precious"_s);
        QVERIFY(here.save());
        QVERIFY(QFile::remove(path));
        here.setMarkdown(here.addTextBox(1, 100), u"more"_s);
        QVERIFY(!here.save());
        QVERIFY(here.isMissing());
        QVERIFY(here.keepDeleted());
        QCOMPARE(texts(path), (QStringList{u"more"_s, u"precious"_s}));
    }

    // Conflict copies made by the sync tool: ink and order files merge by themselves, pages wait in history.
    void conflictCopies()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex sec = lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s);
        const QString path = lib.pathAt(lib.createPage(sec, u"Plan"_s));
        const QString secDir = lib.pathAt(sec);
        PageDocument here;
        here.setAutosaveDelay(60000);
        here.setPath(path);
        const QString a = here.addTextBox(10, 10);
        here.setMarkdown(a, u"ours"_s);
        QVERIFY(here.save());

        // their copy of the page: a changed differently, plus a box we don't have
        QJsonObject theirs = Storage::readJson(path);
        QJsonArray objs = theirs.value(u"objects"_s).toArray();
        QJsonObject o = objs.at(0).toObject();
        o.insert(u"md"_s, u"theirs"_s);
        objs[0] = o;
        objs.append(QJsonObject{{u"id"_s, u"01JTHEIRBOX0000000000000000"_s}, {u"type"_s, u"text"_s}, {u"md"_s, u"only theirs"_s},
                                {u"x"_s, 5}, {u"y"_s, 300}, {u"w"_s, 0}, {u"z"_s, 3}});
        theirs.insert(u"objects"_s, objs);
        const QString stem = QFileInfo(path).fileName().chopped(int(qstrlen(".json")));
        const QString pageCopy = secDir + u'/' + stem + u".sync-conflict-20261212-101500-ABCDEFG.json"_s;
        QVERIFY(Storage::writeJson(pageCopy, theirs));
        // ink: ours has s1, theirs has s2
        const QString ink = Storage::inkPathFor(path);
        writeFile(ink, R"({"id":"s1","tool":"pen","pts":[1,1,1,0,2,2,1,5]})" "\n");
        const QString inkCopy = ink.chopped(int(qstrlen(".jsonl"))) + u".sync-conflict-20261212-101500-ABCDEFG.jsonl"_s;
        writeFile(inkCopy, R"({"id":"s2","tool":"pen","pts":[3,3,1,0,4,4,1,5]})" "\n");
        // section order: theirs lists a page id we don't know yet
        QJsonObject sj = Storage::readJson(secDir + u"/section.json"_s);
        QJsonArray pages = sj.value(u"pages"_s).toArray();
        pages.append(u"01JSOMEOTHERPAGE00000000000"_s);
        sj.insert(u"pages"_s, pages);
        QVERIFY(Storage::writeJson(secDir + u"/section (conflicted copy 2026-12-12 101500).json"_s, sj));

        QSignalSpy found(&lib, &Library::conflictsFound);
        lib.rescan();
        QCOMPARE(found.count(), 1);
        QVERIFY(!QFile::exists(pageCopy) && !QFile::exists(inkCopy));
        QVERIFY(!QFile::exists(secDir + u"/section (conflicted copy 2026-12-12 101500).json"_s));
        QCOMPARE(SyncMerge::parseInk([&] { QFile f(ink); f.open(QIODevice::ReadOnly); return f.readAll(); }()).size(), 2);
        QVERIFY(Storage::readJson(secDir + u"/section.json"_s).value(u"pages"_s).toArray().contains(u"01JSOMEOTHERPAGE00000000000"_s));

        QCOMPARE(lib.conflicts().size(), 1);
        const QVariantMap c = lib.conflictFor(here.pageId());
        QCOMPARE(c.value(u"path"_s).toString(), path);
        const QString version = c.value(u"version"_s).toString();
        QVERIFY(QFile::exists(version));

        // Merge Both: their extra box comes in, their version of `a` goes beside ours
        here.checkDisk(); // pick up the merged ink first
        QCOMPARE(here.strokeCount(), 2);
        const QVariantMap r = here.mergeFrom(version);
        QCOMPARE(r.value(u"added"_s).toInt(), 1);
        QCOMPARE(r.value(u"conflicts"_s).toInt(), 1);
        QVERIFY(here.save());
        QCOMPARE(texts(path), (QStringList{u"only theirs"_s, u"ours"_s, u"theirs"_s}));
        QVERIFY(lib.resolveConflict(version));
        QCOMPARE(lib.conflicts().size(), 0);
        QVERIFY(!QFile::exists(version));
        // their copy is still an ordinary version
        PageHistory h;
        h.setPagePath(path);
        bool kept = false;
        for (const QVariant &v : h.versions())
            kept |= v.toMap().value(u"fromSync"_s).toBool();
        QVERIFY(kept);

        // The same conflict copy arriving again (another device ingested it too) doesn't come back.
        QVERIFY(Storage::writeJson(pageCopy, theirs));
        lib.rescan();
        QCOMPARE(lib.conflicts().size(), 0);
        QVERIFY(!QFile::exists(pageCopy));
    }

    // New pages and sections from elsewhere show up by themselves; our own changes don't count as "external".
    void watcher()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex sec = lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s);
        lib.createPage(sec, u"Mine"_s);
        QSignalSpy ext(&lib, &Library::externallyChanged);
        QVERIFY(!ext.wait(1500)); // our own writes settle without a reload

        Library other; // the other device
        other.setWatching(false);
        other.setRootPath(dir.path());
        other.createPage(other.index(0, 0, other.index(0, 0)), u"From the phone"_s);
        QVERIFY(ext.wait(4000));
        const QModelIndex s = lib.index(0, 0, lib.index(0, 0));
        QCOMPARE(lib.rowCount(s), 2);
        QCOMPARE(lib.nameAt(lib.index(1, 0, s)), u"From the phone"_s);
    }
};

QTEST_GUILESS_MAIN(TestSync)
#include "tst_sync.moc"
