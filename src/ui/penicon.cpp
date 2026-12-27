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

// Draw gallery reference: the barrel is open to the toolbar, not white-filled.
// Work in a 32-unit square with a 2-unit outline; only the marker uses the full width.
void PenIcon::paintOneNote(QPainter *p)
{
    const bool marker = m_kind == u"highlighter";
    const qreal scale = std::min(height() / 32., width() / (marker ? 24. : 20.));
    if (scale <= 0)
        return;
    p->save();
    p->translate(std::round(width() / 2), (height() - 32 * scale) / 2);
    p->scale(scale, scale);
    const QColor edge = m_outline.lightnessF() > 0.5 ? QColor(250, 250, 250) : QColor(53, 55, 59);
    const QBrush ink = inkBrush(QRectF(-9, 1, 18, 30), 0.18 / scale);
    const QPen outline(edge, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    const auto draw = [&](const QPainterPath &path, const QBrush &fill = Qt::NoBrush) {
        p->setPen(outline);
        p->setBrush(fill);
        p->drawPath(path);
    };
    const auto polygon = [&](std::initializer_list<QPointF> points, const QBrush &fill) {
        QPainterPath path;
        path.addPolygon(QPolygonF(QList<QPointF>(points)));
        path.closeSubpath();
        draw(path, fill);
    };
    const auto band = [&](qreal r, qreal y, qreal bottom, const QBrush &fill) {
        polygon({{-r, y}, {r, y}, {r, bottom}, {-r, bottom}}, fill);
    };

    if (m_kind == u"eraser" || m_kind == u"pencil-eraser") {
        QPainterPath rubber;
        rubber.moveTo(-7, 20);
        rubber.lineTo(-7, 25);
        rubber.quadTo(-7, 29, -3, 29);
        rubber.lineTo(3, 29);
        rubber.quadTo(7, 29, 7, 25);
        rubber.lineTo(7, 20);
        rubber.closeSubpath();
        draw(rubber, QColor(250, 112, 222));
        band(9, 10, 20, Qt::NoBrush);
        band(9, 1, 10, QColor(155, 158, 163, 100));
    } else if (marker) {
        polygon({{-5, 22}, {5, 22}, {5, 27}, {-5, 31}}, ink);
        QPainterPath neck;
        neck.moveTo(-11, 11);
        neck.lineTo(-11, 13);
        neck.quadTo(-6, 17, -5, 22);
        neck.lineTo(5, 22);
        neck.quadTo(6, 17, 11, 13);
        neck.lineTo(11, 11);
        draw(neck);
        band(11, 1, 11, ink);
    } else if (m_kind == u"laser") {
        p->setPen(QPen(ink, 3, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(0, 21, 0, 29);
        p->setBrush(ink);
        p->drawEllipse(QPointF(0, 29), 1.2, 1.2);
        QPainterPath housing;
        housing.moveTo(-9, 2);
        housing.lineTo(-9, 17);
        housing.lineTo(9, 17);
        housing.lineTo(9, 2);
        draw(housing);
        polygon({{-9, 17}, {9, 17}, {9, 19}, {7, 21}, {-7, 21}, {-9, 19}}, ink);
        p->setBrush(ink);
        p->drawEllipse(QPointF(0, 10), 3.5, 3.5);
    } else if (m_kind == u"pencil") {
        // A single band, straight facets and exposed wood distinguish it from the curved brush.
        band(6, 1, 7, ink);
        band(6, 7, 20, Qt::NoBrush);
        p->drawLine(0, 7, 0, 20);
        polygon({{-6, 20}, {6, 20}, {3, 25}, {-3, 25}}, QColor(236, 187, 130));
        polygon({{-3, 25}, {3, 25}, {0, 31}}, ink);
    } else if (m_kind == u"brush") {
        // OneNote's brush pen: two stacked ink bands (cap and ferrule), an open tapering barrel and a small
        // ink drop at the point. No breather hole or slit, so it cannot be mistaken for the fountain pen.
        QPainterPath drop;
        drop.moveTo(-3.4, 22.6);
        drop.quadTo(0, 21.2, 3.4, 22.6);
        drop.cubicTo(2.6, 25.5, 1.4, 27.6, 0, 29.8);
        drop.cubicTo(-1.4, 27.6, -2.6, 25.5, -3.4, 22.6);
        drop.closeSubpath();
        p->setPen(Qt::NoPen);
        p->setBrush(ink);
        p->drawPath(drop);
        QPainterPath barrel;
        barrel.moveTo(-5.5, 10.4);
        barrel.lineTo(-5.5, 14);
        barrel.cubicTo(-5.5, 21, -2.6, 26.5, 0, 30.5);
        barrel.cubicTo(2.6, 26.5, 5.5, 21, 5.5, 14);
        barrel.lineTo(5.5, 10.4);
        draw(barrel);
        band(8.5, 1, 5.3, ink);
        band(6.5, 5.3, 10.4, ink);
    } else if (m_kind == u"fountain") {
        polygon({{-7, 10}, {7, 10}, {7, 17}, {0, 30}, {-7, 17}}, Qt::NoBrush);
        band(8, 1, 10, ink);
        p->setBrush(edge);
        p->drawEllipse(QPointF(0, 16), 1.5, 1.5);
        p->drawLine(0, 17, 0, 29);
    } else {
        polygon({{-9, 11}, {9, 11}, {4, 23}, {-4, 23}}, Qt::NoBrush); // hollow cone
        polygon({{-3, 23}, {3, 23}, {1, 30}, {-1, 30}}, ink);
        band(9, 1, 11, ink);
    }
    p->restore();
}

QStringList InkLook::effects() const
{
    return InkStyle::effects();
}

QColor InkLook::baseColor(const QString &effect) const
{
    return InkStyle::baseColor(effect);
}
