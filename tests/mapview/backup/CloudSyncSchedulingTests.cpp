#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "cloud/CloudReconciliationTest.h"
#include "mapview/backup/CloudBackupTestSupport.h"
#include "mapview/TestSupport.h"
#include "fixtures/WaypointGroup.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/PlaceBackup.h"
#include "backup/cloud/CloudHttpRequest.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QHostAddress>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QVariantMap>
#include <QtTest>

#include <limits>

using CloudBackupTestSupport::CloudServer;

void CloudReconciliationTest::suppressesCancelledCloudRequest()
{
    QTcpServer pendingServer;
    QVERIFY(pendingServer.listen(QHostAddress::LocalHost));

    CloudHttpRequest request;
    int completions = 0;
    QByteArray completedBody;
    const auto url = QUrl(QStringLiteral("http://127.0.0.1:%1/pending").arg(pendingServer.serverPort()));
    request.get(QNetworkRequest(url), 1024, [&](CloudHttpRequest::Result result) {
        ++completions;
        completedBody = result.body;
    });
    QTRY_VERIFY(pendingServer.hasPendingConnections());
    auto *cancelledSocket = pendingServer.nextPendingConnection();
    QVERIFY(cancelledSocket);

    request.get(QNetworkRequest(url), 1024, [&](CloudHttpRequest::Result result) {
        ++completions;
        completedBody = result.body;
    });
    QTRY_VERIFY(pendingServer.hasPendingConnections());
    auto *currentSocket = pendingServer.nextPendingConnection();
    QVERIFY(currentSocket);
    QTRY_VERIFY(currentSocket->canReadLine());
    QCOMPARE(currentSocket->readLine().trimmed(), QByteArrayLiteral("GET /pending HTTP/1.1"));
    currentSocket->readAll();
    const QByteArray currentBody = QByteArrayLiteral("current-request");
    const QByteArray staleBody = QByteArrayLiteral("stale-request");
    cancelledSocket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(staleBody.size())
                           + "\r\nConnection: close\r\n\r\n" + staleBody);
    cancelledSocket->disconnectFromHost();
    QCoreApplication::processEvents();
    QCOMPARE(completions, 0);
    QVERIFY(request.busy());
    currentSocket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(currentBody.size())
                         + "\r\nConnection: close\r\n\r\n" + currentBody);
    currentSocket->disconnectFromHost();

    QTRY_COMPARE(completions, 1);
    QCOMPARE(completedBody, currentBody);
    QVERIFY(!request.busy());
    delete cancelledSocket;
}

void MapViewTest::schedulesCloudSyncOnResume()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    const auto active = [] {
        return QMetaObject::invokeMethod(qGuiApp, "applicationStateChanged", Qt::DirectConnection,
                                        Q_ARG(Qt::ApplicationState, Qt::ApplicationActive));
    };
    QVERIFY(active());
    QVERIFY(!cloud.m_schedule.m_resumeTimer.isActive());
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(active());
    QVERIFY(!cloud.m_schedule.m_resumeTimer.isActive());
    cloud.setAutoSync(true);
    cloud.m_schedule.m_syncTimer.start(3600000);
    QVERIFY(active());
    QVERIFY(cloud.m_schedule.m_resumeTimer.remainingTime() > 19000);
    QVERIFY(cloud.m_schedule.m_resumeTimer.remainingTime() <= 21000);
    QVERIFY(active());
    QVERIFY(cloud.m_schedule.m_resumeTimer.remainingTime() <= 21000);
    // Simulate an attempt after activation, just before the callback.
    settings.setValue(cloud.syncKey() + "/lastAttempt", QDateTime::currentMSecsSinceEpoch());
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_schedule.m_resumeTimer, "timeout", Qt::DirectConnection));
    QVERIFY(cloud.m_schedule.m_syncTimer.remainingTime() > 55000);
    QVERIFY(cloud.m_schedule.m_syncTimer.remainingTime() <= 61000);
    settings.setValue(cloud.syncKey() + "/lastAttempt", QDateTime::currentMSecsSinceEpoch() - 120000);
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_schedule.m_resumeTimer, "timeout", Qt::DirectConnection));
    QVERIFY(cloud.m_schedule.m_syncTimer.remainingTime() <= 1000);
    cloud.m_schedule.m_syncTimer.start(3600000);
    settings.setValue(cloud.syncKey() + "/lastAttempt", QDateTime::currentMSecsSinceEpoch());
    cloud.m_schedule.m_resumeTimer.start(1);
    QTRY_VERIFY(!cloud.m_schedule.m_resumeTimer.isActive());
    QVERIFY(cloud.m_schedule.m_syncTimer.remainingTime() > 55000);
    QVERIFY(cloud.m_schedule.m_syncTimer.remainingTime() <= 61000);
    cloud.m_schedule.m_syncTimer.start(5000);
    settings.setValue(cloud.syncKey() + "/lastAttempt", std::numeric_limits<qint64>::max());
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_schedule.m_resumeTimer, "timeout", Qt::DirectConnection));
    QVERIFY(cloud.m_schedule.m_syncTimer.remainingTime() <= 5250);
    cloud.m_schedule.m_syncTimer.start(3600000);
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_schedule.m_resumeTimer, "timeout", Qt::DirectConnection));
    QVERIFY(cloud.m_schedule.m_syncTimer.remainingTime() > 55000);
    QVERIFY(cloud.m_schedule.m_syncTimer.remainingTime() <= 61000);
    cloud.setAutoSync(false);
    QVERIFY(!cloud.m_schedule.m_resumeTimer.isActive());
    QVERIFY(!cloud.m_schedule.m_syncTimer.isActive());
    QVERIFY(active());
    QVERIFY(!cloud.m_schedule.m_resumeTimer.isActive());
    cloud.setAutoSync(true);
    QVERIFY(active());
    cloud.signOut();
    QVERIFY(!cloud.m_schedule.m_resumeTimer.isActive());
    QVERIFY(!cloud.m_schedule.m_syncTimer.isActive());
    QVERIFY(active());
    QVERIFY(!cloud.m_schedule.m_resumeTimer.isActive());
    QCOMPARE(server.requests.size(), 2);
}

void MapViewTest::retriesCloudSyncAfterInitialListFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray device = R"({"id":"1","accesstoken":"token"})";
    server.results = {
        {"200 OK", device}, {"503 Unavailable", "{}"},
        {"200 OK", device}, {"200 OK", R"({"allFiles":[{"name":"incomplete.gpx"}]})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);

    cloud.begin("disabled@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(!cloud.m_schedule.m_syncTimer.isActive());
    cloud.signOut();

    const auto account = QCryptographicHash::hash("enabled@example.org", QCryptographicHash::Sha256).toHex();
    settings.setValue(QStringLiteral("cloud/sync/") + QString::fromLatin1(account) + "/enabled", true);
    cloud.begin("enabled@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    QCOMPARE(server.requests.size(), 4);

    cloud.m_schedule.m_syncTimer.stop();
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_schedule.m_syncTimer, "timeout"));
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 5);
    QCOMPARE(server.requests.last().path, QStringLiteral("/userdata/list-files"));
    QVERIFY(cloud.lastSyncTime() > 0);
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    cloud.m_schedule.m_resumeTimer.stop();
    QVERIFY(!cloud.m_schedule.m_resumeTimer.isActive());
    QVERIFY(QMetaObject::invokeMethod(qGuiApp, "applicationStateChanged", Qt::DirectConnection,
                                      Q_ARG(Qt::ApplicationState, Qt::ApplicationActive)));
    QVERIFY(cloud.m_schedule.m_resumeTimer.isActive());
    int observedChanges = 0;
    connect(&cloud, &CloudBackup::changed, &cloud, [&] {
        ++observedChanges;
        QVERIFY(!cloud.autoSync());
        QVERIFY(!cloud.m_schedule.m_syncTimer.isActive());
        QVERIFY(!cloud.m_schedule.m_resumeTimer.isActive());
    });
    QVERIFY(cloud.m_schedule.m_resumeTimer.isActive());
    cloud.setAutoSync(false);
    QCOMPARE(observedChanges, 1);
    QVERIFY(!cloud.m_schedule.m_syncTimer.isActive());
}

void MapViewTest::manuallyRecoversCloudSyncAfterInitialHttpFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"503 Unavailable", "{}"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    const auto account = QCryptographicHash::hash("enabled@example.org", QCryptographicHash::Sha256).toHex();
    settings.setValue(QStringLiteral("cloud/sync/") + QString::fromLatin1(account) + "/enabled", true);
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("enabled@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    QCOMPARE(server.requests.size(), 2);

    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.size(), 3);
    QCOMPARE(server.requests.last().path, QStringLiteral("/userdata/list-files"));
    QVERIFY(cloud.lastSyncTime() > 0);
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    cloud.signOut();
    QCOMPARE(cloud.state(), CloudBackup::SignedOut);
    QVERIFY(!cloud.m_schedule.m_syncTimer.isActive());
    QVERIFY(!cloud.m_schedule.m_resumeTimer.isActive());
    QCOMPARE(server.requests.size(), 3);
}

void MapViewTest::preservesEarlierCloudTimerAndRecoversListFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray empty = R"({"allFiles":[]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", empty},
        {"500 Internal Server Error", R"({"error":"temporary failure"})"},
        {"200 OK", empty}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("timer@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QCOMPARE(server.requests.size(), 2);

    cloud.setAutoSync(true);
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    const auto initialInterval = cloud.m_schedule.m_syncTimer.interval();
    const auto initialTimer = cloud.m_schedule.m_syncTimer.timerId();
    cloud.setSyncCategoryEnabled(QStringLiteral("NAVIGATION_HISTORY"), true);
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    QCOMPARE(cloud.m_schedule.m_syncTimer.interval(), initialInterval);
    QCOMPARE(cloud.m_schedule.m_syncTimer.timerId(), initialTimer);

    cloud.m_schedule.m_syncTimer.stop();
    QVERIFY(QMetaObject::invokeMethod(&cloud.m_schedule.m_syncTimer, "timeout"));
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 3);
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    QVERIFY(cloud.m_schedule.m_syncTimer.interval() > initialInterval);

    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QCOMPARE(server.requests.last().path, QStringLiteral("/userdata/list-files"));
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
}

static void importSyncTrip(const QTemporaryDir &directory, Tracks &tracks)
{
    const auto source = directory.filePath("Trip.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, MapViewTestSupport::waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
}

static void serveEmptyCloud(CloudServer &server)
{
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {{"200 OK", R"({"id":"1","accesstoken":"token"})"},
                      {"200 OK", R"({"allFiles":[]})"}};
}

void MapViewTest::schedulesCloudSyncAfterTrackSettings()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    importSyncTrip(directory, tracks);
    if (QTest::currentTestFailed())
        return;
    QSignalSpy changed(&local, &PlaceBackup::cloudItemsChanged);
    CloudServer server;
    serveEmptyCloud(server);
    if (QTest::currentTestFailed())
        return;
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());

    QVERIFY(tracks.setSplitOptions(0, "distance", 1000));
    QCOMPARE(changed.size(), 1);
    QVERIFY(!cloud.m_schedule.m_syncTimer.isActive());
    cloud.setAutoSync(true);
    cloud.m_schedule.m_syncTimer.stop();
    QVERIFY(tracks.setAppearance(0, "#0033aa", "thin"));
    QCOMPARE(changed.size(), 2);
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    QCOMPARE(cloud.m_schedule.m_syncTimer.interval(), 60000);
    cloud.m_schedule.m_syncTimer.stop();
    QVERIFY(tracks.setAppearance(0, "#0033aa", "thin"));
    QVERIFY(tracks.setSplitOptions(0, "distance", 1000));
    QVERIFY(tracks.setBatchAppearance({tracks.fileName(0)}, {{"width", "thin"}}));
    QCOMPARE(changed.size(), 2);
    QVERIFY(!cloud.m_schedule.m_syncTimer.isActive());
    QVERIFY(tracks.setBatchAppearance({tracks.fileName(0)},
                                      {{"split", QVariantMap{{"type", "time"}, {"interval", 60}}}}));
    QCOMPARE(changed.size(), 3);
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    cloud.m_schedule.m_syncTimer.stop();
    QVERIFY(!tracks.setSplitOptions(0, "time", 0));
    QCOMPARE(changed.size(), 3);
    const auto selection = directory.filePath("tracks/selection.ini");
    QVERIFY(QFile::remove(selection));
    QVERIFY(QDir().mkdir(selection));
    const auto beforeSplit = tracks.splitOptions(0);
    const auto beforeAppearance = tracks.appearance(0);
    QVERIFY(!tracks.setSplitOptions(0, "time", 120));
    QVERIFY(!tracks.setAppearance(0, "#112233", "bold"));
    QVERIFY(!tracks.setBatchAppearance({tracks.fileName(0)}, {{"width", "bold"}}));
    QCOMPARE(tracks.splitOptions(0), beforeSplit);
    QCOMPARE(tracks.appearance(0), beforeAppearance);
    QCOMPARE(changed.size(), 3);
    QVERIFY(!cloud.m_schedule.m_syncTimer.isActive());
    QVERIFY(QDir().rmdir(selection));
    QVERIFY(tracks.setSplitOptions(0, "time", 120));
    QCOMPARE(changed.size(), 4);
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    Tracks reopened(directory.filePath("tracks"));
    QCOMPARE(reopened.splitOptions(0), tracks.splitOptions(0));
}

void MapViewTest::schedulesCloudSyncSoonAfterLocalChange()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("dev@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());

    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && cloud.lastSyncTime() > 0);
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    QCOMPARE(cloud.m_schedule.m_syncTimer.interval(), 60 * 60 * 1000);

    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    QCOMPARE(cloud.m_schedule.m_syncTimer.interval(), 60 * 1000);

    cloud.m_schedule.m_syncTimer.start(5000);
    QVERIFY(favorites.add("Second", "Trips", {24.12, 56.95}));
    QCOMPARE(cloud.m_schedule.m_syncTimer.interval(), 5000);

    cloud.setAutoSync(false);
    QVERIFY(favorites.add("Third", "Trips", {24.13, 56.96}));
    QVERIFY(!cloud.m_schedule.m_syncTimer.isActive());
    QCOMPARE(server.requests.size(), 3);
}
