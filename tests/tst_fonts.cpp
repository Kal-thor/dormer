// SPDX-License-Identifier: GPL-3.0-or-later
// The ribbon's font boxes: the font and size in use (headings, mixed selections) and size stepping.
#include <QTest>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QQmlComponent>
#include <QQmlEngine>
#include "styledtext.h"
#include "textformatter.h"
#include "fontcatalog.h"
#include <QElapsedTimer>
#include <QFontDatabase>

using namespace Qt::StringLiterals;

class TestFonts : public QObject
{
    Q_OBJECT
    QQmlEngine engine;
    QObject *edit = nullptr;
    QQuickTextDocument *qdoc() { return edit->property("textDocument").value<QQuickTextDocument *>(); }
    QTextDocument *doc() { return qdoc()->textDocument(); }
    int posOf(const QString &s) { return int(doc()->toPlainText().indexOf(s)); }

private Q_SLOTS:
    void init()
    {
        delete edit;
        QQmlComponent c(&engine);
        c.setData("import QtQuick\nTextEdit { font.family: \"Noto Sans\"; font.pointSize: 10; textFormat: TextEdit.RichText }", QUrl());
        edit = c.create();
        QVERIFY2(edit, qPrintable(c.errorString()));
    }
    void cleanup() { delete edit; edit = nullptr; }

    void stateAtCaret()
    {
        TextFormatter tf;
        doc()->setMarkdown(QStringLiteral("# Big title\n\nbody text\n"));
        QVariantMap st = tf.fontState(qdoc(), posOf(u"body"_s) + 2, posOf(u"body"_s) + 2);
        QCOMPARE(st.value(u"family"_s).toString(), doc()->defaultFont().family());
        QCOMPARE(st.value(u"size"_s).toDouble(), 10.0);
        QCOMPARE(st.value(u"defaultSize"_s).toDouble(), 10.0);
        // a heading shows the size it's drawn at (Qt: level 1 = 2x)
        st = tf.fontState(qdoc(), 3, 3);
        QCOMPARE(st.value(u"size"_s).toDouble(), 20.0);
        QCOMPARE(st.value(u"defaultSize"_s).toDouble(), 20.0);
    }

    // OneNote ribbon extras: sub/superscript, line spacing, indent and Clear Formatting survive a save and reload
    void ribbonParagraphTools()
    {
        TextFormatter tf;
        StyledText::setMarkdown(doc(), u"H2O and x2\n\nsecond para\n\n- one\n- two\n- three"_s);
        tf.setCharProperty(qdoc(), 1, 2, u"valign"_s, u"sub"_s);
        const int x2 = posOf(u"x2"_s);
        tf.setCharProperty(qdoc(), x2 + 1, x2 + 2, u"valign"_s, u"super"_s);
        QCOMPARE(tf.charStateAt(qdoc(), 2).value(u"valign"_s).toString(), u"sub"_s);
        const int sec = posOf(u"second"_s);
        tf.setLineSpacing(qdoc(), sec, sec, 1.5);
        tf.changeIndent(qdoc(), sec, sec, 1);
        tf.changeIndent(qdoc(), sec, sec, 1);
        QCOMPARE(tf.indentAt(qdoc(), sec), 2);
        const int two = posOf(u"two"_s);
        tf.changeIndent(qdoc(), two, two, 1);
        QCOMPARE(tf.indentAt(qdoc(), two), 2);
        const QString md = StyledText::toMarkdown(doc());
        QVERIFY2(md.contains(u"vertical-align:sub"_s) && md.contains(u"vertical-align:super"_s), qPrintable(md));
        QVERIFY2(md.contains(u"<!--spacing:1.5--><!--indent:2-->"_s), qPrintable(md));
        QVERIFY2(md.contains(u"\n  * two"_s), qPrintable(md)); // nested, with the level-2 bullet
        QVERIFY2(!md.contains(u"    second"_s), qPrintable(md)); // not an indented code block
        // reload: everything comes back, and it writes the same again
        StyledText::setMarkdown(doc(), md);
        QCOMPARE(tf.charStateAt(qdoc(), 2).value(u"valign"_s).toString(), u"sub"_s);
        QCOMPARE(tf.lineSpacingAt(qdoc(), posOf(u"second"_s)), 1.5);
        QCOMPARE(tf.indentAt(qdoc(), posOf(u"second"_s)), 2);
        QCOMPARE(tf.indentAt(qdoc(), posOf(u"two"_s)), 2);
        QCOMPARE(StyledText::toMarkdown(doc()), md);
        // outdent back, then Clear Formatting
        tf.changeIndent(qdoc(), posOf(u"two"_s), posOf(u"two"_s), -1);
        QCOMPARE(tf.indentAt(qdoc(), posOf(u"two"_s)), 1);
        QVERIFY2(StyledText::toMarkdown(doc()).contains(u"- one\n- two\n- three"_s), qPrintable(StyledText::toMarkdown(doc())));
        tf.setCharProperty(qdoc(), 0, 3, u"bold"_s, true);
        tf.setCharProperty(qdoc(), 0, 3, u"color"_s, u"#d93b3b"_s);
        tf.clearFormatting(qdoc(), 0, 10);
        QVERIFY(!tf.charStateAt(qdoc(), 1).value(u"bold"_s).toBool());
        QCOMPARE(tf.charStateAt(qdoc(), 2).value(u"valign"_s).toString(), QString());
        QVERIFY2(StyledText::toMarkdown(doc()).startsWith(u"H2O and x"_s), qPrintable(StyledText::toMarkdown(doc())));
        // headings 4-6 (Styles menu)
        tf.setHeading(qdoc(), 0, 0, 5);
        QVERIFY2(StyledText::toMarkdown(doc()).startsWith(u"##### "_s), qPrintable(StyledText::toMarkdown(doc())));
    }

    void mixedSelection()
    {
        TextFormatter tf;
        doc()->setMarkdown(QStringLiteral("one two three\n"));
        tf.setCharProperty(qdoc(), 4, 7, u"family"_s, u"Serif Test"_s);
        tf.setCharProperty(qdoc(), 4, 7, u"size"_s, 14.0);
        QVariantMap st = tf.fontState(qdoc(), 4, 7);
        QCOMPARE(st.value(u"family"_s).toString(), u"Serif Test"_s);
        QCOMPARE(st.value(u"size"_s).toDouble(), 14.0);
        st = tf.fontState(qdoc(), 0, 7);
        QCOMPARE(st.value(u"family"_s).toString(), QString());
        QCOMPARE(st.value(u"size"_s).toDouble(), 0.0);
        QCOMPARE(st.value(u"firstSize"_s).toDouble(), 10.0);
        QCOMPARE(st.value(u"defaultSize"_s).toDouble(), 10.0);
    }

    void stepping()
    {
        TextFormatter tf;
        QCOMPARE(tf.stepFontSize(10, 1), 10.5);
        QCOMPARE(tf.stepFontSize(10.5, 1), 11.0);
        QCOMPARE(tf.stepFontSize(13, 1), 14.0);
        QCOMPARE(tf.stepFontSize(72, 1), 80.0);
        QCOMPARE(tf.stepFontSize(80, 1), 90.0);
        QCOMPARE(tf.stepFontSize(400, 1), 400.0);
        QCOMPARE(tf.stepFontSize(11, -1), 10.5);
        QCOMPARE(tf.stepFontSize(13, -1), 12.0);
        QCOMPARE(tf.stepFontSize(80, -1), 72.0);
        QCOMPARE(tf.stepFontSize(95, -1), 90.0);
        QCOMPARE(tf.stepFontSize(8, -1), 7.0);
        QCOMPARE(tf.stepFontSize(1, -1), 1.0);
        QCOMPARE(tf.fontSizes().size(), 17);
    }

    // the font list: script fonts that copy (or lack) Latin letters go to the second group
    void catalog()
    {
        FontCatalog cat;
        QElapsedTimer t;
        t.start();
        const QVariantList all = cat.fonts();
        const qint64 ms = t.elapsed();
        QVERIFY(!all.isEmpty());
        QHash<QString, QVariantMap> by;
        int other = 0;
        for (const QVariant &v : all) {
            const QVariantMap m = v.toMap();
            by[m.value(u"family"_s).toString()] = m;
            other += m.value(u"group"_s) == u"other"_s;
        }
        qInfo("%lld fonts, %d in the second group, %lld ms", qsizetype(all.size()), other, ms);
        if (qEnvironmentVariableIsSet("DORMER_FONT_DUMP"))
            for (const QVariant &v : all) {
                const QVariantMap m = v.toMap();
                qInfo("%s | %s | latin %d | %s", qPrintable(m.value(u"group"_s).toString()), qPrintable(m.value(u"family"_s).toString()),
                      m.value(u"ownLatin"_s).toBool(), qPrintable(m.value(u"sample"_s).toString()));
            }
        const QStringList fams = QFontDatabase::families();
        if (fams.contains(u"Noto Sans"_s)) {
            QCOMPARE(by[u"Noto Sans"_s].value(u"group"_s).toString(), u"main"_s);
            QVERIFY(by[u"Noto Sans"_s].value(u"ownLatin"_s).toBool());
        }
        if (fams.contains(u"Noto Sans Arabic"_s)) {
            QCOMPARE(by[u"Noto Sans Arabic"_s].value(u"group"_s).toString(), u"other"_s);
            QVERIFY(!by[u"Noto Sans Arabic"_s].value(u"sample"_s).toString().isEmpty());
        }
        if (fams.contains(u"DejaVu Serif"_s))
            QCOMPARE(by[u"DejaVu Serif"_s].value(u"group"_s).toString(), u"main"_s);
        QVERIFY(cat.fonts().size() == all.size()); // cached
    }

    void stepRunsSeparately()
    {
        TextFormatter tf;
        doc()->setMarkdown(QStringLiteral("small big\n"));
        tf.setCharProperty(qdoc(), 6, 9, u"size"_s, 20.0);
        tf.stepFontSizes(qdoc(), 0, 9, 1);
        QCOMPARE(tf.fontState(qdoc(), 0, 5).value(u"size"_s).toDouble(), 10.5);
        QCOMPARE(tf.fontState(qdoc(), 6, 9).value(u"size"_s).toDouble(), 22.0);
        // stepping back onto the default stores no size at all
        tf.stepFontSizes(qdoc(), 0, 5, -1);
        QCOMPARE(tf.charStateAt(qdoc(), 2).value(u"size"_s).toDouble(), 0.0);
        QVERIFY(StyledText::toMarkdown(doc()).startsWith(u"small<span"_s)); // "small" itself has no size tag
        // undo takes back one step
        doc()->undo();
        QCOMPARE(tf.fontState(qdoc(), 0, 5).value(u"size"_s).toDouble(), 10.5);
        doc()->undo();
        QCOMPARE(tf.fontState(qdoc(), 0, 5).value(u"size"_s).toDouble(), 10.0);
        QCOMPARE(tf.fontState(qdoc(), 6, 9).value(u"size"_s).toDouble(), 20.0);
    }
};

QTEST_MAIN(TestFonts)
#include "tst_fonts.moc"
