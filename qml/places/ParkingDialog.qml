pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "parkingDialog"

    required property Favorites favorites
    required property Window fileDialogWindow
    property point location
    property bool removing
    property bool openCalendarAfterClose: false

    signal parkingSaved(point position, bool removing)
    signal reminderExportFailed(string error)

    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2,
                    Kirigami.Units.gridUnit * 22)
    height: Math.min(implicitHeight, parent.height - Kirigami.Units.largeSpacing * 2)
    modal: true
    title: removing ? qsTranslate("Main", "Remove parking position?")
                    : qsTranslate("Main", "Set parking position")
    standardButtons: QQC.Dialog.Cancel

    function showFor(position: point, remove: bool) {
        location = position
        removing = remove
        openCalendarAfterClose = false
        limitedParking.checked = false
        exportParkingReminder.checked = false
        parkingHours.value = 0
        parkingMinutes.value = 30
        parkingError.visible = false
        open()
    }

    function openReminderExport() {
        parkingReminderExport.openForParking()
    }

    onClosed: {
        if (openCalendarAfterClose) {
            openCalendarAfterClose = false
            parkingReminderExport.openForParking()
        }
    }

    FileDialog {
        id: parkingReminderExport
        objectName: "parkingReminderExport"
        parentWindow: dialog.fileDialogWindow
        title: qsTranslate("Main", "Save parking reminder")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTranslate("Main", "Calendar files (*.ics)")]
        defaultSuffix: "ics"

        function openForParking() {
            const folder = currentFolder.toString().replace(/\/$/, "")
            currentFile = folder + "/parking.ics"
            open()
        }

        onAccepted: {
            if (!dialog.favorites.exportParkingReminder(selectedFile))
                dialog.reminderExportFailed(dialog.favorites.error)
        }
    }

    contentItem: QQC.ScrollView {
      id: scroll
      objectName: "parkingScroll"
      contentWidth: availableWidth
      implicitHeight: parkingContent.implicitHeight
      clip: true
      ColumnLayout {
        id: parkingContent
        width: scroll.availableWidth
        QQC.Label {
            Layout.fillWidth: true
            visible: !dialog.removing && dialog.favorites?.parking.location !== undefined
            text: qsTranslate("Main", "This replaces the saved parking position.")
            wrapMode: Text.WordWrap
        }
        QQC.CheckBox {
            id: limitedParking
            objectName: "limitedParking"
            text: qsTranslate("Main", "Time limit")
            visible: !dialog.removing
        }
        GridLayout {
            visible: !dialog.removing && limitedParking.checked
            columns: 2
            QQC.Label { text: qsTranslate("Main", "Hours") }
            QQC.SpinBox {
                id: parkingHours
                objectName: "parkingHours"
                Accessible.name: qsTranslate("Main", "Hours")
                from: 0
                to: 23
                editable: true
                live: true
            }
            QQC.Label { text: qsTranslate("Main", "Minutes") }
            QQC.SpinBox {
                id: parkingMinutes
                objectName: "parkingMinutes"
                Accessible.name: qsTranslate("Main", "Minutes")
                from: 0
                to: 55
                stepSize: 5
            }
        }
        QQC.CheckBox {
            id: exportParkingReminder
            objectName: "exportParkingReminder"
            text: qsTranslate("Main", "Save a calendar reminder")
            visible: !dialog.removing && limitedParking.checked
        }
        Kirigami.InlineMessage {
            id: parkingError
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            text: dialog.favorites?.error ?? ""
        }
        QQC.Button {
            objectName: "saveParking"
            Layout.alignment: Qt.AlignRight
            text: dialog.removing ? qsTranslate("Main", "Remove") : qsTranslate("Main", "Save")
            enabled: dialog.removing || !limitedParking.checked
                || (parkingHours.contentItem.text.trim().length > 0
                    && parkingHours.contentItem.acceptableInput
                    && parkingHours.value + parkingMinutes.value > 0)
            onClicked: {
                const duration = limitedParking.checked ? parkingHours.value * 60 + parkingMinutes.value : 0
                const saved = dialog.removing ? dialog.favorites.removeParking()
                                              : dialog.favorites.setParking(dialog.location, duration)
                if (!saved) {
                    parkingError.visible = true
                    return
                }
                dialog.openCalendarAfterClose = !dialog.removing
                    && duration > 0 && exportParkingReminder.checked
                dialog.parkingSaved(dialog.location, dialog.removing)
                dialog.close()
            }
        }
      }
    }
}
