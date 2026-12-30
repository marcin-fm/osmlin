pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.Page {
    id: page
    objectName: "mainMapPage"

    readonly property alias mapView: map
    readonly property alias measurementSession: measurementPanel
    readonly property alias placeSelection: placePanel
    readonly property alias navigationPicker: pointPicker
    property alias navigationPointAction: pointPicker.action
    readonly property alias articles: articleReturn

    required property Window dialogWindow
    required property var layers
    required property bool compactMapChrome
    required property bool drawerOpened
    required property var drawerIconSource
    required property var configureMapIcon
    required property color activeProfileColor
    required property var routeAction
    required property bool blocksMapInput
    required property var downloadsAction
    required property var mapFilePickerAction

    required property ApplicationProfiles profiles
    required property BundledPlugins plugins
    required property PluginPackages pluginPackages
    required property MapLocation location
    required property Favorites favorites
    required property MapMarkers markers
    required property Tracks tracks
    required property NavigationInfo navigationInfo
    required property MapDownloads downloads
    required property TravelGuide travelGuide

    required property StreetImageryLayer panoramax
    required property StreetImageryLayer mapillary
    required property MediaCapture mediaCapture
    required property TrackRecorder recorder
    required property DeviceBattery deviceBattery
    required property SatelliteStatus satelliteStatus
    required property AverageSpeed averageSpeed
    required property DeviceIntegrations devices

    required property var startupMaps
    required property var orientationModes
    required property QuickActionCatalog catalog
    required property QuickPlaceActions placeActions
    required property bool waypointRecordingAvailable
    required property bool parkingActive
    required property bool mediaNotesActive
    required property bool panoramaxActive
    required property bool mapillaryActive
    required property bool developmentActive
    required property bool recordingAvailable
    required property bool recordingCanStart
    required property bool poiEditingAvailable
    required property OsmNotes osmNotes
    required property MediaNotes mediaNotes
    required property WeatherForecast weather

    signal menuRequested()
    signal configureMapRequested()
    signal searchRequested()
    signal profileRequested()
    signal mapLoadingChanged()
    signal keyboardActionRequested(string action)
    signal quickActionRequested(var type, var confirmStop, var manualLocation, var simulation)
    signal addQuickActionRequested()
    signal notificationRequested(string message)
    signal accessibleLocationRequested()
    signal recordingRequested()
    signal mediaNoteSelected(string id)
    signal osmNoteSelected(string id)
    signal transitStopSelected(point location, string name, string id)
    signal directionsRequested()
    signal stopsRequested()
    signal editRoutePointRequested(string point)
    signal optionsRequested()
    signal findParkingRequested()

    title: ""
    globalToolBarStyle: compactMapChrome ? Kirigami.ApplicationHeaderStyle.None
                                        : Kirigami.ApplicationHeaderStyle.ToolBar
    padding: 0

    MapChromeLayout {
        id: mapChromeLayout
        compact: page.compactMapChrome
        layerDepth: page.layers.depth
        measuring: measurementPanel.active
        placeVisible: placePanel.visible
        placeDetailsExpanded: placePanel.detailsExpanded
        routeActive: map.routePlanner.state !== RoutePlanner.Idle
        resumePending: map.routePlanner.resumePending
        pageWidth: page.width
        panelMaxWidth: Kirigami.Units.gridUnit * 26
        pageHeight: page.height
        placePanelY: placePanel.y
        routePanelY: routePanel.y
        measurementPanelY: measurementPanel.y
        zoomPanelHeight: mapZoomPanel.height
        edgeSpacing: Kirigami.Units.largeSpacing
    }

    CompactMapActions {
        id: compactMapActions
        actionsVisible: mapChromeLayout.compactActionsVisible
        nightColors: map.nightColors
        routeAction: page.routeAction
        onMenuRequested: page.menuRequested()
    }

    CompactMapTopActions {
        id: compactMapTopActions
        actionsVisible: mapChromeLayout.topActionsVisible
            && mapChromeLayout.fitsAbovePlace(y + height)
        nightColors: map.nightColors
        configureMapIcon: page.configureMapIcon
        activeProfileColor: page.activeProfileColor
        searchIcon: map.nightColors ? Qt.resolvedUrl("drawer-search-dark.svg")
                                    : Qt.resolvedUrl("drawer-search-light.svg")
        onConfigureMapRequested: page.configureMapRequested()
        onSearchRequested: page.searchRequested()
    }

    StreetImageryProvider {
        imageryLayer: page.panoramax
        mapView: map
        active: page.panoramaxActive
        provider: "Panoramax"
        dialogObjectName: "panoramaxPictureDialog"
        onPictureAboutToOpen: placePanel.dismiss()
    }
    StreetImageryProvider {
        imageryLayer: page.mapillary
        mapView: map
        active: page.mapillaryActive
        provider: "Mapillary"
        dialogObjectName: "mapillaryPictureDialog"
        onPictureAboutToOpen: placePanel.dismiss()
    }

    // Preserve the map's stacking position when the mode preview reparents it.
    Item {
        id: mapContainer
        objectName: "mapContainer"
        anchors.fill: parent
        InteractiveMapView {
            id: map
            anchors.fill: parent
            focus: true
            enabled: !page.blocksMapInput
            // A passive map drag can steal swipes from panels over the map.
            // Leave the exposed part of the map interactive while panels are open.
            containmentMask: QtObject {
                function contains(position: point): bool {
                    return position.x >= 0 && position.x < map.width
                        && position.y >= 0 && position.y < map.height
                        && (!placePanel.visible || !placePanel.contains(placePanel.mapFromItem(map, position)))
                        && (!routePanel.visible || !routePanel.contains(routePanel.mapFromItem(map, position)))
                        && (!measurementPanel.visible || !measurementPanel.contains(measurementPanel.mapFromItem(map, position)))
                        && (!mapZoomPanel.visible || !mapZoomPanel.containsMapControl(mapZoomPanel.mapFromItem(map, position)))
                        && (!compactMapActions.visible || !compactMapActions.containsControl(compactMapActions.mapFromItem(map, position)))
                        && (!compactMapTopActions.visible || !compactMapTopActions.containsControl(compactMapTopActions.mapFromItem(map, position)))
                }
            }
            placeActionsPanel: placePanel
            keyboardProfiles: page.profiles
            navigationInfo: page.navigationInfo
            measuring: measurementPanel.active
            drawerOpened: page.drawerOpened
            editPointsOpen: measurementPanel.editPointsOpen
            onKeyboardActionRequested: action => page.keyboardActionRequested(action)
            favorites: page.favorites
            showParking: page.parkingActive
            showFavorites: page.profiles?.showFavorites ?? true
            rasterLayersEnabled: !page.plugins || page.plugins.activeIds.includes("osmand.rastermaps")
            topographyEnabled: !page.plugins || page.plugins.activeIds.includes("osmand.srtm.paid")
            wikipediaEnabled: !page.plugins || page.plugins.activeIds.includes("osmand.wikipedia")
            markers: page.markers
            osmNotes: page.osmNotes
            mediaNotes: page.mediaNotes
            aisReceiver: page.devices?.aisActive ? page.devices.aisReceiver : null
            panoramax: page.panoramaxActive ? page.panoramax : null
            mapillary: page.mapillaryActive ? page.mapillary : null
            tracks: page.tracks
            location: page.location
            weather: page.weather
            recorder: page.recordingAvailable ? page.recorder : null
            routePlanner.applicationProfiles: page.profiles
            relativeBearingEnabled: mapWidgetHud.relativeBearingEnabled
            maximumSpeedWidgetEnabled: mapWidgetHud.maximumSpeedWidgetEnabled
            measureFrameRate: mapWidgetHud.measureFrameRate
            measureCameraDistances: mapWidgetHud.measureCameraDistances
            onMediaNoteSelected: id => page.mediaNoteSelected(id)
            onOsmNoteSelected: id => page.osmNoteSelected(id)
            onFavoriteSelected: (location, name, description, address) =>
                placePanel.show(location, name, description, true, {address: address})
            onTransitStopSelected: (location, name, id) => {
                placePanel.dismiss()
                page.transitStopSelected(location, name, id)
            }
            onMultiplePoisSelected: pois => {
                poiChooser.candidates = pois
                poiChooser.open()
            }
            onMapsLoadingChanged: page.mapLoadingChanged()
            onMeasurementPointPicked: coordinates => measurementPanel.pickPoint(coordinates)

            Connections {
                target: map.routePlanner
                function onRoadAvoidanceFailed(message) { page.notificationRequested(message) }
            }

            Component.onCompleted: {
                page.profileRequested()
                if (page.startupMaps.length)
                    openMaps(page.startupMaps)
            }
        }

    }

    QQC.Dialog {
        id: poiChooser
        objectName: "multiplePoiChooser"
        property var candidates: []
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 6 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        height: Math.min(parent.height - 2 * Kirigami.Units.largeSpacing,
                         implicitHeaderHeight + implicitFooterHeight + topPadding + bottomPadding
                         + poiList.contentHeight)
        modal: true
        title: qsTr("Select a place")
        standardButtons: QQC.Dialog.Cancel
        onAboutToHide: {
            candidates = []
            map.clearFavoriteChoices()
        }

        contentItem: ListView {
            id: poiList
            objectName: "multiplePoiList"
            clip: true
            interactive: contentHeight > height
            model: poiChooser.candidates
            QQC.ScrollBar.vertical: QQC.ScrollBar {}
            delegate: QQC.ItemDelegate {
                required property var modelData
                objectName: "multiplePoiChoice"
                width: poiList.width
                implicitHeight: Math.max(Kirigami.Units.gridUnit * 2, contentItem.implicitHeight + topPadding + bottomPadding)
                text: modelData.favorite
                      ? [modelData.name, qsTr("Favorite %1").arg(modelData.favoriteIndex + 1),
                         modelData.group, modelData.address].filter(Boolean).join(" — ")
                      : modelData.category ? modelData.name + " — " + modelData.category : modelData.name
                Accessible.name: text
                contentItem: QQC.Label {
                    text: parent.text
                    wrapMode: Text.Wrap
                    verticalAlignment: Text.AlignVCenter
                }
                onClicked: {
                    const candidate = modelData
                    if (candidate.favorite) {
                        if (map.activateFavoriteChoice(candidate.favoriteIndex))
                            map.showSelectionPin(candidate.location)
                    } else if (candidate.actionIndex !== undefined) {
                        map.activateMapChoice(candidate.actionIndex)
                    } else {
                        map.showSelectionPin(candidate.location)
                        placePanel.selectPoi(candidate.location, candidate.name, candidate.category,
                                             candidate.wikipedia, candidate.osmPoi)
                    }
                    poiChooser.close()
                }
            }
        }
    }

    TapDistanceRuler {
        anchors.fill: mapContainer
        visible: map.rulerDistance > 0 && !measurementPanel.active && !map.pickingRoutePoint
        start: map.rulerStart
        end: map.rulerEnd
        distance: map.rulerDistance
        night: map.rulerNight
        large: map.distanceByTapLarge
        distanceUnit: page.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters
    }

    MapAvailability {
        id: mapAvailability
        anchors.fill: parent
        mapView: map
        location: page.location
        compactLayout: page.compactMapChrome
        downloads: page.downloads
        downloadsAction: page.downloadsAction
        mapFilePickerAction: page.mapFilePickerAction
    }

    ArticleReturnWorkflow {
        id: articleReturn
        layers: page.layers
        guide: page.travelGuide
        downloads: page.downloads
        tracks: page.tracks
        mapView: map
        compactLayout: page.compactMapChrome
        drawerIconSource: page.drawerIconSource
        statusMessageVisible: mapAvailability.statusMessageItem.visible
        statusMessageY: mapAvailability.y + mapAvailability.statusMessageItem.y
        statusMessageHeight: mapAvailability.statusMessageItem.height
        onDismissPlaceRequested: placePanel.dismiss()
    }

    QuickActionPointPicker {
        id: pointPicker
        anchors.fill: parent
        z: 50
        profiles: page.profiles
        planner: map.routePlanner
        canonicalize: page.catalog.canonicalize
        mapView: map
        favorites: page.favorites
        markers: page.markers
        tracks: page.tracks
        placeActions: page.placeActions
        onDismissPlaceRequested: placePanel.dismiss()
        onNotificationRequested: message => page.notificationRequested(message)
    }

    MapZoomPanel {
        id: mapZoomPanel
        anchors.right: parent.right
        anchors.rightMargin: Kirigami.Units.largeSpacing
        y: mapChromeLayout.zoomPanelY
        visible: map.mapAvailable && mapChromeLayout.fitsAbovePlace(y + height)
        mapView: map
        profiles: page.profiles
        location: page.location
        compact: page.compactMapChrome
        compassParent: page
        compassAvailable: mapChromeLayout.compassAvailable
            && mapChromeLayout.fitsAbovePlace(compassBottom)
        compassOnRight: mapChromeLayout.routeSidePanel
        placeVisible: placePanel.visible
        navigationInfoEnabled: page.navigationInfo?.enabled ?? false
        orientationModes: page.orientationModes
        onOrientationHintRequested:
            page.notificationRequested(qsTranslate("Main", "Touch and hold to change orientation mode"))
        onAccessibleLocationRequested: page.accessibleLocationRequested()
        quickActions: mapQuickActions

        MapQuickActionsOverlay {
            id: mapQuickActions
            parent: mapZoomPanel.quickActionsSlot
            anchors.fill: parent
            profiles: page.profiles
            pluginPackages: page.pluginPackages
            overlayParent: page.dialogWindow.contentItem
            mapWidth: map.width
            actionName: page.catalog.runName
            actionEnabled: page.catalog.actionEnabled
            onActionSelected: (type, confirmStop, manualLocation, simulation) =>
                page.quickActionRequested(type, confirmStop, manualLocation, simulation)
            onAddActionRequested: page.addQuickActionRequested()
        }
    }

    // The HUD can complete before its dependencies are ready. Start it with the page.
    Component.onCompleted: mapWidgetHud.startCoordinateUpdates()

    MapWidgetHud {
        id: mapWidgetHud
        anchors.fill: parent
        mapView: map
        profiles: page.profiles
        location: page.location
        markers: page.markers
        battery: page.deviceBattery
        satellites: page.satelliteStatus
        averageSpeed: page.averageSpeed
        devices: page.devices
        recorder: page.recorder
        statusBottom: mapAvailability.statusMessageItem.visible
                      ? mapAvailability.statusMessageItem.y
                          + mapAvailability.statusMessageItem.height : 0
        placeVisible: placePanel.visible
        measuring: measurementPanel.active
        compact: page.compactMapChrome
        compassVisible: mapZoomPanel.compassVisible
        compassBottom: mapZoomPanel.compassBottom
        recordingCanStart: page.recordingCanStart
        developmentActive: page.developmentActive
        onMarkerLocationRequested: markerLocation => map.showLinkedPlace(markerLocation, 15)
        onRecordingRequested: page.recordingRequested()
        onCoordinatesCopied: page.notificationRequested(qsTranslate("Main", "Copied to clipboard"))
    }

    RoutePanel {
        id: routePanel
        compactLayout: page.compactMapChrome
        widgets: page.profiles?.widgets ?? []

        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: mapChromeLayout.panelWidth
        height: Math.min(implicitHeight, page.height)
        planner: map.routePlanner
        location: page.location
        simulating: map.simulateNavigation && map.routePlanner.guiding
        visible: mapChromeLayout.routeVisible
        onDirectionsRequested: page.directionsRequested()
        onStopsRequested: page.stopsRequested()
        onEditRoutePointRequested: point => page.editRoutePointRequested(point)
        onOptionsRequested: page.optionsRequested()
        onShowTransitRequested: map.showTransitRoute()
        onFindParkingRequested: page.findParkingRequested()
    }

    MeasureRouteSession {
        id: measurementPanel
        compactLayout: page.compactMapChrome
        drawerIsMenu: !page.compactMapChrome
        drawerIconSource: page.drawerIconSource
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: Math.min(parent.width, Kirigami.Units.gridUnit * 26)
        visible: measurementPanel.active
        mapView: map
        profiles: page.profiles
        pluginPackages: page.pluginPackages
        tracks: page.tracks
        onDismissPlaceRequested: placePanel.dismiss()
    }

    MapPlacePanel {
        id: placePanel

        compactLayout: page.compactMapChrome
        mapView: map
        measurementSession: measurementPanel
        markers: page.markers
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: mapChromeLayout.panelWidth
        z: detailsExpanded ? 50 : 0
        dialogWindow: page.dialogWindow
        favorites: page.favorites
        mediaCapture: page.mediaCapture
        parkingAvailable: page.parkingActive
        audioNoteAvailable: page.mediaNotesActive && page.mediaCapture !== null
        trackWaypointsAvailable: (page.tracks?.count ?? 0) > 0 || page.waypointRecordingAvailable
        osmNotesAvailable: page.osmNotes !== null
        osmPoiEditsAvailable: page.poiEditingAvailable
        profiles: page.profiles
        onWikipediaRequested: articleReturn.openWikipedia(location, placeName, osmPoi.wikipedia ?? "")
        onNotificationRequested: message => page.notificationRequested(message)
    }
}
