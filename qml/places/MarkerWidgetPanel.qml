pragma Translator: "Main"

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC

ColumnLayout {
    id: panel

    required property var mapView
    required property var markers
    required property var profiles
    required property var location
    property bool blocked: false
    property double now: Date.now()
    readonly property var entries: markers?.sideMarkers ?? []
    readonly property var widgets: profiles?.widgets.filter(widget =>
        widget.enabled && widget.panel === "markers") ?? []

    signal locationRequested(var location)

    Timer {
        interval: 1000
        running: panel.visible
        repeat: true
        onTriggered: panel.now = Date.now()
    }

    visible: mapView.mapAvailable && mapView.error.length === 0 && !blocked
        && entries.length > 0 && widgets.length > 0

    Repeater {
        model: panel.widgets

        delegate: QQC.Button {
            required property var modelData
            readonly property int markerIndex: modelData.id === "side_marker_1" ? 0 : 1
            readonly property var marker: panel.entries[markerIndex]
            readonly property var coordinate: panel.location?.coordinate
            readonly property point origin: coordinate?.isValid
                ? Qt.point(coordinate.longitude, coordinate.latitude) : panel.mapView.center
            readonly property real averageSpeed: {
                const fix = panel.location?.coordinate
                return panel.location?.averageSpeed(panel.now) ?? NaN
            }

            objectName: "mapWidget-" + modelData.id
            Layout.alignment: Qt.AlignRight
            visible: !!marker
            text: !marker ? "" : modelData.markerMode === "eta"
                ? qsTr("ETA · %1").arg((coordinate?.isValid
                    ? panel.markers.sideMarkerEta(markerIndex, origin, averageSpeed, panel.now) : "") || "—")
                : qsTr("%1 · %2").arg(marker.name).arg(
                    panel.markers.sideMarkerDistance(markerIndex, origin, panel.profiles.distanceUnit))

            onClicked: {
                if (modelData.markerClick === "location")
                    panel.locationRequested(marker.location)
                else
                    panel.profiles.setMarkerWidgetOption(modelData.id, "mode",
                        modelData.markerMode === "distance" ? "eta" : "distance")
            }
        }
    }
}
