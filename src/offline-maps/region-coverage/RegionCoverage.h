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

    RegionCoverage() = default;
    RegionCoverage(const QString &directory, QString packagedPath = {});
    bool load(QList<MapRegionBrowser::Region> &browserRegions);
    bool available() const { return m_available; }
    const QString &path() const { return m_path; }
    bool isEmpty() const { return m_boundaries.isEmpty(); }
    QList<DownloadedRegion> project(const QStringList &active, const QStringList &backup,
                                    const QSet<QString> &updates) const;

private:
    QString m_path;
    QString m_packagedPath;
    bool m_explicitPath = false;
    bool m_available = false;
    QHash<QString, QList<QList<QPoint>>> m_boundaries;
};
