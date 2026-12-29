#include <OsmAndCore/Utilities.h>

#include "MapDownloadsTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "MapDownloadsTestFixtures.h"

#include <QDir>
#include <QFile>
#include <QLocale>
#include <QPointer>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

static auto preserveRegionsFile()
{
    const auto previous = qgetenv("OSMLIN_REGIONS_FILE");
    const bool wasSet = qEnvironmentVariableIsSet("OSMLIN_REGIONS_FILE");
    return qScopeGuard([previous, wasSet] {
        if (wasSet)
            qputenv("OSMLIN_REGIONS_FILE", previous);
        else
            qunsetenv("OSMLIN_REGIONS_FILE");
    });
}

void MapDownloadsTest::selectsStandardCoverageAndFallback()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Germany_europe_2.obf.zip\"/>"
        "<wiki type=\"wikimap\" name=\"France_europe_2.wiki.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    const auto point = OsmAnd::Utilities::convertLatLonTo31({48.0, 2.0});
    const int x = point.x, y = point.y;
    downloads.setRegions({{QStringLiteral("france"), {}, QStringLiteral("France"),
                           QStringLiteral("France_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                             {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}});
    // The catalog can arrive after the location: retain the nearby selection.
    QVERIFY(downloads.selectNearbyStandardMaps(QPointF(2.0, 48.0)));
    QCOMPARE(downloads.rowCount(), 0);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.rowCount(), 1);
    const auto role = downloads.roleNames().key("fileName");
    downloads.selectStandardMapAt(QPointF(2.0, 48.0), QStringLiteral("Germany"));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), role).toString(), QStringLiteral("France_europe.obf"));
    QVERIFY(downloads.selectNearbyStandardMaps(QPointF(2.0, 48.0)));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.browseStandardMaps();
    // Reset even when the filter and catalog type were already at their defaults.
    QCOMPARE(downloads.rowCount(), 2);
    downloads.selectStandardMapAt(QPointF(0, 0), QStringLiteral("Germany"));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), role).toString(), QStringLiteral("Germany_europe.obf"));
    downloads.selectStandardMapAt(QPointF(0, 0), QStringLiteral("no match"));
    QCOMPARE(downloads.rowCount(), 0);
    QVERIFY(!downloads.selectNearbyStandardMaps(QPointF(0, 0)));
    QVERIFY(downloads.rowCount() > 0);
    downloads.setRegions({{QStringLiteral("unlisted"), {}, QStringLiteral("Unlisted"),
                           QStringLiteral("Unlisted_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                             {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}});
    QVERIFY(downloads.selectNearbyStandardMaps(QPointF(2.0, 48.0)));
    QCOMPARE(downloads.rowCount(), 0);
    downloads.setRegions({});
    QVERIFY(!downloads.selectNearbyStandardMaps(QPointF(2.0, 48.0)));
    QCOMPARE(downloads.rowCount(), 2);
    QVERIFY(!downloads.canGoBack());
    downloads.selectStandardMapAt(QPointF(0, 0), QStringLiteral("Germany"));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), role).toString(), QStringLiteral("Germany_europe.obf"));
}

void MapDownloadsTest::ranksWikipediaArticleCoverage()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, archiveBytes("index.xml",
        "<osmand_regions><wiki type=\"wikimap\" name=\"Parent_2.wiki.obf.zip\" contentSize=\"100\"/>"
        "<wiki type=\"wikimap\" name=\"Child_2.wiki.obf.zip\" contentSize=\"20\"/>"
        "<wiki type=\"wikimap\" name=\"Other_2.wiki.obf.zip\" contentSize=\"1\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    const auto point = OsmAnd::Utilities::convertLatLonTo31({48.0, 2.0});
    const int x = point.x, y = point.y;
    downloads.setRegions({
        {QStringLiteral("parent"), {}, QStringLiteral("Parent"), QStringLiteral("Parent"), {}},
        {QStringLiteral("child"), QStringLiteral("parent"), QStringLiteral("Child"), QStringLiteral("Child"),
         {{{x - 1000, y - 1000}, {x + 1000, y - 1000}, {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}
    });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    downloads.selectWikipediaAt(QPointF(2.0, 48.0), {});
    QCOMPARE(downloads.rowCount(), 2);
    const auto role = downloads.roleNames().key("fileName");
    QCOMPARE(downloads.data(downloads.index(0), role).toString(), QStringLiteral("Child.wiki.obf"));
    // Missing standard maps must not hide the best available Wikipedia archive.
    const auto travel = downloads.neededTravelMaps({QVariantMap{{QStringLiteral("location"), QPointF(2.0, 48.0)}}});
    QCOMPARE(travel.value(QStringLiteral("status")).toString(), QStringLiteral("partial"));
    QCOMPARE(travel.value(QStringLiteral("unresolved")).toInt(), 1);
    const auto items = travel.value(QStringLiteral("items")).toList();
    QCOMPARE(items.size(), 1);
    QCOMPARE(items.first().toMap().value(QStringLiteral("archiveName")).toString(), QStringLiteral("Child_2.wiki.obf.zip"));

    QVERIFY(writeFile(directory.filePath(QStringLiteral("Parent.wiki.obf")), "installed"));
    downloads.selectWikipediaAt(QPointF(2.0, 48.0), {});
    QCOMPARE(downloads.data(downloads.index(0), role).toString(), QStringLiteral("Parent.wiki.obf"));
}

void MapDownloadsTest::deduplicatesTravelCoverageAndPrefersInstalled()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto restore = preserveRegionsFile();
    const auto missingRegions = directory.filePath(QStringLiteral("missing-regions.ocbf"));
    QVERIFY(!QFile::exists(missingRegions));
    QVERIFY(qputenv("OSMLIN_REGIONS_FILE", missingRegions.toUtf8()));
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Parent_2.obf.zip\" contentSize=\"100\"/>"
        "<region type=\"map\" name=\"Child_2.obf.zip\" contentSize=\"20\"/>"
        "<wiki type=\"wikimap\" name=\"Parent_2.wiki.obf.zip\" contentSize=\"100\"/>"
        "<wiki type=\"wikimap\" name=\"Child_2.wiki.obf.zip\" contentSize=\"20\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    QCOMPARE(downloads.regionBoundariesPath(), missingRegions);
    QVERIFY(!downloads.regionBoundariesAvailable());
    const QVariantMap article{{QStringLiteral("location"), QPointF(2.0, 48.0)}};
    QCOMPARE(downloads.neededTravelMaps({article}).value(QStringLiteral("status")).toString(), QStringLiteral("regions"));
    const auto point = OsmAnd::Utilities::convertLatLonTo31({48.0, 2.0});
    const int x = point.x, y = point.y;
    downloads.setRegions({
        {QStringLiteral("parent"), {}, QStringLiteral("Parent"), QStringLiteral("Parent")},
        {QStringLiteral("child"), QStringLiteral("parent"), QStringLiteral("Child"), QStringLiteral("Child"),
         {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
           {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}
    });
    QCOMPARE(downloads.neededTravelMaps({article}).value(QStringLiteral("status")).toString(), QStringLiteral("catalog"));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    auto result = downloads.neededTravelMaps({article, article, QVariantMap{}});
    QCOMPARE(result.value(QStringLiteral("status")).toString(), QStringLiteral("partial"));
    QCOMPARE(result.value(QStringLiteral("unresolved")).toInt(), 1);
    auto items = result.value(QStringLiteral("items")).toList();
    QCOMPARE(items.size(), 2);
    QCOMPARE(items.at(0).toMap().value(QStringLiteral("archiveName")).toString(), QStringLiteral("Child_2.obf.zip"));
    QCOMPARE(items.at(1).toMap().value(QStringLiteral("archiveName")).toString(), QStringLiteral("Child_2.wiki.obf.zip"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Parent.obf")), "installed"));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Parent.wiki.obf")), "installed"));
    result = downloads.neededTravelMaps({article, article});
    QCOMPARE(result.value(QStringLiteral("status")).toString(), QStringLiteral("ready"));
    QCOMPARE(result.value(QStringLiteral("unresolved")).toInt(), 0);
    QVERIFY(result.value(QStringLiteral("items")).toList().isEmpty());
}

void MapDownloadsTest::selectsWikipediaCoverageAndFallback()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, archiveBytes("index.xml",
        "<osmand_regions><wiki type=\"wikimap\" name=\"France_europe_2.wiki.obf.zip\"/>"
        "<wiki type=\"wikimap\" name=\"Germany_europe_2.wiki.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    const auto point = OsmAnd::Utilities::convertLatLonTo31({48.0, 2.0});
    const int x = point.x, y = point.y;
    downloads.setRegions({{QStringLiteral("france"), {}, QStringLiteral("France"),
                           QStringLiteral("France_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                             {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    downloads.selectWikipediaAt(QPointF(2.0, 48.0), QStringLiteral("Germany"));
    QCOMPARE(downloads.rowCount(), 1);
    const auto role = downloads.roleNames().key("fileName");
    QCOMPARE(downloads.data(downloads.index(0), role).toString(), QStringLiteral("France_europe.wiki.obf"));
    downloads.selectWikipediaAt(QPointF(0, 0), QStringLiteral("Germany"));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), role).toString(), QStringLiteral("Germany_europe.wiki.obf"));
    downloads.selectWikipediaAt(QPointF(0, 0), QStringLiteral("no match"));
    QCOMPARE(downloads.rowCount(), 0);
    QVERIFY(downloads.activity().isEmpty());
}

void MapDownloadsTest::packagedRegionFallbackAndUpdates()
{
    const auto fixture = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    if (fixture.isEmpty())
        QSKIP("Set OSMLIN_TEST_REGIONS to the upstream regions.ocbf fixture");
    const auto restore = preserveRegionsFile();
    qunsetenv("OSMLIN_REGIONS_FILE");
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto writable = directory.filePath("maps/regions.ocbf");
    const auto packaged = directory.filePath("packaged.ocbf");
    QVERIFY(QFile::copy(fixture, packaged));
    MapDownloads downloads(directory.filePath("maps"), {}, {}, {}, packaged);
    QCOMPARE(downloads.regionBoundariesPath(), writable);
    QVERIFY(downloads.regionBoundariesAvailable());
    QVERIFY(!QFile::exists(writable));
    downloads.setRegionDownloadUrl(QUrl::fromLocalFile(fixture));
    downloads.downloadRegionBoundaries();
    QTRY_VERIFY_WITH_TIMEOUT(!downloads.regionDownloadActive(), 30000);
    QVERIFY2(downloads.regionDownloadError().isEmpty(), qPrintable(downloads.regionDownloadError()));
    QVERIFY(QFile::exists(writable));
    QVERIFY(QFile::remove(packaged));
    {
        MapDownloads reopened(directory.filePath("maps"), {}, {}, {}, packaged);
        QVERIFY(reopened.regionBoundariesAvailable());
    }
    QVERIFY(QFile::remove(writable));
    QVERIFY(QFile::copy(fixture, packaged));

    // An unreadable writable file must not mask a valid packaged fallback.
    qunsetenv("OSMLIN_REGIONS_FILE");
    const auto invalidMaps = directory.filePath("invalid-maps");
    QVERIFY(QDir().mkpath(invalidMaps));
    const auto invalidWritable = QDir(invalidMaps).filePath("regions.ocbf");
    QVERIFY(MapDownloadFixtures::writeFile(invalidWritable, "invalid writable"));
    QVERIFY(MapDownloadFixtures::writeFile(QDir(invalidMaps).filePath("France_ile-de-france_europe.obf"), "fixture"));
    MapDownloads invalidFallback(invalidMaps, {}, {}, {}, packaged);
    QVERIFY(invalidFallback.regionBoundariesAvailable());
    QCOMPARE(invalidFallback.regionBoundariesPath(), invalidWritable);
    const auto fallbackRegions = invalidFallback.downloadedRegions();
    QCOMPARE(fallbackRegions.size(), 1);
    QCOMPARE(fallbackRegions.first().state, MapDownloads::DownloadedRegion::Installed);
    QVERIFY(!fallbackRegions.first().boundaries.isEmpty());
    QFile invalidFile(invalidWritable);
    QVERIFY(invalidFile.open(QIODevice::ReadOnly));
    QCOMPARE(invalidFile.readAll(), QByteArray("invalid writable"));

    // Both failed reads must not prevent a later supported download from
    // loading boundaries usable for an installed map.
    qunsetenv("OSMLIN_REGIONS_FILE");
    const auto retryMaps = directory.filePath("retry-maps");
    QVERIFY(QDir().mkpath(retryMaps));
    const auto retryWritable = QDir(retryMaps).filePath("regions.ocbf");
    const auto retryPackaged = directory.filePath("invalid-packaged.ocbf");
    QVERIFY(MapDownloadFixtures::writeFile(retryWritable, "invalid writable"));
    QVERIFY(MapDownloadFixtures::writeFile(retryPackaged, "invalid packaged"));
    QVERIFY(MapDownloadFixtures::writeFile(QDir(retryMaps).filePath("France_ile-de-france_europe.obf"), "fixture"));
    MapDownloads retry(retryMaps, {}, {}, {}, retryPackaged);
    QVERIFY(!retry.regionBoundariesAvailable());
    QVERIFY(retry.downloadedRegions().isEmpty());
    retry.setRegionDownloadUrl(QUrl::fromLocalFile(fixture));
    retry.downloadRegionBoundaries();
    QTRY_VERIFY_WITH_TIMEOUT(!retry.regionDownloadActive(), 30000);
    QVERIFY2(retry.regionDownloadError().isEmpty(), qPrintable(retry.regionDownloadError()));
    QVERIFY(retry.regionBoundariesAvailable());
    const auto recovered = retry.downloadedRegions();
    QCOMPARE(recovered.size(), 1);
    QCOMPARE(recovered.first().state, MapDownloads::DownloadedRegion::Installed);
    QVERIFY(!recovered.first().boundaries.isEmpty());
}

void MapDownloadsTest::explicitRegionPathsSuppressPackagedFallback()
{
    const auto fixture = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    if (fixture.isEmpty())
        QSKIP("Set OSMLIN_TEST_REGIONS to the upstream regions.ocbf fixture");
    const auto restore = preserveRegionsFile();
    qunsetenv("OSMLIN_REGIONS_FILE");
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto packaged = directory.filePath("packaged.ocbf");
    QVERIFY(QFile::copy(fixture, packaged));
    qputenv("OSMLIN_REGIONS_FILE", directory.filePath("missing-explicit.ocbf").toUtf8());
    MapDownloads explicitMissing(directory.filePath("maps"), {}, {}, {}, packaged);
    QVERIFY(!explicitMissing.regionBoundariesAvailable());
    QCOMPARE(explicitMissing.regionBoundariesPath(), directory.filePath("missing-explicit.ocbf"));

    // A present but invalid explicit path also suppresses the packaged fallback.
    const auto invalidExplicit = directory.filePath("invalid-explicit.ocbf");
    QVERIFY(MapDownloadFixtures::writeFile(invalidExplicit, "invalid explicit"));
    qputenv("OSMLIN_REGIONS_FILE", invalidExplicit.toUtf8());
    MapDownloads explicitInvalid(directory.filePath("maps"), {}, {}, {}, packaged);
    QVERIFY(!explicitInvalid.regionBoundariesAvailable());
    QCOMPARE(explicitInvalid.regionBoundariesPath(), invalidExplicit);
}

static void serveRegionReplies(QTcpServer &server, const QByteArray &response, const bool &fail)
{
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            socket->readAll();
            if (fail)
                socket->write("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            else
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(response.size())
                              + "\r\nConnection: close\r\n\r\n" + response);
            socket->disconnectFromHost();
        });
    });
}

void MapDownloadsTest::downloadsRegionBoundariesAndRetries()
{
    const auto fixturePath = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    if (fixturePath.isEmpty())
        QSKIP("Set OSMLIN_TEST_REGIONS to the upstream regions.ocbf fixture");
    QFile fixture(fixturePath);
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    const auto validData = fixture.readAll();
    QVERIFY(!validData.isEmpty());
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto restore = preserveRegionsFile();
    const auto path = directory.filePath(QStringLiteral("regions.ocbf"));
    qputenv("OSMLIN_REGIONS_FILE", path.toUtf8());
    QByteArray response = "invalid";
    bool fail = true;
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    serveRegionReplies(server, response, fail);
    {
        MapDownloads downloads(directory.path());
        downloads.setRegionDownloadUrl(QUrl(QStringLiteral("http://127.0.0.1:%1/regions").arg(server.serverPort())));
        downloads.downloadRegionBoundaries();
        QVERIFY(downloads.regionDownloadActive());
        QTRY_VERIFY(!downloads.regionDownloadActive());
        QVERIFY(!downloads.regionDownloadError().isEmpty());
        QVERIFY(!QFile::exists(path));
        fail = false;
        downloads.downloadRegionBoundaries();
        QTRY_VERIFY(!downloads.regionDownloadActive());
        QVERIFY(!downloads.regionDownloadError().isEmpty());
        QVERIFY(!QFile::exists(path));
        response = validData;
        downloads.downloadRegionBoundaries();
        QTRY_VERIFY_WITH_TIMEOUT(!downloads.regionDownloadActive(), 30000);
        QVERIFY2(downloads.regionDownloadError().isEmpty(), qPrintable(downloads.regionDownloadError()));
        QVERIFY(downloads.regionBoundariesAvailable());
        QFile installed(path);
        QVERIFY(installed.open(QIODevice::ReadOnly));
        QCOMPARE(installed.readAll(), validData);
        installed.close();
        response = "bad replacement";
        downloads.downloadRegionBoundaries();
        QTRY_VERIFY(!downloads.regionDownloadActive());
        QVERIFY(!downloads.regionDownloadError().isEmpty());
        QVERIFY(downloads.regionBoundariesAvailable());
        QVERIFY(installed.open(QIODevice::ReadOnly));
        QCOMPARE(installed.readAll(), validData);
        installed.close();
        response = QByteArray(32 * 1024 * 1024 + 1, 'x');
        downloads.downloadRegionBoundaries();
        QTRY_VERIFY_WITH_TIMEOUT(!downloads.regionDownloadActive(), 30000);
        QVERIFY(downloads.regionDownloadError().contains(QStringLiteral("size limit")));
        QVERIFY(installed.open(QIODevice::ReadOnly));
        QCOMPARE(installed.readAll(), validData);
    }
}

void MapDownloadsTest::rejectsBlockedRegionStagingDirectory()
{
    const auto fixturePath = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    if (fixturePath.isEmpty())
        QSKIP("Set OSMLIN_TEST_REGIONS to the upstream regions.ocbf fixture");
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto restore = preserveRegionsFile();
    const auto blocker = directory.filePath(QStringLiteral("not-a-directory"));
    QFile file(blocker);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    qputenv("OSMLIN_REGIONS_FILE", (blocker + QStringLiteral("/regions.ocbf")).toUtf8());
    MapDownloads downloads(directory.path());
    downloads.setRegionDownloadUrl(QUrl::fromLocalFile(fixturePath));
    downloads.downloadRegionBoundaries();
    QTRY_VERIFY_WITH_TIMEOUT(!downloads.regionDownloadActive(), 30000);
    QVERIFY(downloads.regionDownloadError().contains(QStringLiteral("stage")));
    QVERIFY(QFileInfo(blocker).isFile());
}

void MapDownloadsTest::cancelsRegionBoundaryDownloadWithoutInstalling()
{
    const auto fixturePath = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    QVERIFY2(!fixturePath.isEmpty(), "OSMLIN_TEST_REGIONS fixture is required for this lifecycle contract");
    QFile fixture(fixturePath);
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    const auto validData = fixture.readAll();
    QVERIFY(!validData.isEmpty());

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto restore = preserveRegionsFile();
    const auto path = directory.filePath(QStringLiteral("regions.ocbf"));
    qputenv("OSMLIN_REGIONS_FILE", path.toUtf8());
    QVERIFY(MapDownloadFixtures::writeFile(
        directory.filePath(QStringLiteral("France_ile-de-france_europe.obf")), "installed map"));
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTcpSocket *socket = nullptr;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            socket->readAll();
        });
    });

    MapDownloads downloads(directory.path());
    downloads.setRegionDownloadUrl(QUrl(QStringLiteral("http://127.0.0.1:%1/regions").arg(server.serverPort())));
    QSignalSpy changed(&downloads, &MapDownloads::regionDownloadChanged);
    downloads.downloadRegionBoundaries();
    QTRY_VERIFY(downloads.regionDownloadActive());
    QTRY_VERIFY(socket != nullptr);
    QVERIFY(changed.size() >= 1);
    downloads.cancelRegionBoundaryDownload();
    QTRY_VERIFY(!downloads.regionDownloadActive());
    QVERIFY(downloads.regionDownloadError().isEmpty());
    QVERIFY(!downloads.regionBoundariesAvailable());
    QVERIFY(!QFile::exists(path));
    QVERIFY(changed.size() >= 2);

    downloads.setRegionDownloadUrl(QUrl::fromLocalFile(fixturePath));
    downloads.downloadRegionBoundaries();
    QTRY_VERIFY_WITH_TIMEOUT(!downloads.regionDownloadActive(), 30000);
    QVERIFY2(downloads.regionDownloadError().isEmpty(), qPrintable(downloads.regionDownloadError()));
    QVERIFY(downloads.regionBoundariesAvailable());
    QFile installed(path);
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), validData);
}

namespace {
struct InstalledRegionServer
{
    QTemporaryDir directory;
    const decltype(preserveRegionsFile()) restore = preserveRegionsFile();
    const QString fixturePath = qEnvironmentVariable("OSMLIN_TEST_REGIONS");
    QString path;
    QByteArray validData;
    QTcpServer server;

    void initialize()
    {
        QVERIFY2(!fixturePath.isEmpty(), "OSMLIN_TEST_REGIONS fixture is required for this lifecycle contract");
        QFile fixture(fixturePath);
        QVERIFY2(fixture.open(QIODevice::ReadOnly), qPrintable(fixture.errorString()));
        validData = fixture.readAll();
        QVERIFY(!validData.isEmpty());

        QVERIFY(directory.isValid());
        path = directory.filePath(QStringLiteral("regions.ocbf"));
        qputenv("OSMLIN_REGIONS_FILE", path.toUtf8());
        QVERIFY(MapDownloadFixtures::writeFile(
            directory.filePath(QStringLiteral("France_ile-de-france_europe.obf")), "installed map"));

        QVERIFY(server.listen(QHostAddress::LocalHost));
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                socket->readAll();
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(validData.size())
                              + "\r\nConnection: close\r\n\r\n" + validData);
                socket->disconnectFromHost();
            });
        });
    }

    QUrl url() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/regions").arg(server.serverPort()));
    }
};
}

void MapDownloadsTest::publishesInstalledRegionBeforeDownloadBecomesInactive()
{
    InstalledRegionServer region;
    region.initialize();
    if (QTest::currentTestFailed())
        return;
    MapDownloads downloads(region.directory.path());
    downloads.setRegionDownloadUrl(region.url());
    QStringList events;
    bool cancelledDuringInstall = false;
    connect(&downloads, &MapDownloads::regionBoundariesChanged, &downloads, [&] {
        events << QStringLiteral("boundaries");
        QVERIFY(downloads.regionDownloadActive());
        QVERIFY(downloads.regionBoundariesAvailable());
        downloads.cancelRegionBoundaryDownload();
        cancelledDuringInstall = true;
        QVERIFY(downloads.regionDownloadActive());
        QVERIFY(downloads.regionDownloadError().isEmpty());
    });
    connect(&downloads, &MapDownloads::regionChanged, &downloads, [&] {
        events << QStringLiteral("region");
        QVERIFY(downloads.regionDownloadActive());
        QVERIFY(downloads.regionBoundariesAvailable());
    });
    connect(&downloads, &MapDownloads::downloadedRegionsChanged, &downloads, [&] {
        events << QStringLiteral("installed-regions");
        QVERIFY(downloads.regionDownloadActive());
        QVERIFY(downloads.regionBoundariesAvailable());
        const auto regions = downloads.downloadedRegions();
        QCOMPARE(regions.size(), 1);
        QCOMPARE(regions.first().state, MapDownloads::DownloadedRegion::Installed);
        QVERIFY(!regions.first().boundaries.isEmpty());
    });
    connect(&downloads, &MapDownloads::regionDownloadChanged, &downloads, [&] {
        events << (downloads.regionDownloadActive() ? QStringLiteral("download-active")
                                                    : QStringLiteral("download-inactive"));
    });

    downloads.downloadRegionBoundaries();
    QTRY_VERIFY_WITH_TIMEOUT(!downloads.regionDownloadActive(), 30000);
    QCOMPARE(events, QStringList({QStringLiteral("download-active"), QStringLiteral("boundaries"),
                                  QStringLiteral("region"), QStringLiteral("installed-regions"),
                                  QStringLiteral("download-inactive")}));
    QVERIFY(cancelledDuringInstall);
    QVERIFY(downloads.regionDownloadError().isEmpty());
    QVERIFY(downloads.regionBoundariesAvailable());
    QFile installed(region.path);
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), region.validData);
}

void MapDownloadsTest::startsAndCancelsReplacementFromInactiveNotification()
{
    InstalledRegionServer region;
    region.initialize();
    if (QTest::currentTestFailed())
        return;
    MapDownloads downloads(region.directory.path());
    downloads.setRegionDownloadUrl(region.url());
    bool replaced = false;
    bool replacementWasActive = false;
    QStringList events;
    connect(&downloads, &MapDownloads::regionDownloadChanged, &downloads, [&] {
        events << (downloads.regionDownloadActive() ? QStringLiteral("active")
                                                    : QStringLiteral("inactive"));
        if (!replaced && !downloads.regionDownloadActive()) {
            replaced = true;
            QFile installed(region.path);
            QVERIFY(installed.open(QIODevice::ReadOnly));
            QCOMPARE(installed.readAll(), region.validData);
            downloads.setRegionDownloadUrl(QUrl::fromLocalFile(region.fixturePath));
            downloads.downloadRegionBoundaries();
            replacementWasActive = downloads.regionDownloadActive();
            downloads.cancelRegionBoundaryDownload();
        }
    });

    downloads.downloadRegionBoundaries();
    QTRY_VERIFY_WITH_TIMEOUT(replaced, 30000);
    QTRY_VERIFY_WITH_TIMEOUT(!downloads.regionDownloadActive(), 30000);
    QVERIFY(replacementWasActive);
    QVERIFY(downloads.regionDownloadError().isEmpty());
    QCOMPARE(events, QStringList({QStringLiteral("active"), QStringLiteral("inactive"),
                                  QStringLiteral("active"), QStringLiteral("inactive")}));
    QVERIFY(downloads.regionBoundariesAvailable());
    QFile preserved(region.path);
    QVERIFY(preserved.open(QIODevice::ReadOnly));
    QCOMPARE(preserved.readAll(), region.validData);
}

void MapDownloadsTest::reportsMissingRegionBoundaries()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto restore = preserveRegionsFile();
    const auto path = directory.filePath(QStringLiteral("missing.ocbf"));
    qputenv("OSMLIN_REGIONS_FILE", path.toUtf8());
    {
        MapDownloads downloads(directory.path());
        QCOMPARE(downloads.regionBoundariesPath(), path);
        QVERIFY(!downloads.regionBoundariesAvailable());
        QVERIFY(!downloads.selectNearbyStandardMaps(QPointF(2.0, 48.0)));
        QCOMPARE(downloads.rowCount(), 0);
    }
    QVERIFY(MapDownloadFixtures::writeFile(path, QByteArray("not an obf")));
    {
        MapDownloads downloads(directory.path());
        QVERIFY(!downloads.regionBoundariesAvailable());
        QVERIFY(!downloads.selectNearbyStandardMaps(QPointF(2.0, 48.0)));
        QCOMPARE(downloads.rowCount(), 0);
    }
}

void MapDownloadsTest::matchesDownloadedMapBoundaries()
{
    if (qEnvironmentVariableIsEmpty("OSMLIN_REGIONS_FILE"))
        QSKIP("Set OSMLIN_REGIONS_FILE to the upstream regions.ocbf fixture");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString name = QStringLiteral("France_ile-de-france_europe.obf");
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(name), "fixture"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("Unknown.obf")), "fixture"));
    MapDownloads downloads(directory.path());
    QVERIFY(downloads.regionBoundariesAvailable());
    const auto regions = downloads.downloadedRegions();
    QCOMPARE(regions.size(), 1);
    QCOMPARE(regions.first().state, MapDownloads::DownloadedRegion::Installed);
    QVERIFY(!regions.first().boundaries.isEmpty());
    QVERIFY(regions.first().boundaries.first().size() >= 3);

    QTemporaryDir coverageDirectory;
    QVERIFY(coverageDirectory.isValid());
    const auto coveragePath = coverageDirectory.filePath(QStringLiteral("regions.ocbf"));
    QVERIFY(QFile::copy(qEnvironmentVariable("OSMLIN_REGIONS_FILE"), coveragePath));
    const auto previousRegionsFile = qgetenv("OSMLIN_REGIONS_FILE");
    qputenv("OSMLIN_REGIONS_FILE", coveragePath.toUtf8());
    RegionCoverage coverage(coverageDirectory.path());
    qputenv("OSMLIN_REGIONS_FILE", previousRegionsFile);
    QList<MapRegionBrowser::Region> browserRegions;
    const auto previousLocale = QLocale();
    const auto restoreLocale = qScopeGuard([previousLocale] { QLocale::setDefault(previousLocale); });
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    QVERIFY(coverage.load(browserRegions));
    MapRegionBrowser browser;
    browser.regions = browserRegions;
    for (const auto &expected : QList<QPair<QString, QString>>{
             {QStringLiteral("africa"), QStringLiteral("Africa")},
             {QStringLiteral("centralamerica"), QStringLiteral("Central America")},
             {QStringLiteral("northamerica"), QStringLiteral("North America")},
             {QStringLiteral("europe_france"), QStringLiteral("France")}}) {
        const auto *region = browser.regionById(expected.first);
        QVERIFY2(region, qPrintable(expected.first));
        QCOMPARE(region->title, expected.second);
    }
    MapCatalog::Entry world;
    world.title = QStringLiteral("World basemap");
    world.archiveName = QStringLiteral("World_basemap_2.obf.zip");
    world.type = MapCatalog::Type::Standard;
    MapCatalog::Entry sea = world;
    sea.title = QStringLiteral("World seamarks");
    sea.archiveName = QStringLiteral("World_seamarks_2.obf.zip");
    const auto rootRows = browser.regionRows({}, MapCatalog::Type::Standard, {world, sea});
    QCOMPARE(rootRows.size(), 2);
    for (const auto &row : rootRows)
        QVERIFY(row.regionId.isEmpty());
    QCOMPARE(rootRows.at(0).entry.archiveName, world.archiveName);
    QCOMPARE(rootRows.at(1).entry.archiveName, sea.archiveName);
    const auto duplicate = QStringLiteral("france_ile-de-france_europe.obf");
    const auto projected = coverage.project({name, duplicate, QStringLiteral("Unknown.obf")},
                                             {duplicate}, {name});
    QCOMPARE(projected.size(), 1);
    QCOMPARE(projected.first().state, RegionCoverage::DownloadedRegion::UpdateAvailable);
    QCOMPARE(projected.first().boundaries, regions.first().boundaries);
    QVERIFY(QFile::remove(coveragePath));
    QVERIFY(!coverage.load(browserRegions));
    QCOMPARE(coverage.project({}, {name}, {}).first().state, RegionCoverage::DownloadedRegion::BackedUp);

    QSignalSpy changed(&downloads, &MapDownloads::downloadedRegionsChanged);
    downloads.changeLocalMap(name, false, MapDownloads::Backup);
    QCOMPARE(changed.size(), 1);
    const auto backedUp = downloads.downloadedRegions();
    QCOMPARE(backedUp.size(), 1);
    QCOMPARE(backedUp.first().state, MapDownloads::DownloadedRegion::BackedUp);
    QCOMPARE(backedUp.first().boundaries, regions.first().boundaries);
    const QPointF paris(2.3522, 48.8566);
    QVERIFY(downloads.selectNearbyStandardMaps(paris));
}

void MapDownloadsTest::navigatesCatalogRegions()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Brittany_france_europe_2.obf.zip\"/>"
        "<region type=\"fonts\" name=\"font.otf.zip\"/>"
        "<region type=\"map\" name=\"Unknown_2.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    const QList<MapDownloads::Region> regions{
        {QStringLiteral("europe"), {}, QStringLiteral("Europe"), {}},
        {QStringLiteral("france"), QStringLiteral("europe"), QStringLiteral("France"), QStringLiteral("France_europe"), {},
         QStringLiteral("France region description")},
        {QStringLiteral("brittany"), QStringLiteral("france"), QStringLiteral("Brittany"), QStringLiteral("Brittany_france_europe")},
    };
    downloads.setRegions(regions);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    const auto role = [&](const QByteArray &name) { return downloads.roleNames().key(name); };
    QCOMPARE(downloads.rowCount(), 2);
    QCOMPARE(downloads.data(downloads.index(0), role("mapTitle")).toString(), QStringLiteral("Europe"));
    downloads.enterRegion(QStringLiteral("europe"));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.enterRegion(QStringLiteral("france"));
    QCOMPARE(downloads.rowCount(), 2);
    QCOMPARE(downloads.regionTitle(), QStringLiteral("France"));
    QCOMPARE(downloads.regionDescription(), QStringLiteral("France region description"));
    QVERIFY(downloads.canGoBack());
    const QStringList pathToFrance{QStringLiteral("europe"), QStringLiteral("france")};
    downloads.setCatalogType(static_cast<int>(MapCatalog::Type::Font));
    QCOMPARE(downloads.browsePath(), pathToFrance);
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), role("fileName")).toString(), QStringLiteral("font.otf"));
    QCOMPARE(downloads.regionTitle(), QString());
    QCOMPARE(downloads.regionDescription(), QString());
    QVERIFY(!downloads.canGoBack());
    downloads.setCatalogType(static_cast<int>(MapCatalog::Type::Standard));
    QCOMPARE(downloads.regionTitle(), QStringLiteral("France"));
    QCOMPARE(downloads.regionDescription(), QStringLiteral("France region description"));
    QVERIFY(downloads.canGoBack());
    downloads.setFilter(QStringLiteral("Brittany"));
    QCOMPARE(downloads.rowCount(), 1);
    QVERIFY(!downloads.data(downloads.index(0), role("isRegion")).toBool());
    downloads.setFilter({});
    downloads.backRegion();
    QCOMPARE(downloads.regionTitle(), QStringLiteral("Europe"));
    downloads.backRegion();
    QVERIFY(!downloads.canGoBack());
    QSignalSpy regionsChanged(&downloads, &MapDownloads::regionChanged);
    QSignalSpy modelReset(&downloads, &QAbstractItemModel::modelReset);
    QVERIFY(downloads.restoreBrowsePath(pathToFrance));
    QCOMPARE(downloads.browsePath(), pathToFrance);
    QCOMPARE(downloads.regionTitle(), QStringLiteral("France"));
    QCOMPARE(regionsChanged.size(), 1);
    QCOMPARE(modelReset.size(), 1);
    QVERIFY(!downloads.restoreBrowsePath({QStringLiteral("europe"), QStringLiteral("missing")}));
    QCOMPARE(downloads.browsePath(), pathToFrance);
    QCOMPARE(regionsChanged.size(), 1);
    QCOMPARE(modelReset.size(), 1);
    // Brittany exists, but it belongs under France rather than directly under Europe.
    QVERIFY(!downloads.restoreBrowsePath({QStringLiteral("europe"), QStringLiteral("brittany")}));
    QCOMPARE(downloads.browsePath(), pathToFrance);
    QCOMPARE(regionsChanged.size(), 1);
    QCOMPARE(modelReset.size(), 1);

    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads browser(directory.path(), QUrl::fromLocalFile(path));
        browser.setRegions(regions);
        browser.setSettings(settings);
        browser.openBrowser();
        browser.refresh();
        QTRY_VERIFY(browser.activity().isEmpty());
        browser.enterRegion(QStringLiteral("europe"));
        browser.enterRegion(QStringLiteral("france"));
        QCOMPARE(browser.browsePath(), pathToFrance);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads browser(directory.path(), QUrl::fromLocalFile(path));
        browser.setRegions(regions);
        browser.setSettings(settings);
        browser.openBrowser();
        browser.refresh();
        QTRY_VERIFY(browser.activity().isEmpty());
        QCOMPARE(browser.browsePath(), pathToFrance);
        QCOMPARE(browser.regionTitle(), QStringLiteral("France"));
    }

    downloads.setRegions({});
    QCOMPARE(downloads.rowCount(), 3);
}

void MapDownloadsTest::restoresLongestAvailableBrowsePath()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(catalogPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/></osmand_regions>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/browsePath"),
                      QStringList{QStringLiteral("europe"), QStringLiteral("missing")});
    MapDownloads browser(directory.path(), QUrl::fromLocalFile(catalogPath));
    browser.setRegions({{QStringLiteral("europe"), {}, QStringLiteral("Europe"), {}},
                        {QStringLiteral("france"), QStringLiteral("europe"), QStringLiteral("France"),
                         QStringLiteral("France_europe")}});
    browser.setSettings(settings);
    browser.openBrowser();
    QCOMPARE(browser.browsePath(), QStringList{});
    QSignalSpy regionsChanged(&browser, &MapDownloads::regionChanged);
    QSignalSpy modelReset(&browser, &QAbstractItemModel::modelReset);
    int restoreResets = 0;
    QStringList restoreEvents;
    connect(&browser, &QAbstractItemModel::modelReset, &browser, [&] {
        if (browser.browsePath() == QStringList{QStringLiteral("europe")}) {
            ++restoreResets;
            restoreEvents.append(QStringLiteral("reset"));
        }
    });
    connect(&browser, &MapDownloads::regionChanged, &browser, [&] {
        restoreEvents.append(QStringLiteral("region"));
    });
    browser.refresh();
    QTRY_VERIFY(browser.activity().isEmpty());
    QCOMPARE(browser.browsePath(), QStringList{QStringLiteral("europe")});
    QCOMPARE(settings.value(QStringLiteral("downloads/browsePath")).toStringList(),
             QStringList{QStringLiteral("europe")});
    QCOMPARE(regionsChanged.size(), 1);
    QVERIFY(modelReset.size() >= 1);
    QCOMPARE(restoreResets, 1);
    QCOMPARE(restoreEvents, (QStringList{QStringLiteral("reset"), QStringLiteral("region")}));
}

static void deleteDuringSavedBrowsePathRestore(bool onRegionChanged)
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(catalogPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/></osmand_regions>", true)));

    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const QStringList invalidPath{QStringLiteral("europe"), QStringLiteral("missing")};
    const QStringList restoredPath{QStringLiteral("europe")};
    settings.setValue(QStringLiteral("downloads/browsePath"), invalidPath);
    settings.sync();

    auto *browser = new MapDownloads(directory.path(), QUrl::fromLocalFile(catalogPath));
    QPointer<MapDownloads> guard(browser);
    browser->setRegions({{QStringLiteral("europe"), {}, QStringLiteral("Europe"), {}},
                         {QStringLiteral("france"), QStringLiteral("europe"), QStringLiteral("France"),
                          QStringLiteral("France_europe")}});
    browser->setSettings(settings);
    browser->openBrowser();

    QObject observer;
    int modelResetCount = 0;
    int regionChangedCount = 0;
    bool deletedAtRestore = false;
    QObject::connect(browser, &QAbstractItemModel::modelReset, &observer, [&] {
        ++modelResetCount;
        if (!onRegionChanged && guard && guard->browsePath() == restoredPath) {
            deletedAtRestore = true;
            delete browser;
            browser = nullptr;
        }
    });
    QObject::connect(browser, &MapDownloads::regionChanged, &observer, [&] {
        ++regionChangedCount;
        if (onRegionChanged && guard && guard->browsePath() == restoredPath) {
            deletedAtRestore = true;
            delete browser;
            browser = nullptr;
        }
    });

    browser->refresh();
    QTRY_VERIFY(deletedAtRestore);
    QVERIFY(guard.isNull());
    const int resetsAtDeletion = modelResetCount;
    const int changesAtDeletion = regionChangedCount;
    QTest::qWait(50);
    QCOMPARE(modelResetCount, resetsAtDeletion);
    QCOMPARE(regionChangedCount, changesAtDeletion);
    QCOMPARE(regionChangedCount, onRegionChanged ? 1 : 0);
    QCOMPARE(settings.value(QStringLiteral("downloads/browsePath")).toStringList(), invalidPath);
    QVERIFY(modelResetCount >= 1);
}

void MapDownloadsTest::deletesOwnerDuringSavedBrowsePathReset()
{
    deleteDuringSavedBrowsePathRestore(false);
}

void MapDownloadsTest::deletesOwnerDuringSavedBrowsePathRegionChange()
{
    deleteDuringSavedBrowsePathRestore(true);
}

void MapDownloadsTest::deletesOwnerDuringDirectBrowsePathRestoreReset()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(catalogPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/></osmand_regions>", true)));

    MapDownloads *browser = new MapDownloads(directory.path(), QUrl::fromLocalFile(catalogPath));
    QPointer<MapDownloads> guard(browser);
    browser->setRegions({{QStringLiteral("europe"), {}, QStringLiteral("Europe"), {}},
                         {QStringLiteral("france"), QStringLiteral("europe"), QStringLiteral("France"),
                          QStringLiteral("France_europe")}});
    browser->refresh();
    QTRY_VERIFY(browser->activity().isEmpty());

    QObject observer;
    int modelResetCount = 0;
    int regionChangedCount = 0;
    QObject::connect(browser, &QAbstractItemModel::modelReset, &observer, [&] {
        ++modelResetCount;
        if (guard && guard->browsePath() == QStringList{QStringLiteral("europe")}) {
            delete browser;
            browser = nullptr;
        }
    });
    QObject::connect(browser, &MapDownloads::regionChanged, &observer, [&] {
        ++regionChangedCount;
    });

    QVERIFY(browser->restoreBrowsePath({QStringLiteral("europe")}));
    QVERIFY(guard.isNull());
    QCOMPARE(modelResetCount, 1);
    QCOMPARE(regionChangedCount, 0);
}

void MapDownloadsTest::installsAndListsMap()
{
    using namespace MapDownloadFixtures;
    using namespace OfflineMapsTestFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(!zip.isEmpty());
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    const auto mapDirectory = directory.filePath(QStringLiteral("maps"));
    QVERIFY(writeFile(catalogPath, catalog(zip.size())));
    QVERIFY(writeFile(zipPath, zip));

    MapDownloads downloads(mapDirectory, QUrl::fromLocalFile(catalogPath), QUrl::fromLocalFile(zipPath));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.setFilter(QStringLiteral("elsewhere"));
    QCOMPARE(downloads.rowCount(), 0);
    downloads.setFilter(QStringLiteral("monaco"));
    QCOMPARE(downloads.rowCount(), 1);

    QStringList events;
    connect(&downloads, &MapDownloads::mapInstalled, &downloads, [&](const QUrl &path) {
        events.append(QStringLiteral("installed"));
        QCOMPARE(path, QUrl::fromLocalFile(QDir(mapDirectory).filePath(fileName)));
        QVERIFY(!downloads.activity().isEmpty());
        QCOMPARE(downloads.installedMaps(), QList<QUrl>{path});
    });
    connect(&downloads, &MapDownloads::transferFinished, &downloads, [&](const QString &error) {
        events.append(QStringLiteral("finished"));
        QVERIFY(error.isEmpty());
        QVERIFY(downloads.activity().isEmpty());
    });
    QSignalSpy transferFinished(&downloads, &MapDownloads::transferFinished);
    downloads.download(archiveName);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(transferFinished.size(), 1);
    QVERIFY(transferFinished.constFirst().constFirst().toString().isEmpty());
    QCOMPARE(events, (QStringList{QStringLiteral("installed"), QStringLiteral("finished")}));
    const auto path = QDir(mapDirectory).filePath(fileName);
    QFile map(path);
    QVERIFY(map.open(QIODevice::ReadOnly));
    QCOMPARE(map.readAll(), mapBytes);
    QCOMPARE(QDir(mapDirectory).entryList(QDir::Files | QDir::Hidden), QStringList{fileName});
    const int role = downloads.roleNames().key("localUrl");
    QCOMPARE(downloads.data(downloads.index(0), role).toUrl(), QUrl::fromLocalFile(path));

    MapDownloads offline(mapDirectory, QUrl(), QUrl());
    QCOMPARE(offline.rowCount(), 1);
    QCOMPARE(offline.data(offline.index(0), role).toUrl(), QUrl::fromLocalFile(path));
}
