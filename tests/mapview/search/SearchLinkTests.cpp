#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "SearchLinkTest.h"
#include "SearchMapWindow.h"
#include "desktop/GeoLink.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "routing/RoutePlanner.h"
#include "search/MapSearch.h"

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

void SearchLinkTest::drainsExternalEntriesInOrder()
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
                property var placeActionsPanel: harness.panel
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

void StartupSearchScenariosTest::opensGeoLinksOnPhone()
{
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

static void verifyBicycleOverrides(RoutePlanner &planner, const QSettings &settings)
{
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

void StartupSearchScenariosTest::waitsForLinkedRouteStart()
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
    verifyBicycleOverrides(planner, settings);
}

void SearchLinkTest::keepsBicycleLinkOverridesTemporary()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    verifyBicycleOverrides(planner, settings);
}

void StartupSearchScenariosTest::linkedRoutePublishesReentrantOptionChangesInOrder()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(QStringLiteral("bicycle"));
    planner.setRoutingDimension(QStringLiteral("width"), 2.5);
    planner.setRoutingSwitch(QStringLiteral("short_way"), true);

    NavigationLink link;
    link.profile = QStringLiteral("bicycle");
    link.end = QGeoCoordinate(56.923128, 24.169659);
    link.parameters = {{QStringLiteral("width"), QStringLiteral("1.5")},
                       {QStringLiteral("short_way"), QStringLiteral("true")},
                       {QStringLiteral("width"), QStringLiteral("2.0")}};
    const auto widthKey = QStringLiteral("routing/dimensions/bicycle/width");
    const auto switchKey = QStringLiteral("routing/switches/bicycle/short_way");
    QStringList events;
    bool reentered = false;
    QObject::connect(&planner, &RoutePlanner::routingOptionsChanged, &planner, [&] {
        const auto options = planner.optionsForProfile(QStringLiteral("bicycle"));
        events.append(QStringLiteral("%1/%2/%3/%4")
                          .arg(options.dimensions.value(QStringLiteral("width"), 0))
                          .arg(options.switches.value(QStringLiteral("short_way"), false))
                          .arg(settings.value(widthKey).toDouble())
                          .arg(settings.contains(switchKey)));
        if (!reentered) {
            reentered = true;
            planner.setRoutingDimension(QStringLiteral("width"), 3.0);
        }
    });

    planner.beginLinkedRoute(link, {});
    QCOMPARE(events, QStringList({QStringLiteral("1.5/0/1.5/0"),
                                  QStringLiteral("3/0/3/0"),
                                  QStringLiteral("2/1/2/1"),
                                  QStringLiteral("2/1/2/1")}));
    QCOMPARE(planner.optionsForProfile(QStringLiteral("bicycle")).dimensions.value(QStringLiteral("width")), 2.0);
    QCOMPARE(settings.value(widthKey).toDouble(), 2.0);
    QCOMPARE(settings.value(switchKey), QVariant(true));
}

void StartupSearchScenariosTest::linkedRouteContinuesAfterSettingsReload()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings original(directory.filePath(QStringLiteral("original.ini")), QSettings::IniFormat);
    QSettings replacement(directory.filePath(QStringLiteral("replacement.ini")), QSettings::IniFormat);
    const auto widthKey = QStringLiteral("routing/dimensions/bicycle/width");
    const auto switchKey = QStringLiteral("routing/switches/bicycle/short_way");
    replacement.setValue(widthKey, 4.0);
    for (int i = 0; i < 80; ++i)
        replacement.setValue(QStringLiteral("routing/dimensions/reloaded_%1/width").arg(i), i + 10.0);
    RoutePlanner planner;
    planner.setSettings(original);
    planner.setProfile(QStringLiteral("bicycle"));
    planner.setRoutingSwitch(QStringLiteral("short_way"), true);

    NavigationLink link;
    link.profile = QStringLiteral("bicycle");
    link.end = QGeoCoordinate(56.923128, 24.169659);
    link.parameters = {{QStringLiteral("width"), QStringLiteral("1.5")},
                       {QStringLiteral("short_way"), QStringLiteral("true")},
                       {QStringLiteral("width"), QStringLiteral("2.0")}};
    QStringList events;
    bool reentered = false;
    QObject::connect(&planner, &RoutePlanner::routingOptionsChanged, &planner, [&] {
        const auto options = planner.optionsForProfile(QStringLiteral("bicycle"));
        events.append(QStringLiteral("%1/%2/%3/%4")
                          .arg(options.dimensions.value(QStringLiteral("width"), 0))
                          .arg(options.switches.value(QStringLiteral("short_way"), false))
                          .arg(replacement.value(widthKey).toDouble())
                          .arg(replacement.contains(switchKey)));
        if (!reentered) {
            reentered = true;
            QCOMPARE(planner.m_routingOptions.m_options.size(), 1);
            QVERIFY(planner.m_routingOptions.m_options.contains(QStringLiteral("bicycle")));
            planner.setSettings(replacement);
            QCOMPARE(planner.m_routingOptions.m_options.size(), 81);
            for (int i = 0; i < 80; ++i) {
                const auto profile = QStringLiteral("reloaded_%1").arg(i);
                QVERIFY(planner.m_routingOptions.m_options.contains(profile));
                QCOMPARE(planner.optionsForProfile(profile).dimensions.value(QStringLiteral("width")), i + 10.0);
            }
        }
    });

    planner.beginLinkedRoute(link, {});
    QCOMPARE(events, QStringList({QStringLiteral("1.5/0/4/0"), QStringLiteral("4/0/4/0"),
                                  QStringLiteral("2/1/2/1"), QStringLiteral("2/1/2/1")}));
    QCOMPARE(original.value(widthKey).toDouble(), 1.5);
    QVERIFY(!original.contains(switchKey));
    QCOMPARE(replacement.value(widthKey).toDouble(), 2.0);
    QCOMPARE(replacement.value(switchKey), QVariant(true));
    QCOMPARE(planner.optionsForProfile(QStringLiteral("bicycle")).switches.value(QStringLiteral("short_way")), true);
    QCOMPARE(planner.m_routingOptions.m_options.size(), 81);
    for (int i = 0; i < 80; ++i) {
        const auto profile = QStringLiteral("reloaded_%1").arg(i);
        QCOMPARE(planner.optionsForProfile(profile).dimensions.value(QStringLiteral("width")), i + 10.0);
        QCOMPARE(replacement.value(QStringLiteral("routing/dimensions/%1/width").arg(profile)).toDouble(), i + 10.0);
    }
}

void StartupSearchScenariosTest::linkedRouteUsesProfileChangedDuringOptionNotification()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(QStringLiteral("bicycle"));
    NavigationLink link;
    link.profile = QStringLiteral("bicycle");
    link.end = QGeoCoordinate(56.923128, 24.169659);
    link.parameters = {{QStringLiteral("width"), QStringLiteral("1.5")},
                       {QStringLiteral("height_obstacles"), QStringLiteral("false")}};
    QStringList profiles;
    bool reentered = false;
    QObject::connect(&planner, &RoutePlanner::routingOptionsChanged, &planner, [&] {
        profiles.append(planner.profile());
        if (!reentered) {
            reentered = true;
            QVERIFY(planner.m_routingOptions.m_parameters.contains(QStringLiteral("bicycle")));
            QVERIFY(!planner.m_routingOptions.m_parameters.contains(QStringLiteral("pedestrian")));
            bool bicycleElevationFound = false;
            for (const auto &parameter : planner.m_routingOptions.m_parameters.value(QStringLiteral("bicycle"))) {
                if (parameter.id == QLatin1String("height_obstacles")) {
                    bicycleElevationFound = true;
                    QVERIFY(!parameter.enabledByDefault);
                }
            }
            QVERIFY(bicycleElevationFound);
            planner.setProfile(QStringLiteral("pedestrian"));
            QVERIFY(!planner.m_routingOptions.m_parameters.contains(QStringLiteral("pedestrian")));
            const auto rows = planner.routingOptions();
            QVERIFY(!rows.isEmpty());
            QVERIFY(planner.m_routingOptions.m_parameters.contains(QStringLiteral("pedestrian")));
            bool pedestrianElevationFound = false;
            for (const auto &parameter : planner.m_routingOptions.m_parameters.value(QStringLiteral("pedestrian"))) {
                if (parameter.id == QLatin1String("height_obstacles")) {
                    pedestrianElevationFound = true;
                    QVERIFY(parameter.enabledByDefault);
                }
            }
            QVERIFY(pedestrianElevationFound);
        }
    });

    planner.beginLinkedRoute(link, {});
    QCOMPARE(profiles, QStringList({QStringLiteral("bicycle"), QStringLiteral("pedestrian"),
                                    QStringLiteral("pedestrian")}));
    QCOMPARE(planner.profile(), QStringLiteral("pedestrian"));
    QCOMPARE(planner.optionsForProfile(QStringLiteral("bicycle")).dimensions.value(QStringLiteral("width")), 1.5);
    QVERIFY(!planner.optionsForProfile(QStringLiteral("bicycle")).switches.contains(QStringLiteral("height_obstacles")));
    QCOMPARE(planner.optionsForProfile(QStringLiteral("pedestrian")).switches.value(QStringLiteral("height_obstacles"), true), false);
    QCOMPARE(settings.value(QStringLiteral("routing/dimensions/bicycle/width")).toDouble(), 1.5);
    QCOMPARE(settings.value(QStringLiteral("routing/switches/pedestrian/height_obstacles")), QVariant(false));
    QVERIFY(!settings.contains(QStringLiteral("routing/switches/bicycle/height_obstacles")));
}

void StartupSearchScenariosTest::opensNavigationLinkOnPhone()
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

void SearchLinkTest::omitsCategoryAndDuplicateAddressFromShare()
{
    SearchMapWindow phone;
    phone.initialize({});
    if (QTest::currentTestFailed())
        return;
    auto *panel = phone.window->findChild<QObject *>(QStringLiteral("placePanel"));
    QVERIFY(panel);
    QVERIFY(panel->setProperty("placeName", QStringLiteral("A-13")));
    panel->setProperty("placeAddress", QString());
    panel->setProperty("detail", QStringLiteral("Category sentinel"));
    QVERIFY(!panel->property("shareMessage").toString().contains(QStringLiteral("Category sentinel")));
    panel->setProperty("placeAddress", QStringLiteral("A-13"));
    QCOMPARE(panel->property("shareMessage").toString().count(QStringLiteral("A-13\n")), 1);
}
