#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "routing/places/RoutePlaces.h"

#include "settings/ApplicationProfiles.h"
#include "settings/UnitFormatter.h"
#include "places/Favorites.h"
#include "search/MapSearch.h"
#include "routing/RoutePlanner.h"
#include "routing/places/RoutePoiSearch.h"
#include "routing/RouteProjection.h"

#include <OsmAndCore/IFavoriteLocation.h>
#include <OsmAndCore/IFavoriteLocationsCollection.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>
#include <QSettings>
#include <QSet>
#include <QtConcurrentRun>

#include <algorithm>
#include <tuple>

namespace {
bool validRadius(int metres)
{
    constexpr int choices[] = {50, 100, 200, 500, 1000, 2000, 5000};
    return std::find(std::begin(choices), std::end(choices), metres) != std::end(choices);
}

double pointDistance(const QGeoCoordinate &a, const QGeoCoordinate &b)
{
    return OsmAnd::Utilities::distance(a.longitude(), a.latitude(), b.longitude(), b.latitude());
}
}

RoutePlaces::RoutePlaces(QSettings &settings, ApplicationProfiles &profiles, Favorites &favorites)
    : m_settings(settings), m_profiles(profiles), m_favorites(favorites)
{
    connect(&profiles, &ApplicationProfiles::activeChanged, this, [this] {
        m_dismissed.clear();
        emit optionsChanged();
        rebuild();
        queuePoiSearch();
    });
    connect(&profiles, &ApplicationProfiles::unitsChanged, this, &RoutePlaces::publish);
    connect(&favorites, &Favorites::locationsChanged, this, [this] {
        rebuildFavorites();
        publish();
    });
    connect(&m_poiWorker, &QFutureWatcherBase::finished, this, [this] {
        const bool current = !m_poiController->isAborted();
        m_poiController.reset();
        if (current) {
            m_dismissed.removeIf([](const auto &place) { return place.kind == Poi; });
            // Android creates new AmenityLocationPoint objects on each POI
            // recalculation, so prior POI announcement identities no longer apply.
            const auto prefix = QString::number(int(Poi)) + QLatin1Char('/');
            for (auto it = m_announcementStates.begin(); it != m_announcementStates.end();) {
                if (it.key().startsWith(prefix))
                    it = m_announcementStates.erase(it);
                else
                    ++it;
            }
            m_poiMatches = m_poiWorker.result();
            publish();
            // Publication can synchronously queue the next generation.
            if (!m_poiController)
                setPoiBusy(false);
        } else {
            startPoiSearch();
        }
    });
}

RoutePlaces::~RoutePlaces()
{
    if (m_poiController) {
        m_poiController->abort();
        m_poiWorker.waitForFinished();
    }
}

void RoutePlaces::setSearch(MapSearch *search)
{
    if (m_search == search)
        return;
    if (m_search)
        disconnect(m_search, nullptr, this, nullptr);
    m_search = search;
    if (search) {
        connect(search, &MapSearch::categoriesChanged, this, [this] {
            emit optionsChanged();
            queuePoiSearch();
        });
        connect(search, &MapSearch::collectionChanged, this, &RoutePlaces::queuePoiSearch);
        connect(search, &QObject::destroyed, this, [this] {
            emit optionsChanged();
            queuePoiSearch();
        });
    }
    emit optionsChanged();
    queuePoiSearch();
}

void RoutePlaces::setPlanner(RoutePlanner *planner)
{
    if (m_planner == planner)
        return;
    if (m_planner)
        disconnect(m_planner, nullptr, this, nullptr);
    m_dismissed.clear();
    m_announcementStates.clear();
    m_planner = planner;
    if (planner) {
        connect(planner, &RoutePlanner::routeChanged, this, &RoutePlaces::resetForRoute);
        connect(planner, &RoutePlanner::routeCalculationSucceeded, this, [this] {
            m_dismissed.clear();
            m_announcementStates.clear();
            resetForRoute();
        });
        connect(planner, &RoutePlanner::trackSelectionChanged, this, [this] {
            m_dismissed.removeIf([](const auto &place) { return place.kind == Waypoint; });
            const auto prefix = QString::number(int(Waypoint)) + QStringLiteral("/index/");
            m_announcementStates.removeIf([&](const auto &entry) { return entry.key().startsWith(prefix); });
        });
        connect(planner, &RoutePlanner::trackChanged, this, &RoutePlaces::rebuild);
        connect(planner, &RoutePlanner::routeEdgeChanged, this, &RoutePlaces::publish);
        connect(planner, &RoutePlanner::measuredRouteProgress, this, [this] {
            // Nodes 0 and 1 both map to the first edge.
            if (m_planner->measuredRouteNode() != m_publishedNode)
                publish();
        });
        connect(planner, &RoutePlanner::spokenWarningsChanged, this, &RoutePlaces::publish);
        connect(planner, &RoutePlanner::measuredRouteProgress, this, &RoutePlaces::announcePoints);
        connect(planner, &RoutePlanner::guidanceStarted, this, [this] { m_announcementStates.clear(); });
        connect(planner, &QObject::destroyed, this, [this] {
            m_dismissed.clear();
            m_announcementStates.clear();
            resetForRoute();
        });
    }
    resetForRoute();
}

QString RoutePlaces::profileKey() const
{
    return QStringLiteral("profiles/%1/routePlaces/").arg(m_profiles.active());
}

bool RoutePlaces::showFavorites() const
{
    return m_settings.value(profileKey() + QStringLiteral("favorites"), false).toBool();
}

bool RoutePlaces::showWaypoints() const
{
    return m_settings.value(QStringLiteral("routing/showGpxWaypoints"), true).toBool();
}

bool RoutePlaces::announceWaypoints() const
{
    return m_settings.value(profileKey() + QStringLiteral("announceWaypoints"), true).toBool();
}

void RoutePlaces::setAnnounceWaypoints(bool enabled)
{
    if (enabled == announceWaypoints())
        return;
    m_settings.setValue(profileKey() + QStringLiteral("announceWaypoints"), enabled);
    m_dismissed.removeIf([](const auto &place) { return place.kind == Waypoint; });
    rebuildWaypoints();
    emit optionsChanged();
    publish();
}

bool RoutePlaces::announceFavorites() const
{
    return m_settings.value(profileKey() + QStringLiteral("announceFavorites"), false).toBool();
}

void RoutePlaces::setAnnounceFavorites(bool enabled)
{
    if (enabled == announceFavorites())
        return;
    m_settings.setValue(profileKey() + QStringLiteral("announceFavorites"), enabled);
    m_dismissed.removeIf([](const auto &place) { return place.kind == Favorite; });
    rebuildFavorites();
    emit optionsChanged();
    publish();
}

bool RoutePlaces::announcePoi() const
{
    return m_settings.value(profileKey() + QStringLiteral("announcePoi"), true).toBool();
}

void RoutePlaces::setAnnouncePoi(bool enabled)
{
    if (enabled == announcePoi())
        return;
    m_settings.setValue(profileKey() + QStringLiteral("announcePoi"), enabled);
    emit optionsChanged();
    queuePoiSearch();
}

void RoutePlaces::setShowWaypoints(bool show)
{
    if (show == showWaypoints())
        return;
    m_settings.setValue(QStringLiteral("routing/showGpxWaypoints"), show);
    m_dismissed.removeIf([](const auto &place) { return place.kind == Waypoint; });
    emit optionsChanged();
    rebuildWaypoints();
    publish();
}

void RoutePlaces::setShowFavorites(bool show)
{
    if (show == showFavorites())
        return;
    m_settings.setValue(profileKey() + QStringLiteral("favorites"), show);
    m_dismissed.removeIf([](const auto &place) { return place.kind == Favorite; });
    emit optionsChanged();
    rebuildFavorites();
    publish();
}

bool RoutePlaces::showAlarms() const
{
    return m_settings.value(profileKey() + QStringLiteral("alarms"), true).toBool();
}

int RoutePlaces::visibleAlarmTypes() const
{
    // Android profile defaults inherit from the profile's parent, not router.
    QString profile = m_profiles.active();
    const auto profiles = m_profiles.profiles();
    QSet<QString> seen;
    bool car = false;
    while (!profile.isEmpty() && !seen.contains(profile)) {
        seen.insert(profile);
        if (profile == QLatin1String("car")) {
            car = true;
            break;
        }
        QString parent;
        for (const auto &entry : profiles) {
            const auto row = entry.toMap();
            if (row.value(QStringLiteral("id")).toString() == profile) {
                parent = row.value(QStringLiteral("parent")).toString();
                break;
            }
        }
        profile = parent;
    }
    const int defaults = car ? Traffic | Pedestrians | Tunnels : 0;
    return m_settings.value(profileKey() + QStringLiteral("visibleAlarmTypes"), defaults).toInt()
        & (Traffic | Cameras | Pedestrians | Tunnels);
}

bool RoutePlaces::setVisibleAlarmType(VisibleAlarm type, bool visible)
{
    if (type != Traffic && type != Cameras && type != Pedestrians && type != Tunnels)
        return false;
    const int current = visibleAlarmTypes();
    const int next = visible ? current | type : current & ~type;
    if (next == current)
        return true;
    const auto key = profileKey() + QStringLiteral("visibleAlarmTypes");
    const bool existed = m_settings.contains(key);
    const auto previous = m_settings.value(key);
    m_settings.setValue(key, next);
    m_settings.sync();
    if (m_settings.status() != QSettings::NoError) {
        if (existed)
            m_settings.setValue(key, previous);
        else
            m_settings.remove(key);
        return false;
    }
    m_dismissed.removeIf([](const auto &place) { return place.kind == Alarm; });
    emit optionsChanged();
    publish();
    return true;
}

void RoutePlaces::setShowAlarms(bool show)
{
    if (show == showAlarms())
        return;
    m_settings.setValue(profileKey() + QStringLiteral("alarms"), show);
    m_dismissed.removeIf([](const auto &place) { return place.kind == Alarm; });
    emit optionsChanged();
    publish();
}

int RoutePlaces::radius() const
{
    return m_radius;
}

void RoutePlaces::setRadius(int metres)
{
    if (!validRadius(metres) || metres == radius())
        return;
    m_radius = metres;
    m_dismissed.removeIf([](const auto &place) { return place.kind == Favorite; });
    emit optionsChanged();
    rebuildFavorites();
    publish();
}

QString RoutePlaces::poiFilter() const
{
    const auto filter = m_settings.value(profileKey() + QStringLiteral("poiFilter")).toString();
    return m_search && !filter.isEmpty() && m_search->poiQuery(filter) ? filter : QString{};
}

void RoutePlaces::setPoiFilter(const QString &filter)
{
    if ((!filter.isEmpty() && (!m_search || !m_search->poiQuery(filter))) || filter == poiFilter())
        return;
    m_settings.setValue(profileKey() + QStringLiteral("poiFilter"), filter);
    emit optionsChanged();
    queuePoiSearch();
}

int RoutePlaces::poiRadius() const
{
    return m_poiRadius;
}

void RoutePlaces::setPoiRadius(int metres)
{
    if (!validRadius(metres) || metres == poiRadius())
        return;
    m_poiRadius = metres;
    m_dismissed.removeIf([](const auto &place) { return place.kind == Poi; });
    emit optionsChanged();
    queuePoiSearch();
}

QVariantList RoutePlaces::poiFilters() const
{
    QVariantList result{QVariantMap{{QStringLiteral("key"), QString{}}, {QStringLiteral("title"), tr("Off")}}};
    if (m_search)
        result.append(m_search->categories());
    return result;
}

bool RoutePlaces::poiBusy() const
{
    return m_poiBusy;
}

void RoutePlaces::setPoiBusy(bool busy)
{
    if (m_poiBusy == busy)
        return;
    m_poiBusy = busy;
    emit poiBusyChanged();
}

void RoutePlaces::queuePoiSearch()
{
    m_poiMatches.clear();
    m_dismissed.removeIf([](const auto &place) { return place.kind == Poi; });
    publish();
    if (m_poiController)
        m_poiController->abort();
    else
        startPoiSearch();
}

void RoutePlaces::startPoiSearch()
{
    const auto filter = poiFilter();
    const auto query = filter.isEmpty() || !m_search ? std::nullopt : m_search->poiQuery(filter);
    if (!query || !query->collection || m_route.size() < 2) {
        setPoiBusy(false);
        return;
    }

    m_poiController = std::make_shared<OsmAnd::SimpleQueryController>();
    setPoiBusy(true);
    m_poiWorker.setFuture(QtConcurrent::run([query = *query, route = m_route, radius = poiRadius(),
                                           controller = m_poiController] {
        return RoutePoiSearch::find(query, route, radius, controller);
    }));
}

QVariantList RoutePlaces::places() const
{
    return m_places;
}

void RoutePlaces::dismiss(int index)
{
    if (index < 0 || index >= m_places.size())
        return;
    const auto selected = m_places.at(index).toMap();
    m_dismissed.append({{selected.value(QStringLiteral("title")).toString(),
                         selected.value(QStringLiteral("group")).toString(),
                         selected.value(QStringLiteral("location")).toPointF(),
                         selected.value(QStringLiteral("description")).toString()},
                        static_cast<Kind>(selected.value(QStringLiteral("kind")).toInt()),
                        selected.value(QStringLiteral("alarmIndex"), -1).toLongLong(),
                         selected.value(QStringLiteral("poiIndex"), -1).toLongLong(),
                         selected.value(QStringLiteral("waypointOccurrence"), -1).toLongLong()});
    publish();
}

bool RoutePlaces::waypointDismissed(qsizetype index) const
{
    const auto occurrence = m_waypointMatches.at(index).place.occurrence;
    return occurrence >= 0 && std::any_of(m_dismissed.cbegin(), m_dismissed.cend(), [&](const auto &dismissed) {
        return dismissed.kind == Waypoint && dismissed.waypointOccurrence == occurrence;
    });
}

void RoutePlaces::rebuild()
{
    rebuildWaypoints();
    rebuildFavorites();
    publish();
}

void RoutePlaces::rebuildWaypoints()
{
    m_waypointMatches.clear();
    if (!showWaypoints() || !m_planner || m_route.size() < 2)
        return;

    QList<RouteProximity::Place> waypoints;
    const auto &document = m_planner->trackSelection().document;
    if (document) {
        for (qsizetype i = 0; i < document->points.size(); ++i) {
            const auto &point = document->points.at(i);
            const auto &position = point->position;
            if (QGeoCoordinate(position.latitude, position.longitude).isValid())
                waypoints.append({point->name, point->type, {position.longitude, position.latitude},
                                  point->description, i});
        }
    }
    m_waypointMatches = RouteProximity::find(m_route, waypoints, radius());
}

void RoutePlaces::rebuildFavorites()
{
    m_matches.clear();
    if (showFavorites() && m_route.size() >= 2) {
        QList<RouteProximity::Place> places;
        const auto locations = m_favorites.mapLocations(true);
        for (const auto &favorite : locations->getVisibleFavoriteLocations()) {
            const auto coordinate = favorite->getLatLon();
            places.append({favorite->getTitle(), favorite->getGroup(), {coordinate.longitude, coordinate.latitude},
                           favorite->getDescription()});
        }
        m_matches = RouteProximity::find(m_route, places, radius());
    }
}

void RoutePlaces::resetForRoute()
{
    const auto points = m_planner ? m_planner->points() : QList<QPointF>{};
    if (m_route != points) {
        m_route = points;
        // Android rounds each ellipsoidal edge before accumulating route distances.
        m_routeMetres.fill(0, m_route.size());
        for (qsizetype i = 1; i < m_route.size(); ++i) {
            const auto &from = m_route.at(i - 1);
            const auto &to = m_route.at(i);
            const auto metres = RouteProjection::androidDistance({from.y(), from.x()}, {to.y(), to.x()});
            const auto edgeMetres = std::isfinite(metres) ? qRound(metres) : 0;
            m_routeMetres[i] = m_routeMetres.at(i - 1) + edgeMetres;
        }
        m_dismissed.removeIf([](const auto &place) { return place.kind != Waypoint; });
        // A failed calculation can temporarily clear the geometry. The
        // selected track still owns the same waypoint occurrences.
        if (m_planner && m_planner->followingTrack()
            && (m_planner->state() == RoutePlanner::Calculating || m_planner->state() == RoutePlanner::Failed)) {
            const auto prefix = QString::number(int(Waypoint)) + QStringLiteral("/index/");
            m_announcementStates.removeIf([&](const auto &entry) { return !entry.key().startsWith(prefix); });
        } else {
            m_announcementStates.clear();
        }
        queuePoiSearch();
    }
    rebuild();
}

void RoutePlaces::announcePoints(const QGeoPositionInfo &fix)
{
    if (!m_planner || !m_planner->guiding())
        return;
    const auto node = m_planner->measuredRouteNode();
    if (!fix.coordinate().isValid() || node < 0 || node >= m_route.size())
        return;
    const auto location = node == 0 ? fix.coordinate()
        : RouteProjection::ontoSegment(fix.coordinate(), m_route.at(node - 1), m_route.at(node)).coordinate;
    if (!location.isValid())
        return;
    const auto nodeMetres = m_routeMetres.at(node);
    const auto &next = m_route.at(node);
    const auto toNode = int(pointDistance(location, {next.y(), next.x()}));
    const bool audible = !m_planner->voiceMuted() && m_planner->voiceProvider() != QStringLiteral("disabled");
    const double speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    const auto announce = [&](const QList<RouteProximity::Match> &matches, Kind kind, bool enabled) {
        if (!enabled)
            return;
        QStringList approach;
        QStringList reached;
        double approachDistance = 0;
        for (qsizetype matchIndex = 0; matchIndex < matches.size(); ++matchIndex) {
            const auto &match = matches.at(matchIndex);
            // POI searches identify the start of the matched edge on Android;
            // waypoint and favorite matches identify its end.
            const auto routeIndex = match.routeIndex - (kind == Poi ? 1 : 0);
            if (match.routeIndex < 1 || match.routeIndex >= m_route.size() || routeIndex < node)
                continue;
            if (float(m_routeMetres.at(routeIndex) - nodeMetres) / 2.0f
                > m_planner->pointAnnouncementRadius(speed, 60))
                break;
            const auto &place = match.place;
            if ((kind == Waypoint && waypointDismissed(matchIndex))
                || (kind != Waypoint && std::any_of(m_dismissed.cbegin(), m_dismissed.cend(), [&](const auto &dismissed) {
                    if (dismissed.kind != kind)
                        return false;
                    if (kind == Poi)
                        return dismissed.poiIndex == matchIndex;
                    return dismissed.place.title == place.title && dismissed.place.group == place.group
                        && dismissed.place.location == place.location
                        && dismissed.place.description == place.description;
                })))
                continue;
            // Android distinguishes POI and followed-GPX waypoint wrappers by
            // identity. Their indices are scoped to a search or track selection.
            const QString key = kind == Poi || kind == Waypoint
                ? QStringLiteral("%1/index/%2").arg(int(kind)).arg(kind == Poi ? matchIndex : place.occurrence)
                : QString::number(int(kind)) + QLatin1Char('/')
                    + QString::number(place.title.size()) + QLatin1Char(':') + place.title
                    + QString::number(place.group.size()) + QLatin1Char(':') + place.group
                    + QString::number(place.description.size()) + QLatin1Char(':') + place.description
                    + QLatin1Char('/') + QString::number(place.location.x(), 'g', 17)
                    + QLatin1Char('/') + QString::number(place.location.y(), 'g', 17);
            const auto alongRoute = m_routeMetres.at(std::max(node, routeIndex - 1)) - nodeMetres;
            const auto distance = std::max(0.0, double(alongRoute + toNode) - match.deviation);
            int &state = m_announcementStates[key];
            if (state == 1 && distance <= m_planner->pointAnnouncementRadius(speed, 15)) {
                state = 2;
                if (reached.size() < 3)
                    reached.append(place.title);
            } else if (state == 0 && distance <= m_planner->pointAnnouncementRadius(speed, 60)) {
                state = 1;
                if (approach.isEmpty()) {
                    approach.append(place.title);
                    const QGeoCoordinate pointLocation(place.location.y(), place.location.x());
                    approachDistance = pointLocation.isValid()
                        ? pointDistance(location, pointLocation) + match.deviation : distance + match.deviation;
                }
            }
        }
        if (!audible)
            return;
        const QString suffix = kind == Waypoint ? QStringLiteral("waypoint")
            : kind == Favorite ? QStringLiteral("favorite") : QStringLiteral("poi");
        const auto command = [](const QString &name, const QVariantList &args) -> QVariant {
            return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("args"), args}};
        };
        if (!reached.isEmpty()) {
            if (kind != Poi)
                emit m_planner->playPointCue();
            const auto names = reached.join(QStringLiteral(", "));
            const auto text = tr("You have reached %1.").arg(names);
            if (m_planner->voiceProvider().startsWith(QLatin1String("recorded:")))
                emit m_planner->speakCommands(text, {command(QStringLiteral("reached_") + suffix, {names})});
            else
                emit m_planner->speak(text);
        }
        if (!approach.isEmpty()) {
            if (kind != Poi)
                emit m_planner->playPointCue();
            const auto names = approach.join(QStringLiteral(", "));
            const auto text = tr("Approaching %1.").arg(names);
            if (m_planner->voiceProvider().startsWith(QLatin1String("recorded:")))
                emit m_planner->speakCommands(text, {
                    command(QStringLiteral("go_ahead"), {approachDistance, QVariantMap{}}),
                    command(QStringLiteral("and_arrive_") + suffix, {names})});
            else
                emit m_planner->speak(text);
        }
    };
    announce(m_waypointMatches, Waypoint, announceWaypoints());
    announce(m_poiMatches, Poi, announcePoi());
    announce(m_matches, Favorite, announceFavorites());
}

void RoutePlaces::publish()
{
    const auto edge = m_planner ? m_planner->routeEdge() : -1;
    m_publishedNode = edge < 0 ? 0 : m_planner->measuredRouteNode();
    const auto originMetres = m_routeMetres.value(m_publishedNode);
    const auto unit = m_profiles.distanceUnit();
    struct Row {
        qsizetype position;
        float deviation;
        QVariantMap data;
    };
    QList<Row> rows;
    const auto append = [&](const RouteProximity::Match &match, Kind kind, qsizetype alarmIndex,
                            qsizetype lastIndex, double length, qsizetype poiIndex = -1, qsizetype waypointIndex = -1) {
        if (lastIndex <= edge)
            return;
        const auto &place = match.place;
        if ((kind == Waypoint && waypointDismissed(waypointIndex))
            || (kind != Waypoint && std::any_of(m_dismissed.cbegin(), m_dismissed.cend(), [&](const auto &dismissed) {
                if (dismissed.kind != kind)
                    return false;
                if (kind == Poi)
                    return dismissed.poiIndex == poiIndex;
                return dismissed.alarmIndex == alarmIndex
                    && dismissed.place.title == place.title
                    && dismissed.place.group == place.group && dismissed.place.location == place.location
                    && dismissed.place.description == place.description;
            })))
            return;
        // Android's POI wrapper points to the start of the matched edge.
        const auto node = match.routeIndex - (kind == Poi ? 1 : 0);
        const auto distance = m_routeMetres.value(node) - originMetres;
        rows.append({match.routeIndex, static_cast<float>(match.deviation), {
            {QStringLiteral("title"), place.title},
            {QStringLiteral("routeDistance"), distance > 0 ? UnitFormatter::distance(distance, unit) : QString{}},
            {QStringLiteral("group"), place.group},
            {QStringLiteral("location"), place.location},
            {QStringLiteral("description"), place.description},
            {QStringLiteral("deviation"), match.deviation},
            {QStringLiteral("right"), match.right},
            {QStringLiteral("kind"), static_cast<int>(kind)},
            {QStringLiteral("favorite"), kind == Favorite},
            {QStringLiteral("waypoint"), kind == Waypoint},
            {QStringLiteral("alarm"), kind == Alarm},
            {QStringLiteral("alarmIndex"), alarmIndex},
            {QStringLiteral("poiIndex"), poiIndex},
            {QStringLiteral("waypointOccurrence"), kind == Waypoint ? place.occurrence : -1},
            {QStringLiteral("length"), length}
        }});
    };
    // Keep Android's category order when route position and deviation tie.
    for (qsizetype i = 0; i < m_waypointMatches.size(); ++i) {
        const auto &waypoint = m_waypointMatches.at(i);
        append(waypoint, Waypoint, -1, waypoint.routeIndex, 0, -1, i);
    }
    for (qsizetype i = 0; i < m_poiMatches.size(); ++i) {
        const auto &poi = m_poiMatches.at(i);
        append(poi, Poi, -1, poi.routeIndex, 0, i);
    }
    for (const auto &favorite : m_matches)
        append(favorite, Favorite, -1, favorite.routeIndex, 0);
    if (m_planner && showAlarms()) {
        const auto &alarms = m_planner->alarms();
        const auto duplicates = m_planner->duplicateAlarmIndexes();
        const int enabledTypes = visibleAlarmTypes() | m_planner->spokenWarnings();
        for (qsizetype i = 0; i < alarms.size(); ++i) {
            const auto &alarm = alarms.at(i);
            if (duplicates.contains(i) || alarm.first < 0 || alarm.first >= m_route.size())
                continue;
            int category = Traffic;
            switch (alarm.type) {
            case RouteProvider::AlarmType::SpeedCamera:
            case RouteProvider::AlarmType::RedLightCamera: category = Cameras; break;
            case RouteProvider::AlarmType::PedestrianCrossing: category = Pedestrians; break;
            case RouteProvider::AlarmType::Tunnel: category = Tunnels; break;
            case RouteProvider::AlarmType::RailwayCrossing: category = 0; break;
            default: break;
            }
            if (category && !(enabledTypes & category))
                continue;
            const RouteProximity::Match match{
                {RouteProvider::alarmName(alarm.type), {}, m_route.at(alarm.first)}, alarm.first, 0, false
            };
            append(match, Alarm, i, alarm.last, alarm.length);
        }
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        return std::tie(a.position, a.deviation) < std::tie(b.position, b.deviation);
    });
    QVariantList places;
    places.reserve(rows.size());
    for (auto &row : rows)
        places.append(std::move(row.data));
    if (places != m_places) {
        m_places = std::move(places);
        emit placesChanged();
    }
}
