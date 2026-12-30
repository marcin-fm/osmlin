#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "routing/native/NativeRouter.h"
#include "routing/native/NativeRouteData.h"
#include <QTranslator>
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"

#include <OsmAndCore/GpxDocument.h>

#include <QDir>
#include <QLocale>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

using namespace MapViewTestSupport;

namespace {
// The fixture's OSM way 43992440 retains its low bits in the routing index.
constexpr qint64 avoidedWayId = 2815516217;

bool matchesAvoidedWay(const RouteProvider::Route::RoadSpan &span)
{
    return span.road.id == avoidedWayId;
}

void identifyAvoidedWay(const RouteProvider::Route &baseline, QPointF &middle,
                        std::optional<RouteProvider::Road> &picked)
{
    const auto span = std::find_if(baseline.roads.cbegin(), baseline.roads.cend(), matchesAvoidedWay);
    QVERIFY(span != baseline.roads.cend());
    middle = (baseline.points.at(span->first) + baseline.points.at(span->first + 1)) / 2;
    picked = RouteProvider::roadOnRoute(baseline, middle, 5);
    QVERIFY(picked);
    QCOMPARE(picked->id, avoidedWayId);
    QVERIFY(!RouteProvider::roadOnRoute(baseline, QPointF(), 100));
}
}

void MapViewTest::managesAvoidedRoadWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath(QStringLiteral("routing.ini"));
    QSettings settings(settingsPath, QSettings::IniFormat);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    const auto car = QStringLiteral("car");
    const auto baseline = RouteProvider::calculate({fixture}, start, end, car);
    QVERIFY2(baseline.error.isEmpty(), qPrintable(baseline.error));
    QPointF middle;
    std::optional<RouteProvider::Road> picked;
    identifyAvoidedWay(baseline, middle, picked);
    if (QTest::currentTestFailed())
        return;

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({fixture}, middle, 18);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(QLineF(map->center(), middle).length() < 0.00001);
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint(end);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->points(), baseline.points);

    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto point = sceneCenter(map);
    QTest::touchEvent(window, touch).press(0, point, window);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTest::touchEvent(window, touch).release(0, point, window);
    openPlaceActions(window, touch);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(item("avoidRoadAtPlace") && item("avoidRoadAtPlace")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("avoidRoadAtPlace")));
    QTRY_COMPARE(planner->avoidedRoads().size(), 1);
    settings.sync();
    const auto stored = settings.value(QStringLiteral("routing/avoidedRoads/car")).toList();
    QCOMPARE(stored.size(), 1);
    QCOMPARE(stored.first().toMap().value(QStringLiteral("id")).toLongLong(), avoidedWayId);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    RouteProvider::Options options;
    options.avoidedRoads.append(*picked);
    const auto detour = RouteProvider::calculate({fixture}, start, end, car, {}, options);
    QVERIFY2(detour.error.isEmpty(), qPrintable(detour.error));
    QVERIFY(std::none_of(detour.roads.cbegin(), detour.roads.cend(), matchesAvoidedWay));
    QVERIFY(detour.points != baseline.points);
    QCOMPARE(planner->points(), detour.points);

    QSettings reopened(settingsPath, QSettings::IniFormat);
    RoutePlanner restored;
    restored.setSettings(reopened);
    QCOMPARE(restored.avoidedRoads(), planner->avoidedRoads());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(restored.avoidedRoads().isEmpty());
    restored.setProfile(car);
    QCOMPARE(restored.avoidedRoads().size(), 1);

    QVERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("routeOptions")));
    continueToRouteOptions(window, touch);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("avoidedRoadsOption") && item("avoidedRoadsOption")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(CheckedTouch::tapControl(window, touch, item("avoidedRoadsOption")));
    QTRY_VERIFY(item("removeAvoidedRoad0") && item("removeAvoidedRoad0")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-avoided-roads.png"));
    planner->startGuidance();
    QVERIFY(planner->guiding());
    planner->pauseGuidance();
    QVERIFY(planner->guidancePaused());
    const auto savedRoute = settings.value(QStringLiteral("navigation/activeRoute"));
    const auto savedRoads = planner->avoidedRoads();
    QVERIFY(!planner->canAvoidRoad());
    QVERIFY(!item("removeAvoidedRoad0")->isEnabled());
    planner->avoidRoad(middle, 5);
    planner->removeAvoidedRoad(0);
    QCOMPARE(planner->avoidedRoads(), savedRoads);
    QCOMPARE(settings.value(QStringLiteral("routing/avoidedRoads/car")).toList(), stored);
    QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")), savedRoute);
    QCOMPARE(planner->points(), detour.points);
    QVERIFY(planner->guidancePaused());
    planner->stopGuidance();
    QTRY_VERIFY(item("removeAvoidedRoad0")->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("removeAvoidedRoad0")));
    QTRY_VERIFY(planner->avoidedRoads().isEmpty());
    QCOMPARE(settings.value(QStringLiteral("routing/avoidedRoads/car")).toList(), QVariantList{});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->points(), baseline.points);
}

void MapViewTest::findsNearbyRoadAndRejectsUncoveredPoint()
{
    RoutePlanner planner;
    planner.setMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))});
    QSignalSpy failure(&planner, &RoutePlanner::roadAvoidanceFailed);
    planner.avoidRoad(QPointF(), 32);
    QTRY_COMPARE(failure.size(), 1);
    QVERIFY(planner.avoidedRoads().isEmpty());
    planner.avoidRoad({24.159547, 56.92607}, 32);
    QTRY_COMPARE(planner.avoidedRoads().size(), 1);
    planner.avoidRoad({24.159547, 56.92607}, 32);
    QTRY_COMPARE(failure.size(), 2);
    QCOMPARE(planner.avoidedRoads().size(), 1);
}
