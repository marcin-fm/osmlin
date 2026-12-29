#include "RouteTargets.h"

#include "routing/ordering/RouteStopOrder.h"
#include "routing/quick-actions/RouteQuickAction.h"

#include <algorithm>
#include <utility>

std::optional<RouteTargets> RouteTargets::through(const QList<QPointF> &points)
{
    RouteTargets route;
    for (const auto &point : points) {
        if (!QGeoCoordinate(point.y(), point.x()).isValid())
            return std::nullopt;
        if (route.m_stops.isEmpty() || route.m_stops.constLast() != point)
            route.m_stops.append(point);
    }
    if (route.m_stops.size() < 2)
        return std::nullopt;
    route.m_start = route.m_stops.takeFirst();
    route.chooseEnd(route.m_stops.takeLast());
    return route;
}

QList<QPointF> RouteTargets::itinerary(QList<QPointF> remaining) const
{
    if (m_destinationSet)
        remaining.append(m_end);
    return remaining;
}

QGeoCoordinate RouteTargets::nextExplicitTarget(qsizetype passed) const
{
    if (passed >= m_stops.size() && !m_destinationSet)
        return {};
    const auto &point = passed < m_stops.size() ? m_stops.at(passed) : m_end;
    return {point.y(), point.x()};
}

StopEditTransaction::Snapshot RouteTargets::snapshot(const QString &profile, bool hasStart) const
{
    return {m_stops, m_start, m_end, profile, m_destinationSet, hasStart, m_stopNames};
}

void RouteTargets::chooseEnd(QPointF point)
{
    m_end = point;
    m_destinationSet = true;
}

void RouteTargets::clearItinerary()
{
    m_stops.clear();
    m_stopNames.clear();
    m_destinationSet = false;
}

void RouteTargets::retainStops(QList<QPointF> remaining)
{
    m_stops = std::move(remaining);
    m_stopNames.removeIf([this](const auto &entry) { return !m_stops.contains(entry.first); });
}

RouteQuickAction::Removal RouteTargets::removeNext(bool ready, bool hasDestination, bool guiding, bool paused,
                                                   bool validFix, bool busy, qsizetype passed)
{
    const auto decision = RouteQuickAction::removeNext(ready, hasDestination, guiding, paused,
                                                        validFix, busy, passed, m_stops.size());
    if (decision.operation == RouteQuickAction::Removal::Remove)
        removeWaypoint(decision.index);
    return decision.operation;
}

bool RouteTargets::restoreDeparture(QPointF start, QList<QPointF> stops)
{
    const bool changed = stops != m_stops;
    m_start = start;
    m_stops = std::move(stops);
    m_stopNames.removeIf([this](const auto &entry) { return !m_stops.contains(entry.first); });
    return changed;
}

void RouteTargets::applyQuickAction(const RouteQuickAction::Decision &decision, QPointF point, int action,
                                    QPointF trackEnd, const QList<QPointF> &remainingStops)
{
    if (decision.promoteTrackEnd)
        chooseEnd(trackEnd);
    using RouteQuickAction::Operation;
    if (decision.operation != Operation::Retarget && decision.operation != Operation::InsertBeforeStart
        && decision.operation != Operation::InsertTrackOrTransit)
        return;
    if (decision.operation == Operation::Retarget)
        retainStops(remainingStops);
    if (action == 1) {
        m_end = point;
    } else if (action == 2) {
        m_stops.append(m_end);
        m_end = point;
    } else if (action == 3) {
        m_stops.prepend(point);
    }
}

void RouteTargets::commitDraft(const StopEditTransaction::Delta &delta)
{
    m_stops = delta.stops;
    m_stopNames = delta.stopNames;
    m_end = delta.end;
    if (delta.startChanged)
        m_start = *delta.start;
}

void RouteTargets::setStopName(const QPointF &point, const QString &name)
{
    m_stopNames.removeIf([&point](const auto &entry) { return entry.first == point; });
    if (m_stops.contains(point) && !name.trimmed().isEmpty())
        m_stopNames.append({point, name});
}

bool RouteTargets::reverseItinerary()
{
    qSwap(m_start, m_end);
    if (m_stops.size() < 2)
        return false;
    std::reverse(m_stops.begin(), m_stops.end());
    return true;
}

bool RouteTargets::insertWaypoint(const QPointF &point, int position, bool hasStart)
{
    if (!QGeoCoordinate(point.y(), point.x()).isValid() || m_stops.contains(point)
        || (hasStart && m_start == point) || !m_destinationSet || point == m_end
        || position < 0 || position > 2)
        return false;
    if (position == 0)
        m_stops.prepend(point);
    else if (position == 1)
        m_stops.append(point);
    else {
        m_stops.append(m_end);
        m_end = point;
    }
    return true;
}

bool RouteTargets::moveWaypoint(qsizetype from, qsizetype to)
{
    if (from < 0 || from >= m_stops.size() || to < 0 || to >= m_stops.size() || from == to)
        return false;
    m_stops.move(from, to);
    return true;
}

bool RouteTargets::removeWaypoint(qsizetype index)
{
    if (index < 0 || index >= m_stops.size())
        return false;
    const auto removed = m_stops.takeAt(index);
    if (!m_stops.contains(removed))
        setStopName(removed, {});
    return true;
}

bool RouteTargets::orderWaypoints(const QGeoCoordinate &origin)
{
    return RouteStopOrder::improve(m_stops, origin, m_end);
}

bool RouteTargets::moveTarget(qsizetype index, int direction)
{
    const auto last = m_stops.size();
    if (!m_destinationSet || index < 0 || index > last || (direction != -1 && direction != 1))
        return false;
    const auto next = index + direction;
    if (next < 0 || next > last)
        return false;
    if (next < last && index < last)
        return moveWaypoint(index, next);
    qSwap(m_end, m_stops[qMin(index, next)]);
    m_stopNames.removeIf([this](const auto &entry) { return !m_stops.contains(entry.first); });
    return true;
}

RouteTargets::Removal RouteTargets::removeTarget(qsizetype index, const QPointF &expected)
{
    if (!m_destinationSet || index < 0 || index > m_stops.size())
        return Removal::Rejected;
    if (index < m_stops.size()) {
        if (m_stops.at(index) != expected)
            return Removal::Rejected;
        removeWaypoint(index);
    } else {
        if (m_end != expected)
            return Removal::Rejected;
        if (m_stops.isEmpty())
            return Removal::ClearRoute;
        m_end = m_stops.takeLast();
        m_stopNames.removeIf([this](const auto &entry) { return !m_stops.contains(entry.first); });
    }
    return Removal::Changed;
}
