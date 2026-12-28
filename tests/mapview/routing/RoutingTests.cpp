#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/TrackTargetTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "desktop/GeoLink.h"
#include "routing/RouteProvider.h"
#include "routing/RouteProgress.h"
#include "search/SearchHistory.h"
#include "search/MapSearch.h"
#include "tracks/Tracks.h"

#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QAccessible>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <cmath>
#include <utility>

using namespace MapViewTestSupport;

void MapViewTest::respectsTemporaryRoutingLimitations()
{
    const auto previousTimezone = qgetenv("TZ");
    const auto restoreTimezone = qScopeGuard([&] {
        if (previousTimezone.isNull())
            qunsetenv("TZ");
        else
            qputenv("TZ", previousTimezone);
        tzset();
    });
    qputenv("TZ", "Europe/Berlin");
    tzset();

    const auto fixture = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
                                            .filePath(QStringLiteral("Routing_test_68_69.obf")));
    const QPointF start(7.086225, 50.731998);
    const QPointF end(7.086723, 50.730945);
    const auto car = QStringLiteral("car");
    RouteProvider::Options options;
    options.calculationMethod = RouteProvider::CalculationMethod::StandardOnly;
    options.departureTime = 1722369401; // Tuesday 21:56 CEST, from upstream routing case 69.
    const auto restricted = RouteProvider::calculate({fixture}, start, end, car, {}, options);
    QVERIFY2(restricted.error.isEmpty(), qPrintable(restricted.error));
    const auto usesTemporarilyClosedRoad = [](const RouteProvider::Route &route) {
        return std::any_of(route.roads.cbegin(), route.roads.cend(), [](const auto &span) {
            return (span.road.id >> 6) == 1152458092;
        });
    };
    QVERIFY(!usesTemporarilyClosedRoad(restricted));
    options.considerTemporaryLimitations = false;
    const auto unrestricted = RouteProvider::calculate({fixture}, start, end, car, {}, options);
    QVERIFY2(unrestricted.error.isEmpty(), qPrintable(unrestricted.error));
    QVERIFY(usesTemporarilyClosedRoad(unrestricted));
    QVERIFY(unrestricted.distance < restricted.distance);
}

void TrackTargetTest::restoresProfileRecalculationPolicy()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(planner.considerTemporaryLimitations());
    QVERIFY(planner.offRouteRecalculation());
    QVERIFY(planner.wrongDirectionRecalculation());
    QCOMPARE(planner.routeRecalculationDistance(), 0.0);
    planner.setOffRouteRecalculation(false);
    planner.setWrongDirectionRecalculation(false);
    planner.setRouteRecalculationDistance(200);
    planner.setRouteRecalculationDistance(-1);
    QCOMPARE(planner.routeRecalculationDistance(), 200.0);
    planner.setConsiderTemporaryLimitations(false);
    planner.setProfile(QStringLiteral("bicycle"));
    QVERIFY(planner.considerTemporaryLimitations());
    QVERIFY(planner.offRouteRecalculation());
    QVERIFY(planner.wrongDirectionRecalculation());
    QCOMPARE(planner.routeRecalculationDistance(), 0.0);
    planner.setProfile(RouteProvider::aircraftProfile);
    planner.setConsiderTemporaryLimitations(false);
    QVERIFY(planner.considerTemporaryLimitations());
    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(!restored.considerTemporaryLimitations());
    QVERIFY(!restored.offRouteRecalculation());
    QVERIFY(!restored.wrongDirectionRecalculation());
    QCOMPARE(restored.routeRecalculationDistance(), 200.0);
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(restored.considerTemporaryLimitations());
    QVERIFY(restored.wrongDirectionRecalculation());
}

void MapViewTest::selectsOfflineRoutingMethod()
{
    using Method = RouteProvider::CalculationMethod;
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    RouteProvider::Options options;
    const auto automatic = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"));
    QVERIFY2(automatic.error.isEmpty(), qPrintable(automatic.error));
    options.calculationMethod = Method::StandardOnly;
    const auto standard = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"), {}, options);
    QCOMPARE(standard.points, automatic.points);
    options.calculationMethod = Method::FastOnly;
    const auto fast = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"), {}, options);
    QVERIFY(!fast.error.isEmpty());
    QVERIFY(fast.points.isEmpty());
    const auto walking = RouteProvider::calculate({fixture}, start, end, QStringLiteral("pedestrian"), {}, options);
    QVERIFY2(walking.error.isEmpty(), qPrintable(walking.error));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QCOMPARE(planner.calculationMethod(), RoutePlanner::Automatic);
    planner.setCalculationMethod(RoutePlanner::StandardOnly);
    planner.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(planner.calculationMethod(), RoutePlanner::Automatic);
    planner.setCalculationMethod(RoutePlanner::FastOnly);
    planner.setProfile(QStringLiteral("pedestrian"));
    QVERIFY(!planner.supportsFastRouting());
    planner.setCalculationMethod(RoutePlanner::FastOnly);
    QCOMPARE(planner.calculationMethod(), RoutePlanner::Automatic);
    settings.setValue(QStringLiteral("routing/calculationMethod/motorcycle"), 99);
    RoutePlanner restored;
    restored.setSettings(settings);
    QCOMPARE(restored.calculationMethod(), RoutePlanner::StandardOnly);
    restored.setProfile(QStringLiteral("bicycle"));
    QCOMPARE(restored.calculationMethod(), RoutePlanner::FastOnly);
    restored.setProfile(QStringLiteral("motorcycle"));
    QCOMPARE(restored.calculationMethod(), RoutePlanner::Automatic);
}

void MapViewTest::routesWithFastCoverage()
{
    const auto path = qEnvironmentVariable("OSMLIN_TEST_MONACO");
    if (path.isEmpty())
        QSKIP("Set OSMLIN_TEST_MONACO to a standard Monaco OBF with bicycle fast routing data.");
    const QList maps{QUrl::fromLocalFile(path)};
    const auto profile = QStringLiteral("bicycle");
    const QPointF start(7.4145, 43.7270);
    const QPointF stop(7.4245, 43.7369);
    const QPointF end(7.4388, 43.7514);
    const auto automatic = RouteProvider::calculate(maps, start, end, profile, {stop});
    QVERIFY2(automatic.error.isEmpty(), qPrintable(automatic.error));
    RouteProvider::Options options;
    options.calculationMethod = RouteProvider::CalculationMethod::FastOnly;
    const auto fast = RouteProvider::calculate(maps, start, end, profile, {stop}, options);
    QVERIFY2(fast.error.isEmpty(), qPrintable(fast.error));
    QCOMPARE(fast.points, automatic.points);
    QCOMPARE(fast.stopIndices.size(), 1);
    QVERIFY(fast.stopIndices.first() > 0 && fast.stopIndices.first() < fast.points.size() - 1);
    QVERIFY(QLineF(fast.points.first(), start).length() < 0.001);
    QVERIFY(QLineF(fast.points.last(), end).length() < 0.001);
    QVERIFY(fast.distance > 1000 && fast.distance < 10000);
    QVERIFY(fast.duration > 0);
    QVERIFY(!fast.roads.isEmpty());

    options.avoidedRoads.append(fast.roads.first().road);
    const auto incompatible = RouteProvider::calculate(maps, start, end, profile, {}, options);
    QVERIFY(!incompatible.error.isEmpty());
    QVERIFY(incompatible.points.isEmpty());
}

void MapViewTest::routesWithDerivedProfiles()
{
    const auto hasParameter = [](const QString &profile, const QString &id) {
        const auto parameters = RouteProvider::availableParameters(profile);
        return std::any_of(parameters.cbegin(), parameters.cend(),
                           [&id](const auto &parameter) { return parameter.id == id; });
    };
    QVERIFY(hasParameter(QStringLiteral("car"), QStringLiteral("allow_private")));
    QVERIFY(hasParameter(QStringLiteral("motorcycle"), QStringLiteral("allow_private")));
    QVERIFY(hasParameter(QStringLiteral("truck"), QStringLiteral("allow_private_for_truck")));
    QVERIFY(!hasParameter(QStringLiteral("car"), QStringLiteral("allow_private_for_truck")));
    QVERIFY(!hasParameter(QStringLiteral("truck"), QStringLiteral("allow_private")));
    QVERIFY(!RouteProvider::availableParameters(QStringLiteral("horse")).isEmpty());
    QVERIFY(RouteProvider::availableParameters(QStringLiteral("unknown")).isEmpty());

    // OsmAnd's test_routing.json, case 89: prefer the designated motorcycle lane.
    const auto fixture = QUrl::fromLocalFile(QDir(QStringLiteral(OSMLIN_ROUTING_FIXTURES))
        .filePath(QStringLiteral("Routing_test_89_motorcycle_designated_lane.obf")));
    const QPointF start(101.66, 3.114);
    const QPointF end(101.636276, 3.1106);
    const auto route = RouteProvider::calculate({fixture}, start, end, QStringLiteral("motorcycle"));
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    const auto includesRoad = [&route](qint64 id) {
        return std::any_of(route.roads.cbegin(), route.roads.cend(),
                           [id](const auto &span) { return (span.road.id >> 6) == id; });
    };
    QVERIFY(includesRoad(498304330));
    QVERIFY(!includesRoad(138843889));
    QVERIFY(RouteProvider::nearbyRoad({fixture}, route.points.at(route.points.size() / 2),
                                     QStringLiteral("motorcycle")).has_value());
}

static void verifySavedFlight(const RouteProvider::Route &route)
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.path());
    route.gpx->metadata = std::make_shared<OsmAnd::GpxDocument::Metadata>();
    route.gpx->metadata->description = QStringLiteral("Flight metadata");
    route.gpx->tracks.first()->description = QStringLiteral("Flight track");
    const auto sourceTrackName = route.gpx->tracks.first()->name;
    QVERIFY(tracks.saveRoute(*route.gpx, QStringLiteral("Flight"), false));
    QCOMPARE(route.gpx->tracks.first()->name, sourceTrackName);
    const auto saved = OsmAnd::GpxDocument::loadFrom(directory.filePath(QStringLiteral("Flight.gpx")));
    QVERIFY(saved);
    QCOMPARE(saved->creator, QStringLiteral("OsmAndRouterV2"));
    QVERIFY(saved->metadata);
    QCOMPARE(saved->metadata->description, QStringLiteral("Flight metadata"));
    QCOMPARE(saved->tracks.first()->name, QStringLiteral("Flight"));
    QCOMPARE(saved->tracks.first()->description, QStringLiteral("Flight track"));
    QCOMPARE(saved->points.size(), 2);
    for (const auto &point : saved->points)
        QCOMPARE(point->description, point->name);
    const auto &savedPoints = saved->tracks.first()->segments.first()->points;
    QCOMPARE(savedPoints.size(), route.points.size());
    double savedDistance = 0;
    for (qsizetype i = 1; i < savedPoints.size(); ++i) {
        const auto &a = savedPoints.at(i - 1)->position;
        const auto &b = savedPoints.at(i)->position;
        savedDistance += QGeoCoordinate(a.latitude, a.longitude).distanceTo(QGeoCoordinate(b.latitude, b.longitude));
    }
    QVERIFY(std::abs(savedDistance - route.distance) < 1.0);
}

void MapViewTest::routesAircraftWithoutOfflineData()
{
    const QPointF start(178.0, 60.0);
    const QPointF via(-175.0, 66.0);
    const QPointF end(-168.5, 65.5);
    const auto coordinate = [](const QPointF &point) { return QGeoCoordinate(point.y(), point.x()); };
    const auto route = RouteProvider::calculate({}, start, end, RouteProvider::aircraftProfile, {via});
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QCOMPARE(route.points.constFirst(), start);
    QCOMPARE(route.points.constLast(), end);
    QCOMPARE(route.stopIndices.size(), 1);
    QCOMPARE(route.points.at(route.stopIndices.constFirst()), via);
    QCOMPARE(route.steps.size(), 2);
    QCOMPARE(route.steps.at(1).pointIndex, route.stopIndices.constFirst());
    QCOMPARE(route.edgeTimes.size(), route.points.size() - 1);
    QVERIFY(route.points.size() > 5);
    double measuredDistance = 0;
    for (qsizetype i = 1; i < route.points.size(); ++i) {
        const double distance = coordinate(route.points.at(i - 1)).distanceTo(coordinate(route.points.at(i)));
        QVERIFY(distance > 0 && distance < 50000);
        QVERIFY(std::abs(route.edgeTimes.at(i - 1) * 200 - distance) < 0.1);
        measuredDistance += distance;
        QVERIFY(std::abs(route.points.at(i).x()) > 160);
    }
    QVERIFY(std::abs(route.distance - measuredDistance) < 0.1);
    QVERIFY(std::abs(route.duration * 200 - measuredDistance) < 0.1);
    QVERIFY(route.gpx);
    QCOMPARE(route.gpx->creator, QStringLiteral("OsmAndRouterV2"));
    QCOMPARE(route.gpx->tracks.constFirst()->segments.constFirst()->points.size(), route.points.size());
    QCOMPARE(route.gpx->points.size(), 2);
    for (const auto &point : route.gpx->points)
        QCOMPARE(point->description, point->name);
    verifySavedFlight(route);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(route.roads.isEmpty());

    for (const auto &failed : {
             RouteProvider::calculate({}, start, start, RouteProvider::aircraftProfile),
             RouteProvider::calculate({}, start, end, RouteProvider::aircraftProfile, {{0, 91}})}) {
        QVERIFY(!failed.error.isEmpty());
        QVERIFY(failed.points.isEmpty());
        QVERIFY(!failed.gpx);
    }
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    planner.setProfile(QStringLiteral("unknown"));
    QCOMPARE(planner.profile(), RouteProvider::aircraftProfile);
    QVERIFY(!planner.canAvoidRoad());
    QVERIFY(planner.beginThrough({start, via, end}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points(), route.points);
    QVERIFY(planner.canSaveTrack());
}

void MapViewTest::sortsRouteStopsByDistance()
{
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    QSignalSpy changes(&planner, &RoutePlanner::stopsChanged);
    planner.sortStopsByDistance();
    QCOMPARE(changes.size(), 0);

    const QPointF start(0, 0), early(1, 0), late(3, 0), destination(2, 0);
    QVERIFY(planner.beginThrough({start, late, early, destination}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(changes.size(), 1);
    planner.sortStopsByDistance();
    QCOMPARE(planner.stops(), (QList<QPointF>{early, late}));
    QCOMPARE(changes.size(), 2);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points().first(), start);
    QCOMPARE(planner.points().last(), destination);
    planner.sortStopsByDistance();
    QCOMPARE(changes.size(), 2);
    QCOMPARE(planner.state(), RoutePlanner::Ready);

    planner.sortStopsByDistance(QGeoCoordinate(0, 4));
    QCOMPARE(planner.stops(), (QList<QPointF>{late, early}));
    QCOMPARE(changes.size(), 3);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points().first(), start);
    QCOMPARE(planner.points().last(), destination);
    const auto originalPoints = planner.points();
    planner.beginStopEdit();
    planner.sortStopsByDistance();
    QCOMPARE(planner.draftStops(), (QList<QPointF>{early, late}));
    QCOMPARE(planner.stops(), (QList<QPointF>{late, early}));
    QCOMPARE(planner.points(), originalPoints);
    QCOMPARE(changes.size(), 3);
    planner.cancelStopEdit();
    QCOMPARE(planner.stops(), (QList<QPointF>{late, early}));
    QCOMPARE(planner.points(), originalPoints);
    planner.beginStopEdit();
    planner.removeStop(0);
    QCOMPARE(planner.draftStops(), (QList<QPointF>{early}));
    QVERIFY(planner.applyStopEdit());
    QCOMPARE(planner.stops(), (QList<QPointF>{early}));
    QCOMPARE(changes.size(), 4);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    QVERIFY(planner.guiding());
    planner.sortStopsByDistance();
    QCOMPARE(changes.size(), 4);
}

void TrackTargetTest::sortsLinkedStopsBeforeStartSelection()
{
    RoutePlanner linked;
    NavigationLink link;
    link.profile = RouteProvider::aircraftProfile;
    link.end = QGeoCoordinate(0, 1);
    link.stops = {QGeoCoordinate(0, 4), QGeoCoordinate(0, 2), QGeoCoordinate(0, 3)};
    linked.beginLinkedRoute(link, {});
    QCOMPARE(linked.state(), RoutePlanner::PickStart);
    linked.beginStopEdit();
    linked.sortStopsByDistance();
    QCOMPARE(linked.draftStops(), (QList<QPointF>{{4, 0}, {3, 0}, {2, 0}}));
    QVERIFY(linked.applyStopEdit());
    QCOMPARE(linked.state(), RoutePlanner::PickStart);
    QCOMPARE(linked.stops(), (QList<QPointF>{{4, 0}, {3, 0}, {2, 0}}));
    linked.choosePoint({5, 0});
    QTRY_COMPARE(linked.state(), RoutePlanner::Ready);
    QCOMPARE(linked.points().first(), QPointF(5, 0));
    QCOMPARE(linked.points().last(), QPointF(1, 0));
}
