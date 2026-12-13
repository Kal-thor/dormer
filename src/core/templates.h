// SPDX-License-Identifier: GPL-3.0-or-later
// Page templates: built-in presets plus the user's own (pages saved into <library>/_templates/), and the
// {{placeholder}} expansion used when a page is made from one (see docs/FORMAT.md "Templates").
#pragma once
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QString>
#include <QVariantList>

namespace Templates {
inline constexpr auto Dir = "_templates";
inline constexpr auto BuiltinPrefix = "builtin:";

struct Context {
    QDate date = QDate::currentDate();
    QTime time = QTime::currentTime();
    QString title, section, notebook;
    QLocale locale;
};

// Replaces {{date}}, {{date:yyyy-MM-dd}}, {{date+1}}, {{date-7:ddd d MMM}}, {{time}}, {{time:HH:mm}}, {{weekday}},
// {{week}}, {{year}}, {{title}}, {{section}} and {{notebook}}. Unknown placeholders are left as they are.
QString expand(const QString &text, const Context &ctx);

// The built-in presets: [{id, name, description}] (Blank is not one of them: it's "no template").
QVariantList builtinList();
// A built-in template as a template page ({title, objects, template: {name, description}}); {} if unknown.
QJsonObject builtin(const QString &id, const QLocale &locale = QLocale());
bool isBuiltin(const QString &id);

// A new page's content from a template: {title, objects (fresh ids, placeholders expanded), background?}.
// `ctx.title`, when set, is the title; otherwise the template's title (expanded) is used.
QJsonObject instantiate(const QJsonObject &tpl, Context ctx);

// Formats a date as a daily-note title. Empty format = the locale's long date.
QString dailyTitle(const QDate &date, const QString &format, const QLocale &locale = QLocale());
}
