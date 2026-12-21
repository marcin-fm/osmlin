#pragma once

#include "tracks/Tracks.h"

namespace OsmAnd { class GpxDocument; }

class TrackRecordingPublication
{
public:
    struct Result {
        Tracks::Track track;
        QString error;
    };

    // Materialize the dated recording file, preserving raw recorded-waypoint
    // links, and reload the published document before Tracks updates its model.
    static Result publish(const OsmAnd::GpxDocument &document, const QString &fileName,
                          const QString &directory, bool joinSegments,
                          const QList<QPair<QString, QString>> &rawLinks);
};
