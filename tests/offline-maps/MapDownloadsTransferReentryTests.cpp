#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"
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

void MapDownloadsTest::transferCancellationCanDestroyOwner()
{
    for (const bool destroy : {false, true}) {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));

        MapCatalog::Entry entry;
        entry.fileName = QStringLiteral("cancel.gpx");
        entry.title = QStringLiteral("Cancel");
        entry.type = MapCatalog::Type::Gpx;
        QPointer<MapTransfer> transfer;
        int finished = 0;
        int completed = 0;
        QString error = QStringLiteral("not called");
        transfer = new MapTransfer({
            [] {}, [] {}, [](qreal) {}, [] {}, {}, {}, [](const MapCatalog::Entry &) {},
            [&](QString result) { ++finished; error = result; },
            [](const MapCatalog::Entry &, quint64) {},
            [&] {
                ++completed;
                if (destroy)
                    delete transfer.data();
            }
        });
        transfer->prepareEntry(entry);
        QVERIFY(transfer->start(QUrl(QStringLiteral("http://127.0.0.1:%1/pending")
                                         .arg(server.serverPort())), entry, directory.path()));
        QTRY_VERIFY(server.hasPendingConnections());
        auto *request = server.nextPendingConnection();
        QVERIFY(request);
        QTRY_VERIFY(request->canReadLine());
        QCOMPARE(request->readLine().trimmed(), QByteArrayLiteral("GET /pending HTTP/1.1"));

        transfer->cancel();
        QCOMPARE(finished, 1);
        QCOMPARE(completed, 1);
        QVERIFY(error.isEmpty());
        QCOMPARE(transfer.isNull(), destroy);
        if (transfer) {
            QVERIFY(transfer->cancelled());
            QVERIFY(!transfer->transferring());
            delete transfer.data();
        }
        QCOMPARE(QDir(directory.path()).entryList({QStringLiteral(".map-*")},
                                                   QDir::Files | QDir::Hidden).size(), 0);
    }
}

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
        QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
        downloads.setSettings(settings);
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
        QSignalSpy finished(&downloads, &MapDownloads::transferFinished);
        QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
        QStringList events;
        bool cancelled = false;
        bool recordedBeforeCancel = false;
        bool discardIgnoredDuringAttempt = false;
        connect(&downloads, &MapDownloads::stateChanged, &downloads, [&] {
            events.append(downloads.activity().isEmpty() ? QStringLiteral("idle") : QStringLiteral("active"));
            if (!cancelled && !downloads.activity().isEmpty()) {
                cancelled = true;
                recordedBeforeCancel = downloads.recoverableDownload() == entry.catalogId();
                downloads.discardRecoverableDownload();
                discardIgnoredDuringAttempt = downloads.recoverableDownload() == entry.catalogId();
                downloads.cancel();
            }
        });
        downloads.download(entry.catalogId());
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(cancelled);
        QVERIFY(recordedBeforeCancel);
        QVERIFY(discardIgnoredDuringAttempt);
        qInfo() << "synchronous cancel notifications:" << events;
        QCOMPARE(events, QStringList({QStringLiteral("active"), QStringLiteral("active"), QStringLiteral("idle")}));
        QVERIFY(finished.isEmpty());
        QVERIFY(downloads.recoverableDownload().isEmpty());
        QSettings reopened(settings.fileName(), QSettings::IniFormat);
        QVERIFY(reopened.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList().isEmpty());
        QVERIFY(reopened.value(QStringLiteral("downloads/recoverableCatalogOwners")).toMap().isEmpty());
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

void MapDownloadsTest::destructionDuringUpdateAllSpaceCheck()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto path = QDir(maps).filePath(QStringLiteral("first.obf"));
    QVERIFY(writeFile(path, mapWithDate(mapTimestamp - 60000)));
    MapCatalog::Entry entry;
    entry.fileName = QStringLiteral("first.obf");
    entry.archiveName = entry.fileName;
    entry.title = entry.fileName;
    entry.timestamp = mapTimestamp;
    entry.type = MapCatalog::Type::Standard;
    entry.regionId = QStringLiteral("plugin:owner/first");
    entry.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("archive")));
    QPointer<MapDownloads> downloads = new MapDownloads(maps);
    downloads->setMeteredConnectionProvider([] { return false; });
    downloads->setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
    QCOMPARE(downloads->updateCount(), 1);
    bool called = false;
    downloads->setAvailableSpaceProvider([&](const QString &) {
        called = true;
        delete downloads.data();
        return qint64(100 * 1024 * 1024);
    });
    downloads->updateAll();
    QVERIFY(called);
    QVERIFY(downloads.isNull());
    QCOMPARE(MapCatalog::installedTimestamp(path), mapTimestamp - 60000);
    QCOMPARE(QDir(maps).entryList({QStringLiteral(".map-*")}, QDir::Files | QDir::Hidden).size(), 0);
}

void MapDownloadsTest::setPluginCatalogStopsAfterCancellationDestruction()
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

    auto *downloads = new MapDownloads(directory.path());
    QPointer<MapDownloads> guard(downloads);
    downloads->setMeteredConnectionProvider([] { return false; });
    downloads->setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
    downloads->setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});

    bool destroyedDuringCancellation = false;
    bool setCatalogCallActive = false;
    bool regionChanged = false;
    connect(downloads, &MapDownloads::stateChanged, downloads, [&] {
        if (setCatalogCallActive && downloads->activity().isEmpty() && !destroyedDuringCancellation) {
            destroyedDuringCancellation = true;
            delete downloads;
        }
    }, Qt::DirectConnection);
    connect(downloads, &MapDownloads::regionChanged, downloads, [&] { regionChanged = true; },
            Qt::DirectConnection);

    downloads->download(entry.catalogId());
    QTRY_VERIFY(server.hasPendingConnections());
    auto *request = server.nextPendingConnection();
    QVERIFY(request);
    QTRY_VERIFY(request->bytesAvailable() > 0);
    request->readAll();

    auto replacement = entry;
    replacement.sourceUrl.setPath(QStringLiteral("/replacement"));
    setCatalogCallActive = true;
    downloads->setPluginCatalog(QStringLiteral("owner"), {{}, {replacement}});
    setCatalogCallActive = false;

    QVERIFY(destroyedDuringCancellation);
    QVERIFY(guard.isNull());
    QVERIFY(!regionChanged);
}

void MapDownloadsTest::setPluginCatalogStopsAfterInventoryNotificationDestruction()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("tracks")));
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("maps")));
    const auto path = directory.filePath(QStringLiteral("tracks/installed.gpx"));
    QVERIFY(writeFile(path, "installed"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    constexpr qint64 installedTime = 1700000000000;
    QVERIFY(file.setFileTime(QDateTime::fromMSecsSinceEpoch(installedTime, QTimeZone::UTC),
                             QFileDevice::FileModificationTime));
    file.close();

    MapCatalog::Entry entry;
    entry.fileName = QStringLiteral("installed.gpx");
    entry.type = MapCatalog::Type::Gpx;
    entry.regionId = QStringLiteral("plugin:owner/region");
    entry.sourceUrl = QUrl(QStringLiteral("https://example.test/installed.gpx"));
    entry.timestamp = installedTime + 120000;

    for (const bool destroy : {false, true}) {
        QObject observer;
        QStringList events;
        auto downloads = std::make_unique<MapDownloads>(directory.filePath(QStringLiteral("maps")));
        QPointer<MapDownloads> guard(downloads.get());
        connect(downloads.get(), &QAbstractItemModel::modelReset, &observer,
                [&] { events.append(QStringLiteral("reset")); }, Qt::DirectConnection);
        connect(downloads.get(), &MapDownloads::updateCountChanged, &observer, [&] {
            events.append(QStringLiteral("updates"));
            if (destroy)
                downloads.reset();
        }, Qt::DirectConnection);
        connect(downloads.get(), &QObject::destroyed, &observer,
                [&] { events.append(QStringLiteral("destroyed")); }, Qt::DirectConnection);
        connect(downloads.get(), &MapDownloads::regionChanged, &observer,
                [&] { events.append(QStringLiteral("region")); }, Qt::DirectConnection);

        downloads->setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
        if (destroy) {
            QVERIFY(guard.isNull());
            QCOMPARE(events, QStringList({QStringLiteral("reset"), QStringLiteral("updates"),
                                          QStringLiteral("destroyed")}));
        } else {
            QVERIFY(!guard.isNull());
            QCOMPARE(downloads->updateCount(), 1);
            QCOMPARE(events, QStringList({QStringLiteral("reset"), QStringLiteral("updates"),
                                          QStringLiteral("region")}));
        }
        downloads.reset();
    }
}

void MapDownloadsTest::setPluginCatalogKeepsNestedReplacementAfterCancellation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));

    MapCatalog::Entry entry;
    entry.fileName = QStringLiteral("cancel.gpx");
    entry.title = QStringLiteral("Original");
    entry.type = MapCatalog::Type::Gpx;
    entry.regionId = QStringLiteral("plugin:owner/cancel");
    entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/original").arg(server.serverPort()));

    MapDownloads downloads(directory.path());
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
    downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
    downloads.download(entry.catalogId());
    QTRY_VERIFY(server.hasPendingConnections());
    auto *request = server.nextPendingConnection();
    QVERIFY(request);
    QTRY_VERIFY(request->bytesAvailable() > 0);
    request->readAll();

    auto outerReplacement = entry;
    outerReplacement.sourceUrl.setPath(QStringLiteral("/outer"));
    outerReplacement.title = QStringLiteral("Outer");
    auto nestedReplacement = entry;
    nestedReplacement.sourceUrl.setPath(QStringLiteral("/nested"));
    nestedReplacement.title = QStringLiteral("Nested");

    bool nested = false;
    int regionChangedCount = 0;
    QStringList titlesAtRegionChanged;
    QObject connectionOwner;
    connect(&downloads, &MapDownloads::stateChanged, &connectionOwner, [&] {
        if (!nested && downloads.activity().isEmpty()) {
            nested = true;
            downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {nestedReplacement}});
        }
    }, Qt::DirectConnection);
    connect(&downloads, &MapDownloads::regionChanged, &connectionOwner, [&] {
        ++regionChangedCount;
        titlesAtRegionChanged.append(
            downloads.itemDetails(entry.catalogId()).value(QStringLiteral("title")).toString());
    }, Qt::DirectConnection);

    downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {outerReplacement}});

    QVERIFY(nested);
    QCOMPARE(regionChangedCount, 1);
    QCOMPARE(titlesAtRegionChanged, QStringList({nestedReplacement.title}));
    QCOMPARE(downloads.itemDetails(entry.catalogId()).value(QStringLiteral("title")).toString(),
             nestedReplacement.title);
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

void MapDownloadsTest::transferCompletionScheduleReentry_data()
{
    QTest::addColumn<bool>("replaceSettings");
    QTest::newRow("replace-settings") << true;
    QTest::newRow("change-preferences") << false;
}

void MapDownloadsTest::transferCompletionScheduleReentry()
{
    QFETCH(bool, replaceSettings);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    const auto patch = liveObf("Monaco_europe", mapTimestamp + 60000);
    const auto compressed = archiveBytes("patch.obf", patch, true);
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates>" + liveIndexEntry("Monaco_europe", "24_01_01",
        compressed.size(), patch.size(), mapTimestamp + 60000) + "</updates>"));
    QSettings first(directory.filePath(QStringLiteral("first.ini")), QSettings::IniFormat);
    QSettings replacement(directory.filePath(QStringLiteral("replacement.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    for (auto *settings : {&first, &replacement}) {
        settings->setValue(QStringLiteral("liveUpdates/enabled"), false);
        settings->setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
    }
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto url = QUrl::fromLocalFile(feed);
    MapDownloads downloads(directory.path(), url,
        QUrl(QStringLiteral("http://127.0.0.1:%1/download").arg(server.serverPort())), url);
    downloads.setSettings(first);
    downloads.setMeteredConnectionProvider([] { return false; });
    QStringList events;
    QList<int> observedRetries;
    connect(&downloads, &MapDownloads::liveUpdateScheduleChanged, this, [&] {
        events.append(QStringLiteral("schedule"));
        observedRetries.append(first.value(key + u"retries").toInt());
        if (events.count(QStringLiteral("schedule")) != 1)
            return;
        if (replaceSettings)
            downloads.setSettings(replacement);
        else
            downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Night, false);
    });
    connect(&downloads, &MapDownloads::transferFinished, this, [&](const QString &) {
        events.append(QStringLiteral("transfer"));
    });
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.updateLive(fileName);
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->canReadLine());
    QVERIFY(socket->readLine().startsWith("GET /download?"));
    socket->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    socket->disconnectFromHost();
    QTRY_VERIFY(events.contains(QStringLiteral("transfer")));
    QCOMPARE(first.value(key + u"retries").toInt(), replaceSettings ? 1 : 0);
    QCOMPARE(observedRetries, replaceSettings ? (QList<int>{1}) : (QList<int>{1, 0}));
    QCOMPARE(replacement.value(key + u"retries").toInt(), 0);
    QCOMPARE(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("frequency")).toInt(),
             int(replaceSettings ? LiveUpdateSchedule::Daily : LiveUpdateSchedule::Weekly));
    QCOMPARE(events, replaceSettings ? (QStringList{QStringLiteral("schedule"), QStringLiteral("transfer")})
                                    : (QStringList{QStringLiteral("schedule"), QStringLiteral("schedule"),
                                                   QStringLiteral("transfer")}));
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(events.count(QStringLiteral("transfer")), 1);
}

void MapDownloadsTest::pendingOneShotSuppressesTransferCompletionCallback()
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
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
    downloads.setPluginCatalog(QStringLiteral("owner"), catalog);
    QStringList events;
    connect(&downloads, &MapDownloads::transferFinished, this, [&](const QString &) {
        events.append(QStringLiteral("transfer"));
        downloads.download(catalog.entries.at(1).catalogId());
    });
    connect(&downloads, &MapDownloads::dueLiveUpdatesFinished, this, [&] {
        events.append(QStringLiteral("one-shot"));
    });
    downloads.download(catalog.entries.at(0).catalogId());
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QTRY_VERIFY(socket->canReadLine());
    QCOMPARE(socket->readLine().trimmed(), QByteArrayLiteral("GET /first.gpx HTTP/1.1"));
    downloads.runDueLiveUpdatesOnce();
    QTest::qWait(50);
    QVERIFY(events.isEmpty());
    QVERIFY(!downloads.activity().isEmpty());
    socket->write("HTTP/1.1 500 Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    socket->disconnectFromHost();
    QTRY_COMPARE(events, (QStringList{QStringLiteral("one-shot")}));
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(!server.hasPendingConnections());
}
