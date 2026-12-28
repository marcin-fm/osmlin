#include <OsmAndCore/QtExtensions.h>
#include "RouteProviderInternal.h"
#include "tracks/TrackStartPointFinder.h"
#include <routeSegmentResult.h>
#include <QCoreApplication>
#include <QGeoCoordinate>
#include <algorithm>
#include <cmath>
#include <limits>

using Gpx = OsmAnd::GpxDocument;
using namespace RouteProvider;
using namespace RouteProviderInternal;
namespace {
QGeoCoordinate geoCoordinate(const QPointF &point)
{
    return {point.y(), point.x()};
}
void addMissingTurns(RouteProvider::Route &route, double speed)
{
    const auto &points = route.points;
    const int minimumDistance = int(7 + speed * 2);
    qsizetype previousBearingPoint = 0;
    qsizetype turnStart = 0;
    double before = 0;
    double afterDistance = 0;
    for (qsizetype i = 1; i + 1 < points.size(); ++i) {
        const auto current = geoCoordinate(points[i]);
        const auto next = geoCoordinate(points[i + 1]);
        while (previousBearingPoint + 1 < i
               && geoCoordinate(points[previousBearingPoint + 1]).distanceTo(current) > 70)
            ++previousBearingPoint;
        if (afterDistance == 0) {
            before = geoCoordinate(points[previousBearingPoint]).azimuthTo(current);
            turnStart = i;
        }
        afterDistance += current.distanceTo(next);
        if (afterDistance < minimumDistance)
            continue;
        afterDistance = 0;
        const double turn = std::remainder(current.azimuthTo(next) - before, 360.0);
        const double angle = std::abs(turn);
        if (angle <= 30)
            continue;
        int type = turn < 0 ? TurnType::TSLL : TurnType::TSLR;
        if (angle >= 180 || (turn < 0 && angle >= 150))
            type = TurnType::TU;
        else if (angle >= 120)
            type = turn < 0 ? TurnType::TSHL : TurnType::TSHR;
        else if (angle >= 60)
            type = turn < 0 ? TurnType::TL : TurnType::TR;
        auto direction = TurnType::valueOf(type, false);
        route.steps.append({points[turnStart], instruction(direction), 0, turnStart,
                            QString::fromStdString(direction.toXmlString())});
        previousBearingPoint = i;
    }
}

void appendTrackPart(RouteProvider::Route &route, const RouteProvider::Route &part, double speed)
{
    if (part.points.isEmpty())
        return;
    const bool shared = !route.points.isEmpty() && route.points.constLast() == part.points.constFirst();
    const qsizetype offset = route.points.size() - (shared ? 1 : 0);
    if (!route.points.isEmpty() && !shared)
        route.edgeTimes.append(geoCoordinate(route.points.constLast()).distanceTo(geoCoordinate(part.points.constFirst())) / speed);
    route.points.append(shared ? part.points.sliced(1) : part.points);
    route.edgeTimes.append(part.edgeTimes);
    for (auto step : part.steps) {
        step.pointIndex += offset;
        route.steps.append(std::move(step));
    }
    for (const auto index : part.stopIndices)
        route.stopIndices.append(index + offset);
    for (auto span : part.roads) {
        span.first += offset;
        span.last += offset;
        route.roads.append(std::move(span));
    }
    for (auto alarm : part.alarms) {
        alarm.first += offset;
        alarm.last += offset;
        route.alarms.append(alarm);
    }
    for (const auto index : part.trafficLights)
        route.trafficLights.append(index + offset);
    route.updateTerminalTunnelWarnings();
}

}

namespace {
struct ExtractedTrack {
    QList<OsmAnd::Ref<Gpx::TrkSegment>> segments;
    QList<QPointF> routePoints;
    bool reverseSaved = false;
    bool routeMode = false;
    bool valid = false;
};

}

bool RouteProvider::TrackSelection::usesRoutePoints() const
{
    if (!document)
        return false;
    if (route >= 0)
        return true;
    if (segment >= 0)
        return false;
    for (const auto &track : document->tracks)
        for (const auto &trackSegment : track->segments)
            if (!trackSegment->points.isEmpty())
                return false;
    return !document->routes.isEmpty();
}

bool RouteProvider::TrackSelection::hasSavedRoute() const
{
    if (!document || route >= 0 || document->creator != QStringLiteral("OsmAndRouterV2"))
        return false;
    int index = 0;
    for (const auto &track : document->tracks)
        for (const auto &trackSegment : track->segments) {
            if ((segment < 0 || segment == index) && !trackSegment->routeSegments.isEmpty())
                return true;
            ++index;
        }
    return false;
}

namespace {
ExtractedTrack extractTrack(const RouteProvider::TrackSelection &selection,
                            const RouteProvider::WorkerProgress &progress = {})
{
    ExtractedTrack result;
    if (!selection.document || selection.segment < -1 || selection.route < -1
        || (selection.segment >= 0 && selection.route >= 0))
        return result;
    const auto &document = *selection.document;
    int index = 0;
    for (const auto &track : document.tracks) {
        if (!track || (progress && progress->cancelled))
            return result;
        for (const auto &segment : track->segments) {
            if (!segment || (progress && progress->cancelled))
                return result;
            if (selection.segment < 0 || index == selection.segment)
                result.segments.append(segment);
            ++index;
        }
    }
    if (selection.segment >= 0 && result.segments.isEmpty())
        return result;
    const bool saved = document.creator == QStringLiteral("OsmAndRouterV2")
        && std::any_of(result.segments.cbegin(), result.segments.cend(),
                       [](const auto &segment) { return !segment->routeSegments.isEmpty(); });
    result.reverseSaved = selection.reverse && selection.recalculateReverseRoute && saved && selection.route < 0;
    if (result.reverseSaved) {
        if (selection.segment >= 0) {
            if (selection.segment < document.routes.size() && document.routes.at(selection.segment))
                result.routePoints = gpxPoints(document.routes.at(selection.segment)->points, nullptr, progress);
        } else {
            for (const auto &entry : document.routes) {
                if (!entry || (progress && progress->cancelled))
                    return result;
                result.routePoints.append(gpxPoints(entry->points, nullptr, progress));
            }
        }
    } else if (selection.route >= 0) {
        if (selection.route >= document.routes.size() || !document.routes.at(selection.route))
            return result;
        result.routePoints = gpxPoints(document.routes.at(selection.route)->points, nullptr, progress);
        result.routeMode = true;
    } else if (selection.segment < 0 && std::none_of(result.segments.cbegin(), result.segments.cend(),
                   [](const auto &segment) { return !segment->points.isEmpty(); })) {
        for (const auto &entry : document.routes) {
            if (!entry || (progress && progress->cancelled))
                return result;
            result.routePoints.append(gpxPoints(entry->points, nullptr, progress));
        }
        result.routeMode = !result.routePoints.isEmpty();
    }
    if (result.reverseSaved || result.routeMode) {
        if (selection.reverse)
            std::reverse(result.routePoints.begin(), result.routePoints.end());
        result.routePoints.erase(std::unique(result.routePoints.begin(), result.routePoints.end()), result.routePoints.end());
        result.valid = result.routePoints.size() >= 2;
    } else {
        qsizetype count = 0;
        for (const auto &segment : result.segments) {
            if (progress && progress->cancelled)
                return {};
            count += gpxPoints(segment->points, nullptr, progress).size();
        }
        result.valid = count >= 2;
    }
    return result;
}
}

bool RouteProvider::hasNavigableTrackSelection(const TrackSelection &selection)
{
    return extractTrack(selection).valid;
}

RouteProvider::Route RouteProvider::followTrack(const TrackSelection &selection, const QList<QUrl> &maps,
                                                const QString &profile, const TrackApproach &approach,
                                                const Options &options)
{
    Route route;
    const auto noPath = [] {
        Route result;
        result.error = QCoreApplication::translate("RouteProvider", "The GPX selection has no navigable path.");
        return result;
    };
    if (options.progress && options.progress->cancelled)
        return {};
    auto extracted = extractTrack(selection, options.progress);
    if (options.progress && options.progress->cancelled)
        return {};
    if (!extracted.valid)
        return noPath();

    const auto location = approach.position.coordinate();
    const auto start = approach.position.isValid()
        ? std::optional(QPointF(location.longitude(), location.latitude())) : std::nullopt;
    const bool wholeTrack = approach.fromBeginning && approach.previousDistanceToFinish < 0;
    const bool routeConnections = approach.routeConnections && usesOfflineRouter(profile);
    const auto startIndex = [&](const QList<QPointF> &points, bool waypoints = false) {
        return wholeTrack ? qsizetype(0)
            : TrackStartPointFinder::find(points, approach.position, approach.previousDistanceToFinish, waypoints);
    };
    const auto lookAheadForRouteConnection = [](const QList<QPointF> &points, qsizetype skip) {
        const auto nearest = geoCoordinate(points.at(skip));
        for (auto next = skip + 1; next < points.size(); ++next) {
            if (nearest.distanceTo(geoCoordinate(points.at(next))) >= 300) {
                return next;
            }
        }
        return skip;
    };

    const auto &document = *selection.document;
    auto segments = std::move(extracted.segments);
    auto routePoints = std::move(extracted.routePoints);
    if (extracted.reverseSaved) {
        const auto origin = routePoints.takeFirst();
        const auto destination = routePoints.takeLast();
        // Saved route points are recalculated offline, independently of the
        // online routing service selected for ordinary navigation.
        auto recalculated = profile == aircraftProfile || profile == transitProfile
            ? calculate(maps, origin, destination, profile, routePoints, options)
            : calculateRoadRoute(maps, origin, destination, profile, routePoints, options);
        recalculated.stopIndices.clear();
        if (!recalculated.error.isEmpty())
            return recalculated;
        if (recalculated.points.size() < 2)
            return noPath();
        auto skip = startIndex(recalculated.points);
        if (routeConnections && skip > 0) {
            skip = lookAheadForRouteConnection(recalculated.points, skip);
        }
        if (skip == recalculated.points.size() - 1 && start == recalculated.points.last())
            --skip;
        if (skip > 0) {
            recalculated.points.remove(0, skip);
            recalculated.edgeTimes.remove(0, std::min(skip, recalculated.edgeTimes.size()));
            recalculated.steps.removeIf([skip](const auto &step) { return step.pointIndex < skip; });
            for (auto &step : recalculated.steps)
                step.pointIndex -= skip;
            recalculated.roads.removeIf([skip](const auto &road) { return road.last < skip; });
            for (auto &road : recalculated.roads) {
                road.first = std::max(qsizetype(0), road.first - skip);
                road.last -= skip;
            }
            recalculated.alarms.removeIf([skip](const auto &alarm) { return alarm.last < skip; });
            for (auto &alarm : recalculated.alarms) {
                alarm.first = std::max(qsizetype(0), alarm.first - skip);
                alarm.last -= skip;
            }
            recalculated.trafficLights.removeIf([skip](const auto index) { return index < skip; });
            for (auto &index : recalculated.trafficLights)
                index -= skip;
        }
        Route joined;
        const auto speed = profileSpeed(profile);
        const auto gap = start ? geoCoordinate(*start).distanceTo(geoCoordinate(recalculated.points.constFirst())) : 0;
        if (start && routeConnections && gap > 60) {
            const auto connector = calculateRoadRoute(maps, *start, recalculated.points.constFirst(), profile, {}, options);
            if (connector.error.isEmpty()) {
                appendTrackPart(joined, connector, speed);
            } else {
                joined.warning = QCoreApplication::translate("RouteProvider",
                    "Could not calculate one or more offline track connections; straight lines are used.");
            }
        }
        if (start && joined.points.isEmpty() && gap > 15
            && !(wholeTrack && !routeConnections)) {
            joined.points.append(*start);
        }
        appendTrackPart(joined, recalculated, speed);
        for (qsizetype i = 1; i < joined.points.size(); ++i)
            joined.distance += geoCoordinate(joined.points.at(i - 1)).distanceTo(geoCoordinate(joined.points.at(i)));
        for (const auto seconds : joined.edgeTimes)
            joined.duration += seconds;
        return joined;
    }
    if (extracted.routeMode) {
        // Android's findClosestIntermediate honors passWholeRoute on recalculation too.
        auto first = approach.fromBeginning ? qsizetype(0) : startIndex(routePoints, true);
        if (first == routePoints.size() - 1) {
            if (start && *start != routePoints.constLast())
                return selection.connectRoutePointsStraight
                    ? calculateStraightRoute(*start, routePoints.constLast(), {}, profileSpeed(profile))
                    : calculate(maps, *start, routePoints.constLast(), profile, {}, options);
            --first;
        }
        routePoints.remove(0, first);
        auto destination = routePoints.takeLast();
        auto origin = routePoints.takeFirst();
        if (start && *start != origin) {
            routePoints.prepend(origin);
            origin = *start;
        }
        auto result = selection.connectRoutePointsStraight
            ? calculateStraightRoute(origin, destination, routePoints, profileSpeed(profile))
            : calculate(maps, origin, destination, profile, routePoints, options);
        // Android marks GPX route points as extra intermediates: they shape
        // the route but are not user-selected intermediate destinations.
        result.stopIndices.clear();
        return result;
    }

    QList<Route> parts;
    QList<QPointF> trackPoints;
    bool hasSavedRoute = false;
    const auto speed = profileSpeed(profile);
    if (selection.reverse)
        std::reverse(segments.begin(), segments.end());
    for (const auto &segment : segments) {
        if (options.progress && options.progress->cancelled)
            return {};
        Route part;
        const bool useInstructions = !selection.reverse && document.creator == QStringLiteral("OsmAndRouterV2")
            && !segment->routeSegments.isEmpty();
        QList<qsizetype> indices;
        part.points = gpxPoints(segment->points, useInstructions ? &indices : nullptr, options.progress);
        if (options.progress && options.progress->cancelled)
            return {};
        if (part.points.isEmpty())
            continue;
        if (selection.reverse)
            std::reverse(part.points.begin(), part.points.end());

        part.edgeTimes.resize(part.points.size() - 1);
        addSegmentTime(part, 0, part.points.size() - 1, 0, speed);
        // GPXRouteParams prefers saved OsmAndRouterV2 turn instructions.
        if (useInstructions) {
            for (const auto &bundle : segment->routeSegments) {
                if (options.progress && options.progress->cancelled)
                    return {};
                bool validIndex = false;
                const auto start = bundle->startTrackPointIndex.toLongLong(&validIndex);
                if (!validIndex || start < 0 || start >= indices.size() || indices.at(start) < 0)
                    continue;
                const auto point = indices.at(start);
                if (!bundle->turnType.isEmpty()) {
                    auto turn = TurnType::fromString(bundle->turnType.toStdString(), false);
                    const auto text = instruction(turn);
                    if (!text.isEmpty()) {
                        QString street, ref, exitRef;
                        const auto names = bundle->names.split(QLatin1Char(','), Qt::SkipEmptyParts);
                        for (const auto &name : names) {
                            bool valid = false;
                            const auto index = name.toInt(&valid);
                            if (!valid || index < 0 || index >= segment->routeTypes.size())
                                continue;
                            const auto &type = segment->routeTypes.at(index);
                            if (type->tag == QStringLiteral("name"))
                                street = type->value;
                            else if (type->tag == QStringLiteral("ref"))
                                ref = type->value;
                            else if (type->tag == QStringLiteral("junction:ref"))
                                exitRef = type->value;
                        }
                        part.steps.append({part.points.at(point), text, 0, point, bundle->turnType,
                                           bundle->skipTurn == QStringLiteral("true"),
                                           laneDirections(TurnType::lanesFromString(bundle->turnLanes.toStdString())),
                                           street, ref, exitRef, bundle->turnAngle.toFloat()});
                    }
                }
                const auto length = bundle->length.toLongLong();
                const double seconds = bundle->segmentTime.toDouble();
                if (length > 1 && length <= indices.size() - start) {
                    const auto end = indices.at(start + length - 1);
                    if (end > point) {
                        hasSavedRoute = true;
                        addSegmentTime(part, point, end, seconds, speed);
                    }
                }
            }
        }
        if (part.steps.isEmpty())
            addMissingTurns(part, speed);
        trackPoints.append(part.points);
        parts.append(std::move(part));
    }

    if (trackPoints.size() < 2)
        return noPath();
    auto skip = startIndex(trackPoints);
    // GpxRouteHelper gives the offline router room to join an attached OsmAnd route.
    if (hasSavedRoute && routeConnections && skip > 0) {
        skip = lookAheadForRouteConnection(trackPoints, skip);
    }
    if (skip == trackPoints.size() - 1 && start == trackPoints.last())
        --skip;
    for (auto &part : parts) {
        if (options.progress && options.progress->cancelled)
            return {};
        if (skip >= part.points.size()) {
            skip -= part.points.size();
            continue;
        }
        if (skip > 0) {
            part.points.remove(0, skip);
            part.edgeTimes.remove(0, skip);
            part.steps.removeIf([skip](const auto &step) { return step.pointIndex < skip; });
            for (auto &step : part.steps)
                step.pointIndex -= skip;
            skip = 0;
        }
        const auto endpoint = part.points.constFirst();
        const auto previous = route.points.isEmpty() ? start : std::optional(route.points.constLast());
        const auto gap = previous ? geoCoordinate(*previous).distanceTo(geoCoordinate(endpoint)) : 0;
        if (routeConnections && gap > 60) {
            const auto connector = calculateRoadRoute(maps, *previous, endpoint, profile, {}, options);
            if (connector.error.isEmpty())
                appendTrackPart(route, connector, speed);
            else
                route.warning = QCoreApplication::translate("RouteProvider",
                    "Could not calculate one or more offline track connections; straight lines are used.");
        }
        // RouteCalculationResult adds the actual position for a saved route; a
        // whole saved route with connections disabled is followed as-is.
        const double initialGap = hasSavedRoute ? 15 : 60;
        const bool insertStart = gap > initialGap && !(hasSavedRoute && wholeTrack && !routeConnections);
        if (route.points.isEmpty() && (insertStart || (gap > 0 && part.points.size() == 1)))
            route.points.append(*previous);
        appendTrackPart(route, part, speed);
    }
    if (route.points.size() < 2)
        return noPath();

    QList<double> distances{0};
    distances.reserve(route.points.size());
    for (qsizetype i = 1; i < route.points.size(); ++i)
        distances.append(distances.constLast()
            + geoCoordinate(route.points[i - 1]).distanceTo(geoCoordinate(route.points[i])));
    route.distance = distances.constLast();
    for (const auto seconds : route.edgeTimes)
        route.duration += seconds;
    std::stable_sort(route.steps.begin(), route.steps.end(),
                     [](const Step &left, const Step &right) { return left.pointIndex < right.pointIndex; });
    for (qsizetype i = 0; i < route.steps.size(); ++i) {
        auto &step = route.steps[i];
        const double end = i + 1 < route.steps.size() ? distances.at(route.steps[i + 1].pointIndex) : route.distance;
        step.distance = end - distances.at(step.pointIndex);
    }
    return route;
}

RouteProvider::Route RouteProvider::followTrackWithTargets(const TrackSelection &selection, const QList<QUrl> &maps,
                                                           const QString &profile, const TrackApproach &approach,
                                                           const Options &options, const QPointF &destination,
                                                           const QList<QPointF> &stops)
{
    if (options.progress && options.progress->cancelled)
        return {};
    const auto extracted = extractTrack(selection, options.progress);
    if (options.progress && options.progress->cancelled)
        return {};
    if (extracted.valid && extracted.routeMode && approach.position.isValid() && profile != transitProfile) {
        if (stops.isEmpty() && destination == extracted.routePoints.constLast())
            return followTrack(selection, maps, profile, approach, options);
        // Android routes to the requested endpoint, substituting explicit user
        // stops for the GPX route points when at least one stop is supplied.
        const auto coordinate = approach.position.coordinate();
        const QPointF start(coordinate.longitude(), coordinate.latitude());
        auto intermediates = stops;
        if (intermediates.isEmpty()) {
            const auto first = approach.fromBeginning ? qsizetype(0)
                : TrackStartPointFinder::find(extracted.routePoints, approach.position,
                                              approach.previousDistanceToFinish, true);
            intermediates = extracted.routePoints.sliced(first);
        }
        // The offline router cannot calculate a zero-length first leg. Keep
        // coincident user stops as ordered progress indices at the origin.
        qsizetype atStart = 0;
        while (!intermediates.isEmpty() && intermediates.constFirst() == start) {
            intermediates.removeFirst();
            ++atStart;
        }
        auto result = selection.connectRoutePointsStraight || profile == aircraftProfile
            ? calculateStraightRoute(start, destination, intermediates, profileSpeed(profile))
            : calculateRoadRoute(maps, start, destination, profile, intermediates, options);
        if (stops.isEmpty()) {
            result.stopIndices.clear(); // GPX route points are extra intermediates.
        } else if (result.error.isEmpty()) {
            while (atStart-- > 0)
                result.stopIndices.prepend(0);
        }
        result.gpx.reset();
        return result;
    }
    auto route = followTrack(selection, maps, profile, approach, options);
    if (!route.error.isEmpty() || route.points.isEmpty())
        return route;
    // GpxRouteHelper chooses the last near-equivalent track point and joins
    // the requested endpoint if it is more than 60 m from that point.
    qsizetype last = route.points.size() - 1;
    double best = std::numeric_limits<double>::max();
    for (qsizetype i = route.points.size(); i-- > 0;) {
        if (options.progress && options.progress->cancelled)
            return {};
        const auto distance = geoCoordinate(route.points.at(i)).distanceTo(geoCoordinate(destination));
        if (distance < best) {
            last = i;
            best = distance - 40;
        }
    }
    const auto join = route.points.at(last);
    if (last + 1 < route.points.size()) {
        route.points.resize(last + 1);
        route.edgeTimes.resize(last);
        route.steps.removeIf([last](const auto &step) { return step.pointIndex > last; });
        route.roads.removeIf([last](const auto &road) { return road.first >= last; });
        for (auto &road : route.roads)
            road.last = std::min(road.last, last);
        route.alarms.removeIf([last](const auto &alarm) { return alarm.first > last; });
        for (auto &alarm : route.alarms)
            alarm.last = std::min(alarm.last, last);
        route.updateTerminalTunnelWarnings();
        route.trafficLights.removeIf([last](const auto index) { return index > last; });
    }
    route.stopIndices.clear();
    const auto finalGap = geoCoordinate(join).distanceTo(geoCoordinate(destination));
    if (finalGap > 60) {
        auto connector = approach.routeConnections && usesOfflineRouter(profile)
            ? calculateRoadRoute(maps, join, destination, profile, {}, options)
            : calculateStraightRoute(join, destination, {}, profileSpeed(profile));
        if (!connector.error.isEmpty()) {
            connector = calculateStraightRoute(join, destination, {}, profileSpeed(profile));
            route.warning = QCoreApplication::translate("RouteProvider",
                "Could not calculate one or more offline track connections; straight lines are used.");
        }
        appendTrackPart(route, connector, profileSpeed(profile));
    }
    if (route.points.size() < 2) {
        Route result;
        result.error = QCoreApplication::translate("RouteProvider", "The GPX selection has no navigable path.");
        return result;
    }
    qsizetype previous = 0;
    for (const auto &stop : stops) {
        qsizetype nearest = previous;
        double distance = std::numeric_limits<double>::max();
        for (qsizetype i = previous; i < route.points.size(); ++i) {
            if (options.progress && options.progress->cancelled)
                return {};
            const auto candidate = geoCoordinate(stop).distanceTo(geoCoordinate(route.points.at(i)));
            if (candidate < distance) {
                nearest = i;
                distance = candidate;
            } else if (candidate > 25 && distance < 25) {
                // Android keeps the first nearby pass on looping routes.
                break;
            }
        }
        route.stopIndices.append(nearest);
        previous = nearest;
    }
    QList<double> distances{0};
    for (qsizetype i = 1; i < route.points.size(); ++i)
        distances.append(distances.constLast()
            + geoCoordinate(route.points.at(i - 1)).distanceTo(geoCoordinate(route.points.at(i))));
    route.distance = distances.constLast();
    for (qsizetype i = 0; i < route.steps.size(); ++i) {
        auto &step = route.steps[i];
        const double end = i + 1 < route.steps.size() ? distances.at(route.steps[i + 1].pointIndex) : route.distance;
        step.distance = end - distances.at(step.pointIndex);
    }
    route.duration = 0;
    for (const auto seconds : route.edgeTimes)
        route.duration += seconds;
    route.gpx.reset();
    return route;
}
