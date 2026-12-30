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
#include "mapview/routing/PositionedOptionTouch.h"
#include "RoutePlacesTestSupport.h"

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

namespace {
bool spokeAbout(const QSignalSpy &speech, const QString &text)
{
    return std::any_of(speech.cbegin(), speech.cend(), [&](const auto &row) {
        return row.first().toString().contains(text);
    });
}

QStringList commandNames(const QSignalSpy &recorded)
{
    QStringList names;
    for (const auto &event : recorded)
        for (const auto &value : event.at(1).toList())
            names.append(value.toMap().value(QStringLiteral("name")).toString());
    return names;
}

QStringList pointCommandOrder(const QSignalSpy &recorded)
{
    QStringList result;
    for (const auto &name : commandNames(recorded)) {
        if (name == QLatin1String("and_arrive_waypoint")
            || name == QLatin1String("and_arrive_poi")
            || name == QLatin1String("and_arrive_favorite")
            || name == QLatin1String("reached_waypoint")
            || name == QLatin1String("reached_poi")
            || name == QLatin1String("reached_favorite"))
            result.append(name);
    }
    return result;
}
}

void MapViewTest::showsFollowedTrackWaypoints()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    RoutePlacesFixture route(directory);
    route.setEquatorialTrack({0.0, 0.001, 0.01, 0.02});
    route.addRestAndFarWaypoints();
    auto invalidWaypoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    invalidWaypoint->name = QStringLiteral("Invalid");
    invalidWaypoint->position = {0, std::numeric_limits<double>::quiet_NaN()};
    route.document->points.prepend(invalidWaypoint);
    QVERIFY(route.planner.followTrack({route.document}, {}));
    QTRY_COMPARE(route.planner.state(), RoutePlanner::Ready);
    QCOMPARE(route.places.places().size(), 1);
    QCOMPARE(route.places.places().first().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Rest"));
    QVERIFY(route.places.places().first().toMap().value(QStringLiteral("waypoint")).toBool());
    QCOMPARE(route.places.m_waypointMatches.first().place.occurrence, 1);
    route.places.dismiss(0);
    QVERIFY(route.places.places().isEmpty());
    QSignalSpy announcementOptions(&route.places, &RoutePlaces::optionsChanged);
    route.places.setAnnounceWaypoints(true);
    QVERIFY(route.places.places().isEmpty());
    QCOMPARE(announcementOptions.size(), 0);
    route.places.setAnnounceWaypoints(false);
    QCOMPARE(announcementOptions.size(), 1);
    QCOMPARE(route.places.places().size(), 1);
    route.places.dismiss(0);
    route.places.setAnnounceWaypoints(false);
    QVERIFY(route.places.places().isEmpty());
    route.places.setAnnounceWaypoints(true);
    QCOMPARE(route.places.places().size(), 1);
    route.places.setShowWaypoints(false);
    route.places.setAnnounceWaypoints(false);
    QVERIFY(route.places.places().isEmpty());
    route.places.setAnnounceWaypoints(true);
    QVERIFY(route.places.places().isEmpty());
    route.places.setShowWaypoints(true);
    QCOMPARE(route.places.places().size(), 1);
    route.places.dismiss(0);
    route.places.setShowWaypoints(false);
    RoutePlaces restored(route.settings, route.profiles, route.favorites);
    restored.setPlanner(&route.planner);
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
    RoutePlaces reopened(route.settings, route.profiles, route.favorites);
    QVERIFY(!reopened.announceWaypoints());
    QVERIFY(reopened.announceFavorites());
    QVERIFY(!reopened.announcePoi());
    route.profiles.setActive(QStringLiteral("pedestrian"));
    QVERIFY(reopened.announceWaypoints());
    QVERIFY(!reopened.announceFavorites());
    QVERIFY(reopened.announcePoi());
    route.profiles.setActive(QStringLiteral("default"));
    QVERIFY(!reopened.announceWaypoints());

    // A real progress update drives both stages, and repeated fixes do not repeat them.
    route.places.setPlanner(nullptr);
    restored.setAnnounceWaypoints(true);
    QSignalSpy speech(&route.planner, &RoutePlanner::speak);
    QSignalSpy cues(&route.planner, &RoutePlanner::playPointCue);
    route.planner.startGuidance();
    const auto report = [&](double longitude, int seconds, double latitude = 0.0) {
        QGeoPositionInfo fix({latitude, longitude}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 10);
        route.planner.updatePosition(fix);
    };
    // Every followed-GPX wrapper has independent announcement state, even
    // when two occurrences contain identical values.
    const auto originalWaypoints = restored.m_waypointMatches;
    restored.m_waypointMatches = RouteProximity::find(route.planner.points(), {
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
    emit route.planner.routeCalculationSucceeded();
    QVERIFY(restored.m_announcementStates.isEmpty());
    restored.m_waypointMatches = originalWaypoints;
    restored.m_announcementStates.clear();

    // Editing a favorite's description gives it a new announcement identity.
    const auto name = QStringLiteral("Edited favorite");
    const auto location = QPointF(0.005, 0.0001);
    const auto firstDescription = QStringLiteral("First description");
    const auto secondDescription = QStringLiteral("Second description");
    QVERIFY(route.favorites.addFavorite(name, {}, location, firstDescription, {}, {}));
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
    QVERIFY(route.favorites.editFavorite(0, route.favorites.favoriteDetails(0), name, {}, firstDescription, {}));
    report(0.005, 2);
    QCOMPARE(favoriteStateCount(), 1);
    QVERIFY(route.favorites.editFavorite(0, route.favorites.favoriteDetails(0), name, {}, secondDescription, {}));
    report(0.005, 3);
    QCOMPARE(favoriteStateCount(), 2);
    QVERIFY(route.favorites.remove(0));
    restored.setShowFavorites(false);
    restored.setAnnounceFavorites(false);
    restored.m_announcementStates.clear();
    speech.clear();
    cues.clear();
    report(0.005, 1);
    QCOMPARE(cues.size(), 1);
    QVERIFY(spokeAbout(speech, QStringLiteral("Approaching Rest")));
    speech.clear();
    report(0.0051, 2);
    QCOMPARE(cues.size(), 1);
    QVERIFY(!spokeAbout(speech, QStringLiteral("Rest")));
    report(0.0095, 3);
    QCOMPARE(cues.size(), 2);
    QVERIFY(spokeAbout(speech, QStringLiteral("reached Rest")));
    speech.clear();
    report(0.0096, 4);
    QCOMPARE(cues.size(), 2);
    QVERIFY(!spokeAbout(speech, QStringLiteral("Rest")));
    route.planner.stopGuidance();
    route.planner.startGuidance();
    route.planner.setVoiceMuted(true);
    speech.clear();
    cues.clear();
    report(0.005, 5);
    report(0.0095, 6);
    QVERIFY(speech.isEmpty());
    QVERIFY(cues.isEmpty());
    route.planner.setVoiceMuted(false);
    report(0.0096, 7);
    QVERIFY(!spokeAbout(speech, QStringLiteral("Rest")));
    route.planner.stopGuidance();
    route.planner.setVoiceProvider(QStringLiteral("disabled"));
    route.planner.startGuidance();
    restored.m_announcementStates.clear();
    cues.clear();
    report(0.0008, 8);
    QVERIFY(cues.isEmpty());
    route.planner.stopGuidance();
    route.planner.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
    route.planner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    QVERIFY(route.favorites.add(QStringLiteral("Favorite rest"), {}, {0.005, 0.0001}));
    restored.setShowFavorites(true);
    restored.setAnnounceFavorites(true);
    restored.setAnnouncePoi(true);
    route.planner.startGuidance();
    restored.m_poiMatches = RouteProximity::find(route.planner.points(),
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
    restored.m_poiMatches = RouteProximity::find(route.planner.points(),
        {{QStringLiteral("Nearby cafe"), {}, {0.005, 0.0001}}}, 100);
    restored.m_poiMatches.append(restored.m_poiMatches.first());
    restored.m_announcementStates.clear();
    QSignalSpy recorded(&route.planner, &RoutePlanner::speakCommands);
    QStringList dispatchOrder;
    QObject dispatchContext;
    const auto cueConnection = connect(&route.planner, &RoutePlanner::playPointCue, &dispatchContext, [&] {
        dispatchOrder.append(QStringLiteral("cue"));
    });
    const auto speechConnection = connect(&route.planner, &RoutePlanner::speakCommands, &dispatchContext,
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
    QVERIFY(commandNames(recorded).contains(QStringLiteral("go_ahead")));
    QVERIFY(commandNames(recorded).contains(QStringLiteral("and_arrive_waypoint")));
    QVERIFY(commandNames(recorded).contains(QStringLiteral("and_arrive_favorite")));
    QVERIFY(commandNames(recorded).contains(QStringLiteral("and_arrive_poi")));
    QCOMPARE(pointCommandOrder(recorded), (QStringList{QStringLiteral("and_arrive_waypoint"),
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
        const double deviation = RouteProximity::find(route.planner.points(),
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
    QVERIFY(commandNames(recorded).contains(QStringLiteral("reached_waypoint")));
    QVERIFY(commandNames(recorded).contains(QStringLiteral("reached_favorite")));
    QVERIFY(commandNames(recorded).contains(QStringLiteral("reached_poi")));
    QCOMPARE(pointCommandOrder(recorded), (QStringList{QStringLiteral("reached_waypoint"),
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
    const auto details = route.favorites.favoriteDetails(0);
    const auto description = QStringLiteral("Use the south entrance");
    QVERIFY(route.favorites.editFavorite(0, details, QStringLiteral("Favorite rest"), {}, description, {}));
    QVERIFY(favoriteRow() >= 0);
    QCOMPARE(restored.places().at(favoriteRow()).toMap().value(QStringLiteral("description")).toString(), description);
    recorded.clear();
    report(0.0096, 12);
    QVERIFY(commandNames(recorded).contains(QStringLiteral("and_arrive_favorite")));

    route.planner.clear();
    QVERIFY(restored.places().isEmpty());
}
