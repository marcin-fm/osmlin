#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/backup/CloudBackupTestSupport.h"
#include "mapview/TestSupport.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/PlaceBackup.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using CloudBackupTestSupport::CloudServer;
using CloudBackupTestSupport::prepareCloudFavoriteAutoSync;
using CloudBackupTestSupport::uploadedData;

namespace {
void rejectsFavoriteReplacementDuringPreparation();
void rejectsFavoriteCollisionDuringExport();
void settlesSyncWhenBackupDiesDuringPreparation();
}

void MapViewTest::clearsCloudRetryConsentOnSignOut()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    CloudBackup cloud(settings, server.endpoint());
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"500 Unavailable", "{}"},
        {"200 OK", empty, false, [&cloud] { cloud.signOut(); }},
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}
    };
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "sync@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(server.requests.size(), 4);
    cloud.retryPendingUpload();
    QVERIFY(cloud.busy());
    // Let the mock receive the request, then sign out before it sends its reply.
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedOut);
    QCOMPARE(server.requests.size(), 5);
    cloud.begin("sync@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 8); // No upload without fresh review.
}

void MapViewTest::stopsCloudUploadWhenJournalCannotBeSaved()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("sync.ini");
    const auto saved = directory.filePath("sync.saved");
    QSettings settings(path, QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty, false, [&] {
            QVERIFY(QFile::rename(path, saved));
            QVERIFY(QDir().mkdir(path));
        }}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(settings.status(), QSettings::AccessError);
    QCOMPARE(cloud.error(), QStringLiteral("Could not save the pending cloud upload."));
    QCOMPARE(server.requests.size(), 3); // Sign-in and inventories only; no upload.
    QCOMPARE(cloud.lastSyncTime(), qint64(0));
    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(saved, path));
}

void MapViewTest::retainsCloudUploadJournalAfterSettingsFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("sync.ini");
    const auto saved = directory.filePath("sync.saved");
    QSettings settings(path, QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray uploaded = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})";
    QString key;
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", uploaded, false, [&] {
            QCOMPARE(settings.status(), QSettings::NoError);
            const auto keys = settings.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$")));
            QCOMPARE(keys.size(), 1);
            key = keys.constFirst().chopped(8);
            QVERIFY(settings.value(key + "/pending").toBool());

            // Block the baseline write after the upload was sent and journaled.
            QVERIFY(QFile::rename(path, saved));
            QVERIFY(QDir().mkdir(path));
        }},
        {"200 OK", uploaded}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 5);
    QVERIFY(!key.isEmpty());
    QVERIFY2(cloud.error().contains("save cloud sync state"), qPrintable(cloud.error()));
    QVERIFY(settings.value(key + "/pending").toBool());
    QVERIFY(!settings.contains(key + "/hash"));
    QVERIFY(!settings.contains(key + "/remote"));
    QVERIFY(!settings.contains(key + "/info"));
    QVERIFY(!settings.contains(key + "/localKey"));

    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.conflict().isEmpty());
    QCOMPARE(server.requests.size(), 6);
    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(saved, path));
}

void MapViewTest::retriesPendingCloudUploadMatchingBaseline()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray first = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})";
    const QByteArray second = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"}, {"200 OK", first},
        {"200 OK", first}, {"200 OK", first},
        {"200 OK", R"({"status":"ok","updatetime":1235})"}, {"200 OK", second}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 5);

    // Restore the journal state for an interrupted upload after the local
    // contents have returned to the last successfully uploaded version.
    const auto item = local.prepareCloudItem("FAVOURITES", "Trips");
    const auto identity = QCryptographicHash::hash(
        (item.type + QChar(0) + item.name).toUtf8(), QCryptographicHash::Sha256).toHex();
    const auto keys = settings.allKeys().filter(QRegularExpression(
        QStringLiteral("/items/%1/hash$").arg(QString::fromLatin1(identity))));
    QCOMPARE(keys.size(), 1);
    const auto key = keys.constFirst().chopped(5);
    settings.setValue(key + "/pending", true);
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);

    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 6);
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 9);
    QCOMPARE(server.requests.at(7).path, QStringLiteral("/userdata/upload-file"));
    QVERIFY(!settings.contains(key + "/pending"));
    QCOMPARE(settings.value(key + "/remote").toLongLong(), qint64(1235));
}

void MapViewTest::reviewsReusedCloudFavoriteFilename()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Original", "Trips/North", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray first = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips_%_North.gpx","filesize":100,"updatetimems":1234}]})";
    const QByteArray second = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips_%_North.gpx","filesize":100,"updatetimems":1235}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", first}, {"200 OK", first}, {"200 OK", first},
        {"200 OK", R"({"status":"ok","updatetime":1235})"}, {"200 OK", second},
        {"200 OK", second}, {"200 OK", second}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "sync@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 5);

    QVERIFY(favorites.removeGroup("Trips/North"));
    QVERIFY(favorites.add("Replacement", "Trips_%_North", {24.12, 56.95}));
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 6); // No upload before explicit conflict review.
    QCOMPARE(cloud.conflict().value("key").toString(), QStringLiteral("Trips_%_North"));
    cloud.resolveConflictWithLocal();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 9);
    QVERIFY(cloud.conflict().isEmpty());
    QVERIFY(uploadedData(server.requests.at(7), "favorites-Trips_%_North.gpx").contains("Replacement"));
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 10); // New owner is persisted; no repeat review.
    QVERIFY(cloud.conflict().isEmpty());

    // Simulate an existing installation whose confirmed baseline predates owners.
    const auto owners = settings.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/localKey$")));
    QCOMPARE(owners.size(), 1);
    settings.remove(owners.constFirst());
    settings.sync();
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 11);
    QCOMPARE(cloud.conflict().value("key").toString(), QStringLiteral("Trips_%_North"));

    rejectsFavoriteReplacementDuringPreparation();
    QVERIFY(!QTest::currentTestFailed());
    rejectsFavoriteCollisionDuringExport();
    QVERIFY(!QTest::currentTestFailed());
    settlesSyncWhenBackupDiesDuringPreparation();
}

namespace {
void rejectsFavoriteReplacementDuringPreparation()
{
    // A synchronous result observer replaces the group after its GPX has
    // been exported. The old payload must not be sent under the reused name.
    const QByteArray empty = R"({"allFiles":[]})";
    const QByteArray first = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips_%_North.gpx","filesize":100,"updatetimems":1234}]})";
    const QTemporaryDir reentrantDirectory;
    QVERIFY(reentrantDirectory.isValid());
    QSettings reentrantSettings(reentrantDirectory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites reentrantFavorites(reentrantDirectory.filePath("favorites.gpx"));
    Tracks reentrantTracks(reentrantDirectory.filePath("tracks"));
    PlaceBackup reentrantLocal(reentrantFavorites, reentrantTracks);
    QVERIFY(reentrantFavorites.add("Original", "Trips/North", {24.11, 56.94}));
    CloudServer reentrantServer;
    QVERIFY(reentrantServer.listen(QHostAddress::LocalHost));
    reentrantServer.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"}, {"200 OK", first}
    };
    CloudBackup reentrantCloud(reentrantSettings, reentrantServer.endpoint());
    reentrantCloud.setLocalBackup(reentrantLocal);
    prepareCloudFavoriteAutoSync(reentrantCloud, "reentrant@example.org");
    QVERIFY(!QTest::currentTestFailed());
    bool replaced = false;
    const auto connection = QObject::connect(&reentrantLocal, &PlaceBackup::resultChanged, &reentrantLocal, [&] {
        if (replaced)
            return;
        replaced = true;
        QVERIFY(reentrantFavorites.removeGroup("Trips/North"));
        QVERIFY(reentrantFavorites.add("Replacement", "Trips_%_North", {24.12, 56.95}));
    });
    reentrantCloud.syncNow();
    QTRY_VERIFY(!reentrantCloud.busy());
    QVERIFY(replaced);
    QVERIFY2(reentrantCloud.error().contains("Favorites changed"), qPrintable(reentrantCloud.error()));
    QCOMPARE(reentrantServer.requests.size(), 3); // List only; no stale upload.
    QVERIFY(reentrantSettings.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$"))).isEmpty());
    QObject::disconnect(connection);
    reentrantCloud.syncNow();
    QTRY_VERIFY(!reentrantCloud.busy());
    QVERIFY2(reentrantCloud.error().isEmpty(), qPrintable(reentrantCloud.error()));
    QCOMPARE(reentrantServer.requests.size(), 6);
    QCOMPARE(reentrantServer.requests.at(4).path, QStringLiteral("/userdata/upload-file"));
    const auto replacement = uploadedData(reentrantServer.requests.at(4), "favorites-Trips_%_North.gpx");
    QVERIFY(replacement.contains("Replacement"));
    QVERIFY(!replacement.contains("Original"));
    const auto reentrantOwners = reentrantSettings.allKeys().filter(
        QRegularExpression(QStringLiteral("/items/[^/]+/localKey$")));
    QCOMPARE(reentrantOwners.size(), 1);
    QCOMPARE(reentrantSettings.value(reentrantOwners.constFirst()).toString(), QStringLiteral("Trips_%_North"));
    QVERIFY(reentrantSettings.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$"))).isEmpty());
}

void rejectsFavoriteCollisionDuringExport()
{
    // exportGroupGpx can also emit errorChanged while clearing an earlier
    // error, before PlaceBackup emits resultChanged.
    const QTemporaryDir reentrantDirectory;
    QVERIFY(reentrantDirectory.isValid());
    Favorites reentrantFavorites(reentrantDirectory.filePath("favorites.gpx"));
    Tracks reentrantTracks(reentrantDirectory.filePath("tracks"));
    PlaceBackup reentrantLocal(reentrantFavorites, reentrantTracks);
    QVERIFY(reentrantFavorites.add("Replacement", "Trips_%_North", {24.12, 56.95}));
    QVERIFY(!reentrantFavorites.exportGroupGpx("Missing", reentrantDirectory.filePath("missing.gpx")));
    bool addedCollision = false;
    const auto errorConnection = QObject::connect(&reentrantFavorites, &Favorites::errorChanged, &reentrantFavorites, [&] {
        if (addedCollision || !reentrantFavorites.error().isEmpty())
            return;
        addedCollision = true;
        QVERIFY(reentrantFavorites.add("Collision", "Trips/North", {24.13, 56.96}));
    });
    const auto interrupted = reentrantLocal.prepareCloudItem("FAVOURITES", "Trips_%_North");
    QVERIFY(addedCollision);
    QVERIFY(interrupted.data.isEmpty());
    QVERIFY(reentrantLocal.error().contains("Favorites changed"));
    QObject::disconnect(errorConnection);
    const auto collision = reentrantLocal.prepareCloudItem("FAVOURITES", "Trips_%_North");
    QVERIFY(collision.data.isEmpty());
    QVERIFY(reentrantLocal.error().contains("same cloud filename"));
}

void settlesSyncWhenBackupDiesDuringPreparation()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    auto *local = new PlaceBackup(favorites, tracks);
    QPointer<PlaceBackup> alive(local);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1234}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(*local);
    prepareCloudFavoriteAutoSync(cloud, "destroy@example.org");
    QVERIFY(!QTest::currentTestFailed());
    bool destroyedDuringPreparation = false;
    QObject::connect(local, &PlaceBackup::resultChanged, &cloud, [&] {
        destroyedDuringPreparation = true;
        delete local;
        local = nullptr;
    });
    cloud.syncNow();
    QTRY_VERIFY(destroyedDuringPreparation);
    QVERIFY(alive.isNull());
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 3);
    QVERIFY(settings.allKeys().filter(QRegularExpression(QStringLiteral("/items/"))).isEmpty());
    QCOMPARE(cloud.lastSyncTime(), qint64(0));

    // A replacement can start and complete another sync: the interrupted
    // operation did not leave the private syncing state latched.
    PlaceBackup replacement(favorites, tracks);
    cloud.setLocalBackup(replacement);
    cloud.syncNow();
    QTRY_COMPARE(server.requests.size(), 6);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.at(4).path, QStringLiteral("/userdata/upload-file"));
}
}

void MapViewTest::reviewsReplacedFavoriteGroupBeforeRetry()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    const auto favoritesPath = directory.filePath("favorites.gpx");
    Favorites favorites(favoritesPath);
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Original", "Trips/North", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips_%_North.gpx","filesize":100,"updatetimems":1234}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    const QString email = QStringLiteral("sync@example.org");
    prepareCloudFavoriteAutoSync(cloud, email);
    QVERIFY(!QTest::currentTestFailed());

    const auto digest = [](const QString &text) {
        return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
    };
    const auto pending = "cloud/sync/" + digest(email) + "/items/"
        + digest(QStringLiteral("FAVOURITES") + QChar(0) + QStringLiteral("favorites-Trips_%_North.gpx"))
        + "/pending";
    settings.setValue(pending, true);
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 3);

    QVERIFY(favorites.removeGroup("Trips/North"));
    QVERIFY(favorites.add("Replacement", "Trips_%_North", {24.12, 56.95}));
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 4);
    QVERIFY(settings.value(pending).toBool());

    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 7);
    QCOMPARE(server.requests.at(5).path, QStringLiteral("/userdata/upload-file"));
    const auto uploaded = uploadedData(server.requests.at(5), "favorites-Trips_%_North.gpx");
    QVERIFY(uploaded.contains("Replacement"));
    QVERIFY(!uploaded.contains("Original"));
    QVERIFY(!settings.contains(pending));
    Favorites reopened(favoritesPath);
    const auto persisted = PlaceBackup(reopened, tracks).prepareCloudItem("FAVOURITES", "Trips_%_North");
    QVERIFY(persisted.data.contains("Replacement"));
}

void MapViewTest::retriesOnlyReviewedCloudUpload()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));

    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty}, {"200 OK", empty}, {"200 OK", empty}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Local.gpx","filesize":100,"updatetimems":1234}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    const QString email = QStringLiteral("sync@example.org");
    prepareCloudFavoriteAutoSync(cloud, email);
    QVERIFY(!QTest::currentTestFailed());

    const auto digest = [](const QString &text) {
        return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex());
    };
    const auto pendingKey = [&](const QString &group) {
        const auto item = local.prepareCloudItem("FAVOURITES", group);
        return "cloud/sync/" + digest(email) + "/items/" + digest(item.type + QChar(0) + item.name) + "/pending";
    };
    const auto trips = pendingKey("Trips");
    settings.setValue(trips, true);

    // The first retry discovers the interrupted item and asks for review.
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 3);

    // A different pending item must get its own review, even in the same category.
    QVERIFY(favorites.add("Park", "Local", {24.12, 56.95}));
    const auto localGroup = pendingKey("Local");
    settings.setValue(localGroup, true);
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("favorites-Local.gpx"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 4);

    QVERIFY(favorites.add("Changed", "Local", {24.13, 56.96}));
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("favorites-Local.gpx"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 5);
    QVERIFY(settings.value(localGroup).toBool());

    // Change the newly reviewed snapshot while the retry inventory is in flight.
    server.results[5].beforeSend = [&favorites] {
        QVERIFY(favorites.add("In flight", "Local", {24.14, 56.97}));
    };
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("favorites-Local.gpx"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 6);
    QVERIFY(settings.value(localGroup).toBool());

    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 9);
    const auto uploaded = uploadedData(server.requests.at(7), "favorites-Local.gpx");
    QVERIFY(uploaded.contains("Changed"));
    QVERIFY(uploaded.contains("In flight"));
    QVERIFY(!settings.contains(localGroup));
    QVERIFY(settings.value(trips).toBool());
    QVERIFY2(cloud.error().contains("favorites-Trips.gpx"), qPrintable(cloud.error()));
}

void MapViewTest::retainsCloudUploadJournalAfterTruncatedReply()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    QSettings settings(settingsPath, QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})", true}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QCOMPARE(server.requests.constLast().path, QStringLiteral("/userdata/upload-file"));
    QVERIFY2(cloud.error().contains("Could not reach OsmAnd Cloud"), qPrintable(cloud.error()));
    QCOMPARE(cloud.lastSyncTime(), qint64(0));

    const QSettings stored(settingsPath, QSettings::IniFormat);
    const auto pendingKeys = stored.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$")));
    QCOMPARE(pendingKeys.size(), 1);
    QVERIFY(stored.value(pendingKeys.constFirst()).toBool());
}

void MapViewTest::retainsCloudUploadJournalAfterMalformedError()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto settingsPath = directory.filePath("settings.ini");
    QSettings settings(settingsPath, QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234,"error":[]})"},
        {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(cloud.lastSyncTime(), qint64(0));
    const QSettings stored(settingsPath, QSettings::IniFormat);
    const auto pendingKeys = stored.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$")));
    QCOMPARE(pendingKeys.size(), 1);
    const auto key = pendingKeys.constFirst().chopped(8);
    QVERIFY(stored.value(key + "/pending").toBool());
    QVERIFY(!stored.contains(key + "/remote"));

    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("previous upload"), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 5);
    QVERIFY(settings.value(key + "/pending").toBool());
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 8);
    QCOMPARE(server.requests.at(6).path, QStringLiteral("/userdata/upload-file"));
    QVERIFY(!settings.contains(key + "/pending"));
    QCOMPARE(settings.value(key + "/remote").toLongLong(), qint64(1235));
}
