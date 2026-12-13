#include <OsmAndCore/QtExtensions.h>

#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"
#include "map/MapView.h"
#include "MapViewTest.h"
#include "routing/RouteAlarm.h"
#include "routing/PointCuePlayer.h"
#include "routing/RoutePlaces.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProjection.h"
#include "routing/RouteProximity.h"
#include "search/MapSearch.h"
#include "mapview/TestSupport.h"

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
#include <limits>
#include <QtMath>

using namespace MapViewTestSupport;

void MapViewTest::managesPointCueStreams()
{
    QVector<QPointer<QObject>> created;
    bool fail = false;
    auto owner = std::make_unique<PointCuePlayer>([&](QObject *parent) -> QObject * {
        if (fail)
            return nullptr;
        auto *stream = new QObject(parent);
        created.append(stream);
        return stream;
    });
    for (int i = 0; i < 5; ++i)
        owner->play(false, true);
    for (const auto &stream : created)
        QVERIFY(stream);
    owner->play(true, true);
    owner->play(false, false);
    QCOMPARE(created.size(), 5);
    for (const auto &stream : created)
        QVERIFY(stream); // Mute/provider changes do not stop existing cues.
    owner->play(false, true);
    QVERIFY(created.at(0).isNull());
    for (int i = 1; i < 6; ++i)
        QVERIFY(created.at(i));
    delete created.at(2).data(); // Completion or backend error.
    fail = true;
    owner->play(false, true);
    QCOMPARE(created.size(), 6);
    fail = false;
    owner->play(false, true);
    QVERIFY(created.last());
    owner->stop();
    for (const auto &stream : created)
        QVERIFY(stream.isNull());
    owner->play(false, true);
    QVERIFY(created.last());
    owner.reset();
    QVERIFY(created.last().isNull());
}

void MapViewTest::handlesRoutePoiSearchLifetime()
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

void MapViewTest::showsFollowedTrackWaypoints()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);
    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double longitude : {0.0, 0.001, 0.01, 0.02}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    for (const auto &value : QList<QPair<QString, QPointF>>{
             {QStringLiteral("Rest"), {0.005, 0.0001}},
             {QStringLiteral("Far"), {0.005, 0.1}}}) {
        auto point = std::make_shared<Document::WptPt>();
        point->name = value.first;
        point->position = {value.second.y(), value.second.x()};
        document->points.append(point);
    }
    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(places.places().size(), 1);
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Rest"));
    QVERIFY(places.places().first().toMap().value(QStringLiteral("waypoint")).toBool());
    {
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
        RoutePlanner radiusPlanner;
        radiusPlanner.setSettings(radiusSettings);
        radiusPlaces.setPlanner(&radiusPlanner);
        auto radiusDocument = std::make_shared<Document>();
        radiusDocument->tracks.append(track);
        auto point = std::make_shared<Document::WptPt>();
        point->name = QStringLiteral("Boundary waypoint");
        point->position = {0.0006, 0.005};
        radiusDocument->points.append(point);
        QVERIFY(radiusPlanner.followTrack({radiusDocument}, {}));
        QTRY_COMPARE(radiusPlanner.state(), RoutePlanner::Ready);
        radiusPlaces.setShowFavorites(true);
        QCOMPARE(radiusPlaces.places().size(), 2);
        QCOMPARE(radiusPlaces.places().first().toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Boundary waypoint"));
        // Force different recalculation inputs to expose an accidental
        // favorites rebuild when the waypoint category is toggled.
        radiusPlaces.m_radius = 50;
        radiusPlaces.setAnnounceWaypoints(false);
        QCOMPARE(radiusPlaces.places().size(), 1);
        QCOMPARE(radiusPlaces.places().first().toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Boundary favorite"));
        radiusPlaces.setAnnounceWaypoints(true);
        QCOMPARE(radiusPlaces.places().size(), 1);
        radiusPlaces.setShowWaypoints(false);
        QCOMPARE(radiusPlaces.places().size(), 1);
        QCOMPARE(radiusPlaces.places().first().toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Boundary favorite"));
        radiusPlaces.setShowWaypoints(true);
        QCOMPARE(radiusPlaces.places().size(), 1);
        radiusPlaces.m_radius = 500;
        radiusPlaces.setShowWaypoints(false);
        radiusPlaces.setShowWaypoints(true);
        QCOMPARE(radiusPlaces.places().size(), 2);
        radiusPlaces.setRadius(50);
        QCOMPARE(radiusPlaces.places().size(), 1);
        QCOMPARE(radiusPlaces.places().first().toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Boundary waypoint"));
        // A favorites mutation must not implicitly recalculate waypoints.
        QVERIFY(radiusFavorites.add(QStringLiteral("Near favorite"), {}, {0.005, 0.0001}));
        QCOMPARE(radiusPlaces.places().size(), 2);
        QCOMPARE(radiusPlaces.places().first().toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Near favorite"));
        const auto afterFavoriteAdded = radiusPlaces.places();
        QVERIFY(std::any_of(afterFavoriteAdded.cbegin(), afterFavoriteAdded.cend(),
                            [](const QVariant &row) {
            return row.toMap().value(QStringLiteral("title")).toString() == QStringLiteral("Boundary waypoint");
        }));
        // Toggling favorites also recalculates only that category.
        radiusPlaces.setShowFavorites(false);
        QCOMPARE(radiusPlaces.places().size(), 1);
        QCOMPARE(radiusPlaces.places().first().toMap().value(QStringLiteral("title")).toString(),
                 QStringLiteral("Boundary waypoint"));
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
    places.dismiss(0);
    QVERIFY(places.places().isEmpty());
    QSignalSpy announcementOptions(&places, &RoutePlaces::optionsChanged);
    places.setAnnounceWaypoints(true);
    QVERIFY(places.places().isEmpty());
    QCOMPARE(announcementOptions.size(), 0);
    places.setAnnounceWaypoints(false);
    QCOMPARE(announcementOptions.size(), 1);
    QCOMPARE(places.places().size(), 1);
    places.dismiss(0);
    places.setAnnounceWaypoints(false);
    QVERIFY(places.places().isEmpty());
    places.setAnnounceWaypoints(true);
    QCOMPARE(places.places().size(), 1);
    places.setShowWaypoints(false);
    places.setAnnounceWaypoints(false);
    QVERIFY(places.places().isEmpty());
    places.setAnnounceWaypoints(true);
    QVERIFY(places.places().isEmpty());
    places.setShowWaypoints(true);
    QCOMPARE(places.places().size(), 1);
    places.dismiss(0);
    places.setShowWaypoints(false);
    RoutePlaces restored(settings, profiles, favorites);
    restored.setPlanner(&planner);
    QVERIFY(!restored.showWaypoints());
    QVERIFY(restored.places().isEmpty());
    restored.setShowWaypoints(true);
    QCOMPARE(restored.places().size(), 1);
    QVERIFY(restored.announceWaypoints());
    QVERIFY(!restored.announceFavorites());
    QVERIFY(restored.announcePoi());
    restored.setAnnounceWaypoints(false);
    restored.setAnnounceFavorites(true);
    restored.setAnnouncePoi(false);
    RoutePlaces reopened(settings, profiles, favorites);
    QVERIFY(!reopened.announceWaypoints());
    QVERIFY(reopened.announceFavorites());
    QVERIFY(!reopened.announcePoi());
    profiles.setActive(QStringLiteral("pedestrian"));
    QVERIFY(reopened.announceWaypoints());
    QVERIFY(!reopened.announceFavorites());
    QVERIFY(reopened.announcePoi());
    profiles.setActive(QStringLiteral("default"));
    QVERIFY(!reopened.announceWaypoints());

    // A real progress update drives both stages, and repeated fixes do not repeat them.
    places.setPlanner(nullptr);
    restored.setAnnounceWaypoints(true);
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    QSignalSpy cues(&planner, &RoutePlanner::playPointCue);
    planner.startGuidance();
    const auto report = [&](double longitude, int seconds, double latitude = 0.0) {
        QGeoPositionInfo fix({latitude, longitude}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        planner.updatePosition(fix);
    };
    // Every followed-GPX wrapper has independent announcement state, even
    // when two occurrences contain identical values.
    const auto originalWaypoints = restored.m_waypointMatches;
    restored.m_waypointMatches = RouteProximity::find(planner.points(), {
        {QStringLiteral("A/B"), QStringLiteral("C"), {0.005, 0.0001}, {}, 0},
        {QStringLiteral("A"), QStringLiteral("B/C"), {0.005, 0.0001}, {}, 1},
        {QStringLiteral("A"), QStringLiteral("B/C"), {0.005, 0.0001}, QStringLiteral("different description"), 2},
        {QStringLiteral("A"), QStringLiteral("B/C"), {0.005, 0.0001}, {}, 3}
    }, 100);
    QCOMPARE(restored.m_waypointMatches.size(), 4);
    report(0.005, 1);
    QCOMPARE(restored.m_announcementStates.size(), 4);
    const auto waypointPrefix = QString::number(int(RoutePlaces::Waypoint)) + QStringLiteral("/index/");
    QCOMPARE(restored.m_announcementStates.value(waypointPrefix + QStringLiteral("1")), 1);
    QCOMPARE(restored.m_announcementStates.value(waypointPrefix + QStringLiteral("3")), 1);
    // A derived-list rebuild must not discard point identities; an
    // actual route recalculation must reset all announcement states.
    const auto identities = restored.m_announcementStates;
    restored.rebuildWaypoints();
    QCOMPARE(restored.m_announcementStates, identities);
    restored.publish();
    QCOMPARE(restored.m_announcementStates, identities);
    emit planner.routeCalculationSucceeded();
    QVERIFY(restored.m_announcementStates.isEmpty());
    restored.m_waypointMatches = originalWaypoints;
    restored.m_announcementStates.clear();

    // Editing a favorite's description gives it a new announcement identity.
    const auto name = QStringLiteral("Edited favorite");
    const auto location = QPointF(0.005, 0.0001);
    const auto firstDescription = QStringLiteral("First description");
    const auto secondDescription = QStringLiteral("Second description");
    QVERIFY(favorites.addFavorite(name, {}, location, firstDescription, {}, {}));
    restored.setShowFavorites(true);
    restored.setAnnounceFavorites(true);
    const auto favoritePrefix = QString::number(int(RoutePlaces::Favorite)) + QLatin1Char('/');
    const auto favoriteStateCount = [&] {
        return std::count_if(restored.m_announcementStates.keyBegin(),
                             restored.m_announcementStates.keyEnd(),
                             [&](const QString &key) { return key.startsWith(favoritePrefix); });
    };
    report(0.005, 1);
    QCOMPARE(favoriteStateCount(), 1);
    QVERIFY(favorites.editFavorite(0, favorites.favoriteDetails(0), name, {}, firstDescription, {}));
    report(0.005, 2);
    QCOMPARE(favoriteStateCount(), 1);
    QVERIFY(favorites.editFavorite(0, favorites.favoriteDetails(0), name, {}, secondDescription, {}));
    report(0.005, 3);
    QCOMPARE(favoriteStateCount(), 2);
    QVERIFY(favorites.remove(0));
    restored.setShowFavorites(false);
    restored.setAnnounceFavorites(false);
    restored.m_announcementStates.clear();
    speech.clear();
    cues.clear();
    report(0.005, 1);
    QCOMPARE(cues.size(), 1);
    QVERIFY(std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
        return row.first().toString().contains(QStringLiteral("Approaching Rest"));
    }));
    speech.clear();
    report(0.0051, 2);
    QCOMPARE(cues.size(), 1);
    QVERIFY(std::none_of(speech.cbegin(), speech.cend(), [](const auto &row) {
        return row.first().toString().contains(QStringLiteral("Rest"));
    }));
    report(0.0095, 3);
    QCOMPARE(cues.size(), 2);
    QVERIFY(std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
        return row.first().toString().contains(QStringLiteral("reached Rest"));
    }));
    speech.clear();
    report(0.0096, 4);
    QCOMPARE(cues.size(), 2);
    QVERIFY(std::none_of(speech.cbegin(), speech.cend(), [](const auto &row) {
        return row.first().toString().contains(QStringLiteral("Rest"));
    }));
    planner.stopGuidance();
    planner.startGuidance();
    planner.setVoiceMuted(true);
    speech.clear();
    cues.clear();
    report(0.005, 5);
    report(0.0095, 6);
    QVERIFY(speech.isEmpty());
    QVERIFY(cues.isEmpty());
    planner.setVoiceMuted(false);
    report(0.0096, 7);
    QVERIFY(std::none_of(speech.cbegin(), speech.cend(), [](const auto &row) {
        return row.first().toString().contains(QStringLiteral("Rest"));
    }));
    planner.stopGuidance();
    planner.setVoiceProvider(QStringLiteral("disabled"));
    planner.startGuidance();
    restored.m_announcementStates.clear();
    cues.clear();
    report(0.0008, 8);
    QVERIFY(cues.isEmpty());
    planner.stopGuidance();
    planner.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
    planner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    QVERIFY(favorites.add(QStringLiteral("Favorite rest"), {}, {0.005, 0.0001}));
    restored.setShowFavorites(true);
    restored.setAnnounceFavorites(true);
    restored.setAnnouncePoi(true);
    planner.startGuidance();
    restored.m_poiMatches = RouteProximity::find(planner.points(),
        {{QStringLiteral("Nearby cafe"), {}, {0.005, 0.0001}}}, 100);
    QCOMPARE(restored.m_poiMatches.size(), 1);
    // Two distinct Android AmenityLocationPoint instances can have the same
    // display values; neither should advance the other's announcement state.
    restored.m_poiMatches.append(restored.m_poiMatches.first());
    restored.publish();
    const auto poiRow = [&]() {
        const auto rows = restored.places();
        for (qsizetype i = 0; i < rows.size(); ++i)
            if (rows.at(i).toMap().value(QStringLiteral("kind")).toInt() == int(RoutePlaces::Poi))
                return i;
        return qsizetype(-1);
    };
    const auto initialRows = restored.places().size();
    QVERIFY(poiRow() >= 0);
    restored.dismiss(poiRow());
    QCOMPARE(restored.places().size(), initialRows - 1);
    QVERIFY(poiRow() >= 0);
    QCOMPARE(restored.places().at(poiRow()).toMap().value(QStringLiteral("poiIndex")).toLongLong(), 1);
    // POI announcement indices refer to the start of the matched edge.
    // Keep progress on the preceding edge so the POI remains ahead.
    report(0.0008, 9);
    const auto dismissalPrefix = QString::number(int(RoutePlaces::Poi)) + QLatin1Char('/');
    QVERIFY(!restored.m_announcementStates.contains(dismissalPrefix + QStringLiteral("index/0")));
    QCOMPARE(restored.m_announcementStates.value(dismissalPrefix + QStringLiteral("index/1")), 1);
    restored.dismiss(poiRow());
    QCOMPARE(poiRow(), qsizetype(-1));
    restored.queuePoiSearch();
    restored.m_poiMatches = RouteProximity::find(planner.points(),
        {{QStringLiteral("Nearby cafe"), {}, {0.005, 0.0001}}}, 100);
    restored.m_poiMatches.append(restored.m_poiMatches.first());
    restored.m_announcementStates.clear();
    QSignalSpy recorded(&planner, &RoutePlanner::speakCommands);
    QStringList dispatchOrder;
    QObject dispatchContext;
    const auto cueConnection = connect(&planner, &RoutePlanner::playPointCue, &dispatchContext, [&] {
        dispatchOrder.append(QStringLiteral("cue"));
    });
    const auto speechConnection = connect(&planner, &RoutePlanner::speakCommands, &dispatchContext,
                                          [&](const QString &, const QVariantList &commands) {
        for (const auto &value : commands) {
            const auto command = value.toMap().value(QStringLiteral("name")).toString();
            if (command.startsWith(QLatin1String("and_arrive_"))
                || command.startsWith(QLatin1String("reached_")))
                dispatchOrder.append(command);
        }
    });
    cues.clear();
    const QGeoCoordinate offCenterFix(0.0006, 0.0008);
    report(offCenterFix.longitude(), 10, offCenterFix.latitude());
    QCOMPARE(cues.size(), 2);
    const auto poiPrefix = QString::number(int(RoutePlaces::Poi)) + QLatin1Char('/');
    QCOMPARE(restored.m_announcementStates.value(poiPrefix + QStringLiteral("index/0")), 1);
    QCOMPARE(restored.m_announcementStates.value(poiPrefix + QStringLiteral("index/1")), 1);
    const auto findCommand = [&](const QString &name) {
        for (const auto &event : recorded)
            for (const auto &value : event.at(1).toList())
                if (value.toMap().value(QStringLiteral("name")).toString() == name)
                    return true;
        return false;
    };
    QVERIFY(findCommand(QStringLiteral("go_ahead")));
    QVERIFY(findCommand(QStringLiteral("and_arrive_waypoint")));
    QVERIFY(findCommand(QStringLiteral("and_arrive_favorite")));
    QVERIFY(findCommand(QStringLiteral("and_arrive_poi")));
    const auto pointCommandOrder = [&]() {
        QStringList result;
        for (const auto &event : recorded) {
            for (const auto &value : event.at(1).toList()) {
                const auto name = value.toMap().value(QStringLiteral("name")).toString();
                if (name == QLatin1String("and_arrive_waypoint")
                    || name == QLatin1String("and_arrive_poi")
                    || name == QLatin1String("and_arrive_favorite")
                    || name == QLatin1String("reached_waypoint")
                    || name == QLatin1String("reached_poi")
                    || name == QLatin1String("reached_favorite"))
                    result.append(name);
            }
        }
        return result;
    };
    QCOMPARE(pointCommandOrder(), (QStringList{QStringLiteral("and_arrive_waypoint"),
        QStringLiteral("and_arrive_poi"), QStringLiteral("and_arrive_favorite")}));
    QCOMPARE(dispatchOrder, (QStringList{QStringLiteral("cue"), QStringLiteral("and_arrive_waypoint"),
        QStringLiteral("and_arrive_poi"), QStringLiteral("cue"), QStringLiteral("and_arrive_favorite")}));
    bool checkedApproachDistance = false;
    for (const auto &event : recorded) {
        const auto commands = event.at(1).toList();
        if (commands.size() != 2 || commands.at(1).toMap().value(QStringLiteral("name")).toString()
                != QStringLiteral("and_arrive_waypoint"))
            continue;
        const double actual = commands.first().toMap().value(QStringLiteral("args")).toList().first().toDouble();
        const QGeoCoordinate projectedPosition(0, 0.0008), waypoint(0.0001, 0.005);
        const double deviation = RouteProximity::find(planner.points(),
            {{QStringLiteral("Rest"), {}, {0.005, 0.0001}}}, 100).first().deviation;
        const auto androidDistance = OsmAnd::Utilities::distance(
            projectedPosition.longitude(), projectedPosition.latitude(), waypoint.longitude(), waypoint.latitude());
        QVERIFY(qAbs(actual - (androidDistance + deviation)) < 0.001);
        QVERIFY(qAbs(actual - (offCenterFix.distanceTo(waypoint) + deviation)) > 1.0);
        checkedApproachDistance = true;
    }
    QVERIFY(checkedApproachDistance);
    recorded.clear();
    cues.clear();
    dispatchOrder.clear();
    report(0.0009, 11);
    QCOMPARE(cues.size(), 2);
    QCOMPARE(restored.m_announcementStates.value(poiPrefix + QStringLiteral("index/0")), 2);
    QCOMPARE(restored.m_announcementStates.value(poiPrefix + QStringLiteral("index/1")), 2);
    QVERIFY(findCommand(QStringLiteral("reached_waypoint")));
    QVERIFY(findCommand(QStringLiteral("reached_favorite")));
    QVERIFY(findCommand(QStringLiteral("reached_poi")));
    QCOMPARE(pointCommandOrder(), (QStringList{QStringLiteral("reached_waypoint"),
        QStringLiteral("reached_poi"), QStringLiteral("reached_favorite")}));
    QCOMPARE(dispatchOrder, (QStringList{QStringLiteral("cue"), QStringLiteral("reached_waypoint"),
        QStringLiteral("reached_poi"), QStringLiteral("cue"), QStringLiteral("reached_favorite")}));
    disconnect(cueConnection);
    disconnect(speechConnection);

    const auto favoriteRow = [&] {
        const auto rows = restored.places();
        for (qsizetype i = 0; i < rows.size(); ++i)
            if (rows.at(i).toMap().value(QStringLiteral("favorite")).toBool())
                return i;
        return qsizetype(-1);
    };
    QVERIFY(favoriteRow() >= 0);
    restored.dismiss(favoriteRow());
    QCOMPARE(favoriteRow(), qsizetype(-1));
    const auto details = favorites.favoriteDetails(0);
    const auto description = QStringLiteral("Use the south entrance");
    QVERIFY(favorites.editFavorite(0, details, QStringLiteral("Favorite rest"), {}, description, {}));
    QVERIFY(favoriteRow() >= 0);
    QCOMPARE(restored.places().at(favoriteRow()).toMap().value(QStringLiteral("description")).toString(), description);
    recorded.clear();
    report(0.0096, 12);
    QVERIFY(findCommand(QStringLiteral("and_arrive_favorite")));

    planner.clear();
    QVERIFY(restored.places().isEmpty());

    // The eligibility scenarios below exercise the original sparse first edge.
    segment->points.removeAt(1);

    // Exercise eligibility through measured progress rather than comparing
    // indexes alone.  Android keeps a first-edge point until currentRoute
    // advances past its routeIndex.
    for (const int scenario : {0, 1, 2}) {
        QTemporaryDir fixtureDirectory;
        QVERIFY(fixtureDirectory.isValid());
        QSettings fixtureSettings(fixtureDirectory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        Favorites fixtureFavorites(fixtureDirectory.filePath(QStringLiteral("favorites.gpx")));
        ApplicationProfiles fixtureProfiles(fixtureSettings);
        RoutePlaces fixturePlaces(fixtureSettings, fixtureProfiles, fixtureFavorites);
        RoutePlanner fixturePlanner;
        fixturePlanner.setSettings(fixtureSettings);
        fixturePlaces.setPlanner(&fixturePlanner);
        QVERIFY(fixturePlanner.followTrack({document}, {}));
        QTRY_COMPARE(fixturePlanner.state(), RoutePlanner::Ready);
        fixturePlanner.startGuidance();
        QSignalSpy fixtureSpeech(&fixturePlanner, &RoutePlanner::speak);
        QGeoPositionInfo position({0, scenario == 1 ? 0.011 : scenario == 2 ? 0.001 : 0.0},
                                  QDateTime::fromSecsSinceEpoch(20, QTimeZone::UTC));
        position.setAttribute(QGeoPositionInfo::GroundSpeed, scenario == 2 ? 10 : 30);
        fixturePlanner.updatePosition(position);
        const bool announced = std::any_of(fixtureSpeech.cbegin(), fixtureSpeech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Approaching Rest"));
        });
        // In the third case the projected waypoint is within the long
        // threshold but Android measures to the current node (about 1 km).
        QCOMPARE(announced, scenario == 0);
    }
}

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
    for (double longitude : {0.0, 0.005, 0.01}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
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

void MapViewTest::announcesWaypointUsingAndroidPointDistance()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);
    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double latitude : {0.0, 0.01, 0.02}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {latitude, 0};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Distance threshold");
    waypoint->position = {0.01, 0};
    document->points.append(waypoint);
    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    double low = 0, high = 100;
    for (int i = 0; i < 50; ++i) {
        const double middle = (low + high) / 2;
        if (planner.pointAnnouncementRadius(middle, 60) < 1000.5)
            low = middle;
        else
            high = middle;
    }
    const QGeoCoordinate start(0.001, 0), end(0.01, 0);
    QCOMPARE(int(start.distanceTo(end)), 1000);
    QCOMPARE(int(OsmAnd::Utilities::distance(0, 0.001, 0, 0.01)), 1001);
    const auto report = [&](double latitude, int seconds) {
        QGeoPositionInfo fix({latitude, 0}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, high);
        planner.updatePosition(fix);
    };
    const auto announced = [&] {
        return std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Distance threshold"));
        });
    };
    report(0.001, 1);
    QVERIFY(!announced());
    report(0.00102, 2);
    QVERIFY(announced());
}

void MapViewTest::roundsWaypointAnnouncementEdgesBeforeSumming()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.m_profile = QStringLiteral("pedestrian");
    planner.setArrivalDistance(RoutePlanner::ArrivalNormal);
    planner.m_guiding = true;
    planner.m_latestMeasuredProgress.currentNode = 1;
    places.setPlanner(&planner);

    QSignalSpy speech(&planner, &RoutePlanner::speak);
    const auto report = [&](double latitudeStep) {
        QList<QPointF> points;
        for (int i = 0; i <= 6; ++i)
            points.append({0.0, i * latitudeStep});
        planner.m_route.points = points;
        emit planner.routeChanged();
        places.m_waypointMatches = {{{QStringLiteral("Rest"), {}, points.last()}, 6, 0, false}};
        const QGeoPositionInfo fix({latitudeStep, 0.0}, QDateTime::fromSecsSinceEpoch(20, QTimeZone::UTC));
        emit planner.measuredRouteProgress(fix);
    };

    // At the equator these WGS84 edges are 16.48 m. Android rounds each
    // to 16 m: four edges enter the 66 m threshold. The Qt sphere would
    // round each to 17 m and omit this announcement.
    report(0.000149);
    QCOMPARE(speech.size(), 1);
    QVERIFY(speech.first().first().toString().contains(QStringLiteral("Rest")));
    speech.clear();
    // A replacement with the same number of points must rebuild the distances.
    report(0.000153);
    QVERIFY(speech.isEmpty());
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
    planner.m_profile = QStringLiteral("pedestrian");
    planner.setArrivalDistance(RoutePlanner::ArrivalNormal);
    planner.m_guiding = true;
    planner.m_latestMeasuredProgress.currentNode = 1;
    places.setPlanner(&planner);
    planner.m_route.points = {{0, 0}, {0, 0.001}, {0, 0.021}, {0, 0.022}};
    emit planner.routeChanged();
    const auto matches = RouteProximity::find(planner.m_route.points,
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
    planner.m_latestMeasuredProgress.currentNode = 2;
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

void MapViewTest::reopeningWaypointPlacesRestoresDismissedOccurrences()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlanner planner;
    planner.setSettings(settings);
    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double longitude : {0.0, 0.01, 0.02}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    for (const auto &description : {QStringLiteral("first"), QStringLiteral("first"), QStringLiteral("other")}) {
        auto point = std::make_shared<Document::WptPt>();
        point->name = QStringLiteral("Rest");
        point->description = description;
        point->position = {0.001, 0.005};
        document->points.append(point);
    }
    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    {
        RoutePlaces places(settings, profiles, favorites);
        places.setPlanner(&planner);
        QCOMPARE(places.places().size(), 3);
        places.dismiss(1);
        places.dismiss(0);
        QCOMPARE(places.places().size(), 1);
        QCOMPARE(places.places().first().toMap().value(QStringLiteral("description")).toString(),
                 QStringLiteral("other"));
    }
    RoutePlaces reopened(settings, profiles, favorites);
    reopened.setPlanner(&planner);
    QCOMPARE(reopened.places().size(), 3);
}

void MapViewTest::dismissesEqualWaypointOccurrences()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);
    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double longitude : {0.0, 0.01, 0.02}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    for (const auto &description : {QStringLiteral("first"), QStringLiteral("first"), QStringLiteral("other")}) {
        auto point = std::make_shared<Document::WptPt>();
        point->name = QStringLiteral("Rest");
        point->description = description;
        point->comment = QString::number(document->points.size());
        point->position = {0.001, 0.005};
        document->points.append(point);
    }
    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(places.places().size(), 3);
    places.dismiss(1);
    QCOMPARE(places.places().size(), 2);
    QCOMPARE(places.places().at(0).toMap().value(QStringLiteral("description")).toString(), QStringLiteral("first"));
    QCOMPARE(places.places().at(1).toMap().value(QStringLiteral("description")).toString(), QStringLiteral("other"));
    QVERIFY(!places.waypointDismissed(0));
    QVERIFY(places.waypointDismissed(1));
    // Rejecting an empty track selection must not replace the active route
    // or restore its dismissed waypoint.
    const auto visibleBeforeRejection = places.places();
    const auto routeBeforeRejection = planner.points();
    QSignalSpy trackChanges(&planner, &RoutePlanner::trackChanged);
    QVERIFY(!planner.followTrack({std::make_shared<Document>()}, {}));
    QCOMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points(), routeBeforeRejection);
    QCOMPARE(places.places(), visibleBeforeRejection);
    QVERIFY(places.waypointDismissed(1));
    QVERIFY(trackChanges.isEmpty());
    places.rebuild();
    QCOMPARE(places.places().size(), 2);
    QVERIFY(!places.waypointDismissed(0));
    QVERIFY(places.waypointDismissed(1));
    // Match order may change independently of the source occurrence order.
    places.m_waypointMatches.swapItemsAt(0, 1);
    QVERIFY(places.waypointDismissed(0));
    QVERIFY(!places.waypointDismissed(1));
    places.publish();
    QCOMPARE(places.places().size(), 2);
    places.dismiss(0);
    QCOMPARE(places.places().size(), 1);
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("description")).toString(), QStringLiteral("other"));
    const auto reverseKey = QString::number(int(RoutePlaces::Waypoint)) + QStringLiteral("/index/1");
    places.m_announcementStates.insert(reverseKey, 1);
    planner.reverse();
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(places.places().size(), 3);
    QVERIFY(!places.waypointDismissed(1));
    QVERIFY(!places.m_announcementStates.contains(reverseKey));
    places.dismiss(1);
    places.m_announcementStates.insert(reverseKey, 1);
    const auto savedPoints = segment->points;
    segment->points.clear();
    planner.reverse();
    QTRY_COMPARE(planner.state(), RoutePlanner::Failed);
    QVERIFY(std::any_of(places.m_dismissed.cbegin(), places.m_dismissed.cend(), [](const auto &place) {
        return place.kind == RoutePlaces::Waypoint && place.waypointOccurrence == 1;
    }));
    QCOMPARE(places.m_announcementStates.value(reverseKey), 1);
    segment->points = savedPoints;
    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(places.places().size(), 3);
    places.dismiss(0);
    QCOMPARE(places.places().size(), 2);
    places.setShowWaypoints(false);
    places.setShowWaypoints(true);
    QCOMPARE(places.places().size(), 3);
    places.dismiss(1);
    const auto waypointKey = QString::number(int(RoutePlaces::Waypoint)) + QStringLiteral("/index/1");
    places.m_announcementStates.insert(waypointKey, 1);
    auto replacement = std::make_shared<Document>();
    replacement->tracks = document->tracks;
    replacement->points = document->points;
    QVERIFY(planner.followTrack({replacement}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(places.places().size(), 3);
    QVERIFY(!places.waypointDismissed(1));
    QVERIFY(!places.m_announcementStates.contains(waypointKey));
}

void MapViewTest::distinguishesWaypointRecalculationFromNewRoute()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);

    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double longitude : {0.0, 0.005, 0.01}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Lifecycle waypoint");
    waypoint->position = {0, 0.005};
    document->points.append(waypoint);
    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    const auto report = [&](double longitude, int seconds) {
        QGeoPositionInfo fix({0, longitude}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        planner.updatePosition(fix);
    };
    const auto said = [&](const QString &text) {
        return std::any_of(speech.cbegin(), speech.cend(), [&](const auto &row) {
            return row.first().toString().contains(text);
        });
    };
    const auto key = QString::number(int(RoutePlaces::Waypoint)) + QStringLiteral("/index/0");
    report(0.001, 1);
    QVERIFY(said(QStringLiteral("Approaching Lifecycle waypoint")));
    QCOMPARE(places.m_announcementStates.value(key), 1);
    QCOMPARE(places.places().size(), 1);
    places.dismiss(0);
    QVERIFY(places.places().isEmpty());

    // Android's ANNOUNCE_WPT listener recalculates the waypoint list,
    // restoring its wrapper, but does not clear locationPointsStates.
    places.setAnnounceWaypoints(false);
    QCOMPARE(places.places().size(), 1);
    QCOMPARE(places.m_announcementStates.value(key), 1);
    places.setAnnounceWaypoints(true);
    speech.clear();
    report(0.0045, 2);
    QVERIFY(said(QStringLiteral("reached Lifecycle waypoint")));
    QVERIFY(!said(QStringLiteral("Approaching Lifecycle waypoint")));
    QCOMPARE(places.m_announcementStates.value(key), 2);

    // A successful route result invokes Android setNewRoute/setLocationPoints:
    // it restores a removed wrapper AND resets point announcement state.
    places.dismiss(0);
    QVERIFY(places.places().isEmpty());
    QSignalSpy successes(&planner, &RoutePlanner::routeCalculationSucceeded);
    QSignalSpy routes(&planner, &RoutePlanner::routeChanged);
    bool restoredAtSuccess = false;
    bool clearedAtSuccess = false;
    connect(&planner, &RoutePlanner::routeCalculationSucceeded, &places, [&] {
        restoredAtSuccess = places.places().size() == 1;
        clearedAtSuccess = !places.m_announcementStates.contains(key);
    });
    const auto original = planner.points();
    planner.setRouteRecalculationDistance(20);
    QGeoPositionInfo offRoute({0.00035, 0}, QDateTime::fromSecsSinceEpoch(3, QTimeZone::UTC));
    offRoute.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    speech.clear();
    planner.updatePosition(offRoute);
    QVERIFY(planner.m_rerouting);
    QTRY_VERIFY_WITH_TIMEOUT(!planner.m_rerouting, 15000);
    QCOMPARE(successes.size(), 1);
    QCOMPARE(routes.size(), 1);
    QVERIFY(planner.m_route.error.isEmpty());
    QVERIFY(planner.guiding());
    QVERIFY(planner.points().size() >= 2);
    QCOMPARE(planner.points().first(), QPointF(0, 0.00035));
    QCOMPARE(planner.points().last(), original.last());
    QCOMPARE(places.places().size(), 1);
    QVERIFY(restoredAtSuccess);
    QVERIFY(clearedAtSuccess);
    QVERIFY(said(QStringLiteral("Approaching Lifecycle waypoint")));
    QVERIFY(!said(QStringLiteral("reached Lifecycle waypoint")));
    QCOMPARE(places.m_announcementStates.value(key), 1);
}

void MapViewTest::announcesEqualWaypointOccurrences()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);

    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double longitude : {0.0, 0.005, 0.01}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    for (int i = 0; i < 2; ++i) {
        auto waypoint = std::make_shared<Document::WptPt>();
        waypoint->name = QStringLiteral("Rest");
        waypoint->position = {0, 0.005};
        document->points.append(waypoint);
    }

    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(places.places().size(), 2);
    planner.startGuidance();
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    QSignalSpy cues(&planner, &RoutePlanner::playPointCue);
    const auto report = [&](double longitude, int seconds) {
        QGeoPositionInfo fix({0, longitude}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        planner.updatePosition(fix);
    };
    const auto said = [&](const QString &text) {
        return std::any_of(speech.cbegin(), speech.cend(), [&](const auto &row) {
            return row.first().toString().contains(text);
        });
    };
    report(0.001, 1);
    QVERIFY(said(QStringLiteral("Approaching Rest")));
    QVERIFY(!said(QStringLiteral("reached Rest")));
    QCOMPARE(cues.size(), 1);
    speech.clear();
    cues.clear();
    report(0.0045, 2);
    QVERIFY(said(QStringLiteral("reached Rest, Rest")));
    QCOMPARE(cues.size(), 1);
    speech.clear();
    report(0.0046, 3);
    QVERIFY(!said(QStringLiteral("Rest")));
}

void MapViewTest::preservesWaypointDismissalOnUnchangedVisibility()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);

    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double longitude : {0.0, 0.01}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Rest");
    waypoint->position = {0, 0.005};
    document->points.append(waypoint);

    places.setShowWaypoints(true);
    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(places.places().size(), 1);
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Rest"));
    places.dismiss(0);
    QVERIFY(places.places().isEmpty());
    QSignalSpy options(&places, &RoutePlaces::optionsChanged);
    places.setShowWaypoints(true);
    QVERIFY(places.places().isEmpty());
    QCOMPARE(options.size(), 0);
    places.setShowWaypoints(false);
    places.setShowWaypoints(true);
    QCOMPARE(places.places().size(), 1);
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Rest"));
}

void MapViewTest::preservesFavoriteDismissalOnUnchangedVisibility()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);
    places.setShowFavorites(true);
    QVERIFY(favorites.add(QStringLiteral("Cafe"), {}, {0.005, -0.0001}));

    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double longitude : {0.0, 0.01}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(places.places().size(), 1);
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Cafe"));
    places.dismiss(0);
    QVERIFY(places.places().isEmpty());
    QSignalSpy options(&places, &RoutePlaces::optionsChanged);
    places.setShowFavorites(true);
    QVERIFY(places.places().isEmpty());
    QCOMPARE(options.size(), 0);
    places.setShowFavorites(false);
    places.setShowFavorites(true);
    QCOMPARE(places.places().size(), 1);
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Cafe"));
}

void MapViewTest::restoresDismissedWaypointOnIdenticalReroute()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);
    places.setShowFavorites(true);
    QVERIFY(favorites.add(QStringLiteral("Cafe"), {}, {0.005, -0.0001}));

    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double longitude : {0.0, 0.01, 0.02}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Rest");
    waypoint->position = {0.001, 0.005};
    document->points.append(waypoint);

    // The planner can disappear before its observer. Its last route and
    // published matches must not survive into the next planner.
    {
        RoutePlaces observer(settings, profiles, favorites);
        auto transient = std::make_unique<RoutePlanner>();
        transient->setSettings(settings);
        observer.setPlanner(transient.get());
        QVERIFY(transient->followTrack({document}, {}));
        QTRY_COMPARE(transient->state(), RoutePlanner::Ready);
        QVERIFY(!observer.places().isEmpty());
        // Exercise the actual published alarm, not only dismissal storage.
        transient->m_route.alarms = {{RouteProvider::AlarmType::Stop, 1, 1}};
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
        const auto originalPoints = transient->m_route.points;
        const auto originalRoute = observer.m_route;
        transient->m_route.points = {{0, 0}, {0.001, 0}, {0.0015, 0}, {0.0025, 0},
                                     {0.003, 0}, {0.0032, 0}, {0.0035, 0}};
        observer.m_route = transient->m_route.points;
        transient->m_route.alarms = {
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
        transient->m_route.points = originalPoints;
        observer.m_route = originalRoute;

        // Show and speak are independent profile preferences; railway is
        // included even when all other alarm categories are disabled.
        transient->m_route.alarms = {{AlarmType::SpeedCamera, 1, 1},
                                    {AlarmType::PedestrianCrossing, 1, 1},
                                    {AlarmType::Tunnel, 1, 1},
                                    {AlarmType::Stop, 1, 1},
                                    {AlarmType::RailwayCrossing, 1, 1}};
        for (const auto warning : {RoutePlanner::Cameras, RoutePlanner::Pedestrians,
                                   RoutePlanner::Tunnels, RoutePlanner::TrafficWarnings})
            transient->setSpokenWarning(warning, false);
        for (const auto category : {RoutePlaces::Cameras, RoutePlaces::Pedestrians,
                                    RoutePlaces::Tunnels, RoutePlaces::Traffic})
            QVERIFY(observer.setVisibleAlarmType(category, false));
        const auto countAlarms = [&observer] {
            int count = 0;
            for (const auto &row : observer.places())
                count += row.toMap().value(QStringLiteral("alarm")).toBool();
            return count;
        };
        observer.publish();
        QCOMPARE(countAlarms(), 1);
        QVERIFY(observer.setVisibleAlarmType(RoutePlaces::Cameras, true));
        QCOMPARE(countAlarms(), 2);
        transient->setSpokenWarning(RoutePlanner::Pedestrians, true);
        QCOMPARE(countAlarms(), 3);
        transient->setSpokenWarning(RoutePlanner::Pedestrians, false);
        QCOMPARE(countAlarms(), 2);
        QVERIFY(!observer.setVisibleAlarmType(static_cast<RoutePlaces::VisibleAlarm>(3), true));
        QCOMPARE(countAlarms(), 2);
        RoutePlaces restored(settings, profiles, favorites);
        QCOMPARE(restored.visibleAlarmTypes(), int(RoutePlaces::Cameras));
        profiles.setActive(QStringLiteral("car"));
        QCOMPARE(restored.visibleAlarmTypes(), int(RoutePlaces::Traffic | RoutePlaces::Pedestrians | RoutePlaces::Tunnels));
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(restored.visibleAlarmTypes(), int(RoutePlaces::Cameras));
        const QString invalidSettingsPath = directory.filePath(QStringLiteral("not-a-directory/settings.ini"));
        QFile blockingFile(directory.filePath(QStringLiteral("not-a-directory")));
        QVERIFY(blockingFile.open(QIODevice::WriteOnly));
        blockingFile.close();
        QSettings failingSettings(invalidSettingsPath, QSettings::IniFormat);
        ApplicationProfiles failingProfiles(failingSettings);
        RoutePlaces failing(failingSettings, failingProfiles, favorites);
        const int beforeFailure = failing.visibleAlarmTypes();
        QSignalSpy failureSignals(&failing, &RoutePlaces::optionsChanged);
        QVERIFY(!failing.setVisibleAlarmType(RoutePlaces::Cameras, true));
        QCOMPARE(failing.visibleAlarmTypes(), beforeFailure);
        QCOMPARE(failureSignals.count(), 0);
        transient->m_route.alarms.clear();
        observer.publish();
        // A replaced planner must no longer change the current observer.
        auto stalePlanner = std::make_unique<RoutePlanner>();
        stalePlanner->setSettings(settings);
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
        replacement.setSettings(settings);
        observer.setPlanner(&replacement);
        QVERIFY(replacement.followTrack({document}, {}));
        QTRY_COMPARE(replacement.state(), RoutePlanner::Ready);
        QVERIFY(!observer.places().isEmpty());
    }

    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    const auto original = planner.points();
    QCOMPARE(original.size(), 3);
    QCOMPARE(places.places().size(), 2);
    // Out-of-range dismissal must leave both the published list and
    // dismissal state unchanged, including the first index past the end.
    const auto beforeInvalidDismiss = places.places();
    places.dismiss(-1);
    places.dismiss(beforeInvalidDismiss.size());
    QCOMPARE(places.places(), beforeInvalidDismiss);
    QVERIFY(places.m_dismissed.isEmpty());
    places.dismiss(1);
    places.dismiss(0);
    QVERIFY(places.places().isEmpty());
    QVERIFY(places.waypointDismissed(0));
    const auto occurrenceKey = QString::number(int(RoutePlaces::Waypoint)) + QStringLiteral("/index/0");
    // Include kinds for which this fixture has no map-backed result. Their
    // dismissals must follow the same accepted-route lifecycle.
    places.m_dismissed.append({{QStringLiteral("POI"), {}, {0.005, 0}}, RoutePlaces::Poi, -1});
    places.m_dismissed.append({{QStringLiteral("Alarm"), {}, {0.005, 0}}, RoutePlaces::Alarm, 0});
    QCOMPARE(places.m_dismissed.size(), 4);

    planner.refreshUnits();
    QVERIFY(places.places().isEmpty());
    QSignalSpy successes(&planner, &RoutePlanner::routeCalculationSucceeded);
    places.m_announcementStates.insert(QStringLiteral("prior waypoint"), 1);
    places.m_announcementStates.insert(occurrenceKey, 1);
    auto failed = planner.m_route;
    failed.error = QStringLiteral("Synthetic routing failure");
    planner.m_rerouting = true;
    planner.m_requestedStopOffset = planner.m_passedStops;
    planner.finishReroute(failed);
    QCOMPARE(successes.size(), 0);
    QCOMPARE(planner.points(), original);
    QVERIFY(places.places().isEmpty());
    QCOMPARE(places.m_dismissed.size(), 4);
    QCOMPARE(places.m_announcementStates.value(QStringLiteral("prior waypoint")), 1);
    QCOMPARE(places.m_announcementStates.value(occurrenceKey), 1);
    QVERIFY(places.waypointDismissed(0));

    planner.m_rerouting = true;
    planner.m_requestedStopOffset = planner.m_passedStops + 1;
    planner.finishReroute(planner.m_route);
    QCOMPARE(successes.size(), 0);
    QCOMPARE(planner.points(), original);
    QVERIFY(places.places().isEmpty());
    QCOMPARE(places.m_dismissed.size(), 4);
    QCOMPARE(places.m_announcementStates.value(QStringLiteral("prior waypoint")), 1);
    QCOMPARE(places.m_announcementStates.value(occurrenceKey), 1);
    QVERIFY(places.waypointDismissed(0));

    planner.setRouteRecalculationDistance(20);
    planner.startGuidance();
    QGeoPositionInfo offRoute({0.00035, 0}, QDateTime::currentDateTimeUtc());
    offRoute.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    const QGeoCoordinate first(original.first().y(), original.first().x());
    QVERIFY(offRoute.coordinate().distanceTo(first) > 20);
    QVERIFY(offRoute.coordinate().distanceTo(first) < 60);
    QSignalSpy routes(&planner, &RoutePlanner::routeChanged);
    planner.updatePosition(offRoute);
    QVERIFY(planner.m_rerouting);
    QTRY_VERIFY_WITH_TIMEOUT(!planner.m_rerouting, 15000);
    QCOMPARE(routes.size(), 1);
    QCOMPARE(successes.size(), 1);
    QVERIFY(planner.m_route.error.isEmpty());
    QVERIFY(planner.guiding());
    QCOMPARE(planner.points(), original);
    QVERIFY(places.m_dismissed.isEmpty());
    QCOMPARE(places.places().size(), 2);
    QStringList restoredTitles;
    for (const auto &place : places.places())
        restoredTitles.append(place.toMap().value(QStringLiteral("title")).toString());
    QVERIFY(restoredTitles.contains(QStringLiteral("Rest")));
    QVERIFY(restoredTitles.contains(QStringLiteral("Cafe")));
    QVERIFY(places.m_announcementStates.isEmpty());
    QVERIFY(!places.waypointDismissed(0));
    places.dismiss(1);
    places.dismiss(0);
    QVERIFY(places.places().isEmpty());

    // An observer of the accepted route may immediately dismiss the restored waypoint.
    int observed = 0;
    int dismissedOnChange = 0;
    int acceptedAtDismissal = -1;
    const auto successesBeforeFollow = successes.size();
    QObject followObserver;
    const auto connection = connect(&planner, &RoutePlanner::routeChanged, &followObserver, [&] {
        ++observed;
        if (!places.places().isEmpty()) {
            ++dismissedOnChange;
            acceptedAtDismissal = successes.size();
            places.dismiss(1);
            places.dismiss(0);
        }
    });
    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(observed > 0);
    QCOMPARE(dismissedOnChange, 1);
    QCOMPARE(successes.size(), successesBeforeFollow + 1);
    QCOMPARE(acceptedAtDismissal, successesBeforeFollow + 1);
    QVERIFY(places.places().isEmpty());
    disconnect(connection);

    // The same ordering must hold for an accepted navigation reroute.
    int rerouteObserved = 0;
    int rerouteDismissed = 0;
    int acceptedAtRerouteDismissal = -1;
    const auto successesBeforeReroute = successes.size();
    QObject rerouteObserver;
    const auto rerouteConnection = connect(&planner, &RoutePlanner::routeChanged, &rerouteObserver, [&] {
        ++rerouteObserved;
        if (!places.places().isEmpty()) {
            ++rerouteDismissed;
            acceptedAtRerouteDismissal = successes.size();
            places.dismiss(1);
            places.dismiss(0);
        }
    });
    planner.m_rerouting = true;
    planner.m_requestedStopOffset = planner.m_passedStops;
    planner.finishReroute(planner.m_route);
    QCOMPARE(rerouteObserved, 1);
    QCOMPARE(rerouteDismissed, 1);
    QCOMPARE(successes.size(), successesBeforeReroute + 1);
    QCOMPARE(acceptedAtRerouteDismissal, successesBeforeReroute + 1);
    QVERIFY(places.places().isEmpty());
    disconnect(rerouteConnection);

    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(places.places().size(), 2);
}

void MapViewTest::recognizesRouteAlarms()
{
    using RouteProvider::AlarmType;
    using RouteProvider::pointAlarm;
    QVERIFY(pointAlarm("highway", "speed_camera") == AlarmType::SpeedCamera);
    QVERIFY(pointAlarm("highway", "stop") == AlarmType::Stop);
    QVERIFY(pointAlarm("enforcement", "traffic_signals") == AlarmType::RedLightCamera);
    QVERIFY(pointAlarm("barrier", "toll_booth") == AlarmType::TollBooth);
    QVERIFY(pointAlarm("barrier", "border_control") == AlarmType::BorderControl);
    QVERIFY(pointAlarm("traffic_calming", "hump") == AlarmType::TrafficCalming);
    QVERIFY(pointAlarm("hazard", "animal_crossing") == AlarmType::Hazard);
    QVERIFY(pointAlarm("railway", "level_crossing") == AlarmType::RailwayCrossing);
    QVERIFY(pointAlarm("crossing", "uncontrolled") == AlarmType::PedestrianCrossing);
    QVERIFY(!pointAlarm("railway", "crossing"));
    QVERIFY(!pointAlarm("traffic_calming", "island"));
    QVERIFY(!pointAlarm("traffic_calming", "choked_island"));
    QVERIFY(!pointAlarm("traffic_calming", "painted_island"));
    QVERIFY(!RouteProvider::alarmName(AlarmType::Tunnel).isEmpty());
}

void MapViewTest::announcesWaypointAtWgs84Threshold()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);
    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double latitude : {0.0, 0.001, 0.011, 0.012}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {latitude, 0};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Threshold waypoint");
    waypoint->position = {0.0115, 0};
    document->points.append(waypoint);
    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    // Choose a speed whose approach radius lies strictly between the two
    // rounded edge distances, independently of profile arrival settings.
    double low = 0, high = 100;
    for (int i = 0; i < 50; ++i) {
        const double middle = (low + high) / 2;
        if (planner.pointAnnouncementRadius(middle, 60) < 1109)
            low = middle;
        else
            high = middle;
    }
    QVERIFY(planner.pointAnnouncementRadius(high, 60) > 1106);
    QVERIFY(planner.pointAnnouncementRadius(high, 60) < 1112);
    QGeoPositionInfo fix({0.001, 0}, QDateTime::fromSecsSinceEpoch(1, QTimeZone::UTC));
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, high);
    planner.updatePosition(fix);
    const auto containsWaypoint = [&] {
        return std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Threshold waypoint"));
        });
    };
    QVERIFY(containsWaypoint());
}

void MapViewTest::announcesSparseWaypointAtDeviationBoundary()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(QStringLiteral("car"));
    places.setPlanner(&planner);

    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    const QGeoCoordinate origin(0, 0);
    const auto along = [&](double distance) { return origin.atDistanceAndAzimuth(distance, 90); };
    for (double distance : {0.0, 2224.0, 3000.0}) {
        const auto coordinate = along(distance);
        auto point = std::make_shared<Document::WptPt>();
        point->position = {coordinate.latitude(), coordinate.longitude()};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    const auto coordinate = along(1800).atDistanceAndAzimuth(50, 0);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Sparse waypoint");
    waypoint->position = {coordinate.latitude(), coordinate.longitude()};
    document->points.append(waypoint);

    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    const auto matches = RouteProximity::find(planner.points(),
        {{waypoint->name, {}, {coordinate.longitude(), coordinate.latitude()}}}, 100);
    QCOMPARE(matches.size(), 1);
    QCOMPARE(matches.first().routeIndex, 1);
    const double deviation = matches.first().deviation;
    QVERIFY(deviation > 40);
    const double radius = planner.pointAnnouncementRadius(10, 60);
    const double before = 2224 - radius - deviation - 20;
    const double crossing = 2224 - radius - deviation / 2;
    QVERIFY(before > 0);
    QVERIFY(crossing < 1800);
    const double rawDistance = along(crossing).distanceTo(along(2224));
    QVERIFY(rawDistance > radius + 10);
    QVERIFY(rawDistance - deviation < radius - 10);

    planner.startGuidance();
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    const auto report = [&](double distance, int seconds) {
        QGeoPositionInfo fix(along(distance), QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        planner.updatePosition(fix);
    };
    const auto announced = [&] {
        return std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Approaching Sparse waypoint"));
        });
    };
    report(before, 20);
    QCOMPARE(planner.routeEdge(), 0);
    QVERIFY(!announced());
    report(crossing, 21);
    QVERIFY(announced());
    speech.clear();
    report(crossing + 1, 22);
    QVERIFY(!announced());
}

void MapViewTest::announcesWaypointAfterPassingItsPositionOnSparseEdge()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);
    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double longitude : {0.0, 0.02, 0.04}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Long edge");
    waypoint->position = {0, 0.006};
    document->points.append(waypoint);
    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    const auto matches = RouteProximity::find(planner.points(),
        {{waypoint->name, {}, {0.006, 0}}}, 100);
    QCOMPARE(matches.size(), 1);
    QCOMPARE(matches.first().routeIndex, 1);
    planner.startGuidance();
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    const auto report = [&](double longitude, int seconds) {
        QGeoPositionInfo fix({0, longitude}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        planner.updatePosition(fix);
    };
    const auto containsWaypoint = [&] {
        return std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Long edge"));
        });
    };
    // Android associates this waypoint with the end of edge 0, route index 1
    // (longitude .020), not the waypoint's projected longitude .006.
    // Its announcement calculation asks for index 0 while currentRoute is 1:
    // the indexed remainder is zero, so distance is to node 1, less deviation.
    // At these fixes that is approximately 1668, 556, 545 and 111 metres.
    report(0.005, 1);
    QCOMPARE(planner.measuredRouteNode(), 1);
    QVERIFY(!containsWaypoint());
    report(0.015, 2);
    QVERIFY(containsWaypoint());
    QVERIFY(speech.last().first().toString().contains(QStringLiteral("Approaching Long edge")));
    speech.clear();
    report(0.0151, 3);
    QVERIFY(!containsWaypoint());
    report(0.019, 4);
    QVERIFY(containsWaypoint());
    QVERIFY(speech.last().first().toString().contains(QStringLiteral("reached Long edge")));
}

void MapViewTest::delaysWaypointOutsideScanRange()
{
    using Document = OsmAnd::GpxDocument;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    RoutePlanner planner;
    planner.setSettings(settings);
    places.setPlanner(&planner);

    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    for (double longitude : {0.0, 0.001, 0.021, 0.04}) {
        auto point = std::make_shared<Document::WptPt>();
        point->position = {0, longitude};
        segment->points.append(point);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    auto waypoint = std::make_shared<Document::WptPt>();
    waypoint->name = QStringLiteral("Beyond scan");
    waypoint->position = {0, 0.002};
    document->points.append(waypoint);

    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    const auto report = [&](double longitude, int seconds) {
        QGeoPositionInfo fix({0, longitude}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        planner.updatePosition(fix);
    };
    const auto containsWaypoint = [&] {
        return std::any_of(speech.cbegin(), speech.cend(), [](const auto &row) {
            return row.first().toString().contains(QStringLiteral("Beyond scan"));
        });
    };

    // On the preceding edge the matched endpoint lies beyond the scan range,
    // even though the next route node is close enough for an approach cue.
    report(0.0005, 1);
    QVERIFY(!containsWaypoint());
    // The scan admits the waypoint on its matched edge, but the distance to
    // the end node still controls when the cue plays.
    report(0.0012, 2);
    QVERIFY(!containsWaypoint());
    report(0.019, 3);
    QVERIFY(containsWaypoint());
}

void MapViewTest::findsFavoritesNearRoute()
{
    // At the equator the two distance models round to different metres.
    // The scan adds each rounded edge, so the difference accumulates across
    // densely sampled GPX tracks and can cross an announcement threshold.
    const QGeoCoordinate edgeStart(0, 0), edgeEnd(0, 0.001);
    QCOMPARE(qRound(RouteProjection::androidDistance(edgeStart, edgeEnd)), 111);
    QCOMPARE(qRound(edgeStart.distanceTo(edgeEnd)), 111);
    const QGeoCoordinate north(0.001, 0);
    QCOMPARE(qRound(RouteProjection::androidDistance(edgeStart, north)), 111);
    QCOMPARE(qRound(edgeStart.distanceTo(north)), 111);
    const QGeoCoordinate longNorth(0.01, 0);
    QCOMPARE(qRound(RouteProjection::androidDistance(edgeStart, longNorth)), 1106);
    QCOMPARE(qRound(edgeStart.distanceTo(longNorth)), 1112);
    QCOMPARE(RouteProjection::androidDistance(edgeStart, edgeStart), 0.0f);
    const QList<QPointF> route{{0, 0}, {0.01, 0}, {0.02, 0}};
    const QList<RouteProximity::Place> places{
        {QStringLiteral("Second"), {}, {0.015, 0.0001}},
        {QStringLiteral("Far away"), {}, {0.005, 0.01}},
        {QStringLiteral("First right"), {}, {0.005, -0.0002}},
        {QStringLiteral("First left"), {}, {0.004, 0.0003}},
        {QStringLiteral("Invalid"), {}, {0.005, 100}},
    };
    const auto matches = RouteProximity::find(route, places, 50);
    QCOMPARE(matches.size(), 3);
    QCOMPARE(matches.at(0).place.title, QStringLiteral("First right"));
    QCOMPARE(matches.at(0).routeIndex, 1);
    QVERIFY(matches.at(0).right);
    QVERIFY(qAbs(matches.at(0).deviation - 22.2) < 0.5);
    QCOMPARE(matches.at(1).place.title, QStringLiteral("First left"));
    QCOMPARE(matches.at(1).routeIndex, matches.at(0).routeIndex);
    QVERIFY(static_cast<float>(matches.at(0).deviation)
            < static_cast<float>(matches.at(1).deviation));
    QVERIFY(!matches.at(1).right);
    QCOMPARE(matches.at(2).routeIndex, 2);
    QVERIFY(RouteProximity::find(route, places, -1).isEmpty());

    const QList<QPointF> dateline{{179.99, 0}, {-179.99, 0}};
    const auto crossing = RouteProximity::find(
        dateline, {{QStringLiteral("Dateline"), {}, {179.999, -0.0002}}}, 50);
    QCOMPARE(crossing.size(), 1);
    QVERIFY(crossing.first().right);
    QVERIFY(qAbs(crossing.first().deviation - 22.2) < 0.5);

    // Distances differ as doubles but collapse to the same Android float.
    // Stable ordering must retain input order rather than reorder the pair.
    const QList<RouteProximity::Place> roundedPair{
        {QStringLiteral("Slightly farther"), {}, {0.005, 0.000200000001}},
        {QStringLiteral("Slightly nearer"), {}, {0.005, 0.0002}},
    };
    const auto rounded = RouteProximity::find({{0, 0}, {0.01, 0}}, roundedPair, 50);
    QCOMPARE(rounded.size(), 2);
    QCOMPARE(static_cast<float>(rounded.at(0).deviation), static_cast<float>(rounded.at(1).deviation));
    QCOMPARE(rounded.at(0).place.title, QStringLiteral("Slightly farther"));
    QCOMPARE(rounded.at(1).place.title, QStringLiteral("Slightly nearer"));

    // Both positions project onto the equatorial edge. Android's MapUtils
    // distance is a double, but WaypointHelper stores it in a float before
    // stable sorting. A double comparator would reverse this real pair.
    constexpr double earthRadius = 6'372'800.0;
    const auto androidDistance = [](double latitude) {
        return 2 * earthRadius * std::asin(std::sin(qDegreesToRadians(latitude) / 2));
    };
    const double farther = androidDistance(0.000200000001);
    const double nearer = androidDistance(0.0002);
    QVERIFY(farther > nearer);
    QCOMPARE(static_cast<float>(farther), static_cast<float>(nearer));
    QCOMPARE(rounded.at(0).deviation, double(static_cast<float>(farther)));
    QCOMPARE(rounded.at(1).deviation, double(static_cast<float>(nearer)));

    QTemporaryDir orderDir;
    QVERIFY(orderDir.isValid());
    QSettings orderSettings(orderDir.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites orderFavorites(orderDir.filePath(QStringLiteral("favorites.gpx")));
    ApplicationProfiles orderProfiles(orderSettings);
    RoutePlaces orderPlaces(orderSettings, orderProfiles, orderFavorites);
    orderPlaces.m_matches = rounded;
    orderPlaces.publish();
    QCOMPARE(orderPlaces.places().size(), 2);
    QCOMPARE(orderPlaces.places().at(0).toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Slightly farther"));
    QCOMPARE(orderPlaces.places().at(1).toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Slightly nearer"));

    // The radius check uses the rounded distance, not the original double.
    constexpr double androidMetresPerDegree = 6'372'800.0 * qDegreesToRadians(1.0);
    const auto exact = 0.0002 * androidMetresPerDegree;
    const auto roundedDistance = double(static_cast<float>(exact));
    QVERIFY(exact != roundedDistance);
    const auto boundary = (exact + roundedDistance) / 2;
    const auto boundaryMatches = RouteProximity::find({{0, 0}, {0.01, 0}},
        {{QStringLiteral("Boundary"), {}, {0.005, 0.0002}}}, boundary);
    QVERIFY((exact <= boundary) != (roundedDistance <= boundary));
    QCOMPARE(!boundaryMatches.isEmpty(), roundedDistance <= boundary);

    // Two nearly equidistant parallel legs exercise Android's running-float
    // comparison rather than a double-precision minimum.
    const QList<QPointF> closeLegs{{0, 0}, {0.01, 0}, {0.01, 0.0004}, {0, 0.0004}};
    const auto middle = RouteProximity::find(closeLegs,
        {{QStringLiteral("Middle"), {}, {0.005, 0.000200000001}}}, 50);
    QCOMPARE(middle.size(), 1);
    const double firstDistance = 0.000200000001 * androidMetresPerDegree;
    const double lastDistance = (0.0004 - 0.000200000001) * androidMetresPerDegree;
    QVERIFY(lastDistance < firstDistance);
    QVERIFY(lastDistance >= double(static_cast<float>(firstDistance)));
    QCOMPARE(middle.first().routeIndex, 1);

    // At this latitude Qt reports less than 500 m, while Android's radius
    // puts the waypoint just outside the corridor.
    constexpr double outsideLatitude = 0.0044965;
    QVERIFY(QGeoCoordinate(outsideLatitude, 0.005).distanceTo({0, 0.005}) < 500);
    const QList<QPointF> radiusRoute{{0, 0}, {0.01, 0}};
    QVERIFY(RouteProximity::find(radiusRoute,
        {{QStringLiteral("Outside"), {}, {0.005, outsideLatitude}}}, 500).isEmpty());
    QCOMPARE(RouteProximity::find(radiusRoute,
        {{QStringLiteral("Inside"), {}, {0.005, 0.0044952}}}, 500).size(), 1);
}

void MapViewTest::handlesDegenerateRouteLegs()
{
    const QList<QPointF> route{{10, 20}, {10, 20}, {10, 20.005}};
    const QList<RouteProximity::Place> places{
        {QStringLiteral("Repeated vertex"), {}, {10, 20}},
        {QStringLiteral("Later leg"), {}, {10, 20.0025}},
    };

    const auto matches = RouteProximity::find(route, places, 1);
    QCOMPARE(matches.size(), 2);
    QCOMPARE(matches.at(0).place.title, QStringLiteral("Repeated vertex"));
    QCOMPARE(matches.at(0).routeIndex, 1);
    QCOMPARE(matches.at(0).deviation, 0.0);
    QVERIFY(!matches.at(0).right);
    QCOMPARE(matches.at(1).place.title, QStringLiteral("Later leg"));
    QCOMPARE(matches.at(1).routeIndex, 2);
    QCOMPARE(matches.at(1).deviation, 0.0);
    QVERIFY(!matches.at(1).right);

    QVERIFY(RouteProximity::find({{10, 20}}, places, 1).isEmpty());
    QVERIFY(RouteProximity::find(route, places, std::numeric_limits<double>::quiet_NaN()).isEmpty());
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
    const auto tap = [window, touch](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QVERIFY(!window->grabWindow().isNull());
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    tap(item("routeOptions"));
    continueToRouteOptions(window, touch);
    QTRY_VERIFY(item("showAlongRoute") && item("showAlongRoute")->isVisible());
    waitForLayers(window);
    tap(item("showAlongRoute"));
    QTRY_VERIFY(item("showFavoritesAlongRoute") && item("showFavoritesAlongRoute")->isVisible());
    waitForLayers(window);
    QTRY_VERIFY(item("showAlarmsAlongRoute") && item("showAlarmsAlongRoute")->isVisible());
    tap(item("showAlarmsAlongRoute"));
    QTRY_VERIFY(places.showAlarms());
    QTRY_VERIFY(item("visibleRouteAlarm-cameras") && item("visibleRouteAlarm-cameras")->isVisible());
    auto *page = item("routePlacesPage");
    QVERIFY(page);
    auto *flickable = page->property("flickable").value<QQuickItem *>();
    QVERIFY(flickable);
    const auto positionOption = [flickable](QQuickItem *control) {
        auto *content = flickable->property("contentItem").value<QQuickItem *>();
        const qreal origin = flickable->property("originY").toReal();
        const qreal overflow = qMax(0.0, flickable->property("contentHeight").toReal() - flickable->height());
        const qreal target = control->mapToItem(content, QPointF()).y();
        flickable->setProperty("contentY", qBound(origin, target - flickable->height() / 2, origin + overflow));
        QTest::qWait(250);
    };
    QVERIFY(!(places.visibleAlarmTypes() & RoutePlaces::Cameras));
    positionOption(item("visibleRouteAlarm-cameras"));
    tap(item("visibleRouteAlarm-cameras"));
    QTRY_VERIFY(places.visibleAlarmTypes() & RoutePlaces::Cameras);
    settings.sync();
    QSettings reloadedSettings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles reloadedProfiles(reloadedSettings);
    RoutePlaces reloaded(reloadedSettings, reloadedProfiles, favorites);
    QVERIFY(reloaded.visibleAlarmTypes() & RoutePlaces::Cameras);
    positionOption(item("visibleRouteAlarm-cameras"));
    tap(item("visibleRouteAlarm-cameras"));
    QTRY_VERIFY(!(places.visibleAlarmTypes() & RoutePlaces::Cameras));
    positionOption(item("showAlarmsAlongRoute"));
    tap(item("showAlarmsAlongRoute"));
    QTRY_VERIFY(!places.showAlarms());
    positionOption(item("showFavoritesAlongRoute"));
    tap(item("showFavoritesAlongRoute"));
    QTRY_VERIFY(places.showFavorites());
    QCOMPARE(places.places().size(), 1);
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Rest stop"));
    QTRY_VERIFY(item("routeFavorite-0") && item("routeFavorite-0")->isVisible());
    if (const auto output = qEnvironmentVariable("OSMLIN_TEST_SCREENSHOTS"); !output.isEmpty())
        QVERIFY(window->grabWindow().save(output + QStringLiteral("/phone-favorites-along-route.png")));
    QTRY_VERIFY(item("dismissRouteFavorite-0") && item("dismissRouteFavorite-0")->isVisible());
    QTRY_VERIFY(item("dismissRouteFavorite-0")->width() > 0
                && item("dismissRouteFavorite-0")->height() > 0);
    tap(item("dismissRouteFavorite-0"));
    QTRY_VERIFY(places.places().isEmpty());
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
    tap(item("routePoiFilter"));
    QTRY_VERIFY(item("routePoiFilter-sustenance") && item("routePoiFilter-sustenance")->isVisible());
    tap(item("routePoiFilter-sustenance"));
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
        tap(item("showWaypointsAlongRoute"));
    QTRY_VERIFY(item("routeWaypoint-0") && item("routeWaypoint-0")->isVisible());
    QCOMPARE(places.places().first().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Track rest"));
    saveScreenshot(window, QStringLiteral("phone-waypoints-along-route.png"));
    QTRY_VERIFY(item("dismissRouteWaypoint-0") && item("dismissRouteWaypoint-0")->isVisible());
    tap(item("dismissRouteWaypoint-0"));
    QTRY_VERIFY(places.places().isEmpty());
}
