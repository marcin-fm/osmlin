#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <gdal_priv.h>
#include <ogr_spatialref.h>

#include <memory>

namespace
{

bool createElevationGeoTiff(const QString &path, int epsg, QString &error)
{
    auto *driver = GetGDALDriverManager()->GetDriverByName("GTiff");
    if (!driver) {
        error = QStringLiteral("GTiff driver unavailable");
        return false;
    }

    std::unique_ptr<GDALDataset, decltype(&GDALClose)> dataset(
        driver->Create(QFile::encodeName(path).constData(), 4, 4, 1, GDT_Int16, nullptr), &GDALClose);
    if (!dataset) {
        error = QStringLiteral("could not create GeoTIFF");
        return false;
    }

    OGRSpatialReference projection;
    if (projection.importFromEPSG(epsg) != OGRERR_NONE) {
        error = QStringLiteral("could not import EPSG:%1").arg(epsg);
        return false;
    }
    char *rawWkt = nullptr;
    if (projection.exportToWkt(&rawWkt) != OGRERR_NONE) {
        CPLFree(rawWkt);
        error = QStringLiteral("could not export EPSG:%1").arg(epsg);
        return false;
    }
    const std::unique_ptr<char, decltype(&CPLFree)> wkt(rawWkt, &CPLFree);
    if (dataset->SetProjection(wkt.get()) != CE_None) {
        error = QStringLiteral("could not set EPSG:%1 projection").arg(epsg);
        return false;
    }

    double transform[] = {0, 100, 0, 1000, 0, -100};
    if (dataset->SetGeoTransform(transform) != CE_None) {
        error = QStringLiteral("could not set GeoTIFF geotransform");
        return false;
    }
    dataset.reset();
    return true;
}

}

void MapDownloadsTest::initTestCase()
{
    const auto directory = QFile::encodeName(QCoreApplication::applicationDirPath() + QStringLiteral("/resources/proj"));
    const char *searchPaths[] = {directory.constData(), nullptr};
    OSRSetPROJSearchPaths(searchPaths);
}

static void prepareElevationCatalog(const QTemporaryDir &directory, const QString &indexPath,
                                    const QString &archivePath, QByteArray &bytes)
{
    using namespace MapDownloadFixtures;
    GDALAllRegister();
    const auto source = directory.filePath(QStringLiteral("source.bin"));
    QString fixtureError;
    QVERIFY2(createElevationGeoTiff(source, 3857, fixtureError), qPrintable(fixtureError));
    QFile input(source);
    QVERIFY(input.open(QIODevice::ReadOnly));
    bytes = input.readAll();
    input.close();
    QVERIFY(QDir(directory.path()).mkdir(QStringLiteral("server")));
    const auto xml = QByteArray("<osmand_regions><height type=\"geotiff\" name=\"North_Test.tif\" contentSize=\"")
        + QByteArray::number(bytes.size()) + "\" timestamp=\"1800000000000\" description=\"Elevation\"/></osmand_regions>";
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml", xml, true)));
    QVERIFY(writeFile(archivePath, bytes));
}

void MapDownloadsTest::managesElevationCatalog()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(QStringLiteral("server/North_Test.tif"));
    QByteArray bytes;
    prepareElevationCatalog(directory, indexPath, archivePath, bytes);
    if (QTest::currentTestFailed())
        return;
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    downloads.setSettings(settings);
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.setCatalogType(int(MapCatalog::Type::GeoTiff));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.download(QStringLiteral("North_Test.tif"));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    const auto installed = directory.filePath(QStringLiteral("North Test.tif"));
    QCOMPARE(downloads.installedElevationFiles(), QList<QUrl>{QUrl::fromLocalFile(installed)});
    QVERIFY(writeFile(archivePath, QByteArray(bytes.size(), 'x')));
    downloads.download(QStringLiteral("North_Test.tif"));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QFile existing(installed);
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), bytes);
    existing.close();
    MapDownloads afterFailure(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    afterFailure.setSettings(settings);
    afterFailure.setRegions({});
    afterFailure.refresh();
    QTRY_VERIFY(afterFailure.activity().isEmpty());
    QVERIFY2(afterFailure.error().isEmpty(), qPrintable(afterFailure.error()));
    QCOMPARE(afterFailure.installedElevationFiles(), QList<QUrl>{QUrl::fromLocalFile(installed)});
    QCOMPARE(afterFailure.updateCount(), 0);
    QVERIFY(writeFile(archivePath, bytes));
    afterFailure.download(QStringLiteral("North_Test.tif"));
    QTRY_VERIFY(afterFailure.activity().isEmpty());
    QVERIFY2(afterFailure.error().isEmpty(), qPrintable(afterFailure.error()));
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), bytes);
    existing.close();
    QString fixtureError;
    QVERIFY2(createElevationGeoTiff(archivePath, 4326, fixtureError), qPrintable(fixtureError));
    QVERIFY(!MapCatalog::validElevationFile(archivePath));
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), bytes);
    existing.close();
    downloads.changeLocalMap(QStringLiteral("North Test.tif"), false, MapDownloads::Backup);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(downloads.installedElevationFiles().isEmpty());
    downloads.changeLocalMap(QStringLiteral("North Test.tif"), true, MapDownloads::Restore);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    MapDownloads reopened(directory.path(), {}, {});
    reopened.setSettings(settings);
    QCOMPARE(reopened.installedElevationFiles(), QList<QUrl>{QUrl::fromLocalFile(installed)});
}
