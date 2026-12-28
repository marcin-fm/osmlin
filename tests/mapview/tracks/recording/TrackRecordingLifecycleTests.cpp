#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/tracks/TrackRecordingFilterTest.h"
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

void MapViewTest::normalizesRecordedFixTimestamps()
{
    const auto now = QDateTime::currentDateTimeUtc();
    constexpr qint64 limit = 28LL * 24 * 60 * 60 * 1000;
    for (const int sign : {-1, 1}) {
        const auto inside = now.addMSecs(sign * (limit - 1));
        QCOMPARE(TrackRecorder::recordingTimestamp(inside, now), inside);
        QCOMPARE(TrackRecorder::recordingTimestamp(now.addMSecs(sign * limit), now), now);
        QCOMPARE(TrackRecorder::recordingTimestamp(now.addMSecs(sign * (limit + 1)), now), now);
    }
}

void TrackRecordingFilterTest::rejectsFutureProviderFixBeforeRecording()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto now = QDateTime::currentDateTimeUtc();
    // The location guard rejects a far-future callback without poisoning the next fix.
    {
        auto *source = new TestPositionSource;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("source-path.sqlite")));
        recorder.start();
        const auto report = [source](const QDateTime &time, double longitude) {
            QGeoPositionInfo fix(QGeoCoordinate(56.92607, longitude), time);
            fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
            fix.setAttribute(QGeoPositionInfo::GroundSpeed, 2.5);
            emit source->positionUpdated(fix);
        };
        report(now.addDays(29), 24.160547);
        QCOMPARE(recorder.pointCount(), 0);
        report(QDateTime::currentDateTimeUtc(), 24.160547);
        QCOMPARE(recorder.pointCount(), 1);
        const auto timestamp = recorder.recordedPositions().first().timestamp();
        QVERIFY(timestamp >= now && timestamp <= QDateTime::currentDateTimeUtc());
    }
}

void TrackRecordingFilterTest::recordsStaleFixWithoutRewindingMap()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto now = QDateTime::currentDateTimeUtc();
    // A stale provider sample is eligible for recording, but must not rewind the map.
    const auto stalePath = directory.filePath(QStringLiteral("stale-provider.sqlite"));
    const QGeoCoordinate stalePoint(56.92607, 24.159547);
    QDateTime storedTime;
    {
        auto *source = new TestPositionSource;
        source->cached = QGeoPositionInfo(QGeoCoordinate(56.92, 24.15), now);
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, stalePath);
        QVERIFY(recorder.setOptions(0, 0, 0, 0));
        recorder.start();
        QCOMPARE(recorder.pointCount(), 0);
        const auto before = QDateTime::currentDateTimeUtc();
        emit source->positionUpdated(QGeoPositionInfo(stalePoint, now.addDays(-29)));
        QCOMPARE(location.fix(), source->cached);
        QCOMPARE(recorder.pointCount(), 1);
        storedTime = recorder.recordedPositions().first().timestamp();
        QVERIFY(storedTime >= before && storedTime <= QDateTime::currentDateTimeUtc());
    }
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, stalePath);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QCOMPARE(recorder.pointCount(), 1);
        QCOMPARE(recorder.recordedPositions().first().timestamp(), storedTime);
        QCOMPARE(recorder.recordedPositions().first().coordinate(), stalePoint);
    }
}

void TrackRecordingFilterTest::normalizesFutureRecorderInput()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto now = QDateTime::currentDateTimeUtc();
    // Exercise the recorder's future fallback independently of the location guard.
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("future.sqlite")));
        recorder.start();
        QGeoPositionInfo fix(QGeoCoordinate(56.92607, 24.159547), now.addDays(29));
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 2.5);
        emit location.recordingFix(fix);
        QCOMPARE(recorder.pointCount(), 1);
        const auto timestamp = recorder.recordedPositions().first().timestamp();
        QVERIFY(timestamp >= now && timestamp <= QDateTime::currentDateTimeUtc());
    }
}

void TrackRecordingFilterTest::persistsNormalizedFixIntervals()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto databasePath = directory.filePath(QStringLiteral("recording.sqlite"));
    const auto now = QDateTime::currentDateTimeUtc();
    QDateTime normalized;
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, databasePath);
        recorder.start();
        QVERIFY(recorder.error().isEmpty());
        const auto emitFix = [&location](const QDateTime &time) {
            QGeoPositionInfo fix(QGeoCoordinate(56.92607, 24.159547), time);
            fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
            fix.setAttribute(QGeoPositionInfo::GroundSpeed, 2.5);
            emit location.recordingFix(fix);
        };
        // This bypasses MapLocation ordering to isolate the recorder.
        emitFix(now.addDays(-29));
        QCOMPARE(recorder.pointCount(), 1);
        normalized = recorder.recordedPositions().first().timestamp();
        QVERIFY(normalized >= now && normalized <= QDateTime::currentDateTimeUtc());
        emitFix(normalized.addSecs(10));
        QCOMPARE(recorder.pointCount(), 2);
        QCOMPARE(recorder.duration(), 10.0);
    }
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, databasePath);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QCOMPARE(recorder.pointCount(), 2);
        QCOMPARE(recorder.recordedPositions().first().timestamp(), normalized);
        QCOMPARE(recorder.recordedPositions().last().timestamp(), normalized.addSecs(10));
    }
}

void TrackRecordingFilterTest::rollsBackRejectedNormalizedFix()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto now = QDateTime::currentDateTimeUtc();
    const auto failingPath = directory.filePath(QStringLiteral("failing-recording.sqlite"));
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, failingPath);
        recorder.start();
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("reject-normalized-fix"));
            db.setDatabaseName(failingPath);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_fix BEFORE INSERT ON fixes "
                                              "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
            QGeoPositionInfo fix(QGeoCoordinate(56.92607, 24.159547), now.addDays(-29));
            fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
            fix.setAttribute(QGeoPositionInfo::GroundSpeed, 2.5);
            emit location.recordingFix(fix);
            QCOMPARE(recorder.state(), TrackRecorder::Paused);
            QCOMPARE(recorder.pointCount(), 0);
            QVERIFY(!recorder.error().isEmpty());
            QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM fixes")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toInt(), 0);
            query.finish();
            QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_fix")));
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("reject-normalized-fix"));
    }
    {
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, failingPath);
        QCOMPARE(recorder.pointCount(), 0);
        QCOMPARE(recorder.state(), TrackRecorder::Idle);
    }
}

void MapViewTest::preservesRecordingBoundaryDuringSimulatedSleep()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QPointF first(24.159547, 56.92607);
    // A queued GPX simulation update during sleep must not consume the
    // persisted suspend boundary or add a point to the recording.
    {
        const auto sleepDb = directory.filePath(QStringLiteral("simulation-sleep.sqlite"));
        Tracks tracks(directory.filePath(QStringLiteral("simulation-sleep-tracks")));
        const auto epoch = QDateTime::currentDateTimeUtc().addSecs(-10);
        const auto fix = [&](int seconds) {
            return QGeoPositionInfo(QGeoCoordinate(first.y(), first.x()), epoch.addSecs(seconds));
        };
        {
            MapLocation location(new TestPositionSource);
            TrackRecorder recorder(tracks, location, sleepDb);
            QVERIFY(recorder.setOptions(0, 0, 0, 0));
            recorder.start();
            location.beginSimulation(MapLocation::SimulationSource::Gpx);
            location.setSimulatedFix(fix(1));
            QCOMPARE(recorder.pointCount(), 1);
            location.prepareForSleep(true);
            QVERIFY(recorder.segmentPending());
            location.setSimulatedFix(fix(2));
            QCOMPARE(recorder.pointCount(), 1);
            QVERIFY(recorder.segmentPending());
        }
        {
            MapLocation location(new TestPositionSource);
            TrackRecorder recorder(tracks, location, sleepDb);
            QCOMPARE(recorder.pointCount(), 1);
            QVERIFY(recorder.segmentPending());
            QVERIFY(recorder.setOptions(0, 0, 0, 0));
            recorder.start();
            location.beginSimulation(MapLocation::SimulationSource::Gpx);
            location.setSimulatedFix(fix(3));
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(!recorder.segmentPending());
            QCOMPARE(recorder.duration(), 0.0);
        }
        {
            MapLocation location(new TestPositionSource);
            TrackRecorder recorder(tracks, location, sleepDb);
            QCOMPARE(recorder.pointCount(), 2);
            QCOMPARE(recorder.duration(), 0.0);
        }
        {
            MapLocation location(new TestPositionSource);
            TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("simulation-wake.sqlite")));
            QVERIFY(recorder.setOptions(0, 0, 0, 0));
            recorder.start();
            location.beginSimulation(MapLocation::SimulationSource::Gpx);
            location.setSimulatedFix(fix(1));
            location.prepareForSleep(true);
            location.setSimulatedFix(fix(2));
            QCOMPARE(recorder.pointCount(), 1);
            QVERIFY(recorder.segmentPending());
            location.prepareForSleep(false);
            location.setSimulatedFix(fix(3));
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(!recorder.segmentPending());
            QCOMPARE(recorder.duration(), 0.0);
        }
    }
}
