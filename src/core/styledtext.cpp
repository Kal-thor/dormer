// SPDX-License-Identifier: GPL-3.0-or-later
#include "styledtext.h"

#include <QBrush>
#include <QColor>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>

#include <memory>

using namespace Qt::StringLiterals;

namespace StyledText {
namespace {
// Markers stand in for the tags while Qt's Markdown reader/writer runs: Unicode private-use characters, which it
// copies through untouched and never escapes. One code point per tag occurrence.
constexpr char16_t FirstMarker = 0xE000;
constexpr char16_t LastMarker = 0xF8FF;

const QRegularExpression &tagRx()
{
    static const QRegularExpression rx(
        u"<span style=\"([^\"<>]*)\">|</span>|<u>|</u>|<mark(?: style=\"([^\"<>]*)\")?>|</mark>|<!--(align|spacing|indent):([a-z0-9.]+)-->"_s);
    return rx;
}

QString hex(const QColor &c)
{
    return c.name(QColor::HexRgb);
}

// "color:#d93b3b; font-size:14pt" -> {color: "#d93b3b", size: 14}
QVariantMap parseCss(const QString &css)
{
    QVariantMap out;
    for (const QString &decl : css.split(u';', Qt::SkipEmptyParts)) {
        const int colon = decl.indexOf(u':');
        if (colon < 0)
            continue;
        const QString k = decl.left(colon).trimmed().toLower();
        QString v = decl.mid(colon + 1).trimmed();
        if (k == u"color"_s && QColor::isValidColorName(v))
            out[u"color"_s] = hex(QColor::fromString(v));
        else if ((k == u"background-color"_s || k == u"background"_s) && QColor::isValidColorName(v))
            out[u"highlight"_s] = hex(QColor::fromString(v));
        else if (k == u"text-decoration"_s && v.contains(u"underline"_s))
            out[u"underline"_s] = true;
        else if (k == u"vertical-align"_s && (v == u"sub"_s || v == u"super"_s))
            out[u"valign"_s] = v;
        else if (k == u"font-family"_s) {
            v = v.split(u',').first().trimmed();
            if (v.size() >= 2 && (v.front() == u'\'' || v.front() == u'"'))
                v = v.mid(1, v.size() - 2);
            if (!v.isEmpty())
                out[u"family"_s] = v;
        } else if (k == u"font-size"_s && v.endsWith(u"pt"_s)) {
            bool ok = false;
            const double pt = v.chopped(2).toDouble(&ok);
            if (ok && pt >= 4 && pt <= 400)
                out[u"size"_s] = pt;
        }
    }
    return out;
}

QString css(const QVariantMap &s)
{
    QStringList parts;
    if (s.contains(u"color"_s))
        parts << u"color:"_s + s.value(u"color"_s).toString();
    if (s.contains(u"highlight"_s))
        parts << u"background-color:"_s + s.value(u"highlight"_s).toString();
    if (s.value(u"underline"_s).toBool())
        parts << u"text-decoration:underline"_s;
    if (s.contains(u"family"_s))
        parts << u"font-family:'"_s + s.value(u"family"_s).toString().remove(u'\'').remove(u'"') + u'\'';
    if (s.contains(u"size"_s))
        parts << u"font-size:"_s + QString::number(s.value(u"size"_s).toDouble()) + u"pt"_s;
    if (s.contains(u"valign"_s))
        parts << u"vertical-align:"_s + s.value(u"valign"_s).toString();
    return parts.join(u"; "_s);
}

// the opening and closing tag for one styled run
QPair<QString, QString> tagsFor(const QVariantMap &s)
{
    if (s.size() == 1 && s.value(u"underline"_s).toBool())
        return {u"<u>"_s, u"</u>"_s};
    if (s.size() == 1 && s.contains(u"highlight"_s))
        return {u"<mark style=\"background-color:"_s + s.value(u"highlight"_s).toString() + u"\">"_s, u"</mark>"_s};
    return {u"<span style=\""_s + css(s) + u"\">"_s, u"</span>"_s};
}

Qt::Alignment alignmentFrom(const QString &a)
{
    if (a == u"center"_s)
        return Qt::AlignHCenter;
    if (a == u"right"_s)
        return Qt::AlignRight;
    if (a == u"justify"_s)
        return Qt::AlignJustify;
    return Qt::AlignLeft;
}

QString alignmentName(Qt::Alignment a)
{
    if (a & Qt::AlignHCenter)
        return u"center"_s;
    if (a & Qt::AlignRight)
        return u"right"_s;
    if (a & Qt::AlignJustify)
        return u"justify"_s;
    return u"left"_s;
}
} // namespace

QVariantMap styleOf(const QTextCharFormat &f)
{
    QVariantMap s;
    // links bring their own colour and underline; code its own font
    if (!f.isAnchor()) {
        if (f.hasProperty(QTextFormat::ForegroundBrush) && f.foreground().style() != Qt::NoBrush)
            s[u"color"_s] = hex(f.foreground().color());
        if (f.fontUnderline())
            s[u"underline"_s] = true;
    }
    if (f.hasProperty(QTextFormat::BackgroundBrush) && f.background().style() != Qt::NoBrush)
        s[u"highlight"_s] = hex(f.background().color());
    if (!f.fontFixedPitch() && f.hasProperty(QTextFormat::FontFamilies)) {
        const QStringList fams = f.fontFamilies().toStringList();
        if (!fams.isEmpty() && !fams.first().isEmpty())
            s[u"family"_s] = fams.first();
    }
    if (f.hasProperty(QTextFormat::FontPointSize) && f.fontPointSize() > 0)
        s[u"size"_s] = f.fontPointSize();
    if (f.verticalAlignment() == QTextCharFormat::AlignSubScript)
        s[u"valign"_s] = u"sub"_s;
    else if (f.verticalAlignment() == QTextCharFormat::AlignSuperScript)
        s[u"valign"_s] = u"super"_s;
    return s;
}

void applyStyle(QTextCharFormat &f, const QString &key, const QVariant &value)
{
    if (key == u"color"_s) {
        const QColor c = QColor::fromString(value.toString());
        if (c.isValid())
            f.setForeground(c);
        else
            f.clearForeground();
    } else if (key == u"highlight"_s) {
        const QColor c = QColor::fromString(value.toString());
        if (c.isValid())
            f.setBackground(c);
        else
            f.clearBackground();
    } else if (key == u"underline"_s) {
        if (value.toBool())
            f.setFontUnderline(true);
        else {
            f.clearProperty(QTextFormat::FontUnderline);
            f.clearProperty(QTextFormat::TextUnderlineStyle);
        }
    } else if (key == u"family"_s) {
        if (!value.toString().isEmpty())
            f.setFontFamilies(QStringList{value.toString()});
        else
            f.clearProperty(QTextFormat::FontFamilies);
    } else if (key == u"size"_s) {
        if (value.toDouble() > 0)
            f.setFontPointSize(value.toDouble());
        else
            f.clearProperty(QTextFormat::FontPointSize);
    } else if (key == u"valign"_s) {
        const QString v = value.toString();
        if (v == u"sub"_s)
            f.setVerticalAlignment(QTextCharFormat::AlignSubScript);
        else if (v == u"super"_s)
            f.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
        else
            f.clearProperty(QTextFormat::TextVerticalAlignment);
    }
}

void setStyle(QTextDocument *doc, int start, int end, const QString &key, const QVariant &value)
{
    if (!doc || start == end)
        return;
    const int max = std::max(0, doc->characterCount() - 1);
    const int lo = std::clamp(std::min(start, end), 0, max), hi = std::clamp(std::max(start, end), 0, max);
    // fragment by fragment, so clearing a style keeps everything else (links stay links)
    struct Piece { int from, to; QTextCharFormat f; };
    QList<Piece> pieces;
    for (QTextBlock b = doc->findBlock(lo); b.isValid() && b.position() <= hi; b = b.next()) {
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment fr = it.fragment();
            const int a = std::max(lo, fr.position()), z = std::min(hi, fr.position() + fr.length());
            if (a < z)
                pieces << Piece{a, z, fr.charFormat()};
        }
    }
    QTextCursor c(doc);
    c.beginEditBlock();
    for (Piece &p : pieces) {
        applyStyle(p.f, key, value);
        if (p.f.isAnchor() && key == u"color"_s && !QColor::fromString(value.toString()).isValid())
            p.f.setForeground(QColor(0x2e, 0x6f, 0xd8)); // re-coloured link back to a link colour
        if (p.f.isAnchor() && key == u"underline"_s)
            p.f.setFontUnderline(true);
        c.setPosition(p.from);
        c.setPosition(p.to, QTextCursor::KeepAnchor);
        c.setCharFormat(p.f);
    }
    c.endEditBlock();
}

void setAlignment(QTextDocument *doc, int start, int end, const QString &align)
{
    if (!doc)
        return;
    QTextCursor c(doc);
    c.beginEditBlock();
    QTextBlock b = doc->findBlock(std::min(start, end));
    const QTextBlock last = doc->findBlock(std::max(start, end));
    while (b.isValid()) {
        QTextCursor bc(b);
        QTextBlockFormat bf = b.blockFormat();
        bf.setAlignment(alignmentFrom(align));
        bc.setBlockFormat(bf);
        if (b == last)
            break;
        b = b.next();
    }
    c.endEditBlock();
}

template<typename F>
static void eachBlock(QTextDocument *doc, int start, int end, F f)
{
    QTextCursor c(doc);
    c.beginEditBlock();
    QTextBlock b = doc->findBlock(std::min(start, end));
    const QTextBlock last = doc->findBlock(std::max(start, end));
    while (b.isValid()) {
        QTextCursor bc(b);
        QTextBlockFormat bf = b.blockFormat();
        f(b, bf);
        bc.setBlockFormat(bf);
        if (b == last)
            break;
        b = b.next();
    }
    c.endEditBlock();
}

void setLineSpacing(QTextDocument *doc, int start, int end, double spacing)
{
    if (!doc)
        return;
    eachBlock(doc, start, end, [&](const QTextBlock &, QTextBlockFormat &bf) {
        if (spacing <= 0 || qFuzzyCompare(spacing, 1.0)) {
            bf.clearProperty(QTextFormat::LineHeight);
            bf.clearProperty(QTextFormat::LineHeightType);
        } else {
            bf.setLineHeight(std::clamp(spacing, 0.5, 5.0) * 100, QTextBlockFormat::ProportionalHeight);
        }
    });
}

double lineSpacingAt(const QTextDocument *doc, int pos)
{
    if (!doc)
        return 1.0;
    const QTextBlockFormat bf = doc->findBlock(std::max(0, pos)).blockFormat();
    if (bf.lineHeightType() == QTextBlockFormat::ProportionalHeight && bf.lineHeight() > 0)
        return bf.lineHeight() / 100.0;
    return 1.0;
}

void setParagraphIndent(QTextDocument *doc, int start, int end, int level)
{
    if (!doc)
        return;
    eachBlock(doc, start, end, [&](const QTextBlock &, QTextBlockFormat &bf) {
        if (level <= 0)
            bf.clearProperty(QTextFormat::BlockIndent);
        else
            bf.setIndent(std::min(level, 12));
    });
}

QString alignmentAt(const QTextDocument *doc, int pos)
{
    if (!doc)
        return u"left"_s;
    const QTextBlock b = doc->findBlock(std::max(0, pos));
    return b.isValid() ? alignmentName(b.blockFormat().alignment()) : u"left"_s;
}

QString stripTags(const QString &markdown)
{
    QString s = markdown;
    s.remove(tagRx());
    return s;
}

void setMarkdown(QTextDocument *doc, const QString &markdown)
{
    if (!doc)
        return;
    // 1. tags -> markers
    struct Tag { QString kind; QVariantMap style; QString align; QString value; };
    QList<Tag> tags;
    QString md;
    md.reserve(markdown.size());
    int last = 0;
    for (auto it = tagRx().globalMatch(markdown); it.hasNext();) {
        const auto m = it.next();
        if (FirstMarker + tags.size() > LastMarker)
            break;
        md += QStringView(markdown).mid(last, m.capturedStart() - last);
        last = int(m.capturedEnd());
        const QString t = m.captured(0);
        Tag tag;
        if (t.startsWith(u"<span"_s)) {
            tag = {u"open"_s, parseCss(m.captured(1)), {}, {}};
        } else if (t == u"<u>"_s) {
            tag = {u"open"_s, {{u"underline"_s, true}}, {}, {}};
        } else if (t.startsWith(u"<mark"_s)) {
            QVariantMap st = parseCss(m.captured(2));
            if (!st.contains(u"highlight"_s))
                st[u"highlight"_s] = u"#ffe14d"_s; // a plain <mark> is yellow everywhere
            tag = {u"open"_s, st, {}, {}};
        } else if (t.startsWith(u"<!--"_s)) {
            tag = {m.captured(3), {}, m.captured(3) == u"align"_s ? m.captured(4) : QString(), m.captured(4)};
        } else {
            tag = {u"close"_s, {}, {}, {}};
        }
        md += QChar(char16_t(FirstMarker + tags.size()));
        tags << tag;
    }
    md += QStringView(markdown).mid(last);

    const bool undo = doc->isUndoRedoEnabled();
    doc->setUndoRedoEnabled(false);
    doc->setMarkdown(md, QTextDocument::MarkdownDialectGitHub);
    if (tags.isEmpty()) {
        doc->setUndoRedoEnabled(undo);
        return;
    }
    // 2. markers -> formats. Positions in toPlainText() are document positions.
    const QString text = doc->toPlainText();
    QList<QPair<int, int>> found; // (position, tag index)
    for (int i = 0; i < text.size(); ++i) {
        const char16_t ch = text.at(i).unicode();
        if (ch >= FirstMarker && ch < FirstMarker + tags.size())
            found << qMakePair(i, int(ch - FirstMarker));
    }
    QList<QVariantMap> stack;
    for (int k = 0; k < found.size(); ++k) {
        const Tag &t = tags.at(found[k].second);
        if (t.kind == u"open"_s)
            stack << t.style;
        else if (t.kind == u"close"_s && !stack.isEmpty())
            stack.removeLast();
        else if (t.kind == u"align"_s)
            setAlignment(doc, found[k].first, found[k].first, t.align);
        else if (t.kind == u"spacing"_s)
            setLineSpacing(doc, found[k].first, found[k].first, t.value.toDouble());
        else if (t.kind == u"indent"_s && !doc->findBlock(found[k].first).textList())
            setParagraphIndent(doc, found[k].first, found[k].first, t.value.toInt());
        if (stack.isEmpty())
            continue;
        const int from = found[k].first + 1;
        const int to = k + 1 < found.size() ? found[k + 1].first : int(text.size());
        if (from >= to)
            continue;
        QVariantMap merged;
        for (const QVariantMap &s : std::as_const(stack))
            merged.insert(s);
        for (auto i = merged.cbegin(); i != merged.cend(); ++i)
            setStyle(doc, from, to, i.key(), i.value());
    }
    // 3. drop the markers, last first so positions stay valid
    QTextCursor c(doc);
    for (auto it = found.crbegin(); it != found.crend(); ++it) {
        c.setPosition(it->first);
        c.setPosition(it->first + 1, QTextCursor::KeepAnchor);
        c.removeSelectedText();
    }
    doc->setUndoRedoEnabled(undo);
}

QString toMarkdown(const QTextDocument *source)
{
    if (!source || source->isEmpty())
        return {};
    // runs of equal style per block, and aligned blocks; nothing styled: Qt's writer as is
    struct Run { int from, to; QVariantMap style; QTextCharFormat f; };
    QList<Run> runs;
    QList<QPair<int, QString>> aligns; // (block end position, align)
    for (QTextBlock b = source->begin(); b.isValid(); b = b.next()) {
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment fr = it.fragment();
            const QVariantMap s = styleOf(fr.charFormat());
            if (s.isEmpty())
                continue;
            if (!runs.isEmpty() && runs.last().to == fr.position() && runs.last().style == s
                && source->findBlock(runs.last().from) == b)
                runs.last().to = fr.position() + fr.length();
            else
                runs << Run{fr.position(), fr.position() + fr.length(), s, fr.charFormat()};
        }
        if (b.length() > 1) {
            // paragraph settings Markdown has no syntax for: one marker per paragraph, at its end
            QString tags;
            const QString a = alignmentName(b.blockFormat().alignment());
            if (a != u"left"_s)
                tags += u"<!--align:"_s + a + u"-->"_s;
            const double sp = lineSpacingAt(source, b.position());
            if (!qFuzzyCompare(sp, 1.0))
                tags += u"<!--spacing:"_s + QString::number(sp) + u"-->"_s;
            if (!b.textList() && b.blockFormat().indent() > 0)
                tags += u"<!--indent:"_s + QString::number(b.blockFormat().indent()) + u"-->"_s;
            if (!tags.isEmpty())
                aligns << qMakePair(b.position() + b.length() - 1, tags);
        }
    }
    auto finish = [](QString md) {
        while (md.endsWith(u'\n'))
            md.chop(1);
        // Templates keep empty list items and lines with a no-break space (Qt's reader drops truly empty ones).
        // Once something is typed there it isn't needed any more.
        static const QRegularExpression placeholder(uR"((^|\n)([ \t]*(?:(?:[-*+]|\d+[.)])[ \t]+(?:\[[ xX]\][ \t])?)?)\x{00a0}(?=[^\s\x{00a0}]))"_s);
        if (md.contains(QChar(0x00a0)))
            md.replace(placeholder, u"\\1\\2"_s);
        return md;
    };
    if (runs.isEmpty() && aligns.isEmpty())
        return finish(source->toMarkdown(QTextDocument::MarkdownDialectGitHub));

    // insert markers into a copy, from the end backwards
    std::unique_ptr<QTextDocument> doc(source->clone());
    struct Insert { int pos; int order; QString tag; QTextCharFormat f; };
    QList<Insert> inserts;
    for (const Run &r : std::as_const(runs)) {
        const auto t = tagsFor(r.style);
        inserts << Insert{r.from, 2, t.first, r.f} << Insert{r.to, 0, t.second, r.f};
    }
    for (const auto &a : std::as_const(aligns)) {
        QTextCursor at(doc.get());
        at.setPosition(std::max(0, a.first - 1));
        at.setPosition(a.first, QTextCursor::KeepAnchor);
        inserts << Insert{a.first, 1, a.second, at.charFormat()};
    }
    if (inserts.size() > LastMarker - FirstMarker)
        return finish(source->toMarkdown(QTextDocument::MarkdownDialectGitHub));
    // later positions first. Inserts at one position end up in reverse order, so opening (2) goes in first and
    // the result reads: closing tags, alignment, opening tags
    std::stable_sort(inserts.begin(), inserts.end(), [](const Insert &a, const Insert &b) {
        return a.pos != b.pos ? a.pos > b.pos : a.order > b.order;
    });
    // Qt's writer turns underline into _emphasis_: underline is written as a tag instead
    {
        QList<QPair<int, int>> underlined;
        for (QTextBlock b = doc->begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it)
                if (it.fragment().charFormat().fontUnderline() && !it.fragment().charFormat().isAnchor())
                    underlined << qMakePair(it.fragment().position(), it.fragment().position() + it.fragment().length());
        QTextCursor u(doc.get());
        for (const auto &r : std::as_const(underlined)) {
            u.setPosition(r.first);
            u.setPosition(r.second, QTextCursor::KeepAnchor);
            QTextCharFormat f;
            f.setFontUnderline(false);
            u.mergeCharFormat(f);
        }
    }
    // plain paragraph indents are written as markers; Qt's writer must not turn them into indented code
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        if (!b.textList() && b.blockFormat().indent() > 0) {
            QTextCursor bc(b);
            QTextBlockFormat bf = b.blockFormat();
            bf.clearProperty(QTextFormat::BlockIndent);
            bc.setBlockFormat(bf);
        }
    }
    QStringList tagOf;
    QTextCursor c(doc.get());
    for (const Insert &in : std::as_const(inserts)) {
        c.setPosition(in.pos);
        QTextCharFormat f = in.f;
        f.clearForeground();
        f.clearBackground();
        if (!f.isAnchor())
            f.setFontUnderline(false);
        c.insertText(QString(QChar(char16_t(FirstMarker + tagOf.size()))), f);
        tagOf << in.tag;
    }
    QString md = finish(doc->toMarkdown(QTextDocument::MarkdownDialectGitHub));
    QString out;
    out.reserve(md.size() + 64 * tagOf.size());
    for (const QChar ch : std::as_const(md)) {
        const char16_t u = ch.unicode();
        if (u >= FirstMarker && u < FirstMarker + tagOf.size())
            out += tagOf.at(u - FirstMarker);
        else
            out += ch;
    }
    return out;
}

}
