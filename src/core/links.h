// SPDX-License-Identifier: GPL-3.0-or-later
// Links inside the library (see FORMAT.md "Links"):
//   dormer://page/<page id>                          a page (also section/, notebook/, group/)
//   dormer://page/<page id>#<object id>.<n>.<hash>   a paragraph: block n of a text box, plus a short hash of its text
// Ids never change on rename or move, so links survive both. Paragraphs have no ids of their own: the hash finds the
// paragraph again after lines were added above it (nearest match wins), the number is the fallback after it was edited.
#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantMap>
#include <functional>

class QTextDocument;

namespace Links {
inline constexpr QLatin1StringView Scheme{"dormer"};
// kind: "page", "section", "group" or "notebook"
QString itemUrl(const QString &kind, const QString &id);
QString paragraphUrl(const QString &pageId, const QString &objectId, int paragraph, const QString &hash);
// {valid, kind, id, object, paragraph (-1 if none), hash}
QVariantMap parse(const QString &url);
bool isInternal(const QString &url);
// what the hash is taken over: the paragraph's plain text without leading tag emoji, whitespace folded, case folded
QString normalize(const QString &paragraphText);
QString hashOf(const QString &paragraphText); // 8 hex digits; "" for an empty paragraph
// Block number of the linked paragraph in `doc`: the block with this hash nearest to `paragraph`, else `paragraph`
// itself if the document has that many blocks (exact = false), else -1. With hash "" only the number is used.
int findParagraph(const QTextDocument *doc, int paragraph, const QString &hash, bool *exact = nullptr);
// The first block with this hash, or -1 (searching the other boxes of a page when the box itself lost it).
int findHash(const QTextDocument *doc, const QString &hash);

// ---- backlinks ----
// Every dormer:// link in a page's text boxes, one per (paragraph, target):
// [{target (id), kind, objectId, text (the paragraph, plain), hash, order}]. `toPlain` turns a Markdown line into text.
QVariantList outgoing(const QJsonObject &page, const std::function<QString(const QString &)> &toPlain);
// Unlinked mentions of `title` in Markdown: whole-word, case-insensitive, not inside a link, inline code or an
// autolink. Each is {start, length} into `markdown`. Titles shorter than 3 characters never match.
QList<QPair<int, int>> mentions(const QString &markdown, const QString &title);
// Turns every unlinked mention into [the mention](url). Returns the new Markdown; `count` = how many.
QString linkMentions(const QString &markdown, const QString &title, const QString &url, int *count = nullptr);
}
