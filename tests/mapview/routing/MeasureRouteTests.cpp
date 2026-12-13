#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "routing/RouteGeometry.h"
#include "settings/ApplicationProfiles.h"

#include <QAccessible>
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtMath>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Utilities.h>
#include <routePlannerFrontEnd.h>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

void MapViewTest::preventsMeasurementEditDialogMapDrag()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *measurement = window->findChild<MeasureRoute *>();
    QVERIFY(map && measurement);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *action = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(measurement->append({24.159, 56.926}));
    QVERIFY(measurement->append({24.160, 56.926}));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [window, touch](QQuickItem *control) {
        const auto pos = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, pos, window);
        QTest::touchEvent(window, touch).release(0, pos, window);
    };
    const auto swipe = [window, touch](QPoint start, QPoint end) {
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
            QTest::qWait(20);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(300);
    };
    QTRY_VERIFY(item("measurementEditPoints") && item("measurementEditPoints")->isVisible());
    waitForLayers(window);
    tap(item("measurementEditPoints"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("measurementOptions"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("measurementSegmentOptions") && item("measurementSegmentOptions")->isVisible());
    const auto center = map->center();
    const auto start = sceneCenter(item("measurementSegmentOptions"));
    swipe(start, start - QPoint(0, 100));
    QCOMPARE(map->center(), center);
    QVERIFY(dialog->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    const auto prior = map->center();
    swipe(QPoint(180, 240), QPoint(300, 240));
    QTRY_VERIFY(map->center() != prior);
}

void MapViewTest::invalidatesApproximationOnMapReplacement()
{
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QList<QPointF> points{{24.159547, 56.92607}, {24.164, 56.925}, {24.169659, 56.923128}};
    MapView first;
    MapView second;
    MeasureRoute route;
    route.setMapView(&first);
    route.setRoutingMaps({fixture});
    for (const auto &point : points)
        QVERIFY(route.append(point));
    const auto original = route.points();
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
    QTRY_VERIFY_WITH_TIMEOUT(!route.approximating(), 30000);
    QVERIFY2(route.approximationPreview(), qPrintable(route.approximationError()));
    QSignalSpy changed(&route, &MeasureRoute::changed);
    route.setMapView(&second);
    QCOMPARE(changed.size(), 1);
    QVERIFY(!route.approximationPreview());
    QVERIFY(!route.applyApproximation());
    QCOMPARE(route.points(), original);

    route.setRoutingMaps({fixture});
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
    // The watcher completion is delivered on the UI thread, so replacing the
    // owner before returning to the event loop deterministically precedes it.
    route.setMapView(&first);
    QVERIFY(route.approximating());
    QTRY_VERIFY_WITH_TIMEOUT(!route.approximating(), 30000);
    QVERIFY(!route.approximationPreview());
    QVERIFY(route.approximationError().isEmpty());
    QCOMPARE(route.points(), original);

    auto owner = std::make_unique<MapView>();
    route.setMapView(owner.get());
    route.setRoutingMaps({fixture});
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
    QTRY_VERIFY_WITH_TIMEOUT(!route.approximating(), 30000);
    QVERIFY2(route.approximationPreview(), qPrintable(route.approximationError()));
    changed.clear();
    owner.reset();
    QCOMPARE(route.mapView(), nullptr);
    QCOMPARE(changed.size(), 1);
    QVERIFY(!route.approximationPreview());
    QVERIFY(!route.applyApproximation());
    QCOMPARE(route.points(), original);

    owner = std::make_unique<MapView>();
    route.setMapView(owner.get());
    route.setRoutingMaps({fixture});
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
    owner.reset();
    QTRY_VERIFY_WITH_TIMEOUT(!route.approximating(), 30000);
    QVERIFY(!route.approximationPreview());
    QVERIFY(route.approximationError().isEmpty());
    QCOMPARE(route.points(), original);

    route.setMapView(&first);
    route.setRoutingMaps({fixture});
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
    QTRY_VERIFY_WITH_TIMEOUT(!route.approximating(), 30000);
    QVERIFY2(route.approximationPreview(), qPrintable(route.approximationError()));
    QCOMPARE(route.points(), original);
}

void MapViewTest::exportsMeasuredApproximationTimeAcrossGaps()
{
    const auto start = QDateTime::fromMSecsSinceEpoch(1700000000000, QTimeZone::UTC);
    auto geometry = std::make_shared<RouteProvider::RouteGeometry>();
    geometry->segments = {
        RoutePlannerFrontEnd::generateStraightLineSegment(5, {{50, 20}, {50, 20.001}}),
        RoutePlannerFrontEnd::generateStraightLineSegment(10, {{50, 20.004}, {50, 20.005}}),
        RoutePlannerFrontEnd::generateStraightLineSegment(20, {{50, 20.005}, {50, 20.006}})
    };
    RouteProvider::Route leg;
    leg.geometry = geometry;
    const auto gpx = RouteProvider::exportMeasurement({{20, 50}, {20.006, 50}}, {{}, {}}, {leg}, start);
    const auto segment = gpx->tracks.first()->segments.first();
    QCOMPARE(segment->points.size(), 5);
    QCOMPARE(segment->routeSegments.size(), 4);
    // Check native positions independently of the distance calculation below.
    // Both ends of the gap survive, but the shared endpoint occurs only once.
    const auto checkEndpoints = [&](int road, int first, int last) {
        const auto &native = geometry->segments.at(road);
        const auto a = native->getPoint(native->getStartPointIndex());
        const auto b = native->getPoint(native->getEndPointIndex());
        QCOMPARE(segment->points.at(first)->position.latitude, a.lat);
        QCOMPARE(segment->points.at(first)->position.longitude, a.lon);
        QCOMPARE(segment->points.at(last)->position.latitude, b.lat);
        QCOMPARE(segment->points.at(last)->position.longitude, b.lon);
    };
    checkEndpoints(0, 0, 1);
    checkEndpoints(1, 2, 3);
    checkEndpoints(2, 3, 4);
    const auto &endExtensions = gpx->routes.first()->points.last()->extensions;
    QCOMPARE(endExtensions.size(), 1);
    QCOMPARE(endExtensions.first()->name, QStringLiteral("trkpt_idx"));
    QCOMPARE(endExtensions.first()->value, QStringLiteral("4"));

    const QList<double> speeds = {5, 5, 10, 20, 20};
    const QList<double> edgeSpeeds = {5, 10, 10, 20};
    auto expected = start;
    for (qsizetype i = 0; i < segment->points.size(); ++i) {
        const auto &point = segment->points.at(i);
        QCOMPARE(point->timestamp, expected);
        QCOMPARE(point->speed, speeds.at(i));
        if (i + 1 < segment->points.size()) {
            const auto distance = OsmAnd::Utilities::distance(point->position, segment->points.at(i + 1)->position);
            QVERIFY(distance > 0);
            expected = expected.addMSecs(static_cast<qint64>(distance / edgeSpeeds.at(i) * 1000));
        }
    }

    // A zero-speed first road consumes no time; the shared point uses the
    // following road's speed.
    geometry->segments = {
        RoutePlannerFrontEnd::generateStraightLineSegment(0, {{50, 20}, {50, 20.001}}),
        RoutePlannerFrontEnd::generateStraightLineSegment(5, {{50, 20.001}, {50, 20.002}})
    };
    const auto zeroGpx = RouteProvider::exportMeasurement({{20, 50}, {20.002, 50}}, {{}, {}}, {leg}, start);
    const auto zeroPoints = zeroGpx->tracks.first()->segments.first()->points;
    QCOMPARE(zeroPoints.size(), 3);
    QCOMPARE(zeroPoints.at(0)->timestamp, start);
    QCOMPARE(zeroPoints.at(1)->timestamp, start);
    QCOMPARE(zeroPoints.at(0)->speed, 0.0);
    QCOMPARE(zeroPoints.at(1)->speed, 5.0);
    const auto distance = OsmAnd::Utilities::distance(zeroPoints.at(1)->position, zeroPoints.at(2)->position);
    QVERIFY(distance > 0);
    QCOMPARE(zeroPoints.at(2)->timestamp, start.addMSecs(static_cast<qint64>(distance / 5 * 1000)));

    // The zero-speed edge fits, but the next edge would overflow. Keep only
    // the source timestamp, without publishing a partially timed track.
    const auto anchor = QDateTime::fromMSecsSinceEpoch(std::numeric_limits<qint64>::max() - 1, QTimeZone::UTC);
    QVERIFY(anchor.isValid());
    const auto overflow = RouteProvider::exportMeasurement({{20, 50}, {20.002, 50}}, {{}, {}}, {leg}, anchor);
    const auto points = overflow->tracks.first()->segments.first()->points;
    QCOMPARE(points.size(), 3);
    QCOMPARE(points.first()->timestamp, anchor);
    QVERIFY(!points.at(1)->timestamp.isValid());
    QVERIFY(!points.at(2)->timestamp.isValid());
}

void MapViewTest::importsRouteOnlyProfiles()
{
    QBuffer input;
    input.setData(R"xml(<gpx version="1.1" creator="test"
        xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
        <rte><rtept lat="57" lon="24"><extensions><osmand:profile>car</osmand:profile></extensions></rtept>
        <rtept lat="57" lon="24.5"/></rte></gpx>)xml");
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto document = OsmAnd::GpxDocument::loadFrom(input);
    QVERIFY(document);
    MeasureRoute explicitRoute;
    QVERIFY(explicitRoute.load(*document, -1, 0));
    QVERIFY(explicitRoute.hasRoutedLegs());
    QVERIFY(!explicitRoute.routingError().isEmpty());
    QVERIFY(!explicitRoute.toGpx());
    MeasureRoute automaticRoute;
    QVERIFY(automaticRoute.load(*document));
    QCOMPARE(automaticRoute.points(), explicitRoute.points());
    QCOMPARE(automaticRoute.hasRoutedLegs(), explicitRoute.hasRoutedLegs());
    QCOMPARE(automaticRoute.routingError(), explicitRoute.routingError());
    QVERIFY(!automaticRoute.toGpx());
}

void MapViewTest::normalizesPlainTrackExtensionsOnSave()
{
    QBuffer input;
    input.setData(R"xml(<gpx version="1.1" creator="test"
        xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
        <trk><trkseg>
        <trkpt lat="57" lon="24"/>
        <trkpt lat="57.1" lon="24.1"><ele>123</ele><time>2026-12-01T10:01:00Z</time>
            <extensions><osmand:profile>default</osmand:profile><osmand:trkpt_idx>7</osmand:trkpt_idx>
                <osmand:sample>keep</osmand:sample></extensions></trkpt>
        <trkpt lat="57.2" lon="24.2"/>
        </trkseg></trk></gpx>)xml");
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto document = OsmAnd::GpxDocument::loadFrom(input);
    QVERIFY(document);
    MeasureRoute route;
    QVERIFY(route.load(*document, 0));
    QCOMPARE(route.points().size(), 3);
    const auto &source = document->tracks.first()->segments.first()->points.at(1);
    const auto original = source->getValues();
    QCOMPARE(original.value(QStringLiteral("profile")).toString(), QStringLiteral("default"));
    QCOMPARE(original.value(QStringLiteral("trkpt_idx")).toString(), QStringLiteral("7"));
    const auto exported = route.toGpx();
    QVERIFY(exported);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("plain.gpx"));
    QVERIFY(exported->saveTo(path, QStringLiteral("OsmAndRouterV2")));
    QCOMPARE(source->getValues(), original);

    // As in GpxUtilities, profile and trkpt_idx belong to route points only.
    const auto saved = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(saved);
    QVERIFY(saved->routes.isEmpty());
    QCOMPARE(saved->tracks.size(), 1);
    QCOMPARE(saved->tracks.first()->segments.size(), 1);
    const auto &points = saved->tracks.first()->segments.first()->points;
    QCOMPARE(points.size(), 3);
    const auto values = points.at(1)->getValues();
    QVERIFY(!values.contains(QStringLiteral("profile")));
    QVERIFY(!values.contains(QStringLiteral("trkpt_idx")));
    QCOMPARE(values.value(QStringLiteral("sample")).toString(), QStringLiteral("keep"));
    QCOMPARE(points.at(1)->elevation, 123.);
    QCOMPARE(points.at(1)->timestamp, QDateTime::fromString(QStringLiteral("2026-12-01T10:01:00Z"), Qt::ISODate));

    // Android removes only the exact gap profile from route points; ordinary
    // and unknown route profiles and the route-point index survive export.
    QBuffer routeInput;
    routeInput.setData(R"xml(<gpx version="1.1" creator="test"
        xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
        <rte><rtept lat="57" lon="24"><extensions><osmand:profile>gap</osmand:profile>
            <osmand:trkpt_idx>0</osmand:trkpt_idx></extensions></rtept>
        <rtept lat="57.1" lon="24.1"><extensions><osmand:profile>default</osmand:profile>
            <osmand:trkpt_idx>1</osmand:trkpt_idx></extensions></rtept>
        <rtept lat="57.2" lon="24.2"><extensions><osmand:profile>custom_missing</osmand:profile>
            <osmand:trkpt_idx>2</osmand:trkpt_idx></extensions></rtept></rte></gpx>)xml");
    QVERIFY(routeInput.open(QIODevice::ReadOnly));
    const auto routeDocument = OsmAnd::GpxDocument::loadFrom(routeInput);
    QVERIFY(routeDocument);
    const auto routePath = directory.filePath(QStringLiteral("route-profiles.gpx"));
    QVERIFY(routeDocument->saveTo(routePath, QStringLiteral("OsmAndRouterV2")));
    const auto routeSaved = OsmAnd::GpxDocument::loadFrom(routePath);
    QVERIFY(routeSaved);
    QCOMPARE(routeSaved->routes.size(), 1);
    const auto &routePoints = routeSaved->routes.first()->points;
    QCOMPARE(routePoints.size(), 3);
    QVERIFY(!routePoints.at(0)->getValues().contains(QStringLiteral("profile")));
    QCOMPARE(routePoints.at(0)->getValues().value(QStringLiteral("trkpt_idx")).toString(), QStringLiteral("0"));
    QCOMPARE(routePoints.at(1)->getValues().value(QStringLiteral("profile")).toString(), QStringLiteral("default"));
    QCOMPARE(routePoints.at(1)->getValues().value(QStringLiteral("trkpt_idx")).toString(), QStringLiteral("1"));
    QCOMPARE(routePoints.at(2)->getValues().value(QStringLiteral("profile")).toString(), QStringLiteral("custom_missing"));
    QCOMPARE(routePoints.at(2)->getValues().value(QStringLiteral("trkpt_idx")).toString(), QStringLiteral("2"));
}

void MapViewTest::discardsCancelledApproximation()
{
    struct Control {
        QSemaphore started;
        QSemaphore release;
        std::atomic<int> calls{0};
        std::atomic<bool> observedCancellation{false};
    };
    auto control = std::make_shared<Control>();
    MeasureRoute route([control](const QList<QUrl> &, const QList<QPointF> &points,
                                 const QString &, double distance, const RouteProvider::Options &,
                                 const std::shared_ptr<RouteProvider::ApproximationProgress> &progress) {
        const int call = ++control->calls;
        if (call == 1) {
            control->started.release();
            control->release.acquire();
            control->observedCancellation.store(progress->cancelled.load());
        }
        RouteProvider::Route result;
        if (distance == 100)
            result.error = QStringLiteral("synthetic failure");
        else
            result.points = points;
        return result;
    }, nullptr);
    struct ReleaseOnExit {
        std::shared_ptr<Control> control;
        ~ReleaseOnExit() { control->release.release(); }
    } release{control};
    QVERIFY(route.append(QPointF(24, 57)));
    QVERIFY(route.append(QPointF(24.01, 57.01)));
    const auto original = route.points();
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 50));
    QTRY_VERIFY(control->started.available() > 0);
    QVERIFY(control->started.tryAcquire());
    route.cancelApproximation();
    QVERIFY(route.approximating());
    QVERIFY(!route.previewApproximation(QStringLiteral("car"), 75));
    control->release.release();
    QTRY_VERIFY(!route.approximating());
    QVERIFY(control->observedCancellation.load());
    QVERIFY(!route.approximationPreview());
    QCOMPARE(route.points(), original);
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 100));
    QTRY_VERIFY(!route.approximating());
    QCOMPARE(route.approximationError(), QStringLiteral("synthetic failure"));
    QVERIFY(!route.approximationPreview());
    QCOMPARE(route.points(), original);
    QVERIFY(route.previewApproximation(QStringLiteral("car"), 75));
    QTRY_VERIFY(!route.approximating());
    QVERIFY(route.approximationError().isEmpty());
    QVERIFY(route.approximationPreview());
    QCOMPARE(control->calls.load(), 3);
    QCOMPARE(route.points(), original);
}

void MapViewTest::editsMeasuredRoute()
{
    MeasureRoute branched;
    QVERIFY(branched.append({20, 50}));
    QVERIFY(branched.append({21, 50}));
    QVERIFY(branched.append({22, 50}));
    branched.markSaved();
    QVERIFY(!branched.modified());
    QVERIFY(branched.undo());
    QVERIFY(branched.undo());
    QVERIFY(branched.modified());
    QVERIFY(branched.redo());
    QVERIFY(branched.modified());
    QVERIFY(branched.redo());
    QVERIFY(!branched.modified());
    QVERIFY(branched.undo());
    QVERIFY(branched.undo());
    QVERIFY(branched.append({23, 50}));
    QVERIFY(branched.append({24, 50}));
    QVERIFY(branched.modified());
    QVERIFY(!branched.canRedo());
    QVERIFY(branched.undo());
    QVERIFY(branched.undo());
    QVERIFY(branched.modified());
    QVERIFY(branched.redo());
    QVERIFY(branched.redo());
    QVERIFY(branched.modified());
    branched.markSaved();
    QVERIFY(!branched.modified());
    QVERIFY(branched.undo());
    QVERIFY(branched.modified());
    QVERIFY(branched.redo());
    QVERIFY(!branched.modified());

    MeasureRoute route;
    const QPointF a(24, 57);
    const QPointF b(25, 57);
    const QPointF middle(24.5, 57);
    QVERIFY(!route.append({200, 57}));
    QVERIFY(!route.addBefore(0, a));
    QVERIFY(!route.canUndo());
    QVERIFY(route.append(a));
    // Programmatic editing still accepts coincident points.
    QVERIFY(route.append(a));
    QVERIFY(route.undo());
    QVERIFY(route.append(b));
    QVERIFY(route.distanceMeters() > 60000 && route.distanceMeters() < 61000);
    QVERIFY(route.addBefore(1, middle));
    QCOMPARE(route.selectedIndex(), 1);
    QVERIFY(route.movePoint(1, {24.5, 58}));
    QVERIFY(route.distanceMeters() > 200000);
    QVERIFY(route.undo());
    QCOMPARE(route.points().at(1).toPointF(), middle);
    QVERIFY(route.redo());
    QCOMPARE(route.points().at(1).toPointF(), QPointF(24.5, 58));
    QVERIFY(route.reverse());
    QCOMPARE(route.points().first().toPointF(), b);
    QVERIFY(route.removePoint(1));
    QVERIFY(route.addAfter(1, middle));
    QCOMPARE(route.points().last().toPointF(), middle);
    QVERIFY(route.clear());
    QVERIFY(route.undo());
    QCOMPARE(route.points().size(), 3);
    QVERIFY(route.append(b));
    QVERIFY(!route.canRedo());
    route.reset();
    QCOMPARE(route.selectedIndex(), -1);
    QVERIFY(route.points().isEmpty());
    QVERIFY(!route.canUndo() && !route.canRedo());
    QVERIFY(!route.setRoutingProfile(QStringLiteral("public_transport"), MeasureRoute::EntireRoute));
    QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::BeforePoint));
    QVERIFY(route.append(a));
    QVERIFY(route.append(middle));
    QVERIFY(route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
    QVERIFY(!route.hasRoutedLegs());
    QVERIFY(route.append(b));
    QVERIFY(route.hasRoutedLegs());
    QVERIFY(!route.routingError().isEmpty());
    QVERIFY(!route.toGpx());
    route.setSelectedIndex(1);
    QVERIFY(route.setRoutingProfile({}, MeasureRoute::AfterPoint));
    QVERIFY(!route.hasRoutedLegs());
    QVERIFY(route.routingError().isEmpty());
    QVERIFY(route.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::BeforePoint));
    QVERIFY(route.hasRoutedLegs());
    QVERIFY(route.undo());
    QVERIFY(!route.hasRoutedLegs());
    QVERIFY(route.redo());
    QVERIFY(route.hasRoutedLegs());

    {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const auto customCar = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Custom car"));
    QVERIFY(!customCar.isEmpty());
    MeasureRoute reversed;
    reversed.setApplicationProfiles(&profiles);
    QVERIFY(reversed.setRoutingProfile(customCar, MeasureRoute::NewPoints));
    QVERIFY(reversed.append(a));
    QVERIFY(reversed.append(middle));
    QVERIFY(reversed.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::NewPoints));
    QVERIFY(reversed.reverse());
    QCOMPARE(reversed.routingProfile(), customCar);
    QVERIFY(reversed.undo());
    QCOMPARE(reversed.routingProfile(), QStringLiteral("bicycle"));
    QVERIFY(reversed.redo());
    QCOMPARE(reversed.routingProfile(), customCar);

    MeasureRoute reversedGap;
    for (int i = 0; i < 6; ++i)
        QVERIFY(reversedGap.append({24 + i * .01, 57}));
    QVERIFY(reversedGap.editPoint(2, MeasureRoute::SplitAfter));
    QVERIFY(reversedGap.removePoint(2));
    QVERIFY(reversedGap.removePoint(1));
    QVERIFY(reversedGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
    QVERIFY(reversedGap.reverse());
    QCOMPARE(reversedGap.routingProfile(), QString());
    QVERIFY(reversedGap.append(b));
    QCOMPARE(reversedGap.paths().size(), 3);
    QVERIFY(!reversedGap.hasRoutedLegs());
    }

    // Appending after reversal uses the original first point's profile.
    for (const auto &firstProfile : {QString(), QStringLiteral("car")}) {
        const auto otherProfile = firstProfile.isEmpty() ? QStringLiteral("car") : QString();
        MeasureRoute reversedAppend;
        if (!firstProfile.isEmpty())
            QVERIFY(reversedAppend.setRoutingProfile(firstProfile, MeasureRoute::NewPoints));
        QVERIFY(reversedAppend.append(a));
        QVERIFY(reversedAppend.append(middle));
        QVERIFY(reversedAppend.setRoutingProfile(otherProfile, MeasureRoute::NewPoints));
        QVERIFY(reversedAppend.append(b));
        QVERIFY(reversedAppend.reverse());
        QCOMPARE(reversedAppend.routingProfile(), firstProfile);
        QVERIFY(reversedAppend.undo());
        QCOMPARE(reversedAppend.routingProfile(), otherProfile);
        QVERIFY(reversedAppend.redo());
        QCOMPARE(reversedAppend.routingProfile(), firstProfile);
        QVERIFY(reversedAppend.append({23.5, 57}));
        reversedAppend.setSelectedIndex(2);
        QVERIFY(!reversedAppend.setRoutingProfile(firstProfile, MeasureRoute::OutgoingLeg));
        QVERIFY(reversedAppend.setRoutingProfile(otherProfile, MeasureRoute::OutgoingLeg));
    }

    // Unknown imported route modes fall back after reversal, while undo
    // restores the imported editing mode.
    OsmAnd::GpxDocument unknownDocument;
    auto unknownRoute = std::make_shared<OsmAnd::GpxDocument::Route>();
    for (const auto &location : {a, middle}) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {location.y(), location.x()};
        auto profile = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
        profile->name = QStringLiteral("profile");
        profile->value = QStringLiteral("missing_custom_profile");
        point->addExtension(profile);
        unknownRoute->points.append(point);
    }
    unknownDocument.routes.append(unknownRoute);
    MeasureRoute reversedUnknown;
    QVERIFY(reversedUnknown.load(unknownDocument, -1, 0));
    QCOMPARE(reversedUnknown.routingProfile(), QStringLiteral("missing_custom_profile"));
    QVERIFY(reversedUnknown.reverse());
    QCOMPARE(reversedUnknown.routingProfile(), QString());
    QVERIFY(reversedUnknown.undo());
    QCOMPARE(reversedUnknown.routingProfile(), QStringLiteral("missing_custom_profile"));
    QVERIFY(reversedUnknown.redo());
    QCOMPARE(reversedUnknown.routingProfile(), QString());

    // ADD_BEFORE copies the following point's outgoing profile, not the
    // incoming leg's profile. Clearing the original incoming leg must not
    // remove the new outgoing leg.
    MeasureRoute before;
    QVERIFY(before.append(a));
    QVERIFY(before.append(middle));
    QVERIFY(before.append(b));
    before.setSelectedIndex(1);
    QVERIFY(before.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    const auto beforeFailure = before.points();
    QVERIFY(!before.addBefore(1, {200, 57}));
    QCOMPARE(before.points(), beforeFailure);
    QVERIFY(before.addBefore(1, {24.25, 57}));
    before.setSelectedIndex(2);
    QVERIFY(before.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(before.hasRoutedLegs());
    before.setSelectedIndex(1);
    QVERIFY(before.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(!before.hasRoutedLegs());
    QVERIFY(before.undo());
    QVERIFY(before.hasRoutedLegs());
    QVERIFY(before.undo());
    QVERIFY(before.hasRoutedLegs());
    QVERIFY(before.undo());
    QCOMPARE(before.points().size(), 3);
    QVERIFY(before.redo());
    QCOMPARE(before.points().size(), 4);
    QVERIFY(before.hasRoutedLegs());

    MeasureRoute straightFollowing;
    QVERIFY(straightFollowing.append(a));
    QVERIFY(straightFollowing.append(middle));
    QVERIFY(straightFollowing.append(b));
    straightFollowing.setSelectedIndex(1);
    QVERIFY(straightFollowing.setRoutingProfile(QStringLiteral("car"), MeasureRoute::IncomingLeg));
    QVERIFY(straightFollowing.addBefore(1, {24.25, 57}));
    straightFollowing.setSelectedIndex(1);
    QVERIFY(straightFollowing.setRoutingProfile({}, MeasureRoute::IncomingLeg));
    QVERIFY(!straightFollowing.hasRoutedLegs());
    QVERIFY(straightFollowing.undo());
    QVERIFY(straightFollowing.hasRoutedLegs());

    // At either endpoint an existing straight following point still wins over
    // the active new-points mode; Android only falls back when no point exists.
    for (const int selected : {0, 2}) {
        MeasureRoute endpoint;
        QVERIFY(endpoint.append(a));
        QVERIFY(endpoint.append(middle));
        QVERIFY(endpoint.append(b));
        QVERIFY(endpoint.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
        QVERIFY(endpoint.addBefore(selected, {24.25, 57}));
        QVERIFY(!endpoint.hasRoutedLegs());
        QVERIFY(endpoint.undo());
        QCOMPARE(endpoint.points().size(), 3);
        QVERIFY(endpoint.redo());
        QVERIFY(!endpoint.hasRoutedLegs());
    }

    MeasureRoute firstRouted;
    QVERIFY(firstRouted.append(a));
    QVERIFY(firstRouted.append(middle));
    firstRouted.setSelectedIndex(0);
    QVERIFY(firstRouted.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    QVERIFY(firstRouted.addBefore(0, {24.25, 57}));
    firstRouted.setSelectedIndex(1);
    QVERIFY(firstRouted.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(firstRouted.hasRoutedLegs());
    firstRouted.setSelectedIndex(0);
    QVERIFY(firstRouted.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(!firstRouted.hasRoutedLegs());

    // Explicit route import retains the final control point's profile. A new
    // point before it must use that profile even when the incoming leg is flat.
    QTemporaryDir importedDirectory;
    QVERIFY(importedDirectory.isValid());
    const auto importedPath = importedDirectory.filePath(QStringLiteral("final-profile.gpx"));
    QFile importedFile(importedPath);
    QVERIFY(importedFile.open(QIODevice::WriteOnly));
    const QByteArray importedGpx = R"(<?xml version="1.0" encoding="UTF-8"?>
<gpx version="1.1" creator="OsmAndRouterV2" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
<rte><rtept lat="57" lon="24"/><rtept lat="57" lon="24.5"><extensions><osmand:profile>car</osmand:profile></extensions></rtept></rte>
</gpx>)";
    QCOMPARE(importedFile.write(importedGpx), qint64(importedGpx.size()));
    importedFile.close();
    const auto importedDocument = OsmAnd::GpxDocument::loadFrom(importedPath);
    QVERIFY(importedDocument);
    MeasureRoute importedFinal;
    QVERIFY(importedFinal.load(*importedDocument, -1, 0));
    QCOMPARE(importedFinal.points().size(), 2);
    QVERIFY(!importedFinal.hasRoutedLegs());
    QVERIFY(importedFinal.addBefore(1, {24.25, 57}));
    QVERIFY(importedFinal.hasRoutedLegs());
    importedFinal.setSelectedIndex(1);
    QVERIFY(importedFinal.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(!importedFinal.hasRoutedLegs());
    QVERIFY(importedFinal.undo());
    QVERIFY(importedFinal.hasRoutedLegs());
    QVERIFY(importedFinal.undo());
    QCOMPARE(importedFinal.points().size(), 2);
    QVERIFY(importedFinal.redo());
    QVERIFY(importedFinal.hasRoutedLegs());

    // Exercise actual routed geometry and the native GPX writer/parser; merely
    // inspecting an in-memory document does not establish profile persistence.
    MeasureRoute persisted;
    persisted.setRoutingMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))});
    QVERIFY(persisted.append({24.159547, 56.92607}));
    QVERIFY(persisted.append({24.164, 56.925}));
    QVERIFY(persisted.append({24.169659, 56.923128}));
    persisted.setSelectedIndex(1);
    QVERIFY(persisted.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    QVERIFY(persisted.addBefore(1, {24.162, 56.9255}));
    QTRY_VERIFY_WITH_TIMEOUT(!persisted.calculating(), 30000);
    QVERIFY2(persisted.routingError().isEmpty(), qPrintable(persisted.routingError()));
    const auto document = persisted.toGpx();
    QVERIFY(document);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("add-before.gpx"));
    QVERIFY(document->saveTo(path, QStringLiteral("OsmAndRouterV2")));
    const auto reloaded = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(reloaded);
    MeasureRoute restored;
    QVERIFY(restored.load(*reloaded));
    QCOMPARE(restored.points(), persisted.points());
    QVERIFY(restored.hasRoutedLegs());
    restored.setSelectedIndex(2);
    QVERIFY(restored.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(restored.hasRoutedLegs());
    restored.setSelectedIndex(1);
    QVERIFY(restored.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(!restored.hasRoutedLegs());
    QVERIFY(restored.undo());
    QVERIFY(restored.hasRoutedLegs());
    // Add after inherits the final point's profile; ordinary append uses the
    // editing mode, which can differ from the final point's profile.
    MeasureRoute afterLast;
    QVERIFY(afterLast.append(a));
    QVERIFY(afterLast.append(middle));
    QVERIFY(afterLast.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
    QVERIFY(afterLast.addAfter(1, b));
    QVERIFY(!afterLast.hasRoutedLegs());
    QCOMPARE(afterLast.routingProfile(), QStringLiteral("car"));
    QVERIFY(afterLast.undo());
    QCOMPARE(afterLast.points().size(), 2);
    QVERIFY(afterLast.redo());
    QVERIFY(!afterLast.hasRoutedLegs());
    QVERIFY(afterLast.undo());
    QVERIFY(afterLast.append(b));
    QVERIFY(afterLast.hasRoutedLegs());

    // A terminal gap starts a separate segment in the editing mode.
    MeasureRoute terminalGap;
    QVERIFY(terminalGap.append(a));
    QVERIFY(terminalGap.append(middle));
    QVERIFY(terminalGap.editPoint(1, MeasureRoute::NewSegment));
    QVERIFY(terminalGap.append(b));
    QVERIFY(terminalGap.removePoint(2));
    QVERIFY(terminalGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
    QVERIFY(terminalGap.addAfter(1, b));
    QCOMPARE(terminalGap.paths().size(), 2);
    QVERIFY(!terminalGap.hasRoutedLegs());
    QVERIFY(terminalGap.undo());
    QVERIFY(terminalGap.redo());
    QVERIFY(terminalGap.setRoutingProfile({}, MeasureRoute::NewPoints));
    QVERIFY(terminalGap.addAfter(2, {26, 57}));
    QCOMPARE(terminalGap.paths().size(), 2);
    QVERIFY(terminalGap.hasRoutedLegs());
}

void MapViewTest::coalescesApproximationDialogRequests()
{
    QSemaphore started;
    QSemaphore release;
    std::atomic<int> calls{0};
    std::atomic<int> firstDistance{-1};
    std::atomic<int> secondDistance{-1};
    MeasureRoute route([&](const QList<QUrl> &, const QList<QPointF> &points, const QString &,
                           double distance, const RouteProvider::Options &,
                           const std::shared_ptr<RouteProvider::ApproximationProgress> &) {
        const int call = ++calls;
        if (call == 1 || call == 4) {
            if (call == 1)
                firstDistance.store(int(distance));
            started.release();
            release.acquire();
        } else if (call == 2) {
            secondDistance.store(int(distance));
        }
        RouteProvider::Route result;
        if (distance == 65)
            result.error = QStringLiteral("synthetic failure");
        else
            result.points = points;
        return result;
    }, nullptr);
    const auto releaseWorker = qScopeGuard([&] { release.release(); });
    QVERIFY(route.append({24, 57}));
    QVERIFY(route.append({24.01, 57.01}));
    const auto original = route.points();

    QQmlEngine engine;
    QQmlEngine::setObjectOwnership(&route, QQmlEngine::CppOwnership);
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls as Controls
        import Osmlin
        Controls.ApplicationWindow {
            width: 390; height: 720; visible: true
            required property MeasureRoute testEditor
            MeasureRoutePanel {
                anchors.fill: parent
                editor: testEditor
                canSave: false
                canNavigate: false
                suggestedName: ""
            }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> root(component.createWithInitialProperties(
        {{QStringLiteral("testEditor"), QVariant::fromValue(&route)}}));
    QVERIFY2(root, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(root.get());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *panel = window->findChild<QObject *>(QStringLiteral("measureRoutePanel"));
    QVERIFY(panel && QMetaObject::invokeMethod(panel, "openApproximation"));
    QTRY_COMPARE(started.available(), 1);
    started.acquire();
    QCOMPARE(firstDistance.load(), 50);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("approximationDistance") && item("approximationDistance")->isVisible());
    auto *slider = item("approximationDistance");
    auto *apply = item("applyApproximation");
    QVERIFY(apply && !apply->isEnabled());
    slider->forceActiveFocus();
    QTRY_VERIFY(slider->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Plus);
    QTRY_COMPARE(slider->property("value").toInt(), 55);
    QTest::keyClick(window, Qt::Key_Plus);
    QTRY_COMPARE(slider->property("value").toInt(), 60);
    QVERIFY(!apply->isEnabled());
    release.release();
    QTRY_VERIFY(!route.approximating() && route.approximationPreview());
    QCOMPARE(calls.load(), 2);
    QCOMPARE(secondDistance.load(), 60);
    QVERIFY(apply->isEnabled());
    QCOMPARE(route.points(), original);

    QTest::keyClick(window, Qt::Key_Plus);
    QTRY_COMPARE(slider->property("value").toInt(), 65);
    QTRY_COMPARE(route.approximationError(), QStringLiteral("synthetic failure"));
    QVERIFY(!apply->isEnabled());
    QVERIFY(!route.approximationPreview());
    QCOMPARE(route.points(), original);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("approximationDistance") || !item("approximationDistance")->isVisible());

    QVERIFY(QMetaObject::invokeMethod(panel, "openApproximation"));
    QTRY_COMPARE(started.available(), 1);
    QCOMPARE(calls.load(), 4);
    QTRY_VERIFY(item("approximationDistance") && item("approximationDistance")->isVisible());
    QVERIFY(item("applyApproximation") && !item("applyApproximation")->isEnabled());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("approximationDistance") || !item("approximationDistance")->isVisible());
    release.release();
    QTRY_VERIFY(!route.approximating());
    QCOMPARE(calls.load(), 4);
    QVERIFY(!route.approximationPreview());
    QCOMPARE(route.points(), original);
}


void MapViewTest::editsMeasurementSegments()
{
    // A pending new segment is a terminal gap even before its first point.
    MeasureRoute pendingMode;
    for (int i = 0; i < 4; ++i)
        QVERIFY(pendingMode.append({24 + i * .01, 57}));
    QVERIFY(pendingMode.setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
    QVERIFY(pendingMode.editPoint(3, MeasureRoute::NewSegment));
    const auto pendingPoints = pendingMode.points();
    QVERIFY(pendingMode.removePoint(3));
    QVERIFY(pendingMode.startingSegment());
    QCOMPARE(pendingMode.points(), pendingPoints.first(3));
    QVERIFY(pendingMode.undo());
    QVERIFY(pendingMode.startingSegment());
    QCOMPARE(pendingMode.points(), pendingPoints);
    pendingMode.setSelectedIndex(1);
    QVERIFY(pendingMode.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::BeforePoint));
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("bicycle"));
    QVERIFY(pendingMode.undo());
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("car"));
    QVERIFY(pendingMode.redo());
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("bicycle"));
    QVERIFY(pendingMode.setRoutingProfile(QStringLiteral("pedestrian"), MeasureRoute::EntireRoute));
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("pedestrian"));
    QVERIFY(pendingMode.undo());
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("bicycle"));
    QVERIFY(pendingMode.append({24.05, 57}));
    QVERIFY(pendingMode.append({24.06, 57}));
    QCOMPARE(pendingMode.paths().size(), 2);
    QCOMPARE(pendingMode.routingProfile(), QStringLiteral("bicycle"));

    MeasureRoute finalMode;
    for (int i = 0; i < 4; ++i)
        QVERIFY(finalMode.append({24 + i * .01, 57}));
    QVERIFY(finalMode.setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
    QVERIFY(finalMode.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::NewPoints));
    finalMode.setSelectedIndex(2);
    QVERIFY(finalMode.setRoutingProfile(QStringLiteral("pedestrian"), MeasureRoute::BeforePoint));
    QCOMPARE(finalMode.routingProfile(), QStringLiteral("car"));
    QVERIFY(finalMode.undo());
    QCOMPARE(finalMode.routingProfile(), QStringLiteral("bicycle"));
    QVERIFY(finalMode.redo());
    QCOMPARE(finalMode.routingProfile(), QStringLiteral("car"));

    MeasureRoute terminalMode;
    for (int i = 0; i < 4; ++i)
        QVERIFY(terminalMode.append({24 + i * .01, 57}));
    QVERIFY(terminalMode.editPoint(3, MeasureRoute::NewSegment));
    QVERIFY(terminalMode.append({24.05, 57}));
    QVERIFY(terminalMode.removePoint(4));
    terminalMode.setSelectedIndex(1);
    QVERIFY(terminalMode.setRoutingProfile(QStringLiteral("car"), MeasureRoute::BeforePoint));
    QCOMPARE(terminalMode.routingProfile(), QStringLiteral("car"));
    QVERIFY(terminalMode.undo());
    QVERIFY(terminalMode.routingProfile().isEmpty());
    QVERIFY(terminalMode.redo());
    QVERIFY(terminalMode.append({24.08, 57}));
    QCOMPARE(terminalMode.paths().size(), 2);
    QCOMPARE(terminalMode.routingProfile(), QStringLiteral("car"));

    MeasureRoute route;
    for (int i = 0; i < 6; ++i)
        QVERIFY(route.append({24 + i * .01, 57}));
    const auto original = route.points();
    const auto fullDistance = route.distanceMeters();
    QVERIFY(!route.reorderPoint(-1, 0));
    QVERIFY(!route.reorderPoint(0, 0));
    QVERIFY(!route.reorderPoint(0, original.size()));
    QCOMPARE(route.points(), original);
    QVERIFY(route.reorderPoint(1, 2));
    QCOMPARE(route.points().at(1), original.at(2));
    QCOMPARE(route.points().at(2), original.at(1));
    QCOMPARE(route.selectedIndex(), 2);
    auto reordered = route.toGpx();
    MeasureRoute reopened;
    QVERIFY(reopened.load(*reordered));
    QCOMPARE(reopened.points(), route.points());
    QVERIFY(route.undo());
    QCOMPARE(route.points(), original);
    QVERIFY(route.redo());
    QVERIFY(route.undo());
    QVERIFY(!route.editPoint(-1, MeasureRoute::TrimBefore));
    QVERIFY(!route.editPoint(0, MeasureRoute::SplitAfter));
    QVERIFY(!route.editPoint(1, MeasureRoute::SplitBefore));
    QVERIFY(!route.editPoint(4, MeasureRoute::SplitAfter));
    QVERIFY(!route.editPoint(5, MeasureRoute::TrimAfter));
    QVERIFY(route.editPoint(2, MeasureRoute::SplitAfter));
    QCOMPARE(route.paths().size(), 2);
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 3));
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    const QPointF insertedBoundary(24.025, 57);
    QVERIFY(route.addAfter(2, insertedBoundary));
    QCOMPARE(route.paths().first().toList(),
             (QVariantList{original.at(0), original.at(1), original.at(2), QVariant::fromValue(insertedBoundary)}));
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    const QPointF movedBoundaryPoint(24.026, 57);
    QVERIFY(route.movePoint(3, movedBoundaryPoint));
    QCOMPARE(route.paths().first().toList(),
             (QVariantList{original.at(0), original.at(1), original.at(2), QVariant::fromValue(movedBoundaryPoint)}));
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    QVERIFY(route.undo());
    QCOMPARE(route.paths().first().toList(),
             (QVariantList{original.at(0), original.at(1), original.at(2), QVariant::fromValue(insertedBoundary)}));
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    QVERIFY(route.undo());
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 3));
    QVERIFY(route.redo());
    QCOMPARE(route.paths().first().toList(),
             (QVariantList{original.at(0), original.at(1), original.at(2), QVariant::fromValue(insertedBoundary)}));
    auto insertedSaved = route.toGpx();
    QVERIFY(insertedSaved);
    MeasureRoute insertedReloaded;
    QVERIFY(insertedReloaded.load(*insertedSaved));
    QCOMPARE(insertedReloaded.paths(), route.paths());
    QVERIFY(route.undo());
    MeasureRoute profileGap;
    for (int i = 0; i < 6; ++i)
        QVERIFY(profileGap.append({24 + i * .01, 57}));
    profileGap.setSelectedIndex(2);
    QVERIFY(profileGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::IncomingLeg));
    QVERIFY(profileGap.editPoint(2, MeasureRoute::SplitAfter));
    QVERIFY(profileGap.addAfter(2, insertedBoundary));
    profileGap.setSelectedIndex(2);
    QVERIFY(profileGap.setRoutingProfile({}, MeasureRoute::IncomingLeg));
    QVERIFY(profileGap.hasRoutedLegs()); // New outgoing leg inherits the previous incoming profile.
    QVERIFY(profileGap.setRoutingProfile({}, MeasureRoute::OutgoingLeg));
    QVERIFY(!profileGap.hasRoutedLegs());
    QVERIFY(profileGap.undo());
    QVERIFY(profileGap.hasRoutedLegs());
    MeasureRoute addBeforeGap;
    for (int i = 0; i < 6; ++i)
        QVERIFY(addBeforeGap.append({24 + i * .01, 57}));
    addBeforeGap.setSelectedIndex(2);
    QVERIFY(addBeforeGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::IncomingLeg));
    QVERIFY(addBeforeGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    QVERIFY(addBeforeGap.editPoint(2, MeasureRoute::SplitAfter));
    const auto gapPaths = addBeforeGap.paths();
    QVERIFY(addBeforeGap.addBefore(2, {24.015, 57}));
    addBeforeGap.setSelectedIndex(2);
    QVERIFY(addBeforeGap.setRoutingProfile({}, MeasureRoute::IncomingLeg));
    QVERIFY(!addBeforeGap.hasRoutedLegs());
    QVERIFY(addBeforeGap.undo());
    QVERIFY(addBeforeGap.undo());
    QCOMPARE(addBeforeGap.paths(), gapPaths);

    // Create a terminal gap in memory by reversing a one-point first segment.
    // Android removes a final gap at export, so do not assert disk persistence.
    MeasureRoute addBeforeTerminalGap;
    for (int i = 0; i < 4; ++i)
        QVERIFY(addBeforeTerminalGap.append({24 + i * .01, 57}));
    addBeforeTerminalGap.setSelectedIndex(1);
    QVERIFY(addBeforeTerminalGap.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    QVERIFY(addBeforeTerminalGap.editPoint(2, MeasureRoute::SplitBefore));
    QVERIFY(addBeforeTerminalGap.removePoint(0));
    QVERIFY(addBeforeTerminalGap.reverse());
    const auto terminalPaths = addBeforeTerminalGap.paths();
    QVERIFY(addBeforeTerminalGap.addBefore(2, {24.015, 57}));
    QVERIFY(!addBeforeTerminalGap.hasRoutedLegs());
    QVERIFY(addBeforeTerminalGap.undo());
    QCOMPARE(addBeforeTerminalGap.paths(), terminalPaths);
    QVERIFY(addBeforeTerminalGap.redo());
    QVERIFY(!addBeforeTerminalGap.hasRoutedLegs());
    QVERIFY(route.removePoint(2));
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 2));
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    QVERIFY(route.undo());
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 3));
    QVERIFY(route.redo());
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 2));
    const auto removedGapSaved = route.toGpx();
    MeasureRoute removedGapReloaded;
    QVERIFY(removedGapSaved && removedGapReloaded.load(*removedGapSaved));
    QCOMPARE(removedGapReloaded.paths(), route.paths());
    QVERIFY(route.undo());

    // Removing the first point after a split moves the split to the next point.
    QVERIFY(route.removePoint(3));
    QCOMPARE(route.paths().size(), 2);
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 3));
    QCOMPARE(route.paths().last().toList(), original.sliced(4));
    QVERIFY(route.undo());
    QCOMPARE(route.paths().last().toList(), original.sliced(3));
    QVERIFY(route.redo());
    const auto removedStartSaved = route.toGpx();
    MeasureRoute removedStartReloaded;
    QVERIFY(removedStartSaved && removedStartReloaded.load(*removedStartSaved));
    QCOMPARE(removedStartReloaded.paths(), route.paths());

    QVERIFY(route.undo());
    QVERIFY(route.reorderPoint(2, 3));
    QCOMPARE(route.paths().first().toList(), (QVariantList{original.at(0), original.at(1), original.at(3), original.at(2)}));
    QCOMPARE(route.paths().last().toList(), original.sliced(4));
    auto movedBoundary = route.toGpx();
    MeasureRoute boundaryReload;
    QVERIFY(boundaryReload.load(*movedBoundary));
    QCOMPARE(boundaryReload.paths(), route.paths());
    QVERIFY(route.undo());
    QCOMPARE(route.paths().first().toList(), original.sliced(0, 3));
    QVERIFY(route.reorderPoint(3, 2));
    QCOMPARE(route.paths().first().toList(), (QVariantList{original.at(0), original.at(1), original.at(3), original.at(2)}));
    QVERIFY(route.undo());
    QVERIFY(route.redo());
    QCOMPARE(route.paths(), boundaryReload.paths());
    QVERIFY(route.undo());
    QVERIFY(route.reorderPoint(2, 5));
    QCOMPARE(route.points().last(), original.at(2));
    auto distantSaved = route.toGpx();
    QVERIFY(distantSaved);
    MeasureRoute distantReloaded;
    QVERIFY(distantReloaded.load(*distantSaved));
    QCOMPARE(distantReloaded.paths(), route.paths());
    QVERIFY(route.undo());
    QVERIFY(route.redo());
    QCOMPARE(route.paths(), distantReloaded.paths());
    QVERIFY(route.undo());
    QVERIFY(route.reorderPoint(5, 1));
    QCOMPARE(route.points().at(1), original.at(5));
    QCOMPARE(route.paths().first().toList(),
             (QVariantList{original.at(0), original.at(5), original.at(1), original.at(2)}));
    auto distantBackwardSaved = route.toGpx();
    QVERIFY(distantBackwardSaved);
    MeasureRoute distantBackwardReloaded;
    QVERIFY(distantBackwardReloaded.load(*distantBackwardSaved));
    QCOMPARE(distantBackwardReloaded.paths(), route.paths());
    QVERIFY(route.undo());
    QVERIFY(route.redo());
    QCOMPARE(route.paths(), distantBackwardReloaded.paths());
    QVERIFY(route.undo());
    QVERIFY(route.reorderPoint(4, 5));
    QVERIFY(route.undo());
    MeasureRoute terminalGap;
    for (int i = 0; i < 7; ++i)
        QVERIFY(terminalGap.append({24 + i * .01, 57}));
    QVERIFY(terminalGap.editPoint(3, MeasureRoute::SplitAfter));
    QVERIFY(terminalGap.removePoint(6));
    QVERIFY(terminalGap.removePoint(5));
    QVERIFY(terminalGap.reorderPoint(3, 4));
    QCOMPARE(terminalGap.paths().size(), 1);
    QVERIFY(terminalGap.undo());
    QCOMPARE(terminalGap.paths().size(), 2);
    QVERIFY(terminalGap.redo());
    QVERIFY(terminalGap.append({25, 57}));
    QCOMPARE(terminalGap.paths().size(), 2);
    QVERIFY(terminalGap.undo());
    QVERIFY(terminalGap.reverse());
    QVERIFY(terminalGap.reverse());
    auto terminalSaved = terminalGap.toGpx();
    QVERIFY(terminalSaved);
    MeasureRoute terminalReloaded;
    QVERIFY(terminalReloaded.load(*terminalSaved));
    QVERIFY(terminalReloaded.append({25, 57}));
    QCOMPARE(terminalReloaded.paths().size(), 1);
    QVERIFY(terminalGap.append({25, 57}));
    QCOMPARE(terminalGap.paths().size(), 1);
    MeasureRoute pendingReverse;
    for (int i = 0; i < 4; ++i)
        QVERIFY(pendingReverse.append({24 + i * .01, 57}));
    QVERIFY(pendingReverse.editPoint(3, MeasureRoute::NewSegment));
    QVERIFY(pendingReverse.reverse());
    QVERIFY(!pendingReverse.startingSegment());
    QVERIFY(pendingReverse.undo());
    QVERIFY(pendingReverse.startingSegment());
    QVERIFY(pendingReverse.redo());
    QVERIFY(!pendingReverse.startingSegment());
    QVERIFY(pendingReverse.append({25, 57}));
    QCOMPARE(pendingReverse.paths().size(), 1);
    QVERIFY(route.distanceMeters() < fullDistance);
    QCOMPARE(route.toGpx()->tracks.first()->segments.size(), 2);
    const auto splitPaths = route.paths();
    route.setSelectedIndex(2);
    QVERIFY(!route.setRoutingProfile("car", MeasureRoute::AfterPoint));
    route.setSelectedIndex(3);
    QVERIFY(!route.setRoutingProfile("car", MeasureRoute::BeforePoint));
    QCOMPARE(route.paths(), splitPaths);
    QCOMPARE(route.routingProfile(), QString());
    QVERIFY(!route.setRoutingProfile("car", MeasureRoute::IncomingLeg));
    QVERIFY(route.setRoutingProfile("car", MeasureRoute::OutgoingLeg));
    QVERIFY(route.hasRoutedLegs());
    QCOMPARE(route.routingProfile(), QString());
    QVERIFY(route.undo());
    QVERIFY(!route.hasRoutedLegs());
    QVERIFY(!route.editPoint(3, MeasureRoute::TrimBefore));
    QVERIFY(!route.editPoint(2, MeasureRoute::TrimAfter));
    QVERIFY(route.editPoint(3, MeasureRoute::JoinSegments));
    QCOMPARE(route.paths().size(), 1);
    QCOMPARE(route.distanceMeters(), fullDistance);
    QVERIFY(route.undo());
    QCOMPARE(route.paths().size(), 2);
    QVERIFY(route.redo());
    QCOMPARE(route.paths().size(), 1);
    MeasureRoute joinedReload;
    QVERIFY(joinedReload.load(*route.toGpx()));
    QCOMPARE(joinedReload.paths(), route.paths());
    QVERIFY(route.undo());
    QVERIFY(route.editPoint(1, MeasureRoute::TrimBefore));
    QCOMPARE(route.points(), original.sliced(1));
    QCOMPARE(route.paths().size(), 2);
    QVERIFY(route.undo());
    QVERIFY(route.editPoint(4, MeasureRoute::TrimAfter));
    QCOMPARE(route.points(), original.first(5));
    QCOMPARE(route.paths().size(), 2);
    QVERIFY(route.undo());
    QVERIFY(route.editPoint(5, MeasureRoute::NewSegment));
    QVERIFY(route.startingSegment());
    QVERIFY(route.append({24.1, 57}));
    QVERIFY(!route.startingSegment());
    QCOMPARE(route.paths().size(), 3);
    QCOMPARE(route.paths().last().toList().size(), 1);
    QVERIFY(route.undo());
    QVERIFY(route.startingSegment());
    QVERIFY(route.redo());
    QCOMPARE(route.toGpx()->tracks.first()->segments.size(), 3);

    // Reversing two gaps must move the trailing one-point segment to the front.
    const auto threePaths = route.paths();
    route.setSelectedIndex(2);
    QVERIFY(route.reverse());
    const QVariantList reversedPaths{QVariantList{QPointF(24.1, 57)},
                                     QVariantList{original.at(5), original.at(4), original.at(3)},
                                     QVariantList{original.at(2), original.at(1), original.at(0)}};
    QCOMPARE(route.paths(), reversedPaths);
    QCOMPARE(route.selectedIndex(), 4);
    QVERIFY(route.undo());
    QCOMPARE(route.paths(), threePaths);
    QCOMPARE(route.selectedIndex(), 2);
    QVERIFY(route.redo());
    QCOMPARE(route.paths(), reversedPaths);
    QCOMPARE(route.selectedIndex(), 4);

    // Reversal must relocate segment boundaries without joining the gaps.
    MeasureRoute segmented;
    for (int i = 0; i < 6; ++i)
        QVERIFY(segmented.append({24 + i * .01, 57}));
    QVERIFY(segmented.editPoint(2, MeasureRoute::SplitAfter));
    const auto originalPaths = segmented.paths();
    const auto originalDistance = segmented.distanceMeters();
    QVERIFY(segmented.reverse());
    QCOMPARE(segmented.paths().size(), 2);
    QCOMPARE(segmented.paths().first().toList(), QVariantList({original.at(5), original.at(4), original.at(3)}));
    QCOMPARE(segmented.paths().last().toList(), QVariantList({original.at(2), original.at(1), original.at(0)}));
    QVERIFY(qAbs(segmented.distanceMeters() - originalDistance) < 0.001);
    const auto reversedDocument = segmented.toGpx();
    QVERIFY(reversedDocument);
    QCOMPARE(reversedDocument->tracks.first()->segments.size(), 2);
    MeasureRoute reopenedReversed;
    QVERIFY(reopenedReversed.load(*reversedDocument));
    QCOMPARE(reopenedReversed.paths(), segmented.paths());
    QVERIFY(segmented.undo());
    QCOMPARE(segmented.paths(), originalPaths);
    QVERIFY(segmented.redo());
    QCOMPARE(segmented.paths(), reopenedReversed.paths());

    // A mixed route requiring an unavailable router must not export partial data.
    QVERIFY(segmented.setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
    QVERIFY(segmented.append({24.1, 57}));
    QVERIFY(segmented.hasRoutedLegs());
    QVERIFY(!segmented.routingError().isEmpty());
    QVERIFY(!segmented.toGpx());
    QVERIFY(segmented.undo());
    QVERIFY(!segmented.hasRoutedLegs());
    QVERIFY(segmented.toGpx());
}

void MapViewTest::removesSingletonMiddleMeasurementSegment()
{
    MeasureRoute route;
    for (int i = 0; i < 7; ++i)
        QVERIFY(route.append({24 + i * .01, 57}));
    const auto original = route.points();
    QVERIFY(route.editPoint(1, MeasureRoute::SplitAfter));
    QVERIFY(route.editPoint(4, MeasureRoute::SplitAfter));
    const auto threeSegments = route.paths();
    QCOMPARE(threeSegments.size(), 3);
    QVERIFY(route.removePoint(3));
    QVERIFY(route.removePoint(3));
    const auto singleton = route.paths();
    QCOMPARE(singleton.size(), 3);
    QCOMPARE(singleton.at(0).toList(), original.sliced(0, 2));
    QCOMPARE(singleton.at(1).toList(), original.sliced(2, 1));
    QCOMPARE(singleton.at(2).toList(), original.sliced(5, 2));
    // Removing a gap owner whose predecessor already owns a gap collapses
    // the empty middle segment; Android keeps the predecessor's gap.
    QVERIFY(route.removePoint(2));
    const auto collapsed = route.paths();
    QCOMPARE(collapsed.size(), 2);
    QCOMPARE(collapsed.at(0).toList(), original.sliced(0, 2));
    QCOMPARE(collapsed.at(1).toList(), original.sliced(5, 2));
    QVERIFY(route.undo());
    QCOMPARE(route.paths(), singleton);
    QVERIFY(route.redo());
    QCOMPARE(route.paths(), collapsed);
}

void MapViewTest::restrictsMeasurementScopesRegardlessOfTimestamps()
{
    for (const bool timed : {false, true}) {
        OsmAnd::GpxDocument document;
        auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
        auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
        for (int i = 0; i < 3; ++i) {
            auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            point->position = {57., 24. + i * .01};
            if (timed)
                point->timestamp = QDateTime::fromMSecsSinceEpoch(1000 + i, QTimeZone::utc());
            segment->points.append(point);
        }
        track->segments.append(segment);
        document.tracks.append(track);
        MeasureRoute route;
        QVERIFY(route.load(document));
        route.setSelectedIndex(1);
        const auto points = route.points();
        const auto paths = route.paths();
        QVERIFY(route.pointRoutingRestricted());
        QCOMPARE(route.approximationWarningNeeded(), timed);
        for (const auto scope : {MeasureRoute::BeforePoint, MeasureRoute::AfterPoint,
                                 MeasureRoute::IncomingLeg, MeasureRoute::OutgoingLeg}) {
            QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), scope));
            QCOMPARE(route.points(), points);
            QCOMPARE(route.paths(), paths);
        }
        if (!timed) {
            QVERIFY(!route.connectTrackStraight());
            QVERIFY(route.pointRoutingRestricted());
            QVERIFY(!route.approximationWarningNeeded());
            continue;
        }
        QVERIFY(route.connectTrackStraight());
        QVERIFY(!route.pointRoutingRestricted());
        QVERIFY(!route.approximationWarningNeeded());
        QCOMPARE(route.points(), points);
        QCOMPARE(route.paths(), paths);
        QVERIFY(route.undo());
        QVERIFY(route.pointRoutingRestricted());
        QCOMPARE(route.approximationWarningNeeded(), timed);
    }
}

void MapViewTest::updatesMixedTimeMeasurementWarningOnRemoval()
{
    OsmAnd::GpxDocument document;
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (int i = 0; i < 4; ++i) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {57., 24. + i * .01};
        if (i == 3)
            point->timestamp = QDateTime::fromMSecsSinceEpoch(1, QTimeZone::utc());
        segment->points.append(point);
    }
    track->segments.append(segment);
    document.tracks.append(track);
    MeasureRoute route;
    QVERIFY(route.load(document));
    route.setSelectedIndex(1);
    const auto original = route.points();
    QVERIFY(route.pointRoutingRestricted());
    QVERIFY(route.approximationWarningNeeded());
    QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::BeforePoint));
    QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::AfterPoint));

    // Removing the only timed point removes the warning, not the restriction.
    QVERIFY(route.removePoint(3));
    QVERIFY(route.pointRoutingRestricted());
    QVERIFY(!route.approximationWarningNeeded());
    QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::BeforePoint));
    QVERIFY(!route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::AfterPoint));
    QVERIFY(route.undo());
    QCOMPARE(route.points(), original);
    QVERIFY(route.pointRoutingRestricted());
    QVERIFY(route.approximationWarningNeeded());
    QVERIFY(route.redo());
    QVERIFY(route.pointRoutingRestricted());
    QVERIFY(!route.approximationWarningNeeded());
}

void MapViewTest::scrollsWhileReorderingMeasurementWithTouch()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *measurement = window->findChild<MeasureRoute *>();
    QVERIFY(map && measurement);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *action = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    for (int i = 0; i < 32; ++i)
        QVERIFY(measurement->append({24.159 + i * .001, 56.926}));
    measurement->setSelectedIndex(0);
    const auto original = measurement->points();
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible() && control->isEnabled(), name);
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("measurementEditPoints") && item("measurementEditPoints")->isVisible());
    waitForLayers(window);
    tap("measurementEditPoints");
    QTRY_VERIFY(item("measurementReorderPoints") && item("measurementReorderPoints")->isVisible());
    tap("measurementReorderPoints");
    QTRY_VERIFY(item("measurementReorderDrag") && item("measurementReorderDrag")->isVisible());
    auto *drag = item("measurementReorderDrag");
    auto *list = item("measurementReorderList");
    QVERIFY(list);
    QTRY_VERIFY(list->property("atYBeginning").toBool());
    QTRY_VERIFY(list->hasActiveFocus());
    auto *earlier = item("measurementReorderEarlier");
    auto *later = item("measurementReorderLater");
    QVERIFY(earlier && later);
    QVERIFY(!earlier->isEnabled() && later->isEnabled());
    const auto *earlierAccessible = QAccessible::queryAccessibleInterface(earlier);
    const auto *laterAccessible = QAccessible::queryAccessibleInterface(later);
    QVERIFY(earlierAccessible && laterAccessible);
    QCOMPARE(earlierAccessible->role(), QAccessible::Button);
    QCOMPARE(laterAccessible->role(), QAccessible::Button);
    QCOMPARE(earlierAccessible->text(QAccessible::Name), QStringLiteral("Move earlier"));
    QCOMPARE(laterAccessible->text(QAccessible::Name), QStringLiteral("Move later"));

    QTest::keyClick(window, Qt::Key_End);
    QTRY_COMPARE(measurement->selectedIndex(), original.size() - 1);
    QTRY_VERIFY(list->property("atYEnd").toBool());
    QVERIFY(earlier->isEnabled() && !later->isEnabled());
    QTest::keyClick(window, Qt::Key_Home);
    QTRY_COMPARE(measurement->selectedIndex(), 0);
    QTRY_VERIFY(list->property("atYBeginning").toBool());
    QTRY_VERIFY(item("measurementReorderPoint-1"));
    auto *rowAccessible = QAccessible::queryAccessibleInterface(item("measurementReorderPoint-1"));
    QVERIFY(rowAccessible && rowAccessible->actionInterface());
    QCOMPARE(rowAccessible->role(), QAccessible::ListItem);
    QVERIFY(!rowAccessible->state().selected);
    rowAccessible->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QTRY_COMPARE(measurement->selectedIndex(), 1);
    QTRY_VERIFY(item("measurementReorderPoint-1"));
    rowAccessible = QAccessible::queryAccessibleInterface(item("measurementReorderPoint-1"));
    QVERIFY(rowAccessible);
    QVERIFY(rowAccessible->state().selected);
    QTest::keyClick(window, Qt::Key_Up);
    QTRY_COMPARE(measurement->selectedIndex(), 0);

    for (int i = 0; i < 4 && !later->hasActiveFocus(); ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QTRY_VERIFY(later->hasActiveFocus());
    auto swapped = original;
    swapped.move(0, 1);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(measurement->points(), swapped);
    QTRY_COMPARE(measurement->selectedIndex(), 1);
    for (int i = 0; i < 4 && !earlier->hasActiveFocus(); ++i)
        QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
    QTRY_VERIFY(earlier->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(measurement->points(), original);
    QTRY_COMPARE(measurement->selectedIndex(), 0);
    QTRY_VERIFY(later->hasActiveFocus());

    const auto top = drag->mapToScene({drag->width() / 2, 8}).toPoint();
    const auto bottom = drag->mapToScene({drag->width() / 2, drag->height() - 8}).toPoint();
    saveScreenshot(window, QStringLiteral("phone-measurement-drag-top.png"));

    // A canceled drop must not leave the next press using the old outside position.
    const auto outside = drag->mapToScene({drag->width() - list->width() - 5, drag->height() / 2}).toPoint();
    QTest::touchEvent(window, touch).press(0, top, window);
    QTRY_COMPARE(drag->property("sourceIndex").toInt(), 0);
    QTest::touchEvent(window, touch).move(0, outside, window);
    QTest::touchEvent(window, touch).release(0, outside, window);
    QTRY_VERIFY(!drag->property("pressed").toBool());
    QTRY_COMPARE(drag->property("sourceIndex").toInt(), -1);
    QCOMPARE(measurement->points(), original);

    // Accessible actions remain usable after an outside-list cancellation.
    list->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Down);
    QTRY_COMPARE(measurement->selectedIndex(), 1);
    QVERIFY(QMetaObject::invokeMethod(earlier, "click"));
    auto afterCancel = original;
    afterCancel.move(1, 0);
    QTRY_COMPARE(measurement->points(), afterCancel);
    QVERIFY(QMetaObject::invokeMethod(later, "click"));
    QTRY_COMPARE(measurement->points(), original);

    QTest::touchEvent(window, touch).press(0, top, window);
    QTRY_COMPARE(drag->property("sourceIndex").toInt(), 0);
    QTest::touchEvent(window, touch).move(0, bottom, window);
    QTRY_VERIFY_WITH_TIMEOUT(list->property("atYEnd").toBool(), 15000);
    QCOMPARE(measurement->points(), original);
    saveScreenshot(window, QStringLiteral("phone-measurement-drag-bottom.png"));
    QTest::touchEvent(window, touch).release(0, bottom, window);
    auto reordered = original;
    reordered.move(0, reordered.size() - 1);
    QTRY_COMPARE(measurement->points(), reordered);

    // The drop stays visible after the points snapshot is replaced.
    QTRY_VERIFY(list->property("atYEnd").toBool());
    QTest::touchEvent(window, touch).press(0, bottom, window);
    QTest::touchEvent(window, touch).move(0, top, window);
    QTRY_VERIFY_WITH_TIMEOUT(list->property("atYBeginning").toBool(), 15000);
    QCOMPARE(measurement->points(), reordered);
    QTest::touchEvent(window, touch).release(0, top, window);
    QTRY_COMPARE(measurement->points(), original);

    tap("measurementCloseReorder");
    QTRY_VERIFY(!drag->isVisible());
    tap("undoMeasureRoute");
    QTRY_COMPARE(measurement->points(), reordered);
    // Android records a reorder only when the drop position differs. A
    // same-row drop after undo must leave the redo command available.
    tap("measurementEditPoints");
    QTRY_VERIFY(item("measurementReorderPoints") && item("measurementReorderPoints")->isVisible());
    tap("measurementReorderPoints");
    QTRY_VERIFY(drag->isVisible());
    QSignalSpy released(drag, SIGNAL(released(QQuickMouseEvent*)));
    QSignalSpy canceled(drag, SIGNAL(canceled()));
    QVERIFY(released.isValid() && canceled.isValid());
    // The release handler resets dropIndex. Sample the live release event
    // with the same hit test rather than relying on the press-time index.
    auto observeRelease = engine.evaluate(QStringLiteral(R"JS(
        (function(area) {
            const result = { destination: -1 };
            function observe(mouse) {
                result.destination = area.indexAtPointer(mouse.x, mouse.y);
                area.released.disconnect(observe);
            }
            area.released.connect(observe);
            return result;
        })
    )JS"));
    auto release = observeRelease.call({engine.newQObject(drag)});
    QVERIFY2(release.isObject() && !release.isError(), qPrintable(release.toString()));
    // Stay outside the auto-scroll zones while the pointer is down.
    const auto sameRow = drag->mapToScene({drag->width() / 2, drag->height() / 2}).toPoint();
    QTest::touchEvent(window, touch).press(0, sameRow, window);
    QTRY_VERIFY(drag->property("sourceIndex").toInt() >= 0);
    const int pressedRow = drag->property("sourceIndex").toInt();
    QTest::touchEvent(window, touch).release(0, sameRow, window);
    QTRY_COMPARE(released.size(), 1);
    QCOMPARE(canceled.size(), 0);
    QVERIFY(release.property("destination").isNumber());
    QCOMPARE(release.property("destination").toInt(), pressedRow);
    QTRY_COMPARE(drag->property("sourceIndex").toInt(), -1);
    QCOMPARE(measurement->points(), reordered);
    tap("measurementCloseReorder");
    QTRY_VERIFY(!drag->isVisible());
    tap("redoMeasureRoute");
    QTRY_COMPARE(measurement->points(), original);
}

void MapViewTest::persistsReorderedMeasurementGaps()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MeasureRoute route;
    for (int i = 0; i < 5; ++i)
        QVERIFY(route.append({24 + i * .01, 57}));
    const auto original = route.points();
    QVERIFY(route.editPoint(4, MeasureRoute::NewSegment));
    QVERIFY(route.startingSegment());
    QVERIFY(route.reorderPoint(4, 1));
    QCOMPARE(route.paths().size(), 2);
    QCOMPARE(route.paths().first().toList(), (QVariantList{original.at(0), original.at(4)}));
    QVERIFY(route.undo());
    QVERIFY(route.startingSegment());
    QVERIFY(route.redo());
    const auto savedPaths = route.paths();
    const auto exported = route.toGpx();
    QVERIFY(exported);
    {
        Tracks tracks(directory.path());
        QVERIFY2(tracks.saveRoute(*exported, QStringLiteral("Reordered"), true), qPrintable(tracks.error()));
    }
    {
        Tracks tracks(directory.path());
        const auto document = tracks.document(0);
        QVERIFY(document);
        MeasureRoute reopened;
        QVERIFY(reopened.load(*document));
        QCOMPARE(reopened.paths(), savedPaths);
        QVERIFY(reopened.append({25, 57}));
        QCOMPARE(reopened.paths().size(), 2);
    }
    QVERIFY(route.reorderPoint(1, 4));
    QCOMPARE(route.paths().size(), 1);
    QVERIFY(route.append({25, 57}));
    QCOMPARE(route.paths().size(), 2);
    QVERIFY(route.undo());
    const auto terminal = route.toGpx();
    QVERIFY(terminal);
    const QTemporaryDir terminalDirectory;
    QVERIFY(terminalDirectory.isValid());
    {
        Tracks tracks(terminalDirectory.path());
        QVERIFY2(tracks.saveRoute(*terminal, QStringLiteral("Terminal"), true), qPrintable(tracks.error()));
    }
    {
        const auto files = QDir(terminalDirectory.path()).entryList({QStringLiteral("*.gpx")}, QDir::Files);
        QCOMPARE(files.size(), 1);
        QFile file(QDir(terminalDirectory.path()).filePath(files.first()));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains(">gap<"));
        Tracks tracks(terminalDirectory.path());
        const auto document = tracks.document(0);
        QVERIFY(document);
        MeasureRoute reopened;
        QVERIFY(reopened.load(*document));
        QVERIFY(reopened.append({25, 57}));
        QCOMPARE(reopened.paths().size(), 1);
    }
}

void MapViewTest::splitsMeasurementWithTouch()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *measurement = window->findChild<MeasureRoute *>();
    QVERIFY(map && measurement);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *action = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    for (int i = 0; i < 6; ++i)
        QVERIFY(measurement->append({24.159 + i * .001, 56.926}));
    measurement->setSelectedIndex(2);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible() && control->isEnabled(), name);
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("measurementEditPoints") && item("measurementEditPoints")->isVisible());
    waitForLayers(window);
    tap("measurementEditPoints");
    QTRY_VERIFY(item("measurementSegmentOptions") && item("measurementSegmentOptions")->isVisible());
    auto *options = window->findChild<QObject *>(QStringLiteral("measurementOptions"));
    QVERIFY(options);
    const auto original = measurement->points();
    tap("measurementMovePointUp");
    QTRY_COMPARE(measurement->points().at(1), original.at(2));
    QCOMPARE(measurement->selectedIndex(), 1);
    tap("measurementMovePointDown");
    QTRY_COMPARE(measurement->points(), original);
    for (const auto *mode : {"move", "before", "after"}) {
        const auto controlName = QByteArray("measurementInput-") + mode;
        QTRY_VERIFY(item(controlName.constData()) && item(controlName.constData())->isVisible());
        tap(controlName.constData());
        QTRY_VERIFY(!options->property("visible").toBool());
        QTRY_VERIFY(item("cancelMeasurementInput") && item("cancelMeasurementInput")->isVisible());
        QCOMPARE(measurement->points(), original);
        tap("cancelMeasurementInput");
        QTRY_VERIFY(!item("cancelMeasurementInput")->isVisible());
        QCOMPARE(measurement->points(), original);
        QTRY_VERIFY(item("measurementEditPoints")->isVisible());
        waitForLayers(window);
        // Leaving insertion mode changes the Flow layout. Render it before
        // locating Options and verify that the touch activates that button.
        QVERIFY(!window->grabWindow().isNull());
        QSignalSpy optionsClicked(item("measurementEditPoints"), SIGNAL(clicked()));
        QVERIFY(optionsClicked.isValid());
        tap("measurementEditPoints");
        QTRY_COMPARE(optionsClicked.size(), 1);
        QTRY_VERIFY(item("measurementSegmentOptions") && item("measurementSegmentOptions")->isVisible());
    }
    tap("measurementInput-move");
    QTRY_VERIFY(!options->property("visible").toBool());
    QTRY_VERIFY(item("cancelMeasurementInput") && item("cancelMeasurementInput")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-measurement-input-cancel.png"));
    tap("cancelMeasurementInput");
    waitForLayers(window);
    tap("undoMeasureRoute");
    QTRY_COMPARE(measurement->points().at(1), original.at(2));
    tap("redoMeasureRoute");
    QTRY_COMPARE(measurement->points(), original);
    tap("measurementEditPoints");
    QTRY_VERIFY(item("measurementSegmentOptions") && item("measurementSegmentOptions")->isVisible());
    tap("measurementSegmentOptions");
    QTRY_VERIFY(item("measurementSplitAfter") && item("measurementSplitAfter")->isVisible());
    const auto visible = [&item](const char *name) {
        const auto *control = item(name);
        return control && control->isVisible();
    };
    QVERIFY(visible("measurementSplitBefore"));
    QVERIFY(!visible("measurementJoinSegments"));
    QVERIFY(!visible("measurementNewSegment"));
    saveScreenshot(window, QStringLiteral("phone-measurement-segment-options.png"));
    tap("measurementSplitAfter");
    QTRY_COMPARE(measurement->paths().size(), 2);
    auto *routingDialog = window->findChild<QObject *>(QStringLiteral("measurementRoutingDialog"));
    QVERIFY(routingDialog);
    const auto checkScope = [&](int selected, bool incoming, const QString &side,
                                const QString &leg, const QString &screenshot) {
        measurement->setSelectedIndex(selected);
        QCOMPARE(measurement->selectedIndex(), selected);
        QCOMPARE(measurement->hasLegAt(selected, true), incoming);
        QCOMPARE(measurement->hasLegAt(selected, false), !incoming);
        tap("measurementRouting");
        QTRY_VERIFY(routingDialog->property("opened").toBool());
        QTRY_VERIFY(item("measurementRouteScope") && item("measurementRouteScope")->isVisible());
        auto *scope = item("measurementRouteScope");
        QTRY_COMPARE(scope->property("count").toInt(), 4);
        QVERIFY(scope->setProperty("currentIndex", 2));
        QCOMPARE(scope->property("currentText").toString(), side);
        QVERIFY(scope->setProperty("currentIndex", 3));
        QCOMPARE(scope->property("currentText").toString(), leg);
        saveScreenshot(window, screenshot);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!routingDialog->property("visible").toBool());
    };
    checkScope(2, true, QStringLiteral("Before selected point"), QStringLiteral("Previous leg only"),
               QStringLiteral("phone-measurement-scope-before-gap.png"));
    if (QTest::currentTestFailed())
        return;
    checkScope(3, false, QStringLiteral("After selected point"), QStringLiteral("Next leg only"),
               QStringLiteral("phone-measurement-scope-after-gap.png"));
    if (QTest::currentTestFailed())
        return;
    measurement->setSelectedIndex(2);
    tap("measurementEditPoints");
    QTRY_VERIFY(visible("measurementSegmentOptions"));
    tap("measurementSegmentOptions");
    QTRY_VERIFY(visible("measurementJoinSegments"));
    QVERIFY(!visible("measurementSplitAfter"));
    QVERIFY(!visible("measurementNewSegment"));
    QVERIFY(!item("measurementTrimAfter")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-measurement-join-options.png"));
    tap("measurementJoinSegments");
    QTRY_COMPARE(measurement->paths().size(), 1);

    QVERIFY(measurement->setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
    measurement->setSelectedIndex(original.size() - 1);
    tap("measurementEditPoints");
    QTRY_VERIFY(visible("measurementSegmentOptions"));
    tap("measurementSegmentOptions");
    QTRY_VERIFY(visible("measurementNewSegment"));
    QVERIFY(!visible("measurementJoinSegments"));
    QVERIFY(!visible("measurementSplitBefore"));
    QVERIFY(!item("measurementTrimAfter")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-measurement-new-segment-options.png"));
    tap("measurementNewSegment");
    QTRY_VERIFY(measurement->startingSegment());
    measurement->setSelectedIndex(1);
    tap("measurementRouting");
    QTRY_VERIFY(routingDialog->property("opened").toBool());
    auto *modeProfile = item("measurementRouteProfile");
    auto *modeScope = item("measurementRouteScope");
    QVERIFY(modeProfile && modeScope);
    QVERIFY(modeProfile->setProperty("currentIndex", 0));
    QVERIFY(modeScope->setProperty("currentIndex", 2));
    QCOMPARE(modeScope->property("currentText").toString(), QStringLiteral("Before selected point"));
    waitForLayers(window);
    tap("applyMeasurementRouting");
    QTRY_VERIFY(!routingDialog->property("visible").toBool());
    QVERIFY(measurement->routingProfile().isEmpty());
    QVERIFY(measurement->startingSegment());
    saveScreenshot(window, QStringLiteral("phone-measurement-pending-segment-mode.png"));
    tap("undoMeasureRoute");
    QTRY_COMPARE(measurement->routingProfile(), QStringLiteral("car"));
    tap("undoMeasureRoute");
    QTRY_VERIFY(!measurement->startingSegment());
    tap("undoMeasureRoute");
    QTRY_VERIFY(measurement->routingProfile().isEmpty());

    measurement->setSelectedIndex(0);
    tap("measurementEditPoints");
    QTRY_VERIFY(visible("measurementSegmentOptions"));
    tap("measurementSegmentOptions");
    QTRY_VERIFY(visible("measurementTrimBefore"));
    QVERIFY(!item("measurementTrimBefore")->isEnabled());
    QVERIFY(visible("measurementTrimAfter"));
    QVERIFY(!visible("measurementSplitBefore"));
    QVERIFY(!visible("measurementSplitAfter"));
    QVERIFY(!visible("measurementJoinSegments"));
    QVERIFY(!visible("measurementNewSegment"));
    saveScreenshot(window, QStringLiteral("phone-measurement-first-point-options.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!visible("measurementSegmentDialog"));
    QVERIFY(measurement->setRoutingProfile(QStringLiteral("car"), MeasureRoute::NewPoints));
    tap("measurementEditPoints");
    QTRY_VERIFY(item("reverseMeasurementPoints") && item("reverseMeasurementPoints")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-measurement-reverse-options.png"));
    tap("reverseMeasurementPoints");
    QTRY_COMPARE(measurement->points().first(), original.last());
    QCOMPARE(measurement->routingProfile(), QString());
    tap("undoMeasureRoute");
    QTRY_COMPARE(measurement->points(), original);
    QCOMPARE(measurement->routingProfile(), QStringLiteral("car"));
    tap("redoMeasureRoute");
    QTRY_COMPARE(measurement->points().first(), original.last());
    QCOMPARE(measurement->routingProfile(), QString());
    tap("undoMeasureRoute");
    QTRY_COMPARE(measurement->points(), original);
    // Cancelled input must not consume the next map touch as a point edit.
    const auto position = map->mapToScene({135, 250}).toPoint();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_COMPARE(measurement->points().size(), original.size() + 1);
    for (int i = 0; i < original.size(); ++i)
        QCOMPARE(measurement->points().at(i), original.at(i));

    QSignalSpy picked(map, &MapView::measurementPointPicked);
    const auto pickPoint = [window, touch, map](const QPointF &point) {
        const auto position = map->mapToScene(point).toPoint();
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    auto expected = measurement->points();
    for (const QByteArray mode : {QByteArray("before"), QByteArray("after")}) {
        const auto previous = expected;
        const bool before = mode == "before";
        const int first = before ? 2 : 3;
        const QPointF firstTap(100, before ? 210 : 295);
        const QPointF secondTap(250, before ? 230 : 320);
        measurement->setSelectedIndex(2);
        waitForLayers(window);
        // Undo changes the panel's Flow layout. Render the restored controls
        // before taking their coordinates for the next real touch.
        QVERIFY(!window->grabWindow().isNull());
        QSignalSpy optionsClicked(item("measurementEditPoints"), SIGNAL(clicked()));
        QVERIFY(optionsClicked.isValid());
        tap("measurementEditPoints");
        QTRY_COMPARE(optionsClicked.size(), 1);
        const auto controlName = QByteArray("measurementInput-") + mode;
        QTRY_VERIFY(item(controlName.constData()) && item(controlName.constData())->isVisible());
        tap(controlName.constData());
        QTRY_VERIFY(!options->property("visible").toBool());
        QTRY_VERIFY(item("finishMeasurementInsertion") && item("finishMeasurementInsertion")->isVisible());
        QVERIFY(!item("undoMeasureRoute") || !item("undoMeasureRoute")->isVisible());
        waitForLayers(window);

        const auto pickCount = picked.size();
        pickPoint(firstTap);
        QTRY_COMPARE(picked.size(), pickCount + 1);
        expected.insert(first, picked.last().first());
        QTRY_COMPARE(measurement->points(), expected);
        QCOMPARE(measurement->selectedIndex(), first);
        pickPoint(firstTap);
        QTRY_COMPARE(picked.size(), pickCount + 2);
        QCOMPARE(measurement->points(), expected);
        QCOMPARE(measurement->selectedIndex(), first);
        pickPoint(secondTap);
        QTRY_COMPARE(picked.size(), pickCount + 3);
        expected.insert(first + 1, picked.last().first());
        QTRY_COMPARE(measurement->points(), expected);
        QCOMPARE(measurement->selectedIndex(), first + 1);
        saveScreenshot(window, QStringLiteral("phone-measurement-insert-%1.png")
                                   .arg(QString::fromLatin1(mode.constData())));

        tap(before ? "cancelMeasurementInput" : "finishMeasurementInsertion");
        QTRY_VERIFY(!item("finishMeasurementInsertion")->isVisible());
        QCOMPARE(measurement->points(), expected);
        const auto completedInsertion = expected;
        QTRY_VERIFY(item("undoMeasureRoute")->isVisible());
        waitForLayers(window);
        tap("undoMeasureRoute");
        expected.removeAt(first + 1);
        QTRY_COMPARE(measurement->points(), expected);
        const auto firstInsertion = expected;
        tap("undoMeasureRoute");
        expected = previous;
        QTRY_COMPARE(measurement->points(), expected);
        tap("redoMeasureRoute");
        QTRY_COMPARE(measurement->points(), firstInsertion);
        tap("redoMeasureRoute");
        QTRY_COMPARE(measurement->points(), completedInsertion);
        tap("undoMeasureRoute");
        QTRY_COMPARE(measurement->points(), firstInsertion);
        tap("undoMeasureRoute");
        QTRY_COMPARE(measurement->points(), previous);
        // The overlay can still be settling after the second undo; wait for
        // the options button's new rendered position before the next tap.
        QVERIFY(!window->grabWindow().isNull());
    }
}

void MapViewTest::recalculatesMixedMeasurementSegments()
{
    const auto fixture = testMap();
    QVERIFY2(QFile::exists(fixture.toLocalFile()), qPrintable(fixture.toLocalFile()));
    const QPointF a(24.159547, 56.92607);
    const QPointF b(24.164, 56.925);
    const QPointF c(24.169659, 56.923128);
    MeasureRoute source;
    for (const auto &point : {a, b, c, a, b})
        QVERIFY(source.append(point));
    QVERIFY(source.editPoint(2, MeasureRoute::SplitAfter));
    source.setSelectedIndex(0);
    QVERIFY(source.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    source.setSelectedIndex(1);
    QVERIFY(source.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::OutgoingLeg));
    source.setSelectedIndex(3);
    QVERIFY(source.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    source.setRoutingMaps({fixture});
    QTRY_VERIFY_WITH_TIMEOUT(!source.calculating(), 30000);
    QVERIFY2(source.routingError().isEmpty(), qPrintable(source.routingError()));
    const auto initial = source.toGpx();
    QVERIFY(initial);
    QCOMPARE(initial->tracks.first()->segments.size(), 2);
    QCOMPARE(initial->routes.size(), 2);

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    QVERIFY2(tracks.saveRoute(*initial, QStringLiteral("Mixed before"), true), qPrintable(tracks.error()));
    const auto input = tracks.document(0);
    QVERIFY(input);
    MeasureRoute route;
    route.setRoutingMaps({fixture});
    QVERIFY(route.load(*input));
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    const auto points = route.points();
    const auto before = route.paths();
    QCOMPARE(before.size(), 2);
    QVERIFY(route.recalculateAll());
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.recalculationError().isEmpty(), qPrintable(route.recalculationError()));
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    QCOMPARE(route.points(), points);
    const auto after = route.paths();
    QCOMPARE(after.size(), 2);
    QVERIFY(after.at(0).toList().size() > 3);
    QVERIFY(after.at(1).toList().size() > 2);
    // Compare each segment with independent native routes for its own legs;
    // in particular, no route may bridge c to a across the GPX gap.
    const auto carFirst = RouteProvider::snapMeasurementLeg({fixture}, a, b, QStringLiteral("car"), {}, {});
    const auto bicycle = RouteProvider::snapMeasurementLeg({fixture}, b, c, QStringLiteral("bicycle"), {}, {});
    const auto carSecond = RouteProvider::snapMeasurementLeg({fixture}, a, b, QStringLiteral("car"), {}, {});
    for (const auto *leg : {&carFirst, &bicycle, &carSecond}) {
        QVERIFY2(leg->error.isEmpty(), qPrintable(leg->error));
        QVERIFY(leg->points.size() > 2);
    }
    QList<QPointF> expectedFirst = carFirst.points;
    for (const auto &point : bicycle.points)
        if (expectedFirst.isEmpty() || expectedFirst.last() != point)
            expectedFirst.append(point);
    QVariantList expectedFirstVariant, expectedSecondVariant;
    for (const auto &point : expectedFirst)
        expectedFirstVariant.append(point);
    for (const auto &point : carSecond.points)
        expectedSecondVariant.append(point);
    QCOMPARE(after.at(0).toList(), expectedFirstVariant);
    QCOMPARE(after.at(1).toList(), expectedSecondVariant);
    const auto result = route.toGpx();
    QVERIFY(result);
    QCOMPARE(result->tracks.first()->segments.size(), 2);
    QCOMPARE(result->routes.size(), 2);
    QCOMPARE(result->routes.at(0)->points.size(), 3);
    QCOMPARE(result->routes.at(1)->points.size(), 2);
    QCOMPARE(result->routes.at(0)->points.at(0)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("car"));
    QCOMPARE(result->routes.at(0)->points.at(1)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("bicycle"));
    QCOMPARE(result->routes.at(1)->points.at(0)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("car"));
    for (const auto &segment : result->tracks.first()->segments)
        QVERIFY(!segment->routeSegments.isEmpty());
    const QTemporaryDir resultDirectory;
    QVERIFY(resultDirectory.isValid());
    Tracks resultTracks(resultDirectory.path());
    QVERIFY2(resultTracks.saveRoute(*result, QStringLiteral("Mixed after"), true), qPrintable(resultTracks.error()));
    const auto saved = resultTracks.document(0);
    QVERIFY(saved);
    MeasureRoute reopened;
    QVERIFY(reopened.load(*saved));
    QCOMPARE(reopened.points(), points);
    const auto reopenedPaths = reopened.paths();
    QCOMPARE(reopenedPaths.size(), after.size());
    constexpr double coordinateTolerance = 5.00001e-8;
    for (qsizetype i = 0; i < after.size(); ++i) {
        const auto actual = reopenedPaths.at(i).toList();
        const auto expected = after.at(i).toList();
        QCOMPARE(actual.size(), expected.size());
        for (qsizetype j = 0; j < expected.size(); ++j) {
            const auto actualPoint = actual.at(j).toPointF();
            const auto expectedPoint = expected.at(j).toPointF();
            QVERIFY(qAbs(actualPoint.x() - expectedPoint.x()) <= coordinateTolerance);
            QVERIFY(qAbs(actualPoint.y() - expectedPoint.y()) <= coordinateTolerance);
        }
    }
    const auto roundTrip = reopened.toGpx();
    QVERIFY(roundTrip);
    QCOMPARE(roundTrip->tracks.first()->segments.size(), 2);
    QCOMPARE(roundTrip->routes.size(), 2);
    QCOMPARE(roundTrip->routes.at(0)->points.size(), 3);
    QCOMPARE(roundTrip->routes.at(1)->points.size(), 2);
    QCOMPARE(roundTrip->routes.at(0)->points.at(0)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("car"));
    QCOMPARE(roundTrip->routes.at(0)->points.at(1)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("bicycle"));
    QCOMPARE(roundTrip->routes.at(1)->points.at(0)->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("car"));
    for (const auto &segment : roundTrip->tracks.first()->segments)
        QVERIFY(!segment->routeSegments.isEmpty());
    QVERIFY(route.undo());
    QCOMPARE(route.paths(), before);
    QVERIFY(route.redo());
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    QCOMPARE(route.paths(), after);
}

void MapViewTest::reversesMixedMeasurementGeometry()
{
    const auto fixture = testMap();
    QVERIFY2(QFile::exists(fixture.toLocalFile()), qPrintable(fixture.toLocalFile()));
    const QPointF a(24.159547, 56.92607);
    const QPointF b(24.164, 56.925);
    const QPointF c(24.169659, 56.923128);
    MeasureRoute route;
    for (const auto &point : {a, b, c})
        QVERIFY(route.append(point));
    route.setSelectedIndex(0);
    QVERIFY(route.setRoutingProfile(QStringLiteral("car"), MeasureRoute::OutgoingLeg));
    route.setSelectedIndex(1);
    QVERIFY(route.setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::OutgoingLeg));
    route.setRoutingMaps({fixture});
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    const auto forward = route.paths();

    QVERIFY(route.reverse());
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    const auto bicycle = RouteProvider::snapMeasurementLeg({fixture}, c, b, QStringLiteral("bicycle"), {}, {});
    const auto car = RouteProvider::snapMeasurementLeg({fixture}, b, a, QStringLiteral("car"), {}, {});
    for (const auto *leg : {&bicycle, &car}) {
        QVERIFY2(leg->error.isEmpty(), qPrintable(leg->error));
        QVERIFY(leg->points.size() > 2);
    }
    QList<QPointF> expected = bicycle.points;
    for (const auto &point : car.points)
        if (expected.last() != point)
            expected.append(point);
    QVariantList expectedPath;
    for (const auto &point : expected)
        expectedPath.append(point);
    const auto reversed = route.paths();
    QCOMPARE(reversed.size(), 1);
    QCOMPARE(reversed.first().toList(), expectedPath);

    const auto exported = route.toGpx();
    QVERIFY(exported);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("reversed-measurement.gpx"));
    QVERIFY(exported->saveTo(path, QStringLiteral("OsmAndRouterV2")));
    const auto reloaded = OsmAnd::GpxDocument::loadFrom(path);
    QVERIFY(reloaded);
    QCOMPARE(reloaded->routes.size(), 1);
    const auto &controls = reloaded->routes.first()->points;
    QCOMPARE(controls.size(), 3);
    QCOMPARE(controls.at(0)->getValues().value(QStringLiteral("profile")).toString(), QStringLiteral("bicycle"));
    QCOMPARE(controls.at(1)->getValues().value(QStringLiteral("profile")).toString(), QStringLiteral("car"));
    MeasureRoute reopened;
    QVERIFY(reopened.load(*reloaded));
    const auto reopenedPaths = reopened.paths();
    QCOMPARE(reopenedPaths.size(), 1);
    const auto reopenedPath = reopenedPaths.first().toList();
    QCOMPARE(reopenedPath.size(), expectedPath.size());
    for (qsizetype i = 0; i < reopenedPath.size(); ++i)
        QVERIFY(QLineF(reopenedPath.at(i).toPointF(), expected.at(i)).length() < 1e-7);

    QVERIFY(route.undo());
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    QCOMPARE(route.paths(), forward);
    QVERIFY(route.redo());
    QTRY_VERIFY_WITH_TIMEOUT(!route.calculating(), 30000);
    QVERIFY2(route.routingError().isEmpty(), qPrintable(route.routingError()));
    QCOMPARE(route.paths(), reversed);
}

void MapViewTest::snapsMeasuredRouteWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    if (qEnvironmentVariableIsSet("OSMLIN_PORTRAIT_TEST"))
        window->showMaximized();
    auto *map = window->findChild<MapView *>();
    auto *measurement = window->findChild<MeasureRoute *>();
    QVERIFY(map && measurement);
    const QPointF start(24.159547, 56.92607);
    const QPointF finish(24.169659, 56.923128);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const auto cancelledSnap = std::make_shared<RouteProvider::ApproximationProgress>();
    cancelledSnap->cancelled.store(true);
    const auto cancelledLeg = RouteProvider::snapMeasurementLeg({fixture}, start, finish,
                                                                 QStringLiteral("car"), {}, cancelledSnap);
    QVERIFY(!cancelledLeg.error.isEmpty());
    QVERIFY(!cancelledLeg.geometry);
    const QList<QPointF> observed{start, {24.164, 56.925}, finish};
    const auto unavailable = RouteProvider::approximateTrack({}, observed, QStringLiteral("car"), 50, {});
    QVERIFY(!unavailable.error.isEmpty());
    const auto cancelled = std::make_shared<RouteProvider::ApproximationProgress>();
    cancelled->cancelled.store(true);
    const auto cancelledResult = RouteProvider::approximateTrack({fixture}, observed, QStringLiteral("car"), 50, {}, cancelled);
    QVERIFY(!cancelledResult.error.isEmpty());
    QVERIFY(cancelledResult.points.isEmpty());
    const auto invalidDistance = RouteProvider::approximateTrack({fixture}, observed, QStringLiteral("car"), -1, {});
    QVERIFY(!invalidDistance.error.isEmpty());
    const auto matched = RouteProvider::approximateTrack({fixture}, observed, QStringLiteral("car"), 100, {});
    QVERIFY2(matched.error.isEmpty(), qPrintable(matched.error));
    QVERIFY(matched.geometry);
    QVERIFY(matched.points.size() > 2);
    QCOMPARE(matched.approximationIndices.size(), observed.size());
    QCOMPARE(matched.approximationIndices.first(), 0);
    const auto uncovered = RouteProvider::approximateTrack({fixture},
        {{0.0, 0.0}, {0.01, 0.01}}, QStringLiteral("car"), 50, {});
    QVERIFY(!uncovered.error.isEmpty());
    QVERIFY(uncovered.approximationUnmatched);
    QVERIFY(!unavailable.approximationUnmatched);
    QVERIFY(!cancelledResult.approximationUnmatched);
    QList<QPointF> dense;
    for (int i = 0; i <= 1000; ++i)
        dense.append(start + (finish - start) * (i / 1000.0));
    const auto denseMatch = RouteProvider::approximateTrack({fixture}, dense, QStringLiteral("car"), 100, {});
    QVERIFY2(denseMatch.error.isEmpty(), qPrintable(denseMatch.error));
    QCOMPARE(denseMatch.approximationIndices.size(), dense.size());
    for (qsizetype i = 1; i < denseMatch.approximationIndices.size(); ++i)
        QVERIFY(denseMatch.approximationIndices.at(i) >= denseMatch.approximationIndices.at(i - 1));
    map->restoreMaps({fixture}, (start + finish) / 2, 15);
    QTRY_VERIFY(map->mapAvailable());
    auto *action = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(action);
    auto *entryTouch = QTest::createTouchDevice();
    const auto entryTap = [window, entryTouch](QQuickItem *target) {
        QVERIFY(target && target->isVisible() && target->isEnabled());
        const auto position = sceneCenter(target);
        QVERIFY(QRect(QPoint(), window->size()).contains(position));
        QTest::touchEvent(window, entryTouch).press(0, position, window);
        QTest::touchEvent(window, entryTouch).release(0, position, window);
    };
    auto *menu = sceneItem(window->contentItem(), QStringLiteral("compactMapMenu"));
    QTRY_VERIFY(menu && menu->isVisible());
    entryTap(menu);
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    const auto findAction = [action](auto &&find, QQuickItem *parent) -> QQuickItem * {
        if (parent->property("tAction").value<QObject *>() == action
            && parent->property("pressed").isValid() && parent->isVisible())
            return parent;
        for (auto *child : parent->childItems()) {
            if (auto *match = find(find, child))
                return match;
        }
        return nullptr;
    };
    QTRY_VERIFY(findAction(findAction, drawerContent));
    auto *entry = findAction(findAction, drawerContent);
    revealControl(entry);
    QTRY_VERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(entry)));
    entryTap(entry);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_VERIFY(!drawer->property("visible").toBool());
    QTRY_VERIFY(window->property("measuring").toBool());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("measureRoutePanel"))
                && sceneItem(window->contentItem(), QStringLiteral("measureRoutePanel"))->isVisible());
    auto recorded = std::make_shared<OsmAnd::GpxDocument>();
    auto recordedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto recordedSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const auto &coordinate : observed) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        point->timestamp = QDateTime::fromString(QStringLiteral("2026-01-01T12:00:00Z"), Qt::ISODate);
        recordedSegment->points.append(point);
    }
    recordedTrack->segments.append(recordedSegment);
    recorded->tracks.append(recordedTrack);

    // A segment outside the offline map must not prevent applying the
    // matching segment or lose its original coordinates and timestamps.
    auto uncoveredSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const QPointF coordinate : {QPointF(0.0, 0.0), QPointF(0.01, 0.01)}) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        point->timestamp = recordedSegment->points.first()->timestamp;
        uncoveredSegment->points.append(point);
    }
    recordedTrack->segments.prepend(uncoveredSegment);
    MeasureRoute partial;
    partial.setRoutingMaps({fixture});
    QVERIFY(partial.load(*recorded));
    const auto originalMixedPaths = partial.paths();
    QVERIFY(partial.previewApproximation(QStringLiteral("car"), 100));
    QTRY_VERIFY_WITH_TIMEOUT(!partial.approximating(), 30000);
    QVERIFY2(partial.approximationPreview(), qPrintable(partial.approximationError()));
    QCOMPARE(partial.paths().first(), originalMixedPaths.first());
    QVERIFY(partial.paths().last().toList().size() > observed.size());
    const double uncoveredDistance = QGeoCoordinate(0, 0).distanceTo(QGeoCoordinate(0.01, 0.01));
    QVERIFY(qAbs(partial.distanceMeters() - matched.distance - uncoveredDistance) < 0.01);
    QVERIFY(partial.applyApproximation());
    const auto partialGpx = partial.toGpx();
    QVERIFY(partialGpx);
    const auto partialSegments = partialGpx->tracks.first()->segments;
    QCOMPARE(partialSegments.size(), 2);
    QVERIFY(partialSegments.first()->routeSegments.isEmpty());
    QCOMPARE(partialSegments.first()->points.size(), 2);
    QCOMPARE(partialSegments.first()->points.last()->timestamp, uncoveredSegment->points.last()->timestamp);
    QVERIFY(!partialSegments.last()->routeSegments.isEmpty());
    QCOMPARE(partialSegments.last()->points.first()->timestamp, recordedSegment->points.first()->timestamp);
    const auto &generated = partialSegments.last()->points;
    QVERIFY(generated.size() > 2);
    bool advanced = false;
    for (qsizetype i = 1; i < generated.size(); ++i) {
        const auto &a = generated.at(i - 1);
        const auto &b = generated.at(i);
        QVERIFY(a->timestamp.isValid());
        QVERIFY(b->timestamp.isValid());
        // Use Android MapUtils' haversine radius independently of the exporter.
        const auto lat = qDegreesToRadians(b->position.latitude - a->position.latitude);
        const auto lon = qDegreesToRadians(b->position.longitude - a->position.longitude);
        const double h = std::pow(std::sin(lat / 2), 2)
            + std::cos(qDegreesToRadians(a->position.latitude))
                * std::cos(qDegreesToRadians(b->position.latitude)) * std::pow(std::sin(lon / 2), 2);
        const double distance = 2 * 6372800.0 * std::asin(std::sqrt(std::clamp(h, 0.0, 1.0)));
        const auto duration = a->speed > 0 ? qint64(distance / a->speed * 1000.0) : 0;
        QCOMPARE(a->timestamp.msecsTo(b->timestamp), duration);
        advanced |= duration > 0;
    }
    QVERIFY(advanced);
    QCOMPARE(partialGpx->routes.size(), 2);
    QVERIFY(partialGpx->routes.first()->points.isEmpty());
    QCOMPARE(partialGpx->routes.last()->points.size(), observed.size());
    const auto appliedPaths = partial.paths();
    QVERIFY(partial.undo());
    QCOMPARE(partial.paths(), originalMixedPaths);
    QVERIFY(partial.redo());
    QCOMPARE(partial.paths(), appliedPaths);
    const auto redoneGpx = partial.toGpx();
    QVERIFY(redoneGpx);
    QCOMPARE(redoneGpx->tracks.first()->segments.last()->points.first()->timestamp,
             recordedSegment->points.first()->timestamp);

    // Editing the unrelated plain segment after reopening must retain the
    // matched segment's geometry and embedded routing metadata.
    MeasureRoute reopenedPartial;
    QVERIFY(reopenedPartial.load(*partialGpx));
    const auto matchedPathBeforeEdit = reopenedPartial.paths().last();
    QVERIFY(reopenedPartial.movePoint(0, {0.001, 0.001}));
    QCOMPARE(reopenedPartial.paths().last(), matchedPathBeforeEdit);
    const auto editedReopened = reopenedPartial.toGpx();
    QVERIFY(editedReopened);
    const auto retainedSegment = editedReopened->tracks.last()->segments.last();
    QCOMPARE(retainedSegment->routeSegments.size(), partialSegments.last()->routeSegments.size());
    QCOMPARE(retainedSegment->routeTypes.size(), partialSegments.last()->routeTypes.size());
    QCOMPARE(retainedSegment->points.size(), partialSegments.last()->points.size());
    for (qsizetype i = 0; i < retainedSegment->points.size(); ++i) {
        QCOMPARE(retainedSegment->points.at(i)->position.latitude, partialSegments.last()->points.at(i)->position.latitude);
        QCOMPARE(retainedSegment->points.at(i)->position.longitude, partialSegments.last()->points.at(i)->position.longitude);
    }

    // Missing source time must remain missing rather than acquire an epoch value.
    const auto recordedTime = recordedSegment->points.first()->timestamp;
    for (const auto &time : {QDateTime(), QDateTime::fromMSecsSinceEpoch(0, QTimeZone::utc())}) {
        recordedSegment->points.first()->timestamp = time;
        MeasureRoute untimedStart;
        untimedStart.setRoutingMaps({fixture});
        QVERIFY(untimedStart.load(*recorded));
        QVERIFY(untimedStart.previewApproximation(QStringLiteral("car"), 100));
        QTRY_VERIFY_WITH_TIMEOUT(!untimedStart.approximating(), 30000);
        QVERIFY2(untimedStart.approximationPreview(), qPrintable(untimedStart.approximationError()));
        QVERIFY(untimedStart.applyApproximation());
        const auto untimedGpx = untimedStart.toGpx();
        QVERIFY(untimedGpx);
        for (const auto &point : untimedGpx->tracks.first()->segments.last()->points)
            QVERIFY(!point->timestamp.isValid());
    }
    recordedSegment->points.first()->timestamp = recordedTime;

    MeasureRoute whollyUncovered;
    whollyUncovered.setRoutingMaps({fixture});
    QVERIFY(whollyUncovered.load(*recorded, 0));
    QVERIFY(whollyUncovered.previewApproximation(QStringLiteral("car"), 100));
    QTRY_VERIFY_WITH_TIMEOUT(!whollyUncovered.approximating(), 30000);
    QVERIFY(!whollyUncovered.approximationError().isEmpty());
    QVERIFY(!whollyUncovered.approximationPreview());
    QVERIFY(!whollyUncovered.applyApproximation());
    QCOMPARE(whollyUncovered.paths().first(), originalMixedPaths.first());

    // Android uses zero as the absent-time sentinel, even if a GPX parser
    // represents that instant as a valid date. Any nonzero time still counts.
    OsmAnd::GpxDocument epochDocument;
    auto epochTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto epochSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    const auto epoch = QDateTime::fromMSecsSinceEpoch(0, QTimeZone::utc());
    QVERIFY(recordedSegment->points.size() >= 3);
    for (qsizetype i = 0; i < 3; ++i) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = recordedSegment->points.at(i)->position;
        point->timestamp = epoch;
        epochSegment->points.append(point);
    }
    epochTrack->segments.append(epochSegment);
    epochDocument.tracks.append(epochTrack);
    MeasureRoute epochRoute;
    QVERIFY(epochRoute.load(epochDocument));
    QVERIFY(!epochRoute.approximationWarningNeeded());
    // Keep an explicit epoch timestamp distinct from an absent timestamp
    // through native GPX serialization and reopening the measurement editor.
    epochSegment->points[1]->timestamp = QDateTime();
    QVERIFY(epochRoute.load(epochDocument));
    const auto epochExport = epochRoute.toGpx();
    QVERIFY(epochExport);
    QTemporaryDir epochDirectory;
    QVERIFY(epochDirectory.isValid());
    const auto epochPath = epochDirectory.filePath(QStringLiteral("epoch-and-missing.gpx"));
    QVERIFY(epochExport->saveTo(epochPath, QStringLiteral("OsmAndRouterV2")));
    const auto epochReloaded = OsmAnd::GpxDocument::loadFrom(epochPath);
    QVERIFY(epochReloaded);
    QCOMPARE(epochReloaded->tracks.size(), 1);
    QCOMPARE(epochReloaded->tracks.first()->segments.size(), 1);
    const auto epochPoints = epochReloaded->tracks.first()->segments.first()->points;
    QCOMPARE(epochPoints.size(), 3);
    QCOMPARE(epochPoints.at(0)->timestamp, epoch);
    QVERIFY(!epochPoints.at(1)->timestamp.isValid());
    QCOMPARE(epochPoints.at(2)->timestamp, epoch);
    MeasureRoute reopenedEpoch;
    QVERIFY(reopenedEpoch.load(*epochReloaded));
    QVERIFY(!reopenedEpoch.approximationWarningNeeded());
    const auto epochReexport = reopenedEpoch.toGpx();
    QVERIFY(epochReexport);
    QCOMPARE(epochReexport->tracks.size(), 1);
    QCOMPARE(epochReexport->tracks.first()->segments.size(), 1);
    const auto reexportedEpochPoints = epochReexport->tracks.first()->segments.first()->points;
    QCOMPARE(reexportedEpochPoints.size(), 3);
    QCOMPARE(reexportedEpochPoints.at(0)->timestamp, epoch);
    QVERIFY(!reexportedEpochPoints.at(1)->timestamp.isValid());
    QCOMPARE(reexportedEpochPoints.at(2)->timestamp, epoch);
    auto beforeEpoch = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    beforeEpoch->position = epochSegment->points.last()->position;
    beforeEpoch->timestamp = epoch.addMSecs(-1);
    epochSegment->points.last() = beforeEpoch;
    QVERIFY(epochRoute.load(epochDocument));
    QVERIFY(epochRoute.approximationWarningNeeded());
    // Exercise the same partial result through the editor's visible controls.
    QVERIFY(measurement->load(*recorded));
    const auto mixedBeforeTouch = measurement->paths();
    const auto mixedItem = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *mixedTouch = QTest::createTouchDevice();
    const auto mixedTap = [window, mixedTouch](QQuickItem *target) {
        QVERIFY(target && target->isVisible());
        const auto position = sceneCenter(target);
        QTest::touchEvent(window, mixedTouch).press(0, position, window);
        QTest::touchEvent(window, mixedTouch).release(0, position, window);
    };
    QTRY_VERIFY(mixedItem("approximateMeasurement") && mixedItem("approximateMeasurement")->isVisible());
    waitForLayers(window);
    auto *approximate = mixedItem("approximateMeasurement");
    QTRY_VERIFY(approximate->isEnabled());
    QTRY_VERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(approximate)));
    saveScreenshot(window, QStringLiteral("phone-measurement-partial-before-approximate.png"));
    mixedTap(approximate);
    auto *mixedDialog = window->findChild<QObject *>(QStringLiteral("measurementApproximationDialog"));
    QVERIFY(mixedDialog);
    QTRY_VERIFY(mixedDialog->property("opened").toBool());
    auto *mixedDistance = mixedItem("approximationDistance");
    QVERIFY(mixedDistance && mixedDistance->isVisible() && mixedDistance->isEnabled());
    // Compare the keyboard-selected preview against the same recorded fixture
    // approximated directly, and require a distinguishable zero-threshold oracle.
    MeasureRoute zeroThreshold;
    zeroThreshold.setRoutingMaps({fixture});
    QVERIFY(zeroThreshold.load(*recorded));
    QVERIFY(zeroThreshold.previewApproximation(QStringLiteral("car"), 0));
    QTRY_VERIFY_WITH_TIMEOUT(!zeroThreshold.approximating(), 30000);
    QVERIFY(!zeroThreshold.approximationPreview() || zeroThreshold.paths() != appliedPaths);
    mixedDistance->forceActiveFocus(Qt::TabFocusReason);
    QTRY_VERIFY(mixedDistance->hasActiveFocus());
    for (int i = 0; i < 20; ++i)
        QTest::keyClick(window, Qt::Key_Right);
    QCOMPARE(mixedDistance->property("value").toInt(), 100);
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QVERIFY2(measurement->approximationPreview(), qPrintable(measurement->approximationError()));
    QCOMPARE(measurement->paths(), appliedPaths);
    QTRY_VERIFY(mixedDistance->width() > 0 && mixedDistance->height() > 0);
    const auto endSlider = mixedDistance->mapToScene(QPointF(mixedDistance->width() * 0.95, mixedDistance->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(), window->size()).contains(endSlider));
    QTest::touchEvent(window, mixedTouch).press(0, endSlider, window);
    QTest::touchEvent(window, mixedTouch).release(0, endSlider, window);
    QTRY_VERIFY(mixedDistance->property("value").toDouble() > 50);
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QVERIFY2(measurement->approximationPreview(), qPrintable(measurement->approximationError()));
    QCOMPARE(measurement->paths().first(), mixedBeforeTouch.first());
    QVERIFY(measurement->paths().last() != mixedBeforeTouch.last());
    auto *mixedStatus = mixedItem("approximationStatus");
    QVERIFY(mixedStatus);
    QVERIFY(mixedStatus->property("text").toString().isEmpty());
    QVERIFY(mixedItem("applyApproximation")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-measurement-partial-preview.png"));
    mixedTap(mixedItem("applyApproximation"));
    QTRY_VERIFY(!mixedDialog->property("opened").toBool());
    QVERIFY(!measurement->approximationPreview());
    QCOMPARE(measurement->paths().first(), mixedBeforeTouch.first());
    QVERIFY(measurement->paths().last() != mixedBeforeTouch.last());
    const auto mixedApplied = measurement->toGpx();
    QVERIFY(mixedApplied);
    QCOMPARE(mixedApplied->tracks.first()->segments.size(), 2);
    const auto untouched = mixedApplied->tracks.first()->segments.first();
    const auto routed = mixedApplied->tracks.first()->segments.last();
    QCOMPARE(untouched->points.size(), uncoveredSegment->points.size());
    for (qsizetype i = 0; i < untouched->points.size(); ++i) {
        QCOMPARE(untouched->points.at(i)->position.latitude, uncoveredSegment->points.at(i)->position.latitude);
        QCOMPARE(untouched->points.at(i)->position.longitude, uncoveredSegment->points.at(i)->position.longitude);
        QCOMPARE(untouched->points.at(i)->timestamp, uncoveredSegment->points.at(i)->timestamp);
    }
    QVERIFY(untouched->routeSegments.isEmpty());
    QVERIFY(!routed->routeSegments.isEmpty());
    QCOMPARE(mixedApplied->routes.size(), 2);
    const auto routedControls = mixedApplied->routes.last()->points;
    QCOMPARE(routedControls.size(), observed.size());
    int lastIndex = -1;
    for (const auto &control : routedControls) {
        const int index = control->getValues().value(QStringLiteral("trkpt_idx")).toInt();
        QVERIFY(index >= lastIndex && index < routed->points.size());
        lastIndex = index;
    }
    QCOMPARE(lastIndex, routed->points.size() - 1);
    for (const auto &part : routed->routeSegments) {
        QVERIFY(part->startTrackPointIndex.toInt() >= 0);
        QVERIFY(part->startTrackPointIndex.toInt() + part->length.toInt() <= routed->points.size());
    }
    // A plain segment followed by a routed segment must survive serialization
    // and editor reload without confusing the controls for the two segments.
    QTemporaryDir mixedRoundtripDirectory;
    QVERIFY(mixedRoundtripDirectory.isValid());
    const auto mixedPath = mixedRoundtripDirectory.filePath(QStringLiteral("plain-routed.gpx"));
    QVERIFY(mixedApplied->saveTo(mixedPath, QStringLiteral("OsmAndRouterV2")));
    const auto mixedRoundtripReloaded = OsmAnd::GpxDocument::loadFrom(mixedPath);
    QVERIFY(mixedRoundtripReloaded);
    QCOMPARE(mixedRoundtripReloaded->tracks.first()->segments.size(), 2);
    QCOMPARE(mixedRoundtripReloaded->tracks.first()->segments.first()->points.size(), uncoveredSegment->points.size());
    QVERIFY(mixedRoundtripReloaded->tracks.first()->segments.first()->routeSegments.isEmpty());
    QVERIFY(!mixedRoundtripReloaded->tracks.first()->segments.last()->routeSegments.isEmpty());
    MeasureRoute mixedReopened;
    QVERIFY(mixedReopened.load(*mixedRoundtripReloaded));
    QCOMPARE(mixedReopened.paths().size(), 2);
    const auto mixedReexport = mixedReopened.toGpx();
    QVERIFY(mixedReexport);
    QCOMPARE(mixedReexport->tracks.first()->segments.size(), 2);
    QCOMPARE(mixedReexport->tracks.first()->segments.first()->points.size(), uncoveredSegment->points.size());
    const auto reexportedRouted = mixedReexport->tracks.first()->segments.last();
    const auto diskRouted = mixedRoundtripReloaded->tracks.first()->segments.last();
    QVERIFY(!diskRouted->points.isEmpty());
    QCOMPARE(reexportedRouted->points.size(), diskRouted->points.size());
    for (qsizetype i = 0; i < diskRouted->points.size(); ++i) {
        QCOMPARE(reexportedRouted->points.at(i)->position.latitude, diskRouted->points.at(i)->position.latitude);
        QCOMPARE(reexportedRouted->points.at(i)->position.longitude, diskRouted->points.at(i)->position.longitude);
        QCOMPARE(reexportedRouted->points.at(i)->timestamp, diskRouted->points.at(i)->timestamp);
    }
    for (qsizetype i = 0; i < uncoveredSegment->points.size(); ++i) {
        QCOMPARE(mixedReexport->tracks.first()->segments.first()->points.at(i)->position.latitude,
                 uncoveredSegment->points.at(i)->position.latitude);
        QCOMPARE(mixedReexport->tracks.first()->segments.first()->points.at(i)->position.longitude,
                 uncoveredSegment->points.at(i)->position.longitude);
        QCOMPARE(mixedReexport->tracks.first()->segments.first()->points.at(i)->timestamp,
                 uncoveredSegment->points.at(i)->timestamp);
    }
    saveScreenshot(window, QStringLiteral("phone-measurement-partial-applied.png"));
    QTRY_VERIFY(mixedItem("undoMeasureRoute") && mixedItem("undoMeasureRoute")->isEnabled());
    mixedTap(mixedItem("undoMeasureRoute"));
    QTRY_COMPARE(measurement->paths(), mixedBeforeTouch);
    const auto mixedUndone = measurement->toGpx();
    QVERIFY(mixedUndone);
    QCOMPARE(mixedUndone->tracks.first()->segments.size(), 2);
    QVERIFY(mixedUndone->tracks.first()->segments.first()->routeSegments.isEmpty());
    QVERIFY(mixedUndone->tracks.first()->segments.last()->routeSegments.isEmpty());
    recordedTrack->segments.removeFirst();

    QVERIFY(measurement->load(*recorded));
    QVERIFY(measurement->approximationWarningNeeded());
    const auto recordedPoints = measurement->points();
    const auto recordedPaths = measurement->paths();
    const auto find = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *warningTouch = QTest::createTouchDevice();
    const auto warningTap = [window, warningTouch](QQuickItem *target) {
        QVERIFY(target && target->isVisible());
        const auto position = sceneCenter(target);
        QTest::touchEvent(window, warningTouch).press(0, position, window);
        QTest::touchEvent(window, warningTouch).release(0, position, window);
    };
    QTRY_VERIFY(find("measurementRouting") && find("measurementRouting")->isVisible());
    waitForLayers(window);
    warningTap(find("measurementRouting"));
    auto *warning = window->findChild<QObject *>(QStringLiteral("measurementSnapWarning"));
    QVERIFY(warning);
    QTRY_VERIFY(warning->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-measurement-snap-warning.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!warning->property("opened").toBool());
    QCOMPARE(measurement->points(), recordedPoints);
    QCOMPARE(measurement->paths(), recordedPaths);
    warningTap(find("measurementRouting"));
    QTRY_VERIFY(warning->property("opened").toBool());
    warningTap(find("measurementConnectStraight"));
    QTRY_VERIFY(!warning->property("opened").toBool());
    QVERIFY(!measurement->approximationWarningNeeded());
    QVERIFY(!measurement->pointRoutingRestricted());
    QCOMPARE(measurement->paths(), recordedPaths);
    QVERIFY(measurement->undo());
    QVERIFY(measurement->approximationWarningNeeded());
    QCOMPARE(measurement->points(), recordedPoints);
    QCOMPARE(measurement->paths(), recordedPaths);
    QVERIFY(measurement->redo());
    QVERIFY(!measurement->approximationWarningNeeded());
    QCOMPARE(measurement->points(), recordedPoints);
    QCOMPARE(measurement->paths(), recordedPaths);
    QVERIFY(measurement->undo());
    warningTap(find("measurementRouting"));
    QTRY_VERIFY(warning->property("opened").toBool());
    warningTap(find("measurementAttachRoads"));
    auto *warningApproximation = window->findChild<QObject *>(QStringLiteral("measurementApproximationDialog"));
    QVERIFY(warningApproximation);
    QTRY_VERIFY(warningApproximation->property("opened").toBool());
    auto *approximationProfile = find("approximationProfile");
    QVERIFY(approximationProfile);
    QCOMPARE(approximationProfile->property("currentValue").toString(), QStringLiteral("car"));
    QCOMPARE(mixedDistance->property("value").toInt(), 50);
    const auto warningSlider = mixedDistance->mapToScene(
        QPointF(mixedDistance->width() * 0.95, mixedDistance->height() / 2)).toPoint();
    QTest::touchEvent(window, warningTouch).press(0, warningSlider, window);
    QTest::touchEvent(window, warningTouch).release(0, warningSlider, window);
    QTRY_VERIFY(mixedDistance->property("value").toDouble() > 50);
    warningTap(find("cancelApproximation"));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QCOMPARE(measurement->points(), recordedPoints);
    QCOMPARE(measurement->paths(), recordedPaths);
    QVERIFY(measurement->approximationWarningNeeded());
    warningTap(find("measurementRouting"));
    QTRY_VERIFY(warning->property("opened").toBool());
    warningTap(find("measurementAttachRoads"));
    QTRY_VERIFY(warningApproximation->property("opened").toBool());
    QCOMPARE(mixedDistance->property("value").toInt(), 50);
    warningTap(find("cancelApproximation"));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QCOMPARE(measurement->points(), recordedPoints);
    QCOMPARE(measurement->paths(), recordedPaths);
    QVERIFY(measurement->approximationWarningNeeded());
    QCOMPARE(recordedSegment->points.size(), 3);

    OsmAnd::GpxDocument untimed;
    auto untimedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto untimedSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const auto &coordinate : observed) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        untimedSegment->points.append(point);
    }
    untimedTrack->segments.append(untimedSegment);
    untimed.tracks.append(untimedTrack);
    // Editing a track without times must not invent timestamps in the GPX
    // written to disk, including for newly inserted points.
    MeasureRoute untimedEdited;
    QVERIFY(untimedEdited.load(untimed));
    QVERIFY(untimedEdited.movePoint(0, {observed.first().x() + 0.0001, observed.first().y()}));
    QVERIFY(untimedEdited.addAfter(0, {observed.first().x() + 0.0002, observed.first().y()}));
    QVERIFY(untimedEdited.undo());
    QVERIFY(untimedEdited.redo());
    const auto editedUntimedGpx = untimedEdited.toGpx();
    QVERIFY(editedUntimedGpx);
    QCOMPARE(editedUntimedGpx->tracks.first()->segments.first()->points.size(), observed.size() + 1);
    QTemporaryDir editedUntimedDirectory;
    QVERIFY(editedUntimedDirectory.isValid());
    const auto editedUntimedPath = editedUntimedDirectory.filePath(QStringLiteral("edited-untimed.gpx"));
    QVERIFY(editedUntimedGpx->saveTo(editedUntimedPath, QStringLiteral("OsmAndRouterV2")));
    QFile editedUntimedFile(editedUntimedPath);
    QVERIFY(editedUntimedFile.open(QIODevice::ReadOnly));
    QVERIFY(!editedUntimedFile.readAll().contains("<time>"));
    const auto editedUntimedReloaded = OsmAnd::GpxDocument::loadFrom(editedUntimedPath);
    QVERIFY(editedUntimedReloaded);
    const auto editedUntimedPoints = editedUntimedReloaded->tracks.first()->segments.first()->points;
    QCOMPARE(editedUntimedPoints.size(), observed.size() + 1);
    for (const auto &point : editedUntimedPoints)
        QVERIFY(!point->timestamp.isValid());
    for (const auto &point : untimedSegment->points)
        QVERIFY(!point->timestamp.isValid());
    QVERIFY(measurement->load(untimed));
    measurement->setSelectedIndex(1);
    QVERIFY(measurement->pointRoutingRestricted());
    QVERIFY(!measurement->approximationWarningNeeded());
    const auto untimedPoints = measurement->points();
    for (const auto scope : {MeasureRoute::BeforePoint, MeasureRoute::AfterPoint,
                             MeasureRoute::IncomingLeg, MeasureRoute::OutgoingLeg})
        QVERIFY(!measurement->setRoutingProfile(QStringLiteral("car"), scope));
    QCOMPARE(measurement->points(), untimedPoints);

    warningTap(find("measurementRouting"));
    auto *untimedRouting = window->findChild<QObject *>(QStringLiteral("measurementRoutingDialog"));
    QVERIFY(untimedRouting);
    QTRY_VERIFY(untimedRouting->property("opened").toBool());
    auto *untimedScope = find("measurementRouteScope");
    QTRY_VERIFY(untimedScope && untimedScope->isVisible());
    QCOMPARE(untimedScope->property("count").toInt(), 2);
    warningTap(untimedScope);
    auto *scopePopup = untimedScope->property("popup").value<QObject *>();
    QVERIFY(scopePopup);
    QTRY_VERIFY(scopePopup->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-measurement-untimed-routing-scopes.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!scopePopup->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!untimedRouting->property("opened").toBool());
    QVERIFY(measurement->setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
    QVERIFY(!measurement->pointRoutingRestricted());
    QVERIFY(measurement->undo());
    QVERIFY(measurement->pointRoutingRestricted());

    auto secondUntimedSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const auto &coordinate : observed) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        secondUntimedSegment->points.append(point);
    }
    untimedTrack->segments.append(secondUntimedSegment);
    QVERIFY(measurement->load(untimed));
    const auto originalSegmentPaths = measurement->paths();
    QCOMPARE(originalSegmentPaths.size(), 2);
    auto sourceProfile = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
    sourceProfile->name = QStringLiteral("profile");
    sourceProfile->value = QStringLiteral("source-profile");
    untimedSegment->points.first()->addExtension(sourceProfile);
    const auto plainGpx = measurement->toGpx();
    QVERIFY(plainGpx);
    QTemporaryDir plainDirectory;
    QVERIFY(plainDirectory.isValid());
    const auto plainPath = plainDirectory.filePath(QStringLiteral("plain-plain.gpx"));
    QVERIFY(plainGpx->saveTo(plainPath, QStringLiteral("OsmAndRouterV2")));
    QCOMPARE(untimedSegment->points.first()->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("source-profile"));
    const auto plainReloaded = OsmAnd::GpxDocument::loadFrom(plainPath);
    QVERIFY(plainReloaded);
    QCOMPARE(plainReloaded->tracks.first()->segments.size(), 2);
    MeasureRoute plainReopened;
    QVERIFY(plainReopened.load(*plainReloaded));
    QCOMPARE(plainReopened.paths(), originalSegmentPaths);
    const auto plainReexport = plainReopened.toGpx();
    QVERIFY(plainReexport);
    QCOMPARE(plainReexport->tracks.first()->segments.size(), 2);
    for (qsizetype s = 0; s < 2; ++s) {
        const auto original = untimedTrack->segments.at(s);
        const auto result = plainReexport->tracks.first()->segments.at(s);
        QCOMPARE(result->points.size(), original->points.size());
        for (qsizetype i = 0; i < original->points.size(); ++i) {
            QCOMPARE(result->points.at(i)->position.latitude, original->points.at(i)->position.latitude);
            QCOMPARE(result->points.at(i)->position.longitude, original->points.at(i)->position.longitude);
        }
    }
    QVERIFY(measurement->setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 30000);
    QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
    const auto routedSegmentPaths = measurement->paths();
    QCOMPARE(routedSegmentPaths.size(), 2);
    QVERIFY(routedSegmentPaths != originalSegmentPaths);
    QVERIFY(measurement->undo());
    QCOMPARE(measurement->paths(), originalSegmentPaths);
    QVERIFY(measurement->redo());
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 30000);
    QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
    QCOMPARE(measurement->paths(), routedSegmentPaths);

    measurement->reset();
    for (const auto &point : observed)
        QVERIFY(measurement->append(point));
    QVERIFY(!measurement->pointRoutingRestricted());
    measurement->setSelectedIndex(1);
    const auto originalPoints = measurement->points();
    QVERIFY(measurement->previewApproximation(QStringLiteral("car"), -1));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QVERIFY(!measurement->approximationError().isEmpty());
    QCOMPARE(measurement->points(), originalPoints);
    QVERIFY(!measurement->approximationPreview());

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *item) {
        const auto position = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("measurementRouting") && item("measurementRouting")->isVisible());
    waitForLayers(window);
    const auto originalPaths = measurement->paths();
    QVERIFY(measurement->setRoutingProfile(QStringLiteral("bicycle"), MeasureRoute::NewPoints));
    tap(item("approximateMeasurement"));
    auto *approximation = window->findChild<QObject *>(QStringLiteral("measurementApproximationDialog"));
    QVERIFY(approximation);
    QTRY_VERIFY(approximation->property("opened").toBool());
    approximationProfile = item("approximationProfile");
    QVERIFY(approximationProfile);
    QCOMPARE(approximationProfile->property("currentValue").toString(), QStringLiteral("bicycle"));
    auto *distance = item("approximationDistance");
    QVERIFY(distance);
    auto *accessibleDistance = QAccessible::queryAccessibleInterface(distance);
    QVERIFY(accessibleDistance);
    QCOMPARE(accessibleDistance->role(), QAccessible::Slider);
    QCOMPARE(accessibleDistance->text(QAccessible::Name), QStringLiteral("Threshold distance (m)"));
    // Each new approximation starts with Android's default threshold.
    QCOMPARE(distance->property("value").toInt(), 50);
    QVERIFY(measurement->approximating());
    QVERIFY(item("approximationProgress")->isVisible());
    // Start from the adjacent profile control and reach the slider with Tab.
    approximationProfile->forceActiveFocus(Qt::TabFocusReason);
    QTRY_VERIFY(approximationProfile->hasActiveFocus());
    for (int i = 0; i < 10 && !distance->hasActiveFocus(); ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY(distance->hasActiveFocus());
    const int initialDistance = distance->property("value").toInt();
    QVERIFY(initialDistance >= 10 && initialDistance <= 100);
    QTest::keyClick(window, Qt::Key_Left);
    QCOMPARE(distance->property("value").toInt(), initialDistance - 5);
    QTest::keyClick(window, Qt::Key_Left);
    QCOMPARE(distance->property("value").toInt(), initialDistance - 10);
    QTest::keyClick(window, Qt::Key_Right);
    QCOMPARE(distance->property("value").toInt(), initialDistance - 5);
    // Android Material Slider also accepts plus, equals and minus.
    QTest::keyClick(window, Qt::Key_Plus);
    QCOMPARE(distance->property("value").toInt(), initialDistance);
    QTest::keyClick(window, Qt::Key_Minus);
    QCOMPARE(distance->property("value").toInt(), initialDistance - 5);
    QTest::keyClick(window, Qt::Key_Equal);
    QCOMPARE(distance->property("value").toInt(), initialDistance);
    QVERIFY(distance->hasActiveFocus());
    tap(item("cancelApproximation"));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QVERIFY(!measurement->approximationPreview());
    QCOMPARE(measurement->paths(), originalPaths);
    QCOMPARE(measurement->routingProfile(), QStringLiteral("bicycle"));
    QVERIFY(measurement->undo());
    tap(item("approximateMeasurement"));
    QTRY_VERIFY(approximation->property("opened").toBool());
    // This sparse Riga fixture needs a wider matching threshold than the
    // default; change it by touch while the initial calculation is running.
    const auto sliderRight = distance->mapToScene(QPointF(distance->width() * 0.95, distance->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, sliderRight, window);
    QTest::touchEvent(window, touch).release(0, sliderRight, window);
    QTRY_VERIFY(distance->property("value").toDouble() > 50);
    QCOMPARE(accessibleDistance->text(QAccessible::Name), QStringLiteral("Threshold distance (m)"));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QVERIFY2(measurement->approximationError().isEmpty(), qPrintable(measurement->approximationError()));
    QVERIFY(measurement->approximationPreview());
    saveScreenshot(window, QStringLiteral("phone-measurement-approximation.png"));
    // A user-selected threshold automatically replaces the preview, without
    // committing the original control points.
    const auto sliderEnd = distance->mapToScene(QPointF(distance->width(), distance->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, sliderEnd, window);
    QTest::touchEvent(window, touch).release(0, sliderEnd, window);
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QVERIFY2(measurement->approximationPreview(), qPrintable(measurement->approximationError()));
    QCOMPARE(measurement->points(), originalPoints);
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!approximation->property("opened").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QVERIFY(!measurement->approximationPreview());
    QCOMPARE(measurement->paths(), originalPaths);
    tap(item("approximateMeasurement"));
    QTRY_VERIFY(approximation->property("opened").toBool());
    QCOMPARE(distance->property("value").toInt(), 50);
    const auto reopenedSliderRight = distance->mapToScene(
        QPointF(distance->width() * 0.95, distance->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, reopenedSliderRight, window);
    QTest::touchEvent(window, touch).release(0, reopenedSliderRight, window);
    QTRY_VERIFY(distance->property("value").toDouble() > 50);
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QVERIFY2(measurement->approximationPreview(), qPrintable(measurement->approximationError()));
    tap(item("applyApproximation"));
    QTRY_VERIFY(!approximation->property("opened").toBool());
    const auto approximated = measurement->toGpx();
    QVERIFY(approximated);
    const auto matchedSegment = approximated->tracks.first()->segments.first();
    const auto matchedControls = approximated->routes.first()->points;
    QCOMPARE(matchedControls.size(), 3);
    int previousIndex = -1;
    for (const auto &control : matchedControls) {
        const auto index = control->getValues().value(QStringLiteral("trkpt_idx")).toInt();
        QVERIFY(index >= previousIndex && index < matchedSegment->points.size());
        previousIndex = index;
    }
    QCOMPARE(previousIndex, matchedSegment->points.size() - 1);
    for (const auto &part : matchedSegment->routeSegments) {
        QVERIFY(part->startTrackPointIndex.toInt() >= 0);
        QVERIFY(part->startTrackPointIndex.toInt() + part->length.toInt() <= matchedSegment->points.size());
    }
    const QTemporaryDir savedDirectory;
    QVERIFY(savedDirectory.isValid());
    Tracks savedTracks(savedDirectory.path());
    QVERIFY2(savedTracks.saveRoute(*approximated, QStringLiteral("Approximated copy"), true),
             qPrintable(savedTracks.error()));
    const auto savedApproximation = savedTracks.document(0);
    QVERIFY(savedApproximation);
    QCOMPARE(savedApproximation->routes.first()->points.size(), 3);
    QVERIFY(!savedApproximation->tracks.first()->segments.first()->routeSegments.isEmpty());
    // Relocate an embedded route outside the fixture while keeping its route
    // metadata and distinct profile. A second segment remains matchable.
    const auto relocated = std::const_pointer_cast<OsmAnd::GpxDocument>(savedTracks.document(0));
    auto embedded = relocated->tracks.first()->segments.first();
    auto embeddedControls = relocated->routes.first();
    for (auto &point : embedded->points) {
        point->position.latitude -= 56.9;
        point->position.longitude -= 24.1;
    }
    for (auto &point : embeddedControls->points) {
        point->position.latitude -= 56.9;
        point->position.longitude -= 24.1;
        point->removeExtension(QStringLiteral("profile"));
        auto profile = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
        profile->name = QStringLiteral("profile");
        profile->value = QStringLiteral("bicycle");
        point->addExtension(profile);
    }
    relocated->tracks.first()->segments.append(recordedSegment);
    relocated->routes.append(std::make_shared<OsmAnd::GpxDocument::Route>());
    // Empty GPX segments have no editable points and must not shift the
    // geometry and metadata belonging to the subsequent routed segment.
    relocated->tracks.first()->segments.prepend(std::make_shared<OsmAnd::GpxDocument::TrkSegment>());
    MeasureRoute withEmptySegment;
    withEmptySegment.setRoutingMaps({fixture});
    QVERIFY(withEmptySegment.load(*relocated));
    QCOMPARE(withEmptySegment.paths().size(), 2);
    QList<QVariant> expectedEmbedded;
    for (const auto &point : embedded->points)
        expectedEmbedded.append(QPointF(point->position.longitude, point->position.latitude));
    QCOMPARE(withEmptySegment.paths().first().toList(), expectedEmbedded);
    const auto emptyFirstExport = withEmptySegment.toGpx();
    QVERIFY(emptyFirstExport);
    QCOMPARE(emptyFirstExport->tracks.first()->segments.first()->routeSegments.size(), embedded->routeSegments.size());
    const QTemporaryDir emptyDirectory;
    QVERIFY(emptyDirectory.isValid());
    Tracks emptyTracks(emptyDirectory.path());
    QVERIFY2(emptyTracks.saveRoute(*emptyFirstExport, QStringLiteral("Empty segment"), true),
             qPrintable(emptyTracks.error()));
    const auto emptyReloaded = emptyTracks.document(0);
    QVERIFY(emptyReloaded);
    MeasureRoute emptyReopened;
    QVERIFY(emptyReopened.load(*emptyReloaded));
    QCOMPARE(emptyReopened.paths().first().toList(), expectedEmbedded);
    const int plainStart = embeddedControls->points.size();
    const auto originalPlain = withEmptySegment.points().at(plainStart).toPointF();
    QVERIFY(withEmptySegment.movePoint(plainStart, originalPlain + QPointF(0.00001, 0)));
    QCOMPARE(withEmptySegment.paths().first().toList(), expectedEmbedded);
    const auto editedEmptyExport = withEmptySegment.toGpx();
    QVERIFY(editedEmptyExport);
    QCOMPARE(editedEmptyExport->tracks.first()->segments.first()->routeSegments.size(), embedded->routeSegments.size());
    QVERIFY(withEmptySegment.undo());
    QCOMPARE(withEmptySegment.paths().first().toList(), expectedEmbedded);
    QVERIFY(withEmptySegment.redo());
    QCOMPARE(withEmptySegment.paths().first().toList(), expectedEmbedded);
    relocated->tracks.first()->segments.removeFirst();
    MeasureRoute mixedSaved;
    mixedSaved.setRoutingMaps({fixture});
    QVERIFY(mixedSaved.load(*relocated));
    const auto embeddedPath = mixedSaved.paths().first();
    const auto embeddedParts = embedded->routeSegments.size();
    const auto embeddedTypes = embedded->routeTypes.size();
    const auto secondSegmentFirst = embeddedControls->points.size();
    QVERIFY(mixedSaved.points().size() > secondSegmentFirst + 1);
    QVERIFY(mixedSaved.reorderPoint(secondSegmentFirst, secondSegmentFirst + 1));
    QCOMPARE(mixedSaved.paths().first(), embeddedPath);
    QVERIFY(mixedSaved.undo());
    QCOMPARE(mixedSaved.paths().first(), embeddedPath);
    const auto mixedBeforeFailure = mixedSaved.paths();
    const bool mixedExportableBeforeFailure = bool(mixedSaved.toGpx());
    const auto committedError = mixedSaved.routingError();
    QVERIFY(mixedSaved.recalculateAll());
    QVERIFY(!mixedSaved.toGpx());
    QTRY_VERIFY_WITH_TIMEOUT(!mixedSaved.calculating(), 30000);
    QVERIFY(!mixedSaved.recalculationError().isEmpty());
    QCOMPARE(mixedSaved.routingError(), committedError);
    QCOMPARE(mixedSaved.paths(), mixedBeforeFailure);
    QCOMPARE(bool(mixedSaved.toGpx()), mixedExportableBeforeFailure);
    // Put an independently verified routable leg before the relocated failing
    // segment, so failure cannot be mistaken for an early abort.
    const QTemporaryDir laterFailureDirectory;
    QVERIFY(laterFailureDirectory.isValid());
    Tracks laterFailureTracks(laterFailureDirectory.path());
    QVERIFY(laterFailureTracks.saveRoute(*approximated, QStringLiteral("Later failure"), true));
    const auto laterFailureDocument = std::const_pointer_cast<OsmAnd::GpxDocument>(laterFailureTracks.document(0));
    QVERIFY(laterFailureDocument);
    laterFailureDocument->tracks.first()->segments.append(embedded);
    laterFailureDocument->routes.append(embeddedControls);
    const auto firstControls = laterFailureDocument->routes.first()->points;
    QVERIFY(firstControls.size() >= 2);
    const auto positionOf = [](const auto &point) {
        return QPointF(point->position.longitude, point->position.latitude);
    };
    for (qsizetype i = 0; i + 1 < firstControls.size(); ++i) {
        const auto profile = firstControls[i]->getValues().value(QStringLiteral("profile")).toString();
        QVERIFY(!profile.isEmpty());
        const auto firstLeg = RouteProvider::snapMeasurementLeg({fixture}, positionOf(firstControls[i]),
                                                                 positionOf(firstControls[i + 1]), profile, {}, {});
        QVERIFY2(firstLeg.error.isEmpty(), qPrintable(firstLeg.error));
        QVERIFY(firstLeg.points.size() >= 2);
    }
    const auto failedLeg = RouteProvider::snapMeasurementLeg({fixture}, positionOf(embeddedControls->points[0]),
                                                              positionOf(embeddedControls->points[1]),
                                                              QStringLiteral("bicycle"), {}, {});
    QVERIFY(!failedLeg.error.isEmpty() || failedLeg.points.size() < 2);
    MeasureRoute laterFailure;
    laterFailure.setRoutingMaps({fixture});
    QVERIFY(laterFailure.load(*laterFailureDocument));
    const auto beforeLaterFailure = laterFailure.paths();
    QVERIFY(laterFailure.toGpx());
    QVERIFY(laterFailure.recalculateAll());
    QTRY_VERIFY_WITH_TIMEOUT(!laterFailure.calculating(), 30000);
    QVERIFY(!laterFailure.recalculationError().isEmpty());
    QCOMPARE(laterFailure.paths(), beforeLaterFailure);
    QVERIFY(laterFailure.toGpx());
    QVERIFY(mixedSaved.previewApproximation(QStringLiteral("car"), 100));
    QTRY_VERIFY_WITH_TIMEOUT(!mixedSaved.approximating(), 30000);
    QVERIFY2(mixedSaved.approximationPreview(), qPrintable(mixedSaved.approximationError()));
    QCOMPARE(mixedSaved.paths().first(), embeddedPath);
    QVERIFY(mixedSaved.applyApproximation());
    const auto mixedAppliedPaths = mixedSaved.paths();
    // Editing an earlier segment must retain the independently matched tail.
    const auto matchedTail = mixedAppliedPaths.last();
    const auto boundary = embeddedControls->points.size() - 1;
    const auto boundaryPoint = mixedSaved.points().at(boundary).toPointF();
    QVERIFY(mixedSaved.addAfter(boundary, boundaryPoint + QPointF(.00001, 0)));
    QTRY_VERIFY_WITH_TIMEOUT(!mixedSaved.calculating(), 30000);
    QCOMPARE(mixedSaved.paths().last(), matchedTail);
    QVERIFY(mixedSaved.undo());
    QCOMPARE(mixedSaved.paths(), mixedAppliedPaths);
    QVERIFY(mixedSaved.redo());
    QCOMPARE(mixedSaved.paths().last(), matchedTail);
    QVERIFY(mixedSaved.undo());
    QCOMPARE(mixedSaved.paths(), mixedAppliedPaths);
    auto mixedExport = mixedSaved.toGpx();
    QVERIFY(mixedExport);
    QCOMPARE(mixedExport->tracks.first()->segments.first()->routeSegments.size(), embeddedParts);
    QCOMPARE(mixedExport->tracks.first()->segments.first()->routeTypes.size(), embeddedTypes);
    QCOMPARE(mixedExport->routes.first()->points.first()->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("bicycle"));
    QCOMPARE(mixedExport->routes.last()->points.first()->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("car"));
    // Starting another segment must preserve the recently matched route and
    // its export metadata, even without the original offline map.
    const auto matchedPath = mixedAppliedPaths.last();
    const auto matchedParts = mixedExport->tracks.first()->segments.last()->routeSegments.size();
    QVERIFY(matchedParts > 0);
    mixedSaved.setRoutingMaps({});
    QVERIFY(mixedSaved.editPoint(mixedSaved.points().size() - 1, MeasureRoute::NewSegment));
    QCOMPARE(mixedSaved.paths().last(), matchedPath);
    QVERIFY(mixedSaved.append({0.005, 0.005}));
    QCOMPARE(mixedSaved.paths().at(1), matchedPath);
    const auto editedMixed = mixedSaved.toGpx();
    QVERIFY2(editedMixed, qPrintable(mixedSaved.routingError()));
    QCOMPARE(editedMixed->tracks.first()->segments.size(), 3);
    QCOMPARE(editedMixed->tracks.first()->segments.at(1)->routeSegments.size(), matchedParts);
    QVERIFY(mixedSaved.undo());
    QCOMPARE(mixedSaved.paths(), mixedAppliedPaths);
    QVERIFY(mixedSaved.redo());
    QCOMPARE(mixedSaved.paths().at(1), matchedPath);
    QVERIFY(mixedSaved.undo());
    QVERIFY(mixedSaved.undo());
    QVERIFY(mixedSaved.undo());
    QCOMPARE(mixedSaved.paths().first(), embeddedPath);
    QVERIFY(mixedSaved.redo());
    QCOMPARE(mixedSaved.paths(), mixedAppliedPaths);
    const QTemporaryDir mixedDirectory;
    QVERIFY(mixedDirectory.isValid());
    Tracks mixedTracks(mixedDirectory.path());
    QVERIFY2(mixedTracks.saveRoute(*mixedExport, QStringLiteral("Mixed partial"), true), qPrintable(mixedTracks.error()));
    const auto mixedReloaded = mixedTracks.document(0);
    QVERIFY(mixedReloaded);
    MeasureRoute reopenedMixed;
    QVERIFY(reopenedMixed.load(*mixedReloaded));
    QVERIFY2(reopenedMixed.routingError().isEmpty(), qPrintable(reopenedMixed.routingError()));
    QCOMPARE(reopenedMixed.paths().first(), embeddedPath);
    // Reordering an embedded segment must not keep geometry for the old
    // control-point order. Undo restores that exact embedded route without maps.
    const auto embeddedControlsBefore = reopenedMixed.points();
    QVERIFY(embeddedControlsBefore.size() >= 3);
    QVERIFY(reopenedMixed.reorderPoint(0, 1));
    QCOMPARE(reopenedMixed.points().at(0), embeddedControlsBefore.at(1));
    QCOMPARE(reopenedMixed.points().at(1), embeddedControlsBefore.at(0));
    QVERIFY(reopenedMixed.paths().first() != embeddedPath);
    QVERIFY(reopenedMixed.undo());
    QCOMPARE(reopenedMixed.points(), embeddedControlsBefore);
    QCOMPARE(reopenedMixed.paths().first(), embeddedPath);
    const auto mixedRoundTrip = reopenedMixed.toGpx();
    QVERIFY(mixedRoundTrip);
    QCOMPARE(mixedRoundTrip->tracks.first()->segments.first()->routeSegments.size(), embeddedParts);
    QCOMPARE(mixedRoundTrip->tracks.first()->segments.first()->routeTypes.size(), embeddedTypes);
    QCOMPARE(mixedRoundTrip->routes.first()->points.first()->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("bicycle"));
    // Inserting just before the gap invalidates the first embedded route.
    // Without maps we must not export its old geometry, even after redo.
    const auto tailBeforeInsert = reopenedMixed.paths().last();
    const auto insertPoint = embeddedControlsBefore.at(boundary).toPointF() + QPointF(.00001, 0);
    QVERIFY(reopenedMixed.addAfter(boundary, insertPoint));
    QCOMPARE(reopenedMixed.points().at(boundary + 1).toPointF(), insertPoint);
    QCOMPARE(reopenedMixed.paths().last(), tailBeforeInsert);
    QVERIFY(!reopenedMixed.routingError().isEmpty());
    QVERIFY(!reopenedMixed.toGpx());
    QVERIFY(reopenedMixed.undo());
    QCOMPARE(reopenedMixed.points(), embeddedControlsBefore);
    QCOMPARE(reopenedMixed.paths().first(), embeddedPath);
    QVERIFY(reopenedMixed.routingError().isEmpty());
    QVERIFY(reopenedMixed.toGpx());
    QVERIFY(reopenedMixed.redo());
    QVERIFY(!reopenedMixed.routingError().isEmpty());
    QVERIFY(!reopenedMixed.toGpx());

    MeasureRoute reopenedApproximation;
    QVERIFY(reopenedApproximation.load(*savedApproximation));
    QCOMPARE(reopenedApproximation.points().size(), 3);
    QVERIFY(!reopenedApproximation.calculating());
    QVERIFY2(reopenedApproximation.routingError().isEmpty(), qPrintable(reopenedApproximation.routingError()));
    const auto reopenedPaths = reopenedApproximation.paths();
    const auto approximatedPaths = measurement->paths();
    QCOMPARE(reopenedPaths.size(), approximatedPaths.size());
    // The native GPX writer serializes coordinates to seven decimal places.
    constexpr double coordinateTolerance = 5.00001e-8;
    for (qsizetype pathIndex = 0; pathIndex < approximatedPaths.size(); ++pathIndex) {
        const auto reopenedPath = reopenedPaths.at(pathIndex).toList();
        const auto originalPath = approximatedPaths.at(pathIndex).toList();
        QCOMPARE(reopenedPath.size(), originalPath.size());
        for (qsizetype pointIndex = 0; pointIndex < originalPath.size(); ++pointIndex) {
            const auto reopenedPoint = reopenedPath.at(pointIndex).toPointF();
            const auto originalPoint = originalPath.at(pointIndex).toPointF();
            QVERIFY(qAbs(reopenedPoint.x() - originalPoint.x()) <= coordinateTolerance);
            QVERIFY(qAbs(reopenedPoint.y() - originalPoint.y()) <= coordinateTolerance);
        }
    }
    const auto roundTrip = reopenedApproximation.toGpx();
    QVERIFY(roundTrip);
    QVERIFY(!roundTrip->tracks.first()->segments.first()->routeSegments.isEmpty());
    QCOMPARE(roundTrip->routes.first()->points.size(), 3);
    // A plain segment before an embedded route must not shift its controls.
    // GPX files in the wild may omit the empty route for the plain segment.
    auto mixedDocument = std::const_pointer_cast<OsmAnd::GpxDocument>(savedApproximation);
    auto plain = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    auto plainPoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    plainPoint->position = {56.9, 24.1};
    plain->points.append(plainPoint);
    mixedDocument->tracks.first()->segments.prepend(plain);
    MeasureRoute compactMixed;
    QVERIFY(compactMixed.load(*mixedDocument));
    QCOMPARE(compactMixed.points().size(), 4);
    QCOMPARE(compactMixed.paths().at(1), reopenedPaths.first());
    MeasureRoute selectedMixed;
    QVERIFY(selectedMixed.load(*mixedDocument, 1));
    QCOMPARE(selectedMixed.paths().first(), reopenedPaths.first());
    mixedDocument->routes.prepend(std::make_shared<OsmAnd::GpxDocument::Route>());
    MeasureRoute alignedMixed;
    QVERIFY(alignedMixed.load(*mixedDocument));
    QCOMPARE(alignedMixed.points().size(), 4);
    QCOMPARE(alignedMixed.paths().at(1), reopenedPaths.first());
    mixedDocument->routes.removeFirst();
    mixedDocument->tracks.first()->segments.removeFirst();
    const QTemporaryDir secondDirectory;
    QVERIFY(secondDirectory.isValid());
    Tracks secondTracks(secondDirectory.path());
    QVERIFY(secondTracks.saveRoute(*roundTrip, QStringLiteral("Second copy"), true));
    const auto secondDocument = secondTracks.document(0);
    QVERIFY(secondDocument);
    MeasureRoute twiceReopened;
    QVERIFY(twiceReopened.load(*secondDocument));
    QVERIFY(twiceReopened.routingError().isEmpty());
    QCOMPARE(twiceReopened.paths(), reopenedApproximation.paths());
    const auto secondSegment = secondDocument->tracks.first()->segments.first();
    QCOMPARE(secondSegment->routeSegments.size(), savedApproximation->tracks.first()->segments.first()->routeSegments.size());
    QCOMPARE(secondSegment->routeTypes.size(), savedApproximation->tracks.first()->segments.first()->routeTypes.size());
    // Editing another segment must not discard this segment's embedded route.
    auto multi = std::const_pointer_cast<OsmAnd::GpxDocument>(savedApproximation);
    auto extra = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    auto extraPoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    extraPoint->position = {56.9, 24.1};
    extra->points.append(extraPoint);
    multi->tracks.first()->segments.append(extra);
    MeasureRoute mixedSegments;
    QVERIFY(mixedSegments.load(*multi));
    const auto routedPath = mixedSegments.paths().first();
    QVERIFY(mixedSegments.movePoint(3, {24.11, 56.9}));
    QVERIFY(mixedSegments.routingError().isEmpty());
    QCOMPARE(mixedSegments.paths().first(), routedPath);
    QVERIFY(mixedSegments.toGpx());
    QVERIFY(mixedSegments.undo());
    QVERIFY(mixedSegments.redo());
    QCOMPARE(mixedSegments.paths().first(), routedPath);
    multi->tracks.first()->segments.removeLast();
    for (qsizetype i = 0; i < secondSegment->routeSegments.size(); ++i) {
        const auto a = savedApproximation->tracks.first()->segments.first()->routeSegments.at(i);
        const auto b = secondSegment->routeSegments.at(i);
        QCOMPARE(b->startTrackPointIndex, a->startTrackPointIndex);
        QCOMPARE(b->length, a->length);
        QCOMPARE(b->turnType, a->turnType);
        QCOMPARE(b->types, a->types);
    }
    reopenedApproximation.setRoutingMaps({fixture});
    QVERIFY(reopenedApproximation.movePoint(1, {24.1641, 56.9251}));
    QTRY_VERIFY_WITH_TIMEOUT(!reopenedApproximation.calculating(), 30000);
    QVERIFY2(reopenedApproximation.routingError().isEmpty(), qPrintable(reopenedApproximation.routingError()));
    QVERIFY(reopenedApproximation.paths() != reopenedPaths);
    QVERIFY(reopenedApproximation.undo());
    QVERIFY(reopenedApproximation.routingError().isEmpty());
    QCOMPARE(reopenedApproximation.paths(), reopenedPaths);
    // Recalculation with no maps must not replace the usable embedded route.
    MeasureRoute noMaps;
    QVERIFY(noMaps.load(*savedApproximation));
    const auto savedPaths = noMaps.paths();
    const auto savedPoints = noMaps.points();
    QVERIFY(!noMaps.recalculateAll());
    QVERIFY(!noMaps.recalculationError().isEmpty());
    QVERIFY(noMaps.routingError().isEmpty());
    QVERIFY(noMaps.toGpx());
    QCOMPARE(noMaps.paths(), savedPaths);
    QCOMPARE(noMaps.points(), savedPoints);
    // Cancellation must also leave the embedded route visible.
    noMaps.setRoutingMaps({fixture});
    QVERIFY(noMaps.recalculateAll());
    noMaps.cancelRouting();
    QTRY_VERIFY_WITH_TIMEOUT(!noMaps.calculating(), 30000);
    QVERIFY(!noMaps.recalculationError().isEmpty());
    QVERIFY(noMaps.toGpx());
    QCOMPARE(noMaps.paths(), savedPaths);
    QCOMPARE(noMaps.points(), savedPoints);
    QVERIFY(noMaps.recalculateAll());
    QVERIFY(noMaps.recalculationError().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(!noMaps.calculating(), 30000);
    QVERIFY2(noMaps.routingError().isEmpty(), qPrintable(noMaps.routingError()));
    QVERIFY2(noMaps.recalculationError().isEmpty(), qPrintable(noMaps.recalculationError()));
    QCOMPARE(noMaps.points(), savedPoints);
    QVERIFY(noMaps.toGpx());
    QVERIFY(noMaps.undo());
    QCOMPARE(noMaps.paths(), savedPaths);
    QCOMPARE(noMaps.points(), savedPoints);
    MeasureRoute invalidated;
    QVERIFY(invalidated.load(*savedApproximation));
    invalidated.setRoutingMaps({fixture});
    const auto beforeMapChange = invalidated.paths();
    QVERIFY(invalidated.recalculateAll());
    invalidated.setRoutingMaps({});
    QTRY_VERIFY_WITH_TIMEOUT(!invalidated.calculating(), 30000);
    QCOMPARE(invalidated.paths(), beforeMapChange);
    QVERIFY(invalidated.recalculationError().isEmpty());
    QVERIFY(invalidated.toGpx());
    invalidated.setRoutingMaps({fixture});
    QVERIFY(invalidated.recalculateAll());
    QVERIFY(invalidated.movePoint(1, {24.1641, 56.9251}));
    const auto afterEdit = invalidated.points();
    QTRY_VERIFY_WITH_TIMEOUT(!invalidated.calculating(), 30000);
    QCOMPARE(invalidated.points(), afterEdit);
    QVERIFY(invalidated.recalculationError().isEmpty());

    // A saved loop with coincident controls must not be discarded when another
    // segment has routable legs. Reject the operation before changing either.
    const QTemporaryDir loopDirectory;
    QVERIFY(loopDirectory.isValid());
    Tracks loopTracks(loopDirectory.path());
    QVERIFY(loopTracks.saveRoute(*approximated, QStringLiteral("Loop"), true));
    const auto loopDocument = std::const_pointer_cast<OsmAnd::GpxDocument>(loopTracks.document(0));
    QVERIFY(loopDocument);
    auto loopControls = loopDocument->routes.first();
    loopControls->points[1]->position = loopControls->points.first()->position;
    QVERIFY(loopDocument->tracks.first()->segments.first()->points.size() > 2);
    QVERIFY(loopDocument->tracks.first()->segments.first()->points[1]->position
            != loopDocument->tracks.first()->segments.first()->points.first()->position);
    loopDocument->tracks.first()->segments.append(approximated->tracks.first()->segments.first());
    loopDocument->routes.append(approximated->routes.first());
    MeasureRoute loop;
    loop.setRoutingMaps({fixture});
    QVERIFY(loop.load(*loopDocument));
    QTRY_VERIFY_WITH_TIMEOUT(!loop.calculating(), 30000);
    QVERIFY2(loop.routingError().isEmpty(), qPrintable(loop.routingError()));
    const auto loopPaths = loop.paths();
    const auto loopPoints = loop.points();
    QCOMPARE(loopPaths.size(), 2);
    QVERIFY(loopPaths.first().toList().size() > 2);
    const auto loopExport = loop.toGpx();
    QVERIFY(loopExport);
    QCOMPARE(loopExport->tracks.first()->segments.first()->points.size(),
             loopDocument->tracks.first()->segments.first()->points.size());
    QCOMPARE(loopExport->tracks.first()->segments.first()->routeSegments.size(),
             loopDocument->tracks.first()->segments.first()->routeSegments.size());
    QVERIFY(!loopExport->tracks.first()->segments.first()->routeSegments.isEmpty());
    QVERIFY(!loop.recalculateAll());
    QVERIFY(!loop.recalculationError().isEmpty());
    QCOMPARE(loop.paths(), loopPaths);
    QCOMPARE(loop.points(), loopPoints);
    const auto loopAfter = loop.toGpx();
    QVERIFY(loopAfter);
    QCOMPARE(loopAfter->tracks.first()->segments.first()->routeSegments.size(),
             loopExport->tracks.first()->segments.first()->routeSegments.size());

    // Broken segment lengths must not be trusted as an embedded route either.
    auto mutableDocument = std::const_pointer_cast<OsmAnd::GpxDocument>(secondDocument);
    auto damagedSegment = mutableDocument->tracks.first()->segments.first().shared_ptr();
    const auto originalLength = damagedSegment->routeSegments.first()->length;
    damagedSegment->routeSegments.first()->length = QStringLiteral("999999");
    MeasureRoute damagedBundle;
    QVERIFY(damagedBundle.load(*mutableDocument));
    QVERIFY(!damagedBundle.routingError().isEmpty());
    QVERIFY(!damagedBundle.toGpx());
    QVERIFY(!damagedBundle.recalculateAll());
    QVERIFY(!damagedBundle.routingError().isEmpty());
    QVERIFY(!damagedBundle.toGpx());
    damagedBundle.setRoutingMaps({fixture});
    QTRY_VERIFY_WITH_TIMEOUT(!damagedBundle.calculating(), 30000);
    QVERIFY2(damagedBundle.routingError().isEmpty(), qPrintable(damagedBundle.routingError()));
    QVERIFY(damagedBundle.toGpx());
    damagedSegment->routeSegments.first()->length = originalLength;

    // Broken control indices fall back to routing the control points.
    auto damagedControl = mutableDocument->routes.first()->points[1].shared_ptr();
    auto badIndex = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
    badIndex->name = QStringLiteral("trkpt_idx");
    badIndex->value = QStringLiteral("999999");
    damagedControl->removeExtension(QStringLiteral("trkpt_idx"));
    damagedControl->addExtension(badIndex);
    MeasureRoute damaged;
    QVERIFY(damaged.load(*mutableDocument));
    QVERIFY(!damaged.routingError().isEmpty()); // Falls back to routing without a map.
    damaged.setRoutingMaps({fixture});
    QTRY_VERIFY_WITH_TIMEOUT(!damaged.calculating(), 30000);
    QVERIFY2(damaged.routingError().isEmpty(), qPrintable(damaged.routingError()));
    QVERIFY(damaged.toGpx());

    damagedSegment->routeSegments.clear();
    MeasureRoute missingMetadata;
    QVERIFY(missingMetadata.load(*mutableDocument));
    QVERIFY(missingMetadata.routingError().isEmpty());
    QCOMPARE(missingMetadata.points().size(), damagedSegment->points.size());
    const auto followed = RouteProvider::followTrack({approximated}, {fixture}, QStringLiteral("car"), {});
    QVERIFY2(followed.error.isEmpty(), qPrintable(followed.error));
    QVERIFY(measurement->undo());
    QCOMPARE(measurement->paths(), originalPaths);
    // Cancellation never changes the control points and retry starts a fresh calculation.
    QVERIFY(measurement->setRoutingProfile(QStringLiteral("car"), MeasureRoute::EntireRoute));
    QVERIFY(measurement->calculating());
    measurement->cancelRouting();
    QVERIFY(!measurement->calculating());
    QVERIFY(!measurement->routingError().isEmpty());
    QCOMPARE(measurement->points(), originalPoints);
    QVERIFY(!measurement->toGpx());
    measurement->retryRouting();
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 30000);
    QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
    QVERIFY(measurement->undo());
    QCOMPARE(measurement->paths(), originalPaths);
    tap(item("measurementRouting"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("measurementRoutingDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("measurementRouteProfile") && item("measurementRouteScope") && item("applyMeasurementRouting"));
    QVERIFY(item("measurementRouteProfile")->setProperty("currentIndex", 1));
    QVERIFY(item("measurementRouteScope")->setProperty("currentIndex", 2));
    waitForLayers(window);
    tap(item("applyMeasurementRouting"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 8000);
    QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
    QCOMPARE(measurement->points().size(), 3);
    QVERIFY(measurement->paths().constFirst().toList().size() > 5);
    const auto beforeRecalculate = measurement->points();
    tap(item("measurementRouting"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("recalculateMeasurementRoute") && item("recalculateMeasurementRoute")->isVisible());
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-measurement-recalculate-action.png"));
    tap(item("recalculateMeasurementRoute"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 30000);
    QVERIFY2(measurement->recalculationError().isEmpty(), qPrintable(measurement->recalculationError()));
    QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
    QCOMPARE(measurement->points(), beforeRecalculate);
    QTRY_VERIFY(showsTrack(window->grabWindow(), qRgb(220, 101, 50)));
    saveScreenshot(window, QStringLiteral("phone-snapped-measurement.png"));

    QVERIFY2(map->saveMeasurement(measurement, QStringLiteral("Mixed route")).isEmpty(),
             qPrintable(tracks.error()));
    const auto document = tracks.document(0);
    QVERIFY(document);
    QCOMPARE(document->creator, QStringLiteral("OsmAndRouterV2"));
    QCOMPARE(document->tracks.constFirst()->segments.size(), 1);
    const auto segment = document->tracks.constFirst()->segments.constFirst();
    QVERIFY(segment->points.size() > 5 && !segment->routeTypes.isEmpty());
    QCOMPARE(document->routes.size(), 1);
    const auto controls = document->routes.constFirst()->points;
    QCOMPARE(controls.size(), 3);
    QCOMPARE(controls.at(0)->getValues().value(QStringLiteral("profile")).toString(), QStringLiteral("car"));
    QVERIFY(!controls.at(1)->getValues().contains(QStringLiteral("profile")));
    QCOMPARE(controls.at(2)->getValues().value(QStringLiteral("trkpt_idx")).toInt(), segment->points.size() - 1);
    for (const auto &part : segment->routeSegments) {
        QVERIFY(part->startTrackPointIndex.toInt() >= 0);
        QVERIFY(part->startTrackPointIndex.toInt() + part->length.toInt() <= segment->points.size());
    }
    const auto live = RouteProvider::followTrack({measurement->toGpx()}, {fixture}, QStringLiteral("car"), {});
    const auto reopened = RouteProvider::followTrack({document}, {fixture}, QStringLiteral("car"), {});
    QVERIFY(live.error.isEmpty() && reopened.error.isEmpty());
    QVERIFY(!reopened.steps.isEmpty());
    QCOMPARE(live.steps.size(), reopened.steps.size());
    for (qsizetype i = 0; i < live.steps.size(); ++i) {
        QCOMPARE(live.steps.at(i).turn, reopened.steps.at(i).turn);
        QCOMPARE(live.steps.at(i).pointIndex, reopened.steps.at(i).pointIndex);
    }

    // Clear and restore an embedded routed segment through the editor controls.
    QVERIFY(measurement->load(*mixedReloaded));
    const auto beforeClearPoints = measurement->points();
    const auto beforeClearPaths = measurement->paths();
    QTRY_VERIFY(mixedItem("measurementEditPoints") && mixedItem("measurementEditPoints")->isEnabled());
    mixedTap(mixedItem("measurementEditPoints"));
    auto *clearOptions = window->findChild<QObject *>(QStringLiteral("measurementOptions"));
    QVERIFY(clearOptions);
    QTRY_VERIFY(clearOptions->property("opened").toBool());
    QTRY_VERIFY(mixedItem("clearMeasurement") && mixedItem("clearMeasurement")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-measurement-clear-options.png"));
    mixedTap(mixedItem("clearMeasurement"));
    QTRY_VERIFY(!clearOptions->property("opened").toBool());
    QTRY_VERIFY(measurement->points().isEmpty());
    QTRY_VERIFY(mixedItem("undoMeasureRoute") && mixedItem("undoMeasureRoute")->isEnabled());
    mixedTap(mixedItem("undoMeasureRoute"));
    QTRY_COMPARE(measurement->points(), beforeClearPoints);
    QCOMPARE(measurement->paths(), beforeClearPaths);
    const auto clearRestored = measurement->toGpx();
    QVERIFY(clearRestored);
    QCOMPARE(clearRestored->tracks.first()->segments.first()->routeSegments.size(), embeddedParts);
    QCOMPARE(clearRestored->tracks.first()->segments.first()->routeTypes.size(), embeddedTypes);
    QCOMPARE(clearRestored->routes.first()->points.first()->getValues().value(QStringLiteral("profile")).toString(),
             QStringLiteral("bicycle"));
    QTRY_VERIFY(mixedItem("redoMeasureRoute") && mixedItem("redoMeasureRoute")->isEnabled());
    mixedTap(mixedItem("redoMeasureRoute"));
    QTRY_VERIFY(measurement->points().isEmpty());

    QVERIFY(map->loadMeasurement(0, -1, -1, measurement));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 8000);
    QCOMPARE(measurement->points().size(), 3);
    QVERIFY(!measurement->canUndo());
    QVERIFY(measurement->movePoint(1, {24.15, 56.96}));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 8000);
    QVERIFY(!measurement->routingError().isEmpty());
    QVERIFY(!item("saveMeasurement")->isEnabled());
    QVERIFY(!map->navigateMeasurement(measurement));
    QVERIFY(measurement->undo());
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->calculating(), 8000);
    QVERIFY2(measurement->routingError().isEmpty(), qPrintable(measurement->routingError()));
    QVERIFY(map->navigateMeasurement(measurement));
    QVERIFY(map->routePlanner()->followingTrack());
    QTRY_COMPARE(map->routePlanner()->state(), RoutePlanner::Ready);
}

void MapViewTest::exitsMeasuredRouteWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *measurement = window->findChild<MeasureRoute *>();
    QVERIFY(map && measurement);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 17);
    QTRY_VERIFY(map->mapAvailable());
    auto *action = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("measureRoutePanel") && item("measureRoutePanel")->isVisible());
    window->grabWindow();
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(measurement->points().size(), 1);
    tap(map->mapToScene({240, 295}).toPoint());
    QTRY_COMPARE(measurement->points().size(), 2);
    const auto draft = measurement->points();
    tap(sceneCenter(item("closeMeasureRoute")));
    auto *discard = window->findChild<QObject *>(QStringLiteral("discardMeasurementDialog"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("saveMeasurementDialog"));
    QVERIFY(discard && dialog);
    QTRY_VERIFY(discard->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-exit-draft-dark-sheet.png"));
    QVERIFY(item("cancelExitMeasurement"));
    tap(sceneCenter(item("cancelExitMeasurement")));
    QTRY_VERIFY(!discard->property("opened").toBool());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QCOMPARE(measurement->points(), draft);
    QVERIFY(measurement->modified() && item("measureRoutePanel")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-exit-draft-dark-cancel.png"));
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(discard->property("opened").toBool());
    QVERIFY(item("saveBeforeExitingMeasurement") && item("saveBeforeExitingMeasurement")->isEnabled());
    tap(sceneCenter(item("saveBeforeExitingMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-exit-draft-dark-save.png"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(measurement->points(), draft);
    QVERIFY(measurement->modified() && item("measureRoutePanel")->isVisible());
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(discard->property("opened").toBool());
    tap(sceneCenter(item("saveBeforeExitingMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(item("measurementTrackName")->setProperty("text", QStringLiteral("Exit draft")));
    tap(sceneCenter(item("confirmSaveMeasurement")));
    QTRY_COMPARE(tracks.rowCount(), 1);
    QTRY_VERIFY(!item("measureRoutePanel")->isVisible());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    saveScreenshot(window, QStringLiteral("phone-exit-draft-dark-saved.png"));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(item("measureRoutePanel")->isVisible());
    QVERIFY(measurement->append({24.1, 56.9}));
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(discard->property("opened").toBool());
    tap(sceneCenter(item("exitMeasurement")));
    QTRY_VERIFY(!item("measureRoutePanel")->isVisible());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QCOMPARE(tracks.rowCount(), 1);
    saveScreenshot(window, QStringLiteral("phone-exit-draft-dark-discard.png"));
}

void MapViewTest::savesMeasuredRouteWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *measurement = window->findChild<MeasureRoute *>();
    QVERIFY(map && measurement);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, {24.159547, 56.92607}, 17);
    QTRY_VERIFY(map->mapAvailable());
    auto *action = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("measureRoutePanel") && item("measureRoutePanel")->isVisible());
    window->grabWindow();
    QSignalSpy picked(map, &MapView::measurementPointPicked);
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(measurement->points().size(), 1);
    QTRY_COMPARE(picked.size(), 1);
    const auto pickedLocation = picked.first().first().toPointF();
    QCOMPARE(measurement->points().first().toPointF(), pickedLocation);
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(picked.size(), 2);
    QCOMPARE(picked.last().first().toPointF(), pickedLocation);
    QCOMPARE(measurement->points().size(), 1);

    // Imported metadata participates in Android waypoint equality. A named
    // point at the same coordinate is not equal to a fresh map point.
    OsmAnd::GpxDocument imported;
    auto importedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto importedSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    auto importedPoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    importedPoint->position = {pickedLocation.y(), pickedLocation.x()};
    importedPoint->name = QStringLiteral("Named");
    importedSegment->points.append(importedPoint);
    importedTrack->segments.append(importedSegment);
    imported.tracks.append(importedTrack);
    importedPoint->name = QString();
    QVERIFY(measurement->load(imported));
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(picked.size(), 3);
    QCOMPARE(picked.last().first().toPointF(), pickedLocation);
    QCOMPARE(measurement->points().size(), 1);
    importedPoint->name = QStringLiteral("Named");
    QVERIFY(measurement->load(imported));
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(picked.size(), 4);
    QCOMPARE(picked.last().first().toPointF(), pickedLocation);
    QTRY_COMPARE(measurement->points().size(), 2);
    auto *panel = item("measureRoutePanel");
    QVERIFY(panel);
    measurement->setSelectedIndex(1);
    QVERIFY(panel->setProperty("inputMode", QStringLiteral("after")));
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(picked.size(), 5);
    QCOMPARE(picked.last().first().toPointF(), pickedLocation);
    QCOMPARE(measurement->points().size(), 2);
    // Before the first point, Android's before-list is empty, so an
    // identical map point is allowed even though the next point is named.
    measurement->setSelectedIndex(0);
    QVERIFY(panel->setProperty("inputMode", QStringLiteral("before")));
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(picked.size(), 6);
    QCOMPARE(picked.last().first().toPointF(), pickedLocation);
    QTRY_COMPARE(measurement->points().size(), 3);
    saveScreenshot(window, QStringLiteral("phone-measure-map-duplicate.png"));
    QTRY_VERIFY(item("finishMeasurementInsertion") && item("finishMeasurementInsertion")->isVisible());
    tap(sceneCenter(item("finishMeasurementInsertion")));
    QTRY_VERIFY(!item("finishMeasurementInsertion")->isVisible());
    QVERIFY(measurement->clear());
    tap(map->mapToScene({135, 250}).toPoint());
    QTRY_COMPARE(measurement->points().size(), 1);
    tap(map->mapToScene({240, 295}).toPoint());
    QTRY_COMPARE(measurement->points().size(), 2);
    QVERIFY(measurement->distanceMeters() > 0);
    QVERIFY(item("undoMeasureRoute") && item("redoMeasureRoute"));
    tap(sceneCenter(item("undoMeasureRoute")));
    QTRY_COMPARE(measurement->points().size(), 1);
    tap(sceneCenter(item("redoMeasureRoute")));
    QTRY_COMPARE(measurement->points().size(), 2);
    QVERIFY(measurement->clear());
    QVERIFY(measurement->modified());
    tap(sceneCenter(item("closeMeasureRoute")));
    auto *discard = window->findChild<QObject *>(QStringLiteral("discardMeasurementDialog"));
    QVERIFY(discard);
    QTRY_VERIFY(discard->property("opened").toBool());
    QVERIFY(item("saveBeforeExitingMeasurement") && !item("saveBeforeExitingMeasurement")->isEnabled());
    QVERIFY(item("cancelExitMeasurement"));
    tap(sceneCenter(item("cancelExitMeasurement")));
    QTRY_VERIFY(!discard->property("opened").toBool());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QVERIFY(measurement->undo());
    QCOMPARE(measurement->points().size(), 2);
    QTRY_VERIFY(showsTrack(window->grabWindow(), qRgb(220, 101, 50)));
    saveScreenshot(window, QStringLiteral("phone-measure-route.png"));
    QVERIFY(item("saveMeasurement"));
    QVERIFY(item("approximateMeasurement"));
    tap(sceneCenter(item("approximateMeasurement")));
    const auto originalDraft = measurement->paths();
    auto *approximationDialog = window->findChild<QObject *>(QStringLiteral("measurementApproximationDialog"));
    QVERIFY(approximationDialog);
    QTRY_VERIFY(approximationDialog->property("opened").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 8000);
    QVERIFY(!measurement->approximationError().isEmpty());
    QVERIFY(!measurement->approximationPreview());
    QCOMPARE(measurement->paths(), originalDraft);
    tap(sceneCenter(item("cancelApproximation")));
    QTRY_VERIFY(!approximationDialog->property("opened").toBool());
    QTRY_VERIFY(!approximationDialog->property("visible").toBool());
    QCOMPARE(measurement->points().size(), 2);
    const auto baseSuggestion = tracks.suggestedRouteName();
    QVERIFY(!baseSuggestion.isEmpty());
    QFile nameCollision(QDir(directory.path()).filePath(baseSuggestion + QStringLiteral(".gpx")));
    QVERIFY(nameCollision.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    nameCollision.close();
    const auto uniqueSuggestion = tracks.suggestedRouteName();
    QVERIFY(uniqueSuggestion != baseSuggestion);
    tap(sceneCenter(item("saveMeasurement")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("saveMeasurementDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->grabWindow();
    QVERIFY(item("measurementTrackName") && item("confirmSaveMeasurement"));
    QCOMPARE(item("measurementTrackName")->property("text").toString(), uniqueSuggestion);
    saveScreenshot(window, QStringLiteral("phone-measure-new-save-name.png"));
    QVERIFY(nameCollision.remove());
    QVERIFY(item("measurementTrackName")->setProperty("text", QStringLiteral("Measured walk")));
    const auto points = measurement->points();
    tap(sceneCenter(item("confirmSaveMeasurement")));
    QTRY_COMPARE(tracks.rowCount(), 1);
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(item("measureRoutePanel")->isVisible());
    QVERIFY(!measurement->modified());
    QCOMPARE(tracks.name(0), QStringLiteral("Measured walk"));
    QFile originalFile(QDir(directory.path()).filePath(QStringLiteral("Measured walk.gpx")));
    QVERIFY(originalFile.open(QIODevice::ReadOnly));
    const auto originalBytes = originalFile.readAll();
    QVERIFY(!originalBytes.isEmpty());
    originalFile.close();
    const auto document = tracks.document(0);
    QVERIFY(document && document->tracks.size() == 1);
    const auto track = document->tracks.first();
    QCOMPARE(track->segments.size(), 1);
    const auto saved = track->segments.first()->points;
    QCOMPARE(saved.size(), points.size());
    for (qsizetype i = 0; i < saved.size(); ++i) {
        const auto position = saved.at(i)->position;
        const QPointF point(position.longitude, position.latitude);
        QVERIFY(QLineF(point, points.at(i).toPointF()).length() < 1e-7);
    }

    // Saving a copy keeps the editor open; a collision preserves the draft.
    QVERIFY(measurement->movePoint(0, {24.16, 56.93}));
    QVERIFY(measurement->modified());
    QVERIFY(measurement->undo());
    QVERIFY(!measurement->modified());
    QVERIFY(measurement->redo());
    QVERIFY(measurement->modified());
    tap(sceneCenter(item("saveMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(item("measurementTrackName")->setProperty("text", QStringLiteral("Measured walk")));
    tap(sceneCenter(item("confirmSaveMeasurement")));
    QTRY_VERIFY(item("measurementSaveError") && item("measurementSaveError")->isVisible());
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(measurement->modified());
    QVERIFY(originalFile.open(QIODevice::ReadOnly));
    QCOMPARE(originalFile.readAll(), originalBytes);
    originalFile.close();
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(discard->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-exit-measurement.png"));
    QVERIFY(item("saveBeforeExitingMeasurement") && item("saveBeforeExitingMeasurement")->isEnabled());
    tap(sceneCenter(item("saveBeforeExitingMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QVERIFY(measurement->modified() && panel->isVisible());
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(discard->property("opened").toBool());
    tap(sceneCenter(item("saveBeforeExitingMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(item("measurementTrackName")->setProperty("text", QStringLiteral("Measured walk")));
    tap(sceneCenter(item("confirmSaveMeasurement")));
    QTRY_VERIFY(item("measurementSaveError") && item("measurementSaveError")->isVisible());
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(measurement->modified() && panel->isVisible());
    QVERIFY(item("measurementTrackName")->setProperty("text", QStringLiteral("Measured retry")));
    tap(sceneCenter(item("confirmSaveMeasurement")));
    QTRY_COMPARE(tracks.rowCount(), 2);
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(!measurement->modified());
    QTRY_VERIFY(!panel->isVisible());
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(panel->isVisible());
    QVERIFY(measurement->append({24.1, 56.9}));
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(discard->property("opened").toBool());
    tap(sceneCenter(item("exitMeasurement")));
    QTRY_VERIFY(!panel->isVisible());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QCOMPARE(tracks.rowCount(), 2);

    auto *tracksAction = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(tracksAction && QMetaObject::invokeMethod(tracksAction, "trigger"));
    QTRY_VERIFY(item("trackEntry"));
    waitForLayers(window);
    tap(item("trackEntry")->mapToScene({40, item("trackEntry")->height() / 2}).toPoint());
    QTRY_VERIFY(item("trackOverviewPage"));
    const int importedRow = item("trackOverviewPage")->property("trackRow").toInt();
    const auto importedFileName = tracks.fileName(importedRow);
    QVERIFY(!importedFileName.isEmpty());
    const auto importedName = QFileInfo(importedFileName).completeBaseName();
    QFile importedFile(QDir(directory.path()).filePath(importedFileName));
    QVERIFY(importedFile.open(QIODevice::ReadOnly));
    const auto importedBytes = importedFile.readAll();
    QVERIFY(!importedBytes.isEmpty());
    importedFile.close();
    auto *edit = window->findChild<QObject *>(QStringLiteral("editTrackGeometryAction"));
    QVERIFY(edit && edit->property("enabled").toBool() && QMetaObject::invokeMethod(edit, "trigger"));
    QTRY_VERIFY(item("measureRoutePanel")->isVisible());
    QCOMPARE(measurement->points().size(), 2);
    QCOMPARE(measurement->paths().size(), 1);
    QVERIFY(!measurement->canUndo());
    QCOMPARE(measurement->sourceName(), importedName);
    QVERIFY(!measurement->modified());
    waitForLayers(window);
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(!item("measureRoutePanel")->isVisible());
    QVERIFY(!discard->property("opened").toBool());

    // Reopen the loaded track, edit it and undo back to the loaded state.
    QVERIFY(QMetaObject::invokeMethod(tracksAction, "trigger"));
    QTRY_VERIFY(item("trackEntry"));
    waitForLayers(window);
    tap(item("trackEntry")->mapToScene({40, item("trackEntry")->height() / 2}).toPoint());
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    edit = window->findChild<QObject *>(QStringLiteral("editTrackGeometryAction"));
    QVERIFY(edit && edit->property("enabled").toBool() && QMetaObject::invokeMethod(edit, "trigger"));
    QTRY_VERIFY(item("measureRoutePanel")->isVisible());
    QCOMPARE(measurement->sourceName(), importedName);
    QVERIFY(!measurement->modified());
    QVERIFY(measurement->movePoint(0, {24.15, 56.96}));
    QVERIFY(measurement->modified());
    waitForLayers(window);
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(discard->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(discard, "reject"));
    QTRY_VERIFY(!discard->property("opened").toBool());
    QTRY_VERIFY(!discard->property("visible").toBool());
    QVERIFY(measurement->undo());
    QVERIFY(!measurement->modified());
    tap(sceneCenter(item("closeMeasureRoute")));
    QTRY_VERIFY(!item("measureRoutePanel")->isVisible());
    QVERIFY(!discard->property("opened").toBool());

    // Reopen for the remaining save and source-document checks.
    QVERIFY(QMetaObject::invokeMethod(tracksAction, "trigger"));
    QTRY_VERIFY(item("trackEntry"));
    waitForLayers(window);
    tap(item("trackEntry")->mapToScene({40, item("trackEntry")->height() / 2}).toPoint());
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    edit = window->findChild<QObject *>(QStringLiteral("editTrackGeometryAction"));
    QVERIFY(edit && edit->property("enabled").toBool() && QMetaObject::invokeMethod(edit, "trigger"));
    QTRY_VERIFY(item("measureRoutePanel")->isVisible());
    QVERIFY(!map->loadMeasurement(importedRow, 3, -1, measurement));
    QCOMPARE(measurement->sourceName(), importedName);
    QTRY_VERIFY(!item("trackOverviewPage") || !item("trackOverviewPage")->isVisible());
    waitForLayers(window);
    QTRY_VERIFY(item("saveMeasurement") && item("saveMeasurement")->isVisible()
                && item("saveMeasurement")->isEnabled());
    tap(sceneCenter(item("saveMeasurement")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(item("measurementTrackName")->property("text").toString(), importedName);
    saveScreenshot(window, QStringLiteral("phone-measure-imported-save-name.png"));
    tap(sceneCenter(item("confirmSaveMeasurement")));
    QTRY_VERIFY(item("measurementSaveError") && item("measurementSaveError")->isVisible());
    QCOMPARE(measurement->sourceName(), importedName);
    QVERIFY(importedFile.open(QIODevice::ReadOnly));
    QCOMPARE(importedFile.readAll(), importedBytes);
    importedFile.close();
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    measurement->reset();
    QVERIFY(measurement->sourceName().isEmpty());
    QVERIFY(map->loadMeasurement(importedRow, -1, -1, measurement));
    QCOMPARE(measurement->sourceName(), importedName);
    using Gpx = OsmAnd::GpxDocument;
    Gpx twoSegments;
    twoSegments.metadata = std::make_shared<Gpx::Metadata>();
    twoSegments.metadata->name = QStringLiteral("Survey name");
    twoSegments.metadata->description = QStringLiteral("Imported survey");
    const auto rootExtension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
    rootExtension->name = QStringLiteral("survey_source");
    rootExtension->value = QStringLiteral("field");
    twoSegments.addExtension(rootExtension);
    const auto landmark = std::make_shared<Gpx::WptPt>();
    landmark->position = {59.43, 24.74};
    landmark->name = QStringLiteral("Bench");
    landmark->type = QStringLiteral("Rest stops");
    twoSegments.points.append(landmark);
    const auto twoSegmentTrack = std::make_shared<Gpx::Track>();
    const auto first = std::make_shared<Gpx::TrkSegment>();
    first->points = saved;
    twoSegmentTrack->segments.append(first);
    const auto second = std::make_shared<Gpx::TrkSegment>();
    auto waypoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    waypoint->position = {59.43, 24.74};
    waypoint->timestamp = QDateTime::fromString(QStringLiteral("2026-03-04T10:11:12Z"), Qt::ISODate);
    waypoint->elevation = 88.4;
    const auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
    extension->name = QStringLiteral("colour_note");
    extension->value = QStringLiteral("Blue");
    waypoint->addExtension(extension);
    second->points.append(waypoint);
    twoSegmentTrack->segments.append(second);
    twoSegments.tracks.append(twoSegmentTrack);
    QVERIFY(measurement->load(twoSegments));
    const auto paths = measurement->paths();
    QCOMPARE(paths.size(), 2);
    QVERIFY(measurement->distanceMeters() < 2000);
    QVERIFY(measurement->reverse());
    QCOMPARE(measurement->paths().first().toList(), paths.last().toList());
    QVERIFY(measurement->undo());
    QCOMPARE(measurement->paths(), paths);
    QVERIFY(measurement->movePoint(2, {24.75, 59.44}));
    QVERIFY(!map->saveMeasurement(measurement, QStringLiteral("Measured walk")).isEmpty());
    QCOMPARE(tracks.rowCount(), 2);
    QVERIFY(map->saveMeasurement(measurement, QStringLiteral("Two segments")).isEmpty());
    int splitRow = -1;
    for (int i = 0; i < tracks.rowCount(); ++i)
        if (tracks.name(i) == QStringLiteral("Two segments"))
            splitRow = i;
    QVERIFY(splitRow >= 0);
    const auto split = tracks.document(splitRow);
    QVERIFY(split);
    QCOMPARE(split->tracks.first()->segments.size(), 2);
    const auto moved = split->tracks.first()->segments.last()->points.first();
    QCOMPARE(moved->position.longitude, 24.75);
    QCOMPARE(moved->position.latitude, 59.44);
    QCOMPARE(moved->timestamp, waypoint->timestamp);
    QCOMPARE(moved->elevation, 88.4);
    QCOMPARE(moved->getValues().value(QStringLiteral("colour_note")).toString(), QStringLiteral("Blue"));
    QCOMPARE(waypoint->position.longitude, 24.74);
    QVERIFY(split->metadata);
    QCOMPARE(split->metadata->name, QStringLiteral("Survey name"));
    QCOMPARE(split->metadata->description, QStringLiteral("Imported survey"));
    QCOMPARE(split->getValues().value(QStringLiteral("survey_source")).toString(), QStringLiteral("field"));
    QCOMPARE(split->points.size(), 1);
    QCOMPARE(split->points.first()->name, QStringLiteral("Bench"));
    QCOMPARE(split->points.first()->type, QStringLiteral("Rest stops"));
    measurement->reset();
    QVERIFY(measurement->append({24.1, 56.9}));
    QVERIFY(measurement->toGpx()->points.isEmpty());
}
