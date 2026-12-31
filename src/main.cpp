// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/iconprovider.h"
#include <QApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QQuickItem>
#include <QPointerEvent>
#include <QEventPoint>

#include <KAboutData>
#include <KLocalizedQmlContext>
#include <KLocalizedString>
#ifdef HAVE_KCOLORSCHEME
#include "ui/apptheme.h"
#endif
#ifdef HAVE_KSTYLEMANAGER
#include <KStyleManager>
#endif
#ifdef HAVE_KICONTHEME
#include <KIconTheme>
#endif

int main(int argc, char *argv[])
{
#ifdef HAVE_KICONTHEME
    // Outside Plasma (Windows): Breeze icons from the bundled KF6BreezeIcons library, recoloured for the scheme.
    KIconTheme::initTheme();
#endif
    QApplication app(argc, argv);
#ifdef HAVE_KSTYLEMANAGER
    // Outside Plasma: the Breeze widget style. qqc2-desktop-style draws controls through it; Qt's Windows 11
    // style drew native dark combo boxes that ignore the app's colours. A no-op under Plasma.
    KStyleManager::initStyle();
#endif
    // Dev/test runs use a separate settings profile, so the real session state is never touched:
    // DORMER_PROFILE=<name> gives "dormer-<name>"; DORMER_LIBRARY alone gives "dormer-dev".
    QString org = QStringLiteral("dormer");
    if (qEnvironmentVariableIsSet("DORMER_PROFILE"))
        org += u'-' + qEnvironmentVariable("DORMER_PROFILE");
    else if (qEnvironmentVariableIsSet("DORMER_LIBRARY"))
        org += QStringLiteral("-dev");
    QApplication::setOrganizationName(org);
    KLocalizedString::setApplicationDomain("dormer");

    KAboutData about(QStringLiteral("dormer"), i18n("Dormer"), QStringLiteral(DORMER_VERSION),
                     i18n("Free-form notebooks with sections, pages and ink"), KAboutLicense::GPL_V3,
                     i18n("© 2026 Dormer contributors"));
    about.setLicense(KAboutLicense::GPL_V3, KAboutLicense::OrLaterVersions);
    about.setHomepage(QStringLiteral("https://github.com/Kal-thor/dormer"));
    about.setBugAddress("https://github.com/Kal-thor/dormer/issues");
    about.setDesktopFileName(QStringLiteral(DORMER_APP_ID));
    KAboutData::setApplicationData(about);
    QGuiApplication::setDesktopFileName(QStringLiteral(DORMER_APP_ID));
    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral(DORMER_APP_ID),
                                                 QIcon(QStringLiteral(":/icons/" DORMER_APP_ID ".svg"))));

#if defined(Q_OS_ANDROID)
    // Qt for Android preselects its Material style, so the name isn't empty here: pick Breeze unless the user
    // forces a style. Icons: kirigami_package_breeze_icons bundles the ones the QML uses as the theme
    // "breeze-internal" under assets:/qml/org/kde/kirigami (there is no system icon theme on Android).
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE"))
        QQuickStyle::setStyle(QStringLiteral("org.kde.breeze"));
    QIcon::setThemeSearchPaths(QStringList{QStringLiteral("assets:/qml/org/kde/kirigami")} + QIcon::themeSearchPaths());
    QIcon::setThemeName(QStringLiteral("breeze-internal"));
    QIcon::setFallbackThemeName(QStringLiteral("breeze-internal"));
#else
    // KDE's style (qqc2-desktop-style) everywhere unless the user picks one with QT_QUICK_CONTROLS_STYLE. Not
    // "if QQuickStyle::name() is empty": it returns Qt's default when nothing was chosen (Fusion on Linux, the native
    // Windows style on Windows), so the check never passed outside Plasma. On Windows that meant native controls
    // with Windows' own colours (white combos and list rows, accent-green selection) under Breeze Dark.
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE"))
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    QQuickStyle::setFallbackStyle(QStringLiteral("Fusion"));
    QIcon::setFallbackThemeName(QStringLiteral("breeze"));
#endif
#ifdef HAVE_KCOLORSCHEME
    // Outside Plasma: Breeze or Breeze Dark matching the system setting, following changes (ui/apptheme.cpp).
    // After the Quick style is chosen, so its debug line reports the style in use.
    AppTheme::init();
#endif

    IconProvider icons;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("dormerIcons"), &icons);
    KLocalization::setupLocalizedContext(&engine);
    // Test hook: open every page once, then quit (tools/smoke-open-all.sh checks no file changed).
    engine.rootContext()->setContextProperty(QStringLiteral("smokeOpenAll"), qEnvironmentVariableIsSet("DORMER_SMOKE_OPEN_ALL"));
    engine.loadFromModule("Dormer", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    // Android's Back key: Kirigami's Back shortcuts take it (and do nothing with a single page), so it never
    // reached the QML. An application-wide filter claims it at the ShortcutOverride step, then asks the QML on
    // the key press: backRequested() returns true when it closed a layer or went up a level in the phone layout.
    // Otherwise, on Android, the window closes (what Back does at the top level of an app).
    struct BackKey : QObject {
        QObject *root = nullptr;
        bool eventFilter(QObject *, QEvent *e) override
        {
            const auto t = e->type();
            if (t != QEvent::ShortcutOverride && t != QEvent::KeyPress && t != QEvent::KeyRelease)
                return false;
            if (static_cast<QKeyEvent *>(e)->key() != Qt::Key_Back)
                return false;
            if (t == QEvent::ShortcutOverride) {
                e->accept(); // no shortcut gets it; it comes back as a key press
                return true;
            }
            if (t == QEvent::KeyRelease || static_cast<QKeyEvent *>(e)->isAutoRepeat())
                return true;
            QVariant handled;
            QMetaObject::invokeMethod(root, "backRequested", Q_RETURN_ARG(QVariant, handled));
#if defined(Q_OS_ANDROID)
            if (!handled.toBool())
                QMetaObject::invokeMethod(root, "close", Qt::QueuedConnection);
            return true;
#else
            return handled.toBool(); // a desktop keyboard's Back key never closes the window
#endif
        }
    };
    static BackKey backKey;
    backKey.root = engine.rootObjects().first();
    app.installEventFilter(&backKey);
    if (qEnvironmentVariableIsSet("DORMER_DEBUG_INPUT")) {
        // Dev aid: log where presses go (which item ends up grabbing them).
        struct Spy : QObject {
            bool eventFilter(QObject *o, QEvent *e) override
            {
                if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonRelease) {
                    auto *me = static_cast<QMouseEvent *>(e);
                    auto *w = qobject_cast<QQuickWindow *>(o);
                    QObject *grab = me->exclusiveGrabber(me->points().first());
                    qInfo() << "DBG input" << e->type() << me->position() << "grabber" << grab << "focus" << (w ? w->activeFocusItem() : nullptr);
                }
                return false;
            }
        };
        static Spy spy;
        for (QObject *root : engine.rootObjects())
            root->installEventFilter(&spy);
    }
    return app.exec();
}
