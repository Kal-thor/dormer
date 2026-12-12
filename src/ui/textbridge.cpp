// SPDX-License-Identifier: GPL-3.0-or-later
#include "textbridge.h"
#include "styledtext.h"
#include <QTextDocument>

// Markdown plus the styling tags of core/styledtext.h
void TextBridge::setMarkdown(QQuickTextDocument *document, const QString &markdown)
{
    if (!document || !document->textDocument())
        return;
    StyledText::setMarkdown(document->textDocument(), markdown);
}

QString TextBridge::markdown(QQuickTextDocument *document) const
{
    if (!document || !document->textDocument())
        return {};
    return StyledText::toMarkdown(document->textDocument());
}
