#include "routing/calculation/RerouteDirectionPolicy.h"

#include <QDateTime>
#include <QGeoCoordinate>
#include <QtTest>

#include <cmath>

class RouteMovementDirectionTest : public QObject
{
    Q_OBJECT

private slots:
    void classifiesAgainstMovementAtTheNearestSegment();
    void requiresOppositionAtTheNextPointAndOneHundredMetresAhead();
    void rejectsMissingAndEmulatorBearings();
    void handlesShortRoutesAndAngularWrap();
};

static RouteProvider::Route eastboundRoute()
{
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.0005, 0}, {0.001, 0}, {0.002, 0}};
    return route;
}

static QGeoPositionInfo fixAt(double longitude, double latitude, double bearing)
{
    QGeoPositionInfo fix({latitude, longitude}, QDateTime::currentDateTimeUtc());
    if (std::isfinite(bearing))
        fix.setAttribute(QGeoPositionInfo::Direction, bearing);
    return fix;
}

void RouteMovementDirectionTest::classifiesAgainstMovementAtTheNearestSegment()
{
    auto route = eastboundRoute();
    QVERIFY(RerouteDirectionPolicy::isAgainstMovement(route, fixAt(0.00075, 0, 270)));
    QVERIFY(!RerouteDirectionPolicy::isAgainstMovement(route, fixAt(0.00075, 0, 90)));

    route.points = {{0, 0}, {0.0002, 0.001}, {0.0004, 0}, {0.0006, 0.001},
                    {0.0008, 0}, {0.001, 0.001}, {0.0012, 0}, {0.0014, 0.001},
                    {0.0016, 0}, {0.0018, 0.001}, {0.002, 0}, {0.0022, 0.001},
                    {0.0024, 0}, {0.0026, 0.001}, {0.0028, 0}, {0.003, 0.001},
                    {0.0032, 0}, {0.0034, 0.001}};
    QVERIFY(!RerouteDirectionPolicy::isAgainstMovement(route, fixAt(0.002, 0, 270)));
}

void RouteMovementDirectionTest::requiresOppositionAtTheNextPointAndOneHundredMetresAhead()
{
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.001, 0}};
    QVERIFY(RerouteDirectionPolicy::isAgainstMovement(route, fixAt(0.0001, 0, 270)));
    route.points = {{0, 0}, {0.0004, 0}, {-0.001, 0}};
    QVERIFY(!RerouteDirectionPolicy::isAgainstMovement(route, fixAt(0.0001, 0, 270)));
}

void RouteMovementDirectionTest::rejectsMissingAndEmulatorBearings()
{
    const auto route = eastboundRoute();
    QVERIFY(!RerouteDirectionPolicy::isAgainstMovement(route, fixAt(0.00025, 0, NAN)));
    QVERIFY(!RerouteDirectionPolicy::isAgainstMovement(route, fixAt(0.00025, 0, 90)));
}

void RouteMovementDirectionTest::handlesShortRoutesAndAngularWrap()
{
    RouteProvider::Route route;
    QVERIFY(!RerouteDirectionPolicy::isAgainstMovement(route, fixAt(0, 0, 270)));
    route.points = {{0, 0}};
    QVERIFY(!RerouteDirectionPolicy::isAgainstMovement(route, fixAt(0, 0, 270)));
    route.points = {{0, 0}, {0.001, 0}};
    QVERIFY(RerouteDirectionPolicy::isAgainstMovement(route, fixAt(0.0005, 0, 359)));
}

QTEST_GUILESS_MAIN(RouteMovementDirectionTest)
#include "RouteMovementDirectionTest.moc"
