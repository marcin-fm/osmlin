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

void MapViewTest::filtersRecordingMotionThreshold()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath(QStringLiteral("trip.ini"));
    const auto database = directory.filePath(QStringLiteral("draft.sqlite"));
    const QPointF point(24.159547, 56.92607);
    QDateTime epoch;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        Tracks tracks(directory.filePath(QStringLiteral("tracks")));
        auto *source = new TestPositionSource;
        epoch = source->epoch;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, database, &settings, &profiles);
        QVERIFY(recorder.setOptions(0, 0, 0, -1));
        recorder.start();
        source->report(point, 1, 20, -1, -1); // No speed.
        source->report(point, 2, 20, -1, 0.0);
        source->report(point, 3, 20, -1, 0.0000005);
        QCOMPARE(recorder.pointCount(), 0);
        source->report(point, 4, 20, -1, static_cast<double>(0.000001f));
        QCOMPARE(recorder.pointCount(), 1);
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        ApplicationProfiles profiles(settings);
        Tracks tracks(directory.filePath(QStringLiteral("tracks")));
        auto *source = new TestPositionSource;
        source->epoch = epoch;
        MapLocation location(source);
        TrackRecorder recorder(tracks, location, database, &settings, &profiles);
        QCOMPARE(recorder.state(), TrackRecorder::Paused);
        QCOMPARE(recorder.minimumSpeed(), -1);
        QCOMPARE(recorder.pointCount(), 1);
        recorder.start();
        source->report(point, 5, 20, -1, 0.0000005);
        QCOMPARE(recorder.pointCount(), 1);
        source->report(point, 6, 20, -1, 0.000002);
        QCOMPARE(recorder.pointCount(), 2);
    }
}

void MapViewTest::recordingActivityProfileDefaults()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("recording.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    MapLocation location(new TestPositionSource);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")),
                           &settings, &profiles);
    QCOMPARE(recorder.activity(), QString());
    const QList<QPair<QString, QString>> defaults{
        {QStringLiteral("car"), QStringLiteral("car")},
        {QStringLiteral("pedestrian"), QStringLiteral("walking")},
        {QStringLiteral("bicycle"), QStringLiteral("road_cycling")},
        {QStringLiteral("boat"), QStringLiteral("motorboat")},
        {QStringLiteral("motorcycle"), QStringLiteral("adventure_motorcycling")},
        {QStringLiteral("horse"), QStringLiteral("horse_riding")},
        {QStringLiteral("moped"), QStringLiteral("motor_scooter")},
        {QStringLiteral("ski"), QStringLiteral("skiing")},
        {QStringLiteral("train"), QStringLiteral("train_riding")},
        {QStringLiteral("truck"), QStringLiteral("truck_hgv")}};
    for (const auto &[id, activity] : defaults) {
        QVERIFY(profiles.setAvailable(id, true));
        profiles.setActive(id);
        QCOMPARE(profiles.active(), id);
        QCOMPARE(recorder.activity(), activity);
    }
}

void TrackRecordingFilterTest::persistsExplicitEmptyActivity()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("recording.ini")), QSettings::IniFormat);
    QString custom;
    {
        ApplicationProfiles profiles(settings);
        Tracks tracks(directory.filePath(QStringLiteral("tracks")));
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")),
                               &settings, &profiles);
        QCOMPARE(recorder.activity(), QString());
        QVERIFY(profiles.setAvailable(QStringLiteral("car"), true));
        QVERIFY(profiles.setAvailable(QStringLiteral("pedestrian"), true));
        profiles.setActive(QStringLiteral("car"));
        QVERIFY(recorder.setOptions(17, 0, 50, 0));
        QVERIFY(!settings.value(QStringLiteral("recording/options/car")).toMap()
                     .contains(QStringLiteral("activity")));
        QVERIFY(recorder.setActivity(QStringLiteral("car")));
        QCOMPARE(settings.value(QStringLiteral("recording/options/car")).toMap()
                     .value(QStringLiteral("activity")).toString(), QStringLiteral("car"));
        settings.remove(QStringLiteral("recording/options/car"));
        custom = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Custom car"));
        QVERIFY(!custom.isEmpty());
        profiles.setActive(custom);
        QCOMPARE(recorder.activity(), QStringLiteral("car"));
        QVERIFY(recorder.setActivity(QString()));
        QCOMPARE(recorder.activity(), QString());
        profiles.setActive(QStringLiteral("pedestrian"));
        QCOMPARE(recorder.activity(), QStringLiteral("walking"));
        profiles.setActive(custom);
        QCOMPARE(recorder.activity(), QString());
        QVERIFY(recorder.setOptions(18, 0, 50, 0));
        QVERIFY(settings.value(QStringLiteral("recording/options/") + custom).toMap()
                    .contains(QStringLiteral("activity")));
        settings.sync();
    }
    {
        QSettings reloaded(directory.filePath(QStringLiteral("recording.ini")), QSettings::IniFormat);
        ApplicationProfiles profiles(reloaded);
        const auto options = reloaded.value(QStringLiteral("recording/options/") + custom).toMap();
        QVERIFY(options.contains(QStringLiteral("activity")));
        profiles.setActive(custom);
        Tracks tracks(directory.filePath(QStringLiteral("tracks")));
        MapLocation location(new TestPositionSource);
        TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")),
                               &reloaded, &profiles);
        QCOMPARE(recorder.activity(), QString());
    }
}
