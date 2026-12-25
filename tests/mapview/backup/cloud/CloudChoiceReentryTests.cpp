#include <OsmAndCore/QtExtensions.h>

#include "CloudReconciliationTest.h"
#include "mapview/backup/CloudBackupTestSupport.h"
#include "mapview/backup/CloudServer.h"
#include "backup/CloudBackup.h"
#include "backup/CloudGpx.h"
#include "backup/PlaceBackup.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using CloudBackupTestSupport::CloudServer;
using CloudBackupTestSupport::prepareCloudFavoriteAutoSync;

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
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    Favorites otherFavorites(directory.filePath("other.gpx"));
    Tracks otherTracks(directory.filePath("other-tracks"));
    PlaceBackup other(otherFavorites, otherTracks);
    QVERIFY(favorites.add("Local home", "personal", {24.11, 56.94}));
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
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "reentry@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    const auto conflict = cloud.conflict();
    const int callbackRequest = download ? 5 : 4;
    bool interrupted = false;
    connect(&local, &PlaceBackup::resultChanged, &cloud, [&] {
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
    QCOMPARE(favorites.rowCount(), 1);
    QCOMPARE(favorites.favoriteDetails(0).value("name").toString(), QStringLiteral("Local home"));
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
