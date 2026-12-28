#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/transport/PublicTransportTest.h"
#include "mapview/tracks/SmartTrackFolderTest.h"
#include "mapview/settings/profiles/ProfilesTest.h"
#include "mapview/settings/PreferencesTest.h"
#include "mapview/media/MediaNotesTest.h"
#include "mapview/offline-maps/OfflineMapsTest.h"
#include "mapview/location/LocationTest.h"
#include "mapview/articles/ArticleImageTest.h"
#include "mapview/astronomy/AstronomyTest.h"
#include "mapview/backup/history/NavigationAddressTest.h"
#include "mapview/marine/AisIntegrationTest.h"
#include "mapview/sensors/Obd2ReadingTest.h"
#include "mapview/sensors/RunningMeasurementTest.h"
#include "mapview/sensors/ThermometerTest.h"
#include "mapview/backup/manifest/FavoriteRestoreTest.h"
#include "mapview/backup/manifest/ResourceRestoreTest.h"
#include "mapview/backup/history/HistoryImportTest.h"
#include "mapview/backup/ProfileArchiveGuiTest.h"
#include "mapview/backup/roads/AvoidedRoadRestoreTest.h"
#include "mapview/backup/navigation/CloudNavigationHistoryTest.h"
#include "mapview/backup/cloud/CloudReconciliationTest.h"
#include "mapview/editing/OsmEditingTest.h"
#include "mapview/places/FavoriteAppearanceTest.h"
#include "mapview/places/SavedPlaceSelectionTest.h"
#include "mapview/search/SearchLinkTest.h"
#include "mapview/search/lifecycle/SearchReplacementTest.h"
#include "mapview/places/MapMarkerTest.h"
#include "mapview/weather/WeatherTest.h"
#include "mapview/tracks/filter/TrackFilterCriteriaTest.h"
#include "mapview/routing/TrackTargetTest.h"
#include "mapview/routing/measurement/MeasurementSegmentTest.h"
#include "mapview/routing/presentation/RouteOverviewTest.h"
#include "mapview/routing/speech/SpokenManeuverTest.h"
#include "mapview/routing/OnlineEngineTest.h"
#include "mapview/routing/planning/RoutePlannerPublicationTest.h"
#include "mapview/routing/places/RouteProximityTest.h"
#include "mapview/routing/places/RoutePoiSearchLifetimeTest.h"
#include "mapview/tracks/TrackChartTest.h"
#include "mapview/tracks/appearance/TrackRouteInfoTest.h"
#include "mapview/help/HelpTest.h"
#include "mapview/tracks/browsing/SmartTrackBrowsingTest.h"
#include "mapview/map/RasterTest.h"
#include "mapview/map/MapChromeTest.h"
#include "mapview/imagery/StreetImageryTest.h"
#include "mapview/settings/MapActionTest.h"
#include "mapview/search/PoiFilterTest.h"
#include "mapview/search/SearchHistoryDeletionTest.h"
#include "mapview/search/history/SearchHistoryTest.h"
#include "mapview/tracks/TrackRecoveryTest.h"
#include "mapview/tracks/library/TrackVisibilityFailureTest.h"
#include <sys/resource.h>
#include <signal.h>
#include "mapview/tracks/library/TrackLibraryChangeTest.h"
#include "mapview/tracks/library/TrackVisibilityReentryTest.h"
#include "mapview/tracks/filter/TrackFilterReentryTest.h"
#include "mapview/plugins/PluginFilterTest.h"
#include "mapview/plugins/PluginTest.h"
#include "mapview/tracks/TrackRecordingFilterTest.h"
#include "mapview/tracks/TrackBackupExportTest.h"
#include "desktop/PhonePalette.h"
#include "desktop/TouchpadScroll.h"
#include "settings/ApplicationProfiles.h"
#include "widgets/AverageSpeed.h"
#include "routing/places/RoutePlaces.h"
#include "plugins/BundledPlugins.h"
#include "imagery/StreetImageryLayer.h"
#include "plugins/PluginPackages.h"
#include "backup/CloudBackup.h"
#include "offline-maps/MapDownloads.h"
#include "map/MapView.h"
#include "places/Favorites.h"
#include "places/MapMarkers.h"
#include "tracks/Tracks.h"
#include "location/MapLocation.h"
#include "search/MapSearch.h"
#include "tracks/recording/TrackRecorder.h"
#include "weather/WeatherForecast.h"
#include "media/MediaCapture.h"
#include "media/MediaNotes.h"
#include <cstdio>
#include "routing/NavigationInfo.h"
#include "routing/native/NativeRouter.h"
#include "routing/measurement/MeasureRoute.h"
#include "sensors/HeartRateSensor.h"
#include "sensors/AntHeartRateSensor.h"
#include "marine/AisReceiver.h"
#include "sensors/CyclingSensor.h"
#include "sensors/MotionSensorSelection.h"
#include "tracks/recording/LiveMonitoring.h"
#include "widgets/DeviceBattery.h"
#include "location/SatelliteStatus.h"
#include "sensors/Obd2Adapter.h"
#include "map/OnlineRasterSources.h"
#include "editing/OsmPoiEdits.h"
#include "editing/OsmNotes.h"
#include "editing/OsmBulkUpload.h"
#include "editing/OsmGpxUpload.h"
#include "backup/PlaceBackup.h"
#include "widgets/ProcessMemory.h"
#include "search/SearchHistory.h"
#include "help/HelpContent.h"
#include "storage/StorageLocation.h"
#include "astronomy/SolarWidgets.h"
#include "astronomy/Astronomy.h"
#include "tracks/TrackList.h"
#include "articles/TravelGuide.h"

#include <QGuiApplication>
#include <QProcess>
#include <QQmlEngine>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore.h>
#include <OsmAndCore/CoreResourcesEmbeddedBundle.h>
#include <cstdlib>
#include <memory>
#ifdef __GLIBC__
#include <malloc.h>
#endif

static void trimTestHeap()
{
#ifdef __GLIBC__
    // Long map-view batches retain free heap pages between cases.
    // Ask glibc to return unused pages after each test invocation.
    malloc_trim(0);
#endif
}

void MapViewTest::cleanup() { trimTestHeap(); }
void ProfilesTest::cleanup() { trimTestHeap(); }
void PreferencesTest::cleanup() { trimTestHeap(); }
void SmartTrackFolderTest::cleanup() { trimTestHeap(); }
void PublicTransportTest::cleanup() { trimTestHeap(); }

static int limitTrackWrites(const char *argument, struct rlimit &limits, int setFailure)
{
    const auto limit = QByteArray(argument).toULongLong();
    if (getrlimit(RLIMIT_FSIZE, &limits) != 0 || limits.rlim_max < limit)
        return 2;
    limits.rlim_cur = limit;
    signal(SIGXFSZ, SIG_IGN);
    return setrlimit(RLIMIT_FSIZE, &limits) == 0 ? 0 : setFailure;
}

static QByteArray inspectVisibilityOnDisk(const QString &root)
{
    QProcess inspect;
    inspect.start(QCoreApplication::applicationFilePath(), {"--inspect-track-visibility", root});
    return inspect.waitForFinished(10000) ? inspect.readAllStandardOutput().trimmed() : QByteArray("TIMEOUT");
}

static void recoverTrackVisibility(Tracks *&tracks, const QString &root, const QByteArray &action)
{
    if (action == "delete") {
        delete tracks;
        tracks = nullptr;
        QSettings recovered(QDir(root).filePath("selection.ini"), QSettings::IniFormat);
        recovered.sync();
        const auto line = QByteArray("DELETE sync=") + QByteArray::number(recovered.status()) + '\n';
        fwrite(line.constData(), 1, line.size(), stdout);
        fflush(stdout);
        return;
    }
    const QString river = QString(100, QLatin1Char('r')) + ".gpx";
    if (action == "relocate") {
        const auto renamed = tracks->renameTrack(tracks->rowForFile(river), "Creek");
        const bool toggled = tracks->toggleAllShown();
        const auto line = QByteArray("ACTION renamed=") + renamed.toUtf8()
            + " toggled=" + QByteArray::number(toggled) + '\n';
        fwrite(line.constData(), 1, line.size(), stdout);
    } else if (action == "remove") {
        const bool removed = tracks->removeTrack(tracks->rowForFile(river));
        const auto line = QByteArray("ACTION removed=") + QByteArray::number(removed) + '\n';
        fwrite(line.constData(), 1, line.size(), stdout);
    }
    const auto line = QByteArray("RECOVERY ") + inspectVisibilityOnDisk(root) + '\n';
    fwrite(line.constData(), 1, line.size(), stdout);
    fflush(stdout);
}

static int runPersistentTrackWorker(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString root = QString::fromLocal8Bit(argv[2]);
    const QByteArray action(argv[4]);
    auto tracks = new Tracks(root);
    int errors = 0;
    struct rlimit limits;
    if (const int error = limitTrackWrites(argv[3], limits, 3))
        return error;
    QObject observer;
    QObject::connect(tracks, &Tracks::errorChanged, &observer, [&] {
        if (tracks->error().isEmpty())
            return;
        ++errors;
        QSettings cached(QDir(root).filePath("selection.ini"), QSettings::IniFormat);
        const auto disk = inspectVisibilityOnDisk(root);
        const auto result = QByteArray("OBSERVER error=") + tracks->error().toUtf8()
            + " cachedBackup=" + cached.value("quickActionBackup").toStringList().join(",").toUtf8()
            + " disk=" + disk
            + '\n';
        fwrite(result.constData(), 1, result.size(), stdout);
        fflush(stdout);
        if (action == "repeat")
            return;
        limits.rlim_cur = limits.rlim_max;
        if (setrlimit(RLIMIT_FSIZE, &limits) != 0)
            return;
        recoverTrackVisibility(tracks, root, action);
    });
    const bool ok = tracks->toggleAllShown();
    if (action == "repeat") {
        const bool repeated = tracks->toggleAllShown();
        const auto line = QByteArray("REPEAT ok=") + QByteArray::number(repeated) + " error=" + tracks->error().toUtf8() + '\n';
        fwrite(line.constData(), 1, line.size(), stdout);
    }
    const auto result = QByteArray("DONE ok=") + QByteArray::number(ok)
        + " errors=" + QByteArray::number(errors)
        + " alive=" + QByteArray::number(tracks != nullptr) + '\n';
    fwrite(result.constData(), 1, result.size(), stdout);
    fflush(stdout);
    delete tracks;
    return 0;
}

static int runTrackLimitWorker(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Tracks tracks(QString::fromLocal8Bit(argv[2]));
    int visibility = 0;
    int errors = 0;
    QObject::connect(&tracks, &Tracks::visibilityChanged, [&] { ++visibility; });
    QObject::connect(&tracks, &Tracks::errorChanged, [&] { ++errors; });
    struct rlimit limits;
    if (const int error = limitTrackWrites(argv[3], limits, 2))
        return error;
    const bool ok = tracks.toggleAllShown();
    QProcess before;
    before.start(QCoreApplication::applicationFilePath(), {"--inspect-track-visibility", QString::fromLocal8Bit(argv[2])});
    if (!before.waitForFinished(10000) || before.exitCode() != 0)
        return 4;
    const auto diskBefore = before.readAllStandardOutput().trimmed();
    limits.rlim_cur = limits.rlim_max;
    if (setrlimit(RLIMIT_FSIZE, &limits) != 0)
        return 5;
    QSettings unrelated(QDir(QString::fromLocal8Bit(argv[2])).filePath("selection.ini"), QSettings::IniFormat);
    unrelated.setValue("unrelated", "value");
    unrelated.sync();
    if (unrelated.status() != QSettings::NoError)
        return 6;
    QProcess after;
    after.start(QCoreApplication::applicationFilePath(), {"--inspect-track-visibility", QString::fromLocal8Bit(argv[2])});
    if (!after.waitForFinished(10000) || after.exitCode() != 0)
        return 7;
    const auto result = QByteArray("WORKER ok=") + QByteArray::number(ok)
        + " visibility=" + QByteArray::number(visibility) + " errors=" + QByteArray::number(errors)
        + " error=" + tracks.error().toUtf8() + " shown=" + tracks.shownFiles().join(",").toUtf8()
        + " before=" + diskBefore + " after=" + after.readAllStandardOutput().trimmed() + '\n';
    fwrite(result.constData(), 1, result.size(), stdout);
    fflush(stdout);
    return 0;
}

static int inspectTrackVisibility(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Tracks tracks(QString::fromLocal8Bit(argv[2]));
    QSettings selection(QDir(QString::fromLocal8Bit(argv[2])).filePath("selection.ini"), QSettings::IniFormat);
    const auto result = QByteArray("REOPEN shown=") + tracks.shownFiles().join(",").toUtf8()
        + " backup=" + selection.value("quickActionBackup").toStringList().join(",").toUtf8()
        + " present=" + QByteArray::number(selection.contains("quickActionBackup")) + '\n';
    fwrite(result.constData(), 1, result.size(), stdout);
    fflush(stdout);
    return EXIT_SUCCESS;
}

static int verifyProfileSettings(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QSettings settings(QString::fromLocal8Bit(argv[2]), QSettings::IniFormat);
    if (settings.value(QStringLiteral("unrelated/pending")).toString() != QStringLiteral("preserve me"))
        return EXIT_FAILURE;
    ApplicationProfiles profiles(settings);
    return profiles.profiles().size() > 13 ? EXIT_SUCCESS : EXIT_FAILURE;
}

#include <QSaveFile>
#include "routing/native/NativeProcess.h"
#include <sys/prctl.h>
#include <unistd.h>
#include <csignal>

QElapsedTimer routingShutdownTimer;

static int stallRoutingWorker(const QString &directory)
{
    const auto parent = getppid();
    if (parent <= 1 || prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent)
        return 21;
    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly))
        return 22;
    const auto request = input.readAll();
    if (request.isEmpty() || std::signal(SIGTERM, SIG_IGN) == SIG_ERR)
        return 23;
    QSaveFile marker(directory + "/" + QString::number(getpid()) + ".ready");
    if (!marker.open(QIODevice::WriteOnly))
        return 24;
    marker.write(QByteArray::number(int(request.front())));
    if (!marker.commit())
        return 25;
    for (;;)
        pause();
}

static auto guiTestSuites()
{
    using Factory = std::unique_ptr<QObject> (*)();
    return QHash<QByteArray, Factory>{
        {"profiles-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<ProfilesTest>(); } },
        {"preferences-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<PreferencesTest>(); }},
        {"smart-track-folders-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<SmartTrackFolderTest>(); } },
        {"public-transport-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<PublicTransportTest>(); } },
        {"map-view", []() -> std::unique_ptr<QObject> { return std::make_unique<MapViewTest>(); }},
        {"cloud-reconciliation-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<CloudReconciliationTest>(); }},

        {"cloud-navigation-history-gui", []() -> std::unique_ptr<QObject> {
             return std::make_unique<CloudNavigationHistoryTest>();
         }},
        {"spoken-maneuver", []() -> std::unique_ptr<QObject> { return std::make_unique<SpokenManeuverTest>(); }},
        {"route-overview", []() -> std::unique_ptr<QObject> { return std::make_unique<RouteOverviewTest>(); }},
        {"online-engine", []() -> std::unique_ptr<QObject> { return std::make_unique<OnlineEngineTest>(); }},
        {"route-planner-publication", []() -> std::unique_ptr<QObject> { return std::make_unique<RoutePlannerPublicationTest>(); }},
        {"route-proximity-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<RouteProximityTest>(); }},
        {"route-poi-search-lifetime-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<RoutePoiSearchLifetimeTest>(); }},
        {"media-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<MediaNotesTest>(); }},
        {"offline-maps-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<OfflineMapsTest>(); }},
        {"location-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<LocationTest>(); }},
        {"article-image-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<ArticleImageTest>(); }},
        {"astronomy-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<AstronomyTest>(); }},
        {"editing-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<OsmEditingTest>(); }},
        {"favorite-appearance-gui", []() -> std::unique_ptr<QObject> {
             return std::make_unique<FavoriteAppearanceTest>();
         }},
        {"ais-integration-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<AisIntegrationTest>(); }},
        {"obd2-reading-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<Obd2ReadingTest>(); }},
        {"running-measurement-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<RunningMeasurementTest>(); }},
        {"thermometer-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<ThermometerTest>(); }},
        {"navigation-address-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<NavigationAddressTest>(); }},
        {"favorite-restore-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<FavoriteRestoreTest>(); }},
        {"resource-restore-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<ResourceRestoreTest>(); }},
        {"history-import-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<HistoryImportTest>(); }},
        {"avoided-road-restore-gui", []() -> std::unique_ptr<QObject> {
             return std::make_unique<AvoidedRoadRestoreTest>();
         }},
        {"profile-archive-gui", []() -> std::unique_ptr<QObject> {
             return std::make_unique<ProfileArchiveGuiTest>();
         }},
        {"map-marker-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<MapMarkerTest>(); }},
        {"weather-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<WeatherTest>(); }},
        {"track-filter-criteria", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackFilterCriteriaTest>(); }},
        {"measurement-segment-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<MeasurementSegmentTest>(); }},
        {"track-target-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackTargetTest>(); }},
        {"track-chart-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackChartTest>(); }},
        {"track-route-info-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackRouteInfoTest>(); }},
        {"imagery-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<StreetImageryTest>(); }},
        {"help-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<HelpTest>(); }},
        {"smart-track-browsing-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<SmartTrackBrowsingTest>(); }},
        {"raster-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<RasterTest>(); }},
        {"map-chrome-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<MapChromeTest>(); }},
        {"map-action-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<MapActionTest>(); }},
        {"poi-filter-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<PoiFilterTest>(); }},
        {"search-history-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<SearchHistoryTest>(); }},
        {"search-link-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<SearchLinkTest>(); }},
        {"search-replacement-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<SearchReplacementTest>(); }},
        {"saved-place-selection-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<SavedPlaceSelectionTest>(); }},
        {"search-history-deletion-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<SearchHistoryDeletionTest>(); }},
        {"track-recovery-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackRecoveryTest>(); }},
        {"track-visibility-failure-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackVisibilityFailureTest>(); }},
        {"track-library-change-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackLibraryChangeTest>(); }},
        {"track-visibility-reentry-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackVisibilityReentryTest>(); }},
        {"track-filter-reentry-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackFilterReentryTest>(); }},
        {"plugin-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<PluginTest>(); }},
        {"plugin-filter-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<PluginFilterTest>(); }},
        {"track-recording-filter-gui", []() -> std::unique_ptr<QObject> {
             return std::make_unique<TrackRecordingFilterTest>();
         }},
        {"track-backup-export-gui", []() -> std::unique_ptr<QObject> {
             return std::make_unique<TrackBackupExportTest>();
         }},
    };
}

static void registerGuiTestTypes()
{
    qmlRegisterType<MapView>("Osmlin", 1, 0, "MapView");
    qmlRegisterType<TouchpadScroll>("Osmlin", 1, 0, "TouchpadScroll");
    qmlRegisterType<SolarWidgets>("Osmlin", 1, 0, "SolarWidgets");
    qmlRegisterType<Astronomy>("Osmlin", 1, 0, "Astronomy");
    qmlRegisterType<MeasureRoute>("Osmlin", 1, 0, "MeasureRoute");
    qmlRegisterType<ProcessMemory>("Osmlin", 1, 0, "ProcessMemory");
    qmlRegisterSingletonType<UnitFormatter>("Osmlin", 1, 0, "UnitFormatter",
        [](QQmlEngine *, QJSEngine *) -> QObject * { return new UnitFormatter; });
    qmlRegisterUncreatableType<ApplicationProfiles>("Osmlin", 1, 0, "ApplicationProfiles", "Provided by the application");
    qmlRegisterUncreatableType<HelpContent>("Osmlin", 1, 0, "HelpContent", "Provided by the application");
    qmlRegisterUncreatableType<StorageLocation>("Osmlin", 1, 0, "StorageLocation", "Provided by the application");
    qmlRegisterUncreatableType<BundledPlugins>("Osmlin", 1, 0, "BundledPlugins", "Provided by the application");
    qmlRegisterUncreatableType<StreetImageryLayer>("Osmlin", 1, 0, "StreetImageryLayer", "Provided by the application");
    qmlRegisterUncreatableType<PluginPackages>("Osmlin", 1, 0, "PluginPackages", "Provided by the application");
    qmlRegisterUncreatableType<MediaNotes>("Osmlin", 1, 0, "MediaNotes", "Provided by the application");
    qmlRegisterUncreatableType<MediaCapture>("Osmlin", 1, 0, "MediaCapture", "Provided by the application");
    qmlRegisterUncreatableType<NavigationInfo>("Osmlin", 1, 0, "NavigationInfo", "Provided by the application");
    qmlRegisterUncreatableType<HeartRateSensor>("Osmlin", 1, 0, "HeartRateSensor", "Provided by the application");
    qmlRegisterUncreatableType<AntHeartRateSensor>("Osmlin", 1, 0, "AntHeartRateSensor", "Provided by the application");
    qmlRegisterUncreatableType<AisReceiver>("Osmlin", 1, 0, "AisReceiver", "Provided by the application");
    qmlRegisterSingletonType<MotionSensorSelection>("Osmlin", 1, 0, "MotionSensorSelection",
        [](QQmlEngine *, QJSEngine *) -> QObject * { return new MotionSensorSelection; });
    qmlRegisterUncreatableType<CyclingSensor>("Osmlin", 1, 0, "CyclingSensor", "Provided by the application");
    qmlRegisterUncreatableType<LiveMonitoring>("Osmlin", 1, 0, "LiveMonitoring", "Provided by the application");
    qmlRegisterUncreatableType<DeviceBattery>("Osmlin", 1, 0, "DeviceBattery", "Provided by the application");
    qmlRegisterUncreatableType<AverageSpeed>("Osmlin", 1, 0, "AverageSpeed", "Provided by the application");
    qmlRegisterUncreatableType<SatelliteStatus>("Osmlin", 1, 0, "SatelliteStatus", "Provided by the application");
    qmlRegisterUncreatableType<Obd2Adapter>("Osmlin", 1, 0, "Obd2Adapter", "Provided by the application");
    qmlRegisterUncreatableType<Favorites>("Osmlin", 1, 0, "Favorites", "Provided by the application");
    qmlRegisterUncreatableType<PlaceBackup>("Osmlin", 1, 0, "PlaceBackup", "Provided by the application");
    qmlRegisterUncreatableType<OnlineRasterSources>("Osmlin", 1, 0, "OnlineRasterSources", "Provided by the application");
    qmlRegisterUncreatableType<OsmAccount>("Osmlin", 1, 0, "OsmAccount", "Provided by the application");
    qmlRegisterUncreatableType<OsmBulkUpload>("Osmlin", 1, 0, "OsmBulkUpload", "Provided by the application");
    qmlRegisterUncreatableType<OsmGpxUpload>("Osmlin", 1, 0, "OsmGpxUpload", "Provided by the application");
    qmlRegisterUncreatableType<OsmNotes>("Osmlin", 1, 0, "OsmNotes", "Provided by the application");
    qmlRegisterUncreatableType<OsmPoiEdits>("Osmlin", 1, 0, "OsmPoiEdits", "Provided by the application");
    qmlRegisterUncreatableType<CloudBackup>("Osmlin", 1, 0, "CloudBackup", "Provided by the application");
    qmlRegisterUncreatableType<MapDownloads>("Osmlin", 1, 0, "MapDownloads", "Provided by the application");
    qmlRegisterUncreatableType<MapLocation>("Osmlin", 1, 0, "MapLocation", "Provided by the application");
    qmlRegisterUncreatableType<MapMarkers>("Osmlin", 1, 0, "MapMarkers", "Provided by the application");
    qmlRegisterUncreatableType<MapSearch>("Osmlin", 1, 0, "MapSearch", "Owned by the map view");
    qmlRegisterUncreatableType<SearchHistory>("Osmlin", 1, 0, "SearchHistory", "Provided by the application");
    qmlRegisterUncreatableType<RoutePlanner>("Osmlin", 1, 0, "RoutePlanner", "Owned by the map view");
    qmlRegisterUncreatableType<RoutePlaces>("Osmlin", 1, 0, "RoutePlaces", "Provided by the application");
    qmlRegisterUncreatableType<TrackRecorder>("Osmlin", 1, 0, "TrackRecorder", "Provided by the application");
    qmlRegisterUncreatableType<Tracks>("Osmlin", 1, 0, "Tracks", "Provided by the application");
    qmlRegisterUncreatableType<SmartTrackFolders>("Osmlin", 1, 0, "SmartTrackFolders", "Owned by Tracks");
    qmlRegisterType<TrackList>("Osmlin", 1, 0, "TrackList");
    qmlRegisterUncreatableType<TravelGuide>("Osmlin", 1, 0, "TravelGuide", "Provided by the application");
    qmlRegisterUncreatableType<WeatherForecast>("Osmlin", 1, 0, "WeatherForecast", "Provided by the application");
}

int main(int argc, char **argv)
{
    if (argc == 2 && QByteArray(argv[1]) == "--native-router"
        && qEnvironmentVariableIntValue("OSMLIN_TEST_SHUTDOWN_PARENT") == getppid()
        && !qEnvironmentVariableIsEmpty("OSMLIN_TEST_SHUTDOWN_DIR"))
        return stallRoutingWorker(qEnvironmentVariable("OSMLIN_TEST_SHUTDOWN_DIR"));
    if (argc == 2 && QByteArray(argv[1]) == "--native-router")
        return NativeRouter::serve(argc, argv, QStringLiteral(OSMLIN_RESOURCES_BUNDLE));
    qunsetenv("OSMLIN_TEST_SHUTDOWN_DIR");
    qunsetenv("OSMLIN_TEST_SHUTDOWN_PARENT");
    QByteArray shutdownProbe;
    if (argc == 6 && QByteArray(argv[1]) == "--suite" && QByteArray(argv[2]) == "track-target-gui"
        && QByteArray(argv[3]) == "boundsShutdownThroughCoreRelease" && QByteArray(argv[4]) == "--shutdown-probe") {
        shutdownProbe = argv[5];
        if (shutdownProbe.isEmpty() || !qputenv("OSMLIN_TEST_SHUTDOWN_DIR", shutdownProbe)
            || !qputenv("OSMLIN_TEST_SHUTDOWN_PARENT", QByteArray::number(getpid())))
            return 26;
        argc = 4;
        argv[argc] = nullptr;
    }
    if (argc == 5 && QByteArray(argv[1]) == "--track-persistent-worker")
        return runPersistentTrackWorker(argc, argv);
    if (argc == 4 && QByteArray(argv[1]) == "--track-limit-worker")
        return runTrackLimitWorker(argc, argv);
    if (argc == 3 && QByteArray(argv[1]) == "--inspect-track-visibility")
        return inspectTrackVisibility(argc, argv);
    if (argc == 3 && QByteArray(argv[1]) == "--verify-profile-settings")
        return verifyProfileSettings(argc, argv);

    const auto suites = guiTestSuites();
    if (argc == 2 && QByteArray(argv[1]) == "--list-suites") {
        QStringList names;
        names.reserve(suites.size());
        for (auto it = suites.cbegin(); it != suites.cend(); ++it)
            names.append(QString::fromLatin1(it.key()));
        names.sort();
        for (const auto &name : names)
            puts(name.toUtf8().constData());
        return EXIT_SUCCESS;
    }
    QByteArray suite = "map-view";
    if (argc > 1 && QByteArray(argv[1]) == "--suite") {
        if (argc < 3 || !suites.contains(argv[2])) {
            qCritical("Missing or unknown GUI test suite");
            return EXIT_FAILURE;
        }
        suite = argv[2];
        for (int i = 1; i + 2 <= argc; ++i)
            argv[i] = argv[i + 2];
        argc -= 2;
    }
    const bool listingTags = argc == 2 && QByteArray(argv[1]) == "-datatags";
    MapView::configureGraphics();
    QGuiApplication app(argc, argv);
    const QByteArray breezePreview = qgetenv("OSMLIN_BREEZE_PREVIEW");
    if (!breezePreview.isEmpty() && !PhonePalette::applyBreezePreview(breezePreview))
        return EXIT_FAILURE;
    QTemporaryDir settingsDirectory;
    if (!settingsDirectory.isValid())
        return EXIT_FAILURE;
    app.setOrganizationName(QStringLiteral("osmlin-tests"));
    app.setOrganizationDomain(QStringLiteral("osmlin-tests.invalid"));
    const auto settingsPath = qEnvironmentVariable("OSMLIN_TEST_SETTINGS_DIR", settingsDirectory.path());
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settingsPath);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsPath);
    registerGuiTestTypes();
    // The launcher enumerates every GUI suite. Keep data providers independent of native map setup.
    if (listingTags) {
        auto test = suites.value(suite)();
        return QTest::qExec(test.get(), argc, argv);
    }

    const auto resources = OsmAnd::CoreResourcesEmbeddedBundle::loadFromLibrary(
        QCoreApplication::applicationDirPath() + QStringLiteral(OSMLIN_RESOURCES_BUNDLE));
    MapView::configureTerrainProjections();
    if (!OsmAnd::InitializeCore(resources))
        return EXIT_FAILURE;
    auto test = suites.value(suite)();
    const auto result = QTest::qExec(test.get(), argc, argv);
    if (!shutdownProbe.isEmpty())
        fputs("before release\n", stderr);
    OsmAnd::ReleaseCore();
    if (!shutdownProbe.isEmpty())
        fputs("after release\n", stderr);
    if (routingShutdownTimer.isValid()) {
        const auto ms = routingShutdownTimer.elapsed();
        fprintf(stderr, "shutdown elapsed %lld ms\n", static_cast<long long>(ms));
        if (ms >= NativeProcess::shutdownBudgetMs)
            return 26;
    }
    return result;
}
