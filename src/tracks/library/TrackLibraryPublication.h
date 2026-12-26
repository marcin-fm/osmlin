#pragma once

#include "tracks/Tracks.h"
#include <functional>

// File publication policy; Tracks remains responsible for model changes and signals.
class TrackLibraryPublication
{
public:
    struct ImportResult {
        Tracks::Track track;
        QString error;
        bool timeAttempted = false;
        bool timeSaved = false;
    };

    static ImportResult importFile(const Tracks &tracks, const QUrl &file,
                                   const QString &destination, qint64 sourceTime);
    static QString exportFile(const Tracks &tracks, const QString &fileName,
                              const QUrl &destination, bool basicAppearanceInMetadata);
    static bool publishNewExport(const QString &target, const std::function<bool(const QString &)> &write);
};
