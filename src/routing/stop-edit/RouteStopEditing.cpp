#include "routing/RoutePlanner.h"

#include "routing/ordering/RouteStopOrder.h"

void RoutePlanner::addStop(const QPointF &point)
{
    insertStop(point, 1);
}

bool RoutePlanner::insertStop(const QPointF &point, int position, const QString &name, bool address)
{
    const auto &stops = m_stopEdit.active() ? m_stopEdit.stops() : m_stops;
    const auto &end = m_stopEdit.active() ? m_stopEdit.end() : m_end;
    const auto start = m_stopEdit.active() ? m_stopEdit.start()
        : m_state == PickStart ? std::nullopt : std::optional{m_start};
    if (m_guiding || m_guidancePaused || followingTrack() || publicTransport()
        || (m_state != Ready && m_state != Failed && m_state != Calculating
            && !(m_stopEdit.active() && m_state == PickStart))
        || !QGeoCoordinate(point.y(), point.x()).isValid() || stops.contains(point)
        || !m_destinationSet || start == point || point == end || position < 0 || position > 2)
        return false;
    if (m_stopEdit.active()) {
        m_stopEdit.insert(point, position, name, address);
        emit draftStopsChanged();
        return true;
    }
    ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
    if (position == 0)
        m_stops.prepend(point);
    else if (position == 1)
        m_stops.append(point);
    else {
        m_stops.append(m_end);
        m_end = point;
    }
    emit navigationTargetSelected(point, name, address);
    if (!current())
        return true;
    emit stopsChanged();
    if (!current())
        return true;
    emit nextTargetChanged();
    if (current())
        calculate();
    return true;
}

StopEditTransaction::Snapshot RoutePlanner::stopEditSnapshot() const
{
    return {m_stops, m_start, m_end, m_profile, m_destinationSet, m_state != PickStart};
}

void RoutePlanner::beginStopEdit()
{
    if (m_stopEdit.active())
        return;
    m_stopEdit.begin(stopEditSnapshot());
    emit draftStopsChanged();
    emit draftEndpointsChanged();
}

void RoutePlanner::cancelStopEdit()
{
    m_stopEdit.clear();
    emit draftStopsChanged();
    emit draftEndpointsChanged();
}

void RoutePlanner::notifyLiveStopsChanged()
{
    ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    emit stopsChanged();
    if (alive && publication == alive->m_resultPublication
        && m_state != PickStart && m_state != PickDestination)
        calculate();
}

void RoutePlanner::moveStop(int from, int to)
{
    const auto &stops = m_stopEdit.active() ? m_stopEdit.stops() : m_stops;
    if (m_guiding || m_guidancePaused || from < 0 || from >= stops.size() || to < 0 || to >= stops.size() || from == to)
        return;
    if (m_stopEdit.active()) {
        m_stopEdit.move(from, to);
        emit draftStopsChanged();
        return;
    }
    m_stops.move(from, to);
    notifyLiveStopsChanged();
}

void RoutePlanner::sortStopsByDistance(const QGeoCoordinate &currentLocation)
{
    const auto &stops = m_stopEdit.active() ? m_stopEdit.stops() : m_stops;
    if (m_guiding || m_guidancePaused || followingTrack() || publicTransport() || !m_destinationSet || stops.size() < 2)
        return;

    const QPointF fallbackStart = m_stopEdit.active() ? m_stopEdit.start().value_or(stops.first())
        : m_state == PickStart ? stops.first() : m_start;
    const QPointF end = m_stopEdit.active() ? m_stopEdit.end() : m_end;
    const auto resolvedStart = currentLocation.isValid()
        ? currentLocation : QGeoCoordinate(fallbackStart.y(), fallbackStart.x());
    if (!(m_stopEdit.active() ? m_stopEdit.sortByDistance(resolvedStart)
                         : RouteStopOrder::improve(m_stops, resolvedStart, end)))
        return;
    if (m_stopEdit.active()) {
        emit draftStopsChanged();
        return;
    }
    notifyLiveStopsChanged();
}

void RoutePlanner::removeStop(int index)
{
    const auto &stops = m_stopEdit.active() ? m_stopEdit.stops() : m_stops;
    if (m_guiding || m_guidancePaused || index < 0 || index >= stops.size())
        return;
    if (m_stopEdit.active()) {
        m_stopEdit.remove(index);
        emit draftStopsChanged();
        return;
    }
    m_stops.takeAt(index);
    notifyLiveStopsChanged();
}

bool RoutePlanner::canEditRouteTargets() const
{
    return m_destinationSet && !m_stopEdit.active() && !m_guiding && !m_guidancePaused
        && !followingTrack() && !publicTransport();
}

bool RoutePlanner::moveRouteTarget(int index, int direction)
{
    const auto destinationIndex = m_stops.size();
    if (!canEditRouteTargets() || index < 0 || index > destinationIndex
        || (direction != -1 && direction != 1))
        return false;
    const auto nextIndex = index + direction;
    if (nextIndex < 0 || nextIndex > destinationIndex)
        return false;
    if (nextIndex < destinationIndex && index < destinationIndex) {
        moveStop(index, nextIndex);
        return true;
    }
    const auto stopIndex = qMin(index, nextIndex);
    qSwap(m_end, m_stops[stopIndex]);
    notifyLiveStopsChanged();
    return true;
}

bool RoutePlanner::removeRouteTarget(int index, const QPointF &expected)
{
    const auto destinationIndex = m_stops.size();
    if (!canEditRouteTargets() || index < 0 || index > destinationIndex)
        return false;
    if (index < destinationIndex) {
        if (m_stops.at(index) != expected)
            return false;
        removeStop(index);
        return true;
    }
    if (m_end != expected)
        return false;
    if (m_stops.isEmpty()) {
        clear();
        return true;
    }
    m_end = m_stops.takeLast();
    notifyLiveStopsChanged();
    return true;
}
