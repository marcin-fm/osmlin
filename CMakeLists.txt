cmake_minimum_required(VERSION 3.24)
project(osmlin VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Bluetooth Concurrent Core5Compat DBus LinguistTools Multimedia Network Quick QuickControls2 OpenGL Positioning Sensors Sql TextToSpeech)
find_package(Qt6NetworkAuth 6.9 QUIET)
find_package(KF6ColorScheme REQUIRED)
find_package(LibArchive REQUIRED)
find_package(ZLIB REQUIRED)
qt_standard_project_setup(REQUIRES 6.5)

option(OSMLIN_USE_GLES "Use the OsmAnd OpenGL ES 3 renderer" OFF)
if(OSMLIN_USE_GLES)
    message(FATAL_ERROR "OpenGL ES builds are not supported; configure with -DOSMLIN_USE_GLES=OFF")
endif()
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(OSMLIN_ANT_USB QUIET IMPORTED_TARGET libusb-1.0)
endif()
if(OSMLIN_USE_GLES)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(OSMLIN_GLES REQUIRED IMPORTED_TARGET egl glesv2)
endif()

include(cmake/OsmAnd.cmake)
include(cmake/ProjData.cmake)

# Keep the build runnable when the build directory is mounted at another path.
set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)

add_library(osmlin-astronomy-engine STATIC third_party/astronomy-engine/astronomy.c)
target_include_directories(osmlin-astronomy-engine PUBLIC third_party/astronomy-engine)

include(cmake/HelpSources.cmake)

set(osmlin_shared_sources
    ${help_sources}
    src/storage/StorageLocation.cpp src/storage/StorageLocation.h
    src/storage/StorageCopy.cpp src/storage/StorageCopy.h
    src/astronomy/Astronomy.cpp src/astronomy/Astronomy.h
    src/settings/ApplicationProfiles.cpp
    src/settings/quick-actions/ApplicationProfileQuickActions.cpp
    src/settings/ProfileWidgets.cpp
    src/settings/ProfileQuickActions.cpp
    src/settings/MapQuickActionSettings.cpp
    src/settings/ProfileInputBindings.cpp
    src/settings/ProfileUnits.cpp
    src/settings/AndroidProfilePreferences.cpp
    src/settings/ApplicationProfiles.h
    src/desktop/ScreenWake.cpp src/desktop/ScreenWake.h
    src/desktop/TouchpadScroll.h
    src/map/gestures/PopupTouchGuard.h
    src/widgets/AverageSpeed.cpp
    src/widgets/AverageSpeed.h
    src/backup/ProfileArchive.cpp
    src/backup/ProfileArchive.h
    src/settings/UnitFormatter.cpp
    src/settings/UnitFormatter.h
    src/desktop/GeoLink.cpp
    src/desktop/GeoLink.h
    src/map/MapView.cpp src/map/routing/MapViewPlaceActions.cpp src/map/render-support/MapViewRenderer.cpp src/map/camera/AutoZoom.cpp
    src/map/render-support/FrameRateMonitor.cpp src/map/render-support/FrameRateMonitor.h
    src/map/viewport/MapViewportTelemetry.cpp src/map/viewport/MapViewportTelemetry.h
src/map/poi/MapSelectionSignals.h
    src/map/render-support/MapViewRendererFactory.h
src/map/render-support/RevealPlace.cpp src/map/render-support/RevealPlace.h
    src/map/render-support/PinLayerOwner.cpp src/map/render-support/PinLayerOwner.h
    src/map/render-support/SelectedPlacePin.cpp src/map/render-support/SelectedPlacePin.h
    src/map/render-support/MapPickController.cpp src/map/render-support/MapPickController.h
    src/map/navigation/NavigationCamera.cpp src/map/location/LocationRenderer.cpp src/map/gestures/MapViewGestures.cpp
    src/map/ruler/MapViewRuler.cpp
    src/map/ruler/MapTapRuler.cpp src/map/ruler/MapTapRuler.h
    src/map/ruler/RulerRenderer.cpp
    src/map/ruler/RulerRenderer.h
    src/map/routing/MapViewLinkedSpeed.cpp src/map/routing/LinkedRoadSpeed.cpp src/map/routing/LinkedRoadSpeed.h
    src/map/routing/MapViewRouteLayers.cpp
    src/map/routing/MapViewMeasurement.cpp
    src/map/routing/MapViewSimulation.cpp src/map/routing/LocationSimulation.cpp src/map/routing/LocationSimulation.h
    src/map/transit/MapViewTransit.cpp
    src/map/transit/TransitStopLookup.cpp src/map/transit/TransitStopLookup.h
    src/map/wikipedia/MapViewWikipedia.cpp
    src/map/elevation/MapViewTerrain.cpp src/map/elevation/MapTerrainView.h src/map/elevation/TerrainConfiguration.h
    src/map/orientation/MapViewOrientation.cpp
    src/map/orientation/AutomaticBearingPolicy.cpp src/map/orientation/AutomaticBearingPolicy.h
    src/map/render-support/MapRenderPrimitives.cpp
    src/map/photo-layers/MapPhotoLayers.cpp src/map/photo-layers/MapPhotoLayers.h
    src/map/coordinate-grid/CoordinateGrid.cpp src/map/coordinate-grid/CoordinateGrid.h
    src/map/elevation/TerrainRenderer.cpp src/map/elevation/TerrainRenderer.h
    src/map/weather/MapViewWeather.cpp
    src/map/weather/WeatherRenderer.cpp src/map/weather/WeatherRenderer.h
    src/map/open/MapOpenScan.cpp src/map/open/MapOpenScan.h src/map/open/MapViewOpening.cpp src/map/Track3DPolicy.h
    src/map/overlay-icons/OverlayIconProviders.cpp src/map/overlay-icons/OverlayIconProviders.h
    src/map/poi/NativeSymbolMatcher.cpp src/map/poi/NativeSymbolMatcher.h
    src/map/poi/MapPoiOverlayRenderer.cpp src/map/poi/MapPoiOverlayRenderer.h
    src/map/poi/PoiOverlayFilter.cpp src/map/poi/PoiOverlayFilter.h
    src/map/poi/PoiOverlayConfiguration.cpp src/map/poi/PoiOverlayConfiguration.h
    src/map/ruler/RulerDisplay.h
    src/map/marker-artwork/MarkerArtwork.cpp src/map/marker-artwork/MarkerArtwork.h
    src/map/TerrainPaletteFiles.cpp src/map/TerrainPaletteFiles.h
    src/map/AndroidGeomagneticField.cpp
    src/map/MapView.h
    src/map/navigation/NavigationCamera.h
    src/map/viewport/ViewportBounds.h
    src/map/gestures/TwoFingerGesturePolicy.h
    src/map/MapLabelPreferences.cpp
    src/map/MapLabelPreferences.h
    src/map/appearance/MapAppearance.cpp
    src/map/appearance/MapAppearanceView.h
    src/map/orientation/MapOrientationState.h
    src/map/appearance/MapViewAppearance.cpp
    src/map/appearance/MapAppearance.h
    src/routing/rendering/RouteLayers.cpp
    src/routing/rendering/RouteLayers.h
    src/routing/announcements/RecordedVoice.cpp src/routing/announcements/RecordedVoice.h src/routing/announcements/NavigationSpeech.cpp
    src/routing/announcements/NavigationSpeech.h src/routing/announcements/PointCuePlayer.h
    src/map/MapRenderAttributes.cpp
    src/map/MapRenderAttributes.h
    src/map/MapStyles.cpp
    src/map/MapStyles.h
    src/map/raster/MapViewRaster.cpp
    src/map/raster/RasterSourceSelection.cpp
    src/map/raster/RasterSourceSelection.h
    src/map/raster/RasterLayerRenderer.cpp
    src/map/raster/RasterLayerRenderer.h
    src/map/downloaded-regions/DownloadedRegionRenderer.cpp
    src/map/downloaded-regions/DownloadedRegionRenderer.h
    src/map/raster/RasterLayers.h
    src/map/LocalRasterSource.cpp
    src/map/LocalRasterSource.h
    src/map/OnlineRasterSources.cpp
    src/map/OnlineRasterSources.h
    src/editing/OsmAccount.cpp
    src/editing/OsmAccount.h
    src/editing/OsmBulkUpload.cpp
    src/editing/OsmBulkUpload.h
    src/editing/OsmGpxUpload.cpp
    src/editing/OsmGpxUpload.h
    src/editing/OsmNotes.cpp
    src/editing/OsmNotes.h
    src/editing/OsmPoiEdits.cpp
    src/editing/OsmPoiEdits.h
    src/backup/cloud/CloudInventory.cpp
    src/backup/cloud/CloudInventory.h
    src/backup/cloud/CloudRemoteFiles.cpp
    src/backup/cloud/CloudRemoteFiles.h
    src/backup/cloud/CloudHttpRequest.cpp
    src/backup/cloud/CloudHttpRequest.h
    src/backup/cloud/CloudRestore.cpp
    src/backup/cloud/CloudRestore.h
    src/backup/CloudBackup.cpp
    src/backup/cloud/CloudBackupSynchronization.cpp
    src/backup/CloudBackup.h
    src/backup/CloudSyncBaseline.cpp
    src/backup/CloudSyncBaseline.h
    src/backup/cloud/CloudSyncSchedule.cpp
    src/backup/cloud/CloudSyncSchedule.h
    src/backup/cloud/CloudSyncPreferences.cpp
    src/backup/cloud/CloudSyncPreferences.h
    src/backup/CloudGpx.cpp
    src/backup/CloudGpx.h
    src/backup/cloud/CloudGpxImport.cpp
    src/backup/cloud/CloudGpxImport.h
    src/routing/measurement/MeasurementApproximation.cpp
    src/routing/measurement/MeasurementApproximation.h
    src/routing/measurement/MeasurementEditState.cpp
    src/routing/measurement/MeasurementEditState.h
    src/routing/measurement/MeasurementGpx.cpp
    src/routing/measurement/MeasurementGpx.h
    src/routing/measurement/MeasureRoute.cpp
    src/routing/measurement/MeasureRoute.h
    src/map/MapSession.cpp
    src/map/MapSession.h
    src/desktop/MapCoreSession.cpp
    src/desktop/MapCoreSession.h
    src/plugins/BundledPlugins.cpp
    src/plugins/BundledPlugins.h
    src/backup/OsfArchive.cpp
    src/backup/OsfArchive.h
    src/backup/BackupMetadata.h
    src/plugins/PluginPackageDecoder.cpp
    src/plugins/PluginPackageInternal.h
    src/plugins/PluginPackages.cpp
    src/plugins/PluginDownloadFeeds.cpp
    src/plugins/PluginFeedMapping.cpp
    src/plugins/PluginPackages.h
    src/plugins/PluginDownloadFeeds.h
    src/media/MediaNotes.cpp
    src/media/MediaNotes.h
    src/imagery/StreetImageryLayer.cpp
    src/imagery/StreetImageryRenderer.cpp
    src/marine/AisRenderer.cpp
    src/imagery/StreetImageryLayer.h
    src/imagery/MapillaryTile.h
    src/imagery/PanoramaxTile.h
    src/imagery/StreetImageryTile.cpp
    src/imagery/StreetImageryTile.h
    src/media/MediaCapture.cpp
    src/media/MediaCapture.h
    src/routing/NavigationInfo.cpp
    src/routing/NavigationInfo.h
    src/sensors/LowEnergyDiscovery.h
    src/sensors/HeartRateSensor.cpp
    src/sensors/HeartRateSensor.h
    src/sensors/AntHeartRateSensor.cpp src/sensors/AntHeartRateSensor.h
    src/marine/AisReceiver.cpp src/marine/AisReceiver.h src/marine/AisDecoder.cpp src/marine/AisDecoder.h
    src/sensors/CyclingSensor.cpp src/sensors/CyclingSensor.h
    src/sensors/MotionSensorSelection.h
    src/sensors/CyclingMeasurement.cpp src/sensors/CyclingMeasurement.h
    src/sensors/Obd2Adapter.cpp
    src/sensors/Obd2Adapter.h
    src/sensors/Obd2GattTransport.cpp
    src/sensors/Obd2GattTransport.h
    src/sensors/Obd2Session.cpp
    src/sensors/Obd2Session.h
    src/astronomy/SunriseSunset.cpp
    src/astronomy/SunriseSunset.h
    src/astronomy/SolarWidgets.cpp
    src/astronomy/SolarWidgets.h
    src/location/MapLocation.cpp
    src/location/MapLocation.h
    src/offline-maps/MapCatalog.cpp
    src/offline-maps/MapCatalog.h
    src/offline-maps/file-discovery/MapFileDiscovery.cpp
    src/offline-maps/file-discovery/MapFileDiscovery.h
    src/offline-maps/inventory/LiveMapInventory.cpp
    src/offline-maps/inventory/LiveMapInventory.h
    src/offline-maps/inventory/InstalledMapInventory.cpp
    src/offline-maps/inventory/InstalledMapInventory.h
    src/offline-maps/catalog/InstalledSource.h
    src/offline-maps/LocalResourceOperation.cpp
    src/offline-maps/LocalResourceOperation.h
    src/offline-maps/local-operations/LocalMapOperations.cpp
    src/offline-maps/local-operations/LocalMapOperations.h
    src/offline-maps/MapDownloads.cpp src/offline-maps/local-operations/MapDownloadsLocalOperations.cpp
    src/offline-maps/presentation/MapRowPresentation.cpp
    src/offline-maps/update-batch/MapUpdateBatchPreflight.cpp
    src/offline-maps/update-batch/MapUpdateBatchPreflight.h
    src/offline-maps/transfer/MapTransfer.cpp
    src/offline-maps/transfer/MapTransfer.h
    src/offline-maps/transfer/MapDownloadStorage.cpp
    src/offline-maps/transfer/MapDownloadStorage.h
    src/offline-maps/MapDownloadConsent.cpp
    src/offline-maps/consent/DownloadConsentTransaction.cpp
    src/offline-maps/consent/DownloadConsentTransaction.h
    src/offline-maps/catalog/InstalledSource.cpp
    src/offline-maps/catalog/DownloadCatalog.cpp
    src/offline-maps/catalog/DownloadCatalog.h
    src/offline-maps/DownloadRecovery.cpp
    src/offline-maps/live-updates/LiveUpdateController.cpp
    src/offline-maps/MapRegionBrowser.cpp
    src/offline-maps/RegionGeometry.cpp
    src/offline-maps/RegionBoundaryDownload.cpp
    src/offline-maps/region-coverage/RegionCoverage.cpp
    src/offline-maps/region-coverage/RegionCoverage.h
    src/offline-maps/RegionBoundaryDownload.h
    src/offline-maps/MapDownloads.h
    src/offline-maps/presentation/MapRowPresentation.h
    src/offline-maps/presentation/LocalMapOrder.h
    src/offline-maps/presentation/LocalMapSorting.h
    src/offline-maps/LiveUpdateSchedule.cpp
    src/offline-maps/LiveUpdateSchedule.h
    src/search/MapSearch.cpp src/search/local-results/LocalSearchResults.cpp src/search/local-results/LocalSearchResults.h
    src/search/lifecycle/SearchLifecycle.cpp
    src/search/origin/SearchOriginSessions.cpp
    src/search/origin/SearchOriginSessions.h
    src/search/poi-interpretation/PoiInterpretation.cpp
    src/search/poi-interpretation/PoiInterpretation.h
    src/search/places/PlaceSearch.cpp
    src/search/places/PlaceSearch.h
    src/search/category-suggestions/PoiCategorySuggestions.cpp
    src/search/category-suggestions/PoiCategorySuggestions.h
    src/search/filters/MapSearchFilters.cpp
    src/search/filters/PoiFilterStore.cpp
    src/search/filters/PoiFilterStore.h
    src/search/filters/PluginPoiFilters.cpp
    src/search/filters/PluginPoiFilters.h
    src/search/PlusCodeLocality.cpp
    src/search/PlusCodeLocality.h
    src/search/AddressSearch.cpp
    src/search/AddressSearch.h
    src/search/MapSearch.h
    src/search/address/SearchLastCity.h
    src/search/lifecycle/SearchLifecycle.h
    src/search/CoordinateQueryParser.cpp
    src/search/CoordinateQueryParser.h
    src/search/CoordinateFormats.cpp
    src/search/CoordinateFormats.h
    src/search/ProjectedCoordinates.cpp
    src/search/ProjectedCoordinates.h
    src/search/PoiConditions.cpp
    src/search/PoiConditions.h src/search/filters/PoiQuery.h
    src/search/filters/PoiCatalog.cpp
    src/search/filters/PoiCatalogResource.cpp
    src/search/filters/PoiCatalog.h
    src/search/filters/PoiFilterRules.cpp
    src/search/filters/PoiFilterRules.h
    src/articles/OfflineArticleText.cpp
    src/articles/OfflineArticleText.h
    src/articles/WikiArticle.cpp
    src/articles/WikipediaLookup.cpp src/articles/WikipediaLookup.h
    src/articles/WikiArticleTags.cpp
    src/articles/WikiArticleTags.h
    src/articles/WikiArticle.h
    src/articles/ArticleTracks.cpp
    src/articles/ArticleTracks.h
    src/articles/TravelGuide.cpp
    src/articles/TravelGuide.h
    src/weather/WeatherForecast.cpp
    src/weather/WeatherForecast.h
    src/weather/WeatherPlayback.cpp
    src/weather/WeatherPlayback.h
    src/weather/WeatherForecastStorage.cpp
    src/weather/WeatherForecastStorage.h
    src/weather/WeatherContours.cpp
    src/weather/WeatherContours.h
    src/transport/TransportStops.cpp
    src/transport/TransportStops.h
    src/search/SearchHistory.cpp
    src/search/SearchHistory.h
    src/routing/RouteProvider.cpp
    src/routing/road/RouteRoadGeometry.cpp
    src/routing/native/NativeProcess.cpp
    src/routing/native/NativeRouter.cpp
    src/routing/native/NativeRouteData.cpp
    src/routing/native/MeasurementGeometry.cpp
    src/routing/provider/TransitItineraryRouter.cpp
    src/routing/provider/TransitItineraryRouter.h
    src/routing/provider/RouteProfileCatalog.cpp
    src/routing/provider/RouteProfileCatalog.h
    src/routing/provider/RouteProviderSupport.cpp
    src/routing/provider/RouteGpxExporter.cpp
    src/routing/provider/RouteGpxExporter.h
    src/routing/provider/GpxTrackRoute.cpp
    src/routing/RouteProvider.h
    src/routing/plugins/PluginRouterRegistry.cpp
    src/routing/plugins/PluginRouterRegistry.h
    src/routing/online/OnlineRouteDecoder.cpp
    src/routing/online/OnlineRouteDecoder.h
    src/routing/online/OnlineRouteRequest.cpp
    src/routing/online/OnlineRouteRequest.h
    src/routing/online/OnlineRouteProvider.cpp
    src/routing/online/OnlineRouteProvider.h
    src/routing/rendering/RouteLineStyle.cpp
    src/routing/rendering/RouteLineStyle.h
    src/routing/rendering/RouteRenderer.cpp
    src/routing/rendering/RouteRenderer.h
    src/routing/rendering/MeasurementRenderer.cpp
    src/routing/rendering/MeasurementRenderer.h
    src/routing/RouteAlarm.cpp
    src/routing/RouteAlarm.h
    src/routing/RoutePlanner.cpp src/routing/options/RoutePlannerDisplayPreferences.cpp
    src/routing/calculation/RoutePlannerAdmission.cpp
    src/routing/calculation/RoutePlannerResults.cpp
    src/routing/guidance/RoutePlannerGuidance.cpp
    src/routing/progress/RoutePlannerPosition.cpp
    src/routing/presentation/RouteDisplayPositionPolicy.cpp
    src/routing/presentation/RouteDisplayPositionPolicy.h
    src/routing/calculation/SimulationSpeedPolicy.cpp
    src/routing/calculation/SimulationSpeedPolicy.h
    src/routing/calculation/RerouteDirectionPolicy.cpp
    src/routing/calculation/RerouteDirectionPolicy.h
    src/routing/calculation/RerouteLifecycle.cpp
    src/routing/provider/TrackReverseDestination.cpp
    src/routing/provider/TrackReverseDestination.h
    src/routing/quick-actions/RouteQuickAction.cpp
    src/routing/quick-actions/RouteQuickAction.h
    src/routing/quick-actions/RouteQuickActionTransaction.cpp
    src/routing/quick-actions/RouteQuickActionTransaction.h
    src/routing/gps/GpsObservation.cpp
    src/routing/calculation/RouteCalculationScheduler.cpp
    src/routing/calculation/RouteCalculationRequest.cpp
    src/routing/calculation/RouteCalculationRequest.h
    src/routing/options/NavigationDisplayPreferences.cpp
    src/routing/options/NavigationDisplayPreferences.h
    src/routing/recovery/NavigationRecovery.cpp
    src/routing/recovery/RoutePlannerRecovery.cpp
    src/routing/provider/TrackApproachState.cpp
    src/routing/provider/TrackApproachState.h
    src/routing/provider/TrackFollowingState.cpp
    src/routing/provider/TrackFollowingState.h
    src/routing/provider/TrackFollowingView.h
    src/routing/options/SettingsProfileFlags.h
    src/routing/options/RecalculationPreferences.cpp
    src/routing/options/RouteRecalculationPreferences.cpp
    src/routing/options/RecalculationPreferences.h
    src/routing/links/RoutePlannerLinks.cpp
    src/routing/announcements/RoutePlannerAnnouncements.cpp
    src/routing/announcements/RouteDeviationAnnouncements.cpp
    src/routing/announcements/RouteDeviationAnnouncements.h
    src/routing/announcements/RouteAlarmGuidance.cpp
    src/routing/announcements/VoicePreferences.cpp
    src/routing/announcements/VoicePreferences.h
    src/routing/presentation/RouteDuration.cpp
    src/routing/presentation/RouteDuration.h
    src/routing/presentation/RouteOverview.cpp
    src/routing/presentation/RoutePlanOutput.cpp
    src/routing/presentation/RouteOverview.h
    src/routing/presentation/DirectionsPdfExport.cpp
    src/routing/presentation/DirectionsPdfExport.h
    src/routing/presentation/NavigationPresentation.cpp
    src/routing/presentation/NavigationPresentation.h
    src/routing/transit/RoutePlannerTransitView.cpp
    src/routing/options/AvoidedRoads.cpp
    src/routing/options/OnlineRoutingSettings.cpp
    src/routing/options/OnlineRoutingConfiguration.cpp
    src/routing/RoutePlanner.h
    src/routing/announcements/NavigationVoiceView.h
    src/routing/calculation/RouteCalculationScheduler.h
    src/routing/calculation/ArrivalRecalculation.h
    src/routing/calculation/RouteAlternatives.cpp
    src/routing/calculation/RouteAlternatives.h
    src/routing/calculation/RouteResult.h
    src/routing/options/RouteOptions.cpp
    src/routing/options/RoutingProfileTransaction.cpp
    src/routing/options/RoutingOptionStore.cpp
    src/routing/options/RoutingOptionStore.h
    src/routing/stop-edit/StopEditTransaction.cpp
    src/routing/stop-edit/RouteStopEditing.cpp
    src/routing/stop-edit/RouteTargets.cpp
    src/routing/stop-edit/RouteTargetsRetarget.cpp
    src/routing/stop-edit/RouteTargets.h
    src/routing/stop-edit/RoutePlanningSession.h
    src/routing/stop-edit/StopEditTransaction.h
    src/routing/ordering/RouteStopOrder.cpp
    src/routing/ordering/RouteStopOrder.h
    src/routing/places/RoutePlaces.cpp
    src/routing/places/RoutePoiSearch.cpp
    src/routing/places/RoutePlaces.h
    src/routing/RoutePoiCorridor.cpp
    src/routing/RoutePoiCorridor.h
    src/routing/RouteProjection.h
    src/routing/RouteProximity.cpp
    src/routing/RouteProximity.h
    src/routing/RouteProgress.cpp
    src/routing/progress/IntermediateDirections.cpp
    src/routing/NavigationZoom.cpp
    src/routing/RouteProgress.h
    src/routing/guidance/LiveGuidance.h
    src/routing/progress/RouteProgressSession.h
    src/tracks/TrackStartPointFinder.cpp
    src/tracks/TrackStartPointFinder.h
    src/routing/RouteSimulation.cpp
    src/routing/RouteSimulation.h
    src/routing/announcements/RouteAnnouncements.cpp
    src/routing/announcements/RouteAnnouncements.h
    src/places/Favorites.cpp
    src/places/media/FavoriteMedia.cpp
    src/places/ParkingReminderIcs.cpp
    src/places/ParkingReminderIcs.h
    src/places/Favorites.h
    src/places/FavoriteGroupJournal.cpp
    src/places/FavoriteGroupJournal.h
    src/places/FavoriteGpx.cpp
    src/places/FavoriteGpx.h
    src/places/FavoriteGroups.cpp
    src/places/FavoriteGroups.h
    src/backup/PlaceBackup.cpp
    src/backup/PlaceBackup.h
    src/backup/LocalBackupExport.cpp
    src/backup/LocalBackupExport.h
    src/backup/LocalBackupImport.cpp
    src/backup/LocalBackupImport.h
    src/backup/BackupNaming.h
    src/backup/ResourceRestore.cpp
    src/backup/ResourceRestore.h
    src/places/MarkerHistoryTransaction.cpp
    src/places/MapMarkers.cpp
    src/places/MapMarkers.h
    src/tracks/route-info/RouteInfoClassifier.cpp src/tracks/route-info/RouteInfoClassifier.h
    src/tracks/route-info/RouteInfoRangeLookup.h
    src/tracks/route-info/RouteInfoSegments.cpp src/tracks/route-info/RouteInfoSegments.h
    src/tracks/rendering/TrackRenderer.cpp
    src/tracks/Tracks.cpp
    src/tracks/filter/TrackFilterWorkflow.cpp
    src/tracks/library/TrackLibraryLoad.cpp
    src/tracks/library/TrackRows.cpp
    src/tracks/route-publication/TrackRoutePublication.cpp
    src/tracks/route-publication/TrackRoutePublication.h
    src/tracks/recording-publication/TrackRecordingPublication.cpp
    src/tracks/recording-publication/TrackRecordingPublication.h
    src/tracks/library/GpxTrackLoader.cpp
    src/tracks/library/TrackLibraryPublication.cpp src/tracks/library/TrackLibraryPublication.h
    src/tracks/library/GpxTrackLoader.h
    src/tracks/library/TrackSegmentEditor.cpp
    src/tracks/library/TrackSegmentEditor.h
    src/tracks/library/TrackFolderLifecycle.cpp src/tracks/library/TrackFolderLifecycle.h
    src/tracks/library/TrackFolders.cpp
    src/tracks/library/TrackSortSettings.cpp
    src/tracks/library/TrackSelection.cpp
    src/tracks/library/TrackFileCopy.h
    src/tracks/library/TrackVisibility.cpp
    src/tracks/appearance/GpxAppearanceImport.cpp src/tracks/appearance/GpxAppearanceImport.h
    src/tracks/appearance/TrackPaletteFiles.cpp src/tracks/appearance/TrackPaletteFiles.h
    src/tracks/appearance/TrackAppearancePolicy.cpp src/tracks/appearance/TrackAppearancePolicy.h
    src/tracks/appearance/TrackAppearanceOperations.cpp
    src/tracks/appearance/TrackPathName.h
    src/tracks/export/TrackExport.cpp src/tracks/export/TrackExport.h
    src/tracks/analysis/TrackIntervals.cpp src/tracks/analysis/TrackIntervals.h
    src/tracks/analysis/TrackAnalysis.cpp src/tracks/analysis/TrackAnalysis.h
    src/tracks/analysis/TrackAnalysisService.cpp src/tracks/analysis/TrackAnalysisService.h
    src/tracks/analysis/TrackChart.cpp src/tracks/analysis/TrackChart.h
    src/tracks/analysis/TrackSlopeIntervals.cpp src/tracks/analysis/TrackIntervalsLimits.h
    src/tracks/TrackSlope.cpp src/tracks/TrackSlope.h
    src/tracks/rendering/TrackSlopeDisplay.cpp src/tracks/rendering/TrackSlopeDisplay.h
    src/tracks/rendering/TrackDisplayCoordinator.cpp src/tracks/rendering/TrackDisplayCoordinator.h
    src/tracks/rendering/TrackRenderAppearance.cpp src/tracks/rendering/TrackRenderAppearance.h
    src/tracks/rendering/TrackRenderer.h
    src/tracks/Tracks.h
    src/tracks/KmlImport.cpp
    src/tracks/TrackActivity.cpp
    src/tracks/TrackActivity.h
    src/tracks/TrackWaypoints.cpp
    src/tracks/library/TrackWaypointVisit.cpp
    src/tracks/waypoint-workflow/TrackWaypointWorkflow.cpp src/tracks/waypoint-workflow/TrackWaypointWorkflow.h
    src/tracks/filter/TrackGpsFilterTransaction.cpp src/tracks/filter/TrackGpsFilterTransaction.h
    src/tracks/library/GpxEdit.h
    src/tracks/library/FilteredTrackCopy.cpp
    src/tracks/library/FilteredTrackCopy.h
    src/tracks/TrackWaypoints.h
    src/tracks/TrackSegments.cpp
    src/tracks/TrackSegments.h
    src/tracks/filter/TrackFilter.cpp
    src/tracks/rendering/FilteredTrackDisplay.cpp
    src/tracks/rendering/TrackRenderGeometry.cpp
    src/tracks/filter/TrackFilter.h
    src/tracks/TrackList.cpp
    src/tracks/TrackList.h
    src/tracks/TrackOrganization.cpp
    src/tracks/grouping/TrackOrganizationPolicy.cpp
    src/tracks/grouping/NearestTrackCities.cpp src/tracks/grouping/NearestTrackCities.h
    src/tracks/TrackOrganization.h
    src/tracks/filter/TrackFilters.cpp
    src/tracks/filter/TrackFilters.h
    src/tracks/filter/SmartTrackFolders.cpp
    src/tracks/filter/SmartTrackFolders.h
    src/tracks/filter/AndroidTrackFilters.cpp
    src/tracks/filter/AndroidTrackFilters.h
    src/tracks/recording/RecordingDraftStore.cpp
    src/tracks/recording/RecordingDraftStore.h
    src/tracks/recording/TrackRecorder.cpp
    src/tracks/recording/RecordingAssembly.cpp
    src/tracks/recording/TrackRecorder.h
    src/tracks/recording/RecordingMetrics.cpp
    src/tracks/recording/RecordingMetrics.h
    src/tracks/recording/RecordingSensors.h
    src/tracks/recording/LiveMonitoring.cpp
    src/tracks/recording/LiveMonitoring.h
    src/widgets/DeviceBattery.cpp
    src/widgets/DeviceBattery.h
    src/widgets/ProcessMemory.cpp
    src/widgets/ProcessMemory.h
    src/location/SatelliteStatus.cpp
    src/location/SatelliteStatus.h
)
set(osmlin_qml_files
    qml/offline-maps/FirstRunDialog.qml
    qml/offline-maps/OfflineMapNavigation.qml
    qml/offline-maps/MapFilePicker.qml
    qml/offline-maps/InstalledDownloadReactions.qml
    qml/MapAvailability.qml
    qml/Main.qml
    qml/widgets/navigation/DashboardConnections.qml
    qml/map/navigation/PlaceSelectionConnections.qml
    qml/articles/ArticleNavigationConnections.qml
    qml/astronomy/navigation/AstronomyNavigation.qml
    qml/help/navigation/HelpNavigation.qml
    qml/MainMapPage.qml
    qml/MapChromeLayout.qml
    qml/window/BackgroundCloseDialog.qml
    qml/window/BackgroundOperations.qml
    qml/articles/ArticleImageDelegate.qml
    qml/articles/ArticleOutline.qml
    qml/articles/TravelArticlePage.qml
    qml/articles/ArticleReturnWorkflow.qml
    qml/places/SavedPlacesWorkflow.qml
    qml/desktop/ExternalEntryWorkflow.qml
    qml/articles/TravelGuidePage.qml
    qml/articles/WikiArticlePage.qml
    qml/astronomy/AstronomyPage.qml
    qml/astronomy/SolarWidgetPanel.qml
    qml/backup/BackupNavigation.qml
    qml/backup/CloudBackupPage.qml
    qml/backup/CloudBackupInventory.qml
    qml/backup/PlaceBackupDialog.qml
    qml/editing/NewOsmNoteDialog.qml
    qml/editing/OsmBulkUploadPage.qml
    qml/editing/OsmEditingUi.qml
    qml/editing/OsmGpxUploadDialog.qml
    qml/editing/OsmNotesPage.qml
    qml/editing/OsmPoiEditor.qml
    qml/editing/OsmPoiEditsPage.qml
    ${help_qml_files}
    qml/drawer/MainDrawer.qml
    qml/offline-maps/DownloadConfirmationDialog.qml
    qml/offline-maps/DuplicateMapDialog.qml
    qml/offline-maps/MapDownloadConsentDialogs.qml
    qml/imagery/MapillarySettingsDialog.qml
    qml/imagery/PanoramaxPictureDialog.qml
    qml/imagery/StreetImageryProvider.qml
    qml/map/CompactMapActions.qml
    qml/map/CompactMapTopActions.qml
    qml/map/ConfigureMapPage.qml
    qml/map/configuration/DistanceByTapDialog.qml
    qml/widgets/ConfigureScreenPage.qml
    qml/map/configuration/ConfigureMapWorkflow.qml
    qml/map/CoordinateGridDialog.qml
    qml/map/configuration/RasterSourceChooser.qml
    qml/map/configuration/MapAppearanceDialog.qml
    qml/map/configuration/PoiOverlayDialog.qml
    qml/map/quickactions/MapAppearanceQuickActions.qml
    qml/map/quickactions/MapControlQuickActions.qml
    qml/quickactions/QuickActionCatalog.qml
    qml/quickactions/QuickActionWorkflow.qml
    qml/routing/quickactions/RouteQuickActions.qml
    qml/map/MapQuickActionChooser.qml
    qml/map/MapQuickActionsOverlay.qml
    qml/map/QuickActionPointPicker.qml
    qml/map/ContrastSwitchDelegate.qml
    qml/controls/VerticalTouchSwipeGuard.qml
    qml/map/MapCompass.qml
    qml/map/MapHudButton.qml
    qml/map/MapZoomPanel.qml
    qml/map/MapLanguageDialog.qml
    qml/map/configuration/WikipediaLanguagesDialog.qml
    qml/map/MapModeDialog.qml
    qml/map/MapOptionComboBox.qml
    qml/map/MapRenderAttributesDialog.qml
    qml/map/TerrainSettingsDialog.qml
    qml/map/place/PlaceCoordinates.qml
    qml/map/PlacePanel.qml
    qml/map/place/PlaceContactChoicesDialog.qml
    qml/map/selection/PlaceSelectionSession.qml
    qml/map/selection/MapPlacePanel.qml
    qml/map/PlaceShareDialog.qml
    qml/map/place/PlaceActionChooser.qml
    qml/map/details/PoiDetails.qml
    qml/map/RadiusRuler.qml
    qml/map/gesture/InteractiveMapView.qml
    qml/map/gesture/MapGestureCoordinator.qml
    qml/map/TapDistanceRuler.qml
    qml/marine/AisReceiverPage.qml
    qml/media/MediaCaptureDialog.qml
    qml/media/MediaNotesUi.qml
    qml/media/MediaNoteSelection.qml
    qml/media/MediaNotesPage.qml
    qml/media/MediaNoteViewer.qml
    qml/offline-maps/LiveUpdatesDialog.qml
    qml/offline-maps/LocalMapSelectionController.qml
    qml/offline-maps/CatalogDetailsDialog.qml
    qml/offline-maps/RegionDataPrompt.qml
    qml/offline-maps/OfflineMapsPage.qml
    qml/offline-maps/OfflineCatalogTabs.qml
    qml/controls/CompactTabButton.qml
    qml/places/AddFavoriteDialog.qml
    qml/places/FavoriteAppearancePreview.qml
    qml/places/FavoriteColorChoices.qml
    qml/places/FavoriteIconChoices.qml
    qml/places/FavoritesPage.qml
    qml/places/FavoriteGroupActions.qml
    qml/places/MapMarkersPage.qml
    qml/places/MarkerWidgetPanel.qml
    qml/places/MyPlacesPage.qml
    qml/places/ParkingDialog.qml
    qml/places/ParkingCountdownPresenter.qml
    qml/places/PlaceLibraryEmptyState.qml
    qml/plugins/PluginsPage.qml
    qml/plugins/PluginDetailsPage.qml
    qml/plugins/PluginsNavigation.qml
    qml/routing/MeasureRoutePanel.qml
    qml/routing/measurement/MeasurementSegmentDialog.qml
    qml/routing/measurement/MeasurementApproximationDialog.qml
    qml/routing/measurement/MeasurementRoutingDialog.qml
    qml/routing/MeasureRouteSession.qml
    qml/routing/AvoidedRoadsPage.qml
    qml/routing/AccessibleLocationDialog.qml
    qml/routing/accessibility/NavigationAccessibility.qml
    qml/routing/NavigationInfoDialog.qml
    qml/routing/NavigationTurn.qml
    qml/routing/guidance/NavigationStatus.qml
    qml/routing/OnlineRoutingControls.qml
    qml/routing/RouteDirectionsPage.qml
    qml/routing/RouteOptionsPage.qml
    qml/routing/GuidancePreferences.qml
    qml/routing/RouteLayersDialog.qml
    qml/routing/RoutePanel.qml
    qml/routing/RoutePlacesPage.qml
    qml/routing/RouteSettingsSheet.qml
    qml/routing/planning/RouteSettingsWorkflow.qml
    qml/routing/planning/DirectionsWorkflow.qml
    qml/routing/RouteStopsPage.qml
    qml/routing/planning/InsertPlaceRouteStopDialog.qml
    qml/routing/SaveRouteDialog.qml
    qml/routing/RoutePointChooser.qml
    qml/routing/planning/RoutePointWorkflow.qml
    qml/routing/RoutePointSearchPage.qml
    qml/routing/SimulationSettingsPage.qml
    qml/routing/TurnArrow.qml
    qml/routing/quickactions/GpxSimulationQuickAction.qml
    qml/search/CoordinateFormatsPage.qml
    qml/search/CustomPoiFilterWorkflow.qml
    qml/search/CoordinateSearchDialog.qml
    qml/search/ProjectedFormatsDialog.qml
    qml/search/QuickAddressDialog.qml
    qml/search/QuickPlaceActions.qml
    qml/search/MapSearchWorkflow.qml
    qml/search/SearchHistorySettingsWorkflow.qml
    qml/search/SearchPage.qml
    qml/search/ClearableSearchField.qml
    qml/search/SearchResultsView.qml
    qml/search/SearchHistoryState.qml
    qml/sensors/DeviceIntegrations.qml
    qml/sensors/HeartRateSensorPage.qml
    qml/sensors/Obd2AdapterPage.qml
    qml/settings/DisplayLanguageDialog.qml
    qml/settings/DisplayLanguageWorkflow.qml
    qml/settings/AvailableProfileCombo.qml
    qml/settings/ProfileEditDialog.qml
    qml/settings/ProfileAppearanceDialog.qml
    qml/settings/ResponsiveColorDialog.qml
    qml/settings/ProfileImportChoice.qml
    qml/settings/ProfileBackupDialogs.qml
    qml/settings/ProfileUnitSheet.qml
    qml/settings/ProfileStartupSheet.qml
    qml/settings/ProfileStartupButton.qml
    qml/settings/ProfilesPage.qml
    qml/profiles/ApplicationProfileWorkflow.qml
    qml/settings/QuickActionsPage.qml
    qml/settings/SettingsLandingPage.qml
    qml/settings/ProfileTargetPage.qml
    qml/settings/ProfileTargetGeneralPage.qml
    qml/settings/GlobalPreferencesPage.qml
    qml/settings/SettingsNavigation.qml
    qml/settings/ScreenControlPage.qml
    qml/storage/StorageLocationPage.qml
    qml/storage/StorageLocationWorkflow.qml
    qml/storage/StorageMigrationWindow.qml
    qml/tracks/LiveMonitoringDialog.qml
    qml/tracks/RecordingDialog.qml
    qml/tracks/recording/RecordingWorkflow.qml
    qml/tracks/TrackActivityDialog.qml
    qml/tracks/TrackBrowsingState.qml
    qml/tracks/TrackSelectionWorkflow.qml
    qml/tracks/folders/TrackSelectionMenu.qml
    qml/tracks/folders/TrackListEntry.qml
    qml/tracks/TrackAnalysisPage.qml
    qml/tracks/charts/TrackChartPlot.qml
    qml/tracks/charts/TrackChartOptionsSheet.qml
    qml/tracks/BatchTrackAppearanceDialog.qml
    qml/tracks/TrackAppearanceChoice.qml
    qml/tracks/TrackAppearanceDialog.qml
    qml/tracks/TrackFilterDialog.qml
    qml/tracks/TrackGpsFilterDialog.qml
    qml/tracks/TrackFolderMoveDialog.qml
    qml/tracks/folders/TrackFolderManagementDialog.qml
    qml/tracks/TrackOrganizationDialog.qml
    qml/tracks/TrackOverviewPage.qml
    qml/tracks/intervals/TrackIntervalWorkflow.qml
    qml/tracks/SavedTrackOverview.qml
    qml/tracks/TrackOverviewMoveDialog.qml
    qml/tracks/TrackSortDialog.qml
    qml/tracks/TrackVisibilityDialog.qml
    qml/tracks/TrackWaypointDialog.qml
    qml/tracks/TracksPage.qml
    qml/transport/TransportStopPage.qml
    qml/weather/WeatherForecastDialog.qml
    qml/weather/WeatherWorkflow.qml
    qml/widgets/DashboardPage.qml
    qml/widgets/DashboardWorkflow.qml
    qml/widgets/CoordinateWidgetPanel.qml
    qml/widgets/DeviceWidgetPanel.qml
    qml/widgets/HudValueLabel.qml
    qml/widgets/LocationWidgetPanel.qml
    qml/widgets/MapWidgetHud.qml
    qml/widgets/WidgetsPage.qml
    qml/widgets/WidgetPanelPage.qml
)
set(osmlin_qml_resources ${help_qml_resources} qml/tracks/formatting/TrackDuration.js qml/FocusVisibility.js
    qml/widgets/WidgetPanels.js
    qml/map/menu.svg qml/map/menu-dark.svg qml/settings/units-length.svg qml/settings/units-altitude.svg qml/settings/units-speed.svg qml/settings/units-angle.svg
    qml/settings/screen-control.svg
    qml/routing/route-start-flag.svg qml/routing/route-destination-flag.svg qml/routing/route-reverse.svg
    # OsmAnd res/drawable-xxhdpi, as used by PointNavigationLayer.
    qml/routing/map_start_point.png qml/routing/map_target_point.png
    qml/weather/contour-temperature.svg qml/weather/contour-precipitation.svg qml/weather/contour-wind.svg
    qml/weather/contour-clouds.svg qml/weather/contour-pressure.svg
    qml/map/drawer-close-light.svg qml/map/drawer-close-dark.svg qml/search/clear-text.svg qml/search/clear-text-rtl.svg
    qml/map/drawer-chevron.svg qml/map/drawer-open-maps.svg qml/map/drawer-edit.svg
    qml/map/drawer-profiles.svg qml/map/drawer-language.svg
    qml/plugins/glyph-overflow.svg
    qml/map/mode-day.svg qml/map/mode-day_filled.svg qml/map/mode-night.svg qml/map/mode-night_filled.svg
    qml/map/mode-sunset.svg qml/map/mode-sunset_filled.svg qml/map/mode-light_sensor.svg qml/map/mode-light_sensor_filled.svg
    qml/map/mode-mode_app_theme.svg qml/map/mode-mode_app_theme_filled.svg
    qml/map/place-from.svg qml/map/place-waypoint.svg qml/map/place-measure.svg qml/map/place-avoid.svg
    qml/map/place-stop.svg qml/map/place-parking.svg qml/map/place-audio.svg qml/map/place-photo.svg
    qml/map/place-video.svg qml/map/place-note.svg qml/map/place-edit.svg qml/map/place-delete.svg
    qml/map/place-menu.svg qml/map/place-favorite.svg qml/map/place-marker.svg qml/map/place-share.svg
    qml/map/place-coordinates.svg
    qml/map/back-light.svg qml/map/back-dark.svg
    qml/map/drawer-search-light.svg qml/map/drawer-search-dark.svg
    qml/map/drawer-places-light.svg qml/map/drawer-places-dark.svg
    qml/map/drawer-marker-light.svg qml/map/drawer-marker-dark.svg
    qml/map/drawer-configure-light.svg qml/map/drawer-configure-dark.svg
    qml/map/drawer-download-light.svg qml/map/drawer-download-dark.svg
    qml/map/drawer-directions-light.svg qml/map/drawer-directions-dark.svg
    qml/map/drawer-travel-light.svg qml/map/drawer-travel-dark.svg
    qml/map/drawer-weather-light.svg qml/map/drawer-weather-dark.svg
    qml/map/drawer-help-light.svg qml/map/drawer-help-dark.svg
    qml/map/drawer-plugins-light.svg qml/map/drawer-plugins-dark.svg
    qml/plugins/plugin-ic_action_gps_info.svg qml/plugins/plugin-ic_action_parking_dark.svg
    qml/plugins/plugin-ic_action_umbrella.svg qml/plugins/plugin-ic_action_openstreetmap_logo.svg
    qml/plugins/plugin-ic_world_globe_dark.svg qml/plugins/plugin-ic_plugin_srtm.svg qml/plugins/plugin-ic_plugin_wikipedia.svg
    qml/plugins/plugin-ic_plugin_nautical_map.svg qml/plugins/plugin-ic_ais_sailing.svg qml/plugins/plugin-ic_action_skiing.svg
    qml/plugins/plugin-ic_action_plugin_media.svg qml/plugins/plugin-ic_action_panoramax.svg
    qml/plugins/plugin-ic_action_mapillary.svg qml/plugins/plugin-ic_plugin_accessibility.svg
    qml/plugins/plugin-ic_action_external_sensor.svg qml/plugins/plugin-ic_action_car_info.svg
    qml/plugins/plugin-ic_action_laptop.svg qml/plugins/plugin-ic_action_telescope.svg
    qml/map/drawer-dashboard-light.svg qml/map/drawer-dashboard-dark.svg
    qml/map/drawer-backup-light.svg qml/map/drawer-backup-dark.svg
    qml/map/drawer-record-light.svg qml/map/drawer-record-dark.svg
    qml/map/drawer-plan-light.svg qml/map/drawer-plan-dark.svg
    qml/map/compass-north-day.svg qml/map/compass-north-night.svg
    qml/map/compass-bearing-day.svg qml/map/compass-bearing-night.svg
    qml/map/compass-direction-day.svg qml/map/compass-direction-night.svg
    qml/map/compass-manual-day.svg qml/map/compass-manual-night.svg
    qml/places/favorite-star.svg
    qml/places/markers-empty-day.svg qml/places/markers-empty-night.svg
    qml/places/marker-passed.svg qml/places/marker-restore.svg qml/places/marker-flag.svg)
# Keep the Osmlin module flat in both resource bundles while organizing source by feature.
foreach(source IN LISTS osmlin_qml_files osmlin_qml_resources)
    get_filename_component(resource_name "${source}" NAME)
    set_source_files_properties("${source}" PROPERTIES QT_RESOURCE_ALIAS "${resource_name}")
endforeach()

add_library(osmlin-map-catalog-reader STATIC
    src/offline-maps/MapCatalogReader.cpp
    src/offline-maps/catalog/CatalogResourceCompatibility.cpp
    src/offline-maps/catalog/CatalogResourceCompatibility.h)
target_link_libraries(osmlin-map-catalog-reader PUBLIC Qt6::Core LibArchive::LibArchive)

# Keep the headers on each executable: AUTOMOC and the QML type registrar
# belong to those targets. Compile the shared implementation only once.
set(osmlin_shared_headers ${osmlin_shared_sources})
list(FILTER osmlin_shared_headers INCLUDE REGEX "\\.h$")
set(osmlin_shared_implementation ${osmlin_shared_sources})
add_library(osmlin-elevation-analysis STATIC src/tracks/analysis/ElevationAnalysis.cpp)
target_include_directories(osmlin-elevation-analysis PUBLIC src)
target_link_libraries(osmlin-elevation-analysis PUBLIC Qt6::Core OsmAndCore_shared)

list(FILTER osmlin_shared_implementation EXCLUDE REGEX "\\.h$")
# The PDF export's translated title must be visible to the Qt 6.5 lupdate
# target, which scans the executable's sources rather than object libraries.
list(REMOVE_ITEM osmlin_shared_implementation src/routing/presentation/DirectionsPdfExport.cpp)
# Coordinate parsing and formatting are shared production behavior used by
# MapSearch, profile settings, and the coordinate grid. Keep them in one
# explicit library so focused parser checks need not compile unrelated shared
# application objects. MapSearch remains the adapter exercised by the existing
# coordinate-search suite.
set(osmlin_coordinate_rules_sources
    src/desktop/GeoLink.cpp
    src/search/CoordinateQueryParser.cpp
    src/search/CoordinateFormats.cpp
    src/search/ProjectedCoordinates.cpp)
foreach(source IN LISTS osmlin_coordinate_rules_sources)
    list(REMOVE_ITEM osmlin_shared_implementation "${source}")
endforeach()
add_library(osmlin-coordinate-rules STATIC ${osmlin_coordinate_rules_sources})
target_include_directories(osmlin-coordinate-rules PUBLIC src)
target_link_libraries(osmlin-coordinate-rules PUBLIC
    Qt6::Core Qt6::Positioning OsmAndCore_shared GeographicLib_STATIC)
add_library(osmlin-shared-objects OBJECT ${osmlin_shared_implementation})
set_target_properties(osmlin-shared-objects PROPERTIES AUTOMOC OFF)
target_include_directories(osmlin-shared-objects PRIVATE src)
target_link_libraries(osmlin-shared-objects PRIVATE
    osmlin-astronomy-engine osmlin-elevation-analysis
    Qt6::Quick Qt6::QuickControls2 Qt6::OpenGL Qt6::Concurrent Qt6::Network
    Qt6::Positioning Qt6::Sensors Qt6::Sql Qt6::Bluetooth Qt6::DBus
    Qt6::Multimedia Qt6::TextToSpeech LibArchive::LibArchive OsmAndCore_shared ZLIB::ZLIB)
target_compile_definitions(osmlin-shared-objects PRIVATE
    $<$<BOOL:${OSMLIN_USE_GLES}>:OSMLIN_USE_GLES>)

qt_add_executable(osmlin
    src/main.cpp
    src/location/LinuxPositionSource.cpp src/location/LocationSession.h
    src/location/NativeLocationSession.cpp src/location/PortalLocationSession.cpp
    src/desktop/DesktopActivation.cpp src/desktop/DesktopActivation.h
    src/desktop/LaunchInputs.cpp src/desktop/LaunchInputs.h
    src/desktop/PhonePalette.h
    src/desktop/LaunchFile.h
    src/desktop/BackgroundNotifications.cpp src/desktop/BackgroundNotifications.h
    src/routing/presentation/DirectionsPdfExport.cpp
    ${osmlin_shared_headers}
    $<TARGET_OBJECTS:osmlin-shared-objects>
)
qt_add_qml_module(osmlin
    URI Osmlin
    NO_IMPORT_SCAN
    QML_FILES ${osmlin_qml_files}
    RESOURCES ${osmlin_qml_resources}
)
# Qt's type registrar includes headers by basename even when moc saw their full paths.
# Keep that lookup local to the generated source; application includes use paths from src.
set(osmlin_qml_registration_includes)
foreach(source IN LISTS osmlin_shared_sources)
    if(source MATCHES "\\.h$")
        get_filename_component(header_dir "${source}" DIRECTORY)
        list(APPEND osmlin_qml_registration_includes "${CMAKE_CURRENT_SOURCE_DIR}/${header_dir}")
    endif()
endforeach()
list(REMOVE_DUPLICATES osmlin_qml_registration_includes)
set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/osmlin_qmltyperegistrations.cpp"
    APPEND PROPERTY INCLUDE_DIRECTORIES ${osmlin_qml_registration_includes})

# Qt 6.7+ otherwise discovers test and upstream dependency targets as well.
# Include first-party production targets; Qt 6.5/6.6 scan osmlin itself.
set(osmlin_translation_targets)
if(Qt6_VERSION VERSION_GREATER_EQUAL 6.7)
    set(osmlin_translation_targets SOURCE_TARGETS osmlin osmlin-shared-objects
        osmlin-coordinate-rules osmlin-map-catalog-reader)
endif()
qt_add_translations(osmlin
    ${osmlin_translation_targets}
    TS_FILES translations/osmlin_en.ts translations/osmlin_fr.ts translations/osmlin_de.ts translations/osmlin_ar.ts
    RESOURCE_PREFIX "/i18n"
)
target_include_directories(osmlin PRIVATE src)
target_link_libraries(osmlin PRIVATE
    osmlin-coordinate-rules
    osmlin-elevation-analysis)
set(map_styles_dir "${OSMAND_ROOT}/resources/rendering_styles")
set(map_styles
    contourlines.addon.render.xml
    depthcontourlines.addon.render.xml
    weather.addon.render.xml
    routes.addon.render.xml
    "Touring-view_(more-contrast-and-details).render.xml"
    topo.render.xml osm-carto.render.xml LightRS.render.xml UniRS.render.xml
    nautical.render.xml marine.render.xml skimap.render.xml offroad.render.xml
    desert.render.xml snowmobile.render.xml
)
list(TRANSFORM map_styles PREPEND "${map_styles_dir}/")
set(poi_phrase_dir "${PROJECT_SOURCE_DIR}/resources/poi-phrases")
set(poi_phrase_files "${poi_phrase_dir}/en.json" "${poi_phrase_dir}/fr.json"
                     "${poi_phrase_dir}/de.json" "${poi_phrase_dir}/ar.json")
set(direction_sounds_dir "${CMAKE_CURRENT_SOURCE_DIR}/direction-sounds")
set(direction_sounds
    "${direction_sounds_dir}/direction_notification.ogg"
    "${direction_sounds_dir}/waypoint-ding.ogg"
    "${direction_sounds_dir}/inclination_left.ogg"
    "${direction_sounds_dir}/inclination_right.ogg")
file(GLOB profile_icons CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/profile-icons/*.svg")
set(poi_overlay_icons_dir
    "${OSMAND_ROOT}/resources/rendering_styles/style-icons/poi-icons-png/drawable-xxhdpi")
set(poi_overlay_icons
    accomodation administrative cafe_and_restaurant charging_station education emergency
    entertainment filling_station finance hazard healthcare man_made military natural office
    osmwiki parking personal_transport public_transport routes seamark service shop shop_food
    sightseeing special_custom_category sport sustenance tourism transportation user_defined_other xmas)
list(TRANSFORM poi_overlay_icons PREPEND "${poi_overlay_icons_dir}/mx_")
list(TRANSFORM poi_overlay_icons APPEND ".png")
set(activities_dir "${OSMAND_ROOT}/resources/poi")
set(terrain_palettes
    "${OSMAND_ROOT}/resources/color-palette/hillshade_main_default.txt"
    "${OSMAND_ROOT}/resources/color-palette/hillshade_color_default.txt"
    "${OSMAND_ROOT}/resources/color-palette/slope_default.txt"
    "${OSMAND_ROOT}/resources/color-palette/height_altitude_default.txt"
)
set(weather_palettes weather_cloud.txt weather_temperature.txt weather_pressure.txt weather_wind.txt weather_precip.txt)
list(TRANSFORM weather_palettes PREPEND "${OSMAND_ROOT}/resources/color-palette/")

function(osmlin_add_common_resources target)
    qt_add_resources(${target} map_styles PREFIX "/styles" BASE "${map_styles_dir}" FILES ${map_styles})
    qt_add_resources(${target} poi_phrases PREFIX "/poi-phrases" BASE "${poi_phrase_dir}" FILES ${poi_phrase_files})
    qt_add_resources(${target} direction_sounds PREFIX "/direction-sounds"
        BASE "${direction_sounds_dir}" FILES ${direction_sounds})
    qt_add_resources(${target} profile_icons PREFIX "/profile-icons"
        BASE "${CMAKE_CURRENT_SOURCE_DIR}/profile-icons" FILES ${profile_icons})
    qt_add_resources(${target} poi_overlay_icons PREFIX "/poi-overlay-icons"
        BASE "${poi_overlay_icons_dir}" FILES ${poi_overlay_icons})
    qt_add_resources(${target} track_activities PREFIX "/tracks" BASE "${activities_dir}"
        FILES "${activities_dir}/activities.json")
    qt_add_resources(${target} terrain_palettes PREFIX "/terrain" BASE "${OSMAND_ROOT}/resources/color-palette"
        FILES ${terrain_palettes})
    qt_add_resources(${target} weather_palettes PREFIX "/weather" BASE "${OSMAND_ROOT}/resources/color-palette"
        FILES ${weather_palettes})
endfunction()

osmlin_add_common_resources(osmlin)
target_link_libraries(osmlin PRIVATE
    osmlin-map-catalog-reader
    osmlin-astronomy-engine
    KF6::ColorScheme
    Qt6::Quick Qt6::QuickControls2 Qt6::OpenGL Qt6::Concurrent Qt6::Network Qt6::Positioning Qt6::Sensors Qt6::Sql LibArchive::LibArchive
    Qt6::Bluetooth Qt6::DBus Qt6::Multimedia Qt6::TextToSpeech OsmAndCore_shared ZLIB::ZLIB
)
add_dependencies(osmlin OsmAndCore_ResourcesBundle_shared)
add_dependencies(osmlin osmlin-proj-data)
include(GNUInstallDirs)
install(TARGETS osmlin RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Runtime)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/osmlin COMPONENT Runtime)
install(FILES direction-sounds/waypoint-ding-ATTRIBUTION.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/osmlin COMPONENT Runtime)
install(FILES third_party/aosp-geomagnetic/LICENSE third_party/aosp-geomagnetic/NOTICE
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/osmlin/aosp-geomagnetic COMPONENT Runtime)
install(FILES osmlin.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT Runtime)
install(FILES osmlin.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps COMPONENT Runtime)
install(FILES osmlin-mime.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages COMPONENT Runtime)
install(FILES osmlin-live-updates.service osmlin-live-updates.timer
    DESTINATION lib/systemd/user COMPONENT Runtime)
install(FILES $<TARGET_FILE:OsmAndCore_shared> DESTINATION ${CMAKE_INSTALL_BINDIR}/core COMPONENT Runtime)
install(FILES $<TARGET_FILE:OsmAndCore_ResourcesBundle_shared> DESTINATION ${CMAKE_INSTALL_BINDIR}/resources COMPONENT Runtime)
install(FILES "${osmlin_proj_db}" DESTINATION ${CMAKE_INSTALL_BINDIR}/resources/proj COMPONENT Runtime)
set_target_properties(osmlin PROPERTIES INSTALL_RPATH "$ORIGIN/core")
target_compile_definitions(osmlin PRIVATE
    $<$<BOOL:${OSMLIN_USE_GLES}>:OSMLIN_USE_GLES>
    OSMLIN_RESOURCES_BUNDLE="/resources/$<TARGET_FILE_NAME:OsmAndCore_ResourcesBundle_shared>"
)

include(CTest)
if(BUILD_TESTING)
    function(add_qt_unit_test target test feature)
        add_executable(${target} ${ARGN})
        target_include_directories(${target} PRIVATE src)
        target_link_libraries(${target} PRIVATE Qt6::Core Qt6::Test)
        add_test(NAME ${test} COMMAND ${target})
        set_tests_properties(${test} PROPERTIES LABELS "unit;feature:${feature};qt-test")
    endfunction()
    add_executable(osmlin-geomagnetic-test
        tests/map/AndroidGeomagneticFieldTest.cpp src/map/AndroidGeomagneticField.cpp)
    add_test(NAME geomagnetic-model COMMAND osmlin-geomagnetic-test)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_qt_unit_test(osmlin-plugin-feed-test plugin-feed-mapping plugins
        tests/plugins/PluginFeedMappingTest.cpp src/plugins/PluginFeedMapping.cpp)
    add_qt_unit_test(osmlin-automatic-bearing-policy-test automatic-bearing-policy map
        tests/map/AutomaticBearingPolicyTest.cpp
        src/map/orientation/AutomaticBearingPolicy.cpp src/map/orientation/AutomaticBearingPolicy.h)
    add_executable(osmlin-unit-formatter-test
        tests/settings/UnitFormatterTest.cpp
        src/settings/UnitFormatter.cpp src/settings/UnitFormatter.h)
    target_include_directories(osmlin-unit-formatter-test PRIVATE src)
    target_link_libraries(osmlin-unit-formatter-test PRIVATE
        Qt6::Core Qt6::Qml Qt6::Test)
    add_test(NAME unit-formatter COMMAND osmlin-unit-formatter-test)
    set_tests_properties(unit-formatter PROPERTIES LABELS "unit;feature:settings;qt-test")
    add_executable(osmlin-launch-file-test tests/desktop/LaunchFileTest.cpp src/desktop/LaunchFile.h)
    target_include_directories(osmlin-launch-file-test PRIVATE src)
    target_link_libraries(osmlin-launch-file-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME launch-file COMMAND osmlin-launch-file-test)

    add_executable(osmlin-activation-lifetime-test tests/desktop/ActivationLifetimeTest.cpp
        src/desktop/DesktopActivation.cpp)
    target_include_directories(osmlin-activation-lifetime-test PRIVATE src)
    target_link_libraries(osmlin-activation-lifetime-test PRIVATE Qt6::Core Qt6::Network Qt6::Test)
    add_test(NAME activation-lifetime COMMAND osmlin-activation-lifetime-test)
    add_executable(osmlin-first-setup-test tests/desktop/FirstSetupTest.cpp src/desktop/DesktopActivation.cpp
        src/storage/StorageLocation.cpp src/storage/StorageLocation.h $<TARGET_OBJECTS:osmlin-storage-copy-test-object>)
    target_include_directories(osmlin-first-setup-test PRIVATE src)
    target_link_libraries(osmlin-first-setup-test PRIVATE Qt6::Core Qt6::Network Qt6::Concurrent Qt6::Qml Qt6::Test)
    add_test(NAME first-setup COMMAND osmlin-first-setup-test)
    set_tests_properties(first-setup PROPERTIES LABELS "unit;feature:desktop;qt-test")
    add_executable(osmlin-setup-selector-test tests/desktop/SetupSelectorTest.cpp src/desktop/DesktopActivation.cpp
        src/storage/StorageLocation.cpp $<TARGET_OBJECTS:osmlin-storage-copy-test-object>)
    target_include_directories(osmlin-setup-selector-test PRIVATE src)
    target_link_libraries(osmlin-setup-selector-test PRIVATE Qt6::Core Qt6::Network Qt6::Concurrent Qt6::Qml Qt6::Test)
    add_test(NAME setup-selector COMMAND osmlin-setup-selector-test)
    set_tests_properties(setup-selector PROPERTIES LABELS "unit;feature:desktop;qt-test")
    set_tests_properties(activation-lifetime PROPERTIES LABELS "unit;feature:desktop;qt-test")

    add_executable(osmlin-help-test ${help_test_sources} ${help_sources})
    target_include_directories(osmlin-help-test PRIVATE src)
    target_link_libraries(osmlin-help-test PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Test)
    add_test(NAME help-content COMMAND osmlin-help-test)


    find_program(OSMLIN_NODE_EXECUTABLE node REQUIRED)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_test(NAME core-harfbuzz-exports COMMAND Python3::Interpreter
            "${PROJECT_SOURCE_DIR}/tests/core/check_harfbuzz_exports.py"
            $<TARGET_FILE:OsmAndCore_shared>)
    endif()
    add_test(NAME flatpak-renderer COMMAND Python3::Interpreter
        "${PROJECT_SOURCE_DIR}/tests/desktop/flatpak_renderer_test.py")
    add_test(NAME help-catalog COMMAND "${OSMLIN_NODE_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/help/HelpCatalogTest.js")
    add_test(NAME focus-visibility COMMAND "${OSMLIN_NODE_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/qml/FocusVisibilityTest.js")
    add_test(NAME live-update-cli COMMAND Python3::Interpreter
        "${PROJECT_SOURCE_DIR}/tests/offline-maps/live_update_cli_fixture.py" $<TARGET_FILE:osmlin>)
    add_test(NAME startup-backup-recovery COMMAND Python3::Interpreter
        "${PROJECT_SOURCE_DIR}/tests/backup/startup_backup_recovery.py" $<TARGET_FILE:osmlin>)
    add_test(NAME test-runner-runtime COMMAND Python3::Interpreter -B
        "${PROJECT_SOURCE_DIR}/tests/test_runner_runtime.py")
    add_test(NAME source-size-checker COMMAND Python3::Interpreter -B
        "${PROJECT_SOURCE_DIR}/scripts/test-size.py")
    add_test(NAME desktop-activation COMMAND bash "${PROJECT_SOURCE_DIR}/scripts/test-headless.sh"
        "${CMAKE_CURRENT_BINARY_DIR}" --executable $<TARGET_FILE:Python3::Interpreter>
        "${PROJECT_SOURCE_DIR}/tests/desktop_activation.py" $<TARGET_FILE:osmlin>)
    set_tests_properties(live-update-cli startup-backup-recovery PROPERTIES TIMEOUT 150)
    set_tests_properties(desktop-activation PROPERTIES TIMEOUT 150 LABELS "process;feature:desktop;wayland")

    add_executable(osmlin-poi-filter-test tests/search/filters/PoiFilterRulesTest.cpp
        src/search/filters/PoiCatalog.cpp
        src/search/filters/PoiFilterRules.cpp)
    target_include_directories(osmlin-poi-filter-test PRIVATE src)
    target_link_libraries(osmlin-poi-filter-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME poi-filter-rules COMMAND osmlin-poi-filter-test)
    set_tests_properties(poi-filter-rules PROPERTIES LABELS "unit;feature:search;qt-test")

    add_executable(osmlin-plugin-poi-filter-test tests/search/filters/PluginPoiFiltersTest.cpp
        src/search/filters/PluginPoiFilters.cpp
        src/search/filters/PoiFilterRules.cpp)
    target_include_directories(osmlin-plugin-poi-filter-test PRIVATE src)
    target_link_libraries(osmlin-plugin-poi-filter-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME plugin-poi-filters COMMAND osmlin-plugin-poi-filter-test)
    set_tests_properties(plugin-poi-filters PROPERTIES LABELS "unit;feature:search;qt-test")

    add_executable(osmlin-weather-contours-test tests/weather/WeatherContoursTest.cpp
        src/weather/WeatherContours.cpp)
    target_include_directories(osmlin-weather-contours-test PRIVATE src)
    target_link_libraries(osmlin-weather-contours-test PRIVATE Qt6::Qml Qt6::Test OsmAndCore_shared)
    add_test(NAME weather-contours COMMAND osmlin-weather-contours-test)
    set_tests_properties(weather-contours PROPERTIES LABELS "unit;feature:weather;qt-test")

    add_qt_unit_test(osmlin-terrain-palette-test terrain-palette-files map
        tests/map/TerrainPaletteFilesTest.cpp src/map/TerrainPaletteFiles.cpp)

    add_executable(osmlin-imagery-tile-test
        tests/imagery/StreetImageryTileTest.cpp
        tests/imagery/StreetImageryTileFixtures.cpp
        src/imagery/StreetImageryTile.cpp
        "${OSMAND_ROOT}/core-legacy/native/src/proto/vector_tile.pb.cc")
    target_include_directories(osmlin-imagery-tile-test PRIVATE src tests
        "${OSMAND_ROOT}/core-legacy/native/src")
    target_link_libraries(osmlin-imagery-tile-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test protobuf_static)
    add_test(NAME imagery-tile COMMAND osmlin-imagery-tile-test)
    set_tests_properties(imagery-tile PROPERTIES LABELS "unit;feature:imagery;qt-test")


    add_executable(osmlin-coordinate-search-test
        tests/search/CoordinateSearchTest.cpp
        src/routing/presentation/DirectionsPdfExport.cpp
        ${osmlin_shared_headers}
        $<TARGET_OBJECTS:osmlin-shared-objects>
    )
    target_include_directories(osmlin-coordinate-search-test PRIVATE src)
    target_link_libraries(osmlin-coordinate-search-test PRIVATE
        osmlin-elevation-analysis
        osmlin-map-catalog-reader
        osmlin-astronomy-engine
        Qt6::Quick Qt6::QuickControls2 Qt6::OpenGL Qt6::Concurrent Qt6::Network Qt6::Positioning
        Qt6::Sensors Qt6::Sql Qt6::Bluetooth Qt6::DBus Qt6::Multimedia Qt6::TextToSpeech
        Qt6::Test LibArchive::LibArchive OsmAndCore_shared ZLIB::ZLIB)
    target_link_libraries(osmlin-coordinate-search-test PRIVATE osmlin-coordinate-rules)
    add_test(NAME coordinate-search COMMAND osmlin-coordinate-search-test)

    qt_add_executable(osmlin-coordinate-query-rules-test
        tests/search/CoordinateQueryRulesTest.cpp)
    target_link_libraries(osmlin-coordinate-query-rules-test PRIVATE
        Qt6::Test osmlin-coordinate-rules)
    add_test(NAME coordinate-query-rules COMMAND osmlin-coordinate-query-rules-test)
    set_tests_properties(coordinate-query-rules PROPERTIES LABELS "unit;feature:search;qt-test")

    add_executable(osmlin-route-info-test tests/tracks/RouteInfoClassifierTest.cpp
        src/tracks/route-info/RouteInfoClassifier.cpp src/tracks/route-info/RouteInfoClassifier.h
        src/tracks/route-info/RouteInfoRangeLookup.h
        src/tracks/route-info/RouteInfoSegments.cpp src/tracks/route-info/RouteInfoSegments.h)
    target_include_directories(osmlin-route-info-test PRIVATE src)
    target_link_libraries(osmlin-route-info-test PRIVATE Qt6::Test OsmAndCore_shared)
    target_compile_definitions(osmlin-route-info-test PRIVATE
        OSMLIN_TEST_DEFAULT_STYLE="${OSMAND_ROOT}/resources/rendering_styles/default.render.xml"
        OSMLIN_RESOURCES_BUNDLE="/resources/$<TARGET_FILE_NAME:OsmAndCore_ResourcesBundle_shared>")
    add_dependencies(osmlin-route-info-test OsmAndCore_ResourcesBundle_shared)
    add_test(NAME route-info-classifier COMMAND osmlin-route-info-test)
    set_tests_properties(route-info-classifier PROPERTIES LABELS "unit;feature:tracks;qt-test")

    add_executable(osmlin-route-line-style-test tests/routing/RouteLineStyleTest.cpp
        src/routing/rendering/RouteLineStyle.cpp)
    target_include_directories(osmlin-route-line-style-test PRIVATE src)
    target_link_libraries(osmlin-route-line-style-test PRIVATE Qt6::Test Qt6::Positioning OsmAndCore_shared)
    target_compile_definitions(osmlin-route-line-style-test PRIVATE
        OSMLIN_RESOURCES_BUNDLE="/resources/$<TARGET_FILE_NAME:OsmAndCore_ResourcesBundle_shared>")
    add_dependencies(osmlin-route-line-style-test OsmAndCore_ResourcesBundle_shared)
    add_test(NAME route-line-style COMMAND osmlin-route-line-style-test)
    set_tests_properties(route-line-style PROPERTIES LABELS "unit;feature:routing;qt-test")

    add_executable(osmlin-directions-pdf-export-test tests/routing/DirectionsPdfExportTest.cpp
        src/routing/presentation/DirectionsPdfExport.cpp)
    target_include_directories(osmlin-directions-pdf-export-test PRIVATE src)
    target_link_libraries(osmlin-directions-pdf-export-test PRIVATE Qt6::Gui Qt6::Test)
    add_test(NAME directions-pdf-export COMMAND osmlin-directions-pdf-export-test)
    set_tests_properties(directions-pdf-export PROPERTIES
        LABELS "unit;feature:routing;qt-test" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(osmlin-gps-observation-test tests/routing/GpsObservationTest.cpp
        src/routing/gps/GpsObservation.cpp)
    target_include_directories(osmlin-gps-observation-test PRIVATE src)
    target_link_libraries(osmlin-gps-observation-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test)
    add_test(NAME gps-observation COMMAND osmlin-gps-observation-test)
    set_tests_properties(gps-observation PROPERTIES LABELS "unit;feature:routing;qt-test")

    add_executable(osmlin-search-origin-sessions-test tests/search/SearchOriginSessionsTest.cpp
        src/search/origin/SearchOriginSessions.cpp src/search/origin/SearchOriginSessions.h)
    target_include_directories(osmlin-search-origin-sessions-test PRIVATE src)
    target_link_libraries(osmlin-search-origin-sessions-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME search-origin-sessions COMMAND osmlin-search-origin-sessions-test)
    set_tests_properties(search-origin-sessions PROPERTIES LABELS "unit;feature:search;qt-test")

    add_executable(osmlin-reroute-lifecycle-test tests/routing/RerouteLifecycleTest.cpp
        src/routing/native/NativeProcess.cpp
        src/routing/calculation/RerouteLifecycle.cpp
        src/routing/calculation/RerouteDirectionPolicy.cpp
        src/routing/calculation/RouteCalculationScheduler.cpp
        src/routing/calculation/RouteCalculationScheduler.h)
    target_include_directories(osmlin-reroute-lifecycle-test PRIVATE src)
    target_link_libraries(osmlin-reroute-lifecycle-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test)
    add_test(NAME reroute-lifecycle COMMAND osmlin-reroute-lifecycle-test)
    set_tests_properties(reroute-lifecycle PROPERTIES LABELS "unit;feature:routing;qt-test")

    add_executable(osmlin-navigation-display-test tests/routing/NavigationDisplayPreferencesTest.cpp
        src/routing/options/NavigationDisplayPreferences.cpp)
    target_include_directories(osmlin-navigation-display-test PRIVATE src)
    target_link_libraries(osmlin-navigation-display-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME navigation-display-preferences COMMAND osmlin-navigation-display-test)
    set_tests_properties(navigation-display-preferences PROPERTIES LABELS "unit;feature:routing;qt-test")

    add_executable(osmlin-track-slope-test tests/tracks/AndroidSlopeReferenceTest.cpp
        src/tracks/TrackSlope.cpp src/tracks/TrackSlope.h)
    target_include_directories(osmlin-track-slope-test PRIVATE src)
    target_link_libraries(osmlin-track-slope-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME track-slope COMMAND osmlin-track-slope-test)
    set_tests_properties(track-slope PROPERTIES LABELS "unit;feature:tracks;qt-test")

    add_executable(osmlin-elevation-analysis-test
        tests/tracks/ElevationAnalysisTest.cpp
        src/tracks/analysis/ElevationAnalysis.h)
    target_include_directories(osmlin-elevation-analysis-test PRIVATE src)
    target_link_libraries(osmlin-elevation-analysis-test PRIVATE
        Qt6::Core Qt6::Test osmlin-elevation-analysis)
    add_test(NAME elevation-analysis COMMAND osmlin-elevation-analysis-test)
    set_tests_properties(elevation-analysis PROPERTIES LABELS "unit;feature:tracks;qt-test")

    add_executable(osmlin-track-3d-policy-test tests/tracks/Track3DPolicyTest.cpp src/map/Track3DPolicy.h)
    add_executable(osmlin-track-render-appearance-test tests/tracks/TrackRenderAppearanceTest.cpp
        src/tracks/rendering/TrackRenderAppearance.cpp)
    target_include_directories(osmlin-track-render-appearance-test PRIVATE src)
    target_link_libraries(osmlin-track-render-appearance-test PRIVATE
        Qt6::Test Qt6::Positioning Qt6::Qml Qt6::Concurrent OsmAndCore_shared)
    add_test(NAME track-render-appearance COMMAND osmlin-track-render-appearance-test)
    set_tests_properties(track-render-appearance PROPERTIES LABELS "unit;feature:tracks;qt-test")
    target_include_directories(osmlin-track-3d-policy-test PRIVATE src)
    target_link_libraries(osmlin-track-3d-policy-test PRIVATE Qt6::Test Qt6::Positioning Qt6::Qml Qt6::Concurrent)
    add_test(NAME track-3d-policy COMMAND osmlin-track-3d-policy-test)
    set_tests_properties(track-3d-policy PROPERTIES LABELS "unit;feature:tracks;qt-test")

    add_executable(osmlin-track-smart-filters-test
        tests/tracks/SmartTrackFiltersTest.cpp
        src/tracks/filter/SmartTrackFolders.cpp src/tracks/filter/SmartTrackFolders.h
        src/tracks/filter/AndroidTrackFilters.cpp src/tracks/filter/TrackFilters.cpp
        src/tracks/grouping/TrackOrganizationPolicy.cpp)
    target_include_directories(osmlin-track-smart-filters-test PRIVATE src)
    target_link_libraries(osmlin-track-smart-filters-test PRIVATE Qt6::Core Qt6::Test Qt6::Positioning Qt6::Qml)
    set_target_properties(osmlin-track-smart-filters-test PROPERTIES AUTOMOC ON)
    add_test(NAME track-smart-filters COMMAND osmlin-track-smart-filters-test)
    set_tests_properties(track-smart-filters PROPERTIES LABELS "unit;feature:tracks;qt-test")

    add_qt_unit_test(osmlin-two-finger-gesture-policy-test two-finger-gesture-policy map
        tests/map/TwoFingerGesturePolicyTest.cpp src/map/gestures/TwoFingerGesturePolicy.h)
    add_qt_unit_test(osmlin-double-tap-zoom-policy-test double-tap-zoom-policy map
        tests/map/DoubleTapZoomPolicyTest.cpp src/map/gestures/DoubleTapZoomPolicy.h)
    add_qt_unit_test(osmlin-frame-rate-monitor-test frame-rate-monitor map
        tests/map/FrameRateMonitorTest.cpp src/map/render-support/FrameRateMonitor.cpp
        src/map/render-support/FrameRateMonitor.h)

    add_qt_unit_test(osmlin-pinch-activation-policy-test pinch-activation-policy map
        tests/map/PinchActivationPolicyTest.cpp src/map/gestures/PinchActivationPolicy.h)
    add_qt_unit_test(osmlin-pending-reveal-test pending-reveal map
        tests/map/PendingRevealTest.cpp src/map/render-support/PendingReveal.h)
    target_link_libraries(osmlin-pending-reveal-test PRIVATE Qt6::Positioning)

    add_qt_unit_test(osmlin-map-tap-ruler-test map-tap-ruler map
        tests/map/MapTapRulerTest.cpp src/map/ruler/MapTapRuler.cpp src/map/ruler/MapTapRuler.h
        src/map/ruler/RulerDisplay.h)

    add_executable(osmlin-viewport-bounds-test tests/map/ViewportBoundsTest.cpp src/map/viewport/ViewportBounds.h)
    target_include_directories(osmlin-viewport-bounds-test PRIVATE src)
    target_link_libraries(osmlin-viewport-bounds-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test)
    add_test(NAME viewport-bounds COMMAND osmlin-viewport-bounds-test)
    set_tests_properties(viewport-bounds PROPERTIES LABELS "unit;feature:map;qt-test")

    add_executable(osmlin-viewport-publication-test
        tests/map/ViewportPublicationTest.cpp src/map/viewport/ViewportPublication.h
        src/map/viewport/ViewportBounds.h)
    target_include_directories(osmlin-viewport-publication-test PRIVATE src)
    target_link_libraries(osmlin-viewport-publication-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test)
    add_test(NAME viewport-publication COMMAND osmlin-viewport-publication-test)
    set_tests_properties(viewport-publication PROPERTIES LABELS "unit;feature:map;qt-test")

    add_library(osmlin-storage-copy-test-object OBJECT src/storage/StorageCopy.cpp)
    target_include_directories(osmlin-storage-copy-test-object PRIVATE src)
    target_link_libraries(osmlin-storage-copy-test-object PRIVATE Qt6::Core)
    set_target_properties(osmlin-storage-copy-test-object PROPERTIES AUTOMOC OFF)

    add_executable(osmlin-storage-copy-test
        tests/storage/StorageCopyTest.cpp
        $<TARGET_OBJECTS:osmlin-storage-copy-test-object>)
    target_include_directories(osmlin-storage-copy-test PRIVATE src)
    target_link_libraries(osmlin-storage-copy-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME storage-copy COMMAND osmlin-storage-copy-test)

    add_executable(osmlin-storage-location-test tests/storage/StorageLocationTest.cpp
        tests/storage/StorageLocationTest.h tests/storage/StorageReconnectTests.cpp
        src/storage/StorageLocation.cpp src/storage/StorageLocation.h
        $<TARGET_OBJECTS:osmlin-storage-copy-test-object>)
    target_include_directories(osmlin-storage-location-test PRIVATE src)
    target_compile_definitions(osmlin-storage-location-test PRIVATE OSMLIN_STORAGE_TEST_BARRIER)
    target_link_libraries(osmlin-storage-location-test PRIVATE Qt6::Core Qt6::Concurrent Qt6::Qml Qt6::Test)
    add_test(NAME storage-location COMMAND osmlin-storage-location-test)
    add_executable(osmlin-storage-migration-ui-test tests/storage/StorageMigrationUiTest.cpp
        src/storage/StorageLocation.cpp src/storage/StorageLocation.h
        $<TARGET_OBJECTS:osmlin-storage-copy-test-object>)
    target_include_directories(osmlin-storage-migration-ui-test PRIVATE src)
    target_compile_definitions(osmlin-storage-migration-ui-test PRIVATE
        STORAGE_MIGRATION_QML="${CMAKE_CURRENT_SOURCE_DIR}/qml/storage/StorageMigrationWindow.qml")
    target_link_libraries(osmlin-storage-migration-ui-test PRIVATE
        Qt6::Core Qt6::Concurrent Qt6::Qml Qt6::Quick Qt6::Test)
    add_test(NAME storage-migration-ui COMMAND osmlin-storage-migration-ui-test)
    set_tests_properties(storage-migration-ui PROPERTIES LABELS "gui;feature:storage;qt-test")

    qt_add_executable(osmlin-localization-test tests/settings/LocalizationTests.cpp)
    target_include_directories(osmlin-localization-test PRIVATE src)
    target_link_libraries(osmlin-localization-test PRIVATE Qt6::Core Qt6::Gui Qt6::Qml)
    add_dependencies(osmlin-localization-test osmlin_lrelease)
    foreach(locale fr_FR de_DE ar_EG)
        add_test(NAME localization-${locale} COMMAND osmlin-localization-test ${locale} ${CMAKE_CURRENT_BINARY_DIR})
        set_tests_properties(localization-${locale} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()
    add_executable(osmlin-background-notifications-test tests/desktop/BackgroundNotificationsTest.cpp
        src/desktop/BackgroundNotifications.cpp src/desktop/BackgroundNotifications.h)
    target_include_directories(osmlin-background-notifications-test PRIVATE src)
    target_link_libraries(osmlin-background-notifications-test PRIVATE Qt6::Core Qt6::DBus Qt6::Test)
    add_test(NAME background-notifications COMMAND dbus-run-session -- $<TARGET_FILE:osmlin-background-notifications-test>)
    add_executable(osmlin-phone-palette-test tests/desktop/PhonePaletteTest.cpp src/desktop/PhonePalette.h)
    target_include_directories(osmlin-phone-palette-test PRIVATE src)
    target_link_libraries(osmlin-phone-palette-test PRIVATE Qt6::Gui Qt6::DBus Qt6::QuickControls2 Qt6::Test KF6::ColorScheme)
    add_test(NAME phone-palette COMMAND osmlin-phone-palette-test)
    set_tests_properties(phone-palette PROPERTIES
        LABELS "unit;feature:desktop;qt-test" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    add_executable(osmlin-ais-test tests/marine/AisDecoderTest.cpp src/marine/AisDecoder.cpp)
    target_include_directories(osmlin-ais-test PRIVATE src)
    target_link_libraries(osmlin-ais-test PRIVATE Qt6::Test)
    add_test(NAME ais-decoder COMMAND osmlin-ais-test)
    add_executable(osmlin-route-progress-contract-test
        tests/routing/RouteProgressContractTest.cpp
        src/routing/RouteProgress.cpp src/routing/RouteProgress.h src/routing/progress/RouteProgressSession.h src/routing/RouteProjection.h
        src/routing/progress/IntermediateDirections.cpp src/routing/RouteProvider.h
        src/routing/RouteAlarm.h)
    target_include_directories(osmlin-route-progress-contract-test PRIVATE src)
    target_link_libraries(osmlin-route-progress-contract-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test)
    add_test(NAME route-progress-contract COMMAND osmlin-route-progress-contract-test)
    set_tests_properties(route-progress-contract PROPERTIES LABELS "qt-test;feature:routing")
    add_executable(osmlin-route-movement-direction-test
        tests/routing/RouteMovementDirectionTest.cpp
        src/routing/calculation/RerouteDirectionPolicy.cpp src/routing/calculation/RerouteDirectionPolicy.h
        src/routing/RouteProjection.h src/routing/RouteProvider.h src/routing/RouteAlarm.h)
    target_include_directories(osmlin-route-movement-direction-test PRIVATE src)
    target_link_libraries(osmlin-route-movement-direction-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test)
    add_test(NAME route-movement-direction COMMAND osmlin-route-movement-direction-test)
    set_tests_properties(route-movement-direction PROPERTIES LABELS "qt-test;feature:routing")
    add_executable(osmlin-route-display-position-policy-test
        tests/routing/RouteDisplayPositionPolicyTest.cpp
        src/routing/presentation/RouteDisplayPositionPolicy.cpp src/routing/presentation/RouteDisplayPositionPolicy.h
        src/routing/RouteProjection.h src/routing/RouteProvider.h src/routing/RouteAlarm.h)
    target_include_directories(osmlin-route-display-position-policy-test PRIVATE src)
    target_link_libraries(osmlin-route-display-position-policy-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test)
    add_test(NAME route-display-position-policy COMMAND osmlin-route-display-position-policy-test)
    set_tests_properties(route-display-position-policy PROPERTIES LABELS "qt-test;feature:routing")
    add_executable(osmlin-simulation-speed-policy-test
        tests/routing/SimulationSpeedPolicyTest.cpp
        src/routing/calculation/SimulationSpeedPolicy.cpp src/routing/calculation/SimulationSpeedPolicy.h
        src/routing/RouteProvider.h src/routing/RouteAlarm.h)
    target_include_directories(osmlin-simulation-speed-policy-test PRIVATE src)
    target_link_libraries(osmlin-simulation-speed-policy-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test)
    add_test(NAME simulation-speed-policy COMMAND osmlin-simulation-speed-policy-test)
    set_tests_properties(simulation-speed-policy PROPERTIES LABELS "qt-test;feature:routing")
    add_executable(osmlin-map-location-device-contract-test
        tests/mapview/location/MapLocationDeviceContractTests.cpp
        tests/mapview/location/TestPositionSource.cpp
        tests/mapview/location/TestPositionSource.h
        src/location/MapLocation.cpp src/location/MapLocation.h
        src/map/AndroidGeomagneticField.cpp src/map/AndroidGeomagneticField.h)
    target_include_directories(osmlin-map-location-device-contract-test PRIVATE src)
    target_link_libraries(osmlin-map-location-device-contract-test PRIVATE
        Qt6::Core Qt6::Positioning Qt6::Qml Qt6::Test)
    add_test(NAME map-location-device-contract COMMAND osmlin-map-location-device-contract-test)
    set_tests_properties(map-location-device-contract PROPERTIES LABELS "qt-test;feature:location")
    add_executable(osmlin-osm-notes-model-test
        tests/editing/OsmNotesModelTests.cpp
        tests/editing/NotesServer.h
        src/editing/OsmAccount.cpp src/editing/OsmAccount.h
        src/editing/OsmNotes.cpp src/editing/OsmNotes.h)
    target_include_directories(osmlin-osm-notes-model-test PRIVATE src tests)
    target_link_libraries(osmlin-osm-notes-model-test PRIVATE
        Qt6::Core Qt6::Network Qt6::Positioning Qt6::Qml Qt6::Test)
    add_test(NAME osm-notes-model COMMAND osmlin-osm-notes-model-test)
    set_tests_properties(osm-notes-model PROPERTIES LABELS "qt-test;feature:editing")
    add_executable(osmlin-route-alarm-test tests/routing/RouteAlarmTest.cpp src/routing/RouteAlarm.cpp)
    target_include_directories(osmlin-route-alarm-test PRIVATE src)
    target_link_libraries(osmlin-route-alarm-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test)
    add_test(NAME route-alarm COMMAND osmlin-route-alarm-test)
    add_qt_unit_test(osmlin-track-following-state-test track-following-state routing
        tests/routing/TrackFollowingStateTest.cpp
        src/routing/provider/TrackFollowingState.cpp src/routing/provider/TrackApproachState.cpp)
    target_link_libraries(osmlin-track-following-state-test PRIVATE Qt6::Positioning OsmAndCore_shared)
    add_executable(osmlin-point-cue-player-test tests/routing/PointCuePlayerTest.cpp)
    target_include_directories(osmlin-point-cue-player-test PRIVATE src)
    target_link_libraries(osmlin-point-cue-player-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME point-cue-player COMMAND osmlin-point-cue-player-test)
    set_tests_properties(point-cue-player PROPERTIES LABELS "qt-test;feature:routing")
    add_executable(osmlin-route-simulation-test
        tests/routing/RouteSimulationTest.cpp src/routing/RouteSimulation.cpp)
    target_include_directories(osmlin-route-simulation-test PRIVATE src)
    target_link_libraries(osmlin-route-simulation-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test)
    add_test(NAME route-simulation COMMAND osmlin-route-simulation-test)
    add_executable(osmlin-route-stop-order-test
        tests/routing/RouteStopOrderTest.cpp src/routing/ordering/RouteStopOrder.cpp src/routing/ordering/RouteStopOrder.h
        src/routing/stop-edit/StopEditTransaction.cpp src/routing/stop-edit/StopEditTransaction.h
        src/routing/stop-edit/RouteTargets.cpp src/routing/stop-edit/RouteTargets.h
        src/routing/quick-actions/RouteQuickAction.cpp src/routing/quick-actions/RouteQuickAction.h)
    target_include_directories(osmlin-route-stop-order-test PRIVATE src)
    target_link_libraries(osmlin-route-stop-order-test PRIVATE Qt6::Core Qt6::Positioning Qt6::Test OsmAndCore_shared)
    add_test(NAME route-stop-order COMMAND osmlin-route-stop-order-test)
    add_executable(osmlin-ais-receiver-test
        tests/marine/AisReceiverTest.cpp
        src/marine/AisReceiver.cpp src/marine/AisReceiver.h
        src/marine/AisDecoder.cpp src/marine/AisDecoder.h
    )
    target_include_directories(osmlin-ais-receiver-test PRIVATE src)
    target_link_libraries(osmlin-ais-receiver-test PRIVATE Qt6::Core Qt6::Network Qt6::Qml Qt6::Test)
    add_test(NAME ais-receiver COMMAND osmlin-ais-receiver-test)
    add_executable(osmlin-map-test
        src/routing/presentation/DirectionsPdfExport.cpp
        src/desktop/PhonePalette.h
        tests/MapViewTest.cpp
        tests/MapViewTest.h
        tests/mapview/map/scenarios/MapScenariosTest.h
        tests/mapview/search/header/StartupSearchScenariosTest.h
        tests/mapview/TestSupport.cpp
        tests/mapview/TestSupport.h
        tests/mapview/location/TestPositionSource.cpp
        tests/mapview/CheckedTouch.h
        tests/mapview/FramePresentation.h
        tests/mapview/backup/cloud/CloudGpxRestoreTests.cpp
        tests/mapview/backup/CloudBackupTests.cpp
        tests/mapview/backup/cloud/CloudPreferenceTests.cpp
        tests/mapview/backup/cloud/CloudConflictRecoveryTests.cpp
        tests/mapview/backup/cloud/CloudSearchHistoryBackupTests.cpp
        tests/mapview/backup/cloud/CloudConflictPreparationTests.cpp
        tests/mapview/backup/cloud/CloudChoiceReentryTests.cpp
        tests/mapview/backup/cloud/CloudReconciliationTest.h
        tests/mapview/backup/cloud/CloudReconciliationTest.cpp
        tests/mapview/backup/navigation/CloudNavigationHistoryTests.cpp
        tests/mapview/backup/navigation/CloudNavigationHistoryTest.h
        tests/mapview/backup/CloudSyncSchedulingTests.cpp
        tests/mapview/backup/CloudBackupTestSupport.cpp
        tests/mapview/backup/CloudBackupTestSupport.h
        tests/mapview/backup/cloud/CloudTrashTests.cpp
        tests/mapview/backup/CloudInventoryTests.cpp
        tests/mapview/backup/CloudUploadRetryTests.cpp
        tests/mapview/backup/CloudAccountTests.cpp
        tests/mapview/backup/CloudTouch.cpp
        tests/mapview/backup/CloudSidecarTests.cpp
        tests/mapview/backup/CloudServer.h
        tests/mapview/backup/history/HistoryImportTests.cpp
        tests/mapview/backup/history/NavigationAddressTest.h
        tests/mapview/backup/manifest/FavoriteRestoreTest.h
        tests/mapview/backup/manifest/ResourceRestoreTest.h
        tests/mapview/backup/history/HistoryImportTest.h
        tests/mapview/backup/ProfileArchiveGuiTest.h
        tests/mapview/places/FavoritesTests.cpp
        tests/mapview/places/parking/ParkingTests.cpp
        tests/mapview/places/favorite-groups/FavoriteGroupAppearanceFocusTests.cpp
        tests/mapview/places/favorites/FavoritesSearchTouchTests.cpp
        tests/mapview/places/FavoriteMapWorkflowTests.cpp
        tests/mapview/places/FavoriteGroupTransactionTests.cpp
        tests/mapview/places/FavoriteAppearanceTest.h
        tests/mapview/places/SavedPlaceSelectionTest.h
        tests/mapview/search/SearchLinkTest.h
        tests/mapview/search/lifecycle/SearchReplacementTest.h
        tests/mapview/places/FavoriteAppearanceTests.cpp
        tests/mapview/places/MapMarkerTest.h
        tests/mapview/routing/GuidanceTests.cpp
        tests/mapview/routing/guidance/ResumePublicationTests.cpp
        tests/mapview/routing/speech/VoiceGuidanceTests.cpp
        tests/mapview/routing/guidance/TrackReversalTests.cpp
        tests/mapview/routing/guidance/TrackGuidanceTests.cpp
        tests/mapview/routing/guidance/TrackSelectionDiagnosticTests.cpp
        tests/mapview/routing/simulation/PausedRetargetTests.cpp
        tests/mapview/routing/simulation/SimulationTests.cpp
        tests/mapview/routing/calculation/CalculationSchedulingTests.cpp
        tests/mapview/routing/calculation/ArrivalSchedulingTests.cpp
        tests/mapview/routing/calculation/RouteShutdownTests.cpp
        tests/mapview/routing/guidance/ArrivalTouchTests.cpp
        tests/mapview/routing/speech/SpeedWarningTests.cpp
        tests/mapview/routing/speech/AnnouncementTimingTests.cpp
        tests/mapview/routing/speech/SpokenManeuverTests.cpp
        tests/mapview/routing/speech/SpeechArrivalExamples.cpp
        tests/mapview/routing/speech/SpeechTurnExamples.cpp
        tests/mapview/routing/speech/SpokenManeuverTest.h
        tests/mapview/routing/TurnLaneTests.cpp
        tests/mapview/routing/RoadSpeedTests.cpp
        tests/mapview/routing/recovery/ArrivalRollbackTests.cpp
        tests/mapview/routing/recovery/NavigationPersistenceTests.cpp
        tests/mapview/routing/recovery/TrackNavigationRestoreTests.cpp
        tests/mapview/routing/recovery/NavigationResetTests.cpp
        tests/mapview/routing/recovery/RecoveryInterruptionTests.cpp
        tests/mapview/routing/recovery/RecoveryReplanTests.cpp
        tests/mapview/routing/recovery/RecoverySessionTests.cpp
        tests/mapview/routing/GpsWarningTests.cpp
        tests/mapview/routing/TrackTargetTest.h
        tests/mapview/routing/OnlineEngineTest.h
        tests/mapview/routing/planning/RoutePlannerPublicationTest.h
        tests/mapview/tracks/TrackChartTest.h
        tests/mapview/tracks/appearance/TrackRouteInfoTest.h
        tests/mapview/routing/planning/TrackFallbackTests.cpp
        tests/mapview/routing/TrackTargetTests.cpp
        tests/mapview/routing/GpxExportTests.cpp
        tests/mapview/help/HelpBrowserTests.cpp
        tests/mapview/help/HelpTests.cpp
        tests/mapview/help/WideMenuTouchTests.cpp
        tests/mapview/help/HelpTest.h
        tests/mapview/routing/RoutePlacesTests.cpp
        tests/mapview/routing/places/FollowedTrackWaypointsTests.cpp
        tests/mapview/routing/places/RoutePlaceMatchingTests.cpp
        tests/mapview/routing/places/WaypointDismissalTests.cpp
        tests/mapview/routing/places/RoutePlacesTestSupport.h
        tests/mapview/routing/places/RouteWaypointAnnouncementTests.cpp
        tests/mapview/routing/places/RouteProximityTest.h
        tests/mapview/routing/places/RoutePoiSearchLifetimeTest.h
        tests/mapview/routing/places/RoutePoiSearchLifetimeTests.cpp
        tests/mapview/routing/places/RoutePlacesReentryTests.cpp
        tests/mapview/routing/RouteAlarmProfileTests.cpp
        tests/mapview/location/LocationTests.cpp
        tests/mapview/location/LocationFollowTests.cpp
        tests/mapview/location/SimulatedFixReentryTests.cpp
        tests/mapview/location/LocationWidgetTests.cpp
        tests/mapview/location/LocationTest.h
        tests/mapview/map/MapAppearanceTests.cpp
        tests/mapview/map/terrain/MapTerrainAppearanceTests.cpp
        tests/mapview/map/CoordinateGridTests.cpp
        tests/mapview/map/ExternalMapStyleTests.cpp
        tests/mapview/map/TerrainGeoTiffTests.cpp
        tests/mapview/map/MapDistanceControlsTests.cpp
        tests/mapview/map/AppearancePortalTests.cpp
        tests/mapview/map/MockAppearancePortal.h
        tests/mapview/map/MapLanguageTests.cpp
        tests/mapview/routing/RouteLayerTests.cpp
        tests/mapview/map/MapRenderAttributeTests.cpp
        tests/mapview/map/MapBasicsTests.cpp
        tests/mapview/map/scenarios/MapControlGestureTests.cpp
        tests/mapview/map/MapChromeTest.h
        tests/mapview/map/MapChromeTests.cpp
        tests/mapview/places/MapMarkerHistoryTests.cpp
        tests/mapview/places/MapMarkerTests.cpp
        tests/mapview/places/MapMarkerRouteRetryTests.cpp
        tests/mapview/places/MarkerRouteFixture.h
        tests/mapview/places/WaypointGroupFixture.h
        tests/mapview/places/MarkerJournalTests.cpp
        tests/mapview/places/PlaceSelectionOrderTests.cpp
        tests/mapview/places/MapMarkerTouchTests.cpp
        tests/mapview/places/MapMarkerOrderTests.cpp
        tests/mapview/places/MapMarkerWidgetTests.cpp
        tests/mapview/places/MapMarkerLifetimeTests.cpp
        tests/mapview/places/FavoritePinTests.cpp
        tests/mapview/routing/measurement/MeasurementGpxTests.cpp
        tests/mapview/routing/measurement/MeasurementRouteEditingTests.cpp
        tests/mapview/routing/measurement/MeasurementRoutingGeometryTests.cpp
        tests/mapview/routing/measurement/EmbeddedRouteChecks.cpp
        tests/mapview/routing/measurement/MeasureRouteTests.cpp
        tests/mapview/routing/measurement/MeasurementRouteChecks.cpp
        tests/mapview/routing/measurement/MeasurementUntimedEditingTests.cpp
        tests/mapview/routing/measurement/MeasurementSaveTests.cpp
        tests/mapview/routing/measurement/MeasurementSegmentTest.h
        tests/mapview/routing/measurement/MeasurementSegmentTests.cpp
        tests/mapview/routing/measurement/MeasurementCancellationTests.cpp
        tests/mapview/routing/measurement/MeasurementEditTouchTests.cpp
        tests/mapview/routing/measurement/MeasurementModelTests.cpp
        tests/mapview/routing/measurement/MeasurementProviderTests.cpp
        tests/mapview/media/MediaNotesTest.h
        src/desktop/DesktopActivation.cpp
        tests/mapview/media/MediaNotesTests.cpp
        tests/mapview/media/MediaCaptureStorageTests.cpp
        tests/mapview/media/MediaLibraryInteractionTests.cpp
        tests/mapview/media/MediaNotesLifecycleTests.cpp
        tests/mapview/media/MediaNotesDurationTests.cpp
        tests/mapview/media/MediaMapTests.cpp
        tests/mapview/media/MediaTestSupport.h
        tests/mapview/media/PlaceActionsTouchTests.cpp
        tests/mapview/imagery/StreetImageryTest.h
        tests/mapview/imagery/PanoramaxTests.cpp
        tests/mapview/imagery/PanoramaxDateFilterTests.cpp
        tests/mapview/imagery/MapillaryTests.cpp
        tests/mapview/imagery/SharedImageryTests.cpp
        tests/imagery/StreetImageryTileFixtures.cpp
        tests/mapview/routing/NavigationInfoTests.cpp
        tests/mapview/routing/progress/RouteProgressTests.cpp
        tests/mapview/routing/progress/PositionReentryTests.cpp
        tests/mapview/sensors/HeartRateSensorTests.cpp
        tests/mapview/sensors/Obd2ReadingTest.h
        tests/mapview/sensors/RunningMeasurementTest.h
        tests/mapview/sensors/ThermometerTest.h
        tests/mapview/sensors/ThermometerTests.cpp
        tests/mapview/sensors/Obd2Tests.cpp
        tests/mapview/astronomy/AstronomyTest.h
        tests/mapview/astronomy/SunriseSunsetTests.cpp
        tests/mapview/articles/OfflineArticleTests.cpp
        tests/mapview/articles/ArticleReturnTests.cpp
        tests/mapview/articles/ArticleSectionTests.cpp
        tests/mapview/articles/WikipediaLookupTests.cpp
        tests/mapview/offline-maps/OfflineMapsTest.h
        tests/mapview/offline-maps/MapFilePickerTests.cpp
        tests/mapview/offline-maps/InstalledDownloadReactionsTests.cpp
        tests/mapview/offline-maps/LocalSelectionTests.cpp
        tests/mapview/offline-maps/OfflineMapsTests.cpp
        tests/mapview/offline-maps/MapActivationTests.cpp
        tests/mapview/offline-maps/CatalogDetailsTests.cpp
        tests/mapview/offline-maps/OfflineMapsConsentTests.cpp
        tests/mapview/offline-maps/ActiveDownloadCancellationTests.cpp
        tests/mapview/offline-maps/OfflineMapEntryTests.cpp
        tests/mapview/offline-maps/DownloadedRegionTests.cpp
        tests/mapview/offline-maps/StorageMigrationTests.cpp
        tests/mapview/offline-maps/MapRestoreTests.cpp
        tests/mapview/offline-maps/FirstRunTests.cpp
        tests/mapview/offline-maps/FirstRunNearbyTests.cpp
        tests/mapview/editing/OsmNotesTests.cpp
        tests/mapview/editing/NearbyNotesTests.cpp
        tests/mapview/editing/OsmPoiDraftTests.cpp
        tests/mapview/editing/OsmPoiTests.cpp
        tests/mapview/editing/OsmPoiConfirmationTests.cpp
        tests/mapview/editing/OsmEditingTest.h
        tests/mapview/backup/history/PlaceNavigationHistoryTests.cpp
        tests/mapview/backup/PlaceBackupTests.cpp
        tests/mapview/backup/manifest/PlaceBackupConflictRestoreTests.cpp
        tests/mapview/backup/roads/AvoidedRoadsBackupTests.cpp
        tests/mapview/backup/roads/AvoidedRoadRestoreTest.h
        tests/mapview/backup/manifest/BackupManifestTests.cpp
        tests/mapview/backup/PlaceBackupInvalidProfileTests.cpp
        tests/mapview/backup/PlaceBackupDialogTests.cpp
        tests/mapview/backup/BackupImportDiagnosticsTests.cpp
        tests/mapview/backup/BackupResourceTests.cpp
        tests/mapview/backup/SmartFolderBackupTests.cpp
        tests/mapview/plugins/PluginTests.cpp
        tests/mapview/plugins/PluginCatalogOwnershipTests.cpp
        tests/mapview/marine/AisIntegrationTest.h
        tests/mapview/marine/AisTargetSelectionTests.cpp
        tests/mapview/plugins/PluginPackageUiTests.cpp
        tests/mapview/plugins/PluginProfileTests.cpp
        tests/mapview/plugins/PluginWinterPackageTests.cpp
        tests/mapview/plugins/PluginFeedTests.cpp
        tests/mapview/plugins/PluginPackageTests.cpp
        tests/mapview/plugins/PluginRasterPackageTests.cpp
        tests/mapview/plugins/PluginTest.h
        tests/mapview/plugins/PluginPackageTestSupport.h
        tests/mapview/plugins/PluginFilterTests.cpp
        tests/mapview/plugins/PluginFilterTest.h
        tests/mapview/plugins/PluginFilterTokens.h
        tests/mapview/astronomy/AstronomyTests.cpp
        tests/mapview/settings/ScreenControlTests.cpp
        tests/mapview/settings/PreferencesTest.h
        tests/mapview/settings/CoordinateSettingsTests.cpp
        tests/mapview/settings/profiles/ProfilesTests.cpp
        tests/mapview/settings/profiles/DashboardTests.cpp
        tests/mapview/settings/profiles/ProfilesTest.h
        tests/mapview/settings/DashboardRoutingTests.cpp
        tests/mapview/settings/DashboardWorkflowTests.cpp
        tests/mapview/settings/ProfileLauncherTests.cpp
        tests/mapview/settings/ProfileWidgetPhase.cpp
        tests/mapview/settings/SettingsLandingTests.cpp
        tests/mapview/settings/ProfileUnitsTests.cpp
        tests/mapview/settings/QuickActionSettingsTests.cpp
        tests/mapview/settings/DrawerNavigationTests.cpp
        tests/mapview/settings/DisplayLanguageTests.cpp
        tests/mapview/settings/QuickActionOverlayTests.cpp
        tests/mapview/map/MapControlQuickActionsTests.cpp
        tests/mapview/settings/quick-actions/NavigationActionTests.cpp
        tests/mapview/settings/MapActionTests.cpp
        tests/mapview/settings/QuickActionPointPickerDispatchTests.cpp
        tests/mapview/settings/ProfileWorkflowTests.cpp
        tests/mapview/settings/GpxSimulationPickerTests.cpp
        tests/mapview/settings/QuickAddressDialogTests.cpp
        tests/mapview/settings/MapActionTest.h
        tests/mapview/desktop/DesktopDrawer.h
        tests/mapview/desktop/ScreenWakeTests.cpp
        tests/mapview/backup/profiles/CustomProfileTests.cpp
        tests/mapview/backup/ProfileArchiveTests.cpp
        tests/mapview/transport/PublicTransportTests.cpp
        tests/mapview/transport/TransitRoutingTests.cpp
        tests/mapview/transport/PublicTransportTest.h
        tests/mapview/map/RasterMapTests.cpp
        tests/mapview/map/RasterPrimarySourceTests.cpp
        tests/mapview/map/RasterTest.h
        tests/mapview/routing/online/EngineSettingsTests.cpp
        tests/mapview/routing/OnlineRoutingProviderTests.cpp
        tests/mapview/routing/RoutingOptionsTests.cpp
        tests/mapview/routing/options/AvoidedRoadTests.cpp
        tests/mapview/routing/RoutingProfileSelectionTests.cpp
        tests/mapview/routing/VoicePreferencesTests.cpp
        tests/mapview/routing/OnlineRoutingControlsTests.cpp
        tests/mapview/routing/planning/RouteStopsPageTests.cpp
        tests/mapview/routing/planning/RoutePlanningTouchTests.cpp
        tests/mapview/routing/planning/RouteEndpointTouchTests.cpp
        tests/mapview/routing/planning/RouteSelectionProfileTests.cpp
        tests/mapview/routing/planning/RouteStopEditingTests.cpp
        tests/mapview/routing/planning/RouteArrivalGuidanceTests.cpp
        tests/mapview/routing/RoutingTests.cpp
        tests/mapview/routing/planning/OfflineTrackRoutingTests.cpp
        tests/mapview/routing/presentation/RouteOverviewTest.cpp
        tests/mapview/routing/presentation/RouteOverviewTest.h
        tests/mapview/routing/planning/LiveRouteTargetTests.cpp
        tests/mapview/search/header/SearchHeaderTests.cpp
        tests/mapview/search/header/SearchHeaderTest.h
        tests/mapview/search/SearchTests.cpp
        tests/mapview/search/SearchLinkTests.cpp
        tests/mapview/search/PoiQueryTests.cpp
        tests/mapview/search/PoiCategoryTests.cpp
        tests/mapview/search/history/SearchHistoryTests.cpp
        tests/mapview/search/history/SearchHistoryTest.h
        tests/mapview/search/history/BlockedHistoryFile.h
        tests/mapview/search/SearchHistoryTouchTests.cpp
        tests/mapview/search/SearchHistorySelectionTests.cpp
        tests/mapview/search/SearchHistoryDeletionTest.h
        tests/mapview/search/SearchHistoryDeletionTests.cpp
        tests/mapview/places/favorites/FavoriteMapTouchTests.cpp
        tests/mapview/search/PoiModalTouchTests.cpp
        tests/mapview/map/CrowdedPoiTouchTests.cpp
        tests/mapview/search/CoordinateSearchTests.cpp
        tests/mapview/search/SearchCollectionTests.cpp
        tests/mapview/search/AddressSearchTests.cpp
        tests/mapview/search/history/PoiFilterHistoryClearTests.cpp
        tests/mapview/search/PoiFilterTests.cpp
        tests/mapview/search/PoiFilterReentryTests.cpp
        tests/mapview/search/PoiFilterTest.h
        tests/mapview/articles/ArticleImageTests.cpp
        tests/mapview/articles/ArticleImageTest.h
        tests/mapview/search/PoiCatalogTests.cpp
        tests/mapview/tracks/SmartTrackFolderTests.cpp
        tests/mapview/tracks/heading/TrackHeadingTests.cpp
        tests/mapview/tracks/filter/SmartFolderDialogTests.cpp
        tests/mapview/tracks/SmartTrackFolderTest.h
        tests/mapview/tracks/browsing/SmartTrackBrowsingTests.cpp
        tests/mapview/tracks/browsing/SmartTrackBrowsingTest.h
        tests/mapview/tracks/grouping/NearestTrackCitiesTests.cpp
        tests/mapview/tracks/TrackAnalysisTests.cpp
        tests/mapview/tracks/TrackChartTests.cpp
        tests/mapview/tracks/TrackChartTouchTests.cpp
        tests/mapview/tracks/appearance/TrackAppearanceSignalTests.cpp
        tests/mapview/tracks/appearance/TrackKeyboardTests.cpp
        tests/mapview/tracks/appearance/TrackRouteInfoTests.cpp
        tests/mapview/tracks/appearance/TrackSlopeTests.cpp
        tests/mapview/tracks/appearance/TrackSpeedTests.cpp
        tests/mapview/tracks/folders/TrackFolderTouchTests.cpp
        tests/mapview/tracks/folders/TrackFolderStorageTests.cpp
        tests/mapview/tracks/filter/TrackFilterCriteriaTest.h
        tests/mapview/tracks/filter/TrackFilterCriteriaTest.cpp
        tests/mapview/tracks/filter/TrackFilterTests.cpp
        tests/mapview/tracks/filter/TrackFilterReentryTest.h
        tests/mapview/tracks/filter/TrackFilterReentryTest.cpp
        tests/mapview/tracks/filter/TrackFilterTouchTests.cpp
        tests/mapview/tracks/library/TrackIdentityTests.cpp
        tests/mapview/tracks/TrackLibraryTests.cpp
        tests/mapview/tracks/library/TrackSortTests.cpp
        tests/mapview/tracks/library/TrackVisibilityTests.cpp
        tests/mapview/tracks/library/TrackVisibilityFailureTest.h
        tests/mapview/tracks/library/TrackVisibilityFailureTest.cpp
        tests/mapview/tracks/library/TrackLibraryChangeTest.h
        tests/mapview/tracks/library/TrackVisibilityReentryTest.h
        tests/mapview/tracks/library/TrackExportTests.cpp
        tests/mapview/tracks/library/TrackLibraryChangeTest.cpp
        tests/mapview/tracks/library/TrackVisibilityReentryTest.cpp
        tests/mapview/tracks/TrackImportTests.cpp
        tests/mapview/tracks/TrackActivityTests.cpp
        tests/mapview/tracks/recording/TrackRecordingProviderTests.cpp
        tests/mapview/tracks/recording/TrackRecordingConfigurationTests.cpp
        tests/mapview/tracks/recording/TrackRecordingJourneyTests.cpp
        tests/mapview/tracks/recording/TrackRecordingLifecycleTests.cpp
        tests/mapview/tracks/recording/TrackRecordingRecoveryTests.cpp
        tests/mapview/tracks/TrackRecordingFilterTest.cpp
        tests/mapview/tracks/TrackRecordingFilterTest.h
        tests/mapview/tracks/TrackBackupExportTest.cpp
        tests/mapview/tracks/TrackBackupExportTest.h
        tests/mapview/tracks/TrackRecoveryTest.h
        tests/mapview/tracks/TrackRecoveryTests.cpp
        tests/mapview/tracks/TrackRecoveryReadTests.cpp
        tests/mapview/tracks/TrackRecoveryTransactionTests.cpp
        tests/mapview/tracks/TrackWaypointTests.cpp
        tests/mapview/tracks/waypoints/TrackWaypointPinTests.cpp
        tests/mapview/tracks/TrackSegmentTests.cpp
        tests/mapview/tracks/LiveMonitoringTests.cpp
        tests/mapview/widgets/DeviceWidgetTests.cpp
        tests/mapview/location/SatelliteStatusTests.cpp
        tests/mapview/weather/WeatherTest.h
        tests/mapview/weather/WeatherTestSupport.h
        tests/mapview/weather/WeatherForecastFixture.h
        tests/mapview/weather/WeatherTests.cpp
        tests/mapview/weather/ForecastDownloadTouchTests.cpp
        tests/mapview/weather/WeatherRefreshCallbackTests.cpp
        tests/mapview/weather/WeatherRegionalTests.cpp
        tests/mapview/weather/WeatherCatalogTests.cpp
        tests/mapview/weather/WeatherLifetimeTests.cpp
        tests/mapview/weather/WeatherTouchTests.cpp
        ${osmlin_shared_headers}
        $<TARGET_OBJECTS:osmlin-shared-objects>
    )
    qt_add_resources(osmlin-map-test test_ui PREFIX "/qt/qml/Osmlin"
        FILES ${osmlin_qml_files} ${osmlin_qml_resources})
    target_include_directories(osmlin-map-test PRIVATE src tests)
    osmlin_add_common_resources(osmlin-map-test)
    target_link_libraries(osmlin-map-test PRIVATE
        osmlin-elevation-analysis
        osmlin-coordinate-rules
        osmlin-map-catalog-reader
        osmlin-astronomy-engine
        KF6::ColorScheme
        Qt6::Quick Qt6::QuickControls2 Qt6::OpenGL Qt6::Test Qt6::Concurrent Qt6::Network Qt6::Positioning Qt6::Sensors Qt6::Sql LibArchive::LibArchive
        Qt6::Bluetooth Qt6::DBus Qt6::Multimedia Qt6::TextToSpeech OsmAndCore_shared ZLIB::ZLIB
    )
    add_dependencies(osmlin-map-test OsmAndCore_ResourcesBundle_shared)
    add_dependencies(osmlin-map-test osmlin_lrelease)
    add_dependencies(osmlin-map-test osmlin-proj-data)
    target_compile_definitions(osmlin-map-test PRIVATE
        $<$<BOOL:${OSMLIN_USE_GLES}>:OSMLIN_USE_GLES>
        OSMLIN_RESOURCES_BUNDLE="/resources/$<TARGET_FILE_NAME:OsmAndCore_ResourcesBundle_shared>"
        OSMLIN_TEST_MAP="${OSMAND_ROOT}/resources/test-resources/routing/Routing_test_114_riga_urban_trunk_link.obf"
        OSMLIN_ROUTING_FIXTURES="${OSMAND_ROOT}/resources/test-resources/routing"
        OSMLIN_TEST_TRANSLATIONS="${CMAKE_CURRENT_BINARY_DIR}"
        OSMLIN_LANE_FIXTURES="${OSMAND_ROOT}/resources/test-resources/turn_lanes"
        OSMLIN_SEARCH_FIXTURES="${OSMAND_ROOT}/resources/test-resources/search"
        OSMLIN_TRAVEL_FIXTURE="${PROJECT_SOURCE_DIR}/tests/fixtures/docks.travel.obf"
        OSMLIN_WEATHER_FIXTURE="${PROJECT_SOURCE_DIR}/tests/fixtures/weather.tifsqlite"
        OSMLIN_VOICE_TEST_OGG="${PROJECT_SOURCE_DIR}/direction-sounds/inclination_left.ogg"
    )
    add_test(NAME map-view COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test-audio-headless.sh"
        "${CMAKE_BINARY_DIR}" --executable $<TARGET_FILE:osmlin-map-test>)
    set_tests_properties(map-view PROPERTIES TIMEOUT 600
        LABELS "gui;wayland;qt-test;launcher-unwrap")
    function(add_map_gui_suite suite feature test_class)
        add_test(NAME "${suite}" COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test-audio-headless.sh"
            "${CMAKE_BINARY_DIR}" --executable $<TARGET_FILE:osmlin-map-test> --suite "${suite}")
        set_tests_properties("${suite}" PROPERTIES TIMEOUT 600
            LABELS "gui;wayland;feature:${feature};qt-test;launcher-unwrap")
        set_property(GLOBAL APPEND_STRING PROPERTY osmlin_gui_factories
            "        {\"${suite}\", createGuiTest<${test_class}>},\n")
    endfunction()

    add_map_gui_suite(astronomy-gui astronomy AstronomyTest)
    add_map_gui_suite(location-gui location LocationTest)
    add_map_gui_suite(editing-gui editing OsmEditingTest)
    add_map_gui_suite(weather-gui weather WeatherTest)
    add_map_gui_suite(track-filter-criteria tracks TrackFilterCriteriaTest)
    add_map_gui_suite(measurement-segment-gui routing MeasurementSegmentTest)
    add_map_gui_suite(track-target-gui routing TrackTargetTest)
    add_map_gui_suite(track-chart-gui tracks TrackChartTest)
    add_map_gui_suite(track-route-info-gui tracks TrackRouteInfoTest)
    add_map_gui_suite(imagery-gui imagery StreetImageryTest)
    add_map_gui_suite(profiles-gui settings ProfilesTest)
    add_map_gui_suite(preferences-gui settings PreferencesTest)
    add_map_gui_suite(smart-track-folders-gui tracks SmartTrackFolderTest)
    add_map_gui_suite(public-transport-gui transport PublicTransportTest)
    add_map_gui_suite(help-gui help HelpTest)
    add_map_gui_suite(smart-track-browsing-gui tracks SmartTrackBrowsingTest)
    add_map_gui_suite(spoken-maneuver routing SpokenManeuverTest)
    add_map_gui_suite(route-overview routing RouteOverviewTest)
    add_map_gui_suite(online-engine routing OnlineEngineTest)
    add_map_gui_suite(route-planner-publication routing RoutePlannerPublicationTest)
    add_map_gui_suite(route-proximity-gui routing RouteProximityTest)
    add_map_gui_suite(route-poi-search-lifetime-gui routing RoutePoiSearchLifetimeTest)
    add_map_gui_suite(favorite-appearance-gui places FavoriteAppearanceTest)
    add_map_gui_suite(navigation-address-gui backup NavigationAddressTest)
    add_map_gui_suite(ais-integration-gui marine AisIntegrationTest)
    add_map_gui_suite(obd2-reading-gui sensors Obd2ReadingTest)
    add_map_gui_suite(running-measurement-gui sensors RunningMeasurementTest)
    add_map_gui_suite(thermometer-gui sensors ThermometerTest)
    add_map_gui_suite(favorite-restore-gui backup FavoriteRestoreTest)
    add_map_gui_suite(resource-restore-gui backup ResourceRestoreTest)
    add_map_gui_suite(history-import-gui backup HistoryImportTest)
    add_map_gui_suite(profile-archive-gui backup ProfileArchiveGuiTest)
    add_map_gui_suite(avoided-road-restore-gui backup AvoidedRoadRestoreTest)
    add_map_gui_suite(cloud-reconciliation-gui backup CloudReconciliationTest)
    add_map_gui_suite(cloud-navigation-history-gui backup CloudNavigationHistoryTest)
    add_map_gui_suite(map-marker-gui places MapMarkerTest)
    add_map_gui_suite(raster-gui map RasterTest)
    add_map_gui_suite(map-chrome-gui map MapChromeTest)
    add_map_gui_suite(media-gui media MediaNotesTest)
    add_map_gui_suite(map-action-gui settings MapActionTest)
    add_map_gui_suite(poi-filter-gui search PoiFilterTest)
    add_map_gui_suite(search-history-gui search SearchHistoryTest)
    add_map_gui_suite(search-header-gui search SearchHeaderTest)
    add_map_gui_suite(search-link-gui search SearchLinkTest)
    add_map_gui_suite(search-replacement-gui search SearchReplacementTest)
    add_map_gui_suite(saved-place-selection-gui places SavedPlaceSelectionTest)
    add_map_gui_suite(search-history-deletion-gui search SearchHistoryDeletionTest)
    add_map_gui_suite(article-image-gui articles ArticleImageTest)
    add_map_gui_suite(track-recovery-gui tracks TrackRecoveryTest)
    add_map_gui_suite(track-visibility-failure-gui tracks TrackVisibilityFailureTest)
    add_map_gui_suite(track-library-change-gui tracks TrackLibraryChangeTest)
    add_map_gui_suite(track-visibility-reentry-gui tracks TrackVisibilityReentryTest)
    add_map_gui_suite(track-filter-reentry-gui tracks TrackFilterReentryTest)
    add_map_gui_suite(plugin-filter-gui plugins PluginFilterTest)
    add_map_gui_suite(plugin-gui plugins PluginTest)
    add_map_gui_suite(track-recording-filter-gui tracks TrackRecordingFilterTest)
    add_map_gui_suite(track-backup-export-gui tracks TrackBackupExportTest)
    add_map_gui_suite(offline-maps-gui offline-maps OfflineMapsTest)
    get_property(gui_factories GLOBAL PROPERTY osmlin_gui_factories)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/MapGuiFactories.inc" CONTENT "${gui_factories}")
    target_include_directories(osmlin-map-test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

    add_qt_unit_test(osmlin-track-intervals-test track-intervals tracks
        tests/tracks/TrackIntervalsTest.cpp src/tracks/analysis/TrackIntervals.cpp
        src/tracks/analysis/TrackChart.cpp)

    add_executable(osmlin-track-palette-files-test
        tests/tracks/TrackPaletteFilesTest.cpp
        src/tracks/appearance/TrackPaletteFiles.cpp
        src/tracks/appearance/TrackAppearancePolicy.cpp)
    target_include_directories(osmlin-track-palette-files-test PRIVATE src)
    target_link_libraries(osmlin-track-palette-files-test PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
    add_test(NAME track-palette-files COMMAND osmlin-track-palette-files-test)
    set_tests_properties(track-palette-files PROPERTIES LABELS "unit;feature:tracks;qt-test")

    add_executable(osmlin-gpx-appearance-import-test
        tests/tracks/GpxAppearanceImportTest.cpp
        src/tracks/appearance/GpxAppearanceImport.cpp
        src/tracks/appearance/TrackAppearancePolicy.cpp)
    target_include_directories(osmlin-gpx-appearance-import-test PRIVATE src)
    target_link_libraries(osmlin-gpx-appearance-import-test PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
    add_test(NAME gpx-appearance-import COMMAND osmlin-gpx-appearance-import-test)
    set_tests_properties(gpx-appearance-import PROPERTIES LABELS "unit;feature:tracks;qt-test")

    add_executable(osmlin-map-catalog-reader-test tests/offline-maps/MapCatalogReaderTest.cpp)
    target_include_directories(osmlin-map-catalog-reader-test PRIVATE src tests)
    target_link_libraries(osmlin-map-catalog-reader-test PRIVATE osmlin-map-catalog-reader Qt6::Test)
    add_test(NAME map-catalog-reader COMMAND osmlin-map-catalog-reader-test)
    set_tests_properties(map-catalog-reader PROPERTIES LABELS "unit;feature:offline-maps;qt-test")

    add_executable(osmlin-map-file-discovery-test
        tests/offline-maps/file-discovery/MapFileDiscoveryTest.cpp
        src/offline-maps/file-discovery/MapFileDiscovery.cpp)
    target_include_directories(osmlin-map-file-discovery-test PRIVATE src)
    target_link_libraries(osmlin-map-file-discovery-test PRIVATE osmlin-map-catalog-reader Qt6::Test)
    add_test(NAME map-file-discovery COMMAND osmlin-map-file-discovery-test)
    set_tests_properties(map-file-discovery PROPERTIES LABELS "unit;feature:offline-maps;qt-test")

    add_executable(osmlin-download-test tests/offline-maps/MapDownloadsTest.cpp
        tests/offline-maps/first-track-download/FirstTrackDownloadAdmissionTests.cpp
        tests/offline-maps/DownloadRecoveryTests.cpp
        tests/offline-maps/VoiceBackupOwnerTests.cpp
        tests/offline-maps/LocalFileRoundTripTests.cpp
        tests/offline-maps/MapDownloadsCatalogTests.cpp
        tests/offline-maps/ElevationCatalogTests.cpp
        tests/offline-maps/ArchivePreservationTests.cpp
        tests/offline-maps/MapDownloadsSqlCatalogTests.cpp
        tests/offline-maps/LocalResourceOrderTests.cpp
        tests/offline-maps/MapDownloadsTest.h tests/offline-maps/MapDownloadsTestFixtures.h
        tests/offline-maps/MapDownloadsDuplicateConsentTests.cpp
        tests/offline-maps/regions/CatalogNavigationTests.cpp
        tests/offline-maps/MapDownloadsRegionTests.cpp
        tests/offline-maps/update-batch/MapDownloadsBatchTests.cpp
        tests/offline-maps/MapDownloadsUpdateTests.cpp
        tests/offline-maps/MapDownloadsTransferReentryTests.cpp
        tests/offline-maps/transfer/MapDownloadsConsentReentryTests.cpp
        tests/offline-maps/MapDownloadsLiveScheduleTests.cpp
        tests/offline-maps/live-updates/MapDownloadsScheduleRetryTests.cpp
        tests/offline-maps/live-updates/MapDownloadsDueScheduleTests.cpp
        tests/offline-maps/LiveMapInventoryTests.cpp
         src/offline-maps/MapCatalog.cpp src/offline-maps/file-discovery/MapFileDiscovery.cpp src/offline-maps/inventory/LiveMapInventory.cpp src/offline-maps/inventory/InstalledMapInventory.cpp src/offline-maps/MapDownloads.cpp src/offline-maps/local-operations/MapDownloadsLocalOperations.cpp src/offline-maps/presentation/MapRowPresentation.cpp src/offline-maps/presentation/MapRowPresentation.h src/offline-maps/presentation/LocalMapOrder.h src/offline-maps/presentation/LocalMapSorting.h src/offline-maps/update-batch/MapUpdateBatchPreflight.cpp src/offline-maps/update-batch/MapUpdateBatchPreflight.h src/offline-maps/transfer/MapTransfer.cpp src/offline-maps/transfer/MapTransfer.h src/offline-maps/transfer/MapDownloadStorage.cpp src/offline-maps/transfer/MapDownloadStorage.h src/offline-maps/MapDownloadConsent.cpp src/offline-maps/consent/DownloadConsentTransaction.cpp src/offline-maps/consent/DownloadConsentTransaction.h src/offline-maps/LocalResourceOperation.cpp src/offline-maps/local-operations/LocalMapOperations.cpp src/offline-maps/catalog/InstalledSource.cpp src/offline-maps/live-updates/LiveUpdateController.cpp
        src/offline-maps/DownloadRecovery.cpp src/offline-maps/catalog/DownloadCatalog.cpp
        src/offline-maps/MapRegionBrowser.cpp src/offline-maps/RegionGeometry.cpp src/offline-maps/RegionBoundaryDownload.cpp src/offline-maps/region-coverage/RegionCoverage.cpp
        src/offline-maps/LiveUpdateSchedule.cpp)
    add_dependencies(osmlin-download-test osmlin-proj-data)
    target_include_directories(osmlin-download-test PRIVATE src tests)
    target_link_libraries(osmlin-download-test PRIVATE
        osmlin-map-catalog-reader
        Qt6::Gui Qt6::Qml Qt6::Test Qt6::Concurrent Qt6::Network Qt6::Sql LibArchive::LibArchive OsmAndCore_shared
    )
    add_test(NAME map-downloads COMMAND osmlin-download-test)
    add_executable(osmlin-recorded-voice-test tests/routing/RecordedVoiceTest.cpp
        src/routing/announcements/RecordedVoice.cpp src/routing/announcements/RecordedVoice.h)
    target_include_directories(osmlin-recorded-voice-test PRIVATE src tests)
    target_link_libraries(osmlin-recorded-voice-test PRIVATE Qt6::Qml Qt6::Test Qt6::Multimedia LibArchive::LibArchive)
    target_compile_definitions(osmlin-recorded-voice-test PRIVATE
        OSMLIN_VOICE_TEST_OGG="${CMAKE_CURRENT_SOURCE_DIR}/direction-sounds/inclination_left.ogg")
    add_test(NAME recorded-voice COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test-audio-headless.sh"
        "${CMAKE_BINARY_DIR}" --executable $<TARGET_FILE:osmlin-recorded-voice-test>)
    set_tests_properties(recorded-voice PROPERTIES LABELS "audio;feature:routing")
    add_executable(osmlin-live-schedule-test tests/offline-maps/LiveUpdateScheduleTest.cpp src/offline-maps/LiveUpdateSchedule.cpp)
    target_include_directories(osmlin-live-schedule-test PRIVATE src)
    target_link_libraries(osmlin-live-schedule-test PRIVATE Qt6::Test)
    add_test(NAME live-update-schedule COMMAND osmlin-live-schedule-test)
    set_tests_properties(map-downloads PROPERTIES TIMEOUT 30)

    add_executable(osmlin-offline-article-text-test
        tests/articles/OfflineArticleTextTest.cpp
        src/desktop/GeoLink.cpp
        src/articles/OfflineArticleText.cpp
        src/articles/OfflineArticleText.h
        src/articles/WikiArticleTags.cpp
        src/articles/WikiArticleTags.h
        src/articles/WikiArticle.h
    )
    target_include_directories(osmlin-offline-article-text-test PRIVATE src)
    target_link_libraries(osmlin-offline-article-text-test PRIVATE Qt6::Gui Qt6::Positioning Qt6::Test)
    add_test(NAME offline-article-text COMMAND osmlin-offline-article-text-test)

    add_executable(osmlin-geo-link-test tests/desktop/GeoLinkTest.cpp src/desktop/GeoLink.cpp)
    target_include_directories(osmlin-geo-link-test PRIVATE src)
    target_link_libraries(osmlin-geo-link-test PRIVATE Qt6::Positioning Qt6::Test)
    add_test(NAME geo-link COMMAND osmlin-geo-link-test)

    add_executable(osmlin-navigation-zoom-test tests/routing/NavigationZoomTest.cpp src/routing/NavigationZoom.cpp)
    target_include_directories(osmlin-navigation-zoom-test PRIVATE src)
    target_link_libraries(osmlin-navigation-zoom-test PRIVATE Qt6::Test)
    add_test(NAME navigation-zoom COMMAND osmlin-navigation-zoom-test)

    set_tests_properties(launch-file geo-link PROPERTIES LABELS "unit;feature:desktop;qt-test")
    set_tests_properties(help-content PROPERTIES LABELS "unit;feature:help;qt-test")
    set_tests_properties(help-catalog PROPERTIES LABELS "unit;feature:help")
    set_tests_properties(storage-copy storage-location PROPERTIES LABELS "unit;feature:storage;qt-test")
    set_tests_properties(localization-fr_FR localization-de_DE localization-ar_EG
        PROPERTIES LABELS "integration;feature:localization")
    set_tests_properties(background-notifications PROPERTIES LABELS "integration;feature:desktop;dbus;qt-test")
    set_tests_properties(ais-decoder PROPERTIES LABELS "unit;feature:navigation")
    set_tests_properties(route-alarm navigation-zoom PROPERTIES LABELS "unit;feature:navigation;qt-test")
    set_tests_properties(route-simulation route-stop-order PROPERTIES LABELS "unit;feature:routing;qt-test")
    set_tests_properties(ais-receiver PROPERTIES LABELS "integration;feature:navigation;loopback;qt-test")
    set_tests_properties(map-view PROPERTIES LABELS "gui;wayland;qt-test;launcher-unwrap")
    set_tests_properties(map-downloads PROPERTIES LABELS "integration;feature:offline-maps;loopback;qt-test")
    add_executable(osmlin-linked-gpx-archive-test tests/offline-maps/LinkedGpxArchiveTest.cpp)
    target_include_directories(osmlin-linked-gpx-archive-test PRIVATE src)
    target_link_libraries(osmlin-linked-gpx-archive-test PRIVATE Qt6::Test)
    add_test(NAME linked-gpx-archive COMMAND osmlin-linked-gpx-archive-test)
    set_tests_properties(linked-gpx-archive PROPERTIES LABELS "unit;feature:offline-maps;qt-test")
    set_tests_properties(live-update-schedule PROPERTIES LABELS "unit;feature:offline-maps;qt-test")
    set_tests_properties(live-update-cli PROPERTIES LABELS "process;feature:offline-maps;loopback")
    set_tests_properties(startup-backup-recovery PROPERTIES LABELS "process;feature:backup")
    set_tests_properties(offline-article-text PROPERTIES LABELS "unit;feature:articles;qt-test")
    set_tests_properties(coordinate-search PROPERTIES LABELS "unit;feature:search;qt-test")

    qt_add_executable(osmlin-profile-archive-test
        tests/backup/profile_archive_isolated.cpp
        tests/backup/ProfileArchiveTest.h tests/backup/ProfileArchiveWriterTests.cpp
        src/backup/ProfileArchive.cpp src/backup/OsfArchive.cpp)
    target_include_directories(osmlin-profile-archive-test PRIVATE src)
    target_link_libraries(osmlin-profile-archive-test PRIVATE Qt6::Core Qt6::Test LibArchive::LibArchive)
    add_test(NAME profile-archive COMMAND osmlin-profile-archive-test)
    set_tests_properties(profile-archive PROPERTIES LABELS "unit;feature:backup;qt-test")

    qt_add_executable(osmlin-parking-gpx-test
        tests/places/ParkingGpxCodecTest.cpp
        src/places/ParkingReminderIcs.cpp)
    target_include_directories(osmlin-parking-gpx-test PRIVATE src)
    target_link_libraries(osmlin-parking-gpx-test PRIVATE Qt6::Core)
    add_test(NAME parking-gpx COMMAND osmlin-parking-gpx-test)
    set_tests_properties(parking-gpx PROPERTIES LABELS "unit;feature:places")
    qt_add_executable(osmlin-parking-countdown-test tests/places/ParkingCountdownPresenterTest.cpp)
    target_compile_definitions(osmlin-parking-countdown-test PRIVATE
        OSMLIN_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    target_link_libraries(osmlin-parking-countdown-test PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
    add_test(NAME parking-countdown COMMAND osmlin-parking-countdown-test)
    set_tests_properties(parking-countdown PROPERTIES LABELS "unit;feature:places;qt-test")

    qt_add_executable(osmlin-gpx-legacy-extensions-test tests/tracks/GpxLegacyExtensionsTest.cpp)
    target_link_libraries(osmlin-gpx-legacy-extensions-test PRIVATE Qt6::Test OsmAndCore_shared)
    add_test(NAME gpx-legacy-extensions COMMAND osmlin-gpx-legacy-extensions-test)
    set_tests_properties(gpx-legacy-extensions PROPERTIES LABELS "unit;feature:tracks;qt-test")

    qt_add_executable(osmlin-recording-split-test tests/tracks/RecordingSplitTest.cpp)
    target_include_directories(osmlin-recording-split-test PRIVATE src)
    target_link_libraries(osmlin-recording-split-test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME recording-split COMMAND osmlin-recording-split-test)
    set_tests_properties(recording-split PROPERTIES LABELS "unit;feature:tracks;qt-test")

    qt_add_executable(osmlin-track-waypoint-group-test
        tests/tracks/TrackWaypointGroupProbe.cpp src/tracks/TrackWaypoints.cpp)
    target_include_directories(osmlin-track-waypoint-group-test PRIVATE src)
    target_link_libraries(osmlin-track-waypoint-group-test PRIVATE Qt6::Gui Qt6::Positioning Qt6::Test)
    add_test(NAME track-waypoint-group COMMAND osmlin-track-waypoint-group-test)
    set_tests_properties(track-waypoint-group PROPERTIES LABELS "unit;feature:tracks;qt-test")
endif()

if(TARGET PkgConfig::OSMLIN_ANT_USB)
    target_link_libraries(osmlin-shared-objects PRIVATE PkgConfig::OSMLIN_ANT_USB)
    target_compile_definitions(osmlin-shared-objects PRIVATE OSMLIN_HAS_ANT_USB)
    target_link_libraries(osmlin PRIVATE PkgConfig::OSMLIN_ANT_USB)
    target_compile_definitions(osmlin PRIVATE OSMLIN_HAS_ANT_USB)
    if(BUILD_TESTING)
        target_link_libraries(osmlin-map-test PRIVATE PkgConfig::OSMLIN_ANT_USB)
        target_compile_definitions(osmlin-map-test PRIVATE OSMLIN_HAS_ANT_USB)
        target_link_libraries(osmlin-coordinate-search-test PRIVATE PkgConfig::OSMLIN_ANT_USB)
        target_compile_definitions(osmlin-coordinate-search-test PRIVATE OSMLIN_HAS_ANT_USB)
    endif()
endif()

if(TARGET Qt6::NetworkAuth)
    target_link_libraries(osmlin-shared-objects PRIVATE Qt6::NetworkAuth)
    target_compile_definitions(osmlin-shared-objects PRIVATE OSMLIN_OSM_OAUTH)
    target_link_libraries(osmlin PRIVATE Qt6::NetworkAuth)
    target_compile_definitions(osmlin PRIVATE OSMLIN_OSM_OAUTH)
    if(BUILD_TESTING)
        target_link_libraries(osmlin-osm-notes-model-test PRIVATE Qt6::NetworkAuth)
        target_compile_definitions(osmlin-osm-notes-model-test PRIVATE OSMLIN_OSM_OAUTH)
        target_link_libraries(osmlin-map-test PRIVATE Qt6::NetworkAuth)
        target_compile_definitions(osmlin-map-test PRIVATE OSMLIN_OSM_OAUTH)
        target_link_libraries(osmlin-coordinate-search-test PRIVATE Qt6::NetworkAuth)
        target_compile_definitions(osmlin-coordinate-search-test PRIVATE OSMLIN_OSM_OAUTH)
    endif()
endif()

# RPM dependency generation covers ELF dependencies, not runtime QML imports or
# platform plugins. Keep native artifacts private and install no user data.
set(CPACK_GENERATOR RPM)
set(CPACK_PACKAGE_NAME osmlin)
set(CPACK_PACKAGE_VENDOR osmlin)
set(CPACK_PACKAGE_CONTACT "osmlin")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Offline maps and navigation")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_RPM_COMPONENT_INSTALL ON)
set(CPACK_COMPONENTS_ALL Runtime)
set(CPACK_RPM_PACKAGE_AUTOREQPROV ON)
set(CPACK_RPM_PACKAGE_REQUIRES "kf6-kirigami, qqc2-breeze-style, plasma-breeze-common, qt6-qtdeclarative, qt6-qtwayland, qt6-qtbase-gui, qt6-qt5compat, qt6-qtsvg, shared-mime-info, hicolor-icon-theme")
include(CPack)
