import QtQuick
import QtCore
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: controller
    objectName: "firstRunController"

    required property real windowWidth
    property bool firstRun: false
    required property MapDownloads downloads
    required property var mapView
    required property MapLocation location
    required property bool storageAvailable
    required property bool fileRestoreAvailable
    required property bool cloudRestoreAvailable
    required property bool compactLayout
    required property string drawerIconSource
    required property var layers

    property alias drawerAction: downloadsAction

    property bool locating: false
    property bool locationTimedOut: false
    property bool restoring: false
    property bool storageFromMaps: false
    property bool mapsVisited: false
    property bool nearby: false
    property bool nearbyFallback: false

    signal completed()
    signal storageRequested()
    signal fileRestoreRequested()
    signal cloudRestoreRequested()
    signal closeRequested()
    signal mapRequested(url file)
    signal weatherRequested(url file)
    signal notificationRequested(string message)

    MapDownloadConsentDialogs {
        downloads: controller.downloads
    }
    DuplicateMapDialog {
        downloads: controller.downloads
    }
    InstalledDownloadReactions {
        downloads: controller.downloads
        mapView: controller.mapView
        onFontInstalled: controller.notificationRequested(qsTranslate("Main", "Restart osmlin to use the installed font."))
        onFontRemoved: controller.notificationRequested(qsTranslate("Main", "Restart osmlin to apply the font change."))
    }

    Settings {
        id: firstRunSettings
        category: "firstRun"
    }

    function endLocationWait() {
        locating = false
        locationTimer.stop()
    }

    function finish() {
        endLocationWait()
        if (firstRun) {
            firstRunSettings.setValue("completed", true)
            firstRunSettings.setValue("stage", "welcome")
            firstRunSettings.setValue("nearby", false)
            firstRunSettings.setValue("nearbyPending", false)
            firstRunSettings.sync()
            firstRun = false
            completed()
        }
        firstRunDialog.close()
    }

    function page() {
        return offlineMapsPage
    }

    function openPage() {
        layers.push(page())
    }

    function openFromDrawer() {
        downloads.openBrowser()
        openPage()
    }

    Kirigami.Action {
        id: downloadsAction
        objectName: "offlineMapsAction"

        text: controller.downloads?.drawerUpdateCount > 0
              ? qsTranslate("Main", "%1 (%L2)", "Drawer action with the number of available updates")
                    .arg(qsTranslate("Main", "Offline maps")).arg(controller.downloads.drawerUpdateCount)
              : qsTranslate("Main", "Offline maps")
        icon.name: !controller.compactLayout ? "folder-download" : ""
        icon.source: controller.drawerIconSource
        visible: controller.downloads !== null
        onTriggered: controller.openFromDrawer()
    }

    function openWikipedia(location, title) {
        downloads.view = MapDownloads.AllMaps
        downloads.selectWikipediaAt(location, title)
        openPage()
    }

    function openFromNotification() {
        openPage()
    }

    function openFromArticle() {
        openPage()
    }

    function closePage() {
        layers.pop()
        mapsClosed()
    }

    function weatherOpened() {
        layers.pop()
    }

    function openMaps(useLocation, position) {
        endLocationWait()
        const wasNearby = nearby || nearbyFallback
        const selectedPosition = position || (location ? location.coordinate : null)
        nearby = useLocation && selectedPosition && selectedPosition.isValid
        nearbyFallback = false
        if (nearby) {
            firstRunSettings.setValue("latitude", selectedPosition.latitude)
            firstRunSettings.setValue("longitude", selectedPosition.longitude)
            if (!downloads.selectNearbyStandardMaps(Qt.point(selectedPosition.longitude, selectedPosition.latitude))) {
                nearby = false
                nearbyFallback = true
            }
        } else if (!mapsVisited || wasNearby) {
            downloads.browseStandardMaps()
        }
        mapsVisited = true
        firstRunSettings.setValue("stage", "maps")
        firstRunSettings.setValue("nearby", nearby)
        firstRunSettings.setValue("nearbyPending", nearbyFallback)
        firstRunSettings.sync()
        firstRunDialog.close()
        openPage()
    }

    function cancelNearby() {
        nearby = false
        nearbyFallback = false
        firstRunSettings.setValue("nearby", false)
        firstRunSettings.setValue("nearbyPending", false)
        firstRunSettings.sync()
    }

    function requestStorageFromMaps() {
        storageFromMaps = true
        storageRequested()
    }

    function storageClosed() {
        if (firstRun && !storageFromMaps)
            firstRunDialog.open()
        storageFromMaps = false
    }

    function fileRestoreClosed() {
        restoring = false
        if (firstRun)
            firstRunDialog.open()
    }

    function cloudRestoreClosed() {
        if (restoring)
            fileRestoreClosed()
    }

    function browseAllMaps() {
        downloads.browseStandardMaps()
        cancelNearby()
    }

    function mapsClosed() {
        if (firstRun)
            returnFromMaps()
    }

    function mapOpened() {
        if (firstRun)
            finish()
    }

    function returnFromMaps() {
        nearby = false
        nearbyFallback = false
        firstRunSettings.setValue("nearby", false)
        firstRunSettings.setValue("nearbyPending", false)
        firstRunSettings.setValue("stage", "welcome")
        firstRunSettings.sync()
        firstRunDialog.open()
    }

    function start() {
        if (firstRun && downloads) {
            Qt.callLater(function() {
                if (firstRunSettings.value("stage", "welcome") === "maps") {
                    nearby = firstRunSettings.value("nearby", false)
                        || firstRunSettings.value("nearbyPending", false)
                    if (nearby) {
                        if (!downloads.selectNearbyStandardMaps(Qt.point(firstRunSettings.value("longitude", 0),
                                                                         firstRunSettings.value("latitude", 0)))) {
                            nearby = false
                            nearbyFallback = true
                            firstRunSettings.setValue("nearby", false)
                            firstRunSettings.setValue("nearbyPending", true)
                            firstRunSettings.sync()
                        } else {
                            firstRunSettings.setValue("nearby", true)
                            firstRunSettings.setValue("nearbyPending", false)
                            firstRunSettings.sync()
                        }
                    } else {
                        downloads.browseStandardMaps()
                    }
                    mapsVisited = true
                    openPage()
                } else {
                    firstRunDialog.open()
                }
            })
        }
    }

    Component.onCompleted: start()

    Timer {
        id: locationTimer
        objectName: "firstRunLocationTimer"
        interval: 15000
        onTriggered: {
            controller.locating = false
            controller.locationTimedOut = true
        }
    }

    Connections {
        target: controller.location
        function onDevicePositionUpdated(coordinate) {
            if (controller.locating)
                controller.openMaps(true, coordinate)
        }
        function onUpdatesStopped() {
            if (controller.locating) {
                controller.endLocationWait()
                controller.locationTimedOut = true
            }
        }
    }

    Connections {
        target: controller.downloads
        function onRegionBoundariesChanged() {
            if (!controller.firstRun || !controller.nearbyFallback || !controller.downloads.regionBoundariesAvailable)
                return
            const point = Qt.point(firstRunSettings.value("longitude", 0), firstRunSettings.value("latitude", 0))
            if (controller.downloads.selectNearbyStandardMaps(point)) {
                controller.nearby = true
                controller.nearbyFallback = false
                firstRunSettings.setValue("nearby", true)
                firstRunSettings.setValue("nearbyPending", false)
                firstRunSettings.sync()
            }
        }
        function onMapInstalled(file) {
            if (controller.firstRun && controller.downloads.isStandardMap(file))
                controller.finish()
        }
    }

    FirstRunDialog {
        id: firstRunDialog
        windowWidth: controller.windowWidth
        locationMessage: controller.location?.message ?? ""
        locating: controller.locating
        locationTimedOut: controller.locationTimedOut
        locationAvailable: controller.location !== null
        storageAvailable: controller.storageAvailable
        fileRestoreAvailable: controller.fileRestoreAvailable
        cloudRestoreAvailable: controller.cloudRestoreAvailable
        onLocationRequested: {
            controller.locationTimedOut = false
            controller.locating = true
            if (!controller.location.startUpdates()) {
                controller.locating = false
                controller.locationTimedOut = true
            } else if (controller.locating) {
                locationTimer.restart()
            }
        }
        onManualRequested: controller.openMaps(false, null)
        onStorageRequested: {
            controller.endLocationWait()
            controller.storageFromMaps = false
            firstRunDialog.close()
            controller.storageRequested()
        }
        onFileRestoreRequested: {
            controller.endLocationWait()
            controller.restoring = true
            firstRunDialog.close()
            controller.fileRestoreRequested()
        }
        onCloudRestoreRequested: {
            controller.endLocationWait()
            controller.restoring = true
            firstRunDialog.close()
            controller.cloudRestoreRequested()
        }
        onSkipRequested: controller.finish()
    }

    Component {
        id: offlineMapsPage

        OfflineMapsPage {
            objectName: "firstRunOfflineMapsPage"
            downloads: controller.downloads
            compactLayout: controller.compactLayout
            firstRun: controller.firstRun
            nearbyOffer: controller.nearby
            nearbyFallback: controller.nearbyFallback
            storageAvailable: controller.storageAvailable
            onBrowseAllRequested: controller.browseAllMaps()
            onCancelNearbyRequested: controller.cancelNearby()
            onStorageRequested: controller.requestStorageFromMaps()
            onSkipSetupRequested: {
                controller.finish()
                controller.layers.pop()
            }
            onCloseRequested: {
                controller.layers.pop()
                controller.mapsClosed()
            }
            onOpenMap: file => {
                controller.mapRequested(file)
                controller.mapOpened()
                controller.layers.pop()
            }
            onOpenWeather: file => {
                controller.weatherRequested(file)
            }
        }
    }
}
