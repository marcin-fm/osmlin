#include "RouteProgress.h"

#include "RouteProjection.h"

namespace {
QGeoCoordinate coordinate(const QPointF &point)
{
    return {point.y(), point.x()};
}

double angleDifference(double a, double b)
{
    return std::abs(std::remainder(a - b, 360.0));
}
}

void RouteProgress::reset(const RouteProvider::Route &route, const QList<QPointF> &stops)
{
    m_guidanceDirections = stops.isEmpty() ? std::nullopt
                                           : RouteProvider::associateIntermediateDirections(route, stops);
    m_node = 0;
    m_step = 0;
    m_guidanceStep = 0;
    m_previous = {};
    m_deviceHasBearing = false;
    m_oppositeDirectionSince = {};
    m_remaining.resize(route.points.size());
    m_remainingTime.fill(0, route.points.size());
    const bool timed = !route.points.isEmpty() && route.edgeTimes.size() == route.points.size() - 1;
    if (!m_remaining.isEmpty())
        m_remaining.last() = 0;
    for (qsizetype i = route.points.size() - 2; i >= 0; --i) {
        m_remaining[i] = m_remaining.at(i + 1)
            + coordinate(route.points.at(i)).distanceTo(coordinate(route.points.at(i + 1)));
        if (timed)
            m_remainingTime[i] = m_remainingTime.at(i + 1) + route.edgeTimes.at(i);
    }
}

double RouteProgress::distanceToPoint(const Update &progress, qsizetype point) const
{
    return progress.remaining - m_remaining.at(point);
}

QGeoPositionInfo RouteProgress::estimateInTunnel(const QGeoPositionInfo &fix, const Update &progress,
                                                 const RouteProvider::Route &route, qint64 elapsedMs) const
{
    const auto speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    if (!fix.isValid() || !std::isfinite(speed) || speed <= 0 || elapsedMs < 2000
        || progress.matchedEdge < 0 || progress.offRoute || progress.wrongDirection
        || m_remaining.size() != route.points.size())
        return {};

    for (const auto &alarm : route.alarms) {
        if (alarm.type != RouteProvider::AlarmType::Tunnel || alarm.first < 0
            || alarm.last <= alarm.first || alarm.last >= m_remaining.size()
            || alarm.last <= progress.matchedEdge || distanceToPoint(progress, alarm.last) <= 0
            || distanceToPoint(progress, alarm.first) > 250)
            continue;

        double tunnelSpeed = std::min(speed, 27.0);
        for (const auto &span : route.roads) {
            if (span.last > alarm.first && span.first < alarm.last && span.maximumSpeed > 0)
                tunnelSpeed = std::min(tunnelSpeed, span.maximumSpeed);
        }
        const auto start = std::min(progress.remaining, m_remaining.at(alarm.first));
        const double remaining = start - tunnelSpeed * elapsedMs / 1000;
        const double beyondExit = m_remaining.at(alarm.last) - remaining;
        if (beyondExit >= 100)
            return {};

        // Continue along the tunnel's final segment, even if the road turns at the exit.
        auto edge = alarm.last - 1;
        if (beyondExit < 0) {
            const auto next = std::upper_bound(m_remaining.crbegin(), m_remaining.crend(),
                                               remaining) - m_remaining.crbegin();
            edge = m_remaining.size() - next - 1;
        }
        if (edge < 0 || edge + 1 >= route.points.size())
            return {};
        const auto from = coordinate(route.points.at(edge));
        const auto to = coordinate(route.points.at(edge + 1));
        if (beyondExit >= 0 && from == to)
            return {};
        const auto bearing = from.azimuthTo(to);
        auto position = from.atDistanceAndAzimuth(m_remaining.at(edge) - remaining, bearing);
        position.setAltitude(fix.coordinate().altitude());
        QGeoPositionInfo estimate(position, fix.timestamp().addMSecs(elapsedMs));
        estimate.setAttribute(QGeoPositionInfo::GroundSpeed, tunnelSpeed);
        estimate.setAttribute(QGeoPositionInfo::Direction, bearing);
        return estimate;
    }
    return {};
}

static qsizetype matchedNode(const QList<QPointF> &points, const QGeoCoordinate &location,
                             qsizetype node, double movement, double tolerance)
{
    const auto last = points.size() - 1;
    const auto segmentDistance = [&points, &location](qsizetype i) {
        return location.distanceTo(RouteProjection::ontoSegment(location, points.at(i), points.at(i + 1)).coordinate);
    };
    while (node < last) {
        const auto distance = node > 0 ? segmentDistance(node - 1) : location.distanceTo(coordinate(points.first()));
        const bool far = distance >= 250;
        const auto limit = std::min(last, node + (far ? 15 : 8));
        auto best = node;
        double bestDistance = segmentDistance(best);
        for (auto i = node + 1; i < limit; ++i) {
            const auto candidate = segmentDistance(i);
            if (candidate < bestDistance) {
                bestDistance = candidate;
                best = i;
            }
        }

        bool progressed = far && bestDistance < distance;
        if (!far && (bestDistance < distance || bestDistance < tolerance / 8)) {
            progressed = distance > tolerance;
            if (!progressed && (node > 0 || best > 0) && std::isfinite(movement)) {
                const auto toNode = location.azimuthTo(coordinate(points.at(node)));
                const auto nextBearing = coordinate(points.at(best)).azimuthTo(coordinate(points.at(best + 1)));
                progressed = angleDifference(movement, toNode) > angleDifference(movement, nextBearing);
            }
        }
        if (!progressed)
            break;
        node = best + 1;
    }
    return node;
}

RouteProgress::Update RouteProgress::advance(const QGeoPositionInfo &fix, const RouteProvider::Route &route,
                                             double arrivalDistance, double recalcDistance)
{
    const auto location = fix.coordinate();
    const auto &points = route.points;
    if (points.size() < 2)
        return {};
    const auto last = points.size() - 1;
    const auto accuracy = fix.attribute(QGeoPositionInfo::HorizontalAccuracy);
    const double tolerance = accuracy > 0 ? 30 + accuracy : 60;
    const auto bearing = fix.attribute(QGeoPositionInfo::Direction);
    if (std::isfinite(bearing))
        m_deviceHasBearing = true;
    double movement = bearing;
    if (!m_deviceHasBearing && m_previous.isValid() && m_previous != location)
        movement = m_previous.azimuthTo(location);
    m_previous = location;

    m_node = matchedNode(points, location, m_node, movement, tolerance);

    // At the start, project onto the first edge for progress and prompts,
    // but measure deviation from the first route point.
    const auto start = std::max<qsizetype>(0, m_node - 1);
    const auto projected = RouteProjection::ontoSegment(location, points.at(start), points.at(start + 1)).coordinate;
    const double allowedDeviation = recalcDistance > 0 ? recalcDistance : 2 * tolerance;
    const double distanceFromRoute = m_node == 0
        ? location.distanceTo(coordinate(points.first())) : location.distanceTo(projected);
    const bool offRoute = distanceFromRoute > allowedDeviation;
    const auto next = coordinate(points.at(m_node));
    auto previous = QGeoCoordinate();
    for (auto i = m_node; i > 0;) {
        const auto candidate = coordinate(points.at(--i));
        if (candidate.distanceTo(next) >= 15) {
            previous = candidate;
            break;
        }
    }
    const double routeBearing = previous.isValid() ? previous.azimuthTo(next) : location.azimuthTo(next);
    // Android requires a device bearing and ignores the emulator's 90-degree sentinel.
    const bool wrongDirection = std::isfinite(bearing) && bearing != 90
        && angleDifference(bearing, routeBearing) > 90
        && location.distanceTo(next) > allowedDeviation;
    const auto timestamp = fix.timestamp();
    const bool oppositeDirection = timestamp.isValid() && std::isfinite(bearing)
        && location.distanceTo(next) > tolerance
        && angleDifference(bearing, location.azimuthTo(next)) > 135;
    if (!oppositeDirection)
        m_oppositeDirectionSince = {};
    else if (!m_oppositeDirectionSince.isValid() || timestamp < m_oppositeDirectionSince)
        m_oppositeDirectionSince = timestamp;
    const bool turnAround = oppositeDirection && m_oppositeDirectionSince.msecsTo(timestamp) > 10'000;
    const auto destinationDistance = location.distanceTo(coordinate(points.last()));
    const double edgeRemaining = projected.distanceTo(coordinate(points.at(start + 1)));
    const double remaining = edgeRemaining + m_remaining.at(start + 1);
    const double edgeLength = m_remaining.at(start) - m_remaining.at(start + 1);
    const double fraction = edgeLength > 0 ? std::clamp(edgeRemaining / edgeLength, 0.0, 1.0) : 0;
    const double remainingSeconds = m_remainingTime.at(start + 1)
        + fraction * (m_remainingTime.at(start) - m_remainingTime.at(start + 1));
    const auto legEnd = start + 1;
    const auto reached = location.distanceTo(coordinate(points.at(legEnd))) < arrivalDistance ? legEnd : start;
    const auto passedStops = std::upper_bound(route.stopIndices.cbegin(), route.stopIndices.cend(), reached)
        - route.stopIndices.cbegin();
    const bool arrived = !offRoute && passedStops == route.stopIndices.size()
        && m_node >= last - 1 && destinationDistance < arrivalDistance;

    while (m_step < route.steps.size() && route.steps.at(m_step).pointIndex <= start)
        ++m_step;
    auto spokenStep = m_step;
    while (spokenStep < route.steps.size() && route.steps.at(spokenStep).skipSpeech)
        ++spokenStep;
    const auto distanceAfterTurn = spokenStep == route.steps.size() ? 0
        : m_remaining.at(route.steps.at(spokenStep).pointIndex);
    const auto spokenDistance = std::max(0.0, remaining - distanceAfterTurn);
    auto followingStep = spokenStep + 1;
    while (followingStep < route.steps.size() && route.steps.at(followingStep).skipSpeech)
        ++followingStep;
    const auto followingDistance = followingStep < route.steps.size()
        ? distanceAfterTurn - m_remaining.at(route.steps.at(followingStep).pointIndex) : 0;
    if (followingDistance <= 0)
        followingStep = -1;
    const auto stop = route.stopIndices.value(passedStops, last);
    const auto remainingToStop = std::max(0.0, remaining - m_remaining.value(stop));
    const auto secondsToStop = std::max(0.0, remainingSeconds - m_remainingTime.value(stop));
    Update update;
    if (m_step < route.steps.size()) {
        const auto &next = route.steps.at(m_step);
        update = {next.instruction, remaining, std::max(0.0, remaining - m_remaining.at(next.pointIndex)),
                 offRoute, arrived, passedStops, spokenStep, spokenDistance, remainingSeconds,
                 followingStep, followingDistance, m_step, start, remainingToStop, secondsToStop, wrongDirection,
                 distanceFromRoute, turnAround, m_node};
    } else {
        update = {{}, remaining, remaining, offRoute, arrived, passedStops, spokenStep, spokenDistance,
                  remainingSeconds, followingStep, followingDistance, -1, start, remainingToStop, secondsToStop,
                  wrongDirection, distanceFromRoute, turnAround, m_node};
    }
    if (m_guidanceDirections) {
        const auto &directions = m_guidanceDirections->directions;
        while (m_guidanceStep < directions.size() && directions.at(m_guidanceStep).pointIndex <= start)
            ++m_guidanceStep;
        auto index = m_guidanceStep;
        while (index < directions.size() && directions.at(index).skipSpeech)
            ++index;
        update.guidanceStep = index;
        const double after = index < directions.size() ? m_remaining.at(directions.at(index).pointIndex) : 0;
        update.guidanceDistance = std::max(0.0, remaining - after);
        auto following = index + 1;
        while (following < directions.size() && (directions.at(following).skipSpeech
               || directions.at(following).pointIndex <= directions.at(index).pointIndex))
            ++following;
        if (following < directions.size()) {
            update.guidanceFollowingDistance = after - m_remaining.at(directions.at(following).pointIndex);
            if (update.guidanceFollowingDistance > 0)
                update.guidanceFollowingStep = following;
        }
        update.guidanceIntermediate = passedStops < m_guidanceDirections->stopDirections.size()
            && m_guidanceDirections->stopDirections.at(passedStops) == index;
    }
    return update;
}
