#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "backup/OsfArchive.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"
#include "PlaceBackupFixtures.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapDownloadFixtures;

void MapViewTest::roundTripsBackupStyles()
{
    using namespace MapDownloadFixtures;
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
    QVERIFY(!target.importSelected(archive, false, true, false));
    QVERIFY(!QFileInfo::exists(targetDir + "/custom.render.xml"));
    QVERIFY2(target.importSelected(archive, false, false, false, false, false, true), qPrintable(target.error()));
    QFile imported(targetDir + "/custom.render.xml");
    QVERIFY(imported.open(QIODevice::ReadOnly));
    QCOMPARE(imported.readAll(), style);
    QVERIFY(!target.importSelected(archive, false, false, false, false, false, true));
    QCOMPARE(imported.size(), style.size());
    const auto dependencies = directory.filePath("dependencies.osf");
    QVERIFY(writeFile(dependencies, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FILE","subtype":"rendering_style","file":"rendering/child.render.xml"},{"type":"FILE","subtype":"rendering_style","file":"rendering/parent.render.xml"}]})"},
        {"rendering/child.render.xml", "<renderingStyle name=\"child\" depends=\"parent\"/>"},
        {"rendering/parent.render.xml", "<renderingStyle name=\"parent\" depends=\"default\"/>"}
    })));
    QVERIFY2(target.importSelected(QUrl::fromLocalFile(dependencies), false, false, false, false, false, true), qPrintable(target.error()));
    QVERIFY(QFileInfo::exists(targetDir + "/parent.render.xml"));
    QVERIFY(QFileInfo::exists(targetDir + "/child.render.xml"));
}

void MapViewTest::preservesExistingStyleWhenImportingFavoritesOnly()
{
    using namespace MapDownloadFixtures;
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
    using namespace MapDownloadFixtures;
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
    using namespace MapDownloadFixtures;
    QFETCH(bool, validMap);
    QFETCH(QString, mapName);
    QFETCH(QString, expectedError);

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile mapFile(QStringLiteral(OSMLIN_TEST_MAP));
    QVERIFY(mapFile.open(QIODevice::ReadOnly));
    const auto existingBytes = mapFile.readAll();
    QVERIFY(!existingBytes.isEmpty());
    const QByteArray favoriteGpx = QByteArrayLiteral(
        "<gpx version=\"1.1\"><wpt lat=\"56.93\" lon=\"24.15\">"
        "<name>Bridge</name><type>Walks</type></wpt></gpx>");
    const auto archive = directory.filePath("mixed.osf");
    QVERIFY(writeFile(archive, archiveBytes({
        {"items.json", QByteArrayLiteral(R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"FILE","subtype":"obf_map","file":"/)")
             + mapName.toUtf8() + QByteArrayLiteral(R"("}]})")},
        {mapName.toUtf8(), validMap ? existingBytes : QByteArrayLiteral("not a map")},
        {"favorites.gpx", favoriteGpx}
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
