#include <OsmAndCore/QtExtensions.h>

#include "RegionCoverage.h"

#include <OsmAndCore/WorldRegion.h>
#include <OsmAndCore/WorldRegions.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <utility>

RegionCoverage::RegionCoverage(const QString &directory, QString packagedPath)
{
    const auto configured = qEnvironmentVariable("OSMLIN_REGIONS_FILE");
    m_explicitPath = !configured.isEmpty();
    m_path = configured.isEmpty() ? QDir(directory).filePath(QStringLiteral("regions.ocbf")) : configured;
    m_packagedPath = packagedPath.isEmpty()
        ? QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../share/osmlin/regions.ocbf"))
        : std::move(packagedPath);
}

bool RegionCoverage::load(QList<MapRegionBrowser::Region> &browserRegions)
{
    QList<std::shared_ptr<const OsmAnd::WorldRegion>> regions;
    const auto loadFile = [&regions](const QString &file) {
        regions.clear();
        return QFileInfo(file).isFile()
            && OsmAnd::WorldRegions(file).loadWorldRegions(&regions) && !regions.isEmpty();
    };
    m_available = loadFile(m_path) || (!m_explicitPath && loadFile(m_packagedPath));
    if (!m_available)
        return false;

    browserRegions.clear();
    m_boundaries.clear();
    for (const auto &region : regions) {
        const auto title = region->localizedNames.value(QLocale().name(),
            region->localizedNames.value(QLocale().name().section(u'_', 0, 0), region->nativeName));
        browserRegions.append({region->fullRegionName, region->parentRegionName,
                              title.isEmpty() ? region->regionName : title, region->downloadName});
        QList<QList<QPoint>> boundaries;
        const auto appendBoundary = [&boundaries](const auto &polygon) {
            if (polygon.size() < 3)
                return;
            QList<QPoint> points;
            points.reserve(polygon.size());
            for (const auto &point : polygon)
                points.append(QPoint(point.x, point.y));
            boundaries.append(std::move(points));
        };
        appendBoundary(region->polygon);
        for (const auto &polygon : region->additionalPolygons)
            appendBoundary(polygon);
        browserRegions.last().boundaries = boundaries;
        if (region->regionMap && !region->downloadName.isEmpty())
            m_boundaries[region->downloadName.toCaseFolded()].append(boundaries);
    }
    return true;
}

QList<RegionCoverage::DownloadedRegion> RegionCoverage::project(
    const QStringList &active, const QStringList &backup, const QSet<QString> &updates) const
{
    QList<DownloadedRegion> regions;
    QSet<QString> seen;
    const auto append = [&](const QString &fileName, DownloadedRegion::State state) {
        if (MapCatalog::fileType(fileName) != MapCatalog::Type::Standard)
            return;
        const auto key = MapCatalog::liveRegion(fileName).toCaseFolded();
        const auto boundaries = m_boundaries.constFind(key);
        if (boundaries == m_boundaries.cend() || boundaries->isEmpty() || seen.contains(key))
            return;
        seen.insert(key);
        regions.append(DownloadedRegion{state, *boundaries});
    };
    for (const auto &name : active)
        append(name, updates.contains(name) ? DownloadedRegion::UpdateAvailable : DownloadedRegion::Installed);
    for (const auto &name : backup)
        append(name, DownloadedRegion::BackedUp);
    return regions;
}
