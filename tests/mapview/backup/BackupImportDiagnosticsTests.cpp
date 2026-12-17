#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "PlaceBackupFixtures.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"
#include "fixtures/WaypointGroup.h"
#include "places/Favorites.h"
#include "settings/ApplicationProfiles.h"
#include "tracks/Tracks.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

using MapViewTestSupport::waypointGroupGpx;
using namespace PlaceBackupFixtures;

void MapViewTest::rejectsBrokenPlaceBackup_data()
{
    using namespace MapDownloadFixtures;
    const auto archiveWithGpx = [](const QByteArray &favorites, const QByteArray &track) {
        return archiveBytes({
            {"items.json", androidBackupManifest}, {"favorites-Walks.gpx", favorites},
            {"tracks/Trips.osf/River.gpx", track}, {"general_settings.json", "{}"}
        });
    };
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("expectedError");
    QTest::newRow("non-zip") << QByteArray("invalid") << PlaceBackup::tr("This is not a supported OsmAnd backup.");
    QTest::newRow("duplicate manifest") << archiveBytes({
        {"items.json", androidBackupManifest}, {"items.json", androidBackupManifest},
        {"favorites-Walks.gpx", androidFavoriteGpx}, {"tracks/Trips.osf/River.gpx", waypointGroupGpx},
        {"general_settings.json", "{}"}
    }) << PlaceBackup::tr("This is not a supported OsmAnd backup.");
    auto truncated = archiveWithGpx(androidFavoriteGpx, waypointGroupGpx);
    truncated.truncate(truncated.lastIndexOf(QByteArrayLiteral("PK\x05\x06")));
    QTest::newRow("interrupted archive") << truncated << PlaceBackup::tr("This is not a supported OsmAnd backup.");
    QTest::newRow("missing track") << archiveBytes({
        {"items.json", androidBackupManifest}, {"favorites-Walks.gpx", androidFavoriteGpx},
        {"general_settings.json", "{}"}
    }) << PlaceBackup::tr("Could not read the backup's files.");
    QTest::newRow("missing selected global settings") << archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"GLOBAL","file":"general_settings.json"},
            {"type":"GPX","file":"/tracks/River.gpx","subtype":"gpx"}]})"},
        {"tracks/River.gpx", waypointGroupGpx}
    }) << PlaceBackup::tr("Could not read the backup's files.");
    QTest::newRow("duplicate track") << archiveBytes({
        {"items.json", androidBackupManifest}, {"favorites-Walks.gpx", androidFavoriteGpx},
        {"tracks/Trips.osf/River.gpx", waypointGroupGpx}, {"tracks/Trips.osf/River.gpx", waypointGroupGpx},
        {"general_settings.json", "{}"}
    }) << PlaceBackup::tr("Could not read the backup's files.");
    QTest::newRow("duplicate normalized track reference") << archiveBytes({
        {"items.json", R"({"version":3,"items":[
            {"type":"GPX","file":"tracks/River.gpx"},
            {"type":"GPX","file":"/tracks/River.gpx"}]})"},
        {"tracks/River.gpx", waypointGroupGpx}
    }) << PlaceBackup::tr("The backup contains an invalid or repeated entry.");
    QTest::newRow("traversal") << archiveBytes({
        {"items.json", R"({"items":[{"type":"GPX","file":"/tracks/../../River.gpx"}]})"},
        {"tracks/../../River.gpx", waypointGroupGpx}
    }) << PlaceBackup::tr("The backup contains an invalid or repeated entry.");
    QTest::newRow("invalid favorites") << archiveWithGpx("<gpx><wpt><name>Broken", waypointGroupGpx)
                                       << PlaceBackup::tr("Invalid favorites GPX: %1").arg(QStringLiteral("favorites-Walks.gpx"));
    QTest::newRow("invalid GPX structure") << archiveWithGpx(androidFavoriteGpx,
                                                            "<gpx><wpt><wpt/></wpt></gpx>")
                                           << PlaceBackup::tr("Invalid track GPX: %1").arg(
                                                  QStringLiteral("tracks/Trips.osf/River.gpx"));
}

void MapViewTest::rejectsBrokenPlaceBackup()
{
    QFETCH(QByteArray, bytes);
    QFETCH(QString, expectedError);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("favorites.gpx"));
    Favorites favorites(path);
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup backup(favorites, tracks);
    QVERIFY(favorites.add(QStringLiteral("Keep me"), {}, {24.15, 56.93}));
    const auto archive = directory.filePath(QStringLiteral("broken.osf"));
    QVERIFY(MapDownloadFixtures::writeFile(archive, bytes));
    QVERIFY(!backup.importArchive(QUrl::fromLocalFile(archive)));
    QCOMPARE(backup.error(), expectedError);
    QCOMPARE(favorites.rowCount(), 1);
    QCOMPARE(tracks.rowCount(), 0);
    const Favorites reopened(path);
    QCOMPARE(reopened.rowCount(), 1);
    QCOMPARE(reopened.favoriteDetails(0).value(QStringLiteral("name")).toString(), QStringLiteral("Keep me"));
}

void MapViewTest::reportsUnsupportedBackupContents()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("partial.osf");
    QVERIFY(writeFile(path, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"GPX","file":"/tracks/a.gpx","subtype":"gpx","splitType":"distance"},{"type":"GLOBAL","file":"general_settings.json"},{"type":"ACTIVE_MARKERS","file":"missing.json"}]})"},
        {"favorites.gpx", androidFavoriteGpx}, {"tracks/a.gpx", waypointGroupGpx},
        {"general_settings.json", R"({"future_setting":123})"}
    })));
    Favorites favorites(directory.filePath("favorites-local.gpx"));
    Tracks tracks(directory.filePath("tracks-local"));
    PlaceBackup backup(favorites, tracks);
    QVERIFY2(backup.importSelected(QUrl::fromLocalFile(path), true, true, true), qPrintable(backup.error()));
    QCOMPARE(favorites.rowCount(), 1);
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(backup.result().contains("ACTIVE_MARKERS"));
    QVERIFY(backup.result().contains("splitType"));
    QVERIFY(backup.result().contains("future_setting"));

    const auto pluginArchive = directory.filePath("plugin-profile.osf");
    QVERIFY(writeFile(pluginArchive, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"FAVOURITES","file":"favorites.gpx"},{"type":"PROFILE","pluginId":"ski","file":"missing-profile.json"}]})"},
        {"favorites.gpx", androidFavoriteGpx}
    })));
    QSettings settings(directory.filePath("profiles.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    Favorites selectedFavorites(directory.filePath("selected.gpx"));
    Tracks selectedTracks(directory.filePath("selected-tracks"));
    PlaceBackup selected(selectedFavorites, selectedTracks, &profiles);
    QVERIFY2(selected.importSelected(QUrl::fromLocalFile(pluginArchive), true, false, false, true), qPrintable(selected.error()));
    QCOMPARE(selectedFavorites.rowCount(), 1);
    QVERIFY2(selected.result().contains("plugin", Qt::CaseInsensitive), qPrintable(selected.result()));
    Favorites unselectedFavorites(directory.filePath("unselected.gpx"));
    Tracks unselectedTracks(directory.filePath("unselected-tracks"));
    PlaceBackup unselected(unselectedFavorites, unselectedTracks, &profiles);
    QVERIFY2(unselected.importSelected(QUrl::fromLocalFile(pluginArchive), true, false, false, false), qPrintable(unselected.error()));
    QCOMPARE(unselectedFavorites.rowCount(), 1);
    QVERIFY(!unselected.result().contains("plugin", Qt::CaseInsensitive));
}
