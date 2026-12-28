#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/backup/CloudBackupTestSupport.h"
#include "mapview/backup/CloudServer.h"
#include "mapview/backup/CloudTouch.h"
#include "mapview/TestSupport.h"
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

void MapViewTest::reviewsCloudConflictWithTouch()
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
    const QByteArray current = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235,"clienttimems":1000}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", current},
        {"200 OK", current}, {"200 OK", current},
        {"200 OK", R"({"status":"ok","updatetime":1237})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235},{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":110,"updatetimems":1237}]})"}
    };
    CloudBackup backup(settings, server.endpoint());
    backup.setLocalBackup(local);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showMaximized();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>("cloudBackupAction");
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    prepareCloudFavoriteAutoSync(backup, "sync@example.org");
    QVERIFY(!QTest::currentTestFailed());
    backup.syncNow();
    QTRY_VERIFY(!backup.busy() && !backup.conflict().isEmpty());
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(item("cloudConflictLocal") && item("cloudConflictLocal")->isVisible());
    QTRY_VERIFY(item("cloudConflictRemote") && item("cloudConflictRemote")->isVisible());
    QCOMPARE(backup.conflict().value("remoteRow").toMap().value("sourceModified").toLongLong(), 1000LL);
    QTRY_VERIFY(item("cloudConflictSourceModified") && item("cloudConflictSourceModified")->isVisible());
    QVERIFY(item("cloudConflictSourceModified")->property("text").toString().startsWith(QStringLiteral("Cloud source modified:")));
    saveScreenshot(window, QStringLiteral("phone-cloud-conflict-review.png"));
    auto *touch = QTest::createTouchDevice();
    QVERIFY(tapControl(window, touch, "resolveCloudConflictLocal",
                       TapInputMode::CompositorWhenConfigured));
    QVERIFY(tapControl(window, touch, "confirmCloudConflictLocal",
                       TapInputMode::CompositorWhenConfigured));
    QTRY_VERIFY(!backup.busy() && backup.conflict().isEmpty());
    QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
    QCOMPARE(backup.files().size(), 2);
}

void MapViewTest::reviewsCloudFavoriteChoiceWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Local home", "personal", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
    const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud home</name><type>personal</type></wpt></gpx>)";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", CloudGpx::encodeGzip(remote)}
    };
    CloudBackup backup(settings, server.endpoint());
    backup.setLocalBackup(local);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->showMaximized();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>("cloudBackupAction");
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    prepareCloudFavoriteAutoSync(backup, "personal@example.org");
    QVERIFY(!QTest::currentTestFailed());
    backup.syncNow();
    QTRY_VERIFY(!backup.busy() && !backup.conflict().isEmpty());
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(item("resolveCloudConflictCloud") && item("resolveCloudConflictCloud")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-cloud-favorites-conflict.png"));
    auto *touch = QTest::createTouchDevice();
    QVERIFY(tapControl(window, touch, "resolveCloudConflictCloud",
                       TapInputMode::CompositorWhenConfigured));
    auto *dialog = window->findChild<QObject *>("confirmCloudConflictCloudDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(tapControl(window, touch, "confirmCloudConflictCloud",
                       TapInputMode::CompositorWhenConfigured));
    QTRY_VERIFY_WITH_TIMEOUT(!dialog->property("visible").toBool(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(server.requests.size() >= 4, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!backup.busy(), 5000);
    QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
    QVERIFY(backup.conflict().isEmpty());
    QCOMPARE(favorites.rowCount(), 2);
}

void MapViewTest::resolvesPersonalCloudConflict()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Local home", "personal", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
    const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud home</name><type>personal</type></wpt></gpx>)";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory}, {"500 Unavailable", "{}"},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "personal@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!cloud.conflict().isEmpty());
    QCOMPARE(favorites.rowCount(), 1);
    const auto path = directory.filePath("favorites.gpx");
    const auto saved = directory.filePath("favorites-saved.gpx");
    QFile original(path);
    QVERIFY(original.open(QIODevice::ReadOnly));
    const auto originalBytes = original.readAll();
    original.close();
    bool sabotaged = false;
    const auto connection = connect(&local, &PlaceBackup::cloudFavoritesStaged, &local, [&] {
        sabotaged = QFile::rename(path, saved) && QDir().mkdir(path);
    });
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(sabotaged);
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!cloud.conflict().isEmpty());
    QCOMPARE(favorites.rowCount(), 1);
    QCOMPARE(favorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Local home"));
    QCOMPARE(server.requests.size(), 7);
    QFile retained(saved);
    QVERIFY(retained.open(QIODevice::ReadOnly));
    QCOMPARE(retained.readAll(), originalBytes);
    retained.close();
    disconnect(connection);
    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(saved, path));
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.conflict().isEmpty());
    QCOMPARE(favorites.rowCount(), 2);
    QVERIFY(favorites.groups().contains("personal"));
    QVERIFY(favorites.groups().contains("personal (local copy 1)"));
    QCOMPARE(favorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Local home"));
    QCOMPARE(favorites.favoriteDetails(1).value("name").toString(), QStringLiteral("Cloud home"));
    Favorites reopened(directory.filePath("favorites.gpx"));
    QCOMPARE(reopened.rowCount(), 2);
}

void MapViewTest::persistsCloudConflictPauseBeforeRestore_data()
{
    QTest::addColumn<bool>("writeFailure");
    QTest::newRow("persists-before-replacing") << false;
    QTest::newRow("keeps-original-on-write-failure") << true;
}

void MapViewTest::persistsCloudConflictPauseBeforeRestore()
{
    QFETCH(bool, writeFailure);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath("sync.ini");
    QSettings settings(settingsPath, QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Local home", "personal", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
    const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud home</name><type>personal</type></wpt></gpx>)";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "pause@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    if (writeFailure) {
        QVERIFY(QFile::rename(settingsPath, directory.filePath("saved.ini")));
        QVERIFY(QDir().mkdir(settingsPath));
    }

    bool staged = false;
    QByteArray onDiskWhenStaged;
    connect(&local, &PlaceBackup::cloudFavoritesStaged, &local, [&] {
        staged = true;
        QFile savedSettings(settingsPath);
        if (savedSettings.open(QIODevice::ReadOnly))
            onDiskWhenStaged = savedSettings.readAll();
    });
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 5);
    QVERIFY(!cloud.autoSync());
    if (writeFailure) {
        QVERIFY2(cloud.error().contains("pause"), qPrintable(cloud.error()));
        QVERIFY(!cloud.conflict().isEmpty());
        QVERIFY(!staged);
        QCOMPARE(favorites.rowCount(), 1);
        QCOMPARE(favorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Local home"));
    } else {
        QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
        QVERIFY(cloud.conflict().isEmpty());
        QVERIFY(staged);
        QVERIFY(onDiskWhenStaged.contains("\\enabled=false\n"));
        QCOMPARE(favorites.rowCount(), 2);
    }
}

void MapViewTest::cloudConflictPauseProcessRestart()
{
    const auto phase = qEnvironmentVariable("OSMLIN_CLOUD_PAUSE_PHASE");
    if (!phase.isEmpty()) {
        const QDir directory(qEnvironmentVariable("OSMLIN_CLOUD_PAUSE_DIR"));
        const bool fail = qEnvironmentVariable("OSMLIN_CLOUD_PAUSE_FAIL") == "1";
        const auto prefsPath = directory.filePath("sync.ini");
        const auto savedPath = directory.filePath("sync.saved");
        QSettings prefs(prefsPath, QSettings::IniFormat);
        Favorites favorites(directory.filePath("favorites.gpx"));
        Tracks tracks(directory.filePath("tracks"));
        PlaceBackup local(favorites, tracks);
        if (phase == "first")
            QVERIFY(favorites.add("Local home", "personal", {24.11, 56.94}));
        CloudBackup cloud(prefs, QUrl(qEnvironmentVariable("OSMLIN_CLOUD_PAUSE_ENDPOINT")));
        cloud.setLocalBackup(local);
        cloud.begin("pause-restart@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        if (phase == "first") {
            cloud.setSyncCategoryEnabled("FAVOURITES", true);
            cloud.setAutoSync(true);
            cloud.syncNow();
            QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
            prefs.sync();
            QCOMPARE(prefs.status(), QSettings::NoError);
            if (fail) {
                QVERIFY(QFile::rename(prefsPath, savedPath));
                QVERIFY(QDir().mkdir(prefsPath));
            }
            cloud.resolveConflictWithCloud();
            QTRY_VERIFY(!cloud.busy());
            if (fail) {
                QVERIFY(cloud.error().contains("pause"));
                QVERIFY(!cloud.conflict().isEmpty());
                QCOMPARE(favorites.rowCount(), 1);
                QVERIFY(QDir().rmdir(prefsPath));
                QVERIFY(QFile::rename(savedPath, prefsPath));
            } else {
                QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
                QVERIFY(cloud.conflict().isEmpty());
                QCOMPARE(favorites.rowCount(), 2);
            }
        } else {
            QCOMPARE(cloud.autoSync(), fail);
            QCOMPARE(favorites.rowCount(), fail ? 1 : 2);
            QStringList names;
            for (int row = 0; row < favorites.rowCount(); ++row)
                names.append(favorites.favoriteDetails(row).value("name").toString());
            QVERIFY(names.contains(QStringLiteral("Local home")));
            QCOMPARE(names.contains(QStringLiteral("Cloud home")), !fail);
            if (fail) {
                cloud.syncNow();
                QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
                cloud.resolveConflictWithCloud();
                QTRY_VERIFY(!cloud.busy());
                QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
                QVERIFY(!cloud.autoSync());
                QCOMPARE(favorites.rowCount(), 2);
            }
        }
        return;
    }

    for (const bool fail : {false, true}) {
        const QTemporaryDir directory;
        QVERIFY(directory.isValid());
        CloudServer fixture;
        QVERIFY(fixture.listen(QHostAddress::LocalHost));
        const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
        const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud home</name><type>personal</type></wpt></gpx>)";
        fixture.results = {
            {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
            {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)},
            {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
            {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)}
        };
        for (const auto &step : {QStringLiteral("first"), QStringLiteral("second")}) {
            QProcess child;
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert("OSMLIN_CLOUD_PAUSE_PHASE", step);
            environment.insert("OSMLIN_CLOUD_PAUSE_DIR", directory.path());
            environment.insert("OSMLIN_CLOUD_PAUSE_ENDPOINT", fixture.endpoint().toString());
            environment.insert("OSMLIN_CLOUD_PAUSE_FAIL", fail ? "1" : "0");
            child.setProcessEnvironment(environment);
            child.start(QCoreApplication::applicationFilePath(), {"cloudConflictPauseProcessRestart"});
            QTRY_VERIFY_WITH_TIMEOUT(child.state() == QProcess::NotRunning, 30000);
            const auto output = child.readAllStandardOutput() + child.readAllStandardError();
            QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
        }
        QCOMPARE(fixture.requests.size(), fail ? 10 : 7);
    }
}

static void prepareConflictingTrip(CloudServer &server, const QString &source, QByteArray &remoteData)
{
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    remoteData = waypointGroupGpx;
    remoteData.replace("Bridge", "Cloud Bridge");
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[
        {"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1235},
        {"type":"GPX","name":"Trip.gpx.info","filesize":100,"updatetimems":1236}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", inventory}, {"200 OK", inventory},
        {"500 Internal Server Error", R"({"error":{"message":"unavailable"}})"},
        {"200 OK", CloudGpx::encodeGzip(remoteData)},
        {"200 OK", CloudGpx::encodeGzip(R"({"type":"GPX","file":"/tracks/Trip.gpx","color":"#ff123456"})")}
    };
}

static void importLocalTrip(Tracks &tracks, const QString &source)
{
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.setAppearance(0, QStringLiteral("#0033aa"), QStringLiteral("thin")));
}

void MapViewTest::retainsUnsupportedCloudGpxConflict()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath("Trip.gpx");
    CloudServer server;
    QByteArray remoteData;
    prepareConflictingTrip(server, source, remoteData);
    if (QTest::currentTestFailed())
        return;
    QByteArray originalData;
    QByteArray originalInfo;
    QString originalMarkerId;
    for (const bool restart : {false, true}) {
        QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
        Favorites favorites(directory.filePath("favorites.gpx"));
        Tracks tracks(directory.filePath("tracks"));
        if (!restart) {
            importLocalTrip(tracks, source);
            if (QTest::currentTestFailed())
                return;
        }
        QCOMPARE(tracks.rowCount(), 1);
        PlaceBackup local(favorites, tracks);
        const auto before = local.prepareCloudItem("GPX", tracks.fileName(0));
        QVERIFY(!before.data.isEmpty());
        QVERIFY(!before.info.isEmpty());
        if (!restart) {
            originalData = before.data;
            originalInfo = before.info;
        } else {
            QCOMPARE(before.data, originalData);
            QCOMPARE(before.info, originalInfo);
        }
        CloudBackup cloud(settings, server.endpoint());
        cloud.setLocalBackup(local);
        cloud.begin("gpx@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        if (!restart) {
            cloud.setSyncCategoryEnabled("GPX", true);
            cloud.setAutoSync(true);
        } else {
            QVERIFY(cloud.autoSync());
            QVERIFY(cloud.syncCategoryEnabled("GPX"));
        }
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
        QCOMPARE(cloud.conflict().value("type").toString(), QStringLiteral("GPX"));
        const auto conflict = cloud.conflict();
        const auto requests = server.requests.size();
        cloud.resolveConflictWithCloud();
        QVERIFY(!cloud.busy());
        QCOMPARE(cloud.conflict(), conflict);
        QCOMPARE(server.requests.size(), requests);
        QCOMPARE(tracks.rowCount(), 1);
        const auto after = local.prepareCloudItem("GPX", tracks.fileName(0));
        QCOMPARE(after.data, originalData);
        QCOMPARE(after.info, originalInfo);
        if (restart) {
            MapMarkers markers(directory.filePath("markers.json"), nullptr, &tracks);
            QVERIFY(markers.setWaypointCategories("Trip.gpx", {QStringLiteral("Walks")}));
            QCOMPARE(markers.activeMarkers().size(), 1);
            const auto markerId = markers.activeMarkers().first().id;
            originalMarkerId = markerId;
            const auto remote = conflict.value("remoteRow").toMap();
            QVERIFY(cloud.canRestore(remote));
            cloud.restore(remote);
            QTRY_VERIFY(!cloud.busy() && !cloud.error().isEmpty());
            QCOMPARE(tracks.rowCount(), 1);
            QCOMPARE(cloud.conflict(), conflict);
            cloud.restore(remote);
            QTRY_VERIFY(!cloud.busy() && !cloud.result().isEmpty());
            QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
            QCOMPARE(tracks.rowCount(), 2);
            QVERIFY(tracks.rowForFile(QStringLiteral("Trip (2).gpx")) >= 0);
            const auto original = local.prepareCloudItem("GPX", QStringLiteral("Trip.gpx"));
            QCOMPARE(original.data, originalData);
            QCOMPARE(original.info, originalInfo);
            QCOMPARE(markers.selectedWaypointCategories("Trip.gpx"), QStringList{QStringLiteral("Walks")});
            QCOMPARE(markers.activeMarkers().size(), 1);
            QCOMPARE(markers.activeMarkers().first().id, markerId);
            QCOMPARE(cloud.conflict(), conflict);
        }
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    // Reconstruct the local models after the remote copy has been imported.
    Favorites reopenedFavorites(directory.filePath("favorites.gpx"));
    Tracks reopenedTracks(directory.filePath("tracks"));
    QCOMPARE(reopenedTracks.rowCount(), 2);
    QVERIFY(reopenedTracks.rowForFile(QStringLiteral("Trip.gpx")) >= 0);
    QVERIFY(reopenedTracks.rowForFile(QStringLiteral("Trip (2).gpx")) >= 0);
    PlaceBackup reopenedLocal(reopenedFavorites, reopenedTracks);
    const auto reopenedOriginal = reopenedLocal.prepareCloudItem("GPX", QStringLiteral("Trip.gpx"));
    QCOMPARE(reopenedOriginal.data, originalData);
    QCOMPARE(reopenedOriginal.info, originalInfo);
    const auto reopenedCopy = reopenedLocal.prepareCloudItem("GPX", QStringLiteral("Trip (2).gpx"));
    QCOMPARE(reopenedCopy.data, remoteData);
    MapMarkers reopenedMarkers(directory.filePath("markers.json"), nullptr, &reopenedTracks);
    QCOMPARE(reopenedMarkers.selectedWaypointCategories("Trip.gpx"), QStringList{QStringLiteral("Walks")});
    QCOMPARE(reopenedMarkers.activeMarkers().size(), 1);
    QCOMPARE(reopenedMarkers.activeMarkers().first().id, originalMarkerId);
    QCOMPARE(server.requests.size(), 9);
    for (const auto &request : std::as_const(server.requests))
        QVERIFY(!request.path.endsWith(QLatin1String("/upload-file")));
}
