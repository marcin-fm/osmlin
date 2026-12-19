#pragma once

#include <OsmAndCore/GpxDocument.h>
#include "tracks/Tracks.h"

class TrackAnalysis;

namespace TrackRenderGeometry {
quint32 gpxColor(const OsmAnd::GpxExtensions &extensions, quint32 fallback);
void appendSegments(QList<Tracks::Segment> &segments, TrackAnalysis &analysis,
                    const QList<OsmAnd::Ref<OsmAnd::GpxDocument::WptPt>> &points,
                    quint32 color, const QString &width);
}
