#include "TrackApproachState.h"

#include <cmath>

void TrackApproachState::restartFrom(const QGeoPositionInfo &start)
{
    m_start = start;
    m_remaining = -1;
}

void TrackApproachState::clear()
{
    m_start = {};
    m_remaining = -1;
}

void TrackApproachState::restoreRemaining(const QVariant &value)
{
    bool ok = false;
    const auto remaining = value.toDouble(&ok);
    m_remaining = ok && std::isfinite(remaining) && remaining >= 0 ? remaining : -1;
}

std::optional<double> TrackApproachState::savedRemaining() const
{
    if (m_remaining >= 0 && std::isfinite(m_remaining))
        return m_remaining;
    return std::nullopt;
}

RouteProvider::TrackApproach TrackApproachState::approach(
    const QGeoPositionInfo &latestFix, bool rerouting, bool resuming,
    bool fromBeginning, bool routeConnections) const
{
    return {rerouting ? latestFix : m_start, (rerouting || resuming) ? m_remaining : -1,
            fromBeginning, routeConnections};
}
