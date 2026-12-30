pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import QtQuick.Dialogs
import org.kde.kirigami as Kirigami
import Osmlin

QtObject {
    id: workflow

    required property var pageStack
    required property MapView mapView
    required property var dialogParent
    required property var tracks
    required property var profiles
    required property var routePlaces
    required property var history
    required property var navigationHistory
    required property var location
    required property var favorites
    property var offlineMapsAction: null
    required property bool simulationAvailable
    required property bool drawerIsMenu
    required property url drawerIcon
    readonly property alias action: routeAction
    readonly property alias optionsPage: settingsWorkflow.optionsPage
    readonly property alias stopsPage: pointWorkflow.stopsPage
    readonly property bool blocksMapInput: settingsWorkflow.blocksMapInput

    signal placeChosen(var location, string title, string detail, bool favorite)
    signal notificationRequested(string message)
    signal dismissPlaceRequested()
    signal tracksRequested()

    function routeToDestination(target) {
        location?.startUpdates()
        mapView.routeToPlace(target)
    }

    function routeToSpecialDestination(home: bool) {
        const target = favorites?.specialLocation(home ? "home" : "work")
        if (target === undefined || target === null) {
            notificationRequested(home ? qsTranslate("Main", "No home location is saved.")
                                       : qsTranslate("Main", "No work location is saved."))
            return
        }
        routeToDestination(target)
    }

    property Kirigami.Action routeAction: Kirigami.Action {
        id: routeAction
        objectName: "routeAction"
        text: qsTr("Directions")
        icon.name: workflow.drawerIsMenu ? "map-globe" : ""
        icon.source: workflow.drawerIcon
        enabled: workflow.mapView.mapAvailable && workflow.pageStack.depth === 1
        onTriggered: {
            workflow.dismissPlaceRequested()
            workflow.mapView.routePlanner.begin()
        }
    }

    function open() {
        if (mapView.routePlanner.publicTransport && mapView.transitLineVisible)
            mapView.showTransitRoute()
        pageStack.push(page)
    }

    property Component page: Component {
        RouteDirectionsPage {
            planner: workflow.mapView.routePlanner
            tracksAvailable: workflow.tracks !== null
            onElevationRequested: workflow.pageStack.push(elevationPage)
            onMapRequested: {
                if (workflow.mapView.routePlanner.publicTransport)
                    workflow.mapView.showTransitRoute()
                workflow.pageStack.pop()
            }
            onExportRequested: directionsExport.open()
            onSaveRequested: saveRouteDialog.openForName(workflow.tracks.suggestedRouteName())
            onPlaceRequested: location => {
                workflow.mapView.showPlace(location)
                workflow.pageStack.pop()
            }
            onLegRequested: index => {
                workflow.mapView.showTransitLeg(index)
                workflow.pageStack.pop()
            }
            onManeuverRequested: (location, caption) => {
                workflow.mapView.showRouteManeuver(location, caption)
                workflow.pageStack.pop()
            }
        }
    }

    property Component elevationPage: Component {
        TrackAnalysisPage {
            objectName: "routeElevationPage"
            routeMode: true
            analysis: workflow.mapView.routePlanner.elevationChart
            profiles: workflow.profiles
            mapAvailable: workflow.mapView.mapAvailable
            onCloseRequested: workflow.pageStack.pop()
            onShowPointOnMap: (location, detail) =>
                workflow.placeChosen(location, qsTr("Route point"), detail, false)
        }
    }

    property FileDialog directionsExport: FileDialog {
        objectName: "directionsExport"
        title: qsTr("Save directions as PDF")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("PDF files (*.pdf)")]
        defaultSuffix: "pdf"
        onAccepted: {
            if (!workflow.mapView.routePlanner.exportDirections(selectedFile))
                workflow.notificationRequested(qsTr("Could not save route directions."))
        }
    }

    property SaveRouteDialog saveRouteDialog: SaveRouteDialog {
        parent: workflow.dialogParent
        planner: workflow.mapView.routePlanner
        tracks: workflow.tracks
        onRouteSaved: name => workflow.notificationRequested(qsTr("Route saved as %1").arg(name))
    }

    property RouteSettingsWorkflow settingsWorkflow: RouteSettingsWorkflow {
        id: settingsWorkflow
        pageStack: workflow.pageStack
        mapView: workflow.mapView
        routePlaces: workflow.routePlaces
        tracksAvailable: workflow.tracks !== null
        simulationAvailable: workflow.simulationAvailable
        speedUnit: workflow.profiles?.speedUnit ?? UnitFormatter.KilometersPerHour
        compactLayout: !workflow.drawerIsMenu
        onTracksRequested: workflow.tracksRequested()
        onPlaceChosen: (location, title, detail, favorite) =>
            workflow.placeChosen(location, title, detail, favorite)
    }

    property RoutePointWorkflow pointWorkflow: RoutePointWorkflow {
        id: pointWorkflow
        offlineMapsAction: workflow.offlineMapsAction
        pageStack: workflow.pageStack
        planner: workflow.mapView.routePlanner
        search: workflow.mapView.search
        profiles: workflow.profiles
        history: workflow.history
        navigationHistory: workflow.navigationHistory
        historyMapCenter: workflow.mapView.center
        historyLocation: workflow.mapView.location
        compactLayout: !workflow.drawerIsMenu
        onSortRequested: workflow.mapView.sortRouteStopsByDistance()
    }

    function openOptions() {
        settingsWorkflow.open()
    }

    function choosePlannerPoint(point: string) {
        pointWorkflow.openChooser(point, true)
    }
}
