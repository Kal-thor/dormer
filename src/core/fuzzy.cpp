// SPDX-License-Identifier: GPL-3.0-or-later
#include "fuzzy.h"

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {
bool isWordStart(const QString &t, int i)
{
    if (i == 0)
        return true;
    const QChar p = t.at(i - 1), c = t.at(i);
    if (!p.isLetterOrNumber())
        return true;
    return p.isLower() && c.isUpper(); // camelCase (only seen in unfolded text)
}
}

QString Fuzzy::fold(const QString &text)
{
    QString out;
    out.reserve(text.size());
    for (const QChar ch : text) {
        QChar c = ch;
        if (c.decompositionTag() != QChar::NoDecomposition || c.unicode() > 0x7f) {
            const QString d = c.decomposition();
            if (!d.isEmpty() && d.at(0).isLetter())
                c = d.at(0);
        }
        out += c.toLower();
    }
    if (out.size() != text.size()) // never: one QChar each, but keep positions honest
        return text.toLower();
    return out;
}

QStringList Fuzzy::tokens(const QString &query)
{
    return fold(query).split(u' ', Qt::SkipEmptyParts);
}

Fuzzy::Match Fuzzy::matchToken(const QString &token, const QString &folded)
{
    Match m;
    if (token.isEmpty())
        return Match{0, {}};
    const int n = int(token.size());
    auto contiguous = [&](int at, int score) {
        m.score = score;
        for (int i = 0; i < n; ++i)
            m.positions << at + i;
        return m;
    };
    // 1. the whole text starts with it
    if (folded.startsWith(token))
        return contiguous(0, 100 + (folded.size() == token.size() ? 20 : 0));
    // 2. a word starts with it
    for (int at = folded.indexOf(token); at >= 0; at = folded.indexOf(token, at + 1))
        if (isWordStart(folded, at))
            return contiguous(at, 80);
    // 3. anywhere
    if (const int at = folded.indexOf(token); at >= 0)
        return contiguous(at, 60 - std::min(at, 10));
    // 4. letters in order, preferring word starts (greedy: a word start ahead wins over a plain letter)
    QList<int> pos;
    int from = 0, starts = 0, gaps = 0;
    for (int k = 0; k < n; ++k) {
        const QChar c = token.at(k);
        int hit = -1, plain = -1;
        for (int i = from; i < folded.size(); ++i) {
            if (folded.at(i) != c)
                continue;
            if (plain < 0)
                plain = i;
            if (isWordStart(folded, i)) {
                hit = i;
                break;
            }
        }
        // only jump to a later word start if the next letter can still follow
        if (hit < 0 || (plain >= 0 && plain < hit && k + 1 < n && folded.indexOf(token.at(k + 1), hit + 1) < 0))
            hit = plain;
        if (hit < 0)
            return Match{};
        if (isWordStart(folded, hit))
            ++starts;
        if (!pos.isEmpty())
            gaps += hit - pos.last() - 1;
        pos << hit;
        from = hit + 1;
    }
    m.score = std::max(1, 40 + 6 * starts - std::min(gaps, 30));
    m.positions = pos;
    return m;
}

Fuzzy::Match Fuzzy::match(const QString &query, const QString &text, const QString &secondary)
{
    const QStringList words = tokens(query);
    if (words.isEmpty())
        return Match{0, {}};
    const QString ft = fold(text), fs = fold(secondary);
    Match total{0, {}};
    for (const QString &w : words) {
        const Match a = matchToken(w, ft);
        Match b;
        if (!fs.isEmpty()) {
            b = matchToken(w, fs);
            if (b.score < 60) // the path only counts as whole words or substrings, not scattered letters
                b = Match{};
        }
        if (a.ok() && (!b.ok() || a.score >= b.score / 2)) {
            total.score += a.score;
            total.positions += a.positions;
        } else if (b.ok()) {
            total.score += b.score / 2;
        } else {
            return Match{};
        }
    }
    std::sort(total.positions.begin(), total.positions.end());
    total.positions.erase(std::unique(total.positions.begin(), total.positions.end()), total.positions.end());
    // shorter names win ties ("Plan" over "Planning notes" for "plan")
    total.score = total.score * 4 - std::min(int(text.size()), 40) / 4;
    return total;
}

QString Fuzzy::highlight(const QString &text, const QList<int> &positions)
{
    QString out;
    bool open = false;
    for (int i = 0; i < text.size(); ++i) {
        const bool on = positions.contains(i);
        if (on != open) {
            out += on ? u"<b>"_s : u"</b>"_s;
            open = on;
        }
        out += QString(text.at(i)).toHtmlEscaped();
    }
    if (open)
        out += u"</b>"_s;
    return out;
}
