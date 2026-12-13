// SPDX-License-Identifier: GPL-3.0-or-later
#include "fuzzymatcher.h"
#include "fuzzy.h"

#include <algorithm>

using namespace Qt::StringLiterals;

QVariantList FuzzyMatcher::rank(const QString &query, const QStringList &texts, const QStringList &extras) const
{
    struct Hit { int index, score; QString html; };
    QList<Hit> hits;
    for (int i = 0; i < texts.size(); ++i) {
        const Fuzzy::Match m = Fuzzy::match(query, texts.at(i), i < extras.size() ? extras.at(i) : QString());
        if (m.ok())
            hits << Hit{i, m.score, Fuzzy::highlight(texts.at(i), m.positions)};
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });
    const int floor = hits.isEmpty() ? 0 : Fuzzy::cutoff(hits.first().score);
    QVariantList out;
    for (const Hit &h : std::as_const(hits))
        if (h.score >= floor)
            out.append(QVariantMap{{u"index"_s, h.index}, {u"score"_s, h.score}, {u"html"_s, h.html}});
    return out;
}
