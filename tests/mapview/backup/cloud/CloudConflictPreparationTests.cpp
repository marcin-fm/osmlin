#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/backup/CloudBackupTestSupport.h"
#include "mapview/backup/CloudServer.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/CloudBackup.h"
#include "backup/PlaceBackup.h"

#include <QRegularExpression>
#include <QSettings>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QtTest>

using CloudBackupTestSupport::CloudServer;
using CloudBackupTestSupport::prepareCloudFavoriteAutoSync;

void MapViewTest::revokesCloudConflictConsentOnDisable_data()
{
    QTest::addColumn<bool>("category");
    QTest::newRow("category") << true;
    QTest::newRow("automatic sync") << false;
}

void MapViewTest::revokesCloudConflictConsentOnDisable()
{
    QFETCH(bool, category);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings prefs(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})";
    CloudBackup cloud(prefs, server.endpoint());
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", inventory},
        {"200 OK", inventory},
        {"200 OK", inventory, false, [&] {
             if (category) {
                 cloud.setSyncCategoryEnabled("FAVOURITES", false);
                 cloud.setSyncCategoryEnabled("FAVOURITES", true);
             } else {
                 cloud.setAutoSync(false);
                 cloud.setAutoSync(true);
             }
         }},
        {"200 OK", inventory},
        {"200 OK", R"({"status":"ok","updatetime":1237})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1237}]})"}
    };
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.conflict().isEmpty());
    cloud.resolveConflictWithLocal();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QVERIFY(!cloud.conflict().isEmpty());
    QVERIFY(cloud.error().contains("conflict"));
    cloud.resolveConflictWithLocal();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 7);
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.conflict().isEmpty());
}

void MapViewTest::retainsCloudConflictAfterUploadBegins()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings prefs(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})";
    CloudBackup cloud(prefs, server.endpoint());
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", R"({"status":"ok","updatetime":1237})", false, [&] {
             cloud.setAutoSync(false);
             cloud.setAutoSync(true);
         }},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1237}]})"}
    };
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.conflict().isEmpty());
    cloud.resolveConflictWithLocal();
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 6);
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.conflict().isEmpty());
}

void MapViewTest::automaticCloudUploadStopsAfterPreparationSignsOut()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("sync.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add(QStringLiteral("Camp"), QStringLiteral("Trips"), {24.11, 56.94}));

    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled(QStringLiteral("FAVOURITES"), true);
    cloud.setAutoSync(true);

    bool signedOut = false;
    connect(&local, &PlaceBackup::resultChanged, &cloud, [&] {
        if (!signedOut) {
            signedOut = true;
            cloud.signOut();
        }
    });
    cloud.syncNow();
    QTRY_VERIFY(signedOut);
    QTRY_VERIFY(!cloud.busy());

    QCOMPARE(cloud.state(), CloudBackup::SignedOut);
    QCOMPARE(server.requests.size(), 3); // Probe, sign-in inventory, and sync inventory only.
    QVERIFY(settings.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$"))).isEmpty());
}

void MapViewTest::automaticCloudUploadStopsAfterBackupReplacement()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("sync.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    PlaceBackup local(favorites, tracks);
    Favorites replacementFavorites(directory.filePath(QStringLiteral("replacement-favorites.gpx")));
    Tracks replacementTracks(directory.filePath(QStringLiteral("replacement-tracks")));
    PlaceBackup replacement(replacementFavorites, replacementTracks);
    QVERIFY(favorites.add(QStringLiteral("Camp"), QStringLiteral("Trips"), {24.11, 56.94}));
    QVERIFY(replacementFavorites.add(QStringLiteral("Home"), QStringLiteral("New"), {24.12, 56.95}));

    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"status":"ok","updatetime":1237})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-New.gpx","filesize":100,"updatetimems":1237}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    cloud.begin(QStringLiteral("test@example.org"), true);
    QTRY_VERIFY(cloud.state() == CloudBackup::SignedIn && !cloud.busy());
    cloud.setSyncCategoryEnabled(QStringLiteral("FAVOURITES"), true);
    cloud.setAutoSync(true);

    bool replaced = false;
    connect(&local, &PlaceBackup::resultChanged, &cloud, [&] {
        if (!replaced) {
            replaced = true;
            cloud.setLocalBackup(replacement);
        }
    });
    cloud.syncNow();
    QTRY_VERIFY(replaced);
    QTRY_VERIFY(!cloud.busy());

    QCOMPARE(server.requests.size(), 3); // Probe, sign-in inventory, and sync inventory only.
    QVERIFY(settings.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$"))).isEmpty());
    QVERIFY(cloud.m_schedule.m_syncTimer.isActive());
    // Advance the scheduled timer without waiting for the normal debounce.
    cloud.m_schedule.m_syncTimer.start(0);
    QTRY_COMPARE(server.requests.size(), 6);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.at(4).fields.queryItemValue("name"), QStringLiteral("favorites-New.gpx"));
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
}

void MapViewTest::cloudPreparationUnrelatedCategoryDoesNotInterrupt()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"}, {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"status":"ok","updatetime":1237})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1237}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    bool disabled = false;
    connect(&local, &PlaceBackup::resultChanged, &cloud, [&] {
        if (!disabled) {
            disabled = true;
            cloud.setSyncCategoryEnabled("GPX", false);
        }
    });
    cloud.syncNow();
    QTRY_VERIFY(disabled);
    QTRY_COMPARE(server.requests.size(), 5);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
}

void MapViewTest::automaticCloudUploadStopsAfterPreparationRevokesConsent_data()
{
    QTest::addColumn<bool>("category");
    QTest::newRow("category") << true;
    QTest::newRow("automatic sync") << false;
}

void MapViewTest::automaticCloudUploadStopsAfterPreparationRevokesConsent()
{
    QFETCH(bool, category);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"allFiles":[]})"},
        {"200 OK", R"({"status":"ok","updatetime":1237})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1237}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    bool revoked = false;
    connect(&local, &PlaceBackup::resultChanged, &cloud, [&] {
        if (revoked)
            return;
        revoked = true;
        if (category) {
            cloud.setSyncCategoryEnabled("FAVOURITES", false);
            cloud.setSyncCategoryEnabled("FAVOURITES", true);
        } else {
            cloud.setAutoSync(false);
            cloud.setAutoSync(true);
        }
    });
    cloud.syncNow();
    QTRY_VERIFY(revoked);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 3);
    QVERIFY(settings.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$"))).isEmpty());
    cloud.syncNow();
    QTRY_COMPARE(server.requests.size(), 6);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
}

void MapViewTest::cloudConflictPreparationRevocationRequiresNewReview_data()
{
    QTest::addColumn<bool>("category");
    QTest::newRow("category") << true;
    QTest::newRow("automatic sync") << false;
}

void MapViewTest::cloudConflictPreparationRevocationRequiresNewReview()
{
    QFETCH(bool, category);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("sync.ini"), QSettings::IniFormat);
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup local(favorites, tracks);
    QVERIFY(favorites.add("Camp", "Trips", {24.11, 56.94}));
    CloudServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray inventory = R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1235}]})";
    server.results = {
        {"200 OK", R"({"id":"1","accesstoken":"token"})"},
        {"200 OK", inventory}, {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", inventory}, {"200 OK", inventory},
        {"200 OK", R"({"status":"ok","updatetime":1237})"},
        {"200 OK", R"({"allFiles":[{"type":"FAVOURITES","name":"favorites-Trips.gpx","filesize":100,"updatetimems":1237}]})"}
    };
    CloudBackup cloud(settings, server.endpoint());
    cloud.setLocalBackup(local);
    prepareCloudFavoriteAutoSync(cloud, "test@example.org");
    QVERIFY(!QTest::currentTestFailed());
    cloud.syncNow();
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.conflict().isEmpty());
    bool revoked = false;
    connect(&local, &PlaceBackup::resultChanged, &cloud, [&] {
        if (revoked)
            return;
        revoked = true;
        if (category) {
            cloud.setSyncCategoryEnabled("FAVOURITES", false);
            cloud.setSyncCategoryEnabled("FAVOURITES", true);
        } else {
            cloud.setAutoSync(false);
            cloud.setAutoSync(true);
        }
    });
    cloud.resolveConflictWithLocal();
    QTRY_VERIFY(revoked);
    QTRY_VERIFY(!cloud.busy());
    QCOMPARE(server.requests.size(), 4);
    QVERIFY(!cloud.conflict().isEmpty());
    QVERIFY(settings.allKeys().filter(QRegularExpression(QStringLiteral("/items/[^/]+/pending$"))).isEmpty());
    cloud.syncNow();
    QTRY_COMPARE(server.requests.size(), 5);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY(!cloud.conflict().isEmpty());
    cloud.resolveConflictWithLocal();
    QTRY_COMPARE(server.requests.size(), 8);
    QTRY_VERIFY(!cloud.busy());
    QVERIFY2(cloud.error().isEmpty(), qPrintable(cloud.error()));
    QVERIFY(cloud.conflict().isEmpty());
}
