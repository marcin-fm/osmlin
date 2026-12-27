#include "routing/RoutePlanner.h"

void RoutePlanner::addStop(const QPointF &point)
{
    insertStop(point, 1);
}

bool RoutePlanner::insertStop(const QPointF &point, int position, const QString &name, bool address)
{
    if (m_liveGuidance.guiding() || m_liveGuidance.paused() || followingTrack() || publicTransport()
        || (m_state != Ready && m_state != Failed && m_state != Calculating
            && !(m_stopEdit.active() && m_state == PickStart)))
        return false;
    if (m_stopEdit.active()) {
        if (!m_stopEdit.insert(point, position, name, address))
            return false;
        emit draftStopsChanged();
        return true;
    }
    if (!insertWaypoint(point, position, m_state != PickStart))
        return false;
    ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] {
        return alive && publication == alive->m_resultPublication;
    };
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
    return snapshot(m_profileTransaction.router(), m_state != PickStart);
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
    if (m_liveGuidance.guiding() || m_liveGuidance.paused())
        return;
    if (m_stopEdit.active()) {
        if (m_stopEdit.move(from, to))
            emit draftStopsChanged();
        return;
    }
    if (moveWaypoint(from, to))
        notifyLiveStopsChanged();
}

void RoutePlanner::sortStopsByDistance(const QGeoCoordinate &currentLocation)
{
    const auto &stops = m_stopEdit.active() ? m_stopEdit.stops() : allStops();
    if (m_liveGuidance.guiding() || m_liveGuidance.paused() || followingTrack() || publicTransport() || !destinationSet() || stops.size() < 2)
        return;

    const QPointF fallbackStart = m_stopEdit.active() ? m_stopEdit.start().value_or(stops.first())
        : m_state == PickStart ? stops.first() : start();
    const auto resolvedStart = currentLocation.isValid()
        ? currentLocation : QGeoCoordinate(fallbackStart.y(), fallbackStart.x());
    if (!(m_stopEdit.active() ? m_stopEdit.sortByDistance(resolvedStart)
                              : orderWaypoints(resolvedStart)))
        return;
    if (m_stopEdit.active()) {
        emit draftStopsChanged();
        return;
    }
    notifyLiveStopsChanged();
}

void RoutePlanner::removeStop(int index)
{
    if (m_liveGuidance.guiding() || m_liveGuidance.paused())
        return;
    if (m_stopEdit.active()) {
        if (m_stopEdit.remove(index))
            emit draftStopsChanged();
        return;
    }
    if (removeWaypoint(index))
        notifyLiveStopsChanged();
}

bool RoutePlanner::canEditRouteTargets() const
{
    return destinationSet() && !m_stopEdit.active() && !m_liveGuidance.guiding() && !m_liveGuidance.paused()
        && !followingTrack() && !publicTransport();
}

bool RoutePlanner::moveRouteTarget(int index, int direction)
{
    if (!canEditRouteTargets() || !moveTarget(index, direction))
        return false;
    notifyLiveStopsChanged();
    return true;
}

bool RoutePlanner::removeRouteTarget(int index, const QPointF &expected)
{
    if (!canEditRouteTargets())
        return false;
    const auto result = removeTarget(index, expected);
    if (result == Removal::Rejected)
        return false;
    if (result == Removal::ClearRoute)
        clear();
    else
        notifyLiveStopsChanged();
    return true;
}
