// SPDX-License-Identifier: GPL-3.0-or-later
#include "tags.h"
#include "styledtext.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace Tags {

QVariantList defaults()
{
    // Ctrl+2 … Ctrl+9 apply the first eight (Ctrl+1 is To Do, Ctrl+0 removes tags), like OneNote.
    const QList<std::pair<QString, QString>> d = {
        {u"⭐"_s, u"Important"_s},       {u"❓"_s, u"Question"_s},        {u"📌"_s, u"Remember for later"_s},
        {u"📖"_s, u"Definition"_s},      {u"💡"_s, u"Idea"_s},            {u"❗"_s, u"Critical"_s},
        {u"👤"_s, u"Contact"_s},         {u"🏠"_s, u"Address"_s},         {u"📞"_s, u"Phone number"_s},
        {u"🌐"_s, u"Website to visit"_s}, {u"🔑"_s, u"Password"_s},        {u"💬"_s, u"Discuss with"_s},
        {u"📅"_s, u"Schedule meeting"_s}, {u"📧"_s, u"Send in email"_s},   {u"📚"_s, u"Book to read"_s},
        {u"🎬"_s, u"Movie to see"_s},     {u"🎵"_s, u"Music to listen to"_s},
    };
    QVariantList out;
    for (const auto &[e, l] : d)
        out << QVariantMap{{u"emoji"_s, e}, {u"label"_s, l}};
    return out;
}

static bool isEmojiBase(char32_t c)
{
    return (c >= 0x1F000 && c <= 0x1FAFF) || (c >= 0x2600 && c <= 0x27BF) || (c >= 0x2B00 && c <= 0x2BFF)
        || (c >= 0x2300 && c <= 0x23FF) || c == 0x2139 || c == 0x2122 || c == 0x00A9 || c == 0x00AE;
}

QStringList leading(const QString &text, int *consumed)
{
    QStringList out;
    int i = 0;
    const int n = int(text.size());
    auto cp = [&](int at, int *len) -> char32_t {
        const QChar c = text.at(at);
        if (c.isHighSurrogate() && at + 1 < n && text.at(at + 1).isLowSurrogate()) {
            *len = 2;
            return QChar::surrogateToUcs4(c, text.at(at + 1));
        }
        *len = 1;
        return c.unicode();
    };
    int end = 0;
    while (i < n) {
        int len = 0;
        if (!isEmojiBase(cp(i, &len)))
            break;
        const int start = i;
        i += len;
        // variation selector, skin tones, ZWJ sequences (👩‍💻) belong to the same emoji
        while (i < n) {
            int l2 = 0;
            const char32_t c = cp(i, &l2);
            if (c == 0xFE0F || (c >= 0x1F3FB && c <= 0x1F3FF)) {
                i += l2;
            } else if (c == 0x200D && i + 1 < n) {
                i += l2;
                int l3 = 0;
                cp(i, &l3);
                i += l3;
            } else {
                break;
            }
        }
        out << text.mid(start, i - start);
        while (i < n && text.at(i) == u' ')
            ++i;
        end = i;
    }
    if (consumed)
        *consumed = end;
    return out;
}

QVariantList extract(const QJsonObject &page, const std::function<QString(const QString &)> &toPlain)
{
    struct Obj { QString id, md; double x, y; };
    QList<Obj> objs;
    for (const QJsonValue &v : page.value(u"objects"_s).toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value(u"type"_s).toString() == u"text"_s)
            objs.append({o.value(u"id"_s).toString(), o.value(u"md"_s).toString(), o.value(u"x"_s).toDouble(), o.value(u"y"_s).toDouble()});
    }
    std::stable_sort(objs.begin(), objs.end(), [](const Obj &a, const Obj &b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
    static const QRegularExpression lead(uR"(^\s*(?:#{1,6}\s+|>\s*)?(?:[-*+]\s+|\d+[.)]\s+)?(?:\[([ xX])\]\s+)?)"_s);
    QVariantList out;
    int order = 0;
    for (const Obj &o : std::as_const(objs)) {
        for (const QString &line : StyledText::stripTags(o.md).split(u'\n')) {
            const auto m = lead.match(line);
            const QString box = m.captured(1);
            const QString rest = line.mid(m.capturedEnd());
            int used = 0;
            const QStringList emojis = leading(rest, &used);
            if (box.isEmpty() && emojis.isEmpty())
                continue;
            const QString text = toPlain(rest.mid(used)).simplified();
            auto add = [&](const QString &tag, bool done) {
                out << QVariantMap{{u"tag"_s, tag}, {u"done"_s, done}, {u"text"_s, text},
                                   {u"objectId"_s, o.id}, {u"order"_s, order++}};
            };
            if (!box.isEmpty())
                add(u"todo"_s, box != u" "_s);
            for (const QString &e : emojis)
                add(e, false);
        }
    }
    return out;
}

} // namespace Tags
