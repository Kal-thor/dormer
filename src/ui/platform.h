// SPDX-License-Identifier: GPL-3.0-or-later
// Platform bits the QML needs for file sync. On Android, Syncthing (and any other app) can only see a library in
// shared storage, such as Documents/Dormer, and Dormer needs "All files access" to read and write there with plain
// file paths. On desktop everything here is trivial: the library can live anywhere.
#pragma once
#include <QObject>
#include <QtQml/qqmlregistration.h>

class Platform : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool android READ isAndroid CONSTANT)
    // Can Dormer use folders in shared storage? (always true on desktop)
    Q_PROPERTY(bool storageAccess READ hasStorageAccess NOTIFY storageAccessChanged)
    // Android: <shared storage>/Documents/Dormer (other apps, e.g. Syncthing, can see it). Desktop: "".
    Q_PROPERTY(QString sharedLibraryPath READ sharedLibraryPath CONSTANT)
public:
    explicit Platform(QObject *parent = nullptr);
    static bool isAndroid();
    bool hasStorageAccess() const;
    QString sharedLibraryPath() const;
    // Android 11+: opens the system page where the user turns on "All files access" for Dormer.
    // Android 9–10: asks for the storage permission. storageAccessChanged follows when Dormer comes back.
    Q_INVOKABLE void requestStorageAccess();

Q_SIGNALS:
    void storageAccessChanged();

private:
    bool m_lastAccess = false;
};
