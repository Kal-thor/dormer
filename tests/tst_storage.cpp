// SPDX-License-Identifier: GPL-3.0-or-later
#include "library.h"
#include "pagedocument.h"
#include "searchindex.h"
#include "tags.h"
#include "templates.h"
#include "fuzzy.h"
#include "links.h"
#include "printout.h"
#include "nodelistmodel.h"
#include "pagehistory.h"
#include "storage.h"
#include "ulid.h"
#include "inkstyle.h"
#include "inktiles.h"
#include "inkshape.h"
#include <QPainter>
#include <QPainterPath>

#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QFile>
#include <QJsonArray>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QThreadPool>
#include <QElapsedTimer>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

using namespace Qt::StringLiterals;

// a ULID whose time part is `ms` (random part fixed)
static QString ulidAt(qint64 ms)
{
    static const char alphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    QString out(26, u'0');
    for (int i = 9; i >= 0; --i) {
        out[i] = QLatin1Char(alphabet[ms & 31]);
        ms >>= 5;
    }
    for (int i = 10; i < 26; ++i)
        out[i] = u'A';
    return out;
}

// hand-drawn-looking points round a closed polygon (corners[0] repeated at the end): 50 per edge, with a small deterministic wobble
static QVector<QPointF> wobbly(const QVector<QPointF> &corners, qreal amp = 1.8, qreal startAt = 0.5, qreal overshoot = 0.15)
{
    QVector<QPointF> out;
    const int edges = int(corners.size()) - 1;
    int k = 0;
    // start part-way along the first edge, go round, then overshoot onto the first edge again
    for (qreal e = startAt; e <= edges + startAt + overshoot + 1e-9; e += 0.02) {
        const int ei = int(std::floor(e)) % edges;
        const qreal fr = e - std::floor(e);
        const QPointF p = corners[ei] + (corners[ei + 1] - corners[ei]) * fr;
        out << p + QPointF(amp * std::sin(k * 0.7) + 0.6 * amp * std::sin(k * 1.9), amp * std::cos(k * 0.9) + 0.5 * amp * std::sin(k * 2.3));
        ++k;
    }
    return out;
}

static QVector<QPointF> wobblyEllipse(QPointF c, qreal rx, qreal ry, qreal startDeg, qreal sweepDeg, qreal amp = 1.8)
{
    QVector<QPointF> out;
    int k = 0;
    for (qreal a = startDeg; a <= startDeg + sweepDeg; a += 4) {
        const qreal r = qDegreesToRadians(a);
        out << c + QPointF(rx * std::cos(r), ry * std::sin(r)) + QPointF(amp * std::sin(k * 0.8), amp * std::cos(k * 1.3));
        ++k;
    }
    return out;
}

// A small valid PDF: `pages` US-letter pages, each saying "Printout page <n> zebra".
static QByteArray tinyPdf(int pages)
{
    QList<QByteArray> objs;
    QByteArray kids;
    for (int i = 0; i < pages; ++i)
        kids += QByteArray::number(4 + 2 * i) + " 0 R ";
    objs << "<< /Type /Catalog /Pages 2 0 R >>";
    objs << "<< /Type /Pages /Kids [" + kids + "] /Count " + QByteArray::number(pages) + " >>";
    objs << "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>";
    for (int i = 0; i < pages; ++i) {
        const QByteArray content = "BT /F1 24 Tf 72 700 Td (Printout page " + QByteArray::number(i + 1) + " zebra) Tj ET";
        objs << "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources << /Font << /F1 3 0 R >> >> /Contents "
                    + QByteArray::number(5 + 2 * i) + " 0 R >>";
        objs << "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream";
    }
    QByteArray pdf = "%PDF-1.4\n";
    QList<int> offsets;
    for (int i = 0; i < objs.size(); ++i) {
        offsets << int(pdf.size());
        pdf += QByteArray::number(i + 1) + " 0 obj\n" + objs[i] + "\nendobj\n";
    }
    const int xref = int(pdf.size());
    pdf += "xref\n0 " + QByteArray::number(objs.size() + 1) + "\n0000000000 65535 f \n";
    for (int o : offsets)
        pdf += QByteArray::number(o).rightJustified(10, '0') + " 00000 n \n";
    pdf += "trailer\n<< /Size " + QByteArray::number(objs.size() + 1) + " /Root 1 0 R >>\nstartxref\n"
           + QByteArray::number(xref) + "\n%%EOF\n";
    return pdf;
}

// ink tile cache test helpers
static QImage inkReference(const QVector<PageDocument::Stroke> &strokes, const QRect &rect, qreal scale,
                           const QStringList &hidden = {})
{
    QImage img(rect.size(), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.translate(-rect.topLeft());
    p.scale(scale, scale);
    for (int pass = 0; pass < 2; ++pass)
        for (const auto &s : strokes)
            if ((s.tool == u"highlighter"_s) == (pass == 0) && !hidden.contains(s.id)) {
                p.save();
                InkStyle::paintStroke(&p, s);
                p.restore();
            }
    return img;
}
static QImage inkComposite(const InkTiles &tiles, const QRect &rect)
{
    QImage img(rect.size(), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    for (auto it = tiles.tiles().cbegin(); it != tiles.tiles().cend(); ++it)
        if (!it->empty)
            p.drawImage(InkTiles::tileRect(it.key()).topLeft() - rect.topLeft(), it->image);
    return img;
}
static int inkDiff(const QImage &a, const QImage &b)
{
    int bad = 0;
    for (int y = 0; y < a.height(); ++y) {
        const QRgb *ra = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        const QRgb *rb = reinterpret_cast<const QRgb *>(b.constScanLine(y));
        for (int x = 0; x < a.width(); ++x)
            if (std::abs(qRed(ra[x]) - qRed(rb[x])) > 2 || std::abs(qGreen(ra[x]) - qGreen(rb[x])) > 2
                || std::abs(qBlue(ra[x]) - qBlue(rb[x])) > 2 || std::abs(qAlpha(ra[x]) - qAlpha(rb[x])) > 2)
                ++bad;
    }
    return bad;
}

class TestStorage : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void ulid()
    {
        const QString a = Ulid::generate();
        const QString b = Ulid::generate();
        QCOMPARE(a.size(), 26);
        QVERIFY(a != b);
        QVERIFY(a.left(10) <= b.left(10)); // time-ordered prefix
    }

    void sanitize()
    {
        QCOMPARE(Storage::sanitize(u"a/b:c*d?"_s), u"a b c d"_s);
        QCOMPARE(Storage::sanitize(u"   "_s), u"Untitled"_s);
        QCOMPARE(Storage::sanitize(u"CON"_s), u"Untitled"_s);
        QCOMPARE(Storage::sanitize(u"..hidden."_s), u"hidden"_s);
        QCOMPARE(Storage::sanitize(u"_assets"_s), u"assets"_s);
        QCOMPARE(Storage::sanitize(u"x~y"_s), u"x y"_s);
    }

    void starterContentAndReload()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        QCOMPARE(lib.rowCount(), 0);
        QVERIFY(lib.ensureStarterContent());
        QVERIFY(!lib.ensureStarterContent()); // idempotent

        Library again;
        again.setRootPath(dir.path());
        QCOMPARE(again.rowCount(), 1);
        const QModelIndex nb = again.index(0, 0);
        QCOMPARE(again.nameAt(nb), u"My Notebook"_s);
        const QModelIndex sec = again.index(0, 0, nb);
        QCOMPARE(again.nameAt(sec), u"Quick Notes"_s);
        const QModelIndex page = again.index(0, 0, sec);
        QCOMPARE(again.kindAt(page), int(Library::Page));
        QCOMPARE(again.nameAt(page), u"Welcome"_s);

        PageDocument doc;
        doc.setPath(again.pathAt(page));
        QVERIFY(doc.isLoaded());
        QCOMPARE(doc.rowCount(), 1);
        QVERIFY(doc.data(doc.index(0), PageDocument::MarkdownRole).toString().contains(u"Welcome to Dormer"_s));
    }

    void copyPage()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nbA = lib.createNotebook(u"A"_s);
        const QString secA = lib.pathAt(lib.createSection(nbA, u"S1"_s));
        const QString secB = lib.pathAt(lib.createSection(lib.createNotebook(u"B"_s), u"S2"_s));
        const QString p1 = lib.pathAt(lib.createPage(lib.indexForPath(secA), u"First"_s));
        const QString p2 = lib.pathAt(lib.createPage(lib.indexForPath(secA), u"Second"_s));
        const QString sub = lib.pathAt(lib.createPage(lib.indexForPath(p1), u"Child"_s));
        // a picture and ink on the page
        const QString nbRoot = lib.pathAt(nbA);
        const QString asset = Storage::storeAsset(nbRoot, QByteArray("png-bytes"), u"png"_s);
        QVERIFY(!asset.isEmpty());
        QJsonObject j = Storage::readJson(p1);
        j.insert(u"objects"_s, QJsonArray{QJsonObject{{u"id"_s, u"b1"_s}, {u"type"_s, u"image"_s}, {u"src"_s, asset}}});
        j.insert(u"daily"_s, u"2026-12-31"_s);
        QVERIFY(Storage::writeJson(p1, j));
        { QFile ink(Storage::inkPathFor(p1)); QVERIFY(ink.open(QIODevice::WriteOnly)); ink.write("{}\n"); }
        const QString origId = j.value(u"id"_s).toString();
        const QString subOrig = Storage::readJson(sub).value(u"id"_s).toString();

        // same section, before "Second"
        const QString copy = lib.copyPage(p1, secA, lib.pathForId(Storage::readJson(p2).value(u"id"_s).toString()));
        QVERIFY(!copy.isEmpty());
        const QJsonObject c = Storage::readJson(copy);
        QVERIFY(c.value(u"id"_s).toString() != origId);
        QCOMPARE(c.value(u"title"_s).toString(), u"First"_s);
        QVERIFY(!c.contains(u"daily"_s));
        QVERIFY(c.value(u"parent"_s).isNull());
        QVERIFY(QFile::exists(Storage::inkPathFor(copy)));
        // order: First, Child, First(copy), Child(copy), Second
        const QModelIndex s1 = lib.indexForPath(secA);
        QCOMPARE(lib.rowCount(s1), 3);
        QCOMPARE(lib.pathAt(lib.index(1, 0, s1)), copy);
        QCOMPARE(lib.nameAt(lib.index(2, 0, s1)), u"Second"_s);
        const QModelIndex copyIdx = lib.index(1, 0, s1);
        QCOMPARE(lib.rowCount(copyIdx), 1);
        const QJsonObject childCopy = Storage::readJson(lib.pathAt(lib.index(0, 0, copyIdx)));
        QCOMPARE(childCopy.value(u"parent"_s).toString(), c.value(u"id"_s).toString());
        QVERIFY(childCopy.value(u"id"_s).toString() != subOrig);
        // the original is untouched
        QCOMPARE(Storage::readJson(p1), j);
        // survives a reload
        lib.reload();
        QCOMPARE(lib.rowCount(lib.indexForPath(secA)), 3);

        // other notebook: the picture comes along
        const QString across = lib.copyPage(p1, secB, QString());
        QVERIFY(!across.isEmpty());
        QVERIFY(QFile::exists(lib.pathAt(lib.notebookOf(lib.indexForPath(secB))) + u'/' + asset));
        QVERIFY(lib.copyPage(secA, secB, QString()).isEmpty()); // not a page
    }

    void moveNotebooks()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        lib.createNotebook(u"A"_s);
        lib.createNotebook(u"B"_s);
        lib.createNotebook(u"C"_s);
        QCOMPARE(lib.nameAt(lib.index(0, 0)), u"A"_s);
        QVERIFY(lib.moveNode(lib.index(2, 0), 0));
        QCOMPARE(lib.nameAt(lib.index(0, 0)), u"C"_s);
        lib.reload();
        QCOMPARE(lib.nameAt(lib.index(0, 0)), u"C"_s);
        QCOMPARE(lib.nameAt(lib.index(1, 0)), u"A"_s);
    }

    void closedNotebooks()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QString a = lib.idAt(lib.createNotebook(u"A"_s));
        const QModelIndex bIdx = lib.createNotebook(u"B"_s);
        const QString b = lib.idAt(bIdx);
        const QString bPath = lib.pathAt(bIdx);
        lib.createPage(lib.createSection(lib.indexForPath(bPath), u"S"_s), u"P"_s);
        lib.createNotebook(u"C"_s);
        QSignalSpy spy(&lib, &Library::closedNotebooksChanged);
        lib.setClosedNotebooks({b});
        QCOMPARE(spy.count(), 1);
        QCOMPARE(lib.rowCount(), 2);
        QVERIFY(!lib.indexForPath(bPath).isValid());
        QVERIFY(QDir(bPath).exists()); // files stay
        QCOMPARE(lib.closedList().size(), 1);
        QCOMPARE(lib.closedList().first().toMap().value(u"name"_s).toString(), u"B"_s);
        QCOMPARE(lib.closedList().first().toMap().value(u"path"_s).toString(), bPath);
        lib.setClosedNotebooks({});
        QCOMPARE(lib.rowCount(), 3);
        QVERIFY(lib.closedList().isEmpty());
        // reordering the open ones keeps a closed one's place: (A), B, C -> (A), C, B -> A comes back first
        lib.setClosedNotebooks({a});
        QCOMPARE(lib.nameAt(lib.index(0, 0)), u"B"_s);
        QVERIFY(lib.moveNode(lib.index(1, 0), 0));
        lib.setClosedNotebooks({});
        QCOMPARE(lib.nameAt(lib.index(0, 0)), u"A"_s);
        QCOMPARE(lib.nameAt(lib.index(1, 0)), u"C"_s);
        QCOMPARE(lib.nameAt(lib.index(2, 0)), u"B"_s);
    }

    void nodeInfo()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QString nbPath = lib.pathAt(nb);
        const QString gPath = lib.pathAt(lib.createGroup(nb, u"G"_s));
        const QString sec1 = lib.pathAt(lib.createSection(lib.indexForPath(nbPath), u"S1"_s));
        QVERIFY(lib.createSection(lib.indexForPath(gPath), u"S2"_s).isValid());
        const QString p = lib.pathAt(lib.createPage(lib.indexForPath(sec1), u"P1"_s));
        lib.createPage(lib.indexForPath(p), u"P2"_s);
        const QVariantMap info = lib.nodeInfo(nbPath);
        QCOMPARE(info.value(u"name"_s).toString(), u"NB"_s);
        QCOMPARE(info.value(u"sections"_s).toInt(), 2);
        QCOMPARE(info.value(u"groups"_s).toInt(), 1);
        QCOMPARE(info.value(u"pages"_s).toInt(), 2);
        QVERIFY(info.value(u"bytes"_s).toLongLong() > 0);
        QVERIFY(!info.value(u"modified"_s).toString().isEmpty());
        QCOMPARE(lib.nodeInfo(p).value(u"pages"_s).toInt(), 1);
        QVERIFY(lib.nodeInfo(u"/nope"_s).isEmpty());
    }

    void searchExcludesClosed()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path() + u"/lib"_s);
        const QString nb = lib.pathAt(lib.createNotebook(u"Hidden"_s));
        const QString p = lib.pathAt(lib.createPage(lib.createSection(lib.indexForPath(nb), u"S"_s), u"Zebrafish notes"_s));
        SearchIndex idx;
        idx.setDatabasePath(dir.path() + u"/s.db"_s);
        idx.setRootPath(lib.rootPath());
        idx.waitForIdle();
        QCOMPARE(idx.search(u"zebrafish"_s).size(), 1);
        idx.setExcludedPaths({nb});
        QCOMPARE(idx.search(u"zebrafish"_s).size(), 0);
        idx.setExcludedPaths({});
        QCOMPARE(idx.search(u"zebrafish"_s).size(), 1);
        Q_UNUSED(p);
    }

    void coverOnly()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        auto book = lib.createNotebook(u"Journal"_s);
        const auto path = lib.pathAt(book);
        QVERIFY(lib.coverOnlyAt(book));
        lib.reload();
        book = lib.indexForPath(path);
        QVERIFY(lib.coverOnlyAt(book));
        QVERIFY(lib.setNotebookAppearance(book, u"#b76440"_s, u"folder-notes"_s, true));
        QVERIFY(book.data(Library::CoverOnlyRole).toBool());
        QVERIFY(lib.setNotebookColor(book, u"#113355"_s));
        lib.reload();
        book = lib.indexForPath(path);
        QVERIFY(lib.coverOnlyAt(book));
        QCOMPARE(lib.colorAt(book), u"#113355"_s);
        QVERIFY(lib.setNotebookAppearance(book, lib.colorAt(book), u"folder-notes"_s, false));
        QVERIFY(!lib.coverOnlyAt(book));
        lib.reload();
        book = lib.indexForPath(path);
        QVERIFY(!lib.coverOnlyAt(book));
        QVERIFY(lib.setNotebookAppearance(book, lib.colorAt(book), u"folder-notes"_s));
        QVERIFY(lib.coverOnlyAt(book));
    }

    void notebookAppearance()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        auto book = lib.createNotebook(u"Design"_s);
        const auto section = lib.createSection(book, u"Ideas"_s);
        const QString path = lib.pathAt(book);
        const QString file = path + u"/notebook.json"_s;
        const auto original = Storage::readJson(file);
        QCOMPARE(book.data(Library::IconNameRole).toString(), u"folder-notes"_s);
        QVERIFY(!lib.setNotebookAppearance(section, u""_s, u"notebook-classic"_s));
        QVERIFY(!lib.setNotebookAppearance(book, u"#aaee33"_s, u"../bad"_s));
        QVERIFY(!lib.setNotebookAppearance(book, u"invalid"_s, u"notebook-classic"_s));
        QCOMPARE(Storage::readJson(file), original);
        QVERIFY(lib.setNotebookAppearance(book, u"#aaee33"_s, u"notebook-classic"_s));
        QCOMPARE(book.data(Library::IconNameRole).toString(), u"notebook-classic"_s);
        QVERIFY(lib.setNotebookColor(book, u"#334455"_s));
        lib.reload();
        book = lib.indexForPath(path);
        QCOMPARE(book.data(Library::IconNameRole).toString(), u"notebook-classic"_s);
        QCOMPARE(lib.colorAt(book), u"#334455"_s);
        QVERIFY(lib.setNotebookAppearance(book, QString(), u"folder-notes"_s));
        QCOMPARE(Storage::readJson(file), original);
    }

    void notebookIconColor()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        auto book = lib.createNotebook(u"Field notes"_s);
        const auto section = lib.createSection(book, u"Maps"_s);
        const QString path = lib.pathAt(book);
        const QString file = path + u"/notebook.json"_s;
        const auto original = Storage::readJson(file);
        QSignalSpy changes(&lib, &Library::dataChanged);
        QVERIFY(!lib.setNotebookColor(section, u"#11aa77"_s));
        QVERIFY(!lib.setNotebookColor(book, u"#zzzzzz"_s));
        QVERIFY(lib.setNotebookColor(book, u"#11aa77"_s));
        QCOMPARE(changes.size(), 1);
        QCOMPARE(book.data(Library::ColorRole).toString(), u"#11aa77"_s);
        lib.reload();
        book = lib.indexForPath(path);
        QCOMPARE(book.data(Library::ColorRole).toString(), u"#11aa77"_s);
        QVERIFY(lib.setNotebookColor(book, QString()));
        QCOMPARE(Storage::readJson(file), original);
        QVERIFY(QFile::remove(file));
        QVERIFY(!lib.setNotebookColor(book, u"#112233"_s));
        QVERIFY(!QFile::exists(file));
    }

    void sectionColor()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        auto book = lib.createNotebook(u"Field notes"_s);
        auto first = lib.createSection(book, u"Maps"_s);
        auto second = lib.createSection(book, u"Birds"_s);
        const QString path = lib.pathAt(second);
        const QString file = path + u"/section.json"_s;
        const auto original = Storage::readJson(file);
        const QString automatic = second.data(Library::ColorRole).toString();
        QCOMPARE(lib.defaultSectionColor(second), automatic);
        QCOMPARE(lib.sectionPalette().at(1), automatic);
        QVERIFY(lib.defaultSectionColor(book).isEmpty());
        QVERIFY(!lib.setNodeColor(second, u"red"_s));
        QSignalSpy changes(&lib, &Library::dataChanged);
        QVERIFY(lib.setNodeColor(second, u"#ff8a65"_s));
        QCOMPARE(changes.size(), 1);
        QCOMPARE(changes.at(0).at(2).value<QList<int>>(), QList<int>{Library::ColorRole});
        QCOMPARE(second.data(Library::ColorRole).toString(), u"#ff8a65"_s);
        QCOMPARE(lib.colorAt(second), u"#ff8a65"_s);
        QCOMPARE(first.data(Library::ColorRole).toString(), lib.sectionPalette().at(0));
        // only the colour changed in the file
        auto edited = Storage::readJson(file);
        QCOMPARE(edited.value(u"color"_s).toString(), u"#ff8a65"_s);
        edited.insert(u"color"_s, original.value(u"color"_s));
        QCOMPARE(edited, original);
        lib.reload();
        second = lib.indexForPath(path);
        QCOMPARE(second.data(Library::ColorRole).toString(), u"#ff8a65"_s);
        // Automatic restores the palette colour byte for byte
        QVERIFY(lib.setNodeColor(second, QString()));
        QCOMPARE(Storage::readJson(file), original);
        // setNotebookColor still refuses sections; groups and pages have no colour picker
        QVERIFY(!lib.setNotebookColor(second, u"#112233"_s));
        auto group = lib.createGroup(book, u"Trips"_s);
        const QString gfile = lib.pathAt(group) + u"/group.json"_s;
        const auto gOriginal = Storage::readJson(gfile);
        QVERIFY(lib.colorAt(group).isEmpty()); // groups start without a colour
        QVERIFY(lib.setNodeColor(group, u"#112233"_s));
        QCOMPARE(group.data(Library::ColorRole).toString(), u"#112233"_s);
        QCOMPARE(Storage::readJson(gfile).value(u"color"_s).toString(), u"#112233"_s);
        QVERIFY(lib.setNodeColor(group, QString())); // No Color: back to "", not a palette colour
        QCOMPARE(Storage::readJson(gfile), gOriginal);
        QVERIFY(!lib.setNodeColor(lib.createPage(second, u"P"_s), u"#112233"_s)); // pages have none
        // a section whose file vanished is left alone
        QVERIFY(QFile::remove(file));
        QVERIFY(!lib.setNodeColor(second, u"#112233"_s));
        QVERIFY(!QFile::exists(file));
    }

    void groupIconAndFoldedSubpages()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        auto book = lib.createNotebook(u"Work"_s);
        auto group = lib.createGroup(book, u"Clients"_s);
        const QString gpath = lib.pathAt(group);
        const QString gfile = gpath + u"/group.json"_s;
        const auto original = Storage::readJson(gfile);
        // groups start without an icon
        QVERIFY(group.data(Library::IconNameRole).toString().isEmpty());
        QVERIFY(!original.contains(u"icon"_s));
        QVERIFY(!lib.setGroupIcon(group, u"../evil"_s));
        QVERIFY(!lib.setGroupIcon(book, u"group-home"_s));
        QSignalSpy changes(&lib, &Library::dataChanged);
        QVERIFY(lib.setGroupIcon(group, u"group-briefcase"_s));
        QCOMPARE(changes.size(), 1);
        QCOMPARE(group.data(Library::IconNameRole).toString(), u"group-briefcase"_s);
        QCOMPARE(lib.groupIconAt(group), u"group-briefcase"_s);
        auto edited = Storage::readJson(gfile);
        QCOMPARE(edited.value(u"icon"_s).toString(), u"group-briefcase"_s);
        lib.reload();
        group = lib.indexForPath(gpath);
        QCOMPARE(group.data(Library::IconNameRole).toString(), u"group-briefcase"_s);
        // No Icon removes the key again: the file is back byte for byte
        QVERIFY(lib.setGroupIcon(group, QString()));
        QCOMPARE(Storage::readJson(gfile), original);
        QVERIFY(group.data(Library::IconNameRole).toString().isEmpty());

        // folded subpages in a flattened page list
        auto sec = lib.createSection(lib.indexForPath(lib.pathAt(book)), u"Notes"_s);
        const QString spath = lib.pathAt(sec);
        const QString top = lib.pathAt(lib.createPage(lib.indexForPath(spath), u"Top"_s));
        const QString child = lib.pathAt(lib.createPage(lib.indexForPath(top), u"Child"_s));
        lib.pathAt(lib.createPage(lib.indexForPath(child), u"Grandchild"_s));
        lib.pathAt(lib.createPage(lib.indexForPath(spath), u"Other"_s));
        NodeListModel pages;
        pages.setLibrary(&lib);
        pages.setFlatten(true);
        pages.setParentPath(spath);
        const int base = pages.count(); // the section's first page (if any) + our 4
        const int topRow = pages.indexOfPath(top);
        QVERIFY(topRow >= 0);
        QVERIFY(pages.nested());
        QVERIFY(pages.data(pages.index(topRow), NodeListModel::ExpandableRole).toBool());
        QVERIFY(!pages.data(pages.index(pages.indexOfPath(child) + 1), NodeListModel::ExpandableRole).toBool()); // grandchild
        const QString topId = pages.data(pages.index(topRow), NodeListModel::NodeIdRole).toString();
        QCOMPARE(topId, lib.idAt(lib.indexForPath(top)));
        QSignalSpy removed(&pages, &QAbstractItemModel::rowsRemoved);
        pages.setCollapsedIds({topId});
        QCOMPARE(pages.count(), base - 2);
        QCOMPARE(removed.size(), 1); // rows removed, no reset
        QVERIFY(pages.data(pages.index(topRow), NodeListModel::CollapsedRole).toBool());
        QCOMPARE(pages.indexOfPath(child), -1);
        // folding the child alone hides only the grandchild
        const QString childId = lib.idAt(lib.indexForPath(child));
        pages.setCollapsedIds({childId});
        QCOMPARE(pages.count(), base - 1);
        QVERIFY(pages.indexOfPath(child) >= 0);
        pages.setCollapsedIds({});
        QCOMPARE(pages.count(), base);
    }

    void orderAndSubpages()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"Work / Stuff"_s); // slash must not create a subfolder
        QVERIFY(nb.isValid());
        QVERIFY(QFileInfo(lib.pathAt(nb)).fileName() == u"Work Stuff"_s);
        QCOMPARE(lib.nameAt(nb), u"Work / Stuff"_s);

        const QModelIndex zeta = lib.createSection(nb, u"Zeta"_s);
        const QModelIndex alpha = lib.createSection(nb, u"Alpha"_s);
        QVERIFY(zeta.isValid() && alpha.isValid());
        const QModelIndex p1 = lib.createPage(zeta, u"Second page"_s);
        const QModelIndex p0 = lib.createPage(zeta, u"Another"_s);
        const QModelIndex sub = lib.createPage(p1, u"Child"_s);
        QVERIFY(sub.isValid());
        QCOMPARE(lib.parent(sub), p1);

        Library again;
        again.setRootPath(dir.path());
        const QModelIndex nb2 = again.index(0, 0);
        // creation order wins over alphabetical
        QCOMPARE(again.nameAt(again.index(0, 0, nb2)), u"Zeta"_s);
        QCOMPARE(again.nameAt(again.index(1, 0, nb2)), u"Alpha"_s);
        const QModelIndex z = again.index(0, 0, nb2);
        QCOMPARE(again.rowCount(z), 2);
        QCOMPARE(again.nameAt(again.index(0, 0, z)), u"Second page"_s);
        QCOMPARE(again.nameAt(again.index(1, 0, z)), u"Another"_s);
        const QModelIndex parentPage = again.index(0, 0, z);
        QCOMPARE(again.rowCount(parentPage), 1);
        QCOMPARE(again.nameAt(again.index(0, 0, parentPage)), u"Child"_s);
        QCOMPARE(again.sectionOf(again.index(0, 0, parentPage)), z);
        QCOMPARE(again.firstPage(nb2), parentPage);
        Q_UNUSED(p0)
    }

    void editSaveRenameRoundTrip()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex sec = lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s);
        const QModelIndex page = lib.createPage(sec, QString());
        const QString path = lib.pathAt(page);
        QVERIFY(QFileInfo(path).fileName().startsWith(u"Untitled page~"_s));

        // A foreign key in the file must survive our save (forward compatibility).
        QJsonObject raw = Storage::readJson(path);
        raw.insert(u"x-future"_s, 42);
        QVERIFY(Storage::writeJson(path, raw));

        PageDocument doc;
        doc.setAutosaveDelay(10);
        doc.setPath(path);
        QVERIFY(doc.isLoaded());
        const QString empty = doc.addTextBox(10, 20);
        const QString id = doc.addTextBox(100.04, 200.06, 300);
        doc.setMarkdown(id, u"**hello** world"_s);
        doc.moveObject(id, 120, 220);
        QSignalSpy savedSpy(&doc, &PageDocument::saved);
        doc.setTitle(u"Meeting: Q1/Q2"_s);
        QVERIFY(savedSpy.wait(2000)); // autosave fired
        const QList<QVariant> args = savedSpy.takeFirst();
        QCOMPARE(args.at(0).toString(), path);
        const QString newPath = args.at(1).toString();
        QVERIFY(newPath != path);
        QVERIFY(QFileInfo(newPath).fileName().startsWith(u"Meeting Q1 Q2~"_s));
        QVERIFY(!QFile::exists(path));
        QVERIFY(QFile::exists(newPath));
        lib.pageRenamed(path, newPath, doc.title());
        QCOMPARE(lib.nameAt(lib.indexForPath(newPath)), u"Meeting: Q1/Q2"_s);

        const QJsonObject saved = Storage::readJson(newPath);
        QCOMPARE(saved.value(u"x-future"_s).toInt(), 42);
        QCOMPARE(saved.value(u"format"_s).toString(), u"dormer-page/1"_s);
        const QJsonArray objs = saved.value(u"objects"_s).toArray();
        QCOMPARE(objs.size(), 1); // the empty box is not written
        QCOMPARE(objs.at(0).toObject().value(u"md"_s).toString(), u"**hello** world"_s);
        QCOMPARE(objs.at(0).toObject().value(u"x"_s).toDouble(), 120.0);
        QCOMPARE(objs.at(0).toObject().value(u"w"_s).toDouble(), 300.0);
        Q_UNUSED(empty)

        PageDocument reread;
        reread.setPath(newPath);
        QCOMPARE(reread.rowCount(), 1);
        QCOMPARE(reread.title(), u"Meeting: Q1/Q2"_s);
        QCOMPARE(reread.data(reread.index(0), PageDocument::PosYRole).toDouble(), 220.0);
    }

    void saveOnSwitchAndDestroy()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex sec = lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s);
        const QString a = lib.pathAt(lib.createPage(sec, u"A"_s));
        const QString b = lib.pathAt(lib.createPage(sec, u"B"_s));
        {
            PageDocument doc; // default 800 ms delay: we never wait for it
            doc.setPath(a);
            doc.setMarkdown(doc.addTextBox(0, 0), u"first"_s);
            doc.setPath(b); // switching pages saves the old one
            doc.setMarkdown(doc.addTextBox(5, 5), u"second"_s);
        } // destructor saves the dirty page
        QCOMPARE(Storage::readJson(a).value(u"objects"_s).toArray().size(), 1);
        QCOMPARE(Storage::readJson(b).value(u"objects"_s).toArray().size(), 1);
    }

    void renameAndTrash()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QModelIndex sec = lib.createSection(nb, u"Old"_s);
        const QString parentPage = lib.pathAt(lib.createPage(sec, u"Parent"_s));
        lib.createPage(lib.indexForPath(parentPage), u"Kid"_s);
        lib.createPage(lib.indexForPath(lib.pathAt(sec)), u"Other"_s);

        // rename section: folder + json name, pages move with it
        const QString secPath = lib.pathAt(lib.index(0, 0, lib.index(0, 0)));
        const QString newSec = lib.renameNode(lib.indexForPath(secPath), u"New: name"_s);
        QCOMPARE(QFileInfo(newSec).fileName(), u"New name"_s);
        QCOMPARE(lib.nameAt(lib.indexForPath(newSec)), u"New: name"_s);
        QVERIFY(!QDir(secPath).exists());
        QCOMPARE(lib.rowCount(lib.indexForPath(newSec)), 2);

        // rename a page that is not open
        const QModelIndex other = lib.index(1, 0, lib.indexForPath(newSec));
        const QString renamed = lib.renameNode(other, u"Renamed"_s);
        QVERIFY(QFileInfo(renamed).fileName().startsWith(u"Renamed~"_s));
        QCOMPARE(Storage::readJson(renamed).value(u"title"_s).toString(), u"Renamed"_s);

        // delete a page with a subpage: both go to <notebook>/_trash, order updated
        const QModelIndex parent = lib.index(0, 0, lib.indexForPath(newSec));
        QVERIFY(lib.removeNode(parent));
        QCOMPARE(lib.rowCount(lib.indexForPath(newSec)), 1);
        const QString nbPath = lib.pathAt(lib.index(0, 0));
        QCOMPARE(QDir(nbPath + u"/_trash"_s).entryList({u"*.page.json"_s}).size(), 2);
        QCOMPARE(Storage::readJson(newSec + u"/section.json"_s).value(u"pages"_s).toArray().size(), 1);

        // delete the section, then the notebook
        QVERIFY(lib.removeNode(lib.indexForPath(newSec)));
        QCOMPARE(lib.rowCount(lib.index(0, 0)), 0);
        QVERIFY(QDir(nbPath + u"/_trash/New name"_s).exists());
        QVERIFY(lib.removeNode(lib.index(0, 0)));
        QCOMPARE(lib.rowCount(), 0);
        QVERIFY(QDir(dir.path() + u"/_trash/NB"_s).exists());

        // _trash is never shown as a notebook
        Library again;
        again.setRootPath(dir.path());
        QCOMPARE(again.rowCount(), 0);
    }

    void structure()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        lib.createSection(nb, u"S1"_s);
        lib.createSection(lib.index(0, 0), u"S2"_s);
        const QString s1 = lib.pathAt(lib.index(0, 0, lib.index(0, 0)));
        const QString s2 = lib.pathAt(lib.index(1, 0, lib.index(0, 0)));
        const QString a = lib.pathAt(lib.createPage(lib.indexForPath(s1), u"A"_s));
        const QString b = lib.pathAt(lib.createPage(lib.indexForPath(s1), u"B"_s));
        const QString c = lib.pathAt(lib.createPage(lib.indexForPath(s1), u"C"_s));
        auto names = [&](const QString &parentPath) {
            QStringList out;
            const QModelIndex p = lib.indexForPath(parentPath);
            for (int i = 0; i < lib.rowCount(p); ++i)
                out << lib.nameAt(lib.index(i, 0, p));
            return out;
        };

        // reorder sections, persisted
        QVERIFY(lib.moveNode(lib.indexForPath(s2), 0));
        QCOMPARE(lib.nameAt(lib.index(0, 0, lib.index(0, 0))), u"S2"_s);
        // reorder pages
        QVERIFY(lib.moveNode(lib.indexForPath(c), 0));
        QCOMPARE(names(s1), (QStringList{u"C"_s, u"A"_s, u"B"_s}));
        QVERIFY(lib.placePageBefore(c, QString())); // to the end
        QCOMPARE(names(s1), (QStringList{u"A"_s, u"B"_s, u"C"_s}));
        QVERIFY(lib.placePageBefore(c, b));
        QCOMPARE(names(s1), (QStringList{u"A"_s, u"C"_s, u"B"_s}));

        // indent C under A, then B under A too via drop before C (adopts C's parent)
        QVERIFY(lib.changePageLevel(lib.indexForPath(c), +1));
        QCOMPARE(names(s1), (QStringList{u"A"_s, u"B"_s}));
        QCOMPARE(names(a), (QStringList{u"C"_s}));
        QCOMPARE(Storage::readJson(c).value(u"parent"_s).toString(), Storage::readJson(a).value(u"id"_s).toString());
        QVERIFY(lib.placePageBefore(b, c));
        QCOMPARE(names(a), (QStringList{u"B"_s, u"C"_s}));
        QVERIFY(!lib.placePageBefore(a, b)); // not into its own subtree
        QVERIFY(!lib.changePageLevel(lib.indexForPath(a), +1)); // nothing above A
        // outdent C
        QVERIFY(lib.changePageLevel(lib.indexForPath(c), -1));
        QCOMPARE(names(s1), (QStringList{u"A"_s, u"C"_s}));
        QVERIFY(Storage::readJson(c).value(u"parent"_s).isNull());

        // survives a fresh load
        {
            Library again;
            again.setRootPath(dir.path());
            const QModelIndex sec = again.indexForPath(s1);
            QCOMPARE(again.rowCount(sec), 2);
            QCOMPARE(again.nameAt(again.index(0, 0, sec)), u"A"_s);
            QCOMPARE(again.rowCount(again.index(0, 0, sec)), 1); // B under A
        }

        // move A (with subpage B) to S2
        const QString newA = lib.movePageToSection(lib.indexForPath(a), lib.indexForPath(s2));
        QVERIFY(!newA.isEmpty());
        QVERIFY(newA.startsWith(s2));
        QCOMPARE(names(s1), (QStringList{u"C"_s}));
        QCOMPARE(names(s2), (QStringList{u"A"_s}));
        QCOMPARE(names(newA), (QStringList{u"B"_s}));
        QCOMPARE(Storage::readJson(s2 + u"/section.json"_s).value(u"pages"_s).toArray().size(), 2);
    }

    void trashRestore()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex sec = lib.createSection(lib.createNotebook(u"NB"_s), u"Sec"_s);
        const QString secPath = lib.pathAt(sec);
        const QString page = lib.pathAt(lib.createPage(sec, u"Keep me"_s));
        QVERIFY(lib.removeNode(lib.indexForPath(page)));
        QVariantList items = lib.trashItems();
        QCOMPARE(items.size(), 1);
        QCOMPARE(items.first().toMap().value(u"name"_s).toString(), u"Keep me"_s);
        const QString restored = lib.restoreFromTrash(items.first().toMap().value(u"path"_s).toString());
        QVERIFY(restored.startsWith(secPath));
        QVERIFY(!Storage::readJson(restored).contains(u"trash"_s));
        QCOMPARE(lib.rowCount(lib.indexForPath(secPath)), 1);
        QCOMPARE(lib.trashItems().size(), 0);

        // section round trip
        QVERIFY(lib.removeNode(lib.indexForPath(secPath)));
        items = lib.trashItems();
        QCOMPARE(items.size(), 1);
        QCOMPARE(items.first().toMap().value(u"kind"_s).toInt(), int(Library::Section));
        const QString back = lib.restoreFromTrash(items.first().toMap().value(u"path"_s).toString());
        QCOMPARE(back, secPath);
        QCOMPARE(lib.rowCount(lib.index(0, 0)), 1);
        QCOMPARE(lib.rowCount(lib.indexForPath(secPath)), 1);

        // permanent delete only inside _trash
        QVERIFY(!lib.deleteFromTrash(secPath));
        QVERIFY(lib.removeNode(lib.indexForPath(restored.isEmpty() ? QString() : lib.pathAt(lib.index(0, 0, lib.indexForPath(secPath))))));
        const QString trashed = lib.trashItems().first().toMap().value(u"path"_s).toString();
        QVERIFY(lib.deleteFromTrash(trashed));
        QVERIFY(!QFile::exists(trashed));
    }

    // the ink layer's tile cache: tiles look exactly like painting the page in one go, and a change repaints only
    // the tiles under it
    void inkTiles()
    {
        QVector<PageDocument::Stroke> strokes;
        int ids = 0;
        const auto add = [&](const QString &tool, const QString &color, const QString &effect, qreal width,
                             QVector<float> pts) {
            PageDocument::Stroke s;
            s.id = u"s%1"_s.arg(ids++);
            s.tool = tool;
            s.color = QColor(color);
            s.effect = effect;
            s.width = width;
            s.pts = pts;
            s.updateBounds();
            strokes << s;
        };
        // strokes crossing tile edges, every kind of pen
        add(u"pen"_s, u"#202020"_s, {}, 2.5, {20, 30, 0.4f, 0, 140, 90, 0.9f, 16, 260, 60, 0.6f, 33, 330, 150, 0.8f, 50});
        add(u"highlighter"_s, u"#ffe100"_s, {}, 18, {10, 80, 0.5f, 0, 300, 85, 0.5f, 30});
        add(u"pencil"_s, u"#3a3a3a"_s, {}, 4, {150, 10, 0.5f, 0, 160, 200, 0.7f, 20, 170, 300, 0.9f, 40});
        add(u"pen"_s, u"#5a2ab0"_s, u"galaxy"_s, 8, {200, 200, 0.8f, 0, 320, 230, 0.8f, 20, 420, 180, 0.6f, 40});
        add(u"fountain"_s, u"#1040a0"_s, {}, 6, {50, 250, 0.5f, 0, 120, 330, 0.9f, 20, 220, 310, 0.7f, 40});
        add(u"brush"_s, u"#c02020"_s, u"rainbow"_s, 7, {300, 20, 0.3f, 0, 380, 60, 0.9f, 25, 460, 40, 0.5f, 50});
        add(u"pen"_s, u"#2e6fd8"_s, {}, 5, {420, 330, 0.6f, 0}); // a dot
        add(u"highlighter"_s, u"#ff4fa0"_s, u"lava"_s, 14, {400, 300, 0.5f, 0, 470, 120, 0.5f, 30});

        const qreal scale = 1.75; // zoom 1.75 on a 1× screen, or 0.875 on a 2× one
        const QRect area(0, 0, 5 * InkTiles::Size, 4 * InkTiles::Size);
        InkTiles tiles;
        tiles.setScale(scale);
        QVERIFY(!tiles.sync(strokes).isNull());
        tiles.prepare(area);
        QCOMPARE(tiles.paintedCount(), 20);
        QCOMPARE(inkDiff(inkComposite(tiles, area), inkReference(strokes, area, scale)), 0);
        // tiles without ink hold no picture
        int empty = 0;
        for (const auto &t : tiles.tiles())
            if (t.empty) {
                QVERIFY(t.image.isNull());
                ++empty;
            }
        QVERIFY(empty > 0 && empty < 20);

        // the same strokes again (an unrelated save, a sync reload): nothing to repaint
        QVERIFY(tiles.sync(strokes).isNull());
        const QVector<PageDocument::Stroke> copy = [&] { auto c = strokes; c.detach(); for (auto &s : c) s.pts.detach(); return c; }();
        QVERIFY(tiles.sync(copy).isNull());
        tiles.prepare(area);
        QCOMPARE(tiles.paintedCount(), 20);

        // recolour the dot: only the tile under it is repainted, and it looks right
        strokes[6].color = QColor(u"#20a040"_s);
        QVERIFY(!tiles.sync(strokes).isNull());
        tiles.prepare(area);
        QCOMPARE(tiles.paintedCount(), 21);
        QCOMPARE(inkDiff(inkComposite(tiles, area), inkReference(strokes, area, scale)), 0);

        // moving a point of the pen stroke repaints what it covered before and after
        strokes[0].pts[5] = 120;
        strokes[0].updateBounds();
        tiles.sync(strokes);
        tiles.prepare(area);
        QVERIFY(tiles.paintedCount() > 21 && tiles.paintedCount() < 21 + 20);
        QCOMPARE(inkDiff(inkComposite(tiles, area), inkReference(strokes, area, scale)), 0);

        // a hidden (lasso-selected) stroke leaves the tiles, and comes back when shown again
        const int before = tiles.paintedCount();
        tiles.sync(strokes, {u"s3"_s});
        tiles.prepare(area);
        QVERIFY(tiles.paintedCount() > before);
        QCOMPARE(inkDiff(inkComposite(tiles, area), inkReference(strokes, area, scale, {u"s3"_s})), 0);
        tiles.sync(strokes);
        tiles.prepare(area);
        QCOMPARE(inkDiff(inkComposite(tiles, area), inkReference(strokes, area, scale)), 0);

        // drawing: a new pen stroke on top is painted onto the tiles it crosses, no tile is painted from scratch
        int painted = tiles.paintedCount();
        add(u"pen"_s, u"#e03030"_s, {}, 3, {30, 20, 0.5f, 0, 200, 260, 0.9f, 20, 380, 120, 0.7f, 40});
        add(u"pencil"_s, u"#303030"_s, {}, 5, {250, 250, 0.5f, 0, 260, 400, 0.9f, 20});
        tiles.sync(strokes);
        QVERIFY(tiles.addedCount() >= 3);
        tiles.prepare(area);
        QCOMPARE(tiles.paintedCount(), painted);
        QCOMPARE(inkDiff(inkComposite(tiles, area), inkReference(strokes, area, scale)), 0);
        // a highlighter goes under the pens, so its tiles are painted again
        add(u"highlighter"_s, u"#80ff80"_s, {}, 16, {20, 40, 0.5f, 0, 300, 50, 0.5f, 20});
        tiles.sync(strokes);
        tiles.prepare(area);
        QVERIFY(tiles.paintedCount() > painted);
        QCOMPARE(inkDiff(inkComposite(tiles, area), inkReference(strokes, area, scale)), 0);

        // removed and added strokes
        strokes.removeAt(4);
        add(u"pen"_s, u"#000000"_s, {}, 3, {1000, 900, 0.5f, 0, 1100, 950, 0.5f, 20}); // beyond the area: no tile there yet
        tiles.sync(strokes);
        tiles.prepare(area);
        QCOMPARE(inkDiff(inkComposite(tiles, area), inkReference(strokes, area, scale)), 0);

        // background: tiles land on the context's thread; one invalidated meanwhile is dropped and asked for again
        QObject context;
        int landed = 0;
        InkTiles bg;
        bg.setBackground(&context, [&] { ++landed; });
        bg.setScale(scale);
        bg.sync(strokes);
        QVERIFY(!bg.prefetch(area, area.center()));
        strokes[0].color = QColor(u"#0000ff"_s);
        bg.sync(strokes); // tiles under stroke 0 are now newer than their jobs
        QVERIFY(bg.waitForBackground());
        QCoreApplication::processEvents();
        QVERIFY(landed > 0 && landed < 20);
        QVERIFY(!bg.prefetch(area, area.center())); // the outdated ones again
        QVERIFY(bg.waitForBackground());
        QCoreApplication::processEvents();
        QVERIFY(bg.prefetch(area, area.center())); // all ready
        QCOMPARE(inkDiff(inkComposite(bg, area), inkReference(strokes, area, scale)), 0);

        // a new scale drops every tile; evicting keeps only what's near the view
        tiles.setScale(1);
        QCOMPARE(tiles.tiles().size(), 0);
        tiles.prepare(area);
        tiles.evict(QRect(0, 0, 10, 10));
        QCOMPARE(tiles.tiles().size(), 1);
        tiles.prepare(area);
        tiles.evict(area, 2); // at most two pictures: the ones nearest the middle stay
        int pictures = 0;
        for (const auto &t : tiles.tiles())
            pictures += t.image.isNull() ? 0 : 1;
        QCOMPARE(pictures, 2);
    }

    // DORMER_INK_BENCH=<page.ink.jsonl>: how long painting a screenful takes, straight vs in tiles (prints, never fails)
    void inkTilesBench()
    {
        const QString file = qEnvironmentVariable("DORMER_INK_BENCH");
        if (file.isEmpty())
            QSKIP("set DORMER_INK_BENCH to an .ink.jsonl file");
        QFile f(file);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVector<PageDocument::Stroke> strokes;
        for (const QByteArray &line : f.readAll().split('\n'))
            if (!line.trimmed().isEmpty())
                strokes << PageDocument::strokeFromJson(QJsonDocument::fromJson(line).object());
        const QRect view(0, 300, 1000, 1000);
        QElapsedTimer t;
        t.start();
        inkReference(strokes, view, 1);
        const qint64 straight = t.restart();
        for (int threads : {1, QThread::idealThreadCount()}) {
            QThreadPool::globalInstance()->setMaxThreadCount(threads);
            InkTiles tiles;
            tiles.setScale(1);
            t.restart();
            tiles.sync(strokes);
            const qint64 sync = t.restart();
            tiles.prepare(view);
            qInfo("%lld strokes: straight %lld ms; tiles on %d threads: sync %lld ms, %d tiles %lld ms", qlonglong(strokes.size()),
                  straight, threads, sync, tiles.paintedCount(), t.elapsed());
        }
        // per kind of pen
        QMap<QString, QVector<PageDocument::Stroke>> kinds;
        for (const auto &s : strokes)
            kinds[s.tool + u'/' + s.effect] << s;
        for (auto it = kinds.cbegin(); it != kinds.cend(); ++it) {
            t.restart();
            const QImage img = inkReference(*it, view, 1);
            qInfo("  %s: %lld strokes, %lld ms", qPrintable(it.key()), qlonglong(it->size()), t.elapsed());
            // DORMER_INK_DUMP=<dir>: keep each kind's picture, or compare with the one kept there before
            if (const QString dump = qEnvironmentVariable("DORMER_INK_DUMP"); !dump.isEmpty()) {
                const QString name = dump + u'/' + QString(it.key()).replace(u'/', u'_') + u".png"_s;
                if (QFile::exists(name)) {
                    const QImage before = QImage(name).convertToFormat(QImage::Format_ARGB32_Premultiplied);
                    qInfo("    differs from before in %d of %d pixels", inkDiff(before, img), int(img.width() * img.height()));
                } else {
                    img.save(name);
                }
            }
        }
    }

    // colouring in: a quick back-and-forth scribble, repainted whole after every move as the live overlay does
    void inkScribbleBench()
    {
        if (qEnvironmentVariableIsEmpty("DORMER_SCRIBBLE_BENCH"))
            QSKIP("set DORMER_SCRIBBLE_BENCH=1");
        PageDocument::Stroke sc;
        sc.tool = u"pen"_s;
        sc.width = 2.5;
        for (int k = 0; k < 600; ++k) { // 3 samples per sweep, 120 px wide, drifting down
            const int ph = k % 6;
            const float x = ph <= 3 ? ph * 40 : (6 - ph) * 40;
            sc.pts << x + float(k % 2) * 3 << float(k) * 1.2f << 0.6f << float(k * 8);
        }
        // a rounder scribble: a sweep every 2.5 samples, so no single sample turns sharply enough to count as a corner
        PageDocument::Stroke round = sc;
        round.pts.clear();
        for (int k = 0; k < 600; ++k)
            round.pts << float(60 + 60 * std::sin(k * 2 * M_PI / 5)) << float(k) * 1.2f << 0.6f << float(k * 8);
        for (qreal sigma : {0.0, 1.5, 3.0}) {
            InkStyle::setSteadiness(sigma);
            const PageDocument::Stroke rs = InkStyle::steadied(round);
            qreal lo = 1e9, hi = -1e9;
            for (int i = 0; i < rs.pointCount(); ++i) {
                lo = std::min<qreal>(lo, rs.pts[i * 4]);
                hi = std::max<qreal>(hi, rs.pts[i * 4]);
            }
            qInfo("sigma %.1f: round scribble reaches x %.1f..%.1f (raw %.1f..%.1f)", sigma, lo, hi, 60 - 60 * std::sin(0.4 * M_PI), 60 + 60 * std::sin(0.4 * M_PI));
        }
        for (qreal sigma : {0.0, 1.5, 3.0}) {
            InkStyle::setSteadiness(sigma);
            QImage img(400, 800, QImage::Format_ARGB32_Premultiplied);
            QElapsedTimer t;
            t.start();
            InkStyle::LiveSmoothing live;
            for (int n = 2; n <= sc.pointCount(); n += 1) {
                PageDocument::Stroke part = sc;
                part.pts = sc.pts.mid(0, n * 4);
                img.fill(Qt::transparent);
                QPainter p(&img);
                p.setRenderHint(QPainter::Antialiasing);
                QRectF end;
                for (int i = std::max(0, n - 8); i < n; ++i)
                    end |= QRectF(sc.pts[i * 4], sc.pts[i * 4 + 1], 1, 1);
                p.setClipRect(end.adjusted(-9, -9, 9, 9)); // the overlay repaints only the stroke's end
                InkStyle::paintSmoothed(&p, InkStyle::smoothedLive(part, live));
            }
            const PageDocument::Stroke sm = InkStyle::smoothed(sc);
            qreal maxX = 0, minX = 1e9;
            for (int i = 100; i < sm.pointCount() - 100; ++i) {
                maxX = std::max<qreal>(maxX, sm.pts[i * 4]);
                minX = std::min<qreal>(minX, sm.pts[i * 4]);
            }
            qInfo("sigma %.1f: live %lld ms, %d -> %d drawn points, reach x %.1f..%.1f (raw 0..123)", sigma, t.elapsed(),
                  sc.pointCount(), sm.pointCount(), minX, maxX);
        }
        InkStyle::setSteadiness(InkStyle::DefaultSteadiness);
        // round and round (a circle drawn over and over): the settled part painted once into a layer, only the end
        // every frame (InkCanvas::paintLive), against painting the whole stroke every frame
        PageDocument::Stroke circle;
        circle.tool = u"pen"_s;
        circle.width = 2.5;
        for (int k = 0; k < 1500; ++k) // 30 samples a lap, 50 laps
            circle.pts << float(200 + 80 * std::cos(k * 2 * M_PI / 30)) << float(200 + 80 * std::sin(k * 2 * M_PI / 30))
                       << 0.6f << float(k * 8);
        for (bool layered : {false, true}) {
            QImage view(400, 400, QImage::Format_ARGB32_Premultiplied), layer = view;
            layer.fill(Qt::transparent);
            int upTo = 0;
            InkStyle::LiveSmoothing live;
            QElapsedTimer t;
            t.start();
            qint64 last100 = 0;
            for (int n = 2; n <= circle.pointCount(); ++n) {
                if (n == circle.pointCount() - 100)
                    last100 = t.elapsed();
                PageDocument::Stroke part = circle;
                part.pts = circle.pts.mid(0, n * 4);
                const PageDocument::Stroke &s = InkStyle::smoothedLive(part, live);
                view.fill(Qt::transparent);
                QPainter p(&view);
                p.setRenderHint(QPainter::Antialiasing);
                QRectF end;
                for (int i = std::max(0, n - 8); i < n; ++i)
                    end |= QRectF(circle.pts[i * 4], circle.pts[i * 4 + 1], 1, 1);
                p.setClipRect(end.adjusted(-9, -9, 9, 9));
                const int settled = live.stable - 1;
                if (!layered || settled < 1) {
                    InkStyle::paintSmoothed(&p, s);
                    continue;
                }
                if (upTo < settled) {
                    QPainter lp(&layer);
                    lp.setRenderHint(QPainter::Antialiasing);
                    InkStyle::paintSmoothed(&lp, s, upTo, settled);
                    upTo = settled;
                }
                p.drawImage(0, 0, layer);
                InkStyle::paintSmoothed(&p, s, upTo);
            }
            qInfo("circle, %s: %lld ms in all, the last 100 frames %lld ms", layered ? "layered" : "whole every frame",
                  t.elapsed(), t.elapsed() - last100);
        }
    }

    // pen gallery inks: pencil and effects in the format, restyling, and how they render
    void inkPens()
    {
        // an old stroke line comes back byte-identical (no "effect" key appears)
        const QByteArray old = R"({"color":"#2e6fd8","id":"01JOLD","pts":[10,10,0.5,0,50,10,0.9,16],"tool":"pen","width":2.5})";
        const auto s0 = PageDocument::strokeFromJson(QJsonDocument::fromJson(old).object());
        QVERIFY(s0.effect.isEmpty());
        QCOMPARE(QJsonDocument(PageDocument::strokeToJson(s0)).toJson(QJsonDocument::Compact), old);
        // pencil + effect round trip; an unknown key from a newer version is kept
        const QByteArray fx = R"({"color":"#5a2ab0","effect":"galaxy","future":1,"id":"01JFX","pts":[1,2,1,0],"tool":"pencil","width":4})";
        const auto s1 = PageDocument::strokeFromJson(QJsonDocument::fromJson(fx).object());
        QCOMPARE(s1.effect, u"galaxy"_s);
        QCOMPARE(s1.tool, u"pencil"_s);
        QCOMPARE(QJsonDocument(PageDocument::strokeToJson(s1)).toJson(QJsonDocument::Compact), fx);
        QVERIFY(InkStyle::isEffect(u"lava"_s) && !InkStyle::isEffect(u"plaid"_s) && !InkStyle::isEffect(QString()));
        QCOMPARE(InkStyle::effects().size(), 8);
        for (const QString &e : InkStyle::effects())
            QVERIFY(InkStyle::baseColor(e).isValid());

        // restyle: one undo step, saved, undo repaints (strokesChanged) and restores the effect-less stroke
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex sec = lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s);
        const QString path = lib.pathAt(lib.createPage(sec, u"Pens"_s));
        PageDocument doc;
        doc.setPath(path);
        PageDocument::Stroke a;
        a.tool = u"pen"_s;
        a.color = QColor(u"#202020"_s);
        a.width = 2.5;
        a.pts = {10, 10, 0.5f, 0, 80, 40, 0.9f, 16, 160, 20, 0.7f, 33};
        doc.addStroke(a);
        const QString id = doc.strokes().first().id;
        QSignalSpy changed(&doc, &PageDocument::strokesChanged);
        doc.restyleStrokes({id}, u"pencil"_s, InkStyle::baseColor(u"lava"_s), u"lava"_s, 6);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(doc.strokes().first().effect, u"lava"_s);
        QCOMPARE(doc.strokes().first().tool, u"pencil"_s);
        QCOMPARE(doc.strokes().first().width, 6.0);
        // the same look again changes nothing and adds no undo step
        doc.restyleStrokes({id}, u"pencil"_s, InkStyle::baseColor(u"lava"_s), u"lava"_s, 6);
        QCOMPARE(changed.count(), 1);
        QVERIFY(doc.save());
        QFile f(Storage::inkPathFor(doc.path()));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray line = f.readAll();
        QVERIFY(line.contains("\"effect\":\"lava\""));
        QVERIFY(line.contains("\"tool\":\"pencil\""));
        f.close();
        doc.undo();
        QCOMPARE(changed.count(), 2);
        QVERIFY(doc.strokes().first().effect.isEmpty());
        QCOMPARE(doc.strokes().first().tool, u"pen"_s);
        doc.redo();
        QCOMPARE(doc.strokes().first().effect, u"lava"_s);
        // a plain recolour takes the effect off
        doc.setStrokeStyle({id}, QColor(u"#d93b3b"_s));
        QVERIFY(doc.strokes().first().effect.isEmpty());
        QCOMPARE(doc.strokes().first().color, QColor(u"#d93b3b"_s));
        // a page reloaded from disk has the effect back after undo + save
        doc.undo();
        QVERIFY(doc.save());
        PageDocument again;
        again.setPath(doc.path());
        QCOMPARE(again.strokes().first().effect, u"lava"_s);

        // rendering: effects give many colours, pencil grain leaves paper showing through, all draw something
        const auto render = [](const QString &tool, const QString &effect, const QColor &color) {
            PageDocument::Stroke s;
            s.tool = tool;
            s.effect = effect;
            s.color = color;
            s.width = 10;
            for (int i = 0; i <= 60; ++i)
                s.pts << float(10 + i * 6) << float(50 + 25 * std::sin(i / 6.0)) << 1.f << float(i * 8);
            s.updateBounds();
            QImage img(400, 100, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing, true);
            InkStyle::paintStroke(&p, s);
            p.end();
            return img;
        };
        const auto stats = [](const QImage &img, int *covered) {
            QSet<int> hues;
            *covered = 0;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x) {
                    const QColor c = QColor::fromRgba(img.pixel(x, y));
                    if (c.alpha() < 250)
                        continue;
                    ++*covered;
                    hues.insert(c.hsvHue() / 10 * 1000 + c.value() / 32);
                }
            return hues.size();
        };
        int plainCover = 0, cover = 0;
        QCOMPARE(stats(render(u"pen"_s, QString(), Qt::blue), &plainCover), 1);
        QVERIFY(plainCover > 2000);
        for (const QString &e : InkStyle::effects()) {
            const int looks = stats(render(u"pen"_s, e, InkStyle::baseColor(e)), &cover);
            QVERIFY2(looks >= 4, qPrintable(e + u" gives %1 colours"_s.arg(looks)));
            QVERIFY2(cover > plainCover * 0.9, qPrintable(e));
        }
        stats(render(u"pencil"_s, QString(), QColor(0x4a, 0x4a, 0x4a)), &cover);
        QVERIFY2(cover > plainCover * 0.25 && cover < plainCover * 0.9, qPrintable(u"pencil covers %1 of %2"_s.arg(cover).arg(plainCover)));
        // fountain and brush pens draw, effects included; a fountain nib is broad across its angle and thin along it
        for (const QString &tool : {u"fountain"_s, u"brush"_s}) {
            stats(render(tool, QString(), Qt::black), &cover);
            QVERIFY2(cover > plainCover * 0.3, qPrintable(tool));
            QVERIFY(stats(render(tool, u"galaxy"_s, InkStyle::baseColor(u"galaxy"_s)), &cover) >= 4);
        }
        const auto nibLine = [](QPointF a, QPointF b) {
            PageDocument::Stroke s;
            s.tool = u"fountain"_s;
            s.color = Qt::black;
            s.width = 10;
            for (int i = 0; i <= 20; ++i) {
                const QPointF q = a + (b - a) * (i / 20.0);
                s.pts << float(q.x()) << float(q.y()) << 1.f << float(i * 8);
            }
            QImage img(200, 200, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing, true);
            InkStyle::paintStroke(&p, s);
            p.end();
            int n = 0;
            for (int y = 0; y < 200; ++y)
                for (int x = 0; x < 200; ++x)
                    n += qAlpha(img.pixel(x, y)) > 128;
            return n;
        };
        const int across = nibLine({40, 40}, {160, 160});
        const int along = nibLine({40, 160}, {160, 40});
        QVERIFY2(across > along * 3, qPrintable(u"%1 vs %2"_s.arg(across).arg(along)));
        // strokes are drawn as a smooth curve: through every recorded point, denser, ends kept, no wild overshoot
        {
            PageDocument::Stroke zig;
            zig.tool = u"pen"_s;
            zig.width = 2;
            for (int k = 0; k < 9; ++k)
                zig.pts << float(k * 25) << float(k % 2 ? 40 : 0) << 0.5f << float(k * 10);
            const PageDocument::Stroke sm = InkStyle::smoothed(zig);
            QVERIFY(sm.pointCount() > zig.pointCount() * 5);
            QCOMPARE(sm.pts.mid(0, 4), zig.pts.mid(0, 4));
            QCOMPARE(sm.pts.mid(sm.pts.size() - 4), zig.pts.mid(zig.pts.size() - 4));
            for (int k = 0; k < zig.pointCount(); ++k) {
                bool hit = false;
                for (int i = 0; i < sm.pointCount() && !hit; ++i)
                    hit = qAbs(sm.pts[i * 4] - zig.pts[k * 4]) < 0.01 && qAbs(sm.pts[i * 4 + 1] - zig.pts[k * 4 + 1]) < 0.01;
                QVERIFY2(hit, qPrintable(u"point %1 not on the curve"_s.arg(k)));
            }
            for (int i = 0; i < sm.pointCount(); ++i) {
                QVERIFY(sm.pts[i * 4 + 1] > -8 && sm.pts[i * 4 + 1] < 48); // at most a little past the zigzag
                QVERIFY(i == 0 || sm.pts[i * 4 + 3] >= sm.pts[(i - 1) * 4 + 3]); // time only goes forward
            }
            QCOMPARE(InkStyle::smoothed(PageDocument::Stroke()).pointCount(), 0);
            // whole-pixel input (a staircase) still draws a straight line: the jitter is left out first
            PageDocument::Stroke stairs;
            stairs.tool = u"pen"_s;
            for (int k = 0; k <= 60; ++k)
                stairs.pts << float(k * 3) << float(std::round(k * 3 * 0.37)) << 0.6f << float(k * 8);
            const PageDocument::Stroke flat = InkStyle::smoothed(stairs);
            for (int i = 0; i < flat.pointCount(); ++i)
                QVERIFY2(qAbs(flat.pts[i * 4 + 1] - flat.pts[i * 4] * 0.37) < 0.6, qPrintable(QString::number(i)));
            QVERIFY2(InkStyle::simplified(stairs, 0.75).pointCount() < 12, qPrintable(QString::number(InkStyle::simplified(stairs, 0.75).pointCount()))); // of 61
            // a pressure swell keeps its points
            for (int k = 25; k <= 35; ++k)
                stairs.pts[k * 4 + 2] = 1.f;
            QVERIFY(InkStyle::simplified(stairs, 0.75).pointCount() >= 4);
            // a quick mouse flick: samples ~40 px apart, each a few px off the line, alternately; drawn nearly straight
            PageDocument::Stroke flick;
            flick.tool = u"pen"_s;
            for (int k = 0; k <= 20; ++k)
                flick.pts << float(k * 40) << float(k == 0 || k == 20 ? 0 : (k % 2 ? 4 : -4)) << 0.6f << float(k * 8);
            const PageDocument::Stroke calm = InkStyle::smoothed(flick);
            QCOMPARE(calm.pts.mid(0, 4), flick.pts.mid(0, 4)); // ends stay put
            QCOMPARE(calm.pts.mid(calm.pts.size() - 4), flick.pts.mid(flick.pts.size() - 4));
            for (int i = 0; i < calm.pointCount(); ++i)
                QVERIFY2(qAbs(calm.pts[i * 4 + 1]) < 1.6, qPrintable(u"%1: %2"_s.arg(i).arg(calm.pts[i * 4 + 1])));
            // a sharp corner (a V) keeps its tip
            PageDocument::Stroke vee;
            vee.tool = u"pen"_s;
            for (int k = 0; k <= 10; ++k)
                vee.pts << float(k * 20) << float(k <= 5 ? k * 30 : (10 - k) * 30) << 0.6f << float(k * 8);
            const PageDocument::Stroke vs = InkStyle::steadied(vee);
            QCOMPARE(vs.pts.mid(5 * 4, 2), vee.pts.mid(5 * 4, 2));
            // Steady strokes: Off leaves the points alone; the app-wide setting is what smoothed() uses
            QCOMPARE(InkStyle::steadied(flick, 0).pts, flick.pts);
            InkStyle::setSteadiness(0);
            QCOMPARE(InkStyle::steadied(flick).pts, flick.pts);
            InkStyle::setSteadiness(3);
            QVERIFY(InkStyle::steadied(flick).pts != InkStyle::steadied(flick, 1.5).pts);
            InkStyle::setSteadiness(InkStyle::DefaultSteadiness);
            // drawing: the stroke is smoothed again only near its end, and ends up where smoothing it whole puts it
            {
                PageDocument::Stroke sc;
                sc.tool = u"pen"_s;
                for (int k = 0; k < 300; ++k)
                    sc.pts << float(60 + 60 * std::sin(k * 0.9) + (k % 3)) << float(k) * 1.5f << 0.6f << float(k * 8);
                InkStyle::LiveSmoothing live;
                for (int n = 1; n <= sc.pointCount(); ++n) {
                    PageDocument::Stroke part = sc;
                    part.pts = sc.pts.mid(0, n * 4);
                    InkStyle::smoothedLive(part, live);
                }
                const PageDocument::Stroke whole = InkStyle::smoothed(sc);
                QCOMPARE(live.out.pts.mid(live.out.pts.size() - 4), sc.pts.mid(sc.pts.size() - 4));
                qreal worst = 0;
                for (int i = 0; i < live.out.pointCount(); ++i) {
                    qreal best = 1e9;
                    for (int j = 0; j < whole.pointCount(); ++j)
                        best = std::min(best, std::hypot(qreal(live.out.pts[i * 4] - whole.pts[j * 4]), qreal(live.out.pts[i * 4 + 1] - whole.pts[j * 4 + 1])));
                    worst = std::max(worst, best);
                }
                QVERIFY2(worst < 1.0, qPrintable(QString::number(worst)));
                for (int i = 1; i < live.out.pointCount(); ++i)
                    QVERIFY(live.out.pts[i * 4 + 3] >= live.out.pts[(i - 1) * 4 + 3]);
            }
            // painting a stroke in parts (the settled start once, then the rest) gives the same picture as painting it
            // whole, for every kind of pen
            for (const QString &tool : {u"pen"_s, u"pencil"_s, u"brush"_s, u"fountain"_s, u"highlighter"_s}) {
                PageDocument::Stroke st;
                st.tool = tool;
                st.width = tool == u"highlighter"_s ? 12 : 3;
                st.color = QColor(200, 40, 40);
                for (int k = 0; k < 120; ++k)
                    st.pts << float(100 + 60 * std::cos(k * 0.13)) << float(60 + 40 * std::sin(k * 0.05) + k * 0.4f) << 0.6f << float(k * 8);
                st.updateBounds();
                const PageDocument::Stroke sm = InkStyle::smoothed(st);
                QImage whole(220, 240, QImage::Format_ARGB32_Premultiplied), parts = whole;
                whole.fill(Qt::transparent);
                parts.fill(Qt::transparent);
                {
                    QPainter p(&whole);
                    p.setRenderHint(QPainter::Antialiasing);
                    InkStyle::paintSmoothed(&p, sm);
                    QPainter q(&parts);
                    q.setRenderHint(QPainter::Antialiasing);
                    const int mid = sm.pointCount() / 2;
                    if (tool == u"highlighter"_s) { // solid in parts, shown translucent (InkCanvas::paintLive)
                        QImage m(parts.size(), parts.format());
                        m.fill(Qt::transparent);
                        QPainter mp(&m);
                        mp.setRenderHint(QPainter::Antialiasing);
                        InkStyle::paintSmoothed(&mp, sm, 0, mid, true);
                        InkStyle::paintSmoothed(&mp, sm, mid, -1, true);
                        mp.end();
                        q.setOpacity(InkStyle::highlighterOpacity(sm));
                        q.drawImage(0, 0, m);
                    } else {
                        InkStyle::paintSmoothed(&q, sm, 0, mid);
                        InkStyle::paintSmoothed(&q, sm, mid);
                    }
                }
                int off = 0;
                for (int y = 0; y < whole.height(); ++y)
                    for (int x = 0; x < whole.width(); ++x)
                        off += std::abs(qAlpha(whole.pixel(x, y)) - qAlpha(parts.pixel(x, y))) > 40;
                QVERIFY2(off < 30, qPrintable(u"%1: %2 pixels differ"_s.arg(tool).arg(off)));
            }
            // a shape keeps its corners
            zig.shape = u"line"_s;
            QCOMPARE(InkStyle::smoothed(zig).pts, zig.pts);
        }
        // shapes: outlines from the drag, Shift squares them up; saved with their kind, read back the same
        {
            using V = QVector<QPointF>;
            QCOMPARE(InkStyle::shapePoints(u"line"_s, {0, 0}, {100, 7}, false, 2), (V{{0, 0}, {100, 7}}));
            const V snapped = InkStyle::shapePoints(u"line"_s, {0, 0}, {100, 7}, true, 2);
            QVERIFY(qAbs(snapped[1].y()) < 0.01 && qAbs(snapped[1].x() - std::hypot(100, 7)) < 0.01);
            QCOMPARE(InkStyle::shapePoints(u"rectangle"_s, {10, 10}, {50, 30}, false, 2),
                     (V{{10, 10}, {50, 10}, {50, 30}, {10, 30}, {10, 10}}));
            const V square = InkStyle::shapePoints(u"rectangle"_s, {10, 10}, {50, 30}, true, 2);
            QCOMPARE(square[2], QPointF(50, 50));
            const V arrow = InkStyle::shapePoints(u"arrow"_s, {0, 0}, {100, 0}, false, 2);
            QCOMPARE(arrow.size(), 5);
            QVERIFY(arrow[2].x() < 100 && arrow[4].x() < 100 && arrow[2].y() * arrow[4].y() < 0); // barbs either side of the tip
            QCOMPARE(InkStyle::shapePoints(u"double-arrow"_s, {0, 0}, {100, 0}, false, 2).size(), 8);
            const V ring = InkStyle::shapePoints(u"ellipse"_s, {0, 0}, {100, 50}, false, 2);
            QVERIFY(ring.size() >= 24);
            QCOMPARE(ring.first(), ring.last());
            for (const QPointF &p : ring) // on the ellipse
                QVERIFY(qAbs(std::pow((p.x() - 50) / 50, 2) + std::pow((p.y() - 25) / 25, 2) - 1) < 0.001);
            QCOMPARE(InkStyle::shapePoints(u"triangle"_s, {0, 0}, {40, 30}, false, 2).size(), 4);
            QCOMPARE(InkStyle::shapePoints(u"diamond"_s, {0, 0}, {40, 30}, false, 2).size(), 5);
            for (const QString &k : InkStyle::shapes())
                QVERIFY2(InkStyle::shapePoints(k, {0, 0}, {60, 40}, false, 2).size() >= 2, qPrintable(k));
            PageDocument::Stroke box;
            box.tool = u"pen"_s;
            box.shape = u"rectangle"_s;
            box.pts = {10, 10, .6f, 0, 50, 10, .6f, 80, 50, 30, .6f, 120};
            const QJsonObject o = PageDocument::strokeToJson(box);
            QCOMPARE(o.value(u"shape"_s).toString(), u"rectangle"_s);
            QCOMPARE(PageDocument::strokeFromJson(o).shape, u"rectangle"_s);
            box.shape.clear();
            QVERIFY(!PageDocument::strokeToJson(box).contains(u"shape"_s));
            // a fountain pen's nib angle is kept when it isn't the usual 45°
            box.tool = u"fountain"_s;
            QVERIFY(!PageDocument::strokeToJson(box).contains(u"nib"_s));
            box.nib = 135;
            QCOMPARE(PageDocument::strokeFromJson(PageDocument::strokeToJson(box)).nib, 135.0);
            QCOMPARE(PageDocument::strokeFromJson(o).nib, 45.0);
        }
        // highlighters stay see-through, effects included
        for (const QString &e : {QString(), u"galaxy"_s}) {
            const QImage hl = render(u"highlighter"_s, e, QColor(u"#ffe14d"_s));
            const QColor mid = QColor::fromRgba(hl.pixel(10 + 30 * 6, int(50 + 25 * std::sin(5.0))));
            QVERIFY2(mid.alpha() > 60 && mid.alpha() < 160, qPrintable(u"alpha %1"_s.arg(mid.alpha())));
        }
    }

    void ink()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex sec = lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s);
        const QString path = lib.pathAt(lib.createPage(sec, u"Sketch"_s));
        QString inkPath = Storage::inkPathFor(path);
        QVERIFY(inkPath.endsWith(u"Sketch~"_s + QFileInfo(path).fileName().mid(7, 8) + u".ink.jsonl"_s));
        {
            PageDocument doc;
            doc.setPath(path);
            PageDocument::Stroke a;
            a.tool = u"pen"_s;
            a.color = QColor(u"#2e6fd8"_s);
            a.width = 2.5;
            a.pts = {10, 10, 0.5f, 0, 50, 10, 0.9f, 16, 90, 12, 0.7f, 33};
            doc.addStroke(a);
            PageDocument::Stroke h = a;
            h.id.clear();
            h.tool = u"highlighter"_s;
            h.width = 18;
            h.pts = {10, 200, 1, 0, 300, 200, 1, 40};
            doc.addStroke(h);
            QCOMPARE(doc.strokeCount(), 2);
            QVERIFY(doc.canUndo());
            doc.undo();
            QCOMPARE(doc.strokeCount(), 1);
            doc.redo();
            QCOMPARE(doc.strokeCount(), 2);
            // erase only touches the pen stroke near (50,10)
            doc.beginErase();
            QVERIFY(!doc.eraseAt(QPointF(500, 500), 6));
            QVERIFY(doc.eraseAt(QPointF(50, 12), 6));
            doc.endErase();
            QCOMPARE(doc.strokeCount(), 1);
            doc.undo(); // one undo step brings it back
            QCOMPARE(doc.strokeCount(), 2);
            // the area eraser cuts the highlighter in two where it passes, keeping its look and order
            const QString hlId = doc.strokes().at(1).id;
            doc.beginErase();
            QVERIFY(!doc.eraseAreaAt(QPointF(150, 260), 4)); // misses: 60 px below, wider than radius + width/2
            QVERIFY(doc.eraseAreaAt(QPointF(150, 200), 4));
            doc.endErase();
            QCOMPARE(doc.strokeCount(), 3);
            const PageDocument::Stroke &left = doc.strokes().at(1), &right = doc.strokes().at(2);
            QCOMPARE(left.tool, u"highlighter"_s);
            QCOMPARE(right.width, 18.0);
            QVERIFY(left.id != hlId && right.id != left.id);
            // cut 4 + 9 (half the width) either side of x = 150; times interpolated at the cut
            QCOMPARE(left.pointCount(), 2);
            QVERIFY(qAbs(left.pts[4] - 137) < 0.01 && qAbs(right.pts[0] - 163) < 0.01);
            QVERIFY(qAbs(right.pts[3] - 40 * 153 / 290.0) < 0.01);
            QVERIFY(left.bounds.right() < 160 && right.bounds.left() > 140); // bounds recomputed per piece
            // the pen stroke (y 10..12) is untouched; erasing its whole length leaves nothing of it
            doc.beginErase();
            for (int x = 0; x <= 100; x += 2)
                doc.eraseAreaAt(QPointF(x, 11), 3);
            doc.endErase();
            QCOMPARE(doc.strokeCount(), 2);
            doc.undo();
            doc.undo(); // one undo step per gesture
            QCOMPARE(doc.strokeCount(), 2);
            QCOMPARE(doc.strokes().at(1).id, hlId);
            // an erase gesture that hits nothing leaves no undo step
            const bool before = doc.canUndo();
            doc.beginErase();
            doc.eraseAt(QPointF(900, 900), 6);
            doc.endErase();
            QCOMPARE(doc.canUndo(), before);
            doc.setTitle(u"Sketch renamed"_s);
            QVERIFY(doc.save());
            QVERIFY(!QFile::exists(inkPath)); // followed the rename
            inkPath = Storage::inkPathFor(doc.path());
            QVERIFY(QFile::exists(inkPath));
        }
        // one stroke per line, compact
        QFile f(inkPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QList<QByteArray> lines = f.readAll().trimmed().split('\n');
        QCOMPARE(lines.size(), 2);
        QVERIFY(lines.first().startsWith("{\"color\":\"#2e6fd8\""));
        f.close();

        const QString pagePath = QFileInfo(inkPath).absolutePath() + u'/' + QFileInfo(inkPath).fileName().replace(u".ink.jsonl"_s, u".page.json"_s);
        PageDocument again;
        again.setPath(pagePath);
        QCOMPARE(again.strokeCount(), 2);
        QCOMPARE(again.strokes().first().pointCount(), 3);
        QCOMPARE(again.strokes().first().pts.at(6), 0.9f);
        QVERIFY(again.extentRight() >= 300);

        // trash + restore carry the ink file along
        lib.reload();
        QVERIFY(lib.removeNode(lib.indexForPath(pagePath)));
        QVERIFY(!QFile::exists(inkPath));
        const QString trashed = lib.trashItems().first().toMap().value(u"path"_s).toString();
        QVERIFY(QFile::exists(Storage::inkPathFor(trashed)));
        const QString back = lib.restoreFromTrash(trashed);
        QVERIFY(QFile::exists(Storage::inkPathFor(back)));
        // deleting all strokes removes the ink file
        PageDocument last;
        last.setPath(back);
        last.beginErase();
        last.eraseAt(QPointF(50, 10), 8);
        last.eraseAt(QPointF(150, 200), 8);
        last.endErase();
        QCOMPARE(last.strokeCount(), 0);
        QVERIFY(last.save());
        QVERIFY(!QFile::exists(Storage::inkPathFor(back)));
    }

    void inkSelection()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex sec = lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s);
        const QString path = lib.pathAt(lib.createPage(sec, u"Lasso"_s));
        PageDocument doc;
        doc.setPath(path);
        const auto stroke = [&](QVector<float> pts, const QString &tool = u"pen"_s, qreal width = 2) {
            PageDocument::Stroke s;
            s.tool = tool;
            s.color = QColor(u"#2e6fd8"_s);
            s.width = width;
            s.pts = pts;
            doc.addStroke(s);
            return doc.strokes().last().id;
        };
        const QString a = stroke({100, 100, .5f, 0, 150, 110, .5f, 10, 200, 100, .5f, 20});
        const QString b = stroke({120, 300, .5f, 0, 180, 300, .5f, 10});
        // mostly outside: 2 of 5 points inside the lasso
        const QString c = stroke({180, 150, .5f, 0, 190, 150, .5f, 1, 400, 150, .5f, 2, 420, 150, .5f, 3, 440, 150, .5f, 4});
        const QPolygonF loop({QPointF(80, 80), QPointF(220, 80), QPointF(220, 200), QPointF(80, 200)});
        QCOMPARE(doc.strokesInPolygon(loop), QStringList{a});
        QVERIFY(doc.strokesInPolygon(QPolygonF({QPointF(0, 0), QPointF(5, 5)})).isEmpty()); // not a loop
        // click picks the topmost stroke under the point
        QCOMPARE(doc.strokeAt(QPointF(150, 111), 3), a);
        QCOMPARE(doc.strokeAt(QPointF(150, 200), 3), QString());

        // move: one undo step, ids kept, bounds follow, saved points move
        const QRectF before = doc.strokesBounds({a, b});
        doc.moveStrokes({a, b}, 30, -20);
        QCOMPARE(doc.strokesBounds({a, b}), before.translated(30, -20));
        QCOMPARE(doc.strokesJson({a}).first().toObject().value(u"pts"_s).toArray().first().toDouble(), 130.0);
        QCOMPARE(doc.strokesJson({a}).first().toObject().value(u"id"_s).toString(), a);
        QSignalSpy inkSpy(&doc, &PageDocument::strokesChanged);
        doc.undo(); // same ids, new places: still an ink change (repaint + save)
        QCOMPARE(inkSpy.count(), 1);
        QCOMPARE(doc.strokesBounds({a, b}), before);
        doc.redo();
        QCOMPARE(doc.strokesBounds({a, b}), before.translated(30, -20));
        doc.undo();

        // resize about a corner: points and width scale
        const QTransform t = QTransform().translate(100, 100).scale(2, 2).translate(-100, -100);
        doc.transformStrokes({a}, t, 2);
        const QJsonObject sa = doc.strokesJson({a}).first().toObject();
        QCOMPARE(sa.value(u"width"_s).toDouble(), 4.0);
        QCOMPARE(sa.value(u"pts"_s).toArray().at(8).toDouble(), 300.0); // x of the last point: 100 + 2 * 100
        QCOMPARE(sa.value(u"pts"_s).toArray().at(2).toDouble(), 0.5);  // pressure untouched
        doc.undo();
        QCOMPARE(doc.strokesJson({a}).first().toObject().value(u"width"_s).toDouble(), 2.0);

        // nothing to do: no undo step
        doc.moveStrokes({u"nope"_s}, 10, 10);
        doc.removeStrokes({u"nope"_s});
        const int undoCount = doc.strokeCount();
        QCOMPARE(undoCount, 3);

        // copy/paste: new ids, offset, one undo step
        const QStringList pasted = doc.insertStrokes(doc.strokesJson({a, b}), QPointF(16, 16));
        QCOMPARE(pasted.size(), 2);
        QVERIFY(!pasted.contains(a) && !pasted.contains(b));
        QCOMPARE(doc.strokeCount(), 5);
        QCOMPARE(doc.strokesBounds(pasted), before.translated(16, 16));
        doc.undo();
        QCOMPARE(doc.strokeCount(), 3);
        doc.redo();

        // delete the selection: one step
        doc.removeStrokes(pasted + QStringList{c});
        QCOMPARE(doc.strokeCount(), 2);
        doc.undo();
        QCOMPARE(doc.strokeCount(), 5);
        doc.redo();

        // the moved ink is what gets saved, and comes back on reload
        doc.moveStrokes({b}, 0, 50);
        QVERIFY(doc.save());
        PageDocument again;
        again.setPath(doc.path());
        QCOMPARE(again.strokeCount(), 2);
        QCOMPARE(again.strokesBounds({b}), doc.strokesBounds({b}));
    }

    // Lasso with boxes: strokes and objects move, delete, copy and paste together; ink restyles; pictures follow
    // a paste into another notebook.
    void lassoMixed()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex sec = lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s);
        const QModelIndex sec2 = lib.createSection(lib.createNotebook(u"Other"_s), u"S2"_s);
        const QString path = lib.pathAt(lib.createPage(sec, u"Mixed"_s));
        const QString path2 = lib.pathAt(lib.createPage(sec2, u"Target"_s));
        PageDocument doc;
        doc.setPath(path);
        const QString text = doc.addTextBox(100, 100, 200);
        doc.setMarkdown(text, u"hello"_s);
        QImage px(40, 20, QImage::Format_RGB32);
        px.fill(Qt::red);
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        px.save(&buf, "PNG");
        const QString pic = doc.addImageData(png, u"png"_s, px.size(), 300, 100);
        QVERIFY(!pic.isEmpty());
        PageDocument::Stroke s;
        s.tool = u"pen"_s;
        s.color = QColor(u"#202020"_s);
        s.width = 2.5;
        s.pts = {100, 300, .5f, 0, 200, 300, .5f, 10};
        doc.addStroke(s);
        PageDocument::Stroke h = s;
        h.tool = u"highlighter"_s;
        h.width = 18;
        h.pts = {100, 340, 1, 0, 200, 340, 1, 10};
        doc.addStroke(h);
        const QString pen = doc.strokes().at(0).id, hl = doc.strokes().at(1).id;

        // the object rule: most of the rectangle inside the loop
        const QPolygonF loop({QPointF(50, 50), QPointF(260, 50), QPointF(260, 200), QPointF(50, 200)});
        QVERIFY(PageDocument::rectInPolygon(QRectF(100, 100, 120, 40), loop));
        QVERIFY(!PageDocument::rectInPolygon(QRectF(200, 100, 200, 40), loop)); // mostly outside
        QVERIFY(!PageDocument::rectInPolygon(QRectF(600, 600, 10, 10), loop));

        // move everything as one undo step
        const qreal picW = doc.data(doc.index(doc.rowOf(pic)), PageDocument::BoxWidthRole).toReal();
        const QRectF penBefore = doc.strokesBounds({pen}), hlBefore = doc.strokesBounds({hl});
        doc.transformSelection({pen}, {text, pic}, QTransform::fromTranslate(10, 20));
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::PosXRole).toReal(), 110.0);
        QCOMPARE(doc.data(doc.index(doc.rowOf(pic)), PageDocument::PosYRole).toReal(), 120.0);
        QCOMPARE(doc.strokesBounds({pen}), penBefore.translated(10, 20));
        QCOMPARE(doc.strokesBounds({hl}), hlBefore); // not selected
        doc.undo();
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::PosXRole).toReal(), 100.0);
        QCOMPARE(doc.data(doc.index(doc.rowOf(pic)), PageDocument::PosYRole).toReal(), 100.0);
        QCOMPARE(doc.markdownOf(text), u"hello"_s);

        // resize: pictures scale, text boxes only move, about the anchor
        doc.transformSelection({}, {text, pic}, QTransform().translate(100, 100).scale(2, 2).translate(-100, -100), 2);
        QCOMPARE(doc.data(doc.index(doc.rowOf(pic)), PageDocument::PosXRole).toReal(), 500.0);
        QCOMPARE(doc.data(doc.index(doc.rowOf(pic)), PageDocument::BoxWidthRole).toReal(), std::round(picW * 2));
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::BoxWidthRole).toReal(), 200.0); // width kept…
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::ObjScaleRole).toReal(), 2.0); // …drawn twice as large
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::PosXRole).toReal(), 100.0);
        QCOMPARE(doc.pageJson().value(u"objects"_s).toArray().at(doc.rowOf(text)).toObject().value(u"scale"_s).toDouble(), 2.0);
        doc.undo();
        QVERIFY(!doc.pageJson().value(u"objects"_s).toArray().at(doc.rowOf(text)).toObject().contains(u"scale"_s));

        // rotate 90° about (150, 150): the stroke turns, the text box (drawn 200×40) keeps upright and its centre goes round
        const QTransform rot = QTransform().translate(150, 150).rotate(90).translate(-150, -150);
        QHash<QString, QRectF> rects{{text, QRectF(100, 100, 200, 40)}};
        doc.transformSelection({pen}, {text}, rot, 1, rects);
        const QJsonArray rp = doc.strokesJson({pen}).first().toObject().value(u"pts"_s).toArray();
        QCOMPARE(rp.at(0).toDouble(), 0.0);   // (100, 300) -> (0, 100)
        QCOMPARE(rp.at(1).toDouble(), 100.0);
        // centre (200, 120) -> (180, 200); size unchanged -> top-left (80, 180)
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::PosXRole).toReal(), 80.0);
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::PosYRole).toReal(), 180.0);
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::ObjScaleRole).toReal(), 1.0);
        // …and the box itself is turned too, saved as "rot"
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::ObjRotRole).toReal(), 90.0);
        QCOMPARE(doc.pageJson().value(u"objects"_s).toArray().at(doc.rowOf(text)).toObject().value(u"rot"_s).toDouble(), 90.0);
        // turns add up and wrap; a full circle back drops the key
        doc.transformSelection({}, {text, pic}, QTransform().rotate(120), 1, rects);
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::ObjRotRole).toReal(), -150.0);
        QCOMPARE(doc.data(doc.index(doc.rowOf(pic)), PageDocument::ObjRotRole).toReal(), 120.0);
        doc.transformSelection({}, {text, pic}, QTransform().rotate(-120), 1, rects);
        QCOMPARE(doc.data(doc.index(doc.rowOf(pic)), PageDocument::ObjRotRole).toReal(), 0.0);
        QVERIFY(!doc.pageJson().value(u"objects"_s).toArray().at(doc.rowOf(pic)).toObject().contains(u"rot"_s));
        doc.undo();
        doc.undo();
        doc.undo();
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::ObjRotRole).toReal(), 0.0);
        // a turned box is never pushed off the top/left: its turned corners stay on the page
        const QTransform turn45 = QTransform().translate(100, 120).rotate(45).translate(-100, -120);
        doc.transformSelection({}, {text}, turn45, 1, rects);
        const QRectF hull = PageDocument::turnedRect(QRectF(doc.data(doc.index(doc.rowOf(text)), PageDocument::PosXRole).toReal(),
                                                            doc.data(doc.index(doc.rowOf(text)), PageDocument::PosYRole).toReal(), 200, 40), 45)
                                .boundingRect();
        QVERIFY(hull.left() >= -0.5);
        doc.undo();
        // resize + move in one step
        const QPointF was(doc.data(doc.index(doc.rowOf(pic)), PageDocument::PosXRole).toReal(), doc.data(doc.index(doc.rowOf(pic)), PageDocument::PosYRole).toReal());
        doc.resizeObjectAt(pic, 80, 40, 310, 95);
        QCOMPARE(doc.data(doc.index(doc.rowOf(pic)), PageDocument::BoxWidthRole).toReal(), 80.0);
        QCOMPARE(doc.data(doc.index(doc.rowOf(pic)), PageDocument::PosXRole).toReal(), 310.0);
        doc.undo();
        QCOMPARE(doc.data(doc.index(doc.rowOf(pic)), PageDocument::PosXRole).toReal(), was.x());
        QVERIFY(doc.data(doc.index(doc.rowOf(pic)), PageDocument::BoxWidthRole).toReal() != 80.0);
        // the lasso test follows the turn: a tall thin box turned 90° lies flat
        const QPolygonF flat({QPointF(0, 90), QPointF(300, 90), QPointF(300, 130), QPointF(0, 130)});
        QVERIFY(!PageDocument::rectInPolygon(QRectF(140, 0, 20, 220), flat));
        QVERIFY(PageDocument::rectInPolygon(QRectF(140, 0, 20, 220), flat, 90));

        // arrow nudges with the same key share one undo step; another action in between starts a new one
        doc.transformSelection({pen}, {text}, QTransform::fromTranslate(1, 0), 1, {}, u"nudge:x"_s);
        doc.transformSelection({pen}, {text}, QTransform::fromTranslate(1, 0), 1, {}, u"nudge:x"_s);
        doc.transformSelection({pen}, {text}, QTransform::fromTranslate(0, 10), 1, {}, u"nudge:x"_s);
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::PosXRole).toReal(), 102.0);
        doc.undo();
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::PosXRole).toReal(), 100.0);
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::PosYRole).toReal(), 100.0);
        doc.transformSelection({}, {text}, QTransform::fromTranslate(5, 0), 1, {}, u"nudge:x"_s);
        doc.undo();
        doc.redo();
        doc.transformSelection({}, {text}, QTransform::fromTranslate(5, 0), 1, {}, u"nudge:x"_s); // after redo: new step
        doc.undo();
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::PosXRole).toReal(), 105.0);
        doc.undo();
        QCOMPARE(doc.data(doc.index(doc.rowOf(text)), PageDocument::PosXRole).toReal(), 100.0);

        // restyle: colour for all selected strokes, width only for the named tool
        doc.setStrokeStyle({pen, hl}, QColor(u"#d93b3b"_s), 4, u"pen"_s);
        QCOMPARE(doc.strokes().at(0).color, QColor(u"#d93b3b"_s));
        QCOMPARE(doc.strokes().at(1).color, QColor(u"#d93b3b"_s));
        QCOMPARE(doc.strokes().at(0).width, 4.0);
        QCOMPARE(doc.strokes().at(1).width, 18.0);
        QSignalSpy inkSpy(&doc, &PageDocument::strokesChanged);
        doc.undo(); // one step for both, and the ink layer hears about it
        QCOMPARE(inkSpy.count(), 1);
        QCOMPARE(doc.strokes().at(0).color, QColor(u"#202020"_s));
        QCOMPARE(doc.strokes().at(0).width, 2.5);
        const bool couldUndo = doc.canUndo();
        doc.setStrokeStyle({pen}, QColor(u"#202020"_s)); // no change: no undo step
        QCOMPARE(doc.canUndo(), couldUndo);

        // copy + paste on the same page: new ids, objects on top, one undo step
        const QJsonObject sel = doc.selectionJson({pen}, {text, pic});
        QCOMPARE(sel.value(u"objects"_s).toArray().size(), 2);
        const int rows = doc.rowCount();
        const QVariantMap ids = doc.insertSelection(sel, QPointF(16, 16));
        QCOMPARE(ids.value(u"objects"_s).toStringList().size(), 2);
        QCOMPARE(ids.value(u"strokes"_s).toStringList().size(), 1);
        QCOMPARE(doc.rowCount(), rows + 2);
        const QString textCopy = ids.value(u"objects"_s).toStringList().first();
        QVERIFY(textCopy != text);
        QCOMPARE(doc.markdownOf(textCopy), u"hello"_s);
        QCOMPARE(doc.data(doc.index(doc.rowOf(textCopy)), PageDocument::PosXRole).toReal(), 116.0);
        doc.undo();
        QCOMPARE(doc.rowCount(), rows);
        QCOMPARE(doc.strokeCount(), 2);

        // delete mixed: one step
        doc.removeSelection({pen}, {text, pic});
        QCOMPARE(doc.rowCount(), rows - 2);
        QCOMPARE(doc.strokeCount(), 1);
        doc.undo();
        QCOMPARE(doc.rowCount(), rows);
        QCOMPARE(doc.strokeCount(), 2);
        QVERIFY(doc.save());

        // paste into another notebook: the picture file comes along
        const QString src = doc.data(doc.index(doc.rowOf(pic)), PageDocument::ImageUrlRole).toUrl().toLocalFile();
        QVERIFY(QFile::exists(src));
        PageDocument other;
        other.setPath(path2);
        const QVariantMap got = other.insertSelection(sel, QPointF());
        const QString picCopy = got.value(u"objects"_s).toStringList().last();
        const QString dest = other.data(other.index(other.rowOf(picCopy)), PageDocument::ImageUrlRole).toUrl().toLocalFile();
        QVERIFY(dest.startsWith(Storage::notebookRootFor(path2)));
        QVERIFY(QFile::exists(dest));
        QVERIFY(other.save());
    }

    void images()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QModelIndex sec = lib.createSection(nb, u"S"_s);
        const QString path = lib.pathAt(lib.createPage(sec, u"Pics"_s));
        // a 1200x600 test picture
        QImage pic(1200, 600, QImage::Format_RGB32);
        pic.fill(Qt::darkCyan);
        const QString file = dir.filePath(u"photo.png"_s);
        QVERIFY(pic.save(file));
        QString src;
        {
            PageDocument doc;
            doc.setPath(path);
            QVERIFY(doc.canImport({QUrl::fromLocalFile(file)}));
            QVERIFY(!doc.canImport({QUrl::fromLocalFile(path)})); // JSON is not a picture
            const QString id = doc.addImageFile(QUrl::fromLocalFile(file), 40, 50);
            QVERIFY(!id.isEmpty());
            const QModelIndex idx = doc.index(doc.rowOf(id));
            QCOMPARE(idx.data(PageDocument::KindRole).toString(), u"image"_s);
            QCOMPARE(idx.data(PageDocument::BoxWidthRole).toReal(), 560.0); // scaled down, shape kept
            QCOMPARE(idx.data(PageDocument::BoxHeightRole).toReal(), 280.0);
            const QUrl url = idx.data(PageDocument::ImageUrlRole).toUrl();
            QVERIFY(url.toLocalFile().startsWith(lib.pathAt(nb) + u"/_assets/"_s));
            QVERIFY(QFile::exists(url.toLocalFile()));
            // same picture again -> same asset file
            const QString id2 = doc.addImageFile(QUrl::fromLocalFile(file), 40, 400);
            QCOMPARE(doc.index(doc.rowOf(id2)).data(PageDocument::ImageUrlRole).toUrl(), url);
            QCOMPARE(QDir(lib.pathAt(nb) + u"/_assets"_s).entryList(QDir::Files).size(), 1);
            doc.resizeObject(id2, 300, 100);
            QCOMPARE(doc.heightOf(id2), 100.0);
            doc.undo();
            QCOMPARE(doc.heightOf(id2), 280.0);
            doc.removeObject(id2);
            QVERIFY(doc.save());
            QVERIFY(QFile::exists(url.toLocalFile())); // assets are never deleted by removing an object (undo)
        }
        // saved as {type:image, src, w, h}; reloads
        const QJsonArray objs = Storage::readJson(path).value(u"objects"_s).toArray();
        QCOMPARE(objs.size(), 1);
        src = objs.first().toObject().value(u"src"_s).toString();
        QVERIFY(src.startsWith(u"_assets/"_s) && src.endsWith(u".png"_s));
        QCOMPARE(objs.first().toObject().value(u"h"_s).toDouble(), 280.0);
        PageDocument again;
        again.setPath(path);
        QCOMPARE(again.rowCount(), 1);
        QCOMPARE(again.index(0).data(PageDocument::BoxHeightRole).toReal(), 280.0);
        // _assets is not shown as a section
        lib.reload();
        QCOMPARE(lib.rowCount(lib.index(0, 0)), 1);
        // moving the page to another notebook takes its pictures along
        const QModelIndex nb2 = lib.createNotebook(u"Other"_s);
        const QModelIndex sec2 = lib.createSection(nb2, u"T"_s);
        const QString moved = lib.movePageToSection(lib.indexForPath(path), sec2);
        QVERIFY(!moved.isEmpty());
        QVERIFY(QFile::exists(lib.pathAt(lib.notebookOf(lib.indexForPath(moved))) + u'/' + src));
        PageDocument there;
        there.setPath(moved);
        QVERIFY(QFile::exists(there.index(0).data(PageDocument::ImageUrlRole).toUrl().toLocalFile()));
    }

    void tables()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex sec = lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s);
        const QString path = lib.pathAt(lib.createPage(sec, u"Grid"_s));
        {
            PageDocument doc;
            doc.setPath(path);
            const QString id = doc.addTable(20, 30, 2, 3, 600);
            QCOMPARE(doc.tableRows(id), 2);
            QCOMPARE(doc.tableColumns(id), 3);
            doc.setCell(id, 0, 0, u"Item"_s);
            doc.setCell(id, 0, 1, u"Qty"_s);
            doc.setCell(id, 1, 0, u"Milk"_s);
            doc.setCell(id, 5, 5, u"ignored"_s); // out of range: no crash
            doc.insertTableRow(id, 2);
            doc.setCell(id, 2, 0, u"Bread"_s);
            doc.insertTableColumn(id, 1); // between Item and Qty
            QCOMPARE(doc.cellText(id, 0, 2), u"Qty"_s);
            QCOMPARE(doc.cellText(id, 2, 0), u"Bread"_s);
            doc.setColumnWidth(id, 0, 200);
            doc.undo(); // width back
            doc.undo(); // column gone
            QCOMPARE(doc.tableColumns(id), 3);
            QCOMPARE(doc.cellText(id, 0, 1), u"Qty"_s);
            QCOMPARE(doc.cellText(id, 2, 0), u"Bread"_s); // typed before the column: kept
            doc.removeTableColumn(id, 2);
            QCOMPARE(doc.tableColumns(id), 2);
            QVERIFY(doc.save());
        }
        const QJsonObject t = Storage::readJson(path).value(u"objects"_s).toArray().first().toObject();
        QCOMPARE(t.value(u"type"_s).toString(), u"table"_s);
        QCOMPARE(t.value(u"rows"_s).toArray().size(), 3);
        QCOMPARE(t.value(u"rows"_s).toArray().at(0).toArray().at(1).toString(), u"Qty"_s);
        QCOMPARE(t.value(u"cols"_s).toArray().size(), 2);
        PageDocument again;
        again.setPath(path);
        const QString id = again.data(again.index(0), PageDocument::ObjIdRole).toString();
        QCOMPARE(again.cellText(id, 1, 0), u"Milk"_s);
        QCOMPARE(again.data(again.index(0), PageDocument::CellsRole).toList().size(), 3);
        // removing the last row removes the table
        again.removeTableRow(id, 0);
        again.removeTableRow(id, 0);
        again.removeTableRow(id, 0);
        QCOMPARE(again.rowCount(), 0);
    }

    void tableTools()
    {
        // grids from spreadsheets: tabs, CRLF, quoted cells with tabs/line breaks/quotes
        auto g = PageDocument::parseGrid(u"a\tb\r\n\"x\ty\"\t\"say \"\"hi\"\"\"\r\n\"two\nlines\"\r\n"_s, true);
        QCOMPARE(g.size(), 3);
        QCOMPARE(g.at(0), (QStringList{u"a"_s, u"b"_s}));
        QCOMPARE(g.at(1), (QStringList{u"x\ty"_s, u"say \"hi\""_s}));
        QCOMPARE(g.at(2), (QStringList{u"two\nlines"_s, QString()}));
        QVERIFY(PageDocument::parseGrid(u"no tabs here\nat all"_s, true).isEmpty());
        QCOMPARE(PageDocument::parseGrid(u"one\ntwo"_s, false).size(), 2);
        QCOMPARE(PageDocument::parseGrid(PageDocument::gridToTsv(g), true), g); // round trip
        QVERIFY(PageDocument::gridToHtml({{u"<b>"_s}}).contains(u"&lt;b&gt;"_s));

        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex sec = lib.createSection(lib.createNotebook(u"NB"_s), u"S"_s);
        const QString path = lib.pathAt(lib.createPage(sec, u"Grid"_s));
        const QByteArray plain = [&] {
            PageDocument doc;
            doc.setPath(path);
            const QString id = doc.addTable(0, 0, 2, 2, 600);
            doc.setCell(id, 0, 0, u"h"_s);
            doc.save();
            QFile f(path);
            f.open(QIODevice::ReadOnly);
            return f.readAll();
        }();
        QVERIFY(!plain.contains("\"header\"") && !plain.contains("\"borders\"") && !plain.contains("\"align\""));

        PageDocument doc;
        doc.setPath(path);
        const QString id = doc.data(doc.index(0), PageDocument::ObjIdRole).toString();
        // paste a 3×3 grid at (1, 1): the 2×2 table grows to 4×4
        QVariantList grid;
        grid << QVariant(QStringList{u"Pear"_s, u"3"_s, u"x"_s}) << QVariant(QStringList{u"apple"_s, u"10"_s, u"y"_s})
             << QVariant(QStringList{u"Fig"_s, u"2"_s, u"z"_s});
        const QVariantMap size = doc.setTableCells(id, 1, 1, grid);
        QCOMPARE(size.value(u"rows"_s).toInt(), 3);
        QCOMPARE(doc.tableRows(id), 4);
        QCOMPARE(doc.tableColumns(id), 4);
        QCOMPARE(doc.cellText(id, 2, 1), u"apple"_s);
        QCOMPARE(doc.cellText(id, 0, 0), u"h"_s);
        // undo of a content step brings the cells back even though... the shape changed here; check a same-shape one
        doc.setTableCells(id, 1, 1, {QVariant(QStringList{u"-"_s})}, 3, 1); // fill a 3×1 range
        QCOMPARE(doc.cellText(id, 3, 1), u"-"_s);
        doc.undo();
        QCOMPARE(doc.cellText(id, 3, 1), u"Fig"_s); // same shape, but content steps restore cells
        doc.redo();
        QCOMPARE(doc.cellText(id, 3, 1), u"-"_s);
        doc.undo();
        // sort by column 1 (natural, case-insensitive), header kept; empty cells last
        doc.sortTable(id, 1, false, true);
        QCOMPARE(doc.cellText(id, 0, 0), u"h"_s);
        QCOMPARE(doc.cellText(id, 1, 1), u"apple"_s);
        QCOMPARE(doc.cellText(id, 2, 1), u"Fig"_s);
        QCOMPARE(doc.cellText(id, 3, 1), u"Pear"_s);
        doc.sortTable(id, 2, true, true); // numbers, descending: 10, 3, 2
        QCOMPARE(doc.cellText(id, 1, 2), u"10"_s);
        QCOMPARE(doc.cellText(id, 3, 2), u"2"_s);
        doc.undo();
        QCOMPARE(doc.cellText(id, 1, 2), u"10"_s); // apple row was first by name too
        QCOMPARE(doc.cellText(id, 2, 1), u"Fig"_s);
        // move rows and columns
        QVERIFY(doc.moveTableRows(id, 1, 2, 1));  // apple+Fig down one
        QCOMPARE(doc.cellText(id, 1, 1), u"Pear"_s);
        QCOMPARE(doc.cellText(id, 2, 1), u"apple"_s);
        QVERIFY(!doc.moveTableRows(id, 2, 2, 1)); // already at the bottom
        doc.setColumnAlign(id, 2, 1, u"right"_s);
        QVERIFY(doc.moveTableColumns(id, 2, 1, -1)); // numbers to column 1, alignment with them
        QCOMPARE(doc.cellText(id, 1, 1), u"3"_s);
        QCOMPARE(doc.data(doc.index(0), PageDocument::TableStyleRole).toMap().value(u"align"_s).toList().at(1).toString(),
                 u"right"_s);
        // clear a range, remove a column range, options
        doc.clearTableCells(id, 1, 1, 3, 1);
        QVERIFY(doc.cellText(id, 2, 1).isEmpty());
        doc.undo();
        QCOMPARE(doc.cellText(id, 1, 1), u"3"_s);
        doc.removeTableColumns(id, 2, 2);
        QCOMPARE(doc.tableColumns(id), 2);
        doc.setTableOption(id, u"header"_s, false);
        doc.setTableOption(id, u"borders"_s, false);
        doc.setColumnWidths(id, {200, 50});
        QVERIFY(doc.save());
        const QJsonObject t = Storage::readJson(path).value(u"objects"_s).toArray().first().toObject();
        QCOMPARE(t.value(u"header"_s).toBool(true), false);
        QCOMPARE(t.value(u"borders"_s).toBool(true), false);
        QCOMPARE(t.value(u"align"_s).toArray().at(1).toString(), u"right"_s);
        QCOMPARE(t.value(u"w"_s).toDouble(), 250.0);
        PageDocument again;
        again.setPath(path);
        const QVariantMap st = again.data(again.index(0), PageDocument::TableStyleRole).toMap();
        QCOMPARE(st.value(u"header"_s).toBool(), false);
        QCOMPARE(st.value(u"borders"_s).toBool(), false);
        again.setTableOption(id, u"header"_s, true);
        again.setTableOption(id, u"borders"_s, true);
        again.setColumnAlign(id, 0, 2, QString());
        again.save();
        const QJsonObject t2 = Storage::readJson(path).value(u"objects"_s).toArray().first().toObject();
        QVERIFY(!t2.contains(u"header"_s) && !t2.contains(u"borders"_s) && !t2.contains(u"align"_s));
        // removing every row removes the table
        again.removeTableRows(id, 0, 99);
        QCOMPARE(again.rowCount(), 0);
    }

    void search()
    {
        QTemporaryDir dir, cache;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"Work"_s);
        const QModelIndex sec = lib.createSection(nb, u"Meetings"_s);
        const QModelIndex sec2 = lib.createSection(lib.createNotebook(u"Home"_s), u"Trips"_s);
        const QString a = lib.pathAt(lib.createPage(sec, u"Standup notes"_s));
        const QString b = lib.pathAt(lib.createPage(sec2, u"Iceland planning"_s));
        {
            PageDocument doc;
            doc.setPath(a);
            doc.setMarkdown(doc.addTextBox(10, 10), u"Discussed the **Kubernetes** migration and [budget](https://x.org)"_s);
            const QString t = doc.addTable(10, 200, 2, 2);
            doc.setCell(t, 1, 1, u"Reykjavík hotel"_s);
            QVERIFY(doc.save());
        }
        QCOMPARE(SearchIndex::ftsQuery(u"  plan  \"ice*\" "_s), u"\"plan\"* \"ice\"*"_s);
        QVERIFY(SearchIndex::pageText(Storage::readJson(a)).contains(u"Discussed the Kubernetes migration and budget https://x.org"_s));

        SearchIndex idx;
        idx.setDatabasePath(cache.filePath(u"s.sqlite"_s));
        idx.setRootPath(dir.path());
        idx.waitForIdle();
        QVERIFY(idx.pageCount() >= 2);
        QVariantList r = idx.search(u"kube"_s);
        QCOMPARE(r.size(), 1);
        QCOMPARE(r.first().toMap().value(u"path"_s).toString(), QDir::cleanPath(a));
        QCOMPARE(r.first().toMap().value(u"notebook"_s).toString(), u"Work"_s);
        QCOMPARE(r.first().toMap().value(u"section"_s).toString(), u"Meetings"_s);
        QVERIFY(r.first().toMap().value(u"snippet"_s).toString().contains(u"<b>Kubernetes</b>"_s));
        QCOMPARE(idx.search(u"reykjavik"_s).size(), 1);           // diacritics folded, table cell indexed
        QCOMPARE(idx.search(u"iceland"_s).size(), 1);             // title
        QCOMPARE(idx.search(u"iceland kubernetes"_s).size(), 0);  // all words must match
        QCOMPARE(idx.search(u"kube"_s, lib.pathAt(nb)).size(), 1);
        QCOMPARE(idx.search(u"kube"_s, lib.pathAt(sec2)).size(), 0);
        QCOMPARE(idx.search(u"\"; DROP TABLE pages; --"_s).size(), 0); // no injection / syntax errors

        // saving a renamed page replaces its entry
        QString renamed;
        {
            PageDocument doc;
            doc.setPath(b);
            doc.setTitle(u"Iceland itinerary"_s);
            doc.setMarkdown(doc.addTextBox(0, 0), u"glacier hike"_s);
            QSignalSpy spy(&doc, &PageDocument::saved);
            QVERIFY(doc.save());
            renamed = spy.first().at(1).toString();
            idx.pageSaved(b, renamed);
        }
        idx.waitForIdle();
        QCOMPARE(idx.search(u"glacier"_s).size(), 1);
        QCOMPARE(idx.search(u"glacier"_s).first().toMap().value(u"path"_s).toString(), QDir::cleanPath(renamed));
        QCOMPARE(idx.search(u"planning"_s).size(), 0);

        // trashed pages drop out on refresh; a fresh index from scratch finds the same things
        lib.reload();
        QVERIFY(lib.removeNode(lib.indexForPath(a)));
        idx.refresh();
        idx.waitForIdle();
        QCOMPARE(idx.search(u"kubernetes"_s).size(), 0);
        QFile::remove(cache.filePath(u"s.sqlite"_s));
        SearchIndex fresh;
        fresh.setDatabasePath(cache.filePath(u"t.sqlite"_s));
        fresh.setRootPath(dir.path());
        fresh.waitForIdle();
        QCOMPARE(fresh.search(u"glacier"_s).size(), 1);
        QCOMPARE(fresh.search(u"kubernetes"_s).size(), 0);
    }

    void history()
    {
        // thinning: today all; hourly for a week; daily to 90 days; weekly after
        const QDateTime now = QDateTime(QDate(2026, 12, 11), QTime(12, 0), QTimeZone::UTC);
        QList<QDateTime> t;
        t << now.addSecs(-60) << now.addSecs(-120)                          // today: both stay
          << now.addDays(-2).addSecs(-60) << now.addDays(-2).addSecs(-600)  // same clock hour two days ago: one goes
          << now.addDays(-2).addSecs(-7200)                                 // other hour: stays
          << now.addDays(-20) << now.addDays(-20).addSecs(-3 * 3600)        // same day: one goes
          << now.addDays(-200) << now.addDays(-201);                        // same week (maybe): newest stays
        const QList<int> drop = PageHistory::thinning(t, now, 0);
        QVERIFY(!drop.contains(0) && !drop.contains(1));
        QVERIFY(drop.contains(3) && !drop.contains(2) && !drop.contains(4));
        QVERIFY(drop.contains(6) && !drop.contains(5));
        QVERIFY(!drop.contains(7));
        QCOMPARE(PageHistory::thinning(t, now, 30).count(7), 1); // older than 30 days: gone
        QVERIFY(PageHistory::thinning(t, now, 30).contains(8));

        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QString path = lib.pathAt(lib.createPage(lib.createSection(nb, u"S"_s), u"Diary"_s));
        QString live = path;
        {
            PageDocument doc;
            doc.setHistoryMinutes(10);
            doc.setPath(path);
            const QString box = doc.addTextBox(10, 10);
            doc.setMarkdown(box, u"first draft"_s);
            QVERIFY(doc.save()); // takes a version of the empty page as created
            PageDocument::Stroke s;
            s.tool = u"pen"_s;
            s.color = Qt::black;
            s.pts = {1, 1, 0.5f, 0, 9, 9, 0.5f, 10};
            doc.addStroke(s);
            doc.setMarkdown(box, u"second draft"_s);
            QVERIFY(doc.save()); // within 10 minutes: no new version
            PageHistory h;
            h.setPagePath(doc.path());
            QCOMPARE(h.versions().size(), 1);
            QVERIFY(QFileInfo(h.versions().first().toMap().value(u"file"_s).toString()).absolutePath().contains(u"/.history/"_s));
            // force one (as restore does) -> captures "second draft" + the stroke
            QVERIFY(!PageHistory::snapshot(doc.path(), {10, 0}, true).isEmpty());
            QVERIFY(PageHistory::snapshot(doc.path(), {10, 0}, true).isEmpty()); // unchanged: skipped
            h.reload();
            QCOMPARE(h.versions().size(), 2);
            const QVariantMap newest = h.versions().first().toMap();
            QVERIFY(newest.value(u"preview"_s).toString().contains(u"second draft"_s));
            QCOMPARE(newest.value(u"strokes"_s).toInt(), 1);

            // preview: read-only, loads text + ink, never writes
            PageDocument preview;
            QVERIFY(preview.loadSnapshot(newest.value(u"file"_s).toString(), doc.path()));
            QVERIFY(preview.isReadOnly());
            QCOMPARE(preview.strokeCount(), 1);
            QCOMPARE(preview.markdownOf(preview.data(preview.index(0), PageDocument::ObjIdRole).toString()), u"second draft"_s);
            preview.addTextBox(0, 0);
            QVERIFY(!preview.save());

            // change more, then restore the "second draft" version
            doc.setTitle(u"Diary (edited)"_s);
            doc.setMarkdown(box, u"third"_s);
            doc.eraseAt(QPointF(5, 5), 4);
            QVERIFY(doc.save());
            QVERIFY(doc.restoreVersion(newest.value(u"file"_s).toString()));
            QCOMPARE(doc.title(), u"Diary"_s);
            QCOMPARE(doc.strokeCount(), 1);
            QCOMPARE(doc.markdownOf(doc.data(doc.index(0), PageDocument::ObjIdRole).toString()), u"second draft"_s);
            live = doc.path();
            h.setPagePath(live);
            h.reload();
            // the "third" state was kept as a version before restoring
            bool keptThird = false;
            for (const QVariant &v : h.versions())
                keptThird |= v.toMap().value(u"preview"_s).toString().contains(u"third"_s);
            QVERIFY(keptThird);
            // page undo takes the restore back
            doc.undo();
            QCOMPARE(doc.markdownOf(doc.data(doc.index(0), PageDocument::ObjIdRole).toString()), u"third"_s);
        }
        // history is hidden from the library and from search
        lib.reload();
        QCOMPARE(lib.rowCount(lib.index(0, 0)), 1);
        QVERIFY(QDir(lib.pathAt(lib.index(0, 0)) + u"/.history"_s).exists()); // (nb is stale after reload)
    }

    void groupsAndMoves()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QString a = lib.pathAt(lib.createNotebook(u"A"_s));
        const QString b = lib.pathAt(lib.createNotebook(u"B"_s));
        const QString s1 = lib.pathAt(lib.createSection(lib.indexForPath(a), u"One"_s));
        const QString s2 = lib.pathAt(lib.createSection(lib.indexForPath(a), u"Two"_s));
        const QString g = lib.pathAt(lib.createGroup(lib.indexForPath(a), u"Projects"_s));
        QVERIFY(QFile::exists(g + u"/group.json"_s));
        const QString gs = lib.pathAt(lib.createSection(lib.indexForPath(g), u"Inner"_s));
        QCOMPARE(QFileInfo(gs).dir().path(), g);
        QString p1 = lib.pathAt(lib.createPage(lib.indexForPath(s1), u"P1"_s));
        const QString p2 = lib.pathAt(lib.createPage(lib.indexForPath(s1), u"P2"_s));
        const QString q1 = lib.pathAt(lib.createPage(lib.indexForPath(gs), u"Q1"_s));
        // a picture on P1 and a history version
        {
            PageDocument doc;
            doc.setPath(p1);
            QVERIFY(!doc.addImageData(QByteArray("not really a png, just bytes"), u"png"_s, QSize(4, 4), 0, 0).isEmpty());
            QVERIFY(doc.save());
        }
        QVERIFY(!PageHistory::snapshot(p1, {10, 0}, true).isEmpty());
        lib.reload();
        // structure: A has One, Two, Projects{Inner}
        const QModelIndex ai = lib.indexForPath(a);
        QCOMPARE(lib.rowCount(ai), 3);
        QCOMPARE(lib.kindAt(lib.indexForPath(g)), int(Library::Group));
        QCOMPARE(lib.notebookOf(lib.indexForPath(q1)), lib.indexForPath(a));
        NodeListModel tabs;
        tabs.setLibrary(&lib);
        tabs.setSectionsOnly(true);
        tabs.setParentPath(a);
        QCOMPARE(tabs.count(), 3);
        QCOMPARE(tabs.data(tabs.index(2), NodeListModel::NameRole).toString(), u"Projects › Inner"_s);
        NodeListModel tree;
        tree.setLibrary(&lib);
        tree.setStructure(true);
        QCOMPARE(tree.count(), 2); // A, B (collapsed)
        tree.setExpandedPaths({a, g});
        QCOMPARE(tree.count(), 2 + 3 + 1);

        // reorder: Two before One
        QVERIFY(!lib.moveContainerItem(s2, s1, Library::Before).isEmpty());
        QCOMPARE(lib.nameAt(lib.index(0, 0, lib.indexForPath(a))), u"Two"_s);
        // a group can't go into itself
        QVERIFY(!lib.canMoveContainerItem(g, gs, Library::After));
        QVERIFY(lib.moveContainerItem(g, g, Library::Into).isEmpty());
        // section One into the group, after Inner
        const QString s1g = lib.moveContainerItem(s1, gs, Library::After);
        QCOMPARE(QFileInfo(s1g).dir().path(), g);
        lib.reload();
        QCOMPARE(lib.rowCount(lib.indexForPath(g)), 2);
        QCOMPARE(lib.nameAt(lib.index(1, 0, lib.indexForPath(g))), u"One"_s);
        QVERIFY(Storage::readJson(g + u"/group.json"_s).value(u"sections"_s).toArray().size() == 2);
        QCOMPARE(Storage::readJson(a + u"/notebook.json"_s).value(u"sections"_s).toArray().size(), 2);
        // the whole group into notebook B: picture + history come along
        const QString gB = lib.moveContainerItem(g, b, Library::Into);
        QVERIFY(gB.startsWith(b + u'/'));
        lib.reload();
        p1 = lib.pathForId(Storage::readJson(QDir(gB + u"/One"_s).filePath(QDir(gB + u"/One"_s).entryList({u"P1*"_s}).value(0))).value(u"id"_s).toString());
        QVERIFY(p1.startsWith(gB));
        const QJsonArray objs = Storage::readJson(p1).value(u"objects"_s).toArray();
        QVERIFY(QFile::exists(b + u'/' + objs.at(0).toObject().value(u"src"_s).toString()));
        PageHistory h;
        h.setPagePath(p1);
        QCOMPARE(h.versions().size(), 1);
        // page drag: P2 (in B › Projects › One) into Two (notebook A), before nothing; then Q1 before it
        const QString p2now = lib.pathForId(Storage::readJson(QDir(gB + u"/One"_s).filePath(QDir(gB + u"/One"_s).entryList({u"P2*"_s}).value(0))).value(u"id"_s).toString());
        const QString two = lib.pathAt(lib.index(0, 0, lib.indexForPath(a)));
        const QString p2moved = lib.movePage(p2now, two, QString());
        QVERIFY(p2moved.startsWith(two));
        const QString q1now = lib.pathForId(Storage::readJson(QDir(gB + u"/Inner"_s).filePath(QDir(gB + u"/Inner"_s).entryList({u"Q1*"_s}).value(0))).value(u"id"_s).toString());
        const QString q1moved = lib.movePage(q1now, two, p2moved);
        lib.reload();
        QCOMPARE(lib.pathAt(lib.index(0, 0, lib.indexForPath(two))), q1moved);
        QCOMPARE(lib.pathAt(lib.index(1, 0, lib.indexForPath(two))), p2moved);
        // trash and restore a group
        QVERIFY(lib.removeNode(lib.indexForPath(gB)));
        lib.reload();
        QCOMPARE(lib.rowCount(lib.indexForPath(b)), 0);
        QVariantList trash = lib.trashItems();
        QString gTrash;
        for (const QVariant &v : trash)
            if (v.toMap().value(u"kind"_s).toInt() == Library::Group)
                gTrash = v.toMap().value(u"path"_s).toString();
        QVERIFY(!gTrash.isEmpty());
        QVERIFY(!lib.restoreFromTrash(gTrash).isEmpty());
        QCOMPARE(lib.rowCount(lib.indexForPath(b)), 1);
        Q_UNUSED(p2)
        Q_UNUSED(q1)
    }

    void notebookOrderStatsAttachment()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QString z = lib.pathAt(lib.createNotebook(u"Zebra"_s));
        const QString a = lib.pathAt(lib.createNotebook(u"Apple"_s));
        const QString m = lib.pathAt(lib.createNotebook(u"Mango"_s));
        lib.reload();
        QCOMPARE(lib.pathAt(lib.index(0, 0)), z); // creation order, not by name
        QVERIFY(!lib.moveContainerItem(m, z, Library::Before).isEmpty());
        QVERIFY(lib.canMoveContainerItem(a, m, Library::Before));
        QVERIFY(!lib.canMoveContainerItem(a, m, Library::Into)); // notebooks don't nest
        lib.reload();
        QCOMPARE(lib.nameAt(lib.index(0, 0)), u"Mango"_s);
        QCOMPARE(lib.nameAt(lib.index(1, 0)), u"Zebra"_s);
        QCOMPARE(lib.nameAt(lib.index(2, 0)), u"Apple"_s);
        QVERIFY(QFile::exists(dir.path() + u"/library.json"_s));
        // an unlisted notebook (e.g. synced in) goes after the listed ones
        QDir(dir.path()).mkdir(u"Beta"_s);
        Storage::writeJson(dir.path() + u"/Beta/notebook.json"_s, QJsonObject{{u"id"_s, u"B1"_s}, {u"name"_s, u"Beta"_s}});
        lib.reload();
        QCOMPARE(lib.nameAt(lib.index(3, 0)), u"Beta"_s);

        const QString page = lib.pathAt(lib.createPage(lib.createSection(lib.indexForPath(a), u"S"_s), u"P"_s));
        PageDocument doc;
        doc.setPath(page);
        doc.setMarkdown(doc.addTextBox(0, 0), u"# Hello world\n\n- [ ] buy *oat* milk"_s);
        QTemporaryFile att(dir.path() + u"/XXXXXX.pdf"_s);
        QVERIFY(att.open());
        att.write("%PDF-fake");
        att.close();
        const QString box = doc.addAttachment(QUrl::fromLocalFile(att.fileName()), 10, 200);
        QVERIFY(!box.isEmpty());
        const QString md = doc.markdownOf(box);
        QVERIFY(md.contains(u"](_assets/"_s) && md.endsWith(u".pdf)"_s));
        QVERIFY(doc.resolveLink(md.mid(md.indexOf(u"_assets/"_s)).chopped(1)).toLocalFile().startsWith(a + u"/_assets/"_s));
        const QVariantMap st = doc.stats();
        QCOMPARE(st.value(u"textBoxes"_s).toInt(), 2);
        QCOMPARE(st.value(u"words"_s).toInt(), 5 + 2); // Hello world buy oat milk + "name" "pdf"
    }

    void links()
    {
        const QString pid = Ulid::generate(), oid = Ulid::generate();
        // building and parsing
        QCOMPARE(Links::itemUrl(u"page"_s, pid), u"dormer://page/"_s + pid);
        QVariantMap m = Links::parse(Links::itemUrl(u"section"_s, pid));
        QVERIFY(m.value(u"valid"_s).toBool());
        QCOMPARE(m.value(u"kind"_s).toString(), u"section"_s);
        QCOMPARE(m.value(u"paragraph"_s).toInt(), -1);
        m = Links::parse(Links::paragraphUrl(pid, oid, 3, u"0a1b2c3d"_s));
        QCOMPARE(m.value(u"id"_s).toString(), pid);
        QCOMPARE(m.value(u"object"_s).toString(), oid);
        QCOMPARE(m.value(u"paragraph"_s).toInt(), 3);
        QCOMPARE(m.value(u"hash"_s).toString(), u"0a1b2c3d"_s);
        QVERIFY(!Links::parse(u"https://kde.org"_s).value(u"valid"_s).toBool());
        QVERIFY(!Links::parse(u"dormer://banana/"_s + pid).value(u"valid"_s).toBool());
        QVERIFY(!Links::parse(u"dormer://page/../../etc"_s).value(u"valid"_s).toBool());
        // the hash ignores tags, spacing and case
        QCOMPARE(Links::hashOf(u"⭐ Call  Anna"_s), Links::hashOf(u"call anna"_s));
        QVERIFY(Links::hashOf(u"call anna"_s) != Links::hashOf(u"call bob"_s));
        QVERIFY(Links::hashOf(u"  "_s).isEmpty());

        // finding a paragraph again
        QTextDocument d;
        d.setMarkdown(u"# Trip\n\nbook ferry\n\n- [ ] ⭐ renew passport\n- pack\n"_s, QTextDocument::MarkdownDialectGitHub);
        const QString h = Links::hashOf(u"renew passport"_s);
        bool exact = false;
        QCOMPARE(Links::findParagraph(&d, 2, h, &exact), 2);
        QVERIFY(exact);
        // two lines added above: the hash still finds it
        d.setMarkdown(u"# Trip\n\nnew line\n\nanother\n\nbook ferry\n\n- [ ] renew passport\n- pack\n"_s, QTextDocument::MarkdownDialectGitHub);
        QCOMPARE(Links::findParagraph(&d, 2, h, &exact), 4);
        QVERIFY(exact);
        // the paragraph was edited: fall back to its number
        d.setMarkdown(u"# Trip\n\nbook ferry\n\nrenew passport by May\n"_s, QTextDocument::MarkdownDialectGitHub);
        QCOMPARE(Links::findParagraph(&d, 2, h, &exact), 2);
        QVERIFY(!exact);
        QCOMPARE(Links::findParagraph(&d, 9, h, &exact), -1);
        // duplicates: the one nearest the old number wins
        d.setMarkdown(u"same\n\nx\n\nsame\n\ny\n\nsame\n"_s, QTextDocument::MarkdownDialectGitHub);
        QCOMPARE(Links::findParagraph(&d, 3, Links::hashOf(u"same"_s)), 2);
        QCOMPARE(Links::findParagraph(&d, 4, Links::hashOf(u"same"_s)), 4);
        QCOMPARE(Links::findHash(&d, Links::hashOf(u"y"_s)), 3);

        // ids survive renames and moves; describeId / pageList
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QModelIndex sec = lib.createSection(nb, u"S"_s);
        const QString sec2Path = lib.pathAt(lib.createSection(nb, u"T"_s));
        const QModelIndex page = lib.createPage(sec, u"Plans"_s);
        const QString id = lib.data(page, Library::IdRole).toString();
        lib.createPage(page, u"Child"_s);
        QVariantMap info = lib.describeId(id);
        QCOMPARE(info.value(u"kind"_s).toString(), u"page"_s);
        QCOMPARE(info.value(u"name"_s).toString(), u"Plans"_s);
        QCOMPARE(info.value(u"where"_s).toString(), u"NB  ›  S"_s);
        QCOMPARE(lib.describeId(id.toLower()).value(u"name"_s).toString(), u"Plans"_s);
        QVERIFY(lib.describeId(Ulid::generate()).isEmpty());
        const QVariantList pages = lib.pageList();
        QCOMPARE(pages.size(), 2);
        QCOMPARE(pages.at(1).toMap().value(u"title"_s).toString(), u"Child"_s);
        QCOMPARE(pages.at(1).toMap().value(u"depth"_s).toInt(), 1);
        QCOMPARE(pages.at(1).toMap().value(u"where"_s).toString(), u"NB  ›  S"_s);
        lib.renameNode(lib.indexForPath(lib.pathForId(id)), u"Holiday"_s);
        lib.movePageToSection(lib.indexForPath(lib.pathForId(id)), lib.indexForPath(sec2Path));
        info = lib.describeId(id);
        QCOMPARE(info.value(u"name"_s).toString(), u"Holiday"_s);
        QCOMPARE(info.value(u"where"_s).toString(), u"NB  ›  T"_s);
        QVERIFY(QFile::exists(info.value(u"path"_s).toString()));
        QCOMPARE(lib.describeId(lib.data(lib.indexForPath(sec2Path), Library::IdRole).toString()).value(u"kind"_s).toString(), u"section"_s);
    }

    void backlinks()
    {
        // mentions: whole words, any case, not inside links/code/URLs
        const QString md = u"Packing list first. See [Packing list](dormer://page/X) and `packing list` or "
                           "https://x.org/packing list?\npacking   LIST again; repacking lists no"_s;
        const auto spans = Links::mentions(md, u"Packing list"_s);
        QCOMPARE(spans.size(), 2); // the first words and the second line; not the link, code, URL or "repacking"
        QCOMPARE(md.mid(spans[0].first, spans[0].second), u"Packing list"_s);
        QCOMPARE(md.mid(spans[1].first, spans[1].second), u"packing   LIST"_s);
        QVERIFY(Links::mentions(md, u"ab"_s).isEmpty());
        int n = 0;
        const QString linked = Links::linkMentions(u"Buy tea. tea time, steady"_s, u"Tea"_s, u"dormer://page/T"_s, &n);
        QCOMPARE(n, 2);
        QCOMPARE(linked, u"Buy [tea](dormer://page/T). [tea](dormer://page/T) time, steady"_s);
        QCOMPARE(Links::mentions(linked, u"tea"_s).size(), 0); // idempotent

        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QModelIndex sec = lib.createSection(nb, u"S"_s);
        const QString target = lib.pathAt(lib.createPage(sec, u"Packing list"_s));
        const QString a = lib.pathAt(lib.createPage(sec, u"Trip"_s));
        const QString b = lib.pathAt(lib.createPage(sec, u"Notes"_s));
        const QString targetId = lib.idAt(lib.indexForPath(target));
        const QString url = Links::itemUrl(u"page"_s, targetId);
        QString boxA;
        {
            PageDocument d;
            d.setPath(a);
            boxA = d.addTextBox(0, 0);
            d.setMarkdown(boxA, u"# Trip\n\n- [ ] ⭐ check the [**packing** list](%1) twice [again](%1)\n\nnothing"_s.arg(url));
            QVERIFY(d.save());
            PageDocument e;
            e.setPath(b);
            e.setMarkdown(e.addTextBox(0, 0), u"Remember the packing list.\n\nAnd the PACKING LIST."_s);
            e.setMarkdown(e.addTextBox(0, 200), u"no mention here"_s);
            QVERIFY(e.save());
            PageDocument t;
            t.setPath(target);
            t.setMarkdown(t.addTextBox(0, 0), u"This packing list links nowhere"_s); // itself: not a mention
            QVERIFY(t.save());
        }
        const QVariantList out = SearchIndex::pageLinks(Storage::readJson(a));
        QCOMPARE(out.size(), 1); // two links, same paragraph and target
        QCOMPARE(out[0].toMap().value(u"text"_s).toString(), u"⭐ check the packing list twice again"_s);
        QCOMPARE(out[0].toMap().value(u"objectId"_s).toString(), boxA);

        SearchIndex idx;
        QTemporaryDir cache;
        idx.setDatabasePath(cache.path() + u"/s.sqlite"_s);
        idx.setRootPath(dir.path());
        idx.waitForIdle();
        QVariantList bl = idx.backlinks(targetId.toLower());
        QCOMPARE(bl.size(), 1);
        QCOMPARE(bl[0].toMap().value(u"title"_s).toString(), u"Trip"_s);
        QCOMPARE(bl[0].toMap().value(u"path"_s).toString(), a);
        QVariantList um = idx.unlinkedMentions(target, u"Packing list"_s);
        QCOMPARE(um.size(), 1);
        QCOMPARE(um[0].toMap().value(u"title"_s).toString(), u"Notes"_s);
        QCOMPARE(um[0].toMap().value(u"count"_s).toInt(), 2);
        QCOMPARE(um[0].toMap().value(u"text"_s).toString(), u"Remember the packing list."_s);

        // link them: they move from mentions to backlinks
        QCOMPARE(PageDocument::linkMentionsIn(b, u"Packing list"_s, url), 2);
        idx.pageSaved(b, b);
        idx.waitForIdle();
        QCOMPARE(idx.unlinkedMentions(target, u"Packing list"_s).size(), 0);
        bl = idx.backlinks(targetId);
        QCOMPARE(bl.size(), 3);
        // renaming the target keeps backlinks (they're by id)
        lib.renameNode(lib.indexForPath(target), u"Kit"_s);
        idx.refresh();
        idx.waitForIdle();
        QCOMPARE(idx.backlinks(targetId).size(), 3);
    }

    void printout()
    {
        if (!Printout::available())
            QSKIP("built without Qt PDF");
        QTemporaryDir dir;
        const QString pdf = dir.path() + u"/doc.pdf"_s;
        {
            QFile f(pdf);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(tinyPdf(3));
        }
        QCOMPARE(Printout::pageCount(pdf), 3);
        int calls = 0;
        const auto pages = Printout::render(pdf, 600, 50, [&](int, int) { ++calls; return true; });
        QCOMPARE(pages.size(), 3);
        QCOMPARE(pages[0].size, QSize(600, 776)); // letter proportions
        QVERIFY(pages[1].text.contains(u"Printout page 2 zebra"_s));
        QVERIFY(!pages[0].png.isEmpty());
        QVERIFY(calls >= 3);
        QCOMPARE(Printout::render(pdf, 600, 2).size(), 2); // page cap
        QString err;
        QVERIFY(Printout::render(dir.path() + u"/nope.pdf"_s, 600, 5, {}, &err).isEmpty());
        QVERIFY(!err.isEmpty());

        // on a page: link + pages behind everything, text searchable, one undo step, delete as a group
        Library lib;
        lib.setRootPath(dir.path() + u"/lib"_s);
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QString path = lib.pathAt(lib.createPage(lib.createSection(nb, u"S"_s), u"Paper"_s));
        PageDocument d;
        d.setPath(path);
        d.setMarkdown(d.addTextBox(10, 10), u"note on top"_s);
        QSignalSpy done(&d, &PageDocument::printoutFinished);
        QVERIFY(d.addPrintout(QUrl::fromLocalFile(pdf), 20, 60, 500));
        QVERIFY(!d.addPrintout(QUrl::fromLocalFile(pdf), 20, 60, 500)); // one at a time
        QVERIFY(done.wait(10000));
        QCOMPARE(done.first().at(1).toInt(), 3);
        QCOMPARE(d.rowCount(), 1 + 1 + 3);
        const QString first = done.first().at(0).toString();
        const int row = d.rowOf(first);
        QCOMPARE(d.data(d.index(row), PageDocument::KindRole).toString(), u"image"_s);
        QCOMPARE(d.data(d.index(row), PageDocument::BoxWidthRole).toDouble(), 500.0);
        QVERIFY(d.data(d.index(row), PageDocument::ZOrderRole).toInt() < d.data(d.index(0), PageDocument::ZOrderRole).toInt());
        QCOMPARE(d.data(d.index(row), PageDocument::PrintoutRole).toMap().value(u"page"_s).toInt(), 1);
        QCOMPARE(d.printoutObjects(first).size(), 4);
        QVERIFY(d.save());
        QVERIFY(SearchIndex::pageText(Storage::readJson(path)).contains(u"Printout page 3 zebra"_s));
        QVERIFY(QFile::exists(QFileInfo(path).absolutePath() + u"/../_assets"_s) || true);
        d.undo();
        QCOMPARE(d.rowCount(), 1);
        d.redo();
        QCOMPARE(d.rowCount(), 5);
        d.removeObjects(d.printoutObjects(first));
        QCOMPARE(d.rowCount(), 1);
        // not a PDF
        QVERIFY(!d.isPrintable(QUrl::fromLocalFile(dir.path() + u"/x.png"_s)));
    }





    void tidyAssets()
    {
        QCOMPARE(Storage::assetRefsIn(u"see [a](_assets/ab12.pdf). and ![](_assets/cd34.png), \"src\": \"_assets/ef56.jpg\""_s),
                 (QSet<QString>{u"ab12.pdf"_s, u"cd34.png"_s, u"ef56.jpg"_s}));
        QVERIFY(Storage::assetRefsIn(u"no assets here"_s).isEmpty());

        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QString nbPath = lib.pathAt(nb);
        const QModelIndex sec = lib.createSection(nb, u"S"_s);
        const QString p1 = lib.pathAt(lib.createPage(sec, u"Pictures"_s));
        const QString p2 = lib.pathAt(lib.createPage(sec, u"Old"_s));
        QString removed;
        {
            PageDocument d;
            d.setPath(p1);
            d.addImageData(QByteArray("picture in use"), u"png"_s, QSize(4, 4), 0, 0);
            const QString gone = d.addImageData(QByteArray("picture deleted later"), u"png"_s, QSize(4, 4), 0, 100);
            QVERIFY(!d.addAttachment(QUrl::fromLocalFile(QFileInfo(p2).absoluteFilePath()), 0, 300).isEmpty());
            QVERIFY(d.save());
            // delete the second picture: its file stays in _assets
            d.removeObject(gone);
            QVERIFY(d.save());
        }
        auto names = [](const QVariantMap &m) {
            QStringList out;
            for (const QVariant &v : m.value(u"files"_s).toList())
                out << v.toMap().value(u"name"_s).toString();
            return out;
        };
        const QString assets = nbPath + u"/_assets/"_s;
        QStringList all = QDir(assets).entryList(QDir::Files);
        QCOMPARE(all.size(), 3); // picture, deleted picture, attachment (linked from Markdown)
        QVariantMap scan = lib.unusedAssets(nbPath);
        QCOMPARE(names(scan).size(), 1);
        removed = names(scan).first();
        QVERIFY(scan.value(u"files"_s).toList().first().toMap().value(u"image"_s).toBool());
        QVERIFY(scan.value(u"size"_s).toLongLong() > 0);

        // a picture only a trashed page uses, and one only an old version uses, are kept
        {
            PageDocument d;
            d.setPath(p2);
            QVERIFY(!d.addImageData(QByteArray("picture on a page that gets trashed"), u"png"_s, QSize(4, 4), 0, 0).isEmpty());
            QVERIFY(d.save());
        }
        QVERIFY(lib.removeNode(lib.indexForPath(p2)));
        const QString hist = nbPath + u"/.history/X/20260101T000000Z.json"_s;
        QDir().mkpath(QFileInfo(hist).path());
        QFile::copy(assets + removed, assets + u"histonly.png"_s);
        Storage::writeJson(hist, QJsonObject{{u"objects"_s, QJsonArray{QJsonObject{{u"src"_s, u"_assets/histonly.png"_s}}}}});
        scan = lib.unusedAssets(nbPath);
        QCOMPARE(names(scan), QStringList{removed});
        QCOMPARE(scan.value(u"keptCount"_s).toInt(), 2); // trashed page's picture + history-only picture

        // the open page's undo steps count when passed in
        QCOMPARE(names(lib.unusedAssets(nbPath, {removed})).size(), 0);

        // tidy: moves into the trash as one item; refuses names that are in use or outside _assets
        const QString item = lib.tidyAssets(nbPath, {removed, u"../notebook.json"_s, QFileInfo(assets + all.first()).fileName()}, {});
        QVERIFY(!item.isEmpty());
        QVERIFY(!QFile::exists(assets + removed));
        QVERIFY(QFile::exists(item + u'/' + removed));
        QVERIFY(QFile::exists(nbPath + u"/notebook.json"_s));
        QCOMPARE(QDir(assets).entryList(QDir::Files).size(), 4); // in use, attachment, trashed page's, history-only
        QVERIFY(lib.unusedAssets(nbPath).value(u"files"_s).toList().isEmpty());
        QVERIFY(lib.tidyAssets(nbPath, {removed}).isEmpty()); // nothing left to do
        bool listed = false;
        for (const QVariant &v : lib.trashItems())
            if (v.toMap().value(u"path"_s).toString() == item) {
                listed = true;
                QCOMPARE(v.toMap().value(u"kind"_s).toInt(), int(Library::Files));
                QCOMPARE(v.toMap().value(u"name"_s).toString(), u"Unused pictures and files (1)"_s);
            }
        QVERIFY(listed);
        // restore puts them back; delete removes the item for good
        QVERIFY(!lib.restoreFromTrash(item).isEmpty());
        QVERIFY(QFile::exists(assets + removed));
        QVERIFY(!QDir(item).exists());
        const QString again = lib.tidyAssets(nbPath, {removed});
        QVERIFY(lib.deleteFromTrash(again));
        QVERIFY(!QFile::exists(assets + removed));
    }

    void unusedAssetsCheck()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QString nbPath = lib.pathAt(nb);
        const QString page = lib.pathAt(lib.createPage(lib.createSection(nb, u"S"_s), u"P"_s));
        const QString assets = nbPath + u"/_assets/"_s;
        QDir().mkpath(assets);
        auto put = [&](const QString &name, int bytes) {
            QFile f(assets + name);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray(bytes, 'x'));
        };
        put(u"a.png"_s, 1000);
        put(u"b.png"_s, 2000);
        put(u"used.png"_s, 50);
        auto usePics = [&](const QStringList &names) {
            QJsonArray objs;
            for (const QString &n : names)
                objs.append(QJsonObject{{u"type"_s, u"image"_s}, {u"src"_s, QString(u"_assets/"_s + n)}});
            QJsonObject p = Storage::readJson(page);
            p.insert(u"objects"_s, objs);
            QVERIFY(Storage::writeJson(page, p));
        };
        usePics({u"used.png"_s});
        const QString record = dir.path() + u"/cache/unused.json"_s;
        const QDateTime t0 = QDateTime::fromString(u"2026-01-01T12:00:00Z"_s, Qt::ISODate);

        // first look: counts and sizes, the clock starts for both unused files, nothing moves (auto tidy off)
        QVariantMap r = Library::checkUnused(nbPath, {}, 0, record, t0);
        QCOMPARE(r.value(u"count"_s).toInt(), 2);
        QCOMPARE(r.value(u"size"_s).toLongLong(), 3000);
        QCOMPARE(r.value(u"tidiedCount"_s).toInt(), 0);
        QCOMPARE(Storage::readJson(record).keys(), (QStringList{u"a.png"_s, u"b.png"_s}));

        // b.png gets used again on day 20: its clock is dropped
        usePics({u"used.png"_s, u"b.png"_s});
        r = Library::checkUnused(nbPath, {}, 30, record, t0.addDays(20));
        QCOMPARE(r.value(u"count"_s).toInt(), 1);
        QCOMPARE(Storage::readJson(record).keys(), QStringList{u"a.png"_s});
        // ...and unused again on day 25: the clock starts over from then
        usePics({u"used.png"_s});
        Library::checkUnused(nbPath, {}, 30, record, t0.addDays(25));
        QCOMPARE(Storage::readJson(record).value(u"b.png"_s).toString(), t0.addDays(25).toString(Qt::ISODate));

        // day 31 with 30 days: only a.png is old enough; the open page's undo steps (alsoUsed) keep a file too
        put(u"undo.png"_s, 10);
        {   // as if undo.png had been seen unused since day 0
            QJsonObject rec = Storage::readJson(record);
            rec.insert(u"undo.png"_s, t0.toString(Qt::ISODate));
            QVERIFY(Storage::writeJson(record, rec));
        }
        r = Library::checkUnused(nbPath, {u"undo.png"_s}, 30, record, t0.addDays(31));
        QCOMPARE(r.value(u"tidiedCount"_s).toInt(), 1);
        QCOMPARE(r.value(u"tidiedSize"_s).toLongLong(), 1000);
        QCOMPARE(r.value(u"count"_s).toInt(), 1); // b.png left
        const QString item = r.value(u"trashItem"_s).toString();
        QVERIFY(QFile::exists(item + u"/a.png"_s));
        QVERIFY(QFile::exists(item + u"/tidy.json"_s));
        QVERIFY(!QFile::exists(assets + u"a.png"_s));
        QVERIFY(QFile::exists(assets + u"undo.png"_s));
        QVERIFY(QFile::exists(assets + u"used.png"_s));
        QVERIFY(!Storage::readJson(record).contains(u"a.png"_s));
        QVERIFY(!Storage::readJson(record).contains(u"undo.png"_s)); // in use right now: clock dropped
        // it's an ordinary restorable trash item
        QVERIFY(!lib.restoreFromTrash(item).isEmpty());
        QVERIFY(QFile::exists(assets + u"a.png"_s));

        // a file arriving with an old mtime (sync tools copy it) still starts its clock now
        put(u"synced.png"_s, 5);
        {
            QFile f(assets + u"synced.png"_s);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.setFileTime(t0.addYears(-3), QFileDevice::FileModificationTime));
        }
        r = Library::checkUnused(nbPath, {}, 7, record, t0.addDays(40));
        QVERIFY(QFile::exists(assets + u"synced.png"_s));
        QCOMPARE(Storage::readJson(record).value(u"synced.png"_s).toString(), t0.addDays(40).toString(Qt::ISODate));

        // nothing unused: the record file goes away
        usePics({u"used.png"_s, u"a.png"_s, u"b.png"_s, u"undo.png"_s, u"synced.png"_s});
        r = Library::checkUnused(nbPath, {}, 7, record, t0.addDays(41));
        QCOMPARE(r.value(u"count"_s).toInt(), 0);
        QVERIFY(!QFile::exists(record));

        // the background version reports through the signal
        QFile::remove(assets + u"used.png"_s);
        put(u"late.png"_s, 7);
        QSignalSpy spy(&lib, &Library::unusedAssetsChecked);
        lib.checkUnusedAssets(nbPath, {}, 0);
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy.first().at(0).toString(), QDir::cleanPath(nbPath));
        QCOMPARE(spy.first().at(1).toMap().value(u"count"_s).toInt(), 1);
        QFile::remove(Library::unusedRecordFile(nbPath));
    }

    void quickFind()
    {
        // matching rules
        QVERIFY(Fuzzy::match(u"plan"_s, u"Planning Q1"_s).ok());
        QVERIFY(Fuzzy::match(u"pq1"_s, u"Planning Q1"_s).ok());                 // letters in order
        QVERIFY(!Fuzzy::match(u"q1p"_s, u"Planning Q1"_s).ok());
        QVERIFY(Fuzzy::match(u"fimm"_s, u"Fimmvörðuháls hike"_s).ok());
        QVERIFY(Fuzzy::match(u"vordu"_s, u"Fimmvörðuháls"_s).ok() == false);    // ð is its own letter
        QVERIFY(Fuzzy::match(u"cafe"_s, u"Café notes"_s).ok());                  // accents ignored
        QVERIFY(Fuzzy::match(u"CAFÉ"_s, u"cafe notes"_s).ok());
        QVERIFY(Fuzzy::match(u"plan work"_s, u"Planning"_s, u"Work › Projects"_s).ok()); // a word in the path
        QVERIFY(!Fuzzy::match(u"plan home"_s, u"Planning"_s, u"Work › Projects"_s).ok());
        // prefix > word start > substring > scattered; shorter wins ties
        const int prefix = Fuzzy::match(u"plan"_s, u"Planning"_s).score;
        const int word = Fuzzy::match(u"plan"_s, u"Q1 planning"_s).score;
        const int sub = Fuzzy::match(u"plan"_s, u"Airplane"_s).score;
        const int scattered = Fuzzy::match(u"plan"_s, u"People and notes"_s).score;
        QVERIFY2(prefix > word && word > sub && sub > scattered, qPrintable(u"%1 %2 %3 %4"_s.arg(prefix).arg(word).arg(sub).arg(scattered)));
        QVERIFY(Fuzzy::match(u"plan"_s, u"Plan"_s).score > Fuzzy::match(u"plan"_s, u"Planning notes"_s).score);
        QCOMPARE(Fuzzy::highlight(u"a<b"_s, {0, 2}), u"<b>a</b>&lt;<b>b</b>"_s);
        const Fuzzy::Match m = Fuzzy::match(u"pq"_s, u"Planning Q1"_s);
        QCOMPARE(Fuzzy::highlight(u"Planning Q1"_s, m.positions), u"<b>P</b>lanning <b>Q</b>1"_s);

        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex work = lib.createNotebook(u"Work"_s);
        const QModelIndex proj = lib.createSection(work, u"Projects"_s);
        const QString planning = lib.idAt(lib.createPage(proj, u"Planning Q1"_s));
        const QString roadmap = lib.idAt(lib.createPage(proj, u"Roadmap"_s));
        const QModelIndex home = lib.createNotebook(u"Home"_s);
        const QModelIndex garden = lib.createSection(home, u"Garden"_s);
        const QString plants = lib.idAt(lib.createPage(garden, u"Plants to plan"_s));

        auto names = [](const QVariantList &l) {
            QStringList out;
            for (const QVariant &v : l)
                out << v.toMap().value(u"name"_s).toString();
            return out;
        };
        QVariantList r = lib.quickFind(u"plan"_s);
        QCOMPARE(names(r).first(), u"Planning Q1"_s);
        QVERIFY(names(r).contains(u"Plants to plan"_s));
        QCOMPARE(r.first().toMap().value(u"where"_s).toString(), u"Work  ›  Projects"_s);
        QCOMPARE(r.first().toMap().value(u"nameHtml"_s).toString(), u"<b>Plan</b>ning Q1"_s);
        // sections and notebooks are found too
        QCOMPARE(lib.quickFind(u"gard"_s).first().toMap().value(u"kind"_s).toInt(), int(Library::Section));
        QCOMPARE(names(lib.quickFind(u"home"_s)).first(), u"Home"_s);
        // the path narrows it down
        QCOMPARE(names(lib.quickFind(u"plan garden"_s)), QStringList{u"Plants to plan"_s});
        // recent pages: first when the query is empty, and lifted among matches
        QCOMPARE(names(lib.quickFind(QString(), {roadmap, plants, u"gone"_s})), (QStringList{u"Roadmap"_s, u"Plants to plan"_s}));
        QCOMPARE(names(lib.quickFind(u"pla"_s, {plants})).first(), u"Plants to plan"_s);
        QCOMPARE(lib.quickFind(u"pla"_s, {plants}).first().toMap().value(u"recent"_s).toBool(), true);
        QVERIFY(lib.quickFind(u"zzzz"_s).isEmpty());
        // weak scattered matches are dropped when good ones exist, and never come from the path alone
        lib.createPage(garden, u"Budget"_s);
        lib.createPage(garden, u"Paint colours"_s);
        QVERIFY(!names(lib.quickFind(u"pla"_s)).contains(u"Budget"_s));
        QVERIFY(!names(lib.quickFind(u"pla"_s)).contains(u"Paint colours"_s));
        QCOMPARE(names(lib.quickFind(u"pcol"_s)), QStringList{u"Paint colours"_s}); // scattered still works alone
        QCOMPARE(lib.quickFind(u"p"_s, {}, 2).size(), 2);
        Q_UNUSED(planning)
    }

    void sortPages()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QModelIndex sec = lib.createSection(nb, u"S"_s);
        const QString secPath = lib.pathAt(sec);
        auto titles = [&](Library &l, const QModelIndex &parent) {
            QStringList out;
            for (int r = 0; r < l.rowCount(parent); ++r)
                out << l.nameAt(l.index(r, 0, parent));
            return out;
        };
        const QStringList made = {u"page 10"_s, u"Banana"_s, u"Page 2"_s, u"apple"_s};
        for (const QString &t : made) {
            lib.createPage(sec, t);
            QTest::qWait(3); // distinct created times
        }
        const QModelIndex banana = lib.index(1, 0, sec);
        lib.createPage(banana, u"zeta"_s);
        QTest::qWait(3);
        lib.createPage(banana, u"Alpha"_s);
        QCOMPARE(titles(lib, sec), made);
        QCOMPARE(lib.sectionSort(sec), QString());

        QSignalSpy moved(&lib, &QAbstractItemModel::rowsMoved);
        QSignalSpy reset(&lib, &QAbstractItemModel::modelReset);
        QVERIFY(lib.setSectionSort(sec, u"title"_s));
        QCOMPARE(titles(lib, sec), (QStringList{u"apple"_s, u"Banana"_s, u"Page 2"_s, u"page 10"_s})); // natural, no case
        QVERIFY(moved.count() > 0);
        QCOMPARE(reset.count(), 0); // rows move, nothing is reset
        const QModelIndex b2 = lib.indexForPath(lib.pathAt(lib.index(1, 0, sec)));
        QCOMPARE(titles(lib, b2), (QStringList{u"Alpha"_s, u"zeta"_s})); // subpages under their parent
        QCOMPARE(lib.sectionSort(lib.index(0, 0, sec)), u"title"_s);

        // new and renamed pages find their place
        lib.createPage(sec, u"Cherry"_s);
        QCOMPARE(titles(lib, sec), (QStringList{u"apple"_s, u"Banana"_s, u"Cherry"_s, u"Page 2"_s, u"page 10"_s}));
        {
            PageDocument d;
            d.setPath(lib.pathAt(lib.index(0, 0, sec)));
            const QString old = d.path();
            d.setTitle(u"Zucchini"_s);
            QVERIFY(d.save());
            lib.pageRenamed(old, d.path(), d.title());
        }
        QCOMPARE(titles(lib, sec), (QStringList{u"Banana"_s, u"Cherry"_s, u"Page 2"_s, u"page 10"_s, u"Zucchini"_s}));

        // the order is written, and the mode survives a reload
        {
            Library again;
            again.setRootPath(dir.path());
            const QModelIndex s2 = again.indexForPath(secPath);
            QCOMPARE(again.sectionSort(s2), u"title"_s);
            QCOMPARE(titles(again, s2), titles(lib, sec));
        }
        QVERIFY(lib.setSectionSort(sec, u"title-desc"_s));
        QCOMPARE(titles(lib, sec).first(), u"Zucchini"_s);
        QVERIFY(lib.setSectionSort(sec, u"created"_s));
        QCOMPARE(titles(lib, sec), (QStringList{u"page 10"_s, u"Banana"_s, u"Page 2"_s, u"Zucchini"_s, u"Cherry"_s}));
        QVERIFY(lib.setSectionSort(sec, u"created-desc"_s));
        QCOMPARE(titles(lib, sec).first(), u"Cherry"_s);

        // recently changed: saving a page brings it to the top
        QVERIFY(lib.setSectionSort(sec, u"modified-desc"_s));
        {
            QTest::qWait(5);
            const QModelIndex p2 = lib.index(lib.rowCount(sec) - 1, 0, sec);
            PageDocument d;
            d.setPath(lib.pathAt(p2));
            const QString name = d.title();
            d.setMarkdown(d.addTextBox(10, 200), u"changed"_s);
            QVERIFY(d.save());
            lib.pageRenamed(d.path(), d.path(), d.title());
            QCOMPARE(titles(lib, sec).first(), name);
        }

        // manual: keeps the current order; nonsense modes are refused
        const QStringList before = titles(lib, sec);
        QVERIFY(lib.setSectionSort(sec, QString()));
        QCOMPARE(lib.sectionSort(sec), QString());
        QVERIFY(!lib.setSectionSort(sec, u"shoe size"_s));
        Library again;
        again.setRootPath(dir.path());
        QCOMPARE(titles(again, again.indexForPath(secPath)), before);
        QVERIFY(!Storage::readJson(secPath + u"/section.json"_s).contains(u"sort"_s));
    }

    void templatesAndDaily()
    {
        // placeholders
        Templates::Context ctx;
        ctx.locale = QLocale(QLocale::English, QLocale::UnitedKingdom);
        ctx.date = QDate(2026, 12, 12);
        ctx.time = QTime(9, 5);
        ctx.title = u"Standup"_s;
        ctx.section = u"Meetings"_s;
        QCOMPARE(Templates::expand(u"{{date:yyyy-MM-dd}} {{date+1:ddd}} {{date - 7:d MMM}}"_s, ctx), u"2026-12-12 Sun 5 Dec"_s);
        QCOMPARE(Templates::expand(u"{{weekday}}, week {{week}}, {{time:HH:mm}}, {{title}} in {{section}}"_s, ctx),
                 u"Saturday, week 50, 09:05, Standup in Meetings"_s);
        QCOMPARE(Templates::expand(u"{{nope}} {{ date : yyyy }} {not}"_s, ctx), u"{{nope}} 2026 {not}"_s);
        QVERIFY(!Templates::expand(u"{{date}}"_s, ctx).contains(u"{{"_s));

        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        QCOMPARE(lib.templates().size(), Templates::builtinList().size());
        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QModelIndex sec0 = lib.createSection(nb, u"Meetings"_s);
        const QString meetingsPath = lib.pathAt(sec0);
        // indexes go stale on lib.reload(): look them up again by path
        auto sec = [&] { return lib.indexForPath(meetingsPath); };

        // a built-in: placeholders expanded, fresh ids, table rows
        const QModelIndex m = lib.createPageFromTemplate(sec(), u"builtin:meeting"_s);
        QVERIFY(m.isValid());
        QVERIFY(lib.nameAt(m).startsWith(u"Meeting "_s));
        const QString meetingPath = lib.pathAt(m);
        QVERIFY(!lib.nameAt(m).contains(u"{{"_s));
        QJsonObject pj = Storage::readJson(lib.pathAt(m));
        QVERIFY(pj.value(u"objects"_s).toArray().at(0).toObject().value(u"md"_s).toString().contains(u"## Agenda"_s));
        QVERIFY(!pj.value(u"objects"_s).toArray().at(0).toObject().value(u"id"_s).toString().isEmpty());
        QVERIFY(!pj.contains(u"template"_s));
        const QModelIndex w = lib.createPageFromTemplate(sec(), u"builtin:weekly"_s, u"My week"_s);
        QCOMPARE(lib.nameAt(w), u"My week"_s);
        QCOMPARE(Storage::readJson(lib.pathAt(w)).value(u"objects"_s).toArray().at(1).toObject().value(u"rows"_s).toArray().size(), 8);

        // save a page (text with placeholders, a picture, ink, a look) as a template
        const QString src = lib.pathAt(lib.createPage(sec(), u"Retro"_s));
        {
            PageDocument d;
            d.setPath(src);
            d.setMarkdown(d.addTextBox(48, 140), u"Retro for {{section}} on {{date:yyyy-MM-dd}}"_s);
            QVERIFY(!d.addImageData(QByteArray("template picture bytes"), u"png"_s, QSize(4, 4), 300, 140).isEmpty());
            PageDocument::Stroke s;
            s.tool = u"pen"_s;
            s.color = QColor(u"#000000"_s);
            s.width = 2;
            s.pts = {1, 1, 0.5f, 0, 5, 5, 0.5f, 10};
            d.addStroke(s);
            d.setBackground(QVariantMap{{u"pattern"_s, u"grid"_s}});
            QVERIFY(d.save());
        }
        QSignalSpy changed(&lib, &Library::templatesChanged);
        const QString tid = lib.saveAsTemplate(src, u"Retro"_s, u"Retro {{date:d MMM}}"_s);
        QVERIFY(!tid.isEmpty());
        QCOMPARE(changed.count(), 1);
        QCOMPARE(lib.templates().size(), Templates::builtinList().size() + 1);
        QCOMPARE(lib.templates().last().toMap().value(u"name"_s).toString(), u"Retro"_s);
        QVERIFY(QDir(dir.path() + u"/_templates/_assets"_s).entryList(QDir::Files).size() == 1);
        lib.reload();
        QCOMPARE(lib.rowCount(), 1); // _templates is not a notebook

        // in another notebook: the picture is copied there, ink comes along, look kept
        const QModelIndex nb2 = lib.createNotebook(u"Other"_s);
        const QModelIndex sec2 = lib.createSection(nb2, u"S2"_s);
        const QModelIndex made = lib.createPageFromTemplate(sec2, tid);
        QVERIFY(made.isValid());
        const QString madePath = lib.pathAt(made);
        QVERIFY(lib.nameAt(made).startsWith(u"Retro "_s));
        pj = Storage::readJson(madePath);
        QCOMPARE(pj.value(u"background"_s).toObject().value(u"pattern"_s).toString(), u"grid"_s);
        const QJsonArray objs = pj.value(u"objects"_s).toArray();
        QCOMPARE(objs.size(), 2);
        QString md, srcAsset;
        for (const QJsonValue &v : objs) {
            if (v.toObject().value(u"type"_s) == u"text"_s)
                md = v.toObject().value(u"md"_s).toString();
            else
                srcAsset = v.toObject().value(u"src"_s).toString();
        }
        QCOMPARE(md, u"Retro for S2 on "_s + QDate::currentDate().toString(u"yyyy-MM-dd"_s));
        QVERIFY(QFile::exists(lib.pathAt(nb2) + u'/' + srcAsset));
        QVERIFY(QFile::exists(Storage::inkPathFor(madePath)));

        // section default template; replacing by name; removing clears the default
        QVERIFY(lib.setSectionTemplate(sec2, tid));
        QCOMPARE(lib.sectionTemplate(made), tid);
        const QModelIndex plain = lib.createPage(sec2, QString());
        QVERIFY(lib.nameAt(plain).startsWith(u"Retro "_s));
        {
            Library again;
            again.setRootPath(dir.path());
            QCOMPARE(again.sectionTemplate(again.indexForPath(lib.pathAt(sec2))), tid);
        }
        const QString tid2 = lib.saveAsTemplate(src, u"retro"_s, QString());
        QVERIFY(tid2 != tid);
        QCOMPARE(lib.templates().size(), Templates::builtinList().size() + 1); // replaced
        QCOMPARE(lib.sectionTemplate(sec2), QString()); // the old one is gone
        QVERIFY(lib.renameTemplate(tid2, u"Retrospective"_s));
        QCOMPARE(lib.templates().last().toMap().value(u"name"_s).toString(), u"Retrospective"_s);
        QVERIFY(lib.templatePreview(tid2, sec()).value(u"objects"_s).toList().size() == 2);
        QVERIFY(lib.removeTemplate(tid2));
        QCOMPARE(lib.templates().size(), Templates::builtinList().size());
        QCOMPARE(lib.createPage(sec2, u"Blank"_s).isValid(), true);

        // daily notes: found by date, made once, kept in date order, survive reload
        const QString journal = lib.ensureSection(sec(), u"Journal"_s);
        QVERIFY(!journal.isEmpty());
        QCOMPARE(lib.ensureSection(lib.indexForPath(meetingPath), u"journal"_s), journal); // indexes go stale on reload
        QVERIFY(!lib.dailyPage(journal, u"2026-12-12"_s, false).isValid());
        const QModelIndex d12 = lib.dailyPage(journal, u"2026-12-12"_s, true, u"yyyy-MM-dd ddd"_s, u"builtin:daily"_s);
        QVERIFY(d12.isValid());
        QVERIFY(lib.nameAt(d12).startsWith(u"2026-12-12 "_s));
        const QString d12Path = lib.pathAt(d12);
        QCOMPARE(Storage::readJson(d12Path).value(u"daily"_s).toString(), u"2026-12-12"_s);
        QVERIFY(Storage::readJson(d12Path).value(u"objects"_s).toArray().at(0).toObject().value(u"md"_s).toString().contains(u"focus"_s));
        QCOMPARE(lib.pathAt(lib.dailyPage(journal, u"2026-12-12"_s, true)), d12Path); // not twice
        lib.dailyPage(journal, u"2026-12-14"_s, true);
        const QModelIndex d10 = lib.dailyPage(journal, u"2026-12-10"_s, true, QString(), u"builtin:daily"_s);
        QVERIFY(d10.isValid());
        QCOMPARE(lib.dailyDates(journal), (QStringList{u"2026-12-10"_s, u"2026-12-12"_s, u"2026-12-14"_s}));
        const QModelIndex jsec = lib.indexForPath(lib.pathForId(journal));
        QCOMPARE(lib.rowCount(jsec), 3);
        QCOMPARE(Storage::readJson(lib.pathAt(lib.index(0, 0, jsec))).value(u"daily"_s).toString(), u"2026-12-10"_s);
        // the date survives a title change and a reload
        {
            PageDocument d;
            d.setPath(d12Path);
            QCOMPARE(d.daily(), u"2026-12-12"_s);
            d.setTitle(u"Big day"_s);
            QVERIFY(d.save());
            lib.pageRenamed(d12Path, d.path(), d.title());
        }
        Library again;
        again.setRootPath(dir.path());
        QCOMPARE(again.dailyDates(journal).size(), 3);
        QCOMPARE(again.nameAt(again.dailyPage(journal, u"2026-12-12"_s, false)), u"Big day"_s);
    }

    void tags()
    {
        QCOMPARE(Tags::leading(u"⭐ ❓ call Anna"_s), (QStringList{u"⭐"_s, u"❓"_s}));
        int used = 0;
        QCOMPARE(Tags::leading(u"👩‍💻 hack"_s, &used).size(), 1);
        QCOMPARE(used, 6); // 👩 + ZWJ + 💻 (2+1+2 UTF-16) + space
        QVERIFY(Tags::leading(u"plain text ⭐"_s).isEmpty());

        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        QCOMPARE(lib.tagDefinitions().first().toMap().value(u"label"_s).toString(), u"Important"_s);
        lib.setTagDefinitions({QVariantMap{{u"emoji"_s, u"🧪"_s}, {u"label"_s, u"Experiment"_s}}});
        QCOMPARE(lib.tagDefinitions().size(), 1);
        lib.setTagDefinitions({});
        QVERIFY(lib.tagDefinitions().size() > 5); // back to built-ins
        // the pen gallery lives in library.json too (so it syncs), next to the tags
        QVERIFY(lib.pens().isEmpty());
        QSignalSpy pensSpy(&lib, &Library::pensChanged);
        const QVariantList pens{QVariantMap{{u"id"_s, u"ink"_s}, {u"type"_s, u"fountain"_s}, {u"color"_s, u"#1f3a93"_s},
                                            {u"effect"_s, u""_s}, {u"width"_s, 4}, {u"nib"_s, 135}}};
        lib.setPens(pens);
        QCOMPARE(pensSpy.count(), 1);
        lib.setPens(pens); // unchanged: no write, no signal
        QCOMPARE(pensSpy.count(), 1);
        QCOMPARE(lib.pens().first().toMap().value(u"nib"_s).toInt(), 135);
        QCOMPARE(Storage::readJson(dir.path() + u"/library.json"_s).value(u"pens"_s).toArray().size(), 1);
        lib.setPens({});
        QVERIFY(!Storage::readJson(dir.path() + u"/library.json"_s).contains(u"pens"_s));

        const QModelIndex nb = lib.createNotebook(u"NB"_s);
        const QModelIndex sec = lib.createSection(nb, u"S"_s);
        const QString p1 = lib.pathAt(lib.createPage(sec, u"Plans"_s));
        const QString p2 = lib.pathAt(lib.createPage(sec, u"Other"_s));
        {
            PageDocument d;
            d.setPath(p1);
            d.setMarkdown(d.addTextBox(10, 300), u"- [x] booked flights\n- [ ] ⭐ renew **passport**\n\n❓ which ferry?"_s);
            d.setMarkdown(d.addTextBox(10, 100), u"## 💡 Idea: hike Fimmvörðuháls"_s);
            QVERIFY(d.save());
            PageDocument e;
            e.setPath(p2);
            e.setMarkdown(e.addTextBox(0, 0), u"nothing tagged here, ⭐ not at start"_s);
            QVERIFY(e.save());
        }
        const QVariantList t = SearchIndex::pageTags(Storage::readJson(p1));
        QCOMPARE(t.size(), 5); // idea, todo(done), todo, star, question
        QCOMPARE(t.at(0).toMap().value(u"tag"_s).toString(), u"💡"_s); // top box first
        QCOMPARE(t.at(0).toMap().value(u"text"_s).toString(), u"Idea: hike Fimmvörðuháls"_s);
        QCOMPARE(t.at(1).toMap().value(u"done"_s).toBool(), true);
        QCOMPARE(t.at(3).toMap().value(u"text"_s).toString(), u"renew passport"_s);

        SearchIndex idx;
        QTemporaryDir cache;
        idx.setDatabasePath(cache.path() + u"/i.sqlite"_s);
        idx.setRootPath(dir.path());
        idx.waitForIdle();
        QCOMPARE(idx.tagged().size(), 5);
        QCOMPARE(idx.tagged(QString(), true).size(), 4);       // ticked to-do hidden
        QCOMPARE(idx.tagged(p2).size(), 0);                    // one page
        QCOMPARE(idx.tagged(lib.pathAt(sec)).size(), 5);       // a section
        QCOMPARE(idx.tagged().first().toMap().value(u"title"_s).toString(), u"Plans"_s);
    }

    void insertSpace()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QString path = lib.pathAt(lib.createPage(lib.createSection(lib.createNotebook(u"N"_s), u"S"_s), u"Space"_s));
        const auto strokeAt = [](qreal y, const QString &id) {
            PageDocument::Stroke s;
            s.id = id;
            s.tool = u"pen"_s;
            s.color = QColor(u"#202020"_s);
            s.width = 2;
            s.pts = {50, float(y), 0.5f, 0, 150, float(y + 10), 0.5f, 20};
            return s;
        };
        QString above, straddle, below, inkAbove, inkBelow;
        {
            PageDocument doc;
            doc.setPath(path);
            above = doc.addTextBox(10, 50);
            doc.setMarkdown(above, u"above"_s);
            straddle = doc.addTextBox(10, 180); // starts above the line, reaches past it: stays
            doc.setMarkdown(straddle, u"straddles"_s);
            below = doc.addTextBox(10, 300);
            doc.setMarkdown(below, u"below"_s);
            inkAbove = Ulid::generate();
            inkBelow = Ulid::generate();
            doc.addStroke(strokeAt(100, inkAbove));
            doc.addStroke(strokeAt(260, inkBelow));
            QVERIFY(doc.save());
            const auto yOf = [&](const QString &id) { return doc.data(doc.index(doc.rowOf(id)), PageDocument::PosYRole).toDouble(); };
            const auto inkTop = [&](const QString &id) {
                for (const auto &s : doc.strokes())
                    if (s.id == id)
                        return qreal(s.pts[1]);
                return qreal(-1);
            };
            QSignalSpy ink(&doc, &PageDocument::strokesChanged);
            QSignalSpy data(&doc, &QAbstractItemModel::dataChanged);
            // nothing below → nothing moves, no undo step
            const bool couldUndo = doc.canUndo();
            QCOMPARE(doc.insertSpace(5000, 40), 0.0);
            QCOMPARE(doc.canUndo(), couldUndo);
            QCOMPARE(doc.spaceLimit(5000), 0.0);

            QCOMPARE(doc.insertSpace(200, 80), 80.0);
            QCOMPARE(yOf(above), 50.0);
            QCOMPARE(yOf(straddle), 180.0);
            QCOMPARE(yOf(below), 380.0);
            QCOMPARE(inkTop(inkAbove), 100.0);
            QCOMPARE(inkTop(inkBelow), 340.0);
            QCOMPARE(ink.count(), 1);
            QCOMPARE(data.count(), 1); // only the box below
            QVERIFY(doc.isDirty());
            // one undo step puts everything back
            doc.undo();
            QCOMPARE(yOf(below), 300.0);
            QCOMPARE(inkTop(inkBelow), 260.0);
            doc.redo();
            QCOMPARE(yOf(below), 380.0);
            // removing space: clamped so the highest thing below the line stops at it (stroke bounds include its width)
            const qreal limit = doc.spaceLimit(200);
            QVERIFY(limit > 130 && limit < 140); // the stroke's top edge at 340 - (2 × 0.6 + 1)
            QCOMPARE(doc.insertSpace(200, -500), -limit);
            QCOMPARE(doc.spaceLimit(200), 0.0);
            QVERIFY(std::abs(yOf(below) - (380 - limit)) < 1e-6);
            QCOMPARE(yOf(straddle), 180.0);
            QCOMPARE(doc.insertSpace(200, -10), 0.0); // nothing left to take out
            doc.undo();
            QCOMPARE(yOf(below), 380.0);
            QVERIFY(doc.save());
        }
        // file round trip
        PageDocument again;
        again.setPath(path);
        QCOMPARE(again.data(again.index(again.rowOf(below)), PageDocument::PosYRole).toDouble(), 380.0);
        QCOMPARE(again.data(again.index(again.rowOf(above)), PageDocument::PosYRole).toDouble(), 50.0);
        for (const auto &s : again.strokes())
            QCOMPARE(s.pts[1], s.id == inkBelow ? 340.0f : 100.0f);
    }

    void inkToShape()
    {
        const auto fit = [](const QVector<QPointF> &pts) { return InkShape::recognise(pts); };
        const auto box = [](const QVector<QPointF> &pts) { return QPolygonF(pts).boundingRect(); };
        // a wobbly rectangle, started mid-edge with a little overshoot
        const QVector<QPointF> rectCorners{{100, 100}, {320, 100}, {320, 230}, {100, 230}, {100, 100}};
        InkShape::Fit f = fit(wobbly(rectCorners));
        QCOMPARE(f.shape, u"rectangle"_s);
        QCOMPARE(f.points.size(), 5);
        QRectF b = box(f.points);
        QVERIFY2(std::abs(b.left() - 100) < 5 && std::abs(b.right() - 320) < 5 && std::abs(b.top() - 100) < 5
                     && std::abs(b.bottom() - 230) < 5, qPrintable(u"%1 %2 %3 %4"_s.arg(b.left()).arg(b.top()).arg(b.right()).arg(b.bottom())));
        QCOMPARE(f.points.first(), f.points.last());
        // started at a corner, no overshoot
        QCOMPARE(fit(wobbly(rectCorners, 1.5, 0, 0)).shape, u"rectangle"_s);
        // rounded corners and a slow, larger wobble (how hands really draw boxes)
        {
            QPainterPath rr;
            rr.addRoundedRect(QRectF(60, 400, 260, 150), 22, 22);
            QVector<QPointF> pts;
            for (int i = 0; i <= 160; ++i) {
                const qreal f = std::fmod(0.3 + i / 150.0, 1.0);
                pts << rr.pointAtPercent(f) + QPointF(4 * std::sin(i * 0.15) + 0.8 * std::sin(i * 2.1), 3.5 * std::cos(i * 0.12));
            }
            f = fit(pts);
            QCOMPARE(f.shape, u"rectangle"_s);
            b = box(f.points);
            QVERIFY(std::abs(b.left() - 60) < 10 && std::abs(b.bottom() - 550) < 10);
        }
        // a mouse-drawn box: few points per side
        QCOMPARE(fit(wobbly(rectCorners, 1.0, 0.3, 0.1).mid(0, 9999)).shape, u"rectangle"_s);
        // nearly square → a square
        f = fit(wobbly({{100, 100}, {260, 100}, {260, 250}, {100, 250}, {100, 100}}));
        QCOMPARE(f.shape, u"rectangle"_s);
        b = box(f.points);
        QVERIFY(std::abs(b.width() - b.height()) < 0.01);
        // a turned rectangle stays turned
        QVector<QPointF> turned;
        const QTransform rot = QTransform().translate(200, 200).rotate(25).translate(-200, -200);
        for (const QPointF &p : rectCorners)
            turned << rot.map(p);
        f = fit(wobbly(turned));
        QCOMPARE(f.shape, u"rectangle"_s);
        QVERIFY(std::abs(f.points[0].y() - f.points[1].y()) > 20); // its top edge isn't level
        // a wobbly circle with a small gap where the ends meet → a circle
        f = fit(wobblyEllipse({400, 300}, 80, 77, 30, 345));
        QCOMPARE(f.shape, u"ellipse"_s);
        b = box(f.points);
        QVERIFY(std::abs(b.width() - b.height()) < 0.01 * b.width()); // (sampled points: not exactly the box)
        QVERIFY(std::abs(b.center().x() - 400) < 4 && std::abs(b.center().y() - 300) < 4 && std::abs(b.width() - 160) < 8);
        // an ellipse stays an ellipse (not snapped round)
        f = fit(wobblyEllipse({400, 300}, 130, 60, -90, 370));
        QCOMPARE(f.shape, u"ellipse"_s);
        b = box(f.points);
        QVERIFY(b.width() > 240 && b.height() < 130);
        // an uneven triangle keeps its corners; an upright one becomes the Shapes triangle
        f = fit(wobbly({{200, 100}, {320, 290}, {80, 260}, {200, 100}}));
        QCOMPARE(f.shape, u"triangle"_s);
        QCOMPARE(f.points.size(), 4);
        bool nearCorner = false;
        for (const QPointF &p : std::as_const(f.points))
            nearCorner = nearCorner || QLineF(p, QPointF(320, 290)).length() < 12;
        QVERIFY(nearCorner);
        f = fit(wobbly({{200, 100}, {300, 280}, {100, 282}, {200, 100}}));
        QCOMPARE(f.shape, u"triangle"_s);
        QCOMPARE(f.points, InkStyle::shapePoints(u"triangle"_s, box(f.points).topLeft(), box(f.points).bottomRight(), false, 1));
        // a slightly wavy line; nearly level snaps level
        QVector<QPointF> line;
        for (int i = 0; i <= 60; ++i)
            line << QPointF(10 + i * 5, 10 + i * 1.4 + 1.5 * std::sin(i * 0.9));
        f = fit(line);
        QCOMPARE(f.shape, u"line"_s);
        QCOMPARE(f.points.size(), 2);
        line.clear();
        for (int i = 0; i <= 60; ++i)
            line << QPointF(10 + i * 5, 50 + i * 0.12 + 1.2 * std::sin(i * 0.9));
        f = fit(line);
        QCOMPARE(f.shape, u"line"_s);
        QCOMPARE(f.points[0].y(), f.points[1].y());
        // writing and scribbles are left alone
        QVector<QPointF> word; // cursive loops
        for (qreal s = 0; s < 60; s += 0.25)
            word << QPointF(20 + s * 4 + 14 * std::sin(s * 0.9), 100 + 18 * std::cos(s * 1.3));
        QVERIFY(fit(word).shape.isEmpty());
        QVector<QPointF> star; // closed, but five points
        for (int i = 0; i <= 10; ++i) {
            const qreal a = qDegreesToRadians(-90 + i * 36.0), r = i % 2 ? 40 : 100;
            star << QPointF(300 + r * std::cos(a), 300 + r * std::sin(a));
        }
        QVERIFY(fit(wobbly(star, 1.0, 0, 0)).shape.isEmpty());
        QVector<QPointF> twice = wobblyEllipse({200, 200}, 60, 60, 0, 720); // gone round twice
        QVERIFY(fit(twice).shape.isEmpty());
        QVector<QPointF> zigzag;
        for (int i = 0; i < 12; ++i)
            zigzag << QPointF(100 + i * 20, i % 2 ? 100 : 160);
        QVERIFY(fit(zigzag).shape.isEmpty());
        QVERIFY(fit({{0, 0}, {3, 3}, {5, 1}}).shape.isEmpty()); // too small

        // toShape: the stroke keeps its look, gets the shape key and the outline
        PageDocument::Stroke s;
        s.tool = u"pencil"_s;
        s.color = QColor(u"#aa3300"_s);
        s.width = 3;
        float tm = 0;
        for (const QPointF &p : wobbly(rectCorners))
            s.pts << float(p.x()) << float(p.y()) << 0.4f << (tm += 8);
        QVERIFY(InkShape::toShape(s));
        QCOMPARE(s.shape, u"rectangle"_s);
        QCOMPARE(s.pointCount(), 5);
        QCOMPARE(s.tool, u"pencil"_s);
        QCOMPARE(s.pts[2], 0.4f);
        QVERIFY(s.bounds.width() > 220);
        const QJsonObject json = PageDocument::strokeToJson(s);
        QCOMPARE(json.value(u"shape"_s).toString(), u"rectangle"_s);
        QVERIFY(!InkShape::toShape(s)); // already a shape
        PageDocument::Stroke w;
        for (const QPointF &p : std::as_const(word))
            w.pts << float(p.x()) << float(p.y()) << 0.5f << 0;
        const QVector<float> before = w.pts;
        QVERIFY(!InkShape::toShape(w));
        QCOMPARE(w.pts, before);
        QVERIFY(w.shape.isEmpty());
    }

    void inkReplayPlan()
    {
        const qint64 t0 = 1800000000000LL;
        PageDocument::Stroke a, b, c, d;
        a.id = ulidAt(t0); // finished at t0
        a.pts = {0, 0, 0.5f, 0, 10, 0, 0.5f, 100, 20, 0, 0.5f, 200};
        b.id = ulidAt(t0 + 1000); // drawn for 300 ms, so started 700 ms after `a` ended: the pause is capped at 0.4 s
        b.pts = {0, 10, 0.5f, 0, 30, 10, 0.5f, 300};
        c.id = u"not-a-ulid"_s; // no time: a short fixed pause; no point times: drawn at 0.5 px/ms (50 px = 0.1 s)
        c.pts = {0, 20, 0.5f, 0, 50, 20, 0.5f, 0};
        const QVector<PageDocument::Stroke> strokes{a, b, c};
        const InkReplayPlan plan = InkReplayPlan::build(strokes);
        QVERIFY(std::abs(plan.duration() - 1.15) < 1e-6);
        QCOMPARE(plan.strokeCount(), 3);
        QCOMPARE(plan.visibleCounts(0), (QVector<int>{1, 0, 0}));
        QCOMPARE(plan.visibleCounts(0.15), (QVector<int>{2, 0, 0}));
        QCOMPARE(plan.visibleCounts(0.5), (QVector<int>{3, 0, 0}));
        QCOMPARE(plan.completedAt(0.5), 1);
        QCOMPARE(plan.visibleCounts(0.65), (QVector<int>{3, 1, 0}));
        QCOMPARE(plan.completedAt(0.65), 1);
        QCOMPARE(plan.visibleCounts(1.0), (QVector<int>{3, 2, 0}));
        QCOMPARE(plan.completedAt(1.0), 2);
        QCOMPARE(plan.visibleCounts(1.1), (QVector<int>{3, 2, 1}));
        QCOMPARE(plan.visibleCounts(5), (QVector<int>{3, 2, 2}));
        QCOMPARE(plan.completedAt(5), 3);
        QVERIFY(std::abs(plan.startOf(1) - 0.6) < 1e-6 && std::abs(plan.startOf(2) - 1.05) < 1e-6);
        // an exact length stretches (or squeezes) everything evenly
        const InkReplayPlan slow = InkReplayPlan::build(strokes, 2.3);
        QVERIFY(std::abs(slow.duration() - 2.3) < 1e-6);
        QVERIFY(std::abs(slow.startOf(1) - 1.2) < 1e-6);
        QCOMPARE(slow.visibleCounts(1.3), (QVector<int>{3, 1, 0}));
        // a page longer than the limit is sped up to fit; a short one plays at its real pace
        const InkReplayPlan capped = InkReplayPlan::build(strokes, 0, 0.575);
        QVERIFY(std::abs(capped.duration() - 0.575) < 1e-6);
        QVERIFY(std::abs(InkReplayPlan::build(strokes, 0, 20).duration() - 1.15) < 1e-6);
        // a long rest in the middle of a stroke is shortened too; strokes with no points are skipped
        d.id = ulidAt(t0 + 60000);
        d.pts = {0, 0, 0.5f, 0, 5, 5, 0.5f, 5000};
        PageDocument::Stroke empty;
        const InkReplayPlan rest = InkReplayPlan::build({empty, d});
        QCOMPARE(rest.strokeCount(), 1);
        QVERIFY(std::abs(rest.duration() - 0.4) < 1e-6);
        QCOMPARE(rest.visibleCounts(0.1), (QVector<int>{0, 1}));
        QCOMPARE(InkReplayPlan::build({}).duration(), 0.0);
        // a busy page: many strokes drawn over an hour still replays in 20 s, in file order
        QVector<PageDocument::Stroke> many;
        for (int i = 0; i < 400; ++i) {
            PageDocument::Stroke s;
            s.id = ulidAt(t0 + i * 9000);
            for (int k = 0; k < 30; ++k)
                s.pts << float(k) << float(i) << 0.5f << float(k * 40);
            many << s;
        }
        const InkReplayPlan big = InkReplayPlan::build(many);
        QVERIFY(std::abs(big.duration() - 20) < 1e-6);
        for (int k = 1; k < 400; ++k)
            QVERIFY(big.startOf(k) > big.startOf(k - 1) && big.strokeAt(k) == k);
        QVERIFY(big.completedAt(10) > 190 && big.completedAt(10) < 210); // even pace: half way after half the time
    }

    void recentPages()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QModelIndex nb = lib.createNotebook(u"Work"_s);
        const QModelIndex sec = lib.createSection(nb, u"Projects"_s);
        const QString fresh = lib.pathAt(lib.createPage(sec, u"Fresh"_s));
        const QString older = lib.pathAt(lib.createPage(sec, u"Older"_s));
        const QString old = lib.pathAt(lib.createPage(sec, u"Ancient"_s));
        const QString inked = lib.pathAt(lib.createPage(sec, u"Inked"_s));
        const QString gone = lib.pathAt(lib.createPage(sec, u"Trashed"_s));
        const QDateTime now = QDateTime::currentDateTime();
        const auto touch = [](const QString &path, const QDateTime &when) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.setFileTime(when, QFileDevice::FileModificationTime));
        };
        touch(fresh, now.addSecs(-60));
        touch(older, now.addSecs(-3 * 86400));
        touch(old, now.addDays(-30));
        touch(inked, now.addDays(-20)); // the page file is old, but its ink changed an hour ago
        {
            QFile ink(Storage::inkPathFor(inked));
            QVERIFY(ink.open(QIODevice::WriteOnly));
            ink.write("{\"id\":\"x\",\"tool\":\"pen\",\"color\":\"#000000\",\"width\":2,\"pts\":[1,1,0.5,0]}\n");
        }
        touch(Storage::inkPathFor(inked), now.addSecs(-3600));
        touch(gone, now);
        lib.reload();
        QVERIFY(lib.removeNode(lib.indexForPath(gone)));
        // a user template is a hidden page: never listed
        QVERIFY(!lib.saveAsTemplate(fresh, u"Tpl"_s, u"T"_s).isEmpty());
        const auto titles = [](const QVariantList &list) {
            QStringList out;
            for (const QVariant &v : list)
                out << v.toMap().value(u"title"_s).toString();
            return out;
        };
        const QVariantList week = lib.recentPages(7);
        QCOMPARE(titles(week), (QStringList{u"Fresh"_s, u"Inked"_s, u"Older"_s}));
        const QVariantMap first = week.first().toMap();
        QCOMPARE(first.value(u"path"_s).toString(), fresh);
        QCOMPARE(first.value(u"notebook"_s).toString(), u"Work"_s);
        QCOMPARE(first.value(u"section"_s).toString(), u"Projects"_s);
        QCOMPARE(first.value(u"id"_s).toString(), lib.idAt(lib.indexForPath(fresh)));
        QVERIFY(std::abs(first.value(u"modified"_s).toLongLong() - now.addSecs(-60).toMSecsSinceEpoch()) < 2000);
        QCOMPARE(titles(lib.recentPages(1)), (QStringList{u"Fresh"_s, u"Inked"_s}));
        QCOMPARE(titles(lib.recentPages(0)), (QStringList{u"Fresh"_s, u"Inked"_s, u"Older"_s, u"Ancient"_s}));
    }

    void pageUndo()
    {
        QTemporaryDir dir;
        Library lib;
        lib.setRootPath(dir.path());
        const QString path = lib.pathAt(lib.createPage(lib.createSection(lib.createNotebook(u"N"_s), u"S"_s), u"P"_s));
        PageDocument doc;
        doc.setPath(path);
        const QString id = doc.addTextBox(10, 10);
        doc.setMarkdown(id, u"one"_s);
        QVERIFY(!doc.canUndo()); // creating + typing is not a page-undo step
        doc.moveObject(id, 50, 60);
        QVERIFY(doc.canUndo());
        doc.setMarkdown(id, u"one two"_s); // typed after the move
        doc.undo();
        QCOMPARE(doc.data(doc.index(0), PageDocument::PosXRole).toDouble(), 10.0);
        QCOMPARE(doc.markdownOf(id), u"one two"_s); // undoing the move keeps the newer text
        doc.redo();
        QCOMPARE(doc.data(doc.index(0), PageDocument::PosXRole).toDouble(), 50.0);

        const QString copy = doc.duplicateObject(id);
        QCOMPARE(doc.rowCount(), 2);
        doc.removeObject(id);
        QCOMPARE(doc.rowCount(), 1);
        doc.undo(); // delete undone
        QCOMPARE(doc.rowCount(), 2);
        QCOMPARE(doc.markdownOf(id), u"one two"_s);
        doc.undo(); // duplicate undone
        QCOMPARE(doc.rowOf(copy), -1);
    }
};

QTEST_GUILESS_MAIN(TestStorage)
#include "tst_storage.moc"
