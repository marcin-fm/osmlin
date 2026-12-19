#pragma once

#include "tracks/Tracks.h"
#include "tracks/appearance/TrackPaletteFiles.h"
#include "TrackSlopeDisplay.h"

namespace TrackRenderAppearance {
// Decorate the selected display geometry without changing its order or source state.
QList<Tracks::Segment> apply(const QList<Tracks::Segment> &displaySegments,
                             const QVariantMap &appearance,
                             const TrackPaletteFiles::Palette &palette,
                             const TrackSlopeDisplay::TrackSlopes *slopes);
}
