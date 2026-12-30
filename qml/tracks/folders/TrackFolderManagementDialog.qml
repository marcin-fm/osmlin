pragma Translator: "TracksPage"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: root

    implicitWidth: folderButton.implicitWidth
    implicitHeight: folderButton.implicitHeight

    required property Tracks tracks
    required property string folder
    required property real pageWidth
    required property bool canExport
    required property bool hasSubfolders

    signal folderPathChanged(string path)
    signal sortRequested()
    signal moveRequested()
    signal exportRequested()
    signal showOnMapRequested()
    function closeActions() { folderMenu.close() }
    onFolderChanged: folderMenu.close()
    onVisibleChanged: if (!visible) folderMenu.close()
    Component.onDestruction: folderMenu.close()

    function parentOf(path: string): string {
        return path.substring(0, Math.max(0, path.lastIndexOf("/")))
    }

    component TrackErrorMessage: Kirigami.InlineMessage {
        type: Kirigami.MessageType.Error
        visible: text.length > 0
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }

    QQC.ToolButton {
        id: folderButton
        objectName: "manageTrackFolders"
        anchors.fill: parent
        text: qsTr("Folders")
        icon.name: "folder"
        onClicked: folderMenu.open()

        QQC.Menu {
            id: folderMenu
            objectName: "trackFolderMenu"
            y: parent.height
            QQC.MenuItem {
                objectName: "newTrackFolderAction"
                text: qsTr("New folder")
                onTriggered: folderNameDialog.start(false)
            }
            QQC.MenuItem {
                objectName: "sortTrackSubfoldersAction"
                text: qsTr("Sort subfolders")
                visible: root.hasSubfolders
                height: visible ? implicitHeight : 0
                onTriggered: root.sortRequested()
            }
            QQC.MenuItem {
                objectName: "renameTrackFolderAction"
                text: qsTr("Rename folder")
                enabled: root.folder.length > 0
                onTriggered: folderNameDialog.start(true)
            }
            QQC.MenuItem {
                objectName: "moveTrackFolderAction"
                text: qsTr("Move folder")
                enabled: root.folder.length > 0
                onTriggered: root.moveRequested()
            }
            QQC.MenuItem {
                objectName: "exportTrackFolderAction"
                text: qsTr("Export folder…")
                enabled: root.folder.length > 0 && root.canExport
                onTriggered: root.exportRequested()
            }
            QQC.MenuItem {
                objectName: "deleteTrackFolderAction"
                text: qsTr("Delete folder")
                enabled: root.folder.length > 0
                onTriggered: deleteFolderDialog.open()
            }
            QQC.MenuItem {
                objectName: "showTrackFolderOnMap"
                text: qsTr("Show tracks on map")
                enabled: root.folder.length > 0 && root.tracks.countInFolder(root.folder) > 0
                onTriggered: root.showOnMapRequested()
            }
        }
    }

    QQC.Dialog {
        id: folderNameDialog
        objectName: "trackFolderNameDialog"
        property bool renaming: false

        function start(rename: bool) {
            renaming = rename
            folderName.text = rename ? root.folder.substring(root.folder.lastIndexOf("/") + 1) : ""
            open()
            folderName.forceActiveFocus()
            folderName.selectAll()
        }

        title: renaming ? qsTr("Rename folder") : qsTr("New folder")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(root.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            QQC.TextField {
                id: folderName
                objectName: "trackFolderName"
                Layout.fillWidth: true
                placeholderText: qsTr("Folder name")
                Accessible.name: placeholderText
                onAccepted: saveFolder.clicked()
            }
            TrackErrorMessage {
                objectName: "trackFolderError"
                Layout.fillWidth: true
                text: root.tracks.error
            }
            QQC.Button {
                id: saveFolder
                objectName: "saveTrackFolder"
                Layout.alignment: Qt.AlignRight
                text: folderNameDialog.renaming ? qsTr("Rename") : qsTr("Create")
                onClicked: {
                    const name = folderName.text.trim()
                    if (folderNameDialog.renaming) {
                        if (!root.tracks.renameFolder(root.folder, name))
                            return
                        const parentFolder = root.parentOf(root.folder)
                        root.folderPathChanged(parentFolder ? parentFolder + "/" + name : name)
                    } else if (!root.tracks.createFolder(root.folder, name)) {
                        return
                    }
                    folderNameDialog.close()
                }
            }
        }
    }

    QQC.Dialog {
        id: deleteFolderDialog
        objectName: "deleteTrackFolderDialog"
        property int savedTrackCount: 0
        onAboutToShow: savedTrackCount = root.tracks.countInFolder(root.folder)
        title: qsTr("Delete folder?")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(root.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            QQC.Label {
                objectName: "deleteTrackFolderConfirmationText"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: {
                    const count = deleteFolderDialog.savedTrackCount
                    const name = root.folder.substring(root.folder.lastIndexOf("/") + 1)
                    return count === 1
                        ? qsTr("Delete %1 and its contents, including 1 saved track?").arg(name)
                        : qsTr("Delete %1 and its contents, including %Ln saved tracks?", "", count).arg(name)
                }
            }
            TrackErrorMessage {
                objectName: "deleteTrackFolderError"
                Layout.fillWidth: true
                text: root.tracks.error
            }
            QQC.Button {
                objectName: "confirmTrackFolderDelete"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Delete")
                onClicked: {
                    if (root.tracks.removeFolder(root.folder)) {
                        root.folderPathChanged(root.parentOf(root.folder))
                        deleteFolderDialog.close()
                    }
                }
            }
        }
    }
}
