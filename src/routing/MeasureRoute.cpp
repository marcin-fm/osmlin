#include <OsmAndCore/QtExtensions.h>

#include "MeasureRoute.h"
#include "map/MapView.h"
#include "plugins/PluginPackages.h"
#include "settings/ApplicationProfiles.h"

#include <OsmAndCore/GpxDocument.h>
#include <QGeoCoordinate>
#include <QSet>
#include <QtConcurrentRun>
#include <algorithm>
#include <limits>

namespace {
using Gpx = OsmAnd::GpxDocument;

QGeoCoordinate coordinate(const QPointF &point)
{
    return QGeoCoordinate(point.y(), point.x());
}

void copyExtensions(const OsmAnd::GpxExtensions &source, OsmAnd::GpxExtensions &target)
{
    target.value = source.value;
    target.attributes = source.attributes;
    target.extensions = source.extensions;
}

std::shared_ptr<Gpx::WptPt> copyPoint(const Gpx::WptPt &source)
{
    auto point = std::make_shared<Gpx::WptPt>();
    point->position = source.position;
    point->name = source.name;
    point->description = source.description;
    point->elevation = source.elevation;
    point->timestamp = source.timestamp;
    point->comment = source.comment;
    point->type = source.type;
    point->links = source.links;
    point->horizontalDilutionOfPrecision = source.horizontalDilutionOfPrecision;
    point->verticalDilutionOfPrecision = source.verticalDilutionOfPrecision;
    point->speed = source.speed;
    point->heading = source.heading;
    copyExtensions(source, *point);
    return point;
}
}

struct MeasureRoute::SourcePoint {
    std::shared_ptr<const Gpx::WptPt> waypoint;
    std::shared_ptr<const Gpx::TrkSegment> segment;
};

struct MeasureRoute::SavedSegment {
    std::shared_ptr<const Gpx::TrkSegment> segment;
    std::shared_ptr<const Gpx::Route> controls;
};

struct MeasureRoute::SourceDocument {
    OsmAnd::Ref<Gpx::Metadata> metadata;
    std::shared_ptr<const Gpx::Track> track;
    QList<OsmAnd::Ref<Gpx::WptPt>> points;
    QMap<QString, OsmAnd::Ref<Gpx::PointsGroup>> pointsGroups;
    QString value;
    QHash<QString, QString> attributes;
    QList<OsmAnd::Ref<OsmAnd::GpxExtensions::GpxExtension>> extensions;
};

MeasureRoute::MeasureRoute(QObject *parent)
    : MeasureRoute(RouteProvider::approximateTrack, parent)
{
}

MeasureRoute::MeasureRoute(ApproximationFunction approximation, QObject *parent)
    : QObject(parent),
      m_approximation(approximation ? std::move(approximation) : ApproximationFunction(RouteProvider::approximateTrack))
{
    m_approximationTimer.setInterval(150);
    connect(&m_approximationTimer, &QTimer::timeout, this, &MeasureRoute::changed);
    m_routingTimer.setInterval(150);
    connect(&m_routingTimer, &QTimer::timeout, this, &MeasureRoute::changed);
    connect(&m_recalculationWorker, &QFutureWatcherBase::finished, this, [this] {
        const auto result = m_recalculationWorker.result();
        m_recalculating = false;
        if (!m_calculating)
            m_routingTimer.stop();
        m_recalculationControl.reset();
        if (result.revision == m_recalculationRevision) {
            if (result.routerGeneration != RouteProvider::pluginRouterGeneration()) {
                m_recalculationError = tr("Routing profiles changed. Retry recalculation.");
            } else if (result.error.isEmpty()) {
                m_undo.append(m_state);
                m_state.serial = ++m_nextSerial;
                m_redo.clear();
                for (const auto segment : result.rebuiltSegments) {
                    if (segment < m_state.savedSegments.size())
                        m_state.savedSegments[segment].reset();
                    if (segment < m_state.matchedSegments.size())
                        m_state.matchedSegments[segment] = {};
                }
                m_routes = result.routes;
                m_routingCancelled = false;
                m_routingError.clear();
            } else {
                m_recalculationError = result.error;
            }
        }
        emit changed();
    });
    connect(&m_worker, &QFutureWatcherBase::finished, this, [this] {
        m_workerRunning = false;
        m_routingControl.reset();
        const auto result = m_worker.result();
        if (result.revision == m_revision)
            m_routes.insert(result.leg, result.route);
        scheduleRoutes();
        emit changed();
    });
    connect(&m_approximationWorker, &QFutureWatcherBase::finished, this, [this] {
        const auto result = m_approximationWorker.result();
        m_approximating = false;
        m_approximationTimer.stop();
        if (result.revision == m_approximationRevision
            && m_previewRouterGeneration == RouteProvider::pluginRouterGeneration()) {
            m_preview = result.segments;
            m_approximationError = result.error;
        }
        emit changed();
    });
}

ApplicationProfiles *MeasureRoute::applicationProfiles() const { return m_profiles; }
PluginPackages *MeasureRoute::pluginPackages() const { return m_plugins; }

void MeasureRoute::setApplicationProfiles(ApplicationProfiles *profiles)
{
    if (m_profiles == profiles)
        return;
    if (m_profiles)
        disconnect(m_profiles, nullptr, this, nullptr);
    m_profiles = profiles;
    if (m_profiles)
        connect(m_profiles, &ApplicationProfiles::availabilityChanged, this, &MeasureRoute::profileSourcesChanged);
    profileSourcesChanged();
}

void MeasureRoute::setPluginPackages(PluginPackages *plugins)
{
    if (m_plugins == plugins)
        return;
    if (m_plugins)
        disconnect(m_plugins, nullptr, this, nullptr);
    m_plugins = plugins;
    if (m_plugins)
        connect(m_plugins, &PluginPackages::packagesChanged, this, &MeasureRoute::profileSourcesChanged);
    profileSourcesChanged();
}

QString MeasureRoute::resolveProfile(const QString &profile) const
{
    return m_profiles ? m_profiles->routingProfileFor(profile) : profile;
}

QVariantList MeasureRoute::routingProfiles() const
{
    if (!m_profiles)
        return RouteProvider::profiles();
    QVariantList result;
    for (const auto &value : m_profiles->profiles()) {
        const auto row = value.toMap();
        const auto id = row.value(QStringLiteral("id")).toString();
        const auto router = resolveProfile(id);
        if (!row.value(QStringLiteral("available")).toBool() || id == QLatin1String("default")
            || router == QLatin1String("public_transport") || !RouteProvider::usesOfflineRouter(router))
            continue;
        result.append(QVariantMap{{QStringLiteral("id"), id},
                                  {QStringLiteral("name"), row.value(QStringLiteral("label"))},
                                  {QStringLiteral("offlineRouter"), true}});
    }
    return result;
}

void MeasureRoute::profileSourcesChanged()
{
    cancelApproximation();
    invalidateRoutes();
    scheduleRoutes();
    emit routingProfilesChanged();
    emit changed();
}

MeasureRoute::~MeasureRoute()
{
    if (m_routingControl)
        m_routingControl->cancelled.store(true);
    if (m_approximationProgress)
        m_approximationProgress->cancelled.store(true);
    if (m_recalculationControl)
        m_recalculationControl->cancelled.store(true);
    m_worker.waitForFinished();
    m_approximationWorker.waitForFinished();
    m_recalculationWorker.waitForFinished();
}

double MeasureRoute::approximationProgress() const
{
    if (!m_approximationProgress)
        return 0;
    return m_approximationProgress->fraction.load();
}

bool MeasureRoute::pointRoutingRestricted() const
{
    if (!m_source || m_state.skipApproximationWarning || m_state.points.size() <= 2)
        return false;
    return std::none_of(m_state.points.cbegin(), m_state.points.cend(),
                        [](const auto &point) { return !point.profile.isEmpty(); });
}

bool MeasureRoute::approximationWarningNeeded() const
{
    return pointRoutingRestricted()
        && std::any_of(m_state.points.cbegin(), m_state.points.cend(), [](const auto &point) {
            if (!point.source || !point.source->waypoint)
                return false;
            const auto time = point.source->waypoint->timestamp;
            return time.isValid() && time.toMSecsSinceEpoch() != 0;
        });
}

bool MeasureRoute::connectTrackStraight()
{
    if (!approximationWarningNeeded())
        return false;
    auto next = m_state;
    next.skipApproximationWarning = true;
    commit(std::move(next));
    return true;
}

double MeasureRoute::routingProgress() const
{
    if (m_recalculating && m_recalculationControl)
        return m_recalculationControl->fraction.load();
    return std::clamp(m_routingProgress + (m_calculating && m_routingControl
        ? m_routingProgressScale * m_routingControl->fraction.load() : 0.0), 0.0, 1.0);
}

MapView *MeasureRoute::mapView() const
{
    return m_map;
}

void MeasureRoute::setMapView(MapView *map)
{
    if (m_map == map)
        return;
    if (m_map) {
        disconnect(m_map, nullptr, this, nullptr);
        disconnect(m_map->routePlanner(), nullptr, this, nullptr);
    }
    m_map = map;
    m_maps = m_map ? m_map->openedMaps() : QList<QUrl>();
    invalidateApproximation();
    if (m_map) {
        connect(m_map, &QObject::destroyed, this, [this] {
            m_maps.clear();
            invalidateApproximation();
            invalidateRoutes();
            scheduleRoutes();
            emit changed();
        });
        connect(m_map, &MapView::mapsLoadingChanged, this, [this] {
            if (m_map->mapsLoading()) {
                cancelApproximation();
                invalidateRoutes();
            } else
                setRoutingMaps(m_map->openedMaps());
            scheduleRoutes();
            emit changed();
        });
        const auto invalidate = [this] {
            cancelApproximation();
            invalidateRoutes();
            scheduleRoutes();
            emit changed();
        };
        connect(m_map->routePlanner(), &RoutePlanner::routingOptionsChanged, this, invalidate);
        connect(m_map->routePlanner(), &RoutePlanner::avoidedRoadsChanged, this, invalidate);
    }
    invalidateRoutes();
    scheduleRoutes();
    emit changed();
}

void MeasureRoute::setRoutingMaps(const QList<QUrl> &maps)
{
    if (m_maps == maps)
        return;
    m_maps = maps;
    cancelApproximation();
    invalidateRoutes();
    scheduleRoutes();
    emit changed();
}

QVariantList MeasureRoute::points() const
{
    QVariantList result;
    result.reserve(m_state.points.size());
    for (const auto &point : m_state.points)
        result.append(point.location);
    return result;
}

QVariantList MeasureRoute::paths() const
{
    QVariantList result;
    for (const auto &path : geometry()) {
        QVariantList segment;
        segment.reserve(path.size());
        for (const auto &point : path)
            segment.append(point);
        result.append(QVariant::fromValue(segment));
    }
    return result;
}

MeasureRoute::Leg MeasureRoute::legAt(qsizetype index) const
{
    const auto &start = m_state.points.at(index);
    const auto &end = m_state.points.at(index + 1);
    return {start.location, end.location, end.startsSegment ? QString() : start.profile};
}

bool MeasureRoute::hasRoutedLegs() const
{
    for (const auto &segment : m_state.savedSegments)
        if (segment)
            return true;
    for (const auto &segment : m_state.matchedSegments)
        if (segment.geometry)
            return true;
    for (qsizetype i = 0; i + 1 < m_state.points.size(); ++i)
        if (!legAt(i).profile.isEmpty())
            return true;
    return false;
}

bool MeasureRoute::canRecalculate() const
{
    if (calculating() || m_workerRunning || m_approximating || !m_preview.isEmpty())
        return false;
    for (qsizetype i = 0; i + 1 < m_state.points.size(); ++i) {
        const auto leg = legAt(i);
        if (!leg.profile.isEmpty() && leg.start != leg.end)
            return true;
    }
    return false;
}

const RouteProvider::Route *MeasureRoute::matchedSegment(qsizetype index, bool includePreview) const
{
    if (includePreview && index < m_preview.size() && m_preview.at(index).geometry)
        return &m_preview.at(index);
    if (index < m_state.matchedSegments.size() && m_state.matchedSegments.at(index).geometry)
        return &m_state.matchedSegments.at(index);
    return nullptr;
}

QList<QList<QPointF>> MeasureRoute::geometry() const
{
    QList<QList<QPointF>> paths;
    for (qsizetype i = 0; i < m_state.points.size(); ++i) {
        const auto &point = m_state.points.at(i);
        if (i == 0 || point.startsSegment) {
            paths.append(QList<QPointF>{point.location});
            continue;
        }
        const auto leg = legAt(i - 1);
        auto &path = paths.last();
        const auto route = m_routes.constFind(leg);
        if (route != m_routes.cend() && !route->points.isEmpty()) {
            if (i == 1 || m_state.points.at(i - 1).startsSegment)
                path.clear();
            for (const auto &location : route->points)
                if (path.isEmpty() || path.last() != location)
                    path.append(location);
        } else {
            if (path.last() != leg.start)
                path.append(leg.start);
            path.append(point.location);
        }
    }
    for (qsizetype i = 0; i < paths.size(); ++i) {
        if (const auto *matched = matchedSegment(i, true)) {
            paths[i] = matched->points;
            continue;
        }
        const auto saved = m_state.savedSegments.value(i);
        if (!saved)
            continue;
        paths[i].clear();
        for (const auto &point : saved->segment->points)
            paths[i].append(QPointF(point->position.longitude, point->position.latitude));
    }
    return paths;
}

void MeasureRoute::invalidateRoutes()
{
    cancelRecalculation();
    if (m_routingControl)
        m_routingControl->cancelled.store(true);
    m_routingControl.reset();
    m_routingCancelled = false;
    ++m_revision;
    m_routes.clear();
}

void MeasureRoute::scheduleRoutes()
{
    std::optional<Leg> missing;
    QSet<Leg> current;
    if (m_routingCancelled) {
        m_calculating = false;
        m_routingTimer.stop();
        m_routingError = tr("Route calculation cancelled. Retry or change the route.");
        return;
    }
    m_routingError.clear();
    qsizetype segmentIndex = 0;
    for (qsizetype i = 0; i + 1 < m_state.points.size(); ++i) {
        if (i > 0 && m_state.points.at(i).startsSegment)
            ++segmentIndex;
        if ((segmentIndex < m_state.savedSegments.size() && m_state.savedSegments.at(segmentIndex))
            || matchedSegment(segmentIndex, false))
            continue;
        const auto leg = legAt(i);
        if (leg.profile.isEmpty() || leg.start == leg.end)
            continue;
        current.insert(leg);
        const auto cached = m_routes.constFind(leg);
        if (cached == m_routes.cend()) {
            if (!missing)
                missing = leg;
        } else if (m_routingError.isEmpty()) {
            m_routingError = cached->error;
        }
    }
    m_routes.removeIf([&current](const auto &entry) { return !current.contains(entry.key()); });
    m_calculating = missing.has_value();
    m_routingProgress = current.isEmpty() ? 1.0
        : double(current.size() - std::count_if(current.cbegin(), current.cend(),
              [this](const Leg &leg) { return !m_routes.contains(leg); })) / double(current.size());
    m_routingProgressScale = current.isEmpty() ? 0.0 : 1.0 / double(current.size());
    if (!m_calculating) {
        m_routingTimer.stop();
        return;
    }
    if (m_map && m_map->mapsLoading())
        return;
    if (m_maps.isEmpty()) {
        m_calculating = false;
        m_routingTimer.stop();
        m_routingError = tr("Open an offline map to calculate the route.");
        return;
    }
    if (m_workerRunning)
        return;
    const auto router = resolveProfile(missing->profile);
    if (!RouteProvider::usesOfflineRouter(router)) {
        m_calculating = false;
        m_routingTimer.stop();
        m_routingError = tr("The selected routing profile is unavailable.");
        return;
    }
    const auto options = m_map ? m_map->routePlanner()->optionsForProfile(missing->profile)
                               : RouteProvider::Options();
    m_workerRunning = true;
    m_routingControl = std::make_shared<RouteProvider::ApproximationProgress>();
    m_routingTimer.start();
    m_worker.setFuture(QtConcurrent::run([leg = *missing, router, options,
                                          maps = m_maps, revision = m_revision, control = m_routingControl] {
        return Calculation{revision, leg,
            RouteProvider::snapMeasurementLeg(maps, leg.start, leg.end, router, options, control)};
    }));
}

void MeasureRoute::cancelRouting()
{
    if (m_recalculating) {
        cancelRecalculation();
        m_recalculationError = tr("Route recalculation cancelled. Retry or change the route.");
        emit changed();
        return;
    }
    if (!m_calculating)
        return;
    if (m_routingControl)
        m_routingControl->cancelled.store(true);
    ++m_revision;
    m_routingCancelled = true;
    scheduleRoutes();
    emit changed();
}

void MeasureRoute::cancelRecalculation()
{
    m_recalculationError.clear();
    if (!m_recalculating)
        return;
    ++m_recalculationRevision;
    if (m_recalculationControl)
        m_recalculationControl->cancelled.store(true);
}

bool MeasureRoute::recalculateAll()
{
    if (!canRecalculate())
        return false;
    m_recalculationError.clear();
    // A saved segment can contain geometry without a routable profile for
    // every leg. Never discard such geometry as part of a partial rebuild.
    QList<Leg> legs;
    QList<qsizetype> rebuiltSegments;
    QHash<QString, QString> routers;
    QHash<QString, RouteProvider::Options> options;
    qsizetype segment = 0;
    for (qsizetype i = 0; i + 1 < m_state.points.size(); ++i) {
        if (i > 0 && m_state.points.at(i).startsSegment)
            ++segment;
        if (m_state.points.at(i + 1).startsSegment)
            continue;
        const auto leg = legAt(i);
        if (leg.profile.isEmpty() || leg.start == leg.end) {
            if (m_state.savedSegments.value(segment) || matchedSegment(segment, false)) {
                m_recalculationError = leg.profile.isEmpty()
                    ? tr("Cannot recalculate a saved segment without a routing profile.")
                    : tr("Cannot recalculate a saved segment with coincident control points.");
                emit changed();
                return false;
            }
            continue;
        }
        if (!routers.contains(leg.profile)) {
            const auto router = resolveProfile(leg.profile);
            if (!RouteProvider::usesOfflineRouter(router)) {
                m_recalculationError = tr("The selected routing profile is unavailable.");
                emit changed();
                return false;
            }
            routers.insert(leg.profile, router);
            options.insert(leg.profile, m_map ? m_map->routePlanner()->optionsForProfile(leg.profile)
                                               : RouteProvider::Options());
        }
        legs.append(leg);
        if (rebuiltSegments.isEmpty() || rebuiltSegments.last() != segment)
            rebuiltSegments.append(segment);
    }
    if (m_maps.isEmpty()) {
        m_recalculationError = tr("Open an offline map to calculate the route.");
        emit changed();
        return false;
    }
    m_recalculating = true;
    m_recalculationControl = std::make_shared<RouteProvider::ApproximationProgress>();
    m_routingTimer.start();
    const auto revision = ++m_recalculationRevision;
    const auto routerGeneration = RouteProvider::pluginRouterGeneration();
    m_recalculationWorker.setFuture(QtConcurrent::run([legs, options, routers, rebuiltSegments,
                                                      maps = m_maps, revision, routerGeneration,
                                                      control = m_recalculationControl] {
        Recalculation result;
        result.revision = revision;
        result.routerGeneration = routerGeneration;
        result.rebuiltSegments = rebuiltSegments;
        for (qsizetype i = 0; i < legs.size(); ++i) {
            if (control->cancelled.load())
                return result;
            control->segmentOffset.store(float(i) / float(legs.size()));
            control->segmentScale.store(1.0f / float(legs.size()));
            const auto &leg = legs.at(i);
            auto route = RouteProvider::snapMeasurementLeg(maps, leg.start, leg.end, routers.value(leg.profile),
                                                            options.value(leg.profile), control);
            if (control->cancelled.load())
                return result;
            if (!route.error.isEmpty() || route.points.size() < 2) {
                result.error = route.error.isEmpty() ? QObject::tr("Route calculation failed.") : route.error;
                return result;
            }
            result.routes.insert(leg, std::move(route));
        }
        control->fraction.store(1);
        return result;
    }));
    emit changed();
    return true;
}

void MeasureRoute::retryRouting()
{
    if (!m_routingCancelled && m_routingError.isEmpty())
        return;
    invalidateRoutes();
    scheduleRoutes();
    emit changed();
}

bool MeasureRoute::load(const OsmAnd::GpxDocument &document, int segment, int route, const QString &sourceName)
{
    State next;
    const auto validSaved = [](const Gpx::TrkSegment &track, const Gpx::Route &controls) {
        if (track.points.size() < 2 || controls.points.size() < 2
            || track.routeSegments.isEmpty() || track.routeTypes.isEmpty())
            return false;
        for (const auto &point : track.points)
            if (!point || !coordinate({point->position.longitude, point->position.latitude}).isValid())
                return false;
        for (const auto &type : track.routeTypes)
            if (!type || type->tag.isEmpty())
                return false;
        qsizetype previous = -1;
        QSet<qsizetype> controlIndices;
        for (const auto &point : controls.points) {
            if (!point || !coordinate({point->position.longitude, point->position.latitude}).isValid())
                return false;
            bool ok = false;
            const auto index = point->getValues().value(QStringLiteral("trkpt_idx")).toLongLong(&ok);
            if (!ok || index < previous || index < 0 || index >= track.points.size())
                return false;
            previous = index;
            controlIndices.insert(index);
        }
        bool ok = false;
        if (controls.points.first()->getValues().value(QStringLiteral("trkpt_idx")).toLongLong(&ok) != 0
            || !ok || previous != track.points.size() - 1)
            return false;
        qsizetype covered = 0;
        bool firstPart = true;
        for (const auto &part : track.routeSegments) {
            if (!part)
                return false;
            bool startOk = false, lengthOk = false;
            const auto start = part->startTrackPointIndex.toLongLong(&startOk);
            const auto length = part->length.toLongLong(&lengthOk);
            if (!part->id.isEmpty()) {
                bool idOk = false;
                part->id.toLongLong(&idOk);
                if (!idOk)
                    return false;
            }
            const auto validTypeIndices = [&track](const QString &value) {
                if (value.isEmpty())
                    return true;
                for (const auto &item : value.split(u',', Qt::SkipEmptyParts)) {
                    bool ok = false;
                    const auto index = item.toLongLong(&ok);
                    if (!ok || index < 0 || index >= track.routeTypes.size())
                        return false;
                }
                return true;
            };
            bool pointTypesOk = true;
            for (const auto &group : part->pointTypes.split(u';'))
                pointTypesOk &= validTypeIndices(group);
            if (!validTypeIndices(part->types) || !validTypeIndices(part->names) || !pointTypesOk)
                return false;
            if (!startOk || !lengthOk || length < 2 || start < 0
                || (firstPart ? start != 0
                    : start != covered && !(start == covered + 1 && controlIndices.contains(start)))
                || start >= track.points.size()
                || length > track.points.size() - start)
                return false;
            const auto end = qsizetype(start + length - 1);
            if (end <= covered)
                return false;
            covered = end;
            firstPart = false;
        }
        return covered == track.points.size() - 1;
    };
    const auto appendPath = [&next](const auto &waypoints, bool routed = false,
                                    std::shared_ptr<const Gpx::TrkSegment> segment = {}) {
        bool first = true;
        for (const auto &waypoint : waypoints) {
            const QPointF point(waypoint->position.longitude, waypoint->position.latitude);
            if (!coordinate(point).isValid())
                continue;
            const auto profile = routed ? waypoint->getValues().value(QStringLiteral("profile")).toString()
                                        : QString();
            next.points.append({point, first, std::make_shared<SourcePoint>(SourcePoint{waypoint.shared_ptr(), segment}),
                                 profile});
            first = false;
        }
    };

    if (route >= 0) {
        if (route >= document.routes.size())
            return false;
        appendPath(document.routes.at(route)->points, true);
    } else {
        int index = 0;
        int routedIndex = 0;
        qsizetype segmentCount = 0;
        for (const auto &track : document.tracks)
            segmentCount += track->segments.size();
        // Our writer includes an empty route for a plain segment in a mixed
        // document. Other GPX producers omit those placeholders.
        const bool alignedRoutes = document.routes.size() == segmentCount;
        for (const auto &track : document.tracks) {
            for (const auto &path : track->segments) {
                const int routeIndex = alignedRoutes ? index : routedIndex;
                if (segment < 0 || segment == index) {
                    const auto previousPoints = next.points.size();
                    if (!path->routeSegments.isEmpty() && routeIndex < document.routes.size()
                        && !document.routes.at(routeIndex)->points.isEmpty()) {
                        appendPath(document.routes.at(routeIndex)->points, true, path.shared_ptr());
                        if (next.points.size() > previousPoints) {
                            if (validSaved(*path, *document.routes.at(routeIndex)))
                                next.savedSegments.append(std::make_shared<SavedSegment>(
                                    SavedSegment{path.shared_ptr(), document.routes.at(routeIndex).shared_ptr()}));
                            else
                                next.savedSegments.append(nullptr);
                        }
                    } else {
                        appendPath(path->points, false, path.shared_ptr());
                        if (next.points.size() > previousPoints)
                            next.savedSegments.append(nullptr);
                    }
                }
                if (!path->routeSegments.isEmpty())
                    ++routedIndex;
                ++index;
            }
        }
        if (segment < 0 && next.points.isEmpty()) {
            for (const auto &path : document.routes)
                appendPath(path->points, true);
        }
    }
    if (next.points.isEmpty())
        return false;
    next.profile = next.points.constLast().profile;

    auto source = std::make_shared<SourceDocument>();
    if (route < 0) {
        int index = 0;
        for (const auto &track : document.tracks) {
            if (segment < 0 || (segment >= index && segment < index + track->segments.size())) {
                source->track = track.shared_ptr();
                break;
            }
            index += track->segments.size();
        }
    }
    source->points = document.points;
    source->pointsGroups = document.pointsGroups;
    source->value = document.value;
    source->attributes = document.attributes;
    source->extensions = document.extensions;
    if (document.metadata) {
        source->metadata = std::make_shared<Gpx::Metadata>();
        auto &metadata = *source->metadata;
        metadata.name = document.metadata->name;
        metadata.description = document.metadata->description;
        metadata.links = document.metadata->links;
        metadata.keywords = document.metadata->keywords;
        metadata.timestamp = document.metadata->timestamp;
        metadata.author = document.metadata->author;
        metadata.copyright = document.metadata->copyright;
        metadata.bounds = document.metadata->bounds;
        copyExtensions(*document.metadata, metadata);
    }

    m_source = std::move(source);
    m_sourceName = sourceName;
    cancelApproximation();
    invalidateRoutes();
    m_state = std::move(next);
    m_state.serial = ++m_nextSerial;
    m_savedSerial = m_state.serial;
    m_undo.clear();
    m_redo.clear();
    scheduleRoutes();
    emit changed();
    return true;
}

std::shared_ptr<Gpx> MeasureRoute::toGpx() const
{
    if (m_state.points.isEmpty() || calculating() || !m_routingError.isEmpty()
        || m_approximating || !m_preview.isEmpty())
        return {};

    auto document = std::make_shared<Gpx>();
    const bool routed = hasRoutedLegs();
    document->creator = routed ? QStringLiteral("OsmAndRouterV2") : QStringLiteral("osmlin");
    if (m_source) {
        document->metadata = m_source->metadata;
        document->pointsGroups = m_source->pointsGroups;
        document->value = m_source->value;
        document->attributes = m_source->attributes;
        document->extensions = m_source->extensions;
        for (const auto &point : std::as_const(m_source->points))
            document->points.append(copyPoint(*point));
    }

    const auto track = std::make_shared<Gpx::Track>();
    if (m_source && m_source->track) {
        track->name = m_source->track->name;
        track->description = m_source->track->description;
        copyExtensions(*m_source->track, *track);
    }
    for (qsizetype first = 0; first < m_state.points.size();) {
        qsizetype end = first + 1;
        while (end < m_state.points.size() && !m_state.points.at(end).startsSegment)
            ++end;
        QList<QPointF> points;
        QList<QString> profiles;
        QList<RouteProvider::Route> legs;
        bool roadGeometry = false;
        for (qsizetype i = first; i < end; ++i) {
            points.append(m_state.points.at(i).location);
            profiles.append(m_state.points.at(i).profile);
            if (i + 1 < end) {
                const auto leg = m_routes.value(legAt(i));
                roadGeometry |= bool(leg.geometry);
                legs.append(leg);
            }
        }

        const auto segmentIndex = track->segments.size();
        const auto saved = segmentIndex < m_state.savedSegments.size()
            ? m_state.savedSegments.at(segmentIndex) : nullptr;
        if (saved) {
            const auto segment = std::make_shared<Gpx::TrkSegment>();
            segment->name = saved->segment->name;
            copyExtensions(*saved->segment, *segment);
            for (const auto &point : saved->segment->points)
                segment->points.append(copyPoint(*point));
            segment->routeSegments = saved->segment->routeSegments;
            segment->routeTypes = saved->segment->routeTypes;
            // The core parser reads route/types into typed fields but does not
            // retain those extension nodes. Reconstruct the standard GPX form.
            segment->extensions.removeIf([](const auto &extension) {
                return extension->name == QStringLiteral("route") || extension->name == QStringLiteral("types");
            });
            auto routeExtension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
            routeExtension->name = QStringLiteral("route");
            for (const auto &part : segment->routeSegments) {
                auto entry = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                entry->name = QStringLiteral("segment");
                const auto add = [&entry](const QString &key, const QString &value) {
                    if (!value.isEmpty())
                        entry->attributes.insert(key, value);
                };
                add(QStringLiteral("id"), part->id);
                add(QStringLiteral("length"), part->length);
                add(QStringLiteral("startTrkptIdx"), part->startTrackPointIndex);
                add(QStringLiteral("segmentTime"), part->segmentTime);
                add(QStringLiteral("speed"), part->speed);
                add(QStringLiteral("turnType"), part->turnType);
                add(QStringLiteral("turnAngle"), part->turnAngle);
                add(QStringLiteral("skipTurn"), part->skipTurn);
                add(QStringLiteral("turnLanes"), part->turnLanes);
                add(QStringLiteral("types"), part->types);
                add(QStringLiteral("pointTypes"), part->pointTypes);
                add(QStringLiteral("names"), part->names);
                routeExtension->subextensions.append(entry);
            }
            auto typesExtension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
            typesExtension->name = QStringLiteral("types");
            for (const auto &type : segment->routeTypes) {
                auto entry = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                entry->name = QStringLiteral("type");
                entry->attributes.insert(QStringLiteral("t"), type->tag);
                entry->attributes.insert(QStringLiteral("v"), type->value);
                typesExtension->subextensions.append(entry);
            }
            segment->extensions.append(routeExtension);
            segment->extensions.append(typesExtension);
            auto controls = std::make_shared<Gpx::Route>();
            controls->name = saved->controls->name;
            controls->description = saved->controls->description;
            copyExtensions(*saved->controls, *controls);
            for (const auto &point : saved->controls->points)
                controls->points.append(copyPoint(*point));
            track->segments.append(segment);
            document->routes.append(controls);
            first = end;
            continue;
        }
        const auto *matched = matchedSegment(segmentIndex, false);
        if (matched) {
            points = {points.first(), points.last()};
            profiles = {profiles.first(), profiles.last()};
            legs = {*matched};
        }
        QDateTime approximationStart;
        if (matched && m_state.points.at(first).source && m_state.points.at(first).source->waypoint)
            approximationStart = m_state.points.at(first).source->waypoint->timestamp;
        const auto output = (roadGeometry || matched)
            ? RouteProvider::exportMeasurement(points, profiles, legs, approximationStart) : nullptr;
        const auto segment = output ? output->tracks.first()->segments.first().shared_ptr()
                                     : std::make_shared<Gpx::TrkSegment>();
        std::shared_ptr<const Gpx::TrkSegment> original;
        for (qsizetype i = first; i < end && !original; ++i)
            if (m_state.points.at(i).source)
                original = m_state.points.at(i).source->segment;
        if (original) {
            segment->name = original->name;
            if (!output) {
                copyExtensions(*original, *segment);
                segment->extensions.removeIf([](const auto &extension) {
                    return extension->name == QStringLiteral("route") || extension->name == QStringLiteral("types");
                });
            } else {
                for (const auto &extension : original->extensions)
                    if (extension->name != QStringLiteral("route") && extension->name != QStringLiteral("types"))
                        segment->extensions.append(extension);
                segment->attributes = original->attributes;
                segment->value = original->value;
            }
        }
        const auto controls = output ? output->routes.first().shared_ptr() : std::make_shared<Gpx::Route>();
        if (matched)
            controls->points.clear();
        for (qsizetype i = first; i < end; ++i) {
            const auto &point = m_state.points.at(i);
            // The native writer normalizes point extensions, so give it a separate copy.
            auto waypoint = point.source ? copyPoint(*point.source->waypoint) : std::make_shared<Gpx::WptPt>();
            waypoint->position = {point.location.y(), point.location.x()};
            if (!output) {
                segment->points.append(waypoint);
                continue;
            }
            if (matched) {
                const auto &indices = matched->approximationIndices;
                if (indices.size() != end - first || indices.at(i - first) >= segment->points.size())
                    return {};
                waypoint->removeExtension(QStringLiteral("profile"));
                waypoint->removeExtension(QStringLiteral("trkpt_idx"));
                auto index = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                index->name = QStringLiteral("trkpt_idx");
                index->value = QString::number(indices.at(i - first));
                waypoint->addExtension(index);
                auto profile = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                profile->name = QStringLiteral("profile");
                profile->value = point.profile;
                waypoint->addExtension(profile);
                controls->points.append(waypoint);
                continue;
            }
            auto &control = controls->points[i - first];
            waypoint->removeExtension(QStringLiteral("profile"));
            waypoint->removeExtension(QStringLiteral("trkpt_idx"));
            waypoint->extensions.append(control->extensions);
            control = waypoint;
        }
        track->segments.append(segment);
        if (routed || matched)
            document->routes.append(controls);
        first = end;
    }
    document->tracks.append(track);
    return document;
}

double MeasureRoute::distanceMeters() const
{
    double distance = 0;
    qsizetype segment = 0;
    for (qsizetype first = 0; first < m_state.points.size(); ++segment) {
        qsizetype end = first + 1;
        while (end < m_state.points.size() && !m_state.points.at(end).startsSegment)
            ++end;
        if (const auto *matched = matchedSegment(segment, true)) {
            distance += matched->distance;
        } else if (const auto saved = m_state.savedSegments.value(segment)) {
            const auto &points = saved->segment->points;
            for (qsizetype i = 1; i < points.size(); ++i) {
                const auto &from = points.at(i - 1)->position;
                const auto &to = points.at(i)->position;
                distance += QGeoCoordinate(from.latitude, from.longitude)
                    .distanceTo(QGeoCoordinate(to.latitude, to.longitude));
            }
        } else {
            for (qsizetype i = first + 1; i < end; ++i) {
                const auto leg = legAt(i - 1);
                const auto route = m_routes.constFind(leg);
                distance += route != m_routes.cend() && route->error.isEmpty()
                    ? route->distance : coordinate(leg.start).distanceTo(coordinate(leg.end));
            }
        }
        first = end;
    }
    return distance;
}

void MeasureRoute::setSelectedIndex(int index)
{
    if ((index == -1 || contains(index)) && index != m_state.selected) {
        m_state.selected = index;
        emit changed();
    }
}

bool MeasureRoute::contains(int index) const
{
    return index >= 0 && index < m_state.points.size();
}

bool MeasureRoute::insert(int index, const QPointF &point, bool afterSelectedPoint)
{
    if (!coordinate(point).isValid())
        return false;
    State next = m_state;
    const bool appending = index == next.points.size();
    const bool newSegment = appending && (next.startingSegment || next.trailingGap);
    const bool followsGap = index > 0 && index < next.points.size() && next.points.at(index).startsSegment;
    QString profile = next.profile;
    if (followsGap && index > 1)
        profile = next.points.at(index - 2).profile;
    else if (index > 0 && (!appending || (afterSelectedPoint && !newSegment)))
        profile = next.points.at(index - 1).profile;
    if (followsGap && index > 1)
        next.points[index - 1].profile = profile;
    if (index > 0 && appending && !newSegment)
        next.points.last().profile = profile;
    next.points.insert(index, Point{point, index == 0 || newSegment, {}, profile});
    if (index == 0 && next.points.size() > 1)
        next.points[1].startsSegment = false;
    next.selected = index;
    if (appending) {
        next.startingSegment = false;
        next.trailingGap = false;
    }
    commit(std::move(next));
    return true;
}

bool MeasureRoute::append(const QPointF &point)
{
    return insert(m_state.points.size(), point);
}

bool MeasureRoute::addMapPoint(const QPointF &point, int index, const QString &mode)
{
    // Android compares a new, unnamed map point with the last point before
    // the insertion cursor, not necessarily the last point of the route.
    const int before = mode == QLatin1String("before") ? index
        : mode == QLatin1String("after") ? index + 1 : m_state.points.size();
    if ((mode == QLatin1String("before") || mode == QLatin1String("after")) && !contains(index))
        return false;
    if (before > 0) {
        const auto &previous = m_state.points.at(before - 1);
        const auto *source = previous.source ? previous.source->waypoint.get() : nullptr;
        if (previous.location.x() == point.x() && previous.location.y() == point.y()
            && (!source || (source->name.isNull() && source->type.isNull()
                            && source->description.isNull())))
            return false;
    }
    if (mode == QLatin1String("before"))
        return addBefore(index, point);
    if (mode == QLatin1String("after"))
        return addAfter(index, point);
    return append(point);
}

bool MeasureRoute::addBefore(int index, const QPointF &point)
{
    if (!contains(index) || !coordinate(point).isValid())
        return false;
    State next = m_state;
    const bool startsSegment = next.points.at(index).startsSegment;
    next.points[index].startsSegment = false;
    // Android ADD_BEFORE inherits the selected following point's profile,
    // rather than the profile of the leg preceding that point.
    const bool followingIsGap = index + 1 < next.points.size()
        ? next.points.at(index + 1).startsSegment : next.trailingGap;
    const auto profile = followingIsGap ? QString() : next.points.at(index).profile;
    next.points.insert(index, Point{point, startsSegment, {}, profile});
    next.selected = index;
    commit(std::move(next));
    return true;
}

bool MeasureRoute::addAfter(int index, const QPointF &point)
{
    return contains(index) && insert(index + 1, point, true);
}

bool MeasureRoute::movePoint(int index, const QPointF &point)
{
    if (!contains(index) || !coordinate(point).isValid() || m_state.points.at(index).location == point)
        return false;
    State next = m_state;
    next.points[index].location = point;
    next.selected = index;
    commit(std::move(next));
    return true;
}

bool MeasureRoute::canReorderPoint(int from, int to) const
{
    return contains(from) && contains(to) && from != to;
}

bool MeasureRoute::reorderPoint(int from, int to)
{
    if (!canReorderPoint(from, to))
        return false;
    State next = m_state;
    QList<bool> gapAfter;
    gapAfter.reserve(next.points.size());
    for (int i = 0; i < next.points.size(); ++i)
        gapAfter.append(i + 1 < next.points.size() ? next.points.at(i + 1).startsSegment
                                                   : next.trailingGap || next.startingSegment);
    next.points.move(from, to);
    gapAfter.move(from, to);
    for (int i = 0; i < next.points.size(); ++i)
        next.points[i].startsSegment = i == 0 || gapAfter.at(i - 1);
    next.trailingGap = gapAfter.last();
    next.startingSegment = false;
    next.selected = to;
    commit(std::move(next));
    return true;
}

bool MeasureRoute::removePoint(int index)
{
    if (!contains(index))
        return false;
    State next = m_state;
    const bool startsSegment = next.points.at(index).startsSegment;
    const bool removedLast = index == next.points.size() - 1;
    const bool precedingGap = removedLast && startsSegment;
    next.points.removeAt(index);
    if (next.points.isEmpty())
        next.trailingGap = false;
    else if (removedLast)
        next.trailingGap = next.trailingGap || precedingGap;
    if (next.points.size() < 2)
        next.startingSegment = false;
    if (startsSegment && index < next.points.size())
        next.points[index].startsSegment = true;
    if (next.selected == index)
        next.selected = std::min<qsizetype>(index, next.points.size() - 1);
    else if (next.selected > index)
        --next.selected;
    commit(std::move(next));
    return true;
}

bool MeasureRoute::startsSegment(int index) const
{
    return contains(index) && m_state.points.at(index).startsSegment;
}

int MeasureRoute::adjacentBoundary(int index) const
{
    if (index > 0 && startsSegment(index))
        return index;
    return startsSegment(index + 1) ? index + 1 : -1;
}

bool MeasureRoute::hasLegAt(int index, bool incoming) const
{
    if (!contains(index))
        return false;
    const int start = incoming ? index - 1 : index;
    return contains(start) && contains(start + 1) && !startsSegment(start + 1);
}

bool MeasureRoute::canEditPoint(int index, PointOperation operation) const
{
    if (!contains(index))
        return false;
    switch (operation) {
    case TrimBefore:
        return hasLegAt(index, true);
    case TrimAfter:
        return hasLegAt(index, false);
    case SplitBefore:
        return hasLegAt(index, true) && hasLegAt(index - 1, true) && hasLegAt(index, false);
    case SplitAfter:
        return hasLegAt(index, true) && hasLegAt(index, false) && hasLegAt(index + 1, false);
    case JoinSegments:
        return adjacentBoundary(index) >= 0;
    case NewSegment:
        return index > 0 && index == m_state.points.size() - 1 && !m_state.startingSegment;
    }
    return false;
}

bool MeasureRoute::editPoint(int index, PointOperation operation)
{
    if (!canEditPoint(index, operation))
        return false;

    State next = m_state;
    switch (operation) {
    case TrimBefore:
        next.points.remove(0, index);
        next.points.first().startsSegment = true;
        break;
    case TrimAfter:
        if (index + 1 < next.points.size())
            next.trailingGap = false;
        next.points.resize(index + 1);
        break;
    case SplitBefore:
        next.points[index].startsSegment = true;
        break;
    case SplitAfter:
        next.points[index + 1].startsSegment = true;
        break;
    case JoinSegments: {
        const int boundary = adjacentBoundary(index);
        next.points[boundary].startsSegment = false;
        next.points[boundary - 1].profile.clear();
        break;
    }
    case NewSegment:
        break;
    }
    next.startingSegment = operation == NewSegment;
    next.selected = -1;
    commit(std::move(next));
    return true;
}

bool MeasureRoute::reverse()
{
    if (m_state.points.size() < 2)
        return false;
    State next = m_state;
    std::reverse(next.points.begin(), next.points.end());
    // Android copies each preceding point's profile, including a gap, to
    // the reversed point. The old first point retains its own terminal state.
    QList<bool> reversedGaps;
    reversedGaps.reserve(next.points.size());
    for (qsizetype i = 0; i < next.points.size(); ++i) {
        const auto originalIndex = next.points.size() - i - 1;
        const bool gap = originalIndex > 0
            ? m_state.points.at(originalIndex).startsSegment
            : m_state.points.at(1).startsSegment;
        reversedGaps.append(gap);
        auto &point = next.points[i];
        point.startsSegment = i == 0 || reversedGaps.at(i - 1);
        point.profile = originalIndex > 0
            ? m_state.points.at(originalIndex - 1).profile : m_state.points.first().profile;
    }
    next.trailingGap = reversedGaps.last();
    next.startingSegment = false;
    // Android takes the editing mode from the final reversed point.
    // A gap or a profile without an offline router falls back to straight lines.
    const auto &lastProfile = next.points.constLast().profile;
    next.profile = !next.trailingGap && RouteProvider::usesOfflineRouter(resolveProfile(lastProfile))
        ? lastProfile : QString();
    if (next.selected >= 0)
        next.selected = next.points.size() - 1 - next.selected;
    commit(std::move(next));
    return true;
}

bool MeasureRoute::setRoutingProfile(const QString &profile, ProfileScope scope)
{
    if ((!profile.isEmpty() && !RouteProvider::usesOfflineRouter(resolveProfile(profile)))
        || scope < NewPoints || scope > OutgoingLeg)
        return false;
    if (pointRoutingRestricted() && scope != NewPoints && scope != EntireRoute)
        return false;
    if (scope == BeforePoint && !hasLegAt(m_state.selected, true))
        return false;
    if (scope == AfterPoint && !hasLegAt(m_state.selected, false))
        return false;
    const bool singleLeg = scope == IncomingLeg || scope == OutgoingLeg;
    if (singleLeg && !hasLegAt(m_state.selected, scope == IncomingLeg))
        return false;

    State next = m_state;
    const auto first = scope == IncomingLeg ? next.selected - 1
        : scope == AfterPoint || scope == OutgoingLeg ? next.selected : 0;
    const auto end = singleLeg ? first + 1 : scope == NewPoints ? 0
        : scope == BeforePoint ? next.selected : next.points.size();
    bool changed = false;
    for (qsizetype i = first; i < end; ++i) {
        const bool gap = i + 1 < next.points.size()
            ? next.points.at(i + 1).startsSegment : next.trailingGap || next.startingSegment;
        if (gap)
            continue;
        changed |= next.points.at(i).profile != profile;
        next.points[i].profile = profile;
    }

    next.profile = profile;
    if (scope != NewPoints && !next.points.isEmpty()
        && !next.trailingGap && !next.startingSegment) {
        const auto &lastProfile = next.points.constLast().profile;
        next.profile = RouteProvider::usesOfflineRouter(resolveProfile(lastProfile))
            ? lastProfile : QString();
    }
    if (changed || next.profile != m_state.profile) {
        commit(std::move(next));
        return true;
    }
    return false;
}

bool MeasureRoute::clear()
{
    if (m_state.points.isEmpty())
        return false;
    commit({{}, -1, m_state.profile});
    return true;
}

bool MeasureRoute::undo()
{
    if (!canUndo())
        return false;
    cancelRecalculation();
    cancelApproximation();
    m_routingCancelled = false;
    m_redo.append(std::move(m_state));
    m_state = m_undo.takeLast();
    scheduleRoutes();
    emit changed();
    return true;
}

bool MeasureRoute::redo()
{
    if (!canRedo())
        return false;
    cancelRecalculation();
    cancelApproximation();
    m_routingCancelled = false;
    m_undo.append(std::move(m_state));
    m_state = m_redo.takeLast();
    scheduleRoutes();
    emit changed();
    return true;
}

void MeasureRoute::reset()
{
    cancelApproximation();
    m_state = {};
    m_nextSerial = 0;
    m_savedSerial = 0;
    m_source.reset();
    m_sourceName.clear();
    m_undo.clear();
    m_redo.clear();
    invalidateRoutes();
    scheduleRoutes();
    emit changed();
}

void MeasureRoute::markSaved()
{
    m_savedSerial = m_state.serial;
    emit changed();
}

void MeasureRoute::commit(State next)
{
    cancelRecalculation();
    cancelApproximation();
    m_routingCancelled = false;
    next.matchedSegments.clear();
    next.savedSegments.clear();
    // Keep the geometry of untouched segments when another segment is edited.
    QList<QPair<qsizetype, qsizetype>> oldRanges;
    for (qsizetype first = 0; first < m_state.points.size();) {
        qsizetype end = first + 1;
        while (end < m_state.points.size() && !m_state.points.at(end).startsSegment)
            ++end;
        oldRanges.append({first, end});
        first = end;
    }
    const auto storedSegments = qMax(m_state.savedSegments.size(), m_state.matchedSegments.size());
    for (qsizetype first = 0; first < next.points.size();) {
        qsizetype end = first + 1;
        while (end < next.points.size() && !next.points.at(end).startsSegment)
            ++end;
        std::shared_ptr<const SavedSegment> retained;
        RouteProvider::Route retainedMatch;
        for (qsizetype segment = 0; segment < oldRanges.size() && segment < storedSegments; ++segment) {
            const auto [oldFirst, oldEnd] = oldRanges.at(segment);
            const auto saved = m_state.savedSegments.value(segment);
            const auto *matched = matchedSegment(segment, false);
            if ((!saved && !matched) || oldEnd - oldFirst != end - first)
                continue;
            bool same = true;
            for (qsizetype i = 0; i < end - first; ++i) {
                const auto &a = m_state.points.at(oldFirst + i);
                const auto &b = next.points.at(first + i);
                if (a.location != b.location || a.profile != b.profile || a.source != b.source) {
                    same = false;
                    break;
                }
            }
            if (same) {
                retained = saved;
                if (matched)
                    retainedMatch = *matched;
                break;
            }
        }
        next.savedSegments.append(retained);
        next.matchedSegments.append(std::move(retainedMatch));
        first = end;
    }
    next.serial = ++m_nextSerial;
    m_undo.append(std::move(m_state));
    m_state = std::move(next);
    m_redo.clear();
    scheduleRoutes();
    emit changed();
}

bool MeasureRoute::previewApproximation(const QString &profile, double distance)
{
    const auto router = resolveProfile(profile);
    if (m_approximating || m_recalculating || profile.isEmpty() || !RouteProvider::usesOfflineRouter(router)
        || m_state.points.size() < 2)
        return false;
    QList<QList<QPointF>> paths;
    for (const auto &point : m_state.points) {
        if (paths.isEmpty() || point.startsSegment)
            paths.append(QList<QPointF>());
        paths.last().append(point.location);
    }
    bool hasPath = false;
    for (const auto &path : paths)
        hasPath |= path.size() >= 2;
    if (!hasPath) {
        m_approximationError = tr("At least one segment needs two points.");
        emit changed();
        return false;
    }
    m_preview.clear();
    m_approximationError.clear();
    m_previewProfile = profile;
    m_previewRouterGeneration = RouteProvider::pluginRouterGeneration();
    m_approximating = true;
    m_approximationProgress = std::make_shared<RouteProvider::ApproximationProgress>();
    m_approximationTimer.start();
    const int revision = ++m_approximationRevision;
    const auto options = m_map ? m_map->routePlanner()->optionsForProfile(profile) : RouteProvider::Options();
    m_approximationWorker.setFuture(QtConcurrent::run([paths, maps = m_maps, router, distance, options, revision, progress = m_approximationProgress, approximation = m_approximation] {
        ApproximationResult result;
        result.revision = revision;
        QString unmatchedError;
        bool hasMatch = false;
        for (qsizetype i = 0; i < paths.size(); ++i) {
            const auto &path = paths.at(i);
            if (progress->cancelled.load())
                return result;
            progress->segmentOffset.store(float(i) / float(paths.size()));
            progress->segmentScale.store(1.0f / float(paths.size()));
            progress->fraction.store(float(i) / float(paths.size()));
            if (path.size() == 1) {
                result.segments.append(RouteProvider::Route{});
                continue;
            }
            auto route = approximation(maps, path, router, distance, options, progress);
            if (route.approximationUnmatched) {
                unmatchedError = route.error;
                result.segments.append(RouteProvider::Route{});
                continue;
            }
            if (!route.error.isEmpty()) {
                result.error = route.error;
                result.segments.clear();
                return result;
            }
            hasMatch = true;
            result.segments.append(std::move(route));
        }
        if (!hasMatch) {
            result.error = unmatchedError;
            result.segments.clear();
        }
        progress->fraction.store(1);
        return result;
    }));
    emit changed();
    return true;
}

void MeasureRoute::cancelApproximation()
{
    invalidateApproximation();
    emit changed();
}

void MeasureRoute::invalidateApproximation()
{
    if (m_approximationProgress)
        m_approximationProgress->cancelled.store(true);
    ++m_approximationRevision;
    m_preview.clear();
    m_approximationError.clear();
}

bool MeasureRoute::applyApproximation()
{
    if (m_approximating || m_preview.isEmpty()
        || m_previewRouterGeneration != RouteProvider::pluginRouterGeneration()
        || !RouteProvider::usesOfflineRouter(resolveProfile(m_previewProfile)))
        return false;
    cancelRecalculation();
    m_undo.append(m_state);
    m_state.serial = ++m_nextSerial;
    m_redo.clear();
    m_state.matchedSegments.resize(m_preview.size());
    qsizetype segment = 0;
    for (qsizetype first = 0; first < m_state.points.size(); ++segment) {
        qsizetype end = first + 1;
        while (end < m_state.points.size() && !m_state.points.at(end).startsSegment)
            ++end;
        if (m_preview.at(segment).geometry) {
            m_state.matchedSegments[segment] = std::move(m_preview[segment]);
            if (segment < m_state.savedSegments.size())
                m_state.savedSegments[segment].reset();
            for (qsizetype i = first; i < end; ++i)
                m_state.points[i].profile = m_previewProfile;
        }
        first = end;
    }
    m_state.profile = m_previewProfile;
    m_preview.clear();
    scheduleRoutes();
    emit changed();
    return true;
}
