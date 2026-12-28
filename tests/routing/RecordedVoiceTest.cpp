#include "routing/announcements/RecordedVoice.h"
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
    void reportsInvalidPlayback();
    void commandSequences();
    void exitArguments();
    void distanceUnits();
    void legacyExitSequence();
    void realEnglishSequences();
    void queuesStableBatchesAndCancels();
    void retriesMissingPackageWhileQueued();
    void rendersDeferredFallback();
    void fallbackReentrancyPreservesQueue();
};

void RecordedVoiceTest::retriesMissingPackageWhileQueued()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto package = [&](const char *name, const QByteArray &contents) {
        return writeFile(directory.filePath(QString::fromLatin1(name) + QStringLiteral("_0.voice.zip")),
                         archiveBytes({{QByteArray(name) + "_tts.js",
                                        "function setMode(m){} function setMetricConst(m){} "
                                        "function turn(){return 'same.ogg';}"},
                                       {"same.ogg", contents}}));
    };
    QVERIFY(package("en", "first"));
    RecordedVoice voice(directory.path());
    QStringList paths;
    QStringList spoken;
    voice.setPlaybackForTest([&](const QString &path) { paths.append(path); }, [] {});
    const QVariantList command{QVariantMap{{QStringLiteral("name"), QStringLiteral("turn")},
                                           {QStringLiteral("args"), QVariantList{QStringLiteral("left"), 30, QVariantMap{}}}}};
    const auto send = [&](const QString &provider, const QString &text) {
        voice.dispatchCommandsOrSpeak(provider, false, false, UnitFormatter::KilometersMeters,
                                      command, text, [&](const QString &value) { spoken.append(value); });
    };
    send(QStringLiteral("recorded:en_0.voice.zip"), QStringLiteral("first"));
    QCOMPARE(paths.size(), 1);
    send(QStringLiteral("recorded:fr_0.voice.zip"), QStringLiteral("missing"));
    QCOMPARE(spoken, QStringList{QStringLiteral("missing")});
    QCOMPARE(paths.size(), 1);
    QVERIFY(package("fr", "retried"));
    send(QStringLiteral("recorded:fr_0.voice.zip"), QStringLiteral("retry"));
    QCOMPARE(paths.size(), 1);
    QFile first(paths.first());
    QVERIFY(first.open(QIODevice::ReadOnly));
    QCOMPARE(first.readAll(), QByteArray("first"));
    voice.completePlaybackForTest(true, voice.playbackGenerationForTest());
    QCOMPARE(paths.size(), 2);
    QFile retried(paths.last());
    QVERIFY(retried.open(QIODevice::ReadOnly));
    QCOMPARE(retried.readAll(), QByteArray("retried"));
    voice.completePlaybackForTest(true, voice.playbackGenerationForTest());
    QCOMPARE(spoken, QStringList{QStringLiteral("missing")});
}

void RecordedVoiceTest::fallbackReentrancyPreservesQueue()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(QStringLiteral("en_0.voice.zip")), archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} function turn(){return 'x.ogg';}"},
        {"x.ogg", "audio"}})));
    RecordedVoice voice(directory.path());
    QStringList events;
    voice.setPlaybackForTest([&](const QString &) { events.append(QStringLiteral("start")); }, [] {});
    const QVariantList command{QVariantMap{{QStringLiteral("name"), QStringLiteral("turn")},
                                           {QStringLiteral("args"), QVariantList{QStringLiteral("left"), 30, QVariantMap{}}}}};
    const auto send = [&](const QString &text, const std::function<void(const QString &)> &speak) {
        voice.dispatchCommandsOrSpeak(QStringLiteral("recorded:en_0.voice.zip"), false, false,
                                      UnitFormatter::KilometersMeters, command, text, speak);
    };
    send(QStringLiteral("first"), [&](const QString &) {
        events.append(QStringLiteral("fallback-enter"));
        send(QStringLiteral("third"), [](const QString &) {});
        events.append(QStringLiteral("fallback-exit"));
    });
    send(QStringLiteral("second"), [](const QString &) {});
    voice.completePlaybackForTest(false, voice.playbackGenerationForTest());
    QCOMPARE(events, (QStringList{QStringLiteral("start"), QStringLiteral("fallback-enter"),
                                  QStringLiteral("fallback-exit"), QStringLiteral("start")}));
    voice.completePlaybackForTest(true, voice.playbackGenerationForTest());
    QCOMPARE(events.size(), 5);
    voice.completePlaybackForTest(true, voice.playbackGenerationForTest());

    events.clear();
    send(QStringLiteral("cancel"), [&](const QString &) {
        events.append(QStringLiteral("fallback-enter"));
        voice.stop();
        send(QStringLiteral("replacement"), [](const QString &) {});
        events.append(QStringLiteral("fallback-exit"));
    });
    send(QStringLiteral("discarded"), [](const QString &) {});
    voice.completePlaybackForTest(false, voice.playbackGenerationForTest());
    QCOMPARE(events, (QStringList{QStringLiteral("start"), QStringLiteral("fallback-enter"),
                                  QStringLiteral("start"), QStringLiteral("fallback-exit")}));
    voice.completePlaybackForTest(true, voice.playbackGenerationForTest());
    QCOMPARE(events.size(), 4);
}

void RecordedVoiceTest::rendersDeferredFallback()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(QStringLiteral("en_0.voice.zip")), archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} function turn(){return 'x.ogg';}"},
        {"x.ogg", "audio"}})));
    RecordedVoice voice(directory.path());
    voice.setPlaybackForTest([](const QString &) {}, [] {});
    const QVariantList command{QVariantMap{{QStringLiteral("name"), QStringLiteral("turn")},
                                           {QStringLiteral("args"), QVariantList{QStringLiteral("left"), 30, QVariantMap{}}}}};
    QString road = QStringLiteral("First Road");
    QString locale = QStringLiteral("en");
    QStringList spoken;
    const auto enqueue = [&] {
        const QString snapshot = road;
        voice.dispatchCommandsOrSpeak(QStringLiteral("recorded:en_0.voice.zip"), false, false,
                                      UnitFormatter::KilometersMeters, command,
                                      [snapshot, &locale] { return locale + QLatin1Char(':') + snapshot; },
                                      [&](const QString &text) { spoken.append(text); });
    };
    enqueue();
    const auto old = voice.playbackGenerationForTest();
    road = QStringLiteral("Second Road");
    locale = QStringLiteral("fr");
    voice.completePlaybackForTest(false, old);
    QCOMPARE(spoken, QStringList{QStringLiteral("fr:First Road")});
    enqueue();
    const auto cancelled = voice.playbackGenerationForTest();
    voice.stop();
    voice.completePlaybackForTest(false, cancelled);
    QCOMPARE(spoken.size(), 1);
}

void RecordedVoiceTest::queuesStableBatchesAndCancels()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto package = [&](const char *name, const QByteArray &contents) {
        const auto scriptName = QByteArray(name) + "_tts.js";
        const auto zipName = QString::fromLatin1(name) + QStringLiteral("_0.voice.zip");
        return writeFile(directory.filePath(zipName), archiveBytes({
            {scriptName, "function setMode(m){} function setMetricConst(m){} "
                         "function turn(){return 'same.ogg';}"},
            {"same.ogg", contents}}));
    };
    QVERIFY(package("en", "first"));
    QVERIFY(package("fr", "second"));
    RecordedVoice voice(directory.path());
    QStringList paths;
    int stops = 0;
    voice.setPlaybackForTest([&](const QString &path) { paths.append(path); }, [&] { ++stops; });
    const auto cmd = QVariantList{QVariantMap{{QStringLiteral("name"), QStringLiteral("turn")},
                                             {QStringLiteral("args"), QVariantList{QStringLiteral("left"), 30, QVariantMap{}}}}};
    QStringList fallbacks;
    const auto send = [&](const QString &provider, const QString &text) {
        voice.dispatchCommandsOrSpeak(provider, false, false, UnitFormatter::KilometersMeters,
                                      cmd, text, [&](const QString &s) { fallbacks.append(s); });
    };
    send(QStringLiteral("recorded:en_0.voice.zip"), QStringLiteral("first text"));
    QCOMPARE(paths.size(), 1);
    QFile first(paths.first());
    QVERIFY(first.open(QIODevice::ReadOnly));
    QCOMPARE(first.readAll(), QByteArray("first"));
    send(QStringLiteral("recorded:fr_0.voice.zip"), QStringLiteral("second text"));
    QCOMPARE(paths.size(), 1);
    QVERIFY(!voice.turn(QStringLiteral("missing_0.voice.zip"), QStringLiteral("left"), 30, false, QStringLiteral("km-m")));
    QCOMPARE(paths.size(), 1);
    first.seek(0);
    QCOMPARE(first.readAll(), QByteArray("first"));
    first.close();
    const auto firstGeneration = voice.playbackGenerationForTest();
    voice.completePlaybackForTest(true, firstGeneration);
    QCOMPARE(paths.size(), 2);
    QFile second(paths.last());
    QVERIFY(second.open(QIODevice::ReadOnly));
    QCOMPARE(second.readAll(), QByteArray("second"));
    second.close();
    const auto secondGeneration = voice.playbackGenerationForTest();
    voice.completePlaybackForTest(false, firstGeneration); // late error from first clip
    QCOMPARE(fallbacks.size(), 0);
    voice.completePlaybackForTest(false, secondGeneration);
    QCOMPARE(fallbacks, QStringList{QStringLiteral("second text")});
    send(QStringLiteral("recorded:en_0.voice.zip"), QStringLiteral("cancelled"));
    send(QStringLiteral("recorded:fr_0.voice.zip"), QStringLiteral("also cancelled"));
    const auto cancelledGeneration = voice.playbackGenerationForTest();
    voice.stop();
    QCOMPARE(stops, 1);
    voice.completePlaybackForTest(false, cancelledGeneration);
    QCOMPARE(fallbacks, QStringList{QStringLiteral("second text")});
    QCOMPARE(paths.size(), 3);
    // The production provider-change handler calls stop before a new provider.
    send(QStringLiteral("recorded:fr_0.voice.zip"), QStringLiteral("new provider"));
    QCOMPARE(paths.size(), 4);
    voice.completePlaybackForTest(false, cancelledGeneration); // old provider late failure
    QCOMPARE(fallbacks, QStringList{QStringLiteral("second text")});
    voice.completePlaybackForTest(true, voice.playbackGenerationForTest());
}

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
    // A valid script for another voice must not satisfy this provider.
    QVERIFY(writeFile(path, archiveBytes({
        {"fr_tts.js", "function setMode(m){} function setMetricConst(m){} function turn(){return 'left.ogg';}"},
        {"left.ogg", "audio"}})));
    QVERIFY(!voice.turn(QStringLiteral("en_0.voice.zip"), QStringLiteral("left"), 30, false, QStringLiteral("km-m")));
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
    QFile input(QStringLiteral(OSMLIN_VOICE_TEST_OGG));
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto audio = input.readAll();
    QVERIFY(!audio.isEmpty());
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(QStringLiteral("en_0.voice.zip")),
        archiveBytes({{"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                                  "function turn(){return 'left.ogg delay_10 left.ogg';}"},
                      {"left.ogg", audio}, {".nomedia", ""}})));
    RecordedVoice voice(directory.path());
    QSignalSpy started(&voice, &RecordedVoice::clipStarted);
    QSignalSpy finished(&voice, &RecordedVoice::queueFinished);
    QVERIFY(voice.turn(QStringLiteral("en_0.voice.zip"), QStringLiteral("left"), 30, false, QStringLiteral("km-m")));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
    QCOMPARE(started.size(), 2);
}

void RecordedVoiceTest::reportsInvalidPlayback()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(QStringLiteral("en_0.voice.zip")),
        archiveBytes({{"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                                  "function turn(){return 'left.ogg';}"},
                      {"left.ogg", "not an audio file"}})));
    RecordedVoice voice(directory.path());
    QSignalSpy failure(&voice, &RecordedVoice::playbackFailed);
    QSignalSpy finished(&voice, &RecordedVoice::clipFinished);
    QVERIFY(voice.dispatchTurn(QStringLiteral("recorded:en_0.voice.zip"), false, false,
                               UnitFormatter::KilometersMeters, QStringLiteral("left"), 30, false));
    QTRY_COMPARE_WITH_TIMEOUT(failure.size(), 1, 10000);
    QCOMPARE(finished.size(), 0);
}

void RecordedVoiceTest::commandSequences()
{
    using namespace MapDownloadFixtures;
    QFile input(QStringLiteral(OSMLIN_VOICE_TEST_OGG));
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto audio = input.readAll();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("en_0.voice.zip"));
    QVERIFY(writeFile(path, archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                      "function turn(d,n,s){return 'a.ogg';} function then(){return 'b.ogg';} "
                      "function bear_left(s){return 'c.ogg';} function attention(t){return t==='STOP'?'a.ogg':'b.ogg';} "
                      "function speed_alarm(limit,speed){return ''+limit;} "
                      "function go_ahead(){return 'a.ogg';} "
                      "function and_arrive_waypoint(){return 'b.ogg';} "
                      "function reached_waypoint(){return 'missing.ogg';} "
                      "function and_arrive_favorite(){return 'b.ogg';} "
                      "function reached_favorite(){return 'missing.ogg';} "
                      "function and_arrive_poi(){return 'b.ogg';} "
                      "function reached_poi(){return 'missing.ogg';}"},
        {"a.ogg", audio}, {"b.ogg", audio}, {"c.ogg", audio}, {"31.ogg", audio}})));
    RecordedVoice voice(directory.path());
    const auto cmd = [](const QString &name, const QVariantList &args = {}) -> QVariant {
        return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("args"), args}};
    };
    const auto call = [&](const QVariantList &items) {
        return voice.dispatchCommands(QStringLiteral("recorded:en_0.voice.zip"), false, false,
                                      UnitFormatter::KilometersMeters, items);
    };
    QSignalSpy started(&voice, &RecordedVoice::clipStarted);
    QSignalSpy finished(&voice, &RecordedVoice::clipFinished);
    QSignalSpy failed(&voice, &RecordedVoice::playbackFailed);
    QSignalSpy done(&voice, &RecordedVoice::queueFinished);
    QVERIFY(call({cmd("turn", {"left", 100, QVariantMap{}}), cmd("then"), cmd("bear_left", {QVariantMap{}})}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
    QCOMPARE(finished.size(), 3);
    QCOMPARE(failed.size(), 0);
    QCOMPARE(started.at(0).at(0).toString(), QStringLiteral("a.ogg"));
    QCOMPARE(started.at(1).at(0).toString(), QStringLiteral("b.ogg"));
    QCOMPARE(started.at(2).at(0).toString(), QStringLiteral("c.ogg"));
    QVERIFY(!call({cmd("turn", {"left", 100, QVariantMap{}}), cmd("missing")}));
    QCOMPARE(started.size(), 3);
    QVERIFY(call({cmd("take_exit", {"left", 100, "12", 12, QVariantMap{}})}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 10000);
    QVERIFY(call({cmd("attention", {"STOP"})}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 3, 10000);
    QVERIFY(!call({cmd("attention", {"UNKNOWN"})}));
    QVERIFY(!voice.dispatchCommands(QStringLiteral("recorded:en_0.voice.zip"), true, false,
                                    UnitFormatter::KilometersMeters, {cmd("attention", {"STOP"})}));
    QVERIFY(call({cmd("speed_alarm", {31, 70.0 / 3.6})}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 4, 10000);
    QCOMPARE(started.last().at(0).toString(), QStringLiteral("31.ogg"));
    const auto startedCount = started.size();
    QVERIFY(!call({cmd("speed_alarm", {50, 70.0 / 3.6})}));
    QCOMPARE(started.size(), startedCount);
    QVERIFY(call({cmd("go_ahead", {50, QVariantMap{}}), cmd("and_arrive_waypoint", {"Rest"})}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 5, 10000);
    const auto afterWaypoint = started.size();
    QVERIFY(!call({cmd("reached_waypoint", {"Rest"})}));
    QCOMPARE(started.size(), afterWaypoint);
    QVERIFY(call({cmd("go_ahead", {50, QVariantMap{}}), cmd("and_arrive_favorite", {"Rest"})}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 6, 10000);
    const auto afterFavorite = started.size();
    QVERIFY(!call({cmd("reached_favorite", {"Rest"})}));
    QCOMPARE(started.size(), afterFavorite);
    QVERIFY(call({cmd("go_ahead", {50, QVariantMap{}}), cmd("and_arrive_poi", {"Cafe"})}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 7, 10000);
    const auto afterPoi = started.size();
    QVERIFY(!call({cmd("reached_poi", {"Cafe"})}));
    QCOMPARE(started.size(), afterPoi);
    QVERIFY(call({cmd("go_ahead", {-1, QVariantMap{}}), cmd("then"),
                  cmd("turn", {"right", 50, QVariantMap{}})}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 8, 10000);
    QCOMPARE(started.at(afterPoi).at(0).toString(), QStringLiteral("a.ogg"));
    QCOMPARE(started.at(afterPoi + 1).at(0).toString(), QStringLiteral("b.ogg"));
    QCOMPARE(started.at(afterPoi + 2).at(0).toString(), QStringLiteral("a.ogg"));
    QVERIFY(writeFile(path, archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                      "function go_ahead(d,s){return d===50?'a.ogg':'missing.ogg';} "
                      "function and_arrive_intermediate(n){return n===''?'b.ogg':'missing.ogg';}"},
        {"a.ogg", audio}, {"b.ogg", audio}})));
    const auto beforeIntermediate = started.size();
    const QVariantList intermediate{cmd("go_ahead", {50, QVariantMap{}}),
                                     cmd("and_arrive_intermediate", {QString()})};
    QStringList spoken;
    const auto speak = [&](const QString &text) { spoken.append(text); };
    const auto descriptive = QStringLiteral("Continue to the intermediate destination.");
    voice.dispatchCommandsOrSpeak(QStringLiteral("recorded:en_0.voice.zip"), false, false,
                                  UnitFormatter::KilometersMeters, intermediate, descriptive, speak);
    QVERIFY(spoken.isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 9, 10000);
    QCOMPARE(started.size(), beforeIntermediate + 2);
    QCOMPARE(started.at(beforeIntermediate).at(0).toString(), QStringLiteral("a.ogg"));
    QCOMPARE(started.at(beforeIntermediate + 1).at(0).toString(), QStringLiteral("b.ogg"));
    QVERIFY(writeFile(path, archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                      "function go_ahead(d,s){return 'a.ogg';} "
                      "function and_arrive_intermediate(n){return 'missing.ogg';}"},
        {"a.ogg", audio}})));
    voice.dispatchCommandsOrSpeak(QStringLiteral("recorded:en_0.voice.zip"), false, false,
                                  UnitFormatter::KilometersMeters, intermediate, descriptive, speak);
    QCOMPARE(spoken, QStringList{descriptive});
    QCOMPARE(started.size(), beforeIntermediate + 2);
    QVERIFY(writeFile(path, archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                      "function reached_intermediate(n){return n===''?'a.ogg':'missing.ogg';} "
                      "function reached_destination(n){return n===''?'b.ogg':'missing.ogg';}"},
        {"a.ogg", audio}, {"b.ogg", audio}})));
    const auto beforeArrivals = started.size();
    const QVariantList arrivals{cmd("reached_intermediate", {QString()}),
                                cmd("reached_destination", {QString()})};
    QVERIFY(call(arrivals));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 10, 10000);
    QCOMPARE(started.size(), beforeArrivals + 2);
    QCOMPARE(started.at(beforeArrivals).at(0).toString(), QStringLiteral("a.ogg"));
    QCOMPARE(started.at(beforeArrivals + 1).at(0).toString(), QStringLiteral("b.ogg"));
    QVERIFY(writeFile(path, archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                      "function reached_intermediate(n){return 'a.ogg';} "
                      "function reached_destination(n){return 'missing.ogg';}"},
        {"a.ogg", audio}})));
    QVERIFY(!call(arrivals));
    QCOMPARE(started.size(), beforeArrivals + 2);
    const auto beforeRoundaboutCompletion = done.size();
    QVERIFY(writeFile(path, archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                      "function roundabout(d,a,e,s){return d===-1 && a===137.5 && e===2?'a.ogg':'missing.ogg';}"},
        {"a.ogg", audio}})));
    const auto beforeRoundabout = started.size();
    QVERIFY(call({cmd("roundabout", {-1, 137.5, 2, QVariantMap{}})}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), beforeRoundaboutCompletion + 1, 10000);
    QCOMPARE(started.size(), beforeRoundabout + 1);
    QCOMPARE(started.last().at(0).toString(), QStringLiteral("a.ogg"));
    QVERIFY(!call({cmd("roundabout", {-1, 0, 2, QVariantMap{}})}));
    QCOMPARE(started.size(), beforeRoundabout + 1);
    QVERIFY(writeFile(path, archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                      "function location_lost(){return 'a.ogg';} "
                      "function location_recovered(){return 'b.ogg';}"},
        {"a.ogg", audio}, {"b.ogg", audio}})));
    const auto beforeGps = started.size();
    const auto doneBeforeGps = done.size();
    QVERIFY(call({cmd("location_lost"), cmd("location_recovered")}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), doneBeforeGps + 1, 10000);
    QCOMPARE(started.size(), beforeGps + 2);
    QCOMPARE(started.at(beforeGps).at(0).toString(), QStringLiteral("a.ogg"));
    QCOMPARE(started.at(beforeGps + 1).at(0).toString(), QStringLiteral("b.ogg"));
    QVERIFY(writeFile(path, archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                      "function location_lost(){return 'missing.ogg';}"},
        {"a.ogg", audio}})));
    spoken.clear();
    const auto gpsFallback = QStringLiteral("GPS signal lost.");
    voice.dispatchCommandsOrSpeak(QStringLiteral("recorded:en_0.voice.zip"), false, false,
                                  UnitFormatter::KilometersMeters, {cmd("location_lost")}, gpsFallback, speak);
    QCOMPARE(spoken, QStringList{gpsFallback});
    QCOMPARE(started.size(), beforeGps + 2);
    spoken.clear();
    const auto recoveredFallback = QStringLiteral("GPS signal recovered.");
    voice.dispatchCommandsOrSpeak(QStringLiteral("recorded:en_0.voice.zip"), false, false,
                                  UnitFormatter::KilometersMeters, {cmd("location_recovered")}, recoveredFallback, speak);
    QCOMPARE(spoken, QStringList{recoveredFallback});
    QCOMPARE(started.size(), beforeGps + 2);
    QVERIFY(writeFile(path, archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                      "function turn(){return 'a'.repeat(4096);}"},
        {"a.ogg", audio}})));
    QVERIFY(!call({cmd("turn")}));
}

void RecordedVoiceTest::exitArguments()
{
    using namespace MapDownloadFixtures;
    QFile input(QStringLiteral(OSMLIN_VOICE_TEST_OGG));
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto audio = input.readAll();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("en_0.voice.zip"));
    RecordedVoice voice(directory.path());
    const auto cmd = [](const QString &name, const QVariantList &args = {}) -> QVariant {
        return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("args"), args}};
    };
    const auto call = [&](const QVariantList &items) {
        return voice.dispatchCommands(QStringLiteral("recorded:en_0.voice.zip"), false, false,
                                      UnitFormatter::KilometersMeters, items);
    };
    QSignalSpy started(&voice, &RecordedVoice::clipStarted);
    QSignalSpy done(&voice, &RecordedVoice::queueFinished);
    // A package implementing Android's take_exit receives all five arguments,
    // including the -1 sentinel for an immediate maneuver.
    QVERIFY(writeFile(path, archiveBytes({
        {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                      "function take_exit(t,d,s,n,street){"
                      "if(t!=='left'||s!=='12'||n!==12||street.marker!=='road') return 'missing.ogg';"
                      "return d===100?'a.ogg':d===-1?'b.ogg':'missing.ogg';}"},
        {"a.ogg", audio}, {"b.ogg", audio}})));
    const QVariantMap street{{QStringLiteral("marker"), QStringLiteral("road")}};
    const auto beforeExit = started.size();
    QVERIFY(call({cmd("take_exit", {"left", 100, "12", 12, street})}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
    QVERIFY(call({cmd("take_exit", {"left", -1, "12", 12, street})}));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 10000);
    QCOMPARE(started.at(beforeExit).at(0).toString(), QStringLiteral("a.ogg"));
    QCOMPARE(started.at(beforeExit + 1).at(0).toString(), QStringLiteral("b.ogg"));
    QVERIFY(!call({cmd("take_exit", {"left", 100, "13", 13, street})}));
    QCOMPARE(started.size(), beforeExit + 2);
}

void RecordedVoiceTest::distanceUnits()
{
    using namespace MapDownloadFixtures;
    QFile input(QStringLiteral(OSMLIN_VOICE_TEST_OGG));
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto audio = input.readAll();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("en_0.voice.zip"));
    QVERIFY(writeFile(path, archiveBytes({
        {"en_tts.js", "var unit; function setMode(m){} function setMetricConst(m){unit=m;} "
                      "function go_ahead(){return unit+'.ogg';}"},
        {"km-m.ogg", audio}, {"mi-f.ogg", audio}})));
    RecordedVoice voice(directory.path());
    QSignalSpy started(&voice, &RecordedVoice::clipStarted);
    QSignalSpy done(&voice, &RecordedVoice::queueFinished);
    const QVariantList commands{QVariantMap{{QStringLiteral("name"), QStringLiteral("go_ahead")}}};
    const auto provider = QStringLiteral("recorded:en_0.voice.zip");
    QVERIFY(voice.dispatchCommands(provider, false, false, UnitFormatter::KilometersMeters, commands));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 10000);
    QVERIFY(voice.dispatchCommands(provider, false, false, UnitFormatter::MilesFeet, commands));
    QTRY_COMPARE_WITH_TIMEOUT(done.size(), 2, 10000);
    QCOMPARE(started.size(), 2);
    QCOMPARE(started.at(0).at(0).toString(), QStringLiteral("km-m.ogg"));
    QCOMPARE(started.at(1).at(0).toString(), QStringLiteral("mi-f.ogg"));
}

void RecordedVoiceTest::legacyExitSequence()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("en_0.voice.zip"));
    const QByteArray script = "function setMode(m){} function setMetricConst(m){} "
        "function go_ahead(d,s){return d===3800?'continue.ogg':'missing.ogg';} "
        "function then(){return 'then.ogg';} "
        "function turn(t,d,s){return t==='left'&&d===-1&&s.marker==='road'?'left.ogg':'missing.ogg';}";
    QVERIFY(writeFile(path, archiveBytes({{"en_tts.js", script},
                                           {"continue.ogg", "audio"}, {"then.ogg", "audio"}, {"left.ogg", "audio"}})));

    RecordedVoice voice(directory.path());
    QStringList played;
    voice.setPlaybackForTest([&](const QString &file) { played.append(QFileInfo(file).fileName()); }, [] {});
    QSignalSpy finished(&voice, &RecordedVoice::queueFinished);
    const auto command = [](const QString &name, const QVariantList &args = {}) -> QVariant {
        return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("args"), args}};
    };
    const QVariantMap street{{QStringLiteral("marker"), QStringLiteral("road")}};
    const QVariantList commands{command("go_ahead", {3800, QVariantMap{}}), command("then"),
                                command("take_exit", {"left", -1, "12", 12, street})};
    const auto provider = QStringLiteral("recorded:en_0.voice.zip");
    QVERIFY(voice.dispatchCommands(provider, false, false, UnitFormatter::KilometersMeters, commands));
    const QStringList expected{QStringLiteral("continue.ogg"), QStringLiteral("then.ogg"), QStringLiteral("left.ogg")};
    for (qsizetype i = 0; i < expected.size(); ++i) {
        QCOMPARE(played, expected.mid(0, i + 1));
        voice.completePlaybackForTest(true, voice.playbackGenerationForTest());
    }
    QCOMPARE(finished.size(), 1);

    QVERIFY(writeFile(path, archiveBytes({{"en_tts.js", script},
                                           {"continue.ogg", "audio"}, {"then.ogg", "audio"}})));
    QStringList spoken;
    voice.dispatchCommandsOrSpeak(provider, false, false, UnitFormatter::KilometersMeters, commands,
                                  QStringLiteral("Continue, then turn left"),
                                  [&](const QString &text) { spoken.append(text); });
    QCOMPARE(spoken, QStringList{QStringLiteral("Continue, then turn left")});
    QCOMPARE(played, expected);
    QCOMPARE(finished.size(), 1);
}

void RecordedVoiceTest::realEnglishSequences()
{
    const auto source = qEnvironmentVariable("OSMLIN_TEST_RECORDED_VOICE");
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto name = QStringLiteral("en-gb_0.voice.zip");
    if (source.isEmpty()) {
        QFile input(QStringLiteral(OSMLIN_VOICE_TEST_OGG));
        QVERIFY(input.open(QIODevice::ReadOnly));
        QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(name), MapDownloadFixtures::archiveBytes({
            {"en-gb_tts.js", "function setMode(m){} function setMetricConst(m){} "
                             "function turn(){return 'a.ogg';} function then(){return 'a.ogg';} "
                             "function roundabout(){return 'a.ogg';} "
                             "function reached_destination(){return 'a.ogg';} "
                             "function attention(t){return t==='SPEED_CAMERA'?'a.ogg':'';}"},
            {"a.ogg", input.readAll()}
        })));
    } else {
        QVERIFY(QFile::copy(source, directory.filePath(name)));
    }
    RecordedVoice voice(directory.path());
    const auto cmd = [](const QString &name, const QVariantList &args = {}) -> QVariant {
        return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("args"), args}};
    };
    const auto call = [&](const QVariantList &items) {
        return voice.dispatchCommands(QStringLiteral("recorded:") + name, false, false,
                                      UnitFormatter::KilometersMeters, items);
    };
    QSignalSpy finished(&voice, &RecordedVoice::queueFinished);
    QSignalSpy failed(&voice, &RecordedVoice::playbackFailed);
    QVERIFY(call({cmd("turn", {"left", 200, QVariantMap{}}), cmd("then"),
                  cmd("turn", {"right", -1, QVariantMap{}})}));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 30000);
    QVERIFY(call({cmd("roundabout", {100, 0, 2, QVariantMap{}})}));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, 30000);
    QVERIFY(call({cmd("reached_destination", {QString()})}));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 3, 30000);
    QVERIFY(call({cmd("attention", {"SPEED_CAMERA"})}));
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 4, 30000);
    if (!source.isEmpty()) {
        QSignalSpy started(&voice, &RecordedVoice::clipStarted);
        QVERIFY(call({cmd("go_ahead", {200, QVariantMap{}}), cmd("then"),
                      cmd("take_exit", {"left", -1, "12", 12, QVariantMap{}})}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 5, 30000);
        QStringList clips;
        for (const auto &event : started)
            clips << event.first().toString();
        QVERIFY(clips.contains(QStringLiteral("12th.ogg")));
        QVERIFY(clips.contains(QStringLiteral("exit.ogg")));
        started.clear();
        QVERIFY(call({cmd("speed_alarm", {50, 70})}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 6, 30000);
        QCOMPARE(started.size(), 2);
        QCOMPARE(started.at(0).at(0).toString(), QStringLiteral("exceed_limit.ogg"));
        QCOMPARE(started.at(1).at(0).toString(), QStringLiteral("50.ogg"));
        QVERIFY(!call({cmd("speed_alarm", {987, 1000})}));
        QCOMPARE(started.size(), 2);
        started.clear();
        QVERIFY(call({cmd("attention", {"STOP"})}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 7, 30000);
        QVERIFY(started.size() >= 2);
        QVERIFY(!call({cmd("attention", {"RED_LIGHT_CAMERA"})}));
        QVERIFY(!call({cmd("attention", {"HAZARD"})}));
    }
    QCOMPARE(failed.size(), 0);
}

QTEST_MAIN(RecordedVoiceTest)
#include "RecordedVoiceTest.moc"
