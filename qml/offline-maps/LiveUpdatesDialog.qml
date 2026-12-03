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
    property var scheduleStatus: ({})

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
        scheduleStatus = preferences
        frequency.currentIndex = preferences.frequency
        timeOfDay.currentIndex = preferences.timeOfDay
        wifi.checked = preferences.wifiOnly
    }
    Connections {
        target: dialog.downloads
        function onLiveUpdateScheduleChanged() {
            if (dialog.opened)
                dialog.scheduleStatus = dialog.downloads.liveUpdatePreferences(dialog.fileName)
        }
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
            objectName: "lastSuccessfulLiveUpdate"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            readonly property string dateText: dialog.scheduleStatus.lastSuccessful
                ? Qt.formatDateTime(dialog.scheduleStatus.lastSuccessful, Locale.ShortFormat) : ""
            text: dateText.length ? qsTr("Last successful check: %1").arg(dateText)
                                  : qsTr("No successful checks yet.")
        }
        QQC.Label {
            objectName: "liveUpdateDataThrough"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            readonly property string dateText: dialog.scheduleStatus.dataThrough
                ? Qt.formatDateTime(dialog.scheduleStatus.dataThrough, Locale.ShortFormat) : ""
            visible: dateText.length > 0
            text: qsTr("Includes map changes through %1").arg(dateText)
        }
        QQC.Label {
            objectName: "nextScheduledLiveUpdate"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            readonly property string dateText: dialog.scheduleStatus.nextCheck
                ? Qt.formatDateTime(dialog.scheduleStatus.nextCheck, Locale.ShortFormat) : ""
            visible: dialog.downloads.automaticLiveUpdates && dateText.length > 0
            text: qsTr("Next scheduled check: %1").arg(dateText)
        }
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: dialog.downloads.automaticLiveUpdates
                ? qsTr("Automatic checks run while osmlin is open. Enable the osmlin-live-updates.timer systemd user timer to check while the app is closed.")
                : qsTr("Automatic live updates are paused. You can still check for updates manually.")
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
