// SPDX-License-Identifier: GPL-3.0-or-later
#include "inktiles.h"
#include "inkstyle.h"
#include <QElapsedTimer>
#include <QPainter>
#include <QSemaphore>
#include <algorithm>
#include <atomic>
#include <cmath>

using namespace Qt::StringLiterals;

// a tile waiting for (or being painted by) a background thread
struct InkTiles::Job {
    enum State { Queued, Running, Cancelled };
    std::atomic<int> state{Queued};
    quint64 version = 0;
};

InkTiles::InkTiles()
{
    // leave a core for the UI
    m_pool.setMaxThreadCount(std::max(1, QThread::idealThreadCount() / 2));
    m_pool.setThreadPriority(QThread::LowPriority);
}

InkTiles::~InkTiles()
{
    cancelJobs([](const QPoint &) { return true; });
    m_pool.waitForDone();
}

void InkTiles::setBackground(QObject *context, std::function<void()> ready)
{
    m_context = context;
    m_ready = std::move(ready);
}

void InkTiles::setScale(qreal scale)
{
    if (scale == m_scale)
        return;
    m_scale = scale;
    cancelJobs([](const QPoint &) { return true; });
    m_tiles.clear();
    m_scene.reset();
    ++m_generation;
    m_painted = m_added = 0;
}

void InkTiles::clear()
{
    cancelJobs([](const QPoint &) { return true; });
    m_tiles.clear();
    m_strokes.clear();
    m_hidden.clear();
    m_smoothed.clear();
    m_scene.reset();
    ++m_generation;
    m_painted = m_added = 0;
}

// How far a stroke's paint can reach: its bounds already hold half its widest line; smoothing can bend a little
// past the recorded points, and antialiasing adds a pixel.
QRectF InkTiles::reach(const PageDocument::Stroke &s)
{
    const qreal m = 2 + s.width * 0.25;
    return s.bounds.adjusted(-m, -m, m, m);
}

static bool sameLook(const PageDocument::Stroke &a, const PageDocument::Stroke &b)
{
    return a.tool == b.tool && a.color == b.color && a.effect == b.effect && a.width == b.width
        && (a.pts.constData() == b.pts.constData() || a.pts == b.pts);
}

void InkTiles::markDirty(Tile &t)
{
    t.dirty = true;
    ++t.version;
}

QList<QPoint> InkTiles::keysIn(const QRect &rect) const
{
    QList<QPoint> keys;
    if (rect.isEmpty())
        return keys;
    const int x0 = int(std::floor(qreal(rect.left()) / Size)), x1 = int(std::floor(qreal(rect.right()) / Size));
    const int y0 = int(std::floor(qreal(rect.top()) / Size)), y1 = int(std::floor(qreal(rect.bottom()) / Size));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            keys << QPoint(x, y);
    return keys;
}

QRectF InkTiles::sync(const QVector<PageDocument::Stroke> &strokes, const QStringList &hidden)
{
    const QSet<QString> hide(hidden.cbegin(), hidden.cend());
    if (strokes.constData() == m_strokes.constData() && hide == m_hidden)
        return {};
    QRectF changed, added;
    const auto grow = [](QRectF &r, const QRectF &b) { r = r.isNull() ? b : r.united(b); };
    QList<int> onTop; // new strokes at the end that can simply be painted over what's there

    // Fast path: the old strokes are all still there, unchanged and in the same order, and only pen strokes were
    // added after them (drawing): paint those onto the tiles.
    bool appended = hide == m_hidden && strokes.size() > m_strokes.size();
    for (int i = 0; appended && i < m_strokes.size(); ++i)
        appended = strokes[i].id == m_strokes[i].id && sameLook(strokes[i], m_strokes[i]);
    for (int i = m_strokes.size(); appended && i < strokes.size(); ++i) {
        appended = strokes[i].tool != u"highlighter"_s && !hide.contains(strokes[i].id);
        onTop << i;
    }
    if (!appended) {
        onTop.clear();
        QHash<QString, int> before;
        before.reserve(m_strokes.size());
        for (int i = 0; i < m_strokes.size(); ++i)
            before.insert(m_strokes[i].id, i);
        // Painting order matters where strokes overlap: a stroke whose place among the others changed counts as
        // changed too (its old index is below the previous kept stroke's).
        int lastIndex = -1;
        for (const auto &s : strokes) {
            const auto it = before.constFind(s.id);
            const bool shown = !hide.contains(s.id);
            if (it == before.cend()) {
                if (shown)
                    grow(changed, reach(s));
                continue;
            }
            const PageDocument::Stroke &old = m_strokes[*it];
            const bool wasShown = !m_hidden.contains(s.id);
            const bool moved = *it < lastIndex;
            lastIndex = *it;
            if (shown != wasShown || ((shown || wasShown) && (moved || !sameLook(old, s)))) {
                if (wasShown)
                    grow(changed, reach(old));
                if (shown)
                    grow(changed, reach(s));
            }
            before.erase(it);
        }
        for (auto it = before.cbegin(); it != before.cend(); ++it)
            if (!m_hidden.contains(it.key()))
                grow(changed, reach(m_strokes[it.value()]));
        // smoothing cache: drop strokes that are gone
        if (!before.isEmpty()) {
            QSet<QString> ids;
            for (const auto &s : strokes)
                ids.insert(s.id);
            m_smoothed.removeIf([&](const auto &e) { return !ids.contains(e.key()); });
        }
    }
    m_strokes = strokes;
    m_hidden = hide;
    m_scene.reset();
    if (!changed.isNull())
        invalidate(changed);
    for (int i : std::as_const(onTop)) {
        const PageDocument::Stroke &s = m_strokes[i];
        const QRectF r = reach(s);
        grow(added, r);
        if (m_scale <= 0)
            continue;
        const PageDocument::Stroke &sm = smoothedFor(s);
        for (const QPoint &key : keysIn(QRectF(r.topLeft() * m_scale, r.size() * m_scale).toAlignedRect())) {
            const auto t = m_tiles.find(key);
            if (t == m_tiles.end() || t->dirty)
                continue; // painted in full when it's needed
            // a background result for this tile would miss the new stroke: it's ready now anyway
            cancelJobs([&](const QPoint &k) { return k == key; });
            paintOnto(t->image, tileRect(key), m_scale, sm);
            t->empty = t->image.isNull();
            t->serial = ++m_serial;
            ++m_added;
        }
    }
    if (!added.isNull())
        grow(changed, added);
    return changed;
}

void InkTiles::invalidate(const QRectF &pageRect)
{
    if (m_scale <= 0 || pageRect.isEmpty())
        return;
    const QRect r = QRectF(pageRect.topLeft() * m_scale, pageRect.size() * m_scale).toAlignedRect();
    const QList<QPoint> keys = keysIn(r);
    if (keys.size() > m_tiles.size()) {
        for (auto it = m_tiles.begin(); it != m_tiles.end(); ++it)
            if (tileRect(it.key()).intersects(r))
                markDirty(*it);
        return;
    }
    for (const QPoint &key : keys)
        if (const auto it = m_tiles.find(key); it != m_tiles.end())
            markDirty(*it);
}

std::shared_ptr<const InkTiles::Scene> InkTiles::scene()
{
    if (m_scene && m_scene->scale == m_scale)
        return m_scene;
    auto sc = std::make_shared<Scene>();
    sc->scale = m_scale;
    sc->drawn.reserve(m_strokes.size());
    // highlighter under pen, like a real highlighter under ink
    for (int pass = 0; pass < 2; ++pass)
        for (const auto &s : std::as_const(m_strokes))
            if ((s.tool == u"highlighter"_s) == (pass == 0) && !m_hidden.contains(s.id) && s.pointCount() > 0)
                sc->drawn << smoothedFor(s);
    m_scene = sc;
    return m_scene;
}

void InkTiles::paintOnto(QImage &img, const QRect &rect, qreal scale, const PageDocument::Stroke &s)
{
    const QRectF page(QPointF(rect.topLeft()) / scale, QSizeF(rect.size()) / scale);
    if (!reach(s).intersects(page))
        return;
    if (img.isNull()) {
        img = QImage(rect.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
    }
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.translate(-rect.topLeft());
    p.scale(scale, scale);
    InkStyle::paintSmoothed(&p, s);
}

QImage InkTiles::paintScene(const Scene &scene, const QRect &rect)
{
    const qreal scale = scene.scale;
    const QRectF page(QPointF(rect.topLeft()) / scale, QSizeF(rect.size()) / scale);
    QImage img;
    QPainter p;
    for (const auto &s : scene.drawn) {
        if (!reach(s).intersects(page))
            continue;
        if (img.isNull()) {
            img = QImage(rect.size(), QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            p.begin(&img);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.translate(-rect.topLeft());
            p.scale(scale, scale);
        }
        p.save();
        InkStyle::paintSmoothed(&p, s);
        p.restore();
    }
    if (p.isActive())
        p.end();
    return img;
}

QImage InkTiles::paint(const QRect &rect)
{
    if (m_scale <= 0)
        return {};
    return paintScene(*scene(), rect);
}

const PageDocument::Stroke &InkTiles::smoothedFor(const PageDocument::Stroke &s)
{
    auto it = m_smoothed.find(s.id);
    if (it == m_smoothed.end() || it->source.constData() != s.pts.constData() || it->source.size() != s.pts.size()
        || it->stroke.tool != s.tool || it->stroke.color != s.color || it->stroke.effect != s.effect
        || it->stroke.width != s.width || it->stroke.bounds != s.bounds)
        it = m_smoothed.insert(s.id, {s.pts, InkStyle::smoothed(s)});
    return it->stroke;
}

// Runs fn(0..n-1) on the calling thread and the global pool together, and returns when all are done.
static void parallelFor(int n, const std::function<void(int)> &fn)
{
    if (n <= 0)
        return;
    std::atomic<int> next{0};
    const auto work = [&] {
        for (int i; (i = next.fetch_add(1)) < n;)
            fn(i);
    };
    QThreadPool *pool = QThreadPool::globalInstance();
    const int helpers = std::min(n - 1, std::max(0, pool->maxThreadCount() - 1));
    QSemaphore done;
    QList<QRunnable *> runnables;
    for (int h = 0; h < helpers; ++h) {
        QRunnable *r = QRunnable::create([&] {
            work();
            done.release();
        });
        r->setAutoDelete(false);
        runnables << r;
        pool->start(r, 100);
    }
    work();
    int started = 0;
    for (QRunnable *r : std::as_const(runnables))
        if (!pool->tryTake(r)) // not taken back: it ran or is running, and will release
            ++started;
    done.acquire(started);
    qDeleteAll(runnables);
}

bool InkTiles::prepare(const QRect &rect, int budgetMs)
{
    if (m_scale <= 0 || rect.isEmpty())
        return true;
    QList<QPoint> todo;
    for (const QPoint &key : keysIn(rect))
        if (m_tiles[key].dirty)
            todo << key;
    if (todo.isEmpty())
        return true;
    // middle first, so what's left over when time runs out is at the edges
    const QPointF centre = QRectF(rect).center();
    std::sort(todo.begin(), todo.end(), [&](const QPoint &a, const QPoint &b) {
        return QLineF(tileRect(a).center(), centre).length() < QLineF(tileRect(b).center(), centre).length();
    });
    const auto sc = scene();
    QList<QImage> images(todo.size());
    QList<char> done(todo.size(), 0);
    QElapsedTimer clock;
    clock.start();
    parallelFor(int(todo.size()), [&](int i) {
        if (budgetMs > 0 && i > 0 && clock.elapsed() >= budgetMs)
            return; // left for the background
        images[i] = paintScene(*sc, tileRect(todo[i]));
        done[i] = 1;
    });
    bool all = true;
    for (int i = 0; i < todo.size(); ++i) {
        if (!done[i]) {
            all = false;
            continue;
        }
        Tile &t = m_tiles[todo[i]];
        t.image = images[i];
        t.empty = t.image.isNull();
        t.dirty = false;
        t.serial = ++m_serial;
        ++m_painted;
    }
    return all;
}

void InkTiles::cancelJobs(const std::function<bool(const QPoint &)> &which)
{
    for (auto it = m_jobs.begin(); it != m_jobs.end();) {
        if (!which(it.key())) {
            ++it;
            continue;
        }
        int queued = Job::Queued;
        it.value()->state.compare_exchange_strong(queued, Job::Cancelled); // a running one finishes; its result is checked
        it = m_jobs.erase(it);
    }
}

bool InkTiles::prefetch(const QRect &rect, const QPointF &centre)
{
    if (m_scale <= 0 || rect.isEmpty())
        return true;
    QList<QPoint> todo;
    bool ready = true;
    for (const QPoint &key : keysIn(rect)) {
        const Tile &t = m_tiles[key];
        if (!t.dirty)
            continue;
        ready = false;
        const auto job = m_jobs.constFind(key);
        if (job != m_jobs.cend() && (*job)->version == t.version)
            continue; // already on its way
        todo << key;
    }
    // drop what hasn't started and isn't wanted any more (scrolled away, or outdated)
    const QSet<QPoint> wanted(todo.cbegin(), todo.cend());
    cancelJobs([&](const QPoint &k) {
        const auto t = m_tiles.constFind(k);
        return !rect.intersects(tileRect(k)) || wanted.contains(k) || t == m_tiles.cend() || !t->dirty;
    });
    if (todo.isEmpty() || !m_context)
        return ready;
    std::sort(todo.begin(), todo.end(), [&](const QPoint &a, const QPoint &b) {
        return QLineF(tileRect(a).center(), centre).length() < QLineF(tileRect(b).center(), centre).length();
    });
    const auto sc = scene();
    for (const QPoint &key : std::as_const(todo)) {
        auto job = std::make_shared<Job>();
        job->version = m_tiles[key].version;
        m_jobs.insert(key, job);
        const quint64 generation = m_generation;
        QObject *context = m_context; // outlives the pool: ~InkTiles waits for it
        m_pool.start([this, job, sc, key, generation, context] {
            int queued = Job::Queued;
            if (!job->state.compare_exchange_strong(queued, Job::Running))
                return; // cancelled before it started
            const QImage img = paintScene(*sc, tileRect(key));
            QMetaObject::invokeMethod(context, [this, job, key, generation, img] {
                const auto j = m_jobs.constFind(key);
                if (j != m_jobs.cend() && *j == job)
                    m_jobs.erase(j);
                const auto t = m_tiles.find(key);
                if (generation != m_generation || t == m_tiles.end() || !t->dirty || t->version != job->version)
                    return; // outdated
                t->image = img;
                t->empty = img.isNull();
                t->dirty = false;
                t->serial = ++m_serial;
                ++m_painted;
                if (m_ready)
                    m_ready();
            }, Qt::QueuedConnection);
        });
    }
    return ready;
}

bool InkTiles::waitForBackground(int msecs)
{
    return m_pool.waitForDone(msecs);
}

void InkTiles::evict(const QRect &keep, int maxImages)
{
    m_tiles.removeIf([&](const auto &e) { return !tileRect(e.key()).intersects(keep); });
    cancelJobs([&](const QPoint &k) { return !m_tiles.contains(k); });
    int images = 0;
    for (const auto &t : std::as_const(m_tiles))
        images += t.image.isNull() ? 0 : 1;
    if (images <= maxImages)
        return;
    // too many pictures: forget the farthest from the middle of `keep`
    QList<QPoint> keys = m_tiles.keys();
    const QPointF c = keep.center();
    std::sort(keys.begin(), keys.end(), [&](const QPoint &a, const QPoint &b) {
        return QLineF(tileRect(a).center(), c).length() > QLineF(tileRect(b).center(), c).length();
    });
    for (const QPoint &k : std::as_const(keys)) {
        if (images <= maxImages)
            break;
        if (!m_tiles[k].image.isNull())
            --images;
        m_tiles.remove(k);
    }
    cancelJobs([&](const QPoint &k) { return !m_tiles.contains(k); });
}
