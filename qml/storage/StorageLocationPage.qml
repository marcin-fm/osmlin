import QtQuick
import QtCore
import QtQuick.Controls as QQC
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
    signal restartRequested
    actions: [Kirigami.Action {
        text: qsTr("Close")
        icon.name: "window-close"
        onTriggered: page.closeRequested()
    }]
    QQC.Dialog {
        id: chooser
        objectName: "storageFolderChooser"
        title: page.selectingMedia ? qsTr("Choose media storage") : qsTr("Choose data storage")
        modal: true
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - 24, 520)
        height: Math.min(parent.height - 24, 600)
        property bool invalidPath: false
        property string folderCapacity: ""
        property url selectedFolder
        function navigateTo(url) {
            const checked = page.storage.folderUrl(page.storage.localFolderPath(url))
            if (!checked.toString().length) {
                invalidPath = true
                return false
            }
            selectedFolder = checked
            folderModel.folder = checked
            folderCapacity = page.storage.spaceDescription(checked)
            invalidPath = false
            return true
        }
        function navigateChild(url) {
            if (page.storage.parentFolderUrl(url).toString() !== selectedFolder.toString())
                return false
            return navigateTo(url)
        }
        function openPath() {
            const url = page.storage.folderUrl(pathField.text)
            invalidPath = !url.toString().length
            if (!invalidPath) {
                navigateTo(url)
                pathField.clear()
            }
        }
        function initialize(url) {
            selectedFolder = ""
            folderModel.folder = ""
            folderCapacity = ""
            pathField.text = ""
            navigateTo(url)
        }
        onOpened: initialize(StandardPaths.writableLocation(StandardPaths.HomeLocation))
        onAccepted: page.storage.schedule(selectedFolder, page.selectingMedia)
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "storageFolderCancel"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
                onClicked: chooser.reject()
            }
            QQC.Button {
                objectName: "storageFolderSelect"
                text: qsTr("Select folder")
                enabled: !pathField.text.length && chooser.selectedFolder.toString().length > 0
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
                onClicked: chooser.accept()
            }
        }
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                objectName: "storageFolderCurrent"
                text: page.storage.localFolderPath(chooser.selectedFolder)
            }
            QQC.Label {
                objectName: "storageFolderCapacity"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: chooser.folderCapacity
                visible: text.length > 0
            }
            RowLayout {
                Layout.fillWidth: true
                QQC.TextField {
                    id: pathField
                    objectName: "storageFolderPath"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Absolute folder path")
                    Accessible.name: placeholderText
                    onTextChanged: chooser.invalidPath = false
                    onAccepted: if (openPathButton.enabled) chooser.openPath()
                }
                QQC.Button {
                    id: openPathButton
                    objectName: "storageFolderOpenPath"
                    text: qsTr("Open folder")
                    enabled: pathField.text.startsWith("/")
                    onClicked: chooser.openPath()
                }
            }
            QQC.Label {
                objectName: "storageFolderPathError"
                Layout.fillWidth: true
                visible: chooser.invalidPath
                text: qsTr("Choose an existing, readable folder.")
                wrapMode: Text.Wrap
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "storageFolderUp"
                text: qsTr("Parent folder")
                enabled: page.storage.parentFolderUrl(chooser.selectedFolder).toString().length > 0
                onClicked: {
                    chooser.navigateTo(page.storage.parentFolderUrl(chooser.selectedFolder))
                    pathField.clear()
                }
            }
            ListView {
                objectName: "storageFolderList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: FolderListModel {
                    id: folderModel
                    objectName: "storageFolderModel"
                    showDirs: true
                    showFiles: false
                    showDotAndDotDot: false
                }
                delegate: QQC.ItemDelegate {
                    required property string fileName
                    required property url fileUrl
                    width: ListView.view.width
                    text: fileName
                    onClicked: {
                        if (chooser.navigateChild(fileUrl))
                            pathField.clear()
                    }
                }
                QQC.ScrollBar.vertical: QQC.ScrollBar {}
            }
        }
    }
    ColumnLayout {
        width: page.availableWidth
        QQC.Label { text: qsTr("Data location"); font.bold: true }
        QQC.Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; text: page.storage.dataPath }
        QQC.Label {
            objectName: "storageDataCapacity"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: page.storage.pathSpaceDescription(page.storage.dataPath)
            visible: text.length > 0
        }
        QQC.Button {
            objectName: "chooseDataLocation"
            text: qsTr("Choose data location")
            onClicked: { page.selectingMedia = false; chooser.open() }
        }
        QQC.Label { text: qsTr("Media notes location"); font.bold: true }
        QQC.Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; text: page.storage.mediaPath }
        QQC.Label {
            objectName: "storageMediaCapacity"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: page.storage.pathSpaceDescription(page.storage.mediaPath)
            visible: text.length > 0
        }
        QQC.Button {
            objectName: "chooseMediaLocation"
            text: qsTr("Choose separate media location")
            onClicked: { page.selectingMedia = true; chooser.open() }
        }
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Choose an existing folder on internal or mounted removable storage. A new folder will be created inside it. osmlin must restart before copying so that files cannot change during migration. Originals are kept.")
        }
        QQC.Label {
            Layout.fillWidth: true; wrapMode: Text.Wrap
            visible: page.storage.pending
            text: qsTr("A location change is scheduled for the next start.")
        }
        QQC.Button {
            objectName: "startStorageMigration"
            visible: page.storage.pending
            text: qsTr("Restart and copy files")
            onClicked: restartConfirmation.open()
        }
        QQC.Button {
            objectName: "cancelScheduledStorage"
            visible: page.storage.pending
            text: qsTr("Cancel scheduled change")
            onClicked: page.storage.cancelPending()
        }
        QQC.Label {
            objectName: "storageSettingsError"
            Layout.fillWidth: true; wrapMode: Text.Wrap
            visible: page.storage.error.length > 0
            text: page.storage.error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }
    QQC.Dialog {
        id: restartConfirmation
        objectName: "storageRestartConfirmation"
        title: qsTr("Restart osmlin?")
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onAccepted: page.restartRequested()
        contentItem: QQC.Label {
            wrapMode: Text.Wrap
            text: qsTr("Save any work before restarting. The copy can be cancelled on the next screen.")
        }
    }
}
