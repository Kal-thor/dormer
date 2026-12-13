// SPDX-License-Identifier: GPL-3.0-or-later
// FuzzyMatcher (QML singleton): ranks plain strings with core/fuzzy.h, for the command palette.
#pragma once
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class FuzzyMatcher : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;
    // [{index, score, html}] for the texts matching `query`, best first (ties keep the input order).
    // `extras` (optional, same length) are matched too, for half the score, e.g. a group or a tooltip.
    Q_INVOKABLE QVariantList rank(const QString &query, const QStringList &texts, const QStringList &extras = {}) const;
};
