// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <QString>

namespace Ulid {
// 26-char Crockford base32 ULID: 48-bit ms timestamp + 80 random bits.
QString generate();
// Short, filename-friendly tail (random part) used as a filename suffix.
QString shortTail(const QString &ulid);
}
