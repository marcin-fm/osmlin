#include <OsmAndCore/QtExtensions.h>

#include "RegionCoverage.h"

#include <OsmAndCore/WorldRegion.h>
#include <OsmAndCore/WorldRegions.h>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <utility>

namespace {
QString regionTitle(const OsmAnd::WorldRegion &region)
{
    const auto id = region.fullRegionName.toCaseFolded();
    if (id == QLatin1String("africa")) return QCoreApplication::translate("RegionCoverage", "Africa");
    if (id == QLatin1String("antarctica")) return QCoreApplication::translate("RegionCoverage", "Antarctica");
    if (id == QLatin1String("asia")) return QCoreApplication::translate("RegionCoverage", "Asia");
    if (id == QLatin1String("australia-oceania-all")) return QCoreApplication::translate("RegionCoverage", "Australia and Oceania");
    if (id == QLatin1String("centralamerica")) return QCoreApplication::translate("RegionCoverage", "Central America");
    if (id == QLatin1String("europe")) return QCoreApplication::translate("RegionCoverage", "Europe");
    if (id == QLatin1String("northamerica")) return QCoreApplication::translate("RegionCoverage", "North America");
    if (id == QLatin1String("russia")) return QCoreApplication::translate("RegionCoverage", "Russia");
    if (id == QLatin1String("southamerica")) return QCoreApplication::translate("RegionCoverage", "South America");

    const auto locale = QLocale().name();
    auto title = region.localizedNames.value(locale);
    if (title.isEmpty())
        title = region.localizedNames.value(locale.section(u'_', 0, 0));
    if (title.isEmpty())
        title = region.localizedNames.value(QStringLiteral("en"));
    if (title.isEmpty())
        title = region.nativeName;
    if (title.isEmpty())
        title = region.regionName;
    if (title.isEmpty())
        title = region.fullRegionName;
    return title;
}
}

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
        browserRegions.append({region->fullRegionName, region->parentRegionName,
                              regionTitle(*region), region->downloadName});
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
