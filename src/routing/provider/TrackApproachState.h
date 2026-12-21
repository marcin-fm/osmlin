#pragma once

#include "routing/RouteProvider.h"

#include <QVariant>
#include <optional>

// The measured checkpoint belongs to a track approach, not to an estimated fix.
class TrackApproachState
{
public:
    QGeoPositionInfo start() const { return m_start; }
    double remaining() const { return m_remaining; }

    void replaceStart(const QGeoPositionInfo &start) { m_start = start; }
    void restartFrom(const QGeoPositionInfo &start);
    void checkpoint(double remaining) { m_remaining = remaining; }
    void clear();

    void restoreRemaining(const QVariant &value);
    std::optional<double> savedRemaining() const;
    RouteProvider::TrackApproach approach(const QGeoPositionInfo &latestFix, bool rerouting,
                                          bool resuming, bool fromBeginning, bool routeConnections) const;

private:
    QGeoPositionInfo m_start;
    double m_remaining = -1;
};
