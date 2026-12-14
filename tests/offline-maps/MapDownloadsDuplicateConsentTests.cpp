#include <OsmAndCore/Utilities.h>

#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using MapDownloadFixtures::archiveBytes;
using MapDownloadFixtures::writeFile;
using OfflineMapsTestFixtures::mapBytes;

void MapDownloadsTest::duplicateMapKeepBoth_data()
{
    QTest::addColumn<bool>("downloadRoad");
    QTest::newRow("standard-over-roads") << false;
    QTest::newRow("roads-over-standard") << true;
}

void MapDownloadsTest::duplicateMapKeepBoth()
{
    QFETCH(bool, downloadRoad);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto targetArchive = downloadRoad ? QStringLiteral("Monaco_europe_2.road.obf.zip")
                                            : QStringLiteral("Monaco_europe_2.obf.zip");
    const auto targetFile = downloadRoad ? QStringLiteral("Monaco_europe.road.obf")
                                         : QStringLiteral("Monaco_europe.obf");
    const auto oldFile = downloadRoad ? QStringLiteral("Monaco_europe.obf")
                                      : QStringLiteral("Monaco_europe.road.obf");
    const auto zip = archiveBytes(downloadRoad ? "Monaco_europe_2.road.obf" : "Monaco_europe_2.obf", mapBytes, false);
    const auto index = archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/>"
        "<region type=\"road_map\" name=\"Monaco_europe_2.road.obf.zip\"/></osmand_regions>", true);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(targetArchive);
    QVERIFY(writeFile(indexPath, index));
    QVERIFY(writeFile(archivePath, zip));
    QVERIFY(writeFile(directory.filePath(oldFile), "original"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    downloads.setSettings(settings);
    QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    const auto queueBefore = settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList();
    downloads.download(targetArchive);
    QCOMPARE(warning.size(), 1);
    downloads.download(targetArchive);
    QCOMPARE(warning.size(), 1);
    downloads.confirmDuplicateMap(false);
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), queueBefore);
    QVERIFY(!QFile::exists(directory.filePath(targetFile)));
    {
        QFile old(directory.filePath(oldFile));
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("original"));
    }
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{targetArchive});
    QVERIFY(downloads.retryRecoverableDownload());
    QCOMPARE(warning.size(), 2);
    downloads.confirmDuplicateMap(true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(QFile::exists(directory.filePath(targetFile)));
    QFile old(directory.filePath(oldFile));
    QVERIFY(old.open(QIODevice::ReadOnly));
    QCOMPARE(old.readAll(), QByteArray("original"));
    old.close();
    QVERIFY(QFile::remove(directory.filePath(targetFile)));
    QVERIFY(QFile::remove(directory.filePath(oldFile)));
    downloads.download(targetArchive);
    QCOMPARE(warning.size(), 2);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(QFile::exists(directory.filePath(targetFile)));
}

void MapDownloadsTest::duplicateConsentClearedOnDecline_data()
{
    QTest::addColumn<bool>("downloadRoad");
    QTest::addColumn<bool>("metered");
    QTest::newRow("standard-metered") << false << true;
    QTest::newRow("roads-metered") << true << true;
    QTest::newRow("standard-low-space") << false << false;
    QTest::newRow("roads-low-space") << true << false;
}

void MapDownloadsTest::duplicateConsentClearedOnDecline()
{
    QFETCH(bool, downloadRoad);
    QFETCH(bool, metered);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto target = downloadRoad ? QStringLiteral("Monaco_europe_2.road.obf.zip")
                                     : QStringLiteral("Monaco_europe_2.obf.zip");
    const auto targetFile = downloadRoad ? QStringLiteral("Monaco_europe.road.obf")
                                         : QStringLiteral("Monaco_europe.obf");
    const auto oldFile = downloadRoad ? QStringLiteral("Monaco_europe.obf")
                                      : QStringLiteral("Monaco_europe.road.obf");
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(QStringLiteral("map.zip"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" contentSize=\"100\" containerSize=\"100\"/>"
        "<region type=\"road_map\" name=\"Monaco_europe_2.road.obf.zip\" contentSize=\"100\" containerSize=\"100\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archivePath, archiveBytes(downloadRoad ? "Monaco_europe_2.road.obf" : "Monaco_europe_2.obf",
                                                mapBytes, false)));
    QVERIFY(writeFile(directory.filePath(oldFile), "original"));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    downloads.setMeteredConnectionProvider([metered] { return metered; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(1024 * 1024); });
    QSignalSpy duplicate(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    QSignalSpy warning(&downloads, metered ? &MapDownloads::meteredDownloadConfirmationRequested
                                           : &MapDownloads::lowSpaceDownloadConfirmationRequested);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.download(target);
    QCOMPARE(duplicate.size(), 1);
    downloads.confirmDuplicateMap(true);
    QCOMPARE(warning.size(), 1);
    if (metered)
        downloads.confirmMeteredDownload(false);
    else
        downloads.confirmLowSpaceDownload(false);
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(!QFile::exists(directory.filePath(targetFile)));
    QFile old(directory.filePath(oldFile));
    QVERIFY(old.open(QIODevice::ReadOnly));
    QCOMPARE(old.readAll(), QByteArray("original"));
    downloads.download(target);
    QCOMPARE(duplicate.size(), 2);
    downloads.confirmDuplicateMap(false);
    QCOMPARE(warning.size(), 1);
    QVERIFY(!QFile::exists(directory.filePath(targetFile)));
}

void MapDownloadsTest::duplicateMapFailureSurvivesRestart_data()
{
    QTest::addColumn<bool>("downloadRoad");
    QTest::newRow("standard-over-roads") << false;
    QTest::newRow("roads-over-standard") << true;
}

void MapDownloadsTest::duplicateMapFailureSurvivesRestart()
{
    QFETCH(bool, downloadRoad);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(QStringLiteral("broken.zip"));
    const auto oldPath = directory.filePath(downloadRoad ? QStringLiteral("Monaco_europe.obf")
                                                        : QStringLiteral("Monaco_europe.road.obf"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto target = downloadRoad ? QStringLiteral("Monaco_europe_2.road.obf.zip")
                                     : QStringLiteral("Monaco_europe_2.obf.zip");
    const auto targetFile = downloadRoad ? QStringLiteral("Monaco_europe.road.obf")
                                         : QStringLiteral("Monaco_europe.obf");
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/>"
        "<region type=\"road_map\" name=\"Monaco_europe_2.road.obf.zip\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archivePath, "invalid archive"));
    QVERIFY(writeFile(oldPath, "original"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
        downloads.setSettings(settings);
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
        downloads.download(target);
        QCOMPARE(warning.size(), 1);
        downloads.confirmDuplicateMap(true);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(!QFile::exists(directory.filePath(targetFile)));
        QFile old(oldPath);
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("original"));
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        QFile old(oldPath);
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("original"));
        QVERIFY(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList().contains(target));
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
        QVERIFY(downloads.retryRecoverableDownload());
        QCOMPARE(warning.size(), 1);
        downloads.confirmDuplicateMap(false);
    }
}
