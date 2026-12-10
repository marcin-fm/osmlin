#pragma once

#include "places/Favorites.h"
#include "marine/AisReceiver.h"
#include "offline-maps/MapDownloads.h"
#include "MapLabelPreferences.h"
#include "routing/RouteLayers.h"
#include "location/MapLocation.h"
#include "places/MapMarkers.h"
#include "search/MapSearch.h"
#include "MapStyles.h"
#include "routing/MeasureRoute.h"
#include "editing/OsmNotes.h"
#include "media/MediaNotes.h"
#include "imagery/StreetImageryLayer.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteSimulation.h"
#include "tracks/TrackRecorder.h"
#include "tracks/Tracks.h"
#include "transport/TransportStops.h"
#include "weather/WeatherForecast.h"
#include "articles/WikiArticle.h"

#include <QQuickFramebufferObject>
#include <QCompass>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QLightSensor>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QtQmlIntegration>

#include <array>
#include <atomic>
#include <limits>

class LocalRasterSource;
class OnlineRasterSources;

namespace OsmAnd {
class IMapStyle;
class OnlineRasterMapLayerProvider;
class SimpleQueryController;
}

Q_MOC_INCLUDE("map/OnlineRasterSources.h")

class MapView : public QQuickFramebufferObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString mapName READ mapName NOTIFY mapNameChanged FINAL)
    Q_PROPERTY(bool mapAvailable READ mapAvailable NOTIFY mapAvailableChanged FINAL)
    Q_PROPERTY(bool mapsLoading READ mapsLoading NOTIFY mapsLoadingChanged FINAL)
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
    Q_PROPERTY(Palette palette READ palette WRITE setPalette NOTIFY paletteChanged FINAL)
    Q_PROPERTY(bool nightColors READ nightColors NOTIFY nightColorsChanged FINAL)
    Q_PROPERTY(bool lightSensorAvailable READ lightSensorAvailable NOTIFY lightSensorAvailabilityChanged FINAL)
    Q_PROPERTY(QVariantList mapStyles READ mapStyles NOTIFY mapStylesChanged FINAL)
    Q_PROPERTY(QString mapStyleError READ mapStyleError NOTIFY mapStyleErrorChanged FINAL)
    Q_PROPERTY(QString mapStyle READ mapStyle NOTIFY mapAppearanceChanged FINAL)
    Q_PROPERTY(int mapMagnifier READ mapMagnifier NOTIFY mapAppearanceChanged FINAL)
    Q_PROPERTY(int mapTextScale READ mapTextScale NOTIFY mapAppearanceChanged FINAL)
    Q_PROPERTY(QVariantList routeLayerChoices READ routeLayerChoices NOTIFY routeLayerChoicesChanged FINAL)
    Q_PROPERTY(QVariantList routeClassChoices READ routeClassChoices NOTIFY routeLayerChoicesChanged FINAL)
    Q_PROPERTY(QVariantMap routeLayerSettings READ routeLayerSettings NOTIFY routeLayerSettingsChanged FINAL)
    Q_PROPERTY(QVariantMap renderAttributeGroups READ renderAttributeGroups NOTIFY renderAttributeGroupsChanged FINAL)
    Q_PROPERTY(QVariantMap renderAttributes READ renderAttributes NOTIFY renderAttributesChanged FINAL)
    Q_PROPERTY(QString mapLabelLanguage READ mapLabelLanguage NOTIFY mapLabelPreferencesChanged FINAL)
    Q_PROPERTY(QString mapLabelLanguageName READ mapLabelLanguageName NOTIFY mapLabelPreferencesChanged FINAL)
    Q_PROPERTY(bool transliterateMapLabels READ transliterateMapLabels NOTIFY mapLabelPreferencesChanged FINAL)
    Q_PROPERTY(bool transliterationConfigured READ transliterationConfigured NOTIFY mapLabelPreferencesChanged FINAL)
    Q_PROPERTY(bool showLocalMapLabels READ showLocalMapLabels NOTIFY mapLabelPreferencesChanged FINAL)
    Q_PROPERTY(QVariantList mapLabelLanguages READ mapLabelLanguages CONSTANT FINAL)
    Q_PROPERTY(QVariantList coordinateGridFormats READ coordinateGridFormats NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(bool coordinateGridEnabled READ coordinateGridEnabled NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(QString coordinateGridFormat READ coordinateGridFormat NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(int coordinateGridMinimum READ coordinateGridMinimum NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(int coordinateGridMaximum READ coordinateGridMaximum NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(bool coordinateGridCentered READ coordinateGridCentered NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(QColor coordinateGridDayColor READ coordinateGridDayColor NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(QColor coordinateGridNightColor READ coordinateGridNightColor NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(bool distanceByTap READ distanceByTap WRITE setDistanceByTap NOTIFY distanceByTapSettingsChanged FINAL)
    Q_PROPERTY(bool distanceByTapLarge READ distanceByTapLarge WRITE setDistanceByTapLarge NOTIFY distanceByTapSettingsChanged FINAL)
    Q_PROPERTY(QPointF rulerStart READ rulerStart NOTIFY rulerChanged FINAL)
    Q_PROPERTY(QPointF rulerEnd READ rulerEnd NOTIFY rulerChanged FINAL)
    Q_PROPERTY(double rulerDistance READ rulerDistance NOTIFY rulerChanged FINAL)
    Q_PROPERTY(bool rulerNight READ rulerNight NOTIFY rulerChanged FINAL)
    Q_PROPERTY(QStringList renderOptions READ renderOptions WRITE setRenderOptions NOTIFY renderOptionsChanged FINAL)
    Q_PROPERTY(int contourZoom READ contourZoom WRITE setContourZoom NOTIFY contourZoomChanged FINAL)
    Q_PROPERTY(TerrainMode terrainMode READ terrainMode WRITE setTerrainMode NOTIFY terrainChanged FINAL)
    Q_PROPERTY(QVariantList terrainPalettes READ terrainPalettes NOTIFY terrainPalettesChanged FINAL)
    Q_PROPERTY(QString terrainPalette READ terrainPalette WRITE setTerrainPalette NOTIFY terrainPaletteChanged FINAL)
    Q_PROPERTY(QString requestedTerrainPalette READ requestedTerrainPalette NOTIFY terrainPaletteChanged FINAL)
    Q_PROPERTY(QList<QUrl> terrainFiles READ terrainFiles NOTIFY terrainChanged FINAL)
    Q_PROPERTY(int terrainOpacity READ terrainOpacity WRITE setTerrainOpacity NOTIFY terrainChanged FINAL)
    Q_PROPERTY(int terrainMinimumZoom READ terrainMinimumZoom WRITE setTerrainMinimumZoom NOTIFY terrainZoomRangeChanged FINAL)
    Q_PROPERTY(int terrainMaximumZoom READ terrainMaximumZoom WRITE setTerrainMaximumZoom NOTIFY terrainZoomRangeChanged FINAL)
    Q_PROPERTY(bool topographyEnabled READ topographyEnabled WRITE setTopographyEnabled NOTIFY topographyEnabledChanged FINAL)
    Q_PROPERTY(bool hasDepthMaps READ hasDepthMaps NOTIFY openedMapsChanged FINAL)
    Q_PROPERTY(QStringList poiCategories READ poiCategories WRITE setPoiCategories NOTIFY poiCategoriesChanged FINAL)
    Q_PROPERTY(QStringList poiFilters READ poiFilters WRITE setPoiFilters NOTIFY poiFiltersChanged FINAL)
    Q_PROPERTY(bool showPoiLabels READ showPoiLabels WRITE setShowPoiLabels NOTIFY showPoiLabelsChanged FINAL)
    Q_PROPERTY(bool showTransport READ showTransport WRITE setShowTransport NOTIFY showTransportChanged FINAL)
    Q_PROPERTY(bool showWikipedia READ showWikipedia WRITE setShowWikipedia NOTIFY showWikipediaChanged FINAL)
    Q_PROPERTY(QStringList wikipediaLanguages READ wikipediaLanguages WRITE setWikipediaLanguages NOTIFY wikipediaLanguagesChanged FINAL)
    Q_PROPERTY(bool wikipediaEnabled READ wikipediaEnabled WRITE setWikipediaEnabled NOTIFY wikipediaEnabledChanged FINAL)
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
    enum Palette { Day, Night, AppTheme, Automatic, LightSensor };
    Q_ENUM(Palette)
    enum TerrainMode { NoTerrain, Hillshade, Slope, Altitude };
    Q_ENUM(TerrainMode)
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
    bool mapsLoading() const { return m_generation != m_reportedGeneration; }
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
    bool measureFrameRate() const { return m_frameRateTimer.isActive(); }
    void setMeasureFrameRate(bool enabled);
    double framesPerSecond() const { return m_framesPerSecond; }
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
    WeatherForecast *weather() const { return m_weather; }
    void setWeather(WeatherForecast *weather);
    bool simulateNavigation() const;
    void setSimulateNavigation(bool enabled);
    SimulationMode simulationMode() const;
    void setSimulationMode(SimulationMode mode);
    int simulationSpeed() const;
    int minimumSimulationSpeed() const { return RouteSimulation::minimumSpeedKmh; }
    int maximumSimulationSpeed() const { return RouteSimulation::maximumSpeedKmh; }
    void setSimulationSpeed(int speedKmh);
    bool gpxSimulationActive() const { return m_gpxSimulationActive; }
    Q_INVOKABLE bool startGpxSimulation(const QUrl &file, double speedup, int cutoffMeters, bool currentRecording = false);
    Q_INVOKABLE void stopGpxSimulation();
    MapMarkers *markers() const;
    void setMarkers(MapMarkers *markers);
    OsmNotes *osmNotes() const { return m_osmNotes; }
    void setOsmNotes(OsmNotes *notes);
    MediaNotes *mediaNotes() const { return m_mediaNotes; }
    AisReceiver *aisReceiver() const { return m_aisReceiver; }
    void setAisReceiver(AisReceiver *receiver);
    void setMediaNotes(MediaNotes *notes);
    void setMapDownloads(MapDownloads *downloads);
    bool showDownloadedRegions() const { return m_showDownloadedRegions; }
    void setShowDownloadedRegions(bool show);
    int locationRadiusVisibility() const { return m_locationRadiusVisibility; }
    void setLocationRadiusVisibility(int option);
    bool downloadedRegionsAvailable() const;
    StreetImageryLayer *panoramax() const { return m_panoramax.layer; }
    void setPanoramax(StreetImageryLayer *layer);
    StreetImageryLayer *mapillary() const { return m_mapillary.layer; }
    void setMapillary(StreetImageryLayer *layer);
    TrackRecorder *recorder() const;
    void setRecorder(TrackRecorder *recorder);
    Palette palette() const;
    void setPalette(Palette palette);
    Q_INVOKABLE void toggleDayNight();
    Q_INVOKABLE void previewMapMode(int mode);
    Q_INVOKABLE void endMapModePreview();
    bool nightColors() const { return m_night; }
    bool lightSensorAvailable() const { return !QLightSensor::defaultSensorForType(QLightSensor::sensorType).isEmpty(); }
    QVariantList mapStyles() const { return m_styles.choices(); }
    QString mapStyleError() const { return m_mapStyleError; }
    void setMapStyleDirectory(const QString &directory);
    bool setPluginMapStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error);
    bool validatePluginMapStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error) const;
    Q_INVOKABLE QString importMapStyle(const QUrl &file);
    Q_INVOKABLE bool isExternalMapStyle(const QString &id) const;
    Q_INVOKABLE bool removeMapStyle(const QString &id);
    QString mapStyle() const { return m_appearance.style; }
    int mapMagnifier() const { return m_appearance.magnifier; }
    int mapTextScale() const { return m_appearance.textScale; }
    Q_INVOKABLE bool setMapAppearance(const QString &style, int magnifier, int textScale);
    Q_INVOKABLE bool previewMapAppearance(const QString &style, int magnifier, int textScale);
    Q_INVOKABLE void endMapAppearancePreview();
    QString mapLabelLanguage() const { return m_labels.language; }
    QString mapLabelLanguageName() const { return MapLabelPreferences::languageName(m_labels.language); }
    bool transliterateMapLabels() const { return m_labels.transliterate; }
    bool transliterationConfigured() const { return m_transliterationConfigured; }
    bool showLocalMapLabels() const { return m_labels.showLocal; }
    QVariantList mapLabelLanguages() const { return MapLabelPreferences::languages(); }
    Q_INVOKABLE bool setMapLabelPreferences(const QString &language, bool transliterate, bool showLocal);
    void restoreMapLabelPreferences(const MapLabelPreferences &labels, bool transliterationConfigured);
    QVariantList routeLayerChoices() const;
    QVariantList routeClassChoices() const;
    QVariantMap routeLayerSettings() const { return m_routeLayers.settings(); }
    void restoreRouteLayers(const QVariantMap &settings);
    Q_INVOKABLE bool setRouteLayerEnabled(const QString &id, bool enabled);
    Q_INVOKABLE bool setRouteLayerOption(const QString &id, const QString &value);
    Q_INVOKABLE bool setRouteClassEnabled(const QString &id, bool enabled);
    QVariantList coordinateGridFormats() const;
    Q_INVOKABLE QVariantList searchProjectedGridFormats(const QString &query) const;
    bool coordinateGridEnabled() const { return m_grid.enabled; }
    QString coordinateGridFormat() const { return m_grid.format; }
    int coordinateGridMinimum() const { return m_grid.minZoom; }
    int coordinateGridMaximum() const { return m_grid.maxZoom; }
    bool coordinateGridCentered() const { return m_grid.centered; }
    QColor coordinateGridDayColor() const { return m_grid.dayColor; }
    QColor coordinateGridNightColor() const { return m_grid.nightColor; }
    Q_INVOKABLE bool setCoordinateGrid(bool enabled, const QString &format, int minZoom, int maxZoom,
                                       bool centered, const QColor &dayColor, const QColor &nightColor);
    bool distanceByTap() const { return m_distanceByTap; }
    bool distanceByTapLarge() const { return m_distanceByTapLarge; }
    void setDistanceByTap(bool enabled);
    void setDistanceByTapLarge(bool large);
    QPointF rulerStart() const { return m_rulerDisplay.start; }
    QPointF rulerEnd() const { return m_rulerDisplay.end; }
    double rulerDistance() const { return m_rulerDisplay.meters; }
    bool rulerNight() const { return m_rulerDisplay.night; }
    Q_INVOKABLE void measureTap(const QPointF &position);
    Q_INVOKABLE void measureTwoFingerTap(const QPointF &first, const QPointF &second);
    Q_INVOKABLE void clearRuler();
    QStringList renderOptions() const;
    void setRenderOptions(const QStringList &options);
    Q_INVOKABLE void setRenderOption(const QString &attribute, bool enabled);
    QVariantMap renderAttributeGroups() const;
    QVariantMap renderAttributes() const;
    QVariantMap renderAttributeOverrides() const { return m_renderAttributes; }
    void restoreRenderAttributes(const QVariantMap &attributes);
    Q_INVOKABLE bool setRenderAttribute(const QString &id, const QString &value);
    int contourZoom() const { return m_contourZoom; }
    void setContourZoom(int zoom);
    TerrainMode terrainMode() const { return m_terrainMode; }
    void setTerrainMode(TerrainMode mode);
    QVariantList terrainPalettes() const;
    Q_INVOKABLE void refreshTerrainPalettes();
    Q_INVOKABLE QString terrainPaletteText(bool secondary = false) const;
    Q_INVOKABLE bool saveTerrainPaletteText(const QString &text, bool secondary = false);
    QString terrainPalette() const { return m_terrainPalette; }
    QString requestedTerrainPalette() const { return m_requestedTerrainPalette; }
    void setTerrainPalette(const QString &key);
    QList<QUrl> terrainFiles() const { return m_terrainFiles; }
    int terrainOpacity() const { return m_terrainOpacity; }
    int terrainMinimumZoom() const { return m_terrainMinimumZoom; }
    int terrainMaximumZoom() const { return m_terrainMaximumZoom; }
    static constexpr int TerrainMinimumZoom = 4;
    static constexpr int TerrainMaximumZoom = 19;
    static constexpr int TerrainDefaultMaximumZoom = 17;
    bool topographyEnabled() const { return m_topographyEnabled; }
    void setTopographyEnabled(bool enabled);
    void setTerrainOpacity(int opacity);
    void setTerrainMinimumZoom(int zoom);
    void setTerrainMaximumZoom(int zoom);
    Q_INVOKABLE void setTerrainZoomRange(int minimum, int maximum);
    static void configureTerrainProjections();
    static void configureGraphics();
    Q_INVOKABLE bool setTerrainFiles(const QList<QUrl> &files);
    QStringList poiCategories() const;
    void setPoiCategories(const QStringList &categories);
    Q_INVOKABLE void setPoiCategory(const QString &category, bool enabled);
    QStringList poiFilters() const { return m_poiFilters; }
    void setPoiFilters(const QStringList &filters);
    Q_INVOKABLE void setPoiFilter(const QString &filter, bool enabled);
    bool showPoiLabels() const { return m_showPoiLabels; }
    void setShowPoiLabels(bool show);
    bool showTransport() const { return m_showTransport; }
    void setShowTransport(bool show);
    bool showWikipedia() const;
    void setShowWikipedia(bool show);
    QStringList wikipediaLanguages() const;
    void setWikipediaLanguages(QStringList languages);
    Q_INVOKABLE QVariantList wikipediaLanguageOptions() const;
    bool wikipediaEnabled() const;
    void setWikipediaEnabled(bool enabled);
    Q_INVOKABLE void selectPoi(const QPointF &pixel);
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
    Q_INVOKABLE void beginGesture(const QPointF &position, bool dragging = true);
    Q_INVOKABLE void moveGesture(const QPointF &position, qreal zoomDelta = 0, qreal rotation = 0);
    Q_INVOKABLE void moveTwoFingerGesture(const QPointF &firstStart, const QPointF &secondStart,
                                          const QPointF &first, const QPointF &second,
                                          qreal scale, qreal rotation);
    Q_INVOKABLE void endGesture();
    Q_INVOKABLE void zoomAt(const QPointF &position, qreal delta);
    Q_INVOKABLE void showPlace(const QPointF &location);
    Q_INVOKABLE void showLinkedPlace(const QPointF &location, int zoom);
    Q_INVOKABLE void showRouteManeuver(const QPointF &location, const QString &caption);
    Q_INVOKABLE QPointF markerSortReference() const;
    Q_INVOKABLE void showTrack(int row);
    Q_INVOKABLE void showTransitRoute();
    Q_INVOKABLE void showTransitLeg(int index);
    Q_INVOKABLE void lookupTransitStop(const QPointF &location, const QString &id);
    Q_INVOKABLE void lookupWikipedia(const QPointF &location, const QString &title,
                                     const QString &reference = {});
    Q_INVOKABLE void cancelWikipediaLookup();
    bool transitLineVisible() const;
    QString linkedSpeedLimit() const;
    bool maximumSpeedWidgetEnabled() const { return m_maximumSpeedWidgetEnabled; }
    void setMaximumSpeedWidgetEnabled(bool enabled);
    QString maximumSpeedWidget() const { return m_maximumSpeedWidget; }
    Q_INVOKABLE void showTransitLine(int index);
    Q_INVOKABLE void clearTransitLine();
    Q_INVOKABLE bool followTrack(int row, int segment, int route);
    Q_INVOKABLE void clearSelectedPlace();
    Q_INVOKABLE void copyCoordinates(const QPointF &location, const QString &formatted = {});
    Q_INVOKABLE void routeToPlace(const QPointF &location, const QString &name = {}, bool address = false);
    Q_INVOKABLE bool openNavigationLink(const QUrl &url);
    Q_INVOKABLE void sortRouteStopsByDistance();
    Q_INVOKABLE QString routeThroughMarkers(const QList<int> &rows, bool fromLocation, bool roundTrip);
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
    void poiSelected(const QPointF &location, const QString &name, const QString &category, bool wikipedia,
                     const QVariantMap &osmPoi);
    void wikipediaLoaded(const QString &language, const QVariantMap &translations);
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
    void paletteChanged();
    void nightColorsChanged();
    void lightSensorAvailabilityChanged();
    void mapAppearanceChanged();
    void routeLayerChoicesChanged();
    void routeLayerSettingsChanged();
    void routeLayerSettingsApplied();
    void mapLabelPreferencesChanged();
    void mapLabelPreferencesApplied();
    void coordinateGridChanged();
    void distanceByTapSettingsChanged();
    void rulerChanged();
    void mapStylesChanged();
    void mapStyleErrorChanged();
    void renderOptionsChanged();
    void renderAttributeGroupsChanged();
    void renderAttributesChanged();
    void renderAttributesApplied();
    void contourZoomChanged();
    void terrainChanged();
    void terrainModeChanged();
    void terrainPaletteChanged();
    void terrainPalettesChanged();
    void terrainZoomRangeChanged();
    void topographyEnabledChanged();
    void poiCategoriesChanged();
    void poiFiltersChanged();
    void showPoiLabelsChanged();
    void showTransportChanged();
    void showWikipediaChanged();
    void wikipediaLanguagesChanged();
    void wikipediaEnabledChanged();
    void orientationChanged();
    void relativeBearingEnabledChanged();
    void compassHeadingChanged();
    void elevationChanged();
    void tiltPreferenceChanged();

private slots:
    void advanceSimulation();
    void advanceTunnelEstimate();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void updateCompassHeading(double heading);
    friend class MapViewRenderer;
    void startTunnelEstimate();
    void stopTunnelEstimate();
    void setMapStyleError(QString error);
    struct Appearance {
        QString style = QStringLiteral("default");
        int magnifier = 100;
        int textScale = 100;
        bool operator==(const Appearance &other) const
        {
            return style == other.style && magnifier == other.magnifier && textScale == other.textScale;
        }
    };
    Appearance m_appearance;
    Appearance m_previewAppearance;
    bool m_appearancePreview = false;
    MapLabelPreferences m_labels;
    void setRouteLayers(const RouteLayers &layers);
    RouteLayers m_routeLayers;
    bool m_transliterationConfigured = false;
    struct CoordinateGrid {
        bool enabled = false;
        QString format = QStringLiteral("builtin:ddd");
        int minZoom = 0;
        int maxZoom = 22;
        bool centered = false;
        QColor dayColor{26, 0, 204};
        QColor nightColor{26, 0, 204};

        bool operator==(const CoordinateGrid &other) const
        {
            return enabled == other.enabled && format == other.format && minZoom == other.minZoom
                && maxZoom == other.maxZoom && centered == other.centered
                && dayColor == other.dayColor && nightColor == other.nightColor;
        }
    };
    CoordinateGrid m_grid;
    struct RulerDisplay {
        QPointF start;
        QPointF end;
        double meters = 0;
        bool night = false;
        bool operator==(const RulerDisplay &other) const
        {
            return start == other.start && end == other.end && meters == other.meters && night == other.night;
        }
    };
    RulerDisplay m_rulerDisplay;
    bool m_distanceByTap = false;
    bool m_distanceByTapLarge = false;
    bool m_rulerRequested = false;
    uint m_rulerRevision = 0;
    QTimer m_rulerTimer;
    QTimer m_autoFollowTimer;
    QTimer m_radiusFreshnessTimer;
    MapStyles m_styles;
    std::shared_ptr<const OsmAnd::IMapStyle> resolvedStyle() const;
    mutable QString m_attributeGroupsStyle;
    mutable QVariantMap m_attributeGroups;
    QString m_mapStyleError;
    struct RasterLayers {
        bool overlay = false;
        bool underlay = false;
        bool showPolygons = false;
        int overlayOpacity = 100;
        int vectorOpacity = 255;

        bool operator==(const RasterLayers &other) const
        {
            return overlay == other.overlay && underlay == other.underlay
                && showPolygons == other.showPolygons && overlayOpacity == other.overlayOpacity
                && vectorOpacity == other.vectorOpacity;
        }
    };

    void setRasterLayers(const RasterLayers &layers);

    struct Input {
        enum Type { Begin, Move, End, Zoom, ShowPlace, HidePlace, CenterOnLocation, PickRoutePoint, PickMapPoint,
                    PickPoi, Rotate, FitBounds, PickMeasurementPoint, Elevate, Tilt, AutoZoom, CancelAutoZoom,
                    MeasureTap, MeasureTwoFingerTap, ShowManeuver };
        Type type;
        QPointF position;
        qreal zoomDelta = 0;
        qreal rotation = 0;
        QGeoRectangle bounds = {};
        float elevation = 90;
        QPointF secondPosition = {};
        QString caption = {};
    };

    void requestMaps(const QList<QUrl> &urls, float restoredZoom, bool discardPrevious = false);
    QList<QUrl> requestedMaps() const;
    void reportMap(const QString &name, const QString &error, const QList<QUrl> &openedMaps,
                   const std::shared_ptr<const OsmAnd::IObfsCollection> &collection);
    void reportViewport(const QPointF &center, float zoom, float azimuth, const QGeoRectangle &bounds,
                        double metersPerPixel);
    void reportCameraDistances(double cameraDistance, double targetDistance);
    void reportMapAvailability(bool available);
    void reportRuler(const RulerDisplay &display);
    void applyOrientation(Orientation orientation, std::optional<float> restoredAzimuth);
    void rotateTo(float azimuth);
    void elevateTo(float elevation, const std::optional<QPointF> &anchor = {});
    bool automaticRotationAllowed() const;
    void followBearing();
    void followSpeed();
    void pauseAutoZoom();
    void resetAutoZoom();
    void refreshLinkedSpeedLimit();
    void resetLinkedRoad();
    void stopSimulation();
    void refreshFavoriteLocations();
    void refreshTracks();
    void refreshTrackWaypoints();
    void refreshPalette();
    void updatePaletteMode();
    Palette effectivePalette() const { return m_previewPalette < 0 ? m_palette : Palette(m_previewPalette); }
    void readAmbientLight();
    void fitTransitLegs(const QList<RouteProvider::TransitLeg> &legs);

    QStringList m_files;
    QList<QUrl> m_openedMaps;
    QList<Input> m_inputs;
    QList<QList<QPointF>> m_measurementPaths;
    QList<QPointF> m_measurementPoints;
    int m_measurementSelection = -1;
    uint m_generation = 0;
    uint m_reportedGeneration = 0;
    bool m_discardPrevious = false;
    QString m_mapName;
    bool m_mapAvailable = false;
    MapSource m_mapSource = OfflineVector;
    std::array<std::shared_ptr<LocalRasterSource>, UnderlayRaster + 1> m_localRasterSources;
    std::array<QUrl, UnderlayRaster + 1> m_localRasterIdentities;
    std::array<QUrl, UnderlayRaster + 1> m_suspendedPluginRasterIdentities;
    bool m_suspendedPluginBaseActive = false;
    QMap<QString, QVariantList> m_pluginRasterSources;
    std::array<std::shared_ptr<OsmAnd::OnlineRasterMapLayerProvider>, UnderlayRaster + 1> m_onlineRasterSources;
    std::array<QString, UnderlayRaster + 1> m_onlineRasterNames;
    RasterLayers m_rasterLayers;
    bool m_rasterLayersEnabled = true;
    QString m_error;
    QPointF m_center;
    float m_zoom = 0;
    QTimer m_frameRateTimer;
    QElapsedTimer m_frameRateSample;
    std::shared_ptr<std::atomic_uint> m_renderedFrames;
    double m_framesPerSecond = 0;
    bool m_measureCameraDistances = false;
    unsigned m_cameraDistanceRevision = 0;
    double m_cameraDistance = 0;
    double m_targetDistance = 0;
    double m_metersPerPixel = 0;
    QPointF m_restoreCenter;
    float m_restoreZoom = 0;
    MapSearch m_search;
    RoutePlanner m_routePlanner;
    NavigationZoom m_navigationZoom;
    QElapsedTimer m_manualZoom;
    quint64 m_routeRevision = 0;
    std::shared_ptr<const OsmAnd::IObfsCollection> m_collection;
    quint64 m_wikipediaRequest = 0;
    std::shared_ptr<OsmAnd::SimpleQueryController> m_wikipediaController;
    QList<QFutureWatcher<WikiArticle::Article> *> m_wikipediaWorkers;
    quint64 m_stopRequest = 0;
    TransportStops::Stop m_stop;
    QList<QFutureWatcher<TransportStops::Stop> *> m_stopWorkers;
    std::optional<RouteProvider::TransitLeg> m_transitLine;
    bool m_transitLineIsLeg = false;
    QPointer<Favorites> m_favorites;
    bool m_showParking = true;
    bool m_showFavorites = true;
    std::shared_ptr<const OsmAnd::IFavoriteLocationsCollection> m_favoriteLocations;
    QPointer<Tracks> m_tracks;
    quint64 m_tracksRevision = 0;
    quint64 m_trackWaypointsRevision = 0;
    QPointer<MapLocation> m_location;
    QPointer<WeatherForecast> m_weather;
    QFutureWatcher<RouteProvider::RoadSpeed> m_linkedRoadWorker;
    RouteProvider::RoadSpeed m_linkedRoad;
    QGeoCoordinate m_linkedRoadQuery;
    QString m_linkedSpeedLimit;
    QString m_maximumSpeedWidget;
    bool m_maximumSpeedWidgetEnabled = false;
    bool m_discardLinkedRoad = false;
    RouteSimulation m_simulation;
    QTimer m_simulationTimer;
    bool m_simulationPaused = false;
    bool m_gpxSimulationActive = false;
    QList<QGeoPositionInfo> m_gpxSimulationPoints;
    qsizetype m_gpxSimulationIndex = 0;
    double m_gpxSimulationSpeedup = 1;
    bool m_gpxSimulationRecordedTime = false;
    QTimer m_tunnelTimer;
    QElapsedTimer m_tunnelFixAge;
    bool m_simulateNavigation = false;
    SimulationMode m_simulationMode = FastPreview;
    int m_simulationSpeed = RouteSimulation::minimumSpeedKmh;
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
    struct ImageryInput
    {
        QPointer<StreetImageryLayer> layer;
        quint64 revision = 0;
    };
    void setImageryLayer(ImageryInput &input, StreetImageryLayer *layer, void (MapView::*changed)());
    ImageryInput m_panoramax;
    ImageryInput m_mapillary;
    QPointer<TrackRecorder> m_recorder;
    Palette m_palette = Day;
    int m_previewPalette = -1;
    QTimer m_paletteTimer;
    QLightSensor m_lightSensor;
    QElapsedTimer m_ambientPaletteChanged;
    bool m_ambientNight = false;
    QStringList m_renderOptions;
    QVariantMap m_renderAttributes;
    int m_contourZoom = 0;
    TerrainMode m_terrainMode = NoTerrain;
    QString m_terrainPalette;
    QStringList m_terrainPaletteFiles;
    quint64 m_terrainPaletteRevision = 0;
    QString m_requestedTerrainPalette;
    QList<QUrl> m_terrainFiles;
    int m_terrainOpacity = 100;
    int m_terrainMinimumZoom = TerrainMinimumZoom;
    int m_terrainMaximumZoom = TerrainDefaultMaximumZoom;
    bool m_topographyEnabled = true;
    QStringList m_poiCategories;
    QStringList m_poiFilters;
    quint64 m_poiFilterRevision = 0;
    bool m_showPoiLabels = false;
    bool m_showTransport = true;
    bool m_showWikipedia = false;
    QStringList m_wikipediaLanguages;
    bool m_wikipediaEnabled = true;
    bool m_night = false;
    bool m_gestureActive = false;
    enum class TwoFingerMode { Pending, Transform, Tilt };
    TwoFingerMode m_twoFingerMode = TwoFingerMode::Pending;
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
