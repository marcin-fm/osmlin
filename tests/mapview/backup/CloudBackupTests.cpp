#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "cloud/CloudReconciliationTest.h"
#include "mapview/backup/CloudBackupTestSupport.h"
#include "mapview/backup/CloudServer.h"
#include "mapview/backup/CloudTouch.h"
#include "mapview/TestSupport.h"
#include "fixtures/WaypointGroup.h"
#include "places/Favorites.h"
#include "places/MapMarkers.h"
#include "tracks/Tracks.h"
#include "backup/CloudBackup.h"
#include "backup/CloudGpx.h"
#include "backup/PlaceBackup.h"
#include "search/SearchHistory.h"
#include "settings/ApplicationProfiles.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QByteArray>
#include <QAccessible>
#include <QCryptographicHash>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QProcess>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

#include <functional>
#include <limits>

using namespace MapViewTestSupport;
using CloudBackupTestSupport::CloudServer;
using CloudBackupTestSupport::tapControl;
using CloudBackupTestSupport::deliverTap;
using CloudBackupTestSupport::TapInputMode;
using CloudBackupTestSupport::prepareCloudFavoriteAutoSync;
using CloudBackupTestSupport::uploadedData;
using CloudBackupTestSupport::cloudInventory;

void MapViewTest::uploadsCloudProfile()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks, &profiles);
    const auto profileId = profiles.active();
    const auto archivePath = directory.filePath("profile.osf");
    QVERIFY(profiles.exportProfile(QUrl::fromLocalFile(archivePath)).isEmpty());
    const auto exported = ProfileArchive::read(archivePath);
    QVERIFY(exported.has_value());
    QCOMPARE(exported->size(), 1);
    const auto profile = exported->first();
    QCOMPARE(profile.id, profileId);
    const auto item = local.prepareCloudItem("PROFILE", profileId);
    QVERIFY(!item.data.isEmpty());
    QCOMPARE(item.name, QStringLiteral("profile_%1.json").arg(profile.id));
    QCOMPARE(QJsonDocument::fromJson(item.data).object(), profile.preferences);
    QCOMPARE(QJsonDocument::fromJson(item.info).object(), ProfileArchive::manifestItem(profile));
    QVERIFY(local.prepareCloudItem("PROFILE", "missing-profile").data.isEmpty());
    for (const auto &unsafe : {QStringLiteral("../escape"), QStringLiteral("a/b"),
                              QStringLiteral("a\\b"), QStringLiteral("a.json"), QStringLiteral("")}) {
        auto invalid = profile;
        invalid.id = unsafe;
        QVERIFY(ProfileArchive::manifestItem(invalid).isEmpty());
        QVERIFY(local.prepareCloudItem("PROFILE", unsafe).data.isEmpty());
    }
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.upload("PROFILE", profileId);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.at(2).fields.queryItemValue("type"), QStringLiteral("PROFILE"));
    QCOMPARE(uploadedData(server.requests.at(2), item.name.toUtf8()), item.data);
    QCOMPARE(uploadedData(server.requests.at(3), (item.name + ".info").toUtf8()), item.info);
    const auto after = local.prepareCloudItem("PROFILE", profileId);
    QCOMPARE(after.data, item.data);
    QCOMPARE(after.info, item.info);
}

static void serveSyncRestart(CloudServer &fixture)
{
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray favorite = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})";
    const QByteArray both = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"source.gpx","filesize":100,"updatetimems":1235}]})";
    fixture.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", favorite}, {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", both},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", both},
        {"200 OK", both}
    };
}

static void runSyncProcess(CloudServer &fixture, const QTemporaryDir &directory, const QString &step)
{
    QProcess child;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("OSMLIN_CLOUD_RESTART_PHASE", step);
    environment.insert("OSMLIN_CLOUD_RESTART_DIR", directory.path());
    environment.insert("OSMLIN_CLOUD_RESTART_ENDPOINT", fixture.endpoint().toString());
    child.setProcessEnvironment(environment);
    child.start(QCoreApplication::applicationFilePath(), {"cloudSyncProcessRestart"});
    QTRY_VERIFY_WITH_TIMEOUT(child.state() == QProcess::NotRunning, 30000);
    const auto output = child.readAllStandardOutput() + child.readAllStandardError();
    QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
}

void MapViewTest::cloudSyncProcessRestart()
{
    const auto phase = qEnvironmentVariable("OSMLIN_CLOUD_RESTART_PHASE");
    if (!phase.isEmpty()) {
        const QDir directory(qEnvironmentVariable("OSMLIN_CLOUD_RESTART_DIR"));
        QSettings prefs(directory.filePath("sync.ini"), QSettings::IniFormat);
        Favorites favorites(directory.filePath("favorites.gpx"));
        Tracks tracks(directory.filePath("tracks"));
        PlaceBackup local(favorites, tracks);
        if (phase == "first") {
            const auto source = directory.filePath("source.gpx");
            QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
            QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
            QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
        } else {
            QCOMPARE(tracks.rowCount(), 1);
            QVERIFY(favorites.groups().contains("Trips"));
        }
        CloudBackup sync(prefs, QUrl(qEnvironmentVariable("OSMLIN_CLOUD_RESTART_ENDPOINT")));
        sync.setLocalBackup(local);
        sync.begin("process-restart@example.org", true);
        QTRY_VERIFY(sync.state() == CloudBackup::SignedIn && !sync.busy());
        if (phase == "first") {
            sync.setSyncCategoryEnabled("GPX", true);
            sync.setSyncCategoryEnabled("FAVOURITES", true);
            sync.setAutoSync(true);
        } else {
            QVERIFY(sync.autoSync());
            QVERIFY(sync.lastSyncTime() > 0);
        }
        sync.syncNow();
        QTRY_VERIFY(!sync.busy());
        QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
        prefs.sync();
        QCOMPARE(prefs.status(), QSettings::NoError);
        return;
    }

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CloudServer fixture;
    QVERIFY(fixture.listen(QHostAddress::LocalHost));
    serveSyncRestart(fixture);
    for (const auto &step : {QStringLiteral("first"), QStringLiteral("second")}) {
        runSyncProcess(fixture, directory, step);
        if (QTest::currentTestFailed())
            return;
    }
    QCOMPARE(fixture.requests.size(), 10); // second process only signs in and lists
}

void MapViewTest::cloudTrackRestoreDoesNotRepeatSettingsNotification()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"Trip.gpx.info","filesize":100,"updatetimems":1235}]})";
    const QByteArray info = R"({"type":"GPX","file":"/tracks/Trip.gpx","color":"#ff0033aa","width":"thin","split_type":"time","split_interval":60})";
    server.results = {{"200 OK", R"({"id":"1","accesstoken":"token"})"},
                      {"200 OK", inventory},
                      {"200 OK", CloudGpx::encodeGzip(waypointGroupGpx)},
                      {"200 OK", CloudGpx::encodeGzip(info)}};
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setAutoSync(true);
    cloud.m_schedule.m_syncTimer.stop();
    QSignalSpy changed(&local, &PlaceBackup::cloudItemsChanged);
    QSignalSpy settingsChanged(&tracks, &Tracks::backupSettingsChanged);
    cloud.restore(cloud.files().first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(tracks.rowCount(), 1);
    QCOMPARE(tracks.appearance(0).value("width").toString(), QStringLiteral("thin"));
    QVERIFY(settingsChanged.size() > 0);
    QCOMPARE(changed.size(), 1); // The new local copy, not its imported metadata.
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    QCOMPARE(cloud.m_schedule.m_syncTimer.interval(), 60000);
}

void MapViewTest::warnsManualCloudUploadMayHaveSucceeded()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"400 Bad Request", R"({"error":{"errorCode":108,"message":"Maximum size of OsmAnd Cloud exceeded 5120 MB. Please contact support in order to investigate possible solutions."}})"},
        {"400 Bad Request", R"({"error":{"errorCode":108,"message":"Maximum size of OsmAnd Cloud exceeded <b>10 GB</b>."}})"},
        {"400 Bad Request", R"({"error":{"errorCode":108}})"}
    };
    server.truncatedResponse = 3;
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());

    cloud.upload("FAVOURITES", "Trips");
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 3);
    QVERIFY(cloud.error().contains("may have succeeded"));
    QVERIFY(cloud.error().contains("Review cloud versions"));
    QVERIFY(cloud.result().isEmpty());

    cloud.upload("FAVOURITES", "Trips");
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QCOMPARE(cloud.error(), QStringLiteral("The OsmAnd Cloud storage limit of 5120 MB has been reached."));
    QVERIFY(cloud.result().isEmpty());

    for (int requestCount : {5, 6}) {
        cloud.upload("FAVOURITES", "Trips");
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(server.requests.size(), requestCount);
        QCOMPARE(cloud.error(), QStringLiteral("The OsmAnd Cloud storage limit has been reached."));
        QVERIFY(cloud.result().isEmpty());
    }
}

void MapViewTest::reviewsUnconfirmedManualCloudVersion()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("Trip.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.setAppearance(0, QStringLiteral("#0033aa"), QStringLiteral("thin")));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok"})"}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":123})"},
        {"200 OK", R"({"status":"ok","updatetime":0})"}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":123.5})"}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":"124"})"},
        {"200 OK", R"({"status":"ok","updatetime":125})"}, {"200 OK", empty}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    const auto name = tracks.fileName(0);
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QCOMPARE(server.requests.last().path, QStringLiteral("/userdata/list-files"));
    QVERIFY(cloud.error().contains(QStringLiteral("may have succeeded")));
    QVERIFY(cloud.result().isEmpty());
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 7);
    QVERIFY(cloud.error().contains(QStringLiteral("appearance")));
    QVERIFY(cloud.result().isEmpty());
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 9);
    QVERIFY(cloud.error().contains(QStringLiteral("may have succeeded")));
    QVERIFY(cloud.result().isEmpty());
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 12);
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.result().contains(name));
    QVERIFY(cloud.lastManualUploadTime() > 0);
}

namespace {
void verifyManualTrackUpload(const CloudServer &server, PlaceBackup &local, const QString &name)
{
    const auto request = server.requests.at(6);
    QCOMPARE(request.method, QByteArray("POST"));
    QCOMPARE(request.path, QStringLiteral("/userdata/upload-file"));
    QCOMPARE(request.fields.queryItemValue("type"), QStringLiteral("GPX"));
    QCOMPARE(request.fields.queryItemValue("name", QUrl::FullyDecoded), name);
    QCOMPARE(request.fields.queryItemValue("deviceid"), QStringLiteral("33"));
    QCOMPARE(request.fields.queryItemValue("accessToken", QUrl::FullyDecoded), QStringLiteral("test+token/?&"));
    QCOMPARE(request.fields.queryItemValue("autoSync"), QStringLiteral("false"));
    QVERIFY(request.fields.queryItemValue("clienttime").toLongLong() > 0);
    QCOMPARE(uploadedData(request, name.toUtf8()), local.prepareCloudItem("GPX", name).data);
    const auto sidecar = server.requests.at(7);
    const auto infoName = name + QStringLiteral(".info");
    QCOMPARE(sidecar.fields.queryItemValue("name", QUrl::FullyDecoded), infoName);
    const auto metadata = QJsonDocument::fromJson(uploadedData(sidecar, infoName.toUtf8())).object();
    QCOMPARE(metadata.value("file").toString(), QStringLiteral("/tracks/") + name);
    QCOMPARE(metadata.value("color").toString(), QStringLiteral("#0033aa"));
    QCOMPARE(metadata.value("width").toString(), QStringLiteral("thin"));
    QCOMPARE(metadata.value("split_type").toString(), QStringLiteral("distance"));
    QCOMPARE(metadata.value("split_interval").toDouble(), 125.5);
}

void verifyFavoriteGroupUpload(const CloudServer &server)
{
    const auto group = server.requests.at(9);
    QCOMPARE(group.fields.queryItemValue("type"), QStringLiteral("FAVOURITES"));
    QCOMPARE(group.fields.queryItemValue("name", QUrl::FullyDecoded), QStringLiteral("favorites-Trips_%_North.gpx"));
    const auto data = uploadedData(group, "favorites-Trips_%_North.gpx");
    QVERIFY(data.contains("Campsite"));
    QVERIFY(data.contains("Trips/North"));
    QVERIFY(!data.contains("Other place"));
}
}

void MapViewTest::uploadsCloudGpxAndFavoriteGroup()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("River & Hill.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test+token/?&"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"status":"failed"})"},
        {"200 OK", R"({"status":"ok","updatetime":1785339600004})"},
        {"500 Unavailable", R"({})"},
        {"200 OK", cloudInventory},
        {"200 OK", R"({"status":"ok","updatetime":1785339600005})"},
        {"200 OK", R"({"status":"ok","updatetime":1785339600006})"},
        {"200 OK", cloudInventory},
        {"200 OK", R"({"status":"ok","updatetime":1785339600007})"},
        {"503 Unavailable", R"({})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    QSignalSpy localChanged(&cloud, &CloudBackup::localItemsChanged);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.setAppearance(0, QStringLiteral("#0033aa"), QStringLiteral("thin")));
    QVERIFY(tracks.setSplitOptions(0, QStringLiteral("distance"), 125.5));
    QVERIFY(favorites.add(QStringLiteral("Campsite"), QStringLiteral("Trips/North"), {24.11, 56.94}));
    QVERIFY(favorites.add(QStringLiteral("Other place"), QStringLiteral("Trip south"), {24.12, 56.95}));
    QCOMPARE(cloud.localItems().size(), 3);
    QVERIFY(localChanged.size() >= 3);
    const auto name = tracks.fileName(0);
    cloud.upload(QStringLiteral("GPX"), name);
    QVERIFY(server.requests.isEmpty());
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    cloud.upload(QStringLiteral("GPX"), QStringLiteral("Missing.gpx"));
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(server.requests.size(), 2);

    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 3);
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.result().isEmpty());

    cloud.upload(QStringLiteral("GPX"), name);
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 6);
    QVERIFY(cloud.error().contains(QStringLiteral("appearance upload could not be confirmed")));
    QVERIFY(cloud.error().contains(QStringLiteral("Review cloud versions")));
    QVERIFY(cloud.result().isEmpty());
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    QCOMPARE(cloud.files().size(), 3);

    const auto uploadStarted = QDateTime::currentMSecsSinceEpoch();
    cloud.upload(QStringLiteral("GPX"), name);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 9);
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.result().contains(name));
    QVERIFY(cloud.lastManualUploadTime() >= uploadStarted);
    QVERIFY(cloud.lastManualUploadTime() <= QDateTime::currentMSecsSinceEpoch());
    {
        QSettings reopenedSettings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        CloudServer reopenedServer;
        QVERIFY(reopenedServer.listen(QHostAddress::LocalHost));
        reopenedServer.results = {{"200 OK", R"({"id":"34","accesstoken":"token"})"},
                                  {"200 OK", R"({"allFiles":[]})"},
                                  {"200 OK", R"({"id":"35","accesstoken":"token"})"},
                                  {"200 OK", R"({"allFiles":[]})"}};
        CloudBackup reopened(reopenedSettings, reopenedServer.endpoint());
        reopened.begin(QStringLiteral("TEST@example.org"), true);
        QTRY_VERIFY(reopened.state() == CloudBackup::SignedIn && !reopened.busy());
        QCOMPARE(reopened.lastManualUploadTime(), cloud.lastManualUploadTime());
        reopened.signOut();
        reopened.begin(QStringLiteral("other@example.org"), true);
        QTRY_VERIFY(reopened.state() == CloudBackup::SignedIn && !reopened.busy());
        QCOMPARE(reopened.lastManualUploadTime(), 0);
    }
    verifyManualTrackUpload(server, local, name);
    if (QTest::currentTestFailed())
        return;

    cloud.upload(QStringLiteral("FAVOURITES"), QStringLiteral("Trips/North"));
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 11);
    QVERIFY(!cloud.result().isEmpty());
    QVERIFY(!cloud.error().isEmpty()); // The upload succeeded even though refreshing failed.
    QCOMPARE(cloud.files().size(), 3);
    verifyFavoriteGroupUpload(server);
    if (QTest::currentTestFailed())
        return;
}

void CloudReconciliationTest::resolvesOptedInFavoriteSyncConflict()
{
    // Automatic backup is opt-in and only uploads selected local categories.
    QTemporaryDir syncDir;
    QSettings prefs(syncDir.filePath("sync.ini"), QSettings::IniFormat);
    Favorites syncFavorites(syncDir.filePath("favorites.gpx"));
    Tracks syncTracks(syncDir.filePath("tracks"));
    PlaceBackup syncLocal(syncFavorites, syncTracks);
    QVERIFY(syncFavorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer fixture;
    QVERIFY(fixture.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})";
    fixture.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"500 Unavailable", "{}"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1236}]})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", inventory},
        {"200 OK", inventory},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})"},
        {"500 Unavailable", "{}"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})"},
        {"200 OK", R"({"status":"ok","updatetime":1237})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235},{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":110,"updatetimems":1237}]})"}
    };
    CloudBackup sync(prefs, fixture.endpoint());
    sync.setLocalBackup(syncLocal);
    sync.begin("sync@example.org", true);
    QTRY_VERIFY(sync.state() == CloudBackup::SignedIn && !sync.busy());
    QVERIFY(!sync.autoSync());
    sync.syncNow();
    QCOMPARE(fixture.requests.size(), 2);
    sync.setSyncCategoryEnabled("FAVOURITES", true);
    sync.setAutoSync(true);
    sync.syncNow();
    QTRY_VERIFY(!sync.busy());
    QVERIFY(!sync.error().isEmpty());
    QCOMPARE(sync.lastSyncTime(), 0);
    sync.syncNow();
    QTRY_VERIFY(!sync.busy());
    QVERIFY(sync.error().contains("previous upload"));
    sync.retryPendingUpload();
    QTRY_VERIFY(!sync.busy());
    QVERIFY(sync.error().contains("conflict"));
    QCOMPARE(fixture.requests.size(), 6); // changed remote prevents upload
    sync.retryPendingUpload();
    QTRY_VERIFY(!sync.busy());
    QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
    QVERIFY(sync.lastSyncTime() > 0);
    QCOMPARE(fixture.requests.size(), 9);
    QCOMPARE(fixture.requests.at(7).fields.queryItemValue("autoSync"), QStringLiteral("true"));
    sync.syncNow();
    QTRY_VERIFY(!sync.busy());
    QCOMPARE(fixture.requests.size(), 10); // unchanged: no second upload
    sync.syncNow();
    QTRY_VERIFY(!sync.busy());
    QCOMPARE(fixture.requests.size(), 11);
    QVERIFY(sync.error().contains("conflict"));
    QCOMPARE(sync.conflict().value("name").toString(), QStringLiteral("favorites-Trips.gpx"));
    QCOMPARE(sync.conflict().value("remote").toLongLong(), qint64(1235));
    sync.resolveConflictWithLocal();
    QTRY_VERIFY(!sync.busy());
    QVERIFY(!sync.error().isEmpty());
    QVERIFY(!sync.conflict().isEmpty());
    QVERIFY(syncFavorites.rowCount() > 0);
    sync.resolveConflictWithLocal();
    QTRY_VERIFY(!sync.busy());
    QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
    QVERIFY(sync.conflict().isEmpty());
    QCOMPARE(sync.files().size(), 2);
    sync.signOut();
    QVERIFY(!sync.syncCategoryEnabled("GPX"));
}

void CloudReconciliationTest::restoresUploadedVersionsAfterRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("River & Hill.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    // Reopen real favorites, tracks and settings after successful uploads.
    QTemporaryDir syncDir;
    const auto prefsPath = syncDir.filePath("sync.ini");
    const auto favoritesPath = syncDir.filePath("favorites.gpx");
    const auto tracksPath = syncDir.filePath("tracks");
    QByteArray favoriteExport;
    QByteArray trackExport;
    CloudServer fixture;
    QVERIFY(fixture.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray favoritesInventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})";
    const QByteArray bothInventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"River & Hill.gpx","filesize":100,"updatetimems":1235}]})";
    fixture.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", favoritesInventory}, {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", bothInventory},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", bothInventory},
        {"200 OK", bothInventory},
        {"200 OK", bothInventory}, {"200 OK", R"({"status":"ok","updatetime":1236})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1236},{"type":"GPX","name":"River & Hill.gpx","filesize":100,"updatetimems":1235}]})"}
    };
    {
        QSettings prefs(prefsPath, QSettings::IniFormat);
        Favorites storedFavorites(favoritesPath);
        Tracks storedTracks(tracksPath);
        PlaceBackup storedLocal(storedFavorites, storedTracks);
        QVERIFY(storedFavorites.add("Camp", "Trips", {24.11, 56.94}));
        QVERIFY(storedTracks.importGpx(QUrl::fromLocalFile(source)));
        favoriteExport = storedLocal.prepareCloudItem("FAVOURITES", "Trips").data;
        trackExport = storedLocal.prepareCloudItem("GPX", storedTracks.fileName(0)).data;
        CloudBackup sync(prefs, fixture.endpoint());
        sync.setLocalBackup(storedLocal);
        sync.begin("restart@example.org", true);
        QTRY_VERIFY(sync.state() == CloudBackup::SignedIn && !sync.busy());
        sync.setSyncCategoryEnabled("GPX", true);
        sync.setSyncCategoryEnabled("FAVOURITES", true);
        sync.setAutoSync(true);
        sync.syncNow();
        QTRY_VERIFY(!sync.busy());
        QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
        QCOMPARE(fixture.requests.size(), 7);
        prefs.sync();
        QCOMPARE(prefs.status(), QSettings::NoError);
    }
    {
        QSettings prefs(prefsPath, QSettings::IniFormat);
        Favorites storedFavorites(favoritesPath);
        Tracks storedTracks(tracksPath);
        PlaceBackup storedLocal(storedFavorites, storedTracks);
        CloudBackup sync(prefs, fixture.endpoint());
        sync.setLocalBackup(storedLocal);
        sync.begin("restart@example.org", true);
        QTRY_VERIFY(sync.state() == CloudBackup::SignedIn && !sync.busy());
        QVERIFY(sync.autoSync());
        QVERIFY(sync.syncCategoryEnabled("GPX"));
        QVERIFY(sync.syncCategoryEnabled("FAVOURITES"));
        QVERIFY(sync.lastSyncTime() > 0);
        QCOMPARE(storedTracks.rowCount(), 1);
        QVERIFY(storedFavorites.groups().contains("Trips"));
        QCOMPARE(storedLocal.prepareCloudItem("FAVOURITES", "Trips").data, favoriteExport);
        QCOMPARE(storedLocal.prepareCloudItem("GPX", storedTracks.fileName(0)).data, trackExport);
        sync.syncNow();
        QTRY_VERIFY(!sync.busy());
        QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
        QCOMPARE(fixture.requests.size(), 10); // inventory only; no duplicate uploads
        QVERIFY(storedFavorites.editGroupAppearance("Trips", "Trips", "#ff123456",
                                                    "camp", "square", true, false));
        const auto changed = storedLocal.prepareCloudItem("FAVOURITES", "Trips").data;
        QVERIFY(changed != favoriteExport);
        QVERIFY(changed.contains("#ff123456"));
        QVERIFY(changed.contains("camp"));
        QVERIFY(changed.contains("square"));
        sync.syncNow();
        QTRY_VERIFY(!sync.busy());
        QVERIFY2(sync.error().isEmpty(), qPrintable(sync.error()));
        QCOMPARE(fixture.requests.size(), 13);
        QCOMPARE(uploadedData(fixture.requests.at(11), "favorites-Trips.gpx"), changed);
        prefs.sync();
        QCOMPARE(prefs.status(), QSettings::NoError);
    }
}
