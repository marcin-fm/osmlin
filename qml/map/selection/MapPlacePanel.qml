pragma ComponentBehavior: Bound

import QtQuick
import Osmlin

// Owns the selected-place actions that operate directly on the map.
PlacePanel {
    id: panel

    required property MapView mapView
    required property MeasureRouteSession measurementSession
    property MapMarkers markers

    signal notificationRequested(string message)

    mapZoom: Math.round(mapView.zoom)
    markersAvailable: markers !== null
    routeStopsAvailable: !mapView.routePlanner.guiding && !mapView.routePlanner.followingTrack
        && !mapView.routePlanner.publicTransport
        && (mapView.routePlanner.state === RoutePlanner.Ready || mapView.routePlanner.state === RoutePlanner.Failed)
    roadAvoidanceAvailable: mapView.routePlanner.canAvoidRoad
    measurementAvailable: !mapView.routePlanner.guiding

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
