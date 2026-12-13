// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QQuickImageProvider>
#include <QRegularExpression>

// Include the accent in the image URL so cached pixels never outlive their palette.
class IconProvider final : public QQuickImageProvider {
public:
    IconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override
    {
        static const QRegularExpression valid(QStringLiteral("^[0-9a-fA-F]{6}/[a-z]+/(light|dark)/[a-z-]+[.]svg$"));
        if (!valid.match(id).hasMatch())
            return {};
        QFile file(QStringLiteral(":/ui-icons/") + id.mid(7));
        if (!file.open(QIODevice::ReadOnly))
            return {};
        auto svg = file.readAll();
        // Only the secondary paint changes. Ink uses neither accent token.
        const QByteArray accent = '#' + id.left(6).toLatin1();
        svg.replace("#7ed9cf", accent).replace("#00766f", accent);
        QBuffer buffer(&svg);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, "svg");
        const QSize natural(24, 24);
        if (size)
            *size = natural;
        reader.setScaledSize(requested.isEmpty() ? natural : requested);
        return reader.read();
    }
};
