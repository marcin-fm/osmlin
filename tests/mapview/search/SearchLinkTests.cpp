#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "SearchMapWindow.h"
#include "desktop/GeoLink.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "routing/RoutePlanner.h"

#include <QDateTime>
#include <QGeoPositionInfo>
#include <QLineF>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;
using SearchTestSupport::SearchMapWindow;

static void checkExternalEntriesDrainInOrder()
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        QtObject {
            id: harness
            property string events: ""
            property bool restartLoading: false
            property var map: QtObject {
                property bool mapsLoading: true
                property string mapName: "map"
                function showLinkedPlace(location, zoom) { harness.events += "map:" + zoom + ";" }
            }
            property var layers: QtObject {
                function clear() { harness.events += "clear;" }
            }
            property var panel: QtObject {
                function dismiss() { harness.events += "dismiss;" }
                function show(location, title, detail, favorite) { harness.events += "place:" + title + ";" }
            }
            property var workflow: ExternalEntryWorkflow {
                mapView: harness.map
                layers: harness.layers
                placePanel: harness.panel
                favorites: null
                location: null
                measuring: false
                recordingAvailable: false
                onSearchRequested: {
                    harness.events += "shortcut;"
                    pendingGeoLink = {query: "", location: Qt.point(2, 3), zoom: 8, label: "replacement"}
                    if (harness.restartLoading)
                        harness.map.mapsLoading = true
                }
            }
            function queue() {
                workflow.launchShortcut("search")
                workflow.openGeoLink({query: "", location: Qt.point(1, 2), zoom: 7, label: "original"})
            }
            function drain() { map.mapsLoading = false; workflow.mapsLoadingChanged() }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/ExternalEntryWorkflowTest.qml")));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QVERIFY(QMetaObject::invokeMethod(object.get(), "queue"));
    QCOMPARE(object->property("events").toString(), QString());
    QVERIFY(QMetaObject::invokeMethod(object.get(), "drain"));
    QCOMPARE(object->property("events").toString(),
             QStringLiteral("shortcut;clear;dismiss;map:8;place:replacement;"));

    QVERIFY(object->setProperty("events", QString()));
    QVERIFY(object->setProperty("restartLoading", true));
    auto *map = object->property("map").value<QObject *>();
    QVERIFY(map);
    QVERIFY(map->setProperty("mapsLoading", true));
    QVERIFY(QMetaObject::invokeMethod(object.get(), "queue"));
    QVERIFY(QMetaObject::invokeMethod(object.get(), "drain"));
    QCOMPARE(object->property("events").toString(), QStringLiteral("shortcut;"));
    QVERIFY(QMetaObject::invokeMethod(object.get(), "drain"));
    QCOMPARE(object->property("events").toString(),
             QStringLiteral("shortcut;clear;dismiss;map:8;place:replacement;"));
}

void MapViewTest::opensGeoLinksOnPhone()
{
    checkExternalEntriesDrainInOrder();
    if (QTest::currentTestFailed()) return;
    SearchMapWindow phone;
    phone.initialize({});
    if (QTest::currentTestFailed()) return;
    auto *window = phone.window;
    auto *map = phone.map;
    QVERIFY(QTest::qWaitForWindowActive(window));
    const QPointF location(24.159547, 56.92607);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, location + QPointF(0.01, 0), 16);
    QVERIFY(map->mapsLoading());

    QVariantMap link{{QStringLiteral("location"), location}, {QStringLiteral("label"), QStringLiteral("River walk")},
                     {QStringLiteral("zoom"), 12}, {QStringLiteral("query"), QString()}};
    QVERIFY(QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(link))));
    QTRY_VERIFY(!map->mapsLoading());
    QTRY_VERIFY(QLineF(map->center(), location).length() < 1e-5);
    QTRY_COMPARE(map->zoom(), 12.0f);
    auto *place = sceneItem(window->contentItem(), QStringLiteral("placeName"));
    QVERIFY(place && place->isVisible());
    QCOMPARE(place->property("text").toString(), QStringLiteral("River walk"));
    saveScreenshot(window, QStringLiteral("phone-geo-link.png"));

    link[QStringLiteral("query")] = QStringLiteral("Riga");
    QVERIFY(QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(link))));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    QCOMPARE(map->search()->query(), QStringLiteral("Riga"));
    QVERIFY(!place->isVisible());
}

void MapViewTest::waitsForLinkedRouteStart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setRoutingSwitch(QStringLiteral("short_way"), true);
    const auto car = NavigationLink::parse(QUrl(QStringLiteral(
        "https://osmand.net/map/navigate?end=56.923128,24.169659&via=56.925,24.163"
        "&profile=car&params=avoid_toll")));
    QVERIFY(car);
    planner.beginLinkedRoute(*car, {});
    QCOMPARE(planner.state(), RoutePlanner::PickStart);
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(56.925, 24.163));
    const auto options = planner.optionsForProfile(QStringLiteral("car"));
    QVERIFY(!options.switches.contains(QStringLiteral("short_way")));
    QVERIFY(options.switches.value(QStringLiteral("avoid_toll")));
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/car/short_way")));
    QCOMPARE(settings.value(QStringLiteral("routing/switches/car/avoid_toll")), QVariant(true));

    const QGeoPositionInfo fix(QGeoCoordinate(56.92607, 24.159547), QDateTime::currentDateTimeUtc());
    planner.clear();
    planner.updatePosition(fix);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    planner.beginLinkedRoute(*car, {});
    QCOMPARE(planner.state(), RoutePlanner::PickStart);
    planner.setMaps({testMap()});
    planner.updatePosition(fix);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.stops(), QList<QPointF>({{24.163, 56.925}}));

    const auto walk = NavigationLink::parse(QUrl(QStringLiteral(
        "https://osmand.net/map?end=56.923128,24.169659&profile=pedestrian&params=height_obstacles:false")));
    QVERIFY(walk);
    planner.beginLinkedRoute(*walk, fix);
    QVERIFY(planner.stops().isEmpty());
    QCOMPARE(planner.profile(), QStringLiteral("pedestrian"));
    QCOMPARE(planner.optionsForProfile(planner.profile()).switches.value(QStringLiteral("height_obstacles"), true), false);

    const auto unknown = NavigationLink::parse(QUrl(QStringLiteral(
        "https://osmand.net/map?end=56.923128,24.169659&profile=unknown&params=height_obstacles")));
    QVERIFY(unknown);
    planner.beginLinkedRoute(*unknown, {});
    QCOMPARE(planner.profile(), QStringLiteral("pedestrian"));
    QCOMPARE(planner.optionsForProfile(planner.profile()).switches.value(QStringLiteral("height_obstacles"), true), false);
    planner.choosePoint({24.159547, 56.92607});
    QVERIFY(planner.state() != RoutePlanner::PickStart);

    const auto bike = NavigationLink::parse(QUrl(QStringLiteral(
        "https://osmand.net/map?end=56.923128,24.169659&profile=bicycle"
        "&params=driving_style_balance:false,driving_style_safety,width=1.5")));
    QVERIFY(bike);
    planner.beginLinkedRoute(*bike, {});
    const auto bikeOptions = planner.optionsForProfile(planner.profile());
    QCOMPARE(bikeOptions.switches.value(QStringLiteral("driving_style_balance"), true), false);
    QVERIFY(bikeOptions.switches.value(QStringLiteral("driving_style_safety")));
    QCOMPARE(bikeOptions.dimensions.value(QStringLiteral("width")), 1.5);
    planner.setRoutingChoice(QStringLiteral("driving_style"), QStringLiteral("driving_style_balance"));
    QVERIFY(planner.optionsForProfile(planner.profile()).switches.isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/bicycle/driving_style_balance")));
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/bicycle/driving_style_safety")));
}

void MapViewTest::opensNavigationLinkOnPhone()
{
    SearchMapWindow phone;
    phone.initialize({});
    if (QTest::currentTestFailed()) return;
    auto *window = phone.window;
    auto *map = phone.map;
    QVERIFY(QTest::qWaitForWindowActive(window));
    map->restoreMaps({testMap()}, {24.159547, 56.92607}, 16);
    QVERIFY(map->mapsLoading());
    const QUrl url(QStringLiteral("https://osmand.net/map/navigate?start=56.92607,24.159547"
                                  "&end=56.923128,24.169659&via=56.925,24.163&profile=car"));
    const QVariantMap target{{QStringLiteral("navigationUrl"), url}};
    QVERIFY(QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(target))));
    QTRY_VERIFY(!map->mapsLoading());
    auto *planner = map->routePlanner();
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->stops(), QList<QPointF>({{24.163, 56.925}}));
    QVERIFY(!planner->points().isEmpty());
    const auto directions = [window] { return sceneItem(window->contentItem(), QStringLiteral("routeDirections")); };
    QTRY_VERIFY(directions() && directions()->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY_WITH_TIMEOUT(showsRoute(window->grabWindow()), 15000);
    saveScreenshot(window, QStringLiteral("phone-navigation-link.png"));

    auto *button = directions();
    QVERIFY(button && button->isEnabled());
    QSignalSpy clicked(button, SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    QVERIFY(CheckedTouch::tapControl(window, QTest::createTouchDevice(), button));
    QTRY_COMPARE(clicked.size(), 1);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeDirectionsPage")));
}
