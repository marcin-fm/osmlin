#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "cloud/CloudReconciliationTest.h"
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

void MapViewTest::reportsCloudPreferenceWriteFailuresWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("settings.ini"));
    QSettings settings(path, QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup backup(settings, server.endpoint());
    backup.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(backup.state() == CloudBackup::SignedIn && !backup.busy());
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        if (!control || !control->isVisible() || !control->isEnabled())
            return false;
        revealControl(control);
        const auto position = sceneCenter(control);
        return deliverTap(window, touch, position, TapInputMode::CompositorWhenConfigured);
    };

    const auto originalPath = path + QStringLiteral(".saved");
    QVERIFY(QFile::rename(path, originalPath));
    QVERIFY(QDir().mkdir(path));
    QVERIFY(tap("cloudAutoSync"));
    QTRY_VERIFY(backup.preferenceError().contains(QStringLiteral("automatic cloud backup")));
    QVERIFY(!backup.autoSync());
    QTRY_VERIFY(!item("cloudAutoSync")->property("checked").toBool());
    QTRY_VERIFY(item("cloudPreferenceError")->isVisible());
    QVERIFY(tap("cloudCategoryNAVIGATION_HISTORY"));
    QTRY_VERIFY(backup.preferenceError().contains(QStringLiteral("category")));
    QVERIFY(!backup.syncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY")));
    QTRY_VERIFY(!item("cloudCategoryNAVIGATION_HISTORY")->property("checked").toBool());
    QTest::qWait(250); // Allow the inline message to finish opening.
    saveScreenshot(window, QStringLiteral("phone-cloud-preference-write-error.png"));

    QVERIFY(QDir().rmdir(path));
    QVERIFY(QFile::rename(originalPath, path));
    QVERIFY(tap("cloudCategoryNAVIGATION_HISTORY"));
    QTRY_VERIFY(backup.syncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY")));
    QTRY_VERIFY(backup.preferenceError().isEmpty());
    QVERIFY(tap("cloudAutoSync"));
    QTRY_VERIFY(backup.autoSync());

    QVERIFY(QFile::rename(path, originalPath));
    QVERIFY(QDir().mkdir(path));
    QVERIFY(tap("cloudAutoSync"));
    QTRY_VERIFY(!backup.autoSync());
    QTRY_VERIFY(!item("cloudAutoSync")->property("checked").toBool());
    QVERIFY(!backup.preferenceError().isEmpty());
    QVERIFY(tap("cloudCategoryNAVIGATION_HISTORY"));
    QTRY_VERIFY(!backup.syncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY")));
    QTRY_VERIFY(!item("cloudCategoryNAVIGATION_HISTORY")->property("checked").toBool());
    QCOMPARE(server.requests.size(), 2);
}















void MapViewTest::decodesCloudGzipMembers()
{
    const QByteArray firstPlain(70 * 1024, 'a');
    const QByteArray secondPlain(70 * 1024, 'b');
    const auto first = CloudGpx::encodeGzip(firstPlain);
    const auto second = CloudGpx::encodeGzip(secondPlain);
    QVERIFY(!first.isEmpty());
    QVERIFY(!second.isEmpty());
    const auto members = first + second;
    const auto plain = firstPlain + secondPlain;
    const auto limit = plain.size();
    QVERIFY(members.size() < firstPlain.size());
    QCOMPARE(CloudGpx::decodeGzip(first, firstPlain.size()), firstPlain);
    QCOMPARE(CloudGpx::decodeGzip(second, secondPlain.size()), secondPlain);
    QCOMPARE(CloudGpx::decodeGzip(members, limit), plain);
    QVERIFY(CloudGpx::decodeGzip(members, limit - 1).isEmpty());
    QVERIFY(CloudGpx::decodeGzip(members.chopped(1), limit).isEmpty());
    auto corrupt = second;
    corrupt[corrupt.size() - 1] = char(corrupt.at(corrupt.size() - 1) ^ 1);
    QVERIFY(CloudGpx::decodeGzip(first + corrupt, limit).isEmpty());
    QVERIFY(CloudGpx::decodeGzip(members + "junk", limit).isEmpty());
}

static void serveTrackVersions(CloudServer &server)
{
    using namespace MapDownloadFixtures;
    const QByteArray trackXml(waypointGroupGpx);
    const auto split = trackXml.size() / 2;
    const auto firstTrackMember = CloudGpx::encodeGzip(trackXml.first(split));
    const auto secondTrackMember = CloudGpx::encodeGzip(trackXml.sliced(split));
    QVERIFY(!firstTrackMember.isEmpty() && !secondTrackMember.isEmpty());
    const auto track = firstTrackMember + secondTrackMember;
    const QByteArray points = archiveBytes({{"favorites.gpx", R"(<gpx version="1.1" creator="test">
        <wpt lat="56.94" lon="24.11"><name>Cloud point</name><type>Cloud</type></wpt></gpx>)"}}, true);
    QVERIFY(!track.isEmpty() && !points.isEmpty());
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[
            {"type":"GPX","name":"Folder A/Sub/Lake.gpx","filesize":100,"clienttimems":1600000000000,"updatetimems":1785339600000},
            {"type":"FAVOURITES","name":"favorites.gpx","filesize":100,"updatetimems":1785339600001},
            {"type":"GPX","name":"../escape.gpx","filesize":100,"updatetimems":1785339600002},
            {"type":"GPX","name":"Broken/Missing.gpx","filesize":100,"updatetimems":1785339600003},
            {"type":"GPX","name":"Folder A/Sub/Lake.gpx","filesize":-1,"updatetimems":1785339600004},
            {"type":"GPX","name":")" + QByteArray(252, 'a') + R"(.gpx","filesize":100,"updatetimems":1785339600005},
            {"type":"GPX","name":"NoTime.gpx","filesize":100,"updatetimems":1785339600006},
            {"type":"GPX","name":"InvalidTime.gpx","filesize":100,"clienttimems":"invalid","updatetimems":1785339600007},
            {"type":"PROFILE","name":"profile_car.json","filesize":100,"updatetimems":1785339600008}
        ]})"},
        {"200 OK", track},
        {"200 OK", track},
        {"200 OK", points},
        {"200 OK", track.chopped(1)},
        {"200 OK", track},
        {"200 OK", track}
    };
}

static void verifyTrackVersionRequest(const CloudServer &server)
{
    QVERIFY(server.requests.size() >= 3);
    const auto request = server.requests.at(2);
    QCOMPARE(request.method, QByteArray("GET"));
    QCOMPARE(request.path, QStringLiteral("/userdata/download-file"));
    QCOMPARE(request.fields.queryItemValue("name", QUrl::FullyDecoded), QStringLiteral("Folder A/Sub/Lake.gpx"));
    QCOMPARE(request.fields.queryItemValue("updatetime"), QStringLiteral("1785339600000"));
    QCOMPARE(request.fields.queryItemValue("autoSync"), QStringLiteral("false"));
}

void MapViewTest::restoresCloudGpxVersions()
{
    using namespace MapDownloadFixtures;
    QVERIFY(CloudGpx::validPath(QString(251, u'a') + QStringLiteral(".gpx")));
    QVERIFY(!CloudGpx::validPath(QString(252, u'a') + QStringLiteral(".gpx")));
    QVERIFY(CloudGpx::validPath(QString(127, QChar(0x00e9)) + QStringLiteral("/ok.gpx")));
    QVERIFY(!CloudGpx::validPath(QString(128, QChar(0x00e9)) + QStringLiteral("/ok.gpx")));
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    serveTrackVersions(server);
    if (QTest::currentTestFailed())
        return;
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_COMPARE(cloud.files().size(), 9);
    QCOMPARE(cloud.lastManualRestoreTime(), 0);
    QSettings peer(settings.fileName(), QSettings::IniFormat);
    settings.setValue(QStringLiteral("unrelated"), QStringLiteral("old"));
    peer.setValue(QStringLiteral("unrelated"), QStringLiteral("newer"));
    peer.setValue(QStringLiteral("addedByPeer"), QStringLiteral("new"));
    const auto profileRow = cloud.files().last().toMap();
    QCOMPARE(profileRow.value(QStringLiteral("type")).toString(), QStringLiteral("PROFILE"));
    QVERIFY(!cloud.canRestore(profileRow));
    cloud.restore(profileRow);
    QCOMPARE(server.requests.size(), 2);
    QCOMPARE(settings.value(QStringLiteral("unrelated")).toString(), QStringLiteral("newer"));
    QCOMPARE(settings.value(QStringLiteral("addedByPeer")).toString(), QStringLiteral("new"));
    QCOMPARE(cloud.lastManualRestoreTime(), 0);
    QVERIFY(!cloud.canRestore(cloud.files().at(5).toMap()));
    cloud.restore(cloud.files().at(5).toMap());
    QCOMPARE(server.requests.size(), 2);
    QVERIFY(!cloud.canRestore(cloud.files().at(4).toMap()));
    cloud.restore(cloud.files().at(4).toMap());
    QCOMPARE(server.requests.size(), 2);
    auto unknown = cloud.files().first().toMap();
    unknown.insert(QStringLiteral("updated"), 0);
    cloud.restore(unknown);
    QCOMPARE(server.requests.size(), 2);
    const auto restoreStarted = QDateTime::currentMSecsSinceEpoch();
    cloud.restore(cloud.files().first().toMap());
    QTRY_COMPARE(tracks.rowCount(), 1);
    QVERIFY(cloud.lastManualRestoreTime() >= restoreStarted);
    QVERIFY(cloud.lastManualRestoreTime() <= QDateTime::currentMSecsSinceEpoch());
    QCOMPARE(tracks.fileName(0), QStringLiteral("Folder A/Sub/Lake.gpx"));
    QCOMPARE(QFileInfo(directory.filePath(QStringLiteral("tracks/Folder A/Sub/Lake.gpx"))).lastModified().toMSecsSinceEpoch(),
             1600000000000LL);
    verifyTrackVersionRequest(server);
    if (QTest::currentTestFailed())
        return;
    cloud.restore(cloud.files().first().toMap());
    QTRY_COMPARE(tracks.rowCount(), 2);
    QVERIFY(tracks.rowForFile(QStringLiteral("Folder A/Sub/Lake (2).gpx")) >= 0);
    QCOMPARE(QFileInfo(directory.filePath(QStringLiteral("tracks/Folder A/Sub/Lake (2).gpx"))).lastModified().toMSecsSinceEpoch(),
             1600000000000LL);
    const auto favoritesRestoreStarted = QDateTime::currentMSecsSinceEpoch();
    cloud.restore(cloud.files().at(1).toMap());
    QTRY_COMPARE(favorites.rowCount(), 1);
    QVERIFY(favorites.groups().contains(QStringLiteral("Cloud")));
    const auto requestsBeforeInvalid = server.requests.size();
    const auto lastRestore = cloud.lastManualRestoreTime();
    QVERIFY(lastRestore >= favoritesRestoreStarted);
    cloud.restore(cloud.files().at(2).toMap());
    QCOMPARE(server.requests.size(), requestsBeforeInvalid);
    QCOMPARE(tracks.rowCount(), 2);
    QCOMPARE(cloud.lastManualRestoreTime(), lastRestore);
    cloud.restore(cloud.files().at(3).toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!tracks.folders().contains(QStringLiteral("Broken")));
    QCOMPARE(tracks.rowCount(), 2);
    QCOMPARE(cloud.lastManualRestoreTime(), lastRestore);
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
        QCOMPARE(reopened.lastManualRestoreTime(), lastRestore);
        reopened.signOut();
        reopened.begin(QStringLiteral("other@example.org"), true);
        QTRY_VERIFY(reopened.state() == CloudBackup::SignedIn && !reopened.busy());
        QCOMPARE(reopened.lastManualRestoreTime(), 0);
    }
    int expectedTracks = 2;
    for (const auto &version : cloud.files().mid(6, 2)) {
        const auto start = QDateTime::currentMSecsSinceEpoch();
        const auto row = version.toMap();
        QVERIFY(!row.contains(QStringLiteral("sourceModified")));
        cloud.restore(row);
        ++expectedTracks;
        QTRY_COMPARE(tracks.rowCount(), expectedTracks);
        QVERIFY(cloud.error().isEmpty());
        const auto modified = QFileInfo(directory.filePath(QStringLiteral("tracks/") + row.value("name").toString()))
                                  .lastModified().toMSecsSinceEpoch();
        QVERIFY(modified >= start - 1000 && modified <= QDateTime::currentMSecsSinceEpoch() + 1000);
    }
}

void MapViewTest::restoresCloudGpxAppearance_data()
{
    QTest::addColumn<int>("trackRow");
    QTest::addColumn<bool>("deletedTrack");
    QTest::addColumn<bool>("deletedInfo");
    QTest::addColumn<QByteArray>("infoStatus");
    QTest::addColumn<QByteArray>("info");
    QTest::addColumn<bool>("styled");
    QTest::addColumn<QVariantMap>("split");
    QTest::addColumn<bool>("partial");
    const QByteArray valid = R"({"type":"GPX","file":"/tracks/Trips/Lake.gpx","subtype":"gpx","color":"#f1234567","width":6})";
    QTest::newRow("current version") << 0 << false << false << QByteArray("200 OK") << valid << true << QVariantMap() << false;
    const auto withSplit = [&](const QByteArray &fields) { return valid.chopped(1) + ',' + fields + '}'; };
    QTest::newRow("distance split") << 0 << false << false << QByteArray("200 OK")
        << withSplit(R"("split_type":"distance","split_interval":125.5)") << true
        << QVariantMap{{"type", QStringLiteral("distance")}, {"interval", 125.5}} << false;
    QTest::newRow("time split") << 0 << false << false << QByteArray("200 OK")
        << withSplit(R"("split_type":"time","split_interval":"30")") << true
        << QVariantMap{{"type", QStringLiteral("time")}, {"interval", 30.0}} << false;
    QTest::newRow("split disabled") << 0 << false << false << QByteArray("200 OK")
        << withSplit(R"("split_type":"no_split")") << true
        << QVariantMap{{"type", QStringLiteral("no_split")}, {"interval", 0}} << false;
    QTest::newRow("invalid split") << 0 << false << false << QByteArray("200 OK")
        << withSplit(R"("split_type":"time","split_interval":1.5)") << true << QVariantMap() << true;
    QTest::newRow("historical version") << 1 << false << false << QByteArray() << QByteArray() << false << QVariantMap() << false;
    QTest::newRow("deleted track") << 0 << true << false << QByteArray() << QByteArray() << false << QVariantMap() << false;
    QTest::newRow("deleted sidecar") << 0 << false << true << QByteArray() << QByteArray() << false << QVariantMap() << false;
    QTest::newRow("different path") << 0 << false << false << QByteArray("200 OK")
        << QByteArray(R"({"type":"GPX","file":"/tracks/Other/Lake.gpx","color":"#f1234567"})") << false << QVariantMap() << true;
    QTest::newRow("sidecar download error") << 0 << false << false << QByteArray("404 Not Found")
        << QByteArray("not found") << false << QVariantMap() << true;
    QTest::newRow("invalid JSON") << 0 << false << false << QByteArray("200 OK") << QByteArray("{") << false << QVariantMap() << true;
    QTest::newRow("oversized decoded sidecar") << 0 << false << false << QByteArray("200 OK")
        << QByteArray(CloudGpx::appearanceLimit + 1, ' ') << false << QVariantMap() << true;
}

void MapViewTest::restoresCloudGpxAppearance()
{
    QFETCH(int, trackRow);
    QFETCH(bool, deletedTrack);
    QFETCH(bool, deletedInfo);
    QFETCH(QByteArray, infoStatus);
    QFETCH(QByteArray, info);
    QFETCH(bool, styled);
    QFETCH(QVariantMap, split);
    QFETCH(bool, partial);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const auto trackPath = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(trackPath);
    PlaceBackup local(favorites, tracks);
    auto inventory = QByteArray(R"({"allFiles":[
        {"type":"GPX","name":"Trips/Lake.gpx","filesize":100,"updatetimems":1785339600004},
        {"type":"GPX","name":"Trips/Lake.gpx","filesize":100,"updatetimems":1785339600000},
        {"type":"GPX","name":"Trips/Lake.gpx.info","filesize":100,"updatetimems":1785339600003},
        {"type":"GPX","name":"Trips/Lake.gpx.info","filesize":100,"updatetimems":1785339600005})");
    if (deletedTrack)
        inventory += R"(,{"type":"GPX","name":"Trips/Lake.gpx","filesize":-1,"updatetimems":1785339600006})";
    if (deletedInfo)
        inventory += R"(,{"type":"GPX","name":"Trips/Lake.gpx.info","filesize":-1,"updatetimems":1785339600006})";
    inventory += "]}";

    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", inventory},
        {"200 OK", CloudGpx::encodeGzip(waypointGroupGpx)}
    };
    if (!infoStatus.isEmpty())
        server.results.append({infoStatus, CloudGpx::encodeGzip(info)});

    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_COMPARE(cloud.files().size(), (deletedInfo || deletedTrack) ? 5 : 4);
    cloud.restore(cloud.files().at(trackRow).toMap());
    QTRY_COMPARE(tracks.rowCount(), 1);
    QVERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), infoStatus.isEmpty() ? 3 : 4);
    QCOMPARE(cloud.lastManualRestoreTime() > 0, !partial);
    QCOMPARE(cloud.result().contains(QStringLiteral("unavailable")), partial);
    QCOMPARE(tracks.fileName(0), QStringLiteral("Trips/Lake.gpx"));
    if (!infoStatus.isEmpty()) {
        const auto request = server.requests.constLast();
        QCOMPARE(request.fields.queryItemValue("name", QUrl::FullyDecoded), QStringLiteral("Trips/Lake.gpx.info"));
        QCOMPARE(request.fields.queryItemValue("updatetime"), QStringLiteral("1785339600005"));
    }
    if (styled) {
        QCOMPARE(tracks.appearance(0).value("color").toString(), QStringLiteral("#f1234567"));
        QCOMPARE(tracks.appearance(0).value("width").toString(), QStringLiteral("6"));
        Tracks reopened(trackPath);
        QCOMPARE(reopened.appearance(0), tracks.appearance(0));
        QCOMPARE(reopened.splitOptions(0), split);
    } else {
        QVERIFY(tracks.appearance(0).isEmpty());
    }
    QCOMPARE(tracks.splitOptions(0), split);
}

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
    for (const auto &step : {QStringLiteral("first"), QStringLiteral("second")}) {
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
