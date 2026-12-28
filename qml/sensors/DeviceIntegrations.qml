pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: integrations

    required property var aisReceiver
    property BundledPlugins plugins
    readonly property bool aisActive: aisReceiver !== null
        && (!plugins || plugins.activeIds.includes("osmand.aistracker"))
    required property var obd2Adapter
    readonly property bool vehicleMetricsActive: obd2Adapter !== null
        && (!plugins || plugins.activeIds.includes("osmand.odb"))
    readonly property bool heartRateActive: heartRateSensor !== null
        && (!plugins || plugins.activeIds.includes("osmand.antplus"))
    required property var heartRateSensor
    required property var antHeartRateSensor
    required property var cyclingSensor
    required property var runningSensor
    required property var powerSensor
    required property var temperatureSensor

    required property ApplicationProfiles profiles
    readonly property CyclingSensor motionSensor: {
        const walking = profiles?.routingProfile === "pedestrian"
        const preferred = walking ? runningSensor : cyclingSensor
        const alternate = walking ? cyclingSensor : runningSensor
        return preferred?.state === CyclingSensor.Connected ? preferred
            : alternate?.state === CyclingSensor.Connected ? alternate : null
    }

    readonly property alias aisReceiverAction: aisAction
    readonly property alias obd2AdapterAction: obdAction
    readonly property alias heartRateSensorAction: sensorAction
    signal pageRequested(var page)
    signal closeRequested()

    onAisActiveChanged: {
        if (!aisActive && aisReceiver)
            aisReceiver.enabled = false
    }

    Binding {
        target: integrations.obd2Adapter
        property: "enabled"
        value: integrations.vehicleMetricsActive
        when: integrations.obd2Adapter !== null
        restoreMode: Binding.RestoreNone
    }

    component SensorEnabledBinding: Binding {
        required property bool active
        property: "enabled"
        value: active
        when: target !== null
        restoreMode: Binding.RestoreNone
    }

    SensorEnabledBinding { active: integrations.heartRateActive; target: integrations.heartRateSensor }
    SensorEnabledBinding { active: integrations.heartRateActive; target: integrations.antHeartRateSensor }
    SensorEnabledBinding { active: integrations.heartRateActive; target: integrations.cyclingSensor }
    SensorEnabledBinding { active: integrations.heartRateActive; target: integrations.runningSensor }
    SensorEnabledBinding { active: integrations.heartRateActive; target: integrations.powerSensor }
    SensorEnabledBinding { active: integrations.heartRateActive; target: integrations.temperatureSensor }

    Kirigami.Action {
        id: aisAction
        objectName: "aisReceiverAction"
        text: qsTranslate("Main", "AIS receiver")
        icon.name: "network-connect"
        visible: integrations.aisActive
        onTriggered: integrations.pageRequested(aisPage)
    }
    Component {
        id: aisPage
        AisReceiverPage {
            receiver: integrations.aisReceiver
            receiverAvailable: integrations.aisActive
            onCloseRequested: integrations.closeRequested()
        }
    }

    Kirigami.Action {
        id: obdAction
        objectName: "obd2AdapterAction"
        text: qsTranslate("Main", "Vehicle metrics")
        icon.name: "car"
        visible: integrations.vehicleMetricsActive
        onTriggered: integrations.pageRequested(obdPage)
    }
    Component {
        id: obdPage
        Obd2AdapterPage {
            adapter: integrations.obd2Adapter
            onCloseRequested: integrations.closeRequested()
        }
    }

    Kirigami.Action {
        id: sensorAction
        objectName: "heartRateSensorAction"
        text: qsTranslate("Main", "External sensors")
        icon.name: "preferences-system-bluetooth"
        visible: integrations.heartRateActive
        onTriggered: integrations.pageRequested(sensorPage)
    }
    Component {
        id: sensorPage
        HeartRateSensorPage {
            sensor: integrations.heartRateSensor
            antSensor: integrations.antHeartRateSensor
            cyclingSensor: integrations.cyclingSensor
            runningSensor: integrations.runningSensor
            powerSensor: integrations.powerSensor
            temperatureSensor: integrations.temperatureSensor
            onCloseRequested: integrations.closeRequested()
        }
    }
}
