#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/backup/CloudServer.h"
#include "backup/CloudBackup.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <limits>

using CloudBackupTestSupport::CloudServer;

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
