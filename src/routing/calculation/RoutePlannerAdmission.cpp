#include "routing/RoutePlanner.h"
#include "RouteCalculationRequest.h"

#include <algorithm>

void RoutePlanner::setMaps(const QList<QUrl> &maps)
{
    if (m_maps == maps)
        return;
    m_avoidedRoads.discardLookup();
    const bool coverageRemoved = std::any_of(m_maps.cbegin(), m_maps.cend(), [&maps](const auto &oldMap) {
        return !maps.contains(oldMap);
    });
    m_maps = maps;
    emit canAvoidRoadChanged();
    if (coverageRemoved && !m_recovery.pending() && m_profileTransaction.router() != RouteProvider::aircraftProfile)
        clear();
}

void RoutePlanner::calculate(Reset mode)
{
    if (m_calculationLifecycle.beginCalculation() && !resetNavigation(mode))
        return;
    const auto publication = ++m_resultPublication;
    const QPointer<RoutePlanner> alive(this);
    const auto current = [&] { return alive && alive->m_resultPublication == publication; };
    if (m_calculationLifecycle.quickActionGuidance() && m_presentation.setNavigation({})) {
        emit navigationChanged();
        if (!current())
            return;
    }
    m_result.clear();
    m_alarmGuidance.clearIndex();
    setState(Calculating);
    if (!current())
        return;
    emit routeChanged();
    if (!current())
        return;
    if (!m_recovery.restoring() || recoveryCurrent(m_recovery.attempt()))
        startCalculation();
}

void RoutePlanner::startCalculation(std::optional<QPointF> rerouteStart)
{
    m_calculationLifecycle.scheduleRequest(
        {m_maps, m_planning.targets, m_profileTransaction, m_routingOptions, m_avoidedRoads,
         m_settings, m_trackFollowing, m_progressSession}, rerouteStart);
}
