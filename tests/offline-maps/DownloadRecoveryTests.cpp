#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <utility>

namespace {
using namespace MapDownloadFixtures;
using OfflineMapsTestFixtures::archiveName;
using OfflineMapsTestFixtures::catalog;
using OfflineMapsTestFixtures::fileName;
using OfflineMapsTestFixtures::mapBytes;
using OfflineMapsTestFixtures::mapTimestamp;

class UnavailableSettingsDirectory {
public:
    explicit UnavailableSettingsDirectory(QString root)
        : m_root(std::move(root)), m_directory(QDir(m_root).filePath(QStringLiteral("settings"))),
          m_saved(QDir(m_root).filePath(QStringLiteral("settings-saved")))
    {
    }

    bool replaceWithFile()
    {
        if (!QDir(m_root).rename(QStringLiteral("settings"), QStringLiteral("settings-saved")))
            return false;
        m_replaced = true;
        QFile replacement(m_directory);
        if (!replacement.open(QIODevice::WriteOnly) || replacement.write("unavailable") != 11)
            return false;
        replacement.close();
        return true;
    }

    QString savedSettingsPath() const
    {
        return QDir(m_saved).filePath(QStringLiteral("settings.ini"));
    }

    bool restoreDirectory()
    {
        if (!m_replaced)
            return true;
        if (!QFile::remove(m_directory)
            || !QDir(m_root).rename(QStringLiteral("settings-saved"), QStringLiteral("settings")))
            return false;
        m_replaced = false;
        return true;
    }

    ~UnavailableSettingsDirectory()
    {
        if (m_replaced)
            restoreDirectory();
    }

private:
    QString m_root;
    QString m_directory;
    QString m_saved;
    bool m_replaced = false;
};

MapDownloads::PluginCatalog voiceCatalog(const QString &owner, quint16 port)
{
    MapCatalog::Entry entry;
    entry.archiveName = entry.fileName = QStringLiteral("en_0.voice.zip");
    entry.type = MapCatalog::Type::Voice;
    entry.regionId = QStringLiteral("plugin:") + owner + QStringLiteral("/region");
    entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(port).arg(owner));
    return {{}, {entry}};
}
}

void MapDownloadsTest::rejectsAmbiguousManualDownload_data()
{
    QTest::addColumn<bool>("sharedOwner");
    QTest::newRow("distinct-owners") << false;
    QTest::newRow("same-owner") << true;
}

void MapDownloadsTest::rejectsAmbiguousManualDownload()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
    const auto source = directory.filePath(QStringLiteral("source.gpx"));
    QVERIFY(writeFile(source, gpx));
    const auto id = QStringLiteral("shared.gpx");
    MapCatalog::Entry entry;
    entry.title = QStringLiteral("First");
    entry.fileName = id;
    entry.type = MapCatalog::Type::Gpx;
    entry.regionId = QStringLiteral("plugin:first/region");
    entry.sourceUrl = QUrl::fromLocalFile(source);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const QStringList recovery{id, QStringLiteral("other.gpx")};
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), recovery);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setPluginCatalog(QStringLiteral("first"), {{}, {entry}});
    QCOMPARE(downloads.itemDetails(id).value(QStringLiteral("title")).toString(), entry.title);
    auto other = entry;
    other.title = QStringLiteral("Second");
    other.regionId = QStringLiteral("plugin:second/region");
    QFETCH(bool, sharedOwner);
    if (sharedOwner) {
        other.regionId = entry.regionId;
        downloads.setPluginCatalog(QStringLiteral("first"), {{}, {entry, other}});
    } else {
        downloads.setPluginCatalog(QStringLiteral("second"), {{}, {other}});
    }
    QVERIFY(downloads.itemDetails(id).isEmpty());
    downloads.download(id);
    QVERIFY(downloads.error().contains(QStringLiteral("multiple catalog items")));
    QVERIFY(downloads.activity().isEmpty());
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), recovery);
    QVERIFY(!downloads.retryRecoverableDownload());
    QCOMPARE(downloads.recoverableDownload(), id);
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), recovery);
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("tracks/") + id)));
    if (sharedOwner) {
        downloads.setPluginCatalog(QStringLiteral("first"), {{}, {entry}});
        QCOMPARE(downloads.itemDetails(id).value(QStringLiteral("title")).toString(), entry.title);
    } else {
        downloads.setPluginCatalog(QStringLiteral("first"), {});
        QCOMPARE(downloads.itemDetails(id).value(QStringLiteral("title")).toString(), other.title);
        downloads.setPluginCatalog(QStringLiteral("first"), {{}, {entry}});
        QVERIFY(downloads.itemDetails(id).isEmpty());
        downloads.setPluginCatalog(QStringLiteral("second"), {});
        QCOMPARE(downloads.itemDetails(id).value(QStringLiteral("title")).toString(), entry.title);
    }
    downloads.download(id);
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(downloads.activity().isEmpty());
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), recovery);
    downloads.discardRecoverableDownload();
    QCOMPARE(downloads.recoverableDownload(), QStringLiteral("other.gpx"));
    downloads.download(id);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("tracks/") + id));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), gpx);
}

namespace {
struct UnavailableDownloadServer
{
    QList<QByteArray> requests;
    QTcpServer server;

    UnavailableDownloadServer()
    {
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                if (!socket->canReadLine())
                    return;
                requests.append(socket->readLine().trimmed());
                socket->readAll();
                socket->write("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                socket->disconnectFromHost();
            });
        });
    }
};
}

void MapDownloadsTest::retryKeepsOriginalPluginVoiceOwner()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    UnavailableDownloadServer failure;
    QVERIFY(failure.server.listen(QHostAddress::LocalHost));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto id = QStringLiteral("en_0.voice.zip");
    const auto tail = QStringLiteral("later.obf.zip");
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
        downloads.setSettings(settings);
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setPluginCatalog(QStringLiteral("a"), voiceCatalog(QStringLiteral("a"), failure.server.serverPort()));
        downloads.download(id);
        QTRY_COMPARE(failure.requests.size(), 1);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{id, tail});
        downloads.setPluginCatalog(QStringLiteral("a"), {});
        downloads.setPluginCatalog(QStringLiteral("b"), voiceCatalog(QStringLiteral("b"), failure.server.serverPort()));
        QVERIFY(!downloads.retryRecoverableDownload());
        downloads.download(id);
        QVERIFY(downloads.activity().isEmpty());
        QCOMPARE(failure.requests.size(), 1);
        QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), (QStringList{id, tail}));
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
        downloads.setSettings(settings);
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setPluginCatalog(QStringLiteral("b"), voiceCatalog(QStringLiteral("b"), failure.server.serverPort()));
        QVERIFY(!downloads.retryRecoverableDownload());
        QCOMPARE(failure.requests.size(), 1);
        QCOMPARE(downloads.recoverableDownload(), id);
        QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), (QStringList{id, tail}));
        downloads.setPluginCatalog(QStringLiteral("b"), {});
        downloads.setPluginCatalog(QStringLiteral("a"), voiceCatalog(QStringLiteral("a"), failure.server.serverPort()));
        QVERIFY(downloads.retryRecoverableDownload());
        QTRY_COMPARE(failure.requests.size(), 2);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QCOMPARE(failure.requests.at(0), QByteArray("GET /a HTTP/1.1"));
        QCOMPARE(failure.requests.at(1), QByteArray("GET /a HTTP/1.1"));
        QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), (QStringList{id, tail}));
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("maps/en_0.voice.zip"))));
        downloads.discardRecoverableDownload();
        QCOMPARE(downloads.recoverableDownload(), tail);
        QVERIFY(!settings.value(QStringLiteral("downloads/recoverableCatalogOwners")).toMap().contains(id));
    }
}

void MapDownloadsTest::retryRejectsChangedPluginSourceAfterRestart()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    UnavailableDownloadServer failure;
    QVERIFY(failure.server.listen(QHostAddress::LocalHost));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto id = QStringLiteral("en_0.voice.zip");
    auto original = voiceCatalog(QStringLiteral("a"), failure.server.serverPort());
    original.entries[0].sourceUrl.setQuery(QStringLiteral("token=secret-original"));
    auto changed = original;
    changed.entries[0].sourceUrl.setQuery(QStringLiteral("token=secret-changed"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
        downloads.setSettings(settings);
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setPluginCatalog(QStringLiteral("a"), original);
        downloads.download(id);
        QTRY_COMPARE(failure.requests.size(), 1);
        QTRY_VERIFY(downloads.activity().isEmpty());
        settings.sync();
        QFile file(settingsPath);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto persisted = file.readAll();
        QVERIFY(!persisted.contains("secret-original"));
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
        downloads.setSettings(settings);
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setPluginCatalog(QStringLiteral("a"), changed);
        QVERIFY(!downloads.retryRecoverableDownload());
        downloads.download(id);
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(downloads.activity().isEmpty());
        QCOMPARE(failure.requests.size(), 1);
        QCOMPARE(downloads.recoverableDownload(), id);
        downloads.setPluginCatalog(QStringLiteral("a"), original);
        QVERIFY(downloads.retryRecoverableDownload());
        QTRY_COMPARE(failure.requests.size(), 2);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QCOMPARE(failure.requests.at(0), QByteArray("GET /a?token=secret-original HTTP/1.1"));
        QCOMPARE(failure.requests.at(1), failure.requests.at(0));
        downloads.discardRecoverableDownload();
        QVERIFY(downloads.recoverableDownload().isEmpty());
        downloads.setPluginCatalog(QStringLiteral("a"), changed);
        downloads.download(id);
        QTRY_COMPARE(failure.requests.size(), 3);
        QCOMPARE(failure.requests.at(2), QByteArray("GET /a?token=secret-changed HTTP/1.1"));
    }
}

void MapDownloadsTest::retryRejectsChangedPluginSourceDuringMeteredPrompt()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto id = QStringLiteral("en_0.voice.zip");
    const auto original = voiceCatalog(QStringLiteral("a"), server.serverPort());
    auto changed = original;
    changed.entries[0].sourceUrl.setPath(QStringLiteral("/replacement"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setPluginCatalog(QStringLiteral("a"), original);
    downloads.download(id);
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    socket->write("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    socket->disconnectFromHost();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.setMeteredConnectionProvider([] { return true; });
    QSignalSpy prompt(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    QVERIFY(downloads.retryRecoverableDownload());
    QCOMPARE(prompt.size(), 1);
    downloads.setPluginCatalog(QStringLiteral("a"), changed);
    downloads.confirmMeteredDownload(presentations.metered, true);
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(!server.hasPendingConnections());
    QVERIFY(!downloads.retryRecoverableDownload());
    QVERIFY(!server.hasPendingConnections());
    QCOMPARE(downloads.recoverableDownload(), id);
}

void MapDownloadsTest::retryRejectsLegacyPluginVoice()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto id = QStringLiteral("en_0.voice.zip");
    const QStringList queue{id, QStringLiteral("later.obf.zip")};
    const QVariantMap owners{{QStringLiteral("later.obf.zip"), QStringLiteral("official")}};
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), queue);
    settings.setValue(QStringLiteral("downloads/recoverableCatalogOwners"), owners);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setPluginCatalog(QStringLiteral("b"), voiceCatalog(QStringLiteral("b"), server.serverPort()));
    QVERIFY(!downloads.retryRecoverableDownload());
    QVERIFY(!server.hasPendingConnections());
    QVERIFY(downloads.activity().isEmpty());
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), queue);
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogOwners")).toMap(), owners);
    QCOMPARE(downloads.recoverableDownload(), id);
    downloads.download(id);
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(!server.hasPendingConnections());
    QVERIFY(downloads.activity().isEmpty());
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), queue);
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogOwners")).toMap(), owners);
    downloads.discardRecoverableDownload();
    downloads.download(id);
    QTRY_VERIFY(server.hasPendingConnections());
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(),
             (QStringList{queue.at(1), id}));
    QVERIFY(settings.value(QStringLiteral("downloads/recoverableCatalogOwners")).toMap().value(id).toString()
                .startsWith(QStringLiteral("plugin-v1:")));
}

void MapDownloadsTest::retryRejectsLegacyPluginNamespace()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto id = QStringLiteral("plugin-0123456789abcdef01234567-map.gpx");
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"gpx\" name=\"plugin-0123456789abcdef01234567-map.gpx\"/></osmand_regions>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{id});
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath));
    downloads.setSettings(settings);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.itemDetails(id).isEmpty());
    QVERIFY(!downloads.retryRecoverableDownload());
    QCOMPARE(downloads.recoverableDownload(), id);
    QVERIFY(downloads.activity().isEmpty());
}

void MapDownloadsTest::migratesLegacyDownloadRecovery()
{
    QTemporaryDir directory;
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(QStringLiteral("downloads/recoverableCatalogId"), archiveName);
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path());
        downloads.setSettings(settings);
        QCOMPARE(downloads.recoverableDownload(), archiveName);
        downloads.discardRecoverableDownload();
        QVERIFY(downloads.recoverableDownload().isEmpty());
    }
    QSettings settings(settingsPath, QSettings::IniFormat);
    QVERIFY(!settings.contains(QStringLiteral("downloads/recoverableCatalogId")));
    QVERIFY(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList().isEmpty());
}

void MapDownloadsTest::retainsMultipleFailedDownloadsAcrossRestart()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(zipPath, zip));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\">"
        "<region type=\"map\" name=\"Monaco_europe_2.obf.zip\" contentSize=\""
        + QByteArray::number(mapBytes.size()) + "\" containerSize=\"" + QByteArray::number(zip.size()) + "\"/>"
        "<region type=\"map\" name=\"France_2.obf.zip\" contentSize=\"100\" containerSize=\"100\"/>"
        "</osmand_regions>", true)));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
        downloads.setSettings(settings);
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(0); });
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.download(archiveName);
        QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
        downloads.download(QStringLiteral("France_2.obf.zip"));
        QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
        QCOMPARE(downloads.recoverableDownload(), archiveName);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
        downloads.setSettings(settings);
        QCOMPARE(downloads.recoverableDownload(), archiveName);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(20 * 1024 * 1024); });
        QVERIFY(downloads.retryRecoverableDownload());
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(downloads.recoverableDownload(), QStringLiteral("France_2.obf.zip"));
        downloads.discardRecoverableDownload();
        QVERIFY(downloads.recoverableDownload().isEmpty());
    }
}

void MapDownloadsTest::specializedResourcePreflightAndRetry()
{
    QTemporaryDir directory;
    const auto zip = archiveBytes("Monaco_europe_2.wiki.obf", mapBytes, false);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(QStringLiteral("wiki.zip"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><wiki type=\"wikimap\" name=\"Monaco_europe_2.wiki.obf.zip\" contentSize=\""
        + QByteArray::number(mapBytes.size()) + "\" containerSize=\"" + QByteArray::number(zip.size())
        + "\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archivePath, zip));
    const auto target = directory.filePath(QStringLiteral("Monaco_europe.wiki.obf"));
    QVERIFY(writeFile(target, "previous"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
    downloads.setSettings(settings);
    downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(zip.size() + mapBytes.size() - 1); });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    const auto id = QStringLiteral("Monaco_europe_2.wiki.obf.zip");
    downloads.download(id);
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QCOMPARE(downloads.recoverableDownload(), id);
    QFile old(target);
    QVERIFY(old.open(QIODevice::ReadOnly));
    QCOMPARE(old.readAll(), QByteArray("previous"));
    old.close();
    downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(zip.size() + mapBytes.size()); });
    QVERIFY(downloads.retryRecoverableDownload());
    downloads.confirmLowSpaceDownload(presentations.lowSpace, true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(downloads.recoverableDownload().isEmpty());
    QVERIFY(old.open(QIODevice::ReadOnly));
    QCOMPARE(old.readAll(), mapBytes);
}

void MapDownloadsTest::reportsRecoveryDiscardSettingsFailure()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("settings"))));
    const auto settingsPath = directory.filePath(QStringLiteral("settings/settings.ini"));
    QSettings settings(settingsPath, QSettings::IniFormat);
    const auto idsKey = QStringLiteral("downloads/recoverableCatalogIds");
    const auto legacyKey = QStringLiteral("downloads/recoverableCatalogId");
    settings.setValue(legacyKey, archiveName);
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    MapDownloads downloads(directory.path());
    downloads.setSettings(settings);

    UnavailableSettingsDirectory unavailable(directory.path());
    QVERIFY(unavailable.replaceWithFile());
    downloads.discardRecoverableDownload();

    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(downloads.error().contains(QStringLiteral("recovery state")));
    QCOMPARE(downloads.recoverableDownload(), archiveName);
    QCOMPARE(settings.status(), QSettings::AccessError);
    QVERIFY(!settings.contains(idsKey));
    QVERIFY(settings.contains(legacyKey));
    QCOMPARE(settings.value(legacyKey).toString(), archiveName);
    {
        QSettings persisted(unavailable.savedSettingsPath(), QSettings::IniFormat);
        QVERIFY(!persisted.contains(idsKey));
        QCOMPARE(persisted.value(legacyKey).toString(), archiveName);
    }

    QVERIFY(unavailable.restoreDirectory());
    downloads.discardRecoverableDownload();
    QVERIFY(downloads.error().isEmpty());
    QVERIFY(downloads.recoverableDownload().isEmpty());
    QVERIFY(!settings.contains(legacyKey));
    QVERIFY(settings.contains(idsKey));
    QCOMPARE(settings.value(idsKey).toStringList(), QStringList{});
    QSettings persisted(settingsPath, QSettings::IniFormat);
    QVERIFY(!persisted.contains(legacyKey));
    QVERIFY(persisted.contains(idsKey));
    QCOMPARE(persisted.value(idsKey).toStringList(), QStringList{});
}

void MapDownloadsTest::recoveryRetryPreservesNotificationAndErrorOrdering()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, catalog(1, mapTimestamp, mapBytes.size())));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/recoverableCatalogId"), QStringLiteral("missing.obf.zip"));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(indexPath));
    downloads.setSettings(settings);
    QVERIFY(!downloads.retryRecoverableDownload());
    const auto unavailable = downloads.error();
    QVERIFY(!unavailable.isEmpty());
    QSignalSpy changed(&downloads, &MapDownloads::stateChanged);
    downloads.download(QStringLiteral("missing.obf.zip"));
    QCOMPARE(downloads.error(), unavailable);
    QCOMPARE(changed.size(), 0);

    QStringList observedActivities;
    connect(&downloads, &MapDownloads::stateChanged, &downloads, [&] {
        observedActivities.append(downloads.activity());
    });
    downloads.refresh();
    QVERIFY(!downloads.activity().isEmpty());
    QCOMPARE(changed.size(), 1);
    QCOMPARE(observedActivities.size(), 1);
    QCOMPARE(observedActivities.constFirst(), downloads.activity());
    QVERIFY(downloads.error().isEmpty());
    QVERIFY(!downloads.retryRecoverableDownload());
    QVERIFY(downloads.error().isEmpty());
    QCOMPARE(changed.size(), 1);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.retryRecoverableDownload());
    QCOMPARE(downloads.error(), unavailable);
}

void MapDownloadsTest::retriesRecoveryAfterSettingsDirectoryReturns()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    QVERIFY(writeFile(indexPath, catalog(zip.size(), mapTimestamp, mapBytes.size())));
    QVERIFY(writeFile(zipPath, zip));
    QSettings settings(directory.filePath(QStringLiteral("settings/settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/recoverableCatalogId"), archiveName);
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
    downloads.setSettings(settings);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy finished(&downloads, &MapDownloads::transferFinished);
    {
        UnavailableSettingsDirectory unavailable(directory.path());
        QVERIFY(unavailable.replaceWithFile());
        QVERIFY(!downloads.retryRecoverableDownload());
        QCOMPARE(settings.status(), QSettings::AccessError);
        QCOMPARE(downloads.recoverableDownload(), archiveName);
        QVERIFY(finished.isEmpty());
    }

    QVERIFY(downloads.retryRecoverableDownload());
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(finished.constFirst().constFirst().toString().isEmpty());
    QVERIFY(downloads.recoverableDownload().isEmpty());
    const auto copy = directory.filePath(QStringLiteral("after-retry.ini"));
    QVERIFY(QFile::copy(settings.fileName(), copy));
    QSettings persisted(copy, QSettings::IniFormat);
    QVERIFY(!persisted.contains(QStringLiteral("downloads/recoverableCatalogId")));
    QVERIFY(persisted.contains(QStringLiteral("downloads/recoverableCatalogIds")));
    QVERIFY(persisted.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList().isEmpty());
    QFile installed(directory.filePath(fileName));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), mapBytes);
}

void MapDownloadsTest::successfulRecoveryInstallStaysSuccessfulWhenCleanupSyncFails()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    QVERIFY(writeFile(indexPath, catalog(zip.size(), mapTimestamp, mapBytes.size())));
    QVERIFY(writeFile(zipPath, zip));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("settings"))));
    const auto settingsPath = directory.filePath(QStringLiteral("settings/settings.ini"));
    QSettings settings(settingsPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{archiveName});
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
    downloads.setSettings(settings);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());

    UnavailableSettingsDirectory unavailable(directory.path());
    bool settingsDirectoryDisplaced = false;
    connect(&downloads, &MapDownloads::stateChanged, &downloads, [&] {
        if (!downloads.activity().isEmpty() && !settingsDirectoryDisplaced)
            settingsDirectoryDisplaced = unavailable.replaceWithFile();
    });
    QSignalSpy transferFinished(&downloads, &MapDownloads::transferFinished);
    QTest::ignoreMessage(QtWarningMsg, "Could not save download recovery state.");
    QVERIFY(downloads.retryRecoverableDownload());
    QTRY_VERIFY(downloads.activity().isEmpty());

    QVERIFY(settingsDirectoryDisplaced);
    QCOMPARE(settings.status(), QSettings::AccessError);
    QCOMPARE(transferFinished.size(), 1);
    QCOMPARE(transferFinished.constFirst().constFirst().toString(), QString());
    QVERIFY(downloads.error().isEmpty());
    QFile installed(directory.filePath(fileName));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), mapBytes);
}

void MapDownloadsTest::failedPartialDownloadAndCancellation()
{
    QTemporaryDir directory;
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(QStringLiteral("partial.zip"));
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(indexPath, catalog(zip.size(), mapTimestamp, mapBytes.size())));
    QVERIFY(writeFile(archivePath, zip.left(zip.size() / 2)));
    QVERIFY(writeFile(directory.filePath(fileName), "previous"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
        downloads.setSettings(settings);
        QSignalSpy transferFinished(&downloads, &MapDownloads::transferFinished);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.download(archiveName);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(transferFinished.size(), 1);
        QCOMPARE(transferFinished.constFirst().constFirst().toString(), downloads.error());
        QCOMPARE(downloads.recoverableDownload(), archiveName);
        QFile old(directory.filePath(fileName));
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("previous"));
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(writeFile(archivePath, zip));
        QSignalSpy transferFinished(&downloads, &MapDownloads::transferFinished);
        QVERIFY(downloads.retryRecoverableDownload());
        downloads.cancel();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(transferFinished.isEmpty());
        QVERIFY(downloads.recoverableDownload().isEmpty());
        QFile old(directory.filePath(fileName));
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("previous"));
    }
}

void MapDownloadsTest::retriesNetworkFailureAfterRestart()
{
    QTemporaryDir directory;
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, catalog(zip.size(), mapTimestamp, mapBytes.size())));
    QVERIFY(writeFile(directory.filePath(fileName), "previous"));
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    bool fail = true;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            socket->readAll();
            if (fail)
                socket->write("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            else
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(zip.size())
                              + "\r\nConnection: close\r\n\r\n" + zip);
            socket->disconnectFromHost();
        });
    });
    const QUrl endpoint(QStringLiteral("http://127.0.0.1:%1/download").arg(server.serverPort()));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), endpoint);
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.download(archiveName);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(downloads.recoverableDownload(), archiveName);
    }
    fail = false;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), endpoint);
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(downloads.retryRecoverableDownload());
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QVERIFY(downloads.recoverableDownload().isEmpty());
        QFile installed(directory.filePath(fileName));
        QVERIFY(installed.open(QIODevice::ReadOnly));
        QCOMPARE(installed.readAll(), mapBytes);
    }
}
