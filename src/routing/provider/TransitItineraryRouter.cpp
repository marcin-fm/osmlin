#include <OsmAndCore/QtExtensions.h>

#include "TransitItineraryRouter.h"
#include "RouteProfileCatalog.h"

#include <OsmAndCore/Utilities.h>
#include <routeCalculationProgress.h>
#include <routePlannerFrontEnd.h>
#include <routeSegmentResult.h>
#include <transportRoutePlanner.h>
#include <transportRouteResult.h>
#include <transportRouteResultSegment.h>
#include <transportRoutingConfiguration.h>
#include <transportRoutingContext.h>
#include <transportRoutingObjects.h>

#include <QCoreApplication>
#include <algorithm>
#include <iterator>

namespace {

class TransitProgress final : public RouteCalculationProgress {
public:
    explicit TransitProgress(const RouteProvider::WorkerProgress &progress) : m_progress(progress) {}
    bool isCancelled() override { return cancelled || (m_progress && m_progress->cancelled); }
private:
    RouteProvider::WorkerProgress m_progress;
};

auto point31(const QPointF &point)
{
    return OsmAnd::Utilities::convertLatLonTo31({point.y(), point.x()});
}

QPointF coordinate(int x, int y)
{
    const auto location = OsmAnd::Utilities::convert31ToLatLon({x, y});
    return {location.longitude, location.latitude};
}

std::time_t conditionalRoutingTime(const RouteProvider::Options &options)
{
    return options.considerTemporaryLimitations ? options.departureTime.value_or(std::time(nullptr)) : 0;
}

struct PedestrianConnector {
    QList<QPointF> path;
    double distance = 0;
    double duration = 0;
};

PedestrianConnector routePedestrianConnector(RoutingConfigurationBuilder &profiles, MAP_STR_STR &parameters,
                                              const QPointF &start, const QPointF &end,
                                              bool startIsStop, bool endIsStop, std::time_t departureTime,
                                              const RouteProvider::WorkerProgress &progress)
{
    RoutePlannerFrontEnd planner;
    const auto context = planner.buildRoutingContext(profiles.build("pedestrian", 128, parameters));
    context->progress = std::make_shared<TransitProgress>(progress);
    context->setConditionalTime(departureTime);
    context->publicTransport = true;
    context->startTransportStop = startIsStop;
    context->targetTransportStop = endIsStop;
    const auto from = point31(start);
    const auto to = point31(end);
    std::vector<int> viaX, viaY;
    const auto segments = planner.searchRoute(context, from.x, from.y, to.x, to.y, viaX, viaY);

    PedestrianConnector route;
    for (const auto &segment : segments) {
        route.distance += segment->distance;
        route.duration += segment->routingTime;
        const int first = segment->getStartPointIndex();
        const int last = segment->getEndPointIndex();
        const int direction = last >= first ? 1 : -1;
        for (int i = first; i != last + direction; i += direction) {
            const auto point = coordinate(segment->object->getPoint31XTile(i), segment->object->getPoint31YTile(i));
            if (route.path.isEmpty() || route.path.constLast() != point)
                route.path.append(point);
        }
    }
    return route;
}

void routeTransitWalks(QList<RouteProvider::TransitItinerary> &itineraries, RoutingConfigurationBuilder &profiles,
                       const RouteProvider::Options &options)
{
    const auto pedestrian = profiles.routers.find("pedestrian");
    if (pedestrian == profiles.routers.end())
        return;
    auto parameters = RouteProfileCatalog::parameters(*pedestrian->second, "default", options);
    const auto departureTime = conditionalRoutingTime(options);
    struct CachedWalk {
        QPointF start;
        QPointF end;
        PedestrianConnector route;
    };
    QList<CachedWalk> cache;
    for (qsizetype alternative = 0; alternative < itineraries.size(); ++alternative) {
        auto &itinerary = itineraries[alternative];
        for (qsizetype index = 0; index < itinerary.legs.size(); ++index) {
            if (options.progress && options.progress->cancelled)
                return;
            auto &leg = itinerary.legs[index];
            if (!leg.walking())
                continue;
            const bool startIsStop = index > 0;
            const bool endIsStop = index + 1 < itinerary.legs.size();
            if (startIsStop && endIsStop && leg.distance <= 50)
                continue;
            auto cached = std::find_if(cache.cbegin(), cache.cend(), [&leg](const CachedWalk &walk) {
                return walk.start == leg.start && walk.end == leg.end;
            });
            if (cached == cache.cend()) {
                if (alternative >= 4)
                    continue;
                cache.append({leg.start, leg.end, routePedestrianConnector(profiles, parameters, leg.start, leg.end,
                                                                            startIsStop, endIsStop, departureTime,
                                                                            options.progress)});
                cached = std::prev(cache.cend());
            }
            if (cached->route.path.size() < 2)
                continue;
            itinerary.walkingDistance += cached->route.distance - leg.distance;
            if (cached->route.duration > 0) {
                itinerary.duration += cached->route.duration - leg.duration;
                leg.duration = cached->route.duration;
            }
            leg.distance = cached->route.distance;
            leg.paths = {cached->route.path};
            leg.estimated = false;
        }
    }
}


} // namespace

RouteProvider::Route TransitItineraryRouter::calculate(
    RoutingConfigurationBuilder &profiles, const QPointF &start, const QPointF &end,
    const RouteProvider::Options &options, const RouteProvider::Options &walkingOptions)
{
    RouteProvider::Route route;
    const auto fail = [&route](const char *message) {
        route.error = QCoreApplication::translate("RouteProvider", message);
        return route;
    };

    const auto router = profiles.routers.at("public_transport");
    const auto parameters = RouteProfileCatalog::parameters(*router, "default", options);
    auto config = std::make_shared<TransportRoutingConfiguration>(router, parameters);
    auto context = std::make_unique<TransportRoutingContext>(config);
    context->startLon = start.x();
    context->startLat = start.y();
    context->endLon = end.x();
    context->endLat = end.y();
    const auto origin = point31(start);
    const auto destination = point31(end);
    context->startX = origin.x;
    context->startY = origin.y;
    context->targetX = destination.x;
    context->targetY = destination.y;
    context->calculationProgress = std::make_shared<TransitProgress>(options.progress);

    std::vector<std::shared_ptr<TransportRouteResult>> results;
    TransportRoutePlanner().buildTransportRoute(context, results);
    for (const auto &result : results) {
        if (options.progress && options.progress->cancelled)
            return {};
        if (result->segments.empty())
            continue;
        RouteProvider::TransitItinerary itinerary;
        itinerary.duration = result->getTravelTime() + result->getWalkTime();
        itinerary.walkingDistance = result->getWalkDist();
        itinerary.transfers = result->getChanges();
        auto previous = start;
        std::shared_ptr<TransportRouteResultSegment> previousSegment;
        for (const auto &segment : result->segments) {
            const auto &boarding = segment->getStart();
            const auto &alighting = segment->getEnd();
            const QPointF from(boarding.lon, boarding.lat);
            const QPointF to(alighting.lon, alighting.lat);
            const auto fromName = QString::fromStdString(boarding.name);
            const auto toName = QString::fromStdString(alighting.name);
            if (previous != from) {
                itinerary.legs.append({previous, from, {}, fromName, {}, {}, 0, segment->walkDist,
                                       segment->walkTime, {{previous, from}}, true, {}, {}});
            }
            RouteProvider::TransitLeg leg{
                from, to, fromName, toName, QString::fromStdString(segment->route->type),
                QString::fromStdString(segment->route->ref), segment->end - segment->start,
                segment->getTravelDist(), segment->travelTime, {}, false,
                QString::fromStdString(segment->route->color), {}
            };
            if (leg.type.isEmpty())
                leg.type = QStringLiteral("transit");
            leg.interval = QString::fromStdString(segment->route->getInterval());
            if (previousSegment && !config->useSchedule)
                leg.transferTime = result->getChangeTime(previousSegment, segment);
            for (int i = segment->start; i <= segment->end; ++i) {
                const auto &stop = segment->route->forwardStops.at(i);
                leg.stopLocations.append({stop->lon, stop->lat});
                leg.stopNames.append(QString::fromStdString(stop->name));
            }
            std::vector<std::shared_ptr<Way>> ways;
            segment->getGeometry(ways);
            for (const auto &way : ways) {
                if (way->id == STOPS_WAY_ID)
                    leg.estimated = true;
                QList<QPointF> path;
                for (const auto &node : way->nodes)
                    path.append({node.lon, node.lat});
                if (path.size() > 1)
                    leg.paths.append(std::move(path));
            }
            if (leg.paths.isEmpty()) {
                leg.paths.append({from, to});
                leg.estimated = true;
            }
            itinerary.legs.append(std::move(leg));
            previous = to;
            previousSegment = segment;
        }
        if (previous != end) {
            itinerary.legs.append({previous, end, {}, {}, {}, {}, 0, result->finishWalkDist,
                                   result->finishWalkDist / result->getWalkSpeed(), {{previous, end}}, true, {}, {}});
        }
        route.transit.append(std::move(itinerary));
    }

    if (route.transit.isEmpty())
        return fail("No public transport route was found in the opened maps.");
    routeTransitWalks(route.transit, profiles, walkingOptions);
    return route;
}
