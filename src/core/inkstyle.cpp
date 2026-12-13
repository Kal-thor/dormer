// SPDX-License-Identifier: GPL-3.0-or-later
#include "inkstyle.h"
#include <QHash>
#include <QImage>
#include <QLinearGradient>
#include <QMutex>
#include <QPainter>
#include <QPainterPath>
#include <cmath>
#include <functional>

using namespace Qt::StringLiterals;

namespace {
// ---- tileable value noise: lattice values wrap every `period` cells, so the textures repeat seamlessly ----
float hash(int x, int y, int seed)
{
    quint32 h = quint32(x) * 374761393u + quint32(y) * 668265263u + quint32(seed) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xffffff) / float(0xffffff);
}

float smooth(float t) { return t * t * (3 - 2 * t); }

float noise(float x, float y, int period, int seed)
{
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const float fx = smooth(x - x0), fy = smooth(y - y0);
    const auto at = [&](int i, int j) { return hash(((i % period) + period) % period, ((j % period) + period) % period, seed); };
    const float a = at(x0, y0), b = at(x0 + 1, y0), c = at(x0, y0 + 1), d = at(x0 + 1, y0 + 1);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}

// fractal noise over a tile of `size` px; `period` cells across the tile at the coarsest octave
float fbm(int px, int py, int size, int period, int seed, int octaves = 4)
{
    float sum = 0, amp = 0.5f, norm = 0;
    for (int o = 0; o < octaves; ++o) {
        const int p = period << o;
        sum += amp * noise(float(px) / size * p, float(py) / size * p, p, seed + o * 101);
        norm += amp;
        amp *= 0.5f;
    }
    return sum / norm;
}

QColor mix(const QColor &a, const QColor &b, float t)
{
    t = std::clamp(t, 0.f, 1.f);
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t, a.alphaF() + (b.alphaF() - a.alphaF()) * t);
}

QColor ramp(const QList<QColor> &stops, float t)
{
    t = std::clamp(t, 0.f, 1.f) * float(stops.size() - 1);
    const int i = std::min(int(t), int(stops.size()) - 2);
    return mix(stops.at(i), stops.at(i + 1), t - float(i));
}

struct Metal { QColor dark, mid, light; };
const QHash<QString, Metal> &metals()
{
    static const QHash<QString, Metal> m{
        {u"gold"_s, {QColor(0x7a, 0x55, 0x0e), QColor(0xcf, 0x9b, 0x22), QColor(0xff, 0xec, 0x9e)}},
        {u"silver"_s, {QColor(0x5a, 0x61, 0x6b), QColor(0xa7, 0xb0, 0xba), QColor(0xf6, 0xf8, 0xfb)}},
        {u"rosegold"_s, {QColor(0x86, 0x4a, 0x45), QColor(0xd0, 0x8c, 0x84), QColor(0xfb, 0xdd, 0xd5)}},
        {u"bronze"_s, {QColor(0x55, 0x33, 0x15), QColor(0xa3, 0x66, 0x2c), QColor(0xec, 0xb9, 0x7e)}},
    };
    return m;
}

constexpr int Tile = 128;

QImage makeEffectTile(const QString &effect)
{
    QImage img(Tile, Tile, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < Tile; ++y) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < Tile; ++x) {
            QColor c;
            if (effect == u"galaxy") {
                // deep violet nebula drifting into blue and magenta, scattered with stars
                const float n = fbm(x, y, Tile, 3, 11), m = fbm(x, y, Tile, 2, 23);
                c = ramp({QColor(0x0b, 0x05, 0x22), QColor(0x29, 0x10, 0x63), QColor(0x58, 0x22, 0xa8), QColor(0xb4, 0x38, 0xb0),
                          QColor(0xff, 0x86, 0xd6)},
                         (n - 0.28f) / 0.48f);
                c = mix(c, QColor(0x27, 0x5a, 0xe0), 0.45f * std::clamp((m - 0.45f) * 2.5f, 0.f, 1.f));
                const float star = hash(x, y, 7);
                if (star > 0.985f)
                    c = mix(c, Qt::white, 0.55f + 0.45f * (star - 0.985f) / 0.015f);
                else if (hash(x >> 1, y >> 1, 9) > 0.993f)
                    c = mix(c, QColor(0xff, 0xf6, 0xd8), 0.9f);
            } else if (effect == u"lava") {
                // dark crust split by glowing veins
                const float n = fbm(x, y, Tile, 3, 5), m = fbm(x, y, Tile, 4, 17);
                const float vein = std::pow(1 - std::abs(2 * n - 1), 3.f);
                c = ramp({QColor(0x22, 0x03, 0x00), QColor(0x74, 0x0c, 0x00), QColor(0xd0, 0x26, 0x00), QColor(0xff, 0x66, 0x00),
                          QColor(0xff, 0xb3, 0x1f), QColor(0xff, 0xf2, 0xa6)},
                         0.18f + 0.9f * vein + 0.35f * (m - 0.5f));
            } else if (effect == u"ocean") {
                // deep blue to turquoise water with flecks of foam
                const float n = fbm(x, y, Tile, 3, 31), m = fbm(x, y, Tile, 4, 37);
                c = ramp({QColor(0x03, 0x1b, 0x46), QColor(0x0a, 0x4a, 0x8a), QColor(0x0f, 0x84, 0xb8), QColor(0x2a, 0xc3, 0xcf),
                          QColor(0x9c, 0xf0, 0xee)},
                         (n - 0.25f) / 0.55f);
                const float foam = 1 - std::abs(2 * m - 1);
                if (foam > 0.92f)
                    c = mix(c, Qt::white, (foam - 0.92f) / 0.08f * 0.75f);
            } else if (const auto it = metals().constFind(effect); it != metals().cend()) {
                // brushed metal: light and dark bands that catch the light as the stroke turns, plus a few glints
                const float n = fbm(x, y, Tile, 2, 41);
                const float band = 0.5f + 0.5f * std::sin(n * 9.f + float(x + y) / Tile * 2 * float(M_PI) * 2);
                c = band < 0.5f ? mix(it->dark, it->mid, band * 2) : mix(it->mid, it->light, (band - 0.5f) * 2);
                if (hash(x, y, 43) > 0.994f)
                    c = mix(c, Qt::white, 0.85f);
            } else {
                c = Qt::black;
            }
            line[x] = c.rgba();
        }
    }
    return img;
}

// graphite grain: the colour, with holes where the paper shows through. Pixels are either fully there or not, so
// the overlapping round caps of neighbouring segments don't build up darker dots.
QImage makePencilTile(const QColor &color)
{
    constexpr int size = 64;
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    const QRgb on = qPremultiply(color.rgba());
    for (int y = 0; y < size; ++y) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < size; ++x) {
            const float paper = fbm(x, y, size, 8, 51, 2); // paper tooth, a little streaky
            line[x] = hash(x, y, 53) < 0.58f + 0.5f * paper ? on : 0;
        }
    }
    return img;
}

QImage cachedTile(const QString &key, const std::function<QImage()> &make)
{
    // ink is painted on the scene graph's render thread too
    static QMutex lock;
    static QHash<QString, QImage> cache;
    QMutexLocker guard(&lock);
    if (const auto it = cache.constFind(key); it != cache.cend())
        return *it;
    if (cache.size() > 64)
        cache.clear();
    const QImage img = make();
    cache.insert(key, img);
    return img;
}
} // namespace

QStringList InkStyle::effects()
{
    return {u"rainbow"_s, u"galaxy"_s, u"lava"_s, u"ocean"_s, u"gold"_s, u"silver"_s, u"rosegold"_s, u"bronze"_s};
}

bool InkStyle::isEffect(const QString &key)
{
    return !key.isEmpty() && effects().contains(key);
}

QColor InkStyle::baseColor(const QString &effect)
{
    static const QHash<QString, QColor> base{
        {u"rainbow"_s, QColor(0xd9, 0x3b, 0x8c)}, {u"galaxy"_s, QColor(0x5a, 0x2a, 0xb0)}, {u"lava"_s, QColor(0xe0, 0x45, 0x0a)},
        {u"ocean"_s, QColor(0x12, 0x7f, 0xb8)},   {u"gold"_s, QColor(0xcf, 0x9b, 0x22)},   {u"silver"_s, QColor(0xa7, 0xb0, 0xba)},
        {u"rosegold"_s, QColor(0xd0, 0x8c, 0x84)}, {u"bronze"_s, QColor(0xa3, 0x66, 0x2c)},
    };
    return base.value(effect);
}

QColor InkStyle::rainbowAt(qreal length)
{
    return QColor::fromHsvF(std::fmod(length / 220.0, 1.0), 0.82, 0.96);
}

QBrush InkStyle::brush(const QString &tool, const QColor &color, const QString &effect, const QPointF &origin, qreal scale)
{
    QImage tile;
    if (isEffect(effect) && effect != u"rainbow")
        tile = cachedTile(u"fx:"_s + effect, [&] { return makeEffectTile(effect); });
    else if (tool == u"pencil" && effect.isEmpty())
        tile = cachedTile(u"pencil:"_s + color.name(QColor::HexArgb), [&] { return makePencilTile(color); });
    if (tile.isNull())
        return QBrush(effect == u"rainbow" ? rainbowAt(0) : color);
    QBrush b(tile);
    b.setTransform(QTransform().translate(origin.x(), origin.y()).scale(scale, scale));
    return b;
}

qreal InkStyle::pressureWidth(const QString &tool, qreal base, qreal p)
{
    p = std::clamp(p, 0.0, 1.0);
    if (tool == u"pencil")
        return base * (0.55 + 0.45 * p); // a pencil thins less than a pen
    return base * (0.3 + 0.7 * p);
}

void InkStyle::paintStroke(QPainter *p, const PageDocument::Stroke &s)
{
    const int n = s.pointCount();
    if (n == 0)
        return;
    const auto pt = [&](int i) { return QPointF(s.pts[i * 4], s.pts[i * 4 + 1]); };
    const bool rainbow = s.effect == u"rainbow";
    const bool textured = isEffect(s.effect) || s.tool == u"pencil";
    if (textured)
        p->setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (s.tool == u"highlighter") {
        // one path, so overlapping segments don't darken; translucent so text shows through
        QPainterPath path(pt(0));
        for (int i = 1; i < n; ++i)
            path.lineTo(pt(i));
        if (n == 1)
            path.lineTo(pt(0) + QPointF(0.1, 0));
        QBrush b;
        if (rainbow) {
            // the hues sweep across the stroke
            const QRectF r = s.bounds;
            QLinearGradient g(r.topLeft(), r.width() >= r.height() ? r.topRight() : r.bottomLeft());
            for (int k = 0; k <= 6; ++k)
                g.setColorAt(k / 6.0, QColor::fromHsvF(k / 7.0, 0.7, 1.0));
            b = QBrush(g);
        } else if (isEffect(s.effect)) {
            b = brush(s.tool, s.color, s.effect, pt(0));
        }
        if (b.style() == Qt::NoBrush) {
            QColor c = s.color;
            c.setAlphaF(0.38);
            p->setPen(QPen(c, s.width, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);
            p->drawPath(path);
            return;
        }
        p->save();
        p->setOpacity(p->opacity() * 0.45);
        p->setPen(QPen(b, s.width, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        p->drawPath(path);
        p->restore();
        return;
    }
    const QBrush b = rainbow ? QBrush(rainbowAt(0)) : textured ? brush(s.tool, s.color, s.effect, pt(0)) : QBrush(s.color);
    if (n == 1) {
        p->setPen(Qt::NoPen);
        p->setBrush(b);
        const qreal r = pressureWidth(s.tool, s.width, s.pts[2]) / 2;
        p->drawEllipse(pt(0), r, r);
        return;
    }
    // per-segment width from pressure, round caps hide the joins
    QPen pen(b, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    qreal along = 0;
    for (int i = 1; i < n; ++i) {
        if (rainbow) {
            along += QLineF(pt(i - 1), pt(i)).length();
            pen.setColor(rainbowAt(along));
        }
        pen.setWidthF(pressureWidth(s.tool, s.width, (s.pts[(i - 1) * 4 + 2] + s.pts[i * 4 + 2]) / 2));
        p->setPen(pen);
        p->drawLine(pt(i - 1), pt(i));
    }
}
