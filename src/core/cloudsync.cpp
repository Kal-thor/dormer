// SPDX-License-Identifier: GPL-3.0-or-later
#include "cloudsync.h"
#include "storage.h"
#include "syncmerge.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <functional>

using namespace Qt::StringLiterals;

namespace CloudSync {

QString sha1Hex(const QByteArray &data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
}

QString md5Hex(const QByteArray &data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex());
}

void pruneEmptyDirs(const QString &root, const QString &dir)
{
    const QString top = QDir::cleanPath(root);
    QString d = QDir::cleanPath(dir);
    while (d.startsWith(top + u'/') && d != top) {
        QDir qd(d);
        if (!qd.isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System) || !qd.rmdir(d))
            break;
        d = QFileInfo(d).path();
    }
}

namespace {
bool readFile(const QString &path, QByteArray *out)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    *out = f.readAll();
    return true;
}

bool writeAtomic(const QString &path, const QByteArray &data, QString *error)
{
    if (!QDir().mkpath(QFileInfo(path).path())) {
        if (error)
            *error = u"can't create the folder for %1"_s.arg(path);
        return false;
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        if (error)
            *error = u"can't write %1: %2"_s.arg(path, f.errorString());
        return false;
    }
    return true;
}

// A file written in the last few seconds could change again within the same mtime tick (and size), which a
// size + mtime check would miss: record it as "unknown" so the next run hashes it (git's racy-file rule).
// 3 s also covers FAT/exFAT's 2 s mtimes on SD cards.
qint64 stableMtime(qint64 mtime)
{
    return QDateTime::currentMSecsSinceEpoch() - mtime < 3000 ? -1 : mtime;
}

// Every file under root (hidden folders like .history included), relative, '/' separated.
QStringList listFiles(const QString &root)
{
    QStringList out;
    const QDir base(root);
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString rel = base.relativeFilePath(it.next());
        if (!Engine::excluded(rel))
            out << rel;
    }
    return out;
}
} // namespace

// ---- manifest ----

bool Manifest::load(const QString &path)
{
    files.clear();
    cursor.clear();
    QByteArray bytes;
    if (!readFile(path, &bytes))
        return false;
    const QJsonObject o = QJsonDocument::fromJson(bytes).object();
    if (o.value(u"format"_s).toString() != u"dormer-sync-manifest/1"_s)
        return false;
    cursor = o.value(u"cursor"_s).toString();
    const QJsonObject fs = o.value(u"files"_s).toObject();
    for (auto it = fs.begin(); it != fs.end(); ++it) {
        const QJsonObject f = it.value().toObject();
        FileState s;
        s.id = f.value(u"id"_s).toString();
        s.version = f.value(u"version"_s).toString();
        s.sha1 = f.value(u"sha1"_s).toString();
        s.md5 = f.value(u"md5"_s).toString();
        s.size = qint64(f.value(u"size"_s).toDouble(-1));
        s.mtime = qint64(f.value(u"mtime"_s).toDouble());
        files.insert(it.key(), s);
    }
    return true;
}

bool Manifest::save(const QString &path) const
{
    QJsonObject fs;
    for (auto it = files.begin(); it != files.end(); ++it) {
        const FileState &s = it.value();
        fs.insert(it.key(), QJsonObject{{u"id"_s, s.id}, {u"version"_s, s.version}, {u"sha1"_s, s.sha1},
                                        {u"md5"_s, s.md5}, {u"size"_s, double(s.size)}, {u"mtime"_s, double(s.mtime)}});
    }
    const QJsonObject o{{u"format"_s, u"dormer-sync-manifest/1"_s}, {u"cursor"_s, cursor}, {u"files"_s, fs}};
    return writeAtomic(path, QJsonDocument(o).toJson(QJsonDocument::Compact), nullptr);
}

// ---- engine ----

Engine::Engine(const QString &localRoot, RemoteBackend *backend, const QString &manifestPath)
    : m_root(QDir::cleanPath(localRoot))
    , m_manifestPath(manifestPath)
    , m_backend(backend)
{
}

bool Engine::excluded(const QString &relPath)
{
    static const QSet<QString> junk{u".DS_Store"_s, u"Thumbs.db"_s, u"desktop.ini"_s, u".directory"_s,
                                    u".stfolder"_s, u".stignore"_s, u".nomedia"_s};
    // QSaveFile writes "<name>.XXXXXX" next to the target before renaming it into place
    static const QRegularExpression saveTemp(uR"(\.[A-Za-z0-9]{1,6}\.[A-Za-z0-9]{6}$)"_s);
    const QStringList parts = relPath.split(u'/', Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return true;
    for (int i = 0; i < parts.size() - 1; ++i) {
        const QString &p = parts.at(i);
        if (p.startsWith(u".import-"_s) || p == u".stversions"_s || p == u".Trash-1000"_s)
            return true;
    }
    const QString &name = parts.last();
    if (junk.contains(name) || name.startsWith(u".dormer-sync"_s) || name.startsWith(u".~"_s) || name.endsWith(u'~'))
        return true;
    if (SyncMerge::parseConflictName(name))
        return true; // conflict copies stay on the device that got them; Library merges them into the real file
    if (saveTemp.match(name).hasMatch() && !name.endsWith(u".json"_s) && !name.endsWith(u".jsonl"_s))
        return true;
    return false;
}

QString Engine::conflictName(const QString &fileName, const QString &tag)
{
    const QString stamp = QDateTime::currentDateTimeUtc().toString(u"yyyyMMdd-HHmmss"_s);
    const int dot = fileName.lastIndexOf(u'.');
    const QString stem = dot > 0 ? fileName.left(dot) : fileName;
    const QString ext = dot > 0 ? fileName.mid(dot) : QString();
    return stem + u".sync-conflict-"_s + stamp + u'-' + tag + ext;
}

Engine::Local Engine::scanFile(const QString &rel, const FileState *base) const
{
    Local l;
    const QFileInfo fi(m_root + u'/' + rel);
    if (!fi.isFile())
        return l;
    l.present = true;
    l.size = fi.size();
    l.mtime = fi.lastModified().toMSecsSinceEpoch();
    if (base && base->size == l.size && base->mtime == l.mtime && !base->sha1.isEmpty()) {
        l.sha1 = base->sha1; // untouched since the last sync: skip hashing
        l.md5 = base->md5;
        return l;
    }
    QByteArray data;
    if (!readFile(fi.filePath(), &data)) {
        l.present = false;
        return l;
    }
    l.sha1 = sha1Hex(data);
    l.md5 = md5Hex(data);
    return l;
}

bool Engine::writeLocal(const QString &rel, const QByteArray &data, QString *error) const
{
    return writeAtomic(m_root + u'/' + rel, data, error);
}

bool Engine::removeLocal(const QString &rel, QString *error) const
{
    const QString abs = m_root + u'/' + rel;
    if (!QFileInfo::exists(abs))
        return true;
    bool ok;
    if (!m_stash.isEmpty()) {
        const QString to = m_stash + u'/' + rel;
        QDir().mkpath(QFileInfo(to).path());
        QFile::remove(to);
        ok = QFile::rename(abs, to) || (QFile::copy(abs, to) && QFile::remove(abs));
    } else {
        ok = QFile::remove(abs);
    }
    if (!ok && error)
        *error = u"can't remove %1"_s.arg(abs);
    if (ok)
        pruneEmptyDirs(m_root, QFileInfo(abs).path());
    return ok;
}

FileState Engine::stateFor(const QString &rel, const RemoteEntry &r, const QByteArray *data) const
{
    FileState s;
    s.id = r.id;
    s.version = r.version;
    const QFileInfo fi(m_root + u'/' + rel);
    s.size = fi.size();
    s.mtime = stableMtime(fi.lastModified().toMSecsSinceEpoch());
    if (data) {
        s.sha1 = sha1Hex(*data);
        s.md5 = md5Hex(*data);
    }
    return s;
}

Report Engine::run(const std::function<bool()> &cancelled)
{
    Report rep;
    Manifest m;
    m.load(m_manifestPath); // missing or unreadable: a first sync (both sides compared by content)

    QList<RemoteEntry> entries;
    QString newCursor, err;
    bool full = false;
    if (!m_backend->fetch(m.cursor, &entries, &newCursor, &full, &err)) {
        rep.errors << u"listing %1 failed: %2"_s.arg(m_backend->name(), err);
        return rep;
    }
    QHash<QString, RemoteEntry> remote;
    for (const RemoteEntry &e : std::as_const(entries))
        if (!excluded(e.path))
            remote.insert(e.path, e);
    // duplicates the backend folded away: anything that differs from ours is kept as a conflict copy
    for (const auto &[path, bytes] : m_backend->takeStrayVersions()) {
        if (excluded(path))
            continue;
        QByteArray mine;
        if (readFile(m_root + u'/' + path, &mine) && sha1Hex(mine) == sha1Hex(bytes))
            continue;
        if (remote.contains(path) && !remote.value(path).md5.isEmpty() && remote.value(path).md5 == md5Hex(bytes))
            continue; // the same as the copy that stays
        const QString dir = QFileInfo(path).path();
        const QString copy = (dir == u"."_s ? QString() : dir + u'/') + conflictName(QFileInfo(path).fileName(), m_tag);
        QString e;
        if (writeAtomic(m_root + u'/' + copy, bytes, &e))
            ++rep.conflicts;
        else
            rep.errors << e;
    }

    QSet<QString> paths;
    const QStringList localFiles = listFiles(m_root);
    for (const QString &p : localFiles)
        paths.insert(p);
    for (auto it = m.files.cbegin(); it != m.files.cend(); ++it)
        paths.insert(it.key());
    for (auto it = remote.cbegin(); it != remote.cend(); ++it)
        paths.insert(it.key());
    QStringList ordered(paths.begin(), paths.end());
    std::sort(ordered.begin(), ordered.end());

    enum Action { Nothing, Upload, Download, DeleteLocal, DeleteRemote, Both, Forget, Refresh };
    struct Step {
        QString path;
        Action action = Nothing;
        Local local;
        RemoteEntry remote;
        bool remotePresent = false;
    };
    QList<Step> plan;
    int deletions = 0;
    for (const QString &path : std::as_const(ordered)) {
        if (excluded(path))
            continue;
        const auto baseIt = m.files.constFind(path);
        const FileState *base = baseIt == m.files.cend() ? nullptr : &baseIt.value();
        Step s;
        s.path = path;
        s.local = scanFile(path, base);
        bool rPresent;
        if (remote.contains(path)) {
            s.remote = remote.value(path);
            rPresent = !s.remote.deleted;
        } else if (full || !base) {
            rPresent = false;
        } else {
            rPresent = true; // a change list that doesn't mention it: unchanged
            s.remote.path = path;
            s.remote.id = base->id;
            s.remote.version = base->version;
            s.remote.md5 = base->md5;
        }
        s.remotePresent = rPresent;
        const bool lPresent = s.local.present;
        const bool localChanged = lPresent && (!base || s.local.sha1 != base->sha1);
        const bool remoteChanged = rPresent && (!base || s.remote.version != base->version);
        // the remote file is a different one than we synced (recreated, or a duplicate folded away): never let it
        // silently replace ours; handle it like both sides changed (ours stays, theirs becomes a conflict copy)
        const bool identityChanged = rPresent && base && !base->id.isEmpty() && !s.remote.id.isEmpty()
            && base->id != s.remote.id && remoteChanged;

        if (!lPresent && !rPresent)
            s.action = base ? Forget : Nothing;
        else if (lPresent && !rPresent)
            s.action = (base && !localChanged) ? DeleteLocal : Upload;
        else if (!lPresent)
            s.action = (base && !remoteChanged) ? DeleteRemote : Download;
        else if (!localChanged && !remoteChanged)
            s.action = (s.local.mtime != base->mtime || s.local.size != base->size
                        || (!s.remote.id.isEmpty() && s.remote.id != base->id)) ? Refresh : Nothing;
        else if (localChanged && !remoteChanged)
            s.action = Upload;
        else if (!localChanged)
            s.action = identityChanged ? Both : Download;
        else
            s.action = Both;
        if (s.action == DeleteLocal || s.action == DeleteRemote)
            ++deletions;
        if (s.action != Nothing)
            plan << s;
    }

    const int known = int(m.files.size());
    if (deletions > 10 && deletions > known * m_maxDeleteShare) {
        rep.errors << u"refusing to delete %1 of %2 synced files in one go (is %3 pointing at the right folder?)"_s
                          .arg(deletions)
                          .arg(known)
                          .arg(m_backend->name());
        return rep;
    }

    bool remoteApplied = true; // every remote change made it here (else the cursor must not move on)
    int sinceSave = 0;
    for (Step &s : plan) {
        if (cancelled && cancelled()) {
            remoteApplied = false;
            break;
        }
        const QString &path = s.path;
        const FileState *base = m.files.contains(path) ? &m.files[path] : nullptr;
        QString e;
        auto fail = [&](const QString &what) { rep.errors << u"%1: %2"_s.arg(path, what); };
        std::function<void(const RemoteEntry &)> checkReplaced;
        auto upload = [&](const RemoteEntry &knownRemote) -> Put {
            QByteArray data;
            if (!readFile(m_root + u'/' + path, &data)) {
                fail(u"can't read the local file"_s);
                return Put::Error;
            }
            RemoteEntry result;
            const Put r = m_backend->upload(path, data, knownRemote, &result, &e);
            if (r == Put::Ok && !result.md5.isEmpty() && result.md5 != md5Hex(data)) {
                // another device's upload landed right after ours (no conditional uploads on Drive): ours isn't
                // the remote content, so leave the manifest as it was; the next run sees both sides changed
                ++rep.uploaded;
                return Put::Conflict;
            }
            if (r == Put::Ok) {
                m.files.insert(path, stateFor(path, result, &data));
                ++rep.uploaded;
                checkReplaced(knownRemote);
            } else if (r == Put::Error) {
                fail(e);
            }
            // Conflict: it changed remotely after our listing; the next run sees that change and merges
            return r;
        };
        // our upload replaced another device's version that we never saw: keep theirs as a conflict copy
        auto keepReplaced = [&](const RemoteEntry &knownRemote) {
            const FileState &now = m.files[path];
            RemoteEntry mine{path, now.id, now.version, now.md5};
            QByteArray theirs;
            QString err2;
            if (!m_backend->replacedOther(knownRemote, mine, &theirs, &err2)) {
                if (!err2.isEmpty())
                    fail(err2);
                return;
            }
            if (sha1Hex(theirs) == now.sha1)
                return;
            const QString dir = QFileInfo(path).path();
            const QString copy = (dir == u"."_s ? QString() : dir + u'/') + conflictName(QFileInfo(path).fileName(), m_tag);
            if (writeLocal(copy, theirs, &err2))
                ++rep.conflicts;
            else
                fail(err2);
        };
        checkReplaced = keepReplaced;
        auto both = [&](const RemoteEntry &r) {
            if (!r.md5.isEmpty() && r.md5 == s.local.md5) {
                m.files.insert(path, stateFor(path, r, nullptr));
                m.files[path].sha1 = s.local.sha1;
                m.files[path].md5 = s.local.md5;
                return;
            }
            QByteArray theirs;
            if (!m_backend->download(r, &theirs, &e)) {
                fail(e);
                remoteApplied = false;
                return;
            }
            if (sha1Hex(theirs) == s.local.sha1) {
                m.files.insert(path, stateFor(path, r, &theirs));
                return;
            }
            const QString dir = QFileInfo(path).path();
            const QString copy = (dir == u"."_s ? QString() : dir + u'/') + conflictName(QFileInfo(path).fileName(), m_tag);
            if (!writeLocal(copy, theirs, &e)) {
                fail(e);
                remoteApplied = false;
                return;
            }
            ++rep.conflicts;
            upload(r);
        };

        switch (s.action) {
        case Nothing:
            break;
        case Refresh:
            m.files[path].size = s.local.size;
            m.files[path].mtime = stableMtime(s.local.mtime);
            if (!s.remote.id.isEmpty())
                m.files[path].id = s.remote.id; // same content, another copy of it (a folded duplicate) stays
            break;
        case Forget:
            m.files.remove(path);
            break;
        case Upload:
            // the version we knew if the file is still there remotely; a fresh file if it isn't (deleted remotely
            // while edited here: the edit wins)
            upload(s.remotePresent ? s.remote : RemoteEntry{});
            break;
        case DeleteRemote: {
            const Put r = m_backend->remove(s.remote, &e);
            if (r == Put::Ok) {
                m.files.remove(path);
                ++rep.deletedRemote;
            } else if (r == Put::Error) {
                fail(e);
            }
            break;
        }
        case DeleteLocal: {
            // a listing that merely lags must never delete anything here
            if (base && !m_backend->confirmGone(RemoteEntry{path, base->id, base->version, base->md5}, &e)) {
                remoteApplied = false; // look again next time
                break;
            }
            // re-check: an edit since the scan wins over the remote deletion
            const Local now = scanFile(path, nullptr);
            if (now.present && base && now.sha1 != base->sha1) {
                s.local = now;
                upload(RemoteEntry{});
                break;
            }
            if (removeLocal(path, &e)) {
                m.files.remove(path);
                ++rep.deletedLocal;
            } else {
                fail(e);
                remoteApplied = false;
            }
            break;
        }
        case Download: {
            QByteArray data;
            if (!m_backend->download(s.remote, &data, &e)) {
                fail(e);
                remoteApplied = false;
                break;
            }
            // re-check just before replacing: a save since the scan turns this into a conflict, never a loss
            const Local now = scanFile(path, nullptr);
            if (now.present && (!base || now.sha1 != base->sha1) && now.sha1 != sha1Hex(data)) {
                s.local = now;
                both(s.remote);
                break;
            }
            if (!writeLocal(path, data, &e)) {
                fail(e);
                remoteApplied = false;
                break;
            }
            m.files.insert(path, stateFor(path, s.remote, &data));
            ++rep.downloaded;
            break;
        }
        case Both:
            both(s.remote);
            break;
        }
        if (++sinceSave >= 50) {
            m.save(m_manifestPath); // progress survives a crash; the cursor stays until the end
            sinceSave = 0;
        }
    }
    if (remoteApplied)
        m.cursor = newCursor;
    if (!m.save(m_manifestPath))
        rep.errors << u"can't save the sync manifest %1"_s.arg(m_manifestPath);
    return rep;
}

// ---- folder backend ----

FolderBackend::FolderBackend(const QString &root, bool provideMd5)
    : m_root(QDir::cleanPath(root))
    , m_md5(provideMd5)
{
}

RemoteEntry FolderBackend::entryFor(const QString &rel, const QByteArray &data) const
{
    RemoteEntry e;
    e.path = rel;
    e.id = rel;
    e.version = sha1Hex(data);
    if (m_md5)
        e.md5 = md5Hex(data);
    e.size = data.size();
    return e;
}

bool FolderBackend::fetch(const QString &, QList<RemoteEntry> *out, QString *newCursor, bool *full, QString *error)
{
    if (!QFileInfo(m_root).isDir()) {
        if (error)
            *error = u"folder %1 not found"_s.arg(m_root);
        return false;
    }
    out->clear();
    for (const QString &rel : listFiles(m_root)) {
        QByteArray data;
        if (readFile(m_root + u'/' + rel, &data))
            out->append(entryFor(rel, data));
    }
    *newCursor = QString();
    *full = true;
    return true;
}

bool FolderBackend::download(const RemoteEntry &entry, QByteArray *data, QString *error)
{
    if (readFile(m_root + u'/' + entry.path, data))
        return true;
    if (error)
        *error = u"can't read %1"_s.arg(entry.path);
    return false;
}

Put FolderBackend::upload(const QString &path, const QByteArray &data, const RemoteEntry &known, RemoteEntry *result,
                          QString *error)
{
    const QString abs = m_root + u'/' + path;
    QByteArray current;
    const bool exists = readFile(abs, &current);
    if (known.id.isEmpty() ? exists : (!exists || sha1Hex(current) != known.version))
        return Put::Conflict;
    if (!writeAtomic(abs, data, error))
        return Put::Error;
    *result = entryFor(path, data);
    return Put::Ok;
}

Put FolderBackend::remove(const RemoteEntry &known, QString *error)
{
    const QString abs = m_root + u'/' + known.path;
    QByteArray current;
    if (!readFile(abs, &current))
        return Put::Ok;
    if (sha1Hex(current) != known.version)
        return Put::Conflict;
    if (!QFile::remove(abs)) {
        if (error)
            *error = u"can't delete %1"_s.arg(abs);
        return Put::Error;
    }
    pruneEmptyDirs(m_root, QFileInfo(abs).path());
    return Put::Ok;
}
}
