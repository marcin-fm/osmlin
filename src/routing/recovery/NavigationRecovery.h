#pragma once

#include <QGeoPositionInfo>
#include <QVariantMap>
#include <memory>

namespace OsmAnd { class GpxDocument; }
class Tracks;

namespace NavigationRecovery {

enum class Problem { None, Invalid, TrackUnavailable, WaitingForLocation, TrackCannotOpen, OfflineMapsUnavailable };

struct Assessment {
    Problem problem = Problem::None;
    bool blocked = false;
    std::shared_ptr<const OsmAnd::GpxDocument> document;
};

Assessment assess(const QVariantMap &saved, Tracks *tracks, const QGeoPositionInfo &fix, bool hasMaps);

}
