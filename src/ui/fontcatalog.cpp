// SPDX-License-Identifier: GPL-3.0-or-later
#include "fontcatalog.h"
#include <QFontDatabase>
#include <QRawFont>
#include <QTimer>

namespace {
bool latinLike(QFontDatabase::WritingSystem ws)
{
    return ws == QFontDatabase::Any || ws == QFontDatabase::Latin || ws == QFontDatabase::Greek
        || ws == QFontDatabase::Cyrillic || ws == QFontDatabase::Vietnamese || ws == QFontDatabase::Symbol
        || ws == QFontDatabase::Other;
}

bool supportsAll(const QRawFont &raw, const QString &s)
{
    for (const QChar c : s)
        if (!c.isSpace() && !raw.supportsCharacter(c))
            return false;
    return !s.isEmpty();
}

// the script a font is for: the one its name points at, else the first it covers past Latin
// `named`: the family's name says which script it's for ("Noto Sans Arabic", "Source Han Sans JP")
QFontDatabase::WritingSystem mainScript(const QString &family, const QList<QFontDatabase::WritingSystem> &scripts,
                                        const QRawFont &raw, bool *named)
{
    *named = false;
    static const QList<QPair<QString, QFontDatabase::WritingSystem>> hints{
        {QStringLiteral(" CJK SC"), QFontDatabase::SimplifiedChinese}, {QStringLiteral(" SC"), QFontDatabase::SimplifiedChinese},
        {QStringLiteral(" CN"), QFontDatabase::SimplifiedChinese}, {QStringLiteral(" TC"), QFontDatabase::TraditionalChinese},
        {QStringLiteral(" HK"), QFontDatabase::TraditionalChinese}, {QStringLiteral(" TW"), QFontDatabase::TraditionalChinese},
        {QStringLiteral(" JP"), QFontDatabase::Japanese}, {QStringLiteral(" KR"), QFontDatabase::Korean},
        {QStringLiteral("Kai"), QFontDatabase::TraditionalChinese}, {QStringLiteral("Sung"), QFontDatabase::TraditionalChinese}};
    QList<QFontDatabase::WritingSystem> order;
    for (const auto &[hint, ws] : hints)
        if (family.contains(hint)) // fontconfig's language list can miss these; the sample check below decides
            order << ws;
    for (QFontDatabase::WritingSystem ws : scripts) {
        const QString name = QFontDatabase::writingSystemName(ws);
        if (!latinLike(ws) && family.contains(name.section(QLatin1Char(' '), 0, 0), Qt::CaseInsensitive))
            order << ws;
    }
    const qsizetype namedCount = order.size();
    for (QFontDatabase::WritingSystem ws : scripts)
        if (!latinLike(ws))
            order << ws;
    for (qsizetype i = 0; i < order.size(); ++i) {
        if (supportsAll(raw, QFontDatabase::writingSystemSample(order[i]))) {
            *named = i < namedCount;
            return order[i];
        }
    }
    return QFontDatabase::Any;
}

// a few letters of the first script past Latin, Greek and Cyrillic the font has (for scripts Qt has no sample of:
// Bamum, Brahmi, Cherokee…)
QString scriptSample(const QRawFont &raw)
{
    QString out;
    QChar::Script script = QChar::Script_Unknown;
    int found = 0;
    for (char32_t c = 0x0530; c <= 0x2ffff && found < 4; ++c) {
        if (c == 0x1e00)
            c = 0x1f00; // Latin Extended Additional
        else if (c == 0x2000)
            c = 0x2c00; // punctuation, symbols, arrows, shapes
        else if (c == 0xd800)
            c = 0xf900; // surrogates and private use
        else if (c == 0xfe00)
            c = 0x10000;
        if (!QChar::isLetter(c) || !raw.supportsCharacter(c))
            continue;
        const QChar::Script s = QChar::script(c);
        if (s == QChar::Script_Common || s == QChar::Script_Inherited || s == QChar::Script_Latin
            || s == QChar::Script_Greek || s == QChar::Script_Cyrillic)
            continue;
        if (found > 0 && s != script)
            continue;
        script = s;
        out += QString::fromUcs4(&c, 1);
        ++found;
    }
    return out;
}

// a few of a symbol / icon font's own characters
QString symbolSample(const QRawFont &raw)
{
    const QList<QPair<char32_t, char32_t>> ranges{{0x1f600, 0x1f64f}, {0x2190, 0x27bf}, {0xe000, 0xf8ff}, {0x41, 0x5a}};
    QString best;
    for (const auto &[from, to] : ranges) {
        QStringList found;
        for (char32_t c = from; c <= to && found.size() < 5; ++c)
            if (raw.supportsCharacter(c))
                found << QString::fromUcs4(&c, 1);
        if (found.size() >= 3)
            return found.join(QLatin1Char(' '));
        if (best.isEmpty() && found.size() > 1)
            best = found.join(QLatin1Char(' '));
    }
    return best;
}

} // namespace

struct FontCatalog::Entry {
    QString family;
    bool ownLatin = false;
    bool named = false;   // made for another script, by its name
    QString sample;
    bool other = false;
};

FontCatalog::FontCatalog(QObject *parent)
    : QObject(parent)
{
    // fontconfig's generic names are other fonts under another name
    static const QStringList aliases{QStringLiteral("Sans Serif"), QStringLiteral("Serif"), QStringLiteral("Monospace"),
                                     QStringLiteral("Sans"), QStringLiteral("Mono")};
    for (const QString &family : QFontDatabase::families())
        if (!QFontDatabase::isPrivateFamily(family) && !aliases.contains(family))
            m_todo << family;
    m_entries = new QList<Entry>;
    // in small steps between frames once the window is up, so the list is ready before the first click
    auto *timer = new QTimer(this);
    timer->setInterval(0);
    connect(timer, &QTimer::timeout, this, [this, timer] {
        measureSome(12);
        if (m_todo.isEmpty()) {
            timer->stop();
            timer->deleteLater();
        }
    });
    QTimer::singleShot(2500, timer, qOverload<>(&QTimer::start));
}

FontCatalog::~FontCatalog()
{
    delete m_entries;
}

void FontCatalog::measureSome(int count)
{
    while (count-- > 0 && !m_todo.isEmpty()) {
        const QString family = m_todo.takeFirst();
        QFont f(family);
        f.setPixelSize(64);
        f.setStyleStrategy(QFont::NoFontMerging);
        const QRawFont raw = QRawFont::fromFont(f);
        Entry e;
        e.family = family;
        const QList<QFontDatabase::WritingSystem> scripts = QFontDatabase::writingSystems(family);
        if (raw.isValid()) {
            // a symbol font's letters are symbols (Standard Symbols PS draws Greek for "abc"): name it in the UI font
            const bool symbols = family.contains(QLatin1String("Symbol"), Qt::CaseInsensitive);
            e.ownLatin = !symbols && supportsAll(raw, QStringLiteral("AaGgRrxyz"));
            const QFontDatabase::WritingSystem ws = mainScript(family, scripts, raw, &e.named);
            e.sample = ws != QFontDatabase::Any ? QFontDatabase::writingSystemSample(ws) : QString();
            if (e.sample.isEmpty() && !symbols && (!e.ownLatin || e.named))
                e.sample = scriptSample(raw);
            if (symbols || (e.sample.isEmpty() && !e.ownLatin))
                e.sample = symbolSample(raw);
        }
        // made for another script by its name (Noto Sans Sinhala, Source Han Sans JP): with the other scripts, even
        // when it has Latin letters of its own (usually a copy of a main font's)
        e.other = !e.ownLatin || (e.named && !e.sample.isEmpty());
        *m_entries << e;
    }
    if (m_todo.isEmpty() && m_entries)
        finish();
}

void FontCatalog::finish()
{
    const QList<Entry> &entries = *m_entries;
    for (const Entry &e : std::as_const(entries)) {
        m_fonts << QVariantMap{{QStringLiteral("family"), e.family},
                               {QStringLiteral("group"), e.other ? QStringLiteral("other") : QStringLiteral("main")},
                               {QStringLiteral("ownLatin"), e.ownLatin},
                               {QStringLiteral("sample"), e.other ? e.sample : QString()}};
    }
    delete m_entries;
    m_entries = nullptr;
}

QVariantList FontCatalog::fonts()
{
    if (m_entries)
        measureSome(int(m_todo.size()) + 1);
    return m_fonts;
}
