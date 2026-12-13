// SPDX-License-Identifier: GPL-3.0-or-later
#include "storage.h"
#include <QFileInfo>
#include <QDir>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>

QString Storage::sanitize(const QString &name, const QString &fallback)
{
    static const QRegularExpression bad(QStringLiteral(R"([<>:"/\\|?*\x00-\x1f~])"));
    QString s = name;
    s.replace(bad, QStringLiteral(" "));
    s = s.simplified();
    while (s.endsWith(QLatin1Char('.')) || s.endsWith(QLatin1Char(' ')))
        s.chop(1);
    while (s.startsWith(QLatin1Char('.')) || s.startsWith(QLatin1Char('_')))
        s.remove(0, 1);
    if (s.size() > 60)
        s = s.left(60).trimmed();
    static const QStringList reserved = {QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"), QStringLiteral("NUL")};
    if (s.isEmpty() || reserved.contains(s.toUpper()))
        return fallback;
    return s;
}

QString Storage::uniqueName(const QDir &dir, const QString &base, const QString &suffix)
{
    QString candidate = base + suffix;
    for (int n = 2; dir.exists(candidate); ++n)
        candidate = base + QStringLiteral(" %1").arg(n) + suffix;
    return candidate;
}

QString Storage::pageFileName(const QString &title, const QString &id)
{
    return sanitize(title) + QLatin1Char('~') + id.right(8).toLower() + QLatin1String(PageSuffix);
}

QJsonObject Storage::readJson(const QString &path, bool *ok)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (ok) *ok = false;
        return {};
    }
    QJsonParseError err;
    const auto doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (ok) *ok = err.error == QJsonParseError::NoError && doc.isObject();
    return doc.object();
}

bool Storage::writeJson(const QString &path, const QJsonObject &obj, QString *error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

QString Storage::nowIso()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

QString Storage::inkPathFor(const QString &pagePath)
{
    const QLatin1String suffix(PageSuffix);
    QString base = pagePath;
    if (base.endsWith(suffix))
        base.chop(suffix.size());
    return base + QLatin1String(InkSuffix);
}

bool Storage::movePageFiles(const QString &from, const QString &to)
{
    if (!QFile::rename(from, to))
        return false;
    const QString inkFrom = inkPathFor(from);
    if (QFile::exists(inkFrom)) {
        QFile::remove(inkPathFor(to));
        QFile::rename(inkFrom, inkPathFor(to));
    }
    return true;
}

QString Storage::notebookRootFor(const QString &pagePath)
{
    QDir d = QFileInfo(pagePath).absoluteDir();
    const QDir start = d;
    for (int i = 0; i < 8; ++i) {
        if (d.exists(QLatin1String(NotebookFile)))
            return d.absolutePath();
        if (!d.cdUp())
            break;
    }
    return start.absolutePath();
}

QString Storage::storeAsset(const QString &notebookRoot, const QByteArray &data, const QString &ext, QString *error)
{
    QDir root(notebookRoot);
    if (!root.mkpath(QLatin1String(AssetsDir))) {
        if (error)
            *error = QStringLiteral("Cannot create %1/%2").arg(notebookRoot, QLatin1String(AssetsDir));
        return {};
    }
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex().left(20));
    QString cleanExt = ext.toLower();
    if (cleanExt == u"jpeg")
        cleanExt = QStringLiteral("jpg");
    const QString rel = QLatin1String(AssetsDir) + u'/' + hash + (cleanExt.isEmpty() ? QString() : u'.' + cleanExt);
    const QString abs = root.filePath(rel);
    if (QFile::exists(abs))
        return rel; // already stored: same bytes, same name
    QSaveFile f(abs);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        if (error)
            *error = f.errorString();
        return {};
    }
    return rel;
}

bool Storage::copyPageAssets(const QString &pagePath, const QString &fromRoot, const QString &toRoot)
{
    if (QDir(fromRoot) == QDir(toRoot))
        return true;
    bool ok = true;
    const QJsonArray objs = readJson(pagePath).value(QStringLiteral("objects")).toArray();
    for (const QJsonValue &v : objs) {
        const QString src = v.toObject().value(QStringLiteral("src")).toString();
        if (!src.startsWith(QLatin1String(AssetsDir) + u'/') || src.contains(u"..")) 
            continue;
        const QString dest = toRoot + u'/' + src;
        if (QFile::exists(dest))
            continue;
        QDir(toRoot).mkpath(QLatin1String(AssetsDir));
        ok &= QFile::copy(fromRoot + u'/' + src, dest);
    }
    return ok;
}

void Storage::removePageFiles(const QString &pagePath)
{
    QFile::remove(pagePath);
    QFile::remove(inkPathFor(pagePath));
}

QSet<QString> Storage::assetRefsIn(const QString &text)
{
    QSet<QString> out;
    if (!text.contains(QLatin1String(AssetsDir)))
        return out;
    // names Dormer writes are "<hex>.<ext>"; accept any plain file name to stay on the safe side
    static const QRegularExpression re(QStringLiteral(R"(_assets[/\\]+([^/\\\s"'()<>\]\[|?*]+))"));
    for (auto it = re.globalMatch(text); it.hasNext();)
    {
        QString name = QUrl::fromPercentEncoding(it.next().captured(1).toUtf8());
        while (!name.isEmpty() && QStringLiteral(".,;:!").contains(name.back())) // end of a sentence
            name.chop(1);
        if (!name.isEmpty())
            out.insert(name);
    }
    return out;
}
