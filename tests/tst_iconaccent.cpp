// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/ui/iconprovider.h"
#include <QtTest>
#include <QIcon>

class IconAccentTest : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void desktopControl()
    {
        // Desktop controls resolve URLs to local paths before passing them to QIcon.
        IconProvider provider;
        const QUrl url = provider.url(QStringLiteral("6c8399/chisel/dark/search.svg"));
        const auto path = url.scheme() == QStringLiteral("qrc") ? u':' + url.path() : url.toLocalFile();
        QVERIFY(!QIcon(path).pixmap(22, 22).isNull());
    }
    void recolor()
    {
        IconProvider provider;
        for (const QString &family : {QStringLiteral("chisel"), QStringLiteral("block"), QStringLiteral("onenote"), QStringLiteral("ink")}) {
            for (const QString &mode : {QStringLiteral("light"), QStringLiteral("dark")}) {
                const auto path = u'/' + family + u'/' + mode + QStringLiteral("/search.svg");
                const auto render = [&](const QString &rgb) {
                    return QIcon(provider.url(rgb + path).toLocalFile()).pixmap(48, 48).toImage();
                };
                const auto a = render(QStringLiteral("ff0000"));
                const auto b = render(QStringLiteral("0000ff"));
                QCOMPARE(a.size(), QSize(48, 48));
                QCOMPARE(a == b, family == QStringLiteral("ink") || family == QStringLiteral("onenote"));
                int unchanged = 0;
                for (int x = 0; x < a.width(); ++x) {
                    for (int y = 0; y < a.height(); ++y) {
                        const auto pixel = a.pixelColor(x, y);
                        QCOMPARE(pixel.alpha(), b.pixelColor(x, y).alpha());
                        if (pixel.alpha() && pixel == b.pixelColor(x, y))
                            ++unchanged;
                    }
                }
                QVERIFY(unchanged > 0);
            }
        }
    }
};
QTEST_MAIN(IconAccentTest)
#include "tst_iconaccent.moc"
