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

void TrackRecoveryTest::recoversInterruptedRecording()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    {
        const auto interruptedDb = directory.filePath(QStringLiteral("interrupted.sqlite"));
        Tracks tracks(directory.filePath(QStringLiteral("interrupted-tracks")));
        {
            auto *source = new TestPositionSource;
            MapLocation location(source);
            TrackRecorder recorder(tracks, location, interruptedDb);
            QVERIFY(recorder.setOptions(0, 0, 0, 0));
            recorder.start();
            QCOMPARE(source->starts, 1);
            source->report(recoveryStart, 1);
            source->report(recoveryEnd, 2);
            QCOMPARE(recorder.pointCount(), 2);
            emit source->errorOccurred(QGeoPositionInfoSource::UpdateTimeoutError);
            QCOMPARE(recorder.state(), TrackRecorder::Recording);
            emit source->errorOccurred(QGeoPositionInfoSource::AccessError);
            QCOMPARE(recorder.state(), TrackRecorder::Paused);
            source->report(recoveryStart, 3);
            QCOMPARE(recorder.pointCount(), 2);
            recorder.start();
            QCOMPARE(recorder.state(), TrackRecorder::Recording);
            QCOMPARE(source->starts, 2);
            QVERIFY(recorder.segmentPending());
            source->report(recoveryStart, 4);
            source->report(recoveryEnd, 5);
            QCOMPARE(recorder.pointCount(), 4);
            QCOMPARE(recorder.visibleSegments().size(), 2);
        }
        MapLocation location(new TestPositionSource);
        TrackRecorder restored(tracks, location, interruptedDb);
        QCOMPARE(restored.state(), TrackRecorder::Paused);
        QCOMPARE(restored.pointCount(), 4);
        QCOMPARE(restored.visibleSegments().size(), 2);
    }
}

void TrackRecoveryTest::recoversUnfinishedTrack()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("tracks"));
    const auto db = directory.filePath(QStringLiteral("recording.sqlite"));
    {
        Tracks tracks(path);
        auto *source = new TestPositionSource;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, db);
        recorder.start();
        QVERIFY(recorder.error().isEmpty());
        source->report(recoveryStart, 1);
        source->report(recoveryEnd, 8);
        location.prepareForSleep(true);
        source->report(recoveryStart, 10);
        QCOMPARE(recorder.pointCount(), 2);
        location.prepareForSleep(false);
        QCOMPARE(recorder.state(), TrackRecorder::Recording);
        source->report(recoveryEnd, 15);
        source->report(recoveryStart, 22);
        QCOMPARE(recorder.visibleSegments().size(), 2);

        TrackRecorder concurrent(tracks, location, db);
        QVERIFY(!concurrent.error().isEmpty());
        concurrent.start();
        QCOMPARE(concurrent.state(), TrackRecorder::Idle);
    }
    {
        Tracks tracks(path);
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, db);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QCOMPARE(recorder.pointCount(), 4);
        QCOMPARE(recorder.visibleSegments().size(), 2);
        QFile obstruction(path);
        QVERIFY(obstruction.open(QIODevice::WriteOnly));
        recorder.start();
        QVERIFY(!recorder.saveAndContinue());
        QCOMPARE(recorder.state(), TrackRecorder::Recording);
        QCOMPARE(recorder.pointCount(), 4);
        QVERIFY(!recorder.finish());
        QCOMPARE(recorder.pointCount(), 4);
        QCOMPARE(tracks.rowCount(), 0);
        QVERIFY(obstruction.remove());
        QVERIFY(recorder.finish());
        // These synthetic fixes predate the wall-clock resume marker.
        // Android reconstructs in timestamp order, so the trailing marker
        // does not split the already recorded fixes.
        QCOMPARE(tracks.visibleSegments().size(), 1);
    }
    Tracks tracks(path);
    MapLocation location(new TestPositionSource);
    TrackRecorder recorder(tracks, location, db);
    QCOMPARE(recorder.state(), TrackRecorder::Idle);
    QCOMPARE(recorder.pointCount(), 0);
    QCOMPARE(tracks.rowCount(), 1);

}

void TrackRecoveryTest::recoversPauseBoundaries()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // A short pause is still a segment break, including across another restart.
    const auto pauseDb = directory.filePath(QStringLiteral("pause.sqlite"));
    const auto pausePath = directory.filePath(QStringLiteral("pause-tracks"));
    Tracks pauseTracks(pausePath);
    QDateTime pauseEpoch;
    {
        auto *source = new TestPositionSource;
        pauseEpoch = source->epoch;
        MapLocation pausedLocation(source);
        TrackRecorder paused(pauseTracks, pausedLocation, pauseDb);
        QVERIFY(paused.setOptions(0, 0, 0, 0));
        paused.start();
        source->report(recoveryStart, 1);
        source->report(recoveryEnd, 2);
        const double distance = paused.distance();
        paused.pause();
        paused.start();
        QVERIFY(paused.segmentPending());
        source->report(recoveryStart, 2); // An old fix must not consume the boundary.
        QVERIFY(paused.segmentPending());
        source->report(recoveryStart, 3);
        QCOMPARE(paused.distance(), distance);
        QCOMPARE(paused.duration(), 1.0);
        source->report(recoveryEnd, 4);
        QCOMPARE(paused.visibleSegments().size(), 2);
        paused.pause();
        paused.start();
        QVERIFY(paused.segmentPending());
    }
    {
        auto *source = new TestPositionSource;
        source->epoch = pauseEpoch;
        MapLocation resumedLocation(source);
        TrackRecorder resumed(pauseTracks, resumedLocation, pauseDb);
        QVERIFY(resumed.segmentPending());
        QVERIFY(resumed.setOptions(0, 0, 0, 0));
        resumed.start();
        source->report(recoveryStart, 5);
        QVERIFY(!resumed.segmentPending());
        QCOMPARE(resumed.duration(), 2.0);
        source->report(recoveryEnd, 185); // Exactly three minutes remains connected.
        QCOMPARE(resumed.duration(), 182.0);
        source->report(recoveryStart, 366); // More than three minutes starts a segment.
        QCOMPARE(resumed.duration(), 182.0);
        source->report(recoveryEnd, 367);
        QCOMPARE(resumed.visibleSegments().size(), 4);
        QVERIFY(resumed.finish());
    }
    const auto pauseFiles = QDir(pausePath).entryList({QStringLiteral("*.gpx")}, QDir::Files);
    QCOMPARE(pauseFiles.size(), 1);
    const auto pauseSaved = OsmAnd::GpxDocument::loadFrom(QDir(pausePath).filePath(pauseFiles.first()));
    QVERIFY(pauseSaved);
    // Both resume markers were recorded after the synthetic fix timestamps;
    // the 180/181-second gaps are below Android's six-minute export threshold.
    QCOMPARE(pauseSaved->tracks.first()->segments.size(), 1);

}

void TrackRecoveryTest::recoversSingleFixTrack()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // Android permits saving a draft containing a single fix, even after restart.
    const auto singlePath = directory.filePath(QStringLiteral("single-tracks"));
    const auto singleDb = directory.filePath(QStringLiteral("single.sqlite"));
    Tracks singleTracks(singlePath);
    {
        auto *source = new TestPositionSource;
        MapLocation singleLocation(source);
        TrackRecorder single(singleTracks, singleLocation, singleDb);
        single.start();
        QVERIFY(!single.canSave());
        QVERIFY(!single.finish());
        source->report(recoveryStart, 1);
        QCOMPARE(single.pointCount(), 1);
        QVERIFY(single.canSave());
    }
    {
        MapLocation singleLocation(new TestPositionSource);
        TrackRecorder single(singleTracks, singleLocation, singleDb);
        QCOMPARE(single.state(), TrackRecorder::Paused);
        QVERIFY(single.canSave());
        QVERIFY2(single.finish(), qPrintable(single.error()));
    }
    const auto singleFiles = QDir(singlePath).entryList({QStringLiteral("*.gpx")}, QDir::Files);
    QCOMPARE(singleFiles.size(), 1);
    const auto singleSaved = OsmAnd::GpxDocument::loadFrom(QDir(singlePath).filePath(singleFiles.first()));
    QVERIFY(singleSaved);
    QCOMPARE(singleSaved->tracks.first()->segments.first()->points.size(), 1);

}
