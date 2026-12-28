#include "routing/RouteSimulation.h"

#include <QDate>
#include <QTime>
#include <QTimeZone>
#include <QtTest>

class RouteSimulationTest final : public QObject {
    Q_OBJECT

private slots:
    void previewsRouteWithSimulatedFixes();
    void waitsAtSignalAndClearsStopOnRestart();
    void enrichesTimedGpxFixes();
    void calculatesTimedGpxIntervals();
};

void RouteSimulationTest::enrichesTimedGpxFixes()
{
    const QDateTime time(QDate(2026, 12, 13), QTime(12, 0), QTimeZone::UTC);
    const QGeoCoordinate start(56.9, 24.15);
    const QGeoPositionInfo previous(start, time);
    QGeoPositionInfo fix(start.atDistanceAndAzimuth(100, 90), time.addSecs(10));

    const auto enriched = RouteSimulation::prepareTimedGpxFix(fix, &previous, nullptr, 2);
    QVERIFY(qAbs(enriched.fix.attribute(QGeoPositionInfo::GroundSpeed) - 20) < 0.1);
    QVERIFY(qAbs(enriched.fix.attribute(QGeoPositionInfo::Direction) - 90) < 0.1);
    QCOMPARE(enriched.fix.attribute(QGeoPositionInfo::HorizontalAccuracy), 5);
    QCOMPARE(enriched.fix.timestamp(), time.addSecs(10));
    QCOMPARE(enriched.intervalMs, 1500);
    QVERIFY(!fix.hasAttribute(QGeoPositionInfo::GroundSpeed));

    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 7);
    fix.setAttribute(QGeoPositionInfo::Direction, 12);
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 9);
    const auto retained = RouteSimulation::prepareTimedGpxFix(fix, &previous, nullptr, 8);
    QCOMPARE(retained.fix.attribute(QGeoPositionInfo::GroundSpeed), 7);
    QCOMPARE(retained.fix.attribute(QGeoPositionInfo::Direction), 12);
    QCOMPARE(retained.fix.attribute(QGeoPositionInfo::HorizontalAccuracy), 9);

    QGeoPositionInfo close(start.atDistanceAndAzimuth(2, 90), time);
    const auto stationary = RouteSimulation::prepareTimedGpxFix(close, &previous, nullptr, 1);
    QVERIFY(!stationary.fix.hasAttribute(QGeoPositionInfo::GroundSpeed));
    QVERIFY(!stationary.fix.hasAttribute(QGeoPositionInfo::Direction));
    const auto noPrevious = RouteSimulation::prepareTimedGpxFix(close, nullptr, nullptr, 1);
    QVERIFY(!noPrevious.fix.hasAttribute(QGeoPositionInfo::GroundSpeed));
    QVERIFY(!noPrevious.fix.hasAttribute(QGeoPositionInfo::Direction));

    QGeoPositionInfo reversed(start.atDistanceAndAzimuth(100, 90), time.addSecs(-10));
    const auto backwards = RouteSimulation::prepareTimedGpxFix(reversed, &previous, nullptr, 2);
    QVERIFY(qAbs(backwards.fix.attribute(QGeoPositionInfo::GroundSpeed) - 20) < 0.1);

    const QGeoPositionInfo invalidPrevious(start, {});
    const QGeoPositionInfo moved(start.atDistanceAndAzimuth(100, 90), time);
    const auto missingPreviousTime = RouteSimulation::prepareTimedGpxFix(moved, &invalidPrevious, nullptr, 2);
    QVERIFY(!missingPreviousTime.fix.hasAttribute(QGeoPositionInfo::GroundSpeed));
    QVERIFY(missingPreviousTime.fix.hasAttribute(QGeoPositionInfo::Direction));
    QVERIFY(qAbs(missingPreviousTime.fix.attribute(QGeoPositionInfo::Direction) - 90) < 0.1);
}

void RouteSimulationTest::calculatesTimedGpxIntervals()
{
    const QDateTime time(QDate(2026, 12, 13), QTime(12, 0), QTimeZone::UTC);
    const QGeoCoordinate coordinate(56.9, 24.15);
    const QGeoPositionInfo fix(coordinate, time);
    const QGeoPositionInfo same(coordinate, time);
    const QGeoPositionInfo earlier(coordinate, time.addSecs(-4));
    const QGeoPositionInfo distant(coordinate, time.addDays(2));
    const QGeoPositionInfo invalid(coordinate, {});

    QCOMPARE(RouteSimulation::prepareTimedGpxFix(fix, nullptr, &same, 1).intervalMs, 1);
    QCOMPARE(RouteSimulation::prepareTimedGpxFix(fix, nullptr, &earlier, 1).intervalMs, 4000);
    QCOMPARE(RouteSimulation::prepareTimedGpxFix(fix, nullptr, &distant, 1).intervalMs, 86400000);
    QCOMPARE(RouteSimulation::prepareTimedGpxFix(fix, nullptr, &invalid, 1).intervalMs, 1500);
    QCOMPARE(RouteSimulation::prepareTimedGpxFix(invalid, nullptr, &same, 1).intervalMs, 1500);
    QCOMPARE(RouteSimulation::prepareTimedGpxFix(fix, nullptr, nullptr, 1).intervalMs, 1500);
}

namespace {
struct PreviewJourney
{
    const QGeoCoordinate start{56.9, 24.15};
    const QGeoCoordinate middle = start.atDistanceAndAzimuth(120, 90);
    const QGeoCoordinate end = middle.atDistanceAndAzimuth(10, 0);
    static QPointF point(const QGeoCoordinate &coordinate) {
        return QPointF(coordinate.longitude(), coordinate.latitude());
    }
    const QDateTime time{QDate(2026, 12, 13), QTime(12, 0), QTimeZone::UTC};
    RouteSimulation preview;
    QGeoPositionInfo advanceToEnd(const QGeoCoordinate &endpoint) {
        QGeoPositionInfo fix;
        for (int i = 0; i < 10 && fix.coordinate() != endpoint; ++i)
            fix = preview.next(time);
        return fix;
    }
};
}

void RouteSimulationTest::previewsRouteWithSimulatedFixes()
{
    PreviewJourney journey;
    QVERIFY(!journey.preview.next(journey.time).isValid());
    journey.preview.start({journey.point(journey.start), journey.point(journey.start),
                           journey.point(journey.middle), journey.point(journey.end)});
    const auto first = journey.preview.next(journey.time);
    QCOMPARE(first.coordinate(), journey.start);
    QCOMPARE(first.attribute(QGeoPositionInfo::GroundSpeed), 0);
    const auto second = journey.preview.next(journey.time.addMSecs(RouteSimulation::intervalMs));
    QVERIFY(qAbs(second.coordinate().distanceTo(journey.start) - 60) < 0.1);
    QVERIFY(qAbs(second.attribute(QGeoPositionInfo::Direction) - 90) < 0.1);
    QVERIFY(qAbs(second.attribute(QGeoPositionInfo::GroundSpeed) - 40) < 0.1);
    QCOMPARE(second.attribute(QGeoPositionInfo::HorizontalAccuracy), 5);
    QCOMPARE(journey.preview.next(journey.time).coordinate(), journey.middle);
    QCOMPARE(journey.preview.next(journey.time).coordinate(), journey.end);
    QVERIFY(!journey.preview.next(journey.time).isValid());

    journey.preview.start({journey.point(journey.start),
                           journey.point(journey.middle), journey.point(journey.end)},
                          RouteSimulation::FixedSpeed, 36);
    QCOMPARE(journey.preview.next(journey.time).coordinate(), journey.start);
    const auto fixed = journey.preview.next(journey.time);
    QVERIFY(qAbs(fixed.coordinate().distanceTo(journey.start) - 15) < 0.1);
    QVERIFY(qAbs(fixed.attribute(QGeoPositionInfo::GroundSpeed) - 10) < 0.1);

    journey.preview.start({journey.point(journey.start), journey.point(journey.start),
                           journey.point(journey.middle), journey.point(journey.end)},
                          RouteSimulation::Realistic, 50, {1, 8, 3});
    QCOMPARE(journey.preview.next(journey.time).coordinate(), journey.start);
    const auto realistic = journey.preview.next(journey.time);
    QVERIFY(qAbs(realistic.coordinate().distanceTo(journey.start) - 12) < 0.1);
    QVERIFY(qAbs(realistic.attribute(QGeoPositionInfo::GroundSpeed) - 8) < 0.1);
}

void RouteSimulationTest::waitsAtSignalAndClearsStopOnRestart()
{
    PreviewJourney journey;
    // Realistic simulation stops for five further ticks at a traffic signal.
    journey.preview.start({journey.point(journey.start), journey.point(journey.end)},
                          RouteSimulation::Realistic, 50, {100}, {1});
    QCOMPARE(journey.preview.next(journey.time).coordinate(), journey.start);
    const auto light = journey.advanceToEnd(journey.end);
    QCOMPARE(light.coordinate(), journey.end);
    QCOMPARE(light.attribute(QGeoPositionInfo::GroundSpeed), 0);
    QVERIFY(!light.hasAttribute(QGeoPositionInfo::Direction));
    for (int i = 0; i < 5; ++i) {
        const auto stopped = journey.preview.next(journey.time);
        QCOMPARE(stopped.coordinate(), journey.end);
        QCOMPARE(stopped.attribute(QGeoPositionInfo::GroundSpeed), 0);
    }
    QVERIFY(!journey.preview.next(journey.time).isValid());

    journey.preview.start({journey.point(journey.start), journey.point(journey.end)},
                          RouteSimulation::FastPreview, 50, {}, {1});
    journey.preview.next(journey.time);
    const auto fast = journey.advanceToEnd(journey.end);
    QCOMPARE(fast.coordinate(), journey.end);
    QVERIFY(fast.attribute(QGeoPositionInfo::GroundSpeed) > 0);
    QVERIFY(!journey.preview.next(journey.time).isValid());

    journey.preview.start({journey.point(journey.start), journey.point(journey.end)},
                          RouteSimulation::Realistic, 50, {100}, {1});
    QCOMPARE(journey.preview.next(journey.time).coordinate(), journey.start);
    const auto beforeRestart = journey.advanceToEnd(journey.end);
    QCOMPARE(beforeRestart.coordinate(), journey.end);
    QCOMPARE(beforeRestart.attribute(QGeoPositionInfo::GroundSpeed), 0);
    const auto held = journey.preview.next(journey.time);
    QCOMPARE(held.coordinate(), journey.end);
    QCOMPARE(held.attribute(QGeoPositionInfo::GroundSpeed), 0);
    // Restart clears a pending stop, even when the new route is empty.
    journey.preview.start({}, RouteSimulation::Realistic);
    QVERIFY(!journey.preview.next(journey.time).isValid());
    // A nonempty restart immediately emits its new starting point.
    journey.preview.start({journey.point(journey.middle), journey.point(journey.end)},
                          RouteSimulation::Realistic);
    QCOMPARE(journey.preview.next(journey.time).coordinate(), journey.middle);
}

QTEST_APPLESS_MAIN(RouteSimulationTest)
#include "RouteSimulationTest.moc"
