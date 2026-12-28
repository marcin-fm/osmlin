#include <OsmAndCore/Utilities.h>

#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"
#include "fixtures/MapDownloadFixtures.h"
#include "offline-maps/update-batch/MapUpdateBatchPreflight.h"
#include "offline-maps/MapCatalog.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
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

struct DelayedPluginDownload
{
    QTcpServer server;
    QTcpSocket *socket = nullptr;
    QObject socketGuard;
    const QByteArray body = QByteArray("<gpx version=\"1.1\" creator=\"old\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
    MapCatalog::Entry entry;

    void listen()
    {
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QObject::connect(&server, &QTcpServer::newConnection, &socketGuard, [this] {
            socket = server.nextPendingConnection();
        });
        entry.fileName = QStringLiteral("active.gpx");
        entry.title = QStringLiteral("Active");
        entry.type = MapCatalog::Type::Gpx;
        entry.regionId = QStringLiteral("plugin:owner/region");
        entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/old").arg(server.serverPort()));
        entry.downloadSize = body.size();
        entry.installedSize = body.size();
    }

    void sendPrefix(MapDownloads &downloads)
    {
        downloads.download(entry.catalogId());
        QTRY_VERIFY(socket);
        QTRY_VERIFY(socket->bytesAvailable() > 0);
        socket->readAll();
        socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                      + "\r\nConnection: close\r\n\r\n" + body.left(8));
        socket->flush();
    }

    void finish()
    {
        socket->write(body.mid(8));
        socket->disconnectFromHost();
    }
};

void MapDownloadsTest::invalidatesActivePluginReplacement()
{
    for (const bool replace : {false, true}) {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DelayedPluginDownload transfer;
        transfer.listen();
        if (QTest::currentTestFailed())
            return;
        const auto &entry = transfer.entry;
        MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
        QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
        transfer.sendPrefix(downloads);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!downloads.activity().isEmpty());

        auto other = entry;
        other.fileName = QStringLiteral("other.gpx");
        other.regionId = QStringLiteral("plugin:other/region");
        downloads.setPluginCatalog(QStringLiteral("other"), {{}, {other}});
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
        QVERIFY(!downloads.activity().isEmpty());
        if (replace) {
            auto changed = entry;
            changed.sourceUrl.setPath(QStringLiteral("/new"));
            auto reentrant = changed;
            reentrant.title = QStringLiteral("Reentrant");
            bool reentered = false;
            QObject guard;
            connect(&downloads, &MapDownloads::stateChanged, &guard, [&] {
                if (!reentered && downloads.activity().isEmpty()) {
                    reentered = true;
                    downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {reentrant}});
                }
            });
            downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {changed}});
            QTRY_VERIFY(downloads.activity().isEmpty());
            QVERIFY(reentered);
            QCOMPARE(downloads.itemDetails(entry.catalogId()).value(QStringLiteral("title")).toString(),
                     reentrant.title);
        } else {
            transfer.finish();
            QTRY_VERIFY(downloads.activity().isEmpty());
        }
        QCOMPARE(installed.size(), replace ? 0 : 1);
        const auto path = directory.filePath(QStringLiteral("tracks/active.gpx"));
        QCOMPARE(QFile::exists(path), !replace);
        if (!replace) {
            QFile result(path);
            QVERIFY(result.open(QIODevice::ReadOnly));
            QCOMPARE(result.readAll(), transfer.body);
        }
    }
}

void MapDownloadsTest::preservesIndexRefreshAfterPluginReplacement()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto base = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    const QByteArray body("<gpx version=\"1.1\" creator=\"old\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
    MapCatalog::Entry entry;
    entry.fileName = QStringLiteral("active.gpx");
    entry.title = QStringLiteral("Active");
    entry.type = MapCatalog::Type::Gpx;
    entry.regionId = QStringLiteral("plugin:owner/region");
    entry.sourceUrl = QUrl(base + QStringLiteral("/track"));
    entry.downloadSize = body.size();
    entry.installedSize = body.size();
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")),
                           QUrl(base + QStringLiteral("/index")), {});
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
    downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    downloads.download(entry.catalogId());
    QTRY_VERIFY(server.hasPendingConnections());
    auto *track = server.nextPendingConnection();
    QTRY_VERIFY(track->bytesAvailable() > 0);
    track->readAll();
    track->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                 + "\r\nConnection: close\r\n\r\n" + body);
    track->disconnectFromHost();
    QTRY_COMPARE(installed.size(), 1);
    QTRY_VERIFY(downloads.activity().isEmpty());

    downloads.refresh();
    QTRY_VERIFY(server.hasPendingConnections());
    auto *index = server.nextPendingConnection();
    QTRY_VERIFY(index->bytesAvailable() > 0);
    index->readAll();
    auto changed = entry;
    changed.sourceUrl.setPath(QStringLiteral("/replacement"));
    downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {changed}});
    QVERIFY(!downloads.activity().isEmpty());
    const auto indexBody = catalog();
    index->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(indexBody.size())
                 + "\r\nConnection: close\r\n\r\n" + indexBody);
    index->disconnectFromHost();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(!downloads.itemDetails(archiveName).isEmpty());
    QCOMPARE(downloads.itemDetails(entry.catalogId()).value(QStringLiteral("title")).toString(), changed.title);
}

void MapDownloadsTest::identifiesAvailableUpdates_data()
{
    QTest::addColumn<QByteArray>("installed");
    QTest::addColumn<qint64>("remote");
    QTest::addColumn<bool>("update");
    QTest::newRow("same UTC minute, different sizes") << mapBytes << (mapTimestamp + 59999) << false;
    QTest::newRow("next UTC minute") << mapBytes << (mapTimestamp + 60000) << true;
    QTest::newRow("earlier catalog date") << mapBytes << (mapTimestamp - 1) << true;
    QTest::newRow("unknown catalog date") << mapBytes << qint64(0) << false;
    QTest::newRow("missing map") << QByteArray() << mapTimestamp << false;
    QTest::newRow("unreadable index") << QByteArray("not an OBF") << mapTimestamp << false;
    QTest::newRow("zero embedded date uses mtime") << mapWithDate(0) << (mapTimestamp + 60000) << false;
    QTest::newRow("zero embedded date and different mtime") << mapWithDate(0) << mapTimestamp << true;
}

void MapDownloadsTest::identifiesAvailableUpdates()
{
    QFETCH(QByteArray, installed);
    QFETCH(qint64, remote);
    QFETCH(bool, update);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    if (!installed.isEmpty()) {
        const auto path = directory.filePath(fileName);
        QVERIFY(writeFile(path, installed));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(file.setFileTime(QDateTime::fromMSecsSinceEpoch(mapTimestamp + 60000, QTimeZone::UTC),
                                 QFileDevice::FileModificationTime));
    }
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, catalog(100, remote, 1000)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.rowCount(), 1);
    const int role = downloads.roleNames().key("updateAvailable");
    QCOMPARE(downloads.data(downloads.index(0), role).toBool(), update);
    QCOMPARE(downloads.updateCount(), int(update));
    downloads.setView(MapDownloads::Updates);
    QCOMPARE(downloads.rowCount(), int(update));
    downloads.setFilter(QStringLiteral("elsewhere"));
    QCOMPARE(downloads.rowCount(), 0);
    QCOMPARE(downloads.updateCount(), int(update));
}

void MapDownloadsTest::matchingBackupSuppressesUpdate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("backup")));
    const auto active = directory.filePath(fileName);
    const auto backup = directory.filePath(QStringLiteral("backup/") + fileName);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(active, mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(backup, mapBytes));
    QFile backupFile(backup);
    QVERIFY(backupFile.open(QIODevice::ReadOnly));
    QVERIFY(backupFile.setFileTime(QDateTime::fromMSecsSinceEpoch(mapTimestamp, QTimeZone::UTC),
                                   QFileDevice::FileModificationTime));
    backupFile.close();
    QVERIFY(writeFile(indexPath, catalog()));

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.updateCount(), 0);

    QVERIFY(QFile::remove(backup));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(downloads.updateCount(), 1);
    QVERIFY(QFile::exists(active));

    QVERIFY(QFile::rename(active, backup));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(downloads.updateCount(), 1);
}

void MapDownloadsTest::countsActiveNetworkCatalogUpdates()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto active = directory.filePath(fileName);
    const auto backup = directory.filePath(QStringLiteral("backup/") + fileName);
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("backup")));
    const auto body = catalog();
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    int responses = 0;
    bool fail = false;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket, replied = false]() mutable {
            if (replied)
                return;
            replied = true;
            socket->readAll();
            const QByteArray response = fail
                ? QByteArray("HTTP/1.1 503 Catalog unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
                : "HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                    + "\r\nConnection: close\r\n\r\n" + body;
            if (socket->write(response) == response.size())
                ++responses;
            socket->disconnectFromHost();
        });
    });
    const QUrl url(QStringLiteral("http://127.0.0.1:%1/index").arg(server.serverPort()));
    MapDownloads downloads(directory.path(), url, {});
    const auto refreshAndWait = [&] {
        const int previousResponses = responses;
        downloads.refresh();
        return QTest::qWaitFor([&] {
            return responses > previousResponses && downloads.activity().isEmpty();
        });
    };
    QCOMPARE(downloads.drawerUpdateCount(), 0);
    QVERIFY(refreshAndWait());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.drawerUpdateCount(), 0);
    QVERIFY(writeFile(active, mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(backup, mapBytes));
    QFile backupFile(backup);
    QVERIFY(backupFile.open(QIODevice::ReadOnly));
    QVERIFY(backupFile.setFileTime(QDateTime::fromMSecsSinceEpoch(mapTimestamp, QTimeZone::UTC),
                                   QFileDevice::FileModificationTime));
    backupFile.close();
    QVERIFY(refreshAndWait());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.drawerUpdateCount(), 0);

    QVERIFY(QFile::remove(backup));
    QVERIFY(refreshAndWait());
    QCOMPARE(downloads.drawerUpdateCount(), 1);
    QCOMPARE(downloads.updateCount(), 1);
    fail = true;
    QVERIFY(refreshAndWait());
    QVERIFY2(downloads.error().contains(QStringLiteral("Catalog unavailable")), qPrintable(downloads.error()));
    QCOMPARE(downloads.drawerUpdateCount(), 0);
    QCOMPARE(downloads.updateCount(), 1);

    fail = false;
    QVERIFY(refreshAndWait());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.drawerUpdateCount(), 1);
    QCOMPARE(downloads.updateCount(), 1);

    QVERIFY(QFile::rename(active, backup));
    fail = false;
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.drawerUpdateCount(), 0);
    QCOMPARE(downloads.updateCount(), 1);
}

void MapDownloadsTest::excludesLocalCatalogUpdatesFromDrawer()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto active = directory.filePath(fileName);
    QVERIFY(writeFile(active, mapWithDate(mapTimestamp - 60000)));
    const auto body = catalog();
    const auto localIndex = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(localIndex, body));
    MapDownloads local(directory.path(), QUrl::fromLocalFile(localIndex), {});
    local.refresh();
    QTRY_VERIFY(local.activity().isEmpty());
    QCOMPARE(local.updateCount(), 1);
    QCOMPARE(local.drawerUpdateCount(), 0);
}

void MapDownloadsTest::recoversFromMalformedCatalogRefresh()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.setRegions({});
    const auto refresh = [&](const QByteArray &entry) {
        const auto xml = "<osmand_regions>" + entry + "</osmand_regions>";
        const auto archive = archiveBytes("index.xml", xml, true);
        if (archive.isEmpty() || !writeFile(indexPath, archive))
            return false;
        downloads.refresh();
        return !downloads.activity().isEmpty() && QTest::qWaitFor([&] { return downloads.activity().isEmpty(); });
    };
    const int fileNameRole = downloads.roleNames().key("fileName", -1);
    QVERIFY(fileNameRole >= 0);
    const auto firstFile = [&] { return downloads.data(downloads.index(0), fileNameRole).toString(); };

    QVERIFY(refresh("<region type=\"map\" name=\"A_2.obf.zip\"/>"));
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(firstFile(), QStringLiteral("A.obf"));

    // The archive is valid, but the region element is not closed.
    QVERIFY(refresh("<region type=\"map\" name=\"Broken_2.obf.zip\">"));
    QVERIFY(!downloads.error().isEmpty());
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(firstFile(), QStringLiteral("A.obf"));

    QVERIFY(refresh("<region type=\"map\" name=\"B_2.obf.zip\"/>"));
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(firstFile(), QStringLiteral("B.obf"));
}

void MapDownloadsTest::countsAuxiliaryMapUpdatesInDrawer()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto body = archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\">"
        "<region type=\"road_map\" name=\"Monaco_europe_2.road.obf.zip\" timestamp=\""
        + QByteArray::number(mapTimestamp) + "\"/>"
        "<wiki type=\"wikimap\" name=\"Monaco_europe_2.wiki.obf.zip\" timestamp=\""
        + QByteArray::number(mapTimestamp) + "\"/>"
        "</osmand_regions>", true);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [socket, body] {
            socket->readAll();
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                          + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });

    MapDownloads downloads(directory.path(),
        QUrl(QStringLiteral("http://127.0.0.1:%1/index").arg(server.serverPort())), {});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.drawerUpdateCount(), 0);

    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.road.obf")),
                      mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.wiki.obf")),
                      mapWithDate(mapTimestamp - 60000)));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.updateCount(), 2);
    QCOMPARE(downloads.drawerUpdateCount(), 2);
}

void MapDownloadsTest::replacesMapAndClearsUpdate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(path, oldMap));
    QVERIFY(writeFile(indexPath, catalog(zip.size())));
    QVERIFY(writeFile(zipPath, zip));

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 1);
    downloads.setView(MapDownloads::Updates);
    downloads.download(archiveName);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.updateCount(), 0);
    QCOMPARE(downloads.rowCount(), 0);
    QCOMPARE(installed.size(), 1);
    QCOMPARE(installed.takeFirst().at(0).toUrl(), QUrl::fromLocalFile(path));
    QFile map(path);
    QVERIFY(map.open(QIODevice::ReadOnly));
    QCOMPARE(map.readAll(), mapBytes);
    QCOMPARE(map.fileTime(QFileDevice::FileModificationTime).toMSecsSinceEpoch(), mapTimestamp);
}

void MapDownloadsTest::identifiesWikipediaArticleUpdate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("Monaco_europe.wiki.obf"));
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><wiki type=\"wikimap\" name=\"Monaco_europe_2.wiki.obf.zip\" timestamp=\""
        + QByteArray::number(mapTimestamp) + "\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    const auto point = OsmAnd::Utilities::convertLatLonTo31({48.0, 2.0});
    const int x = point.x, y = point.y;
    downloads.setRegions({{QStringLiteral("monaco"), {}, QStringLiteral("Monaco"),
                           QStringLiteral("Monaco_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                             {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}});
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 1);
    downloads.selectWikipediaAt(QPointF(2.0, 48.0), {});
    QCOMPARE(downloads.rowCount(), 1);
    QVERIFY(downloads.data(downloads.index(0), downloads.roleNames().key("updateAvailable")).toBool());
}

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
