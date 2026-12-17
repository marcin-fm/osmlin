#include <OsmAndCore/QtExtensions.h>

#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"
#include "fixtures/MapDownloadFixtures.h"
#include "offline-maps/MapCatalog.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

namespace {
using namespace MapDownloadFixtures;
using OfflineMapsTestFixtures::archiveName;
using OfflineMapsTestFixtures::catalog;
using OfflineMapsTestFixtures::fileName;
using OfflineMapsTestFixtures::mapBytes;
using OfflineMapsTestFixtures::mapTimestamp;
}

void MapDownloadsTest::parsesNestedCatalogEntries()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, nestedCatalog()));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/recoverableCatalogId"), QStringLiteral("Historic_2.road.obf.zip"));
    downloads.setSettings(settings);
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().isEmpty());
    QCOMPARE(downloads.rowCount(), 2);
    downloads.download(QStringLiteral("Historic_2.road.obf.zip"));
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.retryRecoverableDownload());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(writeFile(path, archiveBytes("index.xml", "<osmand_regions><group>", true)));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QCOMPARE(downloads.rowCount(), 2);
}

void MapDownloadsTest::showsCatalogItemDetails()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, catalog()));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().isEmpty());
    QVERIFY(downloads.itemDetails(QStringLiteral("../unknown")).isEmpty());
    const auto details = downloads.itemDetails(archiveName);
    QCOMPARE(details.value(QStringLiteral("fileName")).toString(), fileName);
    QCOMPARE(details.value(QStringLiteral("description")).toString(), QStringLiteral("Map & guide"));
    QCOMPARE(details.value(QStringLiteral("timestamp")).toDateTime().toMSecsSinceEpoch(), mapTimestamp);
    QVERIFY(!details.value(QStringLiteral("downloadSize")).toString().isEmpty());
    QVERIFY(!details.value(QStringLiteral("installed")).toBool());
}

void MapDownloadsTest::parsesAndFiltersSpecializedMaps()
{
    const auto gzip = MapDownloadFixtures::specializedCatalog();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(QStringLiteral("Monaco_europe_2.srtm.obf.zip"));
    QVERIFY(writeFile(catalogPath, gzip));
    QVERIFY(writeFile(zipPath, archiveBytes("Monaco_europe_2.srtm.obf", mapBytes, false)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalogPath), QUrl::fromLocalFile(zipPath));
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.selectWikipedia();
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("fileName")).toString(),
             QStringLiteral("Monaco_europe.wiki.obf"));
    downloads.setCatalogType(int(MapCatalog::Type::Roads));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.setCatalogType(-1);
    QCOMPARE(downloads.catalogType(), int(MapCatalog::Type::Roads));
    downloads.setCatalogType(int(MapCatalog::Type::Depth));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("fileName")).toString(),
             QStringLiteral("Great_Lakes_contours.depth.obf"));
    downloads.setCatalogType(int(MapCatalog::Type::DepthContour));
    QCOMPARE(downloads.rowCount(), 1);
    {
        QTemporaryDir depthDirectory;
        QVERIFY(depthDirectory.isValid());
        const auto depthIndex = depthDirectory.filePath(QStringLiteral("index.gz"));
        const auto depthArchive = depthDirectory.filePath(QStringLiteral("Sea_2.obf.zip"));
        QVERIFY(writeFile(depthIndex, gzip));
        QVERIFY(writeFile(depthArchive, archiveBytes("Sea_2.obf", mapBytes, false)));
        QSettings settings(depthDirectory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        MapDownloads depthDownloads(depthDirectory.path(), QUrl::fromLocalFile(depthIndex), QUrl::fromLocalFile(depthArchive));
        depthDownloads.setSettings(settings);
        depthDownloads.setRegions({});
        depthDownloads.refresh();
        QTRY_VERIFY(depthDownloads.activity().isEmpty());
        depthDownloads.setCatalogType(int(MapCatalog::Type::DepthContour));
        depthDownloads.download(QStringLiteral("Sea_2.obf.zip"));
        QTRY_VERIFY(depthDownloads.activity().isEmpty());
        QVERIFY2(depthDownloads.error().isEmpty(), qPrintable(depthDownloads.error()));
        QFile installed(depthDirectory.filePath(QStringLiteral("Sea.obf")));
        QVERIFY(installed.open(QIODevice::ReadOnly));
        QCOMPARE(installed.readAll(), mapBytes);
        installed.close();
        QVERIFY(writeFile(depthArchive, QByteArrayLiteral("invalid archive")));
        depthDownloads.download(QStringLiteral("Sea_2.obf.zip"));
        QTRY_VERIFY(depthDownloads.activity().isEmpty());
        QVERIFY(!depthDownloads.error().isEmpty());
        QVERIFY(installed.open(QIODevice::ReadOnly));
        QCOMPARE(installed.readAll(), mapBytes);
        installed.close();
        MapDownloads reopened(depthDirectory.path(), {}, {});
        reopened.setSettings(settings);
        reopened.setView(MapDownloads::LocalMaps);
        QCOMPARE(reopened.rowCount(), 1);
        QCOMPARE(reopened.data(reopened.index(0), reopened.roleNames().key("typeLabel")).toString(),
                 MapCatalog::typeLabel(MapCatalog::Type::DepthContour));
        reopened.changeLocalMap(QStringLiteral("Sea.obf"), false, MapDownloads::Backup);
        QVERIFY2(reopened.error().isEmpty(), qPrintable(reopened.error()));
        QVERIFY(QFileInfo::exists(depthDirectory.filePath(QStringLiteral("backup/Sea.obf"))));
        reopened.changeLocalMap(QStringLiteral("Sea.obf"), true, MapDownloads::Restore);
        QVERIFY2(reopened.error().isEmpty(), qPrintable(reopened.error()));
        QVERIFY(installed.open(QIODevice::ReadOnly));
        QCOMPARE(installed.readAll(), mapBytes);
        installed.close();
    }
    downloads.setCatalogType(int(MapCatalog::Type::Contours));
    QCOMPARE(downloads.rowCount(), 2);
    downloads.setFilter(QStringLiteral("meters"));
    QCOMPARE(downloads.rowCount(), 1);
    const auto archive = downloads.data(downloads.index(0), downloads.roleNames().key("archiveName")).toString();
    downloads.download(archive);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    const auto expected = QUrl::fromLocalFile(directory.filePath(QStringLiteral("Monaco_europe.srtm.obf")));
    QCOMPARE(downloads.installedMaps(), QList<QUrl>{expected});
    downloads.setCatalogType(int(MapCatalog::Type::Standard));
    downloads.setView(MapDownloads::LocalMaps);
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("localUrl")).toUrl(), expected);
}
