#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/media/MediaNotesTest.h"
#include "mapview/offline-maps/OfflineMapsTest.h"
#include "mapview/location/LocationTest.h"
#include "mapview/articles/ArticleImageTest.h"
#include "mapview/astronomy/AstronomyTest.h"
#include "mapview/backup/ProfileArchiveGuiTest.h"
#include "mapview/editing/OsmEditingTest.h"
#include "mapview/places/FavoriteAppearanceTest.h"
#include "mapview/places/MapMarkerTest.h"
#include "mapview/weather/WeatherTest.h"
#include "mapview/routing/TrackTargetTest.h"
#include "mapview/routing/presentation/RouteOverviewTest.h"
#include "mapview/tracks/TrackChartTest.h"
#include "mapview/help/HelpTest.h"
#include "mapview/tracks/browsing/SmartTrackBrowsingTest.h"
#include "mapview/map/RasterTest.h"
#include "mapview/imagery/StreetImageryTest.h"
#include "mapview/settings/MapActionTest.h"
#include "mapview/search/PoiFilterTest.h"
#include "mapview/tracks/TrackRecoveryTest.h"
#include "mapview/tracks/library/TrackVisibilityReentryTest.h"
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
#include "weather/WeatherForecast.h"
#include "media/MediaCapture.h"
#include "media/MediaNotes.h"
#include "routing/NavigationInfo.h"
#include "routing/MeasureRoute.h"
#include "sensors/HeartRateSensor.h"
#include "sensors/AntHeartRateSensor.h"
#include "marine/AisReceiver.h"
#include "sensors/CyclingSensor.h"
#include "tracks/LiveMonitoring.h"
#include "widgets/DeviceBattery.h"
#include "location/SatelliteStatus.h"
#include "sensors/Obd2Adapter.h"
#include "map/OnlineRasterSources.h"
#include "editing/OsmPoiEdits.h"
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

void MapViewTest::cleanup()
{
#ifdef __GLIBC__
    // Long map-view batches retain free heap pages between cases.
    // Ask glibc to return unused pages after each test invocation.
    malloc_trim(0);
#endif
}

int main(int argc, char **argv)
{
    if (argc == 3 && QByteArray(argv[1]) == "--verify-profile-settings") {
        QCoreApplication app(argc, argv);
        QSettings settings(QString::fromLocal8Bit(argv[2]), QSettings::IniFormat);
        if (settings.value(QStringLiteral("unrelated/pending")).toString() != QStringLiteral("preserve me"))
            return EXIT_FAILURE;
        ApplicationProfiles profiles(settings);
        return profiles.profiles().size() > 13 ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    using Factory = std::unique_ptr<QObject> (*)();
    const QHash<QByteArray, Factory> suites = {
        {"map-view", []() -> std::unique_ptr<QObject> { return std::make_unique<MapViewTest>(); }},
        {"route-overview", []() -> std::unique_ptr<QObject> { return std::make_unique<RouteOverviewTest>(); }},
        {"media-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<MediaNotesTest>(); }},
        {"offline-maps-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<OfflineMapsTest>(); }},
        {"location-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<LocationTest>(); }},
        {"article-image-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<ArticleImageTest>(); }},
        {"astronomy-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<AstronomyTest>(); }},
        {"editing-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<OsmEditingTest>(); }},
        {"favorite-appearance-gui", []() -> std::unique_ptr<QObject> {
             return std::make_unique<FavoriteAppearanceTest>();
         }},
        {"profile-archive-gui", []() -> std::unique_ptr<QObject> {
             return std::make_unique<ProfileArchiveGuiTest>();
         }},
        {"map-marker-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<MapMarkerTest>(); }},
        {"weather-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<WeatherTest>(); }},
        {"track-target-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackTargetTest>(); }},
        {"track-chart-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackChartTest>(); }},
        {"imagery-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<StreetImageryTest>(); }},
        {"help-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<HelpTest>(); }},
        {"smart-track-browsing-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<SmartTrackBrowsingTest>(); }},
        {"raster-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<RasterTest>(); }},
        {"map-action-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<MapActionTest>(); }},
        {"poi-filter-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<PoiFilterTest>(); }},
        {"track-recovery-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackRecoveryTest>(); }},
        {"track-visibility-reentry-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<TrackVisibilityReentryTest>(); }},
        {"plugin-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<PluginTest>(); }},
        {"plugin-filter-gui", []() -> std::unique_ptr<QObject> { return std::make_unique<PluginFilterTest>(); }},
        {"track-recording-filter-gui", []() -> std::unique_ptr<QObject> {
             return std::make_unique<TrackRecordingFilterTest>();
         }},
        {"track-backup-export-gui", []() -> std::unique_ptr<QObject> {
             return std::make_unique<TrackBackupExportTest>();
         }},
    };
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
    OsmAnd::ReleaseCore();
    return result;
}
