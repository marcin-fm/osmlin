#include <OsmAndCore/QtExtensions.h>

#include "settings/ApplicationProfiles.h"
#include "astronomy/Astronomy.h"
#include "widgets/AverageSpeed.h"
#include "plugins/BundledPlugins.h"
#include "widgets/DeviceBattery.h"
#include "location/SatelliteStatus.h"
#include "places/Favorites.h"
#include "routing/places/RoutePlaces.h"
#include "desktop/DesktopActivation.h"
#include "desktop/LaunchInputs.h"
#include "location/MapLocation.h"
#include "location/LinuxPositionSource.h"
#include "places/MapMarkers.h"
#include "places/LinkedGpxArchive.h"
#include "media/MediaCapture.h"
#include "media/MediaNotes.h"
#include "routing/NavigationInfo.h"
#include "routing/native/NativeRouter.h"
#include "sensors/HeartRateSensor.h"
#include "sensors/AntHeartRateSensor.h"
#include "marine/AisReceiver.h"
#include "sensors/CyclingSensor.h"
#include "tracks/recording/RecordingSensors.h"
#include "tracks/recording/LiveMonitoring.h"
#include "sensors/Obd2Adapter.h"
#include "map/MapSession.h"
#include "map/OnlineRasterSources.h"
#include "editing/OsmNotes.h"
#include "editing/OsmPoiEdits.h"
#include "editing/OsmBulkUpload.h"
#include "editing/OsmGpxUpload.h"
#include "backup/CloudBackup.h"
#include "offline-maps/MapDownloads.h"
#include "map/MapView.h"
#include "search/MapSearch.h"
#include "desktop/MapCoreSession.h"
#include "imagery/StreetImageryLayer.h"
#include "backup/PlaceBackup.h"
#include "plugins/PluginPackages.h"
#include "search/NavigationHistoryRecorder.h"
#include "search/SearchHistory.h"
#include "tracks/recording/TrackRecorder.h"
#include "tracks/Tracks.h"
#include "articles/TravelGuide.h"
#include "help/HelpContent.h"
#include "settings/InterfaceLocale.h"
#include "storage/StorageLocation.h"
#include "weather/WeatherForecast.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QEventLoop>
#include <QProcess>
#include <QSettings>
#include <QDBusConnection>
#include <QFileInfo>
#include <QStandardPaths>
#include <QMediaPlayer>
#include <QAudioOutput>
#include "routing/announcements/NavigationSpeech.h"
#include "routing/announcements/PointCuePlayer.h"
#include <QTranslator>
#include "desktop/ScreenWake.h"
#include "desktop/BackgroundNotifications.h"
#include "desktop/PhonePalette.h"
#include <memory>
#include <QWindow>
#include <QUrl>

namespace {
bool prepareStorage(StorageLocation &storage, bool liveUpdateOnly)
{
    if (!storage.pending() && storage.available())
        return true;
    if (liveUpdateOnly) {
        qCritical("The selected storage is unavailable or has a pending migration.");
        return false;
    }
    QQmlApplicationEngine recovery;
    recovery.rootContext()->setContextProperty(QStringLiteral("storage"), &storage);
    recovery.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/StorageMigrationWindow.qml")));
    if (recovery.rootObjects().isEmpty())
        return false;
    auto *window = qobject_cast<QWindow *>(recovery.rootObjects().first());
    if (!window)
        return false;
    QEventLoop wait;
    QObject::connect(window, &QWindow::visibleChanged, &wait, [&wait](bool visible) {
        if (!visible)
            wait.quit();
    });
    if (window->isVisible())
        wait.exec();
    return window->property("continueStartup").toBool() && storage.available();
}

enum class DownloadMode { Interactive, LiveOnly };

MapDownloads startupDownloads(const QString &directory, const QUrl &fixture, DownloadMode mode)
{
    // Let MapDownloads supply production endpoints. The timer never loads a catalog.
    if (fixture.isEmpty()) {
        if (mode == DownloadMode::LiveOnly)
            return MapDownloads(directory, {});
        return MapDownloads(directory);
    }
    const auto catalog = mode == DownloadMode::LiveOnly
        ? QUrl() : fixture.resolved(QUrl(QStringLiteral("/get_indexes?gzip")));
    return MapDownloads(directory, catalog, fixture.resolved(QUrl(QStringLiteral("/download"))),
                        fixture.resolved(QUrl(QStringLiteral("/check_live"))));
}

int checkLiveUpdates(QGuiApplication &app, StorageLocation &storage, QSettings &settings, const QUrl &liveFixture)
{
    int result = EXIT_FAILURE;
    {
        const auto directory = QDir(storage.dataPath()).filePath(QStringLiteral("maps"));
        auto downloads = startupDownloads(directory, liveFixture, DownloadMode::LiveOnly);
        if (!liveFixture.isEmpty())
            downloads.setWifiConnectionProvider([] { return false; });
        downloads.setSettings(settings);
        QObject::connect(&downloads, &MapDownloads::dueLiveUpdatesFinished, &app, [&] {
            result = settings.status() == QSettings::NoError && !downloads.dueLiveUpdatesFailed()
                ? EXIT_SUCCESS : EXIT_FAILURE;
            app.quit();
        });
        downloads.runDueLiveUpdatesOnce();
        app.exec();
    }
    return result;
}

void connectPointCues(RoutePlanner *planner, QQmlApplicationEngine &engine)
{
    // Android stops the command player on mute or provider changes,
    // but its separate SoundPool continues already-started cues.
    auto *pointCue = new PointCuePlayer([](QObject *parent) -> QObject * {
        auto *player = new QMediaPlayer(parent);
        player->setAudioOutput(new QAudioOutput(player));
        QObject::connect(player, &QMediaPlayer::mediaStatusChanged, player,
                         [player](QMediaPlayer::MediaStatus status) {
            if (status == QMediaPlayer::EndOfMedia || status == QMediaPlayer::InvalidMedia)
                player->deleteLater();
        });
        QObject::connect(player, &QMediaPlayer::errorOccurred, player,
                         [player](QMediaPlayer::Error, const QString &) { player->deleteLater(); });
        player->setSource(QUrl(QStringLiteral("qrc:/direction-sounds/waypoint-ding.ogg")));
        player->play();
        return player;
    }, &engine);
    QObject::connect(planner, &RoutePlanner::playPointCue, &engine, [planner, pointCue] {
        pointCue->play(planner->voiceMuted(), planner->voiceProvider() != QStringLiteral("disabled"));
    });
}

void restoreJourney(MapView *map, RoutePlanner *planner, Tracks &tracks, MapLocation &location)
{
    const auto restoreNavigation = [map, planner, &tracks, &location] {
        if (!map->mapsLoading())
            planner->restoreNavigation(&tracks, location.fix());
    };
    QObject::connect(map, &MapView::mapsLoadingChanged, map, restoreNavigation);
    QObject::connect(map, &MapView::openedMapsChanged, map, restoreNavigation);
    QObject::connect(&location, &MapLocation::fixChanged, map, restoreNavigation);
    restoreNavigation();
    // A restored journey needs a location even when no widget
    // or other workflow has requested position updates yet.
    if (planner->resumePending())
        location.startUpdates();
}

void activateWindow(QObject *window, const QByteArray &token)
{
    if (auto *w = qobject_cast<QWindow *>(window)) {
        w->show();
        w->raise();
        // Qt Wayland's requestActivate consumes the standard
        // launcher token from the environment synchronously.
        const auto previousToken = qgetenv("XDG_ACTIVATION_TOKEN");
        if (!token.isEmpty())
            qputenv("XDG_ACTIVATION_TOKEN", token);
        w->requestActivate();
        if (!token.isEmpty()) {
            if (previousToken.isEmpty())
                qunsetenv("XDG_ACTIVATION_TOKEN");
            else
                qputenv("XDG_ACTIVATION_TOKEN", previousToken);
        }
    }
}

void dispatchLaunch(const DesktopLaunch &launch, QObject *window, MapView *map, Tracks &tracks,
                    TravelGuide &travelGuide, MapDownloads &downloads, bool warm)
{
    const auto &inputs = launch.inputs;
    const auto &requested = launch.actions;
    QStringList importErrors;
    for (const auto &file : inputs.trackFiles) {
        if (!tracks.importGpx(file))
            importErrors.append(QObject::tr("%1: %2").arg(file.fileName(), tracks.error()));
    }
    for (const auto &book : inputs.travelBooks) {
        if (!travelGuide.addBook(book))
            importErrors.append(QObject::tr("%1: %2").arg(book.fileName(), travelGuide.error()));
    }
    if (warm && !inputs.maps.isEmpty()) {
        QList<QUrl> urls;
        for (const auto &entry : inputs.maps)
            urls.append(entry.toUrl());
        for (const auto &entry : downloads.installedMaps())
            if (!urls.contains(entry))
                urls.append(entry);
        map->openMaps(urls);
    }
    const bool hasMapLink = inputs.link || !inputs.navigationUrl.isEmpty();
    if (!inputs.travelBooks.isEmpty() && !travelGuide.books().isEmpty()
        && !hasMapLink && requested.isEmpty() && inputs.trackFiles.isEmpty())
        QMetaObject::invokeMethod(window, "openTravelGuide");
    if (!requested.isEmpty()) {
        QMetaObject::invokeMethod(window, "launchShortcut",
                                  Q_ARG(QVariant, requested.first()));
    }
    if (!inputs.trackFiles.isEmpty() && !hasMapLink && requested.isEmpty())
        QMetaObject::invokeMethod(window, "openMyPlaces", Q_ARG(QVariant, QVariant(1)));
    if (!importErrors.isEmpty())
        QMetaObject::invokeMethod(window, "reportImportErrors",
                                  Q_ARG(QVariant, QVariant(importErrors.join(u'\n'))));
    if (inputs.link) {
        const QVariantMap target = inputs.link->toTarget();
        QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(target)));
    } else if (!inputs.navigationUrl.isEmpty()) {
        const QVariantMap target{{QStringLiteral("navigationUrl"), inputs.navigationUrl}};
        QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(target)));
    }
    if (!inputs.backupFile.isEmpty())
        QMetaObject::invokeMethod(window, "openExternalBackup",
                                  Q_ARG(QVariant, QVariant(inputs.backupFile)),
                                  Q_ARG(QVariant, QVariant(inputs.backupFile.fileName())));
}

void connectAverageSpeed(MapLocation &location, AverageSpeed &averageSpeed, ApplicationProfiles &profiles)
{
    QObject::connect(&location, &MapLocation::deviceFixChanged, &averageSpeed,
                     [&averageSpeed](const QGeoPositionInfo &fix) {
        averageSpeed.addFix(fix, QDateTime::currentMSecsSinceEpoch());
    });
    const auto startAverageLocation = [&profiles, &location] {
        for (const auto &entry : profiles.widgets()) {
            const auto widget = entry.toMap();
            if (widget.value(QStringLiteral("id")) == QLatin1String("average_speed")
                && widget.value(QStringLiteral("enabled")).toBool()) {
                location.startUpdates();
                break;
            }
        }
    };
    QObject::connect(&profiles, &ApplicationProfiles::widgetsChanged, &location, startAverageLocation);
    QObject::connect(&profiles, &ApplicationProfiles::activeChanged, &location, startAverageLocation);
    startAverageLocation();
}

void connectLiveMonitoring(MapLocation &location, MapView &map, LiveMonitoring &monitoring,
                           TrackRecorder &recorder, DeviceBattery &battery, MapMarkers &markers)
{
    // The map owns the planner. The recording services outlive the QML engine.
    QObject::connect(&location, &MapLocation::deviceFixProcessed, &map,
                     [&map, &monitoring, &recorder, &battery, &markers](const QGeoPositionInfo &fix, bool displayed) {
        if (!monitoring.acceptsFix(fix, recorder))
            return;
        LiveMonitoring::Navigation navigation;
        battery.refresh();
        navigation.batteryLevel = battery.percentage();
        if (const auto *progress = displayed ? map.routePlanner()->progressForFix(fix) : nullptr) {
            navigation.setRoute(progress->remainingSeconds, progress->secondsToStop,
                                progress->remaining, progress->remainingToStop);
        } else {
            navigation.remainingDistance = LiveMonitoring::distanceToMarker(fix.coordinate(),
                                                                            markers.firstActiveLocation());
        }
        monitoring.reportFix(fix, recorder.minimumDistance(), navigation);
    });
}

void connectWeatherDownloads(MapDownloads &downloads, WeatherForecast &weather)
{
    downloads.setLocalOperationGuard([&weather](const QUrl &file) { return weather.localRemovalError(file); });
    downloads.setWeatherReplacementHooks([&weather](const QUrl &file) { return weather.beginCatalogReplacement(file); },
                                         [&weather](bool installed) { weather.finishCatalogReplacement(installed); });
    QObject::connect(&downloads, &MapDownloads::mapRemoved, &weather, &WeatherForecast::localFileRemoved);
}

void connectDownloadedCatalogs(MapDownloads &downloads, TravelGuide &travelGuide, Astronomy &astronomy,
                               const QDir &dataDir)
{
    const auto addDownloadedTravelBook = [&travelGuide](const QUrl &file) {
        if (file.fileName().endsWith(QLatin1String(".travel.obf"), Qt::CaseInsensitive))
            travelGuide.addBook(file);
    };
    QObject::connect(&downloads, &MapDownloads::mapInstalled, &travelGuide, addDownloadedTravelBook);
    QObject::connect(&downloads, &MapDownloads::mapInstalled, &astronomy, [&astronomy](const QUrl &file) {
        if (file.fileName().endsWith(QLatin1String(".stardb"), Qt::CaseInsensitive))
            astronomy.loadCatalog(file);
    });
    QObject::connect(&downloads, &MapDownloads::mapRemoved, &astronomy, &Astronomy::removeCatalog);
    QObject::connect(&downloads, &MapDownloads::mapRemoved, &travelGuide, [&travelGuide](const QUrl &file) {
        if (file.fileName().endsWith(QLatin1String(".travel.obf"), Qt::CaseInsensitive))
            travelGuide.removeBook(file);
    });
    const QDir offlineMaps(dataDir.filePath(QStringLiteral("maps")));
    for (const auto &name : offlineMaps.entryList({QStringLiteral("*.travel.obf")}, QDir::Files | QDir::Readable))
        addDownloadedTravelBook(QUrl::fromLocalFile(offlineMaps.absoluteFilePath(name)));
}

QStringList prepareGuiArguments(int argc, char **argv)
{
    // The timer entry point must not require a display server.
    for (int i = 1; i < argc; ++i) {
        if (QByteArray(argv[i]) == "--check-due-live-updates")
            qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    MapView::configureGraphics();

    QStringList originalArguments;
    for (int i = 1; i < argc; ++i)
        originalArguments.append(QString::fromLocal8Bit(argv[i]));
    return originalArguments;
}

bool configurePalette(const QStringList &originalArguments, std::unique_ptr<PhonePalette> &phonePalette)
{
    const bool flatpak = !qgetenv("FLATPAK_ID").isEmpty();
    const QByteArray breezePreview = qgetenv("OSMLIN_BREEZE_PREVIEW");
    if (!breezePreview.isEmpty())
        return PhonePalette::applyBreezePreview(breezePreview);
    const bool managePalette = PhonePalette::shouldManage(qEnvironmentVariable("XDG_CURRENT_DESKTOP"),
                                   qgetenv("QT_QUICK_CONTROLS_STYLE"),
                                   qgetenv("QT_QPA_PLATFORMTHEME"),
                                   originalArguments,
                                   qgetenv("OSMLIN_FOLLOW_SYSTEM_PALETTE"),
                                   QCoreApplication::testAttribute(Qt::AA_SetPalette),
                                   qgetenv("QT_QUICK_CONTROLS_CONF"), flatpak);
    if (flatpak && managePalette)
        QQuickStyle::setStyle(QStringLiteral("org.kde.breeze"));
    phonePalette = std::make_unique<PhonePalette>(nullptr, std::function<void()>{},
                                                  flatpak && managePalette, managePalette);
    return true;
}

void configureApplication(QGuiApplication &app)
{
    app.setQuitOnLastWindowClosed(false);
    app.setApplicationName(QStringLiteral("osmlin"));
    app.setOrganizationName(QStringLiteral("osmlin"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));
    app.setDesktopFileName(qEnvironmentVariable("FLATPAK_ID", QStringLiteral("osmlin")));
    const QLocale locale = interfaceLocale(
        QSettings().value(QStringLiteral("localization/preferredLocale")).toString(), QLocale::system());
    QLocale::setDefault(locale);
    app.setLayoutDirection(locale.textDirection());
}

} // namespace

int main(int argc, char **argv)
{
    if (argc == 2 && QByteArray(argv[1]) == "--native-router")
        return NativeRouter::serve(argc, argv, QStringLiteral(OSMLIN_RESOURCES_BUNDLE));
    // The launcher grants this single-use token to this process, even when it
    // merely forwards the request to an already-running window.
    const QByteArray activationToken = qgetenv("XDG_ACTIVATION_TOKEN");
    const auto originalArguments = prepareGuiArguments(argc, argv);
    QGuiApplication app(argc, argv);
    std::unique_ptr<PhonePalette> phonePalette;
    if (!configurePalette(originalArguments, phonePalette))
        return EXIT_FAILURE;
    configureApplication(app);

    QTranslator translator;
    if (translator.load(QLocale(), QStringLiteral("osmlin"), QStringLiteral("_"), QStringLiteral(":/i18n")))
        app.installTranslator(&translator);

    auto launch = DesktopLaunch::parse(app);
    if (!launch)
        return EXIT_FAILURE;
    auto &inputs = launch->inputs;
    auto &requested = launch->actions;
    const bool liveUpdateOnly = launch->liveUpdateOnly;
    const auto &downloadFixture = launch->downloadFixture;
    const auto &liveFixture = launch->liveFixture;
    const bool hasArguments = launch->hasArguments;

    QSettings settings;
    DesktopActivation activation(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
    const auto activationResult = activation.start(!liveUpdateOnly,
        !liveUpdateOnly && downloadFixture.isEmpty(), inputs.activationArguments, requested, activationToken);
    if (activationResult == DesktopActivation::StartResult::Forwarded)
        return EXIT_SUCCESS;
    if (activationResult == DesktopActivation::StartResult::Failed)
        return EXIT_FAILURE;
    StorageLocation storage(settings, QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    if (!prepareStorage(storage, liveUpdateOnly))
        return EXIT_FAILURE;

    const MapCoreSession core(
        QCoreApplication::applicationDirPath() + QStringLiteral(OSMLIN_RESOURCES_BUNDLE), storage.dataPath());
    if (!core.isInitialized())
        return EXIT_FAILURE;

    if (liveUpdateOnly)
        return checkLiveUpdates(app, storage, settings, liveFixture);

    int result = EXIT_FAILURE;
    bool restartForStorage = false;
    bool ranGui = false;
    const auto runStartKey = QStringLiteral("diagnostics/currentRunStarted");
    const auto previousRunStarted = settings.value(runStartKey).toDateTime();
    {
        const QDir dataDir(storage.dataPath());
        if (!PlaceBackup::recoverResources(dataDir.filePath(QStringLiteral("backup-metadata.json.restore")),
                                           dataDir.filePath(QStringLiteral("maps")),
                                           dataDir.filePath(QStringLiteral("rendering")))) {
            qCritical("Could not recover interrupted backup resources; refusing to start.");
            return 1;
        }
        const QDir cacheDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
        Astronomy astronomy(settings);
        ApplicationProfiles profiles(settings);
        BundledPlugins plugins(settings, &profiles);
        PluginPackages pluginPackages(dataDir.filePath(QStringLiteral("plugin-packages")));
        MediaNotes mediaNotes(storage.mediaPath(), settings, profiles);
        MediaCapture mediaCapture(mediaNotes);
        OnlineRasterSources onlineRasterSources(dataDir.filePath(QStringLiteral("tile-sources.xml")),
                                                cacheDir.filePath(QStringLiteral("online-tiles")));
        auto downloads = startupDownloads(dataDir.filePath(QStringLiteral("maps")), downloadFixture,
                                          DownloadMode::Interactive);
        downloads.setSettings(settings);
        const auto installed = downloads.installedMaps();
        if (!inputs.maps.isEmpty()) {
            for (const auto &file : installed) {
                if (!inputs.maps.contains(file))
                    inputs.maps.append(file);
            }
        }
        Favorites favorites(dataDir.filePath(QStringLiteral("favorites/favorites.gpx")));
        mediaNotes.setFavorites(&favorites);
        RoutePlaces routePlaces(settings, profiles, favorites);
        SearchHistory searchHistory(dataDir.filePath(QStringLiteral("search-history.json")), &settings);
        SearchHistory navigationHistory(dataDir.filePath(QStringLiteral("navigation-history.json")), &settings, nullptr,
                                       SearchHistory::Source::Navigation);
        LinkedGpxArchive::recover(dataDir.filePath(QStringLiteral("markers.json")));
        Tracks tracks(dataDir.filePath(QStringLiteral("tracks")));
        QObject::connect(&downloads, &MapDownloads::mapInstalled, &tracks, &Tracks::refreshDownloadedTrack);
        QObject::connect(&downloads, &MapDownloads::mapRemoved, &tracks, &Tracks::refreshDownloadedTrack);
        QObject::connect(&tracks, &Tracks::tracksRelocated, &profiles, &ApplicationProfiles::relocateQuickActionTracks);
        PlaceBackup placeBackup(favorites, tracks, &profiles);
        placeBackup.setMapDirectory(dataDir.filePath(QStringLiteral("maps")));
        placeBackup.setMetadataFile(dataDir.filePath(QStringLiteral("backup-metadata.json")));
        placeBackup.setSearchHistory(&searchHistory);
        placeBackup.setNavigationHistory(&navigationHistory);
        placeBackup.setStyleDirectory(dataDir.filePath(QStringLiteral("rendering")));
        MapMarkers markers(dataDir.filePath(QStringLiteral("markers.json")), &favorites, &tracks);
        QObject::connect(&downloads, &MapDownloads::localOperationsRefreshing, &markers, &MapMarkers::beginLocalOperationsRefresh);
        QObject::connect(&downloads, &MapDownloads::gpxMetadataChanged, &markers, &MapMarkers::reloadAfterGpxMove);
        const bool sandboxed = QFileInfo::exists(QStringLiteral("/.flatpak-info"));
        auto *positions = new LinuxPositionSource(sandboxed);
        MapLocation location(positions);
        if (sandboxed) {
            QObject::connect(positions, &LinuxPositionSource::resumed, &location, [&location] {
                location.prepareForSleep(true);
                location.prepareForSleep(false);
            });
        } else {
            QDBusConnection::systemBus().connect(QStringLiteral("org.freedesktop.login1"),
                QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"),
                QStringLiteral("PrepareForSleep"), &location, SLOT(prepareForSleep(bool)));
        }
        AverageSpeed averageSpeed;
        connectAverageSpeed(location, averageSpeed, profiles);
        NavigationInfo navigationInfo(location, profiles, settings);
        OsmAccount osmAccount(qEnvironmentVariable("OSMLIN_OSM_CLIENT_ID"));
        OsmGpxUpload osmGpxUpload(tracks, osmAccount, settings);
        OsmNotes osmNotes(dataDir.filePath(QStringLiteral("osm/notes.json")), settings,
                          QUrl(QStringLiteral("https://api.openstreetmap.org/api/0.6/notes")), &osmAccount);
        StreetImageryLayer panoramax(settings, &profiles);
        StreetImageryLayer mapillary(StreetImageryLayer::MapillaryProvider, settings, &profiles,
                                     qEnvironmentVariable("OSMLIN_MAPILLARY_ACCESS_TOKEN"));
        OsmPoiEdits osmPoiEdits(dataDir.filePath(QStringLiteral("osm/poi-edits.sqlite")), &osmAccount);
        OsmBulkUpload osmBulkUpload(osmNotes, osmPoiEdits);
        CloudBackup cloudBackup(settings);
        cloudBackup.setLocalBackup(placeBackup);
        osmNotes.setProfile(profiles.active());
        QObject::connect(&profiles, &ApplicationProfiles::activeChanged, &osmNotes, [&] {
            osmNotes.setProfile(profiles.active());
        });
        TravelGuide travelGuide(settings);
        connectDownloadedCatalogs(downloads, travelGuide, astronomy, dataDir);
        HelpContent helpContent(dataDir.filePath(QStringLiteral("help-cache")));
        WeatherForecast weather(settings, dataDir.filePath(QStringLiteral("weather")), {}, nullptr, &profiles);
        connectWeatherDownloads(downloads, weather);
        HeartRateSensor heartRateSensor(settings, profiles);
        AntHeartRateSensor antHeartRateSensor;
        AisReceiver aisReceiver(settings);
        CyclingSensor cyclingSensor(settings);
        CyclingSensor runningSensor(settings, CyclingSensor::Running);
        CyclingSensor powerSensor(settings, CyclingSensor::Power);
        CyclingSensor temperatureSensor(settings, CyclingSensor::Temperature);
        Obd2Adapter obd2Adapter(settings);
        TrackRecorder recorder(tracks, location, dataDir.filePath(QStringLiteral("recording.sqlite")),
                               &settings, &profiles,
                               [&] { return RecordingSensors::heartRate(heartRateSensor, antHeartRateSensor); },
                               [&] {
            return RecordingSensors::motion(profiles.routingProfile(), heartRateSensor, cyclingSensor, runningSensor);
        });
        LiveMonitoring liveMonitoring(settings, profiles);
        DeviceBattery battery;
        DesktopScreenWake screenWakeBackend;
        ScreenWake screenWake(profiles, screenWakeBackend);
        BackgroundNotifications backgroundNotifications;
        SatelliteStatus satellites;
        auto navigationSpeechOwner = std::make_unique<NavigationSpeech>(dataDir.filePath(QStringLiteral("maps")));
        QObject::connect(&recorder, &TrackRecorder::stateChanged, &liveMonitoring, [&] {
            liveMonitoring.setRecording(recorder.state() == TrackRecorder::Recording);
        });
        QQmlApplicationEngine engine;
        engine.setInitialProperties({
            {QStringLiteral("helpContent"), QVariant::fromValue(&helpContent)},
            {QStringLiteral("startupMaps"), inputs.maps},
            {QStringLiteral("previousRunStarted"), previousRunStarted},
            {QStringLiteral("openDashboardOnStartup"), !hasArguments && requested.isEmpty()},
            {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
            {QStringLiteral("firstRun"), !settings.value(QStringLiteral("firstRun/completed"), false).toBool()
                 && installed.isEmpty() && !hasArguments && requested.isEmpty()},
            {QStringLiteral("astronomy"), QVariant::fromValue(&astronomy)},
            {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
            {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
            {QStringLiteral("pluginPackages"), QVariant::fromValue(&pluginPackages)},
            {QStringLiteral("mediaNotes"), QVariant::fromValue(&mediaNotes)},
            {QStringLiteral("mediaCapture"), QVariant::fromValue(&mediaCapture)},
            {QStringLiteral("navigationInfo"), QVariant::fromValue(&navigationInfo)},
            {QStringLiteral("heartRateSensor"), QVariant::fromValue(&heartRateSensor)},
            {QStringLiteral("antHeartRateSensor"), QVariant::fromValue(&antHeartRateSensor)},
            {QStringLiteral("aisReceiver"), QVariant::fromValue(&aisReceiver)},
            {QStringLiteral("cyclingSensor"), QVariant::fromValue(&cyclingSensor)},
            {QStringLiteral("runningSensor"), QVariant::fromValue(&runningSensor)},
            {QStringLiteral("powerSensor"), QVariant::fromValue(&powerSensor)},
            {QStringLiteral("temperatureSensor"), QVariant::fromValue(&temperatureSensor)},
            {QStringLiteral("obd2Adapter"), QVariant::fromValue(&obd2Adapter)},
            {QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
            {QStringLiteral("onlineRasterSources"), QVariant::fromValue(&onlineRasterSources)},
            {QStringLiteral("osmNotes"), QVariant::fromValue(&osmNotes)},
            {QStringLiteral("panoramax"), QVariant::fromValue(&panoramax)},
            {QStringLiteral("mapillary"), QVariant::fromValue(&mapillary)},
            {QStringLiteral("osmPoiEdits"), QVariant::fromValue(&osmPoiEdits)},
            {QStringLiteral("osmBulkUpload"), QVariant::fromValue(&osmBulkUpload)},
            {QStringLiteral("osmGpxUpload"), QVariant::fromValue(&osmGpxUpload)},
            {QStringLiteral("cloudBackup"), QVariant::fromValue(&cloudBackup)},
            {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
            {QStringLiteral("routePlaces"), QVariant::fromValue(&routePlaces)},
            {QStringLiteral("placeBackup"), QVariant::fromValue(&placeBackup)},
            {QStringLiteral("markers"), QVariant::fromValue(&markers)},
            {QStringLiteral("searchHistory"), QVariant::fromValue(&searchHistory)},
            {QStringLiteral("navigationHistory"), QVariant::fromValue(&navigationHistory)},
            {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
            {QStringLiteral("location"), QVariant::fromValue(&location)},
            {QStringLiteral("averageSpeed"), QVariant::fromValue(&averageSpeed)},
            {QStringLiteral("recorder"), QVariant::fromValue(&recorder)},
            {QStringLiteral("liveMonitoring"), QVariant::fromValue(&liveMonitoring)},
            {QStringLiteral("deviceBattery"), QVariant::fromValue(&battery)},
            {QStringLiteral("backgroundNotifications"), QVariant::fromValue(&backgroundNotifications)},
            {QStringLiteral("satelliteStatus"), QVariant::fromValue(&satellites)},
            {QStringLiteral("travelGuide"), QVariant::fromValue(&travelGuide)},
            {QStringLiteral("weather"), QVariant::fromValue(&weather)}
        });
        engine.loadFromModule(QStringLiteral("Osmlin"), QStringLiteral("Main"));
        if (!engine.rootObjects().isEmpty()) {
            if (auto *wakeWindow = qobject_cast<QWindow *>(engine.rootObjects().constFirst())) {
                screenWake.setVisible(wakeWindow->isVisible());
                QObject::connect(wakeWindow, &QWindow::visibleChanged, &screenWake, &ScreenWake::setVisible);
            }
            auto *map = engine.rootObjects().constFirst()->findChild<MapView *>();
            if (map) {
                map->setMapDownloads(&downloads);
                map->setMapStyleDirectory(dataDir.filePath(QStringLiteral("rendering")));
                pluginPackages.restoreEnabledStyles(*map, settings, &onlineRasterSources, &profiles, &downloads);
                map->search()->setSettings(settings);
                auto *planner = map->routePlanner();
                auto *search = map->search();
                navigationSpeechOwner->attach(planner, &navigationInfo, &profiles, &screenWake, map);
                new NavigationHistoryRecorder(planner, &navigationHistory,
                    [search](const QPointF &point, NavigationHistoryRecorder::Completion complete) {
                        search->lookupAddress(point, std::move(complete));
                    }, map);
                const auto refreshVoiceProviders = [owner = navigationSpeechOwner.get()] {
                    owner->refreshProviders();
                };
                refreshVoiceProviders();
                QObject::connect(&downloads, &MapDownloads::stateChanged, &engine, refreshVoiceProviders);
                routePlaces.setPlanner(planner);
                routePlaces.setSearch(map->search());
                planner->setSettings(settings);
                placeBackup.setRoutePlanner(planner);
                navigationInfo.setRoutePlanner(planner);
                connectLiveMonitoring(location, *map, liveMonitoring, recorder, battery, markers);
                navigationSpeechOwner->connectSignals(&engine);
                connectPointCues(planner, engine);
                MapSession session(*map, settings, &profiles, &onlineRasterSources);
                if (inputs.maps.isEmpty())
                    session.restore(installed);
                if (inputs.navigationUrl.isEmpty())
                    restoreJourney(map, planner, tracks, location);
                auto *window = engine.rootObjects().constFirst();
                dispatchLaunch(*launch, window, map, tracks, travelGuide, downloads, false);
                // Destroy accepted clients before the referenced services leave scope.
                QObject activationContext;
                activation.setReady(&activationContext, [&](const QStringList &args, const QStringList &actions,
                                                 const QByteArray &token) {
                    if (!LaunchInputs::acceptsShortcut(actions)
                        || !inputs.parse(args))
                        return false;
                    requested = actions;
                    dispatchLaunch(*launch, window, map, tracks, travelGuide, downloads, true);
                    activateWindow(window, token);
                    return true;
                });
                settings.setValue(runStartKey, QDateTime::currentDateTimeUtc());
                settings.sync();
                ranGui = true;
                app.setQuitOnLastWindowClosed(true);
                result = app.exec();
                restartForStorage = window->property("restartForStorage").toBool();
            }
        }
    }

    if (ranGui) {
        settings.remove(runStartKey);
        settings.sync();
    }
    if (restartForStorage) {
        // The new process can migrate immediately, so flush the old session's
        // map and profile paths before releasing the single-instance lock.
        settings.sync();
        if (settings.status() != QSettings::NoError) {
            qCritical("Could not save settings before restarting. Open osmlin again to retry.");
            return EXIT_FAILURE;
        }
        activation.release();
        if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), {})) {
            qCritical("Could not restart osmlin. Open it again to copy the selected storage.");
            return EXIT_FAILURE;
        }
    }
    return result;
}
