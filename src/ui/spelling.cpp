// SPDX-License-Identifier: GPL-3.0-or-later
#include "spelling.h"

#include <QCoreApplication>
#include <QLocale>
#include <QQmlEngine>
#include <QSettings>

#ifdef HAVE_SONNET
#include <Sonnet/Speller>
#else
// built without Sonnet (e.g. Android): m_speller stays empty, but unique_ptr still needs a complete type
namespace Sonnet { class Speller {}; }
#endif

using namespace Qt::StringLiterals;

Spelling *Spelling::instance()
{
    static Spelling *s = new Spelling(QCoreApplication::instance());
    return s;
}

Spelling *Spelling::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(instance(), QQmlEngine::CppOwnership);
    return instance();
}

Spelling::Spelling(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    m_enabled = s.value(u"Spelling/enabled"_s, true).toBool();
#ifdef HAVE_SONNET
    m_speller = std::make_unique<Sonnet::Speller>();
    const QString lang = s.value(u"Spelling/language"_s).toString();
    const auto dicts = m_speller->availableDictionaries();
    if (!lang.isEmpty() && dicts.values().contains(lang)) {
        m_speller->setLanguage(lang);
    } else if (!dicts.values().contains(m_speller->language())) {
        // Sonnet's default isn't installed: the system language, else any dictionary there is
        const QString sys = QLocale().name();
        if (dicts.values().contains(sys))
            m_speller->setLanguage(sys);
        else if (!dicts.isEmpty())
            m_speller->setLanguage(dicts.first());
    }
#endif
}

Spelling::~Spelling() = default;

void Spelling::bump()
{
    ++m_revision;
    Q_EMIT changed();
}

void Spelling::setEnabled(bool on)
{
    if (on == m_enabled)
        return;
    m_enabled = on;
    QSettings().setValue(u"Spelling/enabled"_s, on);
    bump();
}

QString Spelling::language() const
{
#ifdef HAVE_SONNET
    return m_speller ? m_speller->language() : QString();
#else
    return {};
#endif
}

void Spelling::setLanguage(const QString &code)
{
#ifdef HAVE_SONNET
    if (!m_speller || code == m_speller->language())
        return;
    m_speller->setLanguage(code);
    QSettings().setValue(u"Spelling/language"_s, code);
    bump();
#else
    Q_UNUSED(code)
#endif
}

QVariantList Spelling::languages() const
{
    QVariantList out;
#ifdef HAVE_SONNET
    if (!m_speller)
        return out;
    const auto dicts = m_speller->availableDictionaries(); // name -> code
    for (auto it = dicts.cbegin(); it != dicts.cend(); ++it)
        out << QVariantMap{{u"code"_s, it.value()}, {u"name"_s, it.key()}};
#endif
    return out;
}

bool Spelling::available() const
{
#ifdef HAVE_SONNET
    return m_speller && m_speller->isValid() && !m_speller->availableDictionaries().isEmpty();
#else
    return false;
#endif
}

bool Spelling::isMisspelled(const QString &word) const
{
#ifdef HAVE_SONNET
    if (!m_enabled || !m_speller || word.size() < 2 || m_ignored.contains(word))
        return false;
    bool upper = true;
    for (const QChar c : word) {
        if (c.isDigit() || c == u'_')
            return false;
        if (c.isLetter() && !c.isUpper())
            upper = false;
    }
    if (upper)
        return false; // ALL CAPS: acronyms
    return m_speller->isMisspelled(word);
#else
    Q_UNUSED(word)
    return false;
#endif
}

QStringList Spelling::suggest(const QString &word, int max) const
{
#ifdef HAVE_SONNET
    if (!m_speller)
        return {};
    return m_speller->suggest(word).mid(0, max);
#else
    Q_UNUSED(word)
    Q_UNUSED(max)
    return {};
#endif
}

void Spelling::addToDictionary(const QString &word)
{
#ifdef HAVE_SONNET
    if (!m_speller || word.isEmpty())
        return;
    m_speller->addToPersonal(word);
    bump();
#else
    Q_UNUSED(word)
#endif
}

void Spelling::ignore(const QString &word)
{
    if (word.isEmpty())
        return;
    m_ignored.insert(word);
    bump();
}
