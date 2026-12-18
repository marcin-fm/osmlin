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
    downloads.confirmLowSpaceDownload(true);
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
