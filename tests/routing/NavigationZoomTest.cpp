#include "routing/NavigationZoom.h"

#include <QTest>

#include <cmath>
#include <limits>

class NavigationZoomTest : public QObject
{
    Q_OBJECT

private slots:
    void minimumSpeedAndNonFiniteInputs();
    void distanceUsesFilteredMiddleSpeedAndScale();
    void maneuverFocusAndMinimumDistance();
    void resetRestoresInitialFilteringState();
};

void NavigationZoomTest::minimumSpeedAndNonFiniteInputs()
{
    NavigationZoom zoom;
    QVERIFY(!zoom.lookAhead(7.0 / 3.6, NavigationZoom::farthest, {}));
    QVERIFY(!zoom.lookAhead(std::numeric_limits<double>::quiet_NaN(), NavigationZoom::farthest, {}));
    QVERIFY(!zoom.lookAhead(std::numeric_limits<double>::infinity(), NavigationZoom::farthest, {}));

    // Android AutoZoomBySpeedHelper uses MIN_AUTO_ZOOM_SPEED = 7 / 3.6f
    // and rejects speed < threshold.
    const double justAboveThreshold = std::nextafter(7.0 / 3.6, 10.0);
    QVERIFY(zoom.lookAhead(justAboveThreshold, NavigationZoom::farthest, {}));
}

void NavigationZoomTest::distanceUsesFilteredMiddleSpeedAndScale()
{
    NavigationZoom zoom;
    QVERIFY(!zoom.lookAhead(10.0, NavigationZoom::farthest, {}));
    QCOMPARE(*zoom.lookAhead(20.0, NavigationZoom::farthest, {}), 450.0);
    QCOMPARE(*zoom.lookAhead(30.0, NavigationZoom::farthest, {}), 900.0);
    QVERIFY(!zoom.lookAhead(20.0, NavigationZoom::farthest, {}));

    zoom.reset();
    QVERIFY(!zoom.lookAhead(10.0, NavigationZoom::far, {}));
    QCOMPARE(*zoom.lookAhead(20.0, NavigationZoom::far, {}), 321.42857142857144);

    zoom.reset();
    QVERIFY(!zoom.lookAhead(10.0, NavigationZoom::close, {}));
    QCOMPARE(*zoom.lookAhead(20.0, NavigationZoom::close, {}), 225.0);
}

void NavigationZoomTest::maneuverFocusAndMinimumDistance()
{
    NavigationZoom zoom;
    QVERIFY(!zoom.lookAhead(10.0, NavigationZoom::farthest, {}));
    QCOMPARE(*zoom.lookAhead(20.0, NavigationZoom::farthest, NavigationZoom::Maneuver{3, 300.0}), 400.0);
    // Once focused, retain the same turn even when its distance is beyond the
    // nominal look-ahead distance; this mirrors Android's nextTurnInFocus rule.
    QCOMPARE(*zoom.lookAhead(30.0, NavigationZoom::farthest, NavigationZoom::Maneuver{3, 1200.0}), 1200.0);
    // A different turn is selected only when it is nearer than the nominal distance.
    QCOMPARE(*zoom.lookAhead(40.0, NavigationZoom::farthest, NavigationZoom::Maneuver{4, 1000.0}), 1000.0);

    zoom.reset();
    QVERIFY(!zoom.lookAhead(10.0, NavigationZoom::close, {}));
    QCOMPARE(*zoom.lookAhead(20.0, NavigationZoom::close, NavigationZoom::Maneuver{1, 10.0}), 50.0);

    zoom.reset();
    QVERIFY(!zoom.lookAhead(10.0, NavigationZoom::farthest, {}));
    QCOMPARE(*zoom.lookAhead(20.0, NavigationZoom::farthest, NavigationZoom::Maneuver{1, 100.0}), 400.0);
}

void NavigationZoomTest::resetRestoresInitialFilteringState()
{
    NavigationZoom zoom;
    QVERIFY(!zoom.lookAhead(10.0, NavigationZoom::farthest, {}));
    QVERIFY(zoom.lookAhead(20.0, NavigationZoom::farthest, {}));
    zoom.reset();
    QVERIFY(!zoom.lookAhead(20.0, NavigationZoom::farthest, {}));
    QCOMPARE(*zoom.lookAhead(30.0, NavigationZoom::farthest, {}), 900.0);
}

QTEST_APPLESS_MAIN(NavigationZoomTest)
#include "NavigationZoomTest.moc"
