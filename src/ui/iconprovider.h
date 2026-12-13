// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QDir>
#include <QFile>
#include <QObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QUrl>

// KDE desktop buttons load SVGs via QIcon, not the QML image provider.
// Keep real SVG paths alive for the engine lifetime, including old palette URLs.
class IconProvider final : public QObject {
    Q_OBJECT
public:
    Q_INVOKABLE QUrl url(const QString &id) const
    {
        static const QRegularExpression valid(QStringLiteral("^[0-9a-fA-F]{6}/[a-z]+/(light|dark)/[a-z-]+[.]svg$"));
        if (!valid.match(id).hasMatch())
            return {};
        const QString resource = QStringLiteral("/ui-icons/") + id.mid(7);
        const QUrl fallback(QStringLiteral("qrc:") + resource);
        if (!m_dir.isValid())
            return fallback;
        const QString path = m_dir.filePath(id);
        if (QFile::exists(path))
            return QUrl::fromLocalFile(path);
        QFile file(u':' + resource);
        if (!file.open(QIODevice::ReadOnly))
            return fallback;
        auto svg = file.readAll();
        const QByteArray accent = '#' + id.left(6).toLatin1();
        svg.replace("#7ed9cf", accent).replace("#00766f", accent);
        QSaveFile output(path);
        if (svg.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()) || !output.open(QIODevice::WriteOnly)
            || output.write(svg) != svg.size() || !output.commit())
            return fallback;
        return QUrl::fromLocalFile(path);
    }
private:
    QTemporaryDir m_dir;
};
