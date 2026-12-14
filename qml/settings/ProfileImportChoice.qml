import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts

QQC.Dialog {
    id: dialog
    objectName: "profileImportChoice"
    required property real windowWidth
    signal copiesRequested()
    signal skipExistingRequested()

    title: qsTranslate("Main", "Import app profiles")
    modal: true
    width: Math.min(windowWidth - 24, 420)
    standardButtons: QQC.Dialog.Cancel
    contentItem: ColumnLayout {
        QQC.Label {
            text: qsTranslate("Main", "When profiles already exist, create copies or skip them. Existing profiles are not changed.")
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        QQC.Button {
            objectName: "copyConflictingProfiles"
            text: qsTranslate("Main", "Create copies")
            onClicked: {
                dialog.close()
                dialog.copiesRequested()
            }
        }
        QQC.Button {
            objectName: "skipConflictingProfiles"
            text: qsTranslate("Main", "Skip existing profiles")
            onClicked: {
                dialog.close()
                dialog.skipExistingRequested()
            }
        }
    }
}
