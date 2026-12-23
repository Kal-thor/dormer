// SPDX-License-Identifier: GPL-3.0-or-later
// The font list of the font boxes, made readable the way Word does it: fonts that can't draw Latin letters of their own
// (Noto Sans Arabic, Noto Sans Thai… would only show their name in a fallback font, all looking the same), fonts named
// for another script (Source Han Sans JP, Noto Sans Sinhala) and symbol fonts go to a second group, each with a
// sample in its own script or symbols.
#pragma once
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class FontCatalog : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    explicit FontCatalog(QObject *parent = nullptr);
    ~FontCatalog() override;
    // Every installed family, sorted by name: {family, group ("main" | "other"), ownLatin (draws its own Latin
    // letters, so its name can be shown in it), sample (text in its own script or symbols; "" when not needed)}.
    // Worked out once: a few families at a time in the background shortly after start-up (about a second's work for
    // 600 fonts), or all at once if asked before that's done.
    Q_INVOKABLE QVariantList fonts();

private:
    struct Entry;
    void measureSome(int count);
    void finish();
    QStringList m_todo;
    QList<Entry> *m_entries = nullptr;
    QVariantList m_fonts;
};
