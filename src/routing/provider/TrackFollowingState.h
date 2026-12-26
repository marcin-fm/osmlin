#pragma once

#include "TrackApproachState.h"

#include <QString>

// Owns the selected GPX route, its follow policy and approach checkpoint.
// RoutePlanner remains responsible for when a request starts and is published.
class TrackFollowingState
{
public:
    struct CalculationRequest {
        RouteProvider::TrackSelection selection;
        RouteProvider::TrackApproach approach;
    };

    const RouteProvider::TrackSelection &selection() const { return m_selection; }
    const QString &file() const { return m_file; }
    quint64 selectionRevision() const { return m_selectionRevision; }
    void setFile(QString file) { m_file = std::move(file); }

    bool active() const { return bool(m_selection.document); }
    bool usesRoutePoints() const { return m_selection.usesRoutePoints(); }
    bool hasSavedRoute() const { return m_selection.hasSavedRoute(); }
    bool fromBeginning() const { return m_fromBeginning; }
    bool routeConnections() const { return m_routeConnections; }
    bool connectRoutePointsStraight() const { return m_selection.connectRoutePointsStraight; }
    bool reverse() const { return m_selection.reverse; }
    bool recalculateReverse() const { return m_recalculateReverse; }

    void setFromBeginning(bool enabled) { m_fromBeginning = enabled; }
    void setRouteConnections(bool enabled) { m_routeConnections = enabled; }
    void setConnectRoutePointsStraight(bool enabled) { m_selection.connectRoutePointsStraight = enabled; }
    void toggleReverse() { m_selection.reverse = !m_selection.reverse; }
    void loadRecalculateReversePolicy(bool enabled) { m_recalculateReverse = enabled; }
    void setRecalculateReverse(bool enabled)
    {
        m_recalculateReverse = enabled;
        m_selection.recalculateReverseRoute = enabled;
    }

    void loadPolicy(bool fromBeginning, bool routeConnections, bool recalculateReverse);
    CalculationRequest calculationRequest(const QGeoPositionInfo &latestFix, bool rerouting,
                                          bool resuming) const;
    TrackApproachState &approachState() { return m_approach; }
    const TrackApproachState &approachState() const { return m_approach; }
    void replace(RouteProvider::TrackSelection selection, const QGeoPositionInfo &start);
    void setSelection(RouteProvider::TrackSelection selection) { ++m_selectionRevision; m_selection = std::move(selection); }
    void clear();

private:
    RouteProvider::TrackSelection m_selection;
    QString m_file;
    quint64 m_selectionRevision = 0;
    TrackApproachState m_approach;
    bool m_fromBeginning = false;
    bool m_routeConnections = true;
    bool m_recalculateReverse = true;
};
