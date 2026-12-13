// SPDX-License-Identifier: GPL-3.0-or-later
// Markdown round trips through QTextDocument, the way text boxes load and save.
#include <QTest>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextBlock>
#include "styledtext.h"
#include "templates.h"
#include <QTextCursor>
#include <QTextDocument>

using namespace Qt::StringLiterals;

static QString roundTrip(const QString &md)
{
    QTextDocument d;
    d.setMarkdown(md, QTextDocument::MarkdownDialectGitHub);
    QString out = d.toMarkdown(QTextDocument::MarkdownDialectGitHub);
    while (out.endsWith(u'\n'))
        out.chop(1);
    return out;
}

// What a user typed as plain characters must come back as the same plain characters.
static QString typedThenReloaded(const QString &typed)
{
    QTextDocument d;
    QTextCursor(&d).insertText(typed);
    const QString md = d.toMarkdown(QTextDocument::MarkdownDialectGitHub);
    QTextDocument again;
    again.setMarkdown(md, QTextDocument::MarkdownDialectGitHub);
    return again.toPlainText();
}

class TestMarkdown : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // Built-in templates: every heading stays a heading (not swallowed by a list), every list item survives,
    // and a save after loading gives the same document again.
    void builtinTemplates()
    {
        for (const QVariant &v : Templates::builtinList()) {
            const QString id = v.toMap().value(u"id"_s).toString();
            const QJsonObject page = Templates::instantiate(Templates::builtin(id), Templates::Context());
            for (const QJsonValue &o : page.value(u"objects"_s).toArray()) {
                const QString md = o.toObject().value(u"md"_s).toString();
                if (md.isEmpty())
                    continue;
                QTextDocument doc;
                doc.setMarkdown(md);
                int headings = 0, items = 0;
                for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
                    if (b.blockFormat().headingLevel() > 0) {
                        ++headings;
                        QVERIFY2(!b.textList(), qPrintable(id + u": heading inside a list: "_s + b.text()));
                    }
                    if (b.textList())
                        ++items;
                }
                QCOMPARE(headings, int(md.count(u"\n## "_s) + (md.startsWith(u"## "_s) ? 1 : 0)));
                QCOMPARE(items, int(md.count(u"- [ ] "_s) + md.count(u"\n1. "_s) + md.count(u"\n2. "_s)));
                QTextDocument again;
                again.setMarkdown(doc.toMarkdown());
                QCOMPARE(again.toMarkdown(), doc.toMarkdown());
            }
        }
        // typing into an empty item drops its no-break space placeholder; the empty ones keep theirs
        QTextDocument doc;
        doc.setMarkdown(u"## Focus\n\n- [ ] \u00a0\n- [ ] \u00a0\n\n\u00a0\n\n1. \u00a0"_s);
        QTextCursor c(doc.findBlockByNumber(1));
        c.movePosition(QTextCursor::EndOfBlock);
        c.insertText(u"Ship it"_s);
        QTextCursor p(doc.findBlockByNumber(3));
        p.movePosition(QTextCursor::EndOfBlock);
        p.insertText(u"A note"_s);
        QTextCursor n(doc.findBlockByNumber(4));
        n.movePosition(QTextCursor::EndOfBlock);
        n.insertText(u"First"_s);
        const QString md = StyledText::toMarkdown(&doc);
        QVERIFY2(md.contains(u"- [ ] Ship it\n- [ ] \u00a0\n"_s), qPrintable(md));
        QVERIFY2(md.contains(u"\n\nA note\n"_s), qPrintable(md));
        QVERIFY2(md.contains(u"First"_s) && !md.contains(u"\u00a0First"_s), qPrintable(md));
    }

    // DORMER_CHECK_LIBRARY=<folder>: every text box there loads and saves the same with styling support as without
    void styledTextOnLibrary()
    {
        const QString root = qEnvironmentVariable("DORMER_CHECK_LIBRARY");
        if (root.isEmpty())
            QSKIP("set DORMER_CHECK_LIBRARY to check a real library");
        int boxes = 0;
        QDirIterator it(root, {u"*.page.json"_s}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QFile f(it.next());
            QVERIFY(f.open(QIODevice::ReadOnly));
            for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).object().value(u"objects"_s).toArray()) {
                const QString md = v.toObject().value(u"md"_s).toString();
                if (v.toObject().value(u"type"_s).toString() != u"text"_s || md.isEmpty())
                    continue;
                QTextDocument plain, styled;
                plain.setMarkdown(md, QTextDocument::MarkdownDialectGitHub);
                QString a = plain.toMarkdown(QTextDocument::MarkdownDialectGitHub);
                while (a.endsWith(u'\n'))
                    a.chop(1);
                StyledText::setMarkdown(&styled, md);
                const QString b = StyledText::toMarkdown(&styled);
                if (a != b)
                    qWarning().noquote() << f.fileName() << "\n--- Qt:\n" << a << "\n--- styled:\n" << b;
                QCOMPARE(b, a);
                ++boxes;
            }
        }
        qInfo() << boxes << "text boxes checked";
    }
    void styledText()
    {
        auto round = [](const QString &md) {
            QTextDocument d;
            StyledText::setMarkdown(&d, md);
            return StyledText::toMarkdown(&d);
        };
        // plain Markdown is untouched
        for (const QString &md : {u"**Hello** world"_s, u"# Trip\n\n- [ ] ⭐ renew [passport](https://x.org)\n- `code` here"_s,
                                  u"| a | b |\n|---|---|\n| 1 | 2 |"_s})
            QCOMPARE(round(md), round(round(md)));
        QCOMPARE(round(u"**Hello** world"_s), u"**Hello** world"_s);

        const QString styled = u"Plain <span style=\"color:#d93b3b\">red</span> and <u>under</u> and "
                               "<mark style=\"background-color:#ffe14d\">marked</mark> and "
                               "<span style=\"color:#2e6fd8; font-family:'Noto Serif'; font-size:14pt\">fancy</span>"_s;
        QCOMPARE(round(styled), styled);
        // the formats are real (what the editor shows)
        QTextDocument d;
        StyledText::setMarkdown(&d, styled);
        QCOMPARE(d.toPlainText(), u"Plain red and under and marked and fancy"_s);
        QTextCursor c(&d);
        c.setPosition(8);
        QCOMPARE(c.charFormat().foreground().color(), QColor(u"#d93b3b"_s));
        QCOMPARE(StyledText::styleOf(c.charFormat()).value(u"color"_s).toString(), u"#d93b3b"_s);
        c.setPosition(d.toPlainText().indexOf(u"fancy"_s) + 2);
        QCOMPARE(c.charFormat().fontPointSize(), 14.0);
        QCOMPARE(c.charFormat().fontFamilies().toStringList().value(0), u"Noto Serif"_s);

        // nested with bold, inside lists and headings; alignment
        const QString mixed = u"## Big <span style=\"color:#2e9e5b\">green</span> title<!--align:center-->\n\n"
                              "- **bold <mark style=\"background-color:#7cc8ff\">blue mark</mark>** end\n"
                              "- right side<!--align:right-->"_s;
        QCOMPARE(round(mixed), mixed);
        StyledText::setMarkdown(&d, mixed);
        QCOMPARE(StyledText::alignmentAt(&d, 2), u"center"_s);
        QCOMPARE(d.begin().blockFormat().headingLevel(), 2);
        QCOMPARE(StyledText::alignmentAt(&d, d.toPlainText().indexOf(u"right side"_s)), u"right"_s);
        QCOMPARE(StyledText::alignmentAt(&d, d.toPlainText().indexOf(u"bold"_s)), u"left"_s);

        // setStyle: set, combine, clear; links keep being links
        StyledText::setMarkdown(&d, u"one two [three](https://x.org) four"_s);
        StyledText::setStyle(&d, 0, 13, u"highlight"_s, u"#ffe14d"_s);
        StyledText::setStyle(&d, 4, 7, u"underline"_s, true);
        const QString hl = u"<mark style=\"background-color:#ffe14d\">one </mark><span style=\"background-color:#ffe14d; "
                           "text-decoration:underline\">two</span><mark style=\"background-color:#ffe14d\"> [three](https://x.org)</mark> four"_s;
        QCOMPARE(StyledText::toMarkdown(&d), hl);
        QCOMPARE(round(hl), hl);
        c.setPosition(10);
        QVERIFY(c.charFormat().isAnchor());
        StyledText::setStyle(&d, 0, 40, u"highlight"_s, QString());
        StyledText::setStyle(&d, 0, 40, u"underline"_s, false);
        QCOMPARE(StyledText::toMarkdown(&d), u"one two [three](https://x.org) four"_s);
        QCOMPARE(StyledText::stripTags(mixed), u"## Big green title\n\n- **bold blue mark** end\n- right side"_s);
        // hand-written variants
        StyledText::setMarkdown(&d, u"<mark>yellow</mark> <span style=\"color: red;font-size:9pt\">x</span> <span style=\"bogus\">y</span>"_s);
        QCOMPARE(StyledText::toMarkdown(&d), u"<mark style=\"background-color:#ffe14d\">yellow</mark> <span style=\"color:#ff0000; font-size:9pt\">x</span> y"_s);
    }

    void stable_data()
    {
        QTest::addColumn<QString>("md");
        QTest::newRow("heading") << u"# Weekly plan"_s;
        QTest::newRow("bold-italic") << u"Normal **bold** and *ital*"_s;
        QTest::newRow("tasks") << u"- [ ] buy milk\n- [x] call bob"_s;
        QTest::newRow("link") << u"see [Dormer](https://example.org/dormer)"_s;
        QTest::newRow("numbers") << u"1. one\n2. two"_s;
    }
    void stable()
    {
        QFETCH(QString, md);
        const QString once = roundTrip(md);
        QCOMPARE(roundTrip(once), once); // idempotent after the first save
        QTextDocument a, b;
        a.setMarkdown(md);
        b.setMarkdown(once);
        QCOMPARE(b.toPlainText(), a.toPlainText());
    }

    void literalCharacters_data()
    {
        QTest::addColumn<QString>("typed");
        QTest::newRow("stars") << u"2 * 3 * 4"_s;
        QTest::newRow("emphasis-like") << u"*not italic*"_s;
        QTest::newRow("hash") << u"#tag at line start"_s;
        QTest::newRow("underscores") << u"snake_case_name"_s;
        QTest::newRow("brackets") << u"[not a link](nope)"_s;
        QTest::newRow("backslash") << u"C:\\path\\file"_s;
        QTest::newRow("dash-list") << u"- not a list"_s;
        QTest::newRow("number-list") << u"1. not a list"_s;
    }
    void literalCharacters()
    {
        QFETCH(QString, typed);
        QCOMPARE(typedThenReloaded(typed), typed);
    }
};

QTEST_MAIN(TestMarkdown)
#include "tst_markdown.moc"
