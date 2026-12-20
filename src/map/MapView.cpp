#include <OsmAndCore/QtExtensions.h>

#include "MapView.h"
#include "render-support/MapViewRendererFactory.h"

#include "map/routing/LocationSimulation.h"
#include "map/gestures/PinchActivationPolicy.h"
#include "articles/WikiArticle.h"
#include "poi/MapPoiOverlayRenderer.h"
#include "downloaded-regions/DownloadedRegionRenderer.h"
#include "imagery/StreetImageryLayer.h"
#include "imagery/StreetImageryRenderer.h"
#include "marine/AisRenderer.h"
#include "render-support/MapRenderPrimitives.h"
#include "media/MediaNotes.h"
#include "offline-maps/MapDownloads.h"
#include "viewport/ViewportBounds.h"
#include "coordinate-grid/CoordinateGrid.h"
#include "open/MapOpenScan.h"
#include "raster/RasterSourceSelection.h"
#include "raster/RasterLayerRenderer.h"
#include "marker-artwork/MarkerArtwork.h"
#include "elevation/ElevationGeoTiff.h"
#include "elevation/TerrainRenderer.h"
#include "weather/WeatherRenderer.h"
#include "weather/WeatherForecast.h"
#include "MapRenderAttributes.h"
#include "location/LocationRenderer.h"
#include "Track3DPolicy.h"
#include "desktop/GeoLink.h"
#include "editing/OsmPoiEdits.h"
#include "LocalRasterSource.h"
#include "OnlineRasterSources.h"
#include "tracks/rendering/TrackRenderer.h"
#include "routing/rendering/RouteRenderer.h"
#include "routing/rendering/MeasurementRenderer.h"

#include <QCoreApplication>
#include <QClipboard>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QPointer>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <QStyleHints>
#include <QSurfaceFormat>
#include <QtMath>
#include <QtConcurrentRun>
#include <limits>

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Data/TransportStop.h>
#include <OsmAndCore/Map/AmenitySymbolsProvider.h>
#include <OsmAndCore/Map/AtlasMapRendererConfiguration.h>
#include <OsmAndCore/IFavoriteLocation.h>
#include <OsmAndCore/IFavoriteLocationsCollection.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/MapMarkerBuilder.h>
#include <OsmAndCore/Map/MapMarkersCollection.h>
#include <OsmAndCore/Map/MapObjectsSymbolsProvider.h>
#include <OsmAndCore/Map/MapPresentationEnvironment.h>
#include <OsmAndCore/Map/MapPrimitivesProvider.h>
#include <OsmAndCore/Map/MapRasterLayerProvider_Software.h>
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/MapSymbol.h>
#include <OsmAndCore/Map/ObfMapObjectsProvider.h>
#include <OsmAndCore/Map/TransportStopSymbolsProvider.h>
#include <OsmAndCore/Map/VectorLineBuilder.h>
#include <OsmAndCore/Map/VectorLinesCollection.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <optional>
#include <tuple>
#include <utility>

namespace {

constexpr int baseTileSize = 256;
using MapRenderAttributes::transportStopsOption;

}

MapView::MapView(QQuickItem *parent) : QQuickFramebufferObject(parent), m_rasterSelection(std::make_unique<RasterSourceSelection>(*this))
{
    connect(&m_search, &MapSearch::categoriesChanged, this, [this] {
        m_poiOverlay.invalidateFilters();
        update();
    });
    m_frameRateTimer.setInterval(1000);
    connect(&m_frameRateTimer, &QTimer::timeout, this, [this] {
        const auto elapsed = m_frameRateSample.restart();
        const auto frames = m_renderedFrames->exchange(0, std::memory_order_relaxed);
        const double rate = elapsed > 0 ? qRound(10000.0 * frames / elapsed) / 10.0 : 0.0;
        if (rate == m_framesPerSecond)
            return;
        m_framesPerSecond = rate;
        emit framesPerSecondChanged();
    });
    connect(this, &MapView::mapAppearanceChanged, this, &MapView::routeLayerChoicesChanged);
    connect(this, &MapView::mapStylesChanged, this, &MapView::routeLayerChoicesChanged);
    connect(this, &MapView::mapAppearanceChanged, this, &MapView::renderAttributeGroupsChanged);
    connect(this, &MapView::mapStylesChanged, this, [this] {
        m_attributeGroupsStyle.clear();
        emit renderAttributeGroupsChanged();
    });
    setMirrorVertically(true);
    m_navigationCamera = std::make_unique<NavigationCamera>(m_routePlanner, m_location, m_gestureActive, this);
    m_locationSimulation = std::make_unique<LocationSimulation>(m_routePlanner, m_location, this);
    connect(m_locationSimulation.get(), &LocationSimulation::simulateNavigationChanged,
            this, &MapView::simulateNavigationChanged);
    connect(m_locationSimulation.get(), &LocationSimulation::modeChanged,
            this, &MapView::simulationModeChanged);
    connect(m_locationSimulation.get(), &LocationSimulation::speedChanged,
            this, &MapView::simulationSpeedChanged);
    connect(m_locationSimulation.get(), &LocationSimulation::gpxActiveChanged,
            this, &MapView::gpxSimulationActiveChanged);
    connect(m_navigationCamera.get(), &NavigationCamera::cancelZoom, this, [this] {
        m_inputs.removeIf([](const Input &input) { return input.type == Input::AutoZoom; });
        if (m_inputs.isEmpty() || m_inputs.constLast().type != Input::CancelAutoZoom)
            m_inputs.append(Input{Input::CancelAutoZoom, {}});
        update();
    });
    connect(m_navigationCamera.get(), &NavigationCamera::zoomRequested, this,
            [this](const QPointF &position, double distance) {
        m_inputs.append(Input{Input::AutoZoom, position, distance});
    });
    m_rulerTimer.setSingleShot(true);
    m_rulerTimer.setInterval(4000);
    connect(&m_rulerTimer, &QTimer::timeout, this, &MapView::clearRuler);
    connect(&m_linkedRoadWorker, &QFutureWatcherBase::finished, this, [this] {
        if (!m_discardLinkedRoad)
            m_linkedRoad = m_linkedRoadWorker.result();
        refreshLinkedSpeedLimit();
    });
    connect(&m_routePlanner, &RoutePlanner::profileChanged, this, &MapView::resetLinkedRoad);
    connect(&m_routePlanner, &RoutePlanner::autoZoomScaleChanged, this, &MapView::resetAutoZoom);
    connect(&m_routePlanner, &RoutePlanner::snapToRoadChanged, this, [this] {
        if (m_location && m_location->following() && m_location->fix().isValid()) {
            const auto coordinate = m_routePlanner.displayPosition(m_location->fix()).coordinate();
            m_inputs.append(Input{Input::CenterOnLocation, {coordinate.longitude(), coordinate.latitude()}, 0});
        }
        update();
    });
    connect(&m_routePlanner, &RoutePlanner::alwaysShowSpeedLimitChanged, this, &MapView::refreshLinkedSpeedLimit);
    connect(&m_routePlanner, &RoutePlanner::unitsChanged, this, &MapView::refreshLinkedSpeedLimit);
    connect(&m_routePlanner, &RoutePlanner::navigationChanged, this, &MapView::refreshLinkedSpeedLimit);
    connect(&m_routePlanner, &RoutePlanner::guidanceChanged, this, &MapView::refreshLinkedSpeedLimit);
    connect(&m_routePlanner, &RoutePlanner::gpsLocationLost, this, [this] {
        if (m_location)
            m_location->clearLostFix();
    });
    connect(&m_routePlanner, &RoutePlanner::routeChanged, this, [this] {
        stopTunnelEstimate();
        if (m_transitLineIsLeg)
            clearTransitLine();
        ++m_routeRevision;
        m_navigationCamera->clearManeuver();
        update();
    });
    connect(&m_routePlanner, &RoutePlanner::guidanceStarted, this, [this] {
        m_locationSimulation->guidanceStarted();
    });
    connect(&m_routePlanner, &RoutePlanner::guidanceChanged, this, [this] {
        m_navigationCamera->clearManeuver();
        if (!m_routePlanner.guiding()) {
            m_navigationCamera->stopFollowingTimer();
            m_locationSimulation->guidanceChanged();
        }
        refreshLinkedSpeedLimit();
        update();
    });
    connect(&m_routePlanner, &RoutePlanner::guidanceResumed, this, [this] {
        m_locationSimulation->guidanceResumed();
    });
    connect(&m_routePlanner, &RoutePlanner::guidanceRouteChanged, this, [this] {
        m_locationSimulation->guidanceRouteChanged();
    });
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &MapView::refreshPalette);
    qApp->installEventFilter(this);
    m_paletteTimer.setInterval(60000);
    connect(&m_paletteTimer, &QTimer::timeout, this, &MapView::refreshPalette);
    connect(&m_lightSensor, &QLightSensor::readingChanged, this, &MapView::readAmbientLight);
    connect(&m_lightSensor, &QLightSensor::availableSensorsChanged, this, [this] {
        if (effectivePalette() == LightSensor && !m_lightSensor.isActive() && lightSensorAvailable())
            m_lightSensor.start();
        emit lightSensorAvailabilityChanged();
    });
    connect(&m_compass, &QCompass::readingChanged, this, [this] {
        if (!m_compass.reading())
            return;
        const auto angle = m_compass.reading()->azimuth();
        updateCompassHeading(angle);
        if (m_orientation != CompassDirection || !automaticRotationAllowed())
            return;
        if (std::isfinite(angle) && std::abs(std::remainder(angle - m_requestedAzimuth, 360.0)) > 5)
            rotateTo(angle);
    });
    connect(&m_compass, &QCompass::sensorError, this, [this](int) {
        updateCompassHeading(std::numeric_limits<double>::quiet_NaN());
    });
    connect(&m_compass, &QCompass::activeChanged, this, [this] {
        if (!m_compass.isActive())
            updateCompassHeading(std::numeric_limits<double>::quiet_NaN());
    });
}

MapView::~MapView()
{
    cancelWikipediaLookup();
    m_linkedRoadWorker.waitForFinished();
    for (auto *watcher : std::as_const(m_wikipediaWorkers))
        watcher->waitForFinished();
    for (auto *watcher : std::as_const(m_stopWorkers))
        watcher->waitForFinished();
    if (m_location)
        disconnect(m_location, nullptr, this, nullptr);
    m_locationSimulation->stop();
}

QQuickFramebufferObject::Renderer *MapView::createRenderer() const
{
    return createMapViewRenderer(const_cast<MapView *>(this));
}

QString MapView::mapName() const
{
    return m_mapName;
}

bool MapView::mapAvailable() const
{
    return m_mapAvailable;
}

QString MapView::error() const
{
    return m_error;
}

QList<QUrl> MapView::openedMaps() const
{
    return m_openedMaps;
}

bool MapView::hasDepthMaps() const
{
    return std::any_of(m_openedMaps.cbegin(), m_openedMaps.cend(), [](const QUrl &map) {
        return map.fileName().endsWith(QLatin1String(".depth.obf"), Qt::CaseInsensitive);
    });
}

QPointF MapView::center() const
{
    return m_center;
}

QPointF MapView::markerSortReference() const
{
    if (m_location && m_location->following()) {
        const auto coordinate = m_location->fix().coordinate();
        if (coordinate.isValid())
            return {coordinate.longitude(), coordinate.latitude()};
    }
    return center();
}

void MapView::setMeasureFrameRate(bool enabled)
{
    if (measureFrameRate() == enabled)
        return;
    if (enabled) {
        m_renderedFrames = std::make_shared<std::atomic_uint>(0);
        m_frameRateSample.start();
        m_frameRateTimer.start();
    } else {
        m_frameRateTimer.stop();
        m_renderedFrames.reset();
        if (std::exchange(m_framesPerSecond, 0.0) != 0)
            emit framesPerSecondChanged();
    }
    update();
    emit measureFrameRateChanged();
}

void MapView::setMeasureCameraDistances(bool enabled)
{
    if (m_measureCameraDistances == enabled)
        return;
    m_measureCameraDistances = enabled;
    ++m_cameraDistanceRevision;
    if (!enabled)
        reportCameraDistances(0, 0);
    update();
    emit measureCameraDistancesChanged();
}

void MapView::reportCameraDistances(double cameraDistance, double targetDistance)
{
    if (m_cameraDistance == cameraDistance && m_targetDistance == targetDistance)
        return;
    m_cameraDistance = cameraDistance;
    m_targetDistance = targetDistance;
    emit cameraDistancesChanged();
}

float MapView::zoom() const
{
    return m_zoom;
}

MapSearch *MapView::search()
{
    return &m_search;
}

RoutePlanner *MapView::routePlanner()
{
    return &m_routePlanner;
}

Favorites *MapView::favorites() const
{
    return m_favorites;
}

void MapView::setFavorites(Favorites *favorites)
{
    if (m_favorites == favorites)
        return;
    if (m_favorites)
        disconnect(m_favorites, nullptr, this, nullptr);
    m_favorites = favorites;
    m_search.setFavorites(favorites);
    if (m_favorites) {
        connect(m_favorites, &Favorites::locationsChanged, this, &MapView::refreshFavoriteLocations);
        connect(m_favorites, &QObject::destroyed, this, [this] {
            refreshFavoriteLocations();
            emit favoritesChanged();
        });
    }
    refreshFavoriteLocations();
    emit favoritesChanged();
}

void MapView::refreshFavoriteLocations()
{
    m_favoriteLocations = m_favorites ? m_favorites->mapLocations(m_showParking, m_showFavorites) : nullptr;
    update();
}

void MapView::setShowFavorites(bool show)
{
    if (m_showFavorites == show)
        return;
    m_showFavorites = show;
    refreshFavoriteLocations();
    emit showFavoritesChanged();
}

void MapView::setShowParking(bool show)
{
    if (m_showParking == show)
        return;
    m_showParking = show;
    refreshFavoriteLocations();
    emit showParkingChanged();
}

MapMarkers *MapView::markers() const
{
    return m_markers;
}

void MapView::setMarkers(MapMarkers *markers)
{
    if (m_markers == markers)
        return;
    if (m_markers)
        disconnect(m_markers, nullptr, this, nullptr);
    m_markers = markers;
    if (m_markers) {
        connect(m_markers, &MapMarkers::modelReset, this, [this] { update(); });
        connect(m_markers, &QObject::destroyed, this, [this] {
            update();
            emit markersChanged();
        });
    }
    update();
    emit markersChanged();
}

Tracks *MapView::tracks() const
{
    return m_tracks;
}

void MapView::setTracks(Tracks *tracks)
{
    if (m_tracks == tracks)
        return;
    if (m_tracks)
        disconnect(m_tracks, nullptr, this, nullptr);
    m_tracks = tracks;
    if (m_tracks) {
        m_tracks->setMapCollection(m_collection);
        connect(m_tracks, &Tracks::visibilityChanged, this, &MapView::refreshTracks);
        connect(m_tracks, &Tracks::visibilityChanged, this, &MapView::refreshTrackWaypoints);
        connect(m_tracks, &Tracks::waypointsChanged, this, &MapView::refreshTrackWaypoints);
        connect(m_tracks, &Tracks::tracksRelocated, this, &MapView::refreshTrackWaypoints);
        connect(m_tracks, &QObject::destroyed, this, [this] {
            refreshTracks();
            refreshTrackWaypoints();
            emit tracksChanged();
        });
    }
    refreshTracks();
    refreshTrackWaypoints();
    emit tracksChanged();
}

void MapView::refreshTracks()
{
    ++m_tracksRevision;
    update();
}

void MapView::refreshTrackWaypoints()
{
    ++m_trackWaypointsRevision;
    update();
}

std::shared_ptr<const OsmAnd::IMapStyle> MapView::resolvedStyle() const
{
    const auto collection = m_styles.collection();
    static const auto bundled = MapStyles::bundled();
    return (collection ? collection : bundled)->getResolvedStyleByName(mapStyle());
}

QVariantList MapView::coordinateGridFormats() const
{
    return MapViewPrivate::CoordinateGridFormats::choices(m_grid.format);
}

QVariantList MapView::searchProjectedGridFormats(const QString &query) const
{
    return MapViewPrivate::CoordinateGridFormats::searchProjected(query);
}

bool MapView::setCoordinateGrid(bool enabled, const QString &format, int minZoom, int maxZoom,
                                bool centered, const QColor &dayColor, const QColor &nightColor)
{
    MapViewPrivate::CoordinateGrid grid{enabled, format,
        minZoom, maxZoom, centered, dayColor, nightColor};
    if (!MapViewPrivate::CoordinateGridFormats::normalize(grid))
        return false;
    if (!(m_grid == grid)) {
        m_grid = grid;
        emit coordinateGridChanged();
        update();
    }
    return true;
}

void MapView::configureGraphics()
{
    QSurfaceFormat format;
#ifdef OSMLIN_USE_GLES
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(3, 0);
#else
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
#endif
    QSurfaceFormat::setDefaultFormat(format);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
}

void MapView::configureTerrainProjections()
{
    const auto directory = QFile::encodeName(QCoreApplication::applicationDirPath() + QStringLiteral("/resources/proj"));
    const char *searchPaths[] = {directory.constData(), nullptr};
    OSRSetPROJSearchPaths(searchPaths);
}

QStringList MapView::poiCategories() const
{
    return m_poiOverlay.categories();
}

void MapView::setPoiCategories(const QStringList &categories)
{
    if (!m_poiOverlay.setCategories(categories))
        return;
    emit poiCategoriesChanged();
    update();
}

void MapView::setPoiCategory(const QString &category, bool enabled)
{
    auto categories = m_poiOverlay.categories();
    if (enabled)
        categories.append(category);
    else
        categories.removeAll(category);
    setPoiCategories(categories);
}

void MapView::setPoiFilters(const QStringList &filters)
{
    if (!m_poiOverlay.setFilters(filters))
        return;
    emit poiFiltersChanged();
    update();
}

void MapView::setShowPoiLabels(bool show)
{
    if (!m_poiOverlay.setShowLabels(show))
        return;
    emit showPoiLabelsChanged();
    update();
}

void MapView::setShowTransport(bool show)
{
    if (m_showTransport == show)
        return;
    m_showTransport = show;
    emit showTransportChanged();
    update();
}

void MapView::setPoiFilter(const QString &filter, bool enabled)
{
    auto filters = m_poiOverlay.filters();
    if (enabled)
        filters.append(filter);
    else
        filters.removeAll(filter);
    setPoiFilters(filters);
}

void MapView::selectPoi(const QPointF &pixel)
{
    const bool mayHaveTrackWaypoints = qRound(m_zoom) >= TrackRenderer::WaypointMinimumZoom && (m_tracks || m_recorder);
    const bool mayHaveAisTargets = m_aisReceiver && m_aisReceiver->enabled() && qRound(m_zoom) >= AisRenderer::MinimumZoom;
    if (m_poiOverlay.categories().isEmpty() && m_poiOverlay.filters().isEmpty()
        && !(m_poiOverlay.showWikipedia() && m_poiOverlay.wikipediaEnabled())
        && !(m_showTransport && m_renderOptions.contains(transportStopsOption))
        && !mayHaveTrackWaypoints && !mayHaveAisTargets
        && (!m_osmNotes || m_osmNotes->pins().isEmpty())
        && (!m_mediaNotes || !m_mediaNotes->showOnMap() || qRound(m_zoom) < MediaNotes::MinimumZoom)
        && (!panoramax() || panoramax()->features().pictures.isEmpty())
        && (!mapillary() || mapillary()->features().pictures.isEmpty()))
        return;
    m_inputs.append({Input::PickPoi, pixel});
    update();
}

void MapView::followSpeed()
{
    m_navigationCamera->followSpeed(m_mapAvailable);
}

void MapView::pauseAutoZoom()
{
    m_navigationCamera->pauseZoom();
}

void MapView::resetAutoZoom()
{
    m_navigationCamera->resetZoom();
}

void MapView::rotateTo(float azimuth)
{
    ++m_orientationRevision;
    m_requestedAzimuth = azimuth;
    if (!m_inputs.isEmpty() && m_inputs.constLast().type == Input::Rotate)
        m_inputs.removeLast();
    m_inputs.append(Input{Input::Rotate, {}, 0, azimuth});
    update();
}

TrackRecorder *MapView::recorder() const
{
    return m_recorder;
}

void MapView::setRecorder(TrackRecorder *recorder)
{
    if (m_recorder == recorder)
        return;
    if (m_recorder)
        disconnect(m_recorder, nullptr, this, nullptr);
    m_recorder = recorder;
    if (m_recorder) {
        connect(m_recorder, &TrackRecorder::pointsChanged, this, &MapView::refreshTracks);
        connect(m_recorder, &TrackRecorder::waypointsChanged, this, &MapView::refreshTrackWaypoints);
        connect(m_recorder, &TrackRecorder::visibilityChanged, this, &MapView::refreshTracks);
        connect(m_recorder, &TrackRecorder::visibilityChanged, this, &MapView::refreshTrackWaypoints);
        connect(m_recorder, &QObject::destroyed, this, [this] {
            refreshTracks();
            refreshTrackWaypoints();
            emit recorderChanged();
        });
    }
    refreshTracks();
    refreshTrackWaypoints();
    emit recorderChanged();
}

MapLocation *MapView::location() const
{
    return m_location;
}

void MapView::setLocation(MapLocation *location)
{
    if (m_location == location)
        return;
    const auto revision = ++m_locationRevision;
    const QPointer<MapLocation> requested = location;
    const QPointer<MapView> self(this);
    m_routePlanner.resetGpsObservation();
    m_navigationCamera->stopFollowingTimer();
    const bool locationCanChange = m_locationSimulation->locationAboutToChange();
    if (!self || revision != m_locationRevision || !locationCanChange)
        return;
    if (m_location)
        disconnect(m_location, nullptr, this, nullptr);
    m_location = requested;
    m_radiusFreshnessTimer.stop();
    m_radiusFreshnessTimer.setSingleShot(true);
    disconnect(&m_radiusFreshnessTimer, nullptr, this, nullptr);
    connect(&m_radiusFreshnessTimer, &QTimer::timeout, this, [this] { update(); });
    const auto scheduleRadiusExpiry = [this] {
        m_radiusFreshnessTimer.stop();
        if (!m_location || !m_location->fix().timestamp().isValid())
            return;
        const auto age = m_location->fix().timestamp().msecsTo(QDateTime::currentDateTimeUtc());
        if (age >= 0 && age <= 120000)
            m_radiusFreshnessTimer.start(int(120001 - age));
    };
    scheduleRadiusExpiry();
    resetAutoZoom();
    if (!self || revision != m_locationRevision)
        return;
    if (m_location) {
        connect(m_location, &MapLocation::deviceFixChanged, this, [this] {
            if (effectivePalette() == Automatic)
                refreshPalette();
        });
        connect(m_location, &MapLocation::positionForNavigation, this,
                [this](const QGeoPositionInfo &fix, bool estimated) {
            m_routePlanner.updatePosition(fix, estimated);
            if (!estimated && RoutePlanner::isRoutingFixAccurate(fix))
                startTunnelEstimate();
        });
        connect(m_location, &MapLocation::updatesStopped, this, &MapView::stopTunnelEstimate);
        connect(m_location, &MapLocation::suspending, this, &MapView::stopTunnelEstimate);
        connect(m_location, &MapLocation::fixChanged, this, [this, scheduleRadiusExpiry] {
            scheduleRadiusExpiry();
            followBearing();
            followSpeed();
            refreshLinkedSpeedLimit();
            update();
        });
        connect(m_location, &MapLocation::followingChanged, this, &MapView::followBearing);
        connect(m_location, &MapLocation::followingChanged, this, [this] {
            m_navigationCamera->followingChanged();
        });
        connect(m_location, &MapLocation::followingChanged, this, &MapView::refreshLinkedSpeedLimit);
        connect(m_location, &MapLocation::centerRequested, this,
                [this](const QGeoCoordinate &coordinate, float minimumZoom) {
            if (m_gestureActive)
                return;
            if (!m_inputs.isEmpty() && m_inputs.constLast().type == Input::CenterOnLocation)
                minimumZoom = std::max(minimumZoom, float(m_inputs.takeLast().zoomDelta));
            const auto fix = m_location->fix();
            const auto displayed = fix.coordinate() == coordinate
                ? m_routePlanner.displayPosition(fix).coordinate() : coordinate;
            m_inputs.append(Input{Input::CenterOnLocation,
                                 {displayed.longitude(), displayed.latitude()}, minimumZoom});
            update();
        });
        connect(m_location, &QObject::destroyed, this, [this] {
            stopTunnelEstimate();
            resetAutoZoom();
            m_locationSimulation->locationDestroyed();
            resetLinkedRoad();
            if (effectivePalette() == Automatic)
                refreshPalette();
            update();
            emit locationChanged();
        });
    }
    resetLinkedRoad();
    if (effectivePalette() == Automatic)
        refreshPalette();
    update();
    emit locationChanged();
}

void MapView::avoidRoadAtPlace(const QPointF &location)
{
    const double tileY = std::ldexp(double(OsmAnd::Utilities::get31TileNumberY(location.y())), -31);
    const double zoomScale = std::exp2(m_zoom);
    const double metersPerPixel = OsmAnd::Utilities::getMetersPerTileUnit(
        m_zoom, tileY * zoomScale, baseTileSize);
    m_routePlanner.avoidRoad(location, 32 * metersPerPixel);
}

void MapView::chooseRoutePoint(const QPointF &pixel)
{
    m_inputs.append(Input{Input::PickRoutePoint, pixel});
    update();
}

void MapView::selectMapPoint(const QPointF &pixel)
{
    m_inputs.append(Input{Input::PickMapPoint, pixel});
    update();
}

void MapView::showPlace(const QPointF &location)
{
    showLinkedPlace(location, 0);
}

void MapView::showLinkedPlace(const QPointF &location, int zoom)
{
    m_navigationCamera->stopFollowingTimer();
    if (m_location)
        m_location->unlink();
    m_inputs.append(Input{Input::ShowPlace,
        {location.x(), std::clamp(location.y(), -85.05112878, 85.05112878)}, qreal(qBound(0, zoom, 31))});
    update();
}

void MapView::showRouteManeuver(const QPointF &location, const QString &caption)
{
    m_navigationCamera->stopFollowingTimer();
    if (m_location)
        m_location->unlink();
    Input input{Input::ShowManeuver,
        {location.x(), std::clamp(location.y(), -85.05112878, 85.05112878)}};
    input.caption = caption;
    m_inputs.append(input);
    update();
}

void MapView::showTrack(int row)
{
    m_navigationCamera->stopFollowingTimer();
    if (!m_tracks)
        return;
    const auto bounds = m_tracks->bounds(row);
    if (!bounds.isValid())
        return;
    m_tracks->setShown(row, true);
    if (m_location)
        m_location->unlink();
    m_inputs.append(Input{Input::FitBounds, {}, 0, 0, bounds});
    update();
}

void MapView::clearSelectedPlace()
{
    m_inputs.append(Input{Input::HidePlace, {}});
    update();
}

bool MapView::followTrack(int row, int segment, int route)
{
    return m_routePlanner.followTrack(m_tracks, row, segment, route,
                                      m_location ? m_location->fix() : QGeoPositionInfo());
}

void MapView::copyCoordinates(const QPointF &location, const QString &formatted)
{
    QGuiApplication::clipboard()->setText(!formatted.isEmpty() ? formatted : QStringLiteral("%1, %2")
        .arg(location.y(), 0, 'f', 6).arg(location.x(), 0, 'f', 6));
}

void MapView::routeToPlace(const QPointF &location, const QString &name, bool address)
{
    m_routePlanner.beginTo(location, m_location ? m_location->fix() : QGeoPositionInfo(), name, address);
}

bool MapView::openNavigationLink(const QUrl &url)
{
    const auto link = NavigationLink::parse(url);
    if (!link)
        return false;
    m_routePlanner.beginLinkedRoute(*link, m_location ? m_location->fix() : QGeoPositionInfo());
    if (!link->start.isValid() && m_routePlanner.state() == RoutePlanner::PickStart && m_location)
        m_location->startUpdates();
    return true;
}

void MapView::sortRouteStopsByDistance()
{
    m_routePlanner.sortStopsByDistance(m_location ? m_location->fix().coordinate() : QGeoCoordinate());
}

QString MapView::routeThroughMarkers(const QList<int> &rows, bool fromLocation, bool roundTrip)
{
    if (m_openedMaps.isEmpty())
        return tr("Open an offline map with routing data.");
    auto points = m_markers ? m_markers->selectedActiveLocations(rows) : QList<QPointF>();
    if (points.isEmpty())
        return tr("Select at least one active marker.");
    if (fromLocation) {
        if (m_location)
            m_location->startUpdates();
        const auto fix = m_location ? m_location->fix() : QGeoPositionInfo();
        if (!fix.isValid()) {
            return m_location && !m_location->message().isEmpty()
                ? m_location->message() : tr("Your location is unavailable.");
        }
        points.prepend({fix.coordinate().longitude(), fix.coordinate().latitude()});
    }
    if (roundTrip && points.size() > 1)
        points.append(points.constFirst());
    if (!m_routePlanner.beginThrough(points))
        return tr("Select two different locations to plan a route.");
    return {};
}

void MapView::reportMap(const QString &name, const QString &error, const QList<QUrl> &openedMaps,
                        const std::shared_ptr<const OsmAnd::IObfsCollection> &collection)
{
    const bool wasLoading = mapsLoading();
    m_reportedGeneration = m_generation;
    if (collection || name.isEmpty()) {
        clearTransitLine();
        m_stop = {};
        m_collection = collection;
        m_search.setCollection(collection);
        if (m_tracks)
            m_tracks->setMapCollection(collection);
    }
    if (m_mapName != name) {
        m_mapName = name;
        emit mapNameChanged();
    }
    if (m_error != error) {
        m_error = error;
        emit errorChanged();
    }
    if ((!openedMaps.isEmpty() || name.isEmpty()) && m_openedMaps != openedMaps) {
        m_openedMaps = openedMaps;
        m_routePlanner.setMaps(openedMaps);
        emit openedMapsChanged();
    }
    if (collection || name.isEmpty())
        resetLinkedRoad();
    if (wasLoading)
        emit mapsLoadingChanged();
}

void MapView::setOsmNotes(OsmNotes *notes)
{
    if (m_osmNotes == notes)
        return;
    if (m_osmNotes) {
        disconnect(m_osmNotes, nullptr, this, nullptr);
        m_osmNotes->setViewport({}, 0);
    }
    m_osmNotes = notes;
    const auto refresh = [this] {
        ++m_notesRevision;
        update();
    };
    if (notes) {
        connect(notes, &OsmNotes::notesChanged, this, refresh);
        connect(notes, &OsmNotes::preferencesChanged, this, refresh);
        connect(notes, &QObject::destroyed, this, [this, refresh] {
            refresh();
            emit osmNotesChanged();
        });
    }
    refresh();
    emit osmNotesChanged();
}

void MapView::setAisReceiver(AisReceiver *receiver)
{
    if (m_aisReceiver == receiver)
        return;
    if (m_aisReceiver)
        disconnect(m_aisReceiver, nullptr, this, nullptr);
    m_aisReceiver = receiver;
    const auto refresh = [this] { ++m_aisRevision; update(); };
    if (receiver) {
        connect(receiver, &AisReceiver::targetsChanged, this, refresh);
        connect(receiver, &AisReceiver::changed, this, refresh);
        connect(receiver, &QObject::destroyed, this, [this, refresh] {
            refresh();
            emit aisReceiverChanged();
        });
    }
    refresh();
    emit aisReceiverChanged();
}

void MapView::setMapDownloads(MapDownloads *downloads)
{
    if (m_mapDownloads == downloads)
        return;
    if (m_mapDownloads)
        disconnect(m_mapDownloads, nullptr, this, nullptr);
    m_mapDownloads = downloads;
    const auto refresh = [this] {
        ++m_downloadedRegionsRevision;
        update();
    };
    if (downloads) {
        connect(downloads, &MapDownloads::downloadedRegionsChanged, this, refresh);
        connect(downloads, &MapDownloads::regionBoundariesChanged,
                this, &MapView::downloadedRegionsAvailableChanged);
        connect(downloads, &QObject::destroyed, this, [this, refresh] {
            refresh();
            emit downloadedRegionsAvailableChanged();
        });
    }
    refresh();
    emit downloadedRegionsAvailableChanged();
}

bool MapView::downloadedRegionsAvailable() const
{
    return m_mapDownloads && m_mapDownloads->regionBoundariesAvailable();
}

void MapView::setShowDownloadedRegions(bool show)
{
    if (m_showDownloadedRegions == show)
        return;
    m_showDownloadedRegions = show;
    ++m_downloadedRegionsRevision;
    update();
    emit showDownloadedRegionsChanged();
}

void MapView::setLocationRadiusVisibility(int option)
{
    if (option < 0 || option > 3 || m_locationRadiusVisibility == option)
        return;
    m_locationRadiusVisibility = option;
    emit locationRadiusVisibilityChanged();
    update();
}

static void updateLayerViewports(const MapView &view, const QGeoRectangle &bounds, int zoom)
{
    if (auto *notes = view.osmNotes())
        notes->setViewport(bounds, zoom);
    for (auto *layer : {view.panoramax(), view.mapillary()}) {
        if (layer)
            layer->setViewport(bounds, zoom);
    }
}

void MapView::reportViewport(const QPointF &center, float zoom, float azimuth, const QGeoRectangle &bounds,
                             double metersPerPixel)
{
    updateLayerViewports(*this, bounds, qRound(zoom));
    if (!qFuzzyCompare(metersPerPixel, m_metersPerPixel)) {
        m_metersPerPixel = metersPerPixel;
        emit mapScaleChanged();
    }
    if (center == m_center && zoom == m_zoom && azimuth == m_azimuth)
        return;
    m_center = center;
    m_zoom = zoom;
    m_azimuth = azimuth;
    m_search.setCenter(center);
    if (effectivePalette() == Automatic && (!m_location || !m_location->deviceCoordinate().isValid()))
        refreshPalette();
    emit viewportChanged();
}

void MapView::reportMapAvailability(bool available)
{
    if (m_mapAvailable == available)
        return;
    m_mapAvailable = available;
    if (!available) {
        updateLayerViewports(*this, {}, 0);
        clearRuler();
    }
    if (effectivePalette() == Automatic)
        refreshPalette();
    emit mapAvailableChanged();
}
