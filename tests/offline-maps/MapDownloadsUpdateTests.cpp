#include <OsmAndCore/Utilities.h>

#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"
#include "fixtures/MapDownloadFixtures.h"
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
