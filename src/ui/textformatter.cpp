// SPDX-License-Identifier: GPL-3.0-or-later
#include "textformatter.h"
#include "tags.h"
#include "styledtext.h"
#include <QFont>
#include <cmath>
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QPalette>
#include <QUrl>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>

namespace {
QTextDocument *docOf(QQuickTextDocument *d)
{
    return d ? d->textDocument() : nullptr;
}

QTextCursor selection(QTextDocument *d, int start, int end)
{
    const int max = std::max(0, d->characterCount() - 1);
    QTextCursor c(d);
    c.setPosition(std::clamp(std::min(start, end), 0, max));
    c.setPosition(std::clamp(std::max(start, end), 0, max), QTextCursor::KeepAnchor);
    return c;
}

template<typename F>
void forEachBlock(QTextDocument *d, int start, int end, F f)
{
    QTextBlock b = d->findBlock(std::min(start, end));
    const QTextBlock last = d->findBlock(std::max(start, end));
    while (b.isValid()) {
        f(b);
        if (b == last)
            break;
        b = b.next();
    }
}

void leaveList(QTextBlock b)
{
    if (QTextList *l = b.textList())
        l->remove(b);
    QTextCursor bc(b);
    QTextBlockFormat bf = b.blockFormat();
    bf.setIndent(0);
    bf.setMarker(QTextBlockFormat::MarkerType::NoMarker);
    bc.setBlockFormat(bf);
}
}

void TextFormatter::setHeading(QQuickTextDocument *qdoc, int start, int end, int level)
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return;
    level = std::clamp(level, 0, 6);
    QTextCursor edit(d);
    edit.beginEditBlock();
    forEachBlock(d, start, end, [&](QTextBlock b) {
        const int before = b.blockFormat().headingLevel();
        QTextCursor bc(b);
        QTextBlockFormat bf = b.blockFormat();
        bf.setHeadingLevel(level);
        bc.setBlockFormat(bf);
        if (level == 0 && before == 0)
            return;
        // Same sizes Qt's Markdown reader uses, so a reload looks identical.
        QTextCharFormat cf;
        cf.setProperty(QTextFormat::FontSizeAdjustment, level > 0 ? 4 - level : 0);
        cf.setFontWeight(level > 0 ? QFont::Bold : QFont::Normal);
        bc.movePosition(QTextCursor::StartOfBlock);
        bc.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        bc.mergeCharFormat(cf);
        bc.mergeBlockCharFormat(cf);
    });
    edit.endEditBlock();
}

int TextFormatter::headingAt(QQuickTextDocument *qdoc, int pos) const
{
    QTextDocument *d = docOf(qdoc);
    return d ? d->findBlock(pos).blockFormat().headingLevel() : 0;
}

int TextFormatter::listKindAt(QQuickTextDocument *qdoc, int pos) const
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return NoList;
    const QTextBlock b = d->findBlock(pos);
    if (b.blockFormat().marker() != QTextBlockFormat::MarkerType::NoMarker)
        return Checklist;
    if (QTextList *l = b.textList())
        return l->format().style() == QTextListFormat::ListDecimal ? Numbers : Bullets;
    return NoList;
}

void TextFormatter::toggleList(QQuickTextDocument *qdoc, int start, int end, int kind)
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return;
    const int current = listKindAt(qdoc, start);
    QTextCursor c = selection(d, start, end);
    c.beginEditBlock();
    if (current == kind) {
        forEachBlock(d, start, end, leaveList);
    } else {
        const auto style = kind == Numbers ? QTextListFormat::ListDecimal : QTextListFormat::ListDisc;
        if (QTextList *l = c.currentList()) {
            QTextListFormat lf = l->format();
            lf.setStyle(style);
            l->setFormat(lf);
        } else {
            c.createList(style);
        }
        QTextBlockFormat marker;
        marker.setMarker(kind == Checklist ? QTextBlockFormat::MarkerType::Unchecked : QTextBlockFormat::MarkerType::NoMarker);
        c.mergeBlockFormat(marker);
    }
    c.endEditBlock();
}

bool TextFormatter::toggleCheckAt(QQuickTextDocument *qdoc, int pos)
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return false;
    const QTextBlock b = d->findBlock(pos);
    const auto m = b.blockFormat().marker();
    if (m == QTextBlockFormat::MarkerType::NoMarker)
        return false;
    QTextCursor bc(b);
    QTextBlockFormat bf;
    bf.setMarker(m == QTextBlockFormat::MarkerType::Checked ? QTextBlockFormat::MarkerType::Unchecked
                                                            : QTextBlockFormat::MarkerType::Checked);
    bc.mergeBlockFormat(bf);
    return true;
}

int TextFormatter::blockStart(QQuickTextDocument *qdoc, int pos) const
{
    QTextDocument *d = docOf(qdoc);
    return d ? d->findBlock(pos).position() : 0;
}

QVariantMap TextFormatter::charStateAt(QQuickTextDocument *qdoc, int pos) const
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return {};
    QTextCursor c(d);
    c.setPosition(std::clamp(pos, 0, std::max(0, d->characterCount() - 1)));
    const QTextCharFormat f = c.charFormat();
    const QVariantMap st = StyledText::styleOf(f);
    return {{QStringLiteral("bold"), f.fontWeight() >= QFont::DemiBold},
            {QStringLiteral("italic"), f.fontItalic()},
            {QStringLiteral("strikeout"), f.fontStrikeOut()},
            {QStringLiteral("underline"), st.value(QStringLiteral("underline")).toBool()},
            {QStringLiteral("color"), st.value(QStringLiteral("color")).toString()},
            {QStringLiteral("highlight"), st.value(QStringLiteral("highlight")).toString()},
            {QStringLiteral("family"), st.value(QStringLiteral("family")).toString()},
            {QStringLiteral("size"), st.value(QStringLiteral("size")).toDouble()},
            {QStringLiteral("valign"), st.value(QStringLiteral("valign")).toString()},
            {QStringLiteral("align"), StyledText::alignmentAt(d, pos)}};
}

namespace {
const QList<double> kFontSizes{8, 9, 10, 10.5, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72};

// Qt draws FontSizeAdjustment (headings) at these factors of the base size (-2 … +4, as in its HTML import)
double adjustFactor(const QTextCharFormat &f)
{
    static const double factors[] = {0.7, 0.8, 1.0, 1.2, 1.5, 2.0, 2.4};
    if (!f.hasProperty(QTextFormat::FontSizeAdjustment))
        return 1.0;
    return factors[std::clamp(f.intProperty(QTextFormat::FontSizeAdjustment), -2, 4) + 2];
}

struct EffFont { QString family; double size, def; };
EffFont effective(const QTextDocument *d, const QTextCharFormat &f)
{
    const QFont base = d->defaultFont();
    const QVariantMap st = StyledText::styleOf(f);
    EffFont e;
    e.family = st.value(QStringLiteral("family")).toString();
    if (e.family.isEmpty())
        e.family = base.family();
    e.def = std::round(base.pointSizeF() * adjustFactor(f) * 10) / 10;
    e.size = st.value(QStringLiteral("size")).toDouble();
    if (e.size <= 0)
        e.size = e.def;
    return e;
}
} // namespace

QVariantMap TextFormatter::fontState(QQuickTextDocument *qdoc, int start, int end) const
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return {};
    const int max = std::max(0, d->characterCount() - 1);
    const int lo = std::clamp(std::min(start, end), 0, max), hi = std::clamp(std::max(start, end), 0, max);
    QList<EffFont> runs;
    if (lo < hi) {
        for (QTextBlock b = d->findBlock(lo); b.isValid() && b.position() < hi; b = b.next()) {
            if (b.length() <= 1 && b.position() + 1 < hi)
                continue; // empty paragraphs in the middle carry no visible text
            for (auto it = b.begin(); !it.atEnd(); ++it) {
                const QTextFragment fr = it.fragment();
                if (fr.position() + fr.length() > lo && fr.position() < hi)
                    runs << effective(d, fr.charFormat());
            }
        }
    }
    if (runs.isEmpty()) {
        QTextCursor c(d);
        c.setPosition(lo);
        runs << effective(d, c.charFormat());
    }
    EffFont out = runs.first();
    double def = out.def;
    for (const EffFont &r : std::as_const(runs)) {
        if (r.family != out.family)
            out.family.clear();
        if (!qFuzzyCompare(r.size, out.size))
            out.size = 0;
        if (!qFuzzyCompare(r.def, def))
            def = 0;
    }
    return {{QStringLiteral("family"), out.family},
            {QStringLiteral("size"), out.size},
            {QStringLiteral("firstSize"), runs.first().size},
            {QStringLiteral("defaultFamily"), d->defaultFont().family()},
            {QStringLiteral("defaultSize"), def}};
}

QVariantList TextFormatter::fontSizes() const
{
    QVariantList out;
    for (double s : kFontSizes)
        out << s;
    return out;
}

double TextFormatter::stepFontSize(double size, int direction) const
{
    if (direction > 0) {
        for (double s : kFontSizes)
            if (s > size + 0.01)
                return s;
        return std::min(400.0, std::floor(size / 10 + 1) * 10);
    }
    if (size > kFontSizes.last() + 0.01)
        return std::max(kFontSizes.last(), std::ceil(size / 10 - 1) * 10);
    for (auto it = kFontSizes.crbegin(); it != kFontSizes.crend(); ++it)
        if (*it < size - 0.01)
            return *it;
    return std::max(1.0, std::ceil(size) - 1);
}

void TextFormatter::stepFontSizes(QQuickTextDocument *qdoc, int start, int end, int direction)
{
    QTextDocument *d = docOf(qdoc);
    if (!d || start == end)
        return;
    const int max = std::max(0, d->characterCount() - 1);
    const int lo = std::clamp(std::min(start, end), 0, max), hi = std::clamp(std::max(start, end), 0, max);
    struct Piece { int from, to; double size; };
    QList<Piece> pieces;
    for (QTextBlock b = d->findBlock(lo); b.isValid() && b.position() < hi; b = b.next()) {
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment fr = it.fragment();
            const int a = std::max(lo, fr.position()), z = std::min(hi, fr.position() + fr.length());
            if (a >= z)
                continue;
            const EffFont e = effective(d, fr.charFormat());
            const double next = stepFontSize(e.size, direction);
            pieces << Piece{a, z, qFuzzyCompare(next, e.def) ? 0.0 : next};
        }
    }
    QTextCursor c(d);
    c.beginEditBlock();
    for (const Piece &p : std::as_const(pieces))
        StyledText::setStyle(d, p.from, p.to, QStringLiteral("size"), p.size);
    c.endEditBlock();
}

void TextFormatter::setAlignment(QQuickTextDocument *qdoc, int start, int end, const QString &align)
{
    StyledText::setAlignment(docOf(qdoc), start, end, align);
}

void TextFormatter::setLineSpacing(QQuickTextDocument *qdoc, int start, int end, double spacing)
{
    StyledText::setLineSpacing(docOf(qdoc), start, end, spacing);
}

double TextFormatter::lineSpacingAt(QQuickTextDocument *qdoc, int pos) const
{
    return StyledText::lineSpacingAt(docOf(qdoc), pos);
}

int TextFormatter::indentAt(QQuickTextDocument *qdoc, int pos) const
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return 0;
    const QTextBlock b = d->findBlock(std::max(0, pos));
    if (QTextList *l = b.textList())
        return l->format().indent();
    return b.blockFormat().indent();
}

void TextFormatter::changeIndent(QQuickTextDocument *qdoc, int start, int end, int delta)
{
    QTextDocument *d = docOf(qdoc);
    if (!d || delta == 0)
        return;
    QList<QTextBlock> blocks;
    forEachBlock(d, start, end, [&](QTextBlock b) { blocks << b; });
    QTextCursor edit(d);
    edit.beginEditBlock();
    for (const QTextBlock &b : std::as_const(blocks)) {
        if (QTextList *l = b.textList()) {
            // list items: one nesting level deeper or shallower (written as a nested Markdown list)
            QTextListFormat lf = l->format();
            const int level = lf.indent() + delta;
            if (level < 1) {
                leaveList(b);
                continue;
            }
            const auto marker = b.blockFormat().marker();
            lf.setIndent(std::min(level, 8));
            // nested bullets change their look per level, like OneNote
            if (lf.style() != QTextListFormat::ListDecimal) {
                static const QTextListFormat::Style looks[] = {QTextListFormat::ListDisc, QTextListFormat::ListCircle, QTextListFormat::ListSquare};
                lf.setStyle(looks[(lf.indent() - 1) % 3]);
            }
            QTextCursor bc(b);
            l->remove(b);
            // join the neighbouring list at that level (the previous item's), so numbering continues
            QTextList *join = nullptr;
            for (QTextBlock p = b.previous(); p.isValid() && p.textList(); p = p.previous()) {
                if (p.textList()->format().indent() == lf.indent()) {
                    join = p.textList();
                    break;
                }
                if (p.textList()->format().indent() < lf.indent())
                    break;
            }
            if (join)
                join->add(b);
            else
                bc.createList(lf);
            QTextBlockFormat bf = b.blockFormat();
            bf.setIndent(0);
            bf.setMarker(marker);
            bc.setBlockFormat(bf);
        } else {
            StyledText::setParagraphIndent(d, b.position(), b.position(), std::max(0, b.blockFormat().indent() + delta));
        }
    }
    edit.endEditBlock();
}

void TextFormatter::clearFormatting(QQuickTextDocument *qdoc, int start, int end)
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return;
    if (start == end) { // no selection: the whole paragraph
        const QTextBlock b = d->findBlock(start);
        start = b.position();
        end = b.position() + b.length() - 1;
    }
    QTextCursor edit(d);
    edit.beginEditBlock();
    setHeading(qdoc, start, end, 0);
    StyledText::setAlignment(d, start, end, QStringLiteral("left"));
    StyledText::setLineSpacing(d, start, end, 1.0);
    const int lo = std::min(start, end), hi = std::max(start, end);
    struct Piece { int from, to; QTextCharFormat f; };
    QList<Piece> pieces;
    for (QTextBlock b = d->findBlock(lo); b.isValid() && b.position() <= hi; b = b.next()) {
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment fr = it.fragment();
            const int a = std::max(lo, fr.position()), z = std::min(hi, fr.position() + fr.length());
            if (a >= z)
                continue;
            const QTextCharFormat old = fr.charFormat();
            QTextCharFormat f;
            if (old.isAnchor()) { // links stay links
                f.setAnchor(true);
                f.setAnchorHref(old.anchorHref());
                f.setForeground(old.foreground());
                f.setFontUnderline(true);
            }
            pieces << Piece{a, z, f};
        }
    }
    for (const Piece &p : std::as_const(pieces)) {
        QTextCursor c(d);
        c.setPosition(p.from);
        c.setPosition(p.to, QTextCursor::KeepAnchor);
        c.setCharFormat(p.f);
    }
    edit.endEditBlock();
}

void TextFormatter::setCharProperty(QQuickTextDocument *qdoc, int start, int end, const QString &prop, const QVariant &value)
{
    QTextDocument *d = docOf(qdoc);
    if (!d || start == end)
        return;
    const bool on = value.toBool();
    if (prop != QLatin1String("bold") && prop != QLatin1String("italic") && prop != QLatin1String("strikeout")) {
        StyledText::setStyle(d, start, end, prop, value);
        return;
    }
    QTextCharFormat f;
    if (prop == QLatin1String("bold"))
        f.setFontWeight(on ? QFont::Bold : QFont::Normal);
    else if (prop == QLatin1String("italic"))
        f.setFontItalic(on);
    else if (prop == QLatin1String("strikeout"))
        f.setFontStrikeOut(on);
    else
        return;
    QTextCursor c = selection(d, start, end);
    c.mergeCharFormat(f);
}

void TextFormatter::setLink(QQuickTextDocument *qdoc, int start, int end, const QString &url, const QString &text)
{
    QTextDocument *d = docOf(qdoc);
    if (!d || url.trimmed().isEmpty())
        return;
    QString href = url.trimmed();
    if (!href.contains(QLatin1Char(':')) && href.contains(QLatin1Char('.')))
        href.prepend(QStringLiteral("https://")); // "example.org" -> a usable link
    QTextCharFormat f;
    f.setAnchor(true);
    f.setAnchorHref(href);
    f.setFontUnderline(true);
    f.setForeground(QGuiApplication::palette().color(QPalette::Link));
    if (start == end) {
        QTextCursor c(d);
        c.setPosition(std::clamp(start, 0, std::max(0, d->characterCount() - 1)));
        c.beginEditBlock();
        c.insertText(text.isEmpty() ? url : text, f);
        c.setCharFormat(QTextCharFormat()); // typing after the link is plain again
        c.endEditBlock();
    } else {
        QTextCursor c = selection(d, start, end);
        c.mergeCharFormat(f);
    }
}

QString TextFormatter::linkAt(QQuickTextDocument *qdoc, int pos) const
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return {};
    QTextCursor c(d);
    c.setPosition(std::clamp(pos + 1, 0, std::max(0, d->characterCount() - 1)));
    const QTextCharFormat f = c.charFormat();
    return f.isAnchor() ? f.anchorHref() : QString();
}

int TextFormatter::replaceText(QQuickTextDocument *qdoc, int start, int end, const QString &text)
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return -1;
    QTextCursor c = selection(d, start, end);
    QTextCursor at(d);
    at.setPosition(std::min(c.selectionStart() + 1, std::max(0, d->characterCount() - 1)));
    const QTextCharFormat f = at.charFormat();
    c.beginEditBlock();
    c.removeSelectedText();
    c.insertText(text, f);
    c.endEditBlock();
    return c.position();
}

bool TextFormatter::clipboardHasText() const
{
    const QMimeData *m = QGuiApplication::clipboard()->mimeData();
    return m && m->hasText() && !m->text().isEmpty();
}

int TextFormatter::pastePlain(QQuickTextDocument *qdoc, int start, int end)
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return -1;
    QString text = QGuiApplication::clipboard()->text();
    if (text.isEmpty())
        return -1;
    text.replace(QLatin1String("\r\n"), QLatin1String("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QTextCursor c = selection(d, start, end);
    // the format of the text it lands next to, minus any link (a pasted address shouldn't join a link)
    QTextCursor at(d);
    at.setPosition(c.selectionStart());
    QTextCharFormat f = at.charFormat();
    if (f.isAnchor()) {
        f.setAnchor(false);
        f.clearProperty(QTextFormat::AnchorHref);
        f.clearProperty(QTextFormat::FontUnderline);
        f.clearProperty(QTextFormat::TextUnderlineStyle);
        f.clearForeground();
    }
    c.beginEditBlock();
    c.removeSelectedText();
    c.insertText(text, f);
    c.endEditBlock();
    return c.position();
}

bool TextFormatter::atLinkEnd(QQuickTextDocument *qdoc, int pos) const
{
    QTextDocument *d = docOf(qdoc);
    if (!d || pos < 0 || pos >= d->characterCount())
        return false;
    QTextCursor c(d);
    c.setPosition(pos);
    const QString before = c.charFormat().isAnchor() ? c.charFormat().anchorHref() : QString();
    if (before.isEmpty())
        return false;
    if (c.atBlockEnd())
        return true;
    c.movePosition(QTextCursor::NextCharacter);
    const QTextCharFormat after = c.charFormat();
    return !after.isAnchor() || after.anchorHref() != before;
}

void TextFormatter::clearLink(QQuickTextDocument *qdoc, int start, int end)
{
    QTextDocument *d = docOf(qdoc);
    if (!d || start >= end)
        return;
    QTextCursor c = selection(d, start, end);
    QTextCharFormat f = c.charFormat();
    f.setAnchor(false);
    f.clearProperty(QTextFormat::AnchorHref);
    f.clearProperty(QTextFormat::TextUnderlineStyle);
    f.clearProperty(QTextFormat::FontUnderline);
    f.clearForeground();
    c.setCharFormat(f);
}

// ---- tags ----
namespace {
QList<QTextBlock> blocksIn(QTextDocument *d, int start, int end)
{
    QList<QTextBlock> out;
    for (QTextBlock b = d->findBlock(std::min(start, end)); b.isValid(); b = b.next()) {
        out << b;
        if (b.contains(std::max(start, end)) || b.position() > std::max(start, end))
            break;
    }
    return out;
}
}

bool TextFormatter::toggleTag(QQuickTextDocument *qdoc, int start, int end, const QString &emoji)
{
    QTextDocument *d = docOf(qdoc);
    if (!d || emoji.isEmpty())
        return false;
    const QList<QTextBlock> blocks = blocksIn(d, start, end);
    bool all = !blocks.isEmpty();
    for (const QTextBlock &b : blocks)
        all &= Tags::leading(b.text()).contains(emoji);
    QTextCursor c(d);
    c.beginEditBlock();
    for (const QTextBlock &b : blocks) {
        int used = 0;
        const QStringList tags = Tags::leading(b.text(), &used);
        if (all) {
            // remove just this emoji (and its space)
            int at = 0;
            for (const QString &t : tags) {
                int len = int(t.size());
                const QString here = b.text().mid(at);
                if (here.startsWith(emoji)) {
                    while (at + len < b.text().size() && b.text().at(at + len) == u' ')
                        ++len;
                    c.setPosition(b.position() + at);
                    c.setPosition(b.position() + at + len, QTextCursor::KeepAnchor);
                    c.removeSelectedText();
                    break;
                }
                at += int(t.size());
                while (at < b.text().size() && b.text().at(at) == u' ')
                    ++at;
            }
        } else if (!tags.contains(emoji)) {
            // after the tags already there
            c.setPosition(b.position() + used);
            c.insertText(emoji + u' ');
        }
    }
    c.endEditBlock();
    return !all;
}

QStringList TextFormatter::tagsAt(QQuickTextDocument *qdoc, int pos) const
{
    QTextDocument *d = docOf(qdoc);
    return d ? Tags::leading(d->findBlock(pos).text()) : QStringList();
}

void TextFormatter::clearTags(QQuickTextDocument *qdoc, int start, int end)
{
    QTextDocument *d = docOf(qdoc);
    if (!d)
        return;
    QTextCursor c(d);
    c.beginEditBlock();
    for (const QTextBlock &b : blocksIn(d, start, end)) {
        int used = 0;
        Tags::leading(b.text(), &used);
        if (used > 0) {
            c.setPosition(b.position());
            c.setPosition(b.position() + used, QTextCursor::KeepAnchor);
            c.removeSelectedText();
        }
    }
    c.endEditBlock();
}
