pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC
import Osmlin

ColumnLayout {
    id: panel

    required property MapView mapView
    property ApplicationProfiles profiles
    property MapLocation location

    signal coordinatesCopied()

    readonly property var coordinateWidgets: panel.profiles?.widgets.filter(widget =>
        widget.enabled && widget.panel === "coordinates") ?? []
    readonly property bool currentLocationWidgetEnabled: panel.coordinateWidgets.some(widget =>
        widget.id === "coordinates_current_location")

    function startCoordinateUpdates() {
        if (panel.location && panel.currentLocationWidgetEnabled)
            panel.location.startUpdates()
    }

    Connections {
        target: panel.profiles
        function onWidgetsChanged() { panel.startCoordinateUpdates() }
    }

    Repeater {
        model: panel.coordinateWidgets
        delegate: QQC.Button {
            id: coordinateButton
            required property var modelData
            readonly property bool currentLocation: modelData.id === "coordinates_current_location"
            readonly property var coordinate: panel.location?.coordinate
            readonly property bool hasCoordinates: !currentLocation || !!coordinate?.isValid
            readonly property point location: !currentLocation ? panel.mapView.center : hasCoordinates
                ? Qt.point(coordinate.longitude, coordinate.latitude) : Qt.point(0, 0)
            readonly property string formatId: modelData.format || panel.profiles.coordinateFormatIds[0]
            readonly property string formatted: hasCoordinates
                ? panel.profiles.formatCoordinates(formatId, location) : ""

            objectName: "mapWidget-" + modelData.id
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: panel.width
            visible: !currentLocation || !!panel.location
            enabled: formatted.length > 0
            text: hasCoordinates ? (formatted || "—") : qsTranslate("Main", "Searching for GPS…")
            Accessible.name: qsTranslate("Main", "%1: %2").arg(modelData.label).arg(text)
            onClicked: {
                panel.mapView.copyCoordinates(location, formatted)
                panel.coordinatesCopied()
            }

            contentItem: QQC.Label {
                text: coordinateButton.text
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
            }
        }
    }
}
