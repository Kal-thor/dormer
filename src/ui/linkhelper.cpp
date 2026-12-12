// SPDX-License-Identifier: GPL-3.0-or-later
#include "linkhelper.h"
#include "links.h"
#include "pagedocument.h"


#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QTextBlock>
#include <QTextDocument>

using namespace Qt::StringLiterals;

QString LinkHelper::itemUrl(const QString &kind, const QString &id) const { return Links::itemUrl(kind, id); }

QString LinkHelper::paragraphUrl(const QString &pageId, const QString &objectId, int paragraph, const QString &hash) const
{
    return Links::paragraphUrl(pageId, objectId, paragraph, hash);
}

QVariantMap LinkHelper::parse(const QString &url) const { return Links::parse(url); }
bool LinkHelper::isInternal(const QString &url) const { return Links::isInternal(url); }

QVariantMap LinkHelper::anchorAt(QQuickTextDocument *doc, int pos) const
{
    if (!doc || !doc->textDocument())
        return {};
    const QTextBlock b = doc->textDocument()->findBlock(std::max(0, pos));
    if (!b.isValid())
        return {};
    return {{u"paragraph"_s, b.blockNumber()}, {u"hash"_s, Links::hashOf(b.text())},
            {u"text"_s, Links::normalize(b.text()).isEmpty() ? QString() : b.text().simplified()}};
}

static QVariantMap rangeOf(const QTextDocument *d, int block, bool exact)
{
    const QTextBlock b = block >= 0 ? d->findBlockByNumber(block) : QTextBlock();
    if (!b.isValid())
        return {{u"start"_s, -1}, {u"end"_s, -1}, {u"exact"_s, false}};
    return {{u"start"_s, b.position()}, {u"end"_s, b.position() + b.length() - 1}, {u"exact"_s, exact}};
}

QVariantMap LinkHelper::findParagraph(QQuickTextDocument *doc, int paragraph, const QString &hash) const
{
    if (!doc || !doc->textDocument())
        return rangeOf(nullptr, -1, false);
    bool exact = false;
    const int block = Links::findParagraph(doc->textDocument(), paragraph, hash, &exact);
    return rangeOf(doc->textDocument(), block, exact);
}

QVariantMap LinkHelper::findHash(QQuickTextDocument *doc, const QString &hash) const
{
    if (!doc || !doc->textDocument())
        return rangeOf(nullptr, -1, false);
    return rangeOf(doc->textDocument(), Links::findHash(doc->textDocument(), hash), true);
}

void LinkHelper::copyLink(const QString &url, const QString &label) const
{
    auto *mime = new QMimeData;
    mime->setText(url);
    const QString text = label.trimmed().isEmpty() ? url : label.trimmed();
    mime->setHtml(u"<a href=\""_s + url.toHtmlEscaped() + u"\">"_s + text.toHtmlEscaped() + u"</a>"_s);
    QGuiApplication::clipboard()->setMimeData(mime);
}

QString LinkHelper::clipboardLink() const
{
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime || mime->hasHtml() || !mime->hasText())
        return {};
    const QString t = mime->text().trimmed();
    return Links::parse(t).value(u"valid"_s).toBool() ? t : QString();
}

int LinkHelper::linkMentions(const QString &path, const QString &title, const QString &url, const QString &objectId) const
{
    return PageDocument::linkMentionsIn(path, title, url, objectId);
}
