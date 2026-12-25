pragma ComponentBehavior: Bound

import QtQuick
import Osmlin
import org.kde.kirigami as Kirigami

QtObject {
    id: workflow

    required property var mapView
    required property var placePanel
    required property ApplicationProfiles profiles
    required property SearchHistory history
    required property SearchHistory navigationHistory
    required property Tracks tracks
    required property bool compactLayout

    property var action: Kirigami.Action {
        objectName: "searchAction"

        text: qsTranslate("Main", "Search")
        icon.source: workflow.drawerIconSource("search")
        icon.name: workflow.isMenu ? "edit-find" : ""
        shortcut: StandardKey.Find
        enabled: workflow.pageDepth === 1
        onTriggered: workflow.searchRequested()
    }

    signal closeRequested()
    signal searchNavigationRequested(var properties)
    signal historyTrackChosen(int row, string name)
    signal placeChosen(point location, string title, string detail, bool wikipedia, var osmPoi,
                       bool historical, string address, bool favorite, var historyPoi,
                       bool coordinateResult, string navigationAddress, int zoom)

    required property var pageDepth
    required property bool isMenu
    required property var drawerIconSource

    signal searchRequested()

    function commitPlace(location, title, detail, wikipedia, osmPoi, historical,
                         address, favorite, historyPoi, coordinateResult, navigationAddress, zoom) {
        placePanel.selectSearchPlace(location, title, detail, favorite, address, navigationAddress,
                                     wikipedia, osmPoi, historical)
        mapView.showLinkedPlace(location, zoom)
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
        placePanel.dismiss()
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
