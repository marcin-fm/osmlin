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
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setSettings(settings);
    QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    const auto queueBefore = settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList();
    downloads.download(targetArchive);
    QCOMPARE(warning.size(), 1);
    downloads.download(targetArchive);
    QCOMPARE(warning.size(), 1);
    downloads.confirmDuplicateMap(presentations.duplicate, false);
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
    downloads.confirmDuplicateMap(presentations.duplicate, true);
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

void MapDownloadsTest::retryReportsPendingMeteredConfirmation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(QStringLiteral("map.zip"));
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archivePath, zip));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("Monaco_europe_2.obf.zip");
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{id});
    settings.sync();

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return true; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
    QSignalSpy warning(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());

    QVERIFY(downloads.retryRecoverableDownload());
    QCOMPARE(warning.size(), 1);
    QCOMPARE(downloads.recoverableDownload(), id);
    QVERIFY(downloads.activity().isEmpty());
    downloads.confirmMeteredDownload(presentations.metered, true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(downloads.recoverableDownload().isEmpty());
}

void MapDownloadsTest::retryReportsSynchronousMeteredConfirmation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(QStringLiteral("map.zip"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" contentSize=\"100\" containerSize=\"100\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archivePath, archiveBytes("Monaco_europe_2.obf", mapBytes, false)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("Monaco_europe_2.obf.zip");
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{id});
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return true; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(0); });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy warning(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    connect(&downloads, &MapDownloads::meteredDownloadConfirmationRequested, &downloads, [&downloads](quint64 presentation) {
        downloads.confirmMeteredDownload(presentation, true);
    }, Qt::DirectConnection);
    QVERIFY(downloads.retryRecoverableDownload());
    QCOMPARE(warning.size(), 1);
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QCOMPARE(downloads.recoverableDownload(), id);
}

void MapDownloadsTest::retryRejectsUnrelatedPendingMeteredConfirmation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/>"
        "<region type=\"map\" name=\"France_2.obf.zip\"/></osmand_regions>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("Monaco_europe_2.obf.zip");
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{id});
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return true; });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy warning(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    downloads.download(QStringLiteral("France_2.obf.zip"));
    QCOMPARE(warning.size(), 1);
    QVERIFY(!downloads.retryRecoverableDownload());
    QCOMPARE(warning.size(), 1);
    QCOMPARE(downloads.recoverableDownload(), id);
    downloads.confirmMeteredDownload(presentations.metered, false);
}

void MapDownloadsTest::retryRejectsExistingSameIdConfirmation_data()
{
    QTest::addColumn<int>("confirmation");
    QTest::newRow("duplicate") << 0;
    QTest::newRow("metered") << 1;
    QTest::newRow("low-space") << 2;
}

void MapDownloadsTest::retryRejectsExistingSameIdConfirmation()
{
    QFETCH(int, confirmation);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" contentSize=\"100\" containerSize=\"100\"/></osmand_regions>", true)));
    if (confirmation == 0)
        QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.road.obf")), "original"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("Monaco_europe_2.obf.zip");
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{id});
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([confirmation] { return confirmation == 1; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(1024 * 1024); });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy duplicate(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    QSignalSpy metered(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    QSignalSpy space(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    downloads.download(id);
    QCOMPARE(duplicate.size(), confirmation == 0 ? 1 : 0);
    QCOMPARE(metered.size(), confirmation == 1 ? 1 : 0);
    QCOMPARE(space.size(), confirmation == 2 ? 1 : 0);
    QVERIFY(!downloads.retryRecoverableDownload());
    QCOMPARE(duplicate.size(), confirmation == 0 ? 1 : 0);
    QCOMPARE(metered.size(), confirmation == 1 ? 1 : 0);
    QCOMPARE(space.size(), confirmation == 2 ? 1 : 0);
    QCOMPARE(downloads.recoverableDownload(), id);
    if (confirmation == 0)
        downloads.confirmDuplicateMap(presentations.duplicate, false);
    else if (confirmation == 1)
        downloads.confirmMeteredDownload(presentations.metered, false);
    else
        downloads.confirmLowSpaceDownload(presentations.lowSpace, false);
}

void MapDownloadsTest::retryReportsSynchronousDuplicateConfirmation_data()
{
    QTest::addColumn<bool>("accept");
    QTest::newRow("accept-then-metered") << true;
    QTest::newRow("decline") << false;
}

void MapDownloadsTest::retryReportsSynchronousDuplicateConfirmation()
{
    QFETCH(bool, accept);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" contentSize=\"100\" containerSize=\"100\"/></osmand_regions>", true)));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.road.obf")), "original"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("Monaco_europe_2.obf.zip");
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{id});
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return true; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(1024 * 1024); });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy duplicate(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    QSignalSpy metered(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    QSignalSpy space(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    connect(&downloads, &MapDownloads::duplicateMapConfirmationRequested, &downloads, [&downloads, accept](quint64 presentation) {
        downloads.confirmDuplicateMap(presentation, accept);
    }, Qt::DirectConnection);
    QVERIFY(downloads.retryRecoverableDownload());
    QCOMPARE(duplicate.size(), 1);
    QCOMPARE(metered.size(), accept ? 1 : 0);
    QCOMPARE(space.size(), 0);
    QCOMPARE(downloads.recoverableDownload(), id);
    QVERIFY(downloads.activity().isEmpty());
    if (accept)
        downloads.confirmMeteredDownload(presentations.metered, false);
}

void MapDownloadsTest::staleDuplicateCloseDoesNotConsumeReentrantRetry()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/>"
        "<region type=\"map\" name=\"France_2.obf.zip\"/></osmand_regions>", true)));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.road.obf")), "original"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("France.road.obf")), "original"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{QStringLiteral("France_2.obf.zip")});
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy duplicate(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    bool retried = false;
    bool attempted = false;
    downloads.setAvailableSpaceProvider([&](const QString &) {
        if (!attempted) {
            attempted = true;
            retried = downloads.retryRecoverableDownload();
        }
        return qint64(100 * 1024 * 1024);
    });
    downloads.download(QStringLiteral("Monaco_europe_2.obf.zip"));
    QCOMPARE(duplicate.size(), 1);
    const auto a = duplicate.first().first().toULongLong();
    downloads.confirmDuplicateMap(a, true);
    QVERIFY(retried);
    QCOMPARE(duplicate.size(), 2);
    const auto b = duplicate.last().first().toULongLong();
    QVERIFY(a != b);
    downloads.confirmDuplicateMap(a, false); // late close of A
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.retryRecoverableDownload()); // B must still be pending
    QCOMPARE(duplicate.size(), 2);
    downloads.confirmDuplicateMap(b, false);
    downloads.confirmDuplicateMap(b, false); // B is one-shot
    QVERIFY(downloads.retryRecoverableDownload());
    QCOMPARE(duplicate.size(), 3);
    downloads.confirmDuplicateMap(b, false);
    QVERIFY(!downloads.retryRecoverableDownload()); // B cannot consume C either
}

void MapDownloadsTest::retryReportsSynchronousLowSpaceDecline()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" contentSize=\"100\" containerSize=\"100\"/></osmand_regions>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("Monaco_europe_2.obf.zip");
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{id});
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(1024 * 1024); });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy space(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    connect(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested, &downloads, [&downloads](quint64 presentation) {
        downloads.confirmLowSpaceDownload(presentation, false);
    }, Qt::DirectConnection);
    QVERIFY(downloads.retryRecoverableDownload());
    QCOMPARE(space.size(), 1);
    QCOMPARE(downloads.recoverableDownload(), id);
    QVERIFY(downloads.activity().isEmpty());
}

void MapDownloadsTest::retryReportsSynchronousLowSpaceAcceptance()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" contentSize=\"100\" containerSize=\"100\"/></osmand_regions>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("Monaco_europe_2.obf.zip");
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{id});
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return false; });
    int calls = 0;
    downloads.setAvailableSpaceProvider([&calls](const QString &) { return calls++ == 0 ? qint64(1024 * 1024) : qint64(0); });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy space(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    connect(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested, &downloads, [&downloads](quint64 presentation) {
        downloads.confirmLowSpaceDownload(presentation, true);
    }, Qt::DirectConnection);
    QVERIFY(downloads.retryRecoverableDownload());
    QCOMPARE(space.size(), 1);
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QCOMPARE(downloads.recoverableDownload(), id);
    QVERIFY(downloads.activity().isEmpty());
}

void MapDownloadsTest::retryRejectsSynchronousStartFailure()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" contentSize=\"100\" containerSize=\"100\"/></osmand_regions>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("Monaco_europe_2.obf.zip");
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{id});
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(0); });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy duplicate(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    QSignalSpy metered(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    QSignalSpy space(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    QVERIFY(!downloads.retryRecoverableDownload());
    QCOMPARE(duplicate.size(), 0);
    QCOMPARE(metered.size(), 0);
    QCOMPARE(space.size(), 0);
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QCOMPARE(downloads.recoverableDownload(), id);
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
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setMeteredConnectionProvider([metered] { return metered; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(1024 * 1024); });
    QSignalSpy duplicate(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    QSignalSpy warning(&downloads, metered ? &MapDownloads::meteredDownloadConfirmationRequested
                                           : &MapDownloads::lowSpaceDownloadConfirmationRequested);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.download(target);
    QCOMPARE(duplicate.size(), 1);
    downloads.confirmDuplicateMap(presentations.duplicate, true);
    QCOMPARE(warning.size(), 1);
    if (metered)
        downloads.confirmMeteredDownload(presentations.metered, false);
    else
        downloads.confirmLowSpaceDownload(presentations.lowSpace, false);
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(!QFile::exists(directory.filePath(targetFile)));
    QFile old(directory.filePath(oldFile));
    QVERIFY(old.open(QIODevice::ReadOnly));
    QCOMPARE(old.readAll(), QByteArray("original"));
    downloads.download(target);
    QCOMPARE(duplicate.size(), 2);
    downloads.confirmDuplicateMap(presentations.duplicate, false);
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
        OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
        downloads.setSettings(settings);
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
        downloads.download(target);
        QCOMPARE(warning.size(), 1);
        downloads.confirmDuplicateMap(presentations.duplicate, true);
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
        OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
        QVERIFY(downloads.retryRecoverableDownload());
        QCOMPARE(warning.size(), 1);
        downloads.confirmDuplicateMap(presentations.duplicate, false);
    }
}

using OfflineMapsTestFixtures::archiveName;
using OfflineMapsTestFixtures::fileName;
using OfflineMapsTestFixtures::catalog;

void MapDownloadsTest::rejectsChangedCatalogDuringDuplicateConfirmation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(archiveName);
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(indexPath, catalog(zip.size())));
    QVERIFY(writeFile(archivePath, zip));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.road.obf")), "counterpart"));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 1);
    MapCatalog::Entry plugin;
    plugin.fileName = QStringLiteral("unrelated.gpx");
    plugin.regionId = QStringLiteral("plugin:other/region");
    plugin.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("other.gpx")));
    plugin.type = MapCatalog::Type::Gpx;
    downloads.setPluginCatalog(QStringLiteral("other"), {{}, {plugin}});
    downloads.confirmDuplicateMap(presentations.duplicate, true);
    QVERIFY(downloads.error().contains(QStringLiteral("catalog changed")));
    QVERIFY(!QFile::exists(directory.filePath(fileName)));
}

void MapDownloadsTest::duplicateApprovalClearedWhenEntryDisappears()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(archiveName);
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(indexPath, catalog(zip.size())));
    QVERIFY(writeFile(archivePath, zip));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.road.obf")), "counterpart"));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setMeteredConnectionProvider([] { return true; });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    QSignalSpy metered(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 1);
    downloads.confirmDuplicateMap(presentations.duplicate, true);
    QCOMPARE(metered.size(), 1);
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Other_2.obf.zip\"/></osmand_regions>", true)));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(downloads.rowCount(), 1);
    downloads.confirmMeteredDownload(presentations.metered, true);
    QVERIFY(!QFile::exists(directory.filePath(fileName)));
    QVERIFY(writeFile(indexPath, catalog(zip.size())));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 2);
    downloads.confirmDuplicateMap(presentations.duplicate, true);
    QCOMPARE(metered.size(), 2);
    downloads.confirmMeteredDownload(presentations.metered, true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(QFile::exists(directory.filePath(fileName)));
}
