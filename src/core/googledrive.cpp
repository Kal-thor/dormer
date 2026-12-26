// SPDX-License-Identifier: GPL-3.0-or-later
#include "googledrive.h"

#include <QDateTime>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QThread>
#include <QTimer>
#include <QUrlQuery>
#include <QSet>

#include <algorithm>
#include <functional>
#include <optional>

using namespace Qt::StringLiterals;
using CloudSync::Put;
using CloudSync::RemoteEntry;

namespace {
constexpr auto FolderMime = "application/vnd.google-apps.folder";
constexpr auto FileFields = "id,name,mimeType,parents,md5Checksum,headRevisionId,size,modifiedTime,createdTime,trashed";
constexpr qint64 SimpleUploadLimit = 5 * 1024 * 1024; // larger files use a resumable upload

QString parentDir(const QString &rel)
{
    const int slash = rel.lastIndexOf(u'/');
    return slash < 0 ? QString() : rel.left(slash);
}

QString baseName(const QString &rel)
{
    return rel.mid(rel.lastIndexOf(u'/') + 1);
}

QByteArray mimeFor(const QString &name)
{
    if (name.endsWith(u".json"_s))
        return "application/json";
    return "application/octet-stream";
}
} // namespace

GoogleDriveBackend::GoogleDriveBackend(const Config &config)
    : m_cfg(config)
    , m_nam(std::make_unique<QNetworkAccessManager>())
{
}

GoogleDriveBackend::~GoogleDriveBackend() = default;

QJsonObject GoogleDriveBackend::Reply::json() const
{
    return QJsonDocument::fromJson(body).object();
}

QString GoogleDriveBackend::escapeQuery(const QString &s)
{
    QString out = s;
    out.replace(u'\\', u"\\\\"_s);
    out.replace(u'\'', u"\\'"_s);
    return out;
}

QString GoogleDriveBackend::describe(const Reply &r)
{
    if (r.status == 0)
        return r.networkError.isEmpty() ? u"no connection"_s : r.networkError;
    const QJsonObject e = r.json().value(u"error"_s).toObject();
    const QString msg = e.value(u"message"_s).toString();
    return u"HTTP %1%2"_s.arg(r.status).arg(msg.isEmpty() ? QString() : u": "_s + msg);
}

QUrl GoogleDriveBackend::api(const QString &path, const QList<QPair<QString, QString>> &query) const
{
    QUrl url = m_cfg.apiBase;
    url.setPath(path);
    QUrlQuery q;
    for (const auto &[k, v] : query)
        q.addQueryItem(k, QString::fromLatin1(QUrl::toPercentEncoding(v)));
    url.setQuery(q);
    return url;
}

GoogleDriveBackend::Reply GoogleDriveBackend::send(const QByteArray &verb, const QUrl &url, const QByteArray &body,
                                                   const QByteArray &contentType,
                                                   const QList<QPair<QByteArray, QByteArray>> &headers, bool auth)
{
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArrayLiteral("Dormer"));
    if (!contentType.isEmpty())
        req.setHeader(QNetworkRequest::ContentTypeHeader, contentType);
    if (auth)
        req.setRawHeader("Authorization", "Bearer " + m_accessToken.toLatin1());
    for (const auto &[k, v] : headers)
        req.setRawHeader(k, v);
    req.setTransferTimeout(120000);

    QNetworkReply *reply = m_nam->sendCustomRequest(req, verb, body);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    Reply r;
    r.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    r.body = reply->readAll();
    r.location = reply->rawHeader("Location");
    if (reply->error() != QNetworkReply::NoError && r.status == 0)
        r.networkError = reply->errorString();
    m_offline = r.status == 0;
    reply->deleteLater();
    return r;
}

bool GoogleDriveBackend::refreshAccessToken(QString *error)
{
    if (m_cfg.refreshToken.isEmpty()) {
        m_signedOut = true;
        if (error)
            *error = u"not signed in"_s;
        return false;
    }
    QUrlQuery form;
    form.addQueryItem(u"client_id"_s, m_cfg.clientId);
    if (!m_cfg.clientSecret.isEmpty())
        form.addQueryItem(u"client_secret"_s, m_cfg.clientSecret);
    form.addQueryItem(u"refresh_token"_s, QString::fromLatin1(QUrl::toPercentEncoding(m_cfg.refreshToken)));
    form.addQueryItem(u"grant_type"_s, u"refresh_token"_s);
    const Reply r = send("POST", m_cfg.tokenUrl, form.query(QUrl::FullyEncoded).toLatin1(),
                         "application/x-www-form-urlencoded", {}, false);
    const QJsonObject o = r.json();
    if (r.status == 200 && o.contains(u"access_token"_s)) {
        m_accessToken = o.value(u"access_token"_s).toString();
        m_tokenExpiry = QDateTime::currentSecsSinceEpoch() + o.value(u"expires_in"_s).toInt(3600) - 60;
        return true;
    }
    if (o.value(u"error"_s).toString() == u"invalid_grant"_s)
        m_signedOut = true;
    if (error)
        *error = m_signedOut ? u"Google access was revoked or expired; sign in again"_s
                             : u"can't refresh the Google token (%1)"_s.arg(describe(r));
    return false;
}

GoogleDriveBackend::Reply GoogleDriveBackend::request(const QByteArray &verb, const QUrl &url, const QByteArray &body,
                                                      const QByteArray &contentType,
                                                      const QList<QPair<QByteArray, QByteArray>> &headers)
{
    bool refreshed = false;
    int networkFailures = 0;
    for (int attempt = 0;; ++attempt) {
        if (m_accessToken.isEmpty() || QDateTime::currentSecsSinceEpoch() >= m_tokenExpiry) {
            QString err;
            if (!refreshAccessToken(&err)) {
                Reply r;
                r.networkError = err;
                return r;
            }
        }
        Reply r = send(verb, url, body, contentType, headers, true);
        if (r.status == 401 && !refreshed) {
            refreshed = true;
            m_accessToken.clear();
            continue;
        }
        const bool network = r.status == 0;
        const bool rateLimited = r.status == 429
            || (r.status == 403 && (r.body.contains("ateLimitExceeded") || r.body.contains("backendError")));
        const bool transient = network || rateLimited || r.status >= 500;
        if (network)
            ++networkFailures;
        if (transient && attempt < 5 && networkFailures <= 2) {
            QThread::msleep(std::min(500 << attempt, 16000));
            continue;
        }
        return r;
    }
}

bool GoogleDriveBackend::topId(QString *id, QString *)
{
    // Aliases, not ids: with drive.file the app may not read My Drive's own metadata (files/root is a 404), but
    // "'root' in parents" queries and parents: ["root"] work. Listings only need the synced root folder's real id.
    *id = m_cfg.hidden ? u"appDataFolder"_s : u"root"_s;
    return true;
}

bool GoogleDriveBackend::folderId(const QString &relDir, bool create, QString *id, QString *error)
{
    if (const auto it = m_folders.constFind(relDir); it != m_folders.cend()) {
        *id = it.value();
        return true;
    }
    // the parent first: the synced root starts from My Drive / app data and walks rootPath
    QString parent;
    QStringList names;
    if (relDir.isEmpty()) {
        if (!topId(&parent, error))
            return false;
        names = m_cfg.rootPath.split(u'/', Qt::SkipEmptyParts);
    } else {
        if (!folderId(parentDir(relDir), create, &parent, error))
            return false;
        names = {baseName(relDir)};
    }
    for (const QString &name : std::as_const(names)) {
        if (parent.isEmpty())
            break;
        const QString q = u"name = '%1' and '%2' in parents and mimeType = '%3' and trashed = false"_s.arg(
            escapeQuery(name), parent, QLatin1StringView(FolderMime));
        const Reply r = request("GET", api(u"/drive/v3/files"_s, {{u"q"_s, q}, {u"spaces"_s, spaces()},
                                                                 {u"orderBy"_s, u"createdTime"_s},
                                                                 {u"fields"_s, u"files(id)"_s}}));
        if (r.status != 200) {
            if (error)
                *error = describe(r);
            return false;
        }
        const QJsonArray found = r.json().value(u"files"_s).toArray();
        if (!found.isEmpty()) {
            parent = found.first().toObject().value(u"id"_s).toString();
            continue;
        }
        if (!create) {
            parent.clear();
            break;
        }
        const QJsonObject meta{{u"name"_s, name}, {u"mimeType"_s, QLatin1StringView(FolderMime)},
                               {u"parents"_s, QJsonArray{parent}}};
        const Reply c = request("POST", api(u"/drive/v3/files"_s, {{u"fields"_s, u"id"_s}}),
                                QJsonDocument(meta).toJson(QJsonDocument::Compact), "application/json");
        if (c.status != 200) {
            if (error)
                *error = u"can't create folder %1: %2"_s.arg(name, describe(c));
            return false;
        }
        const QString created = c.json().value(u"id"_s).toString();
        // Another device may have made the same folder at the same moment (Drive allows two folders with one name).
        // Listings merge such twins by path, so nothing is lost; new files go into the oldest. Never trash the
        // extra one: the other device may already have put files in it.
        const Reply again = request("GET", api(u"/drive/v3/files"_s, {{u"q"_s, q}, {u"spaces"_s, spaces()},
                                                                     {u"orderBy"_s, u"createdTime"_s},
                                                                     {u"fields"_s, u"files(id)"_s}}));
        const QJsonArray all = again.json().value(u"files"_s).toArray();
        parent = again.status == 200 && !all.isEmpty() ? all.first().toObject().value(u"id"_s).toString() : created;
    }
    if (!parent.isEmpty())
        m_folders.insert(relDir, parent);
    *id = parent;
    return true;
}

bool GoogleDriveBackend::listAll(QList<QJsonObject> *files, QString *error)
{
    files->clear();
    QString page;
    do {
        QList<QPair<QString, QString>> q{{u"q"_s, u"trashed = false"_s},
                                         {u"spaces"_s, spaces()},
                                         {u"pageSize"_s, u"1000"_s},
                                         {u"fields"_s, u"nextPageToken,files(%1)"_s.arg(QLatin1StringView(FileFields))}};
        if (!page.isEmpty())
            q.append({u"pageToken"_s, page});
        const Reply r = request("GET", api(u"/drive/v3/files"_s, q));
        if (r.status != 200) {
            if (error)
                *error = describe(r);
            return false;
        }
        const QJsonObject o = r.json();
        for (const QJsonValue &v : o.value(u"files"_s).toArray())
            files->append(v.toObject());
        page = o.value(u"nextPageToken"_s).toString();
    } while (!page.isEmpty());
    return true;
}

RemoteEntry GoogleDriveBackend::entryFrom(const QString &path, const QJsonObject &f) const
{
    RemoteEntry e;
    e.path = path;
    e.id = f.value(u"id"_s).toString();
    e.md5 = f.value(u"md5Checksum"_s).toString();
    // The content hash is the version: when two uploads race, Drive can report the same headRevisionId to both.
    e.version = e.md5.isEmpty() ? f.value(u"headRevisionId"_s).toString() : e.md5;
    e.size = f.value(u"size"_s).toString().toLongLong();
    return e;
}

bool GoogleDriveBackend::fetch(const QString &cursor, QList<RemoteEntry> *out, QString *newCursor, bool *full,
                               QString *error)
{
    out->clear();
    *full = false;
    if (!cursor.isEmpty()) {
        QString token = cursor;
        bool any = false, valid = true;
        while (true) {
            const Reply r = request("GET", api(u"/drive/v3/changes"_s,
                                               {{u"pageToken"_s, token}, {u"spaces"_s, spaces()},
                                                {u"pageSize"_s, u"1000"_s}, {u"includeRemoved"_s, u"true"_s},
                                                {u"fields"_s, u"nextPageToken,newStartPageToken,changes(fileId)"_s}}));
            if (r.status == 400 || r.status == 404) {
                valid = false; // an expired token: start over with a full listing
                break;
            }
            if (r.status != 200) {
                if (error)
                    *error = describe(r);
                return false;
            }
            const QJsonObject o = r.json();
            any = any || !o.value(u"changes"_s).toArray().isEmpty();
            if (o.contains(u"nextPageToken"_s)) {
                token = o.value(u"nextPageToken"_s).toString();
                continue;
            }
            *newCursor = o.value(u"newStartPageToken"_s).toString();
            break;
        }
        if (valid && !any)
            return true; // nothing changed remotely: no listing needed
        if (!valid)
            newCursor->clear();
    }
    if (newCursor->isEmpty()) {
        // taken before the listing: anything changing meanwhile shows up in the next feed
        const Reply r = request("GET", api(u"/drive/v3/changes/startPageToken"_s, {{u"fields"_s, u"startPageToken"_s}}));
        if (r.status != 200) {
            if (error)
                *error = describe(r);
            return false;
        }
        *newCursor = r.json().value(u"startPageToken"_s).toString();
    }
    QString root;
    if (!folderId(QString(), false, &root, error))
        return false;
    *full = true;
    if (root.isEmpty())
        return true; // nothing synced yet: an empty remote

    QList<QJsonObject> files;
    if (!listAll(&files, error))
        return false;
    QHash<QString, QJsonObject> folders;
    for (const QJsonObject &f : std::as_const(files))
        if (f.value(u"mimeType"_s).toString() == QLatin1StringView(FolderMime))
            folders.insert(f.value(u"id"_s).toString(), f);
    // relative path of a folder ("" for the root), or nullopt when it isn't inside the root
    QHash<QString, std::optional<QString>> pathOf;
    pathOf.insert(root, QString());
    // Twins of the root (two devices created it at the same moment) count as the root too. The top is only known
    // by alias ("root"/"appDataFolder"), so find its real id by walking up from the root we resolved, then collect
    // every folder along rootPath level by level.
    {
        const QStringList names = m_cfg.rootPath.split(u'/', Qt::SkipEmptyParts);
        QString realTop = root;
        for (int i = 0; i < names.size(); ++i) {
            const QJsonArray parents = folders.value(realTop).value(u"parents"_s).toArray();
            realTop = parents.isEmpty() ? QString() : parents.first().toString();
        }
        QSet<QString> level{realTop};
        for (const QString &name : names) {
            QSet<QString> next;
            for (const QJsonObject &f : std::as_const(folders)) {
                const QJsonArray parents = f.value(u"parents"_s).toArray();
                if (f.value(u"name"_s).toString() == name && !parents.isEmpty() && level.contains(parents.first().toString()))
                    next.insert(f.value(u"id"_s).toString());
            }
            level = next;
        }
        if (!realTop.isEmpty())
            for (const QString &id : std::as_const(level))
                pathOf.insert(id, QString());
    }
    std::function<std::optional<QString>(const QString &, int)> dirPath = [&](const QString &id, int depth) -> std::optional<QString> {
        if (const auto it = pathOf.constFind(id); it != pathOf.cend())
            return it.value();
        const auto f = folders.constFind(id);
        if (f == folders.cend() || depth > 64)
            return std::nullopt;
        const QJsonArray parents = f->value(u"parents"_s).toArray();
        const std::optional<QString> up = parents.isEmpty() ? std::nullopt : dirPath(parents.first().toString(), depth + 1);
        std::optional<QString> p;
        if (up)
            p = (up->isEmpty() ? QString() : *up + u'/') + f->value(u"name"_s).toString();
        pathOf.insert(id, p);
        return p;
    };
    QHash<QString, QList<QJsonObject>> byPath;
    for (const QJsonObject &f : std::as_const(files)) {
        const QString mime = f.value(u"mimeType"_s).toString();
        if (mime.startsWith(u"application/vnd.google-apps."_s))
            continue; // folders, and Google Docs (not downloadable as files)
        const QJsonArray parents = f.value(u"parents"_s).toArray();
        if (parents.isEmpty())
            continue;
        const std::optional<QString> dir = dirPath(parents.first().toString(), 0);
        if (!dir)
            continue; // outside the synced root
        const QString path = (dir->isEmpty() ? QString() : *dir + u'/') + f.value(u"name"_s).toString();
        byPath[path].append(f);
    }
    // folders by path; with duplicates (made at the same moment on two devices) new files go into the oldest
    QHash<QString, QString> oldest;
    for (auto it = pathOf.cbegin(); it != pathOf.cend(); ++it) {
        if (!it.value())
            continue;
        const auto prev = oldest.constFind(*it.value());
        if (prev == oldest.cend()
            || folders.value(it.key()).value(u"createdTime"_s).toString() < folders.value(prev.value()).value(u"createdTime"_s).toString())
            oldest.insert(*it.value(), it.key());
    }
    oldest.insert(QString(), root);
    for (auto it = oldest.cbegin(); it != oldest.cend(); ++it)
        m_folders.insert(it.key(), it.value());
    mergeTwinFolders(pathOf, oldest, folders, files);
    // Drive allows several files with one name (two devices creating it at once, or in twin folders). Every device
    // keeps the oldest (created first, then by id), so no two devices ever trash each other's copy; the others are
    // downloaded (kept by the engine as conflict copies if they differ) and then trashed.
    for (auto it = byPath.begin(); it != byPath.end(); ++it) {
        QList<QJsonObject> &copies = it.value();
        std::sort(copies.begin(), copies.end(), [](const QJsonObject &a, const QJsonObject &b) {
            const QString ca = a.value(u"createdTime"_s).toString(), cb = b.value(u"createdTime"_s).toString();
            return ca != cb ? ca < cb : a.value(u"id"_s).toString() < b.value(u"id"_s).toString();
        });
        const QString keptMd5 = copies.first().value(u"md5Checksum"_s).toString();
        for (int i = 1; i < copies.size(); ++i) {
            const RemoteEntry extra = entryFrom(it.key(), copies.at(i));
            if (extra.md5 != keptMd5) {
                QByteArray bytes;
                if (!download(extra, &bytes, error))
                    return false; // try again next time rather than trash something unread
                m_strays.append({it.key(), bytes});
            }
            request("PATCH", api(u"/drive/v3/files/%1"_s.arg(extra.id), {{u"fields"_s, u"id"_s}}), R"({"trashed":true})",
                    "application/json");
        }
        out->append(entryFrom(it.key(), copies.first()));
    }
    return true;
}

void GoogleDriveBackend::mergeTwinFolders(const QHash<QString, std::optional<QString>> &pathOf,
                                          const QHash<QString, QString> &oldest, const QHash<QString, QJsonObject> &folders,
                                          const QList<QJsonObject> &files)
{
    // Twin folders (same path, made by two devices at once) are tidied for people browsing Drive: everything in a
    // twin moves into the oldest, which every device agrees on, so moves never fight. Twins are never trashed: the
    // listing lags behind writes, so a file that just arrived in one would go to the trash with it.
    for (auto it = pathOf.cbegin(); it != pathOf.cend(); ++it) {
        if (!it.value())
            continue; // outside the synced root
        const QString target = oldest.value(*it.value()); // "" → the root found by folderId (the oldest)
        const QString twin = it.key();
        if (target.isEmpty() || twin == target)
            continue;
        for (const QJsonObject &f : files) {
            const QJsonArray parents = f.value(u"parents"_s).toArray();
            if (parents.isEmpty() || parents.first().toString() != twin)
                continue;
            request("PATCH", api(u"/drive/v3/files/%1"_s.arg(f.value(u"id"_s).toString()),
                                 {{u"addParents"_s, target}, {u"removeParents"_s, twin}, {u"fields"_s, u"id"_s}}),
                    "{}", "application/json");
        }
    }
}

bool GoogleDriveBackend::confirmGone(const RemoteEntry &known, QString *error)
{
    if (known.id.isEmpty())
        return true;
    const Reply r = request("GET", api(u"/drive/v3/files/%1"_s.arg(known.id), {{u"fields"_s, u"trashed,parents"_s}}));
    if (r.status == 404)
        return true;
    if (r.status != 200) {
        if (error)
            *error = describe(r);
        return false; // can't tell: keep the local file
    }
    const QJsonObject o = r.json();
    if (o.value(u"trashed"_s).toBool())
        return true;
    // a file in a trashed folder still says trashed: false
    const QJsonArray parents = o.value(u"parents"_s).toArray();
    if (!parents.isEmpty()) {
        const Reply p = request("GET", api(u"/drive/v3/files/%1"_s.arg(parents.first().toString()), {{u"fields"_s, u"trashed"_s}}));
        if (p.status == 200 && p.json().value(u"trashed"_s).toBool())
            return true;
    }
    return false; // still there: the listing was just behind
}

bool GoogleDriveBackend::download(const RemoteEntry &entry, QByteArray *data, QString *error)
{
    const Reply r = request("GET", api(u"/drive/v3/files/%1"_s.arg(entry.id), {{u"alt"_s, u"media"_s}}));
    if (r.status != 200) {
        if (error)
            *error = u"download failed: %1"_s.arg(describe(r));
        return false;
    }
    *data = r.body;
    return true;
}

bool GoogleDriveBackend::currentRevision(const QString &id, QString *rev, bool *gone, QString *error)
{
    const Reply r = request("GET", api(u"/drive/v3/files/%1"_s.arg(id), {{u"fields"_s, u"headRevisionId,md5Checksum,trashed"_s}}));
    *gone = false;
    if (r.status == 404) {
        *gone = true;
        return true;
    }
    if (r.status != 200) {
        if (error)
            *error = describe(r);
        return false;
    }
    const QJsonObject o = r.json();
    *gone = o.value(u"trashed"_s).toBool();
    *rev = o.value(u"md5Checksum"_s).toString();
    if (rev->isEmpty())
        *rev = o.value(u"headRevisionId"_s).toString();
    return true;
}

Put GoogleDriveBackend::upload(const QString &path, const QByteArray &data, const RemoteEntry &known,
                               RemoteEntry *result, QString *error)
{
    const QString name = baseName(path);
    const QString fields = QLatin1StringView(FileFields);
    QJsonObject meta;
    QString fileId;
    if (!known.id.isEmpty()) {
        QString rev;
        bool gone;
        if (!currentRevision(known.id, &rev, &gone, error))
            return Put::Error;
        if (gone || rev != known.version)
            return Put::Conflict;
        fileId = known.id;
    } else {
        QString parent;
        if (!folderId(parentDir(path), true, &parent, error))
            return Put::Error;
        const QString q = u"name = '%1' and '%2' in parents and trashed = false and mimeType != '%3'"_s.arg(
            escapeQuery(name), parent, QLatin1StringView(FolderMime));
        const Reply r = request("GET", api(u"/drive/v3/files"_s, {{u"q"_s, q}, {u"spaces"_s, spaces()}, {u"fields"_s, u"files(id)"_s}}));
        if (r.status != 200) {
            if (error)
                *error = describe(r);
            return Put::Error;
        }
        if (!r.json().value(u"files"_s).toArray().isEmpty())
            return Put::Conflict; // someone else created it meanwhile
        meta = QJsonObject{{u"name"_s, name}, {u"parents"_s, QJsonArray{parent}}};
    }

    Reply r;
    const QByteArray mime = mimeFor(name);
    if (data.size() <= SimpleUploadLimit) {
        if (!fileId.isEmpty()) {
            r = request("PATCH", api(u"/upload/drive/v3/files/%1"_s.arg(fileId), {{u"uploadType"_s, u"media"_s}, {u"fields"_s, fields}}),
                        data, mime);
        } else {
            const QByteArray boundary = "dormer-" + QByteArray::number(QDateTime::currentMSecsSinceEpoch());
            QByteArray body;
            body += "--" + boundary + "\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n";
            body += QJsonDocument(meta).toJson(QJsonDocument::Compact);
            body += "\r\n--" + boundary + "\r\nContent-Type: " + mime + "\r\n\r\n";
            body += data;
            body += "\r\n--" + boundary + "--\r\n";
            r = request("POST", api(u"/upload/drive/v3/files"_s, {{u"uploadType"_s, u"multipart"_s}, {u"fields"_s, fields}}),
                        body, "multipart/related; boundary=" + boundary);
        }
    } else {
        // resumable: open a session, then send the bytes in one PUT
        const QUrl start = fileId.isEmpty()
            ? api(u"/upload/drive/v3/files"_s, {{u"uploadType"_s, u"resumable"_s}, {u"fields"_s, fields}})
            : api(u"/upload/drive/v3/files/%1"_s.arg(fileId), {{u"uploadType"_s, u"resumable"_s}, {u"fields"_s, fields}});
        const Reply s = request(fileId.isEmpty() ? "POST" : "PATCH", start, QJsonDocument(meta).toJson(QJsonDocument::Compact),
                                "application/json; charset=UTF-8",
                                {{"X-Upload-Content-Type", mime}, {"X-Upload-Content-Length", QByteArray::number(data.size())}});
        if (s.status != 200 || s.location.isEmpty()) {
            if (error)
                *error = u"upload failed: %1"_s.arg(describe(s));
            return Put::Error;
        }
        r = request("PUT", QUrl(QString::fromLatin1(s.location)), data, mime);
    }
    if (r.status != 200) {
        if (error)
            *error = u"upload failed: %1"_s.arg(describe(r));
        return Put::Error;
    }
    *result = entryFrom(path, r.json());
    return Put::Ok;
}

Put GoogleDriveBackend::remove(const RemoteEntry &known, QString *error)
{
    QString rev;
    bool gone;
    if (!currentRevision(known.id, &rev, &gone, error))
        return Put::Error;
    if (gone)
        return Put::Ok;
    if (rev != known.version)
        return Put::Conflict;
    const Reply r = request("PATCH", api(u"/drive/v3/files/%1"_s.arg(known.id), {{u"fields"_s, u"id"_s}}),
                            R"({"trashed":true})", "application/json");
    if (r.status != 200) {
        if (error)
            *error = u"delete failed: %1"_s.arg(describe(r));
        return Put::Error;
    }
    return Put::Ok;
}

bool GoogleDriveBackend::trashRootFolder(QString *error)
{
    QString root;
    if (!folderId(QString(), false, &root, error))
        return false;
    if (root.isEmpty())
        return true;
    const Reply r = request("PATCH", api(u"/drive/v3/files/%1"_s.arg(root), {{u"fields"_s, u"id"_s}}), R"({"trashed":true})",
                            "application/json");
    if (r.status != 200) {
        if (error)
            *error = describe(r);
        return false;
    }
    m_folders.clear();
    return true;
}

bool GoogleDriveBackend::replacedOther(const RemoteEntry &known, const RemoteEntry &mine, QByteArray *theirs,
                                       QString *error)
{
    if (known.id.isEmpty())
        return false; // a new file: duplicates made at the same moment are folded by the next listing (fetch)
    // An update: every revision since the one we started from (by content: known.md5) should be either that
    // content or ours. Anything else is another device's write that ours replaced.
    const Reply r = request("GET", api(u"/drive/v3/files/%1/revisions"_s.arg(mine.id),
                                       {{u"fields"_s, u"revisions(id,md5Checksum)"_s}, {u"pageSize"_s, u"1000"_s}}));
    if (r.status != 200)
        return false; // can't tell; the next listing still catches later changes
    const QJsonArray revs = r.json().value(u"revisions"_s).toArray();
    const QString baseMd5 = known.md5.isEmpty() ? known.version : known.md5;
    int baseAt = -1;
    for (int i = 0; i < revs.size(); ++i)
        if (revs.at(i).toObject().value(u"md5Checksum"_s).toString() == baseMd5)
            baseAt = i; // the latest revision with the content we started from
    if (baseAt < 0)
        return false; // pruned or unknown: nothing to compare with
    QString other;
    for (int i = baseAt + 1; i < revs.size(); ++i) {
        const QJsonObject rev = revs.at(i).toObject();
        const QString md5 = rev.value(u"md5Checksum"_s).toString();
        if (md5 != baseMd5 && md5 != mine.md5)
            other = rev.value(u"id"_s).toString(); // the newest foreign one
    }
    if (other.isEmpty())
        return false;
    const Reply d = request("GET", api(u"/drive/v3/files/%1/revisions/%2"_s.arg(mine.id, other), {{u"alt"_s, u"media"_s}}));
    if (d.status != 200) {
        if (error)
            *error = u"can't fetch the version another device wrote: %1"_s.arg(describe(d));
        return false;
    }
    *theirs = d.body;
    return true;
}

QJsonObject GoogleDriveBackend::about(QString *error)
{
    const Reply r = request("GET", api(u"/drive/v3/about"_s, {{u"fields"_s, u"user(emailAddress,displayName)"_s}}));
    if (r.status != 200) {
        if (error)
            *error = describe(r);
        return {};
    }
    const QJsonObject u = r.json().value(u"user"_s).toObject();
    return {{u"email"_s, u.value(u"emailAddress"_s)}, {u"name"_s, u.value(u"displayName"_s)}};
}

QStringList GoogleDriveBackend::childFolders(QString *error)
{
    QString root;
    if (!folderId(QString(), false, &root, error) || root.isEmpty())
        return {};
    const QString q = u"'%1' in parents and mimeType = '%2' and trashed = false"_s.arg(root, QLatin1StringView(FolderMime));
    const Reply r = request("GET", api(u"/drive/v3/files"_s, {{u"q"_s, q}, {u"spaces"_s, spaces()}, {u"fields"_s, u"files(name)"_s}}));
    if (r.status != 200) {
        if (error)
            *error = describe(r);
        return {};
    }
    QStringList out;
    for (const QJsonValue &v : r.json().value(u"files"_s).toArray())
        out << v.toObject().value(u"name"_s).toString();
    out.sort(Qt::CaseInsensitive);
    return out;
}
