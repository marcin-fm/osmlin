import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    objectName: "storageMigrationWindow"
    visible: true
    width: 420
    height: 360
    title: qsTr("Storage migration")
    property bool continueStartup: false
    onClosing: function(event) { if (storage.busy) event.accepted = false }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 12

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: storage.pending
                ? qsTr("Copy your files to the selected location before opening osmlin. Original files are kept.")
                : qsTr("The selected storage is unavailable. Reconnect it before continuing.")
        }
        Label {
            objectName: "storageMigrationError"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: storage.error
            visible: text.length > 0
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        ProgressBar {
            objectName: "storageMigrationProgress"
            Layout.fillWidth: true
            visible: storage.busy
            value: storage.progress
            Accessible.name: qsTr("Storage copy progress")
        }
        Label {
            Layout.fillWidth: true
            elide: Text.ElideMiddle
            visible: storage.busy
            text: storage.currentFile
        }
        Button {
            objectName: "storageCopyButton"
            Layout.fillWidth: true
            visible: storage.pending && !storage.busy
            text: qsTr("Copy files")
            onClicked: {
                if (storage.migrate()) {
                    continueStartup = true
                    close()
                }
            }
        }
        Button {
            objectName: "storageCancelCopy"
            Layout.fillWidth: true
            visible: storage.busy
            text: qsTr("Cancel copy")
            onClicked: storage.cancelCopy()
        }
        Button {
            objectName: "storageKeepCurrent"
            Layout.fillWidth: true
            visible: !storage.busy
            text: storage.pending ? qsTr("Keep current location") : qsTr("Retry")
            onClicked: {
                if (storage.pending && !storage.cancelPending())
                    return
                if (storage.retryAvailable()) {
                    continueStartup = true
                    close()
                }
            }
        }
        Button {
            Layout.fillWidth: true
            enabled: !storage.busy
            text: qsTr("Exit")
            onClicked: close()
        }
        Item { Layout.fillHeight: true }
    }
}
