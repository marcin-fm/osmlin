pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Shapes
import QtCore
import org.kde.kirigami as Kirigami
import org.kde.kirigami.primitives as Primitives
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
    property bool firstRun: false
    property bool restartForStorage: false
    property bool firstRunLocating: false
    property bool firstRunLocationTimedOut: false
    property bool firstRunRestoring: false
    property bool firstRunStorageFromMaps: false
    property bool firstRunMapsVisited: false
    property bool firstRunNearby: false
    property bool firstRunNearbyFallback: false
    signal firstRunCompleted
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    Settings {
        id: localeSettings
        category: "localization"
        property string preferredLocale: ""
    }
    Settings {
        id: firstRunSettings
        category: "firstRun"
    }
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
    readonly property var orderedPanelWidgets: {
        if (!profiles)
            return []
        const revision = profiles.widgets
        return profiles.widgetsForLayout(width > height ? "landscape" : "portrait")
    }
    property BundledPlugins plugins
    property PluginPackages pluginPackages
    property MediaNotes mediaNotes
    property StreetImageryLayer panoramax
    property StreetImageryLayer mapillary
    property MediaCapture mediaCapture
    property NavigationInfo navigationInfo
    property var backgroundNotifications: null
    property bool notificationUnavailable: true
    property bool quitAfterCancellation: false
    property bool quitConfirmed: false
    readonly property bool backgroundBusy: map.routePlanner.guiding || map.routePlanner.guidancePaused
        || (recorder !== null && recorder.state !== TrackRecorder.Idle)
        || (downloads !== null && downloads.activity.length > 0)
    onBackgroundBusyChanged: {
        if (!backgroundBusy && !visible)
            show()
    }

    onClosing: function(close) {
        if (restartForStorage || quitConfirmed) {
            close.accepted = true
            return
        }
        close.accepted = !quitAfterCancellation && !backgroundBusy
        if (!close.accepted && !quitAfterCancellation)
            backgroundCloseDialog.open()
    }

    function updateBackgroundNotifications() {
        if (!backgroundNotifications)
            return
        const planner = map.routePlanner
        if (planner.guiding || planner.guidancePaused) {
            backgroundNotifications.update("navigation", qsTr("Navigation"),
                planner.guidancePaused ? qsTr("Paused") : (planner.guidance || planner.summary),
                ["default", qsTr("Open"), "stop", qsTr("Stop"),
                 planner.guidancePaused ? "resume" : "pause",
                 planner.guidancePaused ? qsTr("Resume") : qsTr("Pause")])
        } else {
            backgroundNotifications.remove("navigation")
        }
        if (recorder && recorder.state !== TrackRecorder.Idle) {
            let actions = ["default", qsTr("Open"), recorder.state === TrackRecorder.Recording ? "pause" : "resume",
                           recorder.state === TrackRecorder.Recording ? qsTr("Pause") : qsTr("Resume")]
            if (recorder.canSave)
                actions = actions.concat(["save", qsTr("Save")])
            backgroundNotifications.update("recording", qsTr("Trip recording"),
                (recorder.state === TrackRecorder.Recording ? qsTr("Recording") : qsTr("Paused"))
                    + " • " + qsTr("%n point(s)", "", recorder.pointCount), actions)
        } else {
            backgroundNotifications.remove("recording")
        }
        if (downloads && downloads.activity.length) {
            let actions = ["default", qsTr("Open")]
            if (downloads.canCancel)
                actions = actions.concat(["cancel", qsTr("Cancel")])
            backgroundNotifications.update("download", qsTr("Downloads"), downloads.activity, actions,
                                           downloads.progress < 0 ? -1 : Math.round(downloads.progress * 100))
        } else {
            backgroundNotifications.remove("download")
        }
    }
    Connections {
        target: map.routePlanner
        function onGuidanceChanged() { root.updateBackgroundNotifications() }
        function onNavigationChanged() { root.updateBackgroundNotifications() }
        function onRouteChanged() { root.updateBackgroundNotifications() }
        function onIntermediateArrived() { root.showPassiveNotification(qsTr("Intermediate destination reached.")) }
        function onRerouteFailed(message) { root.showPassiveNotification(qsTr("Error calculating route: %1").arg(message)) }
    }
    Connections {
        target: root.recorder
        function onStateChanged() { root.updateBackgroundNotifications() }
        function onPointsChanged() { root.updateBackgroundNotifications() }
        function onErrorChanged() {
            if (root.recorder.error.length && !root.visible)
                root.show()
        }
    }
    Connections {
        target: root.downloads
        function onMeteredDownloadConfirmationRequested() { meteredDownloadDialog.open() }
        function onLowSpaceDownloadConfirmationRequested() { lowSpaceDownloadDialog.open() }
        function onDuplicateMapConfirmationRequested() { duplicateMapDialog.open() }
        function onTransferFinished(error) {
            if (root.backgroundNotifications && !root.quitAfterCancellation && (!root.visible || !root.active))
                root.backgroundNotifications.showResult(
                    error.length ? qsTr("Download failed") : qsTr("Download complete"), error)
        }
        function onStateChanged() {
            root.updateBackgroundNotifications()
            if (root.downloads.error.length && !root.visible)
                root.show()
            if (root.quitAfterCancellation && !root.downloads.activity.length) {
                root.quitAfterCancellation = false
                if (root.downloads.error.length) {
                    root.show()
                    root.showPassiveNotification(root.downloads.error)
                } else {
                    root.quitConfirmed = true
                    root.close()
                }
            }
        }
    }
    QQC.Dialog {
        id: duplicateMapDialog
        objectName: "duplicateMapDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("A map for this region is already installed")
        onAccepted: root.downloads?.confirmDuplicateMap(true)
        onClosed: root.downloads?.confirmDuplicateMap(false)
        contentItem: QQC.Label {
            text: qsTr("A standard or roads-only map for this region is already installed. Downloading this map will keep both.")
            wrapMode: Text.Wrap
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "cancelDuplicateMap"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "keepBothMaps"
                text: qsTr("Keep both")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }
    }
    QQC.Dialog {
        id: lowSpaceDownloadDialog
        objectName: "lowSpaceDownloadDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Storage almost full")
        onAccepted: root.downloads?.confirmLowSpaceDownload(true)
        onClosed: root.downloads?.confirmLowSpaceDownload(false)
        contentItem: QQC.Label {
            text: qsTr("This download may leave less than 10 MB of free space.")
            wrapMode: Text.Wrap
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "cancelLowSpaceMapDownload"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "confirmLowSpaceMapDownload"
                text: qsTr("Download")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }
    }
    QQC.Dialog {
        id: meteredDownloadDialog
        objectName: "meteredDownloadDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Download on a metered connection?")
        onAccepted: root.downloads?.confirmMeteredDownload(true)
        onClosed: root.downloads?.confirmMeteredDownload(false)

        contentItem: QQC.Label {
            text: qsTr("Map downloads may use a large amount of data.")
            wrapMode: Text.Wrap
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "cancelMeteredMapDownload"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "confirmMeteredMapDownload"
                text: qsTr("Download")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }
    }
    Connections {
        target: root.backgroundNotifications
        function onAvailable() { root.notificationUnavailable = false }
        function onUnavailable(message) {
            root.notificationUnavailable = true
            if (!root.visible) {
                root.show()
                root.showPassiveNotification(qsTr("Background notifications are unavailable: %1").arg(message))
            }
        }
        function onAction(operation, action) {
            if (action === "default") {
                root.show()
                root.raise()
                root.requestActivate()
                if (operation === "download")
                    root.pageStack.layers.push(offlineMapsPage)
                else if (operation === "recording")
                    recordingDialog.open()
            } else if (operation === "navigation") {
                if (action === "stop") map.routePlanner.stopGuidance()
                else if (action === "pause") map.routePlanner.pauseGuidance()
                else if (action === "resume") map.routePlanner.startGuidance()
            } else if (operation === "recording") {
                if (action === "pause") root.recorder.pause()
                else if (action === "resume") root.recorder.start()
                else if (action === "save" && !root.recorder.saveAndContinue()) root.show()
            } else if (operation === "download" && action === "cancel") {
                root.downloads.cancel()
            }
        }
    }
    QQC.Dialog {
        id: backgroundCloseDialog
        objectName: "backgroundCloseDialog"
        anchors.centerIn: parent
        width: Math.min(root.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        modal: true
        title: qsTr("Operations in progress")
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: root.notificationUnavailable
                    ? qsTr("Background notifications are unavailable. Keep the window open or stop the active operations.")
                    : qsTr("Navigation, recording or downloads are active. Keep them running in the background?")
            }
            QQC.Button {
                objectName: "keepRunningInBackground"
                text: qsTr("Keep running")
                enabled: !root.notificationUnavailable && root.backgroundNotifications !== null
                onClicked: { backgroundCloseDialog.close(); root.hide() }
            }
            QQC.Button {
                objectName: "stopOperationsAndClose"
                text: qsTr("Stop operations and close")
                enabled: !root.downloads || !root.downloads.activity.length || root.downloads.canCancel
                onClicked: {
                    backgroundCloseDialog.close()
                    if (map.routePlanner.guiding || map.routePlanner.guidancePaused) map.routePlanner.stopGuidance()
                    if (root.recorder && root.recorder.state === TrackRecorder.Recording) root.recorder.pause()
                    if (root.downloads && root.downloads.activity.length) {
                        root.quitAfterCancellation = true
                        root.downloads.cancel()
                    } else {
                        root.quitConfirmed = true
                        root.close()
                    }
                }
            }
            QQC.Button { text: qsTr("Keep open"); onClicked: backgroundCloseDialog.close() }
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
    readonly property bool aisActive: aisReceiver !== null
        && (!plugins || plugins.activeIds.includes("osmand.aistracker"))
    readonly property bool vehicleMetricsActive: obd2Adapter !== null
        && (!plugins || plugins.activeIds.includes("osmand.odb"))
    readonly property bool developmentActive: plugins?.activeIds.includes("osmand.development") ?? false
    readonly property bool heartRateActive: heartRateSensor !== null
        && (!plugins || plugins.activeIds.includes("osmand.antplus"))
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
    readonly property bool recordingActive: !plugins || plugins.activeIds.includes("osmand.monitoring")
    readonly property bool recordingAvailable: recorder !== null
        && (recordingActive || recorder.state !== TrackRecorder.Idle)
    readonly property bool weatherActive: weather !== null
        && (!plugins || plugins.activeIds.includes("osmand.weather"))
    readonly property bool editingActive: !plugins || plugins.activeIds.includes("osm.editing")
    property bool measuring: false
    property string pendingShortcut: ""
    property var pendingGeoLink: null
    property var travelReturnContext: null
    property var wikiReturnContext: null
    property int myPlacesTab: profiles?.myPlacesTab ?? 0
    readonly property var orientationModes: [
        { name: qsTr("Manually rotated"), mode: MapView.ManualRotation, icon: "manual" },
        { name: qsTr("Movement direction"), mode: MapView.MovementDirection, icon: "bearing" },
        { name: qsTr("Compass direction"), mode: MapView.CompassDirection, icon: "direction" },
        { name: qsTr("North is up"), mode: MapView.NorthUp, icon: "north" }
    ]
    readonly property var quickActionChoices: [
        { id: "orientation", name: qsTr("Change map orientation") },
        { id: "mapstyle.change", name: qsTr("Change map style") },
        { id: "mapsource.change", name: qsTr("Change map source") },
        { id: "mapoverlay.showhide", name: qsTr("Show / hide map overlay") },
        { id: "mapunderlay.showhide", name: qsTr("Show / hide map underlay") },
        { id: "mapoverlay.change", name: qsTr("Change map overlay") },
        { id: "mapunderlay.change", name: qsTr("Change map underlay") },
        { id: "daynight.switch", name: qsTr("Change map mode") },
        { id: "map.scroll.up", name: qsTr("Scroll map up") },
        { id: "map.scroll.down", name: qsTr("Scroll map down") },
        { id: "map.scroll.left", name: qsTr("Scroll map left") },
        { id: "map.scroll.right", name: qsTr("Scroll map right") },
        { id: "tilt", name: qsTr("Switch 2D / 3D") },
        { id: "zoomIn", name: qsTr("Zoom in") },
        { id: "zoomOut", name: qsTr("Zoom out") },
        { id: "myLocation", name: qsTr("To my location") },
        { id: "search", name: qsTr("Search") },
        { id: "configureMap", name: qsTr("Configure map") },
        { id: "navigation.view.showhide", name: qsTr("Open navigation view") },
        { id: "nav.startstop", name: qsTr("Start or stop navigation") },
        { id: "nav.resumepause", name: qsTr("Pause or resume navigation") },
        { id: "nav.directions", name: qsTr("Directions from") },
        { id: "nav.destination.replace", name: qsTr("Replace destination") },
        { id: "nav.destination.add", name: qsTr("Add destination") },
        { id: "nav.intermediate.add", name: qsTr("Add first intermediate") },
        { id: "nav.destination.remove", name: qsTr("Remove next destination") },
        { id: "nav.autozoom", name: qsTr("Auto zoom map") },
        { id: "change.profile.next", name: qsTr("Next profile") },
        { id: "change.profile.previous", name: qsTr("Previous profile") },
        { id: "favorites.showhide", name: qsTr("Show / hide favorites") },
        { id: "gpx.showhide", name: qsTr("Show / hide all tracks") },
        { id: "tracks.showhide", name: qsTr("Show / hide selected tracks") },
        { id: "nav.voice", name: qsTr("Mute / unmute voice guidance") },
        { id: "location.simulation", name: qsTr("Simulate location by GPX") },
        { id: "add.favorite", name: qsTr("Add favorite") },
        { id: "add.marker", name: qsTr("Add map marker") },
        { id: "gpx.add", name: qsTr("Add track waypoint") }
    ]

    function quickActionName(id) {
        const aliases = { navigationStartStop: "nav.startstop", navigationPauseResume: "nav.resumepause",
                          navDirectionsFrom: "nav.directions", navReplaceDestination: "nav.destination.replace",
                          navAddDestination: "nav.destination.add", navAddFirstIntermediate: "nav.intermediate.add" }
        id = aliases[id] ?? id
        return root.quickActionChoices.find(action => action.id === id)?.name ?? id
    }

    function quickActionRunName(id) {
        if (id === "mapoverlay.showhide")
            return map.rasterOverlay ? qsTr("Hide map overlay") : qsTr("Show map overlay")
        if (id === "mapunderlay.showhide")
            return map.rasterUnderlay ? qsTr("Hide map underlay") : qsTr("Show map underlay")
        if (id === "favorites.showhide")
            return root.profiles?.showFavorites ? qsTr("Hide favorites") : qsTr("Show favorites")
        if (id === "gpx.showhide")
            return (root.tracks?.shownFiles.length ?? 0) > 0 ? qsTr("Hide all tracks") : qsTr("Show all tracks")
        if (id === "tracks.showhide") {
            if (root.profiles?.savedQuickActionOptions(id).ask)
                return qsTr("Select tracks on map")
            const choices = root.profiles?.mapQuickActionChoices(id) ?? []
            const existing = choices.filter(file => file === "@current-recording"
                ? root.recorder !== null : root.tracks && root.tracks.rowForFile(file) >= 0)
            if (!existing.length)
                return qsTr("Select tracks on map")
            return existing.every(file => file === "@current-recording"
                                  ? root.recorder.shown : root.tracks.shownFiles.includes(file))
                ? qsTr("Hide selected tracks") : qsTr("Show selected tracks")
        }
        if (id === "nav.voice")
            return map.routePlanner.voiceMuted ? qsTr("Unmute voice guidance") : qsTr("Mute voice guidance")
        if (id === "location.simulation")
            return map.gpxSimulationActive ? qsTr("Stop location simulation") : qsTr("Simulate location by GPX")
        if (id === "nav.autozoom")
            return map.routePlanner.autoZoomScale === RoutePlanner.ZoomOff ? qsTr("Turn on auto zoom") : qsTr("Turn off auto zoom")
        if (id === "nav.resumepause" || id === "navigationPauseResume")
            return map.routePlanner.guiding ? qsTr("Pause navigation") : qsTr("Resume navigation")
        if (id === "nav.startstop" || id === "navigationStartStop")
            return map.routePlanner.guiding || map.routePlanner.guidancePaused ? qsTr("Stop navigation") : qsTr("Start navigation")
        return root.quickActionName(id)
    }

    function quickActionEnabled(id) {
        if (id === "nav.resumepause" || id === "navigationPauseResume")
            return map.routePlanner.state === RoutePlanner.Ready && !map.routePlanner.publicTransport
        if (id === "nav.destination.remove")
            return map.routePlanner.state === RoutePlanner.Ready
        return true
    }

    function cycleQuickActionProfile(delta) {
        if (!root.profiles)
            return
        const available = root.profiles.profiles.filter(profile => profile.available)
        const index = available.findIndex(profile => profile.id === root.profiles.active)
        if (index >= 0 && available.length > 1)
            root.profiles.active = available[(index + delta + available.length) % available.length].id
    }

    function mapActionOptions(id) {
        if (id === "orientation")
            return root.orientationModes.map(option => ({ id: String(option.mode), name: option.name, available: true }))
        if (id === "mapstyle.change") {
            const nauticalEnabled = root.plugins?.activeIds.includes("nauticalPlugin.plugin") ?? false
            return map.mapStyles.map(option => ({
                id: option.id, name: option.name, available: option.id !== "nautical" || nauticalEnabled
            }))
        }
        if (id === "mapsource.change") {
            const choices = [
                { id: String(MapView.OfflineVector), name: qsTr("Offline vector maps"), available: true },
                { id: String(MapView.OsmAndHd), name: qsTr("OsmAnd HD (online)"), available: true },
                { id: String(MapView.LocalRaster), name: qsTr("Local raster"), available: map.localBaseTitle.length > 0 },
                { id: String(MapView.OnlineRaster), name: qsTr("Online raster"), available: map.onlineBaseTitle.length > 0 }
            ]
            for (const source of root.onlineRasterSources?.installedSources() ?? [])
                choices.push({ id: "online:" + source.id, name: source.name, available: true })
            for (const saved of root.profiles?.mapQuickActionChoices(id) ?? [])
                if (!choices.some(option => option.id === saved))
                    choices.push({ id: saved, name: saved, available: false })
            return choices
        }
        if (id === "mapoverlay.change" || id === "mapunderlay.change") {
            const role = id === "mapoverlay.change" ? MapView.OverlayRaster : MapView.UnderlayRaster
            const local = map.localRasterSource(role).toString()
            const choices = [{ id: "none", name: qsTr("None"), available: true }]
            if (local.length)
                choices.push({ id: "local:" + local, name: id === "mapoverlay.change" ? map.localOverlayTitle : map.localUnderlayTitle, available: true })
            for (const saved of root.profiles?.mapQuickActionChoices(id) ?? [])
                if (saved.startsWith("local:") && !choices.some(option => option.id === saved))
                    choices.push({ id: saved, name: saved.substring(6), available: true })
            const online = root.onlineRasterSources?.installedSources() ?? []
            for (const source of online)
                choices.push({ id: "online:" + source.id, name: source.name, available: true })
            for (const saved of root.profiles?.mapQuickActionChoices(id) ?? [])
                if (!choices.some(option => option.id === saved))
                    choices.push({ id: saved, name: saved, available: false })
            return choices
        }
        return []
    }

    function nextMapActionOption(id, current) {
        const selected = root.profiles?.mapQuickActionChoices(id) ?? []
        const available = root.mapActionOptions(id).filter(option => option.available).map(option => option.id)
        const options = selected.filter(value => available.includes(value))
        if (!options.length)
            return ""
        if (options.length === 1 && options[0] === String(current)) {
            if (id === "mapsource.change")
                return String(MapView.OfflineVector)
            if (id === "mapoverlay.change" || id === "mapunderlay.change")
                return "none"
        }
        return options[(options.indexOf(String(current)) + 1) % options.length]
    }

    QQC.Dialog {
        id: mapActionChooser
        objectName: "mapQuickActionChooser"
        property string actionId: ""
        anchors.centerIn: parent
        width: Math.min(root.width - 32, 400)
        modal: true
        title: root.quickActionName(actionId)
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            Repeater {
                model: {
                    root.profiles.quickActions
                    const ids = root.profiles.mapQuickActionChoices(mapActionChooser.actionId)
                    const options = root.mapActionOptions(mapActionChooser.actionId)
                    return ids.map(id => options.find(option => option.id === id))
                              .filter(option => option && option.available)
                }
                delegate: QQC.Button {
                    required property var modelData
                    Layout.fillWidth: true
                    objectName: "mapQuickActionChoose-" + modelData.id
                    text: modelData.name
                    onClicked: {
                        const action = mapActionChooser.actionId
                        const option = modelData.id
                        mapActionChooser.close()
                        root.runQuickAction(action, false, undefined, undefined, option)
                    }
                }
            }
        }
    }

    readonly property var keyboardKeys: [
        { name: qsTr("Up"), key: "Up" }, { name: qsTr("Down"), key: "Down" },
        { name: qsTr("Left"), key: "Left" }, { name: qsTr("Right"), key: "Right" },
        { name: "+", key: "Plus" }, { name: "=", key: "Equals" }, { name: "−", key: "Minus" },
        { name: "C", key: "C" }, { name: "D", key: "D" },
        { name: "N", key: "N" }, { name: "S", key: "S" }
    ]
    readonly property var keyboardChoices: [
        { id: "", name: qsTr("None") },
        { id: "scrollUp", name: qsTr("Scroll up") }, { id: "scrollDown", name: qsTr("Scroll down") },
        { id: "scrollLeft", name: qsTr("Scroll left") }, { id: "scrollRight", name: qsTr("Scroll right") },
        { id: "zoomIn", name: qsTr("Zoom in") }, { id: "zoomOut", name: qsTr("Zoom out") },
        { id: "myLocation", name: qsTr("To my location") },
        { id: "orientation", name: qsTr("Change map orientation") },
        { id: "navigation", name: qsTr("Navigation") }, { id: "search", name: qsTr("Search") },
        { id: "navigationStartStop", name: qsTr("Start or stop navigation") },
        { id: "navigationPauseResume", name: qsTr("Pause or resume navigation") }
    ]

    function runKeyboardAction(action) {
        const offsets = { scrollUp: [0, 1], scrollDown: [0, -1],
                          scrollLeft: [1, 0], scrollRight: [-1, 0] }
        if (offsets[action]) {
            const center = Qt.point(map.width / 2, map.height / 2)
            map.beginGesture(center)
            map.moveGesture(Qt.point(center.x + offsets[action][0] * map.width / 4,
                                     center.y + offsets[action][1] * map.height / 4))
            map.endGesture()
        } else if (action === "navigation") {
            routeAction.trigger()
        } else if (action) {
            root.runQuickAction(action, true)
        }
    }

    function runQuickAction(id, confirmStop, manualLocation, simulationOptions, chosenOption) {
        if ((id === "mapoverlay.change" || id === "mapunderlay.change") && !map.rasterLayersEnabled) {
            root.showPassiveNotification(qsTr("Enable raster map layers first."))
            return
        }
        if (chosenOption === undefined && root.profiles?.mapQuickActionShowsDialog(id)) {
            const choices = root.profiles.mapQuickActionChoices(id)
            if (!choices.length || (id === "mapstyle.change" && !root.mapActionOptions(id).some(
                    option => option.available && choices.includes(option.id)))) {
                root.showPassiveNotification(qsTr("Add an available item to this action."))
                return
            }
            mapActionChooser.actionId = id
            mapActionChooser.open()
            return
        }
        switch (id) {
        case "orientation": {
            const choices = root.profiles?.mapQuickActionChoices(id) ?? []
            if (!choices.length) map.cycleOrientation()
            else {
                const next = root.nextMapActionOption(id, map.orientation)
                if (next !== "") map.orientation = Number(next)
            }
            break
        }
        case "mapstyle.change": {
            const next = chosenOption ?? root.nextMapActionOption(id, map.mapStyle)
            if (!root.mapActionOptions(id).some(option => option.id === next && option.available))
                root.showPassiveNotification(qsTr("Add an available map style to this action."))
            else if (!map.setMapAppearance(next, map.mapMagnifier, map.mapTextScale))
                root.showPassiveNotification(map.mapStyleError)
            break
        }
        case "mapsource.change": {
            const choices = root.profiles?.mapQuickActionChoices(id) ?? []
            const onlineId = "online:" + map.onlineRasterSource(MapView.BaseRaster)
            const current = map.mapSource === MapView.OnlineRaster && choices.includes(onlineId)
                    ? onlineId : String(map.mapSource)
            const next = chosenOption ?? root.nextMapActionOption(id, current)
            if (next.startsWith("online:")) {
                if (map.setOnlineRasterSource(MapView.BaseRaster, root.onlineRasterSources, next.substring(7)))
                    map.mapSource = MapView.OnlineRaster
                else root.showPassiveNotification(qsTr("Map source is unavailable."))
            }
            else if (next !== "") map.mapSource = Number(next)
            else root.showPassiveNotification(qsTr("Add an available map source to this action."))
            break
        }
        case "mapoverlay.showhide":
            if (map.rasterLayersEnabled && (map.localOverlayTitle.length || map.onlineOverlayTitle.length))
                map.rasterOverlay = !map.rasterOverlay
            else root.showPassiveNotification(qsTr("Configure a map overlay first."))
            break
        case "mapunderlay.showhide":
            if (map.rasterLayersEnabled && (map.localUnderlayTitle.length || map.onlineUnderlayTitle.length))
                map.rasterUnderlay = !map.rasterUnderlay
            else root.showPassiveNotification(qsTr("Configure a map underlay first."))
            break
        case "mapoverlay.change":
        case "mapunderlay.change": {
            if (!map.rasterLayersEnabled) {
                root.showPassiveNotification(qsTr("Enable raster map layers first."))
                break
            }
            const overlay = id === "mapoverlay.change"
            const role = overlay ? MapView.OverlayRaster : MapView.UnderlayRaster
            const enabled = overlay ? map.rasterOverlay : map.rasterUnderlay
            const local = map.localRasterSource(role).toString()
            const current = !enabled ? "none" : local.length ? "local:" + local : "online:" + map.onlineRasterSource(role)
            const next = chosenOption ?? root.nextMapActionOption(id, current)
            if (!next) {
                root.showPassiveNotification(qsTr("Add an available map layer to this action."))
                break
            }
            let success = true
            if (next.startsWith("local:"))
                success = map.setLocalRasterSource(role, next.substring(6))
            else if (next.startsWith("online:"))
                success = map.setOnlineRasterSource(role, root.onlineRasterSources, next.substring(7))
            if (!success) {
                root.showPassiveNotification(qsTr("Map layer is unavailable."))
                break
            }
            if (overlay) map.rasterOverlay = next !== "none"
            else map.rasterUnderlay = next !== "none"
            break
        }
        case "daynight.switch": map.toggleDayNight(); break
        case "map.scroll.up":
        case "map.scroll.down":
        case "map.scroll.left":
        case "map.scroll.right": {
            const offsets = { "map.scroll.up": [0, 200], "map.scroll.down": [0, -200],
                              "map.scroll.left": [200, 0], "map.scroll.right": [-200, 0] }
            const center = Qt.point(map.width / 2, map.height / 2)
            const dx = offsets[id][0]
            const dy = offsets[id][1]
            map.beginGesture(Qt.point(center.x - dx / 2, center.y - dy / 2))
            map.moveGesture(Qt.point(center.x + dx / 2, center.y + dy / 2))
            map.endGesture()
            break
        }
        case "tilt": map.toggleTilt(); break
        case "zoomIn": map.zoomAt(Qt.point(map.width / 2, map.height / 2), 1); break
        case "zoomOut": map.zoomAt(Qt.point(map.width / 2, map.height / 2), -1); break
        case "myLocation": map.location?.recenter(); break
        case "search": searchAction.trigger(); break
        case "configureMap": configureMapAction.trigger(); break
        case "navigation.view.showhide":
            placePanel.dismiss()
            if (map.routePlanner.state === RoutePlanner.Idle && !map.routePlanner.resumePending)
                routeAction.trigger()
            break
        case "favorites.showhide": if (root.profiles) root.profiles.showFavorites = !root.profiles.showFavorites; break
        case "gpx.showhide": root.tracks?.toggleAllShown(); break
        case "tracks.showhide": {
            if (!root.tracks) break
            const choices = root.profiles?.mapQuickActionChoices(id) ?? []
            const existing = choices.filter(file => file === "@current-recording"
                ? root.recorder !== null : root.tracks.rowForFile(file) >= 0)
            if (root.profiles?.savedQuickActionOptions(id).ask || !existing.length) {
                quickTrackVisibility.start("", {}, {}, "")
                break
            }
            const shown = root.tracks.shownFiles.concat(root.recorder?.shown ? ["@current-recording"] : [])
            const hide = existing.every(file => shown.includes(file))
            const next = hide ? shown.filter(file => !existing.includes(file))
                              : shown.concat(existing.filter(file => !shown.includes(file)))
            const previousTracks = root.tracks.shownFiles
            if (!root.tracks.setShownFiles(next.filter(file => file !== "@current-recording")))
                root.showPassiveNotification(root.tracks.error)
            else if (root.recorder && existing.includes("@current-recording")) {
                root.recorder.shown = next.includes("@current-recording")
                if (root.recorder.shown !== next.includes("@current-recording")) {
                    const error = root.recorder.error
                    if (!root.tracks.setShownFiles(previousTracks))
                        root.showPassiveNotification(qsTr("%1 Track visibility could not be restored: %2")
                                                     .arg(error).arg(root.tracks.error))
                    else
                        root.showPassiveNotification(error)
                }
            }
            break
        }
        case "nav.voice": map.routePlanner.voiceMuted = !map.routePlanner.voiceMuted; break
        case "location.simulation": {
            if (!root.developmentActive) {
                root.showPassiveNotification(qsTr("Enable the development plugin first."))
                break
            }
            if (map.gpxSimulationActive) {
                map.stopGpxSimulation()
                break
            }
            const options = simulationOptions ?? root.profiles?.gpxSimulationQuickAction()
            if (!options)
                break
            if (options.selected) {
                const path = options.file ?? ""
                if (!map.startGpxSimulation(path.startsWith("file:") ? path : "file://" + path,
                                            Number(options.speedup), Number(options.cutoff),
                                            options.current === true || path === ""))
                    root.showPassiveNotification(qsTr("The selected GPX has no usable track points."))
            } else {
                gpxSimulationPicker.simulationOptions = options
                gpxSimulationPicker.open()
            }
            break
        }
        case "nav.autozoom": map.routePlanner.toggleQuickActionAutoZoom(); break
        case "nav.destination.remove":
            if (!map.routePlanner.quickActionRemoveNext())
                root.showPassiveNotification(qsTr("This route cannot be changed right now."))
            break
        case "change.profile.next": root.cycleQuickActionProfile(1); break
        case "change.profile.previous": root.cycleQuickActionProfile(-1); break
        case "add.favorite":
        case "add.marker":
        case "gpx.add":
            if ((id === "add.favorite" && root.favorites) || (id === "add.marker" && root.markers)
                    || (id === "gpx.add" && root.tracks)) {
                root.navigationPointAction = id
                placePanel.dismiss()
                if (root.profiles?.savedQuickActionOptions(id).manual === false)
                    root.applyNavigationPoint()
            }
            break
        case "navDirectionsFrom":
        case "nav.directions":
        case "navReplaceDestination":
        case "nav.destination.replace":
        case "navAddDestination":
        case "nav.destination.add":
        case "navAddFirstIntermediate":
        case "nav.intermediate.add":
            root.navigationPointAction = id
            placePanel.dismiss()
            if (manualLocation === false || (manualLocation === undefined && root.profiles
                                             && !root.profiles.navigationQuickActionManual(id)))
                root.applyNavigationPoint()
            break
        case "navigationStartStop":
        case "nav.startstop":
            if (map.routePlanner.guiding || map.routePlanner.guidancePaused) {
                if (confirmStop === true || (confirmStop === undefined && root.profiles
                                             && root.profiles.navigationQuickActionConfirmStop()))
                    stopNavigationQuickAction.open()
                else
                    map.routePlanner.clear()
            } else if (map.routePlanner.state === RoutePlanner.Ready && !map.routePlanner.publicTransport) {
                map.routePlanner.startGuidance()
            } else if (map.routePlanner.state === RoutePlanner.Idle) {
                routeAction.trigger()
            }
            break
        case "navigationPauseResume":
        case "nav.resumepause":
            if (map.routePlanner.guiding)
                map.routePlanner.pauseGuidance()
            else if (map.routePlanner.state === RoutePlanner.Ready && !map.routePlanner.publicTransport)
                map.routePlanner.startGuidance()
            break
        }
    }

    property string navigationPointAction: ""
    property int quickAddressSerial: 0
    property var quickAddressPending: null

    function finishQuickAddress(name, forceEditor) {
        const pending = root.quickAddressPending
        if (!pending)
            return
        root.quickAddressPending = null
        quickAddressDialog.close()
        if (pending.action === "add.favorite") {
            if (!forceEditor && pending.options.dialog === false && name) {
                if (!root.favorites.addFavorite(name, pending.options.category ?? "", pending.location, "", "",
                                               pending.options.color ? { color: pending.options.color } : {}))
                    root.showPassiveNotification(root.favorites.error)
            } else {
                addFavorite.showFor(pending.location, name, pending.options.category ?? "",
                                    pending.options.color ?? "")
            }
        } else {
            const options = pending.options
            const appearance = { category: options.category ?? "", color: options.color ?? "",
                                 icon: options.icon ?? "", background: options.background ?? "" }
            const file = options.track ?? ""
            if (!forceEditor && name && file === "@current-recording" && waypointDialog.recordingAvailable) {
                if (!root.recorder.addWaypoint(pending.location, name, options.category ?? "", options.description ?? "", appearance))
                    root.showPassiveNotification(root.recorder.error)
            } else if (!forceEditor && name && file && root.tracks.rowForFile(file) >= 0) {
                if (!root.tracks.addWaypoint(file, pending.location, name, options.category ?? "", options.description ?? "", appearance))
                    root.showPassiveNotification(root.tracks.error)
            } else if (!forceEditor && name) {
                waypointDialog.showForPredefined(pending.location, name, options.description ?? "", appearance)
            } else {
                waypointDialog.showFor(pending.location, name, options.description ?? "", file, appearance)
            }
        }
    }

    function lookupQuickAddress(action, options, location) {
        root.quickAddressPending = { action: action, options: options, location: location, id: ++root.quickAddressSerial }
        quickAddressDialog.open()
        map.search.lookupQuickActionAddress(location, root.quickAddressSerial)
    }

    Connections {
        target: map.search
        function onQuickActionAddressReady(requestId, address) {
            if (root.quickAddressPending && root.quickAddressPending.id === requestId)
                root.finishQuickAddress(address, !address)
        }
    }

    QQC.Dialog {
        id: quickAddressDialog
        objectName: "quickAddressDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.gridUnit * 2, Kirigami.Units.gridUnit * 25)
        modal: true
        closePolicy: QQC.Popup.NoAutoClose
        title: qsTr("Search address")
        contentItem: QQC.Label { text: qsTr("Looking up the address…") }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                text: qsTr("Skip")
                onClicked: root.finishQuickAddress(root.quickAddressPending?.action === "add.favorite" ? qsTr("Favorite") : qsTr("Waypoint"), false)
            }
            QQC.Button {
                text: qsTr("Enter name")
                onClicked: root.finishQuickAddress("", true)
            }
        }
    }

    TrackVisibilityDialog {
        id: quickTrackVisibility
        objectName: "quickTrackVisibilityDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        tracks: root.tracks
        recorder: root.recorder
    }

    FileDialog {
        id: gpxSimulationPicker
        title: qsTr("Select a track for location simulation")
        nameFilters: [qsTr("GPX tracks (*.gpx)")]
        property var simulationOptions: ({})
        onAccepted: {
            if (!map.startGpxSimulation(selectedFile, Number(simulationOptions.speedup), Number(simulationOptions.cutoff), false))
                root.showPassiveNotification(qsTr("The selected GPX has no usable track points."))
        }
    }

    FileDialog {
        id: gpxSimulationSettingsPicker
        title: qsTr("Select a track for location simulation")
        nameFilters: [qsTr("GPX tracks (*.gpx)")]
        onAccepted: {
            const options = root.profiles.gpxSimulationQuickAction()
            options.file = selectedFile.toString()
            options.current = false
            root.profiles.setGpxSimulationQuickAction(options)
        }
    }

    function applyNavigationPoint() {
        const action = root.navigationPointAction
        if (action === "add.favorite") {
            root.navigationPointAction = ""
            const options = root.profiles?.savedQuickActionOptions(action) ?? {}
            if (!options.name) {
                root.lookupQuickAddress(action, options, map.center)
                return
            }
            if (options.name && options.dialog === false) {
                if (!root.favorites.addFavorite(options.name, options.category ?? "", map.center, "", "",
                                                options.color ? { color: options.color } : {}))
                    root.showPassiveNotification(root.favorites.error)
                return
            }
            addFavorite.showFor(map.center, options.name ?? "", options.category ?? "", options.color ?? "")
            return
        }
        if (action === "add.marker") {
            root.navigationPointAction = ""
            if (root.markers && !root.markers.add("", map.center))
                root.showPassiveNotification(root.markers.error)
            return
        }
        if (action === "gpx.add") {
            root.navigationPointAction = ""
            if ((root.tracks?.count ?? 0) === 0 && !waypointDialog.recordingAvailable) {
                root.showPassiveNotification(qsTr("No track or current recording is available."))
                return
            }
            const options = root.profiles?.savedQuickActionOptions(action) ?? {}
            if (options.predefined && !options.name && !options.address) {
                root.lookupQuickAddress(action, options, map.center)
                return
            }
            const file = options.track ?? ""
            if (options.predefined && file === "@current-recording"
                    && waypointDialog.recordingAvailable && (options.name || options.address)) {
                const appearance = { color: options.color ?? "", icon: options.icon ?? "",
                                     background: options.background ?? "",
                                     address: options.name ? (options.address ?? "") : "" }
                if (!root.recorder.addWaypoint(map.center, options.name || options.address,
                                               options.category ?? "", options.description ?? "", appearance))
                    root.showPassiveNotification(root.recorder.error)
                return
            }
            if (options.predefined && file && root.tracks.rowForFile(file) >= 0
                    && (options.name || options.address)) {
                const appearance = { color: options.color ?? "", icon: options.icon ?? "",
                                     background: options.background ?? "",
                                     address: options.name ? (options.address ?? "") : "" }
                if (!root.tracks.addWaypoint(file, map.center, options.name || options.address,
                                             options.category ?? "", options.description ?? "", appearance))
                    root.showPassiveNotification(root.tracks.error)
                return
            }
            const waypoint = options.predefined
                ? { category: options.category ?? "", color: options.color ?? "",
                    icon: options.icon ?? "", background: options.background ?? "",
                    address: options.name ? (options.address ?? "") : "" }
                : {}
            if (options.predefined && (options.name || options.address))
                waypointDialog.showForPredefined(map.center, options.name || options.address,
                                                 options.description ?? "", waypoint)
            else
                waypointDialog.showFor(map.center, "", "", file, waypoint)
            return
        }
        const index = [["navDirectionsFrom", "nav.directions"], ["navReplaceDestination", "nav.destination.replace"],
                       ["navAddDestination", "nav.destination.add"], ["navAddFirstIntermediate", "nav.intermediate.add"]]
                       .findIndex(ids => ids.includes(action))
        root.navigationPointAction = ""
        if (index < 0)
            return
        if (index > 0 && !map.routePlanner.hasDestination
                && map.routePlanner.state !== RoutePlanner.PickDestination)
            map.routeToPlace(map.center)
        else if (!map.routePlanner.quickActionPoint(map.center, index))
            root.showPassiveNotification(qsTr("This route cannot be changed right now."))
    }

    QQC.Dialog {
        id: stopNavigationQuickAction
        objectName: "stopNavigationQuickAction"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Stop navigation?")
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.No
        onAccepted: map.routePlanner.clear()
    }

    function openMyPlaces(tab) {
        if (root.favorites && root.tracks) {
            if (root.profiles)
                root.profiles.myPlacesTab = tab
            else
                root.myPlacesTab = tab
            root.pageStack.layers.push(myPlacesPage)
        } else if (root.favorites) {
            root.pageStack.layers.push(favoritesPage)
        } else if (root.tracks) {
            root.pageStack.layers.push(tracksPage)
        }
    }

    function showSavedPlace(location, title, detail, favorite) {
        root.pageStack.layers.clear()
        map.showPlace(location)
        placePanel.show(location, title, detail, favorite)
    }

    function openGeoLink(target) {
        if (map.mapsLoading) {
            root.pendingGeoLink = target
            return
        }
        if (root.measuring)
            root.stopMeasurement()
        root.pageStack.layers.clear()
        placePanel.dismiss()
        if (target.navigationUrl !== undefined) {
            if (!map.openNavigationLink(target.navigationUrl))
                root.showPassiveNotification(qsTr("The navigation link has no valid destination."))
        } else if (target.query.length) {
            map.search.browseAddresses(MapSearch.Everywhere)
            map.search.query = target.query
            root.pageStack.layers.push(searchPage)
        } else {
            map.showLinkedPlace(target.location, target.zoom)
            placePanel.show(target.location, target.label, "", false)
        }
    }

    function openWikipedia(location, title, reference, travelContext = null) {
        root.pageStack.layers.push(wikipediaPage,
            {placeName: title, location: location, downloadsAvailable: root.downloads !== null,
             travelContext: travelContext})
        map.lookupWikipedia(location, title, reference)
    }

    function captureTravelContext() {
        const layers = root.pageStack.layers
        let guide = null
        const articles = []
        for (let i = 1; i < layers.depth; ++i) {
            const page = layers.get(i)
            if (page.objectName === "travelGuidePage") {
                guide = {tab: page.selectedTab, query: page.searchText}
                articles.length = 0
            } else if (guide && page.objectName === "travelArticlePage") {
                articles.push({article: page.article, language: page.language,
                               scrollY: page.flickable.contentY})
            }
        }
        return guide && articles.length ? {guide: guide, articles: articles} : null
    }

    function reportImportErrors(message) {
        root.showPassiveNotification(message)
    }

    globalDrawer: Kirigami.GlobalDrawer {
        objectName: "mainDrawer"
        property bool choosingProfile: false
        property bool openDisplayLanguageAfterClose: false
        readonly property color foreground: Kirigami.Theme.textColor
        readonly property color actionIconColor: drawerHeader.darkTheme ? "#a8a8a8" : "#606060"
        title: root.profiles?.profiles.find(profile => profile.id === root.profiles.active)?.label ?? qsTr("App profiles")
        titleIcon: root.profiles?.profiles.find(profile => profile.id === root.profiles.active)?.icon ?? ""
        modal: true
        isMenu: root.width >= Kirigami.Units.gridUnit * 36
        handleVisible: !isMenu && root.controlsVisible
                       && (root.pageStack.layers.depth > 1 || drawerOpen)
        width: Math.min(280, parent ? parent.width * 0.8 : 280)
        onOpened: contentItem.forceActiveFocus()
        onClosed: {
            choosingProfile = false
            if (openDisplayLanguageAfterClose) {
                openDisplayLanguageAfterClose = false
                languageDialog.open()
            }
        }
        header: Rectangle {
            id: drawerHeader
            readonly property bool darkTheme: {
                const bg = Kirigami.Theme.backgroundColor
                return 0.2126 * bg.r + 0.7152 * bg.g + 0.0722 * bg.b < 0.5
            }
            color: root.globalDrawer.isMenu ? (darkTheme ? "#1f2c41" : "#deebff")
                                            : (darkTheme ? "#1e1f20" : "#ffffff")
            implicitHeight: drawerHeaderLayout.implicitHeight
            readonly property var activeProfile: root.profiles?.profiles.find(profile => profile.id === root.profiles.active)
            Rectangle {
                objectName: "drawerHeaderTint"
                anchors.fill: parent
                visible: !root.globalDrawer.isMenu
                color: drawerHeader.activeProfile?.color ?? "#237bff"
                opacity: 0.15
            }
            function subtitleForProfile(profile) {
                if (!profile)
                    return ""
                const fallback = profile.custom ? qsTr("User profile") : qsTr("OsmAnd profile")
                const profileId = profile.custom ? (profile.subtitleRoutingProfile ?? "") : profile.id
                if (profileId === "default" && !profile.custom)
                    return fallback
                if (profileId === "pedestrian")
                    return qsTr("Type: %1").arg(qsTr("On foot"))
                if (profileId === "ski")
                    return qsTr("Type: %1").arg(qsTr("Ski"))
                if (profileId === "aircraft")
                    return qsTr("Type: %1").arg(qsTr("Straight line"))
                if (profile.custom && ["truck", "motorcycle"].includes(profileId)
                        && !profile.subtitleDerivedProfile)
                    return fallback
                if (!["car", "bicycle", "public_transport", "boat", "moped", "train", "horse", "truck", "motorcycle"].includes(profileId))
                    return fallback
                const routing = map.routePlanner.profiles.find(entry => entry.id === profileId)
                return routing ? qsTr("Type: %1").arg(routing.name) : fallback
            }
            ColumnLayout {
            id: drawerHeaderLayout
            anchors.left: parent.left
            anchors.right: parent.right
            spacing: 0
            QQC.ItemDelegate {
                id: drawerProfileSwitch
                background: Rectangle {
                    color: drawerProfileSwitch.down ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent"
                }
                objectName: "drawerProfileSwitch"
                Layout.fillWidth: true
                enabled: !root.globalDrawer.isMenu && root.profiles !== null
                Accessible.name: root.globalDrawer.title
                Accessible.description: qsTr("Switch profile")
                onClicked: root.globalDrawer.choosingProfile = !root.globalDrawer.choosingProfile
                contentItem: RowLayout {
                    spacing: 16
                    Item {
                        Layout.preferredWidth: 40
                        Layout.preferredHeight: 40
                        Rectangle {
                            objectName: "drawerProfileIconBacking"
                            anchors.fill: parent
                            anchors.margins: 1
                            radius: width / 2
                            visible: !root.globalDrawer.isMenu && !!drawerHeader.activeProfile
                            color: drawerHeader.darkTheme ? "#1e1f20" : "#ffffff"
                        }
                        Kirigami.Icon {
                            objectName: "drawerProfileIcon"
                            anchors.centerIn: parent
                            width: root.globalDrawer.isMenu ? 40 : 24
                            height: width
                            source: root.globalDrawer.titleIcon
                            isMask: true
                            color: drawerHeader.activeProfile?.color ?? Kirigami.Theme.textColor
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        QQC.Label {
                            objectName: "drawerProfileName"
                            Layout.fillWidth: true
                            text: root.globalDrawer.title
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        QQC.Label {
                            objectName: "drawerHeaderProfileSubtitle"
                            Layout.fillWidth: true
                            text: root.globalDrawer.header.subtitleForProfile(root.globalDrawer.header.activeProfile)
                            visible: text.length > 0
                            opacity: 0.7
                            elide: Text.ElideRight
                        }
                    }
                    Kirigami.Icon {
                        objectName: "drawerProfileChevron"
                        visible: root.profiles !== null && !root.globalDrawer.isMenu
                        Layout.preferredWidth: 16
                        Layout.preferredHeight: 16
                        source: Qt.resolvedUrl("drawer-chevron.svg")
                        rotation: root.globalDrawer.choosingProfile ? 180 : 0
                        isMask: true
                        color: root.globalDrawer.foreground
                    }
                }
            }
            QQC.ItemDelegate {
                id: drawerConfigure
                background: Rectangle {
                    color: drawerConfigure.down ? Qt.rgba(0.5, 0.5, 0.5, 0.15) : "transparent"
                }
                objectName: "drawerConfigureProfile"
                Layout.fillWidth: true
                visible: !root.globalDrawer.isMenu && root.profiles !== null
                text: qsTr("Configure profile")
                contentItem: QQC.Label {
                    text: drawerConfigure.text
                    color: drawerHeader.darkTheme ? "#e68c14" : "#237bff"
                    verticalAlignment: Text.AlignVCenter
                }
                leftPadding: 68
                rightPadding: 12
                Accessible.name: text
                onClicked: {
                    root.globalDrawer.close()
                    root.pageStack.layers.push(profilesPage)
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 2
                visible: !root.globalDrawer.isMenu && root.profiles !== null
                color: drawerHeader.activeProfile?.color ?? Kirigami.Theme.highlightColor
            }
            }
        }
        topContent: [
            Repeater {
                model: root.globalDrawer.choosingProfile ? root.profiles.profiles.filter(profile => profile.available) : []
                delegate: QQC.ItemDelegate {
                    id: profileRow
                    required property var modelData
                    readonly property bool darkTheme: {
                        const bg = Kirigami.Theme.backgroundColor
                        return 0.2126 * bg.r + 0.7152 * bg.g + 0.0722 * bg.b < 0.5
                    }
                    readonly property url profileIconSource: modelData.icon
                    readonly property string profileSubtitle: root.globalDrawer.header.subtitleForProfile(modelData)
                    objectName: "drawerProfile-" + modelData.id
                    Layout.fillWidth: true
                    implicitHeight: Math.max(66, implicitContentHeight + topPadding + bottomPadding)
                    leftPadding: 16
                    rightPadding: 16
                    text: modelData.label
                    highlighted: root.profiles.active === modelData.id
                    background: Rectangle {
                        color: profileRow.down ? Qt.rgba(0.5, 0.5, 0.5, 0.15)
                            : profileRow.highlighted ? (profileRow.darkTheme ? "#1f2c41" : "#deebff")
                            : "transparent"
                    }
                    Accessible.name: text
                    icon.source: profileIconSource
                    icon.color: highlighted ? Kirigami.Theme.highlightedTextColor : modelData.color
                    contentItem: RowLayout {
                        spacing: Kirigami.Units.largeSpacing
                        Kirigami.Icon {
                            Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                            Layout.preferredHeight: Layout.preferredWidth
                            isMask: true
                            source: profileRow.profileIconSource
                            color: profileRow.modelData.color
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            QQC.Label {
                                text: profileRow.text
                                color: Kirigami.Theme.textColor
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }
                            QQC.Label {
                                objectName: "drawerProfileSubtitle-" + profileRow.modelData.id
                                visible: text.length > 0
                                text: profileRow.profileSubtitle
                                color: Kirigami.Theme.textColor
                                opacity: 0.7
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }
                        }
                    }
                    onClicked: {
                        root.profiles.active = modelData.id
                        root.globalDrawer.choosingProfile = false
                    }
                }
            },
            QQC.ItemDelegate {
                id: drawerManage
                objectName: "drawerManageProfiles"
                Layout.fillWidth: true
                visible: root.globalDrawer.choosingProfile
                text: qsTr("Manage")
                contentItem: QQC.Label {
                    text: drawerManage.text
                    leftPadding: Kirigami.Units.gridUnit * 3
                    color: {
                        const bg = Kirigami.Theme.backgroundColor
                        return 0.2126 * bg.r + 0.7152 * bg.g + 0.0722 * bg.b < 0.5 ? "#e68c14" : "#237bff"
                    }
                    verticalAlignment: Text.AlignVCenter
                }
                Accessible.name: text
                onClicked: {
                    root.globalDrawer.close()
                    root.pageStack.layers.push(profilesPage)
                }
            },
            Repeater {
                id: compactDrawerRepeater
                model: !root.globalDrawer.isMenu && !root.globalDrawer.choosingProfile
                       ? root.globalDrawer.compactActions : []
                delegate: QQC.ItemDelegate {
                    id: compactDrawerAction
                    required property var modelData
                    required property int index
                    readonly property var tAction: modelData
                    readonly property url bundledIcon: {
                        if (modelData === openMapsAction)
                            return Qt.resolvedUrl("drawer-open-maps.svg")
                        if (modelData === osmNotesAction || modelData === osmPoiEditsAction)
                            return Qt.resolvedUrl("drawer-edit.svg")
                        if (modelData === profilesAction)
                            return Qt.resolvedUrl("drawer-profiles.svg")
                        if (modelData === languageAction)
                            return Qt.resolvedUrl("drawer-language.svg")
                        return ""
                    }
                    objectName: "compactDrawerAction-" + modelData.objectName
                    Layout.fillWidth: true
                    Layout.preferredHeight: visible ? 50 : 0
                    visible: modelData.visible
                    enabled: modelData.enabled
                    text: modelData.text
                    icon.name: modelData.icon.name
                    icon.source: modelData.icon.source
                    icon.color: modelData.icon.color
                    checked: modelData.checked
                    highlighted: checked
                    contentItem: RowLayout {
                        spacing: 16
                        Kirigami.Icon {
                            objectName: compactDrawerAction.objectName + "-icon"
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            source: compactDrawerAction.bundledIcon.toString().length ? compactDrawerAction.bundledIcon
                                    : compactDrawerAction.icon.source.toString().length ? compactDrawerAction.icon.source
                                    : compactDrawerAction.icon.name
                            isMask: true
                            color: compactDrawerAction.enabled ? root.globalDrawer.actionIconColor
                                                               : root.globalDrawer.foreground
                        }
                        QQC.Label {
                            objectName: compactDrawerAction.objectName + "-label"
                            Layout.fillWidth: true
                            text: compactDrawerAction.text
                            color: compactDrawerAction.enabled ? compactDrawerAction.palette.buttonText
                                                               : root.globalDrawer.foreground
                            elide: Text.ElideRight
                            opacity: compactDrawerAction.enabled ? 1 : 0.55
                        }
                    }
                    Accessible.name: Primitives.MnemonicData.plainTextLabel
                    Primitives.MnemonicData.enabled: enabled && visible
                    Primitives.MnemonicData.controlType: Primitives.MnemonicData.MenuItem
                    Primitives.MnemonicData.label: text
                    Accessible.onPressAction: {
                        if (enabled && visible)
                            clicked()
                    }
                    Shortcut {
                        sequence: compactDrawerAction.Primitives.MnemonicData.sequence
                        enabled: compactDrawerAction.enabled && compactDrawerAction.visible
                        onActivated: compactDrawerAction.clicked()
                    }
                    activeFocusOnTab: true
                    onActiveFocusChanged: if (activeFocus) root.globalDrawer.ensureVisible(compactDrawerAction)
                    onClicked: {
                        modelData.trigger()
                        if (root.globalDrawer.resetMenuOnTriggered)
                            root.globalDrawer.resetMenu()
                    }
                    function focusAdjacent(direction) {
                        for (let i = index + direction; i >= 0 && i < compactDrawerRepeater.count; i += direction) {
                            const row = compactDrawerRepeater.itemAt(i)
                            if (row && row.visible && row.enabled) {
                                row.forceActiveFocus()
                                return
                            }
                        }
                        nextItemInFocusChain(direction > 0).forceActiveFocus()
                    }
                    Keys.onDownPressed: event => { focusAdjacent(1); event.accepted = true }
                    Keys.onUpPressed: event => { focusAdjacent(-1); event.accepted = true }
                    Keys.onReturnPressed: event => { clicked(); event.accepted = true }
                    Keys.onEnterPressed: event => { clicked(); event.accepted = true }
                    Keys.onSpacePressed: event => { clicked(); event.accepted = true }
                }
            }
        ]
        handleOpenIcon.name: ""
        handleOpenIcon.source: Qt.resolvedUrl(header.darkTheme ? "drawer-close-dark.svg" : "drawer-close-light.svg")
        handleClosedIcon.name: ""
        handleClosedIcon.source: Qt.resolvedUrl(root.palette.window.hslLightness < 0.5
                                                ? "menu-dark.svg" : "menu.svg")
        readonly property var compactActions: [markersAction, myPlacesAction, searchAction, routeAction, configureMapAction,
                      downloadsAction, travelAction, measureRouteAction, weatherAction,
                      dashboardAction, parkingAction, recordAction, openMapsAction]
                  .concat([astronomyAction, mediaNotesAction, osmNotesAction, osmPoiEditsAction, osmBulkUploadAction,
                  placeBackupAction, cloudBackupAction, navigationInfoAction, heartRateSensorAction,
                  obd2AdapterAction, aisReceiverAction, settingsAction, profilesAction,
                  pluginsAction, storageAction, languageAction, helpAction])
        actions: choosingProfile || !isMenu ? [] :
                  [desktopProfileAction, dashboardAction, searchAction, routeAction, myPlacesAction, markersAction,
                      measureRouteAction, parkingAction, recordAction, configureMapAction, downloadsAction,
                      openMapsAction, weatherAction, travelAction]
                  .concat([astronomyAction, mediaNotesAction, osmNotesAction, osmPoiEditsAction, osmBulkUploadAction,
                  placeBackupAction, cloudBackupAction, navigationInfoAction, heartRateSensorAction,
                  obd2AdapterAction, aisReceiverAction, settingsAction, profilesAction,
                  pluginsAction, storageAction, languageAction, helpAction])
    }

    Kirigami.Action {
        id: desktopProfileAction
        objectName: "desktopProfileAction"
        text: qsTr("Switch profile: %1").arg(root.globalDrawer.title)
        enabled: root.profiles !== null
        onTriggered: desktopProfileMenu.open()
    }

    QQC.Menu {
        id: desktopProfileMenu
        objectName: "desktopProfileMenu"
        parent: root.contentItem
        x: 0
        y: Kirigami.Units.gridUnit * 2
        Instantiator {
            model: root.profiles?.profiles.filter(profile => profile.available) ?? []
            delegate: QQC.MenuItem {
                required property var modelData
                objectName: "desktopProfile-" + modelData.id
                text: modelData.label
                checkable: true
                checked: root.profiles.active === modelData.id
                onTriggered: root.profiles.active = modelData.id
            }
            onObjectAdded: (index, object) => desktopProfileMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => desktopProfileMenu.removeItem(object)
        }
    }

    Kirigami.Action {
        id: languageAction
        objectName: "displayLanguageAction"
        text: qsTr("Display language")
        icon.name: "preferences-desktop-locale"
        onTriggered: {
            if (!root.globalDrawer.isMenu && root.globalDrawer.visible) {
                root.globalDrawer.openDisplayLanguageAfterClose = true
                root.globalDrawer.close()
            } else {
                languageDialog.open()
            }
        }
    }

    DisplayLanguageDialog {
        id: languageDialog
        compactLayout: !root.globalDrawer.isMenu
        preferredLocale: localeSettings.preferredLocale
        onLocaleConfirmed: locale => {
            localeSettings.preferredLocale = locale
            localeSettings.sync()
            root.showPassiveNotification(qsTr("Restart osmlin to apply the display language."))
        }
    }

    Kirigami.Action {
        id: storageAction
        objectName: "storageAction"
        text: qsTr("Data storage")
        icon.name: "drive-harddisk"
        visible: root.storageLocation !== null
        onTriggered: root.pageStack.layers.push(storagePage)
    }

    Component {
        id: storagePage
        StorageLocationPage {
            objectName: "storageLocationPage"
            storage: root.storageLocation
            onRestartRequested: {
                if (root.backgroundBusy) {
                    root.showPassiveNotification(qsTr("Stop navigation, recording and downloads before changing storage."))
                    return
                }
                root.restartForStorage = true
                Qt.quit()
            }
            onCloseRequested: {
                root.pageStack.layers.pop()
                if (root.firstRun && !root.firstRunStorageFromMaps)
                    firstRunDialog.open()
                root.firstRunStorageFromMaps = false
            }
        }
    }

    Kirigami.Action {
        id: helpAction
        objectName: "helpAction"
        text: qsTr("Help")
        icon.name: root.globalDrawer.isMenu ? "help-contents" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-help-dark.svg") : Qt.resolvedUrl("drawer-help-light.svg")
        onTriggered: root.pageStack.layers.push(helpPage)
    }

    Component {
        id: helpPage
        HelpPage {
            help: root.helpContent
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    Kirigami.Action {
        id: aisReceiverAction
        objectName: "aisReceiverAction"
        text: qsTr("AIS receiver")
        icon.name: "network-connect"
        visible: root.aisActive
        onTriggered: root.pageStack.layers.push(aisReceiverPage)
    }
    Component {
        id: aisReceiverPage
        AisReceiverPage {
            receiver: root.aisReceiver
            receiverAvailable: root.aisActive
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    onAisActiveChanged: {
        if (!aisActive && aisReceiver)
            aisReceiver.enabled = false
    }

    Binding {
        target: root.obd2Adapter
        property: "enabled"
        value: root.vehicleMetricsActive
        when: root.obd2Adapter !== null
        restoreMode: Binding.RestoreNone
    }

    Kirigami.Action {
        id: obd2AdapterAction
        objectName: "obd2AdapterAction"
        text: qsTr("Vehicle metrics")
        icon.name: "car"
        visible: root.vehicleMetricsActive
        onTriggered: root.pageStack.layers.push(obd2AdapterPage)
    }

    Component {
        id: obd2AdapterPage
        Obd2AdapterPage {
            adapter: root.obd2Adapter
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    Binding {
        target: root.heartRateSensor
        property: "enabled"
        value: root.heartRateActive
        when: root.heartRateSensor !== null
        restoreMode: Binding.RestoreNone
    }

    Binding {
        target: root.antHeartRateSensor
        property: "enabled"
        value: root.heartRateActive
        when: root.antHeartRateSensor !== null
        restoreMode: Binding.RestoreNone
    }

    Binding {
        target: root.cyclingSensor
        property: "enabled"
        value: root.heartRateActive
        when: root.cyclingSensor !== null
        restoreMode: Binding.RestoreNone
    }

    Binding {
        target: root.runningSensor
        property: "enabled"
        value: root.heartRateActive
        when: root.runningSensor !== null
        restoreMode: Binding.RestoreNone
    }

    Binding {
        target: root.powerSensor
        property: "enabled"
        value: root.heartRateActive
        when: root.powerSensor !== null
        restoreMode: Binding.RestoreNone
    }

    Binding {
        target: root.temperatureSensor
        property: "enabled"
        value: root.heartRateActive
        when: root.temperatureSensor !== null
        restoreMode: Binding.RestoreNone
    }

    Kirigami.Action {
        id: heartRateSensorAction
        objectName: "heartRateSensorAction"
        text: qsTr("External sensors")
        icon.name: "preferences-system-bluetooth"
        visible: root.heartRateActive
        onTriggered: root.pageStack.layers.push(heartRateSensorPage)
    }

    Component {
        id: heartRateSensorPage
        HeartRateSensorPage {
            sensor: root.heartRateSensor
            antSensor: root.antHeartRateSensor
            cyclingSensor: root.cyclingSensor
            runningSensor: root.runningSensor
            powerSensor: root.powerSensor
            temperatureSensor: root.temperatureSensor
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    Binding {
        target: root.navigationInfo
        property: "pluginEnabled"
        value: root.accessibilityActive
        when: root.navigationInfo !== null
        restoreMode: Binding.RestoreNone
    }

    Connections {
        target: root.navigationInfo
        function onAnnounce(message) {
            if (message && !navigationInfoDialog.visible)
                root.showPassiveNotification(message)
        }
    }

    onAccessibilityActiveChanged: {
        if (!accessibilityActive) {
            accessibleLocationDialog.close()
            navigationInfoDialog.close()
        }
    }

    Kirigami.Action {
        id: navigationInfoAction
        objectName: "navigationInfoAction"
        text: qsTr("Navigation information")
        icon.name: "preferences-desktop-accessibility"
        visible: root.accessibilityActive
        onTriggered: {
            root.location?.startUpdates()
            navigationInfoDialog.open()
        }
    }

    NavigationInfoDialog {
        id: navigationInfoDialog
        parent: QQC.Overlay.overlay
        info: root.navigationInfo
        compactLayout: !root.globalDrawer.isMenu
    }

    QQC.Dialog {
        id: accessibleLocationDialog
        objectName: "accessibleLocationDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 20)
        modal: true
        title: qsTr("My location")
        onOpened: accessibleShowPosition.forceActiveFocus(Qt.PopupFocusReason)

        contentItem: ColumnLayout {
            QQC.Button {
                id: accessibleShowPosition
                objectName: "accessibleShowPosition"
                Layout.fillWidth: true
                text: qsTr("Show your position")
                Accessible.name: text
                onClicked: {
                    accessibleLocationDialog.close()
                    root.location?.recenter()
                }
            }
            QQC.Button {
                objectName: "accessibleShowLocationDetails"
                Layout.fillWidth: true
                text: qsTr("Show details")
                Accessible.name: text
                onClicked: {
                    accessibleLocationDialog.close()
                    navigationInfoAction.trigger()
                }
            }
        }
    }

    Kirigami.Action {
        id: pluginsAction
        objectName: "pluginsAction"
        text: qsTr("Plugins")
        icon.name: root.globalDrawer.isMenu ? "preferences-plugin" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-plugins-dark.svg") : Qt.resolvedUrl("drawer-plugins-light.svg")
        visible: root.plugins !== null
        onTriggered: root.pageStack.layers.push(pluginsPage)
    }

    Component {
        id: pluginsPage
        PluginsPage {
            plugins: root.plugins
            pluginPackages: root.pluginPackages
            compactLayout: !root.globalDrawer.isMenu
            onDetailsRequested: plugin => root.pageStack.layers.push(pluginDetailsPage, { plugin: plugin })
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    Component {
        id: pluginDetailsPage
        PluginDetailsPage {
            plugins: root.plugins
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    Kirigami.Action {
        id: parkingAction
        objectName: "parkingAction"
        text: qsTr("Parking position")
        icon.name: "car"
        visible: root.parkingActive && root.favorites?.parking.location !== undefined
        onTriggered: root.showSavedPlace(root.favorites.parking.location, text, "", true)
    }

    function openTravelGuide() {
        if (travelGuide)
            root.pageStack.layers.push(travelGuidePage)
    }

    Kirigami.Action {
        id: travelAction
        objectName: "travelGuideAction"
        text: qsTr("Travel guides")
        icon.name: root.globalDrawer.isMenu ? "help-contents" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-travel-dark.svg") : Qt.resolvedUrl("drawer-travel-light.svg")
        visible: root.travelGuide !== null
        onTriggered: root.openTravelGuide()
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

    Kirigami.Action {
        id: weatherAction
        objectName: "weatherAction"
        text: qsTr("Weather")
        icon.name: root.globalDrawer.isMenu ? "weather-few-clouds" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-weather-dark.svg") : Qt.resolvedUrl("drawer-weather-light.svg")
        visible: root.weatherActive
        onTriggered: weatherDialog.open()
    }

    WeatherForecastDialog {
        id: weatherDialog
        parent: QQC.Overlay.overlay
        compactLayout: !root.globalDrawer.isMenu
        forecast: root.weather
        mapCenter: map.center
        downloads: root.downloads
    }

    Kirigami.Action {
        id: placeBackupAction
        objectName: "placeBackupAction"
        text: qsTr("Backup and restore")
        icon.name: root.globalDrawer.isMenu ? "document-export" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-backup-dark.svg") : Qt.resolvedUrl("drawer-backup-light.svg")
        visible: root.placeBackup !== null
        onTriggered: placeBackupDialog.open()
    }

    PlaceBackupDialog {
        id: placeBackupDialog
        parent: QQC.Overlay.overlay
        backup: root.placeBackup
        onClosed: {
            if (root.firstRunRestoring) {
                root.firstRunRestoring = false
                if (root.firstRun)
                    firstRunDialog.open()
            }
        }
    }

    function openExternalBackup(file, name) {
        placeBackupDialog.externalFile = file
        placeBackupDialog.externalName = name
        placeBackupDialog.open()
    }

    Kirigami.Action {
        id: cloudBackupAction
        objectName: "cloudBackupAction"
        text: qsTr("OsmAnd Cloud")
        icon.name: "folder-cloud"
        visible: root.cloudBackup !== null
        onTriggered: root.pageStack.layers.push(cloudBackupPage)
    }

    Component {
        id: cloudBackupPage
        CloudBackupPage {
            backup: root.cloudBackup
            onCloseRequested: {
                root.pageStack.layers.pop()
                if (root.firstRunRestoring) {
                    root.firstRunRestoring = false
                    if (root.firstRun)
                        firstRunDialog.open()
                }
            }
        }
    }

    Kirigami.Action {
        id: mediaNotesAction
        objectName: "mediaNotesAction"
        text: qsTr("Audio/video notes")
        icon.name: "camera-photo"
        visible: root.mediaNotesActive
        onTriggered: root.pageStack.layers.push(mediaNotesPage)
    }

    Component {
        id: mediaNotesPage
        MediaNotesPage {
            mediaNotes: root.mediaNotes
            favorites: root.favorites
            sortReference: root.location?.coordinate.isValid
                ? Qt.point(root.location.coordinate.longitude, root.location.coordinate.latitude) : map.center
            onCloseRequested: root.pageStack.layers.pop()
            onMapRequested: location => {
                root.pageStack.layers.clear()
                map.showPlace(location)
            }
        }
    }

    MediaCaptureDialog {
        id: mediaCaptureDialog
        capture: root.mediaCapture
    }

    Kirigami.Action {
        id: osmBulkUploadAction
        objectName: "osmBulkUploadAction"
        text: qsTr("Upload OpenStreetMap drafts")
        icon.name: "cloud-upload"
        visible: root.editingActive && root.osmBulkUpload !== null
        onTriggered: root.pageStack.layers.push(osmBulkUploadPage)
    }

    Component {
        id: osmBulkUploadPage
        OsmBulkUploadPage {
            upload: root.osmBulkUpload
            notes: root.osmNotes
            edits: root.osmPoiEdits
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    Kirigami.Action {
        id: osmNotesAction
        objectName: "osmNotesAction"
        text: qsTr("OpenStreetMap notes")
        icon.name: "document-edit"
        visible: root.editingActive && root.osmNotes !== null
        onTriggered: root.pageStack.layers.push(osmNotesPage, { noteId: "" })
    }

    Component {
        id: osmNotesPage
        OsmNotesPage {
            notes: root.osmNotes
            onCloseRequested: root.pageStack.layers.pop()
            onMapRequested: location => {
                root.pageStack.layers.clear()
                map.showPlace(location)
            }
        }
    }

    Kirigami.Action {
        id: osmPoiEditsAction
        objectName: "osmPoiEditsAction"
        text: qsTr("OpenStreetMap edits")
        icon.name: "document-edit"
        visible: root.editingActive && root.osmPoiEdits !== null
        onTriggered: root.pageStack.layers.push(osmPoiEditsPage)
    }

    Component {
        id: osmPoiEditsPage
        OsmPoiEditsPage {
            edits: root.osmPoiEdits
            onCloseRequested: root.pageStack.layers.pop()
            onEditRequested: draft => poiEditor.showFor(draft)
            onShowOnMap: location => {
                root.pageStack.layers.clear()
                map.showPlace(location)
            }
        }
    }

    OsmPoiEditor {
        id: poiEditor
        edits: root.osmPoiEdits
        onSaved: {
            placePanel.dismiss()
            root.showPassiveNotification(qsTr("OpenStreetMap draft saved"))
        }
    }

    QQC.Dialog {
        id: deleteOsmPoi
        property var source: ({})
        anchors.centerIn: QQC.Overlay.overlay
        title: qsTr("Mark this point for deletion?")
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onAccepted: {
            if (root.osmPoiEdits.markDeleted(source))
                placePanel.dismiss()
            else
                root.showPassiveNotification(root.osmPoiEdits.error)
        }
    }

    QQC.Dialog {
        id: newOsmNote
        objectName: "newOsmNote"
        property point location
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 26)
        modal: true
        title: qsTr("Open an OpenStreetMap note")
        onOpened: osmNoteText.forceActiveFocus()

        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("Describe the map problem. The note will be saved as a local draft.")
                wrapMode: Text.Wrap
            }
            QQC.TextField {
                id: osmNoteText
                objectName: "newOsmNoteText"
                Layout.fillWidth: true
                placeholderText: qsTr("Map problem")
                Accessible.name: placeholderText
                maximumLength: 1000
            }
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "saveNewOsmNote"
                text: qsTr("Save draft")
                enabled: osmNoteText.text.trim().length > 0
                onClicked: {
                    if (root.osmNotes.saveDraft("", newOsmNote.location, "CREATE", osmNoteText.text)) {
                        newOsmNote.close()
                        placePanel.dismiss()
                    } else {
                        root.showPassiveNotification(root.osmNotes.error)
                    }
                }
            }
            QQC.Button {
                text: qsTr("Cancel")
                onClicked: newOsmNote.close()
            }
        }
    }

    Component {
        id: travelGuidePage
        TravelGuidePage {
            id: guides
            property var returnContext: null
            guide: root.travelGuide
            downloads: root.downloads
            mapCenter: map.center
            compactLayout: !root.globalDrawer.isMenu
            onCloseRequested: root.pageStack.layers.pop()
            onArticleChosen: article => root.pageStack.layers.push(travelArticlePage, {article: article, guides: guides})
            onSavedArticleRemoved: article => root.showPassiveNotification(
                qsTr("Article removed"), "long", qsTr("Undo"), () => root.travelGuide.setSaved(article, true))
            Component.onCompleted: {
                if (returnContext) {
                    const context = returnContext
                    returnContext = null
                    if (context.guide) {
                        guides.selectedTab = context.guide.tab
                        guides.searchText = context.guide.query
                    }
                    const articles = context.articles || [context]
                    Qt.callLater(() => {
                        for (const entry of articles)
                            root.pageStack.layers.push(travelArticlePage,
                                {article: entry.article, language: entry.language, guides: guides,
                                 restoredScrollY: entry.scrollY ?? -1})
                    })
                }
            }
        }
    }

    Component {
        id: travelArticlePage
        TravelArticlePage {
            id: articlePage
            required property TravelGuidePage guides
            guide: root.travelGuide
            wikipediaDownloadsAvailable: root.downloads !== null
            onCloseRequested: root.pageStack.layers.pop()
            onMapRequested: (location, title, detail) => {
                root.travelReturnContext = root.captureTravelContext()
                root.showSavedPlace(location, title, detail, false)
            }
            onWikipediaDownloadRequested: (location, title) => root.openWikipediaDownloads(location, title)
            onMapDownloadRequested: (location, title) => {
                root.downloads.selectStandardMapAt(location, title)
                root.pageStack.layers.push(offlineMapsPage)
            }
            onLinkedArticleRequested: article => root.pageStack.layers.push(travelArticlePage,
                {article: article, guides: articlePage.guides})
            onLinkedLocationRequested: target => {
                root.travelReturnContext = root.captureTravelContext()
                root.openGeoLink(target)
            }
            onLinkedWaypointRequested: (target, title) => {
                root.travelReturnContext = root.captureTravelContext()
                const row = root.travelGuide.saveArticleTrack(root.tracks, title)
                if (row < 0 || !root.tracks.setShown(row, true)) {
                    root.showPassiveNotification(qsTr("Could not save the article GPX."))
                    root.travelReturnContext = null
                    return
                }
                root.openGeoLink(target)
            }
            onLinkedWikipediaRequested: (location, title, reference) => root.openWikipedia(location, title, reference,
                root.captureTravelContext())
            onLinkedTrackRequested: title => {
                const row = root.travelGuide.saveArticleTrack(root.tracks, title)
                if (row < 0) {
                    root.showPassiveNotification(qsTr("Could not save the article GPX."))
                    return
                }
                root.pageStack.layers.push(trackOverviewPage, {
                    trackRow: row,
                    title: title,
                    travelContext: root.captureTravelContext()
                })
            }
            onParentRequested: title => {
                articlePage.guides.searchFor(title)
                root.pageStack.layers.pop(articlePage.guides)
            }
        }
    }

    function launchShortcut(id) {
        if (id === "start_recording") {
            if (root.recordingAvailable)
                recordingDialog.open()
        } else if (id === "my_places") {
            root.openMyPlaces(root.myPlacesTab)
        } else if (map.mapsLoading) {
            root.pendingShortcut = id
        } else if (!map.mapName.length) {
            root.showPassiveNotification(qsTr("Open an offline map first."))
        } else if (id === "search") {
            root.pageStack.layers.push(searchPage)
        } else if (id === "navigate_to") {
            routeAction.trigger()
        } else if (id === "navigate_to_home" || id === "navigate_to_work") {
            const home = id === "navigate_to_home"
            const target = root.favorites?.specialLocation(home ? "home" : "work")
            if (target === undefined || target === null) {
                root.showPassiveNotification(home ? qsTr("No home location is saved.")
                                                  : qsTr("No work location is saved."))
            } else {
                root.location?.startUpdates()
                map.routeToPlace(target)
            }
        }
    }

    function applyApplicationProfile() {
        const id = root.profiles?.routingProfile
        map.routePlanner.autoFollowProfile = root.profiles?.active ?? ""
        if (!map.routePlanner.guiding && !map.routePlanner.guidancePaused && root.profiles?.active !== "default")
            map.routePlanner.selectedApplicationProfile = root.profiles?.active ?? ""
    }

    Connections {
        target: root.profiles
        function onActiveChanged() { root.applyApplicationProfile() }
    }

    Kirigami.Action {
        id: settingsAction
        objectName: "settingsAction"
        text: qsTr("Settings")
        icon.name: "configure"
        onTriggered: root.pageStack.layers.push(settingsLandingPage)
    }

    Component {
        id: settingsLandingPage
        SettingsLandingPage {
            activeProfile: root.profiles?.profiles.find(profile => profile.id === root.profiles.active)
            localBackupAvailable: placeBackupAction.visible
            cloudAvailable: cloudBackupAction.visible
            onCloseRequested: root.pageStack.layers.pop()
            onGlobalRequested: root.pageStack.layers.push(globalPreferencesPage)
            onConfigureRequested: profilesAction.trigger()
            onManageRequested: root.pageStack.layers.push(profilesPage, {showAvailableProfiles: true})
            onLocalBackupRequested: placeBackupAction.trigger()
            onCloudRequested: cloudBackupAction.trigger()
        }
    }

    Component {
        id: globalPreferencesPage
        GlobalPreferencesPage {
            profiles: root.profiles
            storageAvailable: storageAction.visible
            onCloseRequested: root.pageStack.layers.pop()
            onLanguageRequested: languageAction.trigger()
            onStorageRequested: storageAction.trigger()
        }
    }

    Kirigami.Action {
        id: profilesAction
        objectName: "profilesAction"
        text: qsTr("App profiles")
        icon.name: "preferences-system"
        visible: root.profiles !== null
        onTriggered: root.pageStack.layers.push(profilesPage)
    }

    Component {
        id: profilesPage
        ProfilesPage {
            profiles: root.profiles
            mapView: map
            compactLayout: !root.globalDrawer.isMenu
            orientationModes: root.orientationModes
            onCloseRequested: root.pageStack.layers.pop()
            onConfigureWidgetsRequested: root.pageStack.layers.push(widgetsPage)
            onConfigureQuickActionsRequested: root.pageStack.layers.push(quickActionsPage)
            onRoutingOptionsRequested: root.pageStack.layers.push(routeOptionsPage)
            onCoordinateFormatsRequested: root.pageStack.layers.push(coordinateFormatsPage)
            onScreenControlRequested: durations => root.pageStack.layers.push(screenControlPage, { durations })
            onImportProfilesRequested: profilePicker.open()
            onExportProfileRequested: profileExport.openForActiveProfile()
        }
    }

    Component {
        id: screenControlPage
        ScreenControlPage {
            profiles: root.profiles
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    FileDialog {
        id: profilePicker
        objectName: "profileBackupPicker"
        title: qsTr("Import app profiles")
        nameFilters: [qsTr("OsmAnd backups (*.osf *.osf.zip)")]
        onAccepted: {
            profileImportChoice.open()
        }
    }

    QQC.Dialog {
        id: profileImportChoice
        objectName: "profileImportChoice"
        title: qsTr("Import app profiles")
        modal: true
        width: Math.min(root.width - 24, 420)
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            QQC.Label {
                text: qsTr("When profiles already exist, create copies or skip them. Existing profiles are not changed.")
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            QQC.Button {
                objectName: "copyConflictingProfiles"
                text: qsTr("Create copies")
                onClicked: {
                    profileImportChoice.close()
                    const error = root.profiles.importProfiles(profilePicker.selectedFile)
                    root.showPassiveNotification(error || qsTr("App profiles imported."))
                }
            }
            QQC.Button {
                objectName: "skipConflictingProfiles"
                text: qsTr("Skip existing profiles")
                onClicked: {
                    profileImportChoice.close()
                    const error = root.profiles.importProfilesSkippingConflicts(profilePicker.selectedFile)
                    root.showPassiveNotification(error || qsTr("App profiles imported; existing profiles skipped."))
                }
            }
        }
    }

    FileDialog {
        id: profileExport
        objectName: "profileBackupExport"
        title: qsTr("Export current profile")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("OsmAnd backups (*.osf)")]
        defaultSuffix: "osf"
        function openForActiveProfile() {
            const active = root.profiles?.active
            const label = root.profiles?.profiles.find(profile => profile.id === active)?.label
                          ?? active ?? "profile"
            const folder = currentFolder.toString().replace(/\/$/, "")
            currentFile = folder + "/" + encodeURIComponent(label.replace(/[\\/]/g, "_")) + ".osf"
            open()
        }
        onAccepted: {
            const error = root.profiles.exportProfile(selectedFile)
            root.showPassiveNotification(error || qsTr("App profile saved."))
        }
    }

    Component {
        id: coordinateFormatsPage
        CoordinateFormatsPage {
            profiles: root.profiles
            example: map.center
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    Component {
        id: quickActionsPage
        Kirigami.ScrollablePage {
            id: quickSettings
            objectName: "quickActionsPage"
            title: qsTr("Quick actions")
            actions: Kirigami.Action {
                text: qsTr("Back")
                icon.name: "go-previous"
                onTriggered: root.pageStack.layers.pop()
            }
            ColumnLayout {
                QQC.Switch {
                    objectName: "quickActionsEnabled"
                    text: qsTr("Show quick action button")
                    checked: root.profiles.quickActionsEnabled
                    onToggled: root.profiles.quickActionsEnabled = checked
                }
                QQC.Label { text: qsTr("Keyboard and controller buttons"); font.bold: true }
                QQC.ComboBox {
                    objectName: "inputDeviceProfile"
                    Layout.fillWidth: true
                    model: [
                        { id: "keyboard", name: qsTr("Keyboard") },
                        { id: "parrot", name: qsTr("Parrot") },
                        { id: "wunderlinq", name: qsTr("WunderLINQ") }
                    ]
                    textRole: "name"
                    valueRole: "id"
                    currentIndex: model.findIndex(device => device.id === root.profiles.inputDeviceProfile)
                    onActivated: root.profiles.setInputDeviceProfile(currentValue)
                }
                QQC.Label {
                    visible: root.profiles.inputDeviceProfile === "wunderlinq"
                    text: qsTr("Opening the WunderLINQ data grid is not supported on Linux.")
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Repeater {
                    model: root.keyboardKeys
                    delegate: RowLayout {
                        required property var modelData
                        QQC.Label { text: parent.modelData.name; Layout.preferredWidth: 60 }
                        QQC.ComboBox {
                            objectName: "keyboardAction-" + parent.modelData.key
                            Layout.fillWidth: true
                            model: root.keyboardChoices
                            textRole: "name"
                            valueRole: "id"
                            currentIndex: root.keyboardChoices.findIndex(choice =>
                                choice.id === root.profiles.keyboardActions[parent.modelData.key])
                            onActivated: root.profiles.setKeyboardAction(parent.modelData.key, currentValue)
                        }
                    }
                }
                Repeater {
                    model: root.profiles.quickActions
                    delegate: RowLayout {
                        id: quickActionRow
                        required property string modelData
                        required property int index
                        QQC.Label { text: root.quickActionName(parent.modelData); Layout.fillWidth: true }
                        QQC.Label {
                            text: "☰"
                            Accessible.name: qsTr("Drag to reorder %1").arg(quickActionRow.modelData)
                            Layout.preferredWidth: 48
                            Layout.preferredHeight: 48
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            MouseArea {
                                objectName: "quickActionDrag-" + quickActionRow.modelData
                                anchors.fill: parent
                                preventStealing: true
                                property real pressY: 0
                                onPressed: mouse => pressY = mapToItem(quickSettings.contentItem, mouse.x, mouse.y).y
                                onReleased: mouse => {
                                    const delta = mapToItem(quickSettings.contentItem, mouse.x, mouse.y).y - pressY
                                    const step = quickActionRow.height + quickActionRow.parent.spacing
                                    const target = quickActionRow.index + Math.round(delta / step)
                                    root.profiles.moveQuickActionTo(quickActionRow.modelData, target)
                                }
                            }
                        }
                        QQC.ToolButton {
                            objectName: "quickActionUp-" + parent.modelData
                            text: "↑"
                            enabled: parent.index > 0
                            onClicked: root.profiles.moveQuickAction(parent.modelData, -1)
                        }
                        QQC.ToolButton {
                            objectName: "quickActionDown-" + parent.modelData
                            text: "↓"
                            enabled: parent.index + 1 < root.profiles.quickActions.length
                            onClicked: root.profiles.moveQuickAction(parent.modelData, 1)
                        }
                        QQC.ToolButton {
                            objectName: "quickActionRemove-" + parent.modelData
                            text: "×"
                            Accessible.name: qsTr("Remove %1").arg(root.quickActionName(parent.modelData))
                            onClicked: root.profiles.removeQuickAction(parent.modelData)
                        }
                    }
                }
                Repeater {
model: ["nav.directions", "nav.destination.replace", "nav.destination.add", "nav.intermediate.add",
                            "navDirectionsFrom", "navReplaceDestination", "navAddDestination", "navAddFirstIntermediate"]
                    delegate: QQC.CheckBox {
                        required property string modelData
                        objectName: "quickActionManual-" + modelData
                        visible: root.profiles.quickActions.includes(modelData)
                        text: qsTr("%1: select location manually").arg(root.quickActionName(modelData))
                        checked: {
                            root.profiles.quickActions
                            return root.profiles.navigationQuickActionManual(modelData)
                        }
                        onToggled: root.profiles.setNavigationQuickActionManual(modelData, checked)
                    }
                }
QQC.CheckBox {
objectName: "quickActionConfirmNavigationStop"
                    visible: root.profiles.quickActions.includes("nav.startstop")
                             || root.profiles.quickActions.includes("navigationStartStop")
                    text: qsTr("Confirm before stopping navigation")
                    checked: {
                        root.profiles.quickActions
                        return root.profiles.navigationQuickActionConfirmStop()
                    }
onToggled: root.profiles.setNavigationQuickActionConfirmStop(checked)
}
ColumnLayout {
visible: root.profiles.quickActions.includes("location.simulation")
QQC.Label { text: qsTr("Location simulation"); font.bold: true }
QQC.CheckBox {
objectName: "quickActionSimulationSelected"
text: qsTr("Use selected track")
checked: {
root.profiles.quickActions
return root.profiles.gpxSimulationQuickAction().selected
}
onToggled: {
const options = root.profiles.gpxSimulationQuickAction()
options.selected = checked
root.profiles.setGpxSimulationQuickAction(options)
}
}
QQC.Button {
objectName: "quickActionSimulationChooseTrack"
text: qsTr("Choose GPX track")
onClicked: gpxSimulationSettingsPicker.open()
}
QQC.Button {
objectName: "quickActionSimulationCurrentRecording"
text: qsTr("Use current recording")
onClicked: {
const options = root.profiles.gpxSimulationQuickAction()
options.file = ""
options.current = true
options.selected = true
root.profiles.setGpxSimulationQuickAction(options)
}
}
QQC.Label {
text: {
root.profiles.quickActions
const options = root.profiles.gpxSimulationQuickAction()
return options.current ? qsTr("Current recording") : options.file
}
elide: Text.ElideMiddle
Layout.fillWidth: true
}
QQC.Label { text: qsTr("Speed multiplier") }
QQC.SpinBox {
objectName: "quickActionSimulationSpeed"
from: 2; to: 16; stepSize: 1
value: {
root.profiles.quickActions
return Math.round(root.profiles.gpxSimulationQuickAction().speedup * 2)
}
textFromValue: value => (value / 2).toFixed(1) + "×"
valueFromText: text => Math.round(parseFloat(text) * 2)
onValueModified: {
const options = root.profiles.gpxSimulationQuickAction()
options.speedup = value / 2
root.profiles.setGpxSimulationQuickAction(options)
}
}
QQC.Label { text: qsTr("Skip distance (m)") }
QQC.SpinBox {
objectName: "quickActionSimulationCutoff"
from: 0; to: 1000000; stepSize: 10; editable: true
value: {
root.profiles.quickActions
return root.profiles.gpxSimulationQuickAction().cutoff
}
onValueModified: {
const options = root.profiles.gpxSimulationQuickAction()
options.cutoff = value
root.profiles.setGpxSimulationQuickAction(options)
}
}
}
Repeater {
model: ["orientation", "mapstyle.change", "mapsource.change", "mapoverlay.change", "mapunderlay.change"]
                    delegate: ColumnLayout {
                        id: mapActionSettings
                        required property string modelData
                        visible: root.profiles.quickActions.includes(modelData)
                        QQC.Label {
                            text: qsTr("%1 choices").arg(root.quickActionName(mapActionSettings.modelData))
                            font.bold: true
                        }
                        QQC.CheckBox {
                            visible: mapActionSettings.modelData !== "orientation"
                            text: qsTr("Show selection dialog")
                            objectName: "quickActionShowDialog-" + mapActionSettings.modelData
                            checked: {
                                root.profiles.quickActions
                                return root.profiles.mapQuickActionShowsDialog(mapActionSettings.modelData)
                            }
                            onToggled: root.profiles.setMapQuickActionShowsDialog(mapActionSettings.modelData, checked)
                        }
                        Repeater {
                            model: {
                                root.profiles.quickActions
                                return root.profiles.mapQuickActionChoices(mapActionSettings.modelData)
                            }
                            delegate: RowLayout {
                                id: selectedMapActionOption
                                required property string modelData
                                required property int index
                                QQC.Label {
                                    Layout.fillWidth: true
                                    text: {
                                        const option = root.mapActionOptions(mapActionSettings.modelData)
                                                .find(item => item.id === selectedMapActionOption.modelData)
                                        return option ? option.name : selectedMapActionOption.modelData + qsTr(" (unavailable)")
                                    }
                                }
                                QQC.ToolButton {
                                    objectName: "quickActionOptionUp-" + mapActionSettings.modelData + "-" + selectedMapActionOption.modelData
                                    text: "↑"
                                    enabled: selectedMapActionOption.index > 0
                                    onClicked: {
                                        const choices = root.profiles.mapQuickActionChoices(mapActionSettings.modelData)
                                        const index = selectedMapActionOption.index
                                        const value = choices[index]
                                        choices[index] = choices[index - 1]
                                        choices[index - 1] = value
                                        root.profiles.setMapQuickActionChoices(mapActionSettings.modelData, choices)
                                    }
                                }
                                QQC.ToolButton {
                                    objectName: "quickActionOptionDown-" + mapActionSettings.modelData + "-" + selectedMapActionOption.modelData
                                    text: "↓"
                                    enabled: selectedMapActionOption.index + 1 < root.profiles.mapQuickActionChoices(mapActionSettings.modelData).length
                                    onClicked: {
                                        const choices = root.profiles.mapQuickActionChoices(mapActionSettings.modelData)
                                        const index = selectedMapActionOption.index
                                        const value = choices[index]
                                        choices[index] = choices[index + 1]
                                        choices[index + 1] = value
                                        root.profiles.setMapQuickActionChoices(mapActionSettings.modelData, choices)
                                    }
                                }
                            }
                        }
                        Repeater {
                            model: {
                                root.profiles.quickActions
                                const id = mapActionSettings.modelData
                                const options = root.mapActionOptions(id)
                                if (id !== "mapstyle.change")
                                    return options
                                const skiEnabled = root.plugins?.activeIds.includes("skimaps.plugin") ?? false
                                const saved = root.profiles.mapQuickActionChoices(id)
                                return options.filter(option => saved.includes(option.id)
                                    || (option.available && (option.id !== "skimap" || skiEnabled)))
                            }
                            delegate: QQC.CheckBox {
                                required property var modelData
                                objectName: "quickActionOption-" + mapActionSettings.modelData + "-" + modelData.id
                                text: modelData.name + (modelData.available ? "" : qsTr(" (unavailable)"))
                                enabled: modelData.available || checked
                                checked: {
                                    root.profiles.quickActions
                                    return root.profiles.mapQuickActionChoices(mapActionSettings.modelData).includes(modelData.id)
                                }
                                onToggled: {
                                    let choices = root.profiles.mapQuickActionChoices(mapActionSettings.modelData)
                                    if (checked && !choices.includes(modelData.id)) choices.push(modelData.id)
                                    else if (!checked) choices = choices.filter(value => value !== modelData.id)
                                    root.profiles.setMapQuickActionChoices(mapActionSettings.modelData, choices)
                                }
                            }
                        }
                    }
                }
                ColumnLayout {
                    visible: root.profiles.quickActions.includes("tracks.showhide") && root.tracks !== null
                    QQC.Label {
                        text: qsTr("Selected tracks (leave empty to choose each time)")
                        font.bold: true
                    }
                    QQC.CheckBox {
                        objectName: "quickActionTracksAsk"
                        text: qsTr("Choose tracks every time")
                        checked: {
                            root.profiles.quickActions
                            return root.profiles.savedQuickActionOptions("tracks.showhide").ask ?? false
                        }
                        onClicked: root.profiles.setSavedQuickActionOptions("tracks.showhide", { ask: checked })
                    }
                    Repeater {
                        model: root.tracks
                        delegate: QQC.CheckBox {
                            required property string fileName
                            required property string name
                            objectName: "quickActionTrack-" + fileName
                            text: fileName.includes("/") ? fileName : name
                            checked: {
                                root.profiles.quickActions
                                return root.profiles.mapQuickActionChoices("tracks.showhide").includes(fileName)
                            }
                            onClicked: {
                                let choices = root.profiles.mapQuickActionChoices("tracks.showhide")
                                if (checked && !choices.includes(fileName)) choices.push(fileName)
                                else if (!checked) choices = choices.filter(value => value !== fileName)
                                root.profiles.setMapQuickActionChoices("tracks.showhide", choices)
                            }
                        }
                    }
                    QQC.CheckBox {
                        objectName: "quickActionTrack-currentRecording"
                        visible: root.recorder !== null
                        text: qsTr("Current track recording")
                        checked: {
                            root.profiles.quickActions
                            return root.profiles.mapQuickActionChoices("tracks.showhide").includes("@current-recording")
                        }
                        onClicked: {
                            let choices = root.profiles.mapQuickActionChoices("tracks.showhide")
                            if (checked && !choices.includes("@current-recording")) choices.push("@current-recording")
                            else if (!checked) choices = choices.filter(value => value !== "@current-recording")
                            root.profiles.setMapQuickActionChoices("tracks.showhide", choices)
                        }
                    }
                }
                Repeater {
                    model: ["add.favorite", "add.marker", "gpx.add"]
                    delegate: ColumnLayout {
                        id: savedActionSettings
                        required property string modelData
                        visible: root.profiles.quickActions.includes(modelData)
                        function options() { return root.profiles.savedQuickActionOptions(modelData) }
                        function setOption(key, value) {
                            const values = options()
                            values[key] = value
                            root.profiles.setSavedQuickActionOptions(modelData, values)
                        }
                        QQC.Label {
                            text: qsTr("%1 settings").arg(root.quickActionName(savedActionSettings.modelData))
                            font.bold: true
                        }
                        QQC.CheckBox {
                            objectName: "quickActionManualLocation-" + savedActionSettings.modelData
                            text: qsTr("Choose location on map")
                            checked: {
                                root.profiles.quickActions
                                return savedActionSettings.options().manual ?? true
                            }
                            onClicked: savedActionSettings.setOption("manual", checked)
                        }
                        QQC.CheckBox {
                            objectName: "quickActionSavedAutomatic-" + savedActionSettings.modelData
                            visible: savedActionSettings.modelData !== "add.marker"
                            text: savedActionSettings.modelData === "gpx.add" ? qsTr("Use predefined waypoint") : qsTr("Show editor")
                            checked: {
                                root.profiles.quickActions
                                return savedActionSettings.modelData === "gpx.add"
                                    ? (savedActionSettings.options().predefined ?? false)
                                    : (savedActionSettings.options().dialog ?? true)
                            }
                            onClicked: savedActionSettings.setOption(savedActionSettings.modelData === "gpx.add" ? "predefined" : "dialog", checked)
                        }
                        Repeater {
                            model: savedActionSettings.modelData === "gpx.add"
                                   ? [{key: "name", label: qsTr("Name")}, {key: "category", label: qsTr("Group")},
                                      {key: "description", label: qsTr("Description")}, {key: "address", label: qsTr("Address")},
                                      {key: "color", label: qsTr("Color")}, {key: "icon", label: qsTr("Icon")},
                                      {key: "background", label: qsTr("Shape")}]
                                   : savedActionSettings.modelData === "add.favorite"
                                     ? [{key: "name", label: qsTr("Name")}, {key: "category", label: qsTr("Group")},
                                        {key: "color", label: qsTr("Color")}] : []
                            delegate: QQC.TextField {
                                required property var modelData
                                objectName: "quickActionSavedField-" + savedActionSettings.modelData + "-" + modelData.key
                                Layout.fillWidth: true
                                placeholderText: modelData.label
                                Accessible.name: placeholderText
                                text: {
                                    root.profiles.quickActions
                                    return savedActionSettings.options()[modelData.key] ?? ""
                                }
                                onEditingFinished: savedActionSettings.setOption(modelData.key, text)
                            }
                        }
                        QQC.ComboBox {
                            objectName: "quickActionWaypointTrack"
                            visible: savedActionSettings.modelData === "gpx.add"
                            Layout.fillWidth: true
                             model: [{ name: qsTr("Choose track each time"), file: "" }].concat(
                                        root.recorder ? [{ name: qsTr("Current track recording"), file: "@current-recording" }] : []).concat(
                                       root.tracks ? Array.from({length: root.tracks.count}, (_, i) =>
                                           ({ name: root.tracks.fileName(i), file: root.tracks.fileName(i) })) : [])
                            textRole: "name"
                            valueRole: "file"
                            currentIndex: {
                                root.profiles.quickActions
                                return Math.max(0, indexOfValue(savedActionSettings.options().track ?? ""))
                            }
                            onActivated: savedActionSettings.setOption("track", currentValue)
                        }
                    }
                }
                QQC.Label { text: qsTr("Add action") }
                Repeater {
                    model: root.quickActionChoices
                    delegate: QQC.Button {
                        required property var modelData
                        objectName: "quickActionAdd-" + modelData.id
                        text: modelData.name
                        enabled: !root.profiles.quickActions.includes(modelData.id)
                        onClicked: root.profiles.addQuickAction(modelData.id)
                    }
                }
            }
        }
    }

    Component {
        id: widgetsPage
        WidgetsPage {
            profiles: root.profiles
            averageSpeed: root.averageSpeed
            compactLayout: !root.globalDrawer.isMenu
            vehicleMetricsAvailable: root.vehicleMetricsActive
            externalSensorsAvailable: root.heartRateActive
            developmentAvailable: root.developmentActive
            recordingAvailable: root.recordingActive && root.recorder !== null
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    function startMeasurement(location) {
        placePanel.dismiss()
        measurement.reset()
        measurementPanel.inputMode = "append"
        root.measuring = true
        if (location !== undefined)
            measurement.append(location)
    }

    function stopMeasurement() {
        root.measuring = false
        measurement.reset()
    }

    MeasureRoute {
        id: measurement
        objectName: "measurement"
        mapView: map
        applicationProfiles: root.profiles
        pluginPackages: root.pluginPackages
        onChanged: map.setMeasurementOverlay(paths, points, selectedIndex)
    }

    Kirigami.Action {
        id: measureRouteAction
        objectName: "measureRouteAction"
        text: qsTr("Plan a route")
        icon.name: root.globalDrawer.isMenu ? "draw-polyline" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-plan-dark.svg") : Qt.resolvedUrl("drawer-plan-light.svg")
        enabled: map.mapAvailable && !root.measuring && !map.routePlanner.guiding
        onTriggered: root.startMeasurement()
    }

    width: 900
    height: 640
    minimumWidth: 300
    minimumHeight: 360
    visible: true
    title: "osmlin"

    FileDialog {
        id: mapPicker

        title: qsTr("Open offline maps")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("OsmAnd maps (*.obf)")]
        onAccepted: {
            const installed = root.downloads ? root.downloads.installedMaps() : []
            map.openMaps(selectedFiles.concat(installed))
        }
    }

    Connections {
        target: root.downloads
        function onMapInstalled(file) {
            if (file.toString().toLowerCase().endsWith(".otf"))
                root.showPassiveNotification(qsTr("Restart osmlin to use the installed font."))
            if (file.toString().toLowerCase().endsWith(".sqlitedb")) {
                for (const role of [MapView.BaseRaster, MapView.OverlayRaster, MapView.UnderlayRaster]) {
                    if (map.localRasterSource(role).toString() === file.toString())
                        map.setLocalRasterSource(role, file)
                }
            }
            if (file.toString().toLowerCase().endsWith(".obf")
                    && !file.toString().toLowerCase().endsWith(".travel.obf"))
                map.activateInstalledMap(file)
        }
        function onMapRemoved(file) {
            if (file.toString().toLowerCase().endsWith(".otf"))
                root.showPassiveNotification(qsTr("Restart osmlin to apply the font change."))
            if (file.toString().toLowerCase().endsWith(".sqlitedb")) {
                for (const role of [MapView.BaseRaster, MapView.OverlayRaster, MapView.UnderlayRaster]) {
                    if (map.localRasterSource(role).toString() === file.toString())
                        map.setLocalRasterSource(role, "")
                }
            }
            if (file.toString().toLowerCase().endsWith(".obf")
                    && !file.toString().toLowerCase().endsWith(".travel.obf"))
                map.deactivateInstalledMap(file)
        }
    }

    Kirigami.Action {
        id: openMapsAction
        objectName: "openMapsAction"

        text: qsTr("Open maps…")
        icon.name: "document-open"
        shortcut: StandardKey.Open
        onTriggered: mapPicker.open()
    }

    Kirigami.Action {
        id: downloadsAction
        objectName: "offlineMapsAction"

        text: root.downloads?.drawerUpdateCount > 0
              ? qsTr("%1 (%L2)", "Drawer action with the number of available updates")
                    .arg(qsTr("Offline maps")).arg(root.downloads.drawerUpdateCount)
              : qsTr("Offline maps")
        icon.name: root.globalDrawer.isMenu ? "folder-download" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-download-dark.svg") : Qt.resolvedUrl("drawer-download-light.svg")
        visible: root.downloads !== null
        onTriggered: {
            root.downloads.openBrowser()
            root.pageStack.layers.push(offlineMapsPage)
        }
    }

    function openWikipediaDownloads(location, title) {
        root.downloads.view = MapDownloads.AllMaps
        root.downloads.selectWikipediaAt(location, title)
        root.pageStack.layers.push(offlineMapsPage)
    }

    function finishFirstRun() {
        firstRunLocating = false
        firstRunLocationTimer.stop()
        if (firstRun) {
            firstRun = false
            firstRunSettings.setValue("completed", true)
            firstRunSettings.setValue("stage", "welcome")
            firstRunSettings.setValue("nearby", false)
            firstRunSettings.setValue("nearbyPending", false)
            firstRunSettings.sync()
            firstRunCompleted()
        }
        firstRunDialog.close()
    }

    function openFirstRunMaps(useLocation, position) {
        firstRunLocating = false
        firstRunLocationTimer.stop()
        const wasNearby = firstRunNearby || firstRunNearbyFallback
        const selectedPosition = position || (location ? location.coordinate : null)
        firstRunNearby = useLocation && selectedPosition && selectedPosition.isValid
        firstRunNearbyFallback = false
        if (firstRunNearby) {
            firstRunSettings.setValue("latitude", selectedPosition.latitude)
            firstRunSettings.setValue("longitude", selectedPosition.longitude)
            if (!downloads.selectNearbyStandardMaps(Qt.point(selectedPosition.longitude, selectedPosition.latitude))) {
                firstRunNearby = false
                firstRunNearbyFallback = true
            }
        } else if (!firstRunMapsVisited || wasNearby)
            downloads.browseStandardMaps()
        firstRunMapsVisited = true
        firstRunSettings.setValue("stage", "maps")
        firstRunSettings.setValue("nearby", firstRunNearby)
        firstRunSettings.setValue("nearbyPending", firstRunNearbyFallback)
        firstRunSettings.sync()
        firstRunDialog.close()
        pageStack.layers.push(offlineMapsPage)
    }

    function cancelFirstRunNearby() {
        firstRunNearby = false
        firstRunNearbyFallback = false
        firstRunSettings.setValue("nearby", false)
        firstRunSettings.setValue("nearbyPending", false)
        firstRunSettings.sync()
    }

    Timer {
        id: firstRunLocationTimer
        objectName: "firstRunLocationTimer"
        interval: 15000
        onTriggered: {
            root.firstRunLocating = false
            root.firstRunLocationTimedOut = true
        }
    }

    Connections {
        target: root.location
        function onDevicePositionUpdated(coordinate) {
            if (root.firstRunLocating)
                root.openFirstRunMaps(true, coordinate)
        }
        function onUpdatesStopped() {
            if (root.firstRunLocating) {
                root.firstRunLocating = false
                firstRunLocationTimer.stop()
                root.firstRunLocationTimedOut = true
            }
        }
    }

    Connections {
        target: root.downloads
        function onRegionBoundariesChanged() {
            if (!root.firstRun || !root.firstRunNearbyFallback || !root.downloads.regionBoundariesAvailable)
                return
            const point = Qt.point(firstRunSettings.value("longitude", 0), firstRunSettings.value("latitude", 0))
            if (root.downloads.selectNearbyStandardMaps(point)) {
                root.firstRunNearby = true
                root.firstRunNearbyFallback = false
                firstRunSettings.setValue("nearby", true)
                firstRunSettings.setValue("nearbyPending", false)
                firstRunSettings.sync()
            }
        }
    }

    Connections {
        target: root.downloads
        function onMapInstalled(file) {
            if (root.firstRun && root.downloads.isStandardMap(file))
                root.finishFirstRun()
        }
    }

    QQC.Dialog {
        id: firstRunDialog
        objectName: "firstRunDialog"
        anchors.centerIn: QQC.Overlay.overlay
        modal: true
        closePolicy: QQC.Popup.NoAutoClose
        title: qsTr("Get an offline map")
        ColumnLayout {
            width: Math.min(root.width - 64, 400)
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Download a map for offline use, or continue without one.")
            }
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: root.firstRunLocating || root.firstRunLocationTimedOut
                    || (root.location && root.location.message.length > 0)
                text: root.firstRunLocating ? qsTr("Looking for your location…")
                    : root.firstRunLocationTimedOut
                        ? ((root.location?.message ?? "").length
                            ? qsTr("%1 Choose a region manually.").arg(root.location.message)
                            : qsTr("Location unavailable. Choose a region manually."))
                    : (root.location?.message ?? "")
            }
            QQC.Button {
                objectName: "firstRunLocation"
                Layout.fillWidth: true
                text: qsTr("Find maps near me")
                enabled: root.location !== null && !root.firstRunLocating
                onClicked: {
                    root.firstRunLocationTimedOut = false
                    root.firstRunLocating = true
                    if (!root.location.startUpdates()) {
                        root.firstRunLocating = false
                        root.firstRunLocationTimedOut = true
                    } else if (root.firstRunLocating)
                        firstRunLocationTimer.restart()
                }
            }
            QQC.Button {
                objectName: "firstRunManual"
                Layout.fillWidth: true
                text: qsTr("Choose a region")
                onClicked: root.openFirstRunMaps(false)
            }
            QQC.Button {
                objectName: "firstRunStorage"
                Layout.fillWidth: true
                visible: root.storageLocation !== null
                text: qsTr("Choose data storage")
                onClicked: {
                    root.firstRunLocating = false
                    firstRunLocationTimer.stop()
                    root.firstRunStorageFromMaps = false
                    firstRunDialog.close()
                    root.pageStack.layers.push(storagePage)
                }
            }
            QQC.Button {
                objectName: "firstRunRestoreFile"
                Layout.fillWidth: true
                visible: root.placeBackup !== null
                text: qsTr("Restore from file")
                onClicked: {
                    root.firstRunLocating = false
                    firstRunLocationTimer.stop()
                    root.firstRunRestoring = true
                    firstRunDialog.close()
                    placeBackupDialog.open()
                }
            }
            QQC.Button {
                objectName: "firstRunRestoreCloud"
                Layout.fillWidth: true
                visible: root.cloudBackup !== null
                text: qsTr("Restore from OsmAnd Cloud")
                onClicked: {
                    root.firstRunLocating = false
                    firstRunLocationTimer.stop()
                    root.firstRunRestoring = true
                    firstRunDialog.close()
                    root.pageStack.layers.push(cloudBackupPage)
                }
            }
            QQC.Button {
                objectName: "firstRunSkip"
                Layout.fillWidth: true
                text: qsTr("Skip download")
                onClicked: root.finishFirstRun()
            }
        }
    }

    Component.onCompleted: {
        if (firstRun && downloads) {
            Qt.callLater(function() {
                if (firstRunSettings.value("stage", "welcome") === "maps") {
                    root.firstRunNearby = firstRunSettings.value("nearby", false)
                        || firstRunSettings.value("nearbyPending", false)
                    if (root.firstRunNearby) {
                        if (!downloads.selectNearbyStandardMaps(Qt.point(firstRunSettings.value("longitude", 0),
                                                                         firstRunSettings.value("latitude", 0)))) {
                            root.firstRunNearby = false
                            root.firstRunNearbyFallback = true
                            firstRunSettings.setValue("nearby", false)
                            firstRunSettings.setValue("nearbyPending", true)
                            firstRunSettings.sync()
                        } else {
                            firstRunSettings.setValue("nearby", true)
                            firstRunSettings.setValue("nearbyPending", false)
                            firstRunSettings.sync()
                        }
                    } else
                        downloads.browseStandardMaps()
                    root.firstRunMapsVisited = true
                    root.pageStack.layers.push(offlineMapsPage)
                } else {
                    firstRunDialog.open()
                }
            })
        } else if (openDashboardOnStartup && profiles?.dashboardEntry === "dashboard") {
            Qt.callLater(function() {
                if (root.pageStack.layers.depth === 1)
                    dashboardAction.trigger()
            })
        }
    }

    Component {
        id: offlineMapsPage

        OfflineMapsPage {
            downloads: root.downloads
            compactLayout: !root.globalDrawer.isMenu
            firstRun: root.firstRun
            nearbyOffer: root.firstRunNearby
            nearbyFallback: root.firstRunNearbyFallback
            storageAvailable: root.storageLocation !== null
            onBrowseAllRequested: {
                root.downloads.browseStandardMaps()
                root.cancelFirstRunNearby()
            }
            onCancelNearbyRequested: root.cancelFirstRunNearby()
            onStorageRequested: {
                root.firstRunStorageFromMaps = true
                root.pageStack.layers.push(storagePage)
            }
            onSkipSetupRequested: {
                root.finishFirstRun()
                root.pageStack.layers.pop()
            }
            onCloseRequested: {
                root.pageStack.layers.pop()
                if (root.firstRun) {
                    root.firstRunNearby = false
                    root.firstRunNearbyFallback = false
                    firstRunSettings.setValue("nearby", false)
                    firstRunSettings.setValue("nearbyPending", false)
                    firstRunSettings.setValue("stage", "welcome")
                    firstRunSettings.sync()
                    firstRunDialog.open()
                }
            }
            onOpenMap: file => {
                map.openMaps([file].concat(root.downloads.installedMaps()))
                if (root.firstRun)
                    root.finishFirstRun()
                root.pageStack.layers.pop()
            }
            onOpenWeather: file => {
                if (root.weather) {
                    root.weather.openForecast(file, root.weather.ecmwfSelected)
                    root.pageStack.layers.pop()
                    weatherDialog.open()
                }
            }
        }
    }

    Kirigami.Action {
        id: searchAction
        objectName: "searchAction"

        text: qsTr("Search")
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-search-dark.svg") : Qt.resolvedUrl("drawer-search-light.svg")
        icon.name: root.globalDrawer.isMenu ? "edit-find" : ""
        shortcut: StandardKey.Find
        enabled: root.pageStack.layers.depth === 1
        onTriggered: root.pageStack.layers.push(searchPage)
    }

    Component {
        id: searchPage

        SearchPage {
            search: map.search
            compactLayout: !root.globalDrawer.isMenu
            profiles: root.profiles
            history: root.searchHistory
            navigationHistory: root.navigationHistory
            tracks: root.tracks
            historyMapCenter: map.center
            historyLocation: map.location
            onCloseRequested: root.pageStack.layers.pop()
            onHistoryTrackChosen: (row, name) => root.pageStack.layers.push(trackOverviewPage, {
                trackRow: row,
                title: name
            })
            onPlaceChosen: (location, title, detail, wikipedia, osmPoi, historical, address, favorite, historyPoi, coordinateResult, navigationAddress, zoom) => {
                root.pageStack.layers.pop()
                placePanel.show(location, title, detail, favorite)
                placePanel.placeAddress = address
                placePanel.navigationAddress = navigationAddress
                placePanel.wikipedia = wikipedia
                placePanel.osmPoi = osmPoi
                placePanel.historical = historical
                map.showLinkedPlace(location, zoom)
                if (!historical) {
                    if (historyPoi && Object.keys(historyPoi).length)
                        root.searchHistory?.recordPoi(title, detail, location, historyPoi)
                    else
                        root.searchHistory?.record(title, detail, location)
                }
            }
        }
    }

    Component {
        id: wikipediaPage

        WikiArticlePage {
            id: articlePage
            property var travelContext: null
            property var returnContext: null
            guide: root.travelGuide
            onCloseRequested: {
                const travel = articlePage.returnContext ? articlePage.travelContext : null
                root.pageStack.layers.pop()
                if (travel)
                    root.pageStack.layers.push(travelGuidePage, {returnContext: travel})
            }
            onLinkedArticleRequested: (title, reference) => map.lookupWikipedia(articlePage.location, title, reference)
            onLinkLookupCancelled: map.cancelWikipediaLookup()
            onLinkedLocationRequested: target => {
                root.travelReturnContext = null
                root.wikiReturnContext = {
                    placeName: articlePage.placeName,
                    longitude: articlePage.location.x,
                    latitude: articlePage.location.y,
                    travelContext: articlePage.travelContext,
                    article: articlePage.currentArticleState(),
                    history: articlePage.history
                }
                root.openGeoLink(target)
            }
            onDownloadRequested: {
                const location = articlePage.location
                const title = articlePage.placeName
                root.pageStack.layers.pop()
                root.openWikipediaDownloads(location, title)
            }
            Connections {
                target: map
                function onWikipediaLoaded(language, translations) {
                    articlePage.showArticle(language, translations)
                }
            }
            Component.onCompleted: {
                if (returnContext) {
                    history = returnContext.history
                    restoreArticleState(returnContext.article)
                }
            }
            Component.onDestruction: map.cancelWikipediaLookup()
        }
    }

    Kirigami.Action {
        id: dashboardAction
        objectName: "dashboardAction"
        text: qsTr("Dashboard")
        icon.name: root.globalDrawer.isMenu ? "view-dashboard" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-dashboard-dark.svg") : Qt.resolvedUrl("drawer-dashboard-light.svg")
        onTriggered: root.pageStack.layers.push(dashboardPage)
    }

    Component {
        id: dashboardPage

        DashboardPage {
            history: root.searchHistory
            previousRunStarted: root.previousRunStarted
            onDismissRunNotice: root.previousRunStarted = undefined
            planner: map.routePlanner
            profiles: root.profiles
            plugins: root.plugins
            nearbyFavorites: root.favorites?.nearby(map.markerSortReference(), root.profiles?.dashboardOptions.favoriteRows ?? 5) ?? []
            canSearch: map.mapName.length > 0
            onCloseRequested: root.pageStack.layers.pop()
            onSearchRequested: root.pageStack.layers.replace(searchPage)
            onHistoryRequested: {
                map.search.browseAddresses(MapSearch.Everywhere)
                map.search.query = ""
                root.pageStack.layers.replace(searchPage)
            }
            onFavoritesRequested: {
                root.pageStack.layers.pop()
                root.openMyPlaces(0)
            }
            onRouteDetailsRequested: root.pageStack.layers.replace(directionsPage)
            onRouteStopsRequested: root.pageStack.layers.replace(routeStopsPage)
            onRouteWaypointChosen: (location, title) => root.showSavedPlace(location, title, "", false)
            onPluginsRequested: {
                root.pageStack.layers.pop()
                pluginsAction.trigger()
            }
            onPlaceChosen: (location, title, detail, favorite) => {
                root.showSavedPlace(location, title,
                                    favorite ? detail : qsTr("History entry — source details may have changed"), favorite)
            }
            onDirectionsRequested: location => {
                root.pageStack.layers.clear()
                placePanel.dismiss()
                root.location?.startUpdates()
                map.routeToPlace(location)
            }
        }
    }

    Kirigami.Action {
        id: myPlacesAction
        objectName: "myPlacesAction"
        text: qsTr("My Places")
        icon.name: root.globalDrawer.isMenu ? "bookmarks" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-places-dark.svg") : Qt.resolvedUrl("drawer-places-light.svg")
        visible: root.favorites !== null || root.tracks !== null
        onTriggered: root.openMyPlaces(root.myPlacesTab)
    }

    Component {
        id: myPlacesPage

        MyPlacesPage {
            favorites: root.favorites
            tracks: root.tracks
            compactLayout: !root.globalDrawer.isMenu
            placeBackup: root.placeBackup
            osmGpxUpload: root.editingActive ? root.osmGpxUpload : null
            profiles: root.profiles
            mapLocation: root.location
            mapCenter: map.center
            selectedTab: root.myPlacesTab
            onTabChosen: tab => {
                if (root.profiles)
                    root.profiles.myPlacesTab = tab
                else
                    root.myPlacesTab = tab
            }
            onCloseRequested: root.pageStack.layers.pop()
            onPlaceChosen: (location, title, detail, address) => {
                root.showSavedPlace(location, title, detail, true)
                placePanel.placeAddress = address
            }
            onTrackChosen: (row, title) => root.pageStack.layers.push(trackOverviewPage, {
                trackRow: row,
                title: title
            })
        }
    }

    Kirigami.Action {
        id: favoritesAction
        objectName: "favoritesAction"

        text: qsTr("Favorites")
        icon.name: "bookmarks"
        visible: root.favorites !== null
        onTriggered: root.pageStack.layers.push(favoritesPage)
    }

    Component {
        id: favoritesPage

        FavoritesPage {
            favorites: root.favorites
            routeStopsAvailable: !map.routePlanner.guiding && !map.routePlanner.followingTrack && !map.routePlanner.publicTransport
                && (map.routePlanner.state === RoutePlanner.Ready || map.routePlanner.state === RoutePlanner.Failed)
            onCloseRequested: root.pageStack.layers.pop()
            onRouteTargetRequested: (location, target) => {
                root.pageStack.layers.pop()
                switch (target) {
                case "start":
                    if (!map.routePlanner.quickActionPoint(location, 0))
                        map.routePlanner.beginFrom(location)
                    break
                case "destination":
                    if (!map.routePlanner.quickActionPoint(location, 1)
                            && !map.routePlanner.hasDestination)
                        map.routeToPlace(location)
                    break
                case "intermediate":
                    map.routePlanner.addStop(location)
                    break
                }
            }
            onPlaceChosen: (location, title, detail, address) => {
                root.pageStack.layers.pop()
                placePanel.show(location, title, detail, true)
                placePanel.placeAddress = address
                map.showPlace(location)
            }
        }
    }

    Kirigami.Action {
        id: markersAction
        objectName: "markersAction"
        text: qsTr("Map markers")
        icon.name: root.globalDrawer.isMenu ? "flag" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-marker-dark.svg") : Qt.resolvedUrl("drawer-marker-light.svg")
        visible: root.markers !== null
        onTriggered: root.pageStack.layers.push(markersPage)
    }

    Component {
        id: markersPage

        MapMarkersPage {
            markers: root.markers
            favorites: root.favorites
            tracks: root.tracks
            canPlanRoute: map.mapName.length > 0
            canStartFromLocation: root.location !== null
            planRoute: (rows, fromLocation, roundTrip) => {
                const error = map.routeThroughMarkers(rows, fromLocation, roundTrip)
                if (error.length === 0)
                    placePanel.dismiss()
                return error
            }
            onSortRequested: order => root.markers.sortActive(order, map.markerSortReference())
            onTrackSaved: row => root.pageStack.layers.push(trackOverviewPage, {
                trackRow: row,
                title: root.tracks.name(row)
            })
            onCloseRequested: root.pageStack.layers.pop()
            onMarkerChosen: (location, title) => {
                root.pageStack.layers.pop()
                map.showPlace(location)
                placePanel.show(location, title, "", false)
            }
        }
    }

    Kirigami.Action {
        id: tracksAction
        objectName: "tracksAction"
        text: qsTr("Tracks")
        icon.name: "document-multiple"
        visible: root.tracks !== null
        onTriggered: root.pageStack.layers.push(tracksPage)
    }

    Component {
        id: tracksPage

        TracksPage {
            tracks: root.tracks
            placeBackup: root.placeBackup
            osmGpxUpload: root.editingActive ? root.osmGpxUpload : null
            profiles: root.profiles
            mapLocation: root.location
            mapCenter: map.center
            onCloseRequested: root.pageStack.layers.pop()
            onTrackChosen: (row, name) => root.pageStack.layers.push(trackOverviewPage, {
                trackRow: row,
                title: name
            })
        }
    }

    Component {
        id: trackOverviewPage

        TrackOverviewPage {
            id: overview
            property var travelContext: null
            tracks: root.tracks
            osmGpxUpload: root.editingActive ? root.osmGpxUpload : null
            profiles: root.profiles
            mapAvailable: map.mapName.length > 0
            navigationActive: map.routePlanner.guiding
            onCloseRequested: root.pageStack.layers.pop()
            onAnalysisRequested: analysis => root.pageStack.layers.push(trackAnalysisPage, {
                analysis,
                trackRow: overview.trackRow
            })
            onShowOnMap: {
                placePanel.dismiss()
                map.showTrack(overview.trackRow)
                root.travelReturnContext = overview.travelContext
                root.pageStack.layers.clear()
            }
            onDirectionsRequested: (segment, route) => {
                if (!map.followTrack(trackRow, segment, route)) {
                    root.showPassiveNotification(qsTr("Could not open the GPX track."))
                    return
                }
                placePanel.dismiss()
                map.showTrack(trackRow)
                root.pageStack.layers.clear()
            }
            onEditRequested: (segment, route) => {
                if (!map.loadMeasurement(overview.trackRow, segment, route, measurement)) {
                    root.showPassiveNotification(qsTr("This GPX track has no points to edit."))
                    return
                }
                placePanel.dismiss()
                measurementPanel.inputMode = "append"
                root.measuring = true
                root.pageStack.layers.clear()
            }
            onWaypointChosen: (fileName, waypoint) => {
                root.pageStack.layers.clear()
                map.showPlace(waypoint.location)
                placePanel.show(waypoint.location, waypoint.name, waypoint.description, false)
                placePanel.waypointFile = fileName
                placePanel.trackWaypoint = waypoint
            }
            onIntervalChosen: (location, title, description) => {
                root.tracks.setShown(trackRow, true)
                root.showSavedPlace(location, title, description, false)
            }
        }
    }

    Component {
        id: trackAnalysisPage

        TrackAnalysisPage {
            required property int trackRow
            profiles: root.profiles
            mapAvailable: map.mapAvailable
            onCloseRequested: root.pageStack.layers.pop()
            onShowPointOnMap: (location, detail) => {
                root.tracks.setShown(trackRow, true)
                root.showSavedPlace(location, qsTr("Track point"), detail, false)
            }
        }
    }

    Component {
        id: transportStopPage
        TransportStopPage {
            mapView: map
            onCloseRequested: root.pageStack.layers.pop()
            onMapRequested: root.pageStack.layers.pop()
            onStopRequested: location => {
                map.showTransitLine(selectedLine)
                map.showPlace(location)
                root.pageStack.layers.pop()
            }
        }
    }

    AddFavoriteDialog {
        id: addFavorite
        favorites: root.favorites
        compactLayout: !root.globalDrawer.isMenu
        onSaved: placePanel.saved = true
    }

    FileDialog {
        id: parkingReminderExport
        objectName: "parkingReminderExport"
        title: qsTr("Save parking reminder")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Calendar files (*.ics)")]
        defaultSuffix: "ics"

        function openForParking() {
            const folder = currentFolder.toString().replace(/\/$/, "")
            currentFile = folder + "/parking.ics"
            open()
        }

        onAccepted: {
            if (!root.favorites.exportParkingReminder(selectedFile))
                root.showPassiveNotification(root.favorites.error)
        }
    }

    QQC.Dialog {
        id: parkingDialog
        objectName: "parkingDialog"
        property point location
        property bool removing
        property bool openCalendarAfterClose: false

        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2,
                        Kirigami.Units.gridUnit * 22)
        modal: true
        title: removing ? qsTr("Remove parking position?") : qsTr("Set parking position")
        standardButtons: QQC.Dialog.Cancel

        function showFor(position: point, remove: bool) {
            location = position
            removing = remove
            openCalendarAfterClose = false
            limitedParking.checked = false
            exportParkingReminder.checked = false
            parkingHours.value = 0
            parkingMinutes.value = 30
            parkingError.visible = false
            open()
        }

        onClosed: {
            if (openCalendarAfterClose) {
                openCalendarAfterClose = false
                parkingReminderExport.openForParking()
            }
        }

        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                visible: !parkingDialog.removing && root.favorites?.parking.location !== undefined
                text: qsTr("This replaces the saved parking position.")
                wrapMode: Text.WordWrap
            }
            QQC.CheckBox {
                id: limitedParking
                objectName: "limitedParking"
                text: qsTr("Time limit")
                visible: !parkingDialog.removing
            }
            GridLayout {
                visible: !parkingDialog.removing && limitedParking.checked
                columns: 2
                QQC.Label { text: qsTr("Hours") }
                QQC.SpinBox {
                    id: parkingHours
                    objectName: "parkingHours"
                    Accessible.name: qsTr("Hours")
                    from: 0
                    to: 23
                    editable: true
                }
                QQC.Label { text: qsTr("Minutes") }
                QQC.SpinBox {
                    id: parkingMinutes
                    objectName: "parkingMinutes"
                    Accessible.name: qsTr("Minutes")
                    from: 0
                    to: 55
                    stepSize: 5
                }
            }
            QQC.CheckBox {
                id: exportParkingReminder
                objectName: "exportParkingReminder"
                text: qsTr("Save a calendar reminder")
                visible: !parkingDialog.removing && limitedParking.checked
            }
            Kirigami.InlineMessage {
                id: parkingError
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                text: root.favorites?.error ?? ""
            }
            QQC.Button {
                objectName: "saveParking"
                Layout.alignment: Qt.AlignRight
                text: parkingDialog.removing ? qsTr("Remove") : qsTr("Save")
                enabled: parkingDialog.removing || !limitedParking.checked
                    || parkingHours.value + parkingMinutes.value > 0
                onClicked: {
                    const duration = limitedParking.checked ? parkingHours.value * 60 + parkingMinutes.value : 0
                    const saved = parkingDialog.removing ? root.favorites.removeParking()
                                                        : root.favorites.setParking(parkingDialog.location, duration)
                    if (!saved) {
                        parkingError.visible = true
                        return
                    }
                    parkingDialog.openCalendarAfterClose = !parkingDialog.removing
                        && duration > 0 && exportParkingReminder.checked
                    if (parkingDialog.removing)
                        placePanel.dismiss()
                    else
                        placePanel.show(parkingDialog.location, qsTr("Parking position"), "", true)
                    parkingDialog.close()
                }
            }
        }
    }

    Kirigami.Action {
        id: recordAction
        objectName: "recordAction"

        text: qsTr("Trip recording")
        icon.name: root.globalDrawer.isMenu ? "media-record" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-record-dark.svg") : Qt.resolvedUrl("drawer-record-light.svg")
        visible: root.recordingAvailable
        onTriggered: recordingDialog.open()
    }

    RecordingDialog {
        id: recordingDialog
        recorder: root.recorder
        liveMonitoring: root.liveMonitoring
        canStart: root.recordingActive
        profiles: root.profiles
        onEditWaypoint: point => waypointDialog.showFor(point.location, point.name, point.description, "", point)
    }

    Kirigami.Action {
        id: configureMapAction
        objectName: "configureMapAction"

        text: qsTr("Configure map")
        icon.name: root.globalDrawer.isMenu ? "configure" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-configure-dark.svg") : Qt.resolvedUrl("drawer-configure-light.svg")
        onTriggered: root.pageStack.layers.push(configureMapPage)
    }

    Component {
        id: configureMapPage

        ConfigureMapPage {
            mapView: map
            compactLayout: !root.globalDrawer.isMenu
            compactRouteLayers: !root.globalDrawer.isMenu
            profiles: root.profiles
            onlineRasterSources: root.onlineRasterSources
            downloads: root.downloads
            nauticalEnabled: root.plugins
                ? root.plugins.activeIds.includes("nauticalPlugin.plugin") : false
            skiEnabled: root.plugins ? root.plugins.activeIds.includes("skimaps.plugin") : false
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    Kirigami.Action {
        id: routeAction
        objectName: "routeAction"

        text: qsTr("Directions")
        icon.name: root.globalDrawer.isMenu ? "map-globe" : ""
        icon.source: root.globalDrawer.isMenu ? "" : root.globalDrawer.header.darkTheme
            ? Qt.resolvedUrl("drawer-directions-dark.svg") : Qt.resolvedUrl("drawer-directions-light.svg")
        enabled: map.mapAvailable && root.pageStack.layers.depth === 1
        onTriggered: {
            placePanel.dismiss()
            map.routePlanner.begin()
        }
    }

    Component {
        id: directionsPage

        Kirigami.ScrollablePage {
            objectName: "routeDirectionsPage"
            title: map.routePlanner.publicTransport ? qsTr("Public transport") : qsTr("Directions")
            header: ColumnLayout {
                visible: map.routePlanner.publicTransport || map.routePlanner.routeAlternatives.length > 1
                QQC.ComboBox {
                    objectName: "transitChoices"
                    Layout.fillWidth: true
                    Layout.margins: Kirigami.Units.smallSpacing
                    visible: map.routePlanner.publicTransport && count > 1
                    Accessible.name: qsTr("Itinerary")
                    model: map.routePlanner.transitChoices
                    textRole: "title"
                    currentIndex: map.routePlanner.transitIndex
                    onActivated: map.routePlanner.transitIndex = currentIndex
                }
                QQC.ComboBox {
                    objectName: "routeAlternativeChoices"
                    Layout.fillWidth: true
                    Layout.margins: Kirigami.Units.smallSpacing
                    visible: !map.routePlanner.publicTransport && count > 1
                    enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                    Accessible.name: qsTr("Alternative route")
                    model: map.routePlanner.routeAlternatives
                    textRole: "label"
                    currentIndex: map.routePlanner.routeAlternativeIndex
                    onActivated: map.routePlanner.routeAlternativeIndex = currentIndex
                }
                QQC.Label {
                    Layout.fillWidth: true
                    Layout.margins: Kirigami.Units.smallSpacing
                    wrapMode: Text.Wrap
                    visible: map.routePlanner.publicTransport
                    text: map.routePlanner.summary
                }
                QQC.Label {
                    objectName: "transitSingleInterval"
                    Layout.fillWidth: true
                    Layout.margins: Kirigami.Units.smallSpacing
                    wrapMode: Text.Wrap
                    visible: map.routePlanner.transitChoices.length === 1
                             && (map.routePlanner.transitChoices[0].intervals ?? "").length > 0
                    text: visible ? qsTr("Interval: %1").arg(map.routePlanner.transitChoices[0].intervals) : ""
                }
            }
            actions: [
                Kirigami.Action {
                    objectName: "routeElevationAction"
                    text: qsTr("Elevation")
                    icon.name: "office-chart-line"
                    visible: !map.routePlanner.publicTransport
                             && (map.routePlanner.elevationChart.elevation?.length ?? 0) > 0
                    onTriggered: root.pageStack.layers.push(routeElevationPage)
                },
                Kirigami.Action {
                    objectName: "routeDirectionsMapAction"
                    text: map.routePlanner.publicTransport ? qsTr("Show on map") : qsTr("Back to map")
                    icon.name: "go-previous"
                    onTriggered: {
                        if (map.routePlanner.publicTransport)
                            map.showTransitRoute()
                        root.pageStack.layers.pop()
                    }
                },
                Kirigami.Action {
                    objectName: "exportDirectionsAction"
                    text: qsTr("Save directions as PDF")
                    icon.name: "application-pdf"
                    visible: !map.routePlanner.publicTransport
                    enabled: map.routePlanner.steps.length > 0
                    onTriggered: directionsExport.open()
                },
                Kirigami.Action {
                    objectName: "saveRouteAction"
                    text: qsTr("Save as GPX")
                    icon.name: "document-save"
                    visible: root.tracks !== null && !map.routePlanner.publicTransport
                    enabled: map.routePlanner.canSaveTrack
                    onTriggered: {
                        routeName.text = root.tracks.suggestedRouteName()
                        showSavedRoute.checked = true
                        saveRouteError.visible = false
                        saveRouteDialog.open()
                    }
                }
            ]

            ListView {
                model: map.routePlanner.publicTransport ? map.routePlanner.transitLegs : map.routePlanner.steps
                QQC.Label {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.largeSpacing * 2
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    visible: map.routePlanner.publicTransport && map.routePlanner.state !== RoutePlanner.Ready
                    text: map.routePlanner.state === RoutePlanner.Calculating
                          ? qsTr("Updating itinerary…")
                          : map.routePlanner.error || qsTr("Itinerary is no longer available.")
                }
                delegate: QQC.ItemDelegate {
                    id: direction
                    objectName: "routeDirectionRow-" + index
                    required property var modelData
                    required property int index
                    property bool stopsExpanded: false
                    width: ListView.view.width
                    text: modelData.title ?? modelData.instruction
                    contentItem: ColumnLayout {
                        QQC.Label {
                            objectName: "routeDirectionTitle-" + direction.index
                            Layout.fillWidth: true
                            text: direction.text
                            wrapMode: Text.Wrap
                        }
                        QQC.Label {
                            objectName: "routeDirectionDescription-" + direction.index
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: direction.modelData.description ?? ""
                            wrapMode: Text.Wrap
                            opacity: 0.75
                        }
                        QQC.Button {
                            objectName: "transitBoardingStop-" + direction.index
                            visible: map.routePlanner.publicTransport && !direction.modelData.walking
                                     && (direction.modelData.stops?.length ?? 0) > 0
                            text: visible ? qsTr("Board: %1").arg(direction.modelData.stops[0].name || qsTr("Unnamed stop")) : ""
                            onClicked: {
                                map.showPlace(direction.modelData.stops[0].location)
                                root.pageStack.layers.pop()
                            }
                        }
                        QQC.Button {
                            objectName: "transitExpandStops-" + direction.index
                            visible: map.routePlanner.publicTransport && !direction.modelData.walking
                                     && (direction.modelData.stops?.length ?? 0) > 2
                            text: direction.stopsExpanded ? qsTr("Hide intermediate stops")
                                                          : qsTr("Show intermediate stops")
                            onClicked: direction.stopsExpanded = !direction.stopsExpanded
                        }
                        Repeater {
                            model: direction.stopsExpanded ? direction.modelData.stops.slice(1, -1) : []
                            delegate: QQC.ItemDelegate {
                                required property var modelData
                                required property int index
                                objectName: "transitIntermediateStop-" + direction.index + "-" + index
                                Layout.fillWidth: true
                                text: modelData.name || qsTr("Unnamed stop")
                                onClicked: {
                                    map.showPlace(modelData.location)
                                    root.pageStack.layers.pop()
                                }
                            }
                        }
                        QQC.Button {
                            objectName: "transitAlightingStop-" + direction.index
                            visible: map.routePlanner.publicTransport && !direction.modelData.walking
                                     && (direction.modelData.stops?.length ?? 0) > 1
                            text: visible ? qsTr("Exit: %1").arg(direction.modelData.stops[direction.modelData.stops.length - 1].name || qsTr("Unnamed stop")) : ""
                            onClicked: {
                                map.showPlace(direction.modelData.stops[direction.modelData.stops.length - 1].location)
                                root.pageStack.layers.pop()
                            }
                        }
                    }
                    onClicked: {
                        if (map.routePlanner.publicTransport)
                            map.showTransitLeg(index)
                        else
                            map.showRouteManeuver(modelData.location, modelData.caption)
                        root.pageStack.layers.pop()
                    }
                }
            }
        }
    }

    Component {
        id: routeElevationPage
        TrackAnalysisPage {
            objectName: "routeElevationPage"
            routeMode: true
            analysis: map.routePlanner.elevationChart
            profiles: root.profiles
            mapAvailable: map.mapAvailable
            onCloseRequested: root.pageStack.layers.pop()
            onShowPointOnMap: (location, detail) =>
                root.showSavedPlace(location, qsTr("Route point"), detail, false)
        }
    }

    FileDialog {
        id: directionsExport
        objectName: "directionsExport"
        title: qsTr("Save directions as PDF")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("PDF files (*.pdf)")]
        defaultSuffix: "pdf"
        onAccepted: {
            if (!map.routePlanner.exportDirections(selectedFile))
                root.showPassiveNotification(qsTr("Could not save route directions."))
        }
    }

    QQC.Dialog {
        id: saveRouteDialog
        objectName: "saveRouteDialog"

        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2,
                        Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Save as GPX")
        standardButtons: QQC.Dialog.Cancel
        onOpened: {
            routeName.forceActiveFocus()
            routeName.selectAll()
        }

        contentItem: ColumnLayout {
            QQC.TextField {
                id: routeName
                objectName: "routeTrackName"
                Layout.fillWidth: true
                placeholderText: qsTr("Track name")
                Accessible.name: placeholderText
                onAccepted: saveRouteButton.clicked()
            }
            QQC.CheckBox {
                id: showSavedRoute
                objectName: "showSavedRoute"
                text: qsTr("Show on map")
            }
            Kirigami.InlineMessage {
                id: saveRouteError
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                text: root.tracks && root.tracks.error.length > 0
                    ? root.tracks.error : qsTr("No calculated route is available.")
            }
            QQC.Button {
                id: saveRouteButton
                objectName: "saveRouteButton"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Save")
                enabled: routeName.text.trim().length > 0
                onClicked: {
                    if (enabled && map.routePlanner.saveTrack(root.tracks, routeName.text, showSavedRoute.checked)) {
                        saveRouteDialog.close()
                        root.showPassiveNotification(qsTr("Route saved as %1").arg(routeName.text.trim()))
                    } else {
                        saveRouteError.visible = true
                    }
                }
            }
        }
    }

    component MapHudButton: QQC.ToolButton {
        id: hudButton
        property bool opaqueSurface: false
        property int zoomStep: 0
        property bool locationGlyph: false
        readonly property color ink: map.nightColors ? "#cccccc" : "#727272"
        Layout.preferredWidth: 48
        Layout.preferredHeight: 48
        implicitWidth: 48
        implicitHeight: 48
        focusPolicy: Qt.StrongFocus
        background: Rectangle {
            radius: width / 2
            color: hudButton.down ? (map.nightColors ? "#80aaaaaa" : "#e5e5e5")
                               : map.nightColors
                                 ? Qt.rgba(0, 0, 0, hudButton.opaqueSurface ? 1 : 0.5)
                                 : Qt.rgba(1, 1, 1, hudButton.opaqueSurface ? 1 : 0.5)
            border.width: hudButton.visualFocus || map.nightColors ? 1 : 0
            border.color: hudButton.visualFocus ? Kirigami.Theme.highlightColor : "#80ffffff"
        }
        contentItem: Item {
            QQC.Label {
                anchors.fill: parent
                visible: hudButton.zoomStep === 0 && !hudButton.locationGlyph
                text: hudButton.text
                color: hudButton.ink
                font.pixelSize: 18
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
            Rectangle {
                anchors.centerIn: parent
                visible: hudButton.zoomStep !== 0
                width: 20
                height: 2
                color: hudButton.ink
            }
            Rectangle {
                anchors.centerIn: parent
                visible: hudButton.zoomStep > 0
                width: 2
                height: 20
                color: hudButton.ink
            }
            Rectangle {
                anchors.centerIn: parent
                visible: hudButton.locationGlyph
                width: 16
                height: 16
                radius: 8
                color: "transparent"
                border.width: 2
                border.color: hudButton.ink
            }
            Rectangle {
                anchors.centerIn: parent
                visible: hudButton.locationGlyph
                width: 4
                height: 4
                radius: 2
                color: hudButton.ink
            }
            Rectangle {
                objectName: "locationFollowingIndicator"
                visible: hudButton.locationGlyph && hudButton.checked
                width: 8
                height: 8
                radius: 4
                anchors.right: parent.right
                anchors.top: parent.top
                color: Kirigami.Theme.highlightColor
                border.width: 1
                border.color: map.nightColors ? "white" : "black"
            }
        }
    }

    Component {
        id: routePlacesPage
        RoutePlacesPage {
            routePlaces: root.routePlaces
            onPlaceChosen: (location, title, detail, favorite) => root.showSavedPlace(location, title, detail, favorite)
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    RouteSettingsSheet {
        id: routeSettingsSheet
        mapView: map
        routePlacesAvailable: root.routePlaces !== null
        tracksAvailable: root.tracks !== null
        simulationAvailable: root.location !== null
        onNavigationSettingsRequested: section => {
            close()
            root.pageStack.layers.push(routeOptionsPage, { initialSection: section })
        }
        onSimulationSettingsRequested: {
            close()
            root.pageStack.layers.push(simulationSettingsPage)
        }
        onAvoidedRoadsRequested: {
            close()
            root.pageStack.layers.push(avoidedRoadsPage)
        }
        onRoutePlacesRequested: {
            close()
            root.pageStack.layers.push(routePlacesPage)
        }
        onTracksRequested: {
            close()
            tracksAction.trigger()
        }
    }

    Component {
        id: simulationSettingsPage
        SimulationSettingsPage {
            mapView: map
            speedUnit: root.profiles?.speedUnit ?? UnitFormatter.KilometersPerHour
            onCloseRequested: root.pageStack.layers.pop()
        }
    }

    Component {
        id: routeOptionsPage

        Kirigami.ScrollablePage {
            id: optionsPage
            objectName: "routeOptionsPage"
            title: qsTr("Route options")
            property string initialSection: ""
            readonly property var calculationNames: [qsTr("Auto (Fastest available)"),
                                                       qsTr("Standard only"), qsTr("Fast only")]
            readonly property var calculationDescriptions: [
                qsTr("Tries to use fast routing. Automatically switches to standard calculation if map dates don't match."),
                qsTr("Always uses standard routing. Slower, but allows navigating with maps from different dates."),
                qsTr("Always uses fast routing. If calculation fails, update your maps or choose Automatic.")
            ]
            onVisibleChanged: {
                if (!visible || !initialSection)
                    return
                Qt.callLater(() => {
                    if (!initialSection)
                        return
                    routeOptionsList.forceLayout()
                    const header = routeOptionsList.headerItem
                    if (!header)
                        return
                    const offset = header.voiceRow.mapToItem(routeOptionsList.contentItem, 0, 0).y
                    routeOptionsList.contentY = offset
                    routeOptionsList.returnToBounds()
                    initialSection = ""
                })
            }
            actions: Kirigami.Action {
                objectName: "closeRouteOptions"
                text: qsTr("Back to map")
                icon.name: "go-previous"
                onTriggered: root.pageStack.layers.pop()
            }

            QQC.Popup {
                id: calculationSheet
                objectName: "routeCalculationMethodSheet"
                parent: QQC.Overlay.overlay
                y: parent.height - height
                width: parent.width
                height: Math.min(implicitHeight, parent.height)
                modal: true
                focus: true
                padding: 0
                closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
                background: Rectangle { color: Kirigami.Theme.backgroundColor }
                contentItem: QQC.ScrollView {
                    objectName: "routeCalculationMethodScroll"
                    clip: true
                    contentWidth: availableWidth
                    ColumnLayout {
                        width: parent.width
                        spacing: 0
                        QQC.Label {
                            text: qsTr("Route calculation method")
                            font.bold: true
                            Accessible.role: Accessible.Heading
                            Layout.fillWidth: true
                            Layout.margins: 16
                        }
                        Repeater {
                            model: optionsPage.calculationNames
                            QQC.RadioDelegate {
                                id: methodChoice
                                required property int index
                                required property string modelData
                                objectName: "routeCalculationSheetChoice-" + index
                                text: modelData
                                checked: map.routePlanner.calculationMethod === index
                                Layout.fillWidth: true
                                implicitHeight: Math.max(48, implicitContentHeight + topPadding + bottomPadding)
                                contentItem: RowLayout {
                                    spacing: methodChoice.spacing
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: Kirigami.Units.smallSpacing
                                        QQC.Label {
                                            text: methodChoice.text
                                            Layout.fillWidth: true
                                            wrapMode: Text.Wrap
                                        }
                                        QQC.Label {
                                            objectName: "routeCalculationSheetDescription-" + methodChoice.index
                                            text: optionsPage.calculationDescriptions[methodChoice.index]
                                            Layout.fillWidth: true
                                            wrapMode: Text.Wrap
                                            opacity: 0.7
                                        }
                                    }
                                    Item { Layout.preferredWidth: methodChoice.indicator.width }
                                }
                                onClicked: {
                                    map.routePlanner.calculationMethod = index
                                    calculationSheet.close()
                                }
                            }
                        }
                        QQC.Button {
                            objectName: "closeRouteCalculationSheet"
                            text: qsTr("Close")
                            Layout.alignment: Qt.AlignRight
                            Layout.margins: 16
                            onClicked: calculationSheet.close()
                        }
                    }
                }
            }

            ListView {
                id: routeOptionsList
                model: map.routePlanner.routingOptions
                header: ColumnLayout {
                    property alias voiceRow: voiceSettings
                    width: optionsPage.availableWidth
                    spacing: 0
                    QQC.Label {
                        visible: !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Routing provider. Online routing sends your start, destination and stops to the selected server.")
                    }
                    QQC.ComboBox {
                        objectName: "routingProvider"
                        visible: !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "id"
                        model: [{id: "offline", label: qsTr("Offline")},
                                {id: "osrm", label: qsTr("OSRM online")},
                                {id: "graphhopper", label: qsTr("GraphHopper online")},
                                {id: "ors", label: qsTr("openrouteservice online")},
                                {id: "gpx", label: qsTr("GPX online")}]
                        currentIndex: indexOfValue(map.routePlanner.routingProvider)
                        onActivated: map.routePlanner.routingProvider = currentValue
                    }
                    QQC.ComboBox {
                        objectName: "onlineRoutingInstance"
                        visible: map.routePlanner.routingProvider !== "offline" && !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        Layout.fillWidth: true
                        model: {
                            // Refer to the current name so renaming refreshes the labels.
                            let name = map.routePlanner.onlineRoutingInstanceName
                            return [qsTr("Default")].concat(map.routePlanner.onlineRoutingInstances.map(
                                id => map.routePlanner.onlineRoutingNameForInstance(id)))
                        }
                        currentIndex: map.routePlanner.onlineRoutingInstance === "" ? 0 : map.routePlanner.onlineRoutingInstances.indexOf(map.routePlanner.onlineRoutingInstance) + 1
                        onActivated: map.routePlanner.onlineRoutingInstance = index === 0 ? "" : map.routePlanner.onlineRoutingInstances[index - 1]
                    }
                    QQC.Button {
                        objectName: "addOnlineRoutingInstance"
                        visible: map.routePlanner.routingProvider !== "offline" && !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        text: qsTr("Add routing provider configuration")
                        onClicked: map.routePlanner.addOnlineRoutingInstance()
                    }
                    QQC.TextField {
                        objectName: "onlineRoutingInstanceName"
                        visible: map.routePlanner.routingProvider !== "offline" && map.routePlanner.onlineRoutingInstance !== "" && !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        Layout.fillWidth: true
                        placeholderText: qsTr("Configuration name")
                        text: map.routePlanner.onlineRoutingInstanceName
                        onEditingFinished: map.routePlanner.onlineRoutingInstanceName = text
                    }
                    QQC.Button {
                        visible: map.routePlanner.routingProvider !== "offline" && map.routePlanner.onlineRoutingInstance !== "" && !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        text: qsTr("Remove routing provider configuration")
                        onClicked: map.routePlanner.removeOnlineRoutingInstance()
                    }
                    QQC.TextField {
                        objectName: "onlineRoutingUrl"
                        visible: map.routePlanner.routingProvider !== "offline" && !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        Layout.fillWidth: true
                        placeholderText: qsTr("Server URL")
                        text: map.routePlanner.onlineRoutingUrl
                        onEditingFinished: map.routePlanner.onlineRoutingUrl = text
                    }
                    QQC.ComboBox {
                        objectName: "onlineRoutingVehicle"
                        visible: map.routePlanner.routingProvider !== "offline" && map.routePlanner.routingProvider !== "gpx"
                                 && !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "id"
                        model: map.routePlanner.routingProvider === "ors"
                            ? [{id:"driving-car",label:qsTr("Car")}, {id:"driving-hgv",label:qsTr("Heavy vehicle")},
                               {id:"cycling-regular",label:qsTr("Cycling")}, {id:"cycling-road",label:qsTr("Road cycling")},
                               {id:"cycling-mountain",label:qsTr("Mountain biking")}, {id:"cycling-electric",label:qsTr("Electric bicycle")},
                               {id:"foot-walking",label:qsTr("Walking")}, {id:"foot-hiking",label:qsTr("Hiking")},
                               {id:"wheelchair",label:qsTr("Wheelchair")}]
                            : map.routePlanner.routingProvider === "graphhopper"
                            ? [{id:"car",label:qsTr("Car")}, {id:"bike",label:qsTr("Bike")}, {id:"foot",label:qsTr("Foot")},
                               {id:"hike",label:qsTr("Hiking")}, {id:"mtb",label:qsTr("Mountain biking")},
                               {id:"racingbike",label:qsTr("Racing bicycle")}, {id:"scooter",label:qsTr("Scooter")},
                               {id:"truck",label:qsTr("Truck")}, {id:"small_truck",label:qsTr("Small truck")}]
                            : [{id:"car",label:qsTr("Car")}, {id:"bike",label:qsTr("Bike")}, {id:"foot",label:qsTr("Foot")}]
                        currentIndex: indexOfValue(map.routePlanner.onlineRoutingVehicle)
                        onActivated: map.routePlanner.onlineRoutingVehicle = currentValue
                    }
                    QQC.TextField {
                        objectName: "onlineRoutingApiKey"
                        visible: (map.routePlanner.routingProvider === "graphhopper" || map.routePlanner.routingProvider === "ors")
                                 && !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        Layout.fillWidth: true
                        placeholderText: qsTr("API key (optional)")
                        echoMode: TextInput.Password
                        text: map.routePlanner.onlineRoutingApiKey
                        onEditingFinished: map.routePlanner.onlineRoutingApiKey = text
                    }
                    QQC.SwitchDelegate {
                        objectName: "onlineGpxApproximate"
                        Layout.fillWidth: true
                        visible: map.routePlanner.routingProvider === "gpx" && !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        text: qsTr("Approximate GPX to offline roads")
                        checked: map.routePlanner.onlineGpxApproximate
                        onToggled: map.routePlanner.onlineGpxApproximate = checked
                    }
                    QQC.SwitchDelegate {
                        objectName: "onlineGpxTimestamps"
                        Layout.fillWidth: true
                        visible: map.routePlanner.routingProvider === "gpx" && !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        text: qsTr("Use GPX timestamps")
                        checked: map.routePlanner.onlineGpxTimestamps
                        onToggled: map.routePlanner.onlineGpxTimestamps = checked
                    }
                    QQC.ComboBox {
                        objectName: "onlineGpxApproximationProfile"
                        Layout.fillWidth: true
                        visible: map.routePlanner.routingProvider === "gpx" && map.routePlanner.onlineGpxApproximate
                                 && !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        textRole: "label"
                        valueRole: "id"
                        model: [{id:"", label:qsTr("Current profile")}, {id:"car", label:qsTr("Car")},
                                {id:"bicycle", label:qsTr("Bicycle")}, {id:"pedestrian", label:qsTr("Pedestrian")}]
                        currentIndex: indexOfValue(map.routePlanner.onlineGpxApproximationProfile)
                        onActivated: map.routePlanner.onlineGpxApproximationProfile = currentValue
                    }
                    QQC.SwitchDelegate {
                        objectName: "onlineGpxFallback"
                        Layout.fillWidth: true
                        visible: map.routePlanner.routingProvider === "gpx" && !map.routePlanner.publicTransport && !map.routePlanner.followingTrack
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        text: qsTr("Use offline routing on failure")
                        checked: map.routePlanner.onlineGpxFallback
                        onToggled: map.routePlanner.onlineGpxFallback = checked
                    }
                    QQC.ItemDelegate {
                        objectName: "showAlongRoute"
                        Layout.fillWidth: true
                        visible: root.routePlaces !== null
                        enabled: map.routePlanner.state === RoutePlanner.Ready && !map.routePlanner.publicTransport
                        text: qsTr("Show along the route")
                        onClicked: root.pageStack.layers.push(routePlacesPage)
                    }
                    QQC.SwitchDelegate {
                        objectName: "simulateNavigationOption"
                        Layout.fillWidth: true
                        enabled: root.location !== null && !map.routePlanner.guiding
                        text: qsTr("Simulate navigation")
                        checked: map.simulateNavigation
                        onToggled: map.simulateNavigation = checked
                    }
                    QQC.ComboBox {
                        objectName: "navigationSimulationMode"
                        Layout.fillWidth: true
                        visible: map.simulateNavigation
                        enabled: !map.routePlanner.guiding
                        Accessible.name: qsTr("Simulation mode")
                        textRole: "label"
                        valueRole: "mode"
                        model: [
                            { label: qsTr("Fast preview"), mode: MapView.FastPreview },
                            { label: qsTr("Fixed speed"), mode: MapView.FixedSpeed },
                            { label: qsTr("Realistic"), mode: MapView.Realistic }
                        ]
                        currentIndex: indexOfValue(map.simulationMode)
                        onActivated: map.simulationMode = currentValue
                        delegate: QQC.ItemDelegate {
                            required property var modelData
                            required property int index
                            objectName: "navigationSimulationMode-" + index
                            width: ListView.view.width
                            text: modelData.label
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: map.simulateNavigation && map.simulationMode === MapView.FixedSpeed
                        enabled: !map.routePlanner.guiding
                        QQC.Label {
                            text: qsTr("Speed (km/h)")
                        }
                        QQC.SpinBox {
                            objectName: "navigationSimulationSpeed"
                            Layout.fillWidth: true
                            Accessible.name: qsTr("Speed (km/h)")
                            from: map.minimumSimulationSpeed
                            to: map.maximumSimulationSpeed
                            editable: true
                            value: map.simulationSpeed
                            onValueModified: map.simulationSpeed = value
                        }
                    }
                    QQC.ItemDelegate {
                        objectName: "avoidedRoadsOption"
                        Layout.fillWidth: true
                        visible: map.routePlanner.usesOfflineRouter
                        text: qsTr("Avoided roads (%1)").arg(map.routePlanner.avoidedRoads.length)
                        onClicked: root.pageStack.layers.push(avoidedRoadsPage)
                    }
                    QQC.SwitchDelegate {
                        objectName: "alwaysShowSpeedLimitOption"
                        Layout.fillWidth: true
                        visible: map.routePlanner.usesOfflineRouter
                        text: qsTr("Always show speed limit")
                        checked: map.routePlanner.alwaysShowSpeedLimit
                        onToggled: map.routePlanner.alwaysShowSpeedLimit = checked
                    }
                    QQC.SwitchDelegate {
                        objectName: "temporaryLimitationsOption"
                        Layout.fillWidth: true
                        visible: map.routePlanner.usesOfflineRouter
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        text: qsTr("Consider temporary limitations")
                        checked: map.routePlanner.considerTemporaryLimitations
                        onToggled: map.routePlanner.considerTemporaryLimitations = checked
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: map.routePlanner.supportsFastRouting && root.globalDrawer.isMenu
                        spacing: Kirigami.Units.smallSpacing

                        QQC.Label {
                            Layout.fillWidth: true
                            leftPadding: Kirigami.Units.smallSpacing
                            text: qsTr("Route calculation method")
                            wrapMode: Text.Wrap
                        }
                        QQC.ComboBox {
                            objectName: "routeCalculationMethod"
                            Layout.preferredWidth: optionsPage.availableWidth / 2
                            enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                            model: optionsPage.calculationNames
                            currentIndex: map.routePlanner.calculationMethod
                            Accessible.name: qsTr("Route calculation method")
                            delegate: QQC.ItemDelegate {
                                required property int index
                                required property string modelData
                                objectName: "routeCalculationMethod-" + index
                                width: ListView.view.width
                                text: modelData
                            }
                            onActivated: index => map.routePlanner.calculationMethod = index
                        }
                    }
                    QQC.ItemDelegate {
                        objectName: "routeCalculationMethodMobile"
                        Layout.fillWidth: true
                        visible: map.routePlanner.supportsFastRouting && !root.globalDrawer.isMenu
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        Accessible.name: qsTr("Route calculation method: %1").arg(optionsPage.calculationNames[map.routePlanner.calculationMethod])
                        contentItem: ColumnLayout {
                            QQC.Label { text: qsTr("Route calculation method"); Layout.fillWidth: true; wrapMode: Text.Wrap }
                            QQC.Label {
                                text: optionsPage.calculationNames[map.routePlanner.calculationMethod]
                                color: Kirigami.Theme.disabledTextColor
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                            }
                        }
                        onClicked: calculationSheet.open()
                    }
                    RowLayout {
                        id: voiceSettings
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        QQC.Label {
                            Layout.fillWidth: true
                            leftPadding: Kirigami.Units.smallSpacing
                            text: qsTr("Voice guidance")
                            wrapMode: Text.Wrap
                        }
                        QQC.ComboBox {
                            objectName: "voiceProvider"
                            Layout.preferredWidth: optionsPage.availableWidth / 2
                            model: map.routePlanner.voiceProviders
                            textRole: "label"
                            valueRole: "value"
                            currentIndex: indexOfValue(map.routePlanner.voiceProvider)
                            Accessible.name: qsTr("Voice guidance")
                            delegate: QQC.ItemDelegate {
                                required property int index
                                required property var modelData
                                objectName: "voiceProvider-" + index
                                width: ListView.view.width
                                text: modelData.label
                            }
                            onActivated: index => map.routePlanner.voiceProvider = valueAt(index)
                        }
                    }
                    QQC.SwitchDelegate {
                        objectName: "turnByTurnDirectionsOption"
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        text: qsTr("Turn-by-turn directions")
                        checked: map.routePlanner.turnByTurnDirections
                        onToggled: map.routePlanner.turnByTurnDirections = checked
                    }
                    QQC.SwitchDelegate {
                        objectName: "speakStreetNamesOption"
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport && map.routePlanner.turnByTurnDirections
                        text: qsTr("Speak street names")
                        checked: map.routePlanner.speakStreetNames
                        onToggled: map.routePlanner.speakStreetNames = checked
                    }
                    QQC.SwitchDelegate {
                        objectName: "speakExitNumbersOption"
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport && map.routePlanner.turnByTurnDirections
                        text: qsTr("Speak exit numbers")
                        checked: map.routePlanner.speakExitNumbers
                        onToggled: map.routePlanner.speakExitNumbers = checked
                    }
                    Repeater {
                        model: root.routePlaces ? [
                            {name: "waypoints", label: qsTr("Speak waypoints"), property: "announceWaypoints"},
                            {name: "favorites", label: qsTr("Speak nearby favorites"), property: "announceFavorites"},
                            {name: "poi", label: qsTr("Speak nearby points of interest"), property: "announcePoi"}
                        ] : []
                        delegate: QQC.SwitchDelegate {
                            required property var modelData
                            objectName: "spokenPoint-" + modelData.name
                            Layout.fillWidth: true
                            visible: !map.routePlanner.publicTransport
                            text: modelData.label
                            checked: root.routePlaces[modelData.property]
                            onToggled: root.routePlaces[modelData.property] = checked
                        }
                    }
                    Repeater {
                        model: [
                            {name: "traffic", label: qsTr("Speak traffic warnings"), flag: RoutePlanner.TrafficWarnings},
                            {name: "cameras", label: qsTr("Speak camera warnings"), flag: RoutePlanner.Cameras},
                            {name: "pedestrians", label: qsTr("Speak pedestrian warnings"), flag: RoutePlanner.Pedestrians},
                            {name: "tunnels", label: qsTr("Speak tunnel warnings"), flag: RoutePlanner.Tunnels},
                            {name: "speed", label: qsTr("Speak speed limit warnings"), flag: RoutePlanner.SpeedLimit},
                            {name: "recalculation", label: qsTr("Speak route recalculation"), flag: RoutePlanner.RouteRecalculation},
                            {name: "deviation", label: qsTr("Speak route deviation"), flag: RoutePlanner.RouteDeviation}
                        ]
                        delegate: QQC.SwitchDelegate {
                            required property var modelData
                            objectName: "spokenWarning-" + modelData.name
                            Layout.fillWidth: true
                            visible: !map.routePlanner.publicTransport
                            text: modelData.label
                            checked: (map.routePlanner.spokenWarnings & modelData.flag) !== 0
                            onToggled: map.routePlanner.setSpokenWarning(modelData.flag, checked)
                        }
                    }
                    QQC.SwitchDelegate {
                        objectName: "spokenGpsStatus"
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        text: qsTr("Speak GPS signal status")
                        checked: map.routePlanner.speakGpsStatus
                        onToggled: map.routePlanner.speakGpsStatus = checked
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        QQC.Label {
                            Layout.fillWidth: true
                            text: qsTr("Keep informing")
                        }
                        QQC.ComboBox {
                            objectName: "keepInforming"
                            Layout.preferredWidth: optionsPage.availableWidth / 2
                            property var minutes: [0, 1, 2, 3, 5, 7, 10, 15, 20, 25, 30]
                            model: [qsTr("Never"), qsTr("1 minute"), qsTr("2 minutes"), qsTr("3 minutes"),
                                    qsTr("5 minutes"), qsTr("7 minutes"), qsTr("10 minutes"), qsTr("15 minutes"),
                                    qsTr("20 minutes"), qsTr("25 minutes"), qsTr("30 minutes")]
                            currentIndex: minutes.indexOf(map.routePlanner.keepInforming)
                            Accessible.name: qsTr("Keep informing")
                            onActivated: index => map.routePlanner.keepInforming = minutes[index]
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        QQC.Label {
                            Layout.fillWidth: true
                            text: qsTr("Speed limit tolerance (km/h)")
                            wrapMode: Text.Wrap
                        }
                        QQC.SpinBox {
                            objectName: "speedLimitTolerance"
                            from: Math.ceil(map.routePlanner.minimumSpeedLimitTolerance * 10)
                            to: Math.floor(map.routePlanner.maximumSpeedLimitTolerance * 10)
                            value: Math.max(from, Math.min(to, Math.round(map.routePlanner.speedLimitTolerance * 10)))
                            editable: true
                            textFromValue: value => (value / 10).toFixed(1)
                            valueFromText: text => Math.round(Number(text) * 10)
                            onValueModified: map.routePlanner.speedLimitTolerance = value / 10
                            Accessible.name: qsTr("Speed limit tolerance in kilometres per hour")
                        }
                    }
                    QQC.SwitchDelegate {
                        objectName: "snapToRoadOption"
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        text: qsTr("Snap to road")
                        checked: map.routePlanner.snapToRoad
                        onToggled: map.routePlanner.snapToRoad = checked
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        QQC.Label {
                            Layout.fillWidth: true
                            leftPadding: Kirigami.Units.smallSpacing
                            text: qsTr("Auto-follow")
                        }
                        QQC.ComboBox {
                            objectName: "autoFollowDelay"
                            Layout.preferredWidth: optionsPage.availableWidth / 2
                            property var delays: [0, 5, 10, 15, 20, 25, 30, 45, 60, 90]
                            model: [qsTr("Never"), qsTr("5 seconds"), qsTr("10 seconds"),
                                    qsTr("15 seconds"), qsTr("20 seconds"), qsTr("25 seconds"),
                                    qsTr("30 seconds"), qsTr("45 seconds"), qsTr("60 seconds"), qsTr("90 seconds")]
                            currentIndex: delays.indexOf(map.routePlanner.autoFollowDelay)
                            Accessible.name: qsTr("Auto-follow")
                            delegate: QQC.ItemDelegate {
                                required property int index
                                required property string modelData
                                objectName: "autoFollowDelay-" + index
                                width: ListView.view.width
                                text: modelData
                            }
                            onActivated: index => map.routePlanner.autoFollowDelay = delays[index]
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        spacing: Kirigami.Units.smallSpacing
                        QQC.Label {
                            Layout.fillWidth: true
                            leftPadding: Kirigami.Units.smallSpacing
                            text: qsTr("Arrival announcement")
                            wrapMode: Text.Wrap
                        }
                        QQC.ComboBox {
                            objectName: "arrivalDistance"
                            Layout.preferredWidth: optionsPage.availableWidth / 2
                            model: [qsTr("Early"), qsTr("Normal"), qsTr("Late"), qsTr("Very late")]
                            currentIndex: map.routePlanner.arrivalDistance
                            Accessible.name: qsTr("Arrival announcement")
                            delegate: QQC.ItemDelegate {
                                required property int index
                                required property string modelData
                                objectName: "arrivalDistance-" + index
                                width: ListView.view.width
                                text: modelData
                            }
                            onActivated: index => map.routePlanner.arrivalDistance = index
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        spacing: Kirigami.Units.smallSpacing

                        QQC.Label {
                            Layout.fillWidth: true
                            leftPadding: Kirigami.Units.smallSpacing
                            text: qsTr("Auto zoom")
                            wrapMode: Text.Wrap
                        }
                        QQC.ComboBox {
                            objectName: "autoZoomScale"
                            Layout.preferredWidth: optionsPage.availableWidth / 2
                            model: [qsTr("Off"), qsTr("Close"), qsTr("Far"), qsTr("Farthest")]
                            currentIndex: map.routePlanner.autoZoomScale
                            Accessible.name: qsTr("Auto zoom")
                            delegate: QQC.ItemDelegate {
                                required property int index
                                required property string modelData
                                objectName: "autoZoomScale-" + index
                                width: ListView.view.width
                                text: modelData
                            }
                            onActivated: index => map.routePlanner.autoZoomScale = index
                        }
                    }
                    QQC.SwitchDelegate {
                        objectName: "offRouteRecalculation"
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        text: qsTr("Recalculate when off route")
                        checked: map.routePlanner.offRouteRecalculation
                        onToggled: map.routePlanner.offRouteRecalculation = checked
                    }
                    QQC.SwitchDelegate {
                        objectName: "wrongDirectionRecalculation"
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        text: qsTr("Recalculate in reverse direction")
                        checked: map.routePlanner.wrongDirectionRecalculation
                        onToggled: map.routePlanner.wrongDirectionRecalculation = checked
                    }
                    QQC.ComboBox {
                        objectName: "routeRecalculationDistance"
                        Layout.fillWidth: true
                        visible: !map.routePlanner.publicTransport
                        enabled: map.routePlanner.offRouteRecalculation || map.routePlanner.wrongDirectionRecalculation
                        Accessible.name: qsTr("Recalculation distance")
                        textRole: "label"
                        valueRole: "distance"
                        model: [
                            { label: qsTr("Recalculation distance: Default"), distance: 0 },
                            { label: qsTr("10 m"), distance: 10 },
                            { label: qsTr("20 m"), distance: 20 },
                            { label: qsTr("30 m"), distance: 30 },
                            { label: qsTr("50 m"), distance: 50 },
                            { label: qsTr("100 m"), distance: 100 },
                            { label: qsTr("200 m"), distance: 200 },
                            { label: qsTr("500 m"), distance: 500 },
                            { label: qsTr("1 km"), distance: 1000 },
                            { label: qsTr("1.5 km"), distance: 1500 }
                        ]
                        currentIndex: indexOfValue(map.routePlanner.routeRecalculationDistance)
                        onActivated: map.routePlanner.routeRecalculationDistance = currentValue
                        delegate: QQC.ItemDelegate {
                            required property var modelData
                            required property int index
                            objectName: "routeRecalculationDistance-" + index
                            width: ListView.view.width
                            text: modelData.label
                        }
                    }
                }
                delegate: Loader {
                    id: control
                    required property var modelData
                    width: optionsPage.availableWidth
                    enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                    sourceComponent: modelData.kind === "switch" ? switchControl
                        : modelData.kind === "choice" ? choiceControl : dimensionControl

                    Component {
                        id: switchControl
                        QQC.SwitchDelegate {
                            objectName: "routingSwitch-" + control.modelData.id
                            text: control.modelData.name
                            checked: control.modelData.enabled
                            onToggled: map.routePlanner.setRoutingSwitch(control.modelData.id, checked)
                        }
                    }

                    Component {
                        id: choiceControl
                        RowLayout {
                            spacing: Kirigami.Units.smallSpacing
                            QQC.Label {
                                Layout.fillWidth: true
                                leftPadding: Kirigami.Units.smallSpacing
                                text: control.modelData.name
                                wrapMode: Text.Wrap
                            }
                            QQC.ComboBox {
                                objectName: "routingChoice-" + control.modelData.id
                                Layout.preferredWidth: control.width / 2
                                model: control.modelData.choices
                                delegate: QQC.ItemDelegate {
                                    required property var modelData
                                    objectName: "routingChoiceValue-" + modelData.id
                                    width: ListView.view.width
                                    text: modelData.name
                                }
                                textRole: "name"
                                currentIndex: control.modelData.current
                                Accessible.name: control.modelData.name
                                onActivated: index => map.routePlanner.setRoutingChoice(control.modelData.id, model[index].id)
                            }
                        }
                    }

                    Component {
                        id: dimensionControl
                        QQC.ItemDelegate {
                            objectName: "routingDimension-" + control.modelData.id
                            text: control.modelData.value > 0
                                ? qsTr("%1: %2 %3").arg(control.modelData.name)
                                    .arg(Number(control.modelData.value).toLocaleString(Qt.locale()))
                                    .arg(control.modelData.unit)
                                : qsTr("%1: None").arg(control.modelData.name)
                            onClicked: {
                                dimensionDialog.dimension = control.modelData
                                dimensionEdit.text = control.modelData.value > 0
                                    ? Number(control.modelData.value).toLocaleString(Qt.locale(), 'f', 3) : ""
                                dimensionDialog.open()
                            }
                        }
                    }
                }
            }

            QQC.Dialog {
                id: dimensionDialog
                objectName: "routingDimensionDialog"
                property var dimension: ({})
                modal: true
                anchors.centerIn: parent
                width: Math.min(optionsPage.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 20)
                title: dimension.name ?? ""
                standardButtons: QQC.Dialog.Save | QQC.Dialog.Cancel
                onOpened: dimensionEdit.forceActiveFocus()
                onAccepted: {
                    const value = dimensionEdit.text.trim()
                    map.routePlanner.setRoutingDimension(dimension.id,
                        value.length > 0 ? Number.fromLocaleString(Qt.locale(), value) : 0)
                }

                QQC.TextField {
                    id: dimensionEdit
                    objectName: "routingDimensionInput"
                    placeholderText: qsTr("None")
                    Accessible.name: dimensionDialog.title
                    Accessible.description: dimensionDialog.dimension.unit ?? ""
                    inputMethodHints: Qt.ImhFormattedNumbersOnly
                    validator: DoubleValidator { bottom: 0; decimals: 3; notation: DoubleValidator.StandardNotation }
                    onTextChanged: {
                        const save = dimensionDialog.standardButton(QQC.Dialog.Save)
                        if (save)
                            save.enabled = acceptableInput || text.trim().length === 0
                    }
                    onAccepted: dimensionDialog.accept()
                }
            }
        }
    }

    Component {
        id: avoidedRoadsPage

        Kirigami.ScrollablePage {
            id: roadsPage
            objectName: "avoidedRoadsPage"
            title: qsTr("Avoided roads")
            actions: Kirigami.Action {
                objectName: "closeAvoidedRoads"
                text: root.globalDrawer.isMenu ? qsTr("Back to route options") : qsTr("Back")
                icon.name: "go-previous"
                onTriggered: root.pageStack.layers.pop()
            }

            ListView {
                model: map.routePlanner.avoidedRoads
                header: QQC.Label {
                    width: roadsPage.availableWidth
                    padding: Kirigami.Units.smallSpacing
                    wrapMode: Text.Wrap
                    text: qsTr("Hold a point on the map and choose Avoid this road to exclude a specific road for this profile.")
                }
                delegate: RowLayout {
                    id: roadRow
                    required property var modelData
                    required property int index
                    width: ListView.view.width

                    QQC.ItemDelegate {
                        Layout.fillWidth: true
                        text: roadRow.modelData.name
                        onClicked: {
                            root.pageStack.layers.clear()
                            map.showPlace(roadRow.modelData.location)
                        }
                    }
                    QQC.ToolButton {
                        objectName: "removeAvoidedRoad" + roadRow.index
                        text: qsTr("Remove")
                        icon.name: "list-remove"
                        enabled: !map.routePlanner.guiding && !map.routePlanner.guidancePaused
                        Accessible.name: qsTr("Stop avoiding %1").arg(roadRow.modelData.name)
                        onClicked: map.routePlanner.removeAvoidedRoad(roadRow.index)
                    }
                }
            }
        }
    }

    Component {
        id: routeStopsPage

        Kirigami.ScrollablePage {
            id: stopsPage
            objectName: "routeStopsPage"
            title: qsTr("Route stops")
            Component.onCompleted: map.routePlanner.beginStopEdit()
            Component.onDestruction: map.routePlanner.cancelStopEdit()
            actions: Kirigami.Action {
                objectName: "closeRouteStops"
                text: qsTr("Back to map")
                icon.name: "go-previous"
                onTriggered: root.pageStack.layers.pop()
            }

            ListView {
                model: map.routePlanner.draftStops
                header: ColumnLayout {
                    width: stopsPage.availableWidth
                    QQC.Label {
                        Layout.fillWidth: true
                        padding: Kirigami.Units.smallSpacing
                        wrapMode: Text.Wrap
                        text: qsTr("From: %1\nTo: %2")
                            .arg(stopsPage.coordinateLabel(map.routePlanner.draftStart, qsTr("My location")))
                            .arg(stopsPage.coordinateLabel(map.routePlanner.draftDestination, qsTr("Not set")))
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.margins: Kirigami.Units.smallSpacing
                        QQC.Button {
                            objectName: "replaceRouteStart"
                            Layout.fillWidth: true
                            text: qsTr("Change start")
                            onClicked: root.openRoutePointChooser("start", false)
                        }
                        QQC.Button {
                            objectName: "replaceRouteDestination"
                            Layout.fillWidth: true
                            text: qsTr("Change destination")
                            onClicked: root.openRoutePointChooser("destination", false)
                        }
                    }
                    QQC.Button {
                        objectName: "addRouteStop"
                        Layout.fillWidth: true
                        Layout.margins: Kirigami.Units.smallSpacing
                        text: qsTr("Add stop")
                        onClicked: root.openRoutePointChooser("stop", false)
                    }
                    QQC.Button {
                        objectName: "sortRouteStops"
                        Layout.fillWidth: true
                        Layout.margins: Kirigami.Units.smallSpacing
                        icon.name: "view-sort-ascending"
                        text: qsTr("Sort by distance")
                        enabled: map.routePlanner.draftStops.length > 1
                        onClicked: map.sortRouteStopsByDistance()
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        QQC.Button {
                            objectName: "cancelRouteStops"
                            text: qsTr("Cancel")
                            Layout.fillWidth: true
                            onClicked: root.pageStack.layers.pop()
                        }
                        QQC.Button {
                            objectName: "applyRouteStops"
                            text: qsTr("Apply")
                            Layout.fillWidth: true
                            onClicked: {
                                if (map.routePlanner.applyStopEdit())
                                    root.pageStack.layers.pop()
                                else
                                    staleStopEdit.visible = true
                            }
                        }
                    }
                    QQC.Label {
                        id: staleStopEdit
                        Layout.fillWidth: true
                        visible: false
                        wrapMode: Text.Wrap
                        text: qsTr("The route changed. Cancel and reopen route stops to edit the current route.")
                    }
                }

                delegate: RowLayout {
                    id: stop
                    required property point modelData
                    required property int index
                    width: ListView.view.width
                    height: Kirigami.Units.gridUnit * 2.5

                    QQC.Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: Kirigami.Units.smallSpacing
                        wrapMode: Text.Wrap
                        text: qsTr("%1. %2, %3").arg(stop.index + 1)
                            .arg(stop.modelData.y.toFixed(5)).arg(stop.modelData.x.toFixed(5))
                    }
                    QQC.ToolButton {
                        objectName: "moveRouteStopUp" + stop.index
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                        Layout.fillHeight: true
                        enabled: stop.index > 0
                        text: "↑"
                        Accessible.name: qsTr("Move stop %1 earlier").arg(stop.index + 1)
                        onClicked: map.routePlanner.moveStop(stop.index, stop.index - 1)
                    }
                    QQC.ToolButton {
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                        Layout.fillHeight: true
                        enabled: stop.index + 1 < map.routePlanner.draftStops.length
                        text: "↓"
                        Accessible.name: qsTr("Move stop %1 later").arg(stop.index + 1)
                        onClicked: map.routePlanner.moveStop(stop.index, stop.index + 1)
                    }
                    QQC.ToolButton {
                        objectName: "removeRouteStop" + stop.index
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                        Layout.fillHeight: true
                        text: "×"
                        Accessible.name: qsTr("Remove stop %1").arg(stop.index + 1)
                        onClicked: map.routePlanner.removeStop(stop.index)
                    }
                }
            }

            function coordinateLabel(coordinate, fallback) {
                return coordinate.isValid
                    ? qsTr("%1, %2").arg(coordinate.latitude.toFixed(5)).arg(coordinate.longitude.toFixed(5))
                    : fallback
            }
        }
    }

    function openRoutePointChooser(point: string, fromPlanner: bool) {
        routePointChooser.pointType = point
        routePointChooser.fromPlanner = fromPlanner
        routePointChooser.open()
    }

    RoutePointChooser {
        id: routePointChooser
        onSearchRequested: address => root.openRoutePointSearch(routePointChooser.pointType,
                                                               routePointChooser.fromPlanner, address)
    }

    function openRoutePointSearch(point: string, fromPlanner: bool, address: bool) {
        const properties = {
            selectingStop: point === "stop",
            selectingStart: point === "start"
        }
        map.search.query = ""
        map.search.browseAddresses(address ? MapSearch.Address : MapSearch.Everywhere)
        const layers = root.pageStack.layers
        if (fromPlanner)
            layers.push(routeStopsPage, QQC.StackView.Immediate)
        layers.push(stopSearchPage, properties)
    }

    Component {
        id: stopSearchPage

        SearchPage {
            id: stopSearch
            objectName: "routePointSearchPage"
            property bool selectingStop: true
            property bool selectingStart: false
            selectingRoutePoint: true
            title: selectingStop ? qsTr("Add stop")
                : selectingStart ? qsTr("Change start") : qsTr("Change destination")
            search: map.search
            compactLayout: !root.globalDrawer.isMenu
            profiles: root.profiles
            history: root.searchHistory
            navigationHistory: root.navigationHistory
            historyMapCenter: map.center
            historyLocation: map.location
            onCloseRequested: root.pageStack.layers.pop()
            onPlaceChosen: (location, title, detail, wikipedia, osmPoi, historical, address, favorite, historyPoi, coordinateResult, navigationAddress) => {
                const name = coordinateResult ? "" : (navigationAddress || title)
                const accepted = stopSearch.selectingStop ? map.routePlanner.insertStop(location, 1, name, !!navigationAddress)
                    : map.routePlanner.replaceDraftEndpoint(location, stopSearch.selectingStart, name, !!navigationAddress)
                if (accepted) {
                    root.pageStack.layers.pop()
                } else {
                    stopInsertError.open()
                }
            }
            QQC.Dialog {
                id: stopInsertError
                title: stopSearch.selectingStop ? qsTr("Cannot add stop") : qsTr("Cannot change endpoint")
                standardButtons: QQC.Dialog.Ok
                QQC.Label {
                    text: qsTr("Choose a different location or reopen route stops.")
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    pageStack.globalToolBar.style: !root.globalDrawer.isMenu && root.pageStack.layers.depth === 1
        ? Kirigami.ApplicationHeaderStyle.None : Kirigami.ApplicationHeaderStyle.Auto

    pageStack.initialPage: Kirigami.Page {
        id: page
        objectName: "mainMapPage"
        readonly property bool compactMapChrome: !root.globalDrawer.isMenu
        title: ""
        globalToolBarStyle: compactMapChrome ? Kirigami.ApplicationHeaderStyle.None
                                            : Kirigami.ApplicationHeaderStyle.ToolBar
        padding: 0
        actions: root.profiles?.dashboardEntry === "dashboard"
            ? [dashboardAction, searchAction, routeAction, myPlacesAction, configureMapAction]
            : [searchAction, routeAction, myPlacesAction, configureMapAction]

        RowLayout {
            objectName: "compactMapActions"
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.smallSpacing
            visible: page.compactMapChrome && root.pageStack.layers.depth === 1
                     && !placePanel.visible && !routePanel.visible && !root.measuring
            z: 40
            QQC.ToolButton {
                objectName: "compactMapMenu"
                text: "☰"
                Accessible.name: qsTr("Menu")
                palette.buttonText: map.nightColors ? "#cccccc" : "#727272"
                Layout.preferredWidth: 48
                Layout.preferredHeight: 48
                font.pixelSize: 24
                background: Rectangle { color: map.nightColors ? "#cc222222" : "white"; radius: 4 }
                contentItem: QQC.Label {
                    text: parent.text
                    font: parent.font
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    color: map.nightColors ? "#cccccc" : "#727272"
                }
                onClicked: root.globalDrawer.open()
            }
            QQC.ToolButton {
                objectName: "compactAction-" + routeAction.objectName
                action: routeAction
                display: QQC.AbstractButton.IconOnly
                Accessible.name: routeAction.text
                Layout.preferredWidth: 48
                Layout.preferredHeight: 48
                background: Rectangle { color: map.nightColors ? "#cc222222" : "white"; radius: 4 }
            }
        }

        RowLayout {
            objectName: "compactMapTopActions"
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.margins: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.largeSpacing
            visible: page.compactMapChrome && root.pageStack.layers.depth === 1
                     && !placePanel.detailsExpanded
            z: 40
            MapHudButton {
                objectName: "compactConfigureMap"
                Accessible.name: qsTr("Configure map")
                onClicked: configureMapAction.trigger()
                contentItem: Kirigami.Icon {
                    source: root.globalDrawer.titleIcon
                    isMask: true
                    color: root.globalDrawer.header.activeProfile?.color ?? "#237bff"
                }
            }
            MapHudButton {
                objectName: "compactAction-searchAction"
                Accessible.name: qsTr("Search")
                onClicked: searchAction.trigger()
                contentItem: Kirigami.Icon {
                    source: map.nightColors ? Qt.resolvedUrl("drawer-search-dark.svg")
                                            : Qt.resolvedUrl("drawer-search-light.svg")
                }
            }
        }

        PanoramaxPictureDialog {
            id: panoramaxPicture
            layer: root.panoramax
            mapView: map
        }
        PanoramaxPictureDialog {
            id: mapillaryPicture
            layer: root.mapillary
            mapView: map
            provider: "Mapillary"
            objectName: "mapillaryPictureDialog"
        }

        Binding {
            target: root.panoramax
            property: "enabled"
            value: root.panoramaxActive
            when: root.panoramax !== null
            restoreMode: Binding.RestoreNone
        }

        Binding {
            target: root.mapillary
            property: "enabled"
            value: root.mapillaryActive
            when: root.mapillary !== null
            restoreMode: Binding.RestoreNone
        }

        MapView {
            id: map
            anchors.fill: parent
            focus: true
            enabled: !routeSettingsSheet.blocksMapInput
            Accessible.role: root.navigationInfo?.enabled ? Accessible.Button : Accessible.Pane
            Accessible.name: qsTr("Map")
            Accessible.description: root.navigationInfo?.enabled
                                    ? qsTr("Activate to announce navigation information.") : ""
            Accessible.onPressAction: {
                if (root.navigationInfo?.enabled)
                    root.navigationInfo.requestNavigationHint()
            }
            Keys.onPressed: event => {
                if (event.modifiers !== Qt.NoModifier && event.modifiers !== Qt.KeypadModifier
                        && event.modifiers !== Qt.ShiftModifier)
                    return
                if (root.navigationInfo?.enabled
                        && (event.key === Qt.Key_Space || event.key === Qt.Key_Return
                            || event.key === Qt.Key_Enter)) {
                    root.navigationInfo.requestNavigationHint()
                    event.accepted = true
                    return
                }
                const keys = { [Qt.Key_Up]: "Up", [Qt.Key_Down]: "Down",
                               [Qt.Key_Left]: "Left", [Qt.Key_Right]: "Right",
                               [Qt.Key_Plus]: "Plus", [Qt.Key_Equal]: "Equals",
                               [Qt.Key_Minus]: "Minus", [Qt.Key_C]: "C", [Qt.Key_D]: "D",
                               [Qt.Key_N]: "N", [Qt.Key_S]: "S" }
                const action = root.profiles?.keyboardActions[keys[event.key]] ?? ""
                if (action) {
                    root.runKeyboardAction(action)
                    event.accepted = true
                }
            }
            favorites: root.favorites
            showParking: root.parkingActive
            showFavorites: root.profiles?.showFavorites ?? true
            rasterLayersEnabled: !root.plugins || root.plugins.activeIds.includes("osmand.rastermaps")
            topographyEnabled: !root.plugins || root.plugins.activeIds.includes("osmand.srtm.paid")
            wikipediaEnabled: !root.plugins || root.plugins.activeIds.includes("osmand.wikipedia")
            markers: root.markers
            osmNotes: root.editingActive ? root.osmNotes : null
            mediaNotes: root.mediaNotesActive ? root.mediaNotes : null
            aisReceiver: root.aisActive ? root.aisReceiver : null
            panoramax: root.panoramaxActive ? root.panoramax : null
            mapillary: root.mapillaryActive ? root.mapillary : null
            tracks: root.tracks
            location: root.location
            weather: root.weatherActive ? root.weather : null
            recorder: root.recordingAvailable ? root.recorder : null
            routePlanner.applicationProfiles: root.profiles
            relativeBearingEnabled: root.profiles?.widgets.some(widget => widget.id === "relative_bearing" && widget.enabled) ?? false
            maximumSpeedWidgetEnabled: root.profiles?.widgets.some(widget => widget.id === "max_speed" && widget.enabled) ?? false
            measureFrameRate: (deviceWidgets.visible && deviceWidgets.showsFrameRate)
                || (leftDeviceWidgets.visible && leftDeviceWidgets.showsFrameRate)
                || (topDeviceWidgets.visible && topDeviceWidgets.showsFrameRate)
                || (bottomDeviceWidgets.visible && bottomDeviceWidgets.showsFrameRate)
            measureCameraDistances: (deviceWidgets.visible && deviceWidgets.showsCameraDistances)
                || (leftDeviceWidgets.visible && leftDeviceWidgets.showsCameraDistances)
                || (topDeviceWidgets.visible && topDeviceWidgets.showsCameraDistances)
                || (bottomDeviceWidgets.visible && bottomDeviceWidgets.showsCameraDistances)
            readonly property bool pickingRoutePoint: routePlanner.state === RoutePlanner.PickStart
                                                       || routePlanner.state === RoutePlanner.PickDestination
            property double touchStarted: 0
            property bool hadTwoTouches: false
            property bool twoFingerTapCanceled: false
            property bool placeGestureBlocked: false
            property bool mapGestureBegun: false
            property point rulerFirst
            property point rulerSecond

            function updatePlaceGestureBlock() {
                if (placePanel.actionsSheetVisible
                        && (drag.active || pinch.active || firstTouch.active || secondTouch.active)) {
                    placeGestureBlocked = true
                    twoFingerTapCanceled = true
                } else if (!drag.active && !pinch.active && !firstTouch.active && !secondTouch.active) {
                    placeGestureBlocked = false
                }
            }

            Connections {
                target: placePanel
                function onActionsSheetVisibleChanged() { map.updatePlaceGestureBlock() }
            }

            function updateTapGesture() {
                if (firstTouch.active && secondTouch.active)
                    hadTwoTouches = true
                if (!hadTwoTouches)
                    return
                if (firstTouch.active)
                    rulerFirst = firstTouch.point.position
                if (secondTouch.active)
                    rulerSecond = secondTouch.point.position
                for (const handler of [firstTouch, secondTouch]) {
                    if (handler.active && Math.hypot(handler.point.position.x - handler.point.pressPosition.x,
                                                     handler.point.position.y - handler.point.pressPosition.y)
                            > Qt.styleHints.startDragDistance)
                        twoFingerTapCanceled = true
                }
            }

            function touchActivityChanged() {
                updatePlaceGestureBlock()
                if (firstTouch.active || secondTouch.active) {
                    if (!touchStarted) {
                        touchStarted = Date.now()
                        hadTwoTouches = false
                        twoFingerTapCanceled = placeGestureBlocked
                    }
                    updateTapGesture()
                    return
                }
                if (touchStarted && hadTwoTouches && !twoFingerTapCanceled
                        && Date.now() - touchStarted < 200 && !root.measuring && !pickingRoutePoint)
                    measureTwoFingerTap(rulerFirst, rulerSecond)
                touchStarted = 0
            }

            onMapPointSelected: location => placePanel.show(location, "", "", false)
            onAisTargetSelected: (location, details) => {
                const name = details.name || qsTr("AIS object with MMSI %1").arg(details.mmsi)
                let description = qsTr("MMSI: %1").arg(details.mmsi)
                if (details.speed !== undefined)
                    description += "\n" + qsTr("Speed: %1 kn").arg(details.speed)
                if (details.course !== undefined)
                    description += "\n" + qsTr("Course: %1°").arg(details.course)
                placePanel.show(location, name, description, false)
            }
            onTrackWaypointSelected: (fileName, waypoint) => {
                placePanel.show(waypoint.location, waypoint.name, waypoint.description, false)
                placePanel.waypointFile = fileName
                placePanel.trackWaypoint = waypoint
            }
            onPanoramaxPictureSelected: id => {
                const picture = root.panoramax?.pictureDetails(id)
                if (!picture?.id)
                    return
                placePanel.dismiss()
                panoramaxPicture.picture = picture
                panoramaxPicture.open()
            }
            onMapillaryPictureSelected: id => {
                const picture = root.mapillary?.pictureDetails(id)
                if (!picture?.id)
                    return
                placePanel.dismiss()
                mapillaryPicture.picture = picture
                mapillaryPicture.open()
            }
            onMediaNoteSelected: id => {
                if (!root.mediaNotesActive || root.mediaNotes.details(id).id === undefined)
                    return
                placePanel.dismiss()
                root.pageStack.layers.push(mediaNotesPage, { noteId: id })
            }
            onOsmNoteSelected: id => {
                const note = root.osmNotes?.details(id)
                if (!note || note.id === undefined)
                    return
                placePanel.dismiss()
                root.pageStack.layers.push(osmNotesPage, { noteId: id })
            }
            onPoiSelected: (location, name, category, wikipedia, osmPoi) => {
                placePanel.show(location, name, category, false)
                placePanel.wikipedia = wikipedia
                placePanel.osmPoi = osmPoi
            }
            onTransitStopSelected: (location, name, id) => {
                placePanel.dismiss()
                root.pageStack.layers.push(transportStopPage, {location, stopName: name, stopId: id})
            }
            onOpenedMapsChanged: placePanel.dismiss()
            onMapsLoadingChanged: {
                if (!mapsLoading && root.pendingShortcut.length) {
                    const id = root.pendingShortcut
                    root.pendingShortcut = ""
                    root.launchShortcut(id)
                }
                if (!mapsLoading && root.pendingGeoLink) {
                    const target = root.pendingGeoLink
                    root.pendingGeoLink = null
                    root.openGeoLink(target)
                }
            }
            onMeasurementPointPicked: coordinates => {
                if (!root.measuring)
                    return
                const index = measurement.selectedIndex
                switch (measurementPanel.inputMode) {
                case "move":
                    measurement.movePoint(index, coordinates)
                    measurementPanel.inputMode = "append"
                    break
                case "before":
                case "after":
                    if (measurement.addMapPoint(coordinates, index,
                            measurementPanel.insertedInMode ? "after" : measurementPanel.inputMode))
                        measurementPanel.insertedInMode = true
                    break
                default:
                    measurement.addMapPoint(coordinates, index, "append")
                }
            }

            Connections {
                target: map.routePlanner
                function onRoadAvoidanceFailed(message) { root.showPassiveNotification(message) }
            }

            Component.onCompleted: {
                root.applyApplicationProfile()
                if (root.startupMaps.length)
                    openMaps(root.startupMaps)
            }

            DragHandler {
                id: drag
                objectName: "testMapDragHandler"
                enabled: !root.globalDrawer.opened && !measurementPanel.editPointsOpen && !placePanel.actionsSheetVisible

                target: null
                onActiveChanged: {
                    map.updatePlaceGestureBlock()
                    if (active && !pinch.active && !map.placeGestureBlocked) {
                        map.beginGesture(centroid.pressPosition)
                        map.mapGestureBegun = true
                    } else if (!active && !pinch.active && map.mapGestureBegun) {
                        map.endGesture()
                        map.mapGestureBegun = false
                    }
                }
                onActiveTranslationChanged: {
                    if (active && !map.placeGestureBlocked && !pinch.active && !(firstTouch.active && secondTouch.active))
                        map.moveGesture(centroid.position)
                }
            }

            PointHandler {
                id: firstTouch
                acceptedDevices: PointerDevice.TouchScreen
                target: null
                onActiveChanged: map.touchActivityChanged()
                onCanceled: map.twoFingerTapCanceled = true
                onPointChanged: {
                    map.updateTapGesture()
                    pinch.updateTouchGesture()
                }
            }

            PointHandler {
                id: secondTouch
                acceptedDevices: PointerDevice.TouchScreen
                target: null
                onActiveChanged: map.touchActivityChanged()
                onCanceled: map.twoFingerTapCanceled = true
                onPointChanged: {
                    map.updateTapGesture()
                    pinch.updateTouchGesture()
                }
            }

            PinchHandler {
                id: pinch
                objectName: "testMapPinchHandler"

                target: null
                function updateTouchGesture() {
                    if (!active || map.placeGestureBlocked || !firstTouch.active || !secondTouch.active)
                        return
                    const first = firstTouch.point.position
                    const second = secondTouch.point.position
                    // Passive handlers receive the samples separately. Use the pair
                    // from the same event as the active pinch.
                    if (Math.abs((first.x + second.x) / 2 - centroid.position.x) > 0.01
                            || Math.abs((first.y + second.y) / 2 - centroid.position.y) > 0.01)
                        return
                    map.moveTwoFingerGesture(firstTouch.point.pressPosition, secondTouch.point.pressPosition,
                                             first, second, activeScale, activeRotation)
                }

                onActiveChanged: {
                    map.updatePlaceGestureBlock()
                    if (active) {
                        map.twoFingerTapCanceled = true
                        if (!map.placeGestureBlocked) {
                            map.beginGesture(centroid.position, false)
                            map.mapGestureBegun = true
                        }
                    } else if (map.mapGestureBegun) {
                        map.endGesture()
                        map.mapGestureBegun = false
                    }
                }
                onUpdated: {
                    if (!active || map.placeGestureBlocked)
                        return
                    if (!firstTouch.active && !secondTouch.active)
                        map.moveGesture(centroid.position, Math.max(-4, Math.min(4, 1.5 * Math.log2(activeScale))),
                                        activeRotation)
                    else
                        updateTouchGesture()
                }
            }

            TapHandler {
                enabled: !root.measuring && (map.routePlanner.state === RoutePlanner.PickStart
                         || map.routePlanner.state === RoutePlanner.PickDestination)
                onTapped: eventPoint => map.chooseRoutePoint(eventPoint.position)
            }

            TapHandler {
                enabled: root.measuring && map.mapAvailable
                onTapped: eventPoint => map.pickMeasurementPoint(eventPoint.position)
            }

            TapHandler {
                enabled: !root.measuring && map.mapAvailable
                         && !map.pickingRoutePoint
                onLongPressed: {
                    const selectCenter = root.navigationInfo?.enabled && root.location?.following
                    map.selectMapPoint(selectCenter ? Qt.point(map.width / 2, map.height / 2) : point.position)
                }
                onTapped: eventPoint => {
                    map.forceActiveFocus()
                    if (root.navigationInfo?.enabled) {
                        root.navigationInfo.requestNavigationHint()
                    } else {
                        map.selectPoi(eventPoint.position)
                    }
                }
            }

            TapHandler {
                enabled: !root.measuring && map.mapAvailable && map.distanceByTap && !map.pickingRoutePoint
                         && !root.navigationInfo?.enabled
                exclusiveSignals: TapHandler.SingleTap | TapHandler.DoubleTap
                onSingleTapped: eventPoint => {
                    if (!map.hadTwoTouches || eventPoint.device.type !== PointerDevice.TouchScreen)
                        map.measureTap(eventPoint.position)
                }
            }

            TapHandler {
                acceptedButtons: Qt.RightButton
                enabled: !root.measuring && map.mapAvailable
                         && map.routePlanner.state !== RoutePlanner.PickStart
                         && map.routePlanner.state !== RoutePlanner.PickDestination
                onTapped: eventPoint => map.selectMapPoint(eventPoint.position)
            }

            WheelHandler {
                target: null
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: event => {
                    const delta = event.angleDelta.y / 120
                    if (delta !== 0)
                        map.zoomAt(point.position, delta)
                }
            }
        }

        Item {
            id: ruler
            objectName: "tapDistanceRuler"
            anchors.fill: map
            clip: true
            visible: map.rulerDistance > 0 && !root.measuring && !map.pickingRoutePoint
            readonly property color ink: map.rulerNight ? "#e5e5e5" : "#222222"
            readonly property color outline: map.rulerNight ? "#222222" : "#f7f7f7"
            readonly property real angle: Math.atan2(map.rulerEnd.y - map.rulerStart.y,
                                                     map.rulerEnd.x - map.rulerStart.x) * 180 / Math.PI

            Shape {
                anchors.fill: parent
                ShapePath {
                    fillColor: "transparent"
                    strokeColor: ruler.ink
                    strokeWidth: 3
                    strokeStyle: ShapePath.DashLine
                    dashPattern: [2, 1.5]
                    startX: map.rulerStart.x
                    startY: map.rulerStart.y
                    PathLine { x: map.rulerEnd.x; y: map.rulerEnd.y }
                }
            }

            Repeater {
                model: [map.rulerStart, map.rulerEnd]
                delegate: Rectangle {
                    required property point modelData
                    x: modelData.x - width / 2
                    y: modelData.y - height / 2
                    width: 14
                    height: width
                    radius: width / 2
                    color: "transparent"
                    border.color: ruler.ink
                    border.width: 2
                }
            }

            QQC.Label {
                objectName: "tapDistanceLabel"
                x: (map.rulerStart.x + map.rulerEnd.x - width) / 2
                y: (map.rulerStart.y + map.rulerEnd.y - height) / 2
                rotation: ruler.angle > 90 ? ruler.angle - 180 : ruler.angle < -90 ? ruler.angle + 180 : ruler.angle
                color: ruler.ink
                style: Text.Outline
                styleColor: ruler.outline
                font.pixelSize: map.distanceByTapLarge ? 22 : 16
                font.bold: true
                text: UnitFormatter.distance(map.rulerDistance,
                    root.profiles?.distanceUnit ?? UnitFormatter.KilometersMeters)
            }
        }

        Rectangle {
            objectName: "emptyMapBackground"
            anchors.fill: parent
            visible: !map.mapAvailable
            color: Kirigami.Theme.backgroundColor
        }

        Kirigami.PlaceholderMessage {
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, implicitWidth)
                visible: !map.mapAvailable
            icon.name: "document-open"
            text: qsTr("Open an offline map")
            explanation: qsTr("Download a region or open an existing OsmAnd .obf file.")
            helpfulAction: root.downloads ? downloadsAction : openMapsAction
        }

        Kirigami.InlineMessage {
            id: mapMessage
            objectName: "mapStatusMessage"
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: Kirigami.Units.largeSpacing
            anchors.rightMargin: Kirigami.Units.largeSpacing
            anchors.topMargin: page.compactMapChrome ? 120 : Kirigami.Units.largeSpacing
            visible: text.length > 0
            type: map.error.length > 0 ? Kirigami.MessageType.Error : Kirigami.MessageType.Information
            text: map.error.length > 0 ? map.error : (root.location ? root.location.message : "")
            Accessible.role: map.error.length > 0 ? Accessible.AlertMessage : Accessible.StaticText
            Accessible.name: text
        }

        QQC.Button {
            objectName: "returnToTravelArticle"
            anchors.top: mapMessage.visible ? mapMessage.bottom : parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.margins: Kirigami.Units.largeSpacing
            visible: root.travelReturnContext !== null || root.wikiReturnContext !== null
            z: 51
            text: root.wikiReturnContext ? qsTr("Return to Wikipedia article") : qsTr("Return to travel article")
            icon.name: "go-previous"
            onClicked: {
                placePanel.dismiss()
                if (root.wikiReturnContext) {
                    const context = root.wikiReturnContext
                    root.wikiReturnContext = null
                    root.pageStack.layers.push(wikipediaPage, {
                        placeName: context.placeName,
                        location: Qt.point(context.longitude, context.latitude),
                        downloadsAvailable: root.downloads !== null,
                        travelContext: context.travelContext,
                        returnContext: context
                    })
                } else {
                    const context = root.travelReturnContext
                    root.travelReturnContext = null
                    root.pageStack.layers.push(travelGuidePage, {returnContext: context})
                }
            }
        }

        QQC.Label {
            anchors.centerIn: parent
            visible: root.navigationPointAction !== ""
            text: "+"
            font.pixelSize: 36
            z: 50
        }
        RowLayout {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.margins: Kirigami.Units.largeSpacing
            visible: root.navigationPointAction !== ""
            z: 50
            QQC.Button {
                objectName: "navigationPointCancel"
                text: qsTr("Cancel")
                onClicked: root.navigationPointAction = ""
            }
            QQC.Button {
                objectName: "navigationPointConfirm"
                text: qsTr("Select location")
                enabled: root.navigationPointAction === "add.favorite" || root.navigationPointAction === "add.marker"
                         || root.navigationPointAction === "gpx.add"
                         || (!map.routePlanner.followingTrack
                             && (!map.routePlanner.publicTransport
                                 || root.navigationPointAction === "nav.directions"
                                 || root.navigationPointAction === "navDirectionsFrom"
                                 || root.navigationPointAction === "nav.destination.replace"
                                 || root.navigationPointAction === "navReplaceDestination"))
                onClicked: root.applyNavigationPoint()
            }
        }

        Rectangle {
            objectName: "mapZoomPanel"
            anchors.right: parent.right
            anchors.rightMargin: Kirigami.Units.largeSpacing
            y: Math.max(Kirigami.Units.largeSpacing,
                        (placePanel.visible ? placePanel.y : routePanel.visible ? routePanel.y : parent.height)
                        - height - Kirigami.Units.largeSpacing)
            width: zoomControls.implicitWidth
            height: zoomControls.implicitHeight
            color: "transparent"
            radius: Kirigami.Units.cornerRadius
            visible: map.mapAvailable

            ColumnLayout {
                id: zoomControls

                spacing: 0
                QQC.Label {
                    objectName: "linkedSpeedLimit"
                    visible: text.length > 0 && !placePanel.visible
                        && (!root.profiles || root.profiles.widgets.some(widget =>
                                widget.id === "speedLimit" && widget.enabled))
                    Layout.alignment: Qt.AlignHCenter
                    padding: Kirigami.Units.smallSpacing
                    text: map.linkedSpeedLimit
                    Accessible.name: qsTr("Speed limit: %1").arg(text)
                }
                QQC.ToolButton {
                    id: quickActionsButton
                    objectName: "quickActionsButton"
                    visible: (root.profiles?.quickActionsEnabled ?? false)
                        || (root.pluginPackages?.quickActions.length ?? 0) > 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 2.5
                    text: "⋯"
                    Accessible.name: qsTr("Quick actions")
                    onClicked: {
                        if (quickActionsMenu.opened) {
                            quickActionsMenu.visible = false
                        } else {
                            quickActionsMenu.anchorPosition = quickActionsButton.mapToItem(
                                root.contentItem, quickActionsButton.width, 0)
                            quickActionsMenu.visible = true
                            quickActionsMenu.forceActiveFocus()
                        }
                    }
                }
                Rectangle {
                    id: quickActionsMenu
                    objectName: "quickActionsMenu"
                    parent: root.contentItem
                    property point anchorPosition
                    readonly property bool opened: visible
                    readonly property Item contentItem: actionList
                    visible: false
                    z: 100
                    x: Math.max(0, anchorPosition.x - width)
                    y: Math.max(0, anchorPosition.y - height)
                    width: Math.min(map.width, Kirigami.Units.gridUnit * 13)
                    height: Math.min(actionList.implicitHeight, Math.max(anchorPosition.y, width))
                    color: Kirigami.Theme.backgroundColor
                    border.color: Kirigami.Theme.disabledTextColor
                    radius: Kirigami.Units.cornerRadius
                    Keys.onEscapePressed: visible = false

                    QQC.ScrollView {
                        objectName: "quickActionsScroll"
                        anchors.fill: parent
                        clip: true
                        contentWidth: availableWidth
                        Column {
                            id: actionList
                            width: parent.width
                            Repeater {
                                model: (root.profiles?.quickActionsEnabled ? root.profiles.quickActions : [])
                                    .map(id => ({key: id, type: id, name: ""})).concat(root.pluginPackages?.quickActions ?? [])
                                delegate: QQC.ItemDelegate {
                                    required property var modelData
                                    width: actionList.width
                                    objectName: "quickActionRun-" + modelData.key
                                    text: modelData.name || root.quickActionRunName(modelData.type)
                                    enabled: root.quickActionEnabled(modelData.type)
                                    onClicked: {
                                        quickActionsMenu.visible = false
                                        root.runQuickAction(modelData.type, modelData.confirmStop,
                                                            modelData.manualLocation, modelData.simulation)
                                    }
                                }
                            }
                        }
                    }
                }
                QQC.ToolButton {
                    objectName: "clearTransitLine"
                    visible: map.transitLineVisible
                    Layout.fillWidth: true
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 2.5
                    text: "×"
                    Accessible.name: qsTr("Dismiss transport line")
                    onClicked: map.clearTransitLine()
                }
                QQC.Control {
                    id: compass
                    objectName: "mapCompass"
                    parent: page.compactMapChrome ? page : zoomControls
                    x: page.compactMapChrome
                        ? (Qt.application.layoutDirection === Qt.RightToLeft
                            ? page.width - width - Kirigami.Units.largeSpacing : Kirigami.Units.largeSpacing)
                        : 0
                    y: page.compactMapChrome ? Kirigami.Units.largeSpacing + 56 : 0
                    z: page.compactMapChrome ? 40 : 0
                    width: page.compactMapChrome ? 48 : implicitWidth
                    height: page.compactMapChrome ? 48 : implicitHeight
                    visible: !page.compactMapChrome
                             || (root.pageStack.layers.depth === 1 && !placePanel.detailsExpanded)
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 2.5
                    focusPolicy: Qt.StrongFocus
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Map orientation")
                    Accessible.onPressAction: orientationMenu.open()
                    Keys.onSpacePressed: orientationMenu.open()
                    Keys.onReturnPressed: orientationMenu.open()

                    background: Rectangle {
                        visible: page.compactMapChrome
                        radius: width / 2
                        color: map.nightColors ? "#80000000" : "#80ffffff"
                    }
                    contentItem: Item {
                        Image {
                            objectName: "compactCompassIcon"
                            visible: page.compactMapChrome
                            anchors.centerIn: parent
                            width: 24
                            height: 24
                            rotation: -map.azimuth
                            source: Qt.resolvedUrl("compass-"
                                + (map.orientation === MapView.NorthUp ? "north"
                                   : map.orientation === MapView.MovementDirection ? "bearing"
                                   : map.orientation === MapView.CompassDirection ? "direction" : "manual")
                                + (map.nightColors ? "-night.svg" : "-day.svg"))
                        }
                        QQC.Label {
                            objectName: "desktopCompassArrow"
                            visible: !page.compactMapChrome
                            anchors.fill: parent
                            text: "↑"
                            rotation: -map.azimuth
                            color: map.nightColors ? "#cccccc" : "#727272"
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            font.pointSize: Kirigami.Theme.defaultFont.pointSize * 1.5
                            font.bold: true
                        }
                    }

                    TapHandler {
                        exclusiveSignals: TapHandler.SingleTap | TapHandler.DoubleTap
                        onSingleTapped: {
                            if (map.orientation === MapView.NorthUp)
                                root.showPassiveNotification(qsTr("Touch and hold to change orientation mode"))
                            else
                                map.resetRotation()
                        }
                        onDoubleTapped: map.cycleOrientation()
                        onLongPressed: orientationMenu.open()
                    }

                    QQC.Menu {
                        id: orientationMenu
                        title: qsTr("Map orientation")

                        Instantiator {
                            model: root.orientationModes
                            delegate: QQC.MenuItem {
                                required property var modelData
                                objectName: "orientation" + modelData.mode
                                text: modelData.name
                                checkable: true
                                checked: map.orientation === modelData.mode
                                onTriggered: map.orientation = modelData.mode
                            }
                            onObjectAdded: (index, object) => orientationMenu.insertItem(index, object)
                            onObjectRemoved: (index, object) => orientationMenu.removeItem(object)
                        }
                    }
                }
                RowLayout {
                    spacing: 16
                    ColumnLayout {
                        visible: !placePanel.visible || (root.navigationInfo?.enabled ?? false)
                        spacing: 16
                        MapHudButton {
                            objectName: "mapTilt"
                            visible: !placePanel.visible
                            text: map.elevation === 90 ? "3D" : "2D"
                            Accessible.name: map.elevation === 90 ? qsTr("Switch to 3D map") : qsTr("Switch to 2D map")
                            onClicked: map.toggleTilt()
                        }
                        MapHudButton {
                            objectName: "myLocation"
                            visible: root.location !== null
                            opaqueSurface: true
                            locationGlyph: true
                            text: "⊙"
                            Accessible.name: qsTr("My location")
                            checked: root.location !== null && root.location.following
                            onClicked: {
                                if (root.navigationInfo?.enabled)
                                    accessibleLocationDialog.open()
                                else
                                    root.location.recenter()
                            }
                        }
                    }
                    ColumnLayout {
                        spacing: 16
                        MapHudButton {
                            objectName: "mapZoomIn"
                            zoomStep: 1
                            Accessible.name: qsTr("Zoom in")
                            onClicked: map.zoomAt(Qt.point(map.width / 2, map.height / 2), 1)
                        }
                        MapHudButton {
                            objectName: "mapZoomOut"
                            zoomStep: -1
                            Accessible.name: qsTr("Zoom out")
                            onClicked: map.zoomAt(Qt.point(map.width / 2, map.height / 2), -1)
                        }
                    }
                }
            }
        }

        ColumnLayout {
            id: coordinateWidgets
            anchors.top: mapMessage.visible ? mapMessage.bottom : parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.topMargin: Kirigami.Units.largeSpacing
            width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
            visible: map.mapAvailable && map.error.length === 0 && !placePanel.visible && !root.measuring

            Repeater {
                model: root.profiles?.widgets.filter(widget =>
                    widget.enabled && widget.panel === "coordinates") ?? []
                delegate: QQC.Button {
                    id: coordinateButton
                    required property var modelData
                    readonly property bool currentLocation: modelData.id === "coordinates_current_location"
                    readonly property var coordinate: root.location?.coordinate
                    readonly property bool hasCoordinates: !currentLocation || !!coordinate?.isValid
                    readonly property point location: !currentLocation ? map.center : hasCoordinates
                        ? Qt.point(coordinate.longitude, coordinate.latitude) : Qt.point(0, 0)
                    readonly property string formatId: modelData.format || root.profiles.coordinateFormatIds[0]
                    readonly property string formatted: hasCoordinates
                        ? root.profiles.formatCoordinates(formatId, location) : ""

                    objectName: "mapWidget-" + modelData.id
                    Layout.alignment: Qt.AlignHCenter
                    Layout.maximumWidth: coordinateWidgets.width
                    visible: !currentLocation || !!root.location
                    enabled: formatted.length > 0
                    text: hasCoordinates ? (formatted || "—") : qsTr("Searching for GPS…")
                    Accessible.name: qsTr("%1: %2").arg(modelData.label).arg(text)
                    onClicked: {
                        map.copyCoordinates(location, formatted)
                        root.showPassiveNotification(qsTr("Copied to clipboard"))
                    }

                    contentItem: QQC.Label {
                        text: coordinateButton.text
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                    }
                }
            }
        }

        function startCoordinateUpdates() {
            if (root.location && root.profiles?.widgets.some(widget =>
                widget.enabled && widget.id === "coordinates_current_location"))
                root.location.startUpdates()
        }
        Component.onCompleted: startCoordinateUpdates()

        Connections {
            target: root.profiles
            function onWidgetsChanged() { page.startCoordinateUpdates() }
        }

        RadiusRuler {
            anchors.fill: map
            buttonTopMargin: page.compactMapChrome ? 120 : Kirigami.Units.largeSpacing
            mapView: map
            profiles: root.profiles
            location: root.location
            visible: map.mapAvailable && map.error.length === 0 && !placePanel.visible && !root.measuring
                && (root.profiles?.widgets.some(widget => widget.id === "radius_ruler" && widget.enabled) ?? false)
        }

        ColumnLayout {
            id: markerWidgets
            anchors.top: coordinateWidgets.visible && coordinateWidgets.height > 0 ? coordinateWidgets.bottom : parent.top
            anchors.right: parent.right
            anchors.margins: Kirigami.Units.largeSpacing
            readonly property var entries: root.markers?.sideMarkers ?? []
            readonly property var widgets: root.profiles?.widgets.filter(widget => widget.enabled && widget.panel === "markers") ?? []
            property double now: Date.now()
            Timer {
                interval: 1000
                running: markerWidgets.visible
                repeat: true
                onTriggered: markerWidgets.now = Date.now()
            }
            visible: map.mapAvailable && map.error.length === 0 && !placePanel.visible && !root.measuring
                && entries.length > 0 && widgets.length > 0
            Repeater {
                model: markerWidgets.widgets
                delegate: QQC.Button {
                    required property var modelData
                    readonly property int markerIndex: modelData.id === "side_marker_1" ? 0 : 1
                    readonly property var marker: markerWidgets.entries[markerIndex]
                    readonly property var coordinate: root.location?.coordinate
                    readonly property point origin: coordinate?.isValid
                        ? Qt.point(coordinate.longitude, coordinate.latitude) : map.center
                    readonly property real averageSpeed: {
                        const fix = root.location?.coordinate
                        return root.location?.averageSpeed(markerWidgets.now) ?? NaN
                    }
                    objectName: "mapWidget-" + modelData.id
                    Layout.alignment: Qt.AlignRight
                    visible: !!marker
                    text: !marker ? "" : modelData.markerMode === "eta" ? qsTr("ETA · %1").arg((coordinate?.isValid ? root.markers.sideMarkerEta(markerIndex, origin, averageSpeed, markerWidgets.now) : "") || "—")
                        : qsTr("%1 · %2").arg(marker.name).arg(root.markers.sideMarkerDistance(markerIndex, origin, root.profiles.distanceUnit))
                    onClicked: {
                        if (modelData.markerClick === "location")
                            map.showLinkedPlace(marker.location, 15)
                        else
                            root.profiles.setMarkerWidgetOption(modelData.id, "mode", modelData.markerMode === "distance" ? "eta" : "distance")
                    }
                }
            }
        }

        SolarWidgetPanel {
            id: solarWidgets
            anchors.top: markerWidgets.visible ? markerWidgets.bottom : coordinateWidgets.visible && coordinateWidgets.height > 0 ? coordinateWidgets.bottom : parent.top
            anchors.right: parent.right
            anchors.margins: Kirigami.Units.largeSpacing
            profiles: root.profiles
            mapCenter: map.center
            visible: map.mapAvailable && map.error.length === 0 && !placePanel.visible && !root.measuring
                && widgets.length > 0
        }

        DeviceWidgetPanel {
            id: deviceWidgets
            anchors.top: solarWidgets.visible ? solarWidgets.bottom
                : markerWidgets.visible ? markerWidgets.bottom
                : coordinateWidgets.visible && coordinateWidgets.height > 0 ? coordinateWidgets.bottom : parent.top
            anchors.right: parent.right
            anchors.margins: Kirigami.Units.largeSpacing
            battery: root.deviceBattery
            satellites: root.satelliteStatus
            averageSpeed: root.averageSpeed
            cyclingSensor: root.cyclingSensor
            runningSensor: root.runningSensor
            profiles: root.profiles
            mapView: map
            recorder: root.recorder
            trueBearingText: locationWidgets.visible ? locationWidgets.bearingText() : ""
            magneticBearingText: locationWidgets.visible ? locationWidgets.magneticBearingText() : ""
            relativeBearingText: locationWidgets.visible ? locationWidgets.relativeBearingText() : ""
            onRecordingRequested: recordingDialog.open()
            widgets: root.orderedPanelWidgets.filter(widget => widget.enabled
                && (((widget.panel === "device" || widget.id === "trueBearing" || widget.id === "magnetic_bearing" || widget.id === "relative_bearing") && widget.placement === "right") || (root.heartRateActive && widget.panel === "sensors")
                     || (root.recordingActive && root.recorder !== null && widget.panel === "recording"
                         && ((widget.id !== "trip_recording_max_speed" && widget.id !== "trip_recording_avg_speed" && widget.id !== "trip_recording_moving_time" && widget.id !== "trip_recording_uphill" && widget.id !== "trip_recording_downhill" && widget.id !== "trip_recording_slope") || widget.placement === "right"))
                     || (root.developmentActive && widget.panel === "development" && widget.placement === "right"))) ?? []
            visible: map.mapAvailable && map.error.length === 0 && !placePanel.visible && !root.measuring
                && widgets.length > 0
        }

        component PlacedDeviceWidgets: DeviceWidgetPanel {
            required property string placement
            battery: root.deviceBattery
            satellites: root.satelliteStatus
            averageSpeed: root.averageSpeed
            cyclingSensor: root.cyclingSensor
            runningSensor: root.runningSensor
            profiles: root.profiles
            mapView: map
            recorder: root.recorder
            trueBearingText: locationWidgets.visible ? locationWidgets.bearingText() : ""
            magneticBearingText: locationWidgets.visible ? locationWidgets.magneticBearingText() : ""
            relativeBearingText: locationWidgets.visible ? locationWidgets.relativeBearingText() : ""
            onRecordingRequested: recordingDialog.open()
            widgets: root.orderedPanelWidgets.filter(widget => widget.enabled && widget.placement === placement
                && (widget.panel === "device" || widget.id === "trueBearing" || widget.id === "magnetic_bearing" || widget.id === "relative_bearing"
                    || ((widget.id === "trip_recording_max_speed" || widget.id === "trip_recording_avg_speed" || widget.id === "trip_recording_moving_time" || widget.id === "trip_recording_uphill" || widget.id === "trip_recording_downhill" || widget.id === "trip_recording_slope") && root.recordingActive && root.recorder !== null)
                    || (root.developmentActive && widget.panel === "development"))) ?? []
            visible: map.mapAvailable && map.error.length === 0 && !placePanel.visible && !root.measuring
                && widgets.length > 0
        }

        PlacedDeviceWidgets {
            id: leftDeviceWidgets
            placement: "left"
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.topMargin: page.compactMapChrome && compass.visible
                ? compass.y + compass.height + Kirigami.Units.largeSpacing : Kirigami.Units.largeSpacing
            anchors.margins: Kirigami.Units.largeSpacing
        }
        PlacedDeviceWidgets {
            id: topDeviceWidgets
            placement: "top"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: coordinateWidgets.visible && coordinateWidgets.height > 0 ? coordinateWidgets.bottom : parent.top
            anchors.margins: Kirigami.Units.largeSpacing
        }
        PlacedDeviceWidgets {
            id: bottomDeviceWidgets
            placement: "bottom"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.margins: Kirigami.Units.largeSpacing
        }

        ColumnLayout {
            id: vehicleWidgets
            anchors.top: deviceWidgets.visible ? deviceWidgets.bottom : solarWidgets.visible ? solarWidgets.bottom
                : markerWidgets.visible ? markerWidgets.bottom
                : coordinateWidgets.visible && coordinateWidgets.height > 0 ? coordinateWidgets.bottom : parent.top
            anchors.right: parent.right
            anchors.margins: Kirigami.Units.largeSpacing
            visible: root.vehicleMetricsActive && map.mapAvailable && map.error.length === 0
                && !placePanel.visible && !root.measuring && metrics.length > 0
            readonly property var metrics: root.profiles?.widgets.filter(widget =>
                widget.enabled && widget.panel === "obd") ?? []

            Repeater {
                model: vehicleWidgets.metrics
                delegate: QQC.Label {
                    required property var modelData
                    objectName: "mapWidget-" + modelData.id
                    Layout.alignment: Qt.AlignRight
                    readonly property bool speedWidget: modelData.id === "obd_speed"
                    readonly property int reading: speedWidget
                        ? root.obd2Adapter?.speedKmh ?? -1 : root.obd2Adapter?.engineRpm ?? -1
                    text: reading < 0 ? "—" : speedWidget
                        ? UnitFormatter.speed(reading / 3.6,
                            root.profiles?.speedUnit ?? UnitFormatter.KilometersPerHour, true)
                        : qsTr("%1 rpm").arg(reading)
                    padding: Kirigami.Units.smallSpacing
                    Accessible.name: qsTr("%1: %2").arg(modelData.label).arg(text)
                    background: Rectangle {
                        color: Kirigami.Theme.backgroundColor
                        radius: Kirigami.Units.cornerRadius
                    }
                }
            }
        }

        ColumnLayout {
            id: locationWidgets
            anchors.top: vehicleWidgets.visible ? vehicleWidgets.bottom
                : deviceWidgets.visible ? deviceWidgets.bottom
                : solarWidgets.visible ? solarWidgets.bottom
                : markerWidgets.visible ? markerWidgets.bottom
                : coordinateWidgets.visible && coordinateWidgets.height > 0 ? coordinateWidgets.bottom : parent.top
            anchors.right: parent.right
            anchors.margins: Kirigami.Units.largeSpacing
            visible: map.mapAvailable && !!root.location && !placePanel.visible
                && map.error.length === 0 && root.location.message.length === 0

            readonly property var coordinate: root.location?.coordinate
            readonly property var target: map.routePlanner.nextTarget.isValid
                ? map.routePlanner.nextTarget : root.markers?.firstActiveLocation
            readonly property var magneticTarget: map.routePlanner.bearingTarget.isValid
                ? map.routePlanner.bearingTarget : root.markers?.firstActiveLocation
            readonly property var values: ({
                speed: !map.routePlanner.guiding && root.location
                    ? UnitFormatter.speed(root.location.displaySpeed,
                                          root.profiles?.speedUnit ?? UnitFormatter.KilometersPerHour,
                                          map.routePlanner.fastProfile) : "",
                altitude: coordinate?.isValid
                    ? UnitFormatter.altitude(coordinate.altitude,
                                             root.profiles?.altitudeUnit ?? UnitFormatter.Meters) : "",
                trueBearing: bearingText()
            })

            function bearingText(): string {
                if (!coordinate?.isValid || !target?.isValid)
                    return ""
                const bearing = coordinate.azimuthTo(target)
                return UnitFormatter.azimuth(Math.trunc(bearing > 180 ? bearing - 360 : bearing),
                                             root.profiles?.angleUnit ?? UnitFormatter.SignedDegrees)
            }

            function relativeBearingText(): string {
                // Reading coordinate subscribes to fixChanged even when only course or speed changes.
                const origin = root.location?.coordinate
                if (!origin?.isValid || !magneticTarget?.isValid || !root.location)
                    return ""
                const relative = root.location.relativeBearing(magneticTarget, map.compassHeading, Date.now())
                return isFinite(relative)
                    ? UnitFormatter.azimuth(relative, root.profiles?.angleUnit ?? UnitFormatter.SignedDegrees) : ""
            }

            function magneticBearingText(): string {
                if (!coordinate?.isValid || !magneticTarget?.isValid || !root.location)
                    return ""
                const magnetic = root.location.magneticBearing(coordinate, magneticTarget, Date.now())
                return isFinite(magnetic)
                    ? UnitFormatter.azimuth(magnetic, root.profiles?.angleUnit ?? UnitFormatter.SignedDegrees) + " M" : ""
            }

            Repeater {
                model: root.profiles?.widgets.filter(widget =>
                    widget.enabled && ((widget.panel === "location" && widget.id !== "trueBearing"
                                        && widget.id !== "magnetic_bearing" && widget.id !== "relative_bearing") || widget.id === "speed")) ?? []
                delegate: QQC.Label {
                    required property var modelData
                    objectName: "mapWidget-" + modelData.id
                    Layout.alignment: Qt.AlignRight
                    visible: text.length > 0
                    text: locationWidgets.values[modelData.id] ?? ""
                    padding: Kirigami.Units.smallSpacing
                    Accessible.name: qsTr("%1: %2").arg(modelData.label).arg(text)
                    background: Rectangle {
                        color: Kirigami.Theme.backgroundColor
                        radius: Kirigami.Units.cornerRadius
                    }
                }
            }
        }

        RoutePanel {
            id: routePanel
            compactLayout: page.compactMapChrome
            widgets: root.profiles?.widgets ?? []

            anchors.left: parent.left
            anchors.bottom: parent.bottom
            width: compactLayout ? parent.width : Math.min(parent.width, Kirigami.Units.gridUnit * 26)
            planner: map.routePlanner
            location: root.location
            simulating: map.simulateNavigation && map.routePlanner.guiding
            visible: !root.measuring && !placePanel.visible
                     && (map.routePlanner.state !== RoutePlanner.Idle || map.routePlanner.resumePending)
            onDirectionsRequested: {
                if (map.routePlanner.publicTransport && map.transitLineVisible)
                    map.showTransitRoute()
                root.pageStack.layers.push(directionsPage)
            }
            onStopsRequested: root.pageStack.layers.push(routeStopsPage)
            onEditRoutePointRequested: point => root.openRoutePointChooser(point, true)
            onOptionsRequested: {
                if (page.compactMapChrome)
                    routeSettingsSheet.open()
                else
                    root.pageStack.layers.push(routeOptionsPage)
            }
            onShowTransitRequested: map.showTransitRoute()
            onFindParkingRequested: {
                map.routePlanner.continueAfterArrival()
                map.search.browseAddresses(MapSearch.Everywhere)
                map.search.query = ""
                map.search.selectCategory("parking")
                root.pageStack.layers.push(searchPage)
            }
        }

        MeasureRoutePanel {
            id: measurementPanel
            compactLayout: !root.globalDrawer.isMenu
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            width: Math.min(parent.width, Kirigami.Units.gridUnit * 26)
            visible: root.measuring
            editor: measurement
            profiles: root.profiles
            canSave: root.tracks !== null
            canNavigate: map.mapName.length > 0 && measurement.paths.length === 1
            suggestedName: () => measurement.sourceName || (root.tracks ? root.tracks.suggestedRouteName() : "")
            onCloseRequested: root.stopMeasurement()
            onNavigateRequested: {
                if (map.navigateMeasurement(measurement))
                    root.stopMeasurement()
            }
            onSaveRequested: name => {
                const error = map.saveMeasurement(measurement, name)
                if (error.length)
                    showSaveError(error)
                else
                    finishSaving()
            }
        }

        PlacePanel {
            id: placePanel

            compactLayout: page.compactMapChrome
            mapZoom: Math.round(map.zoom)
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            width: compactLayout ? parent.width : Math.min(parent.width, Kirigami.Units.gridUnit * 26)
            z: detailsExpanded ? 50 : 0
            favoritesAvailable: root.favorites !== null
            markersAvailable: root.markers !== null
            parkingAvailable: root.parkingActive
            audioNoteAvailable: root.mediaNotesActive && root.mediaCapture !== null
            trackWaypointsAvailable: (root.tracks?.count ?? 0) > 0 || waypointDialog.recordingAvailable
            osmNotesAvailable: root.editingActive && root.osmNotes !== null
            osmPoiEditsAvailable: root.editingActive && root.osmPoiEdits !== null
            parkedHere: root.parkingActive && root.favorites?.parking.location === location
            parkingReminderAvailable: parkedHere
                && !isNaN(root.favorites?.parking.pickup?.getTime())
            parkingDetails: {
                const parking = root.favorites?.parking
                if (!parkedHere || !parking)
                    return ""
                if (parking.pickup && !isNaN(parking.pickup.getTime())) {
                    const difference = parking.pickup.getTime() - parkingNow
                    const minutes = Math.ceil(Math.abs(difference) / 60000)
                    const status = difference < 0
                        ? qsTr("%1 min overdue").arg(minutes)
                        : qsTr("%1 min left").arg(minutes)
                    return qsTr("Pick up by %1 · %2")
                        .arg(Qt.formatDateTime(parking.pickup, Locale.ShortFormat)).arg(status)
                }
                return qsTr("No time limit")
            }
            routeStopsAvailable: !map.routePlanner.guiding && !map.routePlanner.followingTrack && !map.routePlanner.publicTransport
                && (map.routePlanner.state === RoutePlanner.Ready || map.routePlanner.state === RoutePlanner.Failed)
            roadAvoidanceAvailable: map.routePlanner.canAvoidRoad
            measurementAvailable: !map.routePlanner.guiding
            profiles: root.profiles
            onWikipediaRequested: root.openWikipedia(location, placeName, osmPoi.wikipedia ?? "")
            onMeasureRequested: root.startMeasurement(location)
            onClosed: map.clearSelectedPlace()
            onSearchNearbyRequested: coordinates => {
                map.search.leaveFavoriteGroup()
                map.search.category = ""
                map.search.browseAddresses(MapSearch.Everywhere)
                map.search.query = ""
                dismiss()
                root.pageStack.layers.push(searchPage, { nearbyOrigin: coordinates })
            }
            onCopyRequested: formatted => map.copyCoordinates(location, formatted)
            onFavoriteRequested: addFavorite.showFor(location, placeName, "", "")
            onParkingRequested: parkingDialog.showFor(location, parkedHere)
            onParkingReminderRequested: parkingReminderExport.openForParking()
            onTrackWaypointRequested: waypointDialog.showFor(location, placeName, detail, waypointFile, trackWaypoint)
            onAudioNoteRequested: {
                mediaCaptureDialog.mode = MediaCaptureDialog.Audio
                mediaCaptureDialog.location = location
                mediaCaptureDialog.open()
            }
            onPhotoNoteRequested: {
                mediaCaptureDialog.mode = MediaCaptureDialog.Photo
                mediaCaptureDialog.location = location
                mediaCaptureDialog.open()
            }
            onVideoNoteRequested: {
                mediaCaptureDialog.mode = MediaCaptureDialog.Video
                mediaCaptureDialog.location = location
                mediaCaptureDialog.open()
            }
            onOsmNoteRequested: {
                newOsmNote.location = location
                osmNoteText.clear()
                newOsmNote.open()
            }
            onOsmPoiRequested: {
                const draft = osmPoi.id ? root.osmPoiEdits.draft(osmPoi.id) : ({})
                poiEditor.showFor(Object.assign({location}, osmPoi, draft))
            }
            onOsmPoiDeletionRequested: {
                deleteOsmPoi.source = Object.assign({location}, osmPoi)
                deleteOsmPoi.open()
            }
            onMarkerRequested: {
                if (root.markers.add(placeName, location))
                    dismiss()
                else
                    root.showPassiveNotification(root.markers.error)
            }
            onDirectionsFromRequested: {
                map.routePlanner.beginFrom(location)
                dismiss()
            }
            onDirectionsToRequested: {
                map.routeToPlace(location, navigationAddress || placeName, !!navigationAddress)
                dismiss()
            }
            onRouteStopPositionRequested: (location, position) => {
                if (map.routePlanner.insertStop(location, position, navigationAddress || "", !!navigationAddress))
                    dismiss()
            }
            onAvoidRoadRequested: {
                map.avoidRoadAtPlace(location)
                dismiss()
            }
        }
    }

    TrackWaypointDialog {
        id: waypointDialog
        tracks: root.tracks
        recorder: root.recordingAvailable ? root.recorder : null
        compactLayout: !root.globalDrawer.isMenu
        onSaved: fileName => {
            if (editing) {
                placePanel.dismiss()
            } else {
                root.showPassiveNotification(fileName ? qsTr("Waypoint saved to %1").arg(fileName)
                    : qsTr("Waypoint saved to the current recording"))
            }
        }
    }
}
