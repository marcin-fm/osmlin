pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "aisReceiverPage"
    required property AisReceiver receiver
    required property bool receiverAvailable
    signal closeRequested
    title: qsTr("AIS receiver")
    actions: Kirigami.Action {
        text: qsTr("Back to map")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }
    ColumnLayout {
        enabled: page.receiverAvailable
        QQC.Label { Layout.fillWidth: true; text: qsTr("Receive vessel reports from an NMEA AIS receiver. No data is transmitted."); wrapMode: Text.Wrap }
        QQC.ComboBox {
            objectName: "aisProtocol"
            Accessible.name: qsTr("AIS protocol")
            model: ["UDP", "TCP"]
            currentIndex: page.receiver.protocol === "TCP" ? 1 : 0
            onActivated: page.receiver.protocol = currentText
        }
        QQC.Label {
            id: hostLabel
            text: page.receiver.protocol === "UDP" ? qsTr("Local bind address") : qsTr("Server address")
        }
        QQC.TextField {
            objectName: "aisHost"
            Accessible.name: hostLabel.text
            Layout.fillWidth: true
            text: page.receiver.host
            enabled: !page.receiver.enabled
            onEditingFinished: page.receiver.host = text
        }
        QQC.Label { id: portLabel; text: qsTr("Port") }
        QQC.SpinBox {
            objectName: "aisPort"
            Accessible.name: portLabel.text
            from: 1; to: 65535
            value: page.receiver.port
            enabled: !page.receiver.enabled
            editable: true
            onValueModified: page.receiver.port = value
        }
        QQC.Switch {
            objectName: "aisConnection"
            text: qsTr("Receive AIS")
            Accessible.name: text
            checked: page.receiver.enabled
            onToggled: page.receiver.enabled = checked
        }
        QQC.Label { objectName: "aisStatus"; text: page.receiver.status; Layout.fillWidth: true; wrapMode: Text.Wrap }
        Kirigami.Heading { level: 2; text: qsTr("Received targets") }
        QQC.Label { visible: page.receiver.targets.length === 0; text: qsTr("No targets received") }
        Repeater {
            model: page.receiver.targets
            delegate: ColumnLayout {
                required property var modelData
                Layout.fillWidth: true
                QQC.Label { text: (modelData.name || qsTr("Unknown vessel")) + " · " + modelData.mmsi; font.bold: true }
                QQC.Label { text: modelData.position }
                QQC.Label { visible: modelData.speed !== undefined; text: modelData.speed === undefined ? "" : qsTr("%1 kn").arg(modelData.speed) }
            }
        }
    }
}
