#include <OsmAndCore/QtExtensions.h>

#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"
#include "routing/places/RoutePlaces.h"
#include "routing/RouteProximity.h"
#include "search/MapSearch.h"
#include "RoutePoiSearchLifetimeTest.h"
#include "RoutePlacesTestSupport.h"

#include <OsmAndCore/SimpleQueryController.h>
#include <QPromise>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <memory>

void RoutePoiSearchLifetimeTest::handlesRoutePoiSearchLifetime()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    auto search = std::make_unique<MapSearch>();
    places.setSearch(search.get());
    places.setPoiFilter(QStringLiteral("sustenance"));
    QCOMPARE(places.poiFilter(), QStringLiteral("sustenance"));
    QSignalSpy changed(&places, &RoutePlaces::optionsChanged);
    search.reset();
    QCOMPARE(changed.size(), 1);
    QVERIFY(places.poiFilter().isEmpty());
    QVERIFY(!places.poiBusy());
    QVERIFY(places.places().isEmpty());
    auto replacement = std::make_unique<MapSearch>();
    places.setSearch(replacement.get());
    QCOMPARE(places.poiFilter(), QStringLiteral("sustenance"));
    auto oldSearch = std::move(replacement);
    auto currentSearch = std::make_unique<MapSearch>();
    places.setSearch(currentSearch.get());
    changed.clear();
    emit oldSearch->categoriesChanged();
    QCOMPARE(changed.size(), 0);
    oldSearch.reset();
    QCOMPARE(changed.size(), 0);
    QCOMPARE(places.poiFilter(), QStringLiteral("sustenance"));
    emit currentSearch->categoriesChanged();
    QCOMPARE(changed.size(), 1);
    places.setSearch(nullptr);
    QVERIFY(places.poiFilter().isEmpty());
    QVERIFY(!places.poiBusy());
    changed.clear();
    emit currentSearch->categoriesChanged();
    QCOMPARE(changed.size(), 0);
    places.setSearch(currentSearch.get());
    QCOMPARE(places.poiFilter(), QStringLiteral("sustenance"));
}

void RoutePoiSearchLifetimeTest::retainsDismissalsAcrossRejectedFilters()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    auto currentSearch = std::make_unique<MapSearch>();
    places.setSearch(currentSearch.get());
    places.setPoiFilter(QStringLiteral("sustenance"));
    QCOMPARE(places.poiFilter(), QStringLiteral("sustenance"));

    // Model a completed POI search, then dismiss its published row through the
    // same interface used by the route list. Republish after each rejected
    // or unchanged filter to verify the dismissal survives.
    places.m_route = {{0, 0}, {0.01, 0}};
    places.m_poiMatches = RouteProximity::find(places.m_route,
        {{QStringLiteral("Cafe"), {}, {0.005, 0.0001}}}, 100);
    QCOMPARE(places.m_poiMatches.size(), 1);
    places.publish();
    QCOMPARE(places.places().size(), 1);
    places.dismiss(0);
    QVERIFY(places.places().isEmpty());
    QSignalSpy filterChanged(&places, &RoutePlaces::optionsChanged);
    places.setPoiFilter(QStringLiteral("not-a-real-poi-filter"));
    QCOMPARE(places.poiFilter(), QStringLiteral("sustenance"));
    QVERIFY(places.places().isEmpty());
    QCOMPARE(places.m_poiMatches.size(), 1);
    places.publish();
    QVERIFY(places.places().isEmpty());
    places.setPoiFilter(QStringLiteral("sustenance"));
    QVERIFY(places.places().isEmpty());
    QCOMPARE(places.m_poiMatches.size(), 1);
    places.publish();
    QVERIFY(places.places().isEmpty());
    QCOMPARE(filterChanged.size(), 0);
    places.setPoiFilter({});
    QVERIFY(places.poiFilter().isEmpty());
    QVERIFY(places.m_poiMatches.isEmpty());
    QVERIFY(places.m_dismissed.isEmpty());
    QCOMPARE(filterChanged.size(), 1);

    // Changing between valid categories on the same route discards the old
    // POI generation without discarding another category's dismissal.
    places.setPoiFilter(QStringLiteral("sustenance"));
    QVERIFY(currentSearch->poiQuery(QStringLiteral("parking")));
    places.m_poiMatches = RouteProximity::find(places.m_route,
        {{QStringLiteral("Cafe"), {}, {0.005, 0.0001}}}, 100);
    QCOMPARE(places.m_poiMatches.size(), 1);
    places.publish();
    QCOMPARE(places.places().size(), 1);
    places.dismiss(0);
    places.m_dismissed.append({{QStringLiteral("Favorite"), {}, {0.005, 0}},
                               RoutePlaces::Favorite, -1});
    const auto routeBeforeFilterChange = places.m_route;
    filterChanged.clear();
    places.setPoiFilter(QStringLiteral("parking"));
    QCOMPARE(places.poiFilter(), QStringLiteral("parking"));
    QCOMPARE(places.m_route, routeBeforeFilterChange);
    QVERIFY(places.m_poiMatches.isEmpty());
    QVERIFY(places.places().isEmpty());
    QCOMPARE(places.m_dismissed.size(), 1);
    QCOMPARE(places.m_dismissed.first().kind, RoutePlaces::Favorite);
    QCOMPARE(filterChanged.size(), 1);
}

void RoutePoiSearchLifetimeTest::ignoresSupersededPoiResults()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    // Hold an in-flight result at the watcher boundary without relying on
    // thread scheduling or the speed of a particular map fixture.
    RoutePlaces controlled(settings, profiles, favorites);
    controlled.m_poiController = std::make_shared<OsmAnd::SimpleQueryController>();
    auto canceled = controlled.m_poiController;
    const auto poiKey = QString::number(int(RoutePlaces::Poi)) + QStringLiteral("/test");
    const auto favoriteKey = QString::number(int(RoutePlaces::Favorite)) + QStringLiteral("/test");
    controlled.m_announcementStates.insert(poiKey, 2);
    controlled.m_announcementStates.insert(favoriteKey, 1);
    controlled.m_dismissed.append({{QStringLiteral("Hidden"), {}, {0.005, 0}}, RoutePlaces::Poi, -1});
    controlled.m_dismissed.append({{QStringLiteral("Favorite"), {}, {0.005, 0}}, RoutePlaces::Favorite, -1});
    QPromise<QList<RouteProximity::Match>> stale;
    stale.start();
    controlled.m_poiWorker.setFuture(stale.future());
    controlled.setPoiBusy(true);
    controlled.queuePoiSearch();
    QVERIFY(canceled->isAborted());
    QCOMPARE(controlled.m_dismissed.size(), 1);
    QCOMPARE(controlled.m_dismissed.first().kind, RoutePlaces::Favorite);
    const auto oldMatches = RouteProximity::find({{0, 0}, {0.01, 0}},
        {{QStringLiteral("Stale cafe"), {}, {0.005, 0}}}, 100);
    QCOMPARE(oldMatches.size(), 1);
    stale.addResult(oldMatches);
    stale.finish();
    QTRY_VERIFY(!controlled.m_poiController);
    QVERIFY(controlled.m_poiMatches.isEmpty());
    QCOMPARE(controlled.m_announcementStates.value(poiKey), 2);
    QVERIFY(controlled.places().isEmpty());
    QVERIFY(!controlled.poiBusy());

    controlled.m_poiController = std::make_shared<OsmAnd::SimpleQueryController>();
    QPromise<QList<RouteProximity::Match>> fresh;
    fresh.start();
    controlled.m_poiWorker.setFuture(fresh.future());
    controlled.setPoiBusy(true);
    const auto newMatches = RouteProximity::find({{0, 0}, {0.01, 0}},
        {{QStringLiteral("Fresh cafe"), {}, {0.005, 0}}}, 100);
    QCOMPARE(newMatches.size(), 1);
    fresh.addResult(newMatches);
    fresh.finish();
    QTRY_VERIFY(!controlled.m_poiController);
    QCOMPARE(controlled.m_poiMatches.size(), 1);
    QCOMPARE(controlled.m_poiMatches.first().place.title, QStringLiteral("Fresh cafe"));
    QVERIFY(!controlled.m_announcementStates.contains(poiKey));
    QCOMPARE(controlled.m_announcementStates.value(favoriteKey), 1);
    QVERIFY(!controlled.poiBusy());

    // Reordered replacement results are new Android AmenityLocationPoint
    // objects, so indexes from the old generation must not carry state.
    const auto index0 = QString::number(int(RoutePlaces::Poi)) + QStringLiteral("/index/0");
    const auto index1 = QString::number(int(RoutePlaces::Poi)) + QStringLiteral("/index/1");
    controlled.m_announcementStates.insert(index0, 1);
    controlled.m_announcementStates.insert(index1, 2);
    controlled.m_dismissed.append({{QStringLiteral("Second"), {}, {0.005, 0}}, RoutePlaces::Poi, -1, 0});
    auto reordered = RouteProximity::find({{0, 0}, {0.01, 0}},
        {{QStringLiteral("Second"), {}, {0.005, 0}},
         {QStringLiteral("First"), {}, {0.005, 0}}}, 100);
    QCOMPARE(reordered.size(), 2);
    controlled.m_poiController = std::make_shared<OsmAnd::SimpleQueryController>();
    QPromise<QList<RouteProximity::Match>> replacementGeneration;
    replacementGeneration.start();
    controlled.m_poiWorker.setFuture(replacementGeneration.future());
    controlled.setPoiBusy(true);
    replacementGeneration.addResult(reordered);
    replacementGeneration.finish();
    QTRY_VERIFY(!controlled.m_poiController);
    QCOMPARE(controlled.m_poiMatches.first().place.title, QStringLiteral("Second"));
    QVERIFY(!controlled.m_announcementStates.contains(index0));
    QVERIFY(!controlled.m_announcementStates.contains(index1));
    QVERIFY(std::none_of(controlled.m_dismissed.cbegin(), controlled.m_dismissed.cend(),
                         [](const auto &entry) { return entry.kind == RoutePlaces::Poi; }));
    QCOMPARE(controlled.m_announcementStates.value(favoriteKey), 1);
    QVERIFY(!controlled.poiBusy());

    controlled.m_poiMatches = newMatches;
    controlled.setAnnouncePoi(false);
    QVERIFY(controlled.m_poiMatches.isEmpty());
    QVERIFY(!controlled.poiBusy());
    controlled.m_poiMatches = newMatches;
    controlled.setAnnouncePoi(false);
    QCOMPARE(controlled.m_poiMatches.size(), 1);

    // A valid search with no hits still replaces the POI generation.
    controlled.m_announcementStates.insert(poiKey, 1);
    controlled.m_poiController = std::make_shared<OsmAnd::SimpleQueryController>();
    QPromise<QList<RouteProximity::Match>> empty;
    empty.start();
    controlled.m_poiWorker.setFuture(empty.future());
    controlled.setPoiBusy(true);
    empty.addResult({});
    empty.finish();
    QTRY_VERIFY(!controlled.m_poiController);
    QVERIFY(controlled.m_poiMatches.isEmpty());
    QVERIFY(!controlled.m_announcementStates.contains(poiKey));
    QCOMPARE(controlled.m_announcementStates.value(favoriteKey), 1);
    QVERIFY(!controlled.poiBusy());
}

using namespace RoutePlacesTestSupport;

void RoutePoiSearchLifetimeTest::ignoresReplacedPlannerPublications()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    QVERIFY(route.setCafeAndRestRoute());

    RoutePlanner former;
    former.setSettings(route.settings);
    auto &observer = route.places;
    observer.setPlanner(&former);
    observer.setPlanner(&route.planner);
    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    QVERIFY(!observer.places().isEmpty());
    const auto published = observer.places();
    observer.m_dismissed.append({{QStringLiteral("Rest"), {}, {0.005, 0.001}}, RoutePlaces::Waypoint, -1});
    former.trackSelectionChanged();
    QCOMPARE(observer.m_dismissed.size(), 1);
    former.routeCalculationSucceeded();
    QCOMPARE(observer.m_dismissed.size(), 1);
    QCOMPARE(observer.places(), published);
    route.planner.trackSelectionChanged();
    QVERIFY(observer.m_dismissed.isEmpty());
}

void RoutePoiSearchLifetimeTest::destroysObserverBeforePlanner()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    QVERIFY(route.setCafeAndRestRoute());

    auto observer = std::make_unique<RoutePlaces>(route.settings, route.profiles, route.favorites);
    observer->setPlanner(&route.planner);
    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    QVERIFY(!observer->places().isEmpty());
    observer.reset();
    route.planner.routeChanged();
    QVERIFY(!route.places.places().isEmpty());
}
