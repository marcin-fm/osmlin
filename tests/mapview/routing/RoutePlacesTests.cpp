#include <OsmAndCore/QtExtensions.h>

#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"
#include "map/MapView.h"
#include "MapViewTest.h"
#include "routing/places/RoutePlaces.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProximity.h"
#include "search/MapSearch.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "PositionedOptionTouch.h"
#include "places/RoutePlacesTestSupport.h"

#include <QAccessible>
#include <QGeoCoordinate>
#include <OsmAndCore/Utilities.h>
#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <QPromise>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <initializer_list>
#include <limits>
#include <QtMath>

using namespace MapViewTestSupport;

using namespace RoutePlacesTestSupport;

void MapViewTest::clearsWaypointStateWhenPlannerDestroyed()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    auto planner = std::make_unique<RoutePlanner>();
    planner->setSettings(settings);
    places.setPlanner(planner.get());

    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    appendEquatorialTrack(track, segment, {0.0, 0.005, 0.01});
    document->tracks.append(track);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Lifecycle");
    waypoint->position = {0, 0.005};
    document->points.append(waypoint);

    QVERIFY(planner->followTrack({document}, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    QGeoPositionInfo fix({0, 0.001}, QDateTime::fromSecsSinceEpoch(1, QTimeZone::UTC));
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
    planner->updatePosition(fix);
    QVERIFY(!places.m_announcementStates.isEmpty());
    QCOMPARE(places.places().size(), 1);
    places.dismiss(0);
    QVERIFY(!places.m_dismissed.isEmpty());

    planner.reset();
    QVERIFY(places.m_announcementStates.isEmpty());
    QVERIFY(places.m_dismissed.isEmpty());
    QVERIFY(places.m_waypointMatches.isEmpty());
    QVERIFY(places.places().isEmpty());
}





void MapViewTest::announcesPoiAtMatchedEdgeStart()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.m_profileTransaction.m_router = QStringLiteral("pedestrian");
    planner.setArrivalDistance(RoutePlanner::ArrivalNormal);
    planner.m_calculationLifecycle.finishInitialization(false);
    planner.m_progressSession.measured().currentNode = 1;
    places.setPlanner(&planner);
    planner.m_result.m_route.points = {{0, 0}, {0, 0.001}, {0, 0.021}, {0, 0.022}};
    emit planner.routeChanged();
    const auto matches = RouteProximity::find(planner.m_result.m_route.points,
        {{QStringLiteral("Nearby POI"), {}, {0, 0.0011}}}, 100);
    QCOMPARE(matches.size(), 1);
    QCOMPARE(matches.first().routeIndex, 2);
    places.m_poiMatches = matches;
    places.m_waypointMatches = matches;
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    const QGeoPositionInfo fix({0.001, 0}, QDateTime::fromSecsSinceEpoch(20, QTimeZone::UTC));
    emit planner.measuredRouteProgress(fix);
    QCOMPARE(speech.size(), 1);
    QVERIFY(speech.first().first().toString().contains(QStringLiteral("Nearby POI")));
    const auto poiKey = QString::number(int(RoutePlaces::Poi)) + QStringLiteral("/index/0");
    QCOMPARE(places.m_announcementStates.value(poiKey), 1);

    speech.clear();
    emit planner.measuredRouteProgress(fix);
    QCOMPARE(speech.size(), 1);
    QVERIFY(speech.first().first().toString().contains(QStringLiteral("Nearby POI")));
    QCOMPARE(places.m_announcementStates.value(poiKey), 2);

    speech.clear();
    planner.m_progressSession.measured().currentNode = 2;
    emit planner.measuredRouteProgress(fix);
    QCOMPARE(places.m_announcementStates.value(poiKey), 2);
    QVERIFY(speech.isEmpty());
}

void MapViewTest::ordersRoutePlacesAcrossCategories()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    const auto match = [](const QString &title, qsizetype position, float deviation) {
        return RouteProximity::Match{{title, {}, {0, 0}}, position, deviation, false};
    };
    places.m_waypointMatches = {match(QStringLiteral("Waypoint ahead"), 3, 0),
                                match(QStringLiteral("Waypoint tied"), 2, 20)};
    places.m_poiMatches = {match(QStringLiteral("POI behind"), 1, 100),
                           match(QStringLiteral("POI tied"), 2, 20),
                           match(QStringLiteral("POI tied second"), 2, 20),
                           match(QStringLiteral("POI farther"), 2, 80)};
    places.m_matches = {match(QStringLiteral("Favorite nearer"), 2, 5),
                        match(QStringLiteral("Favorite tied"), 2, 20)};

    places.publish();

    QStringList titles;
    for (const auto &row : places.places())
        titles.append(row.toMap().value(QStringLiteral("title")).toString());
    QCOMPARE(titles, (QStringList{QStringLiteral("POI behind"), QStringLiteral("Favorite nearer"),
                                  QStringLiteral("Waypoint tied"), QStringLiteral("POI tied"),
                                  QStringLiteral("POI tied second"),
                                  QStringLiteral("Favorite tied"), QStringLiteral("POI farther"),
                                  QStringLiteral("Waypoint ahead")}));

    // Equal keys retain their source order within a category, not title order.
    std::swap(places.m_poiMatches[1], places.m_poiMatches[2]);
    places.publish();
    titles.clear();
    for (const auto &row : places.places())
        titles.append(row.toMap().value(QStringLiteral("title")).toString());
    QCOMPARE(titles, (QStringList{QStringLiteral("POI behind"), QStringLiteral("Favorite nearer"),
                                  QStringLiteral("Waypoint tied"), QStringLiteral("POI tied second"),
                                  QStringLiteral("POI tied"), QStringLiteral("Favorite tied"),
                                  QStringLiteral("POI farther"), QStringLiteral("Waypoint ahead")}));
}





void MapViewTest::preservesRoutePlaceRadiusAndCategoryUpdates()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings radiusSettings(directory.filePath(QStringLiteral("radius.ini")), QSettings::IniFormat);
    ApplicationProfiles radiusProfiles(radiusSettings);
    Favorites radiusFavorites(directory.filePath(QStringLiteral("radius-favorites.gpx")));
    QVERIFY(radiusFavorites.add(QStringLiteral("Boundary favorite"), {}, {0.005, 0.0006}));
    RoutePlaces radiusPlaces(radiusSettings, radiusProfiles, radiusFavorites);
    QSignalSpy radiusOptions(&radiusPlaces, &RoutePlaces::optionsChanged);
    radiusPlaces.setRadius(42);
    QCOMPARE(radiusPlaces.radius(), 500);
    QCOMPARE(radiusOptions.size(), 0);
    radiusPlaces.setRadius(50);
    QCOMPARE(radiusOptions.size(), 1);
    QVERIFY(radiusPlaces.places().isEmpty());
    radiusPlaces.setRadius(500);
    QCOMPARE(radiusOptions.size(), 2);

    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    appendEquatorialTrack(track, segment, {0.0, 0.001, 0.01, 0.02});
    RoutePlanner radiusPlanner;
    radiusPlanner.setSettings(radiusSettings);
    radiusPlaces.setPlanner(&radiusPlanner);
    auto radiusDocument = std::make_shared<OsmAnd::GpxDocument>();
    radiusDocument->tracks.append(track);
    auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    point->name = QStringLiteral("Boundary waypoint");
    point->position = {0.0006, 0.005};
    radiusDocument->points.append(point);
    QVERIFY(radiusPlanner.followTrack({radiusDocument}, {}));
    QTRY_COMPARE(radiusPlanner.state(), RoutePlanner::Ready);
    radiusPlaces.setShowFavorites(true);
    const auto firstTitle = [&] {
        return radiusPlaces.places().first().toMap().value(QStringLiteral("title")).toString();
    };
    QCOMPARE(radiusPlaces.places().size(), 2);
    QCOMPARE(firstTitle(), QStringLiteral("Boundary waypoint"));
    // Force different recalculation inputs to expose an accidental
    // favorites rebuild when the waypoint category is toggled.
    radiusPlaces.m_radius = 50;
    radiusPlaces.setAnnounceWaypoints(false);
    QCOMPARE(radiusPlaces.places().size(), 1);
    QCOMPARE(firstTitle(), QStringLiteral("Boundary favorite"));
    radiusPlaces.setAnnounceWaypoints(true);
    QCOMPARE(radiusPlaces.places().size(), 1);
    radiusPlaces.setShowWaypoints(false);
    QCOMPARE(radiusPlaces.places().size(), 1);
    QCOMPARE(firstTitle(), QStringLiteral("Boundary favorite"));
    radiusPlaces.setShowWaypoints(true);
    QCOMPARE(radiusPlaces.places().size(), 1);
    radiusPlaces.m_radius = 500;
    radiusPlaces.setShowWaypoints(false);
    radiusPlaces.setShowWaypoints(true);
    QCOMPARE(radiusPlaces.places().size(), 2);
    radiusPlaces.setRadius(50);
    QCOMPARE(radiusPlaces.places().size(), 1);
    QCOMPARE(firstTitle(), QStringLiteral("Boundary waypoint"));
    // A favorites mutation must not implicitly recalculate waypoints.
    QVERIFY(radiusFavorites.add(QStringLiteral("Near favorite"), {}, {0.005, 0.0001}));
    QCOMPARE(radiusPlaces.places().size(), 2);
    QCOMPARE(firstTitle(), QStringLiteral("Near favorite"));
    const auto afterFavoriteAdded = radiusPlaces.places();
    QVERIFY(std::any_of(afterFavoriteAdded.cbegin(), afterFavoriteAdded.cend(),
                        [](const QVariant &row) {
        return row.toMap().value(QStringLiteral("title")).toString() == QStringLiteral("Boundary waypoint");
    }));
    // Toggling favorites also recalculates only that category.
    radiusPlaces.setShowFavorites(false);
    QCOMPARE(radiusPlaces.places().size(), 1);
    QCOMPARE(firstTitle(), QStringLiteral("Boundary waypoint"));
    radiusPlaces.setShowFavorites(true);
    QCOMPARE(radiusPlaces.places().size(), 2);
    // A waypoint recalculation subsequently uses the shared non-POI radius.
    radiusPlaces.setShowWaypoints(false);
    radiusPlaces.setShowWaypoints(true);
    QCOMPARE(radiusPlaces.places().size(), 1);
    radiusPlaces.setRadius(100);
    QCOMPARE(radiusPlaces.places().size(), 2);
    radiusPlaces.setShowWaypoints(false);
    radiusPlaces.setShowWaypoints(true);
    QCOMPARE(radiusPlaces.places().size(), 3);
    radiusPlaces.setRadius(42);
    QCOMPARE(radiusPlaces.radius(), 100);
    RoutePlaces restoredRadius(radiusSettings, radiusProfiles, radiusFavorites);
    QCOMPARE(restoredRadius.radius(), 500);
    // Legacy profile values remain untouched but do not override the
    // Android helper's per-instance defaults.
    const auto radiusKey = restoredRadius.profileKey() + QStringLiteral("radius");
    radiusSettings.setValue(radiusKey, 42);
    RoutePlaces invalidRadius(radiusSettings, radiusProfiles, radiusFavorites);
    QCOMPARE(invalidRadius.radius(), 500);
    QCOMPARE(radiusSettings.value(radiusKey).toInt(), 42);
    invalidRadius.setRadius(200);
    RoutePlaces repairedRadius(radiusSettings, radiusProfiles, radiusFavorites);
    QCOMPARE(repairedRadius.radius(), 500);
    QCOMPARE(radiusSettings.value(radiusKey).toInt(), 42);
    invalidRadius.setPoiRadius(2000);
    radiusProfiles.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(invalidRadius.radius(), 200);
    QCOMPARE(invalidRadius.poiRadius(), 2000);
    QCOMPARE(repairedRadius.poiRadius(), 100);
}

void MapViewTest::preservesWaypointDismissalOnUnchangedVisibility()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    route.setEquatorialTrack({0.0, 0.01});
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Rest");
    waypoint->position = {0, 0.005};
    route.document->points.append(waypoint);

    route.places.setShowWaypoints(true);
    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    QCOMPARE(route.places.places().size(), 1);
    QCOMPARE(route.places.places().first().toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Rest"));
    verifyDismissalSurvivesUnchangedVisibility(route.places, &RoutePlaces::setShowWaypoints, QStringLiteral("Rest"));
}

void MapViewTest::preservesFavoriteDismissalOnUnchangedVisibility()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    auto &places = route.places;
    auto &planner = route.planner;
    places.setShowFavorites(true);
    QVERIFY(route.favorites.add(QStringLiteral("Cafe"), {}, {0.005, -0.0001}));

    route.setEquatorialTrack({0.0, 0.01});
    QVERIFY(planner.followTrack({route.document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(places.places().size(), 1);
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Cafe"));
    verifyDismissalSurvivesUnchangedVisibility(places, &RoutePlaces::setShowFavorites, QStringLiteral("Cafe"));
}

void MapViewTest::replacesRoutePlacesPlannerObserverSafely()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    QVERIFY(route.setCafeAndRestRoute());

    // The planner can disappear before its observer. Its last route and
    // published matches must not survive into the next planner.
    RoutePlaces observer(route.settings, route.profiles, route.favorites);
    auto transient = std::make_unique<RoutePlanner>();
    transient->setSettings(route.settings);
    observer.setPlanner(transient.get());
    QVERIFY(transient->followTrack({route.document}, {}));
    QTRY_COMPARE(transient->state(), RoutePlanner::Ready);
    QVERIFY(!observer.places().isEmpty());
    // Exercise the actual published alarm, not only dismissal storage.
    transient->m_result.m_route.alarms = {{RouteProvider::AlarmType::Stop, 1, 1}};
    observer.publish();
    const auto alarmIndex = [&observer] {
        const auto rows = observer.places();
        for (qsizetype i = 0; i < rows.size(); ++i)
            if (rows.at(i).toMap().value(QStringLiteral("alarm")).toBool())
                return i;
        return qsizetype(-1);
    };
    QVERIFY(alarmIndex() >= 0);
    observer.dismiss(alarmIndex());
    QCOMPARE(alarmIndex(), qsizetype(-1));
    observer.setShowAlarms(observer.showAlarms());
    QCOMPARE(alarmIndex(), qsizetype(-1));
    observer.setShowAlarms(false);
    QCOMPARE(alarmIndex(), qsizetype(-1));
    observer.setShowAlarms(true);
    QVERIFY(alarmIndex() >= 0);
    QVERIFY(observer.setVisibleAlarmType(RoutePlaces::Cameras, true));
    using AlarmType = RouteProvider::AlarmType;
    const auto originalPoints = transient->m_result.m_route.points;
    const auto originalRoute = observer.m_route;
    transient->m_result.m_route.points = {{0, 0}, {0.001, 0}, {0.0015, 0}, {0.0025, 0},
                                 {0.003, 0}, {0.0032, 0}, {0.0035, 0}};
    observer.m_route = transient->m_result.m_route.points;
    transient->m_result.m_route.alarms = {
        {AlarmType::SpeedCamera, 1, 1}, {AlarmType::RedLightCamera, 2, 2},
        {AlarmType::RedLightCamera, 3, 3}, {AlarmType::RailwayCrossing, 4, 4},
        {AlarmType::RailwayCrossing, 5, 5}, {AlarmType::RailwayCrossing, 6, 6},
        {AlarmType::Stop, 5, 5}
    };
    observer.publish();
    const auto alarmIndexes = [&observer] {
        QList<qsizetype> indexes;
        for (const auto &row : observer.places()) {
            const auto data = row.toMap();
            if (data.value(QStringLiteral("alarm")).toBool())
                indexes.append(data.value(QStringLiteral("alarmIndex")).toLongLong());
        }
        return indexes;
    };
    QCOMPARE(alarmIndexes(), (QList<qsizetype>{0, 2, 3, 6, 5}));
    observer.dismiss(alarmIndex());
    QCOMPARE(alarmIndexes(), (QList<qsizetype>{2, 3, 6, 5}));
    observer.setShowAlarms(false);
    observer.setShowAlarms(true);
    QCOMPARE(alarmIndexes(), (QList<qsizetype>{0, 2, 3, 6, 5}));
    transient->m_result.m_route.points = originalPoints;
    observer.m_route = originalRoute;

    transient->m_result.m_route.alarms.clear();
    observer.publish();
    // A replaced planner must no longer change the current observer.
    auto stalePlanner = std::make_unique<RoutePlanner>();
    stalePlanner->setSettings(route.settings);
    observer.setPlanner(stalePlanner.get());
    observer.setPlanner(transient.get());
    QVERIFY(!observer.places().isEmpty());
    stalePlanner.reset();
    QVERIFY(!observer.places().isEmpty());
    observer.m_dismissed.append({{QStringLiteral("Rest"), {}, {0.005, 0.001}}, RoutePlaces::Waypoint, -1});
    observer.m_dismissed.append({{QStringLiteral("Cafe"), {}, {0.005, -0.0001}}, RoutePlaces::Favorite, -1});
    observer.setShowWaypoints(false);
    QCOMPARE(observer.m_dismissed.size(), 1);
    QCOMPARE(observer.m_dismissed.first().kind, RoutePlaces::Favorite);
    observer.setShowWaypoints(true);
    QCOMPARE(observer.m_dismissed.size(), 1);
    observer.setShowFavorites(false);
    QVERIFY(observer.m_dismissed.isEmpty());
    observer.setShowFavorites(true);
    observer.m_dismissed.append({{QStringLiteral("Rest"), {}, {0.005, 0.001}}, RoutePlaces::Waypoint, -1});
    observer.m_dismissed.append({{QStringLiteral("Cafe"), {}, {0.005, -0.0001}}, RoutePlaces::Favorite, -1});
    observer.setShowFavorites(false);
    QCOMPARE(observer.m_dismissed.size(), 1);
    QCOMPARE(observer.m_dismissed.first().kind, RoutePlaces::Waypoint);
    observer.setShowFavorites(true);
    QCOMPARE(observer.m_dismissed.size(), 1);
    observer.setShowWaypoints(false);
    QVERIFY(observer.m_dismissed.isEmpty());
    observer.setShowWaypoints(true);
    // A favorite radius change rebuilds only favorites. The shared Android
    // radius is used for waypoints on their next recalculation, not now.
    const auto waypointMatches = observer.m_waypointMatches.size();
    QVERIFY(waypointMatches > 0);
    observer.m_dismissed.append({{QStringLiteral("Rest"), {}, {0.005, 0.001}}, RoutePlaces::Waypoint, -1});
    observer.m_dismissed.append({{QStringLiteral("Cafe"), {}, {0.005, -0.0001}}, RoutePlaces::Favorite, -1});
    observer.m_dismissed.append({{QStringLiteral("POI"), {}, {0.005, 0}}, RoutePlaces::Poi, -1});
    const int initialRadius = observer.radius();
    observer.setRadius(initialRadius);
    observer.setRadius(10);
    QCOMPARE(observer.m_dismissed.size(), 3);
    observer.setRadius(50);
    QCOMPARE(observer.radius(), 50);
    QCOMPARE(observer.m_waypointMatches.size(), waypointMatches);
    QCOMPARE(observer.m_dismissed.size(), 2);
    QVERIFY(std::none_of(observer.m_dismissed.cbegin(), observer.m_dismissed.cend(),
                         [](const auto &place) { return place.kind == RoutePlaces::Favorite; }));
    observer.setPoiRadius(observer.poiRadius());
    QCOMPARE(observer.m_dismissed.size(), 2);
    observer.setPoiRadius(200);
    QCOMPARE(observer.m_dismissed.size(), 1);
    QCOMPARE(observer.m_dismissed.first().kind, RoutePlaces::Waypoint);
    observer.m_dismissed.append({{QStringLiteral("Warning"), {}, {0.005, 0}}, RoutePlaces::Alarm, 0});
    const bool alarmsShown = observer.showAlarms();
    observer.setShowAlarms(alarmsShown);
    QCOMPARE(observer.m_dismissed.size(), 2);
    observer.setShowAlarms(!alarmsShown);
    QCOMPARE(observer.m_dismissed.size(), 1);
    QCOMPARE(observer.m_dismissed.first().kind, RoutePlaces::Waypoint);
    observer.setShowAlarms(alarmsShown);
    observer.setShowWaypoints(false);
    observer.setShowWaypoints(true);
    QVERIFY(observer.m_waypointMatches.isEmpty());
    observer.setRadius(initialRadius);
    observer.setShowWaypoints(false);
    observer.setShowWaypoints(true);
    transient.reset();
    QVERIFY(observer.m_route.isEmpty());
    QVERIFY(observer.places().isEmpty());
    QVERIFY(!observer.poiBusy());
    RoutePlanner replacement;
    replacement.setSettings(route.settings);
    observer.setPlanner(&replacement);
    QVERIFY(replacement.followTrack({route.document}, {}));
    QTRY_COMPARE(replacement.state(), RoutePlanner::Ready);
    QVERIFY(!observer.places().isEmpty());
}

namespace {
void dismissRoutePoint(QQuickWindow *window, QPointingDevice *touch, RoutePlaces &places,
                       const QString &name)
{
    const auto button = [&] { return sceneItem(window->contentItem(), name); };
    QTRY_VERIFY(button() && button()->isVisible() && button()->width() > 0 && button()->height() > 0);
    const bool favorites = places.showFavorites();
    const bool waypoints = places.showWaypoints();
    const auto filter = places.poiFilter();
    QVERIFY(CheckedTouch::tapControl(window, touch, button()));
    QTRY_VERIFY(places.places().isEmpty());
    QCOMPARE(places.showFavorites(), favorites);
    QCOMPARE(places.showWaypoints(), waypoints);
    QCOMPARE(places.poiFilter(), filter);
}
}

void MapViewTest::showsFavoritesAlongRouteWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390},
                                 {QStringLiteral("height"), 720},
                                 {QStringLiteral("routePlaces"), QVariant::fromValue(&places)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QPointF start(24.159547, 56.92607);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, start, 17);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    auto *planner = map->routePlanner();
    places.setPlanner(planner);
    places.setSearch(map->search());
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QVERIFY(planner->points().size() > 2);
    const auto location = planner->points().at(planner->points().size() / 2);
    QVERIFY(favorites.add(QStringLiteral("Rest stop"), {}, location));
    QVERIFY(favorites.add(QStringLiteral("Outside radius"), {}, {24.28, 57.1}));
    QCOMPARE(places.radius(), 500);
    places.setRadius(10);
    QCOMPARE(places.radius(), 500);
    QVERIFY(places.showAlarms());
    places.setShowAlarms(false);
    QVERIFY(places.places().isEmpty());

    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QVERIFY(!window->grabWindow().isNull());
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("routeOptions")));
    continueToRouteOptions(window, touch);
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(item("showAlongRoute") && item("showAlongRoute")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed()) return;
    QVERIFY(CheckedTouch::tapControl(window, touch, item("showAlongRoute")));
    QTRY_VERIFY(item("showFavoritesAlongRoute") && item("showFavoritesAlongRoute")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(item("showAlarmsAlongRoute") && item("showAlarmsAlongRoute")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("showAlarmsAlongRoute")));
    QTRY_VERIFY(places.showAlarms());
    QTRY_VERIFY(item("visibleRouteAlarm-cameras") && item("visibleRouteAlarm-cameras")->isVisible());
    auto *page = item("routePlacesPage");
    QVERIFY(page);
    auto *flickable = page->property("flickable").value<QQuickItem *>();
    QVERIFY(flickable);
    const auto tapPositionedOption = [window, touch, flickable, &item](const char *name) {
        return RoutingTestSupport::tapPositionedOption(
            window, touch, flickable, item, [](QQuickItem *control) { revealControl(control); }, name);
    };
    QVERIFY(!(places.visibleAlarmTypes() & RoutePlaces::Cameras));
    auto *camera = RoutingTestSupport::waitForCameraRow(window, flickable);
    QVERIFY(camera);
    QSignalSpy cameraClicks(camera, SIGNAL(clicked()));
    QVERIFY(cameraClicks.isValid());
    QVERIFY(CheckedTouch::tapControl(window, touch, camera));
    QTRY_COMPARE(cameraClicks.size(), 1);
    QTRY_VERIFY(places.visibleAlarmTypes() & RoutePlaces::Cameras);
    settings.sync();
    QSettings reloadedSettings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles reloadedProfiles(reloadedSettings);
    RoutePlaces reloaded(reloadedSettings, reloadedProfiles, favorites);
    QVERIFY(reloaded.visibleAlarmTypes() & RoutePlaces::Cameras);
    QVERIFY(tapPositionedOption("visibleRouteAlarm-cameras"));
    QTRY_VERIFY(!(places.visibleAlarmTypes() & RoutePlaces::Cameras));

    // Two identically named crossings on a route that doubles back.
    RoutePlanner crossings;
    crossings.m_result.m_route.points = {{0, 0}, {0.001, 0}, {0.001, 0.001}, {0, 0.001}};
    crossings.m_result.m_route.alarms = {{RouteProvider::AlarmType::PedestrianCrossing, 1, 1},
                                        {RouteProvider::AlarmType::PedestrianCrossing, 3, 3}};
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
    QVERIFY(places.setVisibleAlarmType(RoutePlaces::Pedestrians, true));
    places.setPlanner(&crossings);
    QCOMPARE(places.places().size(), 2);
    const auto detail = [&item](const char *name) {
        auto *label = item(name);
        return label ? label->property("text").toString() : QString{};
    };
    const auto first = UnitFormatter::distance(111, profiles.distanceUnit());
    const auto second = UnitFormatter::distance(333, profiles.distanceUnit());
    QTRY_VERIFY(detail("routeAlarm-0-detail").startsWith(first));
    QTRY_VERIFY(detail("routeAlarm-1-detail").startsWith(second));
    QVERIFY(item("dismissRouteAlarm-0"));
    auto *remove = QAccessible::queryAccessibleInterface(item("dismissRouteAlarm-0"));
    QVERIFY(remove && remove->text(QAccessible::Name).contains(first));
    QVERIFY(tapPositionedOption("dismissRouteAlarm-0"));
    QTRY_COMPARE(places.places().size(), 1);
    QTRY_VERIFY(detail("routeAlarm-0-detail").startsWith(second));
    crossings.setRouteEdge(0);
    crossings.m_progressSession.measured().currentNode = 1;
    emit crossings.measuredRouteProgress({});
    QTRY_VERIFY(detail("routeAlarm-0-detail").startsWith(UnitFormatter::distance(222, profiles.distanceUnit())));
    profiles.setDistanceUnit(UnitFormatter::MilesFeet);
    QTRY_VERIFY(detail("routeAlarm-0-detail").startsWith(UnitFormatter::distance(222, profiles.distanceUnit())));
    places.setPlanner(planner);

    QVERIFY(tapPositionedOption("showAlarmsAlongRoute"));
    QTRY_VERIFY(!places.showAlarms());
    QVERIFY(tapPositionedOption("showFavoritesAlongRoute"));
    QTRY_VERIFY(places.showFavorites());
    QCOMPARE(places.places().size(), 1);
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Rest stop"));
    QTRY_VERIFY(item("routeFavorite-0") && item("routeFavorite-0")->isVisible());
    if (const auto output = qEnvironmentVariable("OSMLIN_TEST_SCREENSHOTS"); !output.isEmpty())
        QVERIFY(window->grabWindow().save(output + QStringLiteral("/phone-favorites-along-route.png")));
    dismissRoutePoint(window, touch, places, QStringLiteral("dismissRouteFavorite-0"));
    if (QTest::currentTestFailed())
        return;
    QSignalSpy favoriteOptions(&places, &RoutePlaces::optionsChanged);
    places.setAnnounceFavorites(false);
    QVERIFY(places.places().isEmpty());
    QCOMPARE(favoriteOptions.size(), 0);
    places.setAnnounceFavorites(true);
    QCOMPARE(favoriteOptions.size(), 1);
    QCOMPARE(places.places().size(), 1);
    places.dismiss(0);
    places.setAnnounceFavorites(false);
    QCOMPARE(places.places().size(), 1);
    places.setShowFavorites(false);
    places.setAnnounceFavorites(true);
    QVERIFY(places.places().isEmpty());
    places.setAnnounceFavorites(false);
    QVERIFY(places.places().isEmpty());
    places.setShowFavorites(true);
    QCOMPARE(places.places().size(), 1);
    places.dismiss(0);
    RoutePlaces restored(settings, profiles, favorites);
    restored.setPlanner(planner);
    QVERIFY(restored.showFavorites());
    QVERIFY(!restored.showAlarms());
    QCOMPARE(restored.places().size(), 1);

    QTRY_VERIFY(item("routePoiFilter") && item("routePoiFilter")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("routePoiFilter")));
    QTRY_VERIFY(item("routePoiFilter-sustenance") && item("routePoiFilter-sustenance")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("routePoiFilter-sustenance")));
    QTRY_COMPARE(places.poiFilter(), QStringLiteral("sustenance"));
    QTRY_VERIFY(!places.poiBusy());
    QCOMPARE(places.poiRadius(), 100);
    QTRY_VERIFY(item("routePoiRadius") && item("routePoiRadius")->isVisible());
    restored.setSearch(map->search());
    QCOMPARE(restored.poiFilter(), QStringLiteral("sustenance"));
    if (const auto output = qEnvironmentVariable("OSMLIN_TEST_SCREENSHOTS"); !output.isEmpty())
        QVERIFY(window->grabWindow().save(output + QStringLiteral("/phone-pois-along-route.png")));

    // Followed GPX waypoints use the same list but retain their own toggle and
    // dismissal, independent of favorites and POIs.
    places.setPoiFilter({});
    places.setShowFavorites(false);
    auto document = std::make_shared<OsmAnd::GpxDocument>();
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const QPointF coordinate : {start, location, QPointF(24.169659, 56.923128)}) {
        auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        point->position = {coordinate.y(), coordinate.x()};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    auto waypoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    waypoint->name = QStringLiteral("Track rest");
    waypoint->position = {location.y(), location.x()};
    document->points.append(waypoint);
    QVERIFY(planner->followTrack({document}, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QTRY_VERIFY(item("showWaypointsAlongRoute") && item("showWaypointsAlongRoute")->isVisible());
    if (!places.showWaypoints())
        QVERIFY(CheckedTouch::tapControl(window, touch, item("showWaypointsAlongRoute")));
    QTRY_VERIFY(item("routeWaypoint-0") && item("routeWaypoint-0")->isVisible());
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Track rest"));
    saveScreenshot(window, QStringLiteral("phone-waypoints-along-route.png"));
    dismissRoutePoint(window, touch, places, QStringLiteral("dismissRouteWaypoint-0"));
}
