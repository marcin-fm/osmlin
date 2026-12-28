#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/progress/StopProgressTestAccess.h"
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"
#include "tracks/Tracks.h"

#include <QDateTime>
#include <QFile>
#include <QPointer>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

void TrackTargetTest::restoresLegacySegmentAfterEmptyGpxSegment()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    // Legacy persisted segment indexes count empty segments as well. Restoring
    // one must not silently navigate a different non-empty segment.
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
        QCOMPARE(restored.trackSelection().segment, 1);
        QCOMPARE(restored.m_result.m_route.points.constLast(), QPointF(0.02, 0));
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
        QCOMPARE(fallback.m_result.m_route.points.constLast(), QPointF(0.02, 0));
    }
    settings.remove(QStringLiteral("navigation/activeRoute"));
}

void MapViewTest::resumesNavigationFromGpx()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    QFile source(directory.filePath(QStringLiteral("track.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg></trk></gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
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
        QVERIFY(restored.trackSelection().reverse);
        QCOMPARE(restored.trackSelection().segment, 0);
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
    QCOMPARE(failed.trackSelection().segment, 99);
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
        QCOMPARE(fallback.m_result.m_route.points.constLast(), QPointF(0.02, 0));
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
        QCOMPARE(fallback.m_result.m_route.points.constLast(), QPointF(0.02, 0));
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
        QCOMPARE(fallback.m_result.m_route.points.constLast(), QPointF(0.02, 0));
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
        QCOMPARE(planner.m_result.m_route.points.constLast(), destination);
        planner.startGuidance();
        planner.pauseGuidance();
        QVERIFY(planner.guidancePaused());
    }
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        restored.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(restored.guidancePaused());
        QCOMPARE(restored.trackSelection().route, 1);
        QCOMPARE(restored.m_result.m_route.points.constLast(), destination);
    }
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        restored.restoreNavigation(nullptr, fix);
        QTRY_VERIFY(restored.guidancePaused());
        QVERIFY(!restored.followingTrack());
        QCOMPARE(restored.m_result.m_route.points.constLast(), destination);
        const auto saved = settings.value(QStringLiteral("navigation/activeRoute")).toMap();
        QCOMPARE(saved.value(QStringLiteral("destination")).toPointF(), destination);
        QVERIFY(!saved.contains(QStringLiteral("track")));
    }
}
