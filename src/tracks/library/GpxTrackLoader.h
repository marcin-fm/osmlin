#pragma once

#include "tracks/Tracks.h"

namespace OsmAnd { class GpxDocument; }

// Converts one GPX file to the library model without changing collection state.
class GpxTrackLoader
{
public:
    static Tracks::Track load(const QString &file, QVariantMap *chart = nullptr,
                              const QVariantMap *split = nullptr, QVariantMap *intervals = nullptr,
                              bool joinSegments = false);
    static qint64 creationTime(const OsmAnd::GpxDocument &document);
};
