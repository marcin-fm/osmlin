pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "obd2AdapterPage"

    required property Obd2Adapter adapter
    signal closeRequested

    title: qsTr("Vehicle metrics")
    actions: [
        Kirigami.Action {
            text: qsTr("Back to map")
            icon.name: "go-previous"
            onTriggered: page.closeRequested()
        }
    ]

    onVisibleChanged: {
        if (!visible && adapter)
            adapter.stopScan()
    }

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        QQC.Label {
            Layout.fillWidth: true
            text: {
                if (page.adapter.state === Obd2Adapter.Connecting)
                    return qsTr("Connecting…")
                if (page.adapter.state === Obd2Adapter.Connected)
                    return qsTr("OBD adapter connected")
                return qsTr("Connect a Bluetooth OBD-II adapter to see your vehicle’s speed and engine speed.")
            }
            wrapMode: Text.Wrap
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: page.adapter.savedAddress.length > 0
            text: page.adapter.savedTransport === Obd2Adapter.BluetoothLe
                ? qsTr("%1 (Bluetooth LE)").arg(page.adapter.savedName || page.adapter.savedAddress)
                : page.adapter.savedName || page.adapter.savedAddress
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        QQC.SwitchDelegate {
            objectName: "autoReconnectObd2"
            Layout.fillWidth: true
            text: qsTr("Reconnect automatically after a connection failure")
            checked: page.adapter.autoReconnect
            onToggled: page.adapter.autoReconnect = checked
        }
        Kirigami.Separator {
            Layout.fillWidth: true
            visible: page.adapter.state === Obd2Adapter.Connected
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: page.adapter.state === Obd2Adapter.Connected
            text: page.adapter.speedKmh >= 0
                ? qsTr("Vehicle speed: %1 km/h").arg(page.adapter.speedKmh)
                : qsTr("Vehicle speed: —")
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: page.adapter.state === Obd2Adapter.Connected
            text: page.adapter.engineRpm >= 0
                ? qsTr("Engine speed: %1 rpm").arg(page.adapter.engineRpm)
                : qsTr("Engine speed: —")
        }
        Repeater {
            model: [
                { key: "coolant", label: qsTr("Coolant temperature"), unit: "°C" },
                { key: "intake", label: qsTr("Intake temperature"), unit: "°C" },
                { key: "ambient", label: qsTr("Ambient temperature"), unit: "°C" },
                { key: "oil", label: qsTr("Engine oil temperature"), unit: "°C" },
                { key: "fuelPressure", label: qsTr("Fuel pressure"), unit: "kPa" },
                { key: "fuelLevel", label: qsTr("Fuel level"), unit: "%" },
                { key: "engineLoad", label: qsTr("Engine load"), unit: "%" },
                { key: "throttle", label: qsTr("Throttle position"), unit: "%" },
                { key: "batteryVoltage", label: qsTr("Battery voltage"), unit: "V" },
                { key: "adapterBatteryVoltage", label: qsTr("Adapter battery voltage"), unit: "V" },
                { key: "engineRuntime", label: qsTr("Engine runtime"), unit: "s" },
                { key: "fuelRate", label: qsTr("Fuel consumption rate"), unit: "L/h" }
            ]
            delegate: QQC.Label {
                required property var modelData
                objectName: "obd2Metric-" + modelData.key
                Layout.fillWidth: true
                visible: page.adapter.state === Obd2Adapter.Connected
                text: modelData.label + ": " + (page.adapter.metrics[modelData.key] === undefined
                    ? "—" : Number(page.adapter.metrics[modelData.key]).toFixed(1) + " " + modelData.unit)
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            QQC.Button {
                objectName: "scanObd2Adapters"
                visible: page.adapter.state === Obd2Adapter.Idle
                text: qsTr("Scan Bluetooth Classic")
                onClicked: page.adapter.scan(Obd2Adapter.Classic)
            }
            QQC.Button {
                objectName: "scanObd2LeAdapters"
                visible: page.adapter.state === Obd2Adapter.Idle
                text: qsTr("Scan Bluetooth LE")
                onClicked: page.adapter.scan(Obd2Adapter.BluetoothLe)
            }
            QQC.Button {
                visible: page.adapter.state === Obd2Adapter.Scanning
                text: qsTr("Stop scan")
                onClicked: page.adapter.stopScan()
            }
            QQC.Button {
                objectName: "connectSavedObd2Adapter"
                visible: page.adapter.savedAddress.length > 0 || page.adapter.state === Obd2Adapter.Connecting
                enabled: page.adapter.state !== Obd2Adapter.Scanning
                text: {
                    if (page.adapter.state === Obd2Adapter.Connected)
                        return qsTr("Disconnect")
                    if (page.adapter.state === Obd2Adapter.Connecting)
                        return qsTr("Cancel connection")
                    return qsTr("Connect saved adapter")
                }
                onClicked: {
                    if (page.adapter.state === Obd2Adapter.Idle)
                        page.adapter.reconnect()
                    else
                        page.adapter.disconnectDevice()
                }
            }
            QQC.Button {
                objectName: "forgetObd2Adapter"
                visible: page.adapter.savedAddress.length > 0
                text: qsTr("Forget")
                onClicked: page.adapter.forgetDevice()
            }
        }
        Kirigami.InlineMessage {
            objectName: "obd2AdapterError"
            Layout.fillWidth: true
            visible: text.length > 0
            text: page.adapter.error
            type: Kirigami.MessageType.Error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: page.adapter.state === Obd2Adapter.Scanning && page.adapter.devices.length === 0
            text: qsTr("Searching for Bluetooth devices…")
            wrapMode: Text.Wrap
        }
        Repeater {
            model: page.adapter.devices
            delegate: QQC.ItemDelegate {
                required property var modelData
                Layout.fillWidth: true
                visible: page.adapter.state === Obd2Adapter.Idle || page.adapter.state === Obd2Adapter.Scanning
                text: modelData.name || modelData.address
                onClicked: page.adapter.connectToDevice(modelData.address)
            }
        }
    }
}
