#include "routing/RecordedVoice.h"
#include "fixtures/MapDownloadFixtures.h"
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class RecordedVoiceTest : public QObject
{
    Q_OBJECT
private slots:
    void boundedEvaluationAndConfinedClips();
    void playsLocalAudioQueue();
};

void RecordedVoiceTest::boundedEvaluationAndConfinedClips()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("en_0.voice.zip"));
    const auto make = [&](const QByteArray &body) {
        return writeFile(path, archiveBytes({{"en_tts.js", body}, {"left.ogg", "audio"}}));
    };
    RecordedVoice voice(directory.path());
    QVERIFY(make("function setMode(m){} function setMetricConst(m){} "
                 "function turn(d,n,s){return d==='left'&&n===30?'left.ogg delay_10 left.ogg':'';}"));
    QCOMPARE(voice.providers(), QStringList{QStringLiteral("en_0.voice.zip")});
    QVERIFY(voice.turn(QStringLiteral("en_0.voice.zip"), QStringLiteral("left"), 30, false, QStringLiteral("km-m")));
    voice.stop();
    QVERIFY(!voice.turn(QStringLiteral("../en_0.voice.zip"), QStringLiteral("left"), 30, false, QStringLiteral("km-m")));
    QVERIFY(make("function setMode(m){} function setMetricConst(m){} function turn(){return '../left.ogg';}"));
    QVERIFY(!voice.turn(QStringLiteral("en_0.voice.zip"), QStringLiteral("left"), 30, false, QStringLiteral("km-m")));
    QVERIFY(make("function setMode(m){} function setMetricConst(m){} function turn(){return 'delay_999999 left.ogg';}"));
    QVERIFY(!voice.turn(QStringLiteral("en_0.voice.zip"), QStringLiteral("left"), 30, false, QStringLiteral("km-m")));
    QVERIFY(make("while(true){}"));
    QElapsedTimer elapsed;
    elapsed.start();
    QVERIFY(!voice.turn(QStringLiteral("en_0.voice.zip"), QStringLiteral("left"), 30, false, QStringLiteral("km-m")));
    QVERIFY(elapsed.elapsed() < 2000);
}

void RecordedVoiceTest::playsLocalAudioQueue()
{
    using namespace MapDownloadFixtures;
    const auto fixture = qEnvironmentVariable("OSMLIN_VOICE_TEST_OGG");
    QVERIFY2(!fixture.isEmpty(), "OSMLIN_VOICE_TEST_OGG must name a generated Ogg fixture");
    QFile input(fixture);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto audio = input.readAll();
    QVERIFY(!audio.isEmpty());
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(QStringLiteral("en_0.voice.zip")),
        archiveBytes({{"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                                  "function turn(){return 'left.ogg delay_10 left.ogg';}"},
                      {"left.ogg", audio}})));
    RecordedVoice voice(directory.path());
    QSignalSpy started(&voice, &RecordedVoice::clipStarted);
    QSignalSpy finished(&voice, &RecordedVoice::queueFinished);
    QVERIFY(voice.turn(QStringLiteral("en_0.voice.zip"), QStringLiteral("left"), 30, false, QStringLiteral("km-m")));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
    QCOMPARE(started.size(), 2);
}

QTEST_MAIN(RecordedVoiceTest)
#include "RecordedVoiceTest.moc"
