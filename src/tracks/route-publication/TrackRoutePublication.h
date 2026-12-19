#pragma once

#include "tracks/Tracks.h"

namespace OsmAnd { class GpxDocument; }

class TrackRoutePublication
{
public:
struct Result {
    Tracks::Track track;
    QString error;
};

// Publish an immutable route copy as a validated GPX file. Model insertion and
// user-visible error translation remain the responsibility of Tracks.
static Result publish(const OsmAnd::GpxDocument &route, const QString &name,
                      const QString &directory);
};
