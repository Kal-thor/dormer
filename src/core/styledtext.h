// SPDX-License-Identifier: GPL-3.0-or-later
// Text styling beyond Markdown (font colour, highlight, underline, font, size, paragraph alignment), stored as the
// few inline HTML tags most Markdown tools understand, so text boxes stay plain Markdown (see FORMAT.md "Styling"):
//   <span style="color:#d93b3b; background-color:#ffe14d; text-decoration:underline; font-family:'Noto Serif'; font-size:14pt">…</span>
//   <u>…</u>   <mark style="background-color:#ffe14d">…</mark>   a paragraph ending in <!--align:center-->
//   sub/superscript as vertical-align:sub|super in the span; <!--spacing:1.5--> and <!--indent:1--> like align
// What's stored is read from the editor's real character formats, so typing, pasting and undo all keep it.
#pragma once
#include <QString>
#include <QVariantMap>

class QTextDocument;
class QTextCursor;
class QTextCharFormat;

namespace StyledText {
// Markdown (with the styling tags) into a document, and back.
void setMarkdown(QTextDocument *doc, const QString &markdown);
QString toMarkdown(const QTextDocument *doc);
// The Markdown without styling tags (search, tags, plain views).
QString stripTags(const QString &markdown);

// Style of one character format: {color, highlight, underline, family, size} (only what's set).
QVariantMap styleOf(const QTextCharFormat &f);
// Sets (or with an empty/invalid value clears) one style on [start, end):
// key "color" / "highlight": "#rrggbb" or ""; "underline": bool; "family": name or ""; "size": points or 0.
void setStyle(QTextDocument *doc, int start, int end, const QString &key, const QVariant &value);
// Applies the same to a format (typing with no selection).
void applyStyle(QTextCharFormat &f, const QString &key, const QVariant &value);
// Paragraph alignment of the blocks in [start, end]: "left", "center", "right" or "justify".
void setAlignment(QTextDocument *doc, int start, int end, const QString &align);
QString alignmentAt(const QTextDocument *doc, int pos);
// Line spacing of the blocks (1.0 = single, stored as <!--spacing:1.5-->) and plain paragraph indent levels
// (<!--indent:2-->; list items indent as nested lists instead).
void setLineSpacing(QTextDocument *doc, int start, int end, double spacing);
double lineSpacingAt(const QTextDocument *doc, int pos);
void setParagraphIndent(QTextDocument *doc, int start, int end, int level);
}
