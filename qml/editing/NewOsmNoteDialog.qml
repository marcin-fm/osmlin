import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog
    objectName: "newOsmNote"
    property point location
    signal saveRequested(point location, string text)

    function showFor(location) {
        dialog.location = location
        osmNoteText.clear()
        dialog.open()
    }

    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 26)
    modal: true
    title: qsTranslate("Main", "Open an OpenStreetMap note")
    onOpened: osmNoteText.forceActiveFocus()

    contentItem: ColumnLayout {
        QQC.Label {
            Layout.fillWidth: true
            text: qsTranslate("Main", "Describe the map problem. The note will be saved as a local draft.")
            wrapMode: Text.Wrap
        }
        QQC.TextField {
            id: osmNoteText
            objectName: "newOsmNoteText"
            Layout.fillWidth: true
            placeholderText: qsTranslate("Main", "Map problem")
            Accessible.name: placeholderText
            maximumLength: 1000
        }
    }
    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: "saveNewOsmNote"
            text: qsTranslate("Main", "Save draft")
            enabled: osmNoteText.text.trim().length > 0
            onClicked: dialog.saveRequested(dialog.location, osmNoteText.text)
        }
        QQC.Button {
            objectName: "cancelNewOsmNote"
            text: qsTranslate("Main", "Cancel")
            onClicked: dialog.close()
        }
    }
}
