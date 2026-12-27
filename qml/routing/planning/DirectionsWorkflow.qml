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
    required property bool drawerIsMenu
    required property url drawerIcon
    readonly property alias action: routeAction

    signal placeChosen(var location, string title, string detail, bool favorite)
    signal notificationRequested(string message)
    signal dismissPlaceRequested()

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
}
