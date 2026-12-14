#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QPointer>
#include <QQuickWindow>
#include <QtTest>

#include <memory>

using namespace MapViewTestSupport;

void MapViewTest::rejectsStaleRouteStopsWithTouch()
{
    const QPointF start(0, 0), first(1, 0), second(2, 0);
    const QPointF destination(3, 0), replacement(4, 0);
    const QList<QPointF> committedStops{first, second};
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner.beginThrough({start, first, second, destination}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.stops(), committedStops);
    QCOMPARE(planner.accessibilityDestination(), QGeoCoordinate(0, 3));

    QQmlEngine engine;
    QQmlEngine::setObjectOwnership(&planner, QQmlEngine::CppOwnership);
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls as Controls
        import Osmlin

        Controls.ApplicationWindow {
            width: 480; height: 900; visible: true
            required property RoutePlanner testPlanner
            Loader {
                id: pageLoader
                objectName: "routeStopsLoader"
                anchors.fill: parent
                sourceComponent: RouteStopsPage {
                    planner: testPlanner
                    onCloseRequested: pageLoader.active = false
                }
            }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> root(component.createWithInitialProperties(
        {{QStringLiteral("testPlanner"), QVariant::fromValue(&planner)}}));
    QVERIFY2(root, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(root.get());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("routeStopsPage") && item("routeStopsPage")->isVisible());
    QPointer<QQuickItem> page = item("routeStopsPage");
    auto *loader = window->findChild<QObject *>(QStringLiteral("routeStopsLoader"));
    QVERIFY(loader);
    QCOMPARE(planner.draftStops(), committedStops);

    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) -> bool {
        auto *control = item(name);
        if (!control || !control->isVisible() || !control->isEnabled())
            return false;
        revealControl(control);
        control = item(name);
        if (!control || !control->isVisible() || !control->isEnabled()
            || control->width() <= 0 || control->height() <= 0)
            return false;
        const auto point = sceneCenter(control);
        if (!QRect(QPoint(), window->size()).contains(point))
            return false;
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        return true;
    };

    QTRY_VERIFY(item("moveRouteStopUp1") && item("moveRouteStopUp1")->isVisible()
                && item("moveRouteStopUp1")->isEnabled());
    QVERIFY(tap("moveRouteStopUp1"));
    QTRY_COMPARE(planner.draftStops(), (QList<QPointF>{second, first}));
    QCOMPARE(planner.stops(), committedStops);

    QVERIFY(planner.quickActionPoint(replacement, 1));
    QCOMPARE(planner.accessibilityDestination(), QGeoCoordinate(0, 4));
    QCOMPARE(planner.stops(), committedStops);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    const auto newerPoints = planner.points();
    QVERIFY(!newerPoints.isEmpty());
    QCOMPARE(newerPoints.last(), replacement);
    QCOMPARE(planner.draftStops(), (QList<QPointF>{second, first}));

    QTRY_VERIFY(item("applyRouteStops") && item("applyRouteStops")->isVisible());
    QVERIFY(tap("applyRouteStops"));
    QTRY_VERIFY(item("staleRouteStopEdit") && item("staleRouteStopEdit")->isVisible());
    QCOMPARE(item("staleRouteStopEdit")->property("text").toString(),
             QStringLiteral("The route changed. Cancel and reopen route stops to edit the current route."));
    QVERIFY(page && page->isVisible());
    QCOMPARE(planner.accessibilityDestination(), QGeoCoordinate(0, 4));
    QCOMPARE(planner.stops(), committedStops);
    QCOMPARE(planner.points(), newerPoints);
    QCOMPARE(planner.draftStops(), (QList<QPointF>{second, first}));

    QTRY_VERIFY(item("cancelRouteStops") && item("cancelRouteStops")->isVisible());
    QVERIFY(tap("cancelRouteStops"));
    QTRY_VERIFY(!loader->property("active").toBool());
    QTRY_VERIFY(!page);
    QVERIFY(!item("routeStopsPage"));
    QVERIFY(planner.draftStops().isEmpty());
    QCOMPARE(planner.accessibilityDestination(), QGeoCoordinate(0, 4));
    QCOMPARE(planner.stops(), committedStops);
    QCOMPARE(planner.points(), newerPoints);
}
