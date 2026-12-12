// SPDX-License-Identifier: GPL-3.0-or-later
// Moves Markdown in and out of a QML TextEdit's QTextDocument.
#pragma once
#include <QObject>
#include <QQuickTextDocument>
#include <QtQml/qqmlregistration.h>

class TextBridge : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;
    Q_INVOKABLE void setMarkdown(QQuickTextDocument *document, const QString &markdown);
    Q_INVOKABLE QString markdown(QQuickTextDocument *document) const;
};
