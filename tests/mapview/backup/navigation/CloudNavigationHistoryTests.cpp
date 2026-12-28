#include <OsmAndCore/QtExtensions.h>

#include "CloudNavigationHistoryTest.h"
#include "mapview/backup/CloudBackupTestSupport.h"
#include "mapview/backup/CloudServer.h"
#include "mapview/TestSupport.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/CloudBackup.h"
#include "backup/CloudGpx.h"
#include "backup/PlaceBackup.h"
#include "search/SearchHistory.h"

#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;
using CloudBackupTestSupport::CloudServer;
using CloudBackupTestSupport::uploadedData;

static QList<CloudServer::Response> navigationRestartResponses()
{
    const CloudServer::Response login{"200 OK", R"({"id":"1","accesstoken":"token"})"};
    const CloudServer::Response empty{"200 OK", R"({"allFiles":[]})"};
    const CloudServer::Response uploaded{"200 OK", R"({"status":"ok","updatetime":1234})"};
    const CloudServer::Response inventory{"200 OK",
        R"({"allFiles":[{"type":"NAVIGATION_HISTORY","name":"navigation_history.json",)"
        R"("filesize":100,"updatetimems":1234}]})"};
    return {
        login, empty, empty, uploaded, inventory,
        login, inventory, inventory};
}

void CloudNavigationHistoryTest::mergesCloudNavigationHistoryConflict()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory navigation(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    SearchHistory search(directory.filePath("search.json"));
    QVERIFY(navigation.record("Local", {}, QPointF(24.11, 56.94)));
    QVERIFY(search.record("Search", {}, QPointF(24.12, 56.95)));
    PlaceBackup local(favorites, tracks);
    local.setSearchHistory(&search);
    local.setNavigationHistory(&navigation);
    SearchHistory remoteHistory(directory.filePath("remote.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(remoteHistory.record("Cloud", {}, QPointF(24.13, 56.96)));
    const auto remote = QJsonDocument(QJsonObject{{"items", remoteHistory.backupEntries()}}).toJson();
    const QByteArray inventory = R"({"allFiles":[{"type":"NAVIGATION_HISTORY","name":"navigation_history.json","filesize":100,"updatetimems":1235}]})";
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", QByteArray("not gzip")},
        {"200 OK", inventory}, {"200 OK", CloudGpx::encodeGzip(remote)}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("navigation@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(!cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
    cloud.setSyncCategoryEnabled("NAVIGATION_HISTORY", true);
    QVERIFY(cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
    cloud.setAutoSync(true);
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy() && !cloud.conflict().isEmpty());
    QCOMPARE(cloud.conflict().value("type").toString(), QStringLiteral("NAVIGATION_HISTORY"));
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(navigation.count(), 1);
    QVERIFY(!cloud.conflict().isEmpty());
    cloud.resolveConflictWithCloud();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.conflict().isEmpty());
    QVERIFY(!cloud.autoSync());
    QCOMPARE(navigation.count(), 2);
    QCOMPARE(search.count(), 1);
    SearchHistory reopened(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(reopened.count(), 2);
    QVERIFY(cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
}

void CloudNavigationHistoryTest::syncsCloudNavigationHistoryAfterRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory navigation(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(navigation.record("Destination", {}, QPointF(24.11, 56.94)));
    PlaceBackup local(favorites, tracks);
    local.setNavigationHistory(&navigation);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = navigationRestartResponses();
    {
        CloudBackup cloud(settings, server.endpoint());
        cloud.setLocalBackup(local);
        cloud.begin("navigation@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        cloud.setSyncCategoryEnabled("NAVIGATION_HISTORY", true);
        cloud.setAutoSync(true);
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy());
        QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
        QCOMPARE(server.requests.size(), 5);
        QCOMPARE(server.requests.at(3).fields.queryItemValue("type"), QStringLiteral("NAVIGATION_HISTORY"));
        QCOMPARE(server.requests.at(3).fields.queryItemValue("autoSync"), QStringLiteral("true"));
        QVERIFY(!uploadedData(server.requests.at(3), "navigation_history.json").isEmpty());
    }
    settings.sync();
    {
        QSettings reopened(directory.filePath("sync.ini"), QSettings::IniFormat);
        CloudBackup cloud(reopened, server.endpoint());
        cloud.setLocalBackup(local);
        cloud.begin("navigation@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        QVERIFY(cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
        QVERIFY(cloud.autoSync());
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy());
        QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
        QCOMPARE(server.requests.size(), 8);
    }
}

void CloudNavigationHistoryTest::cloudNavigationSyncProcessRestart()
{
    const auto phase = qEnvironmentVariable("OSMLIN_NAV_CLOUD_RESTART_PHASE");
    if (!phase.isEmpty()) {
        const QDir directory(qEnvironmentVariable("OSMLIN_NAV_CLOUD_RESTART_DIR"));
        QSettings prefs(directory.filePath("sync.ini"), QSettings::IniFormat);
        Favorites favorites(directory.filePath("favorites.gpx"));
        Tracks tracks(directory.filePath("tracks"));
        SearchHistory history(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
        PlaceBackup local(favorites, tracks);
        local.setNavigationHistory(&history);
        if (phase == "first")
            QVERIFY(history.record("Destination", {}, QPointF(24.11, 56.94)));
        else
            QCOMPARE(history.count(), 1);
        CloudBackup cloud(prefs, QUrl(qEnvironmentVariable("OSMLIN_NAV_CLOUD_RESTART_ENDPOINT")));
        cloud.setLocalBackup(local);
        cloud.begin("navigation-restart@example.org", true);
        QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
        if (phase == "first") {
            cloud.setSyncCategoryEnabled("NAVIGATION_HISTORY", true);
            cloud.setAutoSync(true);
        } else {
            QVERIFY(cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
            QVERIFY(cloud.autoSync());
            QVERIFY(cloud.lastSyncTime() > 0);
        }
        cloud.syncNow();
        QTRY_VERIFY(!cloud.busy());
        QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
        prefs.sync();
        QCOMPARE(prefs.status(), QSettings::NoError);
        return;
    }

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    CloudServer fixture;
    QVERIFY(fixture.listen(QHostAddress::LocalHost));
    fixture.results = navigationRestartResponses();
    for (const auto &step : {QStringLiteral("first"), QStringLiteral("second")}) {
        QProcess child;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("OSMLIN_NAV_CLOUD_RESTART_PHASE", step);
        environment.insert("OSMLIN_NAV_CLOUD_RESTART_DIR", directory.path());
        environment.insert("OSMLIN_NAV_CLOUD_RESTART_ENDPOINT", fixture.endpoint().toString());
        child.setProcessEnvironment(environment);
        child.start(QCoreApplication::applicationFilePath(),
                    {"--suite", "cloud-navigation-history-gui", "cloudNavigationSyncProcessRestart"});
        QTRY_VERIFY_WITH_TIMEOUT(child.state() == QProcess::NotRunning, 30000);
        const auto output = child.readAllStandardOutput() + child.readAllStandardError();
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
    }
    QCOMPARE(fixture.requests.size(), 8);
    QCOMPARE(fixture.requests.at(3).fields.queryItemValue("type"), QStringLiteral("NAVIGATION_HISTORY"));
    QCOMPARE(fixture.requests.at(3).fields.queryItemValue("autoSync"), QStringLiteral("true"));
    QVERIFY(!uploadedData(fixture.requests.at(3), "navigation_history.json").isEmpty());
}

void CloudNavigationHistoryTest::togglesCloudNavigationCategoryWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QJsonArray files;
    for (int i = 0; i < 12; ++i)
        files.append(QJsonObject{{"type", "GPX"}, {"name", QStringLiteral("Trip%1.gpx").arg(i)},
                                 {"filesize", 100}, {"updatetimems", 1234 + i}});
    const auto inventory = QJsonDocument(QJsonObject{{"allFiles", files}}).toJson();
    server.results = {{"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory}};
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&cloud)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    window->show();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>("cloudBackupAction");
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    cloud.begin("navigation@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(item("cloudCategoryNAVIGATION_HISTORY"));
    auto *category = item("cloudCategoryNAVIGATION_HISTORY");
    auto *touch = QTest::createTouchDevice();
    saveScreenshot(window, QStringLiteral("phone-cloud-category-initial.png"));
    const auto before = category->mapToScene(QPointF()).y();
    const QPoint start(8, window->height() * 3 / 4);
    const QPoint end(8, window->height() / 3);
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).move(0, end, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).release(0, end, window);
    QTest::qWait(1000);
    QVERIFY(category->mapToScene(QPointF()).y() < before - 30);
    saveScreenshot(window, QStringLiteral("phone-cloud-category-scrolled.png"));
    revealControl(category);
    const auto point = sceneCenter(category);
    QVERIFY(window->contentItem()->contains(point));
    QVERIFY(!cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(cloud.syncCategoryEnabled("NAVIGATION_HISTORY"));
    QVERIFY(!cloud.syncCategoryEnabled("SEARCH_HISTORY"));
    saveScreenshot(window, QStringLiteral("phone-cloud-navigation-selected.png"));
    settings.sync();
    QSettings reopened(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudBackup restored(reopened, server.endpoint());
    restored.begin("navigation@example.org", true);
    QVERIFY(restored.syncCategoryEnabled("NAVIGATION_HISTORY"));
}

static void seedHistoryStores(PlaceBackup &local, SearchHistory &navigation, SearchHistory &search)
{
    QVERIFY(navigation.record("Cloud destination", {}, QPointF(24.11, 56.94)));
    QVERIFY(search.record("Search entry", {}, QPointF(24.12, 56.95)));
    local.setSearchHistory(&search);
    local.setNavigationHistory(&navigation);
}

static void serveNavigationHistory(CloudServer &server, const QByteArray &data)
{
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"NAVIGATION_HISTORY","name":"navigation_history.json","filesize":100,"updatetimems":12}]})";
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", R"({"status":"ok","updatetime":1234})"}, {"200 OK", inventory},
        {"200 OK", CloudGpx::encodeGzip(data)},
        {"200 OK", QByteArray("bad gzip")},
        {"200 OK", CloudGpx::encodeGzip(R"({"items":[{"source":"SEARCH"}]})")},
        {"200 OK", CloudGpx::encodeGzip(R"({})")},
        {"200 OK", CloudGpx::encodeGzip(R"({"items":null})")},
        {"200 OK", CloudGpx::encodeGzip(data)}
    };
}

void CloudNavigationHistoryTest::cloudNavigationHistory()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    const auto historyPath = directory.filePath("navigation.json");
    SearchHistory navigation(historyPath, nullptr, nullptr, SearchHistory::Source::Navigation);
    SearchHistory search(directory.filePath("search.json"));
    PlaceBackup local(favorites, tracks);
    seedHistoryStores(local, navigation, search);
    if (QTest::currentTestFailed())
        return;
    const auto item = local.prepareCloudItem("NAVIGATION_HISTORY", "navigation_history.json");
    QVERIFY(!item.data.isEmpty());
    QVERIFY(item.info.isEmpty());
    QVERIFY(item.data.contains("NAVIGATION"));
    CloudServer server;
    serveNavigationHistory(server, item.data);
    if (QTest::currentTestFailed())
        return;
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin("test@example.org", true);
    QTRY_COMPARE(cloud.files().size(), 1);
    const auto version = cloud.files().first().toMap();
    QVERIFY(cloud.canRestore(version));
    cloud.upload("NAVIGATION_HISTORY", "navigation_history.json");
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(server.requests.at(2).fields.queryItemValue("type"), QStringLiteral("NAVIGATION_HISTORY"));
    QCOMPARE(uploadedData(server.requests.at(2), "navigation_history.json"), item.data);
    QVERIFY(navigation.clear());
    QVERIFY(navigation.record("Local destination", {}, QPointF(24.13, 56.96)));
    QCOMPARE(cloud.lastManualRestoreTime(), 0);
    cloud.restore(version);
    QTRY_COMPARE(navigation.count(), 2);
    const auto lastRestore = cloud.lastManualRestoreTime();
    QVERIFY(lastRestore > 0);
    QCOMPARE(search.count(), 1);
    cloud.restore(version);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(navigation.count(), 2);
    cloud.restore(version);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(navigation.count(), 2);
    const auto before = navigation.backupEntries();
    QFile historyFile(historyPath);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    const auto persisted = historyFile.readAll();
    historyFile.close();
    QSignalSpy resets(&navigation, &QAbstractItemModel::modelReset);
    cloud.restore(version);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QCOMPARE(navigation.backupEntries(), before);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    QCOMPARE(historyFile.readAll(), persisted);
    historyFile.close();
    QCOMPARE(resets.size(), 0);
    cloud.restore(version);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(navigation.backupEntries(), before);
    QVERIFY(historyFile.open(QIODevice::ReadOnly));
    QCOMPARE(historyFile.readAll(), persisted);
    historyFile.close();
    QCOMPARE(resets.size(), 0);
    QVERIFY(QFile::remove(historyPath));
    QVERIFY(QDir().mkdir(historyPath));
    cloud.restore(version);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(navigation.count(), 2);
    QCOMPARE(search.count(), 1);
    QVERIFY(cloud.lastManualRestoreTime() >= lastRestore);
}
