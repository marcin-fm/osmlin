#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"
#include "fixtures/WaypointGroup.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include <algorithm>

static void writeExtendedFolders(const QUrl &extraSource, const QByteArray &globalManifest,
                                 const QJsonObject &partialDate)
{
    using namespace MapDownloadFixtures;
    const QJsonObject extended{{"folderName", "Extended"},
        {"filters", QJsonArray{QJsonObject{{"filterType", "NAME"}, {"value", "river"},
            {"futureMetadata", QJsonObject{{"color", "blue"}}}}}}};
    const QJsonDocument extraSettings(QJsonObject{{"track_filters_settings_pref",
        QString::fromUtf8(QJsonDocument(QJsonArray{partialDate, extended}).toJson(QJsonDocument::Compact))}});
    QVERIFY(writeFile(extraSource.toLocalFile(), archiveBytes({
        {"items.json", globalManifest}, {"general_settings.json", extraSettings.toJson()}
    })));
}

static void verifyEditedFolderMetadata(QFile &persisted, const QJsonObject &partialDate)
{
    persisted.close();
    QVERIFY(persisted.open(QIODevice::ReadOnly));
    const auto folders = QJsonDocument::fromJson(persisted.readAll()).object();
    const auto partialSaved = folders.value("Partial day").toObject().value("android").toObject();
    QCOMPARE(partialSaved.value("futureMetadata"), partialDate.value("futureMetadata"));
    const auto partialFilters = partialSaved.value("filters").toArray();
    QVERIFY(std::any_of(partialFilters.begin(), partialFilters.end(), [](const QJsonValue &item) {
        const auto filter = item.toObject();
        return filter.value("filterType").toString() == "DATE_CREATION"
            && filter.value("valueFrom").toInteger() == qint64(1388586638305)
            && filter.value("valueTo").toInteger() == qint64(1420036231189);
    }));
    const auto filters = folders.value("Extended").toObject().value("android").toObject()
        .value("filters").toArray();
    QCOMPARE(filters.size(), 1);
    const auto filter = filters.first().toObject();
    QCOMPARE(filter.value("value").toString(), QStringLiteral("lake"));
    const QJsonObject expectedMetadata{{"color", "blue"}};
    QCOMPARE(filter.value("futureMetadata").toObject(), expectedMetadata);
}

void MapViewTest::roundTripsAndroidSmartFolderBackup()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = QUrl::fromLocalFile(directory.filePath(QStringLiteral("android.osf")));
    const auto records = R"({
        "track_filters_settings_pref":"[{\"folderName\":\"River walks\",\"creationTime\":1715850761874,\"filters\":[{\"filterType\":\"NAME\",\"value\":\"river\"},{\"filterType\":\"FOLDER\",\"selectedItems\":[\"Trips\"],\"isSelectAllItemsSelected\":false},{\"filterType\":\"LENGTH\",\"minValue\":0.0,\"maxValue\":700000.0,\"valueFrom\":1000.0,\"valueTo\":700000.0},{\"filterType\":\"DURATION\",\"minValue\":0,\"maxValue\":18000000,\"valueFrom\":0,\"valueTo\":7200000},{\"filterType\":\"MAX_ALTITUDE\",\"minValue\":0,\"maxValue\":12000,\"valueFrom\":100,\"valueTo\":3000},{\"filterType\":\"OTHER\",\"selectedParams\":[\"VISIBLE_ON_MAP\",\"WITH_WAYPOINTS\"]}]},{\"folderName\":\"Vehicle tracks\",\"creationTime\":1715850761874,\"organizeByParams\":{\"type\":\"LENGTH\",\"stepSize\":2000},\"filters\":[{\"filterType\":\"OTHER\",\"selectedParams\":[\"HAS_VEHICLE_METRICS\"]}]}]",
        "unrelated_android_setting":true
    })";
    const auto globalManifest = R"({"version":3,"items":[{"type":"GLOBAL","name":"general_settings"}]})";
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"android.osf/items.json", globalManifest}, {"android.osf/general_settings.json", records}
    })));
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(root);
    PlaceBackup backup(favorites, tracks);
    QVERIFY(tracks.smartFolders()->save({}, "River walks", {{"name", "local"}}));
    QVERIFY2(backup.importArchive(source), qPrintable(backup.error()));
    QCOMPARE(tracks.smartFolders()->names(), (QStringList{"River walks", "River walks (2)", "Vehicle tracks"}));
    const QVariantMap expected{{"name", "river"}, {"folder", "Trips"}, {"minDistance", 1000.0},
        {"maxDuration", 7200.0}, {"minAltitude", 100.0}, {"maxAltitude", 3000.0},
        {"visible", true}, {"waypoints", true}};
    QCOMPARE(tracks.smartFolders()->criteria("River walks (2)"), expected);
    // A present file field wins over name, including when it cannot be restored.
    const auto overriddenManifest = R"({"version":3,"items":[{"type":"GLOBAL","name":"general_settings","file":""}]})";
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"items.json", overriddenManifest}, {"general_settings.json", records}
    })));
    QVERIFY(!backup.importArchive(source));
    QCOMPARE(tracks.smartFolders()->criteria("River walks (2)"), expected);
    QVERIFY(tracks.smartFolders()->isSupported("River walks (2)"));
    const QVariantMap vehicleCriteria{{"vehicleMetrics", true}};
    QVERIFY(tracks.smartFolders()->isSupported("Vehicle tracks"));
    QCOMPARE(tracks.smartFolders()->criteria("Vehicle tracks"), vehicleCriteria);
    QVERIFY(tracks.smartFolders()->save({}, "Local date range",
        {{"from", "2024-06-02"}, {"to", "2024-07-07"}, {"minDuration", 0.0}, {"maxAltitude", -75.0}}));

    Tracks restarted(root);
    QCOMPARE(restarted.smartFolders()->criteria("Vehicle tracks"), vehicleCriteria);
    PlaceBackup reopened(favorites, restarted);
    const auto output = QUrl::fromLocalFile(directory.filePath(QStringLiteral("export.osf")));
    QVERIFY2(reopened.exportArchive(output), qPrintable(reopened.error()));
    Tracks restored(directory.filePath(QStringLiteral("restored")));
    PlaceBackup restore(favorites, restored);
    QVERIFY2(restore.importArchive(output), qPrintable(restore.error()));
    QCOMPARE(restored.smartFolders()->names(), restarted.smartFolders()->names());
    QCOMPARE(restored.smartFolders()->criteria("River walks (2)"), expected);
    QCOMPARE(restored.smartFolders()->criteria("Local date range"), restarted.smartFolders()->criteria("Local date range"));
    QCOMPARE(restored.smartFolders()->criteria("Vehicle tracks"), vehicleCriteria);

    QFile persisted(QDir(directory.filePath(QStringLiteral("restored"))).filePath("smart-folders.json"));
    QVERIFY(persisted.open(QIODevice::ReadOnly));
    const auto archived = QJsonDocument::fromJson(persisted.readAll()).object()
        .value("Vehicle tracks").toObject().value("android").toObject();
    const auto original = QJsonDocument::fromJson(QJsonDocument::fromJson(records).object()
        .value("track_filters_settings_pref").toString().toUtf8()).array().at(1).toObject();
    QCOMPARE(archived, original);

    // Android sub-day endpoints remain exact through edits, restart and export.
    const QJsonObject partialDate{{"folderName", "Partial day"},
        {"filters", QJsonArray{QJsonObject{{"filterType", "DATE_CREATION"},
            {"valueFrom", 1388586638305.0}, {"valueTo", 1420036231189.0}}}},
        {"futureMetadata", QJsonObject{{"version", 7}}}};
    const auto extraSource = QUrl::fromLocalFile(directory.filePath(QStringLiteral("extra.osf")));
    writeExtendedFolders(extraSource, globalManifest, partialDate);
    if (QTest::currentTestFailed())
        return;
    QVERIFY2(restore.importArchive(extraSource), qPrintable(restore.error()));
    QVERIFY(restored.smartFolders()->isSupported("Partial day"));
    auto partialCriteria = restored.smartFolders()->criteria("Partial day");
    QCOMPARE(partialCriteria.value("fromMillis").toLongLong(), qint64(1388586638305));
    QCOMPARE(partialCriteria.value("toMillis").toLongLong(), qint64(1420036231189));
    partialCriteria.insert("name", "walk");
    QVERIFY(restored.smartFolders()->save("Partial day", "Partial day", partialCriteria));
    QVERIFY(restored.smartFolders()->save("Extended", "Extended", {{"name", "lake"}}));

    Tracks extensionRestart(directory.filePath(QStringLiteral("restored")));
    QVERIFY(extensionRestart.smartFolders()->isSupported("Partial day"));
    QCOMPARE(extensionRestart.smartFolders()->criteria("Partial day"), partialCriteria);
    QCOMPARE(extensionRestart.smartFolders()->criteria("Extended").value("name").toString(),
             QStringLiteral("lake"));
    verifyEditedFolderMetadata(persisted, partialDate);
}

void MapViewTest::rejectsInvalidSmartFolderBackup()
{
    using namespace MapDownloadFixtures;
    using MapViewTestSupport::waypointGroupGpx;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = QUrl::fromLocalFile(directory.filePath(QStringLiteral("android.osf")));
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(root);
    PlaceBackup backup(favorites, tracks);
    const auto manifest = R"({"version":3,"items":[{"type":"GLOBAL","file":"general_settings.json"},
        {"type":"GPX","file":"/tracks/Hikes/River.gpx","subtype":"gpx"}]})";
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"items.json", manifest}, {"general_settings.json", R"({"track_filters_settings_pref":[{}]})"},
        {"tracks/Hikes/River.gpx", waypointGroupGpx}
    })));
    QVERIFY(!backup.importArchive(source));
    QVERIFY(backup.error().contains("smart folder"));
    QCOMPARE(tracks.rowCount(), 0);
    QVERIFY(tracks.folders().isEmpty());

    // Android decodes a nullable smart-folder list as an empty collection.
    QVERIFY(tracks.smartFolders()->save({}, "Existing", {{"name", "local"}}));
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"items.json", manifest}, {"general_settings.json", R"({"track_filters_settings_pref":"  null "})"},
        {"tracks/Hikes/River.gpx", waypointGroupGpx}
    })));
    QVERIFY2(backup.importArchive(source), qPrintable(backup.error()));
    QCOMPARE(tracks.smartFolders()->names(), QStringList{"Existing"});
    QCOMPARE(tracks.rowCount(), 1);
    Tracks reopened(root);
    QCOMPARE(reopened.smartFolders()->names(), QStringList{"Existing"});
    QVERIFY(tracks.removeTrack(0));
    QVERIFY(tracks.removeFolder(QStringLiteral("Hikes")));
    QVERIFY(tracks.smartFolders()->remove("Existing"));
    QVERIFY(QFile::remove(QDir(root).filePath("smart-folders.json")));

    // An unselected GLOBAL item must not prevent restoring the selected track.
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"items.json", manifest}, {"tracks/Hikes/River.gpx", waypointGroupGpx}
    })));
    QVERIFY2(backup.importSelected(source, false, true, false), qPrintable(backup.error()));
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(tracks.removeTrack(0));
    QVERIFY(tracks.removeFolder(QStringLiteral("Hikes")));

    const auto records = R"({"track_filters_settings_pref":"[{\"folderName\":\"Hikes\",\"filters\":[]}]"})";
    QVERIFY(writeFile(source.toLocalFile(), archiveBytes({
        {"items.json", manifest}, {"general_settings.json", records}, {"tracks/Hikes/River.gpx", waypointGroupGpx}
    })));
    const auto settings = QDir(root).filePath("smart-folders.json");
    QVERIFY(QDir().mkpath(settings));
    QVERIFY(!backup.importArchive(source));
    QVERIFY(backup.error().contains("smart folders"));
    QCOMPARE(tracks.rowCount(), 0);
    QVERIFY(tracks.folders().isEmpty());
    QVERIFY(tracks.smartFolders()->names().isEmpty());
}
