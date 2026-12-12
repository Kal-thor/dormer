// SPDX-License-Identifier: GPL-3.0-or-later
// Display-only formatting of one text box (QSyntaxHighlighter formats never reach the saved Markdown):
//  - find: every occurrence of `term`
//  - spelling: misspelled words underlined in red (Spelling singleton), except the word being typed
//  - highlighted text drawn dark, so it reads on any theme
// One class because a QTextDocument can only have one QSyntaxHighlighter.
#pragma once
#include <QColor>
#include <QPointer>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>
#include <QtQml/qqmlregistration.h>

class FindHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickTextDocument *textDocument READ textDocument WRITE setTextDocument NOTIFY textDocumentChanged)
    Q_PROPERTY(QString term READ term WRITE setTerm NOTIFY termChanged)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY colorChanged)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY matchesChanged)
    // spelling: on for editable boxes; the word at the caret isn't marked while `typing`
    Q_PROPERTY(bool spellCheck READ spellCheck WRITE setSpellCheck NOTIFY spellCheckChanged)
    Q_PROPERTY(int cursorPosition READ cursorPosition WRITE setCursorPosition NOTIFY cursorPositionChanged)
    Q_PROPERTY(bool typing READ typing WRITE setTyping NOTIFY typingChanged)
public:
    explicit FindHighlighter(QObject *parent = nullptr);
    ~FindHighlighter() override;
    QQuickTextDocument *textDocument() const { return m_quickDoc; }
    void setTextDocument(QQuickTextDocument *doc);
    QString term() const { return m_term; }
    void setTerm(const QString &term);
    int matchCount() const;
    // [start, end] character positions of each match, for "next match" navigation
    Q_INVOKABLE QVariantList matches() const;
    // the misspelled word at a text position: {word, start, end}, or {} if the word there is fine
    Q_INVOKABLE QVariantMap misspelledAt(int pos) const;

    bool spellCheck() const { return m_spellCheck; }
    void setSpellCheck(bool on);
    int cursorPosition() const { return m_cursor; }
    void setCursorPosition(int pos);
    bool typing() const { return m_typing; }
    void setTyping(bool on);

Q_SIGNALS:
    void textDocumentChanged();
    void termChanged();
    void colorChanged();
    void matchesChanged();
    void spellCheckChanged();
    void cursorPositionChanged();
    void typingChanged();

protected:
    void highlightBlock(const QString &text) override;

private:
    QStringList words() const;
    QPointer<QQuickTextDocument> m_quickDoc;
    QString m_term;
    bool m_spellCheck = false;
    bool m_typing = false;
    int m_cursor = -1;
    void rehighlightAt(int pos);
    QColor m_color = QColor(255, 214, 0, 150);
};
