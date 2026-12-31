#include <OsmAndCore/GpxDocument.h>

#include "ProfilesTest.h"
#include "mapview/settings/ProfilesTestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/DrawerSwipe.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"
#include "plugins/BundledPlugins.h"
#include "search/SearchHistory.h"
#include "tracks/Tracks.h"

#include <QAccessible>
#include <QGuiApplication>
#include <QLocale>
#include <QMetaType>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QJSValue>
#include <QPointingDevice>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariant>
#include <QtTest>
#include <utility>


using namespace MapViewTestSupport;

void ProfilesTest::observesActivationTokenOrdering()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(QStringLiteral("car"), true));
    const auto initial = profiles.activeToken();
    QCOMPARE(initial, QString::number(profiles.activeGeneration()));
    profiles.setActive(profiles.active());
    profiles.setActive(QStringLiteral("not-a-profile"));
    QCOMPARE(profiles.activeToken(), initial);

    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("testProfiles"), &profiles);
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQml
        QtObject {
            property var observed: []
            property var types: []
            property Connections connection: Connections {
                target: testProfiles
                function onActiveChanged() {
                    observed = observed.concat(testProfiles.activeToken())
                    types = types.concat(typeof testProfiles.activeToken())
                }
            }
        }
    )", QUrl());
    QScopedPointer<QObject> observer(component.create());
    QVERIFY2(observer, qPrintable(component.errorString()));
    QStringList cppTokens;
    bool nested = false;
    QObject::connect(&profiles, &ApplicationProfiles::activeChanged, &profiles, [&] {
        cppTokens.append(profiles.activeToken());
        if (!nested && profiles.active() == QLatin1String("car")) {
            nested = true;
            profiles.setActive(QStringLiteral("default"));
            cppTokens.append(profiles.activeToken());
        }
    });
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    const auto first = QString::number(initial.toULongLong() + 1);
    const auto second = QString::number(initial.toULongLong() + 2);
    QCOMPARE(cppTokens, (QStringList{first, second, second}));
    QCOMPARE(observer->property("observed").value<QJSValue>().toVariant().toStringList(), (QStringList{first, second}));
    QCOMPARE(observer->property("types").value<QJSValue>().toVariant().toStringList(), (QStringList{QStringLiteral("string"), QStringLiteral("string")}));
    profiles.setActive(QStringLiteral("car"));
    const auto beforeFallback = profiles.activeGeneration();
    QVERIFY(profiles.setAvailable(QStringLiteral("car"), false));
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(profiles.activeGeneration(), beforeFallback + 1);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.activeGeneration(), beforeFallback + 1);
}


namespace {
bool tapDashboardControl(QQuickWindow *target, QPointingDevice *device, QQuickItem *control) {
    return controlInViewport(target, control) && control->window() == target
        && control->contains(control->mapFromScene(sceneCenter(control)))
        && CheckedTouch::tapControl(target, device, control);
}

void verifyDashboardGuidance(QQuickWindow *window, QPointingDevice *touch, QObject *dashboard,
                             const QPointF &location)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    const QPointF stop(24.165, 56.928);
    const QPointF destination(24.17, 56.93);
    QVERIFY(planner->beginThrough({location, stop, destination}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QTRY_VERIFY(item("dashboardDestination") && item("dashboardDestination")->isVisible());
    auto *destinationDirections = item("dashboardDestinationDirections");
    QVERIFY(destinationDirections);
    auto *directionsAccessible = QAccessible::queryAccessibleInterface(destinationDirections);
    QVERIFY(directionsAccessible);
    QCOMPARE(directionsAccessible->text(QAccessible::Name),
             QStringLiteral("Directions to Destination"));
    auto *collapsedActions = item("dashboardWaypointActions-1");
    QVERIFY(collapsedActions && collapsedActions->isVisible());
    auto *collapsedAccessible = QAccessible::queryAccessibleInterface(collapsedActions);
    QVERIFY(collapsedAccessible);
    QCOMPARE(collapsedAccessible->text(QAccessible::Name), QStringLiteral("Remove Destination"));
    QVERIFY(!item("dashboardWaypoint-0"));
    QVERIFY(tapDashboardControl(window, touch, item("dashboardShowWaypoints")));
    QTRY_VERIFY(item("dashboardWaypoint-0") && item("dashboardWaypoint-0")->isVisible());
    QTRY_VERIFY(sceneCenter(item("dashboardWaypoint-0")).y()
                < sceneCenter(item("dashboardDestination")).y());
    QVERIFY(tapDashboardControl(window, touch, item("dashboardWaypoint-0")));
    QTRY_COMPARE(item("placeName")->property("text").toString(), QStringLiteral("Stop 1"));
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardEditWaypoints") && item("dashboardEditWaypoints")->isVisible());
    QVERIFY(profileLayersReady(window));
    QVERIFY(tapDashboardControl(window, touch, item("dashboardEditWaypoints")));
    QTRY_VERIFY(item("routeStopsPage") && item("routeStopsPage")->isVisible());
    QCOMPARE(planner->stops(), QList<QPointF>{stop});
    auto *closeStops = item("routeStopsPage")->findChild<QObject *>(QStringLiteral("closeRouteStops"));
    QVERIFY(closeStops && QMetaObject::invokeMethod(closeStops, "trigger"));
    QVERIFY(profileLayersReady(window));
    QTRY_VERIFY(!item("routeStopsPage") || !item("routeStopsPage")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QVERIFY(profileLayersReady(window));
    QTRY_VERIFY(item("dashboardShowWaypoints") && item("dashboardShowWaypoints")->isVisible());
    if (!item("dashboardWaypoint-0") || !item("dashboardWaypoint-0")->isVisible())
        QVERIFY(tapDashboardControl(window, touch, item("dashboardShowWaypoints")));
    QTRY_VERIFY(item("dashboardWaypoint-0") && item("dashboardWaypoint-0")->isVisible());
    QTRY_VERIFY(item("dashboardWaypointActions-1") && item("dashboardWaypointActions-1")->isVisible());
    auto *page = item("dashboardPage");
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll);
    QVERIFY(tapDashboardControl(window, touch, item("dashboardWaypointActions-1")));
    QTRY_VERIFY(item("dashboardRemoveWaypoint-1") && item("dashboardRemoveWaypoint-1")->isVisible());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("dashboardRemoveWaypoint-1") || !item("dashboardRemoveWaypoint-1")->isVisible());
    QVERIFY(tapDashboardControl(window, touch, item("dashboardWaypointActions-1")));
    QTRY_VERIFY(item("dashboardRemoveWaypoint-1") && item("dashboardRemoveWaypoint-1")->isVisible());
    const QPoint stalePosition = sceneCenter(item("dashboardRemoveWaypoint-1"));
    const auto previousY = scroll->property("contentY").toReal();
    scroll->setProperty("contentY", previousY + 10);
    QTRY_VERIFY(scroll->property("contentY").toReal() != previousY);
    QTRY_VERIFY(!item("dashboardRemoveWaypoint-1") || !item("dashboardRemoveWaypoint-1")->isVisible());
    QTest::touchEvent(window, touch).press(0, stalePosition, window);
    QTest::touchEvent(window, touch).release(0, stalePosition, window);
    auto *removal = window->findChild<QObject *>(QStringLiteral("dashboardWaypointRemoval"));
    QVERIFY(removal && !removal->property("opened").toBool());
    QCOMPARE(planner->stops(), QList<QPointF>{stop});
    QCOMPARE(planner->accessibilityDestination(), QGeoCoordinate(destination.y(), destination.x()));
    scroll->setProperty("contentY", previousY);
    QVERIFY(tapDashboardControl(window, touch, item("dashboardWaypointActions-1")));
    QTRY_VERIFY(item("dashboardRemoveWaypoint-1") && item("dashboardRemoveWaypoint-1")->isVisible());
    QVERIFY(tapDashboardControl(window, touch, item("dashboardRemoveWaypoint-1")));
    QTRY_VERIFY(removal->property("opened").toBool());
    QCOMPARE(removal->property("label").toString(), QStringLiteral("Destination"));
    QVERIFY(QMetaObject::invokeMethod(removal, "reject"));
    QTRY_VERIFY(!removal->property("visible").toBool());
    auto *waypointAccessible = QAccessible::queryAccessibleInterface(item("dashboardWaypointActions-1"));
    QVERIFY(waypointAccessible);
    QCOMPARE(waypointAccessible->text(QAccessible::Name), QStringLiteral("Actions for Destination"));
    QVERIFY(tapDashboardControl(window, touch, item("dashboardWaypointActions-1")));
    QTRY_VERIFY(item("dashboardVisitBefore-1") && item("dashboardVisitBefore-1")->isVisible());
    QVERIFY(tapDashboardControl(window, touch, item("dashboardVisitBefore-1")));
    QTRY_COMPARE(planner->stops(), QList<QPointF>{destination});
    QTRY_COMPARE(planner->accessibilityDestination(), QGeoCoordinate(stop.y(), stop.x()));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(tapDashboardControl(window, touch, item("dashboardWaypointActions-1")));
    QTRY_VERIFY(item("dashboardRemoveWaypoint-1") && item("dashboardRemoveWaypoint-1")->isVisible());
    QVERIFY(tapDashboardControl(window, touch, item("dashboardRemoveWaypoint-1")));
    QTRY_VERIFY(removal->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(removal, "reject"));
    QTRY_VERIFY(!removal->property("visible").toBool());
    QCOMPARE(planner->accessibilityDestination(), QGeoCoordinate(stop.y(), stop.x()));
    QVERIFY(tapDashboardControl(window, touch, item("dashboardWaypointActions-1")));
    QTRY_VERIFY(item("dashboardRemoveWaypoint-1") && item("dashboardRemoveWaypoint-1")->isVisible());
    QVERIFY(tapDashboardControl(window, touch, item("dashboardRemoveWaypoint-1")));
    QTRY_VERIFY(removal->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(removal, "accept"));
    QTRY_VERIFY(!removal->property("visible").toBool());
    QTRY_COMPARE(planner->accessibilityDestination(), QGeoCoordinate(destination.y(), destination.x()));
    QVERIFY(planner->stops().isEmpty());
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    QVERIFY(planner->guiding());
    QTRY_VERIFY(item("dashboardGuidance") && item("dashboardGuidance")->isVisible()
                && item("dashboardGuidance")->property("text").toString() == QStringLiteral("Pause"));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tapDashboardControl(window, touch, item("dashboardGuidance")));
    QTRY_VERIFY(planner->guidancePaused());
    QVERIFY(tapDashboardControl(window, touch, item("dashboardGuidance")));
    QTRY_VERIFY(planner->guiding() && !planner->guidancePaused());
    planner->clear();
}

void verifyDashboardHistoryOption(QQuickWindow *window, ApplicationProfiles &profiles)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *optionsDialog = item("dashboardPage")->findChild<QObject *>(QStringLiteral("dashboardOptions"));
    QVERIFY(optionsDialog);
    QVERIFY(QMetaObject::invokeMethod(item("dashboardConfigure"), "clicked"));
    QTRY_VERIFY(optionsDialog->property("opened").toBool());
    item("dashboardHistoryEnabled")->setProperty("checked", false);
    QVERIFY(QMetaObject::invokeMethod(optionsDialog, "reject"));
    QTRY_VERIFY(!optionsDialog->property("visible").toBool());
    QVERIFY(profiles.dashboardOptions().value(QStringLiteral("history")).toBool());
    QVERIFY(QMetaObject::invokeMethod(item("dashboardConfigure"), "clicked"));
    QTRY_VERIFY(optionsDialog->property("opened").toBool());
    item("dashboardHistoryEnabled")->setProperty("checked", false);
    QVERIFY(QMetaObject::invokeMethod(optionsDialog, "accept"));
    QTRY_VERIFY(!item("dashboardHistory")->isVisible());
    QVERIFY(!profiles.dashboardOptions().value(QStringLiteral("history")).toBool());
}
}

void ProfilesTest::scrollsDashboardOptionsInLandscape()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 640}, {QStringLiteral("height"), 280},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *dashboard = window->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(dashboard && QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardConfigure") && item("dashboardConfigure")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("dashboardConfigure"), "clicked"));
    auto *dialog = item("dashboardPage")->findChild<QObject *>(QStringLiteral("dashboardOptions"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *scroll = item("dashboardOptionsScroll");
    auto *plugins = item("dashboardPluginsEnabled");
    auto *rows = item("dashboardFavoriteRows");
    QVERIFY(scroll && plugins && rows);
    auto *touch = QTest::createTouchDevice();
    QString failure;
    QVERIFY2(swipeDrawerRowIntoView(window, touch, scroll, plugins, &failure), qPrintable(failure));
    QTest::qWait(1000);
    QPointF center;
    QVERIFY(CheckedTouch::centerVisibleThroughClips(rows, center));
    saveScreenshot(window, QStringLiteral("dashboard-options-landscape.png"));
    const int oldValue = rows->property("value").toInt();
    const QPoint up = rows->mapToScene(QPointF(rows->width() * 0.93, rows->height() * 0.25)).toPoint();
    QTest::touchEvent(window, touch).press(0, up, window);
    QTest::qWait(100);
    QTest::touchEvent(window, touch).release(0, up, window);
    QTRY_COMPARE(rows->property("value").toInt(), oldValue + 1);
    QVERIFY(dialog->property("opened").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, plugins));
    QVERIFY(!plugins->property("checked").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
    QCOMPARE(profiles.dashboardOptions().value(QStringLiteral("favoriteRows")).toInt(), oldValue + 1);
    QVERIFY(!profiles.dashboardOptions().value(QStringLiteral("plugins")).toBool());
}

void ProfilesTest::dashboardOptionsKeyboardVisibility()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const auto original = profiles.dashboardOptions();
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 580}, {QStringLiteral("height"), 258},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *dashboard = window->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(dashboard && QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardConfigure") && item("dashboardConfigure")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("dashboardConfigure"), "clicked"));
    auto *dialog = item("dashboardPage")->findChild<QObject *>(QStringLiteral("dashboardOptions"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *scroll = item("dashboardOptionsScroll");
    auto *plugins = item("dashboardPluginsEnabled");
    QVERIFY(scroll && plugins);
    const auto focusedControl = [window]() {
        auto *control = window->activeFocusItem();
        while (control && !control->objectName().startsWith(QStringLiteral("dashboard")))
            control = control->parentItem();
        return control;
    };
    const auto fullyVisible = [scroll](QQuickItem *control) {
        const auto top = control->mapToScene(QPointF(0, 0)).y();
        const auto viewportTop = scroll->mapToScene(QPointF(0, 0)).y();
        return top >= viewportTop - 0.5
            && top + control->height() <= viewportTop + scroll->height() + 0.5;
    };
    const auto traverse = [&](Qt::Key key, Qt::KeyboardModifiers modifiers) {
        QSet<QString> seen;
        for (int i = 0; i < 12; ++i) {
            QTest::keyClick(window, key, modifiers);
            QCoreApplication::processEvents();
            auto *control = focusedControl();
            if (control && control != item("dashboardPage")) {
                QTRY_VERIFY(fullyVisible(control));
                seen.insert(control->objectName());
            }
            QCOMPARE(profiles.dashboardOptions(), original);
            QVERIFY(plugins->property("checked").toBool());
        }
        QVERIFY(seen.contains(QStringLiteral("dashboardFavoriteRows")));
        QVERIFY(seen.contains(QStringLiteral("dashboardPluginsEnabled")));
        QVERIFY(seen.contains(QStringLiteral("dashboardHistoryRows")));
    };
    traverse(Qt::Key_Tab, Qt::NoModifier);
    QVERIFY(!QTest::currentTestFailed());
    traverse(Qt::Key_Backtab, Qt::ShiftModifier);
    QVERIFY(!QTest::currentTestFailed());
    for (int i = 0; i < 12 && focusedControl() != plugins; ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QCOMPARE(focusedControl(), plugins);
    window->resize(320, 530);
    QTRY_VERIFY(fullyVisible(plugins));
    window->resize(580, 258);
    QTRY_VERIFY(fullyVisible(plugins));
    QTest::keyClick(window, Qt::Key_Space);
    QVERIFY(!plugins->property("checked").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(profiles.dashboardOptions(), original);
    QVERIFY(QMetaObject::invokeMethod(item("dashboardConfigure"), "clicked"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(item("dashboardPluginsEnabled")->property("checked").toBool());
}

void ProfilesTest::opensDashboardAndMyPlacesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    auto options = profiles.dashboardOptions();
    QCOMPARE(options.value(QStringLiteral("historyRows")).toInt(), 5);
    QVERIFY(options.value(QStringLiteral("favorites")).toBool());
    auto invalidOptions = options;
    invalidOptions.insert(QStringLiteral("historyRows"), 11);
    invalidOptions.insert(QStringLiteral("favorites"), false);
    QVERIFY(!profiles.setDashboardOptions(invalidOptions));
    QCOMPARE(profiles.dashboardOptions(), options);
    options.insert(QStringLiteral("historyRows"), 2);
    options.insert(QStringLiteral("favorites"), false);
    QVERIFY(profiles.setDashboardOptions(options));
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.dashboardOptions(), options);
    options.insert(QStringLiteral("historyRows"), 5);
    options.insert(QStringLiteral("favorites"), true);
    QVERIFY(profiles.setDashboardOptions(options));
    profiles.setMyPlacesTab(1);
    profiles.setMyPlacesTab(-1);
    QCOMPARE(profiles.myPlacesTab(), 1);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const QPointF location(24.159547, 56.92607);
    QVERIFY(favorites.add(QStringLiteral("Farther"), {}, QPointF(25, 57)));
    QVERIFY(favorites.add(QStringLiteral("Nearby"), {}, location));
    QCOMPARE(favorites.nearby(location, 1).first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Nearby"));
    QVERIFY(favorites.nearby(location, 0).isEmpty());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    QVERIFY(history.record(QStringLiteral("Riga"), QStringLiteral("Latvia"), location));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                           {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                           {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    QVERIFY(QMetaObject::invokeMethod(window, "launchShortcut",
                                     Q_ARG(QVariant, QVariant(QStringLiteral("my_places")))));
    QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
    QVERIFY(profileLayersReady(window));
    window->grabWindow();
    QVERIFY(tapDashboardControl(window, touch, item("myPlacesFavoritesTab")));
    QTRY_COMPARE(profiles.myPlacesTab(), 0);
    QTRY_VERIFY(item("favoriteEntry") && item("favoriteEntry")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-my-places.png"));
    QVERIFY(QMetaObject::invokeMethod(item("myPlacesPage"), "closeRequested"));
    QVERIFY(profileLayersReady(window));
    auto *dashboard = window->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(dashboard && QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardHistoryEntry") && item("dashboardHistoryEntry")->isVisible());
    for (const auto &[name, expected] : {
             std::pair{"dashboardAllHistory", "Show all history"},
             std::pair{"dashboardAllFavorites", "Show all favorites"}}) {
        auto *control = item(name);
        QVERIFY(control);
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(expected));
    }
    QVERIFY(profileLayersReady(window));
    QTRY_VERIFY(item("useDashboard") && item("useDashboard")->isVisible());
    QVERIFY(tapDashboardControl(window, touch, item("useDashboard")));
    QTRY_COMPARE(profiles.dashboardEntry(), QStringLiteral("dashboard"));
    QTRY_VERIFY(!item("useDashboard") || !item("useDashboard")->isVisible());
    QCOMPARE(reopened.dashboardEntry(), QStringLiteral("dashboard"));
    QVERIFY(QMetaObject::invokeMethod(item("dashboardPage"), "closeRequested"));
    QVERIFY(profileLayersReady(window));
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardPage") && item("dashboardPage")->isVisible());
    QVERIFY(profileLayersReady(window));
    verifyDashboardGuidance(window, touch, dashboard, location);
    if (QTest::currentTestFailed())
        return;
    verifyDashboardHistoryOption(window, profiles);
    if (QTest::currentTestFailed())
        return;
    options.insert(QStringLiteral("history"), true);
    QVERIFY(profiles.setDashboardOptions(options));
    QTRY_VERIFY(item("dashboardHistoryEntry")->isVisible());
    QVERIFY(tapDashboardControl(window, touch, item("dashboardAllHistory")));
    QTRY_VERIFY(item("searchHistoryTab") && item("searchHistoryTab")->property("checked").toBool());
    QTRY_VERIFY(item("searchHistoryEntry") && item("searchHistoryEntry")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardHistoryEntry") && item("dashboardHistoryEntry")->isVisible());
    QVERIFY(profileLayersReady(window));
    saveScreenshot(window, QStringLiteral("phone-dashboard.png"));
    QVERIFY(tapDashboardControl(window, touch, item("dashboardHistoryEntry")));
    QTRY_COMPARE(item("placeName")->property("text").toString(), QStringLiteral("Riga"));

    for (const auto *key : {"route", "waypoints", "history", "favorites"})
        options.insert(QString::fromLatin1(key), false);
    QVERIFY(profiles.setDashboardOptions(options));
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardPlugin-osmand.aistracker"));
    QVERIFY(profileLayersReady(window));
    auto *dashboardPage = item("dashboardPage");
    QCOMPARE(dashboardPage->property("featuredPlugins").toList().size(), 5);
    QVERIFY(!item("dashboardPlugin-skimaps.plugin"));
    auto *recording = item("dashboardPlugin-osmand.monitoring");
    QVERIFY(recording && recording->isVisible());
    QCOMPARE(recording->property("text").toString(), QStringLiteral("Trip recording · Enabled"));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tapDashboardControl(window, touch, recording));
    QTRY_VERIFY(item("pluginsPage") && item("pluginsPage")->isVisible());

    QQmlApplicationEngine restarted;
    const auto previousStart = QDateTime::fromString(QStringLiteral("2026-12-03T08:30:00Z"), Qt::ISODate);
    auto *restartedWindow = loadMainWindow(restarted, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                                       {QStringLiteral("profiles"), QVariant::fromValue(&reopened)},
                                                       {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                                       {QStringLiteral("previousRunStarted"), previousStart},
                                                       {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    QVERIFY(restartedWindow);
    auto *restartedTouch = QTest::createTouchDevice();
    const auto restartedItem = [restartedWindow](const char *name) {
        return sceneItem(restartedWindow->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(restartedItem("dashboardPage"));
    QVERIFY(profileLayersReady(restartedWindow));
    QTRY_VERIFY(restartedItem("dashboardRunDiagnostics") && restartedItem("dashboardRunDiagnostics")->isVisible());
    QVERIFY(tapDashboardControl(restartedWindow, restartedTouch, restartedItem("dashboardRunDiagnostics")));
    auto *diagnostics = restartedWindow->findChild<QObject *>(QStringLiteral("dashboardRunDiagnosticsDialog"));
    QVERIFY(diagnostics);
    QTRY_VERIFY(diagnostics->property("opened").toBool());
    const auto started = QLocale().toString(previousStart.toLocalTime(), QLocale::ShortFormat);
    QTRY_VERIFY(restartedItem("dashboardRunDiagnosticsText"));
    QVERIFY(restartedItem("dashboardRunDiagnosticsText")->property("text").toString().contains(started));
    QVERIFY(QMetaObject::invokeMethod(diagnostics, "close"));
    QTRY_VERIFY(!diagnostics->property("visible").toBool());
    QVERIFY(tapDashboardControl(restartedWindow, restartedTouch, restartedItem("dismissDashboardRunNotice")));
    QTRY_VERIFY(!restartedItem("dashboardRunDiagnostics") || !restartedItem("dashboardRunDiagnostics")->isVisible());
}

void ProfilesTest::persistsMainMenuDashboardEntry()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings menuSettings(directory.filePath(QStringLiteral("menu.ini")), QSettings::IniFormat);
    ApplicationProfiles menuProfiles(menuSettings);
    QQmlApplicationEngine menuEngine;
    auto *menuWindow = loadPhoneProfilesWindow(menuEngine, menuProfiles);
    QVERIFY(menuWindow);
    auto *menuTouch = QTest::createTouchDevice();
    auto *menuDashboard = menuWindow->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(menuDashboard && QMetaObject::invokeMethod(menuDashboard, "trigger"));
    QVERIFY(profileLayersReady(menuWindow));
    QQuickItem *useMenu = nullptr;
    QTRY_VERIFY((useMenu = sceneItem(menuWindow->contentItem(), QStringLiteral("useMainMenu")))
                && useMenu->isVisible());
    QVERIFY(tapDashboardControl(menuWindow, menuTouch, useMenu));
    QTRY_COMPARE(menuProfiles.dashboardEntry(), QStringLiteral("menu"));
    QTRY_VERIFY(!sceneItem(menuWindow->contentItem(), QStringLiteral("dashboardPage")));
    ApplicationProfiles reopenedMenu(menuSettings);
    QCOMPARE(reopenedMenu.dashboardEntry(), QStringLiteral("menu"));
}
