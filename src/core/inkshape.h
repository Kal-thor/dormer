// SPDX-License-Identifier: GPL-3.0-or-later
// Ink to Shape (a rough drawn line, rectangle, ellipse or triangle becomes a clean shape stroke) and the timeline of
// Ink Replay (which strokes, and how much of each, are showing t seconds into a replay). Pure maths, no painting.
#pragma once
#include "pagedocument.h"
#include <QPointF>
#include <QString>
#include <QVector>

namespace InkShape {
struct Fit {
    QString shape;           // "line", "rectangle", "ellipse", "triangle"; "" = not recognised
    QVector<QPointF> points; // the outline, as InkStyle::shapePoints gives it (corners repeated to close)
};
// Recognises a freehand stroke's points (page coordinates). Squares and circles snap when they're nearly so;
// lines snap to horizontal/vertical within a few degrees. Anything else (writing, scribbles) gives an empty Fit.
Fit recognise(const QVector<QPointF> &points);
// The stroke as a shape (same pen, colour and width; median pressure; `shape` set), or false if it isn't one.
// Strokes that already are shapes are left alone.
bool toShape(PageDocument::Stroke &stroke);
}

// The timeline of an ink replay. Strokes come back in drawing order (file order, which is the order they were drawn;
// erased pieces keep their place), each drawn point by point at the pace it was drawn (its points' t values). The
// pause before a stroke comes from the stroke ids' ULID times when they are plausible, capped at `gapCap` seconds;
// otherwise a short fixed pause. The whole thing is then sped up to fit `maxSeconds` (never slowed down), or stretched/
// squeezed to exactly `duration` seconds if that's given (> 0).
class InkReplayPlan
{
public:
    static InkReplayPlan build(const QVector<PageDocument::Stroke> &strokes, qreal duration = 0, qreal maxSeconds = 20,
                               qreal gapCap = 0.4);
    qreal duration() const { return m_duration; } // seconds
    int strokeCount() const { return int(m_strokes.size()); }
    // per stroke (indexed like the strokes passed to build()): how many of its points show at `t` seconds
    QVector<int> visibleCounts(qreal t) const;
    // how many strokes, in replay order, are fully drawn at `t` (they can be cached); strokeAt() maps them back
    int completedAt(qreal t) const;
    int strokeAt(int replayIndex) const { return m_strokes.value(replayIndex).index; }
    qreal startOf(int replayIndex) const { return m_strokes.value(replayIndex).start; }

private:
    struct Entry {
        int index = 0;          // into the strokes given to build()
        qreal start = 0;        // seconds (scaled)
        QVector<qreal> times;   // per point, seconds from `start` (scaled), non-decreasing, times[0] = 0
        qreal end() const { return start + (times.isEmpty() ? 0 : times.last()); }
    };
    QVector<Entry> m_strokes; // replay order
    qreal m_duration = 0;
};
