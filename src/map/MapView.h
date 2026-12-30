#pragma once
#include "navigation/NavigationCamera.h"
#include "gestures/TwoFingerGesturePolicy.h"
#include "ruler/MapTapRuler.h"
#include "raster/RasterLayers.h"
#include "render-support/FrameRateMonitor.h"
#include "appearance/MapAppearanceView.h"
#include "photo-layers/MapPhotoLayers.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteSimulation.h"
#include "render-support/MapRenderInput.h"
#include "render-support/MapServiceDeclarations.h"
#include <QCompass>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QtQmlIntegration>
#include <functional>
#include <limits>

namespace OsmAnd {
class IMapRenderer;
class IFavoriteLocationsCollection;
class IFavoriteLocation;
}

Q_MOC_INCLUDE("places/Favorites.h")
Q_MOC_INCLUDE("places/MapMarkers.h")
Q_MOC_INCLUDE("tracks/Tracks.h")
Q_MOC_INCLUDE("location/MapLocation.h")
Q_MOC_INCLUDE("map/OnlineRasterSources.h")
Q_MOC_INCLUDE("marine/AisReceiver.h")
Q_MOC_INCLUDE("media/MediaNotes.h")
Q_MOC_INCLUDE("imagery/StreetImageryLayer.h")
Q_MOC_INCLUDE("routing/measurement/MeasureRoute.h")
Q_MOC_INCLUDE("weather/WeatherForecast.h")
Q_MOC_INCLUDE("articles/WikipediaLookup.h")
Q_MOC_INCLUDE("editing/OsmNotes.h")
Q_MOC_INCLUDE("tracks/recording/TrackRecorder.h")
Q_MOC_INCLUDE("search/MapSearch.h")

class MapView : public MapAppearanceView
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString mapName READ mapName NOTIFY mapNameChanged FINAL)
    Q_PROPERTY(bool mapAvailable READ mapAvailable NOTIFY mapAvailableChanged FINAL)
    Q_PROPERTY(bool mapsLoading READ mapsLoading NOTIFY mapsLoadingChanged FINAL)
    Q_PROPERTY(WikipediaLookup *wikipediaLookup READ wikipediaLookup CONSTANT FINAL)
    Q_PROPERTY(MapSource mapSource READ mapSource WRITE setMapSource NOTIFY mapSourceChanged FINAL)
    Q_PROPERTY(QString localBaseTitle READ localBaseTitle NOTIFY localRasterSourcesChanged FINAL)
    Q_PROPERTY(QString localOverlayTitle READ localOverlayTitle NOTIFY localRasterSourcesChanged FINAL)
    Q_PROPERTY(QString localUnderlayTitle READ localUnderlayTitle NOTIFY localRasterSourcesChanged FINAL)
    Q_PROPERTY(QString onlineBaseTitle READ onlineBaseTitle NOTIFY onlineRasterSourcesChanged FINAL)
    Q_PROPERTY(QString onlineOverlayTitle READ onlineOverlayTitle NOTIFY onlineRasterSourcesChanged FINAL)
    Q_PROPERTY(QString onlineUnderlayTitle READ onlineUnderlayTitle NOTIFY onlineRasterSourcesChanged FINAL)
    Q_PROPERTY(bool rasterOverlay READ rasterOverlay WRITE setRasterOverlay NOTIFY rasterLayersChanged FINAL)
    Q_PROPERTY(bool rasterUnderlay READ rasterUnderlay WRITE setRasterUnderlay NOTIFY rasterLayersChanged FINAL)
    Q_PROPERTY(int overlayOpacity READ overlayOpacity WRITE setOverlayOpacity NOTIFY rasterLayersChanged FINAL)
    Q_PROPERTY(int vectorOpacity READ vectorOpacity WRITE setVectorOpacity NOTIFY rasterLayersChanged FINAL)
    Q_PROPERTY(bool underlayPolygons READ underlayPolygons WRITE setUnderlayPolygons NOTIFY rasterLayersChanged FINAL)
    Q_PROPERTY(bool rasterLayersEnabled READ rasterLayersEnabled WRITE setRasterLayersEnabled NOTIFY rasterLayersEnabledChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(MapSearch *search READ search CONSTANT FINAL)
    Q_PROPERTY(RoutePlanner *routePlanner READ routePlanner CONSTANT FINAL)
    Q_PROPERTY(Favorites *favorites READ favorites WRITE setFavorites NOTIFY favoritesChanged FINAL)
    Q_PROPERTY(bool showParking READ showParking WRITE setShowParking NOTIFY showParkingChanged FINAL)
    Q_PROPERTY(bool showFavorites READ showFavorites WRITE setShowFavorites NOTIFY showFavoritesChanged FINAL)
    Q_PROPERTY(bool showDownloadedRegions READ showDownloadedRegions WRITE setShowDownloadedRegions NOTIFY showDownloadedRegionsChanged FINAL)
    Q_PROPERTY(int locationRadiusVisibility READ locationRadiusVisibility WRITE setLocationRadiusVisibility NOTIFY locationRadiusVisibilityChanged FINAL)
    Q_PROPERTY(bool downloadedRegionsAvailable READ downloadedRegionsAvailable NOTIFY downloadedRegionsAvailableChanged FINAL)
    Q_PROPERTY(Tracks *tracks READ tracks WRITE setTracks NOTIFY tracksChanged FINAL)
    Q_PROPERTY(MapLocation *location READ location WRITE setLocation NOTIFY locationChanged FINAL)
    Q_PROPERTY(WeatherForecast *weather READ weather WRITE setWeather NOTIFY weatherChanged FINAL)
    Q_PROPERTY(bool simulateNavigation READ simulateNavigation WRITE setSimulateNavigation NOTIFY simulateNavigationChanged FINAL)
    Q_PROPERTY(SimulationMode simulationMode READ simulationMode WRITE setSimulationMode NOTIFY simulationModeChanged FINAL)
    Q_PROPERTY(int simulationSpeed READ simulationSpeed WRITE setSimulationSpeed NOTIFY simulationSpeedChanged FINAL)
    Q_PROPERTY(int minimumSimulationSpeed READ minimumSimulationSpeed CONSTANT FINAL)
    Q_PROPERTY(int maximumSimulationSpeed READ maximumSimulationSpeed CONSTANT FINAL)
    Q_PROPERTY(bool gpxSimulationActive READ gpxSimulationActive NOTIFY gpxSimulationActiveChanged FINAL)
    Q_PROPERTY(MapMarkers *markers READ markers WRITE setMarkers NOTIFY markersChanged FINAL)
    Q_PROPERTY(OsmNotes *osmNotes READ osmNotes WRITE setOsmNotes NOTIFY osmNotesChanged FINAL)
    Q_PROPERTY(MediaNotes *mediaNotes READ mediaNotes WRITE setMediaNotes NOTIFY mediaNotesChanged FINAL)
    Q_PROPERTY(AisReceiver *aisReceiver READ aisReceiver WRITE setAisReceiver NOTIFY aisReceiverChanged FINAL)
    Q_PROPERTY(StreetImageryLayer *panoramax READ panoramax WRITE setPanoramax NOTIFY panoramaxChanged FINAL)
    Q_PROPERTY(StreetImageryLayer *mapillary READ mapillary WRITE setMapillary NOTIFY mapillaryChanged FINAL)
    Q_PROPERTY(TrackRecorder *recorder READ recorder WRITE setRecorder NOTIFY recorderChanged FINAL)
    Q_PROPERTY(bool distanceByTap READ distanceByTap WRITE setDistanceByTap NOTIFY distanceByTapSettingsChanged FINAL)
    Q_PROPERTY(bool distanceByTapLarge READ distanceByTapLarge WRITE setDistanceByTapLarge NOTIFY distanceByTapSettingsChanged FINAL)
    Q_PROPERTY(QPointF rulerStart READ rulerStart NOTIFY rulerChanged FINAL)
    Q_PROPERTY(QPointF rulerEnd READ rulerEnd NOTIFY rulerChanged FINAL)
    Q_PROPERTY(double rulerDistance READ rulerDistance NOTIFY rulerChanged FINAL)
    Q_PROPERTY(bool rulerNight READ rulerNight NOTIFY rulerChanged FINAL)
    Q_PROPERTY(bool hasDepthMaps READ hasDepthMaps NOTIFY openedMapsChanged FINAL)
    Q_PROPERTY(Orientation orientation READ orientation WRITE setOrientation NOTIFY orientationChanged FINAL)
    Q_PROPERTY(bool relativeBearingEnabled READ relativeBearingEnabled WRITE setRelativeBearingEnabled NOTIFY relativeBearingEnabledChanged FINAL)
    Q_PROPERTY(double compassHeading READ compassHeading NOTIFY compassHeadingChanged FINAL)
    Q_PROPERTY(QPointF center READ center NOTIFY viewportChanged FINAL)
    Q_PROPERTY(float zoom READ zoom NOTIFY viewportChanged FINAL)
    Q_PROPERTY(bool measureFrameRate READ measureFrameRate WRITE setMeasureFrameRate NOTIFY measureFrameRateChanged FINAL)
    Q_PROPERTY(double framesPerSecond READ framesPerSecond NOTIFY framesPerSecondChanged FINAL)
    Q_PROPERTY(bool measureCameraDistances READ measureCameraDistances WRITE setMeasureCameraDistances NOTIFY measureCameraDistancesChanged FINAL)
    Q_PROPERTY(double cameraDistance READ cameraDistance NOTIFY cameraDistancesChanged FINAL)
    Q_PROPERTY(double targetDistance READ targetDistance NOTIFY cameraDistancesChanged FINAL)
    Q_PROPERTY(double metersPerPixel READ metersPerPixel NOTIFY mapScaleChanged FINAL)
    Q_PROPERTY(float azimuth READ azimuth NOTIFY viewportChanged FINAL)
    Q_PROPERTY(float elevation READ elevation NOTIFY elevationChanged FINAL)
    Q_PROPERTY(bool transitLineVisible READ transitLineVisible NOTIFY transitLineVisibleChanged FINAL)
    Q_PROPERTY(QString linkedSpeedLimit READ linkedSpeedLimit NOTIFY linkedSpeedLimitChanged FINAL)
    Q_PROPERTY(bool maximumSpeedWidgetEnabled READ maximumSpeedWidgetEnabled WRITE setMaximumSpeedWidgetEnabled NOTIFY maximumSpeedWidgetEnabledChanged FINAL)
    Q_PROPERTY(QString maximumSpeedWidget READ maximumSpeedWidget NOTIFY maximumSpeedWidgetChanged FINAL)

public:
    enum MapSource { OfflineVector, OsmAndHd, LocalRaster, OnlineRaster };
    Q_ENUM(MapSource)
    enum RasterRole { BaseRaster, OverlayRaster, UnderlayRaster };
    Q_ENUM(RasterRole)
    enum Orientation { NorthUp, MovementDirection, CompassDirection, ManualRotation };
    Q_ENUM(Orientation)
    enum SimulationMode {
        FastPreview = RouteSimulation::FastPreview,
        FixedSpeed = RouteSimulation::FixedSpeed,
        Realistic = RouteSimulation::Realistic
    };
    Q_ENUM(SimulationMode)

    explicit MapView(QQuickItem *parent = nullptr);
    ~MapView() override;
    Renderer *createRenderer() const override;

    QString mapName() const;
    bool mapAvailable() const;
    bool mapsLoading() const;
    WikipediaLookup *wikipediaLookup() const { return m_wikipediaLookup; }
    MapSource mapSource() const;
    void setMapSource(MapSource source);
    QString localBaseTitle() const;
    QString localOverlayTitle() const;
    QString localUnderlayTitle() const;
    Q_INVOKABLE QUrl localRasterSource(RasterRole role) const;
    Q_INVOKABLE bool setLocalRasterSource(RasterRole role, const QUrl &path);
    Q_INVOKABLE QVariantList pluginRasterSources() const;
    void setPluginRasterSources(const QString &owner, const QVariantList &sources);
    QUrl suspendedPluginRasterSource(RasterRole role) const;
    bool suspendedPluginBaseActive() const;
    void restoreSuspendedPluginRasterSource(RasterRole role, const QUrl &url, bool baseActive);
    void discardMissingPluginRasterSources(const QString &owner);
    QString onlineBaseTitle() const;
    QString onlineOverlayTitle() const;
    QString onlineUnderlayTitle() const;
    Q_INVOKABLE QString onlineRasterSource(RasterRole role) const;
    Q_INVOKABLE bool setOnlineRasterSource(RasterRole role, OnlineRasterSources *catalog, const QString &name);
    bool rasterOverlay() const { return m_rasterLayers.overlay; }
    bool rasterUnderlay() const { return m_rasterLayers.underlay; }
    int overlayOpacity() const { return m_rasterLayers.overlayOpacity; }
    int vectorOpacity() const { return m_rasterLayers.vectorOpacity; }
    bool underlayPolygons() const { return m_rasterLayers.showPolygons; }
    bool rasterLayersEnabled() const { return m_rasterLayersEnabled; }
    void setRasterLayersEnabled(bool enabled);
    void setRasterOverlay(bool enabled);
    void setRasterUnderlay(bool enabled);
    void setOverlayOpacity(int opacity);
    void setVectorOpacity(int opacity);
    void setUnderlayPolygons(bool enabled);
    QString error() const;
    QList<QUrl> openedMaps() const;
    bool hasDepthMaps() const;
    QPointF center() const;
    float zoom() const;
    bool measureFrameRate() const { return m_frameRateMonitor.enabled(); }
    void setMeasureFrameRate(bool enabled);
    double framesPerSecond() const { return m_frameRateMonitor.rate(); }
    bool measureCameraDistances() const { return m_measureCameraDistances; }
    void setMeasureCameraDistances(bool enabled);
    double cameraDistance() const { return m_cameraDistance; }
    double targetDistance() const { return m_targetDistance; }
    double metersPerPixel() const { return m_metersPerPixel; }
    MapSearch *search();
    RoutePlanner *routePlanner();
    Favorites *favorites() const;
    void setFavorites(Favorites *favorites);
    bool showParking() const { return m_showParking; }
    bool showFavorites() const { return m_showFavorites; }
    void setShowFavorites(bool show);
    void setShowParking(bool show);
    Tracks *tracks() const;
    void setTracks(Tracks *tracks);
    MapLocation *location() const;
    void setLocation(MapLocation *location);
    WeatherForecast *weather() const;
    void setWeather(WeatherForecast *weather);
    bool simulateNavigation() const;
    void setSimulateNavigation(bool enabled);
    SimulationMode simulationMode() const;
    void setSimulationMode(SimulationMode mode);
    int simulationSpeed() const;
    int minimumSimulationSpeed() const { return RouteSimulation::minimumSpeedKmh; }
    int maximumSimulationSpeed() const { return RouteSimulation::maximumSpeedKmh; }
    void setSimulationSpeed(int speedKmh);
    bool gpxSimulationActive() const;
    Q_INVOKABLE bool startGpxSimulation(const QUrl &file, double speedup, int cutoffMeters, bool currentRecording = false);
    Q_INVOKABLE void stopGpxSimulation();
    MapMarkers *markers() const;
    void setMarkers(MapMarkers *markers);
    OsmNotes *osmNotes() const;
    void setOsmNotes(OsmNotes *notes);
    MediaNotes *mediaNotes() const;
    void setMediaNotes(MediaNotes *notes);
    AisReceiver *aisReceiver() const;
    void setAisReceiver(AisReceiver *receiver);
    void setMapDownloads(MapDownloads *downloads);
    bool showDownloadedRegions() const { return m_showDownloadedRegions; }
    void setShowDownloadedRegions(bool show);
    int locationRadiusVisibility() const { return m_locationRadiusVisibility; }
    void setLocationRadiusVisibility(int option);
    bool downloadedRegionsAvailable() const;
    StreetImageryLayer *panoramax() const;
    void setPanoramax(StreetImageryLayer *layer);
    StreetImageryLayer *mapillary() const;
    void setMapillary(StreetImageryLayer *layer);
    TrackRecorder *recorder() const;
    void setRecorder(TrackRecorder *recorder);
    bool distanceByTap() const { return m_tapRuler.enabled(); }
    bool distanceByTapLarge() const { return m_tapRuler.large(); }
    void setDistanceByTap(bool enabled);
    void setDistanceByTapLarge(bool large);
    QPointF rulerStart() const { return m_tapRuler.display().start; }
    QPointF rulerEnd() const { return m_tapRuler.display().end; }
    double rulerDistance() const { return m_tapRuler.display().meters; }
    bool rulerNight() const { return m_tapRuler.display().night; }
    Q_INVOKABLE void measureTap(const QPointF &position);
    Q_INVOKABLE void measureTwoFingerTap(const QPointF &first, const QPointF &second);
    Q_INVOKABLE void clearRuler();
    static void configureTerrainProjections();
    static void configureGraphics();
    Q_INVOKABLE void selectPoi(const QPointF &pixel);
    Q_INVOKABLE bool activateFavoriteChoice(int index);
    Q_INVOKABLE void activateMapChoice(int index);
    Q_INVOKABLE void clearFavoriteChoices();
    Q_INVOKABLE void showSelectionPin(const QPointF &location);
    Orientation orientation() const;
    void setOrientation(Orientation orientation);
    bool relativeBearingEnabled() const { return m_relativeBearingEnabled; }
    void setRelativeBearingEnabled(bool enabled);
    double compassHeading() const { return m_compassHeading; }
    float azimuth() const;
    float targetAzimuth() const { return m_requestedAzimuth; }
    float manualAzimuth() const;
    void restoreOrientation(Orientation orientation, float azimuth, float manualAzimuth);
    float elevation() const { return m_elevation; }
    float preferredTilt() const { return m_preferredTilt; }
    void restoreTilt(float elevation, float preferredTilt);

    Q_INVOKABLE void openMaps(const QList<QUrl> &urls);
    Q_INVOKABLE void activateInstalledMap(const QUrl &file);
    Q_INVOKABLE void deactivateInstalledMap(const QUrl &file);
    void restoreMaps(const QList<QUrl> &urls, const QPointF &center, float zoom);
    Q_INVOKABLE QObject *overlayItemOwner(QQuickItem *item) const;
    Q_INVOKABLE void beginGesture(const QPointF &position, bool dragging = true);
    Q_INVOKABLE void moveGesture(const QPointF &position, qreal zoomDelta = 0, qreal rotation = 0);
    Q_INVOKABLE void moveTwoFingerGesture(const QPointF &firstStart, const QPointF &secondStart,
                                          const QPointF &first, const QPointF &second,
                                          qreal scale, qreal rotation);
    Q_INVOKABLE void endGesture();
    Q_INVOKABLE void zoomAt(const QPointF &position, qreal delta);
    Q_INVOKABLE void showPlace(const QPointF &location);
    Q_INVOKABLE void showLinkedPlace(const QPointF &location, int zoom);
    Q_INVOKABLE void revealPlace(const QPointF &location, const QRectF &safeRect);
    Q_INVOKABLE void showRouteManeuver(const QPointF &location, const QString &caption);
    Q_INVOKABLE QPointF markerSortReference() const;
    Q_INVOKABLE bool showTrack(int row, const QString &selection = {});
    Q_INVOKABLE void showTransitRoute();
    Q_INVOKABLE void showTransitLeg(int index);
    Q_INVOKABLE void lookupTransitStop(const QPointF &location, const QString &id);
    bool transitLineVisible() const;
    QString linkedSpeedLimit() const;
    bool maximumSpeedWidgetEnabled() const;
    void setMaximumSpeedWidgetEnabled(bool enabled);
    QString maximumSpeedWidget() const;
    Q_INVOKABLE void showTransitLine(int index);
    Q_INVOKABLE void clearTransitLine();
    Q_INVOKABLE bool followTrack(int row, int segment, int route);
    Q_INVOKABLE QString followSavedTrack(int row, int segment, int route);
    Q_INVOKABLE void clearSelectedPlace();
    Q_INVOKABLE void copyCoordinates(const QPointF &location, const QString &formatted = {});
    Q_INVOKABLE void routeToPlace(const QPointF &location, const QString &name = {}, bool address = false);
    Q_INVOKABLE bool openNavigationLink(const QUrl &url);
    Q_INVOKABLE void sortRouteStopsByDistance();
    Q_INVOKABLE QString routeThroughMarkers(const QList<int> &rows, bool fromLocation, bool roundTrip);
    Q_INVOKABLE QVariantMap routeThroughMarkersResult(const QList<int> &rows, bool fromLocation, bool roundTrip);
    Q_INVOKABLE void avoidRoadAtPlace(const QPointF &location);
    Q_INVOKABLE void chooseRoutePoint(const QPointF &pixel);
    Q_INVOKABLE void selectMapPoint(const QPointF &pixel);
    Q_INVOKABLE void pickMeasurementPoint(const QPointF &pixel);
    Q_INVOKABLE void setMeasurementOverlay(const QVariantList &paths, const QVariantList &points, int selected);
    Q_INVOKABLE QString saveMeasurement(const MeasureRoute *editor, const QString &name);
    Q_INVOKABLE bool loadMeasurement(int trackRow, int segment, int route, MeasureRoute *editor);
    Q_INVOKABLE bool navigateMeasurement(const MeasureRoute *editor);
    Q_INVOKABLE void resetRotation();
    Q_INVOKABLE void cycleOrientation();
    Q_INVOKABLE void toggleTilt();

signals:
    void windowTouchCanceled();
    void mapNameChanged();
    void mapAvailableChanged();
    void mapSourceChanged();
    void localRasterSourcesChanged();
    void suspendedPluginRasterSourcesChanged();
    void onlineRasterSourcesChanged();
    void errorChanged();
    void openedMapsChanged();
    void mapsLoadingChanged();
    void rasterLayersChanged();
    void rasterLayersEnabledChanged();
    void viewportChanged();
    void measureFrameRateChanged();
    void framesPerSecondChanged();
    void measureCameraDistancesChanged();
    void cameraDistancesChanged();
    void mapScaleChanged();
    void favoritesChanged();
    void showParkingChanged();
    void showFavoritesChanged();
    void mapPointSelected(const QPointF &location);
    void trackWaypointSelected(const QString &fileName, const QVariantMap &waypoint);
    void aisTargetSelected(const QPointF &location, const QVariantMap &details);
    void measurementPointPicked(const QPointF &location);
    void poiSelected(const QPointF &location, const QString &name, const QString &category, bool wikipedia, const QVariantMap &osmPoi);
    void multiplePoisSelected(const QVariantList &pois);
    void favoriteSelected(const QPointF &location, const QString &name, const QString &description, const QString &address);
    void transitStopSelected(const QPointF &location, const QString &name, const QString &id);
    void transitStopLoaded(const QString &name, const QVariantList &lines);
    void transitLineVisibleChanged();
    void linkedSpeedLimitChanged();
    void maximumSpeedWidgetEnabledChanged();
    void maximumSpeedWidgetChanged();
    void tracksChanged();
    void locationChanged();
    void weatherChanged();
    void simulateNavigationChanged();
    void simulationModeChanged();
    void simulationSpeedChanged();
    void gpxSimulationActiveChanged();
    void markersChanged();
    void osmNotesChanged();
    void osmNoteSelected(const QString &id);
    void mediaNotesChanged();
    void aisReceiverChanged();
    void showDownloadedRegionsChanged();
    void locationRadiusVisibilityChanged();
    void downloadedRegionsAvailableChanged();
    void mediaNoteSelected(const QString &id);
    void panoramaxChanged();
    void panoramaxPictureSelected(const QString &id);
    void mapillaryChanged();
    void mapillaryPictureSelected(const QString &id);
    void recorderChanged();
    void distanceByTapSettingsChanged();
    void rulerChanged();
    void orientationChanged();
    void relativeBearingEnabledChanged();
    void compassHeadingChanged();
    void elevationChanged();
    void tiltPreferenceChanged();
private slots:
    void advanceSimulation();
    void advanceTunnelEstimate();

private:
    QGeoCoordinate paletteCoordinate() const override;
    void initializeLinkedRoadSpeed();
    void updateCompassHeading(double heading);
    friend class MapViewRenderer;
    friend class MapPickController;
    friend class MapViewTest;
    friend class HelpTest;
    friend class MapMarkerTest;
    friend class SavedPlaceSelectionTest;
    friend class PublicTransportTest;
    friend class TrackLibraryChangeTest;
    friend class PoiFilterTest;
    // Installed on the GUI thread; render-thread callbacks can outlive removal and receive nullptr on failure.
    using RenderObserver = std::function<void(OsmAnd::IMapRenderer *, qreal)>;
    friend class RasterSourceSelection;
    friend class RasterLayerRenderer;
    void startTunnelEstimate();
    void stopTunnelEstimate();
    MapTapRuler m_tapRuler;
    QTimer m_radiusFreshnessTimer;
    void setRasterLayers(const RasterLayers &layers);

    using Input = MapRenderInput;

    void requestMaps(const QList<QUrl> &urls, float restoredZoom, bool discardPrevious = false);
    void startMapLoad();
    void reportMap(const QString &name, const QString &error, const QList<QUrl> &openedMaps,
                   const std::shared_ptr<const OsmAnd::IObfsCollection> &collection);
    void reportViewport(const QPointF &center, float zoom, float azimuth, const QGeoRectangle &bounds,
                        double metersPerPixel);
    void reportCameraDistances(double cameraDistance, double targetDistance);
    void reportMapAvailability(bool available);
    void startRulerInput(const Input &input);
    void reportRuler(unsigned revision, const MapViewPrivate::RulerDisplay &display);
    uint rulerRevision() const { return m_tapRuler.revision(); }
    void applyOrientation(Orientation orientation, std::optional<float> restoredAzimuth);
    void rotateTo(float azimuth);
    void elevateTo(float elevation, const std::optional<QPointF> &anchor = {});
    bool automaticRotationAllowed() const;
    void followBearing();
    void followSpeed();
    void pauseAutoZoom();
    void resetAutoZoom();
    void refreshFavoriteLocations();
    bool favoriteChoiceValid(const std::shared_ptr<const OsmAnd::IFavoriteLocationsCollection> &collection,
                             const std::shared_ptr<OsmAnd::IFavoriteLocation> &favorite, const QVariantMap &details) const;
    void refreshTracks();
    void refreshTrackWaypoints();
    void setTransitLine(const RouteProvider::TransitLeg &leg, bool isLeg);
    void fitTransitLegs(const QList<RouteProvider::TransitLeg> &legs);

    std::unique_ptr<MapOpenRequests> m_openRequests;
    QList<QUrl> m_openedMaps;
    QList<Input> m_inputs;
    RenderObserver m_renderObserver;
    bool m_holdPendingRevealForTest = false;
    std::function<void(bool, QPointF)> m_pendingRevealObserverForTest;
    QList<QList<QPointF>> m_measurementPaths;
    QList<QPointF> m_measurementPoints;
    int m_measurementSelection = -1;
    QString m_mapName;
    bool m_mapAvailable = false;
    std::unique_ptr<RasterSourceSelection> m_rasterSelection;
    RasterLayers m_rasterLayers;
    bool m_rasterLayersEnabled = true;
    QString m_error;
    QPointF m_center;
    float m_zoom = 0;
    FrameRateMonitor m_frameRateMonitor;
    bool m_measureCameraDistances = false;
    unsigned m_cameraDistanceRevision = 0;
    double m_cameraDistance = 0;
    double m_targetDistance = 0;
    double m_metersPerPixel = 0;
    std::unique_ptr<MapSearch> m_search;
    RoutePlanner m_routePlanner;
    std::unique_ptr<NavigationCamera> m_navigationCamera;
    quint64 m_routeRevision = 0;
    std::shared_ptr<const OsmAnd::IObfsCollection> m_collection;
    WikipediaLookup *m_wikipediaLookup = nullptr;
    TransitStopLookup *m_transitStopLookup = nullptr;
    std::optional<RouteProvider::TransitLeg> m_transitLine;
    bool m_transitLineIsLeg = false;
    QPointer<Favorites> m_favorites;
    bool m_showParking = true;
    bool m_showFavorites = true;
    std::shared_ptr<const OsmAnd::IFavoriteLocationsCollection> m_favoriteLocations;
    std::shared_ptr<const OsmAnd::IFavoriteLocationsCollection> m_choiceFavorites;
    QList<std::shared_ptr<OsmAnd::IFavoriteLocation>> m_favoriteChoices;
    QVariantList m_favoriteChoiceDetails;
    QList<std::function<void(MapView *)>> m_mapChoices;
    QPointer<Tracks> m_tracks;
    quint64 m_tracksRevision = 0;
    quint64 m_trackWaypointsRevision = 0;
    QPointer<MapLocation> m_location;
    quint64 m_locationRevision = 0;
    QPointer<WeatherForecast> m_weather;
    std::unique_ptr<LinkedRoadSpeed> m_linkedRoadSpeed;
    std::unique_ptr<LocationSimulation> m_locationSimulation;
    QPointer<MapMarkers> m_markers;
    QPointer<OsmNotes> m_osmNotes;
    quint64 m_notesRevision = 0;
    QPointer<MediaNotes> m_mediaNotes;
    QPointer<AisReceiver> m_aisReceiver;
    quint64 m_aisRevision = 0;
    quint64 m_mediaNotesRevision = 0;
    QPointer<MapDownloads> m_mapDownloads;
    bool m_showDownloadedRegions = true;
    int m_locationRadiusVisibility = 3;
    quint64 m_downloadedRegionsRevision = 0;
    void setImageryLayer(MapViewPrivate::ImageryInput &input, StreetImageryLayer *layer, void (MapView::*changed)());
    MapViewPrivate::ImageryInput m_panoramax;
    MapViewPrivate::ImageryInput m_mapillary;
    QPointer<TrackRecorder> m_recorder;
    bool m_gestureActive = false;
    TwoFingerGesturePolicy::Mode m_twoFingerMode = TwoFingerGesturePolicy::Mode::Pending;
    float m_gestureElevation = 90;
    float m_elevation = 90;
    float m_preferredTilt = 90;
    Orientation m_orientation = ManualRotation;
    quint64 m_orientationRevision = 0;
    float m_azimuth = 0;
    float m_manualAzimuth = 0;
    float m_requestedAzimuth = 0;
    QCompass m_compass;
    bool m_relativeBearingEnabled = false;
    double m_compassHeading = std::numeric_limits<double>::quiet_NaN();
    QElapsedTimer m_northReset;
};
