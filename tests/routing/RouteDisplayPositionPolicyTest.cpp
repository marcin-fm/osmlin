#include "routing/presentation/RouteDisplayPositionPolicy.h"

#include <QDateTime>
#include <QTimeZone>
#include <QtTest>

class RouteDisplayPositionPolicyTest : public QObject
{
    Q_OBJECT

private slots:
    void snapsInsideProfileAndAccuracyTolerance();
    void leavesFixAtAndBeyondLiteralTolerance();
    void rejectsInvalidFixAndRouteEdges();
    void suppressesProjectionForInactiveProgress();
    void reportsOnlySuccessfulProjection();
};

static RouteProvider::Route straightRoute()
{
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.01, 0}};
    return route;
}

static QGeoPositionInfo fixAtLatitude(double latitude)
{
    return {{latitude, 0.005}, QDateTime::fromMSecsSinceEpoch(1234, QTimeZone::UTC)};
}

static QGeoPositionInfo fixAtDistance(double metres)
{
    return {QGeoCoordinate(0, 0.005).atDistanceAndAzimuth(metres, 0),
            QDateTime::fromMSecsSinceEpoch(1234, QTimeZone::UTC)};
}

void RouteDisplayPositionPolicyTest::snapsInsideProfileAndAccuracyTolerance()
{
    const auto route = straightRoute();

    auto fastFix = fixAtLatitude(0.0003);
    fastFix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    const auto fast = RouteDisplayPositionPolicy::snappedPosition(fastFix, route, 0, true);
    QVERIFY(fast);
    QCOMPARE(fast->coordinate().latitude(), 0.0);
    QCOMPARE(fast->timestamp().toMSecsSinceEpoch(), 1234);
    QCOMPARE(fast->attribute(QGeoPositionInfo::HorizontalAccuracy), 10.0);

    auto standardFix = fixAtLatitude(0.0001);
    standardFix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    QVERIFY(RouteDisplayPositionPolicy::snappedPosition(standardFix, route, 0, false));
}

void RouteDisplayPositionPolicyTest::leavesFixAtAndBeyondLiteralTolerance()
{
    const auto route = straightRoute();
    auto standardFix = fixAtDistance(20);
    standardFix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    QVERIFY(!RouteDisplayPositionPolicy::snappedPosition(standardFix, route, 0, false));
    standardFix.setCoordinate(fixAtDistance(19.9).coordinate());
    QVERIFY(RouteDisplayPositionPolicy::snappedPosition(standardFix, route, 0, false));
    standardFix.setCoordinate(fixAtDistance(20.1).coordinate());
    QVERIFY(!RouteDisplayPositionPolicy::snappedPosition(standardFix, route, 0, false));

    auto noAccuracyFix = fixAtDistance(59);
    QVERIFY(RouteDisplayPositionPolicy::snappedPosition(noAccuracyFix, route, 0, true));
    noAccuracyFix.setCoordinate(fixAtDistance(60.1).coordinate());
    QVERIFY(!RouteDisplayPositionPolicy::snappedPosition(noAccuracyFix, route, 0, true));
}

void RouteDisplayPositionPolicyTest::rejectsInvalidFixAndRouteEdges()
{
    const auto route = straightRoute();
    const QGeoPositionInfo invalid;
    QVERIFY(!RouteDisplayPositionPolicy::snappedPosition(invalid, route, 0, true));
    const auto fix = fixAtLatitude(0.0001);
    QVERIFY(!RouteDisplayPositionPolicy::snappedPosition(fix, route, -1, true));
    QVERIFY(!RouteDisplayPositionPolicy::snappedPosition(fix, route, 1, true));

    auto invalidCoordinate = fix;
    invalidCoordinate.setCoordinate({});
    QVERIFY(!RouteDisplayPositionPolicy::snappedPosition(invalidCoordinate, route, 0, true));

    QGeoPositionInfo invalidTimestamp({0.0001, 0.005}, {});
    QVERIFY(!invalidTimestamp.isValid());
    const auto snappedWithoutTimestamp = RouteDisplayPositionPolicy::snappedPosition(
        invalidTimestamp, route, 0, true);
    QVERIFY(snappedWithoutTimestamp);
    QCOMPARE(snappedWithoutTimestamp->coordinate().latitude(), 0.0);
}

void RouteDisplayPositionPolicyTest::suppressesProjectionForInactiveProgress()
{
    const auto route = straightRoute();
    const auto fix = fixAtLatitude(0.0001);
    RouteProgress::Update progress;
    progress.matchedEdge = 0;
    bool snapped = true;
    QCOMPARE(RouteDisplayPositionPolicy::displayPosition(fix, route, nullptr, true, false, true, &snapped), fix);
    QVERIFY(!snapped);
    snapped = true;
    QCOMPARE(RouteDisplayPositionPolicy::displayPosition(fix, route, &progress, false, false, true, &snapped), fix);
    QVERIFY(!snapped);
    snapped = true;
    QCOMPARE(RouteDisplayPositionPolicy::displayPosition(fix, route, &progress, true, true, true, &snapped), fix);
    QVERIFY(!snapped);
    progress.offRoute = true;
    snapped = true;
    QCOMPARE(RouteDisplayPositionPolicy::displayPosition(fix, route, &progress, true, false, true, &snapped), fix);
    QVERIFY(!snapped);
}

void RouteDisplayPositionPolicyTest::reportsOnlySuccessfulProjection()
{
    const auto route = straightRoute();
    const auto fix = fixAtLatitude(0.0003);
    RouteProgress::Update progress;
    progress.matchedEdge = 0;
    bool snapped = true;
    QCOMPARE(RouteDisplayPositionPolicy::displayPosition(fix, route, &progress, true, false, false, &snapped), fix);
    QVERIFY(!snapped);
    const auto projected = RouteDisplayPositionPolicy::displayPosition(fix, route, &progress, true, false, true, &snapped);
    QVERIFY(snapped);
    QCOMPARE(projected.coordinate().latitude(), 0.0);
    QCOMPARE(projected.timestamp(), fix.timestamp());
    progress.matchedEdge = -1;
    QCOMPARE(RouteDisplayPositionPolicy::displayPosition(fix, route, &progress, true, false, true, &snapped), fix);
    QVERIFY(!snapped);
    QCOMPARE(RouteDisplayPositionPolicy::displayPosition(fix, route, &progress, true, false, true, nullptr), fix);
}

QTEST_GUILESS_MAIN(RouteDisplayPositionPolicyTest)
#include "RouteDisplayPositionPolicyTest.moc"
