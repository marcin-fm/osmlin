import QtQuick
import QtQuick.Controls as QQC
import QtCore
import Qt.labs.folderlistmodel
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
    QQC.Dialog {
        id: chooser
        objectName: "storageFolderChooser"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 24, 600)
        height: Math.min(parent.height - 24, 720)
        modal: true
        title: page.selectingMedia ? qsTr("Choose media storage") : qsTr("Choose data storage")
        property url currentFolder: StandardPaths.writableLocation(StandardPaths.HomeLocation)
        onAccepted: page.storage.schedule(currentFolder, page.selectingMedia)
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.WrapAnywhere
                text: chooser.currentFolder.toString().replace(/^file:\/\//, "")
            }
            QQC.Button {
                text: qsTr("Parent folder")
                enabled: folders.parentFolder.toString().length > 0
                onClicked: chooser.currentFolder = folders.parentFolder
            }
            QQC.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                ListView {
                    clip: true
                    model: FolderListModel {
                        id: folders
                        folder: chooser.currentFolder
                        showDirs: true
                        showFiles: false
                        showDotAndDotDot: false
                        sortField: FolderListModel.Name
                    }
                    delegate: QQC.ItemDelegate {
                        required property string fileName
                        required property url fileUrl
                        width: ListView.view.width
                        text: fileName
                        onClicked: chooser.currentFolder = fileUrl
                    }
                }
            }
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel | QQC.DialogButtonBox.Ok
            onAccepted: chooser.accept()
            onRejected: chooser.reject()
        }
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
            objectName: "cancelScheduledStorage"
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
