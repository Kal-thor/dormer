// SPDX-License-Identifier: GPL-3.0-or-later
// Viewport-sized ink layer: draws the page's strokes (scrolled by offsetX/offsetY) and, while a drawing tool
// is active, turns pen/mouse/touch input into strokes. With tool "none" it ignores input so clicks reach the page.
#pragma once
#include "pagedocument.h"
#include <QElapsedTimer>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

class InkCanvas : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(PageDocument *document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged) // none | pen | highlighter | eraser
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY styleChanged)
    Q_PROPERTY(qreal penWidth MEMBER m_width NOTIFY styleChanged)
    Q_PROPERTY(qreal eraserRadius MEMBER m_eraserRadius NOTIFY styleChanged)
    Q_PROPERTY(qreal offsetX READ offsetX WRITE setOffsetX NOTIFY offsetChanged)
    Q_PROPERTY(qreal offsetY READ offsetY WRITE setOffsetY NOTIFY offsetChanged)
    // page zoom (1 = 100 %); offsets are in zoomed (view) pixels, strokes in page pixels
    Q_PROPERTY(qreal zoom READ zoom WRITE setZoom NOTIFY offsetChanged)
    Q_PROPERTY(bool drawing READ drawing NOTIFY drawingChanged)
    // Name of the device that drew last ("mouse", "pen", "touch"), and whether it reported pressure.
    Q_PROPERTY(QString lastDevice MEMBER m_lastDevice NOTIFY drawingChanged)
public:
    explicit InkCanvas(QQuickItem *parent = nullptr);

    PageDocument *document() const { return m_doc; }
    void setDocument(PageDocument *doc);
    QString tool() const { return m_tool; }
    void setTool(const QString &tool);
    qreal offsetX() const { return m_offset.x(); }
    qreal offsetY() const { return m_offset.y(); }
    qreal zoom() const { return m_zoom; }
    void setZoom(qreal z);
    void setOffsetX(qreal x);
    void setOffsetY(qreal y);
    bool drawing() const { return m_active; }

    // Pen input, fed from a QML PointHandler (Qt Quick delivers tablet events to pointer handlers, not items).
    Q_INVOKABLE void penBegin(const QPointF &pos, qreal pressure, bool eraserEnd);
    Q_INVOKABLE void penMove(const QPointF &pos, qreal pressure);
    Q_INVOKABLE void penEnd();

    void paint(QPainter *painter) override;
    static void paintStroke(QPainter *p, const PageDocument::Stroke &s);

Q_SIGNALS:
    void documentChanged();
    void toolChanged();
    void styleChanged();
    void offsetChanged();
    void drawingChanged();

protected:
    bool event(QEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void touchEvent(QTouchEvent *e) override;

private:
    void begin(const QPointF &viewPos, qreal pressure, qint64 time, const QString &device);
    void extend(const QPointF &viewPos, qreal pressure, qint64 time);
    void finish();
    void updateInput();

    QPointer<PageDocument> m_doc;
    QString m_tool = QStringLiteral("none");
    QColor m_color = QColor(0x20, 0x20, 0x20);
    qreal m_width = 2.0;
    qreal m_eraserRadius = 8.0;
    QPointF m_offset;
    qreal m_zoom = 1.0;
    QPointF toPage(const QPointF &viewPos) const { return (viewPos + m_offset) / m_zoom; }
    bool m_active = false;
    bool m_tabletActive = false;
    qint64 m_t0 = 0;
    PageDocument::Stroke m_current;
    QString m_lastDevice;
    QString m_toolBeforeEraser;
    QElapsedTimer m_penTimer;
};
