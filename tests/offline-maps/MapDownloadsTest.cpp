#include <OsmAndCore/Utilities.h>

#include "offline-maps/MapDownloads.h"
#include "fixtures/MapDownloadFixtures.h"
#include "places/LinkedGpxArchive.h"

#include <QDateTime>
#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QImage>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSignalSpy>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QTimeZone>
#include <QUrlQuery>
#include <algorithm>
#include <gdal_priv.h>
#include <ogr_spatialref.h>

class MapDownloadsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void reportsMissingRegionBoundaries();
    void packagedRegionFallbackAndUpdates();
    void downloadsRegionBoundariesAndRetries();
    void matchesDownloadedMapBoundaries();
    void parsesOrdinaryMapEntries();
    void parsesNestedCatalogEntries();
    void showsCatalogItemDetails();
    void parsesAndFiltersSpecializedMaps();
    void managesStarCatalog();
    void managesFont();
    void managesRasterCatalog();
    void managesElevationCatalog();
    void managesGpxCatalog();
    void linkedGpxArchiveTransaction();
    void managesWeatherCatalog();
    void managesRecordedVoiceCatalog();
    void installsValidatedVoiceSnapshot();
    void managesTravelResources();
    void fileType_data();
    void fileType();
    void installsAndListsMap();
    void preservesExistingMapOnInvalidArchive();
    void preservesExistingMapWhenInstallationCancelled();
    void corruptUpdateLeavesInstalledMapUntouched();
    void checksStorageBeforeReplacingMap();
    void reportsDownloadStorageSummary();
    void warnsBeforeFirstTrackDownload();
    void checksFirstTrackDestinationAncestor();
    void firstTrackHardFailureAndPrecedence();
    void duplicateMapKeepBoth_data();
    void duplicateMapKeepBoth();
    void duplicateConsentClearedOnDecline_data();
    void duplicateConsentClearedOnDecline();
    void duplicateMapFailureSurvivesRestart_data();
    void duplicateMapFailureSurvivesRestart();
    void queuedUpdateStopsForNewCounterpart();
    void duplicateApprovalClearedWhenEntryDisappears();
    void rejectsChangedCatalogDuringDuplicateConfirmation();
    void warnsBeforeDownloadLeavesLittleSpace();
    void rejectsReplacedPluginDuringConfirmation();
    void rejectsReaddedPluginDuringConfirmation();
    void meteredDeclineResumesOneShotCheck();
    void retainsMultipleFailedDownloadsAcrossRestart();
    void migratesLegacyDownloadRecovery();
    void specializedResourcePreflightAndRetry();
    void failedPartialDownloadAndCancellation();
    void retriesNetworkFailureAfterRestart();
    void downloadsWithUnknownCatalogSizes();
    void identifiesAvailableUpdates_data();
    void identifiesAvailableUpdates();
    void matchingBackupSuppressesUpdate();
    void countsActiveNetworkCatalogUpdates();
    void countsAuxiliaryMapUpdatesInDrawer();
    void replacesMapAndClearsUpdate();
    void identifiesWikipediaArticleUpdate();
    void updatesAllRegionsDespiteOneFailedDownload();
    void updateAllPreflightsAggregateSpace();
    void updateAllWarnsWhenSpaceIsLow();
    void updateAllRejectsChangedDeferredBatch();
    void cancelUpdateLeavesInstalledMapUntouched();
    void managesLocalMapsAndRejectsConflicts();
    void retainsLocalConflictAcrossRestart();
    void managesLocalMapsInBatch();
    void groupsInstalledResources();
    void sortsLocalResourcesBySize();
    void preservesInstalledPluginSource();
    void rejectsAmbiguousManualDownload();
    void selectsLiveSeries();
    void installsLiveUpdateAndTracksBaseMap();
    void stopsLiveSeriesIfAnyPatchFails();
    void checksDueLiveMapsAfterRestart();
    void weeklyInitialScheduleSurvivesRestart();
    void manualWeeklyCheckPreservesPendingAlarm();
    void elapsedWeeklyRetryRunsAfterRestart();
    void delayedWeeklyAlarmKeepsAnchorAfterRestart();
    void delayedHourlyAlarmKeepsAnchorAfterRestart();
    void delayedDailyAlarmKeepsAnchorAfterRestart();
    void dailyFailureAndLegacyMigrationSurviveRestart();
    void upgradesLegacyWeeklySchedules();
    void weeklyMigrationRetriesSettingsWrite();
    void wifiPreferenceRetriesSettingsWrite();
    void nativeSettingsSharePendingWrites();
    void upgradesLegacyWeeklyMissingAlarm_data();
    void upgradesLegacyWeeklyMissingAlarm();
    void pausesAutomaticLiveUpdatesAcrossRestart();
    void aggregateLiveSpaceRejectsAndRetries();
    void wifiRestrictionRetriesPerRegionAndAllowsManualChecks();
    void wifiLossAfterLiveIndexStopsScheduledDownload();
    void cancelledLiveCheckIsRetried();
    void earlyLiveFailureAfterCancellationIsRetried();
    void navigatesCatalogRegions();
    void selectsWikipediaCoverageAndFallback();
    void selectsStandardCoverageAndFallback();
    void ranksWikipediaArticleCoverage();
};

void MapDownloadsTest::installsValidatedVoiceSnapshot()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.zip"));
    const auto target = directory.filePath(QStringLiteral("en_0.voice.zip"));
    const auto valid = archiveBytes({{"en_tts.js", "script"}, {"left.ogg", "audio"}});
    const auto invalid = archiveBytes({{"en_tts.js", "script"}, {"../escape.ogg", "audio"}});
    QVERIFY(writeFile(source, valid));
    MapCatalog::Entry entry;
    entry.type = MapCatalog::Type::Voice;
    entry.fileName = entry.archiveName = QStringLiteral("en_0.voice.zip");
    auto control = std::make_shared<MapCatalog::InstallControl>();
    bool called = false;
    control->validateStaged = [&](const QString &staged) {
        called = true;
        if (staged == source || !writeFile(source, invalid))
            return QStringLiteral("Could not replace the source");
        return QString();
    };
    const auto error = MapCatalog::installArchive(source, entry, directory.path(), control);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(called);
    QFile installed(target);
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), valid);
    installed.close();
    control = std::make_shared<MapCatalog::InstallControl>();
    QVERIFY(!MapCatalog::installArchive(source, entry, directory.path(), control).isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), valid);
    installed.close();
    QVERIFY(writeFile(source, valid));
    control = std::make_shared<MapCatalog::InstallControl>();
    control->validateStaged = [](const QString &) { return QStringLiteral("Rejected"); };
    QCOMPARE(MapCatalog::installArchive(source, entry, directory.path(), control), QStringLiteral("Rejected"));
    QVERIFY(!control->committed);
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), valid);
    installed.close();
    control = std::make_shared<MapCatalog::InstallControl>();
    control->validateStaged = [&control](const QString &) {
        control->cancel();
        return QString();
    };
    QVERIFY(!MapCatalog::installArchive(source, entry, directory.path(), control).isEmpty());
    QVERIFY(!control->committed);
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), valid);
}

void MapDownloadsTest::managesRecordedVoiceCatalog()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    const auto source = directory.filePath(QStringLiteral("voice.zip"));
    const auto name = QStringLiteral("en_0.voice.zip");
    const auto bytes = archiveBytes({{"en_tts.js", "function turn(){return 'left.ogg';}"},
                                     {"left.ogg", "audio"}, {".nomedia", ""}});
    QVERIFY(writeFile(index, archiveBytes("index.xml",
        "<osmand_regions><region type=\"voice\" name=\"en_0.voice.zip\"/></osmand_regions>", true)));
    QVERIFY(writeFile(source, bytes));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(index), QUrl::fromLocalFile(source));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.setCatalogType(int(MapCatalog::Type::Voice));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QFile installed(directory.filePath(name));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), bytes);
    installed.close();
    QVERIFY(writeFile(source, archiveBytes({{"en_tts.js", "x"}, {"../escape.ogg", "audio"}})));
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), bytes);
    installed.close();
    downloads.setView(MapDownloads::LocalMaps);
    QCOMPARE(downloads.rowCount(), 1);
    downloads.changeLocalMap(name, false, MapDownloads::Backup);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    downloads.changeLocalMap(name, true, MapDownloads::Restore);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
}

void MapDownloadsTest::managesWeatherCatalog()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    const auto source = directory.filePath(QStringLiteral("weather.zip"));
    const auto fixture = QFINDTESTDATA("../fixtures/weather.tifsqlite");
    QVERIFY(!fixture.isEmpty());
    QFile input(fixture);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto data = input.readAll();
    const auto name = QStringLiteral("Weather_Test_country.tifsqlite.zip");
    const auto xml = QByteArray("<osmand_regions><region type=\"weather\" name=\"Weather_Test_country.tifsqlite.zip\" timestamp=\"1800000000000\"/></osmand_regions>");
    QVERIFY(writeFile(catalog, archiveBytes("index.xml", xml, true)));
    QVERIFY(writeFile(source, archiveBytes("Weather_Test_country.tifsqlite", data, false)));
    const auto parsed = MapCatalog::readIndex(archiveBytes("index.xml", xml, true));
    QCOMPARE(parsed.entries.size(), 1);
    QCOMPARE(parsed.entries.first().fileName, QStringLiteral("Test_country.tifsqlite"));
    QCOMPARE(QUrlQuery(MapCatalog::downloadUrl(QUrl(QStringLiteral("https://example.test/download")),
                                               parsed.entries.first())).queryItemValue(QStringLiteral("weather")),
             QStringLiteral("yes"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        MapDownloads downloads(maps, QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(source));
        downloads.setSettings(settings);
        downloads.setRegions({});
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.setCatalogType(int(MapCatalog::Type::Weather));
        QCOMPARE(downloads.rowCount(), 1);
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QFile installed(QDir(maps).filePath(QStringLiteral("Test_country.tifsqlite")));
        QVERIFY(installed.open(QIODevice::ReadOnly));
        QCOMPARE(installed.readAll(), data);
        installed.close();
        QVERIFY(writeFile(source, archiveBytes("Weather_Test_country.tifsqlite", QByteArray("invalid"), false)));
        downloads.download(name);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(installed.open(QIODevice::ReadOnly));
        QCOMPARE(installed.readAll(), data);
    }
    MapDownloads restored(maps, QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(source));
    restored.setSettings(settings);
    restored.setView(MapDownloads::LocalMaps);
    QCOMPARE(restored.rowCount(), 1);
    restored.changeLocalMap(QStringLiteral("Test_country.tifsqlite"), false, MapDownloads::Backup);
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    restored.changeLocalMap(QStringLiteral("Test_country.tifsqlite"), true, MapDownloads::Restore);
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
}

void MapDownloadsTest::managesGpxCatalog()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    const auto source = directory.filePath(QStringLiteral("source.gpx"));
    const QByteArray good("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"><name>Test</name></wpt></gpx>");
    QVERIFY(writeFile(source, good));
    const auto xml = QByteArray("<osmand_regions><region type=\"gpx\" name=\"test.gpx\" timestamp=\"1800000000000\"/></osmand_regions>");
    QVERIFY(writeFile(catalog, archiveBytes("index.xml", xml, true)));
    const auto parsed = MapCatalog::readIndex(archiveBytes("index.xml", xml, true));
    QCOMPARE(parsed.entries.size(), 1);
    QCOMPARE(QUrlQuery(MapCatalog::downloadUrl(QUrl(QStringLiteral("https://example.test/download")),
                                               parsed.entries.first())).queryItemValue(QStringLiteral("gpx")),
             QStringLiteral("yes"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(maps, QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(source));
    downloads.setSettings(settings);
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.download(QStringLiteral("test.gpx"));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    const auto installed = directory.filePath(QStringLiteral("tracks/test.gpx"));
    QFile file(installed);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), good);
    file.close();
    QVERIFY(writeFile(source, QByteArray("<gpx>broken")));
    downloads.download(QStringLiteral("test.gpx"));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), good);
    file.close();
    const QByteArray edited("<gpx version=\"1.1\" creator=\"personal\"><wpt lat=\"49\" lon=\"12\"/></gpx>");
    QVERIFY(writeFile(installed, edited));
    QVERIFY(writeFile(source, good));
    downloads.download(QStringLiteral("test.gpx"));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), edited);
    file.close();
    QVERIFY(writeFile(installed, good));
    const auto markers = directory.filePath(QStringLiteral("markers.json"));
    const QByteArray linked("{\"markers\":[{\"trackFile\":\"test.gpx\"}],\"trackGroups\":{\"test.gpx\":[\"test\"]}}");
    QVERIFY(writeFile(markers, linked));
    downloads.changeLocalMap(QStringLiteral("test.gpx"), false, MapDownloads::Backup);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(!QFileInfo::exists(installed));
    MapDownloads linkedReopened(maps, QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(source));
    linkedReopened.changeLocalMap(QStringLiteral("test.gpx"), true, MapDownloads::Restore);
    QVERIFY2(linkedReopened.error().isEmpty(), qPrintable(linkedReopened.error()));
    QFile markerFile(markers);
    QVERIFY(markerFile.open(QIODevice::ReadOnly));
    const auto restoredMarkers = QJsonDocument::fromJson(markerFile.readAll()).object();
    QCOMPARE(restoredMarkers.value(QStringLiteral("markers")).toArray().size(), 1);
    QVERIFY(restoredMarkers.value(QStringLiteral("trackGroups")).toObject().contains(QStringLiteral("test.gpx")));
    markerFile.close();
    QVERIFY(QFile::remove(markers));
    QVERIFY(writeFile(markers, QByteArrayLiteral("{\"trackGroups\": []}")));
    downloads.changeLocalMap(QStringLiteral("test.gpx"), false, MapDownloads::Backup);
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(QFileInfo::exists(installed));
    QVERIFY(QFile::remove(markers));
    downloads.changeLocalMap(QStringLiteral("test.gpx"), false, MapDownloads::Backup);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(!QFileInfo::exists(installed));
    MapDownloads reopened(maps, QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(source));
    reopened.setSettings(settings);
    reopened.changeLocalMap(QStringLiteral("test.gpx"), true, MapDownloads::Restore);
    QVERIFY2(reopened.error().isEmpty(), qPrintable(reopened.error()));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), good);
    file.close();
    QSettings personal(directory.filePath(QStringLiteral("personal.ini")), QSettings::IniFormat);
    MapDownloads collision(maps, QUrl::fromLocalFile(catalog), QUrl::fromLocalFile(source));
    collision.setSettings(personal);
    collision.refresh();
    QTRY_VERIFY(collision.activity().isEmpty());
    collision.download(QStringLiteral("test.gpx"));
    QVERIFY(!collision.error().isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), good);
    file.close();
    const auto control = std::make_shared<MapCatalog::InstallControl>();
    control->protectTrack = true;
    QVERIFY(!MapCatalog::installArchive(source, parsed.entries.first(), QFileInfo(installed).absolutePath(), control).isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), good);
}

void MapDownloadsTest::initTestCase()
{
    const auto directory = QFile::encodeName(QCoreApplication::applicationDirPath() + QStringLiteral("/resources/proj"));
    const char *searchPaths[] = {directory.constData(), nullptr};
    OSRSetPROJSearchPaths(searchPaths);
}

void MapDownloadsTest::linkedGpxArchiveTransaction()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto store = directory.filePath(QStringLiteral("markers.json"));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("tracks"))));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("maps/backup"))));
    const auto active = directory.filePath(QStringLiteral("tracks/active.gpx"));
    const auto archived = directory.filePath(QStringLiteral("maps/backup/active.gpx"));
    const auto name = QStringLiteral("active.gpx");
    const QJsonObject marker{{QStringLiteral("trackFile"), name}, {QStringLiteral("id"), QStringLiteral("identity")},
                             {QStringLiteral("passed"), true}, {QStringLiteral("visitedAt"), 123}};
    const QJsonObject standalone{{QStringLiteral("id"), QStringLiteral("other")}};
    const QJsonObject initial{{QStringLiteral("markers"), QJsonArray{standalone, marker}},
                              {QStringLiteral("trackGroups"), QJsonObject{{name, QJsonArray{QStringLiteral("group")}}}}};
    QVERIFY(writeFile(active, "original"));
    QVERIFY(writeFile(store, QJsonDocument(initial).toJson()));
    QString error;
    QVERIFY(writeFile(archived, "collision"));
    QVERIFY(!LinkedGpxArchive::operate(store, name, active, archived, 0, &error));
    QJsonObject state;
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state, initial);
    QVERIFY(QFile::remove(archived));
    QVERIFY(LinkedGpxArchive::operate(store, name, active, archived, 0, &error));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state.value(QStringLiteral("markers")).toArray(), QJsonArray{standalone});
    QVERIFY(!state.value(QStringLiteral("trackGroups")).toObject().contains(name));
    QVERIFY(writeFile(active, "new download"));
    QVERIFY(!LinkedGpxArchive::operate(store, name, archived, active, 1, &error));
    QVERIFY(QFile::remove(active));
    QVERIFY(writeFile(archived, "changed"));
    QVERIFY(!LinkedGpxArchive::operate(store, name, archived, active, 1, &error));
    QVERIFY(writeFile(archived, "original"));
    QVERIFY(LinkedGpxArchive::operate(store, name, archived, active, 1, &error));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state.value(QStringLiteral("markers")).toArray(), (QJsonArray{standalone, marker}));
    QCOMPARE(state.value(QStringLiteral("trackGroups")).toObject(), initial.value(QStringLiteral("trackGroups")).toObject());
    QVERIFY(LinkedGpxArchive::operate(store, name, active, archived, 0, &error));
    QVERIFY(LinkedGpxArchive::operate(store, name, archived, {}, 2, &error));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QVERIFY(state.value(QStringLiteral("archivedTracks")).toObject().isEmpty());
    QVERIFY(writeFile(active, "new download"));
    QVERIFY(LinkedGpxArchive::operate(store, name, active, archived, 0, &error));
    QVERIFY(LinkedGpxArchive::operate(store, name, archived, active, 1, &error));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state.value(QStringLiteral("markers")).toArray(), QJsonArray{standalone});
    const auto journal = store + QStringLiteral(".gpx-journal");
    const QJsonObject before = state;
    auto after = before;
    after.insert(QStringLiteral("probe"), true);
    const auto writeJournal = [&] {
        return writeFile(journal, QJsonDocument(QJsonObject{
            {QStringLiteral("source"), active}, {QStringLiteral("destination"), archived},
            {QStringLiteral("hash"), QString::fromLatin1(LinkedGpxArchive::digest(active))},
            {QStringLiteral("before"), before}, {QStringLiteral("after"), after}}).toJson());
    };
    QVERIFY(writeJournal());
    QVERIFY(LinkedGpxArchive::recover(store));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state, before);
    QVERIFY(writeJournal());
    QVERIFY(QFile::rename(active, archived));
    QVERIFY(LinkedGpxArchive::recover(store));
    QVERIFY(LinkedGpxArchive::read(store, &state));
    QCOMPARE(state, after);
    QVERIFY(QFile::rename(archived, active));
    QVERIFY(writeFile(journal, "{broken"));
    QVERIFY(!LinkedGpxArchive::recover(store));
    QVERIFY(QFile::remove(journal));
}

void MapDownloadsTest::managesElevationCatalog()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    GDALAllRegister();
    const auto source = directory.filePath(QStringLiteral("source.bin"));
    auto *driver = GetGDALDriverManager()->GetDriverByName("GTiff");
    QVERIFY(driver);
    auto *dataset = driver->Create(QFile::encodeName(source).constData(), 4, 4, 1, GDT_Int16, nullptr);
    QVERIFY(dataset);
    OGRSpatialReference projection;
    QCOMPARE(projection.importFromEPSG(3857), OGRERR_NONE);
    char *wkt = nullptr;
    QCOMPARE(projection.exportToWkt(&wkt), OGRERR_NONE);
    QCOMPARE(dataset->SetProjection(wkt), CE_None);
    CPLFree(wkt);
    double transform[] = {0, 100, 0, 1000, 0, -100};
    QCOMPARE(dataset->SetGeoTransform(transform), CE_None);
    GDALClose(dataset);
    QFile input(source);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto bytes = input.readAll();
    input.close();
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(QDir(directory.path()).mkdir(QStringLiteral("server")));
    const auto archivePath = directory.filePath(QStringLiteral("server/North_Test.tif"));
    const auto xml = QByteArray("<osmand_regions><height type=\"geotiff\" name=\"North_Test.tif\" contentSize=\"")
        + QByteArray::number(bytes.size()) + "\" timestamp=\"1800000000000\" description=\"Elevation\"/></osmand_regions>";
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml", xml, true)));
    QVERIFY(writeFile(archivePath, bytes));
    const auto parsed = MapCatalog::readIndex(archiveBytes("index.xml", xml, true));
    QVERIFY2(parsed.error.isEmpty(), qPrintable(parsed.error));
    QCOMPARE(parsed.entries.size(), 1);
    QCOMPARE(parsed.entries.first().description, QStringLiteral("Elevation"));
    QCOMPARE(QUrlQuery(MapCatalog::downloadUrl(QUrl(QStringLiteral("https://example.test/download")),
                                              parsed.entries.first())).queryItemValue(QStringLiteral("heightmap")),
             QStringLiteral("yes"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    downloads.setSettings(settings);
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.setCatalogType(int(MapCatalog::Type::GeoTiff));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.download(QStringLiteral("North_Test.tif"));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    const auto installed = directory.filePath(QStringLiteral("North Test.tif"));
    QCOMPARE(downloads.installedElevationFiles(), QList<QUrl>{QUrl::fromLocalFile(installed)});
    QVERIFY(writeFile(archivePath, QByteArray(bytes.size(), 'x')));
    downloads.download(QStringLiteral("North_Test.tif"));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QFile existing(installed);
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), bytes);
    existing.close();
    MapDownloads afterFailure(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    afterFailure.setSettings(settings);
    afterFailure.setRegions({});
    afterFailure.refresh();
    QTRY_VERIFY(afterFailure.activity().isEmpty());
    QVERIFY2(afterFailure.error().isEmpty(), qPrintable(afterFailure.error()));
    QCOMPARE(afterFailure.installedElevationFiles(), QList<QUrl>{QUrl::fromLocalFile(installed)});
    QCOMPARE(afterFailure.updateCount(), 0);
    QVERIFY(writeFile(archivePath, bytes));
    afterFailure.download(QStringLiteral("North_Test.tif"));
    QTRY_VERIFY(afterFailure.activity().isEmpty());
    QVERIFY2(afterFailure.error().isEmpty(), qPrintable(afterFailure.error()));
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), bytes);
    existing.close();
    auto *wrongProjection = driver->Create(QFile::encodeName(archivePath).constData(), 4, 4, 1, GDT_Int16, nullptr);
    QVERIFY(wrongProjection);
    OGRSpatialReference geographic;
    QCOMPARE(geographic.importFromEPSG(4326), OGRERR_NONE);
    wkt = nullptr;
    QCOMPARE(geographic.exportToWkt(&wkt), OGRERR_NONE);
    QCOMPARE(wrongProjection->SetProjection(wkt), CE_None);
    CPLFree(wkt);
    QCOMPARE(wrongProjection->SetGeoTransform(transform), CE_None);
    GDALClose(wrongProjection);
    QVERIFY(!MapCatalog::validElevationFile(archivePath));
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), bytes);
    existing.close();
    downloads.changeLocalMap(QStringLiteral("North Test.tif"), false, MapDownloads::Backup);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(downloads.installedElevationFiles().isEmpty());
    downloads.changeLocalMap(QStringLiteral("North Test.tif"), true, MapDownloads::Restore);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    MapDownloads reopened(directory.path(), {}, {});
    reopened.setSettings(settings);
    QCOMPARE(reopened.installedElevationFiles(), QList<QUrl>{QUrl::fromLocalFile(installed)});
}

void MapDownloadsTest::managesRasterCatalog()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.db"));
    QImage tile(256, 256, QImage::Format_ARGB32);
    tile.fill(Qt::blue);
    QByteArray image;
    QBuffer buffer(&image);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(tile.save(&buffer, "PNG"));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("raster-fixture"));
        db.setDatabaseName(source);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE tiles (x INTEGER, y INTEGER, z INTEGER, image BLOB)")));
        query.prepare(QStringLiteral("INSERT INTO tiles VALUES (0,0,17,?)"));
        query.addBindValue(image);
        QVERIFY(query.exec());
    }
    QSqlDatabase::removeDatabase(QStringLiteral("raster-fixture"));
    QFile file(source);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto bytes = file.readAll();
    file.close();
    const auto feed = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(feed, archiveBytes("index.xml",
        "<osmand_regions><region type=\"hillshade\" name=\"terrain.sqlitedb\" timestamp=\"1700000000000\"/>"
        "<region type=\"slope\" name=\"slope.sqlitedb\"/><region type=\"sqlite\" name=\"tiles.sqlitedb\"/>"
        "<region type=\"map\" name=\"generic.sqlitedb\"/><region type=\"slope\" name=\"../bad.sqlitedb\"/>"
        "</osmand_regions>", true)));
    QFile catalog(feed);
    QVERIFY(catalog.open(QIODevice::ReadOnly));
    const auto index = MapCatalog::readIndex(catalog.readAll());
    QCOMPARE(index.entries.size(), 4);
    const auto entry = *std::find_if(index.entries.cbegin(), index.entries.cend(), [](const auto &item) {
        return item.type == MapCatalog::Type::Hillshade;
    });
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
    QCOMPARE(browser.installedRasterSources().size(), 1);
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

void MapDownloadsTest::managesFont()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(QStringLiteral("/usr/share/fonts/urw-base35/URWBookman-Light.otf"));
    if (!source.open(QIODevice::ReadOnly))
        QSKIP("A local OpenType fixture is required");
    const auto bytes = source.readAll();
    const auto archive = directory.filePath(QStringLiteral("font.otf.zip"));
    QVERIFY(writeFile(archive, archiveBytes("font.otf", bytes, false)));
    const auto index = MapCatalog::readIndex(archiveBytes("index.xml",
        "<osmand_regions><region type=\"fonts\" name=\"font.otf.zip\" timestamp=\"1700000000000\"/>"
        "<region type=\"fonts\" name=\"font.variant.otf.zip\"/>"
        "<region type=\"fonts\" name=\"../bad.otf.zip\"/></osmand_regions>", true));
    QVERIFY(index.error.isEmpty());
    QCOMPARE(index.entries.size(), 2);
    QCOMPARE(index.entries.last().fileName, QStringLiteral("font.variant.otf"));
    const auto entry = index.entries.first();
    QCOMPARE(entry.type, MapCatalog::Type::Font);
    QCOMPARE(QUrlQuery(MapCatalog::downloadUrl(QUrl(QStringLiteral("https://example.test/download")), entry))
                 .queryItemValue(QStringLiteral("fonts")), QStringLiteral("yes"));
    const auto feed = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(feed, archiveBytes("index.xml",
        "<osmand_regions><region type=\"fonts\" name=\"font.otf.zip\" timestamp=\"1700000000000\"/></osmand_regions>", true)));
    MapDownloads browser(directory.path(), QUrl::fromLocalFile(feed), QUrl::fromLocalFile(archive));
    browser.refresh();
    QTRY_VERIFY(browser.activity().isEmpty());
    browser.setCatalogType(int(MapCatalog::Type::Font));
    QCOMPARE(browser.rowCount(), 1);
    browser.download(entry.archiveName);
    QTRY_VERIFY(browser.activity().isEmpty());
    QVERIFY2(browser.error().isEmpty(), qPrintable(browser.error()));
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
    QVERIFY(writeFile(archive, archiveBytes("font.otf", "invalid", false)));
    QVERIFY(!MapCatalog::installArchive(archive, entry, directory.path()).isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), bytes);
    installed.close();
    MapDownloads local(directory.path());
    local.setView(MapDownloads::LocalMaps);
    QCOMPARE(local.rowCount(), 1);
    QVERIFY(local.installedMaps().isEmpty());
    local.changeLocalMap(entry.fileName, false, MapDownloads::Backup);
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("backup/") + entry.fileName)));
    local.changeLocalMap(entry.fileName, true, MapDownloads::Restore);
    QVERIFY(QFileInfo::exists(directory.filePath(entry.fileName)));
    local.changeLocalMap(entry.fileName, false, MapDownloads::Delete);
    QVERIFY(!QFileInfo::exists(directory.filePath(entry.fileName)));
}

void MapDownloadsTest::managesStarCatalog()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.sqlite"));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("star-fixture"));
        db.setDatabaseName(source);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE Objects (name TEXT, ra REAL, dec REAL, mag REAL, type TEXT)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO Objects VALUES ('Sirius', 6.75, -16.7, -1.4, 'star')")));
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("star-fixture"));
    QFile file(source);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto bytes = file.readAll();
    const auto archive = directory.filePath(QStringLiteral("stars.stardb.gz"));
    QVERIFY(writeFile(archive, archiveBytes("stars.stardb", bytes, true)));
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
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Parent.wiki.obf")), "installed"));
    downloads.selectWikipediaAt(QPointF(2.0, 48.0), {});
    QCOMPARE(downloads.data(downloads.index(0), role).toString(), QStringLiteral("Parent.wiki.obf"));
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
    const auto old = qgetenv("OSMLIN_REGIONS_FILE");
    const bool wasSet = qEnvironmentVariableIsSet("OSMLIN_REGIONS_FILE");
    const auto restore = qScopeGuard([&] {
        if (wasSet) qputenv("OSMLIN_REGIONS_FILE", old);
        else qunsetenv("OSMLIN_REGIONS_FILE");
    });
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
    const auto oldValue = qgetenv("OSMLIN_REGIONS_FILE");
    const bool wasSet = qEnvironmentVariableIsSet("OSMLIN_REGIONS_FILE");
    const auto path = directory.filePath(QStringLiteral("regions.ocbf"));
    qputenv("OSMLIN_REGIONS_FILE", path.toUtf8());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QByteArray response = "invalid";
    bool fail = true;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            socket->readAll();
            if (fail)
                socket->write("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            else
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(response.size())
                              + "\r\nConnection: close\r\n\r\n" + response);
            socket->disconnectFromHost();
        });
    });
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
    {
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
    if (wasSet)
        qputenv("OSMLIN_REGIONS_FILE", oldValue);
    else
        qunsetenv("OSMLIN_REGIONS_FILE");
}

void MapDownloadsTest::reportsMissingRegionBoundaries()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto oldValue = qgetenv("OSMLIN_REGIONS_FILE");
    const bool wasSet = qEnvironmentVariableIsSet("OSMLIN_REGIONS_FILE");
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
    if (wasSet)
        qputenv("OSMLIN_REGIONS_FILE", oldValue);
    else
        qunsetenv("OSMLIN_REGIONS_FILE");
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

    QSignalSpy changed(&downloads, &MapDownloads::downloadedRegionsChanged);
    downloads.changeLocalMap(name, false, MapDownloads::Backup);
    QCOMPARE(changed.size(), 1);
    const auto backedUp = downloads.downloadedRegions();
    QCOMPARE(backedUp.size(), 1);
    QCOMPARE(backedUp.first().state, MapDownloads::DownloadedRegion::BackedUp);
    QCOMPARE(backedUp.first().boundaries, regions.first().boundaries);
}

void MapDownloadsTest::navigatesCatalogRegions()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"France_europe_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Brittany_france_europe_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Unknown_2.obf.zip\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(path));
    const QList<MapDownloads::Region> regions{
        {QStringLiteral("europe"), {}, QStringLiteral("Europe"), {}},
        {QStringLiteral("france"), QStringLiteral("europe"), QStringLiteral("France"), QStringLiteral("France_europe")},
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
    const QStringList pathToFrance{QStringLiteral("europe"), QStringLiteral("france")};
    QVERIFY(downloads.restoreBrowsePath(pathToFrance));
    QCOMPARE(downloads.browsePath(), pathToFrance);
    QCOMPARE(downloads.regionTitle(), QStringLiteral("France"));
    QCOMPARE(regionsChanged.size(), 1);
    QCOMPARE(modelReset.size(), 1);
    QVERIFY(!downloads.restoreBrowsePath({QStringLiteral("europe"), QStringLiteral("missing")}));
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

void MapDownloadsTest::managesLocalMapsInBatch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("One.obf")), "one"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("Two.obf")), "two"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("Three.obf")), "three"));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("backup"))));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("backup/Two.obf")), "existing"));
    MapDownloads downloads(directory.path());
    const QSignalSpy resets(&downloads, &MapDownloads::modelReset);
    const QSignalSpy removed(&downloads, &MapDownloads::mapRemoved);
    const auto item = [](const QString &name, bool backedUp) {
        return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("backedUp"), backedUp}};
    };
    const QVariantList maps{item(QStringLiteral("One.obf"), false),
                            item(QStringLiteral("Two.obf"), false),
                            item(QStringLiteral("Three.obf"), false),
                            item(QStringLiteral("../Escape.obf"), false)};
    auto result = downloads.changeLocalMaps(maps, MapDownloads::Backup);
    QCOMPARE(result.value(QStringLiteral("succeeded")).toList().size(), 2);
    QCOMPARE(resets.size(), 1);
    QCOMPARE(removed.size(), 2);
    const auto failures = result.value(QStringLiteral("failures")).toList();
    QCOMPARE(failures.size(), 2);
    QCOMPARE(failures.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Two.obf"));
    QVERIFY(!failures.first().toMap().value(QStringLiteral("error")).toString().isEmpty());
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("backup/One.obf"))));
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("Two.obf"))));
    result = downloads.changeLocalMaps({item(QStringLiteral("One.obf"), true)}, MapDownloads::Restore);
    QCOMPARE(result.value(QStringLiteral("succeeded")).toList().size(), 1);
    result = downloads.changeLocalMaps({item(QStringLiteral("One.obf"), false)}, MapDownloads::Delete);
    QCOMPARE(result.value(QStringLiteral("succeeded")).toList().size(), 1);
    QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("One.obf"))));
}

void MapDownloadsTest::sortsLocalResourcesBySize()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("maps/backup")));
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("tracks")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("maps/A.obf")), "a"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("maps/B.obf")), "123456"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("maps/C.obf")), "123456"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("maps/D.road.obf")), "123456789"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("maps/backup/E.obf")), "1234567890"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("tracks/A.gpx")), "a"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("tracks/B.gpx")), "1234"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
    downloads.setSettings(settings);
    QCOMPARE(downloads.localSort(), MapDownloads::Name);
    downloads.setView(MapDownloads::LocalMaps);
    const int role = downloads.roleNames().key("fileName");
    QVERIFY(role >= 0);
    const auto names = [&downloads, role] {
        QStringList result;
        for (int i = 0; i < downloads.rowCount(); ++i)
            result.append(downloads.data(downloads.index(i), role).toString());
        return result;
    };
    QCOMPARE(names(), (QStringList{"A.obf", "B.obf", "C.obf", "D.road.obf", "A.gpx", "B.gpx", "E.obf"}));
    downloads.setLocalSort(MapDownloads::LargestFirst);
    QCOMPARE(names(), (QStringList{"B.obf", "C.obf", "A.obf", "D.road.obf", "B.gpx", "A.gpx", "E.obf"}));
    const int sizeRole = downloads.roleNames().key("localSizeLabel");
    QCOMPARE(downloads.data(downloads.index(0), sizeRole).toString(), QLocale().formattedDataSize(6));
    MapDownloads reopened(directory.filePath(QStringLiteral("maps")));
    reopened.setSettings(settings);
    QCOMPARE(reopened.localSort(), MapDownloads::LargestFirst);
    reopened.setView(MapDownloads::LocalMaps);
    QCOMPARE(reopened.data(reopened.index(0), role).toString(), QStringLiteral("B.obf"));
    downloads.setLocalSort(MapDownloads::NameDescending);
    QCOMPARE(names(), (QStringList{"C.obf", "B.obf", "A.obf", "D.road.obf", "B.gpx", "A.gpx", "E.obf"}));
    MapDownloads reverseReopened(directory.filePath(QStringLiteral("maps")));
    reverseReopened.setSettings(settings);
    QCOMPARE(reverseReopened.localSort(), MapDownloads::NameDescending);
    reverseReopened.setView(MapDownloads::LocalMaps);
    QCOMPARE(reverseReopened.data(reverseReopened.index(0), role).toString(), QStringLiteral("C.obf"));
    downloads.setLocalSort(static_cast<MapDownloads::LocalSort>(999));
    QCOMPARE(downloads.localSort(), MapDownloads::NameDescending);
    settings.setValue(QStringLiteral("downloads/localSort"), QStringLiteral("invalid"));
    MapDownloads invalid(directory.filePath(QStringLiteral("maps")));
    invalid.setSettings(settings);
    QCOMPARE(invalid.localSort(), MapDownloads::Name);
    settings.setValue(QStringLiteral("downloads/localSort"), 999);
    invalid.setSettings(settings);
    QCOMPARE(invalid.localSort(), MapDownloads::Name);
}

void MapDownloadsTest::groupsInstalledResources()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("backup")));
    for (const auto &name : {"Z.obf", "A.road.obf", "B.srtm.obf", "C.wiki.obf",
                             "D.travel.obf", "E.depth.obf", "backup/F.obf"})
        QVERIFY(writeFile(directory.filePath(QString::fromLatin1(name)), "fixture"));
    MapDownloads downloads(directory.path());
    downloads.setView(MapDownloads::LocalMaps);
    const int role = downloads.roleNames().key("localGroup");
    QStringList groups;
    for (int i = 0; i < downloads.rowCount(); ++i)
        groups.append(downloads.data(downloads.index(i), role).toString());
    QCOMPARE(groups, (QStringList{QStringLiteral("Installed · Standard maps"),
                                  QStringLiteral("Installed · Roads only"),
                                  QStringLiteral("Installed · Terrain"),
                                  QStringLiteral("Installed · Nautical maps"),
                                  QStringLiteral("Installed · Wikipedia and travel maps"),
                                  QStringLiteral("Installed · Wikipedia and travel maps"),
                                  QStringLiteral("Backed up · Standard maps")}));
}

void MapDownloadsTest::rejectsAmbiguousManualDownload()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
    const auto source = directory.filePath(QStringLiteral("source.gpx"));
    QVERIFY(writeFile(source, gpx));
    const auto id = QStringLiteral("shared.gpx");
    MapCatalog::Entry entry;
    entry.title = QStringLiteral("First");
    entry.fileName = id;
    entry.type = MapCatalog::Type::Gpx;
    entry.regionId = QStringLiteral("plugin:first/region");
    entry.sourceUrl = QUrl::fromLocalFile(source);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const QStringList recovery{id, QStringLiteral("other.gpx")};
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), recovery);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setPluginCatalog(QStringLiteral("first"), {{}, {entry}});
    QCOMPARE(downloads.itemDetails(id).value(QStringLiteral("title")).toString(), entry.title);
    auto other = entry;
    other.title = QStringLiteral("Second");
    other.regionId = QStringLiteral("plugin:second/region");
    downloads.setPluginCatalog(QStringLiteral("second"), {{}, {other}});
    QVERIFY(downloads.itemDetails(id).isEmpty());
    downloads.download(id);
    QVERIFY(downloads.error().contains(QStringLiteral("multiple catalog items")));
    QVERIFY(downloads.activity().isEmpty());
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), recovery);
    QVERIFY(!downloads.retryRecoverableDownload());
    QCOMPARE(downloads.recoverableDownload(), id);
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), recovery);
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("tracks/") + id)));
    downloads.setPluginCatalog(QStringLiteral("first"), {});
    QCOMPARE(downloads.itemDetails(id).value(QStringLiteral("title")).toString(), other.title);
    downloads.setPluginCatalog(QStringLiteral("first"), {{}, {entry}});
    QVERIFY(downloads.itemDetails(id).isEmpty());
    downloads.setPluginCatalog(QStringLiteral("second"), {});
    QCOMPARE(downloads.itemDetails(id).value(QStringLiteral("title")).toString(), entry.title);
    // Two entries from the same owner are just as ambiguous as two owners.
    auto sameOwner = other;
    sameOwner.regionId = entry.regionId;
    downloads.setPluginCatalog(QStringLiteral("first"), {{}, {entry, sameOwner}});
    QVERIFY(downloads.itemDetails(id).isEmpty());
    downloads.setPluginCatalog(QStringLiteral("first"), {{}, {entry}});
    QCOMPARE(downloads.itemDetails(id).value(QStringLiteral("title")).toString(), entry.title);
    downloads.download(id);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("tracks/") + id));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), gpx);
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

namespace {
using namespace MapDownloadFixtures;

bool blockWeeklySettingsWrites = false;
int rejectedWeeklySettingsWrites = 0;
int acceptedWeeklySettingsWrites = 0;

bool readWeeklySettings(QIODevice &device, QSettings::SettingsMap &map)
{
    QDataStream stream(&device);
    stream >> map;
    return stream.status() == QDataStream::Ok;
}

bool writeWeeklySettings(QIODevice &device, const QSettings::SettingsMap &map)
{
    if (blockWeeklySettingsWrites
        && map.value(QStringLiteral("liveUpdates/monaco_europe/weeklyScheduleGeneration")).toInt() == 1) {
        ++rejectedWeeklySettingsWrites;
        return false;
    }
    QDataStream stream(&device);
    stream << map;
    if (stream.status() != QDataStream::Ok)
        return false;
    ++acceptedWeeklySettingsWrites;
    return true;
}

const auto archiveName = QStringLiteral("Monaco_europe_2.obf.zip");
const auto fileName = QStringLiteral("Monaco_europe.obf");
constexpr qint64 mapTimestamp = 1704067200000;
QByteArray mapWithDate(qint64 timestamp)
{
    // Matching version and versionConfirm wrap the OBF header.
    return QByteArray::fromHex("0802") + obfDateField(timestamp) + QByteArray::fromHex("800202");
}
const QByteArray mapBytes = mapWithDate(mapTimestamp);

QByteArray catalog(qsizetype zipSize = 100, qint64 timestamp = mapTimestamp,
                   qsizetype contentSize = mapBytes.size())
{
    return archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\">"
        "<region type=\"map\" name=\"Monaco_europe_2.obf.zip\" description=\"Map &amp; guide\" contentSize=\""
        + QByteArray::number(contentSize) + "\" containerSize=\"" + QByteArray::number(zipSize)
        + "\" timestamp=\"" + QByteArray::number(timestamp) + "\"/>"
        "<region type=\"map\" name=\"Hidden_2.obf.zip\" isHidden=\"true\"/>"
        "<region type=\"srtmmap\" name=\"Terrain_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Old_1.obf.zip\"/>"
        "<region type=\"map\" name=\"../Escape_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/>"
        "</osmand_regions>", true);
}
}

void MapDownloadsTest::duplicateMapKeepBoth_data()
{
    QTest::addColumn<bool>("downloadRoad");
    QTest::newRow("standard-over-roads") << false;
    QTest::newRow("roads-over-standard") << true;
}

void MapDownloadsTest::duplicateMapKeepBoth()
{
    QFETCH(bool, downloadRoad);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto targetArchive = downloadRoad ? QStringLiteral("Monaco_europe_2.road.obf.zip")
                                            : QStringLiteral("Monaco_europe_2.obf.zip");
    const auto targetFile = downloadRoad ? QStringLiteral("Monaco_europe.road.obf")
                                         : QStringLiteral("Monaco_europe.obf");
    const auto oldFile = downloadRoad ? QStringLiteral("Monaco_europe.obf")
                                      : QStringLiteral("Monaco_europe.road.obf");
    const auto zip = archiveBytes(downloadRoad ? "Monaco_europe_2.road.obf" : "Monaco_europe_2.obf", mapBytes, false);
    const auto index = archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/>"
        "<region type=\"road_map\" name=\"Monaco_europe_2.road.obf.zip\"/></osmand_regions>", true);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(targetArchive);
    QVERIFY(writeFile(indexPath, index));
    QVERIFY(writeFile(archivePath, zip));
    QVERIFY(writeFile(directory.filePath(oldFile), "original"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    downloads.setSettings(settings);
    QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    const auto queueBefore = settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList();
    downloads.download(targetArchive);
    QCOMPARE(warning.size(), 1);
    downloads.download(targetArchive);
    QCOMPARE(warning.size(), 1);
    downloads.confirmDuplicateMap(false);
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), queueBefore);
    QVERIFY(!QFile::exists(directory.filePath(targetFile)));
    {
        QFile old(directory.filePath(oldFile));
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("original"));
    }
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), QStringList{targetArchive});
    QVERIFY(downloads.retryRecoverableDownload());
    QCOMPARE(warning.size(), 2);
    downloads.confirmDuplicateMap(true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(QFile::exists(directory.filePath(targetFile)));
    QFile old(directory.filePath(oldFile));
    QVERIFY(old.open(QIODevice::ReadOnly));
    QCOMPARE(old.readAll(), QByteArray("original"));
    old.close();
    QVERIFY(QFile::remove(directory.filePath(targetFile)));
    QVERIFY(QFile::remove(directory.filePath(oldFile)));
    downloads.download(targetArchive);
    QCOMPARE(warning.size(), 2);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(QFile::exists(directory.filePath(targetFile)));
}

void MapDownloadsTest::duplicateConsentClearedOnDecline_data()
{
    QTest::addColumn<bool>("downloadRoad");
    QTest::addColumn<bool>("metered");
    QTest::newRow("standard-metered") << false << true;
    QTest::newRow("roads-metered") << true << true;
    QTest::newRow("standard-low-space") << false << false;
    QTest::newRow("roads-low-space") << true << false;
}

void MapDownloadsTest::duplicateConsentClearedOnDecline()
{
    QFETCH(bool, downloadRoad);
    QFETCH(bool, metered);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto target = downloadRoad ? QStringLiteral("Monaco_europe_2.road.obf.zip")
                                     : QStringLiteral("Monaco_europe_2.obf.zip");
    const auto targetFile = downloadRoad ? QStringLiteral("Monaco_europe.road.obf")
                                         : QStringLiteral("Monaco_europe.obf");
    const auto oldFile = downloadRoad ? QStringLiteral("Monaco_europe.obf")
                                      : QStringLiteral("Monaco_europe.road.obf");
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(QStringLiteral("map.zip"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" contentSize=\"100\" containerSize=\"100\"/>"
        "<region type=\"road_map\" name=\"Monaco_europe_2.road.obf.zip\" contentSize=\"100\" containerSize=\"100\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archivePath, archiveBytes(downloadRoad ? "Monaco_europe_2.road.obf" : "Monaco_europe_2.obf",
                                                mapBytes, false)));
    QVERIFY(writeFile(directory.filePath(oldFile), "original"));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    downloads.setMeteredConnectionProvider([metered] { return metered; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(1024 * 1024); });
    QSignalSpy duplicate(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    QSignalSpy warning(&downloads, metered ? &MapDownloads::meteredDownloadConfirmationRequested
                                           : &MapDownloads::lowSpaceDownloadConfirmationRequested);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.download(target);
    QCOMPARE(duplicate.size(), 1);
    downloads.confirmDuplicateMap(true);
    QCOMPARE(warning.size(), 1);
    if (metered)
        downloads.confirmMeteredDownload(false);
    else
        downloads.confirmLowSpaceDownload(false);
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(!QFile::exists(directory.filePath(targetFile)));
    QFile old(directory.filePath(oldFile));
    QVERIFY(old.open(QIODevice::ReadOnly));
    QCOMPARE(old.readAll(), QByteArray("original"));
    downloads.download(target);
    QCOMPARE(duplicate.size(), 2);
    downloads.confirmDuplicateMap(false);
    QCOMPARE(warning.size(), 1);
    QVERIFY(!QFile::exists(directory.filePath(targetFile)));
}

void MapDownloadsTest::duplicateMapFailureSurvivesRestart_data()
{
    QTest::addColumn<bool>("downloadRoad");
    QTest::newRow("standard-over-roads") << false;
    QTest::newRow("roads-over-standard") << true;
}

void MapDownloadsTest::duplicateMapFailureSurvivesRestart()
{
    QFETCH(bool, downloadRoad);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(QStringLiteral("broken.zip"));
    const auto oldPath = directory.filePath(downloadRoad ? QStringLiteral("Monaco_europe.obf")
                                                        : QStringLiteral("Monaco_europe.road.obf"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto target = downloadRoad ? QStringLiteral("Monaco_europe_2.road.obf.zip")
                                     : QStringLiteral("Monaco_europe_2.obf.zip");
    const auto targetFile = downloadRoad ? QStringLiteral("Monaco_europe.road.obf")
                                         : QStringLiteral("Monaco_europe.obf");
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\"><region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/>"
        "<region type=\"road_map\" name=\"Monaco_europe_2.road.obf.zip\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archivePath, "invalid archive"));
    QVERIFY(writeFile(oldPath, "original"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
        downloads.setSettings(settings);
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
        downloads.download(target);
        QCOMPARE(warning.size(), 1);
        downloads.confirmDuplicateMap(true);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(!QFile::exists(directory.filePath(targetFile)));
        QFile old(oldPath);
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("original"));
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        QFile old(oldPath);
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("original"));
        QVERIFY(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList().contains(target));
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
        QVERIFY(downloads.retryRecoverableDownload());
        QCOMPARE(warning.size(), 1);
        downloads.confirmDuplicateMap(false);
    }
}

void MapDownloadsTest::rejectsChangedCatalogDuringDuplicateConfirmation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(archiveName);
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(indexPath, catalog(zip.size())));
    QVERIFY(writeFile(archivePath, zip));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.road.obf")), "counterpart"));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 1);
    MapCatalog::Entry plugin;
    plugin.fileName = QStringLiteral("unrelated.gpx");
    plugin.regionId = QStringLiteral("plugin:other/region");
    plugin.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("other.gpx")));
    plugin.type = MapCatalog::Type::Gpx;
    downloads.setPluginCatalog(QStringLiteral("other"), {{}, {plugin}});
    downloads.confirmDuplicateMap(true);
    QVERIFY(downloads.error().contains(QStringLiteral("catalog changed")));
    QVERIFY(!QFile::exists(directory.filePath(fileName)));
}

void MapDownloadsTest::duplicateApprovalClearedWhenEntryDisappears()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(archiveName);
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(indexPath, catalog(zip.size())));
    QVERIFY(writeFile(archivePath, zip));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.road.obf")), "counterpart"));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    downloads.setMeteredConnectionProvider([] { return true; });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QSignalSpy warning(&downloads, &MapDownloads::duplicateMapConfirmationRequested);
    QSignalSpy metered(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 1);
    downloads.confirmDuplicateMap(true);
    QCOMPARE(metered.size(), 1);
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><region type=\"map\" name=\"Other_2.obf.zip\"/></osmand_regions>", true)));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(downloads.rowCount(), 1);
    downloads.confirmMeteredDownload(true);
    QVERIFY(!QFile::exists(directory.filePath(fileName)));
    QVERIFY(writeFile(indexPath, catalog(zip.size())));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 2);
    downloads.confirmDuplicateMap(true);
    QCOMPARE(metered.size(), 2);
    downloads.confirmMeteredDownload(true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(QFile::exists(directory.filePath(fileName)));
}

void MapDownloadsTest::queuedUpdateStopsForNewCounterpart()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(QStringLiteral("first.zip"));
    const auto first = directory.filePath(QStringLiteral("First.obf"));
    const auto second = directory.filePath(QStringLiteral("Second.obf"));
    const auto counterpart = directory.filePath(QStringLiteral("Second.road.obf"));
    const auto third = directory.filePath(QStringLiteral("Third.obf"));
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("backup"))));
    QVERIFY(writeFile(first, oldMap));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("backup/Second.obf")), oldMap));
    QVERIFY(writeFile(third, oldMap));
    const auto zip = archiveBytes("First_2.obf", mapBytes, false);
    QVERIFY(writeFile(zipPath, zip));
    const auto region = [](const QByteArray &name) {
        return "<region type=\"map\" name=\"" + name + "\" timestamp=\""
            + QByteArray::number(mapTimestamp) + "\"/>";
    };
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions>" + region("First_2.obf.zip") + region("Second_2.obf.zip")
        + region("Third_2.obf.zip") + "</osmand_regions>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const QStringList recoveryQueue{QStringLiteral("unrelated-retry")};
    settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), recoveryQueue);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
    downloads.setSettings(settings);
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(100 * 1024 * 1024); });
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    bool counterpartWritten = false;
    connect(&downloads, &MapDownloads::mapInstalled, &downloads, [&](const QUrl &path) {
        if (path == QUrl::fromLocalFile(first))
            counterpartWritten = writeFile(counterpart, "new counterpart");
    });
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 3);
    QVERIFY(!QFile::exists(counterpart));
    downloads.updateAll();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(counterpartWritten);
    QCOMPARE(installed.size(), 1);
    QVERIFY(downloads.error().contains(QStringLiteral("counterpart map is installed")));
    QVERIFY(!QFile::exists(second));
    QFile existing(counterpart);
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("new counterpart"));
    QFile untouched(third);
    QVERIFY(untouched.open(QIODevice::ReadOnly));
    QCOMPARE(untouched.readAll(), oldMap);
    QCOMPARE(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList(), recoveryQueue);
    QCOMPARE(downloads.updateCount(), 2);
}

void MapDownloadsTest::parsesNestedCatalogEntries()
{
    using namespace MapDownloadFixtures;
    const auto xml = QByteArray("<osmand_regions><group name=\"Europe\"><region type=\"map\" "
        "name=\"France_2.obf.zip\" description=\"France map\" timestamp=\"1704067200000\"/>"
        "<group><region type=\"road_map\" name=\"France_2.road.obf.zip\"/></group>"
        "</group><region type=\"map\" name=\"Germany_2.obf.zip\"/>"
        "<region type=\"deleted_map\" name=\"Historic_2.road.obf.zip\"/>"
        "<region type=\"deleted_map\" name=\"Invalid_2.wiki.obf.zip\"/></osmand_regions>");
    const auto index = MapCatalog::readIndex(archiveBytes("index.xml", xml, true));
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 4);
    const auto france = std::find_if(index.entries.cbegin(), index.entries.cend(), [](const auto &entry) {
        return entry.archiveName == QStringLiteral("France_2.obf.zip");
    });
    QVERIFY(france != index.entries.cend());
    QCOMPARE(france->description, QStringLiteral("France map"));
    QCOMPARE(france->timestamp, qint64(1704067200000));
    const auto roads = std::find_if(index.entries.cbegin(), index.entries.cend(), [](const auto &entry) {
        return entry.archiveName == QStringLiteral("France_2.road.obf.zip");
    });
    QVERIFY(roads != index.entries.cend());
    QCOMPARE(roads->type, MapCatalog::Type::Roads);
    const auto historic = std::find_if(index.entries.cbegin(), index.entries.cend(), [](const auto &entry) {
        return entry.archiveName == QStringLiteral("Historic_2.road.obf.zip");
    });
    QVERIFY(historic != index.entries.cend());
    QVERIFY(historic->deprecated);
    QCOMPARE(historic->type, MapCatalog::Type::Roads);
    const auto malformed = MapCatalog::readIndex(archiveBytes("index.xml",
        "<osmand_regions><group><region type=\"map\" name=\"France_2.obf.zip\"/></osmand_regions>", true));
    QVERIFY(!malformed.error.isEmpty());
    QVERIFY(malformed.entries.isEmpty());
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, archiveBytes("index.xml", xml, true)));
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

void MapDownloadsTest::rejectsReplacedPluginDuringConfirmation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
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
        MapDownloads downloads(maps);
        downloads.setMeteredConnectionProvider([metered] { return metered; });
        downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(first.size() * 2); });
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
        QSignalSpy warning(&downloads, metered ? &MapDownloads::meteredDownloadConfirmationRequested
                                              : &MapDownloads::lowSpaceDownloadConfirmationRequested);
        downloads.download(entry.fileName);
        QCOMPARE(warning.size(), 1);
        auto changed = entry;
        changed.title = QStringLiteral("Replacement");
        changed.sourceUrl = QUrl::fromLocalFile(replacementPath);
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {changed}});
        if (metered)
            downloads.confirmMeteredDownload(true);
        else
            downloads.confirmLowSpaceDownload(true);
        QTest::qWait(100);
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("tracks/same.gpx"))));
        if (metered) {
            downloads.download(entry.fileName);
            QCOMPARE(warning.size(), 2);
            downloads.confirmMeteredDownload(false);
        }
    }
    // Removing the selected plugin's catalog while either confirmation is open
    // must invalidate the pending selection.
    for (const bool metered : {true, false}) {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QSignalSpy connections(&server, &QTcpServer::newConnection);
        auto removed = entry;
        removed.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/track").arg(server.serverPort()));
        MapDownloads downloads(maps);
        downloads.setMeteredConnectionProvider([metered] { return metered; });
        downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(first.size() * 2); });
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {removed}});
        QSignalSpy warning(&downloads, metered ? &MapDownloads::meteredDownloadConfirmationRequested
                                              : &MapDownloads::lowSpaceDownloadConfirmationRequested);
        QSignalSpy transferFinished(&downloads, &MapDownloads::transferFinished);
        downloads.download(entry.fileName);
        QCOMPARE(warning.size(), 1);
        downloads.setPluginCatalog(QStringLiteral("owner"), {});
        QVERIFY(downloads.itemDetails(entry.fileName).isEmpty());
        if (metered)
            downloads.confirmMeteredDownload(true);
        else
            downloads.confirmLowSpaceDownload(true);
        QTest::qWait(100);
        QVERIFY(connections.isEmpty());
        QVERIFY(transferFinished.isEmpty());
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("tracks/same.gpx"))));
        if (metered) {
            downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {removed}});
            downloads.download(entry.fileName);
            QCOMPARE(warning.size(), 2);
            downloads.confirmMeteredDownload(false);
        }
    }
    {
        MapDownloads downloads(maps);
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
        downloads.setMeteredConnectionProvider([&] {
            auto changed = entry;
            changed.sourceUrl = QUrl::fromLocalFile(replacementPath);
            downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {changed}});
            return false;
        });
        downloads.download(entry.fileName);
        QTest::qWait(100);
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("tracks/same.gpx"))));
    }
    for (const int changeAt : {1, 2}) {
        MapDownloads downloads(maps);
        downloads.setMeteredConnectionProvider([] { return false; });
        downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {entry}});
        int calls = 0;
        downloads.setAvailableSpaceProvider([&](const QString &) {
            if (++calls == changeAt) {
                auto changed = entry;
                changed.sourceUrl = QUrl::fromLocalFile(replacementPath);
                downloads.setPluginCatalog(QStringLiteral("owner"), {{}, {changed}});
            }
            return qint64(100 * 1024 * 1024);
        });
        downloads.download(entry.fileName);
        QTest::qWait(100);
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("tracks/same.gpx"))));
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
            downloads.confirmMeteredDownload(true);
        else
            downloads.confirmLowSpaceDownload(true);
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
            downloads.confirmMeteredDownload(true);
        }
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QVERIFY2(QFile::exists(installed), qPrintable(installed));
        QFile result(installed);
        QVERIFY(result.open(QIODevice::ReadOnly));
        QCOMPARE(result.readAll(), replacement);
    }
}

void MapDownloadsTest::meteredDeclineResumesOneShotCheck()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, catalog()));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.setMeteredConnectionProvider([] { return true; });
    QSignalSpy warning(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 1);
    downloads.runDueLiveUpdatesOnce();
    QTest::qWait(50);
    QCOMPARE(finished.size(), 0);
    downloads.confirmMeteredDownload(false);
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(!QFile::exists(directory.filePath(fileName)));
}

void MapDownloadsTest::warnsBeforeDownloadLeavesLittleSpace()
{
    QTemporaryDir directory;
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    QVERIFY(writeFile(catalogPath, catalog(zip.size(), mapTimestamp, mapBytes.size())));
    QVERIFY(writeFile(zipPath, zip));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalogPath), QUrl::fromLocalFile(zipPath));
    downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(zip.size() + mapBytes.size()); });
    QSignalSpy warning(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    QVERIFY(warning.isValid());
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 1);
    QVERIFY(!QFile::exists(directory.filePath(fileName)));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Existing.obf")), "existing"));
    downloads.changeLocalMap(QStringLiteral("Existing.obf"), false, MapDownloads::Delete);
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("Existing.obf"))));
    const QVariantMap item{{QStringLiteral("name"), QStringLiteral("Existing.obf")},
                           {QStringLiteral("backedUp"), false}};
    const auto pendingBatch = downloads.changeLocalMaps({item}, MapDownloads::Delete);
    QVERIFY(pendingBatch.value(QStringLiteral("succeeded")).toList().isEmpty());
    QCOMPARE(pendingBatch.value(QStringLiteral("failures")).toList().size(), 1);
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("Existing.obf"))));
    downloads.refresh();
    downloads.updateAll();
    downloads.download(archiveName);
    downloads.updateLive(QStringLiteral("Existing.obf"));
    QCOMPARE(warning.size(), 1);
    QVERIFY(downloads.activity().isEmpty());
    QSignalSpy scheduled(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.runDueLiveUpdatesOnce();
    QTest::qWait(50);
    QCOMPARE(scheduled.size(), 0);
    downloads.confirmLowSpaceDownload(false);
    QTRY_COMPARE(scheduled.size(), 1);
    downloads.changeLocalMap(QStringLiteral("Existing.obf"), false, MapDownloads::Delete);
    QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("Existing.obf"))));
    QVERIFY(!QFile::exists(directory.filePath(fileName)));
    downloads.confirmLowSpaceDownload(true);
    QVERIFY(!QFile::exists(directory.filePath(fileName)));
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 2);
    downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(zip.size() + mapBytes.size() - 1); });
    downloads.confirmLowSpaceDownload(true);
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(!QFile::exists(directory.filePath(fileName)));
    downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(zip.size() + mapBytes.size()); });
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 3);
    downloads.confirmLowSpaceDownload(true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(QFile::exists(directory.filePath(fileName)));
    downloads.setAvailableSpaceProvider([&](const QString &) {
        return qint64(zip.size() + mapBytes.size()) + 10 * 1024 * 1024;
    });
    downloads.download(archiveName);
    QCOMPARE(warning.size(), 3);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
}

void MapDownloadsTest::warnsBeforeFirstTrackDownload()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    QVERIFY(QDir().mkpath(maps));
    const auto tracks = directory.filePath(QStringLiteral("tracks"));
    const auto source = directory.filePath(QStringLiteral("source.gpx"));
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    const QByteArray gpx("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
    const auto xml = QByteArray("<osmand_regions><region type=\"gpx\" name=\"test.gpx\" contentSize=\"")
        + QByteArray::number(gpx.size()) + "\" containerSize=\"" + QByteArray::number(gpx.size())
        + "\"/></osmand_regions>";
    QVERIFY(writeFile(source, gpx));
    QVERIFY(writeFile(catalogPath, archiveBytes("index.xml", xml, true)));
    MapDownloads downloads(maps, QUrl::fromLocalFile(catalogPath), QUrl::fromLocalFile(source));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    downloads.setSettings(settings);
    QStringList checked;
    qint64 available = gpx.size() * 2;
    downloads.setAvailableSpaceProvider([&](const QString &path) {
        checked.append(path);
        return QDir(path).exists() ? available : qint64(-1);
    });
    QSignalSpy warning(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.itemDetails(QStringLiteral("test.gpx")).value(QStringLiteral("archiveName")).toString(),
             QStringLiteral("test.gpx"));
    downloads.download(QStringLiteral("test.gpx"));
    QCOMPARE(warning.size(), 1);
    QCOMPARE(QDir::cleanPath(checked.constLast()), directory.path());
    QVERIFY(downloads.recoverableDownload().isEmpty());
    QVERIFY(!QDir(tracks).exists());
    downloads.confirmLowSpaceDownload(false);
    QVERIFY(!QDir(tracks).exists());
    downloads.download(QStringLiteral("test.gpx"));
    QCOMPARE(warning.size(), 2);
    downloads.confirmLowSpaceDownload(true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(QDir::cleanPath(checked.constLast()), tracks);
    QFile installed(QDir(tracks).filePath(QStringLiteral("test.gpx")));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), gpx);
}

void MapDownloadsTest::checksFirstTrackDestinationAncestor()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto existing = directory.filePath(QStringLiteral("parent"));
    QVERIFY(QDir().mkpath(existing));
    const auto maps = directory.filePath(QStringLiteral("parent/missing/maps"));
    const auto tracks = directory.filePath(QStringLiteral("parent/missing/tracks"));
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    const QByteArray xml("<osmand_regions><region type=\"gpx\" name=\"test.gpx\" "
                         "contentSize=\"100\" containerSize=\"100\"/></osmand_regions>");
    QVERIFY(writeFile(catalogPath, archiveBytes("index.xml", xml, true)));
    MapDownloads downloads(maps, QUrl::fromLocalFile(catalogPath));
    QSignalSpy warning(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    QStringList checked;
    downloads.setAvailableSpaceProvider([&](const QString &path) {
        checked.append(QDir::cleanPath(path));
        return qint64(200);
    });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.itemDetails(QStringLiteral("test.gpx")).value(QStringLiteral("archiveName")).toString(),
             QStringLiteral("test.gpx"));
    downloads.download(QStringLiteral("test.gpx"));
    QCOMPARE(warning.size(), 1);
    QVERIFY(!checked.isEmpty());
    QCOMPARE(checked.constLast(), existing);
    QVERIFY(!QDir(tracks).exists());
    QVERIFY(!QDir(directory.filePath(QStringLiteral("parent/missing"))).exists());
    downloads.confirmLowSpaceDownload(false);
    QVERIFY(QDir().mkpath(tracks));
    checked.clear();
    downloads.download(QStringLiteral("test.gpx"));
    QCOMPARE(warning.size(), 2);
    QVERIFY(!checked.isEmpty());
    QCOMPARE(checked.constLast(), tracks);
}

void MapDownloadsTest::firstTrackHardFailureAndPrecedence()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto maps = directory.filePath(QStringLiteral("maps"));
    const auto tracks = directory.filePath(QStringLiteral("tracks"));
    QVERIFY(QDir().mkpath(maps));
    const QByteArray gpx("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"><name>Test</name></wpt></gpx>");
    const auto source = directory.filePath(QStringLiteral("source.gpx"));
    const auto index = directory.filePath(QStringLiteral("index.gz"));
    const auto xml = QByteArray("<osmand_regions><region type=\"gpx\" name=\"test.gpx\" contentSize=\"")
        + QByteArray::number(gpx.size()) + "\" containerSize=\"" + QByteArray::number(gpx.size())
        + "\"/></osmand_regions>";
    QVERIFY(writeFile(source, gpx));
    QVERIFY(writeFile(index, archiveBytes("index.xml", xml, true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(maps, QUrl::fromLocalFile(index), QUrl::fromLocalFile(source));
    downloads.setSettings(settings);
    qint64 available = 0;
    downloads.setAvailableSpaceProvider([&](const QString &) { return available; });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    const auto id = QStringLiteral("test.gpx");
    const auto journal = directory.filePath(QStringLiteral("markers.json.gpx-journal"));
    QVERIFY(writeFile(journal, "pending"));
    downloads.download(id);
    QVERIFY(downloads.error().contains(QStringLiteral("needs recovery")));
    QCOMPARE(downloads.recoverableDownload(), id);
    QVERIFY(QFile::remove(journal));
    QVERIFY(QDir().mkpath(tracks));
    const auto target = QDir(tracks).filePath(id);
    QVERIFY(writeFile(target, "existing"));
    downloads.download(id);
    QVERIFY(downloads.error().contains(QStringLiteral("already has this name")));
    QVERIFY(QFile::remove(target));
    QVERIFY(QDir().rmdir(tracks));
    const auto other = directory.filePath(QStringLiteral("other"));
    QVERIFY(QDir().mkpath(other));
    QVERIFY(QFile::link(other, tracks));
    downloads.download(id);
    QVERIFY(downloads.error().contains(QStringLiteral("Could not create")));
    QVERIFY(QFile::remove(tracks));
    downloads.download(id);
    QCOMPARE(downloads.error(), QStringLiteral("test: Not enough space!\n0.00 MB is needed temporarily, 0.00 MB permanently.\n(Only 0.00 MB available.)"));
    QCOMPARE(downloads.recoverableDownload(), id);
    available = 20 * 1024 * 1024;
    QVERIFY(downloads.retryRecoverableDownload());
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(downloads.recoverableDownload().isEmpty());
    QFile installed(target);
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), gpx);
}

void MapDownloadsTest::reportsDownloadStorageSummary()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto mapsPath = directory.filePath(QStringLiteral("maps"));
    MapDownloads downloads(mapsPath);
    const auto firstUse = downloads.storageSummary();
    QVERIFY(!QFileInfo::exists(mapsPath));
    const QStorageInfo expected(directory.path());
    QVERIFY(expected.isValid() && expected.isReady());
    QVERIFY(!firstUse.value(QStringLiteral("freeSpace")).toString().isEmpty());
    const auto used = firstUse.value(QStringLiteral("usedFraction"), -1).toDouble();
    QVERIFY(used >= 0 && used <= 1);
    QVERIFY(QDir().mkpath(mapsPath));
    QVERIFY(!downloads.storageSummary().isEmpty());

    MapDownloads unavailable(directory.filePath(QStringLiteral("missing/maps")));
    QVERIFY(unavailable.storageSummary().isEmpty());
    const auto filePath = directory.filePath(QStringLiteral("file"));
    QVERIFY(MapDownloadFixtures::writeFile(filePath, "file, not a map directory"));
    MapDownloads invalid(filePath);
    QVERIFY(invalid.storageSummary().isEmpty());
}

void MapDownloadsTest::checksStorageBeforeReplacingMap()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    QVERIFY(writeFile(catalogPath, catalog(zip.size(), mapTimestamp, mapBytes.size())));
    QVERIFY(writeFile(zipPath, zip));
    QVERIFY(writeFile(directory.filePath(fileName), "old map"));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalogPath), QUrl::fromLocalFile(zipPath));
    QString checkedPath;
    downloads.setAvailableSpaceProvider([&](const QString &path) {
        checkedPath = path;
        return qint64(zip.size() + mapBytes.size() - 1);
    });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.download(archiveName);
    QVERIFY(downloads.activity().isEmpty());
    const auto mb = 1024.0 * 1024.0;
    const auto expected = QStringLiteral("Not enough space!\n%1 MB is needed temporarily, %2 MB permanently.\n"
                                         "(Only %3 MB available.)")
                              .arg((zip.size() + mapBytes.size()) / mb, 0, 'f', 2)
                              .arg((mapBytes.size() - 7) / mb, 0, 'f', 2)
                              .arg((zip.size() + mapBytes.size() - 1) / mb, 0, 'f', 2);
    QVERIFY(downloads.error().contains(expected));
    QCOMPARE(checkedPath, directory.path());
    QFile old(directory.filePath(fileName));
    QVERIFY(old.open(QIODevice::ReadOnly));
    QCOMPARE(old.readAll(), QByteArray("old map"));
    old.close();
    QVERIFY(QDir(directory.path()).entryList({QStringLiteral(".map-*"), QStringLiteral(".extract-*")},
                                             QDir::Files | QDir::Hidden).isEmpty());
    downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(zip.size() + mapBytes.size()); });
    downloads.download(archiveName);
    downloads.confirmLowSpaceDownload(true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(old.open(QIODevice::ReadOnly));
    QCOMPARE(old.readAll(), mapBytes);
}

void MapDownloadsTest::migratesLegacyDownloadRecovery()
{
    QTemporaryDir directory;
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(QStringLiteral("downloads/recoverableCatalogId"), archiveName);
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path());
        downloads.setSettings(settings);
        QCOMPARE(downloads.recoverableDownload(), archiveName);
        downloads.discardRecoverableDownload();
        QVERIFY(downloads.recoverableDownload().isEmpty());
    }
    QSettings settings(settingsPath, QSettings::IniFormat);
    QVERIFY(!settings.contains(QStringLiteral("downloads/recoverableCatalogId")));
    QVERIFY(settings.value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList().isEmpty());
}

void MapDownloadsTest::retainsMultipleFailedDownloadsAcrossRestart()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(zipPath, zip));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\">"
        "<region type=\"map\" name=\"Monaco_europe_2.obf.zip\" contentSize=\""
        + QByteArray::number(mapBytes.size()) + "\" containerSize=\"" + QByteArray::number(zip.size()) + "\"/>"
        "<region type=\"map\" name=\"France_2.obf.zip\" contentSize=\"100\" containerSize=\"100\"/>"
        "</osmand_regions>", true)));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
        downloads.setSettings(settings);
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(0); });
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.download(archiveName);
        QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
        downloads.download(QStringLiteral("France_2.obf.zip"));
        QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
        QCOMPARE(downloads.recoverableDownload(), archiveName);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
        downloads.setSettings(settings);
        QCOMPARE(downloads.recoverableDownload(), archiveName);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(20 * 1024 * 1024); });
        QVERIFY(downloads.retryRecoverableDownload());
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(downloads.recoverableDownload(), QStringLiteral("France_2.obf.zip"));
        downloads.discardRecoverableDownload();
        QVERIFY(downloads.recoverableDownload().isEmpty());
    }
}

void MapDownloadsTest::specializedResourcePreflightAndRetry()
{
    QTemporaryDir directory;
    const auto zip = archiveBytes("Monaco_europe_2.wiki.obf", mapBytes, false);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(QStringLiteral("wiki.zip"));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><wiki type=\"wikimap\" name=\"Monaco_europe_2.wiki.obf.zip\" contentSize=\""
        + QByteArray::number(mapBytes.size()) + "\" containerSize=\"" + QByteArray::number(zip.size())
        + "\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archivePath, zip));
    const auto target = directory.filePath(QStringLiteral("Monaco_europe.wiki.obf"));
    QVERIFY(writeFile(target, "previous"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    downloads.setSettings(settings);
    downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(zip.size() + mapBytes.size() - 1); });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    const auto id = QStringLiteral("Monaco_europe_2.wiki.obf.zip");
    downloads.download(id);
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QCOMPARE(downloads.recoverableDownload(), id);
    QFile old(target);
    QVERIFY(old.open(QIODevice::ReadOnly));
    QCOMPARE(old.readAll(), QByteArray("previous"));
    old.close();
    downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(zip.size() + mapBytes.size()); });
    QVERIFY(downloads.retryRecoverableDownload());
    downloads.confirmLowSpaceDownload(true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(downloads.recoverableDownload().isEmpty());
    QVERIFY(old.open(QIODevice::ReadOnly));
    QCOMPARE(old.readAll(), mapBytes);
}

void MapDownloadsTest::failedPartialDownloadAndCancellation()
{
    QTemporaryDir directory;
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(QStringLiteral("partial.zip"));
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(indexPath, catalog(zip.size(), mapTimestamp, mapBytes.size())));
    QVERIFY(writeFile(archivePath, zip.left(zip.size() / 2)));
    QVERIFY(writeFile(directory.filePath(fileName), "previous"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
        downloads.setSettings(settings);
        QSignalSpy transferFinished(&downloads, &MapDownloads::transferFinished);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.download(archiveName);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(transferFinished.size(), 1);
        QCOMPARE(transferFinished.constFirst().constFirst().toString(), downloads.error());
        QCOMPARE(downloads.recoverableDownload(), archiveName);
        QFile old(directory.filePath(fileName));
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("previous"));
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(writeFile(archivePath, zip));
        QSignalSpy transferFinished(&downloads, &MapDownloads::transferFinished);
        QVERIFY(downloads.retryRecoverableDownload());
        downloads.cancel();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(transferFinished.isEmpty());
        QVERIFY(downloads.recoverableDownload().isEmpty());
        QFile old(directory.filePath(fileName));
        QVERIFY(old.open(QIODevice::ReadOnly));
        QCOMPARE(old.readAll(), QByteArray("previous"));
    }
}

void MapDownloadsTest::retriesNetworkFailureAfterRestart()
{
    QTemporaryDir directory;
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, catalog(zip.size(), mapTimestamp, mapBytes.size())));
    QVERIFY(writeFile(directory.filePath(fileName), "previous"));
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    bool fail = true;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            socket->readAll();
            if (fail)
                socket->write("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            else
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(zip.size())
                              + "\r\nConnection: close\r\n\r\n" + zip);
            socket->disconnectFromHost();
        });
    });
    const QUrl endpoint(QStringLiteral("http://127.0.0.1:%1/download").arg(server.serverPort()));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), endpoint);
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        downloads.download(archiveName);
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(downloads.recoverableDownload(), archiveName);
    }
    fail = false;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), endpoint);
        downloads.setSettings(settings);
        downloads.refresh();
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY(downloads.retryRecoverableDownload());
        QTRY_VERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QVERIFY(downloads.recoverableDownload().isEmpty());
        QFile installed(directory.filePath(fileName));
        QVERIFY(installed.open(QIODevice::ReadOnly));
        QCOMPARE(installed.readAll(), mapBytes);
    }
}

void MapDownloadsTest::downloadsWithUnknownCatalogSizes()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    QVERIFY(writeFile(catalogPath, catalog(0, mapTimestamp, 0)));
    QVERIFY(writeFile(zipPath, zip));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(catalogPath), QUrl::fromLocalFile(zipPath));
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(0); });
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    downloads.download(archiveName);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(QFile::exists(directory.filePath(fileName)));
}

void MapDownloadsTest::aggregateLiveSpaceRejectsAndRetries()
{
    const QTemporaryDir directory;
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    const auto patchPath = directory.filePath(QStringLiteral("patch.gz"));
    const auto patch = liveObf("Monaco_europe_24_01_02", mapTimestamp + 86400000);
    const auto gzip = archiveBytes("patch", patch, true);
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(patchPath, gzip));
    // Two entries separately fit, but their aggregate exceeds 40% of space.
    const auto item = [&](const char *date, qint64 timestamp) {
        return liveIndexEntry("Monaco_europe", date, gzip.size(), 60, timestamp);
    };
    QVERIFY(writeFile(feed, "<updates>" + item("24_01_01", mapTimestamp + 1000)
                      + item("24_01_02", mapTimestamp + 86400000) + "</updates>"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
    settings.setValue(key + u"next", QDateTime::currentDateTime().addSecs(-1));
    const auto url = QUrl::fromLocalFile(feed);
    MapDownloads downloads(directory.path(), {}, QUrl::fromLocalFile(patchPath), url);
    downloads.setAvailableSpaceProvider([](const QString &) { return qint64(250); });
    downloads.setSettings(settings);
    QTRY_COMPARE(settings.value(key + u"retries").toInt(), 1);
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("live/Monaco_europe_24_01_02.live.obf"))));
    QFile base(directory.filePath(fileName));
    QVERIFY(base.open(QIODevice::ReadOnly));
    QCOMPARE(base.readAll(), mapBytes);
    base.close();
    // Retry a single valid patch at the inclusive 40% boundary.
    QVERIFY(writeFile(feed, "<updates>" + liveIndexEntry("Monaco_europe", "24_01_02",
        gzip.size(), patch.size(), mapTimestamp + 86400000) + "</updates>"));
    downloads.setAvailableSpaceProvider([&](const QString &) { return qint64(patch.size() * 5 / 2 + 3); });
    settings.setValue(key + u"retry", QDateTime::currentDateTime().addSecs(-1));
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(settings.value(key + u"retries").toInt(), 0);
    QVERIFY(QFile::exists(directory.filePath(QStringLiteral("live/Monaco_europe_24_01_02.live.obf"))));
}

void MapDownloadsTest::checksDueLiveMapsAfterRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    QDateTime due;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QSignalSpy state(&downloads, &MapDownloads::stateChanged);
        downloads.setLiveUpdatePreferences(QStringLiteral("../Escape.obf"), 1, 0, false);
        QVERIFY(settings.allKeys().isEmpty());
        downloads.setLiveUpdatePreferences(fileName, 2, 0, false);
        const auto first = settings.value(key + u"next").toDateTime();
        QTRY_VERIFY(state.size() >= 2 && downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("frequency")).toInt(), 2);
        const auto next = settings.value(key + u"next").toDateTime();
        QCOMPARE(next, first);
        QCOMPARE(next.time().hour(), 8);
        QVERIFY(next > QDateTime::currentDateTime());
        due = QDateTime::currentDateTime().addSecs(-1);
        settings.setValue(key + u"next", due);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QSignalSpy state(&downloads, &MapDownloads::stateChanged);
        QTRY_VERIFY(state.size() >= 2 && downloads.activity().isEmpty());
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(settings.value(key + u"next").toDateTime(), due.addSecs(24 * 3600));
        downloads.setLiveUpdatePreferences(fileName, 0, 0, false);
        QVERIFY(!settings.value(key + u"next").toDateTime().isValid());
    }
}

void MapDownloadsTest::weeklyInitialScheduleSurvivesRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    QDateTime first;
    QDateTime immediate;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), {}, {}, {});
        downloads.setSettings(settings);
        downloads.setAutomaticLiveUpdates(false);
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Morning, true);
        first = settings.value(key + u"next").toDateTime();
        immediate = settings.value(key + u"retry").toDateTime();
        QVERIFY(immediate.isValid());
        QCOMPARE(first.date(), immediate.date().addDays(1));
        QCOMPARE(first.time(), QTime(8, immediate.time().minute(), immediate.time().second(), immediate.time().msec()));
        QCOMPARE(settings.value(key + u"retries").toInt(), 0);
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), {}, {}, {});
        downloads.setSettings(settings);
        QCOMPARE(settings.value(key + u"next").toDateTime(), first);
        QCOMPARE(settings.value(key + u"retry").toDateTime(), immediate);
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Morning, false);
        QCOMPARE(settings.value(key + u"next").toDateTime(), first);
        QCOMPARE(settings.value(key + u"retry").toDateTime(), immediate);
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Night, false);
        QCOMPARE(settings.value(key + u"next").toDateTime().time().hour(), 21);
        QVERIFY(settings.value(key + u"retry").toDateTime().isValid());
        QCOMPARE(settings.value(key + u"retries").toInt(), 0);
        const auto saved = QDateTime::currentDateTime().addDays(6);
        settings.setValue(key + u"next", saved);
        settings.remove(key + u"retry");
        settings.sync();
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), {}, {}, {});
        downloads.setSettings(settings);
        const auto saved = settings.value(key + u"next").toDateTime();
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Night, false);
        QCOMPARE(settings.value(key + u"next").toDateTime(), saved);
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Daily, LiveUpdateSchedule::Morning, false);
        QCOMPARE(settings.value(key + u"next").toDateTime().time().hour(), 8);
        QCOMPARE(settings.value(key + u"dailyScheduleGeneration").toInt(), 1);
        QVERIFY(!settings.contains(key + u"weeklyScheduleGeneration"));
        QVERIFY(!settings.value(key + u"retry").toDateTime().isValid());
    }
}

void MapDownloadsTest::dailyFailureAndLegacyMigrationSurviveRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    const auto due = QDateTime::currentDateTime().addSecs(-60);
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
        settings.setValue(key + u"timeOfDay", int(LiveUpdateSchedule::Morning));
        settings.setValue(key + u"wifiOnly", true);
        settings.setValue(key + u"next", due);
        settings.sync();
    }
    QDateTime regular;
    QDateTime retry;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), {}, {}, {});
        downloads.setSettings(settings);
        downloads.setWifiConnectionProvider([] { return false; });
        const auto before = QDateTime::currentDateTime();
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        const auto after = QDateTime::currentDateTime();
        regular = settings.value(key + u"next").toDateTime();
        retry = settings.value(key + u"retry").toDateTime();
        const LiveUpdateSchedule::Preferences preferences{LiveUpdateSchedule::Daily, LiveUpdateSchedule::Morning, true};
        QVERIFY(regular == LiveUpdateSchedule::nextRegularCheck(before, preferences)
                || regular == LiveUpdateSchedule::nextRegularCheck(after, preferences));
        QVERIFY(retry >= before.addSecs(3600) && retry <= after.addSecs(3600));
        QCOMPARE(settings.value(key + u"retries").toInt(), 1);
        QCOMPARE(settings.value(key + u"dailyScheduleGeneration").toInt(), 1);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        QCOMPARE(settings.value(key + u"next").toDateTime(), regular);
        QCOMPARE(settings.value(key + u"retry").toDateTime(), retry);
        QCOMPARE(settings.value(key + u"retries").toInt(), 1);
        QCOMPARE(settings.value(key + u"dailyScheduleGeneration").toInt(), 1);
        MapDownloads downloads(directory.path(), {}, {}, {});
        downloads.setSettings(settings);
        downloads.setWifiConnectionProvider([] { return false; });
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(settings.value(key + u"next").toDateTime(), regular);
        QCOMPARE(settings.value(key + u"retry").toDateTime(), retry);
        QCOMPARE(settings.value(key + u"retries").toInt(), 1);
    }
}

void MapDownloadsTest::delayedDailyAlarmKeepsAnchorAfterRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    const auto anchor = QDateTime::currentDateTime().addSecs(-2 * 86400 - 60);
    const auto expected = anchor.addSecs(3 * 86400);
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
        settings.setValue(key + u"next", anchor);
        settings.setValue(key + u"dailyScheduleGeneration", 1);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        const auto url = QUrl::fromLocalFile(feed);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(settings.value(key + u"next").toDateTime(), expected);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    QSettings restored(settingsPath, QSettings::IniFormat);
    QCOMPARE(restored.value(key + u"next").toDateTime(), expected);
    QCOMPARE(restored.value(key + u"dailyScheduleGeneration").toInt(), 1);
}

void MapDownloadsTest::delayedHourlyAlarmKeepsAnchorAfterRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    const auto anchor = QDateTime::currentDateTime().addSecs(-2 * 3600 - 30);
    const auto expected = anchor.addSecs(3 * 3600);
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Hourly));
        settings.setValue(key + u"next", anchor);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        const auto url = QUrl::fromLocalFile(feed);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(settings.value(key + u"next").toDateTime(), expected);
        QVERIFY(!settings.value(key + u"retry").toDateTime().isValid());
        settings.sync();
    }
    QSettings restored(settingsPath, QSettings::IniFormat);
    QCOMPARE(restored.value(key + u"next").toDateTime(), expected);
}

void MapDownloadsTest::delayedWeeklyAlarmKeepsAnchorAfterRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    const auto anchor = QDateTime::currentDateTime().addDays(-16);
    const auto expected = anchor.addSecs(21 * 24 * 3600);
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Weekly));
        settings.setValue(key + u"next", anchor);
        settings.setValue(key + u"weeklyScheduleGeneration", 1);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        const auto url = QUrl::fromLocalFile(feed);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(settings.value(key + u"next").toDateTime(), expected);
        settings.sync();
    }
    QSettings restored(settingsPath, QSettings::IniFormat);
    QCOMPARE(restored.value(key + u"next").toDateTime(), expected);
}

void MapDownloadsTest::upgradesLegacyWeeklySchedules()
{
    for (const bool immediate : {true, false}) {
        const QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto feed = directory.filePath(QStringLiteral("live.xml"));
        QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
        QVERIFY(writeFile(feed, "<updates/>"));
        const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
        const auto key = QStringLiteral("liveUpdates/monaco_europe/");
        const auto due = QDateTime::currentDateTime().addSecs(immediate ? -10 : -16 * 86400);
        const auto retry = due.addSecs(immediate ? 0 : 3600);
        {
            QSettings old(settingsPath, QSettings::IniFormat);
            old.setValue(key + u"frequency", int(LiveUpdateSchedule::Weekly));
            old.setValue(key + u"timeOfDay", int(LiveUpdateSchedule::Morning));
            old.setValue(key + u"next", due);
            if (!immediate) {
                old.setValue(key + u"retry", retry);
                old.setValue(key + u"retries", 1);
            }
            old.sync();
            QCOMPARE(old.status(), QSettings::NoError);
        }
        {
            QSettings settings(settingsPath, QSettings::IniFormat);
            const auto url = QUrl::fromLocalFile(feed);
            MapDownloads downloads(directory.path(), url, url, url);
            downloads.setSettings(settings);
            QCOMPARE(settings.value(key + u"next").toDateTime(), due);
            QCOMPARE(settings.value(key + u"retries").toInt(), immediate ? 0 : 1);
            if (!immediate)
                QCOMPARE(settings.value(key + u"retry").toDateTime(), retry);
            const auto before = QDateTime::currentDateTime();
            QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
            downloads.runDueLiveUpdatesOnce();
            QTRY_COMPARE(finished.size(), 1);
            QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
            const auto after = QDateTime::currentDateTime();
            const LiveUpdateSchedule::Preferences preferences{LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Morning, false};
            const auto next = settings.value(key + u"next").toDateTime();
            QVERIFY(next == LiveUpdateSchedule::nextRegularCheck(before, preferences)
                    || next == LiveUpdateSchedule::nextRegularCheck(after, preferences));
            QCOMPARE(settings.value(key + u"weeklyScheduleGeneration").toInt(), 1);
            QVERIFY(!settings.value(key + u"retry").toDateTime().isValid());
            settings.sync();
        }
        QSettings restored(settingsPath, QSettings::IniFormat);
        QCOMPARE(restored.value(key + u"weeklyScheduleGeneration").toInt(), 1);
    }
}

void MapDownloadsTest::weeklyMigrationRetriesSettingsWrite()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto format = QSettings::registerFormat(QStringLiteral("weekly-test"),
                                                   readWeeklySettings, writeWeeklySettings);
    QVERIFY(format != QSettings::InvalidFormat);
    const auto settingsPath = directory.filePath(QStringLiteral("settings.weekly-test"));
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    blockWeeklySettingsWrites = false;
    rejectedWeeklySettingsWrites = 0;
    acceptedWeeklySettingsWrites = 0;
    QSettings settings(settingsPath, format);
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Weekly));
    settings.setValue(key + u"timeOfDay", int(LiveUpdateSchedule::Morning));
    settings.setValue(key + u"next", QDateTime::currentDateTime().addSecs(-10));
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    QFile disk(settingsPath);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    const auto originalBytes = disk.readAll();
    QVERIFY(!originalBytes.isEmpty());
    disk.close();

    blockWeeklySettingsWrites = true;
    const auto url = QUrl::fromLocalFile(feed);
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    QTRY_VERIFY_WITH_TIMEOUT(rejectedWeeklySettingsWrites > 0, 10000);
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(downloads.dueLiveUpdatesFailed());
    QCOMPARE(settings.value(key + u"weeklyScheduleGeneration").toInt(), 1);
    const auto migratedNext = settings.value(key + u"next").toDateTime();
    QVERIFY(migratedNext.isValid());
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QCOMPARE(disk.readAll(), originalBytes);
    disk.close();

    const auto rejectedBeforeRetry = rejectedWeeklySettingsWrites;
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(rejectedWeeklySettingsWrites > rejectedBeforeRetry);
    QVERIFY(downloads.dueLiveUpdatesFailed());
    QCOMPARE(settings.value(key + u"next").toDateTime(), migratedNext);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QCOMPARE(disk.readAll(), originalBytes);
    disk.close();
    settings.setValue(key + u"wifiOnly", true);
    const auto writesBeforeRecovery = acceptedWeeklySettingsWrites;
    blockWeeklySettingsWrites = false;
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 2);
    QVERIFY(acceptedWeeklySettingsWrites > writesBeforeRecovery);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QSettings::SettingsMap persisted;
    QVERIFY(readWeeklySettings(disk, persisted));
    QCOMPARE(persisted.value(key + u"weeklyScheduleGeneration").toInt(), 1);
    QCOMPARE(persisted.value(key + u"next").toDateTime(), migratedNext);
    QCOMPARE(persisted.value(key + u"wifiOnly").toBool(), true);
    QTRY_VERIFY(downloads.error().isEmpty());
    QVERIFY(!downloads.dueLiveUpdatesFailed());
}

void MapDownloadsTest::wifiPreferenceRetriesSettingsWrite()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto format = QSettings::registerFormat(QStringLiteral("wifi-test"), readWeeklySettings, writeWeeklySettings);
    QVERIFY(format != QSettings::InvalidFormat);
    const auto path = directory.filePath(QStringLiteral("settings.wifi-test"));
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    blockWeeklySettingsWrites = false;
    QSettings settings(path, format);
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Weekly));
    settings.setValue(key + u"timeOfDay", int(LiveUpdateSchedule::Morning));
    settings.setValue(key + u"weeklyScheduleGeneration", 1);
    settings.setValue(key + u"next", QDateTime::currentDateTime().addDays(7));
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    QFile disk(path);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    const auto originalBytes = disk.readAll();
    disk.close();
    const auto url = QUrl::fromLocalFile(feed);
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    const auto originalNext = settings.value(key + u"next").toDateTime();
    blockWeeklySettingsWrites = true;
    downloads.setLiveUpdatePreferences(fileName, int(LiveUpdateSchedule::Weekly), int(LiveUpdateSchedule::Morning), true);
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(downloads.dueLiveUpdatesFailed());
    QCOMPARE(settings.value(key + u"next").toDateTime(), originalNext);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QCOMPARE(disk.readAll(), originalBytes);
    disk.close();
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    const auto rejected = rejectedWeeklySettingsWrites;
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 1);
    QVERIFY(rejectedWeeklySettingsWrites > rejected);
    QVERIFY(downloads.dueLiveUpdatesFailed());
    const auto accepted = acceptedWeeklySettingsWrites;
    blockWeeklySettingsWrites = false;
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 2);
    QVERIFY(acceptedWeeklySettingsWrites > accepted);
    QTRY_VERIFY(downloads.error().isEmpty());
    QVERIFY(disk.open(QIODevice::ReadOnly));
    QSettings::SettingsMap persisted;
    QVERIFY(readWeeklySettings(disk, persisted));
    QCOMPARE(persisted.value(key + u"wifiOnly").toBool(), true);
    QCOMPARE(persisted.value(key + u"next").toDateTime(), originalNext);
}

void MapDownloadsTest::nativeSettingsSharePendingWrites()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("settings.conf"));
    const auto anchor = QDateTime::currentDateTimeUtc().addDays(7);
    QSettings original(path, QSettings::NativeFormat);
    original.setValue(QStringLiteral("liveUpdates/region/next"), anchor);
    original.setValue(QStringLiteral("liveUpdates/region/wifiOnly"), true);
    QSettings attempt(original.fileName(), original.format());
    attempt.sync();
    QCOMPARE(attempt.status(), QSettings::NoError);
    QFile disk(path);
    QVERIFY(disk.open(QIODevice::ReadOnly));
    const auto contents = disk.readAll();
    QVERIFY(contents.contains("wifiOnly=true"));
    QVERIFY(contents.contains("next="));
    disk.close();
    QSettings restored(path, QSettings::NativeFormat);
    QCOMPARE(restored.value(QStringLiteral("liveUpdates/region/next")).toDateTime(), anchor);
    QCOMPARE(restored.value(QStringLiteral("liveUpdates/region/wifiOnly")).toBool(), true);
}

void MapDownloadsTest::upgradesLegacyWeeklyMissingAlarm_data()
{
    QTest::addColumn<bool>("zero");
    QTest::newRow("missing") << false;
    QTest::newRow("integer-zero") << true;
}

void MapDownloadsTest::upgradesLegacyWeeklyMissingAlarm()
{
    QFETCH(bool, zero);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Weekly));
        settings.setValue(key + u"timeOfDay", int(LiveUpdateSchedule::Morning));
        if (zero)
            settings.setValue(key + u"next", 0);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    QDateTime next;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        QVERIFY(!settings.value(key + u"next").toDateTime().isValid());
        QVERIFY(!settings.contains(key + u"weeklyScheduleGeneration"));
        const auto url = QUrl::fromLocalFile(feed);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        const auto before = QDateTime::currentDateTime();
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        const auto after = QDateTime::currentDateTime();
        const LiveUpdateSchedule::Preferences preferences{LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Morning, false};
        next = settings.value(key + u"next").toDateTime();
        QVERIFY(next == LiveUpdateSchedule::nextRegularCheck(before, preferences)
                || next == LiveUpdateSchedule::nextRegularCheck(after, preferences));
        QCOMPARE(settings.value(key + u"weeklyScheduleGeneration").toInt(), 1);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings restored(settingsPath, QSettings::IniFormat);
        QCOMPARE(restored.value(key + u"next").toDateTime(), next);
        QCOMPARE(restored.value(key + u"weeklyScheduleGeneration").toInt(), 1);
    }
}

void MapDownloadsTest::elapsedWeeklyRetryRunsAfterRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    const auto regular = QDateTime::currentDateTime().addDays(3);
    const auto retry = QDateTime::currentDateTime().addSecs(-60);
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Weekly));
        settings.setValue(key + u"next", regular);
        settings.setValue(key + u"retry", retry);
        settings.setValue(key + u"retries", 1);
        settings.sync();
        QCOMPARE(settings.status(), QSettings::NoError);
    }
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        const auto url = QUrl::fromLocalFile(feed);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QCOMPARE(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("nextCheck")).toDateTime(), retry);
        QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
        downloads.runDueLiveUpdatesOnce();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(settings.value(key + u"next").toDateTime(), regular);
        QVERIFY(!settings.value(key + u"retry").toDateTime().isValid());
        QCOMPARE(settings.value(key + u"retries").toInt(), 0);
        QCOMPARE(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("nextCheck")).toDateTime(), regular);
        QVERIFY(downloads.liveUpdatePreferences(fileName).value(QStringLiteral("lastSuccessful")).toDateTime().isValid());
    }
}

void MapDownloadsTest::manualWeeklyCheckPreservesPendingAlarm()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    downloads.setAutomaticLiveUpdates(false);
    downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Weekly, LiveUpdateSchedule::Morning, false);
    const auto first = settings.value(key + u"next").toDateTime();
    QVERIFY(first.isValid());
    QVERIFY(settings.value(key + u"retry").toDateTime().isValid());
    QSignalSpy state(&downloads, &MapDownloads::stateChanged);
    downloads.updateLive(fileName);
    QTRY_VERIFY(state.size() >= 2 && downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(settings.value(key + u"next").toDateTime(), first);
    QVERIFY(!settings.value(key + u"retry").toDateTime().isValid());
    QCOMPARE(settings.value(key + u"retries").toInt(), 0);
}

void MapDownloadsTest::pausesAutomaticLiveUpdatesAcrossRestart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    const auto settingsPath = directory.filePath(QStringLiteral("settings.ini"));
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    const auto due = QDateTime::currentDateTime().addSecs(-60);
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        MapDownloads downloads(directory.path(), url, url, url);
        downloads.setSettings(settings);
        QVERIFY(downloads.automaticLiveUpdates());
        downloads.setAutomaticLiveUpdates(false);
        downloads.setLiveUpdatePreferences(fileName, LiveUpdateSchedule::Daily, LiveUpdateSchedule::Morning, false);
        settings.setValue(key + u"next", due);
        settings.sync();
    }
    QSettings settings(settingsPath, QSettings::IniFormat);
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    QVERIFY(!downloads.automaticLiveUpdates());
    QSignalSpy finished(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.runDueLiveUpdatesOnce();
    QTRY_COMPARE(finished.size(), 1);
    QCOMPARE(settings.value(key + u"next").toDateTime(), due);
    QVERIFY(!settings.value(key + u"lastSuccessful").toDateTime().isValid());

    QSignalSpy transfer(&downloads, &MapDownloads::stateChanged);
    downloads.updateLive(fileName);
    QTRY_VERIFY(transfer.size() >= 2 && downloads.activity().isEmpty());
    QVERIFY(settings.value(key + u"lastSuccessful").toDateTime().isValid());
    const auto next = settings.value(key + u"next").toDateTime();
    QVERIFY(next > due);
    settings.setValue(key + u"next", due);
    downloads.setAutomaticLiveUpdates(true);
    QTRY_COMPARE(settings.value(key + u"next").toDateTime(), next);
}

void MapDownloadsTest::wifiRestrictionRetriesPerRegionAndAllowsManualChecks()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    const QString other = QStringLiteral("France_europe.obf");
    QVERIFY(writeFile(directory.filePath(other), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto blocked = QStringLiteral("liveUpdates/france_europe/");
    const auto allowed = QStringLiteral("liveUpdates/monaco_europe/");
    const auto past = QDateTime::currentDateTime().addSecs(-60);
    for (const auto &key : {blocked, allowed}) {
        settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
        settings.setValue(key + u"next", past);
    }
    settings.setValue(blocked + u"wifiOnly", true);
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setWifiConnectionProvider([] { return false; });
    QSignalSpy state(&downloads, &MapDownloads::stateChanged);
    downloads.setSettings(settings);
    QTRY_COMPARE(settings.value(blocked + u"retries").toInt(), 1);
    QTRY_VERIFY(state.size() >= 2 && downloads.activity().isEmpty());
    QCOMPARE(settings.value(allowed + u"retries").toInt(), 0);
    QVERIFY(settings.value(allowed + u"next").toDateTime() > past);
    QVERIFY(settings.value(blocked + u"retry").toDateTime() > QDateTime::currentDateTime());
    const auto successfulKey = QStringLiteral("lastSuccessful");
    const auto nextKey = QStringLiteral("nextCheck");
    const auto deferred = downloads.liveUpdatePreferences(other);
    QVERIFY(!deferred.value(successfulKey).toDateTime().isValid());
    QCOMPARE(deferred.value(nextKey).toDateTime(), settings.value(blocked + u"retry").toDateTime());
    QVERIFY(downloads.liveUpdatePreferences(fileName).value(successfulKey).toDateTime().isValid());
    downloads.updateLive(other);
    QTRY_VERIFY(state.size() >= 4 && downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(settings.value(blocked + u"retries").toInt(), 0);
    settings.sync();
    QSettings reopenedSettings(settings.fileName(), QSettings::IniFormat);
    MapDownloads reopened(directory.path(), url, url, url);
    reopened.setSettings(reopenedSettings);
    const auto recovered = reopened.liveUpdatePreferences(other);
    QVERIFY(recovered.value(successfulKey).toDateTime().isValid());
    QCOMPARE(recovered.value(nextKey).toDateTime(), reopenedSettings.value(blocked + u"next").toDateTime());
}

void MapDownloadsTest::wifiLossAfterLiveIndexStopsScheduledDownload()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    const auto patch = liveObf("Monaco_europe", mapTimestamp + 60000);
    const auto compressed = archiveBytes("patch.obf", patch, true);
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates>" + liveIndexEntry("Monaco_europe", "24_01_01",
        compressed.size(), patch.size(), mapTimestamp + 60000) + "</updates>"));
    const auto url = QUrl::fromLocalFile(feed);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
    settings.setValue(key + u"wifiOnly", true);
    settings.setValue(key + u"next", QDateTime::currentDateTime().addSecs(-60));
    int calls = 0;
    MapDownloads downloads(directory.path(), url, QUrl::fromLocalFile(directory.filePath("missing.gz")), url);
    downloads.setWifiConnectionProvider([&calls] { return ++calls == 1; });
    QSignalSpy state(&downloads, &MapDownloads::stateChanged);
    downloads.setSettings(settings);
    QTRY_VERIFY(state.size() >= 2 && downloads.activity().isEmpty());
    QVERIFY(downloads.error().contains(QStringLiteral("Wi-Fi")));
    QCOMPARE(settings.value(key + u"retries").toInt(), 1);
    QVERIFY(settings.value(key + u"retry").toDateTime() > QDateTime::currentDateTime());
    QFile base(directory.filePath(fileName));
    QVERIFY(base.open(QIODevice::ReadOnly));
    QCOMPARE(base.readAll(), mapBytes);
    QVERIFY(!QFileInfo::exists(directory.filePath(QStringLiteral("live/Monaco_europe_24_01_01.live.obf"))));
}

void MapDownloadsTest::cancelledLiveCheckIsRetried()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
    const auto regular = QDateTime::currentDateTime().addDays(1);
    settings.setValue(key + u"next", regular);
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    downloads.updateLive(fileName);
    QVERIFY(downloads.canCancel());
    downloads.cancel();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(settings.value(key + u"next").toDateTime(), regular);
    QCOMPARE(settings.value(key + u"retries").toInt(), 1);
    QVERIFY(settings.value(key + u"retry").toDateTime() > QDateTime::currentDateTime());
    QVERIFY(downloads.error().isEmpty());
}

void MapDownloadsTest::earlyLiveFailureAfterCancellationIsRetried()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto feed = directory.filePath(QStringLiteral("live.xml"));
    QVERIFY(writeFile(directory.filePath(fileName), mapBytes));
    QVERIFY(writeFile(feed, "<updates/>"));
    const auto url = QUrl::fromLocalFile(feed);
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto key = QStringLiteral("liveUpdates/monaco_europe/");
    settings.setValue(key + u"frequency", int(LiveUpdateSchedule::Daily));
    settings.setValue(key + u"next", QDateTime::currentDateTime().addDays(1));
    MapDownloads downloads(directory.path(), url, url, url);
    downloads.setSettings(settings);
    downloads.updateLive(fileName);
    downloads.cancel();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(QFile::remove(directory.filePath(fileName)));
    downloads.updateLive(fileName);
    QVERIFY(downloads.error().contains(QStringLiteral("Install the base map")));
    QCOMPARE(settings.value(key + u"retries").toInt(), 2);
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

void MapDownloadsTest::parsesOrdinaryMapEntries()
{
    const auto index = MapCatalog::readIndex(catalog());
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 1);
    const auto &monaco = index.entries.first();
    QCOMPARE(monaco.title, QStringLiteral("Monaco europe"));
    QCOMPARE(monaco.archiveName, archiveName);
    QCOMPARE(monaco.fileName, fileName);
    QCOMPARE(monaco.description, QStringLiteral("Map & guide"));
    QCOMPARE(monaco.installedSize, mapBytes.size());
    QCOMPARE(monaco.timestamp, mapTimestamp);
    const auto url = MapCatalog::downloadUrl(QUrl(QStringLiteral("https://example.test/download")), monaco);
    QCOMPARE(QUrlQuery(url).queryItemValue(QStringLiteral("event")), QStringLiteral("2"));
    QCOMPARE(QUrlQuery(url).queryItemValue(QStringLiteral("file")), archiveName);
    QVERIFY(!MapCatalog::readIndex("broken").error.isEmpty());
    QVERIFY(!MapCatalog::readIndex(archiveBytes("index.xml", "<osmand_regions><region>", true)).error.isEmpty());
}

void MapDownloadsTest::parsesAndFiltersSpecializedMaps()
{
    const auto gzip = archiveBytes("index.xml",
        "<osmand_regions>"
        "<region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/>"
        "<road_region type=\"road_map\" name=\"Monaco_europe_2.road.obf.zip\"/>"
        "<road_region type=\"road_map\" name=\"Other_2.obf.zip\"/>"
        "<srtmcountry type=\"srtm_map\" name=\"Monaco_europe_2.srtm.obf.zip\"/>"
        "<srtmfeetcountry type=\"srtm_map\" name=\"Monaco_europe_2.srtmf.obf.zip\"/>"
        "<srtmcountry type=\"srtm_map\" name=\"../Other_2.srtm.obf.zip\"/>"
        "<srtmcountry type=\"srtm_map\" name=\"Hidden_2.srtm.obf.zip\" isHidden=\"true\"/>"
        "<wiki type=\"wikimap\" name=\"Monaco_europe_2.wiki.obf.zip\"/>"
        "<depth type=\"depthmap\" name=\"Great_Lakes_contours_2.depth.obf.zip\"/>"
        "<depth type=\"depth\" name=\"Obsolete_2.depth.obf.zip\"/>"
        "<depth type=\"depth\" name=\"Sea_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Invalid_2.wiki.obf.zip\"/>"
        "</osmand_regions>", true);
    auto index = MapCatalog::readIndex(gzip);
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 7);
    QVERIFY(index.entries.first().description.isEmpty());
    const auto endpoint = QUrl(QStringLiteral("https://example.test/download"));
    QStringList contourNames;
    for (const auto &entry : std::as_const(index.entries)) {
        const QUrlQuery query(MapCatalog::downloadUrl(endpoint, entry));
        if (entry.type == MapCatalog::Type::Roads) {
            QCOMPARE(entry.fileName, QStringLiteral("Monaco_europe.road.obf"));
            QCOMPARE(query.queryItemValue(QStringLiteral("road")), QStringLiteral("yes"));
        } else if (entry.type == MapCatalog::Type::Contours) {
            contourNames.append(entry.fileName);
            QCOMPARE(query.queryItemValue(QStringLiteral("srtmcountry")), QStringLiteral("yes"));
        } else if (entry.type == MapCatalog::Type::Wikipedia) {
            QCOMPARE(entry.fileName, QStringLiteral("Monaco_europe.wiki.obf"));
            QCOMPARE(query.queryItemValue(QStringLiteral("wiki")), QStringLiteral("yes"));
        } else if (entry.type == MapCatalog::Type::Depth) {
            QCOMPARE(entry.fileName, QStringLiteral("Great_Lakes_contours.depth.obf"));
            QCOMPARE(query.queryItemValue(QStringLiteral("depth")), QStringLiteral("yes"));
        } else if (entry.type == MapCatalog::Type::DepthContour) {
            QCOMPARE(entry.fileName, QStringLiteral("Sea.obf"));
            QCOMPARE(query.queryItemValue(QStringLiteral("inapp")), QStringLiteral("depth"));
        }
    }
    QCOMPARE(contourNames, (QStringList{QStringLiteral("Monaco_europe.srtmf.obf"),
                                        QStringLiteral("Monaco_europe.srtm.obf")}));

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
    {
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

void MapDownloadsTest::managesTravelResources()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString name = QStringLiteral("World_2.travel.obf.zip");
    const QString installed = QStringLiteral("World.travel.obf");
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto archivePath = directory.filePath(name);
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><travel type=\"travel\" name=\"World_2.travel.obf.zip\"/>"
        "<travel type=\"travel\" name=\"../Bad_2.travel.obf.zip\"/>"
        "<travel type=\"map\" name=\"Wrong_2.travel.obf.zip\"/></osmand_regions>", true)));
    QVERIFY(writeFile(archivePath, archiveBytes("World_2.travel.obf", mapBytes, false)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(archivePath));
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    downloads.setCatalogType(int(MapCatalog::Type::Travel));
    QCOMPARE(downloads.rowCount(), 1);
    const auto parsed = MapCatalog::readIndex(archiveBytes("index.xml",
        "<osmand_regions><travel type=\"travel\" name=\"World_2.travel.obf.zip\"/></osmand_regions>", true));
    QCOMPARE(parsed.entries.size(), 1);
    QCOMPARE(QUrlQuery(MapCatalog::downloadUrl(QUrl(QStringLiteral("https://example.test/download")),
                                               parsed.entries.first())).queryItemValue(QStringLiteral("wikivoyage")),
             QStringLiteral("yes"));
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QVERIFY(QFile::exists(directory.filePath(installed)));
    QVERIFY(downloads.installedMaps().isEmpty());
    const auto entry = parsed.entries.first();
    QVERIFY(writeFile(archivePath, archiveBytes("World_2.travel.obf", "corrupt", false)));
    QVERIFY(!MapCatalog::installArchive(archivePath, entry, directory.path()).isEmpty());
    QFile preserved(directory.filePath(installed));
    QVERIFY(preserved.open(QIODevice::ReadOnly));
    QCOMPARE(preserved.readAll(), mapBytes);
    preserved.close();
    downloads.setView(MapDownloads::LocalMaps);
    QCOMPARE(downloads.rowCount(), 1);
    downloads.changeLocalMap(installed, false, MapDownloads::Backup);
    QVERIFY(!QFile::exists(directory.filePath(installed)));
    downloads.changeLocalMap(installed, true, MapDownloads::Restore);
    QVERIFY(QFile::exists(directory.filePath(installed)));
    downloads.changeLocalMap(installed, false, MapDownloads::Delete);
    QVERIFY(!QFile::exists(directory.filePath(installed)));
}

void MapDownloadsTest::fileType_data()
{
    QTest::addColumn<QString>("fileName");
    QTest::addColumn<int>("type");

    QTest::newRow("standard") << QStringLiteral("France_europe.obf")
                              << int(MapCatalog::Type::Standard);
    QTest::newRow("roads") << QStringLiteral("France_europe.road.obf")
                           << int(MapCatalog::Type::Roads);
    QTest::newRow("roads case insensitive") << QStringLiteral("France_europe.ROAD.OBF")
                                            << int(MapCatalog::Type::Roads);
    QTest::newRow("contours meters") << QStringLiteral("France_europe.srtm.obf")
                                     << int(MapCatalog::Type::Contours);
    QTest::newRow("contours feet") << QStringLiteral("France_europe.srtmf.obf")
                                   << int(MapCatalog::Type::Contours);
    QTest::newRow("contours case insensitive") << QStringLiteral("France_europe.SRTMF.OBF")
                                              << int(MapCatalog::Type::Contours);
    QTest::newRow("wikipedia") << QStringLiteral("France_europe.wiki.obf")
                              << int(MapCatalog::Type::Wikipedia);
    QTest::newRow("depth") << QStringLiteral("Great_Lakes.depth.obf")
                            << int(MapCatalog::Type::Depth);
    QTest::newRow("travel") << QStringLiteral("World.travel.obf")
                             << int(MapCatalog::Type::Travel);
    QTest::newRow("unrecognized suffix") << QStringLiteral("France_europe.roadmap.obf")
                                         << int(MapCatalog::Type::Standard);
    QTest::newRow("depth contours are standard maps") << QStringLiteral("France_europe.depthcontours.obf")
                                                      << int(MapCatalog::Type::Standard);
}

void MapDownloadsTest::fileType()
{
    QFETCH(QString, fileName);
    QFETCH(int, type);
    QCOMPARE(int(MapCatalog::fileType(fileName)), type);
}

void MapDownloadsTest::installsAndListsMap()
{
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

    QSignalSpy transferFinished(&downloads, &MapDownloads::transferFinished);
    downloads.download(archiveName);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(transferFinished.size(), 1);
    QVERIFY(transferFinished.constFirst().constFirst().toString().isEmpty());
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

void MapDownloadsTest::preservesExistingMapOnInvalidArchive()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    const auto zipPath = directory.filePath(archiveName);
    QVERIFY(writeFile(path, mapBytes));
    QVERIFY(writeFile(zipPath, archiveBytes("Monaco_europe_2.obf", "incomplete", false)));
    const auto entry = MapCatalog::readIndex(catalog()).entries.first();
    QVERIFY(!MapCatalog::installArchive(zipPath, entry, directory.path()).isEmpty());
    QVERIFY(writeFile(zipPath, archiveBytes("../Monaco_europe_2.obf", mapBytes, false)));
    QVERIFY(!MapCatalog::installArchive(zipPath, entry, directory.path()).isEmpty());
    QVERIFY(writeFile(zipPath, archiveBytes("Monaco_europe_2.obf", QByteArray(mapBytes.size(), 'x'), false)));
    QVERIFY(!MapCatalog::installArchive(zipPath, entry, directory.path()).isEmpty());
    QFile map(path);
    QVERIFY(map.open(QIODevice::ReadOnly));
    QCOMPARE(map.readAll(), mapBytes);
}

void MapDownloadsTest::preservesExistingMapWhenInstallationCancelled()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    const auto zipPath = directory.filePath(archiveName);
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    QVERIFY(writeFile(path, oldMap));
    QVERIFY(writeFile(zipPath, archiveBytes("Monaco_europe_2.obf", mapBytes, false)));
    const auto entry = MapCatalog::readIndex(catalog()).entries.first();
    auto control = std::make_shared<MapCatalog::InstallControl>();
    QVERIFY(control->cancel());
    QVERIFY(!MapCatalog::installArchive(zipPath, entry, directory.path(), control).isEmpty());
    QFile map(path);
    QVERIFY(map.open(QIODevice::ReadOnly));
    QCOMPARE(map.readAll(), oldMap);
    QCOMPARE(QDir(directory.path()).entryList(QStringList{QStringLiteral(".extract-*")},
                                              QDir::Files | QDir::Hidden).size(), 0);
}

void MapDownloadsTest::corruptUpdateLeavesInstalledMapUntouched()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    const auto zip = archiveBytes("Monaco_europe_2.obf", QByteArray(mapBytes.size(), 'x'), false);
    QVERIFY(writeFile(path, oldMap));
    QVERIFY(writeFile(indexPath, catalog(zip.size())));
    QVERIFY(writeFile(zipPath, zip));

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 1);
    downloads.updateAll();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QCOMPARE(downloads.updateCount(), 1);
    QVERIFY(installed.isEmpty());
    QFile map(path);
    QVERIFY(map.open(QIODevice::ReadOnly));
    QCOMPARE(map.readAll(), oldMap);
    QVERIFY(QDir(directory.path()).entryList({QStringLiteral(".map-*"), QStringLiteral(".extract-*")},
                                             QDir::Files | QDir::Hidden).isEmpty());
}

void MapDownloadsTest::identifiesAvailableUpdates_data()
{
    QTest::addColumn<QByteArray>("installed");
    QTest::addColumn<qint64>("remote");
    QTest::addColumn<bool>("update");
    QTest::newRow("same UTC minute, different sizes") << mapBytes << (mapTimestamp + 59999) << false;
    QTest::newRow("next UTC minute") << mapBytes << (mapTimestamp + 60000) << true;
    QTest::newRow("earlier catalog date") << mapBytes << (mapTimestamp - 1) << true;
    QTest::newRow("unknown catalog date") << mapBytes << qint64(0) << false;
    QTest::newRow("missing map") << QByteArray() << mapTimestamp << false;
    QTest::newRow("unreadable index") << QByteArray("not an OBF") << mapTimestamp << false;
    QTest::newRow("zero embedded date uses mtime") << mapWithDate(0) << (mapTimestamp + 60000) << false;
    QTest::newRow("zero embedded date and different mtime") << mapWithDate(0) << mapTimestamp << true;
}

void MapDownloadsTest::identifiesAvailableUpdates()
{
    QFETCH(QByteArray, installed);
    QFETCH(qint64, remote);
    QFETCH(bool, update);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    if (!installed.isEmpty()) {
        const auto path = directory.filePath(fileName);
        QVERIFY(writeFile(path, installed));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(file.setFileTime(QDateTime::fromMSecsSinceEpoch(mapTimestamp + 60000, QTimeZone::UTC),
                                 QFileDevice::FileModificationTime));
    }
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(indexPath, catalog(100, remote, 1000)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.rowCount(), 1);
    const int role = downloads.roleNames().key("updateAvailable");
    QCOMPARE(downloads.data(downloads.index(0), role).toBool(), update);
    QCOMPARE(downloads.updateCount(), int(update));
    downloads.setView(MapDownloads::Updates);
    QCOMPARE(downloads.rowCount(), int(update));
    downloads.setFilter(QStringLiteral("elsewhere"));
    QCOMPARE(downloads.rowCount(), 0);
    QCOMPARE(downloads.updateCount(), int(update));
}

void MapDownloadsTest::matchingBackupSuppressesUpdate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("backup")));
    const auto active = directory.filePath(fileName);
    const auto backup = directory.filePath(QStringLiteral("backup/") + fileName);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(active, mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(backup, mapBytes));
    QFile backupFile(backup);
    QVERIFY(backupFile.open(QIODevice::ReadOnly));
    QVERIFY(backupFile.setFileTime(QDateTime::fromMSecsSinceEpoch(mapTimestamp, QTimeZone::UTC),
                                   QFileDevice::FileModificationTime));
    backupFile.close();
    QVERIFY(writeFile(indexPath, catalog()));

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.setRegions({});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.updateCount(), 0);

    QVERIFY(QFile::remove(backup));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(downloads.updateCount(), 1);
    QVERIFY(QFile::exists(active));

    QVERIFY(QFile::rename(active, backup));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(downloads.updateCount(), 1);
}

void MapDownloadsTest::countsActiveNetworkCatalogUpdates()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto active = directory.filePath(fileName);
    const auto backup = directory.filePath(QStringLiteral("backup/") + fileName);
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("backup")));
    const auto body = catalog();
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    bool fail = false;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            socket->readAll();
            if (fail)
                socket->write("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            else
                socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                              + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    const QUrl url(QStringLiteral("http://127.0.0.1:%1/index").arg(server.serverPort()));
    MapDownloads downloads(directory.path(), url, {});
    QCOMPARE(downloads.drawerUpdateCount(), 0);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.drawerUpdateCount(), 0);
    QVERIFY(writeFile(active, mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(backup, mapBytes));
    QFile backupFile(backup);
    QVERIFY(backupFile.open(QIODevice::ReadOnly));
    QVERIFY(backupFile.setFileTime(QDateTime::fromMSecsSinceEpoch(mapTimestamp, QTimeZone::UTC),
                                   QFileDevice::FileModificationTime));
    backupFile.close();
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.drawerUpdateCount(), 0);

    QVERIFY(QFile::remove(backup));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(downloads.drawerUpdateCount(), 1);
    QCOMPARE(downloads.updateCount(), 1);
    fail = true;
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QCOMPARE(downloads.drawerUpdateCount(), 0);
    QCOMPARE(downloads.updateCount(), 1);

    fail = false;
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.drawerUpdateCount(), 1);
    QCOMPARE(downloads.updateCount(), 1);

    const auto localIndex = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(localIndex, body));
    MapDownloads local(directory.path(), QUrl::fromLocalFile(localIndex), {});
    local.refresh();
    QTRY_VERIFY(local.activity().isEmpty());
    QCOMPARE(local.updateCount(), 1);
    QCOMPARE(local.drawerUpdateCount(), 0);

    QVERIFY(QFile::rename(active, backup));
    fail = false;
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.drawerUpdateCount(), 0);
    QCOMPARE(downloads.updateCount(), 1);
}

void MapDownloadsTest::countsAuxiliaryMapUpdatesInDrawer()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto body = archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\">"
        "<region type=\"road_map\" name=\"Monaco_europe_2.road.obf.zip\" timestamp=\""
        + QByteArray::number(mapTimestamp) + "\"/>"
        "<wiki type=\"wikimap\" name=\"Monaco_europe_2.wiki.obf.zip\" timestamp=\""
        + QByteArray::number(mapTimestamp) + "\"/>"
        "</osmand_regions>", true);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [socket, body] {
            socket->readAll();
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                          + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });

    MapDownloads downloads(directory.path(),
        QUrl(QStringLiteral("http://127.0.0.1:%1/index").arg(server.serverPort())), {});
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.drawerUpdateCount(), 0);

    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.road.obf")),
                      mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(directory.filePath(QStringLiteral("Monaco_europe.wiki.obf")),
                      mapWithDate(mapTimestamp - 60000)));
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.updateCount(), 2);
    QCOMPARE(downloads.drawerUpdateCount(), 2);
}

void MapDownloadsTest::replacesMapAndClearsUpdate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(path, oldMap));
    QVERIFY(writeFile(indexPath, catalog(zip.size())));
    QVERIFY(writeFile(zipPath, zip));

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 1);
    downloads.setView(MapDownloads::Updates);
    downloads.download(archiveName);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.updateCount(), 0);
    QCOMPARE(downloads.rowCount(), 0);
    QCOMPARE(installed.size(), 1);
    QCOMPARE(installed.takeFirst().at(0).toUrl(), QUrl::fromLocalFile(path));
    QFile map(path);
    QVERIFY(map.open(QIODevice::ReadOnly));
    QCOMPARE(map.readAll(), mapBytes);
    QCOMPARE(map.fileTime(QFileDevice::FileModificationTime).toMSecsSinceEpoch(), mapTimestamp);
}

void MapDownloadsTest::identifiesWikipediaArticleUpdate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("Monaco_europe.wiki.obf"));
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions><wiki type=\"wikimap\" name=\"Monaco_europe_2.wiki.obf.zip\" timestamp=\""
        + QByteArray::number(mapTimestamp) + "\"/></osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    const auto point = OsmAnd::Utilities::convertLatLonTo31({48.0, 2.0});
    const int x = point.x, y = point.y;
    downloads.setRegions({{QStringLiteral("monaco"), {}, QStringLiteral("Monaco"),
                           QStringLiteral("Monaco_europe"),
                           {{{x - 1000, y - 1000}, {x + 1000, y - 1000},
                             {x + 1000, y + 1000}, {x - 1000, y + 1000}}}}});
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 1);
    downloads.selectWikipediaAt(QPointF(2.0, 48.0), {});
    QCOMPARE(downloads.rowCount(), 1);
    QVERIFY(downloads.data(downloads.index(0), downloads.roleNames().key("updateAvailable")).toBool());
}

void MapDownloadsTest::updatesAllRegionsDespiteOneFailedDownload()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    const auto brokenPath = directory.filePath(QStringLiteral("A_broken.obf"));
    const auto validPath = directory.filePath(fileName);
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    QVERIFY(writeFile(brokenPath, oldMap));
    QVERIFY(writeFile(validPath, oldMap));
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(zipPath, zip));
    const auto region = [&zip](const QByteArray &name) -> QByteArray {
        return "<region type=\"map\" name=\"" + name + "\" timestamp=\"" + QByteArray::number(mapTimestamp)
            + "\" containerSize=\"" + QByteArray::number(zip.size()) + "\"/>";
    };
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions>" + region("A_broken_2.obf.zip") + region("Monaco_europe_2.obf.zip")
        + "</osmand_regions>", true)));

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 2);
    downloads.setView(MapDownloads::Updates);
    downloads.setFilter(QStringLiteral("elsewhere"));
    QCOMPARE(downloads.rowCount(), 0);
    downloads.updateAll();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().contains(QStringLiteral("A broken")));
    QCOMPARE(installed.size(), 1);
    QCOMPARE(installed.takeFirst().at(0).toUrl(), QUrl::fromLocalFile(validPath));
    QCOMPARE(downloads.updateCount(), 1);
    QCOMPARE(MapCatalog::installedTimestamp(brokenPath), mapTimestamp - 60000);
    QCOMPARE(MapCatalog::installedTimestamp(validPath), mapTimestamp);
}

void MapDownloadsTest::updateAllRejectsChangedDeferredBatch()
{
    for (const int scenario : {0, 1, 2, 4}) {
        QTemporaryDir directory;
        const auto oldMap = mapWithDate(mapTimestamp - 60000);
        QVERIFY(writeFile(directory.filePath(fileName), oldMap));
        const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
        QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
            "<osmand_regions><region type=\"map\" name=\"Monaco_europe_2.obf.zip\" timestamp=\""
            + QByteArray::number(mapTimestamp) + "\" containerSize=\"100\" contentSize=\"100\"/>"
            "</osmand_regions>", true)));
        MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
        downloads.setMeteredConnectionProvider([scenario] { return scenario == 0; });
        downloads.setAvailableSpaceProvider([](const QString &) { return qint64(1000); });
        downloads.refresh();
        QTRY_COMPARE(downloads.updateCount(), 1);
        QSignalSpy metered(&downloads, &MapDownloads::meteredDownloadConfirmationRequested);
        QSignalSpy space(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
        const auto rebuild = [&] {
            MapCatalog::Entry plugin;
            plugin.fileName = QStringLiteral("unrelated.gpx");
            plugin.regionId = QStringLiteral("plugin:other/region");
            plugin.sourceUrl = QUrl::fromLocalFile(directory.filePath(QStringLiteral("other.gpx")));
            plugin.type = MapCatalog::Type::Gpx;
            downloads.setPluginCatalog(QStringLiteral("other"), {{}, {plugin}});
        };
        if (scenario == 2) {
            downloads.setAvailableSpaceProvider([&](const QString &) {
                rebuild();
                return qint64(1000);
            });
        }
        if (scenario == 4) {
            downloads.setAvailableSpaceProvider([&, calls = 0](const QString &) mutable {
                if (++calls == 2)
                    rebuild();
                return qint64(100 * 1024 * 1024);
            });
        }
        downloads.updateAll();
        if (scenario == 0) {
            QCOMPARE(metered.size(), 1);
            rebuild();
            downloads.confirmMeteredDownload(true);
        } else if (scenario == 1) {
            QCOMPARE(space.size(), 1);
            rebuild();
            downloads.confirmLowSpaceDownload(true);
        }
        QVERIFY(downloads.activity().isEmpty());
        QVERIFY2(downloads.error().contains(QStringLiteral("changed")),
                 qPrintable(QStringLiteral("scenario %1: %2").arg(scenario).arg(downloads.error())));
        QCOMPARE(MapCatalog::installedTimestamp(directory.filePath(fileName)), mapTimestamp - 60000);
        downloads.confirmLowSpaceDownload(true);
        downloads.confirmMeteredDownload(true);
        QVERIFY(downloads.activity().isEmpty());
    }
}

void MapDownloadsTest::updateAllWarnsWhenSpaceIsLow()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    QVERIFY(writeFile(directory.filePath(QStringLiteral("A_broken.obf")), oldMap));
    QVERIFY(writeFile(directory.filePath(fileName), oldMap));
    const qint64 expanded = oldMap.size() + 1000;
    const auto region = [expanded](const QByteArray &name) -> QByteArray {
        return "<region type=\"map\" name=\"" + name + "\" timestamp=\"" + QByteArray::number(mapTimestamp)
            + "\" containerSize=\"100\" contentSize=\"" + QByteArray::number(expanded) + "\"/>";
    };
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions>" + region("A_broken_2.obf.zip") + region("Monaco_europe_2.obf.zip")
        + "</osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.setMeteredConnectionProvider([] { return false; });
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 2);
    const qint64 peak = expanded + 100 + 1000;
    qint64 available = peak - 1;
    downloads.setAvailableSpaceProvider([&](const QString &) { return available; });
    QSignalSpy warning(&downloads, &MapDownloads::lowSpaceDownloadConfirmationRequested);
    QSignalSpy scheduled(&downloads, &MapDownloads::dueLiveUpdatesFinished);
    downloads.updateAll();
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QCOMPARE(warning.size(), 0);
    available = peak;
    downloads.updateAll();
    QCOMPARE(warning.size(), 1);
    QVERIFY(downloads.activity().isEmpty());
    downloads.runDueLiveUpdatesOnce();
    QTest::qWait(50);
    QCOMPARE(scheduled.size(), 0);
    downloads.confirmLowSpaceDownload(false);
    QTRY_COMPARE(scheduled.size(), 1);
    downloads.confirmLowSpaceDownload(true);
    QVERIFY(downloads.activity().isEmpty());
    downloads.updateAll();
    QCOMPARE(warning.size(), 2);
    available = peak - 1;
    downloads.confirmLowSpaceDownload(true);
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QVERIFY(downloads.activity().isEmpty());
    available = peak + 10 * 1024 * 1024 - 1;
    downloads.updateAll();
    QCOMPARE(warning.size(), 3);
    downloads.confirmLowSpaceDownload(true);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty()); // no archive endpoint; acceptance started the queue
    available = peak + 10 * 1024 * 1024;
    downloads.updateAll();
    QCOMPARE(warning.size(), 3);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
}

void MapDownloadsTest::updateAllPreflightsAggregateSpace()
{
    QTemporaryDir directory;
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    QVERIFY(writeFile(directory.filePath(QStringLiteral("A_broken.obf")), oldMap));
    QVERIFY(writeFile(directory.filePath(fileName), oldMap));
    const auto expanded = oldMap.size() + 1000;
    const auto region = [expanded](const QByteArray &name) -> QByteArray {
        return "<region type=\"map\" name=\"" + name + "\" timestamp=\"" + QByteArray::number(mapTimestamp)
            + "\" containerSize=\"100\" contentSize=\"" + QByteArray::number(expanded) + "\"/>";
    };
    QVERIFY(writeFile(indexPath, archiveBytes("index.xml",
        "<osmand_regions>" + region("A_broken_2.obf.zip") + region("Monaco_europe_2.obf.zip")
        + "</osmand_regions>", true)));
    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 2);
    downloads.setAvailableSpaceProvider([expanded](const QString &) { return qint64(expanded + 100); });
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    downloads.updateAll();
    QVERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().contains(QStringLiteral("Not enough space")));
    QCOMPARE(downloads.updateCount(), 2);
    QVERIFY(installed.isEmpty());
    QCOMPARE(MapCatalog::installedTimestamp(directory.filePath(fileName)), mapTimestamp - 60000);
}

void MapDownloadsTest::retainsLocalConflictAcrossRestart()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto active = directory.filePath(fileName);
    const auto backup = directory.filePath(QStringLiteral("backup/") + fileName);
    const auto oldBytes = mapWithDate(mapTimestamp - 60000);
    QVERIFY(writeFile(active, oldBytes));
    {
        MapDownloads downloads(directory.path());
        downloads.changeLocalMap(fileName, false, MapDownloads::Backup);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QVERIFY(writeFile(active, mapBytes));
        downloads.changeLocalMap(fileName, true, MapDownloads::Restore);
        QVERIFY(!downloads.error().isEmpty());
    }
    for (const auto operation : {MapDownloads::Restore, MapDownloads::Backup}) {
        MapDownloads restarted(directory.path());
        QVERIFY(restarted.error().isEmpty());
        QSignalSpy installed(&restarted, &MapDownloads::mapInstalled);
        QSignalSpy removed(&restarted, &MapDownloads::mapRemoved);
        restarted.changeLocalMap(fileName, operation == MapDownloads::Restore, operation);
        QVERIFY(!restarted.error().isEmpty());
        QVERIFY(installed.isEmpty());
        QVERIFY(removed.isEmpty());
        QFile activeFile(active);
        QFile backupFile(backup);
        QVERIFY(activeFile.open(QIODevice::ReadOnly));
        QVERIFY(backupFile.open(QIODevice::ReadOnly));
        QCOMPARE(activeFile.readAll(), mapBytes);
        QCOMPARE(backupFile.readAll(), oldBytes);
    }
}

void MapDownloadsTest::managesLocalMapsAndRejectsConflicts()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeFile(path, mapWithDate(mapTimestamp - 60000)));
    QVERIFY(writeFile(indexPath, catalog()));

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), {});
    QSignalSpy removed(&downloads, &MapDownloads::mapRemoved);
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 1);
    downloads.setView(MapDownloads::LocalMaps);

    const auto backedUpRole = downloads.roleNames().key("backedUp");
    const auto archiveRole = downloads.roleNames().key("archiveName");
    const auto updateRole = downloads.roleNames().key("updateAvailable");
    QCOMPARE(downloads.rowCount(), 1);
    QVERIFY(!downloads.data(downloads.index(0), archiveRole).toString().isEmpty());
    QVERIFY(downloads.data(downloads.index(0), updateRole).toBool());
    const auto activeUrl = QUrl::fromLocalFile(path);
    const auto backup = directory.filePath(QStringLiteral("backup/") + fileName);
    downloads.changeLocalMap(fileName, false, MapDownloads::Backup);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(removed.size(), 1);
    QCOMPARE(removed.first().at(0).toUrl(), activeUrl);
    QVERIFY(downloads.installedMaps().isEmpty());
    QCOMPARE(downloads.updateCount(), 1);
    QCOMPARE(downloads.rowCount(), 1);
    QVERIFY(downloads.data(downloads.index(0), backedUpRole).toBool());
    QVERIFY(!downloads.data(downloads.index(0), updateRole).toBool());
    QVERIFY(!downloads.data(downloads.index(0), archiveRole).toString().isEmpty());
    QCOMPARE(MapCatalog::installedTimestamp(backup), mapTimestamp - 60000);

    QVERIFY(writeFile(path, mapBytes));
    downloads.changeLocalMap(fileName, true, MapDownloads::Restore);
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(installed.isEmpty());
    QCOMPARE(MapCatalog::installedTimestamp(path), mapTimestamp);
    QCOMPARE(MapCatalog::installedTimestamp(backup), mapTimestamp - 60000);
    downloads.changeLocalMap(fileName, false, MapDownloads::Backup);
    QVERIFY(!downloads.error().isEmpty());
    QCOMPARE(removed.size(), 1);
    QCOMPARE(MapCatalog::installedTimestamp(path), mapTimestamp);
    QCOMPARE(MapCatalog::installedTimestamp(backup), mapTimestamp - 60000);

    downloads.changeLocalMap(QStringLiteral("../") + fileName, true, MapDownloads::Delete);
    QVERIFY(QFile::exists(path));
    downloads.changeLocalMap(fileName, false, MapDownloads::Delete);
    QVERIFY(!QFile::exists(path));
    QVERIFY(QFile::exists(backup));
    QCOMPARE(removed.size(), 2);

    downloads.changeLocalMap(fileName, true, MapDownloads::Restore);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(installed.size(), 1);
    QCOMPARE(installed.first().at(0).toUrl(), activeUrl);
    QCOMPARE(downloads.installedMaps(), QList<QUrl>{activeUrl});
    QCOMPARE(downloads.updateCount(), 1);
    QVERIFY(!QFile::exists(backup));

    downloads.changeLocalMap(fileName, false, MapDownloads::Backup);
    downloads.changeLocalMap(fileName, true, MapDownloads::Delete);
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(downloads.rowCount(), 0);
    QCOMPARE(removed.size(), 3);
    QVERIFY(!QFile::exists(backup));
}

void MapDownloadsTest::cancelUpdateLeavesInstalledMapUntouched()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(fileName);
    const auto indexPath = directory.filePath(QStringLiteral("index.gz"));
    const auto zipPath = directory.filePath(archiveName);
    const auto oldMap = mapWithDate(mapTimestamp - 60000);
    const auto zip = archiveBytes("Monaco_europe_2.obf", mapBytes, false);
    QVERIFY(writeFile(path, oldMap));
    QVERIFY(writeFile(indexPath, catalog(zip.size())));
    QVERIFY(writeFile(zipPath, zip));

    MapDownloads downloads(directory.path(), QUrl::fromLocalFile(indexPath), QUrl::fromLocalFile(zipPath));
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    downloads.refresh();
    QTRY_COMPARE(downloads.updateCount(), 1);
    downloads.updateAll();
    QVERIFY(downloads.canCancel());
    downloads.cancel();
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(downloads.updateCount(), 1);
    QVERIFY(downloads.error().isEmpty());
    QVERIFY(installed.isEmpty());
    QFile map(path);
    QVERIFY(map.open(QIODevice::ReadOnly));
    QCOMPARE(map.readAll(), oldMap);
    QVERIFY(QDir(directory.path()).entryList({QStringLiteral(".map-*"), QStringLiteral(".extract-*")},
                                             QDir::Files | QDir::Hidden).isEmpty());
}

void MapDownloadsTest::selectsLiveSeries()
{
    const auto item = [](const char *date, int timestamp) {
        return liveIndexEntry("Monaco_europe", date, 20, 40, timestamp);
    };
    const auto series = [&](const QByteArray &entries) {
        return MapCatalog::readLiveIndex("<updates>" + entries + "</updates>", "Monaco_europe", 100);
    };
    auto index = series(item("24_02_03", 143) + item("24_01_00", 132) + item("24_01_01", 101)
        + item("24_02_02", 142) + item("24_02_00", 141) + item("24_01_29", 133));
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QList<qint64> selected;
    for (const auto &entry : std::as_const(index.entries))
        selected.append(entry.timestamp);
    QCOMPARE(selected, (QList<qint64>{132, 133, 142, 143}));
    QCOMPARE(index.entries.constLast().fileName, QStringLiteral("Monaco_europe_24_02_03.live.obf"));
    QVERIFY(index.entries.constLast().incremental);
    QCOMPARE(QUrlQuery(MapCatalog::downloadUrl(QUrl("https://example.test/download"), index.entries.constLast()))
                 .queryItemValue("aosmc"), QStringLiteral("yes"));
    QCOMPARE(QUrlQuery(MapCatalog::liveIndexUrl(QUrl("https://example.test/check_live"), "Monaco europe", 143))
                 .queryItemValue("timestamp"), QStringLiteral("143"));
    QVERIFY(!series(item("24_01_01", 110) + item("24_02_01", 120)).error.isEmpty());
    QVERIFY(!series(item("24_02_01", 110) + item("24_02_01", 112)).error.isEmpty());
    QVERIFY(!series(liveIndexEntry("../Monaco_europe", "24_02_01", 20, 40, 130)).error.isEmpty());
    QVERIFY(!series(item("24_02_01", 111) + item("24_02_02", 112) + item("24_02_03", 113)
                    + item("24_02_04", 114)).error.isEmpty());
    index = series(item("24_02_00", 113) + item("24_02_01", 111) + item("24_02_02", 112)
        + item("24_02_03", 113) + item("24_02_04", 114));
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 2);
    QCOMPARE(index.entries.first().archiveName, QStringLiteral("Monaco_europe_24_02_00.obf.gz"));
    QCOMPARE(index.entries.last().archiveName, QStringLiteral("Monaco_europe_24_02_04.obf.gz"));
    QVERIFY(series(item("24_01_01", 100)).entries.isEmpty());
}

void MapDownloadsTest::installsLiveUpdateAndTracksBaseMap()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto basePath = directory.filePath(fileName);
    const auto updatePath = directory.filePath("live/Monaco_europe_24_01_02.live.obf");
    const auto feedPath = directory.filePath("live.xml");
    const auto gzipPath = directory.filePath("patch.obf.gz");
    constexpr auto timestamp = mapTimestamp + 24 * 60 * 60 * 1000;
    const auto bytes = liveObf("Monaco_europe_24_01_02", timestamp);
    const auto gzip = archiveBytes("patch", bytes, true);
    QVERIFY(writeFile(basePath, mapBytes));
    QVERIFY(writeFile(gzipPath, gzip));
    QVERIFY(writeFile(feedPath, "<updates>"
        + liveIndexEntry("Monaco_europe", "24_01_02", gzip.size(), gzip.size() * 2, timestamp) + "</updates>"));
    MapDownloads downloads(directory.path(), {}, QUrl::fromLocalFile(gzipPath), QUrl::fromLocalFile(feedPath));
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    QSignalSpy removed(&downloads, &MapDownloads::mapRemoved);
    downloads.setView(MapDownloads::LocalMaps);
    QCOMPARE(downloads.rowCount(), 1);
    QVERIFY(downloads.data(downloads.index(0), downloads.roleNames().key("liveAvailable")).toBool());
    downloads.updateLive(fileName);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QCOMPARE(MapCatalog::liveTimestamp(updatePath), timestamp);
    const QList<QUrl> maps{QUrl::fromLocalFile(basePath), QUrl::fromLocalFile(updatePath)};
    QCOMPARE(downloads.installedMaps(), maps);
    QCOMPARE(MapDownloads(directory.path()).installedMaps(), maps);
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(installed.size(), 1);
    downloads.updateLive(fileName);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QCOMPARE(installed.size(), 1);
    downloads.changeLocalMap(fileName, false, MapDownloads::Backup);
    QCOMPARE(removed.size(), 2);
    QVERIFY(downloads.installedMaps().isEmpty());
    QVERIFY(MapDownloads(directory.path()).installedMaps().isEmpty());
    downloads.changeLocalMap(fileName, true, MapDownloads::Restore);
    QCOMPARE(installed.size(), 3);
    QCOMPARE(downloads.installedMaps(), maps);

    QVERIFY(writeFile(basePath, mapWithDate(timestamp)));
    QCOMPARE(MapDownloads(directory.path()).installedMaps(), QList<QUrl>{maps.first()});
}

void MapDownloadsTest::stopsLiveSeriesIfAnyPatchFails()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto basePath = directory.filePath(fileName);
    const auto feedPath = directory.filePath("live.xml");
    const auto gzipPath = directory.filePath("patch.obf.gz");
    constexpr auto later = mapTimestamp + 2;
    const auto bytes = liveObf("Monaco_europe_24_01_03", later);
    const auto gzip = archiveBytes("patch", bytes, true);
    QVERIFY(writeFile(basePath, mapBytes));
    QVERIFY(writeFile(gzipPath, gzip));
    QVERIFY(writeFile(feedPath, "<updates>"
        + liveIndexEntry("Monaco_europe", "24_01_02", gzip.size(), bytes.size(), later - 1)
        + liveIndexEntry("Monaco_europe", "24_01_03", gzip.size(), bytes.size(), later) + "</updates>"));
    MapDownloads downloads(directory.path(), {}, QUrl::fromLocalFile(gzipPath), QUrl::fromLocalFile(feedPath));
    QSignalSpy installed(&downloads, &MapDownloads::mapInstalled);
    downloads.updateLive(fileName);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(downloads.error().contains("expected OsmAnd live update"));
    QVERIFY(installed.isEmpty());
    QCOMPARE(downloads.installedMaps(), QList<QUrl>{QUrl::fromLocalFile(basePath)});
    QVERIFY(QDir(directory.filePath("live")).entryList(QDir::Files | QDir::Hidden).isEmpty());
}

QTEST_GUILESS_MAIN(MapDownloadsTest)
#include "MapDownloadsTest.moc"
