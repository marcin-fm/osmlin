pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Rectangle {
    id: panel
    objectName: "mapZoomPanel"

    required property MapView mapView
    required property ApplicationProfiles profiles
    required property MapLocation location
    required property bool compact
    required property Item compassParent
    required property bool compassAvailable
    property bool compassOnRight: false
    required property bool placeVisible
    required property bool navigationInfoEnabled
    required property var orientationModes
    required property MapQuickActionsOverlay quickActions
    readonly property alias quickActionsSlot: quickActionsSlot
    readonly property bool compassVisible: compass.visible
    readonly property real compassBottom: compass.y + compass.height
    signal orientationHintRequested()
    signal accessibleLocationRequested()

    function containsMapControl(point: point): bool {
        if (tiltButton.visible && tiltButton.contains(tiltButton.mapFromItem(panel, point)))
            return true
        for (let index = 0; index < zoomButtons.count; ++index) {
            const button = zoomButtons.itemAt(index)
            if (button && button.visible && button.contains(button.mapFromItem(panel, point)))
                return true
        }
        return false
    }

    width: zoomControls.implicitWidth
    height: zoomControls.implicitHeight
    color: "transparent"
    radius: Kirigami.Units.cornerRadius

    ColumnLayout {
        id: zoomControls
        spacing: 0

        QQC.Label {
            objectName: "linkedSpeedLimit"
            visible: text.length > 0 && !panel.placeVisible
                && (!panel.profiles || panel.profiles.widgets.some(widget =>
                        widget.id === "speedLimit" && widget.enabled))
            Layout.alignment: Qt.AlignHCenter
            padding: Kirigami.Units.smallSpacing
            text: panel.mapView.linkedSpeedLimit
            Accessible.name: qsTranslate("Main", "Speed limit: %1").arg(text)
        }
        Item {
            id: quickActionsSlot
            Layout.fillWidth: true
            // Measure the slot even when the panel is hidden for lack of space.
            Layout.preferredHeight: panel.quickActions.available ? Kirigami.Units.gridUnit * 2.5 : 0
            implicitWidth: panel.quickActions.available ? panel.quickActions.implicitWidth : 0
        }
        QQC.ToolButton {
            objectName: "clearTransitLine"
            visible: panel.mapView.transitLineVisible
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 2.5
            text: "×"
            Accessible.name: qsTranslate("Main", "Dismiss transport line")
            onClicked: panel.mapView.clearTransitLine()
        }
        MapCompass {
            id: compass
            parent: panel.compact ? panel.compassParent : zoomControls
            x: panel.compact
                ? (panel.compassOnRight || Qt.application.layoutDirection === Qt.RightToLeft
                    ? panel.compassParent.width - width - Kirigami.Units.largeSpacing : Kirigami.Units.largeSpacing)
                : 0
            y: panel.compact ? Kirigami.Units.largeSpacing + 56 : 0
            z: panel.compact ? 40 : 0
            width: panel.compact ? 48 : implicitWidth
            height: panel.compact ? 48 : implicitHeight
            visible: !panel.compact || panel.compassAvailable
            compact: panel.compact
            nightColors: panel.mapView.nightColors
            azimuth: panel.mapView.azimuth
            orientation: panel.mapView.orientation
            orientationModes: panel.orientationModes
            iconSource: Qt.resolvedUrl("compass-"
                + (panel.orientationModes.find(option => option.mode === panel.mapView.orientation)?.icon ?? "manual")
                + (panel.mapView.nightColors ? "-night.svg" : "-day.svg"))
            onSingleTapped: {
                if (panel.mapView.orientation === MapView.NorthUp)
                    panel.orientationHintRequested()
                else
                    panel.mapView.resetRotation()
            }
            onDoubleTapped: panel.mapView.cycleOrientation()
            onOrientationSelected: mode => panel.mapView.orientation = mode
        }
        RowLayout {
            spacing: 16
            ColumnLayout {
                visible: !panel.placeVisible || panel.navigationInfoEnabled
                spacing: 16
                MapHudButton {
                    id: tiltButton
                    nightColors: panel.mapView.nightColors
                    objectName: "mapTilt"
                    visible: !panel.placeVisible
                    text: panel.mapView.elevation === 90 ? "3D" : "2D"
                    Accessible.name: panel.mapView.elevation === 90
                        ? qsTranslate("Main", "Switch to 3D map") : qsTranslate("Main", "Switch to 2D map")
                    onClicked: panel.mapView.toggleTilt()
                }
                MapHudButton {
                    nightColors: panel.mapView.nightColors
                    objectName: "myLocation"
                    visible: panel.location !== null
                    opaqueSurface: true
                    locationGlyph: true
                    text: "⊙"
                    Accessible.name: qsTranslate("Main", "My location")
                    checked: panel.location !== null && panel.location.following
                    onClicked: {
                        if (panel.navigationInfoEnabled)
                            panel.accessibleLocationRequested()
                        else
                            panel.location.recenter()
                    }
                }
            }
            ColumnLayout {
                spacing: 16
                Repeater {
                    id: zoomButtons
                    model: [1, -1]
                    delegate: MapHudButton {
                        required property int modelData
                        nightColors: panel.mapView.nightColors
                        objectName: modelData > 0 ? "mapZoomIn" : "mapZoomOut"
                        zoomStep: modelData
                        Accessible.name: modelData > 0 ? qsTranslate("Main", "Zoom in") : qsTranslate("Main", "Zoom out")
                        onClicked: panel.mapView.zoomAt(Qt.point(panel.mapView.width / 2, panel.mapView.height / 2), modelData)
                    }
                }
            }
        }
    }
}
