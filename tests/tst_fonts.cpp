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
