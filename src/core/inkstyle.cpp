// SPDX-License-Identifier: GPL-3.0-or-later
#include "inkstyle.h"
#include <algorithm>
#include <atomic>
#include <QHash>
#include <QImage>
#include <QLinearGradient>
#include <QMutex>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>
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
float fbm(float px, float py, int size, int period, int seed, int octaves = 4)
{
    float sum = 0, amp = 0.5f, norm = 0;
    for (int o = 0; o < octaves; ++o) {
        const int p = period << o;
        sum += amp * noise(px / size * p, py / size * p, p, seed + o * 101);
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

// `res` pixels per texture pixel: zoomed-in ink gets a finer texture instead of a magnified (blurry) one. Smooth
// parts are sampled finer; specks (stars, glints, grain) keep their size in page pixels and stay crisp.
QImage makeEffectTile(const QString &effect, int res)
{
    QImage img(Tile * res, Tile * res, QImage::Format_ARGB32_Premultiplied);
    for (int yy = 0; yy < Tile * res; ++yy) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(yy));
        for (int xx = 0; xx < Tile * res; ++xx) {
            const float x = float(xx) / res, y = float(yy) / res; // texture coordinates (page pixels)
            const int ix = xx / res, iy = yy / res;
            QColor c;
            if (effect == u"galaxy") {
                // deep violet nebula drifting into blue and magenta, scattered with stars
                const float n = fbm(x, y, Tile, 3, 11), m = fbm(x, y, Tile, 2, 23);
                c = ramp({QColor(0x0b, 0x05, 0x22), QColor(0x29, 0x10, 0x63), QColor(0x58, 0x22, 0xa8), QColor(0xb4, 0x38, 0xb0),
                          QColor(0xff, 0x86, 0xd6)},
                         (n - 0.28f) / 0.48f);
                c = mix(c, QColor(0x27, 0x5a, 0xe0), 0.45f * std::clamp((m - 0.45f) * 2.5f, 0.f, 1.f));
                const float star = hash(ix, iy, 7);
                if (star > 0.985f)
                    c = mix(c, Qt::white, 0.55f + 0.45f * (star - 0.985f) / 0.015f);
                else if (hash(ix >> 1, iy >> 1, 9) > 0.993f)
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
                const float band = 0.5f + 0.5f * std::sin(n * 9.f + (x + y) / Tile * 2 * float(M_PI) * 2);
                c = band < 0.5f ? mix(it->dark, it->mid, band * 2) : mix(it->mid, it->light, (band - 0.5f) * 2);
                if (hash(ix, iy, 43) > 0.994f)
                    c = mix(c, Qt::white, 0.85f);
            } else {
                c = Qt::black;
            }
            line[xx] = c.rgba();
        }
    }
    return img;
}

// graphite grain: the colour, with holes where the paper shows through. Pixels are either fully there or not, so
// the overlapping round caps of neighbouring segments don't build up darker dots.
QImage makePencilTile(const QColor &color, int res)
{
    constexpr int size = 64;
    QImage img(size * res, size * res, QImage::Format_ARGB32_Premultiplied);
    const QRgb on = qPremultiply(color.rgba());
    for (int yy = 0; yy < size * res; ++yy) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(yy));
        for (int xx = 0; xx < size * res; ++xx) {
            const int x = xx / res, y = yy / res;
            const float paper = fbm(float(x), float(y), size, 8, 51, 2); // paper tooth, a little streaky
            line[xx] = hash(x, y, 53) < 0.58f + 0.5f * paper ? on : 0;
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

// screen pixels per page pixel for what this painter draws (its transform and the device's pixel ratio)
static qreal deviceScaleOf(QPainter *p)
{
    const QTransform t = p->combinedTransform();
    const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : 1;
    return std::sqrt(std::abs(t.determinant())) * dpr;
}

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

QBrush InkStyle::brush(const QString &tool, const QColor &color, const QString &effect, const QPointF &origin, qreal scale,
                       qreal deviceScale)
{
    // 1, 2 or 4 texture pixels per page pixel, whichever covers the screen pixels
    const int res = deviceScale > 2.01 ? 4 : deviceScale > 1.01 ? 2 : 1;
    const QString r = u'@' + QString::number(res);
    QImage tile;
    if (isEffect(effect) && effect != u"rainbow")
        tile = cachedTile(u"fx:"_s + effect + r, [&] { return makeEffectTile(effect, res); });
    else if (tool == u"pencil" && effect.isEmpty())
        tile = cachedTile(u"pencil:"_s + color.name(QColor::HexArgb) + r, [&] { return makePencilTile(color, res); });
    if (tile.isNull())
        return QBrush(effect == u"rainbow" ? rainbowAt(0) : color);
    QBrush b(tile);
    b.setTransform(QTransform().translate(origin.x(), origin.y()).scale(scale / res, scale / res));
    return b;
}

qreal InkStyle::pressureWidth(const QString &tool, qreal base, qreal p)
{
    p = std::clamp(p, 0.0, 1.0);
    if (tool == u"pencil")
        return base * (0.55 + 0.45 * p); // a pencil thins less than a pen
    if (tool == u"brush")
        return base * (0.2 + std::pow(p, 1.4)); // a brush swells with pressure
    if (tool == u"fountain")
        return base * (0.7 + 0.3 * p);
    return base * (0.3 + 0.7 * p);
}

void InkStyle::paintLaser(QPainter *p, const PageDocument::Stroke &raw, qreal age0, qreal fadeAfter, qreal fadeFor)
{
    const PageDocument::Stroke s = smoothed(raw, 3);
    // a glowing trail whose tail fades: each point's age is age0 minus its own time
    const int n = s.pointCount();
    if (n == 0)
        return;
    const auto pt = [&](int i) { return QPointF(s.pts[i * 4], s.pts[i * 4 + 1]); };
    const auto alphaAt = [&](int i) { return std::clamp(1.0 - (age0 - s.pts[i * 4 + 3] - fadeAfter) / fadeFor, 0.0, 1.0); };
    p->save();
    for (int pass = 0; pass < 3; ++pass) {
        const qreal w = s.width * (pass == 0 ? 3.2 : pass == 1 ? 1.0 : 0.35);
        for (int i = 1; i < std::max(n, 2); ++i) {
            const int a = n > 1 ? i - 1 : 0, b = n > 1 ? i : 0;
            const qreal alpha = alphaAt(b);
            if (alpha <= 0)
                continue;
            QColor c = pass == 2 ? QColor(Qt::white) : s.color;
            c.setAlphaF(alpha * (pass == 0 ? 0.28 : pass == 1 ? 0.95 : 0.85));
            p->setPen(QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->drawLine(pt(a), n > 1 ? pt(b) : pt(a) + QPointF(0.1, 0));
        }
    }
    p->restore();
}

QStringList InkStyle::shapes()
{
    return {u"line"_s, u"arrow"_s, u"double-arrow"_s, u"rectangle"_s, u"ellipse"_s, u"triangle"_s, u"diamond"_s};
}

QVector<QPointF> InkStyle::shapePoints(const QString &shape, QPointF a, QPointF b, bool constrain, qreal width)
{
    if (shape == u"line" || shape == u"arrow" || shape == u"double-arrow") {
        if (constrain) { // 15° steps
            const qreal len = QLineF(a, b).length();
            const qreal ang = std::round(std::atan2(b.y() - a.y(), b.x() - a.x()) / (M_PI / 12)) * (M_PI / 12);
            b = a + QPointF(std::cos(ang), std::sin(ang)) * len;
        }
        const qreal len = QLineF(a, b).length();
        const qreal head = std::min(std::max<qreal>(10, width * 3.5), len * 0.45);
        // the two barbs of a head at `tip`, pointing away from `from`
        const auto barbs = [&](QPointF tip, QPointF from) {
            const qreal ang = std::atan2(tip.y() - from.y(), tip.x() - from.x());
            const qreal spread = qDegreesToRadians(28.0);
            return std::pair{tip - QPointF(std::cos(ang - spread), std::sin(ang - spread)) * head,
                             tip - QPointF(std::cos(ang + spread), std::sin(ang + spread)) * head};
        };
        if (shape == u"line" || len < 1)
            return {a, b};
        const auto [b1, b2] = barbs(b, a);
        if (shape == u"arrow")
            return {a, b, b1, b, b2};
        const auto [a1, a2] = barbs(a, b);
        return {a1, a, a2, a, b, b1, b, b2};
    }
    if (constrain) { // square / circle
        const qreal side = std::max(std::abs(b.x() - a.x()), std::abs(b.y() - a.y()));
        b = a + QPointF(b.x() >= a.x() ? side : -side, b.y() >= a.y() ? side : -side);
    }
    const QRectF r = QRectF(a, b).normalized();
    const QPointF c = r.center();
    if (shape == u"ellipse") {
        QVector<QPointF> pts;
        const int n = std::clamp(int((r.width() + r.height()) / 4), 24, 120);
        for (int i = 0; i <= n; ++i) {
            const qreal t = 2 * M_PI * i / n - M_PI / 2; // starts at the top
            pts << QPointF(c.x() + r.width() / 2 * std::cos(t), c.y() + r.height() / 2 * std::sin(t));
        }
        return pts;
    }
    if (shape == u"triangle")
        return {QPointF(c.x(), r.top()), r.bottomRight(), r.bottomLeft(), QPointF(c.x(), r.top())};
    if (shape == u"diamond")
        return {QPointF(c.x(), r.top()), QPointF(r.right(), c.y()), QPointF(c.x(), r.bottom()), QPointF(r.left(), c.y()),
                QPointF(c.x(), r.top())};
    return {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft(), r.topLeft()}; // rectangle
}

PageDocument::Stroke InkStyle::simplified(const PageDocument::Stroke &s, qreal tolerance)
{
    const int n = s.pointCount();
    if (n < 3)
        return s;
    const auto pt = [&](int i) { return QPointF(s.pts[i * 4], s.pts[i * 4 + 1]); };
    QVector<bool> keep(n, false);
    keep[0] = keep[n - 1] = true;
    QVector<std::pair<int, int>> todo{{0, n - 1}};
    while (!todo.isEmpty()) {
        const auto [a, b] = todo.takeLast();
        if (b - a < 2)
            continue;
        const QPointF pa = pt(a), d = pt(b) - pa;
        const qreal len = std::hypot(d.x(), d.y());
        qreal worst = -1;
        int at = a + 1;
        for (int i = a + 1; i < b; ++i) {
            const QPointF v = pt(i) - pa;
            const qreal dist = len > 1e-6 ? std::abs(v.x() * d.y() - v.y() * d.x()) / len : std::hypot(v.x(), v.y());
            if (dist > worst) {
                worst = dist;
                at = i;
            }
        }
        // a pressure change the straight run would lose also keeps its point
        const float p0 = s.pts[a * 4 + 2], p1 = s.pts[b * 4 + 2];
        const float pMid = p0 + (p1 - p0) * float(at - a) / float(b - a);
        if (worst > tolerance || std::abs(s.pts[at * 4 + 2] - pMid) > 0.12f) {
            keep[at] = true;
            todo.append({a, at});
            todo.append({at, b});
        }
    }
    PageDocument::Stroke out = s;
    out.pts.clear();
    for (int i = 0; i < n; ++i)
        if (keep[i])
            out.pts << s.pts[i * 4] << s.pts[i * 4 + 1] << s.pts[i * 4 + 2] << s.pts[i * 4 + 3];
    return out;
}

namespace {
std::atomic<double> g_steadiness{InkStyle::DefaultSteadiness}; // read by the tile painting threads too
}

qreal InkStyle::steadiness()
{
    return g_steadiness.load(std::memory_order_relaxed);
}

void InkStyle::setSteadiness(qreal sigma)
{
    g_steadiness.store(std::clamp<double>(sigma, 0, 6), std::memory_order_relaxed);
}

PageDocument::Stroke InkStyle::steadied(const PageDocument::Stroke &s, qreal sigma)
{
    if (sigma < 0)
        sigma = steadiness();
    const int n = s.pointCount();
    if (n < 3 || sigma <= 0)
        return s;
    const auto pt = [&](int i) { return QPointF(s.pts[i * 4], s.pts[i * 4 + 1]); };
    // pinned: the ends and the sharp corners (a turn of more than 70° between two runs of at least 3 px; shorter runs
    // are pixel jitter, and slow writing's corners are made of many samples, which the smoothing hardly moves)
    QVector<bool> pinned(n, false);
    pinned[0] = pinned[n - 1] = true;
    const qreal cosCorner = std::cos(qDegreesToRadians(70.0));
    for (int i = 1; i + 1 < n; ++i) {
        const QPointF a = pt(i) - pt(i - 1), b = pt(i + 1) - pt(i);
        const qreal la = std::hypot(a.x(), a.y()), lb = std::hypot(b.x(), b.y());
        if (la >= 3 && lb >= 3 && (a.x() * b.x() + a.y() * b.y()) / (la * lb) < cosCorner)
            pinned[i] = true;
    }
    const int r = std::max(1, int(std::ceil(2.5 * sigma)));
    QVector<qreal> w(r + 1);
    for (int k = 0; k <= r; ++k)
        w[k] = std::exp(-0.5 * (k / sigma) * (k / sigma));
    PageDocument::Stroke out = s;
    for (int i = 1; i + 1 < n; ++i) {
        if (pinned[i])
            continue;
        // a symmetric window that stops at the ends and at pinned corners, so neither gets pulled around
        int reach = std::min({r, i, n - 1 - i});
        for (int k = 1; k < reach; ++k)
            if (pinned[i - k] || pinned[i + k]) {
                reach = k;
                break;
            }
        qreal x = 0, y = 0, sum = 0;
        for (int k = -reach; k <= reach; ++k) {
            const qreal wk = w[std::abs(k)];
            x += s.pts[(i + k) * 4] * wk;
            y += s.pts[(i + k) * 4 + 1] * wk;
            sum += wk;
        }
        // The shake is a few pixels; anything bigger is meant (a quick back-and-forth when colouring in turns over a
        // couple of samples, which the average would cut short). So a point moves at most `limit` towards the average.
        QPointF shift(x / sum - s.pts[i * 4], y / sum - s.pts[i * 4 + 1]);
        const qreal len = std::hypot(shift.x(), shift.y()), limit = 2 * sigma;
        if (len > limit)
            shift *= limit / len;
        out.pts[i * 4] = float(s.pts[i * 4] + shift.x());
        out.pts[i * 4 + 1] = float(s.pts[i * 4 + 1] + shift.y());
    }
    return out;
}

PageDocument::Stroke InkStyle::smoothed(const PageDocument::Stroke &raw, qreal step)
{
    // A curve through the recorded points (Catmull-Rom as cubic Béziers, with each tangent weighted by the lengths of
    // the neighbouring segments so a short jitter next to a long run can't make the curve overshoot), sampled about
    // every `step` page pixels. Pressure and time are interpolated along each segment. The saved points don't change.
    if (raw.pointCount() < 3 || !raw.shape.isEmpty()) // shapes keep their corners
        return raw;
    // First drop the jitter: input arrives on whole pixels (a mouse, a coarse tablet), so a straight line is a
    // staircase, and a curve through every step wobbles. Points that lie within the tolerance of a straight run are
    // left out (Ramer-Douglas-Peucker); corners and real bends stay.
    // Before that, even out the shake between samples (a mouse or touchpad moved quickly lands each event a few pixels
    // off the line the hand meant, and a curve through all of them wobbles).
    const PageDocument::Stroke s = simplified(steadied(raw), 0.75);
    const int n = s.pointCount();
    if (n < 3)
        return s;
    const auto pt = [&](int i) { return QPointF(s.pts[std::clamp(i, 0, n - 1) * 4], s.pts[std::clamp(i, 0, n - 1) * 4 + 1]); };
    PageDocument::Stroke out = s;
    out.pts.clear();
    out.pts.reserve(s.pts.size() * 3);
    out.pts << s.pts[0] << s.pts[1] << s.pts[2] << s.pts[3];
    for (int i = 0; i + 1 < n; ++i) {
        const QPointF p0 = pt(i - 1), p1 = pt(i), p2 = pt(i + 1), p3 = pt(i + 2);
        const qreal d01 = QLineF(p0, p1).length(), d12 = QLineF(p1, p2).length(), d23 = QLineF(p2, p3).length();
        const int steps = std::clamp(int(std::ceil(d12 / step)), 1, 24);
        if (steps == 1 || d12 < 1e-6) {
            out.pts << s.pts[(i + 1) * 4] << s.pts[(i + 1) * 4 + 1] << s.pts[(i + 1) * 4 + 2] << s.pts[(i + 1) * 4 + 3];
            continue;
        }
        const QPointF c1 = p1 + (p2 - p0) * (d01 + d12 > 0 ? d12 / (d01 + d12) : 0) / 3;
        const QPointF c2 = p2 - (p3 - p1) * (d12 + d23 > 0 ? d12 / (d12 + d23) : 0) / 3;
        for (int k = 1; k <= steps; ++k) {
            const qreal t = qreal(k) / steps, u = 1 - t;
            const QPointF q = u * u * u * p1 + 3 * u * u * t * c1 + 3 * u * t * t * c2 + t * t * t * p2;
            const float pr = s.pts[i * 4 + 2] + (s.pts[(i + 1) * 4 + 2] - s.pts[i * 4 + 2]) * float(t);
            const float tm = s.pts[i * 4 + 3] + (s.pts[(i + 1) * 4 + 3] - s.pts[i * 4 + 3]) * float(t);
            out.pts << float(q.x()) << float(q.y()) << pr << tm;
        }
    }
    return out;
}

const PageDocument::Stroke &InkStyle::smoothedLive(const PageDocument::Stroke &raw, LiveSmoothing &live)
{
    // Steadying and the curve only reach a few samples, so a point well back from the end is drawn the same however
    // the stroke goes on. Keep last frame's smoothed stroke up to a raw point well back from the end and smooth again
    // from there (with some samples before it for context), joining the two by time, which only goes forward. The
    // join moves on every 16 samples.
    const int n = raw.pointCount();
    constexpr int Tail = 32, Step = 16, Context = 20;
    PageDocument::Stroke &cache = live.out;
    if (n < 2 * Tail || !raw.shape.isEmpty() || n < live.raw || cache.pointCount() == 0) {
        cache = smoothed(raw);
        live.raw = n;
        live.stable = 0;
        return cache;
    }
    const int from = (n - Tail) / Step * Step;
    const float join = raw.pts[from * 4 + 3];
    int keep = std::min(live.stable, cache.pointCount()); // those are before the join already
    while (keep < cache.pointCount() && cache.pts[keep * 4 + 3] <= join)
        ++keep;
    cache.pts.resize(keep * 4);
    PageDocument::Stroke tail = raw;
    tail.pts = raw.pts.mid(std::max(0, from - Context) * 4);
    const PageDocument::Stroke sm = smoothed(tail);
    for (int i = 0; i < sm.pointCount(); ++i)
        if (sm.pts[i * 4 + 3] > join)
            cache.pts.append(sm.pts.mid(i * 4, 4));
    cache.bounds = raw.bounds;
    live.raw = n;
    live.stable = keep;
    return cache;
}

void InkStyle::paintStroke(QPainter *p, const PageDocument::Stroke &raw)
{
    paintSmoothed(p, smoothed(raw));
}

qreal InkStyle::highlighterOpacity(const PageDocument::Stroke &s)
{
    return s.effect == u"rainbow" || isEffect(s.effect) ? 0.45 : 0.38;
}

void InkStyle::paintSmoothed(QPainter *p, const PageDocument::Stroke &s, int from, int to, bool mask)
{
    const int n = s.pointCount();
    if (n == 0)
        return;
    if (to < 0 || to > n - 1)
        to = n - 1;
    const auto pt = [&](int i) { return QPointF(s.pts[i * 4], s.pts[i * 4 + 1]); };
    // Pieces that can't touch the picture are skipped (a tile, or the dirty part of the view, is usually a small part
    // of a long stroke): page coordinates that can show up, generously
    QRectF view;
    if (p->hasClipping()) {
        view = p->clipBoundingRect();
    } else if (p->device()) {
        bool invertible = false;
        const QTransform inv = p->transform().inverted(&invertible);
        if (invertible)
            view = inv.mapRect(QRectF(0, 0, p->device()->width(), p->device()->height()));
    }
    // segment i runs from point i - 1 to point i; only segments from + 1 … to are painted (a stroke being drawn is
    // painted in parts), while lengths along the stroke, tapers and texture origins still count from its start
    const auto shows = [&](int i, qreal w) {
        if (i <= from || i > to)
            return false;
        const QPointF a = pt(i - 1), b = pt(i);
        if (view.isNull())
            return true;
        const qreal m = w / 2 + 2;
        return QRectF(std::min(a.x(), b.x()) - m, std::min(a.y(), b.y()) - m, std::abs(a.x() - b.x()) + 2 * m,
                      std::abs(a.y() - b.y()) + 2 * m).intersects(view);
    };
    const bool rainbow = s.effect == u"rainbow";
    const bool textured = isEffect(s.effect) || s.tool == u"pencil";
    if (textured)
        p->setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (s.tool == u"highlighter") {
        // one path, so overlapping segments don't darken; translucent so text shows through. Pieces out of sight are
        // left out (moveTo), so repainting a small part of a long stroke stays cheap.
        QPainterPath path(pt(0));
        for (int i = 1; i < n; ++i) {
            if (shows(i, s.width))
                path.lineTo(pt(i));
            else
                path.moveTo(pt(i));
        }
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
            b = brush(s.tool, s.color, s.effect, pt(0), 1, deviceScaleOf(p));
        }
        if (b.style() == Qt::NoBrush) {
            QColor c = s.color;
            c.setAlphaF(mask ? 1.0 : highlighterOpacity(s));
            p->setPen(QPen(c, s.width, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);
            p->drawPath(path);
            return;
        }
        p->save();
        if (!mask)
            p->setOpacity(p->opacity() * highlighterOpacity(s));
        p->setPen(QPen(b, s.width, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        p->drawPath(path);
        p->restore();
        return;
    }
    const QBrush b = rainbow ? QBrush(rainbowAt(0)) : textured ? brush(s.tool, s.color, s.effect, pt(0), 1, deviceScaleOf(p)) : QBrush(s.color);
    if (s.tool == u"fountain") {
        // a flat nib: each segment is the parallelogram the nib sweeps, so strokes along the nib are thin and across it
        // broad; a hairline of the same brush hides the seams between neighbouring segments
        const qreal rad = qDegreesToRadians(-s.nib); // page y points down
        const QPointF dir(std::cos(rad), std::sin(rad));
        QBrush fill = b;
        qreal along = 0;
        if (n == 1) {
            const QPointF half = dir * (pressureWidth(s.tool, s.width, s.pts[2]) / 2);
            p->setPen(QPen(fill, std::max<qreal>(1, s.width * 0.25), Qt::SolidLine, Qt::RoundCap));
            p->drawLine(pt(0) - half, pt(0) + half);
            return;
        }
        // One filled outline for the whole stroke (each quad turned the same way round, so overlaps add up instead of
        // cancelling): no antialiased seams between the many short segments of a smoothed stroke. Rainbow ink still
        // goes quad by quad, since each has its own hue.
        QPainterPath outline;
        outline.setFillRule(Qt::WindingFill);
        for (int c = 1; c < n; ++c) {
            const int a = c - 1;
            const QPointF half0 = dir * (pressureWidth(s.tool, s.width, s.pts[a * 4 + 2]) / 2);
            const QPointF half1 = dir * (pressureWidth(s.tool, s.width, s.pts[c * 4 + 2]) / 2);
            QPolygonF quad{pt(a) - half0, pt(a) + half0, pt(c) + half1, pt(c) - half1};
            qreal area = 0;
            for (int k = 0; k < 4; ++k)
                area += quad[k].x() * quad[(k + 1) % 4].y() - quad[(k + 1) % 4].x() * quad[k].y();
            if (area < 0)
                std::reverse(quad.begin(), quad.end());
            if (!shows(c, s.width)) {
                along += QLineF(pt(a), pt(c)).length();
                continue;
            }
            if (rainbow) {
                along += QLineF(pt(a), pt(c)).length();
                fill = QBrush(rainbowAt(along));
                p->setBrush(fill);
                p->setPen(QPen(fill, 0.6));
                p->drawPolygon(quad);
                continue;
            }
            outline.addPolygon(quad);
            outline.closeSubpath();
        }
        if (!rainbow) {
            p->setPen(Qt::NoPen);
            p->setBrush(fill);
            p->drawPath(outline);
        }
        return;
    }
    if (s.tool == u"brush") {
        // swells with pressure, thins when moved fast, and tapers to a point at both ends
        QVector<qreal> dist(n, 0);
        for (int i = 1; i < n; ++i)
            dist[i] = dist[i - 1] + QLineF(pt(i - 1), pt(i)).length();
        const qreal total = dist.last(), taper = std::max<qreal>(s.width * 4, 8);
        QPen pen(b, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        if (n == 1) {
            p->setPen(Qt::NoPen);
            p->setBrush(b);
            const qreal r = pressureWidth(s.tool, s.width, s.pts[2]) / 2;
            p->drawEllipse(pt(0), r, r);
            return;
        }
        for (int i = 1; i < n; ++i) {
            const qreal mid = (dist[i - 1] + dist[i]) / 2;
            const qreal ends = std::clamp(std::min(mid, total - mid) / taper, 0.12, 1.0);
            const qreal dt = std::max<qreal>(1, s.pts[i * 4 + 3] - s.pts[(i - 1) * 4 + 3]);
            const qreal speed = (dist[i] - dist[i - 1]) / dt; // page px per ms
            const qreal pace = std::clamp(1.15 - speed * 0.12, 0.6, 1.1);
            if (!shows(i, s.width * 1.2))
                continue;
            if (rainbow)
                pen.setColor(rainbowAt(dist[i]));
            pen.setWidthF(std::max(0.4, pressureWidth(s.tool, s.width, (s.pts[(i - 1) * 4 + 2] + s.pts[i * 4 + 2]) / 2) * ends * pace));
            p->setPen(pen);
            p->drawLine(pt(i - 1), pt(i));
        }
        return;
    }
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
        if (rainbow)
            along += QLineF(pt(i - 1), pt(i)).length();
        if (!shows(i, s.width))
            continue;
        if (rainbow)
            pen.setColor(rainbowAt(along));
        pen.setWidthF(pressureWidth(s.tool, s.width, (s.pts[(i - 1) * 4 + 2] + s.pts[i * 4 + 2]) / 2));
        p->setPen(pen);
        p->drawLine(pt(i - 1), pt(i));
    }
}
