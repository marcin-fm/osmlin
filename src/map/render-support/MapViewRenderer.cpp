#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "map/LocationRadius.h"
#include "MapViewRendererFactory.h"
#include "PinLayerOwner.h"
#include "map/routing/LocationSimulation.h"
#include "map/gestures/PinchActivationPolicy.h"
#include "articles/WikiArticle.h"
#include "map/poi/MapPoiOverlayRenderer.h"
#include "map/downloaded-regions/DownloadedRegionRenderer.h"
#include "imagery/StreetImageryLayer.h"
#include "imagery/StreetImageryRenderer.h"
#include "marine/AisRenderer.h"
#include "map/render-support/MapRenderPrimitives.h"
#include "media/MediaNotes.h"
#include "offline-maps/MapDownloads.h"
#include "map/viewport/ViewportBounds.h"
#include "map/coordinate-grid/CoordinateGrid.h"
#include "map/open/MapOpenScan.h"
#include "map/raster/RasterSourceSelection.h"
#include "map/raster/RasterLayerRenderer.h"
#include "map/marker-artwork/MarkerArtwork.h"
#include "map/elevation/ElevationGeoTiff.h"
#include "map/elevation/TerrainRenderer.h"
#include "map/weather/WeatherRenderer.h"
#include "weather/WeatherForecast.h"
#include "map/MapRenderAttributes.h"
#include "map/location/LocationRenderer.h"
#include "map/Track3DPolicy.h"
#include "desktop/GeoLink.h"
#include "search/poi-interpretation/PoiInterpretation.h"
#include "map/LocalRasterSource.h"
#include "map/OnlineRasterSources.h"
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
using namespace MarkerArtwork;
using namespace MapRenderPrimitives;

constexpr int baseTileSize = 256;
using MapRenderAttributes::transportStopsOption;

struct FrameRequest {
    explicit FrameRequest(MapView *item) : view(item) {}
    QPointer<MapView> view; // Accessed only by the GUI thread.
    std::atomic_bool pending = false;
};

}

class MapViewRenderer : public QQuickFramebufferObject::Renderer
{
public:
    explicit MapViewRenderer(MapView *view) : m_request(std::make_shared<FrameRequest>(view)) {}

    ~MapViewRenderer() override
    {
        if (m_renderer && m_renderer->isRenderingInitialized())
            m_renderer->releaseRendering(!QOpenGLContext::currentContext());
    }

    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override
    {
        return new QOpenGLFramebufferObject(size, QOpenGLFramebufferObject::CombinedDepthStencil);
    }

    void synchronize(QQuickFramebufferObject *item) override
    {
        auto *view = static_cast<MapView *>(item);
        m_renderObserver = view->m_renderObserver;
        m_renderedFrames = view->m_renderedFrames;
        m_measureCameraDistances = view->m_measureCameraDistances;
        if (m_cameraDistanceRevision != view->m_cameraDistanceRevision) {
            m_cameraDistanceRevision = view->m_cameraDistanceRevision;
            m_lastCameraDistances.reset();
        }
        m_logicalSize = view->size();
        m_inputs = std::exchange(view->m_inputs, {});
        if (m_rulerRevision != view->m_rulerRevision) {
            m_rulerRevision = view->m_rulerRevision;
            m_rulerPoints.reset();
            m_reportedRuler = {};
        }
        m_initialElevation = view->m_elevation;
        m_measurementRenderer.synchronize(view->m_measurementPaths, view->m_measurementPoints,
                                          view->m_measurementSelection);
        m_orientation = view->m_orientation;
        m_orientationRevision = view->m_orientationRevision;
        m_stylePending |= m_rasterRenderer.synchronize(*view->m_rasterSelection, *view, bool(m_renderer));
        if (m_night != view->m_night) {
            m_night = view->m_night;
            m_stylePending = true;
            m_poiOverlayRenderer.invalidateStops();
            m_gridPending |= m_grid.enabled;
        }
        if (!(m_labels == view->m_labels)) {
            m_labels = view->m_labels;
            m_stylePending |= m_rasterRenderer.mapSource() == MapView::OfflineVector;
        }
        const auto &appearance = view->m_appearance.effective();
        if (!(m_appearance == appearance)) {
            m_gridPending |= m_grid.enabled && m_appearance.textScale != appearance.textScale;
            m_appearance = appearance;
            m_stylePending = true;
        }
        if (!(m_grid == view->m_grid)) {
            m_gridPending = m_grid.enabled || view->m_grid.enabled;
            m_grid = view->m_grid;
        }
        if (m_externalStyles != view->m_styles.collection()) {
            m_externalStyles = view->m_styles.collection();
            m_styles = m_externalStyles ? m_externalStyles : MapStyles::bundled();
            m_stylePending = true;
        }
        auto effectiveOptions = view->m_renderOptions;
        auto effectiveAttributes = view->m_renderAttributes;
        if (!view->m_showTransport)
            MapRenderAttributes::suppressTransport(effectiveOptions, effectiveAttributes,
                view->renderAttributeGroups().value(QStringLiteral("transport")).toList());
        if (m_renderOptions != effectiveOptions) {
            if (m_renderOptions.contains(transportStopsOption) != effectiveOptions.contains(transportStopsOption))
                m_poiOverlayRenderer.invalidateStops();
            m_renderOptions = std::move(effectiveOptions);
            m_stylePending = true;
        }
        if (!(m_routeLayers == view->m_routeLayers)) {
            m_routeLayers = view->m_routeLayers;
            m_stylePending |= m_rasterRenderer.mapSource() == MapView::OfflineVector;
            m_trackRenderer.invalidate();
        }
        if (m_renderAttributes != effectiveAttributes) {
            m_renderAttributes = std::move(effectiveAttributes);
            m_stylePending |= m_rasterRenderer.mapSource() == MapView::OfflineVector;
            m_trackRenderer.invalidate();
        }
        const int contourZoom = view->m_topographyEnabled ? view->m_contourZoom : 0;
        if (m_contourZoom != contourZoom) {
            m_contourZoom = contourZoom;
            m_stylePending = true;
        }
        m_terrainRenderer.synchronize({view->m_terrainFiles,
            view->m_topographyEnabled ? view->m_terrainMode : MapView::NoTerrain,
            view->terrainOpacity(), view->m_terrainPaletteFiles, view->m_terrainPaletteRevision,
            view->terrainMinimumZoom(), view->terrainMaximumZoom()});
        m_weatherRenderer.synchronize(view->m_weather ? view->m_weather->layer() : WeatherForecast::Layer{});
        m_poiOverlayRenderer.synchronize(view->m_poiOverlay, view->m_search);
        bool snapped = false;
        const auto fix = view->m_location
            ? view->m_routePlanner.displayPosition(view->m_location->fix(), &snapped) : QGeoPositionInfo();
        const auto rawFix = view->m_location ? view->m_location->fix() : QGeoPositionInfo();
        const auto state = view->m_routePlanner.state();
        const bool routing = view->m_routePlanner.guiding() || state == RoutePlanner::Calculating
            || state == RoutePlanner::Ready;
        m_locationRenderer.synchronize(fix, rawFix, routing, snapped,
                                       LocationRadius::Freshness::isFresh(
                                           rawFix.timestamp(), QDateTime::currentDateTimeUtc()),
                                       view->m_locationRadiusVisibility);
        if (m_routeRenderer.revision() != view->m_routeRevision) {
            const auto route = view->m_routePlanner.points();
            const auto *itinerary = view->m_routePlanner.transitItinerary();
            m_routeRenderer.synchronize(view->m_routeRevision, route,
                view->m_transitLine ? QList<RouteProvider::TransitLeg>{*view->m_transitLine}
                    : itinerary ? itinerary->legs : QList<RouteProvider::TransitLeg>());
        }
        m_pinLayers.synchronize(view->m_favoriteLocations,
            view->m_markers ? view->m_markers->activeMarkers() : QList<MapMarkers::Marker>(),
            view->m_notesRevision, [&] {
                return view->m_osmNotes ? view->m_osmNotes->pins() : QList<OsmNotes::Pin>();
            },
            view->m_mediaNotesRevision, [&] {
                return view->m_mediaNotes ? view->m_mediaNotes->pins() : QList<MediaNotes::Pin>();
            });
        m_aisRenderer.synchronize(view->m_aisRevision, view->m_aisReceiver);
        m_panoramax.synchronize(view->m_panoramax.revision, view->m_panoramax.layer);
        m_mapillary.synchronize(view->m_mapillary.revision, view->m_mapillary.layer);
        m_downloadedRegions.synchronize(view->m_downloadedRegionsRevision,
                                        view->m_showDownloadedRegions, view->m_mapDownloads);
        m_boundsMinimumZoom = std::numeric_limits<int>::max();
        if (view->m_osmNotes && view->m_osmNotes->nearbyEnabled())
            m_boundsMinimumZoom = OsmNotes::MinimumNearbyZoom;
        for (auto *layer : {view->panoramax(), view->mapillary()}) {
            if (layer && layer->available() && layer->enabled() && layer->showOnMap())
                m_boundsMinimumZoom = std::min(m_boundsMinimumZoom, layer->minimumZoom());
        }
        m_trackRenderer.synchronize(view->m_tracksRevision, view->m_trackWaypointsRevision,
                                    view->m_tracks, view->m_recorder);
        if (m_generation != view->m_generation) {
            m_generation = view->m_generation;
            m_lastCameraDistances.reset();
            m_files = view->m_files;
            m_restoreCenter = view->m_restoreCenter;
            m_restoreZoom = view->m_restoreZoom;
            m_initialAzimuth = view->m_requestedAzimuth;
            m_discardPrevious = view->m_discardPrevious;
            m_openPending = true;
            m_reportedAvailability.reset();
        }
    }

    void render() override
    {
        const auto size = framebufferObject()->size();
        if (m_logicalSize.isEmpty()) {
            if (m_renderObserver)
                m_renderObserver(nullptr, 0);
            return;
        }
        auto *gl = QOpenGLContext::currentContext()->functions();
        gl->glDisable(GL_SCISSOR_TEST);
        gl->glDepthMask(GL_TRUE);
        gl->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        const qreal scale = size.width() / m_logicalSize.width();
        m_gridPending |= m_grid.enabled && m_scale != scale;
        m_scale = scale;
        if (m_openPending) {
            m_openPending = false;
            m_autoZoomTarget.reset();
            openMaps(size);
        }

        if (m_stylePending && (m_mapObjects || m_rasterRenderer.hasRasterLayer())) {
            if (initializeMap(size)) {
                m_stylePending = false;
                applyStyle();
            } else {
                report(m_mapName, MapView::tr("Could not load the OsmAnd map style or renderer."));
            }
        } else if (m_stylePending) {
            m_stylePending = false;
            m_rasterRenderer.reset(m_renderer.get());
            if (m_renderer) {
                m_terrainRenderer.reset(*m_renderer);
                m_weatherRenderer.reset(*m_renderer);
            }
        }
        m_rasterRenderer.updateIfPending(m_renderer.get());
        bool available = m_renderer && (m_rasterRenderer.hasRasterLayer() || m_mapObjects);
        bool rendered = false;
        if (available) {
            m_terrainRenderer.updateIfPending(*m_renderer);
            m_weatherRenderer.updateIfPending(*m_renderer, m_style, m_scale,
                m_appearance.magnifier / 100.0f, m_appearance.textScale / 100.0f, m_night);
            m_renderer->setWindowSize({size.width(), size.height()});
            m_renderer->setViewport({0, 0, size.height(), size.width()});
            if (!m_renderer->isRenderingInitialized() && !m_renderer->initializeRendering()) {
                available = false;
                report(m_mapName, MapView::tr("Could not initialize the OpenGL map renderer."));
            }
        }

        if (m_reportedAvailability != available) {
            m_reportedAvailability = available;
            const auto request = m_request;
            QMetaObject::invokeMethod(qApp, [request, available, generation = m_generation] {
                if (request->view && request->view->m_generation == generation)
                    request->view->reportMapAvailability(available);
            }, Qt::QueuedConnection);
        }

        if (available) {
            if (std::exchange(m_gridPending, false))
                updateCoordinateGrid();
            m_poiOverlayRenderer.updatePoi(*m_renderer, m_collection, m_scale);
            m_poiOverlayRenderer.updateStops(*m_renderer, m_collection, m_scale, m_night,
                                             m_renderOptions.contains(transportStopsOption));
            m_routeRenderer.update(*m_renderer, qRound(m_renderer->getZoom()), m_scale, m_style, m_night);
            m_pinLayers.updateFavorites(*m_renderer, m_scale);
            m_measurementRenderer.update(*m_renderer, m_scale);
            m_pinLayers.updateMarkers(*m_renderer, m_scale);
            m_pinLayers.updateNotes(*m_renderer, m_scale);
            m_locationRenderer.update(*m_renderer, m_scale);
            for (const auto &input : std::as_const(m_inputs))
                handleInput(input);
            advanceAutoZoom();
            const auto trackZoom = qRound(m_renderer->getZoom());
            m_panoramax.update(*m_renderer, trackZoom, m_scale);
            m_mapillary.update(*m_renderer, trackZoom, m_scale);
            if (m_rasterRenderer.mapSource() == MapView::OfflineVector && m_mapObjects
                && m_basemapLabels != (m_renderer->getZoomLevel() < MapLabelPreferences::DetailedMapZoom)) {
                m_stylePending = true;
                update();
            }
            const bool showMedia = trackZoom >= MediaNotes::MinimumZoom;
            m_pinLayers.updateMedia(*m_renderer, m_scale, showMedia);
            m_trackRenderer.update(*m_renderer, trackZoom, m_scale, m_style, m_styles, m_night,
                                   m_renderOptions, m_renderAttributes, m_routeLayers);
            m_aisRenderer.update(*m_renderer, trackZoom, m_scale, m_center, size);
            m_downloadedRegions.updateIfPending(*m_renderer);
            m_renderer->update();
            if (m_renderer->prepareFrame()) {
                rendered = m_renderer->renderFrame();
                if (rendered && m_renderedFrames)
                    m_renderedFrames->fetch_add(1, std::memory_order_relaxed);
                publishViewport();
                if (m_measureCameraDistances)
                    publishCameraDistances();
                publishRuler();
            }
        } else {
            gl->glClearColor(0.90f, 0.92f, 0.91f, 1.0f);
            gl->glClear(GL_COLOR_BUFFER_BIT);
        }
        if (m_renderObserver)
            m_renderObserver(rendered ? m_renderer.get() : nullptr, m_scale);
        m_inputs.clear();
        QQuickOpenGLUtils::resetOpenGLState();
    }

private:
    MapView::RenderObserver m_renderObserver;
    void publishRuler()
    {
        MapViewPrivate::RulerDisplay display;
        if (m_rulerPoints && (m_rulerFromTwoFingers || m_locationRenderer.fix().coordinate().isValid())) {
            auto [start, end] = *m_rulerPoints;
            if (!m_rulerFromTwoFingers) {
                const auto fix = m_locationRenderer.fix().coordinate();
                start = OsmAnd::Utilities::convertLatLonTo31(
                    {std::clamp(fix.latitude(), -85.05112878, 85.05112878), fix.longitude()});
            }
            OsmAnd::PointI startPixel, endPixel;
            if (m_renderer->obtainElevatedPointFromPosition(start, startPixel)
                && m_renderer->obtainElevatedPointFromPosition(end, endPixel)) {
                const auto a = OsmAnd::Utilities::convert31ToLatLon(start);
                const auto b = OsmAnd::Utilities::convert31ToLatLon(end);
                display = {{startPixel.x / m_scale, startPixel.y / m_scale},
                           {endPixel.x / m_scale, endPixel.y / m_scale},
                           QGeoCoordinate(a.latitude, a.longitude).distanceTo(
                               QGeoCoordinate(b.latitude, b.longitude)), m_night};
            }
        }
        if (display == m_reportedRuler)
            return;
        m_reportedRuler = display;
        const auto request = m_request;
        QMetaObject::invokeMethod(qApp, [request, display, revision = m_rulerRevision, generation = m_generation] {
            if (request->view && request->view->m_generation == generation
                && request->view->m_rulerRevision == revision)
                request->view->reportRuler(display);
        }, Qt::QueuedConnection);
    }

    template<typename Selection>
    void queueSelection(Selection select)
    {
        QMetaObject::invokeMethod(qApp, [request = m_request, generation = m_generation, select] {
            if (auto *view = request->view.data(); view && view->m_generation == generation)
                select(view);
        }, Qt::QueuedConnection);
    }

    void pickMapSymbol(const OsmAnd::PointI &point)
    {
        if (const auto target = m_aisRenderer.targetAt(*m_renderer, point, m_scale)) {
            queueSelection([target = *target, revision = m_aisRenderer.revision()](MapView *view) {
                if (view->m_aisRevision == revision)
                    emit view->aisTargetSelected(target.location, target.details);
            });
            return;
        }
        const auto *osmNote = nearestPin(*m_renderer, m_scale, point, m_pinLayers.notes());
        const auto *mediaNote = !osmNote && qRound(m_renderer->getZoom()) >= MediaNotes::MinimumZoom
            ? nearestPin(*m_renderer, m_scale, point, m_pinLayers.media()) : nullptr;
        if (osmNote || mediaNote) {
            queueSelection([id = osmNote ? osmNote->id : mediaNote->id, media = mediaNote != nullptr](MapView *view) {
                if (media)
                    emit view->mediaNoteSelected(id);
                else
                    emit view->osmNoteSelected(id);
            });
            return;
        }
        if (const auto pin = m_trackRenderer.waypointAt(*m_renderer, point, m_scale)) {
            queueSelection([pin = *pin, revision = m_trackRenderer.waypointRevision()](MapView *view) {
                if (view->m_trackWaypointsRevision == revision)
                    emit view->trackWaypointSelected(pin.fileName, pin.waypoint);
            });
            return;
        }
        auto picture = m_panoramax.pictureAt(*m_renderer, point, m_scale);
        auto selected = &MapView::panoramaxPictureSelected;
        if (!picture) {
            picture = m_mapillary.pictureAt(*m_renderer, point, m_scale);
            selected = &MapView::mapillaryPictureSelected;
        }
        if (picture) {
            queueSelection([id = *picture, selected](MapView *view) {
                emit (view->*selected)(id);
            });
            return;
        }
        const auto winner = m_poiOverlayRenderer.nearest(*m_renderer, point, m_scale);
        const auto &closest = winner.amenity;
        const auto &closestStop = winner.stop;
        if (closestStop) {
            const auto location = closestStop->location;
            const auto name = closestStop->getName(QLocale().name().section(QLatin1Char('_'), 0, 0), false);
            const auto id = QString::number(closestStop->id.id);
            queueSelection([location, name, id](MapView *view) {
                emit view->transitStopSelected({location.longitude, location.latitude}, name, id);
            });
            return;
        }
        if (!closest)
            return;

        const auto location = OsmAnd::Utilities::convert31ToLatLon(closest->position31);
        auto name = closest->getName(QLocale().name().section(QLatin1Char('_'), 0, 0), false);
        const auto categories = closest->getDecodedCategories();
        auto category = categories.first().subcategory;
        const bool wikipedia = std::any_of(categories.cbegin(), categories.cend(), [](const auto &value) {
            return value.category == QLatin1String("osmwiki");
        }) || !closest->getDecodedValue(QStringLiteral("wikipedia")).isEmpty();
        category.replace(QLatin1Char('_'), QLatin1Char(' '));
        if (name.isEmpty() && !category.isEmpty()) {
            name = category;
            name[0] = name.at(0).toUpper();
            category.clear();
        }
        showPlaceMarker(closest->position31);
        const auto osmPoi = PoiInterpretation::details(*closest);
        queueSelection([location, name, category, wikipedia, osmPoi](MapView *view) {
            emit view->poiSelected({location.longitude, location.latitude}, name, category, wikipedia, osmPoi);
        });
    }

    void publishCameraDistances()
    {
        const auto size = framebufferObject()->size();
        auto pixel = m_renderer->getState().fixedPixel;
        if (pixel.x < 0 || pixel.y < 0)
            pixel = OsmAnd::PointI(size.width() / 2, size.height() / 2);

        OsmAnd::PointI location;
        double target = 0;
        if (m_renderer->getLocationFromElevatedPoint(pixel, location))
            target = std::round(m_renderer->getMapTargetDistance(location, true) * 1000.0);
        double camera = std::round(m_renderer->getCameraHeightInMeters());
        if (!std::isfinite(camera) || camera < 0)
            camera = 0;
        if (!std::isfinite(target) || target < 0)
            target = 0;
        const std::pair distances(camera, target);
        if (m_lastCameraDistances == distances)
            return;
        m_lastCameraDistances = distances;

        QMetaObject::invokeMethod(qApp, [request = m_request, camera, target,
                                        generation = m_generation, revision = m_cameraDistanceRevision] {
            if (const auto view = request->view; view && view->m_generation == generation
                && view->m_cameraDistanceRevision == revision)
                view->reportCameraDistances(camera, target);
        }, Qt::QueuedConnection);
    }

    void publishViewport()
    {
        const auto location = OsmAnd::Utilities::convert31ToLatLon(m_renderer->getFutureState().target31);
        const QPointF center(location.longitude, location.latitude);
        const float zoom = m_renderer->getZoom();
        const float azimuth = m_renderer->getAzimuth();
        const float elevation = m_renderer->getElevationAngle();
        const auto size = framebufferObject()->size();
        const double metersPerPixel = m_renderer->getMapState().metersPerPixel
            * size.width() / m_logicalSize.width();
        if (center == m_center && zoom == m_zoom && azimuth == m_azimuth
            && elevation == m_viewportElevation && size == m_viewportSize
            && qFuzzyCompare(metersPerPixel, m_viewportMetersPerPixel)
            && m_boundsMinimumZoom == m_reportedBoundsMinimumZoom)
            return;

        m_center = center;
        m_zoom = zoom;
        m_azimuth = azimuth;
        m_viewportElevation = elevation;
        m_viewportSize = size;
        m_viewportMetersPerPixel = metersPerPixel;
        m_reportedBoundsMinimumZoom = m_boundsMinimumZoom;
        const auto bounds = ViewportBounds::calculate(center, zoom, m_boundsMinimumZoom, size,
            [this](const QPoint &corner, QPointF &point) {
                OsmAnd::PointI position;
                if (!m_renderer->getLocationFromScreenPoint(OsmAnd::PointI(corner.x(), corner.y()), position))
                    return false;
                const auto location = OsmAnd::Utilities::convert31ToLatLon(position);
                point = QPointF(location.longitude, location.latitude);
                return true;
            });
        const auto request = m_request;
        QMetaObject::invokeMethod(qApp, [request, center, zoom, azimuth, bounds, metersPerPixel,
                                      generation = m_generation] {
            if (request->view && request->view->m_generation == generation)
                request->view->reportViewport(center, zoom, azimuth, bounds, metersPerPixel);
        }, Qt::QueuedConnection);
    }

    void report(const QString &name, const QString &error, const QList<QUrl> &openedMaps = {},
                const std::shared_ptr<const OsmAnd::IObfsCollection> &collection = {})
    {
        const auto request = m_request;
        QMetaObject::invokeMethod(qApp, [request, name, error, openedMaps, collection, generation = m_generation] {
            if (request->view && request->view->m_generation == generation)
                request->view->reportMap(name, error, openedMaps, collection);
        }, Qt::QueuedConnection);
    }

    void openMaps(const QSize &size)
    {
        if (m_files.isEmpty()) {
            clearMaps();
            if (m_renderer && m_restoreZoom > 0)
                restoreCamera();
            return;
        }

        auto scan = MapOpenScan::scan(m_files);
        if (!scan.fit) {
            const auto error = MapView::tr("No readable .obf map with map data was found.");
            if (m_discardPrevious || !m_mapObjects)
                clearMaps(error);
            else
                report(m_mapName, error);
            return;
        }

        if (!initializeMap(size)) {
            report(m_mapName, MapView::tr("Could not load the OsmAnd map style or renderer."));
            return;
        }

        if (m_markers) {
            m_renderer->removeSymbolsProvider(m_markers);
            m_markers.reset();
            m_placeMarker.reset();
        }
        m_collection = scan.collection;
        m_poiOverlayRenderer.invalidateMap();
        m_mapObjects = std::make_shared<OsmAnd::ObfMapObjectsProvider>(
            scan.collection, OsmAnd::ObfMapObjectsProvider::Mode::BinaryMapObjectsAndRoads, 2);
        m_stylePending = true;

        const auto tileSize = qRound(baseTileSize * m_scale);
        const double fitZoom = ViewportBounds::mapOpenZoom(
            scan.fit->area.left(), scan.fit->area.top(), scan.fit->area.right(), scan.fit->area.bottom(),
            size, tileSize, scan.fit->minZoom, scan.fit->detailZoom, scan.fit->maxZoom);
        if (m_restoreZoom <= 0) {
            m_renderer->resetMapTarget();
            m_renderer->setZoom(fitZoom);
            m_renderer->setTarget(scan.fit->area.center());
        } else {
            restoreCamera();
        }

        m_anchor.reset();
        m_mapName = scan.names.join(QStringLiteral(", "));
        report(m_mapName, scan.unreadable.isEmpty() ? QString() :
            MapView::tr("Could not read: %1").arg(scan.unreadable.join(QStringLiteral(", "))),
            scan.openedMaps, scan.collection);
    }

    void clearMaps(const QString &error = {})
    {
        if (m_renderer) {
            if (m_symbols)
                m_renderer->removeSymbolsProvider(m_symbols);
        }
        m_poiOverlayRenderer.clearMap(m_renderer.get());
        if (m_renderer) {
            if (m_markers)
                m_renderer->removeSymbolsProvider(m_markers);
        }
        m_symbols.reset();
        m_markers.reset();
        m_placeMarker.reset();
        m_mapObjects.reset();
        m_collection.reset();
        m_anchor.reset();
        m_stylePending = true;
        m_mapName.clear();
        report({}, error);
    }

    void updateCoordinateGrid()
    {
        const float scale = m_scale * m_appearance.textScale / 100;
        m_coordinateGridRenderer.update(*m_renderer, m_grid, m_night, scale);
    }

    void applyStyle()
    {
        m_style = m_styles->getResolvedStyleByName(m_appearance.style);
        if (!m_style)
            m_style = m_styles->getResolvedStyleByName(QStringLiteral("default"));
        m_terrainRenderer.invalidate();
        m_weatherRenderer.invalidate();
        m_trackRenderer.invalidate();
        m_routeRenderer.invalidate();
        const float magnifier = m_appearance.magnifier / 100.0f;
        m_renderer->setVisualZoomShift(magnifier - 1.0f);
        const auto environment = std::make_shared<OsmAnd::MapPresentationEnvironment>(
            m_style, m_scale, magnifier, m_appearance.textScale / 100.0f);
        const int zoom = m_renderer->getZoomLevel();
        m_basemapLabels = zoom < MapLabelPreferences::DetailedMapZoom;
        const auto language = QLocale::languageToCode(QLocale().language());
        m_labels.applyTo(*environment, zoom, language);
        auto settings = MapRenderAttributes::baseSettings(m_renderOptions, m_night, m_contourZoom);
        if (m_style) {
            m_routeLayers.addTo(settings, *m_style);
            MapRenderAttributes::apply(settings, *m_style, m_renderAttributes);
        }
        if (m_rasterRenderer.mapSource() == MapView::OfflineVector && m_rasterRenderer.layers().underlay
            && !m_rasterRenderer.layers().showPolygons) {
            settings.insert(QStringLiteral("noPolygons"), QStringLiteral("true"));
            settings.insert(QStringLiteral("hideWaterPolygons"), QStringLiteral("true"));
        }
        environment->setSettings(settings);
        if (m_symbols)
            m_renderer->removeSymbolsProvider(m_symbols);
        m_symbols.reset();
        m_rasterRenderer.update(*m_renderer);
        if (m_rasterRenderer.mapSource() != MapView::OfflineVector) {
            m_renderer->setMapLayerProvider(0, m_rasterRenderer.baseProvider());
        } else if (m_mapObjects) {
            const auto tileSize = qRound(baseTileSize * m_scale * (magnifier > 2 ? 2 : std::min(magnifier, 1.0f)));
            const auto primitiviser = std::make_shared<OsmAnd::MapPrimitiviser>(environment);
            const auto primitives = std::make_shared<OsmAnd::MapPrimitivesProvider>(
                m_mapObjects, primitiviser, tileSize, OsmAnd::MapPrimitivesProvider::Mode::WithSurface);
            m_symbols = std::make_shared<OsmAnd::MapObjectsSymbolsProvider>(primitives, tileSize);
            m_renderer->setMapLayerProvider(0, std::make_shared<OsmAnd::MapRasterLayerProvider_Software>(
                primitives, true, false, true));
            m_renderer->addSymbolsProvider(m_symbols);
        } else {
            m_renderer->resetMapLayerProvider(0);
        }
        const auto color = [](uint32_t argb) { return OsmAnd::FColorRGB(OsmAnd::FColorARGB(argb)); };
        m_renderer->setBackgroundColor(color(environment->getDefaultBackgroundColor(
            OsmAnd::ZoomLevel(qBound(1, qRound(m_renderer->getZoom()), 31))).argb));
        m_renderer->setSkyColor(color(m_night ? 0xff304080 : 0xffffffff));
        m_renderer->setFogColor(color(m_night ? 0xff243060 : 0xffebe7e4));
    }

    void restoreCamera()
    {
        m_renderer->resetMapTarget();
        m_renderer->setZoom(m_restoreZoom);
        m_renderer->setTarget(OsmAnd::Utilities::convertLatLonTo31({m_restoreCenter.y(), m_restoreCenter.x()}));
    }

    bool initializeMap(const QSize &size)
    {
        if (m_renderer)
            return true;
        if (!m_styles)
            m_styles = MapStyles::bundled();
        if (!m_styles->getResolvedStyleByName(QStringLiteral("default")))
            return false;
        if (!initializeRenderer())
            return false;

        auto config = std::static_pointer_cast<OsmAnd::AtlasMapRendererConfiguration>(
            m_renderer->getConfiguration());
        config->referenceTileSizeOnScreenInPixels = qRound(baseTileSize * m_scale);
        m_renderer->setConfiguration(config);
        m_renderer->setWindowSize({size.width(), size.height()});
        m_renderer->setViewport({0, 0, size.height(), size.width()});
        m_renderer->setAzimuth(m_initialAzimuth);
        m_renderer->setElevationAngle(m_initialElevation);
        if (m_restoreZoom > 0) {
            restoreCamera();
        } else {
            m_renderer->setZoom(2);
            m_renderer->setTarget(OsmAnd::Utilities::convertLatLonTo31({0, 0}));
        }
        return true;
    }

    bool initializeRenderer()
    {
        if (m_renderer)
            return true;

#ifdef OSMLIN_USE_GLES
        constexpr auto rendererClass = OsmAnd::MapRendererClass::AtlasMapRenderer_OpenGLES2plus;
        constexpr bool usesGles = true;
#else
        constexpr auto rendererClass = OsmAnd::MapRendererClass::AtlasMapRenderer_OpenGL2plus;
        constexpr bool usesGles = false;
#endif
        if (QOpenGLContext::currentContext()->isOpenGLES() != usesGles) {
            qWarning("osmlin: the OpenGL context does not match the map renderer backend");
            return false;
        }
        const auto renderer = OsmAnd::createMapRenderer(rendererClass);
        if (!renderer)
            return false;

        OsmAnd::MapRendererSetupOptions options;
        options.gpuWorkerThreadEnabled = false;
        options.maxNumberOfRasterMapLayersInBatch = 3;
        options.frameUpdateRequestCallback = [weak = std::weak_ptr<FrameRequest>(m_request)](const auto *) {
            if (const auto request = weak.lock(); request && !request->pending.exchange(true)) {
                QMetaObject::invokeMethod(qApp, [request] {
                    request->pending = false;
                    if (request->view)
                        request->view->update();
                }, Qt::QueuedConnection);
            }
        };
        if (!renderer->setup(options))
            return false;

        m_renderer = renderer;
        return true;
    }

    OsmAnd::PointI pixel(const QPointF &point) const
    {
        return {qRound(point.x() * m_scale), qRound(point.y() * m_scale)};
    }

    void showPlaceMarker(const OsmAnd::PointI &location, const QString &caption = {})
    {
        if (!m_markers) {
            OsmAnd::TextRasterizer::Style captionStyle;
            captionStyle.setSize(14 * m_scale).setBold(true)
                .setColor(OsmAnd::ColorARGB(0xff202020u))
                .setHaloColor(OsmAnd::ColorARGB(0xffffffffu))
                .setHaloRadius(qRound(2 * m_scale));
            m_markers = std::make_shared<OsmAnd::MapMarkersCollection>();
            m_placeMarker = OsmAnd::MapMarkerBuilder()
                .setPosition(location)
                .setBaseOrder(-200001)
                .setPinIcon(placePin(m_scale, QColor(QStringLiteral("#2166ca"))))
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::Bottom)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .setCaptionStyle(captionStyle)
                .setCaptionTopSpace(4 * m_scale)
                .buildAndAddToCollection(m_markers);
            m_renderer->addSymbolsProvider(m_markers, true);
        } else if (m_placeMarker) {
            m_placeMarker->setPosition(location);
            m_placeMarker->setIsHidden(false);
        }
        if (m_placeMarker)
            m_placeMarker->setCaption(caption);
    }

    void startAutoZoom(const QPointF &position, double distance)
    {
        const auto size = framebufferObject()->size();
        const OsmAnd::LatLon origin(std::clamp(position.y(), -85.05112878, 85.05112878), position.x());
        const auto bearing = m_renderer->getAzimuth();
        const auto ahead = OsmAnd::Utilities::rhumbDestinationPoint(origin, distance, -bearing);
        const auto start = OsmAnd::Utilities::convertLatLonTo31(origin);
        const auto end = OsmAnd::Utilities::convertLatLonTo31(
            {std::clamp(ahead.latitude, -85.05112878, 85.05112878), ahead.longitude});
        const auto height = [this](const OsmAnd::PointI &point) {
            const auto meters = m_renderer->getHeightOfLocation(point);
            return std::isfinite(meters) && meters > -20000.0f ? meters : 0.0f;
        };
        const auto zoom = m_renderer->getZoom();
        const auto expected = m_renderer->getSurfaceZoomAfterPinchWithParams(
            start, zoom, bearing, start, height(start), {size.width() / 2, size.height() / 2},
            end, height(end), {size.width() / 2, size.height() / 3});
        if (!std::isfinite(expected) || expected < 0)
            return;
        const auto target = std::clamp(expected, m_renderer->getMinZoomLevel(), m_renderer->getMaxZoomLevel());
        if (std::abs(target - zoom) < 0.15f)
            return;
        if (!m_autoZoomTarget)
            m_autoZoomFrame.start();
        m_autoZoomTarget = target;
    }

    void advanceAutoZoom()
    {
        if (!m_autoZoomTarget)
            return;
        const auto zoom = m_renderer->getZoom();
        const auto remaining = *m_autoZoomTarget - zoom;
        // Android's speed zoom uses a constant rate of one zoom level per ten seconds.
        const auto step = m_autoZoomFrame.restart() * 0.0001f;
        if (std::abs(remaining) <= step) {
            m_renderer->setZoom(*m_autoZoomTarget);
            m_autoZoomTarget.reset();
        } else {
            m_renderer->setZoom(zoom + std::copysign(step, remaining));
            update();
        }
    }

    void handleInput(const MapView::Input &input)
    {
        const auto point = pixel(input.position);
        switch (input.type) {
        case MapView::Input::Begin: {
            OsmAnd::PointI location;
            if (m_renderer->getLocationFromScreenPoint(point, location)) {
                m_anchor = location;
                m_gestureZoom = m_renderer->getZoom();
                m_gestureAzimuth = m_renderer->getAzimuth();
                m_pinchActivation.reset();
            }
            break;
        }
        case MapView::Input::Move:
            if (m_anchor) {
                m_pinchActivation.update(input.zoomDelta, input.rotation,
                                         m_orientation == MapView::NorthUp);
                m_renderer->setMapTarget(point, *m_anchor);
                if (m_pinchActivation.zooming)
                    m_renderer->setZoom(m_gestureZoom + input.zoomDelta);
                if (m_pinchActivation.rotating)
                    m_renderer->setAzimuth(m_gestureAzimuth - input.rotation);
            }
            break;
        case MapView::Input::End: {
            if (m_anchor && m_pinchActivation.rotating) {
                const auto request = m_request;
                const auto azimuth = m_renderer->getAzimuth();
                QMetaObject::invokeMethod(qApp, [request, azimuth, generation = m_generation,
                                               revision = m_orientationRevision] {
                    auto *view = request->view.data();
                    if (!view || view->m_generation != generation || view->m_orientationRevision != revision)
                        return;
                    view->m_requestedAzimuth = azimuth;
                    if (view->m_orientation == MapView::ManualRotation) {
                        view->m_manualAzimuth = azimuth;
                        emit view->orientationChanged();
                    }
                }, Qt::QueuedConnection);
            }
            m_anchor.reset();
            const auto size = framebufferObject()->size();
            m_renderer->resetMapTargetPixelCoordinates({size.width() / 2, size.height() / 2});
            break;
        }
        case MapView::Input::Rotate:
            m_renderer->setAzimuth(input.rotation);
            break;
        case MapView::Input::Tilt:
            if (m_anchor)
                m_renderer->setMapTarget(point, *m_anchor);
            [[fallthrough]];
        case MapView::Input::Elevate:
            m_renderer->setElevationAngle(input.elevation);
            break;
        case MapView::Input::Zoom: {
            OsmAnd::PointI location;
            if (m_renderer->getLocationFromScreenPoint(point, location))
                m_renderer->setMapTarget(point, location);
            m_renderer->setZoom(m_renderer->getZoom() + input.zoomDelta);
            break;
        }
        case MapView::Input::CenterOnLocation:
            m_anchor.reset();
            m_renderer->resetMapTarget();
            m_renderer->setZoom(std::max(float(input.zoomDelta), m_renderer->getZoom()));
            m_renderer->setTarget(OsmAnd::Utilities::convertLatLonTo31(
                {std::clamp(input.position.y(), -85.05112878, 85.05112878), input.position.x()}));
            break;
        case MapView::Input::AutoZoom:
            startAutoZoom(input.position, input.zoomDelta);
            break;
        case MapView::Input::CancelAutoZoom:
            m_autoZoomTarget.reset();
            break;
        case MapView::Input::PickRoutePoint:
        case MapView::Input::PickMeasurementPoint:
        case MapView::Input::PickMapPoint: {
            OsmAnd::PointI location;
            if (m_renderer->getLocationFromScreenPoint(point, location)) {
                if (input.type == MapView::Input::PickMapPoint)
                    showPlaceMarker(location);
                const auto coordinates = OsmAnd::Utilities::convert31ToLatLon(location);
                const auto request = m_request;
                QMetaObject::invokeMethod(qApp, [request, coordinates, type = input.type, generation = m_generation] {
                    if (!request->view || request->view->m_generation != generation)
                        return;
                    const QPointF location(coordinates.longitude, coordinates.latitude);
                    if (type == MapView::Input::PickRoutePoint)
                        request->view->m_routePlanner.choosePoint(location);
                    else if (type == MapView::Input::PickMeasurementPoint)
                        emit request->view->measurementPointPicked(location);
                    else
                        emit request->view->mapPointSelected(location);
                }, Qt::QueuedConnection);
            }
            break;
        }
        case MapView::Input::PickPoi:
            pickMapSymbol(point);
            break;
        case MapView::Input::MeasureTap:
        case MapView::Input::MeasureTwoFingerTap: {
            OsmAnd::PointI first, second;
            m_rulerFromTwoFingers = input.type == MapView::Input::MeasureTwoFingerTap;
            if (m_renderer->getLocationFromScreenPoint(point, first)
                && (!m_rulerFromTwoFingers
                    || m_renderer->getLocationFromScreenPoint(pixel(input.secondPosition), second))) {
                m_rulerPoints = m_rulerFromTwoFingers ? std::pair{first, second} : std::pair{first, first};
            }
            break;
        }
        case MapView::Input::ShowManeuver:
        case MapView::Input::ShowPlace: {
            const auto location = OsmAnd::Utilities::convertLatLonTo31({input.position.y(), input.position.x()});
            m_anchor.reset();
            m_renderer->resetMapTarget();
            if (input.type == MapView::Input::ShowPlace)
                m_renderer->setZoom(input.zoomDelta > 0
                    ? std::clamp(float(input.zoomDelta), m_renderer->getMinZoomLevel(), m_renderer->getMaxZoomLevel())
                    : std::max(16.0f, m_renderer->getZoom()));
            m_renderer->setTarget(location);
            showPlaceMarker(location, input.caption);
            break;
        }
        case MapView::Input::FitBounds: {
            const auto &bounds = input.bounds;
            const auto north = OsmAnd::Utilities::get31TileNumberY(bounds.topLeft().latitude());
            const auto south = OsmAnd::Utilities::get31TileNumberY(bounds.bottomRight().latitude());
            const auto longitude = bounds.center().longitude();
            const double zoom = ViewportBounds::rotationSafeZoom(
                bounds.width(), north, south, m_logicalSize, baseTileSize);
            m_anchor.reset();
            m_renderer->resetMapTarget();
            m_renderer->setZoom(zoom);
            m_renderer->setTarget({OsmAnd::Utilities::get31TileNumberX(longitude),
                                   north + (south - north) / 2});
            if (m_placeMarker)
                m_placeMarker->setIsHidden(true);
            break;
        }
        case MapView::Input::HidePlace:
            if (m_placeMarker && !m_placeMarker->isHidden()) {
                m_placeMarker->setIsHidden(true);
                // Reconsider markers that were obscured by the selection pin.
                m_renderer->refreshSubsections({m_renderer->getSymbolsProviderSubsection(m_markers)});
            }
            break;
        }
    }

    const std::shared_ptr<FrameRequest> m_request;
    std::shared_ptr<std::atomic_uint> m_renderedFrames;
    bool m_measureCameraDistances = false;
    unsigned m_cameraDistanceRevision = 0;
    std::optional<std::pair<double, double>> m_lastCameraDistances;
    std::shared_ptr<OsmAnd::IMapRenderer> m_renderer;
    std::shared_ptr<OsmAnd::MapStylesCollection> m_styles;
    std::shared_ptr<OsmAnd::MapStylesCollection> m_externalStyles;
    std::shared_ptr<const OsmAnd::ResolvedMapStyle> m_style;
    MapAppearance m_appearance;
    MapLabelPreferences m_labels;
    bool m_basemapLabels = false;
    MapViewPrivate::CoordinateGrid m_grid;
    std::optional<std::pair<OsmAnd::PointI, OsmAnd::PointI>> m_rulerPoints;
    MapViewPrivate::RulerDisplay m_reportedRuler;
    bool m_rulerFromTwoFingers = false;
    uint m_rulerRevision = 0;
    MapViewPrivate::CoordinateGridRenderer m_coordinateGridRenderer;
    bool m_gridPending = false;
    std::shared_ptr<OsmAnd::ObfMapObjectsProvider> m_mapObjects;
    RasterLayerRenderer m_rasterRenderer;
    MapViewPrivate::TerrainRenderer m_terrainRenderer;
    MapViewPrivate::WeatherRenderer m_weatherRenderer;
    std::optional<bool> m_reportedAvailability;
    MeasurementRenderer m_measurementRenderer;
    bool m_night = false;
    QStringList m_renderOptions;
    QVariantMap m_renderAttributes;
    RouteLayers m_routeLayers;
    int m_contourZoom = 0;
    std::shared_ptr<const OsmAnd::IObfsCollection> m_collection;
    MapPoiOverlayRenderer m_poiOverlayRenderer;
    bool m_stylePending = false;
    std::shared_ptr<OsmAnd::MapObjectsSymbolsProvider> m_symbols;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_markers;
    std::shared_ptr<OsmAnd::MapMarker> m_placeMarker;
    LocationRenderer m_locationRenderer;
    RouteRenderer m_routeRenderer;
    PinLayerOwner m_pinLayers;
    DownloadedRegionRenderer m_downloadedRegions;
    AisRenderer m_aisRenderer;
    StreetImageryRenderer m_panoramax{StreetImageryRenderer::Provider::Panoramax};
    StreetImageryRenderer m_mapillary{StreetImageryRenderer::Provider::Mapillary};
    int m_boundsMinimumZoom = std::numeric_limits<int>::max();
    int m_reportedBoundsMinimumZoom = std::numeric_limits<int>::max();
    float m_viewportElevation = 90;
    QSize m_viewportSize;
    TrackRenderer m_trackRenderer;
    QList<MapView::Input> m_inputs;
    QSizeF m_logicalSize;
    QStringList m_files;
    QString m_mapName;
    uint m_generation = 0;
    bool m_openPending = false;
    bool m_discardPrevious = false;
    qreal m_scale = 1;
    QPointF m_center;
    float m_zoom = 0;
    double m_viewportMetersPerPixel = 0;
    QPointF m_restoreCenter;
    float m_restoreZoom = 0;
    float m_gestureZoom = 0;
    float m_gestureAzimuth = 0;
    float m_azimuth = 0;
    float m_initialAzimuth = 0;
    float m_initialElevation = 90;
    MapView::Orientation m_orientation = MapView::ManualRotation;
    quint64 m_orientationRevision = 0;
    PinchActivationPolicy::State m_pinchActivation;
    std::optional<OsmAnd::PointI> m_anchor;
    std::optional<float> m_autoZoomTarget;
    QElapsedTimer m_autoZoomFrame;
};

QQuickFramebufferObject::Renderer *createMapViewRenderer(MapView *view)
{
    return new MapViewRenderer(view);
}
