#include "MapViewTest.h"
#include "fixtures/WaypointGroup.h"
#include "mapview/backup/PlaceBackupFixtures.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace PlaceBackupFixtures;

void MapViewTest::importsLegacyNamedTrackManifest()
{
    using namespace MapDownloadFixtures;
    using MapViewTestSupport::waypointGroupGpx;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks namedTracks(directory.filePath(QStringLiteral("named/tracks")));
    Favorites namedFavorites(directory.filePath(QStringLiteral("named/favorites.gpx")));
    PlaceBackup namedBackup(namedFavorites, namedTracks);
    const auto named = directory.filePath(QStringLiteral("named.osf"));
    QVERIFY(writeFile(named, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FILE","subtype":"gpx","name":"tracks/Legacy.gpx"}]})"},
        {"tracks/Legacy.gpx", waypointGroupGpx}
    })));
    QVERIFY2(namedBackup.importSelected(QUrl::fromLocalFile(named), false, true, false), qPrintable(namedBackup.error()));
    QCOMPARE(namedTracks.rowCount(), 1);
    QCOMPARE(namedTracks.fileName(0), QStringLiteral("Legacy.gpx"));
    QVERIFY(writeFile(named, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"GPX","name":"../escape.gpx"}]})"},
        {"../escape.gpx", waypointGroupGpx}
    })));
    QVERIFY(!namedBackup.importSelected(QUrl::fromLocalFile(named), false, true, false));
    QCOMPARE(namedTracks.rowCount(), 1);
    QVERIFY(writeFile(named, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"GPX","name":"missing.gpx","file":"tracks/Actual.gpx"}]})"},
        {"tracks/Actual.gpx", waypointGroupGpx}
    })));
    QVERIFY2(namedBackup.importSelected(QUrl::fromLocalFile(named), false, true, false), qPrintable(namedBackup.error()));
    QCOMPARE(namedTracks.rowCount(), 2);
    QVERIFY(namedTracks.rowForFile(QStringLiteral("Actual.gpx")) >= 0);
}

void MapViewTest::importsLegacyFavoriteManifest()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto legacyArchive = directory.filePath(QStringLiteral("legacy.osf"));
    Favorites legacyFavorites(directory.filePath(QStringLiteral("legacy/favorites.gpx")));
    Tracks legacyTracks(directory.filePath(QStringLiteral("legacy/tracks")));
    PlaceBackup legacy(legacyFavorites, legacyTracks);
    QVERIFY(writeFile(legacyArchive, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","name":"favorites-Legacy"}]})"},
        {"favorites-Legacy.gpx", androidFavoriteGpx}
    })));
    QVERIFY2(legacy.importArchive(QUrl::fromLocalFile(legacyArchive)), qPrintable(legacy.error()));
    QCOMPARE(legacyFavorites.rowCount(), 1);
    QVERIFY(writeFile(legacyArchive, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","name":"../escape"}]})"},
        {"../escape.gpx", androidFavoriteGpx}
    })));
    QVERIFY(!legacy.importArchive(QUrl::fromLocalFile(legacyArchive)));
    QCOMPARE(legacyFavorites.rowCount(), 1);
    QVERIFY(writeFile(legacyArchive, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","name":"favorites-Legacy","file":""}]})"},
        {"favorites-Legacy.gpx", androidFavoriteGpx}
    })));
    QVERIFY(!legacy.importArchive(QUrl::fromLocalFile(legacyArchive)));
    QCOMPARE(legacyFavorites.rowCount(), 1);
}
