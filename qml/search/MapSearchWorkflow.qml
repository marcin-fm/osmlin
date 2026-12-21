pragma ComponentBehavior: Bound

import QtQuick
import Osmlin

QtObject {
    id: workflow

    required property var mapView
    required property var placePanel
    required property ApplicationProfiles profiles
    required property SearchHistory history
    required property SearchHistory navigationHistory
    required property Tracks tracks
    required property bool compactLayout

    signal closeRequested()
    signal historyTrackChosen(int row, string name)
    signal placeChosen(point location, string title, string detail, bool wikipedia, var osmPoi,
                       bool historical, string address, bool favorite, var historyPoi,
                       bool coordinateResult, string navigationAddress, int zoom)

    function commitPlace(location, title, detail, wikipedia, osmPoi, historical,
                         address, favorite, historyPoi, coordinateResult, navigationAddress, zoom) {
        placePanel.show(location, title, detail, favorite)
        placePanel.placeAddress = address
        placePanel.navigationAddress = navigationAddress
        placePanel.wikipedia = wikipedia
        placePanel.osmPoi = osmPoi
        placePanel.historical = historical
        mapView.showLinkedPlace(location, zoom)
        if (!historical) {
            if (historyPoi && Object.keys(historyPoi).length)
                history?.recordPoi(title, detail, location, historyPoi)
            else
                history?.record(title, detail, location)
        }
    }

    property Component page: Component {
        SearchPage {
            search: workflow.mapView.search
            compactLayout: workflow.compactLayout
            profiles: workflow.profiles
            history: workflow.history
            navigationHistory: workflow.navigationHistory
            tracks: workflow.tracks
            historyMapCenter: workflow.mapView.center
            historyLocation: workflow.mapView.location
            onCloseRequested: workflow.closeRequested()
            onHistoryTrackChosen: (row, name) => workflow.historyTrackChosen(row, name)
            onPlaceChosen: (location, title, detail, wikipedia, osmPoi, historical, address, favorite,
                            historyPoi, coordinateResult, navigationAddress, zoom) =>
                workflow.placeChosen(location, title, detail, wikipedia, osmPoi, historical,
                                     address, favorite, historyPoi, coordinateResult, navigationAddress, zoom)
        }
    }
}
