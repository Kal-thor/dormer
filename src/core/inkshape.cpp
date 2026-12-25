// SPDX-License-Identifier: GPL-3.0-or-later
#include "inkshape.h"
#include "inkstyle.h"
#include <QLineF>
#include <QPolygonF>
#include <QRectF>
#include <QTransform>
#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace {
qreal dist(QPointF a, QPointF b)
{
    return std::hypot(a.x() - b.x(), a.y() - b.y());
}

qreal distToSegment(QPointF p, QPointF a, QPointF b)
{
    const QPointF ab = b - a;
    const qreal len2 = QPointF::dotProduct(ab, ab);
    const qreal t = len2 > 1e-9 ? std::clamp(QPointF::dotProduct(p - a, ab) / len2, 0.0, 1.0) : 0.0;
    return dist(p, a + t * ab);
}

// Douglas-Peucker: indices of the points kept (first and last always)
QVector<int> simplify(const QVector<QPointF> &p, qreal tol)
{
    const int n = int(p.size());
    QVector<bool> keep(n, false);
    keep[0] = keep[n - 1] = true;
    QVector<std::pair<int, int>> todo{{0, n - 1}};
    while (!todo.isEmpty()) {
        const auto [a, b] = todo.takeLast();
        if (b - a < 2)
            continue;
        qreal worst = -1;
        int at = a + 1;
        for (int i = a + 1; i < b; ++i) {
            const qreal d = distToSegment(p[i], p[a], p[b]);
            if (d > worst) {
                worst = d;
                at = i;
            }
        }
        if (worst > tol) {
            keep[at] = true;
            todo.append({a, at});
            todo.append({at, b});
        }
    }
    QVector<int> out;
    for (int i = 0; i < n; ++i)
        if (keep[i])
            out << i;
    return out;
}

// interior angle at b (degrees, 0..180)
qreal angleAt(QPointF a, QPointF b, QPointF c)
{
    const QPointF u = a - b, v = c - b;
    const qreal lu = std::hypot(u.x(), u.y()), lv = std::hypot(v.x(), v.y());
    if (lu < 1e-9 || lv < 1e-9)
        return 0;
    return qRadiansToDegrees(std::acos(std::clamp(QPointF::dotProduct(u, v) / (lu * lv), -1.0, 1.0)));
}

qreal polygonArea(const QVector<QPointF> &v)
{
    qreal a = 0;
    for (int i = 0; i < v.size(); ++i) {
        const QPointF p = v[i], q = v[(i + 1) % v.size()];
        a += p.x() * q.y() - q.x() * p.y();
    }
    return a / 2;
}

// the mean distance of the points to the closed polygon's edges
qreal meanDistToPolygon(const QVector<QPointF> &pts, const QVector<QPointF> &poly)
{
    qreal sum = 0;
    for (const QPointF &p : pts) {
        qreal best = 1e18;
        for (int i = 0; i < poly.size(); ++i)
            best = std::min(best, distToSegment(p, poly[i], poly[(i + 1) % poly.size()]));
        sum += best;
    }
    return pts.isEmpty() ? 0 : sum / pts.size();
}

qreal perimeter(const QVector<QPointF> &poly)
{
    qreal l = 0;
    for (int i = 0; i < poly.size(); ++i)
        l += dist(poly[i], poly[(i + 1) % poly.size()]);
    return l;
}

QVector<QPointF> closed(QVector<QPointF> v)
{
    if (!v.isEmpty())
        v << v.first();
    return v;
}

// Rectangle through four rough corners: the sides' common direction (snapped to the axes within 10°), the box that
// best fits the corners in that direction, squared up when nearly square.
qreal median(QVector<qreal> v, qreal fallback)
{
    if (v.isEmpty())
        return fallback;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

QVector<QPointF> fitRectangle(const QVector<QPointF> &v, const QVector<QPointF> &pts)
{
    qreal s = 0, c = 0;
    for (int i = 0; i < 4; ++i) {
        const QPointF d = v[(i + 1) % 4] - v[i];
        const qreal a = std::atan2(d.y(), d.x()) * 4; // directions modulo 90°
        s += std::sin(a);
        c += std::cos(a);
    }
    qreal angle = qRadiansToDegrees(std::atan2(s, c) / 4); // (-45, 45]
    if (std::abs(angle) < 10)
        angle = 0;
    QPointF centre;
    for (const QPointF &p : v)
        centre += p / 4;
    const QTransform toLocal = QTransform().rotate(-angle).translate(-centre.x(), -centre.y());
    QVector<QPointF> local;
    for (const QPointF &p : v)
        local << toLocal.map(p);
    // each side from the two corners nearest it
    QVector<qreal> xs, ys;
    for (const QPointF &p : std::as_const(local)) {
        xs << p.x();
        ys << p.y();
    }
    std::sort(xs.begin(), xs.end());
    std::sort(ys.begin(), ys.end());
    qreal left = (xs[0] + xs[1]) / 2, right = (xs[2] + xs[3]) / 2, top = (ys[0] + ys[1]) / 2, bottom = (ys[2] + ys[3]) / 2;
    // then each side from the stroke's points along its middle 70 % (rounded corners and wobbly corners don't count)
    {
        const qreal cw = right - left, ch = bottom - top;
        QVector<qreal> ls, rs, ts, bs;
        for (const QPointF &q : pts) {
            const QPointF p = toLocal.map(q);
            const qreal dl = std::abs(p.x() - left), dr = std::abs(p.x() - right), dt = std::abs(p.y() - top),
                        db = std::abs(p.y() - bottom);
            const qreal best = std::min({dl, dr, dt, db});
            const bool midV = p.y() > top + 0.15 * ch && p.y() < bottom - 0.15 * ch;
            const bool midH = p.x() > left + 0.15 * cw && p.x() < right - 0.15 * cw;
            if (best == dl && midV) ls << p.x();
            else if (best == dr && midV) rs << p.x();
            else if (best == dt && midH) ts << p.y();
            else if (best == db && midH) bs << p.y();
        }
        left = median(ls, left);
        right = median(rs, right);
        top = median(ts, top);
        bottom = median(bs, bottom);
    }
    const qreal w = right - left, h = bottom - top;
    if (std::abs(w - h) <= 0.12 * std::max(w, h)) { // nearly square: a square
        const qreal side = (w + h) / 2, cx = (left + right) / 2, cy = (top + bottom) / 2;
        left = cx - side / 2;
        right = cx + side / 2;
        top = cy - side / 2;
        bottom = cy + side / 2;
    }
    const QTransform back = toLocal.inverted();
    if (angle == 0)
        return InkStyle::shapePoints(u"rectangle"_s, back.map(QPointF(left, top)), back.map(QPointF(right, bottom)), false, 1);
    return closed({back.map(QPointF(left, top)), back.map(QPointF(right, top)), back.map(QPointF(right, bottom)),
                   back.map(QPointF(left, bottom))});
}

QVector<QPointF> fitTriangle(const QVector<QPointF> &v)
{
    // an upright, roughly isosceles triangle (flat base below, apex over its middle) becomes the Shapes triangle
    const QRectF box = QPolygonF(v).boundingRect();
    for (int i = 0; i < 3; ++i) {
        const QPointF a = v[i], b = v[(i + 1) % 3], apex = v[(i + 2) % 3];
        const qreal tilt = qRadiansToDegrees(std::atan2(std::abs(b.y() - a.y()), std::abs(b.x() - a.x())));
        const qreal mid = (a.x() + b.x()) / 2;
        if (tilt <= 7 && apex.y() < std::min(a.y(), b.y()) && std::abs(apex.x() - mid) <= 0.12 * box.width())
            return InkStyle::shapePoints(u"triangle"_s, box.topLeft(), box.bottomRight(), false, 1);
    }
    return closed(v);
}
}

InkShape::Fit InkShape::recognise(const QVector<QPointF> &pts)
{
    const int n = int(pts.size());
    if (n < 3)
        return {};
    const QRectF box = QPolygonF(pts).boundingRect();
    const qreal diag = std::hypot(box.width(), box.height());
    if (diag < 16)
        return {};
    // length along the stroke without the pen's jitter (a shaky hand makes the raw path much longer than the shape)
    qreal length = 0;
    {
        const QVector<int> calm = simplify(pts, std::max<qreal>(1.5, 0.015 * diag));
        for (int i = 1; i < calm.size(); ++i)
            length += dist(pts[calm[i - 1]], pts[calm[i]]);
    }
    const QPointF first = pts.first(), last = pts.last();
    const qreal gap = dist(first, last);

    // ---- a line: hardly any detour, never far from the chord ----
    if (gap >= 20 && length <= gap * 1.15) {
        qreal worst = 0;
        for (const QPointF &p : pts)
            worst = std::max(worst, distToSegment(p, first, last));
        if (worst <= std::max<qreal>(3, gap * 0.06)) {
            QPointF b = last;
            const qreal deg = qRadiansToDegrees(std::atan2(last.y() - first.y(), last.x() - first.x()));
            const qreal snapped = std::round(deg / 90) * 90;
            if (std::abs(deg - snapped) <= 5) { // nearly level / upright: exactly so
                const qreal r = qDegreesToRadians(snapped);
                b = first + QPointF(std::cos(r), std::sin(r)) * gap;
            }
            return {u"line"_s, InkStyle::shapePoints(u"line"_s, first, b, false, 1)};
        }
    }

    // ---- closed shapes: the ends meet, it has some width both ways, and it goes round about once ----
    const qreal small = std::min(box.width(), box.height()), big = std::max(box.width(), box.height());
    if (gap > 0.22 * diag || small < std::max<qreal>(8, 0.1 * big) || length < 1.8 * diag)
        return {};

    // ellipse: every point near the ellipse inscribed in the box, all the way round
    {
        const QPointF c = box.center();
        const qreal a = box.width() / 2, b = box.height() / 2;
        qreal sum = 0, worst = 0, turn = 0;
        qreal prev = std::atan2(pts[0].y() - c.y(), pts[0].x() - c.x());
        for (const QPointF &p : pts) {
            const qreal r = std::hypot((p.x() - c.x()) / a, (p.y() - c.y()) / b);
            sum += std::abs(r - 1);
            worst = std::max(worst, std::abs(r - 1));
            const qreal ang = std::atan2(p.y() - c.y(), p.x() - c.x());
            qreal d = ang - prev;
            while (d > M_PI) d -= 2 * M_PI;
            while (d < -M_PI) d += 2 * M_PI;
            turn += d;
            prev = ang;
        }
        const qreal turned = std::abs(qRadiansToDegrees(turn));
        if (sum / n < 0.09 && worst < 0.3 && turned >= 290 && turned <= 450) {
            QPointF tl = box.topLeft(), br = box.bottomRight();
            if (std::abs(box.width() - box.height()) <= 0.12 * big) { // nearly round: a circle
                const qreal d = (box.width() + box.height()) / 2;
                tl = c - QPointF(d, d) / 2;
                br = c + QPointF(d, d) / 2;
            }
            return {u"ellipse"_s, InkStyle::shapePoints(u"ellipse"_s, tl, br, false, 1)};
        }
    }

    // polygons: the corners that survive simplifying, minus the closing overlap, spurs and straight-through points
    const QVector<int> kept = simplify(pts, std::max<qreal>(3, 0.06 * diag));
    QVector<QPointF> v;
    for (int i : kept)
        v << pts[i];
    const qreal minEdge = 0.12 * diag;
    for (bool changed = true; changed && v.size() >= 3;) {
        changed = false;
        if (dist(v.first(), v.last()) < 0.22 * diag) { // the closing corner was drawn twice
            v.removeLast();
            changed = true;
            continue;
        }
        for (int i = 0; i < v.size() && v.size() >= 3; ++i) {
            const QPointF a = v[(i + v.size() - 1) % v.size()], b = v[i], c = v[(i + 1) % v.size()];
            const qreal ang = angleAt(a, b, c);
            if (dist(a, b) < minEdge || ang > 145 || ang < 12) {
                v.removeAt(i);
                changed = true;
                break;
            }
        }
    }
    if (v.size() != 3 && v.size() != 4)
        return {};
    // convex, about as long as the stroke (not gone round twice), and the stroke stays close to it
    qreal sign = 0;
    for (int i = 0; i < v.size(); ++i) {
        const QPointF a = v[i], b = v[(i + 1) % v.size()], c = v[(i + 2) % v.size()];
        const qreal cross = (b.x() - a.x()) * (c.y() - b.y()) - (b.y() - a.y()) * (c.x() - b.x());
        if (sign == 0)
            sign = cross;
        else if ((cross > 0) != (sign > 0))
            return {};
    }
    const qreal per = perimeter(v);
    if (length > per * 1.35 || length < per * 0.75 || meanDistToPolygon(pts, v) > std::max<qreal>(2.5, 0.05 * diag))
        return {};
    if (v.size() == 3) {
        if (std::abs(polygonArea(v)) < 0.15 * box.width() * box.height())
            return {};
        return {u"triangle"_s, fitTriangle(v)};
    }
    for (int i = 0; i < 4; ++i)
        if (std::abs(angleAt(v[(i + 3) % 4], v[i], v[(i + 1) % 4]) - 90) > 28)
            return {}; // a quadrilateral but not a rectangle: leave it
    return {u"rectangle"_s, fitRectangle(v, pts)};
}

bool InkShape::toShape(PageDocument::Stroke &s)
{
    if (!s.shape.isEmpty())
        return false;
    const int n = s.pointCount();
    QVector<QPointF> pts;
    QVector<float> pressures;
    pts.reserve(n);
    for (int i = 0; i < n; ++i) {
        pts << QPointF(s.pts[i * 4], s.pts[i * 4 + 1]);
        pressures << s.pts[i * 4 + 2];
    }
    const Fit fit = recognise(pts);
    if (fit.shape.isEmpty())
        return false;
    std::sort(pressures.begin(), pressures.end());
    const float pressure = pressures.isEmpty() ? 0.6f : pressures[pressures.size() / 2];
    s.shape = fit.shape;
    s.pts.clear();
    qreal t = 0;
    for (int i = 0; i < fit.points.size(); ++i) {
        if (i > 0)
            t += QLineF(fit.points[i - 1], fit.points[i]).length() * 2; // as the Shapes tool does: 0.5 px/ms
        s.pts << float(fit.points[i].x()) << float(fit.points[i].y()) << pressure << float(t);
    }
    s.updateBounds();
    return true;
}

// ---------------- replay ----------------
namespace {
// the creation time (ms since the epoch) in a ULID, or -1
qint64 ulidTime(const QString &id)
{
    static const QString alphabet = u"0123456789ABCDEFGHJKMNPQRSTVWXYZ"_s;
    if (id.size() != 26)
        return -1;
    qint64 t = 0;
    for (int i = 0; i < 10; ++i) {
        const int v = alphabet.indexOf(id.at(i).toUpper());
        if (v < 0)
            return -1;
        t = (t << 5) | v;
    }
    // plausible: 2001 .. 2200
    return t > 978307200000LL && t < 7258118400000LL ? t : -1;
}
}

InkReplayPlan InkReplayPlan::build(const QVector<PageDocument::Stroke> &strokes, qreal duration, qreal maxSeconds, qreal gapCap)
{
    InkReplayPlan plan;
    constexpr qreal fallbackGap = 0.15, minGap = 0.05;
    qreal clock = 0;
    qint64 prevEnd = -1; // ULID time of the previous stroke (taken when it was finished)
    for (int i = 0; i < strokes.size(); ++i) {
        const PageDocument::Stroke &s = strokes[i];
        const int n = s.pointCount();
        if (n == 0)
            continue;
        Entry e;
        e.index = i;
        e.times.reserve(n);
        // the pace it was drawn at: its points' times, when they make sense; else 0.5 px/ms
        bool timed = n > 1 && s.pts[(n - 1) * 4 + 3] > 0;
        for (int k = 1; k < n && timed; ++k)
            timed = s.pts[k * 4 + 3] >= s.pts[(k - 1) * 4 + 3];
        qreal at = 0;
        e.times << 0;
        for (int k = 1; k < n; ++k) {
            qreal dt = timed ? (s.pts[k * 4 + 3] - s.pts[(k - 1) * 4 + 3]) / 1000.0
                             : QLineF(s.pts[(k - 1) * 4], s.pts[(k - 1) * 4 + 1], s.pts[k * 4], s.pts[k * 4 + 1]).length() / 500.0;
            at += std::min(dt, gapCap); // a long rest mid-stroke is shortened like the pauses between strokes
            e.times << at;
        }
        const qreal drawnMs = timed ? s.pts[(n - 1) * 4 + 3] : 0;
        const qint64 end = ulidTime(s.id);
        if (!plan.m_strokes.isEmpty()) {
            qreal gap = fallbackGap;
            if (end >= 0 && prevEnd >= 0) {
                const qreal real = (end - drawnMs - prevEnd) / 1000.0;
                if (real >= 0)
                    gap = std::clamp(real, minGap, gapCap);
            }
            clock += gap;
        }
        e.start = clock;
        clock += at;
        prevEnd = end;
        plan.m_strokes << e;
    }
    const qreal natural = clock;
    qreal scale = 1;
    if (natural > 0) {
        if (duration > 0)
            scale = duration / natural;
        else if (maxSeconds > 0 && natural > maxSeconds)
            scale = maxSeconds / natural;
    }
    for (Entry &e : plan.m_strokes) {
        e.start *= scale;
        for (qreal &t : e.times)
            t *= scale;
    }
    plan.m_duration = natural * scale;
    return plan;
}

QVector<int> InkReplayPlan::visibleCounts(qreal t) const
{
    int size = 0;
    for (const Entry &e : m_strokes)
        size = std::max(size, e.index + 1);
    QVector<int> out(size, 0);
    for (const Entry &e : m_strokes) {
        if (t >= m_duration) {
            out[e.index] = int(e.times.size());
        } else if (t >= e.start) {
            const qreal local = t - e.start;
            out[e.index] = int(std::upper_bound(e.times.cbegin(), e.times.cend(), local) - e.times.cbegin());
        }
    }
    return out;
}

int InkReplayPlan::completedAt(qreal t) const
{
    if (t >= m_duration)
        return int(m_strokes.size());
    int done = 0;
    while (done < m_strokes.size() && m_strokes[done].end() <= t)
        ++done;
    return done;
}
