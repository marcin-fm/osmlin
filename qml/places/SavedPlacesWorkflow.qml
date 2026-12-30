import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

QtObject {
    id: workflow
    required property var layers
    required property var favorites
    required property var tracks
    required property var profiles
    required property var placeBackup
    required property var osmGpxUpload
    required property var mapLocation
    required property var mapView
    required property var markers
    required property var measurementPanel
    required property bool compactLayout
    required property bool menuLayout
    required property var drawerIconSource
    property int myPlacesTab: profiles?.myPlacesTab ?? 0
    property var myPlacesAction: Kirigami.Action {
        id: myPlacesActionObject
        objectName: "myPlacesAction"
        text: qsTranslate("Main", "My Places")
        icon.name: workflow.menuLayout ? "bookmarks" : ""
        icon.source: workflow.drawerIconSource("places")
        visible: workflow.favorites !== null || workflow.tracks !== null
        onTriggered: workflow.openMyPlaces(workflow.myPlacesTab)
    }
    property var markersAction: Kirigami.Action {
        objectName: "markersAction"
        text: qsTranslate("Main", "Map markers")
        icon.name: workflow.menuLayout ? "flag" : ""
        icon.source: workflow.drawerIconSource("marker")
        visible: workflow.markers !== null
        onTriggered: workflow.openMarkers()
    }
    property var parkingAction: Kirigami.Action {
        objectName: "parkingAction"
        text: qsTranslate("Main", "Parking position")
        icon.name: "car"
        visible: workflow.parkingActive && workflow.favorites?.parking.location !== undefined
        onTriggered: workflow.openParking(text)
    }
    required property bool parkingActive
    property var favoritesAction: Kirigami.Action {
        objectName: "favoritesAction"
        text: qsTranslate("Main", "Favorites")
        icon.name: "bookmarks"
        visible: workflow.favorites !== null
        onTriggered: workflow.openFavorites()
    }
    property var tracksAction: Kirigami.Action {
        objectName: "tracksAction"
        text: qsTranslate("Main", "Tracks")
        icon.name: "document-multiple"
        visible: workflow.tracks !== null
        onTriggered: workflow.openTracks()
    }
    signal travelContextSelected(var context)
    signal notificationRequested(string message)

    function openFavorites() { layers.push(favoritesPage) }
    function openMarkers() { layers.push(markersPage) }
    function openParking(title) {
        workflow.layers.clear()
        workflow.mapView.placeActionsPanel.selectSavedPlace(workflow.favorites.parking.location, title, "", true)
    }
    function openTracks() { layers.push(tracksPage) }
    function openTrackOverview(row, title, travelContext = null) {
        layers.push(trackOverviewPage, {trackRow: row, entryIdentity: tracks.entryIdentity(row),
                                      title: title, travelContext: travelContext})
    }

    function openMyPlaces(tab) {
        if (workflow.favorites && workflow.tracks) {
            if (workflow.profiles)
                workflow.profiles.myPlacesTab = tab
            else
                workflow.myPlacesTab = tab
            workflow.layers.push(myPlacesPage)
        } else if (workflow.favorites) {
            workflow.layers.push(favoritesPage)
        } else if (workflow.tracks) {
            workflow.layers.push(tracksPage)
        }
    }

    function showSavedPlace(location, title, detail, favorite, address = undefined) {
        workflow.layers.clear()
        workflow.mapView.placeActionsPanel.selectSavedPlace(location, title, detail, favorite, address)
    }

    function showMarker(location, title, markerId) {
        // Popping can destroy the page, so keep its window-owned dependencies live.
        const pageLayers = workflow.layers
        const panel = workflow.mapView.placeActionsPanel
        pageLayers.pop()
        panel.selectMarker(location, title, markerId)
    }

    function planMarkerRoute(rows, fromLocation, roundTrip) {
        const result = workflow.mapView.routeThroughMarkersResult(rows, fromLocation, roundTrip)
        if (!result.error)
            workflow.mapView.placeActionsPanel.dismiss()
        return result
    }

    function sortMarkers(order) {
        workflow.markers.sortActive(order, workflow.mapView.markerSortReference())
    }

    function chooseFavoriteRouteTarget(location, target) {
        workflow.layers.pop()
        switch (target) {
        case "start":
            if (!workflow.mapView.routePlanner.quickActionPoint(location, 0))
                workflow.mapView.routePlanner.beginFrom(location)
            break
        case "destination":
            if (!workflow.mapView.routePlanner.quickActionPoint(location, 1)
                    && !workflow.mapView.routePlanner.hasDestination)
                workflow.mapView.routeToPlace(location)
            break
        case "intermediate":
            workflow.mapView.routePlanner.addStop(location)
            break
        }
    }

    readonly property Component myPlacesPage: Component {

        MyPlacesPage {
            favorites: workflow.favorites
            tracks: workflow.tracks
            compactLayout: workflow.compactLayout
            placeBackup: workflow.placeBackup
            osmGpxUpload: workflow.osmGpxUpload
            profiles: workflow.profiles
            mapLocation: workflow.mapLocation
            mapCenter: workflow.mapView.center
            routeStopsAvailable: !workflow.mapView.routePlanner.guiding && !workflow.mapView.routePlanner.followingTrack && !workflow.mapView.routePlanner.publicTransport
                && (workflow.mapView.routePlanner.state === RoutePlanner.Ready || workflow.mapView.routePlanner.state === RoutePlanner.Failed)
            selectedTab: workflow.myPlacesTab
            onTabChosen: tab => {
                if (workflow.profiles)
                    workflow.profiles.myPlacesTab = tab
                else
                    workflow.myPlacesTab = tab
            }
            onCloseRequested: workflow.layers.pop()
            onRouteTargetRequested: (location, target) => workflow.chooseFavoriteRouteTarget(location, target)
            onPlaceChosen: (location, title, detail, address) =>
                workflow.showSavedPlace(location, title, detail, true, address)
            onTrackChosen: (row, title) => workflow.openTrackOverview(row, title)
        }
    }

    readonly property Component markersPage: Component {
        MapMarkersPage {
            markers: workflow.markers
            favorites: workflow.favorites
            tracks: workflow.tracks
            canStartFromLocation: workflow.mapLocation !== null
            mapLocation: workflow.mapLocation
            mapView: workflow.mapView
            layers: workflow.layers
            savedPlaces: workflow
        }
    }

    readonly property Component favoritesPage: Component {

        FavoritesPage {
            favorites: workflow.favorites
            routeStopsAvailable: !workflow.mapView.routePlanner.guiding && !workflow.mapView.routePlanner.followingTrack && !workflow.mapView.routePlanner.publicTransport
                && (workflow.mapView.routePlanner.state === RoutePlanner.Ready || workflow.mapView.routePlanner.state === RoutePlanner.Failed)
            onCloseRequested: workflow.layers.pop()
            onRouteTargetRequested: (location, target) => workflow.chooseFavoriteRouteTarget(location, target)
            onPlaceChosen: (location, title, detail, address) => {
                workflow.layers.pop()
                workflow.mapView.placeActionsPanel.selectFavorite(location, title, detail, address)
            }
        }
    }

    readonly property Component tracksPage: Component {

        TracksPage {
            tracks: workflow.tracks
            placeBackup: workflow.placeBackup
            osmGpxUpload: workflow.osmGpxUpload
            profiles: workflow.profiles
            mapLocation: workflow.mapLocation
            mapCenter: workflow.mapView.center
            onCloseRequested: workflow.layers.pop()
            onTrackChosen: (row, name) => workflow.openTrackOverview(row, name)
        }
    }

    readonly property Component trackOverviewPage: Component {

        SavedTrackOverview {
            tracks: workflow.tracks
            osmGpxUpload: workflow.osmGpxUpload
            profiles: workflow.profiles
            mapAvailable: workflow.mapView.mapName.length > 0
            navigationActive: workflow.mapView.routePlanner.guiding
            layers: workflow.layers
            mapView: workflow.mapView
            measurementPanel: workflow.measurementPanel
            onTravelContextSelected: context => workflow.travelContextSelected(context)
            onNotificationRequested: message => workflow.notificationRequested(message)
            onSavedPlaceRequested: (location, title, detail) =>
                workflow.showSavedPlace(location, title, detail, false)
        }
    }

}
