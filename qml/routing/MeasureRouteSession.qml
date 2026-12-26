pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

MeasureRoutePanel {
    id: session

    required property MapView mapView
    required property bool drawerIsMenu
    required property var drawerIconSource
    property PluginPackages pluginPackages
    property Tracks tracks
    property bool active: false
    readonly property alias action: measureRouteAction

    signal dismissPlaceRequested

    editor: measurement
    canSave: tracks !== null
    canNavigate: mapView.mapName.length > 0 && measurement.paths.length === 1
    suggestedName: () => measurement.sourceName || (tracks ? tracks.suggestedRouteName() : "")

    MeasureRoute {
        id: measurement
        objectName: "measurement"
        mapView: session.mapView
        applicationProfiles: session.profiles
        pluginPackages: session.pluginPackages
        onChanged: session.mapView.setMeasurementOverlay(paths, points, selectedIndex)
    }

    function start(location) {
        dismissPlaceRequested()
        measurement.reset()
        inputMode = "append"
        active = true
        if (location !== undefined)
            measurement.append(location)
    }

    function loadTrack(trackRow, segment, route) {
        if (!mapView.loadMeasurement(trackRow, segment, route, measurement))
            return false
        dismissPlaceRequested()
        inputMode = "append"
        active = true
        return true
    }

    function stop() {
        active = false
        measurement.reset()
    }

    Kirigami.Action {
        id: measureRouteAction
        objectName: "measureRouteAction"
        text: qsTr("Plan a route")
        icon.name: session.drawerIsMenu ? "draw-polyline" : ""
        icon.source: session.drawerIconSource("plan")
        enabled: session.mapView.mapAvailable && !session.active && !session.mapView.routePlanner.guiding
        onTriggered: session.start()
    }

    function pickPoint(coordinates) {
        if (!active)
            return
        const index = measurement.selectedIndex
        switch (inputMode) {
        case "move":
            measurement.movePoint(index, coordinates)
            inputMode = "append"
            break
        case "before":
        case "after":
            if (measurement.addMapPoint(coordinates, index, insertedInMode ? "after" : inputMode))
                insertedInMode = true
            break
        default:
            measurement.addMapPoint(coordinates, index, "append")
        }
    }

    onCloseRequested: stop()
    onNavigateRequested: {
        if (mapView.navigateMeasurement(measurement))
            stop()
    }
    onSaveRequested: name => {
        const error = mapView.saveMeasurement(measurement, name)
        if (error.length)
            showSaveError(error)
        else
            finishSaving()
    }
}
