#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"
#include "routing/RoutePlanner.h"
#include "search/SearchHistory.h"
#include "settings/ApplicationProfiles.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <functional>

using namespace MapViewTestSupport;

void MapViewTest::dashboardSearchNavigationWithTouch_data()
{
    QTest::addColumn<QString>("control");
    QTest::newRow("search") << QStringLiteral("dashboardSearch");
    QTest::newRow("history") << QStringLiteral("dashboardAllHistory");
}

void MapViewTest::dashboardSearchNavigationWithTouch()
{
    QFETCH(QString, control);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setDashboardEntry(QStringLiteral("menu"));
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    QVERIFY(history.record(QStringLiteral("Test place"), QStringLiteral("Fixture"), QPointF(0.01, 0.01)));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
        {QStringLiteral("startupMaps"), QVariantList{testMap()}},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    auto *layers = window->property("pageStack").value<QObject *>()->property("layers").value<QObject *>();
    QVERIFY(layers);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *dashboard = window->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(dashboard && QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardPage") && item("dashboardPage")->isVisible());
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    auto *target = sceneItem(window->contentItem(), control);
    QTRY_VERIFY(target && target->isVisible() && target->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, target));
    QTRY_VERIFY(item("searchHistoryTab") && item("searchHistoryTab")->property("checked").toBool());
    QTRY_VERIFY(!item("dashboardPage") || !item("dashboardPage")->isVisible());
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    window->resize(720, 390);
    QTest::qWait(300);
    window->resize(390, 720);
    QTest::qWait(300);
    QTRY_VERIFY(item("searchHistoryTab") && item("searchHistoryTab")->property("checked").toBool());
    auto *closeAction = window->findChild<QObject *>(QStringLiteral("closeSearchAction"));
    QVERIFY(closeAction);
    std::function<QQuickItem *(QQuickItem *)> findAction = [&](QQuickItem *parent) -> QQuickItem * {
        if (parent->isVisible() && parent->property("action").value<QObject *>() == closeAction
                && parent->width() > 0 && parent->height() > 0)
            return parent;
        for (auto *child : parent->childItems())
            if (auto *found = findAction(child))
                return found;
        return nullptr;
    };
    QQuickItem *closeButton = nullptr;
    QTRY_VERIFY((closeButton = findAction(window->contentItem())));
    QVERIFY(CheckedTouch::tapControl(window, touch, closeButton));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(!item("dashboardPage") || !item("dashboardPage")->isVisible());
}

void MapViewTest::dashboardRouteNavigationWithTouch_data()
{
    QTest::addColumn<QString>("control");
    QTest::newRow("info") << QStringLiteral("dashboardRouteInfo");
    QTest::newRow("stops") << QStringLiteral("dashboardEditWaypoints");
}

void MapViewTest::dashboardRouteNavigationWithTouch()
{
    QFETCH(QString, control);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setDashboardEntry(QStringLiteral("menu"));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
        {QStringLiteral("startupMaps"), QVariantList{testMap()}},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    QVERIFY(planner);
    planner->setProfile(RouteProvider::aircraftProfile);
    const QPointF start(0.001, 0.001), stop(0.02, 0.03), destination(0.05, 0.05);
    QVERIFY(planner->beginThrough({start, stop, destination}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    const auto originalStops = planner->stops();
    const auto originalDestination = planner->accessibilityDestination();
    auto *layers = window->property("pageStack").value<QObject *>()->property("layers").value<QObject *>();
    QVERIFY(layers);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *dashboard = window->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(dashboard && QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardPage") && item("dashboardPage")->isVisible());
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    auto *target = sceneItem(window->contentItem(), control);
    QTRY_VERIFY(target && target->isVisible() && target->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, target));
    const char *destinationName = control == QStringLiteral("dashboardRouteInfo")
        ? "routeDirectionsPage" : "routeStopsPage";
    QTRY_VERIFY(item(destinationName) && item(destinationName)->isVisible());
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    window->resize(720, 390);
    QTest::qWait(300);
    window->resize(390, 720);
    QTest::qWait(300);
    QVERIFY(item(destinationName) && item(destinationName)->isVisible());
    auto *exitAction = window->findChild<QObject *>(control == QStringLiteral("dashboardRouteInfo")
        ? QStringLiteral("routeDirectionsMapAction") : QStringLiteral("closeRouteStops"));
    QVERIFY(exitAction);
    std::function<QQuickItem *(QQuickItem *)> findAction = [&](QQuickItem *parent) -> QQuickItem * {
        if (parent->isVisible() && parent->property("action").value<QObject *>() == exitAction
                && parent->width() > 0 && parent->height() > 0)
            return parent;
        for (auto *child : parent->childItems())
            if (auto *found = findAction(child))
                return found;
        return nullptr;
    };
    QQuickItem *exitButton = nullptr;
    QTRY_VERIFY((exitButton = findAction(window->contentItem())));
    QVERIFY(CheckedTouch::tapControl(window, touch, exitButton));
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(!item("dashboardPage") || !item("dashboardPage")->isVisible());
    QCOMPARE(planner->stops(), originalStops);
    QCOMPARE(planner->accessibilityDestination(), originalDestination);
    QCOMPARE(planner->state(), RoutePlanner::Ready);
}

void MapViewTest::routesDashboardHistoryWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setDashboardEntry(QStringLiteral("menu"));
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    const QPointF destination(24.159547, 56.92607);
    QVERIFY(history.record(QStringLiteral("Riga"), QStringLiteral("Latvia"), destination));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
        {QStringLiteral("startupMaps"), QVariantList{testMap()}},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    auto *planner = map->routePlanner();
    QVERIFY(planner);
    QVERIFY(planner->accessibilityDestination() != QGeoCoordinate(destination.y(), destination.x()));
    auto *dashboard = window->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(dashboard && QMetaObject::invokeMethod(dashboard, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("dashboardHistoryDirections") && item("dashboardHistoryDirections")->isVisible()
                && item("dashboardHistoryDirections")->isEnabled());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    QVERIFY(!window->grabWindow().isNull());
    auto *button = item("dashboardHistoryDirections");
    QVERIFY(button);
    QPointF center;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(button, center)
                && window->contentItem()->contains(center));
    QSignalSpy clicked(button, SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    auto *touch = QTest::createTouchDevice();
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    QTRY_COMPARE(clicked.count(), 1);
    QTRY_VERIFY(!item("dashboardPage") || !item("dashboardPage")->isVisible());
    QTRY_COMPARE(planner->accessibilityDestination(), QGeoCoordinate(56.92607, 24.159547));
}
