#pragma once

#include <QFile>

#include <gdal_priv.h>
#include <ogr_spatialref.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace ElevationGeoTiff {
inline bool isElevationGeoTiff(const QString &path)
{
    const char *drivers[] = {"GTiff", nullptr};
    using Dataset = std::unique_ptr<GDALDataset, decltype(&GDALClose)>;
    const Dataset data(static_cast<GDALDataset *>(GDALOpenEx(
        QFile::encodeName(path).constData(), GDAL_OF_RASTER, drivers, nullptr, nullptr)), GDALClose);
    if (!data || data->GetRasterCount() != 1 || data->GetRasterBand(1)->GetColorTable())
        return false;

    OGRSpatialReference source, mercator;
    const char *projection = data->GetProjectionRef();
    if (!projection || source.SetFromUserInput(projection) != OGRERR_NONE
        || mercator.importFromEPSG(3857) != OGRERR_NONE || !source.IsSame(&mercator))
        return false;

    double transform[6];
    return data->GetGeoTransform(transform) == CE_None
        && std::all_of(std::begin(transform), std::end(transform), [](double n) { return std::isfinite(n); })
        && transform[1] > 0 && transform[5] < 0 && transform[2] == 0 && transform[4] == 0;
}
}
