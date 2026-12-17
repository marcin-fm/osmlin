#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "backup/OsfArchive.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"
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
    const auto mixed = directory.filePath("mixed.osf");
    QFile mapFile(sourceDir + "/Region.obf");
    QVERIFY(mapFile.open(QIODevice::ReadOnly));
    const QByteArray favoriteGpx = QByteArrayLiteral(
        "<gpx version=\"1.1\"><wpt lat=\"56.93\" lon=\"24.15\">"
        "<name>Bridge</name><type>Walks</type></wpt></gpx>");
    QVERIFY(writeFile(mixed, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"FILE","subtype":"obf_map","file":"/New.obf"}]})"},
        {"New.obf", mapFile.readAll()},
        {"favorites.gpx", favoriteGpx}
    })));
    QVERIFY(targetFavorites.add("Existing", "Kept", {24.15, 56.93}));
    const auto existingMap = targetDir + "/Region.obf";
    QFile beforeMap(existingMap);
    QVERIFY(beforeMap.open(QIODevice::ReadOnly));
    const auto existingBytes = beforeMap.readAll();
    beforeMap.close();
    QVERIFY(!target.importSelected(QUrl::fromLocalFile(mixed), true, false, false, false, false, false, true));
    QVERIFY(target.error().contains("separately"));
    QVERIFY(!QFileInfo::exists(targetDir + "/New.obf"));
    QCOMPARE(targetFavorites.rowCount(), 1);
    QFile afterMap(existingMap);
    QVERIFY(afterMap.open(QIODevice::ReadOnly));
    QCOMPARE(afterMap.readAll(), existingBytes);
    const auto bad = directory.filePath("bad.osf");
    QVERIFY(writeFile(bad, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"FILE","subtype":"obf_map","file":"/Bad.obf"}]})"},
        {"Bad.obf", "not a map"},
        {"favorites.gpx", favoriteGpx}
    })));
    QVERIFY(!target.importSelected(QUrl::fromLocalFile(bad), true, false, false, false, false, false, true));
    QCOMPARE(target.error(), PlaceBackup::tr("Invalid offline map: %1").arg(QStringLiteral("Bad.obf")));
    QVERIFY(!QFileInfo::exists(targetDir + "/Bad.obf"));
    QCOMPARE(targetFavorites.rowCount(), 1);
}
