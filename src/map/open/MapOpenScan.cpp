#include "MapOpenScan.h"

#include <OsmAndCore/Data/ObfFile.h>
#include <OsmAndCore/Data/ObfInfo.h>
#include <OsmAndCore/Data/ObfMapSectionInfo.h>
#include <OsmAndCore/Data/ObfPoiSectionInfo.h>
#include <OsmAndCore/Data/ObfReader.h>
#include <OsmAndCore/Data/ObfRoutingSectionInfo.h>

#include <QFileInfo>

#include <algorithm>
#include <utility>

namespace
{
template<typename Sections>
std::optional<OsmAnd::AreaI> sectionBounds(const Sections &sections)
{
    std::optional<OsmAnd::AreaI> bounds;
    for (const auto &section : sections) {
        const auto &area = section->area31;
        if (area.left() >= area.right() || area.top() >= area.bottom())
            continue;
        if (bounds)
            bounds->enlargeToInclude(area);
        else
            bounds = area;
    }
    return bounds;
}
}

MapOpenScan::Result MapOpenScan::scan(const QStringList &paths)
{
    Result result;
    result.collection = std::make_shared<OsmAnd::ObfsCollection>();
    bool firstHasBaseGeometry = false;

    for (const auto &path : paths) {
        const QFileInfo file(path);
        if (!file.isFile() || !file.isReadable() ||
            file.suffix().compare(QStringLiteral("obf"), Qt::CaseInsensitive) != 0) {
            result.unreadable.append(file.fileName());
            continue;
        }

        const auto obf = std::make_shared<OsmAnd::ObfFile>(file.absoluteFilePath());
        const auto info = OsmAnd::ObfReader(obf).obtainInfo();
        if (info && info->isLiveUpdate) {
            result.collection->addFile(file);
            result.openedMaps.append(QUrl::fromLocalFile(file.absoluteFilePath()));
            continue;
        }

        std::optional<OsmAnd::AreaI> area;
        int minZoom = 31;
        int detailZoom = -1;
        int maxZoom = -1;
        bool hasBaseGeometry = false;
        if (info) {
            for (const auto &section : info->mapSections) {
                if (section->levels.isEmpty() || (hasBaseGeometry && section->isContourLines))
                    continue;
                if (!hasBaseGeometry && !section->isContourLines) {
                    hasBaseGeometry = true;
                    minZoom = 31;
                    maxZoom = -1;
                }
                for (const auto &level : section->levels) {
                    minZoom = std::min(minZoom, int(level->minZoom));
                    if (level->maxZoom > maxZoom) {
                        area = level->area31;
                        detailZoom = level->minZoom;
                        maxZoom = level->maxZoom;
                    }
                }
            }
        }

        if (!area) {
            if (info && (!info->addressSections.isEmpty() || !info->poiSections.isEmpty())) {
                result.collection->addFile(file);
                result.names.append(file.completeBaseName());
                result.openedMaps.append(QUrl::fromLocalFile(file.absoluteFilePath()));
            } else {
                result.unreadable.append(file.fileName());
            }
            continue;
        }

        if (!result.fit || (!firstHasBaseGeometry && hasBaseGeometry)) {
            // Map levels can include coastline and other geometry far outside the region.
            auto bounds = sectionBounds(info->poiSections);
            if (!bounds)
                bounds = sectionBounds(info->routingSections);
            if (!bounds)
                bounds = area;
            result.fit = Fit{*bounds, minZoom, detailZoom, maxZoom};
            firstHasBaseGeometry = hasBaseGeometry;
        }

        result.collection->addFile(file);
        result.names.append(file.completeBaseName());
        result.openedMaps.append(QUrl::fromLocalFile(file.absoluteFilePath()));
    }

    return result;
}
