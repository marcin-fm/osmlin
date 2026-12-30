#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "MapActionTest.h"
#include "ProfilesTestSupport.h"
#include "location/MapLocation.h"
#include "routing/RoutePlanner.h"
#include "mapview/FramePresentation.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "map/MapSession.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

void MapViewTest::persistsKeyboardBindings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("keyboard.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.keyboardActions().value(QStringLiteral("Up")).toString(), QStringLiteral("scrollUp"));
    QCOMPARE(profiles.keyboardActions().value(QStringLiteral("S")).toString(), QStringLiteral("search"));
    QVERIFY(!profiles.setKeyboardAction(QStringLiteral("unknown"), QStringLiteral("search")));
    QVERIFY(!profiles.setKeyboardAction(QStringLiteral("S"), QStringLiteral("unknown")));
    QVERIFY(profiles.setKeyboardAction(QStringLiteral("S"), QStringLiteral("zoomIn")));
    QVERIFY(profiles.setKeyboardAction(QStringLiteral("C"), QString()));
    QVERIFY(!profiles.setInputDeviceProfile(QStringLiteral("invalid")));
    QVERIFY(profiles.setInputDeviceProfile(QStringLiteral("parrot")));
    QCOMPARE(settings.value(QStringLiteral("keyboard/default/device")).toString(), QStringLiteral("parrot"));
    QCOMPARE(profiles.keyboardActions().value(QStringLiteral("Left")).toString(), QStringLiteral("zoomOut"));
    QVERIFY(profiles.setKeyboardAction(QStringLiteral("Left"), QStringLiteral("search")));
    const auto parrotActions = settings.value(QStringLiteral("keyboard/default/devices/parrot/actions")).toMap();
    QCOMPARE(parrotActions.value(QStringLiteral("Left")).toString(), QStringLiteral("search"));
    QVERIFY(profiles.setInputDeviceProfile(QStringLiteral("wunderlinq")));
    QCOMPARE(profiles.keyboardActions().value(QStringLiteral("Up")).toString(), QStringLiteral("zoomIn"));
    QVERIFY(profiles.setInputDeviceProfile(QStringLiteral("keyboard")));
    QCOMPARE(settings.value(QStringLiteral("keyboard/default/device")).toString(), QStringLiteral("keyboard"));

    profiles.setActive(QStringLiteral("bicycle"));
    QCOMPARE(profiles.keyboardActions().value(QStringLiteral("S")).toString(), QStringLiteral("search"));
    QVERIFY(profiles.setInputDeviceProfile(QStringLiteral("parrot")));
    QCOMPARE(profiles.keyboardActions().value(QStringLiteral("Left")).toString(), QStringLiteral("zoomOut"));
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(profiles.inputDeviceProfile(), QStringLiteral("keyboard"));

    ApplicationProfiles reloaded(settings);
    QCOMPARE(reloaded.keyboardActions().value(QStringLiteral("S")).toString(), QStringLiteral("zoomIn"));
    QCOMPARE(reloaded.keyboardActions().value(QStringLiteral("C")).toString(), QString());
    QVERIFY(reloaded.setInputDeviceProfile(QStringLiteral("parrot")));
    QCOMPARE(reloaded.keyboardActions().value(QStringLiteral("Left")).toString(), QStringLiteral("search"));
    QVERIFY(reloaded.setInputDeviceProfile(QStringLiteral("keyboard")));
    settings.setValue(QStringLiteral("keyboard/default/actions"),
                      QVariantMap{{QStringLiteral("S"), QStringLiteral("invalid")},
                                  {QStringLiteral("C"), 42}});
    QCOMPARE(reloaded.keyboardActions().value(QStringLiteral("S")).toString(), QStringLiteral("search"));
    QCOMPARE(reloaded.keyboardActions().value(QStringLiteral("C")).toString(), QStringLiteral("myLocation"));
}

void MapViewTest::persistsQuickActions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("quick.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(!profiles.quickActionsEnabled());
    QVERIFY(!profiles.addQuickAction(QStringLiteral("invalid")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("zoomIn")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("zoomOut")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("myLocation")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("orientation")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("tilt")));
    QVERIFY(!profiles.addQuickAction(QStringLiteral("tilt")));
    QSignalSpy quickActionsChanged(&profiles, &ApplicationProfiles::quickActionsChanged);
    QVERIFY(quickActionsChanged.isValid());
    QVERIFY(profiles.moveQuickAction(QStringLiteral("tilt"), -1));
    QCOMPARE(quickActionsChanged.size(), 1);
    quickActionsChanged.clear();
    const auto actionsBeforeRejectedMoves = profiles.quickActions();
    const auto storedActionsBeforeRejectedMoves =
        settings.value(QStringLiteral("quickActions/default/list")).toStringList();
    QCOMPARE(storedActionsBeforeRejectedMoves, actionsBeforeRejectedMoves);
    QVERIFY(!profiles.moveQuickAction(QStringLiteral("zoomIn"), 2));
    QVERIFY(!profiles.moveQuickActionTo(QStringLiteral("tilt"), 3));
    QVERIFY(!profiles.moveQuickAction(QStringLiteral("zoomIn"), -1));
    QVERIFY(!profiles.moveQuickAction(QStringLiteral("orientation"), 1));
    QVERIFY(!profiles.moveQuickActionTo(QStringLiteral("missing"), 0));
    QVERIFY(!profiles.moveQuickActionTo(QStringLiteral("tilt"), -1));
    QVERIFY(!profiles.moveQuickActionTo(QStringLiteral("tilt"), 5));
    QCOMPARE(quickActionsChanged.size(), 0);
    QCOMPARE(profiles.quickActions(), actionsBeforeRejectedMoves);
    QCOMPARE(settings.value(QStringLiteral("quickActions/default/list")).toStringList(),
             storedActionsBeforeRejectedMoves);
    profiles.setQuickActionsEnabled(true);
    profiles.setActive(QStringLiteral("bicycle"));
    QVERIFY(!profiles.quickActionsEnabled());
    QVERIFY(profiles.quickActions().isEmpty());
    QVERIFY(profiles.addQuickAction(QStringLiteral("search")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("tilt")));
    QVERIFY(profiles.moveQuickActionTo(QStringLiteral("search"), 1));
    profiles.setActive(QStringLiteral("default"));
    ApplicationProfiles reloaded(settings);
    QCOMPARE(reloaded.quickActions(), (QStringList{QStringLiteral("zoomIn"), QStringLiteral("zoomOut"),
                                                   QStringLiteral("myLocation"), QStringLiteral("tilt"),
                                                   QStringLiteral("orientation")}));
    QVERIFY(reloaded.quickActionsEnabled());
    reloaded.setActive(QStringLiteral("bicycle"));
    QCOMPARE(reloaded.quickActions(), (QStringList{QStringLiteral("tilt"), QStringLiteral("search")}));
    reloaded.setActive(QStringLiteral("default"));
    QVERIFY(reloaded.removeQuickAction(QStringLiteral("tilt")));
    QVERIFY(!reloaded.removeQuickAction(QStringLiteral("tilt")));
}

void MapActionTest::relocatesQuickActionTracksAcrossProfiles()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("quick.ini")), QSettings::IniFormat);
    ApplicationProfiles reloaded(settings);
    for (const auto &id : {QStringLiteral("navDirectionsFrom"), QStringLiteral("navReplaceDestination"),
                           QStringLiteral("navAddDestination"), QStringLiteral("navAddFirstIntermediate")})
        QVERIFY(reloaded.addQuickAction(id));
    ApplicationProfiles navigationReloaded(settings);
    for (const auto &id : {QStringLiteral("navDirectionsFrom"), QStringLiteral("navReplaceDestination"),
                           QStringLiteral("navAddDestination"), QStringLiteral("navAddFirstIntermediate")})
        QVERIFY(navigationReloaded.quickActions().contains(id));
    for (const auto &id : {QStringLiteral("nav.voice"), QStringLiteral("add.favorite"),
                           QStringLiteral("add.marker"), QStringLiteral("gpx.add")}) {
        QVERIFY(navigationReloaded.addQuickAction(id));
        QVERIFY(!navigationReloaded.addQuickAction(id));
    }
    ApplicationProfiles placesReloaded(settings);
    for (const auto &id : {QStringLiteral("nav.voice"), QStringLiteral("add.favorite"),
                           QStringLiteral("add.marker"), QStringLiteral("gpx.add")})
        QVERIFY(placesReloaded.quickActions().contains(id));
    QVERIFY(placesReloaded.moveQuickActionTo(QStringLiteral("gpx.add"), 0));
    placesReloaded.setMapQuickActionChoices(QStringLiteral("mapsource.change"),
                                            {QStringLiteral("2"), QStringLiteral("1"), QStringLiteral("2")});
    ApplicationProfiles configuredReloaded(settings);
    QCOMPARE(configuredReloaded.quickActions().first(), QStringLiteral("gpx.add"));
    QCOMPARE(configuredReloaded.mapQuickActionChoices(QStringLiteral("mapsource.change")),
             (QStringList{QStringLiteral("2"), QStringLiteral("1")}));
    QVERIFY(configuredReloaded.addQuickAction(QStringLiteral("tracks.showhide")));
    configuredReloaded.setMapQuickActionChoices(QStringLiteral("tracks.showhide"),
                                                 {QStringLiteral("a.gpx"), QStringLiteral("b.gpx"),
                                                  QStringLiteral("a.gpx")});
    ApplicationProfiles tracksReloaded(settings);
    QVERIFY(tracksReloaded.quickActions().contains(QStringLiteral("tracks.showhide")));
    QCOMPARE(tracksReloaded.mapQuickActionChoices(QStringLiteral("tracks.showhide")),
             (QStringList{QStringLiteral("a.gpx"), QStringLiteral("b.gpx")}));
    tracksReloaded.setSavedQuickActionOptions("gpx.add", {{"track", "a.gpx"}, {"name", "Camp"}, {"predefined", true}});
    tracksReloaded.setSavedQuickActionOptions("add.favorite", {{"name", "Home"}, {"category", "Trips"}, {"dialog", false}});
    tracksReloaded.setActive(QStringLiteral("bicycle"));
    QVERIFY(tracksReloaded.mapQuickActionChoices(QStringLiteral("tracks.showhide")).isEmpty());
    QVERIFY(tracksReloaded.savedQuickActionOptions("gpx.add").isEmpty());
    tracksReloaded.setMapQuickActionChoices("tracks.showhide", {"a.gpx", "other.gpx"});
    tracksReloaded.relocateQuickActionTracks({{"a.gpx", "folder/new.gpx"}});
    QCOMPARE(tracksReloaded.mapQuickActionChoices("tracks.showhide"), (QStringList{"folder/new.gpx", "other.gpx"}));
    tracksReloaded.setActive(QStringLiteral("default"));
    QCOMPARE(tracksReloaded.mapQuickActionChoices("tracks.showhide"), (QStringList{"folder/new.gpx", "b.gpx"}));
    ApplicationProfiles optionsReloaded(settings);
    QCOMPARE(optionsReloaded.savedQuickActionOptions("gpx.add").value("track").toString(), QStringLiteral("folder/new.gpx"));
    QCOMPARE(optionsReloaded.savedQuickActionOptions("gpx.add").value("name").toString(), QStringLiteral("Camp"));
    QCOMPARE(optionsReloaded.savedQuickActionOptions("add.favorite").value("category").toString(), QStringLiteral("Trips"));
    configuredReloaded.setActive(QStringLiteral("bicycle"));
    QVERIFY(configuredReloaded.mapQuickActionChoices(QStringLiteral("mapsource.change")).isEmpty());
    ApplicationProfiles bicycle(settings);
    bicycle.setActive(QStringLiteral("bicycle"));
    QCOMPARE(bicycle.mapQuickActionChoices("tracks.showhide"), (QStringList{"folder/new.gpx", "other.gpx"}));
    QVERIFY(bicycle.savedQuickActionOptions("gpx.add").isEmpty());
}

void MapActionTest::persistsNavigationQuickActionOptions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("quick.ini")), QSettings::IniFormat);
    ApplicationProfiles placesReloaded(settings);
    const QStringList androidNavigation{QStringLiteral("nav.startstop"), QStringLiteral("nav.resumepause"),
        QStringLiteral("nav.directions"), QStringLiteral("nav.destination.replace"),
        QStringLiteral("nav.destination.add"), QStringLiteral("nav.intermediate.add"),
        QStringLiteral("nav.autozoom"), QStringLiteral("nav.destination.remove"), QStringLiteral("change.profile.next"),
        QStringLiteral("change.profile.previous"), QStringLiteral("location.simulation"),
        QStringLiteral("navigation.view.showhide")};
    for (const auto &id : androidNavigation) {
        QVERIFY(placesReloaded.addQuickAction(id));
        QVERIFY(!placesReloaded.addQuickAction(id));
    }
    ApplicationProfiles androidReloaded(settings);
    for (const auto &id : androidNavigation)
        QVERIFY(androidReloaded.quickActions().contains(id));
    QVERIFY(androidReloaded.navigationQuickActionManual(QStringLiteral("nav.directions")));
    QVERIFY(!androidReloaded.navigationQuickActionConfirmStop());
    androidReloaded.setNavigationQuickActionManual(QStringLiteral("nav.directions"), false);
    androidReloaded.setNavigationQuickActionConfirmStop(true);
    androidReloaded.setGpxSimulationQuickAction({{QStringLiteral("selected"), true},
        {QStringLiteral("file"), QStringLiteral("/test/route.gpx")},
        {QStringLiteral("speedup"), 2.5}, {QStringLiteral("cutoff"), 120}});
    ApplicationProfiles navigationOptionsReloaded(settings);
    QVERIFY(!navigationOptionsReloaded.navigationQuickActionManual(QStringLiteral("nav.directions")));
    QVERIFY(navigationOptionsReloaded.navigationQuickActionManual(QStringLiteral("nav.destination.add")));
    QVERIFY(navigationOptionsReloaded.navigationQuickActionConfirmStop());
    QCOMPARE(navigationOptionsReloaded.gpxSimulationQuickAction().value(QStringLiteral("file")).toString(), QStringLiteral("/test/route.gpx"));
    QCOMPARE(navigationOptionsReloaded.gpxSimulationQuickAction().value(QStringLiteral("speedup")).toDouble(), 2.5);
    QCOMPARE(navigationOptionsReloaded.gpxSimulationQuickAction().value(QStringLiteral("cutoff")).toInt(), 120);
    navigationOptionsReloaded.setGpxSimulationQuickAction({{QStringLiteral("speedup"), 9}});
    QCOMPARE(navigationOptionsReloaded.gpxSimulationQuickAction().value(QStringLiteral("speedup")).toDouble(), 2.5);
    navigationOptionsReloaded.setActive(QStringLiteral("bicycle"));
    QVERIFY(navigationOptionsReloaded.navigationQuickActionManual(QStringLiteral("nav.directions")));
    QVERIFY(!navigationOptionsReloaded.navigationQuickActionConfirmStop());
    QVERIFY(!navigationOptionsReloaded.gpxSimulationQuickAction().value(QStringLiteral("selected")).toBool());
    androidReloaded.setActive(QStringLiteral("bicycle"));
    for (const auto &id : androidNavigation)
        QVERIFY(!androidReloaded.quickActions().contains(id));
}

void MapActionTest::persistsLayerQuickActionChoices()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("quick.ini")), QSettings::IniFormat);
    ApplicationProfiles androidReloaded(settings);
    QVERIFY(androidReloaded.addQuickAction("orientation"));
    QVERIFY(androidReloaded.addQuickAction("tracks.showhide"));
    const QStringList mapActions{"daynight.switch", "map.scroll.up", "map.scroll.down",
                                 "map.scroll.left", "map.scroll.right", "mapoverlay.change", "mapunderlay.change"};
    androidReloaded.setActive(QStringLiteral("default"));
    for (const auto &id : mapActions)
        QVERIFY(androidReloaded.addQuickAction(id));
    ApplicationProfiles mapReloaded(settings);
    for (const auto &id : mapActions)
        QVERIFY(mapReloaded.quickActions().contains(id));
    mapReloaded.setMapQuickActionChoices("mapoverlay.change", {"none", "online:Survey"});
    mapReloaded.setMapQuickActionChoices("mapunderlay.change", {"online:Survey", "none"});
    QSignalSpy mapOptionsChanged(&mapReloaded, &ApplicationProfiles::quickActionsChanged);
    mapReloaded.setMapQuickActionShowsDialog("mapoverlay.change", true);
    QCOMPARE(mapOptionsChanged.size(), 1);
    const QStringList withoutDialog{"invalid", "orientation", "tracks.showhide"};
    for (const auto &id : withoutDialog) {
        mapReloaded.setMapQuickActionShowsDialog(id, true);
        QCOMPARE(mapOptionsChanged.size(), 1);
        QVERIFY(!settings.contains(QStringLiteral("quickActions/default/dialog/%1").arg(id)));
    }
    ApplicationProfiles layerReloaded(settings);
    QCOMPARE(layerReloaded.mapQuickActionChoices("mapoverlay.change"), (QStringList{"none", "online:Survey"}));
    QCOMPARE(layerReloaded.mapQuickActionChoices("mapunderlay.change"), (QStringList{"online:Survey", "none"}));
    QVERIFY(layerReloaded.mapQuickActionShowsDialog("mapoverlay.change"));
    for (const auto &id : withoutDialog)
        QVERIFY(!layerReloaded.mapQuickActionShowsDialog(id));
    layerReloaded.setActive("bicycle");
    QVERIFY(layerReloaded.mapQuickActionChoices("mapoverlay.change").isEmpty());
    QVERIFY(!layerReloaded.mapQuickActionShowsDialog("mapoverlay.change"));
}

void MapActionTest::migratesLegacyQuickActionList()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("quick.ini")), QSettings::IniFormat);
    ApplicationProfiles layerReloaded(settings);
    layerReloaded.setActive("bicycle");
    settings.setValue("quickActions/bicycle/list",
                      QStringList{"change.map.orientation", "unsupported.action", "map.zoom.in",
                                  "orientation", "map.zoom.out"});
    QCOMPARE(layerReloaded.quickActions(), (QStringList{"orientation", "zoomIn", "zoomOut"}));
    QVERIFY(layerReloaded.addQuickAction("daynight.switch"));
    const QStringList expected{"orientation", "zoomIn", "zoomOut", "daynight.switch"};
    QCOMPARE(settings.value("quickActions/bicycle/list").toStringList(), expected);
    ApplicationProfiles migrated(settings);
    migrated.setActive("bicycle");
    QCOMPARE(migrated.quickActions(), expected);
}

void MapViewTest::mapModeQuickActionWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("quick-mode.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction("daynight.switch"));
    QVERIFY(profiles.addQuickAction("map.scroll.right"));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("startupMaps"), QVariantList{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}}});
    QVERIFY(window);
    window->showMaximized();
    QTRY_COMPARE(window->visibility(), QWindow::Maximized);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    map->setPalette(MapView::Day);
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(item("quickActionsButton") && item("quickActionsButton")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("quickActionsButton")));
    QTRY_VERIFY(item("quickActionRun-daynight.switch") && item("quickActionRun-daynight.switch")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("quickActionRun-daynight.switch")));
    QTRY_COMPARE(map->palette(), MapView::Night);
    saveScreenshot(window, QStringLiteral("phone-quick-map-night.png"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("quickActionsButton")));
    QTRY_VERIFY(item("quickActionRun-daynight.switch") && item("quickActionRun-daynight.switch")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("quickActionRun-daynight.switch")));
    QTRY_COMPARE(map->palette(), MapView::Day);
    const auto center = map->center();
    QVERIFY(CheckedTouch::tapControl(window, touch, item("quickActionsButton")));
    QTRY_VERIFY(item("quickActionRun-map.scroll.right") && item("quickActionRun-map.scroll.right")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("quickActionRun-map.scroll.right")));
    QTRY_VERIFY(map->center().x() > center.x());
}

static void runQuickMenuAction(QQuickWindow *window, QPointingDevice *touch, const QString &name)
{
    auto *button = sceneItem(window->contentItem(), QStringLiteral("quickActionsButton"));
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    const auto action = [&] { return sceneItem(window->contentItem(), name); };
    QTRY_VERIFY2(action() && action()->isVisible(), qPrintable(name));
    QVERIFY(CheckedTouch::tapControl(window, touch, action()));
}

static void verifyMapKeyboardBindings(QQuickWindow *window, MapView *map, ApplicationProfiles &profiles)
{
    map->forceActiveFocus();
    const auto originalCenter = map->center();
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_VERIFY(map->center().y() > originalCenter.y());
    const auto downCenter = map->center();
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_VERIFY(map->center().y() < downCenter.y());
    const auto leftCenter = map->center();
    QTest::keyClick(window, Qt::Key_Left);
    QTRY_VERIFY(map->center().x() < leftCenter.x());
    const auto keyboardZoom = map->zoom();
    QTest::keyClick(window, Qt::Key_Equal);
    QTRY_VERIFY(map->zoom() > keyboardZoom);
    QVERIFY(profiles.setKeyboardAction(QStringLiteral("S"), QStringLiteral("zoomOut")));
    const auto remappedZoom = map->zoom();
    QTest::keyClick(window, Qt::Key_S);
    QTRY_VERIFY(map->zoom() < remappedZoom);
    QVERIFY(profiles.setKeyboardAction(QStringLiteral("S"), QStringLiteral("search")));
}

void MapViewTest::quickMapActions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("quick-map.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    for (const auto &id : {QStringLiteral("zoomIn"), QStringLiteral("zoomOut"), QStringLiteral("myLocation")})
        QVERIFY(profiles.addQuickAction(id));

    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("location"), QVariant::fromValue(&location)},
                                           {QStringLiteral("startupMaps"), QVariantList{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    verifyMapKeyboardBindings(window, map, profiles);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto zoom = map->zoom();
    runQuickMenuAction(window, touch, QStringLiteral("quickActionRun-zoomIn"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(map->zoom() > zoom);
    const auto zoomedIn = map->zoom();
    runQuickMenuAction(window, touch, QStringLiteral("quickActionRun-zoomOut"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(map->zoom() < zoomedIn);

    runQuickMenuAction(window, touch, QStringLiteral("quickActionRun-myLocation"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(location.following());
    QCOMPARE(source->starts, 1);
    const QPointF fix(24.159547, 56.92607);
    source->report(fix, 1);
    QTRY_VERIFY(QLineF(map->center(), fix).length() < 0.00001);
    map->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Right);
    QTRY_VERIFY(map->center().x() > fix.x());
    QTest::keyClick(window, Qt::Key_C);
    QTRY_VERIFY(QLineF(map->center(), fix).length() < 0.00001);
    QTest::keyClick(window, Qt::Key_N);
    QTRY_VERIFY(item("routePanel") && item("routePanel")->isVisible());
    auto *planner = map->routePlanner();
    planner->clear();
    QVERIFY(profiles.addQuickAction(QStringLiteral("navigation.view.showhide")));
    runQuickMenuAction(window, touch, QStringLiteral("quickActionRun-navigation.view.showhide"));
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(planner->state(), RoutePlanner::PickStart);
    planner->choosePoint(fix);
    QTRY_COMPARE(planner->state(), RoutePlanner::PickDestination);
    runQuickMenuAction(window, touch, QStringLiteral("quickActionRun-navigation.view.showhide"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(planner->state(), RoutePlanner::PickDestination);
    map->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_S);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placeQuery")));
    auto *query = sceneItem(window->contentItem(), QStringLiteral("placeQuery"));
    query->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_C);
    QTest::keyClick(window, Qt::Key_S);
    QTest::keyClick(window, Qt::Key_N);
    QCOMPARE(query->property("text").toString(), QStringLiteral("csn"));
}

template<typename Find>
static void reorderQuickActions(QQuickWindow *window, QPointingDevice *touch,
                                ApplicationProfiles &profiles, const Find &item)
{
    QVERIFY(triggerProfilesAction(window));
    QTRY_VERIFY(item("profilesPage") && item("profilesPage")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "configureQuickActionsRequested"));
    QTRY_VERIFY(item("quickActionDrag-tilt") && item("quickActionDrag-tilt")->isVisible());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *first = item("quickActionDrag-tilt");
    auto *second = item("quickActionDrag-search");
    QVERIFY(first && second && second->isVisible());
    const QPoint start = sceneCenter(first);
    const QPoint end = sceneCenter(second);
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::touchEvent(window, touch).move(0, end, window);
    QTest::touchEvent(window, touch).release(0, end, window);
    QTRY_COMPARE(profiles.quickActions(), (QStringList{QStringLiteral("search"), QStringLiteral("tilt")}));
}

void MapViewTest::quickActionsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("quick.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction(QStringLiteral("tilt")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("startupMaps"), QVariantList{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}}});
    QVERIFY(window);
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(item("quickActionsButton") && item("quickActionsButton")->isVisible());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *touch = QTest::createTouchDevice();
    runQuickMenuAction(window, touch, QStringLiteral("quickActionRun-tilt"));
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(item("mapTilt")->property("text").toString(), QStringLiteral("2D"));
    QVERIFY(profiles.addQuickAction(QStringLiteral("search")));
    reorderQuickActions(window, touch, profiles, item);
    if (QTest::currentTestFailed())
        return;
    ApplicationProfiles reloaded(settings);
    // Persistence is checked separately; this reloaded instance is not bound to the live overlay.
    QCOMPARE(reloaded.quickActions(), profiles.quickActions());
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.destination.replace")));
    auto *page = item("quickActionsPage");
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll && QMetaObject::invokeMethod(scroll, "cancelFlick"));
    auto *manual = item("quickActionManual-nav.destination.replace");
    QVERIFY(manual && manual->isVisible());
    const auto offset = scroll->property("contentY").toReal()
        + scroll->mapFromScene(sceneCenter(manual)).y() - scroll->height() / 2;
    const auto origin = scroll->property("originY").toReal();
    const auto overflow = qMax(0.0, scroll->property("contentHeight").toReal() - scroll->height());
    QVERIFY(scroll->setProperty("contentY", qBound(origin, offset, origin + overflow)));
    QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
    QTRY_VERIFY(scroll->mapRectToScene(scroll->boundingRect()).contains(sceneCenter(manual)));
    QVERIFY(window->contentItem()->contains(sceneCenter(manual)));
    QVERIFY(manual->property("checked").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, manual));
    QTRY_VERIFY(!profiles.navigationQuickActionManual(QStringLiteral("nav.destination.replace")));
    ApplicationProfiles optionsReloaded(settings);
    QVERIFY(!optionsReloaded.navigationQuickActionManual(QStringLiteral("nav.destination.replace")));
    saveScreenshot(window, QStringLiteral("phone-quick-actions.png"));

    auto *pageStack = window->property("pageStack").value<QObject *>();
    QVERIFY(pageStack);
    auto *layers = pageStack->property("layers").value<QObject *>();
    QVERIFY(layers && QMetaObject::invokeMethod(layers, "clear"));
    QTRY_VERIFY(!layers->property("busy").toBool());
    QTRY_VERIFY(item("quickActionsButton") && item("quickActionsButton")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("quickActionsButton")));
    auto *menu = item("quickActionsMenu");
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *menuContent = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(menuContent);
    const auto visibleAction = [menuContent](const QString &name) -> QQuickItem * {
        auto *action = sceneItem(menuContent, name);
        return action && action->isVisible() && !action->boundingRect().isEmpty() ? action : nullptr;
    };
    QTRY_VERIFY(visibleAction(QStringLiteral("quickActionRun-search"))
                && visibleAction(QStringLiteral("quickActionRun-tilt")));
    auto *searchAction = visibleAction(QStringLiteral("quickActionRun-search"));
    auto *tiltAction = visibleAction(QStringLiteral("quickActionRun-tilt"));
    const QRectF searchRect = searchAction->mapRectToScene(searchAction->boundingRect());
    const QRectF tiltRect = tiltAction->mapRectToScene(tiltAction->boundingRect());
    const QRectF menuRect = menu->mapRectToScene(menu->boundingRect());
    QVERIFY(menuRect.contains(searchRect));
    QVERIFY(menuRect.contains(tiltRect));
    QVERIFY(searchRect.center().y() < tiltRect.center().y());
    QVERIFY(CheckedTouch::tapControl(window, touch, searchAction));
    QVERIFY(QTest::qWaitFor([&] {
        auto *query = item("placeQuery");
        return query && query->isVisible() && query->width() > 0 && query->height() > 0;
    }, 5000));
}

void MapViewTest::quickActionRepeatedTap()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("repeat.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("startupMaps"), QVariantList{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}}});
    QVERIFY(window);
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    auto *touch = QTest::createTouchDevice();
    QVERIFY(triggerProfilesAction(window));
    QTRY_VERIFY(item("profilesPage") && item("profilesPage")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "configureQuickActionsRequested"));
    QTRY_VERIFY(item("quickActionsPage") && item("quickActionsPage")->isVisible());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *quickPage = item("quickActionsPage");
    QVERIFY(quickPage);
    auto *quickScroll = quickPage->property("flickable").value<QQuickItem *>();
    auto *addFavorite = item("quickActionAdd-add.favorite");
    QVERIFY(quickScroll && addFavorite);
    const auto originY = quickScroll->property("originY").toReal()
        - quickScroll->property("topMargin").toReal();
    const auto maximumY = [&] {
        return qMax(originY, quickScroll->property("originY").toReal()
            + quickScroll->property("contentHeight").toReal() - quickScroll->height()
            + quickScroll->property("bottomMargin").toReal());
    };
    const auto showAction = [&](QQuickItem *action) {
        const auto y = quickScroll->property("contentY").toReal()
            + quickScroll->mapFromScene(sceneCenter(action)).y() - quickScroll->height() / 2;
        return quickScroll->setProperty("contentY", qBound(originY, y, maximumY()));
    };
    QVERIFY(showAction(addFavorite));
    QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
    const QPoint favoritePoint = sceneCenter(addFavorite);
    auto traceGeometry = [&](const char *tag) {
        qInfo() << "ANCHOR_TRACE" << tag << "scroll" << quickScroll
                << quickScroll->property("contentY") << quickScroll->property("originY")
                << quickScroll->property("contentHeight") << quickScroll->height();
        for (auto *node = addFavorite; node; node = node->parentItem())
            qInfo() << "ANCHOR_NODE" << tag << node << node->objectName() << node->position()
                    << node->size() << node->mapToScene(QPointF(0, 0));
        auto *current = item("quickActionAdd-add.favorite");
        qInfo() << "ANCHOR_CURRENT" << tag << current << (current == addFavorite);
    };
    traceGeometry("before");
    const auto beforeAdd = profiles.quickActions();
    QVERIFY(CheckedTouch::tapControl(window, touch, addFavorite));
    traceGeometry("after-tap");
    QTRY_COMPARE(profiles.quickActions(), beforeAdd + QStringList{QStringLiteral("add.favorite")});
    QTRY_VERIFY(!addFavorite->isEnabled());
    QTest::qWait(500);
    traceGeometry("settled");
    QCOMPARE(sceneCenter(addFavorite), favoritePoint);
    QTest::touchEvent(window, touch).press(0, favoritePoint, window).release(0, favoritePoint, window);
    QTest::qWait(500);
    QCOMPARE(profiles.quickActions(), beforeAdd + QStringList{QStringLiteral("add.favorite")});
    QVERIFY(quickScroll->property("contentY").toReal() >= originY);
    QVERIFY(quickScroll->property("contentY").toReal() <= maximumY());
    ApplicationProfiles afterRepeatedTap(settings);
    QCOMPARE(afterRepeatedTap.quickActions(), profiles.quickActions());
    auto *addMarker = item("quickActionAdd-add.marker");
    QVERIFY(addMarker && showAction(addMarker));
    QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
    QVERIFY(CheckedTouch::tapControl(window, touch, addMarker));
    QTRY_COMPARE(profiles.quickActions(), beforeAdd + (QStringList{QStringLiteral("add.favorite"), QStringLiteral("add.marker")}));
    ApplicationProfiles afterNextAdd(settings);
    QCOMPARE(afterNextAdd.quickActions(), profiles.quickActions());
    auto *addWaypoint = item("quickActionAdd-gpx.add");
    QVERIFY(addWaypoint && showAction(addWaypoint));
    QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
    bool pendingAtInput = false;
    bool movementObserved = false;
    qreal interruptedY = 0;
    const auto connection = QObject::connect(&profiles, &ApplicationProfiles::quickActionsChanged, window, [&] {
        if (!profiles.quickActions().contains(QStringLiteral("gpx.add")))
            return;
        pendingAtInput = quickPage->property("pendingActionAnchor").value<QObject *>() == addWaypoint;
        const auto start = quickScroll->mapToScene(QPointF(quickScroll->width() - 20, quickScroll->height() / 2)).toPoint();
        auto *otherTouch = QTest::createTouchDevice();
        auto sequence = QTest::touchEvent(window, otherTouch, false);
        sequence.press(0, start, window).commit();
        for (int i = 1; i <= 8; ++i)
            sequence.move(0, start + QPoint(0, i * 10), window).commit();
        sequence.release(0, start + QPoint(0, 80), window).commit();
        movementObserved = quickScroll->property("moving").toBool()
            || quickScroll->property("contentY").toReal() != addWaypoint->property("anchorContentY").toReal();
        interruptedY = quickScroll->property("contentY").toReal();
    });
    QVERIFY(CheckedTouch::tapControl(window, touch, addWaypoint));
    QObject::disconnect(connection);
    QVERIFY(pendingAtInput);
    QVERIFY(movementObserved);
    QVERIFY(!quickPage->property("pendingActionAnchor").value<QObject *>());
    QVERIFY(QMetaObject::invokeMethod(quickScroll, "cancelFlick"));
    const auto stoppedY = quickScroll->property("contentY").toReal();
    QTest::qWait(500);
    QCOMPARE(quickScroll->property("contentY").toReal(), stoppedY);
    Q_UNUSED(interruptedY);
}

static void chooseOrientation(QQuickWindow *window, QPointingDevice *touch, QObject *menu)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [touch](QQuickItem *target) {
        return target && target->window() && CheckedTouch::tapControl(target->window(), touch, target);
    };

    QVERIFY(tap(item("quickActionsButton")));
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *content = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *action = sceneItem(content, QStringLiteral("quickActionRun-orientation"));
    QTRY_VERIFY(action && action->isVisible());
    QVERIFY(tap(action));
}

void MapViewTest::cyclesOrientationWithQuickAction()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("orientation-quick-action.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction(QStringLiteral("orientation")));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("startupMaps"), QVariantList{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    session.restore();
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *touch = QTest::createTouchDevice();
    QCOMPARE(map->orientation(), MapView::ManualRotation);
    const QList<MapView::Orientation> expected{
        MapView::MovementDirection, MapView::CompassDirection, MapView::NorthUp, MapView::ManualRotation
    };
    auto *menu = window->findChild<QObject *>(QStringLiteral("quickActionsMenu"));
    QVERIFY(menu);
    for (const auto orientation : expected) {
        chooseOrientation(window, touch, menu);
        if (QTest::currentTestFailed())
            return;
        QTRY_COMPARE(map->orientation(), orientation);
    }

    profiles.setMapQuickActionChoices(QStringLiteral("orientation"),
                                      {QString::number(MapView::NorthUp), QString::number(MapView::MovementDirection)});
    ApplicationProfiles optionsReloaded(settings);
    QCOMPARE(optionsReloaded.mapQuickActionChoices(QStringLiteral("orientation")),
             (QStringList{QString::number(MapView::NorthUp), QString::number(MapView::MovementDirection)}));
    chooseOrientation(window, touch, menu);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(map->orientation(), MapView::NorthUp);

    QVERIFY(profiles.addQuickAction(QStringLiteral("mapstyle.change")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("mapsource.change")));
    profiles.setMapQuickActionChoices(QStringLiteral("mapstyle.change"), {QStringLiteral("missing-style")});
    ApplicationProfiles stylesReloaded(settings);
    QCOMPARE(stylesReloaded.mapQuickActionChoices(QStringLiteral("mapstyle.change")),
             (QStringList{QStringLiteral("missing-style")}));

    // The active profile's orientation is saved independently; bicycle defaults to bearing-up.
    profiles.setActive(QStringLiteral("bicycle"));
    QTRY_COMPARE(map->orientation(), MapView::MovementDirection);
    profiles.setActive(QStringLiteral("default"));
    QTRY_COMPARE(map->orientation(), MapView::NorthUp);
}
