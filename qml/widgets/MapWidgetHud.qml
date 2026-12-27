pragma ComponentBehavior: Bound
pragma Translator: "Main"

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: hud

    required property var mapView
    required property var profiles
    required property var location
    required property var markers
    required property var battery
    required property var satellites
    required property var averageSpeed
    required property var cyclingSensor
    required property var runningSensor
    required property var recorder
    required property var obd2Adapter
    required property real statusBottom
    required property bool placeVisible
    required property bool measuring
    required property bool compact
    required property bool compassVisible
    required property real compassBottom
    required property bool heartRateActive
    required property bool recordingActive
    required property bool developmentActive
    required property bool vehicleMetricsActive

    signal markerLocationRequested(var location)
    signal markerModeToggleRequested(string widgetId, string currentMode)
    signal recordingRequested()
    signal coordinatesCopied()

    function startCoordinateUpdates() {
        coordinateWidgets.startCoordinateUpdates()
    }

    readonly property bool available: mapView.mapAvailable && mapView.error.length === 0
        && !placeVisible && !measuring
    // Keep map behavior demand independent from the HUD's visual availability.
    // The map's camera/profile changes can occur while overlays are obscured.
    readonly property var orderedWidgets: {
        if (!profiles)
            return []
        const revision = profiles.widgets
        return profiles.widgetsForLayout(width > height ? "landscape" : "portrait")
    }
    readonly property bool relativeBearingEnabled: profiles?.widgets.some(widget =>
        widget.id === "relative_bearing" && widget.enabled) ?? false
    readonly property bool maximumSpeedWidgetEnabled: profiles?.widgets.some(widget =>
        widget.id === "max_speed" && widget.enabled) ?? false
    readonly property bool coordinatesVisible: coordinateWidgets.visible && coordinateWidgets.height > 0
    readonly property real rightStart: coordinatesVisible ? coordinateWidgets.y + coordinateWidgets.height : 0
    readonly property bool measureFrameRate: (rightDevice.visible && rightDevice.showsFrameRate)
        || (leftDevice.visible && leftDevice.showsFrameRate)
        || (topDevice.visible && topDevice.showsFrameRate)
        || (bottomDevice.visible && bottomDevice.showsFrameRate)
    readonly property bool measureCameraDistances: (rightDevice.visible && rightDevice.showsCameraDistances)
        || (leftDevice.visible && leftDevice.showsCameraDistances)
        || (topDevice.visible && topDevice.showsCameraDistances)
        || (bottomDevice.visible && bottomDevice.showsCameraDistances)

    CoordinateWidgetPanel {
        id: coordinateWidgets
        y: hud.statusBottom + Kirigami.Units.largeSpacing
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        visible: hud.available
        profiles: hud.profiles
        mapView: hud.mapView
        location: hud.location
        onCoordinatesCopied: hud.coordinatesCopied()
    }

    RadiusRuler {
        anchors.fill: parent
        buttonTopMargin: hud.compact ? 120 : Kirigami.Units.largeSpacing
        mapView: hud.mapView
        profiles: hud.profiles
        location: hud.location
        visible: hud.available
            && (hud.profiles?.widgets.some(widget => widget.id === "radius_ruler" && widget.enabled) ?? false)
    }

    // Visible zero-height panels still contribute their top margin.
    MarkerWidgetPanel {
        id: markerWidgets
        y: hud.rightStart + anchors.topMargin
        readonly property real stackBottom: visible ? y + height : hud.rightStart
        anchors.right: parent.right
        anchors.margins: Kirigami.Units.largeSpacing
        mapView: hud.mapView
        markers: hud.markers
        profiles: hud.profiles
        location: hud.location
        blocked: hud.placeVisible || hud.measuring
        onLocationRequested: markerLocation => hud.markerLocationRequested(markerLocation)
        onModeToggleRequested: (widgetId, currentMode) => hud.markerModeToggleRequested(widgetId, currentMode)
    }

    SolarWidgetPanel {
        id: solarWidgets
        y: markerWidgets.stackBottom + anchors.topMargin
        readonly property real stackBottom: visible ? y + height : markerWidgets.stackBottom
        anchors.right: parent.right
        anchors.margins: Kirigami.Units.largeSpacing
        profiles: hud.profiles
        mapCenter: hud.mapView.center
        visible: hud.available && widgets.length > 0
    }

    component PlacedDeviceWidgets: DeviceWidgetPanel {
        required property string placement
        battery: hud.battery
        satellites: hud.satellites
        averageSpeed: hud.averageSpeed
        cyclingSensor: hud.cyclingSensor
        runningSensor: hud.runningSensor
        profiles: hud.profiles
        mapView: hud.mapView
        recorder: hud.recorder
        trueBearingText: locationWidgets.visible ? locationWidgets.bearingText() : ""
        magneticBearingText: locationWidgets.visible ? locationWidgets.magneticBearingText() : ""
        relativeBearingText: locationWidgets.visible ? locationWidgets.relativeBearingText() : ""
        onRecordingRequested: hud.recordingRequested()
        visible: hud.available && widgets.length > 0
        widgets: hud.orderedWidgets.filter(widget => widget.enabled
            && ((widget.panel === "sensors" && placement === "right" && hud.heartRateActive)
                || (widget.panel === "recording" && hud.recordingActive && hud.recorder !== null
                    && (widget.placement === undefined ? placement === "right" : widget.placement === placement))
                || (widget.placement === placement
                    && (widget.panel === "device" || widget.id === "trueBearing"
                        || widget.id === "magnetic_bearing" || widget.id === "relative_bearing"
                        || (widget.panel === "development" && hud.developmentActive))))) ?? []
    }

    PlacedDeviceWidgets {
        id: rightDevice
        placement: "right"
        y: solarWidgets.stackBottom + anchors.topMargin
        readonly property real stackBottom: visible ? y + height : solarWidgets.stackBottom
        anchors.right: parent.right
        anchors.margins: Kirigami.Units.largeSpacing
    }
    PlacedDeviceWidgets {
        id: leftDevice
        placement: "left"
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.topMargin: hud.compact && hud.compassVisible
            ? hud.compassBottom + Kirigami.Units.largeSpacing : Kirigami.Units.largeSpacing
        anchors.margins: Kirigami.Units.largeSpacing
    }
    PlacedDeviceWidgets {
        id: topDevice
        placement: "top"
        anchors.horizontalCenter: parent.horizontalCenter
        y: (hud.coordinatesVisible ? coordinateWidgets.y + coordinateWidgets.height : 0)
            + anchors.topMargin
        anchors.margins: Kirigami.Units.largeSpacing
    }
    PlacedDeviceWidgets {
        id: bottomDevice
        placement: "bottom"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.margins: Kirigami.Units.largeSpacing
    }

    ColumnLayout {
        id: vehicleWidgets
        y: rightDevice.stackBottom + anchors.topMargin
        readonly property real stackBottom: visible ? y + height : rightDevice.stackBottom
        anchors.right: parent.right
        anchors.margins: Kirigami.Units.largeSpacing
        visible: hud.vehicleMetricsActive && hud.available && metrics.length > 0
        readonly property var metrics: hud.profiles?.widgets.filter(widget =>
            widget.enabled && widget.panel === "obd") ?? []

        Repeater {
            model: vehicleWidgets.metrics
            delegate: HudValueLabel {
                readonly property bool speedWidget: modelData.id === "obd_speed"
                readonly property int reading: speedWidget
                    ? hud.obd2Adapter?.speedKmh ?? -1 : hud.obd2Adapter?.engineRpm ?? -1
                text: reading < 0 ? "—" : speedWidget
                    ? UnitFormatter.speed(reading / 3.6,
                        hud.profiles?.speedUnit ?? UnitFormatter.KilometersPerHour, true)
                    : qsTranslate("Main", "%1 rpm").arg(reading)
            }
        }
    }

    // Location deliberately does not inherit available: measurement does not hide it.
    LocationWidgetPanel {
        id: locationWidgets
        mapView: hud.mapView
        profiles: hud.profiles
        location: hud.location
        markers: hud.markers
        placePanelVisible: hud.placeVisible
        y: vehicleWidgets.stackBottom + anchors.topMargin
        anchors.right: parent.right
    }
}
