#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/backup/cloud/CloudReconciliationTest.h"
#include "mapview/backup/CloudServer.h"
#include "backup/CloudBackup.h"

#include <QSettings>
#include <QUrlQuery>
#include <QTemporaryDir>
#include <QtTest>

using CloudBackupTestSupport::CloudServer;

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
