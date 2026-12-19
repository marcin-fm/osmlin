#include "map/gestures/PinchActivationPolicy.h"

#include <QtTest>

class PinchActivationPolicyTest : public QObject
{
    Q_OBJECT
private slots:
    void activatesAtPolicyBoundaries();
    void retainsActivationAcrossMoves();
    void honorsNorthUpAndResetSemantics();
};

void PinchActivationPolicyTest::activatesAtPolicyBoundaries()
{
    PinchActivationPolicy::State state;
    state.update(0.15, 5, false);
    QVERIFY(!state.zooming);
    QVERIFY(state.rotating);

    state.reset();
    state.update(0.1501, 15, false);
    QVERIFY(state.zooming);
    QVERIFY(state.rotating);
    state.reset();
    state.update(0.6, 19.99, false);
    QVERIFY(state.zooming);
    QVERIFY(!state.rotating);
    state.update(0.6, 20, false);
    QVERIFY(state.rotating);
    state.reset();
    state.update(1.5, 39.99, false);
    QVERIFY(!state.rotating);
    state.update(1.5, 40, false);
    QVERIFY(state.rotating);
}

void PinchActivationPolicyTest::retainsActivationAcrossMoves()
{
    PinchActivationPolicy::State state;
    state.update(0.2, 0, false);
    QVERIFY(state.zooming);
    state.update(0, 0, false);
    QVERIFY(state.zooming);
    state.update(0, 15, false);
    QVERIFY(state.rotating);
    state.update(0, 0, true);
    QVERIFY(state.rotating);
}

void PinchActivationPolicyTest::honorsNorthUpAndResetSemantics()
{
    PinchActivationPolicy::State state;
    state.reset(); // Successful Begin resets both latches.
    state.update(0, 40, true);
    QVERIFY(!state.rotating);
    state.update(0, 5, false);
    QVERIFY(state.rotating);

    // A failed Begin does not call reset; the previous latches remain.
    state.update(0, 0, false);
    QVERIFY(state.rotating);
    QVERIFY(!state.zooming);
    state.update(0.2, 0, false);
    state.reset();
    QVERIFY(!state.zooming);
    QVERIFY(!state.rotating);
}

QTEST_APPLESS_MAIN(PinchActivationPolicyTest)
#include "PinchActivationPolicyTest.moc"
