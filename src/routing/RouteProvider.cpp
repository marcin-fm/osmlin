#include <OsmAndCore/QtExtensions.h>

#include "RouteGeometry.h"
#include "native/NativeRouter.h"
#include "plugins/PluginRouterRegistry.h"
#include "online/OnlineRouteProvider.h"
#include "offline-maps/MapCatalog.h"
#include "provider/RouteProviderInternal.h"
#include "provider/RouteGpxExporter.h"
#include "provider/RouteProfileCatalog.h"
#include "provider/TransitItineraryRouter.h"

#include <OsmAndCore.h>
#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/ICoreResourcesProvider.h>
#include <OsmAndCore/Utilities.h>
#include <binaryRoutePlanner.h>
#include <gpxRouteApproximation.h>
#include <routeCalculationProgress.h>
#include <routePlannerFrontEnd.h>
#include <routeSegment.h>
#include <routeSegmentResult.h>

#include <QDir>
#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QGeoCoordinate>
#include <QMutex>
#include <QSet>
#include <QTemporaryFile>
#include <QTimer>
#include <QtMath>

#include <algorithm>
#include <numeric>
#include <cmath>
#include <iterator>
#include <limits>
#include <mutex>

using namespace RouteProviderInternal;

namespace {

using PluginRouterRegistry::PluginRouter;
using PluginRouterRegistry::findPluginRouter;

class TrackApproximationProgress final : public RouteCalculationProgress {
public:
    explicit TrackApproximationProgress(std::shared_ptr<RouteProvider::ApproximationProgress> progress)
        : state(std::move(progress)) {}

    bool isCancelled() override { return state->cancelled.load() || cancelled; }

    void updateStatus(float from, int directQueue, float to, int reverseQueue) override
    {
        RouteCalculationProgress::updateStatus(from, directQueue, to, reverseQueue);
        if (total <= 0)
            report(std::clamp(getLinearProgress() / 100.0f, 0.0f, 1.0f));
    }

    void updateTotalApproximateDistance(float distance) override
    {
        RouteCalculationProgress::updateTotalApproximateDistance(distance);
        total = distance;
    }

    void updateApproximatedDistance(float distance) override
    {
        RouteCalculationProgress::updateApproximatedDistance(distance);
        if (total > 0)
            report(state->segmentOffset.load()
                                  + state->segmentScale.load() * std::clamp(distance / total, 0.0f, 1.0f));
    }

private:
    void report(float value)
    {
        state->fraction.store(value);
        if (state->publish)
            state->publish(value);
    }

    std::shared_ptr<RouteProvider::ApproximationProgress> state;
    float total = 0;
};

QMutex routingFilesMutex;

std::unique_lock<QMutex> acquireRegistry(const RouteProvider::WorkerProgress &progress)
{
    std::unique_lock<QMutex> lock(routingFilesMutex, std::defer_lock);
    if (!progress)
        lock.lock();
    else
        while (!progress->cancelled && !lock.try_lock_for(std::chrono::milliseconds(20))) {}
    return lock;
}

std::time_t conditionalRoutingTime(const RouteProvider::Options &options)
{
    // Android RouteProvider uses the departure time of the calculation for conditional tags.
    return options.considerTemporaryLimitations ? options.departureTime.value_or(std::time(nullptr)) : 0;
}

QPointF coordinate(int x, int y)
{
    const auto location = OsmAnd::Utilities::convert31ToLatLon({x, y});
    return {location.longitude, location.latitude};
}

auto point31(const QPointF &point)
{
    return OsmAnd::Utilities::convertLatLonTo31({point.y(), point.x()});
}

class RoutingFiles {
public:
    explicit RoutingFiles(const QList<QUrl> &maps, const RouteProvider::WorkerProgress &progress = {})
    {
        for (const auto &map : maps) {
            if (progress && progress->cancelled)
                break;
            if (!map.isLocalFile())
                continue;
            const auto name = QFile::encodeName(map.toLocalFile()).toStdString();
            const auto update = !MapCatalog::livePatchRegion(QFileInfo(map.toLocalFile()).fileName()).isEmpty();
            if (const auto file = initBinaryMapFile(name, update, true)) {
                m_paths.push_back(name);
                for (const auto &index : file->hhIndexes)
                    m_fastProfiles.insert(index->profile);
            }
        }
    }

    ~RoutingFiles()
    {
        for (const auto &path : m_paths)
            closeBinaryMapFile(path);
    }

    bool isEmpty() const { return m_paths.empty(); }
    bool hasFastRouting(const std::string &profile) const { return m_fastProfiles.count(profile) != 0; }

private:
    std::vector<std::string> m_paths;
    std::set<std::string> m_fastProfiles;
};

using NativeSegments = std::vector<std::shared_ptr<RouteSegmentResult>>;
using Gpx = OsmAnd::GpxDocument;

std::shared_ptr<RoutingConfigurationBuilder> loadRoutingProfiles(const std::optional<PluginRouter> &plugin = {})
{
    QByteArray xml;
    if (plugin) {
        xml = plugin->xml;
    } else {
        const auto resources = OsmAnd::getCoreResourcesProvider();
        if (!resources)
            return {};
        xml = resources->getResource(QStringLiteral("routing/routing.xml"));
    }
    QTemporaryFile rules(QDir::temp().filePath(QStringLiteral("osmlin-routing.XXXXXX")));
    if (xml.isEmpty() || !rules.open() || rules.write(xml) != xml.size() || !rules.flush())
        return {};
    const auto path = QFile::encodeName(rules.fileName());
    const auto fileName = plugin ? plugin->fileName.toUtf8() : QByteArray();
    return parseRoutingConfigurationFromXml(path.constData(), fileName.constData());
}

std::shared_ptr<RouteSegmentPoint> findNearbySegment(const QPointF &point, const QString &profile,
                                                    const RouteProvider::WorkerProgress &progress = {})
{
    const auto definition = RouteProfileCatalog::find(profile);
    const auto plugin = findPluginRouter(profile);
    if (!plugin && (!definition || !definition->router))
        return {};
    const auto router = RouteProfileCatalog::routerKey(profile);
    const auto builder = loadRoutingProfiles(plugin);
    if (!builder || builder->routers.find(router) == builder->routers.end())
        return {};

    MAP_STR_STR parameters;
    RoutePlannerFrontEnd planner;
    const auto variant = RouteProfileCatalog::variant(profile);
    const auto context = planner.buildRoutingContext(builder->build(
        variant != "default" ? variant : router, 10, parameters));
    if (progress) {
        if (progress->cancelled)
            return {};
        context->progress = std::make_shared<TrackApproximationProgress>(progress);
    }
    const auto tap = point31(point);
    return findRouteSegment(tap.x, tap.y, context.get());
}

QGeoCoordinate geoCoordinate(const QPointF &point)
{
    return {point.y(), point.x()};
}

}

void RouteProviderInternal::addSegmentTime(RouteProvider::Route &route, qsizetype first, qsizetype last,
                    double seconds, double fallbackSpeed)
{
    if (first < 0 || last <= first || last >= route.points.size())
        return;
    double length = 0;
    for (auto i = first; i < last; ++i) {
        const auto distance = geoCoordinate(route.points.at(i)).distanceTo(geoCoordinate(route.points.at(i + 1)));
        route.edgeTimes[i] = distance;
        length += distance;
    }
    const double secondsPerMeter = std::isfinite(seconds) && seconds > 0 && length > 0
        ? seconds / length : 1 / fallbackSpeed;
    for (auto i = first; i < last; ++i)
        route.edgeTimes[i] *= secondsPerMeter;
}

namespace {

}

QVariantList RouteProvider::profiles()
{
    return RouteProfileCatalog::publicProfiles();
}

bool RouteProvider::supportsProfile(const QString &profile)
{
    return RouteProfileCatalog::supports(profile);
}

bool RouteProvider::usesOfflineRouter(const QString &profile)
{
    return RouteProfileCatalog::usesOfflineRouter(profile);
}

bool RouteProvider::supportsFastRouting(const QString &profile)
{
    return RouteProfileCatalog::supportsFastRouting(profile);
}

QList<RouteProvider::Parameter> RouteProvider::availableParameters(const QString &profile)
{
    if (!RouteProfileCatalog::hasRoutingParameters(profile))
        return {};
    const auto plugin = findPluginRouter(profile);
    const auto builder = loadRoutingProfiles(plugin);
    if (!builder)
        return {};
    return RouteProfileCatalog::availableParameters(profile, builder);
}

double RouteProvider::profileSpeed(const QString &profile)
{
    return RouteProfileCatalog::speed(profile);
}

void RouteProvider::Route::updateTerminalTunnelWarnings()
{
    for (auto &alarm : alarms) {
        if (alarm.type == AlarmType::Tunnel)
            alarm.terminalTunnel = !points.isEmpty() && alarm.last == points.size() - 1;
    }
}

double RouteProvider::Route::maximumSpeedAt(qsizetype edge) const
{
    const auto span = std::upper_bound(roads.cbegin(), roads.cend(), edge,
        [](qsizetype point, const RoadSpan &road) { return point < road.last; });
    return span != roads.cend() && span->first <= edge ? span->maximumSpeed : 0;
}

std::optional<RouteProvider::Road> RouteProvider::roadOnRoute(const Route &route, const QPointF &point, double radius)
{
    const auto tap = point31(point);
    std::optional<Road> selected;
    for (const auto &span : route.roads) {
        for (auto i = span.first; i < span.last; ++i) {
            const auto start = point31(route.points.at(i));
            const auto end = point31(route.points.at(i + 1));
            const auto [x, y] = getProjectionPoint(tap.x, tap.y, start.x, start.y, end.x, end.y);
            const auto distance = OsmAnd::Utilities::measuredDist31(tap.x, tap.y, x, y);
            if (distance <= radius) {
                selected = span.road;
                selected->location = coordinate(x, y);
                radius = distance;
            }
        }
    }
    return selected;
}

std::optional<RouteProvider::Road> RouteProvider::nearbyRoad(const QList<QUrl> &maps, const QPointF &point,
                                                           const QString &profile, const WorkerProgress &progress)
{
    if (progress)
        return NativeRouter::road(maps, point, profile, progress);
    const auto lock = acquireRegistry(progress);
    if (!lock)
        return std::nullopt;
    const RoutingFiles files(maps, progress);
    if (files.isEmpty() || (progress && progress->cancelled))
        return std::nullopt;
    const auto tap = point31(point);
    const auto segment = findNearbySegment(point, profile, progress);
    // GeocodingUtilities drops roads more than 400 m from the selected point.
    if (!segment || !segment->road
        || OsmAnd::Utilities::measuredDist31(tap.x, tap.y, segment->preciseX, segment->preciseY) > 400)
        return std::nullopt;
    return Road{segment->road->id, coordinate(segment->preciseX, segment->preciseY),
                QString::fromStdString(segment->road->getName())};
}

double RouteProvider::RoadSpeed::distanceTo(const QPointF &point) const
{
    const auto position = point31(point);
    auto distance = std::numeric_limits<double>::infinity();
    for (qsizetype i = 1; i < points.size(); ++i) {
        const auto start = point31(points.at(i - 1));
        const auto end = point31(points.at(i));
        const auto [x, y] = getProjectionPoint(position.x, position.y, start.x, start.y, end.x, end.y);
        distance = std::min(distance, OsmAnd::Utilities::measuredDist31(position.x, position.y, x, y));
    }
    return distance;
}

double RouteProvider::RoadSpeed::forBearing(double bearing) const
{
    // RouteDataObject.bearingVsRouteDirection() uses the start of the way.
    return !std::isfinite(bearing) || bearing < 0 || std::abs(std::remainder(bearing - forwardBearing, 360.0)) < 90
        ? forward : backward;
}

RouteProvider::RoadSpeed RouteProvider::nearbyRoadSpeed(const QList<QUrl> &maps, const QPointF &point,
                                                      const QString &profile, const WorkerProgress &progress)
{
    if (progress)
        return NativeRouter::speed(maps, point, profile, progress);
    const auto lock = acquireRegistry(progress);
    if (!lock)
        return {};
    const RoutingFiles files(maps, progress);
    if (files.isEmpty() || (progress && progress->cancelled))
        return {};
    const auto segment = findNearbySegment(point, profile, progress);
    if (!segment || !segment->road)
        return {};

    auto &road = *segment->road;
    RoadSpeed result;
    const auto count = road.getPointsLength();
    result.points.reserve(count);
    for (int i = 0; i < count; ++i)
        result.points.append(coordinate(road.getPoint31XTile(i), road.getPoint31YTile(i)));
    result.forwardBearing = qRadiansToDegrees(road.directionRoute(0, true));
    result.forward = road.getMaximumSpeed(true, RouteProfileCatalog::speedLimitProfile(profile));
    result.backward = road.getMaximumSpeed(false, RouteProfileCatalog::speedLimitProfile(profile));
    return result;
}

namespace {

RouteProvider::Route calculateTransit(const QList<QUrl> &maps, const QPointF &start, const QPointF &end,
                                      const RouteProvider::Options &options,
                                      const RouteProvider::Options &walkingOptions)
{
    if (options.progress)
        return NativeRouter::calculate(maps, start, end, RouteProvider::transitProfile, {}, options, walkingOptions);
    RouteProvider::Route route;
    const auto fail = [&route](const char *message) {
        route.error = QCoreApplication::translate("RouteProvider", message);
        return route;
    };

    const auto lock = acquireRegistry(options.progress);
    if (!lock)
        return {};
    const RoutingFiles files(maps, options.progress);
    if (files.isEmpty())
        return fail("Open an offline map with public transport data.");
    const auto profiles = loadRoutingProfiles();
    if (!profiles || !profiles->routers.count("public_transport"))
        return fail("Could not load the public transport routing profile.");

    return TransitItineraryRouter::calculate(*profiles, start, end, options, walkingOptions);
}

}

struct RoadRouter {
    std::shared_ptr<RoutingConfigurationBuilder> builder;
    std::string key;
    MAP_STR_STR parameters;
};

static const char *prepareRoadRouter(const RoutingFiles &files, const QString &profile,
                                     const RouteProvider::Options &options, RoadRouter &prepared)
{
    if (files.isEmpty())
        return "Open an offline map with routing data.";
    if (!RouteProfileCatalog::usesOfflineRouter(profile))
        return "The selected routing profile is unavailable.";
    const auto plugin = findPluginRouter(profile);
    const auto builder = loadRoutingProfiles(plugin);
    if (!builder)
        return "Could not load offline routing profiles.";
    const auto routerKey = RouteProfileCatalog::routerKey(profile);
    const auto router = builder->routers.find(routerKey);
    if (router == builder->routers.end())
        return "The selected routing profile is unavailable.";
    for (const auto &road : options.avoidedRoads) {
        const auto point = point31(road.location);
        builder->addImpassableRoad(road.id, point.x, point.y);
    }

    prepared = {builder, routerKey, RouteProfileCatalog::parameters(
        *router->second, RouteProfileCatalog::variant(profile), options)};
    return nullptr;
}

namespace {

// Stops split the native search into legs, but tunnel spans, alarms at
// shared endpoints and contiguous GPX segments cross those boundaries.
class RoadAssembly
{
public:
    bool append(RouteProvider::Route &route, const NativeSegments &segments, const QString &profile,
                RouteProvider::RouteGeometry *geometry, const RouteProvider::WorkerProgress &progress);
    bool finish(RouteProvider::Route &route, const QList<QPointF> &targets, bool geometryOnly);

private:
    std::shared_ptr<Gpx::Track> track = std::make_shared<Gpx::Track>();
    NativeSegments contiguous;
    std::optional<qsizetype> tunnel;
    QSet<RouteProvider::AlarmType> pointAlarms;
    qsizetype lastAlarmPoint = -1;
};

bool RoadAssembly::append(RouteProvider::Route &route, const NativeSegments &segments, const QString &profile,
                          RouteProvider::RouteGeometry *geometry, const RouteProvider::WorkerProgress &progress)
{
    for (auto segmentIt = segments.cbegin(); segmentIt != segments.cend(); ++segmentIt) {
        if (progress && progress->cancelled)
            return false;
        const auto &segment = *segmentIt;
        if (geometry)
            geometry->segments.push_back(segment);
        if (!contiguous.empty() && !segment->continuesBeyondRouteSegment(contiguous.back())) {
            if (!geometry)
                track->segments.append(RouteGpxExporter::exportSegment(contiguous));
            contiguous.clear();
        }
        contiguous.push_back(segment);
        const auto location = coordinate(segment->getStartPointX(), segment->getStartPointY());
        const auto startPoint = !route.points.isEmpty() && route.points.constLast() == location
            ? route.points.size() - 1 : route.points.size();
        const auto step = segment->turnType ? instruction(*segment->turnType) : QString();
        if (!step.isEmpty()) {
            auto exitSegment = segmentIt;
            if (segment->turnType->isRoundAbout()) {
                while (std::next(exitSegment) != segments.cend()
                       && (*exitSegment)->object->roundabout())
                    ++exitSegment;
            }
            route.steps.append({location, step, segment->distance, startPoint,
                                QString::fromStdString(segment->turnType->toXmlString()),
                                segment->turnType->isSkipToSpeak(),
                                laneDirections(segment->turnType->getLanes()),
                                QString::fromStdString((*exitSegment)->object->getName()),
                                QString::fromStdString((*exitSegment)->getRef("", false)),
                                 segment->hasExitInfo() ? QString::fromStdString(segment->object->getExitRef())
                                                        : QString(),
                                 segment->turnType->getTurnAngle()});
        } else if (!route.steps.isEmpty()) {
            route.steps.last().distance += segment->distance;
        }
        route.distance += segment->distance;
        const int first = segment->getStartPointIndex();
        const int last = segment->getEndPointIndex();
        const int direction = last >= first ? 1 : -1;
        const bool inTunnel = segment->object->tunnel();
        if (!inTunnel || (tunnel && route.alarms.at(*tunnel).last != startPoint))
            tunnel.reset();
        if (inTunnel && !tunnel) {
            tunnel = route.alarms.size();
            route.alarms.append({RouteProvider::AlarmType::Tunnel, startPoint, startPoint});
        }
        for (int i = first; i != last + direction; i += direction) {
            if (progress && progress->cancelled)
                return false;
            const auto point = coordinate(segment->object->getPoint31XTile(i), segment->object->getPoint31YTile(i));
            if (route.points.isEmpty() || route.points.constLast() != point)
                route.points.append(point);
            const auto pointIndex = route.points.size() - 1;
            if (segment->object->hasTrafficLightAt(i)
                && (route.trafficLights.isEmpty() || route.trafficLights.constLast() != pointIndex))
                route.trafficLights.append(pointIndex);
            if (pointIndex != lastAlarmPoint) {
                lastAlarmPoint = pointIndex;
                pointAlarms.clear();
            }
            for (const auto type : segment->object->getPointTypes(i)) {
                const auto &rule = segment->object->region->quickGetEncodingRule(type);
                const auto alarm = RouteProvider::pointAlarm(rule.getTag(), rule.getValue());
                if (!alarm || !segment->object->isDirectionApplicable(direction > 0, i,
                                  *alarm == RouteProvider::AlarmType::Stop ? first : -1, last))
                    continue;
                if (!pointAlarms.contains(*alarm)) {
                    pointAlarms.insert(*alarm);
                    route.alarms.append({*alarm, pointIndex, pointIndex});
                }
            }
        }
        if (tunnel) {
            auto &alarm = route.alarms[*tunnel];
            alarm.last = route.points.size() - 1;
            alarm.length += segment->distance;
        }
        route.edgeTimes.resize(route.points.size() - 1);
        const auto speed = RouteProvider::profileSpeed(profile);
        if (startPoint > 0 && startPoint < route.points.size()
            && route.edgeTimes.at(startPoint - 1) == 0) {
            addSegmentTime(route, startPoint - 1, startPoint, 0, speed);
        }
        addSegmentTime(route, startPoint, route.points.size() - 1, segment->segmentTime, speed);
        if (startPoint + 1 < route.points.size()) {
            route.roads.append({{segment->object->id, location,
                                 QString::fromStdString(segment->object->getName())},
                                startPoint, route.points.size() - 1,
                                    segment->object->getMaximumSpeed(
                                        last > first, RouteProfileCatalog::speedLimitProfile(profile)),
                                QString::fromStdString(segment->getRef("", false))});
        }
    }
    return true;
}

bool RoadAssembly::finish(RouteProvider::Route &route, const QList<QPointF> &targets, bool geometryOnly)
{
    if (tunnel)
        route.alarms[*tunnel].terminalTunnel = true;
    if (route.points.size() < 2)
        return false;
    for (const auto seconds : route.edgeTimes)
        route.duration += seconds;
    for (auto &step : route.steps)
        step.pointIndex = std::min(step.pointIndex, route.points.size() - 1);
    if (geometryOnly)
        return true;
    track->segments.append(RouteGpxExporter::exportSegment(contiguous));
    route.gpx = std::make_shared<Gpx>();
    route.gpx->creator = QStringLiteral("OsmAndRouterV2");
    route.gpx->tracks.append(track);
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const auto target = targets.at(i);
        auto waypoint = std::make_shared<Gpx::WptPt>();
        waypoint->position = {target.y(), target.x()};
        waypoint->name = i + 1 == targets.size() ? QCoreApplication::translate("RouteProvider", "Destination")
            : QCoreApplication::translate("RouteProvider", "Stop %1").arg(i + 1);
        waypoint->description = waypoint->name;
        route.gpx->points.append(waypoint);
    }
    return true;
}

}

RouteProvider::Route RouteProviderInternal::calculateRoadRoute(const QList<QUrl> &maps, const QPointF &start,
                                               const QPointF &end, const QString &profile,
                                               const QList<QPointF> &stops,
                                               const RouteProvider::Options &options,
                                               RouteProvider::RouteGeometry *geometry,
                                               const std::shared_ptr<RouteProvider::ApproximationProgress> &measurement)
{
    const auto &progress = measurement ? measurement : options.progress;
    if (progress && !geometry)
        return NativeRouter::calculate(maps, start, end, profile, stops, options);
    RouteProvider::Route route;
    const auto fail = [](const char *message) {
        RouteProvider::Route failed;
        failed.error = QCoreApplication::translate("RouteProvider", message);
        return failed;
    };

    // The JNI planner also opens routing maps through the legacy process-wide registry.
    const auto lock = acquireRegistry(progress);
    if (!lock || (progress && progress->cancelled.load()))
        return fail("Route calculation cancelled.");
    const RoutingFiles files(maps, progress);
    RoadRouter prepared;
    if (const auto error = prepareRoadRouter(files, profile, options, prepared))
        return fail(error);
    auto &[builder, routerKey, parameters] = prepared;
    const auto departureTime = conditionalRoutingTime(options);
    constexpr int memoryLimitMb = 128;
    using Method = RouteProvider::CalculationMethod;
    const bool supportsFastRouting = RouteProvider::supportsFastRouting(profile);
    const bool fastOnly = supportsFastRouting && options.calculationMethod == Method::FastOnly;
    // The HH graph cannot exclude IDs from addImpassableRoad. Use A* for explicit road avoids.
    const bool tryFastRouting = supportsFastRouting && options.calculationMethod != Method::StandardOnly
        && options.avoidedRoads.isEmpty() && files.hasFastRouting(routerKey);
    if (fastOnly && !options.avoidedRoads.isEmpty())
        return fail("Fast routing cannot exclude individual roads. Choose Automatic or Standard only.");
    if (fastOnly && !tryFastRouting)
        return fail("The opened maps do not contain fast routing data for this profile.");

    std::unique_ptr<HHRoutingConfig> fastConfig;
    RoutePlannerFrontEnd planner;
    if (tryFastRouting) {
        planner.CALCULATE_MISSING_MAPS = false;
        planner.USE_ONLY_HH_ROUTING = fastOnly;
        fastConfig.reset(planner.setDefaultRoutingConfig());
    }
    auto targets = stops;
    targets.append(end);
    RoadAssembly assembly;
    auto from = point31(start);
    for (qsizetype leg = 0; leg < targets.size(); ++leg) {
        if (progress && progress->cancelled)
            return fail("Route calculation cancelled.");
        const auto target = targets.at(leg);
        const auto to = point31(target);
        if (from != to || route.points.isEmpty()) {
            const auto context = planner.buildRoutingContext(builder->build(routerKey, memoryLimitMb, parameters));
            if (progress)
                context->progress = std::make_shared<TrackApproximationProgress>(progress);
            context->setConditionalTime(departureTime);
            std::vector<int> viaX, viaY;
            const auto segments = planner.searchRoute(context, from.x, from.y, to.x, to.y, viaX, viaY);
            if (progress && progress->cancelled.load())
                return fail("Route calculation cancelled.");
            if (segments.empty()) {
                if (fastOnly)
                    return fail("No fast route found. Check offline map coverage or choose Automatic.");
                return stops.isEmpty() ? fail("No route found. Check that offline maps cover both endpoints.")
                                       : fail("No route found through all stops. Check offline map coverage.");
            }

            if (!assembly.append(route, segments, profile, geometry, progress))
                return fail("Route calculation cancelled.");
        }
        if (leg < stops.size())
            route.stopIndices.append(route.points.size() - 1);
        from = to;
    }

    if (!assembly.finish(route, targets, geometry != nullptr))
        return fail("No route found. Check that offline maps cover both endpoints.");
    return route;
}

RouteProvider::Route RouteProviderInternal::calculateStraightRoute(const QPointF &start, const QPointF &end,
                                                    const QList<QPointF> &stops,
                                                    double speed)
{
    using namespace RouteProvider;
    const auto fail = [](const char *message) {
        Route result;
        result.error = QCoreApplication::translate("RouteProvider", message);
        return result;
    };
    auto targets = stops;
    targets.append(end);
    auto origin = geoCoordinate(start);
    if (!origin.isValid() || std::any_of(targets.cbegin(), targets.cend(), [](const auto &point) {
            return !geoCoordinate(point).isValid();
        }))
        return fail(QT_TRANSLATE_NOOP("RouteProvider", "The route contains an invalid location."));

    // RouteProvider.findStraightRoute bisects great-circle legs until each section is under 50 km.
    constexpr double maximumSection = 50000;
    Route route;
    route.points.append(start);
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const auto target = targets.at(i);
        const auto destination = geoCoordinate(target);
        const double distance = origin.distanceTo(destination);
        if (distance > 0) {
            route.steps.append({route.points.constLast(),
                                QCoreApplication::translate("RouteProvider", "Go ahead"),
                                distance, route.points.size() - 1, QStringLiteral("C"), false, {}});
            int sections = 1;
            while (distance / sections >= maximumSection)
                sections *= 2;
            const double bearing = origin.azimuthTo(destination);
            for (int section = 1; section < sections; ++section) {
                const auto point = origin.atDistanceAndAzimuth(distance * section / sections, bearing);
                route.points.append({point.longitude(), point.latitude()});
            }
            route.points.append(target);
            for (int section = 0; section < sections; ++section)
                route.edgeTimes.append(distance / sections / speed);
            route.distance += distance;
        }
        if (i < stops.size())
            route.stopIndices.append(route.points.size() - 1);
        origin = destination;
    }
    if (route.points.size() < 2)
        return fail(QT_TRANSLATE_NOOP("RouteProvider", "Choose two different route locations."));

    route.duration = route.distance / speed;
    route.gpx = std::make_shared<Gpx>();
    route.gpx->creator = QStringLiteral("OsmAndRouterV2");
    auto track = std::make_shared<Gpx::Track>();
    auto segment = std::make_shared<Gpx::TrkSegment>();
    for (const auto &point : route.points) {
        auto trackPoint = std::make_shared<Gpx::WptPt>();
        trackPoint->position = {point.y(), point.x()};
        segment->points.append(trackPoint);
    }
    track->segments.append(segment);
    route.gpx->tracks.append(track);
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const auto target = targets.at(i);
        auto waypoint = std::make_shared<Gpx::WptPt>();
        waypoint->position = {target.y(), target.x()};
        waypoint->name = i < stops.size() ? QCoreApplication::translate("RouteProvider", "Stop %1").arg(i + 1)
                                         : QCoreApplication::translate("RouteProvider", "Destination");
        waypoint->description = waypoint->name;
        route.gpx->points.append(waypoint);
    }
    return route;
}

QStringList RouteProvider::laneInstructions(const Lane &lane)
{
    QStringList instructions;
    for (const auto &code : lane.turns) {
        auto turn = TurnType::fromString(code.toStdString(), false);
        const auto text = instruction(turn);
        if (!text.isEmpty() && !instructions.contains(text))
            instructions.append(text);
    }
    return instructions;
}

RouteProvider::Route RouteProvider::calculate(const QList<QUrl> &maps, const QPointF &start,
                                              const QPointF &end, const QString &profile,
                                              const QList<QPointF> &stops, const Options &options,
                                              const Options &walkingOptions)
{
    if (options.progress && options.progress->cancelled)
        return {};
    if (profile == aircraftProfile)
        return calculateStraightRoute(start, end, stops);
    if (profile != transitProfile && options.onlineRouting) {
        auto route = OnlineRouteProvider::calculate(start, end, stops, options, maps, profile);
        if (options.progress && options.progress->cancelled)
            return {};
        if (!route.error.isEmpty() && options.onlineProvider == QLatin1String("gpx") && options.onlineGpxFallback)
            return calculateRoadRoute(maps, start, end, profile, stops, options);
        return route;
    }
    if (profile != transitProfile)
        return calculateRoadRoute(maps, start, end, profile, stops, options);
    if (stops.isEmpty())
        return calculateTransit(maps, start, end, options, walkingOptions);
    Route route;
    route.error = QCoreApplication::translate("RouteProvider",
                                            "Public transport does not support intermediate destinations.");
    return route;
}

RouteProvider::Route RouteProvider::snapMeasurementLeg(const QList<QUrl> &maps, const QPointF &start,
                                                       const QPointF &end, const QString &profile,
                                                       const Options &options,
                                                       const std::shared_ptr<ApproximationProgress> &progress)
{
    const auto &control = progress ? progress : options.progress;
    if (control && !control->publish)
        return NativeRouter::measure(maps, {start, end}, profile, std::nullopt, options, control);
    const auto geometry = std::make_shared<RouteGeometry>();
    auto route = calculateRoadRoute(maps, start, end, profile, {}, options, geometry.get(), progress);
    if (route.error.isEmpty())
        route.geometry = geometry;
    return route;
}

static QList<qsizetype> approximationIndices(const RouteProvider::RouteGeometry &geometry,
                                              const GpxRouteApproximation &approximation,
                                              qsizetype sampleCount)
{
    // Native finalPoints identify the original input index at the beginning of
    // each run of route segments. Count exactly as exportMeasurement does,
    // including the straight connector inserted at a discontinuity.
    QHash<const RouteSegmentResult *, qsizetype> starts;
    qsizetype count = 0;
    std::shared_ptr<RouteSegmentResult> previous;
    for (const auto &segment : geometry.segments) {
        if (previous && !segment->continuesBeyondRouteSegment(previous))
            ++count;
        starts.insert(segment.get(), previous ? count - 1 : 0);
        count += std::abs(segment->getEndPointIndex() - segment->getStartPointIndex())
            + (previous ? 0 : 1);
        previous = segment;
    }
    QList<QPair<qsizetype, qsizetype>> anchors;
    anchors.append({0, 0});
    for (const auto &point : approximation.finalPoints) {
        if (!point || point->ind < 0 || point->ind >= sampleCount || point->routeToTarget.empty())
            continue;
        const auto start = starts.constFind(point->routeToTarget.front().get());
        if (start == starts.cend() || point->ind <= anchors.last().first || *start < anchors.last().second)
            continue;
        anchors.append({point->ind, *start});
    }
    const qsizetype lastIndex = count - 1;
    if (anchors.last().first == sampleCount - 1)
        anchors.last().second = lastIndex;
    else
        anchors.append({sampleCount - 1, lastIndex});
    QList<qsizetype> indices;
    indices.reserve(sampleCount);
    qsizetype anchor = 0;
    for (qsizetype i = 0; i < sampleCount; ++i) {
        while (anchor + 1 < anchors.size() - 1 && i > anchors.at(anchor + 1).first)
            ++anchor;
        const auto &a = anchors.at(anchor);
        const auto &b = anchors.at(anchor + 1);
        indices.append(a.second + (i - a.first) * (b.second - a.second) / (b.first - a.first));
    }
    return indices;
}

RouteProvider::Route RouteProvider::approximateTrack(const QList<QUrl> &maps, const QList<QPointF> &points,
                                                     const QString &profile, double distance,
                                                     const Options &options,
                                                     const std::shared_ptr<ApproximationProgress> &measurement)
{
    const auto &progress = measurement ? measurement : options.progress;
    Route result;
    const auto fail = [&result](const char *message) {
        result.error = QCoreApplication::translate("RouteProvider", message);
        return result;
    };
    if (points.size() < 2)
        return fail("At least two track points are required.");
    if (!std::isfinite(distance) || distance < 0 || distance > 1000)
        return fail("Invalid approximation distance.");
    if (progress && !progress->publish)
        return NativeRouter::measure(maps, points, profile, distance, options, progress);
    const auto lock = acquireRegistry(progress);
    if (!lock || (progress && progress->cancelled.load()))
        return fail("Track approximation cancelled.");
    const RoutingFiles files(maps, progress);
    RoadRouter prepared;
    if (const auto error = prepareRoadRouter(files, profile, options, prepared))
        return fail(error);
    RoutePlannerFrontEnd planner;
    planner.CALCULATE_MISSING_MAPS = false;
    auto config = prepared.builder->build(prepared.key, 128, prepared.parameters);
    config->minPointApproximation = float(distance);
    auto context = planner.buildRoutingContext(config);
    if (progress)
        context->progress = std::make_shared<TrackApproximationProgress>(progress);
    context->setConditionalTime(conditionalRoutingTime(options));
    auto approximation = std::make_shared<GpxRouteApproximation>(context.get());
    std::vector<std::pair<double, double>> locations;
    locations.reserve(points.size());
    for (const auto &point : points) {
        if (progress && progress->cancelled)
            return fail("Track approximation cancelled.");
        locations.emplace_back(point.y(), point.x());
    }
    try {
        auto gpxPoints = planner.generateGpxPoints(approximation, locations);
        if (progress && progress->cancelled)
            return fail("Track approximation cancelled.");
        planner.searchGpxRoute(approximation, gpxPoints);
    } catch (const std::exception &) {
        return fail("Could not match this track to roads.");
    }
    if (progress && progress->cancelled.load())
        return fail("Track approximation cancelled.");
    if (approximation->fullRoute.empty()) {
        result.approximationUnmatched = true;
        return fail("No matching roads found. Check offline map coverage.");
    }
    auto geometry = std::make_shared<RouteGeometry>();
    geometry->segments = approximation->fullRoute;
    bool hasRoad = false;
    for (const auto &segment : geometry->segments) {
        if (!segment || !segment->object)
            return fail("Could not match this track to roads.");
        hasRoad |= segment->object->getHighway() != "unmatched";
        const int first = segment->getStartPointIndex();
        const int last = segment->getEndPointIndex();
        const int step = last >= first ? 1 : -1;
        for (int i = first; i != last + step; i += step) {
            if (progress && progress->cancelled)
                return fail("Track approximation cancelled.");
            const auto point = coordinate(segment->object->getPoint31XTile(i), segment->object->getPoint31YTile(i));
            if (result.points.isEmpty() || result.points.last() != point)
                result.points.append(point);
        }
        result.distance += segment->distance;
    }
    if (!hasRoad || result.points.size() < 2) {
        result.approximationUnmatched = true;
        return fail("No matching roads found. Check offline map coverage.");
    }

    result.approximationIndices = approximationIndices(*geometry, *approximation, points.size());
    result.geometry = std::move(geometry);
    return result;
}

std::shared_ptr<OsmAnd::GpxDocument> RouteProvider::exportMeasurement(const QList<QPointF> &points,
                                                       const QList<QString> &profiles,
                                                       const QList<Route> &legs,
                                                       const QDateTime &approximationStart)
{
    return RouteGpxExporter::exportMeasurement(points, profiles, legs, approximationStart);
}
