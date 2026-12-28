#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "MeasurementSegmentTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "routing/measurement/MeasureRoute.h"
#include "routing/RouteGeometry.h"
#include "settings/ApplicationProfiles.h"

#include <QAccessible>
#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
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
}

void MeasurementSegmentTest::exportsTimeAfterZeroSpeedEdge_data()
{
    QTest::addColumn<QDateTime>("start");
    QTest::addColumn<bool>("overflows");
    QTest::newRow("shared-endpoint") << QDateTime::fromMSecsSinceEpoch(1700000000000, QTimeZone::UTC) << false;
    QTest::newRow("overflow") << QDateTime::fromMSecsSinceEpoch(std::numeric_limits<qint64>::max() - 1,
                                                             QTimeZone::UTC) << true;
}

void MeasurementSegmentTest::exportsTimeAfterZeroSpeedEdge()
{
    QFETCH(QDateTime, start);
    QFETCH(bool, overflows);
    QVERIFY(start.isValid());
    auto geometry = std::make_shared<RouteProvider::RouteGeometry>();
    // A zero-speed first road consumes no time; the shared point uses the
    // following road's speed.
    geometry->segments = {
        RoutePlannerFrontEnd::generateStraightLineSegment(0, {{50, 20}, {50, 20.001}}),
        RoutePlannerFrontEnd::generateStraightLineSegment(5, {{50, 20.001}, {50, 20.002}})
    };
    RouteProvider::Route leg;
    leg.geometry = geometry;
    const auto gpx = RouteProvider::exportMeasurement({{20, 50}, {20.002, 50}}, {{}, {}}, {leg}, start);
    QVERIFY(gpx && !gpx->tracks.isEmpty() && gpx->tracks.first());
    const auto &segments = gpx->tracks.first()->segments;
    QVERIFY(!segments.isEmpty() && segments.first());
    const auto &points = segments.first()->points;
    QCOMPARE(points.size(), 3);
    for (const auto &point : points)
        QVERIFY(point);
    if (overflows) {
        // The second edge overflows. Keep only the source timestamp.
        QCOMPARE(points.first()->timestamp, start);
        QVERIFY(!points.at(1)->timestamp.isValid());
        QVERIFY(!points.at(2)->timestamp.isValid());
        return;
    }
    QCOMPARE(points.at(0)->timestamp, start);
    QCOMPARE(points.at(1)->timestamp, start);
    QCOMPARE(points.at(0)->speed, 0.0);
    QCOMPARE(points.at(1)->speed, 5.0);
    const auto distance = OsmAnd::Utilities::distance(points.at(1)->position, points.at(2)->position);
    QVERIFY(distance > 0);
    QCOMPARE(points.at(2)->timestamp, start.addMSecs(static_cast<qint64>(distance / 5 * 1000)));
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

static void openPlainTrackWithRouteMetadata(QBuffer &input)
{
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
}

static void checkSavedTrackExtensions(const QString &path)
{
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
}

void MapViewTest::normalizesPlainTrackExtensionsOnSave()
{
    QBuffer input;
    openPlainTrackWithRouteMetadata(input);
    if (QTest::currentTestFailed())
        return;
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

    checkSavedTrackExtensions(path);
}

void MeasurementSegmentTest::preservesNonGapRoutePointProfiles()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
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

void MapViewTest::persistsMeasuredRouteProfileAfterReopen()
{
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
}
