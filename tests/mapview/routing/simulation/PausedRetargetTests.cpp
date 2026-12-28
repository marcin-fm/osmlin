#include <OsmAndCore/QtExtensions.h>

#include "mapview/routing/TrackTargetTest.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "routing/RouteSimulation.h"

#include <QtTest>

using namespace MapViewTestSupport;

void TrackTargetTest::pausedSimulationRetargetResumesNewRoute()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    MapView map;
    map.setLocation(&location);
    source->report({0, 0}, 1);
    const auto liveFix = location.fix();
    QVERIFY(liveFix.isValid());

    map.setSimulateNavigation(true);
    auto *planner = map.routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner->beginThrough({{0, 0}, {0, 0.01}, {0, 0.02}}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    QVERIFY(planner->guiding());
    planner->pauseGuidance();
    QVERIFY(planner->guidancePaused());
    const auto pausedFix = location.fix();
    QTest::qWait(RouteSimulation::intervalMs + 400);
    QCOMPARE(location.fix(), pausedFix);

    QSignalSpy routeChanges(planner, &RoutePlanner::guidanceRouteChanged);
    QVERIFY(routeChanges.isValid());
    const QPointF destination(0.01, 0.02);
    QVERIFY(planner->quickActionPoint(destination, 1));
    QTRY_COMPARE(routeChanges.size(), 1);
    QCOMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->guidancePaused());
    QVERIFY(!planner->points().isEmpty());
    QCOMPARE(planner->points().constLast(), destination);
    QCOMPARE(location.fix(), pausedFix);
    QTest::qWait(RouteSimulation::intervalMs + 400);
    QCOMPARE(location.fix(), pausedFix);

    planner->startGuidance();
    QVERIFY(planner->guiding());
    QTRY_VERIFY_WITH_TIMEOUT(location.fix().isValid()
                            && location.fix().coordinate().latitude() > 0.0001, 6000);
    QVERIFY(location.fix() != pausedFix);
    planner->pauseGuidance();
    QVERIFY(planner->guidancePaused());
    planner->stopGuidance();
    QCOMPARE(location.fix(), liveFix);
    source->report({0.003, 0.004}, 2);
    QCOMPARE(location.fix().coordinate(), QGeoCoordinate(0.004, 0.003, 35));
}
