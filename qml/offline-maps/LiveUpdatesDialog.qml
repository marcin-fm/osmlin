pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "liveUpdatesDialog"

    required property MapDownloads downloads
    property string fileName
    property string mapTitle

    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    title: qsTr("Live updates")
    modal: true
    footer: QQC.DialogButtonBox {
        standardButtons: QQC.DialogButtonBox.Cancel
        QQC.Button {
            objectName: "saveLiveUpdateSchedule"
            text: qsTr("Save")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
        }
    }
    onAccepted: downloads.setLiveUpdatePreferences(fileName, frequency.currentIndex, timeOfDay.currentIndex, wifi.checked)
    onOpened: {
        const preferences = downloads.liveUpdatePreferences(fileName)
        frequency.currentIndex = preferences.frequency
        timeOfDay.currentIndex = preferences.timeOfDay
        wifi.checked = preferences.wifiOnly
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Kirigami.Heading {
            Layout.fillWidth: true
            level: 3
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: dialog.mapTitle
        }
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Automatic checks run while osmlin is open. Enable the osmlin-live-updates.timer systemd user timer to check while the app is closed.")
        }
        QQC.Label {
            text: qsTr("Check for updates")
        }
        QQC.ComboBox {
            id: frequency
            objectName: "liveUpdatesFrequency"
            Layout.fillWidth: true
            Accessible.name: qsTr("Check for updates")
            model: [qsTr("Manually"), qsTr("Hourly"), qsTr("Daily"), qsTr("Weekly")]
            delegate: QQC.ItemDelegate {
                required property int index
                required property string modelData
                objectName: "liveUpdatesFrequency" + index
                width: frequency.width
                text: modelData
                highlighted: frequency.highlightedIndex === index
            }
        }
        QQC.ComboBox {
            id: timeOfDay
            objectName: "liveUpdatesTimeOfDay"
            Layout.fillWidth: true
            visible: frequency.currentIndex >= 2
            Accessible.name: qsTr("Time of day")
            model: [qsTr("Morning (08:00)"), qsTr("Night (21:00)")]
        }
        QQC.CheckBox {
            id: wifi
            objectName: "liveUpdatesWifiOnly"
            visible: frequency.currentIndex > 0
            text: qsTr("Download on Wi-Fi only")
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: wifi.visible && wifi.checked
            wrapMode: Text.Wrap
            text: qsTr("Automatic checks wait for a Wi-Fi connection. Check now works on any network.")
        }
        QQC.Button {
            objectName: "checkLiveMapButton"
            enabled: !dialog.downloads.activity.length
            text: qsTr("Check now")
            onClicked: {
                dialog.close()
                dialog.downloads.updateLive(dialog.fileName)
            }
        }
    }
}
