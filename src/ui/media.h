// SPDX-License-Identifier: GPL-3.0-or-later
// Optional media features for QML, each an app-wide singleton:
//   Recorder    audio / video recordings (Qt Multimedia) that the page then attaches like any other file
//   Transcriber audio -> text through `voxtype transcribe` (a file, or "record, then transcribe")
//   Dictation   toggles the running voxtype daemon, which types into the focused text box
//   ReadAloud   text to speech (Qt TextToSpeech)
//   MediaPreview a small painted item showing the camera while Recorder records video
// Every part degrades to `available: false` when its dependency is missing: Qt Multimedia behind HAVE_MULTIMEDIA,
// Qt TextToSpeech behind HAVE_TTS, voxtype looked up in PATH at run time (Linux only in practice).
// Recordings and temporary WAVs go to <cache>/recordings unless a folder is given; the caller copies them into the
// notebook (PageDocument::addAttachment), so files there are disposable.
#pragma once
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QStringList>
#include <QtQml/qqmlregistration.h>
#include <memory>

class QQmlEngine;
class QJSEngine;
class QProcess;
class QTimer;
class CaptureJob;
class QTextToSpeech;

// ---------------------------------------------------------------------------------------------------------------
class Recorder : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // a microphone / camera is present (and Dormer was built with Qt Multimedia)
    Q_PROPERTY(bool audioAvailable READ audioAvailable NOTIFY devicesChanged)
    Q_PROPERTY(bool videoAvailable READ videoAvailable NOTIFY devicesChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    // "audio" or "video" (the current or last recording)
    Q_PROPERTY(QString kind READ kind NOTIFY recordingChanged)
    // elapsed time of the current recording, ms
    Q_PROPERTY(qint64 duration READ duration NOTIFY durationChanged)
    // the last finished recording (local path); empty until one finished
    Q_PROPERTY(QString lastFile READ lastFile NOTIFY finished)
    // the extension audio / video recordings get here ("m4a", "ogg", "wav" / "mp4", "mkv", "webm"); empty if none
    Q_PROPERTY(QString audioFormat READ audioFormat CONSTANT)
    Q_PROPERTY(QString videoFormat READ videoFormat CONSTANT)
    Q_PROPERTY(QString errorString READ errorString NOTIFY failed)
public:
    static Recorder *instance();
    static Recorder *create(QQmlEngine *, QJSEngine *);
    ~Recorder() override;

    bool audioAvailable() const;
    bool videoAvailable() const;
    bool recording() const;
    QString kind() const { return m_kind; }
    qint64 duration() const { return m_duration; }
    QString lastFile() const { return m_lastFile; }
    QString audioFormat() const;
    QString videoFormat() const;
    QString errorString() const { return m_error; }
    // latest camera frame (scaled down), for MediaPreview
    QImage previewFrame() const { return m_preview; }

    // Start recording into `dir` (local path or file URL; empty = <cache>/recordings). False (plus failed()) when
    // it can't start. On Android the permission prompt may come first: recording then starts once granted.
    Q_INVOKABLE bool startAudio(const QString &dir = {});
    Q_INVOKABLE bool startVideo(const QString &dir = {});
    // Stop and return the file path being written. The file is complete only when finished(path) arrives.
    Q_INVOKABLE QString stop();
    // Stop and delete the file; emits cancelled() instead of finished().
    Q_INVOKABLE void cancel();
    // the default folder for recordings
    Q_INVOKABLE QString defaultDirectory() const;
    // helpers for QML: path <-> file URL
    Q_INVOKABLE static QUrl toUrl(const QString &path);
    Q_INVOKABLE static QString toLocalPath(const QString &pathOrUrl);

Q_SIGNALS:
    void devicesChanged();
    void recordingChanged();
    void durationChanged();
    void finished(const QString &path);
    void cancelled();
    void failed(const QString &message);
    void previewChanged();

private:
    explicit Recorder(QObject *parent = nullptr);
    bool start(bool video, const QString &dir);
    void fail(const QString &message);
    std::unique_ptr<CaptureJob> m_job;
    QString m_kind = QStringLiteral("audio");
    QString m_lastFile, m_error;
    qint64 m_duration = 0;
    bool m_cancel = false;
    QImage m_preview;
    qint64 m_lastFrameMs = 0;
};

// ---------------------------------------------------------------------------------------------------------------
class Transcriber : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // voxtype found in PATH (DORMER_VOXTYPE overrides the program)
    Q_PROPERTY(bool available READ available CONSTANT)
    // startRecording() also needs Qt Multimedia and a microphone
    Q_PROPERTY(bool canRecord READ canRecord CONSTANT)
    // ffmpeg found: any audio/video file can be transcribed, not only WAV
    Q_PROPERTY(bool canConvert READ canConvert CONSTANT)
    // converting or transcribing
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(qint64 duration READ duration NOTIFY durationChanged)
public:
    static Transcriber *instance();
    static Transcriber *create(QQmlEngine *, QJSEngine *);
    ~Transcriber() override;

    bool available() const { return !m_program.isEmpty(); }
    bool canRecord() const;
    bool canConvert() const { return !m_ffmpeg.isEmpty(); }
    bool busy() const { return m_busy; }
    bool recording() const;
    qint64 duration() const { return m_duration; }

    // Transcribe a file (path or file URL). WAV goes straight to voxtype (converted to 16 kHz mono first when ffmpeg
    // is there); anything else needs ffmpeg. Result arrives as transcribed(text) or failed(message).
    Q_INVOKABLE bool transcribeFile(const QString &pathOrUrl);
    // Record a 16 kHz mono WAV from the microphone, then stopAndTranscribe() transcribes and deletes it.
    Q_INVOKABLE bool startRecording();
    Q_INVOKABLE void stopAndTranscribe();
    // drop a recording or a running transcription
    Q_INVOKABLE void cancel();

Q_SIGNALS:
    void transcribed(const QString &text);
    void failed(const QString &message);
    void busyChanged();
    void recordingChanged();
    void durationChanged();

private:
    explicit Transcriber(QObject *parent = nullptr);
    void setBusy(bool on);
    void runVoxtype(const QString &wav);
    void finishWith(const QString &text, const QString &error);
    QString m_program, m_ffmpeg;
    QPointer<QProcess> m_proc;
    std::unique_ptr<CaptureJob> m_job;
    QStringList m_tempFiles; // deleted when the job ends
    qint64 m_duration = 0;
    bool m_busy = false;
    bool m_cancelRec = false;

public:
    // voxtype prints a few status lines before the text; exposed for the test
    static QString parseVoxtypeOutput(const QString &stdoutText);
    // reads a WAV header: sample rate and channels (0 when not a PCM WAV)
    static bool wavInfo(const QString &path, int *rate, int *channels);
};

// ---------------------------------------------------------------------------------------------------------------
class Dictation : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // voxtype found in PATH
    Q_PROPERTY(bool available READ available CONSTANT)
    // the daemon is recording or transcribing what we started
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    // the daemon's state from `voxtype status`: "idle", "recording", "transcribing", "stopped" (no daemon), ""
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
public:
    static Dictation *instance();
    static Dictation *create(QQmlEngine *, QJSEngine *);

    bool available() const { return !m_program.isEmpty(); }
    bool active() const { return m_state == QLatin1String("recording") || m_state == QLatin1String("transcribing"); }
    QString state() const { return m_state; }

    // `voxtype record toggle|start|stop|cancel`. Keep focus in the text box: the daemon types into the focused window.
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void cancel();
    // re-reads `voxtype status`
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void stateChanged();
    void failed(const QString &message);

private:
    explicit Dictation(QObject *parent = nullptr);
    void run(const QString &verb);
    void setState(const QString &s);
    QString m_program;
    QString m_state;
    QTimer *m_poll = nullptr;
    int m_idlePolls = 0;
};

// ---------------------------------------------------------------------------------------------------------------
class ReadAloud : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // a speech engine loads (and Dormer was built with Qt TextToSpeech); checked on first read
    Q_PROPERTY(bool available READ available NOTIFY engineChanged)
    Q_PROPERTY(bool speaking READ speaking NOTIFY stateChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY stateChanged)
    // -1 (slow) .. 0 (normal) .. 1 (fast); saved in [ReadAloud] rate
    Q_PROPERTY(double rate READ rate WRITE setRate NOTIFY rateChanged)
    // preferred engine ("speechd", "flite", …; empty = automatic); engines lists the installed plugins (some may not
    // load); activeEngine is the one actually in use
    Q_PROPERTY(QString engine READ engine WRITE setEngine NOTIFY engineChanged)
    Q_PROPERTY(QStringList engines READ engines CONSTANT)
    Q_PROPERTY(QString activeEngine READ activeEngine NOTIFY engineChanged)
public:
    static ReadAloud *instance();
    static ReadAloud *create(QQmlEngine *, QJSEngine *);
    ~ReadAloud() override;

    bool available() const;
    bool speaking() const;
    bool paused() const;
    double rate() const { return m_rate; }
    void setRate(double r);
    QString engine() const { return m_engine; }
    void setEngine(const QString &e);
    QStringList engines() const;
    QString activeEngine() const;

    // speaks plain text (Markdown markers such as **, #, [text](link) are dropped first)
    Q_INVOKABLE void speak(const QString &text);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    static QString plainForSpeech(const QString &markdown);

Q_SIGNALS:
    void stateChanged();
    void rateChanged();
    void engineChanged();
    void failed(const QString &message);

private:
    explicit ReadAloud(QObject *parent = nullptr);
    QTextToSpeech *tts(); // created on first use: some engines load a voice model
    QTextToSpeech *m_tts = nullptr;
    bool m_probed = false;
    QString m_engine;
    double m_rate = 0;
};

// ---------------------------------------------------------------------------------------------------------------
// Draws Recorder's camera frames (only while a video recording runs); blank otherwise. Needs no QtMultimedia QML
// import, so QML using it still loads where Qt Multimedia isn't installed.
class MediaPreview : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    // true while frames are coming in
    Q_PROPERTY(bool hasFrame READ hasFrame NOTIFY hasFrameChanged)
public:
    explicit MediaPreview(QQuickItem *parent = nullptr);
    void paint(QPainter *p) override;
    bool hasFrame() const { return !Recorder::instance()->previewFrame().isNull(); }
Q_SIGNALS:
    void hasFrameChanged();
};
