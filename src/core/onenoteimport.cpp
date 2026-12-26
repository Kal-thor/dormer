// SPDX-License-Identifier: GPL-3.0-or-later
#include "onenoteimport.h"
#include "storage.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QUrl>

using namespace Qt::StringLiterals;

OneNoteImport::OneNoteImport(QObject *parent)
    : QObject(parent)
{
}

OneNoteImport::~OneNoteImport()
{
    cancel();
}

QString OneNoteImport::converterPath()
{
    const QString env = qEnvironmentVariable("DORMER_IMPORT_BIN");
    if (!env.isEmpty())
        return env;
    const QString beside = QCoreApplication::applicationDirPath() + u"/dormer-import"_s
#ifdef Q_OS_WIN
        + u".exe"_s
#endif
        ;
    if (QFileInfo(beside).isExecutable())
        return beside;
    return QStandardPaths::findExecutable(u"dormer-import"_s);
}

bool OneNoteImport::available() const
{
#if QT_CONFIG(process)
    return !converterPath().isEmpty();
#else
    return false;
#endif
}

void OneNoteImport::cleanup()
{
    if (!m_staging.isEmpty())
        QDir(m_staging).removeRecursively();
    m_staging.clear();
    if (m_proc) {
        m_proc->deleteLater();
        m_proc.clear();
    }
    Q_EMIT busyChanged();
}

void OneNoteImport::cancel()
{
    if (!m_proc)
        return;
    m_proc->disconnect(this);
    m_proc->kill();
    m_proc->waitForFinished(2000);
    cleanup();
}

QVariantList OneNoteImport::scanFolder(const QString &folderArg) const
{
    const QString folder = folderArg.startsWith(u"file:"_s) ? QUrl(folderArg).toLocalFile() : folderArg;
    const QDir dir(folder);
    auto hasToc = [](const QDir &d) {
        return !d.entryList({u"*.onetoc2"_s}, QDir::Files).isEmpty();
    };
    if (hasToc(dir))
        return {QVariantMap{{u"name"_s, dir.dirName()}, {u"path"_s, dir.absolutePath()}}};
    QVariantList out;
    for (const QFileInfo &fi : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase))
        if (hasToc(QDir(fi.absoluteFilePath())))
            out << QVariantMap{{u"name"_s, fi.fileName()}, {u"path"_s, fi.absoluteFilePath()}};
    for (const QFileInfo &fi : dir.entryInfoList({u"*.onepkg"_s}, QDir::Files, QDir::Name | QDir::IgnoreCase))
        out << QVariantMap{{u"name"_s, fi.completeBaseName()}, {u"path"_s, fi.absoluteFilePath()}};
    if (out.isEmpty() && !dir.entryList({u"*.one"_s}, QDir::Files).isEmpty())
        out << QVariantMap{{u"name"_s, dir.dirName()}, {u"path"_s, dir.absolutePath()}}; // loose sections
    return out;
}

bool OneNoteImport::start(const QString &inputArg, const QString &libraryRoot)
{
#if QT_CONFIG(process)
    if (m_proc)
        return false;
    const QString input = inputArg.startsWith(u"file:"_s) ? QUrl(inputArg).toLocalFile() : inputArg;
    const QString bin = converterPath();
    if (bin.isEmpty()) {
        Q_EMIT failed(tr("The OneNote converter (dormer-import) is not installed."));
        return false;
    }
    if (!QFileInfo::exists(input)) {
        Q_EMIT failed(tr("%1 does not exist.").arg(input));
        return false;
    }
    m_library = libraryRoot;
    m_staging = libraryRoot + u"/.import-"_s + QString::number(QRandomGenerator::global()->generate(), 36);
    auto *p = new QProcess(this);
    m_proc = p;
    p->setProgram(bin);
    p->setArguments({input, u"--out"_s, m_staging});
    p->setProcessChannelMode(QProcess::SeparateChannels);
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        const QString msg = p->errorString();
        cleanup();
        Q_EMIT failed(msg);
    });
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus status) {
        const QByteArray out = p->readAllStandardOutput().trimmed();
        const QByteArray err = p->readAllStandardError().trimmed();
        const QJsonObject res = QJsonDocument::fromJson(out.mid(out.lastIndexOf('\n') + 1)).object();
        if (status != QProcess::NormalExit || code != 0 || res.isEmpty() || res.contains(u"error"_s)) {
            QString msg = res.value(u"error"_s).toString();
            if (msg.isEmpty())
                msg = QString::fromUtf8(err.isEmpty() ? out : err).left(500);
            if (msg.isEmpty())
                msg = tr("The converter stopped unexpectedly.");
            cleanup();
            Q_EMIT failed(msg);
            return;
        }
        // move the finished notebook from staging into the library (same file system: one rename)
        const QFileInfo made(res.value(u"notebook"_s).toString());
        QDir lib(m_library);
        const QString target = lib.filePath(Storage::uniqueName(lib, made.fileName(), QString()));
        if (!QDir().rename(made.absoluteFilePath(), target)) {
            cleanup();
            Q_EMIT failed(tr("Could not move the imported notebook into %1.").arg(m_library));
            return;
        }
        QVariantMap summary = res.toVariantMap();
        summary.insert(u"notebook"_s, target);
        cleanup();
        Q_EMIT finished(summary);
    });
    p->start();
    Q_EMIT busyChanged();
    return true;
#else
    Q_UNUSED(inputArg)
    Q_UNUSED(libraryRoot)
    Q_EMIT failed(tr("Importing is not supported on this platform yet."));
    return false;
#endif
}
