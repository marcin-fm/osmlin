#include "TrackFollowingState.h"

void TrackFollowingState::loadPolicy(bool fromBeginning, bool routeConnections, bool recalculateReverse)
{
    m_fromBeginning = fromBeginning;
    m_routeConnections = routeConnections;
    loadRecalculateReversePolicy(recalculateReverse);
}

TrackFollowingState::CalculationRequest TrackFollowingState::calculationRequest(
    const QGeoPositionInfo &latestFix, bool rerouting, bool resuming) const
{
    return {m_selection,
            m_approach.approach(latestFix, rerouting, resuming, m_fromBeginning, m_routeConnections)};
}

void TrackFollowingState::replace(RouteProvider::TrackSelection selection, const QGeoPositionInfo &start)
{
    ++m_selectionRevision;
    m_selection = std::move(selection);
    m_approach.replaceStart(start);
}

void TrackFollowingState::clear()
{
    ++m_selectionRevision;
    m_selection = {};
    m_file.clear();
    m_approach.clear();
}
