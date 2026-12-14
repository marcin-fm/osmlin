#include "MapViewTest.h"

#include "mapview/backup/CloudServer.h"
#include "mapview/TestSupport.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/CloudBackup.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QCryptographicHash>
#include <QHostAddress>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

namespace {
using namespace MapViewTestSupport;
using CloudBackupTestSupport::CloudServer;

struct CloudSidecarFixture
{
    const QTemporaryDir &directory;
    QSettings settings{directory.filePath("settings.ini"), QSettings::IniFormat};
    Favorites favorites{directory.filePath("favorites.gpx")};
    Tracks tracks{directory.filePath("tracks")};
    CloudServer server;

    void prepare()
    {
        const auto source = directory.filePath(QStringLiteral("Trip.gpx"));
        QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
        QVERIFY(tracks.setAppearance(0, QStringLiteral("#0033aa"), QStringLiteral("thin")));
        QVERIFY2(server.listen(QHostAddress::LocalHost), qPrintable(server.errorString()));
    }

    void signInForTrackSync(CloudBackup &cloud)
    {
        cloud.begin("test@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        cloud.setSyncCategoryEnabled("GPX", true);
        cloud.setAutoSync(true);
    }

    QString pendingKey(const QString &syncKey, const QString &type, const QString &name) const
    {
        return syncKey + "/items/" + QString::fromLatin1(
            QCryptographicHash::hash((type + QChar(0) + name).toUtf8(), QCryptographicHash::Sha256).toHex());
    }
};
} // namespace

void MapViewTest::stopsCloudSidecarWhenCategoryDisabled()
{
    for (const bool remoteChanged : {false, true}) {
        const QTemporaryDir directory;
        QVERIFY(directory.isValid());
        CloudSidecarFixture fixture{directory};
        fixture.prepare();
        if (QTest::currentTestFailed()) return;
        PlaceBackup local(fixture.favorites, fixture.tracks);
        CloudBackup cloud(fixture.settings, fixture.server.endpoint());
        cloud.setLocalBackup(local);
        const QByteArray empty = R"({"allFiles":[]})";
        const QByteArray remote = R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1234}]})";
        fixture.server.results = {
            {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
            {"200 OK", empty},
            {"200 OK", R"({"status":"ok","updatetime":1234})", false,
             [&cloud] { cloud.setSyncCategoryEnabled("GPX", false); }},
            {"200 OK", remoteChanged ? remote : empty}
        };
        fixture.signInForTrackSync(cloud);
        if (QTest::currentTestFailed()) return;
        const auto item = local.prepareCloudItem("GPX", fixture.tracks.fileName(0));
        QVERIFY(!item.info.isEmpty());
        const auto key = fixture.pendingKey(cloud.syncKey(), item.type, item.name);
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(fixture.server.requests.size(), 4);
        QVERIFY(cloud.error().contains("category"));
        QVERIFY(fixture.settings.value(key + "/pending").toBool());
        QCOMPARE(cloud.lastSyncTime(), 0);
        cloud.setSyncCategoryEnabled("GPX", true);
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(fixture.server.requests.size(), 5);
        QVERIFY(fixture.settings.value(key + "/pending").toBool());
        QVERIFY(cloud.error().contains(remoteChanged ? "conflict" : "previous upload"));
    }
}

void MapViewTest::stopsCloudSidecarAfterCategoryReenabled()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CloudSidecarFixture fixture{directory};
    fixture.prepare();
    if (QTest::currentTestFailed()) return;
    PlaceBackup local(fixture.favorites, fixture.tracks);
    CloudBackup cloud(fixture.settings, fixture.server.endpoint());
    cloud.setLocalBackup(local);
    const QByteArray empty = R"({"allFiles":[]})";
    fixture.server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})", false, [&cloud] {
             cloud.setSyncCategoryEnabled("GPX", false);
             cloud.setSyncCategoryEnabled("GPX", true);
         }},
        {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"Trip.gpx.info","filesize":100,"updatetimems":1235}]})"}
    };
    fixture.signInForTrackSync(cloud);
    if (QTest::currentTestFailed()) return;
    const auto item = local.prepareCloudItem("GPX", fixture.tracks.fileName(0));
    QVERIFY(!item.info.isEmpty());
    const auto key = fixture.pendingKey(cloud.syncKey(), item.type, item.name);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(fixture.server.requests.size(), 4);
    QVERIFY(cloud.error().contains("category"));
    QVERIFY(fixture.settings.value(key + "/pending").toBool());
    QCOMPARE(cloud.lastSyncTime(), 0);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(fixture.server.requests.size(), 5);
    QVERIFY(cloud.error().contains("previous upload"));
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(fixture.server.requests.size(), 9);
    QCOMPARE(fixture.server.requests.at(7).fields.queryItemValue("name"), QStringLiteral("Trip.gpx.info"));
    QVERIFY(!fixture.settings.value(key + "/pending").toBool());
    QVERIFY(cloud.lastSyncTime() > 0);
}

void MapViewTest::stopsCloudSidecarAfterAutoSyncReenabled()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CloudSidecarFixture fixture{directory};
    fixture.prepare();
    if (QTest::currentTestFailed()) return;
    PlaceBackup local(fixture.favorites, fixture.tracks);
    CloudBackup cloud(fixture.settings, fixture.server.endpoint());
    cloud.setLocalBackup(local);
    const QByteArray empty = R"({"allFiles":[]})";
    fixture.server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})", false, [&cloud] {
             cloud.setAutoSync(false);
             cloud.setAutoSync(true);
         }},
        {"200 OK", empty}, {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})"},
        {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"Trip.gpx.info","filesize":100,"updatetimems":1235}]})"}
    };
    fixture.signInForTrackSync(cloud);
    if (QTest::currentTestFailed()) return;
    const auto item = local.prepareCloudItem("GPX", fixture.tracks.fileName(0));
    QVERIFY(!item.info.isEmpty());
    const auto key = fixture.pendingKey(cloud.syncKey(), item.type, item.name);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(fixture.server.requests.size(), 4);
    QVERIFY(cloud.error().contains("stopped"));
    QVERIFY(fixture.settings.value(key + "/pending").toBool());
    QCOMPARE(cloud.lastSyncTime(), 0);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(fixture.server.requests.size(), 5);
    QVERIFY(cloud.error().contains("previous upload"));
    cloud.retryPendingUpload();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(fixture.server.requests.size(), 9);
    QCOMPARE(fixture.server.requests.at(7).fields.queryItemValue("name"), QStringLiteral("Trip.gpx.info"));
    QVERIFY(!fixture.settings.value(key + "/pending").toBool());
    QVERIFY(cloud.lastSyncTime() > 0);
}

void MapViewTest::cloudSidecarIgnoresOtherCategoryToggle()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CloudSidecarFixture fixture{directory};
    fixture.prepare();
    if (QTest::currentTestFailed()) return;
    PlaceBackup local(fixture.favorites, fixture.tracks);
    CloudBackup cloud(fixture.settings, fixture.server.endpoint());
    cloud.setLocalBackup(local);
    const QByteArray empty = R"({"allFiles":[]})";
    fixture.server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"200 OK", empty},
        {"200 OK", R"({"status":"ok","updatetime":1234})", false, [&cloud] {
             cloud.setSyncCategoryEnabled("FAVOURITES", false);
             cloud.setSyncCategoryEnabled("FAVOURITES", true);
         }},
        {"200 OK", R"({"status":"ok","updatetime":1235})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":100,"updatetimems":1234},{"type":"GPX","name":"Trip.gpx.info","filesize":100,"updatetimems":1235}]})"}
    };
    fixture.signInForTrackSync(cloud);
    if (QTest::currentTestFailed()) return;
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(fixture.server.requests.size(), 6);
    QCOMPARE(fixture.server.requests.at(4).fields.queryItemValue("name"), QStringLiteral("Trip.gpx.info"));
    QVERIFY(cloud.lastSyncTime() > 0);
}
