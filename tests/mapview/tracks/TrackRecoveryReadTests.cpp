#include <OsmAndCore/QtExtensions.h>

#include "TrackRecoveryTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "location/MapLocation.h"
#include "tracks/recording/TrackRecorder.h"
#include "tracks/Tracks.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>

using namespace MapViewTestSupport;

void TrackRecoveryTest::rejectsPartialDraftRecovery()
{
    // Fail sqlite3_step on the second row, after a valid prefix has been read.
    for (const auto &table : {QStringLiteral("fixes"), QStringLiteral("waypoints")}) {
        QTemporaryDir storage;
        QVERIFY(storage.isValid());
        const auto path = storage.filePath(QStringLiteral("recording.sqlite"));
        Tracks tracks(storage.filePath(QStringLiteral("tracks")));
        MapLocation location(new TestPositionSource);
        {
            TrackRecorder empty(tracks, location, path);
            QVERIFY(empty.error().isEmpty());
        }
        const auto connection = QStringLiteral("partial-draft-") + table;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("INSERT INTO fixes(time,segment,latitude,longitude,name,stem) VALUES"
                                              "(1000,0,56,24,'Trip','trip'),(2000,0,57,25,'Trip','trip')")));
            QVERIFY(query.exec(QStringLiteral("INSERT INTO waypoints(id,time,latitude,longitude,track_name,stem) VALUES"
                                              "(1,1000,56,24,'Trip','trip'),(2,2000,57,25,'Trip','trip')")));
            QVERIFY(query.exec(QStringLiteral("ALTER TABLE %1 RENAME TO stored").arg(table)));
            const auto key = table == QStringLiteral("fixes") ? QStringLiteral("time") : QStringLiteral("id");
            QVERIFY(query.exec(QStringLiteral("CREATE VIEW %1 AS SELECT CASE WHEN latitude = 57 THEN"
                                              " abs(-9223372036854775808) ELSE latitude END AS latitude, stored.* FROM stored")
                                   .arg(table)));
            QVERIFY(query.exec(QStringLiteral("SELECT latitude FROM %1 ORDER BY %2").arg(table, key)));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toDouble(), 56.0);
            QVERIFY(!query.next());
            QVERIFY(query.lastError().isValid());
            query.finish();
            {
                TrackRecorder partial(tracks, location, path);
                const auto error = partial.error();
                QVERIFY(!error.isEmpty());
                QCOMPARE(partial.pointCount(), 0);
                QVERIFY(partial.waypoints().isEmpty());
                QVERIFY(!partial.canSave());
                QVERIFY(!partial.finish());
                QVERIFY(!partial.saveAndContinue());
                partial.discard();
                partial.start();
                QVERIFY(partial.setAutoSplit(!partial.autoSplit()));
                QCOMPARE(partial.state(), TrackRecorder::Idle);
                QCOMPARE(partial.error(), error);
            }
            QVERIFY(query.exec(QStringLiteral("DROP VIEW %1").arg(table)));
            QVERIFY(query.exec(QStringLiteral("ALTER TABLE stored RENAME TO %1").arg(table)));
        }
        QSqlDatabase::removeDatabase(connection);
        TrackRecorder restored(tracks, location, path);
        QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
        QCOMPARE(restored.pointCount(), 2);
        QCOMPARE(restored.waypoints().size(), 2);
        QVERIFY(restored.canSave());
    }
}

void TrackRecoveryTest::retriesRecoveryAfterSaveReadFailure()
{
    // Fail the final step after all expected fixes, or after one explicit break.
    // Neither partial read may publish a GPX or consume the draft.
    for (const auto &table : {QStringLiteral("fixes"), QStringLiteral("explicit_breaks")}) {
        QTemporaryDir storage;
        QVERIFY(storage.isValid());
        const auto path = storage.filePath(QStringLiteral("recording.sqlite"));
        Tracks tracks(storage.filePath(QStringLiteral("tracks")));
        MapLocation location(new TestPositionSource);
        {
            TrackRecorder empty(tracks, location, path);
            QVERIFY(empty.error().isEmpty());
        }
        const auto connection = QStringLiteral("save-boundaries-") + table;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("INSERT INTO fixes(time,segment,latitude,longitude,name,stem) VALUES"
                                              "(1000,0,56,24,'Trip','trip'),(2000,0,57,25,'Trip','trip')")));
            QVERIFY(query.exec(QStringLiteral("INSERT INTO explicit_breaks VALUES (1000,1500),(2000,2500)")));
            if (table == QStringLiteral("fixes")) {
                QVERIFY(query.exec(QStringLiteral("ALTER TABLE segment_break RENAME TO saved_segment")));
                QVERIFY(query.exec(QStringLiteral("CREATE VIEW segment_break AS SELECT 1 AS id,"
                                                  " abs(-9223372036854775808) AS time")));
                {
                    TrackRecorder failed(tracks, location, path);
                    QVERIFY(!failed.error().isEmpty());
                    QCOMPARE(failed.pointCount(), 0);
                    QVERIFY(!failed.canSave());
                }
                QVERIFY(query.exec(QStringLiteral("DROP VIEW segment_break")));
                QVERIFY(query.exec(QStringLiteral("ALTER TABLE saved_segment RENAME TO segment_break")));
            }
            TrackRecorder recorder(tracks, location, path);
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(query.exec(QStringLiteral("ALTER TABLE %1 RENAME TO stored").arg(table)));
            const bool fixes = table == QStringLiteral("fixes");
            if (fixes) {
                QVERIFY(query.exec(QStringLiteral("INSERT INTO stored(time,segment,latitude,longitude,name,stem) "
                                                  "VALUES(3000,0,58,26,'Fault','fault')")));
                QVERIFY(query.exec(QStringLiteral("CREATE VIEW fixes AS SELECT * FROM stored "
                    "WHERE CASE WHEN time = 3000 THEN abs(-9223372036854775808) ELSE 1 END")));
            } else {
                QVERIFY(query.exec(QStringLiteral("CREATE INDEX by_marker ON stored(marker_time)")));
                QVERIFY(query.exec(QStringLiteral("CREATE VIEW explicit_breaks AS SELECT * FROM stored INDEXED BY by_marker "
                    "WHERE CASE WHEN after_fix = 2000 THEN abs(-9223372036854775808) ELSE 1 END")));
            }
            QVERIFY(query.exec(fixes ? QStringLiteral("SELECT time, segment, boundary_known FROM fixes ORDER BY time")
                                     : QStringLiteral("SELECT marker_time FROM explicit_breaks ORDER BY marker_time")));
            QVERIFY(query.next());
            if (fixes)
                QVERIFY(query.next());
            QVERIFY(!query.next());
            QVERIFY(query.lastError().isValid());
            query.finish();
            QVERIFY(!recorder.finish());
            QVERIFY(!recorder.error().isEmpty());
            QCOMPARE(tracks.rowCount(), 0);
            QVERIFY(QDir(storage.filePath(QStringLiteral("tracks"))).entryList({QStringLiteral("*.gpx")}, QDir::Files).isEmpty());
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(recorder.canSave());
            QVERIFY(query.exec(QStringLiteral("DROP VIEW %1").arg(table)));
            if (fixes)
                QVERIFY(query.exec(QStringLiteral("DELETE FROM stored WHERE time = 3000")));
            QVERIFY(query.exec(QStringLiteral("ALTER TABLE stored RENAME TO %1").arg(table)));
            QVERIFY(query.exec(QStringLiteral("SELECT (SELECT count(*) FROM fixes), (SELECT count(*) FROM explicit_breaks)")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toInt(), 2);
            QCOMPARE(query.value(1).toInt(), 2);
            query.finish();
            QVERIFY2(recorder.finish(), qPrintable(recorder.error()));
            QCOMPARE(tracks.rowCount(), 1);
            QCOMPARE(recorder.pointCount(), 0);
        }
        QSqlDatabase::removeDatabase(connection);
    }
}

static void seedLegacyBoundaries(const QString &identityDb, qint64 firstTime, qint64 lastTime)
{
    const auto cleanup = qScopeGuard([] {
        QSqlDatabase::removeDatabase(QStringLiteral("identity-seed"));
    });
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("identity-seed"));
        db.setDatabaseName(identityDb);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE fixes (time INTEGER PRIMARY KEY, segment INTEGER NOT NULL,"
            " latitude REAL NOT NULL, longitude REAL NOT NULL, elevation REAL, accuracy REAL, speed REAL,"
            " name TEXT NOT NULL, stem TEXT NOT NULL)")));
        query.prepare(QStringLiteral("INSERT INTO fixes(time,segment,latitude,longitude,name,stem) "
                                     "VALUES (?,0,56,24,'Trip','trip'),(?,1,57,25,'Trip','trip')"));
        query.addBindValue(firstTime);
        query.addBindValue(lastTime);
        QVERIFY(query.exec());
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE explicit_breaks (after_fix INTEGER PRIMARY KEY, marker_time INTEGER NOT NULL)")));
        query.prepare(QStringLiteral("INSERT INTO explicit_breaks VALUES (?,?)"));
        query.addBindValue(firstTime);
        query.addBindValue(firstTime + 500);
        QVERIFY(query.exec());
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE segment_break (id INTEGER PRIMARY KEY CHECK (id = 1), time INTEGER NOT NULL)")));
        query.prepare(QStringLiteral("INSERT INTO segment_break VALUES (1,?)"));
        query.addBindValue(lastTime);
        QVERIFY(query.exec());
    }
}

void TrackRecoveryTest::preservesLegacyBoundaryIdentityOnRecovery()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // Both old and newly written boundaries refer to the timestamp identity,
    // including across an additive schema upgrade and repeated reopen.
    {
        const auto identityDb = directory.filePath(QStringLiteral("legacy-identity.sqlite"));
        const auto epoch = QDateTime::currentDateTimeUtc().addSecs(-20);
        const auto firstTime = epoch.toMSecsSinceEpoch();
        const auto lastTime = epoch.addSecs(1).toMSecsSinceEpoch();
        seedLegacyBoundaries(identityDb, firstTime, lastTime);
        if (QTest::currentTestFailed())
            return;
        Tracks identityTracks(directory.filePath(QStringLiteral("identity-tracks")));
        {
            auto *source = new TestPositionSource;
            source->epoch = epoch;
            MapLocation location(source);
            TrackRecorder recorder(identityTracks, location, identityDb);
            QVERIFY2(recorder.error().isEmpty(), qPrintable(recorder.error()));
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(recorder.segmentPending());
            QVERIFY(recorder.setOptions(0, 0, 0, 0));
            recorder.start();
            source->report(QPointF(26, 58), 2);
            QCOMPARE(recorder.pointCount(), 3);
            QVERIFY(!recorder.segmentPending());
            QVERIFY(recorder.startNewSegment());
        }
        for (int pass = 0; pass < 2; ++pass) {
            MapLocation location(new TestPositionSource);
            TrackRecorder recorder(identityTracks, location, identityDb);
            QVERIFY2(recorder.error().isEmpty(), qPrintable(recorder.error()));
            QCOMPARE(recorder.pointCount(), 3);
            QVERIFY(recorder.segmentPending());
            const auto positions = recorder.recordedPositions();
            QCOMPARE(positions.at(0).timestamp().toMSecsSinceEpoch(), firstTime);
            QCOMPARE(positions.at(1).timestamp().toMSecsSinceEpoch(), lastTime);
            QCOMPARE(positions.at(2).timestamp().toMSecsSinceEpoch(), epoch.addSecs(2).toMSecsSinceEpoch());
        }
        {
            const auto cleanup = qScopeGuard([] {
                QSqlDatabase::removeDatabase(QStringLiteral("identity-check"));
            });
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("identity-check"));
            db.setDatabaseName(identityDb);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("SELECT after_fix FROM explicit_breaks ORDER BY after_fix")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), firstTime);
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), epoch.addSecs(2).toMSecsSinceEpoch());
            QVERIFY(!query.next());
            QVERIFY(query.exec(QStringLiteral("SELECT time FROM segment_break")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), epoch.addSecs(2).toMSecsSinceEpoch());
        }
    }
}

static void populateLegacyTrip(const QString &legacyDb)
{
    {
        const auto cleanup = qScopeGuard([] {
            QSqlDatabase::removeDatabase(QStringLiteral("legacy-populated"));
        });
        auto legacy = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("legacy-populated"));
        legacy.setDatabaseName(legacyDb);
        QVERIFY(legacy.open());
        QSqlQuery query(legacy);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE fixes (time INTEGER PRIMARY KEY, segment INTEGER NOT NULL,"
            " latitude REAL NOT NULL, longitude REAL NOT NULL, elevation REAL, accuracy REAL, speed REAL,"
            " name TEXT NOT NULL, stem TEXT NOT NULL)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO fixes VALUES"
            " (1000,0,56.9,24.1,10,5,2,'Old trip','old-trip'),"
            " (2000,1,57.0,24.2,NULL,NULL,NULL,'Old trip','old-trip')")));
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE waypoints (id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " time INTEGER NOT NULL, latitude REAL NOT NULL, longitude REAL NOT NULL,"
            " name TEXT, category TEXT, description TEXT, track_name TEXT NOT NULL, stem TEXT NOT NULL)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO waypoints VALUES"
            " (7,1500,56.95,24.15,'Old point','Category','Description','Old trip','old-trip')")));
    }
}

static void checkMigratedTrip(const QString &legacyDb)
{
    {
        const auto cleanup = qScopeGuard([] {
            QSqlDatabase::removeDatabase(QStringLiteral("legacy-populated-check"));
        });
        auto legacy = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("legacy-populated-check"));
        legacy.setDatabaseName(legacyDb);
        QVERIFY(legacy.open());
        QSqlQuery query(legacy);
        QVERIFY(query.exec(QStringLiteral("SELECT time,segment,name,stem,heart_rate,boundary_known,"
            "sensor_speed,sensor_cadence,sensor_distance FROM fixes ORDER BY time")));
        for (int row = 0; row < 2; ++row) {
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), qint64((row + 1) * 1000));
            QCOMPARE(query.value(1).toInt(), row);
            QCOMPARE(query.value(2).toString(), QStringLiteral("Old trip"));
            QCOMPARE(query.value(3).toString(), QStringLiteral("old-trip"));
            QVERIFY(query.isNull(4));
            QCOMPARE(query.value(5).toInt(), 0);
            QVERIFY(query.isNull(6));
            QVERIFY(query.isNull(7));
            QVERIFY(query.isNull(8));
        }
        QVERIFY(!query.next());
        QVERIFY(query.exec(QStringLiteral("SELECT id,name,category,description,track_name,stem,"
            "color,icon,background,address FROM waypoints")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toInt(), 7);
        QCOMPARE(query.value(1).toString(), QStringLiteral("Old point"));
        QCOMPARE(query.value(2).toString(), QStringLiteral("Category"));
        QCOMPARE(query.value(3).toString(), QStringLiteral("Description"));
        QCOMPARE(query.value(4).toString(), QStringLiteral("Old trip"));
        QCOMPARE(query.value(5).toString(), QStringLiteral("old-trip"));
        for (int column = 6; column < 10; ++column)
            QVERIFY(query.isNull(column));
        QVERIFY(!query.next());
    }
}

void TrackRecoveryTest::recoversPopulatedLegacyTrack()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // Populate the old schema before any additive columns or marker tables exist.
    const auto legacyDb = directory.filePath(QStringLiteral("legacy-populated.sqlite"));
    populateLegacyTrip(legacyDb);
    if (QTest::currentTestFailed())
        return;
    for (int pass = 0; pass < 2; ++pass) {
        Tracks legacyTracks(directory.filePath(QStringLiteral("legacy-populated-tracks")));
        MapLocation legacyLocation(new TestPositionSource);
        TrackRecorder legacy(legacyTracks, legacyLocation, legacyDb);
        QVERIFY2(legacy.error().isEmpty(), qPrintable(legacy.error()));
        QCOMPARE(legacy.state(), TrackRecorder::Paused);
        QCOMPARE(legacy.pointCount(), 2);
        QVERIFY(!legacy.segmentPending());
        const auto positions = legacy.recordedPositions();
        QCOMPARE(positions.size(), 2);
        QCOMPARE(positions.at(0).timestamp().toMSecsSinceEpoch(), qint64(1000));
        QCOMPARE(positions.at(0).coordinate().latitude(), 56.9);
        QCOMPARE(positions.at(0).coordinate().altitude(), 10.0);
        QCOMPARE(positions.at(0).attribute(QGeoPositionInfo::GroundSpeed), 2.0);
        QCOMPARE(positions.at(1).timestamp().toMSecsSinceEpoch(), qint64(2000));
        QVERIFY(!positions.at(1).hasAttribute(QGeoPositionInfo::GroundSpeed));
        QCOMPARE(legacy.waypoints().size(), 1);
        const auto waypoint = legacy.waypoints().first().toMap();
        QCOMPARE(waypoint.value(QStringLiteral("id")).toLongLong(), qint64(7));
        QCOMPARE(waypoint.value(QStringLiteral("location")).toPointF(), QPointF(24.15, 56.95));
        QCOMPARE(waypoint.value(QStringLiteral("name")).toString(), QStringLiteral("Old point"));
        QCOMPARE(waypoint.value(QStringLiteral("category")).toString(), QStringLiteral("Category"));
        QCOMPARE(waypoint.value(QStringLiteral("description")).toString(), QStringLiteral("Description"));
    }
    checkMigratedTrip(legacyDb);
}
