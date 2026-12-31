// SPDX-License-Identifier: GPL-3.0-or-later
// How ink looks: plain pens, pencils (grainy graphite), highlighters, and pen effects (rainbow, galaxy, lava, ocean
// and metallic inks). Pure QPainter, so the page, the clipboard picture, tests and the ribbon icons share one look.
#pragma once
#include "pagedocument.h"
#include <QBrush>
#include <QColor>
#include <QStringList>

class QPainter;

namespace InkStyle {
// pen effects, in ribbon order
QStringList effects();
bool isEffect(const QString &key);
// a solid colour that stands in for an effect (stored as the stroke's "color", so older readers still show something)
QColor baseColor(const QString &effect);
// the textured brush for an effect or a pencil, its pattern anchored at `origin` and scaled by `scale`;
// rainbow (which changes along the stroke) and plain pens give a solid brush
// `deviceScale`: screen pixels per page pixel where it's painted (zoom × display scale), for a sharp texture
QBrush brush(const QString &tool, const QColor &color, const QString &effect, const QPointF &origin = {}, qreal scale = 1,
             qreal deviceScale = 1);
// rainbow colour `length` page pixels along a stroke
QColor rainbowAt(qreal length);
// width of a stroke segment drawn with this pressure (0–1)
qreal pressureWidth(const QString &tool, qreal base, qreal pressure);
void paintStroke(QPainter *p, const PageDocument::Stroke &s); // draws smoothed(s)
// draws a stroke that already went through smoothed() (the tile renderer caches the smoothing)
// `from`/`to`: only the segments between those points (a stroke being drawn is painted in parts; -1 = to the end)
// `mask`: a highlighter painted solid (no translucency), so pieces painted at different times join up without darkening
// where they cross; show the result with highlighterOpacity()
void paintSmoothed(QPainter *p, const PageDocument::Stroke &s, int from = 0, int to = -1, bool mask = false);
qreal highlighterOpacity(const PageDocument::Stroke &s);
// shapes drawn with the pens: line, arrow, double-arrow, rectangle, ellipse, triangle, diamond
QStringList shapes();
// the outline of `shape` dragged from a to b, as the points of one stroke; `constrain` (Shift) keeps lines to 15°
// steps and makes boxes square / circles round; `width` sizes arrowheads
QVector<QPointF> shapePoints(const QString &shape, QPointF a, QPointF b, bool constrain, qreal width);
// the stroke as drawn: a smooth curve through its points, sampled every `step` page pixels (rendering only)
PageDocument::Stroke smoothed(const PageDocument::Stroke &s, qreal step = 1.5);
// the stroke with the shake between input samples evened out: each point moves towards its neighbours (a Gaussian over
// `sigma` samples, not pixels, so a fast flick is smoothed over a long stretch and slow writing keeps its detail).
// Ends and sharp corners stay where they are (rendering only)
// smoothed() for a stroke still being drawn, frame after frame: `live` keeps last frame's result (a new stroke resets
// it). Only the end is worked out again, so a long stroke doesn't get slower to draw as it grows
struct LiveSmoothing {
    PageDocument::Stroke out;
    int raw = 0;    // raw points `out` was made from
    int stable = 0; // points at the start of `out` that won't change any more while the stroke goes on
};
const PageDocument::Stroke &smoothedLive(const PageDocument::Stroke &raw, LiveSmoothing &live);
// sigma < 0: the app-wide steadiness (Settings → Pens → Steady strokes), 0 = off
PageDocument::Stroke steadied(const PageDocument::Stroke &s, qreal sigma = -1);
constexpr qreal DefaultSteadiness = 1.5;
qreal steadiness();
void setSteadiness(qreal sigma); // callers repaint their ink afterwards
// the stroke without the points that lie within `tolerance` page px of a straight run (rendering only)
PageDocument::Stroke simplified(const PageDocument::Stroke &s, qreal tolerance);
// the laser pointer's trail (never saved): points older than fadeAfter ms fade out over fadeFor ms; `age0` is how long
// ago (ms) the trail's first point was drawn
void paintLaser(QPainter *p, const PageDocument::Stroke &s, qreal age0, qreal fadeAfter = 450, qreal fadeFor = 650);
// fountain pen nib: flat, held at this angle by default (degrees counter-clockwise from the x axis; Stroke::nib)
constexpr qreal NibAngle = 45;
}
