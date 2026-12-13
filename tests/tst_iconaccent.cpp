// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/ui/iconprovider.h"
#include <QtTest>

class IconAccentTest : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void recolor()
    {
        IconProvider provider;
        for (const QString &family : {QStringLiteral("chisel"), QStringLiteral("block"), QStringLiteral("ink")}) {
            for (const QString &mode : {QStringLiteral("light"), QStringLiteral("dark")}) {
                const auto path = u'/' + family + u'/' + mode + QStringLiteral("/search.svg");
                const auto a = provider.requestImage(QStringLiteral("ff0000") + path, nullptr, QSize(48, 48));
                const auto b = provider.requestImage(QStringLiteral("0000ff") + path, nullptr, QSize(48, 48));
                QCOMPARE(a.size(), QSize(48, 48));
                QCOMPARE(a == b, family == QStringLiteral("ink"));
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
QTEST_GUILESS_MAIN(IconAccentTest)
#include "tst_iconaccent.moc"
