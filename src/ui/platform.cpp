// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QTemporaryFile>
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
#include <QProcess>
#define DORMER_HAVE_PROCESS 1
#endif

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

bool Platform::screenClipAvailable() const
{
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    return !QStandardPaths::findExecutable(u"spectacle"_s).isEmpty();
#else
    return false;
#endif
}

void Platform::screenClip()
{
#ifndef DORMER_HAVE_PROCESS
    Q_EMIT screenClipFailed();
#else
    if (!screenClipAvailable()) {
        Q_EMIT screenClipFailed();
        return;
    }
    const QString file = QDir::temp().filePath(u"dormer-clip-%1.png"_s.arg(QDateTime::currentMSecsSinceEpoch()));
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, file](int, QProcess::ExitStatus) {
        p->deleteLater();
        if (QFileInfo(file).size() > 0)
            Q_EMIT screenClipped(file);
        else
            Q_EMIT screenClipFailed();
    });
    // -r region, -b background (no Spectacle window), -n no notification, -o the file
    p->start(u"spectacle"_s, {u"-r"_s, u"-b"_s, u"-n"_s, u"-o"_s, file});
#endif
}

bool Platform::setKeepAbove(const QString &caption, bool on)
{
#ifdef DORMER_HAVE_PROCESS
    if (QGuiApplication::platformName() != u"wayland"_s)
        return false;
    const QString qdbus = !QStandardPaths::findExecutable(u"qdbus6"_s).isEmpty() ? u"qdbus6"_s : u"qdbus"_s;
    if (QStandardPaths::findExecutable(qdbus).isEmpty())
        return false;
    QTemporaryFile script(QDir::temp().filePath(u"dormer-keepabove-XXXXXX.js"_s));
    script.setAutoRemove(false);
    if (!script.open())
        return false;
    QString cap = caption;
    cap.replace(u'\\', u"\\\\"_s).replace(u'"', u"\\\""_s);
    script.write(uR"(for (const w of workspace.windowList()) {
    if (w.resourceClass == "dormer" || w.resourceClass == "io.github.kal_thor.dormer" || w.caption == "%1")
        w.keepAbove = %2;
})"_s.arg(cap, on ? u"true"_s : u"false"_s).toUtf8());
    script.close();
    const QString name = u"dormer-keepabove"_s;
    QProcess::execute(qdbus, {u"org.kde.KWin"_s, u"/Scripting"_s, u"org.kde.kwin.Scripting.unloadScript"_s, name});
    QProcess load;
    load.start(qdbus, {u"org.kde.KWin"_s, u"/Scripting"_s, u"org.kde.kwin.Scripting.loadScript"_s, script.fileName(), name});
    load.waitForFinished(3000);
    const QString id = QString::fromUtf8(load.readAllStandardOutput()).trimmed();
    bool ok = false;
    id.toInt(&ok);
    if (ok) {
        QProcess::execute(qdbus, {u"org.kde.KWin"_s, u"/Scripting/Script"_s + id, u"org.kde.kwin.Script.run"_s});
        QProcess::execute(qdbus, {u"org.kde.KWin"_s, u"/Scripting"_s, u"org.kde.kwin.Scripting.unloadScript"_s, name});
    }
    QFile::remove(script.fileName());
    return ok;
#else
    Q_UNUSED(caption)
    Q_UNUSED(on)
    return false;
#endif
}
