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
QBrush brush(const QString &tool, const QColor &color, const QString &effect, const QPointF &origin = {}, qreal scale = 1);
// rainbow colour `length` page pixels along a stroke
QColor rainbowAt(qreal length);
// width of a stroke segment drawn with this pressure (0–1)
qreal pressureWidth(const QString &tool, qreal base, qreal pressure);
void paintStroke(QPainter *p, const PageDocument::Stroke &s);
}
