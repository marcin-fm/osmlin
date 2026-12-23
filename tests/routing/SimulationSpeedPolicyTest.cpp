#include "routing/calculation/SimulationSpeedPolicy.h"

#include <QtTest>

#include <cmath>

class SimulationSpeedPolicyTest : public QObject
{
    Q_OBJECT

private slots:
    void derivesAndBoundsEachEdgeSpeed();
    void fallsBackForMissingOrInvalidTravelTime();
    void returnsNoSpeedsForRoutesWithoutEdges();
};

static QList<QPointF> routePoints()
{
    return {{0, 0}, {0.001, 0}, {0.002, 0}, {0.003, 0}};
}

void SimulationSpeedPolicyTest::derivesAndBoundsEachEdgeSpeed()
{
    const auto speeds = SimulationSpeedPolicy::edgeSpeeds(routePoints(), {5, 10, 0},
                                                          {12.0, 30.0}, 7.0);
    QCOMPARE(speeds.size(), 3);
    QVERIFY(std::abs(speeds.at(0) - 12.0) < 0.1); // The posted cap wins.
    QVERIFY(std::abs(speeds.at(1) - 11.1) < 0.2); // Timed route speed is retained.
    QCOMPARE(speeds.at(2), 7.0); // Missing time uses profile fallback.
}

void SimulationSpeedPolicyTest::fallsBackForMissingOrInvalidTravelTime()
{
    const auto speeds = SimulationSpeedPolicy::edgeSpeeds(routePoints(), {-1, 10}, {}, 8.0);
    QCOMPARE(speeds.size(), 3);
    QCOMPARE(speeds.first(), 8.0);
    QVERIFY(std::abs(speeds.at(1) - 11.119) < 0.02);
    QCOMPARE(speeds.last(), 8.0);
}

void SimulationSpeedPolicyTest::returnsNoSpeedsForRoutesWithoutEdges()
{
    QVERIFY(SimulationSpeedPolicy::edgeSpeeds({}, {}, {}, 9.0).isEmpty());
    QVERIFY(SimulationSpeedPolicy::edgeSpeeds({{0, 0}}, {}, {}, 9.0).isEmpty());
}

QTEST_GUILESS_MAIN(SimulationSpeedPolicyTest)
#include "SimulationSpeedPolicyTest.moc"
