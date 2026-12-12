// SPDX-License-Identifier: GPL-3.0-or-later
// Tags (OneNote-style): a paragraph is tagged by one or more emoji at its start ("⭐ Call Anna"), after any list
// marker or checkbox. To Do is the Markdown checkbox ("- [ ] …"). Plain Markdown, readable anywhere.
#pragma once
#include <QJsonObject>
#include <QStringList>
#include <QVariantList>

namespace Tags {
// Built-in tag set: [{emoji, label}] (To Do is separate: it's the checkbox).
QVariantList defaults();
// The tag emoji at the start of `text`; `consumed` = how many UTF-16 units they and their trailing spaces use.
QStringList leading(const QString &text, int *consumed = nullptr);
// Every tagged paragraph of a page, in reading order:
// [{tag ("todo" or the emoji), done (to-dos), text (plain), objectId, order}]
QVariantList extract(const QJsonObject &page, const std::function<QString(const QString &)> &toPlain);
}
