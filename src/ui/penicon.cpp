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
    // the picture is a texture: at a fractional position it would be filtered (blurred) onto the screen
    setSmooth(false);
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
            const qreal y = h / 2 + (hl ? 0.12 : 0.28 - 0.1 * (m_kind == u"brush")) * (h - 2 * margin) * std::sin(t * 2 * M_PI * 1.25);
            s.pts << float(x) << float(y) << float(0.45 + 0.55 * std::sin(t * M_PI)) << float(i * 8);
        }
        s.updateBounds();
        if (m_kind == u"laser")
            InkStyle::paintLaser(p, s, 0);
        else
            InkStyle::paintStroke(p, s);
        return;
    }

    if (m_look == u"onenote") {
        paintOneNote(p);
        return;
    }

    // icon: the tip end of the pen, upright and pointing down (like OneNote's pen gallery): a band in the ink at the
    // top, a body in a lighter shade of it, and the point in the ink
    // Crisp at small sizes: whole-pixel geometry, and every point on a pixel centre so the 1 px outline covers one
    // row/column of pixels instead of smearing half over two; the item itself sits on whole pixels (see the
    // constructor). The outline is a darker shade of the ink, opaque, so it reads as an edge rather than a halo.
    const qreal H = std::floor(h - 2), W = std::floor(std::min(w - 2, H * 0.78));
    const qreal left = std::floor((w - W) / 2), top = 1;
    const auto P = [&](qreal u, qreal v) {
        return QPointF(std::floor(left + u * W) + 0.5, std::floor(top + v * H) + 0.5);
    };
    const QRectF area(left, top, W, H);
    const QBrush ink = inkBrush(area, 0.18);
    const QColor base = InkStyle::isEffect(m_effect) ? InkStyle::baseColor(m_effect) : m_color;
    QColor edgeColor = base.lightnessF() > 0.55 ? base.darker(185) : base.darker(140);
    if (base.lightnessF() < 0.2)
        edgeColor = m_outline.alpha() > 0 ? QColor(m_outline.red(), m_outline.green(), m_outline.blue()) : QColor(90, 90, 90);
    QPen line(edgeColor, 1);
    line.setJoinStyle(Qt::MiterJoin);
    const auto poly = [&](std::initializer_list<QPointF> pts, const QBrush &fill) {
        p->setPen(line);
        p->setBrush(fill);
        p->drawPolygon(QPolygonF(QList<QPointF>(pts)));
    };
    // a lighter shade of the ink (the ink with white over it), so the whole pen reads as its colour
    const QColor sheen(255, 255, 255, 95);
    const auto tintPath = [&](const QPainterPath &path) {
        p->setPen(Qt::NoPen);
        p->setBrush(ink);
        p->drawPath(path);
        p->setBrush(sheen);
        p->drawPath(path);
        p->setPen(line);
        p->setBrush(Qt::NoBrush);
        p->drawPath(path);
    };
    const auto tint = [&](std::initializer_list<QPointF> pts) {
        QPainterPath path;
        path.addPolygon(QPolygonF(QList<QPointF>(pts)));
        path.closeSubpath();
        tintPath(path);
    };
    const auto band = [&](qreal u0, qreal u1, qreal v1) {
        QPainterPath path;
        path.addRoundedRect(QRectF(P(u0, 0), P(u1, v1)), W * 0.08, W * 0.08);
        p->setPen(line);
        p->setBrush(ink);
        p->drawPath(path);
    };

    if (m_kind == u"highlighter") {
        band(0.08, 0.92, 0.3);
        tint({P(0.08, 0.3), P(0.92, 0.3), P(0.92, 0.52), P(0.74, 0.64), P(0.26, 0.64), P(0.08, 0.52)});
        poly({P(0.26, 0.64), P(0.74, 0.64), P(0.74, 0.8), P(0.26, 0.98)}, ink); // chisel
        return;
    }
    if (m_kind == u"pencil-eraser") {
        // the eraser end of a pencil, pointing down like the pens: yellow wood, a metal ferrule, the rubber in its colour
        const QColor wood(0xf2, 0xc2, 0x2e), metal(0xc9, 0xcd, 0xd3);
        poly({P(0.2, 0.0), P(0.8, 0.0), P(0.8, 0.4), P(0.2, 0.4)}, wood);
        p->setPen(QPen(QColor(0, 0, 0, 60), 1));
        p->drawLine(P(0.4, 0.02), P(0.4, 0.38)); // the pencil's facets
        p->drawLine(P(0.6, 0.02), P(0.6, 0.38));
        QPainterPath ferrule;
        ferrule.addRoundedRect(QRectF(P(0.16, 0.4), P(0.84, 0.64)), W * 0.05, W * 0.05);
        QLinearGradient shine(P(0.16, 0), P(0.84, 0));
        shine.setColorAt(0, metal.darker(125));
        shine.setColorAt(0.35, QColor(0xf4, 0xf5, 0xf7));
        shine.setColorAt(1, metal.darker(140));
        p->setPen(line);
        p->setBrush(shine);
        p->drawPath(ferrule);
        p->setPen(QPen(QColor(0, 0, 0, 90), 1));
        p->drawLine(P(0.18, 0.48), P(0.82, 0.48)); // crimp rings
        p->drawLine(P(0.18, 0.56), P(0.82, 0.56));
        QPainterPath rubber; // a little worn and rounded at the end
        rubber.moveTo(P(0.2, 0.64));
        rubber.lineTo(P(0.8, 0.64));
        rubber.lineTo(P(0.8, 0.86));
        rubber.cubicTo(P(0.8, 0.99), P(0.2, 0.99), P(0.2, 0.86));
        rubber.closeSubpath();
        p->setPen(line);
        p->setBrush(ink);
        p->drawPath(rubber);
        return;
    }
    if (m_kind == u"eraser") {
        // a chunky block eraser lying at a slant, unlike the slim upright pens: rubber in its colour on the left, a blue
        // paper sleeve on the right, and a darker edge underneath for depth
        const qreal S = std::min(w, h) - 2;
        const QPointF centre(w / 2, h / 2);
        const qreal bw = S * 0.92, bh = S * 0.5, depth = S * 0.1, r = S * 0.08;
        p->save();
        p->translate(centre);
        p->rotate(-28);
        const QRectF top(-bw / 2, -bh / 2 - depth / 2, bw, bh), side = top.translated(0, depth);
        // the edge below
        QPainterPath under;
        under.addRoundedRect(side, r, r);
        p->setPen(line);
        p->setBrush(m_color.darker(150));
        p->drawPath(under);
        QPainterPath face;
        face.addRoundedRect(top, r, r);
        p->setBrush(inkBrush(top, 0.18));
        p->drawPath(face);
        // the sleeve over the right half, with its own darker edge
        const qreal split = top.left() + bw * 0.48;
        QPainterPath sleeveSide;
        sleeveSide.addRect(QRectF(split, side.top(), side.right() - split - r * 0.3, side.height()));
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(0x2f, 0x55, 0xa4));
        p->drawPath(sleeveSide.intersected(under));
        QPainterPath sleeve;
        sleeve.addRect(QRectF(split, top.top(), top.right() - split, bh));
        p->setBrush(QColor(0x4f, 0x7f, 0xd6));
        p->drawPath(sleeve.intersected(face));
        p->setPen(line);
        p->setBrush(Qt::NoBrush);
        p->drawPath(face);
        p->drawLine(QPointF(split, top.top()), QPointF(split, side.bottom()));
        // a shine along the top
        p->setPen(QPen(QColor(255, 255, 255, 140), std::max<qreal>(1, S * 0.05), Qt::SolidLine, Qt::RoundCap));
        p->drawLine(QPointF(top.left() + r * 1.5, top.top() + bh * 0.25), QPointF(split - r, top.top() + bh * 0.25));
        p->restore();
        return;
    }
    if (m_kind == u"laser") {
        QPainterPath dev;
        dev.addRoundedRect(QRectF(P(0.22, 0.02), P(0.78, 0.58)), W * 0.12, W * 0.12);
        tintPath(dev);
        p->setPen(line);
        const qreal r = W * 0.13;
        p->setBrush(ink);
        p->drawEllipse(P(0.5, 0.3), r, r);
        // the beam, glowing
        QColor glow = m_color;
        glow.setAlphaF(0.35);
        p->setPen(QPen(glow, W * 0.22, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(P(0.5, 0.64), P(0.5, 0.95));
        p->setPen(QPen(m_color, W * 0.09, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(P(0.5, 0.64), P(0.5, 0.95));
        return;
    }
    band(0.2, 0.8, 0.22);
    if (m_kind == u"fountain") {
        poly({P(0.2, 0.22), P(0.8, 0.22), P(0.8, 0.4), P(0.2, 0.4)}, ink);
        QPainterPath nib; // a shield-shaped nib with a breather hole and a slit
        nib.moveTo(P(0.2, 0.4));
        nib.lineTo(P(0.8, 0.4));
        nib.cubicTo(P(0.82, 0.62), P(0.62, 0.8), P(0.5, 0.98));
        nib.cubicTo(P(0.38, 0.8), P(0.18, 0.62), P(0.2, 0.4));
        tintPath(nib);
        p->setBrush(ink);
        p->drawEllipse(P(0.5, 0.6), W * 0.07, W * 0.07);
        p->setPen(QPen(line.color(), 1));
        p->drawLine(P(0.5, 0.64), P(0.5, 0.95));
        poly({P(0.44, 0.88), P(0.56, 0.88), P(0.5, 0.98)}, ink);
        return;
    }
    if (m_kind == u"brush") {
        tint({P(0.2, 0.22), P(0.8, 0.22), P(0.74, 0.46), P(0.26, 0.46)});
        QPainterPath tuft; // the brush hairs, a teardrop in the ink
        tuft.moveTo(P(0.28, 0.46));
        tuft.lineTo(P(0.72, 0.46));
        tuft.cubicTo(P(0.78, 0.66), P(0.62, 0.82), P(0.5, 0.99));
        tuft.cubicTo(P(0.4, 0.82), P(0.2, 0.66), P(0.28, 0.46));
        p->setPen(line);
        p->setBrush(ink);
        p->drawPath(tuft);
        return;
    }
    if (m_kind == u"pencil") {
        poly({P(0.2, 0.22), P(0.8, 0.22), P(0.8, 0.42), P(0.2, 0.42)}, ink);
        poly({P(0.2, 0.42), P(0.8, 0.42), P(0.5, 0.98)}, QColor(0xf0, 0xd9, 0xb5)); // sharpened wood
        p->setPen(QPen(line.color(), 0.8));
        p->drawLine(P(0.4, 0.42), P(0.47, 0.72));
        p->drawLine(P(0.6, 0.42), P(0.53, 0.72));
        poly({P(0.39, 0.77), P(0.61, 0.77), P(0.5, 0.98)}, ink); // graphite
        return;
    }
    // pen: white cone, the point in the ink
    poly({P(0.2, 0.22), P(0.8, 0.22), P(0.8, 0.42), P(0.2, 0.42)}, ink);
    tint({P(0.2, 0.42), P(0.8, 0.42), P(0.5, 0.98)});
    poly({P(0.38, 0.75), P(0.62, 0.75), P(0.5, 0.98)}, ink);
}

// OneNote's Draw tab: every tool is a white pen with a thin dark grey outline, upright and pointing down; the ink
// (or its effect texture) fills only a rounded cap band at the top and the tip. Erasers are a white/pink block.
// Same box as the Dormer look; every outline point sits on a pixel centre (for odd line widths) so edges stay crisp.
void PenIcon::paintOneNote(QPainter *p)
{
    const qreal w = width(), h = height();
    const qreal H = std::floor(h - 2), W = std::floor(std::min(w - 2, H * 0.78));
    const qreal left = std::floor((w - W) / 2), top = 1;
    const int lw = std::max(1, int(std::lround(H / 32)));
    const qreal half = (lw % 2) ? 0.5 : 0.0;
    // a point on the pixel grid (for outlined shapes)
    const auto P = [&](qreal u, qreal v) {
        return QPointF(std::round(left + u * W) + half, std::round(top + v * H) + half);
    };
    const QRectF area(left, top, W, H);
    const QBrush ink = inkBrush(area, 0.18);
    const QColor body(0xfc, 0xfc, 0xfc), edgeColor(0x4a, 0x4a, 0x4a);
    QPen line(edgeColor, lw);
    line.setJoinStyle(Qt::RoundJoin);
    line.setCapStyle(Qt::RoundCap);
    const auto shape = [&](const QPainterPath &path, const QBrush &fill) {
        p->setPen(line);
        p->setBrush(fill);
        p->drawPath(path);
    };
    const auto polyPath = [&](std::initializer_list<QPointF> pts) {
        QPainterPath path;
        path.addPolygon(QPolygonF(QList<QPointF>(pts)));
        path.closeSubpath();
        return path;
    };
    const qreal rad = std::max<qreal>(1.5, W * 0.12);
    const auto rounded = [&](qreal u0, qreal v0, qreal u1, qreal v1, qreal r) {
        QPainterPath path;
        path.addRoundedRect(QRectF(P(u0, v0), P(u1, v1)), r, r);
        return path;
    };
    // the cap band: a rounded rectangle, its lower corners square where it meets the body
    const auto capBand = [&](qreal u0, qreal u1, qreal v1, const QBrush &fill) {
        const QPointF a = P(u0, 0), b = P(u1, v1);
        QPainterPath path;
        path.moveTo(a.x(), b.y());
        path.lineTo(a.x(), a.y() + rad);
        path.quadTo(a.x(), a.y(), a.x() + rad, a.y());
        path.lineTo(b.x() - rad, a.y());
        path.quadTo(b.x(), a.y(), b.x(), a.y() + rad);
        path.lineTo(b.x(), b.y());
        path.closeSubpath();
        shape(path, fill);
    };

    if (m_kind == u"eraser" || m_kind == u"pencil-eraser") {
        // a block: white sleeve over the top half, the rubber in its colour below
        const QPainterPath block = rounded(0.1, 0.04, 0.9, 0.96, rad);
        p->setPen(Qt::NoPen);
        p->setBrush(ink);
        p->drawPath(block);
        QPainterPath upper;
        upper.addRect(QRectF(QPointF(0, 0), QPointF(w, P(0, 0.52).y())));
        p->setBrush(body);
        p->drawPath(block.intersected(upper));
        p->setPen(line);
        p->setBrush(Qt::NoBrush);
        p->drawPath(block);
        p->drawLine(P(0.1, 0.52), P(0.9, 0.52));
        return;
    }
    if (m_kind == u"highlighter") {
        shape(polyPath({P(0.04, 0.3), P(0.96, 0.3), P(0.96, 0.46), P(0.78, 0.6), P(0.22, 0.6), P(0.04, 0.46)}), body);
        shape(polyPath({P(0.22, 0.6), P(0.78, 0.6), P(0.78, 0.84), P(0.22, 0.98)}), ink); // chisel
        capBand(0.04, 0.96, 0.3, ink);
        return;
    }
    if (m_kind == u"laser") {
        QPainterPath dev = rounded(0.16, 0.0, 0.84, 0.66, rad);
        shape(dev, body);
        // the bottom of the pointer in the ink, clipped to its rounded outline
        QPainterPath foot;
        foot.addRect(QRectF(QPointF(0, P(0, 0.52).y()), QPointF(w, h)));
        p->setPen(Qt::NoPen);
        p->setBrush(ink);
        p->drawPath(dev.intersected(foot));
        p->setPen(line);
        p->setBrush(Qt::NoBrush);
        p->drawPath(dev);
        p->drawLine(P(0.16, 0.52), P(0.84, 0.52));
        // the beam out of the bottom
        shape(rounded(0.42, 0.66, 0.58, 0.98, W * 0.06), ink);
        // the button: an ink ring with a dot
        // the button: an ink ring with a dot; at ribbon size just a solid dot (a 1 px ring smears into a blob)
        const QPointF c(std::round(left + 0.5 * W) + half, std::round(top + 0.27 * H) + half);
        p->setPen(Qt::NoPen);
        p->setBrush(ink);
        if (W < 30) {
            const qreal r = std::max<qreal>(1.5, std::round(W * 0.16) + 0.5);
            p->drawEllipse(c, r, r);
            return;
        }
        const qreal r = std::round(W * 0.2);
        p->setPen(QPen(ink, std::max(lw, int(std::lround(W * 0.08)))));
        p->setBrush(Qt::NoBrush);
        p->drawEllipse(c, r, r);
        p->setPen(Qt::NoPen);
        p->setBrush(ink);
        const qreal d = r * 0.42;
        p->drawEllipse(c, d, d);
        return;
    }
    const qreal u0 = 0.14, u1 = 0.86, bandV = 0.28;
    if (m_kind == u"pencil") {
        shape(polyPath({P(u0, bandV), P(u1, bandV), P(u1, 0.36), P(0.5, 0.98), P(u0, 0.36)}), body);
        shape(polyPath({P(0.34, 0.7), P(0.66, 0.7), P(0.5, 0.98)}), ink); // the sharpened point
        capBand(u0, u1, bandV, body);
        // two thin stripes of the ink across the band, on whole pixel rows
        const qreal x0 = P(u0, 0).x() + lw / 2.0, x1 = P(u1, 0).x() - lw / 2.0;
        const qreal y0 = P(0, 0).y() + lw / 2.0, y1 = P(0, bandV).y() - lw / 2.0;
        const qreal t = std::max<qreal>(1, std::round((y1 - y0) / 5));
        const qreal gap = std::round((y1 - y0 - 2 * t) / 3);
        p->setPen(Qt::NoPen);
        p->setBrush(ink);
        p->drawRect(QRectF(x0, y0 + gap, x1 - x0, t));
        p->drawRect(QRectF(x0, y1 - gap - t, x1 - x0, t));
        return;
    }
    if (m_kind == u"fountain") {
        shape(polyPath({P(u0, bandV), P(u1, bandV), P(u1, 0.4), P(0.5, 0.99), P(u0, 0.4)}), body);
        // the nib: a shield in the ink with a breather hole and a slit down to the point
        QPainterPath nib;
        nib.moveTo(P(0.5, 0.56));
        nib.cubicTo(P(0.66, 0.56), P(0.7, 0.66), P(0.68, 0.7));
        nib.lineTo(P(0.5, 0.99));
        nib.lineTo(P(0.32, 0.7));
        nib.cubicTo(P(0.3, 0.66), P(0.34, 0.56), P(0.5, 0.56));
        shape(nib, ink);
        const QPointF hole = P(0.5, 0.7);
        const qreal hr = std::max<qreal>(1.0, W * 0.07);
        p->setPen(QPen(edgeColor, lw));
        p->setBrush(body);
        p->drawEllipse(hole, hr, hr);
        if (W >= 30)
            p->drawLine(QPointF(hole.x(), hole.y() + hr), P(0.5, 0.95));
        capBand(u0, u1, bandV, ink);
        return;
    }
    if (m_kind == u"brush") {
        shape(polyPath({P(u0, bandV), P(u1, bandV), P(u1, 0.4), P(0.68, 0.54), P(0.32, 0.54), P(u0, 0.4)}), body);
        QPainterPath tuft; // the soft hairs, a rounded teardrop in the ink
        tuft.moveTo(P(0.32, 0.54));
        tuft.lineTo(P(0.68, 0.54));
        tuft.cubicTo(P(0.78, 0.7), P(0.66, 0.88), P(0.5, 0.99));
        tuft.cubicTo(P(0.34, 0.88), P(0.22, 0.7), P(0.32, 0.54));
        shape(tuft, ink);
        capBand(u0, u1, bandV, ink);
        return;
    }
    // pen: straight body tapering to a cone, the point in the ink
    // the cone ends in a small flat point; the ink fills its lower part (edge points interpolated along the cone)
    const qreal tv = 0.72, tu = u1 + (0.56 - u1) * (tv - 0.42) / (0.98 - 0.42);
    shape(polyPath({P(u0, bandV), P(u1, bandV), P(u1, 0.42), P(0.56, 0.98), P(0.44, 0.98), P(u0, 0.42)}), body);
    shape(polyPath({P(1 - tu, tv), P(tu, tv), P(0.56, 0.98), P(0.44, 0.98)}), ink);
    capBand(u0, u1, bandV, ink);
}

QStringList InkLook::effects() const
{
    return InkStyle::effects();
}

QColor InkLook::baseColor(const QString &effect) const
{
    return InkStyle::baseColor(effect);
}
