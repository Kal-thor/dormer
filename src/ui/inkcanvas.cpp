// SPDX-License-Identifier: GPL-3.0-or-later
#include "inkcanvas.h"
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
#include <QTouchEvent>
#include <cmath>

InkCanvas::InkCanvas(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setOpaquePainting(false);
    updateInput();
}

void InkCanvas::setDocument(PageDocument *doc)
{
    if (m_doc == doc)
        return;
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    m_doc = doc;
    if (m_doc)
        connect(m_doc, &PageDocument::strokesChanged, this, [this] {
            // undo, sync or erase can remove selected strokes: keep only the ones still there
            QStringList keep;
            for (const auto &s : m_doc->strokes())
                if (m_selected.contains(s.id))
                    keep << s.id;
            setSelection(keep);
            update();
        });
    clearSelection();
    update();
    Q_EMIT documentChanged();
}

void InkCanvas::setTool(const QString &tool)
{
    if (tool == m_tool)
        return;
    if (m_active)
        finish();
    if (tool != QLatin1String("lasso"))
        clearSelection();
    m_tool = tool;
    updateInput();
    Q_EMIT toolChanged();
}

void InkCanvas::updateInput()
{
    const bool on = m_tool != QLatin1String("none");
    const bool lasso = m_tool == QLatin1String("lasso");
    setAcceptedMouseButtons(on ? (lasso ? Qt::LeftButton | Qt::RightButton : Qt::LeftButton) : Qt::NoButton);
    setAcceptTouchEvents(on);
    setAcceptHoverEvents(lasso);
    if (on)
        setCursor(QCursor(m_tool == QLatin1String("eraser") ? Qt::PointingHandCursor : Qt::CrossCursor));
    else
        unsetCursor();
}

void InkCanvas::setOffsetX(qreal x)
{
    if (x == m_offset.x())
        return;
    m_offset.setX(x);
    update();
    Q_EMIT offsetChanged();
}

void InkCanvas::setOffsetY(qreal y)
{
    if (y == m_offset.y())
        return;
    m_offset.setY(y);
    update();
    Q_EMIT offsetChanged();
}

void InkCanvas::setZoom(qreal z)
{
    z = std::clamp(z, 0.1, 8.0);
    if (qFuzzyCompare(z, m_zoom))
        return;
    m_zoom = z;
    update();
    Q_EMIT offsetChanged();
}

// ---- drawing ----
static qreal pressureWidth(qreal base, qreal p)
{
    return base * (0.3 + 0.7 * std::clamp(p, 0.0, 1.0));
}

void InkCanvas::paintStroke(QPainter *p, const PageDocument::Stroke &s)
{
    const int n = s.pointCount();
    if (n == 0)
        return;
    const auto pt = [&](int i) { return QPointF(s.pts[i * 4], s.pts[i * 4 + 1]); };
    if (s.tool == QLatin1String("highlighter")) {
        // one path, so overlapping segments don't darken; translucent so text shows through
        QColor c = s.color;
        c.setAlphaF(0.38);
        QPen pen(c, s.width, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
        p->setPen(pen);
        p->setBrush(Qt::NoBrush);
        QPainterPath path(pt(0));
        for (int i = 1; i < n; ++i)
            path.lineTo(pt(i));
        if (n == 1)
            path.lineTo(pt(0) + QPointF(0.1, 0));
        p->drawPath(path);
        return;
    }
    if (n == 1) {
        p->setPen(Qt::NoPen);
        p->setBrush(s.color);
        const qreal r = pressureWidth(s.width, s.pts[2]) / 2;
        p->drawEllipse(pt(0), r, r);
        return;
    }
    // pen: per-segment width from pressure, round caps hide the joins
    QPen pen(s.color, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    for (int i = 1; i < n; ++i) {
        pen.setWidthF(pressureWidth(s.width, (s.pts[(i - 1) * 4 + 2] + s.pts[i * 4 + 2]) / 2));
        p->setPen(pen);
        p->drawLine(pt(i - 1), pt(i));
    }
}

void InkCanvas::paint(QPainter *p)
{
    if (!m_doc)
        return;
    p->setRenderHint(QPainter::Antialiasing, true);
    p->translate(-m_offset);
    p->scale(m_zoom, m_zoom);
    const QRectF visible(m_offset / m_zoom, QSizeF(width(), height()) / m_zoom);
    const bool sel = !m_selected.isEmpty();
    const QTransform base = p->transform();
    const auto draw = [&](const PageDocument::Stroke &s) {
        if (sel && m_selected.contains(s.id)) {
            p->setTransform(m_preview * base); // dragged/resized live; committed on release
            paintStroke(p, s);
            p->setTransform(base);
        } else if (s.bounds.intersects(visible)) {
            paintStroke(p, s);
        }
    };
    // selected strokes get a soft glow underneath
    if (sel) {
        p->setTransform(m_preview * base);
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
        p->setTransform(base);
    }
    // highlighter under pen, like a real highlighter under ink
    for (const auto &s : m_doc->strokes())
        if (s.tool == QLatin1String("highlighter"))
            draw(s);
    if (m_active && m_current.tool == QLatin1String("highlighter"))
        paintStroke(p, m_current);
    for (const auto &s : m_doc->strokes())
        if (s.tool != QLatin1String("highlighter"))
            draw(s);
    if (m_active && m_current.tool == QLatin1String("pen"))
        paintStroke(p, m_current);

    // selection box, handle and the lasso line are drawn in view pixels
    p->resetTransform();
    if (sel) {
        const QRectF r = selectionViewRect();
        QPen dash(m_selColor, 1, Qt::DashLine);
        p->setPen(dash);
        p->setBrush(Qt::NoBrush);
        p->drawRect(r);
        p->setPen(QPen(Qt::white, 1));
        p->setBrush(m_selColor);
        p->drawRect(QRectF(r.bottomRight() - QPointF(5, 5), QSizeF(10, 10)));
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

// ---- lasso selection ----
QRectF InkCanvas::selectionViewRect() const
{
    const QRectF r = m_preview.mapRect(m_selBounds);
    return QRectF(r.topLeft() * m_zoom - m_offset, r.size() * m_zoom).adjusted(-3, -3, 3, 3);
}

InkCanvas::Hit InkCanvas::hitSelection(const QPointF &viewPos) const
{
    if (m_selected.isEmpty())
        return Hit::Outside;
    const QRectF r = selectionViewRect();
    if (QRectF(r.bottomRight() - QPointF(9, 9), QSizeF(18, 18)).contains(viewPos))
        return Hit::Handle;
    return r.contains(viewPos) ? Hit::Inside : Hit::Outside;
}

void InkCanvas::updateSelectionBounds()
{
    m_selBounds = m_doc ? m_doc->strokesBounds(m_selected) : QRectF();
}

void InkCanvas::setSelection(QStringList ids)
{
    const bool changed = ids != m_selected;
    m_selected = std::move(ids);
    updateSelectionBounds();
    if (changed) {
        update();
        Q_EMIT selectionChanged();
    }
}

void InkCanvas::select(const QStringList &ids)
{
    setSelection(ids);
}

void InkCanvas::selectAll()
{
    QStringList ids;
    if (m_doc)
        for (const auto &s : m_doc->strokes())
            ids << s.id;
    setSelection(ids);
}

void InkCanvas::clearSelection()
{
    m_preview = {};
    setSelection({});
}

void InkCanvas::deleteSelection()
{
    if (!m_doc || m_selected.isEmpty())
        return;
    const QStringList ids = m_selected;
    clearSelection();
    m_doc->removeStrokes(ids);
}

static const char *inkMime = "application/x-dormer-ink";

void InkCanvas::copySelection()
{
    if (!m_doc || m_selected.isEmpty())
        return;
    const QJsonArray strokes = m_doc->strokesJson(m_selected);
    auto *mime = new QMimeData;
    mime->setData(QLatin1String(inkMime), QJsonDocument(QJsonObject{{QStringLiteral("strokes"), strokes}}).toJson(QJsonDocument::Compact));
    // a picture of it too, for other apps (2x, transparent)
    const QRectF b = m_selBounds;
    if (b.isValid() && b.width() * b.height() < 4000.0 * 4000.0) {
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
    if (!m_doc || m_selected.isEmpty())
        return;
    const qreal step = 16;
    setSelection(m_doc->insertStrokes(m_doc->strokesJson(m_selected), QPointF(step, step)));
}

void InkCanvas::nudge(qreal dx, qreal dy)
{
    if (!m_doc || m_selected.isEmpty())
        return;
    dx = std::max(dx, -m_selBounds.left()); // never off the top/left of the page
    dy = std::max(dy, -m_selBounds.top());
    if (dx == 0 && dy == 0)
        return;
    m_doc->moveStrokes(m_selected, dx, dy);
    updateSelectionBounds();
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
    const QJsonArray strokes = QJsonDocument::fromJson(data).object().value(QStringLiteral("strokes")).toArray();
    if (strokes.isEmpty())
        return false;
    // where it came from
    QRectF b;
    for (const QJsonValue &v : strokes) {
        const QJsonArray pts = v.toObject().value(QStringLiteral("pts")).toArray();
        for (int i = 0; i + 1 < pts.size(); i += 4) {
            const QRectF pt(pts[i].toDouble(), pts[i + 1].toDouble(), 0.01, 0.01);
            b = b.isNull() ? pt : b.united(pt);
        }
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
    setSelection(m_doc->insertStrokes(strokes, offset));
    return true;
}

void InkCanvas::updateCursor(const QPointF &viewPos)
{
    switch (hitSelection(viewPos)) {
    case Hit::Handle: setCursor(QCursor(Qt::SizeFDiagCursor)); break;
    case Hit::Inside: setCursor(QCursor(Qt::SizeAllCursor)); break;
    default: setCursor(QCursor(Qt::CrossCursor)); break;
    }
}

void InkCanvas::hoverMoveEvent(QHoverEvent *e)
{
    if (m_tool == QLatin1String("lasso") && m_drag == Drag::None)
        updateCursor(e->position());
    QQuickPaintedItem::hoverMoveEvent(e);
}

// ---- input ----
void InkCanvas::begin(const QPointF &viewPos, qreal pressure, qint64 time, const QString &device)
{
    if (!m_doc || !m_doc->isLoaded() || m_tool == QLatin1String("none"))
        return;
    m_active = true;
    m_lastDevice = device;
    m_t0 = time;
    const QPointF pos = toPage(viewPos);
    if (m_tool == QLatin1String("lasso")) {
        m_dragStart = pos;
        m_preview = {};
        m_previewScale = 1;
        switch (hitSelection(viewPos)) {
        case Hit::Handle: m_drag = Drag::Resize; break;
        case Hit::Inside: m_drag = Drag::Move; break;
        default:
            m_drag = Drag::Lasso;
            m_lasso = QPolygonF{pos};
            setSelection({});
            break;
        }
        update();
        Q_EMIT drawingChanged();
        return;
    }
    if (m_tool == QLatin1String("eraser")) {
        m_doc->beginErase();
        m_doc->eraseAt(pos, m_eraserRadius);
    } else {
        m_current = {};
        m_current.tool = m_tool;
        m_current.color = m_color;
        m_current.width = m_width;
        m_current.pts = {float(pos.x()), float(pos.y()), float(pressure), 0.f};
        update();
    }
    Q_EMIT drawingChanged();
}

void InkCanvas::extend(const QPointF &viewPos, qreal pressure, qint64 time)
{
    if (!m_active)
        return;
    const QPointF pos = toPage(viewPos);
    if (m_drag == Drag::Lasso) {
        if (QLineF(m_lasso.last(), pos).length() * m_zoom >= 2) {
            m_lasso << pos;
            update();
        }
        return;
    }
    if (m_drag == Drag::Move) {
        QPointF d = pos - m_dragStart;
        d.setX(std::max(d.x(), -m_selBounds.left())); // never off the top/left of the page
        d.setY(std::max(d.y(), -m_selBounds.top()));
        m_preview = QTransform::fromTranslate(d.x(), d.y());
        update();
        return;
    }
    if (m_drag == Drag::Resize) {
        // keeps the shape: scale about the top-left corner, following the pointer's larger stretch
        const QPointF a = m_selBounds.topLeft();
        const QSizeF size = m_selBounds.size();
        const qreal sx = size.width() > 1 ? (pos.x() - a.x()) / size.width() : 1;
        const qreal sy = size.height() > 1 ? (pos.y() - a.y()) / size.height() : 1;
        m_previewScale = std::clamp(std::max(sx, sy), 0.1, 20.0);
        m_preview = QTransform().translate(a.x(), a.y()).scale(m_previewScale, m_previewScale).translate(-a.x(), -a.y());
        update();
        return;
    }
    if (m_tool == QLatin1String("eraser")) {
        m_doc->eraseAt(pos, m_eraserRadius);
        return;
    }
    const int n = m_current.pointCount();
    const QPointF last(m_current.pts[(n - 1) * 4], m_current.pts[(n - 1) * 4 + 1]);
    if (QLineF(last, pos).length() < 0.75)
        return; // skip sub-pixel jitter
    m_current.pts << float(pos.x()) << float(pos.y()) << float(pressure) << float(time - m_t0);
    const qreal w = (m_width + 2) * m_zoom;
    update(QRectF(last * m_zoom - m_offset, pos * m_zoom - m_offset).normalized().adjusted(-w, -w, w, w).toAlignedRect());
}

void InkCanvas::finish()
{
    if (!m_active)
        return;
    m_active = false;
    if (m_drag != Drag::None) {
        const Drag drag = m_drag;
        m_drag = Drag::None;
        if (m_doc && drag == Drag::Lasso) {
            // a closed loop selects what's mostly inside it; a click (or tiny loop) picks the stroke under it
            const QRectF area = m_lasso.boundingRect();
            if (std::max(area.width(), area.height()) * m_zoom > 6)
                setSelection(m_doc->strokesInPolygon(m_lasso));
            if (m_selected.isEmpty()) {
                const QString id = m_doc->strokeAt(m_lasso.first(), 4 / m_zoom);
                setSelection(id.isEmpty() ? QStringList() : QStringList{id});
            }
            m_lasso.clear();
        } else if (m_doc && !m_preview.isIdentity()) {
            const QTransform t = m_preview;
            const qreal scale = drag == Drag::Resize ? m_previewScale : 1;
            m_preview = {};
            if (t.dx() != 0 || t.dy() != 0 || scale != 1)
                m_doc->transformStrokes(m_selected, t, scale);
            updateSelectionBounds();
        }
        m_preview = {};
        update();
        Q_EMIT drawingChanged();
        return;
    }
    if (m_tool == QLatin1String("eraser")) {
        if (m_doc)
            m_doc->endErase();
    } else if (m_doc && m_current.pointCount() > 0) {
        m_doc->addStroke(m_current);
    }
    m_current = {};
    update();
    Q_EMIT drawingChanged();
}

bool InkCanvas::event(QEvent *e)
{
    return QQuickPaintedItem::event(e);
}

void InkCanvas::penBegin(const QPointF &pos, qreal pressure, bool eraserEnd)
{
    if (m_tool == QLatin1String("none"))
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
    if (m_tool == QLatin1String("none")) {
        e->ignore();
        return;
    }
    if (e->button() == Qt::RightButton) {
        // right-click: menu for the selection, or for the stroke under the pointer
        if (hitSelection(e->position()) == Hit::Outside && m_doc) {
            const QString id = m_doc->strokeAt(toPage(e->position()), 4 / m_zoom);
            setSelection(id.isEmpty() ? QStringList() : QStringList{id});
        }
        if (!m_selected.isEmpty())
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
    if (m_tool == QLatin1String("lasso"))
        updateCursor(e->position());
}

void InkCanvas::touchEvent(QTouchEvent *e)
{
    // One finger draws (two-finger pan/zoom comes with the mobile layout).
    if (e->points().isEmpty() || m_tool == QLatin1String("none")) {
        e->ignore();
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
