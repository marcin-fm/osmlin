#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "manifest/ResourceRestoreTest.h"
#include "backup/OsfArchive.h"
#include "backup/PlaceBackup.h"
#include "backup/ResourceRestore.h"
#include "fixtures/MapDownloadFixtures.h"
#include "fixtures/WaypointGroup.h"
#include "PlaceBackupFixtures.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapDownloadFixtures;

static void writeDependentStyles(const QString &dependencies)
{
    QVERIFY(writeFile(dependencies, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FILE","subtype":"rendering_style","file":"rendering/child.render.xml"},{"type":"FILE","subtype":"rendering_style","file":"rendering/parent.render.xml"}]})"},
        {"rendering/child.render.xml", "<renderingStyle name=\"child\" depends=\"parent\"/>"},
        {"rendering/parent.render.xml", "<renderingStyle name=\"parent\" depends=\"default\"/>"}
    })));
}

void ResourceRestoreTest::rejectsNestedStyleConflictAfterJournalRemoval()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto archive = QUrl::fromLocalFile(directory.filePath("style.osf"));
    QVERIFY(writeFile(archive.toLocalFile(), archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FILE","subtype":"rendering_style","file":"rendering/custom.render.xml"}]})"},
        {"rendering/custom.render.xml", "<renderingStyle name=\"custom\" depends=\"default\"/>"}
    })));
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    bool nested = false;
    bool journalGone = false;
    bool nestedResult = true;
    const auto journal = directory.filePath("metadata.json.restore");
    PlaceBackup backup(favorites, tracks);
    backup.setStyleDirectory(directory.filePath("styles"));
    backup.setMetadataFile(directory.filePath("metadata.json"));
    QObject::connect(&backup, &PlaceBackup::resultChanged, &backup, [&] {
        if (nested)
            return;
        nested = true;
        journalGone = !QFileInfo::exists(journal);
        nestedResult = backup.importSelected(archive, false, false, false, false, false, true);
    });
    QSignalSpy changes(&backup, &PlaceBackup::resultChanged);
    QVERIFY(backup.importSelected(archive, false, false, false, false, false, true));
    QVERIFY(nested);
    QVERIFY(journalGone);
    QVERIFY(!nestedResult);
    QCOMPARE(changes.count(), 2);
    QCOMPARE(backup.error(), PlaceBackup::tr("Map style already exists: %1").arg(QStringLiteral("custom.render.xml")));
}

void MapViewTest::roundTripsBackupStyles()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto sourceDir = directory.filePath("source/rendering");
    QVERIFY(QDir().mkpath(sourceDir));
    const auto style = QByteArrayLiteral("<renderingStyle name=\"custom\" depends=\"default\"/>");
    QVERIFY(writeFile(sourceDir + "/custom.render.xml", style));
    Favorites favorites(directory.filePath("source/favorites.gpx"));
    Tracks tracks(directory.filePath("source/tracks"));
    PlaceBackup backup(favorites, tracks);
    backup.setStyleDirectory(sourceDir);
    const auto archive = QUrl::fromLocalFile(directory.filePath("styles.osf"));
    QVERIFY2(backup.exportSelected(archive, false, false, false, false, false, true), qPrintable(backup.error()));
    const auto item = OsfArchive::readManifest(archive.toLocalFile()).value("items").toArray().first().toObject();
    QCOMPARE(item.value("subtype").toString(), QStringLiteral("rendering_style"));
    Favorites targetFavorites(directory.filePath("target/favorites.gpx"));
    Tracks targetTracks(directory.filePath("target/tracks"));
    PlaceBackup target(targetFavorites, targetTracks);
    const auto targetDir = directory.filePath("target/rendering");
    target.setStyleDirectory(targetDir);
    const auto metadataFile = directory.filePath("target/metadata.json");
    const auto journalFile = metadataFile + QStringLiteral(".restore");
    target.setMetadataFile(metadataFile);
    // This is the journal path used by the resource restore. These checks prove
    // successful import leaves no journal, but cannot observe transient creation.
    QVERIFY(!QFileInfo::exists(journalFile));
    QVERIFY(!target.importSelected(archive, false, true, false));
    QVERIFY(!QFileInfo::exists(targetDir + "/custom.render.xml"));
    QVERIFY2(target.importSelected(archive, false, false, false, false, false, true), qPrintable(target.error()));
    QFile imported(targetDir + "/custom.render.xml");
    QVERIFY(imported.open(QIODevice::ReadOnly));
    QCOMPARE(imported.readAll(), style);
    QVERIFY(!QFileInfo::exists(journalFile));
    QVERIFY(!target.importSelected(archive, false, false, false, false, false, true));
    QCOMPARE(imported.size(), style.size());
    const auto dependencies = directory.filePath("dependencies.osf");
    writeDependentStyles(dependencies);
    if (QTest::currentTestFailed())
        return;
    QVERIFY2(target.importSelected(QUrl::fromLocalFile(dependencies), false, false, false, false, false, true), qPrintable(target.error()));
    QVERIFY(QFileInfo::exists(targetDir + "/parent.render.xml"));
    QVERIFY(QFileInfo::exists(targetDir + "/child.render.xml"));
}

void MapViewTest::preservesExistingStyleWhenImportingFavoritesOnly()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());

    const auto targetStyleDirectory = directory.filePath("target/rendering");
    QVERIFY(QDir().mkpath(targetStyleDirectory));
    const auto stylePath = targetStyleDirectory + "/custom.render.xml";
    const QByteArray existingStyle = QByteArrayLiteral(
        "<renderingStyle name=\"custom\" depends=\"default\"/>");
    const QByteArray incomingStyle = QByteArrayLiteral(
        "<renderingStyle name=\"custom\" depends=\"default\">\n</renderingStyle>");
    QVERIFY(writeFile(stylePath, existingStyle));

    const auto archivePath = directory.filePath("favorites-and-style.osf");
    QVERIFY(writeFile(archivePath, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"FILE","subtype":"rendering_style","file":"rendering/custom.render.xml"}]})"},
        {"favorites.gpx", PlaceBackupFixtures::androidFavoriteGpx},
        {"rendering/custom.render.xml", incomingStyle}
    })));

    Favorites targetFavorites(directory.filePath("target/favorites.gpx"));
    Tracks targetTracks(directory.filePath("target/tracks"));
    PlaceBackup target(targetFavorites, targetTracks);
    target.setStyleDirectory(targetStyleDirectory);

    QVERIFY2(target.importSelected(QUrl::fromLocalFile(archivePath), true, false, false, false, false, false),
             qPrintable(target.error()));

    Favorites reopenedFavorites(directory.filePath("target/favorites.gpx"));
    QCOMPARE(reopenedFavorites.rowCount(), 1);
    const auto importedFavorite = reopenedFavorites.favoriteDetails(0);
    QCOMPARE(importedFavorite.value(QStringLiteral("name")).toString(), QStringLiteral("Bridge"));
    QCOMPARE(importedFavorite.value(QStringLiteral("group")).toString(), QStringLiteral("Walks"));
    QCOMPARE(importedFavorite.value(QStringLiteral("location")).toPointF(), QPointF(24.15, 56.93));

    QFile reopenedStyle(stylePath);
    QVERIFY(reopenedStyle.open(QIODevice::ReadOnly));
    QCOMPARE(reopenedStyle.readAll(), existingStyle);
    QVERIFY(existingStyle != incomingStyle);
}

void MapViewTest::roundTripsBackupMaps()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto sourceDir = directory.filePath("source/maps");
    QVERIFY(QDir().mkpath(sourceDir));
    QVERIFY(QFile::copy(QStringLiteral(OSMLIN_TEST_MAP), sourceDir + "/Region.obf"));
    Favorites favorites(directory.filePath("source/favorites.gpx"));
    Tracks tracks(directory.filePath("source/tracks"));
    PlaceBackup source(favorites, tracks);
    source.setMapDirectory(sourceDir);
    const auto archive = QUrl::fromLocalFile(directory.filePath("maps.osf"));
    QVERIFY2(source.exportSelected(archive, false, false, false, false, false, false, true), qPrintable(source.error()));
    Favorites targetFavorites(directory.filePath("target/favorites.gpx"));
    Tracks targetTracks(directory.filePath("target/tracks"));
    PlaceBackup target(targetFavorites, targetTracks);
    const auto targetDir = directory.filePath("target/maps");
    target.setMapDirectory(targetDir);
    QVERIFY(!target.importSelected(archive, false, true, false));
    QVERIFY(!QFileInfo::exists(targetDir + "/Region.obf"));
    QVERIFY2(target.importSelected(archive, false, false, false, false, false, false, true), qPrintable(target.error()));
    QVERIFY(QFileInfo::exists(targetDir + "/Region.obf"));
    QVERIFY(!target.importSelected(archive, false, false, false, false, false, false, true));
}

static void writeStyleAndMapArchive(const QUrl &archive)
{
    QFile mapFile(QStringLiteral(OSMLIN_TEST_MAP));
    QVERIFY(mapFile.open(QIODevice::ReadOnly));
    const auto mapBytes = mapFile.readAll();
    QVERIFY(!mapBytes.isEmpty());

    QVERIFY(writeFile(archive.toLocalFile(), archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FILE","subtype":"rendering_style","file":"rendering/custom.render.xml"},{"type":"FILE","subtype":"obf_map","file":"maps/Region.obf"}]})"},
        {"rendering/custom.render.xml", "<renderingStyle name=\"custom\" depends=\"default\"/>"},
        {"maps/Region.obf", mapBytes}
    })));
}

void ResourceRestoreTest::keepsTrackWhenMapDirectoryIsBlocked()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto archive = QUrl::fromLocalFile(directory.filePath("resources.osf"));
    writeStyleAndMapArchive(archive);
    if (QTest::currentTestFailed())
        return;
    Favorites targetFavorites(directory.filePath("target/favorites.gpx"));
    Tracks targetTracks(directory.filePath("target/tracks"));
    PlaceBackup target(targetFavorites, targetTracks);
    const auto existingTrack = directory.filePath("Existing.gpx");
    QVERIFY(writeFile(existingTrack, MapViewTestSupport::waypointGroupGpx));
    QVERIFY(targetTracks.importGpx(QUrl::fromLocalFile(existingTrack)));
    const auto trackName = targetTracks.fileName(0);
    const auto styleDirectory = directory.filePath("target/rendering");
    const auto mapDirectory = directory.filePath("target/maps");
    const auto metadataFile = directory.filePath("target/metadata.json");
    const auto journalFile = metadataFile + QStringLiteral(".restore");
    QVERIFY(QDir().mkpath(directory.filePath("target")));
    QVERIFY(writeFile(mapDirectory, QByteArrayLiteral("not a directory")));
    target.setStyleDirectory(styleDirectory);
    target.setMapDirectory(mapDirectory);
    target.setMetadataFile(metadataFile);
    QSignalSpy resultChanges(&target, &PlaceBackup::resultChanged);
    QVERIFY(resultChanges.isValid());

    QVERIFY(!target.importSelected(archive, false, false, false, false, false, true, true));

    QCOMPARE(target.error(), PlaceBackup::tr("Could not create the offline map directory."));
    QCOMPARE(resultChanges.count(), 1);
    QVERIFY(!QFileInfo::exists(styleDirectory + "/custom.render.xml"));
    QVERIFY(!QFileInfo::exists(journalFile));
    QFile blockedMapDirectory(mapDirectory);
    QVERIFY(blockedMapDirectory.open(QIODevice::ReadOnly));
    QCOMPARE(blockedMapDirectory.readAll(), QByteArrayLiteral("not a directory"));
    QCOMPARE(targetFavorites.rowCount(), 0);
    QCOMPARE(targetTracks.rowCount(), 1);
    QCOMPARE(targetTracks.fileName(0), trackName);
}




void MapViewTest::rejectsMixedBackupMapRestores_data()
{
    QTest::addColumn<bool>("validMap");
    QTest::addColumn<QString>("mapName");
    QTest::addColumn<QString>("expectedError");
    QTest::newRow("mixed favorites and map")
        << true
        << QStringLiteral("New.obf")
        << PlaceBackup::tr("Restore map resources separately from other categories to protect existing data.");
    QTest::newRow("invalid map")
        << false
        << QStringLiteral("Bad.obf")
        << PlaceBackup::tr("Invalid offline map: %1").arg(QStringLiteral("Bad.obf"));
}

void MapViewTest::rejectsMixedBackupMapRestores()
{
    QFETCH(bool, validMap);
    QFETCH(QString, mapName);
    QFETCH(QString, expectedError);

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile mapFile(QStringLiteral(OSMLIN_TEST_MAP));
    QVERIFY(mapFile.open(QIODevice::ReadOnly));
    const auto existingBytes = mapFile.readAll();
    QVERIFY(!existingBytes.isEmpty());
    const auto archive = directory.filePath("mixed.osf");
    QVERIFY(writeFile(archive, archiveBytes({
        {"items.json", QByteArrayLiteral(R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"FILE","subtype":"obf_map","file":"/)")
             + mapName.toUtf8() + QByteArrayLiteral(R"("}]})")},
        {mapName.toUtf8(), validMap ? existingBytes : QByteArrayLiteral("not a map")},
        {"favorites.gpx", PlaceBackupFixtures::androidFavoriteGpx}
    })));

    Favorites targetFavorites(directory.filePath("target/favorites.gpx"));
    Tracks targetTracks(directory.filePath("target/tracks"));
    PlaceBackup target(targetFavorites, targetTracks);
    const auto targetDir = directory.filePath("target/maps");
    target.setMapDirectory(targetDir);
    QVERIFY(QDir().mkpath(targetDir));
    const auto existingMap = targetDir + "/Region.obf";
    QVERIFY(writeFile(existingMap, existingBytes));
    QVERIFY(targetFavorites.add("Existing", "Kept", {24.15, 56.93}));
    const auto favoriteBefore = targetFavorites.favoriteDetails(0);
    QVERIFY(!favoriteBefore.isEmpty());

    QVERIFY(!target.importSelected(QUrl::fromLocalFile(archive), true, false, false, false, false, false, true));
    QCOMPARE(target.error(), expectedError);
    QVERIFY(!QFileInfo::exists(targetDir + "/" + mapName));
    QCOMPARE(targetFavorites.rowCount(), 1);
    QCOMPARE(targetFavorites.favoriteDetails(0), favoriteBefore);
    QFile afterMap(existingMap);
    QVERIFY(afterMap.open(QIODevice::ReadOnly));
    QCOMPARE(afterMap.readAll(), existingBytes);
}

void MapViewTest::recoversInterruptedBackupResources()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath("maps");
    const auto styles = directory.filePath("styles");
    QVERIFY(QDir().mkpath(maps));
    QVERIFY(QDir().mkpath(styles));
    const QByteArray content("installed map");
    const auto digest = QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex());
    const auto journal = directory.filePath("restore.json");
    const auto record = QJsonDocument(QJsonObject{{"version", 1}, {"resources", QJsonArray{
        QJsonObject{{"kind", "style"}, {"name", "custom.render.xml"}, {"sha256", digest}},
        QJsonObject{{"kind", "map"}, {"name", "test.obf"}, {"sha256", digest}}}}}).toJson();
    QVERIFY(writeFile(journal, record));
    QVERIFY(writeFile(maps + "/test.obf", content));
    QVERIFY(PlaceBackup::recoverResources(journal, maps, styles));
    QVERIFY(!QFileInfo::exists(maps + "/test.obf"));
    QVERIFY(!QFileInfo::exists(journal));

    // The first entry must survive a digest mismatch in the second.
    QFile style(styles + "/custom.render.xml");
    QFile map(maps + "/test.obf");
    const QByteArray changed("changed externally");
    QVERIFY(writeFile(journal, record));
    QVERIFY(writeFile(style.fileName(), content));
    QVERIFY(writeFile(map.fileName(), changed));
    QVERIFY(!PlaceBackup::recoverResources(journal, maps, styles));
    QVERIFY(style.open(QIODevice::ReadOnly));
    QCOMPARE(style.readAll(), content);
    QVERIFY(map.open(QIODevice::ReadOnly));
    QCOMPARE(map.readAll(), changed);
    QFile retainedJournal(journal);
    QVERIFY(retainedJournal.open(QIODevice::ReadOnly));
    QCOMPARE(retainedJournal.readAll(), record);

    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    backup.setMetadataFile(directory.filePath("metadata.json"));
    QVERIFY(writeFile(directory.filePath("metadata.json.restore"), record));
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(directory.filePath("anything.osf")), false, true, false));
    QVERIFY(backup.error().contains("recovery"));
    {
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath("custom.render.xml");
    const auto mapDirectory = directory.filePath("maps");
    const auto styleDirectory = directory.filePath("styles");
    const auto journal = directory.filePath("metadata.restore");
    QVERIFY(writeFile(source, QByteArrayLiteral("style")));
    QVERIFY(writeFile(mapDirectory, QByteArrayLiteral("blocker")));
    ResourceRestore restore(journal, mapDirectory, styleDirectory);
    bool called = false;
    const auto error = restore.restore({{source, "custom.render.xml"}}, {{source, "Region.obf"}}, [&] {
        called = true;
        return false;
    });
    QVERIFY(called);
    QCOMPARE(error, PlaceBackup::tr("Import stopped. Some changes could not be rolled back."));
    QVERIFY(!QFileInfo::exists(styleDirectory + "/custom.render.xml"));
    QVERIFY(QFileInfo::exists(journal));
    QVERIFY(PlaceBackup::recoverResources(journal, mapDirectory, styleDirectory));
    QVERIFY(!QFileInfo::exists(journal));
    }
}
