pragma ComponentBehavior: Bound

import QtQuick
import Osmlin

QtObject {
    id: workflow

    required property var pageStack
    required property MapView mapView
    required property var routePlaces
    required property bool tracksAvailable
    required property bool simulationAvailable
    required property int speedUnit
    required property bool compactLayout

    readonly property bool blocksMapInput: sheet.blocksMapInput
    signal tracksRequested()
    signal placeChosen(var location, string title, string detail, bool favorite)

    function open() {
        if (compactLayout)
            sheet.open()
        else
            pageStack.push(optionsPage)
    }

    property RouteSettingsSheet sheet: RouteSettingsSheet {
        mapView: workflow.mapView
        routePlacesAvailable: workflow.routePlaces !== null
        tracksAvailable: workflow.tracksAvailable
        simulationAvailable: workflow.simulationAvailable
        onNavigationSettingsRequested: section => {
            close()
            workflow.pageStack.push(optionsPage, { initialSection: section })
        }
        onSimulationSettingsRequested: {
            close()
            workflow.pageStack.push(simulationPage)
        }
        onAvoidedRoadsRequested: {
            close()
            workflow.pageStack.push(avoidedRoadsPage)
        }
        onRoutePlacesRequested: {
            close()
            workflow.pageStack.push(routePlacesPage)
        }
        onTracksRequested: {
            close()
            workflow.tracksRequested()
        }
    }

    property Component routePlacesPage: Component {
        RoutePlacesPage {
            routePlaces: workflow.routePlaces
            onPlaceChosen: (location, title, detail, favorite) =>
                workflow.placeChosen(location, title, detail, favorite)
            onCloseRequested: workflow.pageStack.pop()
        }
    }

    property Component simulationPage: Component {
        SimulationSettingsPage {
            mapView: workflow.mapView
            speedUnit: workflow.speedUnit
            onCloseRequested: workflow.pageStack.pop()
        }
    }

    property Component optionsPage: Component {
        RouteOptionsPage {
            mapView: workflow.mapView
            routePlaces: workflow.routePlaces
            locationAvailable: workflow.simulationAvailable
            compactLayout: workflow.compactLayout
            onCloseRequested: workflow.pageStack.pop()
            onRoutePlacesRequested: workflow.pageStack.push(routePlacesPage)
            onAvoidedRoadsRequested: workflow.pageStack.push(avoidedRoadsPage)
        }
    }

    property Component avoidedRoadsPage: Component {
        AvoidedRoadsPage {
            planner: workflow.mapView.routePlanner
            compactLayout: workflow.compactLayout
            onCloseRequested: workflow.pageStack.pop()
            onShowPlaceRequested: location => {
                workflow.pageStack.clear()
                workflow.mapView.showPlace(location)
            }
        }
    }
}
