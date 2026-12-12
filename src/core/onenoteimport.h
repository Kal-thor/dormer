// SPDX-License-Identifier: GPL-3.0-or-later
// Runs the dormer-import converter (importer/, Rust + onenote_parser) on a OneNote notebook and moves the
// result into the library. The converter writes into <library>/.import-<random>/ first, so a failed or
// cancelled import never leaves half a notebook in the library.
#pragma once
#include <QObject>
#include <QPointer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QProcess;

class OneNoteImport : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // false when the converter isn't installed (or on platforms without processes, e.g. Android for now)
    Q_PROPERTY(bool available READ available CONSTANT)
public:
    explicit OneNoteImport(QObject *parent = nullptr);
    ~OneNoteImport() override;

    bool busy() const { return !m_proc.isNull(); }
    bool available() const;
    static QString converterPath();

    // input: .onetoc2 / .one / .onepkg file or a notebook folder (local path or file:// URL)
    Q_INVOKABLE bool start(const QString &input, const QString &libraryRoot);
    Q_INVOKABLE void cancel();

Q_SIGNALS:
    void busyChanged();
    // summary: notebook (final path), name, sections, pages, textBoxes, images, tables, strokes, attachments, warnings
    void finished(const QVariantMap &summary);
    void failed(const QString &error);

private:
    void cleanup();
    QPointer<QProcess> m_proc;
    QString m_staging;
    QString m_library;
};
