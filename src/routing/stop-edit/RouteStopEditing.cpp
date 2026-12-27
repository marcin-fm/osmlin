#include "routing/RoutePlanner.h"

void RoutePlanner::addStop(const QPointF &point)
{
    insertStop(point, 1);
}

bool RoutePlanner::insertStop(const QPointF &point, int position, const QString &name, bool address)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || followingTrack() || publicTransport()
        || (m_state != Ready && m_state != Failed && m_state != Calculating
            && !(m_planning.draft.active() && m_state == PickStart)))
        return false;
    const auto edit = m_planning.insert(point, position, name, address, m_state != PickStart);
    if (edit == RoutePlanningSession::Edit::Rejected)
        return false;
    if (edit == RoutePlanningSession::Edit::Draft) {
        emit draftStopsChanged();
        return true;
    }
    publishPlanningChange(RoutePlanningSession::inserted(point, name, address));
    return true;
}

StopEditTransaction::Snapshot RoutePlanner::stopEditSnapshot() const
{
    return m_planning.targets.snapshot(m_profileTransaction.router(), m_state != PickStart);
}

void RoutePlanner::beginStopEdit()
{
    if (m_planning.draft.active())
        return;
    m_planning.draft.begin(stopEditSnapshot());
    emit draftStopsChanged();
    emit draftEndpointsChanged();
}

void RoutePlanner::cancelStopEdit()
{
    m_planning.draft.clear();
    emit draftStopsChanged();
    emit draftEndpointsChanged();
}

void RoutePlanner::publishPlanningChange(const RoutePlanningSession::Change &change)
{
    if (change.advancesPublication())
        ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto publication = m_resultPublication;
    const auto current = [&] { return alive && publication == alive->m_resultPublication; };

    if (change.publishesDraft()) {
        emit draftStopsChanged();
        if (!current())
            return;
        emit draftEndpointsChanged();
        if (!current())
            return;
    }
    for (const auto &[point, name, address] : change.selected) {
        emit navigationTargetSelected(point, name, address);
        if (!current())
            return;
    }
    if (change.checksThroughStops() && !m_planning.targets.allStops().isEmpty()) {
        const auto usesPublicTransport = publicTransport();
        if (!current())
            return;
        if (usesPublicTransport) {
            setProfile(QStringLiteral("car"));
            if (!current())
                return;
        }
        emit stopsChanged();
        if (!current())
            return;
    }
    if (change.publishesStops()) {
        emit stopsChanged();
        if (!current())
            return;
    }
    if (change.publishesNextTarget()) {
        emit nextTargetChanged();
        if (!current())
            return;
    }
    if (change.calculates(m_state == PickStart || m_state == PickDestination))
        calculate();
}

void RoutePlanner::notifyLiveStopsChanged()
{
    publishPlanningChange(RoutePlanningSession::liveStops());
}

void RoutePlanner::moveStop(int from, int to)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused())
        return;
    const auto edit = m_planning.move(from, to);
    if (edit == RoutePlanningSession::Edit::Draft)
        emit draftStopsChanged();
    else if (edit == RoutePlanningSession::Edit::Committed)
        notifyLiveStopsChanged();
}

void RoutePlanner::sortStopsByDistance(const QGeoCoordinate &currentLocation)
{
    const auto &stops = m_planning.draft.active() ? m_planning.draft.stops() : m_planning.targets.allStops();
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || followingTrack() || publicTransport() || !m_planning.targets.destinationSet() || stops.size() < 2)
        return;

    const QPointF fallbackStart = m_planning.draft.active() ? m_planning.draft.start().value_or(stops.first())
        : m_state == PickStart ? stops.first() : m_planning.targets.start();
    const auto resolvedStart = currentLocation.isValid()
        ? currentLocation : QGeoCoordinate(fallbackStart.y(), fallbackStart.x());
    if (!(m_planning.draft.active() ? m_planning.draft.sortByDistance(resolvedStart)
                              : m_planning.targets.orderWaypoints(resolvedStart)))
        return;
    if (m_planning.draft.active()) {
        emit draftStopsChanged();
        return;
    }
    notifyLiveStopsChanged();
}

void RoutePlanner::removeStop(int index)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused())
        return;
    const auto edit = m_planning.remove(index);
    if (edit == RoutePlanningSession::Edit::Draft)
        emit draftStopsChanged();
    else if (edit == RoutePlanningSession::Edit::Committed)
        notifyLiveStopsChanged();
}

bool RoutePlanner::canEditRouteTargets() const
{
    return m_planning.targets.destinationSet() && !m_planning.draft.active() && !m_calculationLifecycle.live().guiding() && !m_calculationLifecycle.live().paused()
        && !followingTrack() && !publicTransport();
}

bool RoutePlanner::moveRouteTarget(int index, int direction)
{
    if (!canEditRouteTargets() || !m_planning.targets.moveTarget(index, direction))
        return false;
    notifyLiveStopsChanged();
    return true;
}

bool RoutePlanner::removeRouteTarget(int index, const QPointF &expected)
{
    if (!canEditRouteTargets())
        return false;
    const auto result = m_planning.targets.removeTarget(index, expected);
    if (result == RouteTargets::Removal::Rejected)
        return false;
    if (result == RouteTargets::Removal::ClearRoute)
        clear();
    else
        notifyLiveStopsChanged();
    return true;
}
