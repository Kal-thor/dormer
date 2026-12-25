// SPDX-License-Identifier: GPL-3.0-or-later
#include "pagedocument.h"
#include "storage.h"
#include "ulid.h"
#include <QRegularExpression>
#include <QFileInfo>
#include "pagehistory.h"
#include "links.h"
#include "printout.h"
#include "syncmerge.h"
#include <QCryptographicHash>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QBuffer>
#include <QPointer>
#include <QThread>
#include <QClipboard>
#include <QCollator>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QMimeData>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QtMath>
#include <cmath>

using namespace Qt::StringLiterals;

namespace {
// One decimal place keeps diffs quiet when a box is nudged by sub-pixel amounts.
double tidy(qreal v)
{
    return std::round(v * 10.0) / 10.0;
}
}

PageDocument::PageDocument(QObject *parent)
    : QAbstractListModel(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(800);
    connect(&m_timer, &QTimer::timeout, this, &PageDocument::save);
    // File sync: look at the files shortly after they change (sync tools write in bursts).
    m_diskTimer.setSingleShot(true);
    m_diskTimer.setInterval(300);
    connect(&m_diskTimer, &QTimer::timeout, this, &PageDocument::checkDisk);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_diskTimer, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_diskTimer, qOverload<>(&QTimer::start));
}

PageDocument::~PageDocument()
{
    if (m_dirty && !m_readOnly && !save() && m_missing)
        keepDeleted();
}

void PageDocument::setAutosaveDelay(int ms)
{
    if (ms == m_timer.interval())
        return;
    m_timer.setInterval(ms);
    Q_EMIT autosaveDelayChanged();
}

void PageDocument::setPath(const QString &path)
{
    const QString clean = path.isEmpty() ? QString() : QDir::cleanPath(path);
    if (clean == m_path)
        return;
    if (m_dirty && !save() && m_missing)
        keepDeleted(); // deleted on another device while it had unsaved edits here: bring it back
    m_path = clean;
    load();
    Q_EMIT pathChanged();
}

void PageDocument::load()
{
    beginResetModel();
    m_objects.clear();
    m_strokes.clear();
    m_inkDirty = false;
    m_undo.clear();
    m_redo.clear();
    Q_EMIT undoStateChanged();
    m_raw = {};
    m_title.clear();
    m_created = {};
    m_maxZ = 0;
    m_loaded = false;
    if (!m_path.isEmpty()) {
        bool ok = false;
        if (m_snapshotFile.isEmpty()) {
            m_raw = Storage::readJson(m_path, &ok);
        } else {
            // read-only preview of an old version
            const QJsonObject snap = Storage::readJson(m_snapshotFile, &ok);
            m_raw = snap.value(u"page"_s).toObject();
            ok = ok && !m_raw.isEmpty();
        }
        m_loaded = ok;
        if (ok) {
            m_title = m_raw.value(u"title"_s).toString();
            m_created = QDateTime::fromString(m_raw.value(u"created"_s).toString(), Qt::ISODateWithMs);
            if (!m_raw.contains(u"id"_s))
                m_raw.insert(u"id"_s, Ulid::generate());
            const QJsonArray objs = m_raw.value(u"objects"_s).toArray();
            for (const QJsonValue &v : objs) {
                const Object obj = objectFromJson(v.toObject());
                m_maxZ = std::max(m_maxZ, obj.z);
                m_objects.append(obj);
            }
        }
    }
    if (m_loaded)
        loadInk();
    endResetModel();
    if (m_dirty) {
        m_dirty = false;
        Q_EMIT dirtyChanged();
    }
    updateExtent();
    Q_EMIT strokesChanged();
    Q_EMIT titleChanged();
    Q_EMIT backgroundChanged();
    Q_EMIT titleStyleChanged();
    setMissing(false);
    if (m_loaded && !m_readOnly) {
        rememberBase();
    } else {
        m_stamp.clear();
        m_basePage = {};
        m_baseInk = {};
    }
    watchFiles();
    Q_EMIT loadedChanged();
}

QVariantMap PageDocument::titleStyle() const
{
    return m_raw.value(u"titleStyle"_s).toObject().toVariantMap();
}

void PageDocument::setTitleStyle(const QVariantMap &style)
{
    QVariantMap s;
    if (!style.value(u"family"_s).toString().isEmpty())
        s.insert(u"family"_s, style.value(u"family"_s).toString());
    if (style.value(u"size"_s).toDouble() > 0)
        s.insert(u"size"_s, style.value(u"size"_s).toDouble());
    if (!m_loaded || m_readOnly || s == titleStyle())
        return;
    if (s.isEmpty())
        m_raw.remove(u"titleStyle"_s);
    else
        m_raw.insert(u"titleStyle"_s, QJsonObject::fromVariantMap(s));
    Q_EMIT titleStyleChanged();
    markDirty();
}

QVariantMap PageDocument::background() const
{
    return m_raw.value(u"background"_s).toObject().toVariantMap();
}

void PageDocument::setBackground(const QVariantMap &background)
{
    if (!m_loaded || background == this->background())
        return;
    if (background.isEmpty())
        m_raw.remove(u"background"_s);
    else
        m_raw.insert(u"background"_s, QJsonObject::fromVariantMap(background));
    Q_EMIT backgroundChanged();
    markDirty();
}

void PageDocument::setTitle(const QString &title)
{
    if (title == m_title)
        return;
    m_title = title;
    Q_EMIT titleChanged();
    markDirty();
}

void PageDocument::markDirty()
{
    if (!m_loaded || m_readOnly)
        return;
    if (!m_dirty) {
        m_dirty = true;
        Q_EMIT dirtyChanged();
    }
    m_timer.start();
}

void PageDocument::updateExtent()
{
    qreal r = 0, b = 0;
    for (const Object &o : std::as_const(m_objects)) {
        const QRectF box = turnedRect(QRectF(o.x, o.y, (o.w > 0 ? o.w : 400) * o.scale, (o.h > 0 ? o.h : 200) * o.scale), o.rot)
                               .boundingRect();
        r = std::max(r, box.right());
        b = std::max(b, box.bottom());
    }
    qreal ir = 0, ib = 0;
    for (const Stroke &st : std::as_const(m_strokes)) {
        ir = std::max(ir, st.bounds.right());
        ib = std::max(ib, st.bounds.bottom());
    }
    r = std::max(r, ir);
    b = std::max(b, ib);
    if (r != m_extentRight || b != m_extentBottom || ir != m_inkRight || ib != m_inkBottom) {
        m_extentRight = r;
        m_extentBottom = b;
        m_inkRight = ir;
        m_inkBottom = ib;
        Q_EMIT extentChanged();
    }
}

int PageDocument::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_objects.size());
}

QVariant PageDocument::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_objects.size())
        return {};
    const Object &o = m_objects.at(index.row());
    switch (role) {
    case ObjIdRole: return o.id;
    case KindRole: return o.kind;
    case PosXRole: return o.x;
    case PosYRole: return o.y;
    case BoxWidthRole: return o.w;
    case ZOrderRole: return o.z;
    case MarkdownRole: return o.markdown;
    case BoxHeightRole: return o.h;
    case ObjScaleRole: return o.scale;
    case ObjRotRole: return o.rot;
    case CellsRole: {
        QVariantList rows;
        for (const QStringList &r : o.cells)
            rows << QVariant(r);
        return rows;
    }
    case ColumnWidthsRole: {
        QVariantList ws;
        for (qreal w : o.colWidths)
            ws << w;
        return ws;
    }
    case TableStyleRole: {
        QVariantList align;
        for (int c = 0; c < o.colWidths.size(); ++c)
            align << o.colAlign.value(c);
        return QVariantMap{{u"header"_s, o.header}, {u"borders"_s, o.borders}, {u"align"_s, align}};
    }
    case PrintoutRole:
        return o.raw.value(u"printout"_s).toObject().toVariantMap();
    case ImageUrlRole:
        if (o.src.isEmpty() || o.src.contains(u".."))
            return QUrl();
        return QUrl::fromLocalFile(notebookRoot() + u'/' + o.src);
    }
    return {};
}

QHash<int, QByteArray> PageDocument::roleNames() const
{
    return {{ObjIdRole, "objId"}, {KindRole, "kind"}, {PosXRole, "posX"}, {PosYRole, "posY"},
            {BoxWidthRole, "boxWidth"}, {ZOrderRole, "zOrder"}, {MarkdownRole, "markdown"},
            {BoxHeightRole, "boxHeight"}, {ImageUrlRole, "imageUrl"}, {CellsRole, "cells"},
            {ColumnWidthsRole, "columnWidths"}, {PrintoutRole, "printout"},
            {ObjScaleRole, "objScale"}, {ObjRotRole, "objRot"}, {TableStyleRole, "tableStyle"}};
}

int PageDocument::rowOf(const QString &id) const
{
    for (int i = 0; i < m_objects.size(); ++i)
        if (m_objects.at(i).id == id)
            return i;
    return -1;
}

QString PageDocument::markdownOf(const QString &id) const
{
    const int row = rowOf(id);
    return row < 0 ? QString() : m_objects.at(row).markdown;
}

QString PageDocument::addTextBox(qreal x, qreal y, qreal width)
{
    if (!m_loaded)
        return {};
    Object o;
    o.id = Ulid::generate();
    o.kind = u"text"_s;
    o.x = std::max<qreal>(0, x);
    o.y = std::max<qreal>(0, y);
    o.w = width;
    o.z = ++m_maxZ;
    const int row = int(m_objects.size());
    beginInsertRows({}, row, row);
    m_objects.append(o);
    endInsertRows();
    updateExtent();
    // An empty box is not saved; it becomes real once it has text.
    return o.id;
}

void PageDocument::moveObject(const QString &id, qreal x, qreal y)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    x = std::max<qreal>(0, x);
    y = std::max<qreal>(0, y);
    if (m_objects.at(row).x == x && m_objects.at(row).y == y)
        return;
    pushUndo(); // before taking a reference: the snapshot shares (and then detaches) the vector
    Object &o = m_objects[row];
    o.x = x;
    o.y = y;
    const QModelIndex idx = index(row);
    Q_EMIT dataChanged(idx, idx, {PosXRole, PosYRole});
    updateExtent();
    markDirty();
}

void PageDocument::resizeObject(const QString &id, qreal width, qreal height)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    width = std::max<qreal>(0, width);
    if (height < 0)
        height = m_objects.at(row).h;
    if (m_objects.at(row).w == width && m_objects.at(row).h == height)
        return;
    pushUndo();
    Object &o = m_objects[row];
    o.w = width;
    o.h = height;
    const QModelIndex idx = index(row);
    Q_EMIT dataChanged(idx, idx, {BoxWidthRole, BoxHeightRole});
    updateExtent();
    markDirty();
}

void PageDocument::resizeObjectAt(const QString &id, qreal width, qreal height, qreal x, qreal y)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    const Object &was = m_objects.at(row);
    width = std::max<qreal>(0, width);
    if (height < 0)
        height = was.h;
    x = std::max<qreal>(0, std::round(x));
    y = std::max<qreal>(0, std::round(y));
    if (was.w == width && was.h == height && was.x == x && was.y == y)
        return;
    pushUndo();
    Object &o = m_objects[row];
    o.w = width;
    o.h = height;
    o.x = x;
    o.y = y;
    const QModelIndex idx = index(row);
    Q_EMIT dataChanged(idx, idx, {BoxWidthRole, BoxHeightRole, PosXRole, PosYRole});
    updateExtent();
    markDirty();
}

void PageDocument::setMarkdown(const QString &id, const QString &markdown)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    Object &o = m_objects[row];
    if (o.markdown == markdown)
        return;
    o.markdown = markdown;
    const QModelIndex idx = index(row);
    Q_EMIT dataChanged(idx, idx, {MarkdownRole});
    markDirty();
}

void PageDocument::removeObject(const QString &id)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    const bool hadContent = !m_objects.at(row).markdown.trimmed().isEmpty() || m_objects.at(row).kind != u"text"_s;
    if (hadContent)
        pushUndo();
    beginRemoveRows({}, row, row);
    m_objects.removeAt(row);
    endRemoveRows();
    updateExtent();
    if (hadContent)
        markDirty();
}

QString PageDocument::duplicateObject(const QString &id)
{
    const int row = rowOf(id);
    if (row < 0)
        return {};
    pushUndo();
    Object copy = m_objects.at(row);
    copy.id = Ulid::generate();
    copy.raw.remove(u"id"_s);
    copy.x += 24;
    copy.y += 24;
    copy.z = ++m_maxZ;
    const int at = int(m_objects.size());
    beginInsertRows({}, at, at);
    m_objects.append(copy);
    endInsertRows();
    updateExtent();
    markDirty();
    return copy.id;
}

void PageDocument::bringToFront(const QString &id)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).z == m_maxZ)
        return;
    pushUndo();
    m_objects[row].z = ++m_maxZ;
    Q_EMIT dataChanged(index(row), index(row), {ZOrderRole});
    markDirty();
}

void PageDocument::sendToBack(const QString &id)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    int minZ = m_objects.at(row).z;
    for (const Object &o : std::as_const(m_objects))
        minZ = std::min(minZ, o.z);
    if (m_objects.at(row).z == minZ && m_objects.size() > 1)
        return;
    pushUndo();
    m_objects[row].z = minZ - 1;
    Q_EMIT dataChanged(index(row), index(row), {ZOrderRole});
    markDirty();
}

void PageDocument::pushUndo(const QString &contentId)
{
    m_mergeKey.clear();
    m_undo.append({m_objects, m_strokes, false, contentId});
    if (m_undo.size() > 100)
        m_undo.removeFirst();
    m_redo.clear();
    Q_EMIT undoStateChanged();
}

// Same strokes, including where they are (a lasso move or resize keeps the ids).
static bool sameInk(const QVector<PageDocument::Stroke> &a, const QVector<PageDocument::Stroke> &b)
{
    return std::equal(a.cbegin(), a.cend(), b.cbegin(), b.cend(), [](const PageDocument::Stroke &x, const PageDocument::Stroke &y) {
        return x.id == y.id && x.width == y.width && x.color == y.color && x.tool == y.tool && x.effect == y.effect && x.pts == y.pts;
    });
}

void PageDocument::restore(Snapshot snap)
{
    QVector<Object> &snapshot = snap.objects;
    const bool inkChanged = !sameInk(snap.strokes, m_strokes);
    m_strokes = snap.strokes;
    if (inkChanged) {
        m_inkDirty = true;
        Q_EMIT strokesChanged();
    }
    // Keep the current text of boxes that still exist: page undo is about layout, not typing.
    for (Object &o : snapshot) {
        const int row = snap.fullText ? -1 : rowOf(o.id);
        if (row >= 0) {
            o.markdown = m_objects.at(row).markdown;
            // a table whose shape didn't change keeps what was typed since (like text boxes)
            const Object &cur = m_objects.at(row);
            if (o.kind == u"table"_s && o.id != snap.contentId && cur.cells.size() == o.cells.size()
                && cur.colWidths.size() == o.colWidths.size())
                o.cells = cur.cells;
        }
    }
    beginResetModel();
    m_objects = snapshot;
    m_maxZ = 0;
    for (const Object &o : std::as_const(m_objects))
        m_maxZ = std::max(m_maxZ, o.z);
    endResetModel();
    updateExtent();
    markDirty();
    Q_EMIT undoStateChanged();
}

void PageDocument::undo()
{
    m_mergeKey.clear();
    if (m_undo.isEmpty())
        return;
    const bool full = m_undo.last().fullText;
    m_redo.append({m_objects, m_strokes, full, m_undo.last().contentId});
    restore(m_undo.takeLast());
}

void PageDocument::redo()
{
    m_mergeKey.clear();
    if (m_redo.isEmpty())
        return;
    const bool full = m_redo.last().fullText;
    m_undo.append({m_objects, m_strokes, full, m_redo.last().contentId});
    restore(m_redo.takeLast());
}

PageDocument::Object PageDocument::objectFromJson(const QJsonObject &o)
{
    Object obj;
    obj.raw = o;
    obj.id = o.value(u"id"_s).toString();
    if (obj.id.isEmpty())
        obj.id = Ulid::generate();
    obj.kind = o.value(u"type"_s).toString();
    obj.x = o.value(u"x"_s).toDouble();
    obj.y = o.value(u"y"_s).toDouble();
    obj.w = o.value(u"w"_s).toDouble();
    obj.h = o.value(u"h"_s).toDouble();
    obj.scale = std::clamp(o.value(u"scale"_s).toDouble(1), 0.1, 20.0);
    obj.rot = normalAngle(o.value(u"rot"_s).toDouble());
    obj.src = o.value(u"src"_s).toString();
    if (obj.kind == u"table"_s) {
        for (const QJsonValue &r : o.value(u"rows"_s).toArray()) {
            QStringList row;
            for (const QJsonValue &c : r.toArray())
                row << c.toString();
            obj.cells << row;
        }
        for (const QJsonValue &w : o.value(u"cols"_s).toArray())
            obj.colWidths << w.toDouble(120);
        // normalise: every row as wide as the column list
        int n = int(obj.colWidths.size());
        for (const QStringList &r : std::as_const(obj.cells))
            n = std::max(n, int(r.size()));
        n = std::max(n, 1);
        while (obj.colWidths.size() < n)
            obj.colWidths << 120;
        if (obj.cells.isEmpty())
            obj.cells << QStringList();
        for (QStringList &r : obj.cells)
            while (r.size() < n)
                r << QString();
        obj.header = o.value(u"header"_s).toBool(true);
        obj.borders = o.value(u"borders"_s).toBool(true);
        for (const QJsonValue &a : o.value(u"align"_s).toArray())
            obj.colAlign << a.toString();
        while (obj.colAlign.size() > n)
            obj.colAlign.removeLast();
    }
    obj.z = o.value(u"z"_s).toInt();
    obj.markdown = o.value(u"md"_s).toString();
    return obj;
}

QJsonObject PageDocument::objectToJson(const Object &o)
{
    QJsonObject j = o.raw;
    j.insert(u"id"_s, o.id);
    j.insert(u"type"_s, o.kind);
    j.insert(u"x"_s, tidy(o.x));
    j.insert(u"y"_s, tidy(o.y));
    j.insert(u"w"_s, tidy(o.w));
    j.insert(u"z"_s, o.z);
    if (o.kind == u"text"_s)
        j.insert(u"md"_s, o.markdown);
    if (o.h > 0)
        j.insert(u"h"_s, tidy(o.h));
    if (o.scale != 1)
        j.insert(u"scale"_s, std::round(o.scale * 1000) / 1000.0);
    else
        j.remove(u"scale"_s);
    if (o.rot != 0)
        j.insert(u"rot"_s, std::round(o.rot * 10) / 10.0);
    else
        j.remove(u"rot"_s);
    if (!o.src.isEmpty())
        j.insert(u"src"_s, o.src);
    if (o.kind == u"table"_s) {
        QJsonArray rows, cols;
        for (const QStringList &r : o.cells)
            rows.append(QJsonArray::fromStringList(r));
        for (qreal w : o.colWidths)
            cols.append(tidy(w));
        j.insert(u"rows"_s, rows);
        j.insert(u"cols"_s, cols);
        // optional keys, written only when they differ from the default (older tables stay byte-identical)
        if (!o.header)
            j.insert(u"header"_s, false);
        else
            j.remove(u"header"_s);
        if (!o.borders)
            j.insert(u"borders"_s, false);
        else
            j.remove(u"borders"_s);
        bool aligned = false;
        QJsonArray align;
        for (int c = 0; c < o.colWidths.size(); ++c) {
            const QString a = o.colAlign.value(c);
            aligned = aligned || !a.isEmpty();
            align.append(a);
        }
        if (aligned)
            j.insert(u"align"_s, align);
        else
            j.remove(u"align"_s);
        qreal total = 0;
        for (qreal w : o.colWidths)
            total += w;
        j.insert(u"w"_s, tidy(total));
    }
    return j;
}
QJsonObject PageDocument::pageJson() const
{
    QJsonObject root = m_raw;
    root.insert(u"format"_s, QLatin1String(Storage::PageFormat));
    root.insert(u"title"_s, m_title);
    QJsonArray objs;
    for (const Object &o : std::as_const(m_objects)) {
        if (o.kind == u"text"_s && o.markdown.trimmed().isEmpty())
            continue; // empty text boxes are never written
        objs.append(objectToJson(o));
    }
    root.insert(u"objects"_s, objs);
    return root;
}

QJsonArray PageDocument::inkJson() const
{
    QJsonArray ink;
    for (const Stroke &s : std::as_const(m_strokes))
        ink.append(strokeToJson(s));
    return ink;
}

bool PageDocument::save()
{
    m_timer.stop();
    if (!m_loaded || m_path.isEmpty() || m_readOnly)
        return false;
    if (!m_stamp.isEmpty()) {
        // File sync: never write over a file that moved away, or over changes made elsewhere without merging them.
        if (!QFile::exists(m_path)) {
            setMissing(true);
            return false;
        }
        if (diskStamp() != m_stamp) {
            checkDisk(); // merges what came from elsewhere into this document first
            m_timer.stop();
            if (m_missing || !m_loaded)
                return false;
            if (diskStamp() != m_stamp) {
                m_timer.start(); // still being written by the sync tool: try again shortly
                return false;
            }
        }
    }
    if (m_historyMinutes > 0)
        PageHistory::snapshot(m_path, PageHistory::Policy{m_historyMinutes, m_historyKeepDays});

    QJsonObject root = pageJson();
    root.insert(u"modified"_s, Storage::nowIso());
    if (!root.contains(u"created"_s))
        root.insert(u"created"_s, root.value(u"modified"_s));

    // Keep the file name in step with the title: "<title>~<id tail>.page.json".
    const QString oldPath = m_path;
    const QString wanted = QDir::cleanPath(QFileInfo(m_path).absolutePath() + u'/'
                                           + Storage::pageFileName(m_title.trimmed().isEmpty() ? u"Untitled page"_s : m_title, pageId()));
    const bool rename = wanted != m_path && !QFile::exists(wanted);
    const QString target = rename ? wanted : m_path;

    QString err;
    if (!Storage::writeJson(target, root, &err)) {
        Q_EMIT saveFailed(err);
        return false;
    }
    if (rename) {
        // ink follows the page file
        const QString oldInk = Storage::inkPathFor(oldPath);
        if (QFile::exists(oldInk)) {
            QFile::remove(Storage::inkPathFor(target));
            QFile::rename(oldInk, Storage::inkPathFor(target));
        }
    }
    if (m_inkDirty && !saveInk(target, &err)) {
        Q_EMIT saveFailed(err);
        return false;
    }
    if (rename) {
        QFile::remove(oldPath);
        m_path = target;
        Q_EMIT pathChanged();
    }
    m_raw = root;
    if (m_dirty) {
        m_dirty = false;
        Q_EMIT dirtyChanged();
    }
    rememberBase();
    watchFiles();
    Q_EMIT saved(oldPath, m_path, m_title);
    return true;
}

// ---------------- ink ----------------
void PageDocument::Stroke::updateBounds()
{
    if (pts.size() < 4) {
        bounds = {};
        return;
    }
    qreal x0 = pts[0], x1 = pts[0], y0 = pts[1], y1 = pts[1];
    for (int i = 0; i + 3 < pts.size(); i += 4) {
        x0 = std::min<qreal>(x0, pts[i]);
        x1 = std::max<qreal>(x1, pts[i]);
        y0 = std::min<qreal>(y0, pts[i + 1]);
        y1 = std::max<qreal>(y1, pts[i + 1]);
    }
    const qreal m = width * (tool == u"highlighter"_s ? 1.0 : 0.6) + 1;
    bounds = QRectF(QPointF(x0 - m, y0 - m), QPointF(x1 + m, y1 + m));
}

void PageDocument::loadInk()
{
    QList<QByteArray> lines;
    if (!m_snapshotFile.isEmpty()) {
        for (const QJsonValue &v : Storage::readJson(m_snapshotFile).value(u"ink"_s).toArray())
            lines << QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact);
    } else {
        QFile f(Storage::inkPathFor(m_path));
        if (!f.open(QIODevice::ReadOnly))
            return;
        lines = f.readAll().split('\n');
    }
    for (const QByteArray &raw : std::as_const(lines)) {
        const QByteArray line = raw.trimmed();
        if (line.isEmpty())
            continue;
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        if (o.isEmpty())
            continue; // a damaged line never takes the rest of the page down
        const Stroke st = strokeFromJson(o);
        if (st.pointCount() > 0)
            m_strokes.append(st);
    }
}

PageDocument::Stroke PageDocument::strokeFromJson(const QJsonObject &o)
{
    Stroke s;
    s.raw = o;
    s.id = o.value(u"id"_s).toString();
    if (s.id.isEmpty())
        s.id = Ulid::generate();
    s.tool = o.value(u"tool"_s).toString(u"pen"_s);
    s.color = QColor(o.value(u"color"_s).toString(u"#202020"_s));
    s.width = o.value(u"width"_s).toDouble(2);
    s.effect = o.value(u"effect"_s).toString();
    s.shape = o.value(u"shape"_s).toString();
    s.nib = o.value(u"nib"_s).toDouble(45);
    const QJsonArray pts = o.value(u"pts"_s).toArray();
    s.pts.reserve(pts.size());
    for (const QJsonValue &v : pts)
        s.pts.append(float(v.toDouble()));
    s.pts.resize(s.pts.size() - s.pts.size() % 4);
    s.updateBounds();
    return s;
}

QJsonObject PageDocument::strokeToJson(const Stroke &s)
{
    QJsonObject o = s.raw;
    o.insert(u"id"_s, s.id);
    o.insert(u"tool"_s, s.tool);
    o.insert(u"color"_s, s.color.name(s.color.alpha() < 255 ? QColor::HexArgb : QColor::HexRgb));
    o.insert(u"width"_s, std::round(s.width * 10) / 10.0);
    if (s.effect.isEmpty())
        o.remove(u"effect"_s);
    else
        o.insert(u"effect"_s, s.effect);
    if (s.tool != u"fountain"_s || std::abs(s.nib - 45) < 0.05)
        o.remove(u"nib"_s);
    else
        o.insert(u"nib"_s, std::round(s.nib * 10) / 10.0);
    if (s.shape.isEmpty())
        o.remove(u"shape"_s);
    else
        o.insert(u"shape"_s, s.shape);
    QJsonArray pts;
    for (int i = 0; i + 3 < s.pts.size(); i += 4) {
        pts.append(std::round(s.pts[i] * 10) / 10.0);
        pts.append(std::round(s.pts[i + 1] * 10) / 10.0);
        pts.append(std::round(s.pts[i + 2] * 100) / 100.0);
        pts.append(int(s.pts[i + 3]));
    }
    o.insert(u"pts"_s, pts);
    return o;
}

bool PageDocument::saveInk(const QString &pagePath, QString *error)
{
    const QString inkPath = Storage::inkPathFor(pagePath);
    if (m_strokes.isEmpty()) {
        QFile::remove(inkPath);
        m_inkDirty = false;
        return true;
    }
    QSaveFile f(inkPath);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    for (const Stroke &s : std::as_const(m_strokes)) {
        f.write(QJsonDocument(strokeToJson(s)).toJson(QJsonDocument::Compact));
        f.write("\n");
    }
    if (!f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    m_inkDirty = false;
    return true;
}

void PageDocument::addStroke(Stroke stroke)
{
    if (!m_loaded || stroke.pointCount() == 0)
        return;
    pushUndo();
    if (stroke.id.isEmpty())
        stroke.id = Ulid::generate();
    stroke.updateBounds();
    m_strokes.append(stroke);
    m_inkDirty = true;
    Q_EMIT strokesChanged();
    updateExtent();
    markDirty();
}

void PageDocument::beginErase()
{
    if (!m_loaded)
        return;
    pushUndo();
    m_eraseChanged = false;
}

static qreal distToSegment(const QPointF &p, const QPointF &a, const QPointF &b)
{
    const QPointF ab = b - a;
    const qreal len2 = QPointF::dotProduct(ab, ab);
    const qreal t = len2 > 0 ? std::clamp(QPointF::dotProduct(p - a, ab) / len2, 0.0, 1.0) : 0.0;
    const QPointF d = p - (a + t * ab);
    return std::sqrt(QPointF::dotProduct(d, d));
}

bool PageDocument::eraseAt(const QPointF &pos, qreal radius)
{
    bool removed = false;
    for (int i = int(m_strokes.size()) - 1; i >= 0; --i) {
        const Stroke &s = m_strokes.at(i);
        if (!s.bounds.adjusted(-radius, -radius, radius, radius).contains(pos))
            continue;
        const qreal hit = radius + s.width / 2;
        bool touches = false;
        const int n = s.pointCount();
        for (int k = 0; k < n && !touches; ++k) {
            const QPointF a(s.pts[k * 4], s.pts[k * 4 + 1]);
            const QPointF b = k + 1 < n ? QPointF(s.pts[(k + 1) * 4], s.pts[(k + 1) * 4 + 1]) : a;
            touches = distToSegment(pos, a, b) <= hit;
        }
        if (touches) {
            m_strokes.removeAt(i);
            removed = true;
        }
    }
    if (removed) {
        m_eraseChanged = true;
        m_inkDirty = true;
        Q_EMIT strokesChanged();
        markDirty();
    }
    return removed;
}

bool PageDocument::eraseAreaAt(const QPointF &c, qreal radius)
{
    // Each touched stroke is cut where it enters and leaves the circle (widened by half the stroke's width, so no
    // sliver of ink is left showing); the pieces outside replace it in the same place in the drawing order.
    bool changed = false;
    for (int i = int(m_strokes.size()) - 1; i >= 0; --i) {
        const Stroke &s = m_strokes.at(i);
        if (!s.bounds.adjusted(-radius, -radius, radius, radius).contains(c))
            continue;
        const qreal r = radius + s.width / 2;
        const int n = s.pointCount();
        const auto pt = [&](int k) { return QPointF(s.pts[k * 4], s.pts[k * 4 + 1]); };
        const auto inside = [&](int k) { return QLineF(pt(k), c).length() < r; };
        if (n == 1) {
            if (inside(0)) {
                m_strokes.removeAt(i);
                changed = true;
            }
            continue;
        }
        QList<QVector<float>> pieces;
        QVector<float> cur;
        bool cut = false;
        const auto add = [&](int k) { cur << s.pts[k * 4] << s.pts[k * 4 + 1] << s.pts[k * 4 + 2] << s.pts[k * 4 + 3]; };
        const auto addAt = [&](int a, qreal t) {
            for (int f = 0; f < 4; ++f)
                cur << float(s.pts[a * 4 + f] + (s.pts[(a + 1) * 4 + f] - s.pts[a * 4 + f]) * t);
        };
        const auto endPiece = [&] {
            qreal len = 0;
            for (int k = 1; k < cur.size() / 4; ++k)
                len += QLineF(cur[(k - 1) * 4], cur[(k - 1) * 4 + 1], cur[k * 4], cur[k * 4 + 1]).length();
            if (cur.size() >= 8 && len >= 0.5)
                pieces << cur;
            cur.clear();
        };
        if (inside(0))
            cut = true;
        else
            add(0);
        for (int k = 0; k + 1 < n; ++k) {
            const QPointF a = pt(k), d = pt(k + 1) - a, f = a - c;
            const qreal A = QPointF::dotProduct(d, d), B = 2 * QPointF::dotProduct(f, d);
            const qreal C = QPointF::dotProduct(f, f) - r * r;
            const qreal disc = B * B - 4 * A * C;
            if (A <= 1e-9 || disc <= 0) { // the segment misses the circle (or is a repeated point)
                if (!inside(k + 1))
                    add(k + 1);
                continue;
            }
            const qreal root = std::sqrt(disc), t1 = (-B - root) / (2 * A), t2 = (-B + root) / (2 * A);
            if (t2 <= 0 || t1 >= 1) {
                add(k + 1);
                continue;
            }
            cut = true;
            if (t1 > 0) {
                addAt(k, t1);
                endPiece();
            } else {
                cur.clear(); // started inside
            }
            if (t2 < 1) {
                addAt(k, t2);
                add(k + 1);
            }
        }
        if (!cut)
            continue;
        endPiece();
        Stroke base = s;
        m_strokes.removeAt(i);
        for (int p = int(pieces.size()) - 1; p >= 0; --p) {
            Stroke piece = base;
            piece.id = Ulid::generate();
            piece.pts = pieces[p];
            piece.updateBounds();
            m_strokes.insert(i, piece);
        }
        changed = true;
    }
    if (changed) {
        m_eraseChanged = true;
        m_inkDirty = true;
        Q_EMIT strokesChanged();
        markDirty();
    }
    return changed;
}

void PageDocument::endErase()
{
    if (!m_eraseChanged && !m_undo.isEmpty()) {
        m_undo.removeLast(); // nothing was erased: no undo step
        Q_EMIT undoStateChanged();
    }
    if (m_eraseChanged)
        updateExtent();
    m_eraseChanged = false;
}

void PageDocument::cancelErase()
{
    if (!m_undo.isEmpty()) {
        if (m_eraseChanged)
            restore(m_undo.takeLast());
        else
            m_undo.removeLast();
        Q_EMIT undoStateChanged();
    }
    m_eraseChanged = false;
}

// ---------------- ink selection ----------------
QStringList PageDocument::strokesInPolygon(const QPolygonF &polygon) const
{
    QStringList ids;
    if (polygon.size() < 3)
        return ids;
    const QRectF area = polygon.boundingRect();
    for (const Stroke &s : std::as_const(m_strokes)) {
        if (!area.intersects(s.bounds))
            continue;
        const int n = s.pointCount();
        int inside = 0;
        for (int k = 0; k < n; ++k)
            inside += polygon.containsPoint(QPointF(s.pts[k * 4], s.pts[k * 4 + 1]), Qt::WindingFill) ? 1 : 0;
        if (n > 0 && inside * 10 >= n * 6)
            ids << s.id;
    }
    return ids;
}

QString PageDocument::strokeAt(const QPointF &pos, qreal radius) const
{
    for (int i = int(m_strokes.size()) - 1; i >= 0; --i) {
        const Stroke &s = m_strokes.at(i);
        if (!s.bounds.adjusted(-radius, -radius, radius, radius).contains(pos))
            continue;
        const qreal hit = radius + s.width / 2;
        const int n = s.pointCount();
        for (int k = 0; k < n; ++k) {
            const QPointF a(s.pts[k * 4], s.pts[k * 4 + 1]);
            const QPointF b = k + 1 < n ? QPointF(s.pts[(k + 1) * 4], s.pts[(k + 1) * 4 + 1]) : a;
            if (distToSegment(pos, a, b) <= hit)
                return s.id;
        }
    }
    return {};
}

QRectF PageDocument::strokesBounds(const QStringList &ids) const
{
    QRectF r;
    for (const Stroke &s : std::as_const(m_strokes))
        if (ids.contains(s.id))
            r = r.isNull() ? s.bounds : r.united(s.bounds);
    return r;
}

void PageDocument::transformStrokes(const QStringList &ids, const QTransform &t, qreal widthScale)
{
    transformSelection(ids, {}, t, widthScale);
}

QRectF PageDocument::transformedRect(const QRectF &rect, const QTransform &t, qreal scale)
{
    const QSizeF size = rect.size() * scale;
    const QPointF c = t.map(rect.center());
    return QRectF(c - QPointF(size.width(), size.height()) / 2, size);
}

qreal PageDocument::transformAngle(const QTransform &t)
{
    return qRadiansToDegrees(std::atan2(t.m12(), t.m11()));
}

qreal PageDocument::normalAngle(qreal d)
{
    d = std::fmod(d, 360.0);
    if (d <= -180)
        d += 360;
    else if (d > 180)
        d -= 360;
    return std::abs(d) < 0.05 ? 0 : d;
}

QPolygonF PageDocument::turnedRect(const QRectF &rect, qreal degrees)
{
    const QPolygonF poly(rect);
    if (degrees == 0)
        return poly;
    const QPointF c = rect.center();
    return QTransform().translate(c.x(), c.y()).rotate(degrees).translate(-c.x(), -c.y()).map(poly);
}

void PageDocument::transformSelection(const QStringList &strokeIds, const QStringList &objectIds, const QTransform &t, qreal scale,
                                      const QHash<QString, QRectF> &rects, const QString &mergeKey)
{
    if (!m_loaded || m_readOnly || (t.isIdentity() && qFuzzyCompare(scale, 1.0)))
        return;
    bool anyStroke = false, anyObject = false;
    for (const Stroke &s : std::as_const(m_strokes))
        anyStroke = anyStroke || strokeIds.contains(s.id);
    for (const Object &o : std::as_const(m_objects))
        anyObject = anyObject || objectIds.contains(o.id);
    if (!anyStroke && !anyObject)
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (mergeKey.isEmpty() || mergeKey != m_mergeKey || now - m_mergeAt > 1500 || m_undo.isEmpty())
        pushUndo(); // before touching the vectors: the snapshot shares (and then detaches) them
    else
        m_redo.clear();
    m_mergeKey = mergeKey;
    m_mergeAt = now;
    if (anyStroke) {
        for (Stroke &s : m_strokes) {
            if (!strokeIds.contains(s.id))
                continue;
            for (int i = 0; i + 3 < s.pts.size(); i += 4) {
                const QPointF p = t.map(QPointF(s.pts[i], s.pts[i + 1]));
                s.pts[i] = float(p.x());
                s.pts[i + 1] = float(p.y());
            }
            s.width = std::max(0.3, s.width * scale);
            s.updateBounds();
        }
        m_inkDirty = true;
        Q_EMIT strokesChanged();
    }
    for (int row = 0; row < m_objects.size(); ++row) {
        Object &o = m_objects[row];
        if (!objectIds.contains(o.id))
            continue;
        QRectF r = rects.value(o.id);
        if (r.isEmpty()) // estimate: text boxes have no stored height
            r = QRectF(o.x, o.y, (o.w > 0 ? o.w : 200) * o.scale, (o.h > 0 ? o.h : 40) * o.scale);
        const QRectF nr = transformedRect(QRectF(QPointF(o.x, o.y), r.size()), t, scale);
        QList<int> roles{PosXRole, PosYRole};
        const qreal turn = transformAngle(t);
        if (std::abs(turn) > 0.01) {
            o.rot = normalAngle(o.rot + turn);
            roles << ObjRotRole;
        }
        // keep the whole (turned) box on the page
        const QRectF hull = turnedRect(nr, o.rot).boundingRect();
        o.x = std::round(nr.x() + std::max<qreal>(0, -hull.left()));
        o.y = std::round(nr.y() + std::max<qreal>(0, -hull.top()));
        if (!qFuzzyCompare(scale, 1.0)) {
            if (o.kind == u"image"_s) {
                o.w = std::max<qreal>(8, std::round(o.w * scale));
                o.h = std::max<qreal>(8, std::round(o.h * scale));
                roles << BoxWidthRole << BoxHeightRole;
            } else {
                o.scale = std::clamp(o.scale * scale, 0.1, 20.0);
                if (std::abs(o.scale - 1) < 0.01)
                    o.scale = 1;
                roles << ObjScaleRole;
            }
        }
        Q_EMIT dataChanged(index(row), index(row), roles);
    }
    updateExtent();
    markDirty();
}

void PageDocument::moveStrokes(const QStringList &ids, qreal dx, qreal dy)
{
    transformStrokes(ids, QTransform::fromTranslate(dx, dy));
}

static constexpr qreal SpaceSlack = 0.01;

qreal PageDocument::spaceLimit(qreal y) const
{
    // (stroke points are floats: a stroke moved up to the line may end a hair above it)
    qreal top = -1;
    const auto see = [&](qreal t) {
        if (t >= y - SpaceSlack && (top < 0 || t < top))
            top = t;
    };
    for (const Object &o : std::as_const(m_objects))
        see(o.y);
    for (const Stroke &s : std::as_const(m_strokes))
        see(s.bounds.top());
    return top < 0 ? 0 : std::max<qreal>(0, top - y);
}

qreal PageDocument::insertSpace(qreal y, qreal dy)
{
    if (!m_loaded || m_readOnly || dy == 0)
        return 0;
    if (dy < 0)
        dy = std::max(dy, -spaceLimit(y)); // nothing moves above the line
    if (std::abs(dy) < 1e-6)
        return 0;
    QList<int> rows;
    for (int row = 0; row < m_objects.size(); ++row)
        if (m_objects.at(row).y >= y - SpaceSlack)
            rows << row;
    QList<int> strokes;
    for (int i = 0; i < m_strokes.size(); ++i)
        if (m_strokes.at(i).bounds.top() >= y - SpaceSlack)
            strokes << i;
    if (rows.isEmpty() && strokes.isEmpty())
        return 0;
    pushUndo(); // before touching the vectors: the snapshot shares (and then detaches) them
    for (int row : std::as_const(rows)) {
        m_objects[row].y = std::max<qreal>(0, m_objects.at(row).y + dy);
        Q_EMIT dataChanged(index(row), index(row), {PosYRole});
    }
    if (!strokes.isEmpty()) {
        for (int i : std::as_const(strokes)) {
            Stroke &s = m_strokes[i];
            for (int k = 1; k < s.pts.size(); k += 4)
                s.pts[k] = float(s.pts[k] + dy);
            s.updateBounds();
        }
        m_inkDirty = true;
        Q_EMIT strokesChanged();
    }
    updateExtent();
    markDirty();
    return dy;
}

void PageDocument::removeStrokes(const QStringList &ids)
{
    removeSelection(ids, {});
}

void PageDocument::removeSelection(const QStringList &strokeIds, const QStringList &objectIds)
{
    if (!m_loaded || m_readOnly)
        return;
    bool anyStroke = false, anyObject = false;
    for (const Stroke &s : std::as_const(m_strokes))
        anyStroke = anyStroke || strokeIds.contains(s.id);
    for (const Object &o : std::as_const(m_objects))
        anyObject = anyObject || objectIds.contains(o.id);
    if (!anyStroke && !anyObject)
        return;
    pushUndo();
    if (anyStroke) {
        m_strokes.removeIf([&](const Stroke &s) { return strokeIds.contains(s.id); });
        m_inkDirty = true;
        Q_EMIT strokesChanged();
    }
    for (int row = int(m_objects.size()) - 1; row >= 0; --row) {
        if (!objectIds.contains(m_objects.at(row).id))
            continue;
        beginRemoveRows({}, row, row);
        m_objects.removeAt(row);
        endRemoveRows();
    }
    updateExtent();
    markDirty();
}

QJsonObject PageDocument::selectionJson(const QStringList &strokeIds, const QStringList &objectIds) const
{
    QJsonArray objects;
    QVector<Object> sorted;
    for (const Object &o : std::as_const(m_objects))
        if (objectIds.contains(o.id))
            sorted << o;
    std::stable_sort(sorted.begin(), sorted.end(), [](const Object &a, const Object &b) { return a.z < b.z; });
    for (const Object &o : std::as_const(sorted))
        objects.append(objectToJson(o));
    return {{u"strokes"_s, strokesJson(strokeIds)}, {u"objects"_s, objects}, {u"root"_s, notebookRoot()}};
}

QVariantMap PageDocument::insertSelection(const QJsonObject &sel, const QPointF &offset)
{
    QVariantMap result{{u"strokes"_s, QStringList()}, {u"objects"_s, QStringList()}};
    if (!m_loaded || m_readOnly)
        return result;
    QVector<Stroke> strokes;
    QStringList strokeIds, objectIds;
    for (const QJsonValue &v : sel.value(u"strokes"_s).toArray()) {
        QJsonObject o = v.toObject();
        o.remove(u"id"_s);
        Stroke s = strokeFromJson(o); // gets a fresh id
        if (s.pointCount() == 0)
            continue;
        for (int i = 0; i + 3 < s.pts.size(); i += 4) {
            s.pts[i] = float(s.pts[i] + offset.x());
            s.pts[i + 1] = float(s.pts[i + 1] + offset.y());
        }
        s.updateBounds();
        strokes << s;
        strokeIds << s.id;
    }
    QVector<Object> objects;
    const QJsonArray objJson = sel.value(u"objects"_s).toArray();
    // pictures and attachments copied from another notebook come along (asset names are content hashes)
    const QString from = sel.value(u"root"_s).toString(), to = notebookRoot();
    if (!objJson.isEmpty() && !from.isEmpty() && !to.isEmpty() && QDir(from) != QDir(to)) {
        const QString text = QString::fromUtf8(QJsonDocument(objJson).toJson(QJsonDocument::Compact));
        for (const QString &name : Storage::assetRefsIn(text)) {
            const QString rel = QStringLiteral("_assets/") + name;
            if (name.contains(u"..") || QFile::exists(to + u'/' + rel) || !QFile::exists(from + u'/' + rel))
                continue;
            QDir(to).mkpath(u"_assets"_s);
            QFile::copy(from + u'/' + rel, to + u'/' + rel);
        }
    }
    for (const QJsonValue &v : objJson) {
        QJsonObject j = v.toObject();
        j.remove(u"id"_s);
        Object o = objectFromJson(j);
        o.raw.remove(u"id"_s);
        o.x = std::max<qreal>(0, o.x + offset.x());
        o.y = std::max<qreal>(0, o.y + offset.y());
        objects << o;
        objectIds << o.id;
    }
    if (strokes.isEmpty() && objects.isEmpty())
        return result;
    pushUndo();
    if (!strokes.isEmpty()) {
        m_strokes += strokes;
        m_inkDirty = true;
        Q_EMIT strokesChanged();
    }
    if (!objects.isEmpty()) {
        for (Object &o : objects)
            o.z = ++m_maxZ; // on top, in their old order
        const int at = int(m_objects.size());
        beginInsertRows({}, at, at + int(objects.size()) - 1);
        m_objects += objects;
        endInsertRows();
    }
    updateExtent();
    markDirty();
    result[u"strokes"_s] = strokeIds;
    result[u"objects"_s] = objectIds;
    return result;
}

void PageDocument::setStrokeStyle(const QStringList &ids, const QColor &color, qreal width, const QString &widthTool)
{
    if (!m_loaded || m_readOnly)
        return;
    const auto changes = [&](const Stroke &s) {
        return ids.contains(s.id)
            && ((color.isValid() && (s.color != color || !s.effect.isEmpty())) || (width > 0 && s.tool == widthTool && s.width != width));
    };
    if (std::none_of(m_strokes.cbegin(), m_strokes.cend(), changes))
        return;
    pushUndo();
    for (Stroke &s : m_strokes) {
        if (!ids.contains(s.id))
            continue;
        if (color.isValid()) {
            s.color = color;
            s.effect.clear();
        }
        if (width > 0 && s.tool == widthTool)
            s.width = width;
        s.updateBounds();
    }
    m_inkDirty = true;
    Q_EMIT strokesChanged();
    updateExtent();
    markDirty();
}

void PageDocument::restyleStrokes(const QStringList &ids, const QString &tool, const QColor &color, const QString &effect, qreal width)
{
    if (!m_loaded || m_readOnly || !color.isValid() || width <= 0 || tool.isEmpty())
        return;
    const auto changes = [&](const Stroke &s) {
        return ids.contains(s.id) && (s.tool != tool || s.color != color || s.effect != effect || s.width != width);
    };
    if (std::none_of(m_strokes.cbegin(), m_strokes.cend(), changes))
        return;
    pushUndo();
    for (Stroke &s : m_strokes) {
        if (!ids.contains(s.id))
            continue;
        s.tool = tool;
        s.color = color;
        s.effect = effect;
        s.width = width;
        s.updateBounds();
    }
    m_inkDirty = true;
    Q_EMIT strokesChanged();
    updateExtent();
    markDirty();
}

bool PageDocument::rectInPolygon(const QRectF &r, const QPolygonF &polygon, qreal degrees)
{
    const QPointF c = r.center();
    const QTransform turn = QTransform().translate(c.x(), c.y()).rotate(degrees).translate(-c.x(), -c.y());
    if (polygon.size() < 3 || !polygon.boundingRect().intersects(turn.mapRect(r)))
        return false;
    int inside = 0;
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k)
            inside += polygon.containsPoint(turn.map(QPointF(r.left() + r.width() * (0.1 + 0.4 * i), r.top() + r.height() * (0.1 + 0.4 * k))),
                                            Qt::WindingFill) ? 1 : 0;
    return inside >= 6;
}

QJsonArray PageDocument::strokesJson(const QStringList &ids) const
{
    QJsonArray out;
    for (const Stroke &s : std::as_const(m_strokes))
        if (ids.contains(s.id))
            out.append(strokeToJson(s));
    return out;
}

QStringList PageDocument::insertStrokes(const QJsonArray &strokes, const QPointF &offset)
{
    return insertSelection({{u"strokes"_s, strokes}}, offset).value(u"strokes"_s).toStringList();
}

// ---------------- images ----------------
QString PageDocument::notebookRoot() const
{
    return Storage::notebookRootFor(m_path);
}

static QString localOrContentPath(const QUrl &url)
{
    if (url.isLocalFile())
        return url.toLocalFile();
    if (url.scheme() == u"content"_s) // Android SAF: QFile understands content:// URLs
        return url.toString();
    if (url.scheme().isEmpty())
        return url.path();
    return {};
}

bool PageDocument::isImageUrl(const QUrl &url)
{
    const QString path = localOrContentPath(url);
    if (path.isEmpty())
        return false;
    const QByteArray fmt = QImageReader::imageFormat(path);
    return !fmt.isEmpty();
}

bool PageDocument::canImport(const QList<QUrl> &urls) const
{
    for (const QUrl &u : urls)
        if (isImageUrl(u))
            return true;
    return false;
}

QString PageDocument::addImageData(const QByteArray &data, const QString &ext, QSize natural, qreal x, qreal y, qreal maxWidth)
{
    if (!m_loaded || data.isEmpty() || natural.isEmpty())
        return {};
    QString err;
    const QString rel = Storage::storeAsset(notebookRoot(), data, ext, &err);
    if (rel.isEmpty()) {
        Q_EMIT importFailed(err);
        return {};
    }
    pushUndo();
    Object o;
    o.id = Ulid::generate();
    o.kind = u"image"_s;
    o.src = rel;
    o.x = std::max<qreal>(0, x);
    o.y = std::max<qreal>(0, y);
    // Large pictures start at a readable size; the original stays untouched in _assets.
    const qreal maxW = std::max<qreal>(120, maxWidth), maxH = 480;
    const qreal scale = std::min({1.0, maxW / natural.width(), maxH / natural.height()});
    o.w = std::round(natural.width() * scale);
    o.h = std::round(natural.height() * scale);
    o.z = ++m_maxZ;
    o.raw.insert(u"natural"_s, QJsonArray{natural.width(), natural.height()});
    const int row = int(m_objects.size());
    beginInsertRows({}, row, row);
    m_objects.append(o);
    endInsertRows();
    updateExtent();
    markDirty();
    return o.id;
}

QString PageDocument::addImageFile(const QUrl &url, qreal x, qreal y, qreal maxWidth)
{
    const QString path = localOrContentPath(url);
    QFile f(path);
    if (path.isEmpty() || !f.open(QIODevice::ReadOnly)) {
        Q_EMIT importFailed(path.isEmpty() ? url.toDisplayString() : f.errorString());
        return {};
    }
    const QByteArray data = f.readAll();
    QBuffer buf;
    buf.setData(data);
    QImageReader reader(&buf);
    reader.setAutoTransform(true);
    const QByteArray fmt = reader.format();
    QSize size = reader.size();
    if (reader.transformation() & QImageIOHandler::TransformationRotate90)
        size.transpose(); // EXIF-rotated phone photos
    if (fmt.isEmpty() || size.isEmpty()) {
        Q_EMIT importFailed(QStringLiteral("Not an image: %1").arg(QFileInfo(path).fileName()));
        return {};
    }
    return addImageData(data, QString::fromLatin1(fmt), size, x, y, maxWidth);
}

bool PageDocument::clipboardHasImage() const
{
    const QMimeData *md = QGuiApplication::clipboard()->mimeData();
    if (!md)
        return false;
    return md->hasImage() || canImport(md->urls());
}

QString PageDocument::pasteImage(qreal x, qreal y, qreal maxWidth)
{
    const QMimeData *md = QGuiApplication::clipboard()->mimeData();
    if (!md)
        return {};
    // Copied image files (Dolphin): keep the original bytes.
    QString last;
    qreal dy = 0;
    for (const QUrl &u : md->urls()) {
        if (!isImageUrl(u))
            continue;
        last = addImageFile(u, x, y + dy, maxWidth);
        const int row = rowOf(last);
        if (row >= 0)
            dy += m_objects.at(row).h + 16;
    }
    if (!last.isEmpty())
        return last;
    if (md->hasImage()) {
        const QImage img = qvariant_cast<QImage>(md->imageData());
        if (img.isNull())
            return {};
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        QImageWriter w(&buf, "png");
        w.setCompression(80);
        if (!w.write(img))
            return {};
        // Screenshots from HiDPI screens: show them at their logical size.
        QSize logical = img.size() / std::max<qreal>(1.0, img.devicePixelRatio());
        return addImageData(png, u"png"_s, logical, x, y, maxWidth);
    }
    return {};
}

qreal PageDocument::heightOf(const QString &id) const
{
    const int row = rowOf(id);
    return row < 0 ? 0 : m_objects.at(row).h;
}

// ---------------- tables ----------------
static qreal tableWidth(const PageDocument::Object &o)
{
    qreal t = 0;
    for (qreal w : o.colWidths)
        t += w;
    return t;
}

QString PageDocument::addTable(qreal x, qreal y, int rows, int columns, qreal maxWidth)
{
    if (!m_loaded)
        return {};
    rows = std::clamp(rows, 1, 100);
    columns = std::clamp(columns, 1, 20);
    pushUndo();
    Object o;
    o.id = Ulid::generate();
    o.kind = u"table"_s;
    o.x = std::max<qreal>(0, x);
    o.y = std::max<qreal>(0, y);
    const qreal colW = std::clamp(std::max<qreal>(240, maxWidth) / columns, 72.0, 140.0);
    for (int c = 0; c < columns; ++c)
        o.colWidths << std::round(colW);
    for (int r = 0; r < rows; ++r) {
        QStringList row;
        for (int c = 0; c < columns; ++c)
            row << QString();
        o.cells << row;
    }
    o.w = tableWidth(o);
    o.z = ++m_maxZ;
    const int at = int(m_objects.size());
    beginInsertRows({}, at, at);
    m_objects.append(o);
    endInsertRows();
    updateExtent();
    markDirty();
    return o.id;
}

int PageDocument::tableRows(const QString &id) const
{
    const int row = rowOf(id);
    return row < 0 ? 0 : int(m_objects.at(row).cells.size());
}

int PageDocument::tableColumns(const QString &id) const
{
    const int row = rowOf(id);
    return row < 0 ? 0 : int(m_objects.at(row).colWidths.size());
}

QString PageDocument::cellText(const QString &id, int r, int c) const
{
    const int row = rowOf(id);
    if (row < 0)
        return {};
    const Object &o = m_objects.at(row);
    if (r < 0 || r >= o.cells.size() || c < 0 || c >= o.cells.at(r).size())
        return {};
    return o.cells.at(r).at(c);
}

void PageDocument::setCell(const QString &id, int r, int c, const QString &text)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    Object &o = m_objects[row];
    if (r < 0 || r >= o.cells.size() || c < 0 || c >= o.cells.at(r).size() || o.cells.at(r).at(c) == text)
        return;
    o.cells[r][c] = text;
    markDirty();
}

void PageDocument::insertTableRow(const QString &id, int at)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s)
        return;
    pushUndo();
    Object &o = m_objects[row];
    at = std::clamp(at, 0, int(o.cells.size()));
    QStringList empty;
    for (int c = 0; c < o.colWidths.size(); ++c)
        empty << QString();
    o.cells.insert(at, empty);
    Q_EMIT dataChanged(index(row), index(row), {CellsRole});
    updateExtent();
    markDirty();
}

void PageDocument::insertTableColumn(const QString &id, int at)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s || m_objects.at(row).colWidths.size() >= 20)
        return;
    pushUndo();
    Object &o = m_objects[row];
    at = std::clamp(at, 0, int(o.colWidths.size()));
    const qreal w = o.colWidths.value(std::max(0, at - 1), 120);
    o.colWidths.insert(at, w);
    for (QStringList &r : o.cells)
        r.insert(at, QString());
    if (at < o.colAlign.size())
        o.colAlign.insert(at, o.colAlign.value(std::max(0, at - 1)));
    o.w = tableWidth(o);
    Q_EMIT dataChanged(index(row), index(row), {CellsRole, ColumnWidthsRole, BoxWidthRole});
    updateExtent();
    markDirty();
}

void PageDocument::removeTableRow(const QString &id, int r)
{
    removeTableRows(id, r, 1);
}

void PageDocument::removeTableColumn(const QString &id, int c)
{
    removeTableColumns(id, c, 1);
}

void PageDocument::emitTable(int row, bool widths)
{
    if (widths)
        Q_EMIT dataChanged(index(row), index(row), {CellsRole, ColumnWidthsRole, BoxWidthRole, TableStyleRole});
    else
        Q_EMIT dataChanged(index(row), index(row), {CellsRole, TableStyleRole});
    updateExtent();
    markDirty();
}

void PageDocument::removeTableRows(const QString &id, int first, int count)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s)
        return;
    const int n = int(m_objects.at(row).cells.size());
    first = std::max(0, first);
    count = std::min(count, n - first);
    if (count <= 0)
        return;
    if (count >= n) {
        removeObject(id); // every row: the table goes
        return;
    }
    pushUndo();
    m_objects[row].cells.remove(first, count);
    emitTable(row);
}

void PageDocument::removeTableColumns(const QString &id, int first, int count)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s)
        return;
    const int n = int(m_objects.at(row).colWidths.size());
    first = std::max(0, first);
    count = std::min(count, n - first);
    if (count <= 0)
        return;
    if (count >= n) {
        removeObject(id);
        return;
    }
    pushUndo();
    Object &o = m_objects[row];
    o.colWidths.remove(first, count);
    for (QStringList &r : o.cells)
        r.remove(first, count);
    for (int i = 0; i < count && first < o.colAlign.size(); ++i)
        o.colAlign.removeAt(first);
    o.w = tableWidth(o);
    emitTable(row, true);
}

// Moves the block [first, first + count) of `list` one step towards delta.
template<typename L>
static void shiftBlock(L &list, int first, int count, int delta)
{
    if (delta < 0)
        list.move(first - 1, first + count - 1); // the item above the block goes below it
    else
        list.move(first + count, first);         // the item below the block goes above it
}

bool PageDocument::moveTableRows(const QString &id, int first, int count, int delta)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s || count < 1 || (delta != -1 && delta != 1))
        return false;
    const int n = int(m_objects.at(row).cells.size());
    if (first < 0 || first + count > n || (delta < 0 && first == 0) || (delta > 0 && first + count >= n))
        return false;
    pushUndo(id);
    shiftBlock(m_objects[row].cells, first, count, delta);
    emitTable(row);
    return true;
}

bool PageDocument::moveTableColumns(const QString &id, int first, int count, int delta)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s || count < 1 || (delta != -1 && delta != 1))
        return false;
    const int n = int(m_objects.at(row).colWidths.size());
    if (first < 0 || first + count > n || (delta < 0 && first == 0) || (delta > 0 && first + count >= n))
        return false;
    pushUndo(id);
    Object &o = m_objects[row];
    shiftBlock(o.colWidths, first, count, delta);
    for (QStringList &r : o.cells)
        shiftBlock(r, first, count, delta);
    while (o.colAlign.size() < n)
        o.colAlign << QString();
    shiftBlock(o.colAlign, first, count, delta);
    emitTable(row, true);
    return true;
}

void PageDocument::sortTable(const QString &id, int column, bool descending, bool keepHeader)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s || column < 0 || column >= m_objects.at(row).colWidths.size())
        return;
    const int from = keepHeader ? 1 : 0;
    QVector<QStringList> rows = m_objects.at(row).cells.mid(from);
    if (rows.size() < 2)
        return;
    QCollator coll;
    coll.setNumericMode(true);
    coll.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(rows.begin(), rows.end(), [&](const QStringList &a, const QStringList &b) {
        const QString x = a.value(column).trimmed(), y = b.value(column).trimmed();
        if (x.isEmpty() != y.isEmpty())
            return y.isEmpty(); // empty cells last, either way round
        const int c = coll.compare(x, y);
        return descending ? c > 0 : c < 0;
    });
    if (rows == m_objects.at(row).cells.mid(from))
        return;
    pushUndo(id);
    Object &o = m_objects[row];
    for (int i = 0; i < rows.size(); ++i)
        o.cells[from + i] = rows.at(i);
    emitTable(row);
}

QVariantMap PageDocument::setTableCells(const QString &id, int r0, int c0, const QVariantList &grid, int fillRows, int fillColumns)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s || grid.isEmpty() || r0 < 0 || c0 < 0)
        return {};
    QVector<QStringList> g;
    for (const QVariant &r : grid)
        g << r.toStringList();
    int h = int(g.size()), w = 0;
    for (const QStringList &r : std::as_const(g))
        w = std::max(w, int(r.size()));
    if (w == 0)
        return {};
    const bool fill = h == 1 && w == 1 && (fillRows > 1 || fillColumns > 1);
    if (fill)
        h = std::max(1, fillRows), w = std::max(1, fillColumns);
    pushUndo(id);
    Object &o = m_objects[row];
    // grow to fit (at most 20 columns, 500 rows)
    const int cols = std::min(20, std::max(int(o.colWidths.size()), c0 + w));
    const int rows = std::min(500, std::max(int(o.cells.size()), r0 + h));
    const qreal lastW = o.colWidths.isEmpty() ? 120 : o.colWidths.last();
    while (o.colWidths.size() < cols)
        o.colWidths << lastW;
    for (QStringList &r : o.cells)
        while (r.size() < cols)
            r << QString();
    while (o.cells.size() < rows) {
        QStringList empty;
        for (int c = 0; c < cols; ++c)
            empty << QString();
        o.cells << empty;
    }
    for (int r = 0; r < h && r0 + r < rows; ++r)
        for (int c = 0; c < w && c0 + c < cols; ++c)
            o.cells[r0 + r][c0 + c] = fill ? g.at(0).at(0) : g.at(r).value(c);
    o.w = tableWidth(o);
    emitTable(row, true);
    return {{u"rows"_s, std::min(h, rows - r0)}, {u"columns"_s, std::min(w, cols - c0)}};
}

void PageDocument::clearTableCells(const QString &id, int r0, int c0, int r1, int c1)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s)
        return;
    const Object &cur = m_objects.at(row);
    r0 = std::max(0, std::min(r0, r1)), r1 = std::min(int(cur.cells.size()) - 1, std::max(r0, r1));
    c0 = std::max(0, std::min(c0, c1)), c1 = std::min(int(cur.colWidths.size()) - 1, std::max(c0, c1));
    bool any = false;
    for (int r = r0; r <= r1; ++r)
        for (int c = c0; c <= c1; ++c)
            any = any || !cur.cells.at(r).at(c).isEmpty();
    if (!any)
        return;
    pushUndo(id);
    Object &o = m_objects[row];
    for (int r = r0; r <= r1; ++r)
        for (int c = c0; c <= c1; ++c)
            o.cells[r][c].clear();
    emitTable(row);
}

void PageDocument::copyTableCells(const QString &id, int r0, int c0, int r1, int c1)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s)
        return;
    const Object &o = m_objects.at(row);
    QVector<QStringList> g;
    for (int r = std::max(0, std::min(r0, r1)); r <= std::min(int(o.cells.size()) - 1, std::max(r0, r1)); ++r) {
        QStringList line;
        for (int c = std::max(0, std::min(c0, c1)); c <= std::min(int(o.colWidths.size()) - 1, std::max(c0, c1)); ++c)
            line << o.cells.at(r).at(c);
        g << line;
    }
    auto *md = new QMimeData;
    md->setText(gridToTsv(g));
    md->setHtml(gridToHtml(g));
    QGuiApplication::clipboard()->setMimeData(md);
}

QVariantList PageDocument::clipboardGrid(bool anyText) const
{
    const QMimeData *md = QGuiApplication::clipboard()->mimeData();
    if (!md || !md->hasText())
        return {};
    QVariantList out;
    for (const QStringList &r : parseGrid(md->text(), !anyText))
        out << QVariant(r);
    return out;
}

QString PageDocument::addTableFromClipboard(qreal x, qreal y)
{
    const QMimeData *md = QGuiApplication::clipboard()->mimeData();
    if (!m_loaded || !md || !md->hasText())
        return {};
    QVector<QStringList> g = parseGrid(md->text(), true);
    if (g.isEmpty())
        return {};
    int cols = 0;
    for (const QStringList &r : std::as_const(g))
        cols = std::max(cols, int(r.size()));
    cols = std::min(cols, 20);
    if (g.size() > 500)
        g.resize(500);
    pushUndo();
    Object o;
    o.id = Ulid::generate();
    o.kind = u"table"_s;
    o.x = std::max<qreal>(0, x);
    o.y = std::max<qreal>(0, y);
    for (QStringList &r : g) {
        while (r.size() < cols)
            r << QString();
        while (r.size() > cols)
            r.removeLast();
    }
    for (int c = 0; c < cols; ++c) {
        qsizetype longest = 0;
        for (const QStringList &r : std::as_const(g))
            for (const QString &line : r.at(c).split(u'\n'))
                longest = std::max(longest, line.size());
        o.colWidths << std::clamp<qreal>(std::round(longest * 7.5 + 20), 72, 280); // QML fits them properly after
    }
    o.cells = g;
    o.w = tableWidth(o);
    o.z = ++m_maxZ;
    const int at = int(m_objects.size());
    beginInsertRows({}, at, at);
    m_objects.append(o);
    endInsertRows();
    updateExtent();
    markDirty();
    return o.id;
}

void PageDocument::setTableOption(const QString &id, const QString &key, bool on)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s)
        return;
    bool *field = key == u"header"_s ? &m_objects[row].header : key == u"borders"_s ? &m_objects[row].borders : nullptr;
    if (!field || *field == on)
        return;
    pushUndo();
    field = key == u"header"_s ? &m_objects[row].header : &m_objects[row].borders; // pushUndo may detach
    *field = on;
    emitTable(row);
}

void PageDocument::setColumnAlign(const QString &id, int first, int count, const QString &align)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s)
        return;
    const QString a = (align == u"center"_s || align == u"right"_s) ? align : QString();
    const int n = int(m_objects.at(row).colWidths.size());
    first = std::max(0, first);
    const int last = std::min(n, first + count);
    bool change = false;
    for (int c = first; c < last; ++c)
        change = change || m_objects.at(row).colAlign.value(c) != a;
    if (!change)
        return;
    pushUndo();
    Object &o = m_objects[row];
    while (o.colAlign.size() < n)
        o.colAlign << QString();
    for (int c = first; c < last; ++c)
        o.colAlign[c] = a;
    emitTable(row);
}

void PageDocument::setColumnWidths(const QString &id, const QVariantList &widths, bool newStep)
{
    const int row = rowOf(id);
    if (row < 0 || m_objects.at(row).kind != u"table"_s || widths.size() != m_objects.at(row).colWidths.size())
        return;
    QVector<qreal> ws;
    for (const QVariant &v : widths)
        ws << std::max<qreal>(32, std::round(v.toDouble()));
    if (ws == m_objects.at(row).colWidths)
        return;
    if (newStep)
        pushUndo();
    Object &o = m_objects[row];
    o.colWidths = ws;
    o.w = tableWidth(o);
    Q_EMIT dataChanged(index(row), index(row), {ColumnWidthsRole, BoxWidthRole});
    updateExtent();
    markDirty();
}

QVector<QStringList> PageDocument::parseGrid(const QString &input, bool requireTabs)
{
    QString text = input;
    text.replace(u"\r\n"_s, u"\n"_s).replace(u'\r', u'\n');
    while (text.endsWith(u'\n'))
        text.chop(1);
    if (text.isEmpty() || (requireTabs && !text.contains(u'\t')))
        return {};
    QVector<QStringList> rows;
    QStringList row;
    QString cell;
    qsizetype i = 0;
    bool atCellStart = true;
    while (i <= text.size()) {
        const QChar ch = i < text.size() ? text.at(i) : QChar(u'\n');
        if (atCellStart && ch == u'"' && i < text.size()) {
            // quoted cell (spreadsheets quote cells holding tabs, line breaks or quotes); \"\" is one quote
            qsizetype j = i + 1;
            QString q;
            bool closed = false;
            while (j < text.size()) {
                if (text.at(j) == u'"') {
                    if (j + 1 < text.size() && text.at(j + 1) == u'"') {
                        q += u'"';
                        j += 2;
                        continue;
                    }
                    closed = true;
                    break;
                }
                q += text.at(j++);
            }
            const QChar after = j + 1 < text.size() ? text.at(j + 1) : QChar(u'\n');
            if (closed && (after == u'\t' || after == u'\n')) {
                cell = q;
                i = j + 1;
                atCellStart = false;
                continue;
            }
        }
        atCellStart = false;
        if (ch == u'\t') {
            row << cell;
            cell.clear();
            atCellStart = true;
        } else if (ch == u'\n') {
            row << cell;
            cell.clear();
            rows << row;
            row.clear();
            atCellStart = true;
        } else {
            cell += ch;
        }
        ++i;
    }
    int w = 0;
    for (const QStringList &r : std::as_const(rows))
        w = std::max(w, int(r.size()));
    for (QStringList &r : rows)
        while (r.size() < w)
            r << QString();
    return rows;
}

QString PageDocument::gridToTsv(const QVector<QStringList> &grid)
{
    QStringList lines;
    for (const QStringList &r : grid) {
        QStringList cells;
        for (const QString &c : r) {
            if (c.contains(u'\t') || c.contains(u'\n') || c.startsWith(u'"'))
                cells << u'"' + QString(c).replace(u"\""_s, u"\"\""_s) + u'"';
            else
                cells << c;
        }
        lines << cells.join(u'\t');
    }
    return lines.join(u'\n') + u'\n';
}

QString PageDocument::gridToHtml(const QVector<QStringList> &grid)
{
    QString html = u"<table>"_s;
    for (const QStringList &r : grid) {
        html += u"<tr>"_s;
        for (const QString &c : r)
            html += u"<td>"_s + c.toHtmlEscaped().replace(u"\n"_s, u"<br>"_s) + u"</td>"_s;
        html += u"</tr>"_s;
    }
    return html + u"</table>"_s;
}

void PageDocument::setColumnWidth(const QString &id, int c, qreal width)
{
    const int row = rowOf(id);
    if (row < 0 || c < 0 || c >= m_objects.at(row).colWidths.size())
        return;
    width = std::max<qreal>(32, std::round(width));
    if (m_objects.at(row).colWidths.at(c) == width)
        return;
    pushUndo();
    Object &o = m_objects[row];
    o.colWidths[c] = width;
    o.w = tableWidth(o);
    Q_EMIT dataChanged(index(row), index(row), {ColumnWidthsRole, BoxWidthRole});
    updateExtent();
    markDirty();
}

// ---------------- history ----------------
bool PageDocument::loadSnapshot(const QString &snapshotFile, const QString &pagePath)
{
    m_timer.stop();
    m_readOnly = true;
    m_snapshotFile = snapshotFile;
    m_path = QDir::cleanPath(pagePath); // for asset paths only; read-only documents never write
    load();
    Q_EMIT pathChanged();
    Q_EMIT readOnlyChanged();
    return m_loaded;
}

void PageDocument::setHistoryMinutes(int m)
{
    if (m == m_historyMinutes)
        return;
    m_historyMinutes = m;
    Q_EMIT historyChanged();
}

void PageDocument::setHistoryKeepDays(int d)
{
    if (d == m_historyKeepDays)
        return;
    m_historyKeepDays = d;
    Q_EMIT historyChanged();
}

bool PageDocument::restoreVersion(const QString &snapshotFile)
{
    if (!m_loaded || m_readOnly)
        return false;
    bool ok = false;
    const QJsonObject snap = Storage::readJson(snapshotFile, &ok);
    const QJsonObject page = snap.value(u"page"_s).toObject();
    if (!ok || page.isEmpty())
        return false;
    // 1. what's here now becomes a version too, so a restore can always be undone from history
    save();
    PageHistory::snapshot(m_path, PageHistory::Policy{std::max(1, m_historyMinutes), m_historyKeepDays}, true);
    // 2. load the old version into this document (one page-undo step), keep identity and place
    PageDocument old;
    old.loadSnapshot(snapshotFile, m_path);
    pushUndo();
    m_undo.last().fullText = true;
    beginResetModel();
    m_objects = old.m_objects;
    m_maxZ = 0;
    for (const Object &o : std::as_const(m_objects))
        m_maxZ = std::max(m_maxZ, o.z);
    endResetModel();
    m_strokes = old.m_strokes;
    m_inkDirty = true;
    Q_EMIT strokesChanged();
    const QJsonValue bg = page.value(u"background"_s);
    if (bg.isObject())
        m_raw.insert(u"background"_s, bg);
    else
        m_raw.remove(u"background"_s);
    Q_EMIT backgroundChanged();
    const QJsonValue ts = page.value(u"titleStyle"_s);
    if (ts.isObject())
        m_raw.insert(u"titleStyle"_s, ts);
    else
        m_raw.remove(u"titleStyle"_s);
    Q_EMIT titleStyleChanged();
    m_title = page.value(u"title"_s).toString(m_title);
    Q_EMIT titleChanged();
    updateExtent();
    m_dirty = true;
    Q_EMIT dirtyChanged();
    return save();
}

QUrl PageDocument::resolveLink(const QString &link) const
{
    if (link.startsWith(u"_assets/"_s) && !m_path.isEmpty())
        return QUrl::fromLocalFile(notebookRoot() + u'/' + QUrl::fromPercentEncoding(link.toUtf8()));
    return QUrl(link);
}

QString PageDocument::addAttachment(const QUrl &file, qreal x, qreal y)
{
    if (!m_loaded || m_readOnly)
        return {};
    const QString local = file.isLocalFile() ? file.toLocalFile() : file.toString();
    QFile f(local);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QFileInfo fi(local);
    const QString rel = Storage::storeAsset(notebookRoot(), f.readAll(), fi.suffix());
    if (rel.isEmpty())
        return {};
    QString name = fi.fileName();
    for (const QChar c : u"\\[]*_`"_s)
        name.replace(c, u"\\"_s + c);
    const QString id = addTextBox(x, y);
    setMarkdown(id, u"📎 ["_s + name + u"]("_s + rel + u")"_s);
    return id;
}

QVariantMap PageDocument::stats() const
{
    int words = 0, chars = 0, text = 0, pictures = 0, tables = 0;
    static const QRegularExpression wordRe(u"[\\p{L}\\p{N}][\\p{L}\\p{N}'’_-]*"_s);
    static const QRegularExpression mdNoise(u"(\\]\\([^)]*\\))|[#*_~`>\\[\\]]|^\\s*([-+]|\\d+\\.)\\s+(\\[[ xX]\\]\\s*)?"_s,
                                            QRegularExpression::MultilineOption);
    auto count = [&](QString s) {
        s.replace(mdNoise, u" "_s);
        for (auto it = wordRe.globalMatch(s); it.hasNext(); it.next())
            ++words;
        for (const QChar c : std::as_const(s))
            chars += c.isSpace() ? 0 : 1;
    };
    for (const Object &o : m_objects) {
        if (o.kind == u"text"_s) {
            ++text;
            count(o.markdown);
        } else if (o.kind == u"image"_s) {
            ++pictures;
        } else if (o.kind == u"table"_s) {
            ++tables;
            for (const QStringList &row : o.cells)
                for (const QString &cell : row)
                    count(cell);
        }
    }
    return {{u"words"_s, words}, {u"characters"_s, chars}, {u"textBoxes"_s, text}, {u"pictures"_s, pictures},
            {u"tables"_s, tables}, {u"strokes"_s, int(m_strokes.size())}};
}

int PageDocument::linkMentionsIn(const QString &path, const QString &title, const QString &url, const QString &objectId)
{
    PageDocument doc;
    doc.setPath(path);
    if (!doc.isLoaded() || doc.isReadOnly())
        return 0;
    int total = 0;
    for (const QJsonValue &v : Storage::readJson(path).value(u"objects"_s).toArray()) {
        const QJsonObject o = v.toObject();
        const QString id = o.value(u"id"_s).toString();
        if (o.value(u"type"_s).toString() != u"text"_s || (!objectId.isEmpty() && id != objectId))
            continue;
        int n = 0;
        const QString md = Links::linkMentions(doc.markdownOf(id), title, url, &n);
        if (n > 0) {
            doc.setMarkdown(id, md);
            total += n;
        }
    }
    if (total > 0 && !doc.save())
        return 0;
    return total;
}

// ---- file printouts ----
bool PageDocument::printoutAvailable() const
{
    return Printout::available();
}

bool PageDocument::isPrintable(const QUrl &file) const
{
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    return Printout::available() && path.endsWith(u".pdf"_s, Qt::CaseInsensitive);
}

bool PageDocument::addPrintout(const QUrl &file, qreal x, qreal y, qreal width)
{
    if (!m_loaded || m_readOnly || m_printoutCancel || !isPrintable(file))
        return false;
    const QString path = localOrContentPath(file);
    QFile f(path);
    if (path.isEmpty() || !f.open(QIODevice::ReadOnly)) {
        Q_EMIT importFailed(path.isEmpty() ? file.toDisplayString() : f.errorString());
        return false;
    }
    // keep the PDF itself first (also lets the user open it in a viewer)
    QString err;
    const QString pdfRel = Storage::storeAsset(notebookRoot(), f.readAll(), u"pdf"_s, &err);
    if (pdfRel.isEmpty()) {
        Q_EMIT importFailed(err);
        return false;
    }
    const QString pdfPath = notebookRoot() + u'/' + pdfRel;
    const QString name = QFileInfo(path).fileName();
    width = std::clamp<qreal>(width, 240, 1200);
    // render at twice the shown width (sharp on HiDPI and when zoomed), within reason
    const int px = int(std::clamp<qreal>(width * 2, 800, 1700));
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_printoutCancel = cancel;
    QPointer<PageDocument> self(this);
    QThread *worker = QThread::create([=] {
        QString error;
        const QList<Printout::Page> pages = Printout::render(pdfPath, px, 200, [&](int done, int total) {
            if (cancel->load())
                return false;
            QMetaObject::invokeMethod(qApp, [self, done, total] {
                if (self)
                    Q_EMIT self->printoutProgress(done, total);
            }, Qt::QueuedConnection);
            return true;
        }, &error);
        QVariantList list;
        for (const Printout::Page &p : pages)
            list << QVariantMap{{u"png"_s, p.png}, {u"w"_s, p.size.width()}, {u"h"_s, p.size.height()}, {u"text"_s, p.text}};
        const bool cancelled = cancel->load();
        QMetaObject::invokeMethod(qApp, [self, cancel, cancelled, error, list, pdfRel, name, x, y, width] {
            if (!self || self->m_printoutCancel != cancel)
                return;
            self->m_printoutCancel.reset();
            if (cancelled) {
                Q_EMIT self->printoutFinished(QString(), 0, QString());
                return;
            }
            if (list.isEmpty()) {
                Q_EMIT self->printoutFinished(QString(), 0, error.isEmpty() ? u"The PDF has no pages"_s : error);
                return;
            }
            self->finishPrintout(pdfRel, name, list, x, y, width);
        }, Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start(QThread::LowPriority);
    Q_EMIT printoutProgress(0, Printout::pageCount(pdfPath));
    return true;
}

void PageDocument::cancelPrintout()
{
    if (m_printoutCancel)
        m_printoutCancel->store(true);
}

void PageDocument::finishPrintout(const QString &pdfRel, const QString &name, const QVariantList &pages, qreal x, qreal y,
                                  qreal width)
{
    if (!m_loaded || m_readOnly)
        return;
    pushUndo();
    int minZ = 0;
    for (const Object &o : std::as_const(m_objects))
        minZ = std::min(minZ, o.z);
    const QString group = Ulid::generate(); // ties the pages and the link together
    // the link to the PDF, above the pages
    QString label = name;
    for (const QChar c : u"\\[]*_`<>"_s)
        label.replace(c, u"\\"_s + c);
    Object link;
    link.id = Ulid::generate();
    link.kind = u"text"_s;
    link.x = std::max<qreal>(0, x);
    link.y = std::max<qreal>(0, y);
    link.w = 0;
    link.z = ++m_maxZ;
    link.markdown = u"📄 ["_s + label + u"]("_s + pdfRel + u")  ·  "_s
                    + (pages.size() == 1 ? u"1 page"_s : QString::number(pages.size()) + u" pages"_s);
    link.raw.insert(u"printout"_s, QJsonObject{{u"file"_s, pdfRel}, {u"group"_s, group}, {u"page"_s, 0}});
    QList<Object> add{link};
    qreal top = link.y + 40;
    int n = 0;
    for (const QVariant &v : pages) {
        const QVariantMap p = v.toMap();
        QString err;
        const QString rel = Storage::storeAsset(notebookRoot(), p.value(u"png"_s).toByteArray(), u"png"_s, &err);
        if (rel.isEmpty())
            continue;
        Object o;
        o.id = Ulid::generate();
        o.kind = u"image"_s;
        o.src = rel;
        o.x = link.x;
        o.y = top;
        o.w = std::round(width);
        o.h = std::round(width * p.value(u"h"_s).toDouble() / std::max(1.0, p.value(u"w"_s).toDouble()));
        o.z = minZ - 1; // behind everything: notes and ink go on top
        o.raw.insert(u"natural"_s, QJsonArray{p.value(u"w"_s).toInt(), p.value(u"h"_s).toInt()});
        o.raw.insert(u"printout"_s, QJsonObject{{u"file"_s, pdfRel}, {u"group"_s, group}, {u"page"_s, ++n}});
        const QString text = p.value(u"text"_s).toString();
        if (!text.isEmpty())
            o.raw.insert(u"ocr"_s, text);
        add << o;
        top += o.h + 16;
    }
    const int row = int(m_objects.size());
    beginInsertRows({}, row, row + int(add.size()) - 1);
    m_objects.append(add);
    endInsertRows();
    updateExtent();
    markDirty();
    Q_EMIT printoutFinished(add.size() > 1 ? add.at(1).id : link.id, n, QString());
}

QStringList PageDocument::printoutObjects(const QString &id) const
{
    const int row = rowOf(id);
    if (row < 0)
        return {};
    const QString group = m_objects.at(row).raw.value(u"printout"_s).toObject().value(u"group"_s).toString();
    if (group.isEmpty())
        return {id};
    QStringList out;
    for (const Object &o : std::as_const(m_objects))
        if (o.raw.value(u"printout"_s).toObject().value(u"group"_s).toString() == group)
            out << o.id;
    return out;
}

void PageDocument::removeObjects(const QStringList &ids)
{
    if (ids.isEmpty() || m_readOnly)
        return;
    pushUndo();
    for (int row = int(m_objects.size()) - 1; row >= 0; --row) {
        if (!ids.contains(m_objects.at(row).id))
            continue;
        beginRemoveRows({}, row, row);
        m_objects.removeAt(row);
        endRemoveRows();
    }
    updateExtent();
    markDirty();
}

// ---------------- file sync ----------------
QByteArray PageDocument::diskStamp() const
{
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash h(QCryptographicHash::Sha1);
    h.addData(f.readAll());
    QFile ink(Storage::inkPathFor(m_path));
    if (ink.open(QIODevice::ReadOnly)) {
        h.addData(QByteArrayView("\n--ink--\n"));
        h.addData(ink.readAll());
    }
    return h.result();
}

void PageDocument::rememberBase()
{
    m_basePage = pageJson();
    m_baseInk = inkJson();
    m_stamp = diskStamp();
    m_diskRetries = 0;
}

void PageDocument::watchFiles()
{
    const QStringList old = m_watcher.files() + m_watcher.directories();
    if (!old.isEmpty())
        m_watcher.removePaths(old);
    if (m_readOnly || !m_loaded || m_path.isEmpty())
        return;
    QStringList paths{QFileInfo(m_path).absolutePath()};
    if (QFile::exists(m_path))
        paths << m_path;
    if (QFile::exists(Storage::inkPathFor(m_path)))
        paths << Storage::inkPathFor(m_path);
    m_watcher.addPaths(paths);
}

void PageDocument::setMissing(bool missing)
{
    if (missing == m_missing)
        return;
    m_missing = missing;
    Q_EMIT missingChanged();
}

void PageDocument::applyJson(const QJsonObject &page, const QJsonArray &ink)
{
    m_raw = page;
    QVector<Object> incoming;
    QSet<QString> keep;
    for (const QJsonValue &v : page.value(u"objects"_s).toArray()) {
        incoming << objectFromJson(v.toObject());
        keep.insert(incoming.last().id);
    }
    for (int row = int(m_objects.size()) - 1; row >= 0; --row) {
        const Object &o = m_objects.at(row);
        if (keep.contains(o.id) || (o.kind == u"text"_s && o.markdown.trimmed().isEmpty()))
            continue; // (empty boxes are never saved: a box just clicked into stays)
        beginRemoveRows({}, row, row);
        m_objects.removeAt(row);
        endRemoveRows();
    }
    for (const Object &o : std::as_const(incoming)) {
        const int row = rowOf(o.id);
        if (row >= 0 && m_objects.at(row).kind != o.kind) {
            beginRemoveRows({}, row, row);
            m_objects.removeAt(row);
            endRemoveRows();
        } else if (row >= 0) {
            if (objectToJson(m_objects.at(row)) != objectToJson(o)) {
                m_objects[row] = o;
                Q_EMIT dataChanged(index(row), index(row));
            }
            continue;
        }
        const int at = int(m_objects.size());
        beginInsertRows({}, at, at);
        m_objects.append(o);
        endInsertRows();
    }
    m_maxZ = 0;
    for (const Object &o : std::as_const(m_objects))
        m_maxZ = std::max(m_maxZ, o.z);

    QVector<Stroke> strokes;
    for (const QJsonValue &v : ink) {
        const Stroke st = strokeFromJson(v.toObject());
        if (st.pointCount() > 0)
            strokes << st;
    }
    const bool inkChanged = !sameInk(strokes, m_strokes);
    m_strokes = strokes;
    if (inkChanged)
        Q_EMIT strokesChanged();
    const QString title = page.value(u"title"_s).toString();
    if (title != m_title) {
        m_title = title;
        Q_EMIT titleChanged();
    }
    Q_EMIT backgroundChanged();
    Q_EMIT titleStyleChanged();
    updateExtent();
}

void PageDocument::checkDisk()
{
    if (!m_loaded || m_readOnly || m_path.isEmpty() || m_stamp.isEmpty())
        return;
    watchFiles(); // an atomic replace (rename over the file) drops the watch on it
    if (!QFile::exists(m_path)) {
        setMissing(true);
        return;
    }
    setMissing(false);
    const QByteArray now = diskStamp();
    if (now == m_stamp)
        return;
    bool ok = false;
    const QJsonObject remote = Storage::readJson(m_path, &ok);
    if (!ok || remote.value(u"id"_s).toString() != pageId()) {
        // half-written by a tool that doesn't write atomically: look again in a moment
        if (++m_diskRetries <= 10)
            m_diskTimer.start(500);
        return;
    }
    m_diskRetries = 0;
    QJsonArray remoteInk;
    QFile inkFile(Storage::inkPathFor(m_path));
    if (inkFile.open(QIODevice::ReadOnly))
        remoteInk = SyncMerge::parseInk(inkFile.readAll());

    int conflicts = 0;
    pushUndo(); // Ctrl+Z puts the layout back as it was before the update
    if (!m_dirty) {
        applyJson(remote, remoteInk);
        m_inkDirty = false;
    } else {
        // Edits here and there: merge. The other device's version is kept in history either way.
        const SyncMerge::Result r = SyncMerge::threeWay(m_basePage, m_baseInk, pageJson(), inkJson(), remote, remoteInk);
        PageHistory::snapshot(m_path, PageHistory::Policy{std::max(1, m_historyMinutes), m_historyKeepDays}, true);
        applyJson(r.page, r.ink);
        conflicts = r.conflicts;
        m_inkDirty = true;
    }
    m_basePage = remote;
    m_baseInk = remoteInk;
    m_stamp = diskStamp();
    if (m_dirty)
        m_timer.start(); // write the merged page
    Q_EMIT externallyChanged(conflicts);
}

void PageDocument::relocate(const QString &newPath)
{
    const QString clean = newPath.isEmpty() ? QString() : QDir::cleanPath(newPath);
    if (!m_loaded || m_readOnly || clean.isEmpty() || clean == m_path)
        return;
    m_path = clean;
    setMissing(false);
    watchFiles();
    Q_EMIT pathChanged();
    checkDisk();
}

bool PageDocument::keepDeleted()
{
    if (!m_loaded || m_readOnly || !QFileInfo(m_path).absoluteDir().exists())
        return false;
    m_stamp.clear();
    setMissing(false);
    m_dirty = true;
    m_inkDirty = true;
    Q_EMIT dirtyChanged();
    return save();
}

QVariantMap PageDocument::mergeFrom(const QString &file)
{
    if (!m_loaded || m_readOnly)
        return {};
    bool ok = false;
    const QJsonObject j = Storage::readJson(file, &ok);
    if (!ok)
        return {};
    QJsonObject otherPage = j;
    QJsonArray otherInk;
    if (j.value(u"format"_s).toString() == u"dormer-version/1"_s) {
        otherPage = j.value(u"page"_s).toObject();
        otherInk = j.value(u"ink"_s).toArray();
    }
    const SyncMerge::Result r = SyncMerge::unionMerge(pageJson(), inkJson(), otherPage, otherInk);
    if (r.added + r.conflicts > 0) {
        pushUndo();
        applyJson(r.page, r.ink);
        m_inkDirty = true;
        markDirty();
    }
    return {{u"added"_s, r.added}, {u"conflicts"_s, r.conflicts}};
}

QStringList PageDocument::assetRefs() const
{
    QSet<QString> refs;
    auto scan = [&](const QVector<Object> &objects) {
        for (const Object &o : objects) {
            refs += Storage::assetRefsIn(o.src);
            refs += Storage::assetRefsIn(o.markdown);
            for (const QStringList &row : o.cells)
                for (const QString &cell : row)
                    refs += Storage::assetRefsIn(cell);
            if (!o.raw.isEmpty())
                refs += Storage::assetRefsIn(QString::fromUtf8(QJsonDocument(o.raw).toJson(QJsonDocument::Compact)));
        }
    };
    scan(m_objects);
    for (const Snapshot &s : m_undo)
        scan(s.objects);
    for (const Snapshot &s : m_redo)
        scan(s.objects);
    return QStringList(refs.begin(), refs.end());
}
