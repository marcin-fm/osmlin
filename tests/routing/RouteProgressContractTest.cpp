#include "routing/RouteProgress.h"
#include "routing/progress/RouteProgressSession.h"

#include <QDateTime>
#include <QGeoPositionInfo>
#include <QtTest>
#include <cmath>
#include <QTimeZone>

class RouteProgressContractTest : public QObject
{
    Q_OBJECT

private slots:
    void associatesIntermediateDirections();
    void ordersStopsSharingTheLastTurn();
    void preservesForwardGuidanceProgressUntilReset();
    void tracksTurnAroundThresholdCorrectionAndTimestampRollback();
    void measuresDistanceToFollowingTurn();
    void measuresGeometryAtStartAndAgainstDeviationLimit();
    void advancesGeometryAlongRouteAndArrives();
    void estimatesTunnelTurnGeometry();
    void estimatesTunnelBoundaryGeometry();
    void keepsMeasuredAndEstimatedProgressSeparate();
    void resetsSessionWithoutInvalidatingReferences();
    void couplesRerouteBaseToMatcherStops();
};

static RouteProvider::Route geometryRoute()
{
    RouteProvider::Route route{
        {{0, 0}, {0.003, 0}, {0.003, 0.003}},
        {{{0, 0}, QStringLiteral("Head east"), 334, 0},
         {{0.003, 0}, QStringLiteral("Turn left"), 334, 1}}};
    route.stopIndices = {1};
    route.edgeTimes = {60, 300};
    return route;
}

static QGeoPositionInfo geometryFix(double lon, double lat, double bearing,
                                    const QDateTime &timestamp = QDateTime::currentDateTimeUtc())
{
    QGeoPositionInfo result({lat, lon}, timestamp);
    result.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    result.setAttribute(QGeoPositionInfo::Direction, bearing);
    return result;
}

static QGeoPositionInfo tunnelFix()
{
    QGeoPositionInfo result({0.0009, 0, 25}, QDateTime::fromSecsSinceEpoch(1, QTimeZone::UTC));
    result.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
    result.setAttribute(QGeoPositionInfo::Direction, 0);
    return result;
}

void RouteProgressContractTest::keepsMeasuredAndEstimatedProgressSeparate()
{
    const auto route = geometryRoute();
    RouteProgressSession session;
    session.initialize(route, {});
    const auto measured = geometryFix(0.001, 0, 90);
    const auto estimated = geometryFix(0.003, 0.003, 0);
    session.advance(measured, false, route, 12, 0);
    const auto measuredRemaining = session.measured().remaining;
    const auto measuredNode = session.measured().currentNode;
    session.advance(estimated, true, route, 12, 0);
    QCOMPARE(session.latestFix(), measured);
    QCOMPARE(session.progressFix(), estimated);
    QCOMPARE(session.measured().remaining, measuredRemaining);
    QCOMPARE(session.measured().currentNode, measuredNode);
    QVERIFY(!session.latest().arrived);
    QVERIFY(!session.latest().turnAround);
    RouteProgressSession control;
    control.initialize(route, {});
    control.advance(measured, false, route, 12, 0);
    const auto next = geometryFix(0.0015, 0, 90);
    session.advance(next, false, route, 12, 0);
    control.advance(next, false, route, 12, 0);
    QCOMPARE(session.measured().remaining, control.measured().remaining);
    QCOMPARE(session.measured().currentNode, control.measured().currentNode);
}

void RouteProgressContractTest::resetsSessionWithoutInvalidatingReferences()
{
    const auto route = geometryRoute();
    RouteProgressSession session;
    session.initialize(route, {});
    const auto measured = geometryFix(0.001, 0, 90);
    const auto estimated = geometryFix(0.002, 0, 90);
    const auto &live = session.advance(measured, false, route, 12, 0);
    const auto *address = &live;
    session.advance(estimated, true, route, 12, 0);
    QCOMPARE(&session.latest(), address);
    QVERIFY(live.remaining != session.measured().remaining);
    session.reroute(route, {}, 0);
    QCOMPARE(&session.latest(), address);
    QCOMPARE(live.remaining, 0.0);
    QCOMPARE(session.latestFix(), measured);
    QCOMPARE(session.progressFix(), estimated);
    session.advance(session.latestFix(), false, route, 12, 0);
    QCOMPARE(session.progressFix(), measured);
    QCOMPARE(session.latestFix(), measured);
    session.acceptFix(estimated);
    QCOMPARE(session.latestFix(), estimated);
    QCOMPARE(session.progressFix(), measured);
    session.initialize(route, {});
    QCOMPARE(&session.latest(), address);
    QVERIFY(!session.latestFix().isValid());
    QVERIFY(!session.progressFix().isValid());
    QCOMPARE(session.measured().remaining, 0.0);
}

void RouteProgressContractTest::couplesRerouteBaseToMatcherStops()
{
    const auto route = geometryRoute();
    const QList<QPointF> stops{{1, 1}, {2, 2}, {3, 3}};
    RouteProgressSession session;
    session.initialize(route, stops);
    session.beginGuidance();
    QCOMPARE(session.passed(), 0);

    session.reroute(route, stops, 1);
    QCOMPARE(session.passed(), 0);
    QCOMPARE(session.matcherStopCount(stops), 2);
    QCOMPARE(session.remainingStops(stops), (QList<QPointF>{{1, 1}, {2, 2}, {3, 3}}));
    session.beginGuidance();
    QCOMPARE(session.passed(), 1);
    QCOMPARE(session.remainingStops(stops), (QList<QPointF>{{2, 2}, {3, 3}}));

    session.observeStops(0, true, false);
    session.observeStops(0, false, true);
    QCOMPARE(session.passed(), 1);
    session.observeStops(1, false, false);
    QCOMPARE(session.passed(), 2);
    session.observeStops(0, false, false);
    QCOMPARE(session.passed(), 2);
    session.resetStops();
    QCOMPARE(session.passed(), 0);
}

void RouteProgressContractTest::associatesIntermediateDirections()
{
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.001, 0}, {0.002, 0}, {0.003, 0},
                    {0.004, 0}, {0.005, 0}, {0.006, 0}};
    route.steps = {{route.points.at(0), QStringLiteral("Start"), 0, 0, QStringLiteral("C")},
                   {route.points.at(2), QStringLiteral("Left"), 0, 2, QStringLiteral("TL")},
                   {route.points.at(5), QStringLiteral("Right"), 0, 5, QStringLiteral("TR")}};
    route.stopIndices = {1, 3, 4};
    // The first stop is within 50 m of the turn, despite a different point index.
    const QList<QPointF> stops{{0.0017, 0}, {0.003, 0}, {0.0047, 0}};
    const auto associated = RouteProvider::associateIntermediateDirections(route, stops);
    QVERIFY(associated.has_value());
    QCOMPARE(associated->stopDirections, (QList<qsizetype>{1, 2, 3}));
    QCOMPARE(associated->directions.size(), 4);
    QCOMPARE(associated->directions.at(1).turn, QStringLiteral("TL"));
    QCOMPARE(associated->directions.at(2).turn, QStringLiteral("C"));
    QCOMPARE(associated->directions.at(2).pointIndex, 3);
    QCOMPARE(associated->directions.at(3).turn, QStringLiteral("TR"));
    QCOMPARE(route.steps.size(), 3);
    QCOMPARE(route.stopIndices, (QList<qsizetype>{1, 3, 4}));

    // Test the threshold independently of geodesic floating point roundoff.
    QVERIFY(!RouteProvider::shouldSplitIntermediateDirection(2, 1, 50.0));
    QVERIFY(RouteProvider::shouldSplitIntermediateDirection(2, 1, 50.001));
    QVERIFY(!RouteProvider::shouldSplitIntermediateDirection(1, 1, 100.0));
    const QGeoCoordinate turn(0, 0.002);
    const auto atThreshold = turn.atDistanceAndAzimuth(50, 270);
    route.stopIndices = {1};
    const auto threshold = RouteProvider::associateIntermediateDirections(
        route, {{atThreshold.longitude(), atThreshold.latitude()}});
    QVERIFY(threshold.has_value());
    QVERIFY(threshold->directions.at(threshold->stopDirections.first()).pointIndex >= 1);
    const auto beyond = turn.atDistanceAndAzimuth(50.1, 270);
    const auto split = RouteProvider::associateIntermediateDirections(route, {{beyond.longitude(), beyond.latitude()}});
    QVERIFY(split.has_value());
    QCOMPARE(split->directions.at(split->stopDirections.first()).pointIndex, 1);
    QCOMPARE(split->directions.at(split->stopDirections.first()).turn, QStringLiteral("C"));

    route.stopIndices = {5, 6};
    const auto trailing = RouteProvider::associateIntermediateDirections(route, {route.points.at(5), route.points.at(6)});
    QVERIFY(trailing.has_value());
    QCOMPARE(trailing->stopDirections, (QList<qsizetype>{2, 3}));
    QCOMPARE(trailing->directions.at(3).pointIndex, 6);
    route.stopIndices = {4, 3};
    QVERIFY(!RouteProvider::associateIntermediateDirections(route, {route.points.at(4), route.points.at(3)}));
    QVERIFY(!RouteProvider::associateIntermediateDirections(route, {route.points.at(4)}));
}

void RouteProgressContractTest::ordersStopsSharingTheLastTurn()
{
    // Both stops are within 50 m of the same last turn: retain distinct,
    // ordered associations instead of appending the second behind the turn.
    RouteProvider::Route shared;
    shared.points = {{0, 0}, {0.0007, 0}, {0.0008, 0}, {0.001, 0}, {0.002, 0}};
    shared.steps = {{shared.points.at(3), QStringLiteral("Left"), 0, 3, QStringLiteral("TL")}};
    shared.stopIndices = {1, 2};
    const auto close = RouteProvider::associateIntermediateDirections(shared, {shared.points.at(1), shared.points.at(2)});
    QVERIFY(close);
    QCOMPARE(close->stopDirections, (QList<qsizetype>{0, 1}));
    QCOMPARE(close->directions.at(0).pointIndex, 1);
    QCOMPARE(close->directions.at(1).pointIndex, 3);
    shared.stopIndices = {1, 1};
    const auto coincident = RouteProvider::associateIntermediateDirections(shared, {shared.points.at(1), shared.points.at(1)});
    QVERIFY(coincident);
    QCOMPARE(coincident->stopDirections, (QList<qsizetype>{0, 1}));
    QCOMPARE(coincident->directions.at(0).pointIndex, 1);
    QCOMPARE(coincident->directions.at(1).pointIndex, 3);
    shared.stopIndices = {3, 3};
    const auto atTurn = RouteProvider::associateIntermediateDirections(shared, {shared.points.at(3), shared.points.at(3)});
    QVERIFY(atTurn);
    QCOMPARE(atTurn->stopDirections, (QList<qsizetype>{0, 1}));
    QCOMPARE(atTurn->directions.at(0).pointIndex, 3);
    QCOMPARE(atTurn->directions.at(1).pointIndex, 3);
    for (const auto *result : {&*close, &*coincident, &*atTurn}) {
        for (qsizetype i = 1; i < result->directions.size(); ++i)
            QVERIFY(result->directions.at(i - 1).pointIndex <= result->directions.at(i).pointIndex);
    }
}

void RouteProgressContractTest::preservesForwardGuidanceProgressUntilReset()
{
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.001, 0}, {0.001, 0}, {0.002, 0}, {0.003, 0}, {0.004, 0}};
    route.steps = {{route.points.at(1), QStringLiteral("Left"), 0, 1, QStringLiteral("TL")},
                   {route.points.at(2), QStringLiteral("Right"), 0, 2, QStringLiteral("TR")},
                   {route.points.at(3), QStringLiteral("Skip"), 0, 3, QStringLiteral("C"), true},
                   {route.points.at(4), QStringLiteral("Left"), 0, 4, QStringLiteral("TL")}};
    route.stopIndices = {4};
    RouteProgress tracker;
    tracker.reset(route, {route.points.at(4)});
    const auto timestamp = QDateTime::currentDateTimeUtc();
    const QGeoPositionInfo start(QGeoCoordinate(0, 0), timestamp);
    const auto first = tracker.advance(start, route, 12);
    QCOMPARE(first.guidanceStep, 0);
    QCOMPARE(first.guidanceFollowingDistance, 0);
    QCOMPARE(first.guidanceFollowingStep, -1);
    QCOMPARE(first.followingStep, -1);
    const QGeoPositionInfo forward(QGeoCoordinate(0, 0.002), timestamp.addSecs(1));
    const auto progressed = tracker.advance(forward, route, 12);
    QCOMPARE(progressed.guidanceStep, 3);
    const auto backwards = tracker.advance(start, route, 12);
    QCOMPARE(backwards.guidanceStep, 3);
    tracker.reset(route, {route.points.at(4)});
    QCOMPARE(tracker.advance(start, route, 12).guidanceStep, 0);
}

void RouteProgressContractTest::tracksTurnAroundThresholdCorrectionAndTimestampRollback()
{
    const auto route = geometryRoute();
    RouteProgress progress;
    progress.reset(route);
    const auto start = QDateTime::fromMSecsSinceEpoch(1'000'000, QTimeZone::UTC);
    const auto reportOpposite = [&](qint64 elapsedMs) {
        return progress.advance(geometryFix(0.001, 0, 270, start.addMSecs(elapsedMs)), route, 12);
    };

    QVERIFY(!reportOpposite(0).turnAround);
    QVERIFY(!reportOpposite(10'000).turnAround);
    QVERIFY(reportOpposite(10'001).turnAround);

    const auto corrected = progress.advance(geometryFix(0.001, 0, 89, start.addMSecs(11'000)), route, 12);
    QVERIFY(!corrected.turnAround);
    QVERIFY(!reportOpposite(12'000).turnAround);
    QVERIFY(!reportOpposite(22'000).turnAround);
    QVERIFY(reportOpposite(22'001).turnAround);

    // Roll back before the current interval began at 12 seconds.
    QVERIFY(!reportOpposite(9'000).turnAround);
    QVERIFY(!reportOpposite(19'000).turnAround);
    QVERIFY(reportOpposite(19'001).turnAround);
}

void RouteProgressContractTest::measuresDistanceToFollowingTurn()
{
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.003, 0}, {0.003, 0.001}, {0.003, 0.003}, {0.001, 0.003}};
    route.steps = {
        {{0.003, 0}, QStringLiteral("Turn left"), 0, 1},
        {{0.003, 0}, QStringLiteral("Duplicate turn"), 0, 1},
        {{0.003, 0.001}, QStringLiteral("Keep straight"), 0, 2},
        {{0.003, 0.003}, QStringLiteral("Turn left again"), 0, 3}
    };
    route.steps[2].skipSpeech = true;
    RouteProgress progress;
    progress.reset(route);
    auto fix = [](double lon, double lat) {
        return QGeoPositionInfo({lat, lon}, QDateTime::currentDateTimeUtc());
    };

    const auto first = progress.advance(fix(0.001, 0), route, 12);
    QCOMPARE(first.spokenStep, 0);
    // The next speakable direction shares this point. Android does not
    // skip it to announce a later turn: its zero distance suppresses it.
    QCOMPARE(first.followingStep, -1);
    QCOMPARE(first.followingDistance, 0);
    route.steps[1].skipSpeech = true;
    RouteProgress withoutDuplicate;
    withoutDuplicate.reset(route);
    const auto following = withoutDuplicate.advance(fix(0.001, 0), route, 12);
    QCOMPARE(following.followingStep, 3);
    QVERIFY(following.followingDistance > 330 && following.followingDistance < 340);
    const auto second = progress.advance(fix(0.003, 0.002), route, 12);
    QCOMPARE(second.spokenStep, 3);
    QCOMPARE(second.followingStep, -1);
    QCOMPARE(second.followingDistance, 0);
}

void RouteProgressContractTest::measuresGeometryAtStartAndAgainstDeviationLimit()
{
    const auto route = geometryRoute();
    RouteProgress progress;
    progress.reset(route);

    // At the exact start currentNode remains zero even though the first edge
    // is matched, as in Android's routeIndex == currentRoute handling.
    const auto atStart = progress.advance(geometryFix(0, 0, 90), route, 12);
    QCOMPARE(atStart.currentNode, qsizetype(0));
    QCOMPARE(atStart.matchedEdge, qsizetype(0));

    // At node zero, deviation is measured from the first route point.
    const auto nearStart = progress.advance(geometryFix(0.00027, 0, 90), route, 12, 20);
    QCOMPARE(nearStart.currentNode, qsizetype(0));
    QVERIFY(nearStart.offRoute);
    const auto withinLimit = progress.advance(geometryFix(0.00027, 0, 90), route, 12, 40);
    QCOMPARE(withinLimit.currentNode, qsizetype(0));
    QVERIFY(!withinLimit.offRoute);
}

void RouteProgressContractTest::advancesGeometryAlongRouteAndArrives()
{
    const auto route = geometryRoute();
    RouteProgress progress;
    progress.reset(route);

    const auto start = progress.advance(geometryFix(0.001, 0, 90), route, 12, 20);
    QCOMPARE(start.currentNode, qsizetype(1));
    QCOMPARE(start.matchedEdge, qsizetype(0));
    QVERIFY(!start.offRoute);

    // Android's distance-to-point calculation starts at node 1, not at the
    // projected waypoint on edge 0.
    const QGeoCoordinate fixOnFirstEdge(0, 0.001);
    const QGeoCoordinate firstEdgeEnd(0, 0.003);
    const QGeoCoordinate waypointProjection(0, 0.0015);
    const int androidDistance = int(fixOnFirstEdge.distanceTo(firstEdgeEnd));
    const double projectedWaypointDistance = fixOnFirstEdge.distanceTo(waypointProjection);
    QVERIFY(androidDistance > 220 && androidDistance < 225);
    QVERIFY(projectedWaypointDistance > 55 && projectedWaypointDistance < 57);
    QVERIFY(androidDistance > projectedWaypointDistance + 160);
    QCOMPARE(start.instruction, QStringLiteral("Turn left"));
    QVERIFY(start.nextTurn > 210 && start.nextTurn < 230);
    QVERIFY(start.remaining > 550 && start.remaining < 570);
    QVERIFY(std::abs(start.remainingSeconds - 340) < 1);
    QCOMPARE(start.passedStops, 0);

    QVERIFY(progress.advance(geometryFix(0.001, -0.003, 90), route, 12).offRoute);
    progress.reset(route);
    QVERIFY(!progress.advance(geometryFix(0.001, -0.0005, 90), route, 12).offRoute);
    progress.reset(route);
    QVERIFY(progress.advance(geometryFix(0.001, -0.0005, 90), route, 12, 50).offRoute);
    progress.reset(route);
    QVERIFY(!progress.advance(geometryFix(0.001, -0.0005, 90), route, 12, 100).offRoute);

    progress.reset(route);
    progress.advance(geometryFix(0.001, 0, 90), route, 12);
    const auto afterTurn = progress.advance(geometryFix(0.003, 0.001, 0), route, 12);
    QCOMPARE(afterTurn.currentNode, qsizetype(2));
    QCOMPARE(afterTurn.matchedEdge, qsizetype(1));
    QVERIFY(afterTurn.instruction.isEmpty());
    QVERIFY(!afterTurn.offRoute);
    QVERIFY(!afterTurn.arrived);
    QVERIFY(afterTurn.remaining > 210 && afterTurn.remaining < 230);
    QVERIFY(std::abs(afterTurn.remainingSeconds - 200) < 1);
    QCOMPARE(afterTurn.passedStops, 1);

    const auto exactDestination = progress.advance(geometryFix(0.003, 0.003, 0), route, 12);
    QVERIFY(exactDestination.arrived);
    QCOMPARE(exactDestination.spokenDistance, 0.0);
}

void RouteProgressContractTest::estimatesTunnelTurnGeometry()
{
    // Android extrapolates the final tunnel segment, not the next road, and
    // stops once extrapolation reaches 100 metres.
    RouteProvider::Route turnRoute;
    turnRoute.points = {{0, 0}, {0, 0.001}, {0.003, 0.001}};
    turnRoute.alarms = {{RouteProvider::AlarmType::Tunnel, 0, 1}};
    RouteProgress turnProgress;
    turnProgress.reset(turnRoute);
    const auto fix = tunnelFix();
    const auto turnUpdate = turnProgress.advance(fix, turnRoute, 10);
    const auto exitEstimate = turnProgress.estimateInTunnel(fix, turnUpdate, turnRoute, 4000);
    QVERIFY(exitEstimate.isValid());
    QVERIFY(exitEstimate.coordinate().latitude() > 0.001);
    QVERIFY(std::abs(exitEstimate.coordinate().longitude()) < 0.00001);
    QVERIFY(!turnProgress.estimateInTunnel(fix, turnUpdate, turnRoute, 12'000).isValid());
}

void RouteProgressContractTest::estimatesTunnelBoundaryGeometry()
{
    RouteProvider::Route boundaryRoute;
    boundaryRoute.points = {{0, 0}, {0, 0.002}};
    boundaryRoute.alarms = {{RouteProvider::AlarmType::Tunnel, 0, 1}};
    RouteProgress boundaryProgress;
    boundaryProgress.reset(boundaryRoute);
    RouteProgress::Update boundaryUpdate;
    boundaryUpdate.matchedEdge = 0;
    boundaryUpdate.remaining = 100;
    const auto fix = tunnelFix();
    const auto atExit = boundaryProgress.estimateInTunnel(fix, boundaryUpdate, boundaryRoute, 10'000);
    QVERIFY(atExit.isValid());
    QVERIFY(atExit.coordinate().distanceTo(QGeoCoordinate(0.002, 0)) < 0.01);
    const auto beforeCutoff = boundaryProgress.estimateInTunnel(fix, boundaryUpdate, boundaryRoute, 19'999);
    QVERIFY(beforeCutoff.isValid());
    QVERIFY(!boundaryProgress.estimateInTunnel(fix, boundaryUpdate, boundaryRoute, 20'000).isValid());
    QVERIFY(!boundaryProgress.estimateInTunnel(fix, boundaryUpdate, boundaryRoute, 20'001).isValid());
    boundaryRoute.points.append(boundaryRoute.points.last());
    boundaryRoute.alarms = {{RouteProvider::AlarmType::Tunnel, 0, 2}};
    boundaryProgress.reset(boundaryRoute);
    QVERIFY(!boundaryProgress.estimateInTunnel(fix, boundaryUpdate, boundaryRoute, 11'000).isValid());
}
QTEST_GUILESS_MAIN(RouteProgressContractTest)
#include "RouteProgressContractTest.moc"
