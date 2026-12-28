#include <OsmAndCore/QtExtensions.h>

#include "mapview/routing/TrackTargetTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "tracks/Tracks.h"
#include "tracks/recording/TrackRecorder.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "mapview/routing/TimedGpxFixture.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void TrackTargetTest::recordsStandalonePlaybackAndRestoresDeviceFix()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")));
    MapView map;
    map.setLocation(&location);
    recorder.start();
    QCOMPARE(recorder.state(), TrackRecorder::Recording);
    source->report({24.159547, 56.92607}, 1);
    QCOMPARE(recorder.pointCount(), 1);
    QVERIFY(location.fix().isValid());
    recorder.pause();
    QCOMPARE(recorder.state(), TrackRecorder::Paused);
    source->report({24.15, 56.92}, 8);
    QCOMPARE(location.fix().timestamp(), source->epoch.addSecs(8));
    recorder.start();
    QCOMPARE(recorder.state(), TrackRecorder::Recording);
    QCOMPARE(recorder.pointCount(), 1);

    // A standalone GPX simulation uses the same location provider without
    // replacing its underlying real fix, and rejects invalid input atomically.
    const auto gpxPath = directory.filePath(QStringLiteral("simulation.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(gpxPath, TimedGpxFixture::withMiddlePointHdop()));
    QVERIFY(!map.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 9, 0));
    QVERIFY(!map.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 100000));
    QVERIFY(map.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 2, 50));
    QVERIFY(map.gpxSimulationActive());
    QVERIFY(qAbs(location.fix().coordinate().latitude() - 56.902) < 0.00001);
    QCOMPARE(recorder.pointCount(), 2);
    const auto recordedPlaybackFix = recorder.recordedPositions().constLast();
    QCOMPARE(recordedPlaybackFix, location.fix());
    source->epoch = recordedPlaybackFix.timestamp();
    source->report({24.16, 56.92}, 6);
    QCOMPARE(recorder.pointCount(), 2);
    QVERIFY(!map.startGpxSimulation(QUrl::fromLocalFile(QStringLiteral("/missing.gpx")), 1, 0));
    QVERIFY(map.gpxSimulationActive());
    map.stopGpxSimulation();
    QVERIFY(!map.gpxSimulationActive());
    QCOMPARE(location.fix().timestamp(), source->epoch.addSecs(6));
    source->report({24.17, 56.93}, 7);
    QCOMPARE(recorder.pointCount(), 3);
    QCOMPARE(recorder.recordedPositions().constLast().coordinate(), QGeoCoordinate(56.93, 24.17, 35));
    map.setRecorder(&recorder);
    QVERIFY(map.startGpxSimulation({}, 1, 0, true));
    QVERIFY(map.gpxSimulationActive());
    map.stopGpxSimulation();
}

void TrackTargetTest::simulationCanceledFromActiveNotification()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto gpxPath = directory.filePath(QStringLiteral("timed.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(gpxPath, TimedGpxFixture::withoutMiddlePointHdop()));
    // Direct active-change handlers are allowed to cancel before startup.
    // The following live device fix must not remain hidden by a ghost simulation.
    auto *source = new TestPositionSource;
    MapLocation canceled(source);
    MapView map;
    map.setLocation(&canceled);
    const auto connection = connect(&map, &MapView::gpxSimulationActiveChanged, &map, [&] {
        if (map.gpxSimulationActive())
            map.stopGpxSimulation();
    });
    QVERIFY(map.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 0));
    QVERIFY(!map.gpxSimulationActive());
    source->report({24.16, 56.92}, 1);
    QVERIFY(canceled.fix().isValid());
    QCOMPARE(canceled.fix().coordinate(), QGeoCoordinate(56.92, 24.16, 35));
    disconnect(connection);
}

void TrackTargetTest::simulationLocationReplacedDuringStartup()
{
    // Replacement from beginSimulation's synchronous notification must end
    // the old source's simulation before it can suppress subsequent GPS fixes.
    auto *oldSource = new TestPositionSource;
    MapLocation oldLocation(oldSource);
    MapLocation replacement(new TestPositionSource);
    MapView ordinary;
    ordinary.setLocation(&oldLocation);
    ordinary.setSimulateNavigation(true);
    auto *planner = ordinary.routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner->beginThrough({{0, 0}, {0, 0.01}}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    connect(&oldLocation, &MapLocation::followingChanged, &ordinary, [&] {
        if (oldLocation.following())
            ordinary.setLocation(&replacement);
    });
    planner->startGuidance();
    QCOMPARE(ordinary.location(), &replacement);
    QVERIFY(!planner->guiding());
    oldSource->report({24.16, 56.92}, 1);
    QVERIFY(oldLocation.fix().isValid());
    QCOMPARE(oldLocation.fix().coordinate(), QGeoCoordinate(56.92, 24.16, 35));
}

void TrackTargetTest::simulationStoppedFromRecordingNotification()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto gpxPath = directory.filePath(QStringLiteral("timed.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(gpxPath, TimedGpxFixture::withoutMiddlePointHdop()));
    // A recorder can synchronously stop playback before the simulated fix is
    // displayed. The stopped frame must not overwrite the restored live fix.
    auto *recordingSource = new TestPositionSource;
    MapLocation recordingLocation(recordingSource);
    MapView recordingMap;
    recordingMap.setLocation(&recordingLocation);
    recordingSource->report({24.16, 56.92}, 1);
    const auto liveFix = recordingLocation.fix();
    connect(&recordingLocation, &MapLocation::recordingFix, &recordingMap, [&] {
        recordingMap.stopGpxSimulation();
    });
    QVERIFY(recordingMap.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 0));
    QVERIFY(!recordingMap.gpxSimulationActive());
    QCOMPARE(recordingLocation.fix(), liveFix);
}

void TrackTargetTest::simulationReplacedFromNavigationNotification()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto gpxPath = directory.filePath(QStringLiteral("timed.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(gpxPath, TimedGpxFixture::withoutMiddlePointHdop()));
    // A direct navigation observer can replace playback during displayFix.
    // The superseded frame must not recenter over the replacement frame.
    auto *navigationSource = new TestPositionSource;
    MapLocation navigationLocation(navigationSource);
    MapView navigationMap;
    navigationMap.setLocation(&navigationLocation);
    navigationSource->report({24.16, 56.92}, 1);
    QSignalSpy centers(&navigationLocation, &MapLocation::centerRequested);
    bool replaced = false;
    connect(&navigationLocation, &MapLocation::positionForNavigation, &navigationMap,
            [&](const QGeoPositionInfo &fix, bool) {
        if (!replaced && fix.isValid() && fix.coordinate().latitude() < 56.91) {
            replaced = true;
            navigationMap.stopGpxSimulation();
            navigationMap.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 50);
        }
    });
    QVERIFY(navigationMap.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 0));
    QVERIFY(replaced);
    QVERIFY(navigationMap.gpxSimulationActive());
    QVERIFY(qAbs(navigationLocation.coordinate().latitude() - 56.902) < 0.00001);
    QVERIFY(!centers.isEmpty());
    QCOMPARE(qvariant_cast<QGeoCoordinate>(centers.constLast().at(0)), navigationLocation.coordinate());
    navigationMap.stopGpxSimulation();
}

void TrackTargetTest::simulationLatestLocationReplacementWins()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto gpxPath = directory.filePath(QStringLiteral("timed.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(gpxPath, TimedGpxFixture::withoutMiddlePointHdop()));
    // Stopping the old session emits followingChanged synchronously while
    // setLocation is in progress. A newer replacement must not be overwritten
    // by the older call when that notification returns.
    MapLocation replacingLocation(new TestPositionSource);
    MapLocation firstReplacement(new TestPositionSource);
    MapLocation latestReplacement(new TestPositionSource);
    MapView replacingMap;
    replacingMap.setLocation(&replacingLocation);
    QVERIFY(replacingMap.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 0));
    connect(&replacingLocation, &MapLocation::followingChanged, &replacingMap, [&] {
        if (!replacingLocation.following())
            replacingMap.setLocation(&latestReplacement);
    });
    replacingMap.setLocation(&firstReplacement);
    QCOMPARE(replacingMap.location(), &latestReplacement);
}

void TrackTargetTest::simulationRestartedDuringLocationReplacement()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto gpxPath = directory.filePath(QStringLiteral("timed.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(gpxPath, TimedGpxFixture::withoutMiddlePointHdop()));
    // A newer playback started from shutdown keeps its original location;
    // the superseded replacement must not orphan the active simulation.
    auto *restartSource = new TestPositionSource;
    MapLocation restartLocation(restartSource);
    MapLocation abandonedReplacement(new TestPositionSource);
    MapView restartMap;
    restartMap.setLocation(&restartLocation);
    QVERIFY(restartMap.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 0));
    bool restartedDuringReplacement = false;
    connect(&restartLocation, &MapLocation::followingChanged, &restartMap, [&] {
        if (!restartLocation.following() && !restartedDuringReplacement) {
            restartedDuringReplacement = true;
            restartMap.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 0);
        }
    });
    restartMap.setLocation(&abandonedReplacement);
    QVERIFY(restartedDuringReplacement);
    QCOMPARE(restartMap.location(), &restartLocation);
    QVERIFY(restartMap.gpxSimulationActive());
    restartMap.stopGpxSimulation();
    restartSource->report({24.16, 56.92}, 1);
    QCOMPARE(restartLocation.fix().coordinate(), QGeoCoordinate(56.92, 24.16, 35));
}

void TrackTargetTest::simulationPausedDuringStartup()
{
    // Pausing from the initial follow notification must preserve the session
    // for resume rather than starting its timer while guidance is paused.
    auto *pauseSource = new TestPositionSource;
    MapLocation pauseLocation(pauseSource);
    MapView pauseMap;
    pauseMap.setLocation(&pauseLocation);
    pauseMap.setSimulateNavigation(true);
    auto *pausePlanner = pauseMap.routePlanner();
    pausePlanner->setProfile(RouteProvider::aircraftProfile);
    QVERIFY(pausePlanner->beginThrough({{0, 0}, {0, 0.01}}));
    QTRY_COMPARE(pausePlanner->state(), RoutePlanner::Ready);
    const auto pauseConnection = connect(&pauseLocation, &MapLocation::followingChanged, &pauseMap, [&] {
        if (pauseLocation.following())
            pausePlanner->pauseGuidance();
    });
    pausePlanner->startGuidance();
    QVERIFY(pausePlanner->guidancePaused());
    disconnect(pauseConnection);
    pausePlanner->startGuidance();
    QVERIFY(pausePlanner->guiding());
    pausePlanner->stopGuidance();
    pauseSource->report({24.16, 56.92}, 1);
    QCOMPARE(pauseLocation.fix().coordinate(), QGeoCoordinate(56.92, 24.16, 35));
}

void TrackTargetTest::simulationRestartedFromActiveNotification()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto gpxPath = directory.filePath(QStringLiteral("timed.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(gpxPath, TimedGpxFixture::withoutMiddlePointHdop()));
    // A replacement session started by a direct active notification must not
    // be advanced a second time by the superseded startup.
    MapLocation restartedLocation(new TestPositionSource);
    MapView restarted;
    restarted.setLocation(&restartedLocation);
    bool restartedOnce = false;
    connect(&restarted, &MapView::gpxSimulationActiveChanged, &restarted, [&] {
        if (!restartedOnce && restarted.gpxSimulationActive()) {
            restartedOnce = true;
            restarted.stopGpxSimulation();
            restarted.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 0);
        }
    });
    QVERIFY(restarted.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 0));
    QVERIFY(restarted.gpxSimulationActive());
    QVERIFY(qAbs(restartedLocation.coordinate().latitude() - 56.901) < 0.00001);
    restarted.stopGpxSimulation();
}

void TrackTargetTest::simulationEndsWhenLocationDestroyed()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto gpxPath = directory.filePath(QStringLiteral("timed.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(gpxPath, TimedGpxFixture::withoutMiddlePointHdop()));
    // Direct destruction of a playback source ends GPX and leaves no timer
    // targeting the destroyed location.
    MapView destroyedMap;
    auto *destroyedLocation = new MapLocation(new TestPositionSource);
    destroyedMap.setLocation(destroyedLocation);
    QVERIFY(destroyedMap.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 0));
    delete destroyedLocation;
    QVERIFY(!destroyedMap.location());
    QVERIFY(!destroyedMap.gpxSimulationActive());
}

void TrackTargetTest::simulationLocationDestroyedDuringStop()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto gpxPath = directory.filePath(QStringLiteral("timed.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(gpxPath, TimedGpxFixture::withoutMiddlePointHdop()));
    MapView map;
    auto *location = new MapLocation(new TestPositionSource);
    map.setLocation(location);
    QVERIFY(map.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 1, 0));
    QVERIFY(location->following());
    bool destroyed = false;
    connect(location, &MapLocation::followingChanged, &map, [&] {
        if (!location->following()) {
            delete location;
            location = nullptr;
            destroyed = true;
        }
    });
    map.stopGpxSimulation();
    QVERIFY(destroyed);
    QVERIFY(!map.location());
    QVERIFY(!map.gpxSimulationActive());
}
