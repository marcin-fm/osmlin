#include <OsmAndCore/QtExtensions.h>

#include "CloudReconciliationTest.h"
#include "mapview/backup/CloudBackupTestSupport.h"
#include "mapview/backup/CloudServer.h"
#include "backup/CloudBackup.h"
#include "backup/CloudGpx.h"
#include "mapview/backup/cloud/LocalSyncFixture.h"
#include "search/SearchHistory.h"

#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>
#include <utility>

using CloudBackupTestSupport::CloudServer;
using CloudBackupTestSupport::prepareCloudFavoriteAutoSync;

void CloudReconciliationTest::cloudChoiceRestoresFavoritesWithCurrentAuthority()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    const auto favoritesPath = directory.filePath("favorites.gpx");
    Favorites favorites(favoritesPath);
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Local home", "personal", {24.11, 56.94}));
    QVERIFY(favorites.add("Local group favorite", "personal", {24.13, 56.96}));

    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
    const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud home</name><type>personal</type></wpt></gpx>)";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", CloudGpx::encodeGzip(remote)}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "current-authority@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    const auto conflict = cloud.conflict();
    QCOMPARE(conflict.value("type").toString(), QStringLiteral("FAVOURITES"));
    QCOMPARE(conflict.value("name").toString(), QStringLiteral("favorites-personal.gpx"));

    QStringList notifications;
    connect(&local, &PlaceBackup::resultChanged, &local, [&] {
        notifications.append(QStringLiteral("place-result"));
    });
    connect(&cloud, &CloudBackup::changed, &cloud, [&] {
        notifications.append(QStringLiteral("cloud-changed"));
    });
    QStringList preparationNotifications;
    connect(&local, &PlaceBackup::cloudFavoritesStaged, &local, [&] {
        preparationNotifications = std::exchange(notifications, {});
    });
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());

    QVERIFY(cloud.state() == CloudBackup::SignedIn);
    QVERIFY(cloud.conflict().isEmpty());
    QVERIFY(!cloud.result().isEmpty());
    QVERIFY(!cloud.autoSync());
    QCOMPARE(favorites.rowCount(), 3);
    QCOMPARE(favorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Local home"));
    QCOMPARE(favorites.favoriteDetails(0).value("group").toString(), QStringLiteral("personal (local copy 1)"));
    QCOMPARE(favorites.favoriteDetails(1).value("name").toString(), QStringLiteral("Local group favorite"));
    QCOMPARE(favorites.favoriteDetails(1).value("group").toString(), QStringLiteral("personal (local copy 1)"));
    QCOMPARE(favorites.favoriteDetails(2).value("name").toString(), QStringLiteral("Cloud home"));
    QCOMPARE(favorites.favoriteDetails(2).value("group").toString(), QStringLiteral("personal"));
    QCOMPARE(favorites.favoriteDetails(2).value("location").toPointF(), QPointF(24.12, 56.95));
    QCOMPARE(preparationNotifications, QStringList({QStringLiteral("cloud-changed"), QStringLiteral("place-result"),
        QStringLiteral("cloud-changed"), QStringLiteral("place-result")}));
    QCOMPARE(notifications, QStringList({QStringLiteral("place-result"), QStringLiteral("cloud-changed")}));
    bool downloadedCloudChoice = false;
    for (const auto &request : server.requests)
        downloadedCloudChoice |= request.path == QStringLiteral("/userdata/download-file");
    QVERIFY(downloadedCloudChoice);

    Favorites reopened(favoritesPath);
    QCOMPARE(reopened.rowCount(), 3);
    QCOMPARE(reopened.favoriteDetails(0).value("name").toString(), QStringLiteral("Local home"));
    QCOMPARE(reopened.favoriteDetails(0).value("group").toString(), QStringLiteral("personal (local copy 1)"));
    QCOMPARE(reopened.favoriteDetails(1).value("name").toString(), QStringLiteral("Local group favorite"));
    QCOMPARE(reopened.favoriteDetails(1).value("group").toString(), QStringLiteral("personal (local copy 1)"));
    QCOMPARE(reopened.favoriteDetails(2).value("name").toString(), QStringLiteral("Cloud home"));
    QCOMPARE(reopened.favoriteDetails(2).value("group").toString(), QStringLiteral("personal"));
    QCOMPARE(reopened.favoriteDetails(2).value("location").toPointF(), QPointF(24.12, 56.95));
}

void CloudReconciliationTest::cloudChoiceDoesNotReplaceFavoritesAfterAuthorityChanges()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    const auto favoritesPath = directory.filePath("favorites.gpx");
    Favorites favorites(favoritesPath);
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    Favorites replacementFavorites(directory.filePath("replacement.gpx"));
    Tracks replacementTracks(directory.filePath("replacement-tracks"));
    PlaceBackup replacement(replacementFavorites, replacementTracks);
    QVERIFY(favorites.add("Local home", "personal", {24.11, 56.94}));
    QFile saved(favoritesPath);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    const auto originalBytes = saved.readAll();
    saved.close();

    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
    const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud home</name><type>personal</type></wpt></gpx>)";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", CloudGpx::encodeGzip(remote)}, {"200 OK", inventory}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "stale-authority@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    const auto conflict = cloud.conflict();

    bool refreshed = false;
    int placeNotifications = 0;
    int preparationNotifications = -1;
    connect(&local, &PlaceBackup::cloudFavoritesStaged, &local, [&] {
        preparationNotifications = std::exchange(placeNotifications, 0);
        refreshed = true;
        cloud.setLocalBackup(replacement);
    });
    connect(&local, &PlaceBackup::resultChanged, &local, [&] { ++placeNotifications; });
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(refreshed);
    QTRY_VERIFY(!cloud.busy());

    QCOMPARE(favorites.rowCount(), 1);
    QCOMPARE(favorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Local home"));
    QCOMPARE(favorites.favoriteDetails(0).value("group").toString(), QStringLiteral("personal"));
    QCOMPARE(replacementFavorites.rowCount(), 0);
    QCOMPARE(preparationNotifications, 2);
    QCOMPARE(placeNotifications, 0);
    QCOMPARE(cloud.state(), CloudBackup::SignedIn);
    QCOMPARE(cloud.conflict(), conflict);
    QVERIFY(cloud.result().isEmpty());
    QVERIFY(!cloud.autoSync());
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), originalBytes);
    bool downloadedCloudChoice = false;
    for (const auto &request : server.requests)
        downloadedCloudChoice |= request.path == QStringLiteral("/userdata/download-file");
    QVERIFY(downloadedCloudChoice);
}

namespace {
struct ImportStores
{
    const QTemporaryDir &directory;
    Favorites favorites{directory.filePath("favorites.gpx")};
    Tracks tracks{directory.filePath("tracks")};
    SearchHistory history{directory.filePath("history.json")};
    std::unique_ptr<PlaceBackup> local = std::make_unique<PlaceBackup>(favorites, tracks);
    Favorites otherFavorites{directory.filePath("other.gpx")};
    Tracks otherTracks{directory.filePath("other-tracks")};
    PlaceBackup other{otherFavorites, otherTracks};
    QFile localFile{directory.filePath("favorites.gpx")};
    QFile otherFile{directory.filePath("other.gpx")};
    QByteArray localBefore{};
    QByteArray otherBefore{};

    void prepare(bool isHistory)
    {
        if (isHistory) {
            local->setSearchHistory(&history);
            QVERIFY(history.record("Local", "", QPointF(24.11, 56.94)));
        } else {
            QVERIFY(favorites.add("Local", "personal", {24.11, 56.94}));
            QVERIFY(otherFavorites.add("Other", "personal", {24.13, 56.96}));
            QVERIFY(localFile.open(QIODevice::ReadOnly));
            localBefore = localFile.readAll();
            localFile.close();
            QVERIFY(otherFile.open(QIODevice::ReadOnly));
            otherBefore = otherFile.readAll();
            otherFile.close();
        }
    }
};
}

void CloudReconciliationTest::cloudChoiceImportLifetime()
{
    const auto scenario = qEnvironmentVariable("OSMLIN_CONFLICT_IMPORT_LIFETIME");
    if (scenario.isEmpty()) {
        for (const auto *name : {"history-provider", "history-cloud", "favorites-provider", "favorites-cloud",
                                 "history-signout", "favorites-signout", "history-replace", "favorites-replace"}) {
            QProcess child;
            auto environment = QProcessEnvironment::systemEnvironment();
            environment.insert("OSMLIN_CONFLICT_IMPORT_LIFETIME", QString::fromLatin1(name));
            child.setProcessEnvironment(environment);
            child.setProcessChannelMode(QProcess::MergedChannels);
            child.start(QCoreApplication::applicationFilePath(),
                        {"--suite", "cloud-reconciliation-gui", "cloudChoiceImportLifetime"});
            QVERIFY2(child.waitForStarted(), qPrintable(child.errorString()));
            QTRY_VERIFY_WITH_TIMEOUT(child.state() == QProcess::NotRunning, 30000);
            const auto output = child.readAll();
            QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
        }
        return;
    }

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    const bool isHistory = scenario.startsWith("history");
    ImportStores stores{directory};
    stores.prepare(isHistory);
    if (QTest::currentTestFailed())
        return;
    const QByteArray inventory = isHistory
        ? R"({"allFiles":[{"type":"SEARCH_HISTORY","name":"search_history.json","filesize":100,"updatetimems":1235}]})"
        : R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
    const QByteArray remote = isHistory
        ? R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#Cloud","displayName":"Cloud","source":"SEARCH","lastAccessedTime":1234}]})"
        : R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud</name><type>personal</type></wpt></gpx>)";
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {{"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", CloudGpx::encodeGzip(remote)}};
    auto cloud = std::make_unique<CloudBackup>(settings, server.endpoint());
    cloud->setLocalBackup(*stores.local);
    cloud->begin("reentry@example.org", true);
    QTRY_VERIFY(cloud->state() == CloudBackup::SignedIn && !cloud->busy());
    cloud->setSyncCategoryEnabled(isHistory ? "SEARCH_HISTORY" : "FAVOURITES", true);
    cloud->setAutoSync(true);
    cloud->syncNow();
    QTRY_VERIFY(!cloud->busy() && !cloud->conflict().isEmpty());
    const auto conflict = cloud->conflict();
    QSignalSpy changes(cloud.get(), &CloudBackup::changed);
    bool interrupted = false;
    int changesAtInterruption = 0;
    const auto interrupt = [&] {
        interrupted = true;
        if (scenario.endsWith("provider"))
            stores.local.reset();
        else if (scenario.endsWith("cloud"))
            cloud.reset();
        else if (scenario.endsWith("signout"))
            cloud->signOut();
        else
            cloud->setLocalBackup(stores.other);
        changesAtInterruption = changes.size();
    };
    if (isHistory)
        connect(&stores.history, &QAbstractItemModel::modelReset, &stores.history, interrupt);
    else
        connect(stores.local.get(), &PlaceBackup::cloudFavoritesStaged, &stores.favorites, interrupt);
    cloud->resolveConflictWithCloud();
    QTRY_VERIFY(interrupted);
    if (!isHistory) {
        QCOMPARE(stores.favorites.rowCount(), 1);
        QCOMPARE(stores.favorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Local"));
        QCOMPARE(stores.favorites.favoriteDetails(0).value("group").toString(), QStringLiteral("personal"));
        QCOMPARE(stores.otherFavorites.rowCount(), 1);
        QCOMPARE(stores.otherFavorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Other"));
        QCOMPARE(stores.otherFavorites.favoriteDetails(0).value("group").toString(), QStringLiteral("personal"));
        QVERIFY(stores.localFile.open(QIODevice::ReadOnly));
        QCOMPARE(stores.localFile.readAll(), stores.localBefore);
        QVERIFY(stores.otherFile.open(QIODevice::ReadOnly));
        QCOMPARE(stores.otherFile.readAll(), stores.otherBefore);
    }
    if (cloud) {
        if (scenario.endsWith("signout")) {
            QCOMPARE(cloud->state(), CloudBackup::SignedOut);
            QVERIFY(cloud->conflict().isEmpty());
            QVERIFY(cloud->result().isEmpty());
            QCOMPARE(changes.size(), changesAtInterruption);
        } else {
            QCOMPARE(cloud->state(), CloudBackup::SignedIn);
            QCOMPARE(cloud->conflict(), conflict);
            QVERIFY(!cloud->autoSync());
            QVERIFY(cloud->result().isEmpty());
            if (scenario.endsWith("provider"))
                QVERIFY(changes.size() > changesAtInterruption);
            else
                QCOMPARE(changes.size(), changesAtInterruption);
        }
    }
}

void CloudReconciliationTest::cloudChoicePreparationInterruption_data()
{
    QTest::addColumn<bool>("download");
    QTest::addColumn<int>("interruption");
    QTest::newRow("list-signout") << false << 0;
    QTest::newRow("list-provider") << false << 1;
    QTest::newRow("list-request") << false << 2;
    QTest::newRow("download-signout") << true << 0;
    QTest::newRow("download-provider") << true << 1;
    QTest::newRow("download-request") << true << 2;
}

void CloudReconciliationTest::cloudChoicePreparationInterruption()
{
    QFETCH(bool, download);
    QFETCH(int, interruption);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CloudBackupTestSupport::LocalSyncFixture syncStore(directory);
    Favorites otherFavorites(directory.filePath("other.gpx"));
    Tracks otherTracks(directory.filePath("other-tracks"));
    PlaceBackup other(otherFavorites, otherTracks);
    QVERIFY(syncStore.favorites.add("Local home", "personal", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-personal.gpx","filesize":100,"updatetimems":1235}]})";
    const QByteArray remote = R"(<gpx version="1.1"><wpt lat="56.95" lon="24.12"><name>Cloud home</name><type>personal</type></wpt></gpx>)";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", download ? CloudGpx::encodeGzip(remote) : inventory},
        {"200 OK", inventory}
    };
    CloudBackup cloud(syncStore.settings, server.endpoint());
    cloud.setLocalBackup(syncStore.local);
    prepareCloudFavoriteAutoSync(cloud, "reentry@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    const auto conflict = cloud.conflict();
    const int callbackRequest = download ? 5 : 4;
    bool interrupted = false;
    connect(&syncStore.local, &PlaceBackup::resultChanged, &cloud, [&] {
        if (interrupted || server.requests.size() != callbackRequest)
            return;
        interrupted = true;
        if (interruption == 0)
            cloud.signOut();
        else if (interruption == 1)
            cloud.setLocalBackup(other);
        else
            cloud.refresh();
    });
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(interrupted);
    QTRY_VERIFY(!cloud.busy());
    const int expectedRequests = callbackRequest + (interruption == 2 ? 1 : 0);
    QTRY_COMPARE(server.requests.size(), expectedRequests);
    QCOMPARE(server.requests.at(callbackRequest - 1).path,
             download ? QStringLiteral("/userdata/download-file") : QStringLiteral("/userdata/list-files"));
    if (interruption == 2)
        QCOMPARE(server.requests.last().path, QStringLiteral("/userdata/list-files"));
    QCOMPARE(syncStore.favorites.rowCount(), 1);
    QCOMPARE(syncStore.favorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Local home"));
    QCOMPARE(otherFavorites.rowCount(), 0);
    if (interruption == 0) {
        QCOMPARE(cloud.state(), CloudBackup::SignedOut);
        QVERIFY(cloud.conflict().isEmpty());
        QVERIFY(cloud.error().isEmpty());
    } else {
        QCOMPARE(cloud.conflict(), conflict);
        QVERIFY(cloud.autoSync());
    }
}
