pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import QtQuick.Window
import org.kde.kirigami as Kirigami
import Osmlin

ColumnLayout {
    id: panel
    objectName: "deviceWidgetPanel"

    required property DeviceBattery battery
    required property SatelliteStatus satellites
    property AverageSpeed averageSpeed
    property ApplicationProfiles profiles
    property MapView mapView
    property TrackRecorder recorder
    property string trueBearingText: ""
    property string magneticBearingText: ""
    property string relativeBearingText: ""
    signal recordingRequested
    property CyclingSensor cyclingSensor
    property CyclingSensor runningSensor
    readonly property CyclingSensor motionSensor: {
        const walking = profiles?.routingProfile === "pedestrian"
        const preferred = walking ? runningSensor : cyclingSensor
        const alternate = walking ? cyclingSensor : runningSensor
        return preferred?.state === CyclingSensor.Connected ? preferred
            : alternate?.state === CyclingSensor.Connected ? alternate : null
    }
    required property var widgets
    property string clockText: ""
    readonly property bool showsClock: widgets.some(widget => widget.id === "plain_time")
    readonly property bool showsBattery: widgets.some(widget => widget.id === "battery")
    readonly property bool showsSatellites: widgets.some(widget => widget.id === "gps_info")
    readonly property bool showsFrameRate: widgets.some(widget => widget.id === "fps")
    readonly property bool showsMemory: widgets.some(widget => widget.id === "memory")
    readonly property bool showsCameraDistances: widgets.some(widget =>
        widget.id === "dev_camera_distance" || widget.id === "dev_target_distance")
    readonly property var averageWidget: profiles?.widgets.find(widget => widget.id === "average_speed")

    function configureAverage() {
        if (averageSpeed && averageWidget)
            averageSpeed.configure(averageWidget.interval, averageWidget.skipStops, profiles.speedUnit)
    }
    onAverageWidgetChanged: configureAverage()
    Connections {
        target: panel.profiles
        function onUnitsChanged() { panel.configureAverage() }
    }

    Binding {
        target: panel.satellites
        property: "enabled"
        value: panel.visible && panel.showsSatellites
        when: panel.satellites !== null && panel.showsSatellites
    }

    function widgetText(widget) {
        switch (widget.id) {
        case "trueBearing":
            return trueBearingText
        case "magnetic_bearing":
            return magneticBearingText
        case "relative_bearing":
            return relativeBearingText
        case "battery": {
            const percentage = battery?.percentage ?? -1
            return percentage >= 0 ? qsTr("%1%").arg(percentage) : "?"
        }
        case "gps_info": {
            const used = satellites?.used ?? -1
            const inView = satellites?.inView ?? -1
            return qsTr("%1/%2").arg(used >= 0 ? used : "?").arg(inView >= 0 ? inView : "?")
        }
        case "average_speed":
            return averageSpeed && isFinite(averageSpeed.value)
                ? UnitFormatter.speed(averageSpeed.value, profiles.speedUnit, false) : "—"
        case "max_speed":
            return mapView?.maximumSpeedWidget || "—"
        case "sensor_speed":
            return motionSensor && motionSensor.speed >= 0
                ? UnitFormatter.speed(motionSensor.speed, profiles.speedUnit, false) : "—"
        case "sensor_cadence":
            return motionSensor && motionSensor.cadence >= 0
                ? qsTr("%1 %2").arg(motionSensor.cadence.toFixed(0))
                    .arg(motionSensor.runningService ? qsTr("steps/min") : qsTr("rpm")) : "—"
        case "sensor_distance":
            return motionSensor && motionSensor.hasDistance
                ? UnitFormatter.distance(motionSensor.distance, profiles.distanceUnit) : "—"
        case "monitoring":
            return recorder ? UnitFormatter.distance(recorder.distance, profiles.distanceUnit) : "—"
        case "trip_recording_time":
            return recorder ? recordingDuration(recorder.duration) : "—"
        case "trip_recording_max_speed":
            return recorder ? UnitFormatter.speed(widget.speedMode === 1 ? recorder.lastDownhillMaximumSpeed : widget.speedMode === 2 ? recorder.lastUphillMaximumSpeed : recorder.maximumSpeed, profiles.speedUnit, false) : "—"
        case "trip_recording_avg_speed":
            return recorder ? UnitFormatter.speed(widget.speedMode === 1 ? recorder.lastDownhillAverageSpeed : widget.speedMode === 2 ? recorder.lastUphillAverageSpeed : recorder.tripAverageSpeed, profiles.speedUnit, false) : "—"
        case "trip_recording_moving_time":
            return recorder ? movingTimeDuration(widget.movingTimeMode === 1 ? recorder.lastDownhillMovingTime
                : widget.movingTimeMode === 2 ? recorder.lastUphillMovingTime : recorder.movingTime) : "—"
        case "trip_recording_uphill":
            return recorder ? UnitFormatter.altitude(recorder.ascent, profiles.altitudeUnit) : "—"
        case "trip_recording_downhill":
            return recorder ? UnitFormatter.altitude(recorder.descent, profiles.altitudeUnit) : "—"
        case "trip_recording_slope":
            return recorder ? qsTr("%1 %").arg(widget.downhill ? recorder.lastDownhillSlope : recorder.lastUphillSlope) : "—"
        case "fps":
            return Number(mapView.framesPerSecond).toLocaleString(Qt.locale(), "f", 1)
        case "memory": {
            const key = ["VmRSS", "VmSize", "VmHWM"][widget.memoryMode]
            const label = [qsTr("Resident"), qsTr("Virtual"), qsTr("Peak resident")][widget.memoryMode]
            const value = processMemory.reading[key]
            return value === undefined ? qsTr("%1: —").arg(label)
                : qsTr("%1: %2 MiB").arg(label).arg(Number(value).toLocaleString(Qt.locale(), "f", 1))
        }
        case "dev_zoom_level":
            if (widget.mapScale) {
                const ratio = mapView.metersPerPixel * panel.Screen.pixelDensity * 1000
                if (!isFinite(ratio) || ratio < 1)
                    return "—"
                const integer = Math.floor(ratio)
                const digits = Math.floor(Math.log10(integer)) + 1
                const power = digits >= 7 ? 6 : digits >= 4 ? 3 : 0
                const fractional = power ? Math.max(0, 3 - (digits - power)) : 0
                const value = power ? Math.floor(integer / Math.pow(10, power - fractional)) / Math.pow(10, fractional) : integer
                return qsTr("1 : %1%2").arg(Number(value).toLocaleString(Qt.locale(), "f", fractional))
                    .arg(power === 6 ? "M" : power === 3 ? "K" : "")
            }
            return Number(mapView.zoom).toLocaleString(Qt.locale(), "f", 2)
        case "dev_camera_tilt":
            return qsTr("%1 °").arg(Number(mapView.elevation).toLocaleString(Qt.locale(), "f", 1))
        case "dev_camera_distance":
            return formatDistance(mapView.cameraDistance)
        case "dev_target_distance":
            return formatDistance(mapView.targetDistance)
        default:
            return clockText
        }
    }

    function formatDistance(meters) {
        return meters > 0 ? UnitFormatter.distance(meters, profiles.distanceUnit) : "—"
    }

    function recordingDuration(seconds) {
        const total = Math.round(seconds)
        const hours = Math.floor(total / 3600)
        const minutes = Math.floor(total % 3600 / 60)
        return hours > 0 ? qsTr("%1 h %2 min").arg(hours).arg(minutes)
            : minutes > 0 ? qsTr("%1 min %2 s").arg(minutes).arg(total % 60)
            : qsTr("%1 s").arg(total)
    }

    function movingTimeDuration(seconds) {
        const total = Math.floor(seconds)
        const minutes = Math.floor(total / 60)
        const sec = String(total % 60).padStart(2, "0")
        return (minutes < 60 ? minutes + ":" + sec
            : Math.floor(minutes / 60) + ":" + String(minutes % 60).padStart(2, "0") + ":" + sec)
            + " " + qsTr("min")
    }

    function updateClock() {
        clockText = new Date().toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
    }

    Timer {
        interval: 1000
        repeat: true
        running: panel.visible && panel.widgets.some(widget => widget.id === "average_speed")
        onTriggered: panel.averageSpeed?.refresh()
    }

    Timer {
        interval: 5000
        repeat: true
        triggeredOnStart: true
        running: panel.visible && panel.showsClock
        onTriggered: panel.updateClock()
    }

    Timer {
        interval: 30000
        repeat: true
        triggeredOnStart: true
        running: panel.visible && panel.showsBattery && panel.battery !== null
        onTriggered: panel.battery?.refresh()
    }

    ProcessMemory { id: processMemory }

    Timer {
        interval: 1000
        repeat: true
        triggeredOnStart: true
        running: panel.visible && panel.showsMemory
        onTriggered: processMemory.refresh()
    }

    Repeater {
        model: panel.widgets
        delegate: QQC.Label {
            id: widgetLabel
            required property var modelData
            readonly property bool isBattery: modelData.id === "battery"
            readonly property bool isMemory: modelData.id === "memory"
            readonly property bool isZoom: modelData.id === "dev_zoom_level"
            readonly property bool isRecording: modelData.id === "monitoring" || modelData.id === "trip_recording_time"
            readonly property bool isMovingTime: modelData.id === "trip_recording_moving_time"
            readonly property bool isSpeed: modelData.id === "trip_recording_max_speed" || modelData.id === "trip_recording_avg_speed"
            readonly property bool isSlope: modelData.id === "trip_recording_slope"
            objectName: "mapWidget-" + modelData.id
            Layout.alignment: Qt.AlignRight
            visible: (modelData.id !== "trueBearing" && modelData.id !== "magnetic_bearing" && modelData.id !== "relative_bearing") || panel.widgetText(modelData).length > 0
            text: (modelData.id === "trueBearing" || modelData.id === "magnetic_bearing" || modelData.id === "relative_bearing") ? panel.widgetText(modelData) : qsTr("%1 · %2").arg(isSpeed && modelData.speedMode === 1 ? qsTr("%1 (last downhill)").arg(modelData.label) : isSpeed && modelData.speedMode === 2 ? qsTr("%1 (last uphill)").arg(modelData.label) : isMovingTime && modelData.movingTimeMode === 1 ? qsTr("Last downhill moving time") : isMovingTime && modelData.movingTimeMode === 2 ? qsTr("Last uphill moving time") : isSlope ? (modelData.downhill ? qsTr("Last downhill slope") : qsTr("Last uphill slope")) : isZoom && modelData.mapScale ? qsTr("Map scale") : modelData.label).arg(panel.widgetText(modelData))
            Accessible.name: (modelData.id === "trueBearing" || modelData.id === "magnetic_bearing" || modelData.id === "relative_bearing") ? qsTr("%1: %2").arg(modelData.label).arg(text)
                : isBattery && panel.battery?.charging ? qsTr("%1, charging").arg(text) : text
            Accessible.role: isMemory || isZoom || isRecording || isSlope || isMovingTime || isSpeed ? Accessible.Button : Accessible.StaticText
            Accessible.onPressAction: {
                if (isMemory)
                    panel.profiles.cycleMemoryWidgetMode()
                else if (isZoom)
                    panel.profiles.cycleZoomWidgetMode()
                else if (isRecording)
                    panel.recordingRequested()
                else if (isSlope)
                    panel.profiles.cycleRecordingSlopeMode()
                else if (isMovingTime)
                    panel.profiles.cycleRecordingMovingTimeMode()
                else if (isSpeed)
                    panel.profiles.cycleRecordingSpeedMode(modelData.id)
            }
            TapHandler {
                enabled: widgetLabel.isMemory || widgetLabel.isZoom || widgetLabel.isRecording || widgetLabel.isSlope || widgetLabel.isMovingTime || widgetLabel.isSpeed
                gesturePolicy: TapHandler.ReleaseWithinBounds
                onTapped: {
                    if (widgetLabel.isMemory)
                        panel.profiles.cycleMemoryWidgetMode()
                    else if (widgetLabel.isZoom)
                        panel.profiles.cycleZoomWidgetMode()
                    else if (widgetLabel.isSlope)
                        panel.profiles.cycleRecordingSlopeMode()
                    else if (widgetLabel.isMovingTime)
                        panel.profiles.cycleRecordingMovingTimeMode()
                    else if (widgetLabel.isSpeed)
                        panel.profiles.cycleRecordingSpeedMode(widgetLabel.modelData.id)
                    else
                        panel.recordingRequested()
                }
            }
            padding: Kirigami.Units.smallSpacing
            background: Rectangle {
                color: Kirigami.Theme.backgroundColor
                radius: Kirigami.Units.cornerRadius
            }
        }
    }
}
