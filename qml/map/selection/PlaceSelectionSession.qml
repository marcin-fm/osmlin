pragma ComponentBehavior: Bound

import QtQuick
import Osmlin

// Owns selection publication and its camera ordering for each source.
PlacePanel {
    id: session

    required property MapView mapView

    function show(coordinates: point, name: string, description: string, favorite: bool,
                  selection = ({})) {
        resetSelectionUi()
        location = coordinates
        placeName = name
        placeAddress = ""
        navigationAddress = ""
        detail = description
        saved = favorite
        wikipedia = false
        historical = false
        osmPoi = selection.osmPoi ?? ({})
        waypointFile = selection.waypointFile ?? ""
        trackWaypoint = selection.trackWaypoint ?? ({})
        placeAddress = selection.address ?? ""
        navigationAddress = selection.navigationAddress ?? ""
        opened = true
    }

    function dismiss() {
        if (opened) {
            resetDismissalUi()
            opened = false
            closed()
        }
    }


    // show() resets the previous selection and can synchronously notify observers.
    // Map picks already have a map position. Don't recenter or break following.
    function selectAisTarget(coordinates: point, target) {
        const name = target.name || qsTranslate("Main", "AIS object with MMSI %1").arg(target.mmsi)
        let description = qsTranslate("Main", "MMSI: %1").arg(target.mmsi)
        if (target.speed !== undefined)
            description += "\n" + qsTranslate("Main", "Speed: %1 kn").arg(target.speed)
        if (target.course !== undefined)
            description += "\n" + qsTranslate("Main", "Course: %1°").arg(target.course)
        show(coordinates, name, description, false)
    }

    function selectPoi(coordinates: point, name: string, category: string, hasWikipedia: bool, poi) {
        show(coordinates, name, category, false)
        wikipedia = hasWikipedia
        osmPoi = poi
    }

    function selectTrackWaypoint(fileName: string, waypoint) {
        show(waypoint.location, waypoint.name, waypoint.description, false)
        waypointFile = fileName
        trackWaypoint = waypoint
    }

    function selectSavedWaypoint(fileName: string, waypoint) {
        mapView.showPlace(waypoint.location)
        selectTrackWaypoint(fileName, waypoint)
    }

    // My Places and markers move the map first. Standalone Favorites and
    // search publish the complete selection before unlinking the camera.
    function selectSavedPlace(coordinates, name, description, favorite, address = undefined) {
        mapView.showPlace(coordinates)
        show(coordinates, name, description, favorite)
        if (address !== undefined)
            placeAddress = address
    }

    function selectFavorite(coordinates, name, description, address) {
        show(coordinates, name, description, true)
        placeAddress = address
        mapView.showPlace(coordinates)
    }

    function selectSearchPlace(coordinates: point, name: string, description: string, favorite: bool,
                               address: string, navigationName: string, hasWikipedia: bool,
                               poi, isHistorical: bool, zoom: int) {
        show(coordinates, name, description, favorite)
        placeAddress = address
        navigationAddress = navigationName
        wikipedia = hasWikipedia
        osmPoi = poi
        historical = isHistorical
        mapView.showLinkedPlace(coordinates, zoom)
    }

    onClosed: mapView.clearSelectedPlace()
}
