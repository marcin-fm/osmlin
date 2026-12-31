#include "map/gestures/DoubleTapZoomPolicy.h"

#include <QtTest>

class DoubleTapZoomPolicyTest : public QObject
{
    Q_OBJECT
private slots:
    void distanceAndTiming();
    void dragScale();
};

void DoubleTapZoomPolicyTest::distanceAndTiming()
{
    using namespace DoubleTapZoomPolicy;
    const QPointF first(100.9, 100.9);
    QVERIFY(secondDown(first, {174.9, 100.1}, 75, 1000, 1300));
    QVERIFY(!secondDown(first, {175.0, 100.9}, 75, 1000, 1300));
    QVERIFY(!secondDown(first, {174.9, 100.9}, 75, 1000, 1301));
    QVERIFY(secondDown(first, {100.9, 100.9}, 75, 1000, 1000));
    QVERIFY(!startsDrag(first, {175.0, 100.9}, 75));
    QVERIFY(startsDrag(first, {176.0, 100.9}, 75));
    QVERIFY(!completesTap(first, {175.0, 100.9}, 75, 1000, 1499, 500));
    QVERIFY(completesTap(first, {174.0, 100.9}, 75, 1000, 1499, 500));
    QVERIFY(!completesTap(first, first, 75, 1000, 1500, 500));

    // At 1.5 physical pixels per logical pixel, the observed 10/11 logical
    // pixel offsets truncate to 15/16 physical pixels. Both fit this
    // illustrative 75 physical-pixel threshold, not a measured device value.
    const QPointF origin(150, 150);
    QVERIFY(secondDown(origin, {165, 150}, 75, 1000, 1100));
    QVERIFY(secondDown(origin, {166, 150}, 75, 1000, 1100));
}

void DoubleTapZoomPolicyTest::dragScale()
{
    using namespace DoubleTapZoomPolicy;
    QCOMPARE(logicalPhysicalDpi(96, 1.5), 144.0);
    QCOMPARE(logicalPhysicalDpi(96, 2), 192.0);
    QCOMPARE(logicalPhysicalDpi(0, 1), 160.0);
    // Window DPR can differ from screen DPR: positions and viewport use the
    // former; Qt's device-independent physical DPI uses the latter.
    QCOMPARE(dragZoom(QPointF(0, 500) * 2, QPointF(0, 560) * 2,
                      logicalPhysicalDpi(160, 1.5), 640 * 2), 1.0);
    QCOMPARE(dragZoom({0, 500}, {0, 620}, 240, 1280), 1.0);
    QCOMPARE(dragZoom({0, 500}, {0, 380}, 240, 1280), -1.0);
    QCOMPARE(dragZoom({0, 500}, {0, 576}, 240, 1280), 0.6375);
    QCOMPARE(dragZoom({0, 500}, {76, 500}, 240, 1280), 0.0);
    QCOMPARE(dragZoom({0, 500}, {0, 499}, 240, 1280), -0.0125);
    QCOMPARE(dragZoom({0, 500}, {0, 501}, 240, 1280), 0.0125);
}

QTEST_APPLESS_MAIN(DoubleTapZoomPolicyTest)
#include "DoubleTapZoomPolicyTest.moc"
