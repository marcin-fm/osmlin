#include "TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "tracks/Tracks.h"

#include <QDateTime>
#include <QFile>
#include <QGeoPositionInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

namespace {
const auto activeRoute = QStringLiteral("navigation/activeRoute");
const QByteArray trackGpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
    <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg></trk></gpx>)";
}

void TrackTargetTest::quickActionSignalOrderForPendingStart()
{
    RoutePlanner planner;
    planner.beginTo({5, 0}, {});
    QCOMPARE(planner.state(), RoutePlanner::PickStart);
    QStringList events;
    connect(&planner, &RoutePlanner::stopsChanged, &planner, [&] { events.append("stops"); });
    connect(&planner, &RoutePlanner::nextTargetChanged, &planner, [&] { events.append("next"); });
    connect(&planner, &RoutePlanner::navigationTargetSelected, &planner,
            [&](const QPointF &, const QString &, bool) { events.append("selected"); });
    QVERIFY(planner.quickActionPoint({3, 0}, 3));
    // The planner's earlier stopsChanged connection emits nextTargetChanged first.
    QCOMPARE(events, (QStringList{"next", "stops", "next", "selected"}));
    events.clear();
    QVERIFY(!planner.quickActionPoint({3, 0}, 3));
    QVERIFY(events.isEmpty());
    QVERIFY(planner.quickActionPoint({3, 0}, 1));
    QCOMPARE(events, (QStringList{"selected", "next"}));
}

void TrackTargetTest::restoresTrackNavigationTargets()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("track.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(trackGpx), trackGpx.size());
    source.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    const QPointF destination(0.03, 0);
    const QPointF stop(0.01, 0);
    {
        RoutePlanner planner;
        planner.setSettings(settings);
        planner.setProfile(RouteProvider::aircraftProfile);
        QVERIFY(planner.followTrack(&tracks, 0, 0, -1, fix));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QVERIFY(planner.quickActionPoint(destination, 1));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QVERIFY(planner.quickActionPoint(stop, 3));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QCOMPARE(planner.stops(), QList<QPointF>{stop});
        planner.startGuidance();
        QVERIFY(planner.guiding());
        planner.pauseGuidance();
        QVERIFY(planner.guidancePaused());
        const auto saved = settings.value(activeRoute).toMap();
        QCOMPARE(saved.value(QStringLiteral("track")).toString(), tracks.fileName(0));
        QCOMPARE(saved.value(QStringLiteral("trackTargets")).toBool(), true);
        QCOMPARE(saved.value(QStringLiteral("destination")).toPointF(), destination);
        QCOMPARE(saved.value(QStringLiteral("stops")).toList(), QVariantList{stop});
    }
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        QVERIFY(restored.resumePending());
        restored.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(restored.guidancePaused());
        QVERIFY(restored.followingTrack());
        QCOMPARE(restored.stops(), QList<QPointF>{stop});
        QCOMPARE(restored.navigationTargets(), (QList<QPointF>{stop, destination}));
    }
}

void TrackTargetTest::rejectsMalformedSavedTrackStop()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const QVariantMap saved{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                            {QStringLiteral("track"), QStringLiteral("missing.gpx")},
                            {QStringLiteral("segment"), 0}, {QStringLiteral("route"), -1},
                            {QStringLiteral("trackTargets"), true},
                            {QStringLiteral("destination"), QPointF(0.02, 0)},
                            {QStringLiteral("stops"), QVariantList{QPointF(0, 100)}}};
    settings.setValue(activeRoute, saved);
    RoutePlanner planner;
    planner.setSettings(settings);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    planner.restoreNavigation(nullptr, fix);
    QVERIFY(planner.resumePending());
    QCOMPARE(planner.resumeProblem(), QStringLiteral("Saved navigation data is invalid."));
    QCOMPARE(settings.value(activeRoute).toMap(), saved);
    QVERIFY(!planner.guiding());

    auto valid = saved;
    valid.insert(QStringLiteral("stops"), QVariantList{QPointF(0.01, 0)});
    settings.setValue(activeRoute, valid);
    RoutePlanner fallback;
    fallback.setSettings(settings);
    fallback.restoreNavigation(nullptr, fix);
    QTRY_VERIFY(fallback.guiding());
    QVERIFY(!fallback.followingTrack());
    QCOMPARE(fallback.navigationTargets(), (QList<QPointF>{QPointF(0.01, 0), QPointF(0.02, 0)}));
}
