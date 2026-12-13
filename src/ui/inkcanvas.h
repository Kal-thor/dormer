// SPDX-License-Identifier: GPL-3.0-or-later
// Viewport-sized ink layer: draws the page's strokes (scrolled by offsetX/offsetY) and, while a drawing tool
// is active, turns pen/mouse/touch input into strokes. With tool "none" it ignores input so clicks reach the page.
// The "lasso" tool selects strokes (draw around them, or click one); the selection can then be dragged, resized
// from its corner handle, deleted, copied, cut and duplicated.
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
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged) // none | pen | highlighter | eraser | lasso
    Q_PROPERTY(QColor selectionColor MEMBER m_selColor NOTIFY styleChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(QStringList selection READ selection NOTIFY selectionChanged)
    // text boxes, pictures and tables in the lasso selection (their rects come from QML: objectRectsNeeded)
    Q_PROPERTY(QStringList selectedObjects READ selectedObjects NOTIFY selectionChanged)
    // "pen" if any selected stroke is a pen stroke, else "highlighter" if any is, else "" (ribbon restyle swatches)
    Q_PROPERTY(QString selectionStrokeTool READ selectionStrokeTool NOTIFY selectionChanged)
    // live drag/resize preview for the selected boxes: offset = shift + (scale - 1) * (pos - anchor), page coordinates
    Q_PROPERTY(QPointF previewShift READ previewShift NOTIFY previewChanged)
    Q_PROPERTY(QPointF previewAnchor READ previewAnchor NOTIFY previewChanged)
    Q_PROPERTY(qreal previewScale READ previewScale NOTIFY previewChanged)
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

    // ---- lasso selection ----
    bool hasSelection() const { return !m_selected.isEmpty() || !m_selObjects.isEmpty(); }
    QStringList selection() const { return m_selected; }
    QStringList selectedObjects() const { return m_selObjects; }
    QString selectionStrokeTool() const;
    QPointF previewShift() const { return m_previewShift; }
    QPointF previewAnchor() const { return m_previewAnchor; }
    qreal previewScale() const { return m_previewScale; }
    // QML answers objectRectsNeeded with this: [{id, x, y, w, h}] in page coordinates
    Q_INVOKABLE void setObjectRects(const QVariantList &rects);
    Q_INVOKABLE void select(const QStringList &ids, const QStringList &objectIds = {});
    // recolour the selected strokes / give the selected strokes made with `tool` a new width (one undo step each)
    Q_INVOKABLE void recolorSelection(const QColor &color);
    Q_INVOKABLE void rewidthSelection(qreal width, const QString &tool);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void deleteSelection();
    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void cutSelection();
    Q_INVOKABLE void duplicateSelection();
    // moves the selection by (dx, dy) page pixels (arrow keys); one undo step
    Q_INVOKABLE void nudge(qreal dx, qreal dy);
    // ink copied from Dormer is on the clipboard
    Q_INVOKABLE bool canPaste() const;
    // pastes it (selected), next to where it was copied from if that's in view; returns false if none
    Q_INVOKABLE bool pasteInk();

    void paint(QPainter *painter) override;
    static void paintStroke(QPainter *p, const PageDocument::Stroke &s);

Q_SIGNALS:
    void documentChanged();
    void toolChanged();
    void styleChanged();
    void offsetChanged();
    void drawingChanged();
    void selectionChanged();
    void previewChanged();
    void objectRectsNeeded();
    // right-click on the selection (or on a stroke, which selects it first); pos in item coordinates
    void contextMenuRequested(const QPointF &pos);

protected:
    bool event(QEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void touchEvent(QTouchEvent *e) override;
    void hoverMoveEvent(QHoverEvent *e) override;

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

    // lasso
    enum class Drag { None, Lasso, Move, Resize };
    enum class Hit { Outside, Inside, Handle };
    Hit hitSelection(const QPointF &viewPos) const;
    QRectF selectionViewRect() const; // the (previewed) selection box in item coordinates
    void updateSelectionBounds();
    void setSelection(QStringList ids, QStringList objectIds = {});
    void setPreview(const QPointF &shift, const QPointF &anchor, qreal scale);
    void refreshObjectRects();
    void updateCursor(const QPointF &viewPos);
    QColor m_selColor = QColor(0x3d, 0xae, 0xe9);
    QStringList m_selected;
    QStringList m_selObjects;
    QHash<QString, QRectF> m_objRects; // page coordinates, refreshed from QML
    QPointF m_previewShift, m_previewAnchor;
    QRectF m_selBounds;          // page coordinates
    Drag m_drag = Drag::None;
    QPolygonF m_lasso;           // page coordinates
    QPointF m_dragStart;         // page coordinates
    QTransform m_preview;        // applied to the selection while it's dragged or resized
    qreal m_previewScale = 1;
    bool m_rectsQueued = false;
    QByteArray m_lastPaste;      // clipboard payload pasted last, and how often in a row
    int m_pasteRepeat = 0;
};
