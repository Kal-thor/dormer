// SPDX-License-Identifier: GPL-3.0-or-later
#include "templates.h"
#include "ulid.h"

#include <QRegularExpression>

using namespace Qt::StringLiterals;

namespace {
QJsonObject textBox(double x, double y, double w, const QString &md)
{
    return QJsonObject{{u"id"_s, QString()}, {u"type"_s, u"text"_s}, {u"x"_s, x}, {u"y"_s, y}, {u"w"_s, w}, {u"z"_s, 1}, {u"md"_s, md}};
}

QJsonObject page(const QString &name, const QString &description, const QString &title, const QJsonArray &objects)
{
    return QJsonObject{{u"title"_s, title},
                       {u"objects"_s, objects},
                       {u"template"_s, QJsonObject{{u"name"_s, name}, {u"description"_s, description}}}};
}

struct Builtin {
    const char *id;
    const char *name;
    const char *description;
};
const Builtin kBuiltins[] = {
    {"builtin:meeting", "Meeting notes", "When and who, agenda, notes and action items"},
    {"builtin:daily", "Daily journal", "Today's focus, notes and a short look back"},
    {"builtin:todo", "To-do list", "Must, should and could do"},
    {"builtin:weekly", "Weekly plan", "This week's goals and a table with a row per day"},
    {"builtin:cornell", "Lecture notes", "Cornell layout: cues beside the notes, a summary below"},
};
}

bool Templates::isBuiltin(const QString &id)
{
    return id.startsWith(QLatin1String(BuiltinPrefix));
}

QVariantList Templates::builtinList()
{
    QVariantList out;
    for (const Builtin &b : kBuiltins)
        out.append(QVariantMap{{u"id"_s, QString::fromLatin1(b.id)},
                               {u"name"_s, QString::fromUtf8(b.name)},
                               {u"description"_s, QString::fromUtf8(b.description)},
                               {u"builtin"_s, true}});
    return out;
}

// Empty list items and paragraphs hold a no-break space: Qt's Markdown reader drops empty items and mangles the
// lines around them ("- [ ] \n" turns the heading above into a list item).
QJsonObject Templates::builtin(const QString &id, const QLocale &locale)
{
    const Builtin *b = nullptr;
    for (const Builtin &c : kBuiltins)
        if (id == QLatin1String(c.id))
            b = &c;
    if (!b)
        return {};
    const QString name = QString::fromUtf8(b->name), desc = QString::fromUtf8(b->description);

    if (id == u"builtin:meeting"_s)
        return page(name, desc, u"Meeting {{date:d MMM yyyy}}"_s,
                    {textBox(48, 140, 560,
                             u"**When:** {{date}}, {{time}}\n\n**Where:** \n\n**Who:** \n\n"
                             u"## Agenda\n\n1. \u00a0\n2. \u00a0\n\n## Notes\n\n\u00a0\n\n## Action items\n\n- [ ] \u00a0"_s)});
    if (id == u"builtin:daily"_s)
        return page(name, desc, u"{{date}}"_s,
                    {textBox(48, 140, 560,
                             u"## Today's focus\n\n- [ ] \u00a0\n- [ ] \u00a0\n- [ ] \u00a0\n\n## Notes\n\n\u00a0\n\n## Looking back\n\n"
                             u"What went well: \n\nWhat I'd change: "_s)});
    if (id == u"builtin:todo"_s)
        return page(name, desc, u"To do"_s,
                    {textBox(48, 140, 480,
                             u"## Must do\n\n- [ ] \u00a0\n- [ ] \u00a0\n\n## Should do\n\n- [ ] \u00a0\n\n## Could do\n\n- [ ] \u00a0"_s)});
    if (id == u"builtin:weekly"_s) {
        QJsonArray rows{QJsonArray{u"Day"_s, u"Plans"_s}};
        for (int d = 1; d <= 7; ++d)
            rows.append(QJsonArray{locale.dayName(d, QLocale::LongFormat), QString()});
        return page(name, desc, u"Week {{week}}, {{date:MMMM yyyy}}"_s,
                    {textBox(48, 140, 560, u"## Goals this week\n\n- [ ] \u00a0\n- [ ] \u00a0"_s),
                     QJsonObject{{u"id"_s, QString()},
                                 {u"type"_s, u"table"_s},
                                 {u"x"_s, 48},
                                 {u"y"_s, 270},
                                 {u"w"_s, 560},
                                 {u"z"_s, 2},
                                 {u"cols"_s, QJsonArray{140, 420}},
                                 {u"rows"_s, rows}}});
    }
    if (id == u"builtin:cornell"_s)
        return page(name, desc, u"Lecture {{date:d MMM yyyy}}"_s,
                    {textBox(48, 140, 200, u"**Cues and questions**\n\n\u00a0"_s),
                     textBox(280, 140, 520, u"**Notes**\n\n\u00a0"_s),
                     textBox(48, 460, 752, u"**Summary**\n\n\u00a0"_s)});
    return {};
}

QString Templates::expand(const QString &text, const Context &ctx)
{
    if (!text.contains(u"{{"_s))
        return text;
    static const QRegularExpression re(uR"(\{\{\s*([a-z]+)\s*([+-]\s*\d+)?\s*(?::([^}]*))?\}\})"_s);
    QString out;
    qsizetype last = 0;
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        const QString key = m.captured(1);
        const int offset = m.captured(2).remove(u' ').toInt();
        const QString fmt = m.captured(3).trimmed();
        const QDate date = ctx.date.addDays(offset);
        QString value;
        bool known = true;
        if (key == u"date"_s)
            value = fmt.isEmpty() ? ctx.locale.toString(date, QLocale::LongFormat) : ctx.locale.toString(date, fmt);
        else if (key == u"time"_s)
            value = fmt.isEmpty() ? ctx.locale.toString(ctx.time, QLocale::ShortFormat) : ctx.locale.toString(ctx.time, fmt);
        else if (key == u"weekday"_s)
            value = ctx.locale.dayName(date.dayOfWeek(), QLocale::LongFormat);
        else if (key == u"week"_s)
            value = QString::number(date.weekNumber());
        else if (key == u"year"_s)
            value = QString::number(date.year());
        else if (key == u"title"_s)
            value = ctx.title;
        else if (key == u"section"_s)
            value = ctx.section;
        else if (key == u"notebook"_s)
            value = ctx.notebook;
        else
            known = false;
        out += text.mid(last, m.capturedStart() - last);
        out += known ? value : m.captured(0);
        last = m.capturedEnd();
    }
    out += text.mid(last);
    return out;
}

QJsonObject Templates::instantiate(const QJsonObject &tpl, Context ctx)
{
    QString title = ctx.title.trimmed();
    if (title.isEmpty()) {
        Context c = ctx;
        c.title.clear();
        title = expand(tpl.value(u"title"_s).toString(), c).trimmed();
    }
    ctx.title = title;

    QJsonArray objects;
    for (const QJsonValue &v : tpl.value(u"objects"_s).toArray()) {
        QJsonObject o = v.toObject();
        o.insert(u"id"_s, Ulid::generate());
        const QString type = o.value(u"type"_s).toString();
        if (type == u"text"_s) {
            o.insert(u"md"_s, expand(o.value(u"md"_s).toString(), ctx));
        } else if (type == u"table"_s) {
            QJsonArray rows;
            for (const QJsonValue &r : o.value(u"rows"_s).toArray()) {
                QJsonArray row;
                for (const QJsonValue &cell : r.toArray())
                    row.append(expand(cell.toString(), ctx));
                rows.append(row);
            }
            o.insert(u"rows"_s, rows);
        }
        objects.append(o);
    }
    QJsonObject out{{u"title"_s, title}, {u"objects"_s, objects}};
    if (tpl.contains(u"background"_s))
        out.insert(u"background"_s, tpl.value(u"background"_s));
    if (tpl.contains(u"titleStyle"_s))
        out.insert(u"titleStyle"_s, tpl.value(u"titleStyle"_s));
    return out;
}

QString Templates::dailyTitle(const QDate &date, const QString &format, const QLocale &locale)
{
    return format.trimmed().isEmpty() ? locale.toString(date, QLocale::LongFormat) : locale.toString(date, format);
}
