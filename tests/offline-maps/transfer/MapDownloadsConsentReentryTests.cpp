#include "../MapDownloadsTest.h"
#include "../MapDownloadsTestFixtures.h"
#include "fixtures/MapDownloadFixtures.h"
#include "offline-maps/transfer/MapTransfer.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QPointer>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <memory>

using OfflineMapsTestFixtures::mapBytes;
using OfflineMapsTestFixtures::fileName;
using OfflineMapsTestFixtures::mapTimestamp;
using OfflineMapsTestFixtures::mapWithDate;
using MapDownloadFixtures::archiveBytes;
using MapDownloadFixtures::liveIndexEntry;
using MapDownloadFixtures::liveObf;
using MapDownloadFixtures::writeFile;

static MapCatalog::Entry pluginUpdateEntry(const QTemporaryDir &directory)
{
    MapCatalog::Entry entry;
    entry.fileName = fileName;
    entry.archiveName = fileName;
    entry.title = fileName;
    entry.timestamp = mapTimestamp;
    entry.downloadSize = 100;
    entry.installedSize = 100;
    entry.type = MapCatalog::Type::Standard;
    entry.regionId = QStringLiteral("plugin:owner/first");
    entry.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("archive")));
    return entry;
}

void MapDownloadsTest::batchConsentResumeSpaceReentry_data()
{
    QTest::addColumn<bool>("destroy");
    QTest::newRow("catalog-changed") << false;
    QTest::newRow("requester-destroyed") << true;
}

void MapDownloadsTest::batchConsentResumeSpaceReentry()
{
    QFETCH(bool, destroy);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    QVERIFY(writeFile(path, mapWithDate(mapTimestamp - 60000)));
    const auto entry = pluginUpdateEntry(directory);
    QPointer<MapDownloads> downloads = new MapDownloads(directory.path());
    downloads->setMeteredConnectionProvider([] { return false; });
    downloads->setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
    QCOMPARE(downloads->updateCount(), 1);
    bool resume = false;
    int calls = 0;
    downloads->setAvailableSpaceProvider([&](const QString &) {
        ++calls;
        if (resume) {
            if (destroy) {
                delete downloads.data();
            } else {
                MapCatalog::Entry other;
                other.fileName = QStringLiteral("other.gpx");
                other.type = MapCatalog::Type::Gpx;
                other.regionId = QStringLiteral("plugin:other/other");
                other.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("other.gpx")));
                downloads->setPluginCatalog(QStringLiteral("other"), {{}, {other}});
            }
        }
        return qint64(1000);
    });
    QSignalSpy prompt(downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    downloads->updateAll();
    QCOMPARE(prompt.size(), 1);
    const auto presentation = prompt.first().first().toULongLong();
    resume = true;
    downloads->confirmLowSpaceDownload(presentation, true);
    QCOMPARE(calls, 2);
    if (destroy) {
        QVERIFY(downloads.isNull());
    } else {
        QVERIFY(downloads);
        QVERIFY(downloads->activity().isEmpty());
        QVERIFY(downloads->error().contains(QStringLiteral("changed")));
        downloads->confirmLowSpaceDownload(presentation, true);
        QCOMPARE(calls, 2);
        QVERIFY(downloads->activity().isEmpty());
        resume = false;
        downloads->updateAll();
        QCOMPARE(prompt.size(), 2);
        QCOMPARE(calls, 3);
        downloads->confirmLowSpaceDownload(presentation, true);
        QCOMPARE(prompt.size(), 2);
        QCOMPARE(calls, 3);
        downloads->confirmLowSpaceDownload(prompt.last().first().toULongLong(), false);
        delete downloads.data();
    }
    QCOMPARE(MapCatalog::installedTimestamp(path), mapTimestamp - 60000);
    QCOMPARE(QDir(directory.path()).entryList({QStringLiteral(".map-*")}, QDir::Files | QDir::Hidden).size(), 0);
}

void MapDownloadsTest::destructionDuringStaleBatchConfirmation_data()
{
    QTest::addColumn<bool>("metered");
    QTest::newRow("metered") << true;
    QTest::newRow("low-space") << false;
}

void MapDownloadsTest::destructionDuringStaleBatchConfirmation()
{
    QFETCH(bool, metered);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapWithDate(mapTimestamp - 60000)));
    const auto entry = pluginUpdateEntry(directory);
    QPointer<MapDownloads> downloads = new MapDownloads(directory.path());
    downloads->setMeteredConnectionProvider([metered] { return metered; });
    downloads->setAvailableSpaceProvider([](const QString &) { return qint64(1000); });
    downloads->setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
    QSignalSpy prompt(downloads, metered ? &MapDownloads::meteredDownloadConfirmationRequested
                                         : &MapDownloads::lowSpaceDownloadConfirmationRequested);
    downloads->updateAll();
    QCOMPARE(prompt.size(), 1);
    MapCatalog::Entry unrelated;
    unrelated.fileName = QStringLiteral("other.gpx");
    unrelated.type = MapCatalog::Type::Gpx;
    unrelated.regionId = QStringLiteral("plugin:other/other");
    unrelated.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("other.gpx")));
    downloads->setPluginCatalog(QStringLiteral("other"), {{}, {unrelated}});
    connect(downloads, &MapDownloads::stateChanged, this, [&] {
        if (downloads && downloads->error().contains(QStringLiteral("changed")))
            delete downloads.data();
    });
    const auto presentation = prompt.first().first().toULongLong();
    if (metered)
        downloads->confirmMeteredDownload(presentation, true);
    else
        downloads->confirmLowSpaceDownload(presentation, true);
    QVERIFY(downloads.isNull());
    QCOMPARE(MapCatalog::installedTimestamp(directory.filePath(fileName)), mapTimestamp - 60000);
}

void MapDownloadsTest::destructionDuringStaleDuplicateConfirmation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.road.obf")), "counterpart"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" "
        "timestamp=\"" + QByteArray::number(mapTimestamp) +
        "\" contentSize=\"100\" containerSize=\"100\"/></osmand_regions>", true)));
    QPointer<MapDownloads> downloads = new MapDownloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads->setMeteredConnectionProvider([] { return false; });
    downloads->refresh();
    QTRY_VERIFY(downloads->activity().isEmpty());
    QSignalSpy prompt(downloads, &MapDownloads::duplicateMapConfirmationRequested);
    downloads->download(OfflineMapsTestFixtures::archiveName);
    QCOMPARE(prompt.size(), 1);
    MapCatalog::Entry unrelated;
    unrelated.fileName = QStringLiteral("other.gpx");
    unrelated.type = MapCatalog::Type::Gpx;
    unrelated.regionId = QStringLiteral("plugin:other/other");
    unrelated.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("other.gpx")));
    downloads->setPluginCatalog(QStringLiteral("other"), {{}, {unrelated}});
    connect(downloads, &MapDownloads::stateChanged, this, [&] {
        if (downloads && downloads->error().contains(QStringLiteral("changed")))
            delete downloads.data();
    });
    downloads->confirmDuplicateMap(prompt.first().first().toULongLong(), true);
    QVERIFY(downloads.isNull());
    QVERIFY(!QFile::exists(directory.filePath(fileName)));
}

void MapDownloadsTest::spaceProviderReplacementDuringBatch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapWithDate(mapTimestamp - 60000)));
    const auto entry = pluginUpdateEntry(directory);
    MapDownloads downloads(directory.path());
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
    QCOMPARE(downloads.updateCount(), 1);
    int oldCalls = 0;
    int newCalls = 0;
    downloads.setAvailableSpaceProvider([&](const QString &) {
        ++oldCalls;
        downloads.setAvailableSpaceProvider([&](const QString &) {
            ++newCalls;
            return qint64(0);
        });
        return qint64(100 * 1024 * 1024);
    });
    downloads.updateAll();
    QCOMPARE(oldCalls, 1);
    QCOMPARE(newCalls, 1);
    QVERIFY(downloads.activity().isEmpty());
    QCOMPARE(MapCatalog::installedTimestamp(directory.filePath(fileName)), mapTimestamp - 60000);
}

void MapDownloadsTest::destructionDuringOtherSpaceChecks_data()
{
    QTest::addColumn<int>("scenario");
    QTest::newRow("individual") << 0;
    QTest::newRow("batch-entry") << 1;
    QTest::newRow("live-index") << 2;
}

void MapDownloadsTest::destructionDuringOtherSpaceChecks()
{
    QFETCH(int, scenario);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    QVERIFY(writeFile(path, mapWithDate(mapTimestamp - 60000)));
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(feed, "<updates>" + liveIndexEntry("Monaco_europe", "24_01_01",
        100, 100, mapTimestamp + 60000) + "</updates>"));
    const auto feedUrl = QUrl::fromLocalFile(feed);
    QPointer<MapDownloads> downloads = new MapDownloads(directory.path(), {}, {}, feedUrl);
    downloads->setMeteredConnectionProvider([] { return false; });
    MapCatalog::Entry entry;
    entry.fileName = fileName;
    entry.archiveName = fileName;
    entry.title = fileName;
    entry.timestamp = mapTimestamp;
    entry.type = MapCatalog::Type::Standard;
    entry.regionId = QStringLiteral("plugin:owner/first");
    entry.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("archive")));
    downloads->setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
    if (scenario == 1)
        QCOMPARE(downloads->updateCount(), 1);
    int calls = 0;
    downloads->setAvailableSpaceProvider([&](const QString &) {
        if (++calls == (scenario == 1 ? 2 : 1))
            delete downloads.data();
        return qint64(100 * 1024 * 1024);
    });
    if (scenario == 0)
        downloads->download(entry.fileName);
    else if (scenario == 1)
        downloads->updateAll();
    else
        downloads->updateLive(fileName);
    QTRY_VERIFY(downloads.isNull());
    QCOMPARE(calls, scenario == 1 ? 2 : 1);
    QCOMPARE(MapCatalog::installedTimestamp(path), mapTimestamp - 60000);
    QCOMPARE(QDir(directory.path()).entryList({QStringLiteral(".map-*")}, QDir::Files | QDir::Hidden).size(), 0);
}

void MapDownloadsTest::destructionDuringSpaceCheckAfterConsent_data()
{
    QTest::addColumn<int>("scenario");
    QTest::newRow("metered-individual") << 0;
    QTest::newRow("metered-batch") << 1;
    QTest::newRow("low-space-individual") << 2;
    QTest::newRow("low-space-batch") << 3;
    QTest::newRow("duplicate") << 4;
}

void MapDownloadsTest::destructionDuringSpaceCheckAfterConsent()
{
    QFETCH(int, scenario);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" "
        "timestamp=\"" + QByteArray::number(mapTimestamp) +
        "\" contentSize=\"100\" containerSize=\"100\"/></osmand_regions>", true)));
    if (scenario == 1 || scenario == 3)
        QVERIFY(writeFile(directory.filePath(fileName), mapWithDate(mapTimestamp - 60000)));
    if (scenario == 4)
        QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.road.obf")), "counterpart"));
    QPointer<MapDownloads> downloads = new MapDownloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads->setMeteredConnectionProvider([scenario] { return scenario < 2; });
    bool destroy = false;
    int calls = 0;
    downloads->setAvailableSpaceProvider([&](const QString &) {
        ++calls;
        if (destroy)
            delete downloads.data();
        return scenario == 2 || scenario == 3 ? qint64(1024 * 1024) : qint64(100 * 1024 * 1024);
    });
    downloads->refresh();
    QTRY_VERIFY(downloads->activity().isEmpty());
    if (scenario == 1 || scenario == 3)
        QCOMPARE(downloads->updateCount(), 1);
    QSignalSpy metered(downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    QSignalSpy lowSpace(downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    QSignalSpy duplicate(downloads, &MapDownloads::duplicateMapConfirmationRequested);
    if (scenario == 1 || scenario == 3)
        downloads->updateAll();
    else
        downloads->download(OfflineMapsTestFixtures::archiveName);
    QCOMPARE(metered.size(), scenario < 2 ? 1 : 0);
    QCOMPARE(lowSpace.size(), scenario == 2 || scenario == 3 ? 1 : 0);
    QCOMPARE(duplicate.size(), scenario == 4 ? 1 : 0);
    const auto before = calls;
    destroy = true;
    if (scenario < 2)
        downloads->confirmMeteredDownload(metered.first().first().toULongLong(), true);
    else if (scenario < 4)
        downloads->confirmLowSpaceDownload(lowSpace.first().first().toULongLong(), true);
    else
        downloads->confirmDuplicateMap(duplicate.first().first().toULongLong(), true);
    QVERIFY(downloads.isNull());
    QCOMPARE(calls, before + 1);
    QCOMPARE(QDir(directory.path()).entryList({QStringLiteral(".map-*")}, QDir::Files | QDir::Hidden).size(), 0);
    if (scenario == 1 || scenario == 3)
        QCOMPARE(MapCatalog::installedTimestamp(directory.filePath(fileName)), mapTimestamp - 60000);
}
