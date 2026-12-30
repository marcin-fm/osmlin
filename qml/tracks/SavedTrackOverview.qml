import QtQuick
import Osmlin

TrackOverviewPage {
    id: overview

    required property var layers
    required property var mapView
    required property var measurementPanel
    property var travelContext: null
    returnsToArticle: travelContext !== null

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
        mapView.placeActionsPanel.dismiss()
        if (!selectedPage || layers.currentItem !== selectedPage)
            return
        const row = tracks.rowForIdentity(identity)
        if (row < 0)
            return
        if (!mapView.showTrack(row) && selectedPage && layers.currentItem === selectedPage
                && tracks.rowForIdentity(identity) >= 0 && tracks.error)
            notificationRequested(tracks.error)
        if (!selectedPage || layers.currentItem !== selectedPage)
            return
        travelContextSelected(context)
        layers.clear()
    }
    onDirectionsRequested: (segment, route) => {
        const selectedPage = overview
        const identity = entryIdentity
        const stack = layers
        const view = mapView
        const library = tracks
        const pageCurrent = () => selectedPage && stack && stack.currentItem === selectedPage
                                  && selectedPage.entryIdentity === identity
                                  && selectedPage.tracks === library && view
        if (!pageCurrent() || !library)
            return
        const source = library.rowForIdentity(identity)
        const selection = source < 0 ? "" : view.followSavedTrack(source, segment, route)
        if (!selection) {
            if (pageCurrent())
                notificationRequested(qsTranslate("Main", "Could not open the GPX track."))
            return
        }
        // The accepted document may outlive its library row.
        const current = () => pageCurrent() && view.routePlanner.isCurrentTrackSelection(selection)
        if (!current())
            return
        mapView.placeActionsPanel.dismiss()
        if (!current())
            return
        const row = library ? library.rowForIdentity(identity) : -1
        if (row >= 0 && !view.showTrack(row, selection) && current()
                && library && library.rowForIdentity(identity) >= 0 && library.error)
            notificationRequested(library.error)
        if (current())
            stack.clear()
    }
    onEditRequested: (segment, route) => {
        if (!measurementPanel.loadTrack(overview.trackRow, segment, route)) {
            notificationRequested(qsTranslate("Main", "This GPX track has no points to edit."))
            return
        }
        layers.clear()
    }
    onWaypointChosen: (fileName, waypoint) => {
        const panel = mapView.placeActionsPanel
        layers.clear()
        panel.selectSavedWaypoint(fileName, waypoint)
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
