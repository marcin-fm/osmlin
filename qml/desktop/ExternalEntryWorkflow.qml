import QtQuick
import Osmlin

QtObject {
    id: workflow

    required property var mapView
    required property var layers
    required property var placePanel
    required property var favorites
    required property var location
    required property bool measuring
    required property bool recordingAvailable
    property string pendingShortcut: ""
    property var pendingGeoLink: null

    signal stopMeasurementRequested()
    signal recordingRequested()
    signal myPlacesRequested()
    signal searchRequested()
    signal routeRequested()
    signal notificationRequested(string message)

    function openGeoLink(target) {
        if (mapView.mapsLoading) {
            pendingGeoLink = target
            return
        }
        if (measuring)
            stopMeasurementRequested()
        layers.clear()
        placePanel.dismiss()
        if (target.navigationUrl !== undefined) {
            if (!mapView.openNavigationLink(target.navigationUrl))
                notificationRequested(qsTranslate("Main", "The navigation link has no valid destination."))
        } else if (target.query.length) {
            mapView.search.browseAddresses(MapSearch.Everywhere)
            mapView.search.query = target.query
            searchRequested()
        } else {
            mapView.showLinkedPlace(target.location, target.zoom)
            placePanel.show(target.location, target.label, "", false)
        }
    }

    function launchShortcut(id) {
        if (id === "start_recording") {
            if (recordingAvailable)
                recordingRequested()
        } else if (id === "my_places") {
            myPlacesRequested()
        } else if (mapView.mapsLoading) {
            pendingShortcut = id
        } else if (!mapView.mapName.length) {
            notificationRequested(qsTranslate("Main", "Open an offline map first."))
        } else if (id === "search") {
            searchRequested()
        } else if (id === "navigate_to") {
            routeRequested()
        } else if (id === "navigate_to_home" || id === "navigate_to_work") {
            const home = id === "navigate_to_home"
            const target = favorites?.specialLocation(home ? "home" : "work")
            if (target === undefined || target === null) {
                notificationRequested(home ? qsTranslate("Main", "No home location is saved.")
                                           : qsTranslate("Main", "No work location is saved."))
            } else {
                location?.startUpdates()
                mapView.routeToPlace(target)
            }
        }
    }

    function mapsLoadingChanged() {
        if (!mapView.mapsLoading && pendingShortcut.length) {
            const id = pendingShortcut
            pendingShortcut = ""
            launchShortcut(id)
        }
        if (!mapView.mapsLoading && pendingGeoLink) {
            const target = pendingGeoLink
            pendingGeoLink = null
            openGeoLink(target)
        }
    }
}
