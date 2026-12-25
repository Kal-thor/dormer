// SPDX-License-Identifier: GPL-3.0-or-later
#include "media.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QProcess>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QtEndian>

#ifdef HAVE_MULTIMEDIA
#include <QAudioDevice>
#include <QAudioInput>
#include <QCamera>
#include <QCameraDevice>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QMediaFormat>
#include <QMediaRecorder>
#include <QVideoFrame>
#include <QVideoSink>
#if QT_CONFIG(permissions)
#include <QPermissions>
#endif
#endif

#ifdef HAVE_TTS
#include <QTextToSpeech>
#endif

using namespace Qt::StringLiterals;

namespace {

QString recordingsDir(const QString &dir)
{
    QString d = Recorder::toLocalPath(dir);
    if (d.isEmpty())
        d = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/recordings"_s;
    QDir().mkpath(d);
    return d;
}

QString uniqueFile(const QString &dir, const QString &stem, const QString &ext)
{
    const QString base = stem + u' ' + QDateTime::currentDateTime().toString(u"yyyy-MM-dd HH-mm-ss"_s);
    QString path = dir + u'/' + base + u'.' + ext;
    for (int n = 2; QFileInfo::exists(path); ++n)
        path = dir + u'/' + base + u" (" + QString::number(n) + u")." + ext;
    return path;
}

QString findTool(const char *envVar, const QString &name)
{
    const QString over = qEnvironmentVariable(envVar);
    if (!over.isEmpty())
        return QFileInfo(over).isExecutable() ? over : QStandardPaths::findExecutable(over);
    return QStandardPaths::findExecutable(name);
}

// Hardware H.264 encoding through VA-API has crashed the whole process here (an assertion inside Intel's i965 driver,
// on a frame format it doesn't handle). Short note recordings encode fine in software, so hardware encoding is off
// unless the user asks for it (DORMER_HW_VIDEO_ENCODING=1) or sets Qt's own variable. Qt reads it once, when the
// FFmpeg backend first loads, so this runs in the singletons' constructors, before any multimedia call.
void preferSoftwareEncoding()
{
    if (!qEnvironmentVariableIsSet("QT_FFMPEG_ENCODING_HW_DEVICE_TYPES") && qEnvironmentVariableIntValue("DORMER_HW_VIDEO_ENCODING") == 0)
        qputenv("QT_FFMPEG_ENCODING_HW_DEVICE_TYPES", QByteArray(""));
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------
// CaptureJob: one capture session + recorder writing one file. Used by Recorder and Transcriber.
#ifdef HAVE_MULTIMEDIA
struct FormatChoice {
    QMediaFormat format;
    QString ext;
};

static FormatChoice pickFormat(bool video)
{
    struct Option { QMediaFormat::FileFormat file; QMediaFormat::AudioCodec audio; QMediaFormat::VideoCodec video; const char *ext; };
    static const Option audioOptions[] = {
        {QMediaFormat::Mpeg4Audio, QMediaFormat::AudioCodec::AAC, QMediaFormat::VideoCodec::Unspecified, "m4a"},
        {QMediaFormat::Ogg, QMediaFormat::AudioCodec::Opus, QMediaFormat::VideoCodec::Unspecified, "ogg"},
        {QMediaFormat::Mpeg4Audio, QMediaFormat::AudioCodec::Unspecified, QMediaFormat::VideoCodec::Unspecified, "m4a"},
        {QMediaFormat::Wave, QMediaFormat::AudioCodec::Wave, QMediaFormat::VideoCodec::Unspecified, "wav"},
    };
    static const Option videoOptions[] = {
        {QMediaFormat::MPEG4, QMediaFormat::AudioCodec::AAC, QMediaFormat::VideoCodec::H264, "mp4"},
        {QMediaFormat::Matroska, QMediaFormat::AudioCodec::Opus, QMediaFormat::VideoCodec::H264, "mkv"},
        {QMediaFormat::WebM, QMediaFormat::AudioCodec::Opus, QMediaFormat::VideoCodec::VP9, "webm"},
        {QMediaFormat::WebM, QMediaFormat::AudioCodec::Opus, QMediaFormat::VideoCodec::VP8, "webm"},
        {QMediaFormat::MPEG4, QMediaFormat::AudioCodec::Unspecified, QMediaFormat::VideoCodec::Unspecified, "mp4"},
    };
    const auto try_ = [](const Option &o) -> FormatChoice {
        QMediaFormat f(o.file);
        f.setAudioCodec(o.audio);
        f.setVideoCodec(o.video);
        if (f.isSupported(QMediaFormat::Encode))
            return {f, QString::fromLatin1(o.ext)};
        return {};
    };
    if (video) {
        for (const auto &o : videoOptions)
            if (auto c = try_(o); !c.ext.isEmpty())
                return c;
    } else {
        for (const auto &o : audioOptions)
            if (auto c = try_(o); !c.ext.isEmpty())
                return c;
    }
    return {};
}

class CaptureJob : public QObject
{
public:
    std::function<void(qint64)> onDuration;
    std::function<void(const QString &)> onFinished; // path of the finished file
    std::function<void(const QString &)> onFailed;
    std::function<void(const QVideoFrame &)> onFrame;

    explicit CaptureJob(bool video)
    {
        m_session.setAudioInput(&m_audio);
        m_session.setRecorder(&m_rec);
        if (video) {
            m_camera = new QCamera(QMediaDevices::defaultVideoInput(), this);
            m_session.setCamera(m_camera);
            m_session.setVideoSink(&m_sink);
            QObject::connect(&m_sink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &f) {
                if (onFrame)
                    onFrame(f);
            });
            QObject::connect(m_camera, &QCamera::errorOccurred, this, [this](QCamera::Error, const QString &msg) {
                if (onFailed)
                    onFailed(msg);
            });
        }
        QObject::connect(&m_rec, &QMediaRecorder::durationChanged, this, [this](qint64 d) {
            if (onDuration)
                onDuration(d);
        });
        QObject::connect(&m_rec, &QMediaRecorder::errorOccurred, this, [this](QMediaRecorder::Error, const QString &msg) {
            m_failed = true;
            if (onFailed)
                onFailed(msg);
        });
        QObject::connect(&m_rec, &QMediaRecorder::recorderStateChanged, this, [this](QMediaRecorder::RecorderState s) {
            if (s != QMediaRecorder::StoppedState)
                return;
            if (m_camera)
                m_camera->stop();
            const QString path = m_rec.actualLocation().isLocalFile() ? m_rec.actualLocation().toLocalFile() : m_file;
            if (!m_failed && onFinished)
                onFinished(path);
        });
    }

    bool start(const QString &file, const QMediaFormat &format, int sampleRate = -1, int channels = -1)
    {
        m_file = file;
        m_failed = false;
        m_rec.setMediaFormat(format);
        m_rec.setQuality(QMediaRecorder::NormalQuality);
        if (sampleRate > 0)
            m_rec.setAudioSampleRate(sampleRate);
        if (channels > 0)
            m_rec.setAudioChannelCount(channels);
        m_rec.setOutputLocation(QUrl::fromLocalFile(file));
        if (m_camera)
            m_camera->start();
        m_rec.record();
        return !m_failed;
    }
    void stop() { m_rec.stop(); }
    bool recording() const { return m_rec.recorderState() != QMediaRecorder::StoppedState; }
    QString file() const { return m_file; }

private:
    QMediaCaptureSession m_session;
    QAudioInput m_audio;
    QCamera *m_camera = nullptr;
    QMediaRecorder m_rec;
    QVideoSink m_sink;
    QString m_file;
    bool m_failed = false;
};

// Asks for the permission (Android, macOS) and runs `then` once granted; on desktop Linux/Windows it is granted.
static void withPermission(bool camera, QObject *ctx, std::function<void()> then, std::function<void()> denied)
{
#if QT_CONFIG(permissions)
    const auto ask = [ctx, then, denied](const auto &perm, auto next) {
        switch (qApp->checkPermission(perm)) {
        case Qt::PermissionStatus::Granted:
            next();
            return;
        case Qt::PermissionStatus::Denied:
            denied();
            return;
        case Qt::PermissionStatus::Undetermined:
            qApp->requestPermission(perm, ctx, [next, denied](const QPermission &p) {
                p.status() == Qt::PermissionStatus::Granted ? next() : denied();
            });
            return;
        }
    };
    if (!qApp) { then(); return; }
    ask(QMicrophonePermission{}, [=] {
        if (camera)
            ask(QCameraPermission{}, then);
        else
            then();
    });
#else
    Q_UNUSED(camera) Q_UNUSED(ctx) Q_UNUSED(denied)
    then();
#endif
}
#else
class CaptureJob {};
#endif

// ---------------------------------------------------------------------------------------------------------------
Recorder *Recorder::instance()
{
    static Recorder *s = new Recorder(QCoreApplication::instance());
    return s;
}

Recorder *Recorder::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(instance(), QQmlEngine::CppOwnership);
    return instance();
}

Recorder::Recorder(QObject *parent)
    : QObject(parent)
{
    preferSoftwareEncoding();
#ifdef HAVE_MULTIMEDIA
    auto *devices = new QMediaDevices(this);
    connect(devices, &QMediaDevices::audioInputsChanged, this, &Recorder::devicesChanged);
    connect(devices, &QMediaDevices::videoInputsChanged, this, &Recorder::devicesChanged);
#endif
}

Recorder::~Recorder() = default;

bool Recorder::audioAvailable() const
{
#ifdef HAVE_MULTIMEDIA
    return !QMediaDevices::audioInputs().isEmpty() && !audioFormat().isEmpty();
#else
    return false;
#endif
}

bool Recorder::videoAvailable() const
{
#ifdef HAVE_MULTIMEDIA
    return !QMediaDevices::videoInputs().isEmpty() && !videoFormat().isEmpty();
#else
    return false;
#endif
}

QString Recorder::audioFormat() const
{
#ifdef HAVE_MULTIMEDIA
    static const QString ext = pickFormat(false).ext;
    return ext;
#else
    return {};
#endif
}

QString Recorder::videoFormat() const
{
#ifdef HAVE_MULTIMEDIA
    static const QString ext = pickFormat(true).ext;
    return ext;
#else
    return {};
#endif
}

bool Recorder::recording() const
{
#ifdef HAVE_MULTIMEDIA
    return m_job && m_job->recording();
#else
    return false;
#endif
}

QString Recorder::defaultDirectory() const
{
    return recordingsDir({});
}

QUrl Recorder::toUrl(const QString &path)
{
    return path.isEmpty() ? QUrl() : QUrl::fromLocalFile(path);
}

QString Recorder::toLocalPath(const QString &pathOrUrl)
{
    if (pathOrUrl.startsWith(u"file:"))
        return QUrl(pathOrUrl).toLocalFile();
    return pathOrUrl;
}

bool Recorder::startAudio(const QString &dir) { return start(false, dir); }
bool Recorder::startVideo(const QString &dir) { return start(true, dir); }

void Recorder::fail(const QString &message)
{
    m_error = message;
    Q_EMIT failed(message);
}

bool Recorder::start(bool video, const QString &dir)
{
#ifdef HAVE_MULTIMEDIA
    if (recording()) {
        fail(tr("A recording is already running"));
        return false;
    }
    if (video ? !videoAvailable() : !audioAvailable()) {
        fail(video ? tr("No camera found") : tr("No microphone found"));
        return false;
    }
    const FormatChoice fmt = pickFormat(video);
    const QString file = uniqueFile(recordingsDir(dir), video ? tr("Video") : tr("Recording"), fmt.ext);
    const auto go = [this, video, file, fmt] {
        m_job = std::make_unique<CaptureJob>(video);
        m_kind = video ? u"video"_s : u"audio"_s;
        m_cancel = false;
        m_duration = 0;
        m_job->onDuration = [this](qint64 d) {
            m_duration = d;
            Q_EMIT durationChanged();
        };
        m_job->onFailed = [this](const QString &msg) {
            fail(msg);
            Q_EMIT recordingChanged();
        };
        m_job->onFrame = [this](const QVideoFrame &f) {
            // a small, throttled preview (about 15 fps)
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (now - m_lastFrameMs < 66 || !f.isValid())
                return;
            m_lastFrameMs = now;
            m_preview = f.toImage().scaled(480, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            Q_EMIT previewChanged();
        };
        m_job->onFinished = [this](const QString &path) {
            m_preview = {};
            Q_EMIT previewChanged();
            Q_EMIT recordingChanged();
            if (m_cancel) {
                QFile::remove(path);
                Q_EMIT cancelled();
                return;
            }
            if (QFileInfo(path).size() <= 0) {
                fail(tr("The recording is empty"));
                return;
            }
            m_lastFile = path;
            Q_EMIT finished(path);
        };
        m_job->start(file, fmt.format);
        Q_EMIT durationChanged();
        Q_EMIT recordingChanged();
    };
    withPermission(video, this, go, [this, video] {
        fail(video ? tr("Camera access was denied") : tr("Microphone access was denied"));
    });
    return true;
#else
    Q_UNUSED(video) Q_UNUSED(dir)
    fail(tr("Dormer was built without Qt Multimedia"));
    return false;
#endif
}

QString Recorder::stop()
{
#ifdef HAVE_MULTIMEDIA
    if (!m_job || !m_job->recording())
        return {};
    m_job->stop();
    return m_job->file();
#else
    return {};
#endif
}

void Recorder::cancel()
{
#ifdef HAVE_MULTIMEDIA
    if (!m_job || !m_job->recording())
        return;
    m_cancel = true;
    m_job->stop();
#endif
}

// ---------------------------------------------------------------------------------------------------------------
Transcriber *Transcriber::instance()
{
    static Transcriber *s = new Transcriber(QCoreApplication::instance());
    return s;
}

Transcriber *Transcriber::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(instance(), QQmlEngine::CppOwnership);
    return instance();
}

Transcriber::Transcriber(QObject *parent)
    : QObject(parent)
    , m_program(findTool("DORMER_VOXTYPE", u"voxtype"_s))
    , m_ffmpeg(findTool("DORMER_FFMPEG", u"ffmpeg"_s))
{
    preferSoftwareEncoding();
}

Transcriber::~Transcriber()
{
    if (m_proc)
        m_proc->kill();
    for (const QString &f : std::as_const(m_tempFiles))
        QFile::remove(f);
}

bool Transcriber::canRecord() const
{
    return Recorder::instance()->audioAvailable();
}

bool Transcriber::recording() const
{
#ifdef HAVE_MULTIMEDIA
    return m_job && m_job->recording();
#else
    return false;
#endif
}

void Transcriber::setBusy(bool on)
{
    if (m_busy == on)
        return;
    m_busy = on;
    Q_EMIT busyChanged();
}

bool Transcriber::wavInfo(const QString &path, int *rate, int *channels)
{
    *rate = 0;
    *channels = 0;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = f.read(12);
    if (head.size() < 12 || !head.startsWith("RIFF") || head.mid(8, 4) != "WAVE")
        return false;
    // walk the chunks to "fmt "
    while (!f.atEnd()) {
        const QByteArray ch = f.read(8);
        if (ch.size() < 8)
            return false;
        const quint32 len = qFromLittleEndian<quint32>(ch.constData() + 4);
        if (ch.startsWith("fmt ")) {
            const QByteArray fmt = f.read(qMin<quint32>(len, 40));
            if (fmt.size() < 16)
                return false;
            *channels = qFromLittleEndian<quint16>(fmt.constData() + 2);
            *rate = int(qFromLittleEndian<quint32>(fmt.constData() + 4));
            return true;
        }
        if (!f.seek(f.pos() + len + (len & 1)))
            return false;
    }
    return false;
}

QString Transcriber::parseVoxtypeOutput(const QString &stdoutText)
{
    // voxtype 0.x prints: Loading audio file: "…" / Audio format: … / [Resampling from …] / Processing N samples …,
    // a blank line, then the text.
    static const QRegularExpression status(
        u"^(Loading audio file:|Audio format:|Resampling from|Processing \\d+ samples|Converting |Using )"_s);
    QStringList kept;
    const QStringList lines = stdoutText.split(u'\n');
    for (const QString &l : lines) {
        if (status.match(l).hasMatch())
            continue;
        kept << l;
    }
    return kept.join(u'\n').trimmed();
}

bool Transcriber::transcribeFile(const QString &pathOrUrl)
{
    const QString path = Recorder::toLocalPath(pathOrUrl);
    if (!available()) {
        Q_EMIT failed(tr("Transcription needs voxtype, which isn't installed"));
        return false;
    }
    if (m_busy) {
        Q_EMIT failed(tr("A transcription is already running"));
        return false;
    }
    if (!QFileInfo(path).isFile()) {
        Q_EMIT failed(tr("File not found: %1").arg(path));
        return false;
    }
    int rate = 0, ch = 0;
    const bool wav = wavInfo(path, &rate, &ch);
    if (wav && ((rate == 16000 && ch == 1) || !canConvert())) {
        // voxtype resamples other WAVs itself
        runVoxtype(path);
        return true;
    }
    if (!canConvert()) {
        Q_EMIT failed(tr("Only WAV files can be transcribed without ffmpeg"));
        return false;
    }
    // convert to 16 kHz mono WAV first
    const QString out = uniqueFile(recordingsDir({}), u"transcribe"_s, u"wav"_s);
    m_tempFiles << out;
    setBusy(true);
    auto *p = new QProcess(this);
    m_proc = p;
    connect(p, &QProcess::finished, this, [this, p, out](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        if (st != QProcess::NormalExit || code != 0 || QFileInfo(out).size() <= 44) {
            const QString err = QString::fromLocal8Bit(p->readAllStandardError()).trimmed().section(u'\n', -1);
            finishWith({}, tr("Couldn't convert the audio: %1").arg(err.isEmpty() ? tr("ffmpeg failed") : err));
            return;
        }
        runVoxtype(out);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            p->deleteLater();
            finishWith({}, tr("Couldn't run ffmpeg"));
        }
    });
    p->start(m_ffmpeg, {u"-nostdin"_s, u"-loglevel"_s, u"error"_s, u"-y"_s, u"-i"_s, path, u"-vn"_s, u"-ac"_s, u"1"_s,
                        u"-ar"_s, u"16000"_s, u"-c:a"_s, u"pcm_s16le"_s, out});
    return true;
}

void Transcriber::runVoxtype(const QString &wav)
{
    setBusy(true);
    auto *p = new QProcess(this);
    m_proc = p;
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        const QString out = QString::fromUtf8(p->readAllStandardOutput());
        const QString err = QString::fromLocal8Bit(p->readAllStandardError()).trimmed();
        if (st != QProcess::NormalExit || code != 0) {
            finishWith({}, tr("voxtype failed: %1").arg(err.isEmpty() ? tr("exit code %1").arg(code) : err.section(u'\n', -1)));
            return;
        }
        finishWith(parseVoxtypeOutput(out), {});
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            p->deleteLater();
            finishWith({}, tr("Couldn't run voxtype"));
        }
    });
    p->start(m_program, {u"-q"_s, u"transcribe"_s, wav});
}

void Transcriber::finishWith(const QString &text, const QString &error)
{
    for (const QString &f : std::as_const(m_tempFiles))
        QFile::remove(f);
    m_tempFiles.clear();
    m_proc = nullptr;
    setBusy(false);
    if (!error.isEmpty())
        Q_EMIT failed(error);
    else
        Q_EMIT transcribed(text);
}

bool Transcriber::startRecording()
{
#ifdef HAVE_MULTIMEDIA
    if (!available()) {
        Q_EMIT failed(tr("Transcription needs voxtype, which isn't installed"));
        return false;
    }
    if (recording() || m_busy) {
        Q_EMIT failed(tr("A transcription is already running"));
        return false;
    }
    if (!canRecord()) {
        Q_EMIT failed(tr("No microphone found"));
        return false;
    }
    QMediaFormat fmt(QMediaFormat::Wave);
    fmt.setAudioCodec(QMediaFormat::AudioCodec::Wave);
    const QString file = uniqueFile(recordingsDir({}), u"dictation"_s, u"wav"_s);
    withPermission(false, this, [this, fmt, file] {
        m_job = std::make_unique<CaptureJob>(false);
        m_cancelRec = false;
        m_duration = 0;
        m_job->onDuration = [this](qint64 d) {
            m_duration = d;
            Q_EMIT durationChanged();
        };
        m_job->onFailed = [this](const QString &msg) {
            Q_EMIT recordingChanged();
            Q_EMIT failed(msg);
        };
        m_job->onFinished = [this](const QString &path) {
            Q_EMIT recordingChanged();
            m_tempFiles << path;
            if (m_cancelRec) {
                finishWith({}, {});
                return;
            }
            setBusy(false);
            if (!transcribeFile(path))
                finishWith({}, tr("Couldn't transcribe the recording"));
        };
        m_job->start(file, fmt, 16000, 1);
        Q_EMIT durationChanged();
        Q_EMIT recordingChanged();
    }, [this] { Q_EMIT failed(tr("Microphone access was denied")); });
    return true;
#else
    Q_EMIT failed(tr("Dormer was built without Qt Multimedia"));
    return false;
#endif
}

void Transcriber::stopAndTranscribe()
{
#ifdef HAVE_MULTIMEDIA
    if (m_job && m_job->recording()) {
        setBusy(true);
        m_job->stop();
    }
#endif
}

void Transcriber::cancel()
{
#ifdef HAVE_MULTIMEDIA
    if (m_job && m_job->recording()) {
        m_cancelRec = true;
        m_job->stop();
        return;
    }
#endif
    if (m_proc) {
        QProcess *p = m_proc;
        m_proc = nullptr;
        p->disconnect(this);
        p->kill();
        p->deleteLater();
        for (const QString &f : std::as_const(m_tempFiles))
            QFile::remove(f);
        m_tempFiles.clear();
        setBusy(false);
    }
}

// ---------------------------------------------------------------------------------------------------------------
Dictation *Dictation::instance()
{
    static Dictation *s = new Dictation(QCoreApplication::instance());
    return s;
}

Dictation *Dictation::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(instance(), QQmlEngine::CppOwnership);
    return instance();
}

Dictation::Dictation(QObject *parent)
    : QObject(parent)
    , m_program(findTool("DORMER_VOXTYPE", u"voxtype"_s))
{
    m_poll = new QTimer(this);
    m_poll->setInterval(600);
    connect(m_poll, &QTimer::timeout, this, &Dictation::refresh);
}

void Dictation::setState(const QString &s)
{
    if (s == m_state)
        return;
    m_state = s;
    Q_EMIT stateChanged();
}

void Dictation::run(const QString &verb)
{
    if (!available()) {
        Q_EMIT failed(tr("Dictation needs voxtype, which isn't installed"));
        return;
    }
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
        p->deleteLater();
        if (code != 0) {
            const QString err = QString::fromLocal8Bit(p->readAllStandardError()).trimmed().section(u'\n', -1);
            Q_EMIT failed(err.isEmpty() ? tr("voxtype isn't running (start it with `voxtype daemon`)") : err);
        }
        // follow the daemon until it is idle again (it types the text after transcribing)
        m_idlePolls = 0;
        refresh();
        m_poll->start();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            p->deleteLater();
            Q_EMIT failed(tr("Couldn't run voxtype"));
        }
    });
    p->start(m_program, {u"record"_s, verb});
}

void Dictation::toggle() { run(u"toggle"_s); }
void Dictation::start() { run(u"start"_s); }
void Dictation::stop() { run(u"stop"_s); }
void Dictation::cancel() { run(u"cancel"_s); }

void Dictation::refresh()
{
    if (!available())
        return;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
        p->deleteLater();
        QString s = QString::fromUtf8(p->readAllStandardOutput()).trimmed().section(u'\n', -1).toLower();
        if (code != 0 || s.isEmpty())
            s = u"stopped"_s;
        setState(s);
        if (!active() && ++m_idlePolls >= 2)
            m_poll->stop();
        else if (active())
            m_idlePolls = 0;
    });
    connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            p->deleteLater();
    });
    p->start(m_program, {u"status"_s});
}

// ---------------------------------------------------------------------------------------------------------------
ReadAloud *ReadAloud::instance()
{
    static ReadAloud *s = new ReadAloud(QCoreApplication::instance());
    return s;
}

ReadAloud *ReadAloud::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(instance(), QQmlEngine::CppOwnership);
    return instance();
}

ReadAloud::ReadAloud(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    m_rate = qBound(-1.0, s.value(u"ReadAloud/rate"_s, 0.0).toDouble(), 1.0);
    m_engine = s.value(u"ReadAloud/engine"_s).toString();
}

ReadAloud::~ReadAloud() = default;

QStringList ReadAloud::engines() const
{
#ifdef HAVE_TTS
    QStringList list = QTextToSpeech::availableEngines();
    list.removeAll(u"mock"_s); // Qt's test engine
    return list;
#else
    return {};
#endif
}

bool ReadAloud::available() const
{
    // a listed plugin can still fail to load (flite / speech-dispatcher libraries missing, kokoro without its Python
    // packages), so it takes a working engine
    return const_cast<ReadAloud *>(this)->tts() != nullptr;
}

QString ReadAloud::activeEngine() const
{
#ifdef HAVE_TTS
    if (QTextToSpeech *t = const_cast<ReadAloud *>(this)->tts())
        return t->engine();
#endif
    return {};
}

QTextToSpeech *ReadAloud::tts()
{
#ifdef HAVE_TTS
    if (m_tts)
        return m_tts;
    if (m_probed)
        return nullptr;
    m_probed = true;
    // the chosen engine first, then speech-dispatcher (uses the desktop's voice settings), then the rest; neural
    // engines (kokoro) last since they load a model
    QStringList order = engines();
    order.sort();
    for (const QString &late : {u"kokoro"_s})
        if (order.removeAll(late))
            order.append(late);
    if (order.removeAll(u"speechd"_s))
        order.prepend(u"speechd"_s);
    if (!m_engine.isEmpty() && order.removeAll(m_engine))
        order.prepend(m_engine);
    for (const QString &name : std::as_const(order)) {
        auto *t = new QTextToSpeech(name, this);
        if (t->state() != QTextToSpeech::Error) {
            m_tts = t;
            break;
        }
        qInfo("ReadAloud: speech engine %s unusable: %s", qPrintable(name), qPrintable(t->errorString()));
        delete t;
    }
    if (!m_tts)
        return nullptr;
    m_tts->setRate(m_rate);
    connect(m_tts, &QTextToSpeech::stateChanged, this, [this](QTextToSpeech::State st) {
        if (st == QTextToSpeech::Error)
            Q_EMIT failed(m_tts->errorString());
        Q_EMIT stateChanged();
    });
    return m_tts;
#else
    return nullptr;
#endif
}

bool ReadAloud::speaking() const
{
#ifdef HAVE_TTS
    return m_tts && (m_tts->state() == QTextToSpeech::Speaking || m_tts->state() == QTextToSpeech::Synthesizing);
#else
    return false;
#endif
}

bool ReadAloud::paused() const
{
#ifdef HAVE_TTS
    return m_tts && m_tts->state() == QTextToSpeech::Paused;
#else
    return false;
#endif
}

void ReadAloud::setRate(double r)
{
    r = qBound(-1.0, r, 1.0);
    if (qFuzzyCompare(r + 2, m_rate + 2))
        return;
    m_rate = r;
    QSettings().setValue(u"ReadAloud/rate"_s, r);
#ifdef HAVE_TTS
    if (m_tts)
        m_tts->setRate(r);
#endif
    Q_EMIT rateChanged();
}

void ReadAloud::setEngine(const QString &e)
{
    if (e == m_engine)
        return;
    m_engine = e;
    QSettings().setValue(u"ReadAloud/engine"_s, e);
#ifdef HAVE_TTS
    if (m_tts) {
        m_tts->stop();
        delete m_tts;
        m_tts = nullptr;
        Q_EMIT stateChanged();
    }
    m_probed = false;
#endif
    Q_EMIT engineChanged();
}

QString ReadAloud::plainForSpeech(const QString &markdown)
{
    QString t = markdown;
    static const QRegularExpression image(u"!\\[([^\\]]*)\\]\\([^)]*\\)"_s);
    static const QRegularExpression link(u"\\[([^\\]]*)\\]\\([^)]*\\)"_s);
    static const QRegularExpression heading(u"^\\s{0,3}#{1,6}\\s+"_s, QRegularExpression::MultilineOption);
    static const QRegularExpression bullet(u"^\\s*([-*+]|\\d+[.)])\\s+(\\[[ xX]\\]\\s+)?"_s, QRegularExpression::MultilineOption);
    static const QRegularExpression marks(u"(\\*\\*|__|~~|`|(?<!\\w)[*_](?=\\S)|(?<=\\S)[*_](?!\\w))"_s);
    static const QRegularExpression html(u"<[^>]+>"_s);
    t.replace(image, u"\\1"_s);
    t.replace(link, u"\\1"_s);
    t.replace(heading, QString());
    t.replace(bullet, QString());
    t.replace(html, QString());
    t.replace(marks, QString());
    // private-use markers from styledtext
    t.remove(QRegularExpression(u"[\\x{E000}-\\x{F8FF}]"_s));
    return t.trimmed();
}

void ReadAloud::speak(const QString &text)
{
#ifdef HAVE_TTS
    QTextToSpeech *t = tts();
    if (!t) {
        Q_EMIT failed(tr("No speech engine is installed"));
        return;
    }
    const QString plain = plainForSpeech(text);
    if (plain.isEmpty())
        return;
    t->stop();
    t->say(plain);
#else
    Q_UNUSED(text)
    Q_EMIT failed(tr("Dormer was built without Qt TextToSpeech"));
#endif
}

void ReadAloud::stop()
{
#ifdef HAVE_TTS
    if (m_tts)
        m_tts->stop();
#endif
}

void ReadAloud::pause()
{
#ifdef HAVE_TTS
    if (m_tts)
        m_tts->pause();
#endif
}

void ReadAloud::resume()
{
#ifdef HAVE_TTS
    if (m_tts)
        m_tts->resume();
#endif
}

// ---------------------------------------------------------------------------------------------------------------
MediaPreview::MediaPreview(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    connect(Recorder::instance(), &Recorder::previewChanged, this, [this] {
        update();
        Q_EMIT hasFrameChanged();
    });
}

void MediaPreview::paint(QPainter *p)
{
    const QImage img = Recorder::instance()->previewFrame();
    if (img.isNull())
        return;
    const QSizeF s = QSizeF(img.size()).scaled(size(), Qt::KeepAspectRatio);
    const QRectF r((width() - s.width()) / 2, (height() - s.height()) / 2, s.width(), s.height());
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    p->drawImage(r, img);
}
