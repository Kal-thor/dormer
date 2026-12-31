// SPDX-License-Identifier: GPL-3.0-or-later
#include "apptheme.h"

#include <QAbstractItemModel>
#include <QAccessibilityHints>
#include <QApplication>
#include <QEvent>
#include <QPalette>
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

void apply()
{
    auto *manager = KColorSchemeManager::instance();
    const bool highContrast = qGuiApp->styleHints()->accessibility()->contrastPreference() == Qt::ContrastPreference::HighContrast;
    const QString id = highContrast ? QString() : systemDark() ? QStringLiteral("BreezeDark") : QStringLiteral("BreezeLight");
    if (id == current && !current.isNull())
        return;
    const QModelIndex index = manager->indexForSchemeId(id);
    if (!index.isValid()) {
        if (debugTheme())
            qInfo("AppTheme: colour scheme %s not found", qPrintable(id));
        return;
    }
    current = id.isNull() ? QStringLiteral("") : id;
    manager->activateScheme(index);
    if (debugTheme())
        qInfo("AppTheme: scheme=%s qtScheme=%d path=%s window=%s style=%s",
              id.isEmpty() ? "system (high contrast)" : qPrintable(id), int(qGuiApp->styleHints()->colorScheme()),
              qPrintable(qApp->property("KDE_COLOR_SCHEME_PATH").toString()),
              qPrintable(qGuiApp->palette().color(QPalette::Window).name()),
              qApp->style() ? qPrintable(qApp->style()->name()) : "none");
}

// Windows sends a theme change when the light/dark setting changes; Qt's colorSchemeChanged may not fire for it
// (see systemDark), so this catches both. Deferred, so one switch causes one re-check.
class ThemeWatcher : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::ThemeChange && !pending) {
            pending = true;
            QTimer::singleShot(0, this, [this] {
                pending = false;
                apply();
            });
        }
        return false;
    }
    bool pending = false;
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
}
