// SPDX-License-Identifier: GPL-3.0-or-later
// Block-level formatting (headings, lists, checklists) on a QML TextEdit's document.
// Character formatting (bold/italic/strike) goes through TextEdit.cursorSelection.font in QML.
// All edits go through the document's undo stack, so Ctrl+Z inside the box undoes them.
#pragma once
#include <QObject>
#include <QQuickTextDocument>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class TextFormatter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    enum ListKind { NoList = -1, Bullets = 0, Numbers = 1, Checklist = 2 };
    Q_ENUM(ListKind)
    using QObject::QObject;

    Q_INVOKABLE void setHeading(QQuickTextDocument *doc, int start, int end, int level);
    Q_INVOKABLE int headingAt(QQuickTextDocument *doc, int pos) const;
    Q_INVOKABLE void toggleList(QQuickTextDocument *doc, int start, int end, int kind);
    Q_INVOKABLE int listKindAt(QQuickTextDocument *doc, int pos) const;
    // Flips a checklist item's box. Returns false if the block at pos is not a checklist item.
    Q_INVOKABLE bool toggleCheckAt(QQuickTextDocument *doc, int pos);
    // {bold, italic, strikeout, underline, color, highlight, family, size, align} at pos: the character before it
    // (what typing at pos continues); styles that aren't set are "" / 0 / false.
    Q_INVOKABLE QVariantMap charStateAt(QQuickTextDocument *doc, int pos) const;
    // prop: "bold", "italic", "strikeout" (bool), or a style of core/styledtext.h: "underline" (bool),
    // "color" / "highlight" ("#rrggbb", "" clears), "family" ("" clears), "size" (points, 0 clears).
    // OneNote-style font boxes: the font actually used over [start, end) (or at the caret when start == end):
    // {family, size (points, headings included), firstSize, defaultFamily, defaultSize}. family is "" / size 0 when
    // the selection mixes several; defaultSize is what the text there has with no size of its own (0 if that differs).
    Q_INVOKABLE QVariantMap fontState(QQuickTextDocument *doc, int start, int end) const;
    // The font size list (OneNote's: 8 … 72) and Ctrl+Shift+> / < stepping through it (+/-10 past 72, 1 below 8).
    Q_INVOKABLE QVariantList fontSizes() const;
    Q_INVOKABLE double stepFontSize(double size, int direction) const;
    // Grows or shrinks every run in [start, end) by one step of its own size. A size that lands on the text's
    // default is cleared rather than stored.
    Q_INVOKABLE void stepFontSizes(QQuickTextDocument *doc, int start, int end, int direction);
    Q_INVOKABLE void setCharProperty(QQuickTextDocument *doc, int start, int end, const QString &prop, const QVariant &value);
    // paragraph alignment of the blocks in [start, end]: "left", "center", "right"
    Q_INVOKABLE void setAlignment(QQuickTextDocument *doc, int start, int end, const QString &align);
    // Makes [start,end) a link to url; with an empty range inserts `text` as a new link at start.
    Q_INVOKABLE void setLink(QQuickTextDocument *doc, int start, int end, const QString &url, const QString &text);
    Q_INVOKABLE QString linkAt(QQuickTextDocument *doc, int pos) const;
    // Paste as plain text: replaces [start, end) with the clipboard's text, taking on the formatting where it lands.
    // Returns the caret position after it, or -1 when the clipboard has no text.
    Q_INVOKABLE int pastePlain(QQuickTextDocument *doc, int start, int end);
    Q_INVOKABLE bool clipboardHasText() const;
    // replaces [start, end) with text in the same format (spelling suggestions). Returns the end of the new text.
    Q_INVOKABLE int replaceText(QQuickTextDocument *doc, int start, int end, const QString &text);
    // True when the caret at pos sits right after a link (typing there would continue the link).
    Q_INVOKABLE bool atLinkEnd(QQuickTextDocument *doc, int pos) const;
    // Makes [start, end) plain text again (no link, underline or link colour).
    Q_INVOKABLE void clearLink(QQuickTextDocument *doc, int start, int end);
    Q_INVOKABLE int blockStart(QQuickTextDocument *doc, int pos) const;
    // ---- tags (see core/tags.h): emoji at the start of each paragraph in [start, end] ----
    // Adds `emoji` to every paragraph lacking it, or removes it if all have it. Returns true when added.
    Q_INVOKABLE bool toggleTag(QQuickTextDocument *doc, int start, int end, const QString &emoji);
    Q_INVOKABLE QStringList tagsAt(QQuickTextDocument *doc, int pos) const;
    // Line spacing (1.0 single … 3.0), indent (lists nest, plain paragraphs step in), Clear Formatting
    Q_INVOKABLE void setLineSpacing(QQuickTextDocument *doc, int start, int end, double spacing);
    Q_INVOKABLE double lineSpacingAt(QQuickTextDocument *doc, int pos) const;
    Q_INVOKABLE int indentAt(QQuickTextDocument *doc, int pos) const;
    Q_INVOKABLE void changeIndent(QQuickTextDocument *doc, int start, int end, int delta);
    Q_INVOKABLE void clearFormatting(QQuickTextDocument *doc, int start, int end);
    Q_INVOKABLE void clearTags(QQuickTextDocument *doc, int start, int end);
};
