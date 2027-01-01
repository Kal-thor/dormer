// SPDX-License-Identifier: GPL-3.0-or-later
#include "inkcanvas.h"
#include "inkstyle.h"
#include <QClipboard>
#include <QCursor>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QQuickPaintedItem>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QSGTransformNode>
#include <QTouchEvent>
#include <cmath>
#include <cstring>

// Paints what changes from frame to frame, above the tiles; InkCanvas::paintOverlay does the work.
class InkOverlay : public QQuickPaintedItem
{
public:
    explicit InkOverlay(InkCanvas *canvas)
        : QQuickPaintedItem(canvas)
        , m_canvas(canvas)
    {
        setAntialiasing(true);
        setOpaquePainting(false);
        setVisible(false);
    }
    void paint(QPainter *p) override { m_canvas->paintOverlay(p); }

private:
    InkCanvas *m_canvas;
};

InkCanvas::InkCanvas(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    setClip(true); // tiles reach past the edges of the view
    m_overlay = new InkOverlay(this);
    m_stats = qEnvironmentVariableIntValue("DORMER_INK_STATS") > 0;
    m_zoomSettle.setSingleShot(true);
    m_zoomSettle.setInterval(160);
    connect(&m_zoomSettle, &QTimer::timeout, this, [this] { polish(); update(); });
    m_tiles.setBackground(this, [this] { update(); }); // a background tile landed
    m_scrollTimer.setInterval(16);
    connect(&m_scrollTimer, &QTimer::timeout, this, &InkCanvas::autoScrollTick);
    connect(this, &InkCanvas::styleChanged, this, [this] { updateInput(); });
    m_clock.start();
    m_laserTimer.setInterval(16);
    connect(&m_laserTimer, &QTimer::timeout, this, &InkCanvas::laserTick);
    m_holdTimer.setSingleShot(true);
    m_holdTimer.setInterval(550);
    connect(&m_holdTimer, &QTimer::timeout, this, &InkCanvas::holdTimeout);
    m_replayTimer.setInterval(16);
    connect(&m_replayTimer, &QTimer::timeout, this, &InkCanvas::replayTick);
    updateInput();
}

qreal InkCanvas::steadiness() const
{
    return InkStyle::steadiness();
}

void InkCanvas::setSteadiness(qreal sigma)
{
    if (qFuzzyCompare(1 + sigma, 1 + InkStyle::steadiness()))
        return;
    InkStyle::setSteadiness(sigma);
    m_tiles.clear(); // every stroke is drawn again with the new smoothing
    ++m_tilesGeneration;
    update();
    Q_EMIT steadinessChanged();
}

void InkCanvas::setDocument(PageDocument *doc)
{
    if (m_doc == doc)
        return;
    stopReplay();
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    m_doc = doc;
    m_tiles.clear();
    ++m_tilesGeneration;
    if (m_doc)
        connect(m_doc, &PageDocument::strokesChanged, this, [this] {
            stopReplay(); // undo or a sync changed the ink under the replay
            // undo, sync or erase can remove selected strokes: keep only the ones still there
            QStringList keep;
            for (const auto &s : m_doc->strokes())
                if (m_selected.contains(s.id))
                    keep << s.id;
            setSelection(keep, m_selObjects);
            refresh();
        });
    if (m_doc) {
        // boxes moved, resized, removed or rebuilt (undo): re-read their rects once QML has laid them out
        const auto later = [this] {
            if (m_rectsQueued)
                return;
            m_rectsQueued = true;
            QMetaObject::invokeMethod(this, [this] { m_rectsQueued = false; refreshObjectRects(); }, Qt::QueuedConnection);
        };
        connect(m_doc, &QAbstractItemModel::dataChanged, this, later);
        connect(m_doc, &QAbstractItemModel::modelReset, this, later);
        connect(m_doc, &QAbstractItemModel::rowsRemoved, this, later);
        connect(m_doc, &QAbstractItemModel::rowsInserted, this, later);
    }
    clearSelection();
    refresh();
    Q_EMIT documentChanged();
}

void InkCanvas::setTool(const QString &tool)
{
    if (tool == m_tool)
        return;
    if (m_active)
        finish();
    if (tool != QLatin1String("lasso") && tool != QLatin1String("none"))
        clearSelection();
    m_tool = tool;
    updateInput();
    Q_EMIT toolChanged();
}

void InkCanvas::updateInput()
{
    const bool on = m_tool != QLatin1String("none");
    const bool lasso = m_tool == QLatin1String("lasso");
    // Type tool: the ink layer takes clicks on ink and on the selection only (the rest is passed on to the page)
    setAcceptedMouseButtons(on && !lasso ? Qt::LeftButton : Qt::LeftButton | Qt::RightButton);
    setAcceptTouchEvents(on);
    const bool eraser = m_tool == QLatin1String("eraser");
    setAcceptHoverEvents(lasso || eraser || (!on && hasSelection()));
    if (!eraser && m_eraserRing) {
        m_eraserRing.reset();
        refresh();
    }
    if (on)
        setCursor(QCursor(Qt::CrossCursor)); // the eraser also shows its circle (both modes)
    else
        unsetCursor();
}

void InkCanvas::setOffsetX(qreal x)
{
    if (x == m_offset.x())
        return;
    m_offset.setX(x);
    refresh();
    Q_EMIT offsetChanged();
}

void InkCanvas::setOffsetY(qreal y)
{
    if (y == m_offset.y())
        return;
    m_offset.setY(y);
    refresh();
    Q_EMIT offsetChanged();
}

void InkCanvas::setZoom(qreal z)
{
    z = std::clamp(z, 0.1, 8.0);
    if (qFuzzyCompare(z, m_zoom))
        return;
    m_zoom = z;
    m_zoomSettle.start();
    refresh();
    Q_EMIT offsetChanged();
}

// ---- drawing ----
void InkCanvas::paintStroke(QPainter *p, const PageDocument::Stroke &s)
{
    InkStyle::paintStroke(p, s);
}

const PageDocument::Stroke &InkCanvas::liveSmoothed()
{
    return InkStyle::smoothedLive(m_current, m_live);
}

void InkCanvas::paintLive(QPainter *p, const QTransform &viewTransform)
{
    // The stroke being drawn. Its settled start (InkStyle::LiveSmoothing::stable) is painted once into m_liveLayer and
    // only the end is painted every frame: going round and round (colouring in, a circle drawn over and over) keeps
    // crossing the part of the view being repainted, and painting every earlier lap again each frame made drawing
    // slower the longer the stroke got, until it fell behind the pointer.
    const PageDocument::Stroke &s = liveSmoothed();
    const int settled = m_live.stable - 1; // segments up to this point won't change
    if (settled < 1) {
        m_liveLayerUpTo = 0;
        InkStyle::paintSmoothed(p, s);
        return;
    }
    const qreal dpr = devicePixelRatio();
    const QSize px = (size() * dpr).toSize();
    if (m_liveLayerUpTo == 0 || m_liveLayerUpTo > settled || m_liveLayer.size() != px || m_liveLayerOffset != m_offset
        || !qFuzzyCompare(m_liveLayerZoom, m_zoom)) {
        if (m_liveLayer.size() != px)
            m_liveLayer = QImage(px, QImage::Format_ARGB32_Premultiplied);
        m_liveLayer.setDevicePixelRatio(dpr);
        m_liveLayer.fill(Qt::transparent);
        m_liveLayerUpTo = 0;
        m_liveLayerOffset = m_offset;
        m_liveLayerZoom = m_zoom;
    }
    // A highlighter is one translucent path whose laps don't darken where they cross. Its layer holds it solid (mask),
    // the end is added solid to a copy of the layer each frame, and the two are shown together at its translucency.
    const bool highlighter = s.tool == QLatin1String("highlighter");
    if (m_liveLayerUpTo < settled) {
        QPainter lp(&m_liveLayer);
        lp.setRenderHint(QPainter::Antialiasing, true);
        lp.translate(-m_offset);
        lp.scale(m_zoom, m_zoom);
        InkStyle::paintSmoothed(&lp, s, m_liveLayerUpTo, settled, highlighter);
        m_liveLayerUpTo = settled;
    }
    if (highlighter) {
        if (m_liveScratch.size() != m_liveLayer.size())
            m_liveScratch = QImage(m_liveLayer.size(), m_liveLayer.format());
        std::memcpy(m_liveScratch.bits(), m_liveLayer.constBits(), size_t(m_liveLayer.sizeInBytes()));
        m_liveScratch.setDevicePixelRatio(dpr);
        {
            QPainter sp(&m_liveScratch);
            sp.setRenderHint(QPainter::Antialiasing, true);
            sp.translate(-m_offset);
            sp.scale(m_zoom, m_zoom);
            InkStyle::paintSmoothed(&sp, s, m_liveLayerUpTo, -1, true);
        }
        p->save();
        p->setTransform(viewTransform);
        p->setOpacity(p->opacity() * InkStyle::highlighterOpacity(s));
        p->drawImage(QPointF(0, 0), m_liveScratch);
        p->restore();
        return;
    }
    p->save();
    p->setTransform(viewTransform);
    p->drawImage(QPointF(0, 0), m_liveLayer);
    p->restore();
    InkStyle::paintSmoothed(p, s, m_liveLayerUpTo);
}

static constexpr qreal LaserFadeAfter = 450, LaserFadeFor = 650;

void InkCanvas::laserTick()
{
    const qint64 now = m_clock.elapsed();
    m_laser.removeIf([&](const LaserTrail &t) {
        const int n = t.stroke.pointCount();
        return n == 0 || now - t.start - t.stroke.pts[(n - 1) * 4 + 3] > LaserFadeAfter + LaserFadeFor;
    });
    const bool drawingLaser = m_active && m_current.tool == QLatin1String("laser");
    if (m_laser.isEmpty() && !drawingLaser)
        m_laserTimer.stop();
    refresh();
}

void InkCanvas::paintOverlay(QPainter *p)
{
    // Only what isn't in the tiles: the lasso selection (drawn where it's being dragged to), the stroke being drawn,
    // laser trails, the eraser ring and the selection's frame and handles.
    if (!m_doc)
        return;
    p->setRenderHint(QPainter::Antialiasing, true);
    if (m_replaying) {
        paintReplay(p);
        return;
    }
    const QTransform viewTransform = p->transform(); // view pixels
    p->translate(-m_offset);
    p->scale(m_zoom, m_zoom);
    const bool sel = !m_selected.isEmpty();
    const QTransform base = p->transform();
    // selected boxes: a tinted frame (the boxes themselves are moved by QML through previewShift/Scale)
    if (!m_selObjects.isEmpty()) {
        QColor fill = m_selColor;
        fill.setAlphaF(0.10);
        for (const QString &id : std::as_const(m_selObjects)) {
            const QPolygonF r = objectOutline(id, true);
            if (r.isEmpty())
                continue;
            p->setPen(QPen(m_selColor, 1.5 / m_zoom));
            p->setBrush(fill);
            p->drawPolygon(r);
        }
    }
    if (sel) {
        // dragged/resized live; committed on release
        p->setTransform(m_preview * base);
        // a soft glow underneath
        QColor glow = m_selColor;
        glow.setAlphaF(0.35);
        for (const auto &s : m_doc->strokes()) {
            if (!m_selected.contains(s.id))
                continue;
            QPainterPath path(QPointF(s.pts[0], s.pts[1]));
            for (int i = 1; i < s.pointCount(); ++i)
                path.lineTo(s.pts[i * 4], s.pts[i * 4 + 1]);
            if (s.pointCount() == 1)
                path.lineTo(s.pts[0] + 0.1, s.pts[1]);
            p->setPen(QPen(glow, s.width + 6 / m_zoom, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);
            p->drawPath(path);
        }
        // highlighter under pen
        for (int pass = 0; pass < 2; ++pass)
            for (const auto &s : m_doc->strokes())
                if (m_selected.contains(s.id) && (s.tool == QLatin1String("highlighter")) == (pass == 0)) {
                    p->save();
                    paintStroke(p, s);
                    p->restore();
                }
        p->setTransform(base);
    }
    if (m_active && m_drag == Drag::None && m_current.pointCount() > 0 && m_current.tool != QLatin1String("laser"))
        paintLive(p, viewTransform);
    // laser trails on top of everything
    const qint64 now = m_clock.elapsed();
    for (const LaserTrail &t : std::as_const(m_laser))
        InkStyle::paintLaser(p, t.stroke, now - t.start, LaserFadeAfter, LaserFadeFor);
    if (m_active && m_current.tool == QLatin1String("laser"))
        InkStyle::paintLaser(p, m_current, now - m_laserStart, LaserFadeAfter, LaserFadeFor);
    // the area eraser's outline, so you can see what it will cut
    if (m_eraserRing && m_tool == QLatin1String("eraser")) {
        p->save();
        p->setTransform(base);
        const QPointF centre = (*m_eraserRing + m_offset) / m_zoom;
        p->setBrush(QColor(255, 255, 255, 60));
        p->setPen(QPen(QColor(0, 0, 0, 150), 1.5 / m_zoom));
        p->drawEllipse(centre, m_eraserRadius, m_eraserRadius);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(QColor(255, 255, 255, 170), 0.8 / m_zoom));
        p->drawEllipse(centre, m_eraserRadius - 1.2 / m_zoom, m_eraserRadius - 1.2 / m_zoom);
        p->restore();
    }

    // selection box, handle and the lasso line are drawn in view pixels
    p->resetTransform();
    if (hasSelection()) {
        const QRectF r = selectionViewRect();
        QPen dash(m_selColor, 1, Qt::DashLine);
        p->setPen(dash);
        p->setBrush(Qt::NoBrush);
        p->drawRect(r);
        p->setPen(QPen(Qt::white, 1));
        p->setBrush(m_selColor);
        p->drawRect(QRectF(r.bottomRight() - QPointF(5, 5), QSizeF(10, 10)));
        // rotate handle: a round knob on a short stem above the box
        const QPointF knob = rotateHandle();
        p->setPen(QPen(m_selColor, 1));
        p->drawLine(QPointF(knob.x(), r.top()), knob + QPointF(0, 6));
        p->setPen(QPen(Qt::white, 1));
        p->setBrush(m_selColor);
        p->drawEllipse(knob, 6, 6);
    }
    if (m_drag == Drag::Lasso && m_lasso.size() > 1) {
        QPolygonF v;
        for (const QPointF &pt : std::as_const(m_lasso))
            v << pt * m_zoom - m_offset;
        QColor fill = m_selColor;
        fill.setAlphaF(0.08);
        p->setBrush(fill);
        p->setPen(QPen(m_selColor, 1.5, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPolygon(v);
    }
}

// ---- rendering: tiles in the scene graph, the overlay on top ----
bool InkCanvas::overlayHasContent() const
{
    return m_replaying || m_active || hasSelection() || !m_laser.isEmpty() || m_drag != Drag::None
        || (m_eraserRing && m_tool == QLatin1String("eraser"));
}

void InkCanvas::updateOverlay(const QRect &rect)
{
    const bool show = overlayHasContent();
    if (show != m_overlay->isVisible()) {
        m_overlay->setVisible(show);
        if (show)
            m_overlay->update(); // whatever it showed last time is stale
        return;
    }
    if (!show)
        return;
    if (rect.isNull())
        m_overlay->update();
    else
        m_overlay->update(rect);
}

void InkCanvas::refresh()
{
    polish();
    update();
    updateOverlay();
}

qreal InkCanvas::devicePixelRatio() const
{
    return window() ? window()->effectiveDevicePixelRatio() : qGuiApp->devicePixelRatio();
}

void InkCanvas::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    m_overlay->setSize(newGeometry.size());
    polish();
    update();
}

void InkCanvas::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) {
        polish();
        update();
    }
}

void InkCanvas::updatePolish()
{
    // Tiles are painted at zoom × device pixel ratio. While a zoom is in progress the old tiles are stretched (no
    // repainting on every wheel step or pinch frame); once it rests they are painted again, crisp, in one go.
    const qreal target = m_zoom * devicePixelRatio();
    if (m_tiles.scale() != target && (!m_zoomSettle.isActive() || m_tiles.scale() <= 0)) {
        m_tiles.setScale(target);
        ++m_tilesGeneration;
    }
    const int before = m_tiles.paintedCount(), addedBefore = m_tiles.addedCount();
    QElapsedTimer clock;
    clock.start();
    static const QVector<PageDocument::Stroke> none;
    m_tiles.sync(m_doc && m_doc->isLoaded() ? m_doc->strokes() : none, m_selected);
    const qreal s = m_tiles.scale();
    const QRectF view(m_offset / m_zoom * s, QSizeF(width(), height()) / m_zoom * s);
    if (view.isEmpty())
        return;
    // what's on screen now, on every core (a very full page may take longer: the rest of the view then comes in from
    // the background a moment later, rather than the whole window waiting for it)...
    m_tiles.prepare(view.toAlignedRect(), 60);
    // ...and half a screen around it in the background, so scrolling finds the tiles ready
    const qreal mx = std::max<qreal>(view.width() / 2, InkTiles::Size), my = std::max<qreal>(view.height() / 2, InkTiles::Size);
    m_tiles.prefetch(view.adjusted(-mx, -my, mx, my).toAlignedRect(), view.center());
    m_tiles.evict(view.adjusted(-2 * mx, -2 * my, 2 * mx, 2 * my).toAlignedRect());
    if (m_stats && (m_tiles.paintedCount() != before || m_tiles.addedCount() != addedBefore))
        qInfo("ink tiles: %d painted, %d strokes added on top, in %lld ms (scale %.2f, %lld tiles)",
              m_tiles.paintedCount() - before, m_tiles.addedCount() - addedBefore, clock.elapsed(), s,
              qlonglong(m_tiles.tiles().size()));
}

namespace {
// The tiles' textures, positioned in tile space; the node's matrix maps tile space to the item.
class InkTilesNode : public QSGTransformNode
{
public:
    quint64 generation = ~quint64(0);
    bool exact = true;
    struct Entry {
        QSGSimpleTextureNode *node;
        quint64 serial;
    };
    QHash<QPoint, Entry> entries;
    void drop(QHash<QPoint, Entry>::iterator it)
    {
        removeChildNode(it->node);
        delete it->node;
    }
};
}

QSGNode *InkCanvas::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *root = static_cast<InkTilesNode *>(old);
    if (!root)
        root = new InkTilesNode;
    if (root->generation != m_tilesGeneration) {
        for (auto it = root->entries.begin(); it != root->entries.end(); ++it)
            root->drop(it);
        root->entries.clear();
        root->generation = m_tilesGeneration;
    }
    const qreal s = m_tiles.scale();
    if (m_replaying) { // the overlay redraws the ink; the textures come back when the replay ends
        for (auto it = root->entries.begin(); it != root->entries.end(); ++it)
            root->drop(it);
        root->entries.clear();
        return root;
    }
    if (s <= 0 || !window())
        return root;
    // tile space → item: exact when the tiles were painted at this zoom, stretched while a zoom settles
    const qreal dpr = devicePixelRatio();
    const bool exact = qAbs(m_zoom * dpr / s - 1) < 1e-6;
    QPointF off = m_offset;
    if (exact) // whole device pixels, so the tiles map 1:1 and stay sharp
        off = QPointF(std::round(off.x() * dpr) / dpr, std::round(off.y() * dpr) / dpr);
    QMatrix4x4 m;
    m.translate(float(-off.x()), float(-off.y()));
    m.scale(float(m_zoom / s));
    root->setMatrix(m);
    const bool filterChanged = exact != root->exact;
    root->exact = exact;
    auto &tiles = m_tiles.tiles();
    for (auto it = root->entries.begin(); it != root->entries.end();) {
        const auto t = tiles.constFind(it.key());
        if (t == tiles.cend() || (t->empty && !t->dirty)) {
            root->drop(it);
            it = root->entries.erase(it);
        } else {
            ++it;
        }
    }
    for (auto t = tiles.cbegin(); t != tiles.cend(); ++t) {
        if (t->empty || t->image.isNull())
            continue;
        auto e = root->entries.find(t.key());
        if (e != root->entries.end() && e->serial == t->serial)
            continue;
        QSGTexture *tex = window()->createTextureFromImage(t->image, QQuickWindow::TextureHasAlphaChannel);
        if (e == root->entries.end()) {
            auto *node = new QSGSimpleTextureNode;
            node->setOwnsTexture(true);
            node->setRect(InkTiles::tileRect(t.key()));
            node->setFiltering(exact ? QSGTexture::Nearest : QSGTexture::Linear);
            root->appendChildNode(node);
            e = root->entries.insert(t.key(), {node, 0});
        }
        e->node->setTexture(tex); // deletes the old one
        e->serial = t->serial;
    }
    if (filterChanged)
        for (const auto &e : std::as_const(root->entries))
            e.node->setFiltering(exact ? QSGTexture::Nearest : QSGTexture::Linear);
    return root;
}

// ---- lasso selection ----
QRectF InkCanvas::selectionViewRect() const
{
    const QRectF r = m_preview.mapRect(m_selBounds);
    return QRectF(r.topLeft() * m_zoom - m_offset, r.size() * m_zoom).adjusted(-3, -3, 3, 3);
}

QPointF InkCanvas::rotateHandle() const
{
    const QRectF r = selectionViewRect();
    return QPointF(r.center().x(), r.top() - 22);
}

InkCanvas::Hit InkCanvas::hitSelection(const QPointF &viewPos) const
{
    if (!hasSelection())
        return Hit::Outside;
    if (QLineF(viewPos, rotateHandle()).length() <= 10)
        return Hit::Rotate;
    const QRectF r = selectionViewRect();
    if (QRectF(r.bottomRight() - QPointF(9, 9), QSizeF(18, 18)).contains(viewPos))
        return Hit::Handle;
    return r.contains(viewPos) ? Hit::Inside : Hit::Outside;
}

void InkCanvas::updateSelectionBounds()
{
    QRectF r = m_doc ? m_doc->strokesBounds(m_selected) : QRectF();
    for (const QString &id : std::as_const(m_selObjects)) {
        const QRectF o = objectOutline(id, false).boundingRect();
        if (!o.isEmpty())
            r = r.isNull() ? o : r.united(o);
    }
    m_selBounds = r;
}

void InkCanvas::setObjectRects(const QVariantList &rects)
{
    m_objRects.clear();
    m_objRot.clear();
    for (const QVariant &v : rects) {
        const QVariantMap m = v.toMap();
        m_objRot.insert(m.value(QStringLiteral("id")).toString(), m.value(QStringLiteral("rot")).toReal());
        m_objRects.insert(m.value(QStringLiteral("id")).toString(),
                          QRectF(m.value(QStringLiteral("x")).toReal(), m.value(QStringLiteral("y")).toReal(),
                                 m.value(QStringLiteral("w")).toReal(), m.value(QStringLiteral("h")).toReal()));
    }
}

void InkCanvas::refreshObjectRects()
{
    Q_EMIT objectRectsNeeded(); // QML calls setObjectRects() right here
    if (!m_selObjects.isEmpty()) {
        QStringList keep;
        for (const QString &id : std::as_const(m_selObjects))
            if (m_objRects.contains(id))
                keep << id;
        setSelection(m_selected, keep);
        refresh();
    }
}

void InkCanvas::setSelection(QStringList ids, QStringList objectIds)
{
    const bool changed = ids != m_selected || objectIds != m_selObjects;
    m_selected = std::move(ids);
    m_selObjects = std::move(objectIds);
    updateSelectionBounds();
    if (changed) {
        refresh();
        Q_EMIT selectionChanged();
    }
    if (m_tool == QLatin1String("none")) {
        setAcceptHoverEvents(hasSelection());
        if (!hasSelection())
            unsetCursor();
    }
}

void InkCanvas::setPreview(const QTransform &transform, qreal scale)
{
    m_preview = transform;
    m_previewScale = scale;
    ++m_previewRevision;
    refresh();
    Q_EMIT previewChanged();
}

QPointF InkCanvas::previewExtent() const
{
    if (m_preview.isIdentity() || !hasSelection())
        return {};
    return m_preview.mapRect(m_selBounds).bottomRight();
}

QPointF InkCanvas::previewOffset(const QString &id) const
{
    if (m_preview.isIdentity() || !m_selObjects.contains(id))
        return {};
    const QRectF r = m_objRects.value(id);
    return PageDocument::transformedRect(r, m_preview, m_previewScale).topLeft() - r.topLeft();
}

QPolygonF InkCanvas::objectOutline(const QString &id, bool withPreview) const
{
    const QRectF r = m_objRects.value(id);
    if (r.isEmpty())
        return {};
    if (!withPreview || !m_selObjects.contains(id))
        return PageDocument::turnedRect(r, m_objRot.value(id));
    return PageDocument::turnedRect(PageDocument::transformedRect(r, m_preview, m_previewScale),
                                    m_objRot.value(id) + PageDocument::transformAngle(m_preview));
}

qreal InkCanvas::previewRotationFor(const QString &id) const
{
    return m_selObjects.contains(id) && !m_preview.isIdentity() ? PageDocument::transformAngle(m_preview) : 0;
}

qreal InkCanvas::previewScaleFor(const QString &id) const
{
    return m_selObjects.contains(id) ? m_previewScale : 1;
}

void InkCanvas::rotateSelection(qreal degrees)
{
    if (!m_doc || !hasSelection())
        return;
    refreshObjectRects();
    updateSelectionBounds();
    const QPointF c = m_selBounds.center();
    const QTransform t = QTransform().translate(c.x(), c.y()).rotate(degrees).translate(-c.x(), -c.y());
    m_doc->transformSelection(m_selected, m_selObjects, t, 1, m_objRects);
    refreshObjectRects();
    updateSelectionBounds();
    refresh();
}

QString InkCanvas::selectionStrokeTool() const
{
    QString tool;
    if (m_doc)
        for (const auto &s : m_doc->strokes())
            if (m_selected.contains(s.id)) {
                if (s.tool != QLatin1String("highlighter"))
                    return QStringLiteral("pen");
                tool = s.tool;
            }
    return tool;
}

void InkCanvas::select(const QStringList &ids, const QStringList &objectIds)
{
    refreshObjectRects();
    setSelection(ids, objectIds);
}

void InkCanvas::recolorSelection(const QColor &color)
{
    if (m_doc && !m_selected.isEmpty() && color.isValid())
        m_doc->setStrokeStyle(m_selected, color);
}

void InkCanvas::rewidthSelection(qreal width, const QString &tool)
{
    if (m_doc && !m_selected.isEmpty() && width > 0)
        m_doc->setStrokeStyle(m_selected, QColor(), width, tool);
}

void InkCanvas::restyleSelection(const QString &tool, const QColor &color, const QString &effect, qreal width)
{
    if (m_doc && !m_selected.isEmpty() && tool != QLatin1String("laser"))
        m_doc->restyleStrokes(m_selected, tool, color, InkStyle::isEffect(effect) ? effect : QString(), width);
}

void InkCanvas::selectAll()
{
    QStringList ids;
    if (m_doc)
        for (const auto &s : m_doc->strokes())
            ids << s.id;
    refreshObjectRects();
    setSelection(ids, m_objRects.keys());
}

void InkCanvas::clearSelection()
{
    if (!m_preview.isIdentity())
        setPreview({}, 1);
    setSelection({}, {});
}

void InkCanvas::deleteSelection()
{
    if (!m_doc || !hasSelection())
        return;
    const QStringList ids = m_selected, objs = m_selObjects;
    clearSelection();
    m_doc->removeSelection(ids, objs);
}

static const char *inkMime = "application/x-dormer-ink";

void InkCanvas::copySelection()
{
    if (!m_doc || !hasSelection())
        return;
    const QJsonObject sel = m_doc->selectionJson(m_selected, m_selObjects);
    auto *mime = new QMimeData;
    mime->setData(QLatin1String(inkMime), QJsonDocument(sel).toJson(QJsonDocument::Compact));
    // the boxes' text, for other apps
    QStringList texts;
    for (const QJsonValue &v : sel.value(QStringLiteral("objects")).toArray())
        if (v.toObject().value(QStringLiteral("type")).toString() == QLatin1String("text"))
            texts << v.toObject().value(QStringLiteral("md")).toString();
    if (!texts.isEmpty())
        mime->setText(texts.join(QStringLiteral("\n\n")));
    // a picture of the ink too, for other apps (2x, transparent)
    const QRectF b = m_doc->strokesBounds(m_selected);
    if (!m_selected.isEmpty() && b.isValid() && b.width() * b.height() < 4000.0 * 4000.0) {
        QImage img((b.size() * 2).toSize() + QSize(2, 2), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter ip(&img);
        ip.setRenderHint(QPainter::Antialiasing, true);
        ip.scale(2, 2);
        ip.translate(-b.topLeft());
        for (const auto &s : m_doc->strokes())
            if (m_selected.contains(s.id) && s.tool == QLatin1String("highlighter"))
                paintStroke(&ip, s);
        for (const auto &s : m_doc->strokes())
            if (m_selected.contains(s.id) && s.tool != QLatin1String("highlighter"))
                paintStroke(&ip, s);
        ip.end();
        mime->setImageData(img);
    }
    QGuiApplication::clipboard()->setMimeData(mime);
    m_lastPaste.clear();
}

void InkCanvas::cutSelection()
{
    copySelection();
    deleteSelection();
    // pasting what was cut puts it back where it was
    if (const QMimeData *mime = QGuiApplication::clipboard()->mimeData()) {
        m_lastPaste = mime->data(QLatin1String(inkMime));
        m_pasteRepeat = -1;
    }
}

void InkCanvas::duplicateSelection()
{
    if (!m_doc || !hasSelection())
        return;
    const QVariantMap ids = m_doc->insertSelection(m_doc->selectionJson(m_selected, m_selObjects), QPointF(16, 16));
    refreshObjectRects();
    setSelection(ids.value(QStringLiteral("strokes")).toStringList(), ids.value(QStringLiteral("objects")).toStringList());
}

void InkCanvas::nudge(qreal dx, qreal dy)
{
    if (!m_doc || !hasSelection())
        return;
    dx = std::max(dx, -m_selBounds.left()); // never off the top/left of the page
    dy = std::max(dy, -m_selBounds.top());
    if (dx == 0 && dy == 0)
        return;
    // a burst of arrow presses on the same selection is one undo step
    m_doc->transformSelection(m_selected, m_selObjects, QTransform::fromTranslate(dx, dy), 1, m_objRects,
                              QStringLiteral("nudge:") + (m_selected + m_selObjects).join(u','));
    refreshObjectRects();
    updateSelectionBounds();
    refresh();
}

bool InkCanvas::canPaste() const
{
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    return mime && mime->hasFormat(QLatin1String(inkMime));
}

bool InkCanvas::pasteInk()
{
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (!m_doc || !m_doc->isLoaded() || !mime || !mime->hasFormat(QLatin1String(inkMime)))
        return false;
    const QByteArray data = mime->data(QLatin1String(inkMime));
    const QJsonObject sel = QJsonDocument::fromJson(data).object();
    const QJsonArray strokes = sel.value(QStringLiteral("strokes")).toArray();
    const QJsonArray objects = sel.value(QStringLiteral("objects")).toArray();
    if (strokes.isEmpty() && objects.isEmpty())
        return false;
    // where it came from
    QRectF b;
    const auto grow = [&b](qreal x, qreal y) {
        const QRectF pt(x, y, 0.01, 0.01);
        b = b.isNull() ? pt : b.united(pt);
    };
    for (const QJsonValue &v : strokes) {
        const QJsonArray pts = v.toObject().value(QStringLiteral("pts")).toArray();
        for (int i = 0; i + 1 < pts.size(); i += 4)
            grow(pts[i].toDouble(), pts[i + 1].toDouble());
    }
    for (const QJsonValue &v : objects) {
        const QJsonObject o = v.toObject();
        grow(o.value(QStringLiteral("x")).toDouble(), o.value(QStringLiteral("y")).toDouble());
        grow(o.value(QStringLiteral("x")).toDouble() + o.value(QStringLiteral("w")).toDouble(),
             o.value(QStringLiteral("y")).toDouble() + o.value(QStringLiteral("h")).toDouble(40));
    }
    // repeated pastes step down-right; a cut pastes back in place first
    if (data == m_lastPaste)
        ++m_pasteRepeat;
    else
        m_pasteRepeat = 1;
    m_lastPaste = data;
    const qreal step = 16 * m_pasteRepeat;
    QPointF offset(step, step);
    const QRectF visible(m_offset / m_zoom, QSizeF(width(), height()) / m_zoom);
    if (!visible.intersects(b.translated(offset))) // copied somewhere else: bring it into view
        offset = visible.topLeft() + QPointF(40, 40) / m_zoom - b.topLeft();
    const QVariantMap ids = m_doc->insertSelection(sel, offset);
    refreshObjectRects();
    setSelection(ids.value(QStringLiteral("strokes")).toStringList(), ids.value(QStringLiteral("objects")).toStringList());
    return true;
}

void InkCanvas::updateCursor(const QPointF &viewPos)
{
    switch (hitSelection(viewPos)) {
    case Hit::Handle: setCursor(QCursor(Qt::SizeFDiagCursor)); break;
    case Hit::Rotate: setCursor(QCursor(Qt::OpenHandCursor)); break;
    case Hit::Inside: setCursor(QCursor(Qt::SizeAllCursor)); break;
    default:
        if (m_tool == QLatin1String("none"))
            unsetCursor(); // the page's own cursor (text, links) shows through
        else
            setCursor(QCursor(Qt::CrossCursor));
        break;
    }
}

void InkCanvas::hoverMoveEvent(QHoverEvent *e)
{
    if ((m_tool == QLatin1String("lasso") || m_tool == QLatin1String("none")) && m_drag == Drag::None)
        updateCursor(e->position());
    if (m_tool == QLatin1String("eraser")) {
        m_eraserRing = e->position();
        refresh();
    }
    QQuickItem::hoverMoveEvent(e);
}

void InkCanvas::hoverLeaveEvent(QHoverEvent *e)
{
    if (m_eraserRing && !m_active) {
        m_eraserRing.reset();
        refresh();
    }
    QQuickItem::hoverLeaveEvent(e);
}

void InkCanvas::eraseTo(const QPointF &pos, bool first)
{
    if (!m_doc)
        return;
    if (m_eraseWholeStrokes) {
        m_doc->eraseAt(pos, m_eraserRadius); // any stroke the circle touches goes
        m_eraserRing = pos * m_zoom - m_offset;
        refresh();
    } else {
        // sweep the circle from the last position, so a fast drag leaves no gaps
        const QPointF from = first ? pos : m_eraserPos;
        const qreal step = std::max<qreal>(0.5, m_eraserRadius * 0.5);
        const int steps = std::max(1, int(std::ceil(QLineF(from, pos).length() / step)));
        for (int i = first ? steps : 1; i <= steps; ++i)
            m_doc->eraseAreaAt(from + (pos - from) * (qreal(i) / steps), m_eraserRadius);
        m_eraserRing = pos * m_zoom - m_offset;
        refresh();
    }
    m_eraserPos = pos;
}

// ---- input ----
void InkCanvas::begin(const QPointF &viewPos, qreal pressure, qint64 time, const QString &device)
{
    if (!m_doc || !m_doc->isLoaded() || m_tool == QLatin1String("none") || m_replaying)
        return;
    m_active = true;
    m_lastDevice = device;
    m_t0 = time;
    const QPointF pos = toPage(viewPos);
    if (m_tool == QLatin1String("lasso")) {
        m_dragStart = pos;
        setPreview({}, 1);
        m_lastViewPos = viewPos;
        switch (hitSelection(viewPos)) {
        case Hit::Rotate: m_drag = Drag::Rotate; setCursor(QCursor(Qt::ClosedHandCursor)); break;
        case Hit::Handle: m_drag = Drag::Resize; break;
        case Hit::Inside: m_drag = Drag::Move; break;
        default:
            m_drag = Drag::Lasso;
            m_lasso = QPolygonF{pos};
            setSelection({}, {});
            break;
        }
        refresh();
        Q_EMIT drawingChanged();
        return;
    }
    if (m_tool == QLatin1String("eraser")) {
        m_doc->beginErase();
        eraseTo(pos, true);
    } else {
        m_current = {};
        m_current.tool = m_tool;
        m_current.color = m_color;
        m_current.width = m_width;
        m_current.effect = InkStyle::isEffect(m_effect) ? m_effect : QString();
        m_current.nib = m_nib;
        m_current.pts = {float(pos.x()), float(pos.y()), float(pressure), 0.f};
        m_drawShape = m_shape;
        m_shapeStart = pos;
        m_holdAnchor = pos;
        if (m_drawShape.isEmpty() && m_holdToStraighten)
            m_holdTimer.start();
        if (m_tool == QLatin1String("laser")) {
            m_laserStart = m_clock.elapsed();
            m_laserTimer.start();
        }
        refresh();
    }
    Q_EMIT drawingChanged();
}

// Lasso line, move, resize or rotate follows the pointer (view coordinates).
void InkCanvas::dragTo(const QPointF &viewPos)
{
    const QPointF pos = toPage(viewPos);
    switch (m_drag) {
    case Drag::Lasso:
        if (QLineF(m_lasso.last(), pos).length() * m_zoom >= 2) {
            m_lasso << pos;
            refresh();
        }
        break;
    case Drag::Move: {
        QPointF d = pos - m_dragStart;
        d.setX(std::max(d.x(), -m_selBounds.left())); // never off the top/left of the page
        d.setY(std::max(d.y(), -m_selBounds.top()));
        setPreview(QTransform::fromTranslate(d.x(), d.y()), 1);
        break;
    }
    case Drag::Resize: {
        // keeps the shape: scale about the top-left corner, following the pointer's larger stretch
        const QPointF a = m_selBounds.topLeft();
        const QSizeF size = m_selBounds.size();
        const qreal sx = size.width() > 1 ? (pos.x() - a.x()) / size.width() : 1;
        const qreal sy = size.height() > 1 ? (pos.y() - a.y()) / size.height() : 1;
        const qreal s = std::clamp(std::max(sx, sy), 0.1, 20.0);
        setPreview(QTransform().translate(a.x(), a.y()).scale(s, s).translate(-a.x(), -a.y()), s);
        break;
    }
    case Drag::Rotate: {
        // about the centre; Shift snaps to 15°
        const QPointF c = m_selBounds.center();
        qreal deg = qRadiansToDegrees(std::atan2(pos.y() - c.y(), pos.x() - c.x()) - std::atan2(m_dragStart.y() - c.y(), m_dragStart.x() - c.x()));
        if (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)
            deg = std::round(deg / 15) * 15;
        setPreview(QTransform().translate(c.x(), c.y()).rotate(deg).translate(-c.x(), -c.y()), 1);
        break;
    }
    case Drag::None: break;
    }
}

// a closed loop selects what's mostly inside it; with `clickPicks`, a click (or tiny loop) picks the stroke under it
void InkCanvas::selectInLasso(bool clickPicks)
{
    if (!m_doc || m_lasso.isEmpty())
        return;
    refreshObjectRects();
    const QRectF area = m_lasso.boundingRect();
    if (std::max(area.width(), area.height()) * m_zoom > 6) {
        QStringList objs;
        for (auto it = m_objRects.cbegin(); it != m_objRects.cend(); ++it)
            if (PageDocument::rectInPolygon(it.value(), m_lasso, m_objRot.value(it.key())))
                objs << it.key();
        setSelection(m_doc->strokesInPolygon(m_lasso), objs);
    }
    if (!hasSelection() && clickPicks) {
        // a click: the stroke under it, else the box under it
        const QPointF at = m_lasso.first();
        const QString id = m_doc->strokeAt(at, 4 / m_zoom);
        QString obj;
        if (id.isEmpty())
            for (auto it = m_objRects.cbegin(); it != m_objRects.cend(); ++it)
                if (PageDocument::turnedRect(it.value(), m_objRot.value(it.key())).containsPoint(at, Qt::OddEvenFill))
                    obj = it.key();
        setSelection(id.isEmpty() ? QStringList() : QStringList{id}, obj.isEmpty() ? QStringList() : QStringList{obj});
    }
}

void InkCanvas::boxSelect(const QRectF &pageRect, bool done)
{
    if (!m_doc || m_active)
        return;
    if (m_drag != Drag::Lasso) {
        setSelection({}, {});
        m_drag = Drag::Lasso;
    }
    m_lasso = QPolygonF(pageRect.normalized());
    if (done) {
        m_drag = Drag::None;
        selectInLasso(false);
        m_lasso.clear();
        Q_EMIT drawingChanged();
    }
    refresh();
}

// Type tool: a press on the selection moves/resizes/rotates it; a press on ink (not over a box) selects that stroke
// and moves it. Anything else isn't ours.
bool InkCanvas::startSelectDrag(const QPointF &viewPos)
{
    if (!m_doc || !m_doc->isLoaded() || m_replaying)
        return false;
    const QPointF pos = toPage(viewPos);
    Hit hit = hitSelection(viewPos);
    if (hit == Hit::Outside) {
        const QString id = m_doc->strokeAt(pos, 4 / m_zoom);
        refreshObjectRects();
        bool overBox = false;
        for (auto it = m_objRects.cbegin(); it != m_objRects.cend() && !overBox; ++it)
            overBox = PageDocument::turnedRect(it.value(), m_objRot.value(it.key())).containsPoint(pos, Qt::OddEvenFill);
        if (id.isEmpty() || overBox) {
            if (hasSelection())
                setSelection({}, {});
            return false;
        }
        setSelection({id}, {});
        hit = Hit::Inside;
        m_clickClears = false;
    } else {
        m_clickClears = true;
    }
    m_active = true;
    m_lastDevice = QStringLiteral("mouse");
    m_dragStart = pos;
    m_lastViewPos = viewPos;
    setPreview({}, 1);
    m_drag = hit == Hit::Rotate ? Drag::Rotate : hit == Hit::Handle ? Drag::Resize : Drag::Move;
    if (m_drag == Drag::Rotate)
        setCursor(QCursor(Qt::ClosedHandCursor));
    refresh();
    Q_EMIT drawingChanged();
    return true;
}

void InkCanvas::setShapeEnd(const QPointF &pos)
{
    const qreal pressure = m_current.pts.size() >= 3 ? m_current.pts[2] : 0.6;
    const bool constrain = QGuiApplication::keyboardModifiers() & Qt::ShiftModifier;
    const QVector<QPointF> pts = InkStyle::shapePoints(m_drawShape, m_shapeStart, pos, constrain, m_width);
    QRectF dirty = m_current.bounds;
    m_current.shape = m_drawShape; // drawn with its corners while dragging too
    m_current.pts.clear();
    qreal t = 0;
    for (int i = 0; i < pts.size(); ++i) {
        if (i > 0)
            t += QLineF(pts[i - 1], pts[i]).length() * 2; // as if drawn at 0.5 px/ms (the brush pen thins when fast)
        m_current.pts << float(pts[i].x()) << float(pts[i].y()) << float(pressure) << float(t);
    }
    m_current.updateBounds();
    dirty = dirty.united(m_current.bounds);
    const qreal w = (m_width * 2 + 4) * m_zoom;
    updateOverlay(QRectF(dirty.topLeft() * m_zoom - m_offset, dirty.size() * m_zoom).adjusted(-w, -w, w, w).toAlignedRect());
}

// The pen rested at the end of a stroke: if what was drawn is close to a straight line, it becomes one, and the end
// follows the pointer from now on (like a ruler).
void InkCanvas::holdTimeout()
{
    if (!m_active || m_drag != Drag::None || !m_drawShape.isEmpty() || m_tool == QLatin1String("eraser")
        || m_tool == QLatin1String("lasso") || m_tool == QLatin1String("none"))
        return;
    const int n = m_current.pointCount();
    if (n < 2)
        return;
    const QPointF a(m_current.pts[0], m_current.pts[1]), b(m_current.pts[(n - 1) * 4], m_current.pts[(n - 1) * 4 + 1]);
    const QLineF chord(a, b);
    if (chord.length() * m_zoom < 30)
        return;
    qreal worst = 0, path = 0;
    const QPointF dir = (b - a) / chord.length();
    for (int i = 0; i < n; ++i) {
        const QPointF p(m_current.pts[i * 4], m_current.pts[i * 4 + 1]);
        worst = std::max(worst, std::abs((p - a).x() * dir.y() - (p - a).y() * dir.x()));
        if (i > 0)
            path += QLineF(QPointF(m_current.pts[(i - 1) * 4], m_current.pts[(i - 1) * 4 + 1]), p).length();
    }
    // roughly straight: never far off the line, and no doubling back
    if (worst > std::max<qreal>(6 / m_zoom, chord.length() * 0.1) || path > chord.length() * 1.25)
        return;
    m_drawShape = QStringLiteral("line");
    setShapeEnd(b);
}

void InkCanvas::autoScrollTick()
{
    if (m_drag == Drag::None || !m_active) {
        m_scrollTimer.stop();
        return;
    }
    const qreal m = 24, speed = 0.5; // faster the further past the edge zone
    const QPointF p = m_lastViewPos;
    qreal dx = 0, dy = 0;
    if (p.x() < m) dx = -(m - p.x()) * speed - 2;
    else if (p.x() > width() - m) dx = (p.x() - width() + m) * speed + 2;
    if (p.y() < m) dy = -(m - p.y()) * speed - 2;
    else if (p.y() > height() - m) dy = (p.y() - height() + m) * speed + 2;
    if (dx == 0 && dy == 0) {
        m_scrollTimer.stop();
        return;
    }
    const QPointF before = m_offset;
    Q_EMIT autoScrollRequested(dx, dy); // QML scrolls; offsetX/Y follow synchronously
    if (m_offset != before)
        dragTo(m_lastViewPos);
}

void InkCanvas::extend(const QPointF &viewPos, qreal pressure, qint64 time)
{
    if (!m_active)
        return;
    if (m_drag != Drag::None) {
        m_lastViewPos = viewPos;
        dragTo(viewPos);
        // near the edge of the view: keep scrolling while the pointer stays there
        const qreal m = 24;
        const bool edge = viewPos.x() < m || viewPos.y() < m || viewPos.x() > width() - m || viewPos.y() > height() - m;
        if (edge && !m_scrollTimer.isActive())
            m_scrollTimer.start();
        else if (!edge)
            m_scrollTimer.stop();
        return;
    }
    const QPointF pos = toPage(viewPos);
    if (m_tool == QLatin1String("eraser")) {
        eraseTo(pos, false);
        return;
    }
    // a shape, a straightened line, or Shift held: the stroke runs from where it started to the pointer
    if (!m_drawShape.isEmpty() || (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)) {
        if (m_drawShape.isEmpty())
            m_drawShape = QStringLiteral("line");
        m_holdTimer.stop();
        setShapeEnd(pos);
        return;
    }
    const int n = m_current.pointCount();
    const QPointF last(m_current.pts[(n - 1) * 4], m_current.pts[(n - 1) * 4 + 1]);
    if (QLineF(last, pos).length() < 0.75)
        return; // skip sub-pixel jitter
    if (m_holdToStraighten && QLineF(m_holdAnchor, pos).length() * m_zoom > 3) {
        m_holdAnchor = pos; // still moving: the hold starts again
        m_holdTimer.start();
    }
    m_current.pts << float(pos.x()) << float(pos.y()) << float(pressure) << float(time - m_t0);
    // Only the end of the stroke changes: steadying reaches a few samples back, the curve one more. Repainting the
    // whole stroke on every move made long strokes (colouring in) lag behind the pointer. Leaving out jitter
    // (InkStyle::simplified) can nudge earlier points by under a pixel; the finished stroke is drawn exactly.
    const int back = std::min(n + 1, int(std::ceil(2.5 * InkStyle::steadiness())) + 4);
    // min/max by hand: QRectF's |= ignores empty rects, so uniting points left just a box round the newest one and a
    // quick stroke showed gaps until it was finished
    qreal x0 = pos.x(), y0 = pos.y(), x1 = x0, y1 = y0;
    for (int i = std::max(0, n + 1 - back - 1); i <= n; ++i) {
        x0 = std::min<qreal>(x0, m_current.pts[i * 4]);
        x1 = std::max<qreal>(x1, m_current.pts[i * 4]);
        y0 = std::min<qreal>(y0, m_current.pts[i * 4 + 1]);
        y1 = std::max<qreal>(y1, m_current.pts[i * 4 + 1]);
    }
    const QRectF dirty(QPointF(x0, y0), QPointF(x1, y1));
    const qreal w = (m_current.width * 2 + 4) * m_zoom;
    updateOverlay(QRectF(dirty.topLeft() * m_zoom - m_offset, dirty.size() * m_zoom).adjusted(-w, -w, w, w).toAlignedRect());
}

void InkCanvas::finish()
{
    if (!m_active)
        return;
    m_active = false;
    m_liveLayer = QImage(); // the finished stroke goes to the tiles
    m_liveScratch = QImage();
    m_liveLayerUpTo = 0;
    if (m_drag != Drag::None) {
        const Drag drag = m_drag;
        m_drag = Drag::None;
        m_scrollTimer.stop();
        if (drag == Drag::Rotate)
            updateCursor(m_lastViewPos);
        if (m_doc && drag == Drag::Lasso) {
            selectInLasso(true);
            m_lasso.clear();
        } else if (m_tool == QLatin1String("none") && m_preview.isIdentity() && m_clickClears) {
            setSelection({}, {}); // clicked the selection without moving it: back to typing
        } else if (m_doc && !m_preview.isIdentity()) {
            const QTransform t = m_preview;
            const qreal scale = drag == Drag::Resize ? m_previewScale : 1;
            // the boxes jump to their new place in the same frame the preview ends
            m_doc->transformSelection(m_selected, m_selObjects, t, scale, m_objRects);
            setPreview({}, 1);
            refreshObjectRects();
            updateSelectionBounds();
        }
        if (!m_preview.isIdentity())
            setPreview({}, 1);
        refresh();
        Q_EMIT drawingChanged();
        return;
    }
    if (m_tool == QLatin1String("eraser")) {
        if (m_doc)
            m_doc->endErase();
    } else if (m_current.tool == QLatin1String("laser")) {
        if (m_current.pointCount() > 0)
            m_laser.append({m_current, m_laserStart}); // fades away; never part of the page
    } else if (m_doc && m_current.pointCount() > 0) {
        const bool shape = !m_drawShape.isEmpty() && m_drawShape == m_shape;
        m_current.shape = m_drawShape;
        // Ink to Shape: a freehand line, box, ellipse or triangle becomes the clean shape
        const bool recognised = m_drawShape.isEmpty() && m_inkToShape && InkShape::toShape(m_current);
        // a shape needs some size: a click with a shape tool draws nothing
        QPolygonF outline;
        for (int i = 0; i < m_current.pointCount(); ++i)
            outline << QPointF(m_current.pts[i * 4], m_current.pts[i * 4 + 1]);
        const QRectF b = outline.boundingRect();
        if (m_drawShape.isEmpty() || std::max(b.width(), b.height()) * m_zoom >= 3) {
            m_doc->addStroke(m_current);
            if (shape)
                Q_EMIT shapeDrawn();
            if (recognised)
                Q_EMIT shapeRecognised(m_current.shape);
        }
    }
    m_drawShape.clear();
    m_holdTimer.stop();
    m_current = {};
    refresh();
    Q_EMIT drawingChanged();
}

bool InkCanvas::event(QEvent *e)
{
    return QQuickItem::event(e);
}

void InkCanvas::penBegin(const QPointF &pos, qreal pressure, bool eraserEnd)
{
    if (m_tool == QLatin1String("none") || m_replaying)
        return;
    m_tabletActive = true;
    // Flipping the pen erases for this stroke only; the chosen tool comes back on release.
    if (eraserEnd && m_tool != QLatin1String("eraser")) {
        m_toolBeforeEraser = m_tool;
        m_tool = QStringLiteral("eraser");
    }
    m_penTimer.start();
    begin(pos, pressure, 0, QStringLiteral("pen"));
}

void InkCanvas::penMove(const QPointF &pos, qreal pressure)
{
    if (m_tabletActive)
        extend(pos, pressure, m_penTimer.elapsed());
}

void InkCanvas::penEnd()
{
    if (!m_tabletActive)
        return;
    finish();
    m_tabletActive = false;
    if (!m_toolBeforeEraser.isEmpty()) {
        m_tool = m_toolBeforeEraser;
        m_toolBeforeEraser.clear();
    }
    updateInput();
}

void InkCanvas::mousePressEvent(QMouseEvent *e)
{
    if (m_tabletActive) {
        e->accept(); // mouse synthesised from the pen: swallow it, the pen path already draws
        return;
    }
    if (!m_touchDraws && e->device() && e->device()->type() == QInputDevice::DeviceType::TouchScreen) {
        e->ignore(); // a finger in "only the pen draws": the page scrolls instead
        return;
    }
    if (m_replaying) { // a drawing tool's clicks are swallowed; with Type they still reach the page
        if (m_tool == QLatin1String("none"))
            e->ignore();
        else
            e->accept();
        return;
    }
    if (m_tool == QLatin1String("none")) {
        // Type tool: ink and the selection can be picked up and moved; everything else is the page's
        if (e->button() == Qt::RightButton) {
            const QPointF at = toPage(e->position());
            if (hitSelection(e->position()) == Hit::Outside && m_doc) {
                const QString id = m_doc->strokeAt(at, 4 / m_zoom);
                if (id.isEmpty()) {
                    e->ignore();
                    return;
                }
                setSelection({id}, {});
            }
            Q_EMIT contextMenuRequested(e->position());
            e->accept();
            return;
        }
        if (!m_active && startSelectDrag(e->position()))
            e->accept();
        else
            e->ignore();
        return;
    }
    if (e->button() == Qt::RightButton) {
        // right-click: menu for the selection, or for the stroke under the pointer
        if (hitSelection(e->position()) == Hit::Outside && m_doc) {
            const QPointF at = toPage(e->position());
            const QString id = m_doc->strokeAt(at, 4 / m_zoom);
            QString obj;
            if (id.isEmpty()) {
                refreshObjectRects();
                for (auto it = m_objRects.cbegin(); it != m_objRects.cend(); ++it)
                    if (PageDocument::turnedRect(it.value(), m_objRot.value(it.key())).containsPoint(at, Qt::OddEvenFill))
                        obj = it.key();
            }
            setSelection(id.isEmpty() ? QStringList() : QStringList{id}, obj.isEmpty() ? QStringList() : QStringList{obj});
        }
        if (!hasSelection()) {
            e->ignore(); // nothing there: the page's own menu
            return;
        }
        Q_EMIT contextMenuRequested(e->position());
        e->accept();
        return;
    }
    if (m_active)
        return;
    begin(e->position(), 0.6, e->timestamp(), QStringLiteral("mouse"));
    e->accept();
}

void InkCanvas::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_tabletActive)
        extend(e->position(), 0.6, e->timestamp());
}

void InkCanvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (!m_tabletActive && e->button() == Qt::LeftButton)
        finish();
    if (m_tool == QLatin1String("lasso") || (m_tool == QLatin1String("none") && hasSelection()))
        updateCursor(e->position());
}

void InkCanvas::cancel()
{
    if (!m_active)
        return;
    m_active = false;
    m_drawShape.clear();
    m_holdTimer.stop();
    if (m_drag != Drag::None) {
        m_drag = Drag::None;
        m_scrollTimer.stop();
        m_lasso.clear();
        setPreview({}, 1);
    } else if (m_tool == QLatin1String("eraser")) {
        if (m_doc)
            m_doc->cancelErase();
        if (!m_toolBeforeEraser.isEmpty()) {
            m_tool = m_toolBeforeEraser;
            m_toolBeforeEraser.clear();
        }
    }
    m_current = {};
    refresh();
    Q_EMIT drawingChanged();
}

void InkCanvas::touchUngrabEvent()
{
    // something else took the fingers (a menu, the window losing them): keep what was drawn so far
    m_gesture = false;
    m_gestureSpan = 0;
    setKeepTouchGrab(false);
    if (m_active && m_lastDevice == QLatin1String("touch"))
        finish();
}

void InkCanvas::touchEvent(QTouchEvent *e)
{
    // One finger draws; two fingers pan and pinch-zoom the page (what was drawn since the first finger landed is
    // dropped, so a slightly early finger leaves no dot). The gesture lasts until every finger is up.
    if (e->points().isEmpty() || m_tool == QLatin1String("none")) {
        e->ignore();
        return;
    }
    if (m_replaying) {
        e->accept();
        return;
    }
    // Pen Mode "only the pen draws": fingers go through to the page underneath, which scrolls
    if (!m_touchDraws) {
        e->ignore();
        return;
    }
    // the fingers are ours until they lift: Kirigami's ColumnView would otherwise take a sideways move as a swipe
    // between columns, and Flickables as a scroll
    setKeepTouchGrab(e->type() != QEvent::TouchEnd && e->type() != QEvent::TouchCancel);
    QList<QPointF> down;
    for (const QEventPoint &p : e->points())
        if (p.state() != QEventPoint::Released)
            down << p.position();
    if (down.size() >= 2 || (m_gesture && e->type() != QEvent::TouchEnd && e->type() != QEvent::TouchCancel)) {
        if (down.size() < 2) { // one finger left after the pinch: wait for it to lift
            m_gestureSpan = 0;
            e->accept();
            return;
        }
        const QPointF centre = (down[0] + down[1]) / 2;
        const qreal span = QLineF(down[0], down[1]).length();
        if (!m_gesture || m_gestureSpan <= 0) {
            if (!m_gesture)
                cancel();
            m_gesture = true;
        } else {
            const qreal scale = m_gestureSpan > 1 && span > 1 ? span / m_gestureSpan : 1.0;
            Q_EMIT viewGesture(centre, centre - m_gestureCentre, scale);
        }
        m_gestureCentre = centre;
        m_gestureSpan = span;
        e->accept();
        return;
    }
    if (m_gesture) { // the last finger of a pan/zoom lifted
        m_gesture = false;
        m_gestureSpan = 0;
        e->accept();
        return;
    }
    const QEventPoint &pt = e->points().first();
    const qreal pressure = pt.pressure() > 0 && pt.pressure() < 1 ? pt.pressure() : 0.6;
    switch (pt.state()) {
    case QEventPoint::Pressed: begin(pt.position(), pressure, e->timestamp(), QStringLiteral("touch")); break;
    case QEventPoint::Updated: extend(pt.position(), pressure, e->timestamp()); break;
    case QEventPoint::Released: finish(); break;
    default: break;
    }
    e->accept();
}

// ---- ink replay ----
void InkCanvas::startReplay(qreal durationSec)
{
    if (!m_doc || !m_doc->isLoaded())
        return;
    if (m_replaying)
        stopReplay();
    if (m_active)
        finish();
    m_replayStrokes = m_doc->strokes();
    if (m_replayStrokes.isEmpty())
        return;
    clearSelection();
    m_replayPlan = InkReplayPlan::build(m_replayStrokes, durationSec);
    m_replayCache = QImage();
    m_replayCached = 0;
    m_replaying = true;
    m_replayClock.start();
    m_replayTimer.start();
    refresh();
    Q_EMIT replayingChanged();
    Q_EMIT replayProgressChanged();
}

void InkCanvas::stopReplay()
{
    if (!m_replaying)
        return;
    m_replaying = false;
    m_replayTimer.stop();
    m_replayStrokes.clear();
    m_replayPlan = {};
    m_replayCache = QImage();
    m_replayCached = 0;
    refresh(); // the tiles come back
    Q_EMIT replayingChanged();
    Q_EMIT replayProgressChanged();
    Q_EMIT replayFinished();
}

qreal InkCanvas::replayTime() const
{
    return m_replaying ? m_replayClock.elapsed() / 1000.0 : 0;
}

qreal InkCanvas::replayProgress() const
{
    if (!m_replaying)
        return 0;
    const qreal d = m_replayPlan.duration();
    return d > 0 ? std::clamp(replayTime() / d, 0.0, 1.0) : 1.0;
}

void InkCanvas::replayTick()
{
    if (!m_replaying)
        return;
    if (replayTime() >= m_replayPlan.duration()) {
        stopReplay();
        return;
    }
    updateOverlay();
    Q_EMIT replayProgressChanged();
}

void InkCanvas::paintReplay(QPainter *p)
{
    const qreal t = replayTime();
    const int done = m_replayPlan.completedAt(t);
    // finished strokes are painted once into a view-sized image; it starts over when the view moves or zooms
    const qreal dpr = devicePixelRatio();
    const QSize px = (QSizeF(width(), height()) * dpr).toSize();
    if (m_replayCache.size() != px || !qFuzzyCompare(m_replayCache.devicePixelRatio(), dpr) || m_replayCacheOffset != m_offset
        || !qFuzzyCompare(m_replayCacheZoom, m_zoom)) {
        m_replayCache = QImage(px.expandedTo(QSize(1, 1)), QImage::Format_ARGB32_Premultiplied);
        m_replayCache.setDevicePixelRatio(dpr);
        m_replayCache.fill(Qt::transparent);
        m_replayCached = 0;
        m_replayCacheOffset = m_offset;
        m_replayCacheZoom = m_zoom;
    }
    const QRectF view(m_offset / m_zoom, QSizeF(width(), height()) / m_zoom);
    if (m_replayCached < done) {
        QPainter cp(&m_replayCache);
        cp.setRenderHint(QPainter::Antialiasing, true);
        cp.translate(-m_offset);
        cp.scale(m_zoom, m_zoom);
        for (; m_replayCached < done; ++m_replayCached) {
            const PageDocument::Stroke &s = m_replayStrokes.at(m_replayPlan.strokeAt(m_replayCached));
            if (!s.bounds.intersects(view))
                continue;
            cp.save();
            paintStroke(&cp, s);
            cp.restore();
        }
    }
    p->drawImage(QPointF(0, 0), m_replayCache);
    // the stroke being drawn now: its first points only
    p->translate(-m_offset);
    p->scale(m_zoom, m_zoom);
    const QVector<int> counts = m_replayPlan.visibleCounts(t);
    for (int k = done; k < m_replayPlan.strokeCount() && m_replayPlan.startOf(k) <= t; ++k) {
        const int index = m_replayPlan.strokeAt(k);
        const int n = counts.value(index);
        if (n <= 0)
            continue;
        PageDocument::Stroke part = m_replayStrokes.at(index);
        part.pts.resize(std::min<qsizetype>(part.pts.size(), qsizetype(n) * 4));
        part.updateBounds();
        p->save();
        paintStroke(p, part);
        p->restore();
    }
}
