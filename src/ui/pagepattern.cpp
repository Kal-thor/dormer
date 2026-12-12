// SPDX-License-Identifier: GPL-3.0-or-later
#include "pagepattern.h"
#include <QPainter>
#include <cmath>

PagePattern::PagePattern(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &PagePattern::changed, this, [this] { update(); });
}

void PagePattern::paint(QPainter *p)
{
    if (m_pattern == QLatin1String("plain") || m_spacing < 4)
        return;
    const qreal s = m_spacing;
    const qreal w = width(), h = height();
    // first grid position at or before the viewport origin, in viewport coordinates
    const qreal x0 = -std::fmod(m_offsetX, s);
    const qreal yRef = m_pattern == QLatin1String("ruled") ? m_firstLine : 0;
    qreal y0 = std::fmod(yRef - m_offsetY, s);
    if (y0 > 0)
        y0 -= s;

    if (m_pattern == QLatin1String("dots")) {
        p->setPen(Qt::NoPen);
        p->setBrush(m_lineColor);
        const qreal r = std::max<qreal>(1.2, s / 22.0);
        for (qreal y = y0; y <= h + s; y += s)
            for (qreal x = x0; x <= w + s; x += s)
                p->drawEllipse(QPointF(x, y), r, r);
        return;
    }

    QPen pen(m_lineColor);
    pen.setCosmetic(true);
    pen.setWidthF(1.0);
    p->setPen(pen);
    p->setRenderHint(QPainter::Antialiasing, false);
    for (qreal y = y0; y <= h + s; y += s) {
        if (m_pattern == QLatin1String("ruled") && y + m_offsetY < m_firstLine - 0.5)
            continue;
        p->drawLine(QPointF(0, std::round(y)), QPointF(w, std::round(y)));
    }
    if (m_pattern == QLatin1String("grid"))
        for (qreal x = x0; x <= w + s; x += s)
            p->drawLine(QPointF(std::round(x), 0), QPointF(std::round(x), h));
}
