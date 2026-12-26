// SPDX-License-Identifier: GPL-3.0-or-later
#include "synccontroller.h"
#include "cloudsync.h"
#include "library.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QThread>

#ifdef HAVE_CLOUDSYNC
#include "googledrive.h"
#include <QOAuth2AuthorizationCodeFlow>
#include <QOAuthHttpServerReplyHandler>
#include <qt6keychain/keychain.h>
#endif

#if __has_include("dormer-google.h")
#include "dormer-google.h" // generated: DORMER_GOOGLE_CLIENT_ID / _SECRET (the secret is never in git)
#endif
#ifndef DORMER_GOOGLE_CLIENT_ID
#define DORMER_GOOGLE_CLIENT_ID ""
#endif
#ifndef DORMER_GOOGLE_CLIENT_SECRET
#define DORMER_GOOGLE_CLIENT_SECRET ""
#endif

using namespace Qt::StringLiterals;

// QT_LOGGING_RULES="dormer.sync.debug=true" traces the sync decisions
Q_LOGGING_CATEGORY(lcSync, "dormer.sync", QtInfoMsg)

namespace {
constexpr auto KeychainKey = "google-drive-refresh-token";

QString cacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
}

// Syncthing-style 7-character device field for conflict copy names, stable per device and settings profile.
QString deviceTag()
{
    const QByteArray seed = QSysInfo::machineUniqueId() + QSysInfo::machineHostName().toUtf8()
        + QCoreApplication::organizationName().toUtf8();
    const QByteArray h = QCryptographicHash::hash(seed, QCryptographicHash::Sha1).toBase64(QByteArray::Base64UrlEncoding);
    QString tag;
    for (char c : h) {
        if (QChar::fromLatin1(c).isLetterOrNumber())
            tag += QChar::fromLatin1(c).toUpper();
        if (tag.size() == 7)
            break;
    }
    return tag;
}

void pruneStash(const QString &stashRoot)
{
    const QDate cutoff = QDate::currentDate().addDays(-30);
    for (const QString &d : QDir(stashRoot).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QDate day = QDate::fromString(d, u"yyyy-MM-dd"_s);
        if (day.isValid() && day < cutoff)
            QDir(stashRoot + u'/' + d).removeRecursively();
    }
}
} // namespace

SyncController::SyncController(QObject *parent)
    : QObject(parent)
    , m_cancel(std::make_shared<std::atomic_bool>(false))
{
    load();
    m_soon.setSingleShot(true);
    connect(&m_soon, &QTimer::timeout, this, &SyncController::syncNow);
    connect(&m_periodic, &QTimer::timeout, this, &SyncController::syncNow);
    m_periodic.start(std::max(1, m_interval) * 60000);
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState s) {
            // leaving the app (Android pause, or switching away on the desktop): send what's new, at most once a minute
            if (s != Qt::ApplicationActive && m_lastSync.secsTo(QDateTime::currentDateTime()) > 60)
                scheduleSoon(500);
        });
    }
    readToken();
}

SyncController::~SyncController()
{
    m_cancel->store(true);
    if (QThread *t = findChild<QThread *>(u"dormer-sync"_s))
        t->wait(15000);
}

bool SyncController::available() const
{
#ifdef HAVE_CLOUDSYNC
    return !clientId().isEmpty();
#else
    return false;
#endif
}

QString SyncController::unavailableReason() const
{
#ifdef HAVE_CLOUDSYNC
    if (clientId().isEmpty())
        return tr("This build of Dormer has no Google client id.");
    return {};
#else
    return tr("This build of Dormer was made without Qt Network Authorization or QtKeychain.");
#endif
}

QString SyncController::remoteFolder() const
{
    const QString env = qEnvironmentVariable("DORMER_SYNC_FOLDER");
    return env.isEmpty() ? u"Dormer"_s : env;
}

QString SyncController::clientId() const
{
    const QString env = qEnvironmentVariable("DORMER_GOOGLE_CLIENT_ID");
    return env.isEmpty() ? QStringLiteral(DORMER_GOOGLE_CLIENT_ID) : env;
}

QString SyncController::clientSecret() const
{
    const QString env = qEnvironmentVariable("DORMER_GOOGLE_CLIENT_SECRET");
    return env.isEmpty() ? QStringLiteral(DORMER_GOOGLE_CLIENT_SECRET) : env;
}

void SyncController::setLibrary(Library *lib)
{
    if (m_library == lib)
        return;
    if (m_library)
        disconnect(m_library, nullptr, this, nullptr);
    m_library = lib;
    if (lib) {
        connect(lib, &Library::filesChanged, this, [this] {
            if (QDateTime::currentMSecsSinceEpoch() > m_quietUntil)
                scheduleSoon(15000);
        });
        connect(lib, &Library::rootPathChanged, this, [this] { scheduleSoon(3000); });
    }
    Q_EMIT libraryChanged();
    scheduleSoon(4000);
}

void SyncController::load()
{
    QSettings s;
    s.beginGroup(u"Sync"_s);
    m_enabled = s.value(u"enabled"_s, true).toBool();
    m_hide = s.value(u"hideFiles"_s, false).toBool();
    m_whole = s.value(u"wholeLibrary"_s, true).toBool();
#ifdef Q_OS_ANDROID
    constexpr int defaultInterval = 5; // checking costs one small request; easier on a phone's battery
#else
    constexpr int defaultInterval = 1;
#endif
    m_interval = std::clamp(s.value(u"intervalMinutes"_s, defaultInterval).toInt(), 1, 1440);
    m_account = s.value(u"account"_s).toString();
    m_lastSync = s.value(u"lastSync"_s).toDateTime();
    m_notebooks.clear();
    for (const QJsonValue &v : QJsonDocument::fromJson(s.value(u"notebooks"_s).toString().toUtf8()).array())
        m_notebooks << v.toString();
}

void SyncController::save()
{
    QSettings s;
    s.beginGroup(u"Sync"_s);
    s.setValue(u"enabled"_s, m_enabled);
    s.setValue(u"hideFiles"_s, m_hide);
    s.setValue(u"wholeLibrary"_s, m_whole);
    s.setValue(u"intervalMinutes"_s, m_interval);
    s.setValue(u"account"_s, m_account);
    s.setValue(u"lastSync"_s, m_lastSync);
    s.setValue(u"notebooks"_s, QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(m_notebooks)).toJson(QJsonDocument::Compact)));
}

void SyncController::setEnabled(bool on)
{
    if (m_enabled == on)
        return;
    m_enabled = on;
    save();
    Q_EMIT settingsChanged();
    if (on)
        scheduleSoon(500);
    else
        setState(Off);
}

void SyncController::setHideFiles(bool on)
{
    if (m_hide == on)
        return;
    m_hide = on;
    save();
    Q_EMIT settingsChanged();
    scheduleSoon(500);
}

void SyncController::setWholeLibrary(bool on)
{
    if (m_whole == on)
        return;
    m_whole = on;
    save();
    Q_EMIT settingsChanged();
    scheduleSoon(500);
}

void SyncController::setIntervalMinutes(int minutes)
{
    minutes = std::clamp(minutes, 1, 1440);
    if (m_interval == minutes)
        return;
    m_interval = minutes;
    m_periodic.start(m_interval * 60000);
    save();
    Q_EMIT settingsChanged();
}

void SyncController::setState(State s, const QString &message)
{
    m_state = s;
    m_message = message;
    Q_EMIT stateChanged();
}

void SyncController::scheduleSoon(int ms)
{
    if (!m_soon.isActive() || m_soon.remainingTime() > ms)
        m_soon.start(ms);
}

QVariantList SyncController::localNotebooks() const
{
    QVariantList out;
    if (!m_library)
        return out;
    const QDir root(m_library->rootPath());
    for (const QString &d : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
        if (!QFileInfo::exists(root.filePath(d) + u"/notebook.json"_s))
            continue;
        out << QVariantMap{{u"folder"_s, d}, {u"synced"_s, m_notebooks.contains(d)}};
    }
    return out;
}

bool SyncController::isNotebookSynced(const QString &folder) const
{
    return m_whole || m_notebooks.contains(folder);
}

void SyncController::setNotebookSynced(const QString &folder, bool on)
{
    if (folder.isEmpty() || folder.contains(u'/') || on == isNotebookSynced(folder))
        return;
    if (!on && m_whole) {
        // from "the whole library" to "chosen notebooks": every notebook here except this one
        m_whole = false;
        m_notebooks.clear();
        for (const QVariant &v : localNotebooks()) {
            const QString f = v.toMap().value(u"folder"_s).toString();
            if (f != folder)
                m_notebooks << f;
        }
    } else if (on) {
        m_notebooks << folder;
    } else {
        m_notebooks.removeAll(folder);
    }
    save();
    Q_EMIT settingsChanged();
    if (on)
        scheduleSoon(500);
}

void SyncController::downloadNotebook(const QString &folder)
{
    setNotebookSynced(folder, true);
}

void SyncController::chooseFirstNotebooks(const QStringList &folders, bool all)
{
    m_awaitingChoice = false;
    if (all) {
        m_whole = true;
    } else {
        // the picked Drive notebooks plus this device's own (except an untouched starter notebook)
        m_whole = false;
        m_notebooks = folders;
        const bool starter = m_library && Library::isUntouchedStarter(m_library->rootPath());
        for (const QVariant &v : localNotebooks()) {
            const QString f = v.toMap().value(u"folder"_s).toString();
            if (!m_notebooks.contains(f) && !(starter && f == u"My Notebook"_s))
                m_notebooks << f;
        }
    }
    save();
    Q_EMIT settingsChanged();
    syncNow();
}

void SyncController::downloadNotebooks(const QStringList &folders)
{
    for (const QString &f : folders)
        setNotebookSynced(f, true);
}

// ---- keychain ----

void SyncController::readToken()
{
#ifdef HAVE_CLOUDSYNC
    auto *job = new QKeychain::ReadPasswordJob(QCoreApplication::organizationName(), this);
    job->setAutoDelete(true);
    job->setKey(QLatin1StringView(KeychainKey));
    connect(job, &QKeychain::Job::finished, this, [this, job] {
        m_tokenRead = true;
        m_refreshToken = job->error() == QKeychain::NoError ? job->textData() : QString();
        qCDebug(lcSync) << "keychain read: error" << job->error() << job->errorString() << "token" << !m_refreshToken.isEmpty();
        if (m_refreshToken.isEmpty() && !m_account.isEmpty())
            setState(SignedOut, tr("Sign in to Google again."));
        else
            scheduleSoon(4000);
    });
    job->start();
#endif
}

void SyncController::storeToken(const QString &token)
{
#ifdef HAVE_CLOUDSYNC
    QKeychain::Job *job;
    if (token.isEmpty()) {
        auto *del = new QKeychain::DeletePasswordJob(QCoreApplication::organizationName(), this);
        del->setKey(QLatin1StringView(KeychainKey));
        job = del;
    } else {
        auto *w = new QKeychain::WritePasswordJob(QCoreApplication::organizationName(), this);
        w->setKey(QLatin1StringView(KeychainKey));
        w->setTextData(token);
        job = w;
    }
    job->setAutoDelete(true);
    connect(job, &QKeychain::Job::finished, this, [this, job] {
        if (job->error() != QKeychain::NoError && job->error() != QKeychain::EntryNotFound)
            setState(Error, tr("Couldn't use the system keychain: %1").arg(job->errorString()));
    });
    job->start();
#else
    Q_UNUSED(token)
#endif
}

// ---- sign-in ----

void SyncController::signIn()
{
#ifdef HAVE_CLOUDSYNC
    if (!available() || m_signingIn)
        return;
    delete m_flow;
    m_flow = new QOAuth2AuthorizationCodeFlow(this);
    m_flow->setAuthorizationUrl(QUrl(u"https://accounts.google.com/o/oauth2/v2/auth"_s));
    m_flow->setTokenUrl(QUrl(u"https://oauth2.googleapis.com/token"_s));
    m_flow->setClientIdentifier(clientId());
    m_flow->setClientIdentifierSharedKey(clientSecret());
    m_flow->setRequestedScopeTokens({"https://www.googleapis.com/auth/drive.file", "https://www.googleapis.com/auth/drive.appdata"});
    auto *handler = new QOAuthHttpServerReplyHandler(QHostAddress::LocalHost, 0, m_flow);
    handler->setCallbackText(tr("Dormer is signed in to Google Drive. You can close this tab."));
    m_flow->setReplyHandler(handler);
    // a refresh token (offline access), and always ask, so Google sends one again after a sign-out
    m_flow->setModifyParametersFunction([](QAbstractOAuth::Stage stage, QMultiMap<QString, QVariant> *params) {
        if (stage == QAbstractOAuth::Stage::RequestingAuthorization) {
            params->insert(u"access_type"_s, u"offline"_s);
            params->insert(u"prompt"_s, u"consent"_s);
        }
    });
    connect(m_flow, &QAbstractOAuth::authorizeWithBrowser, this, [](const QUrl &url) { QDesktopServices::openUrl(url); });
    auto fail = [this](const QString &why) {
        m_signingIn = false;
        Q_EMIT signingInChanged();
        Q_EMIT signInFailed(why);
        if (m_flow) {
            m_flow->deleteLater();
            m_flow = nullptr;
        }
    };
    connect(m_flow, &QAbstractOAuth2::serverReportedErrorOccurred, this,
            [fail](const QString &error, const QString &description, const QUrl &) {
                fail(description.isEmpty() ? error : description);
            });
    connect(m_flow, &QAbstractOAuth::requestFailed, this, [fail](QAbstractOAuth::Error e) {
        fail(tr("Google sign-in failed (error %1).").arg(int(e)));
    });
    connect(m_flow, &QAbstractOAuth::granted, this, [this, fail] {
        const QString token = m_flow->refreshToken();
        if (token.isEmpty()) {
            fail(tr("Google didn't hand out offline access. Try again."));
            return;
        }
        m_flow->deleteLater();
        m_flow = nullptr;
        // who signed in: asked on a worker (the Drive client blocks)
        const QString id = clientId(), secret = clientSecret();
        QPointer<SyncController> self(this);
        QThread *t = QThread::create([self, id, secret, token] {
            GoogleDriveBackend drive({id, secret, token});
            QString err;
            const QJsonObject who = drive.about(&err);
            QMetaObject::invokeMethod(qApp, [self, who, err, token] {
                if (!self)
                    return;
                self->m_signingIn = false;
                Q_EMIT self->signingInChanged();
                const QString email = who.value(u"email"_s).toString();
                if (email.isEmpty()) {
                    Q_EMIT self->signInFailed(err.isEmpty() ? tr("Couldn't read the Google account.") : err);
                    return;
                }
                self->m_refreshToken = token;
                self->storeToken(token);
                self->m_account = email;
                self->save();
                Q_EMIT self->accountChanged();
                self->setState(Idle);
                // Drive may already hold notebooks from other devices: let the user pick before anything comes over
                self->m_awaitingChoice = true;
                QPointer<SyncController> again(self);
                QObject::connect(self, &SyncController::remoteNotebooksListed, self,
                    [again](const QStringList &folders, const QString &error) {
                        if (!again || !again->m_awaitingChoice)
                            return;
                        QStringList local;
                        for (const QVariant &v : again->localNotebooks())
                            local << v.toMap().value(u"folder"_s).toString();
                        if (!error.isEmpty() || folders.isEmpty()) {
                            again->m_awaitingChoice = false;
                            again->syncNow();
                        } else {
                            Q_EMIT again->firstChoiceNeeded(folders, local);
                        }
                    }, Qt::SingleShotConnection);
                self->listRemoteNotebooks();
            });
        });
        connect(t, &QThread::finished, t, &QObject::deleteLater);
        t->start();
    });
    m_signingIn = true;
    Q_EMIT signingInChanged();
    m_flow->grant();
#endif
}

void SyncController::cancelSignIn()
{
    if (!m_signingIn)
        return;
    m_signingIn = false;
    Q_EMIT signingInChanged();
    if (m_flow) {
        m_flow->deleteLater();
        m_flow = nullptr;
    }
}

void SyncController::signOut()
{
    m_cancel->store(true);
    m_account.clear();
    m_refreshToken.clear();
    storeToken({});
    save();
    Q_EMIT accountChanged();
    setState(Off);
}

// ---- runs ----

void SyncController::syncNow()
{
#ifdef HAVE_CLOUDSYNC
    qCDebug(lcSync) << "syncNow: available" << available() << "library" << (m_library ? m_library->rootPath() : u"-"_s)
                    << "enabled" << m_enabled << "account" << !m_account.isEmpty() << "tokenRead" << m_tokenRead
                    << "token" << !m_refreshToken.isEmpty() << "running" << m_running;
    if (!available() || !m_library || m_library->rootPath().isEmpty())
        return;
    if (!m_enabled) {
        setState(Off);
        return;
    }
    if (m_account.isEmpty() || !m_tokenRead || m_awaitingChoice)
        return;
    if (m_refreshToken.isEmpty()) {
        setState(SignedOut, tr("Sign in to Google again."));
        return;
    }
    if (m_running) {
        m_again = true;
        return;
    }
    struct Root {
        QString local, remote;
    };
    QList<Root> roots;
    const QString lib = QDir::cleanPath(m_library->rootPath());
    if (m_whole) {
        roots << Root{lib, remoteFolder()};
    } else {
        for (const QString &nb : std::as_const(m_notebooks))
            roots << Root{lib + u'/' + nb, remoteFolder() + u'/' + nb};
    }
    if (roots.isEmpty()) {
        setState(Idle, tr("No notebooks chosen to sync."));
        return;
    }
    m_running = true;
    m_again = false;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    setState(Syncing);

    const QString id = clientId(), secret = clientSecret(), token = m_refreshToken, account = m_account;
    const bool hide = m_hide;
    const QString tag = deviceTag();
    const auto cancel = m_cancel;
    QPointer<SyncController> self(this);
    QThread *t = QThread::create([=] {
        QVariantMap result;
        int down = 0, up = 0, delL = 0, delR = 0, conflicts = 0;
        QStringList errors;
        bool signedOut = false, offline = false;
        const QString stashRoot = cacheDir() + u"/sync-removed"_s;
        pruneStash(stashRoot);
        for (const Root &r : roots) {
            if (cancel->load())
                break;
            GoogleDriveBackend::Config cfg{id, secret, token};
            cfg.rootPath = r.remote;
            cfg.hidden = hide;
            GoogleDriveBackend drive(cfg);
            const QByteArray key = (account + u'|' + (hide ? u"hidden"_s : u"drive"_s) + u'|' + r.remote + u'|' + r.local).toUtf8();
            const QString manifest = cacheDir() + u"/sync/"_s
                + QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex()) + u".json"_s;
            const QString stash = stashRoot + u'/' + QDate::currentDate().toString(u"yyyy-MM-dd"_s);
            // A fresh install joining an existing cloud library: its untouched starter notebook would otherwise be
            // uploaded and show up as one more "My Notebook" on every device.
            if (!QFileInfo::exists(manifest) && Library::isUntouchedStarter(r.local)) {
                QList<CloudSync::RemoteEntry> remote;
                QString cursor, err;
                bool full = false;
                if (drive.fetch({}, &remote, &cursor, &full, &err) && !remote.isEmpty()) {
                    QDir(stash).mkpath(u"starter"_s);
                    if (QDir().rename(r.local + u"/My Notebook"_s, stash + u"/starter/My Notebook"_s)) {
                        QFile::remove(r.local + u"/library.json"_s);
                        qCInfo(lcSync) << "joined an existing cloud library: set the untouched starter notebook aside";
                    }
                }
            }
            CloudSync::Engine engine(r.local, &drive, manifest);
            engine.setStashDir(stash);
            engine.setDeviceTag(tag);
            const CloudSync::Report rep = engine.run([cancel] { return cancel->load(); });
            down += rep.downloaded;
            up += rep.uploaded;
            delL += rep.deletedLocal;
            delR += rep.deletedRemote;
            conflicts += rep.conflicts;
            errors << rep.errors;
            signedOut = signedOut || drive.signedOut();
            offline = offline || drive.offline();
            if (signedOut || offline)
                break;
        }
        result = {{u"downloaded"_s, down}, {u"uploaded"_s, up}, {u"deletedLocal"_s, delL}, {u"deletedRemote"_s, delR},
                  {u"conflicts"_s, conflicts}, {u"errors"_s, errors}, {u"signedOut"_s, signedOut}, {u"offline"_s, offline},
                  {u"cancelled"_s, cancel->load()}};
        QMetaObject::invokeMethod(qApp, [self, result] {
            if (self)
                self->finishRun(result);
        });
    });
    t->setObjectName(u"dormer-sync"_s);
    t->setParent(this);
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start(QThread::LowPriority);
#endif
}

void SyncController::finishRun(const QVariantMap &result)
{
    qCInfo(lcSync) << "sync finished:" << result;
    m_running = false;
    m_lastReport = result;
    const QStringList errors = result.value(u"errors"_s).toStringList();
    const int down = result.value(u"downloaded"_s).toInt() + result.value(u"deletedLocal"_s).toInt();
    const int up = result.value(u"uploaded"_s).toInt() + result.value(u"deletedRemote"_s).toInt();
    const int conflicts = result.value(u"conflicts"_s).toInt();
    if (result.value(u"cancelled"_s).toBool()) {
        if (m_account.isEmpty())
            setState(Off);
    } else if (result.value(u"signedOut"_s).toBool()) {
        m_refreshToken.clear();
        storeToken({});
        setState(SignedOut, tr("Google access ended. Sign in again to keep syncing."));
    } else if (result.value(u"offline"_s).toBool()) {
        setState(Offline, tr("Offline: changes will sync when the connection is back."));
    } else if (!errors.isEmpty()) {
        m_lastSync = QDateTime::currentDateTime();
        save();
        setState(Error, errors.first() + (errors.size() > 1 ? tr(" (+%1 more)").arg(errors.size() - 1) : QString()));
    } else {
        m_lastSync = QDateTime::currentDateTime();
        save();
        setState(Idle);
    }
    if (down + conflicts > 0 && m_library) {
        m_quietUntil = QDateTime::currentMSecsSinceEpoch() + 3000;
        m_library->rescan(); // merges conflict copies and picks up new notebooks/sections right away
    }
    if (down + up + conflicts > 0)
        Q_EMIT synced(down, up, conflicts);
    if (conflicts > 0)
        scheduleSoon(8000); // the merged files go back up
    if (m_again)
        scheduleSoon(1000);
}

void SyncController::listRemoteNotebooks()
{
#ifdef HAVE_CLOUDSYNC
    if (m_refreshToken.isEmpty()) {
        Q_EMIT remoteNotebooksListed({}, tr("Not signed in."));
        return;
    }
    GoogleDriveBackend::Config cfg{clientId(), clientSecret(), m_refreshToken};
    cfg.rootPath = remoteFolder();
    cfg.hidden = m_hide;
    QPointer<SyncController> self(this);
    QThread *t = QThread::create([self, cfg] {
        GoogleDriveBackend drive(cfg);
        QString err;
        const QStringList folders = drive.childFolders(&err);
        QMetaObject::invokeMethod(qApp, [self, folders, err] {
            if (self)
                Q_EMIT self->remoteNotebooksListed(folders, err);
        });
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
#endif
}
