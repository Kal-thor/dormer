// SPDX-License-Identifier: GPL-3.0-or-later
// Pictures of pens for the Draw ribbon and the pen editor: a pen, pencil or highlighter drawn in its ink ("icon"),
// a round swatch of the ink ("dot"), or a sample stroke ("sample"). Effects use the same textures as the page.
#pragma once
#include <QColor>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

class PenIcon : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString kind MEMBER m_kind NOTIFY changed)     // pen | pencil | highlighter
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY changed)
    Q_PROPERTY(QString effect MEMBER m_effect NOTIFY changed)
    Q_PROPERTY(QString mode MEMBER m_mode NOTIFY changed)     // icon | dot | sample
    Q_PROPERTY(qreal strokeWidth MEMBER m_width NOTIFY changed) // sample: the ink's width in page pixels
    Q_PROPERTY(QColor outline MEMBER m_outline NOTIFY changed)
public:
    explicit PenIcon(QQuickItem *parent = nullptr);
    void paint(QPainter *p) override;

Q_SIGNALS:
    void changed();

private:
    QBrush inkBrush(const QRectF &area, qreal scale) const;
    QString m_kind = QStringLiteral("pen");
    QColor m_color = Qt::black;
    QString m_effect;
    QString m_mode = QStringLiteral("icon");
    qreal m_width = 2.5;
    QColor m_outline = QColor(0, 0, 0, 90);
};

// effect names and stand-in colours for QML
class InkLook : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;
    Q_INVOKABLE QStringList effects() const;
    Q_INVOKABLE QColor baseColor(const QString &effect) const;
};
