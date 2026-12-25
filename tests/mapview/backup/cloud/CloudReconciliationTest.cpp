#include <OsmAndCore/QtExtensions.h>

#include "CloudReconciliationTest.h"
#include "mapview/backup/CloudBackupTestSupport.h"
#include "backup/CloudSyncBaseline.h"
#include "backup/PlaceBackup.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "search/SearchHistory.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using CloudBackupTestSupport::CloudServer;
using CloudBackupTestSupport::prepareCloudFavoriteAutoSync;

void CloudReconciliationTest::placeBackupDestroyedDuringRestore()
{
    const auto scenario = qEnvironmentVariable("OSMLIN_PLACE_RESTORE_LIFETIME");
    if (scenario.isEmpty()) {
        for (const auto *name : {"favorites-staged", "favorites-reset", "history-reset"}) {
            QProcess child;
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert("OSMLIN_PLACE_RESTORE_LIFETIME", QString::fromLatin1(name));
            child.setProcessEnvironment(environment);
            child.setProcessChannelMode(QProcess::MergedChannels);
            child.start(QCoreApplication::applicationFilePath(),
                        {"--suite", "cloud-reconciliation-gui", "placeBackupDestroyedDuringRestore"});
            QVERIFY2(child.waitForStarted(), qPrintable(child.errorString()));
            QTRY_VERIFY_WITH_TIMEOUT(child.state() == QProcess::NotRunning, 30000);
            const auto output = child.readAll();
            QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
        }
        return;
    }

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory history(directory.filePath("history.json"));
    auto local = std::make_unique<PlaceBackup>(favorites, tracks);
    if (scenario == "history-reset") {
        local->setSearchHistory(&history);
        connect(&history, &QAbstractItemModel::modelReset, &history, [&] { local.reset(); });
        const QJsonObject entry{{"latitude", 1.0}, {"longitude", 2.0},
            {"pointDescription", "location#Cloud"}, {"displayName", "Cloud"},
            {"source", "SEARCH"}, {"lastAccessedTime", 1234}};
        const auto data = QJsonDocument(QJsonObject{{"items", QJsonArray{entry}}}).toJson();
        auto *target = local.get();
        QVERIFY(!target->importCloudHistory(data, false));
        QVERIFY(!local);
        QCOMPARE(history.backupEntries().size(), 1);
        SearchHistory reopened(directory.filePath("history.json"));
        QCOMPARE(reopened.backupEntries().size(), 1);
    } else {
        QVERIFY(favorites.add("Local", "personal", {24.11, 56.94}));
        if (scenario == "favorites-staged")
            connect(local.get(), &PlaceBackup::cloudFavoritesStaged, &favorites, [&] { local.reset(); });
        else
            connect(&favorites, &QAbstractItemModel::modelReset, &favorites, [&] { local.reset(); });
        const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud</name><type>personal</type></wpt></gpx>)";
        auto *target = local.get();
        QVERIFY(!target->replaceCloudFavorites(remote, "personal"));
        QVERIFY(!local);
        const int expected = scenario == "favorites-staged" ? 1 : 2;
        QCOMPARE(favorites.rowCount(), expected);
        Favorites reopened(directory.filePath("favorites.gpx"));
        QCOMPARE(reopened.rowCount(), expected);
    }
}

void CloudReconciliationTest::postUploadPreparation_data()
{
    QTest::addColumn<QString>("action");
    QTest::newRow("normal") << QStringLiteral("normal");
    QTest::newRow("manual-upload-reentry") << QStringLiteral("upload");
    QTest::newRow("sign-out") << QStringLiteral("sign-out");
    QTest::newRow("destroy-cloud") << QStringLiteral("destroy-cloud");
    QTest::newRow("replace-backup") << QStringLiteral("replace-backup");
    QTest::newRow("auto-sync-revoked") << QStringLiteral("auto-sync");
    QTest::newRow("category-revoked") << QStringLiteral("category");
}

void CloudReconciliationTest::postUploadPreparation()
{
    QFETCH(QString, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    Favorites replacementFavorites(directory.filePath("replacement.gpx"));
    Tracks replacementTracks(directory.filePath("replacement-tracks"));
    PlaceBackup replacement(replacementFavorites, replacementTracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray uploaded = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", uploaded}
    };
    auto cloud = std::make_unique<CloudBackup>(settings, server.endpoint());
    cloud->setLocalBackup(local);
    prepareCloudFavoriteAutoSync(*cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    const auto accountKey = QStringLiteral("cloud/sync/") + QString::fromLatin1(
        QCryptographicHash::hash(QByteArray("test@example.org"), QCryptographicHash::Sha256).toHex());
    const auto key = CloudSyncBaseline::itemKey(accountKey, "FAVOURITES", "favorites-Trips.gpx");
    int preparations = 0;
    connect(&local, &PlaceBackup::resultChanged, &local, [&] {
        if (++preparations != 2)
            return;
        if (action == "sign-out")
            cloud->signOut();
        else if (action == "upload")
            cloud->upload("FAVOURITES", "Trips");
        else if (action == "destroy-cloud")
            cloud.reset();
        else if (action == "replace-backup")
            cloud->setLocalBackup(replacement);
        else if (action == "auto-sync") {
            cloud->setAutoSync(false);
            cloud->setAutoSync(true);
        } else if (action == "category") {
            cloud->setSyncCategoryEnabled("FAVOURITES", false);
            cloud->setSyncCategoryEnabled("FAVOURITES", true);
        }
    });
    cloud->syncNow();
    QTRY_COMPARE(preparations, 2);
    if (action == "destroy-cloud")
        QVERIFY(!cloud);
    else
        QTRY_VERIFY(!cloud->busy());
    QCOMPARE(server.requests.size(), 5);
    QCOMPARE(server.requests.at(3).path, QStringLiteral("/userdata/upload-file"));
    QCOMPARE(server.requests.at(4).path, QStringLiteral("/userdata/list-files"));
    const bool pending = settings.value(key + "/pending").toBool();
    const bool hasHash = settings.contains(key + "/hash");
    const auto success = settings.value(accountKey + "/lastSuccess", 0).toLongLong();
    qInfo() << "post-upload action" << action << "pending" << pending
            << "hash" << hasHash << "lastSuccess" << success;
    if (action == "normal") {
        QVERIFY(!pending);
        QVERIFY(hasHash);
        QVERIFY(success > 0);
    } else if (action == "upload") {
        QVERIFY(!pending);
        QVERIFY(hasHash);
        QVERIFY(success > 0);
        QCOMPARE(server.requests.at(3).fields.queryItemValue("autoSync"), QStringLiteral("true"));
        QCOMPARE(server.requests.size(), 5);
        QCOMPARE(server.requests.at(4).path, QStringLiteral("/userdata/list-files"));
    } else {
        QVERIFY(pending);
        QVERIFY(!hasHash);
        QCOMPARE(success, 0);
    }
}

void CloudReconciliationTest::syncPreparationCanDestroyCloudBackup()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    auto cloud = std::make_unique<CloudBackup>(settings, server.endpoint());
    QPointer<CloudBackup> guardedCloud(cloud.get());
    cloud->setLocalBackup(local);
    prepareCloudFavoriteAutoSync(*cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    connect(&local, &PlaceBackup::resultChanged, &local, [&] { cloud.reset(); });
    cloud->syncNow();
    QTRY_VERIFY(!cloud);
    QVERIFY(guardedCloud.isNull());
    QCOMPARE(server.requests.size(), 3); // Probe, sign-in inventory, and sync inventory only.
}

void CloudReconciliationTest::manualUploadDuringSyncPreparation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})"},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    const auto accountKey = QStringLiteral("cloud/sync/") + QString::fromLatin1(
        QCryptographicHash::hash(QByteArray("test@example.org"), QCryptographicHash::Sha256).toHex());
    const auto key = CloudSyncBaseline::itemKey(accountKey, "FAVOURITES", "favorites-Trips.gpx");
    // The existing server version is known, so sync prepares the item instead of
    // stopping at the first-seen-remote conflict check.
    settings.setValue(key + "/remote", 1234);
    QStringList trace;
    connect(&local, &PlaceBackup::resultChanged, &local, [&] {
        trace.append(QStringLiteral("resultChanged"));
        if (trace.size() == 1)
            cloud.upload("FAVOURITES", "Trips");
    });
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(trace, QStringList({QStringLiteral("resultChanged"), QStringLiteral("resultChanged")}));
    QCOMPARE(server.requests.size(), 5);
    QCOMPARE(server.requests.at(2).path, QStringLiteral("/userdata/list-files"));
    QCOMPARE(server.requests.at(3).path, QStringLiteral("/userdata/upload-file"));
    QCOMPARE(server.requests.at(3).fields.queryItemValue("autoSync"), QStringLiteral("true"));
    QCOMPARE(server.requests.at(4).path, QStringLiteral("/userdata/list-files"));
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    QVERIFY(cloud.lastSyncTime() > 0);
}

void CloudReconciliationTest::manualUploadAfterReentrantRefresh()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    const int before = server.requests.size();
    connect(&local, &PlaceBackup::resultChanged, &local, [&] { cloud.refresh(); });
    cloud.upload("FAVOURITES", "Trips");
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), before + 1);
    QCOMPARE(server.requests.last().path, QStringLiteral("/userdata/list-files"));
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    QVERIFY(cloud.result().isEmpty());
}

void CloudReconciliationTest::manualUploadDuringSignOut()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"id":"2","accesstoken":"other-token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    const int before = server.requests.size();
    connect(&local, &PlaceBackup::resultChanged, &local, [&] {
        cloud.signOut();
        cloud.begin("other@example.org", true);
    });
    cloud.upload("FAVOURITES", "Trips");
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QCOMPARE(server.requests.size(), before + 2);
    QCOMPARE(server.requests.at(before).path, QStringLiteral("/userdata/device-register"));
    QCOMPARE(server.requests.at(before + 1).path, QStringLiteral("/userdata/list-files"));
    QCOMPARE(server.requests.at(before).fields.queryItemValue("email", QUrl::FullyDecoded),
             QStringLiteral("other@example.org"));
    QVERIFY(cloud.lastSyncTime() == 0);
    QCOMPARE(cloud.lastManualUploadTime(), 0);
}

void CloudReconciliationTest::manualUploadDuringBackupReplacement()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    Favorites otherFavorites(directory.filePath("other.gpx"));
    Tracks otherTracks(directory.filePath("other-tracks"));
    PlaceBackup other(otherFavorites, otherTracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    const int before = server.requests.size();
    connect(&local, &PlaceBackup::resultChanged, &local, [&] { cloud.setLocalBackup(other); });
    cloud.upload("FAVOURITES", "Trips");
    QCOMPARE(server.requests.size(), before);
    QCOMPARE(cloud.lastManualUploadTime(), 0);
    QVERIFY(cloud.result().isEmpty());
}

void CloudReconciliationTest::manualUploadAfterCloudDestruction()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    auto cloud = std::make_unique<CloudBackup>(settings, server.endpoint());
    QPointer<CloudBackup> guarded(cloud.get());
    cloud->setLocalBackup(local);
    cloud->begin("test@example.org", true);
    QTRY_VERIFY(cloud->state() == CloudBackup::SignedIn && !cloud->busy());
    const int before = server.requests.size();
    connect(&local, &PlaceBackup::resultChanged, &local, [&] { cloud.reset(); });
    cloud->upload("FAVOURITES", "Trips");
    QVERIFY(guarded.isNull());
    QCOMPARE(server.requests.size(), before);
}

void CloudReconciliationTest::manualUploadAfterProviderDestruction()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    auto local = std::make_unique<PlaceBackup>(favorites, tracks);
    QPointer<PlaceBackup> guardedBackup(local.get());
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(*local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    const int before = server.requests.size();
    int preparations = 0;
    connect(local.get(), &PlaceBackup::resultChanged, local.get(), [&] {
        ++preparations;
        local.reset();
    });
    cloud.upload("FAVOURITES", "Trips");
    QCOMPARE(preparations, 1);
    QVERIFY(guardedBackup.isNull());
    QCOMPARE(server.requests.size(), before);
    QCOMPARE(cloud.lastManualUploadTime(), 0);
}
