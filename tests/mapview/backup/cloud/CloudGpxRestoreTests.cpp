#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/backup/CloudServer.h"
#include "fixtures/WaypointGroup.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/CloudBackup.h"
#include "backup/CloudGpx.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QByteArray>
#include <QDateTime>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;
using CloudBackupTestSupport::CloudServer;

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

static void serveCloudTrack(CloudServer &server, bool deletedTrack, bool deletedInfo,
                            const QByteArray &infoStatus, const QByteArray &info)
{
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

    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", inventory},
        {"200 OK", CloudGpx::encodeGzip(waypointGroupGpx)}
    };
    if (!infoStatus.isEmpty())
        server.results.append({infoStatus, CloudGpx::encodeGzip(info)});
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
    CloudServer server;
    serveCloudTrack(server, deletedTrack, deletedInfo, infoStatus, info);
    if (QTest::currentTestFailed())
        return;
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
