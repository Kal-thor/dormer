// SPDX-License-Identifier: GPL-3.0-or-later
#include "inkcanvas.h"
#include <QCursor>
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
        connect(m_doc, &PageDocument::strokesChanged, this, [this] { update(); });
    update();
    Q_EMIT documentChanged();
}

void InkCanvas::setTool(const QString &tool)
{
    if (tool == m_tool)
        return;
    if (m_active)
        finish();
    m_tool = tool;
    updateInput();
    Q_EMIT toolChanged();
}

void InkCanvas::updateInput()
{
    const bool on = m_tool != QLatin1String("none");
    setAcceptedMouseButtons(on ? Qt::LeftButton : Qt::NoButton);
    setAcceptTouchEvents(on);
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
    // highlighter under pen, like a real highlighter under ink
    for (const auto &s : m_doc->strokes())
        if (s.tool == QLatin1String("highlighter") && s.bounds.intersects(visible))
            paintStroke(p, s);
    if (m_active && m_current.tool == QLatin1String("highlighter"))
        paintStroke(p, m_current);
    for (const auto &s : m_doc->strokes())
        if (s.tool != QLatin1String("highlighter") && s.bounds.intersects(visible))
            paintStroke(p, s);
    if (m_active && m_current.tool == QLatin1String("pen"))
        paintStroke(p, m_current);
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
    begin(e->position(), 0.6, e->timestamp(), QStringLiteral("mouse"));
    e->accept();
}

void InkCanvas::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_tabletActive)
        extend(e->position(), 0.6, e->timestamp());
}

void InkCanvas::mouseReleaseEvent(QMouseEvent *)
{
    if (!m_tabletActive)
        finish();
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
