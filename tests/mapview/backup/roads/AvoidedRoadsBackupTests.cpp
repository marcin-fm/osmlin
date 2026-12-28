#include "MapViewTest.h"
#include "mapview/backup/roads/AvoidedRoadRestoreTest.h"
#include "backup/OsfArchive.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/backup/PlaceBackupFixtures.h"
#include "places/Favorites.h"
#include "routing/RoutePlanner.h"
#include "tracks/Tracks.h"

#include <QBuffer>
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPromise>
#include <QSet>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QtTest>

#include <optional>
#include <thread>

static QJsonArray importedRoad()
{
    return QJsonDocument::fromJson(R"({"items":[{"latitude":1,"longitude":2,"roadId":999,"name":"imported","appModeKey":"car"}]})").object().value("items").toArray();
}

void MapViewTest::avoidsRestoreDuringRoadLookupCompletion()
{
    const QTemporaryDir directory;
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setMaps({QUrl::fromLocalFile(directory.filePath("fixture.obf"))});
    const auto input = importedRoad();
    QPromise<std::optional<RouteProvider::Road>> promise;
    promise.start();
    planner.m_avoidedRoads.m_roadLookupPending = true;
    planner.m_avoidedRoads.m_discardRoadLookup = false;
    planner.m_avoidedRoads.m_roadLookup.setFuture(promise.future());
    int calls = 0;
    bool restored = true;
    const auto connection = QObject::connect(&planner, &RoutePlanner::canAvoidRoadChanged, &planner, [&] {
        ++calls;
        QStringList skipped;
        QString error;
        restored = planner.restoreAvoidedRoads(input, skipped, error);
    });
    promise.addResult(RouteProvider::Road{123, QPointF(24.1, 56.9), QStringLiteral("found")});
    promise.finish();
    QTRY_COMPARE(calls, 1);
    QObject::disconnect(connection);
    QVERIFY(!restored);
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 1);
    QStringList skipped;
    QString error;
    QVERIFY2(planner.restoreAvoidedRoads(input, skipped, error), qPrintable(error));
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    settings.sync();
    RoutePlanner reopened;
    reopened.setSettings(settings);
    QCOMPARE(reopened.avoidedRoadsForBackup().size(), 2);
}

void AvoidedRoadRestoreTest::changesProfileDuringLookupCompletion()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto input = importedRoad();
    QStringList skipped;
    QString error;
    QSettings secondSettings(directory.filePath("second.ini"), QSettings::IniFormat);
    secondSettings.setValue("unrelated", "sentinel");
    RoutePlanner changingProfile;
    changingProfile.setSettings(secondSettings);
    changingProfile.setMaps({QUrl::fromLocalFile(directory.filePath("fixture.obf"))});
    QPromise<std::optional<RouteProvider::Road>> secondPromise;
    secondPromise.start();
    changingProfile.m_avoidedRoads.m_roadLookupPending = true;
    changingProfile.m_avoidedRoads.m_discardRoadLookup = false;
    changingProfile.m_avoidedRoads.m_roadLookup.setFuture(secondPromise.future());
    int profileCallbacks = 0;
    const auto profileConnection = QObject::connect(&changingProfile, &RoutePlanner::canAvoidRoadChanged,
        &changingProfile, [&] {
            if (profileCallbacks++ == 0)
                changingProfile.setProfile(QStringLiteral("bicycle"));
        });
    secondPromise.addResult(RouteProvider::Road{456, QPointF(24.2, 56.8), QStringLiteral("stale")});
    secondPromise.finish();
    QTRY_VERIFY(profileCallbacks > 0);
    QObject::disconnect(profileConnection);
    QCOMPARE(changingProfile.profile(), QStringLiteral("bicycle"));
    QVERIFY(changingProfile.avoidedRoadsForBackup().isEmpty());
    QVERIFY(!secondSettings.contains("routing/avoidedRoads/car"));
    QVERIFY(!secondSettings.contains("routing/avoidedRoads/bicycle"));
    QCOMPARE(secondSettings.value("unrelated").toString(), QStringLiteral("sentinel"));
    QVERIFY2(changingProfile.restoreAvoidedRoads(input, skipped, error), qPrintable(error));
    QCOMPARE(changingProfile.avoidedRoadsForBackup().size(), 1);
}

void AvoidedRoadRestoreTest::changesMapsDuringLookupCompletion()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings mapSettings(directory.filePath("map.ini"), QSettings::IniFormat);
    RoutePlanner changingMap;
    changingMap.setSettings(mapSettings);
    changingMap.setMaps({QUrl::fromLocalFile(directory.filePath("fixture.obf"))});
    QPromise<std::optional<RouteProvider::Road>> mapPromise;
    mapPromise.start();
    changingMap.m_avoidedRoads.m_roadLookupPending = true;
    changingMap.m_avoidedRoads.m_discardRoadLookup = false;
    changingMap.m_avoidedRoads.m_roadLookup.setFuture(mapPromise.future());
    int mapCallbacks = 0;
    const auto mapConnection = QObject::connect(&changingMap, &RoutePlanner::canAvoidRoadChanged,
        &changingMap, [&] {
            if (mapCallbacks++ == 0)
                changingMap.setMaps({QUrl::fromLocalFile(directory.filePath("other.obf"))});
        });
    mapPromise.addResult(RouteProvider::Road{789, QPointF(24.2, 56.8), QStringLiteral("stale")});
    mapPromise.finish();
    QTRY_VERIFY(mapCallbacks > 0);
    QObject::disconnect(mapConnection);
    QVERIFY(changingMap.avoidedRoadsForBackup().isEmpty());
    QVERIFY(!mapSettings.contains("routing/avoidedRoads/car"));
}


namespace {
constexpr auto avoidedRoadsJson = R"({"items":[{"latitude":56.9,"longitude":24.1,"roadId":123,"name":"A","appModeKey":"car"},{"latitude":57.1,"longitude":24.3,"roadId":456,"name":"B","appModeKey":"bicycle"},{"latitude":1,"longitude":2,"roadId":789,"name":"C","appModeKey":"custom"},{"latitude":1,"longitude":2,"roadId":790,"name":"D","appModeKey":"car","direction":1.5}]})";
}

void AvoidedRoadRestoreTest::rejectsUnsafeAvoidedRoadPlans()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    const auto input = QJsonDocument::fromJson(avoidedRoadsJson).object().value("items").toArray();
    auto duplicate = input.at(1).toObject();
    duplicate.insert("roadId", input.first().toObject().value("roadId"));
    duplicate.insert("appModeKey", QStringLiteral("car"));
    QStringList duplicateSkipped;
    QString duplicateError;
    QVERIFY(!planner.restoreAvoidedRoads(QJsonArray{input.first(), duplicate}, duplicateSkipped, duplicateError));
    QVERIFY(!duplicateError.isEmpty());
    QVERIFY(duplicateSkipped.isEmpty());
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("routing/avoidedRoads/car")));

    bool foreignThread = false;
    bool rejectedRestore = false;
    bool reportedError = false;
    std::thread otherThread([&] {
        foreignThread = QThread::currentThread() != planner.thread();
        QStringList skipped;
        QString error;
        rejectedRestore = !planner.restoreAvoidedRoads(input, skipped, error);
        reportedError = !error.isEmpty();
    });
    otherThread.join();
    QVERIFY(foreignThread);
    QVERIFY(rejectedRestore);
    QVERIFY(reportedError);
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("routing/avoidedRoads/car")));
    planner.m_avoidedRoads.m_roadLookupPending = true;
    QStringList pendingSkipped;
    QString pendingError;
    AvoidedRoads::Plan pendingPlan;
    QVERIFY(!planner.m_avoidedRoads.plan(input, pendingSkipped, pendingError, pendingPlan));
    QVERIFY(!pendingError.isEmpty());
    QVERIFY(!planner.restoreAvoidedRoads(input, pendingSkipped, pendingError));
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("routing/avoidedRoads/car")));
    planner.m_avoidedRoads.m_roadLookupPending = false;
    AvoidedRoads::Plan plan;
    QStringList skipped;
    QString planError;
    QVERIFY(planner.m_avoidedRoads.plan(input, skipped, planError, plan));
    QCOMPARE(plan.updates.size(), 2);
    QVERIFY(plan.absent.contains(QStringLiteral("routing/avoidedRoads/car")));
    QVERIFY(!settings.contains(QStringLiteral("routing/avoidedRoads/car")));
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());
    QCOMPARE(plan.updates.value(QStringLiteral("routing/avoidedRoads/car")).first().toMap().value("location").toPointF(), QPointF(24.1, 56.9));
}

void MapViewTest::roundTripsAvoidedRoadsBackup()
{
    using namespace MapDownloadFixtures;
    using PlaceBackupFixtures::androidFavoriteGpx;
    const QTemporaryDir directory;
    const auto source = directory.filePath("android.osf");
    const auto manifest = R"({"version":3,"items":[{"type":"AVOID_ROADS","file":"avoid_roads.json"},{"type":"FAVOURITES","file":"favorites.gpx"}]})";
    const auto roads = avoidedRoadsJson;
    QVERIFY(writeFile(source, archiveBytes({{"items.json", manifest}, {"avoid_roads.json", roads}, {"favorites.gpx", androidFavoriteGpx}})));
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    backup.setRoutePlanner(&planner);
    {
        QSettings namedSettings(directory.filePath("named.ini"), QSettings::IniFormat);
        RoutePlanner namedPlanner;
        namedPlanner.setSettings(namedSettings);
        PlaceBackup namedBackup(favorites, tracks);
        namedBackup.setRoutePlanner(&namedPlanner);
        const auto named = directory.filePath("named-roads.osf");
        QVERIFY(writeFile(named, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"AVOID_ROADS","name":"legacy"}]})"},
            {"legacy.json", roads}
        })));
        QVERIFY2(namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, true), qPrintable(namedBackup.error()));
        QCOMPARE(namedPlanner.avoidedRoadsForBackup().size(), 2);
        const auto namedState = namedPlanner.avoidedRoadsForBackup();
        QVERIFY(writeFile(named, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"AVOID_ROADS","name":"missing"}]})"}
        })));
        QVERIFY(!namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, true));
        QCOMPARE(namedPlanner.avoidedRoadsForBackup(), namedState);
        QVERIFY(writeFile(named, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"AVOID_ROADS","name":"../escape"}]})"},
            {"../escape.json", roads}
        })));
        QVERIFY(!namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, true));
        QCOMPARE(namedPlanner.avoidedRoadsForBackup(), namedState);
        QVERIFY(writeFile(named, archiveBytes({
            {"items.json", R"({"version":3,"items":[{"type":"AVOID_ROADS","name":"missing","file":"actual.json"}]})"},
            {"actual.json", R"({"items":[{"latitude":48,"longitude":16,"roadId":987,"name":"Distinct","appModeKey":"car"}]})"}
        })));
        QVERIFY2(namedBackup.importSelected(QUrl::fromLocalFile(named), false, false, false, false, false, false, false, true), qPrintable(namedBackup.error()));
        QCOMPARE(namedPlanner.avoidedRoadsForBackup().size(), 3);
    }
    planner.m_calculationLifecycle.finishInitialization(true);
    const auto sessionKey = QStringLiteral("navigation/activeRoute");
    const QVariantMap savedSession{{QStringLiteral("paused"), true}, {QStringLiteral("destination"), QStringLiteral("sentinel")}};
    settings.setValue(sessionKey, savedSession);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(source), false, false, false, false, false, false, false, true));
    QVERIFY(!backup.error().isEmpty());
    QCOMPARE(settings.value(sessionKey).toMap(), savedSession);
    QVERIFY(!settings.contains(QStringLiteral("routing/avoidedRoads/car")));
    QVERIFY(planner.avoidedRoadsForBackup().isEmpty());
    QVERIFY(planner.guidancePaused());
    planner.m_calculationLifecycle.resetPresentation(true);
    int reentrantCalls = 0;
    bool reentrantRestoreSucceeded = false;
    const auto nestedRoad = QJsonDocument::fromJson(R"({"items":[{"latitude":1,"longitude":2,"roadId":999,"name":"new","appModeKey":"car"}]})").object().value("items").toArray();
    const auto connection = QObject::connect(&planner, &RoutePlanner::avoidedRoadsChanged, &planner, [&] {
        ++reentrantCalls;
        planner.removeAvoidedRoad(0);
        QStringList nestedSkipped;
        QString nestedError;
        reentrantRestoreSucceeded = planner.restoreAvoidedRoads(nestedRoad, nestedSkipped, nestedError);
    });
    QVERIFY2(backup.importSelected(QUrl::fromLocalFile(source), false, false, false, false, false, false, false, true), qPrintable(backup.error()));
    QObject::disconnect(connection);
    QCOMPARE(reentrantCalls, 1);
    QVERIFY(!reentrantRestoreSucceeded);
    QVERIFY(backup.result().contains("custom"));
    QVERIFY(backup.result().contains("directional"));
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    const auto carSnapshot = planner.optionsForProfile(QStringLiteral("car"));
    const auto bicycleSnapshot = planner.optionsForProfile(QStringLiteral("bicycle"));
    QCOMPARE(carSnapshot.avoidedRoads.size(), 1);
    QCOMPARE(bicycleSnapshot.avoidedRoads.size(), 1);
    QCOMPARE(carSnapshot.avoidedRoads.first().id, qint64(123));
    QCOMPARE(bicycleSnapshot.avoidedRoads.first().id, qint64(456));
    AvoidedRoads::Plan secondPlan;
    QStringList secondSkipped;
    QString secondError;
    QVERIFY(planner.m_avoidedRoads.plan(nestedRoad, secondSkipped, secondError, secondPlan));
    const auto carKey = QStringLiteral("routing/avoidedRoads/car");
    QCOMPARE(secondPlan.originals.value(carKey), settings.value(carKey));
    QCOMPARE(secondPlan.updates.value(carKey).size(), 2);
    QCOMPARE(settings.value(carKey).toList().size(), 1);
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    QCOMPARE(favorites.rowCount(), 0);
    QSettings reopenedSettings(directory.filePath("settings.ini"), QSettings::IniFormat);
    RoutePlanner reopened;
    reopened.setSettings(reopenedSettings);
    QCOMPARE(reopened.avoidedRoadsForBackup().size(), 2);
    const auto output = directory.filePath("export.osf");
    QVERIFY2(backup.exportSelected(QUrl::fromLocalFile(output), false, false, false, false, false, false, false, true), qPrintable(backup.error()));
    const auto exported = OsfArchive::readManifest(output).value("items").toArray();
    QCOMPARE(exported.size(), 1);
    QCOMPARE(exported.at(0).toObject().value("type").toString(), QStringLiteral("AVOID_ROADS"));
    auto zip = OsfArchive::openZip(output);
    QVERIFY(zip);
    archive_entry *header = nullptr;
    QByteArray payload;
    while (archive_read_next_header(zip.get(), &header) == ARCHIVE_OK) {
        if (OsfArchive::zipEntryPath(header) != QStringLiteral("avoid_roads.json"))
            continue;
        QBuffer buffer(&payload);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(OsfArchive::extract(zip.get(), buffer, 1024 * 1024));
    }
    const auto exportedRoads = QJsonDocument::fromJson(payload).object().value("items").toArray();
    QCOMPARE(exportedRoads.size(), 2);
    QSet<QString> modes;
    for (const auto &road : exportedRoads)
        modes.insert(road.toObject().value("appModeKey").toString());
    QCOMPARE(modes, (QSet<QString>{QStringLiteral("car"), QStringLiteral("bicycle")}));
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(output), false, false, false, false, false, false, false, true));
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    const auto malformed = directory.filePath("bad.osf");
    QVERIFY(writeFile(malformed, archiveBytes({{"items.json", manifest}, {"avoid_roads.json", R"({"items":[{"latitude":1,"longitude":2,"roadId":1000,"name":"valid","appModeKey":"car"},{"latitude":999,"longitude":2,"roadId":1,"name":"bad","appModeKey":"car"}]})"}, {"favorites.gpx", androidFavoriteGpx}})));
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(malformed), false, false, false, false, false, false, false, true));
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    QVERIFY(!backup.importSelected(QUrl::fromLocalFile(source), true, false, false, false, false, false, false, true));
    QCOMPARE(favorites.rowCount(), 0);
    QVERIFY2(backup.importSelected(QUrl::fromLocalFile(source), true, false, false), qPrintable(backup.error()));
    QCOMPARE(favorites.rowCount(), 1);
    Favorites emptyFavorites(directory.filePath("empty-favorites.gpx"));
    PlaceBackup emptyBackup(emptyFavorites, tracks);
    emptyBackup.setRoutePlanner(&planner);
    const auto emptyRoads = directory.filePath("empty-roads.osf");
    QVERIFY(writeFile(emptyRoads, archiveBytes({{"items.json", manifest}, {"avoid_roads.json", "{}"}, {"favorites.gpx", androidFavoriteGpx}})));
    QVERIFY2(emptyBackup.importSelected(QUrl::fromLocalFile(emptyRoads), true, false, false, false, false, false, false, true), qPrintable(emptyBackup.error()));
    QCOMPARE(emptyFavorites.rowCount(), 1);
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    settings.sync();
    const auto roadKeys = settings.allKeys();
    QVariantMap roadSettings;
    for (const auto &key : roadKeys)
        roadSettings.insert(key, settings.value(key));
    const auto roadSnapshot = planner.avoidedRoadsForBackup();
    const auto emptyRoadOnly = directory.filePath("empty-road-only.osf");
    const QByteArray roadManifest = R"({"version":3,"items":[{"type":"AVOID_ROADS","file":"avoid_roads.json"}]})";
    for (const QByteArray &payload : {QByteArray("{}"), QByteArray(R"({"items":[]})")}) {
        QVERIFY(writeFile(emptyRoadOnly, archiveBytes({{"items.json", roadManifest}, {"avoid_roads.json", payload}})));
        QVERIFY2(emptyBackup.importSelected(QUrl::fromLocalFile(emptyRoadOnly), false, false, false, false, false, false, false, true), qPrintable(emptyBackup.error()));
        QCOMPARE(planner.avoidedRoadsForBackup(), roadSnapshot);
        settings.sync();
        QCOMPARE(settings.allKeys(), roadKeys);
        for (const auto &key : roadKeys)
            QCOMPARE(settings.value(key), roadSettings.value(key));
    }
    QVERIFY(writeFile(emptyRoadOnly, archiveBytes({{"items.json", roadManifest}, {"avoid_roads.json", R"({"items":null})"}})));
    QVERIFY(!emptyBackup.importSelected(QUrl::fromLocalFile(emptyRoadOnly), false, false, false, false, false, false, false, true));
    QCOMPARE(planner.avoidedRoadsForBackup(), roadSnapshot);
    settings.sync();
    QCOMPARE(settings.allKeys(), roadKeys);
    for (const auto &key : roadKeys)
        QCOMPARE(settings.value(key), roadSettings.value(key));
    const auto invalidRoads = directory.filePath("invalid-roads.osf");
    QVERIFY(writeFile(invalidRoads, archiveBytes({{"items.json", manifest}, {"avoid_roads.json", R"({"items":null})"}, {"favorites.gpx", androidFavoriteGpx}})));
    QVERIFY(!emptyBackup.importSelected(QUrl::fromLocalFile(invalidRoads), true, false, false, false, false, false, false, true));
    QCOMPARE(emptyFavorites.rowCount(), 1);
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 2);
    QVERIFY(planner.restoreAvoidedRoads(nestedRoad, secondSkipped, secondError));
    QCOMPARE(planner.avoidedRoadsForBackup().size(), 3);
    QCOMPARE(carSnapshot.avoidedRoads.size(), 1);
    QCOMPARE(planner.optionsForProfile(QStringLiteral("car")).avoidedRoads.size(), 2);
    RoutePlanner finalReopened;
    finalReopened.setSettings(settings);
    QCOMPARE(finalReopened.avoidedRoadsForBackup().size(), 3);
}
