// SPDX-License-Identifier: GPL-3.0-or-later
#include "library.h"
#include "storage.h"
#include "ulid.h"
#include "tags.h"
#include "syncmerge.h"
#include "pagehistory.h"
#include "templates.h"
#include "fuzzy.h"

#include <QCollator>
#include <QRegularExpression>
#include <QDateTime>
#include <QDirIterator>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSaveFile>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonObject>
#include <QStandardPaths>
#include <QPointer>
#include <QThreadPool>
#include <QCoreApplication>
#include <QSet>
#include <algorithm>
#include <climits>
#include <functional>

using namespace Qt::StringLiterals;

namespace {
const QStringList kSectionColors = {u"#7E57C2"_s, u"#2E86DE"_s, u"#27AE60"_s, u"#E1A23B"_s, u"#E8663D"_s, u"#C2477F"_s, u"#16A2B8"_s};
const QString kUntitledPage = u"Untitled page"_s;

bool isHidden(const QString &name)
{
    return name.startsWith(u'.') || name.startsWith(u'_');
}

// Stable order: ids listed in `order` first (in that order), the rest after, by `fallbackKey`.
template<typename T, typename Key>
void sortByOrder(std::vector<std::unique_ptr<T>> &items, const QJsonArray &order, Key fallbackKey)
{
    QHash<QString, int> pos;
    for (int i = 0; i < order.size(); ++i)
        pos.insert(order.at(i).toString(), i);
    std::stable_sort(items.begin(), items.end(), [&](const auto &a, const auto &b) {
        const int pa = pos.value(a->id, INT_MAX), pb = pos.value(b->id, INT_MAX);
        if (pa != pb)
            return pa < pb;
        return fallbackKey(*a) < fallbackKey(*b);
    });
}
}

int Library::Node::row() const
{
    if (!parent)
        return 0;
    for (size_t i = 0; i < parent->children.size(); ++i)
        if (parent->children[i].get() == this)
            return int(i);
    return 0;
}

Library::Library(QObject *parent)
    : QAbstractItemModel(parent)
    , m_root(std::make_unique<Node>())
    , m_rootPath(defaultRootPath())
{
    // File sync: when files change underneath (Syncthing, Nextcloud…), rescan shortly after the burst settles.
    m_rescanTimer.setSingleShot(true);
    m_rescanTimer.setInterval(700);
    connect(&m_rescanTimer, &QTimer::timeout, this, &Library::rescan);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_rescanTimer, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_rescanTimer, qOverload<>(&QTimer::start));
    reload();
}

Library::~Library() = default;

QString Library::defaultRootPath()
{
    const QString env = qEnvironmentVariable("DORMER_LIBRARY");
    if (!env.isEmpty())
        return QDir::cleanPath(QDir(env).absolutePath());
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + u"/Dormer"_s;
}

void Library::setRootPath(const QString &path)
{
    const QString clean = QDir::cleanPath(QDir(path).absolutePath());
    if (clean == m_rootPath)
        return;
    m_rootPath = clean;
    Q_EMIT rootPathChanged();
    Q_EMIT tagDefinitionsChanged();
    m_pensSeen.clear();
    Q_EMIT pensChanged();
    reload();
}

// ---- model ----
Library::Node *Library::nodeAt(const QModelIndex &index) const
{
    return index.isValid() ? static_cast<Node *>(index.internalPointer()) : nullptr;
}

QModelIndex Library::indexOf(const Node *node) const
{
    if (!node || node == m_root.get())
        return {};
    return createIndex(node->row(), 0, const_cast<Node *>(node));
}

QModelIndex Library::index(int row, int column, const QModelIndex &parent) const
{
    const Node *p = parent.isValid() ? nodeAt(parent) : m_root.get();
    if (column != 0 || row < 0 || row >= int(p->children.size()))
        return {};
    return createIndex(row, 0, p->children[row].get());
}

QModelIndex Library::parent(const QModelIndex &child) const
{
    const Node *n = nodeAt(child);
    if (!n || !n->parent || n->parent == m_root.get())
        return {};
    return indexOf(n->parent);
}

int Library::rowCount(const QModelIndex &parent) const
{
    if (parent.column() > 0)
        return 0;
    const Node *p = parent.isValid() ? nodeAt(parent) : m_root.get();
    return int(p->children.size());
}

int Library::columnCount(const QModelIndex &) const
{
    return 1;
}

QVariant Library::data(const QModelIndex &index, int role) const
{
    const Node *n = nodeAt(index);
    if (!n)
        return {};
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return n->name;
    case KindRole:
        return int(n->kind);
    case IdRole:
        return n->id;
    case PathRole:
        return n->path;
    case ColorRole:
        return n->color;
    case CoverOnlyRole: return n->coverOnly;
    case IconNameRole:
        switch (n->kind) {
        case Notebook: return n->icon.isEmpty() ? u"folder-notes"_s : n->icon;
        case Section: return u"view-pim-notes"_s;
        case Page: return u"note"_s;
        case Group: return n->icon;
        }
    }
    return {};
}

QHash<int, QByteArray> Library::roleNames() const
{
    return {{Qt::DisplayRole, "display"}, {NameRole, "name"}, {KindRole, "kind"}, {IdRole, "nodeId"}, {PathRole, "path"}, {ColorRole, "color"}, {IconNameRole, "iconName"}, {CoverOnlyRole, "coverOnly"}};
}

// ---- tags ----
QVariantList Library::defaultTagDefinitions() const
{
    return Tags::defaults();
}

QVariantList Library::tagDefinitions() const
{
    const QJsonArray a = Storage::readJson(m_rootPath + u'/' + QLatin1String(Storage::LibraryFile)).value(u"tags"_s).toArray();
    if (a.isEmpty())
        return Tags::defaults();
    return a.toVariantList();
}

void Library::setTagDefinitions(const QVariantList &defs)
{
    const QString file = m_rootPath + u'/' + QLatin1String(Storage::LibraryFile);
    QJsonObject obj = Storage::readJson(file);
    obj.insert(u"format"_s, u"dormer-library/1"_s);
    QJsonArray clean;
    for (const QVariant &v : defs) {
        const QVariantMap m = v.toMap();
        const QString e = m.value(u"emoji"_s).toString().trimmed();
        if (!e.isEmpty())
            clean.append(QJsonObject{{u"emoji"_s, e}, {u"label"_s, m.value(u"label"_s).toString().trimmed()}});
    }
    if (clean.isEmpty())
        obj.remove(u"tags"_s); // back to the built-ins
    else
        obj.insert(u"tags"_s, clean);
    QDir().mkpath(m_rootPath);
    if (Storage::writeJson(file, obj))
        Q_EMIT tagDefinitionsChanged();
}

QVariantList Library::pens() const
{
    const QJsonArray a = Storage::readJson(m_rootPath + u'/' + QLatin1String(Storage::LibraryFile)).value(u"pens"_s).toArray();
    m_pensSeen = QJsonDocument(a).toJson(QJsonDocument::Compact);
    return a.toVariantList();
}

void Library::setPens(const QVariantList &pens)
{
    const QString file = m_rootPath + u'/' + QLatin1String(Storage::LibraryFile);
    QJsonObject obj = Storage::readJson(file);
    const QJsonArray a = QJsonArray::fromVariantList(pens);
    if (obj.value(u"pens"_s).toArray() == a && !(a.isEmpty() && obj.contains(u"pens"_s)))
        return;
    obj.insert(u"format"_s, u"dormer-library/1"_s);
    if (a.isEmpty())
        obj.remove(u"pens"_s); // back to the default pens
    else
        obj.insert(u"pens"_s, a);
    QDir().mkpath(m_rootPath);
    if (Storage::writeJson(file, obj)) {
        m_pensSeen = QJsonDocument(a).toJson(QJsonDocument::Compact);
        Q_EMIT pensChanged();
    }
}

// ---- loading ----
void Library::reload()
{
    beginResetModel();
    m_root->children.clear();
    fillTree(m_root.get());
    endResetModel();
    watchFolders();
    scanConflicts();
}

void Library::fillTree(Node *top) const
{
    const QDir root(m_rootPath);
    if (!root.exists())
        return;
    for (const QString &entry : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (isHidden(entry))
            continue;
        if (auto nb = loadNotebook(root.filePath(entry))) {
            if (m_closed.contains(nb->id))
                continue;
            nb->parent = top;
            top->children.push_back(std::move(nb));
        }
    }
    // library.json lists the notebook order (drag and drop); unlisted ones follow, by name
    const QJsonArray order = Storage::readJson(root.filePath(QLatin1String(Storage::LibraryFile))).value(u"notebooks"_s).toArray();
    sortByOrder(top->children, order, [](const Node &n) { return n.name.toLower(); });
}

// ---- file sync ----
QByteArray Library::digestOf(const Node *top) const
{
    QCryptographicHash h(QCryptographicHash::Sha1);
    static const bool debug = qEnvironmentVariableIsSet("DORMER_DEBUG_SYNC");
    const std::function<void(const Node *)> walk = [&](const Node *n) {
        const QString line = QString::number(n->kind) + u'|' + n->id + u'|' + n->name + u'|' + n->path + u'|' + n->color
            + u'|' + n->parentPageId + u'|' + n->created + u'|' + n->templateId + u'|' + n->daily + u'|' + n->sortMode + u'|' + n->icon + u'\n';
        h.addData(line.toUtf8());
        if (debug)
            qInfo().noquote() << "digest" << line.trimmed();
        for (const auto &c : n->children)
            walk(c.get());
        h.addData(QByteArrayView("^"));
    };
    walk(top);
    // the tag set lives in library.json too
    h.addData(QJsonDocument(Storage::readJson(m_rootPath + u'/' + QLatin1String(Storage::LibraryFile)).value(u"tags"_s).toArray()).toJson(QJsonDocument::Compact));
    return h.result();
}

void Library::watchFolders()
{
    const QStringList old = m_watcher.directories() + m_watcher.files();
    if (!old.isEmpty())
        m_watcher.removePaths(old);
    if (!m_watching || !QDir(m_rootPath).exists())
        return;
    QStringList dirs{m_rootPath};
    const std::function<void(const Node *)> walk = [&](const Node *n) {
        if (n->kind != Page)
            dirs << n->path;
        for (const auto &c : n->children)
            walk(c.get());
    };
    for (const auto &c : m_root->children)
        walk(c.get());
    dirs.removeDuplicates();
    m_watcher.addPaths(dirs);
}

void Library::setWatching(bool on)
{
    if (on == m_watching)
        return;
    m_watching = on;
    watchFolders();
    Q_EMIT watchingChanged();
}

void Library::rescan()
{
    const int resolved = resolveSyncConflicts();
    // pens changed by another device (library.json arrived through sync)
    const QByteArray pensNow = QJsonDocument(Storage::readJson(m_rootPath + u'/' + QLatin1String(Storage::LibraryFile))
                                                 .value(u"pens"_s).toArray()).toJson(QJsonDocument::Compact);
    if (pensNow != m_pensSeen)
        Q_EMIT pensChanged();
    Node fresh;
    fillTree(&fresh);
    // compare with the tree as it is in memory now (our own edits update it without a reload)
    if (digestOf(&fresh) != digestOf(m_root.get())) {
        reload();
        Q_EMIT tagDefinitionsChanged();
        Q_EMIT externallyChanged();
        Q_EMIT templatesChanged();
    } else {
        watchFolders(); // new folders may have appeared (or been replaced)
        if (resolved > 0)
            scanConflicts();
    }
    Q_EMIT filesChanged();
}

int Library::resolveSyncConflicts()
{
    int handled = 0;
    QStringList pages; // page conflicts turned into history versions
    const std::function<void(const QString &, int)> visit = [&](const QString &dirPath, int depth) {
        QDir dir(dirPath);
        for (const QFileInfo &fi : dir.entryInfoList(QDir::Files | QDir::Hidden)) {
            QString original, label;
            if (!SyncMerge::parseConflictName(fi.fileName(), &original, &label))
                continue;
            const QString orig = dir.filePath(original);
            const QString copy = fi.absoluteFilePath();
            if (original.endsWith(QLatin1String(Storage::InkSuffix))) {
                // ink: strokes from both copies
                QFile a(orig), b(copy);
                QJsonArray mine, theirs;
                if (a.open(QIODevice::ReadOnly))
                    mine = SyncMerge::parseInk(a.readAll());
                if (!b.open(QIODevice::ReadOnly))
                    continue;
                theirs = SyncMerge::parseInk(b.readAll());
                b.close();
                const SyncMerge::Result r = SyncMerge::unionMerge({}, mine, {}, theirs);
                QSaveFile out(orig);
                if (!out.open(QIODevice::WriteOnly))
                    continue;
                out.write(SyncMerge::inkBytes(r.ink));
                if (out.commit() && QFile::remove(copy))
                    ++handled;
            } else if (original.endsWith(QLatin1String(Storage::PageSuffix))) {
                bool ok = false;
                const QJsonObject page = Storage::readJson(copy, &ok);
                if (!ok)
                    continue; // still arriving
                const QString id = page.value(u"id"_s).toString();
                if (id.isEmpty())
                    continue;
                if (!QFile::exists(orig) && pathForId(id).isEmpty()) {
                    // the page itself is gone (deleted or renamed away on this side): the copy becomes the page
                    if (QFile::rename(copy, orig))
                        ++handled;
                    continue;
                }
                if (!PageHistory::storeConflict(copy, Storage::notebookRootFor(copy), page, label).isEmpty() && QFile::remove(copy)) {
                    pages << page.value(u"title"_s).toString();
                    ++handled;
                }
            } else if (original == QLatin1String(Storage::NotebookFile) || original == QLatin1String(Storage::SectionFile)
                       || original == QLatin1String(Storage::GroupFile) || original == QLatin1String(Storage::LibraryFile)) {
                bool okA = false, okB = false;
                const QJsonObject mine = Storage::readJson(orig, &okA);
                const QJsonObject theirs = Storage::readJson(copy, &okB);
                if (!okB)
                    continue;
                const bool written = okA ? Storage::writeJson(orig, SyncMerge::mergeMeta(mine, theirs)) : QFile::rename(copy, orig);
                if (written && (!QFile::exists(copy) || QFile::remove(copy)))
                    ++handled;
            }
        }
        if (depth > 8)
            return;
        for (const QString &sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (!sub.startsWith(u'.') && sub != u"_assets"_s && sub != u"_trash"_s)
                visit(dir.filePath(sub), depth + 1);
    };
    if (QDir(m_rootPath).exists())
        visit(m_rootPath, 0);
    if (!pages.isEmpty())
        Q_EMIT conflictsFound(pages);
    return handled;
}

void Library::scanConflicts()
{
    QVariantList list;
    const QDir root(m_rootPath);
    for (const auto &nb : m_root->children) {
        const QDir hist(nb->path + u"/.history"_s);
        for (const QString &id : hist.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QDir d(hist.filePath(id));
            for (const QString &f : d.entryList({u"*"_s + QLatin1String(PageHistory::ConflictMark) + u"*.json"_s}, QDir::Files, QDir::Name)) {
                const QJsonObject v = Storage::readJson(d.filePath(f));
                list << QVariantMap{
                    {u"pageId"_s, id},
                    {u"path"_s, pathForId(id)},
                    {u"version"_s, d.filePath(f)},
                    {u"title"_s, v.value(u"page"_s).toObject().value(u"title"_s).toString()},
                    {u"label"_s, v.value(u"conflict"_s).toObject().value(u"label"_s).toString()},
                };
            }
        }
    }
    if (list != m_conflicts) {
        m_conflicts = list;
        Q_EMIT conflictsChanged();
    }
}

bool Library::copyLibraryTo(const QString &target)
{
    const QString to = QDir::cleanPath(QDir(target).absolutePath());
    if (to == m_rootPath || to.startsWith(m_rootPath + u'/') || m_root->children.empty())
        return false;
    {
        // anything with notebooks already there stays untouched
        Library probe;
        probe.setWatching(false);
        probe.setRootPath(to);
        if (probe.rowCount() > 0)
            return false;
    }
    const std::function<bool(const QString &, const QString &)> copyDir = [&](const QString &from, const QString &dest) {
        if (!QDir().mkpath(dest))
            return false;
        const QDir d(from);
        bool ok = true;
        for (const QFileInfo &fi : d.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden)) {
            const QString out = dest + u'/' + fi.fileName();
            if (fi.isDir())
                ok &= copyDir(fi.absoluteFilePath(), out);
            else if (!QFile::exists(out))
                ok &= QFile::copy(fi.absoluteFilePath(), out);
        }
        return ok;
    };
    return copyDir(m_rootPath, to);
}

QVariantMap Library::conflictFor(const QString &pageId) const
{
    for (const QVariant &v : m_conflicts)
        if (v.toMap().value(u"pageId"_s).toString() == pageId)
            return v.toMap();
    return {};
}

bool Library::resolveConflict(const QString &versionFile)
{
    const QFileInfo fi(versionFile);
    const QString name = fi.fileName();
    if (!name.contains(QLatin1String(PageHistory::ConflictMark)) || !fi.absolutePath().contains(u"/.history/"_s))
        return false;
    // stays in history as an ordinary version
    QString plain = name;
    plain.replace(QLatin1String(PageHistory::ConflictMark), u"_synced-"_s);
    const bool ok = QFile::rename(versionFile, fi.absoluteDir().filePath(plain));
    scanConflicts();
    return ok;
}

static bool isNotebookIcon(const QString &name)
{
    static const QStringList icons{u"folder-notes"_s, u"notebook-classic"_s, u"notebook-spiral"_s, u"group-book"_s,
                                   u"group-briefcase"_s, u"group-home"_s, u"group-school"_s, u"group-idea"_s};
    return icons.contains(name);
}

std::unique_ptr<Library::Node> Library::loadNotebook(const QString &dir) const
{
    bool ok = false;
    const QJsonObject json = Storage::readJson(dir + u'/' + QLatin1String(Storage::NotebookFile), &ok);
    if (!ok)
        return {};
    auto nb = std::make_unique<Node>();
    nb->kind = Notebook;
    nb->path = QDir::cleanPath(dir);
    nb->id = json.value(u"id"_s).toString();
    nb->name = json.value(u"name"_s).toString(QFileInfo(dir).fileName());
    nb->coverOnly = json.value(u"coverOnly"_s).toBool(true);
    nb->color = json.value(u"color"_s).toString();
    const auto icon = json.value(u"icon"_s).toString();
    if (isNotebookIcon(icon))
        nb->icon = icon;

    loadContainerChildren(nb.get(), json);
    return nb;
}

void Library::loadContainerChildren(Node *container, const QJsonObject &json) const
{
    const QDir d(container->path);
    std::vector<std::unique_ptr<Node>> items;
    for (const QString &entry : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (isHidden(entry))
            continue;
        if (auto s = loadSection(d.filePath(entry)))
            items.push_back(std::move(s));
        else if (auto g = loadGroup(d.filePath(entry)))
            items.push_back(std::move(g));
    }
    sortByOrder(items, json.value(u"sections"_s).toArray(), [](const Node &n) { return n.name.toLower(); });
    for (auto &s : items) {
        s->parent = container;
        container->children.push_back(std::move(s));
    }
}

std::unique_ptr<Library::Node> Library::loadGroup(const QString &dir) const
{
    bool ok = false;
    const QJsonObject json = Storage::readJson(dir + u'/' + QLatin1String(Storage::GroupFile), &ok);
    if (!ok)
        return {};
    auto g = std::make_unique<Node>();
    g->kind = Group;
    g->path = QDir::cleanPath(dir);
    g->id = json.value(u"id"_s).toString();
    g->name = json.value(u"name"_s).toString(QFileInfo(dir).fileName());
    g->color = json.value(u"color"_s).toString();
    g->icon = json.value(u"icon"_s).toString();
    loadContainerChildren(g.get(), json);
    return g;
}

QString Library::metaFile(const Node *n)
{
    const char *f = n->kind == Notebook ? Storage::NotebookFile : n->kind == Group ? Storage::GroupFile : Storage::SectionFile;
    return n->path + u'/' + QLatin1String(f);
}

// The notebook or group that holds sections at `n`'s level.
Library::Node *Library::containerOf(Node *n)
{
    if (n && (n->kind == Notebook || n->kind == Group))
        return n;
    while (n && n->kind != Section)
        n = n->parent;
    return n ? n->parent : nullptr;
}

std::unique_ptr<Library::Node> Library::loadSection(const QString &dir) const
{
    bool ok = false;
    const QJsonObject json = Storage::readJson(dir + u'/' + QLatin1String(Storage::SectionFile), &ok);
    if (!ok)
        return {};
    auto sec = std::make_unique<Node>();
    sec->kind = Section;
    sec->path = QDir::cleanPath(dir);
    sec->id = json.value(u"id"_s).toString();
    sec->name = json.value(u"name"_s).toString(QFileInfo(dir).fileName());
    sec->color = json.value(u"color"_s).toString();
    sec->templateId = json.value(u"template"_s).toString();
    sec->sortMode = json.value(u"sort"_s).toString();
    if (!sortModes().contains(sec->sortMode))
        sec->sortMode.clear();

    const QDir d(dir);
    std::vector<std::unique_ptr<Node>> pages;
    for (const QString &entry : d.entryList({u"*"_s + QLatin1String(Storage::PageSuffix)}, QDir::Files, QDir::Name)) {
        bool pok = false;
        const QJsonObject pj = Storage::readJson(d.filePath(entry), &pok);
        if (!pok)
            continue;
        auto p = std::make_unique<Node>();
        p->kind = Page;
        p->path = QDir::cleanPath(d.filePath(entry));
        p->id = pj.value(u"id"_s).toString();
        p->name = pj.value(u"title"_s).toString();
        if (p->name.isEmpty())
            p->name = kUntitledPage;
        p->parentPageId = pj.value(u"parent"_s).toString();
        p->created = pj.value(u"created"_s).toString();
        p->daily = pj.value(u"daily"_s).toString();
        p->modified = pj.value(u"modified"_s).toString();
        pages.push_back(std::move(p));
    }
    sortByOrder(pages, json.value(u"pages"_s).toArray(), [](const Node &n) { return n.created; });

    // Nest subpages under a parent that appears earlier in the order (this also rules out cycles).
    QHash<QString, Node *> placed;
    for (auto &p : pages) {
        Node *raw = p.get();
        Node *target = sec.get();
        if (!raw->parentPageId.isEmpty())
            if (Node *pp = placed.value(raw->parentPageId))
                target = pp;
        raw->parent = target;
        target->children.push_back(std::move(p));
        if (!raw->id.isEmpty())
            placed.insert(raw->id, raw);
    }
    if (!sec->sortMode.isEmpty())
        sortTree(sec.get(), sortLess(sec->sortMode));
    return sec;
}

// ---- creation ----
bool Library::appendToOrder(const QString &jsonPath, const QString &key, const QString &id)
{
    QJsonObject obj = Storage::readJson(jsonPath);
    QJsonArray arr = obj.value(key).toArray();
    arr.append(id);
    obj.insert(key, arr);
    QString err;
    if (!Storage::writeJson(jsonPath, obj, &err)) {
        Q_EMIT errorOccurred(err);
        return false;
    }
    return true;
}

QModelIndex Library::createNotebook(const QString &name)
{
    QDir root(m_rootPath);
    if (!root.mkpath(u"."_s)) {
        Q_EMIT errorOccurred(u"Cannot create %1"_s.arg(m_rootPath));
        return {};
    }
    const QString display = name.trimmed().isEmpty() ? u"Notebook"_s : name.trimmed();
    const QString dirName = Storage::uniqueName(root, Storage::sanitize(display, u"Notebook"_s));
    if (!root.mkdir(dirName))
        return {};
    auto nb = std::make_unique<Node>();
    nb->kind = Notebook;
    nb->coverOnly = true;
    nb->id = Ulid::generate();
    nb->name = display;
    nb->path = QDir::cleanPath(root.filePath(dirName));
    const QJsonObject json{{u"format"_s, QLatin1String(Storage::NotebookFormat)},
                           {u"id"_s, nb->id},
                           {u"name"_s, display},
                           {u"color"_s, QString()},
                           {u"created"_s, Storage::nowIso()},
                           {u"sections"_s, QJsonArray()}};
    QString err;
    if (!Storage::writeJson(nb->path + u'/' + QLatin1String(Storage::NotebookFile), json, &err)) {
        Q_EMIT errorOccurred(err);
        return {};
    }
    // a new notebook goes at the end of the order
    auto &kids = m_root->children;
    const int row = int(kids.size());
    beginInsertRows({}, row, row);
    nb->parent = m_root.get();
    Node *raw = nb.get();
    kids.insert(kids.begin() + row, std::move(nb));
    endInsertRows();
    writeOrder(m_root.get());
    return indexOf(raw);
}

QModelIndex Library::createGroup(const QModelIndex &inContainer, const QString &name)
{
    Node *c = containerOf(nodeAt(inContainer));
    if (!c || c->path.isEmpty())
        return {};
    QDir dir(c->path);
    const QString display = name.trimmed().isEmpty() ? u"New Group"_s : name.trimmed();
    const QString dirName = Storage::uniqueName(dir, Storage::sanitize(display, u"Group"_s));
    if (!dir.mkdir(dirName))
        return {};
    auto g = std::make_unique<Node>();
    g->kind = Group;
    g->id = Ulid::generate();
    g->name = display;
    g->path = QDir::cleanPath(dir.filePath(dirName));
    const QJsonObject json{{u"format"_s, QLatin1String(Storage::GroupFormat)},
                           {u"id"_s, g->id},
                           {u"name"_s, display},
                           {u"color"_s, QString()},
                           {u"created"_s, Storage::nowIso()},
                           {u"sections"_s, QJsonArray()}};
    QString err;
    if (!Storage::writeJson(metaFile(g.get()), json, &err)) {
        Q_EMIT errorOccurred(err);
        return {};
    }
    appendToOrder(metaFile(c), u"sections"_s, g->id);
    const int row = int(c->children.size());
    beginInsertRows(indexOf(c), row, row);
    g->parent = c;
    Node *raw = g.get();
    c->children.push_back(std::move(g));
    endInsertRows();
    return indexOf(raw);
}

QModelIndex Library::createSection(const QModelIndex &inContainer, const QString &name)
{
    Node *nb = containerOf(nodeAt(inContainer));
    if (!nb || nb->path.isEmpty())
        return {};
    QDir dir(nb->path);
    const QString display = name.trimmed().isEmpty() ? u"New Section"_s : name.trimmed();
    const QString dirName = Storage::uniqueName(dir, Storage::sanitize(display, u"Section"_s));
    if (!dir.mkdir(dirName))
        return {};
    auto sec = std::make_unique<Node>();
    sec->kind = Section;
    sec->id = Ulid::generate();
    sec->name = display;
    sec->path = QDir::cleanPath(dir.filePath(dirName));
    sec->color = kSectionColors.at(int(nb->children.size()) % kSectionColors.size());
    const QJsonObject json{{u"format"_s, QLatin1String(Storage::SectionFormat)},
                           {u"id"_s, sec->id},
                           {u"name"_s, display},
                           {u"color"_s, sec->color},
                           {u"created"_s, Storage::nowIso()},
                           {u"pages"_s, QJsonArray()}};
    QString err;
    if (!Storage::writeJson(sec->path + u'/' + QLatin1String(Storage::SectionFile), json, &err)) {
        Q_EMIT errorOccurred(err);
        return {};
    }
    appendToOrder(metaFile(nb), u"sections"_s, sec->id);
    const int row = int(nb->children.size());
    beginInsertRows(indexOf(nb), row, row);
    sec->parent = nb;
    Node *raw = sec.get();
    nb->children.push_back(std::move(sec));
    endInsertRows();
    return indexOf(raw);
}

QModelIndex Library::createPage(const QModelIndex &parent, const QString &title)
{
    // a section can have a default template for its new pages
    if (Node *sec = ancestor(nodeAt(parent), Section); sec && !sec->templateId.isEmpty() && !templateJson(sec->templateId).isEmpty())
        return createFromTemplate(parent, sec->templateId, title, QDate::currentDate(), {});
    return createPageWith(parent, title, QJsonArray(), {});
}

QModelIndex Library::createPage(const QModelIndex &parent, const QString &title, const QJsonArray &objects)
{
    return createPageWith(parent, title, objects, {});
}

QModelIndex Library::createPageWith(const QModelIndex &parent, const QString &title, const QJsonArray &objects, const QJsonObject &extra)
{
    Node *p = nodeAt(parent);
    if (!p)
        return {};
    Node *sec = ancestor(p, Section);
    if (!sec)
        return {};
    Node *treeParent = p->kind == Page ? p : sec;

    auto page = std::make_unique<Node>();
    page->kind = Page;
    page->id = Ulid::generate();
    page->name = title.trimmed().isEmpty() ? kUntitledPage : title.trimmed();
    page->path = QDir::cleanPath(sec->path + u'/' + Storage::pageFileName(page->name, page->id));
    page->parentPageId = p->kind == Page ? p->id : QString();
    page->created = Storage::nowIso();
    page->daily = extra.value(u"daily"_s).toString();
    page->modified = page->created;
    QJsonObject json{{u"format"_s, QLatin1String(Storage::PageFormat)},
                           {u"id"_s, page->id},
                           {u"title"_s, title.trimmed()},
                           {u"created"_s, page->created},
                           {u"modified"_s, page->created},
                           {u"parent"_s, page->parentPageId.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(page->parentPageId)},
                           {u"objects"_s, objects}};
    for (auto it = extra.begin(); it != extra.end(); ++it)
        json.insert(it.key(), it.value());
    QString err;
    if (!Storage::writeJson(page->path, json, &err)) {
        Q_EMIT errorOccurred(err);
        return {};
    }
    appendToOrder(sec->path + u'/' + QLatin1String(Storage::SectionFile), u"pages"_s, page->id);
    const int row = int(treeParent->children.size());
    beginInsertRows(indexOf(treeParent), row, row);
    page->parent = treeParent;
    Node *raw = page.get();
    treeParent->children.push_back(std::move(page));
    endInsertRows();
    resort(sec);
    return indexOf(raw);
}

namespace {
constexpr auto StarterNotebook = "My Notebook";
constexpr auto StarterSection = "Quick Notes";
constexpr auto StarterWelcome = "**Welcome to Dormer.**";
}

bool Library::isUntouchedStarter(const QString &rootPath)
{
    // exactly what ensureStarterContent() writes, unchanged: one notebook, one section, the Welcome page
    const QDir root(rootPath);
    QStringList files;
    QDirIterator it(rootPath, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext())
        files << root.relativeFilePath(it.next());
    files.removeAll(QLatin1String(Storage::LibraryFile));
    const QString nb = QLatin1String(StarterNotebook), sec = nb + u'/' + QLatin1String(StarterSection);
    if (files.size() != 3 || !files.contains(nb + u'/' + QLatin1String(Storage::NotebookFile))
        || !files.contains(sec + u'/' + QLatin1String(Storage::SectionFile)))
        return false;
    QString page;
    for (const QString &f : std::as_const(files))
        if (f.startsWith(sec + u"/Welcome~"_s) && f.endsWith(QLatin1String(Storage::PageSuffix)))
            page = f;
    if (page.isEmpty())
        return false;
    const QJsonArray objects = Storage::readJson(root.filePath(page)).value(u"objects"_s).toArray();
    return objects.size() == 1
        && objects.first().toObject().value(u"md"_s).toString().startsWith(QLatin1String(StarterWelcome));
}

bool Library::ensureStarterContent()
{
    if (!m_root->children.empty())
        return false;
    const QModelIndex nb = createNotebook(QLatin1String(StarterNotebook));
    const QModelIndex sec = createSection(nb, QLatin1String(StarterSection));
    const QJsonArray objects{QJsonObject{
        {u"id"_s, Ulid::generate()},
        {u"type"_s, u"text"_s},
        {u"x"_s, 48},
        {u"y"_s, 140},
        {u"w"_s, 440},
        {u"z"_s, 1},
        {u"md"_s, QString(QLatin1String(StarterWelcome) + u"\n\nClick anywhere on a page to start typing. Drag a box by the bar on top to move it, "
                  u"or by its right edge to make it wider.\n\nThere is no save button: everything is saved as you go."_s)}}};
    return createPage(sec, u"Welcome"_s, objects).isValid();
}

// ---- lookup ----
Library::Node *Library::findByPath(Node *from, const QString &path) const
{
    if (from != m_root.get() && from->path == path)
        return from;
    for (auto &c : from->children)
        if (Node *n = findByPath(c.get(), path))
            return n;
    return nullptr;
}

Library::Node *Library::ancestor(Node *n, Kind kind)
{
    while (n && n->kind != kind)
        n = n->parent;
    // the invisible root has kind Notebook but no path
    return (n && !n->path.isEmpty()) ? n : nullptr;
}

QModelIndex Library::indexForPath(const QString &path) const
{
    if (path.isEmpty())
        return {};
    return indexOf(findByPath(m_root.get(), QDir::cleanPath(path)));
}

QString Library::pathForId(const QString &id) const
{
    if (id.isEmpty())
        return {};
    std::function<Node *(Node *)> find = [&](Node *n) -> Node * {
        if (n != m_root.get() && n->id == id)
            return n;
        for (auto &c : n->children)
            if (Node *f = find(c.get()))
                return f;
        return nullptr;
    };
    const Node *n = find(m_root.get());
    return n ? n->path : QString();
}

QString Library::whereOf(const Node *n)
{
    // notebook › group › section of a page (or the containers above a section/group)
    QStringList parts;
    for (const Node *p = n->parent; p && !p->path.isEmpty(); p = p->parent)
        if (p->kind != Page)
            parts.prepend(p->name);
    return parts.join(u"  ›  "_s);
}

QVariantMap Library::describeId(const QString &id) const
{
    if (id.isEmpty())
        return {};
    std::function<const Node *(const Node *)> find = [&](const Node *n) -> const Node * {
        if (n != m_root.get() && n->id.compare(id, Qt::CaseInsensitive) == 0)
            return n;
        for (const auto &c : n->children)
            if (const Node *f = find(c.get()))
                return f;
        return nullptr;
    };
    const Node *n = find(m_root.get());
    if (!n)
        return {};
    static const char *names[] = {"notebook", "section", "page", "group"};
    return {{u"id"_s, n->id}, {u"kind"_s, QString::fromLatin1(names[n->kind])}, {u"name"_s, n->name},
            {u"path"_s, n->path}, {u"where"_s, whereOf(n)}};
}

QVariantList Library::pageList() const
{
    QVariantList out;
    std::function<void(const Node *, int)> walk = [&](const Node *n, int depth) {
        for (const auto &c : n->children) {
            if (c->kind == Page)
                out.append(QVariantMap{{u"id"_s, c->id}, {u"title"_s, c->name}, {u"path"_s, c->path},
                                       {u"where"_s, whereOf(c.get())}, {u"depth"_s, depth}});
            walk(c.get(), c->kind == Page ? depth + 1 : 0);
        }
    };
    walk(m_root.get(), 0);
    return out;
}

QVariantList Library::recentPages(int days) const
{
    // file times, not the page's "modified" key: ink edits only touch the .ink.jsonl file
    const qint64 cutoff = days > 0 ? QDateTime::currentMSecsSinceEpoch() - qint64(days) * 24 * 3600 * 1000 : 0;
    struct Hit {
        const Node *node;
        qint64 modified;
    };
    QList<Hit> hits;
    std::function<void(const Node *)> walk = [&](const Node *n) {
        for (const auto &c : n->children) {
            if (c->kind == Page) {
                qint64 t = QFileInfo(c->path).lastModified().toMSecsSinceEpoch();
                const QFileInfo ink(Storage::inkPathFor(c->path));
                if (ink.exists())
                    t = std::max(t, ink.lastModified().toMSecsSinceEpoch());
                if (t >= cutoff)
                    hits.append({c.get(), t});
            }
            walk(c.get());
        }
    };
    if (m_root)
        walk(m_root.get());
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.modified > b.modified; });
    QVariantList out;
    for (const Hit &h : std::as_const(hits)) {
        const Node *nb = ancestor(const_cast<Node *>(h.node), Notebook), *sec = ancestor(const_cast<Node *>(h.node), Section);
        out.append(QVariantMap{{u"path"_s, h.node->path}, {u"id"_s, h.node->id}, {u"title"_s, h.node->name},
                               {u"notebook"_s, nb ? nb->name : QString()}, {u"section"_s, sec ? sec->name : QString()},
                               {u"where"_s, whereOf(h.node)}, {u"modified"_s, h.modified}});
    }
    return out;
}

QModelIndex Library::notebookOf(const QModelIndex &index) const
{
    return indexOf(ancestor(nodeAt(index), Notebook));
}

QModelIndex Library::sectionOf(const QModelIndex &index) const
{
    return indexOf(ancestor(nodeAt(index), Section));
}

QModelIndex Library::firstPage(const QModelIndex &index) const
{
    std::function<Node *(Node *)> dfs = [&](Node *n) -> Node * {
        if (n->kind == Page)
            return n;
        for (auto &c : n->children)
            if (Node *f = dfs(c.get()))
                return f;
        return nullptr;
    };
    Node *start = index.isValid() ? nodeAt(index) : m_root.get();
    return start ? indexOf(dfs(start)) : QModelIndex();
}

QModelIndex Library::firstIndex() const
{
    return index(0, 0);
}

int Library::kindAt(const QModelIndex &index) const
{
    const Node *n = nodeAt(index);
    return n ? int(n->kind) : -1;
}

QString Library::pathAt(const QModelIndex &index) const
{
    const Node *n = nodeAt(index);
    return n ? n->path : QString();
}

QString Library::nameAt(const QModelIndex &index) const
{
    const Node *n = nodeAt(index);
    return n ? n->name : QString();
}

QString Library::idAt(const QModelIndex &index) const
{
    const Node *n = nodeAt(index);
    return n ? n->id : QString();
}

static bool removeFromOrder(const QString &jsonPath, const QString &key, const QStringList &ids)
{
    QJsonObject obj = Storage::readJson(jsonPath);
    QJsonArray arr = obj.value(key).toArray();
    QJsonArray kept;
    for (const QJsonValue &v : arr)
        if (!ids.contains(v.toString()))
            kept.append(v);
    obj.insert(key, kept);
    return Storage::writeJson(jsonPath, obj);
}

bool Library::setNotebookColor(const QModelIndex &index, const QString &color)
{
    const Node *n = index.model() == this ? nodeAt(index) : nullptr;
    return n && n->kind == Notebook && setNodeColor(index, color);
}

QString Library::colorAt(const QModelIndex &index) const
{
    const Node *n = index.model() == this ? nodeAt(index) : nullptr;
    return n ? n->color : QString();
}

QStringList Library::sectionPalette() const
{
    return kSectionColors;
}

QString Library::defaultSectionColor(const QModelIndex &index) const
{
    const Node *n = index.model() == this ? nodeAt(index) : nullptr;
    if (!n || n->kind != Section || !n->parent)
        return {};
    int row = 0;
    for (const auto &c : n->parent->children) {
        if (c.get() == n)
            break;
        ++row;
    }
    return kSectionColors.at(row % kSectionColors.size());
}

bool Library::setNodeColor(const QModelIndex &index, const QString &wanted)
{
    return writeAppearance(index, wanted, nullptr);
}

bool Library::setNotebookAppearance(const QModelIndex &index, const QString &color, const QString &icon, bool coverOnly)
{
    return isNotebookIcon(icon) && writeAppearance(index, color, &icon, coverOnly);
}

bool Library::writeAppearance(const QModelIndex &index, const QString &wanted, const QString *icon, bool coverOnly)
{
    static const QRegularExpression rgb(u"^#[0-9a-fA-F]{6}$"_s);
    if (index.model() != this || (!wanted.isEmpty() && (wanted.size() != 7 || !rgb.match(wanted).hasMatch())))
        return false;
    Node *book = nodeAt(index);
    if (!book || (book->kind != Notebook && book->kind != Section && book->kind != Group))
        return false;
    if (icon && book->kind != Notebook)
        return false;
    const QString color = book->kind == Section && wanted.isEmpty() ? defaultSectionColor(index) : wanted;
    const QString file = metaFile(book);
    bool ok = false;
    auto json = Storage::readJson(file, &ok);
    if (!ok || json.value(u"id"_s).toString() != book->id) {
        Q_EMIT errorOccurred(u"Cannot update %1: %2"_s.arg(book->kind == Section ? u"section"_s : book->kind == Group ? u"section group"_s : u"notebook"_s, file));
        return false;
    }
    json.insert(u"color"_s, color);
    if (icon) {
        if (coverOnly)
            json.remove(u"coverOnly"_s);
        else
            json.insert(u"coverOnly"_s, false);
        if (*icon == u"folder-notes")
            json.remove(u"icon"_s);
        else
            json.insert(u"icon"_s, *icon);
    }
    QString error;
    if (!Storage::writeJson(file, json, &error)) {
        Q_EMIT errorOccurred(error);
        return false;
    }
    book->color = color;
    if (icon) {
        book->icon = *icon;
        book->coverOnly = coverOnly;
        Q_EMIT dataChanged(index, index, {ColorRole, IconNameRole, CoverOnlyRole});
    } else {
        Q_EMIT dataChanged(index, index, {ColorRole});
    }
    return true;
}

QString Library::groupIconAt(const QModelIndex &index) const
{
    const Node *n = index.model() == this ? nodeAt(index) : nullptr;
    return n && n->kind == Group ? n->icon : QString();
}

bool Library::setGroupIcon(const QModelIndex &index, const QString &icon)
{
    static const QRegularExpression valid(u"^[a-z0-9-]{0,64}$"_s);
    if (index.model() != this || !valid.match(icon).hasMatch())
        return false;
    Node *g = nodeAt(index);
    if (!g || g->kind != Group)
        return false;
    const QString file = metaFile(g);
    bool ok = false;
    auto json = Storage::readJson(file, &ok);
    if (!ok || json.value(u"id"_s).toString() != g->id) {
        Q_EMIT errorOccurred(u"Cannot update section group: %1"_s.arg(file));
        return false;
    }
    if (icon.isEmpty())
        json.remove(u"icon"_s);
    else
        json.insert(u"icon"_s, icon);
    QString error;
    if (!Storage::writeJson(file, json, &error)) {
        Q_EMIT errorOccurred(error);
        return false;
    }
    g->icon = icon;
    Q_EMIT dataChanged(index, index, {IconNameRole});
    return true;
}

QString Library::renameNode(const QModelIndex &index, const QString &name)
{
    Node *n = nodeAt(index);
    const QString display = name.trimmed();
    if (!n || display.isEmpty())
        return n ? n->path : QString();
    QString newPath = n->path;
    if (n->kind == Page) {
        QJsonObject obj = Storage::readJson(n->path);
        obj.insert(u"title"_s, display);
        obj.insert(u"modified"_s, Storage::nowIso());
        const QString wanted = QFileInfo(n->path).absolutePath() + u'/' + Storage::pageFileName(display, n->id);
        if (wanted != n->path && !QFile::exists(wanted)) {
            if (!Storage::writeJson(n->path, obj) || !Storage::movePageFiles(n->path, wanted))
                return n->path;
            newPath = wanted;
        } else if (!Storage::writeJson(n->path, obj)) {
            return n->path;
        }
    } else {
        const QString file = metaFile(n);
        QJsonObject obj = Storage::readJson(file);
        obj.insert(u"name"_s, display);
        if (!Storage::writeJson(file, obj))
            return n->path;
        QDir parentDir = QFileInfo(n->path).dir();
        const QString base = Storage::sanitize(display, n->kind == Notebook ? u"Notebook"_s : n->kind == Group ? u"Group"_s : u"Section"_s);
        if (base != QFileInfo(n->path).fileName()) {
            const QString target = parentDir.filePath(Storage::uniqueName(parentDir, base));
            if (QDir().rename(n->path, target))
                newPath = QDir::cleanPath(target);
        }
    }
    reload();
    return newPath;
}

bool Library::removeNode(const QModelIndex &index)
{
    Node *n = nodeAt(index);
    if (!n)
        return false;
    Node *nb = ancestor(n, Notebook);
    const QString trashParent = n->kind == Notebook ? m_rootPath : (nb ? nb->path : QString());
    if (trashParent.isEmpty())
        return false;
    QDir trash(trashParent + u"/_trash"_s);
    trash.mkpath(u"."_s);

    bool ok = true;
    if (n->kind == Page) {
        QStringList ids;
        const QString fromSection = QDir(nb->path).relativeFilePath(ancestor(n, Section)->path); // "Group/Section" for grouped sections
        const QString at = Storage::nowIso();
        std::function<void(Node *)> collect = [&](Node *p) {
            ids << p->id;
            QJsonObject obj = Storage::readJson(p->path);
            obj.insert(u"trash"_s, QJsonObject{{u"from"_s, fromSection}, {u"at"_s, at}});
            Storage::writeJson(p->path, obj);
            const QFileInfo fi(p->path);
            const QString stem = fi.fileName().chopped(int(qstrlen(Storage::PageSuffix)));
            ok &= Storage::movePageFiles(p->path, trash.filePath(Storage::uniqueName(trash, stem, QLatin1String(Storage::PageSuffix))));
            for (auto &c : p->children)
                collect(c.get());
        };
        collect(n);
        if (Node *sec = ancestor(n, Section))
            removeFromOrder(sec->path + u'/' + QLatin1String(Storage::SectionFile), u"pages"_s, ids);
    } else {
        const QString id = n->id;
        const QString meta_ = metaFile(n);
        Node *container = n->parent;
        QJsonObject meta = Storage::readJson(meta_);
        meta.insert(u"trash"_s, QJsonObject{{u"at"_s, Storage::nowIso()}});
        Storage::writeJson(meta_, meta);
        ok = QDir().rename(n->path, trash.filePath(Storage::uniqueName(trash, QFileInfo(n->path).fileName())));
        if (ok && n->kind != Notebook && container)
            removeFromOrder(metaFile(container), u"sections"_s, {id});
    }
    reload();
    if (!ok)
        Q_EMIT errorOccurred(u"Some files could not be moved to the trash"_s);
    return ok;
}

// ---- structure ----
std::unique_ptr<Library::Node> Library::detach(Node *n)
{
    auto &kids = n->parent->children;
    for (auto it = kids.begin(); it != kids.end(); ++it) {
        if (it->get() == n) {
            auto owned = std::move(*it);
            kids.erase(it);
            return owned;
        }
    }
    return {};
}

bool Library::writeOrder(Node *n)
{
    if (!n)
        return false;
    if (n == m_root.get()) {
        QJsonArray ids;
        for (auto &c : n->children)
            ids.append(c->id);
        const QString file = m_rootPath + u'/' + QLatin1String(Storage::LibraryFile);
        QJsonObject obj = Storage::readJson(file);
        // closed notebooks keep their place in the list (they come back where they were)
        const QJsonArray old = obj.value(u"notebooks"_s).toArray();
        QStringList order;
        for (const QJsonValue &v : std::as_const(ids))
            order << v.toString();
        for (qsizetype i = 0; i < old.size(); ++i) {
            const QString id = old.at(i).toString();
            if (!m_closed.contains(id) || order.contains(id))
                continue;
            // right after whichever notebook came before it
            qsizetype at = 0;
            for (qsizetype j = i - 1; j >= 0; --j) {
                const qsizetype k = order.indexOf(old.at(j).toString());
                if (k >= 0) {
                    at = k + 1;
                    break;
                }
            }
            order.insert(at, id);
        }
        ids = QJsonArray::fromStringList(order);
        obj.insert(u"format"_s, u"dormer-library/1"_s);
        obj.insert(u"notebooks"_s, ids);
        return Storage::writeJson(file, obj);
    }
    if (n->kind == Notebook || n->kind == Group) {
        QJsonArray ids;
        for (auto &c : n->children)
            ids.append(c->id);
        const QString file = metaFile(n);
        QJsonObject obj = Storage::readJson(file);
        obj.insert(u"sections"_s, ids);
        return Storage::writeJson(file, obj);
    }
    Node *sec = ancestor(n, Section);
    if (!sec)
        return false;
    QJsonArray ids;
    std::function<void(Node *)> dfs = [&](Node *p) {
        for (auto &c : p->children) {
            ids.append(c->id);
            dfs(c.get());
        }
    };
    dfs(sec);
    const QString file = sec->path + u'/' + QLatin1String(Storage::SectionFile);
    QJsonObject obj = Storage::readJson(file);
    obj.insert(u"pages"_s, ids);
    return Storage::writeJson(file, obj);
}

bool Library::setPageParent(Node *page, const QString &parentId)
{
    QJsonObject obj = Storage::readJson(page->path);
    obj.insert(u"parent"_s, parentId.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(parentId));
    page->parentPageId = parentId;
    return Storage::writeJson(page->path, obj);
}

bool Library::moveNode(const QModelIndex &index, int toRow)
{
    Node *n = nodeAt(index);
    // notebooks: reordered in library.json (their parent is the root)
    if (!n || !n->parent)
        return false;
    Node *parent = n->parent;
    toRow = std::clamp(toRow, 0, int(parent->children.size()) - 1);
    if (toRow == n->row())
        return true;
    auto owned = detach(n);
    parent->children.insert(parent->children.begin() + toRow, std::move(owned));
    const bool ok = writeOrder(parent);
    reload();
    return ok;
}

bool Library::placePageBefore(const QString &pagePath, const QString &beforePath)
{
    Node *page = findByPath(m_root.get(), QDir::cleanPath(pagePath));
    if (!page || page->kind != Page)
        return false;
    Node *sec = ancestor(page, Section);
    Node *before = beforePath.isEmpty() ? nullptr : findByPath(m_root.get(), QDir::cleanPath(beforePath));
    if (before == page)
        return true;
    if (before && (before->kind != Page || ancestor(before, Section) != sec))
        return false;
    // can't drop a page inside its own subtree
    for (Node *p = before; p; p = p->parent)
        if (p == page)
            return false;
    auto owned = detach(page);
    Node *newParent = before ? before->parent : sec;
    if (before) {
        const int row = before->row();
        newParent->children.insert(newParent->children.begin() + row, std::move(owned));
    } else {
        newParent->children.push_back(std::move(owned));
    }
    page->parent = newParent;
    bool ok = setPageParent(page, newParent->kind == Page ? newParent->id : QString());
    ok &= writeOrder(sec);
    reload();
    return ok;
}

bool Library::changePageLevel(const QModelIndex &index, int delta)
{
    Node *page = nodeAt(index);
    if (!page || page->kind != Page)
        return false;
    Node *sec = ancestor(page, Section);
    if (delta > 0) {
        const int row = page->row();
        if (row == 0)
            return false; // nothing above to nest under
        Node *newParent = page->parent->children[row - 1].get();
        auto owned = detach(page);
        newParent->children.push_back(std::move(owned));
        page->parent = newParent;
        setPageParent(page, newParent->id);
    } else {
        Node *oldParent = page->parent;
        if (oldParent->kind != Page)
            return false; // already top level
        Node *grand = oldParent->parent;
        const int at = oldParent->row() + 1;
        auto owned = detach(page);
        grand->children.insert(grand->children.begin() + at, std::move(owned));
        page->parent = grand;
        setPageParent(page, grand->kind == Page ? grand->id : QString());
    }
    const bool ok = writeOrder(sec);
    reload();
    return ok;
}

QString Library::movePageToSection(const QModelIndex &pageIndex, const QModelIndex &sectionIndex)
{
    Node *page = nodeAt(pageIndex);
    Node *target = ancestor(nodeAt(sectionIndex), Section);
    if (!page || page->kind != Page || !target)
        return {};
    Node *from = ancestor(page, Section);
    if (from == target)
        return page->path;
    QDir dir(target->path);
    const QString fromRoot = Storage::notebookRootFor(page->path);
    const QString toRoot = Storage::notebookRootFor(dir.filePath(QLatin1String(Storage::SectionFile)));
    QString newTopPath;
    QStringList ids;
    bool ok = true;
    std::function<void(Node *, bool)> moveFiles = [&](Node *p, bool top) {
        ids << p->id;
        const QString stem = QFileInfo(p->path).fileName().chopped(int(qstrlen(Storage::PageSuffix)));
        const QString dest = dir.filePath(Storage::uniqueName(dir, stem, QLatin1String(Storage::PageSuffix)));
        if (top) {
            QJsonObject obj = Storage::readJson(p->path);
            obj.insert(u"parent"_s, QJsonValue(QJsonValue::Null));
            ok &= Storage::writeJson(p->path, obj);
            newTopPath = QDir::cleanPath(dest);
        }
        ok &= Storage::copyPageAssets(p->path, fromRoot, toRoot); // images go along to a new notebook
        ok &= Storage::movePageFiles(p->path, dest);
        for (auto &c : p->children)
            moveFiles(c.get(), false);
    };
    moveFiles(page, true);
    removeFromOrder(from->path + u'/' + QLatin1String(Storage::SectionFile), u"pages"_s, ids);
    for (const QString &id : std::as_const(ids))
        appendToOrder(target->path + u'/' + QLatin1String(Storage::SectionFile), u"pages"_s, id);
    reload();
    if (!ok)
        Q_EMIT errorOccurred(u"Some files could not be moved"_s);
    return newTopPath;
}

// ---- drag and drop ----
namespace {
// Page history lives per notebook (.history/<page id>): take it along when a page changes notebook.
void moveHistory(const QStringList &pageIds, const QString &fromRoot, const QString &toRoot)
{
    if (QDir(fromRoot) == QDir(toRoot))
        return;
    QDir to(toRoot + u"/.history"_s);
    for (const QString &id : pageIds) {
        const QString src = fromRoot + u"/.history/"_s + id;
        if (id.isEmpty() || !QDir(src).exists() || QDir(to.filePath(id)).exists())
            continue;
        to.mkpath(u"."_s);
        QDir().rename(src, to.filePath(id));
    }
}
}

QString Library::movePage(const QString &pagePath, const QString &sectionPath, const QString &beforePath)
{
    Node *page = findByPath(m_root.get(), QDir::cleanPath(pagePath));
    Node *target = findByPath(m_root.get(), QDir::cleanPath(sectionPath));
    if (!page || page->kind != Page || !target || target->kind != Section)
        return {};
    QString path = page->path;
    if (ancestor(page, Section) != target) {
        QStringList ids;
        std::function<void(Node *)> collect = [&](Node *p) {
            ids << p->id;
            for (auto &c : p->children)
                collect(c.get());
        };
        collect(page);
        const QString fromRoot = ancestor(page, Notebook)->path;
        const QString toRoot = ancestor(target, Notebook)->path;
        path = movePageToSection(indexOf(page), indexOf(target));
        if (path.isEmpty())
            return {};
        moveHistory(ids, fromRoot, toRoot);
    }
    if (!beforePath.isEmpty())
        placePageBefore(path, beforePath);
    return path;
}

bool Library::resolveDrop(Node *n, Node *ref, int where, Node **container, int *row) const
{
    if (n && ref && n->kind == Notebook && n != m_root.get()) {
        // notebooks: only reordered among themselves
        if (ref->kind != Notebook || ref == m_root.get() || where == Into)
            return false;
        int r = ref->row() + (where == After ? 1 : 0);
        if (n->row() < r)
            --r;
        *container = m_root.get();
        *row = r;
        return true;
    }
    if (!n || !ref || (n->kind != Section && n->kind != Group))
        return false;
    Node *c = nullptr;
    int r = 0;
    if (where == Into) {
        if (ref->kind != Notebook && ref->kind != Group)
            return false;
        c = ref;
        r = int(c->children.size());
    } else {
        if (ref->kind != Section && ref->kind != Group)
            return false;
        c = ref->parent;
        r = ref->row() + (where == After ? 1 : 0);
    }
    // never into itself or its own subtree
    for (Node *p = c; p; p = p->parent)
        if (p == n)
            return false;
    if (n->parent == c && n->row() < r)
        --r; // it leaves its old slot first
    *container = c;
    *row = r;
    return true;
}

bool Library::canMoveContainerItem(const QString &path, const QString &refPath, int where) const
{
    Node *c = nullptr;
    int r = 0;
    return resolveDrop(findByPath(m_root.get(), QDir::cleanPath(path)), findByPath(m_root.get(), QDir::cleanPath(refPath)), where, &c, &r);
}

QString Library::copyPage(const QString &pagePath, const QString &sectionPath, const QString &beforePath)
{
    Node *page = findByPath(m_root.get(), QDir::cleanPath(pagePath));
    Node *target = findByPath(m_root.get(), QDir::cleanPath(sectionPath));
    if (!page || page->kind != Page || !target || target->kind != Section)
        return {};
    const QString fromRoot = ancestor(page, Notebook)->path;
    const QString toRoot = ancestor(target, Notebook)->path;
    const QString sectionFile = target->path + u'/' + QLatin1String(Storage::SectionFile);
    const QString now = Storage::nowIso();
    QString top;
    const std::function<bool(const Node *, const QString &)> copy = [&](const Node *src, const QString &parentId) {
        bool ok = false;
        QJsonObject json = Storage::readJson(src->path, &ok);
        if (!ok)
            return false;
        const QString id = Ulid::generate();
        json.insert(u"id"_s, id);
        json.insert(u"created"_s, now);
        json.insert(u"modified"_s, now);
        json.insert(u"parent"_s, parentId.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(parentId));
        json.remove(u"daily"_s); // a copy isn't that day's daily note
        const QString title = json.value(u"title"_s).toString().trimmed();
        const QString to = QDir::cleanPath(target->path + u'/' + Storage::pageFileName(title.isEmpty() ? kUntitledPage : title, id));
        QString err;
        if (!Storage::writeJson(to, json, &err)) {
            Q_EMIT errorOccurred(err);
            return false;
        }
        if (fromRoot != toRoot)
            Storage::copyPageAssets(to, fromRoot, toRoot);
        const QString ink = Storage::inkPathFor(src->path);
        if (QFile::exists(ink))
            QFile::copy(ink, Storage::inkPathFor(to));
        appendToOrder(sectionFile, u"pages"_s, id);
        if (top.isEmpty())
            top = to;
        for (const auto &c : src->children)
            if (c->kind == Page && !copy(c.get(), id))
                return false;
        return true;
    };
    const bool ok = copy(page, QString());
    reload();
    if (!ok && top.isEmpty())
        return {};
    if (!beforePath.isEmpty())
        placePageBefore(top, beforePath);
    return top;
}

QVariantMap Library::nodeInfo(const QString &path) const
{
    const Node *n = findByPath(m_root.get(), QDir::cleanPath(path));
    if (!n)
        return {};
    int sections = 0, groups = 0, pages = 0;
    QString created, modified;
    const std::function<void(const Node *)> walk = [&](const Node *p) {
        for (const auto &c : p->children) {
            if (c->kind == Section)
                ++sections;
            else if (c->kind == Group)
                ++groups;
            else if (c->kind == Page) {
                ++pages;
                if (!c->created.isEmpty() && (created.isEmpty() || c->created < created))
                    created = c->created;
                if (c->modified > modified)
                    modified = c->modified;
            }
            walk(c.get());
        }
    };
    walk(n);
    qint64 bytes = 0;
    if (n->kind == Page) {
        created = n->created;
        modified = n->modified;
        bytes = QFileInfo(n->path).size() + QFileInfo(Storage::inkPathFor(n->path)).size();
    } else {
        QDirIterator it(n->path, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            bytes += it.fileInfo().size();
        }
    }
    return {{u"name"_s, n->name}, {u"kind"_s, int(n->kind)}, {u"path"_s, n->path}, {u"sections"_s, sections},
            {u"groups"_s, groups}, {u"pages"_s, pages}, {u"bytes"_s, bytes}, {u"created"_s, created},
            {u"modified"_s, modified}};
}

void Library::setClosedNotebooks(const QStringList &ids)
{
    QStringList clean;
    for (const QString &id : ids)
        if (!id.isEmpty() && !clean.contains(id))
            clean << id;
    if (clean == m_closed)
        return;
    m_closed = clean;
    if (!m_rootPath.isEmpty())
        reload();
    Q_EMIT closedNotebooksChanged();
}

QVariantList Library::closedList() const
{
    QVariantList out;
    if (m_closed.isEmpty())
        return out;
    const QDir root(m_rootPath);
    for (const QString &entry : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (isHidden(entry))
            continue;
        bool ok = false;
        const QJsonObject json = Storage::readJson(root.filePath(entry) + u'/' + QLatin1String(Storage::NotebookFile), &ok);
        const QString id = json.value(u"id"_s).toString();
        if (ok && m_closed.contains(id))
            out << QVariantMap{{u"id"_s, id}, {u"name"_s, json.value(u"name"_s).toString(entry)},
                               {u"path"_s, QDir::cleanPath(root.filePath(entry))}, {u"color"_s, json.value(u"color"_s).toString()}};
    }
    return out;
}

QString Library::moveContainerItem(const QString &path, const QString &refPath, int where)
{
    Node *n = findByPath(m_root.get(), QDir::cleanPath(path));
    Node *ref = findByPath(m_root.get(), QDir::cleanPath(refPath));
    Node *container = nullptr;
    int row = 0;
    if (!resolveDrop(n, ref, where, &container, &row))
        return {};
    Node *oldContainer = n->parent;
    QString newPath = n->path;
    if (container != oldContainer) {
        // the folder moves: into the new notebook/group's folder
        QDir dest(container->path);
        const QString target = QDir::cleanPath(dest.filePath(Storage::uniqueName(dest, QFileInfo(n->path).fileName())));
        const QString fromRoot = ancestor(n, Notebook)->path;
        const QString toRoot = ancestor(container, Notebook)->path;
        if (!QDir().rename(n->path, target)) {
            Q_EMIT errorOccurred(u"Could not move %1"_s.arg(n->name));
            return {};
        }
        newPath = target;
        if (fromRoot != toRoot) {
            // pictures and history come along to the other notebook
            QStringList ids;
            std::function<void(Node *, const QString &)> pages = [&](Node *p, const QString &dir) {
                for (auto &c : p->children) {
                    if (c->kind == Page) {
                        ids << c->id;
                        Storage::copyPageAssets(dir + u'/' + QFileInfo(c->path).fileName(), fromRoot, toRoot);
                        pages(c.get(), dir);
                    } else {
                        pages(c.get(), dir + u'/' + QFileInfo(c->path).fileName());
                    }
                }
            };
            pages(n, target);
            moveHistory(ids, fromRoot, toRoot);
        }
    }
    auto owned = detach(n);
    n->parent = container;
    container->children.insert(container->children.begin() + std::clamp(row, 0, int(container->children.size())), std::move(owned));
    bool ok = writeOrder(container);
    if (oldContainer != container)
        ok &= writeOrder(oldContainer);
    reload();
    if (!ok)
        Q_EMIT errorOccurred(u"Could not save the new order"_s);
    return newPath;
}

// ---- trash ----
QVariantList Library::trashItems() const
{
    QVariantList out;
    auto scan = [&](const QString &trashDir, const QString &notebookName) {
        QDir d(trashDir);
        if (!d.exists())
            return;
        for (const QString &f : d.entryList({u"*"_s + QLatin1String(Storage::PageSuffix)}, QDir::Files, QDir::Time)) {
            const QJsonObject o = Storage::readJson(d.filePath(f));
            out.append(QVariantMap{{u"name"_s, o.value(u"title"_s).toString(f)}, {u"kind"_s, int(Page)},
                                   {u"path"_s, d.filePath(f)}, {u"notebook"_s, notebookName},
                                   {u"trashed"_s, o.value(u"trash"_s).toObject().value(u"at"_s).toString()}});
        }
        for (const QString &sub : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time)) {
            const QString p = d.filePath(sub);
            if (QFile::exists(p + u"/tidy.json"_s)) {
                const QJsonObject t = Storage::readJson(p + u"/tidy.json"_s);
                const int n = int(QDir(p).entryList(QDir::Files).size()) - 1;
                out.append(QVariantMap{{u"name"_s, tr("Unused pictures and files (%n)", nullptr, n)}, {u"kind"_s, int(Files)},
                                       {u"path"_s, p}, {u"notebook"_s, notebookName}, {u"trashed"_s, t.value(u"at"_s).toString()}});
                continue;
            }
            const bool isSection = QFile::exists(p + u'/' + QLatin1String(Storage::SectionFile));
            const bool isGroup = QFile::exists(p + u'/' + QLatin1String(Storage::GroupFile));
            const QJsonObject o = Storage::readJson(p + u'/' + QLatin1String(isSection ? Storage::SectionFile : isGroup ? Storage::GroupFile : Storage::NotebookFile));
            out.append(QVariantMap{{u"name"_s, o.value(u"name"_s).toString(sub)}, {u"kind"_s, int(isSection ? Section : isGroup ? Group : Notebook)},
                                   {u"path"_s, p}, {u"notebook"_s, notebookName},
                                   {u"trashed"_s, o.value(u"trash"_s).toObject().value(u"at"_s).toString()}});
        }
    };
    scan(m_rootPath + u"/_trash"_s, QString());
    for (auto &nb : m_root->children)
        scan(nb->path + u"/_trash"_s, nb->name);
    return out;
}

QString Library::restoreFromTrash(const QString &trashPath)
{
    const QFileInfo fi(trashPath);
    QDir trashDir = fi.dir();
    QDir home = trashDir; // the folder that holds _trash: a notebook, or the library root
    home.cdUp();
    QString result;
    if (fi.isFile()) {
        // page: back into the section it came from, else the notebook's first section
        QJsonObject obj = Storage::readJson(trashPath);
        const QString fromSection = obj.value(u"trash"_s).toObject().value(u"from"_s).toString();
        obj.remove(u"trash"_s);
        QString secDir = home.filePath(fromSection);
        if (fromSection.isEmpty() || !QFile::exists(secDir + u'/' + QLatin1String(Storage::SectionFile))) {
            secDir.clear();
            // the notebook's first section, also looking inside groups
            std::function<Node *(Node *)> firstSection = [&](Node *c) -> Node * {
                for (auto &k : c->children) {
                    if (k->kind == Section)
                        return k.get();
                    if (k->kind == Group)
                        if (Node *s = firstSection(k.get()))
                            return s;
                }
                return nullptr;
            };
            if (Node *nb = findByPath(m_root.get(), QDir::cleanPath(home.absolutePath())))
                if (Node *s = firstSection(nb))
                    secDir = s->path;
        }
        if (secDir.isEmpty()) {
            Q_EMIT errorOccurred(u"No section to restore the page into"_s);
            return {};
        }
        // its parent may not exist any more; Library::loadSection then shows it at top level
        QDir sd(secDir);
        const QString stem = fi.fileName().chopped(int(qstrlen(Storage::PageSuffix)));
        result = sd.filePath(Storage::uniqueName(sd, stem, QLatin1String(Storage::PageSuffix)));
        if (!Storage::writeJson(trashPath, obj) || !Storage::movePageFiles(trashPath, result))
            return {};
        appendToOrder(secDir + u'/' + QLatin1String(Storage::SectionFile), u"pages"_s, obj.value(u"id"_s).toString());
    } else if (QFile::exists(trashPath + u"/tidy.json"_s)) {
        // tidied files: back into the notebook's _assets (a file that's there again already wins)
        QDir assets(home.filePath(QLatin1String(Storage::AssetsDir)));
        assets.mkpath(u"."_s);
        QDir from(trashPath);
        for (const QString &f : from.entryList(QDir::Files)) {
            if (f == u"tidy.json"_s)
                continue;
            if (!assets.exists(f))
                QFile::rename(from.filePath(f), assets.filePath(f));
        }
        from.removeRecursively();
        return QDir::cleanPath(assets.path()); // nothing in the tree changed: no reload
    } else {
        const bool isSection = QFile::exists(trashPath + u'/' + QLatin1String(Storage::SectionFile));
        const bool isGroup = QFile::exists(trashPath + u'/' + QLatin1String(Storage::GroupFile));
        const QString mf = trashPath + u'/' + QLatin1String(isSection ? Storage::SectionFile : isGroup ? Storage::GroupFile : Storage::NotebookFile);
        QJsonObject meta = Storage::readJson(mf);
        meta.remove(u"trash"_s);
        Storage::writeJson(mf, meta);
        result = home.filePath(Storage::uniqueName(home, fi.fileName()));
        if (!QDir().rename(trashPath, result))
            return {};
        if (isSection || isGroup)
            appendToOrder(home.filePath(QLatin1String(Storage::NotebookFile)), u"sections"_s, meta.value(u"id"_s).toString());
    }
    reload();
    return QDir::cleanPath(result);
}

bool Library::deleteFromTrash(const QString &trashPath)
{
    const QFileInfo fi(trashPath);
    if (fi.dir().dirName() != u"_trash"_s)
        return false; // only ever delete inside a trash folder
    if (fi.isFile()) {
        Storage::removePageFiles(trashPath);
        return !QFile::exists(trashPath);
    }
    return QDir(trashPath).removeRecursively();
}

void Library::pageRenamed(const QString &oldPath, const QString &newPath, const QString &title)
{
    Node *n = findByPath(m_root.get(), QDir::cleanPath(oldPath));
    if (!n)
        return;
    n->path = QDir::cleanPath(newPath);
    n->name = title.trimmed().isEmpty() ? kUntitledPage : title.trimmed();
    n->modified = Storage::readJson(n->path).value(u"modified"_s).toString();
    const QModelIndex idx = indexOf(n);
    Q_EMIT dataChanged(idx, idx);
    resort(ancestor(n, Section)); // a sorted section: the page may have to move
}


// ---- templates ----
QString Library::templatesDir() const
{
    return m_rootPath + u'/' + QLatin1String(Templates::Dir);
}

QVariantList Library::templates() const
{
    QVariantList out = Templates::builtinList();
    QList<QVariantMap> mine;
    const QDir dir(templatesDir());
    for (const QString &entry : dir.entryList({u"*"_s + QLatin1String(Storage::PageSuffix)}, QDir::Files, QDir::Name)) {
        const QJsonObject j = Storage::readJson(dir.filePath(entry));
        const QString id = j.value(u"id"_s).toString();
        if (id.isEmpty())
            continue;
        const QJsonObject t = j.value(u"template"_s).toObject();
        mine.append(QVariantMap{{u"id"_s, id},
                                {u"name"_s, t.value(u"name"_s).toString(j.value(u"title"_s).toString())},
                                {u"description"_s, t.value(u"description"_s).toString()},
                                {u"builtin"_s, false}});
    }
    std::sort(mine.begin(), mine.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value(u"name"_s).toString().localeAwareCompare(b.value(u"name"_s).toString()) < 0;
    });
    for (const QVariantMap &m : mine)
        out.append(m);
    return out;
}

QJsonObject Library::templateJson(const QString &templateId, QString *file) const
{
    if (templateId.isEmpty())
        return {};
    if (Templates::isBuiltin(templateId))
        return Templates::builtin(templateId);
    const QDir dir(templatesDir());
    for (const QString &entry : dir.entryList({u"*"_s + QLatin1String(Storage::PageSuffix)}, QDir::Files)) {
        // files are named "<name>~<last 8 of id>.page.json": check the cheap part first
        if (!entry.contains(templateId.right(8), Qt::CaseInsensitive))
            continue;
        const QJsonObject j = Storage::readJson(dir.filePath(entry));
        if (j.value(u"id"_s).toString() == templateId) {
            if (file)
                *file = dir.filePath(entry);
            return j;
        }
    }
    return {};
}

QVariantMap Library::templatePreview(const QString &templateId, const QModelIndex &near) const
{
    const QJsonObject tpl = templateJson(templateId);
    if (tpl.isEmpty())
        return {};
    Templates::Context ctx;
    Node *n = nodeAt(near);
    if (Node *sec = ancestor(n, Section))
        ctx.section = sec->name;
    if (Node *nb = ancestor(n, Notebook))
        ctx.notebook = nb->name;
    return Templates::instantiate(tpl, ctx).toVariantMap();
}

QModelIndex Library::createFromTemplate(const QModelIndex &parent, const QString &templateId, const QString &title, const QDate &date,
                                        const QJsonObject &extra)
{
    QString file;
    const QJsonObject tpl = templateJson(templateId, &file);
    if (tpl.isEmpty())
        return createPageWith(parent, title, QJsonArray(), extra);
    Templates::Context ctx;
    ctx.date = date;
    ctx.title = title;
    Node *n = nodeAt(parent);
    if (Node *sec = ancestor(n, Section))
        ctx.section = sec->name;
    if (Node *nb = ancestor(n, Notebook))
        ctx.notebook = nb->name;
    const QJsonObject made = Templates::instantiate(tpl, ctx);
    QJsonObject keys = extra;
    if (made.contains(u"background"_s))
        keys.insert(u"background"_s, made.value(u"background"_s));
    if (made.contains(u"titleStyle"_s))
        keys.insert(u"titleStyle"_s, made.value(u"titleStyle"_s));
    const QModelIndex idx = createPageWith(parent, made.value(u"title"_s).toString(), made.value(u"objects"_s).toArray(), keys);
    if (idx.isValid() && !file.isEmpty()) {
        const QString path = nodeAt(idx)->path;
        // pictures the template uses, and its ink
        Storage::copyPageAssets(path, templatesDir(), Storage::notebookRootFor(path));
        const QString ink = Storage::inkPathFor(file);
        if (QFile::exists(ink))
            QFile::copy(ink, Storage::inkPathFor(path));
    }
    return idx;
}

QModelIndex Library::createPageFromTemplate(const QModelIndex &parent, const QString &templateId, const QString &title)
{
    return createFromTemplate(parent, templateId, title, QDate::currentDate(), {});
}

QString Library::saveAsTemplate(const QString &pagePath, const QString &name, const QString &title)
{
    const QString display = name.trimmed();
    bool ok = false;
    const QJsonObject page = Storage::readJson(pagePath, &ok);
    if (!ok || display.isEmpty())
        return {};
    // same name: replace that template
    for (const QVariant &v : templates()) {
        const QVariantMap m = v.toMap();
        if (!m.value(u"builtin"_s).toBool() && m.value(u"name"_s).toString().compare(display, Qt::CaseInsensitive) == 0)
            removeTemplate(m.value(u"id"_s).toString());
    }
    QDir dir(templatesDir());
    if (!dir.exists() && !QDir().mkpath(dir.path()))
        return {};
    QJsonObject tpl;
    tpl.insert(u"format"_s, QLatin1String(Storage::PageFormat));
    const QString id = Ulid::generate();
    tpl.insert(u"id"_s, id);
    tpl.insert(u"title"_s, title.trimmed());
    tpl.insert(u"created"_s, Storage::nowIso());
    tpl.insert(u"parent"_s, QJsonValue(QJsonValue::Null));
    tpl.insert(u"objects"_s, page.value(u"objects"_s).toArray());
    if (page.contains(u"background"_s))
        tpl.insert(u"background"_s, page.value(u"background"_s));
    if (page.contains(u"titleStyle"_s))
        tpl.insert(u"titleStyle"_s, page.value(u"titleStyle"_s));
    tpl.insert(u"template"_s, QJsonObject{{u"name"_s, display}});
    const QString file = dir.filePath(Storage::pageFileName(display, id));
    QString err;
    if (!Storage::writeJson(file, tpl, &err)) {
        Q_EMIT errorOccurred(err);
        return {};
    }
    Storage::copyPageAssets(file, Storage::notebookRootFor(pagePath), dir.path());
    const QString ink = Storage::inkPathFor(pagePath);
    if (QFile::exists(ink))
        QFile::copy(ink, Storage::inkPathFor(file));
    Q_EMIT templatesChanged();
    return id;
}

bool Library::renameTemplate(const QString &templateId, const QString &name)
{
    QString file;
    QJsonObject j = templateJson(templateId, &file);
    if (file.isEmpty() || name.trimmed().isEmpty())
        return false;
    QJsonObject t = j.value(u"template"_s).toObject();
    t.insert(u"name"_s, name.trimmed());
    j.insert(u"template"_s, t);
    if (!Storage::writeJson(file, j))
        return false;
    const QString to = QFileInfo(file).dir().filePath(Storage::pageFileName(name.trimmed(), templateId));
    if (to != file)
        Storage::movePageFiles(file, to);
    Q_EMIT templatesChanged();
    return true;
}

bool Library::removeTemplate(const QString &templateId)
{
    QString file;
    templateJson(templateId, &file);
    if (file.isEmpty())
        return false;
    Storage::removePageFiles(file); // its pictures stay in _templates/_assets (other templates may share them)
    // sections that used it make blank pages again
    const std::function<void(Node *)> clear = [&](Node *n) {
        if (n->kind == Section && n->templateId == templateId)
            setSectionTemplate(indexOf(n), QString());
        for (auto &c : n->children)
            if (c->kind != Page)
                clear(c.get());
    };
    clear(m_root.get());
    Q_EMIT templatesChanged();
    return true;
}

QString Library::sectionTemplate(const QModelIndex &index) const
{
    Node *sec = ancestor(nodeAt(index), Section);
    return sec ? sec->templateId : QString();
}

bool Library::setSectionTemplate(const QModelIndex &index, const QString &templateId)
{
    Node *sec = ancestor(nodeAt(index), Section);
    if (!sec)
        return false;
    const QString file = sec->path + u'/' + QLatin1String(Storage::SectionFile);
    QJsonObject json = Storage::readJson(file);
    if (templateId.isEmpty())
        json.remove(u"template"_s);
    else
        json.insert(u"template"_s, templateId);
    QString err;
    if (!Storage::writeJson(file, json, &err)) {
        Q_EMIT errorOccurred(err);
        return false;
    }
    sec->templateId = templateId;
    return true;
}

// ---- daily notes ----
Library::Node *Library::findById(Node *from, const QString &id) const
{
    if (id.isEmpty())
        return nullptr;
    if (from != m_root.get() && from->id == id)
        return from;
    for (auto &c : from->children)
        if (Node *n = findById(c.get(), id))
            return n;
    return nullptr;
}

QString Library::ensureSection(const QModelIndex &near, const QString &name)
{
    Node *nb = ancestor(nodeAt(near), Notebook);
    if (!nb && !m_root->children.empty())
        nb = m_root->children.front().get();
    if (!nb)
        nb = nodeAt(createNotebook(u"My Notebook"_s));
    if (!nb)
        return {};
    const std::function<Node *(Node *)> find = [&](Node *n) -> Node * {
        for (auto &c : n->children) {
            if (c->kind == Section && c->name.compare(name, Qt::CaseInsensitive) == 0)
                return c.get();
            if (c->kind == Group)
                if (Node *f = find(c.get()))
                    return f;
        }
        return nullptr;
    };
    if (Node *sec = find(nb))
        return sec->id;
    Node *made = nodeAt(createSection(indexOf(nb), name));
    return made ? made->id : QString();
}

QStringList Library::dailyDates(const QString &sectionId) const
{
    QStringList out;
    Node *sec = findById(m_root.get(), sectionId);
    if (!sec || sec->kind != Section)
        return out;
    const std::function<void(Node *)> walk = [&](Node *n) {
        for (auto &c : n->children) {
            if (!c->daily.isEmpty())
                out.append(c->daily);
            walk(c.get());
        }
    };
    walk(sec);
    out.sort();
    out.removeDuplicates();
    return out;
}

QModelIndex Library::dailyPage(const QString &sectionId, const QString &isoDate, bool create, const QString &titleFormat,
                               const QString &templateId)
{
    Node *sec = findById(m_root.get(), sectionId);
    const QDate date = QDate::fromString(isoDate, Qt::ISODate);
    if (!sec || sec->kind != Section || !date.isValid())
        return {};
    const std::function<Node *(Node *)> find = [&](Node *n) -> Node * {
        for (auto &c : n->children) {
            if (c->daily == isoDate)
                return c.get();
            if (Node *f = find(c.get()))
                return f;
        }
        return nullptr;
    };
    if (Node *page = find(sec))
        return indexOf(page);
    if (!create)
        return {};
    const QString title = Templates::dailyTitle(date, titleFormat);
    const QModelIndex idx = createFromTemplate(indexOf(sec), templateId, title, date, QJsonObject{{u"daily"_s, isoDate}});
    if (!idx.isValid())
        return {};
    // keep the section in date order: put it before the first later daily note (top level only)
    Node *made = nodeAt(idx);
    QString before;
    for (auto &c : sec->children)
        if (c.get() != made && !c->daily.isEmpty() && c->daily > isoDate) {
            before = c->path;
            break;
        }
    if (!before.isEmpty() && sec->sortMode.isEmpty()) {
        const QString path = made->path;
        if (placePageBefore(path, before))
            return indexForPath(path);
    }
    return idx;
}

QVariantList Library::sectionList() const
{
    QVariantList out;
    const std::function<void(Node *)> walk = [&](Node *n) {
        for (auto &c : n->children) {
            if (c->kind == Section) {
                const QString where = whereOf(c.get());
                out.append(QVariantMap{{u"id"_s, c->id},
                                       {u"name"_s, c->name},
                                       {u"where"_s, where.isEmpty() ? c->name : where + u"  ›  "_s + c->name},
                                       {u"path"_s, c->path}});
            } else if (c->kind != Page) {
                walk(c.get());
            }
        }
    };
    walk(m_root.get());
    return out;
}

// ---- page sorting ----
QStringList Library::sortModes()
{
    return {u"title"_s, u"title-desc"_s, u"created"_s, u"created-desc"_s, u"modified-desc"_s};
}

std::function<bool(const Library::Node &, const Library::Node &)> Library::sortLess(const QString &mode)
{
    if (mode == u"title"_s || mode == u"title-desc"_s) {
        // natural order: "Page 2" before "Page 10"; case and accents only break ties
        auto collator = std::make_shared<QCollator>();
        collator->setNumericMode(true);
        collator->setCaseSensitivity(Qt::CaseInsensitive);
        const bool desc = mode == u"title-desc"_s;
        return [collator, desc](const Node &a, const Node &b) {
            const int c = collator->compare(a.name, b.name);
            if (c != 0)
                return desc ? c > 0 : c < 0;
            return a.created < b.created;
        };
    }
    if (mode == u"created"_s)
        return [](const Node &a, const Node &b) { return a.created < b.created; };
    if (mode == u"created-desc"_s)
        return [](const Node &a, const Node &b) { return a.created > b.created; };
    if (mode == u"modified-desc"_s)
        return [](const Node &a, const Node &b) {
            const QString &ma = a.modified.isEmpty() ? a.created : a.modified;
            const QString &mb = b.modified.isEmpty() ? b.created : b.modified;
            return ma != mb ? ma > mb : a.created > b.created;
        };
    return {};
}

void Library::sortTree(Node *parent, const std::function<bool(const Node &, const Node &)> &less)
{
    if (!less)
        return;
    std::stable_sort(parent->children.begin(), parent->children.end(),
                     [&](const std::unique_ptr<Node> &a, const std::unique_ptr<Node> &b) { return less(*a, *b); });
    for (auto &c : parent->children)
        sortTree(c.get(), less);
}

void Library::resort(Node *section)
{
    if (!section || section->kind != Section || section->sortMode.isEmpty())
        return;
    const auto less = sortLess(section->sortMode);
    if (!less)
        return;
    bool changed = false;
    const std::function<void(Node *)> visit = [&](Node *parent) {
        auto &kids = parent->children;
        std::vector<Node *> want;
        for (auto &c : kids)
            want.push_back(c.get());
        std::stable_sort(want.begin(), want.end(), [&](Node *a, Node *b) { return less(*a, *b); });
        const QModelIndex pidx = indexOf(parent);
        for (int i = 0; i < int(want.size()); ++i) {
            int j = i;
            while (kids[j].get() != want[i])
                ++j;
            if (j == i)
                continue;
            // one row up from j to i (rows before i are already in place)
            beginMoveRows(pidx, j, j, pidx, i);
            auto owned = std::move(kids[j]);
            kids.erase(kids.begin() + j);
            kids.insert(kids.begin() + i, std::move(owned));
            endMoveRows();
            changed = true;
        }
        for (auto &c : kids)
            if (!c->children.empty())
                visit(c.get());
    };
    visit(section);
    if (changed)
        writeOrder(section);
}

QString Library::sectionSort(const QModelIndex &index) const
{
    Node *sec = ancestor(nodeAt(index), Section);
    return sec ? sec->sortMode : QString();
}

bool Library::setSectionSort(const QModelIndex &index, const QString &mode)
{
    Node *sec = ancestor(nodeAt(index), Section);
    if (!sec || (!mode.isEmpty() && !sortModes().contains(mode)))
        return false;
    const QString file = sec->path + u'/' + QLatin1String(Storage::SectionFile);
    QJsonObject json = Storage::readJson(file);
    if (mode.isEmpty())
        json.remove(u"sort"_s);
    else
        json.insert(u"sort"_s, mode);
    QString err;
    if (!Storage::writeJson(file, json, &err)) {
        Q_EMIT errorOccurred(err);
        return false;
    }
    sec->sortMode = mode;
    resort(sec);
    Q_EMIT sectionSortChanged(sec->path);
    return true;
}

// ---- quick switcher ----
QVariantList Library::quickFind(const QString &query, const QStringList &recentIds, int limit) const
{
    struct Hit { int score; const Node *n; QString html, where; int recent; };
    QList<Hit> hits;
    QHash<QString, int> recentRank;
    for (int i = 0; i < recentIds.size(); ++i)
        if (!recentRank.contains(recentIds.at(i)))
            recentRank.insert(recentIds.at(i), i);
    const bool empty = Fuzzy::tokens(query).isEmpty();
    const std::function<void(const Node *)> walk = [&](const Node *n) {
        for (const auto &c : n->children) {
            const int recent = recentRank.value(c->id, -1);
            const QString where = whereOf(c.get());
            if (empty) {
                if (recent >= 0)
                    hits << Hit{-recent, c.get(), c->name.toHtmlEscaped(), where, recent};
            } else {
                const Fuzzy::Match m = Fuzzy::match(query, c->name, where);
                if (m.ok()) {
                    int score = m.score;
                    if (recent >= 0)
                        score += 60 - std::min(recent, 30) * 2; // recently opened first among similar matches
                    if (c->kind == Page)
                        score += 4;
                    hits << Hit{score, c.get(), Fuzzy::highlight(c->name, m.positions), where, recent};
                }
            }
            walk(c.get());
        }
    };
    walk(m_root.get());
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });
    const int floor = (!empty && !hits.isEmpty()) ? Fuzzy::cutoff(hits.first().score) : INT_MIN;
    QVariantList out;
    for (const Hit &h : std::as_const(hits)) {
        if (out.size() >= limit || h.score < floor)
            break;
        out.append(QVariantMap{{u"id"_s, h.n->id},
                               {u"kind"_s, int(h.n->kind)},
                               {u"name"_s, h.n->name},
                               {u"nameHtml"_s, h.html},
                               {u"where"_s, h.where},
                               {u"path"_s, h.n->path},
                               {u"recent"_s, h.recent >= 0}});
    }
    return out;
}

// ---- tidy notebook ----
QVariantMap Library::unusedAssets(const QString &notebookPath, const QStringList &alsoUsed) const
{
    return scanUnusedAssets(notebookPath, alsoUsed);
}

QVariantMap Library::scanUnusedAssets(const QString &notebookPath, const QStringList &alsoUsed)
{
    const QString root = QDir::cleanPath(notebookPath);
    QDir assets(root + u'/' + QLatin1String(Storage::AssetsDir));
    QVariantMap out{{u"notebook"_s, root}};
    QSet<QString> live(alsoUsed.begin(), alsoUsed.end()), kept;
    // every JSON file in the notebook: pages, conflict copies, the trash and page history (.history)
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        const QString rel = path.mid(root.size());
        if (!it.fileName().contains(u".json"_s) || rel.startsWith(u'/' + QLatin1String(Storage::AssetsDir) + u'/'))
            continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QSet<QString> refs = Storage::assetRefsIn(QString::fromUtf8(f.readAll()));
        if (rel.contains(u"/_trash/"_s) || rel.contains(u"/.history/"_s))
            kept += refs;
        else
            live += refs;
    }
    static const QStringList images{u"png"_s, u"jpg"_s, u"jpeg"_s, u"gif"_s, u"webp"_s, u"bmp"_s, u"svg"_s};
    QVariantList files;
    qint64 size = 0, keptSize = 0;
    int keptCount = 0;
    for (const QFileInfo &fi : assets.entryInfoList(QDir::Files, QDir::Name)) {
        if (live.contains(fi.fileName()))
            continue;
        if (kept.contains(fi.fileName())) {
            ++keptCount;
            keptSize += fi.size();
            continue;
        }
        size += fi.size();
        files.append(QVariantMap{{u"name"_s, fi.fileName()},
                                 {u"path"_s, fi.absoluteFilePath()},
                                 {u"size"_s, fi.size()},
                                 {u"image"_s, images.contains(fi.suffix().toLower())}});
    }
    out.insert(u"files"_s, files);
    out.insert(u"size"_s, size);
    out.insert(u"keptCount"_s, keptCount);
    out.insert(u"keptSize"_s, keptSize);
    return out;
}

// Moves `go` (names in _assets, already checked as unused) into one new "Unused files <date>" trash item.
static QString moveAssetsToTrash(const QString &root, const QStringList &go)
{
    if (go.isEmpty())
        return {};
    QDir trash(root + u"/_trash"_s);
    trash.mkpath(u"."_s);
    const QString dirName = Storage::uniqueName(trash, u"Unused files "_s + QDateTime::currentDateTime().toString(u"yyyy-MM-dd HH.mm"_s));
    if (!trash.mkdir(dirName))
        return {};
    QDir dest(trash.filePath(dirName));
    QStringList moved;
    for (const QString &n : go)
        if (QFile::rename(root + u'/' + QLatin1String(Storage::AssetsDir) + u'/' + n, dest.filePath(n)))
            moved << n;
    if (moved.isEmpty()) {
        trash.rmdir(dirName);
        return {};
    }
    Storage::writeJson(dest.filePath(u"tidy.json"_s),
                       QJsonObject{{u"format"_s, u"dormer-tidy/1"_s}, {u"at"_s, Storage::nowIso()}, {u"files"_s, QJsonArray::fromStringList(moved)}});
    return QDir::cleanPath(dest.path());
}

QString Library::tidyAssets(const QString &notebookPath, const QStringList &names, const QStringList &alsoUsed)
{
    const QString root = QDir::cleanPath(notebookPath);
    // check again right now: only files that are still unused go
    QSet<QString> unused;
    for (const QVariant &v : scanUnusedAssets(root, alsoUsed).value(u"files"_s).toList())
        unused.insert(v.toMap().value(u"name"_s).toString());
    QStringList go;
    for (const QString &n : names)
        if (unused.contains(n) && !n.contains(u'/') && !n.contains(u'\\'))
            go << n;
    return moveAssetsToTrash(root, go);
}

QString Library::unusedRecordFile(const QString &notebookPath)
{
    const QByteArray key = QCryptographicHash::hash(QDir::cleanPath(notebookPath).toUtf8(), QCryptographicHash::Sha1).toHex();
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/unused-assets/"_s + QString::fromLatin1(key) + u".json"_s;
}

QVariantMap Library::checkUnused(const QString &notebookPath, const QStringList &alsoUsed, int autoTidyDays,
                                 const QString &recordFile, const QDateTime &now)
{
    const QString root = QDir::cleanPath(notebookPath);
    QVariantMap scan = scanUnusedAssets(root, alsoUsed);
    // the record keeps only files that are unused right now, so a file that got used again starts over
    const QJsonObject before = Storage::readJson(recordFile);
    QJsonObject record;
    QStringList old;
    QHash<QString, qint64> sizes;
    for (const QVariant &v : scan.value(u"files"_s).toList()) {
        const QVariantMap f = v.toMap();
        const QString name = f.value(u"name"_s).toString();
        sizes.insert(name, f.value(u"size"_s).toLongLong());
        QDateTime seen = QDateTime::fromString(before.value(name).toString(), Qt::ISODate);
        if (!seen.isValid() || seen > now)
            seen = now;
        record.insert(name, seen.toUTC().toString(Qt::ISODate));
        if (autoTidyDays > 0 && seen.secsTo(now) >= qint64(autoTidyDays) * 86400 && !name.contains(u'/') && !name.contains(u'\\'))
            old << name;
    }
    QString item;
    qint64 tidiedSize = 0;
    int tidied = 0;
    if (!old.isEmpty()) {
        item = moveAssetsToTrash(root, old);
        for (const QString &n : std::as_const(old))
            if (!item.isEmpty() && QFile::exists(item + u'/' + n)) {
                ++tidied;
                tidiedSize += sizes.value(n);
                record.remove(n);
            }
    }
    if (record != before) {
        if (record.isEmpty())
            QFile::remove(recordFile);
        else {
            QDir().mkpath(QFileInfo(recordFile).path());
            Storage::writeJson(recordFile, record);
        }
    }
    return {{u"notebook"_s, root},
            {u"count"_s, scan.value(u"files"_s).toList().size() - tidied},
            {u"size"_s, scan.value(u"size"_s).toLongLong() - tidiedSize},
            {u"tidiedCount"_s, tidied},
            {u"tidiedSize"_s, tidiedSize},
            {u"trashItem"_s, item}};
}

void Library::checkUnusedAssets(const QString &notebookPath, const QStringList &alsoUsed, int autoTidyDays)
{
    const QString root = QDir::cleanPath(notebookPath);
    if (root.isEmpty() || !QFileInfo::exists(root + u"/notebook.json"_s) || m_checkingAssets.contains(root))
        return;
    m_checkingAssets.insert(root);
    const QString record = unusedRecordFile(root);
    QPointer<Library> self(this);
    QThreadPool::globalInstance()->start([self, root, alsoUsed, autoTidyDays, record] {
        const QVariantMap result = checkUnused(root, alsoUsed, autoTidyDays, record, QDateTime::currentDateTimeUtc());
        QMetaObject::invokeMethod(qApp, [self, root, result] {
            if (!self)
                return;
            self->m_checkingAssets.remove(root);
            Q_EMIT self->unusedAssetsChecked(root, result);
        }, Qt::QueuedConnection);
    });
}
