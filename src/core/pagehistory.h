// SPDX-License-Identifier: GPL-3.0-or-later
// Page versions: <notebook>/.history/<page id>/<UTC time>.json, each {"format", "page": {…}, "ink": [ … ]}.
// Plain JSON so old versions stay readable without Dormer. A version is taken *before* a save overwrites
// the file, at most once per interval, so history holds "what the page looked like before this editing session".
#pragma once
#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class PageHistory : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // The live page whose versions are listed.
    Q_PROPERTY(QString pagePath READ pagePath WRITE setPagePath NOTIFY pagePathChanged)
    // [{file, time (QDateTime), title, summary}] newest first.
    Q_PROPERTY(QVariantList versions READ versions NOTIFY versionsChanged)
public:
    struct Policy {
        int minutes = 10;  // at most one version per this many minutes
        int keepDays = 0;  // drop versions older than this (0 = never)
    };
    explicit PageHistory(QObject *parent = nullptr);

    QString pagePath() const { return m_pagePath; }
    void setPagePath(const QString &path);
    QVariantList versions() const { return m_versions; }
    Q_INVOKABLE void reload();

    // Folder holding a page's versions.
    static QString historyDir(const QString &pagePath);
    // Copies the page file (+ ink) on disk into a new version, unless one was taken within the interval
    // (or `force`) or nothing changed since the last one. Then thins the folder. Returns the version file or "".
    static QString snapshot(const QString &pagePath, Policy policy, bool force = false);
    // Which versions to delete: everything from today stays; then one per hour (last 7 days), one per day
    // (last 90 days), one per week; nothing older than keepDays (if set).
    static QList<int> thinning(const QList<QDateTime> &timesNewestFirst, const QDateTime &now, int keepDays);
    static void thin(const QString &dir, const QDateTime &now, int keepDays);

    // File sync: a sync tool's conflict copy of a page becomes a version marked "_conflict-<hash>" in the page's
    // history (where it can be previewed, merged or restored), until Library::resolveConflict renames it to
    // a plain version. Same copy → same file name on every device. Returns the version file or "".
    static inline constexpr auto ConflictMark = "_conflict-";
    static QString storeConflict(const QString &copyPath, const QString &notebookRoot, const QJsonObject &page, const QString &label);

Q_SIGNALS:
    void pagePathChanged();
    void versionsChanged();

private:
    QString m_pagePath;
    QVariantList m_versions;
};
