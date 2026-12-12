// SPDX-License-Identifier: GPL-3.0-or-later
#include <QApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QMouseEvent>
#include <QQuickItem>
#include <QPointerEvent>
#include <QEventPoint>

#include <KAboutData>
#include <KLocalizedQmlContext>
#include <KLocalizedString>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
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

    if (QQuickStyle::name().isEmpty()) {
#if defined(Q_OS_ANDROID)
        QQuickStyle::setStyle(QStringLiteral("org.kde.breeze"));
#else
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
#endif
    }
    QIcon::setFallbackThemeName(QStringLiteral("breeze"));

    QQmlApplicationEngine engine;
    KLocalization::setupLocalizedContext(&engine);
    // Test hook: open every page once, then quit (tools/smoke-open-all.sh checks no file changed).
    engine.rootContext()->setContextProperty(QStringLiteral("smokeOpenAll"), qEnvironmentVariableIsSet("DORMER_SMOKE_OPEN_ALL"));
    engine.loadFromModule("Dormer", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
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
