// SPDX-License-Identifier: GPL-3.0-or-later
#include "penicon.h"
#include "inkstyle.h"
#include <QConicalGradient>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

using namespace Qt::StringLiterals;

PenIcon::PenIcon(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &PenIcon::changed, this, [this] { update(); });
}

QBrush PenIcon::inkBrush(const QRectF &area, qreal scale) const
{
    if (m_effect == u"rainbow") {
        QLinearGradient g(area.topLeft(), area.topRight());
        for (int k = 0; k <= 6; ++k)
            g.setColorAt(k / 6.0, QColor::fromHsvF(k / 7.0, 0.82, 0.96));
        return QBrush(g);
    }
    if (InkStyle::isEffect(m_effect))
        return InkStyle::brush(m_kind, m_color, m_effect, area.topLeft(), scale);
    return QBrush(m_color);
}

void PenIcon::paint(QPainter *p)
{
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setRenderHint(QPainter::SmoothPixmapTransform, true);
    const qreal w = width(), h = height();
    const QPen edge(m_outline, 1);

    if (m_mode == u"dot") {
        const qreal r = std::min(w, h) / 2 - 1;
        const QRectF circle(w / 2 - r, h / 2 - r, 2 * r, 2 * r);
        p->setPen(edge);
        if (m_effect == u"rainbow") {
            QConicalGradient g(circle.center(), 90);
            for (int k = 0; k <= 6; ++k)
                g.setColorAt(k / 6.0, QColor::fromHsvF(std::fmod(k / 6.0, 1.0), 0.82, 0.96));
            p->setBrush(g);
        } else {
            p->setBrush(inkBrush(circle, 0.3));
        }
        p->drawEllipse(circle);
        return;
    }

    if (m_mode == u"sample") {
        // a loose wave across the item, heavier in the middle like a real stroke
        PageDocument::Stroke s;
        s.tool = m_kind;
        s.color = m_color;
        s.effect = m_effect;
        s.width = m_width;
        const bool hl = m_kind == u"highlighter";
        const qreal margin = std::max<qreal>(m_width, 4);
        const int steps = 48;
        for (int i = 0; i <= steps; ++i) {
            const qreal t = qreal(i) / steps;
            const qreal x = margin + t * (w - 2 * margin);
            const qreal y = h / 2 + (hl ? 0.12 : 0.28) * (h - 2 * margin) * std::sin(t * 2 * M_PI * 1.25);
            s.pts << float(x) << float(y) << float(0.45 + 0.55 * std::sin(t * M_PI)) << float(i * 8);
        }
        s.updateBounds();
        InkStyle::paintStroke(p, s);
        return;
    }

    // icon: the pen lies diagonally, tip at the bottom left
    const qreal L = std::min(w, h) * 1.28;
    p->translate(w / 2, h / 2);
    p->rotate(-45);
    const qreal x0 = -L / 2;
    const auto rect = [&](qreal from, qreal to, qreal thick) { return QRectF(x0 + from * L, -thick / 2, (to - from) * L, thick); };
    const QColor metal(0xa9, 0xae, 0xb5), dark(0x4a, 0x4e, 0x55);
    p->setPen(edge);

    if (m_kind == u"pencil") {
        const qreal t = L * 0.21;
        QPainterPath wood;
        wood.moveTo(x0 + 0.08 * L, -t * 0.12);
        wood.lineTo(x0 + 0.30 * L, -t / 2);
        wood.lineTo(x0 + 0.30 * L, t / 2);
        wood.lineTo(x0 + 0.08 * L, t * 0.12);
        wood.closeSubpath();
        p->setBrush(QColor(0xe8, 0xc6, 0x9b));
        p->drawPath(wood);
        QPainterPath lead;
        lead.moveTo(x0, 0);
        lead.lineTo(x0 + 0.09 * L, -t * 0.15);
        lead.lineTo(x0 + 0.09 * L, t * 0.15);
        lead.closeSubpath();
        const QRectF body = rect(0.30, 0.84, t);
        p->setBrush(inkBrush(body, 0.22));
        p->drawPath(lead);
        p->drawRect(body);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(255, 255, 255, 70)); // a facet catching the light
        p->drawRect(QRectF(body.left(), body.top() + 1, body.width(), t * 0.28));
        p->setPen(edge);
        p->setBrush(metal);
        p->drawRect(rect(0.84, 0.91, t));
        p->setBrush(QColor(0xef, 0x8f, 0xa0));
        p->drawRoundedRect(rect(0.91, 1.0, t), t * 0.25, t * 0.25);
        return;
    }

    if (m_kind == u"highlighter") {
        const qreal t = L * 0.30;
        QPainterPath tip; // chisel
        tip.moveTo(x0, -t * 0.32);
        tip.lineTo(x0 + 0.13 * L, -t * 0.32);
        tip.lineTo(x0 + 0.13 * L, t * 0.32);
        tip.lineTo(x0 + 0.05 * L, t * 0.32);
        tip.closeSubpath();
        const QRectF body = rect(0.26, 1.0, t);
        p->setBrush(inkBrush(body, 0.22));
        p->drawPath(tip);
        p->setBrush(QColor(0xd9, 0xdc, 0xe0));
        p->drawRect(rect(0.13, 0.27, t * 0.72));
        p->setBrush(inkBrush(body, 0.22));
        p->drawRoundedRect(body, t * 0.2, t * 0.2);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(255, 255, 255, 80));
        p->drawRect(QRectF(body.left() + 2, body.top() + 1.5, body.width() - 4, t * 0.22));
        return;
    }

    // pen: metal cone with the ink at its point, dark grip, body in the ink
    const qreal t = L * 0.19;
    QPainterPath cone;
    cone.moveTo(x0 + 0.06 * L, -t * 0.12);
    cone.lineTo(x0 + 0.20 * L, -t * 0.42);
    cone.lineTo(x0 + 0.20 * L, t * 0.42);
    cone.lineTo(x0 + 0.06 * L, t * 0.12);
    cone.closeSubpath();
    p->setBrush(metal);
    p->drawPath(cone);
    QPainterPath point;
    point.moveTo(x0, 0);
    point.lineTo(x0 + 0.07 * L, -t * 0.14);
    point.lineTo(x0 + 0.07 * L, t * 0.14);
    point.closeSubpath();
    const QRectF body = rect(0.34, 1.0, t);
    p->setBrush(inkBrush(body, 0.22));
    p->drawPath(point);
    p->setBrush(dark);
    p->drawRect(rect(0.20, 0.35, t * 0.9));
    p->setBrush(inkBrush(body, 0.22));
    p->drawRoundedRect(body, t * 0.35, t * 0.35);
    p->setPen(Qt::NoPen);
    p->setBrush(QColor(255, 255, 255, 70));
    p->drawRect(QRectF(body.left() + 1, body.top() + 1, body.width() - 3, t * 0.25));
}

QStringList InkLook::effects() const
{
    return InkStyle::effects();
}

QColor InkLook::baseColor(const QString &effect) const
{
    return InkStyle::baseColor(effect);
}
