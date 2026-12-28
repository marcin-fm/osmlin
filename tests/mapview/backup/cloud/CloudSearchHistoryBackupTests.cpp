#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/backup/CloudBackupTestSupport.h"
#include "mapview/backup/CloudServer.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/TestSupport.h"
#include "fixtures/WaypointGroup.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/CloudBackup.h"
#include "backup/CloudGpx.h"
#include "backup/PlaceBackup.h"
#include "search/SearchHistory.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using CloudBackupTestSupport::CloudServer;

static void restoreWithDestroyedProvider()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory history(directory.filePath("history.json"));
    auto local = std::make_unique<PlaceBackup>(favorites, tracks);
    local->setSearchHistory(&history);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const auto scenario = qEnvironmentVariable("OSMLIN_RESTORE_PROVIDER_DELETION");
    const bool gpx = scenario.startsWith("gpx");
    const bool deleteOwner = scenario.endsWith("-owner");
    const QByteArray historyData = R"({"items":[{"latitude":1.0,"longitude":2.0,"pointDescription":"location#Cloud","displayName":"Cloud","source":"SEARCH","lastAccessedTime":1234}]})";
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", gpx ? QByteArray(R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":10}]})")
                       : QByteArray(R"({"allFiles":[{"type":"SEARCH_HISTORY","name":"search_history.json","filesize":100,"updatetimems":12}]})")},
        {"200 OK", gpx ? MapDownloadFixtures::archiveBytes("Trip.gpx", MapViewTestSupport::waypointGroupGpx, true)
                       : CloudGpx::encodeGzip(historyData)}
    };
    auto cloud = std::make_unique<CloudBackup>(settings, server.endpoint());
    cloud->setLocalBackup(*local);
    cloud->begin("test@example.org", true);
    QTRY_COMPARE(cloud->files().size(), 1);
    bool destroyed = false;
    const auto destroy = [&] {
        if (deleteOwner)
            cloud.reset();
        else
            local.reset();
        destroyed = true;
    };
    if (gpx)
        QObject::connect(&tracks, &QAbstractItemModel::rowsInserted, &tracks, destroy);
    else
        QObject::connect(&history, &QAbstractItemModel::modelReset, &history, destroy);
    cloud->restore(cloud->files().first().toMap());
    QTRY_VERIFY(destroyed);
    if (!deleteOwner) {
        QVERIFY(!cloud->busy());
        QCOMPARE(cloud->error(), QStringLiteral("Local backup storage is no longer available."));
        QVERIFY(cloud->result().isEmpty());
        QCOMPARE(cloud->lastManualRestoreTime(), 0);
    }
    QCOMPARE(gpx ? tracks.rowCount() : history.count(), 1);
}

static void prepareHistoryConflict(SearchHistory &history, CloudServer &server)
{
    const auto entry = [](const QString &name, qint64 time, const QString &description, const QString &address) {
        return QJsonObject{{"latitude", 1.0}, {"longitude", 2.0}, {"pointDescription", description},
                           {"displayName", name}, {"address", address}, {"source", "SEARCH"},
                           {"lastAccessedTime", time}};
    };
    const QJsonArray initial{
        entry("Local only", 100, "location#Local only", ""),
        entry("Local newer", 300, "poi#Same#old-icon", "local"),
        entry("Tie", 200, "location#Tie", "local"),
        entry("Cloud newer", 100, "location#Cloud newer", "local")};
    QVERIFY(history.importBackup(initial));
    const QJsonArray incoming{
        entry("Cloud only", 150, "location#Cloud only", ""),
        entry("Different display", 200, "poi#Same#new-icon", "cloud"),
        entry("Tie", 200, "location#Tie", "cloud"),
        entry("Cloud newer", 400, "location#Cloud newer", "cloud")};
    const QByteArray remote = QJsonDocument(QJsonObject{{"items", incoming}}).toJson();
    const QByteArray inventory = R"({"allFiles":[{"type":"SEARCH_HISTORY","name":"search_history.json","filesize":100,"updatetimems":1234},{"type":"SEARCH_HISTORY","name":"search_history.json","filesize":100,"updatetimems":1235}]})";
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory}, {"500 Unavailable", "{}"},
        {"200 OK", inventory}, {"200 OK", QByteArray("not gzip")},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(R"({"items":[{}]})")},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)}
    };
}

static void failHistoryWrite(const QTemporaryDir &directory, const QString &historyDir,
                             CloudBackup &cloud, SearchHistory &history, const QJsonArray &before)
{
    // Fail the atomic history write without relying on filesystem permissions.
    const auto heldDir = directory.filePath("history-held");
    QVERIFY(QDir().rename(historyDir, heldDir));
    QFile obstruction(historyDir);
    QVERIFY(obstruction.open(QIODevice::WriteOnly));
    obstruction.close();
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!cloud.conflict().isEmpty());
    QCOMPARE(history.backupEntries(), before);
    QVERIFY(obstruction.remove());
    QVERIFY(QDir().rename(heldDir, historyDir));
}

void MapViewTest::mergesCloudHistoryConflict()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    const auto historyDir = directory.filePath("history");
    QVERIFY(QDir().mkpath(historyDir));
    const auto historyPath = historyDir + "/history.json";
    SearchHistory history(historyPath);
    PlaceBackup local(favorites, tracks);
    local.setSearchHistory(&history);
    CloudServer server;
    prepareHistoryConflict(history, server);
    if (QTest::currentTestFailed())
        return;
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("history@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled("SEARCH_HISTORY", true);
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    const auto before = history.backupEntries();
    for (const auto *stage : {"HTTP download failure", "invalid gzip", "invalid history"}) {
        qInfo("Resolving history conflict: %s", stage);
        const auto requestsBefore = server.requests.size();
        cloud.resolveConflictWithCloud();
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(server.requests.size(), requestsBefore + 2);
        QCOMPARE(server.requests.at(requestsBefore).path, QStringLiteral("/userdata/list-files"));
        QCOMPARE(server.requests.last().path, QStringLiteral("/userdata/download-file"));
        QVERIFY2(!cloud.error().isEmpty(), stage);
        QVERIFY2(!cloud.conflict().isEmpty(), stage);
        QCOMPARE(history.backupEntries(), before);
    }
    SearchHistory afterInvalid(historyPath);
    const auto persisted = afterInvalid.backupEntries();
    QCOMPARE(persisted.size(), before.size());
    for (const auto &item : before)
        QVERIFY(persisted.contains(item));
    failHistoryWrite(directory, historyDir, cloud, history, before);
    if (QTest::currentTestFailed())
        return;
    SearchHistory afterWriteFailure(historyPath);
    const auto savedBefore = afterWriteFailure.backupEntries();
    QCOMPARE(savedBefore.size(), before.size());
    for (const auto &item : before)
        QVERIFY(savedBefore.contains(item));
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.last().fields.queryItemValue("updatetime"), QStringLiteral("1235"));
    QVERIFY(cloud.conflict().isEmpty());
    QVERIFY(!cloud.autoSync());
    const auto merged = history.backupEntries();
    QCOMPARE(merged.size(), 5);
    const auto find = [&merged](const QString &name) {
        for (const auto &item : merged) {
            const auto object = item.toObject();
            if (object.value("displayName").toString() == name)
                return object;
        }
        return QJsonObject{};
    };
    QVERIFY(!find("Local only").isEmpty());
    QVERIFY(!find("Cloud only").isEmpty());
    QCOMPARE(find("Local newer").value("address").toString(), QStringLiteral("local"));
    QCOMPARE(find("Tie").value("address").toString(), QStringLiteral("local"));
    QCOMPARE(find("Cloud newer").value("address").toString(), QStringLiteral("cloud"));
    SearchHistory reopened(historyPath);
    const auto restored = reopened.backupEntries();
    QCOMPARE(restored.size(), merged.size());
    for (const auto &item : merged)
        QVERIFY(restored.contains(item));
}

void MapViewTest::notifiesCloudHistoryChangesWithoutCountChange()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory search(directory.filePath("search.json"));
    SearchHistory navigation(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    PlaceBackup local(favorites, tracks);
    local.setSearchHistory(&search);
    local.setNavigationHistory(&navigation);
    QSignalSpy changes(&local, &PlaceBackup::cloudItemsChanged);
    QVERIFY(changes.isValid());
    QVERIFY(search.record("Search", "Old", QPointF(24.11, 56.94)));
    QCOMPARE(changes.size(), 1);
    QVERIFY(search.record("Search", "Updated", QPointF(24.11, 56.94)));
    QCOMPARE(search.count(), 1);
    QCOMPARE(changes.size(), 2);
    QVERIFY(navigation.record("Destination", "Old", QPointF(24.12, 56.95)));
    QCOMPARE(changes.size(), 3);
    QVERIFY(navigation.record("Destination", "Updated", QPointF(24.12, 56.95)));
    QCOMPARE(navigation.count(), 1);
    QCOMPARE(changes.size(), 4);
    QVERIFY(local.prepareCloudItem("SEARCH_HISTORY", "search_history.json").data.contains("Updated"));
    QVERIFY(local.prepareCloudItem("NAVIGATION_HISTORY", "navigation_history.json").data.contains("Updated"));
}

static void serveSearchHistory(CloudServer &server, const QByteArray &payload)
{
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[{"type":"SEARCH_HISTORY","name":"search_history.json","filesize":100,"updatetimems":12}]})"},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"allFiles":[{"type":"SEARCH_HISTORY","name":"search_history.json","filesize":100,"updatetimems":12}]})"},
        {"200 OK", CloudGpx::encodeGzip(payload)},
        {"200 OK", QByteArray("bad gzip")},
        {"200 OK", CloudGpx::encodeGzip(R"({})")},
        {"200 OK", CloudGpx::encodeGzip(R"({"items":null})")}
    };
}

void MapViewTest::cloudSearchHistory()
{
    if (qEnvironmentVariableIsSet("OSMLIN_RESTORE_PROVIDER_DELETION")) {
        restoreWithDestroyedProvider();
        return;
    }
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto historyPath = directory.filePath(QStringLiteral("history.json"));
    SearchHistory history(historyPath);
    QVERIFY(history.record(QStringLiteral("Local"), QString(), QPointF(24.11, 56.94)));
    PlaceBackup local(favorites, tracks);
    local.setSearchHistory(&history);
    const auto item = local.prepareCloudItem(QStringLiteral("SEARCH_HISTORY"), QStringLiteral("search_history.json"));
    QVERIFY(!item.data.isEmpty());
    CloudServer server;
    serveSearchHistory(server, item.data);
    if (QTest::currentTestFailed())
        return;
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_COMPARE(cloud.files().size(), 1);
    cloud.upload(QStringLiteral("SEARCH_HISTORY"), QStringLiteral("search_history.json"));
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.at(2).fields.queryItemValue("type"), QStringLiteral("SEARCH_HISTORY"));
    QCOMPARE(uploadedData(server.requests.at(2), "search_history.json"), item.data);
    QVERIFY(history.clear());
    QCOMPARE(cloud.lastManualRestoreTime(), 0);
    cloud.restore(cloud.files().first().toMap());
    QTRY_COMPARE(history.count(), 1);
    const auto lastRestore = cloud.lastManualRestoreTime();
    QVERIFY(lastRestore > 0);
    cloud.restore(cloud.files().first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(history.count(), 1);
    QCOMPARE(cloud.lastManualRestoreTime(), lastRestore);
    const auto before = history.backupEntries();
    QFile historyFile(historyPath);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    const auto persisted = historyFile.readAll();
    historyFile.close();
    QSignalSpy resets(&history, &QAbstractItemModel::modelReset);
    cloud.restore(cloud.files().first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(history.backupEntries(), before);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    QCOMPARE(historyFile.readAll(), persisted);
    historyFile.close();
    QCOMPARE(resets.size(), 0);
    cloud.restore(cloud.files().first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(history.backupEntries(), before);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    QCOMPARE(historyFile.readAll(), persisted);
    QCOMPARE(resets.size(), 0);
    for (const auto *scenario : {"history", "gpx", "history-owner", "gpx-owner"}) {
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("OSMLIN_RESTORE_PROVIDER_DELETION", scenario);
        child.setProcessEnvironment(environment);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(QCoreApplication::applicationFilePath(), {"--suite", "map-view", "cloudSearchHistory"});
        QVERIFY2(child.waitForStarted(), qPrintable(child.errorString()));
        QTRY_VERIFY_WITH_TIMEOUT(child.state() == QProcess::NotRunning, 30000);
        const auto output = child.readAll();
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
    }
}
