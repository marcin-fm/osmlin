#include "MapViewTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "location/MapLocation.h"
#include "map/MapView.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"
#include "search/MapSearch.h"

#include <QAccessible>
#include <QDateTime>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QtTest>

using namespace MapViewTestSupport;

static void arriveViaStop(QQuickWindow *window, RoutePlanner *planner, const QGeoPositionInfo &arrival)
{
    QVERIFY(planner->beginThrough({{0, 0}, {0.01, 0.005}, {0.02, 0.01}}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    planner->updatePosition(QGeoPositionInfo(QGeoCoordinate(0.005, 0.01), QDateTime::currentDateTimeUtc()));
    QVERIFY(planner->guiding());
    QVERIFY(planner->stops().isEmpty());
    QVERIFY(!planner->arrivalPending());
    planner->updatePosition(arrival);
    QVERIFY(planner->arrivalPending());
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("arrivalHeading"));
    QVERIFY(heading && heading->isVisible());
    const auto *accessibleHeading = QAccessible::queryAccessibleInterface(heading);
    QVERIFY(accessibleHeading);
    QCOMPARE(accessibleHeading->role(), QAccessible::Heading);
    QCOMPARE(accessibleHeading->text(QAccessible::Name), QStringLiteral("You have arrived."));
}

static void checkArrivalError(QQuickWindow *window, RoutePlanner *planner)
{
    auto *error = sceneItem(window->contentItem(), QStringLiteral("arrivalError"));
    QVERIFY(error && error->isVisible());
    const auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), planner->arrivalError());
    QCOMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(0.01, 0.02));
    saveScreenshot(window, QStringLiteral("phone-arrival-recalculate-error.png"));
}

template<typename Ready, typename Tap>
static void findParkingAfterArrival(QQuickWindow *window, MapView *map, RoutePlanner *planner,
                                    const QGeoCoordinate &parkingRouteTarget, const Ready &ready, const Tap &tap)
{
    QTRY_VERIFY(ready(QStringLiteral("findParkingAfterArrival")));
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-arrival-parking.png"));
    const auto searchVisible = [window] {
        const auto *page = sceneItem(window->contentItem(), QStringLiteral("searchPage"));
        return page && page->isVisible();
    };
    QVERIFY(!searchVisible());
    QVERIFY(map->search()->category() != QStringLiteral("parking"));
    map->search()->setQuery(QStringLiteral("stale parking query"));
    map->search()->selectCategory("sustenance");
    QTRY_VERIFY(!map->search()->busy());
    QCOMPARE(map->search()->query(), QStringLiteral("stale parking query"));
    QCOMPARE(map->search()->category(), QStringLiteral("sustenance"));
    QVERIFY(tap(QStringLiteral("findParkingAfterArrival")));
    QTRY_COMPARE(map->search()->category(), QStringLiteral("parking"));
    QTRY_VERIFY(searchVisible());
    QVERIFY(map->search()->query().isEmpty());
    QVERIFY(!planner->arrivalPending());
    QVERIFY(!planner->guiding());
    QCOMPARE(planner->nextTarget(), parkingRouteTarget);
}

void MapViewTest::arrivalParkingTouch()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showMaximized();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo start(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    const QGeoPositionInfo arrival(QGeoCoordinate(0.01, 0.01995), QDateTime::currentDateTimeUtc());
    arriveViaStop(window, planner, arrival);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto ready = [window](const QString &name) -> QQuickItem * {
        auto *item = sceneItem(window->contentItem(), name);
        QPointF center;
        return CheckedTouch::centerVisibleThroughClips(item, center) ? item : nullptr;
    };
    const auto tap = [&](const QString &name) {
        QQuickItem *control = nullptr;
        if (!QTest::qWaitFor([&] { return (control = ready(name)) != nullptr; }))
            return false;
        return CheckedTouch::tapControl(window, touch, control);
    };
    QVERIFY(tap(QStringLiteral("continueAfterArrival")));
    QVERIFY(!planner->arrivalPending());
    planner->startGuidance();
    planner->updatePosition(arrival);
    QVERIFY(planner->arrivalPending());
    planner->m_profileTransaction.m_router = QStringLiteral("car");
    emit planner->profileChanged();
    QVERIFY(tap(QStringLiteral("recalculateAfterArrival")));
    QTRY_VERIFY(!planner->arrivalError().isEmpty());
    QVERIFY(planner->arrivalPending());
    checkArrivalError(window, planner);
    if (QTest::currentTestFailed())
        return;
    planner->m_profileTransaction.m_router = RouteProvider::aircraftProfile;
    emit planner->profileChanged();
    QVERIFY(tap(QStringLiteral("recalculateAfterArrival")));
    QTRY_VERIFY(planner->guiding());
    planner->updatePosition(arrival);
    QVERIFY(planner->arrivalPending());
    QVERIFY(tap(QStringLiteral("finishArrival")));
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    planner->beginTo({0.02, 0.01}, start);
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    planner->updatePosition(arrival);
    QVERIFY(planner->arrivalPending());
    const QGeoCoordinate parkingRouteTarget(0.01, 0.02);
    QVERIFY(!planner->guiding());
    QCOMPARE(planner->nextTarget(), parkingRouteTarget);
    planner->m_profileTransaction.m_router = QStringLiteral("car");
    emit planner->profileChanged();
    findParkingAfterArrival(window, map, planner, parkingRouteTarget, ready, tap);
}
