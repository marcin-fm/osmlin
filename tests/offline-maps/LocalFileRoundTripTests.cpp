#include "MapDownloadsTest.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace
{
QByteArray fileBytes(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}
}

void MapDownloadsTest::managesWeatherCatalog()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    const auto source = directory.filePath(QStringLiteral("weather.zip"));
    const auto fixture = QFINDTESTDATA("../fixtures/weather.tifsqlite");
    QVERIFY(!fixture.isEmpty());
    QFile input(fixture);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto data = input.readAll();
    QVERIFY(!data.isEmpty());
    const auto name = QStringLiteral("Weather_Test_country.tifsqlite.zip");
    const auto mapName = QStringLiteral("Test_country.tifsqlite");
    const auto installedPath = QDir(maps).filePath(mapName);
    const auto backupPath = QDir(maps).filePath(QStringLiteral("backup/") + mapName);
    const auto xml = QByteArray("<osmand_regions><region type=\"weather\" name=\"Weather_Test_country.tifsqlite.zip\" timestamp=\"1800000000000\"/></osmand_regions>");
    QVERIFY(writeFile(catalog, archiveBytes("index.xml", xml, true)));
    QVERIFY(writeFile(source, archiveBytes("Weather_Test_country.tifsqlite", data, false)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        MapDownloads downloads(maps, QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(source));
        downloads.setSettings(settings);
        downloads.setRegions({});
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.setCatalogType(int(MapCatalog::Type::Weather));
        QCOMPARE(downloads.rowCount(), 1);
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(fileBytes(installedPath), data);
        QVERIFY(writeFile(source, archiveBytes("Weather_Test_country.tifsqlite", QByteArray("invalid"), false)));
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(fileBytes(installedPath), data);
    }

    MapDownloads restored(maps, QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(source));
    restored.setSettings(settings);
    restored.setView(MapDownloads::LocalMaps);
    QCOMPARE(restored.rowCount(), 1);
    restored.changeLocalMap(mapName, false, MapDownloads::Backup);
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QVERIFY(!QFileInfo::exists(installedPath));
    QCOMPARE(fileBytes(backupPath), data);
    restored.changeLocalMap(mapName, true, MapDownloads::Restore);
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QCOMPARE(fileBytes(installedPath), data);
    QVERIFY(!QFileInfo::exists(backupPath));
}

void MapDownloadsTest::managesLocalMapsInBatch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto onePath = directory.filePath(QStringLiteral("One.obf"));
    const auto twoPath = directory.filePath(QStringLiteral("Two.obf"));
    const auto threePath = directory.filePath(QStringLiteral("Three.obf"));
    const auto oneBackup = directory.filePath(QStringLiteral("backup/One.obf"));
    const auto twoBackup = directory.filePath(QStringLiteral("backup/Two.obf"));
    const auto threeBackup = directory.filePath(QStringLiteral("backup/Three.obf"));
    QVERIFY(MapDownloadFixtures::writeFile(onePath, "one"));
    QVERIFY(MapDownloadFixtures::writeFile(twoPath, "two"));
    QVERIFY(MapDownloadFixtures::writeFile(threePath, "three"));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("backup"))));
    QVERIFY(MapDownloadFixtures::writeFile(twoBackup, "existing"));
    MapDownloads downloads(directory.path());
    const QSignalSpy resets(&downloads, &MapDownloads::modelReset);
    const QSignalSpy removed(&downloads, &MapDownloads::mapRemoved);
    const auto item = [](const QString &name, bool backedUp) {
        return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("backedUp"), backedUp}};
    };
    const auto one = item(QStringLiteral("One.obf"), false);
    const auto three = item(QStringLiteral("Three.obf"), false);
    const auto archived = item(QStringLiteral("One.obf"), true);
    auto result = downloads.changeLocalMaps({one, item(QStringLiteral("Two.obf"), false),
                                             three, item(QStringLiteral("../Escape.obf"), false)}, MapDownloads::Backup);
    QCOMPARE(result.value(QStringLiteral("succeeded")).toList(), QVariantList({one, three}));
    QCOMPARE(resets.size(), 1);
    QCOMPARE(removed.size(), 2);
    const auto failures = result.value(QStringLiteral("failures")).toList();
    QCOMPARE(failures.size(), 2);
    QCOMPARE(failures.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Two.obf"));
    QVERIFY(!failures.first().toMap().value(QStringLiteral("error")).toString().isEmpty());
    QVERIFY(!QFile::exists(onePath));
    QCOMPARE(fileBytes(oneBackup), QByteArray("one"));
    QCOMPARE(fileBytes(twoPath), QByteArray("two"));
    QCOMPARE(fileBytes(twoBackup), QByteArray("existing"));
    QVERIFY(!QFile::exists(threePath));
    QCOMPARE(fileBytes(threeBackup), QByteArray("three"));
    result = downloads.changeLocalMaps({archived}, MapDownloads::Restore);
    QCOMPARE(result.value(QStringLiteral("succeeded")).toList(), QVariantList{archived});
    QCOMPARE(fileBytes(onePath), QByteArray("one"));
    QVERIFY(!QFile::exists(oneBackup));
    result = downloads.changeLocalMaps({one}, MapDownloads::Delete);
    QCOMPARE(result.value(QStringLiteral("succeeded")).toList(), QVariantList{one});
    QVERIFY(!QFile::exists(onePath));
    QCOMPARE(fileBytes(twoPath), QByteArray("two"));
    QCOMPARE(fileBytes(twoBackup), QByteArray("existing"));
    QCOMPARE(fileBytes(threeBackup), QByteArray("three"));

    // Admission is checked for each item, not once for the whole batch.
    QVERIFY(MapDownloadFixtures::writeFile(onePath, "one"));
    int guardCalls = 0;
    downloads.setLocalOperationGuard([&](const QUrl &) {
        return ++guardCalls == 1 ? QString() : QStringLiteral("blocked by guard");
    });
    result = downloads.changeLocalMaps({one, item(QStringLiteral("Two.obf"), false)}, MapDownloads::Delete);
    QCOMPARE(result.value(QStringLiteral("succeeded")).toList(), QVariantList{one});
    QCOMPARE(result.value(QStringLiteral("failures")).toList().first().toMap().value(QStringLiteral("error")).toString(),
             QStringLiteral("blocked by guard"));
    QVERIFY(QFile::exists(twoPath));

    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto journal = directory.filePath(QStringLiteral("markers.json.gpx-journal"));
    QVERIFY(MapDownloadFixtures::writeFile(journal, "pending"));
    MapDownloads tracks(maps);
    bool guardCalled = false;
    tracks.setLocalOperationGuard([&](const QUrl &) {
        guardCalled = true;
        return QStringLiteral("guard");
    });
    tracks.changeLocalMap(QStringLiteral("test.gpx"), false, MapDownloads::Backup);
    QVERIFY(!tracks.error().isEmpty());
    QVERIFY(!guardCalled);
    QVERIFY(QFile::remove(journal));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("tracks"))));
    const auto activeTrack = directory.filePath(QStringLiteral("tracks/test.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(activeTrack, "track"));
    const auto movedTrack = directory.filePath(QStringLiteral("tracks/moved.gpx"));
    bool moved = false;
    tracks.setLocalOperationGuard([&](const QUrl &url) {
        if (QDir::cleanPath(url.toLocalFile()) == QDir::cleanPath(activeTrack))
            moved = QFile::rename(activeTrack, movedTrack) && MapDownloadFixtures::writeFile(journal, "broken");
        return QString();
    });
    QStringList events;
    QString callbackError;
    QObject::connect(&tracks, &MapDownloads::localOperationsRefreshing, &tracks, [&] { events << QStringLiteral("refresh"); });
    QObject::connect(&tracks, &MapDownloads::mapRemoved, &tracks, [&](const QUrl &) { events << QStringLiteral("removed"); });
    QObject::connect(&tracks, &MapDownloads::gpxMetadataChanged, &tracks, [&] {
        events << QStringLiteral("metadata");
        tracks.changeLocalMap(QStringLiteral("missing.obf"), false, MapDownloads::Delete);
        callbackError = tracks.error();
    });
    QObject::connect(&tracks, &MapDownloads::stateChanged, &tracks, [&] { events << QStringLiteral("state"); });
    tracks.changeLocalMap(QStringLiteral("test.gpx"), false, MapDownloads::Backup);
    QVERIFY(moved);
    QCOMPARE(events, (QStringList{QStringLiteral("metadata"), QStringLiteral("state"), QStringLiteral("state")}));
    QVERIFY(!callbackError.isEmpty());
    QCOMPARE(tracks.error(), QStringLiteral("Could not safely complete the track and linked marker operation; recovery may be required."));
    QVERIFY(QFile::exists(journal));
    QVERIFY(QFile::exists(movedTrack));
}
