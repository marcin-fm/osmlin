pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "heartRateSensorPage"

required property HeartRateSensor sensor
property AntHeartRateSensor antSensor
    property CyclingSensor cyclingSensor
    property CyclingSensor runningSensor
    property CyclingSensor powerSensor
    property CyclingSensor temperatureSensor
    signal closeRequested

    title: qsTr("External sensors")
    actions: [
        Kirigami.Action {
            text: qsTr("Back to map")
            icon.name: "go-previous"
            onTriggered: page.closeRequested()
        }
    ]

    onVisibleChanged: {
        if (!visible && sensor)
            sensor.stopScan()
        if (!visible && cyclingSensor)
            cyclingSensor.stopScan()
        if (!visible && runningSensor)
            runningSensor.stopScan()
        if (!visible && powerSensor)
            powerSensor.stopScan()
        if (!visible && temperatureSensor)
            temperatureSensor.stopScan()
    }

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Kirigami.Heading {
            Layout.fillWidth: true
            level: 2
            text: qsTr("Heart rate")
        }
        QQC.Label {
            Layout.fillWidth: true
            objectName: "heartRateStatus"
            text: {
                if (page.sensor.state === HeartRateSensor.Connecting)
                    return qsTr("Connecting…")
                if (page.sensor.state === HeartRateSensor.Connected)
                    return page.sensor.beatsPerMinute > 0
                        ? qsTr("%1 bpm").arg(page.sensor.beatsPerMinute)
                        : qsTr("Connected. Waiting for a reading…")
                return qsTr("Connect a Bluetooth heart-rate monitor to see your pulse.")
            }
            wrapMode: Text.Wrap
        }
        QQC.SwitchDelegate {
            objectName: "saveHeartRateWithTrack"
            Layout.fillWidth: true
            text: qsTr("Save heart rate with GPX recordings")
            checked: page.sensor.saveWithTrack
            onToggled: page.sensor.saveWithTrack = checked
        }
        QQC.SwitchDelegate {
            objectName: "saveSensorSpeedWithTrack"
            Layout.fillWidth: true
            text: qsTr("Save sensor speed and distance with GPX recordings")
            checked: page.sensor.saveSpeedWithTrack
            onToggled: page.sensor.saveSpeedWithTrack = checked
        }
        QQC.SwitchDelegate {
            objectName: "saveSensorCadenceWithTrack"
            Layout.fillWidth: true
            text: qsTr("Save sensor cadence with GPX recordings")
            checked: page.sensor.saveCadenceWithTrack
            onToggled: page.sensor.saveCadenceWithTrack = checked
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: page.sensor.savedAddress.length > 0
            text: page.sensor.savedName || page.sensor.savedAddress
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
    Flow {
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing

            QQC.Button {
                objectName: "scanHeartRateSensors"
                visible: page.sensor.state !== HeartRateSensor.Connected
                enabled: page.sensor.state !== HeartRateSensor.Connecting
                text: page.sensor.state === HeartRateSensor.Scanning ? qsTr("Stop scan") : qsTr("Scan nearby")
                onClicked: {
                    if (page.sensor.state === HeartRateSensor.Scanning)
                        page.sensor.stopScan()
                    else
                        page.sensor.scan()
                }
            }
            QQC.Button {
                objectName: "connectSavedHeartRateSensor"
                visible: page.sensor.savedAddress.length > 0 || page.sensor.state === HeartRateSensor.Connecting
                enabled: page.sensor.state !== HeartRateSensor.Scanning
                text: {
                    if (page.sensor.state === HeartRateSensor.Connected)
                        return qsTr("Disconnect")
                    if (page.sensor.state === HeartRateSensor.Connecting)
                        return qsTr("Cancel connection")
                    return qsTr("Connect saved sensor")
                }
                onClicked: {
                    if (page.sensor.state === HeartRateSensor.Idle)
                        page.sensor.reconnect()
                    else
                        page.sensor.disconnectDevice()
                }
            }
            QQC.Button {
                objectName: "forgetHeartRateSensor"
                visible: page.sensor.savedAddress.length > 0
                text: qsTr("Forget")
                onClicked: page.sensor.forgetDevice()
            }
        }
        Kirigami.InlineMessage {
            objectName: "heartRateSensorError"
            Layout.fillWidth: true
            visible: text.length > 0
            text: page.sensor.error
            type: Kirigami.MessageType.Error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: page.sensor.state === HeartRateSensor.Scanning && page.sensor.devices.length === 0
            text: qsTr("Searching for heart-rate monitors…")
            wrapMode: Text.Wrap
        }
        Repeater {
            model: page.sensor.devices
            delegate: QQC.ItemDelegate {
                required property var modelData
                Layout.fillWidth: true
                visible: page.sensor.state === HeartRateSensor.Idle || page.sensor.state === HeartRateSensor.Scanning
                text: modelData.name || modelData.address
                onClicked: page.sensor.connectToDevice(modelData.address)
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            visible: page.antSensor?.supported ?? false

            Kirigami.Heading {
                Layout.fillWidth: true
                level: 2
                text: qsTr("ANT+ heart rate")
            }
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: {
                    if (page.antSensor?.beatsPerMinute > 0)
                        return qsTr("%1 bpm").arg(page.antSensor.beatsPerMinute)
                    if (page.antSensor?.running)
                        return qsTr("Waiting for a heart-rate reading…")
                    return qsTr("Connect an ANT+ USB adapter to listen for a nearby strap.")
                }
            }
            QQC.Button {
                objectName: "listenForAntHeartRate"
                text: page.antSensor?.running ? qsTr("Stop listening") : qsTr("Listen for ANT+")
                enabled: page.antSensor?.enabled ?? false
                onClicked: {
                    if (page.antSensor.running)
                        page.antSensor.stop()
                    else
                        page.antSensor.start(0)
                }
            }
            Kirigami.InlineMessage {
                objectName: "antHeartRateError"
                Layout.fillWidth: true
                visible: text.length > 0
                text: page.antSensor?.error ?? ""
                type: Kirigami.MessageType.Error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }

        MotionSensorControls {
            sensor: page.cyclingSensor
        }
        MotionSensorControls {
            sensor: page.runningSensor
        }
        MotionSensorControls {
            sensor: page.powerSensor
        }
        MotionSensorControls {
            sensor: page.temperatureSensor
        }
    }

    component MotionSensorControls: ColumnLayout {
        id: controls
        required property CyclingSensor sensor
        readonly property bool running: sensor && sensor.runningService
        readonly property bool power: sensor && sensor.powerService
        readonly property bool temperature: sensor && sensor.temperatureService
        readonly property string sensorType: temperature ? "Temperature" : power ? "Power" : running ? "Running" : "Cycling"
        readonly property string sensorName: sensorType.toLowerCase() + "Sensor"
        Layout.fillWidth: true
        visible: sensor !== null

        Kirigami.Heading {
            Layout.fillWidth: true
            level: 2
            text: controls.temperature ? qsTr("Temperature") : controls.power ? qsTr("Cycling power")
                : controls.running ? qsTr("Running speed and cadence") : qsTr("Cycling speed and cadence")
        }
        QQC.Label {
            objectName: controls.sensorName + "Status"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: {
                const sensor = controls.sensor
                if (!sensor)
                    return ""
                if (sensor.state === CyclingSensor.Connecting)
                    return qsTr("Connecting…")
                if (sensor.state === CyclingSensor.Scanning && sensor.devices.length === 0)
                    return qsTr("Searching for nearby sensors…")
                if (sensor.state !== CyclingSensor.Connected)
                    return controls.temperature ? qsTr("Connect a Bluetooth temperature sensor.")
                         : controls.power ? qsTr("Connect a Bluetooth cycling power sensor.")
                         : controls.running ? qsTr("Connect a Bluetooth running sensor.")
                                             : qsTr("Connect a Bluetooth cycling sensor.")
                if (controls.temperature)
                    return sensor.hasTemperature ? qsTr("Temperature: %1 °C").arg(sensor.temperature.toFixed(1))
                                                 : qsTr("Connected. Waiting for a reading…")
                if (controls.power)
                    return sensor.hasPower ? qsTr("%1 W").arg(sensor.power) : qsTr("Connected. Waiting for a reading…")
                const speed = sensor.speed < 0 ? "—" : (sensor.speed * 3.6).toFixed(1)
                const cadence = sensor.cadence < 0 ? "—" : sensor.cadence.toFixed(0)
                const distance = sensor.distance < 0 ? "—" : sensor.distance.toFixed(0)
                if (controls.running) {
                    const stride = sensor.stride < 0 ? "—" : sensor.stride.toFixed(2)
                    return qsTr("Speed: %1 km/h · Cadence: %2 steps/min · Distance: %3 m · Stride: %4 m")
                        .arg(speed).arg(cadence).arg(distance).arg(stride)
                }
                return qsTr("Speed: %1 km/h · Cadence: %2 rpm · Distance: %3 m").arg(speed).arg(cadence).arg(distance)
            }
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: !controls.running && !controls.power && !controls.temperature
            text: qsTr("Wheel circumference (metres)")
        }
        QQC.SpinBox {
            objectName: "cyclingWheelCircumference"
            visible: !controls.running && !controls.power && !controls.temperature
            from: 100; to: 5000; stepSize: 1
            editable: true
            value: controls.sensor ? Math.round(controls.sensor.wheelCircumference * 1000) : 2086
            textFromValue: function(value, locale) { return Number(value / 1000).toLocaleString(locale, 'f', 3) }
            valueFromText: function(text, locale) { return Math.round(Number.fromLocaleString(locale, text) * 1000) }
            onValueModified: controls.sensor.wheelCircumference = value / 1000
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: controls.sensor && controls.sensor.savedAddress.length > 0
            text: controls.sensor ? (controls.sensor.savedName || controls.sensor.savedAddress) : ""
        }
        Flow {
            Layout.fillWidth: true
            QQC.Button {
                objectName: "scan" + controls.sensorType + "Sensors"
                visible: controls.sensor && controls.sensor.state !== CyclingSensor.Connected
                enabled: controls.sensor && controls.sensor.state !== CyclingSensor.Connecting
                text: controls.sensor && controls.sensor.state === CyclingSensor.Scanning ? qsTr("Stop scan") : qsTr("Scan nearby")
                onClicked: controls.sensor.state === CyclingSensor.Scanning ? controls.sensor.stopScan() : controls.sensor.scan()
            }
            QQC.Button {
                objectName: "connectSaved" + controls.sensorType + "Sensor"
                visible: controls.sensor && (controls.sensor.savedAddress.length > 0 || controls.sensor.state === CyclingSensor.Connecting)
                enabled: controls.sensor && controls.sensor.state !== CyclingSensor.Scanning
                text: controls.sensor && controls.sensor.state === CyclingSensor.Connecting ? qsTr("Cancel connection")
                    : controls.sensor && controls.sensor.state === CyclingSensor.Connected ? qsTr("Disconnect") : qsTr("Connect saved sensor")
                onClicked: controls.sensor.state === CyclingSensor.Idle ? controls.sensor.reconnect() : controls.sensor.disconnectDevice()
            }
            QQC.Button {
                objectName: "forget" + controls.sensorType + "Sensor"
                visible: controls.sensor && controls.sensor.savedAddress.length > 0
                text: qsTr("Forget")
                onClicked: controls.sensor.forgetDevice()
            }
        }
        Kirigami.InlineMessage {
            objectName: controls.sensorName + "Error"
            Layout.fillWidth: true
            visible: controls.sensor && controls.sensor.error.length > 0
            text: controls.sensor ? controls.sensor.error : ""
            type: Kirigami.MessageType.Error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        Repeater {
            model: controls.sensor ? controls.sensor.devices : []
            delegate: QQC.ItemDelegate {
                required property var modelData
                Layout.fillWidth: true
                visible: controls.sensor.state === CyclingSensor.Idle || controls.sensor.state === CyclingSensor.Scanning
                text: modelData.name || modelData.address
                onClicked: controls.sensor.connectToDevice(modelData.address)
            }
        }
    }
}
