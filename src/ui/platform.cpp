// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform.h"

#include <QGuiApplication>

#if defined(Q_OS_ANDROID)
#include <QJniObject>
#include <QtCore/private/qandroidextras_p.h>

namespace {
constexpr auto WriteStorage = "android.permission.WRITE_EXTERNAL_STORAGE";

QJniObject context()
{
    return QJniObject(QNativeInterface::QAndroidApplication::context().object());
}

int sdk()
{
    return QNativeInterface::QAndroidApplication::sdkVersion();
}
} // namespace
#endif

using namespace Qt::StringLiterals;

Platform::Platform(QObject *parent)
    : QObject(parent)
{
    m_lastAccess = hasStorageAccess();
    // Coming back from the system settings page: check again.
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive)
            return;
        const bool now = hasStorageAccess();
        if (now != m_lastAccess) {
            m_lastAccess = now;
            Q_EMIT storageAccessChanged();
        }
    });
}

bool Platform::isAndroid()
{
#if defined(Q_OS_ANDROID)
    return true;
#else
    return false;
#endif
}

bool Platform::hasStorageAccess() const
{
#if defined(Q_OS_ANDROID)
    if (sdk() >= 30)
        return QJniObject::callStaticMethod<jboolean>("android/os/Environment", "isExternalStorageManager", "()Z");
    const QJniObject perm = QJniObject::fromString(QLatin1String(WriteStorage));
    return context().callMethod<jint>("checkSelfPermission", "(Ljava/lang/String;)I", perm.object<jstring>()) == 0;
#else
    return true;
#endif
}

QString Platform::sharedLibraryPath() const
{
#if defined(Q_OS_ANDROID)
    const QJniObject type = QJniObject::getStaticObjectField("android/os/Environment", "DIRECTORY_DOCUMENTS", "Ljava/lang/String;");
    const QJniObject dir = QJniObject::callStaticObjectMethod("android/os/Environment", "getExternalStoragePublicDirectory",
                                                              "(Ljava/lang/String;)Ljava/io/File;", type.object<jstring>());
    if (!dir.isValid())
        return u"/storage/emulated/0/Documents/Dormer"_s;
    return dir.callObjectMethod("getAbsolutePath", "()Ljava/lang/String;").toString() + u"/Dormer"_s;
#else
    return {};
#endif
}

void Platform::requestStorageAccess()
{
#if defined(Q_OS_ANDROID)
    if (sdk() >= 30) {
        const QString package = context().callObjectMethod("getPackageName", "()Ljava/lang/String;").toString();
        QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V",
                          QJniObject::fromString(u"android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION"_s).object<jstring>());
        const QJniObject uri = QJniObject::callStaticObjectMethod("android/net/Uri", "parse", "(Ljava/lang/String;)Landroid/net/Uri;",
                                                                  QJniObject::fromString(u"package:"_s + package).object<jstring>());
        intent.callObjectMethod("setData", "(Landroid/net/Uri;)Landroid/content/Intent;", uri.object());
        intent.callObjectMethod("addFlags", "(I)Landroid/content/Intent;", jint(0x10000000)); // FLAG_ACTIVITY_NEW_TASK
        context().callMethod<void>("startActivity", "(Landroid/content/Intent;)V", intent.object());
        return;
    }
    QtAndroidPrivate::requestPermission(QLatin1String(WriteStorage)).then(this, [this](QtAndroidPrivate::PermissionResult) {
        m_lastAccess = hasStorageAccess();
        Q_EMIT storageAccessChanged();
    });
#endif
}
