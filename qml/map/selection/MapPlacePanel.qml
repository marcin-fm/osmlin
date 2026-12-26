pragma ComponentBehavior: Bound

import QtQuick
import Osmlin

// Owns map selection, including when to move the camera and publish source metadata.
PlacePanel {
    id: panel

    required property MapView mapView
    required property MeasureRouteSession measurementSession
    required property Window dialogWindow
    required property Favorites favorites
    required property MediaCapture mediaCapture
    property MapMarkers markers

    signal notificationRequested(string message)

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

    mapZoom: Math.round(mapView.zoom)
    markersAvailable: markers !== null
    routeStopsAvailable: !mapView.routePlanner.guiding && !mapView.routePlanner.followingTrack
        && !mapView.routePlanner.publicTransport
        && (mapView.routePlanner.state === RoutePlanner.Ready || mapView.routePlanner.state === RoutePlanner.Failed)
    roadAvoidanceAvailable: mapView.routePlanner.canAvoidRoad
    measurementAvailable: !mapView.routePlanner.guiding

    favoritesAvailable: favorites !== null
    parkedHere: parkingAvailable && favorites?.parking.location === location
    parkingPickup: favorites?.parking.pickup ?? null
    parkingReminderAvailable: parkedHere && !isNaN(favorites?.parking.pickup?.getTime())
    onParkingRequested: parkingDialog.showFor(location, parkedHere)
    onParkingReminderRequested: parkingDialog.openReminderExport()

    ParkingDialog {
        id: parkingDialog
        parent: panel.dialogWindow.contentItem
        favorites: panel.favorites
        fileDialogWindow: panel.dialogWindow
        onParkingSaved: (position, removing) => {
            if (removing)
                panel.dismiss()
            else
                panel.show(position, qsTranslate("Main", "Parking position"), "", true)
        }
        onReminderExportFailed: error => panel.notificationRequested(error)
    }

    onAudioNoteRequested: mediaCaptureDialog.showFor(MediaCaptureDialog.Audio, location)
    onPhotoNoteRequested: mediaCaptureDialog.showFor(MediaCaptureDialog.Photo, location)
    onVideoNoteRequested: mediaCaptureDialog.showFor(MediaCaptureDialog.Video, location)

    MediaCaptureDialog {
        id: mediaCaptureDialog
        parent: panel.dialogWindow.contentItem
        capture: panel.mediaCapture
    }

    onMeasureRequested: measurementSession.start(location)
    onClosed: mapView.clearSelectedPlace()
    onCopyRequested: formatted => mapView.copyCoordinates(location, formatted)
    onMarkerRequested: {
        if (markers.add(placeName, location))
            dismiss()
        else
            notificationRequested(markers.error)
    }
    onDirectionsFromRequested: {
        mapView.routePlanner.beginFrom(location)
        dismiss()
    }
    onDirectionsToRequested: {
        mapView.routeToPlace(location, navigationAddress || placeName, !!navigationAddress)
        dismiss()
    }
    onRouteStopPositionRequested: (location, position) => {
        if (mapView.routePlanner.insertStop(location, position, navigationAddress || "", !!navigationAddress))
            dismiss()
    }
    onAvoidRoadRequested: {
        mapView.avoidRoadAtPlace(location)
        dismiss()
    }
}
