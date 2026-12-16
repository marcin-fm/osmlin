#include "MapViewTest.h"
#include "desktop/GeoLink.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"

#include <QtTest>

void MapViewTest::repeatedAircraftStopsShareOneRoutePoint()
{
    const QPointF start(0, 0), via(0.1, 0), end(0.2, 0);
    const auto route = RouteProvider::calculate({}, start, end, RouteProvider::aircraftProfile, {via, via});

    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QCOMPARE(route.stopIndices, (QList<qsizetype>{1, 1}));
    QCOMPARE(route.points, (QList<QPointF>{start, via, end}));
    QCOMPARE(route.steps.size(), 2);
    QCOMPARE(route.edgeTimes.size(), 2);
    QVERIFY(route.edgeTimes.first() > 0);
    QVERIFY(route.edgeTimes.last() > 0);
}

void MapViewTest::editsLiveRouteTargetsWithExpectedStops()
{
    NavigationLink link;
    link.profile = RouteProvider::aircraftProfile;
    link.end = QGeoCoordinate(0, 3);
    link.stops = {QGeoCoordinate(0, 1), QGeoCoordinate(0, 2)};
    RoutePlanner planner;
    planner.beginLinkedRoute(link, {});
    QCOMPARE(planner.state(), RoutePlanner::PickStart);

    QList<QList<QPointF>> stops;
    QList<QGeoCoordinate> destinations;
    QList<QGeoCoordinate> notifiedTargets;
    QObject observer;
    connect(&planner, &RoutePlanner::nextTargetChanged, &observer, [&] {
        notifiedTargets.append(planner.accessibilityDestination());
    });
    connect(&planner, &RoutePlanner::stopsChanged, &observer, [&] {
        stops.append(planner.stops());
        destinations.append(planner.accessibilityDestination());
    });
    QVERIFY(planner.moveRouteTarget(2, -1));
    QCOMPARE(stops.size(), 1);
    QCOMPARE(stops.last(), (QList<QPointF>{{1, 0}, {3, 0}}));
    QCOMPARE(destinations.last(), QGeoCoordinate(0, 2));
    QCOMPARE(notifiedTargets, (QList<QGeoCoordinate>{{0, 2}}));
    QCOMPARE(planner.state(), RoutePlanner::PickStart);

    QVERIFY(!planner.removeRouteTarget(2, {3, 0}));
    QCOMPARE(stops.size(), 1);
    QCOMPARE(notifiedTargets.size(), 1);
    QCOMPARE(planner.stops(), stops.last());
    QCOMPARE(planner.accessibilityDestination(), destinations.last());

    planner.choosePoint({4, 0});
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(!planner.points().isEmpty());
    QCOMPARE(planner.points().last(), QPointF(2, 0));
    notifiedTargets.clear();
    QVERIFY(planner.removeRouteTarget(2, {2, 0}));
    QCOMPARE(stops.size(), 2);
    QCOMPARE(stops.last(), (QList<QPointF>{{1, 0}}));
    QCOMPARE(destinations.last(), link.end);
    QVERIFY(!notifiedTargets.isEmpty());
    QCOMPARE(notifiedTargets.first(), link.end);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(!planner.points().isEmpty());
    QCOMPARE(planner.points().last(), QPointF(3, 0));
    QCOMPARE(stops.size(), 2);
}
