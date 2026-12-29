#include "../MapDownloadsTest.h"
#include "../MapDownloadsTestFixtures.h"
#include "fixtures/MapDownloadFixtures.h"
#include "offline-maps/update-batch/MapUpdateBatchPreflight.h"
#include "offline-maps/MapCatalog.h"

#include <QDir>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <limits>

using MapDownloadFixtures::archiveBytes;
using MapDownloadFixtures::writeFile;
using OfflineMapsTestFixtures::archiveName;
using OfflineMapsTestFixtures::catalog;
using OfflineMapsTestFixtures::fileName;
using OfflineMapsTestFixtures::mapBytes;
using OfflineMapsTestFixtures::mapTimestamp;
using OfflineMapsTestFixtures::mapWithDate;

void MapDownloadsTest::updatesAllRegionsDespiteOneFailedDownload()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    const auto brokenPath = directory.filePath(QStringLiteral("A_broken.obf"));
    const auto validPath = directory.filePath(fileName);
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    QVERIFY(writeFile(brokenPath, oldMap));
    QVERIFY(writeFile(validPath, oldMap));
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(zipPath, zip));
    const auto region = [&zip](const QByteArray &name) -> QByteArray {
        return "<region type=\"map\" name=\"" + name + "\" timestamp=\"" + QByteArray::number(mapTimestamp)
            + "\" containerSize=\"" + QByteArray::number(zip.size()) + "\"/>";
    };
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions>" + region("A_broken_2.obf.zip") + region("Monaco_europe_2.obf.zip")
        + "</osmand_regions>", true)));

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 2);
    downloads.setView(MapDownloads::Updates);
    downloads.setFilter(QStringLiteral("elsewhere"));
    QCOMPARE(downloads.rowCount(), 0);
    downloads.updateAll();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().contains(QStringLiteral("A broken")));
    QCOMPARE(installed.size(), 1);
    QCOMPARE(installed.takeFirst().at(0).toUrl(), QUrl::fromLocalFile(validPath));
    QCOMPARE(downloads.updateCount(), 1);
    QCOMPARE(MapCatalog::installedTimestamp(brokenPath), mapTimestamp - 60000);
    QCOMPARE(MapCatalog::installedTimestamp(validPath), mapTimestamp);
}

void MapDownloadsTest::batchConsentPresentationAndTransferOrdering()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    QVERIFY(writeFile(path, mapWithDate(mapTimestamp - 60000)));
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(zipPath, zip));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" timestamp=\""
        + QByteArray::number(mapTimestamp) + "\" containerSize=\"" + QByteArray::number(zip.size())
        + "\" contentSize=\"" + QByteArray::number(mapBytes.size()) + "\"/>"
        "</osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
    downloads.setMeteredConnectionProvider([] { return true; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(1024 * 1024); });
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 1);
    QStringList events;
    quint64 metered = 0, space = 0;
    connect(&downloads, &MapDownloads::meteredDownloadConfirmationRequested, &downloads, [&](quint64 id) {
        events << QStringLiteral("metered");
        metered = id;
    });
    connect(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested, &downloads, [&](quint64 id) {
        events << QStringLiteral("space");
        space = id;
    });
    connect(&downloads, &MapDownloads::mapInstalled, &downloads, [&](const QUrl &) {
        events << QStringLiteral("installed");
    });
    downloads.updateAll();
    QCOMPARE(events, QStringList({QStringLiteral("metered")}));
    downloads.confirmMeteredDownload(metered, false);
    downloads.confirmMeteredDownload(metered, true);
    QVERIFY(downloads.activity().isEmpty());
    downloads.updateAll();
    const auto acceptedMetered = metered;
    QCOMPARE(events, QStringList({QStringLiteral("metered"), QStringLiteral("metered")}));
    downloads.confirmMeteredDownload(acceptedMetered, true);
    QCOMPARE(events, QStringList({QStringLiteral("metered"), QStringLiteral("metered"), QStringLiteral("space")}));
    QVERIFY(space != acceptedMetered);
    downloads.confirmLowSpaceDownload(acceptedMetered, true);
    downloads.updateAll();
    QCOMPARE(events.size(), 3);
    QVERIFY(downloads.activity().isEmpty());
    downloads.confirmLowSpaceDownload(space, true);
    QTRY_VERIFY2(downloads.updateCount() == 0, qPrintable(downloads.error()));
    QCOMPARE(events, QStringList({QStringLiteral("metered"), QStringLiteral("metered"),
                                  QStringLiteral("space"), QStringLiteral("installed")}));
    QCOMPARE(MapCatalog::installedTimestamp(path), mapTimestamp);
    downloads.confirmLowSpaceDownload(space, true);
    QCOMPARE(events.size(), 4);
}

void MapDownloadsTest::updateAllRejectsChangedDeferredBatch()
{
    for (const int scenario : {0, 1, 2, 4}) {
        QTemporaryDir directory;
        const auto oldMap = mapWithDate(mapTimestamp - 60000);
        QVERIFY(writeFile(directory.filePath(fileName), oldMap));
        const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
        QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
            "<osmand_regions><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" timestamp=\""
            + QByteArray::number(mapTimestamp) + "\" containerSize=\"100\" contentSize=\"100\"/>"
            "</osmand_regions>", true)));
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
        OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
        downloads.setMeteredConnectionProvider([scenario] { return scenario == 0; });
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(1000); });
        downloads.refresh();
        QTRY_COMPARE(downloads.updateCount(), 1);
        QSignalSpy metered(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
        QSignalSpy space(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
        const auto rebuild = [&] {
            MapCatalog::Entry plugin;
            plugin.fileName = QStringLiteral("unrelated.gpx");
            plugin.regionId = QStringLiteral("plugin:other/region");
            plugin.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("other.gpx")));
            plugin.type = MapCatalog::Type::Gpx;
            downloads.setPluginCatalog(QStringLiteral("other"), {{}, {plugin}});
        };
        if (scenario == 2) {
            downloads.setAvailableSpaceProvider([&](const QString &) {
                rebuild();
                return qint64(1000);
            });
        }
        if (scenario == 4) {
            downloads.setAvailableSpaceProvider([&, calls = 0](const QString &) mutable {
                if (++calls == 2)
                    rebuild();
                return qint64(100 * 1024 * 1024);
            });
        }
        downloads.updateAll();
        if (scenario == 0) {
            QCOMPARE(metered.size(), 1);
            rebuild();
            downloads.confirmMeteredDownload(presentations.metered, true);
        } else if (scenario == 1) {
            QCOMPARE(space.size(), 1);
            rebuild();
            downloads.confirmLowSpaceDownload(presentations.lowSpace, true);
        }
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().contains(QStringLiteral("changed")),
                 qPrintable(QStringLiteral("scenario %1: %2").arg(scenario).arg(downloads.error())));
        QCOMPARE(MapCatalog::installedTimestamp(directory.filePath(fileName)), mapTimestamp - 60000);
        downloads.confirmLowSpaceDownload(presentations.lowSpace, true);
        downloads.confirmMeteredDownload(presentations.metered, true);
        QVERIFY(downloads.activity().isEmpty());
    }
}

void MapDownloadsTest::meteredConsentPersistsAndChangedBatchResets()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(directory.filePath(fileName), mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" timestamp=\""
        + QByteArray::number(mapTimestamp) + "\" containerSize=\"100\" contentSize=\"100\"/>"
        "<region type=\"map\" name=\"France_2.obf.zip\" containerSize=\"100\" contentSize=\"100\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.setMeteredConnectionProvider([] { return true; });
    int spaceChecks = 0;
    downloads.setAvailableSpaceProvider([&](const QString &) {
        ++spaceChecks;
        return qint64(0);
    });
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 1);
    QSignalSpy prompts(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);

    // A changed deferred batch revokes the approval made immediately before resuming.
    downloads.updateAll();
    QCOMPARE(prompts.size(), 1);
    MapCatalog::Entry plugin;
    plugin.fileName = QStringLiteral("unrelated.gpx");
    plugin.regionId = QStringLiteral("plugin:other/region");
    plugin.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("other.gpx")));
    plugin.type = MapCatalog::Type::Gpx;
    downloads.setPluginCatalog(QStringLiteral("other"), {{}, {plugin}});
    downloads.confirmMeteredDownload(prompts.first().first().toULongLong(), true);
    QVERIFY(downloads.error().contains(QStringLiteral("changed")));

    downloads.download(archiveName);
    QCOMPARE(prompts.size(), 2); // Batch reset requires a fresh approval.
    downloads.confirmMeteredDownload(prompts.last().first().toULongLong(), true);
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    const auto checksBeforeSecond = spaceChecks;
    downloads.download(QStringLiteral("France_2.obf.zip"));
    QCOMPARE(prompts.size(), 2); // Approval persists for a later download.
    QVERIFY(spaceChecks > checksBeforeSecond);
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
}

void MapDownloadsTest::changedBatchNotificationPrecedesMeteredReset()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(directory.filePath(fileName), mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" timestamp=\""
        + QByteArray::number(mapTimestamp) + "\" containerSize=\"100\" contentSize=\"100\"/>"
        "<region type=\"map\" name=\"France_2.obf.zip\" containerSize=\"100\" contentSize=\"100\"/>"
        "</osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.setMeteredConnectionProvider([] { return true; });
    int checks = 0;
    downloads.setAvailableSpaceProvider([&](const QString &) { ++checks; return qint64(0); });
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 1);
    QSignalSpy prompts(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    downloads.updateAll();
    QCOMPARE(prompts.size(), 1);
    const auto original = prompts.first().first().toULongLong();
    MapCatalog::Entry other;
    other.fileName = QStringLiteral("unrelated.gpx");
    other.regionId = QStringLiteral("plugin:other/region");
    other.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("other.gpx")));
    other.type = MapCatalog::Type::Gpx;
    downloads.setPluginCatalog(QStringLiteral("other"), {{}, {other}});
    bool reentered = false;
    int promptsDuringNotification = -1;
    connect(&downloads, &MapDownloads::stateChanged, &downloads, [&] {
        if (!reentered && downloads.error().contains(QStringLiteral("changed"))) {
            reentered = true;
            downloads.download(QStringLiteral("France_2.obf.zip"));
            promptsDuringNotification = prompts.size();
        }
    });
    downloads.confirmMeteredDownload(original, true);
    QVERIFY(reentered);
    QCOMPARE(promptsDuringNotification, 1);
    QCOMPARE(checks, 2);
    QVERIFY(downloads.activity().isEmpty());
    downloads.download(QStringLiteral("France_2.obf.zip"));
    QCOMPARE(prompts.size(), 2);
    downloads.confirmMeteredDownload(original, true);
    QCOMPARE(checks, 2);
    downloads.confirmMeteredDownload(prompts.last().first().toULongLong(), false);
    QCOMPARE(MapCatalog::installedTimestamp(directory.filePath(fileName)), mapTimestamp - 60000);
}

static void serveFirstPluginMap(QTcpServer &server, QList<QByteArray> &requests,
                                const QByteArray &payload)
{
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, &requests, payload] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&requests, payload, socket] {
            if (!socket->canReadLine())
                return;
            requests.append(socket->readLine().trimmed());
            socket->readAll();
            const auto body = archiveBytes("first.obf", payload, false);
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                          + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
}

void MapDownloadsTest::updateAllStopsAfterPluginCatalogChangesDuringTransfer()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto firstName = QStringLiteral("first.obf");
    const auto secondName = QStringLiteral("second.obf");
    QVERIFY(writeFile(QDir(maps).filePath(firstName), mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(QDir(maps).filePath(secondName), mapWithDate(mapTimestamp - 60000)));

    QList<QByteArray> requests;
    QTcpServer server;
    serveFirstPluginMap(server, requests, mapBytes);
    if (QTest::currentTestFailed())
        return;
    const auto firstUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/first").arg(server.serverPort()));
    const auto oldSecondUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/old-second").arg(server.serverPort()));
    const auto replacementSecondUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/replacement-second").arg(server.serverPort()));
    const auto pluginCatalog = [&](const QUrl &secondUrl) {
        MapDownloads::PluginCatalog catalog;
        const auto add = [&](const QString &fileName, const QString &title, const QUrl &url) {
            MapCatalog::Entry entry;
            entry.title = title;
            entry.archiveName = fileName;
            entry.fileName = fileName;
            entry.timestamp = mapTimestamp;
            entry.type = MapCatalog::Type::Standard;
            entry.regionId = QStringLiteral("plugin:owner/") + fileName;
            entry.sourceUrl = url;
            entry.sourceName = QStringLiteral("owner");
            catalog.entries.append(entry);
        };
        add(firstName, QStringLiteral("First"), firstUrl);
        add(secondName, QStringLiteral("Second"), secondUrl);
        return catalog;
    };

    MapDownloads downloads(maps);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
    downloads.setPluginCatalog(QStringLiteral("owner"), pluginCatalog(oldSecondUrl));
    QCOMPARE(downloads.updateCount(), 2);
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    connect(&downloads, &MapDownloads::mapInstalled, &downloads, [&](const QUrl &file) {
        if (file == QUrl::fromLocalFile(QDir(maps).filePath(firstName)))
            downloads.setPluginCatalog(QStringLiteral("owner"), pluginCatalog(replacementSecondUrl));
    });

    downloads.updateAll();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(installed.size(), 1);
    QCOMPARE(installed.constFirst().constFirst().toUrl(), QUrl::fromLocalFile(QDir(maps).filePath(firstName)));
    QCOMPARE(requests.size(), 1);
    QCOMPARE(requests.constFirst(), QByteArrayLiteral("GET /first HTTP/1.1"));
    QVERIFY2(downloads.error().contains(QStringLiteral("changed")), qPrintable(downloads.error()));
    QCOMPARE(MapCatalog::installedTimestamp(QDir(maps).filePath(firstName)), mapTimestamp);
    QCOMPARE(MapCatalog::installedTimestamp(QDir(maps).filePath(secondName)), mapTimestamp - 60000);
}

void MapDownloadsTest::updateAllWarnsWhenSpaceIsLow()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    QVERIFY(writeFile(directory.filePath(QStringLiteral("A_broken.obf")), oldMap));
    QVERIFY(writeFile(directory.filePath(fileName), oldMap));
    const qint64 expanded = oldMap.size() + 1000;
    const auto region = [expanded](const QByteArray &name) -> QByteArray {
        return "<region type=\"map\" name=\"" + name + "\" timestamp=\"" + QByteArray::number(mapTimestamp)
            + "\" containerSize=\"100\" contentSize=\"" + QByteArray::number(expanded) + "\"/>";
    };
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions>" + region("A_broken_2.obf.zip") + region("Monaco_europe_2.obf.zip")
        + "</osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 2);
    const qint64 peak = expanded + 100 + 1000;
    qint64 available = peak - 1;
    downloads.setAvailableSpaceProvider([&](const QString &) { return available; });
    QSignalSpy warning(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    QSignalSpy scheduled(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.updateAll();
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QCOMPARE(warning.size(), 0);
    available = peak;
    downloads.updateAll();
    QCOMPARE(warning.size(), 1);
    QVERIFY(downloads.activity().isEmpty());
    downloads.runDueLiveUpdatesOnce();
    QTest::qWait(50);
    QCOMPARE(scheduled.size(), 0);
    downloads.confirmLowSpaceDownload(presentations.lowSpace, false);
    QTRY_COMPARE(scheduled.size(), 1);
    downloads.confirmLowSpaceDownload(presentations.lowSpace, true);
    QVERIFY(downloads.activity().isEmpty());
    downloads.updateAll();
    QCOMPARE(warning.size(), 2);
    available = peak - 1;
    downloads.confirmLowSpaceDownload(presentations.lowSpace, true);
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QVERIFY(downloads.activity().isEmpty());
    available = peak + 10 * 1024 * 1024 - 1;
    downloads.updateAll();
    QCOMPARE(warning.size(), 3);
    downloads.confirmLowSpaceDownload(presentations.lowSpace, true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty()); // no archive endpoint; acceptance started the queue
    available = peak + 10 * 1024 * 1024;
    downloads.updateAll();
    QCOMPARE(warning.size(), 3);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
}

void MapDownloadsTest::updateAllPreflightsAggregateSpace()
{
    {
        MapCatalog::Entry first;
        first.fileName = QStringLiteral("first.obf");
        first.downloadSize = 10;
        first.installedSize = 100;
        MapCatalog::Entry unrelated;
        unrelated.fileName = QStringLiteral("unrelated.obf");
        unrelated.downloadSize = 500;
        unrelated.installedSize = 500;
        MapCatalog::Entry second;
        second.fileName = QStringLiteral("second.obf");
        second.downloadSize = 20;
        second.installedSize = 50;
        const auto snapshot = MapUpdateBatchPreflight::select(
            {first, unrelated, second}, {first.fileName, second.fileName});
        QCOMPARE(snapshot.queue.size(), 2);
        QCOMPARE(snapshot.queue.at(0).fileName, first.fileName);
        QCOMPARE(snapshot.queue.at(1).fileName, second.fileName);
        QCOMPARE(MapUpdateBatchPreflight::peakSpace(snapshot, {40, 100}), 130.0L);

        first.downloadSize = -5;
        first.installedSize = -10;
        second.downloadSize = -20;
        second.installedSize = -30;
        const auto unknown = MapUpdateBatchPreflight::select(
            {first, unrelated, second}, {first.fileName, second.fileName});
        QCOMPARE(MapUpdateBatchPreflight::peakSpace(unknown, {-4}), 0.0L);
        QCOMPARE(MapUpdateBatchPreflight::peakSpace(unknown, {}), 0.0L);

        first.downloadSize = std::numeric_limits<qint64>::max();
        first.installedSize = std::numeric_limits<qint64>::max();
        const auto largest = MapUpdateBatchPreflight::select({first}, {first.fileName});
        QCOMPARE(MapUpdateBatchPreflight::peakSpace(largest, {0}),
                 static_cast<long double>(first.downloadSize) + static_cast<long double>(first.installedSize));
    }

    QTemporaryDir directory;
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    QVERIFY(writeFile(directory.filePath(QStringLiteral("A_broken.obf")), oldMap));
    QVERIFY(writeFile(directory.filePath(fileName), oldMap));
    const auto expanded = oldMap.size() + 1000;
    const auto region = [expanded](const QByteArray &name) -> QByteArray {
        return "<region type=\"map\" name=\"" + name + "\" timestamp=\"" + QByteArray::number(mapTimestamp)
            + "\" containerSize=\"100\" contentSize=\"" + QByteArray::number(expanded) + "\"/>";
    };
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions>" + region("A_broken_2.obf.zip") + region("Monaco_europe_2.obf.zip")
        + "</osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 2);
    downloads.setAvailableSpaceProvider([expanded](const QString &) { return qint64(expanded + 100); });
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    downloads.updateAll();
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QCOMPARE(downloads.updateCount(), 2);
    QVERIFY(installed.isEmpty());
    QCOMPARE(MapCatalog::installedTimestamp(directory.filePath(fileName)), mapTimestamp - 60000);
}
