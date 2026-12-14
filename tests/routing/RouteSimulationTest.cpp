#include "routing/RouteSimulation.h"

#include <QDate>
#include <QTime>
#include <QTimeZone>
#include <QtTest>

class RouteSimulationTest final : public QObject {
    Q_OBJECT

private slots:
    void previewsRouteWithSimulatedFixes();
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

void RouteSimulationTest::previewsRouteWithSimulatedFixes()
{
    const QGeoCoordinate start(56.9, 24.15);
    const auto middle = start.atDistanceAndAzimuth(120, 90);
    const auto end = middle.atDistanceAndAzimuth(10, 0);
    const auto point = [](const QGeoCoordinate &coordinate) {
        return QPointF(coordinate.longitude(), coordinate.latitude());
    };
    const QDateTime time(QDate(2026, 12, 13), QTime(12, 0), QTimeZone::UTC);
    RouteSimulation preview;
    const auto advanceToEnd = [&](const QGeoCoordinate &endpoint) {
        QGeoPositionInfo fix;
        for (int i = 0; i < 10 && fix.coordinate() != endpoint; ++i)
            fix = preview.next(time);
        return fix;
    };
    QVERIFY(!preview.next(time).isValid());
    preview.start({point(start), point(start), point(middle), point(end)});
    const auto first = preview.next(time);
    QCOMPARE(first.coordinate(), start);
    QCOMPARE(first.attribute(QGeoPositionInfo::GroundSpeed), 0);
    const auto second = preview.next(time.addMSecs(RouteSimulation::intervalMs));
    QVERIFY(qAbs(second.coordinate().distanceTo(start) - 60) < 0.1);
    QVERIFY(qAbs(second.attribute(QGeoPositionInfo::Direction) - 90) < 0.1);
    QVERIFY(qAbs(second.attribute(QGeoPositionInfo::GroundSpeed) - 40) < 0.1);
    QCOMPARE(second.attribute(QGeoPositionInfo::HorizontalAccuracy), 5);
    QCOMPARE(preview.next(time).coordinate(), middle);
    QCOMPARE(preview.next(time).coordinate(), end);
    QVERIFY(!preview.next(time).isValid());

    preview.start({point(start), point(middle), point(end)}, RouteSimulation::FixedSpeed, 36);
    QCOMPARE(preview.next(time).coordinate(), start);
    const auto fixed = preview.next(time);
    QVERIFY(qAbs(fixed.coordinate().distanceTo(start) - 15) < 0.1);
    QVERIFY(qAbs(fixed.attribute(QGeoPositionInfo::GroundSpeed) - 10) < 0.1);

    preview.start({point(start), point(start), point(middle), point(end)},
                  RouteSimulation::Realistic, 50, {1, 8, 3});
    QCOMPARE(preview.next(time).coordinate(), start);
    const auto realistic = preview.next(time);
    QVERIFY(qAbs(realistic.coordinate().distanceTo(start) - 12) < 0.1);
    QVERIFY(qAbs(realistic.attribute(QGeoPositionInfo::GroundSpeed) - 8) < 0.1);

    // Realistic simulation stops for five further ticks at a traffic signal.
    preview.start({point(start), point(end)}, RouteSimulation::Realistic, 50, {100}, {1});
    QCOMPARE(preview.next(time).coordinate(), start);
    const auto light = advanceToEnd(end);
    QCOMPARE(light.coordinate(), end);
    QCOMPARE(light.attribute(QGeoPositionInfo::GroundSpeed), 0);
    QVERIFY(!light.hasAttribute(QGeoPositionInfo::Direction));
    for (int i = 0; i < 5; ++i) {
        const auto stopped = preview.next(time);
        QCOMPARE(stopped.coordinate(), end);
        QCOMPARE(stopped.attribute(QGeoPositionInfo::GroundSpeed), 0);
    }
    QVERIFY(!preview.next(time).isValid());
    preview.start({point(start), point(end)}, RouteSimulation::FastPreview, 50, {}, {1});
    preview.next(time);
    const auto fast = advanceToEnd(end);
    QCOMPARE(fast.coordinate(), end);
    QVERIFY(fast.attribute(QGeoPositionInfo::GroundSpeed) > 0);
    QVERIFY(!preview.next(time).isValid());
    preview.start({point(start), point(end)}, RouteSimulation::Realistic, 50, {100}, {1});
    QCOMPARE(preview.next(time).coordinate(), start);
    const auto beforeRestart = advanceToEnd(end);
    QCOMPARE(beforeRestart.coordinate(), end);
    QCOMPARE(beforeRestart.attribute(QGeoPositionInfo::GroundSpeed), 0);
    const auto held = preview.next(time);
    QCOMPARE(held.coordinate(), end);
    QCOMPARE(held.attribute(QGeoPositionInfo::GroundSpeed), 0);
    // Restart clears a pending stop, even when the new route is empty.
    preview.start({}, RouteSimulation::Realistic);
    QVERIFY(!preview.next(time).isValid());
    // A nonempty restart immediately emits its new starting point.
    preview.start({point(middle), point(end)}, RouteSimulation::Realistic);
    QCOMPARE(preview.next(time).coordinate(), middle);
}

QTEST_APPLESS_MAIN(RouteSimulationTest)
#include "RouteSimulationTest.moc"
