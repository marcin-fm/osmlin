#pragma once

#include "offline-maps/MapRegionBrowser.h"

// Owns the official map-boundary index and its installed-map projection.
class RegionCoverage
{
public:
    struct DownloadedRegion {
        enum State { Installed, UpdateAvailable, BackedUp };
        State state;
        QList<QList<QPoint>> boundaries;
    };

    bool load(const QString &path, bool explicitPath, const QString &packagedPath,
              QList<MapRegionBrowser::Region> &browserRegions);
    bool isEmpty() const { return m_boundaries.isEmpty(); }
    QList<DownloadedRegion> project(const QStringList &active, const QStringList &backup,
                                    const QSet<QString> &updates) const;

private:
    QHash<QString, QList<QList<QPoint>>> m_boundaries;
};
