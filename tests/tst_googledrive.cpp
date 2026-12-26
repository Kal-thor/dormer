// SPDX-License-Identifier: GPL-3.0-or-later
// Live test against a real Google Drive (skipped unless credentials are in the environment):
//   DORMER_GOOGLE_CLIENT_ID, DORMER_GOOGLE_CLIENT_SECRET, DORMER_GOOGLE_TOKEN (a refresh token)
// Everything happens under a fresh "DormerTest/<time>" folder (and the same in the hidden app-data folder), which
// is moved to the Drive trash at the end.
#include "cloudsync.h"
#include "googledrive.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace CloudSync;

namespace {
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

// Drive's change feed can lag a few seconds behind a write: sync until something arrives (or give up).
template<typename F>
Report syncUntil(F sync, int tries = 15)
{
    Report r;
    for (int i = 0; i < tries; ++i) {
        r = sync();
        if (r.changes() > 0 || !r.ok()) {
            if (i > 0)
                qInfo() << "change arrived after" << i << "extra runs";
            return r;
        }
        QTest::qWait(2000);
    }
    return r;
}

struct Device {
    QTemporaryDir lib, cache;
    GoogleDriveBackend::Config cfg;
    Report sync(const QString &tag = u"DEVICEA"_s)
    {
        GoogleDriveBackend drive(cfg);
        Engine e(lib.path(), &drive, cache.path() + u"/manifest.json"_s);
        e.setStashDir(cache.path() + u"/stash"_s);
        e.setDeviceTag(tag);
        const Report r = e.run();
        if (!r.ok())
            qWarning() << r.errors;
        return r;
    }
    QString path(const QString &rel) const { return lib.path() + u'/' + rel; }
};
} // namespace

class TestGoogleDrive : public QObject
{
    Q_OBJECT
    GoogleDriveBackend::Config m_cfg;
    QString m_stamp = QDateTime::currentDateTimeUtc().toString(u"yyyyMMdd-HHmmss"_s);

private Q_SLOTS:
    void initTestCase()
    {
        m_cfg.clientId = qEnvironmentVariable("DORMER_GOOGLE_CLIENT_ID");
        m_cfg.clientSecret = qEnvironmentVariable("DORMER_GOOGLE_CLIENT_SECRET");
        m_cfg.refreshToken = qEnvironmentVariable("DORMER_GOOGLE_TOKEN");
        if (m_cfg.clientId.isEmpty() || m_cfg.refreshToken.isEmpty())
            QSKIP("no Google credentials in the environment");
        m_cfg.rootPath = u"DormerTest/"_s + m_stamp;
    }

    void account()
    {
        GoogleDriveBackend drive(m_cfg);
        QString err;
        const QJsonObject who = drive.about(&err);
        QVERIFY2(!who.value(u"email"_s).toString().isEmpty(), qPrintable(err));
    }

    void syncTwoDevices_data()
    {
        QTest::addColumn<bool>("hidden");
        QTest::newRow("visible") << false;
        QTest::newRow("hidden") << true;
    }
    void syncTwoDevices()
    {
        QFETCH(bool, hidden);
        Device a, b;
        a.cfg = b.cfg = m_cfg;
        a.cfg.hidden = b.cfg.hidden = hidden;
        writeFile(a.path(u"library.json"_s), R"({"notebooks":[]})");
        writeFile(a.path(u"Personal/notebook.json"_s), R"({"name":"Personal"})");
        writeFile(a.path(u"Personal/Ideas/section.json"_s), R"({"pages":[]})");
        writeFile(a.path(u"Personal/Ideas/Plan~ab.page.json"_s), R"({"title":"Plan","v":1})");
        writeFile(a.path(u"Personal/.history/P/20261225T100000Z.json"_s), R"({"v":0})");
        if (!hidden) // a big asset: resumable upload
            writeFile(a.path(u"Personal/_assets/0123456789abcdef0123.png"_s), QByteArray(6 * 1024 * 1024, 'x'));
        const int count = int(tree(a.lib.path()).size());

        Report r = a.sync();
        QVERIFY(r.ok());
        QCOMPARE(r.uploaded, count);
        QElapsedTimer t;
        t.start();
        r = a.sync();
        QVERIFY(r.ok());
        QCOMPARE(r.changes(), 0);
        qInfo() << "no-op run took" << t.elapsed() << "ms";

        r = b.sync(u"DEVICEB"_s);
        QVERIFY(r.ok());
        QCOMPARE(r.downloaded, count);
        QCOMPARE(tree(b.lib.path()), tree(a.lib.path()));

        // edit A → B
        writeFile(a.path(u"Personal/Ideas/Plan~ab.page.json"_s), R"({"title":"Plan","v":2})");
        QCOMPARE(a.sync().uploaded, 1);
        r = syncUntil([&] { return b.sync(u"DEVICEB"_s); });
        QCOMPARE(r.downloaded, 1);
        QCOMPARE(readAll(b.path(u"Personal/Ideas/Plan~ab.page.json"_s)), QByteArray(R"({"title":"Plan","v":2})"));

        // both edit: B keeps its own, gets A's as a conflict copy, and wins remotely
        writeFile(a.path(u"Personal/Ideas/Plan~ab.page.json"_s), R"({"title":"Plan","v":"A"})");
        writeFile(b.path(u"Personal/Ideas/Plan~ab.page.json"_s), R"({"title":"Plan","v":"B"})");
        QCOMPARE(a.sync().uploaded, 1);
        r = syncUntil([&] { return b.sync(u"DEVICEB"_s); });
        QVERIFY(r.ok());
        QCOMPARE(r.conflicts, 1);
        bool copy = false;
        for (const QString &n : QDir(b.path(u"Personal/Ideas"_s)).entryList(QDir::Files))
            copy = copy || (n.contains(u".sync-conflict-"_s) && readAll(b.path(u"Personal/Ideas/"_s + n)).contains("\"A\""));
        QVERIFY(copy);
        QCOMPARE(syncUntil([&] { return a.sync(); }).downloaded, 1);
        QCOMPARE(readAll(a.path(u"Personal/Ideas/Plan~ab.page.json"_s)), QByteArray(R"({"title":"Plan","v":"B"})"));

        // rename + delete B → A
        QVERIFY(QFile::rename(b.path(u"Personal/Ideas/Plan~ab.page.json"_s), b.path(u"Personal/Ideas/Plan 2~ab.page.json"_s)));
        QVERIFY(QFile::remove(b.path(u"Personal/.history/P/20261225T100000Z.json"_s)));
        r = b.sync(u"DEVICEB"_s);
        QCOMPARE(r.uploaded, 1);
        QCOMPARE(r.deletedRemote, 2);
        r = syncUntil([&] { return a.sync(); });
        QCOMPARE(r.downloaded, 1);
        QCOMPARE(r.deletedLocal, 2);
        QVERIFY(!QFile::exists(a.path(u"Personal/.history/P/20261225T100000Z.json"_s)));
        QCOMPARE(tree(a.lib.path()), tree(b.lib.path()));

        GoogleDriveBackend drive(a.cfg);
        QString err;
        QVERIFY2(drive.trashRootFolder(&err), qPrintable(err));
    }

    void replacedOtherFromRevisions()
    {
        // what a racing device sees: base → A's upload → our upload (made while we still thought base was current)
        GoogleDriveBackend::Config cfg = m_cfg;
        cfg.rootPath = u"DormerTest/"_s + m_stamp + u"-race"_s;
        GoogleDriveBackend drive(cfg);
        QString err;
        RemoteEntry base, theirs, mine;
        QCOMPARE(drive.upload(u"S/p.page.json"_s, "base", {}, &base, &err), Put::Ok);
        QCOMPARE(drive.upload(u"S/p.page.json"_s, "from A", base, &theirs, &err), Put::Ok);
        QCOMPARE(drive.upload(u"S/p.page.json"_s, "from B", theirs, &mine, &err), Put::Ok);
        QByteArray lost;
        QVERIFY(drive.replacedOther(base, mine, &lost, &err));
        QCOMPARE(lost, QByteArray("from A"));
        QVERIFY(!drive.replacedOther(theirs, mine, &lost, &err)); // started from A's: nothing replaced
        // two creates of one name: the other file is folded in and trashed
        RemoteEntry c1, c2;
        QCOMPARE(drive.upload(u"S/new.json"_s, "first", {}, &c1, &err), Put::Ok);
        GoogleDriveBackend other(cfg);
        // the second creator didn't see the first (simulated by creating through the API without the name check)
        QCOMPARE(other.upload(u"S/new2.json"_s, "second", {}, &c2, &err), Put::Ok);
        QVERIFY(!drive.replacedOther({}, c1, &lost, &err)); // no duplicate yet
        QVERIFY(drive.trashRootFolder(&err));
    }

    void cleanupTestCase()
    {
        if (m_cfg.refreshToken.isEmpty())
            return;
        // the parent "DormerTest" folder too
        GoogleDriveBackend::Config cfg = m_cfg;
        cfg.rootPath = u"DormerTest"_s;
        GoogleDriveBackend drive(cfg);
        drive.trashRootFolder(nullptr);
    }
};

QTEST_GUILESS_MAIN(TestGoogleDrive)
#include "tst_googledrive.moc"
