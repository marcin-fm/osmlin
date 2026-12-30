pragma ComponentBehavior: Bound

import QtQuick
import Osmlin

// Connects place actions to their feature owners.
PlaceSelectionSession {
    id: panel

    required property MeasureRouteSession measurementSession
    required property Window dialogWindow
    required property Favorites favorites
    required property MediaCapture mediaCapture
    property MapMarkers markers

    signal notificationRequested(string message)

    mapZoom: Math.round(mapView.zoom)
    markersAvailable: markers !== null
    markerState: {
        markerRevision
        return markers ? markers.markerState(markerIdentity) : -1
    }
    property int markerRevision: 0
    Connections {
        target: panel.markers
        function onModelReset() { panel.markerRevision++ }
        function onDataChanged() { panel.markerRevision++ }
        function onRowsInserted() { panel.markerRevision++ }
        function onRowsRemoved() { panel.markerRevision++ }
    }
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
    onCopyRequested: formatted => {
        mapView.copyCoordinates(location, formatted)
        notificationRequested(qsTranslate("Main", "Copied to clipboard"))
    }
    onMarkerRequested: {
        if (markerIdentity.length > 0) {
            if (markerState >= 0 && markers.setPassedById(markerIdentity, markerState === 0))
                dismiss()
            else if (markers.error.length > 0)
                notificationRequested(markers.error)
        } else if (markers.addPoi(placeName, location, osmPoi.markerOrigin ?? ""))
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
