// SPDX-License-Identifier: GPL-3.0-or-later
// Spell checking, app-wide: one Sonnet speller (Hunspell/Aspell dictionaries on Linux and Windows) behind a small
// QML singleton. Built without Sonnet it reports itself unavailable and checks nothing.
// The underlines are drawn by FindHighlighter (one QSyntaxHighlighter per text box; a document can only have one).
#pragma once
#include <QObject>
#include <QSet>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <memory>

namespace Sonnet { class Speller; }
class QQmlEngine;
class QJSEngine;

class Spelling : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // on/off and language are app settings ([Spelling] in the app's config)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY changed)
    // [{code, name}] of the installed dictionaries
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
    // false when Dormer was built without Sonnet or no dictionary is installed
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
public:
    static Spelling *instance();
    static Spelling *create(QQmlEngine *, QJSEngine *);
    ~Spelling() override;

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    QString language() const;
    void setLanguage(const QString &code);
    QVariantList languages() const;
    bool available() const;
    int revision() const { return m_revision; }

    // false for anything not worth checking (numbers, ALL CAPS, single letters) or when off
    bool isMisspelled(const QString &word) const;
    Q_INVOKABLE QStringList suggest(const QString &word, int max = 6) const;
    // remembered in the personal dictionary (shared with other KDE apps)
    Q_INVOKABLE void addToDictionary(const QString &word);
    // ignored until Dormer quits
    Q_INVOKABLE void ignore(const QString &word);

Q_SIGNALS:
    // anything that changes which words are wrong: highlighters re-check
    void changed();

private:
    explicit Spelling(QObject *parent = nullptr);
    void bump();
    std::unique_ptr<Sonnet::Speller> m_speller;
    QSet<QString> m_ignored;
    bool m_enabled = true;
    int m_revision = 0;
};
