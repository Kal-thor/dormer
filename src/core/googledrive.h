// SPDX-License-Identifier: GPL-3.0-or-later
// Google Drive as a CloudSync remote (Drive API v3), used from the sync worker thread (calls block on a local event
// loop). The access token is refreshed here from the stored refresh token, so nothing has to cross threads.
//
// Layout: the synced root is a folder path under My Drive ("Dormer", or "Dormer/<notebook>" when one notebook syncs on
// its own), or under the hidden app-data folder when the user hides the files. Scope `drive.file` (visible) or
// `drive.appdata` (hidden): Dormer only ever sees files it created itself.
//
// Change detection: the cursor is a Drive changes page token. An unchanged feed costs one request and reports nothing;
// any change triggers a full listing of the app's files (one request per 1000 files), which also covers folder renames
// and moves without keeping a folder map between runs.
//
// Drive has no compare-and-swap upload, so uploads/deletes first read the file's headRevisionId and refuse with
// Conflict if it isn't the one we knew; the tiny window left is caught by the next run's listing.
// Deletes move files to the Drive trash (recoverable there for 30 days).
#pragma once
#include "cloudsync.h"

#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QUrl>
#include <memory>
#include <optional>
#include <utility>

class GoogleDriveBackend : public CloudSync::RemoteBackend
{
public:
    struct Config {
        QString clientId, clientSecret, refreshToken;
        QString rootPath = QStringLiteral("Dormer"); // folder path below My Drive / app data
        bool hidden = false;                          // app-data folder instead of My Drive
        QUrl apiBase = QUrl(QStringLiteral("https://www.googleapis.com"));
        QUrl tokenUrl = QUrl(QStringLiteral("https://oauth2.googleapis.com/token"));
    };
    explicit GoogleDriveBackend(const Config &config);
    ~GoogleDriveBackend() override;

    QString name() const override { return QStringLiteral("Google Drive"); }
    bool fetch(const QString &cursor, QList<CloudSync::RemoteEntry> *out, QString *newCursor, bool *full,
               QString *error) override;
    bool download(const CloudSync::RemoteEntry &entry, QByteArray *data, QString *error) override;
    CloudSync::Put upload(const QString &path, const QByteArray &data, const CloudSync::RemoteEntry &known,
                          CloudSync::RemoteEntry *result, QString *error) override;
    CloudSync::Put remove(const CloudSync::RemoteEntry &known, QString *error) override;
    bool replacedOther(const CloudSync::RemoteEntry &known, const CloudSync::RemoteEntry &mine, QByteArray *theirs,
                       QString *error) override;
    QList<QPair<QString, QByteArray>> takeStrayVersions() override { return std::exchange(m_strays, {}); }

    // The signed-in account ({"email", "name"}), or {} with *error set.
    QJsonObject about(QString *error);
    // True once a refresh came back "invalid_grant": access was revoked, the user has to sign in again.
    bool signedOut() const { return m_signedOut; }
    // True when the last request couldn't reach Google at all (no network).
    bool offline() const { return m_offline; }
    // Folder names directly below the root (for "Download notebooks from Google Drive…").
    QStringList childFolders(QString *error);
    // Moves the synced root folder to the Drive trash (tests clean up with it).
    bool trashRootFolder(QString *error);

    static QString escapeQuery(const QString &s);

private:
    struct Reply {
        int status = 0;
        QByteArray body;
        QByteArray location;
        QString networkError;
        QJsonObject json() const;
    };
    Reply request(const QByteArray &verb, const QUrl &url, const QByteArray &body = {},
                  const QByteArray &contentType = {}, const QList<QPair<QByteArray, QByteArray>> &headers = {});
    Reply send(const QByteArray &verb, const QUrl &url, const QByteArray &body, const QByteArray &contentType,
               const QList<QPair<QByteArray, QByteArray>> &headers, bool auth);
    bool refreshAccessToken(QString *error);
    QUrl api(const QString &path, const QList<QPair<QString, QString>> &query = {}) const;
    QString spaces() const { return m_cfg.hidden ? QStringLiteral("appDataFolder") : QStringLiteral("drive"); }
    static QString describe(const Reply &r);

    bool topId(QString *id, QString *error);
    // Folder id for a path relative to the synced root ("" = the root itself); create = make missing folders.
    bool folderId(const QString &relDir, bool create, QString *id, QString *error);
    bool listAll(QList<QJsonObject> *files, QString *error);
    bool currentRevision(const QString &id, QString *rev, bool *gone, QString *error);
    CloudSync::RemoteEntry entryFrom(const QString &path, const QJsonObject &f) const;
    void mergeTwinFolders(const QHash<QString, std::optional<QString>> &pathOf, const QHash<QString, QString> &oldest,
                          const QHash<QString, QJsonObject> &folders, const QList<QJsonObject> &files);
public:
    bool confirmGone(const CloudSync::RemoteEntry &known, QString *error) override;
private:

    Config m_cfg;
    std::unique_ptr<QNetworkAccessManager> m_nam;
    QString m_accessToken;
    qint64 m_tokenExpiry = 0;
    bool m_signedOut = false;
    bool m_offline = false;
    QHash<QString, QString> m_folders;   // relative dir ("" = root) → folder id
    QList<QPair<QString, QByteArray>> m_strays; // folded duplicates from the last fetch
};
