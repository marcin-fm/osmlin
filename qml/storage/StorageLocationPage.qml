import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    title: qsTr("Data storage")
    property StorageLocation storage
    property bool selectingMedia: false
    signal closeRequested
    actions: [Kirigami.Action {
        text: qsTr("Close")
        icon.name: "window-close"
        onTriggered: page.closeRequested()
    }]
    FolderDialog {
        id: chooser
        title: page.selectingMedia ? qsTr("Choose media storage") : qsTr("Choose data storage")
        onAccepted: page.storage.schedule(selectedFolder, page.selectingMedia)
    }
    ColumnLayout {
        width: page.availableWidth
        QQC.Label { text: qsTr("Data location"); font.bold: true }
        QQC.Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; text: page.storage.dataPath }
        QQC.Button {
            objectName: "chooseDataLocation"
            text: qsTr("Choose data location")
            onClicked: { page.selectingMedia = false; chooser.open() }
        }
        QQC.Label { text: qsTr("Media notes location"); font.bold: true }
        QQC.Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; text: page.storage.mediaPath }
        QQC.Button {
            objectName: "chooseMediaLocation"
            text: qsTr("Choose separate media location")
            onClicked: { page.selectingMedia = true; chooser.open() }
        }
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Choose an existing folder on internal or mounted removable storage. A new folder will be created inside it. Close and reopen osmlin to copy the files; originals are kept.")
        }
        QQC.Label {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            visible: page.storage.pending
            text: qsTr("A location change is scheduled for the next start.")
        }
        QQC.Button {
            visible: page.storage.pending
            text: qsTr("Cancel scheduled change")
            onClicked: page.storage.cancelPending()
        }
        QQC.Label {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            visible: page.storage.error.length > 0
            text: page.storage.error
        }
    }
}
