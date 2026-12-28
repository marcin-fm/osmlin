#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/backup/cloud/CloudReconciliationTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/backup/CloudBackupTestSupport.h"
#include "mapview/backup/CloudTouch.h"
#include "mapview/TestSupport.h"
#include "fixtures/WaypointGroup.h"
#include "backup/CloudGpx.h"
#include "backup/PlaceBackup.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "mapview/backup/CloudServer.h"
#include "backup/CloudBackup.h"

#include <QAccessible>
#include <QCryptographicHash>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QUrlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <limits>

using namespace MapViewTestSupport;
using CloudBackupTestSupport::CloudServer;
using CloudBackupTestSupport::cloudInventory;
using CloudBackupTestSupport::deliverTap;
using CloudBackupTestSupport::TapInputMode;
using CloudBackupTestSupport::uploadedData;

void MapViewTest::rejectsAmbiguousCloudVersionInventory()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray duplicate = R"({"allFiles":[
        {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10},
        {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10},
        {"type":"GPX","name":"Other.gpx","filesize":10,"updatetimems":10}]})";
    const QByteArray ambiguous = R"({"allFiles":[
        {"type":"GPX","name":"Trip.gpx","filesize":-1,"updatetimems":10},
        {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", duplicate}, {"200 OK", ambiguous}, {"200 OK", duplicate}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(cloud.files().size(), 2);
    const auto trip = cloud.files().first().toMap();
    QCOMPARE(trip.value("name").toString(), QStringLiteral("Trip.gpx"));
    QVERIFY(cloud.canMoveToTrash(trip));

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.files().isEmpty());
    QVERIFY(!cloud.canMoveToTrash(trip));
    QVERIFY(!cloud.canRestoreFromTrash(trip));
    cloud.deleteVersion(trip);
    cloud.moveToTrash(trip);
    cloud.restoreFromTrash(trip);
    QCOMPARE(server.requests.size(), 3);

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(cloud.files().size(), 2);
    QVERIFY(cloud.canMoveToTrash(trip));
}

void MapViewTest::retainsCloudInventoryAfterMalformedRefreshError()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":123}]})"},
        {"200 OK", R"({"allFiles":[],"error":false})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    const auto files = cloud.files();
    QCOMPARE(files.size(), 1);

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 3);
    QCOMPARE(cloud.state(), CloudBackup::SignedIn);
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(cloud.files(), files);

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.files().isEmpty());
}

void MapViewTest::rejectsFractionalCloudInventoryNumbers()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray valid = R"({"allFiles":[
        {"type":"GPX","name":"Trip.gpx","filesize":-1,"updatetimems":"1234"}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", valid},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":-0.5,"updatetimems":1235}]})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":1,"updatetimems":1235.5}]})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":9223372036854775808,"updatetimems":1235}]})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":"-9223372036854775809","updatetimems":1235}]})"},
        {"200 OK", R"({"allFiles":[
            {"type":"GPX","name":"DeletedNumeric.gpx","filesize":-9223372036854775808,"updatetimems":1235},
            {"type":"GPX","name":"DeletedString.gpx","filesize":"-9223372036854775808","updatetimems":1236},
            {"type":"GPX","name":"Trip.gpx","filesize":9223372036854775807,"updatetimems":1237}]})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trip.gpx","filesize":"0","updatetimems":1235}]})"},
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin("test@example.org", true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    QCOMPARE(cloud.files().size(), 1);
    const auto previous = cloud.files();
    QVERIFY(previous.first().toMap().value("deleted").toBool());

    for (int attempt = 0; attempt < 4; ++attempt) {
        cloud.refresh();
        QTRY_VERIFY(!cloud.busy());
        QVERIFY(!cloud.error().isEmpty());
        QCOMPARE(cloud.files(), previous);
    }

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(cloud.files().size(), 3);
    const auto numericDeleted = cloud.files().at(0).toMap();
    QCOMPARE(numericDeleted.value("name").toString(), QStringLiteral("DeletedNumeric.gpx"));
    QVERIFY(numericDeleted.value("deleted").toBool());
    QCOMPARE(numericDeleted.value("size").toLongLong(), std::numeric_limits<qint64>::min());
    const auto stringDeleted = cloud.files().at(1).toMap();
    QCOMPARE(stringDeleted.value("name").toString(), QStringLiteral("DeletedString.gpx"));
    QVERIFY(stringDeleted.value("deleted").toBool());
    QCOMPARE(stringDeleted.value("size").toLongLong(), std::numeric_limits<qint64>::min());
    const auto live = cloud.files().at(2).toMap();
    QVERIFY(!live.value("deleted").toBool());
    QCOMPARE(live.value("size").toLongLong(), std::numeric_limits<qint64>::max());
    QCOMPARE(cloud.lastBackupTime(), 1237LL);

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QCOMPARE(cloud.files().size(), 1);
    QVERIFY(!cloud.files().first().toMap().value("deleted").toBool());
    QCOMPARE(cloud.lastBackupTime(), 1235LL);
}

void MapViewTest::signsInToCloudAndListsVersions()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("cloud/deviceId"), QStringLiteral("test-device"));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":104,"message":"Needs verification"}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"400 Bad Request", R"({"error":{"errorCode":105,"message":"Invalid token"}})"},
        {"200 OK", R"({"id":33.5,"accesstoken":"test+token/?&"})"},
        {"200 OK", R"({"id":33,"accesstoken":"test+token/?&"})"},
        {"200 OK", cloudInventory},
        {"200 OK", R"({"allFiles":[{"name":"incomplete.gpx"}]})"},
        {"400 Bad Request", R"({"error":{"errorCode":106,"message":"File not available"}})"},
        {"400 Bad Request", R"({"error":{"errorCode":105}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"allFiles":[{"type":"GPX","name":"Trips/River.gpx","filesize":-1,"updatetimems":1785339600010}]})"},
        {"400 Bad Request", R"({"error":{"errorCode":103,"message":"Not registered"}})"},
        {"200 OK", R"({"status":"ok"})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin(QStringLiteral("invalid"), true);
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(server.requests.isEmpty());
    cloud.begin(QStringLiteral(" dev+maps@example.org "), true);
    QTRY_COMPARE(cloud.state(), CloudBackup::CodeRequired);
    QCOMPARE(server.requests.size(), 2);
    QCOMPARE(server.requests.at(0).method, QByteArray("POST"));
    QCOMPARE(server.requests.at(0).path, QStringLiteral("/userdata/device-register"));
    QCOMPARE(server.requests.at(0).fields.queryItemValue("email", QUrl::FullyDecoded),
             QStringLiteral("dev+maps@example.org"));
    QCOMPARE(server.requests.at(0).fields.queryItemValue("deviceid"), QStringLiteral("test-device"));
    QCOMPARE(server.requests.at(0).fields.queryItemValue("token"), QString());
    QCOMPARE(server.requests.at(1).path, QStringLiteral("/userdata/user-register"));
    QCOMPARE(server.requests.at(1).fields.queryItemValue("login"), QStringLiteral("true"));
    cloud.verify(QStringLiteral("wrong"));
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.state(), CloudBackup::CodeRequired);
    QCOMPARE(cloud.error(), QStringLiteral("OsmAnd Cloud rejected the device ID or token."));
    cloud.verify(QStringLiteral("123456"));
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.state(), CloudBackup::CodeRequired);
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(server.requests.size(), 4);
    cloud.verify(QStringLiteral("123456"));
    QTRY_COMPARE(cloud.state(), CloudBackup::SignedIn);
    QTRY_COMPARE(cloud.files().size(), 3);
    QCOMPARE(server.requests.at(3).fields.queryItemValue("token"), QStringLiteral("123456"));
    QCOMPARE(server.requests.at(4).fields.queryItemValue("token"), QStringLiteral("123456"));
    QCOMPARE(server.requests.at(5).method, QByteArray("GET"));
    QCOMPARE(server.requests.at(5).path, QStringLiteral("/userdata/list-files"));
    QCOMPARE(server.requests.at(5).fields.queryItemValue("deviceid"), QStringLiteral("33"));
    QCOMPARE(server.requests.at(5).fields.queryItemValue("accessToken", QUrl::FullyDecoded),
             QStringLiteral("test+token/?&"));
    QCOMPARE(server.requests.at(5).fields.queryItemValue("allVersions"), QStringLiteral("true"));
    QVERIFY(cloud.files().at(1).toMap().value("deleted").toBool());
    QVERIFY(cloud.files().at(2).toMap().value("metadata").toBool());
    QCOMPARE(cloud.files().at(0).toMap().value("compressedSize").toLongLong(), 123LL);
    QVERIFY(!cloud.files().at(1).toMap().contains("compressedSize"));
    QVERIFY(!cloud.files().at(2).toMap().contains("compressedSize"));
    QCOMPARE(cloud.files().at(0).toMap().value("sourceModified").toLongLong(), 1785339500000LL);
    QVERIFY(!cloud.files().at(1).toMap().contains("sourceModified"));
    QVERIFY(!cloud.files().at(2).toMap().contains("sourceModified"));
    QVERIFY(!cloud.files().at(0).toMap().value("current").toBool());
    QVERIFY(cloud.files().at(1).toMap().value("current").toBool());
    QVERIFY(cloud.files().at(2).toMap().value("current").toBool());
    QCOMPARE(cloud.files().at(0).toMap().value("updated").toLongLong(), 1785339600000LL);
    QCOMPARE(cloud.lastBackupTime(), 1785339600003LL);
    const auto files = cloud.files();
    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(cloud.files(), files);
    auto unknown = files.first().toMap();
    unknown.insert(QStringLiteral("updated"), 1785339600001LL);
    cloud.deleteVersion(unknown);
    QCOMPARE(server.requests.size(), 7);
    cloud.deleteVersion(files.first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QCOMPARE(cloud.files(), files);
    cloud.deleteVersion(files.first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(cloud.error(), QStringLiteral("OsmAnd Cloud rejected the device ID or token."));
    QCOMPARE(cloud.state(), CloudBackup::SignedIn);
    QCOMPARE(cloud.files(), files);
    cloud.deleteVersion(files.first().toMap());
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(cloud.error().isEmpty());
    QVERIFY(!cloud.result().isEmpty());
    QCOMPARE(cloud.files(), QVariantList{files.at(1)});
    const auto request = server.requests.at(9);
    QCOMPARE(request.method, QByteArray("POST"));
    QCOMPARE(request.path, QStringLiteral("/userdata/delete-file-version"));
    QCOMPARE(request.fields.queryItemValue("type"), QStringLiteral("GPX"));
    QCOMPARE(request.fields.queryItemValue("name", QUrl::FullyDecoded), QStringLiteral("Trips/River.gpx"));
    QCOMPARE(request.fields.queryItemValue("updatetime"), QStringLiteral("1785339600000"));
    QCOMPARE(request.fields.queryItemValue("accessToken", QUrl::FullyDecoded), QStringLiteral("test+token/?&"));
    cloud.signOut();
    QCOMPARE(cloud.state(), CloudBackup::SignedOut);
    QVERIFY(cloud.files().isEmpty());
    QCOMPARE(cloud.lastBackupTime(), 0LL);
    const auto codeSentKey = QStringLiteral("cloud/codeSent/") + QString::fromLatin1(
        QCryptographicHash::hash(QByteArray("dev+maps@example.org"), QCryptographicHash::Sha256).toHex());
    QCOMPARE(settings.allKeys(), (QStringList{codeSentKey, QStringLiteral("cloud/deviceId")}));
    QVERIFY(settings.value(codeSentKey).toLongLong() > 0);
    QCOMPARE(settings.value(QStringLiteral("cloud/deviceId")).toString(), QStringLiteral("test-device"));
    cloud.begin(QStringLiteral("new@example.org"), false);
    QTRY_COMPARE(cloud.state(), CloudBackup::CodeRequired);
    QCOMPARE(server.requests.last().fields.queryItemValue("login"), QStringLiteral("false"));
}

namespace {
struct TrashAccount
{
    QTemporaryDir directory;
    QSettings settings{directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat};
    CloudServer server;

    bool listen()
    {
        if (!directory.isValid())
            return false;
        settings.setValue(QStringLiteral("cloud/deviceId"), QStringLiteral("test-device"));
        return server.listen(QHostAddress::LocalHost);
    }

    void signIn(CloudBackup &cloud, int fileCount)
    {
        cloud.begin(QStringLiteral("test@example.org"), true);
        QTRY_COMPARE(cloud.files().size(), fileCount);
    }
};
}

void CloudReconciliationTest::movesCurrentTrackAndAppearanceToTrash()
{
    TrashAccount account;
    auto &trashServer = account.server;
    trashServer.results = {
        {"200 OK", R"({"id":33,"accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10},
          {"type":"GPX","name":"Trip.gpx","filesize":11,"updatetimems":20},
          {"type":"GPX","name":"Trip.gpx.info","filesize":2,"updatetimems":21}]})"},
        {"400 Bad Request", R"({"error":{"errorCode":108}})"},
        {"400 Bad Request", R"({"error":{"errorCode":109}})"},
        {"400 Bad Request", R"({"error":{"errorCode":110}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":11,"updatetimems":20},
          {"type":"GPX","name":"Trip.gpx","filesize":-1,"updatetimems":30}]})"}
    };
    QVERIFY(account.listen());
    CloudBackup trash(account.settings, account.server.endpoint());
    account.signIn(trash, 3);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!trash.canMoveToTrash(trash.files().at(0).toMap()));
    QVERIFY(trash.canMoveToTrash(trash.files().at(1).toMap()));
    QVERIFY(!trash.canMoveToTrash(trash.files().at(2).toMap()));
    trash.moveToTrash(trash.files().at(0).toMap());
    QCOMPARE(trashServer.requests.size(), 2);
    const auto current = trash.files().at(1).toMap();
    trash.moveToTrash(current);
    QTRY_VERIFY(!trash.busy());
    QVERIFY(trash.error().contains(QStringLiteral("storage limit")));
    trash.moveToTrash(current);
    QTRY_VERIFY(!trash.busy());
    QVERIFY(trash.error().contains(QStringLiteral("another account")));
    const auto filesBeforeExpiry = trash.files();
    trash.moveToTrash(current);
    QTRY_VERIFY(!trash.busy());
    QVERIFY(trash.error().contains(QStringLiteral("subscription has expired")));
    QCOMPARE(trash.files(), filesBeforeExpiry);
    trash.moveToTrash(current);
    QTRY_COMPARE(trash.files().size(), 2);
    QVERIFY(!trash.canMoveToTrash(current));
    QCOMPARE(trashServer.requests.at(5).path, QStringLiteral("/userdata/delete-file"));
    QCOMPARE(trashServer.requests.at(5).fields.queryItemValue("name"), QStringLiteral("Trip.gpx"));
    QVERIFY(!trashServer.requests.at(5).fields.hasQueryItem("updatetime"));
    QCOMPARE(trashServer.requests.at(6).path, QStringLiteral("/userdata/delete-file"));
    QCOMPARE(trashServer.requests.at(6).fields.queryItemValue("name"), QStringLiteral("Trip.gpx.info"));
}

void CloudReconciliationTest::refreshesAfterPartialTrashFailure()
{
    TrashAccount account;
    auto &partialServer = account.server;
    partialServer.results = {
        {"200 OK", R"({"id":33,"accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10},
          {"type":"GPX","name":"Trip.gpx.info","filesize":2,"updatetimems":11}]})"},
        {"200 OK", R"({"status":"ok"})"},
        {"500 Unavailable", "{}"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":-1,"updatetimems":20},
          {"type":"GPX","name":"Trip.gpx.info","filesize":2,"updatetimems":11}]})"}
    };
    QVERIFY(account.listen());
    CloudBackup partial(account.settings, account.server.endpoint());
    account.signIn(partial, 2);
    if (QTest::currentTestFailed())
        return;
    partial.moveToTrash(partial.files().first().toMap());
    QTRY_VERIFY(!partial.busy());
    QVERIFY(partial.error().contains(QStringLiteral("appearance settings were not")));
    QCOMPARE(partialServer.requests.size(), 5);
    QVERIFY(partial.files().first().toMap().value(QStringLiteral("deleted")).toBool());
}

void CloudReconciliationTest::restoresVersionFromTrash()
{
    TrashAccount account;
    auto &restoreServer = account.server;
    restoreServer.results = {
        {"200 OK", R"({"id":33,"accesstoken":"test-token"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10},
          {"type":"GPX","name":"Trip.gpx","filesize":-1,"updatetimems":20},
          {"type":"GPX","name":"Missing.gpx","filesize":-1,"updatetimems":30}]})"},
        {"400 Bad Request", R"({"error":{"errorCode":106,"message":"File not available"}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"Trip.gpx","filesize":10,"updatetimems":10}]})"}
    };
    QVERIFY(account.listen());
    CloudBackup restored(account.settings, account.server.endpoint());
    account.signIn(restored, 3);
    if (QTest::currentTestFailed())
        return;
    const auto marker = restored.files().at(1).toMap();
    QVERIFY(restored.canRestoreFromTrash(marker));
    QVERIFY(!restored.canRestoreFromTrash(restored.files().at(2).toMap()));
    restored.deleteVersion(marker);
    QCOMPARE(restoreServer.requests.size(), 2);
    restored.restoreFromTrash(marker);
    QTRY_VERIFY(!restored.busy());
    QVERIFY(!restored.error().isEmpty());
    QCOMPARE(restored.files().size(), 3);
    restored.restoreFromTrash(marker);
    QTRY_COMPARE(restored.files().size(), 1);
    QCOMPARE(restoreServer.requests.at(3).path, QStringLiteral("/userdata/delete-file-version"));
    QCOMPARE(restoreServer.requests.at(3).fields.queryItemValue("updatetime"), QStringLiteral("20"));
    QVERIFY(!restored.canRestoreFromTrash(marker));
}
void MapViewTest::reconcilesUncertainCloudDeletion()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites.gpx","filesize":10,"updatetimems":10}]})";
    const QByteArray deleted = R"({"allFiles":[
        {"type":"FAVOURITES","name":"favorites.gpx","filesize":10,"updatetimems":10},
        {"type":"FAVOURITES","name":"favorites.gpx","filesize":-1,"updatetimems":20}]})";
    const QByteArray accepted = R"({"status":"ok"})";
    const QByteArray rejected = R"({"error":{"errorCode":106,"message":"File not available"}})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"500 Unavailable", "{}"}, {"500 Unavailable", "{}"}, {"200 OK", deleted},
        {"200 OK", accepted}, {"200 OK", R"({"allFiles":[]})", true},
        {"200 OK", inventory}, {"400 Bad Request", rejected, true},
        {"200 OK", inventory}, {"200 OK", accepted, true},
        {"200 OK", inventory}, {"200 OK", accepted}, {"200 OK", R"({"allFiles":[]})", true},
        {"200 OK", inventory}, {"200 OK", accepted}, {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", inventory}, {"200 OK", R"({"status":"ok","error":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_COMPARE(cloud.files().size(), 1);
    const auto original = cloud.files().first().toMap();
    cloud.moveToTrash(original);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("may have succeeded"), qPrintable(cloud.error()));
    QVERIFY(cloud.files().isEmpty());
    QCOMPARE(cloud.lastBackupTime(), 0LL);
    cloud.moveToTrash(original);
    cloud.deleteVersion(original);
    QCOMPARE(server.requests.size(), 3);

    cloud.refresh();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.error().isEmpty());
    QVERIFY(cloud.files().isEmpty());
    cloud.refresh();
    QTRY_COMPARE(cloud.files().size(), 2);
    const auto marker = cloud.files().last().toMap();
    QVERIFY(cloud.canRestoreFromTrash(marker));
    cloud.restoreFromTrash(marker);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("refresh", Qt::CaseInsensitive), qPrintable(cloud.error()));
    QVERIFY(cloud.result().isEmpty());
    QVERIFY(cloud.files().isEmpty());
    cloud.restoreFromTrash(marker);
    QCOMPARE(server.requests.size(), 7);

    for (const int count : {9, 11}) {
        cloud.refresh();
        QTRY_COMPARE(cloud.files().size(), 1);
        cloud.deleteVersion(original);
        QTRY_VERIFY(!cloud.busy());
        QCOMPARE(server.requests.size(), count);
        QVERIFY2(cloud.error().contains("may have succeeded"), qPrintable(cloud.error()));
        QVERIFY(cloud.result().isEmpty());
        QVERIFY(cloud.files().isEmpty());
    }

    cloud.refresh();
    QTRY_COMPARE(cloud.files().size(), 1);
    cloud.deleteVersion(original);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 14);
    QVERIFY2(cloud.error().contains("refresh", Qt::CaseInsensitive), qPrintable(cloud.error()));
    QVERIFY(cloud.result().isEmpty());
    QVERIFY(cloud.files().isEmpty());
    QCOMPARE(cloud.lastBackupTime(), 0LL);
    cloud.deleteVersion(original);
    QCOMPARE(server.requests.size(), 14);

    cloud.refresh();
    QTRY_COMPARE(cloud.files().size(), 1);
    cloud.deleteVersion(original);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 17);
    QVERIFY(cloud.error().isEmpty());
    QVERIFY(!cloud.result().isEmpty());
    QVERIFY(cloud.files().isEmpty());
    cloud.refresh();
    QTRY_COMPARE(cloud.files().size(), 1);
    cloud.deleteVersion(original);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().contains("may have succeeded"), qPrintable(cloud.error()));
    QVERIFY(cloud.result().isEmpty());
    QVERIFY(cloud.files().isEmpty());
}
void MapViewTest::showsCloudStorageTotalsWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"33","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"a.gpx","filesize":10,"zipSize":100,"updatetimems":30},
          {"type":"GPX","name":"a.gpx","filesize":10,"zipSize":40,"updatetimems":20},
          {"type":"GPX","name":"gone.gpx","filesize":-1,"zipSize":900,"updatetimems":40},
          {"type":"GPX","name":"gone.gpx","filesize":10,"zipSize":20,"updatetimems":10},
          {"type":"GPX","name":"b.gpx","filesize":10,"zipSize":50,"updatetimems":50}]})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"a.gpx","filesize":10,"zipSize":100,"updatetimems":30},
          {"type":"GPX","name":"a.gpx","filesize":10,"updatetimems":20},
          {"type":"GPX","name":"b.gpx","filesize":10,"updatetimems":50},
          {"type":"GPX","name":"gone.gpx","filesize":-1,"zipSize":900,"updatetimems":40}]})"},
        {"200 OK", R"({"allFiles":[
          {"type":"GPX","name":"a.gpx","filesize":10,"zipSize":"9007199254740991","updatetimems":30},
          {"type":"GPX","name":"b.gpx","filesize":10,"zipSize":1,"updatetimems":50}]})"}
    };
    CloudBackup backup(settings, server.endpoint());
    backup.begin(QStringLiteral("dev@example.org"), true);
    QTRY_VERIFY(backup.state() == CloudBackup::SignedIn && !backup.busy());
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
    QTRY_VERIFY(item("cloudCurrentStorage") && item("cloudHistoryStorage"));
    auto *current = item("cloudCurrentStorage");
    auto *history = item("cloudHistoryStorage");
    QTRY_COMPARE(current->property("summary").toMap().value("bytes").toDouble(), 150.0);
    QCOMPARE(history->property("summary").toMap().value("bytes").toDouble(), 60.0);
    QVERIFY(!current->property("summary").toMap().value("incomplete").toBool());
    QVERIFY(!history->property("summary").toMap().value("incomplete").toBool());
    auto *scroll = item("cloudBackupPage")->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll);
    auto *touch = QTest::createTouchDevice();
    const QPoint bottom = scroll->mapToScene({8, scroll->height() * 3 / 4}).toPoint();
    const QPoint top = scroll->mapToScene({8, scroll->height() / 4}).toPoint();
    saveScreenshot(window, QStringLiteral("phone-cloud-totals-initial.png"));
    for (int gesture = 0; gesture < 12 && !scroll->property("atYEnd").toBool(); ++gesture) {
        QTest::touchEvent(window, touch).press(0, bottom, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, (bottom + top) / 2, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, top, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).release(0, top, window);
        QTRY_VERIFY(!scroll->property("moving").toBool());
        saveScreenshot(window, QStringLiteral("phone-cloud-totals-scroll-%1.png").arg(gesture));
    }
    QVERIFY(scroll->property("atYEnd").toBool());
    revealControl(current);
    saveScreenshot(window, QStringLiteral("phone-cloud-totals-complete.png"));
    backup.refresh();
    QTRY_VERIFY(!backup.busy());
    QTRY_VERIFY(current->property("summary").toMap().value("incomplete").toBool());
    QCOMPARE(current->property("summary").toMap().value("bytes").toDouble(), 100.0);
    QVERIFY(history->property("summary").toMap().value("incomplete").toBool());
    QVERIFY(current->property("text").toString().contains(QStringLiteral("some sizes unavailable")));
    saveScreenshot(window, QStringLiteral("phone-cloud-totals-incomplete.png"));
    backup.refresh();
    QTRY_VERIFY(!backup.busy());
    QTRY_VERIFY(current->property("summary").toMap().value("incomplete").toBool());
    QVERIFY(!history->isVisible());
    QCOMPARE(server.requests.size(), 4);
}
namespace {
template<typename Item, typename Tap>
void verifyCloudAccount(QQuickWindow *window, CloudBackup &backup, CloudServer &server,
                        const Item &item, const Tap &tap)
{
    QTRY_VERIFY(item("cloudEmail") && item("cloudEmail")->isVisible());
    backup.begin(QStringLiteral("dev@@example.org"), true);
    auto *error = item("cloudBackupError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessible = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessible);
    QCOMPARE(accessible->role(), QAccessible::AlertMessage);
    QCOMPARE(accessible->text(QAccessible::Name), backup.error());
    QVERIFY(!backup.error().isEmpty());
    QVERIFY(server.requests.isEmpty());
    QVERIFY(item("cloudEmail")->setProperty("text", QStringLiteral("dev@example.org")));
    QVERIFY(tap("cloudSignIn"));
    QTRY_VERIFY(item("cloudCode") && item("cloudCode")->isVisible());
    QTRY_VERIFY(backup.error().isEmpty());
    QTRY_VERIFY(!error->isVisible());
    QVERIFY(item("cloudVerify") && !item("cloudVerify")->isEnabled());
    QVERIFY(item("cloudCode")->setProperty("text", QStringLiteral("  ")));
    QVERIFY(!item("cloudVerify")->isEnabled());
    QVERIFY(item("cloudResendCode") && !item("cloudResendCode")->isVisible());
    const auto requestCount = server.requests.size();
    QVERIFY(tap("cloudCodeMissing"));
    QTRY_VERIFY(item("cloudCodeHelp") && item("cloudCodeHelp")->isVisible());
    QVERIFY(item("cloudResendCode")->isVisible());
    QCOMPARE(server.requests.size(), requestCount);
    QVERIFY(item("cloudCode")->setProperty("text", QStringLiteral("123456")));
    QTRY_VERIFY(item("cloudVerify")->isEnabled());
    QVERIFY(tap("cloudVerify"));
    QTRY_VERIFY(!backup.busy() && !backup.error().isEmpty());
    QCOMPARE(backup.state(), CloudBackup::CodeRequired);
    QVERIFY(item("cloudVerify")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-cloud-verification.png"));
    QVERIFY(tap("cloudVerify"));
}

void dragInventory(QQuickWindow *window, QPointingDevice *touch, QQuickItem *view,
                   const QPoint &from, const QPoint &to)
{
    QTest::touchEvent(window, touch).press(0, from, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).move(0, (from + to) / 2, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).move(0, to, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).release(0, to, window);
    QTRY_VERIFY(!view->property("moving").toBool());
}
}

void MapViewTest::opensCloudInventoryWithTouch()
{
    const qint64 now = 1785339599990LL;
    constexpr qint64 day = 24 * 3600 * 1000;
    QVERIFY(CloudBackup::trashDeletionAge(0, now).isEmpty());
    QCOMPARE(CloudBackup::trashDeletionAge(now + 1000, now), QStringLiteral("<1 min ago"));
    QCOMPARE(CloudBackup::trashDeletionAge(now - 61000, now), QStringLiteral("1 min ago"));
    QCOMPARE(CloudBackup::trashDeletionAge(now - 3661000, now), QStringLiteral("1 hr 1 min ago"));
    QCOMPARE(CloudBackup::trashDeletionAge(now - day, now), QStringLiteral("24 hr ago"));
    QVERIFY(CloudBackup::trashDeletionAge(now - day - 1000, now).startsWith(QStringLiteral("Yesterday, ")));
    QVERIFY(CloudBackup::trashDeletionAge(now - 2 * day, now).startsWith(QStringLiteral("Yesterday, ")));
    const auto oldDeletion = now - 2 * day - 1000;
    QCOMPARE(CloudBackup::trashDeletionAge(oldDeletion, now),
             QLocale().toString(QDateTime::fromMSecsSinceEpoch(oldDeletion), QStringLiteral("MMM d, HH:mm")));

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    auto activeInventory = cloudInventory;
    activeInventory.replace("1785339600010", "1785339599999");
    activeInventory.replace("]}", R"(,
        {"type":"GPX","name":"Older.gpx","filesize":-1,"updatetimems":1770000000000},
        {"type":"GPX","name":"Newer.gpx","filesize":-1,"updatetimems":1785339599990},
        {"type":"FAVOURITES","name":"favorites.gpx","filesize":-1,"updatetimems":1785339599995}]})");
    const QByteArray appearance = R"({"type":"GPX","file":"/tracks/Trips/River.gpx","color":"#ff123456"})";
    server.results = {
        {"400 Bad Request", R"({"error":{"errorCode":104}})"},
        {"200 OK", R"({"status":"ok"})"},
        {"400 Bad Request", R"({"error":{"errorCode":105}})"},
        {"200 OK", R"({"id":"33","accesstoken":"test-token"})"},
        {"200 OK", activeInventory},
        {"200 OK", MapDownloadFixtures::archiveBytes("River.gpx", waypointGroupGpx, true)},
        {"200 OK", CloudGpx::encodeGzip(appearance)},
        {"200 OK", R"({"status":"ok","updatetime":1785339600004})"},
        {"200 OK", R"({"status":"ok","updatetime":1785339600004})"},
        {"200 OK", activeInventory},
        {"200 OK", R"({"status":"ok"})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    CloudBackup backup(settings, server.endpoint());
    backup.setLocalBackup(local);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"width", 390}, {"height", 720}, {"cloudBackup", QVariant::fromValue(&backup)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_CLOUD_PHONE_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("cloudBackupAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto waitForControl = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), name);
    };
    const auto tap = [&](const char *name) {
        waitForControl(name);
        if (QTest::currentTestFailed())
            return false;
        window->grabWindow();
        auto *control = item(name);
        return control && control->isVisible() && control->isEnabled()
            && deliverTap(window, touch, sceneCenter(control), TapInputMode::CompositorWhenConfigured);
    };
    verifyCloudAccount(window, backup, server, item, tap);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item("cloudFileName") && item("cloudFileName")->isVisible());
    QTRY_VERIFY(item("cloudFileSourceModified") && item("cloudFileSourceModified")->isVisible());
    const auto sourceModified = QDateTime::fromMSecsSinceEpoch(1785339500000LL);
    QCOMPARE(item("cloudFileSourceModified")->property("text").toString(),
             QStringLiteral("Source modified: %1").arg(QLocale().toString(sourceModified, QLocale::ShortFormat)));
    QTRY_VERIFY(item("cloudCompressedSize") && item("cloudCompressedSize")->isVisible());
    QVERIFY(item("cloudCompressedSize")->property("text").toString().startsWith(QStringLiteral("Compressed size:")));
    auto *versionTime = item("cloudLastBackupTime");
    QVERIFY(versionTime && versionTime->isVisible());
    QVERIFY(versionTime->property("text").toString().startsWith(QStringLiteral("Latest listed cloud file version:")));
    QCOMPARE(item("cloudFileName")->property("text").toString(), QStringLiteral("Trips/River.gpx"));
    auto *versionFilter = item("cloudVersionFilter");
    auto *retention = item("cloudTrashRetention");
    QVERIFY(versionFilter && retention && !retention->isVisible());
    auto *inventory = item("cloudBackupInventory");
    QVERIFY(inventory);
    auto *trashClock = inventory->findChild<QObject *>(QStringLiteral("cloudTrashClock"));
    QVERIFY(trashClock && !trashClock->property("running").toBool());
    const auto selectTrash = [&] {
        revealControl(versionFilter);
        QVERIFY(tap("cloudVersionFilter"));
        auto *popup = versionFilter->property("popup").value<QObject *>();
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_End);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(versionFilter->property("currentIndex").toInt(), 3);
    };
    selectTrash();
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(retention->isVisible());
    QVERIFY(retention->property("text").toString().contains(QStringLiteral("30 days")));
    QTRY_COMPARE(item("cloudFileName")->property("text").toString(), QStringLiteral("favorites.gpx"));
    QTRY_VERIFY(trashClock->property("running").toBool());
    constexpr qint64 favoritesDeletedAt = 1785339599995LL;
    auto *trashSummary = item("cloudFileSummary");
    QVERIFY(trashSummary);
    QVERIFY(inventory->setProperty("trashNow", double(favoritesDeletedAt)));
    QCOMPARE(trashSummary->property("text").toString(), QStringLiteral("FAVOURITES · Deleted: <1 min ago"));
    QVERIFY(inventory->setProperty("trashNow", double(favoritesDeletedAt + 60000)));
    QCOMPARE(trashSummary->property("text").toString(), QStringLiteral("FAVOURITES · Deleted: 1 min ago"));
    QVERIFY(inventory->setProperty("trashNow", -1.0));
    QCOMPARE(inventory->property("trashNow").toLongLong(), -1);
    QSignalSpy ticks(trashClock, SIGNAL(triggered()));
    QVERIFY(ticks.isValid());
    QVERIFY(trashClock->setProperty("interval", 25));
    QTRY_VERIFY(!ticks.isEmpty());
    QVERIFY(inventory->property("trashNow").toLongLong() > 0);
    QVERIFY(trashClock->setProperty("interval", 60000));
    QVERIFY(item("cloudFileSourceModified") && !item("cloudFileSourceModified")->isVisible());
    const auto monthText = [](qint64 timestamp) {
        return QLocale().toString(QDateTime::fromMSecsSinceEpoch(timestamp).date(), QStringLiteral("MMMM yyyy"));
    };
    const auto visibleMonths = [window] {
        QStringList months;
        QList<QQuickItem *> pending{window->contentItem()};
        while (!pending.isEmpty()) {
            auto *candidate = pending.takeFirst();
            if (candidate->objectName() == QStringLiteral("cloudTrashMonth") && candidate->isVisible())
                months.append(candidate->property("text").toString());
            pending.append(candidate->childItems());
        }
        return months;
    };
    const QStringList expectedMonths{monthText(1785339599995LL), monthText(1770000000000LL)};
    QTRY_COMPARE(visibleMonths(), expectedMonths);
    auto *categoryFilter = item("cloudCategoryFilter");
    QVERIFY(categoryFilter && categoryFilter->setProperty("currentIndex", 2));
    auto *emptyInventory = item("cloudInventoryEmpty");
    QVERIFY(emptyInventory && !emptyInventory->isVisible());
    QTRY_COMPARE(item("cloudFileName")->property("text").toString(), QStringLiteral("Newer.gpx"));
    QTRY_COMPARE(item("cloudFileSummary")->property("text").toString(),
                 QStringLiteral("GPX · %1").arg(backup.trashDeletionDescription(
                     1785339599990LL, inventory->property("trashNow").toLongLong())));
    QTRY_COMPARE(visibleMonths(), expectedMonths);
    saveScreenshot(window, QStringLiteral("phone-cloud-trash-deletion-age.png"));
    auto *scroll = item("cloudBackupPage")->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll);
    if (!qEnvironmentVariableIsSet("OSMLIN_COMPOSITOR_TOUCH")) {
        const QPoint bottom(8, window->height() * 3 / 4);
        const QPoint top(8, window->height() / 4);
        for (int gesture = 0; gesture < 8 && !scroll->property("atYEnd").toBool(); ++gesture) {
            dragInventory(window, touch, scroll, bottom, top);
            if (QTest::currentTestFailed())
                return;
        }
        QVERIFY(scroll->property("atYEnd").toBool());
        saveScreenshot(window, QStringLiteral("phone-cloud-trash-months.png"));
        QVERIFY(scroll->setProperty("contentY", scroll->property("originY")));
    }
    QVERIFY(categoryFilter->setProperty("currentIndex", 0));
    QVERIFY(versionFilter->setProperty("currentIndex", 0));
    QTRY_VERIFY(!retention->isVisible());
    QVERIFY(!trashClock->property("running").toBool());
    QTRY_COMPARE(item("cloudFileName")->property("text").toString(), QStringLiteral("Trips/River.gpx"));
    QVERIFY(visibleMonths().isEmpty());
    // Both filters apply: the favorites entry is in Trash, so it is absent
    // from Current files even though the unfiltered inventory is populated.
    QVERIFY(categoryFilter->setProperty("currentIndex", 1));
    QVERIFY(versionFilter->setProperty("currentIndex", 1));
    QTRY_VERIFY(emptyInventory->isVisible());
    QCOMPARE(emptyInventory->property("text").toString(), QStringLiteral("No files match this view"));
    QVERIFY(categoryFilter->setProperty("currentIndex", 0));
    QVERIFY(versionFilter->setProperty("currentIndex", 0));
    QTRY_VERIFY(!emptyInventory->isVisible());
    QVERIFY(tap("cloudAutoSync"));
    QTRY_VERIFY(backup.autoSync());
    QVERIFY(tap("cloudCategoryGPX"));
    QTRY_VERIFY(backup.syncCategoryEnabled("GPX"));
    QVERIFY(tap("cloudCategoryGPX"));
    QTRY_VERIFY(!backup.syncCategoryEnabled("GPX"));
    QVERIFY(tap("cloudAutoSync"));
    QTRY_VERIFY(!backup.autoSync());
    QTRY_VERIFY(item("cloudLastManualRestoreTime") && !item("cloudLastManualRestoreTime")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-cloud-inventory.png"));
    if (!qEnvironmentVariableIsSet("OSMLIN_COMPOSITOR_TOUCH")) {
        QQuickItem *inventoryView = item("cloudFileName")->parentItem();
        while (inventoryView && !inventoryView->property("atYEnd").isValid())
            inventoryView = inventoryView->parentItem();
        QVERIFY(inventoryView);
        const QPoint start(8, window->height() * 3 / 4);
        const QPoint end(8, window->height() / 4);
        for (int gesture = 0; gesture < 8 && !inventoryView->property("atYEnd").toBool(); ++gesture) {
            dragInventory(window, touch, inventoryView, start, end);
            if (QTest::currentTestFailed())
                return;
        }
        QVERIFY(inventoryView->property("atYEnd").toBool());
        saveScreenshot(window, QStringLiteral("phone-cloud-inventory-scrolled.png"));
        for (int gesture = 0; gesture < 8 && !inventoryView->property("atYBeginning").toBool(); ++gesture) {
            dragInventory(window, touch, inventoryView, end, start);
            if (QTest::currentTestFailed())
                return;
        }
        QVERIFY(inventoryView->property("atYBeginning").toBool());
    }
    QVERIFY(tap("restoreCloudGpx"));
    QTRY_VERIFY(!backup.result().isEmpty());
    QTRY_VERIFY(item("cloudLastManualRestoreTime") && item("cloudLastManualRestoreTime")->isVisible());
    QVERIFY(item("cloudLastManualRestoreTime")->property("text").toString().startsWith(QStringLiteral("Last completed manual item restore:")));
    QCOMPARE(tracks.fileName(0), QStringLiteral("Trips/River.gpx"));
    QCOMPARE(tracks.appearance(0).value("color").toString(), QStringLiteral("#ff123456"));
    QTest::qWait(250); // Allow Kirigami's inline message to finish opening.
    saveScreenshot(window, QStringLiteral("phone-cloud-restore.png"));
    QVERIFY(tap("uploadCloudGpx"));
    QVERIFY(tap("confirmCloudUpload"));
    QTRY_COMPARE(server.requests.size(), 10);
    QTRY_VERIFY(!backup.busy());
    QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
    QTRY_VERIFY(item("cloudLastManualUploadTime") && item("cloudLastManualUploadTime")->isVisible());
    QVERIFY(item("cloudLastManualUploadTime")->property("text").toString().startsWith(QStringLiteral("Last completed manual item backup:")));
    QCOMPARE(uploadedData(server.requests.at(7), "Trips/River.gpx"), waypointGroupGpx);
    QCOMPARE(QJsonDocument::fromJson(uploadedData(server.requests.at(8), "Trips/River.gpx.info"))
                 .object().value("color").toString(), QStringLiteral("#ff123456"));
    QTest::qWait(250);
    saveScreenshot(window, QStringLiteral("phone-cloud-upload.png"));
    auto *deleteDialog = window->findChild<QObject *>(QStringLiteral("confirmCloudVersionDeleteDialog"));
    QVERIFY(deleteDialog);
    auto *page = item("cloudBackupPage");
    QVERIFY(page);
    QVERIFY(scroll);
    const auto swipeStart = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.8}).toPoint();
    const auto swipeEnd = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.2}).toPoint();
    for (int swipe = 0; swipe < 8 && !scroll->property("atYEnd").toBool(); ++swipe) {
        auto sequence = QTest::touchEvent(window, touch);
        sequence.press(0, swipeStart, window).commit();
        for (int step = 1; step <= 12; ++step) {
            QTest::qWait(20);
            sequence.move(0, swipeStart + (swipeEnd - swipeStart) * step / 12, window).commit();
        }
        sequence.release(0, swipeEnd, window).commit();
        QTRY_VERIFY(!scroll->property("moving").toBool());
    }
    QVERIFY(scroll->property("atYEnd").toBool());
    saveScreenshot(window, QStringLiteral("phone-cloud-restore-scrolled.png"));
    QVERIFY(QMetaObject::invokeMethod(scroll, "cancelFlick"));
    QTRY_VERIFY(item("deleteCloudVersion") && item("deleteCloudVersion")->isEnabled());
    const auto offset = scroll->property("contentY").toReal()
        + scroll->mapFromScene(sceneCenter(item("deleteCloudVersion"))).y() - scroll->height() / 2;
    const auto origin = scroll->property("originY").toReal();
    const auto overflow = qMax(0.0, scroll->property("contentHeight").toReal() - scroll->height());
    QVERIFY(scroll->setProperty("contentY", qBound(origin, offset, origin + overflow)));
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(item("deleteCloudVersion")))));
    QVERIFY(tap("deleteCloudVersion"));
    QTRY_VERIFY(deleteDialog->property("opened").toBool());
    QVERIFY(tap("cancelCloudVersionDelete"));
    QTRY_VERIFY(!deleteDialog->property("visible").toBool());
    QCOMPARE(server.requests.size(), 10);
    QVERIFY(tap("deleteCloudVersion"));
    QTRY_VERIFY(deleteDialog->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-cloud-delete-version.png"));
    QVERIFY(tap("confirmCloudVersionDelete"));
    QTRY_COMPARE(server.requests.size(), 12);
    QTRY_VERIFY(!backup.busy());
    QVERIFY2(backup.error().isEmpty(), qPrintable(backup.error()));
    QCOMPARE(server.requests.at(10).path, QStringLiteral("/userdata/delete-file-version"));
    QCOMPARE(server.requests.at(10).fields.queryItemValue("updatetime"), QStringLiteral("1785339600000"));
    QVERIFY(backup.files().isEmpty());
    QTRY_VERIFY(emptyInventory->isVisible());
    QCOMPARE(emptyInventory->property("text").toString(), QStringLiteral("No cloud files"));
    selectTrash();
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(retention->isVisible());
    QTRY_COMPARE(emptyInventory->property("text").toString(), QStringLiteral("Trash is empty"));
    saveScreenshot(window, QStringLiteral("phone-cloud-trash-empty.png"));
    QVERIFY(versionFilter->setProperty("currentIndex", 0));
    QTRY_VERIFY(!retention->isVisible());
    revealControl(item("cloudSignOut"));
    QVERIFY(tap("cloudSignOut"));
    auto *signOutDialog = window->findChild<QObject *>(QStringLiteral("confirmCloudSignOutDialog"));
    QTRY_VERIFY(signOutDialog && signOutDialog->property("opened").toBool());
    QVERIFY(tap("confirmCloudSignOut"));
    QTRY_VERIFY(item("cloudEmail")->isVisible());
    QCOMPARE(backup.state(), CloudBackup::SignedOut);
}
