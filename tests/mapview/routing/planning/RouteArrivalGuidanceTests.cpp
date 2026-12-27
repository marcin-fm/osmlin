#include "RoutePlannerPublicationTest.h"

#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"

#include <QPointer>
#include <QtTest>

void RoutePlannerPublicationTest::routePlannerArrivalGuidanceChangedClear()
{
    const QPointF start(0, 0), destination(2, 1);
    const QGeoPositionInfo fix(QGeoCoordinate(start.y(), start.x()), QDateTime::currentDateTimeUtc());
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner.beginThrough({start, destination}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.updatePosition(fix);
    QVERIFY(planner.guiding());
    QVERIFY(!planner.arrivalPending());
    QSignalSpy arrivals(&planner, &RoutePlanner::arrivalPendingChanged);
    int observed = 0;
    bool observedPaused = false;
    connect(&planner, &RoutePlanner::guidanceChanged, &planner, [&] {
        if (observed++ == 0) {
            observedPaused = planner.guidancePaused();
            planner.clear();
        }
    });

    QVERIFY(planner.quickActionRemoveNext());
    QVERIFY(observed > 0);
    QVERIFY(observedPaused);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.hasDestination());
    QVERIFY(!planner.guiding());
    QVERIFY(!planner.guidancePaused());
    QVERIFY(!planner.arrivalPending());
    QCOMPARE(arrivals.size(), 0);
}

void RoutePlannerPublicationTest::routePlannerArrivalGuidanceChangedReplacement()
{
    const QPointF start(0, 0), destination(2, 1), replacement(4, 2);
    const QGeoPositionInfo fix(QGeoCoordinate(start.y(), start.x()), QDateTime::currentDateTimeUtc());
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner.beginThrough({start, destination}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.updatePosition(fix);
    QVERIFY(planner.guiding());
    QVERIFY(!planner.arrivalPending());
    QSignalSpy arrivals(&planner, &RoutePlanner::arrivalPendingChanged);
    int observed = 0;
    bool replaced = false;
    bool observedPaused = false;
    connect(&planner, &RoutePlanner::guidanceChanged, &planner, [&] {
        if (observed++ == 0) {
            observedPaused = planner.guidancePaused();
            replaced = planner.beginThrough({start, replacement});
        }
    });

    QVERIFY(planner.quickActionRemoveNext());
    QVERIFY(observed > 0);
    QVERIFY(observedPaused);
    QVERIFY(replaced);
    QVERIFY(!planner.arrivalPending());
    QCOMPARE(arrivals.size(), 0);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points().last(), replacement);
    QVERIFY(!planner.arrivalPending());
    QCOMPARE(arrivals.size(), 0);
}

void RoutePlannerPublicationTest::routePlannerArrivalGuidanceChangedDeletion()
{
    const QPointF start(0, 0), destination(2, 1);
    const QGeoPositionInfo fix(QGeoCoordinate(start.y(), start.x()), QDateTime::currentDateTimeUtc());
    auto *planner = new RoutePlanner;
    planner->setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner->beginThrough({start, destination}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    planner->updatePosition(fix);
    QVERIFY(planner->guiding());
    QVERIFY(!planner->arrivalPending());
    QPointer<RoutePlanner> alive(planner);
    int observed = 0;
    int arrivals = 0;
    bool observedPaused = false;
    connect(planner, &RoutePlanner::arrivalPendingChanged, this, [&] { ++arrivals; });
    connect(planner, &RoutePlanner::guidanceChanged, this, [&] {
        ++observed;
        observedPaused = planner->guidancePaused();
        delete planner;
    });

    QVERIFY(planner->quickActionRemoveNext());
    QCOMPARE(observed, 1);
    QVERIFY(observedPaused);
    QVERIFY(alive.isNull());
    QCOMPARE(arrivals, 0);
}

void RoutePlannerPublicationTest::routePlannerArrivalGuidanceChangedOrdinary()
{
    const QPointF start(0, 0), destination(2, 1);
    const QGeoPositionInfo fix(QGeoCoordinate(start.y(), start.x()), QDateTime::currentDateTimeUtc());
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner.beginThrough({start, destination}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.updatePosition(fix);
    QVERIFY(planner.guiding());
    QVERIFY(!planner.arrivalPending());
    QSignalSpy guidance(&planner, &RoutePlanner::guidanceChanged);
    QSignalSpy arrivals(&planner, &RoutePlanner::arrivalPendingChanged);

    QVERIFY(planner.quickActionRemoveNext());
    QCOMPARE(guidance.size(), 1);
    QVERIFY(!planner.guiding());
    QVERIFY(planner.guidancePaused());
    QVERIFY(planner.arrivalPending());
    QCOMPARE(arrivals.size(), 1);
}

void RoutePlannerPublicationTest::routePlannerQuickActionStopRemovalUsesCallbackFix()
{
    const QPointF start(0, 0), stop(1, 0), destination(2, 1);
    const QGeoPositionInfo first(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    const QGeoPositionInfo updated(QGeoCoordinate(0.1, 0.1), QDateTime::currentDateTimeUtc());
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner.beginThrough({start, stop, destination}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.updatePosition(first);
    QVERIFY(planner.guiding());
    planner.pauseGuidance();
    QStringList events;
    connect(&planner, &RoutePlanner::stopsChanged, &planner, [&] {
        events.append(QStringLiteral("stops"));
        QCOMPARE(planner.stops().size(), 0);
        planner.updatePosition(updated);
    });
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (planner.state() != RoutePlanner::Ready)
            events.append(QStringLiteral("calculation"));
    });

    QVERIFY(planner.quickActionRemoveNext());
    QCOMPARE(events, (QStringList{QStringLiteral("stops"), QStringLiteral("calculation")}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points().first(), QPointF(0.1, 0.1));
    QVERIFY(planner.guidancePaused());
}
