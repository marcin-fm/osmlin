#include <OsmAndCore/GpxDocument.h>

#include "routing/RoutePlanner.h"
#include "DirectionsPdfExport.h"
#include "tracks/Tracks.h"
#include "tracks/analysis/TrackAnalysisService.h"

QVariantMap RoutePlanner::elevationChart() const
{
    if (m_state != Ready || !m_result.m_route.error.isEmpty() || publicTransport())
        return {};
    return TrackAnalysisService::routeChart(m_result.m_route.gpx.get());
}

bool RoutePlanner::canSaveTrack() const
{
    return m_state == Ready && bool(m_result.m_route.gpx);
}

bool RoutePlanner::saveTrack(Tracks *tracks, const QString &name, bool shown)
{
    return tracks && canSaveTrack() && tracks->saveRoute(*m_result.m_route.gpx, name, shown);
}

bool RoutePlanner::exportDirections(const QUrl &file) const
{
    const auto directions = steps();
    return DirectionsPdfExport::save(file, directions, [this] { return publicTransport(); },
                                   [this] { return summary(); });
}
