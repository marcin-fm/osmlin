#include <OsmAndCore/QtExtensions.h>

#include "TrackRecordingFilterTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "location/MapLocation.h"
#include "settings/ApplicationProfiles.h"
#include "tracks/recording/TrackRecorder.h"
#include "tracks/Tracks.h"

#include <QDir>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>

#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

void TrackRecordingFilterTest::filtersRecordingFixes()
{
    // A failed first fix must leave the persisted boundary available for retry,
    // and a successful retry must remain a separate segment after restart.
    for (const bool restartBeforeRetry : {false, true}) {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        Tracks tracks(directory.filePath(QStringLiteral("tracks")));
        const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
        QDateTime epoch;
        const QPointF point(24.159547, 56.92607);
        const QPointF distant(24.1612, 56.92732);
        const auto retry = [&](TrackRecorder &recorder, TestPositionSource *source) {
            recorder.start();
            source->report(point, 9);
            QCOMPARE(recorder.pointCount(), 3);
            QVERIFY(!recorder.segmentPending());
            source->report(distant, 15);
            QCOMPARE(recorder.pointCount(), 4);
        };
        {
            auto *source = new TestPositionSource;
            epoch = source->epoch;
            MapLocation location(source);
            TrackRecorder recorder(tracks, location, database);
            QVERIFY(recorder.setOptions(5, 50, 20, 7));
            recorder.start();
            source->report(distant, 1);
            source->report(point, 7);
            QVERIFY(recorder.startNewSegment());
        }
        {
            auto *source = new TestPositionSource;
            source->epoch = epoch;
            MapLocation location(source);
            TrackRecorder recorder(tracks, location, database);
            QVERIFY(recorder.setOptions(5, 50, 20, 7));
            QVERIFY(recorder.segmentPending());
            recorder.start();
            {
                auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("segment-fix-failure"));
                db.setDatabaseName(database);
                QVERIFY(db.open());
                QSqlQuery query(db);
                QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_segment_fix BEFORE INSERT ON fixes "
                                                  "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
                source->report(point, 8);
                QCOMPARE(recorder.state(), TrackRecorder::Paused);
                QCOMPARE(recorder.pointCount(), 2);
                QVERIFY(recorder.segmentPending());
                QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_segment_fix")));
                db.close();
            }
            QSqlDatabase::removeDatabase(QStringLiteral("segment-fix-failure"));
            if (!restartBeforeRetry)
                retry(recorder, source);
        }
        if (restartBeforeRetry) {
            // Restart with the failed first fix still pending before retrying.
            auto *source = new TestPositionSource;
            source->epoch = epoch;
            MapLocation location(source);
            TrackRecorder recorder(tracks, location, database);
            QCOMPARE(recorder.state(), TrackRecorder::Paused);
            QCOMPARE(recorder.pointCount(), 2);
            QVERIFY(recorder.segmentPending());
            QVERIFY(recorder.setOptions(5, 50, 20, 7));
            retry(recorder, source);
        }
        {
            auto *source = new TestPositionSource;
            source->epoch = epoch;
            MapLocation location(source);
            TrackRecorder recorder(tracks, location, database);
            QCOMPARE(recorder.state(), TrackRecorder::Paused);
            QCOMPARE(recorder.pointCount(), 4);
            QVERIFY(!recorder.segmentPending());
            const auto segments = recorder.visibleSegments();
            QCOMPARE(segments.size(), 2);
            QCOMPARE(segments.first().points, (QList<QPointF>{distant, point}));
            QCOMPARE(segments.last().points, (QList<QPointF>{point, distant}));
        }
    }
}

void TrackRecordingFilterTest::manualRecordingBoundaryCanBeRetried()
{
    const QTemporaryDir segmentDirectory;
    QVERIFY(segmentDirectory.isValid());
    Tracks segmentTracks(segmentDirectory.filePath(QStringLiteral("tracks")));
    auto *segmentSource = new TestPositionSource;
    MapLocation segmentLocation(segmentSource);
    TrackRecorder segmentRecorder(segmentTracks, segmentLocation,
                                  segmentDirectory.filePath(QStringLiteral("draft.sqlite")));
    QVERIFY(segmentRecorder.setOptions(5, 50, 20, 7));
    segmentRecorder.start();
    const QPointF point(24.159547, 56.92607);
    const QPointF distantPoint(24.1612, 56.92732);
    segmentSource->report(distantPoint, -1);
    segmentSource->report(point, 5);
    QCOMPARE(segmentRecorder.pointCount(), 2);
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("manual-boundary-failure"));
        db.setDatabaseName(segmentDirectory.filePath(QStringLiteral("draft.sqlite")));
        QVERIFY(db.open());
        {
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("CREATE TRIGGER reject_manual_boundary BEFORE INSERT ON segment_break "
                                              "BEGIN SELECT RAISE(FAIL, 'blocked'); END")));
            QVERIFY(!segmentRecorder.startNewSegment());
            QCOMPARE(segmentRecorder.state(), TrackRecorder::Recording);
            QCOMPARE(segmentRecorder.pointCount(), 2);
            QVERIFY(!segmentRecorder.segmentPending());
            QVERIFY(!segmentRecorder.error().isEmpty());
            QVERIFY(query.exec(QStringLiteral("SELECT (SELECT COUNT(*) FROM explicit_breaks), "
                                              "(SELECT COUNT(*) FROM segment_break)")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toInt(), 0);
            QCOMPARE(query.value(1).toInt(), 0);
            QVERIFY(query.exec(QStringLiteral("DROP TRIGGER reject_manual_boundary")));
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("manual-boundary-failure"));
    QVERIFY(segmentRecorder.startNewSegment());
    QVERIFY(segmentRecorder.error().isEmpty());
    segmentSource->report(point, 5); // Duplicate timestamps remain invalid.
    segmentSource->report(point, 6, 21); // Accuracy filter still applies.
    segmentSource->report(point, 6, 20, -1, 1.0); // Speed filter still applies.
    QVERIFY(segmentRecorder.segmentPending());
    QCOMPARE(segmentRecorder.pointCount(), 2);
    segmentSource->report(point, 6); // Within both old interval and distance.
    QCOMPARE(segmentRecorder.pointCount(), 3);
    QVERIFY(!segmentRecorder.segmentPending());
    segmentSource->report(distantPoint, 7); // Still within the usual interval.
    segmentSource->report(point, 12); // Still within the usual distance.
    QCOMPARE(segmentRecorder.pointCount(), 3);
    segmentSource->report(distantPoint, 13);
    QCOMPARE(segmentRecorder.pointCount(), 4);
    const auto segments = segmentRecorder.visibleSegments();
    QCOMPARE(segments.size(), 2);
    QCOMPARE(segments.first().points, (QList<QPointF>{distantPoint, point}));
    QCOMPARE(segments.last().points, (QList<QPointF>{point, distantPoint}));
}

void TrackRecordingFilterTest::filtersRecordingSpeedAtConfiguredThreshold()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const QPointF first(24.159547, 56.92607);
    const QPointF second(24.1612, 56.92632);

    for (int kmh = 1; kmh <= 7; ++kmh) {
        QSettings boundarySettings(directory.filePath(QStringLiteral("speed-%1.ini").arg(kmh)),
                                   QSettings::IniFormat);
        auto *boundarySource = new TestPositionSource;
        boundarySource->epoch = QDateTime::currentDateTimeUtc().addSecs(-10);
        MapLocation boundaryLocation(boundarySource);
        TrackRecorder boundary(tracks, boundaryLocation,
                               directory.filePath(QStringLiteral("speed-%1.sqlite").arg(kmh)),
                               &boundarySettings);
        QVERIFY(boundary.setOptions(0, 0, 0, kmh));
        boundary.start();

        const float threshold = kmh / 3.6f;
        boundarySource->report(first, 1, 20, -1, std::nextafter(threshold, 0.0f));
        QCOMPARE(boundary.pointCount(), 0);
        boundarySource->report(first, 2, 20, -1, threshold);
        QCOMPARE(boundary.pointCount(), 1);
        boundarySource->report(second, 3, 20, -1,
                               std::nextafter(threshold, std::numeric_limits<float>::infinity()));
        QCOMPARE(boundary.pointCount(), 2);
    }
}

static void verifyRecordedBreak(const QString &database, const QDateTime &recordingEpoch)
{
    {
        auto inspection = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("recording-break-inspection"));
        inspection.setDatabaseName(database);
        QVERIFY(inspection.open());
        QSqlQuery query(inspection);
        QVERIFY(query.exec(QStringLiteral("SELECT after_fix, marker_time FROM explicit_breaks")));
        QVERIFY(query.next());
        QCOMPARE(query.value(0).toLongLong(), recordingEpoch.addSecs(12).toMSecsSinceEpoch());
        QVERIFY(query.value(1).toLongLong() > 0);
        QVERIFY(!query.next());
        inspection.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("recording-break-inspection"));
}

void TrackRecordingFilterTest::persistsRecordingFiltersAndMetrics()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("trip.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
    const QPointF first(24.159547, 56.92607);
    const QPointF second(24.1612, 56.92632);
    QDateTime recordingEpoch;
    {
        auto *source = new TestPositionSource;
        recordingEpoch = source->epoch;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, database, &settings, &profiles);
        QVERIFY(!recorder.setOptions(-1, 0, 0, 0));
        QVERIFY(!recorder.startNewSegment());
        profiles.setActive(QStringLiteral("bicycle"));
        QVERIFY(recorder.autoSplit());
        QVERIFY(recorder.setAutoSplit(false));
        QVERIFY(recorder.setOptions(5, 50, 20, 7));
        QVERIFY(!recorder.setActivity(QStringLiteral("nonexistent-activity")));
        QVERIFY(recorder.setActivity(QStringLiteral("hiking")));
        recorder.start();
        source->report(first, 1, -1); // No accuracy.
        source->report(first, 2, 20, -1, -1); // No speed.
        source->report(first, 3, 21);
        source->report(first, 4, 20, -1, 1.0);
        source->report(first, 4, 100, -1, 100.0); // Rejected accuracy must not affect the maximum.
        QCOMPARE(recorder.pointCount(), 0);
        source->report(first, 5);
        source->report(second, 10); // Exactly the interval.
        source->report(first, 11); // No movement.
        QCOMPARE(recorder.pointCount(), 1);
        source->report(second, 12, 20, -1, 8.0);
        QCOMPARE(recorder.pointCount(), 2);
        QCOMPARE(recorder.maximumSpeed(), 8.0);
        QCOMPARE(recorder.movingTime(), 7.0);
        QVERIFY(std::abs(recorder.tripAverageSpeed() - recorder.distance() / 7.0) < 0.001);
        QCOMPARE(recorder.duration(), 7.0);
        QVERIFY(recorder.startNewSegment());
        QVERIFY(!recorder.startNewSegment());
        profiles.setActive(QStringLiteral("default"));
        QVERIFY(recorder.autoSplit());
        QCOMPARE(recorder.minimumDistance(), 0);
        QCOMPARE(recorder.maximumAccuracy(), 50);
        QCOMPARE(recorder.minimumSpeed(), 0);
        QVERIFY(recorder.activity().isEmpty());
    }

    verifyRecordedBreak(database, recordingEpoch);
    if (QTest::currentTestFailed())
        return;
    profiles.setActive(QStringLiteral("bicycle"));
    auto *source = new TestPositionSource;
    source->epoch = recordingEpoch;
    MapLocation location(source);
    TrackRecorder recorder(tracks, location, database, &settings, &profiles);
    QCOMPARE(recorder.state(), TrackRecorder::Paused);
    QVERIFY(!recorder.autoSplit());
    QCOMPARE(recorder.minimumDistance(), 50);
    QCOMPARE(recorder.maximumAccuracy(), 20);
    QCOMPARE(recorder.minimumSpeed(), 7);
    QCOMPARE(recorder.activity(), QStringLiteral("hiking"));
    QVERIFY(recorder.segmentPending());
    QCOMPARE(recorder.duration(), 7.0);
    QCOMPARE(recorder.maximumSpeed(), 8.0);
    QCOMPARE(recorder.movingTime(), 7.0);
    QVERIFY(std::abs(recorder.tripAverageSpeed() - recorder.distance() / 7.0) < 0.001);
    const double distance = recorder.distance();
    recorder.start();
    source->report(second, 12); // Duplicate timestamp must not consume the boundary.
    QVERIFY(recorder.segmentPending());
    source->report(second, 13, 21); // The pending segment does not bypass the accuracy limit.
    QVERIFY(recorder.segmentPending());
    QCOMPARE(recorder.pointCount(), 2);
    source->report(second, 14, 20, -1, 1.0); // Nor does it bypass the minimum speed.
    QVERIFY(recorder.segmentPending());
    QCOMPARE(recorder.pointCount(), 2);
    source->report(first, 18);
    QVERIFY(!recorder.segmentPending());
    QCOMPARE(recorder.pointCount(), 3);
    QCOMPARE(recorder.distance(), distance);
    QCOMPARE(recorder.duration(), 7.0);
    QCOMPARE(recorder.movingTime(), 7.0);
    QVERIFY(std::abs(recorder.tripAverageSpeed() - distance / 13.0) < 0.001);
    QVERIFY(recorder.setOptions(0, 0, 0, -1));
    source->report(first, 19, -1, -1, 0.0);
    QCOMPARE(recorder.pointCount(), 3);
    source->report(first, 20, -1, -1, 0.01);
    QCOMPARE(recorder.pointCount(), 4);
    QCOMPARE(recorder.movingTime(), 7.0); // A stationary accepted fix is not moving.
    QCOMPARE(recorder.visibleSegments().size(), 2);
    QVERIFY(recorder.finish());
    QCOMPARE(recorder.maximumSpeed(), 0.0);
    QCOMPARE(recorder.tripAverageSpeed(), 0.0);
    QCOMPARE(recorder.movingTime(), 0.0);
    QCOMPARE(tracks.activity(0), QStringLiteral("hiking"));
}

void TrackRecordingFilterTest::exportsDelayedRecordingMarkersAfterRecovery()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const QPointF first(24.159547, 56.92607);
    const QPointF second(24.1612, 56.92632);
    // A wall-clock break after delayed provider timestamps remains after those
    // fixes in exported event order, even though the live view is segmented.
    const auto delayedDb = directory.filePath(QStringLiteral("delayed-marker.sqlite"));
    QDateTime delayedEpoch;
    {
        auto *delayedSource = new TestPositionSource;
        delayedEpoch = delayedSource->epoch;
        MapLocation delayedLocation(delayedSource);
        TrackRecorder delayed(tracks, delayedLocation, delayedDb);
        QVERIFY(delayed.setOptions(5, 50, 0, 0));
        delayed.start();
        delayedSource->report(first, 1);
        delayedSource->report(second, 7);
        QVERIFY(delayed.startNewSegment());
        delayedSource->report(second, 8);
        delayedSource->report(first, 15);
        QCOMPARE(delayed.pointCount(), 4);
        QCOMPARE(delayed.visibleSegments().size(), 2);
    }
    {
        auto *delayedSource = new TestPositionSource;
        delayedSource->epoch = delayedEpoch;
        MapLocation delayedLocation(delayedSource);
        TrackRecorder recovered(tracks, delayedLocation, delayedDb);
        QCOMPARE(recovered.state(), TrackRecorder::Paused);
        QCOMPARE(recovered.pointCount(), 4);
        QVERIFY(!recovered.segmentPending());
        QCOMPARE(recovered.visibleSegments().size(), 2);
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("delayed-marker-check"));
            db.setDatabaseName(delayedDb);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("SELECT after_fix, marker_time FROM explicit_breaks")));
            QVERIFY(query.next());
            QCOMPARE(query.value(0).toLongLong(), delayedEpoch.addSecs(7).toMSecsSinceEpoch());
            QVERIFY(query.value(1).toLongLong() > delayedEpoch.addSecs(15).toMSecsSinceEpoch());
            QVERIFY(!query.next());
        }
        QSqlDatabase::removeDatabase(QStringLiteral("delayed-marker-check"));
        const int before = tracks.count();
        QVERIFY2(recovered.finish(), qPrintable(recovered.error()));
        QCOMPARE(tracks.count(), before + 1);
        const auto saved = OsmAnd::GpxDocument::loadFrom(
            QDir(directory.filePath(QStringLiteral("tracks"))).filePath(tracks.fileName(before)));
        QVERIFY(saved);
        QCOMPARE(saved->tracks.size(), 1);
        QCOMPARE(saved->tracks.first()->segments.size(), 1);
        const auto points = saved->tracks.first()->segments.first()->points;
        QCOMPARE(points.size(), 4);
        QCOMPARE(points.last()->timestamp.toMSecsSinceEpoch(), delayedEpoch.addSecs(15).toMSecsSinceEpoch());
    }
}

void TrackRecordingFilterTest::derivesRecordingMovingTimeAcrossRecovery()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const QPointF first(24.159547, 56.92607);
    const QPointF second(24.1612, 56.92632);
    QSettings settings(directory.filePath(QStringLiteral("trip.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    // Android records an unavailable location speed as zero. Its analysis derives
    // speed only until the first positive recorded speed, including after recovery.
    const auto fallbackDatabase = directory.filePath(QStringLiteral("fallback.sqlite"));
    QDateTime fallbackEpoch;
    {
        auto *fallbackSource = new TestPositionSource;
        fallbackEpoch = fallbackSource->epoch;
        MapLocation fallbackLocation(fallbackSource);
        TrackRecorder fallback(tracks, fallbackLocation, fallbackDatabase, &settings, &profiles);
        QVERIFY(fallback.setOptions(0, 0, 0, 0));
        fallback.start();
        fallbackSource->report(first, 1, 20, -1, -1);
        fallbackSource->report(second, 2, 20, -1, 0);
        fallbackSource->report(first, 3, 20, -1, -1);
        QCOMPARE(fallback.movingTime(), 2.0);
    }
    {
        auto *fallbackSource = new TestPositionSource;
        fallbackSource->epoch = fallbackEpoch;
        MapLocation fallbackLocation(fallbackSource);
        TrackRecorder fallback(tracks, fallbackLocation, fallbackDatabase, &settings, &profiles);
        QCOMPARE(fallback.movingTime(), 2.0);
        fallback.start();
        fallbackSource->report(second, 4, 20, -1, 0);
        QCOMPARE(fallback.movingTime(), 2.0); // Resuming begins a new segment.
        fallbackSource->report(first, 5, 20, -1, 0);
        QCOMPARE(fallback.movingTime(), 3.0);
        fallbackSource->report(second, 6, 20, -1, 2);
        fallbackSource->report(first, 7, 20, -1, 0);
        fallbackSource->report(second, 8, 20, -1, -1);
        QCOMPARE(fallback.movingTime(), 4.0);
    }
    {
        auto *fallbackSource = new TestPositionSource;
        fallbackSource->epoch = fallbackEpoch;
        MapLocation fallbackLocation(fallbackSource);
        TrackRecorder fallback(tracks, fallbackLocation, fallbackDatabase, &settings, &profiles);
        QCOMPARE(fallback.movingTime(), 4.0);
        fallback.start();
        fallbackSource->report(first, 9, 20, -1, 0);
        fallbackSource->report(second, 10, 20, -1, 0);
        QCOMPARE(fallback.movingTime(), 4.0);
    }
}

void TrackRecordingFilterTest::recoversRecordingElevationMetrics()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("trip.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto elevationDatabase = directory.filePath(QStringLiteral("elevation.sqlite"));
    const auto missingSpeedDatabase = directory.filePath(QStringLiteral("slope-missing-speed.sqlite"));
    {
        auto *source = new TestPositionSource;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, missingSpeedDatabase, &settings, &profiles);
        QVERIFY(recorder.setOptions(0, 0, 0, 0));
        recorder.start();
        for (int i = 0; i < 5; ++i)
            source->report(QPointF(0.001 * i, 0), i + 1, 20, -1, 0, 100 + 10 * i);
        QVERIFY(recorder.lastUphillMaximumSpeed() > 100);
        source->report(QPointF(0.005, 0), 6, 20, -1, 2, 150);
        QVERIFY(recorder.lastUphillMaximumSpeed() > 100); // Cached earlier derived maximum.
    }
    {
        auto *source = new TestPositionSource;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, missingSpeedDatabase, &settings, &profiles);
        QVERIFY(recorder.lastUphillMaximumSpeed() > 100);
        recorder.discard();
        QCOMPARE(recorder.lastUphillMaximumSpeed(), 0.0);
    }
    {
        auto *noiseSource = new TestPositionSource;
        MapLocation noiseLocation(noiseSource);
        TrackRecorder noise(tracks, noiseLocation, directory.filePath(QStringLiteral("noise.sqlite")), &settings, &profiles);
        QVERIFY(noise.setOptions(0, 0, 0, 0));
        noise.start();
        const double heights[] = {100, 101, 100, 101, 100};
        for (int i = 0; i < 5; ++i)
            noiseSource->report(QPointF(0.001 * i, 0), i + 1, 20, -1, 2, heights[i]);
        QCOMPARE(noise.ascent(), 0.0);
        QCOMPARE(noise.descent(), 0.0);
    }
    {
        auto *elevationSource = new TestPositionSource;
        MapLocation elevationLocation(elevationSource);
        TrackRecorder elevation(tracks, elevationLocation, elevationDatabase, &settings, &profiles);
        QVERIFY(elevation.setOptions(0, 0, 0, 0));
        elevation.start();
        for (int i = 0; i < 5; ++i)
            elevationSource->report(QPointF(0.001 * i, 0), i + 1, 20, -1, 2, 100 + 10 * i);
        QCOMPARE(elevation.ascent(), 40.0);
        QCOMPARE(elevation.descent(), 0.0);
        QCOMPARE(elevation.lastUphillMovingTime(), 4.0);
        elevationSource->report(QPointF(0.005, 0), 6, 20, -1, 2, 139);
        QVERIFY(elevation.ascent() >= 40.0); // Android retains the greatest observed value.
        QCOMPARE(elevation.lastUphillMovingTime(), 5.0);
        elevation.pause();
        elevation.start();
        for (int i = 0; i < 5; ++i)
            elevationSource->report(QPointF(0.01 + 0.001 * i, 0), i + 7, 20, -1, 2, 100 - 10 * i);
        QCOMPARE(elevation.descent(), 40.0);
        elevationSource->report(QPointF(0.015, 0), 12, 20, -1, 2,
                                std::numeric_limits<double>::quiet_NaN());
        QCOMPARE(elevation.ascent(), 40.0);
        QCOMPARE(elevation.descent(), 40.0);
    }
    {
        auto *elevationSource = new TestPositionSource;
        MapLocation elevationLocation(elevationSource);
        TrackRecorder elevation(tracks, elevationLocation, elevationDatabase, &settings, &profiles);
        QCOMPARE(elevation.ascent(), 40.0);
        QCOMPARE(elevation.descent(), 40.0);
        QVERIFY(elevation.lastUphillSlope() > 0);
        QVERIFY(elevation.lastDownhillSlope() > 0);
        QCOMPARE(elevation.lastUphillMovingTime(), 5.0);
        QCOMPARE(elevation.lastDownhillMovingTime(), 4.0);
        QCOMPARE(elevation.lastUphillMaximumSpeed(), 2.0);
        QCOMPARE(elevation.lastDownhillMaximumSpeed(), 2.0);
        QVERIFY(elevation.lastUphillAverageSpeed() > 0);
        elevation.discard();
        QCOMPARE(elevation.ascent(), 0.0);
        QCOMPARE(elevation.descent(), 0.0);
        QCOMPARE(elevation.lastUphillSlope(), 0);
        QCOMPARE(elevation.lastDownhillSlope(), 0);
    }
}
