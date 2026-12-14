#pragma once

#include <QFile>
#include <QtTest>
#include <QVector>

#include <gdal_priv.h>
#include <ogr_spatialref.h>

#include <memory>

namespace MapViewTestSupport {

inline void writeTerrainGeoTiff(const QString &path, int size, double transform[6],
                                float (*heightAt)(int, int) = nullptr)
{
    const auto driver = GetGDALDriverManager()->GetDriverByName("GTiff");
    QVERIFY(driver);
    std::unique_ptr<GDALDataset, decltype(&GDALClose)> dataset(
        driver->Create(QFile::encodeName(path).constData(), size, size, 1, GDT_Float32, nullptr), GDALClose);
    QVERIFY(dataset);
    OGRSpatialReference mercator;
    QCOMPARE(mercator.importFromEPSG(3857), OGRERR_NONE);
    char *projection = nullptr;
    const auto projectionResult = mercator.exportToWkt(&projection);
    std::unique_ptr<char, decltype(&CPLFree)> wkt(projection, CPLFree);
    QCOMPARE(projectionResult, OGRERR_NONE);
    QCOMPARE(dataset->SetProjection(wkt.get()), CE_None);
    QCOMPARE(dataset->SetGeoTransform(transform), CE_None);
    if (heightAt) {
        QVector<float> values(size * size);
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                values[y * size + x] = heightAt(x, y);
        auto *band = dataset->GetRasterBand(1);
        QVERIFY(band);
        QCOMPARE(band->RasterIO(GF_Write, 0, 0, size, size, values.data(), size,
                                size, GDT_Float32, 0, 0, nullptr), CE_None);
    }
}

} // namespace MapViewTestSupport
