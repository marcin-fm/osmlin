#include "map/gestures/TwoFingerGesturePolicy.h"

#include <QtTest>

Q_DECLARE_METATYPE(TwoFingerGesturePolicy::Mode)

namespace {

QPointF pointAtDegrees(qreal degrees)
{
    constexpr qreal radius = 100;
    const qreal radians = qDegreesToRadians(degrees);
    return {radius * std::cos(radians), radius * std::sin(radians)};
}

} // namespace

class TwoFingerGesturePolicyTest : public QObject
{
    Q_OBJECT
private slots:
    void classifiesPendingGestures_data();
    void classifiesPendingGestures();
    void keepsLatchedModes();
};

void TwoFingerGesturePolicyTest::classifiesPendingGestures_data()
{
    using TwoFingerGesturePolicy::Mode;
    QTest::addColumn<QPointF>("firstStart");
    QTest::addColumn<QPointF>("secondStart");
    QTest::addColumn<QPointF>("first");
    QTest::addColumn<QPointF>("second");
    QTest::addColumn<Mode>("expected");

    QTest::newRow("vertical-motion-selects-tilt")
        << QPointF(0, 0) << QPointF(100, 0) << QPointF(0, 11) << QPointF(100, 11) << Mode::Tilt;
    QTest::newRow("scale-change-selects-transform")
        << QPointF(0, 0) << QPointF(100, 0) << QPointF(0, 0) << QPointF(105, 0) << Mode::Transform;
    QTest::newRow("scale-change-3.99-percent-remains-pending")
        << QPointF(0, 0) << QPointF(100, 0) << QPointF(0, 0) << QPointF(103.99, 0) << Mode::Pending;
    QTest::newRow("scale-change-4.01-percent-selects-transform")
        << QPointF(0, 0) << QPointF(100, 0) << QPointF(0, 0) << QPointF(104.01, 0) << Mode::Transform;
    QTest::newRow("zero-initial-distance-remains-pending")
        << QPointF(0, 0) << QPointF(0, 0) << QPointF(0, 20) << QPointF(0, 20) << Mode::Pending;
    QTest::newRow("ten-pixel-vertical-motion-remains-pending")
        << QPointF(0, 0) << QPointF(100, 0) << QPointF(0, 10) << QPointF(100, 10) << Mode::Pending;

    QTest::newRow("rotation-3.99-degrees-remains-pending")
        << QPointF(0, 0) << QPointF(100, 0) << QPointF(0, 0)
        << pointAtDegrees(3.99) << Mode::Pending;
    QTest::newRow("rotation-4.01-degrees-selects-transform")
        << QPointF(0, 0) << QPointF(100, 0) << QPointF(0, 0)
        << pointAtDegrees(4.01) << Mode::Transform;
    QTest::newRow("wrapped-rotation-4.01-degrees-selects-transform")
        << QPointF(0, 0) << pointAtDegrees(179.0) << QPointF(0, 0)
        << pointAtDegrees(-176.99) << Mode::Transform;
    QTest::newRow("wrapped-rotation-3.99-degrees-remains-pending")
        << QPointF(0, 0) << pointAtDegrees(179.0) << QPointF(0, 0)
        << pointAtDegrees(-177.01) << Mode::Pending;

    QTest::newRow("start-angle-19.99-degrees-allows-tilt")
        << QPointF(0, 0) << pointAtDegrees(19.99) << QPointF(0, 11)
        << pointAtDegrees(19.99) + QPointF(0, 11) << Mode::Tilt;
    QTest::newRow("start-angle-20.01-degrees-selects-transform")
        << QPointF(0, 0) << pointAtDegrees(20.01) << QPointF(0, 11)
        << pointAtDegrees(20.01) + QPointF(0, 11) << Mode::Transform;

    QTest::newRow("first-finger-reaches-horizontal-limit")
        << QPointF(0, 0) << QPointF(100, 0) << QPointF(40, 11) << QPointF(139, 11) << Mode::Transform;
    QTest::newRow("second-finger-reaches-horizontal-limit")
        << QPointF(0, 0) << QPointF(100, 0) << QPointF(39, 11) << QPointF(140, 11) << Mode::Transform;
    QTest::newRow("scale-change-overrides-vertical-tilt")
        << QPointF(0, 0) << QPointF(100, 0) << QPointF(0, 11) << QPointF(105, 11) << Mode::Transform;

    // Keep rotation below four degrees so only the difference in travel decides tilt.
    QTest::newRow("vertical-travel-differs-by-39-pixels")
        << QPointF(0, 0) << QPointF(600, 0) << QPointF(0, 11) << QPointF(600, 50) << Mode::Tilt;
    QTest::newRow("vertical-travel-differs-by-40-pixels")
        << QPointF(0, 0) << QPointF(600, 0) << QPointF(0, 11) << QPointF(600, 51) << Mode::Pending;
    QTest::newRow("opposite-vertical-directions-select-transform")
        << QPointF(0, 0) << QPointF(100, 0) << QPointF(0, 11) << QPointF(100, -11)
        << Mode::Transform;
}

void TwoFingerGesturePolicyTest::classifiesPendingGestures()
{
    QFETCH(QPointF, firstStart);
    QFETCH(QPointF, secondStart);
    QFETCH(QPointF, first);
    QFETCH(QPointF, second);
    QFETCH(TwoFingerGesturePolicy::Mode, expected);

    QCOMPARE(TwoFingerGesturePolicy::classify(
                 TwoFingerGesturePolicy::Mode::Pending, firstStart, secondStart, first, second),
             expected);
}

void TwoFingerGesturePolicyTest::keepsLatchedModes()
{
    using TwoFingerGesturePolicy::Mode;
    const QPointF firstStart(0, 0);
    const QPointF secondStart(100, 0);
    QCOMPARE(TwoFingerGesturePolicy::classify(
                 Mode::Tilt, firstStart, secondStart, {0, 0}, {110, 0}), Mode::Tilt);
    QCOMPARE(TwoFingerGesturePolicy::classify(
                 Mode::Transform, firstStart, secondStart, {0, 0}, {100, 0}), Mode::Transform);
}

QTEST_APPLESS_MAIN(TwoFingerGesturePolicyTest)
#include "TwoFingerGesturePolicyTest.moc"
