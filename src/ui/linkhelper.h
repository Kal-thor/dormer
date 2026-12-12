// SPDX-License-Identifier: GPL-3.0-or-later
// QML side of Links (core/links.h): building, parsing and resolving dormer:// links, and putting them on the clipboard.
#pragma once
#include <QObject>
#include <QQuickTextDocument>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class LinkHelper : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;
    Q_INVOKABLE QString itemUrl(const QString &kind, const QString &id) const;
    Q_INVOKABLE QString paragraphUrl(const QString &pageId, const QString &objectId, int paragraph, const QString &hash) const;
    Q_INVOKABLE QVariantMap parse(const QString &url) const;
    Q_INVOKABLE bool isInternal(const QString &url) const;
    // The paragraph at text position pos: {paragraph, hash, text}
    Q_INVOKABLE QVariantMap anchorAt(QQuickTextDocument *doc, int pos) const;
    // Where a linked paragraph is now: {start, end, exact}; start = -1 if it can't be found.
    Q_INVOKABLE QVariantMap findParagraph(QQuickTextDocument *doc, int paragraph, const QString &hash) const;
    Q_INVOKABLE QVariantMap findHash(QQuickTextDocument *doc, const QString &hash) const;
    // Puts a link on the clipboard: the address as plain text (other apps), and a named link as HTML, so pasting it
    // into a Dormer box (or a word processor) gives "label" linked to url.
    Q_INVOKABLE void copyLink(const QString &url, const QString &label) const;
    // A dormer:// address that's on the clipboard as plain text only (copied from somewhere else), or "".
    Q_INVOKABLE QString clipboardLink() const;
    // Unlinked mentions → links: rewrites every unlinked mention of `title` on the page file at `path` (or only in
    // box `objectId` if given) as a link to url, through PageDocument so it's saved and kept in history like an edit.
    // Returns how many were linked. Never use it on the page that's open in the editor.
    Q_INVOKABLE int linkMentions(const QString &path, const QString &title, const QString &url, const QString &objectId = QString()) const;
};
