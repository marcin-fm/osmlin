#include "map/orientation/AutomaticBearingPolicy.h"

#include <QtTest>

#include <limits>

class AutomaticBearingPolicyTest : public QObject
{
    Q_OBJECT

private slots:
    void appliesModeSpecificZeroPolicy();
    void rejectsNonFiniteBearingsAndAzimuths();
    void comparesAcrossNorthUsingShortestAngularDistance();
    void rotatesOnlyBeyondStrictFiveDegreeThreshold();
};

void AutomaticBearingPolicyTest::appliesModeSpecificZeroPolicy()
{
    QVERIFY(!AutomaticBearingPolicy::shouldRotate(0, 10, false));
    QVERIFY(AutomaticBearingPolicy::shouldRotate(0, 10, true));
    QVERIFY(!AutomaticBearingPolicy::shouldRotate(0, 0, true));
}

void AutomaticBearingPolicyTest::rejectsNonFiniteBearingsAndAzimuths()
{
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    const auto infinity = std::numeric_limits<double>::infinity();

    QVERIFY(!AutomaticBearingPolicy::shouldRotate(nan, 20, true));
    QVERIFY(!AutomaticBearingPolicy::shouldRotate(infinity, 20, true));
    QVERIFY(!AutomaticBearingPolicy::shouldRotate(20, nan, true));
    QVERIFY(!AutomaticBearingPolicy::shouldRotate(20, infinity, true));
}

void AutomaticBearingPolicyTest::comparesAcrossNorthUsingShortestAngularDistance()
{
    QVERIFY(AutomaticBearingPolicy::shouldRotate(359, 5, true));
    QVERIFY(!AutomaticBearingPolicy::shouldRotate(1, 359, true));
    QVERIFY(!AutomaticBearingPolicy::shouldRotate(355, 0, true));
    QVERIFY(AutomaticBearingPolicy::shouldRotate(354, 0, true));
}

void AutomaticBearingPolicyTest::rotatesOnlyBeyondStrictFiveDegreeThreshold()
{
    QVERIFY(!AutomaticBearingPolicy::shouldRotate(5, 0, true));
    QVERIFY(!AutomaticBearingPolicy::shouldRotate(-5, 0, true));
    QVERIFY(!AutomaticBearingPolicy::shouldRotate(365, 0, true));
    QVERIFY(AutomaticBearingPolicy::shouldRotate(5.0001, 0, true));
    QVERIFY(AutomaticBearingPolicy::shouldRotate(-5.0001, 0, true));
}

QTEST_APPLESS_MAIN(AutomaticBearingPolicyTest)

#include "AutomaticBearingPolicyTest.moc"
