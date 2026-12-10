#include <OsmAndCore/QtExtensions.h>

#include "settings/ApplicationProfiles.h"
#include "astronomy/Astronomy.h"
#include "widgets/AverageSpeed.h"
#include "plugins/BundledPlugins.h"
#include "widgets/DeviceBattery.h"
#include "location/SatelliteStatus.h"
#include "places/Favorites.h"
#include "routing/RoutePlaces.h"
#include "desktop/GeoLink.h"
#include "desktop/LaunchFile.h"
#include "location/MapLocation.h"
#include "places/MapMarkers.h"
#include "places/LinkedGpxArchive.h"
#include "media/MediaCapture.h"
#include "media/MediaNotes.h"
#include "routing/NavigationInfo.h"
#include "sensors/HeartRateSensor.h"
#include "sensors/AntHeartRateSensor.h"
#include "marine/AisReceiver.h"
#include "sensors/CyclingSensor.h"
#include "tracks/LiveMonitoring.h"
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
#include "imagery/StreetImageryLayer.h"
#include "backup/PlaceBackup.h"
#include "plugins/PluginPackages.h"
#include "search/NavigationHistoryRecorder.h"
#include "search/SearchHistory.h"
#include "tracks/TrackRecorder.h"
#include "tracks/Tracks.h"
#include "articles/TravelGuide.h"
#include "help/HelpContent.h"
#include "settings/InterfaceLocale.h"
#include "storage/StorageLocation.h"
#include "weather/WeatherForecast.h"

#include <QCommandLineParser>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QEventLoop>
#include <QLockFile>
#include <QProcess>
#include <QSettings>
#include <QDBusConnection>
#include <QStandardPaths>
#include <QTextToSpeech>
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QTemporaryDir>
#include "routing/RecordedVoice.h"
#include "routing/PointCuePlayer.h"
#include <QTranslator>
#include "desktop/ScreenWake.h"
#include "desktop/BackgroundNotifications.h"
#include "desktop/PhonePalette.h"
#include <memory>
#include <QWindow>
#include <QAccessible>
#include <QUrl>
#include <QLocalServer>
#include <QLocalSocket>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>

#include <OsmAndCore.h>
#include <OsmAndCore/CoreResourcesEmbeddedBundle.h>

namespace {

std::unique_ptr<QTextToSpeech> navigationSpeech(const QString &provider)
{
    const auto engines = QTextToSpeech::availableEngines();
    if (provider != QStringLiteral("auto")) {
        if (!engines.contains(provider))
            return {};
        auto engine = std::make_unique<QTextToSpeech>(provider);
        return engine->state() == QTextToSpeech::Error ? nullptr : std::move(engine);
    }
    for (const auto &name : {QStringLiteral("speechd"), QStringLiteral("flite")}) {
        if (!engines.contains(name))
            continue;
        auto engine = std::make_unique<QTextToSpeech>(name);
        if (engine->state() != QTextToSpeech::Error)
            return engine;
    }
    return {};
}
}

int main(int argc, char **argv)
{
    // The launcher grants this single-use token to this process, even when it
    // merely forwards the request to an already-running window.
    const QByteArray activationToken = qgetenv("XDG_ACTIVATION_TOKEN");
    // The timer entry point must not require a display server.
    for (int i = 1; i < argc; ++i) {
        if (QByteArray(argv[i]) == "--check-due-live-updates")
            qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    MapView::configureGraphics();

    QStringList originalArguments;
    for (int i = 1; i < argc; ++i)
        originalArguments.append(QString::fromLocal8Bit(argv[i]));
    QGuiApplication app(argc, argv);
    std::unique_ptr<PhonePalette> phonePalette;
    const bool flatpak = !qgetenv("FLATPAK_ID").isEmpty();
    const QByteArray breezePreview = qgetenv("OSMLIN_BREEZE_PREVIEW");
    if (!breezePreview.isEmpty()) {
        if (!PhonePalette::applyBreezePreview(breezePreview))
            return EXIT_FAILURE;
    } else if (PhonePalette::shouldManage(qEnvironmentVariable("XDG_CURRENT_DESKTOP"),
                                   qgetenv("QT_QUICK_CONTROLS_STYLE"),
                                   qgetenv("QT_QPA_PLATFORMTHEME"),
                                   originalArguments,
                                   qgetenv("OSMLIN_FOLLOW_SYSTEM_PALETTE"),
                                   QCoreApplication::testAttribute(Qt::AA_SetPalette),
                                   qgetenv("QT_QUICK_CONTROLS_CONF"), flatpak)) {
        const bool breeze = flatpak;
        if (breeze)
            QQuickStyle::setStyle(QStringLiteral("org.kde.breeze"));
        phonePalette = std::make_unique<PhonePalette>(nullptr, std::function<void()>{}, breeze);
    }
    app.setQuitOnLastWindowClosed(false);
    app.setApplicationName(QStringLiteral("osmlin"));
    app.setOrganizationName(QStringLiteral("osmlin"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));
    app.setDesktopFileName(qEnvironmentVariable("FLATPAK_ID", QStringLiteral("osmlin")));
    const QLocale locale = interfaceLocale(
        QSettings().value(QStringLiteral("localization/preferredLocale")).toString(), QLocale::system());
    QLocale::setDefault(locale);
    app.setLayoutDirection(locale.textDirection());

    QTranslator translator;
    if (translator.load(QLocale(), QStringLiteral("osmlin"), QStringLiteral("_"), QStringLiteral(":/i18n")))
        app.installTranslator(&translator);

    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("Offline maps for Linux"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("input"), QObject::tr("OBF maps, GPX tracks, Wikivoyage books, one OsmAnd backup or one map link"),
                                 QStringLiteral("[input…]"));
    const QCommandLineOption shortcutOption(QStringLiteral("shortcut"),
        QObject::tr("Open a launcher action."), QStringLiteral("action"));
    parser.addOption(shortcutOption);
    const QCommandLineOption liveUpdateOption(QStringLiteral("check-due-live-updates"),
        QObject::tr("Check due live updates once without opening a window."));
    parser.addOption(liveUpdateOption);
    const QCommandLineOption liveFixtureOption(QStringLiteral("live-update-local-fixture"),
        QObject::tr("Use a loopback HTTP fixture for the one-shot live update check."), QStringLiteral("url"));
    parser.addOption(liveFixtureOption);
    const QCommandLineOption downloadFixtureOption(QStringLiteral("download-local-fixture"),
        QObject::tr("Use a loopback HTTP fixture for offline map downloads."), QStringLiteral("url"));
    parser.addOption(downloadFixtureOption);
    parser.process(app);
    const bool liveUpdateOnly = parser.isSet(liveUpdateOption);
    QUrl downloadFixture;
    if (parser.isSet(downloadFixtureOption)) {
        downloadFixture = QUrl(parser.value(downloadFixtureOption));
        if (liveUpdateOnly || downloadFixture.scheme() != u"http"
            || (downloadFixture.host() != u"127.0.0.1" && downloadFixture.host() != u"::1")
            || !downloadFixture.userInfo().isEmpty() || downloadFixture.hasQuery() || downloadFixture.hasFragment()) {
            qCritical("The download fixture must be a loopback HTTP URL used with the graphical app.");
            return EXIT_FAILURE;
        }
    }
    QUrl liveFixture;
    if (parser.isSet(liveFixtureOption)) {
        liveFixture = QUrl(parser.value(liveFixtureOption));
        if (!liveUpdateOnly || liveFixture.scheme() != u"http"
            || (liveFixture.host() != u"127.0.0.1" && liveFixture.host() != u"::1")
            || !liveFixture.userInfo().isEmpty() || liveFixture.hasQuery() || liveFixture.hasFragment()) {
            qCritical("The live-update fixture must be a loopback HTTP URL used with the one-shot check.");
            return EXIT_FAILURE;
        }
    }
    if (liveUpdateOnly && (!parser.positionalArguments().isEmpty() || parser.isSet(shortcutOption))) {
        qCritical("The live-update check cannot be combined with files or launcher actions.");
        return EXIT_FAILURE;
    }
    const QStringList shortcuts{QStringLiteral("navigate_to_home"), QStringLiteral("navigate_to_work"),
                                QStringLiteral("start_recording"), QStringLiteral("search"),
                                QStringLiteral("my_places"), QStringLiteral("navigate_to")};
    auto requested = parser.values(shortcutOption);
    if (requested.size() > 1 || (!requested.isEmpty() && !shortcuts.contains(requested.first()))) {
        qCritical().noquote() << QObject::tr("Specify one of these launcher actions: %1")
                                    .arg(shortcuts.join(QStringLiteral(", ")));
        return EXIT_FAILURE;
    }

    QVariantList maps;
    QList<QUrl> trackFiles;
    QList<QUrl> travelBooks;
    QUrl backupFile;
    std::optional<GeoLink> link;
    QUrl navigationUrl;
    auto parseInputs = [&](const QStringList &arguments) -> bool {
    maps.clear();
    trackFiles.clear();
    travelBooks.clear();
    backupFile.clear();
    link.reset();
    navigationUrl.clear();
    for (const auto &argument : arguments) {
        if (argument.startsWith(QLatin1String("geo:"), Qt::CaseInsensitive)) {
            if (link || !navigationUrl.isEmpty() || !(link = GeoLink::parse(argument))) {
                qCritical().noquote() << QObject::tr("Specify only one map link, with a valid destination.");
                return false;
            }
            continue;
        }
        const QUrl url(argument);
        if (NavigationLink::matches(url)) {
            if (link || !navigationUrl.isEmpty() || !NavigationLink::parse(url)) {
                qCritical().noquote() << QObject::tr("Specify only one map link, with a valid destination.");
                return false;
            }
            navigationUrl = url;
            continue;
        }
        const auto localUrl = launchLocalFile(argument);
        if (localUrl.isEmpty()) {
            qCritical().noquote() << QObject::tr("Unsupported URL: %1").arg(argument);
            return false;
        }
        const QFileInfo file(localUrl.toLocalFile());
        const auto suffix = file.suffix().toLower();
        if (suffix == u"gpx" || suffix == u"kml" || suffix == u"kmz")
            trackFiles.append(localUrl);
        else if (file.fileName().endsWith(QLatin1String(".travel.obf"), Qt::CaseInsensitive))
            travelBooks.append(localUrl);
        else if (PlaceBackup::isImportFileName(file.fileName())) {
            if (!backupFile.isEmpty()) {
                qCritical().noquote() << QObject::tr("Open one OsmAnd backup at a time.");
                return false;
            }
            backupFile = localUrl;
        }
        else if (file.suffix().compare(QLatin1String("obf"), Qt::CaseInsensitive) == 0)
            maps.append(localUrl);
        else {
            qCritical().noquote() << QObject::tr("Unsupported file type: %1").arg(argument);
            return false;
        }
    }
    return true;
    };
    if (!parseInputs(parser.positionalArguments()))
        return EXIT_FAILURE;

    // Resolve shell-relative filenames in the launching process, not in the owner.
    QStringList activationArguments;
    for (const auto &argument : parser.positionalArguments()) {
        const QUrl url(argument);
        if (argument.startsWith(QLatin1String("geo:"), Qt::CaseInsensitive) || NavigationLink::matches(url))
            activationArguments.append(argument);
        else
            activationArguments.append(launchLocalFile(argument).toString());
    }

    QSettings settings;
    const auto configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (!QDir().mkpath(configDir)) {
        qCritical("Cannot create the application configuration directory.");
        return EXIT_FAILURE;
    }
    QLockFile instanceLock(QDir(configDir).filePath(QStringLiteral("storage.lock")));
    const auto socketName = QStringLiteral("osmlin-") + QString::fromLatin1(
        QCryptographicHash::hash(QFileInfo(configDir).canonicalFilePath().toUtf8(),
                                 QCryptographicHash::Sha256).toHex());
    if (!instanceLock.tryLock()) {
        if (!liveUpdateOnly && !parser.isSet(downloadFixtureOption)) {
            QLocalSocket socket;
            socket.connectToServer(socketName);
            if (socket.waitForConnected(5000)) {
                QJsonArray payload;
                payload.append(QJsonArray::fromStringList(activationArguments));
                payload.append(QJsonArray::fromStringList(requested));
                payload.append(QString::fromUtf8(activationToken));
                socket.write(QJsonDocument(payload).toJson(QJsonDocument::Compact) + '\n');
                if (socket.waitForBytesWritten(5000) && socket.waitForReadyRead(30000)
                    && socket.readAll() == "ok\n")
                    return EXIT_SUCCESS;
            }
        }
        qCritical("Another osmlin instance is using the data directory.");
        return EXIT_FAILURE;
    }
    QLocalServer activationServer;
    if (!liveUpdateOnly) {
        activationServer.setSocketOptions(QLocalServer::UserAccessOption);
        QLocalServer::removeServer(socketName);
        if (!activationServer.listen(socketName)) {
            qCritical("Cannot create the private activation endpoint.");
            return EXIT_FAILURE;
        }
    }
    StorageLocation storage(settings, QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    if (storage.pending() || !storage.available()) {
        if (liveUpdateOnly) {
            qCritical("The selected storage is unavailable or has a pending migration.");
            return EXIT_FAILURE;
        }
        QQmlApplicationEngine recovery;
        recovery.rootContext()->setContextProperty(QStringLiteral("storage"), &storage);
        recovery.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/StorageMigrationWindow.qml")));
        if (recovery.rootObjects().isEmpty())
            return EXIT_FAILURE;
        auto *window = qobject_cast<QWindow *>(recovery.rootObjects().first());
        if (!window)
            return EXIT_FAILURE;
        QEventLoop wait;
        QObject::connect(window, &QWindow::visibleChanged, &wait, [&wait](bool visible) {
            if (!visible)
                wait.quit();
        });
        if (window->isVisible())
            wait.exec();
        if (!window->property("continueStartup").toBool() || !storage.available())
            return EXIT_FAILURE;
    }

    const auto resources = OsmAnd::CoreResourcesEmbeddedBundle::loadFromLibrary(
        QCoreApplication::applicationDirPath() + QStringLiteral(OSMLIN_RESOURCES_BUNDLE));
    MapView::configureTerrainProjections();
    // The core scans recursively. Give it only active fonts, not the backup
    // directory or unrelated files below the map storage root.
    QTemporaryDir activeFonts;
    if (!activeFonts.isValid())
        return EXIT_FAILURE;
    const QDir mapsDirectory(QDir(storage.dataPath()).filePath(QStringLiteral("maps")));
    const auto fonts = mapsDirectory.entryInfoList({QStringLiteral("*.otf")},
                                                   QDir::Files | QDir::NoSymLinks);
    for (const auto &font : fonts) {
        if (!QFile::copy(font.absoluteFilePath(), QDir(activeFonts.path()).filePath(font.fileName())))
            return EXIT_FAILURE;
    }
    const auto fontDirectory = QFile::encodeName(activeFonts.path());
    if (!OsmAnd::InitializeCore(resources, fontDirectory.constData()))
        return EXIT_FAILURE;

    if (liveUpdateOnly) {
        int result = EXIT_FAILURE;
        {
            const auto directory = QDir(storage.dataPath()).filePath(QStringLiteral("maps"));
            const auto endpoint = liveFixture.isEmpty() ? QUrl(QStringLiteral("https://download.osmand.net/download"))
                                                       : liveFixture.resolved(QUrl(QStringLiteral("/download")));
            const auto index = liveFixture.isEmpty() ? QUrl(QStringLiteral("https://osmand.net/check_live"))
                                                    : liveFixture.resolved(QUrl(QStringLiteral("/check_live")));
            MapDownloads downloads(directory, {}, endpoint, index);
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
        OsmAnd::ReleaseCore();
        return result;
    }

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
        const auto catalog = downloadFixture.isEmpty()
            ? QUrl(QStringLiteral("https://download.osmand.net/get_indexes?gzip"))
            : downloadFixture.resolved(QUrl(QStringLiteral("/get_indexes?gzip")));
        const auto endpoint = downloadFixture.isEmpty()
            ? QUrl(QStringLiteral("https://download.osmand.net/download"))
            : downloadFixture.resolved(QUrl(QStringLiteral("/download")));
        const auto liveIndex = downloadFixture.isEmpty()
            ? QUrl(QStringLiteral("https://osmand.net/check_live"))
            : downloadFixture.resolved(QUrl(QStringLiteral("/check_live")));
        MapDownloads downloads(dataDir.filePath(QStringLiteral("maps")), catalog, endpoint, liveIndex);
        downloads.setSettings(settings);
        const auto installed = downloads.installedMaps();
        if (!maps.isEmpty()) {
            for (const auto &file : installed) {
                if (!maps.contains(file))
                    maps.append(file);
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
        MapLocation location;
        QDBusConnection::systemBus().connect(QStringLiteral("org.freedesktop.login1"),
            QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"),
            QStringLiteral("PrepareForSleep"), &location, SLOT(prepareForSleep(bool)));
        AverageSpeed averageSpeed;
        QObject::connect(&location, &MapLocation::deviceFixChanged, &averageSpeed,
                         [&averageSpeed](const QGeoPositionInfo &fix) {
            averageSpeed.addFix(fix, QDateTime::currentMSecsSinceEpoch());
        });
        const auto startAverageLocation = [&] {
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
        HelpContent helpContent(dataDir.filePath(QStringLiteral("help-cache")));
        WeatherForecast weather(settings, dataDir.filePath(QStringLiteral("weather")), {}, nullptr, &profiles);
        downloads.setLocalOperationGuard([&weather](const QUrl &file) { return weather.localRemovalError(file); });
        downloads.setWeatherReplacementHooks([&weather](const QUrl &file) { return weather.beginCatalogReplacement(file); },
                                             [&weather](bool installed) { weather.finishCatalogReplacement(installed); });
        QObject::connect(&downloads, &MapDownloads::mapRemoved, &weather, &WeatherForecast::localFileRemoved);
        HeartRateSensor heartRateSensor(settings, profiles);
        AntHeartRateSensor antHeartRateSensor;
        AisReceiver aisReceiver(settings);
        CyclingSensor cyclingSensor(settings);
        CyclingSensor runningSensor(settings, CyclingSensor::Running);
        CyclingSensor powerSensor(settings, CyclingSensor::Power);
        CyclingSensor temperatureSensor(settings, CyclingSensor::Temperature);
        Obd2Adapter obd2Adapter(settings);
        TrackRecorder recorder(tracks, location, dataDir.filePath(QStringLiteral("recording.sqlite")),
                               &settings, &profiles, [&] {
            if (const auto bluetooth = heartRateSensor.recordingHeartRate())
                return bluetooth;
            return heartRateSensor.saveWithTrack() ? antHeartRateSensor.recordingHeartRate() : std::nullopt;
        },
                               [&] {
            const bool walking = profiles.routingProfile() == QStringLiteral("pedestrian");
            const auto &preferred = walking ? runningSensor : cyclingSensor;
            const auto &alternate = walking ? cyclingSensor : runningSensor;
            const auto &sensor = preferred.state() == CyclingSensor::Connected ? preferred : alternate;
            if (sensor.state() != CyclingSensor::Connected)
                return TrackRecorder::CyclingSample{};
            return TrackRecorder::CyclingSample{
                heartRateSensor.saveSpeedWithTrack() ? std::optional<double>{sensor.speed()} : std::nullopt,
                heartRateSensor.saveCadenceWithTrack() ? std::optional<double>{sensor.cadence()} : std::nullopt,
                heartRateSensor.saveSpeedWithTrack() && sensor.hasDistance() ? std::optional<double>{sensor.distance()} : std::nullopt};
        });
        LiveMonitoring liveMonitoring(settings, profiles);
        DeviceBattery battery;
        DesktopScreenWake screenWakeBackend;
        ScreenWake screenWake(profiles, screenWakeBackend);
        BackgroundNotifications backgroundNotifications;
        SatelliteStatus satellites;
        QObject::connect(&recorder, &TrackRecorder::stateChanged, &liveMonitoring, [&] {
            liveMonitoring.setRecording(recorder.state() == TrackRecorder::Recording);
        });
        std::unique_ptr<QTextToSpeech> speech;
        RecordedVoice recordedVoice(dataDir.filePath(QStringLiteral("maps")));
        bool speechInitialized = false;
        QQmlApplicationEngine engine;
        engine.setInitialProperties({
            {QStringLiteral("helpContent"), QVariant::fromValue(&helpContent)},
            {QStringLiteral("startupMaps"), maps},
            {QStringLiteral("previousRunStarted"), previousRunStarted},
            {QStringLiteral("openDashboardOnStartup"), parser.positionalArguments().isEmpty() && requested.isEmpty()},
            {QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
            {QStringLiteral("firstRun"), !settings.value(QStringLiteral("firstRun/completed"), false).toBool()
                 && installed.isEmpty() && parser.positionalArguments().isEmpty() && requested.isEmpty()},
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
                new NavigationHistoryRecorder(planner, &navigationHistory,
                    [search](const QPointF &point, NavigationHistoryRecorder::Completion complete) {
                        search->lookupAddress(point, std::move(complete));
                    }, map);
                const auto refreshVoiceProviders = [&, planner] {
                    auto providers = QTextToSpeech::availableEngines();
                    for (const auto &name : recordedVoice.providers())
                        providers.append(QStringLiteral("recorded:") + name);
                    planner->setAvailableVoiceEngines(providers);
                };
                refreshVoiceProviders();
                QObject::connect(&downloads, &MapDownloads::stateChanged, &engine, refreshVoiceProviders);
                routePlaces.setPlanner(planner);
                routePlaces.setSearch(map->search());
                planner->setSettings(settings);
                placeBackup.setRoutePlanner(planner);
                navigationInfo.setRoutePlanner(planner);
                QObject::connect(&location, &MapLocation::deviceFixProcessed, map,
                                 [&, planner](const QGeoPositionInfo &fix, bool displayed) {
                    if (!liveMonitoring.acceptsFix(fix, recorder))
                        return;
                    LiveMonitoring::Navigation navigation;
                    battery.refresh();
                    navigation.batteryLevel = battery.percentage();
                    if (const auto *progress = displayed ? planner->progressForFix(fix) : nullptr) {
                        navigation.hasRoute = true;
                        navigation.arrivalDuration = qRound64(progress->remainingSeconds * 1000);
                        navigation.nextStopDuration = progress->secondsToStop > 0
                            ? qRound64(progress->secondsToStop * 1000) : navigation.arrivalDuration;
                        navigation.remainingDistance = qRound(progress->remaining);
                        navigation.nextStopDistance = progress->remainingToStop > 0
                            ? qRound(progress->remainingToStop) : navigation.remainingDistance;
                    } else {
                        navigation.remainingDistance = LiveMonitoring::distanceToMarker(fix.coordinate(),
                                                                                        markers.firstActiveLocation());
                    }
                    liveMonitoring.reportFix(fix, recorder.minimumDistance(), navigation);
                });
                const auto speak = [&, planner, map](const QString &text) {
                    if (text.isEmpty())
                        return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
                    // Let the active screen reader speak its own announcements, even
                    // when voice guidance is muted or no TTS engine is installed.
                    if (QAccessible::isActive()) {
                        QAccessibleAnnouncementEvent event(map, text);
                        QAccessible::updateAccessibility(&event);
                        return;
                    }
#endif
                    if (planner->voiceMuted() || planner->voiceProvider() == QStringLiteral("disabled"))
                        return;
                    if (!speechInitialized) {
                        const auto provider = planner->voiceProvider();
                        speech = navigationSpeech(provider.startsWith(QLatin1String("recorded:"))
                                                      ? QStringLiteral("auto") : provider);
                        speechInitialized = true;
                    }
                    if (speech) {
                        speech->setRate(navigationInfo.enabled()
                                            ? ApplicationProfiles::qtSpeechRate(profiles.accessibilitySpeechRate())
                                            : 0.0);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
                        speech->enqueue(text);
#else
                        speech->say(text);
#endif
                    }
                };
                QObject::connect(planner, &RoutePlanner::speak, &engine, [&, planner, speak](const QString &text) {
                    if (!text.isEmpty() && planner->guiding())
                        screenWake.instruction();
                    const auto render = planner->maneuverRenderer();
                    if (!render) {
                        speak(text);
                        return;
                    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
                    if (QAccessible::isActive()) {
                        speak(render(QLocale().name()));
                        return;
                    }
#endif
                    if (!speechInitialized) {
                        speech = navigationSpeech(planner->voiceProvider());
                        speechInitialized = true;
                    }
                    speak(render(speech && speech->state() != QTextToSpeech::Error
                                     ? speech->locale().name() : QLocale().name()));
                });
                QObject::connect(planner, &RoutePlanner::speakCommands, &engine,
                                 [&, planner, speak](const QString &text, const QVariantList &commands) {
                    if (!text.isEmpty() && planner->guiding())
                        screenWake.instruction();
                    bool accessible = false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
                    accessible = QAccessible::isActive();
#endif
                    const auto render = planner->maneuverRenderer();
                    if (!render) {
                        recordedVoice.dispatchCommandsOrSpeak(planner->voiceProvider(), planner->voiceMuted(), accessible,
                                                              profiles.distanceUnit(), commands, text, speak);
                        return;
                    }
                    const auto renderForOutput = [&, planner, render] {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
                        if (QAccessible::isActive())
                            return render(QLocale().name());
#endif
                        if (!speechInitialized) {
                            const auto provider = planner->voiceProvider();
                            speech = navigationSpeech(provider.startsWith(QLatin1String("recorded:"))
                                                          ? QStringLiteral("auto") : provider);
                            speechInitialized = true;
                        }
                        return render(speech && speech->state() != QTextToSpeech::Error
                                          ? speech->locale().name() : QLocale().name());
                    };
                    recordedVoice.dispatchCommandsOrSpeak(planner->voiceProvider(), planner->voiceMuted(), accessible,
                                                          profiles.distanceUnit(), commands, renderForOutput, speak);
                });
                QObject::connect(planner, &RoutePlanner::guidanceChanged, &engine, [&, planner] {
                    if (!planner->guiding())
                        screenWake.clearInstruction();
                });
                QObject::connect(&navigationInfo, &NavigationInfo::announce, &engine, speak);
                // This channel is independent of speech, as in Android's SoundPool.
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
                QObject::connect(planner, &RoutePlanner::stopSpeaking, &engine, [&] {
                    recordedVoice.stop();
                    if (speech)
                        speech->stop(QTextToSpeech::BoundaryHint::Immediate);
                });
                // Android stops the command player on mute or provider changes,
                // but its separate SoundPool continues already-started cues.
                QObject::connect(planner, &RoutePlanner::voiceProviderChanged, &engine, [&] {
                    recordedVoice.stop();
                    if (speech)
                        speech->stop(QTextToSpeech::BoundaryHint::Immediate);
                    speech.reset();
                    speechInitialized = false;
                });
                MapSession session(*map, settings, &profiles, &onlineRasterSources);
                if (maps.isEmpty())
                    session.restore(installed);
                if (navigationUrl.isEmpty()) {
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
                auto *window = engine.rootObjects().constFirst();
                const auto dispatch = [&](bool warm, const QByteArray &token = {}) {
                QStringList importErrors;
                for (const auto &file : trackFiles) {
                    if (!tracks.importGpx(file))
                        importErrors.append(QObject::tr("%1: %2").arg(file.fileName(), tracks.error()));
                }
                for (const auto &book : travelBooks) {
                    if (!travelGuide.addBook(book))
                        importErrors.append(QObject::tr("%1: %2").arg(book.fileName(), travelGuide.error()));
                }
                if (warm && !maps.isEmpty()) {
                    QList<QUrl> urls;
                    for (const auto &entry : maps)
                        urls.append(entry.toUrl());
                    for (const auto &entry : downloads.installedMaps())
                        if (!urls.contains(entry))
                            urls.append(entry);
                    map->openMaps(urls);
                }
                const bool hasMapLink = link || !navigationUrl.isEmpty();
                if (!travelBooks.isEmpty() && !travelGuide.books().isEmpty()
                    && !hasMapLink && requested.isEmpty() && trackFiles.isEmpty())
                    QMetaObject::invokeMethod(window, "openTravelGuide");
                if (!requested.isEmpty()) {
                    QMetaObject::invokeMethod(window, "launchShortcut",
                                              Q_ARG(QVariant, requested.first()));
                }
                if (!trackFiles.isEmpty() && !hasMapLink && requested.isEmpty())
                    QMetaObject::invokeMethod(window, "openMyPlaces", Q_ARG(QVariant, QVariant(1)));
                if (!importErrors.isEmpty())
                    QMetaObject::invokeMethod(window, "reportImportErrors",
                                              Q_ARG(QVariant, QVariant(importErrors.join(u'\n'))));
                if (link) {
                    const QVariantMap target{
                        {QStringLiteral("location"), QPointF(link->position.longitude(), link->position.latitude())},
                        {QStringLiteral("label"), link->label},
                        {QStringLiteral("query"), link->query},
                        {QStringLiteral("zoom"), link->zoom}
                    };
                    QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(target)));
                } else if (!navigationUrl.isEmpty()) {
                    const QVariantMap target{{QStringLiteral("navigationUrl"), navigationUrl}};
                    QMetaObject::invokeMethod(window, "openGeoLink", Q_ARG(QVariant, QVariant(target)));
                }
                if (!backupFile.isEmpty())
                    QMetaObject::invokeMethod(window, "openExternalBackup",
                                              Q_ARG(QVariant, QVariant(backupFile)),
                                              Q_ARG(QVariant, QVariant(backupFile.fileName())));
                if (warm) {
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
                };
                dispatch(false);
                const auto acceptActivations = [&] {
                    while (auto *client = activationServer.nextPendingConnection()) {
                        client->setParent(&engine);
                        QTimer::singleShot(5000, client, &QLocalSocket::disconnectFromServer);
                        QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
                        QObject::connect(client, &QLocalSocket::readyRead, client, [&, client] {
                            if (client->bytesAvailable() > 1024 * 1024) {
                                client->disconnectFromServer();
                                return;
                            }
                            if (!client->canReadLine())
                                return;
                            const auto document = QJsonDocument::fromJson(client->readLine());
                            const auto payload = document.array();
                            bool valid = document.isArray() && payload.size() == 3
                                && payload.at(0).isArray() && payload.at(1).isArray()
                                && payload.at(2).isString();
                            QStringList args, actions;
                            if (valid) {
                                for (const auto &v : payload.at(0).toArray()) {
                                    valid = valid && v.isString();
                                    args.append(v.toString());
                                }
                                for (const auto &v : payload.at(1).toArray()) {
                                    valid = valid && v.isString();
                                    actions.append(v.toString());
                                }
                            }
                            valid = valid && actions.size() <= 1
                                && (actions.isEmpty() || shortcuts.contains(actions.first()));
                            if (valid && parseInputs(args)) {
                                requested = actions;
                                dispatch(true, payload.at(2).toString().toUtf8());
                                client->write("ok\n");
                            } else {
                                client->write("error\n");
                            }
                            client->disconnectFromServer();
                        });
                    }
                };
                QObject::connect(&activationServer, &QLocalServer::newConnection, &engine, acceptActivations);
                acceptActivations();
                settings.setValue(runStartKey, QDateTime::currentDateTimeUtc());
                settings.sync();
                ranGui = true;
                app.setQuitOnLastWindowClosed(true);
                result = app.exec();
                restartForStorage = window->property("restartForStorage").toBool();
            }
        }
    }

    OsmAnd::ReleaseCore();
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
        activationServer.close();
        instanceLock.unlock();
        if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), {})) {
            qCritical("Could not restart osmlin. Open it again to copy the selected storage.");
            return EXIT_FAILURE;
        }
    }
    return result;
}
