// SPDX-License-Identifier: GPL-3.0-or-later
// Tile cache for the ink layer. The page's strokes are rasterised once into square tiles (in device pixels at one
// scale = zoom × device pixel ratio). The scene graph then only moves and scales those textures. Scrolling costs no
// painting at all, and a change repaints just the tiles under the strokes that changed. A stroke added on top is
// painted straight onto the tiles it touches. Tiles on screen are painted on all cores at once; tiles around the
// view are painted in the background so scrolling finds them ready.
// Rendering goes through InkStyle, so tiles look exactly like painting the strokes straight onto the page.
// Pure QImage/QPainter (no Qt Quick), so it is unit-tested and works on every platform.
#pragma once
#include "pagedocument.h"
#include <QHash>
#include <QImage>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QSet>
#include <QThreadPool>
#include <functional>
#include <memory>

class InkTiles
{
public:
    static constexpr int Size = 256; // tile edge in device pixels

    struct Tile {
        QImage image;        // null when the tile holds no ink
        bool empty = true;   // no ink on it
        bool dirty = true;   // must be painted again before it's shown
        quint64 serial = 0;  // changes on every repaint, so the scene graph knows to make a new texture
        quint64 version = 0; // bumps whenever the tile is marked dirty (a background result for an older one is dropped)
    };

    InkTiles();
    ~InkTiles();
    InkTiles(const InkTiles &) = delete;
    InkTiles &operator=(const InkTiles &) = delete;

    // Background tiles report back on `context`'s thread; `ready` runs after each one lands.
    void setBackground(QObject *context, std::function<void()> ready);

    qreal scale() const { return m_scale; }
    // rasterising scale (page px → device px); changing it drops every tile
    void setScale(qreal scale);
    void clear();

    // Takes the page's current strokes. Strokes in `hidden` (the lasso selection, drawn live on top) are left out.
    // Compares with the last call: tiles under strokes that were removed or changed are marked dirty; strokes added
    // on top are painted onto the tiles that are already there. Returns the page area that changed.
    QRectF sync(const QVector<PageDocument::Stroke> &strokes, const QStringList &hidden = {});
    // marks the tiles over a page rect as dirty
    void invalidate(const QRectF &pageRect);

    // Paints the missing or dirty tiles overlapping `rect` (tile space = page × scale) now, on every core, middle
    // first, and returns when they're done. With budgetMs > 0 it stops starting new tiles after that long (at least
    // one is painted) and returns false; prefetch() can then finish the rest in the background.
    bool prepare(const QRect &rect, int budgetMs = 0);
    // Queues them in the background instead, nearest to `centre` first (older requests that haven't started and
    // aren't wanted any more are dropped). Returns true if everything in `rect` is already ready.
    bool prefetch(const QRect &rect, const QPointF &centre);
    // forgets tiles that don't overlap `keep` (tile space), and the farthest ones beyond `maxImages` pictures
    void evict(const QRect &keep, int maxImages = 160);

    QHash<QPoint, Tile> &tiles() { return m_tiles; }
    const QHash<QPoint, Tile> &tiles() const { return m_tiles; }
    static QRect tileRect(const QPoint &key) { return QRect(key.x() * Size, key.y() * Size, Size, Size); }
    int paintedCount() const { return m_painted; } // whole tiles painted since the last setScale/clear (tests, stats)
    int addedCount() const { return m_added; }     // strokes painted on top of existing tiles (tests, stats)
    bool waitForBackground(int msecs = 30000);     // tests

    // Paints the strokes into `rect` (tile space) the way a tile is painted; a null image if there's no ink there.
    QImage paint(const QRect &rect);

private:
    // what tiles are painted from: shown strokes, already smoothed, highlighters first; immutable once built, so
    // background threads can share it
    struct Scene {
        QVector<PageDocument::Stroke> drawn;
        qreal scale = 0;
    };
    struct Job; // a background tile
    std::shared_ptr<const Scene> scene();
    static QImage paintScene(const Scene &scene, const QRect &rect);
    static void paintOnto(QImage &image, const QRect &rect, qreal scale, const PageDocument::Stroke &smoothed);
    const PageDocument::Stroke &smoothedFor(const PageDocument::Stroke &s);
    static QRectF reach(const PageDocument::Stroke &s);
    void markDirty(Tile &t);
    void cancelJobs(const std::function<bool(const QPoint &)> &which);
    QList<QPoint> keysIn(const QRect &rect) const;

    qreal m_scale = 0;
    quint64 m_generation = 0; // bumps on setScale/clear: background results from before are dropped
    QVector<PageDocument::Stroke> m_strokes; // shared copy of the page's strokes as of the last sync
    QSet<QString> m_hidden;
    std::shared_ptr<const Scene> m_scene; // null when it must be rebuilt
    QHash<QPoint, Tile> m_tiles;
    quint64 m_serial = 0;
    int m_painted = 0;
    int m_added = 0;
    struct Smoothed {
        QVector<float> source;
        PageDocument::Stroke stroke;
    };
    QHash<QString, Smoothed> m_smoothed;
    QPointer<QObject> m_context;
    std::function<void()> m_ready;
    QThreadPool m_pool; // background tiles
    QHash<QPoint, std::shared_ptr<Job>> m_jobs;
};
