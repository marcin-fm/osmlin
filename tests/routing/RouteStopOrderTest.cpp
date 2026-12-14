#include "routing/ordering/RouteStopOrder.h"

#include <QtTest>

namespace
{
// The first twelve stops form a local minimum for segment reversals.
const QGeoCoordinate start(0.77, 0.44);
const QList<QPointF> localMinimum{
    {0.36, 0.58}, {0.58, 0.47}, {0.70, 0.46}, {0.61, 0.30},
    {0.26, 0.43}, {0.23, 0.24}, {0.00, 0.34}, {0.06, 0.65},
    {0.21, 0.59}, {0.28, 0.77}, {0.60, 0.89}, {0.81, 0.92}
};
}

class RouteStopOrderTest : public QObject
{
    Q_OBJECT
private slots:
    void roundedTieKeepsCurrentOrder();
    void twelveStopsUseExactFixedEndpointOrdering();
    void thirteenStopLocalMinimumRemainsUnchanged();
    void thirteenReversedStopsImprove();
};

void RouteStopOrderTest::roundedTieKeepsCurrentOrder()
{
    const QPointF destination(0.000005, 0);
    QList<QPointF> stops{{0.0000002, 0}, {0.0000001, 0}};
    const auto original = stops;
    QVERIFY(!RouteStopOrder::improve(stops, QGeoCoordinate(0, 0), destination));
    QCOMPARE(stops, original);
}

void RouteStopOrderTest::twelveStopsUseExactFixedEndpointOrdering()
{
    auto stops = localMinimum;
    QVERIFY(RouteStopOrder::improve(stops, start, {0.98, 0.95}));
    QCOMPARE(stops, (QList<QPointF>{
        {0.28, 0.77}, {0.21, 0.59}, {0.06, 0.65}, {0.00, 0.34},
        {0.23, 0.24}, {0.26, 0.43}, {0.36, 0.58}, {0.58, 0.47},
        {0.61, 0.30}, {0.70, 0.46}, {0.60, 0.89}, {0.81, 0.92}
    }));
}

void RouteStopOrderTest::thirteenStopLocalMinimumRemainsUnchanged()
{
    auto stops = localMinimum;
    stops.append(QPointF(0.98, 0.95));
    const auto original = stops;
    QVERIFY(!RouteStopOrder::improve(stops, start, {0.98, 0.43}));
    QCOMPARE(stops, original);
}

void RouteStopOrderTest::thirteenReversedStopsImprove()
{
    const QPointF destination(14, 0);
    QList<QPointF> stops;
    for (int x = 13; x >= 1; --x)
        stops.append(QPointF(x, 0));
    QVERIFY(RouteStopOrder::improve(stops, QGeoCoordinate(0, 0), destination));
    QCOMPARE(stops, (QList<QPointF>{
        {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0},
        {8, 0}, {9, 0}, {10, 0}, {11, 0}, {12, 0}, {13, 0}
    }));
}

QTEST_APPLESS_MAIN(RouteStopOrderTest)
#include "RouteStopOrderTest.moc"
