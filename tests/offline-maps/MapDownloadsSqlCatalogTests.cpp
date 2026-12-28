#include <OsmAndCore/QtExtensions.h>

#include "MapDownloadsTest.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QBuffer>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <QUrl>
#include <QUrlQuery>
#include <algorithm>

static void createRasterDatabase(const QString &source)
{
    QImage tile(256, 256, QImage::Format_ARGB32);
    tile.fill(Qt::blue);
    QByteArray image;
    QBuffer buffer(&image);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(tile.save(&buffer, "PNG"));
    {
        const auto rasterConnectionName = QStringLiteral("raster-fixture");
        const auto rasterConnectionGuard = qScopeGuard([rasterConnectionName] {
            QSqlDatabase::removeDatabase(rasterConnectionName);
        });
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), rasterConnectionName);
        db.setDatabaseName(source);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE tiles (x INTEGER, y INTEGER, z INTEGER, image BLOB)")));
        query.prepare(QStringLiteral("INSERT INTO tiles VALUES (0,0,17,?)"));
        query.addBindValue(image);
        QVERIFY(query.exec());
    }
}

static void writeRasterIndex(const QString &feed)
{
    using namespace MapDownloadFixtures;
    QVERIFY(writeFile(feed, archiveBytes("index.xml",
        "<osmand_regions><region type=\"hillshade\" name=\"terrain.sqlitedb\" timestamp=\"1700000000000\"/>"
        "<region type=\"slope\" name=\"slope.sqlitedb\"/><region type=\"sqlite\" name=\"tiles.sqlitedb\"/>"
        "<region type=\"map\" name=\"generic.sqlitedb\"/><region type=\"slope\" name=\"../bad.sqlitedb\"/>"
        "</osmand_regions>", true)));
}

void MapDownloadsTest::managesRasterCatalog()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.db"));
    createRasterDatabase(source);
    if (QTest::currentTestFailed())
        return;
    QFile file(source);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto bytes = file.readAll();
    file.close();
    const auto feed = directory.filePath(QStringLiteral("index.gz"));
    writeRasterIndex(feed);
    if (QTest::currentTestFailed())
        return;
    QFile catalog(feed);
    QVERIFY(catalog.open(QIODevice::ReadOnly));
    const auto index = MapCatalog::readIndex(catalog.readAll());
    QCOMPARE(index.entries.size(), 4);
    const auto found = std::find_if(index.entries.cbegin(), index.entries.cend(), [](const auto &item) {
        return item.type == MapCatalog::Type::Hillshade;
    });
    QVERIFY(found != index.entries.cend());
    const auto entry = *found;
    QCOMPARE(QUrlQuery(MapCatalog::downloadUrl(QUrl(QStringLiteral("https://example.test/download")), entry))
                 .queryItemValue(QStringLiteral("hillshade")), QStringLiteral("yes"));
    MapDownloads browser(directory.path(), QUrl::fromLocalFile(feed), QUrl::fromLocalFile(source));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    browser.setSettings(settings);
    browser.refresh();
    QTRY_VERIFY(browser.activity().isEmpty());
    browser.setCatalogType(int(MapCatalog::Type::Hillshade));
    QCOMPARE(browser.rowCount(), 1);
    browser.setRegions({{QStringLiteral("terrain"), {}, QStringLiteral("Terrain region"),
                         QStringLiteral("terrain")}});
    QCOMPARE(browser.rowCount(), 1);
    QVERIFY(browser.data(browser.index(0), browser.roleNames().key("isRegion")).toBool());
    browser.enterRegion(QStringLiteral("terrain"));
    QCOMPARE(browser.rowCount(), 1);
    QVERIFY(!browser.data(browser.index(0), browser.roleNames().key("isRegion")).toBool());
    browser.download(entry.archiveName);
    QTRY_VERIFY(browser.activity().isEmpty());
    QVERIFY2(browser.error().isEmpty(), qPrintable(browser.error()));
    QFile installed(directory.filePath(entry.fileName));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), bytes);
    installed.close();
    const auto link = directory.filePath(QStringLiteral("linked.sqlitedb"));
    QVERIFY(QFile::link(installed.fileName(), link));
    QVERIFY(QFileInfo(link).isSymLink());
    const auto sources = browser.installedRasterSources();
    QCOMPARE(sources.size(), 1);
    const auto raster = sources.first().toMap();
    QCOMPARE(raster.value(QStringLiteral("title")).toString(), QStringLiteral("Hillshade terrain"));
    QCOMPARE(raster.value(QStringLiteral("url")).toUrl(),
             QUrl::fromLocalFile(directory.filePath(QStringLiteral("Hillshade terrain.sqlitedb"))));
    QVERIFY(QFile::remove(link));
    QVERIFY(writeFile(source, QByteArray("invalid")));
    QVERIFY(!MapCatalog::installArchive(source, entry, directory.path()).isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), bytes);
    installed.close();
    MapDownloads restarted(directory.path());
    restarted.setSettings(settings);
    restarted.setView(MapDownloads::LocalMaps);
    QCOMPARE(restarted.rowCount(), 1);
    QCOMPARE(restarted.data(restarted.index(0), restarted.roleNames().key("typeLabel")).toString(),
             QStringLiteral("Hillshade maps"));
    restarted.changeLocalMap(entry.fileName, false, MapDownloads::Backup);
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("backup/") + entry.fileName)));
    restarted.changeLocalMap(entry.fileName, true, MapDownloads::Restore);
    QVERIFY(QFileInfo::exists(directory.filePath(entry.fileName)));
    restarted.changeLocalMap(entry.fileName, false, MapDownloads::Delete);
    QVERIFY(!QFileInfo::exists(directory.filePath(entry.fileName)));
}

static void writeStarArchive(const QTemporaryDir &directory, const QString &archive, QByteArray &bytes)
{
    using namespace MapDownloadFixtures;
    const auto source = directory.filePath(QStringLiteral("source.sqlite"));
    {
        const auto starConnectionName = QStringLiteral("star-fixture");
        const auto starConnectionGuard = qScopeGuard([starConnectionName] {
            QSqlDatabase::removeDatabase(starConnectionName);
        });
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), starConnectionName);
        db.setDatabaseName(source);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE Objects (name TEXT, ra REAL, dec REAL, mag REAL, type TEXT)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO Objects VALUES ('Sirius', 6.75, -16.7, -1.4, 'star')")));
        db.close();
    }
    QFile file(source);
    QVERIFY(file.open(QIODevice::ReadOnly));
    bytes = file.readAll();
    QVERIFY(writeFile(archive, archiveBytes("stars.stardb", bytes, true)));
}

void MapDownloadsTest::managesStarCatalog()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto archive = directory.filePath(QStringLiteral("stars.stardb.gz"));
    QByteArray bytes;
    writeStarArchive(directory, archive, bytes);
    if (QTest::currentTestFailed())
        return;
    const auto index = MapCatalog::readIndex(archiveBytes("index.xml",
        "<osmand_regions><region type=\"starmap\" name=\"stars.stardb.gz\" timestamp=\"1700000000000\"/>"
        "<region type=\"starmap\" name=\"../unsafe.stardb.gz\"/></osmand_regions>", true));
    QVERIFY(index.error.isEmpty());
    QCOMPARE(index.entries.size(), 1);
    const auto entry = index.entries.first();
    QCOMPARE(entry.type, MapCatalog::Type::StarMap);
    QCOMPARE(entry.fileName, QStringLiteral("stars.stardb"));
    const auto feed = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(feed, archiveBytes("index.xml",
        "<osmand_regions><region type=\"starmap\" name=\"stars.stardb.gz\" timestamp=\"1700000000000\"/></osmand_regions>", true)));
    MapDownloads browser(directory.path(), QUrl::fromLocalFile(feed), QUrl::fromLocalFile(archive));
    browser.setRegions({{QStringLiteral("europe"), {}, QStringLiteral("Europe"), {}, {}}});
    browser.refresh();
    QTRY_VERIFY(browser.activity().isEmpty());
    browser.setCatalogType(int(MapCatalog::Type::StarMap));
    QCOMPARE(browser.rowCount(), 1);
    QSignalSpy installedSignal(&browser, &MapDownloads::mapInstalled);
    browser.download(entry.archiveName);
    QTRY_VERIFY(browser.activity().isEmpty());
    QVERIFY2(browser.error().isEmpty(), qPrintable(browser.error()));
    QCOMPARE(installedSignal.size(), 1);
    QCOMPARE(browser.updateCount(), 0);
    QFile installed(directory.filePath(entry.fileName));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), bytes);
    installed.close();
    QVERIFY(installed.open(QIODevice::ReadWrite));
    QVERIFY(installed.setFileTime(QDateTime::fromMSecsSinceEpoch(entry.timestamp - 120000, QTimeZone::UTC),
                                  QFileDevice::FileModificationTime));
    installed.close();
    browser.refresh();
    QTRY_VERIFY(browser.activity().isEmpty());
    QCOMPARE(browser.updateCount(), 1);
    browser.download(entry.archiveName);
    QTRY_VERIFY(browser.activity().isEmpty());
    QVERIFY2(browser.error().isEmpty(), qPrintable(browser.error()));
    QCOMPARE(browser.updateCount(), 0);
    QVERIFY(writeFile(archive, archiveBytes("stars.stardb", "invalid", true)));
    QVERIFY(!MapCatalog::installArchive(archive, entry, directory.path()).isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), bytes);
    installed.close();
    MapDownloads downloads(directory.path());
    downloads.setView(MapDownloads::LocalMaps);
    QCOMPARE(downloads.rowCount(), 1);
    QVERIFY(downloads.installedMaps().isEmpty());
    downloads.changeLocalMap(entry.fileName, false, MapDownloads::Backup);
    QVERIFY(!QFileInfo::exists(directory.filePath(entry.fileName)));
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("backup/") + entry.fileName)));
    downloads.changeLocalMap(entry.fileName, true, MapDownloads::Restore);
    QVERIFY(QFileInfo::exists(directory.filePath(entry.fileName)));
    downloads.changeLocalMap(entry.fileName, false, MapDownloads::Delete);
    QVERIFY(!QFileInfo::exists(directory.filePath(entry.fileName)));
}
