#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "location/MapLocation.h"
#include "tracks/recording/TrackRecorder.h"
#include "settings/ApplicationProfiles.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QXmlStreamReader>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>

#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

void MapViewTest::excludesCachedFixAfterServiceLoss()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
    const QGeoPositionInfo cached(QGeoCoordinate(56.92, 24.15), QDateTime::currentDateTimeUtc().addSecs(-600));
    {
        auto *source = new TestPositionSource;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, database);
        QVERIFY(recorder.setOptions(0, 0, 0, 0));
        recorder.start();
        QCOMPARE(source->starts, 1);
        QCOMPARE(recorder.pointCount(), 0);
        emit source->errorOccurred(QGeoPositionInfoSource::AccessError);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        source->cached = cached;
        recorder.start();
        QCOMPARE(source->starts, 2);
        QCOMPARE(recorder.state(), TrackRecorder::Recording);
        QCOMPARE(location.fix(), cached);
        QCOMPARE(recorder.pointCount(), 0);
        QVERIFY(recorder.recordedPositions().isEmpty());
        QVERIFY(recorder.visibleSegments().isEmpty());

        // A callback carries no indication of whether its fix came from a cache.
        emit source->positionUpdated(cached);
        QCOMPARE(recorder.pointCount(), 1);
        QCOMPARE(recorder.recordedPositions().first(), cached);
        QVERIFY(recorder.visibleSegments().isEmpty()); // A single point is not a line.
        emit source->positionUpdated(cached);
        QCOMPARE(recorder.pointCount(), 1);
    }
    MapLocation reopenedLocation(new TestPositionSource);
    TrackRecorder reopened(tracks, reopenedLocation, database);
    QCOMPARE(reopened.state(), TrackRecorder::Paused);
    QCOMPARE(reopened.pointCount(), 1);
    QCOMPARE(reopened.recordedPositions().first(), cached);
    QVERIFY(reopened.visibleSegments().isEmpty());
}

void MapViewTest::recordsStaleProviderCallbacks()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    auto *source = new TestPositionSource;
    const auto now = QDateTime::currentDateTimeUtc();
    source->cached = QGeoPositionInfo(QGeoCoordinate(56.92, 24.15), now);
    MapLocation location(source);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("draft.sqlite")));
    QVERIFY(recorder.setOptions(0, 0, 0, 0));
    recorder.start();
    QCOMPARE(recorder.pointCount(), 0); // Explicit last-known lookup is display only.
    QCOMPARE(location.fix(), source->cached);
    const QSignalSpy processed(&location, &MapLocation::deviceFixProcessed);
    const QGeoPositionInfo future(QGeoCoordinate(56.95, 24.18), now.addDays(1));
    emit source->positionUpdated(future);
    QCOMPARE(recorder.pointCount(), 0);

    QGeoPositionInfo fix(QGeoCoordinate(56.93, 24.16), now.addSecs(-3600));
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 1);
    QCOMPARE(recorder.recordedPositions().first(), fix);
    QCOMPARE(location.fix(), source->cached); // Recording does not rewind the map.
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 1);
    fix.setCoordinate(QGeoCoordinate(56.94, 24.17));
    emit source->positionUpdated(fix); // Duplicate timestamp, different coordinates.
    QCOMPARE(recorder.pointCount(), 1);
    fix.setTimestamp(now.addSecs(-3601));
    emit source->positionUpdated(fix); // An older callback cannot rewind the recording.
    QCOMPARE(recorder.pointCount(), 1);
    fix.setTimestamp(now.addSecs(-3599));
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 2);
    fix.setTimestamp(now.addSecs(3600));
    emit source->positionUpdated(fix); // Future outlier must not poison recording order.
    QCOMPARE(recorder.pointCount(), 2);
    fix.setTimestamp(now.addSecs(-3598));
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 3);
    QVERIFY(processed.isEmpty()); // Neither stale fixes nor outliers reach live monitoring.

    location.beginSimulation(MapLocation::SimulationSource::Navigation);
    fix.setTimestamp(now.addSecs(-3597));
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 3);
    location.setSimulatedFix(fix); // Navigation simulation is display-only.
    QCOMPARE(location.fix(), fix);
    QCOMPARE(recorder.pointCount(), 3);
    location.endSimulation();
    location.prepareForSleep(true);
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 3);
    location.prepareForSleep(false);
    emit source->positionUpdated(fix); // Wake requires a newer device fix.
    QCOMPARE(recorder.pointCount(), 3);
    fix.setTimestamp(now.addSecs(1));
    emit source->positionUpdated(fix);
    QCOMPARE(recorder.pointCount(), 4);
    QCOMPARE(processed.size(), 1);

    location.clearLostFix();
    QVERIFY(!location.fix().isValid());
    emit source->positionUpdated(fix); // Lost-fix recovery rejects the last device timestamp.
    QCOMPARE(recorder.pointCount(), 4);
    fix.setTimestamp(now.addSecs(2));
    emit source->positionUpdated(fix); // A newer provider callback resumes recording.
    QCOMPARE(recorder.pointCount(), 5);
    QCOMPARE(recorder.recordedPositions().last(), fix);
    QCOMPARE(processed.size(), 2);
}

void MapViewTest::rebindsRecorderToLiveProviderAfterTeardown()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    const auto now = QDateTime::currentDateTimeUtc();

    {
        TrackRecorder recorder(tracks, location, database);
        QVERIFY(recorder.setOptions(0, 0, 0, 0));
        recorder.start();
        emit source->positionUpdated(
            QGeoPositionInfo(QGeoCoordinate(56.93, 24.16), now));
        QCOMPARE(recorder.pointCount(), 1);
    }

    // The provider and MapLocation outlive the recorder. Its signal connection
    // must be gone until a replacement recorder binds to the same live source.
    const QGeoPositionInfo duringGap(QGeoCoordinate(56.94, 24.17), now.addSecs(1));
    emit source->positionUpdated(duringGap);

    {
        TrackRecorder recorder(tracks, location, database);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QCOMPARE(recorder.pointCount(), 1);
        QVERIFY(recorder.setOptions(0, 0, 0, 0));
        recorder.start();
        const QGeoPositionInfo rebound(QGeoCoordinate(56.95, 24.18), now.addSecs(2));
        emit source->positionUpdated(rebound);
        QCOMPARE(recorder.pointCount(), 2);
        QCOMPARE(recorder.recordedPositions().last(), rebound);
    }
}
