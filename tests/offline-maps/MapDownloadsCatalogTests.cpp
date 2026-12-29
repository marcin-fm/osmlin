#include <OsmAndCore/QtExtensions.h>

#include "MapDownloadsTest.h"
#include "MapDownloadsTestFixtures.h"
#include "fixtures/MapDownloadFixtures.h"
#include "offline-maps/MapCatalog.h"
#include "offline-maps/MapRegionBrowser.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTest>
#include <QUrl>

#include <algorithm>

namespace {
using namespace MapDownloadFixtures;
using OfflineMapsTestFixtures::archiveName;
using OfflineMapsTestFixtures::catalog;
using OfflineMapsTestFixtures::fileName;
using OfflineMapsTestFixtures::mapBytes;
using OfflineMapsTestFixtures::mapTimestamp;
using OfflineMapsTestFixtures::mapWithDate;
}

void MapDownloadsTest::filtersFallbackMapNames()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Argentina_buenos-aires_southamerica_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    downloads.refresh();
    QTRY_COMPARE(downloads.rowCount(), 2);
    const auto title = downloads.roleNames().key("mapTitle");
    const auto archive = downloads.roleNames().key("archiveName");
    for (const auto &query : {QStringLiteral("Buenos Aires"), QStringLiteral("Argentina buenos-aires southamerica"),
                              QStringLiteral("argentina_buenos-aires_southamerica")}) {
        downloads.setFilter(query);
        QCOMPARE(downloads.rowCount(), 1);
        QCOMPARE(downloads.data(downloads.index(0), title).toString(), QStringLiteral("Argentina Buenos Aires"));
        QCOMPARE(downloads.data(downloads.index(0), archive).toString(),
                 QStringLiteral("Argentina_buenos-aires_southamerica_2.obf.zip"));
    }
    downloads.selectStandardMapAt(QPointF(0, 0), QStringLiteral("southamerica"));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), title).toString(), QStringLiteral("Argentina Buenos Aires"));
    downloads.browseStandardMaps();
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Antigua-and-barbuda_centralamerica.obf")), "local"));
    downloads.setView(MapDownloads::LocalMaps);
    downloads.setFilter(QStringLiteral("antigua-and-barbuda"));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), title).toString(), QStringLiteral("Antigua and Barbuda"));
}

void MapDownloadsTest::preservesInstalledPluginSource()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto name = QStringLiteral("plugin-fixture-Harbor_2.obf");
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("backup")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("backup/") + name), "original map data"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("unrelated/sentinel"), QStringLiteral("keep"));
    const auto sourceKey = QStringLiteral("downloads/installedSource/")
        + QString::fromLatin1(QUrl::toPercentEncoding(name));
    settings.setValue(sourceKey, QVariantMap{{QStringLiteral("futureField"), QStringLiteral("keep too")}});
    MapCatalog::Entry entry;
    entry.fileName = name;
    entry.title = QStringLiteral("Harbor survey");
    entry.sourceName = QStringLiteral("Harbor maps");
    entry.firstSubName = QStringLiteral("Coast");
    entry.regionId = QStringLiteral("plugin:harbor/region");
    entry.sourceUrl = QUrl(QStringLiteral("https://example.test/map.zip"));
    {
        MapDownloads downloads(directory.path());
        downloads.setSettings(settings);
        downloads.setPluginCatalog(QStringLiteral("harbor"), {{}, {entry}});
        entry.firstSubName.clear();
        entry.sourceUrl = QUrl();
        downloads.setPluginCatalog(QStringLiteral("harbor"), {{}, {entry}});
        downloads.setPluginCatalog(QStringLiteral("harbor"), {});
    }
    QSettings reopenedSettings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads reopened(directory.path());
    reopened.setSettings(reopenedSettings);
    reopened.setView(MapDownloads::LocalMaps);
    reopened.setFilter(QStringLiteral("Harbor survey"));
    QCOMPARE(reopened.rowCount(), 1);
    QCOMPARE(reopened.data(reopened.index(0), reopened.roleNames().key("sourceName")).toString(),
             QStringLiteral("Harbor maps"));
    QCOMPARE(reopened.data(reopened.index(0), reopened.roleNames().key("subName")).toString(),
             QStringLiteral("Coast"));
    QCOMPARE(reopenedSettings.value(sourceKey).toMap().value(QStringLiteral("sourceUrl")).toUrl(),
             QUrl(QStringLiteral("https://example.test/map.zip")));
    QCOMPARE(reopenedSettings.value(sourceKey).toMap().value(QStringLiteral("futureField")).toString(),
             QStringLiteral("keep too"));
    QVERIFY(reopened.data(reopened.index(0), reopened.roleNames().key("backedUp")).toBool());
    QCOMPARE(reopenedSettings.value(QStringLiteral("unrelated/sentinel")).toString(), QStringLiteral("keep"));
    QFile file(directory.filePath(QStringLiteral("backup/") + name));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("original map data"));
}

static void writeHarborResources(const QTemporaryDir &directory, const QString &mapsDirectory)
{
    QVERIFY(QDir().mkpath(mapsDirectory));
    QVERIFY(QDir(mapsDirectory).mkpath(QStringLiteral("backup")));
    QFile backup(QDir(mapsDirectory).filePath(QStringLiteral("backup/Orphan.obf")));
    QVERIFY(backup.open(QIODevice::WriteOnly));
    QCOMPARE(backup.write("backup"), qint64(6));
    backup.close();
    QFile installed(QDir(mapsDirectory).filePath(QStringLiteral("plugin-fixture-Harbor_2.obf")));
    QVERIFY(installed.open(QIODevice::WriteOnly));
    QCOMPARE(installed.write("active"), qint64(6));
    installed.close();
    const auto writeMap = [&](const QString &name) {
        return MapDownloadFixtures::writeFile(
            QDir(mapsDirectory).filePath(name), QByteArrayLiteral("map fixture"));
    };
    QVERIFY(writeMap(QStringLiteral("Harbor_survey.obf")));
    QVERIFY(writeMap(QStringLiteral("Unrelated_map.obf")));
    const auto tracksDirectory = directory.filePath(QStringLiteral("tracks"));
    QVERIFY(QDir().mkpath(tracksDirectory));
    QVERIFY(MapDownloadFixtures::writeFile(
        QDir(tracksDirectory).filePath(QStringLiteral("Harbor_survey.gpx")),
        QByteArrayLiteral("<gpx version=\"1.1\" creator=\"test\"/>")));
    QVERIFY(MapDownloadFixtures::writeFile(
        QDir(tracksDirectory).filePath(QStringLiteral("Unrelated_track.gpx")),
        QByteArrayLiteral("<gpx version=\"1.1\" creator=\"test\"/>")));
}

void MapDownloadsTest::reconcilesCatalogAndLocalRowsWithoutLosingPluginMetadata()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto mapsDirectory = directory.filePath(QStringLiteral("maps"));
    writeHarborResources(directory, mapsDirectory);
    if (QTest::currentTestFailed())
        return;
    MapCatalog::Entry plugin;
    plugin.title = QStringLiteral("Harbor survey");
    plugin.fileName = QStringLiteral("plugin-fixture-Harbor_2.obf");
    plugin.type = MapCatalog::Type::Standard;
    plugin.sourceName = QStringLiteral("Harbor maps");
    plugin.firstSubName = QStringLiteral("Coast");
    plugin.description = QStringLiteral("Plugin catalog description");
    plugin.sourceUrl = QUrl(QStringLiteral("https://example.test/map.zip"));

    MapRegionBrowser browser;
    auto rows = browser.catalogRows(
        MapCatalog::Type::Standard, MapRegionBrowser::ViewMode::LocalMaps, true, QStringLiteral("Harbor survey"), {},
        {plugin}, QDir(mapsDirectory), [](MapCatalog::Entry &) {});
    QCOMPARE(rows.rows.size(), 3);
    const auto pluginRow = std::find_if(rows.rows.cbegin(), rows.rows.cend(), [&](const auto &row) {
        return row.entry.fileName == plugin.fileName;
    });
    QVERIFY(pluginRow != rows.rows.cend());
    QCOMPARE(pluginRow->entry.title, QStringLiteral("Harbor survey"));
    QCOMPARE(pluginRow->entry.sourceName, QStringLiteral("Harbor maps"));
    QCOMPARE(pluginRow->entry.firstSubName, QStringLiteral("Coast"));
    QCOMPARE(pluginRow->entry.sourceUrl, QUrl(QStringLiteral("https://example.test/map.zip")));
    QVERIFY(!rows.browsingRegions);

    rows = browser.catalogRows(MapCatalog::Type::Standard, MapRegionBrowser::ViewMode::LocalMaps, true, {}, {},
                               {plugin}, QDir(mapsDirectory), [](MapCatalog::Entry &) {});
    const auto backupRow = std::find_if(rows.rows.cbegin(), rows.rows.cend(), [](const auto &row) {
        return row.entry.fileName == QStringLiteral("Orphan.obf");
    });
    QVERIFY(backupRow != rows.rows.cend());
    QVERIFY(backupRow->backedUp);
    rows = browser.catalogRows(MapCatalog::Type::Standard, MapRegionBrowser::ViewMode::AllMaps, true, {}, {},
                               {plugin}, QDir(mapsDirectory), [](MapCatalog::Entry &) {});
    QCOMPARE(rows.rows.size(), 3);
    QCOMPARE(rows.rows.first().entry.fileName, plugin.fileName);
    QCOMPARE(rows.rows.first().entry.title, plugin.title);

    MapDownloads downloads(mapsDirectory, {}, {});
    downloads.setPluginCatalog(QStringLiteral("filter-test"), {{}, {plugin}});
    downloads.setView(MapDownloads::LocalMaps);
    downloads.setFilter(QStringLiteral("  Harbor   survey  "));
    QCOMPARE(downloads.rowCount(), 3);
    const auto titleRole = downloads.roleNames().key("mapTitle");
    const auto localUrlRole = downloads.roleNames().key("localUrl");
    QSet<QString> visibleFiles;
    for (int row = 0; row < downloads.rowCount(); ++row) {
        const auto index = downloads.index(row);
        QCOMPARE(downloads.data(index, titleRole).toString(), QStringLiteral("Harbor survey"));
        const auto localUrl = downloads.data(index, localUrlRole).toUrl();
        QVERIFY(localUrl.isLocalFile());
        visibleFiles.insert(QFileInfo(localUrl.toLocalFile()).fileName());
    }
    QCOMPARE(visibleFiles, QSet<QString>({
        QStringLiteral("plugin-fixture-Harbor_2.obf"), QStringLiteral("Harbor_survey.obf"),
        QStringLiteral("Harbor_survey.gpx")}));
}

void MapDownloadsTest::invalidViewPreservesCatalogAndLocalRowBehavior()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    const auto tracks = directory.filePath(QStringLiteral("tracks"));
    QVERIFY(QDir().mkpath(maps));
    QVERIFY(QDir().mkpath(tracks));
    QVERIFY(QDir(maps).mkpath(QStringLiteral("backup")));
    QVERIFY(writeFile(QDir(maps).filePath(fileName), mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(QDir(maps).filePath(QStringLiteral("Orphan.otf")), QByteArrayLiteral("font")));
    QVERIFY(writeFile(QDir(maps).filePath(QStringLiteral("backup/Hidden.otf")), QByteArrayLiteral("font")));
    QVERIFY(writeFile(QDir(tracks).filePath(QStringLiteral("Catalog.gpx")), QByteArrayLiteral("<gpx/>")));
    QVERIFY(writeFile(QDir(tracks).filePath(QStringLiteral("Local.gpx")), QByteArrayLiteral("<gpx/>")));
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, catalog()));

    MapDownloads downloads(maps, QUrl::fromLocalFile(indexPath), {});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.updateCount(), 1);
    MapCatalog::Entry track;
    track.title = QStringLiteral("Catalog track");
    track.fileName = QStringLiteral("Catalog.gpx");
    track.type = MapCatalog::Type::Gpx;
    MapCatalog::Entry other;
    other.title = QStringLiteral("Not an update");
    other.fileName = QStringLiteral("Other.obf");
    downloads.setPluginCatalog(QStringLiteral("invalid-view-test"), {{}, {track, other}});
    downloads.setRegions({{QStringLiteral("group"), {}, QStringLiteral("Group"), {}, {}}});
    const auto invalid = static_cast<MapDownloads::View>(3);
    downloads.setView(invalid);
    QCOMPARE(downloads.view(), invalid);

    const auto fileRole = downloads.roleNames().key("fileName");
    const auto archiveRole = downloads.roleNames().key("archiveName");
    QStringList visible;
    for (int row = 0; row < downloads.rowCount(); ++row)
        visible.append(downloads.data(downloads.index(row), fileRole).toString());
    QCOMPARE(downloads.rowCount(), 4);
    QCOMPARE(visible, QStringList({fileName, QStringLiteral("Orphan.otf"),
                                  QStringLiteral("Catalog.gpx"), QStringLiteral("Local.gpx")}));
    QCOMPARE(downloads.data(downloads.index(0), archiveRole).toString(), archiveName);
}

void MapDownloadsTest::parsesNestedCatalogEntries()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, nestedCatalog()));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/recoverableCatalogId"), QStringLiteral("Historic_2.road.obf.zip"));
    downloads.setSettings(settings);
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().isEmpty());
    QCOMPARE(downloads.rowCount(), 2);
    downloads.download(QStringLiteral("Historic_2.road.obf.zip"));
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.retryRecoverableDownload());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(writeFile(path, archiveBytes("index.xml", "<osmand_regions><group>", true)));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QCOMPARE(downloads.rowCount(), 2);
}

void MapDownloadsTest::showsCatalogItemDetails()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, catalog()));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().isEmpty());
    QVERIFY(downloads.itemDetails(QStringLiteral("../unknown")).isEmpty());
    const auto details = downloads.itemDetails(archiveName);
    QCOMPARE(details.value(QStringLiteral("fileName")).toString(), fileName);
    QCOMPARE(details.value(QStringLiteral("description")).toString(), QStringLiteral("Map & guide"));
    QCOMPARE(details.value(QStringLiteral("timestamp")).toDateTime().toMSecsSinceEpoch(), mapTimestamp);
    QVERIFY(!details.value(QStringLiteral("downloadSize")).toString().isEmpty());
    QVERIFY(!details.value(QStringLiteral("installed")).toBool());
}

void MapDownloadsTest::restoresDepthContourAfterInvalidReplacement()
{
    const auto gzip = MapDownloadFixtures::specializedCatalog();
    QTemporaryDir depthDirectory;
    QVERIFY(depthDirectory.isValid());
    const auto depthIndex = depthDirectory.filePath(QStringLiteral("index.gz"));
    const auto depthArchive = depthDirectory.filePath(QStringLiteral("Sea_2.obf.zip"));
    QVERIFY(writeFile(depthIndex, gzip));
    QVERIFY(writeFile(depthArchive, archiveBytes("Sea_2.obf", mapBytes, false)));
    QSettings settings(depthDirectory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads depthDownloads(depthDirectory.path(), QUrl::fromLocalFile(depthIndex), QUrl::fromLocalFile(depthArchive));
    depthDownloads.setSettings(settings);
    depthDownloads.setRegions({});
    depthDownloads.refresh();
    QTRY_VERIFY(depthDownloads.activity().isEmpty());
    depthDownloads.setCatalogType(int(MapCatalog::Type::DepthContour));
    depthDownloads.download(QStringLiteral("Sea_2.obf.zip"));
    QTRY_VERIFY(depthDownloads.activity().isEmpty());
    QVERIFY2(depthDownloads.error().isEmpty(), qPrintable(depthDownloads.error()));
    QFile installed(depthDirectory.filePath(QStringLiteral("Sea.obf")));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), mapBytes);
    installed.close();
    QVERIFY(writeFile(depthArchive, QByteArrayLiteral("invalid archive")));
    depthDownloads.download(QStringLiteral("Sea_2.obf.zip"));
    QTRY_VERIFY(depthDownloads.activity().isEmpty());
    QVERIFY(!depthDownloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), mapBytes);
    installed.close();
    MapDownloads reopened(depthDirectory.path(), {}, {});
    reopened.setSettings(settings);
    reopened.setView(MapDownloads::LocalMaps);
    QCOMPARE(reopened.rowCount(), 1);
    QCOMPARE(reopened.data(reopened.index(0), reopened.roleNames().key("typeLabel")).toString(),
             MapCatalog::typeLabel(MapCatalog::Type::DepthContour));
    reopened.changeLocalMap(QStringLiteral("Sea.obf"), false, MapDownloads::Backup);
    QVERIFY2(reopened.error().isEmpty(), qPrintable(reopened.error()));
    QVERIFY(QFileInfo::exists(depthDirectory.filePath(QStringLiteral("backup/Sea.obf"))));
    reopened.changeLocalMap(QStringLiteral("Sea.obf"), true, MapDownloads::Restore);
    QVERIFY2(reopened.error().isEmpty(), qPrintable(reopened.error()));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), mapBytes);
    installed.close();
}

void MapDownloadsTest::parsesAndFiltersSpecializedMaps()
{
    const auto gzip = MapDownloadFixtures::specializedCatalog();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(QStringLiteral("Monaco_europe_2.srtm.obf.zip"));
    QVERIFY(writeFile(catalogPath, gzip));
    QVERIFY(writeFile(zipPath, archiveBytes("Monaco_europe_2.srtm.obf", mapBytes, false)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalogPath), QUrl::fromLocalFile(zipPath));
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.selectWikipedia();
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("fileName")).toString(),
             QStringLiteral("Monaco_europe.wiki.obf"));
    downloads.setCatalogType(int(MapCatalog::Type::Roads));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.setCatalogType(-1);
    QCOMPARE(downloads.catalogType(), int(MapCatalog::Type::Roads));
    downloads.setCatalogType(int(MapCatalog::Type::Depth));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("fileName")).toString(),
             QStringLiteral("Great_Lakes_contours.depth.obf"));
    downloads.setCatalogType(int(MapCatalog::Type::DepthContour));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.setCatalogType(int(MapCatalog::Type::Contours));
    QCOMPARE(downloads.rowCount(), 2);
    downloads.setFilter(QStringLiteral("meters"));
    QCOMPARE(downloads.rowCount(), 1);
    const auto archive = downloads.data(downloads.index(0), downloads.roleNames().key("archiveName")).toString();
    downloads.download(archive);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    const auto expected = QUrl::fromLocalFile(directory.filePath(QStringLiteral("Monaco_europe.srtm.obf")));
    QCOMPARE(downloads.installedMaps(), QList<QUrl>{expected});
    downloads.setCatalogType(int(MapCatalog::Type::Standard));
    downloads.setView(MapDownloads::LocalMaps);
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("localUrl")).toUrl(), expected);
}

namespace {
struct PluginSelection
{
    QTemporaryDir directory;
    QString maps;
    QByteArray first;
    QString replacementPath;
    MapCatalog::Entry entry;

    void prepare()
    {
        QVERIFY(directory.isValid());
        maps = directory.filePath(QStringLiteral("maps"));
        QVERIFY(QDir().mkpath(maps));
        first = QByteArray("<gpx version=\"1.1\" creator=\"first\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
        const QByteArray replacement("<gpx version=\"1.1\" creator=\"replacement\"><wpt lat=\"49\" lon=\"12\"/></gpx>");
        const auto firstPath = directory.filePath(QStringLiteral("first.gpx"));
        replacementPath = directory.filePath(QStringLiteral("replacement.gpx"));
        QVERIFY(writeFile(firstPath, first));
        QVERIFY(writeFile(replacementPath, replacement));
        entry.fileName = QStringLiteral("same.gpx");
        entry.title = QStringLiteral("First");
        entry.type = MapCatalog::Type::Gpx;
        entry.regionId = QStringLiteral("plugin:owner/region");
        entry.sourceUrl = QUrl::fromLocalFile(firstPath);
        entry.downloadSize = first.size();
        entry.installedSize = first.size();
    }
};
}

void MapDownloadsTest::rejectsReplacedPluginDuringConfirmation()
{
    PluginSelection selection;
    selection.prepare();
    if (QTest::currentTestFailed())
        return;
    for (const bool metered : {true, false}) {
        MapDownloads downloads(selection.maps);
        OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
        downloads.setMeteredConnectionProvider([metered] { return metered; });
        downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(selection.first.size() * 2); });
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {selection.entry}});
        QSignalSpy warning(&downloads, metered ? &MapDownloads::meteredDownloadConfirmationRequested
                                              : &MapDownloads::lowSpaceDownloadConfirmationRequested);
        downloads.download(selection.entry.fileName);
        QCOMPARE(warning.size(), 1);
        auto changed = selection.entry;
        changed.title = QStringLiteral("Replacement");
        changed.sourceUrl = QUrl::fromLocalFile(selection.replacementPath);
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {changed}});
        if (metered)
            downloads.confirmMeteredDownload(presentations.metered, true);
        else
            downloads.confirmLowSpaceDownload(presentations.lowSpace, true);
        QTest::qWait(100);
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(!QFile::exists(selection.directory.filePath(QStringLiteral("tracks/same.gpx"))));
        if (metered) {
            downloads.download(selection.entry.fileName);
            QCOMPARE(warning.size(), 2);
            downloads.confirmMeteredDownload(presentations.metered, false);
        }
    }
}

void MapDownloadsTest::rejectsRemovedPluginDuringConfirmation()
{
    PluginSelection selection;
    selection.prepare();
    if (QTest::currentTestFailed())
        return;
    // Removing the selected plugin's catalog while either confirmation is open
    // must invalidate the pending selection.
    for (const bool metered : {true, false}) {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QSignalSpy connections(&server, &QTcpServer::newConnection);
        auto removed = selection.entry;
        removed.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/track").arg(server.serverPort()));
        MapDownloads downloads(selection.maps);
        OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
        downloads.setMeteredConnectionProvider([metered] { return metered; });
        downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(selection.first.size() * 2); });
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {removed}});
        QSignalSpy warning(&downloads, metered ? &MapDownloads::meteredDownloadConfirmationRequested
                                              : &MapDownloads::lowSpaceDownloadConfirmationRequested);
        QSignalSpy transferFinished(&downloads, &MapDownloads::transferFinished);
        downloads.download(selection.entry.fileName);
        QCOMPARE(warning.size(), 1);
        downloads.setPluginCatalog(QStringLiteral("owner"), {});
        QVERIFY(downloads.itemDetails(selection.entry.fileName).isEmpty());
        if (metered)
            downloads.confirmMeteredDownload(presentations.metered, true);
        else
            downloads.confirmLowSpaceDownload(presentations.lowSpace, true);
        QTest::qWait(100);
        QVERIFY(connections.isEmpty());
        QVERIFY(transferFinished.isEmpty());
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(!QFile::exists(selection.directory.filePath(QStringLiteral("tracks/same.gpx"))));
        if (metered) {
            downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {removed}});
            downloads.download(selection.entry.fileName);
            QCOMPARE(warning.size(), 2);
            downloads.confirmMeteredDownload(presentations.metered, false);
        }
    }
}

void MapDownloadsTest::rejectsPluginChangedByMeteredProvider()
{
    PluginSelection selection;
    selection.prepare();
    if (QTest::currentTestFailed())
        return;
    MapDownloads downloads(selection.maps);
    downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {selection.entry}});
    downloads.setMeteredConnectionProvider([&] {
        auto changed = selection.entry;
        changed.sourceUrl = QUrl::fromLocalFile(selection.replacementPath);
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {changed}});
        return false;
    });
    downloads.download(selection.entry.fileName);
    QTest::qWait(100);
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(!QFile::exists(selection.directory.filePath(QStringLiteral("tracks/same.gpx"))));
}

void MapDownloadsTest::rejectsPluginChangedBySpaceProvider()
{
    PluginSelection selection;
    selection.prepare();
    if (QTest::currentTestFailed())
        return;
    for (const int changeAt : {1, 2}) {
        MapDownloads downloads(selection.maps);
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {selection.entry}});
        int calls = 0;
        downloads.setAvailableSpaceProvider([&](const QString &) {
            if (++calls == changeAt) {
                auto changed = selection.entry;
                changed.sourceUrl = QUrl::fromLocalFile(selection.replacementPath);
                downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {changed}});
            }
            return qint64(100 * 1024 * 1024);
        });
        downloads.download(selection.entry.fileName);
        QTest::qWait(100);
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(!QFile::exists(selection.directory.filePath(QStringLiteral("tracks/same.gpx"))));
    }
}

void MapDownloadsTest::rejectsReaddedPluginDuringConfirmation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray first("<gpx version=\"1.1\" creator=\"first\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
    const QByteArray replacement("<gpx version=\"1.1\" creator=\"replacement\"><wpt lat=\"49\" lon=\"12\"/></gpx>");
    const auto firstPath = directory.filePath(QStringLiteral("first.gpx"));
    const auto replacementPath = directory.filePath(QStringLiteral("replacement.gpx"));
    QVERIFY(writeFile(firstPath, first));
    QVERIFY(writeFile(replacementPath, replacement));
    MapCatalog::Entry entry;
    entry.fileName = QStringLiteral("same.gpx");
    entry.title = QStringLiteral("First");
    entry.type = MapCatalog::Type::Gpx;
    entry.regionId = QStringLiteral("plugin:owner/region");
    entry.sourceUrl = QUrl::fromLocalFile(firstPath);
    entry.downloadSize = first.size();
    entry.installedSize = first.size();
    for (const bool metered : {true, false}) {
        const auto root = directory.filePath(metered ? QStringLiteral("metered") : QStringLiteral("low-space"));
        const auto maps = root + QStringLiteral("/maps");
        QVERIFY(QDir().mkpath(maps));
        const auto installed = root + QStringLiteral("/tracks/same.gpx");
        bool lowSpace = true;
        MapDownloads downloads(maps);
        OfflineMapsTestFixtures::ConsentPresentations presentations(downloads);
        downloads.setMeteredConnectionProvider([metered] { return metered; });
        downloads.setAvailableSpaceProvider([&](const QString &) {
            return lowSpace ? qint64(first.size() * 2) : qint64(100 * 1024 * 1024);
        });
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
        QSignalSpy warning(&downloads, metered ? &MapDownloads::meteredDownloadConfirmationRequested
                                              : &MapDownloads::lowSpaceDownloadConfirmationRequested);
        QSignalSpy finished(&downloads, &MapDownloads::transferFinished);
        downloads.download(entry.catalogId());
        QCOMPARE(warning.size(), 1);
        downloads.setPluginCatalog(QStringLiteral("owner"), {});
        QVERIFY(downloads.itemDetails(entry.catalogId()).isEmpty());
        auto changed = entry;
        changed.title = QStringLiteral("Replacement");
        changed.sourceUrl = QUrl::fromLocalFile(replacementPath);
        changed.downloadSize = replacement.size();
        changed.installedSize = replacement.size();
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {changed}});
        QCOMPARE(downloads.itemDetails(entry.catalogId()).value(QStringLiteral("title")).toString(), changed.title);
        if (metered)
            downloads.confirmMeteredDownload(presentations.metered, true);
        else
            downloads.confirmLowSpaceDownload(presentations.lowSpace, true);
        QTest::qWait(100);
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(finished.isEmpty());
        QVERIFY(!QFile::exists(installed));

        // A new selection of the replacement is still usable.
        lowSpace = false;
        downloads.download(entry.catalogId());
        if (metered) {
            QCOMPARE(warning.size(), 2);
            downloads.confirmMeteredDownload(presentations.metered, true);
        }
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QVERIFY2(QFile::exists(installed), qPrintable(installed));
        QFile result(installed);
        QVERIFY(result.open(QIODevice::ReadOnly));
        QCOMPARE(result.readAll(), replacement);
    }
}
