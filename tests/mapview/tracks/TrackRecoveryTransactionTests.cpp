#include <OsmAndCore/QtExtensions.h>

#include "TrackRecoveryTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "location/MapLocation.h"
#include "tracks/recording/TrackRecorder.h"
#include "tracks/Tracks.h"

#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>

using namespace MapViewTestSupport;

namespace {
const QPointF recoveryStart(24.159547, 56.92607);
const QPointF recoveryEnd(24.1612, 56.92632);
}

void TrackRecoveryTest::rollsBackFailedRecoveryBoundary()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    {
        // Resume must not leave the first boundary write behind if the second fails.
        const auto boundaryDb = directory.filePath(QStringLiteral("boundary-retry.sqlite"));
        Tracks boundaryTracks(directory.filePath(QStringLiteral("boundary-retry-tracks")));
        QDateTime epoch;
        {
            auto *source = new TestPositionSource;
            epoch = source->epoch;
            MapLocation boundaryLocation(source);
            TrackRecorder boundary(boundaryTracks, boundaryLocation, boundaryDb);
            QVERIFY(boundary.setOptions(0, 0, 0, 0));
            boundary.start();
            source->report(recoveryStart, 1);
            source->report(recoveryEnd, 2);
            QCOMPARE(boundary.pointCount(), 2);
            boundary.pause();
            {
                auto connection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("boundary-inject"));
                connection.setDatabaseName(boundaryDb);
                QVERIFY(connection.open());
                QSqlQuery query(connection);
                QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_boundary BEFORE INSERT ON segment_break "
                                                 "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
            }
            QSqlDatabase::removeDatabase(QStringLiteral("boundary-inject"));
            boundary.start();
            QCOMPARE(boundary.state(), TrackRecorder::Paused);
            QVERIFY(!boundary.segmentPending());
            QVERIFY(!boundary.error().isEmpty());
            QCOMPARE(boundary.pointCount(), 2);
            {
                auto connection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("boundary-check"));
                connection.setDatabaseName(boundaryDb);
                QVERIFY(connection.open());
                QSqlQuery query(connection);
                QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM explicit_breaks")));
                QVERIFY(query.next());
                QCOMPARE(query.value(0).toInt(), 0);
                QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM segment_break")));
                QVERIFY(query.next());
                QCOMPARE(query.value(0).toInt(), 0);
                QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_boundary")));
            }
            QSqlDatabase::removeDatabase(QStringLiteral("boundary-check"));
            boundary.start();
            QCOMPARE(boundary.state(), TrackRecorder::Recording);
            QVERIFY(boundary.segmentPending());
            QVERIFY(boundary.error().isEmpty());
        }
        {
            auto *source = new TestPositionSource;
            source->epoch = epoch;
            MapLocation boundaryLocation(source);
            TrackRecorder boundary(boundaryTracks, boundaryLocation, boundaryDb);
            QCOMPARE(boundary.state(), TrackRecorder::Paused);
            QCOMPARE(boundary.pointCount(), 2);
            QVERIFY(boundary.segmentPending());
            QVERIFY(boundary.setOptions(0, 0, 0, 0));
            boundary.start();
            source->report(recoveryStart, 3);
            source->report(recoveryEnd, 4);
            QVERIFY(!boundary.segmentPending());
            QCOMPARE(boundary.pointCount(), 4);
            QCOMPARE(boundary.visibleSegments().size(), 2);
        }
    }
}

void TrackRecoveryTest::retriesDatedTrackPublication()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // A failed later date must leave the entire draft available for retry,
    // without creating a second copy of the already published first date.
    const auto datedPath = directory.filePath(QStringLiteral("dated-tracks"));
    const auto datedDb = directory.filePath(QStringLiteral("dated.sqlite"));
    Tracks datedTracks(datedPath);
    const auto now = QDateTime::currentDateTime();
    const auto firstDate = now.date().addDays(-1);
    const auto secondDate = now.date();
    const QDateTime firstTime(firstDate, QTime(12, 0), QTimeZone::LocalTime);
    QVERIFY(firstDate != secondDate);
    QString stem;
    {
        MapLocation datedLocation(new TestPositionSource);
        TrackRecorder dated(datedTracks, datedLocation, datedDb);
        QVERIFY(dated.setOptions(0, 0, 0, 0));
        dated.start();
        // Historical GPX playback is recordable without treating old device
        // positions as fresh. Keep the first two points one second apart.
        datedLocation.beginSimulation(MapLocation::SimulationSource::Gpx);
        datedLocation.setSimulatedFix(QGeoPositionInfo(QGeoCoordinate(recoveryStart.y(), recoveryStart.x()), firstTime));
        datedLocation.setSimulatedFix(QGeoPositionInfo(QGeoCoordinate(recoveryEnd.y(), recoveryEnd.x()), firstTime.addSecs(1)));
        datedLocation.setSimulatedFix(QGeoPositionInfo(QGeoCoordinate(recoveryStart.y(), recoveryStart.x()), now));
        QCOMPARE(dated.pointCount(), 3);
        {
            auto inspection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("dated-inspection"));
            inspection.setDatabaseName(datedDb);
            QVERIFY(inspection.open());
            QSqlQuery query(inspection);
            QVERIFY(query.exec(QStringLiteral("SELECT stem FROM fixes LIMIT 1")));
            QVERIFY(query.next());
            stem = query.value(0).toString();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("dated-inspection"));
        const auto blockedName = stem + QLatin1Char('_') + secondDate.toString(Qt::ISODate) + QStringLiteral(".gpx");
        QVERIFY(QDir().mkpath(QDir(datedPath).filePath(blockedName)));
        QVERIFY(!dated.finish());
        QCOMPARE(dated.pointCount(), 3);
        QCOMPARE(QDir(datedPath).entryList({QStringLiteral("*.gpx")}, QDir::Files).size(), 1);
    }
    const auto blockedName = stem + QLatin1Char('_') + secondDate.toString(Qt::ISODate) + QStringLiteral(".gpx");
    QVERIFY(QDir().rmdir(QDir(datedPath).filePath(blockedName)));
    {
        MapLocation recoveredLocation(new TestPositionSource);
        TrackRecorder recovered(datedTracks, recoveredLocation, datedDb);
        QCOMPARE(recovered.state(), TrackRecorder::Paused);
        QCOMPARE(recovered.pointCount(), 3);
        QVERIFY2(recovered.finish(), qPrintable(recovered.error()));
    }
    const auto datedFiles = QDir(datedPath).entryList({QStringLiteral("*.gpx")}, QDir::Files);
    QCOMPARE(datedFiles.size(), 2);
    const auto dayOne = OsmAnd::GpxDocument::loadFrom(QDir(datedPath).filePath(
        stem + QLatin1Char('_') + firstDate.toString(Qt::ISODate) + QStringLiteral(".gpx")));
    const auto dayTwo = OsmAnd::GpxDocument::loadFrom(QDir(datedPath).filePath(
        stem + QLatin1Char('_') + secondDate.toString(Qt::ISODate) + QStringLiteral(".gpx")));
    QVERIFY(dayOne && dayTwo);
    QCOMPARE(dayOne->tracks.first()->segments.first()->points.size(), 2);
    QCOMPARE(dayTwo->tracks.first()->segments.first()->points.size(), 1);

}

void TrackRecoveryTest::preservesPauseDuringDatedPublication()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(path);
    MapLocation location(new TestPositionSource);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("draft.sqlite")));
    QVERIFY(recorder.setOptions(0, 0, 0, 0));
    recorder.start();
    location.beginSimulation(MapLocation::SimulationSource::Gpx);
    const auto now = QDateTime::currentDateTime();
    const QDateTime earlier(now.date().addDays(-1), QTime(12, 0), QTimeZone::LocalTime);
    location.setSimulatedFix(QGeoPositionInfo(QGeoCoordinate(56.9, 24.1), earlier));
    location.setSimulatedFix(QGeoPositionInfo(QGeoCoordinate(56.95, 24.15), earlier.addSecs(1)));
    location.setSimulatedFix(QGeoPositionInfo(QGeoCoordinate(57.0, 24.2), now));
    QCOMPARE(recorder.pointCount(), 3);
    int publications = 0;
    connect(&tracks, &QAbstractItemModel::rowsInserted, &recorder, [&] {
        ++publications;
        if (publications == 1)
            recorder.pause();
    });
    QVERIFY2(recorder.saveAndContinue(), qPrintable(recorder.error()));
    QCOMPARE(publications, 2);
    QCOMPARE(recorder.state(), TrackRecorder::Paused);
    QCOMPARE(recorder.pointCount(), 0);
    QCOMPARE(QDir(path).entryList({QStringLiteral("*.gpx")}, QDir::Files).size(), 2);
}

void TrackRecoveryTest::rollsBackDraftClearAfterPublication()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // Publishing can succeed before clearing the SQLite draft fails. Roll back
    // all deletes and retry the same publication after restarting the recorder.
    const auto retryPath = directory.filePath(QStringLiteral("clear-retry-tracks"));
    const auto retryDb = directory.filePath(QStringLiteral("clear-retry.sqlite"));
    QStringList published;
    {
        Tracks retryTracks(retryPath);
        auto *source = new TestPositionSource;
        MapLocation retryLocation(source);
        TrackRecorder retry(retryTracks, retryLocation, retryDb);
        retry.start();
        source->report(recoveryStart, 1);
        QVERIFY(retry.startNewSegment());
        QVERIFY(retry.segmentPending());
        QVERIFY(retry.addWaypoint(recoveryEnd, QStringLiteral("Saved waypoint"), {}, {}));
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("clear-retry-trigger"));
            db.setDatabaseName(retryDb);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_waypoint_delete BEFORE DELETE ON waypoints "
                                              "BEGIN SELECT RAISE(ABORT, 'blocked'); END")));
        }
        QSqlDatabase::removeDatabase(QStringLiteral("clear-retry-trigger"));
        QVERIFY(!retry.finish());
        QVERIFY(!retry.error().isEmpty());
        QCOMPARE(retry.pointCount(), 1);
        QVERIFY(retry.segmentPending());
        QCOMPARE(retry.waypoints().size(), 1);
        published = QDir(retryPath).entryList({QStringLiteral("*.gpx")}, QDir::Files);
        QCOMPARE(published.size(), 1);
    }
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("clear-retry-unblock"));
        db.setDatabaseName(retryDb);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM fixes")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM waypoints")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QVERIFY(query.exec(QStringLiteral("SELECT COUNT(*) FROM explicit_breaks")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_waypoint_delete")));
        // Fail earlier on retry, after deleting fixes but before clearing the pending boundary.
        QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_segment_delete BEFORE DELETE ON segment_break "
                                          "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("clear-retry-unblock"));
    {
        Tracks retryTracks(retryPath);
        MapLocation retryLocation(new TestPositionSource);
        TrackRecorder retry(retryTracks, retryLocation, retryDb);
        QCOMPARE(retry.state(), TrackRecorder::Paused);
        QCOMPARE(retry.pointCount(), 1);
        QVERIFY(retry.segmentPending());
        QCOMPARE(retry.waypoints().size(), 1);
        QVERIFY(!retry.finish());
        QCOMPARE(retry.state(), TrackRecorder::Paused);
        QVERIFY(!retry.error().isEmpty());
        QCOMPARE(QDir(retryPath).entryList({QStringLiteral("*.gpx")}, QDir::Files), published);
    }
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("clear-retry-segment"));
        db.setDatabaseName(retryDb);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("SELECT (SELECT COUNT(*) FROM fixes), (SELECT COUNT(*) FROM segment_break)")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 1);
        QCOMPARE(query.value(1).toInt(), 1);
        QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_segment_delete")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("clear-retry-segment"));
    {
        Tracks retryTracks(retryPath);
        MapLocation retryLocation(new TestPositionSource);
        TrackRecorder retry(retryTracks, retryLocation, retryDb);
        QCOMPARE(retry.pointCount(), 1);
        QVERIFY(retry.segmentPending());
        QVERIFY2(retry.finish(), qPrintable(retry.error()));
        QCOMPARE(QDir(retryPath).entryList({QStringLiteral("*.gpx")}, QDir::Files), published);
        QCOMPARE(retryTracks.rowCount(), 1);
        const auto saved = OsmAnd::GpxDocument::loadFrom(QDir(retryPath).filePath(published.first()));
        QVERIFY(saved);
        QCOMPARE(saved->tracks.first()->segments.first()->points.size(), 1);
        QCOMPARE(saved->points.size(), 1);
        QCOMPARE(saved->points.first()->name, QStringLiteral("Saved waypoint"));
    }
    {
        Tracks retryTracks(retryPath);
        MapLocation retryLocation(new TestPositionSource);
        TrackRecorder retry(retryTracks, retryLocation, retryDb);
        QCOMPARE(retry.state(), TrackRecorder::Idle);
        QCOMPARE(retry.pointCount(), 0);
        QVERIFY(!retry.segmentPending());
        QVERIFY(retry.waypoints().isEmpty());
    }
}
