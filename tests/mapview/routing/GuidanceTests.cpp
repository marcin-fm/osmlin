#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapView.h"
#include "search/MapSearch.h"
#include "routing/RouteProvider.h"
#include "routing/RouteProgress.h"
#include "routing/RecordedVoice.h"
#include "settings/ApplicationProfiles.h"
#include "tracks/TrackStartPointFinder.h"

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
#include <QUrlQuery>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Utilities.h>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

void MapViewTest::announcesDestinationAfterLastTurn()
{
    for (const bool withStop : {false, true}) {
        for (const bool near : {false, true}) {
            RoutePlanner planner;
            planner.m_route.points = {{0, 0}, {0.001, 0}, {near ? 0.0012 : 0.01, 0}};
            planner.m_route.steps = {{planner.m_route.points.at(1), QStringLiteral("Turn left"),
                                      111, 1, QStringLiteral("TL")}};
            if (withStop)
                planner.m_route.stopIndices = {0};
            planner.m_progress.reset(planner.m_route, withStop ? QList<QPointF>{{0, 0}} : QList<QPointF>{});
            QGeoPositionInfo fix(QGeoCoordinate(0, 0.00099), QDateTime::currentDateTimeUtc());
            fix.setAttribute(QGeoPositionInfo::GroundSpeed, 0);
            const auto progress = planner.m_progress.advance(fix, planner.m_route, 1);
            const double following = progress.remaining - (withStop ? progress.guidanceDistance : progress.spokenDistance);
            QVERIFY(following > 0);
            const auto provider = QStringLiteral("recorded:en_0.voice.zip");
            planner.setAvailableVoiceEngines({provider});
            planner.setVoiceProvider(provider);
            QSignalSpy commands(&planner, &RoutePlanner::speakCommands);
            planner.announce(progress, fix);
            QCOMPARE(commands.size(), 1);
            const auto result = commands.first();
            QCOMPARE(result.first().toString().contains(QStringLiteral("arrive at the destination")), near);
            QStringList names;
            for (const auto &command : result.at(1).toList())
                names.append(command.toMap().value(QStringLiteral("name")).toString());
            if (near)
                QCOMPARE(names, (QStringList{QStringLiteral("turn"), QStringLiteral("then"),
                                             QStringLiteral("go_ahead"), QStringLiteral("and_arrive_destination")}));
            else
                QCOMPARE(names, (QStringList{QStringLiteral("turn")}));
        }
    }
}

void MapViewTest::preservesNativeLaneDirectionsInGpx_data()
{
    QTest::addColumn<QUrl>("map");
    QTest::addColumn<QPointF>("start");
    QTest::addColumn<QPointF>("end");
    QTest::addColumn<QString>("profile");
    QTest::addColumn<QString>("expectedTurn");

    const QDir fixtures(QStringLiteral(OSMLIN_LANE_FIXTURES));
    QFile corpus(fixtures.filePath(QStringLiteral("../test_turn_lanes.json")));
    QVERIFY2(corpus.open(QIODevice::ReadOnly), qPrintable(corpus.errorString()));
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(corpus.readAll(), &error);
    QVERIFY2(document.isArray(), qPrintable(error.errorString()));
    const auto cases = document.array();
    const auto entry = std::find_if(cases.cbegin(), cases.cend(), [](const QJsonValue &value) {
        return value.toObject().value(QStringLiteral("testName")).toString()
            == QStringLiteral("106. Frankfurter Straße Wiesbaden");
    });
    QVERIFY2(entry != cases.cend(), "Wiesbaden case missing from the pinned lane corpus");
    const auto test = (*entry).toObject();
    const auto params = test.value(QStringLiteral("params")).toObject();
    QVERIFY(!params.contains(QStringLiteral("ignore")));
    QVERIFY(!params.contains(QStringLiteral("ignoreNative")));
    const auto mapPath = fixtures.filePath(params.value(QStringLiteral("map")).toString());
    QVERIFY2(QFileInfo(mapPath).isFile(), qPrintable(mapPath));
    const auto coordinate = [&](const QString &field) {
        const auto point = test.value(field).toObject();
        return QGeoCoordinate(point.value(QStringLiteral("latitude")).toDouble(qQNaN()),
                              point.value(QStringLiteral("longitude")).toDouble(qQNaN()));
    };
    const auto start = coordinate(QStringLiteral("startPoint"));
    const auto end = coordinate(QStringLiteral("endPoint"));
    QVERIFY(start.isValid());
    QVERIFY(end.isValid());
    const QUrlQuery query(QUrl(test.value(QStringLiteral("url")).toString()));
    const auto profile = query.queryItemValue(QStringLiteral("profile"));
    QCOMPARE(profile, QStringLiteral("car"));
    const auto expected = test.value(QStringLiteral("expectedResults")).toObject()
        .value(QStringLiteral("39971314")).toString();
    QVERIFY(!expected.isEmpty());
    QTest::newRow("wiesbaden-106") << QUrl::fromLocalFile(mapPath)
        << QPointF(start.longitude(), start.latitude()) << QPointF(end.longitude(), end.latitude())
        << profile << expected;
}

void MapViewTest::preservesNativeLaneDirectionsInGpx()
{
    QFETCH(QUrl, map);
    QFETCH(QPointF, start);
    QFETCH(QPointF, end);
    QFETCH(QString, profile);
    QFETCH(QString, expectedTurn);
    const auto route = RouteProvider::calculate({map}, start, end, profile);
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));

    // The exported guidance exposes the complete turn signature, but not the Java test's road ID.
    const auto verifyLanes = [&](const RouteProvider::Route &candidate) {
        QStringList signatures;
        for (const auto &step : candidate.steps) {
            if (step.lanes.isEmpty())
                continue;
            QStringList lanes;
            for (const auto &lane : step.lanes) {
                const auto turns = lane.turns.join(QLatin1Char(','));
                lanes.append(lane.recommended ? QLatin1Char('+') + turns : turns);
            }
            const auto signature = step.turn + QLatin1Char(':') + lanes.join(QLatin1Char('|'));
            signatures.append(step.skipSpeech ? QStringLiteral("[MUTE] ") + signature : signature);
        }
        QCOMPARE_EQ(signatures.count(expectedTurn), 1);
    };
    verifyLanes(route);
    QVERIFY(route.gpx);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("wiesbaden.gpx"));
    QVERIFY(route.gpx->saveTo(path, QStringLiteral("OsmAndRouterV2")));
    const auto document = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(document);
    const auto restored = RouteProvider::followTrack({document}, {}, profile);
    QVERIFY2(restored.error.isEmpty(), qPrintable(restored.error));
    verifyLanes(restored);
}

void MapViewTest::previewsRouteWithSimulatedFixes()
{
    const QGeoCoordinate start(56.9, 24.15);
    const auto middle = start.atDistanceAndAzimuth(120, 90);
    const auto end = middle.atDistanceAndAzimuth(10, 0);
    const auto point = [](const QGeoCoordinate &coordinate) {
        return QPointF(coordinate.longitude(), coordinate.latitude());
    };
    const auto time = QDateTime::currentDateTimeUtc();
    RouteSimulation preview;
    QVERIFY(!preview.next(time).isValid());
    preview.start({point(start), point(start), point(middle), point(end)});
    const auto first = preview.next(time);
    QCOMPARE(first.coordinate(), start);
    QCOMPARE(first.attribute(QGeoPositionInfo::GroundSpeed), 0);
    const auto second = preview.next(time.addMSecs(RouteSimulation::intervalMs));
    QVERIFY(qAbs(second.coordinate().distanceTo(start) - 60) < 0.1);
    QVERIFY(qAbs(second.attribute(QGeoPositionInfo::Direction) - 90) < 0.1);
    QVERIFY(qAbs(second.attribute(QGeoPositionInfo::GroundSpeed) - 40) < 0.1);
    QCOMPARE(second.attribute(QGeoPositionInfo::HorizontalAccuracy), 5);
    QCOMPARE(preview.next(time).coordinate(), middle);
    QCOMPARE(preview.next(time).coordinate(), end);
    QVERIFY(!preview.next(time).isValid());

    preview.start({point(start), point(middle), point(end)}, RouteSimulation::FixedSpeed, 36);
    QCOMPARE(preview.next(time).coordinate(), start);
    const auto fixed = preview.next(time);
    QVERIFY(qAbs(fixed.coordinate().distanceTo(start) - 15) < 0.1);
    QVERIFY(qAbs(fixed.attribute(QGeoPositionInfo::GroundSpeed) - 10) < 0.1);

    preview.start({point(start), point(start), point(middle), point(end)},
                  RouteSimulation::Realistic, 50, {1, 8, 3});
    QCOMPARE(preview.next(time).coordinate(), start);
    const auto realistic = preview.next(time);
    QVERIFY(qAbs(realistic.coordinate().distanceTo(start) - 12) < 0.1);
    QVERIFY(qAbs(realistic.attribute(QGeoPositionInfo::GroundSpeed) - 8) < 0.1);

    // Realistic simulation stops for five further ticks at a traffic signal.
    preview.start({point(start), point(end)}, RouteSimulation::Realistic, 50, {100}, {1});
    QCOMPARE(preview.next(time).coordinate(), start);
    QGeoPositionInfo light;
    for (int i = 0; i < 10 && light.coordinate() != end; ++i)
        light = preview.next(time);
    QCOMPARE(light.coordinate(), end);
    QCOMPARE(light.attribute(QGeoPositionInfo::GroundSpeed), 0);
    QVERIFY(!light.hasAttribute(QGeoPositionInfo::Direction));
    for (int i = 0; i < 5; ++i) {
        const auto stopped = preview.next(time);
        QCOMPARE(stopped.coordinate(), end);
        QCOMPARE(stopped.attribute(QGeoPositionInfo::GroundSpeed), 0);
    }
    QVERIFY(!preview.next(time).isValid());
    preview.start({point(start), point(end)}, RouteSimulation::FastPreview, 50, {}, {1});
    preview.next(time);
    QGeoPositionInfo fast;
    for (int i = 0; i < 10 && fast.coordinate() != end; ++i)
        fast = preview.next(time);
    QCOMPARE(fast.coordinate(), end);
    QVERIFY(!preview.next(time).isValid());
    preview.start({point(start), point(end)}, RouteSimulation::Realistic, 50, {100}, {1});
    preview.next(time);
    for (int i = 0; i < 10; ++i) {
        if (preview.next(time).coordinate() == end)
            break;
    }
    // Restart clears a pending stop.
    preview.start({}, RouteSimulation::Realistic);
    QVERIFY(!preview.next(time).isValid());
}

void MapViewTest::simulatesNavigationWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_PORTRAIT_TOUCH"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    map->restoreMaps({fixture}, start, 17);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    auto *planner = map->routePlanner();
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);

    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [window, touch](QQuickItem *control) {
        QVERIFY(control && control->isVisible());
        const auto point = sceneCenter(control);
        QVERIFY(window->contentItem()->contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QVERIFY(!window->grabWindow().isNull());
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    tap(item("routeOptions"));
    QTRY_VERIFY(item("routeOptionsPage") || (item("routeSheetSimulationSettings")
                                              && item("routeSheetSimulationSettings")->isVisible()));
    const bool compact = !item("routeOptionsPage");
    if (compact) {
        auto *settings = item("routeSheetSimulationSettings");
        QVERIFY(settings);
        auto *viewport = settings->parentItem();
        while (viewport && !viewport->property("contentY").isValid())
            viewport = viewport->parentItem();
        QVERIFY(viewport);
        for (int attempt = 0; attempt < 5
             && !viewport->contains(viewport->mapFromScene(sceneCenter(settings))); ++attempt) {
            const auto start = viewport->mapToScene({viewport->width() * 0.6, viewport->height() * 0.8}).toPoint();
            const auto end = viewport->mapToScene({viewport->width() * 0.6, viewport->height() * 0.2}).toPoint();
            QVERIFY(window->contentItem()->contains(start));
            QVERIFY(window->contentItem()->contains(end));
            const auto previous = viewport->property("contentY").toReal();
            QTest::touchEvent(window, touch).press(0, start, window);
            for (int step = 1; step <= 5; ++step) {
                QTest::qWait(16);
                QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 5, window);
            }
            QTest::touchEvent(window, touch).release(0, end, window);
            QTRY_VERIFY(viewport->property("contentY").toReal() > previous);
            QTRY_VERIFY(!viewport->property("moving").toBool());
        }
        QVERIFY(viewport->contains(viewport->mapFromScene(sceneCenter(settings))));
        tap(settings);
        QTRY_VERIFY(item("simulationSettingsPage"));
    }
    QTRY_VERIFY(item("simulateNavigationOption") && item("simulateNavigationOption")->isVisible());
    waitForLayers(window);
    tap(item("simulateNavigationOption"));
    QTRY_VERIFY(map->simulateNavigation());
    if (compact) {
        QTRY_VERIFY(item("simulationSpeedMode-1") && item("simulationSpeedMode-1")->isVisible());
        tap(item("simulationSpeedMode-1"));
        QTRY_VERIFY(item("simulationSpeedMode-1")->property("checked").toBool());
    } else {
        QTRY_VERIFY(item("navigationSimulationMode") && item("navigationSimulationMode")->isVisible());
        auto *mode = item("navigationSimulationMode");
        window->grabWindow();
        tap(mode);
        QTRY_VERIFY(item("navigationSimulationMode-1") && item("navigationSimulationMode-1")->isVisible());
        window->grabWindow();
        tap(item("navigationSimulationMode-1"));
        QCOMPARE(mode->property("currentValue").toInt(), int(MapView::FixedSpeed));
    }
    QTRY_COMPARE(map->simulationMode(), MapView::FixedSpeed);
    QTRY_VERIFY(item("navigationSimulationSpeed") && item("navigationSimulationSpeed")->isVisible());
    if (compact) {
        auto *speed = item("navigationSimulationSpeed");
        const auto initialSpeed = map->simulationSpeed();
        tap(speed);
        QTRY_VERIFY(map->simulationSpeed() != initialSpeed);
        QCOMPARE(qRound(speed->property("value").toReal()), map->simulationSpeed());
        saveScreenshot(window, QStringLiteral("phone-simulation-fixed-speed.png"));
    }
    map->setSimulationSpeed(1);
    QCOMPARE(map->simulationSpeed(), RouteSimulation::minimumSpeedKmh);
    map->setSimulationSpeed(901);
    QCOMPARE(map->simulationSpeed(), RouteSimulation::maximumSpeedKmh);
    map->setSimulationMode(MapView::FastPreview);
    QTRY_VERIFY(!item("navigationSimulationSpeed")->isVisible());
    const auto closeAction = compact ? QStringLiteral("closeSimulationSettings") : QStringLiteral("closeRouteOptions");
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(closeAction), "trigger"));
    QTRY_VERIFY(!item("routeOptionsPage") && !item("simulationSettingsPage"));
    waitForLayers(window);

    QTRY_VERIFY(item("startGuidance") && item("startGuidance")->isVisible());
    tap(item("startGuidance"));
    QTRY_VERIFY(planner->guiding() && location.fix().isValid());
    QCOMPARE(source->starts, 0);
    const auto initialFix = location.fix();
    QTRY_COMPARE(item("startGuidance")->property("text").toString(), QStringLiteral("Stop simulation"));
    QTRY_VERIFY(location.fix().coordinate() != initialFix.coordinate());
    saveScreenshot(window, QStringLiteral("phone-navigation-simulation.png"));
    tap(item("startGuidance"));
    QTRY_VERIFY(!planner->guiding());
    QVERIFY(!location.fix().isValid());

    recorder.start();
    QCOMPARE(recorder.state(), TrackRecorder::Recording);
    source->report(start, 1);
    QCOMPARE(recorder.pointCount(), 1);
    const auto realFix = location.fix();
    QTRY_VERIFY(item("startGuidance") && item("startGuidance")->isVisible()
                && item("startGuidance")->isEnabled()
                && window->contentItem()->contains(sceneCenter(item("startGuidance"))));
    tap(item("startGuidance"));
    QTRY_VERIFY(planner->guiding() && location.fix() != realFix);
    const auto simulatedFix = location.fix();
    source->report({24.15, 56.92}, 8);
    QCOMPARE(recorder.pointCount(), 1);
    QCOMPARE(location.fix(), simulatedFix);
    // Drive the same timeout slot without waiting 1.5 s for each route vertex.
    for (qsizetype i = 0; i <= 3 * planner->points().size() && planner->guiding(); ++i)
        QVERIFY(QMetaObject::invokeMethod(map, "advanceSimulation", Qt::DirectConnection));
    QVERIFY(!planner->guiding());
    QCOMPARE(planner->guidance(), QStringLiteral("You have arrived."));
    QCOMPARE(location.fix().timestamp(), source->epoch.addSecs(8));
    QCOMPARE(recorder.pointCount(), 1);

    // The quick action starts playback through this same entry point.
    // Untimed playback seeds its interpolation from the first GPX vertex;
    // Android labels that seed and its approach as synthetic, not recordable.
    const auto untimedPath = directory.filePath(QStringLiteral("untimed-simulation.gpx"));
    QFile untimed(untimedPath);
    QVERIFY(untimed.open(QIODevice::WriteOnly));
    QVERIFY(untimed.write(R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>
        <trkpt lat="56.9000" lon="24.1500"/>
        <trkpt lat="56.9010" lon="24.1500"/>
        <trkpt lat="56.9020" lon="24.1500"/>
        </trkseg></trk></gpx>)") > 0);
    untimed.close();
    recorder.pause();
    QSignalSpy simulatedRecording(&location, &MapLocation::recordingFix);
    const auto playbackDb = directory.filePath(QStringLiteral("playback.sqlite"));
    QGeoCoordinate playbackFirst;
    QGeoCoordinate playbackInterpolated;
    {
    TrackRecorder playbackRecorder(tracks, location, playbackDb);
    QVERIFY(playbackRecorder.setOptions(0, 0, 50, 0));
    playbackRecorder.start();
    QCOMPARE(playbackRecorder.pointCount(), 0);
    QVERIFY(map->startGpxSimulation(QUrl::fromLocalFile(untimedPath), 1, 0));
    QCOMPARE(playbackRecorder.pointCount(), 0);
    QCOMPARE(simulatedRecording.size(), 0);
    QVERIFY(QMetaObject::invokeMethod(map, "advanceSimulation", Qt::DirectConnection));
    QVERIFY(location.fix().coordinate().latitude() > 56.900);
    QVERIFY(location.fix().coordinate().latitude() < 56.901);
    QCOMPARE(playbackRecorder.pointCount(), 0);
    QCOMPARE(simulatedRecording.size(), 0);
    QVERIFY(QMetaObject::invokeMethod(map, "advanceSimulation", Qt::DirectConnection));
    QCOMPARE(location.fix().coordinate(), QGeoCoordinate(56.901, 24.15));
    QCOMPARE(playbackRecorder.pointCount(), 1);
    playbackFirst = playbackRecorder.recordedPositions().first().coordinate();
    QCOMPARE(playbackFirst, location.fix().coordinate());
    QCOMPARE(simulatedRecording.size(), 1);
    QTest::qWait(10); // Distinct real timestamps, without weakening recorder ordering.
    QVERIFY(QMetaObject::invokeMethod(map, "advanceSimulation", Qt::DirectConnection));
    QVERIFY(location.fix().coordinate().latitude() > 56.901);
    QVERIFY(location.fix().coordinate().latitude() < 56.902);
    QCOMPARE(playbackRecorder.pointCount(), 2);
    playbackInterpolated = playbackRecorder.recordedPositions().last().coordinate();
    QCOMPARE(playbackInterpolated, location.fix().coordinate());
    QCOMPARE(simulatedRecording.size(), 2);
    map->stopGpxSimulation();
    }
    MapLocation reopenedLocation(new TestPositionSource);
    TrackRecorder reopenedPlayback(tracks, reopenedLocation, playbackDb);
    QCOMPARE(reopenedPlayback.state(), TrackRecorder::Paused);
    QCOMPARE(reopenedPlayback.pointCount(), 2);
    QCOMPARE(reopenedPlayback.recordedPositions().first().coordinate(), playbackFirst);
    QCOMPARE(reopenedPlayback.recordedPositions().last().coordinate(), playbackInterpolated);
    recorder.start();

    // A standalone GPX simulation uses the same location provider without
    // replacing its underlying real fix, and rejects invalid input atomically.
    const auto gpxPath = directory.filePath(QStringLiteral("simulation.gpx"));
    QFile gpx(gpxPath);
    QVERIFY(gpx.open(QIODevice::WriteOnly));
    QVERIFY(gpx.write(R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>
        <trkpt lat="56.9000" lon="24.1500"><time>2020-01-01T00:00:00Z</time></trkpt>
        <trkpt lat="56.9010" lon="24.1500"><time>2020-01-01T00:00:01Z</time><hdop>7</hdop></trkpt>
        <trkpt lat="56.9020" lon="24.1500"><time>2020-01-01T00:00:02Z</time></trkpt>
        </trkseg></trk></gpx>)") > 0);
    gpx.close();
    QVERIFY(!map->startGpxSimulation(QUrl::fromLocalFile(gpxPath), 9, 0));
    QVERIFY(!map->startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 100000));
    QVERIFY(map->startGpxSimulation(QUrl::fromLocalFile(gpxPath), 2, 50));
    QVERIFY(map->gpxSimulationActive());
    QVERIFY(qAbs(location.fix().coordinate().latitude() - 56.902) < 0.00001);
    QCOMPARE(recorder.pointCount(), 2);
    const auto recordedPlaybackFix = recorder.recordedPositions().constLast();
    QCOMPARE(recordedPlaybackFix, location.fix());
    source->epoch = recordedPlaybackFix.timestamp();
    source->report({24.16, 56.92}, 6);
    QCOMPARE(recorder.pointCount(), 2);
    QVERIFY(!map->startGpxSimulation(QUrl::fromLocalFile(QStringLiteral("/missing.gpx")), 1, 0));
    QVERIFY(map->gpxSimulationActive());
    map->stopGpxSimulation();
    QVERIFY(!map->gpxSimulationActive());
    QCOMPARE(location.fix().timestamp(), source->epoch.addSecs(6));
    source->report({24.17, 56.93}, 7);
    QCOMPARE(recorder.pointCount(), 3);
    QCOMPARE(recorder.recordedPositions().constLast().coordinate(), QGeoCoordinate(56.93, 24.17, 35));
    map->setRecorder(&recorder);
    QVERIFY(map->startGpxSimulation({}, 1, 0, true));
    QVERIFY(map->gpxSimulationActive());
    map->stopGpxSimulation();
}

void MapViewTest::timedGpxSimulationUsesSeed()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile gpx(directory.filePath(QStringLiteral("timed.gpx")));
    QVERIFY(gpx.open(QIODevice::WriteOnly));
    QVERIFY(gpx.write(R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>
        <trkpt lat="56.9000" lon="24.1500"><time>2020-01-01T00:00:00Z</time></trkpt>
        <trkpt lat="56.9010" lon="24.1500"><time>2020-01-01T00:00:01Z</time></trkpt>
        <trkpt lat="56.9020" lon="24.1500"><time>2020-01-01T00:00:02Z</time></trkpt>
        </trkseg></trk></gpx>)") > 0);
    gpx.close();
    MapLocation location(new TestPositionSource);
    MapView map;
    map.setLocation(&location);
    QVERIFY(map.startGpxSimulation(QUrl::fromLocalFile(gpx.fileName()), 2, 50));
    QVERIFY(qAbs(location.fix().coordinate().latitude() - 56.902) < 0.00001);
    QVERIFY(location.fix().hasAttribute(QGeoPositionInfo::GroundSpeed));
    QVERIFY(location.fix().attribute(QGeoPositionInfo::GroundSpeed) > 200);
    QVERIFY(location.fix().hasAttribute(QGeoPositionInfo::Direction));
    QVERIFY(qAbs(location.fix().attribute(QGeoPositionInfo::Direction)) < 0.1);
    map.stopGpxSimulation();
}

void MapViewTest::findsSpeedAtMatchedRoadEdge()
{
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.005, 0}, {0.010, 0}, {0.015, 0}, {0.020, 0}};
    route.roads = {{{}, 0, 1, 50.0 / 3.6}, {{}, 1, 2, 30.0 / 3.6}, {{}, 3, 4, 40}};
    QCOMPARE(route.maximumSpeedAt(-1), 0);
    QCOMPARE(route.maximumSpeedAt(4), 0);

    RouteProgress progress;
    progress.reset(route);
    const QList<double> limits{50.0 / 3.6, 30.0 / 3.6, 0, 40};
    for (qsizetype edge = 0; edge < limits.size(); ++edge) {
        const auto middle = (route.points.at(edge) + route.points.at(edge + 1)) / 2;
        const QGeoPositionInfo fix({middle.y(), middle.x()}, QDateTime::currentDateTimeUtc());
        const auto update = progress.advance(fix, route, 20);
        QVERIFY(!update.offRoute);
        QCOMPARE(update.matchedEdge, edge);
        QCOMPARE(route.maximumSpeedAt(update.matchedEdge), limits.at(edge));
    }
}

void MapViewTest::warnsAboutSpeedLimitDuringGuidance()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_PORTRAIT_FULLSCREEN"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = testMap();
    const QPointF start(24.159547, 56.92607);
    const QPointF destination(24.169659, 56.923128);
    map->restoreMaps({fixture}, start, 17);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint(destination);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);

    const auto route = RouteProvider::calculate({fixture}, start, destination, QStringLiteral("car"));
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    const auto road = std::find_if(route.roads.cbegin(), route.roads.cend(), [](const auto &span) {
        return span.maximumSpeed > 0 && span.maximumSpeed != 40;
    });
    QVERIFY(road != route.roads.cend());
    const auto position = (route.points.at(road->first) + route.points.at(road->first + 1)) / 2;
    const auto limit = QLocale().toString(qRound(road->maximumSpeed * 3.6));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto alert = [planner] {
        return planner->navigation().value(QStringLiteral("speedLimitAlert")).toString();
    };
    const auto signVisible = [&item] {
        auto *sign = item("navigationSpeedLimit");
        return sign && sign->isVisible();
    };
    QVERIFY(!window->grabWindow().isNull());
    QTRY_VERIFY(item("startGuidance") && item("startGuidance")->isVisible());
    tap(item("startGuidance"));
    QTRY_VERIFY(planner->guiding());
    QTRY_VERIFY(item("routeVoice") && item("routeVoice")->isVisible());
    QSignalSpy stopped(planner, &RoutePlanner::stopSpeaking);
    tap(item("routeVoice"));
    QTRY_VERIFY(planner->voiceMuted());
    QCOMPARE(stopped.count(), 1);
    tap(item("routeVoice"));
    QTRY_VERIFY(!planner->voiceMuted());
    QVERIFY(!planner->alwaysShowSpeedLimit());
    map->setMaximumSpeedWidgetEnabled(true);
    source->report(position, 1, 5, -1, road->maximumSpeed);
    QTRY_VERIFY(!signVisible());
    QCOMPARE(alert(), QString());
    QTRY_COMPARE(map->maximumSpeedWidget(), limit + QStringLiteral(" km/h"));
    source->report(position, 2, 5, -1, road->maximumSpeed + 3.0 / 3.6);
    QTRY_COMPARE(alert(), QStringLiteral("warning"));
    QVERIFY(!signVisible());
    source->report(position, 3, 5, -1, road->maximumSpeed + 6.0 / 3.6);
    QTRY_COMPARE(alert(), QStringLiteral("exceeded"));
    QTRY_VERIFY(signVisible());
    QCOMPARE(item("navigationSpeedLimit")->property("limit").toString(), limit);
    saveScreenshot(window, QStringLiteral("phone-speed-limit.png"));
    planner->setSpeedLimitTolerance(10);
    source->report(position, 4, 5, -1, road->maximumSpeed + 6.0 / 3.6);
    QTRY_COMPARE(alert(), QStringLiteral("warning"));
    QTRY_VERIFY(!signVisible());
    source->report(position, 5, 5, -1, road->maximumSpeed + 11.0 / 3.6);
    QTRY_COMPARE(alert(), QStringLiteral("exceeded"));
    QTRY_VERIFY(signVisible());

    tap(item("startGuidance"));
    QTRY_VERIFY(!planner->guiding());
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    revealControl(item("routeOptions"));
    QVERIFY(!window->grabWindow().isNull());
    tap(item("routeOptions"));
    continueToRouteOptions(window, touch);
    QTRY_VERIFY(item("alwaysShowSpeedLimitOption") && item("alwaysShowSpeedLimitOption")->isVisible());
    waitForLayers(window);
    revealControl(item("alwaysShowSpeedLimitOption"));
    tap(item("alwaysShowSpeedLimitOption"));
    QTRY_VERIFY(planner->alwaysShowSpeedLimit());
    auto *page = item("routeOptionsPage");
    auto *flickable = page->property("flickable").value<QQuickItem *>();
    QVERIFY(flickable);
    auto *turnOption = item("turnByTurnDirectionsOption");
    QVERIFY(turnOption);
    const auto positionOption = [flickable](QQuickItem *control) {
        auto *content = flickable->property("contentItem").value<QQuickItem *>();
        const qreal origin = flickable->property("originY").toReal();
        const qreal overflow = qMax(0.0, flickable->property("contentHeight").toReal() - flickable->height());
        const qreal target = control->mapToItem(content, QPointF()).y();
        flickable->setProperty("contentY", qBound(origin, target - flickable->height() / 2, origin + overflow));
        QTest::qWait(250);
    };
    auto *exitOption = item("speakExitNumbersOption");
    QVERIFY(exitOption);
    positionOption(exitOption);
    tap(exitOption);
    QTRY_VERIFY(!planner->speakExitNumbers());
    auto *cameraOption = item("spokenWarning-cameras");
    QVERIFY(cameraOption);
    positionOption(cameraOption);
    tap(cameraOption);
    QTRY_VERIFY(planner->spokenWarnings() & RoutePlanner::Cameras);
    positionOption(turnOption);
    tap(turnOption);
    QTRY_VERIFY(!planner->turnByTurnDirections());
    auto *gpsOption = item("spokenGpsStatus");
    QVERIFY(gpsOption);
    positionOption(gpsOption);
    saveScreenshot(window, QStringLiteral("phone-spoken-alerts.png"));
    tap(gpsOption);
    QTRY_VERIFY(!planner->speakGpsStatus());
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("closeRouteOptions")), "trigger"));
    QTRY_VERIFY(!item("routeOptionsPage"));
    waitForLayers(window);
    tap(item("startGuidance"));
    QTRY_VERIFY(planner->guiding());
    source->report(position, 6, 5, -1, -1);
    QTRY_VERIFY(signVisible());
    QCOMPARE(alert(), QString());
    source->report({24.1, 56.9}, 7, 5);
    QTRY_VERIFY(!signVisible());

    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(restored.alwaysShowSpeedLimit());
    QVERIFY(!restored.turnByTurnDirections());
    QVERIFY(!restored.speakExitNumbers());
    QVERIFY(restored.spokenWarnings() & RoutePlanner::Cameras);
    QVERIFY(!restored.speakGpsStatus());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(!restored.alwaysShowSpeedLimit());
}

void MapViewTest::selectsLinkedRoadSpeedByBearing()
{
    const RouteProvider::RoadSpeed road{{{24.16, 56.92}, {24.17, 56.92}}, 350, 50.0 / 3.6, 30.0 / 3.6};
    QCOMPARE(road.forBearing(5), 50.0 / 3.6);
    QCOMPARE(road.forBearing(175), 30.0 / 3.6);
    QCOMPARE(road.forBearing(-1), 50.0 / 3.6);
    QVERIFY(road.distanceTo({24.165, 56.92}) < 1);
    QVERIFY(road.distanceTo({24.165, 56.93}) > 70);
}

void MapViewTest::showsLinkedRoadSpeedOnPhone()
{
    const QUrl fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const auto route = RouteProvider::calculate({fixture}, {24.159547, 56.92607}, {24.169659, 56.923128},
                                                QStringLiteral("car"));
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QPointF position;
    QString expected;
    for (const auto &span : route.roads) {
        if (span.maximumSpeed <= 0 || span.maximumSpeed == 40)
            continue;
        const auto candidate = (route.points.at(span.first) + route.points.at(span.first + 1)) / 2;
        const auto road = RouteProvider::nearbyRoadSpeed({fixture}, candidate, QStringLiteral("car"));
        if (road.forward == span.maximumSpeed && road.distanceTo(candidate) < 10) {
            position = candidate;
            expected = QStringLiteral("%1 km/h").arg(QLocale().toString(qRound(span.maximumSpeed * 3.6)));
            break;
        }
    }
    QVERIFY(!expected.isEmpty());

    auto *source = new TestPositionSource;
    MapLocation location(source);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("maximum-speed.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("max_speed"), true));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{fixture}},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_PORTRAIT_FULLSCREEN"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    const auto widget = [window] { return sceneItem(window->contentItem(), QStringLiteral("linkedSpeedLimit")); };
    const auto button = sceneItem(window->contentItem(), QStringLiteral("myLocation"));
    QVERIFY(button);
    auto *touch = QTest::createTouchDevice();
    const auto recenter = [&] {
        const auto center = sceneCenter(button);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    };
    recenter();
    QTRY_VERIFY(location.following());
    source->report(position, 1, 5);
    QVERIFY(widget() && !widget()->isVisible());
    QTRY_COMPARE(map->maximumSpeedWidget(), expected);
    auto *maximumWidget = sceneItem(window->contentItem(), QStringLiteral("mapWidget-max_speed"));
    QVERIFY(maximumWidget && maximumWidget->isVisible());
    QTRY_COMPARE(maximumWidget->property("text").toString(), QStringLiteral("Maximum speed · ") + expected);
    saveScreenshot(window, QStringLiteral("phone-maximum-speed.png"));
    QVERIFY(!widget()->isVisible());
    map->routePlanner()->setAlwaysShowSpeedLimit(true);
    QTRY_VERIFY(widget()->isVisible());
    QCOMPARE(widget()->property("text").toString(), expected);
    saveScreenshot(window, QStringLiteral("phone-linked-speed-limit.png"));

    source->report(position, 2, 51);
    QTRY_VERIFY(!widget()->isVisible());
    QCOMPARE(map->maximumSpeedWidget(), QString());
    source->report(position, 3, 5);
    QTRY_VERIFY(widget()->isVisible());
    map->beginGesture({125, 200});
    map->moveGesture({155, 225});
    map->endGesture();
    QTRY_VERIFY(!location.following());
    QVERIFY(!widget()->isVisible());
    QTRY_COMPARE(map->maximumSpeedWidget(), QString());
    recenter();
    QTRY_VERIFY(widget()->isVisible());
    source->report({24.1, 56.9}, 4, 5);
    QTRY_VERIFY(!widget()->isVisible());
    QTRY_COMPARE(map->maximumSpeedWidget(), QString());

    source->report(position, 5, 5);
    QTRY_COMPARE(map->maximumSpeedWidget(), expected);
    QTRY_VERIFY(widget()->isVisible());
    QCOMPARE(widget()->property("text").toString(), expected);
}

void MapViewTest::showsSilentTurnLanesDuringGuidance()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("lanes.gpx")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" creator="OsmAndRouterV2"
        xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.01"/>
        <trkpt lat="0" lon="0.01"/><trkpt lat="0" lon="0.02"/><trkpt lat="0.02" lon="0.02"/>
        <extensions><osmand:route>
        <osmand:segment startTrkptIdx="1" length="3" segmentTime="60"
            turnType="C" skipTurn="true" turnLanes="+C,TL,KR|+C|TR|TR"/>
        <osmand:segment startTrkptIdx="3" length="2" segmentTime="60" turnType="TL"/>
        </osmand:route></extensions></trkseg></trk></gpx>)";
    QCOMPARE(file.write(gpx), gpx.size());
    file.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(file.fileName())));

    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    QVERIFY(planner->followTrack(&tracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(QTest::qWaitForWindowActive(window));
    waitForLayers(window);
    auto *guidance = sceneItem(window->contentItem(), QStringLiteral("startGuidance"));
    QVERIFY(guidance && guidance->isVisible());
    window->contentItem()->polish();
    QVERIFY(!window->grabWindow().isNull());
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(guidance);
    QVERIFY(window->geometry().size().isValid());
    QVERIFY(QRect(QPoint(), window->size()).contains(position));
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(planner->guiding());

    const auto lanes = [window] { return sceneItem(window->contentItem(), QStringLiteral("navigationLanes")); };
    QVERIFY(lanes());
    source->report({0.002, 0}, 1, 10, 90);
    QTRY_COMPARE(planner->navigation().value(QStringLiteral("turn")).toString(), QStringLiteral("TL"));
    QVERIFY(!lanes()->isVisible());
    source->report({0.004, 0}, 2, 10, 90);
    QTRY_VERIFY(lanes()->isVisible());
    const auto directions = planner->navigation().value(QStringLiteral("lanes")).toList();
    QCOMPARE(directions.size(), 4);
    QCOMPARE(directions.first().toMap().value(QStringLiteral("turns")).toStringList(),
             QStringList({QStringLiteral("C"), QStringLiteral("TL"), QStringLiteral("KR")}));
    auto *firstLane = sceneItem(window->contentItem(), QStringLiteral("navigationLane-0"));
    QVERIFY(firstLane);
    const auto *accessibleLane = QAccessible::queryAccessibleInterface(firstLane);
    QVERIFY(accessibleLane);
    QCOMPARE(accessibleLane->text(QAccessible::Name), QStringLiteral("Recommended lane 1"));
    QCOMPARE(accessibleLane->text(QAccessible::Description), QStringLiteral("Go ahead, Turn left, Keep right"));
    QCOMPARE(planner->navigation().value(QStringLiteral("turn")).toString(), QStringLiteral("TL"));
    saveScreenshot(window, QStringLiteral("phone-lane-guidance.png"));
    source->report({0.012, 0}, 3, 10, 90);
    QTRY_VERIFY(!lanes()->isVisible());
    QVERIFY(!planner->navigation().contains(QStringLiteral("lanes")));
}

void MapViewTest::tracksRouteProgress()
{
    RouteProvider::Route route{
        {{0, 0}, {0.003, 0}, {0.003, 0.003}},
        {{{0, 0}, QStringLiteral("Head east"), 334, 0},
         {{0.003, 0}, QStringLiteral("Turn left"), 334, 1}}};
    route.stopIndices = {1};
    route.edgeTimes = {60, 300};
    RouteProgress progress;
    progress.reset(route);
    auto fix = [](double lon, double lat, double bearing) {
        QGeoPositionInfo result({lat, lon}, QDateTime::currentDateTimeUtc());
        result.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
        result.setAttribute(QGeoPositionInfo::Direction, bearing);
        return result;
    };
    // Android retains routeIndex == currentRoute and skips only earlier points.
    // At the exact start currentRoute is zero even though a first edge is matched.
    const auto atStart = progress.advance(fix(0, 0, 90), route, 12);
    QCOMPARE(atStart.currentNode, qsizetype(0));
    QCOMPARE(atStart.matchedEdge, qsizetype(0));
    QVERIFY(qsizetype(1) >= atStart.currentNode);

    // At node zero, deviation is measured from the first route point.
    const auto nearStart = progress.advance(fix(0.00027, 0, 90), route, 12, 20);
    QCOMPARE(nearStart.currentNode, qsizetype(0));
    QVERIFY(nearStart.offRoute);
    const auto withinLimit = progress.advance(fix(0.00027, 0, 90), route, 12, 40);
    QCOMPARE(withinLimit.currentNode, qsizetype(0));
    QVERIFY(!withinLimit.offRoute);

    // The first-node deviation obeys the same recalculation preference as
    // deviations after the route has advanced.
    {
        RoutePlanner planner;
        planner.m_route = route;
        planner.m_destinationSet = true;
        planner.m_end = route.points.last();
        planner.m_state = RoutePlanner::Ready;
        planner.setRouteRecalculationDistance(20);
        planner.setWrongDirectionRecalculation(false);
        planner.setOffRouteRecalculation(false);
        planner.startGuidance();
        const auto firstFix = fix(0.00027, 0, 90);
        planner.updatePosition(firstFix);
        QCOMPARE(planner.m_latestProgress.currentNode, qsizetype(0));
        QVERIFY(planner.m_latestProgress.offRoute);
        QCOMPARE(planner.guidance(), QStringLiteral("Off route"));

        planner.setOffRouteRecalculation(true);
        planner.updatePosition(firstFix);
        QCOMPARE(planner.guidance(), QStringLiteral("Recalculating route…"));
    }

    progress.reset(route);
    const auto start = progress.advance(fix(0.001, 0, 90), route, 12, 20);
    QCOMPARE(start.currentNode, qsizetype(1));
    QCOMPARE(start.matchedEdge, qsizetype(0));
    QVERIFY(!start.offRoute);
    QVERIFY(qsizetype(1) >= start.currentNode);
    // For routeIndex 1 Android asks getDistanceToPoint(projection, 0).
    // Its integer route-distance part is zero because 0 <= currentRoute;
    // it then adds distance to node 1, before subtracting lateral deviation.
    const QGeoCoordinate fixOnFirstEdge(0, 0.001);
    const QGeoCoordinate firstEdgeEnd(0, 0.003);
    const QGeoCoordinate waypointProjection(0, 0.0015);
    const int androidDistance = int(fixOnFirstEdge.distanceTo(firstEdgeEnd));
    const double projectedWaypointDistance = fixOnFirstEdge.distanceTo(waypointProjection);
    QVERIFY(androidDistance > 220 && androidDistance < 225);
    QVERIFY(projectedWaypointDistance > 55 && projectedWaypointDistance < 57);
    QVERIFY(androidDistance > projectedWaypointDistance + 160);
    QCOMPARE(start.instruction, QStringLiteral("Turn left"));
    QVERIFY(start.nextTurn > 210 && start.nextTurn < 230);
    QVERIFY(start.remaining > 550 && start.remaining < 570);
    QVERIFY(std::abs(start.remainingSeconds - 340) < 1);
    QCOMPARE(start.passedStops, 0);
    QVERIFY(progress.advance(fix(0.001, -0.003, 90), route, 12).offRoute);
    progress.reset(route);
    QVERIFY(!progress.advance(fix(0.001, -0.0005, 90), route, 12).offRoute);
    progress.reset(route);
    QVERIFY(progress.advance(fix(0.001, -0.0005, 90), route, 12, 50).offRoute);
    progress.reset(route);
    QVERIFY(!progress.advance(fix(0.001, -0.0005, 90), route, 12, 100).offRoute);
    progress.reset(route);
    progress.advance(fix(0.001, 0, 90), route, 12);
    const auto afterTurn = progress.advance(fix(0.003, 0.001, 0), route, 12);
    QCOMPARE(afterTurn.currentNode, qsizetype(2));
    QCOMPARE(afterTurn.matchedEdge, qsizetype(1));
    QVERIFY(qsizetype(1) < afterTurn.currentNode);
    QVERIFY(qsizetype(2) >= afterTurn.currentNode);
    QVERIFY(afterTurn.instruction.isEmpty());
    QVERIFY(!afterTurn.offRoute);
    QVERIFY(!afterTurn.arrived);
    QVERIFY(afterTurn.remaining > 210 && afterTurn.remaining < 230);
    QVERIFY(std::abs(afterTurn.remainingSeconds - 200) < 1);
    QCOMPARE(afterTurn.passedStops, 1);
    const auto exactDestination = progress.advance(fix(0.003, 0.003, 0), route, 12);
    QVERIFY(exactDestination.arrived);
    QCOMPARE(exactDestination.spokenDistance, 0.0);

    // Exercise the planner transitions, not just the geometry counter.
    QTemporaryDir navigationDirectory;
    QVERIFY(navigationDirectory.isValid());
    QSettings navigationSettings(navigationDirectory.filePath(QStringLiteral("route.ini")), QSettings::IniFormat);
    {
        RouteAnnouncements timing;
        const auto limit = int(RouteProvider::profileSpeed(QStringLiteral("car")) * 22);
        QVERIFY(!timing.intermediateTurnArrival(0, 2 * limit + 2, QStringLiteral("car"), RouteAnnouncements::Prepare));
        QVERIFY(timing.intermediateTurnArrival(0, 2 * limit + 1, QStringLiteral("car"), RouteAnnouncements::Prepare));
        QVERIFY(!timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach, true));
        QVERIFY(!timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        QVERIFY(timing.intermediateTurnArrival(1, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        timing.reset();
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        timing.update(0, 200, 12.5, QStringLiteral("car"), false);
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        timing.update(1, 200, 12.5, QStringLiteral("car"), false);
        timing.update(0, 200, 12.5, QStringLiteral("car"), false);
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));

        RoutePlanner turnStop;
        turnStop.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
        turnStop.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
        turnStop.m_route.points = {{0, 0}, {0.0045, 0}, {0.006, 0}};
        turnStop.m_route.steps = {{{0.0045, 0}, QStringLiteral("Turn left"), 500, 1, QStringLiteral("TL")}};
        turnStop.m_route.stopIndices = {1};
        turnStop.m_progress.reset(turnStop.m_route, {{0.0045, 0}});
        QGeoPositionInfo moving(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        moving.setAttribute(QGeoPositionInfo::GroundSpeed, 25);
        const auto atTurn = turnStop.m_progress.advance(moving, turnStop.m_route, 12);
        QVERIFY(atTurn.guidanceIntermediate);
        QSignalSpy recordedTurn(&turnStop, &RoutePlanner::speakCommands);
        turnStop.announce(atTurn, moving);
        QCOMPARE(recordedTurn.size(), 1);
        turnStop.announce(atTurn, moving, true);
        QCOMPARE(recordedTurn.size(), 2);
        const auto repeatedCommands = recordedTurn.last().at(1).toList();
        QCOMPARE(repeatedCommands.size(), 2);
        QCOMPARE(repeatedCommands.last().toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("and_arrive_intermediate"));
        QVERIFY(recordedTurn.last().first().toString().contains(QStringLiteral("intermediate destination")));
        turnStop.announce(atTurn, moving);
        QCOMPARE(recordedTurn.size(), 2);
        const auto recordedCommands = recordedTurn.first().at(1).toList();
        QCOMPARE(recordedCommands.size(), 2);
        QCOMPARE(recordedCommands.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
        QCOMPARE(recordedCommands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("and_arrive_intermediate"));
        QVERIFY(recordedTurn.first().first().toString().contains(QStringLiteral("intermediate destination")));
        QTemporaryDir voiceDirectory;
        QVERIFY(voiceDirectory.isValid());
        QVERIFY(MapDownloadFixtures::writeFile(voiceDirectory.filePath(QStringLiteral("en_0.voice.zip")),
            MapDownloadFixtures::archiveBytes({
                {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                              "function turn(){return 'turn.ogg';} "
                              "function and_arrive_intermediate(){return 'missing.ogg';}"},
                {"turn.ogg", "audio"}})));
        RecordedVoice voice(voiceDirectory.path());
        QSignalSpy started(&voice, &RecordedVoice::clipStarted);
        const bool dispatched = voice.dispatchCommands(turnStop.voiceProvider(), false, false,
                                                        UnitFormatter::KilometersMeters, recordedCommands);
        QVERIFY(!dispatched);
        QVERIFY(started.isEmpty());
        // main.cpp speaks the supplied text when dispatchCommands rejects.
        const auto fallbackText = dispatched ? QString() : recordedTurn.first().first().toString();
        QVERIFY(fallbackText.contains(QStringLiteral("Turn left")));
        QVERIFY(fallbackText.contains(QStringLiteral("intermediate destination")));
        turnStop.announce(atTurn, moving);
        QCOMPARE(recordedTurn.size(), 2);

        // Unknown recorded maneuver falls back to complete text, including arrival.
        turnStop.m_route.steps[0].turn = QStringLiteral("unsupported");
        turnStop.m_progress.reset(turnStop.m_route, {{0.0045, 0}});
        turnStop.m_announcements.reset();
        QSignalSpy fallbackSpeech(&turnStop, &RoutePlanner::speak);
        turnStop.announce(turnStop.m_progress.advance(moving, turnStop.m_route, 12), moving);
        QCOMPARE(fallbackSpeech.size(), 1);
        QVERIFY(fallbackSpeech.first().first().toString().contains(QStringLiteral("intermediate destination")));
    }
    RoutePlanner planner;
    planner.setSettings(navigationSettings);
    planner.m_route = route;
    planner.m_stops = {{0.003, 0}};
    planner.m_profile = QStringLiteral("pedestrian");
    planner.m_end = {0.003, 0.003};
    planner.m_destinationSet = true;
    planner.m_state = RoutePlanner::Ready;
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    QSignalSpy stopped(&planner, &RoutePlanner::stopSpeaking);
    QSignalSpy intermediate(&planner, &RoutePlanner::intermediateArrived);
    planner.startGuidance();
    planner.updatePosition(fix(0.003, 0.001, 0));
    QCOMPARE(speech.count(), 1);
    QCOMPARE(speech.last().first().toString(), QStringLiteral("Intermediate destination reached."));
    QVERIFY(planner.guiding());
    QCOMPARE(intermediate.count(), 1);
    QVERIFY(planner.stops().isEmpty());
    QVERIFY(navigationSettings.value(QStringLiteral("navigation/activeRoute")).toMap()
                .value(QStringLiteral("stops")).toList().isEmpty());
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(0.003, 0.003));
    {
        // Resume without an offline-map fixture, while preserving the saved stops.
        auto saved = navigationSettings.value(QStringLiteral("navigation/activeRoute")).toMap();
        saved.insert(QStringLiteral("profile"), RouteProvider::aircraftProfile);
        navigationSettings.setValue(QStringLiteral("navigation/activeRoute"), saved);
        RoutePlanner reopened;
        reopened.setSettings(navigationSettings);
        QVERIFY(reopened.resumePending());
        reopened.restoreNavigation(nullptr, fix(0.003, 0.001, 0));
        QTRY_VERIFY(reopened.guiding());
        QVERIFY(reopened.stops().isEmpty());
        QCOMPARE(reopened.nextTarget(), QGeoCoordinate(0.003, 0.003));
    }
    planner.updatePosition(fix(0.003, 0.0011, 0));
    QCOMPARE(intermediate.count(), 1);
    QCOMPARE(speech.count(), 1);
    planner.updatePosition(fix(0.003, 0.003, 0));
    QCOMPARE(speech.count(), 2);
    QCOMPARE(speech.last().first().toString(), QStringLiteral("You have arrived."));
    QVERIFY(!navigationSettings.contains(QStringLiteral("navigation/activeRoute")));
    QCOMPARE(stopped.count(), 2); // Start and destination; no stop after arrival speech.
    planner.updatePosition(fix(0.003, 0.00295, 0));
    QCOMPARE(speech.count(), 2);
    planner.finishArrival();
    QCOMPARE(speech.count(), 2);

    RoutePlanner muted;
    muted.m_route = route;
    muted.m_stops = {{0.003, 0}};
    muted.m_destinationSet = true;
    muted.m_state = RoutePlanner::Ready;
    muted.setVoiceMuted(true);
    QSignalSpy mutedSpeech(&muted, &RoutePlanner::speak);
    muted.startGuidance();
    muted.updatePosition(fix(0.003, 0.001, 0));
    muted.updatePosition(fix(0.003, 0.00295, 0));
    QCOMPARE(mutedSpeech.count(), 0);
    QVERIFY(!muted.guiding());

    RoutePlanner disabled;
    disabled.m_route = route;
    disabled.m_stops = {{0.003, 0}};
    disabled.m_destinationSet = true;
    disabled.m_state = RoutePlanner::Ready;
    disabled.setVoiceProvider(QStringLiteral("disabled"));
    QSignalSpy disabledSpeech(&disabled, &RoutePlanner::speak);
    disabled.startGuidance();
    disabled.updatePosition(fix(0.003, 0.001, 0));
    disabled.updatePosition(fix(0.003, 0.00295, 0));
    QCOMPARE(disabledSpeech.count(), 0);
    QVERIFY(disabled.arrivalPending());
}

void MapViewTest::advisesTurnAroundAfterSustainedWrongDirection()
{
    RoutePlanner planner;
    planner.setOffRouteRecalculation(false);
    planner.setWrongDirectionRecalculation(false);
    planner.m_route.points = {{0, 0}, {0, 0.02}};
    planner.m_state = RoutePlanner::Ready;
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    planner.startGuidance();

    const auto report = [&](int seconds, double direction) {
        QGeoPositionInfo fix({0.005, 0}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
        fix.setAttribute(QGeoPositionInfo::Direction, direction);
        planner.updatePosition(fix);
    };
    const auto turnAround = QStringLiteral("Make a U-turn when possible.");
    report(1, 180);
    report(11, 180);
    QVERIFY(speech.isEmpty());
    report(12, 180);
    QCOMPARE(speech.count(), 1);
    QCOMPARE(speech.takeFirst().first().toString(), turnAround);
    report(13, 180);
    QVERIFY(speech.isEmpty());

    report(14, 0);
    QVERIFY(planner.guidance() != turnAround);
    speech.clear();
    report(15, 180);
    report(21, 100);
    report(22, 180);
    report(32, 180);
    QVERIFY(speech.isEmpty());
    report(33, 180);
    QCOMPARE(speech.count(), 1);
    QCOMPARE(speech.takeFirst().first().toString(), turnAround);
}

void MapViewTest::estimatesTunnelPositionDuringGpsLoss()
{
    RoutePlanner planner;
    planner.m_route.points = {{0, 0}, {0, 0.001}, {0, 0.002}, {0, 0.004}};
    planner.m_route.alarms = {{RouteProvider::AlarmType::Tunnel, 1, 2}};
    planner.m_route.roads = {{{}, 1, 2, 10}};
    planner.m_state = RoutePlanner::Ready;
    planner.startGuidance();

    QGeoPositionInfo fix({0.0011, 0, 25}, QDateTime::fromSecsSinceEpoch(1, QTimeZone::UTC));
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 18);
    fix.setAttribute(QGeoPositionInfo::Direction, 0);
    planner.updatePosition(fix);
    QVERIFY(!planner.estimateTunnelPosition(1999).isValid());
    const auto estimate = planner.estimateTunnelPosition(2000);
    QVERIFY(estimate.isValid());
    QCOMPARE(estimate.attribute(QGeoPositionInfo::GroundSpeed), 10.0);
    QCOMPARE(estimate.coordinate().altitude(), 25.0);
    QVERIFY(std::abs(estimate.coordinate().distanceTo(fix.coordinate()) - 20) < 0.1);
    QVERIFY(!planner.estimateTunnelPosition(21'000).isValid());
    // Android extrapolates the final tunnel segment, not the next road,
    // and stops once the extrapolation reaches 100 metres.
    RouteProvider::Route turnRoute;
    turnRoute.points = {{0, 0}, {0, 0.001}, {0.003, 0.001}};
    turnRoute.alarms = {{RouteProvider::AlarmType::Tunnel, 0, 1}};
    RouteProgress turnProgress;
    turnProgress.reset(turnRoute);
    QGeoPositionInfo tunnelFix({0.0009, 0, 25}, QDateTime::fromSecsSinceEpoch(1, QTimeZone::UTC));
    tunnelFix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
    tunnelFix.setAttribute(QGeoPositionInfo::Direction, 0);
    const auto turnUpdate = turnProgress.advance(tunnelFix, turnRoute, 10);
    const auto exitEstimate = turnProgress.estimateInTunnel(tunnelFix, turnUpdate, turnRoute, 4000);
    QVERIFY(exitEstimate.isValid());
    QVERIFY(exitEstimate.coordinate().latitude() > 0.001);
    QVERIFY(std::abs(exitEstimate.coordinate().longitude()) < 0.00001);
    QVERIFY(!turnProgress.estimateInTunnel(tunnelFix, turnUpdate, turnRoute, 12'000).isValid());
    RouteProvider::Route boundaryRoute;
    boundaryRoute.points = {{0, 0}, {0, 0.002}};
    boundaryRoute.alarms = {{RouteProvider::AlarmType::Tunnel, 0, 1}};
    RouteProgress boundaryProgress;
    boundaryProgress.reset(boundaryRoute);
    RouteProgress::Update boundaryUpdate;
    boundaryUpdate.matchedEdge = 0;
    boundaryUpdate.remaining = 100;
    const auto atExit = boundaryProgress.estimateInTunnel(tunnelFix, boundaryUpdate, boundaryRoute, 10'000);
    QVERIFY(atExit.isValid());
    QVERIFY(atExit.coordinate().distanceTo(QGeoCoordinate(0.002, 0)) < 0.01);
    const auto beforeCutoff = boundaryProgress.estimateInTunnel(tunnelFix, boundaryUpdate, boundaryRoute, 19'999);
    QVERIFY(beforeCutoff.isValid());
    QVERIFY(!boundaryProgress.estimateInTunnel(tunnelFix, boundaryUpdate, boundaryRoute, 20'000).isValid());
    QVERIFY(!boundaryProgress.estimateInTunnel(tunnelFix, boundaryUpdate, boundaryRoute, 20'001).isValid());
    boundaryRoute.points.append(boundaryRoute.points.last());
    boundaryRoute.alarms = {{RouteProvider::AlarmType::Tunnel, 0, 2}};
    boundaryProgress.reset(boundaryRoute);
    QVERIFY(!boundaryProgress.estimateInTunnel(tunnelFix, boundaryUpdate, boundaryRoute, 11'000).isValid());
    planner.updatePosition(estimate, true);
    QVERIFY(planner.progressForFix(estimate));
    QCOMPARE(planner.estimateTunnelPosition(2000), estimate);

    MapView map;
    auto *source = new TestPositionSource;
    MapLocation location(source);
    map.setLocation(&location);
    auto *navigation = map.routePlanner();
    navigation->m_route = planner.m_route;
    navigation->m_state = RoutePlanner::Ready;
    planner.clear();
    QVERIFY(!planner.progressForFix(estimate));
    QSignalSpy recordedFixes(&location, &MapLocation::deviceFixProcessed);
    QSignalSpy navigableFixes(&location, &MapLocation::positionForNavigation);
    navigation->startGuidance();
    source->report({0, 0.0011}, 1, 10, 0, 18);
    const auto measuredCheckpoint = navigation->m_latestFix;
    auto inaccurate = measuredCheckpoint;
    inaccurate.setTimestamp(measuredCheckpoint.timestamp().addMSecs(100));
    inaccurate.setCoordinate(QGeoCoordinate(0.0013, 0));
    inaccurate.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    emit source->positionUpdated(inaccurate);
    QCOMPARE(location.fix(), inaccurate);
    QCOMPARE(navigation->m_latestFix, measuredCheckpoint);
    QVERIFY(QMetaObject::invokeMethod(&map, "advanceTunnelEstimate", Qt::DirectConnection));
    QCOMPARE(location.fix(), inaccurate);
    QVERIFY(!navigation->m_tunnelEstimated);
    source->report({0, 0.0011}, 2, 10, 0, 18);
    QVERIFY(QMetaObject::invokeMethod(&map, "advanceTunnelEstimate", Qt::DirectConnection));
    QVERIFY(navigableFixes.last().at(1).toBool());
    QCOMPARE(recordedFixes.size(), 3);
    QCOMPARE(location.deviceCoordinate().latitude(), 0.0011);
    QVERIFY(location.coordinate().latitude() > 0.0011);
    auto laterInaccurate = navigation->m_latestFix;
    laterInaccurate.setTimestamp(laterInaccurate.timestamp().addMSecs(100));
    laterInaccurate.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    emit source->positionUpdated(laterInaccurate);
    QVERIFY(QMetaObject::invokeMethod(&map, "advanceTunnelEstimate", Qt::DirectConnection));
    QVERIFY(navigation->m_tunnelEstimated);
    QVERIFY(navigableFixes.last().at(1).toBool());
    QVERIFY(QMetaObject::invokeMethod(&navigation->m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QVERIFY(!navigation->m_gpsLost);

    source->report({0, 0.0029}, 3, 10, 0, 18);
    QCOMPARE(recordedFixes.size(), 5);
    QVERIFY(!navigableFixes.last().at(1).toBool());
    QCOMPARE(location.coordinate(), location.deviceCoordinate());
    const auto lastMeasured = navigation->m_latestFix;
    QVERIFY(QMetaObject::invokeMethod(&navigation->m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QVERIFY(navigation->m_gpsLost);
    QVERIFY(!location.fix().isValid());
    QCOMPARE(navigation->m_latestFix, lastMeasured);
    QCOMPARE(location.deviceCoordinate(), lastMeasured.coordinate());
    location.beginSimulation();
    location.setSimulatedFix(lastMeasured);
    location.clearLostFix();
    QCOMPARE(location.fix(), lastMeasured);
    location.endSimulation();
    QVERIFY(!location.fix().isValid());
    QCOMPARE(location.deviceCoordinate(), lastMeasured.coordinate());
    emit source->positionUpdated(lastMeasured);
    QVERIFY(!location.fix().isValid());
    source->report({0, 0.00295}, 4, 10, 0, 18);
    QVERIFY(location.fix().isValid());
    QVERIFY(!navigation->m_gpsLost);
    navigation->stopGuidance();
    QVERIFY(!navigation->estimateTunnelPosition(2000).isValid());
}

void MapViewTest::timesSpokenManeuvers()
{
    using Prompt = RouteAnnouncements;
    const auto car = QStringLiteral("car");
    const auto bicycle = QStringLiteral("bicycle");
    const auto pedestrian = QStringLiteral("pedestrian");
    RouteAnnouncements voice;
    QCOMPARE(voice.update(0, 1700, 12.5, car, false), Prompt::None);
    QCOMPARE(voice.update(0, 1550, 12.5, car, false), Prompt::Continue);
    QCOMPARE(voice.update(0, 1400, 12.5, car, false), Prompt::Prepare);
    QCOMPARE(voice.update(0, 1350, 12.5, car, false), Prompt::None);
    QCOMPARE(voice.update(0, 500, 25, car, false), Prompt::Approach);
    QCOMPARE(voice.update(0, 170, 12.5, car, false), Prompt::None);
    QCOMPARE(voice.update(0, 50, 2.5, car, false), Prompt::None);
    QCOMPARE(voice.update(0, 15, 2.5, car, false), Prompt::Now);
    QCOMPARE(voice.update(0, 8, 2.5, car, false), Prompt::None);
    QCOMPARE(voice.update(1, 1200, 12.5, car, true), Prompt::None);
    QCOMPARE(voice.update(1, 210, 12.5, car, true), Prompt::Approach);

    voice.reset();
    QCOMPARE(voice.update(0, 300, 2.77, bicycle, false), Prompt::Prepare);
    QCOMPARE(voice.update(0, 45, 2.77, bicycle, false), Prompt::Approach);
    QCOMPARE(voice.update(0, 12, 2.77, bicycle, false), Prompt::Now);

    voice.reset();
    QCOMPARE(voice.update(0, 113, 1.11, pedestrian, false), Prompt::None);
    QCOMPARE(voice.update(0, 15, 1.11, pedestrian, false), Prompt::None);
    QCOMPARE(voice.update(0, 10, 1.11, pedestrian, false), Prompt::Now);

    QVERIFY(Prompt::includesFollowingTurn(Prompt::Now, 187, 25, car));
    QVERIFY(!Prompt::includesFollowingTurn(Prompt::Now, 188, 25, car));
    QVERIFY(Prompt::includesFollowingTurn(Prompt::Approach, 374, 25, car));
    QVERIFY(!Prompt::includesFollowingTurn(Prompt::Approach, 374, 12.5, car));
    QVERIFY(!Prompt::includesFollowingTurn(Prompt::Prepare, 1, 25, car));
    voice.reset();
    QCOMPARE(voice.update(0, 100, 12.5, car, false, 1.5), Prompt::Now);
    voice.reset();
    QVERIFY(voice.update(0, 100, 12.5, car, false, 0.5) != Prompt::Now);
    voice.reset();
    QCOMPARE(voice.update(0, 10, 1.11, pedestrian, false, 0.5), Prompt::None);
    QCOMPARE(voice.update(0, 6, 1.11, pedestrian, false, 0.5), Prompt::Now);
    voice.reset();
    QCOMPARE(voice.update(0, 10, 0.5, pedestrian, false, 0.5), Prompt::Now);

    voice.reset();
    QCOMPARE(voice.update(0, 60001, 200, QStringLiteral("aircraft"), false), Prompt::None);
    QCOMPARE(voice.update(0, 60000, 200, QStringLiteral("aircraft"), false), Prompt::Prepare);
    QCOMPARE(voice.update(0, 55000, 200, QStringLiteral("aircraft"), false), Prompt::Continue);
    QCOMPARE(voice.update(0, 22999, 200, QStringLiteral("aircraft"), false), Prompt::Prepare);
    voice.reset();
    QCOMPARE(voice.update(0, 50000, 200, QStringLiteral("aircraft"), false), Prompt::None);
    QCOMPARE(voice.update(0, 49000, 200, QStringLiteral("aircraft"), false), Prompt::None);
    voice.reset();
    QCOMPARE(voice.update(0, 60100, 200, QStringLiteral("aircraft"), false), Prompt::None);
    QCOMPARE(voice.update(0, 60000, 200, QStringLiteral("aircraft"), false), Prompt::Prepare);
    QCOMPARE(voice.update(0, 58099, 200, QStringLiteral("aircraft"), false), Prompt::Continue);
    QCOMPARE(voice.update(0, 57000, 200, QStringLiteral("aircraft"), false), Prompt::None);
    voice.reset();
    QCOMPARE(voice.update(0, 70000, 200, QStringLiteral("aircraft"), false), Prompt::None);
    QCOMPARE(voice.update(0, 67999, 200, QStringLiteral("aircraft"), false), Prompt::Continue);
    QCOMPARE(voice.update(0, 60000, 200, QStringLiteral("aircraft"), false), Prompt::Prepare);
}

void MapViewTest::measuresDistanceToFollowingTurn()
{
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.003, 0}, {0.003, 0.001}, {0.003, 0.003}, {0.001, 0.003}};
    route.steps = {
        {{0.003, 0}, QStringLiteral("Turn left"), 0, 1},
        {{0.003, 0}, QStringLiteral("Duplicate turn"), 0, 1},
        {{0.003, 0.001}, QStringLiteral("Keep straight"), 0, 2},
        {{0.003, 0.003}, QStringLiteral("Turn left again"), 0, 3}
    };
    route.steps[2].skipSpeech = true;
    RouteProgress progress;
    progress.reset(route);
    auto fix = [](double lon, double lat) {
        return QGeoPositionInfo({lat, lon}, QDateTime::currentDateTimeUtc());
    };

    const auto first = progress.advance(fix(0.001, 0), route, 12);
    QCOMPARE(first.spokenStep, 0);
    // The next speakable direction shares this point. Android does not
    // skip it to announce a later turn: its zero distance suppresses it.
    QCOMPARE(first.followingStep, -1);
    QCOMPARE(first.followingDistance, 0);
    route.steps[1].skipSpeech = true;
    RouteProgress withoutDuplicate;
    withoutDuplicate.reset(route);
    const auto following = withoutDuplicate.advance(fix(0.001, 0), route, 12);
    QCOMPARE(following.followingStep, 3);
    QVERIFY(following.followingDistance > 330 && following.followingDistance < 340);
    const auto second = progress.advance(fix(0.003, 0.002), route, 12);
    QCOMPARE(second.spokenStep, 3);
    QCOMPARE(second.followingStep, -1);
    QCOMPARE(second.followingDistance, 0);
}

void MapViewTest::spokenStreetNames()
{
    QTemporaryDir voiceDir;
    QVERIFY(voiceDir.isValid());
    QSettings voiceSettings(voiceDir.filePath(QStringLiteral("voice.ini")), QSettings::IniFormat);
    RoutePlanner voicePlanner;
    voicePlanner.setSettings(voiceSettings);
voicePlanner.setAvailableVoiceEngines({QStringLiteral("mock"), QStringLiteral("recorded:en_0.voice.zip")});
    QCOMPARE(voicePlanner.voiceProvider(), QStringLiteral("auto"));
    voicePlanner.setVoiceMuted(true);
    voicePlanner.setVoiceProvider(QStringLiteral("disabled"));
    QVERIFY(voicePlanner.voiceMuted());
    voicePlanner.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(voicePlanner.voiceProvider(), QStringLiteral("auto"));
    voicePlanner.setVoiceProvider(QStringLiteral("mock"));
    voicePlanner.setVoiceProvider(QStringLiteral("unknown"));
    QCOMPARE(voicePlanner.voiceProvider(), QStringLiteral("mock"));
    RoutePlanner voiceRestored;
    voiceRestored.setSettings(voiceSettings);
    QCOMPARE(voiceRestored.voiceProvider(), QStringLiteral("disabled"));
    QVERIFY(voiceRestored.voiceMuted());
    voiceRestored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(voiceRestored.voiceProvider(), QStringLiteral("mock"));
QCOMPARE(voiceRestored.voiceProviders().last().toMap().value(QStringLiteral("value")).toString(),
QStringLiteral("mock"));
voicePlanner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
RoutePlanner recordedRestored;
recordedRestored.setSettings(voiceSettings);
recordedRestored.setProfile(QStringLiteral("bicycle"));
QCOMPARE(recordedRestored.voiceProvider(), QStringLiteral("recorded:en_0.voice.zip"));
    QCOMPARE(RouteAnnouncements::spokenStreet(QStringLiteral("SR-12"), QStringLiteral("Main Dr."),
                                               QStringLiteral("en_US")),
             QStringLiteral("S R 12; Main Dr"));
    QCOMPARE(RouteAnnouncements::spokenStreet(QString(), QStringLiteral("Straße/West"),
                                               QStringLiteral("en")),
             QStringLiteral("Strasse, West"));
    QCOMPARE(RouteAnnouncements::spokenStreet(QStringLiteral("St 5"), QStringLiteral("Straße"),
                                               QStringLiteral("de")),
             QStringLiteral("S T 5, Straße"));
    QVERIFY(RouteAnnouncements::spokenStreet({}, {}, QStringLiteral("en")).isEmpty());
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(planner.speakStreetNames());
    QVERIFY(planner.speakExitNumbers());
    planner.setSpeakStreetNames(false);
    planner.setSpeakExitNumbers(false);
    planner.setProfile(QStringLiteral("bicycle"));
    QVERIFY(planner.speakStreetNames());
    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(!restored.speakStreetNames());
    QVERIFY(!restored.speakExitNumbers());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(restored.speakStreetNames());
}

void MapViewTest::selectsRecordedVoiceAndPlaysTurnWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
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
    const auto tap = [window, touch](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    tap(item("routeOptions"));
    continueToRouteOptions(window, touch, QStringLiteral("routeSheetVoiceSettings"));
    waitForLayers(window);
    QTRY_VERIFY(item("routeOptionsPage") && item("voiceProvider"));
    auto *options = item("routeOptionsPage")->property("flickable").value<QQuickItem *>();
    QVERIFY(options);
    auto *provider = item("voiceProvider");
    const auto point = provider->mapToItem(options, QPointF(0, provider->height() / 2));
    options->setProperty("contentY", options->property("contentY").toReal() + point.y() - options->height() / 2);
    QTest::qWait(250);
    tap(provider);
    auto *popup = qvariant_cast<QObject *>(provider->property("popup"));
    QVERIFY(popup);
    QTRY_VERIFY(popup->property("opened").toBool());
    auto *choices = qvariant_cast<QQuickItem *>(popup->property("contentItem"));
    QTRY_VERIFY(sceneItem(choices, QStringLiteral("voiceProvider-2")));
    tap(sceneItem(choices, QStringLiteral("voiceProvider-2")));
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
    planner->m_route.points = {{0, 0}, {0.003, 0}, {0.003, 0.003}};
    planner->m_route.steps = {{{0.003, 0}, QStringLiteral("Turn left"), 333, 1, QStringLiteral("TL"), false, {},
                               QStringLiteral("Main Street"), QStringLiteral("A12"), QString()}};
    planner->m_progress.reset(planner->m_route);
    planner->m_announcements.reset();
    QGeoPositionInfo fix({0, 0.001}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    fix.setAttribute(QGeoPositionInfo::Direction, 90);
    const auto progress = planner->m_progress.advance(fix, planner->m_route, 12);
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

void MapViewTest::speaksFollowingRightUTurnApproach()
{
    RoutePlanner planner;
    planner.m_route.steps = {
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

void MapViewTest::speaksNamedRouteTurns()
{
    // Forced repeat bypasses Android's long-prepare end window, even for cars.
    const double defaultSpeed = RouteProvider::profileSpeed(QStringLiteral("car"));
    const int longPrepare = int(defaultSpeed * 300);
    QCOMPARE(RouteAnnouncements::repeat(longPrepare, defaultSpeed, QStringLiteral("car")),
             RouteAnnouncements::Prepare);
    QCOMPARE(RouteAnnouncements::repeat(longPrepare + 1, defaultSpeed, QStringLiteral("car")),
             RouteAnnouncements::Continue);
    QCOMPARE(RouteAnnouncements::repeat(std::numeric_limits<double>::quiet_NaN(), defaultSpeed,
                                         QStringLiteral("car")), RouteAnnouncements::None);
    {
        RoutePlanner planner;
        planner.m_route.steps = {
            {{0.001, 0}, QStringLiteral("Turn left"), 0, 1, QStringLiteral("TL")},
            {{0.002, 0}, QString(), 0, 2, QStringLiteral("TR")}
        };
        planner.m_route.steps[1].streetName = QStringLiteral("Main Street");
        RouteProgress::Update progress{};
        progress.spokenStep = 0;
        progress.spokenDistance = 1;
        progress.followingStep = 1;
        progress.followingDistance = 10;
        QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 1);
        QSignalSpy speech(&planner, &RoutePlanner::speak);
        planner.setSpeakStreetNames(true);
        planner.announce(progress, fix);
        QCOMPARE(speech.size(), 1);
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("Main Street")));
        planner.m_announcements.reset();
        planner.setSpeakStreetNames(false);
        planner.announce(progress, fix);
        QCOMPARE(speech.size(), 1);
        QVERIFY(!speech.takeFirst().first().toString().contains(QStringLiteral("Then in")));
    }
    {
        RoutePlanner emptyInstruction;
        emptyInstruction.m_route.steps = {{{0.001, 0}, QString(), 0, 1, QStringLiteral("TL")}};
        auto &step = emptyInstruction.m_route.steps[0];
        auto progress = RouteProgress::Update{};
        progress.spokenStep = 0;
        progress.spokenDistance = 1;
        QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 1.0);
        QSignalSpy speech(&emptyInstruction, &RoutePlanner::speak);
        emptyInstruction.setSpeakStreetNames(true);
        emptyInstruction.setSpeakExitNumbers(false);
        step.streetName = QStringLiteral("Main Street");
        emptyInstruction.announce(progress, fix);
        QCOMPARE(speech.size(), 1);
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("Main Street")));
        emptyInstruction.m_announcements.reset();
        emptyInstruction.setSpeakStreetNames(false);
        emptyInstruction.announce(progress, fix);
        QVERIFY(speech.isEmpty());
        emptyInstruction.m_announcements.reset();
        emptyInstruction.setSpeakExitNumbers(true);
        step.exitRef = QStringLiteral("24A");
        emptyInstruction.announce(progress, fix);
        QCOMPARE(speech.size(), 1);
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("24 A")));
        emptyInstruction.m_announcements.reset();
        emptyInstruction.setSpeakExitNumbers(false);
        emptyInstruction.announce(progress, fix);
        QVERIFY(speech.isEmpty());
    }
    {
        RoutePlanner repeatPlanner;
        const auto provider = QStringLiteral("recorded:en_0.voice.zip");
        repeatPlanner.setAvailableVoiceEngines({provider});
        repeatPlanner.setVoiceProvider(provider);
        repeatPlanner.m_guiding = true;
        repeatPlanner.m_latestFix = QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        repeatPlanner.m_turnAroundAnnounced = true;
        QSignalSpy recorded(&repeatPlanner, &RoutePlanner::speakCommands);
        QSignalSpy speech(&repeatPlanner, &RoutePlanner::speak);
        QVERIFY(recorded.isValid());
        QVERIFY(speech.isValid());
        repeatPlanner.repeatDirection();
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 2);
        QCOMPARE(recorded.first().at(0).toString(), QStringLiteral("Make a U-turn when possible."));
        QCOMPARE(recorded.first().at(1).toList().first().toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("make_ut_wp"));
        QCOMPARE(recorded.last(), recorded.first());
        repeatPlanner.m_latestProgress.offRoute = true;
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 2);
        QCOMPARE(speech.size(), 0);
        repeatPlanner.m_latestProgress.offRoute = false;
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 3);
        repeatPlanner.setVoiceMuted(true);
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 3);
        repeatPlanner.setVoiceMuted(false);
        repeatPlanner.setVoiceProvider(QStringLiteral("disabled"));
        QVERIFY(!repeatPlanner.voiceMuted());
        QCOMPARE(repeatPlanner.voiceProvider(), QStringLiteral("disabled"));
        QVERIFY(repeatPlanner.m_guiding);
        QVERIFY(repeatPlanner.m_latestFix.isValid());
        QVERIFY(repeatPlanner.m_turnAroundAnnounced);
        QCOMPARE(speech.size(), 0);
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 3);
        QCOMPARE(speech.size(), 0);
    }
    {
        RoutePlanner repeatPlanner;
        const auto provider = QStringLiteral("recorded:en_0.voice.zip");
        repeatPlanner.setAvailableVoiceEngines({provider});
        repeatPlanner.setVoiceProvider(provider);
        repeatPlanner.m_guiding = true;
        repeatPlanner.m_latestFix = QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        repeatPlanner.m_latestFix.setAttribute(QGeoPositionInfo::GroundSpeed, 35.0);
        repeatPlanner.m_route.steps = {
            {QPointF(0.004, 0), QStringLiteral("Turn left"), 0, 1, QStringLiteral("TL")}
        };
        repeatPlanner.m_latestProgress.spokenStep = 0;
        repeatPlanner.m_latestProgress.spokenDistance = 400;

        QSignalSpy recorded(&repeatPlanner, &RoutePlanner::speakCommands);
        QSignalSpy speech(&repeatPlanner, &RoutePlanner::speak);
        repeatPlanner.m_latestProgress.offRoute = true;
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 0);
        QCOMPARE(speech.size(), 0);
        repeatPlanner.m_latestProgress.offRoute = false;
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 1);
        const auto firstRepeat = recorded.first();
        repeatPlanner.repeatDirection();
        QCOMPARE(recorded.size(), 2);
        QCOMPARE(recorded.last(), firstRepeat);
        QVERIFY(speech.isEmpty());
        recorded.removeLast();
        auto command = recorded.takeFirst().at(1).toList().first().toMap();
        QCOMPARE(command.value(QStringLiteral("name")).toString(), QStringLiteral("prepare_turn"));

        repeatPlanner.announce(repeatPlanner.m_latestProgress, repeatPlanner.m_latestFix);
        QCOMPARE(recorded.size(), 1);
        command = recorded.first().at(1).toList().first().toMap();
        QCOMPARE(command.value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
    }
    // VoiceRouter.updateStatus announces a close straight intermediate after
    // the current turn; a sufficiently distant intermediate must wait.
    for (const double followingMetres : {50.0, 200.0, 230.0, 435.0}) {
        RoutePlanner targetPlanner;
        const bool near = followingMetres <= 224.4;
        const double stopX = 0.00009 + followingMetres / 111319.49;
        targetPlanner.m_route.points = {{0, 0}, {0.00009, 0}, {stopX, 0}, {stopX + 0.002, 0}};
        targetPlanner.m_route.steps = {
            {targetPlanner.m_route.points.at(1), QStringLiteral("Turn left"), 0, 1, QStringLiteral("TL")},
            {targetPlanner.m_route.points.at(3), QStringLiteral("Turn right"), 0, 3, QStringLiteral("TR")}
        };
        targetPlanner.m_route.steps[0].streetName = QStringLiteral("Straße");
        targetPlanner.m_route.stopIndices = {2};
        targetPlanner.m_progress.reset(targetPlanner.m_route, {targetPlanner.m_route.points.at(2)});
        const auto provider = QStringLiteral("recorded:en_0.voice.zip");
        targetPlanner.setAvailableVoiceEngines({provider});
        targetPlanner.setVoiceProvider(provider);
        QGeoPositionInfo targetFix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        targetFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
        const auto targetProgress = targetPlanner.m_progress.advance(targetFix, targetPlanner.m_route, 12);
        QVERIFY(targetPlanner.m_progress.guidanceDirections().has_value());
        const auto &guidance = *targetPlanner.m_progress.guidanceDirections();
        QCOMPARE(targetProgress.guidanceStep, 0);
        QCOMPARE(targetProgress.guidanceFollowingStep, guidance.stopDirections.first());
        QCOMPARE(guidance.directions.at(targetProgress.guidanceStep).turn, QStringLiteral("TL"));
        QCOMPARE(guidance.directions.at(targetProgress.guidanceFollowingStep).turn, QStringLiteral("C"));
        QVERIFY(targetProgress.guidanceDistance > 0 && targetProgress.guidanceDistance < 12);
        QVERIFY(qAbs(targetProgress.guidanceFollowingDistance - followingMetres) < 1);
        QSignalSpy recorded(&targetPlanner, &RoutePlanner::speakCommands);
        QSignalSpy speech(&targetPlanner, &RoutePlanner::speak);
        std::function<QString(const QString &)> capturedRenderer;
        connect(&targetPlanner, &RoutePlanner::speakCommands, &targetPlanner,
                [&] { capturedRenderer = targetPlanner.maneuverRenderer(); });
        targetPlanner.announce(targetProgress, targetFix);
        QVERIFY(capturedRenderer);
        const auto originalMessage = capturedRenderer(QStringLiteral("en_US"));
        QVERIFY(!originalMessage.isEmpty());
        const auto germanMessage = capturedRenderer(QStringLiteral("de_DE"));
        QVERIFY(originalMessage.contains(QStringLiteral("Strasse")));
        QVERIFY(germanMessage.contains(QStringLiteral("Straße")));
        targetPlanner.m_route.steps.clear();
        QCOMPARE(capturedRenderer(QStringLiteral("en_US")), originalMessage);
        QCOMPARE(capturedRenderer(QStringLiteral("de_DE")), germanMessage);
        QVERIFY(!targetPlanner.maneuverRenderer());
        QVariantList commands;
        for (const auto &event : recorded)
            commands.append(event.at(1).toList());
        QVERIFY(!commands.isEmpty());
        QCOMPARE(commands.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
        bool arrival = false;
        bool distance = false;
        for (const auto &entry : commands) {
            const auto command = entry.toMap();
            const auto name = command.value(QStringLiteral("name")).toString();
            if (name == QLatin1String("and_arrive_intermediate"))
                arrival = true;
            if (name == QLatin1String("go_ahead")) {
                const auto args = command.value(QStringLiteral("args")).toList();
                if (!args.isEmpty() && qAbs(args.first().toDouble() - targetProgress.guidanceFollowingDistance) < 0.01)
                    distance = true;
            }
        }
        QCOMPARE(arrival, near);
        QCOMPARE(distance, near);
        if (near) {
            QCOMPARE(commands.size(), 4);
            QCOMPARE(commands.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
            QCOMPARE(commands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
            QCOMPARE(commands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
            QCOMPARE(commands.at(3).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("and_arrive_intermediate"));
        } else {
            QCOMPARE(commands.size(), 1);
        }
        QVERIFY(speech.isEmpty());
    }
    {
        RouteProvider::Route route;
        route.points = {{0, 0}, {0.001, 0}, {0.001, 0}, {0.002, 0}, {0.003, 0}, {0.004, 0}};
        route.steps = {{route.points.at(1), QStringLiteral("Left"), 0, 1, QStringLiteral("TL")},
                       {route.points.at(2), QStringLiteral("Right"), 0, 2, QStringLiteral("TR")},
                       {route.points.at(3), QStringLiteral("Skip"), 0, 3, QStringLiteral("C"), true},
                       {route.points.at(4), QStringLiteral("Left"), 0, 4, QStringLiteral("TL")}};
        route.stopIndices = {4};
        RouteProgress tracker;
        tracker.reset(route, {route.points.at(4)});
        const auto timestamp = QDateTime::currentDateTimeUtc();
        const QGeoPositionInfo start(QGeoCoordinate(0, 0), timestamp);
        const auto first = tracker.advance(start, route, 12);
        QCOMPARE(first.guidanceStep, 0);
        QCOMPARE(first.guidanceFollowingDistance, 0);
        QCOMPARE(first.guidanceFollowingStep, -1);
        QCOMPARE(first.followingStep, -1);
        const QGeoPositionInfo forward(QGeoCoordinate(0, 0.002), timestamp.addSecs(1));
        const auto progressed = tracker.advance(forward, route, 12);
        QCOMPARE(progressed.guidanceStep, 3);
        const auto backwards = tracker.advance(start, route, 12);
        QCOMPARE(backwards.guidanceStep, 3);
        tracker.reset(route, {route.points.at(4)});
        QCOMPARE(tracker.advance(start, route, 12).guidanceStep, 0);
    }
    {
        RoutePlanner associatedPlanner;
        // A 222 m intermediate is inside the car approach window but beyond
        // its suppressed approach-end distance.
        associatedPlanner.m_route.points = {{0, 0}, {0.002, 0}, {0.003, 0}, {0.004, 0}};
        associatedPlanner.m_route.steps = {
            {{0.004, 0}, QStringLiteral("Turn left"), 444, 3, QStringLiteral("TL")}
        };
        associatedPlanner.m_route.stopIndices = {1};
        associatedPlanner.m_progress.reset(associatedPlanner.m_route, {{0.002, 0}});
        QGeoPositionInfo atStart(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        atStart.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
        auto associatedProgress = associatedPlanner.m_progress.advance(atStart, associatedPlanner.m_route, 12);
        QCOMPARE(associatedProgress.immediateStep, 0);
        QCOMPARE(associatedProgress.spokenStep, 0);
        QCOMPARE(associatedProgress.guidanceStep, 0);
        QVERIFY(associatedProgress.guidanceIntermediate);
        QSignalSpy associatedSpeech(&associatedPlanner, &RoutePlanner::speak);
        associatedPlanner.announce(associatedProgress, atStart);
        QCOMPARE(associatedSpeech.size(), 1);
        QVERIFY(associatedSpeech.first().first().toString().contains(QStringLiteral("intermediate destination")));
        QCOMPARE(associatedPlanner.m_route.steps.first().turn, QStringLiteral("TL"));

        // The associated straight intermediate must reach the recorded player
        // as a distance followed by an intermediate-arrival command.
        const auto provider = QStringLiteral("recorded:en_0.voice.zip");
        associatedPlanner.setAvailableVoiceEngines({provider});
        associatedPlanner.setVoiceProvider(provider);
        QCOMPARE(associatedPlanner.voiceProvider(), provider);
        QSignalSpy associatedCommands(&associatedPlanner, &RoutePlanner::speakCommands);
        associatedSpeech.clear();
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(associatedProgress, atStart);
        QCOMPARE(associatedSpeech.size(), 0);
        QCOMPARE(associatedCommands.size(), 1);
        const auto recorded = associatedCommands.takeFirst();
        QVERIFY(recorded.at(0).toString().contains(QStringLiteral("intermediate destination")));
        const auto commands = recorded.at(1).toList();
        QCOMPARE(commands.size(), 2);
        const auto goAhead = commands.at(0).toMap();
        QCOMPARE(goAhead.value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
        const auto goAheadArgs = goAhead.value(QStringLiteral("args")).toList();
        QCOMPARE(goAheadArgs.size(), 2);
        QCOMPARE(goAheadArgs.at(0).toDouble(), associatedProgress.guidanceDistance);
        QCOMPARE(goAheadArgs.at(1).toMap(), QVariantMap{});
        const auto arrival = commands.at(1).toMap();
        QCOMPARE(arrival.value(QStringLiteral("name")).toString(), QStringLiteral("and_arrive_intermediate"));
        const auto arrivalArgs = arrival.value(QStringLiteral("args")).toList();
        QCOMPARE(arrivalArgs.size(), 1);
        QCOMPARE(arrivalArgs.first().toString(), QString());

        auto prepareProgress = associatedProgress;
        // The car prepare window is 1125–1437 m at the default speed.
        prepareProgress.guidanceDistance = 1250;
        prepareProgress.guidanceFollowingStep = -1;
        auto closeFollowing = associatedProgress;
        const auto &directions = associatedPlanner.m_progress.guidanceDirections()->directions;
        QCOMPARE(directions.last().turn, QStringLiteral("TL"));
        closeFollowing.guidanceFollowingStep = directions.size() - 1;
        closeFollowing.guidanceFollowingDistance = 1;
        const auto commandNames = [&associatedCommands] {
            QStringList names;
            for (const auto &command : associatedCommands.takeFirst().at(1).toList())
                names.append(command.toMap().value(QStringLiteral("name")).toString());
            return names;
        };
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(prepareProgress, atStart);
        QCOMPARE(associatedCommands.size(), 1);
        QCOMPARE(commandNames(), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("and_arrive_intermediate")}));
        associatedPlanner.announce(closeFollowing, atStart);
        QCOMPARE(associatedCommands.size(), 1);
        QCOMPARE(commandNames(), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("then"), QStringLiteral("bear_left")}));
        associatedPlanner.announce(closeFollowing, atStart, true);
        QCOMPARE(associatedCommands.size(), 1);
        QCOMPARE(commandNames(), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("then"),
                                             QStringLiteral("bear_left"), QStringLiteral("and_arrive_intermediate")}));
        QVERIFY(associatedSpeech.isEmpty());

        associatedPlanner.setVoiceProvider(QStringLiteral("auto"));
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(prepareProgress, atStart);
        QCOMPARE(associatedSpeech.size(), 1);
        QVERIFY(associatedSpeech.takeFirst().first().toString().contains(QStringLiteral("intermediate destination")));
        associatedPlanner.announce(associatedProgress, atStart);
        QVERIFY(associatedSpeech.isEmpty());

        // Arrival prompts remain enabled when turn-by-turn directions are off.
        associatedPlanner.setTurnByTurnDirections(false);
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(associatedProgress, atStart);
        QCOMPARE(associatedSpeech.size(), 1);
        QVERIFY(associatedSpeech.takeFirst().first().toString().contains(QStringLiteral("intermediate destination")));
        associatedPlanner.announce(associatedProgress, atStart);
        QVERIFY(associatedSpeech.isEmpty());
        associatedPlanner.announce(associatedProgress, atStart, true);
        QCOMPARE(associatedSpeech.size(), 1);
        associatedSpeech.clear();
        associatedPlanner.setVoiceProvider(provider);
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(associatedProgress, atStart);
        QCOMPARE(associatedCommands.size(), 1);
        QCOMPARE(commandNames(), (QStringList{QStringLiteral("go_ahead"), QStringLiteral("and_arrive_intermediate")}));
        associatedPlanner.setVoiceMuted(true);
        associatedPlanner.m_announcements.reset();
        associatedPlanner.announce(associatedProgress, atStart);
        QVERIFY(associatedCommands.isEmpty());
        associatedPlanner.setVoiceMuted(false);
        associatedPlanner.setTurnByTurnDirections(true);
        associatedPlanner.setVoiceProvider(QStringLiteral("auto"));

        RoutePlanner turnArrival;
        turnArrival.m_route.steps = {{{0.002, 0}, QStringLiteral("Turn left"), 0, 1, QStringLiteral("TL")}};
        RouteProgress::Update turnAtStop;
        turnAtStop.spokenStep = 0;
        turnAtStop.spokenDistance = 250;
        turnAtStop.guidanceIntermediate = true;
        turnArrival.setTurnByTurnDirections(false);
        QSignalSpy turnSpeech(&turnArrival, &RoutePlanner::speak);
        turnArrival.announce(turnAtStop, atStart);
        QCOMPARE(turnSpeech.size(), 1);
        const auto arrivalText = turnSpeech.takeFirst().first().toString();
        QVERIFY(arrivalText.contains(QStringLiteral("intermediate destination")));
        QVERIFY(!arrivalText.contains(QStringLiteral("Turn left")));
        turnArrival.announce(turnAtStop, atStart);
        QVERIFY(turnSpeech.isEmpty());

        // A reroute contains only unpassed stops, while the planner retains the
        // complete stop list. The old stop must not enter the association.
        associatedPlanner.m_stops = {{-0.01, 0}, {0.002, 0}};
        associatedPlanner.m_passedStops = 1;
        associatedPlanner.m_requestedStopOffset = 1;
        const auto rerouted = associatedPlanner.m_route;
        associatedPlanner.finishReroute(rerouted);
        QCOMPARE(associatedPlanner.m_rerouteStopOffset, 1);
        QVERIFY(associatedPlanner.m_progress.guidanceDirections().has_value());
        QCOMPARE(associatedPlanner.m_progress.guidanceDirections()->stopDirections.size(), 1);
        const auto &associated = *associatedPlanner.m_progress.guidanceDirections();
        QCOMPARE(associated.directions.at(associated.stopDirections.first()).pointIndex, 1);
        QCOMPARE(associated.directions.at(associated.stopDirections.first()).turn, QStringLiteral("C"));

        // A mismatched route/stop count must not suppress or reindex normal speech.
        associatedPlanner.m_progress.reset(associatedPlanner.m_route, {{0.002, 0}, {0.003, 0}});
        QVERIFY(!associatedPlanner.m_progress.guidanceDirections());
        QGeoPositionInfo afterStop(QGeoCoordinate(0, 0.002), atStart.timestamp());
        afterStop.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
        const auto fallback = associatedPlanner.m_progress.advance(afterStop, associatedPlanner.m_route, 12);
        QCOMPARE(fallback.guidanceStep, -1);
        QCOMPARE(fallback.immediateStep, 0);
        associatedPlanner.m_announcements.reset();
        associatedSpeech.clear();
        associatedPlanner.announce(fallback, afterStop);
        QCOMPARE(associatedSpeech.size(), 1);
        QVERIFY(associatedSpeech.first().first().toString().contains(QStringLiteral("Turn left")));
    }
    RoutePlanner planner;
    planner.setProfile(QStringLiteral("pedestrian"));
    planner.setArrivalDistance(RoutePlanner::ArrivalLate);
    auto turnProgress = RouteProgress::Update{};
    turnProgress.spokenStep = 0;
    turnProgress.spokenDistance = 10;
    planner.m_route.steps = {{{0.003, 0}, QStringLiteral("Turn left"), 333, 1, QStringLiteral("TL")}};
    QSignalSpy timingSpeech(&planner, &RoutePlanner::speak);
    QGeoPositionInfo walkingFix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    walkingFix.setAttribute(QGeoPositionInfo::GroundSpeed, 1.11);
    planner.announce(turnProgress, walkingFix);
    QVERIFY(timingSpeech.isEmpty());
    planner.m_deviationRepeatAfter = 60000;
    turnProgress.spokenDistance = 6;
    planner.announce(turnProgress, walkingFix);
    QCOMPARE(timingSpeech.size(), 1);
    QCOMPARE(planner.m_deviationRepeatAfter, 0);
    planner.m_deviationRepeatAfter = 60000;
    planner.announce(turnProgress, walkingFix);
    QCOMPARE(planner.m_deviationRepeatAfter, 60000);
    planner.m_announcements.reset();
    planner.setVoiceMuted(true);
    planner.announce(turnProgress, walkingFix);
    QCOMPARE(planner.m_deviationRepeatAfter, 0);
    QCOMPARE(timingSpeech.size(), 1);
    planner.setVoiceMuted(false);
    planner.m_deviationRepeatAfter = 60000;
    planner.announce(turnProgress, walkingFix, true);
    QCOMPARE(planner.m_deviationRepeatAfter, 0);
    planner.m_deviationRepeatAfter = 60000;
    turnProgress.spokenDistance = 1000;
    planner.announce(turnProgress, walkingFix, true);
    QCOMPARE(planner.m_deviationRepeatAfter, 60000);
    planner.setProfile(QStringLiteral("car"));
    planner.m_announcements.reset();
    planner.m_route.points = {{0, 0}, {0.003, 0}, {0.003, 0.003}};
    planner.m_route.steps = {
        {{0.003, 0}, QStringLiteral("Turn left"), 333, 1, QStringLiteral("TL"), false, {},
         QStringLiteral("Main Street"), QStringLiteral("A12"), QStringLiteral("24A")}
    };
    planner.m_progress.reset(planner.m_route);
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    QGeoPositionInfo fix({0, 0.001}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    fix.setAttribute(QGeoPositionInfo::Direction, 90);
    auto progress = planner.m_progress.advance(fix, planner.m_route, 12);
    QCOMPARE(progress.spokenStep, 0);
    planner.announce(progress, fix);
    QCOMPARE(speech.count(), 1);
    const auto spoken = speech.takeFirst().first().toString();
    QVERIFY(spoken.contains(QStringLiteral("Turn left")));
    QVERIFY(spoken.contains(QStringLiteral("A12")));
    QVERIFY(spoken.contains(QStringLiteral("Main Street")));
    QVERIFY(spoken.contains(QStringLiteral("24 A")));

    planner.m_announcements.reset();
    planner.setSpeakStreetNames(false);
    planner.setSpeakExitNumbers(false);
    planner.announce(progress, fix);
    QCOMPARE(speech.count(), 1);
    const auto withoutStreet = speech.takeFirst().first().toString();
    QVERIFY(withoutStreet.contains(QStringLiteral("Turn left")));
    QVERIFY(!withoutStreet.contains(QStringLiteral("Main Street")));
    QVERIFY(!withoutStreet.contains(QStringLiteral("A12")));
 QVERIFY(!withoutStreet.contains(QStringLiteral("24 A")));
 planner.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
 planner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
 QSignalSpy recorded(&planner, &RoutePlanner::speakCommands);
 planner.m_announcements.reset();
 planner.announce(progress, fix);
 QCOMPARE(recorded.size(), 1);
 const auto commands = recorded.first().at(1).toList();
 QCOMPARE(commands.size(), 1);
 const auto args = commands.first().toMap().value(QStringLiteral("args")).toList();
 QCOMPARE(args.first().toString(), QStringLiteral("left"));
 QVERIFY(args.at(1).toDouble() > 0);
 planner.setSpeakExitNumbers(true);
 planner.m_route.steps[0].exitRef = QStringLiteral("12");
 planner.m_announcements.reset();
 recorded.clear();
 planner.announce(progress, fix);
 QCOMPARE(recorded.size(), 1);
 const auto exitCommand = recorded.first().at(1).toList().first().toMap();
 QCOMPARE(exitCommand.value(QStringLiteral("name")).toString(), QStringLiteral("take_exit"));
 const auto exitArgs = exitCommand.value(QStringLiteral("args")).toList();
 QCOMPARE(exitArgs.at(0).toString(), QStringLiteral("left"));
 QCOMPARE(exitArgs.at(2).toString(), QStringLiteral("12"));
 QCOMPARE(exitArgs.at(3).toInt(), 12);
 auto farProgress = progress;
 farProgress.spokenDistance = 4000;
 planner.m_announcements.reset();
 recorded.clear();
 planner.announce(farProgress, fix);
 farProgress.spokenDistance = 3800;
 planner.announce(farProgress, fix);
 QCOMPARE(recorded.size(), 1);
  const auto continueCommands = recorded.takeFirst().at(1).toList();
 QCOMPARE(continueCommands.size(), 3);
 QCOMPARE(continueCommands.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
 QCOMPARE(continueCommands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
  QCOMPARE(continueCommands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("take_exit"));
  planner.setSpeakExitNumbers(false);
  planner.setSpeakStreetNames(true);
  planner.m_announcements.reset();
  farProgress.spokenDistance = 4000;
  planner.announce(farProgress, fix);
  farProgress.spokenDistance = 3800;
  planner.announce(farProgress, fix);
  QCOMPARE(recorded.size(), 1);
  const auto namedContinue = recorded.takeFirst();
  QVERIFY(namedContinue.at(0).toString().contains(QStringLiteral("Main Street")));
  const auto namedCommand = namedContinue.at(1).toList().first().toMap();
  QCOMPARE(namedCommand.value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
  const auto namedArgs = namedCommand.value(QStringLiteral("args")).toList();
  QCOMPARE(namedArgs.size(), 2);
  QCOMPARE(namedArgs.at(1).typeId(), QMetaType::QVariantMap);
  QVERIFY(namedArgs.at(1).toMap().isEmpty());
  planner.setSpeakStreetNames(false);
  planner.m_announcements.reset();
  farProgress.spokenDistance = 4000;
  planner.announce(farProgress, fix);
  farProgress.spokenDistance = 3800;
  planner.announce(farProgress, fix);
  QCOMPARE(recorded.size(), 1);
  const auto unnamedContinue = recorded.takeFirst();
  QVERIFY(!unnamedContinue.at(0).toString().contains(QStringLiteral("Main Street")));
  const auto unnamedCommand = unnamedContinue.at(1).toList().first().toMap();
  QCOMPARE(unnamedCommand.value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
  const auto unnamedArgs = unnamedCommand.value(QStringLiteral("args")).toList();
  QCOMPARE(unnamedArgs.size(), 2);
  QCOMPARE(unnamedArgs.at(1).typeId(), QMetaType::QVariantMap);
  QVERIFY(unnamedArgs.at(1).toMap().isEmpty());
  planner.setSpeakExitNumbers(true);
 planner.m_route.steps[0].exitRef = QStringLiteral("24A");
 planner.m_announcements.reset();
 recorded.clear();
 farProgress.spokenDistance = 4000;
 planner.announce(farProgress, fix);
 farProgress.spokenDistance = 3800;
 planner.announce(farProgress, fix);
 QVERIFY(recorded.isEmpty());
 const auto fallback = speech.takeFirst().first().toString();
 QVERIFY(fallback.contains(QStringLiteral("Continue")));
 QVERIFY(fallback.contains(QStringLiteral("24 A")));
 planner.m_announcements.reset();
 recorded.clear();
 planner.announce(progress, fix);
 QVERIFY(recorded.isEmpty());
 QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("24 A")));
 planner.m_route.steps[0].exitRef = QStringLiteral("12A-3:B4C");
 planner.m_announcements.reset();
 planner.announce(progress, fix);
 QVERIFY(recorded.isEmpty());
 QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("12 A 3 B4 C")));
 QCOMPARE(planner.m_route.steps[0].exitRef, QStringLiteral("12A-3:B4C"));
 planner.setSpeakExitNumbers(false);
 planner.m_announcements.reset();
 planner.announce(progress, fix);
 QCOMPARE(recorded.size(), 1);
 QVERIFY(!recorded.takeFirst().at(0).toString().contains(QStringLiteral("exit")));
 planner.setSpeakExitNumbers(true);
 planner.setVoiceProvider(QStringLiteral("auto"));

    planner.m_announcements.reset();
    planner.setSpeakStreetNames(true);
    planner.setVoiceMuted(true);
    planner.announce(progress, fix);
    QCOMPARE(speech.count(), 0);
    planner.setVoiceMuted(false);
    planner.setVoiceProvider(QStringLiteral("disabled"));
    planner.m_announcements.reset();
    planner.announce(progress, fix);
    QCOMPARE(speech.count(), 0);
    planner.setVoiceProvider(QStringLiteral("auto"));
    planner.setTurnByTurnDirections(false);
    planner.m_announcements.reset();
    planner.announce(progress, fix);
    QCOMPARE(speech.count(), 0);
    planner.setKeepInforming(1);
    planner.m_route.steps[0].exitRef.clear();
    planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
    auto invalidDistance = progress;
    for (double value : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN()}) {
        invalidDistance.spokenDistance = value;
        planner.announce(invalidDistance, fix);
        QCOMPARE(speech.count(), 0);
    }
    const auto expiredReminder = planner.m_lastSpokenAt;
    QVERIFY(expiredReminder.has_value());
    planner.setVoiceMuted(true);
    planner.announce(progress, fix);
    QCOMPARE(speech.count(), 0);
    QCOMPARE(planner.m_lastSpokenAt, expiredReminder);
    planner.setVoiceMuted(false);
    planner.setVoiceProvider(QStringLiteral("disabled"));
    planner.announce(progress, fix);
    QCOMPARE(speech.count(), 0);
    QCOMPARE(planner.m_lastSpokenAt, expiredReminder);
    planner.setVoiceProvider(QStringLiteral("auto"));
    planner.announce(progress, fix);
    QCOMPARE(speech.count(), 1);
    const auto periodicStreet = speech.takeFirst().first().toString();
    QVERIFY(periodicStreet.startsWith(QStringLiteral("Continue for")));
    QVERIFY(periodicStreet.contains(QStringLiteral("A12")));
    QVERIFY(periodicStreet.contains(QStringLiteral("Main Street")));
    planner.announce(progress, fix);
    QCOMPARE(speech.count(), 0);
    planner.setSpeakStreetNames(false);
    planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
    planner.announce(progress, fix);
    QCOMPARE(speech.size(), 1);
    const auto periodicWithoutStreet = speech.takeFirst().first().toString();
    QVERIFY(!periodicWithoutStreet.contains(QStringLiteral("Main Street")));
    QVERIFY(!periodicWithoutStreet.contains(QStringLiteral("A12")));
    planner.setSpeakStreetNames(true);
    const auto originalStep = planner.m_route.steps[0];
    planner.m_route.steps[0].streetRef.clear();
    planner.m_route.steps[0].streetName.clear();
    planner.m_route.roads = {{{1, {}, QStringLiteral("Current Road")}, 0, 1, 0, QStringLiteral("R12")}};
    auto currentRoadProgress = progress;
    currentRoadProgress.matchedEdge = 0;
    planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
    planner.announce(currentRoadProgress, fix);
    QCOMPARE(speech.size(), 1);
    const auto currentRoad = speech.takeFirst().first().toString();
    QVERIFY(currentRoad.contains(QStringLiteral("R12")));
    QVERIFY(currentRoad.contains(QStringLiteral("Current Road")));
    planner.m_route.roads[0].road.name.clear();
    planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
    planner.announce(currentRoadProgress, fix);
    QCOMPARE(speech.size(), 1);
    QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("on R12")));
    currentRoadProgress.matchedEdge = 1;
    planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
    planner.announce(currentRoadProgress, fix);
    QCOMPARE(speech.size(), 1);
    QVERIFY(!speech.takeFirst().first().toString().contains(QStringLiteral("Current Road")));
    planner.m_route.steps[0] = originalStep;
    planner.m_route.roads.clear();
    planner.setTurnByTurnDirections(true);
    planner.setSpeakExitNumbers(true);
    planner.m_route.steps[0].exitRef = QStringLiteral("12");
    planner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
    recorded.clear();
    planner.announce(progress, fix);
    QCOMPARE(recorded.size(), 1);
    QVERIFY(recorded.first().at(0).toString().contains(QStringLiteral("Main Street")));
    const auto periodicCommands = recorded.takeFirst().at(1).toList();
    QCOMPARE(periodicCommands.size(), 3);
    QCOMPARE(periodicCommands.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
    QCOMPARE(periodicCommands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
    QCOMPARE(periodicCommands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("take_exit"));
    planner.m_route.steps[0].exitRef = QStringLiteral("24A");
    planner.m_lastSpokenAt = QDateTime::currentMSecsSinceEpoch() - 61'000;
    planner.announce(progress, fix);
    QVERIFY(recorded.isEmpty());
    QCOMPARE(speech.size(), 1);
    QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("24 A")));
    planner.setKeepInforming(0);
    planner.m_route.steps = {
        {{0.003, 0}, QStringLiteral("Continue straight"), 0, 1, QStringLiteral("C")},
        {{0.003, 0.001}, QStringLiteral("Turn right"), 0, 2, QStringLiteral("TR")}
    };
    auto straight = progress;
    straight.spokenStep = 0;
    straight.spokenDistance = 10;
    straight.followingStep = 1;
    straight.followingDistance = 50;
    planner.m_announcements.reset();
    recorded.clear();
    planner.announce(straight, fix);
    QCOMPARE(recorded.size(), 1);
    const auto straightCommands = recorded.takeFirst().at(1).toList();
    QCOMPARE(straightCommands.size(), 3);
    QCOMPARE(straightCommands.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("go_ahead"));
    QCOMPARE(straightCommands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
    QCOMPARE(straightCommands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
    // Android preserves the first turn-in command when the next turn is a
    // roundabout, for which there is no "then bear" preparation.
    planner.m_route.steps = {
        {{0.003, 0}, QStringLiteral("Turn left"), 0, 1, QStringLiteral("TL")},
        {{0.003, 0.001}, QStringLiteral("Roundabout"), 0, 2, QStringLiteral("RNDB2")}
    };
    auto approach = straight;
    approach.spokenDistance = 250;
    approach.followingDistance = 50;
    planner.m_announcements.reset();
    planner.announce(approach, fix);
    QCOMPARE(recorded.size(), 1);
    const auto approachCommands = recorded.takeFirst().at(1).toList();
    QCOMPARE(approachCommands.size(), 1);
    QCOMPARE(approachCommands.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
    QCOMPARE(approachCommands.first().toMap().value(QStringLiteral("args")).toList().first().toString(),
             QStringLiteral("left"));
    QVERIFY(speech.isEmpty());

    // An unsupported first turn still falls back instead of losing it.
    planner.m_route.steps[0].turn = QStringLiteral("unknown");
    planner.m_announcements.reset();
    planner.announce(approach, fix);
    QVERIFY(recorded.isEmpty());
    QCOMPARE(speech.size(), 1);
    speech.clear();

    // At turn-now the following roundabout is a full maneuver, not a bear cue.
    planner.m_route.steps[0].turn = QStringLiteral("TL");
    approach.spokenDistance = 10;
    planner.m_announcements.reset();
    planner.announce(approach, fix);
    QCOMPARE(recorded.size(), 1);
    const auto nowCommands = recorded.takeFirst().at(1).toList();
    QCOMPARE(nowCommands.size(), 3);
    QCOMPARE(nowCommands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
    QCOMPARE(nowCommands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("roundabout"));

    // At turn-now a straight continuation is not another spoken maneuver.
    planner.m_route.steps[1].turn = QStringLiteral("C");
    planner.m_announcements.reset();
    planner.announce(approach, fix);
    QCOMPARE(recorded.size(), 1);
    const auto turnBeforeStraight = recorded.takeFirst().at(1).toList();
    QCOMPARE(turnBeforeStraight.size(), 1);
    QCOMPARE(turnBeforeStraight.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
    QVERIFY(speech.isEmpty());

    // VoiceRouter.playMakeTurn uses turn, not takeExit, for a following turn.
    planner.m_route.steps[1].turn = QStringLiteral("TR");
    for (bool enabled : {true, false}) {
        planner.setSpeakExitNumbers(enabled);
        for (const auto &ref : {QStringLiteral("12"), QStringLiteral("24A")}) {
            planner.m_route.steps[1].exitRef = ref;
            planner.m_announcements.reset();
            planner.announce(approach, fix);
            QCOMPARE(recorded.size(), 1);
            const auto sequence = recorded.takeFirst().at(1).toList();
            QCOMPARE(sequence.size(), 3);
            QCOMPARE(sequence.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
            QCOMPARE(sequence.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
            const auto next = sequence.at(2).toMap();
            QCOMPARE(next.value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
            QCOMPARE(next.value(QStringLiteral("args")).toList().first().toString(), QStringLiteral("right"));
            QVERIFY(speech.isEmpty());
        }
    }

    planner.m_route.steps[1].exitRef.clear();
    // VoiceRouter.playMakeTurn appends a following TU, but not a following TRU.
    for (const auto &turn : {QStringLiteral("TU"), QStringLiteral("TRU")}) {
        planner.m_route.steps[1].turn = turn;
        planner.m_announcements.reset();
        planner.announce(approach, fix);
        QCOMPARE(recorded.size(), 1);
        const auto commands = recorded.takeFirst().at(1).toList();
        QCOMPARE(commands.size(), turn == QLatin1String("TU") ? 3 : 1);
        QCOMPARE(commands.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
        if (turn == QLatin1String("TU")) {
            QCOMPARE(commands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("then"));
            QCOMPARE(commands.at(2).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("make_ut"));
        }
        QVERIFY(speech.isEmpty());
    }

    planner.m_route.steps = {
        {{0.003, 0}, QStringLiteral("Continue straight"), 0, 1, QStringLiteral("C")},
        {{0.003, 0.001}, QStringLiteral("Turn right"), 0, 2, QStringLiteral("TR")}
    };
    planner.m_route.steps[0].turn = QStringLiteral("RNDB3");
    planner.m_route.steps[0].instruction = QStringLiteral("Take third exit");
    straight.followingStep = -1;
    planner.m_announcements.reset();
    planner.announce(straight, fix);
    QCOMPARE(recorded.size(), 1);
    const auto roundabout = recorded.takeFirst().at(1).toList().first().toMap();
    QCOMPARE(roundabout.value(QStringLiteral("name")).toString(), QStringLiteral("roundabout"));
    QCOMPARE(roundabout.value(QStringLiteral("args")).toList().at(1).toDouble(), 0.0);
    QCOMPARE(roundabout.value(QStringLiteral("args")).toList().at(2).toInt(), 3);
    // Explicit zero and an unavailable angle both use the upstream zero default.
    planner.m_route.steps[0].turnAngle = 0.0;
    planner.m_announcements.reset();
    planner.announce(straight, fix);
    QCOMPARE(recorded.size(), 1);
    QCOMPARE(recorded.takeFirst().at(1).toList().first().toMap()
                 .value(QStringLiteral("args")).toList().at(1).toDouble(), 0.0);
    planner.m_route.steps[0].turnAngle = -137.5;
    planner.m_announcements.reset();
    planner.announce(straight, fix);
    QCOMPARE(recorded.size(), 1);
    QCOMPARE(recorded.takeFirst().at(1).toList().first().toMap()
                 .value(QStringLiteral("args")).toList().at(1).toDouble(), -137.5);
    planner.m_route.steps[0].turn = QStringLiteral("RNLB2");
    planner.m_route.steps[0].turnAngle = 137.5;
    planner.m_announcements.reset();
    planner.announce(straight, fix);
    QCOMPARE(recorded.size(), 1);
    const auto leftRoundabout = recorded.takeFirst().at(1).toList().first().toMap();
    QCOMPARE(leftRoundabout.value(QStringLiteral("name")).toString(), QStringLiteral("roundabout"));
    QCOMPARE(leftRoundabout.value(QStringLiteral("args")).toList().at(1).toDouble(), 137.5);
    QCOMPARE(leftRoundabout.value(QStringLiteral("args")).toList().at(2).toInt(), 2);
    for (const auto &invalid : {QStringLiteral("RNLB"), QStringLiteral("RNLB0"), QStringLiteral("RNLBx")}) {
        planner.m_route.steps[0].turn = invalid;
        planner.m_announcements.reset();
        planner.announce(straight, fix);
        QVERIFY(recorded.isEmpty());
        QCOMPARE(speech.size(), 1);
        QVERIFY(speech.takeFirst().first().toString().contains(QStringLiteral("third exit")));
    }
    planner.m_route.steps[0].turn = QStringLiteral("RNDB");
    planner.m_announcements.reset();
    planner.announce(straight, fix);
    QVERIFY(recorded.isEmpty());
    QCOMPARE(speech.size(), 1);
}

void MapViewTest::speaksRouteWarnings()
{
    RoutePlanner hazardClock;
    hazardClock.m_route.points = {{0, 0}, {0.0005, 0}, {0.003, 0}, {0.006, 0}, {0.009, 0}};
    hazardClock.m_route.alarms = {{RouteProvider::AlarmType::Hazard, 1, 1},
                                 {RouteProvider::AlarmType::Hazard, 2, 2},
                                 {RouteProvider::AlarmType::Hazard, 3, 3}};
    hazardClock.m_progress.reset(hazardClock.m_route);
    QSignalSpy hazardSpeech(&hazardClock, &RoutePlanner::speak);
    QGeoPositionInfo hazardFix({0, 0}, QDateTime::fromMSecsSinceEpoch(100000));
    hazardFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    auto hazardProgress = hazardClock.m_progress.advance(hazardFix, hazardClock.m_route, 12);
    hazardClock.announceWarnings(hazardProgress, hazardFix);
    QCOMPARE(hazardSpeech.size(), 1);
    hazardSpeech.clear();
    hazardFix.setCoordinate({0, 0.0026});
    hazardFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(10000));
    hazardProgress = hazardClock.m_progress.advance(hazardFix, hazardClock.m_route, 12);
    hazardClock.announceWarnings(hazardProgress, hazardFix);
    QVERIFY(hazardSpeech.isEmpty());
    hazardFix.setCoordinate({0, 0.0056});
    hazardFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(41000));
    hazardProgress = hazardClock.m_progress.advance(hazardFix, hazardClock.m_route, 12);
    hazardClock.announceWarnings(hazardProgress, hazardFix);
    QCOMPARE(hazardSpeech.size(), 1);

    // Closely spaced cameras share one Android filter; rail crossings use
    // their own 50 m filter. Suppressed points must not become the reference.
    RoutePlanner duplicates;
    duplicates.setSpokenWarning(RoutePlanner::Cameras, true);
    duplicates.m_route.points = {{0, 0}, {0.001, 0}, {0.0015, 0}, {0.0025, 0},
                                 {0.004, 0}, {0.0042, 0}, {0.0046, 0}, {0.01, 0}};
    using Alarm = RouteProvider::AlarmType;
    duplicates.m_route.alarms = {{Alarm::SpeedCamera, 1, 1}, {Alarm::RedLightCamera, 2, 2},
                                  {Alarm::RedLightCamera, 3, 3}, {Alarm::RailwayCrossing, 4, 4},
                                  {Alarm::RailwayCrossing, 5, 5}, {Alarm::RailwayCrossing, 6, 6}};
    duplicates.m_progress.reset(duplicates.m_route);
    QSignalSpy duplicateSpeech(&duplicates, &RoutePlanner::speak);
    auto duplicateFix = QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::fromMSecsSinceEpoch(100000));
    duplicateFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    for (double longitude : {0.0, 0.0007, 0.0018, 0.0028, 0.0036, 0.0043}) {
        duplicateFix.setCoordinate(QGeoCoordinate(0, longitude));
        const auto progress = duplicates.m_progress.advance(duplicateFix, duplicates.m_route, 12);
        duplicates.announceWarnings(progress, duplicateFix);
    }
    QStringList duplicateMessages;
    for (const auto &event : duplicateSpeech)
        duplicateMessages << event.first().toString();
    QCOMPARE(duplicateMessages.filter(RouteProvider::alarmName(Alarm::SpeedCamera)).size(), 1);
    QCOMPARE(duplicateMessages.filter(RouteProvider::alarmName(Alarm::RedLightCamera)).size(), 1);
    QCOMPARE(duplicateMessages.filter(RouteProvider::alarmName(Alarm::RailwayCrossing)).size(), 2);

    // Tunnel spans are not announced until Android's current route node reaches
    // the entrance. A point alarm before it must still be announced.
    RoutePlanner tunnelPlanner;
    tunnelPlanner.m_route.points = {{0, 0}, {0.0005, 0}, {0.001, 0}, {0.002, 0}, {0.005, 0}};
    tunnelPlanner.m_route.alarms = {{RouteProvider::AlarmType::Stop, 1, 1},
                                    {RouteProvider::AlarmType::Tunnel, 2, 3}};
    tunnelPlanner.setSpokenWarning(RoutePlanner::Tunnels, true);
    tunnelPlanner.m_state = RoutePlanner::Ready;
    tunnelPlanner.startGuidance();
    QSignalSpy tunnelSpeech(&tunnelPlanner, &RoutePlanner::speak);
    QGeoPositionInfo tunnelFix(QGeoCoordinate(0, 0), QDateTime::fromMSecsSinceEpoch(100000));
    tunnelFix.setAttribute(QGeoPositionInfo::GroundSpeed, 14);
    tunnelPlanner.updatePosition(tunnelFix);
    qInfo() << "Tunnel approach progress:" << tunnelPlanner.m_latestMeasuredProgress.currentNode
            << tunnelPlanner.m_latestMeasuredProgress.matchedEdge
            << tunnelPlanner.m_latestMeasuredProgress.remaining
            << tunnelPlanner.m_latestMeasuredProgress.arrived;
    QCOMPARE(tunnelPlanner.m_latestMeasuredProgress.currentNode, 0);
    QCOMPARE(tunnelSpeech.count(), 1);
    QVERIFY(tunnelSpeech.takeFirst().first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Stop)));
    tunnelFix.setCoordinate(QGeoCoordinate(0, 0.0003));
    tunnelFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(101000));
    tunnelPlanner.updatePosition(tunnelFix);
    qInfo() << "Tunnel before-entry progress:" << tunnelPlanner.m_latestMeasuredProgress.currentNode
            << tunnelPlanner.m_latestMeasuredProgress.matchedEdge
            << tunnelPlanner.m_latestMeasuredProgress.remaining
            << tunnelPlanner.m_latestMeasuredProgress.arrived;
    QVERIFY(tunnelPlanner.m_latestMeasuredProgress.currentNode < 2);
    for (const auto &event : tunnelSpeech)
        QVERIFY2(!event.first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)),
                 qPrintable(event.first().toString()));
    tunnelSpeech.clear();
    tunnelFix.setCoordinate(QGeoCoordinate(0, 0.0007));
    tunnelFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(102000));
    tunnelPlanner.updatePosition(tunnelFix);
    qInfo() << "Tunnel entry-node progress:" << tunnelPlanner.m_latestMeasuredProgress.currentNode
            << tunnelPlanner.m_latestMeasuredProgress.matchedEdge
            << tunnelPlanner.m_latestMeasuredProgress.remaining
            << tunnelPlanner.m_latestMeasuredProgress.arrived;
    QCOMPARE(tunnelPlanner.m_latestMeasuredProgress.currentNode, 2);
    QCOMPARE(tunnelSpeech.count(), 1);
    QVERIFY(tunnelSpeech.takeFirst().first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)));
    tunnelFix.setCoordinate(QGeoCoordinate(0, 0.0025));
    tunnelFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(103000));
    tunnelPlanner.updatePosition(tunnelFix);
    qInfo() << "Tunnel exit progress:" << tunnelPlanner.m_latestMeasuredProgress.currentNode
            << tunnelPlanner.m_latestMeasuredProgress.matchedEdge
            << tunnelPlanner.m_latestMeasuredProgress.remaining
            << tunnelPlanner.m_latestMeasuredProgress.arrived;
    QVERIFY(!tunnelPlanner.m_latestMeasuredProgress.arrived);
    for (const auto &event : tunnelSpeech)
        QVERIFY2(!event.first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)),
                 qPrintable(event.first().toString()));

    // Android leaves the last index unset when the route ends in a tunnel.
    // Its announcement is eligible on approach, unlike the bounded tunnel above.
    RoutePlanner terminal;
    terminal.m_route.points = {{0, 0}, {0.0005, 0}, {0.001, 0}, {0.003, 0}};
    terminal.m_route.alarms = {{RouteProvider::AlarmType::Tunnel, 2, 3}};
    terminal.m_route.updateTerminalTunnelWarnings();
    QVERIFY(terminal.m_route.alarms.first().terminalTunnel);
    // Appending a non-tunnel route part makes the former terminal span interior.
    terminal.m_route.points.append({0.005, 0});
    terminal.m_route.updateTerminalTunnelWarnings();
    QVERIFY(!terminal.m_route.alarms.first().terminalTunnel);
    // Trimming the final route back into the tunnel makes it terminal again.
    terminal.m_route.points.resize(4);
    terminal.m_route.alarms.first().last = 3;
    terminal.m_route.updateTerminalTunnelWarnings();
    QVERIFY(terminal.m_route.alarms.first().terminalTunnel);
    terminal.setSpokenWarning(RoutePlanner::Tunnels, true);
    terminal.m_state = RoutePlanner::Ready;
    terminal.startGuidance();
    QSignalSpy terminalSpeech(&terminal, &RoutePlanner::speak);
    QGeoPositionInfo terminalFix(QGeoCoordinate(0, 0), QDateTime::fromMSecsSinceEpoch(100000));
    terminalFix.setAttribute(QGeoPositionInfo::GroundSpeed, 14);
    terminal.updatePosition(terminalFix);
    QCOMPARE(terminal.m_latestMeasuredProgress.currentNode, 0);
    QCOMPARE(terminalSpeech.count(), 1);
    QVERIFY(terminalSpeech.takeFirst().first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)));
    terminalFix.setCoordinate(QGeoCoordinate(0, 0.0015));
    terminalFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(101000));
    terminal.updatePosition(terminalFix);
    for (const auto &event : terminalSpeech)
        QVERIFY(!event.first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)));

    // First acquisition after the tunnel's starting node must not issue a stale warning.
    RoutePlanner lateTerminal;
    lateTerminal.m_route = terminal.m_route;
    lateTerminal.setSpokenWarning(RoutePlanner::Tunnels, true);
    lateTerminal.m_state = RoutePlanner::Ready;
    lateTerminal.startGuidance();
    QSignalSpy lateTerminalSpeech(&lateTerminal, &RoutePlanner::speak);
    lateTerminal.updatePosition(terminalFix);
    QVERIFY(lateTerminal.m_latestMeasuredProgress.currentNode > 2);
    for (const auto &event : lateTerminalSpeech)
        QVERIFY(!event.first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Tunnel)));

    // A later pedestrian crossing near a roundabout uses the short radius.
    // Exercise the same location-update path as live guidance.
    RoutePlanner roundabout;
    roundabout.m_route.points = {{0, 0}, {0.0001, 0}, {0.001, 0}, {0.003, 0}};
    roundabout.m_route.steps = {{{0.003, 0}, QStringLiteral("Roundabout"), 0, 3,
                                QStringLiteral("RNLB1")}};
    roundabout.m_route.alarms = {{RouteProvider::AlarmType::Stop, 1, 1},
                                 {RouteProvider::AlarmType::PedestrianCrossing, 2, 2}};
    roundabout.m_state = RoutePlanner::Ready;
    roundabout.startGuidance();
    QSignalSpy roundaboutSpeech(&roundabout, &RoutePlanner::speak);
    auto roundaboutFix = QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::fromMSecsSinceEpoch(100000));
    roundaboutFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    roundabout.updatePosition(roundaboutFix);
    QStringList early;
    for (const auto &event : roundaboutSpeech)
        early << event.first().toString();
    QVERIFY(early.join(' ').contains(RouteProvider::alarmName(RouteProvider::AlarmType::Stop)));
    QVERIFY(!early.join(' ').contains(RouteProvider::alarmName(RouteProvider::AlarmType::PedestrianCrossing)));
    roundaboutSpeech.clear();
    roundaboutFix.setCoordinate(QGeoCoordinate(0, 0.0003));
    roundaboutFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(101000));
    roundabout.updatePosition(roundaboutFix);
    QStringList later;
    for (const auto &event : roundaboutSpeech)
        later << event.first().toString();
    QVERIFY(later.join(' ').contains(RouteProvider::alarmName(RouteProvider::AlarmType::PedestrianCrossing)));
    RoutePlanner disabledCrossing;
    disabledCrossing.m_route = roundabout.m_route;
    disabledCrossing.setSpokenWarning(RoutePlanner::Pedestrians, false);
    disabledCrossing.m_state = RoutePlanner::Ready;
    disabledCrossing.startGuidance();
    QSignalSpy disabledSpeech(&disabledCrossing, &RoutePlanner::speak);
    roundaboutFix.setCoordinate(QGeoCoordinate(0, 0));
    disabledCrossing.updatePosition(roundaboutFix);
    roundaboutFix.setCoordinate(QGeoCoordinate(0, 0.0003));
    disabledCrossing.updatePosition(roundaboutFix);
    for (const auto &event : disabledSpeech)
        QVERIFY(!event.first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::PedestrianCrossing)));

    RoutePlanner speedPlanner;
    speedPlanner.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
    speedPlanner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    speedPlanner.setSpokenWarning(RoutePlanner::SpeedLimit, true);
    speedPlanner.m_route.points = {{0, 0}, {0.005, 0}};
    speedPlanner.m_route.roads = {{{}, 0, 1, 50.0 / 3.6}};
    speedPlanner.m_progress.reset(speedPlanner.m_route);
    QSignalSpy speedCommands(&speedPlanner, &RoutePlanner::speakCommands);
    QGeoPositionInfo recordedSpeedFix(QGeoCoordinate(0, 0.001), QDateTime::fromMSecsSinceEpoch(100000));
    recordedSpeedFix.setAttribute(QGeoPositionInfo::GroundSpeed, 70.0 / 3.6);
    const auto recordedSpeedProgress = speedPlanner.m_progress.advance(recordedSpeedFix, speedPlanner.m_route, 12);
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QVERIFY(speedCommands.isEmpty());
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(105001));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QCOMPARE(speedCommands.size(), 1);
    speedPlanner.m_announcements.resetSpeedWarning();
    speedCommands.clear();
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(600000));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    speedPlanner.setSpokenWarning(RoutePlanner::SpeedLimit, false);
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(610000));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QVERIFY(speedCommands.isEmpty());
    speedPlanner.setSpokenWarning(RoutePlanner::SpeedLimit, true);
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QVERIFY(speedCommands.isEmpty());
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(615001));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QCOMPARE(speedCommands.size(), 1);
    const auto speedCommand = speedCommands.first().at(1).toList().first().toMap();
    QCOMPARE(speedCommand.value(QStringLiteral("name")).toString(), QStringLiteral("speed_alarm"));
    QCOMPARE(speedCommand.value(QStringLiteral("args")).toList().first().toInt(), 50);
    QCOMPARE(speedCommand.value(QStringLiteral("args")).toList().at(1).toDouble(), 70.0 / 3.6);
    QTemporaryDir speedDirectory;
    QVERIFY(speedDirectory.isValid());
    QSettings speedSettings(speedDirectory.filePath(QStringLiteral("units.ini")), QSettings::IniFormat);
    ApplicationProfiles speedProfiles(speedSettings);
    speedPlanner.setApplicationProfiles(&speedProfiles);
    const QList<QPair<UnitFormatter::SpeedUnit, int>> speedUnits = {
        {UnitFormatter::KilometersPerHour, 50}, {UnitFormatter::MilesPerHour, 31},
        {UnitFormatter::MinutesPerMile, 31}, {UnitFormatter::Knots, 31},
        {UnitFormatter::MetersPerSecond, 50}, {UnitFormatter::MinutesPerKilometer, 50}
    };
    for (const auto &[unit, expected] : speedUnits) {
        speedProfiles.setSpeedUnit(unit);
        speedPlanner.m_announcements.resetSpeedWarning();
        speedCommands.clear();
        recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(200000));
        speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
        recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(205001));
        speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
        QCOMPARE(speedCommands.size(), 1);
        const auto args = speedCommands.first().at(1).toList().first().toMap()
                              .value(QStringLiteral("args")).toList();
        QCOMPARE(args.first().toInt(), expected);
        QCOMPARE(args.at(1).toDouble(), 70.0 / 3.6);
    }
    speedProfiles.setSpeedUnit(UnitFormatter::MilesPerHour);
    speedSettings.sync();
    QCOMPARE(speedSettings.status(), QSettings::NoError);
    QSettings reloadedSpeedSettings(speedDirectory.filePath(QStringLiteral("units.ini")), QSettings::IniFormat);
    ApplicationProfiles reloadedSpeedProfiles(reloadedSpeedSettings);
    QCOMPARE(reloadedSpeedProfiles.speedUnit(), UnitFormatter::MilesPerHour);
    speedPlanner.setApplicationProfiles(&reloadedSpeedProfiles);
    speedPlanner.m_announcements.resetSpeedWarning();
    speedCommands.clear();
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(300000));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(305001));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QCOMPARE(speedCommands.size(), 1);
    QCOMPARE(speedCommands.first().at(1).toList().first().toMap()
                 .value(QStringLiteral("args")).toList().first().toInt(), 31);
    QVERIFY(speedCommands.first().first().toString().contains(QStringLiteral("mph")));
    speedPlanner.m_announcements.resetSpeedWarning();
    speedCommands.clear();
    QGeoPositionInfo noSpeedFix(QGeoCoordinate(0, 0.001), QDateTime::fromMSecsSinceEpoch(400000));
    speedPlanner.announceWarnings(recordedSpeedProgress, noSpeedFix);
    noSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(406000));
    speedPlanner.announceWarnings(recordedSpeedProgress, noSpeedFix);
    QVERIFY(speedCommands.isEmpty());
    speedPlanner.m_announcements.resetSpeedWarning();
    speedCommands.clear();
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(500000));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(505001));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QCOMPARE(speedCommands.size(), 1);
    speedCommands.clear();
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(400000));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QVERIFY(speedCommands.isEmpty());
    recordedSpeedFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(405001));
    speedPlanner.announceWarnings(recordedSpeedProgress, recordedSpeedFix);
    QCOMPARE(speedCommands.size(), 1);
    RouteAnnouncements speeding;
    QVERIFY(!speeding.speedingWarningDue(0));
    QVERIFY(!speeding.speedingWarningDue(5'000));
    QVERIFY(speeding.speedingWarningDue(5'001));
    QVERIFY(!speeding.speedingWarningDue(125'001));
    QVERIFY(!speeding.speedingWarningDue(125'002));
    QVERIFY(!speeding.speedingWarningDue(155'003));
    QVERIFY(!speeding.speedingWarningDue(155'004));
    QVERIFY(speeding.speedingWarningDue(160'005));
    QVERIFY(!speeding.speedingWarningDue(50'000));
    QVERIFY(!speeding.speedingWarningDue(55'000));
    QVERIFY(speeding.speedingWarningDue(55'001));
    RoutePlanner thresholdChange;
    thresholdChange.setSpokenWarning(RoutePlanner::SpeedLimit, true);
    thresholdChange.m_route = speedPlanner.m_route;
    thresholdChange.m_progress.reset(thresholdChange.m_route);
    QSignalSpy thresholdSpeech(&thresholdChange, &RoutePlanner::speak);
    QGeoPositionInfo thresholdFix({0, 0.001}, QDateTime::fromMSecsSinceEpoch(100000));
    thresholdFix.setAttribute(QGeoPositionInfo::GroundSpeed, 70.0 / 3.6);
    const auto thresholdProgress = thresholdChange.m_progress.advance(thresholdFix, thresholdChange.m_route, 12);
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdChange.setSpeedLimitTolerance(10);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(106000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(111001));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QCOMPARE(thresholdSpeech.size(), 1);
    thresholdSpeech.clear();
    thresholdChange.setSpeedLimitTolerance(5);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(117000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(123000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());
    thresholdChange.m_announcements.resetSpeedWarning();
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(200000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdChange.setVoiceMuted(true);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(210000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdChange.setVoiceMuted(false);
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(215001));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QCOMPARE(thresholdSpeech.size(), 1);
    thresholdSpeech.clear();
    thresholdChange.setVoiceMuted(true);
    thresholdChange.setVoiceMuted(false);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(221000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(227000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());
    thresholdChange.m_announcements.resetSpeedWarning();
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(300000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdChange.setVoiceProvider(QStringLiteral("disabled"));
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(310000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdChange.setVoiceProvider(QStringLiteral("auto"));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(315001));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QCOMPARE(thresholdSpeech.size(), 1);
    thresholdSpeech.clear();
    thresholdChange.setVoiceProvider(QStringLiteral("disabled"));
    thresholdChange.setVoiceProvider(QStringLiteral("auto"));
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(321000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    thresholdFix.setTimestamp(QDateTime::fromMSecsSinceEpoch(327000));
    thresholdChange.announceWarnings(thresholdProgress, thresholdFix);
    QVERIFY(thresholdSpeech.isEmpty());

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("warnings.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    const int routeEvents = RoutePlanner::RouteRecalculation | RoutePlanner::RouteDeviation;
    QCOMPARE(planner.spokenWarnings(), RoutePlanner::TrafficWarnings | RoutePlanner::Pedestrians | routeEvents);
    planner.m_route.points = {{0, 0}, {0.0005, 0}, {0.001, 0}, {0.0015, 0}, {0.005, 0}};
    planner.m_route.alarms = {{RouteProvider::AlarmType::Stop, 1, 1},
                              {RouteProvider::AlarmType::SpeedCamera, 2, 2},
                              {RouteProvider::AlarmType::Tunnel, 3, 4}};
    planner.m_progress.reset(planner.m_route);

    QSignalSpy speech(&planner, &RoutePlanner::speak);
    QGeoPositionInfo fix({0, 0}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 14);
    const auto progress = planner.m_progress.advance(fix, planner.m_route, 12);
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

    // Red-light cameras follow the camera preference, not traffic warnings.
    RoutePlanner redLight;
    redLight.m_route.points = {{0, 0}, {0.0005, 0}, {0.005, 0}};
    redLight.m_route.alarms = {{RouteProvider::AlarmType::RedLightCamera, 1, 1}};
    redLight.m_progress.reset(redLight.m_route);
    QSignalSpy redLightSpeech(&redLight, &RoutePlanner::speak);
    const auto redLightProgress = redLight.m_progress.advance(fix, redLight.m_route, 12);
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

    // Speed tolerance is in km/h, is profile-specific, and uses a strict threshold.
    planner.setProfile(QStringLiteral("car"));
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
    toleranceRestored.m_route.points = {{0, 0}, {0.01, 0}};
    toleranceRestored.m_route.roads = {{ {}, 0, 1, 10.0 }};
    toleranceRestored.m_progress.reset(toleranceRestored.m_route);
    QSignalSpy speedSpeech(&toleranceRestored, &RoutePlanner::speak);
    QGeoPositionInfo speedFix({0, 0}, QDateTime::fromMSecsSinceEpoch(1000, QTimeZone::UTC));
    speedFix.setAttribute(QGeoPositionInfo::GroundSpeed, 10.0 + 10.0 / 3.6);
    const auto speedProgress = toleranceRestored.m_progress.advance(speedFix, toleranceRestored.m_route, 12);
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

    // Android marks all eligible alarms announced but speaks only the first.
    planner.setProfile(QStringLiteral("car"));
    planner.setVoiceMuted(false);
    planner.setSpokenWarning(RoutePlanner::TrafficWarnings, true);
    planner.m_route.alarms = {{RouteProvider::AlarmType::Stop, 1, 1}, {RouteProvider::AlarmType::SpeedCamera, 2, 2},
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
    const auto laterProgress = planner.m_progress.advance(laterFix, planner.m_route, 12);
    qInfo() << "Later alarm progress:" << laterProgress.currentNode << laterProgress.matchedEdge
            << "distance:" << planner.m_progress.distanceToPoint(laterProgress, 4);
    planner.announceWarnings(laterProgress, laterFix);
    QCOMPARE(speech.count(), 1);
    const auto laterSpeech = speech.takeFirst().first().toString();
    QVERIFY2(laterSpeech.contains(RouteProvider::alarmName(RouteProvider::AlarmType::TollBooth)), qPrintable(laterSpeech));

    // Invalid native alarm boundaries must not prevent later valid warnings.
    planner.m_route.alarms = {{RouteProvider::AlarmType::Hazard, -1, 1}, {RouteProvider::AlarmType::Hazard, 2, 99}, {RouteProvider::AlarmType::Stop, 1, 1}};
    planner.resetRouteWarnings();
    planner.announceWarnings(progress, fix);
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.takeFirst().first().toString().contains(RouteProvider::alarmName(RouteProvider::AlarmType::Stop)));

    // Close hazards are deduplicated and only the first eligible kind is spoken.
    planner.m_route.alarms = {{RouteProvider::AlarmType::Hazard, 1, 1}, {RouteProvider::AlarmType::Hazard, 2, 2}, {RouteProvider::AlarmType::TrafficCalming, 2, 2}};
    planner.resetRouteWarnings();
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 40);
    planner.announceWarnings(progress, fix);
    QCOMPARE(speech.count(), 1);
    const auto closeWarnings = speech.takeFirst().first().toString();
    QCOMPARE(closeWarnings.count(RouteProvider::alarmName(RouteProvider::AlarmType::Hazard)), 1);
    QVERIFY(!closeWarnings.contains(RouteProvider::alarmName(RouteProvider::AlarmType::TrafficCalming)));
    planner.announceWarnings(progress, fix);
    QVERIFY(speech.isEmpty());

    // Simulate the single-shot expiry without waiting 18 real seconds.
    RoutePlanner gps;
    gps.m_route.points = {{0, 0}, {0.01, 0}};
    gps.m_state = RoutePlanner::Ready;
    gps.startGuidance();
    QSignalSpy gpsSpeech(&gps, &RoutePlanner::speak);
    QGeoPositionInfo gpsFix({0, 0.001}, QDateTime::currentDateTimeUtc());
    gps.updatePosition(gpsFix);
    gpsSpeech.clear();
    QVERIFY(gps.m_gpsLostTimer.isActive());
    QCOMPARE(gps.m_gpsLostTimer.interval(), 18'000);
    auto newerInaccurate = gpsFix;
    newerInaccurate.setTimestamp(gpsFix.timestamp().addMSecs(1000));
    newerInaccurate.setCoordinate(QGeoCoordinate(0, 0.009));
    newerInaccurate.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    const auto routingFix = gps.m_latestFix;
    const auto routeEdge = gps.m_routeEdge;
    gps.updatePosition(newerInaccurate);
    QCOMPARE(gps.m_latestFix, routingFix);
    QCOMPARE(gps.m_routeEdge, routeEdge);
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QVERIFY(!gps.m_gpsLost);
    QVERIFY(gpsSpeech.isEmpty());
    gps.updatePosition(gpsFix);
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal lost."));
    gps.m_gpsLostTimer.stop();
    auto inaccurateFix = gpsFix;
    inaccurateFix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    gps.updatePosition(inaccurateFix);
    QVERIFY(gpsSpeech.isEmpty());
    QVERIFY(gps.m_gpsLost);
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    inaccurateFix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 49.9);
    gps.updatePosition(inaccurateFix);
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal recovered."));
    QVERIFY(gps.m_gpsLostTimer.isActive());
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal lost."));
    gps.updatePosition(gpsFix);
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal recovered."));

    // Clear the loss state without announcing recovery when no route remains.
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal lost."));
    gps.m_latestMeasuredProgress.remaining = 0;
    gps.updatePosition(gpsFix);
    QVERIFY(!gps.m_gpsLost);
    QVERIFY(gpsSpeech.isEmpty());
    QVERIFY(gps.m_gpsLostTimer.isActive());

    gps.setVoiceMuted(true);
    gpsSpeech.clear();
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    gps.updatePosition(gpsFix);
    QVERIFY(gpsSpeech.isEmpty());
    gps.setSimulatedNavigation(true);
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    auto simulatedInaccurate = gpsFix;
    simulatedInaccurate.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    gps.updatePosition(simulatedInaccurate);
    QCOMPARE(gps.m_latestFix, simulatedInaccurate);
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    gps.setSimulatedNavigation(false);
    gps.updatePosition(gpsFix);
    QVERIFY(gps.m_gpsLostTimer.isActive());
    gps.pauseGuidance();
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    QVERIFY(!gps.m_gpsObservedTime.isValid());
    gps.updatePosition(newerInaccurate);
    QCOMPARE(gps.m_latestFix, gpsFix);
    gps.startGuidance();
    QVERIFY(gps.m_gpsLostTimer.isActive());
    gps.resetGpsObservation();
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    QVERIFY(!gps.m_gpsScheduledTime.isValid());
    gps.updatePosition(gpsFix);
    gps.stopGuidance();
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    QVERIFY(!gps.m_gpsObservedTime.isValid());

    RoutePlanner recordedGps;
    recordedGps.m_route.points = {{0, 0}, {0.01, 0}};
    recordedGps.m_state = RoutePlanner::Ready;
    const auto recordedGpsProvider = QStringLiteral("recorded:en_0.voice.zip");
    recordedGps.setAvailableVoiceEngines({recordedGpsProvider});
    recordedGps.setVoiceProvider(recordedGpsProvider);
    recordedGps.startGuidance();
    recordedGps.updatePosition(gpsFix);
    QSignalSpy gpsCommands(&recordedGps, &RoutePlanner::speakCommands);
    QSignalSpy recordedGpsText(&recordedGps, &RoutePlanner::speak);
    QVERIFY(QMetaObject::invokeMethod(&recordedGps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QCOMPARE(gpsCommands.size(), 1);
    QCOMPARE(gpsCommands.takeFirst().at(1).toList().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("location_lost"));
    recordedGps.updatePosition(gpsFix);
    QCOMPARE(gpsCommands.size(), 1);
    QCOMPARE(gpsCommands.takeFirst().at(1).toList().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("location_recovered"));
    QVERIFY(recordedGpsText.isEmpty());
    recordedGps.setSpeakGpsStatus(false);
    QVERIFY(QMetaObject::invokeMethod(&recordedGps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    recordedGps.updatePosition(gpsFix);
    QVERIFY(gpsCommands.isEmpty());
    QVERIFY(recordedGpsText.isEmpty());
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
    planner.m_route.points = {{0, 0}, {0.01, 0}};
    planner.m_route.distance = 1112;
    planner.m_route.duration = 90;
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
    planner.m_deviationRepeatAfter = 3'000'000;
    planner.m_deviationAnnouncedAt = 1000;
    planner.announceDeviation(deviation, 3'001'001);
    QCOMPARE(speech.count(), 1);
    QCOMPARE(planner.m_deviationRepeatAfter, qint64(7'500'000));
    speech.clear();
    planner.announceDeviation(deviation, 10'501'001);
    QVERIFY(speech.isEmpty());
    planner.announceDeviation(deviation, 10'501'002);
    QCOMPARE(speech.count(), 1);
    speech.clear();
    deviation.distanceFromRoute = 0;
    planner.announceDeviation(deviation, 10'501'003);
    QCOMPARE(speech.count(), 1);
    QCOMPARE(planner.m_deviationRepeatAfter, qint64(0));
    speech.clear();
    deviation.distanceFromRoute = 10000;
    planner.announceDeviation(deviation, 10'501'004);
    QCOMPARE(speech.count(), 1);
    QCOMPARE(planner.m_deviationRepeatAfter, qint64(60'000));
    speech.clear();
    planner.m_deviationRepeatAfter = std::numeric_limits<qint64>::max() / 2;
    planner.m_deviationAnnouncedAt = 0;
    planner.announceDeviation(deviation, std::numeric_limits<qint64>::max());
    QCOMPARE(speech.count(), 1);
    QCOMPARE(planner.m_deviationRepeatAfter, std::numeric_limits<qint64>::max());
    speech.clear();
    planner.announceDeviation(deviation, 1); // Clock rollback rebases without announcing.
    QVERIFY(speech.isEmpty());
    QCOMPARE(planner.m_deviationAnnouncedAt, qint64(1));
    planner.announceDeviation(deviation, std::numeric_limits<qint64>::max());
    QVERIFY(speech.isEmpty());
    planner.m_deviationAnnouncedAt = -1;
    planner.announceDeviation(deviation, std::numeric_limits<qint64>::max());
    QCOMPARE(speech.count(), 1); // Unsigned elapsed comparison avoids signed overflow.
    QCOMPARE(planner.m_deviationRepeatAfter, std::numeric_limits<qint64>::max());
    speech.clear();
    // Java rounds to double before multiplying and narrowing back to long.
    planner.m_deviationRepeatAfter = 9'007'199'254'740'993LL;
    planner.m_deviationAnnouncedAt = 0;
    planner.announceDeviation(deviation, 9'007'199'254'740'994LL);
    QCOMPARE(speech.count(), 1);
    QCOMPARE(planner.m_deviationRepeatAfter, qint64(22'517'998'136'852'480LL));
    speech.clear();

    auto route = planner.m_route;
    route.points = {{0, 0.01}, {0.01, 0.01}};
    planner.m_latestFix = {{0.01, 0}, QDateTime::fromSecsSinceEpoch(64, QTimeZone::UTC)};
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

void MapViewTest::spacesRecalculationAnnouncements()
{
    // An intermediate reached while the worker is running changes the targets.
    // Neither a successful nor a failed obsolete result owns the new request's
    // location-only retry delay.
    for (bool failed : {false, true}) {
        RoutePlanner stale;
        stale.setOffRouteRecalculation(false);
        stale.setWrongDirectionRecalculation(false);
        stale.m_route.points = {{0, 0}, {0, 0.02}};
        stale.m_state = RoutePlanner::Ready;
        stale.startGuidance();
        stale.m_latestFix = QGeoPositionInfo({0.005, 0}, QDateTime::currentDateTimeUtc());
        stale.m_requestedStopOffset = 0;
        stale.m_passedStops = 1;
        stale.m_rerouteWait = 4500;
        stale.m_rerouteFinished.start();
        QSignalSpy errors(&stale, &RoutePlanner::rerouteFailed);
        auto result = stale.m_route;
        if (failed)
            result.error = QStringLiteral("obsolete error");
        stale.finishReroute(result);
        QCOMPARE(stale.m_rerouteWait, 0);
        QVERIFY(!stale.m_rerouteFinished.isValid());
        QVERIFY(errors.isEmpty());
        stale.m_requestedStopOffset = stale.m_passedStops;
        RouteProvider::Route currentFailure;
        currentFailure.error = QStringLiteral("current error");
        stale.finishReroute(currentFailure);
        QCOMPARE(stale.m_rerouteWait, 3000);
        QVERIFY(stale.m_rerouteFinished.isValid());
        QCOMPARE(errors.size(), 1);
    }
    RoutePlanner planner;
    QSignalSpy failures(&planner, &RoutePlanner::rerouteFailed);
    planner.setOffRouteRecalculation(false);
    planner.setWrongDirectionRecalculation(false);
    planner.setSpokenWarning(RoutePlanner::RouteDeviation, false);
    planner.m_route.points = {{0, 0}, {0, 0.02}};
    planner.m_route.distance = 2224;
    planner.m_route.duration = 180;
    planner.m_state = RoutePlanner::Ready;
    planner.startGuidance();
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    const auto position = [](int seconds, double direction) {
        QGeoPositionInfo fix({0.005, 0}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::Direction, direction);
        return fix;
    };
    const auto reroute = [&](int seconds, double direction) {
        planner.m_latestFix = position(seconds, direction);
        planner.finishReroute(planner.m_route);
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
    planner.m_requestedStopOffset = planner.m_passedStops + 1;
    planner.finishReroute(failed);
    QCOMPARE(failures.size(), 1);
    QCOMPARE(planner.points(), original);
    planner.m_requestedStopOffset = planner.m_passedStops;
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
    planner.m_guidance = QStringLiteral("force guidance change");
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
    planner.m_destinationSet = true;
    planner.m_end = {0, 0.02};
    planner.updatePosition(position(140, 0));
    const auto replaceConnection = QObject::connect(&planner, &RoutePlanner::guidanceChanged, &planner, [&] {
        if (replaced)
            return;
        replaced = true;
        replacementAccepted = planner.quickActionPoint({0.01, 0.02}, 1);
    });
    planner.m_guidance = QStringLiteral("force replacement");
    planner.finishReroute(failed);
    QObject::disconnect(replaceConnection);
    QVERIFY(replaced);
    QVERIFY(replacementAccepted);
    QCOMPARE(failures.size(), 3);
}

void MapViewTest::announcesTrackTurns()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // Saved, speakable straight directions survive real GPX import and can
    // follow a turn inside its approach window.
    QFile straightSource(directory.filePath(QStringLiteral("straight-following.gpx")));
    QVERIFY(straightSource.open(QIODevice::WriteOnly));
    const QByteArray straightGpx = R"(<gpx version="1.1" creator="OsmAndRouterV2"
        xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.00225"/>
        <trkpt lat="0.00045" lon="0.00225"/><trkpt lat="0.002" lon="0.00225"/>
        <extensions><osmand:route>
        <osmand:segment startTrkptIdx="1" length="2" segmentTime="60" turnType="TL"/>
        <osmand:segment startTrkptIdx="2" length="2" segmentTime="60" turnType="C"/>
        </osmand:route></extensions></trkseg></trk></gpx>)";
    QCOMPARE(straightSource.write(straightGpx), straightGpx.size());
    straightSource.close();
    Tracks straightTracks(directory.filePath(QStringLiteral("straight-tracks")));
    QVERIFY(straightTracks.importGpx(QUrl::fromLocalFile(straightSource.fileName())));
    RoutePlanner straightPlanner;
    QVERIFY(straightPlanner.followTrack(&straightTracks, 0, -1, -1, {}));
    QTRY_COMPARE(straightPlanner.state(), RoutePlanner::Ready);
    straightPlanner.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
    straightPlanner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    straightPlanner.m_progress.reset(straightPlanner.m_route);
    QGeoPositionInfo straightFix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    straightFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    const auto straightProgress = straightPlanner.m_progress.advance(straightFix, straightPlanner.m_route, 12);
    QVERIFY(straightProgress.spokenStep >= 0);
    QVERIFY(straightProgress.followingStep >= 0);
    QCOMPARE(straightPlanner.m_route.steps.at(straightProgress.spokenStep).turn, QStringLiteral("TL"));
    QCOMPARE(straightPlanner.m_route.steps.at(straightProgress.followingStep).turn, QStringLiteral("C"));
    QVERIFY(straightProgress.spokenDistance > 187.5 && straightProgress.spokenDistance < 275);
    QVERIFY(straightProgress.followingDistance > 0 && straightProgress.followingDistance < 100);
    QSignalSpy straightCommands(&straightPlanner, &RoutePlanner::speakCommands);
    QSignalSpy straightText(&straightPlanner, &RoutePlanner::speak);
    straightPlanner.announce(straightProgress, straightFix);
    QCOMPARE(straightCommands.size(), 1);
    const auto firstTurn = straightCommands.first().at(1).toList();
    QCOMPARE(firstTurn.size(), 1);
    QCOMPARE(firstTurn.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
    QVERIFY(straightText.isEmpty());

    QFile leftSource(directory.filePath(QStringLiteral("left-roundabout.gpx")));
    QVERIFY(leftSource.open(QIODevice::WriteOnly));
    const QByteArray leftGpx = R"(<gpx version="1.1" creator="OsmAndRouterV2"
        xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.003"/>
        <trkpt lat="0.003" lon="0.003"/><extensions><osmand:route>
        <osmand:segment startTrkptIdx="1" length="2" segmentTime="60" turnType="RNLB2" turnAngle="-137.5"/>
        </osmand:route></extensions></trkseg></trk></gpx>)";
    QCOMPARE(leftSource.write(leftGpx), leftGpx.size());
    leftSource.close();
    Tracks leftTracks(directory.filePath(QStringLiteral("left-tracks")));
    QVERIFY(leftTracks.importGpx(QUrl::fromLocalFile(leftSource.fileName())));
    RoutePlanner leftPlanner;
    QVERIFY(leftPlanner.followTrack(&leftTracks, 0, -1, -1, {}));
    QTRY_COMPARE(leftPlanner.state(), RoutePlanner::Ready);
    auto leftStep = std::find_if(leftPlanner.m_route.steps.cbegin(), leftPlanner.m_route.steps.cend(),
                                 [](const auto &step) { return step.turn == QStringLiteral("RNLB2"); });
    QVERIFY(leftStep != leftPlanner.m_route.steps.cend());
    QCOMPARE(leftStep->turnAngle, -137.5);
    leftPlanner.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
    leftPlanner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    QSignalSpy leftCommands(&leftPlanner, &RoutePlanner::speakCommands);
    RouteProgress::Update leftProgress;
    leftProgress.spokenStep = std::distance(leftPlanner.m_route.steps.cbegin(), leftStep);
    leftProgress.spokenDistance = 10;
    QGeoPositionInfo leftFix({0, 0.0029}, QDateTime::currentDateTimeUtc());
    leftFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    leftPlanner.announce(leftProgress, leftFix);
    QCOMPARE(leftCommands.size(), 1);
    const auto leftCommand = leftCommands.first().at(1).toList().first().toMap();
    QCOMPARE(leftCommand.value(QStringLiteral("name")).toString(), QStringLiteral("roundabout"));
    QCOMPARE(leftCommand.value(QStringLiteral("args")).toList().at(1).toDouble(), -137.5);
    QCOMPARE(leftCommand.value(QStringLiteral("args")).toList().at(2).toInt(), 2);
    QFile defaultSource(directory.filePath(QStringLiteral("default-angle.gpx")));
    QVERIFY(defaultSource.open(QIODevice::WriteOnly));
    auto defaultGpx = leftGpx;
    defaultGpx.replace(" turnAngle=\"-137.5\"", "");
    QCOMPARE(defaultSource.write(defaultGpx), defaultGpx.size());
    defaultSource.close();
    Tracks defaultTracks(directory.filePath(QStringLiteral("default-tracks")));
    QVERIFY(defaultTracks.importGpx(QUrl::fromLocalFile(defaultSource.fileName())));
    RoutePlanner defaultPlanner;
    QVERIFY(defaultPlanner.followTrack(&defaultTracks, 0, -1, -1, {}));
    QTRY_COMPARE(defaultPlanner.state(), RoutePlanner::Ready);
    const auto defaultStep = std::find_if(defaultPlanner.m_route.steps.cbegin(), defaultPlanner.m_route.steps.cend(),
                                          [](const auto &step) { return step.turn == QStringLiteral("RNLB2"); });
    QVERIFY(defaultStep != defaultPlanner.m_route.steps.cend());
    QCOMPARE(defaultStep->turnAngle, 0.0);
    QFile source(directory.filePath(QStringLiteral("corner.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.003"/>
        <trkpt lat="0.003" lon="0.003"/></trkseg></trk></gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    QSignalSpy stops(&planner, &RoutePlanner::stopSpeaking);
    const auto report = [&](double longitude, double latitude, int time) {
        QGeoPositionInfo fix({latitude, longitude}, QDateTime::fromSecsSinceEpoch(time, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
        fix.setAttribute(QGeoPositionInfo::Direction, latitude == 0 ? 90 : 0);
        planner.updatePosition(fix);
    };
    planner.startGuidance();
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.takeFirst().first().toString().startsWith(QStringLiteral("Route calculated.")));
    report(0.001, 0, 1);
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.first().first().toString().contains(QStringLiteral("Turn left")));
    QCOMPARE(planner.navigation().value(QStringLiteral("turn")).toString(), QStringLiteral("TL"));
    QVERIFY(!planner.navigation().contains(QStringLiteral("streetName")));
    QVERIFY(!planner.navigation().value(QStringLiteral("arrival")).toString().isEmpty());
    planner.setShowArrivalTime(false);
    report(0.0011, 0, 2);
    QCOMPARE(speech.count(), 1);
    planner.setVoiceMuted(true);
    QCOMPARE(stops.count(), 2);
    report(0.0025, 0, 3);
    QCOMPARE(speech.count(), 1);

    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(restored.voiceMuted());
    QVERIFY(!restored.showArrivalTime());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(!restored.voiceMuted());
    QVERIFY(restored.showArrivalTime());

    planner.setVoiceMuted(false);
    report(0.003, 0.001, 4);
    report(0.003, 0.00295, 5);
    QVERIFY(!planner.guiding());
    QVERIFY(planner.navigation().isEmpty());
    QVERIFY(planner.arrivalPending());
    QCOMPARE(speech.last().first().toString(), QStringLiteral("You have arrived."));
    planner.continueAfterArrival();
    QVERIFY(!planner.arrivalPending());
    planner.startGuidance();
    report(0.003, 0.00295, 6);
    QVERIFY(planner.arrivalPending());
    planner.recalculateAfterArrival();
    QTRY_VERIFY(planner.guiding());
    report(0.003, 0.00295, 7);
    QVERIFY(planner.arrivalPending());
    planner.finishArrival();
    QCOMPARE(planner.state(), RoutePlanner::Idle);
}

void MapViewTest::resumesActiveNavigation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    {
        RoutePlanner planner;
        planner.setSettings(settings);
        planner.setProfile(RouteProvider::aircraftProfile);
        planner.beginTo({0.02, 0.01}, fix);
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.startGuidance();
        QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    }
    RoutePlanner restored;
    restored.setSettings(settings);
    restored.restoreNavigation(nullptr, {});
    QVERIFY(!restored.guiding());
    QVERIFY(restored.resumePending());
    QVERIFY(!restored.resumeProblem().isEmpty());
    restored.restoreNavigation(nullptr, fix);
    QTRY_VERIFY(restored.guiding());
    QCOMPARE(restored.profile(), RouteProvider::aircraftProfile);
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(0.01, 0.02));
    restored.stopGuidance();
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
    RoutePlanner stopped;
    stopped.setSettings(settings);
    stopped.restoreNavigation(nullptr, fix);
    QVERIFY(!stopped.guiding());

    // A normal route keeps its destination available for the arrival actions.
    restored.startGuidance();
    const QGeoPositionInfo arrival(QGeoCoordinate(0.01, 0.01995), QDateTime::currentDateTimeUtc());
    restored.updatePosition(arrival);
    QVERIFY(!restored.guiding());
    QVERIFY(restored.arrivalPending());
    restored.continueAfterArrival();
    QVERIFY(!restored.arrivalPending());
    QCOMPARE(restored.state(), RoutePlanner::Ready);
    restored.recalculateAfterArrival(); // No pending confirmation: no action.
    QCOMPARE(restored.state(), RoutePlanner::Ready);
    restored.startGuidance();
    restored.updatePosition(arrival);
    QVERIFY(restored.arrivalPending());
    // A failed continuation must leave the arrived route and its actions available.
    restored.m_profile = QStringLiteral("car");
    restored.m_maps.clear();
    const auto arrivedStart = restored.m_start;
    restored.recalculateAfterArrival();
    QTRY_VERIFY(restored.arrivalPending());
    QCOMPARE(restored.state(), RoutePlanner::Ready);
    QVERIFY(!restored.arrivalError().isEmpty());
    QCOMPARE(restored.m_start, arrivedStart);
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(0.01, 0.02));
    restored.m_profile = RouteProvider::aircraftProfile;
    restored.finishArrival();
    QCOMPARE(restored.state(), RoutePlanner::Idle);
    QVERIFY(!restored.arrivalPending());
    QVERIFY(restored.arrivalError().isEmpty());

    // Recalculation always resumes, including after a prior paused restore.
    restored.beginTo({0.02, 0.01}, fix);
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    restored.startGuidance();
    restored.updatePosition(arrival);
    QVERIFY(restored.arrivalPending());
    restored.m_restorePaused = true;
    restored.recalculateAfterArrival();
    QTRY_VERIFY(restored.guiding());
    QVERIFY(!restored.guidancePaused());
    restored.updatePosition(arrival);
    QVERIFY(restored.arrivalPending());
    restored.recalculateAfterArrival();
    restored.clear();
    restored.m_worker.waitForFinished();
    QCoreApplication::processEvents();
    QCOMPARE(restored.state(), RoutePlanner::Idle);
    QVERIFY(!restored.guiding());
    QVERIFY(!restored.arrivalPending());
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
}

void MapViewTest::savedNavigationTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    QQmlComponent notifications(&engine);
    notifications.setData(R"(
        import QtQml
        QtObject {
            property var navigationActions: []
            property string navigationStatus
            signal available()
            signal unavailable(string message)
            signal action(string operation, string actionName)
            function update(operation, title, text, actions) {
                if (operation === "navigation") {
                    navigationActions = actions
                    navigationStatus = text
                    available()
                }
            }
            function remove(operation) {
                if (operation === "navigation") {
                    navigationActions = []
                    navigationStatus = ""
                }
            }
        }
    )", QUrl());
    std::unique_ptr<QObject> notificationFixture(notifications.create());
    QVERIFY2(notificationFixture, qPrintable(notifications.errorString()));
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("backgroundNotifications"), QVariant::fromValue(notificationFixture.get())}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)},
                                  {QStringLiteral("paused"), true}});
    planner->setSettings(settings);
    planner->restoreNavigation(nullptr, {});
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *resume = sceneItem(window->contentItem(), QStringLiteral("resumeSavedNavigation"));
    QTRY_VERIFY(resume && resume->isVisible());
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("savedNavigationHeading"));
    QVERIFY(heading && heading->isVisible());
    const auto *accessibleHeading = QAccessible::queryAccessibleInterface(heading);
    QVERIFY(accessibleHeading);
    QCOMPARE(accessibleHeading->role(), QAccessible::Heading);
    QCOMPARE(accessibleHeading->text(QAccessible::Name), QStringLiteral("Resume saved navigation?"));
    window->grabWindow();
    planner->restoreNavigation(nullptr, fix);
    QTRY_VERIFY(planner->guidancePaused());
    QVERIFY(!planner->guiding());
    planner->stopGuidance();
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("track"), QStringLiteral("missing.gpx")},
                                  {QStringLiteral("segment"), -1}, {QStringLiteral("route"), -1}});
    planner->setSettings(settings);
    planner->restoreNavigation(nullptr, fix);
    QTRY_VERIFY(resume->isVisible());
    window->grabWindow();
    tap(resume);
    QVERIFY(planner->resumePending());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    auto *discard = sceneItem(window->contentItem(), QStringLiteral("discardSavedNavigation"));
    QTRY_VERIFY(discard && discard->isVisible());
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-navigation-recovery.png"));
    tap(discard);
    QTRY_VERIFY(!planner->resumePending());
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));

    QFile sourceFile(directory.filePath(QStringLiteral("resume.gpx")));
    QVERIFY(sourceFile.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg></trk></gpx>)";
    QCOMPARE(sourceFile.write(gpx), gpx.size());
    sourceFile.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(sourceFile.fileName())));
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("track"), tracks.fileName(0)},
                                  {QStringLiteral("segment"), 1}, {QStringLiteral("route"), -1},
                                  {QStringLiteral("paused"), true}});
    planner->setSettings(settings);
    planner->restoreNavigation(&tracks, fix);
    QTRY_VERIFY(planner->resumePending());
    QTRY_VERIFY(!planner->resumeProblem().isEmpty());
    QFile managed(directory.filePath(QStringLiteral("tracks/") + tracks.fileName(0)));
    QVERIFY(managed.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray repaired = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.01"/></trkseg><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg></trk></gpx>)";
    QCOMPARE(managed.write(repaired), repaired.size());
    managed.close();
    QTRY_VERIFY(resume->isVisible());
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-gpx-resume-retry.png"));
    tap(resume);
    QTRY_VERIFY(planner->guidancePaused());
    QVERIFY(planner->followingTrack());
    QCOMPARE(planner->m_track.segment, 1);

    const auto notificationAction = [&notificationFixture](const QString &actionName) {
        QVERIFY(QMetaObject::invokeMethod(notificationFixture.get(), "action",
                                         Q_ARG(QString, QStringLiteral("navigation")),
                                         Q_ARG(QString, actionName)));
    };
    const auto actions = [&notificationFixture] {
        return notificationFixture->property("navigationActions").value<QJSValue>().toVariant().toStringList();
    };
    QTRY_VERIFY(actions().contains(QStringLiteral("resume")));
    QCOMPARE(notificationFixture->property("navigationStatus").toString(), QStringLiteral("Paused"));
    window->close();
    const auto keepRunning = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("keepRunningInBackground"));
    };
    QTRY_VERIFY(keepRunning() && keepRunning()->isVisible() && keepRunning()->isEnabled());
    window->grabWindow();
    tap(keepRunning());
    QTRY_VERIFY(!window->isVisible());
    notificationAction(QStringLiteral("resume"));
    QTRY_VERIFY(planner->guiding());
    QTRY_VERIFY(actions().contains(QStringLiteral("pause")));
    QVERIFY(!window->isVisible());
    notificationAction(QStringLiteral("pause"));
    QTRY_VERIFY(planner->guidancePaused());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));

    QVERIFY(QMetaObject::invokeMethod(notificationFixture.get(), "unavailable",
                                     Q_ARG(QString, QStringLiteral("No notification service"))));
    QTRY_VERIFY(window->isVisible());
    window->close();
    QTRY_VERIFY(keepRunning() && keepRunning()->isVisible() && !keepRunning()->isEnabled());
    QVERIFY(planner->guidancePaused());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    auto *closeDialog = window->findChild<QObject *>(QStringLiteral("backgroundCloseDialog"));
    QVERIFY(closeDialog && QMetaObject::invokeMethod(closeDialog, "close"));

    notificationAction(QStringLiteral("stop"));
    QTRY_VERIFY(!planner->guiding() && !planner->guidancePaused());
    QTRY_VERIFY(actions().isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
    QVERIFY(window->close());
    QTRY_VERIFY(!window->isVisible());
}

void MapViewTest::arrivalParkingTouch()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showMaximized();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo start(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    const QGeoPositionInfo arrival(QGeoCoordinate(0.01, 0.01995), QDateTime::currentDateTimeUtc());
    QVERIFY(planner->beginThrough({{0, 0}, {0.01, 0.005}, {0.02, 0.01}}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    planner->updatePosition(QGeoPositionInfo(QGeoCoordinate(0.005, 0.01), QDateTime::currentDateTimeUtc()));
    QVERIFY(planner->guiding());
    QVERIFY(planner->stops().isEmpty());
    QVERIFY(!planner->arrivalPending());
    planner->updatePosition(arrival);
    QVERIFY(planner->arrivalPending());
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("arrivalHeading"));
    QVERIFY(heading && heading->isVisible());
    const auto *accessibleHeading = QAccessible::queryAccessibleInterface(heading);
    QVERIFY(accessibleHeading);
    QCOMPARE(accessibleHeading->role(), QAccessible::Heading);
    QCOMPARE(accessibleHeading->text(QAccessible::Name), QStringLiteral("You have arrived."));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *continuation = sceneItem(window->contentItem(), QStringLiteral("continueAfterArrival"));
    QTRY_VERIFY(continuation && continuation->isVisible());
    tap(continuation);
    QVERIFY(!planner->arrivalPending());
    planner->startGuidance();
    planner->updatePosition(arrival);
    QVERIFY(planner->arrivalPending());
    planner->m_profile = QStringLiteral("car");
    emit planner->profileChanged();
    auto *recalculate = sceneItem(window->contentItem(), QStringLiteral("recalculateAfterArrival"));
    QTRY_VERIFY(recalculate && recalculate->isVisible());
    tap(recalculate);
    QTRY_VERIFY(!planner->arrivalError().isEmpty());
    QVERIFY(planner->arrivalPending());
    auto *error = sceneItem(window->contentItem(), QStringLiteral("arrivalError"));
    QVERIFY(error && error->isVisible());
    const auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), planner->arrivalError());
    QCOMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(0.01, 0.02));
    saveScreenshot(window, QStringLiteral("phone-arrival-recalculate-error.png"));
    planner->m_profile = RouteProvider::aircraftProfile;
    emit planner->profileChanged();
    tap(recalculate);
    QTRY_VERIFY(planner->guiding());
    planner->updatePosition(arrival);
    QVERIFY(planner->arrivalPending());
    auto *finish = sceneItem(window->contentItem(), QStringLiteral("finishArrival"));
    QTRY_VERIFY(finish && finish->isVisible());
    tap(finish);
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    planner->beginTo({0.02, 0.01}, start);
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    planner->updatePosition(arrival);
    QVERIFY(planner->arrivalPending());
    planner->m_profile = QStringLiteral("car");
    emit planner->profileChanged();
    auto *button = sceneItem(window->contentItem(), QStringLiteral("findParkingAfterArrival"));
    QTRY_VERIFY(button && button->isVisible());
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-arrival-parking.png"));
    tap(button);
    QTRY_COMPARE(map->search()->category(), QStringLiteral("parking"));
    QVERIFY(!planner->arrivalPending());
}

void MapViewTest::rejectsInvalidNavigationResume()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("invalid")},
                                  {QStringLiteral("destination"), QPointF(0, 0)}});
    RoutePlanner invalid;
    invalid.setSettings(settings);
    invalid.restoreNavigation(nullptr, fix);
    QVERIFY(invalid.resumePending());
    QVERIFY(!invalid.resumeProblem().isEmpty());
    invalid.discardSavedNavigation();
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("track"), QStringLiteral("missing.gpx")},
                                  {QStringLiteral("segment"), -1}, {QStringLiteral("route"), -1}});
    RoutePlanner missing;
    missing.setSettings(settings);
    missing.restoreNavigation(nullptr, fix);
    QVERIFY(!missing.guiding());
    QVERIFY(missing.resumePending());
    QVERIFY(!missing.resumeProblem().isEmpty());
    missing.resumeSavedNavigation();
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    missing.discardSavedNavigation();
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));

    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("car")},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    RoutePlanner noMaps;
    noMaps.setSettings(settings);
    noMaps.restoreNavigation(nullptr, fix);
    QVERIFY(noMaps.resumePending());
    QVERIFY(!noMaps.resumeProblem().isEmpty());
    noMaps.resumeSavedNavigation();
    QVERIFY(!noMaps.guiding());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    noMaps.setMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))});
    noMaps.restoreNavigation(nullptr, fix);
    QVERIFY(noMaps.resumePending());
    noMaps.setMaps({});
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    noMaps.discardSavedNavigation();

    QFile source(directory.filePath(QStringLiteral("track.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg></trk></gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    // Legacy persisted segment indexes count empty segments as well. Restoring
    // one must not silently navigate a different non-empty segment.
    {
        QFile segmentedSource(directory.filePath(QStringLiteral("segmented.gpx")));
        QVERIFY(segmentedSource.open(QIODevice::WriteOnly));
        const QByteArray segmented = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk>
            <trkseg/>
            <trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg>
            <trkseg><trkpt lat="1" lon="1"/><trkpt lat="1" lon="1.02"/></trkseg>
            </trk></gpx>)";
        QCOMPARE(segmentedSource.write(segmented), segmented.size());
        segmentedSource.close();
        Tracks segmentedTracks(directory.filePath(QStringLiteral("segmented-tracks")));
        QVERIFY(segmentedTracks.importGpx(QUrl::fromLocalFile(segmentedSource.fileName())));
        const QVariantMap saved{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                {QStringLiteral("track"), segmentedTracks.fileName(0)},
                                {QStringLiteral("segment"), 1}, {QStringLiteral("route"), -1},
                                {QStringLiteral("destination"), QPointF(0.02, 0)},
                                {QStringLiteral("paused"), true}};
        settings.setValue(QStringLiteral("navigation/activeRoute"), saved);
        {
            RoutePlanner restored;
            restored.setSettings(settings);
            restored.restoreNavigation(&segmentedTracks, fix);
            QTRY_VERIFY(restored.guidancePaused());
            QVERIFY(restored.followingTrack());
            QCOMPARE(restored.m_track.segment, 1);
            QCOMPARE(restored.m_route.points.constLast(), QPointF(0.02, 0));
        }
        auto invalid = saved;
        invalid.insert(QStringLiteral("segment"), 99);
        settings.setValue(QStringLiteral("navigation/activeRoute"), invalid);
        {
            RoutePlanner fallback;
            fallback.setSettings(settings);
            fallback.restoreNavigation(&segmentedTracks, fix);
            QTRY_VERIFY(fallback.guidancePaused());
            QVERIFY(!fallback.followingTrack());
            QCOMPARE(fallback.m_route.points.constLast(), QPointF(0.02, 0));
        }
        settings.remove(QStringLiteral("navigation/activeRoute"));
    }
    {
        RoutePlanner planner;
        planner.setSettings(settings);
        planner.setProfile(RouteProvider::aircraftProfile);
        QVERIFY(planner.followTrack(&tracks, 0, 0, -1, fix));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.startGuidance();
        const QGeoPositionInfo first(QGeoCoordinate(0, 0.002), QDateTime::currentDateTimeUtc());
        const QGeoPositionInfo second(QGeoCoordinate(0, 0.010), QDateTime::currentDateTimeUtc());
        const QGeoPositionInfo estimated(QGeoCoordinate(0, 0.015), QDateTime::currentDateTimeUtc());
        planner.updatePosition(first);
        const double before = settings.value(QStringLiteral("navigation/activeRoute")).toMap()
                                  .value(QStringLiteral("remaining")).toDouble();
        planner.updatePosition(second);
        const double after = settings.value(QStringLiteral("navigation/activeRoute")).toMap()
                                 .value(QStringLiteral("remaining")).toDouble();
        QVERIFY(after < before - 500);
        planner.updatePosition(estimated, true);
        QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")).toMap()
                     .value(QStringLiteral("remaining")).toDouble(), after);
        planner.pauseGuidance();
        QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")).toMap()
                     .value(QStringLiteral("remaining")).toDouble(), after);
        planner.stopGuidance();
    }
    {
        RoutePlanner planner;
        planner.setSettings(settings);
        planner.setProfile(QStringLiteral("bicycle"));
        QVERIFY(planner.followTrack(&tracks, 0, 0, -1, fix));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.reverse();
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.setTrackFromBeginning(true);
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.setTrackRouteConnections(false);
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        planner.startGuidance();
        planner.pauseGuidance();
        QVERIFY(planner.guidancePaused());
        const auto savedNavigation = settings.value(QStringLiteral("navigation/activeRoute"));
        planner.setTrackFromBeginning(false);
        planner.setTrackRouteConnections(true);
        planner.setTrackRecalculateReverse(!planner.trackRecalculateReverse());
        planner.setTrackConnectRoutePointsStraight(!planner.trackConnectRoutePointsStraight());
        planner.reverse();
        QVERIFY(planner.guidancePaused());
        QVERIFY(planner.trackFromBeginning());
        QVERIFY(!planner.trackRouteConnections());
        QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")), savedNavigation);
    }
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        restored.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(restored.guidancePaused());
        QCOMPARE(restored.profile(), QStringLiteral("bicycle"));
        QVERIFY(restored.followingTrack());
        QVERIFY(restored.m_track.reverse);
        QCOMPARE(restored.m_track.segment, 0);
        QVERIFY(restored.trackFromBeginning());
        QVERIFY(!restored.trackRouteConnections());
        restored.startGuidance();
        QVERIFY(restored.guiding());
        restored.stopGuidance();
        QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
    }
    // Missing maps do not prevent reopening a track: failed connectors use
    // the same straight-line fallback as the original calculation.
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("bicycle")},
                                   {QStringLiteral("track"), tracks.fileName(0)},
                                   {QStringLiteral("segment"), 0}, {QStringLiteral("route"), -1},
                                   {QStringLiteral("routeConnections"), true},
                                   {QStringLiteral("connectRoutePointsStraight"), true},
                                   {QStringLiteral("remaining"), 500.0}});
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        QSignalSpy straightChanged(&restored, &RoutePlanner::trackConnectRoutePointsStraightChanged);
        restored.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(restored.guiding());
        QVERIFY(restored.followingTrack());
        QVERIFY(restored.trackRouteConnections());
        QVERIFY(restored.trackConnectRoutePointsStraight());
        QVERIFY(!straightChanged.isEmpty());
        restored.stopGuidance();
    }
    // An existing file with a no-longer-valid selection fails calculation;
    // retain it rather than silently deleting the saved journey.
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("bicycle")},
                                   {QStringLiteral("track"), tracks.fileName(0)},
                                   {QStringLiteral("segment"), 99}, {QStringLiteral("route"), -1},
                                   {QStringLiteral("routeConnections"), false}});
    RoutePlanner failed;
    failed.setSettings(settings);
    failed.restoreNavigation(&tracks, fix);
    QTRY_COMPARE(failed.state(), RoutePlanner::Failed);
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    QVERIFY(failed.resumePending());
    // A changed GPX can make the original selection usable again. Retry must
    // reopen the file rather than retaining the failed document in memory.
    QFile managed(directory.filePath(QStringLiteral("tracks/") + tracks.fileName(0)));
    QVERIFY(managed.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QByteArray repaired = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk>)";
    for (int i = 0; i < 100; ++i)
        repaired += R"(<trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg>)";
    repaired += "</trk></gpx>";
    QCOMPARE(managed.write(repaired), repaired.size());
    managed.close();
    failed.resumeSavedNavigation();
    QTRY_VERIFY(failed.guiding());
    QCOMPARE(failed.m_track.segment, 99);
    failed.stopGuidance();
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
    const QVariantMap trackWithDestination{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                           {QStringLiteral("track"), tracks.fileName(0)},
                                           {QStringLiteral("segment"), 0}, {QStringLiteral("route"), -1},
                                           {QStringLiteral("destination"), QPointF(0.02, 0)},
                                           {QStringLiteral("paused"), true}};
    auto staleSelection = trackWithDestination;
    staleSelection.insert(QStringLiteral("segment"), 100);
    settings.setValue(QStringLiteral("navigation/activeRoute"), staleSelection);
    {
        RoutePlanner fallback;
        fallback.setSettings(settings);
        fallback.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(fallback.guidancePaused());
        QVERIFY(!fallback.followingTrack());
        QCOMPARE(fallback.m_route.points.constLast(), QPointF(0.02, 0));
    }
    QVERIFY(managed.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(managed.write("<gpx><broken"), qint64(12));
    managed.close();
    auto withoutDestination = trackWithDestination;
    withoutDestination.remove(QStringLiteral("destination"));
    settings.setValue(QStringLiteral("navigation/activeRoute"), withoutDestination);
    {
        RoutePlanner retry;
        retry.setSettings(settings);
        retry.restoreNavigation(&tracks, fix);
        QVERIFY(retry.resumePending());
        QVERIFY(!retry.resumeProblem().isEmpty());
        QVERIFY(managed.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(managed.write(gpx), gpx.size());
        managed.close();
        retry.resumeSavedNavigation();
        QTRY_VERIFY(retry.guidancePaused());
        QVERIFY(retry.followingTrack());
    }
    QVERIFY(managed.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(managed.write("<gpx><broken"), qint64(12));
    managed.close();
    settings.setValue(QStringLiteral("navigation/activeRoute"), trackWithDestination);
    {
        RoutePlanner fallback;
        fallback.setSettings(settings);
        fallback.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(fallback.guidancePaused());
        QVERIFY(!fallback.followingTrack());
        QCOMPARE(fallback.m_route.points.constLast(), QPointF(0.02, 0));
    }
    QVERIFY(managed.remove());
    {
        Tracks emptyTracks(directory.filePath(QStringLiteral("tracks")));
        QCOMPARE(emptyTracks.rowForFile(tracks.fileName(0)), -1);
        settings.setValue(QStringLiteral("navigation/activeRoute"), withoutDestination);
        RoutePlanner retry;
        retry.setSettings(settings);
        retry.restoreNavigation(&emptyTracks, fix);
        QVERIFY(retry.resumePending());
        QVERIFY(managed.open(QIODevice::WriteOnly));
        QCOMPARE(managed.write(gpx), gpx.size());
        managed.close();
        retry.resumeSavedNavigation();
        QTRY_VERIFY(retry.guidancePaused());
        QVERIFY(retry.followingTrack());
        QVERIFY(managed.remove());
    }
    settings.setValue(QStringLiteral("navigation/activeRoute"), trackWithDestination);
    {
        RoutePlanner fallback;
        fallback.setSettings(settings);
        fallback.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(fallback.guidancePaused());
        QVERIFY(!fallback.followingTrack());
        QCOMPARE(fallback.m_route.points.constLast(), QPointF(0.02, 0));
    }
    QVERIFY(managed.open(QIODevice::WriteOnly));
    QCOMPARE(managed.write(gpx), gpx.size());
    managed.close();
    QVERIFY(source.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray routes = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <rte><rtept lat="0" lon="0"/><rtept lat="0" lon="0.01"/></rte>
        <rte><rtept lat="0" lon="0"/><rtept lat="0" lon="0.04"/></rte></gpx>)";
    QCOMPARE(source.write(routes), routes.size());
    source.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    const int row = tracks.rowCount() - 1;
    const QPointF destination(0.04, 0);
    {
        RoutePlanner planner;
        planner.setSettings(settings);
        planner.setProfile(RouteProvider::aircraftProfile);
        QVERIFY(planner.followTrack(&tracks, row, -1, 1, fix));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QCOMPARE(planner.m_route.points.constLast(), destination);
        planner.startGuidance();
        planner.pauseGuidance();
        QVERIFY(planner.guidancePaused());
    }
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        restored.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(restored.guidancePaused());
        QCOMPARE(restored.m_track.route, 1);
        QCOMPARE(restored.m_route.points.constLast(), destination);
    }
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        restored.restoreNavigation(nullptr, fix);
        QTRY_VERIFY(restored.guidancePaused());
        QVERIFY(!restored.followingTrack());
        QCOMPARE(restored.m_route.points.constLast(), destination);
        const auto saved = settings.value(QStringLiteral("navigation/activeRoute")).toMap();
        QCOMPARE(saved.value(QStringLiteral("destination")).toPointF(), destination);
        QVERIFY(!saved.contains(QStringLiteral("track")));
    }
}

void MapViewTest::selectsTrackPass()
{
    const QList<QPointF> path{{0, 0}, {0.005, 0}, {0.01, 0}, {0.01, 0.0001},
                              {0.005, 0.0001}, {0, 0.0001}};
    const auto fixAt = [](double lon, double lat, double bearing, double speed = 5) {
        QGeoPositionInfo fix({lat, lon}, QDateTime::currentDateTimeUtc());
        fix.setAttribute(QGeoPositionInfo::Direction, bearing);
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, speed);
        return fix;
    };
    const auto westbound = fixAt(0.005, 0.00008, 270);
    QCOMPARE(TrackStartPointFinder::find(path, westbound), 4);
    QCOMPARE(TrackStartPointFinder::find(path, fixAt(0.005, 0.00008, 90)), 1);
    QCOMPARE(TrackStartPointFinder::find(path, fixAt(0.005, 0.00008, 270, 0)), 1);
    QCOMPARE(TrackStartPointFinder::find(path, westbound, -1, true), 1);
    const auto closure = fixAt(0.00005, 0.0001, 270);
    QCOMPARE(TrackStartPointFinder::find(path, closure), 0);
    QCOMPARE(TrackStartPointFinder::find(path, closure, 50), 5);
    auto loop = std::make_shared<OsmAnd::GpxDocument>();
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const auto &point : path) {
        auto entry = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        entry->position = {point.y(), point.x()};
        segment->points.append(entry);
    }
    track->segments.append(segment);
    loop->tracks.append(track);
    RouteProvider::TrackApproach resume{closure, 50, true, false};
    const auto remaining = RouteProvider::followTrack({loop}, {}, QStringLiteral("bicycle"), resume);
    QVERIFY(remaining.error.isEmpty());
    QVERIFY(!remaining.points.contains(path.at(1)));
    QCOMPARE(remaining.points.constLast(), path.constLast());
    QCOMPARE(TrackStartPointFinder::find({}, closure), 0);
    QCOMPARE(TrackStartPointFinder::find(path, {}), 0);
}

void MapViewTest::rejoinsTrackWithoutRestartingLoop()
{
    using Document = OsmAnd::GpxDocument;
    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    const QList<QPointF> path{{0, 0}, {0.005, 0}, {0.01, 0}, {0.01, 0.005}, {0.01, 0.01},
                             {0.005, 0.01}, {0, 0.01}, {0, 0.005}, {0, 0.001}, {0, 0.0004}};
    QVERIFY(QGeoCoordinate(path.constFirst().y(), path.constFirst().x()).distanceTo(
                QGeoCoordinate(path.constLast().y(), path.constLast().x())) > 25);
    for (const auto &point : path) {
        auto entry = std::make_shared<Document::WptPt>();
        entry->position = {point.y(), point.x()};
        segment->points.append(entry);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    const auto fixAt = [](const QPointF &point, double bearing) {
        QGeoPositionInfo fix({point.y(), point.x()}, QDateTime::currentDateTimeUtc());
        fix.setAttribute(QGeoPositionInfo::Direction, bearing);
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
        return fix;
    };

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(!planner.trackFromBeginning());
    QVERIFY(planner.followTrack({document}, fixAt(path.at(3), 0)));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points(), path.sliced(3));
    planner.setTrackFromBeginning(true);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points().sliced(1), path);

    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(restored.trackFromBeginning());
    QVERIFY(restored.followTrack({document}, {}));
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    QCOMPARE(restored.points(), path);
    restored.startGuidance();
    restored.updatePosition(fixAt(path.constFirst(), 90));
    const auto activePoints = restored.points();
    const auto activeTarget = restored.nextTarget();
    const auto activeSaved = settings.value(QStringLiteral("navigation/activeRoute"));
    QVERIFY(!restored.followTrack({document, 999, -1}, {}));
    QVERIFY(!restored.followTrack({document, -1, 999}, {}));
    QVERIFY(!restored.followTrack({document, -2, -1}, {}));
    auto empty = std::make_shared<OsmAnd::GpxDocument>();
    QVERIFY(!restored.followTrack({empty}, {}));
    auto attached = std::make_shared<OsmAnd::GpxDocument>();
    attached->creator = QStringLiteral("OsmAndRouterV2");
    auto attachedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto attachedSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    attachedSegment->points = segment->points;
    attachedSegment->routeSegments.append(std::make_shared<OsmAnd::GpxDocument::RouteSegment>());
    attachedTrack->segments.append(attachedSegment);
    attached->tracks.append(attachedTrack);
    RouteProvider::TrackSelection reversed{attached};
    reversed.reverse = true;
    QVERIFY(!RouteProvider::hasNavigableTrackSelection(reversed));
    QVERIFY(!restored.followTrack(reversed, {}));
    auto routeOnly = std::make_shared<OsmAnd::GpxDocument>();
    auto route = std::make_shared<OsmAnd::GpxDocument::Route>();
    route->points = segment->points;
    routeOnly->routes.append(route);
    QVERIFY(RouteProvider::hasNavigableTrackSelection({routeOnly}));
    QVERIFY(RouteProvider::followTrack({routeOnly}, {}, RouteProvider::aircraftProfile).error.isEmpty());
    QVERIFY(RouteProvider::hasNavigableTrackSelection({document}));
    auto invalidSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    auto invalidPoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    invalidPoint->position = {999, 999};
    invalidSegment->points.append(invalidPoint);
    auto invalidTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    invalidTrack->segments.append(invalidSegment);
    routeOnly->tracks.append(invalidTrack);
    QVERIFY(!RouteProvider::hasNavigableTrackSelection({routeOnly}));
    QVERIFY(!RouteProvider::followTrack({routeOnly}, {}, RouteProvider::aircraftProfile).error.isEmpty());
    QVERIFY(restored.guiding());
    QCOMPARE(restored.points(), activePoints);
    QCOMPARE(restored.nextTarget(), activeTarget);
    QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")), activeSaved);
    const QPointF changedEnd(-0.02, 0.0001);
    QVERIFY(restored.quickActionPoint(changedEnd, 2));
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    QVERIFY(restored.guiding());
    QCOMPARE(restored.m_route.stopIndices.size(), 1);
    QCOMPARE(restored.m_route.points.at(restored.m_route.stopIndices.constFirst()), path.constLast());
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(path.constLast().y(), path.constLast().x()));
    QCOMPARE(restored.points().constLast(), changedEnd);
    QVERIFY(restored.quickActionRemoveNext());
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    QVERIFY(restored.guiding());
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(changedEnd.y(), changedEnd.x()));
    QCOMPARE(restored.points().constLast(), changedEnd);
    // Passing a followed-track intermediate advances the target, including
    // when the next recalculation starts after that point.
    QVERIFY(restored.quickActionPoint(path.at(2), 3));
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(path.at(2).y(), path.at(2).x()));
    restored.updatePosition(fixAt(path.at(1), 90));
    restored.updatePosition(fixAt(path.at(2), 90));
    QTRY_COMPARE(restored.nextTarget(), QGeoCoordinate(changedEnd.y(), changedEnd.x()));
    QVERIFY(restored.stops().isEmpty());
    restored.stopGuidance();
    QVERIFY(restored.followTrack({document}, {}));
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    restored.startGuidance();
    restored.updatePosition(fixAt(path.constFirst(), 90));
    for (int index = 1; index < 9; ++index) {
        const auto &previous = path.at(index - 1);
        const auto &point = path.at(index);
        const QGeoCoordinate from(previous.y(), previous.x());
        const QGeoCoordinate to(point.y(), point.x());
        restored.updatePosition(fixAt(point, from.azimuthTo(to)));
    }
    QVERIFY(restored.guiding());
    const QPointF detour(-0.002, 0.0002);
    restored.updatePosition(fixAt(detour, 270));
    QCOMPARE(restored.guidance(), QStringLiteral("Recalculating route…"));
    QTRY_COMPARE(restored.points().constFirst(), detour);
    QCOMPARE(restored.points().constLast(), path.constLast());
    QVERIFY(restored.points().size() <= 3);
    restored.updatePosition(fixAt(path.constLast(), 90));
    QVERIFY(!restored.guiding());
    QCOMPARE(restored.guidance(), QStringLiteral("You have arrived."));

    QSettings replacementSettings(directory.filePath(QStringLiteral("replacement.ini")), QSettings::IniFormat);
    RoutePlanner replacement;
    replacement.setSettings(replacementSettings);
    QVERIFY(replacement.followTrack({document}, {}));
    QTRY_COMPARE(replacement.state(), RoutePlanner::Ready);
    replacement.startGuidance();
    for (int index = 0; index < 9; ++index)
        replacement.updatePosition(fixAt(path.at(index), 90));
    QVERIFY(replacement.guiding());
    QVERIFY(replacement.m_trackRemaining > 0);
    QVERIFY(replacement.quickActionPoint(path.constFirst(), 0));
    QTRY_COMPARE(replacement.state(), RoutePlanner::Ready);
    QVERIFY(replacement.guiding());
    QCOMPARE(replacement.points().constFirst(), path.constFirst());
    QCOMPARE(replacement.points().constLast(), path.constLast());
    QCoreApplication::processEvents();
    QVERIFY(!replacement.arrivalPending());
    QVERIFY(replacement.guiding());
}

void MapViewTest::reversesOrdinaryTrackDestination_data()
{
    QTest::addColumn<double>("offset");
    QTest::addColumn<bool>("moves");
    QTest::newRow("near") << 0.00005 << true;
    QTest::newRow("far") << 0.00015 << false;
    QTest::newRow("just-under-10m") << 0.000089906 << true;
    QTest::newRow("just-over-10m") << 0.000089908 << false;
    QTest::newRow("exactly-10m") << (10.0 / (6372800.0 * std::acos(-1.0) / 180.0)) << false;
}

void MapViewTest::reversesOrdinaryTrackDestination()
{
    QFETCH(double, offset);
    QFETCH(bool, moves);
    using Document = OsmAnd::GpxDocument;
    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    const QPointF first(0, 0), last(0.01, 0);
    for (const auto &point : {first, QPointF(0.005, 0), last}) {
        auto entry = std::make_shared<Document::WptPt>();
        entry->position = {point.y(), point.x()};
        segment->points.append(entry);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    const QPointF destination(last.x(), offset);
    const double distance = OsmAnd::Utilities::distance(last.x(), last.y(), destination.x(), destination.y());
    if (QByteArray(QTest::currentDataTag()) == "exactly-10m")
        QCOMPARE(distance, 10.0);
    else
        QVERIFY(moves ? distance < 10 : distance > 10);

    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix({0, 0.001}, QDateTime::currentDateTimeUtc());
    QVERIFY(planner.followTrack({document}, fix));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!planner.m_calculationInFlight);
    QVERIFY(planner.quickActionPoint(destination, 1));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!planner.m_calculationInFlight);
    QCOMPARE(planner.m_end, destination);
    const auto originalStart = planner.m_trackStart;
    planner.reverse();
    QCOMPARE(planner.m_end, moves ? first : destination);
    QCOMPARE(planner.m_trackStart, originalStart);
    QTRY_VERIFY(!planner.m_calculationInFlight);
}

void MapViewTest::reversesOrdinaryTrackDestinationVariants()
{
    using Document = OsmAnd::GpxDocument;
    const QPointF a(0, 0), b(0.01, 0), c(0.02, 0), d(0.03, 0);
    auto makePoint = [](const QPointF &point) {
        auto entry = std::make_shared<Document::WptPt>();
        entry->position = {point.y(), point.x()};
        return entry;
    };
    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto first = std::make_shared<Document::TrkSegment>();
    auto second = std::make_shared<Document::TrkSegment>();
    first->points = {makePoint(a), makePoint(b)};
    second->points = {makePoint(c), makePoint(d)};
    track->segments = {first, second};
    document->tracks.append(track);
    auto run = [&](RouteProvider::TrackSelection selection, QPointF end, bool destination,
                   QPointF expected, QList<QPointF> stops = {}) {
        RoutePlanner planner;
        planner.setProfile(RouteProvider::aircraftProfile);
        planner.m_track = selection;
        planner.m_trackStart = QGeoPositionInfo(QGeoCoordinate(1, 1), QDateTime::currentDateTimeUtc());
        const auto start = planner.m_trackStart;
        planner.m_destinationSet = destination;
        planner.m_end = end;
        planner.m_stops = stops;
        planner.m_state = RoutePlanner::Ready;
        planner.reverse();
        QCOMPARE(planner.m_end, expected);
        QCOMPARE(planner.m_destinationSet, destination);
        QCOMPARE(planner.m_trackStart, start);
        QCOMPARE(planner.m_stops, stops);
        QTRY_VERIFY(!planner.m_calculationInFlight);
    };
    run({document}, d, true, a, {b, c}); // whole track; explicit intermediates
    run({document, 1}, d, true, c);       // selected non-empty segment
    run({document, -1, -1, true}, a, true, d); // reverse back
    run({document}, d, false, d);         // default route destination remains implicit
    track->segments.prepend(std::make_shared<Document::TrkSegment>());
    run({document, 1}, b, true, b);       // Android and osmlin indexes disagree
    track->segments.removeFirst();
    auto rte = std::make_shared<Document::Route>();
    rte->points = {makePoint(a), makePoint(d)};
    document->routes.append(rte);
    run({document, -1, 0}, d, true, d);  // route point preparation excluded
    second->routeSegments.append(std::make_shared<Document::RouteSegment>());
    second->routeTypes.append(std::make_shared<Document::RouteType>());
    run({document, 0}, b, true, b);      // attached route anywhere in file
    second->routeSegments.clear();
    second->routeTypes.clear();
    document->creator = QStringLiteral("OsmAndRouterV2");
    run({document}, d, true, d);         // saved-route preparation excluded
    document->creator = QStringLiteral("cloudmade");
    run({document}, d, true, d);         // Android uses waypoint geometry
    document->creator.clear();

    {
        RoutePlanner empty;
        empty.setProfile(RouteProvider::aircraftProfile);
        empty.m_track.document = std::make_shared<Document>();
        empty.m_destinationSet = true;
        empty.m_end = b;
        empty.m_state = RoutePlanner::Ready;
        empty.reverse();
        QCOMPARE(empty.m_end, b);
        QTRY_COMPARE(empty.state(), RoutePlanner::Failed);
        QVERIFY(!empty.m_route.error.isEmpty());
        QCOMPARE(empty.m_end, b);
        QVERIFY(empty.m_track.reverse);
        QTRY_VERIFY(!empty.m_calculationInFlight);
    }

    RoutePlanner explicitStart;
    explicitStart.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(explicitStart.followTrack({document}, QGeoPositionInfo(
        QGeoCoordinate(0, 0.001), QDateTime::currentDateTimeUtc())));
    QTRY_COMPARE(explicitStart.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!explicitStart.m_calculationInFlight);
    QVERIFY(explicitStart.quickActionPoint(QPointF(0.004, 0.004), 0));
    QTRY_COMPARE(explicitStart.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!explicitStart.m_calculationInFlight);
    QVERIFY(explicitStart.quickActionPoint(d, 1));
    QTRY_COMPARE(explicitStart.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!explicitStart.m_calculationInFlight);
    const auto explicitPosition = explicitStart.m_trackStart;
    explicitStart.reverse();
    QCOMPARE(explicitStart.m_end, a);
    QCOMPARE(explicitStart.m_trackStart, explicitPosition); // outside 10m of old start
    QTRY_VERIFY(!explicitStart.m_calculationInFlight);
}

void MapViewTest::joinsSavedGpxRouteAhead()
{
    using Document = OsmAnd::GpxDocument;
    auto waypointDocument = std::make_shared<Document>();
    auto waypointRoute = std::make_shared<Document::Route>();
    for (const QPointF point : {QPointF(0, 0), QPointF(0.001, 0), QPointF(0.002, 0)}) {
        auto entry = std::make_shared<Document::WptPt>();
        entry->position = {point.y(), point.x()};
        waypointRoute->points.append(entry);
    }
    waypointDocument->routes.append(waypointRoute);
    RouteProvider::TrackSelection waypointSelection{waypointDocument};
    waypointSelection.connectRoutePointsStraight = true;
    const auto straight = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"));
    QVERIFY2(straight.error.isEmpty(), qPrintable(straight.error));
    QCOMPARE(straight.points, (QList<QPointF>{{0, 0}, {0.001, 0}, {0.002, 0}}));
    QVERIFY(straight.stopIndices.isEmpty());
    RouteProgress progress;
    progress.reset(straight);
    const QGeoPositionInfo middleFix({0, 0.001}, QDateTime::currentDateTimeUtc());
    const auto middleProgress = progress.advance(middleFix, straight, 10);
    QCOMPARE(middleProgress.passedStops, 0);
    QVERIFY(!middleProgress.arrived);

    // An initial midpoint join has no prior guidance progress.
    const QPointF midpointStart(0.0011, 0);
    RouteProvider::TrackApproach midpointApproach;
    midpointApproach.position = {{midpointStart.y(), midpointStart.x()}, QDateTime::currentDateTimeUtc()};
    midpointApproach.fromBeginning = false;
    const auto midpointJoin = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"), midpointApproach);
    QVERIFY2(midpointJoin.error.isEmpty(), qPrintable(midpointJoin.error));
    QCOMPARE(midpointJoin.points, (QList<QPointF>{midpointStart, {0.001, 0}, {0.002, 0}}));
    QVERIFY(midpointJoin.stopIndices.isEmpty());
    midpointApproach.fromBeginning = true;
    const auto wholeWaypoints = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"), midpointApproach);
    QVERIFY2(wholeWaypoints.error.isEmpty(), qPrintable(wholeWaypoints.error));
    QCOMPARE(wholeWaypoints.points, (QList<QPointF>{midpointStart, {0, 0}, {0.001, 0}, {0.002, 0}}));
    QVERIFY(wholeWaypoints.stopIndices.isEmpty());

    const QPointF closeStart(0.0001, 0);
    RouteProvider::TrackApproach waypointApproach;
    waypointApproach.fromBeginning = true;
    waypointApproach.position = {{closeStart.y(), closeStart.x()}, QDateTime::currentDateTimeUtc()};
    const auto joinedWaypoints = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"), waypointApproach);
    QCOMPARE(joinedWaypoints.points.constFirst(), closeStart);
    QVERIFY(joinedWaypoints.stopIndices.isEmpty());

    // Recalculation from the beginning keeps all saved route points.
    waypointApproach.position = {{0, 0.0019}, QDateTime::currentDateTimeUtc()};
    waypointApproach.previousDistanceToFinish = 0;
    const auto wholeRecalculated = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"), waypointApproach);
    QVERIFY2(wholeRecalculated.error.isEmpty(), qPrintable(wholeRecalculated.error));
    QVERIFY(wholeRecalculated.points.contains(QPointF(0, 0)));
    waypointApproach.fromBeginning = false;
    const auto remainingWaypoints = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"), waypointApproach);
    QVERIFY2(remainingWaypoints.error.isEmpty(), qPrintable(remainingWaypoints.error));
    QVERIFY(!remainingWaypoints.points.contains(QPointF(0, 0)));
    waypointSelection.reverse = true;
    const auto reverse = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"));
    QCOMPARE(reverse.points, (QList<QPointF>{{0.002, 0}, {0.001, 0}, {0, 0}}));
    waypointSelection.connectRoutePointsStraight = false;
    QVERIFY(!RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car")).error.isEmpty());

    auto document = std::make_shared<Document>();
    document->creator = QStringLiteral("OsmAndRouterV2");
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    const QList<QPointF> path{{0, 0}, {0.003, 0}, {0.004, 0}, {0.004, 0.001},
                              {0.006, 0.001}, {0.009, 0.001}};
    for (const auto &point : path) {
        auto entry = std::make_shared<Document::WptPt>();
        entry->position = {point.y(), point.x()};
        segment->points.append(entry);
    }
    auto saved = std::make_shared<Document::RouteSegment>();
    saved->startTrackPointIndex = QStringLiteral("0");
    saved->length = QString::number(path.size());
    saved->segmentTime = QStringLiteral("120");
    saved->turnType = QStringLiteral("TL");
    saved->names = QStringLiteral("0,1,2,999,broken");
    for (const auto &[tag, value] : QList<QPair<QString, QString>>{
             {QStringLiteral("name"), QStringLiteral("Main Street")},
             {QStringLiteral("ref"), QStringLiteral("A 1")},
             {QStringLiteral("junction:ref"), QStringLiteral("12")}}) {
        auto type = std::make_shared<Document::RouteType>();
        type->tag = tag;
        type->value = value;
        segment->routeTypes.append(type);
    }
    segment->routeSegments.append(saved);
    track->segments.append(segment);
    document->tracks.append(track);
    const auto namedTrack = RouteProvider::followTrack({document}, {}, QStringLiteral("car"));
    QVERIFY2(namedTrack.error.isEmpty(), qPrintable(namedTrack.error));
    QVERIFY(!namedTrack.steps.isEmpty());
    QCOMPARE(namedTrack.steps.first().streetName, QStringLiteral("Main Street"));
    QCOMPARE(namedTrack.steps.first().streetRef, QStringLiteral("A 1"));
    QCOMPARE(namedTrack.steps.first().exitRef, QStringLiteral("12"));
    const QPointF origin(0.003, -0.00025);
    const QGeoPositionInfo fix({origin.y(), origin.x()}, QDateTime::currentDateTimeUtc());
    RouteProvider::TrackSelection selection{document};
    RouteProvider::TrackApproach approach{fix};
    const auto follow = [&] {
        return RouteProvider::followTrack(selection, {}, QStringLiteral("car"), approach);
    };

    auto route = follow();
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QVERIFY(!route.warning.isEmpty());
    QCOMPARE(route.points, (QList<QPointF>{origin, path.at(4), path.at(5)}));
    QCOMPARE(route.edgeTimes.size(), route.points.size() - 1);
    QVERIFY(route.duration > 0);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(planner.trackRouteConnections());
    QVERIFY(planner.followTrack(selection, fix));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points(), route.points);
    planner.setTrackRouteConnections(false);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(planner.routeWarning().isEmpty());
    auto expected = path.sliced(1);
    expected.prepend(origin);
    QCOMPARE(planner.points(), expected);
    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(!restored.trackRouteConnections());
    planner.setTrackRecalculateReverse(false);
    RoutePlanner restoredStrategy;
    restoredStrategy.setSettings(settings);
    QVERIFY(!restoredStrategy.trackRecalculateReverse());

    approach.fromBeginning = true;
    QCOMPARE(follow().points.sliced(1), path);
    approach.routeConnections = false;
    QCOMPARE(follow().points, path);

    approach.fromBeginning = false;
    approach.routeConnections = true;
    approach.position = {{0.001, 0.008}, QDateTime::currentDateTimeUtc()};
    QCOMPARE(follow().points, (QList<QPointF>{{0.008, 0.001}, path.constLast()}));

    approach.position = fix;
    selection.reverse = true;
    selection.recalculateReverseRoute = false;
    QCOMPARE(follow().points, (QList<QPointF>{path.at(1), path.at(0)}));
    selection.reverse = false;
    segment->routeSegments.clear();
    QCOMPARE(follow().points, path.sliced(1));

    auto split = std::make_shared<Document>();
    auto splitTrack = std::make_shared<Document::Track>();
    for (const QList<QPointF> points : {QList<QPointF>{{0, 0}}, QList<QPointF>{{0.002, 0}, {0.003, 0}}}) {
        auto part = std::make_shared<Document::TrkSegment>();
        for (const auto &point : points) {
            auto entry = std::make_shared<Document::WptPt>();
            entry->position = {point.y(), point.x()};
            part->points.append(entry);
        }
        splitTrack->segments.append(part);
    }
    split->tracks.append(splitTrack);
    RouteProvider::TrackApproach whole;
    whole.fromBeginning = true;
    const auto withGap = RouteProvider::followTrack({split}, {}, QStringLiteral("car"), whole);
    QCOMPARE(withGap.points, (QList<QPointF>{{0, 0}, {0.002, 0}, {0.003, 0}}));
    QVERIFY(!withGap.warning.isEmpty());
    RouteProvider::Options online;
    online.onlineRouting = true;
    online.onlineUrl = QStringLiteral("http://127.0.0.1:1");
    const auto offlineGap = RouteProvider::followTrack({split}, {}, QStringLiteral("car"), whole, online);
    QCOMPARE(offlineGap.points, withGap.points);
    QVERIFY(!offlineGap.warning.isEmpty());
    whole.routeConnections = false;
    const auto straightGap = RouteProvider::followTrack({split}, {}, QStringLiteral("car"), whole);
    QCOMPARE(straightGap.points, withGap.points);
    QVERIFY(straightGap.warning.isEmpty());

    // Both Qt's spherical distance and Android's WGS84 distance place these
    // gaps on opposite sides of the 60 m intermediate connector threshold.
    for (const double longitude : {0.00052, 0.00056}) {
        const double distance = QGeoCoordinate(0, 0).distanceTo(QGeoCoordinate(0, longitude));
        const bool aboveThreshold = longitude == 0.00056;
        if (aboveThreshold)
            QVERIFY(distance > 60 && distance < 65);
        else
            QVERIFY(distance > 55 && distance < 60);
        auto boundaryDocument = std::make_shared<Document>();
        auto boundaryTrack = std::make_shared<Document::Track>();
        for (const QList<QPointF> points : {QList<QPointF>{{0, 0}}, QList<QPointF>{{longitude, 0}, {0.003, 0}}}) {
            auto part = std::make_shared<Document::TrkSegment>();
            for (const auto &point : points) {
                auto entry = std::make_shared<Document::WptPt>();
                entry->position = {point.y(), point.x()};
                part->points.append(entry);
            }
            boundaryTrack->segments.append(part);
        }
        boundaryDocument->tracks.append(boundaryTrack);
        const QList<QPointF> expected{{0, 0}, {longitude, 0}, {0.003, 0}};
        for (const bool connections : {true, false}) {
            whole.routeConnections = connections;
            // With no offline maps, a connector attempt fails and reports a
            // warning while keeping the original track as a straight fallback.
            const auto boundary = RouteProvider::followTrack({boundaryDocument}, {}, QStringLiteral("car"), whole);
            QVERIFY2(boundary.error.isEmpty(), qPrintable(boundary.error));
            QCOMPARE(boundary.points, expected);
            QCOMPARE(!boundary.warning.isEmpty(), connections && aboveThreshold);
        }
    }
}

void MapViewTest::announcesConsecutiveTrackTurns_data()
{
    QTest::addColumn<double>("secondLatitude");
    QTest::addColumn<bool>("combined");
    QTest::newRow("close turns") << 0.0007 << true;
    QTest::newRow("separate turns") << 0.003 << false;
}

void MapViewTest::announcesConsecutiveTrackTurns()
{
    QFETCH(double, secondLatitude);
    QFETCH(bool, combined);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("two-turns.gpx"));
    const auto gpx = QStringLiteral(R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.004"/>
        <trkpt lat="%1" lon="0.004"/><trkpt lat="%1" lon="0.008"/></trkseg></trk></gpx>)")
                         .arg(secondLatitude).toUtf8();
    QVERIFY(MapDownloadFixtures::writeFile(source, gpx));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));

    RoutePlanner planner;
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    const auto position = [&](double longitude, int time) {
        QGeoPositionInfo fix({0, longitude}, QDateTime::fromSecsSinceEpoch(time, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
        fix.setAttribute(QGeoPositionInfo::Direction, 90);
        planner.updatePosition(fix);
    };

    planner.startGuidance();
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.takeFirst().first().toString().startsWith(QStringLiteral("Route calculated.")));
    position(0.002, 1); // Approach, about 222 m before the first turn.
    QCOMPARE(speech.count(), 1);
    const auto approach = speech.takeFirst().first().toString();
    QVERIFY2(approach.contains(QStringLiteral("Turn left")), qPrintable(approach));
    QCOMPARE(approach.contains(QStringLiteral("Then bear right")), combined);
    position(0.0035, 2); // Turn now, about 56 m before the first turn.
    QCOMPARE(speech.count(), 1);
    const auto now = speech.takeFirst().first().toString();
    QVERIFY2(now.startsWith(QStringLiteral("Turn left")), qPrintable(now));
    QCOMPARE(now.contains(QStringLiteral("Then in ")), combined);
    QCOMPARE(now.contains(QStringLiteral("Turn right")), combined);
    position(0.0036, 3);
    QVERIFY(speech.isEmpty());
}

void MapViewTest::snapToRoadProjection()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("snap.ini")), QSettings::IniFormat);
    const auto source = directory.filePath(QStringLiteral("route.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(source, QByteArrayLiteral(
        R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.01"/></trkseg></trk></gpx>)")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(planner.snapToRoad());
    planner.setProfile(QStringLiteral("boat"));
    QVERIFY(!planner.snapToRoad());
    planner.setProfile(QStringLiteral("car"));
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QGeoPositionInfo fix({0.0001, 0.005}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    bool projected = true;
    QCOMPARE(planner.displayPosition(fix, &projected), fix);
    QVERIFY(!projected);
    planner.startGuidance();
    planner.updatePosition(fix);
    const auto snapped = planner.displayPosition(fix, &projected);
    QVERIFY(projected);
    QVERIFY(snapped.coordinate().distanceTo(fix.coordinate()) > 10);
    QVERIFY(std::abs(snapped.coordinate().latitude()) < 0.000001);
    QCOMPARE(snapped.attribute(QGeoPositionInfo::HorizontalAccuracy), 10.0);
    planner.setSnapToRoad(false);
    QCOMPARE(planner.displayPosition(fix, &projected), fix);
    QVERIFY(!projected);
    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(!restored.snapToRoad());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(restored.snapToRoad());
    planner.setSnapToRoad(true);
    QGeoPositionInfo onRoad({0, 0.005}, fix.timestamp().addSecs(1));
    onRoad.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    planner.updatePosition(onRoad);
    const auto onRoadDisplay = planner.displayPosition(onRoad, &projected);
    QVERIFY(projected);
    QVERIFY(onRoadDisplay.coordinate().distanceTo(onRoad.coordinate()) < 0.1);
    planner.setSnapToRoad(false);
    QCOMPARE(planner.displayPosition(onRoad, &projected), onRoad);
    QVERIFY(!projected);
    planner.setSnapToRoad(true);
    planner.setOffRouteRecalculation(false);
    QGeoPositionInfo far({0.003, 0.005}, fix.timestamp().addSecs(2));
    far.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    planner.updatePosition(far);
    QCOMPARE(planner.guidance(), QStringLiteral("Off route"));
    QCOMPARE(planner.displayPosition(far, &projected), far);
    QVERIFY(!projected);
    planner.stopGuidance();
    QCOMPARE(planner.displayPosition(fix), fix);
}

void MapViewTest::recalculatesWrongDirectionIndependently()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("reverse.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(source, QByteArrayLiteral(
        R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.01"/></trkseg></trk></gpx>)")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    RoutePlanner planner;
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.setOffRouteRecalculation(false);
    planner.setWrongDirectionRecalculation(false);
    QGeoPositionInfo fix({0, 0.005}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    fix.setAttribute(QGeoPositionInfo::Direction, 89);
    planner.updatePosition(fix);
    planner.setVoiceMuted(true);
    planner.m_deviationRepeatAfter = 60000;
    fix.setAttribute(QGeoPositionInfo::Direction, 270);
    planner.updatePosition(fix);
    QVERIFY(planner.guidance() != QStringLiteral("Recalculating route…"));
    QCOMPARE(planner.m_deviationRepeatAfter, 60000);
    planner.setWrongDirectionRecalculation(true);
    fix.setAttribute(QGeoPositionInfo::Direction, 90);
    planner.updatePosition(fix);
    QVERIFY(planner.guidance() != QStringLiteral("Recalculating route…"));
    fix.setAttribute(QGeoPositionInfo::Direction, 270);
    planner.updatePosition(fix);
    QCOMPARE(planner.guidance(), QStringLiteral("Recalculating route…"));
    QCOMPARE(planner.m_deviationRepeatAfter, 60000);
}

void MapViewTest::recalculatesAnOfflineRoute()
{
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    RoutePlanner planner;
    planner.setMaps({fixture});
    planner.begin();
    planner.choosePoint(start);
    planner.choosePoint(end);
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Ready, 15000);
    const auto original = planner.points();
    planner.startGuidance();

    QGeoPositionInfo offRoute({56.96, 24.15}, QDateTime::currentDateTimeUtc());
    offRoute.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    planner.setOffRouteRecalculation(false);
    planner.updatePosition(offRoute);
    QCOMPARE(planner.guidance(), QStringLiteral("Off route"));
    QCOMPARE(planner.points(), original);
    planner.setOffRouteRecalculation(true);
    QSignalSpy rerouteFailures(&planner, &RoutePlanner::rerouteFailed);
    planner.updatePosition(offRoute);
    QCOMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(planner.guiding());
    QCOMPARE(planner.guidance(), QStringLiteral("Recalculating route…"));
    QCOMPARE(planner.points(), original);
    QTRY_COMPARE_WITH_TIMEOUT(planner.guidance(), QStringLiteral("Off route"), 15000);
    QCOMPARE(planner.points(), original);
    QTRY_COMPARE_WITH_TIMEOUT(rerouteFailures.size(), 1, 15000);
    QVERIFY(!rerouteFailures.first().first().toString().isEmpty());
    QVERIFY(planner.guiding());

    planner.stopGuidance();
    planner.startGuidance();
    planner.updatePosition(offRoute);
    QCOMPARE(planner.guidance(), QStringLiteral("Recalculating route…"));
    planner.clear();
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.guiding());
    QVERIFY(planner.points().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(!planner.m_calculationInFlight, 15000);
    QCOMPARE(rerouteFailures.size(), 1); // The cleared calculation must not report an error.
    // Hold a failed result at the existing watcher boundary until after clear,
    // independent of worker scheduling and map fixture speed.
    RoutePlanner canceled;
    canceled.m_route.points = {{0, 0}, {0, 0.02}};
    canceled.m_route.distance = 2224;
    canceled.m_state = RoutePlanner::Ready;
    canceled.startGuidance();
    QSignalSpy canceledFailures(&canceled, &RoutePlanner::rerouteFailed);
    QPromise<RouteProvider::Route> pending;
    pending.start();
    canceled.m_calculationInFlight = true;
    canceled.m_rerouting = true;
    canceled.m_worker.setFuture(pending.future());
    canceled.clear();
    QVERIFY(canceled.m_discardCalculation);
    RouteProvider::Route canceledResult;
    canceledResult.error = QStringLiteral("canceled result");
    pending.addResult(canceledResult);
    pending.finish();
    QTRY_VERIFY_WITH_TIMEOUT(!canceled.m_calculationInFlight, 15000);
    QVERIFY(canceledFailures.isEmpty());
    QVERIFY(canceled.points().isEmpty());
    planner.begin();
    planner.choosePoint(end);
    planner.choosePoint(start);
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Ready, 15000);
    QVERIFY(QLineF(planner.points().constLast(), start).length() < 0.001);
}
