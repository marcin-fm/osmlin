#pragma once

#include <OsmAndCore/ObfsCollection.h>
#include <OsmAndCore/PointsAndAreas.h>

#include <QList>
#include <QStringList>
#include <QUrl>

#include <memory>
#include <optional>

namespace MapOpenScan
{
    struct Fit
    {
        OsmAnd::AreaI area;
        int minZoom = -1;
        int detailZoom = -1;
        int maxZoom = -1;
    };

    struct Result
    {
        std::shared_ptr<OsmAnd::ObfsCollection> collection;
        QStringList names;
        QList<QUrl> openedMaps;
        QStringList unreadable;
        std::optional<Fit> fit;
    };

    Result scan(const QStringList &paths);
}
