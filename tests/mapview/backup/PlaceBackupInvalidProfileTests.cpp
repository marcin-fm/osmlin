#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/backup/PlaceBackupFixtures.h"
#include "places/Favorites.h"
#include "settings/ApplicationProfiles.h"
#include "tracks/Tracks.h"

#include <QByteArray>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

void MapViewTest::rejectsInvalidProfileImportRows_data()
{
    QTest::addColumn<QByteArray>("profileMetadata");
    QTest::newRow("invalid owner")
        << QByteArray(R"("pluginId":{})");
    QTest::newRow("array preferences")
        << QByteArray(R"("prefs":[])");
    QTest::newRow("null preferences")
        << QByteArray(R"("prefs":null)");
    QTest::newRow("numeric file")
        << QByteArray(R"("file":17)");
    QTest::newRow("null file")
        << QByteArray(R"("file":null)");
}

void MapViewTest::rejectsInvalidProfileImportRows()
{
    QFETCH(QByteArray, profileMetadata);

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setActive(QStringLiteral("car"));
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);

    const auto manifest = QByteArray(R"json({"version":3,"items":[
        {"type":"FAVOURITES","file":"favorites.gpx"},
        {"type":"PROFILE","appMode":{"stringKey":"car"},)json")
        + profileMetadata + QByteArrayLiteral("}]}");
    const auto archive = directory.filePath(QStringLiteral("invalid-profile.osf"));
    QVERIFY(MapDownloadFixtures::writeFile(archive, MapDownloadFixtures::archiveBytes({
        {"items.json", manifest},
        {"favorites.gpx", PlaceBackupFixtures::androidFavoriteGpx}
    })));

    Favorites favorites(directory.filePath(QStringLiteral("favorites-local.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup backup(favorites, tracks, &profiles);
    const auto profileIds = [&profiles] {
        QStringList ids;
        for (const auto &entry : profiles.profiles())
            ids.append(entry.toMap().value(QStringLiteral("id")).toString());
        return ids;
    };
    const auto originalIds = profileIds();
    QVERIFY(originalIds.contains(QStringLiteral("car")));
    QVERIFY(!originalIds.contains(QStringLiteral("car_1")));

    const auto url = QUrl::fromLocalFile(archive);
    QVERIFY(!backup.importSelected(url, true, false, false, true));
    QCOMPARE(favorites.rowCount(), 0);
    QCOMPARE(profileIds(), originalIds);

    QVERIFY2(backup.importSelected(url, true, false, false, false), qPrintable(backup.error()));
    QCOMPARE(favorites.rowCount(), 1);
    QCOMPARE(profileIds(), originalIds);
}
