#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "SpokenManeuverTest.h"
#include "mapview/routing/progress/StopProgressTestAccess.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "offline-maps/MapCatalog.h"
#include "routing/RouteProvider.h"
#include "routing/RouteProgress.h"
#include "routing/announcements/RecordedVoice.h"
#include "settings/ApplicationProfiles.h"
#include "tracks/TrackStartPointFinder.h"
#include "mapview/routing/TimedGpxFixture.h"

#include <QByteArray>
#include <QAccessible>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPromise>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Utilities.h>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

using CheckedTouch::tapControl;

static void installTurnVoice(const QTemporaryDir &directory)
{
    auto sourcePackage = qEnvironmentVariable("OSMLIN_TEST_RECORDED_VOICE");
    if (sourcePackage.isEmpty()) {
        QFile input(QStringLiteral(OSMLIN_VOICE_TEST_OGG));
        QVERIFY(input.open(QIODevice::ReadOnly));
        const auto audio = input.readAll();
        QVERIFY(!audio.isEmpty());
        sourcePackage = directory.filePath(QStringLiteral("source.zip"));
        QVERIFY(MapDownloadFixtures::writeFile(sourcePackage, MapDownloadFixtures::archiveBytes({
            {"en-gb_tts.js", "function setMode(m){} function setMetricConst(m){} "
                          "function turn(){return 'in.ogg 200.ogg meters.ogg left.ogg';}"},
            {"in.ogg", audio}, {"200.ogg", audio}, {"meters.ogg", audio}, {"left.ogg", audio},
            {".nomedia", ""}
        })));
    }
    QVERIFY2(QFileInfo::exists(sourcePackage), "OSMLIN_TEST_RECORDED_VOICE must name a readable package");
    const auto package = directory.filePath(QStringLiteral("en-gb_0.voice.zip"));
    const auto parsed = MapCatalog::readIndex(MapDownloadFixtures::archiveBytes("index.xml",
        "<osmand_regions><region type=\"voice\" name=\"en-gb_0.voice.zip\"/></osmand_regions>", true));
    QCOMPARE(parsed.entries.size(), 1);
    const auto installError = MapCatalog::installArchive(sourcePackage, parsed.entries.first(), directory.path());
    QVERIFY2(installError.isEmpty(), qPrintable(installError));
    QVERIFY(QFileInfo::exists(package));
}

void MapViewTest::selectsRecordedVoiceAndPlaysTurnWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    installTurnVoice(directory);
    if (QTest::currentTestFailed())
        return;
    RecordedVoice voice(directory.path());
    QCOMPARE(voice.providers(), QStringList{QStringLiteral("en-gb_0.voice.zip")});
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 480}, {QStringLiteral("height"), 853},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->setAvailableVoiceEngines({QStringLiteral("recorded:en-gb_0.voice.zip")});
    const QPointF start(24.159547, 56.92607);
    map->restoreMaps({testMap()}, start, 13);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    planner->beginFrom(start);
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    auto *touch = QTest::createTouchDevice();
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    QVERIFY(tapControl(window, touch, item("routeOptions")));
    continueToRouteOptions(window, touch, QStringLiteral("routeSheetVoiceSettings"));
    if (QTest::currentTestFailed()) return;
    waitForLayers(window);
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(item("routeOptionsPage") && item("voiceProvider"));
    auto *options = item("routeOptionsPage")->property("flickable").value<QQuickItem *>();
    QVERIFY(options);
    auto *provider = item("voiceProvider");
    QTRY_VERIFY_WITH_TIMEOUT(provider->isVisible()
                             && options->contains(options->mapFromScene(sceneCenter(provider))), 3000);
    QVERIFY(tapControl(window, touch, provider));
    auto *popup = qvariant_cast<QObject *>(provider->property("popup"));
    QVERIFY(popup);
    QTRY_VERIFY(popup->property("opened").toBool());
    auto *choices = qvariant_cast<QQuickItem *>(popup->property("contentItem"));
    QTRY_VERIFY(sceneItem(choices, QStringLiteral("voiceProvider-2")));
    auto *recordedProvider = sceneItem(choices, QStringLiteral("voiceProvider-2"));
    QVERIFY(tapControl(window, touch, recordedProvider));
    QTRY_COMPARE(planner->voiceProvider(), QStringLiteral("recorded:en-gb_0.voice.zip"));
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    saveScreenshot(window, QStringLiteral("phone-recorded-provider.png"));
    RoutePlanner restored;
    restored.setSettings(settings);
    QCOMPARE(restored.voiceProvider(), planner->voiceProvider());
    QSignalSpy started(&voice, &RecordedVoice::clipStarted);
    QSignalSpy finished(&voice, &RecordedVoice::clipFinished);
    QSignalSpy failed(&voice, &RecordedVoice::playbackFailed);
    QSignalSpy queueFinished(&voice, &RecordedVoice::queueFinished);
    QSignalSpy ordinary(planner, &RoutePlanner::speak);
    bool dispatched = false;
    QSignalSpy turnSignals(planner, &RoutePlanner::speakCommands);
    QObject::connect(planner, &RoutePlanner::speakCommands, &voice,
                     [&](const QString &, const QVariantList &commands) {
        dispatched = voice.dispatchCommands(planner->voiceProvider(), planner->voiceMuted(), false,
                                            UnitFormatter::KilometersMeters, commands);
    });
    planner->m_result.m_route.points = {{0, 0}, {0.003, 0}, {0.003, 0.003}};
    planner->m_result.m_route.steps = {{{0.003, 0}, QStringLiteral("Turn left"), 333, 1, QStringLiteral("TL"), false, {},
                               QStringLiteral("Main Street"), QStringLiteral("A12"), QString()}};
    planner->m_progressSession.matcher().reset(planner->m_result.m_route);
    planner->m_announcements.reset();
    QGeoPositionInfo fix({0, 0.001}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    fix.setAttribute(QGeoPositionInfo::Direction, 90);
    const auto progress = planner->m_progressSession.matcher().advance(fix, planner->m_result.m_route, 12);
    QCOMPARE(progress.spokenStep, 0);
    planner->announce(progress, fix);
    QVERIFY2(dispatched, qPrintable(QStringLiteral("Real provider rejected turn; structured=%1 plain=%2")
                                      .arg(turnSignals.size()).arg(ordinary.size())));
    QTRY_COMPARE_WITH_TIMEOUT(queueFinished.size(), 1, 20000);
    QVERIFY(started.size() > 0);
    QCOMPARE(finished.size(), started.size());
    QCOMPARE(failed.size(), 0);
    QCOMPARE(started.size(), 4);
    QCOMPARE(started.at(0).at(0).toString(), QStringLiteral("in.ogg"));
    QCOMPARE(started.at(1).at(0).toString(), QStringLiteral("200.ogg"));
    QCOMPARE(started.at(2).at(0).toString(), QStringLiteral("meters.ogg"));
    QCOMPARE(started.at(3).at(0).toString(), QStringLiteral("left.ogg"));
    QCOMPARE(ordinary.size(), 0);
    delete window;
    QCoreApplication::processEvents();
}





void MapViewTest::speaksRouteWarnings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("warnings.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    const int routeEvents = RoutePlanner::RouteRecalculation | RoutePlanner::RouteDeviation;
    QCOMPARE(planner.spokenWarnings(), RoutePlanner::TrafficWarnings | RoutePlanner::Pedestrians | routeEvents);
    planner.m_result.m_route.points = {{0, 0}, {0.0005, 0}, {0.001, 0}, {0.0015, 0}, {0.005, 0}};
    planner.m_result.m_route.alarms = {{RouteProvider::AlarmType::Stop, 1, 1},
                              {RouteProvider::AlarmType::SpeedCamera, 2, 2},
                              {RouteProvider::AlarmType::Tunnel, 3, 4}};
    planner.m_progressSession.matcher().reset(planner.m_result.m_route);

    QSignalSpy speech(&planner, &RoutePlanner::speak);
    QGeoPositionInfo fix({0, 0}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 14);
    const auto progress = planner.m_progressSession.matcher().advance(fix, planner.m_result.m_route, 12);
    planner.announceWarnings(progress, fix);
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.takeFirst().first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Stop)));
    planner.announceWarnings(progress, fix);
    QVERIFY(speech.isEmpty());

    planner.setSpokenWarning(RoutePlanner::Cameras, true);
    planner.setSpokenWarning(RoutePlanner::TrafficWarnings, false);
    planner.setSpokenWarning(RoutePlanner::Tunnels, true);
    planner.resetRouteWarnings();
    planner.announceWarnings(progress, fix);
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.takeFirst().first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::SpeedCamera)));

    planner.setVoiceMuted(true);
    planner.announceWarnings(progress, fix);
    QVERIFY(speech.isEmpty());

    RoutePlanner restored;
    restored.setSettings(settings);
    QCOMPARE(restored.spokenWarnings(), RoutePlanner::Cameras | RoutePlanner::Pedestrians | RoutePlanner::Tunnels | routeEvents);
    restored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(restored.spokenWarnings(), RoutePlanner::TrafficWarnings | routeEvents);
    planner.setProfile(QStringLiteral("car"));
    planner.setTurnByTurnDirections(false);
    planner.setKeepInforming(5);
    planner.setSpeakGpsStatus(false);
    restored.setSettings(settings);
    restored.setProfile(QStringLiteral("car"));
    QVERIFY(!restored.turnByTurnDirections());
    QCOMPARE(restored.keepInforming(), 5);
    QVERIFY(!restored.speakGpsStatus());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(restored.turnByTurnDirections());
    QCOMPARE(restored.keepInforming(), 0);
    QVERIFY(restored.speakGpsStatus());

    // Android marks all eligible alarms announced but speaks only the first.
    planner.setProfile(QStringLiteral("car"));
    planner.setVoiceMuted(false);
    planner.setSpokenWarning(RoutePlanner::TrafficWarnings, true);
    planner.m_result.m_route.alarms = {{RouteProvider::AlarmType::Stop, 1, 1}, {RouteProvider::AlarmType::SpeedCamera, 2, 2},
                              {RouteProvider::AlarmType::TollBooth, 4, 4}};
    planner.resetRouteWarnings();
    planner.announceWarnings(progress, fix);
    QCOMPARE(speech.count(), 1);
    const auto combined = speech.takeFirst().first().toString();
    QVERIFY(combined.contains(RouteProvider::alarmName(RouteProvider::AlarmType::Stop)));
    QVERIFY(!combined.contains(RouteProvider::alarmName(RouteProvider::AlarmType::SpeedCamera)));
    QVERIFY(!combined.contains(RouteProvider::alarmName(RouteProvider::AlarmType::TollBooth)));
    planner.announceWarnings(progress, fix);
    QVERIFY(speech.isEmpty());
    QGeoPositionInfo laterFix({0, 0.0036}, fix.timestamp().addSecs(1));
    laterFix.setAttribute(QGeoPositionInfo::GroundSpeed, 14);
    const auto laterProgress = planner.m_progressSession.matcher().advance(laterFix, planner.m_result.m_route, 12);
    qInfo() << "Later alarm progress:" << laterProgress.currentNode << laterProgress.matchedEdge
            << "distance:" << planner.m_progressSession.matcher().distanceToPoint(laterProgress, 4);
    planner.announceWarnings(laterProgress, laterFix);
    QCOMPARE(speech.count(), 1);
    const auto laterSpeech = speech.takeFirst().first().toString();
    QVERIFY2(laterSpeech.contains(RouteProvider::alarmName(RouteProvider::AlarmType::TollBooth)), qPrintable(laterSpeech));

    // Invalid native alarm boundaries must not prevent later valid warnings.
    planner.m_result.m_route.alarms = {{RouteProvider::AlarmType::Hazard, -1, 1}, {RouteProvider::AlarmType::Hazard, 2, 99}, {RouteProvider::AlarmType::Stop, 1, 1}};
    planner.resetRouteWarnings();
    planner.announceWarnings(progress, fix);
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.takeFirst().first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Stop)));

    // Close hazards are deduplicated and only the first eligible kind is spoken.
    planner.m_result.m_route.alarms = {{RouteProvider::AlarmType::Hazard, 1, 1}, {RouteProvider::AlarmType::Hazard, 2, 2}, {RouteProvider::AlarmType::TrafficCalming, 2, 2}};
    planner.resetRouteWarnings();
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 40);
    planner.announceWarnings(progress, fix);
    QCOMPARE(speech.count(), 1);
    const auto closeWarnings = speech.takeFirst().first().toString();
    QCOMPARE(closeWarnings.count(RouteProvider::alarmName(RouteProvider::AlarmType::Hazard)), 1);
    QVERIFY(!closeWarnings.contains(RouteProvider::alarmName(RouteProvider::AlarmType::TrafficCalming)));
    planner.announceWarnings(progress, fix);
    QVERIFY(speech.isEmpty());
}

void SpokenManeuverTest::redLightCameraPreference()
{
    QGeoPositionInfo fix({0, 0}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 14);
    // Red-light cameras follow the camera preference, not traffic warnings.
    RoutePlanner redLight;
    redLight.m_result.m_route.points = {{0, 0}, {0.0005, 0}, {0.005, 0}};
    redLight.m_result.m_route.alarms = {{RouteProvider::AlarmType::RedLightCamera, 1, 1}};
    redLight.m_progressSession.matcher().reset(redLight.m_result.m_route);
    QSignalSpy redLightSpeech(&redLight, &RoutePlanner::speak);
    const auto redLightProgress = redLight.m_progressSession.matcher().advance(fix, redLight.m_result.m_route, 12);
    redLight.announceWarnings(redLightProgress, fix);
    QVERIFY(redLightSpeech.isEmpty());
    redLight.setSpokenWarning(RoutePlanner::TrafficWarnings, false);
    redLight.setSpokenWarning(RoutePlanner::Cameras, true);
    redLight.resetRouteWarnings();
    redLight.announceWarnings(redLightProgress, fix);
    QCOMPARE(redLightSpeech.size(), 1);
    QVERIFY(redLightSpeech.takeFirst().first().toString().contains(
        RouteProvider::alarmName(RouteProvider::AlarmType::RedLightCamera)));
    redLight.announceWarnings(redLightProgress, fix);
    QVERIFY(redLightSpeech.isEmpty());
}

void SpokenManeuverTest::sharedEngineVoicePreferences()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("warnings.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(QStringLiteral("car"));
    planner.setTurnByTurnDirections(false);
    planner.setKeepInforming(5);
    planner.setSpeakGpsStatus(false);
    planner.setSpokenWarning(RoutePlanner::Cameras, true);
    // Two application profiles can share a routing engine without sharing
    // their voice choices. Legacy engine-keyed preferences remain a fallback.
    RoutePlanner custom;
    custom.setSettings(settings);
    custom.setProfile(QStringLiteral("car"));
    custom.setAutoFollowProfile(QStringLiteral("custom-a"));
    QVERIFY(!custom.turnByTurnDirections());
    custom.setTurnByTurnDirections(true);
    custom.setKeepInforming(7);
    custom.setSpeedLimitTolerance(12);
    custom.setSpokenWarning(RoutePlanner::Cameras, false);
    custom.setAutoFollowProfile(QStringLiteral("custom-b"));
    QVERIFY(!custom.turnByTurnDirections());
    QCOMPARE(custom.keepInforming(), 5);
    custom.setAutoFollowProfile(QStringLiteral("custom-a"));
    QVERIFY(custom.turnByTurnDirections());
    QCOMPARE(custom.keepInforming(), 7);
    RoutePlanner customRestored;
    customRestored.setSettings(settings);
    customRestored.setProfile(QStringLiteral("car"));
    customRestored.setAutoFollowProfile(QStringLiteral("custom-a"));
    QVERIFY(customRestored.turnByTurnDirections());
    QCOMPARE(customRestored.keepInforming(), 7);
    QCOMPARE(customRestored.speedLimitTolerance(), 12.0);
    QVERIFY(!(customRestored.spokenWarnings() & RoutePlanner::Cameras));
}

void SpokenManeuverTest::strictSpeedTolerance()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("warnings.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    // Speed tolerance is in km/h, is profile-specific, and uses a strict threshold.
    planner.setProfile(QStringLiteral("car"));
    planner.setVoiceMuted(true);
    planner.setSpeedLimitTolerance(10);
    QCOMPARE(planner.speedLimitTolerance(), 10.0);
    planner.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(planner.speedLimitTolerance(), 5.0);
    planner.setSpeedLimitTolerance(-100);
    QCOMPARE(planner.speedLimitTolerance(), planner.minimumSpeedLimitTolerance());
    RoutePlanner toleranceRestored;
    toleranceRestored.setSettings(settings);
    toleranceRestored.setProfile(QStringLiteral("car"));
    QCOMPARE(toleranceRestored.speedLimitTolerance(), 10.0);
    toleranceRestored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(toleranceRestored.speedLimitTolerance(), planner.minimumSpeedLimitTolerance());
    toleranceRestored.setProfile(QStringLiteral("car"));
    QVERIFY(toleranceRestored.voiceMuted());
    toleranceRestored.setVoiceMuted(false);
    toleranceRestored.setSpokenWarning(RoutePlanner::SpeedLimit, true);
    toleranceRestored.m_result.m_route.points = {{0, 0}, {0.01, 0}};
    toleranceRestored.m_result.m_route.roads = {{ {}, 0, 1, 10.0 }};
    toleranceRestored.m_progressSession.matcher().reset(toleranceRestored.m_result.m_route);
    QSignalSpy speedSpeech(&toleranceRestored, &RoutePlanner::speak);
    QGeoPositionInfo speedFix({0, 0}, QDateTime::fromMSecsSinceEpoch(1000, QTimeZone::UTC));
    speedFix.setAttribute(QGeoPositionInfo::GroundSpeed, 10.0 + 10.0 / 3.6);
    const auto speedProgress = toleranceRestored.m_progressSession.matcher().advance(speedFix, toleranceRestored.m_result.m_route, 12);
    toleranceRestored.announceWarnings(speedProgress, speedFix);
    speedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(7001, QTimeZone::UTC));
    toleranceRestored.announceWarnings(speedProgress, speedFix);
    QVERIFY(speedSpeech.isEmpty());
    speedFix.setAttribute(QGeoPositionInfo::GroundSpeed, 13);
    toleranceRestored.announceWarnings(speedProgress, speedFix);
    speedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(12002, QTimeZone::UTC));
    toleranceRestored.announceWarnings(speedProgress, speedFix);
    QCOMPARE(speedSpeech.count(), 1);
    toleranceRestored.announceWarnings(speedProgress, speedFix);
    QCOMPARE(speedSpeech.count(), 1);
}

void MapViewTest::speaksRouteChanges()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/spokenWarnings/car"), int(RoutePlanner::Cameras));

    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(QStringLiteral("car"));
    planner.setOffRouteRecalculation(false);
    planner.m_result.m_route.points = {{0, 0}, {0.01, 0}};
    planner.m_result.m_route.distance = 1112;
    planner.m_result.m_route.duration = 90;
    planner.m_state = RoutePlanner::Ready;
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    planner.startGuidance();
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.takeFirst().first().toString().startsWith(QStringLiteral("Route calculated.")));

    const auto report = [&](double latitude, int seconds) {
        planner.updatePosition({{latitude, 0.001}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC)});
    };
    report(0.01, 1);
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("off route.")));
    report(0.01, 61);
    QVERIFY(speech.isEmpty());
    report(0.01, 62);
    QCOMPARE(speech.count(), 1);
    speech.clear();
    report(0, 63);
    QVERIFY(!speech.isEmpty());
    QCOMPARE(speech.takeFirst().first().toString(), QStringLiteral("You are back on the route."));
    speech.clear();
    report(0.01, 64);
    QCOMPARE(speech.count(), 1);
    speech.clear();
    report(0.01, 10);
    QVERIFY(speech.isEmpty());
    report(0.01, 70);
    QVERIFY(speech.isEmpty());
    report(0.01, 71);
    QCOMPARE(speech.count(), 1);
    speech.clear();
    report(0, 72);
    QVERIFY(!speech.isEmpty());
    QCOMPARE(speech.takeFirst().first().toString(), QStringLiteral("You are back on the route."));
    speech.clear();
    report(0.01, 73);
    QCOMPARE(speech.count(), 1);
    speech.clear();

    // Repeated deviations keep growing beyond an hour, with a strict boundary.
    RouteProgress::Update deviation;
    deviation.matchedEdge = 0;
    deviation.distanceFromRoute = 10000;
    const auto checkInterval = [&](qint64 previous, qint64 announcedAt, qint64 now, qint64 expected) {
        planner.m_deviationAnnouncements.m_repeatAfter = previous;
        planner.m_deviationAnnouncements.m_announcedAt = announcedAt;
        planner.announceDeviation(deviation, now);
        QCOMPARE(speech.count(), 1);
        QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, expected);
        speech.clear();
    };
    checkInterval(3'000'000, 1000, 3'001'001, 7'500'000);
    if (QTest::currentTestFailed())
        return;
    planner.announceDeviation(deviation, 10'501'001);
    QVERIFY(speech.isEmpty());
    planner.announceDeviation(deviation, 10'501'002);
    QCOMPARE(speech.count(), 1);
    speech.clear();
    deviation.distanceFromRoute = 0;
    planner.announceDeviation(deviation, 10'501'003);
    QCOMPARE(speech.count(), 1);
    QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, qint64(0));
    speech.clear();
    deviation.distanceFromRoute = 10000;
    planner.announceDeviation(deviation, 10'501'004);
    QCOMPARE(speech.count(), 1);
    QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, qint64(60'000));
    speech.clear();
    const auto maximum = std::numeric_limits<qint64>::max();
    checkInterval(maximum / 2, 0, maximum, maximum);
    if (QTest::currentTestFailed())
        return;
    planner.announceDeviation(deviation, 1); // Clock rollback rebases without announcing.
    QVERIFY(speech.isEmpty());
    QCOMPARE(planner.m_deviationAnnouncements.m_announcedAt, qint64(1));
    planner.announceDeviation(deviation, maximum);
    QVERIFY(speech.isEmpty());
    planner.m_deviationAnnouncements.m_announcedAt = -1;
    planner.announceDeviation(deviation, maximum);
    QCOMPARE(speech.count(), 1); // Unsigned elapsed comparison avoids signed overflow.
    QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, maximum);
    speech.clear();
    // Java rounds to double before multiplying and narrowing back to long.
    checkInterval(9'007'199'254'740'993LL, 0, 9'007'199'254'740'994LL, 22'517'998'136'852'480LL);
    if (QTest::currentTestFailed())
        return;

    auto route = planner.m_result.m_route;
    route.points = {{0, 0.01}, {0.01, 0.01}};
    planner.m_progressSession.latestFix() = {{0.01, 0}, QDateTime::fromSecsSinceEpoch(64, QTimeZone::UTC)};
    planner.finishReroute(route);
    QVERIFY(!speech.isEmpty());
    QVERIFY(speech.first().first().toString().startsWith(QStringLiteral("Route recalculated.")));
    speech.clear();
    planner.setSpokenWarning(RoutePlanner::RouteRecalculation, false);
    planner.setSpokenWarning(RoutePlanner::RouteDeviation, false);
    planner.finishReroute(route);
    report(0.01, 65);
    QVERIFY(speech.isEmpty());

    RoutePlanner restored;
    restored.setSettings(settings);
    restored.setProfile(QStringLiteral("car"));
    QCOMPARE(restored.spokenWarnings(), int(RoutePlanner::Cameras));
}

void SpokenManeuverTest::deviationDelivery_data()
{
    QTest::addColumn<bool>("recorded");
    QTest::newRow("text") << false;
    QTest::newRow("recorded") << true;
}

void SpokenManeuverTest::deviationDelivery()
{
    QFETCH(bool, recorded);
    RoutePlanner planner;
    planner.setProfile(QStringLiteral("car"));
    planner.setArrivalDistance(RoutePlanner::ArrivalNormal);
    if (recorded) {
        planner.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
        planner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    }
    RouteProgress::Update progress;
    progress.matchedEdge = 0;
    QSignalSpy text(&planner, &RoutePlanner::speak);
    QSignalSpy commands(&planner, &RoutePlanner::speakCommands);
    const auto count = [&] { return text.size() + commands.size(); };
    // Car speed 12.5 and normal arrival factor 1 give a threshold of 250.
    progress.distanceFromRoute = 250;
    planner.announceDeviation(progress, 1000);
    QCOMPARE(count(), 0);
    progress.distanceFromRoute = std::nextafter(250.0, 1000.0);
    bool reentered = false;
    bool backStateVisible = false;
    const auto onSpeech = [&] {
        if (reentered) {
            backStateVisible = planner.m_deviationAnnouncements.m_repeatAfter == 0
                && planner.m_deviationAnnouncements.m_announcedAt == 1000;
            return;
        }
        reentered = true;
        QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, qint64(60'000));
        QCOMPARE(planner.m_deviationAnnouncements.m_announcedAt, qint64(1000));
        planner.announceDeviation(progress, 1000);
    };
    if (recorded)
        connect(&planner, &RoutePlanner::speakCommands, &planner, onSpeech);
    else
        connect(&planner, &RoutePlanner::speak, &planner, onSpeech);
    planner.announceDeviation(progress, 1000);
    QVERIFY(reentered);
    QCOMPARE(count(), 1);
    if (recorded)
        QCOMPARE(commands.first().at(1).toList().first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("off_route"));
    progress.distanceFromRoute = 75;
    planner.announceDeviation(progress, 1001);
    QCOMPARE(count(), 1);
    progress.distanceFromRoute = std::nextafter(75.0, 0.0);
    planner.announceDeviation(progress, 1002);
    QCOMPARE(count(), 2);
    QVERIFY(backStateVisible);
    QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, qint64(0));
    if (recorded)
        QCOMPARE(commands.last().at(1).toList().first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("back_on_route"));
    else
        QCOMPARE(text.last().first().toString(), QStringLiteral("You are back on the route."));
}

void SpokenManeuverTest::deviationResetOrder()
{
    RoutePlanner planner;
    planner.setOffRouteRecalculation(false);
    planner.m_result.m_route.points = {{0, 0}, {0.01, 0}};
    planner.m_state = RoutePlanner::Ready;
    planner.startGuidance();
    planner.m_deviationAnnouncements.m_repeatAfter = 60'000;
    planner.m_deviationAnnouncements.m_announcedAt = 123;
    bool sawRouteChanged = false;
    connect(&planner, &RoutePlanner::routeChanged, &planner, [&] {
        sawRouteChanged = true;
        QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, qint64(60'000));
        QCOMPARE(planner.m_deviationAnnouncements.m_announcedAt, qint64(123));
    });
    planner.finishReroute(planner.m_result.m_route);
    QVERIFY(sawRouteChanged);
    QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, qint64(0));
    QCOMPARE(planner.m_deviationAnnouncements.m_announcedAt, qint64(123));

    planner.m_deviationAnnouncements.m_repeatAfter = 60'000;
    bool warningResetVisible = false;
    connect(&planner, &RoutePlanner::spokenWarningsChanged, &planner, [&] {
        warningResetVisible = planner.m_deviationAnnouncements.m_repeatAfter == 0
            && planner.m_deviationAnnouncements.m_announcedAt == 123;
    });
    planner.setSpokenWarning(RoutePlanner::RouteDeviation, false);
    QVERIFY(warningResetVisible);
}

void SpokenManeuverTest::deletionDuringDeviation()
{
    auto *doomed = new RoutePlanner;
    doomed->setProfile(QStringLiteral("car"));
    doomed->setOffRouteRecalculation(false);
    doomed->m_result.m_route.points = {{0, 0}, {0.01, 0}};
    doomed->m_result.m_route.distance = 1112;
    doomed->m_result.m_route.duration = 90;
    doomed->m_state = RoutePlanner::Ready;
    doomed->startGuidance();
    QPointer<RoutePlanner> alive(doomed);
    connect(doomed, &RoutePlanner::speak, doomed, [doomed](const QString &message) {
        if (message.contains(QStringLiteral("off route.")))
            delete doomed;
    });
    doomed->updatePosition({{0.01, 0.001}, QDateTime::fromSecsSinceEpoch(1, QTimeZone::UTC)});
    QVERIFY(alive.isNull());
}

void MapViewTest::speaksFollowingRightUTurnApproach()
{
    RoutePlanner planner;
    planner.m_result.m_route.steps = {
        {{0.003, 0}, QStringLiteral("Turn left"), 0, 1, QStringLiteral("TL")},
        {{0.003, 0.001}, QStringLiteral("Make a U-turn"), 0, 2, QStringLiteral("TRU")}
    };
    RouteProgress::Update progress{};
    progress.spokenStep = 0;
    progress.spokenDistance = 250;
    progress.followingStep = 1;
    progress.followingDistance = 50;
    QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    const auto provider = QStringLiteral("recorded:en_0.voice.zip");
    planner.setAvailableVoiceEngines({provider});
    planner.setVoiceProvider(provider);
    QSignalSpy recorded(&planner, &RoutePlanner::speakCommands);
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    planner.announce(progress, fix);
    QCOMPARE(recorded.size(), 1);
    const auto result = recorded.takeFirst();
    QVERIFY(result.at(0).toString().contains(QStringLiteral("Then bear right.")));
    const auto commands = result.at(1).toList();
    QCOMPARE(commands.size(), 3);
    QCOMPARE(commands.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
    QCOMPARE(commands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
    QCOMPARE(commands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("bear_right"));
    QVERIFY(speech.isEmpty());

    planner.setVoiceProvider(QStringLiteral("auto"));
    planner.m_announcements.reset();
    planner.announce(progress, fix);
    QVERIFY(recorded.isEmpty());
    QCOMPARE(speech.size(), 1);
    QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("Then bear right.")));
}

void MapViewTest::spacesRecalculationAnnouncements()
{
    RoutePlanner planner;
    QSignalSpy failures(&planner, &RoutePlanner::rerouteFailed);
    planner.setOffRouteRecalculation(false);
    planner.setWrongDirectionRecalculation(false);
    planner.setSpokenWarning(RoutePlanner::RouteDeviation, false);
    planner.m_result.m_route.points = {{0, 0}, {0, 0.02}};
    planner.m_result.m_route.distance = 2224;
    planner.m_result.m_route.duration = 180;
    planner.m_state = RoutePlanner::Ready;
    planner.startGuidance();
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    const auto position = [](int seconds, double direction) {
        QGeoPositionInfo fix({0.005, 0}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::Direction, direction);
        return fix;
    };
    const auto reroute = [&](int seconds, double direction) {
        planner.m_progressSession.latestFix() = position(seconds, direction);
        planner.finishReroute(planner.m_result.m_route);
    };

    reroute(100, 180);
    reroute(115, 180);
    QVERIFY(speech.isEmpty());
    reroute(116, 180);
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.first().first().toString().startsWith(QStringLiteral("Route recalculated.")));
    reroute(120, 0);
    QCOMPARE(speech.count(), 1);
    reroute(121, 0);
    QCOMPARE(speech.count(), 2);
    reroute(126, 0);
    QCOMPARE(speech.count(), 2);
    planner.updatePosition(position(135, 0));
    reroute(137, 0);
    QCOMPARE(speech.count(), 3);
    QVERIFY(failures.isEmpty());

    // Each completed failure is reported once, but a result made stale by
    // passing an intermediate stop is ignored, just like a superseded route.
    const auto original = planner.points();
    RouteProvider::Route failed;
    failed.error = QStringLiteral("routing unavailable");
    planner.finishReroute(failed);
    QCOMPARE(failures.size(), 1);
    QCOMPARE(failures.last().first().toString(), failed.error);
    QCOMPARE(planner.points(), original);
    planner.m_calculationLifecycle.reroute.m_requestedStops = planner.m_progressSession.passed() + 1;
    planner.finishReroute(failed);
    QCOMPARE(failures.size(), 1);
    QCOMPARE(planner.points(), original);
    planner.m_calculationLifecycle.reroute.m_requestedStops = planner.m_progressSession.passed();
    planner.finishReroute(failed);
    QCOMPARE(failures.size(), 2);
    QCOMPARE(planner.points(), original);
    planner.finishReroute({});
    QCOMPARE(failures.size(), 3);
    QVERIFY(!failures.last().first().toString().isEmpty());
    QCOMPARE(planner.points(), original);

    // updatePosition emits guidanceChanged synchronously. A pause and resume
    // during that signal starts a new guidance session even though guiding is
    // true again before finishReroute returns.
    bool restarted = false;
    const auto connection = QObject::connect(&planner, &RoutePlanner::guidanceChanged, &planner, [&] {
        if (restarted)
            return;
        restarted = true;
        planner.pauseGuidance();
        planner.startGuidance();
    });
    planner.m_presentation.setGuidance(QStringLiteral("force guidance change"));
    planner.finishReroute(failed);
    QObject::disconnect(connection);
    QVERIFY(restarted);
    QVERIFY(planner.guiding());
    QCOMPARE(failures.size(), 3);
    QCOMPARE(planner.points(), original);

    // A quick action can start a replacement calculation without stopping
    // guidance or changing the stop offset.
    bool replaced = false;
    bool replacementAccepted = false;
    planner.m_planning.targets.m_destinationSet = true;
    planner.m_planning.targets.m_end = {0, 0.02};
    planner.updatePosition(position(140, 0));
    const auto replaceConnection = QObject::connect(&planner, &RoutePlanner::guidanceChanged, &planner, [&] {
        if (replaced)
            return;
        replaced = true;
        replacementAccepted = planner.quickActionPoint({0.01, 0.02}, 1);
    });
    planner.m_presentation.setGuidance(QStringLiteral("force replacement"));
    planner.finishReroute(failed);
    QObject::disconnect(replaceConnection);
    QVERIFY(replaced);
    QVERIFY(replacementAccepted);
    QCOMPARE(failures.size(), 3);
}
