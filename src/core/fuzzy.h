// SPDX-License-Identifier: GPL-3.0-or-later
// Fuzzy matching for the quick switcher and the command palette: case- and accent-insensitive, every word of the
// query must match (as a prefix, a substring, or letters in order), word starts and whole prefixes rank highest.
#pragma once
#include <QList>
#include <QString>
#include <QStringList>

namespace Fuzzy {
struct Match {
    int score = -1;          // -1 = no match
    QList<int> positions;    // matched character positions in the text (for highlighting)
    bool ok() const { return score >= 0; }
};

// Lower case, accents removed; same length as `text` so positions carry over.
QString fold(const QString &text);
// The query split into words (folded).
QStringList tokens(const QString &query);
// One word against a text.
Match matchToken(const QString &token, const QString &foldedText);
// Every word of `query` against `text`; words that don't match the text may match `secondary` (e.g. the
// "Notebook › Section" path) for half the score. No match if any word matches neither.
Match match(const QString &query, const QString &text, const QString &secondary = {});
// Scattered-letter matches only make sense when nothing better turned up: the lowest score worth showing next to
// `best` (the top score of a result list).
inline int cutoff(int best) { return best / 2; }
// `text` as HTML with the matched characters in bold.
QString highlight(const QString &text, const QList<int> &positions);
}
