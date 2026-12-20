#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

using OfflineMapsTestFixtures::mapBytes;
using OfflineMapsTestFixtures::mapTimestamp;
using OfflineMapsTestFixtures::mapWithDate;
using MapDownloadFixtures::archiveBytes;
using MapDownloadFixtures::writeFile;

void MapDownloadsTest::transferReentryAndDeferredDestruction()
{
    // Cancel synchronously from the first downloading notification. No server
    // response is needed: abort may finish the reply inside cancel().
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        MapCatalog::Entry entry;
        entry.fileName = QStringLiteral("cancel.gpx");
        entry.title = QStringLiteral("Cancel");
        entry.type = MapCatalog::Type::Gpx;
        entry.regionId = QStringLiteral("plugin:owner/cancel");
        entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/cancel").arg(server.serverPort()));
        MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
        QSignalSpy finished(&downloads, &MapDownloads::transferFinished);
        QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
        QStringList events;
        bool cancelled = false;
        connect(&downloads, &MapDownloads::stateChanged, &downloads, [&] {
            events.append(downloads.activity().isEmpty() ? QStringLiteral("idle") : QStringLiteral("active"));
            if (!cancelled && !downloads.activity().isEmpty()) {
                cancelled = true;
                downloads.cancel();
            }
        });
        downloads.download(entry.catalogId());
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(cancelled);
        qInfo() << "synchronous cancel notifications:" << events;
        QCOMPARE(events, QStringList({QStringLiteral("active"), QStringLiteral("active"), QStringLiteral("idle")}));
        QVERIFY(finished.isEmpty());
        QVERIFY(installed.isEmpty());
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("tracks/cancel.gpx"))));
        QCOMPARE(QDir(directory.filePath(QStringLiteral("tracks"))).entryList(
                     {QStringLiteral(".map-*")}, QDir::Files | QDir::Hidden).size(), 0);
    }

    // Cancel after the first commit, from mapInstalled. The committed control
    // refuses cancellation; the second queued map is still requested.
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto maps = directory.filePath(QStringLiteral("maps"));
        QVERIFY(QDir().mkpath(maps));
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        MapDownloads::PluginCatalog catalog;
        for (const auto &name : {QStringLiteral("first.obf"), QStringLiteral("second.obf")}) {
            QVERIFY(writeFile(QDir(maps).filePath(name), mapWithDate(mapTimestamp - 60000)));
            MapCatalog::Entry entry;
            entry.title = name;
            entry.fileName = name;
            entry.archiveName = name;
            entry.timestamp = mapTimestamp;
            entry.type = MapCatalog::Type::Standard;
            entry.regionId = QStringLiteral("plugin:owner/") + name;
            entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(server.serverPort()).arg(name));
            catalog.entries.append(entry);
        }
        MapDownloads downloads(maps);
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
        downloads.setPluginCatalog(QStringLiteral("owner"), catalog);
        QCOMPARE(downloads.updateCount(), 2);
        QStringList events;
        connect(&downloads, &MapDownloads::mapInstalled, &downloads, [&](const QUrl &path) {
            events.append(QFileInfo(path.toLocalFile()).fileName());
            if (events.size() == 1)
                downloads.cancel();
        });
        connect(&downloads, &MapDownloads::transferFinished, &downloads, [&](const QString &) {
            events.append(QStringLiteral("finished"));
        });
        downloads.updateAll();
        QTRY_VERIFY(server.hasPendingConnections());
        auto *first = server.nextPendingConnection();
        QTRY_VERIFY(first->canReadLine());
        QCOMPARE(first->readLine().trimmed(), QByteArrayLiteral("GET /first.obf HTTP/1.1"));
        first->readAll();
        const auto body = archiveBytes("first.obf", mapBytes, false);
        first->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                     + "\r\nConnection: close\r\n\r\n" + body);
        first->disconnectFromHost();
        QTRY_VERIFY(server.hasPendingConnections());
        auto *second = server.nextPendingConnection();
        QTRY_VERIFY(second->canReadLine());
        QCOMPARE(second->readLine().trimmed(), QByteArrayLiteral("GET /second.obf HTTP/1.1"));
        QCOMPARE(events, QStringList({QStringLiteral("first.obf")}));
        QVERIFY(!downloads.activity().isEmpty());
        QCOMPARE(MapCatalog::installedTimestamp(QDir(maps).filePath(QStringLiteral("first.obf"))), mapTimestamp);
        QCOMPARE(MapCatalog::installedTimestamp(QDir(maps).filePath(QStringLiteral("second.obf"))), mapTimestamp - 60000);
        downloads.cancel();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QCOMPARE(events, QStringList({QStringLiteral("first.obf")}));
        QCOMPARE(QDir(maps).entryList({QStringLiteral(".map-*")}, QDir::Files | QDir::Hidden).size(), 0);
    }

    // Deferred destruction is safe to exercise without deleting the receiver
    // inside its own signal stack. Keep the loopback response pending.
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        MapCatalog::Entry entry;
        entry.fileName = QStringLiteral("pending.gpx");
        entry.title = QStringLiteral("Pending");
        entry.type = MapCatalog::Type::Gpx;
        entry.regionId = QStringLiteral("plugin:owner/pending");
        entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/pending").arg(server.serverPort()));
        QPointer<MapDownloads> downloads = new MapDownloads(directory.filePath(QStringLiteral("maps")));
        downloads->setMeteredConnectionProvider([] { return false; });
        downloads->setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
        downloads->setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
        bool scheduled = false;
        connect(downloads, &MapDownloads::stateChanged, &server, [&] {
            if (!scheduled && downloads && !downloads->activity().isEmpty()) {
                scheduled = true;
                downloads->deleteLater();
            }
        });
        downloads->download(entry.catalogId());
        QVERIFY(scheduled);
        QVERIFY(downloads);
        QVERIFY(!downloads->activity().isEmpty());
        QTRY_VERIFY(downloads.isNull());
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("tracks/pending.gpx"))));
        QCOMPARE(QDir(directory.filePath(QStringLiteral("tracks"))).entryList(
                     {QStringLiteral(".map-*")}, QDir::Files | QDir::Hidden).size(), 0);
    }
}

void MapDownloadsTest::immediateDestructionDuringTransfer()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    MapCatalog::Entry entry;
    entry.fileName = QStringLiteral("immediate.gpx");
    entry.title = QStringLiteral("Immediate");
    entry.type = MapCatalog::Type::Gpx;
    entry.regionId = QStringLiteral("plugin:owner/immediate");
    entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/pending").arg(server.serverPort()));
    QPointer<MapDownloads> downloads = new MapDownloads(directory.filePath(QStringLiteral("maps")));
    downloads->setMeteredConnectionProvider([] { return false; });
    downloads->setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
    downloads->setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
    connect(downloads, &MapDownloads::stateChanged, &server, [&] {
        if (downloads && !downloads->activity().isEmpty())
            delete downloads.data();
    });
    downloads->download(entry.catalogId());
    QVERIFY(downloads.isNull());
    QCOMPARE(QDir(directory.filePath(QStringLiteral("tracks"))).entryList(
                 {QStringLiteral(".map-*")}, QDir::Files | QDir::Hidden).size(), 0);
}

void MapDownloadsTest::startsTransferFromCompletion()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    MapDownloads::PluginCatalog catalog;
    for (const auto &name : {QStringLiteral("first.gpx"), QStringLiteral("second.gpx")}) {
        MapCatalog::Entry entry;
        entry.fileName = name;
        entry.title = name;
        entry.type = MapCatalog::Type::Gpx;
        entry.regionId = QStringLiteral("plugin:owner/") + name;
        entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(server.serverPort()).arg(name));
        catalog.entries.append(entry);
    }
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
    downloads.setPluginCatalog(QStringLiteral("owner"), catalog);
    QSignalSpy completed(&downloads, &MapDownloads::transferFinished);
    connect(&downloads, &MapDownloads::transferFinished, &downloads, [&] {
        if (completed.size() == 1)
            downloads.download(catalog.entries.at(1).catalogId());
    });

    downloads.download(catalog.entries.at(0).catalogId());
    QTRY_VERIFY(server.hasPendingConnections());
    auto *first = server.nextPendingConnection();
    QTRY_VERIFY(first->canReadLine());
    QCOMPARE(first->readLine().trimmed(), QByteArrayLiteral("GET /first.gpx HTTP/1.1"));
    first->write("HTTP/1.1 500 Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    first->disconnectFromHost();
    QTRY_VERIFY(server.hasPendingConnections());
    auto *second = server.nextPendingConnection();
    QTRY_VERIFY(second->canReadLine());
    QCOMPARE(second->readLine().trimmed(), QByteArrayLiteral("GET /second.gpx HTTP/1.1"));
    QCOMPARE(completed.size(), 1);
    QVERIFY(downloads.canCancel());
    QVERIFY(!downloads.activity().isEmpty());
    const QByteArray body("<gpx version=\"1.1\" creator=\"replacement\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
    second->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                  + "\r\nConnection: close\r\n\r\n" + body);
    second->disconnectFromHost();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(completed.size(), 2);
    QFile installed(directory.filePath(QStringLiteral("tracks/second.gpx")));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), body);
    QCOMPARE(QDir(directory.filePath(QStringLiteral("tracks"))).entryList(
                 {QStringLiteral(".map-*")}, QDir::Files | QDir::Hidden).size(), 0);
}
