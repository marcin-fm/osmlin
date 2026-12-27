#include "TrackFollowingState.h"

#include <QSettings>

namespace {
const auto fromBeginningKey = QStringLiteral("routing/gpxPassWholeRoute");
const auto routeConnectionsKey = QStringLiteral("routing/gpxCalculateRouteParts");
const auto recalculateReverseKey = QStringLiteral("routing/gpxRecalculateReverse");
}

void TrackFollowingState::setFromBeginning(bool enabled, QSettings *settings)
{
    m_fromBeginning = enabled;
    if (settings)
        settings->setValue(fromBeginningKey, enabled);
}

void TrackFollowingState::setRouteConnections(bool enabled, QSettings *settings)
{
    m_routeConnections = enabled;
    if (settings)
        settings->setValue(routeConnectionsKey, enabled);
}

void TrackFollowingState::setRecalculateReverse(bool enabled, QSettings *settings)
{
    m_recalculateReverse = enabled;
    m_selection.recalculateReverseRoute = enabled;
    if (settings)
        settings->setValue(recalculateReverseKey, enabled);
}

void TrackFollowingState::loadPolicy(QSettings &settings)
{
    const bool fromBeginning = settings.value(fromBeginningKey, false).toBool();
    const bool routeConnections = settings.value(routeConnectionsKey, true).toBool();
    const bool recalculateReverse = settings.value(recalculateReverseKey, true).toBool();
    loadPolicy(fromBeginning, routeConnections, recalculateReverse);
}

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
