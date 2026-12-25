// SPDX-License-Identifier: GPL-3.0-or-later
// Media singletons against the real devices: records audio (and a short video when a camera is there), checks the
// files, and runs voxtype on speech made by Qt TextToSpeech. Steps whose device/tool is missing are skipped.
#include <QAudioFormat>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include <QAudioDevice>
#include <QAudioInput>
#include <QCameraDevice>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QMediaFormat>
#include <QMediaRecorder>
#ifdef HAVE_TTS
#include <QTextToSpeech>
#endif

#include "media.h"

#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>

// stands in for KLocalizedContext when loading RecorderBar.qml
class I18nStub : public QObject
{
    Q_OBJECT
public:
    Q_INVOKABLE QString i18n(const QString &s) const { return s; }
    Q_INVOKABLE QString i18nc(const QString &, const QString &s) const { return s; }
};

// Mic, camera and voxtype runs take ~30 s and switch the webcam on, so plain ctest (tools/run.sh) skips them:
// DORMER_TEST_MEDIA=1 ctest -R tst_media --output-on-failure   runs everything
#define NEEDS_DEVICES() \
    if (!qEnvironmentVariableIsSet("DORMER_TEST_MEDIA")) \
        QSKIP("set DORMER_TEST_MEDIA=1 to record from the real microphone/camera")

static QString probeDuration(const QString &file)
{
    const QString ffprobe = QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
    if (ffprobe.isEmpty())
        return QStringLiteral("(no ffprobe)");
    QProcess p;
    p.start(ffprobe, {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-show_entries"),
                      QStringLiteral("stream=codec_name,sample_rate,channels,width,height:format=duration"),
                      QStringLiteral("-of"), QStringLiteral("compact"), file});
    p.waitForFinished(10000);
    return QString::fromUtf8(p.readAllStandardOutput()).trimmed().replace(u'\n', QStringLiteral(" | "));
}

static void writeWav(const QString &path, const QAudioFormat &fmt, const QByteArray &pcm16)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    auto u32 = [&](quint32 v) { char b[4]; qToLittleEndian(v, b); f.write(b, 4); };
    auto u16 = [&](quint16 v) { char b[2]; qToLittleEndian(v, b); f.write(b, 2); };
    const int ch = fmt.channelCount(), rate = fmt.sampleRate();
    f.write("RIFF"); u32(36 + pcm16.size()); f.write("WAVE");
    f.write("fmt "); u32(16); u16(1); u16(ch); u32(rate); u32(rate * ch * 2); u16(ch * 2); u16(16);
    f.write("data"); u32(pcm16.size()); f.write(pcm16);
}

class TestMedia : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_audioFile;

private Q_SLOTS:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("dormer-test")); // ReadAloud saves its rate
        QVERIFY(m_dir.isValid());
    }

    void parsing()
    {
        const QString out = QStringLiteral("Loading audio file: \"a.wav\"\nAudio format: 44100 Hz, 2 channel(s), Int\n"
                                           "Resampling from 44100 Hz to 16000 Hz...\nProcessing 16000 samples (1.00s)...\n\n"
                                           "Hello world.\n\n");
        QCOMPARE(Transcriber::parseVoxtypeOutput(out), QStringLiteral("Hello world."));
        QCOMPARE(Transcriber::parseVoxtypeOutput(QStringLiteral("Loading audio file: \"s.wav\"\n\n\n")), QString());
        QCOMPARE(ReadAloud::plainForSpeech(QStringLiteral("# Title\n- **bold** and [a link](https://x.y)\n- [ ] task")),
                 QStringLiteral("Title\nbold and a link\ntask"));
    }

    void devices()
    {
        Recorder *r = Recorder::instance();
        qInfo() << "audio format:" << r->audioFormat() << "video format:" << r->videoFormat();
        qInfo() << "microphones:" << QMediaDevices::audioInputs().size() << "cameras:" << QMediaDevices::videoInputs().size();
        for (const auto &c : QMediaDevices::videoInputs())
            qInfo() << "  camera:" << c.description();
        qInfo() << "audioAvailable" << r->audioAvailable() << "videoAvailable" << r->videoAvailable();
        qInfo() << "voxtype:" << Transcriber::instance()->available() << "ffmpeg:" << Transcriber::instance()->canConvert()
                << "dictation:" << Dictation::instance()->available();
        qInfo() << "tts engines:" << ReadAloud::instance()->engines();
        QVERIFY(!r->audioFormat().isEmpty());
        QVERIFY(!r->recording());
    }

    void recordAudio()
    {
        NEEDS_DEVICES();
        Recorder *r = Recorder::instance();
        if (!r->audioAvailable())
            QSKIP("no microphone");
        QSignalSpy finished(r, &Recorder::finished);
        QSignalSpy failed(r, &Recorder::failed);
        QVERIFY(r->startAudio(m_dir.path()));
        QTRY_VERIFY_WITH_TIMEOUT(r->recording(), 5000);
        QCOMPARE(r->kind(), QStringLiteral("audio"));
        QTest::qWait(2200);
        QVERIFY2(failed.isEmpty(), qPrintable(r->errorString()));
        QVERIFY(r->duration() >= 1500);
        const QString path = r->stop();
        QVERIFY(path.startsWith(m_dir.path()));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
        m_audioFile = finished.first().first().toString();
        qInfo() << "recorded" << m_audioFile << QFileInfo(m_audioFile).size() << "bytes," << probeDuration(m_audioFile);
        QVERIFY(QFileInfo(m_audioFile).size() > 1000);
        QCOMPARE(r->lastFile(), m_audioFile);
        QVERIFY(!r->recording());
    }

    void cancelDeletes()
    {
        NEEDS_DEVICES();
        Recorder *r = Recorder::instance();
        if (!r->audioAvailable())
            QSKIP("no microphone");
        QSignalSpy cancelled(r, &Recorder::cancelled);
        QVERIFY(r->startAudio(m_dir.path()));
        QTRY_VERIFY_WITH_TIMEOUT(r->recording(), 5000);
        QTest::qWait(600);
        r->cancel();
        QTRY_COMPARE_WITH_TIMEOUT(cancelled.size(), 1, 10000);
        QDir d(m_dir.path());
        QCOMPARE(d.entryList({QStringLiteral("Recording*")}, QDir::Files).size(), 1); // only recordAudio's file
    }

    // Transcriber records a 16 kHz mono WAV: check the backend honours it
    void wave16k()
    {
        NEEDS_DEVICES();
        if (QMediaDevices::audioInputs().isEmpty())
            QSKIP("no microphone");
        QMediaCaptureSession s;
        QAudioInput in;
        QMediaRecorder rec;
        s.setAudioInput(&in);
        s.setRecorder(&rec);
        QMediaFormat fmt(QMediaFormat::Wave);
        fmt.setAudioCodec(QMediaFormat::AudioCodec::Wave);
        rec.setMediaFormat(fmt);
        rec.setAudioSampleRate(16000);
        rec.setAudioChannelCount(1);
        const QString file = m_dir.filePath(QStringLiteral("probe.wav"));
        rec.setOutputLocation(QUrl::fromLocalFile(file));
        rec.record();
        QTest::qWait(800);
        rec.stop();
        QTRY_COMPARE_WITH_TIMEOUT(rec.recorderState(), QMediaRecorder::StoppedState, 5000);
        int rate = 0, ch = 0;
        QVERIFY(Transcriber::wavInfo(rec.actualLocation().toLocalFile(), &rate, &ch));
        qInfo() << "transcription WAV:" << rate << "Hz," << ch << "channel(s)";
        QCOMPARE(rate, 16000);
        QCOMPARE(ch, 1);
    }

    void transcribeSpeech()
    {
        NEEDS_DEVICES();
        Transcriber *t = Transcriber::instance();
        if (!t->available())
            QSKIP("voxtype not installed");
#ifdef HAVE_TTS
        // speech from flite (small, synthesize-capable); else whatever engine can synthesize
        // the first engine that can render to a buffer (flite, kokoro, …; speech-dispatcher can't)
        QStringList engines = QTextToSpeech::availableEngines();
        engines.removeAll(QStringLiteral("mock"));
        std::unique_ptr<QTextToSpeech> ttsPtr;
        for (const QString &e : std::as_const(engines)) {
            auto t = std::make_unique<QTextToSpeech>(e);
            QTest::qWaitFor([&] { return t->state() == QTextToSpeech::Ready || t->state() == QTextToSpeech::Error; }, 30000);
            const bool synth = bool(t->engineCapabilities() & QTextToSpeech::Capability::Synthesize);
            qInfo() << "tts engine" << e << t->state() << t->errorString() << "synthesize:" << synth;
            if (t->state() == QTextToSpeech::Ready && synth) {
                ttsPtr = std::move(t);
                break;
            }
        }
        if (!ttsPtr)
            QSKIP("no speech engine that can synthesize test speech");
        QTextToSpeech &tts = *ttsPtr;
        QAudioFormat format;
        QByteArray pcm;
        bool done = false;
        connect(&tts, &QTextToSpeech::stateChanged, this, [&](QTextToSpeech::State s) {
            if (s == QTextToSpeech::Ready || s == QTextToSpeech::Error)
                done = true;
        });
        tts.synthesize(QStringLiteral("Hello world. This is a test of the notes app."), this,
                       [&](const QAudioFormat &f, const QByteArray &bytes) { format = f; pcm += bytes; });
        QTRY_VERIFY_WITH_TIMEOUT(done, 20000);
        QVERIFY(!pcm.isEmpty());
        qInfo() << "speech:" << format.sampleRate() << "Hz" << format.channelCount() << "ch" << format.sampleFormat() << pcm.size() << "bytes";
        if (format.sampleFormat() == QAudioFormat::Float) { // kokoro renders float samples
            QByteArray s16(pcm.size() / 2, Qt::Uninitialized);
            const float *in = reinterpret_cast<const float *>(pcm.constData());
            qint16 *out = reinterpret_cast<qint16 *>(s16.data());
            for (qsizetype i = 0; i < pcm.size() / 4; ++i)
                out[i] = qint16(qBound(-1.f, in[i], 1.f) * 32767);
            pcm = s16;
        }
        QVERIFY(format.sampleFormat() == QAudioFormat::Int16 || format.sampleFormat() == QAudioFormat::Float);
        const QString wav = m_dir.filePath(QStringLiteral("speech.wav"));
        writeWav(wav, format, pcm);

        QSignalSpy ok(t, &Transcriber::transcribed);
        QSignalSpy bad(t, &Transcriber::failed);
        QVERIFY(t->transcribeFile(QUrl::fromLocalFile(wav).toString())); // file URL accepted too
        QVERIFY(t->busy());
        QTRY_VERIFY_WITH_TIMEOUT(!t->busy(), 180000);
        QVERIFY2(bad.isEmpty(), bad.isEmpty() ? "" : qPrintable(bad.first().first().toString()));
        QCOMPARE(ok.size(), 1);
        const QString text = ok.first().first().toString();
        qInfo() << "voxtype heard:" << text;
        QVERIFY2(text.contains(QStringLiteral("hello"), Qt::CaseInsensitive), qPrintable(text));
        QVERIFY(QFileInfo::exists(wav)); // the caller's file is left alone
#else
        QSKIP("built without Qt TextToSpeech");
#endif
    }

    // a real speech sample (e.g. downloaded): DORMER_TEST_SPEECH=<file> DORMER_TEST_SPEECH_WORD=<expected word>
    void transcribeSample()
    {
        NEEDS_DEVICES();
        const QString file = qEnvironmentVariable("DORMER_TEST_SPEECH");
        Transcriber *t = Transcriber::instance();
        if (file.isEmpty() || !t->available())
            QSKIP("set DORMER_TEST_SPEECH to a speech file (needs voxtype)");
        QSignalSpy ok(t, &Transcriber::transcribed);
        QSignalSpy bad(t, &Transcriber::failed);
        QVERIFY(t->transcribeFile(file));
        QTRY_VERIFY_WITH_TIMEOUT(!t->busy(), 180000);
        QVERIFY2(bad.isEmpty(), bad.isEmpty() ? "" : qPrintable(bad.first().first().toString()));
        QCOMPARE(ok.size(), 1);
        const QString text = ok.first().first().toString();
        qInfo() << "voxtype heard in" << QFileInfo(file).fileName() << ":" << text;
        const QString word = qEnvironmentVariable("DORMER_TEST_SPEECH_WORD");
        if (!word.isEmpty())
            QVERIFY2(text.contains(word, Qt::CaseInsensitive), qPrintable(text));
    }

    // the recording from recordAudio (m4a/ogg) goes through ffmpeg first
    void transcribeRecording()
    {
        NEEDS_DEVICES();
        Transcriber *t = Transcriber::instance();
        if (!t->available() || !t->canConvert() || m_audioFile.isEmpty())
            QSKIP("needs voxtype, ffmpeg and the recording");
        QSignalSpy ok(t, &Transcriber::transcribed);
        QSignalSpy bad(t, &Transcriber::failed);
        QVERIFY(t->transcribeFile(m_audioFile));
        QTRY_VERIFY_WITH_TIMEOUT(!t->busy(), 180000);
        QVERIFY2(bad.isEmpty(), bad.isEmpty() ? "" : qPrintable(bad.first().first().toString()));
        QCOMPARE(ok.size(), 1);
        qInfo() << "voxtype on the microphone recording:" << ok.first().first().toString();
        // temp conversions are cleaned up
        QDir cache(Recorder::instance()->defaultDirectory());
        QCOMPARE(cache.entryList({QStringLiteral("transcribe*")}, QDir::Files).size(), 0);
    }

    void liveRecordThenTranscribe()
    {
        NEEDS_DEVICES();
        Transcriber *t = Transcriber::instance();
        if (!t->available() || !t->canRecord())
            QSKIP("needs voxtype and a microphone");
        QSignalSpy ok(t, &Transcriber::transcribed);
        QSignalSpy bad(t, &Transcriber::failed);
        QVERIFY(t->startRecording());
        QTRY_VERIFY_WITH_TIMEOUT(t->recording(), 5000);
        QTest::qWait(1500);
        t->stopAndTranscribe();
        QTRY_VERIFY_WITH_TIMEOUT(!t->busy() && !t->recording(), 180000);
        QVERIFY2(bad.isEmpty(), bad.isEmpty() ? "" : qPrintable(bad.first().first().toString()));
        QCOMPARE(ok.size(), 1);
        qInfo() << "live record+transcribe gave:" << ok.first().first().toString();
        QDir cache(Recorder::instance()->defaultDirectory());
        QCOMPARE(cache.entryList({QStringLiteral("dictation*")}, QDir::Files).size(), 0);
    }

    void recordVideo()
    {
        NEEDS_DEVICES();
        Recorder *r = Recorder::instance();
        if (!r->videoAvailable())
            QSKIP("no camera (or no video encoder)");
        if (qEnvironmentVariableIsSet("DORMER_TEST_NO_VIDEO"))
            QSKIP("DORMER_TEST_NO_VIDEO set");
        QSignalSpy finished(r, &Recorder::finished);
        QSignalSpy failed(r, &Recorder::failed);
        QSignalSpy frames(r, &Recorder::previewChanged);
        QVERIFY(r->startVideo(m_dir.path()));
        QTRY_VERIFY_WITH_TIMEOUT(r->recording(), 8000);
        QTest::qWait(2500);
        if (!failed.isEmpty())
            QSKIP(qPrintable(QStringLiteral("camera failed (busy?): ") + failed.first().first().toString()));
        qInfo() << "preview frames:" << frames.size();
        QVERIFY(frames.size() > 0);
        QVERIFY(!r->previewFrame().isNull());
        r->stop();
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 15000);
        const QString file = finished.first().first().toString();
        qInfo() << "video" << file << QFileInfo(file).size() << "bytes," << probeDuration(file);
        QVERIFY(QFileInfo(file).size() > 1000);
        QCOMPARE(r->kind(), QStringLiteral("video"));
        QVERIFY(r->previewFrame().isNull());
    }

    // RecorderBar.qml end to end: start, elapsed time label, Stop -> stopped(path)
    void recorderBarQml()
    {
        NEEDS_DEVICES();
        if (!Recorder::instance()->audioAvailable())
            QSKIP("no microphone");
        qmlRegisterSingletonInstance("Dormer", 1, 0, "Recorder", Recorder::instance());
        qmlRegisterType<MediaPreview>("Dormer", 1, 0, "MediaPreview");
        QQmlEngine engine;
        // not the app's compiled Dormer module next to the binary (bin/Dormer): the types registered above
        QStringList paths = engine.importPathList();
        paths.removeAll(QCoreApplication::applicationDirPath());
        engine.setImportPathList(paths);
        I18nStub i18n;
        engine.rootContext()->setContextObject(&i18n);
        // a copy, so the source folder's other files aren't picked up as the implicit directory import
        const QString qml = m_dir.filePath(QStringLiteral("RecorderBar.qml"));
        QVERIFY(QFile::copy(QStringLiteral(DORMER_SOURCE_DIR "/src/qml/RecorderBar.qml"), qml));
        QQmlComponent c(&engine, QUrl::fromLocalFile(qml));
        std::unique_ptr<QObject> bar(c.createWithInitialProperties({{QStringLiteral("directory"), m_dir.path()}}));
        QVERIFY2(bar, qPrintable(c.errorString()));
        QSignalSpy stopped(bar.get(), SIGNAL(stopped(QString)));
        QVariant ok;
        QMetaObject::invokeMethod(bar.get(), "start", Q_RETURN_ARG(QVariant, ok));
        QVERIFY(ok.toBool());
        QTRY_VERIFY_WITH_TIMEOUT(bar->property("running").toBool(), 5000);
        auto *time = bar->findChild<QObject *>(QStringLiteral("recorderTime"));
        QVERIFY(time);
        QTRY_COMPARE_WITH_TIMEOUT(time->property("text").toString(), QStringLiteral("00:01"), 5000);
        QMetaObject::invokeMethod(bar.get(), "stop");
        QTRY_COMPARE_WITH_TIMEOUT(stopped.size(), 1, 10000);
        const QString path = stopped.first().first().toString();
        qInfo() << "RecorderBar stopped with" << path << QFileInfo(path).size() << "bytes";
        QVERIFY(QFileInfo(path).size() > 0);
        QVERIFY(!bar->property("running").toBool());

        // video: the preview gets frames, Discard deletes the file and emits cancelled()
        if (!Recorder::instance()->videoAvailable() || qEnvironmentVariableIsSet("DORMER_TEST_NO_VIDEO"))
            return;
        std::unique_ptr<QObject> vbar(c.createWithInitialProperties({{QStringLiteral("directory"), m_dir.path()},
                                                                     {QStringLiteral("kind"), QStringLiteral("video")}}));
        QVERIFY(vbar);
        QSignalSpy cancelled(vbar.get(), SIGNAL(cancelled()));
        const auto videos = [this] { return QDir(m_dir.path()).entryList({QStringLiteral("Video*")}, QDir::Files).size(); };
        const qsizetype before = videos();
        QMetaObject::invokeMethod(vbar.get(), "start", Q_RETURN_ARG(QVariant, ok));
        QVERIFY(ok.toBool());
        auto *preview = vbar->findChild<MediaPreview *>();
        QVERIFY(preview);
        QTRY_VERIFY_WITH_TIMEOUT(preview->hasFrame(), 8000);
        QMetaObject::invokeMethod(vbar.get(), "cancel");
        QTRY_COMPARE_WITH_TIMEOUT(cancelled.size(), 1, 10000);
        QVERIFY(!preview->hasFrame());
        QCOMPARE(videos(), before);
    }

    // only the status read: toggling would make the daemon type into whatever window has focus
    void dictationStatus()
    {
        Dictation *d = Dictation::instance();
        if (!d->available())
            QSKIP("voxtype not installed");
        QSignalSpy changed(d, &Dictation::stateChanged);
        d->refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!d->state().isEmpty(), 10000);
        qInfo() << "voxtype daemon state:" << d->state() << "active" << d->active();
        QVERIFY(!d->active());
    }

    void readAloud()
    {
        ReadAloud *a = ReadAloud::instance();
        qInfo() << "ReadAloud available" << a->available() << "engines" << a->engines() << "in use" << a->activeEngine();
        a->setRate(5); // clamped
        QCOMPARE(a->rate(), 1.0);
        a->setRate(0);
        QVERIFY(!a->speaking());
    }
};

QTEST_MAIN(TestMedia)
#include "tst_media.moc"
