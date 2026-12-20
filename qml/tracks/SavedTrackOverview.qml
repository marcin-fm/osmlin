import QtQuick
import Osmlin

TrackOverviewPage {
    id: overview

    required property var layers
    required property var mapView
    required property var placePanel
    required property var measurementPanel
    property var travelContext: null

    signal travelContextSelected(var context)
    signal notificationRequested(string message)
    signal savedPlaceRequested(point location, string title, string detail)

    onCloseRequested: layers.pop()
    onAnalysisRequested: analysis => layers.push(analysisPage, {
        analysis,
        trackRow: overview.trackRow
    })
    onShowOnMap: {
        const identity = overview.entryIdentity
        const context = overview.travelContext
        const selectedPage = overview
        if (layers.currentItem !== selectedPage || tracks.rowForIdentity(identity) < 0)
            return
        placePanel.dismiss()
        if (!selectedPage || layers.currentItem !== selectedPage)
            return
        const row = tracks.rowForIdentity(identity)
        if (row < 0)
            return
        mapView.showTrack(row)
        travelContextSelected(context)
        layers.clear()
    }
    onDirectionsRequested: (segment, route) => {
        if (!mapView.followTrack(trackRow, segment, route)) {
            notificationRequested(qsTranslate("Main", "Could not open the GPX track."))
            return
        }
        placePanel.dismiss()
        mapView.showTrack(trackRow)
        layers.clear()
    }
    onEditRequested: (segment, route) => {
        if (!measurementPanel.loadTrack(overview.trackRow, segment, route)) {
            notificationRequested(qsTranslate("Main", "This GPX track has no points to edit."))
            return
        }
        layers.clear()
    }
    onWaypointChosen: (fileName, waypoint) => {
        layers.clear()
        mapView.showPlace(waypoint.location)
        placePanel.show(waypoint.location, waypoint.name, waypoint.description, false)
        placePanel.waypointFile = fileName
        placePanel.trackWaypoint = waypoint
    }
    onIntervalChosen: (location, title, description) => {
        tracks.setShown(trackRow, true)
        savedPlaceRequested(location, title, description)
    }

    Component {
        id: analysisPage
        TrackAnalysisPage {
            required property int trackRow
            profiles: overview.profiles
            mapAvailable: overview.mapView.mapAvailable
            onCloseRequested: overview.layers.pop()
            onShowPointOnMap: (location, detail) => {
                overview.tracks.setShown(trackRow, true)
                overview.savedPlaceRequested(location, qsTranslate("Main", "Track point"), detail)
            }
        }
    }
}
