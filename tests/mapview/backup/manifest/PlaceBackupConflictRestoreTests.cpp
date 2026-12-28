#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "FavoriteRestoreTest.h"
#include "../PlaceBackupFixtures.h"
#include "fixtures/WaypointGroup.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/PlaceBackup.h"
#include "search/SearchHistory.h"
#include "fixtures/MapDownloadFixtures.h"
#include "routing/RoutePlanner.h"

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using MapViewTestSupport::waypointGroupGpx;
using namespace PlaceBackupFixtures;

void MapViewTest::rejectsCollidingCloudFavoriteNames()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    QVERIFY(favorites.add("A", "Trips/North", {24.11, 56.94}));
    QVERIFY(favorites.add("B", "Trips_%_North", {24.12, 56.95}));
    QVERIFY(favorites.add("C", "Unrelated", {24.13, 56.96}));
    QVERIFY(backup.prepareCloudItem("FAVOURITES", "Trips/North").data.isEmpty());
    QVERIFY(backup.error().contains("same cloud filename"));
    QVERIFY(backup.prepareCloudItem("FAVOURITES", "Trips_%_North").data.isEmpty());
    QVERIFY(backup.error().contains("same cloud filename"));
    QVERIFY(!backup.prepareCloudItem("FAVOURITES", "Unrelated").data.isEmpty());
    QVERIFY(favorites.removeGroup("Trips_%_North"));
    const auto recovered = backup.prepareCloudItem("FAVOURITES", "Trips/North");
    QCOMPARE(recovered.name, QStringLiteral("favorites-Trips_%_North.gpx"));
    QVERIFY(!recovered.data.isEmpty());
}

void MapViewTest::rejectsMixedRoadsAndHistoryRestore()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath("mixed.osf");
    QVERIFY(writeFile(source, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"AVOID_ROADS","file":"avoid_roads.json"},{"type":"SEARCH_HISTORY","file":"search_history.json"}]})"},
        {"avoid_roads.json", R"({"items":[{"latitude":1,"longitude":2,"roadId":999,"name":"imported road","appModeKey":"car"}]})"},
        {"search_history.json", R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#imported place","lastAccessedTime":1}]})"}
    })));
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    settings.setValue("unrelated", "sentinel");
    RoutePlanner planner;
    planner.setSettings(settings);
    SearchHistory history(directory.filePath("history.json"));
    QVERIFY(history.record("existing", "address", {24.1, 56.9}));
    const auto oldHistory = history.backupEntries();
    QFile file(directory.filePath("history.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto oldBytes = file.readAll();
    file.close();
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    backup.setRoutePlanner(&planner);
    backup.setSearchHistory(&history);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(source), false, false, false, false, true, false, false, true));
    QVERIFY(!backup.error().isEmpty());
    QCOMPARE(history.backupEntries(), oldHistory);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), oldBytes);
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());
    QVERIFY(!settings.contains("routing/avoidedRoads/car"));
    QCOMPARE(settings.value("unrelated").toString(), QStringLiteral("sentinel"));
    SearchHistory reopenedHistory(directory.filePath("history.json"));
    QCOMPARE(reopenedHistory.backupEntries(), oldHistory);
    RoutePlanner reopenedPlanner;
    reopenedPlanner.setSettings(settings);
    QVERIFY(reopenedPlanner.avoidedRoadsForBackup().isEmpty());
}

void MapViewTest::rollsBackPlaceBackupWhenFavoritesCannotBeSaved()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto archive = directory.filePath(QStringLiteral("android.osf"));
    QVERIFY(writeFile(archive, archiveBytes({
        {"items.json", androidBackupManifest},
        {"tracks/Trips.osf/River.gpx", waypointGroupGpx},
        {"favorites-Walks.gpx", androidFavoriteGpx},
        {"general_settings.json", "{}"}
    })));
    const auto favoritesPath = directory.filePath(QStringLiteral("favorites.gpx"));
    Favorites favorites(favoritesPath);
    const QDir tracksDirectory(directory.filePath(QStringLiteral("tracks")));
    Tracks tracks(tracksDirectory.path());
    PlaceBackup backup(favorites, tracks);
    const auto existingTrack = directory.filePath(QStringLiteral("Existing.gpx"));
    QVERIFY(writeFile(existingTrack, waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(existingTrack)));
    QVERIFY(QDir().mkdir(favoritesPath)); // Make the atomic GPX replacement fail.

    QVERIFY(!backup.importArchive(QUrl::fromLocalFile(archive)));
    QCOMPARE(backup.error(), favorites.error());
    QCOMPARE(favorites.rowCount(), 0);
    QCOMPARE(tracks.rowCount(), 1);
    QCOMPARE(tracks.fileName(0), QStringLiteral("Existing.gpx"));
    QVERIFY(tracks.folders().isEmpty());
    QCOMPARE(tracksDirectory.entryList({QStringLiteral("*.gpx")}, QDir::Files),
             QStringList{QStringLiteral("Existing.gpx")});

    // History is written before favorites, and must be restored if favorites fail.
    const auto historyArchive = directory.filePath(QStringLiteral("history-and-favorites.osf"));
    QVERIFY(writeFile(historyArchive, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"SEARCH_HISTORY","file":"history.json"}]})"},
        {"favorites.gpx", androidFavoriteGpx},
        {"history.json", R"({"items":[{"latitude":56.93,"longitude":24.15,"pointDescription":"location#Imported","lastAccessedTime":1}]})"}
    })));
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    QVERIFY(history.record(QStringLiteral("Existing"), QStringLiteral("Local"), {24.15, 56.93}));
    backup.setSearchHistory(&history);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(historyArchive), true, false, false, false, true));
    QCOMPARE(history.count(), 1);
    QVERIFY(history.matching(QStringLiteral("Imported")).isEmpty());
    SearchHistory reloaded(directory.filePath(QStringLiteral("history.json")));
    QCOMPARE(reloaded.count(), 1);
    QVERIFY(reloaded.matching(QStringLiteral("Existing")).size() == 1);

    QFile sourceMap(QStringLiteral(OSMLIN_TEST_MAP));
    QVERIFY(sourceMap.open(QIODevice::ReadOnly));
    const auto mapArchive = directory.filePath(QStringLiteral("map-and-favorites.osf"));
    QVERIFY(writeFile(mapArchive, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FILE","subtype":"obf_map","file":"Region.obf"},{"type":"FAVOURITES","file":"favorites.gpx"}]})"},
        {"Region.obf", sourceMap.readAll()},
        {"favorites.gpx", androidFavoriteGpx}
    })));
    const auto mapDir = directory.filePath("maps");
    backup.setMapDirectory(mapDir);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(mapArchive), true, false, false, false, false, false, true));
    QVERIFY(!QFileInfo::exists(mapDir + "/Region.obf"));
    QCOMPARE(favorites.rowCount(), 0);
}

void FavoriteRestoreTest::rollsBackTrackWhenHistoryCannotBeSaved()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto favoritesPath = directory.filePath(QStringLiteral("favorites.gpx"));
    Favorites favorites(favoritesPath);
    const QDir tracksDirectory(directory.filePath(QStringLiteral("tracks")));
    Tracks tracks(tracksDirectory.path());
    PlaceBackup backup(favorites, tracks);
    const auto existingTrack = directory.filePath(QStringLiteral("Existing.gpx"));
    QVERIFY(writeFile(existingTrack, waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(existingTrack)));
    // A history write failure must not leave the earlier track import behind.
    const auto trackArchive = directory.filePath(QStringLiteral("history-and-track.osf"));
    QVERIFY(writeFile(trackArchive, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"GPX","file":"tracks/New.gpx"},{"type":"SEARCH_HISTORY","file":"history.json"}]})"},
        {"tracks/New.gpx", waypointGroupGpx},
        {"history.json", R"({"items":[{"latitude":56.93,"longitude":24.15,"pointDescription":"location#Imported","lastAccessedTime":1}]})"}
    })));
    const auto blockedHistoryPath = directory.filePath(QStringLiteral("blocked-history.json"));
    SearchHistory blockedHistory(blockedHistoryPath);
    QVERIFY(QDir().mkdir(blockedHistoryPath));
    backup.setSearchHistory(&blockedHistory);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(trackArchive), false, true, false, false, true));
    QCOMPARE(tracks.rowCount(), 1);
    QCOMPARE(tracks.fileName(0), QStringLiteral("Existing.gpx"));
    QCOMPARE(blockedHistory.count(), 0);
    QCOMPARE(tracksDirectory.entryList({QStringLiteral("*.gpx")}, QDir::Files),
             QStringList{QStringLiteral("Existing.gpx")});
}

void FavoriteRestoreTest::resolvesGroupConflictsAfterReopen()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // Android detects groups from waypoint types even without points_groups.
    // Identity is name + category, not coordinates; duplicate names within an
    // incoming group are ignored, while a conflicting group gets a fresh name.
    const auto conflicts = directory.filePath(QStringLiteral("conflicts.osf"));
    const auto conflictGpx = QByteArrayLiteral(R"(<gpx version="1.1" xmlns:osmand="https://osmand.net">
        <wpt lat="1" lon="2"><name>Same</name><type>Walks</type></wpt>
        <wpt lat="3" lon="4"><name>Same</name><type>Walks</type></wpt>
        <wpt lat="5" lon="6"><name>Other</name><type>Walks (1)</type></wpt>
        <wpt lat="7" lon="8"><name>Default</name></wpt>
        <wpt lat="9" lon="10"><name>home</name><type>personal</type><extensions>
          <osmand:point_type>home</osmand:point_type></extensions></wpt>
        </gpx>)");
    QVERIFY(writeFile(conflicts, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"}]})"},
        {"favorites.gpx", conflictGpx}
    })));
    Favorites identity(directory.filePath(QStringLiteral("identity/favorites.gpx")));
    Tracks identityTracks(directory.filePath(QStringLiteral("identity/tracks")));
    PlaceBackup identityBackup(identity, identityTracks);
    QVERIFY(identity.add("Local", "Walks", {2, 1}));
    QVERIFY(identity.add("Local default", {}, {2, 1}));
    QVERIFY(identity.add("Old personal", "personal", {2, 1}));
    QVERIFY2(identityBackup.importArchive(QUrl::fromLocalFile(conflicts)), qPrintable(identityBackup.error()));
    QCOMPARE(identity.rowCount(), 6);
    QVERIFY(identity.groups().contains("Walks (1)"));
    QVERIFY(identity.groups().contains("Walks (2)"));
    QVERIFY(identity.groups().contains(" (1)"));
    Favorites reopenedIdentity(directory.filePath(QStringLiteral("identity/favorites.gpx")));
    QCOMPARE(reopenedIdentity.rowCount(), 6);
    QCOMPARE(reopenedIdentity.groups(), identity.groups());
    int sameCount = 0;
    for (int row = 0; row < reopenedIdentity.rowCount(); ++row) {
        const auto details = reopenedIdentity.favoriteDetails(row);
        QVERIFY(details.value("name").toString() != "Old personal");
        if (details.value("name").toString() == "Same") {
            ++sameCount;
            QCOMPARE(details.value("group").toString(), QStringLiteral("Walks (2)"));
            QCOMPARE(details.value("location").toPointF(), QPointF(2, 1));
        }
    }
    QCOMPARE(sameCount, 1);
}
