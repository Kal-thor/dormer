// SPDX-License-Identifier: GPL-3.0-or-later
// Viewport-sized ink layer: draws the page's strokes (scrolled by offsetX/offsetY) and, while a drawing tool
// is active, turns pen/mouse/touch input into strokes. With tool "none" it ignores input so clicks reach the page.
// The "lasso" tool selects strokes (draw around them, or click one); the selection can then be dragged, resized
// from its corner handle, deleted, copied, cut and duplicated.
// Rendering: the page's strokes live in a tile cache (InkTiles) shown as scene-graph textures, so scrolling and
// zooming only move them. What changes from frame to frame (the stroke being drawn, the selection, the lasso, laser
// trails, the eraser ring) is painted on a small overlay item on top.
#pragma once
#include "inkshape.h"
#include "inkstyle.h"
#include "inktiles.h"
#include "pagedocument.h"
#include <QElapsedTimer>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <optional>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class InkOverlay;

class InkCanvas : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(PageDocument *document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged) // none | pen | pencil | fountain | brush | highlighter | laser | eraser | lasso
    Q_PROPERTY(QColor selectionColor MEMBER m_selColor NOTIFY styleChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(QStringList selection READ selection NOTIFY selectionChanged)
    // text boxes, pictures and tables in the lasso selection (their rects come from QML: objectRectsNeeded)
    Q_PROPERTY(QStringList selectedObjects READ selectedObjects NOTIFY selectionChanged)
    // "pen" if any selected stroke is a pen stroke, else "highlighter" if any is, else "" (ribbon restyle swatches)
    Q_PROPERTY(QString selectionStrokeTool READ selectionStrokeTool NOTIFY selectionChanged)
    // bumps whenever the live drag/resize/rotate preview changes; boxes then ask previewOffset()/previewScaleFor()
    Q_PROPERTY(int previewRevision READ previewRevision NOTIFY previewChanged)
    // right/bottom edge (page coordinates) of the selection while it's being dragged, (0, 0) otherwise: the page grows
    // to hold it so auto-scroll can follow
    Q_PROPERTY(QPointF previewExtent READ previewExtent NOTIFY previewChanged)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY styleChanged)
    Q_PROPERTY(qreal penWidth MEMBER m_width NOTIFY styleChanged)
    // "" or a pen effect (rainbow, galaxy, lava, …; see InkStyle)
    Q_PROPERTY(QString effect MEMBER m_effect NOTIFY styleChanged)
    Q_PROPERTY(qreal eraserRadius MEMBER m_eraserRadius NOTIFY styleChanged)
    // true: the eraser removes whole strokes; false: it cuts away only the ink it passes over
    Q_PROPERTY(bool eraseWholeStrokes MEMBER m_eraseWholeStrokes NOTIFY styleChanged)
    // a pen draws this shape (InkStyle::shapes()) instead of freehand; "" = freehand
    Q_PROPERTY(QString shape MEMBER m_shape NOTIFY styleChanged)
    Q_PROPERTY(qreal nibAngle MEMBER m_nib NOTIFY styleChanged) // the fountain pen's nib (Stroke::nib)
    // holding the pen still at the end of a roughly straight stroke turns it into a straight line
    Q_PROPERTY(bool holdToStraighten MEMBER m_holdToStraighten NOTIFY styleChanged)
    // how much the shake in quick strokes is evened out when drawn (InkStyle::steadied's sigma; 0 = off). App-wide.
    Q_PROPERTY(qreal steadiness READ steadiness WRITE setSteadiness NOTIFY steadinessChanged)
    // Ink to Shape: a freehand stroke that looks like a line, rectangle, ellipse or triangle is replaced by that shape
    // (InkShape::recognise) when the pen lifts; anything else stays as drawn
    Q_PROPERTY(bool inkToShape MEMBER m_inkToShape NOTIFY styleChanged)
    // false: a finger never draws (Draw ▸ Pen Mode); pens and the mouse still do
    Q_PROPERTY(bool touchDraws MEMBER m_touchDraws NOTIFY styleChanged)
    // Ink Replay: the page's strokes are being redrawn in the order and at the pace they were drawn (startReplay)
    Q_PROPERTY(bool replaying READ replaying NOTIFY replayingChanged)
    // 0..1 through the replay (0 when not replaying)
    Q_PROPERTY(qreal replayProgress READ replayProgress NOTIFY replayProgressChanged)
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
    qreal steadiness() const;
    void setSteadiness(qreal sigma);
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

    // ---- ink replay ----
    // Redraws the page's ink stroke by stroke (InkReplayPlan): long pauses are shortened to 0.4 s and a page takes at most
    // 20 s, or exactly `durationSec` seconds if > 0. Display only: the document is not touched and input is ignored
    // until it ends or stopReplay() is called. Does nothing on a page without ink.
    Q_INVOKABLE void startReplay(qreal durationSec = 0);
    Q_INVOKABLE void stopReplay();
    bool replaying() const { return m_replaying; }
    qreal replayProgress() const;

    // ---- lasso selection ----
    bool hasSelection() const { return !m_selected.isEmpty() || !m_selObjects.isEmpty(); }
    QStringList selection() const { return m_selected; }
    QStringList selectedObjects() const { return m_selObjects; }
    QString selectionStrokeTool() const;
    int previewRevision() const { return m_previewRevision; }
    QPointF previewExtent() const;
    // how far a selected box is drawn from its place while the selection is dragged (page coordinates)
    Q_INVOKABLE QPointF previewOffset(const QString &objectId) const;
    // how much larger it's drawn while the selection is resized (1 otherwise)
    Q_INVOKABLE qreal previewScaleFor(const QString &objectId) const;
    // how much further it's turned while the selection is rotated (degrees, 0 otherwise)
    Q_INVOKABLE qreal previewRotationFor(const QString &objectId) const;
    // turns the selection about its centre (ink turns; boxes keep upright and move round); one undo step
    Q_INVOKABLE void rotateSelection(qreal degrees);
    // QML answers objectRectsNeeded with this: [{id, x, y, w, h}] in page coordinates
    Q_INVOKABLE void setObjectRects(const QVariantList &rects);
    Q_INVOKABLE void select(const QStringList &ids, const QStringList &objectIds = {});
    // Type tool: a rectangle dragged on the empty page (page coordinates) selects the ink and boxes in it;
    // `done` = the mouse was released
    Q_INVOKABLE void boxSelect(const QRectF &pageRect, bool done);
    // recolour the selected strokes / give the selected strokes made with `tool` a new width (one undo step each)
    Q_INVOKABLE void recolorSelection(const QColor &color);
    Q_INVOKABLE void rewidthSelection(qreal width, const QString &tool);
    // gives the selected strokes a pen's whole look (one undo step)
    Q_INVOKABLE void restyleSelection(const QString &tool, const QColor &color, const QString &effect, qreal width);
    // any strokes in the selection
    Q_INVOKABLE bool hasStrokeSelection() const { return !m_selected.isEmpty(); }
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

    // the overlay item calls this: everything that isn't in the tiles
    void paintOverlay(QPainter *painter);
    static void paintStroke(QPainter *p, const PageDocument::Stroke &s);

Q_SIGNALS:
    void documentChanged();
    void toolChanged();
    void styleChanged();
    void steadinessChanged();
    void shapeDrawn(); // a shape (not a straightened line) was added to the page
    void shapeRecognised(const QString &shape); // Ink to Shape turned the stroke just drawn into this shape
    void replayingChanged();
    void replayProgressChanged();
    void replayFinished(); // the replay reached its end or was stopped
    void offsetChanged();
    void drawingChanged();
    void selectionChanged();
    void previewChanged();
    void objectRectsNeeded();
    // while a selection (or the lasso line) is dragged near the edge: scroll the view by (dx, dy) view pixels
    void autoScrollRequested(qreal dx, qreal dy);
    // two fingers on the page while drawing: move the view by `pan` (view pixels) and zoom by `scale` around `centre`
    void viewGesture(QPointF centre, QPointF pan, qreal scale);
    // right-click on the selection (or on a stroke, which selects it first); pos in item coordinates
    void contextMenuRequested(const QPointF &pos);

protected:
    bool event(QEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void touchEvent(QTouchEvent *e) override;
    void touchUngrabEvent() override;
    void hoverMoveEvent(QHoverEvent *e) override;
    void hoverLeaveEvent(QHoverEvent *e) override;
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;

private:
    void begin(const QPointF &viewPos, qreal pressure, qint64 time, const QString &device);
    void extend(const QPointF &viewPos, qreal pressure, qint64 time);
    void finish();
    void cancel(); // drops what the current gesture did (a second finger turned it into pan/zoom)
    // two-finger pan/zoom: on until every finger is lifted, so lifting one doesn't start a stroke
    bool m_gesture = false;
    QPointF m_gestureCentre;
    qreal m_gestureSpan = 0;
    void updateInput();

    // rendering
    void refresh();                 // the strokes or the overlay may have changed
    void updateOverlay(const QRect &rect = {});
    bool overlayHasContent() const;
    qreal devicePixelRatio() const;
    InkOverlay *m_overlay = nullptr;
    InkTiles m_tiles;
    quint64 m_tilesGeneration = 0;  // bumps when the tiles are thrown away (new scale, new page)
    QTimer m_zoomSettle;            // while zooming, the old tiles are stretched; repainted once the zoom rests
    bool m_stats = false;           // DORMER_INK_STATS=1: log tile repaints

    QPointer<PageDocument> m_doc;
    QString m_tool = QStringLiteral("none");
    QColor m_color = QColor(0x20, 0x20, 0x20);
    qreal m_width = 2.0;
    QString m_effect;
    // laser pointer: trails that fade and are never saved
    struct LaserTrail { PageDocument::Stroke stroke; qint64 start; };
    QVector<LaserTrail> m_laser;
    qint64 m_laserStart = 0;
    QElapsedTimer m_clock;
    QTimer m_laserTimer;
    // shapes and straight lines
    QString m_shape;
    qreal m_nib = 45;
    bool m_holdToStraighten = true;
    bool m_inkToShape = false;
    bool m_touchDraws = true;
    // replay
    bool m_replaying = false;
    QVector<PageDocument::Stroke> m_replayStrokes; // the strokes as they were when the replay started
    InkReplayPlan m_replayPlan;
    QElapsedTimer m_replayClock;
    QTimer m_replayTimer;
    qreal replayTime() const;
    void replayTick();
    void paintReplay(QPainter *p);
    // strokes the replay has finished, painted once at the current view (offset, zoom, size)
    QImage m_replayCache;
    int m_replayCached = 0;
    QPointF m_replayCacheOffset;
    qreal m_replayCacheZoom = 0;
    QString m_drawShape;  // what the current stroke is being drawn as: "" freehand, a shape, or "line" (straightened)
    QPointF m_shapeStart; // page coordinates
    QPointF m_holdAnchor;
    QTimer m_holdTimer;
    void holdTimeout();
    void setShapeEnd(const QPointF &pagePos);
    bool startSelectDrag(const QPointF &viewPos); // Type tool: drag the selection / the stroke under the pointer
    void selectInLasso(bool clickPicks);
    bool m_clickClears = false; // Type tool: a click (no drag) on an existing selection lets go of it
    void laserTick();
    qreal m_eraserRadius = 8.0;
    bool m_eraseWholeStrokes = true;
    QPointF m_eraserPos;            // page coordinates of the last erase (for sweeping between events)
    std::optional<QPointF> m_eraserRing; // view position of the area eraser's outline
    void eraseTo(const QPointF &pagePos, bool first);
    QPointF m_offset;
    qreal m_zoom = 1.0;
    QPointF toPage(const QPointF &viewPos) const { return (viewPos + m_offset) / m_zoom; }
    bool m_active = false;
    bool m_tabletActive = false;
    qint64 m_t0 = 0;
    PageDocument::Stroke m_current;
    // the stroke being drawn, smoothed: the start is kept from earlier frames and only the end is worked out again, so
    // a long stroke (colouring in) doesn't get slower to draw as it grows
    const PageDocument::Stroke &liveSmoothed();
    InkStyle::LiveSmoothing m_live;
    void paintLive(QPainter *p, const QTransform &viewTransform);
    QImage m_liveLayer;         // the settled start of the stroke being drawn, in view pixels
    int m_liveLayerUpTo = 0;    // smoothed point it's painted up to (0: empty)
    QImage m_liveScratch;       // highlighter: the layer plus the stroke's end, shown translucent
    QPointF m_liveLayerOffset;  // the view it was painted for
    qreal m_liveLayerZoom = 1;
    QString m_lastDevice;
    QString m_toolBeforeEraser;
    QElapsedTimer m_penTimer;

    // lasso
    enum class Drag { None, Lasso, Move, Resize, Rotate };
    enum class Hit { Outside, Inside, Handle, Rotate };
    QPointF rotateHandle() const; // view coordinates
    Hit hitSelection(const QPointF &viewPos) const;
    QRectF selectionViewRect() const; // the (previewed) selection box in item coordinates
    void updateSelectionBounds();
    void setSelection(QStringList ids, QStringList objectIds = {});
    void setPreview(const QTransform &transform, qreal scale);
    void dragTo(const QPointF &viewPos);
    void autoScrollTick();
    void refreshObjectRects();
    void updateCursor(const QPointF &viewPos);
    QColor m_selColor = QColor(0x3d, 0xae, 0xe9);
    QStringList m_selected;
    QStringList m_selObjects;
    QHash<QString, QRectF> m_objRects; // page coordinates, unturned, refreshed from QML
    QHash<QString, qreal> m_objRot;    // each box's turn (degrees) about its centre
    QPolygonF objectOutline(const QString &id, bool withPreview) const;
    int m_previewRevision = 0;
    QPointF m_lastViewPos;       // last pointer position of a drag (auto-scroll re-applies it)
    QTimer m_scrollTimer;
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
