// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the page pattern (ruled / grid / dots) for the visible viewport only, scrolled by offsetX/offsetY,
// so the cost does not grow with the page size.
#pragma once
#include <QColor>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

class PagePattern : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString pattern MEMBER m_pattern NOTIFY changed)
    Q_PROPERTY(qreal spacing MEMBER m_spacing NOTIFY changed)
    Q_PROPERTY(QColor lineColor MEMBER m_lineColor NOTIFY changed)
    Q_PROPERTY(qreal offsetX MEMBER m_offsetX NOTIFY changed)
    Q_PROPERTY(qreal offsetY MEMBER m_offsetY NOTIFY changed)
    // Ruled pages start their lines below the title area (page coordinates).
    Q_PROPERTY(qreal firstLine MEMBER m_firstLine NOTIFY changed)
public:
    explicit PagePattern(QQuickItem *parent = nullptr);
    void paint(QPainter *painter) override;

Q_SIGNALS:
    void changed();

private:
    QString m_pattern = QStringLiteral("plain");
    qreal m_spacing = 28;
    QColor m_lineColor = QColor(128, 128, 128, 60);
    qreal m_offsetX = 0;
    qreal m_offsetY = 0;
    qreal m_firstLine = 0;
};
