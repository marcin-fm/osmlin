#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProximity.h"
#include "RoutePlacesTestSupport.h"

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Utilities.h>
#include <QGeoCoordinate>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

using namespace RoutePlacesTestSupport;

void MapViewTest::handlesSparseFirstEdgeWaypointEligibility()
{
    const struct { double longitude; double speed; bool expected; } inputs[] = {
        {0.0, 30, true},     // Before the waypoint on the sparse first edge.
        {0.011, 30, false},  // Past the first edge, not just the waypoint.
        {0.001, 10, false},  // Android measures to the current node (~1 km).
    };
    for (const auto &input : inputs) {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        RoutePlacesFixture route(directory);
        route.setEquatorialTrack({0.0, 0.01, 0.02});
        route.addRestAndFarWaypoints();
        QVERIFY(route.planner.followTrack({route.document}, {}));
        QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
        route.planner.startGuidance();
        QSignalSpy speech(&route.planner, &RoutePlanner::speak);
        QGeoPositionInfo position({0, input.longitude}, QDateTime::fromSecsSinceEpoch(20, QTimeZone::UTC));
        position.setAttribute(QGeoPositionInfo::GroundSpeed, input.speed);
        route.planner.updatePosition(position);
        const bool announced = std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Approaching Rest"));
        });
        QCOMPARE(announced, input.expected);
    }
}

void MapViewTest::announcesWaypointUsingAndroidPointDistance()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    for (double latitude : {0.0, 0.01, 0.02}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {latitude, 0};
        route.segment->points.append(point);
    }
    route.track->segments.append(route.segment);
    route.document->tracks.append(route.track);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Distance threshold");
    waypoint->position = {0.01, 0};
    route.document->points.append(waypoint);
    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    route.planner.startGuidance();
    QSignalSpy speech(&route.planner, &RoutePlanner::speak);
    double low = 0, high = 100;
    for (int i = 0; i < 50; ++i) {
        const double middle = (low + high) / 2;
        if (route.planner.pointAnnouncementRadius(middle, 60) < 1000.5)
            low = middle;
        else
            high = middle;
    }
    const QGeoCoordinate start(0.001, 0), end(0.01, 0);
    QCOMPARE(int(start.distanceTo(end)), 1000);
    QCOMPARE(int(OsmAnd::Utilities::distance(0, 0.001, 0, 0.01)), 1001);
    const auto report = [&](double latitude, int seconds) {
        QGeoPositionInfo fix({latitude, 0}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, high);
        route.planner.updatePosition(fix);
    };
    const auto announced = [&] {
        return std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Distance threshold"));
        });
    };
    report(0.001, 1);
    QVERIFY(!announced());
    report(0.00102, 2);
    QVERIFY(announced());
}

void MapViewTest::roundsWaypointAnnouncementEdgesBeforeSumming()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.m_profileTransaction.m_router = QStringLiteral("pedestrian");
    planner.setArrivalDistance(RoutePlanner::ArrivalNormal);
    planner.m_calculationLifecycle.finishInitialization(false);
    planner.m_progressSession.measured().currentNode = 1;
    places.setPlanner(&planner);

    QSignalSpy speech(&planner, &RoutePlanner::speak);
    const auto report = [&](double latitudeStep) {
        QList<QPointF> points;
        for (int i = 0; i <= 6; ++i)
            points.append({0.0, i * latitudeStep});
        planner.m_result.m_route.points = points;
        emit planner.routeChanged();
        places.m_waypointMatches = {{{QStringLiteral("Rest"), {}, points.last()}, 6, 0, false}};
        const QGeoPositionInfo fix({latitudeStep, 0.0}, QDateTime::fromSecsSinceEpoch(20, QTimeZone::UTC));
        emit planner.measuredRouteProgress(fix);
    };

    // At the equator these WGS84 edges are 16.48 m. Android rounds each
    // to 16 m: four edges enter the 66 m threshold. The Qt sphere would
    // round each to 17 m and omit this announcement.
    report(0.000149);
    QCOMPARE(speech.size(), 1);
    QVERIFY(speech.first().first().toString().contains(QStringLiteral("Rest")));
    speech.clear();
    // A replacement with the same number of points must rebuild the distances.
    report(0.000153);
    QVERIFY(speech.isEmpty());
}

void MapViewTest::announcesWaypointAtWgs84Threshold()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    for (double latitude : {0.0, 0.001, 0.011, 0.012}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {latitude, 0};
        route.segment->points.append(point);
    }
    route.track->segments.append(route.segment);
    route.document->tracks.append(route.track);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Threshold waypoint");
    waypoint->position = {0.0115, 0};
    route.document->points.append(waypoint);
    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    route.planner.startGuidance();
    QSignalSpy speech(&route.planner, &RoutePlanner::speak);
    // Choose a speed whose approach radius lies strictly between the two
    // rounded edge distances, independently of profile arrival settings.
    double low = 0, high = 100;
    for (int i = 0; i < 50; ++i) {
        const double middle = (low + high) / 2;
        if (route.planner.pointAnnouncementRadius(middle, 60) < 1109)
            low = middle;
        else
            high = middle;
    }
    QVERIFY(route.planner.pointAnnouncementRadius(high, 60) > 1106);
    QVERIFY(route.planner.pointAnnouncementRadius(high, 60) < 1112);
    QGeoPositionInfo fix({0.001, 0}, QDateTime::fromSecsSinceEpoch(1, QTimeZone::UTC));
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, high);
    route.planner.updatePosition(fix);
    const auto containsWaypoint = [&] {
        return std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Threshold waypoint"));
        });
    };
    QVERIFY(containsWaypoint());
}

void MapViewTest::announcesSparseWaypointAtDeviationBoundary()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory, QStringLiteral("car"));
    const QGeoCoordinate origin(0, 0);
    const auto along = [&](double distance) { return origin.atDistanceAndAzimuth(distance, 90); };
    for (double distance : {0.0, 2224.0, 3000.0}) {
        const auto coordinate = along(distance);
        auto point = std::make_shared<Document::WptPt>();
        point->position = {coordinate.latitude(), coordinate.longitude()};
        route.segment->points.append(point);
    }
    route.track->segments.append(route.segment);
    route.document->tracks.append(route.track);
    const auto coordinate = along(1800).atDistanceAndAzimuth(50, 0);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Sparse waypoint");
    waypoint->position = {coordinate.latitude(), coordinate.longitude()};
    route.document->points.append(waypoint);

    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    const auto matches = RouteProximity::find(route.planner.points(),
        {{waypoint->name, {}, {coordinate.longitude(), coordinate.latitude()}}}, 100);
    QCOMPARE(matches.size(), 1);
    QCOMPARE(matches.first().routeIndex, 1);
    const double deviation = matches.first().deviation;
    QVERIFY(deviation > 40);
    const double radius = route.planner.pointAnnouncementRadius(10, 60);
    const double before = 2224 - radius - deviation - 20;
    const double crossing = 2224 - radius - deviation / 2;
    QVERIFY(before > 0);
    QVERIFY(crossing < 1800);
    const double rawDistance = along(crossing).distanceTo(along(2224));
    QVERIFY(rawDistance > radius + 10);
    QVERIFY(rawDistance - deviation < radius - 10);

    route.planner.startGuidance();
    QSignalSpy speech(&route.planner, &RoutePlanner::speak);
    const auto report = [&](double distance, int seconds) {
        QGeoPositionInfo fix(along(distance), QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        route.planner.updatePosition(fix);
    };
    const auto announced = [&] {
        return std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Approaching Sparse waypoint"));
        });
    };
    report(before, 20);
    QCOMPARE(route.planner.routeEdge(), 0);
    QVERIFY(!announced());
    report(crossing, 21);
    QVERIFY(announced());
    speech.clear();
    report(crossing + 1, 22);
    QVERIFY(!announced());
}

void MapViewTest::announcesWaypointAfterPassingItsPositionOnSparseEdge()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    route.setEquatorialTrack({0.0, 0.02, 0.04});
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Long edge");
    waypoint->position = {0, 0.006};
    route.document->points.append(waypoint);
    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    const auto matches = RouteProximity::find(route.planner.points(),
        {{waypoint->name, {}, {0.006, 0}}}, 100);
    QCOMPARE(matches.size(), 1);
    QCOMPARE(matches.first().routeIndex, 1);
    route.planner.startGuidance();
    QSignalSpy speech(&route.planner, &RoutePlanner::speak);
    const auto report = [&](double longitude, int seconds) {
        QGeoPositionInfo fix({0, longitude}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        route.planner.updatePosition(fix);
    };
    const auto containsWaypoint = [&] {
        return std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Long edge"));
        });
    };
    // Android associates this waypoint with the end of edge 0, route index 1
    // (longitude .020), not the waypoint's projected longitude .006.
    // Its announcement calculation asks for index 0 while currentRoute is 1:
    // the indexed remainder is zero, so distance is to node 1, less deviation.
    // At these fixes that is approximately 1668, 556, 545 and 111 metres.
    report(0.005, 1);
    QCOMPARE(route.planner.measuredRouteNode(), 1);
    QVERIFY(!containsWaypoint());
    report(0.015, 2);
    QVERIFY(containsWaypoint());
    QVERIFY(speech.last().first().toString().contains(QStringLiteral("Approaching Long edge")));
    speech.clear();
    report(0.0151, 3);
    QVERIFY(!containsWaypoint());
    report(0.019, 4);
    QVERIFY(containsWaypoint());
    QVERIFY(speech.last().first().toString().contains(QStringLiteral("reached Long edge")));
}

void MapViewTest::delaysWaypointOutsideScanRange()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    route.setEquatorialTrack({0.0, 0.001, 0.021, 0.04});
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Beyond scan");
    waypoint->position = {0, 0.002};
    route.document->points.append(waypoint);

    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    route.planner.startGuidance();
    QSignalSpy speech(&route.planner, &RoutePlanner::speak);
    const auto report = [&](double longitude, int seconds) {
        QGeoPositionInfo fix({0, longitude}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        route.planner.updatePosition(fix);
    };
    const auto containsWaypoint = [&] {
        return std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Beyond scan"));
        });
    };

    // On the preceding edge the matched endpoint lies beyond the scan range,
    // even though the next route node is close enough for an approach cue.
    report(0.0005, 1);
    QVERIFY(!containsWaypoint());
    // The scan admits the waypoint on its matched edge, but the distance to
    // the end node still controls when the cue plays.
    report(0.0012, 2);
    QVERIFY(!containsWaypoint());
    report(0.019, 3);
    QVERIFY(containsWaypoint());
}

void MapViewTest::distinguishesWaypointRecalculationFromNewRoute()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    route.setEquatorialTrack({0.0, 0.005, 0.01});
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Lifecycle waypoint");
    waypoint->position = {0, 0.005};
    route.document->points.append(waypoint);
    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    route.planner.startGuidance();
    QSignalSpy speech(&route.planner, &RoutePlanner::speak);
    const auto report = [&](double longitude, int seconds) {
        QGeoPositionInfo fix({0, longitude}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        route.planner.updatePosition(fix);
    };
    const auto said = [&](const QString &text) {
        return std::any_of(speech.cbegin(), speech.cend(), [&](const auto &row) {
            return row.first().toString().contains(text);
        });
    };
    const auto key = QString::number(int(RoutePlaces::Waypoint)) + QStringLiteral("/index/0");
    report(0.001, 1);
    QVERIFY(said(QStringLiteral("Approaching Lifecycle waypoint")));
    QCOMPARE(route.places.m_announcementStates.value(key), 1);
    QCOMPARE(route.places.places().size(), 1);
    route.places.dismiss(0);
    QVERIFY(route.places.places().isEmpty());

    // Android's ANNOUNCE_WPT listener recalculates the waypoint list,
    // restoring its wrapper, but does not clear locationPointsStates.
    route.places.setAnnounceWaypoints(false);
    QCOMPARE(route.places.places().size(), 1);
    QCOMPARE(route.places.m_announcementStates.value(key), 1);
    route.places.setAnnounceWaypoints(true);
    speech.clear();
    report(0.0045, 2);
    QVERIFY(said(QStringLiteral("reached Lifecycle waypoint")));
    QVERIFY(!said(QStringLiteral("Approaching Lifecycle waypoint")));
    QCOMPARE(route.places.m_announcementStates.value(key), 2);

    // A successful route result invokes Android setNewRoute/setLocationPoints:
    // it restores a removed wrapper AND resets point announcement state.
    route.places.dismiss(0);
    QVERIFY(route.places.places().isEmpty());
    QSignalSpy successes(&route.planner, &RoutePlanner::routeCalculationSucceeded);
    QSignalSpy routes(&route.planner, &RoutePlanner::routeChanged);
    bool restoredAtSuccess = false;
    bool clearedAtSuccess = false;
    connect(&route.planner, &RoutePlanner::routeCalculationSucceeded, &route.places, [&] {
        restoredAtSuccess = route.places.places().size() == 1;
        clearedAtSuccess = !route.places.m_announcementStates.contains(key);
    });
    const auto original = route.planner.points();
    route.planner.setRouteRecalculationDistance(20);
    QGeoPositionInfo offRoute({0.00035, 0}, QDateTime::fromSecsSinceEpoch(3, QTimeZone::UTC));
    offRoute.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    speech.clear();
    route.planner.updatePosition(offRoute);
    QVERIFY(route.planner.m_calculationLifecycle.reroute.m_active);
    QTRY_VERIFY_WITH_TIMEOUT(!route.planner.m_calculationLifecycle.reroute.m_active, 15000);
    QCOMPARE(successes.size(), 1);
    QCOMPARE(routes.size(), 1);
    QVERIFY(route.planner.m_result.m_route.error.isEmpty());
    QVERIFY(route.planner.guiding());
    QVERIFY(route.planner.points().size() >= 2);
    QCOMPARE(route.planner.points().first(), QPointF(0, 0.00035));
    QCOMPARE(route.planner.points().last(), original.last());
    QCOMPARE(route.places.places().size(), 1);
    QVERIFY(restoredAtSuccess);
    QVERIFY(clearedAtSuccess);
    QVERIFY(said(QStringLiteral("Approaching Lifecycle waypoint")));
    QVERIFY(!said(QStringLiteral("reached Lifecycle waypoint")));
    QCOMPARE(route.places.m_announcementStates.value(key), 1);
}

void MapViewTest::announcesEqualWaypointOccurrences()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    route.setEquatorialTrack({0.0, 0.005, 0.01});
    for (int i = 0; i < 2; ++i) {
        auto waypoint = std::make_shared<Document::WptPt>();
        waypoint->name = QStringLiteral("Rest");
        waypoint->position = {0, 0.005};
        route.document->points.append(waypoint);
    }

    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    QCOMPARE(route.places.places().size(), 2);
    route.planner.startGuidance();
    QSignalSpy speech(&route.planner, &RoutePlanner::speak);
    QSignalSpy cues(&route.planner, &RoutePlanner::playPointCue);
    const auto report = [&](double longitude, int seconds) {
        QGeoPositionInfo fix({0, longitude}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        route.planner.updatePosition(fix);
    };
    const auto said = [&](const QString &text) {
        return std::any_of(speech.cbegin(), speech.cend(), [&](const auto &row) {
            return row.first().toString().contains(text);
        });
    };
    report(0.001, 1);
    QVERIFY(said(QStringLiteral("Approaching Rest")));
    QVERIFY(!said(QStringLiteral("reached Rest")));
    QCOMPARE(cues.size(), 1);
    speech.clear();
    cues.clear();
    report(0.0045, 2);
    QVERIFY(said(QStringLiteral("reached Rest, Rest")));
    QCOMPARE(cues.size(), 1);
    speech.clear();
    report(0.0046, 3);
    QVERIFY(!said(QStringLiteral("Rest")));
}
