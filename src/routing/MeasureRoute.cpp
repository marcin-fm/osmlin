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

struct MeasurementEditState::SourcePoint {
    std::shared_ptr<const Gpx::WptPt> waypoint;
    std::shared_ptr<const Gpx::TrkSegment> segment;
};

struct MeasurementEditState::SavedSegment {
    std::shared_ptr<const Gpx::TrkSegment> segment;
    std::shared_ptr<const Gpx::Route> controls;
};

struct MeasurementEditState::SourceDocument {
    OsmAnd::Ref<Gpx::Metadata> metadata;
    std::shared_ptr<const Gpx::Track> track;
    QList<OsmAnd::Ref<Gpx::WptPt>> points;
    QMap<QString, OsmAnd::Ref<Gpx::PointsGroup>> pointsGroups;
    QString value;
    QHash<QString, QString> attributes;
    QList<OsmAnd::Ref<OsmAnd::GpxExtensions::GpxExtension>> extensions;
};

namespace {
MeasurementEditState::PointOperation editOperation(MeasureRoute::PointOperation operation)
{
    switch (operation) {
    case MeasureRoute::TrimBefore: return MeasurementEditState::PointOperation::TrimBefore;
    case MeasureRoute::TrimAfter: return MeasurementEditState::PointOperation::TrimAfter;
    case MeasureRoute::SplitBefore: return MeasurementEditState::PointOperation::SplitBefore;
    case MeasureRoute::SplitAfter: return MeasurementEditState::PointOperation::SplitAfter;
    case MeasureRoute::JoinSegments: return MeasurementEditState::PointOperation::JoinSegments;
    case MeasureRoute::NewSegment: return MeasurementEditState::PointOperation::NewSegment;
    }
    return static_cast<MeasurementEditState::PointOperation>(-1);
}

MeasurementEditState::ProfileScope profileScope(MeasureRoute::ProfileScope scope)
{
    switch (scope) {
    case MeasureRoute::NewPoints: return MeasurementEditState::ProfileScope::NewPoints;
    case MeasureRoute::EntireRoute: return MeasurementEditState::ProfileScope::EntireRoute;
    case MeasureRoute::BeforePoint: return MeasurementEditState::ProfileScope::BeforePoint;
    case MeasureRoute::AfterPoint: return MeasurementEditState::ProfileScope::AfterPoint;
    case MeasureRoute::IncomingLeg: return MeasurementEditState::ProfileScope::IncomingLeg;
    case MeasureRoute::OutgoingLeg: return MeasurementEditState::ProfileScope::OutgoingLeg;
    }
    return static_cast<MeasurementEditState::ProfileScope>(-1);
}
}

MeasureRoute::MeasureRoute(QObject *parent)
    : MeasureRoute(RouteProvider::approximateTrack, parent)
{
}

MeasureRoute::MeasureRoute(ApproximationFunction approximation, QObject *parent)
    : QObject(parent),
      m_approximation(std::move(approximation))
{
    connect(&m_approximation, &MeasurementApproximation::progressChanged, this, &MeasureRoute::changed);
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
                m_edit.installRecalculated(result.rebuiltSegments);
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
    connect(&m_approximation, &MeasurementApproximation::finished, this,
            [this](const MeasurementApproximation::Result &result, bool current) {
        if (current) {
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
    for (const auto &choice : m_profiles->availableRoutingChoices()) {
        if (choice.routingProfile == QLatin1String("public_transport")
            || !RouteProvider::usesOfflineRouter(choice.routingProfile))
            continue;
        result.append(QVariantMap{{QStringLiteral("id"), choice.id},
                                  {QStringLiteral("name"), choice.name},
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
    m_approximation.cancel();
    if (m_recalculationControl)
        m_recalculationControl->cancelled.store(true);
    m_worker.waitForFinished();
    m_approximation.waitForFinished();
    m_recalculationWorker.waitForFinished();
}

double MeasureRoute::approximationProgress() const
{
    return m_approximation.progress();
}

bool MeasureRoute::pointRoutingRestricted() const
{
    if (!m_edit.source || m_edit.view().skipApproximationWarning || m_edit.view().points.size() <= 2)
        return false;
    return std::none_of(m_edit.view().points.cbegin(), m_edit.view().points.cend(),
                        [](const auto &point) { return !point.profile.isEmpty(); });
}

bool MeasureRoute::approximationWarningNeeded() const
{
    return pointRoutingRestricted()
        && std::any_of(m_edit.view().points.cbegin(), m_edit.view().points.cend(), [](const auto &point) {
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
    auto next = m_edit.view();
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
    result.reserve(m_edit.view().points.size());
    for (const auto &point : m_edit.view().points)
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
    const auto &start = m_edit.view().points.at(index);
    const auto &end = m_edit.view().points.at(index + 1);
    return {start.location, end.location, end.startsSegment ? QString() : start.profile};
}

bool MeasureRoute::hasRoutedLegs() const
{
    for (const auto &segment : m_edit.view().savedSegments)
        if (segment)
            return true;
    for (const auto &segment : m_edit.view().matchedSegments)
        if (segment.geometry)
            return true;
    for (qsizetype i = 0; i + 1 < m_edit.view().points.size(); ++i)
        if (!legAt(i).profile.isEmpty())
            return true;
    return false;
}

bool MeasureRoute::canRecalculate() const
{
    if (calculating() || m_workerRunning || m_approximation.running() || !m_preview.isEmpty())
        return false;
    for (qsizetype i = 0; i + 1 < m_edit.view().points.size(); ++i) {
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
    if (index < m_edit.view().matchedSegments.size() && m_edit.view().matchedSegments.at(index).geometry)
        return &m_edit.view().matchedSegments.at(index);
    return nullptr;
}

QList<QList<QPointF>> MeasureRoute::geometry() const
{
    QList<QList<QPointF>> paths;
    for (qsizetype i = 0; i < m_edit.view().points.size(); ++i) {
        const auto &point = m_edit.view().points.at(i);
        if (i == 0 || point.startsSegment) {
            paths.append(QList<QPointF>{point.location});
            continue;
        }
        const auto leg = legAt(i - 1);
        auto &path = paths.last();
        const auto route = m_routes.constFind(leg);
        if (route != m_routes.cend() && !route->points.isEmpty()) {
            if (i == 1 || m_edit.view().points.at(i - 1).startsSegment)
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
        const auto saved = m_edit.view().savedSegments.value(i);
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
    for (qsizetype i = 0; i + 1 < m_edit.view().points.size(); ++i) {
        if (i > 0 && m_edit.view().points.at(i).startsSegment)
            ++segmentIndex;
        if ((segmentIndex < m_edit.view().savedSegments.size() && m_edit.view().savedSegments.at(segmentIndex))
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
    for (qsizetype i = 0; i + 1 < m_edit.view().points.size(); ++i) {
        if (i > 0 && m_edit.view().points.at(i).startsSegment)
            ++segment;
        if (m_edit.view().points.at(i + 1).startsSegment)
            continue;
        const auto leg = legAt(i);
        if (leg.profile.isEmpty() || leg.start == leg.end) {
            if (m_edit.view().savedSegments.value(segment) || matchedSegment(segment, false)) {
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

    m_edit.source = std::move(source);
    m_edit.sourceName = sourceName;
    cancelApproximation();
    invalidateRoutes();
    m_edit.installLoaded(std::move(next));
    scheduleRoutes();
    emit changed();
    return true;
}

std::shared_ptr<Gpx> MeasureRoute::toGpx() const
{
    if (m_edit.view().points.isEmpty() || calculating() || !m_routingError.isEmpty()
        || m_approximation.running() || !m_preview.isEmpty())
        return {};

    auto document = std::make_shared<Gpx>();
    const bool routed = hasRoutedLegs();
    document->creator = routed ? QStringLiteral("OsmAndRouterV2") : QStringLiteral("osmlin");
    if (m_edit.source) {
        document->metadata = m_edit.source->metadata;
        document->pointsGroups = m_edit.source->pointsGroups;
        document->value = m_edit.source->value;
        document->attributes = m_edit.source->attributes;
        document->extensions = m_edit.source->extensions;
        for (const auto &point : std::as_const(m_edit.source->points))
            document->points.append(copyPoint(*point));
    }

    const auto track = std::make_shared<Gpx::Track>();
    if (m_edit.source && m_edit.source->track) {
        track->name = m_edit.source->track->name;
        track->description = m_edit.source->track->description;
        copyExtensions(*m_edit.source->track, *track);
    }
    for (qsizetype first = 0; first < m_edit.view().points.size();) {
        qsizetype end = first + 1;
        while (end < m_edit.view().points.size() && !m_edit.view().points.at(end).startsSegment)
            ++end;
        QList<QPointF> points;
        QList<QString> profiles;
        QList<RouteProvider::Route> legs;
        bool roadGeometry = false;
        for (qsizetype i = first; i < end; ++i) {
            points.append(m_edit.view().points.at(i).location);
            profiles.append(m_edit.view().points.at(i).profile);
            if (i + 1 < end) {
                const auto leg = m_routes.value(legAt(i));
                roadGeometry |= bool(leg.geometry);
                legs.append(leg);
            }
        }

        const auto segmentIndex = track->segments.size();
        const auto saved = segmentIndex < m_edit.view().savedSegments.size()
            ? m_edit.view().savedSegments.at(segmentIndex) : nullptr;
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
        if (matched && m_edit.view().points.at(first).source && m_edit.view().points.at(first).source->waypoint)
            approximationStart = m_edit.view().points.at(first).source->waypoint->timestamp;
        const auto output = (roadGeometry || matched)
            ? RouteProvider::exportMeasurement(points, profiles, legs, approximationStart) : nullptr;
        const auto segment = output ? output->tracks.first()->segments.first().shared_ptr()
                                     : std::make_shared<Gpx::TrkSegment>();
        std::shared_ptr<const Gpx::TrkSegment> original;
        for (qsizetype i = first; i < end && !original; ++i)
            if (m_edit.view().points.at(i).source)
                original = m_edit.view().points.at(i).source->segment;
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
            const auto &point = m_edit.view().points.at(i);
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
    for (qsizetype first = 0; first < m_edit.view().points.size(); ++segment) {
        qsizetype end = first + 1;
        while (end < m_edit.view().points.size() && !m_edit.view().points.at(end).startsSegment)
            ++end;
        if (const auto *matched = matchedSegment(segment, true)) {
            distance += matched->distance;
        } else if (const auto saved = m_edit.view().savedSegments.value(segment)) {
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
    if (m_edit.select(index))
        emit changed();
}

bool MeasureRoute::contains(int index) const
{
    return m_edit.contains(index);
}

bool MeasureRoute::insert(int index, const QPointF &point, bool afterSelectedPoint)
{
    return m_edit.insert(index, point, afterSelectedPoint, [this](State next) { commit(std::move(next)); });
}

bool MeasureRoute::append(const QPointF &point)
{
    return m_edit.append(point, [this](State next) { commit(std::move(next)); });
}

bool MeasureRoute::addMapPoint(const QPointF &point, int index, const QString &mode)
{
    // Android compares a new, unnamed map point with the last point before
    // the insertion cursor, not necessarily the last point of the route.
    const int before = mode == QLatin1String("before") ? index
        : mode == QLatin1String("after") ? index + 1 : m_edit.view().points.size();
    if ((mode == QLatin1String("before") || mode == QLatin1String("after")) && !contains(index))
        return false;
    if (before > 0) {
        const auto &previous = m_edit.view().points.at(before - 1);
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
    return m_edit.addBefore(index, point, [this](State next) { commit(std::move(next)); });
}

bool MeasureRoute::addAfter(int index, const QPointF &point)
{
    return m_edit.addAfter(index, point, [this](State next) { commit(std::move(next)); });
}

bool MeasureRoute::movePoint(int index, const QPointF &point)
{
    return m_edit.movePoint(index, point, [this](State next) { commit(std::move(next)); });
}

bool MeasureRoute::canReorderPoint(int from, int to) const
{
    return m_edit.canReorderPoint(from, to);
}

bool MeasureRoute::reorderPoint(int from, int to)
{
    return m_edit.reorderPoint(from, to, [this](State next) { commit(std::move(next)); });
}

bool MeasureRoute::removePoint(int index)
{
    return m_edit.removePoint(index, [this](State next) { commit(std::move(next)); });
}

bool MeasureRoute::startsSegment(int index) const
{
    return m_edit.startsSegment(index);
}

int MeasureRoute::adjacentBoundary(int index) const
{
    return m_edit.adjacentBoundary(index);
}

bool MeasureRoute::hasLegAt(int index, bool incoming) const
{
    return m_edit.hasLegAt(index, incoming);
}

bool MeasureRoute::canEditPoint(int index, PointOperation operation) const
{
    return m_edit.canEditPoint(index, editOperation(operation));
}

bool MeasureRoute::editPoint(int index, PointOperation operation)
{
    return m_edit.editPoint(index, editOperation(operation), [this](State next) { commit(std::move(next)); });
}

bool MeasureRoute::reverse()
{
    return m_edit.reverse([this](const QString &value) { return resolveProfile(value); }, [this](State next) { commit(std::move(next)); });
}

bool MeasureRoute::setRoutingProfile(const QString &profile, ProfileScope scope)
{
    return m_edit.setRoutingProfile(profile, profileScope(scope), pointRoutingRestricted(), [this](const QString &value) { return resolveProfile(value); }, [this](State next) { commit(std::move(next)); });
}

bool MeasureRoute::clear()
{
    return m_edit.clear([this](State next) { commit(std::move(next)); });
}

bool MeasureRoute::undo()
{
    if (!canUndo())
        return false;
    cancelRecalculation();
    cancelApproximation();
    m_routingCancelled = false;
    m_edit.undo();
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
    m_edit.redo();
    scheduleRoutes();
    emit changed();
    return true;
}

void MeasureRoute::reset()
{
    cancelApproximation();
    m_edit.reset();
    invalidateRoutes();
    scheduleRoutes();
    emit changed();
}

void MeasureRoute::markSaved()
{
    m_edit.markSaved();
    emit changed();
}

void MeasureRoute::commit(State next)
{
    cancelRecalculation();
    cancelApproximation();
    m_routingCancelled = false;
    m_edit.installEdit(std::move(next));
    scheduleRoutes();
    emit changed();
}

bool MeasureRoute::previewApproximation(const QString &profile, double distance)
{
    const auto router = resolveProfile(profile);
    if (m_approximation.running() || m_recalculating || profile.isEmpty() || !RouteProvider::usesOfflineRouter(router)
        || m_edit.view().points.size() < 2)
        return false;
    QList<QList<QPointF>> paths;
    for (const auto &point : m_edit.view().points) {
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
    const auto options = m_map ? m_map->routePlanner()->optionsForProfile(profile) : RouteProvider::Options();
    m_approximation.start({paths, m_maps, router, distance, options, m_previewRouterGeneration});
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
    m_approximation.cancel();
    m_preview.clear();
    m_approximationError.clear();
}

bool MeasureRoute::applyApproximation()
{
    if (m_approximation.running() || m_preview.isEmpty()
        || m_previewRouterGeneration != RouteProvider::pluginRouterGeneration()
        || !RouteProvider::usesOfflineRouter(resolveProfile(m_previewProfile)))
        return false;
    cancelRecalculation();
    m_edit.installApproximation(m_preview, m_previewProfile);
    m_preview.clear();
    scheduleRoutes();
    emit changed();
    return true;
}
