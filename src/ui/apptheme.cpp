// SPDX-License-Identifier: GPL-3.0-or-later
#include "apptheme.h"

#include <QAbstractItemModel>
#include <QAccessibilityHints>
#include <QApplication>
#include <QEvent>
#include <QPalette>
#include <QQuickStyle>
#include <QSettings>
#include <QStyle>
#include <QStyleHints>
#include <QTimer>

#include <KColorSchemeManager>

namespace
{
bool debugTheme()
{
    static const bool on = qEnvironmentVariableIntValue("DORMER_DEBUG_THEME") > 0;
    return on;
}

bool onPlasma()
{
    return qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(QLatin1String("KDE"), Qt::CaseInsensitive);
}

// The system's setting. On Windows it's read from the registry value Windows Settings writes, rather than
// QStyleHints::colorScheme(): with a non-native widget style Qt may not report the dark setting, and then
// KColorSchemeManager's own automatic choice stayed on light colour sets under Windows' dark palette.
bool systemDark()
{
#ifdef Q_OS_WIN
    const QSettings personalize(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
                                QSettings::NativeFormat);
    const QVariant apps = personalize.value(QStringLiteral("AppsUseLightTheme"));
    if (apps.isValid())
        return apps.toInt() == 0;
#endif
    return qGuiApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark;
}

QString current; // id of the scheme applied last ("" = system colours, for high contrast)
QPalette ours; // the application palette that scheme produced
int reapplied = 0; // times the palette was found replaced and put back (bounded, in case two parties fight over it)

void log(const char *what)
{
    if (!debugTheme())
        return;
    const QPalette pal = qGuiApp->palette();
    qInfo("AppTheme: %s scheme=%s qtScheme=%d path=%s window=%s base=%s button=%s highlight=%s style=%s quickStyle=%s", what,
          current.isEmpty() ? "system" : qPrintable(current), int(qGuiApp->styleHints()->colorScheme()),
          qPrintable(qApp->property("KDE_COLOR_SCHEME_PATH").toString()), qPrintable(pal.color(QPalette::Window).name()),
          qPrintable(pal.color(QPalette::Base).name()), qPrintable(pal.color(QPalette::Button).name()),
          qPrintable(pal.color(QPalette::Highlight).name()), qApp->style() ? qPrintable(qApp->style()->name()) : "none", qPrintable(QQuickStyle::name()));
}

bool samePalette(const QPalette &a, const QPalette &b)
{
    for (auto role : {QPalette::Window, QPalette::Base, QPalette::Button, QPalette::Highlight, QPalette::WindowText})
        if (a.color(QPalette::Active, role) != b.color(QPalette::Active, role))
            return false;
    return true;
}

void apply(bool force = false)
{
    auto *manager = KColorSchemeManager::instance();
    const bool highContrast = qGuiApp->styleHints()->accessibility()->contrastPreference() == Qt::ContrastPreference::HighContrast;
    const QString id = highContrast ? QString() : systemDark() ? QStringLiteral("BreezeDark") : QStringLiteral("BreezeLight");
    if (id == current && !current.isNull() && !force)
        return;
    const QModelIndex index = manager->indexForSchemeId(id);
    if (!index.isValid()) {
        if (debugTheme())
            qInfo("AppTheme: colour scheme %s not found", qPrintable(id));
        return;
    }
    current = id.isNull() ? QStringLiteral("") : id;
    manager->activateScheme(index);
    ours = qGuiApp->palette();
    log(force ? "re-applied" : "applied");
}

// Windows sends a theme change when the light/dark setting changes; Qt's colorSchemeChanged may not fire for it
// (see systemDark), so this catches both. Deferred, so one switch causes one re-check.
// Windows sends a theme change when the light/dark setting changes; Qt's colorSchemeChanged may not fire for it
// (see systemDark), so this catches both. Qt's Windows platform can also replace the application palette after
// startup (with its own light palette when the widget style isn't a native one), which left style-drawn controls
// (combos, list rows, the accent) in Windows' colours under Breeze Dark: such a replacement is put back.
// Deferred, so a burst of events causes one re-check.
class ThemeWatcher : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != qApp)
            return false;
        if (event->type() == QEvent::ThemeChange)
            schedule(false);
        else if (event->type() == QEvent::ApplicationPaletteChange && !current.isEmpty() && !samePalette(qGuiApp->palette(), ours))
            schedule(true);
        return false;
    }
    void schedule(bool paletteReplaced)
    {
        replaced = replaced || paletteReplaced;
        if (pending)
            return;
        pending = true;
        QTimer::singleShot(0, this, [this] {
            pending = false;
            const bool wasReplaced = replaced;
            replaced = false;
            if (wasReplaced && !samePalette(qGuiApp->palette(), ours) && reapplied < 10) {
                ++reapplied;
                log("palette replaced by someone else:");
                apply(true);
            } else {
                apply();
            }
        });
    }
    bool pending = false;
    bool replaced = false;
};
}

void AppTheme::init()
{
    if (onPlasma()) {
        KColorSchemeManager::instance(); // a no-op there; keeps the scheme the platform theme provides
        return;
    }
    KColorSchemeManager::instance()->setAutosaveChanges(false); // follow the system, never pin a choice
    apply();
    QObject::connect(qGuiApp->styleHints(), &QStyleHints::colorSchemeChanged, qGuiApp, [] { apply(); });
    QObject::connect(qGuiApp->styleHints()->accessibility(), &QAccessibilityHints::contrastPreferenceChanged, qGuiApp, [] { apply(); });
    qApp->installEventFilter(new ThemeWatcher(qApp));
    // and once more when the event loop runs (the first window is up by then): the log shows what stuck
    QTimer::singleShot(3000, qApp, [] { log("after startup:"); });
}
