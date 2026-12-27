#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "RoutePlacesTestSupport.h"

#include <OsmAndCore/GpxDocument.h>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace RoutePlacesTestSupport;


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
    appendEquatorialTrack(track, segment, {0.0, 0.01, 0.02});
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
    RoutePlacesFixture route(directory);
    route.setEquatorialTrack({0.0, 0.01, 0.02});
    for (const auto &description : {QStringLiteral("first"), QStringLiteral("first"), QStringLiteral("other")}) {
        auto point = std::make_shared<Document::WptPt>();
        point->name = QStringLiteral("Rest");
        point->description = description;
        point->comment = QString::number(route.document->points.size());
        point->position = {0.001, 0.005};
        route.document->points.append(point);
    }
    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    QCOMPARE(route.places.places().size(), 3);
    route.places.dismiss(1);
    QCOMPARE(route.places.places().size(), 2);
    QCOMPARE(route.places.places().at(0).toMap().value(QStringLiteral("description")).toString(), QStringLiteral("first"));
    QCOMPARE(route.places.places().at(1).toMap().value(QStringLiteral("description")).toString(), QStringLiteral("other"));
    QVERIFY(!route.places.waypointDismissed(0));
    QVERIFY(route.places.waypointDismissed(1));
    // Rejecting an empty track selection must not replace the active route
    // or restore its dismissed waypoint.
    const auto visibleBeforeRejection = route.places.places();
    const auto routeBeforeRejection = route.planner.points();
    QSignalSpy trackChanges(&route.planner, &RoutePlanner::trackChanged);
    QVERIFY(!route.planner.followTrack({std::make_shared<Document>()}, {}));
    QCOMPARE(route.planner.state(), RoutePlanner::Ready);
    QCOMPARE(route.planner.points(), routeBeforeRejection);
    QCOMPARE(route.places.places(), visibleBeforeRejection);
    QVERIFY(route.places.waypointDismissed(1));
    QVERIFY(trackChanges.isEmpty());
    route.places.rebuild();
    QCOMPARE(route.places.places().size(), 2);
    QVERIFY(!route.places.waypointDismissed(0));
    QVERIFY(route.places.waypointDismissed(1));
    // Match order may change independently of the source occurrence order.
    route.places.m_waypointMatches.swapItemsAt(0, 1);
    QVERIFY(route.places.waypointDismissed(0));
    QVERIFY(!route.places.waypointDismissed(1));
    route.places.publish();
    QCOMPARE(route.places.places().size(), 2);
    route.places.dismiss(0);
    QCOMPARE(route.places.places().size(), 1);
    QCOMPARE(route.places.places().first().toMap().value(QStringLiteral("description")).toString(), QStringLiteral("other"));
    const auto reverseKey = QString::number(int(RoutePlaces::Waypoint)) + QStringLiteral("/index/1");
    route.places.m_announcementStates.insert(reverseKey, 1);
    route.planner.reverse();
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    QCOMPARE(route.places.places().size(), 3);
    QVERIFY(!route.places.waypointDismissed(1));
    QVERIFY(!route.places.m_announcementStates.contains(reverseKey));
    route.places.dismiss(1);
    route.places.m_announcementStates.insert(reverseKey, 1);
    const auto savedPoints = route.segment->points;
    route.segment->points.clear();
    route.planner.reverse();
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Failed);
    QVERIFY(std::any_of(route.places.m_dismissed.cbegin(), route.places.m_dismissed.cend(), [](const auto &place) {
        return place.kind == RoutePlaces::Waypoint && place.waypointOccurrence == 1;
    }));
    QCOMPARE(route.places.m_announcementStates.value(reverseKey), 1);
    route.segment->points = savedPoints;
    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    QCOMPARE(route.places.places().size(), 3);
    route.places.dismiss(0);
    QCOMPARE(route.places.places().size(), 2);
    route.places.setShowWaypoints(false);
    route.places.setShowWaypoints(true);
    QCOMPARE(route.places.places().size(), 3);
    route.places.dismiss(1);
    const auto waypointKey = QString::number(int(RoutePlaces::Waypoint)) + QStringLiteral("/index/1");
    route.places.m_announcementStates.insert(waypointKey, 1);
    auto replacement = std::make_shared<Document>();
    replacement->tracks = route.document->tracks;
    replacement->points = route.document->points;
    QVERIFY(route.planner.followTrack({replacement}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    QCOMPARE(route.places.places().size(), 3);
    QVERIFY(!route.places.waypointDismissed(1));
    QVERIFY(!route.places.m_announcementStates.contains(waypointKey));
}

void MapViewTest::restoresDismissedWaypointOnIdenticalReroute()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    QVERIFY(route.setCafeAndRestRoute());
    auto &places = route.places;
    auto &planner = route.planner;
    const auto &document = route.document;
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
    auto failed = planner.m_result.m_route;
    failed.error = QStringLiteral("Synthetic routing failure");
    planner.m_calculationLifecycle.reroute.m_active = true;
    planner.m_calculationLifecycle.reroute.m_requestedStops = planner.m_progressSession.passed();
    planner.finishReroute(failed);
    QCOMPARE(successes.size(), 0);
    QCOMPARE(planner.points(), original);
    QVERIFY(places.places().isEmpty());
    QCOMPARE(places.m_dismissed.size(), 4);
    QCOMPARE(places.m_announcementStates.value(QStringLiteral("prior waypoint")), 1);
    QCOMPARE(places.m_announcementStates.value(occurrenceKey), 1);
    QVERIFY(places.waypointDismissed(0));

    planner.m_calculationLifecycle.reroute.m_active = true;
    planner.m_calculationLifecycle.reroute.m_requestedStops = planner.m_progressSession.passed() + 1;
    planner.finishReroute(planner.m_result.m_route);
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
    QVERIFY(planner.m_calculationLifecycle.reroute.m_active);
    QTRY_VERIFY_WITH_TIMEOUT(!planner.m_calculationLifecycle.reroute.m_active, 15000);
    QCOMPARE(routes.size(), 1);
    QCOMPARE(successes.size(), 1);
    QVERIFY(planner.m_result.m_route.error.isEmpty());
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
    const auto successesBeforeFollow = successes.size();
    int observed = 0;
    int dismissedOnChange = 0;
    int acceptedAtDismissal = -1;
    QObject routeObserver;
    const auto connection = connect(&planner, &RoutePlanner::routeChanged, &routeObserver, [&] {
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

    // The same ordering must hold for an accepted navigation reroute.
    observed = 0;
    dismissedOnChange = 0;
    acceptedAtDismissal = -1;
    const auto successesBeforeReroute = successes.size();
    planner.m_calculationLifecycle.reroute.m_active = true;
    planner.m_calculationLifecycle.reroute.m_requestedStops = planner.m_progressSession.passed();
    planner.finishReroute(planner.m_result.m_route);
    QCOMPARE(observed, 1);
    QCOMPARE(dismissedOnChange, 1);
    QCOMPARE(successes.size(), successesBeforeReroute + 1);
    QCOMPARE(acceptedAtDismissal, successesBeforeReroute + 1);
    QVERIFY(places.places().isEmpty());
    disconnect(connection);

    QVERIFY(planner.followTrack({document}, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(places.places().size(), 2);
}
