#pragma once

#include "tracks/filter/TrackFilter.h"
#include "tracks/Tracks.h"

#include <functional>

class FilteredTrackCopy
{
public:
    enum class Error {
        None,
        NoMatchingPoints,
        CouldNotSave,
        TooFewPoints,
        InvalidDestination,
        DestinationExists
    };

    struct Result
    {
        Error error = Error::None;
        Tracks::Track track;
    };

    // Filters and stages a complete GPX copy, validates its library content, then
    // publishes it atomically without replacing a path created by another writer.
    static Result publish(const OsmAnd::GpxDocument &source, const TrackFilter::Options &options,
                          const QString &destination, const std::function<bool()> &destinationIsValid,
                          const std::function<void()> &beforePublish = {});
};
