pragma ComponentBehavior: Bound

import QtQuick
import Osmlin
import org.kde.kirigami as Kirigami

QtObject {
    id: workflow

    required property var mapView
    required property ApplicationProfiles profiles
    required property SearchHistory history
    required property SearchHistory navigationHistory
    required property Tracks tracks
    required property bool compactLayout
    property var offlineMapsAction: null

    property var action: Kirigami.Action {
        objectName: "searchAction"

        text: qsTranslate("Main", "Search")
        icon.source: workflow.drawerIconSource("search")
        icon.name: workflow.isMenu ? "edit-find" : ""
        enabled: workflow.pageDepth === 1
        onTriggered: workflow.searchRequested()
    }

    property var findShortcut: Shortcut {
        sequence: StandardKey.Find
        enabled: workflow.pageDepth === 1
        onActivated: workflow.keyboardSearchRequested()
    }

    signal closeRequested()
    signal searchNavigationRequested(var properties)
    signal historyTrackChosen(int row, string name)

    required property var pageDepth
    required property bool isMenu
    required property var drawerIconSource

    signal searchRequested()
    signal keyboardSearchRequested()

    function commitPlace(location, title, detail, wikipedia, osmPoi, historical,
                         address, favorite, historyPoi, navigationAddress, zoom) {
        closeRequested()
        mapView.placeActionsPanel.selectSearchPlace(location, title, detail, favorite, address, navigationAddress,
                                     wikipedia, osmPoi, historical, zoom)
        if (!historical) {
            if (historyPoi && Object.keys(historyPoi).length)
                history?.recordPoi(title, detail, location, historyPoi)
            else
                history?.record(title, detail, location)
        }
    }

    function openNearbySearch(origin) {
        mapView.search.leaveFavoriteGroup()
        mapView.search.category = ""
        mapView.search.browseAddresses(MapSearch.Everywhere)
        mapView.search.query = ""
        mapView.placeActionsPanel.dismiss()
        searchNavigationRequested({ nearbyOrigin: origin })
    }

    function openParkingSearch() {
        mapView.routePlanner.continueAfterArrival()
        mapView.search.browseAddresses(MapSearch.Everywhere)
        mapView.search.query = ""
        mapView.search.selectCategory("parking")
        searchNavigationRequested({})
    }

    property Component page: Component {
        SearchPage {
            search: workflow.mapView.search
            offlineMapsAction: workflow.offlineMapsAction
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
                workflow.commitPlace(location, title, detail, wikipedia, osmPoi, historical,
                                     address, favorite, historyPoi, navigationAddress, zoom)
        }
    }
}
