// SPDX-License-Identifier: GPL-3.0-or-later
// Built-in sync (M10) for QML: the Google account, the sync settings, and the runs.
//
// - Sign-in: OAuth 2 in the browser (QtNetworkAuth, loopback redirect + PKCE). The refresh token goes to the OS
//   keychain (QtKeychain); the account e-mail and settings go to the [Sync] settings group.
// - A run syncs the whole library ("Dormer" in Drive) or each chosen notebook ("Dormer/<folder>") with
//   CloudSync::Engine on a worker thread. Runs happen on start, every `intervalMinutes`, ~15 s after local changes
//   (Library::filesChanged), when the app goes to the background, and from syncNow().
// - Everything Google-specific is compiled in only when QtNetworkAuth and QtKeychain are found (HAVE_CLOUDSYNC) and
//   the build has a client id; otherwise `available` is false and the Settings page says so.
#pragma once
#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>
#include <atomic>
#include <memory>

class Library;
class QOAuth2AuthorizationCodeFlow;

class SyncController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Library *library READ library WRITE setLibrary NOTIFY libraryChanged)
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QString unavailableReason READ unavailableReason CONSTANT)
    Q_PROPERTY(QString account READ account NOTIFY accountChanged)
    Q_PROPERTY(bool signingIn READ signingIn NOTIFY signingInChanged)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QDateTime lastSync READ lastSync NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap lastReport READ lastReport NOTIFY stateChanged)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool hideFiles READ hideFiles WRITE setHideFiles NOTIFY settingsChanged)
    Q_PROPERTY(bool wholeLibrary READ wholeLibrary WRITE setWholeLibrary NOTIFY settingsChanged)
    Q_PROPERTY(QStringList notebooks READ notebooks NOTIFY settingsChanged)
    Q_PROPERTY(int intervalMinutes READ intervalMinutes WRITE setIntervalMinutes NOTIFY settingsChanged)
    Q_PROPERTY(QString remoteFolder READ remoteFolder CONSTANT)

public:
    enum State { Off, Idle, Syncing, Error, Offline, SignedOut };
    Q_ENUM(State)

    explicit SyncController(QObject *parent = nullptr);
    ~SyncController() override;

    Library *library() const { return m_library; }
    void setLibrary(Library *lib);
    bool available() const;
    QString unavailableReason() const;
    QString account() const { return m_account; }
    bool signingIn() const { return m_signingIn; }
    State state() const { return m_state; }
    QString message() const { return m_message; }
    QDateTime lastSync() const { return m_lastSync; }
    QVariantMap lastReport() const { return m_lastReport; }
    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    bool hideFiles() const { return m_hide; }
    void setHideFiles(bool on);
    bool wholeLibrary() const { return m_whole; }
    void setWholeLibrary(bool on);
    QStringList notebooks() const { return m_notebooks; }
    int intervalMinutes() const { return m_interval; }
    void setIntervalMinutes(int minutes);
    // "Dormer"; dev/test runs can point elsewhere with DORMER_SYNC_FOLDER so they never touch the real copy
    QString remoteFolder() const;

    Q_INVOKABLE void signIn();
    Q_INVOKABLE void cancelSignIn();
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void syncNow();
    // Notebook folders of the library (name + whether it syncs), for the per-notebook list.
    Q_INVOKABLE QVariantList localNotebooks() const;
    // Syncing one notebook on/off (right-click menu, Settings). Turning one off while the whole library syncs
    // switches this device to "chosen notebooks" with every other notebook still on.
    Q_INVOKABLE void setNotebookSynced(const QString &folder, bool on);
    Q_INVOKABLE bool isNotebookSynced(const QString &folder) const;
    // Asks Drive for the notebook folders under "Dormer" (answers with remoteNotebooksListed).
    Q_INVOKABLE void listRemoteNotebooks();
    // Starts syncing a notebook that only exists in Drive so far (it downloads on the next run, right away).
    Q_INVOKABLE void downloadNotebook(const QString &folder);
    Q_INVOKABLE void downloadNotebooks(const QStringList &folders);
    // Answer to firstChoiceNeeded: the Drive notebooks wanted on this device (all = the whole library).
    Q_INVOKABLE void chooseFirstNotebooks(const QStringList &folders, bool all);

Q_SIGNALS:
    void libraryChanged();
    void accountChanged();
    void signingInChanged();
    void stateChanged();
    void settingsChanged();
    void remoteNotebooksListed(const QStringList &folders, const QString &error);
    // A finished run that changed something here (for a toast): counts.
    void synced(int downloaded, int uploaded, int conflicts);
    void signInFailed(const QString &error);
    // Right after sign-in, when Google Drive already holds notebooks: which should come to this device? Nothing
    // syncs until chooseFirstNotebooks() answers.
    void firstChoiceNeeded(const QStringList &remoteFolders, const QStringList &localFolders);

private:
    void load();
    void save();
    void setState(State s, const QString &message = {});
    void readToken();
    void storeToken(const QString &token);
    void scheduleSoon(int ms);
    void finishRun(const QVariantMap &result);
    QString clientId() const;
    QString clientSecret() const;

    QPointer<Library> m_library;
    QString m_account, m_refreshToken, m_message;
    bool m_signingIn = false, m_enabled = true, m_hide = false, m_whole = true, m_running = false, m_again = false;
    bool m_tokenRead = false;
    bool m_awaitingChoice = false;
    int m_interval = 1;
    State m_state = Off;
    QDateTime m_lastSync;
    QVariantMap m_lastReport;
    QStringList m_notebooks;
    QTimer m_periodic, m_soon;
    qint64 m_quietUntil = 0; // ignore our own downloads' file events until then
    QOAuth2AuthorizationCodeFlow *m_flow = nullptr;
    std::shared_ptr<std::atomic_bool> m_cancel;
};
