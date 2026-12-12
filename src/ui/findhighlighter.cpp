// SPDX-License-Identifier: GPL-3.0-or-later
#include "findhighlighter.h"
#include "spelling.h"

#include <QRegularExpression>
#include <QTextBlock>

using namespace Qt::StringLiterals;
#include <QTextBlock>
#include <QTextDocument>

FindHighlighter::FindHighlighter(QObject *parent)
    : QSyntaxHighlighter(parent)
{
    connect(this, &FindHighlighter::colorChanged, this, &QSyntaxHighlighter::rehighlight);
    connect(Spelling::instance(), &Spelling::changed, this, [this] {
        if (m_spellCheck && document())
            rehighlight();
    });
}

void FindHighlighter::setSpellCheck(bool on)
{
    if (on == m_spellCheck)
        return;
    m_spellCheck = on;
    if (document())
        rehighlight();
    Q_EMIT spellCheckChanged();
}

void FindHighlighter::rehighlightAt(int pos)
{
    if (!document() || pos < 0)
        return;
    const QTextBlock b = document()->findBlock(pos);
    if (b.isValid())
        rehighlightBlock(b);
}

void FindHighlighter::setCursorPosition(int pos)
{
    if (pos == m_cursor)
        return;
    const int old = m_cursor;
    m_cursor = pos;
    // the word the caret left gets checked; the one it entered stops being marked while typing
    if (m_spellCheck && m_typing) {
        rehighlightAt(old);
        if (!document() || document()->findBlock(old) != document()->findBlock(pos))
            rehighlightAt(pos);
    }
    Q_EMIT cursorPositionChanged();
}

void FindHighlighter::setTyping(bool on)
{
    if (on == m_typing)
        return;
    m_typing = on;
    if (m_spellCheck)
        rehighlightAt(m_cursor);
    Q_EMIT typingChanged();
}

namespace {
struct Word { int start, length; };
// words worth checking in a block: letters (and inner apostrophes); not in links, code, addresses or mail
QList<Word> checkableWords(const QTextBlock &block)
{
    QList<Word> out;
    const QString text = block.text();
    static const QRegularExpression word(u"[\\p{L}\\p{M}\\p{N}_]+(?:['\u2019][\\p{L}\\p{M}]+)*"_s,
                                         QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression chunk(u"\\S+"_s);
    // whitespace-separated chunks that look like addresses are skipped whole
    QList<QPair<int, int>> skip;
    for (auto it = chunk.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const QString c = m.captured();
        if (c.contains(u"://"_s) || c.contains(u'@') || c.startsWith(u"www."_s) || c.contains(u'/') || c.contains(u'\\'))
            skip << qMakePair(int(m.capturedStart()), int(m.capturedEnd()));
    }
    for (auto it = word.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        const int s = int(m.capturedStart()), e = int(m.capturedEnd());
        if (std::any_of(skip.cbegin(), skip.cend(), [&](const auto &k) { return s >= k.first && e <= k.second; }))
            continue;
        out << Word{s, e - s};
    }
    // links and code
    QList<Word> kept;
    for (const Word &w : std::as_const(out)) {
        bool bad = false;
        for (auto it = block.begin(); !it.atEnd() && !bad; ++it) {
            const QTextFragment fr = it.fragment();
            const int fs = fr.position() - block.position(), fe = fs + fr.length();
            if (w.start < fe && w.start + w.length > fs && (fr.charFormat().isAnchor() || fr.charFormat().fontFixedPitch()))
                bad = true;
        }
        if (!bad)
            kept << w;
    }
    return kept;
}
}

QVariantMap FindHighlighter::misspelledAt(int pos) const
{
    if (!document() || !m_spellCheck)
        return {};
    const QTextBlock b = document()->findBlock(pos);
    if (!b.isValid())
        return {};
    const int rel = pos - b.position();
    for (const Word &w : checkableWords(b)) {
        if (rel < w.start || rel > w.start + w.length)
            continue;
        const QString word = b.text().mid(w.start, w.length);
        if (!Spelling::instance()->isMisspelled(word))
            return {};
        return {{u"word"_s, word}, {u"start"_s, b.position() + w.start}, {u"end"_s, b.position() + w.start + w.length}};
    }
    return {};
}

FindHighlighter::~FindHighlighter()
{
    // ~QSyntaxHighlighter clears its formats, which emits contentsChanged; this part of the object is gone by then.
    if (document())
        disconnect(document(), nullptr, this, nullptr);
}

void FindHighlighter::setTextDocument(QQuickTextDocument *doc)
{
    if (doc == m_quickDoc)
        return;
    if (document())
        disconnect(document(), nullptr, this, nullptr);
    m_quickDoc = doc;
    setDocument(doc ? doc->textDocument() : nullptr);
    if (doc)
        connect(doc->textDocument(), &QTextDocument::contentsChanged, this, &FindHighlighter::matchesChanged, Qt::UniqueConnection);
    Q_EMIT textDocumentChanged();
    Q_EMIT matchesChanged();
}

void FindHighlighter::setTerm(const QString &term)
{
    if (term == m_term)
        return;
    m_term = term;
    if (document())
        rehighlight();
    Q_EMIT termChanged();
    Q_EMIT matchesChanged();
}

QStringList FindHighlighter::words() const
{
    // same rule as search: every word, matched as typed (case/accents ignored by the comparison below)
    return m_term.simplified().remove(u'"').split(u' ', Qt::SkipEmptyParts);
}

static bool foldEq(QChar a, QChar b)
{
    auto fold = [](QChar c) {
        const QString d = QString(c).normalized(QString::NormalizationForm_D);
        return d.isEmpty() ? c : d.at(0).toCaseFolded();
    };
    return fold(a) == fold(b);
}

static QList<QPair<int, int>> find(const QString &text, const QStringList &words)
{
    QList<QPair<int, int>> out;
    for (const QString &w : words) {
        if (w.isEmpty())
            continue;
        for (int i = 0; i + w.size() <= text.size(); ++i) {
            int k = 0;
            while (k < w.size() && foldEq(text.at(i + k), w.at(k)))
                ++k;
            if (k == w.size()) {
                out.append({i, int(w.size())});
                i += int(w.size()) - 1;
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

void FindHighlighter::highlightBlock(const QString &text)
{
    // highlighted text (Home ▸ Highlight) is always dark, so it reads on any theme; display only, never saved
    const QTextBlock block = currentBlock();
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextCharFormat cf = it.fragment().charFormat();
        if (cf.background().style() != Qt::NoBrush && !cf.hasProperty(QTextFormat::ForegroundBrush)) {
            QTextCharFormat dark;
            dark.setForeground(QColor(0x1f, 0x1f, 0x1f));
            // Qt Quick paints an overlaid range with the overlay's background only: carry the highlight over
            dark.setBackground(cf.background());
            setFormat(it.fragment().position() - block.position(), it.fragment().length(), dark);
        }
    }
    // spelling
    if (m_spellCheck && Spelling::instance()->enabled()) {
        const int caret = m_typing ? m_cursor - block.position() : -2;
        for (const Word &w : checkableWords(block)) {
            if (caret >= w.start && caret <= w.start + w.length)
                continue; // still being typed
            if (!Spelling::instance()->isMisspelled(text.mid(w.start, w.length)))
                continue;
            for (int i = w.start; i < w.start + w.length; ++i) {
                QTextCharFormat f = format(i);
                f.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
                f.setUnderlineColor(QColor(0xe0, 0x2b, 0x2b));
                setFormat(i, 1, f);
            }
        }
    }
    const QStringList ws = words();
    if (ws.isEmpty())
        return;
    for (const auto &m : find(text, ws)) {
        // keep what's already there (dark text on highlights, spelling) under a find hit: setFormat replaces
        for (int i = m.first; i < m.first + m.second; ++i) {
            QTextCharFormat f = format(i);
            f.setBackground(m_color);
            setFormat(i, 1, f);
        }
    }
}

int FindHighlighter::matchCount() const
{
    return int(matches().size());
}

QVariantList FindHighlighter::matches() const
{
    QVariantList out;
    const QStringList ws = words();
    if (ws.isEmpty() || !document())
        return out;
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next())
        for (const auto &m : find(b.text(), ws))
            out << QVariant(QVariantList{b.position() + m.first, b.position() + m.first + m.second}); // << a list would flatten it
    return out;
}
