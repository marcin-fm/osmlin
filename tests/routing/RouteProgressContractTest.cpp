#include "routing/RouteProgress.h"

#include <QDateTime>
#include <QGeoPositionInfo>
#include <QtTest>

class RouteProgressContractTest : public QObject
{
    Q_OBJECT

private slots:
    void associatesIntermediateDirections();
    void preservesForwardGuidanceProgressUntilReset();
    void measuresDistanceToFollowingTurn();
};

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
QTEST_GUILESS_MAIN(RouteProgressContractTest)
#include "RouteProgressContractTest.moc"
