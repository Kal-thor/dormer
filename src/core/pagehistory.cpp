// SPDX-License-Identifier: GPL-3.0-or-later
#include "pagehistory.h"
#include "searchindex.h"
#include "storage.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

using namespace Qt::StringLiterals;

namespace {
const auto TimeFormat = u"yyyyMMdd'T'HHmmss'Z'"_s;

QDateTime timeOfFile(const QString &name)
{
    QDateTime t = QDateTime::fromString(name.left(16), TimeFormat);
    t.setTimeZone(QTimeZone::UTC);
    return t;
}

// What makes two versions "the same": content, not timestamps.
QByteArray contentKey(const QJsonObject &page, const QJsonArray &ink)
{
    QJsonObject k;
    k.insert(u"title"_s, page.value(u"title"_s));
    k.insert(u"objects"_s, page.value(u"objects"_s));
    k.insert(u"background"_s, page.value(u"background"_s));
    k.insert(u"titleStyle"_s, page.value(u"titleStyle"_s));
    k.insert(u"ink"_s, ink);
    return QJsonDocument(k).toJson(QJsonDocument::Compact);
}

QJsonArray readInkArray(const QString &pagePath)
{
    QJsonArray ink;
    QFile f(Storage::inkPathFor(pagePath));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n'))
            if (!line.trimmed().isEmpty())
                ink.append(QJsonDocument::fromJson(line).object());
    return ink;
}

QStringList versionFiles(const QString &dir)
{
    // names are UTC timestamps: sorting by name = by time; newest first
    return QDir(dir).entryList({u"*.json"_s}, QDir::Files, QDir::Name | QDir::Reversed);
}
} // namespace

PageHistory::PageHistory(QObject *parent)
    : QObject(parent)
{
}

void PageHistory::setPagePath(const QString &path)
{
    if (path == m_pagePath)
        return;
    m_pagePath = path;
    Q_EMIT pagePathChanged();
    reload();
}

QString PageHistory::historyDir(const QString &pagePath)
{
    const QString id = Storage::readJson(pagePath).value(u"id"_s).toString();
    if (id.isEmpty())
        return {};
    return Storage::notebookRootFor(pagePath) + u"/.history/"_s + id;
}

QString PageHistory::snapshot(const QString &pagePath, Policy policy, bool force)
{
    bool ok = false;
    const QJsonObject page = Storage::readJson(pagePath, &ok);
    if (!ok)
        return {}; // brand-new page: nothing on disk yet
    const QString dir = historyDir(pagePath);
    if (dir.isEmpty())
        return {};
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QStringList existing = versionFiles(dir);
    const QJsonArray ink = readInkArray(pagePath);
    if (!existing.isEmpty()) {
        const QDateTime newestTime = QFileInfo(dir + u'/' + existing.first()).lastModified().toUTC();
        if (!force && newestTime.secsTo(now) < qint64(policy.minutes) * 60)
            return {};
        const QJsonObject newest = Storage::readJson(dir + u'/' + existing.first());
        if (contentKey(newest.value(u"page"_s).toObject(), newest.value(u"ink"_s).toArray()) == contentKey(page, ink))
            return {}; // unchanged since the last version
    }
    // Name it after when that content was saved (the page's own "modified"), so the list reads naturally.
    QDateTime when = QDateTime::fromString(page.value(u"modified"_s).toString(), Qt::ISODateWithMs).toUTC();
    if (!when.isValid() || when > now)
        when = now;
    QDir().mkpath(dir);
    QString name = when.toString(TimeFormat);
    QString file = dir + u'/' + name + u".json"_s;
    for (int n = 1; QFile::exists(file); ++n)
        file = dir + u'/' + name + u'_' + QString::number(n) + u".json"_s; // '_' sorts after '.', so name order = time order
    QJsonObject snap;
    snap.insert(u"format"_s, u"dormer-version/1"_s);
    snap.insert(u"page"_s, page);
    if (!ink.isEmpty())
        snap.insert(u"ink"_s, ink);
    if (!Storage::writeJson(file, snap))
        return {};
    thin(dir, now, policy.keepDays);
    return file;
}

QList<int> PageHistory::thinning(const QList<QDateTime> &times, const QDateTime &now, int keepDays)
{
    QList<int> drop;
    QSet<qint64> seen; // bucket ids already holding a (newer) version
    for (int i = 0; i < times.size(); ++i) {
        const qint64 age = times.at(i).secsTo(now);
        if (keepDays > 0 && age > qint64(keepDays) * 86400) {
            drop << i;
            continue;
        }
        qint64 bucket;
        if (age < 86400)
            continue; // the last 24 hours: keep everything
        else if (age < 7 * 86400)
            bucket = 1'000'000'000LL + times.at(i).toSecsSinceEpoch() / 3600; // hourly
        else if (age < 90 * 86400)
            bucket = 2'000'000'000LL + times.at(i).toSecsSinceEpoch() / 86400; // daily
        else
            bucket = 3'000'000'000LL + times.at(i).toSecsSinceEpoch() / (7 * 86400); // weekly
        if (seen.contains(bucket))
            drop << i;
        else
            seen.insert(bucket);
    }
    return drop;
}

QString PageHistory::storeConflict(const QString &copyPath, const QString &notebookRoot, const QJsonObject &page, const QString &label)
{
    QFile f(copyPath);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha1).toHex().left(10));
    const QString id = page.value(u"id"_s).toString();
    QDateTime when = QDateTime::fromString(page.value(u"modified"_s).toString(), Qt::ISODateWithMs).toUTC();
    if (!when.isValid())
        when = QFileInfo(copyPath).lastModified().toUTC();
    const QString dir = notebookRoot + u"/.history/"_s + id;
    QDir().mkpath(dir);
    const QString file = dir + u'/' + when.toString(TimeFormat) + QLatin1String(ConflictMark) + hash + u".json"_s;
    if (QFile::exists(file) || QFile::exists(QString(file).replace(QLatin1String(ConflictMark), u"_synced-"_s)))
        return file; // another device got there first
    QJsonObject snap;
    snap.insert(u"format"_s, u"dormer-version/1"_s);
    snap.insert(u"page"_s, page);
    snap.insert(u"conflict"_s, QJsonObject{{u"file"_s, QFileInfo(copyPath).fileName()}, {u"label"_s, label}});
    return Storage::writeJson(file, snap) ? file : QString();
}

void PageHistory::thin(const QString &dir, const QDateTime &now, int keepDays)
{
    QStringList files = versionFiles(dir);
    // conflicts waiting for a decision are never thinned away
    files.removeIf([](const QString &f) { return f.contains(QLatin1String(ConflictMark)); });
    QList<QDateTime> times;
    for (const QString &f : files)
        times << timeOfFile(f);
    for (int i : thinning(times, now, keepDays))
        QFile::remove(dir + u'/' + files.at(i));
}

void PageHistory::reload()
{
    m_versions.clear();
    const QString dir = m_pagePath.isEmpty() ? QString() : historyDir(m_pagePath);
    if (!dir.isEmpty()) {
        for (const QString &f : versionFiles(dir)) {
            const QJsonObject snap = Storage::readJson(dir + u'/' + f);
            const QJsonObject page = snap.value(u"page"_s).toObject();
            const QString text = SearchIndex::pageText(page).simplified();
            const int objects = page.value(u"objects"_s).toArray().size();
            const int strokes = snap.value(u"ink"_s).toArray().size();
            m_versions << QVariantMap{
                {u"file"_s, QString(dir + u'/' + f)},
                {u"time"_s, timeOfFile(f).toLocalTime()},
                {u"title"_s, page.value(u"title"_s).toString()},
                {u"preview"_s, text.left(140)},
                {u"objects"_s, objects},
                {u"strokes"_s, strokes},
                {u"fromSync"_s, snap.contains(u"conflict"_s)},
            };
        }
    }
    Q_EMIT versionsChanged();
}
