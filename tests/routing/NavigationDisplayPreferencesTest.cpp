#include "routing/options/NavigationDisplayPreferences.h"
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include <limits>

class NavigationDisplayPreferencesTest : public QObject
{
    Q_OBJECT
private slots:
    void defaultsAndFallback();
    void invalidSettings();
    void mutationsAndRoundtrip();
    void zoomHistory();
};

void NavigationDisplayPreferencesTest::defaultsAndFallback()
{
    NavigationDisplayPreferences prefs;
    QVERIFY(prefs.showArrivalTime("car"));
    QVERIFY(prefs.showIntermediateArrivalTime("car"));
    QVERIFY(prefs.snapToRoad("pedestrian"));
    QVERIFY(!prefs.snapToRoad("boat"));
    QCOMPARE(prefs.autoZoomScale("car"), 2);
    QCOMPARE(prefs.autoZoomScale("bicycle"), 0);
    QCOMPARE(prefs.autoFollowDelay("car", "custom"), 15);
    QCOMPARE(prefs.autoFollowDelay("pedestrian", "custom"), 0);
    QVERIFY(prefs.setArrivalDistance("car", "car", 3, nullptr));
    QVERIFY(prefs.setAlwaysShowSpeedLimit("car", "car", true, nullptr));
    QVERIFY(prefs.setSpeedLimitTolerance("car", "car", 8, -10, 20, nullptr, [] {}));
    QVERIFY(prefs.setAutoFollowDelay("car", "car", 30, nullptr));
    QCOMPARE(prefs.arrivalDistance("car", "custom"), 3);
    QCOMPARE(prefs.speedLimitTolerance("car", "custom"), 8.0);
    QVERIFY(prefs.alwaysShowSpeedLimit("car", "custom"));
    QCOMPARE(prefs.autoFollowDelay("car", "custom"), 15);
    QVERIFY(!prefs.setArrivalDistance("car", "custom", 3, nullptr));
}

void NavigationDisplayPreferencesTest::invalidSettings()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QSettings settings(dir.filePath("prefs.ini"), QSettings::IniFormat);
    settings.setValue("navigation/arrivalDistance/car", 4);
    settings.setValue("navigation/autoZoom/car", -1);
    settings.setValue("navigation/autoFollow/car", 35);
    settings.setValue("navigation/speedLimitTolerance/car", 21);
    NavigationDisplayPreferences prefs;
    prefs.load(settings);
    QCOMPARE(prefs.arrivalDistance("car", "car"), 1);
    QCOMPARE(prefs.autoZoomScale("car"), 2);
    QCOMPARE(prefs.autoFollowDelay("car", "car"), 15);
    QCOMPARE(prefs.speedLimitTolerance("car", "car"), 5.0);
    settings.setValue("navigation/speedLimitTolerance/car", 19);
    prefs.load(settings);
    QCOMPARE(prefs.speedLimitTolerance("car", "car"), 19.0);
}

void NavigationDisplayPreferencesTest::mutationsAndRoundtrip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QSettings settings(dir.filePath("prefs.ini"), QSettings::IniFormat);
    NavigationDisplayPreferences prefs;
    QVERIFY(prefs.setShowArrivalTime("car", false, &settings));
    QVERIFY(prefs.setShowIntermediateArrivalTime("car", false, &settings));
    QVERIFY(prefs.setSnapToRoad("car", false, &settings));
    QVERIFY(prefs.setArrivalDistance("car", "custom", 2, &settings));
    QVERIFY(prefs.setAlwaysShowSpeedLimit("car", "custom", true, &settings));
    QVERIFY(prefs.setAutoFollowDelay("car", "custom", 45, &settings));
    QVERIFY(!prefs.setAutoFollowDelay("car", "custom", 35, &settings));
    bool called = false;
    QVERIFY(prefs.setSpeedLimitTolerance("car", "custom", 100, -2, 10, &settings, [&] {
        QCOMPARE(prefs.speedLimitTolerance("car", "custom"), 5.0);
        called = true;
    }));
    QVERIFY(called);
    QVERIFY(!prefs.setSpeedLimitTolerance("car", "custom", std::numeric_limits<double>::quiet_NaN(), -2, 10, &settings, [] { QFAIL("unexpected callback"); }));
    NavigationDisplayPreferences restored;
    restored.load(settings);
    QVERIFY(!restored.showArrivalTime("car"));
    QVERIFY(!restored.showIntermediateArrivalTime("car"));
    QVERIFY(!restored.snapToRoad("car"));
    QCOMPARE(restored.arrivalDistance("car", "custom"), 2);
    QVERIFY(restored.alwaysShowSpeedLimit("car", "custom"));
    QCOMPARE(restored.autoFollowDelay("car", "custom"), 45);
    QCOMPARE(restored.speedLimitTolerance("car", "custom"), 10.0);
}

void NavigationDisplayPreferencesTest::zoomHistory()
{
    NavigationDisplayPreferences prefs;
    QVERIFY(prefs.setAutoZoomScale("car", 3, nullptr));
    QVERIFY(prefs.toggleAutoZoom("car", nullptr));
    QCOMPARE(prefs.autoZoomScale("car"), 0);
    QVERIFY(prefs.toggleAutoZoom("car", nullptr));
    QCOMPARE(prefs.autoZoomScale("car"), 3);
    QTemporaryDir dir;
    QSettings settings(dir.filePath("prefs.ini"), QSettings::IniFormat);
    QVERIFY(prefs.toggleAutoZoom("car", &settings));
    NavigationDisplayPreferences restored;
    restored.load(settings);
    QVERIFY(restored.toggleAutoZoom("car", &settings));
    QCOMPARE(restored.autoZoomScale("car"), 3);
    settings.setValue("navigation/autoZoomPrevious/car", 99);
    QVERIFY(restored.toggleAutoZoom("car", nullptr));
    QVERIFY(restored.toggleAutoZoom("car", &settings));
    QCOMPARE(restored.autoZoomScale("car"), 2);
}

QTEST_GUILESS_MAIN(NavigationDisplayPreferencesTest)
#include "NavigationDisplayPreferencesTest.moc"
