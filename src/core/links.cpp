// SPDX-License-Identifier: GPL-3.0-or-later
#include "links.h"
#include "tags.h"
#include "styledtext.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <QUrl>

using namespace Qt::StringLiterals;

namespace Links {

static const QStringList kinds = {u"page"_s, u"section"_s, u"group"_s, u"notebook"_s};

QString itemUrl(const QString &kind, const QString &id)
{
    return u"dormer://"_s + kind + u'/' + id;
}

QString paragraphUrl(const QString &pageId, const QString &objectId, int paragraph, const QString &hash)
{
    QString url = itemUrl(u"page"_s, pageId) + u'#' + objectId + u'.' + QString::number(std::max(0, paragraph));
    if (!hash.isEmpty())
        url += u'.' + hash;
    return url;
}

bool isInternal(const QString &url)
{
    return url.startsWith(u"dormer://"_s, Qt::CaseInsensitive);
}

QVariantMap parse(const QString &text)
{
    QVariantMap out{{u"valid"_s, false}, {u"paragraph"_s, -1}};
    const QUrl url(text.trimmed());
    if (url.scheme().compare(Scheme, Qt::CaseInsensitive) != 0)
        return out;
    const QString kind = url.host().toLower();
    QString id = url.path();
    while (id.startsWith(u'/'))
        id.remove(0, 1);
    static const QRegularExpression idRx(u"^[0-9A-Za-z]{10,40}$"_s);
    if (!kinds.contains(kind) || !idRx.match(id).hasMatch())
        return out;
    out[u"valid"_s] = true;
    out[u"kind"_s] = kind;
    out[u"id"_s] = id.toUpper();
    const QStringList frag = url.fragment().split(u'.');
    if (kind == u"page"_s && !frag.isEmpty() && idRx.match(frag[0]).hasMatch()) {
        out[u"object"_s] = frag[0].toUpper();
        bool ok = false;
        const int n = frag.value(1).toInt(&ok);
        out[u"paragraph"_s] = ok ? std::max(0, n) : 0;
        out[u"hash"_s] = frag.value(2).toLower();
    }
    return out;
}

QString normalize(const QString &paragraphText)
{
    QString t = paragraphText;
    t.remove(QChar(0x2028)); // line separators from Shift+Enter
    int consumed = 0;
    Tags::leading(t.trimmed(), &consumed);
    t = t.trimmed().mid(consumed);
    return t.simplified().toCaseFolded();
}

QString hashOf(const QString &paragraphText)
{
    const QString n = normalize(paragraphText);
    if (n.isEmpty())
        return {};
    return QString::fromLatin1(QCryptographicHash::hash(n.toUtf8(), QCryptographicHash::Sha1).toHex().left(8));
}

int findParagraph(const QTextDocument *doc, int paragraph, const QString &hash, bool *exact)
{
    if (exact)
        *exact = false;
    if (!doc)
        return -1;
    const int count = doc->blockCount();
    if (!hash.isEmpty()) {
        int best = -1;
        for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
            if (hashOf(b.text()) != hash)
                continue;
            if (best < 0 || std::abs(b.blockNumber() - paragraph) < std::abs(best - paragraph))
                best = b.blockNumber();
        }
        if (best >= 0) {
            if (exact)
                *exact = true;
            return best;
        }
    }
    if (paragraph >= 0 && paragraph < count) {
        if (exact && hash.isEmpty())
            *exact = true;
        return paragraph;
    }
    return -1;
}

int findHash(const QTextDocument *doc, const QString &hash)
{
    if (!doc || hash.isEmpty())
        return -1;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next())
        if (hashOf(b.text()) == hash)
            return b.blockNumber();
    return -1;
}

// ---- backlinks ----
QVariantList outgoing(const QJsonObject &page, const std::function<QString(const QString &)> &toPlain)
{
    static const QRegularExpression linkRx(u"\\]\\(\\s*<?(dormer://[^)\\s>]+)>?\\s*\\)"_s, QRegularExpression::CaseInsensitiveOption);
    QVariantList out;
    int order = 0;
    for (const QJsonValue &v : page.value(u"objects"_s).toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value(u"type"_s).toString() != u"text"_s)
            continue;
        const QString objectId = o.value(u"id"_s).toString();
        for (const QString &line : o.value(u"md"_s).toString().split(u'\n')) {
            QStringList seen;
            for (auto it = linkRx.globalMatch(line); it.hasNext();) {
                const QVariantMap l = parse(it.next().captured(1));
                if (!l.value(u"valid"_s).toBool() || seen.contains(l.value(u"id"_s).toString()))
                    continue;
                seen << l.value(u"id"_s).toString();
                const QString text = toPlain(line).simplified();
                out << QVariantMap{{u"target"_s, l.value(u"id"_s)}, {u"kind"_s, l.value(u"kind"_s)},
                                   {u"objectId"_s, objectId}, {u"text"_s, text}, {u"hash"_s, hashOf(text)},
                                   {u"order"_s, order}};
            }
            ++order;
        }
    }
    return out;
}

QList<QPair<int, int>> mentions(const QString &markdown, const QString &title)
{
    QList<QPair<int, int>> out;
    const QString t = title.simplified();
    if (t.size() < 3)
        return out;
    // spans that must not be touched: [text](url) links (text included), `code`, <autolinks>, bare URLs
    static const QRegularExpression protectedRx(
        u"\\[[^\\]\\n]*\\]\\([^)\\n]*\\)|`[^`\\n]*`|<[a-z][a-z0-9+.-]*:[^>\\n]*>|\\b[a-z][a-z0-9+.-]*://\\S+|</?(?:span|u|mark)\\b[^>\\n]*>|<!--[^>\\n]*-->"_s,
        QRegularExpression::CaseInsensitiveOption);
    QList<QPair<int, int>> fenced;
    for (auto it = protectedRx.globalMatch(markdown); it.hasNext();) {
        const auto m = it.next();
        fenced << qMakePair(int(m.capturedStart()), int(m.capturedEnd()));
    }
    // spaces in the title match any run of spaces; word boundaries on both ends (Unicode-aware)
    QString pattern = QRegularExpression::escape(t);
    pattern.replace(u"\\ "_s, u"\\s+"_s);
    const QRegularExpression rx(u"(?<![\\w])"_s + pattern + u"(?![\\w])"_s,
                                QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    for (auto it = rx.globalMatch(markdown); it.hasNext();) {
        const auto m = it.next();
        const int s = int(m.capturedStart()), e = int(m.capturedEnd());
        const bool inside = std::any_of(fenced.cbegin(), fenced.cend(), [&](const auto &f) { return s < f.second && e > f.first; });
        if (!inside)
            out << qMakePair(s, e - s);
    }
    return out;
}

QString linkMentions(const QString &markdown, const QString &title, const QString &url, int *count)
{
    const auto spans = mentions(markdown, title);
    if (count)
        *count = int(spans.size());
    QString md = markdown;
    for (auto it = spans.crbegin(); it != spans.crend(); ++it)
        md.replace(it->first, it->second, u'[' + md.mid(it->first, it->second) + u"]("_s + url + u')');
    return md;
}

}
