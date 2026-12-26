// SPDX-License-Identifier: GPL-3.0-or-later
// Built-in sync (M10): Dormer copies a library or notebook folder to and from a remote store itself.
//
// One provider-neutral Engine works on files under a local root; backends (Google Drive, OneDrive, WebDAV, a plain
// folder) only list, download, upload, and delete. The engine keeps a manifest (in the cache dir, never synced) of
// what each file looked like at the last sync on this device, so it can tell who changed what:
//
//   local changed, remote not   → upload (only if the remote version is still the one we knew; else: both changed)
//   remote changed, local not   → download (atomic replace, so Library's watcher sees it like Syncthing's writes)
//   both changed, same content  → nothing to do
//   both changed, different     → the remote copy is written next to ours as a Syncthing-style conflict copy
//                                 ("x.page.sync-conflict-YYYYMMDD-HHMMSS-DORMERS.json") and ours is uploaded. Library's
//                                 existing conflict handling then merges it (ink, section order) or offers Merge Both.
//   deleted on one side, untouched on the other → delete there too (local deletions are stashed in the cache first)
//   deleted on one side, edited on the other   → the edit wins (the file comes back)
//
// Backends are called synchronously; run the engine on a worker thread.
#pragma once
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>

namespace CloudSync {

struct RemoteEntry {
    QString path;    // relative to the synced root, '/' separated
    QString id;      // the backend's own id (Drive/Graph item id; the path for folders and WebDAV)
    QString version; // changes whenever the content changes (revision id, eTag, content hash…)
    QString md5;     // optional content hash (lowercase hex): identical copies match without a download
    qint64 size = -1;
    bool deleted = false;
};

enum class Put { Ok, Conflict, Error };

class RemoteBackend
{
public:
    virtual ~RemoteBackend() = default;
    virtual QString name() const = 0;
    // Remote changes since `cursor` (empty: everything). Sets *full when `out` is a complete listing, where a missing
    // path means deleted; otherwise a missing path means unchanged. *newCursor is stored for the next call.
    virtual bool fetch(const QString &cursor, QList<RemoteEntry> *out, QString *newCursor, bool *full, QString *error) = 0;
    virtual bool download(const RemoteEntry &entry, QByteArray *data, QString *error) = 0;
    // Writes `data` to `path`. `known` is the entry this device last synced (empty id: the file should be new).
    // Returns Conflict when the remote file isn't `known` any more (or exists although it should be new), if the
    // backend can tell; `result` gets the new entry on Ok.
    virtual Put upload(const QString &path, const QByteArray &data, const RemoteEntry &known, RemoteEntry *result,
                       QString *error) = 0;
    // Deletes `known`; Conflict when it changed remotely since. A file that's already gone counts as Ok.
    virtual Put remove(const RemoteEntry &known, QString *error) = 0;
    // Versions the last fetch() found but folded away (Drive: two files with one name, made by two devices at the
    // same moment; the extra ones are trashed). The engine keeps any that differ from the local file as conflict
    // copies. Default: none.
    virtual QList<QPair<QString, QByteArray>> takeStrayVersions() { return {}; }
    // Before deleting a local file because a listing no longer shows it: is it really gone remotely? Listings can
    // lag behind writes (Drive), so a file uploaded moments ago may be missing from one. Default: yes.
    virtual bool confirmGone(const RemoteEntry &known, QString *error)
    {
        Q_UNUSED(known) Q_UNUSED(error)
        return true;
    }
    // Called after a successful upload (`known` as passed to upload(), `mine` the result). Backends whose uploads
    // can't be conditional (Drive) check here whether another device wrote in between, so their version was replaced
    // by ours: then its bytes go to *theirs and the engine keeps them as a conflict copy. Default: never.
    virtual bool replacedOther(const RemoteEntry &known, const RemoteEntry &mine, QByteArray *theirs, QString *error)
    {
        Q_UNUSED(known) Q_UNUSED(mine) Q_UNUSED(theirs) Q_UNUSED(error)
        return false;
    }
};

// What this device knew about each file after its last sync.
struct FileState {
    QString id, version, sha1, md5;
    qint64 size = -1;
    qint64 mtime = 0; // ms since epoch, local file
};

struct Manifest {
    QString cursor;
    QHash<QString, FileState> files;
    bool load(const QString &path);
    bool save(const QString &path) const;
};

struct Report {
    int uploaded = 0, downloaded = 0, deletedLocal = 0, deletedRemote = 0, conflicts = 0;
    QStringList errors;
    bool ok() const { return errors.isEmpty(); }
    int changes() const { return uploaded + downloaded + deletedLocal + deletedRemote + conflicts; }
};

class Engine
{
public:
    Engine(const QString &localRoot, RemoteBackend *backend, const QString &manifestPath);
    // Where locally deleted files are kept for a while (empty: delete for real). Default: none.
    void setStashDir(const QString &dir) { m_stash = dir; }
    // 7 characters [A-Z0-9] used in conflict copy names (Syncthing's device field).
    void setDeviceTag(const QString &tag) { m_tag = tag; }
    // Refuse a run that would delete more than this share of the synced files (when there are more than 10):
    // a wrong folder or an empty listing must never empty the library.
    void setMaxDeleteShare(double share) { m_maxDeleteShare = share; }

    Report run(const std::function<bool()> &cancelled = {});

    // Files that never sync: importer staging, sync-tool conflict copies, atomic-write temp files, OS clutter.
    static bool excluded(const QString &relPath);
    // "x.page.json" → "x.page.sync-conflict-20261225-101500-DORMERS.json"
    static QString conflictName(const QString &fileName, const QString &tag);

private:
    struct Local {
        bool present = false;
        qint64 size = -1, mtime = 0;
        QString sha1, md5;
    };
    Local scanFile(const QString &rel, const FileState *base) const;
    bool writeLocal(const QString &rel, const QByteArray &data, QString *error) const;
    bool removeLocal(const QString &rel, QString *error) const;
    FileState stateFor(const QString &rel, const RemoteEntry &r, const QByteArray *data) const;

    QString m_root, m_manifestPath, m_stash, m_tag = QStringLiteral("DORMERS");
    RemoteBackend *m_backend;
    double m_maxDeleteShare = 0.5;
};

// A plain folder as the remote (a mounted NAS share, a USB stick, tests). Version = SHA-1 of the content.
class FolderBackend : public RemoteBackend
{
public:
    explicit FolderBackend(const QString &root, bool provideMd5 = true);
    QString name() const override { return QStringLiteral("folder"); }
    bool fetch(const QString &cursor, QList<RemoteEntry> *out, QString *newCursor, bool *full, QString *error) override;
    bool download(const RemoteEntry &entry, QByteArray *data, QString *error) override;
    Put upload(const QString &path, const QByteArray &data, const RemoteEntry &known, RemoteEntry *result,
               QString *error) override;
    Put remove(const RemoteEntry &known, QString *error) override;

private:
    RemoteEntry entryFor(const QString &rel, const QByteArray &data) const;
    QString m_root;
    bool m_md5;
};

// Content hashes as used by the manifest and backends (lowercase hex).
QString sha1Hex(const QByteArray &data);
QString md5Hex(const QByteArray &data);
// Removes now-empty folders from `dir` up to (not including) `root`.
void pruneEmptyDirs(const QString &root, const QString &dir);
}
