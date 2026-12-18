#include "MapDownloadsTest.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

void MapDownloadsTest::preservesBackedUpVoiceOwner_data()
{
    QTest::addColumn<QString>("savedOwner");
    QTest::addColumn<QString>("candidateOwner");
    QTest::addColumn<bool>("settingsFirst");
    QTest::addColumn<bool>("restoreFirst");
    QTest::addColumn<bool>("accepted");
    QTest::addColumn<bool>("active");
    QTest::addColumn<bool>("deleteBackup");
    const auto oldOwner = QStringLiteral("plugin:old/region");
    const auto newOwner = QStringLiteral("plugin:new/region");
    QTest::newRow("backup-settings-first") << oldOwner << newOwner << true << false << false << false << false;
    QTest::newRow("backup-catalog-first") << oldOwner << newOwner << false << false << false << false << false;
    QTest::newRow("restore-first") << oldOwner << newOwner << true << true << false << false << false;
    QTest::newRow("same-owner-settings-first") << oldOwner << oldOwner << true << false << true << false << false;
    QTest::newRow("same-owner-catalog-first") << oldOwner << oldOwner << false << false << true << false << false;
    QTest::newRow("untagged-backup-settings-first") << QString() << newOwner << true << false << false << false << false;
    QTest::newRow("untagged-backup-catalog-first") << QString() << newOwner << false << false << false << false << false;
    QTest::newRow("untagged-restore-first") << QString() << newOwner << true << true << false << false << false;
    QTest::newRow("untagged-delete") << QString() << newOwner << false << false << false << false << true;
    QTest::newRow("untagged-active-settings-first") << QString() << newOwner << true << false << false << true << false;
    QTest::newRow("untagged-active-catalog-first") << QString() << newOwner << false << false << false << true << false;
    QTest::newRow("missing-metadata-settings-first") << QStringLiteral("<absent>") << newOwner << true << false << false << false << false;
    QTest::newRow("missing-metadata-catalog-first") << QStringLiteral("<absent>") << newOwner << false << false << false << false << false;
}

void MapDownloadsTest::preservesBackedUpVoiceOwner()
{
    QFETCH(QString, savedOwner);
    QFETCH(QString, candidateOwner);
    QFETCH(bool, settingsFirst);
    QFETCH(bool, restoreFirst);
    QFETCH(bool, accepted);
    QFETCH(bool, active);
    QFETCH(bool, deleteBackup);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("backup")));
    const auto name = QStringLiteral("en_0.voice.zip");
    const auto key = QStringLiteral("downloads/installedSource/en_0.voice.zip");
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath((active ? QString() : QStringLiteral("backup/")) + name), "old voice"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const bool absent = savedOwner == QStringLiteral("<absent>");
    const QVariantMap original{{QStringLiteral("regionId"), absent ? QString() : savedOwner},
                               {QStringLiteral("source"), QStringLiteral("Old source")},
                               {QStringLiteral("name"), QStringLiteral("Old name")},
                               {QStringLiteral("custom"), QStringLiteral("Keep exactly")}};
    if (!absent)
        settings.setValue(key, original);
    MapCatalog::Entry entry;
    entry.fileName = entry.archiveName = name;
    entry.type = MapCatalog::Type::Voice;
    entry.title = QStringLiteral("New voice");
    entry.timestamp = 60000;
    entry.sourceName = QStringLiteral("New source");
    entry.regionId = candidateOwner;
    MapDownloads downloads(directory.path());
    if (settingsFirst)
        downloads.setSettings(settings);
    if (restoreFirst) {
        downloads.changeLocalMap(name, true, MapDownloads::Restore);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    }
    downloads.setPluginCatalog(QStringLiteral("new"), {{}, {entry}});
    if (!settingsFirst)
        downloads.setSettings(settings);
    QCOMPARE(settings.value(key).toMap().value(QStringLiteral("regionId")).toString(),
             accepted ? candidateOwner : (absent ? QString() : savedOwner));
    if (!accepted)
        QCOMPARE(settings.value(key).toMap(), absent ? QVariantMap{} : original);
    QCOMPARE(settings.contains(key), !absent);
    downloads.setCatalogType(int(MapCatalog::Type::Voice));
    QCOMPARE(!downloads.itemDetails(name).isEmpty(), accepted);
    QCOMPARE(downloads.updateCount(), accepted ? 1 : 0);
    downloads.setView(MapDownloads::LocalMaps);
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("sourceName")).toString(),
             accepted ? QStringLiteral("New source") : absent ? QString() : QStringLiteral("Old source"));
    if (!restoreFirst && !active) {
        QVERIFY(downloads.data(downloads.index(0), downloads.roleNames().key("backedUp")).toBool());
        downloads.changeLocalMap(name, true, deleteBackup ? MapDownloads::Delete : MapDownloads::Restore);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    }
    if (deleteBackup) {
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("backup/") + name)));
        QVERIFY(!downloads.itemDetails(name).isEmpty());
        QCOMPARE(settings.value(key).toMap(), absent ? QVariantMap{} : original);
        return;
    }
    QFile restored(directory.filePath(name));
    QVERIFY(restored.open(QIODevice::ReadOnly));
    QCOMPARE(restored.readAll(), QByteArray("old voice"));
    QCOMPARE(settings.value(key).toMap().value(QStringLiteral("regionId")).toString(),
             accepted ? candidateOwner : (absent ? QString() : savedOwner));
    if (!accepted)
        QCOMPARE(settings.value(key).toMap(), absent ? QVariantMap{} : original);
    downloads.setPluginCatalog(QStringLiteral("new"), {{}, {entry}});
    QCOMPARE(!downloads.itemDetails(name).isEmpty(), accepted);
    if (!accepted)
        QCOMPARE(settings.value(key).toMap(), absent ? QVariantMap{} : original);
    QCOMPARE(settings.contains(key), !absent);
}
