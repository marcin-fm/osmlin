#include <OsmAndCore/QtExtensions.h>
#include "MapMarkerTest.h"

#include "places/MapMarkers.h"
#include "settings/ApplicationProfiles.h"
#include "map/MapSession.h"
#include "location/MapLocation.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"

#include <QDateTime>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

using namespace MapViewTestSupport;

void MapMarkerTest::markerSideWidgetBackend()
{
    const QTemporaryDir directory;
    QSettings settings(directory.filePath("profiles.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MapMarkers markers(directory.filePath("markers.json"));
    QVERIFY(markers.sideMarkers().isEmpty());
    QVERIFY(markers.sideMarkerDistance(0, {24, 56}, 0).isEmpty());
    QVERIFY(markers.add("First", {24, 56}));
    QVERIFY(markers.add("Second", {25, 56}));
    QCOMPARE(markers.sideMarkers().size(), 2);
    QCOMPARE(markers.sideMarkers().first().toMap().value("name").toString(), QStringLiteral("Second"));
    QVERIFY(!markers.sideMarkerDistance(0, {24, 56}, 0).isEmpty());
    const auto now = QDateTime::currentMSecsSinceEpoch();
    QVERIFY(markers.sideMarkerEta(0, {24, 56}, 0, now).isEmpty());
    QVERIFY(markers.sideMarkerEta(0, {24, 56}, qQNaN(), now).isEmpty());
    QVERIFY(markers.sideMarkerEta(2, {24, 56}, 10, now).isEmpty());
    const int distance = int(QGeoCoordinate(56, 24).distanceTo(QGeoCoordinate(56, 25)));
    QCOMPARE(markers.sideMarkerEta(0, {24, 56}, 10, now),
             QLocale().toString(QDateTime::fromMSecsSinceEpoch(now + (distance / 10) * 1000).time(), QLocale::ShortFormat));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QVERIFY(std::isnan(location.averageSpeed(now)));
    source->report({24, 56}, 1, 20, -1, 0);
    source->report({24, 56}, 2, 20, -1, 10);
    QCOMPARE(location.averageSpeed(QDateTime::currentMSecsSinceEpoch()), 5.0);
    QVERIFY(std::isnan(location.averageSpeed(QDateTime::currentMSecsSinceEpoch() + 31 * 60 * 1000)));
    QVERIFY(markers.sideMarkerDistance(2, {24, 56}, 0).isEmpty());
    QVERIFY(markers.setPassed(0, true));
    QCOMPARE(markers.sideMarkers().size(), 1);
    QVERIFY(profiles.setMarkerWidgetOption("side_marker_1", "click", "location"));
    QVERIFY(!profiles.setMarkerWidgetOption("side_marker_1", "click", "invalid"));
    QVERIFY(!profiles.setMarkerWidgetOption("battery", "click", "location"));
    const auto option = [&profiles] {
        for (const auto &item : profiles.widgets()) {
            const auto widget = item.toMap();
            if (widget.value("id") == "side_marker_1")
                return widget.value("markerClick").toString();
        }
        return QString();
    };
    QCOMPARE(option(), QStringLiteral("location"));
    QVERIFY(profiles.setAvailable("car", true));
    profiles.setActive("car");
    QCOMPARE(option(), QStringLiteral("switch"));
    QVERIFY(profiles.setMarkerWidgetOption("side_marker_1", "click", "location"));
    QCOMPARE(option(), QStringLiteral("location"));
    profiles.resetWidgets();
    QCOMPARE(option(), QStringLiteral("switch"));
    profiles.setActive("default");
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(option(), QStringLiteral("location"));
}

static void openSideMarker(QQmlApplicationEngine &engine, ApplicationProfiles &profiles,
                           MapMarkers &markers, QQuickWindow *&window, MapView *&map)
{
    QVERIFY(markers.add("Target", {24.16, 56.93}));
    QVERIFY(profiles.setWidgetVisible("side_marker_1", true));
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("markers"), QVariant::fromValue(&markers)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    map = window->findChild<MapView *>();
    QVERIFY(map);
}

void MapMarkerTest::markerSideWidgetTouch()
{
    const QTemporaryDir directory;
    QSettings settings(directory.filePath("profiles.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MapMarkers markers(directory.filePath("markers.json"));
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;
    openSideMarker(engine, profiles, markers, window, map);
    if (QTest::currentTestFailed())
        return;
    MapSession session(*map, settings, &profiles);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    const auto item = [window] { return sceneItem(window->contentItem(), QStringLiteral("mapWidget-side_marker_1")); };
    QTRY_VERIFY(item() && item()->isVisible());
    QVERIFY(item()->property("text").toString().contains("Target"));
    QSignalSpy widgetChanges(&profiles, &ApplicationProfiles::widgetsChanged);
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(item());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(item()->property("text").toString().contains("ETA"));
    QCOMPARE(widgetChanges.size(), 1);
    QVERIFY(item()->property("text").toString().contains("—"));
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(item()->property("text").toString().contains("Target"));
    QCOMPARE(widgetChanges.size(), 2);
    QVERIFY(profiles.setMarkerWidgetOption("side_marker_1", "click", "location"));
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.16, 56.93)).length() < 0.00001);
    saveScreenshot(window, QStringLiteral("phone-marker-widget.png"));

    // The second marker delegate is hidden when only one marker exists. Its
    // visible zero-height panel still contributes a margin to the next panel.
    QVERIFY(profiles.setWidgetVisible("side_marker_1", false));
    QVERIFY(profiles.setWidgetVisible("side_marker_2", true));
    QVERIFY(profiles.setWidgetVisible("plain_time", true));
    const auto second = [window] { return sceneItem(window->contentItem(), QStringLiteral("mapWidget-side_marker_2")); };
    const auto clock = [window] { return sceneItem(window->contentItem(), QStringLiteral("mapWidget-plain_time")); };
    QTRY_VERIFY(second() && !second()->isVisible() && second()->parentItem()->isVisible());
    QTRY_COMPARE(second()->parentItem()->height(), 0.0);
    QTRY_VERIFY(clock() && clock()->isVisible());
    auto *anchors = second()->parentItem()->property("anchors").value<QObject *>();
    QVERIFY(anchors);
    const qreal margin = anchors->property("topMargin").toReal();
    QVERIFY(margin > 0);
    const auto stableClock = [&] {
        qreal previous = clock()->mapToScene(QPointF()).y();
        int consecutive = 0;
        return QTest::qWaitFor([&] {
            const qreal current = clock()->mapToScene(QPointF()).y();
            consecutive = current == previous ? consecutive + 1 : 0;
            previous = current;
            return consecutive >= 3;
        }, 5000);
    };
    QVERIFY(stableClock());
    const qreal withEmptyPanel = clock()->mapToScene(QPointF()).y();
    QVERIFY(profiles.setWidgetVisible("side_marker_2", false));
    QTRY_VERIFY(!second() || !second()->parentItem()->isVisible());
    QTRY_COMPARE(clock()->mapToScene(QPointF()).y(), withEmptyPanel - margin);
    QVERIFY(stableClock());
    QCOMPARE(clock()->mapToScene(QPointF()).y(), withEmptyPanel - margin);
}
