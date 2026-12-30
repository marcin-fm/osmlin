#include <OsmAndCore/QtExtensions.h>
#include "MapMarkerTest.h"
#include "MarkerRouteFixture.h"

#include "location/MapLocation.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "places/MapMarkers.h"
#include "routing/RouteProvider.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/CheckedTouch.h"

#include <QLineF>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapMarkerTest::markerRouteFitsLandscape()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607), end(24.169659, 56.923128);
    QPointF middle;
    prepareMarkerItinerary(markers, fixture, start, end, middle);
    if (QTest::currentTestFailed())
        return;
    const auto originalChoices = markers.activeRouteChoices();
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 360}, {QStringLiteral("height"), 580},
                                           {QStringLiteral("markers"), QVariant::fromValue(&markers)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    checkMarkerRoutePreconditions(map, fixture, start);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *markersAction = window->findChild<QObject *>(QStringLiteral("markersAction"));
    QVERIFY(markersAction && QMetaObject::invokeMethod(markersAction, "trigger"));
    waitForLayers(window);
    auto *plan = window->findChild<QObject *>(QStringLiteral("planMarkerRouteAction"));
    QVERIFY(plan && QMetaObject::invokeMethod(plan, "trigger"));
    QTRY_VERIFY(item("markerRouteSelectAll") && item("markerRouteSelectAll")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("markerRouteSelectAll")));
    window->resize(580, 258);
    QTRY_COMPARE(window->width(), 580);
    QTRY_COMPARE(window->height(), 258);
    auto *cancel = item("cancelMarkerRoute");
    auto *navigate = item("navigateThroughMarkers");
    QTRY_VERIFY(cancel && navigate && cancel->isVisible() && navigate->isVisible());
    QPointF cancelPoint, navigatePoint;
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(cancel, cancelPoint));
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(navigate, navigatePoint));
    QVERIFY(!QRectF(cancel->mapToScene(QPointF()), cancel->size())
                 .intersects(QRectF(navigate->mapToScene(QPointF()), navigate->size())));
    QVERIFY(CheckedTouch::tapControl(window, touch, cancel));
    QCOMPARE(markers.activeRouteChoices(), originalChoices);
    QCOMPARE(map->routePlanner()->state(), RoutePlanner::Idle);
    window->resize(360, 580);
    QVERIFY(QMetaObject::invokeMethod(plan, "trigger"));
    QTRY_VERIFY(item("markerRouteSelectAll") && item("markerRouteSelectAll")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("markerRouteSelectAll")));
    for (const auto *name : {"markerRouteChoice0", "markerRouteChoice1", "markerRouteChoice2"})
        QTRY_VERIFY(item(name) && item(name)->property("checked").toBool());
    window->resize(580, 258);
    QTRY_COMPARE(window->width(), 580);
    for (const auto *name : {"markerRouteChoice0", "markerRouteChoice1", "markerRouteChoice2"})
        QVERIFY(item(name)->property("checked").toBool());
    navigate = item("navigateThroughMarkers");
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(navigate, navigatePoint));
    QVERIFY(CheckedTouch::tapControl(window, touch, navigate));
    QTRY_COMPARE_WITH_TIMEOUT(map->routePlanner()->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(map->routePlanner()->stops(), QList<QPointF>{middle});
    const auto points = map->routePlanner()->points();
    QVERIFY(!points.isEmpty());
    QVERIFY(QLineF(points.first(), start).length() < 0.001);
    QVERIFY(QLineF(points.last(), end).length() < 0.001);
}

static void openMarkerLocationRetry(QQuickWindow *window, QPointingDevice *touch)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *markersAction = window->findChild<QObject *>(QStringLiteral("markersAction"));
    QVERIFY(markersAction && QMetaObject::invokeMethod(markersAction, "trigger"));
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *planAction = window->findChild<QObject *>(QStringLiteral("planMarkerRouteAction"));
    QVERIFY(planAction && QMetaObject::invokeMethod(planAction, "trigger"));
    QTRY_VERIFY(item("markerRouteChoice2") && item("markerRouteChoice2")->width() > 0);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("planMarkerRouteDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->grabWindow();
    QTRY_VERIFY(item("navigateThroughMarkers") && !item("navigateThroughMarkers")->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("markerRouteChoice2")));
    QTRY_VERIFY(item("markerRouteChoice2")->property("checked").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("markerRouteFromLocation")));
    QTRY_VERIFY(item("markerRouteFromLocation")->property("checked").toBool());
    QTRY_VERIFY(item("navigateThroughMarkers")->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("navigateThroughMarkers")));
    QTRY_VERIFY(item("markerRouteLocationStatus") && item("markerRouteLocationStatus")->isVisible());
}

void MapMarkerTest::retriesMarkerRouteAfterLocationFix()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    QPointF middle;
    prepareMarkerItinerary(markers, fixture, start, end, middle);
    if (QTest::currentTestFailed())
        return;
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("markers"), QVariant::fromValue(&markers)},
                                          {QStringLiteral("location"), QVariant::fromValue(&location)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    QVERIFY(planner);
    checkMarkerRoutePreconditions(map, fixture, start);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(planner->state(), RoutePlanner::Idle);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    openMarkerLocationRetry(window, touch);
    if (QTest::currentTestFailed())
        return;
    auto *locationStatus = item("markerRouteLocationStatus");
    QTRY_VERIFY(locationStatus && locationStatus->isVisible());
    QCOMPARE(locationStatus->property("text").toString(),
             QStringLiteral("Waiting for your location. When it is available, tap Navigate again."));
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(location.waiting());
    const auto invalid = map->routeThroughMarkersResult({3}, true, false);
    QCOMPARE(invalid.value(QStringLiteral("error")).toString(), QStringLiteral("Select at least one active marker."));
    QVERIFY(!invalid.value(QStringLiteral("waiting")).toBool());
    emit source->errorOccurred(QGeoPositionInfoSource::AccessError);
    QVERIFY(!location.waiting());
    QTRY_COMPARE(locationStatus->property("text").toString(),
                 QStringLiteral("Location access is unavailable. Check location permissions and services."));
    source->report(start, 1);
    QTRY_COMPARE(locationStatus->property("text").toString(),
                 QStringLiteral("Location available. Tap Navigate to try again."));
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(CheckedTouch::tapControl(window, touch, item("navigateThroughMarkers")));
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    const auto points = planner->points();
    QVERIFY(!points.isEmpty());
    QVERIFY(QLineF(points.first(), start).length() < 0.001);
    QVERIFY(QLineF(points.last(), end).length() < 0.001);
}
static void checkMarkerRetryCleared(bool reset)
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    QPointF middle;
    prepareMarkerItinerary(markers, fixture, start, end, middle);
    if (QTest::currentTestFailed())
        return;
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("markers"), QVariant::fromValue(&markers)},
                                          {QStringLiteral("location"), QVariant::fromValue(&location)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    checkMarkerRoutePreconditions(map, fixture, start);
    if (QTest::currentTestFailed())
        return;
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    openMarkerLocationRetry(window, touch);
    if (QTest::currentTestFailed())
        return;
    auto *status = item("markerRouteLocationStatus");
    QTRY_VERIFY(status && status->isVisible());
    if (reset) {
        QVERIFY(markers.add(QStringLiteral("Extra"), QPointF(24.18, 56.92)));
        auto *error = item("markerRouteError");
        QTRY_VERIFY(error && error->isVisible());
        QCOMPARE(error->property("text").toString(), QStringLiteral("Markers changed. Select them again."));
    } else {
        QVERIFY(CheckedTouch::tapControl(window, touch, item("markerRouteSelectAll")));
        QVERIFY(CheckedTouch::tapControl(window, touch, item("markerRouteSelectAll")));
    }
    QTRY_VERIFY(!status->isVisible());
    source->report(start, 1);
    QTRY_VERIFY(location.coordinate().isValid());
    QVERIFY(!status->isVisible());
    if (reset) {
        auto *error = item("markerRouteError");
        QVERIFY(error && error->isVisible());
    }
}

void MapMarkerTest::clearsMarkerRouteRetryOnSelectionChange()
{
    checkMarkerRetryCleared(false);
}

void MapMarkerTest::clearsMarkerRouteRetryOnModelReset()
{
    checkMarkerRetryCleared(true);
}
