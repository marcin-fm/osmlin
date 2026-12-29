pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import QtCore
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ApplicationWindow {
    id: root
    TouchpadScroll {
        view: root.pageStack.layers.currentItem?.flickable ?? null
        enabled: !root.globalDrawer.isMenu && !root.globalDrawer.visible && !root.pageStack.layers.busy
    }

    property var startupMaps: []
    property var previousRunStarted
    property bool openDashboardOnStartup: true
    property alias searchAction: mapSearchWorkflow.action
    property alias dashboardAction: dashboardWorkflow.action
    property alias firstRun: offlineNavigation.firstRun
    property alias restartForStorage: storageLocationWorkflow.restartForStorage
    readonly property alias firstRunLocating: offlineNavigation.locating
    readonly property alias firstRunLocationTimedOut: offlineNavigation.locationTimedOut
    readonly property alias firstRunRestoring: offlineNavigation.restoring
    readonly property alias firstRunStorageFromMaps: offlineNavigation.storageFromMaps
    readonly property alias firstRunMapsVisited: offlineNavigation.mapsVisited
    readonly property alias firstRunNearby: offlineNavigation.nearby
    readonly property alias firstRunNearbyFallback: offlineNavigation.nearbyFallback
    signal firstRunCompleted
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    property MapDownloads downloads
    property StorageLocation storageLocation
    property Favorites favorites
    property RoutePlaces routePlaces
    property PlaceBackup placeBackup
    property OnlineRasterSources onlineRasterSources
    property OsmNotes osmNotes
    property OsmPoiEdits osmPoiEdits
    property OsmBulkUpload osmBulkUpload
    property OsmGpxUpload osmGpxUpload
    property CloudBackup cloudBackup
    property MapMarkers markers
    property SearchHistory searchHistory
    property SearchHistory navigationHistory
    property Tracks tracks
    property MapLocation location
    property AverageSpeed averageSpeed
    property TrackRecorder recorder
    property LiveMonitoring liveMonitoring
    property DeviceBattery deviceBattery
    property SatelliteStatus satelliteStatus
    property Astronomy astronomy
    property TravelGuide travelGuide
    property HelpContent helpContent
    property WeatherForecast weather
    property ApplicationProfiles profiles
    property BundledPlugins plugins
    property PluginPackages pluginPackages
    property MediaNotes mediaNotes
    property StreetImageryLayer panoramax
    property StreetImageryLayer mapillary
    property MediaCapture mediaCapture
    property NavigationInfo navigationInfo
    property var backgroundNotifications: null
    readonly property alias backgroundBusy: backgroundOperations.busy

    function updateBackgroundNotifications() { backgroundOperations.updateNotifications() }

    onClosing: function(close) {
        close.accepted = backgroundOperations.acceptClose(storageLocationWorkflow.restartForStorage)
    }

    BackgroundOperations {
        id: backgroundOperations
        planner: map.routePlanner
        recorder: root.recorder
        downloads: root.downloads
        notifications: root.backgroundNotifications
        windowVisible: root.visible
        windowActive: root.active
        dialogParent: root.contentItem
        windowWidth: root.width
        onShowRequested: root.show()
        onHideRequested: root.hide()
        onCloseRequested: root.close()
        onMessageRequested: message => root.showPassiveNotification(message)
        onOpenRequested: operation => {
            root.show()
            root.raise()
            root.requestActivate()
            if (operation === "download")
                offlineNavigation.openFromNotification()
            else if (operation === "recording")
                recordingWorkflow.open()
        }
    }
    property HeartRateSensor heartRateSensor
    property AntHeartRateSensor antHeartRateSensor
    property CyclingSensor cyclingSensor
    property CyclingSensor runningSensor
    property CyclingSensor powerSensor
    property CyclingSensor temperatureSensor
    property Obd2Adapter obd2Adapter
    property AisReceiver aisReceiver
    readonly property bool aisActive: deviceIntegrations.aisActive
    readonly property bool vehicleMetricsActive: deviceIntegrations.vehicleMetricsActive
    readonly property bool developmentActive: plugins?.activeIds.includes("osmand.development") ?? false
    readonly property bool heartRateActive: deviceIntegrations.heartRateActive
    readonly property bool accessibilityActive: navigationInfo !== null
        && (!plugins || plugins.activeIds.includes("osmand.accessibility"))
    readonly property bool mediaNotesActive: mediaNotes !== null
        && (!plugins || plugins.activeIds.includes("osmand.audionotes"))
    readonly property bool panoramaxActive: panoramax !== null
        && (!plugins || plugins.activeIds.includes("osmand.panoramax"))
    readonly property bool mapillaryActive: mapillary !== null
        && (!plugins || plugins.activeIds.includes("osmand.mapillary"))
    readonly property bool parkingActive: favorites !== null
        && (!plugins || plugins.activeIds.includes("osmand.parking.position"))
    readonly property bool recordingAvailable: recordingWorkflow.available
    readonly property bool weatherActive: weather !== null
        && (!plugins || plugins.activeIds.includes("osmand.weather"))
    readonly property bool editingActive: !plugins || plugins.activeIds.includes("osm.editing")
    readonly property bool measuring: measurementPanel.active
    property alias pendingShortcut: externalEntry.pendingShortcut
    property alias pendingGeoLink: externalEntry.pendingGeoLink
    ExternalEntryWorkflow {
        id: externalEntry
        mapView: map
        layers: root.pageStack.layers
        measuring: root.measuring
        recordingAvailable: root.recordingAvailable
        onStopMeasurementRequested: root.stopMeasurement()
        onRecordingRequested: recordingWorkflow.open()
        onMyPlacesRequested: savedPlaces.openMyPlaces(root.myPlacesTab)
        onSearchRequested: root.pageStack.layers.push(mapSearchWorkflow.page)
        onRouteRequested: directionsWorkflow.action.trigger()
        onSpecialDestinationRequested: home => directionsWorkflow.routeToSpecialDestination(home)
        onNotificationRequested: message => root.showPassiveNotification(message)
    }
    MapSearchWorkflow {
        id: mapSearchWorkflow
        mapView: map
        profiles: root.profiles
        history: root.searchHistory
        navigationHistory: root.navigationHistory
        tracks: root.tracks
        compactLayout: !root.globalDrawer.isMenu
        pageDepth: root.pageStack.layers.depth
        isMenu: root.globalDrawer.isMenu
        drawerIconSource: root.drawerIconSource
        onSearchRequested: root.pageStack.layers.push(mapSearchWorkflow.page)
        onCloseRequested: root.pageStack.layers.pop()
        onSearchNavigationRequested: properties =>
            root.pageStack.layers.push(mapSearchWorkflow.page, properties)
        onHistoryTrackChosen: (row, name) => savedPlaces.openTrackOverview(row, name)
    }
    property alias myPlacesTab: savedPlaces.myPlacesTab
    SavedPlacesWorkflow {
        id: savedPlaces
        layers: root.pageStack.layers
        favorites: root.favorites
        tracks: root.tracks
        profiles: root.profiles
        placeBackup: root.placeBackup
        osmGpxUpload: root.editingActive ? root.osmGpxUpload : null
        mapLocation: root.location
        mapView: map
        markers: root.markers
        parkingActive: root.parkingActive
        measurementPanel: root.measurementPanel
        compactLayout: !root.globalDrawer.isMenu
        menuLayout: root.globalDrawer.isMenu
        drawerIconSource: root.drawerIconSource
        onTravelContextSelected: context => articleReturn.travelContext = context
        onNotificationRequested: message => root.showPassiveNotification(message)
    }
    readonly property var orientationModes: [
        { name: qsTr("Manually rotated"), mode: MapView.ManualRotation, icon: "manual" },
        { name: qsTr("Movement direction"), mode: MapView.MovementDirection, icon: "bearing" },
        { name: qsTr("Compass direction"), mode: MapView.CompassDirection, icon: "direction" },
        { name: qsTr("North is up"), mode: MapView.NorthUp, icon: "north" }
    ]
    QuickActionWorkflow {
        id: quickActionWorkflow
        mapView: map
        profiles: root.profiles
        tracks: root.tracks
        recorder: root.recorder
        onlineRasterSources: root.onlineRasterSources
        orientationModes: root.orientationModes
        nauticalEnabled: root.plugins?.activeIds.includes("nauticalPlugin.plugin") ?? false
        developmentActive: root.developmentActive
        fileDialogWindow: root
        dialogParent: root.contentItem
        windowWidth: root.width
        pointPicker: root.pointPicker
        profileWorkflow: applicationProfileWorkflow
        onSearchRequested: searchAction.trigger()
        onConfigureMapRequested: configureMapWorkflow.action.trigger()
        onNavigationRequested: directionsWorkflow.action.trigger()
        onDismissPlaceRequested: placePanel.dismiss()
        onNotificationRequested: message => root.showPassiveNotification(message)
    }

    // Public entry point used by programmatic callers.
    function runQuickAction(id, confirmStop, manualLocation, simulationOptions, chosenOption) {
        quickActionWorkflow.run(id, confirmStop, manualLocation, simulationOptions, chosenOption)
    }

    function runKeyboardAction(action) {
        quickActionWorkflow.keyboardAction(action)
    }

    property alias navigationPointAction: page.navigationPointAction
    QuickPlaceActions {
        id: quickPlaceActions
        mapView: map
        profiles: root.profiles
        favorites: root.favorites
        search: map.search
        favoriteDialog: addFavorite
        waypointDialog: waypointDialog
        onNotificationRequested: message => root.showPassiveNotification(message)
    }

    function applyNavigationPoint() {
        pointPicker.apply()
    }

    // Called by the application when opening an imported track.
    function openMyPlaces(tab) {
        savedPlaces.openMyPlaces(tab)
    }

    function openGeoLink(target) {
        externalEntry.openGeoLink(target)
    }

    function openWikipedia(location, title, reference, travelContext = null) {
        articleReturn.openWikipedia(location, title, reference, travelContext)
    }

    function reportImportErrors(message) {
        root.showPassiveNotification(message)
    }

    globalDrawer: MainDrawer {
        profiles: root.profiles
        routingProfiles: map.routePlanner.profiles
        menuAnchor: root.contentItem
        isMenu: root.width >= Kirigami.Units.gridUnit * 36
        handleVisible: !isMenu && root.controlsVisible
                       && (root.pageStack.layers.depth > 1 || drawerOpen)
        handleClosedIcon.name: ""
        handleClosedIcon.source: Qt.resolvedUrl(root.palette.window.hslLightness < 0.5
                                                ? "menu-dark.svg" : "menu.svg")
        bundledIconForAction: function(action) {
            if (action === mapFilePicker.action)
                return Qt.resolvedUrl("drawer-open-maps.svg")
            if (action === astronomyAction)
                return Qt.resolvedUrl("plugin-ic_action_telescope.svg")
            if (action === osmEditing.notesAction || action === osmEditing.poiEditsAction)
                return Qt.resolvedUrl("drawer-edit.svg")
            if (action === navigationAccessibility.navigationInfoAction)
                return Qt.resolvedUrl("plugin-ic_plugin_accessibility.svg")
            if (action === deviceIntegrations.heartRateSensorAction)
                return Qt.resolvedUrl("plugin-ic_action_external_sensor.svg")
            if (action === settingsNavigation.profilesAction)
                return Qt.resolvedUrl("drawer-profiles.svg")
            if (action === displayLanguageWorkflow.action)
                return Qt.resolvedUrl("drawer-language.svg")
            return ""
        }
        onProfilesRequested: settingsNavigation.profilesAction.trigger()
        onConfigureProfileRequested: settingsNavigation.openProfiles(true)
        onDisplayLanguageRequested: displayLanguageWorkflow.openDialog()
        readonly property var sharedActions: [astronomyAction, media.notesAction, osmEditing.notesAction, osmEditing.poiEditsAction, osmEditing.bulkUploadAction,
                  backupNavigation.placeBackupAction, backupNavigation.cloudBackupAction, navigationAccessibility.navigationInfoAction, deviceIntegrations.heartRateSensorAction,
                  deviceIntegrations.obd2AdapterAction, deviceIntegrations.aisReceiverAction,
                  settingsNavigation.settingsAction, settingsNavigation.profilesAction,
                   pluginsNavigation.pluginsAction, storageLocationWorkflow.action, displayLanguageWorkflow.action, helpAction]
        compactActions: [savedPlaces.markersAction, savedPlaces.myPlacesAction, searchAction, directionsWorkflow.action, configureMapWorkflow.action,
                       offlineNavigation.drawerAction, articleReturn.guideAction, measurementPanel.action, weatherWorkflow.action,
                       dashboardAction, savedPlaces.parkingAction, recordingWorkflow.action, mapFilePicker.action]
                   .concat(sharedActions)
        desktopActions: [dashboardAction, searchAction, directionsWorkflow.action, savedPlaces.myPlacesAction, savedPlaces.markersAction,
                        measurementPanel.action, savedPlaces.parkingAction, recordingWorkflow.action, configureMapWorkflow.action, offlineNavigation.drawerAction,
                      mapFilePicker.action, weatherWorkflow.action, articleReturn.guideAction]
                  .concat(sharedActions)
    }

    DisplayLanguageWorkflow {
        id: displayLanguageWorkflow
        drawer: root.globalDrawer
        compactLayout: !root.globalDrawer.isMenu
        onNotificationRequested: message => root.showPassiveNotification(message)
    }

    StorageLocationWorkflow {
        id: storageLocationWorkflow
        storage: root.storageLocation
        pageStack: root.pageStack.layers
        backgroundBusy: root.backgroundBusy
        onMessageRequested: message => root.showPassiveNotification(message)
        onRestartRequested: Qt.quit()
        onStorageClosed: offlineNavigation.storageClosed()
    }

    function drawerIconSource(stem) {
        return root.globalDrawer.isMenu ? ""
            : Qt.resolvedUrl("drawer-" + stem + (root.globalDrawer.header.darkTheme ? "-dark.svg" : "-light.svg"))
    }

    Kirigami.Action {
        id: helpAction
        objectName: "helpAction"
        text: qsTr("Help")
        icon.name: root.globalDrawer.isMenu ? "help-contents" : ""
        icon.source: root.drawerIconSource("help")
        onTriggered: root.pageStack.layers.push(helpPage)
    }

    Component {
        id: helpPage
        HelpPage {
            help: root.helpContent
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    DeviceIntegrations {
        id: deviceIntegrations
        profiles: root.profiles
        aisReceiver: root.aisReceiver
        plugins: root.plugins
        obd2Adapter: root.obd2Adapter
        heartRateSensor: root.heartRateSensor
        antHeartRateSensor: root.antHeartRateSensor
        cyclingSensor: root.cyclingSensor
        runningSensor: root.runningSensor
        powerSensor: root.powerSensor
        temperatureSensor: root.temperatureSensor
        onPageRequested: page => root.pageStack.layers.push(page)
        onCloseRequested: root.pageStack.layers.pop()
    }

    NavigationAccessibility {
        id: navigationAccessibility
        objectName: "navigationAccessibility"
        navigationInfo: root.navigationInfo
        location: root.location
        accessibilityActive: root.accessibilityActive
        compactLayout: !root.globalDrawer.isMenu
        overlay: QQC.Overlay.overlay
        onAnnouncementRequested: message => root.showPassiveNotification(message)
    }

    PluginsNavigation {
        id: pluginsNavigation
        pageStack: root.pageStack.layers
        plugins: root.plugins
        pluginPackages: root.pluginPackages
        compactLayout: !root.globalDrawer.isMenu
        iconSource: root.drawerIconSource("plugins")
    }

    function openTravelGuide() {
        articleReturn.openGuide()
    }

    Kirigami.Action {
        id: astronomyAction
        objectName: "astronomyAction"
        text: qsTr("Sky map")
        icon.name: "weather-clear-night"
        visible: root.astronomy !== null
            && (root.plugins?.activeIds.includes("osmand.astronomy") ?? false)
        onTriggered: root.pageStack.layers.push(astronomyPage, {location: map.center})
    }

    Component {
        id: astronomyPage
        AstronomyPage {
            astronomy: root.astronomy
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    WeatherWorkflow {
        id: weatherWorkflow
        weatherActive: root.weatherActive
        compactLayout: !root.globalDrawer.isMenu
        drawer: root.globalDrawer
        drawerIconSource: root.drawerIconSource
        forecast: root.weather
        mapCenter: map.center
        downloads: root.downloads
        onOfflineNavigationWeatherOpened: offlineNavigation.weatherOpened()
    }

    function openExternalBackup(file, name) {
        backupNavigation.openExternalBackup(file, name)
    }

    BackupNavigation {
        id: backupNavigation
        placeBackup: root.placeBackup
        cloudBackup: root.cloudBackup
        layers: root.pageStack.layers
        overlay: QQC.Overlay.overlay
        drawerIsMenu: root.globalDrawer.isMenu
        backupIcon: root.drawerIconSource("backup")
        onFileRestoreClosed: offlineNavigation.fileRestoreClosed()
        onCloudRestoreClosed: offlineNavigation.cloudRestoreClosed()
    }

    MediaNotesUi {
        id: media
        notes: root.mediaNotes
        favorites: root.favorites
        active: root.mediaNotesActive
        layers: root.pageStack.layers
        sortReference: root.location?.coordinate.isValid
            ? Qt.point(root.location.coordinate.longitude, root.location.coordinate.latitude) : map.center
        onDismissRequested: placePanel.dismiss()
        onMapRequested: location => {
            root.pageStack.layers.clear()
            map.showPlace(location)
        }
    }

    OsmEditingUi {
        id: osmEditing
        notes: root.osmNotes
        edits: root.osmPoiEdits
        upload: root.osmBulkUpload
        active: root.editingActive
        layers: root.pageStack.layers
        dialogParent: root.contentItem
        overlay: QQC.Overlay.overlay
        onDismissRequested: placePanel.dismiss()
        onNotificationRequested: message => root.showPassiveNotification(message)
        onMapRequested: location => {
            root.pageStack.layers.clear()
            map.showPlace(location)
        }
    }

    function launchShortcut(id) {
        externalEntry.launchShortcut(id)
    }

    ApplicationProfileWorkflow {
        id: applicationProfileWorkflow
        profiles: root.profiles
        routePlanner: map.routePlanner
    }

    SettingsNavigation {
        id: settingsNavigation
        pageStack: root.pageStack.layers
        compactLayout: !root.globalDrawer.isMenu
        profiles: root.profiles
        mapView: map
        fileDialogWindow: root
        orientationModes: root.orientationModes
        routeOptionsPage: directionsWorkflow.optionsPage
        quickActionChoices: quickActionWorkflow.catalog.choices
        quickActionName: quickActionWorkflow.catalog.name
        mapActionOptions: id => quickActionWorkflow.appearance.options(id)
        gpxSimulationPicker: quickActionWorkflow.simulationPicker
        tracks: root.tracks
        recorder: root.recorder
        plugins: root.plugins
        averageSpeed: root.averageSpeed
        vehicleMetricsAvailable: deviceIntegrations.vehicleMetricsActive
        externalSensorsAvailable: deviceIntegrations.heartRateActive
        developmentAvailable: root.developmentActive
        recordingAvailable: recordingWorkflow.canStart
        localBackupAvailable: backupNavigation.placeBackupAction.visible
        cloudAvailable: backupNavigation.cloudBackupAction.visible
        storageAvailable: storageLocationWorkflow.action.visible
        languageAction: displayLanguageWorkflow.action
        storageAction: storageLocationWorkflow.action
        placeBackupAction: backupNavigation.placeBackupAction
        cloudBackupAction: backupNavigation.cloudBackupAction
        onNotificationRequested: message => root.showPassiveNotification(message)
    }

    function startMeasurement(location) {
        measurementPanel.start(location)
    }

    function stopMeasurement() {
        measurementPanel.stop()
    }

    width: 900
    height: 640
    minimumWidth: 300
    minimumHeight: 360
    visible: true
    title: "osmlin"

    MapFilePicker {
        id: mapFilePicker
        mapView: map
        downloads: root.downloads
    }

    function openWikipediaDownloads(location, title) {
        offlineNavigation.openWikipedia(location, title)
    }

    OfflineMapNavigation {
        id: offlineNavigation
        windowWidth: root.width
        layers: root.pageStack.layers
        downloads: root.downloads
        mapView: map
        location: root.location
        storageAvailable: root.storageLocation !== null
        fileRestoreAvailable: root.placeBackup !== null
        cloudRestoreAvailable: root.cloudBackup !== null
        compactLayout: !root.globalDrawer.isMenu
        drawerIconSource: root.drawerIconSource("download")
        onCompleted: {
            root.firstRunCompleted()
        }
        onStorageRequested: storageLocationWorkflow.action.trigger()
        onFileRestoreRequested: backupNavigation.openFileRestore()
        onCloudRestoreRequested: backupNavigation.openCloudRestore()
        onNotificationRequested: message => root.showPassiveNotification(message)
        onMapRequested: file => map.openMaps([file].concat(root.downloads.installedMaps()))
        onWeatherRequested: file => weatherWorkflow.openOfflineForecast(file)
    }

    Component.onCompleted: {
        dashboardWorkflow.deferStartupDashboard()
    }

    DashboardWorkflow {
        id: dashboardWorkflow
        history: root.searchHistory
        favorites: root.favorites
        profiles: root.profiles
        planner: map.routePlanner
        plugins: root.plugins
        mapView: map
        searchPage: mapSearchWorkflow.page
        directionsPage: directionsWorkflow.page
        routeStopsPage: directionsWorkflow.stopsPage
        pageDepth: root.pageStack.layers.depth
        firstRun: root.firstRun
        downloadsAvailable: root.downloads !== null
        openDashboardOnStartup: root.openDashboardOnStartup
        dashboardEntry: root.profiles?.dashboardEntry ?? ""
        previousRunStarted: root.previousRunStarted
        isMenu: root.globalDrawer.isMenu
        drawerIconSource: root.drawerIconSource

        onDismissRunNotice: root.previousRunStarted = undefined
        onDashboardRequested: root.pageStack.layers.push(dashboardWorkflow.page)
        onPagePushRequested: page => root.pageStack.layers.push(page)
        onPageReplaceRequested: page => root.pageStack.layers.replace(page)
        onCloseRequested: root.pageStack.layers.pop()
        onFavoritesRequested: {
            root.pageStack.layers.pop()
            savedPlaces.openMyPlaces(0)
        }
        onPluginsRequested: {
            root.pageStack.layers.pop()
            pluginsNavigation.pluginsAction.trigger()
        }
        onDirectionsRequested: location => {
            root.pageStack.layers.clear()
            placePanel.dismiss()
            directionsWorkflow.routeToDestination(location)
        }
        onSavedPlaceRequested: (location, title, detail, favorite) =>
            savedPlaces.showSavedPlace(location, title, detail, favorite)
    }

    Component {
        id: transportStopPage
        TransportStopPage {
            mapView: map
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    AddFavoriteDialog {
        id: addFavorite
        favorites: root.favorites
        compactLayout: !root.globalDrawer.isMenu
        onSaved: placePanel.saved = true
    }

    RecordingWorkflow {
        id: recordingWorkflow
        recorder: root.recorder
        liveMonitoring: root.liveMonitoring
        profiles: root.profiles
        plugins: root.plugins
        drawerIsMenu: root.globalDrawer.isMenu
        drawerIcon: root.drawerIconSource("record")
        onEditWaypoint: point => waypointDialog.showFor(point.location, point.name, point.description, "", point)
    }

    ConfigureMapWorkflow {
        id: configureMapWorkflow
        layers: root.pageStack.layers
        mapView: map
        compactLayout: !root.globalDrawer.isMenu
        profiles: root.profiles
        onlineRasterSources: root.onlineRasterSources
        downloads: root.downloads
        plugins: root.plugins
        drawerIcon: root.drawerIconSource("configure")
    }

    DirectionsWorkflow {
        id: directionsWorkflow
        pageStack: root.pageStack.layers
        mapView: map
        dialogParent: root.contentItem
        tracks: root.tracks
        profiles: root.profiles
        routePlaces: root.routePlaces
        history: root.searchHistory
        navigationHistory: root.navigationHistory
        location: root.location
        favorites: root.favorites
        simulationAvailable: root.location !== null
        drawerIsMenu: root.globalDrawer.isMenu
        drawerIcon: root.drawerIconSource("directions")
        onDismissPlaceRequested: placePanel.dismiss()
        onPlaceChosen: (location, title, detail, favorite) =>
            savedPlaces.showSavedPlace(location, title, detail, favorite)
        onNotificationRequested: message => root.showPassiveNotification(message)
        onTracksRequested: savedPlaces.tracksAction.trigger()
    }

    // Auto can add a breadcrumb above the map's action bar on wide touch screens.
    pageStack.globalToolBar.style: root.pageStack.layers.depth === 1
        ? page.globalToolBarStyle : Kirigami.ApplicationHeaderStyle.Auto

    Connections {
        target: articleReturn
        function onSavedPlaceRequested(location, title, detail) {
            savedPlaces.showSavedPlace(location, title, detail, false)
        }
        function onGeoLinkRequested(target) {
            root.openGeoLink(target)
        }
        function onWikipediaDownloadsRequested(location, title) {
            root.openWikipediaDownloads(location, title)
        }
        function onMapDownloadsRequested() {
            offlineNavigation.openFromArticle()
        }
        function onTrackOverviewRequested(row, title, travelContext) {
            savedPlaces.openTrackOverview(row, title, travelContext)
        }
        function onNotificationRequested(message) {
            root.showPassiveNotification(message)
        }
        function onArticleRemoved(message, action, undo) {
            root.showPassiveNotification(message, "long", action, undo)
        }
    }

    Connections {
        target: placePanel
        function onSearchNearbyRequested(coordinates) {
            mapSearchWorkflow.openNearbySearch(coordinates)
        }
        function onFavoriteRequested() {
            addFavorite.showFor(placePanel.location, placePanel.placeName, "", "")
        }
        function onTrackWaypointRequested() {
            waypointDialog.showFor(placePanel.location, placePanel.placeName, placePanel.detail,
                                   placePanel.waypointFile, placePanel.trackWaypoint)
        }
        function onOsmNoteRequested() {
            osmEditing.newNote(placePanel.location)
        }
        function onOsmPoiRequested() {
            osmEditing.editPoi(placePanel.location, placePanel.osmPoi)
        }
        function onOsmPoiDeletionRequested() {
            osmEditing.deletePoi(placePanel.location, placePanel.osmPoi)
        }
    }

    readonly property alias map: page.mapView
    readonly property alias measurementPanel: page.measurementSession
    readonly property alias placePanel: page.placeSelection
    readonly property alias pointPicker: page.navigationPicker
    readonly property alias articleReturn: page.articles

    pageStack.initialPage: MainMapPage {
        id: page
        actions: root.profiles?.dashboardEntry === "dashboard"
            ? [dashboardAction, searchAction, directionsWorkflow.action, savedPlaces.myPlacesAction, configureMapWorkflow.action]
            : [searchAction, directionsWorkflow.action, savedPlaces.myPlacesAction, configureMapWorkflow.action]

        dialogWindow: root
        layers: root.pageStack.layers
        compactMapChrome: !root.globalDrawer.isMenu
        drawerOpened: root.globalDrawer.opened
        drawerIconSource: root.drawerIconSource
        configureMapIcon: root.globalDrawer.titleIcon
        activeProfileColor: root.globalDrawer.header.activeProfile?.color ?? "#237bff"
        routeAction: directionsWorkflow.action
        blocksMapInput: directionsWorkflow.blocksMapInput
        downloadsAction: offlineNavigation.drawerAction
        mapFilePickerAction: mapFilePicker.action

        profiles: root.profiles
        plugins: root.plugins
        pluginPackages: root.pluginPackages
        location: root.location
        favorites: root.favorites
        markers: root.markers
        tracks: root.tracks
        navigationInfo: root.navigationInfo
        downloads: root.downloads
        travelGuide: root.travelGuide

        panoramax: root.panoramax
        mapillary: root.mapillary
        mediaCapture: root.mediaCapture
        recorder: root.recorder
        deviceBattery: root.deviceBattery
        satelliteStatus: root.satelliteStatus
        averageSpeed: root.averageSpeed
        devices: deviceIntegrations

        startupMaps: root.startupMaps
        orientationModes: root.orientationModes
        catalog: quickActionWorkflow.catalog
        placeActions: quickPlaceActions
        waypointRecordingAvailable: waypointDialog.recordingAvailable
        parkingActive: root.parkingActive
        mediaNotesActive: root.mediaNotesActive
        panoramaxActive: root.panoramaxActive
        mapillaryActive: root.mapillaryActive
        developmentActive: root.developmentActive
        recordingAvailable: root.recordingAvailable
        recordingCanStart: recordingWorkflow.canStart
        poiEditingAvailable: root.editingActive && root.osmPoiEdits !== null
        osmNotes: root.editingActive ? root.osmNotes : null
        mediaNotes: root.mediaNotesActive ? root.mediaNotes : null
        weather: root.weatherActive ? root.weather : null

        onMenuRequested: root.globalDrawer.open()
        onConfigureMapRequested: configureMapWorkflow.action.trigger()
        onSearchRequested: searchAction.trigger()
        onProfileRequested: applicationProfileWorkflow.applyActiveProfile()
        onMapLoadingChanged: externalEntry.mapsLoadingChanged()
        onKeyboardActionRequested: (action) => root.runKeyboardAction(action)
        onQuickActionRequested: (type, confirmStop, manualLocation, simulation) =>
            root.runQuickAction(type, confirmStop, manualLocation, simulation)
        onNotificationRequested: (message) => root.showPassiveNotification(message)
        onAccessibleLocationRequested: navigationAccessibility.openAccessibleLocation()
        onRecordingRequested: recordingWorkflow.open()
        onMediaNoteSelected: (id) => media.openNote(id)
        onOsmNoteSelected: (id) => osmEditing.openSelectedNote(id)
        onTransitStopSelected: (location, name, id) =>
            root.pageStack.layers.push(transportStopPage, {location, stopName: name, stopId: id})
        onDirectionsRequested: directionsWorkflow.open()
        onStopsRequested: root.pageStack.layers.push(directionsWorkflow.stopsPage)
        onEditRoutePointRequested: (point) => directionsWorkflow.choosePlannerPoint(point)
        onOptionsRequested: directionsWorkflow.openOptions()
        onFindParkingRequested: mapSearchWorkflow.openParkingSearch()
    }

    TrackWaypointDialog {
        id: waypointDialog
        tracks: root.tracks
        recorder: root.recordingAvailable ? root.recorder : null
        quickRecorder: root.recorder
        compactLayout: !root.globalDrawer.isMenu
        onNotificationRequested: message => root.showPassiveNotification(message)
        onDismissPlaceRequested: placePanel.dismiss()
    }
}
