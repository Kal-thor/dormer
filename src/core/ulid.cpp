// SPDX-License-Identifier: GPL-3.0-or-later
#include "ulid.h"
#include <QDateTime>
#include <QRandomGenerator>

static const char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

QString Ulid::generate()
{
    QString out(26, QLatin1Char('0'));
    quint64 ts = quint64(QDateTime::currentMSecsSinceEpoch());
    for (int i = 9; i >= 0; --i) {
        out[i] = QLatin1Char(kAlphabet[ts & 31]);
        ts >>= 5;
    }
    auto *rng = QRandomGenerator::system();
    for (int i = 10; i < 26; ++i)
        out[i] = QLatin1Char(kAlphabet[rng->bounded(32)]);
    return out;
}

QString Ulid::shortTail(const QString &ulid)
{
    return ulid.right(8).toLower();
}
