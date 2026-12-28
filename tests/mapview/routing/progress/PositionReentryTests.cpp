#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"

#include <QPointer>
#include <QtTest>

static RouteProvider::Route intermediateRoute()
{
    RouteProvider::Route route{{{0, 0}, {0.003, 0}, {0.003, 0.003}}};
    route.stopIndices = {1};
    route.edgeTimes = {60, 300};
    return route;
}

static QGeoPositionInfo fix(double lon, double lat, double bearing)
{
    QGeoPositionInfo result({lat, lon}, QDateTime::currentDateTimeUtc());
    result.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    result.setAttribute(QGeoPositionInfo::Direction, bearing);
    return result;
}

void TrackTargetTest::positionReentrySupersedesPublication()
{
    auto *planner = new RoutePlanner;
    planner->m_result.m_route = intermediateRoute();
    planner->m_planning.targets.m_stops = {{0.003, 0}};
    planner->m_state = RoutePlanner::Ready;
    planner->setVoiceMuted(true);
    planner->startGuidance();
    QPointer<RoutePlanner> alive(planner);
    connect(planner, &RoutePlanner::nextTargetChanged, this, [planner] { delete planner; });
    planner->updatePosition(fix(0.003, 0.001, 0));
    QVERIFY(!alive);
}

void TrackTargetTest::clearSuppressesIntermediateArrival()
{
    RoutePlanner planner;
    planner.m_result.m_route = intermediateRoute();
    planner.m_planning.targets.m_stops = {{0.003, 0}};
    planner.m_state = RoutePlanner::Ready;
    planner.setVoiceMuted(true);
    planner.startGuidance();
    bool cleared = false;
    int arrivals = 0;
    connect(&planner, &RoutePlanner::nextTargetChanged, this, [&] {
        if (!cleared) {
            cleared = true;
            planner.clear();
        }
    });
    connect(&planner, &RoutePlanner::intermediateArrived, this, [&] { ++arrivals; });
    planner.updatePosition(fix(0.003, 0.001, 0));
    QVERIFY(cleared);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QCOMPARE(arrivals, 0);
    QVERIFY(planner.navigation().isEmpty());
}

void TrackTargetTest::nestedFixSupersedesIntermediateArrival()
{
    RoutePlanner planner;
    planner.m_result.m_route = intermediateRoute();
    planner.m_planning.targets.m_stops = {{0.003, 0}};
    planner.m_state = RoutePlanner::Ready;
    planner.setVoiceMuted(true);
    planner.startGuidance();
    const auto nested = fix(0.003, 0.002, 0);
    bool updated = false;
    int arrivals = 0;
    connect(&planner, &RoutePlanner::nextTargetChanged, this, [&] {
        if (!updated) {
            updated = true;
            planner.updatePosition(nested);
        }
    });
    connect(&planner, &RoutePlanner::intermediateArrived, this, [&] { ++arrivals; });
    planner.updatePosition(fix(0.003, 0.001, 0));
    QVERIFY(updated);
    QCOMPARE(planner.m_progressSession.latestFix(), nested);
    QCOMPARE(arrivals, 0);
}

void TrackTargetTest::replacementSuppressesIntermediateArrival()
{
    RoutePlanner planner;
    planner.m_result.m_route = intermediateRoute();
    planner.m_planning.targets.m_stops = {{0.003, 0}};
    planner.m_state = RoutePlanner::Ready;
    planner.setVoiceMuted(true);
    planner.startGuidance();
    bool replaced = false;
    int arrivals = 0;
    connect(&planner, &RoutePlanner::nextTargetChanged, this, [&] {
        if (!replaced) {
            replaced = true;
            planner.setProfile(RouteProvider::aircraftProfile);
            planner.beginTo({0.02, 0.01}, fix(0, 0, 90));
        }
    });
    connect(&planner, &RoutePlanner::intermediateArrived, this, [&] { ++arrivals; });
    planner.updatePosition(fix(0.003, 0.001, 0));
    QVERIFY(replaced);
    QCOMPARE(arrivals, 0);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(0.01, 0.02));
}

void TrackTargetTest::deletionDuringPositionSpeech()
{
    auto *planner = new RoutePlanner;
    planner->m_result.m_route = intermediateRoute();
    planner->m_planning.targets.m_stops = {{0.003, 0}};
    planner->m_state = RoutePlanner::Ready;
    planner->startGuidance();
    QPointer<RoutePlanner> alive(planner);
    connect(planner, &RoutePlanner::speak, this, [planner](const QString &) { delete planner; });
    planner->updatePosition(fix(0.003, 0.001, 0));
    QVERIFY(!alive);
}
