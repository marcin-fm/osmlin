pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "liveMonitoringDialog"

    required property LiveMonitoring monitoring

    anchors.centerIn: parent
    modal: true
    title: qsTr("Live monitoring")
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 26)

    onAboutToShow: {
        sendLocation.checked = monitoring.enabled
        endpoint.text = monitoring.urlTemplate
        interval.value = monitoring.interval
        maximumAge.value = monitoring.maximumAge
    }

    footer: QQC.DialogButtonBox {
        standardButtons: QQC.Dialog.Cancel
        QQC.Button {
            objectName: "applyLiveMonitoring"
            text: qsTr("Apply")
            onClicked: {
                if (dialog.monitoring.setOptions(sendLocation.checked, endpoint.text,
                                                 interval.value, maximumAge.value))
                    dialog.close()
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        QQC.CheckBox {
            id: sendLocation
            objectName: "enableLiveMonitoring"
            Layout.fillWidth: true
            text: qsTr("Send location during trip recording")
        }
        QQC.Label {
            Layout.fillWidth: true
            text: qsTr("Your real GPS location is shared with the server you enter while recording is active.")
            wrapMode: Text.Wrap
        }
        QQC.Label { text: qsTr("Server URL") }
        QQC.TextField {
            id: endpoint
            objectName: "liveMonitoringUrl"
            Layout.fillWidth: true
            selectByMouse: true
            inputMethodHints: Qt.ImhUrlCharactersOnly
            placeholderText: "https://example.org/track?lat={0}&lon={1}"
            Accessible.name: qsTr("Server URL")
        }
        QQC.Label {
            Layout.fillWidth: true
            text: qsTr("{0} latitude · {1} longitude · {2} time · {3} accuracy\n{4} altitude · {5} speed · {6} bearing · {7} arrival time\n{8} next stop time · {9} distance left · {10} next stop distance · {11} battery")
            wrapMode: Text.Wrap
        }
        QQC.Label { text: qsTr("Send interval (seconds)") }
        QQC.SpinBox {
            id: interval
            objectName: "liveMonitoringInterval"
            from: 0
            to: 3600
            editable: true
            Accessible.name: qsTr("Send interval (seconds)")
        }
        QQC.Label { text: qsTr("Discard unsent locations after (seconds)") }
        QQC.SpinBox {
            id: maximumAge
            objectName: "liveMonitoringMaximumAge"
            from: 1
            to: 86400
            editable: true
            Accessible.name: qsTr("Discard unsent locations after (seconds)")
        }
        Kirigami.InlineMessage {
            objectName: "liveMonitoringError"
            Layout.fillWidth: true
            visible: text.length > 0
            type: Kirigami.MessageType.Error
            text: dialog.monitoring?.error ?? ""
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }
}
